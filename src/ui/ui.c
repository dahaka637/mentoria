// ui.c — implementação da interface imediata (ver ui.h): constantes e tipos internos
// compartilhados, as partes da implementação e o ciclo do quadro (ui_begin e ui_end).
//
// Partes, na ordem em que entram na unidade de compilação:
//
//   ui_core.c     estado, tabelas por id (nós e animações), ids, construção dos nós e sinais
//   ui_anim.c     movimento: tempo, interpolações, valores animados, rolagem animada e foco
//   ui_text.c     texto e ícones: shaping, medidas, quebra de linhas e desenho dos glifos
//   ui_layout.c   layout: tamanhos (passos 1 a 4) e posições (passo 5)
//   ui_draw.c     comandos de desenho, barra de rolagem, anel de foco e alvos do mouse
//   ui_input.c    interação: eventos, hover, clique, foco, roda, teclas de rolagem e barra
//   ui_field.c    campos de texto: edição UTF-8 (UI_TextEdit), eventos do campo com foco,
//                 ui_text_field e o desenho do cursor, da seleção e da composição
//   ui_layers.c   camadas: modal (véu, foco preso) e popover, montadas na raiz (portal)
//   ui_list.c     listas virtuais: a faixa de itens construída a cada quadro
//
// Memória: a árvore do quadro (nós, textos, linhas) vive na arena do quadro, que o app zera.
// Entre quadros ficam só as tabelas por id (arena permanente; entradas descartadas voltam para
// uma lista livre) e os alvos do último layout (arena própria, refeita a cada ui_end).

#include "ui/ui.h"

// ---- Constantes ---------------------------------------------------------------------

// Profundidade máxima da árvore: as passadas do layout e do desenho são recursivas.
#define UI_MAX_DEPTH 128u

// Folga das comparações de tamanho, em pixels. Somas e subtrações em ponto flutuante (o
// padding somado no pai e descontado no filho, por exemplo) erram por frações de ulp; sem a
// folga, um texto com exatamente a sua largura natural poderia quebrar a última palavra.
#define UI_LAYOUT_EPSILON 0.01f

#define UI_PAGE_FRACTION          0.875f // PgUp/PgDn: fração da altura visível
#define UI_SCROLLBAR_WIDTH_DP     5.0f   // largura do polegar (raio: metade)
#define UI_SCROLLBAR_MARGIN_DP    4.0f   // do polegar à borda direita e às pontas
#define UI_SCROLLBAR_MIN_THUMB_DP 24.0f  // altura mínima do polegar
#define UI_SCROLLBAR_NEAR_DP      12.0f  // mouse a esta distância da borda direita ativa o polegar
#define UI_SCROLLBAR_REST_MS      800u   // atividade → repouso
#define UI_FOCUS_RING_DP          2.0f   // espessura do anel
#define UI_FOCUS_RING_GAP_DP      2.0f   // distância do anel de fora ao nó

// Semente dos ids criados fora de qualquer nó com id (filhos diretos da raiz).
#define UI_ROOT_SEED 0x5C0A6E1D2B4F8A37ULL

#define UI_NODE_FLAGS_ALL                                                                  \
    ((u32) (UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE | UI_NODE_SCROLL_Y | UI_NODE_CLIP |      \
            UI_NODE_DISABLED | UI_NODE_FLOATING | UI_NODE_PASSTHROUGH | UI_NODE_ABSOLUTE | \
            UI_NODE_HOME_END | UI_NODE_ARROW | UI_NODE_KEEP_FOCUS))

// Campos de texto (ui_field.c).
#define UI_DOUBLE_CLICK_US     500000u  // segundo clique até este tempo depois do primeiro...
#define UI_DOUBLE_CLICK_DP     4.0f     // ...e a até esta distância: duplo clique
#define UI_CARET_BLINK_US      530000u  // cursor aceso e apagado, alternando
#define UI_CARET_STEADY_US     5000000u // sem tecla por este tempo, o cursor para aceso (0% de CPU)
#define UI_COMPOSE_MAX         256u     // bytes da composição do IME guardados
#define UI_SELECTION_RADIUS_DP 2.0f     // cantos do fundo da seleção
#define UI_PORTAL_MAX          4u       // camadas (modal, popover) abertas ao mesmo tempo

// Tipo de campo de texto de um nó (UI_CacheEntry.field).
enum : u8 {
    UI_FIELD_NONE,
    UI_FIELD_SINGLE, // uma linha
    UI_FIELD_MULTI,  // várias linhas
};

