// edital.c — tela Edital (docs/design-visual.md, "Edital"): o cabeçalho com a busca e o progresso
// geral, as matérias do cargo ativo em cartões (o ladrilho com o ícone na cor da matéria, o nome,
// "7 assuntos · 31 tópicos", a barra, a porcentagem e a seta) e o rodapé da prova, preso ao pé da
// tela. Cada matéria abre e fecha no lugar, dentro do cartão dela (materia.c), com a árvore
// revelada aos poucos; várias ficam abertas ao mesmo tempo, lembradas no banco como os assuntos
// (app_set_materia_open). Com texto na busca, a lista dá lugar aos itens que casam; clicar num
// deles abre a matéria com o item à vista. Sem banco ou sem edital importado, um estado vazio
// honesto diz o motivo e como importar.

#define EDITAL_RESULT_ROW  52.0f
#define EDITAL_RESULTS_MAX 60u   // o resto da busca fica de fora (dito no fim da lista)
#define EDITAL_FOOTER_H    52.0f // o rodapé preso ao pé da tela

// "7 assuntos · 31 tópicos" e, com espaço, "· 10 questões na prova · 3,00 pontos" (as questões são
// as previstas na prova, não as respondidas; "ponto" só com exatamente 1,00).
static Str8 edital_card_meta(App *app, const Db_Item *item, bool full)
{
    Arena *arena = app->frame_arena;
    Str8 subjects = app_format_count(arena, item->child_count, "assunto", "assuntos");
    Str8 topics = app_format_count(arena, item->leaf_count, "tópico", "tópicos");
    Str8 meta = str8_fmt(arena, "%.*s · %.*s", (int) subjects.len, (const char *) subjects.data,
                         (int) topics.len, (const char *) topics.data);
    // A volta que a barra acompanha (migração 64): a partir da 2ª, ou estudada inteira de novo.
    if (item->leaf_count > 0 && item->done_count == item->leaf_count && item->times > 1) {
        meta = str8_fmt(arena, "Estudada %u vezes · %.*s", (u32) item->times, (int) meta.len,
                        (const char *) meta.data);
    } else if (item->round > 1 && item->done_count < item->leaf_count) {
        meta = str8_fmt(arena, "%uª volta · %.*s", (u32) item->round, (int) meta.len,
                        (const char *) meta.data);
    }
    if (!full || item->questions < 0) {
        return meta;
    }
    Str8 questions = app_format_count(arena, item->questions, "questão", "questões");
    if (item->value_cents < 0) {
        return str8_fmt(arena, "%.*s · %.*s na prova", (int) meta.len, (const char *) meta.data,
                        (int) questions.len, (const char *) questions.data);
    }
    i64 cents = (i64) item->questions * item->value_cents;
    Str8 points = app_format_cents(arena, cents, false);
    return str8_fmt(arena, "%.*s · %.*s na prova · %.*s %s", (int) meta.len,
                    (const char *) meta.data, (int) questions.len, (const char *) questions.data,
                    (int) points.len, (const char *) points.data,
                    cents == 100 ? "ponto" : "pontos");
}

// A coluna do número à direita da barra ("100%").
static f32 edital_value_width(bool compact) { return compact ? 40.0f : 52.0f; }

// O cabeçalho do cartão de uma matéria (app_card_head: clicável, abre e fecha): o ladrilho com o
// ícone na cor dela, o nome, a meta, a barra, a porcentagem e a seta. Devolve o sinal. O estudado é
// do agente: o cartão só mostra o andamento.
static UI_Signal edital_card_head(App *app, u32 index, const App_CardGeometry *g, f32 width,
                                  bool open, bool full_meta, f32 done)
{
    UI_State *ui = app->ui;
    App_Materia *materia = &app->materias[index];
    const Db_Item *item = materia->item;
    UI_Id id = ui_id_index(ui, S8("materia"), index);
    app->card_ids[index] = id;
    u32 percent = app_percent(item->done_count, item->leaf_count);
    return app_card_head(
        app,
        &(App_CardHead) {
            .id = id,
            .focusable = true,
            .icon = materia->icon,
            .tint = app->theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT],
            .name = item->name,
            .meta = edital_card_meta(app, item, full_meta),
            .fraction = app_fraction(item->done_count, item->leaf_count),
            .seen = &materia->seen_bar,
            .value = str8_fmt(app->frame_arena, "%u%%", percent),
            .value_style = app_percent_style(app, &app->text.card_percent, percent),
            .open = open,
            .done = done,
        },
        g, width);
}

