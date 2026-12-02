// evolucao.c — Evolução (docs/design-visual.md, "Evolução"): o cabeçalho com o ladrilho e os cinco
// números com as metas (horas, questões, tópicos, notas, simulados) e uma página de cartões, um
// embaixo do outro: as etapas da preparação, os radares do estudo teórico e do último simulado, a
// consistência, a evolução do acerto, a atividade de estudo, a nota nos simulados, o progresso por
// disciplina e as observações do agente. Tudo é a preparação inteira; nada inventa histórico
// ausente.
#include "evolucao_data.c"
#include "evolucao_pecas.c"
#include "evolucao_graficos.c"
#include "evolucao_secoes.c"

// ---- O cabeçalho -------------------------------------------------------------------------------

static constexpr f32 EVO_GOAL_H = 116.0f;     // um cartão de número do cabeçalho
static constexpr f32 EVO_GOAL_MIN_W = 236.0f; // abaixo disso, os cartões quebram em mais linhas
static constexpr f32 EVO_GOAL_GAP = 14.0f;

// Um cartão de número do cabeçalho em (x, y), `w` de largura: o ícone e o rótulo, o valor e,
// embaixo, o que ele mede ("de 268 h previstas até hoje · 52%") com a barra, que enche ao abrir a
// aba (a porcentagem passa de 100%; a barra, não). Rodada 18 de layout: o ícone sem o ladrilho com
// contorno, o valor no degrau dos números e a meta numa linha própria (ela sumia no estreito, e
// "52%" ficava sem dizer de quê).
static void evo_goal_card(App *app, UI_Id id, App_IconId icon, Str8 label, Str8 value, Str8 context,
                          f64 fraction, bool bar, f32 x, f32 y, f32 w)
{
    const App_Theme *theme = app->theme;
    bool compact = app->layout.compact;
    UI_Style card = app_place(x, y, w, EVO_GOAL_H);
    card.background = app_panel_glass(app);
    card.backdrop = true;
    card.radius = ui_corners_all(APP_CARD_RADIUS);
    UI_NODE(app->ui, id, UI_NODE_ABSOLUTE, &card)
    {
        constexpr f32 PAD = 18.0f;
        f32 room = w - 2.0f * PAD;
        app_icon(app, app->icons[icon], 14.0f, theme->text_muted, PAD + 7.0f, 23.0f);
        UI_TextStyle label_style = app_text_style(app->fonts.medium, APP_TYPE_META, theme->text);
        app_text_box(app, label, &label_style, PAD + 22.0f, 28.0f, room - 22.0f, UI_ALIGN_START);
        UI_TextStyle value_style = app_text_style(
            app->fonts.semibold, compact ? APP_TYPE_SECTION : APP_TYPE_NUMBER, theme->text);
        app_text_box(app, value, &value_style, PAD, compact ? 58.0f : 63.0f, room, UI_ALIGN_START);
        UI_TextStyle context_style =
            app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        app_text_box(app, context, &context_style, PAD, 85.0f, room, UI_ALIGN_START);
        if (bar) {
            f32 shown =
                ui_anim_f32_from(app->ui, id, APP_PROP_BAR, 0.0f, (f32) CLAMP(fraction, 0.0, 1.0),
                                 (UI_Motion) {.duration_ms = EVO_ENTER_MS});
            app_bar(app, PAD, 98.0f, room, 6.0f, shown);
        }
    }
}