// Eixos, usados como índice: UI_AXIS_X é a largura, UI_AXIS_Y a altura.
enum {
    UI_AXIS_X,
    UI_AXIS_Y,
    UI_AXIS_COUNT,
};

// ---- Movimento ----------------------------------------------------------------------------

// Um número indo de `from` a `to`: começa em start_us + delay_us e leva duration_us, na curva
// dada. Assentado (from == to, sem duração), é só um valor guardado.
typedef struct UI_Tween {
    f32 from;
    f32 to;
    u64 start_us; // instante da troca do alvo
    u64 delay_us;
    u64 duration_us;
    UI_Curve curve;
} UI_Tween;

typedef enum : u8 {
    UI_ANIM_F32,
    UI_ANIM_COLOR,
} UI_AnimKind;

// Valor animado do app (ui_anim_*). Nas cores, o tween anda de 0 a 1 entre color_from e
// color_to.
typedef struct UI_Anim {
    UI_AnimKind kind;
    UI_Tween tween;
    Color color_from;
    Color color_to;
} UI_Anim;

// ---- Tabelas por id -------------------------------------------------------------------------
// Duas tabelas com o mesmo tipo de entrada: a dos nós e a das animações (chaves de espaços
// diferentes, sem colisão entre elas). Uma entrada que ninguém usou no quadro anterior é
// descartada no começo do quadro seguinte.

typedef struct UI_CacheEntry UI_CacheEntry;
struct UI_CacheEntry {
    UI_CacheEntry *next; // próxima da mesma posição da tabela; na lista livre, a próxima livre
    UI_Id id;
    u64 last_frame; // último quadro em que a chave foi usada
    union {
        struct {                   // tabela dos nós
            Rect rect;             // retângulo final do último layout (px)
            Rect clip;             // área que recorta os filhos (o retângulo menos a borda), px
            f32 content_height;    // altura do conteúdo rolável, padding incluso (px); só SCROLL_Y
            f32 scroll;            // deslocamento na tela (px), em [0, conteúdo − visível]
            UI_Tween scroll_tween; // `to` é o alvo da rolagem; assentado em `scroll` se parada
            UI_Tween thumb;        // polegar: 0 = repouso, 1 = ativo
            u64 thumb_active_us;   // última atividade da barra (0 = nunca)
            f32 field_scroll;      // campo de uma linha: rolagem horizontal do texto (px)
            u8 field;           // UI_FIELD_*: o nó é um campo de texto (entrada do quadro seguinte)
            bool home_end;      // Home/End vão ao widget, sem rolar o ancestral
            bool field_focused; // o campo tinha o foco no último quadro em que foi construído
        };
        UI_Anim anim; // tabela das animações
    };
};

typedef struct UI_Table {
    UI_CacheEntry **buckets; // encadeamento; carga máxima de uma entrada por posição
    u32 bucket_count;        // potência de 2
    u32 entry_count;
    UI_CacheEntry *free_entries;
} UI_Table;

// ---- Alvos do último layout ---------------------------------------------------------------
// Montados em ui_end, na ordem de desenho, e usados pela interação do quadro seguinte.

typedef enum : u8 {
    UI_HIT_NODE,      // nó clicável habilitado
    UI_HIT_BLOCKER,   // cobre o que está embaixo sem interagir (desabilitado, flutuante)
    UI_HIT_SCROLLBAR, // faixa da barra de rolagem do contêiner `id`
    UI_HIT_SCRIM,     // véu de um modal `id`: cobre tudo, sem hover; o clique nele é sinalizado
} UI_HitKind;

typedef struct UI_Hit {
    Rect rect; // área sensível, já recortada pelos ancestrais
    UI_Id id;
    UI_HitKind kind;
    bool focusable;
    bool keep_focus;  // UI_NODE_KEEP_FOCUS: o clique não muda o foco
    UI_Cursor cursor; // o ponteiro sobre o nó (UI_HIT_NODE)
} UI_Hit;

typedef struct UI_ScrollTarget {
    Rect rect; // área visível do contêiner
    UI_Id id;
} UI_ScrollTarget;

// ---- Árvore do quadro --------------------------------------------------------------------

