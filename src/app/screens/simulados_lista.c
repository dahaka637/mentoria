// simulados_lista.c — Simulados: a lista, no padrão do Edital. O cabeçalho da página com a busca e
// o filtro (todos, realizados, pendentes); um cartão sem borda por simulado, com o título inteiro
// em até três linhas: o realizado (cada sessão entregue, da mais recente) com o ✓, a nota e os
// dados que couberem e, aberto, o acerto por disciplina em tabela e "Ver resultado"; o pendente com
// o relógio, as questões e o selo "Pendente" (ou "Em andamento", "Pausada") e, aberto, a data, a
// duração, a meta, a distribuição e Começar (docs/design-visual.md, "Simulados").

static constexpr f32 SIM_CARD_HEAD = 76.0f;     // o cabeçalho de um cartão com o título numa linha
static constexpr f32 SIM_CARD_TITLE_X = 72.0f;  // onde começam o título e a situação
static constexpr f32 SIM_CARD_TITLE_W = 240.0f; // o mínimo do título: os dados saem antes disso

static void app_confirm_open(App *app, App_ConfirmAction action, i64 target, Str8 subject,
                             UI_Id opener); // app_confirm.c

// "domingo, 22/11" de "AAAA-MM-DD"; "Sem data prevista" sem data.
static Str8 sim_date_long(Arena *arena, Str8 planned)
{
    App_DateTime date = {0};
    if (!app_date_parse_iso(planned, &date)) {
        return S8("Sem data prevista");
    }
    return str8_fmt(arena, "%s, %02d/%02d", APP_WEEKDAYS[date.weekday], date.day, date.month);
}

// "14/11/2026" de "AAAA-MM-DD ...".
static Str8 sim_date_full(Arena *arena, Str8 at)
{
    App_DateTime date = {0};
    if (at.len < 10 || !app_date_parse_iso(str8_prefix(at, 10), &date)) {
        return S8("—");
    }
    return str8_fmt(arena, "%02d/%02d/%04d", date.day, date.month, date.year);
}

// A cor de um acerto (neutra de 70% em diante: o número diz o resultado; âmbar de 50%, vermelho
// abaixo).
static Color sim_hit_color(const App_Theme *theme, u32 percent)
{
    return percent >= 70 ? theme->text : percent >= 50 ? theme->warn : theme->danger;
}

// O texto da busca (aparado) e o filtro escolhido.
static Str8 sim_query(const App_Sim *s) { return app_search_text(&s->search); }

static bool sim_matches(const App_Sim *s, Str8 title, bool done)
{
    u32 filter = s->filter_ready ? (u32) MAX(0, s->filter.selected) : 0;
    if ((filter == 1 && !done) || (filter == 2 && done)) {
        return false;
    }
    Str8 query = sim_query(s);
    u64 begin = 0;
    u64 end = 0;
    return query.len == 0 || str8_find_folded(title, query, &begin, &end);
}

static bool sim_scroll_anchor(App *app, UI_Id id, bool want); // simulados_prova.c

// O cartão aberto é este ("s:<sessão>" ou "p:<chave>")?
static bool sim_card_open(const App_Sim *s, Str8 card)
{
    return str8_equal(str8(s->open_card, s->open_card_len), card);
}

// Um cartão pela chave ("s:<sessão>" ou "p:<chave>"): a sessão do realizado (-1 se não é) ou a
// chave do pendente (vazia se não é).
typedef struct Sim_CardKey {
    i64 session;
    Str8 pending;
} Sim_CardKey;

static Sim_CardKey sim_card_key(Str8 card)
{
    Sim_CardKey key = {.session = -1};
    if (str8_starts_with(card, S8("s:"))) {
        if (!str8_to_i64(str8_skip(card, 2), &key.session)) {
            key.session = -1;
        }
    } else if (str8_starts_with(card, S8("p:"))) {
        key.pending = str8_skip(card, 2);
    }
    return key;
}

// O cartão do realizado `run` (ou do pendente `sim`) é o da chave?
static bool sim_card_is(Sim_CardKey key, const Db_SimuladoRun *run, const Db_SimuladoSummary *sim)
{
    return run != nullptr ? key.session >= 0 && run->session == key.session
                          : key.pending.len > 0 && str8_equal(key.pending, sim->key);
}

// O cabeçalho `id` do cartão `card` tem o foco: a lista o mantém construído (simulados_list).
static void sim_note_focus(App *app, UI_Id id, Str8 card)
{
    App_Sim *s = &app->sim;
    if (ui_focus_id(app->ui) == id && card.len <= sizeof s->focus_card) {
        memcpy(s->focus_card, card.data, card.len);
        s->focus_card_len = (u8) card.len;
    }
}

// Abre o cartão `card` (fechando o que estava aberto) ou o fecha.
static void sim_card_toggle(App_Sim *s, Str8 card)
{
    bool open = sim_card_open(s, card);
    s->open_card_len = open ? 0 : (u8) MIN(card.len, sizeof s->open_card);
    if (!open) {
        memcpy(s->open_card, card.data, s->open_card_len);
    }
    s->card_loaded = false;
    s->card_error = (Str8) {0};
}

// O cabeçalho da página (app_list_header_begin): "Simulados" e o resumo, com os botões da meta ao
// lado; à direita a busca e o filtro. O grupo da meta do dono: "Meta 9,50" com os botões − e + logo
// depois (ajustam de 0,10 em 0,10 a preferência do cargo) e, 24 dp adiante, "Mínimo do edital 5,00"
// (os botões vinham depois do mínimo e pareciam ajustá-lo). Com a meta que não pôde ser lida, "A
// meta não pôde ser lida" e "Tentar de novo". O texto na linha de base `base` (a do resumo, ao lado
// dele); os botões centrados nele.
static f32 sim_goal_group_width(const App *app)
{
    const App_Sim *s = &app->sim;
    const UI_TextStyle *style = &app->text.page_subtitle;
    if (s->goal_failed) {
        return app_measure(style, S8("A meta não pôde ser lida")) + 12.0f + 120.0f;
    }
    Arena *frame = app->frame_arena;
    f32 w = app_measure(style, str8_fmt(frame, "Meta %.*s",
                                        SIM_S(sim_points_text(frame, sim_goal_of(s))))) +
            8.0f + 2.0f * APP_HEADER_TOGGLE_SIZE; // os dois alvos encostados
    if (s->min_cents >= 0) {
        w += 24.0f + app_measure(style, str8_fmt(frame, "Mínimo do edital %.*s",
                                                 SIM_S(sim_points_text(frame, s->min_cents))));
    }
    return w;
}

