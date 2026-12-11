// materia.c — uma matéria aberta na aba Edital, dentro do cartão dela na lista (edital.c; várias
// abertas ao mesmo tempo; docs/design-visual.md, "Edital"): a árvore real do conteúdo programático.
//
// Cada filho direto da matéria é uma caixa: um assunto com subitens abre e fecha (acordeão,
// lembrado no banco); um assunto sem subitens é um tópico no próprio cabeçalho ("folha no 1º
// nível"). Dentro de um assunto aberto, cada linha é um tópico (o marcador do estado) ou um tópico
// com subitens, que também abre e fecha; o recuo para de crescer no nível 4. Depois do nome, os
// indicadores discretos (a nota e as questões do item); à direita de cada linha, em colunas: o
// estado do estudo (Não estudado, Em progresso · 2/5 ou Estudado), as questões feitas e o acerto;
// no assunto, o andamento e "3 de 8". O estudado é do agente: a tela só mostra, e o tópico em
// partes (migração 55) mostra quantas o agente já deu por estudadas. O tópico com notas, materiais
// ou questões tem o menu de contexto (o clique direito, ou o Enter pelo teclado; app_menu.c).
//
// Os cliques e o teclado do quadro são resolvidos antes de as árvores serem construídas, com a
// tabela de linhas do quadro anterior (App.rows, as linhas de todas as matérias abertas, cada uma
// com a sua): a lista inteira já sai com o estado novo. O teclado é o de uma árvore com foco
// itinerante: uma só parada de Tab por matéria (App_Materia.focus).

static bool app_menu_open_item(App *app, const Db_Item *item, V2 at); // app_menu.c

// As colunas da direita terminam em rx = largura − 20.
#define MATERIA_RIGHT_PAD 20.0f
#define MATERIA_HEAD      50.0f // o cabeçalho de um assunto
// As colunas da direita: o estudo, as respondidas e o acerto, alinhados à direita, com 16 entre
// elas e um cabeçalho de 32 dp no começo do corpo (o que cada coluna conta).
#define MATERIA_ACC_W     144.0f // o acerto ("66%"; no cabeçalho, "Acerto · meta 80%")
#define MATERIA_QUEST_W   88.0f  // as respondidas ("6")
#define MATERIA_STATUS_W  144.0f // o estudo: o estado em texto ou a barra de 72 e "3 de 8"
#define MATERIA_COLS_GAP  16.0f
#define MATERIA_COLS_HEAD 32.0f // o cabeçalho das colunas

// No compacto, as colunas encolhem para o nome ter espaço: 112, 80 e 104 com 12 entre elas, e o
// recuo da árvore desce a 24 por nível.
typedef struct Materia_ColWidths {
    f32 status, quest, acc, gap;
} Materia_ColWidths;

static Materia_ColWidths materia_col_widths(const App *app)
{
    return app->layout.compact
               ? (Materia_ColWidths) {.status = 112.0f, .quest = 80.0f, .acc = 104.0f, .gap = 12.0f}
               : (Materia_ColWidths) {.status = MATERIA_STATUS_W,
                                      .quest = MATERIA_QUEST_W,
                                      .acc = MATERIA_ACC_W,
                                      .gap = MATERIA_COLS_GAP};
}

static f32 materia_indent(const App *app) { return app->layout.compact ? 24.0f : APP_LEVEL_INDENT; }

enum : u32 {
    MATERIA_PROP_LABEL = 100, // fora das propriedades dos widgets
    MATERIA_PROP_CHEVRON,
};

typedef struct Materia_Build {
    App *app;
    i32 index;
    App_Materia *materia;
    f32 width;      // largura das caixas dos assuntos
    f32 rx;         // largura − 20: referência da coluna da direita
    bool bar;       // as colunas da direita (caixas de pelo menos 700 dp)
    bool questions; // as colunas das questões feitas e do acerto (a opção do rodapé do Edital)
    Db_Item *focus; // a linha que é a parada do Tab (sempre visível)
    u32 row_capacity;
    bool live; // a matéria está aberta (fechando, as linhas saem das setas e dos cliques)
} Materia_Build;

// ---- Alturas (saem dos dados e das linhas dos nomes, medidas uma vez por largura) -------------

#define MATERIA_LINE 22.0f // cada linha a mais de um nome que quebra

// A altura a mais do nome de `item` em várias linhas (Db_Item.lines, materia_measure).
static f32 materia_name_extra(const Db_Item *item)
{
    return MATERIA_LINE * (f32) (MAX(item->lines, 1u) - 1u);
}

static f32 materia_row_height(const Db_Item *item)
{
    return (item->note.len > 0 ? APP_ROW_NOTE_HEIGHT : APP_ROW_HEIGHT) + materia_name_extra(item);
}

static f32 materia_head_height(const Db_Item *group)
{
    return MATERIA_HEAD + materia_name_extra(group);
}

// Um assunto sem subitens com descrição (a nota do edital, como a de Atualidades): abre e fecha
// como os outros, mostrando a descrição inteira embaixo em vez de cortá-la ao lado do nome.
static bool materia_note_body(const Db_Item *item, const Db_Item *parent)
{
    return parent == nullptr && item->child_count == 0 && item->note.len > 0;
}

// O item está aberto: o com subitens pelo banco (app_item_is_open); o assunto com descrição só
// durante a sessão (Db_Item.open em memória: não é gravado).
static bool materia_expanded(const Db_Item *item)
{
    return item->child_count > 0 ? app_item_is_open(item) : item->open > 0;
}

// Linhas de `item` aberto, com os tópicos de dentro no estado final (aberto ou fechado).
static f32 materia_rows_full(const Db_Item *item)
{
    f32 height = 0.0f;
    for (u32 i = 0; i < item->child_count; i++) {
        const Db_Item *child = &item->children[i];
        height += materia_row_height(child);
        if (app_item_is_open(child)) {
            height += materia_rows_full(child);
        }
    }
    return height;
}

// Corpo aberto de um assunto: 8 + [nota do grupo 32] + linhas + 8.
static f32 materia_body_full(const Db_Item *group)
{
    f32 note = group->note.len > 0 ? APP_GROUP_NOTE_HEIGHT : 0.0f;
    return 2.0f * APP_BODY_PAD + note + materia_rows_full(group);
}

// Os assuntos de uma matéria aberta, com os de dentro no estado final (a descrição de um assunto
// folha, que quebra conforme a largura, fica de fora: a conta serve à rolagem e ao ritmo).
static f32 materia_groups_full(const Db_Item *materia)
{
    f32 height = MATERIA_COLS_HEAD; // o cabeçalho das colunas
    for (u32 i = 0; i < materia->child_count; i++) {
        const Db_Item *group = &materia->children[i];
        height += materia_head_height(group) + (i > 0 ? 1.0f : 0.0f); // a divisória entre eles
        if (app_item_is_open(group)) {
            height += materia_body_full(group);
        }
    }
    return height;
}

// Fração aberta (animada) de um item com filhos de altura final `height`.
static f32 materia_reveal(App *app, UI_Id id, const Db_Item *item, f32 height)
{
    bool open = materia_expanded(item);
    return ui_anim_f32(app->ui, id, APP_PROP_REVEAL, open ? 1.0f : 0.0f,
                       app_reveal_motion(open, height));
}