// Os cinco números da preparação (evo_goals), lado a lado na coluna; sem largura, em linhas de três
// ou menos (nunca quatro e um sozinho embaixo).
static void evolucao_goals(App *app, f32 width)
{
    const Db_Evolution *e = &app->evolucao.source;
    Arena *frame = app->frame_arena;
    Evo_Goal goals[EVO_GOALS];
    evo_goals(e, app->today, goals);
    static const App_IconId icons[EVO_GOALS] = {APP_ICON_CLOCK, APP_ICON_LAYER_GROUP,
                                                APP_ICON_BOOK_OPEN, APP_ICON_PEN_TO_SQUARE,
                                                APP_ICON_BULLSEYE};
    // O que cada número conta, dito ("Questões feitas" eram as distintas do acervo; "Notas
    // revisadas", as revisadas ao menos uma vez).
    static const char *const labels[EVO_GOALS] = {"Horas estudadas", "Questões respondidas",
                                                  "Tópicos estudados", "Notas revisadas",
                                                  "Simulados entregues"};
    static const char *const contexts[EVO_GOALS] = {"previstas até hoje", "do acervo", "do edital",
                                                    "ao menos uma vez", "sem os descartados"};
    u32 columns = (u32) CLAMP(floorf((width + EVO_GOAL_GAP) / (EVO_GOAL_MIN_W + EVO_GOAL_GAP)),
                              1.0f, (f32) EVO_GOALS);
    columns = columns == 4u ? 3u : columns;
    u32 rows = (EVO_GOALS + columns - 1u) / columns;
    f32 w = (width - (f32) (columns - 1u) * EVO_GOAL_GAP) / (f32) columns;
    f32 height = (f32) rows * EVO_GOAL_H + (f32) (rows - 1u) * EVO_GOAL_GAP;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        for (u32 i = 0; i < EVO_GOALS; i++) {
            const Evo_Goal *g = &goals[i];
            bool hours = i == EVO_GOAL_HOURS;
            // As horas no formato do app, a meta exata (a mesma base da porcentagem).
            Str8 value = hours ? app_format_minutes(frame, (i64) g->value / 60)
                               : evo_thousands(frame, (i64) g->value);
            Str8 context = str8_cstr(contexts[i]);
            f64 fraction = g->goal > 0 ? (f64) g->value / (f64) g->goal : 0.0;
            if (g->goal > 0) {
                Str8 goal = hours ? app_format_minutes(frame, (i64) g->goal / 60)
                                  : evo_thousands(frame, (i64) g->goal);
                context =
                    str8_fmt(frame, "de %.*s %s · %u%%", (int) goal.len, (const char *) goal.data,
                             contexts[i], (u32) floor(fraction * 100.0 + 0.5));
            }
            u32 row = i / columns;
            u32 column = i % columns;
            evo_goal_card(app, ui_id_index(app->ui, S8("evo-meta"), i), icons[i],
                          str8_cstr(labels[i]), value, context, fraction, g->goal > 0,
                          (f32) column * (w + EVO_GOAL_GAP),
                          (f32) row * (EVO_GOAL_H + EVO_GOAL_GAP), w);
        }
    }
}

// ---- As partes da página -----------------------------------------------------------------------

// As partes abaixo das metas, na ordem do programa: o nome na personalização
// (organizacao.evolucao.secoes, que escolhe quais aparecem e em que ordem; db_esquema_49.sql), o
// título que o aviso das ocultas diz ao dono, o desenho e a parada do tutorial.
typedef struct Evo_Part {
    const char *name;
    const char *title;
    void (*draw)(App *, f32);
    App_Anchor anchor;
} Evo_Part;

static const Evo_Part EVO_PARTS[] = {
    {"etapas", "Etapas da preparação", evolucao_stages, APP_ANCHOR_EVO_STAGES},
    {"radares", "Estudo teórico e último simulado", evolucao_radars, APP_ANCHOR_EVO_RADARS},
    {"consistencia", "Consistência", evolucao_consistency, APP_ANCHOR_EVO_CONSISTENCY},
    {"acerto", "Evolução da taxa de acerto", evolucao_accuracy, APP_ANCHOR_EVO_ACCURACY},
    {"atividade", "Atividade de estudo", evolucao_activity, APP_ANCHOR_EVO_ACTIVITY},
    {"notas", "Evolução da nota nos simulados", evolucao_scores, APP_ANCHOR_EVO_SCORES},
    {"progresso", "Progresso por disciplina", evolucao_progress, APP_ANCHOR_EVO_PROGRESS},
    {"observacoes", "Observações do agente", evolucao_observations, APP_ANCHOR_EVO_OBSERVATIONS},
};

#define EVO_PART_COUNT ((u32) ARRAY_COUNT(EVO_PARTS))
static_assert(EVO_PART_COUNT <= 32, "as partes vistas são bits de um u32");