// Abre ou fecha a matéria `index` (o clique no cabeçalho do cartão, →, ←, Esc). Ao abrir, a página
// rola junto o mínimo para a árvore caber, sem levar o cabeçalho acima do topo.
static void edital_toggle(App *app, i32 index)
{
    bool open = !app_materia_open(app, index);
    app_set_materia_open(app, index, open);
    if (open) {
        app_scroll_reveal(app, app->card_ids[index],
                          materia_groups_full(app->materias[index].item));
    }
}

// Esc no Edital: fecha a matéria aberta do teclado (a do foco ou a única
// aberta, materia_target) e leva o foco ao cartão dela. Devolve true se usou (senão, a UI tira o
// foco).
static bool edital_escape(App *app)
{
    i32 index = materia_target(app);
    if (index < 0 || !app_materia_open(app, index)) {
        return false;
    }
    bool visible = ui_signal(app->ui, ui_focus_id(app->ui)).focus_visible;
    app_set_materia_open(app, index, false);
    ui_focus_set(app->ui, app->card_ids[index], visible);
    return true;
}

// O cartão de uma matéria (app_card_style): o cabeçalho e, aberta, a árvore dela (materia_body)
// dentro do cartão, revelada de cima para baixo e recolhida mais rápido (app_card_reveal). A
// matéria com todos os tópicos concluídos ganha o selo "Concluído" no cabeçalho (o cartão fica como
// os outros: o verde é só o selo).
static void edital_card(App *app, u32 index, const App_CardGeometry *g, bool full_meta)
{
    UI_State *ui = app->ui;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    bool open = app_materia_open(app, (i32) index);
    const Db_Item *item = app->materias[index].item;
    UI_Id card_id = ui_id_index(ui, S8("cartao"), index);
    if (index == 0) {
        app_anchor_node(app, APP_ANCHOR_EDITAL, card_id);
    }
    f32 opened =
        ui_anim_f32(ui, card_id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    bool complete = item->leaf_count > 0 && item->done_count == item->leaf_count;
    App_DonePhase phase = app_done_animate(app, card_id, complete);
    f32 done = phase.seal;
    UI_Style card = app_card_style(app, width, opened);
    UI_NODE(ui, card_id, 0, &card)
    {
        if (edital_card_head(app, index, g, width, open, full_meta, done).clicked) {
            edital_toggle(app, (i32) index);
            open = app_materia_open(app, (i32) index);
        }
        f32 left = compact ? 16.0f : g->name_x;
        f32 right = compact ? 12.0f : 18.0f;
        materia_measure(app, (i32) index, width - left - right); // as alturas da abertura
        App_CardReveal reveal =
            app_card_reveal(app, card_id, open, materia_groups_full(app->materias[index].item));
        if (open || reveal.reveal > 0.0f) {
            UI_Style body = app_card_body_style(width, left, right, reveal);
            UI_NODE(ui, 0, 0, &body) { materia_body(app, (i32) index, width - left - right, open); }
        }
    }
}

// ---- A busca -----------------------------------------------------------------------------------

typedef struct Edital_Hit {
    Db_Item *item;
    i32 materia;
} Edital_Hit;

// Os itens (de qualquer nível abaixo da matéria) cujo nome casa com `query`, na ordem do edital,
// até EDITAL_RESULTS_MAX; `total` recebe quantos casam ao todo.
static void edital_search_walk(Db_Item *item, i32 materia, Str8 query, Edital_Hit *hits, u32 *count,
                               u32 *total)
{
    for (u32 i = 0; i < item->child_count; i++) {
        Db_Item *child = &item->children[i];
        u64 begin = 0;
        u64 end = 0;
        if (str8_find_folded(child->name, query, &begin, &end)) {
            if (*count < EDITAL_RESULTS_MAX) {
                hits[(*count)++] = (Edital_Hit) {child, materia};
            }
            (*total)++;
        }
        edital_search_walk(child, materia, query, hits, count, total);
    }
}

// O caminho de um item acima dele, a partir da matéria: "Língua Portuguesa › Classes de palavras".
static Str8 edital_hit_path(App *app, const Edital_Hit *hit)
{
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    Db_Item *item = app->materias[hit->materia].item;
    str8_list_push(arena, &parts, item->name);
    while (item != hit->item) {
        Db_Item *next = nullptr;
        for (u32 i = 0; i < item->child_count && next == nullptr; i++) {
            Db_Item *child = &item->children[i];
            if (child == hit->item || (str8_starts_with(hit->item->key, child->key) &&
                                       hit->item->key.len > child->key.len &&
                                       hit->item->key.data[child->key.len] == '/')) {
                next = child;
            }
        }
        if (next == nullptr || next == hit->item) {
            break;
        }
        str8_list_push(arena, &parts, next->name);
        item = next;
    }
    return str8_list_join(arena, &parts, S8(" › "));
}

// Os resultados da busca: uma linha por item (o marcador na cor da matéria, o nome, o caminho e
// o estado); o clique abre a matéria com o item à vista e limpa a busca.
static void edital_results(App *app, Str8 query, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Edital_Hit *hits = PUSH_ARRAY(app->frame_arena, Edital_Hit, EDITAL_RESULTS_MAX);
    u32 count = 0;
    u32 total = 0;
    for (u32 m = 0; m < app->cargo.materia_count; m++) {
        edital_search_walk(app->materias[m].item, (i32) m, query, hits, &count, &total);
    }
    if (count == 0) {
        // O bloco local de todas as telas, com a saída da busca (uma linha de altura fixa, sem
        // "Limpar busca").
        if (app_empty_block(app, S8("Nenhum tópico encontrado"),
                            str8_fmt(app->frame_arena,
                                     "Nada com “%.*s”. Tente outra palavra ou parte do nome.",
                                     (int) query.len, (const char *) query.data),
                            (App_Icon) {0}, S8("Limpar busca"))
                .clicked) {
            app_search_clear(&app->edital_search);
        }
        return;
    }
    for (u32 i = 0; i < count; i++) {
        const Edital_Hit *hit = &hits[i];
        Db_Item *item = hit->item;
        UI_Id id = ui_id_index(ui, S8("resultado"), hash_str8(item->key, 0));
        UI_Signal signal = ui_signal(ui, id);
        UI_Style row = {
            .width = ui_fixed(width),
            .height = ui_fixed(EDITAL_RESULT_ROW),
            .background = app_row_veil(app, id, signal),
            .radius = ui_corners_all(APP_ROW_RADIUS),
            .focus_ring = {.inside = true, .radius = APP_ROW_RADIUS},
        };
        UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &row)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = item->name});
            Color tint =
                theme->subjects[app->materias[hit->materia].color % APP_SUBJECT_COLOR_COUNT];
            app_rect(app, 14.0f, EDITAL_RESULT_ROW * 0.5f - 3.0f, 6.0f, 6.0f, tint, 3.0f);
            f32 right = width - 16.0f;
            Str8 state =
                item->child_count > 0
                    ? str8_fmt(app->frame_arena, "%u de %u", item->done_count, item->leaf_count)
                : item->voltas > 1 ? str8_fmt(app->frame_arena, "Estudado ×%u", (u32) item->voltas)
                                   : (item->done ? S8("Estudado") : S8("Não estudado"));
            UI_TextStyle state_style = app->text.row_meta;
            state_style.color = item->child_count == 0 && item->done
                                    ? app_done_colors(theme).seal_text
                                    : theme->text_muted;
            f32 state_w = app_measure(&state_style, state);
            app_text_fit(app, state, &state_style, right - state_w,
                         app_baseline_center(app, 0.0f, EDITAL_RESULT_ROW, &state_style));
            f32 limit = right - state_w - 24.0f;
            app_text_box(app, item->name, &app->text.row_title, 32.0f, 23.0f, limit - 32.0f,
                         UI_ALIGN_START);
            app_text_box(app, edital_hit_path(app, hit), &app->text.row_meta, 32.0f, 41.0f,
                         limit - 32.0f, UI_ALIGN_START);
            app_row_rule(app, width, EDITAL_RESULT_ROW);
        }
        if (signal.clicked && app_open_topic(app, item->key)) {
            app_search_clear(&app->edital_search);
        }
    }
    if (total > count) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
        {
            app_text_box(app,
                         str8_fmt(app->frame_arena,
                                  "E mais %u itens: refine a busca para ver os outros.",
                                  total - count),
                         &app->text.row_meta, 14.0f, 24.0f, width - 14.0f, UI_ALIGN_START);
        }
    }
}