// Linhas de `item` na altura deste quadro (tópicos de dentro abrindo ou fechando).
static f32 materia_rows_now(App *app, const Db_Item *item)
{
    f32 height = 0.0f;
    for (u32 i = 0; i < item->child_count; i++) {
        const Db_Item *child = &item->children[i];
        height += materia_row_height(child);
        if (child->child_count > 0) {
            f32 reveal = materia_reveal(app, ui_id_in(app->materia_scope, child->key), child,
                                        materia_rows_full(child));
            if (reveal > 0.0f) {
                height += reveal * materia_rows_now(app, child);
            }
        }
    }
    return height;
}

// ---- Foco itinerante -------------------------------------------------------------------------

// A parada do Tab: a linha lembrada ou, se ela está dentro de um item fechado, o item fechado
// mais alto acima dela; sem linha lembrada, o primeiro assunto.
static Db_Item *materia_visible_focus(App *app, i32 index)
{
    App_Materia *materia = &app->materias[index];
    Db_Item *focus = materia->focus;
    if (focus == nullptr) {
        return materia->item->child_count > 0 ? &materia->item->children[0] : nullptr;
    }
    Db_Item *result = focus;
    for (Db_Item *p = app_item_parent(app, index, focus); p != nullptr;
         p = app_item_parent(app, index, p)) {
        if (!app_item_is_open(p)) {
            result = p;
        }
    }
    return result;
}

static i32 materia_row_find(const App *app, const Db_Item *item)
{
    for (u32 i = 0; i < app->row_count; i++) {
        if (app->rows[i].item == item) {
            return (i32) i;
        }
    }
    return -1;
}

// Leva o foco (visível, como o do teclado) à linha `row` da tabela do quadro anterior.
static void materia_focus_row(App *app, u32 row)
{
    app->materias[app->rows[row].materia].focus = app->rows[row].item;
    ui_focus_set(app->ui, app->rows[row].id, true);
}

// A matéria do foco: a do cartão ou a da linha da árvore com o foco; -1 se o foco está fora.
static i32 materia_focused(const App *app)
{
    UI_Id focused = ui_focus_id(app->ui);
    if (focused == 0 || !app->has_cargo) {
        return -1;
    }
    for (u32 i = 0; i < app->cargo.materia_count; i++) {
        if (app->card_ids[i] == focused) {
            return (i32) i;
        }
    }
    for (u32 i = 0; i < app->row_count; i++) {
        if (app->rows[i].id == focused) {
            return app->rows[i].materia;
        }
    }
    return -1;
}

// A matéria de que o teclado fala (Esc): a do foco ou, sem foco numa matéria, a única aberta; -1
// se nenhuma.
static i32 materia_target(const App *app)
{
    i32 index = materia_focused(app);
    if (index >= 0) {
        return index;
    }
    u32 open = 0;
    for (u32 i = 0; i < app->cargo.materia_count; i++) {
        if (app_materia_open(app, (i32) i)) {
            open++;
            index = (i32) i;
        }
    }
    return open == 1 ? index : -1;
}

// ---- Mudanças ---------------------------------------------------------------------------------

// Abre ou fecha a linha `row` (com filhos). Ao abrir, se o fim do que abre cairia abaixo da
// janela, a página rola junto o mínimo necessário, sem levar o cabeçalho acima do topo.
static void materia_toggle_open(App *app, const App_TreeRow *row)
{
    Db_Item *item = row->item;
    bool open = !materia_expanded(item);
    if (item->child_count > 0) {
        app_set_open(app, item, open);
    } else {
        item->open = open ? 1 : 0; // o assunto com descrição: só na sessão
    }
    if (open) {
        f32 body = row->parent == nullptr ? materia_body_full(item) : materia_rows_full(item);
        app_scroll_reveal(app, row->id, body);
    }
}

// Clique (ou Enter/Espaço) numa linha: abre ou fecha a que tem filhos ou descrição.
static void materia_activate(App *app, const App_TreeRow *row)
{
    if (row->item->child_count > 0 || materia_note_body(row->item, row->parent)) {
        materia_toggle_open(app, row);
    }
    app->materias[row->materia].focus = row->item;
}

// Os cliques do quadro, resolvidos sobre a tabela de linhas do quadro anterior.
static void materia_handle_clicks(App *app)
{
    UI_State *ui = app->ui;
    for (u32 i = 0; i < app->row_count; i++) {
        const App_TreeRow *row = &app->rows[i];
        if (!row->navigable) {
            continue; // a matéria está fechando
        }
        UI_Signal signal = ui_signal(ui, row->id);
        if (!signal.clicked) {
            continue;
        }
        materia_activate(app, row);
        if (row->item->child_count == 0 && !materia_note_body(row->item, row->parent) &&
            signal.focus_visible) {
            // O tópico pelo teclado: o Enter abre o menu dele, embaixo do nome. O mouse abre só
            // com o botão direito (edital_input): o esquerdo num tópico não faz nada além do foco.
            Rect rect = ui_rect(ui, row->id);
            (void) app_menu_open_item(app, row->item, v2(rect.x0 + 48.0f * app->scale, rect.y1));
        }
        if (!signal.focused) {
            ui_focus_set(ui, row->id, false); // a parada do Tab vai para a linha clicada
        }
    }
}

// Teclado da árvore (antes da UI): setas, Home e End com o foco numa linha. Devolve true se a
// tecla foi usada (e sai da entrada da UI).
static bool materia_handle_key(App *app, Key key)
{
    UI_Id focused = ui_focus_id(app->ui);
    i32 current = -1;
    for (u32 i = 0; i < app->row_count; i++) {
        if (app->rows[i].id == focused && app->rows[i].navigable) {
            current = (i32) i;
        }
    }
    if (current < 0) {
        return false;
    }
    const App_TreeRow *row = &app->rows[current];
    i32 index = row->materia;
    // Linhas navegáveis vizinhas, na mesma matéria.
    i32 previous = -1;
    i32 next = -1;
    i32 first = -1;
    i32 last = -1;
    for (u32 i = 0; i < app->row_count; i++) {
        if (!app->rows[i].navigable || app->rows[i].materia != index) {
            continue;
        }
        if (first < 0) {
            first = (i32) i;
        }
        last = (i32) i;
        if ((i32) i < current) {
            previous = (i32) i;
        } else if ((i32) i > current && next < 0) {
            next = (i32) i;
        }
    }
    // A árvore fica dentro do cartão da matéria na lista do Edital: acima da primeira linha está
    // o cartão dela; abaixo da última, o da matéria seguinte.
    UI_Id above = app->card_ids != nullptr ? app->card_ids[index] : 0;
    UI_Id below = app->card_ids != nullptr && (u32) index + 1u < app->cargo.materia_count
                      ? app->card_ids[index + 1]
                      : 0;
    switch (key) {
    case KEY_UP:
        if (previous >= 0) {
            materia_focus_row(app, (u32) previous);
        } else if (above != 0) {
            ui_focus_set(app->ui, above, true);
        }
        return true;
    case KEY_DOWN:
        if (next >= 0) {
            materia_focus_row(app, (u32) next);
        } else if (below != 0) {
            ui_focus_set(app->ui, below, true);
        }
        return true;
    case KEY_HOME:
        materia_focus_row(app, (u32) first);
        return true;
    case KEY_END:
        materia_focus_row(app, (u32) last);
        return true;
    case KEY_RIGHT:
        if (row->item->child_count > 0 || materia_note_body(row->item, row->parent)) {
            if (!materia_expanded(row->item)) {
                materia_toggle_open(app, row);
            } else if (next >= 0 && app->rows[next].parent == row->item) {
                materia_focus_row(app, (u32) next);
            }
        }
        return true;
    case KEY_LEFT:
        if (materia_expanded(row->item)) {
            materia_toggle_open(app, row);
        } else if (row->parent != nullptr) {
            i32 parent = materia_row_find(app, row->parent);
            if (parent >= 0) {
                materia_focus_row(app, (u32) parent);
            }
        } else if (above != 0) {
            ui_focus_set(app->ui, above, true); // do assunto fechado, sobe ao cartão da matéria
        }
        return true;
    default:
        return false;
    }
}

