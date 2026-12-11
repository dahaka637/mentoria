// cronograma_dados.c — o que a tela Cronograma sabe sobre um dia e seus blocos, sem desenhar nada:
// as medidas (dp), o modo de cada bloco (o que o dia permite), as contagens do dia, os tempos, o
// texto de uma conclusão e o aberto ou recolhido de cada bloco (só durante a sessão).
//
// Nenhum texto de plano mora aqui: tudo vem do banco (app_data.c lê uma semana por vez).

// ---- Medidas (dp) ------------------------------------------------------------------------------
// O desenho (docs/design-visual.md, "Cronograma"): o cabeçalho com o progresso do dia, a faixa da
// semana numa moldura, e cada bloco num cartão com a lombada e o número na cor da matéria; aberto,
// as seções do bloco penduradas numa linha do tempo.

#define CRONO_HEADER_H             64.0f // o cabeçalho da tela (ladrilho, título e progresso)
#define CRONO_HEADER_H_COMPACT     52.0f
#define CRONO_HEADER_TILE          56.0f
#define CRONO_HEADER_TILE_SMALL    44.0f
#define CRONO_PROGRESS_W           380.0f // o bloco "Progresso do dia" à direita
#define CRONO_PROGRESS_W_SMALL     220.0f
#define CRONO_STRIP_HEIGHT         84.0f
#define CRONO_STRIP_HEIGHT_COMPACT 66.0f
#define CRONO_ARROW                32.0f // alvo das setas da faixa
#define CRONO_HEAD                 78.0f // cabeçalho do bloco
#define CRONO_HEAD_COMPACT         62.0f
#define CRONO_BLOCK_GAP            14.0f
#define CRONO_BLOCK_GAP_COMPACT    10.0f
#define CRONO_CARD_RADIUS          12.0f
#define CRONO_SPINE_X              18.0f // a lombada da matéria
#define CRONO_BADGE                46.0f // o ladrilho com o ícone do tipo do bloco
#define CRONO_BADGE_COMPACT        38.0f
#define CRONO_NODE                 38.0f // o ícone de uma seção na linha do tempo
#define CRONO_NODE_COMPACT         32.0f
#define CRONO_BODY_TOP             20.0f
#define CRONO_BODY_BOTTOM          24.0f
#define CRONO_SECTION_HEAD         38.0f // título da seção e o resumo à direita
#define CRONO_SECTION_GAP          22.0f
#define CRONO_TOPIC_ROW            30.0f // "Tópicos do dia": uma linha com o marcador
#define CRONO_LIST_PAD             10.0f // folga de cima e de baixo da lista de tópicos
#define CRONO_MATERIAL_ROW         74.0f // material: prévia, título, apoio, ação e a caixa
#define CRONO_MATERIAL_ROW_COMPACT 64.0f
#define CRONO_BATTERY_ROW          72.0f // uma linha de trabalho: glifo, título, estado, ação
#define CRONO_BATTERY_GAP          0.0f  // as linhas de uma caixa (a divisória as separa)
#define CRONO_DISC_ROW             72.0f // uma discursiva, a mesma linha de trabalho
#define CRONO_NOTE_ROW             62.0f // uma nota de revisão
#define CRONO_SIM_CARD             72.0f // a prova, a mesma linha de trabalho
#define CRONO_SIM_REVIEW           72.0f // a revisão do simulado
#define CRONO_EMPTY_ROW            52.0f // "Sem materiais" etc. dentro de uma seção
#define CRONO_ITEM_BUTTON          36.0f // altura dos botões das linhas

// As colunas do cartão de um bloco (cabeçalho e corpo).

typedef struct Crono_HeadCols {
    f32 badge_x;  // o ladrilho do ícone do tipo
    f32 badge;    // lado dele
    f32 node_cx;  // centro do ladrilho = centro dos ícones da linha do tempo
    f32 title_x;  // o título; o conteúdo das seções começa aqui
    f32 right;    // a borda direita do conteúdo
    f32 chevron;  // centro da seta
    f32 seal_end; // borda direita do selo de estado
} Crono_HeadCols;