// Tamanho e posição de um nó num eixo. Tudo em pixels.
typedef struct UI_AxisLayout {
    UI_SizeKind kind;
    f32 value;     // FIXED: px; GROW: peso; PERCENT e REVEAL: fração em [0, 1]
    f32 min;       // mínimo do estilo
    f32 max;       // máximo do estilo (INFINITY = sem limite); nunca menor que min
    f32 pad_start; // padding + borda no início do eixo
    f32 pad_end;   // padding + borda no fim do eixo
    f32 pref;      // passo 1: o que o nó pede ao pai (tamanho natural)
    f32 min_size;  // passo 1: até onde o nó aceita encolher
    f32 natural;   // passo 1, só REVEAL: o tamanho FIT inteiro, em que os filhos se arrumam
    f32 size;      // passo 2: tamanho final
    f32 pos;       // passo 5: posição absoluta do início, antes do deslocamento e do arredondamento
} UI_AxisLayout;

typedef struct UI_TextLine {
    u32 begin;     // primeiro glifo da linha
    u32 end;       // depois do último glifo visível (os espaços do fim ficam de fora)
    u32 paragraph; // parágrafo (trecho entre '\n') a que a linha pertence
    f32 width;     // largura ocupada, reticências inclusas
    bool ellipsis; // a linha termina com "…" (corte)
    // Texto rico (ui_text_place): onde a linha começa na largura do nó (o recuo e o alinhamento) e
    // o que cada espaço entre palavras ganha na linha justificada. 0 no texto simples.
    f32 x;
    f32 gap;
} UI_TextLine;

// O que um campo de texto desenha junto do texto dele (ui_field.c): seleção por baixo dos
// glifos, sublinhado da composição e cursor por cima. Posições em bytes do texto mostrado.
typedef struct UI_FieldPaint {
    const u32 *paragraph_start; // byte em que começa cada parágrafo do texto
    u32 text_len;
    u32 caret; // UINT32_MAX = sem cursor (apagado, ou campo sem foco)
    u32 select_begin;
    u32 select_end; // igual a select_begin: nada selecionado
    u32 under_begin;
    u32 under_end; // composição do IME, sublinhada
    Color caret_color;
    Color selection_color;
    Color underline_color;
    f32 caret_width;      // px
    f32 caret_height;     // px
    f32 selection_radius; // px
    bool caret_on;        // aceso (o cursor pisca); apagado, o retângulo dele ainda vale para o IME
    bool input_rect;      // campo com o foco: o retângulo do cursor vai para UI_FrameResult
} UI_FieldPaint;

typedef struct UI_Node UI_Node;

typedef struct UI_TextBlock UI_TextBlock;
struct UI_TextBlock {
    UI_TextBlock *next; // próximo texto do quadro (o passo 3 percorre esta lista)
    UI_Node *node;
    const Font_Face *font;
    f32 size_px;
    Color color;
    UI_Align align;
    UI_Wrap wrap;
    bool ellipsis;
    f32 line_height;    // px entre linhas consecutivas
    f32 baseline;       // px do topo da linha à linha de base
    Font_Run run;       // o texto inteiro numa linha só (shaping feito uma vez por quadro)
    u32 *paragraph_end; // glifo em que termina cada parágrafo (trechos separados por '\n')
    u32 paragraph_count;
    f32 natural_width; // linha mais larga sem quebras automáticas
    f32 min_width;     // largura mínima (passo 1)
    u32 ellipsis_glyph;
    f32 ellipsis_width;
    UI_TextLine *lines; // passo 3
    u32 line_count;
    const UI_FieldPaint *field; // texto de um campo: cursor e seleção (nullptr nos outros)
    Str8 source; // o texto, com a coleta semântica ligada (arena da semântica); vazio sem ela
    // Texto rico (nullptr em `style` no simples): o estilo de cada byte, as marcas de cada glifo,
    // o estilo e o byte de começo de cada parágrafo, as faces (regular, negrito, itálico, os dois),
    // o recuo, as quebras dadas e os grifos.
    const u8 *style;
    u8 first_paragraph;
    u8 *glyph_marks;
    u8 *paragraph_style;
    u32 *paragraph_byte;
    const Font_Face *faces[4];
    f32 indent_px;
    const u32 *breaks;
    u32 break_count;
    const UI_TextMark *marks;
    u32 mark_count;
    // As chamadas (UI_RichText.refs): o glifo depois do qual cada uma vem (UINT32_MAX: nenhum), os
    // números moldados, a vírgula, e a largura que cada glifo ganhou no avanço por elas (nullptr
    // sem chamadas: o trecho do grifo e o sublinhado descontam).
    const UI_TextRef *refs;
    u32 ref_count;
    u32 *ref_glyph;
    Font_Run *ref_runs;
    Font_Run ref_comma;
    const Font_Face *ref_font;
    f32 ref_size_px;
    f32 ref_raise_px;
    f32 ref_before_px;
    Color ref_comma_color;
    f32 *glyph_slot;
};