// ---- Construção ---------------------------------------------------------------------------------

static void materia_push_row(Materia_Build *b, UI_Id id, Db_Item *item, Db_Item *parent,
                             bool navigable)
{
    App *app = b->app;
    ASSERT(app->row_count < b->row_capacity);
    if (item == app->reveal_item) {
        // Aberta por uma linha "No edital" do Cronograma: a linha ganha o foco visível (o anel
        // fica até o próximo clique ou tecla) e vem para a tela.
        app->reveal_item = nullptr;
        ui_focus_set(app->ui, id, true);
    }
    app->rows[app->row_count++] = (App_TreeRow) {.id = id,
                                                 .item = item,
                                                 .parent = parent,
                                                 .materia = b->index,
                                                 .navigable = navigable && b->live};
}

// ---- Linhas: cor (o véu é app_row_veil) ---------------------------------------------------------

// Cor do rótulo de uma folha: concluída vai a muted (curto); de volta a text, rápido.
static Color materia_leaf_color(App *app, UI_Id id, bool done, bool hover)
{
    const App_Theme *theme = app->theme;
    bool muted = done && !hover;
    return ui_anim_color(app->ui, id, MATERIA_PROP_LABEL, muted ? theme->text_muted : theme->text,
                         ui_motion(muted ? UI_DURATION_SHORT : UI_DURATION_FAST));
}

// ---- O estudo de cada item ----------------------------------------------------------------------

// As colunas das questões aparecem: a opção do rodapé ligada e uma leitura boa do estudo (sem
// nenhuma, elas diriam "nada feito" sem saber; o cabeçalho diz que o desempenho não foi lido).
static bool materia_show_questions(const App *app)
{
    return !app->state.hide_questions && app->study_good;
}

// O que as colunas mostram de um item: as questões feitas e as certas, que o banco já soma sob o
// item (app_study_of: primeiras tentativas).
typedef struct Materia_Stats {
    u32 questions; // questões feitas (a soma, com subitens)
    u32 correct;   // e as certas
} Materia_Stats;

static Materia_Stats materia_stats(const App *app, const Db_Item *item)
{
    Materia_Stats stats = {0};
    const Db_ItemStudy *study = app_study_of(app, item->key);
    if (study == nullptr) {
        return stats;
    }
    stats.questions = study->done;
    stats.correct = study->done > 0 ? study->correct_first : 0;
    return stats;
}

// ---- As colunas da direita (referência do dono, 20/11) ---------------------
// Alinhadas da direita para a esquerda: o acerto, as respondidas e o estudo, separados pelo espaço
// (sem divisória), com o cabeçalho delas no começo do corpo. Sem o desempenho ("Mostrar
// desempenho" desligado) ou nas caixas estreitas (sem `bar`), só o estudo.

typedef struct Materia_Columns {
    f32 acc_right;    // a borda direita do acerto
    f32 quest_right;  // a das respondidas
    f32 status_right; // a do estudo
} Materia_Columns;

static Materia_Columns materia_cols(const Materia_Build *b)
{
    Materia_ColWidths w = materia_col_widths(b->app);
    Materia_Columns c = {.acc_right = b->rx};
    c.quest_right = c.acc_right - w.acc - w.gap;
    c.status_right = !b->bar || !b->questions ? b->rx : c.quest_right - w.quest - w.gap;
    return c;
}

// Um texto da coluna do estudo alinhado à direita em `right`, centrado em `cy`; devolve a borda
// esquerda dele.
static f32 materia_status_text(App *app, Str8 text, Color ink, bool strong, f32 right, f32 cy)
{
    UI_TextStyle style =
        app_text_style(strong ? app->fonts.medium : app->fonts.regular, APP_TYPE_META, ink);
    f32 w = app_measure(&style, text);
    app_text_fit(app, text, &style, right - w, app_baseline_center(app, cy - 10.0f, 20.0f, &style));
    return right - w;
}

// O estudo de um tópico (migração 64), em texto, sem pílula nem o ✓ (o marcador da esquerda já o
// tem): "Estudado" (verde) e, estudado de novo por inteiro, "Estudado ×2"; a volta em andamento no
// sálvia, "Em progresso · 2/5" na primeira e "2ª volta · 1/3" depois dela; ou "Não
// estudado" (muted).
static f32 materia_leaf_pill(App *app, const Db_Item *item, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    Color done = app_done_colors(theme).seal_text;
    if (item->volta_now > 0 && item->done) {
        Str8 text = str8_fmt(app->frame_arena, "%uª volta · %u/%u", (u32) item->volta_now,
                             (u32) item->parts_done, (u32) item->parts_total);
        return materia_status_text(app, text, theme->info, true, right, cy);
    }
    if (item->volta_now > 0) {
        Str8 text = str8_fmt(app->frame_arena, "Em progresso · %u/%u", (u32) item->parts_done,
                             (u32) item->parts_total);
        return materia_status_text(app, text, theme->info, true, right, cy);
    }
    if (item->done) {
        Str8 text = item->voltas > 1
                        ? str8_fmt(app->frame_arena, "Estudado ×%u", (u32) item->voltas)
                        : S8("Estudado");
        return materia_status_text(app, text, done, true, right, cy);
    }
    return materia_status_text(app, S8("Não estudado"), theme->text_muted, false, right, cy);
}