// ---- Cabeçalho e rodapé ----------------------------------------------------------------------

// O cabeçalho (app_list_header_begin): "Edital" com o cargo e a banca; à direita, a busca e o
// progresso geral ("23 de 164 tópicos concluídos" e a barra).
static void edital_header(App *app)
{
    const Db_Cargo *cargo = &app->cargo;
    Str8 subtitle = cargo->name;
    if (cargo->banca.len > 0) {
        subtitle = str8_fmt(app->frame_arena, "%.*s · banca %.*s", (int) cargo->name.len,
                            (const char *) cargo->name.data, (int) cargo->banca.len,
                            (const char *) cargo->banca.data);
    }
    App_ListHeader header = {
        .screen = APP_SCREEN_EDITAL,
        .subtitle = subtitle,
        .search = &app->edital_search,
        .placeholder = S8("Buscar no edital…"),
        .search_arena = app->arena,
        .search_max = 120,
        .progress = true,
        .done = cargo->done_count,
        .total = cargo->leaf_count,
        .detail = cargo->round > 1 && cargo->done_count < cargo->leaf_count
                      ? str8_fmt(app->frame_arena,
                                 app->layout.compact ? "%u/%u · %uª volta"
                                                     : "%u de %u tópicos na %uª volta",
                                 cargo->done_count, cargo->leaf_count, (u32) cargo->round)
                  : cargo->times > 1
                      ? str8_fmt(app->frame_arena,
                                 app->layout.compact ? "%u/%u · %u voltas"
                                                     : "%u de %u tópicos estudados %u vezes",
                                 cargo->done_count, cargo->leaf_count, (u32) cargo->times)
                      : str8_fmt(app->frame_arena, "%u de %u tópicos estudados", cargo->done_count,
                                 cargo->leaf_count),
        .seen = &app->seen_total_bar,
    };
    app_list_header_begin(app, &header);
    app_list_header_end(app);
}