// Um evento para o nó com foco, guardado em ui_begin e consumido na construção (ui_field.c).
typedef enum : u8 {
    UI_FIELD_EVENT_KEY,     // tecla que a UI não usou (key, mods)
    UI_FIELD_EVENT_TEXT,    // texto digitado (text)
    UI_FIELD_EVENT_PASTE,   // texto colado (text)
    UI_FIELD_EVENT_COMPOSE, // composição do IME (text; vazio = acabou)
    UI_FIELD_EVENT_PRESS,   // botão esquerdo pressionado no campo (position, clicks, mods)
    UI_FIELD_EVENT_DRAG,    // mouse arrastado com o botão pressionado no campo (position)
} UI_FieldEventKind;

typedef struct UI_FieldEvent {
    UI_FieldEventKind kind;
    bool taken; // já consumido (por ui_key_take ou pelo campo)
    Key key;
    u32 mods;
    u32 clicks; // PRESS: 1, ou 2 no duplo clique
    UI_Id id;   // o nó com o foco quando o evento chegou
    V2 position;
    Str8 text;
} UI_FieldEvent;

typedef struct UI_ImageBlock {
    Bitmap bitmap; // desenhada 1:1 a partir do canto do nó
    R_Corners radius;
    bool opaque;
} UI_ImageBlock;

typedef struct UI_IconBlock {
    const Font_Face *font;
    u32 glyph;
    f32 size_px; // tamanho do glifo, px inteiros
    f32 advance; // px
    f32 ascent;  // px, caixa do em acima da linha de base
    f32 descent; // px, abaixo
    Color color;
} UI_IconBlock;

// Uma lista virtual (ui_list_begin, ui_list.c): a altura de cada item, construído ou não. Os
// filhos do nó são os itens construídos, cada um com o seu índice (UI_Node.list_index).
typedef struct UI_ListBlock {
    f32 *heights; // px (as de ui_px), um por item
    u32 count;
    u32 pending; // o índice do próximo filho (ui_list_item); UINT32_MAX = nenhum
} UI_ListBlock;

struct UI_Node {
    UI_Node *parent;
    UI_Node *first_child;
    UI_Node *last_child;
    UI_Node *next_sibling;
    UI_CacheEntry *entry; // nullptr em nós anônimos
    UI_TextBlock *text;   // nullptr fora das folhas de texto
    UI_IconBlock *icon;   // nullptr fora das folhas de ícone
    UI_ImageBlock *image; // nullptr fora das folhas de imagem
    UI_ListBlock *list;   // lista virtual (ui_list_begin); nullptr nos outros
    u32 list_index;       // filho de uma lista virtual: o índice do item
    UI_PaintFn *paint;    // desenho próprio (ui_node_paint); nullptr = nenhum
    void *paint_user;
    const UI_Semantic *semantic; // ui_semantic (na arena da semântica); nullptr = nenhuma
    UI_Id id;
    UI_Id seed; // semente dos ids dos filhos: o próprio id ou o do ancestral não anônimo
    u32 flags;
    UI_Direction direction;
    UI_Align align[UI_AXIS_COUNT];       // posição dos filhos no espaço interno
    UI_Align float_align[UI_AXIS_COUNT]; // só FLOATING e ABSOLUTE
    bool grow_frozen;                    // temporário da distribuição dos GROW (passo 2)
    bool ring_inside;                    // anel de foco por dentro (UI_FocusRing.inside)
    bool ring_none;                      // sem anel (campo de texto: a borda dele mostra o foco)
    bool blocker;     // cobre o que está embaixo para o mouse sem interagir (a caixa de um modal)
    bool in_modal;    // dentro de uma camada (modal, popover): conta quando há modal aberto
    bool inert;       // camada saindo: desenhada, mas sem alvos do mouse nem parada de Tab
    bool scrim;       // véu de um modal: alvo UI_HIT_SCRIM
    UI_Cursor cursor; // ponteiro sobre o nó clicável
    f32 float_offset[UI_AXIS_COUNT]; // px, só FLOATING e ABSOLUTE
    f32 gap;                         // px
    f32 border;                      // px (inteiros, salvo UI_Style.border_fractional)
    Color background;
    Color border_color;
    bool backdrop;    // vidro (UI_Style.backdrop)
    R_Corners radius; // px
    f32 alpha;        // 1 − fade do estilo
    V2 translate;     // px do estilo, arredondados
    Rect ring_inset;  // px inteiros (x0 = esquerda, y0 = topo, x1 = direita, y1 = baixo)
    f32 ring_radius;  // px
    UI_AxisLayout axis[UI_AXIS_COUNT];
    V2 shift;      // passo 5: deslocamento acumulado (ancestrais + o próprio), px inteiros
    f32 opacity;   // passo 5: opacidade acumulada (ancestrais × alpha)
    Rect rect;     // passo 5: retângulo final, em pixels inteiros, já deslocado
    Rect clip;     // recorte em vigor para o nó (ancestrais; nos flutuantes, só a janela)
    Rect viewport; // nós que recortam: a área que recorta os filhos (rect menos a borda)
};