// O andamento de um item com subitens, na volta que ele acompanha (Db_Item.round): "Concluído"
// (verde; "Concluído ×2" estudado inteiro duas vezes), a barra de 72 e os tópicos com a volta
// completa ("3 de 5", numa largura fixa, para as barras se alinharem; a partir da 2ª volta, o
// número dela à esquerda, no sálvia), "Em progresso" (o sálvia; "2ª volta" depois da primeira) com
// algum tópico com a volta só em parte, ou "Não estudado".
static f32 materia_progress(App *app, UI_Id id, const Db_Item *item, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    if (item->leaf_count > 0 && app_item_complete(item)) {
        Str8 text = item->times > 1 ? str8_fmt(app->frame_arena, "Concluído ×%u", (u32) item->times)
                                    : S8("Concluído");
        return materia_status_text(app, text, app_done_colors(theme).seal_text, true, right, cy);
    }
    if (item->done_count == 0) {
        Str8 started = item->round > 1 ? str8_fmt(app->frame_arena, "%uª volta", (u32) item->round)
                                       : S8("Em progresso");
        return item->started_count > 0
                   ? materia_status_text(app, started, theme->info, true, right, cy)
                   : materia_status_text(app, S8("Não estudado"), theme->text_muted, false, right,
                                         cy);
    }
    UI_TextStyle count = app_text_style(app->fonts.medium, APP_TYPE_META, theme->text_muted);
    Str8 text = str8_fmt(app->frame_arena, "%u de %u", item->done_count, item->leaf_count);
    constexpr f32 COUNT = 64.0f;
    constexpr f32 BAR = 72.0f;
    app_text_box(app, text, &count, right - COUNT,
                 app_baseline_center(app, cy - 10.0f, 20.0f, &count), COUNT, UI_ALIGN_END);
    f32 bar_x = right - COUNT - 8.0f - BAR;
    app_progress_bar(app, id, bar_x, cy - 3.0f, BAR, 6.0f,
                     app_fraction(item->done_count, item->leaf_count), theme->accent);
    if (item->round > 1) {
        Str8 round = str8_fmt(app->frame_arena, "%uª volta", (u32) item->round);
        return materia_status_text(app, round, theme->info, true, bar_x - 8.0f, cy);
    }
    return bar_x;
}

// As respondidas, alinhadas à direita em `right`: "6", ou "0" apagado.
static void materia_questions(App *app, u32 questions, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    UI_TextStyle style = app_text_style(app->fonts.regular, APP_TYPE_BODY,
                                        questions > 0 ? theme->text : theme->text_muted);
    f32 w = materia_col_widths(app).quest;
    app_text_box(app, str8_fmt(app->frame_arena, "%u", questions), &style, right - w,
                 app_baseline_center(app, cy - 10.0f, 20.0f, &style), w, UI_ALIGN_END);
}

// O acerto, alinhado à direita em `right`: "86%" na cor do desempenho pela meta de acerto da
// matéria (`goal`; sem ela, de 70% em diante neutro, âmbar de 50%, vermelho abaixo: o acerto bom
// neutro, como nas Questões; o verde é do feito e do certo), ou "–" sem questão feita. Com o mouse
// nele, a dica diz a base: "4 acertos em 6 respondidas". `id`: a linha.
static void materia_accuracy(App *app, UI_Id id, u32 questions, u32 correct, u32 goal, f32 right,
                             f32 cy)
{
    const App_Theme *theme = app->theme;
    Str8 text = S8("–");
    Color ink = theme->text_muted;
    if (questions > 0) {
        u32 percent = app_percent(correct, questions);
        text = str8_fmt(app->frame_arena, "%u%%", percent);
        ink = app_accuracy_color(theme, percent, goal, theme->text);
    }
    UI_TextStyle style = app_text_style(app->fonts.semibold, APP_TYPE_BODY, ink);
    f32 w = materia_col_widths(app).acc;
    app_text_box(app, text, &style, right - w, app_baseline_center(app, cy - 10.0f, 20.0f, &style),
                 w, UI_ALIGN_END);
    if (questions > 0) {
        f32 text_w = app_measure(&style, text);
        UI_Id cell = ui_id_with(id, hash_str8(S8("acerto"), 0));
        UI_Style spot = app_place(right - text_w, cy - 10.0f, text_w, 20.0f);
        UI_NODE(app->ui, cell, UI_NODE_ABSOLUTE | UI_NODE_PASSTHROUGH, &spot)
        {
            bool over = rect_contains(ui_rect(app->ui, cell), app->mouse);
            app_tip(app, cell, over, APP_TIP_BELOW, text_w, 20.0f, 8.0f,
                    str8_fmt(app->frame_arena, "%u %s em %u %s", correct,
                             correct == 1 ? "acerto" : "acertos", questions,
                             questions == 1 ? "respondida" : "respondidas"),
                    (Str8) {0});
        }
    }
}

// O cabeçalho das colunas, no começo do corpo: "Estudo", "Respondidas" e "Acerto · meta 80%" (sem a
// meta, "Acerto"; sem o desempenho, só "Estudo"), muted, sem fundo.
static void materia_columns_head(Materia_Build *b)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    Materia_Columns c = materia_cols(b);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(b->width), .height = ui_fixed(MATERIA_COLS_HEAD)})
    {
        UI_TextStyle style =
            app_text_style(app->fonts.regular, APP_TYPE_META, app->theme->text_muted);
        f32 base = app_baseline_center(app, 0.0f, MATERIA_COLS_HEAD, &style);
        Materia_ColWidths w = materia_col_widths(app);
        app_text_box(app, S8("Estudo"), &style, c.status_right - w.status, base, w.status,
                     UI_ALIGN_END);
        if (app->study_failed && b->bar && !app->state.hide_questions) {
            // A leitura do desempenho falhou: sem uma boa antes, "indisponível"; com ela, os
            // números são os dela. "Tentar de novo" relê no passo seguinte.
            Str8 note = app->study_good ? S8("Desempenho da última leitura")
                                        : S8("Desempenho indisponível");
            app_text_fit(app, note, &style, 0.0f, base);
            UI_TextStyle link = app_text_style(app->fonts.medium, APP_TYPE_META, app->theme->text);
            f32 lx = app_measure(&style, note) + 10.0f;
            f32 lw = app_measure(&link, S8("Tentar de novo")) + 16.0f;
            App_Button retry = {
                .kind = APP_BUTTON_GHOST,
                .label = S8("Tentar de novo"),
                .text = &link,
                .box = app_place(lx, (MATERIA_COLS_HEAD - 28.0f) * 0.5f, lw, 28.0f),
                .flags = UI_NODE_ABSOLUTE,
            };
            retry.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("estudo-reler")), &retry).clicked) {
                app->study_stale = true;
                app_request_frame(app);
            }
        }
        if (b->bar && b->questions) {
            app_text_box(app, S8("Respondidas"), &style, c.quest_right - w.quest, base, w.quest,
                         UI_ALIGN_END);
            u32 goal = b->materia != nullptr ? b->materia->accuracy_goal : 0u;
            Str8 acc =
                goal > 0 ? str8_fmt(app->frame_arena, "Acerto · meta %u%%", goal) : S8("Acerto");
            app_text_box(app, acc, &style, c.acc_right - w.acc, base, w.acc, UI_ALIGN_END);
        }
    }
}