static void sim_goal_group(App *app, f32 x, f32 base)
{
    UI_State *ui = app->ui;
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    const UI_TextStyle *style = &app->text.page_subtitle;
    f32 top = base - app_cap(app, style) * 0.5f - APP_HEADER_TOGGLE_SIZE * 0.5f;
    if (s->goal_failed) {
        Str8 text = S8("A meta não pôde ser lida");
        app_text_fit(app, text, style, x, base);
        f32 bx = x + app_measure(style, text) + 12.0f;
        App_Button retry = {
            .kind = APP_BUTTON_GHOST,
            .label = S8("Tentar de novo"),
            .text = &app->text.button_small,
            .box = app_place(bx, top - 2.0f, 116.0f, APP_HEADER_TOGGLE_SIZE + 4.0f),
            .flags = UI_NODE_ABSOLUTE,
        };
        retry.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("sim-meta-ler")), &retry).clicked) {
            s->dirty = true; // a lista (com a meta) relê
        }
        return;
    }
    i32 goal = sim_goal_of(s);
    Str8 meta = str8_fmt(frame, "Meta %.*s", SIM_S(sim_points_text(frame, goal)));
    app_text_fit(app, meta, style, x, base);
    x += app_measure(style, meta) + 8.0f;
    for (u32 b = 0; b < 2; b++) {
        bool up = b == 1;
        App_HeaderToggle step = {
            .id = ui_id(ui, up ? S8("sim-meta-mais") : S8("sim-meta-menos")),
            .icon = app->icons[up ? APP_ICON_PLUS : APP_ICON_MINUS],
            .tip = up ? S8("Aumentar a meta") : S8("Diminuir a meta"),
        };
        app_header_toggle(app, &step, x, top);
        if (step.clicked) {
            sim_set_goal(app, goal + (up ? SIM_GOAL_STEP : -SIM_GOAL_STEP));
        }
        x += APP_HEADER_TOGGLE_SIZE;
    }
    if (s->min_cents >= 0) {
        app_text_fit(
            app,
            str8_fmt(frame, "Mínimo do edital %.*s", SIM_S(sim_points_text(frame, s->min_cents))),
            style, x - 6.0f + 24.0f, base);
    }
}

static void sim_list_header(App *app, u32 done, u32 pending)
{
    UI_State *ui = app->ui;
    App_Sim *s = &app->sim;
    bool compact = app->layout.compact;
    Arena *frame = app->frame_arena;
    Str8 subtitle = S8("Treine no ritmo da prova");
    if (done + pending > 0) {
        subtitle = str8_fmt(frame, "%u %s · %u %s", done, done == 1 ? "realizado" : "realizados",
                            pending, pending == 1 ? "pendente" : "pendentes");
    }
    bool tools = done + pending > 0;
    f32 filter_w = app_list_filter_width(app);
    App_ListHeader header = {
        .screen = APP_SCREEN_SIMULADOS,
        .subtitle = subtitle,
        .search = tools ? &s->search : nullptr,
        .placeholder = S8("Buscar simulado…"),
        .search_arena = s->keep_arena,
        .search_max = 120,
        .tools = tools ? filter_w : 0.0f,
    };
    app_list_header_begin(app, &header);
    // O grupo da meta ao lado do resumo, quando cabe; senão, numa faixa embaixo do cabeçalho
    // (sim_goal_group: os botões sumiam quando não cabiam).
    bool goal_beside = false;
    if (tools) {
        f32 goal_x = header.title_x + app_measure(&app->text.page_subtitle, subtitle) + 24.0f;
        goal_beside = goal_x + sim_goal_group_width(app) <= header.limit;
        if (goal_beside) {
            sim_goal_group(app, goal_x, compact ? 43.0f : 52.0f); // a linha de base do resumo
        }
        if (!s->filter_ready) {
            app_combo_init(&s->filter, s->keep_arena);
            s->filter.selected = 0;
            s->filter_ready = true;
        }
        static const App_ComboItem items[] = {
            {.label = APP_STR8_INIT("Todos"), .color = UINT32_MAX},
            {.label = APP_STR8_INIT("Realizados"), .color = UINT32_MAX},
            {.label = APP_STR8_INIT("Pendentes"), .color = UINT32_MAX},
        };
        (void) app_combobox(app, ui_id(ui, S8("sim-filtro")), &s->filter,
                            &(App_ComboStyle) {.items = items,
                                               .count = ARRAY_COUNT(items),
                                               .width = filter_w,
                                               .placeholder = S8("Todos"),
                                               .label = S8("Mostrar os simulados"),
                                               .empty_prefix = S8("Nenhum filtro com “"),
                                               .empty_suffix = S8("”."),
                                               .flags = UI_NODE_ABSOLUTE,
                                               .x = header.tools_x,
                                               .y = header.field_y});
    }
    app_list_header_end(app);
    if (tools && !goal_beside) {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(app->layout.column), .height = ui_fixed(36.0f)})
        {
            sim_goal_group(app, 0.0f,
                           app_baseline_center(app, 0.0f, 36.0f, &app->text.page_subtitle));
        }
    }
}

// O lado esquerdo do cabeçalho de um cartão: o ícone de estado, o título e a linha de apoio.
typedef struct Sim_CardHead {
    App_IconId icon;
    Color icon_color;
    Str8 title;
    Str8 subtitle;
    Color subtitle_color; // 0 = secundário
} Sim_CardHead;

// A entrelinha do título de um cartão (o block_title: SemiBold 20; 16 no compacto).
static f32 sim_card_line(const App *app) { return app->layout.compact ? 22.0f : 26.0f; }

// Em quantas linhas o título cabe com a borda direita em `limit` (até 3: o título é inteiro).
static u32 sim_card_title_lines(const App *app, Str8 title, f32 limit)
{
    return quest_wrap_count(&app->text.block_title, title, limit - SIM_CARD_TITLE_X, 3u);
}

// A altura do cabeçalho com o título em `lines` linhas.
static f32 sim_card_head_height(const App *app, u32 lines)
{
    return SIM_CARD_HEAD + sim_card_line(app) * (f32) (lines - 1u);
}