// O rodapé preso ao pé da tela (flutuante sobre a rolagem, como o do resolver de Questões), na
// largura da área de conteúdo, com a régua em cima: na coluna, à esquerda, a data da prova (o
// calendário), as questões da prova e a nota mínima (o troféu), separadas por divisórias
// verticais; à direita, a opção "Mostrar desempenho" (as colunas das questões e do acerto nas
// árvores; gravada nas preferências). Chamado pelo shell depois do conteúdo.
static void edital_overlay(App *app)
{
    if (app->state.screen != APP_SCREEN_EDITAL || !app->has_cargo) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_Layout *layout = &app->layout;
    const Db_Cargo *cargo = &app->cargo;
    Arena *arena = app->frame_arena;
    Str8 parts[3] = {0};
    App_IconId icons[3] = {0};
    u32 count = 0;
    App_DateTime exam = {0};
    if (app_date_parse_iso(cargo->prova_em, &exam)) {
        Str8 date = app_date_format_short(arena, exam);
        icons[count] = APP_ICON_CALENDAR_DAYS;
        parts[count++] =
            str8_fmt(arena, "Prova em %.*s%s", (int) date.len, (const char *) date.data,
                     cargo->prova_confirmada ? "" : " (data provável)");
    }
    i64 questions = 0;
    for (u32 i = 0; i < cargo->materia_count; i++) {
        questions += MAX(0, cargo->materias[i].questions);
    }
    if (questions > 0) {
        icons[count] = APP_ICON_LIST_CHECK;
        Str8 total = app_format_count(arena, questions, "questão", "questões");
        parts[count++] =
            str8_fmt(arena, "%.*s na prova", (int) total.len, (const char *) total.data);
    }
    if (cargo->min_score_cents >= 0) {
        Str8 score = app_format_cents(arena, cargo->min_score_cents, false);
        icons[count] = APP_ICON_TROPHY;
        parts[count++] =
            str8_fmt(arena, "Nota mínima: %.*s", (int) score.len, (const char *) score.data);
    }
    f32 width = layout->width - layout->menu;
    f32 left = layout->margin + (width - 2.0f * layout->margin - layout->column) * 0.5f;
    f32 right = left + layout->column;
    UI_Style bar = {
        .width = ui_fixed(width),
        .height = ui_fixed(EDITAL_FOOTER_H),
        .direction = UI_DIRECTION_COLUMN,
        .background = app_alpha(theme->bg, APP_GLASS_BAR),
        .backdrop = true,
        .float_align_x = UI_ALIGN_START,
        .float_align_y = UI_ALIGN_END,
        .float_offset = {-layout->margin, APP_PAGE_END},
    };
    app->footer_h = EDITAL_FOOTER_H;
    UI_NODE(ui, 0, UI_NODE_FLOATING, &bar)
    {
        app_anchor_fill(app, APP_ANCHOR_EDITAL_FOOTER, 0.0f);
        app_divider(app); // em fluxo: uma régua de 1 dp em qualquer escala
        f32 height = EDITAL_FOOTER_H - 1.0f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
        {
            // À direita, a opção.
            f32 switch_x = right - 36.0f;
            bool shown = !app->state.hide_questions;
            if (app_switch(app, ui_id(ui, S8("questoes-feitas")), S8("Mostrar desempenho"),
                           switch_x, (height - 20.0f) * 0.5f, shown)) {
                app->next.hide_questions = shown;
            }
            UI_TextStyle label = app->text.block_meta;
            label.color = theme->text;
            Str8 option = S8("Mostrar desempenho");
            f32 option_x = switch_x - 12.0f - app_measure(&label, option);
            app_text_fit(app, option, &label, option_x,
                         app_baseline_center(app, 0.0f, height, &label));
            // À esquerda, a prova. Quando os três não cabem (a janela estreita), "Dados da prova"
            // com eles na dica, pelo mouse ou pelo foco (o que não cabia sumia calado).
            UI_TextStyle style = app->text.block_meta;
            style.color = theme->text_muted;
            f32 needed = 0.0f;
            for (u32 i = 0; i < count; i++) {
                needed += (i > 0 ? 25.0f : 0.0f) + 26.0f + app_measure(&style, parts[i]) + 24.0f;
            }
            if (count > 0 && left + needed > option_x - 24.0f) {
                Str8 data = S8("Dados da prova");
                f32 w = 26.0f + app_measure(&style, data) + 12.0f;
                UI_Id id = ui_id(ui, S8("dados-prova"));
                UI_Signal signal = ui_signal(ui, id);
                UI_Style spot = app_place(left - 6.0f, (height - 32.0f) * 0.5f, w + 6.0f, 32.0f);
                spot.radius = ui_corners_all(8.0f);
                spot.background = app_veil(app, id, signal.hovered, false);
                UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &spot)
                {
                    Str8 all =
                        str8_fmt(arena, "%.*s · %.*s%s%.*s", (int) parts[0].len,
                                 (const char *) parts[0].data, count > 1 ? (int) parts[1].len : 0,
                                 count > 1 ? (const char *) parts[1].data : "",
                                 count > 2 ? " · " : "", count > 2 ? (int) parts[2].len : 0,
                                 count > 2 ? (const char *) parts[2].data : "");
                    if (count == 1) {
                        all = parts[0];
                    }
                    ui_semantic(ui, &(UI_Semantic) {
                                        .role = UI_ROLE_BUTTON, .name = data, .description = all});
                    app_icon(app, app->icons[APP_ICON_CALENDAR_DAYS], 14.0f, theme->text_muted,
                             14.0f, 16.0f);
                    app_text_fit(app, data, &style, 32.0f,
                                 app_baseline_center(app, 0.0f, 32.0f, &style));
                    app_tip(app, id, signal.hovered || signal.focus_visible, APP_TIP_ABOVE,
                            w + 6.0f, 32.0f, 8.0f, all, (Str8) {0});
                }
            } else {
                f32 x = left;
                for (u32 i = 0; i < count; i++) {
                    if (i > 0) {
                        app_rect(app, x, 16.0f, 1.0f, height - 32.0f, theme->divider, 0.0f);
                        x += 24.0f;
                    }
                    f32 text_w = app_measure(&style, parts[i]);
                    app_icon(app, app->icons[icons[i]], 14.0f, theme->text_muted, x + 8.0f,
                             height * 0.5f);
                    app_text_fit(app, parts[i], &style, x + 26.0f,
                                 app_baseline_center(app, 0.0f, height, &style));
                    x += 26.0f + text_w + 24.0f;
                }
            }
        }
    }
}