static Crono_HeadCols crono_head_cols(f32 width, bool compact)
{
    f32 badge = compact ? CRONO_BADGE_COMPACT : CRONO_BADGE;
    f32 badge_x = CRONO_SPINE_X + 4.0f + (compact ? 10.0f : 14.0f);
    Crono_HeadCols cols = {
        .badge_x = badge_x,
        .badge = badge,
        .node_cx = badge_x + badge * 0.5f,
        .title_x = badge_x + badge + (compact ? 14.0f : 18.0f),
        .right = width - (compact ? 18.0f : 24.0f),
        .chevron = width - (compact ? 26.0f : 32.0f),
    };
    cols.seal_end = cols.chevron - (compact ? 20.0f : 24.0f);
    return cols;
}

enum : u32 {
    CRONO_PROP_CHEVRON = 200,
    CRONO_PROP_LABEL,
    CRONO_PROP_NUMBER,
};

typedef enum : u8 {
    CRONO_MODE_TODAY,   // hoje, não concluído
    CRONO_MODE_DONE,    // concluído (os itens terminaram, ou o agente concluiu; também adiantado)
    CRONO_MODE_LATE,    // passado sem conclusão nem decisão: atrasado
    CRONO_MODE_DECIDED, // retomado noutro dia ou descartado pelo agente (de hoje ou do passado)
    CRONO_MODE_FUTURE,  // dia futuro
} Crono_Mode;

typedef struct Crono_Build {
    App *app;
    Db_CronoDay *day;
    i64 day_number;
    bool compact;
    f32 width; // a coluna
    App_CronoRow
        stop; // a parada do Tab do plano neste quadro (id ignorado; block UINT32_MAX = nenhuma)
    u32 row_capacity;
    // O bloco que está sendo desenhado e o que o agente ainda vai preparar nele (CRONO_PREP_*;
    // crono_block_waiting): o cabeçalho, os tópicos e as seções ficam em cinza, "aguardando".
    const Db_CronoBlock *block;
    u8 waiting;
    // A coluna do tempo previsto nos cabeçalhos do dia (crono_time_column), a mesma em todos para
    // os relógios ficarem alinhados: a largura do maior estado e a do maior "~1 h 30 min".
    f32 seal_column;
    f32 time_column;
} Crono_Build;

// ---- Dados -------------------------------------------------------------------------------------

static bool crono_block_done(const Db_CronoBlock *block) { return block->done_at.len > 0; }

// O agente decidiu o bloco: retomou noutro dia (a origem de outro bloco) ou descartou. Só um bloco
// de hoje ou de um dia que passou pode ser decidido.
static bool crono_block_decided(const Db_CronoBlock *block)
{
    return block->moved_to.len > 0 || block->discard_reason.len > 0;
}

// O modo do bloco sem olhar a conclusão (o que ele seria aberto): decidido, futuro, atrasado ou
// hoje.
static Crono_Mode crono_open_mode(const App *app, i64 day, const Db_CronoBlock *block)
{
    if (crono_block_decided(block)) {
        return CRONO_MODE_DECIDED;
    }
    if (day > app->today) {
        return CRONO_MODE_FUTURE;
    }
    return day < app->today ? CRONO_MODE_LATE : CRONO_MODE_TODAY;
}

// O modo com a conclusão: concluído vale em qualquer dia (os itens de um bloco futuro podem
// terminar antes dele).
static Crono_Mode crono_mode(const App *app, i64 day, const Db_CronoBlock *block)
{
    return crono_block_done(block) ? CRONO_MODE_DONE : crono_open_mode(app, day, block);
}

// O bloco aparece no dia dele: nem a atividade adicional (o shortcut de crono_day_counts) nem o
// superado, o retomado noutro dia ou descartado sem estudo registrado nele (db_load_crono). O
// plano mudou: o bloco vive no que o retoma, ou saiu do plano. O registro continua no banco. O
// decidido com estudo registrado fica, com o selo dele: é o registro do dia.
static bool crono_block_shown(const Db_CronoBlock *block)
{
    return !block->extra && !block->superseded;
}

// Algum bloco do dia foi superado: o plano do dia mudou depois de escrito.
static bool crono_day_superseded(const Db_CronoDay *day)
{
    for (u32 i = 0; day->planned && i < day->block_count; i++) {
        if (day->blocks[i].superseded) {
            return true;
        }
    }
    return false;
}

