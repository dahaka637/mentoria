// simulados_pecas.c — Simulados: as peças de desenho que as páginas dividem (o formato dos textos e
// o id guardado de um controle). Os cartões, os selos e as barras
// são os do app (app_cartao.c, app_pecas.c); docs/design-visual.md, "Simulados".

#define SIM_S(text) (int) (text).len, (const char *) (text).data

// Um parágrafo: quebra nas palavras, sem reticências.
static UI_TextStyle sim_paragraph(const App *app, f32 size, Color color)
{
    UI_TextStyle style = app_text_style(app->fonts.regular, size, color);
    style.wrap = UI_WRAP_WORDS;
    style.ellipsis = false;
    style.line_height = 1.5f;
    return style;
}

// O id de um controle com nome fixo, guardado em App.sim.ids[slot] (ver APP_SIM_ID_*).
static UI_Id sim_id(App *app, u32 slot, Str8 key)
{
    UI_Id id = ui_id(app->ui, key);
    app->sim.ids[slot] = id;
    return id;
}

// ---- O cabeçalho de página ----------------------------------------------------------------------
// (a prova e o resultado: o ícone, o título inteiro em até três linhas e o subtítulo, que desce com
// ele; a mesma geometria da página da discursiva)

// A entrelinha do título de página.
static f32 sim_page_line(const App *app) { return app->layout.compact ? 30.0f : 36.0f; }

// As linhas do título com o texto de `tx` até `limit`.
static u32 sim_page_title_lines(const App *app, Str8 title, f32 tx, f32 limit)
{
    return quest_wrap_count(&app->text.page_title, title, limit - tx, 3u);
}

// A altura do cabeçalho com o título em `lines` linhas.
static f32 sim_page_head_height(const App *app, u32 lines)
{
    return (app->layout.compact ? 52.0f : 64.0f) + sim_page_line(app) * (f32) (lines - 1u);
}

// O título em `lines` linhas e o subtítulo embaixo, de `tx` até `limit`, num cabeçalho que começa
// em 0.
static void sim_page_title(App *app, Str8 title, u32 lines, Str8 subtitle, f32 tx, f32 limit)
{
    bool compact = app->layout.compact;
    f32 extra = sim_page_line(app) * (f32) (lines - 1u);
    quest_title_block(app, &app->text.page_title, sim_page_line(app), title, lines, tx,
                      compact ? 23.0f : 28.0f, limit - tx);
    app_text_box(app, subtitle, &app->text.page_subtitle, tx, (compact ? 43.0f : 52.0f) + extra,
                 limit - tx, UI_ALIGN_START);
}

// ---- Ligação discreta ---------------------------------------------------------------------------
// ("Gabarito final" nos separadores da revisão, "Texto-base da questão 2", "Voltar à questão 4"):
// o fantasma de 28 dp com o ícone de 12 e o rótulo em 13, `text_muted` e `text` no hover.

static constexpr f32 SIM_LINK_H = 28.0f;

static f32 sim_link_width(const App *app, Str8 label)
{
    return 10.0f + 12.0f + APP_BUTTON_ICON_GAP + app_measure(&app->text.row_meta, label) + 10.0f;
}

// A ligação em (x, y) do nó atual; devolve o clique.
static bool sim_link(App *app, UI_Id id, App_IconId icon, Str8 label, f32 x, f32 y)
{
    App_Button link = {
        .kind = APP_BUTTON_GHOST,
        .icon = app->icons[icon],
        .icon_size = 12.0f,
        .label = label,
        .text = &app->text.row_meta,
        .box = app_place(x, y, sim_link_width(app, label), SIM_LINK_H),
        .flags = UI_NODE_ABSOLUTE,
    };
    link.box.radius = ui_corners_all(6.0f);
    return app_button(app, id, &link).clicked;
}