// As colunas de `item` centradas em `cy`: o estudo (no assunto, o andamento, "3 de 8"), as
// respondidas e o acerto, a mesma dimensão em todas as linhas (no assunto, o das questões dele).
// Devolve a borda esquerda do que foi desenhado (o nome termina 20 dp antes).
static f32 materia_columns(Materia_Build *b, UI_Id id, const Db_Item *item, f32 cy)
{
    App *app = b->app;
    Materia_Columns c = materia_cols(b);
    Materia_Stats stats = materia_stats(app, item);
    f32 left = item->child_count > 0 ? materia_progress(app, id, item, c.status_right, cy)
                                     : materia_leaf_pill(app, item, c.status_right, cy);
    if (!b->bar) {
        return left;
    }
    if (b->questions) {
        materia_questions(app, stats.questions, c.quest_right, cy);
        materia_accuracy(app, id, stats.questions, stats.correct,
                         b->materia != nullptr ? b->materia->accuracy_goal : 0u, c.acc_right, cy);
    }
    return left;
}

// ---- Linhas -----------------------------------------------------------------------------------

// O marcador de um tópico, centrado em (cx, cy): estudado, o círculo verde cheio com o ✓; em
// progresso (partes estudadas), o círculo pela metade no sálvia; senão, o ponto apagado.
static void materia_marker(App *app, const Db_Item *item, f32 cx, f32 cy)
{
    if (item->done) {
        app_icon(app, app->icons[APP_ICON_CIRCLE_CHECK], 13.0f,
                 app_done_colors(app->theme).seal_text, cx, cy);
    } else if (item->parts_done > 0) {
        app_icon(app, app->icons[APP_ICON_CIRCLE_HALF], 13.0f, app->theme->info, cx, cy);
    } else {
        app_rect(app, cx - 2.5f, cy - 2.5f, 5.0f, 5.0f, app->theme->text_faint, 2.5f);
    }
}

static void materia_rows(Materia_Build *b, Db_Item *parent, u32 level, bool navigable);

// O tópico tem o menu de contexto (app_menu_open_item): notas ligadas a ele, materiais ou questões.
static bool materia_has_menu(const App *app, const Db_Item *item)
{
    const Db_ItemStudy *s = app_study_of(app, item->key);
    return s != nullptr && (s->own_notes > 0 || s->materials > 0 || s->questions > 0);
}

#define MATERIA_MARK_GAP  8.0f  // do fim do nome ao primeiro indicador
#define MATERIA_MARK_STEP 18.0f // de um indicador ao outro

// Os indicadores discretos depois do nome: a nota (alguma nota ligada ao próprio item), o material
// (o menu do tópico já os oferece) e as questões (o acervo tem questões nele ou abaixo), 11 dp em
// `text_faint` (`text_muted` com o mouse na linha). A largura deles, com a folga antes (0 sem
// nenhum).
static f32 materia_marks_width(const App *app, const Db_Item *item)
{
    const Db_ItemStudy *s = app_study_of(app, item->key);
    u32 n = s != nullptr ? (s->own_notes > 0 ? 1u : 0u) + (s->materials > 0 ? 1u : 0u) +
                               (s->questions > 0 ? 1u : 0u)
                         : 0u;
    return n == 0 ? 0.0f : MATERIA_MARK_GAP + (f32) n * MATERIA_MARK_STEP - 4.0f;
}

static void materia_marks(App *app, const Db_Item *item, f32 x, f32 cy, bool hover)
{
    const Db_ItemStudy *s = app_study_of(app, item->key);
    if (s == nullptr) {
        return;
    }
    Color ink = hover ? app->theme->text_muted : app->theme->text_faint;
    x += MATERIA_MARK_GAP + 7.0f;
    if (s->own_notes > 0) {
        app_icon(app, app->icons[APP_ICON_FILE_LINES], 11.0f, ink, x, cy);
        x += MATERIA_MARK_STEP;
    }
    if (s->materials > 0) {
        app_icon(app, app->icons[APP_ICON_LAYER_GROUP], 11.0f, ink, x, cy);
        x += MATERIA_MARK_STEP;
    }
    if (s->questions > 0) {
        app_icon(app, app->icons[APP_ICON_RECTANGLE_LIST], 11.0f, ink, x, cy);
    }
}

// Onde começa o nome no nível `level` (1 = o assunto, depois da seta; os tópicos, depois do
// controle recuado).
static f32 materia_text_x(const App *app, u32 level)
{
    if (level <= 1u) {
        return 44.0f;
    }
    f32 control_x =
        (app->layout.compact ? 36.0f : 48.0f) + (f32) (MIN(level, 4u) - 2u) * materia_indent(app);
    return control_x + APP_CHECK + 12.0f;
}

// Onde o nome termina: `gap` antes da coluna do estudo, de largura fixa (a medida e o desenho
// usam a mesma borda, qualquer que seja o texto da coluna).
static f32 materia_name_end(const Materia_Build *b, f32 gap)
{
    return materia_cols(b).status_right - materia_col_widths(b->app).status - gap;
}

// O nome do item de `x` até `end`, inteiro em Db_Item.lines linhas de MATERIA_LINE (a última
// cortada com "…" se ainda não couber) e os indicadores logo depois da última.
static void materia_name(App *app, UI_Id id, const Db_Item *item, const UI_TextStyle *style, f32 x,
                         f32 baseline, f32 end, f32 cy, bool hover)
{
    f32 room = MAX(1.0f, end - x - materia_marks_width(app, item));
    u32 lines = MAX(item->lines, 1u);
    App_Lines wrapped = app_wrap(style, item->name, room);
    app_text_lines(app, style, MATERIA_LINE, item->name, lines, x, baseline, room);
    // A largura de cada linha desenhada; a última, com o resto cortado, ocupa `room`.
    bool cut = wrapped.count > lines;
    f32 widths[3] = {0};
    for (u32 k = 0; k < lines && k < wrapped.count; k++) {
        widths[k] = cut && k + 1u == lines ? room : MIN(room, app_measure(style, wrapped.line[k]));
    }
    if (cut) {
        // O que nem três linhas comportam: o nome inteiro na dica, com o mouse na linha.
        UI_Style spot = app_place(x, cy - 10.0f, room, MATERIA_LINE * (f32) lines);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE | UI_NODE_PASSTHROUGH, &spot)
        {
            app_tip(app, id, hover, APP_TIP_BELOW, room, MATERIA_LINE * (f32) lines, 8.0f,
                    item->name, (Str8) {0});
        }
    }
    f32 last_y = MATERIA_LINE * (f32) (lines - 1u);
    materia_marks(app, item, x + widths[lines - 1u], cy + last_y, hover);
}