// Os textos do cabeçalho, até `limit`, com o título em `lines` linhas; o ícone no meio da altura.
static void sim_card_head_texts(App *app, const Sim_CardHead *h, f32 limit, u32 lines)
{
    f32 extra = sim_card_head_height(app, lines) - SIM_CARD_HEAD;
    app_icon(app, app->icons[h->icon], 26.0f, h->icon_color, 36.0f, (SIM_CARD_HEAD + extra) * 0.5f);
    f32 tx = SIM_CARD_TITLE_X;
    constexpr f32 MID = SIM_CARD_HEAD * 0.5f;
    quest_title_block(app, &app->text.block_title, sim_card_line(app), h->title, lines, tx,
                      MID - 4.0f, limit - tx);
    UI_TextStyle sub = app->text.block_meta;
    if (color_a(h->subtitle_color) > 0) {
        sub.color = h->subtitle_color;
    }
    app_text_box(app, h->subtitle, &sub, tx, MID + 18.0f + extra, limit - tx, UI_ALIGN_START);
}

// Os dados à direita do cabeçalho de um realizado, em texto, sem ícones, divisórias nem pílula:
// "Nota 7,50" (SemiBold 16, na cor da meta), "74% de acerto", "3 h 28 min", "35 questões" e
// "15/11/2026" (13), 24 dp entre eles, nessa ordem; enquanto couberem (o título fica com
// SIM_CARD_TITLE_W), pela prioridade: a nota, a data, o acerto, o tempo, a quantidade.
enum {
    SIM_FACT_NOTA,
    SIM_FACT_ACERTO,
    SIM_FACT_TEMPO,
    SIM_FACT_QUESTOES,
    SIM_FACT_DATA,
    SIM_FACTS
};
typedef struct Sim_DoneHead {
    Str8 text[SIM_FACTS];
    bool shown[SIM_FACTS];
    f32 limit; // a borda direita do título
    u32 lines; // as linhas do título
} Sim_DoneHead;

static Sim_DoneHead sim_done_head(App *app, const Db_SimuladoRun *run, f32 width)
{
    Arena *frame = app->frame_arena;
    UI_TextStyle strong = app_text_style(app->fonts.semibold, APP_TYPE_ROW, 0);
    UI_TextStyle plain = app_text_style(app->fonts.regular, APP_TYPE_META, 0);
    Sim_DoneHead h = {
        .text =
            {
                [SIM_FACT_NOTA] =
                    str8_fmt(frame, "Nota %.*s", SIM_S(sim_points_text(frame, run->score_cents))),
                [SIM_FACT_ACERTO] =
                    str8_fmt(frame, "%u%% de acerto", app_percent(run->correct, run->total)),
                [SIM_FACT_TEMPO] = app_format_spent(frame, run->seconds),
                [SIM_FACT_QUESTOES] = app_format_count(frame, run->total, "questão", "questões"),
                [SIM_FACT_DATA] = sim_date_full(frame, run->delivered_at),
            },
    };
    static const u32 priority[SIM_FACTS] = {SIM_FACT_NOTA, SIM_FACT_DATA, SIM_FACT_ACERTO,
                                            SIM_FACT_TEMPO, SIM_FACT_QUESTOES};
    f32 right = width - 64.0f;
    f32 used = 0.0f;
    for (u32 k = 0; k < SIM_FACTS; k++) {
        u32 i = priority[k];
        f32 w = app_measure(i == SIM_FACT_NOTA ? &strong : &plain, h.text[i]) + 24.0f;
        if (right - used - w < SIM_CARD_TITLE_X + SIM_CARD_TITLE_W) {
            break;
        }
        h.shown[i] = true;
        used += w;
    }
    // O título é inteiro em até três linhas: enquanto não couber, sai o dado de menor prioridade
    // (a nota fica).
    for (u32 k = SIM_FACTS - 1u; k > 0; k--) {
        u32 i = priority[k];
        if (!h.shown[i] ||
            app_wrap(&app->text.block_title, run->title, right - used - SIM_CARD_TITLE_X).count <=
                3u) {
            continue;
        }
        h.shown[i] = false;
        used -= app_measure(&plain, h.text[i]) + 24.0f;
    }
    h.limit = right - used;
    h.lines = sim_card_title_lines(app, run->title, h.limit);
    return h;
}

// O selo à direita do cabeçalho de um pendente e a quantidade de questões, quando cabe.
typedef struct Sim_PendingHead {
    bool running, paused;
    Str8 seal;
    Str8 count; // vazia quando não cabe
    f32 limit;
    u32 lines;
} Sim_PendingHead;

static Sim_PendingHead sim_pending_head(App *app, const Db_SimuladoSummary *sim, f32 width)
{
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    Sim_PendingHead h = {.running = sim->open_session != 0 && s->has_prova};
    h.paused = h.running && s->paused_s > 0 && s->prova.id == sim->open_session;
    h.seal = S8("Pendente");
    if (h.running) {
        // Em andamento é o "aqui", sálvia (o verde é só do feito); pausada, o relógio parado diz
        // isso (aparecia "Em andamento" com a ampulheta, que é de processar, não de esperar).
        i64 left = sim_remaining(app);
        Str8 state = h.paused ? S8("Pausada") : S8("Em andamento");
        h.seal = left == INT64_MAX ? state
                                   : str8_fmt(frame, "%.*s · restam %.*s", SIM_S(state),
                                              SIM_S(sim_used_text(frame, left)));
    }
    f32 right = width - 64.0f - app_seal_width(app, h.seal) - 24.0f;
    // A quantidade em texto, como no realizado.
    UI_TextStyle plain = app_text_style(app->fonts.regular, APP_TYPE_META, 0);
    Str8 count = app_format_count(frame, sim->question_count, "questão", "questões");
    f32 count_w = app_measure(&plain, count) + 24.0f;
    if (right - count_w >= SIM_CARD_TITLE_X + SIM_CARD_TITLE_W) {
        h.count = count;
        right -= count_w;
    }
    h.limit = right;
    h.lines = sim_card_title_lines(app, sim->title, h.limit);
    return h;
}