// O dia teve plano, mas todos os blocos dele foram superados (os adicionais à parte): sem plano a
// mostrar, ele é o dia sem plano (crono_empty_day), não a folga.
static bool crono_day_replanned(const Db_CronoDay *day)
{
    bool any = false;
    for (u32 i = 0; day->planned && i < day->block_count; i++) {
        if (crono_block_shown(&day->blocks[i])) {
            return false;
        }
        any = any || !day->blocks[i].extra;
    }
    return any;
}

// Índice da matéria `key` (chave completa) no cargo ativo; -1 se não há.
static i32 crono_materia_index(const App *app, Str8 key)
{
    for (u32 i = 0; app->has_cargo && i < app->cargo.materia_count; i++) {
        if (str8_equal(app->cargo.materias[i].key, key)) {
            return (i32) i;
        }
    }
    return -1;
}

// A linha "No edital" de um tópico existe: ligações a uma matéria inteira não viram linha.
static bool crono_topic_listed(const App *app, const Db_CronoTopic *topic)
{
    return crono_materia_index(app, topic->key) < 0;
}

// O que o corpo de um bloco mostra (cronograma_corpo.c): o estudo (tópicos, materiais, questões),
// a revisão (tópicos para marcar e as notas deles) ou o simulado (a prova e a revisão dela).
typedef enum : u8 {
    CRONO_KIND_STUDY,
    CRONO_KIND_REVIEW,
    CRONO_KIND_SIMULADO,
} Crono_Kind;

static Crono_Kind crono_kind(const Db_CronoBlock *block)
{
    if (str8_equal(block->type, S8("revisao"))) {
        return CRONO_KIND_REVIEW;
    }
    return str8_equal(block->type, S8("simulado")) ? CRONO_KIND_SIMULADO : CRONO_KIND_STUDY;
}

// A cor da linha do tempo e dos ícones das seções: neutra (a estrutura não é verde); violeta na
// revisão.
static Color crono_kind_color(const App *app, Crono_Kind kind)
{
    return kind == CRONO_KIND_REVIEW ? app->theme->review : app->theme->text_muted;
}

// A cor da matéria do bloco (a lombada e o ladrilho do ícone); sem matéria única, o violeta no
// simulado (a prova de todas) e neutra nos outros.
static Color crono_block_color(const App *app, const Db_CronoBlock *block)
{
    i32 m = block->materia.len > 0 ? crono_materia_index(app, block->materia) : -1;
    if (m < 0) {
        return crono_kind(block) == CRONO_KIND_SIMULADO ? app->theme->review
                                                        : app->theme->text_faint;
    }
    return app->theme->subjects[app->materias[m].color % APP_SUBJECT_COLOR_COUNT];
}

// O tópico pode ser aberto no Edital (a chave ainda está no edital ativo).
static bool crono_topic_linked(const App *app, const Db_CronoTopic *topic)
{
    return topic->name.len > 0 && app_materia_of(app, topic->key) >= 0;
}

static u32 crono_listed_topics(const App *app, const Db_CronoBlock *block)
{
    u32 count = 0;
    for (u32 i = 0; i < block->topic_count; i++) {
        count += crono_topic_listed(app, &block->topics[i]) ? 1u : 0u;
    }
    return count;
}

// O último trecho de uma chave ("lei-8112" de ".../lei-8112").
static Str8 crono_key_tail(Str8 key)
{
    u64 slash = key.len;
    while (slash > 0 && key.data[slash - 1] != '/') {
        slash--;
    }
    return str8_skip(key, slash);
}

// O bloco lista os tópicos do edital ("Tópicos do dia", linhas do teclado): só o de estudo; no de
// revisão os tópicos só escolhem as notas, e o simulado é a prova inteira.
static bool crono_lists_topics(const Db_CronoBlock *block)
{
    return crono_kind(block) == CRONO_KIND_STUDY;
}

// O tempo de estudo (segundos) do dia de estudo `day`, da semana carregada (v_tempo_estudo).
static i64 crono_day_study(const App *app, i64 day)
{
    i64 index = day - app->crono_week;
    return index >= 0 && index < 7 ? app->crono_study[index] : 0;
}