// Uma linha de nível ≥ 2: folha (o marcador) ou tópico com subitens (a seta), as colunas e, se ele
// está aberto ou fechando, os filhos com a guia da árvore.
static void materia_row(Materia_Build *b, Db_Item *item, Db_Item *parent, u32 level, bool navigable)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    UI_Id id = ui_id_in(app->materia_scope, item->key);
    materia_push_row(b, id, item, parent, navigable);
    UI_Signal signal = ui_signal(ui, id);
    bool hover = signal.hovered;
    bool open = app_item_is_open(item);
    f32 height = materia_row_height(item);
    f32 label_x = materia_text_x(app, level);
    f32 control_x = label_x - APP_CHECK - 12.0f;
    f32 rx = b->rx;
    // A folha só mostra o estado; com menu, ela recebe o foco no clique (o menu é do clique direito
    // e do Enter), com a seta, sem a mão: a linha não é um botão.
    bool menu = materia_has_menu(app, item);
    u32 flags = (item->child_count > 0 ? UI_NODE_CLICKABLE
                 : menu                ? UI_NODE_CLICKABLE | UI_NODE_ARROW
                                       : 0u) |
                (item == b->focus ? UI_NODE_FOCUSABLE : 0u);
    UI_Style box = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(height),
        .focus_ring = {.inside = true, .inset = {8.0f, 1.0f, 8.0f, 1.0f}, .radius = 8.0f},
    };
    // Com nota, o rótulo sobe e o controle acompanha a primeira linha.
    f32 baseline = item->note.len > 0
                       ? 23.0f
                       : app_baseline_center(app, 0.0f, APP_ROW_HEIGHT, &text->row_label);
    f32 cy = baseline - app_cap(app, &text->row_label) * 0.5f;
    UI_NODE(ui, id, flags, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {
                            .role = item->child_count > 0 ? UI_ROLE_BUTTON : UI_ROLE_LISTITEM,
                            .name = item->name,
                            .states = (u16) (item->child_count > 0
                                                 ? (open ? UI_SEM_EXPANDED : UI_SEM_COLLAPSED)
                                                 : (item->done ? UI_SEM_CHECKED : 0u)),
                        });
        app_rect(app, 8.0f, 0.0f, b->width - 16.0f, height, app_row_veil(app, id, signal), 8.0f);
        (void) materia_columns(b, id, item, cy);
        f32 end = materia_name_end(b, 20.0f);
        if (item->child_count > 0) {
            Color chevron = ui_anim_color(ui, id, MATERIA_PROP_CHEVRON,
                                          hover || open ? theme->text : theme->text_muted,
                                          app_hover_motion(hover));
            app_icon(app, app->icons[open ? APP_ICON_CHEVRON_DOWN : APP_ICON_CHEVRON_RIGHT], 11.0f,
                     chevron, control_x + APP_CHECK * 0.5f, cy);
            materia_name(app, id, item, &text->topic_label, label_x, baseline, end, cy, hover);
        } else {
            materia_marker(app, item, control_x + APP_CHECK * 0.5f, cy);
            UI_TextStyle label = text->row_label;
            label.color = materia_leaf_color(app, id, item->done, hover && menu);
            materia_name(app, id, item, &label, label_x, baseline, end, cy, hover);
        }
        if (item->note.len > 0) {
            app_text_box(app, item->note, &text->row_note, label_x,
                         42.0f + materia_name_extra(item), rx - label_x, UI_ALIGN_START);
        }
        // O tutorial: o primeiro tópico à vista da primeira matéria.
        if (app->tour.active && item->child_count == 0 && b->index == 0 &&
            app->tour.anchors[APP_ANCHOR_EDITAL_LEAF] == 0) {
            app_anchor_node(app, APP_ANCHOR_EDITAL_LEAF, id);
        }
    }
    if (item->child_count == 0) {
        return;
    }
    f32 reveal = materia_reveal(app, id, item, materia_rows_full(item));
    f32 content =
        ui_anim_f32(ui, id, APP_PROP_CONTENT, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    if (!open && reveal <= 0.0f) {
        return;
    }
    UI_Style children = {
        .width = ui_grow(1.0f),
        .height = ui_reveal(reveal),
        .direction = UI_DIRECTION_COLUMN,
        .fade = 1.0f - content,
    };
    UI_NODE(ui, 0, 0, &children)
    {
        // Guia da árvore: no eixo do controle deste tópico, de 8 dp acima do primeiro filho até
        // o centro do controle do último.
        Db_Item *last_child = &item->children[item->child_count - 1u];
        f32 before_last = materia_rows_now(app, item) - materia_row_height(last_child);
        if (last_child->child_count > 0) {
            f32 nested = materia_reveal(app, ui_id_in(app->materia_scope, last_child->key),
                                        last_child, materia_rows_full(last_child));
            before_last -= nested > 0.0f ? nested * materia_rows_now(app, last_child) : 0.0f;
        }
        f32 last_baseline = last_child->note.len > 0
                                ? 23.0f
                                : app_baseline_center(app, 0.0f, APP_ROW_HEIGHT, &text->row_label);
        f32 last_cy = last_baseline - app_cap(app, &text->row_label) * 0.5f;
        f32 guide_x = control_x + APP_CHECK * 0.5f - 0.5f;
        app_rect(app, guide_x, -8.0f, 1.0f, 8.0f + before_last + last_cy, theme->guide, 0.0f);
        materia_rows(b, item, level + 1u, navigable && open);
    }
}

static void materia_rows(Materia_Build *b, Db_Item *parent, u32 level, bool navigable)
{
    for (u32 i = 0; i < parent->child_count; i++) {
        materia_row(b, &parent->children[i], parent, level, navigable);
    }
}

// Itens da subárvore abaixo de `item` (cada um vira no máximo uma linha).
static u32 materia_item_count(const Db_Item *item)
{
    u32 count = item->child_count;
    for (u32 i = 0; i < item->child_count; i++) {
        count += materia_item_count(&item->children[i]);
    }
    return count;
}