// Uma linha da tabela do acerto por disciplina: o ladrilho, o nome inteiro (até três linhas), "7 de
// 10", a porcentagem e a barra na cor do acerto. Largo: em colunas, com o nome de x 58 até as
// colunas dos números; quando sobrariam menos de 240 dp ao nome, ele vai em cima e a barra e os
// números embaixo (12 dp de margem, 8 entre as linhas, os números em 96 dp à direita, 12 até a
// barra): 72 dp com o nome numa linha.
typedef struct Sim_AreaColumns {
    bool stacked;
    f32 name_w;         // a largura do nome
    f32 hits_r, rate_r; // largo: as bordas direitas de "7 de 10" e da porcentagem
    f32 bar_x, bar_w;
} Sim_AreaColumns;

static Sim_AreaColumns sim_area_columns(f32 width)
{
    constexpr f32 NAME_X = 58.0f;
    Sim_AreaColumns c = {.bar_w = MIN(360.0f, width * 0.3f)};
    c.bar_x = width - c.bar_w - 8.0f;
    c.rate_r = c.bar_x - 32.0f;
    c.hits_r = c.rate_r - 56.0f - 24.0f;
    c.name_w = c.hits_r - 96.0f - 24.0f - NAME_X;
    if (c.name_w < 240.0f) {
        c.stacked = true;
        c.name_w = width - NAME_X - 8.0f;
        c.bar_x = NAME_X;
        c.bar_w = MAX(0.0f, width - 8.0f - 96.0f - 12.0f - NAME_X);
    }
    return c;
}

// A altura da linha de `name` em `lines` linhas.
static f32 sim_area_row_height(const Sim_AreaColumns *c, u32 lines)
{
    f32 extra = QUEST_ROW_LINE * (f32) (lines - 1u);
    return (c->stacked ? 72.0f : 48.0f) + extra;
}

static void sim_area_row(App *app, const Db_SimuladoMateriaResult *m, u32 index,
                         const Sim_AreaColumns *c, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    UI_TextStyle name = app_text_style(app->fonts.medium, APP_TYPE_ROW, theme->text);
    u32 lines = quest_wrap_count(&name, m->name, c->name_w, 3u);
    f32 extra = QUEST_ROW_LINE * (f32) (lines - 1u);
    f32 h = sim_area_row_height(c, lines);
    u32 percent = app_percent(m->correct, m->total);
    Color tone = sim_hit_color(theme, percent);
    Str8 hits = str8_fmt(frame, "%u de %u", m->correct, m->total);
    Str8 rate = str8_fmt(frame, "%u%%", percent);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(h)})
    {
        // O ladrilho, os números e a barra na primeira linha do nome (largo) ou na dos números.
        f32 first = c->stacked ? 22.0f : 24.0f; // o meio da linha do nome
        i32 mi = app_materia_of(app, m->materia);
        if (mi >= 0) {
            const App_Materia *materia = &app->materias[mi];
            app_icon_tile(app, materia->icon, 12.0f, first - 16.0f, 32.0f, 14.0f,
                          theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT]);
        }
        quest_title_block(app, &name, QUEST_ROW_LINE, m->name, lines, 58.0f,
                          app_baseline_center(app, first - 10.0f, 20.0f, &name), c->name_w);
        UI_Id bar = ui_id_index(ui, S8("sim-disciplina"), index);
        if (c->stacked) {
            f32 cy = 12.0f + 20.0f + extra + 8.0f + 10.0f; // a segunda linha
            UI_TextStyle plain = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text);
            UI_TextStyle strong = app_text_style(app->fonts.semibold, APP_TYPE_META, tone);
            f32 base = app_baseline_center(app, cy - 10.0f, 20.0f, &plain);
            f32 rate_w = app_measure(&strong, rate);
            app_text_fit(app, rate, &strong, width - 8.0f - rate_w, base);
            app_text_box(app, hits, &plain, width - 8.0f - rate_w - 8.0f - 80.0f, base, 80.0f,
                         UI_ALIGN_END);
            app_progress_bar(app, bar, c->bar_x, cy - 4.0f, c->bar_w, 8.0f,
                             app_fraction(m->correct, m->total), tone);
        } else {
            UI_TextStyle cell = app_text_style(app->fonts.regular, APP_TYPE_ROW, theme->text);
            UI_TextStyle strong = app_text_style(app->fonts.semibold, APP_TYPE_ROW, tone);
            f32 base = app_baseline_center(app, first - 10.0f, 20.0f, &cell);
            app_text_box(app, hits, &cell, c->hits_r - 96.0f, base, 96.0f, UI_ALIGN_END);
            app_text_box(app, rate, &strong, c->rate_r - 56.0f, base, 56.0f, UI_ALIGN_END);
            app_progress_bar(app, bar, c->bar_x, first - 4.0f, c->bar_w, 8.0f,
                             app_fraction(m->correct, m->total), tone);
        }
        app_rect(app, 0.0f, h - 1.0f, width, 1.0f, theme->hairline, 0.0f);
    }
}