// A ordem das partes que a página mostra, em `order` (devolve quantas): a da personalização, uma
// lista separada por vírgula; sem ela (o cenário de exemplo), todas na ordem do programa. Um nome
// desconhecido ou repetido fica de fora (a importação já os recusa).
static u32 evo_parts_order(Str8 sections, u32 order[EVO_PART_COUNT])
{
    u32 count = 0;
    u32 seen = 0;
    for (u64 at = 0; at < sections.len;) {
        u64 comma = str8_find(sections, S8(","), at);
        Str8 name = str8_substr(sections, at, comma);
        at = comma + 1;
        for (u32 p = 0; p < EVO_PART_COUNT; p++) {
            if ((seen & (1u << p)) == 0 && str8_equal(name, str8_cstr(EVO_PARTS[p].name))) {
                order[count++] = p;
                seen |= 1u << p;
            }
        }
    }
    if (count == 0) {
        for (u32 p = 0; p < EVO_PART_COUNT; p++) {
            order[p] = p;
        }
        count = EVO_PART_COUNT;
    }
    return count;
}

// O aviso, no fim da página, das partes que o agente ocultou (`hidden`, na ordem do programa):
// quantas e quais, e o Mostrar, que as traz até o app fechar sem gravar nada (um clique para ver
// não tira do agente a arrumação da página).
static void evo_hidden_notice(App *app, f32 width, const u32 *hidden, u32 hidden_count)
{
    App_Evolucao *e = &app->evolucao;
    Arena *frame = app->frame_arena;
    Str8 names = {0};
    for (u32 i = 0; i < hidden_count; i++) {
        const char *sep = i == 0 ? "" : i + 1 == hidden_count ? " e " : ", ";
        names = str8_fmt(frame, "%.*s%s%s", (int) names.len, (const char *) names.data, sep,
                         EVO_PARTS[hidden[i]].title);
    }
    Str8 text = e->show_hidden ? str8_fmt(frame, "Mostrando %s que o seu agente ocultou: %.*s.",
                                          hidden_count == 1 ? "a seção" : "as seções",
                                          (int) names.len, (const char *) names.data)
                : hidden_count == 1
                    ? str8_fmt(frame, "1 seção oculta pelo seu agente: %.*s.", (int) names.len,
                               (const char *) names.data)
                    : str8_fmt(frame, "%u seções ocultas pelo seu agente: %.*s.", hidden_count,
                               (int) names.len, (const char *) names.data);
    Str8 label = e->show_hidden ? S8("Ocultar") : S8("Mostrar");
    constexpr f32 H = 36.0f;
    f32 button_w =
        12.0f + 13.0f + APP_BUTTON_ICON_GAP + app_measure(&app->text.button, label) + 16.0f;
    UI_TextStyle note = app_text_style(app->fonts.regular, APP_TYPE_META, app->theme->text_muted);
    f32 room = width - button_w - APP_SPACE_2;
    // A lista inteira: o que não cabe ao lado do botão quebra na largura toda, e o botão desce (os
    // nomes eram cortados).
    bool beside = app_measure(&note, text) <= room;
    if (!beside) {
        UI_TextStyle wrapped = note;
        wrapped.wrap = UI_WRAP_WORDS;
        wrapped.ellipsis = false;
        UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)})
        {
            ui_text(app->ui, text, &wrapped);
        }
        app_space_y(app, 8.0f);
    }
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(H)})
    {
        // O botão logo depois do texto, não na borda direita: rolada até o fim, a página deixa o
        // canto de baixo para a estrela do assistente (24 dp das bordas, 56 de lado).
        f32 text_w = app_measure(&note, text);
        if (beside) {
            app_text_box(app, text, &note, 0.0f, app_baseline_center(app, 0.0f, H, &note), room,
                         UI_ALIGN_START);
        }
        App_Button button = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[e->show_hidden ? APP_ICON_EYE_SLASH : APP_ICON_EYE],
            .icon_size = 13.0f,
            .label = label,
            .text = &app->text.button,
            .box = {.width = ui_fixed(button_w),
                    .height = ui_fixed(H),
                    .float_offset = {beside ? text_w + APP_SPACE_2 : 0.0f, 0.0f}},
            .flags = UI_NODE_ABSOLUTE,
        };
        button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(app->ui, S8("evo-ocultas")), &button).clicked) {
            e->show_hidden = !e->show_hidden;
            app_request_frame(app);
        }
    }
}