// Um filho direto da matéria: uma caixa de borda fina (o cabeçalho do assunto com subitens, ou o
// tópico no 1º nível) e, aberta, o corpo com as linhas. A caixa aberta ganha a borda e o tom da cor
// da matéria; o assunto completo, o tom verde e o selo "Concluído" (a onda de app_selos.c leva o
// tom da esquerda à direita ao completar).
static void materia_group(Materia_Build *b, Db_Item *group)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    UI_Id id = ui_id_in(app->materia_scope, group->key);
    UI_Signal signal = ui_signal(ui, id);
    bool hover = signal.hovered;
    bool has_children = group->child_count > 0;
    bool note_body = materia_note_body(group, nullptr); // a descrição abre embaixo
    bool expandable = has_children || note_body;
    bool open = materia_expanded(group);
    f32 full = expandable ? materia_body_full(group) : 0.0f;
    f32 reveal = expandable ? materia_reveal(app, id, group, full) : 0.0f;
    f32 content =
        ui_anim_f32(ui, id, APP_PROP_CONTENT, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    f32 width = b->width;
    f32 cy = MATERIA_HEAD * 0.5f;
    Color tint = theme->subjects[b->materia->color % APP_SUBJECT_COLOR_COUNT];
    f32 opened = ui_anim_f32(ui, id, APP_PROP_ALPHA, open && expandable ? 1.0f : 0.0f,
                             ui_motion(UI_DURATION_FAST));

    // Sem caixa: uma linha com a divisória fina embaixo; o assunto aberto ganha o cabeçalho um
    // degrau mais claro (o completo, só o selo).
    UI_Style card = {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .radius = ui_corners_all(8.0f),
    };
    f32 head_h = materia_head_height(group);
    UI_Style header = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(head_h),
        .background = app_row_veil(app, id, signal),
        .radius = ui_corners_all(8.0f),
        .focus_ring = {.inside = true, .inset = {4.0f, 2.0f, 4.0f, 2.0f}, .radius = 8.0f},
    };
    u32 flags = (expandable                     ? UI_NODE_CLICKABLE
                 : materia_has_menu(app, group) ? UI_NODE_CLICKABLE | UI_NODE_ARROW
                                                : 0u) |
                (group == b->focus ? UI_NODE_FOCUSABLE : 0u);
    materia_push_row(b, id, group, nullptr, true);
    UI_NODE(ui, 0, 0, &card)
    {
        UI_NODE(ui, id, flags, &header)
        {
            ui_semantic(ui, &(UI_Semantic) {
                                .role = expandable ? UI_ROLE_BUTTON : UI_ROLE_LISTITEM,
                                .name = group->name,
                                .states = expandable ? (open ? (u16) UI_SEM_EXPANDED
                                                             : (u16) UI_SEM_COLLAPSED)
                                                     : (u16) 0,
                            });
            app_group_lift(app, width, head_h, opened);
            UI_TextStyle name = text->group_name;
            f32 baseline = app_baseline_center(app, 0.0f, MATERIA_HEAD, &name);
            (void) materia_columns(b, id, group, cy);
            f32 limit = materia_name_end(b, 24.0f);
            f32 name_x = materia_text_x(app, 1u);
            if (expandable) {
                Color chevron = ui_anim_color(ui, id, MATERIA_PROP_CHEVRON,
                                              hover || open ? theme->text : theme->text_muted,
                                              app_hover_motion(hover));
                app_icon(app, app->icons[open ? APP_ICON_CHEVRON_DOWN : APP_ICON_CHEVRON_RIGHT],
                         12.0f, chevron, 24.0f, cy);
            } else {
                materia_marker(app, group, 24.0f, cy);
            }
            materia_name(app, id, group, &name, name_x, baseline, limit, cy, hover);
        }
        if (note_body && (open || reveal > 0.0f)) {
            // A descrição do assunto, inteira, sob o cabeçalho (parágrafo que quebra).
            UI_Style body = {
                .width = ui_grow(1.0f),
                .height = ui_reveal(reveal),
                .direction = UI_DIRECTION_ROW,
                .padding = {.left = 44.0f, .right = 24.0f, .top = 4.0f, .bottom = 16.0f},
                .fade = 1.0f - content,
            };
            UI_NODE(ui, 0, 0, &body)
            {
                app_icon(app, app->icons[APP_ICON_CIRCLE_INFO], 12.0f, tint, -20.0f, 20.0f);
                UI_TextStyle paragraph = text->crono_note;
                paragraph.color = theme->text_muted;
                UI_NODE(ui, 0, 0,
                        &(UI_Style) {.width = ui_fixed(MAX(80.0f, width - 44.0f - 24.0f)),
                                     .padding = {.top = 8.0f}})
                {
                    ui_text(ui, group->note, &paragraph);
                }
            }
        }
        if (has_children && (open || reveal > 0.0f)) {
            UI_Style body = {
                .width = ui_grow(1.0f),
                .height = ui_reveal(reveal),
                .direction = UI_DIRECTION_COLUMN,
                .padding = {.top = APP_BODY_PAD, .bottom = APP_BODY_PAD},
            };
            UI_NODE(ui, 0, 0, &body)
            {
                UI_Style rows = {
                    .width = ui_grow(1.0f),
                    .direction = UI_DIRECTION_COLUMN,
                    .fade = 1.0f - content,
                };
                UI_NODE(ui, 0, 0, &rows)
                {
                    if (group->note.len > 0) {
                        UI_Style note = {.width = ui_grow(1.0f),
                                         .height = ui_fixed(APP_GROUP_NOTE_HEIGHT)};
                        UI_NODE(ui, 0, 0, &note)
                        {
                            app_icon(app, app->icons[APP_ICON_CIRCLE_INFO], 12.0f,
                                     theme->text_faint, 58.0f, APP_GROUP_NOTE_HEIGHT * 0.5f);
                            f32 note_base = app_baseline_center(app, 0.0f, APP_GROUP_NOTE_HEIGHT,
                                                                &text->group_note);
                            app_text_box(app, group->note, &text->group_note, 80.0f, note_base,
                                         width - 80.0f - MATERIA_RIGHT_PAD, UI_ALIGN_START);
                        }
                    }
                    // A guia dos tópicos do assunto, sob a seta do cabeçalho.
                    f32 rows_now = materia_rows_now(app, group);
                    if (rows_now > 0.0f) {
                        f32 note_h = group->note.len > 0 ? APP_GROUP_NOTE_HEIGHT : 0.0f;
                        app_rect(app, 23.5f, note_h, 1.0f, rows_now - APP_ROW_HEIGHT * 0.5f,
                                 theme->guide, 0.0f);
                    }
                    materia_rows(b, group, 2u, open);
                }
            }
        }
    }
}

// ---- As linhas dos nomes ------------------------------------------------------------------------

static void materia_measure_walk(const Materia_Build *b, Db_Item *item, u32 level)
{
    const App_TextStyles *text = &b->app->text;
    const UI_TextStyle *style = level == 1u              ? &text->group_name
                                : item->child_count > 0u ? &text->topic_label
                                                         : &text->row_label;
    f32 x = materia_text_x(b->app, level);
    f32 room =
        materia_name_end(b, level == 1u ? 24.0f : 20.0f) - x - materia_marks_width(b->app, item);
    item->lines = (u8) app_wrap_count(style, item->name, MAX(1.0f, room), 3u);
    for (u32 i = 0; i < item->child_count; i++) {
        materia_measure_walk(b, &item->children[i], level + 1u);
    }
}

// As linhas (1 a 3) do nome de cada item da matéria `index` na largura `width` (Db_Item.lines),
// medidas quando a largura, a escala, as colunas ou os indicadores mudam (a chave em
// App_Materia.lines_key; o próprio item da matéria fica com 1 depois da medida, e o edital relido
// no lugar volta a 0). Antes das alturas do quadro: o cartão as pede para abrir.
static void materia_measure(App *app, i32 index, f32 width)
{
    App_Materia *materia = &app->materias[index];
    Materia_Build b = {
        .app = app,
        .index = index,
        .materia = materia,
        .width = width,
        .rx = width - MATERIA_RIGHT_PAD,
        .bar = width >= APP_GROUP_BAR_MIN_WIDTH,
        .questions = materia_show_questions(app),
    };
    u64 key =
        hash_u64((u64) (i64) roundf(width * app->scale * 4.0f) ^
                 (u64) roundf(app->scale * 1000.0f) << 24u ^ (u64) app->study_loads << 40u ^
                 (u64) b.bar << 60u ^ (u64) b.questions << 61u ^ (u64) app->layout.compact << 62u);
    if (materia->item->lines != 0 && materia->lines_key == key) {
        return;
    }
    for (u32 i = 0; i < materia->item->child_count; i++) {
        materia_measure_walk(&b, &materia->item->children[i], 1u);
    }
    materia->item->lines = 1;
    materia->lines_key = key;
}