// O corpo de um realizado aberto: a tabela do acerto por disciplina e o rodapé com o que o
// cabeçalho fechado não coube (o tempo, a quantidade, a data), o descarte (um ícone discreto, que
// pede confirmação) e "Ver resultado" (o rodapé repetia o tempo e a nota).
static void sim_done_body(App *app, const Db_SimuladoRun *run, const Sim_DoneHead *hd, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    const Db_SimuladoResult *r = &s->card_result;
    if (s->card_error.len > 0) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .padding = {.left = 12.0f}})
        {
            if (app_empty_block(app, S8("Não foi possível carregar o desempenho"),
                                app_user_message(frame, s->card_error), app->icons[APP_ICON_UNDO],
                                S8("Tentar de novo"))
                    .clicked) {
                s->card_loaded = false; // o próximo passo de dados lê de novo
                s->card_error = (Str8) {0};
            }
        }
        return;
    }
    Sim_AreaColumns columns = sim_area_columns(width);
    if (!columns.stacked) { // as legendas só valem para as colunas
        UI_TextStyle label = app->text.row_meta;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(34.0f)})
        {
            f32 base = app_baseline_center(app, 0.0f, 34.0f, &label);
            app_text_fit(app, S8("Matéria"), &label, 12.0f, base);
            app_text_box(app, S8("Acertos"), &label, columns.hits_r - 96.0f, base, 96.0f,
                         UI_ALIGN_END);
            app_text_box(app, S8("Taxa"), &label, columns.rate_r - 96.0f, base, 96.0f,
                         UI_ALIGN_END);
            app_rect(app, 0.0f, 33.0f, width, 1.0f, theme->divider, 0.0f);
        }
    }
    for (u32 i = 0; i < r->materia_count; i++) {
        sim_area_row(app, &r->materias[i], i, &columns, width);
    }
    app_space_y(app, APP_SPACE_3);
    // O que o cabeçalho fechado deixou de fora, na mesma ordem (a nota ele sempre mostra): ao lado
    // das ações quando cabe; senão, numa linha própria acima delas, quebrando.
    Str8 left = {0};
    for (u32 i = SIM_FACT_ACERTO; i < SIM_FACTS; i++) {
        if (!hd->shown[i]) {
            left = str8_fmt(frame, "%.*s%s%.*s", SIM_S(left), left.len > 0 ? "  ·  " : "",
                            SIM_S(hd->text[i]));
        }
    }
    Str8 action = S8("Ver resultado");
    f32 w = 48.0f + app_measure(&app->text.button, action);
    f32 reset_x = width - w - APP_SPACE_3 - APP_HEADER_TOGGLE_SIZE;
    UI_TextStyle meta = app->text.row_meta;
    bool beside = app_measure(&meta, left) <= reset_x - 24.0f - 12.0f;
    if (left.len > 0 && !beside) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .padding = {.left = 12.0f}})
        {
            UI_TextStyle wrapped = sim_paragraph(app, APP_TYPE_META, meta.color);
            ui_text(ui, left, &wrapped);
        }
    }
    constexpr f32 FOOT = 64.0f;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(FOOT)})
    {
        // Abre o resultado: sem o ▶, que diria começar uma prova.
        App_Button button = {
            .kind = APP_BUTTON_PRIMARY,
            .label = action,
            .text = &app->text.button,
            .box = app_place(width - w, (FOOT - 40.0f) * 0.5f, w, 40.0f),
            .flags = UI_NODE_ABSOLUTE,
        };
        button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        UI_Id access = ui_id_index(ui, S8("sim-acessar"), (u64) run->session);
        App_HeaderToggle reset = {
            .id = ui_id_index(ui, S8("sim-resetar"), (u64) run->session),
            .icon = app->icons[APP_ICON_UNDO],
            .tip = S8("Descartar esta tentativa"),
        };
        if (s->list.history_count > 0 && run == &s->list.history[0]) {
            s->ids[APP_SIM_ID_ACCESS] = access;
            s->ids[APP_SIM_ID_RESET] = reset.id;
        }
        if (app_button(app, access, &button).clicked) {
            sim_defer(app, APP_SIM_PENDING_RESULT, (Str8) {0}, run->session, APP_SIM_LIST);
        }
        app_header_toggle(app, &reset, reset_x, (FOOT - APP_HEADER_TOGGLE_SIZE) * 0.5f);
        if (reset.clicked) {
            app_confirm_open(app, APP_CONFIRM_SIM_RESET, run->session, run->title, reset.id);
        }
        if (left.len > 0 && beside) {
            app_text_box(app, left, &meta, 12.0f, app_baseline_center(app, 0.0f, FOOT, &meta),
                         reset_x - 24.0f - 12.0f, UI_ALIGN_START);
        }
    }
}

// O cartão de uma sessão entregue: o ✓, o título, a situação e os números; aberto, o acerto por
// disciplina e "Ver resultado" (o resultado e a correção).
static void sim_done_card(App *app, const Db_SimuladoRun *run, u32 index, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    Str8 card = str8_fmt(frame, "s:%lld", (long long) run->session);
    bool open = sim_card_open(s, card);
    UI_Id id = ui_id_index(ui, S8("sim-cartao"), (u64) run->session);
    if (index == 0) {
        s->ids[APP_SIM_ID_HISTORY] = id;
    }
    sim_note_focus(app, id, card);
    UI_Id card_id = ui_id_index(ui, S8("sim-cartao-fundo"), (u64) run->session);
    f32 opened =
        ui_anim_f32(ui, card_id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    Sim_DoneHead hd = sim_done_head(app, run, width);
    bool reached = sim_goal_reached(run, sim_goal_of(&app->sim));
    Color status = sim_goal_color(theme, run, sim_goal_of(&app->sim));
    Str8 situation = str8_fmt(
        frame, "%s (meta %.*s)", reached ? "Meta atingida" : "Abaixo da meta",
        SIM_S(sim_points_text(frame, sim_goal_cents(run->max_cents, sim_goal_of(&app->sim)))));
    if (run->essays_waiting > 0) { // a nota parcial: a meta só depois das correções
        situation = str8_fmt(frame, "Nota parcial · %u %s", run->essays_waiting,
                             run->essays_waiting == 1 ? "discursiva aguardando correção"
                                                      : "discursivas aguardando correção");
        status = app_tone_style(theme, APP_TONE_INFO).text;
    }
    if (str8_equal(run->delivered_by, S8("tempo"))) {
        situation = str8_fmt(frame, "%.*s · entregue pelo tempo", SIM_S(situation));
    }
    UI_Style style = app_card_style(app, width, opened);
    UI_NODE(ui, card_id, 0, &style)
    {
        UI_Signal signal = ui_signal(ui, id);
        f32 head_h = sim_card_head_height(app, hd.lines);
        f32 mid = head_h * 0.5f; // os dados, o selo e a seta no meio do cabeçalho
        UI_Style head = {
            .width = ui_fixed(width),
            .height = ui_fixed(head_h),
            .background = app_row_veil(app, id, signal),
            .radius = ui_corners_all(APP_CARD_RADIUS),
            .focus_ring = {.inside = true, .inset = {3.0f, 3.0f, 3.0f, 3.0f}, .radius = 10.0f},
        };
        UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &head)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                            .states = open ? (u16) UI_SEM_EXPANDED
                                                           : (u16) UI_SEM_COLLAPSED});
            if (opened > 0.0f) {
                app_rect(app, 0.0f, 0.0f, width, head_h,
                         app_alpha(theme->overlay, (theme->dark ? 0.03f : 0.035f) * opened),
                         APP_CARD_RADIUS);
            }
            app_icon(app, app->icons[open ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN], 13.0f,
                     signal.hovered || open ? theme->text : theme->text_muted, width - 32.0f, mid);
            Color score_color = run->essays_waiting > 0 ? theme->text : status; // a parcial
            UI_TextStyle strong = app_text_style(app->fonts.semibold, APP_TYPE_ROW, score_color);
            UI_TextStyle plain = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text);
            f32 right = width - 64.0f;
            for (i32 i = SIM_FACTS - 1; i >= 0;
                 i--) { // da direita para a esquerda, na ordem visual
                if (!hd.shown[i]) {
                    continue;
                }
                const UI_TextStyle *ink = i == SIM_FACT_NOTA ? &strong : &plain;
                f32 w = app_measure(ink, hd.text[i]);
                app_text_fit(app, hd.text[i], ink, right - w,
                             app_baseline_center(app, mid - 10.0f, 20.0f, ink));
                right -= w + 24.0f;
            }
            sim_card_head_texts(app,
                                &(Sim_CardHead) {.icon = APP_ICON_CIRCLE_CHECK_REGULAR,
                                                 .icon_color = theme->accent,
                                                 .title = run->title,
                                                 .subtitle = situation,
                                                 .subtitle_color = status},
                                hd.limit, hd.lines);
        }
        if (signal.clicked) {
            sim_card_toggle(s, card);
            open = !open;
            app_request_frame(app); // o resultado vem no passo de dados (sim_card_load)
        }
        App_CardReveal reveal = app_card_reveal(app, card_id, open, 320.0f);
        if ((open || reveal.reveal > 0.0f) && s->card_loaded && sim_card_open(s, card)) {
            UI_Style body = app_card_body_style(width, 24.0f, 24.0f, reveal);
            UI_NODE(ui, 0, 0, &body) { sim_done_body(app, run, &hd, width - 48.0f); }
        }
    }
}