static void edital_list(App *app)
{
    UI_State *ui = app->ui;
    const Db_Cargo *cargo = &app->cargo;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    // Vindo de uma linha "No edital" (Cronograma, Notas), o voltar diz de onde.
    if (app->state.from_crono || app->state.from_note) {
        Str8 back = app->state.from_crono ? S8("Cronograma") : S8("Notas");
        if (app_back_link(app, ui_id(ui, S8("voltar")), back)) {
            app_go_back(app, false, false);
        }
        app_space_y(app, compact ? 10.0f : 16.0f);
    }
    edital_header(app);
    app_space_y(app, compact ? 16.0f : 24.0f);
    Str8 query = app_search_text(&app->edital_search);
    if (query.len > 0) {
        edital_results(app, query, width);
        return;
    }
    // Com alguma matéria concluída, todos os cartões abrem a coluna do selo: as barras e os números
    // ficam alinhados.
    App_CardGeometry geometry = app_card_geometry(width, compact, edital_value_width(compact));
    bool any_complete = false;
    for (u32 i = 0; i < cargo->materia_count; i++) {
        const Db_Item *item = app->materias[i].item;
        any_complete =
            any_complete || (item->leaf_count > 0 && item->done_count == item->leaf_count);
    }
    app_card_reserve_seal(app, &geometry,
                          ui_anim_f32(ui, ui_id(ui, S8("coluna-concluido")), APP_PROP_WIDTH,
                                      any_complete ? 1.0f : 0.0f, ui_motion(UI_DURATION_LONG)));
    // A meta completa só se couber em todos os cartões; senão, todos usam a curta.
    f32 name_room = (geometry.bar_width > 0.0f ? geometry.bar_x : geometry.value_right - 60.0f) -
                    32.0f - geometry.name_x;
    bool full_meta = !compact;
    for (u32 i = 0; i < cargo->materia_count && full_meta; i++) {
        Str8 meta = edital_card_meta(app, &cargo->materias[i], true);
        full_meta = app_measure(&app->text.block_meta, meta) <= name_room;
    }
    materia_rows_begin(app);
    UI_Style cards = {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .gap = compact ? 8.0f : 12.0f,
    };
    UI_NODE(ui, 0, 0, &cards)
    {
        for (u32 i = 0; i < cargo->materia_count; i++) {
            edital_card(app, i, &geometry, full_meta);
        }
    }
    app_space_y(app, EDITAL_FOOTER_H + (compact ? 8.0f : 16.0f)); // o rodapé preso não cobre o fim
}