// ---- Texto moldado entre quadros (ui_text.c) ----------------------------------------------
// O run de um texto numa face e num tamanho, guardado de um quadro para o outro: duas gerações
// (a do quadro e a do anterior), cada uma com a própria arena e a própria tabela.

typedef struct UI_ShapeEntry UI_ShapeEntry;
struct UI_ShapeEntry {
    UI_ShapeEntry *next; // na mesma posição da tabela
    u64 hash;
    const Font_Face *font;
    f32 size_px;
    Str8 text;    // cópia, na arena da geração
    Font_Run run; // os glifos na arena da geração
};

typedef struct UI_ShapeGeneration {
    Arena *arena;
    UI_ShapeEntry **buckets;
    u32 bucket_count; // potência de 2
    u32 count;
} UI_ShapeGeneration;

// ---- Estado ------------------------------------------------------------------------------

struct UI_State {
    Arena *arena;         // permanente: o próprio estado, as entradas das tabelas e as tabelas
    Arena *targets_arena; // alvos do último layout; zerada a cada ui_end

    UI_Table nodes; // por id de nó
    UI_Table anims; // por (id, propriedade)

    // Texto moldado (ui_text.c): [shape_now] é a geração deste quadro; a outra, a do anterior.
    UI_ShapeGeneration shapes[2];
    u32 shape_now;
    u32 shape_hits;   // neste quadro: runs que vieram do cache (deste quadro ou do anterior)
    u32 shape_misses; // e os moldados de novo (font_shape)

    u64 frame_index; // quadro atual; o primeiro é 1
    bool in_frame;

    // Parâmetros do quadro.
    Arena *frame_arena;
    Font_Cache *font_cache;
    i32 width;
    i32 height;
    f32 scale;
    u64 now_us; // relógio do quadro, nunca menor que o do quadro anterior
    bool reduce_motion;
    Color focus_ring_color;
    Color scrollbar_color;
    Color scrollbar_active_color;
    Bitmap backdrop; // UI_FrameParams.backdrop
    V2 mouse;
    bool mouse_inside;

    // Pedidos do quadro à plataforma (UI_FrameResult).
    bool animating;
    u64 wake_at_us;
    bool text_input;      // um campo com o foco foi construído neste quadro
    Rect text_input_rect; // px: o cursor dele
    Str8 clipboard;       // copiado ou recortado neste quadro (arena do quadro)

    // Árvore do quadro (na arena do quadro).
    UI_Node *root;
    UI_Node *current; // nó aberto em que os próximos nós entram
    u32 depth;        // nós abertos além da raiz
    UI_TextBlock *first_text;
    UI_TextBlock *last_text;
    UI_Node **floating_queue; // flutuantes adiados para depois dos outros nós (desenho)
    u32 floating_queue_count;
    // Contagens do quadro, para dimensionar as listas de alvos.
    u32 clickable_count;
    u32 focusable_count;
    u32 scroll_count;
    u32 floating_count;
    u32 blocker_count;