// "Língua Portuguesa 10 · Raciocínio Lógico 5": a distribuição do edital, quando o simulado é a
// prova inteira (o banco só resume o total das questões dos outros).
static Str8 sim_distribution(App *app)
{
    Str8 text = {0};
    for (u32 i = 0; i < app->cargo.materia_count; i++) {
        const Db_Item *item = &app->cargo.materias[i];
        if (item->questions <= 0) {
            continue;
        }
        text = str8_fmt(app->frame_arena, "%.*s%s%.*s %d", SIM_S(text), text.len > 0 ? "  ·  " : "",
                        SIM_S(item->name), item->questions);
    }
    return text;
}

// O cartão de um simulado sem entrega: o relógio, o título, a data prevista e a duração; à direita
// as questões e o selo ("Pendente" ou, com a prova aberta, "Em andamento · restam 1h20"); aberto,
// a nota mínima, a distribuição por disciplina e Começar (ou Continuar).
static void sim_pending_card(App *app, const Db_SimuladoSummary *sim, u32 index, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Sim *s = &app->sim;
    Arena *frame = app->frame_arena;
    Str8 card = str8_fmt(frame, "p:%.*s", SIM_S(sim->key));
    bool open = sim_card_open(s, card);
    Sim_PendingHead ph = sim_pending_head(app, sim, width);
    bool running = ph.running;
    UI_Id id = ui_id_index(ui, S8("sim-pendente"), hash_str8(sim->key, 0));
    if (index == 0) {
        s->ids[APP_SIM_ID_NEXT] = id;
    }
    sim_note_focus(app, id, card);
    UI_Id card_id = ui_id_index(ui, S8("sim-pendente-fundo"), hash_str8(sim->key, 0));
    if (open) {
        app_anchor_node(app, APP_ANCHOR_SIM_CARD, card_id); // o tutorial
    }
    if (open && s->scroll_card) {
        s->scroll_card = sim_scroll_anchor(app, card_id, true); // aberto pelo Cronograma
    }
    f32 opened =
        ui_anim_f32(ui, card_id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    Str8 subtitle = str8_fmt(frame, "%.*s · %.*s", SIM_S(sim_date_long(frame, sim->planned_on)),
                             SIM_S(sim_duration_text(frame, sim->duration_minutes)));
    UI_Style style = app_card_style(app, width, opened);
    UI_NODE(ui, card_id, 0, &style)
    {
        UI_Signal signal = ui_signal(ui, id);
        f32 head_h = sim_card_head_height(app, ph.lines);
        f32 mid = head_h * 0.5f; // os dados, o selo e a seta no meio do cabeçalho
        UI_Style head = {
            .width = ui_fixed(width),
            .height = ui_fixed(head_h),
            .background = app_row_veil(app, id, signal),
            .radius = ui_corners_all(APP_CARD_RADIUS),
            .focus_ring = {.inside = true, .inset = {3.0f, 3.0f, 3.0f, 3.0f}, .radius = 10.0f},
        };
        UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &head)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                            .states = open ? (u16) UI_SEM_EXPANDED
                                                           : (u16) UI_SEM_COLLAPSED});
            if (opened > 0.0f) {
                app_rect(app, 0.0f, 0.0f, width, head_h,
                         app_alpha(theme->overlay, (theme->dark ? 0.03f : 0.035f) * opened),
                         APP_CARD_RADIUS);
            }
            app_icon(app, app->icons[open ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN], 13.0f,
                     signal.hovered || open ? theme->text : theme->text_muted, width - 32.0f, mid);
            f32 right = width - 64.0f;
            if (running) {
                right =
                    app_seal(app, ph.seal, ph.paused ? APP_ICON_CIRCLE_PAUSE : APP_ICON_CLOCK,
                             app_tone_style(theme, APP_TONE_INFO).text, theme->info, right, mid);
            } else {
                right = app_seal(app, ph.seal, APP_ICON_CLOCK, theme->text, 0, right, mid);
            }
            if (ph.count.len > 0) {
                UI_TextStyle plain = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text);
                f32 count_w = app_measure(&plain, ph.count);
                app_text_fit(app, ph.count, &plain, right - 24.0f - count_w,
                             app_baseline_center(app, mid - 10.0f, 20.0f, &plain));
            }
            sim_card_head_texts(
                app,
                &(Sim_CardHead) {.icon = ph.paused ? APP_ICON_CIRCLE_PAUSE : APP_ICON_CLOCK,
                                 .icon_color = running ? theme->info : theme->text_muted,
                                 .title = sim->title,
                                 .subtitle = subtitle},
                ph.limit, ph.lines);
        }
        if (signal.clicked) {
            sim_card_toggle(s, card);
            open = !open;
        }
        App_CardReveal reveal = app_card_reveal(app, card_id, open, 160.0f);
        if (open || reveal.reveal > 0.0f) {
            UI_Style body = app_card_body_style(width, 72.0f, 24.0f, reveal);
            UI_NODE(ui, 0, 0, &body)
            {
                f32 inner = width - 96.0f;
                UI_TextStyle text = sim_paragraph(app, APP_TYPE_BODY, theme->text_muted);
                Str8 facts = str8_fmt(frame, "%u questões em %.*s", sim->question_count,
                                      SIM_S(sim_duration_text(frame, sim->duration_minutes)));
                if (sim->max_cents > 0) {
                    facts = str8_fmt(frame, "%.*s · meta %.*s de %.*s", SIM_S(facts),
                                     SIM_S(sim_points_text(
                                         frame, sim_goal_cents(sim->max_cents, sim_goal_of(s)))),
                                     SIM_S(sim_points_text(frame, sim->max_cents)));
                    if (s->min_cents >= 0) { // a nota mínima do edital, na escala deste simulado
                        facts = str8_fmt(frame, "%.*s (mínimo do edital %.*s)", SIM_S(facts),
                                         SIM_S(sim_points_text(
                                             frame, sim_goal_cents(sim->max_cents, s->min_cents))));
                    }
                }
                Str8 spread = sim->complete ? sim_distribution(app) : (Str8) {0};
                UI_NODE(ui, 0, 0,
                        &(UI_Style) {.width = ui_fixed(inner),
                                     .direction = UI_DIRECTION_COLUMN,
                                     .gap = APP_SPACE_2})
                {
                    ui_text(ui, facts, &text);
                    if (spread.len > 0) {
                        ui_text(ui, spread, &text);
                    }
                    ui_text(ui, S8("O gabarito só aparece depois de confirmar as respostas."),
                            &app->text.row_meta);
                }
                app_space_y(app, APP_SPACE_4);
                Str8 action = running ? S8("Continuar simulado") : S8("Começar simulado");
                f32 w = 26.0f + 12.0f + 8.0f + app_measure(&app->text.button, action) + 22.0f;
                App_Button button = {
                    .kind = APP_BUTTON_PRIMARY,
                    .icon = app->icons[APP_ICON_PLAY],
                    .icon_size = 11.0f,
                    .label = action,
                    .text = &app->text.button,
                    .box = {.width = ui_fixed(w),
                            .height = ui_fixed(40.0f),
                            .radius = ui_corners_all(APP_BUTTON_RADIUS)},
                };
                UI_Id start = index == 0 ? sim_id(app, APP_SIM_ID_START, S8("sim-comecar"))
                                         : ui_id_index(ui, S8("sim-comecar"), index);
                if (app_button(app, start, &button).clicked) {
                    sim_defer(app, APP_SIM_PENDING_START, sim->key, 0, APP_SIM_LIST);
                }
            }
        }
    }
}