static void screen_evolucao(App *app)
{
    App_Evolucao *e = &app->evolucao;
    bool entering = app->view_built != app_view_code(&app->state);
    if (entering) { // as linhas se desenham de novo quando aparecem
        for (u32 i = 0; i < APP_EVO_CHARTS; i++) {
            e->charts[i].seen = false;
        }
    }
    f32 width = app->layout.column;
    app_page_tile_header(app, app->icons[APP_ICON_CHART_LINE],
                         APP_SCREENS[APP_SCREEN_EVOLUCAO].title,
                         S8("Acompanhe seu desempenho e progresso na preparação."));
    app_space_y(app, app->layout.compact ? 18.0f : 24.0f);
    if (!e->example &&
        app_state_no_cargo(app, S8("A Evolução acompanha a preparação para o edital em estudo."))) {
        return;
    }
    if (!e->example && !app->local_valid) {
        // Sem a data de hoje a carga não roda: o vazio inaugural mentiria.
        (void) app_empty_block(app, S8("Data do sistema inválida"),
                               S8("A Evolução precisa da data de hoje para calcular o seu "
                                  "andamento."),
                               (App_Icon) {0}, (Str8) {0});
        return;
    }
    if (app_state_load_error(app, S8("a evolução"), e->error)) {
        return;
    }
    // O vazio só sem nenhum número: a nota revisada, o tópico marcado, a questão ou o simulado
    // também contam (só revisar notas ainda dava o vazio).
    const Db_Evolution *src = &e->source;
    bool nothing = src->preparation_first.len == 0 && src->observation_count == 0 &&
                   src->totals.notes_reviewed == 0 && src->totals.simulados == 0 &&
                   src->coverage.done == 0 && src->bank_done == 0 && src->time.seconds == 0;
    if (!e->example && nothing) {
        if (app_empty_module(app, S8("Sua evolução começa aqui"),
                             S8("O estudo dos materiais, as revisões das notas e as questões "
                                "respondidas aparecem nesta página."),
                             &(App_EmptyOffer) {.action = S8("Abrir o Cronograma")})) {
            app_request_screen(app, APP_SCREEN_CRONOGRAMA);
        }
        return;
    }
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        app_anchor_fill(app, APP_ANCHOR_EVOLUCAO, 0.0f); // o tutorial destaca as metas
        evolucao_goals(app, width);
    }
    app_space_y(app, EVO_GAP);
    // As partes que a personalização escolheu, na ordem dela; as ocultas, no fim, se o dono pediu.
    u32 order[EVO_PART_COUNT];
    u32 count = evo_parts_order(e->source.sections, order);
    u32 hidden[EVO_PART_COUNT];
    u32 hidden_count = 0;
    for (u32 p = 0; p < EVO_PART_COUNT; p++) {
        bool shown = false;
        for (u32 i = 0; i < count; i++) {
            shown = shown || order[i] == p;
        }
        if (!shown) {
            hidden[hidden_count++] = p;
        }
    }
    u32 total = count;
    for (u32 i = 0; e->show_hidden && i < hidden_count; i++) {
        order[total++] = hidden[i];
    }
    for (u32 i = 0; i < total; i++) {
        if (i > 0) {
            app_space_y(app, EVO_GAP);
        }
        UI_NODE(app->ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
        {
            app_anchor_fill(app, EVO_PARTS[order[i]].anchor, 0.0f);
            EVO_PARTS[order[i]].draw(app, width);
        }
    }
    if (hidden_count > 0) {
        app_space_y(app, APP_SPACE_5);
        evo_hidden_notice(app, width, hidden, hidden_count);
    }
    app_space_y(app, APP_SPACE_7);
}

static void evolucao_destroy(App *app)
{
    evolucao_close_docs(app); // as observações do agente: cada uma é um documento com arenas
    arena_destroy(app->evolucao.arena);
}