static void screen_edital(App *app)
{
    if (app->has_cargo) {
        edital_list(app);
        return;
    }
    app_screen_header(app, APP_SCREEN_EDITAL, (Str8) {0}, nullptr);
    (void) app_state_no_cargo(app, (Str8) {0});
}

// Setas, Home e End na lista de matérias, com o foco num cartão: → abre (ou entra na árvore), ←
// fecha; ↑ e ↓ passam pelas árvores abertas. Devolve true se usou.
static bool edital_list_key(App *app, Key key)
{
    if (app->state.screen != APP_SCREEN_EDITAL || !app->has_cargo) {
        return false;
    }
    u32 count = app->cargo.materia_count;
    UI_Id focused = ui_focus_id(app->ui);
    i32 current = -1;
    for (u32 i = 0; i < count; i++) {
        if (app->card_ids[i] != 0 && app->card_ids[i] == focused) {
            current = (i32) i;
        }
    }
    if (current < 0 || count == 0) {
        return false;
    }
    // Uma matéria aberta tem a árvore no quadro anterior (App.rows): as setas entram nela.
    bool open = app_materia_open(app, current);
    i32 first_row = -1;    // a primeira linha da árvore desta matéria
    i32 previous_row = -1; // a última da árvore da matéria de cima
    for (u32 i = 0; i < app->row_count; i++) {
        const App_TreeRow *row = &app->rows[i];
        if (!row->navigable) {
            continue;
        }
        if (row->materia == current && first_row < 0) {
            first_row = (i32) i;
        }
        if (row->materia == current - 1) {
            previous_row = (i32) i;
        }
    }
    i32 target; // todo caso abaixo define ou sai
    switch (key) {
    case KEY_UP:
        if (previous_row >= 0) {
            materia_focus_row(app, (u32) previous_row);
            return true;
        }
        target = MAX(0, current - 1);
        break;
    case KEY_DOWN:
        if (open && first_row >= 0) {
            materia_focus_row(app, (u32) first_row);
            return true;
        }
        target = MIN((i32) count - 1, current + 1);
        break;
    case KEY_HOME:
        target = 0;
        break;
    case KEY_END:
        target = (i32) count - 1;
        break;
    case KEY_RIGHT:
        if (open && first_row >= 0) {
            materia_focus_row(app, (u32) first_row);
        } else if (!open) {
            edital_toggle(app, current);
        }
        return true;
    case KEY_LEFT:
        if (open) {
            edital_toggle(app, current);
        }
        return true;
    default:
        return false;
    }
    ui_focus_set(app->ui, app->card_ids[target], true);
    return true;
}