// A lista: o cabeçalho e os cartões (os realizados, do mais recente, e os pendentes, o próximo
// primeiro).
static void simulados_list(App *app)
{
    App_Sim *s = &app->sim;
    UI_State *ui = app->ui;
    f32 width = app->layout.column;
    bool ready = app->db != nullptr && app->has_cargo && s->error.len == 0;
    u32 done = ready ? s->list.history_count : 0;
    u32 pending = ready ? s->list.upcoming_count : 0;
    // Aberta pelo Cronograma (o cartão de um simulado), o voltar diz de onde, como no Edital.
    if (app->state.from_crono) {
        if (app_back_link(app, ui_id(ui, S8("voltar")), S8("Cronograma"))) {
            app_go_back(app, false, false);
        }
        app_space_y(app, app->layout.compact ? 10.0f : 16.0f);
    }
    sim_list_header(app, done, pending);
    app_space_y(app, app->layout.compact ? 16.0f : 24.0f);
    if (app_state_no_cargo(app, S8("Os simulados seguem a prova do edital em estudo.")) ||
        app_state_load_error(app, S8("os simulados"), s->error)) {
        return;
    }
    if (done + pending == 0) {
        (void) app_empty_module(
            app, S8("Nenhum simulado preparado"),
            S8("Peça ao agente um simulado no formato e no tempo da sua prova."),
            &(App_EmptyOffer) {
                .ask = S8("Pedir um simulado"),
                .ask_key = S8("simulados-vazio"),
                .suggest =
                    {
                        .title = S8("Preparar um simulado?"),
                        .text = S8("O agente monta uma prova no formato, no tempo e na "
                                   "distribuição do seu edital. Ela aparece aqui quando estiver "
                                   "pronta."),
                        .action = S8("Preparar o simulado"),
                        .prompt = S8("Prepare um simulado para o edital em estudo, no formato, "
                                     "no tempo e na distribuição das matérias da prova; siga o "
                                     "método do brain e importe o simulado no app."),
                        .icon = APP_ICON_CLIPBOARD,
                    },
            });
        return;
    }
    // Os cartões numa lista virtual (ui.h, "Listas longas"): só os que aparecem viram nós (com 500
    // sessões entregues, o quadro parado montava todos). O aberto, os que animam (abrindo ou
    // fechando) e o que tem o foco ficam construídos onde estiverem; os outros, fechados, têm a
    // altura do cabeçalho. O espaço entre os cartões fica dentro de cada item (a lista não tem
    // gap).
    Arena *frame = app->frame_arena;
    f32 gap = app->layout.compact ? 8.0f : 12.0f;
    u32 total = done + pending;
    u32 *items = PUSH_ARRAY_NO_ZERO(frame, u32, total + 1u); // < done: realizado; senão pendente
    f32 *heights = PUSH_ARRAY_NO_ZERO(frame, f32, total + 1u);
    bool *pinned = PUSH_ARRAY_NO_ZERO(frame, bool, total + 1u);
    // Só três cartões podem pedir para ficar construídos: o aberto, o que fechou depois dele (o
    // recolher anima) e o que tinha o foco no último quadro (sim_note_focus). Só eles consultam as
    // animações aqui; os outros, fechados e parados, nem calculam o id.
    Str8 open_card = str8(s->open_card, s->open_card_len);
    if (!str8_equal(open_card, str8(s->shown_card, s->shown_card_len))) {
        memcpy(s->closing_card, s->shown_card, s->shown_card_len);
        s->closing_card_len = s->shown_card_len;
        memcpy(s->shown_card, s->open_card, s->open_card_len);
        s->shown_card_len = s->open_card_len;
    }
    Sim_CardKey watched[3] = {sim_card_key(open_card),
                              sim_card_key(str8(s->closing_card, s->closing_card_len)),
                              sim_card_key(str8(s->focus_card, s->focus_card_len))};
    s->focus_card_len = 0; // o cartão com o foco anota de novo ao ser construído
    UI_Id focus = ui_focus_id(ui);
    // Os cartões tiram os ids dentro da lista (a semente dela): os daqui, antes dela, também.
    UI_Id list_id = ui_id(ui, S8("sim-lista"));
    // A prova aberta (em andamento ou pausada) vem primeiro, antes dos realizados: é o "aqui" (com
    // muitos realizados, ela ficava no fim da lista). `first_pending` é o pendente que leva os ids
    // do teclado (o aberto, ou o próximo).
    u32 open_pending = UINT32_MAX;
    for (u32 j = 0; j < pending && s->has_prova; j++) {
        if (s->list.upcoming[j].open_session != 0) {
            open_pending = j;
            break;
        }
    }
    u32 first_pending = open_pending != UINT32_MAX ? open_pending : 0u;
    u32 shown = 0;
    for (u32 p = 0; p < total; p++) {
        u32 i = p;
        if (open_pending != UINT32_MAX) {
            i = p == 0      ? done + open_pending
                : p <= done ? p - 1u
                            : done + (p - done - 1u < open_pending ? p - done - 1u : p - done);
        }
        bool is_done = i < done;
        const Db_SimuladoRun *run = is_done ? &s->list.history[i] : nullptr;
        const Db_SimuladoSummary *sim = is_done ? nullptr : &s->list.upcoming[i - done];
        if (!sim_matches(s, is_done ? run->title : sim->title, is_done)) {
            continue;
        }
        pinned[shown] = false;
        // A altura do cabeçalho, medida como o cartão mede (o título em até três linhas).
        f32 card = sim_card_head_height(app, is_done ? sim_done_head(app, run, width).lines
                                                     : sim_pending_head(app, sim, width).lines);
        if (sim_card_is(watched[0], run, sim) || sim_card_is(watched[1], run, sim) ||
            sim_card_is(watched[2], run, sim)) {
            bool open = sim_card_is(watched[0], run, sim);
            u64 index = is_done ? (u64) run->session : hash_str8(sim->key, 0);
            UI_Id id = ui_id_with(
                ui_id_in(list_id, is_done ? S8("sim-cartao") : S8("sim-pendente")), index);
            UI_Id card_id = ui_id_with(
                ui_id_in(list_id, is_done ? S8("sim-cartao-fundo") : S8("sim-pendente-fundo")),
                index);
            // As mesmas consultas do cartão (o mesmo alvo dá o mesmo valor).
            f32 opened = ui_anim_f32(ui, card_id, APP_PROP_ALPHA, open ? 1.0f : 0.0f,
                                     ui_motion(UI_DURATION_FAST));
            App_CardReveal reveal = app_card_reveal(app, card_id, open, is_done ? 320.0f : 160.0f);
            pinned[shown] = open || opened > 0.0f || reveal.reveal > 0.0f ||
                            reveal.content > 0.0f || (id == focus && focus != 0);
            // A altura de verdade (o corpo do aberto), a do último layout: as posições dos cartões
            // depois dele saem certas, e o que aparece embaixo de um aberto fora da tela é
            // construído.
            Rect last = ui_rect(ui, card_id);
            if (pinned[shown] && !rect_is_empty(last)) {
                card = rect_height(last) / app->scale;
            }
        }
        heights[shown] = card + gap;
        items[shown++] = i;
    }
    if (shown > 0) {
        heights[shown - 1u] -= gap; // o último sem o espaço depois
    }
    // A folga: três cartões acima e abaixo da área visível (a roda anda menos que isso por quadro;
    // meia tela, o padrão, construía o dobro dos cartões que aparecem).
    app_anchor_node(app, APP_ANCHOR_SIMULADOS, list_id);
    UI_List list =
        ui_list_begin(ui, list_id,
                      &(UI_ListParams) {.scroll = app->content_id,
                                        .heights = heights,
                                        .count = shown,
                                        .margin = 3.0f * (SIM_CARD_HEAD + gap)},
                      &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN});
    for (u32 k = 0; k < shown; k++) {
        u32 i = items[k];
        // O primeiro de cada lado guarda o id para o teclado, construído ou não.
        if (pending > 0 && i == done + first_pending) {
            s->ids[APP_SIM_ID_NEXT] = ui_id_index(
                ui, S8("sim-pendente"), hash_str8(s->list.upcoming[first_pending].key, 0));
        } else if (i == 0) {
            s->ids[APP_SIM_ID_HISTORY] =
                ui_id_index(ui, S8("sim-cartao"), (u64) s->list.history[0].session);
        }
        if (!ui_list_item(ui, &list, k, pinned[k])) {
            continue;
        }
        UI_Style item = {
            .width = ui_fixed(width),
            .direction = UI_DIRECTION_COLUMN,
            .padding = {.bottom = k + 1u < shown ? gap : 0.0f},
        };
        UI_NODE(ui, 0, 0, &item)
        {
            if (i < done) {
                sim_done_card(app, &s->list.history[i], i, width);
            } else {
                u32 j = i - done; // o primeiro pendente (o aberto, ou o próximo) é o 0 do teclado
                sim_pending_card(app, &s->list.upcoming[j], j == first_pending ? 0u : j + 1u,
                                 width);
            }
        }
    }
    ui_list_end(ui);
    if (shown == 0) { // não encontrar não é não ter: o que desfaz a busca ou o filtro
        // A busca, o filtro ou os dois, ditos e desfeitos juntos (com os dois, só a busca era dita,
        // e o filtro seguia esvaziando a lista).
        bool searching = sim_query(s).len > 0;
        bool filtered = s->filter_ready && s->filter.selected > 0;
        Str8 text = searching && filtered ? S8("Nenhum simulado com esta busca e este filtro.")
                    : searching           ? S8("Nenhum título com essa busca.")
                                          : S8("Nenhum simulado neste filtro.");
        Str8 label = searching && filtered ? S8("Limpar busca e filtro")
                     : searching           ? S8("Limpar busca")
                                           : S8("Limpar filtro");
        if (app_empty_block(app, S8("Nenhum simulado encontrado"), text, (App_Icon) {0}, label)
                .clicked) {
            if (searching) {
                app_search_clear(&s->search);
            }
            if (filtered) {
                s->filter.selected = 0;
            }
        }
    }
}