    // Interação.
    UI_Id hover_id;
    UI_Id active_id;  // pressionado com o botão esquerdo, até soltar
    UI_Id clicked_id; // clique completo neste quadro
    UI_Id focus_id;
    bool focus_visible;
    // Os estados forçados do quadro (ui_force_signal); ui_begin os limpa.
    struct {
        UI_Id id;
        UI_Signal state;
    } forced[UI_FORCED_MAX];
    u32 forced_count;
    bool focus_reveal;       // trazer o nó focado para a área visível no fim do quadro
    UI_Node *focus_node;     // passo 5: o nó com o foco, se foi construído
    UI_Tween focus_fade;     // opacidade do anel: 0 → 1 quando o foco visível muda de nó
    UI_Id drag_id;           // contêiner cujo polegar está sendo arrastado
    f32 drag_origin_mouse_y; // px
    f32 drag_origin_scroll;  // px

    // Teclas, texto e mouse para o nó com foco (ui_field.c), na ordem: o que a UI não usou e
    // que um campo de texto ou ui_key_take consome na construção. Na arena do quadro.
    UI_FieldEvent *field_events;
    u32 field_event_count;
    u32 field_event_capacity;
    UI_Id press_id; // último botão esquerdo pressionado num campo: duplo clique
    u64 press_us;
    V2 press_position;
    u32 press_clicks;
    u32 press_word_begin; // a palavra do duplo clique: arrastar depois dele anda por palavras
    u32 press_word_end;
    UI_Id caret_id; // campo cujo cursor pisca desde caret_since_us (a última tecla)
    u64 caret_since_us;
    UI_Id compose_id; // campo da composição do IME em andamento
    u32 compose_len;
    u8 compose[UI_COMPOSE_MAX];

    // Camadas (ui_layers.c). As do quadro anterior valem para a entrada deste.
    UI_Node *portal_parent[UI_PORTAL_MAX]; // nó aberto antes de cada camada
    u32 portal_depth[UI_PORTAL_MAX];
    u32 portal_count;
    bool modal_built;  // um modal que não está saindo foi construído neste quadro
    bool modal_open;   // ...no quadro anterior
    bool layer_built;  // um modal de camada (ui_modal_begin), não um nó (ui_node_modal), neste
    bool layer_open;   // ...no quadro anterior
    bool modal_escape; // Esc neste quadro, com modal aberto e sem popover
    UI_Id popover_id;  // popover do quadro anterior (0 = nenhum) e o retângulo dele
    Rect popover_rect;
    UI_Id popover_built_id;     // popover deste quadro (passa a popover_id no fim)
    UI_Id popover_dismissed_id; // clique fora do popover neste quadro (consumido)
    UI_Id popover_escape_id;    // Esc com o popover aberto neste quadro (consumido)

    // Alvos do último layout, em targets_arena.
    UI_Hit *hits; // ordem de desenho: o último que contém o ponto está por cima
    u32 hit_count;
    u32 hit_capacity;
    UI_ScrollTarget *scroll_targets; // pré-ordem: descendentes depois dos ancestrais
    u32 scroll_target_count;
    u32 scroll_target_capacity;
    UI_Id *focus_order; // ordem de construção
    u32 focus_order_count;
    u32 focus_order_capacity;

    // A árvore semântica (ui_semantic.c), só com UI_FrameParams.semantics: as anotações e os
    // textos do quadro e, depois de ui_end, a árvore achatada, todos na arena dela (criada no
    // primeiro quadro que coleta, zerada a cada ui_begin).
    bool semantics;
    Arena *semantic_arena;
    u32 semantic_count;    // nós anotados neste quadro
    UI_AccessNode *access; // a árvore do último ui_end
    u32 access_count;
};

// ---- Utilitários de geometria ----------------------------------------------------------

// Arredonda para o pixel mais próximo (meio para cima). Diferente de roundf, não depende do
// sinal: deslocar o conteúdo por um número inteiro de pixels (rolagem) não muda o desenho.
static f32 ui_round(f32 x) { return floorf(x + 0.5f); }

// A geometria de tela nunca passa de 2^24 px (o mesmo teto do render): um tamanho ou deslocamento
// maior, ou infinito, calculado pelo app, é saturado nele.
#define UI_MAX_PX 16777216.0f

// dp → px para comprimentos; negativos e NaN viram 0, e o que passa do teto (infinito inclusive)
// fica em UI_MAX_PX (tamanhos calculados pelo app podem passar do ponto ao redimensionar a janela).
static f32 ui_px(const UI_State *ui, f32 dp)
{
    return dp > 0.0f ? MIN(dp * ui->scale, UI_MAX_PX) : 0.0f;
}