// O que o selo de um bloco concluído diz: "Concluído às 19:52" (no dia do bloco) ou "Concluído em
// 17/11" (depois), e a cauda " · 52 min" com o tempo de estudo do bloco (vazia sem). O instante
// vem como "AAAA-MM-DD HH:MM:SS".
typedef struct Crono_DoneText {
    Str8 label;
    Str8 tail;
} Crono_DoneText;

static Crono_DoneText crono_done_text(Arena *arena, const Db_CronoDay *day,
                                      const Db_CronoBlock *block, i64 study_seconds)
{
    Crono_DoneText text = {.label = S8("Concluído")};
    Str8 at = block->done_at;
    if (at.len >= 16 && at.data[10] == ' ' && at.data[13] == ':') {
        Str8 date = str8_prefix(at, 10);
        Str8 hour = str8_substr(at, 11, 16);
        if (str8_equal(date, day->date)) {
            text.label =
                str8_fmt(arena, "Concluído às %.*s", (int) hour.len, (const char *) hour.data);
        } else {
            text.label = str8_fmt(arena, "Concluído em %c%c/%c%c", at.data[8], at.data[9],
                                  at.data[5], at.data[6]);
        }
    }
    i64 minutes = study_seconds / 60;
    if (minutes > 0) {
        Str8 time = app_format_minutes(arena, minutes);
        text.tail = str8_fmt(arena, " · %.*s", (int) time.len, (const char *) time.data);
    }
    return text;
}

// Números do dia. Só os blocos que a tela mostra contam no progresso (crono_block_shown): nem os
// adicionais nem os superados.
// shortcut: as atividades adicionais não aparecem mais na tela (docs/design-visual.md,
// "Cronograma"), e um dia só com elas é mostrado como folga.
typedef struct Crono_DayCounts {
    u32 blocks;  // blocos que não são adicionais
    u32 done;    // deles, concluídos
    i64 minutes; // previstos nesses blocos
    // As baterias de questões desses blocos (db_load_crono_links).
    u32 questions;         // questões nelas
    u32 questions_done;    // feitas
    u32 questions_correct; // certas na primeira tentativa de cada uma
} Crono_DayCounts;

static Crono_DayCounts crono_day_counts(App *app, const Db_CronoDay *day)
{
    Crono_DayCounts counts = {0};
    for (u32 i = 0; i < day->block_count; i++) {
        const Db_CronoBlock *block = &day->blocks[i];
        if (!crono_block_shown(block)) {
            continue;
        }
        counts.blocks++;
        counts.done += crono_block_done(block) ? 1u : 0u;
        counts.minutes += block->minutes;
        const Db_CronoBlockLinks *links = app_crono_links(app, day->date, block->key);
        for (u32 k = 0; links != nullptr && k < links->battery_count; k++) {
            counts.questions += app_battery_items(&links->batteries[k]);
            counts.questions_done += app_battery_answered(&links->batteries[k]);
            counts.questions_correct += app_battery_correct(&links->batteries[k]);
        }
    }
    return counts;
}

// ---- Aberto e recolhido (só durante a sessão) ---------------------------------------------------

static App_CronoOpen *crono_open_find(App *app, i64 day, Str8 key)
{
    for (App_CronoOpen *node = app->crono_open; node != nullptr; node = node->next) {
        if (node->day == day && str8_equal(node->key, key)) {
            return node;
        }
    }
    return nullptr;
}

static void crono_open_push(App *app, i64 day, Str8 key, bool open)
{
    App_CronoOpen *node = PUSH_STRUCT(app->crono_keep_arena, App_CronoOpen);
    *node = (App_CronoOpen) {
        .next = app->crono_open,
        .day = day,
        .key = str8_copy(app->crono_keep_arena, key),
        .open = open,
    };
    app->crono_open = node;
}

static bool crono_is_open(App *app, i64 day, const Db_CronoBlock *block)
{
    App_CronoOpen *node = crono_open_find(app, day, block->key);
    return node != nullptr && node->open;
}

static void crono_set_open(App *app, i64 day, const Db_CronoBlock *block, bool open)
{
    App_CronoOpen *node = crono_open_find(app, day, block->key);
    if (node != nullptr) {
        node->open = open;
    } else {
        crono_open_push(app, day, block->key, open);
    }
}