// ---- A lista de assuntos: só os que aparecem são construídos ---------------------------------
// A matéria com milhares de linhas abertas não monta o que está fora da tela (ui_list_*, ui.h,
// "Listas longas"): cada assunto é um item (a divisória de cima e o cartão), de altura calculada
// dos dados e das animações, como a que o nó assentaria. Os assuntos que o foco, a linha a revelar
// ou uma animação ainda ocupam são construídos mesmo fora da faixa; os outros entram na tabela de
// linhas sem nó (materia_rows_unbuilt), para o teclado percorrer a árvore inteira.

// O item é `group` ou está dentro dele (as chaves seguem o caminho: "matéria/assunto/tópico").
static bool materia_holds(const Db_Item *group, const Db_Item *item)
{
    return item != nullptr && (item == group || (item->key.len > group->key.len &&
                                                 item->key.data[group->key.len] == '/' &&
                                                 str8_starts_with(item->key, group->key)));
}

// A altura do assunto `group` (com a divisória de cima, se `first` é falso) como a construção a
// daria neste quadro, e se ele está parado (aberto ou fechado de vez, sem animação por dentro).
static f32 materia_group_height(App *app, const Db_Item *group, bool first, bool *settled)
{
    f32 height = (first ? 0.0f : 1.0f) + materia_head_height(group);
    *settled = true;
    bool note_body = materia_note_body(group, nullptr);
    bool open = materia_expanded(group);
    if (group->child_count == 0 && !note_body) {
        return height;
    }
    UI_Id id = ui_id_in(app->materia_scope, group->key);
    f32 reveal = materia_reveal(app, id, group, materia_body_full(group));
    if (note_body) {
        // A descrição quebra conforme a largura: a altura dela não sai dos dados.
        *settled = !open && reveal <= 0.0f;
        return height;
    }
    if (!open && reveal <= 0.0f) {
        return height;
    }
    f32 rows = materia_rows_now(app, group);
    *settled =
        reveal == (open ? 1.0f : 0.0f) && (!open || fabsf(rows - materia_rows_full(group)) < 0.01f);
    f32 note = group->note.len > 0 ? APP_GROUP_NOTE_HEIGHT : 0.0f;
    return height + reveal * (2.0f * APP_BODY_PAD + note + rows);
}

// As linhas do assunto `group` (e as dos tópicos dele, abertos) na tabela do quadro, sem nó: o que
// materia_group e materia_row empurrariam com o assunto parado.
static void materia_rows_unbuilt(Materia_Build *b, Db_Item *item, Db_Item *parent)
{
    materia_push_row(b, ui_id_in(b->app->materia_scope, item->key), item, parent, true);
    if (item->child_count == 0 || !app_item_is_open(item)) {
        return;
    }
    for (u32 i = 0; i < item->child_count; i++) {
        materia_rows_unbuilt(b, &item->children[i], item);
    }
}

// Resolve os cliques do quadro com a tabela de linhas do anterior e prepara a deste quadro, com
// lugar para as linhas de todas as matérias (no máximo uma por item).
static void materia_rows_begin(App *app)
{
    materia_handle_clicks(app);
    u32 capacity = 0;
    for (u32 i = 0; i < app->cargo.materia_count; i++) {
        capacity += materia_item_count(app->materias[i].item);
    }
    arena_clear(app->rows_arena);
    app->rows = PUSH_ARRAY(app->rows_arena, App_TreeRow, capacity + 1u);
    app->row_capacity = capacity;
    app->row_count = 0;
}

// A matéria `index`, dentro do cartão dela na lista do Edital (edital.c), na largura `width`: os
// assuntos, um sob o outro, separados pela divisória fina. `live`: aberta (fechando, as linhas
// ficam fora das setas e dos cliques). As linhas entram na tabela do quadro (App.rows, preparada
// por materia_rows_begin); os cliques e o teclado já foram resolvidos com a do quadro anterior.
static void materia_body(App *app, i32 index, f32 width, bool live)
{
    UI_State *ui = app->ui;
    App_Materia *materia = &app->materias[index];
    Db_Item *item = materia->item;
    materia_measure(app, index, width);
    Materia_Build b = {
        .app = app,
        .index = index,
        .materia = materia,
        .width = width,
        .rx = width - MATERIA_RIGHT_PAD,
        .bar = width >= APP_GROUP_BAR_MIN_WIDTH,
        .questions = materia_show_questions(app),
        .focus = materia_visible_focus(app, index),
        .row_capacity = app->row_capacity,
        .live = live,
    };
    UI_Style groups = {
        .width = ui_fixed(b.width),
        .direction = UI_DIRECTION_COLUMN,
    };
    // A matéria concluída: a lombada verde ao longo dos assuntos, 8 dp à esquerda deles.
    bool complete = item->leaf_count > 0 && item->done_count == item->leaf_count;
    f32 spine = ui_anim_f32(ui, ui_id(ui, S8("lombada")), APP_PROP_ALPHA, complete ? 1.0f : 0.0f,
                            ui_motion(UI_DURATION_MEDIUM));
    app->materia_scope = ui_id_index(ui, S8("assuntos"), (u64) index);
    UI_NODE(ui, 0, 0, &groups)
    {
        if (spine > 0.0f) {
            UI_Style line = app_place(-8.0f, 0.0f, 2.5f, 0.0f);
            line.height = ui_grow(1.0f);
            line.radius = ui_corners_all(1.25f);
            line.background = app_alpha(app_done_colors(app->theme).seal_text, 0.85f * spine);
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &line) {}
        }
        materia_columns_head(&b);
        u32 count = item->child_count;
        f32 *heights = PUSH_ARRAY_NO_ZERO(app->frame_arena, f32, MAX(count, 1u));
        bool *pinned = PUSH_ARRAY_NO_ZERO(app->frame_arena, bool, MAX(count, 1u));
        UI_Id focused = ui_focus_id(ui);
        for (u32 i = 0; i < count; i++) {
            Db_Item *group = &item->children[i];
            bool settled = true;
            heights[i] = materia_group_height(app, group, i == 0, &settled);
            pinned[i] = !settled || materia_holds(group, b.focus) ||
                        materia_holds(group, materia->focus) ||
                        materia_holds(group, app->reveal_item) ||
                        ui_id_in(app->materia_scope, group->key) == focused;
        }
        UI_List list = ui_list_begin(
            ui, app->materia_scope,
            &(UI_ListParams) {.scroll = app->content_id, .heights = heights, .count = count},
            &(UI_Style) {.width = ui_fixed(b.width), .direction = UI_DIRECTION_COLUMN});
        for (u32 i = 0; i < count; i++) {
            Db_Item *group = &item->children[i];
            if (!ui_list_item(ui, &list, i, pinned[i])) {
                materia_rows_unbuilt(&b, group, nullptr);
                continue;
            }
            // O assunto: a divisória fina de cima (sem caixas) e o cartão, num nó só.
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(b.width), .direction = UI_DIRECTION_COLUMN})
            {
                if (i > 0) {
                    UI_NODE(ui, 0, 0,
                            &(UI_Style) {.width = ui_fixed(b.width), .height = ui_fixed(1.0f)})
                    {
                        app_rect(app, 12.0f, 0.0f, b.width - 24.0f, 1.0f, app->theme->divider,
                                 0.0f);
                    }
                }
                materia_group(&b, group);
            }
        }
        ui_list_end(ui);
    }
}