// f32 → i32 para os pixels que o desenho entrega ao render, saturado em ±2^30 (NaN vira 0): as
// posições do layout são somas de tamanhos e podem passar do que um i32 guarda, e a conversão de um
// valor fora da faixa seria comportamento indefinido.
static i32 ui_i32(f32 x)
{
    constexpr f32 limit = 1073741824.0f;
    return x >= -limit ? (x <= limit ? (i32) x : (i32) limit) : (x < -limit ? -(i32) limit : 0);
}

// dp → px inteiros, no mínimo 1 px: espessuras que precisam ser nítidas (bordas, anel de foco,
// polegar da barra de rolagem).
static f32 ui_px_crisp(const UI_State *ui, f32 dp)
{
    return dp > 0.0f ? MAX(1.0f, ui_round(ui_px(ui, dp))) : 0.0f;
}

// Deslocamento de um item dentro de uma sobra `free` (pode ser negativa) conforme o alinhamento.
static f32 ui_align_offset(UI_Align align, f32 free)
{
    switch (align) {
    case UI_ALIGN_START:
        return 0.0f;
    case UI_ALIGN_CENTER:
        return free * 0.5f;
    case UI_ALIGN_END:
        return free;
    }
    UNREACHABLE();
}

static Rect ui_rect_inset(Rect rect, f32 amount)
{
    Rect inset = {rect.x0 + amount, rect.y0 + amount, rect.x1 - amount, rect.y1 - amount};
    inset.x1 = MAX(inset.x1, inset.x0);
    inset.y1 = MAX(inset.y1, inset.y0);
    return inset;
}

static Rect ui_rect_offset(Rect rect, V2 offset)
{
    return (Rect) {rect.x0 + offset.x, rect.y0 + offset.y, rect.x1 + offset.x, rect.y1 + offset.y};
}

// Rolagem máxima (px inteiros) de um conteúdo de altura `content` numa área de altura
// `visible`. Sobras de menos de meio pixel não rolam: arredondadas, já cabem.
static f32 ui_scroll_limit(f32 content, f32 visible)
{
    return MAX(0.0f, ui_round(content - visible));
}

// ---- Partes ---------------------------------------------------------------------------

// Desenho do cursor e da seleção de um campo (ui_field.c), chamados pelo desenho do texto.
static void ui_field_draw_selection(R_Frame *render, const UI_Node *node);
static void ui_field_draw_caret(UI_State *ui, R_Frame *render, const UI_Node *node);
static void ui_semantic_begin(UI_State *ui, bool on);
static void ui_semantic_text(UI_State *ui, UI_TextBlock *block, Str8 text);
static void ui_semantic_collect(UI_State *ui);

#include "ui/ui_core.c"
#include "ui/ui_anim.c"
#include "ui/ui_text.c"
#include "ui/ui_layout.c"
#include "ui/ui_draw.c"
#include "ui/ui_input.c"
#include "ui/ui_field.c"
#include "ui/ui_layers.c"
#include "ui/ui_list.c"
#include "ui/ui_semantic.c"

// ---- Ciclo do quadro --------------------------------------------------------------------

void ui_begin(UI_State *ui, const UI_FrameParams *params)
{
    ASSERT(ui != nullptr && params != nullptr);
    ASSERT(!ui->in_frame && "ui_begin sem o ui_end do quadro anterior");
    ASSERT(params->arena != nullptr && params->font_cache != nullptr && params->input != nullptr);
    ASSERT(params->width >= 0 && params->height >= 0);
    ASSERT(params->scale > 0.0f && isfinite(params->scale));

    // A rolagem guardada acompanha a escala: o mesmo trecho do conteúdo continua à vista.
    f32 scale_ratio = ui->scale > 0.0f ? params->scale / ui->scale : 1.0f;
    if (scale_ratio != 1.0f) {
        ui->drag_id = 0; // a geometria do arraste mudou com a escala
    }

    ui->frame_index++;
    ui->in_frame = true;
    ui->forced_count = 0;
    ui->frame_arena = params->arena;
    ui->font_cache = params->font_cache;
    ui->width = params->width;
    ui->height = params->height;
    ui->scale = params->scale;
    ui->now_us = MAX(ui->now_us, params->time_us); // o relógio nunca volta
    ui->reduce_motion = params->reduce_motion;
    ui->focus_ring_color = params->focus_ring;
    ui->scrollbar_color = params->scrollbar;
    ui->scrollbar_active_color = params->scrollbar_active;
    ui->backdrop = params->backdrop;
    ui->animating = false;
    ui->wake_at_us = 0;
    ui->text_input = false;
    ui->text_input_rect = (Rect) {0};
    ui->clipboard = (Str8) {0};
    ui->modal_built = false;
    ui->layer_built = false;
    ui->modal_escape = false;
    ui->popover_built_id = 0;
    ui->popover_dismissed_id = 0;
    ui->popover_escape_id = 0;
    ui_semantic_begin(ui, params->semantics);

    font_cache_begin_frame(params->font_cache);
    ui_shape_begin(ui);
    ui_cache_collect(ui, scale_ratio);
    ui_input_process(ui, params->input);
    ui_tree_begin(ui);
}