// ---- Ganchos da tela (App_ScreenInfo) ----------------------------------------------------------

// O passo de dados: as revisões e as questões são lidas na primeira vez e relidas quando mudaram
// (uma nota revisada, uma resposta) ou uma matéria acabou de abrir.
static void edital_load(App *app, bool entering, bool stale)
{
    (void) entering;
    if (app->has_cargo && (!app->study_loaded || stale || app->study_stale)) {
        app_study_load(app); // as colunas de revisão e questões das matérias abertas
    }
}

// As teclas do Edital, depois dos atalhos do app: o "voltar" do Edital aberto por "No edital", o
// Esc da busca e das matérias e as setas (nas árvores abertas e, fora delas, nos cartões).
static bool edital_input(App *app, const InputEvent *event)
{
    if (event->kind != INPUT_EVENT_KEY_DOWN || !app->has_cargo) {
        return false;
    }
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    if (mods == 0 && event->key == KEY_ESCAPE && (app->state.from_crono || app->state.from_note)) {
        // Aberto por "No edital", Esc é sempre "voltar" (precedência sobre a UI: ui.h).
        app_go_back(app, app_focus_visible(app), true);
        return true;
    }
    if (mods == 0 && event->key == KEY_ESCAPE && edital_escape(app)) {
        return true;
    }
    return mods == 0 && (materia_handle_key(app, event->key) || edital_list_key(app, event->key));
}

// O edital relido: a tabela de linhas apontava para a árvore velha; a linha que ia ganhar o foco
// volta pela chave.
static void edital_invalidate(App *app, const i32 *map, u32 old_count, bool switched)
{
    (void) map;
    (void) old_count;
    (void) switched;
    app->row_count = 0;
    app->reveal_item =
        app->reveal_item != nullptr ? app_item_by_key(app, app->reveal_item->key) : nullptr;
}