void ui_end(UI_State *ui, R_Frame *render, UI_FrameResult *result)
{
    ASSERT(ui != nullptr && render != nullptr && result != nullptr);
    ASSERT(ui->in_frame && "ui_end sem ui_begin");
    ASSERT(ui->current == ui->root && "ui_node_begin sem o ui_node_end correspondente");
    ASSERT(ui->portal_count == 0 && "ui_modal_begin ou ui_popover_begin sem o _end");

    ui_targets_begin(ui);
    ui_layout(ui); // passos 1 a 5; o passo 5 refaz a ordem do Tab
    if (ui->popover_built_id != 0) {
        // Onde o popover ficou: um clique fora dele no próximo quadro o fecha.
        const UI_CacheEntry *popover = ui_cache_find(ui, ui->popover_built_id);
        ui->popover_rect = popover != nullptr ? popover->rect : (Rect) {0};
    }

    // O foco some junto com o nó (ou quando ele deixa de ser focável).
    if (ui->focus_id != 0 && !ui_focus_find(ui, ui->focus_id, nullptr)) {
        ui_focus_change(ui, 0, false);
    }
    // Foco vindo do teclado: o nó vem para a área visível (anima a partir do próximo quadro).
    if (ui->focus_reveal && ui->focus_node != nullptr) {
        ui_focus_reveal(ui, ui->focus_node);
    }
    ui->focus_reveal = false;

    ui_draw_tree(ui, render); // comandos de desenho e alvos do mouse
    ui_semantic_collect(ui);  // com os retângulos e o foco finais

    // Hover com o layout novo: se mudou, o quadro desenhado já nasceu defasado. Um clique
    // também: quem o trata durante a construção muda o que já foi declarado neste quadro.
    const UI_Hit *hover_hit = ui_hover_hit(ui);
    UI_Id hover = hover_hit != nullptr ? hover_hit->id : 0;
    *result = (UI_FrameResult) {
        .cursor = hover_hit != nullptr ? hover_hit->cursor : UI_CURSOR_DEFAULT,
        .animating = ui->animating || hover != ui->hover_id || ui->clicked_id != 0,
        .wake_at_us = ui->wake_at_us,
        .text_input = ui->text_input,
        .text_input_rect = ui->text_input_rect,
        .clipboard = ui->clipboard,
    };
    ui->modal_open = ui->modal_built;
    ui->layer_open = ui->layer_built;
    ui->popover_id = ui->popover_built_id;

    ui->in_frame = false;
    ui->root = nullptr; // a árvore morre com a arena do quadro
    ui->current = nullptr;
    ui->focus_node = nullptr;
}

u32 ui_targets(const UI_State *ui, UI_Target *out, u32 capacity)
{
    ASSERT(ui != nullptr && (out != nullptr || capacity == 0));
    u32 count = 0;
    for (u32 i = 0; i < ui->hit_count; i++) {
        const UI_Hit *hit = &ui->hits[i];
        if (hit->kind == UI_HIT_NODE && !rect_is_empty(hit->rect)) {
            if (count < capacity) {
                out[count] = (UI_Target) {
                    .id = hit->id,
                    .rect = hit->rect,
                    .flags = UI_NODE_CLICKABLE | (hit->focusable ? UI_NODE_FOCUSABLE : 0u),
                };
            }
            count++;
        }
    }
    for (u32 i = 0; i < ui->scroll_target_count; i++) {
        const UI_ScrollTarget *target = &ui->scroll_targets[i];
        if (!rect_is_empty(target->rect)) {
            if (count < capacity) {
                out[count] =
                    (UI_Target) {.id = target->id, .rect = target->rect, .flags = UI_NODE_SCROLL_Y};
            }
            count++;
        }
    }
    return count;
}
