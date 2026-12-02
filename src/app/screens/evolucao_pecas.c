// evolucao_pecas.c — Evolução: as peças que os cartões dividem (docs/design-visual.md,
// "Evolução"), além do painel e do cabeçalho dele (app_panel_*, app_cartao.c): o cartão de número
// (ícone, rótulo e valor) e o item de legenda que liga e desliga a série. Medidas em dp.

static constexpr f32 EVO_GAP = 20.0f;    // entre os cartões
static constexpr f32 EVO_KPI_W = 252.0f; // um cartão de número
static constexpr f32 EVO_KPI_H = 58.0f;
static constexpr f32 EVO_KPI_GAP = 10.0f;
// Uma linha da legenda de um gráfico: o alvo do item inteiro, sem cobrir o da linha de baixo (36 dp
// de alvo em linhas de 24 se sobrepunham).
static constexpr f32 EVO_LEGEND_ROW = 32.0f;
// A entrada, ao abrir a aba: as linhas se desenham da esquerda para a direita e as barras do
// cabeçalho enchem, curto (700 ms atrasavam a leitura a cada visita).
static constexpr u32 EVO_ENTER_MS = 180;

// Um cartão de número, neutro: a borda fina, o ícone, o rótulo e o valor (e um complemento menor).
// Rodada 18 de layout: as cores (o troféu âmbar, a variação violeta) eram enfeite.
typedef struct Evo_Kpi {
    App_IconId icon;
    Str8 label;
    Str8 value;
    Str8 tail; // depois do valor, menor ("pontos"); vazio = nada
} Evo_Kpi;

static void evo_kpi(App *app, const Evo_Kpi *k, f32 x, f32 y, f32 w)
{
    const App_Theme *theme = app->theme;
    constexpr f32 H = EVO_KPI_H;
    app_outline_rect(app, x, y, w, H, 0, theme->border, 12.0f);
    app_icon(app, app->icons[k->icon], 15.0f, theme->text_muted, x + 26.0f, y + H * 0.5f);
    f32 tx = x + 48.0f;
    f32 right = x + w - 12.0f;
    UI_TextStyle label = app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_muted);
    app_text_box(app, k->label, &label, tx, y + 23.0f, right - tx, UI_ALIGN_START);
    UI_TextStyle value = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
    app_text_box(app, k->value, &value, tx, y + 46.0f, right - tx, UI_ALIGN_START);
    if (k->tail.len > 0) {
        UI_TextStyle tail = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
        app_text_fit(app, k->tail, &tail, tx + app_measure(&value, k->value) + 5.0f, y + 46.0f);
    }
}

// O cabeçalho com `count` cartões de número: ao lado do título quando cabem, embaixo quando não
// (cada um com a largura que sobra, até EVO_KPI_W). Devolve a altura usada.
static f32 evo_head_kpis(App *app, App_IconId icon, Str8 title, Str8 subtitle, const Evo_Kpi *kpis,
                         u32 count, f32 width)
{
    if (count == 0) { // sem número (sem nota definitiva), só o cabeçalho
        UI_NODE(app->ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_PANEL_HEAD)})
        {
            app_panel_head(app, icon, app->theme->text_muted, title, (Str8) {0}, subtitle, width);
        }
        return APP_PANEL_HEAD;
    }
    f32 needed = (f32) count * EVO_KPI_W + (f32) (count - 1u) * EVO_KPI_GAP;
    bool beside = width - app_panel_head_width(app, title, (Str8) {0}, subtitle) - 32.0f >= needed;
    f32 height = beside ? MAX(APP_PANEL_HEAD, EVO_KPI_H) : APP_PANEL_HEAD + 14.0f + EVO_KPI_H;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        f32 head_y = beside ? (height - APP_PANEL_HEAD) * 0.5f : 0.0f;
        UI_Style head = app_place(0.0f, head_y, width, APP_PANEL_HEAD);
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &head)
        {
            app_panel_head(app, icon, app->theme->text_muted, title, (Str8) {0}, subtitle,
                           beside ? width - needed - 24.0f : width);
        }
        f32 w = beside ? EVO_KPI_W
                       : MIN(EVO_KPI_W, (width - (f32) (count - 1u) * EVO_KPI_GAP) / (f32) count);
        f32 x = beside ? width - needed : 0.0f;
        f32 y = beside ? (height - EVO_KPI_H) * 0.5f : APP_PANEL_HEAD + 14.0f;
        for (u32 i = 0; i < count; i++) {
            evo_kpi(app, &kpis[i], x, y, w);
            x += w + EVO_KPI_GAP;
        }
    }
    return height;
}

// Um item de legenda em (x, cy) que liga e desliga a série (o clique, ou Enter e Espaço com o
// foco): o traço com o ponto no meio, na cor dela, e o nome; desligada (`shown` 0, animado), o
// traço apagado e o nome riscado em secundário. O véu do hover cobre o item com 7 dp de folga.
// Devolve true no clique.
static bool evo_legend_item(App *app, UI_Id id, Color color, Str8 label, f32 shown, f32 x, f32 cy)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_TextStyle style = app_text_style(app->fonts.regular, APP_TYPE_META,
                                        color_mix(theme->text_muted, theme->text, shown));
    f32 tw = app_measure(&style, label);
    constexpr f32 PAD = 7.0f;
    constexpr f32 H = 24.0f;
    constexpr f32 HIT = EVO_LEGEND_ROW; // o alvo do clique; o véu, nos 24
    UI_Signal signal = ui_signal(ui, id);
    f32 veil = signal.pressed && signal.hovered ? APP_ALPHA_PRESSED
               : signal.hovered                 ? APP_ALPHA_HOVER
                                                : 0.0f;
    f32 item_w = 26.0f + tw + 2.0f * PAD;
    UI_Style item = app_place(x - PAD, cy - HIT * 0.5f, item_w, HIT);
    item.focus_ring.radius = APP_ROW_RADIUS;
    item.focus_ring.inside = true;
    item.focus_ring.inset = (UI_Edges) {.top = (HIT - H) * 0.5f, .bottom = (HIT - H) * 0.5f};
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &item)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_SWITCH,
                                        .name = label,
                                        .states = shown > 0.5f ? (u16) UI_SEM_CHECKED : 0});
        app_rect(app, 0.0f, (HIT - H) * 0.5f, item_w, H,
                 ui_anim_color(ui, id, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil),
                               app_press_motion(signal)),
                 APP_ROW_RADIUS);
        UI_Style inner = app_place(0.0f, (HIT - H) * 0.5f, item_w, H);
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &inner)
        {
            Color swatch = app_alpha(color, 0.3f + 0.7f * shown);
            app_rect(app, PAD, H * 0.5f - 1.25f, 18.0f, 2.5f, swatch, 1.25f);
            app_rect(app, PAD + 5.0f, H * 0.5f - 4.0f, 8.0f, 8.0f, swatch, 4.0f);
            f32 base = app_baseline_center(app, 2.0f, 20.0f, &style);
            app_text_fit(app, label, &style, PAD + 26.0f, base);
            if (shown < 1.0f) {
                app_rect(app, PAD + 26.0f, base - app_cap(app, &style) * 0.42f, tw, 1.0f,
                         app_alpha(theme->text_muted, 1.0f - shown), 0.0f);
            }
        }
    }
    return signal.clicked;
}

// Uma frase de vazio dentro de um cartão (o que falta para o desenho aparecer), em `height` dp ou
// mais: ela quebra em linhas de 22 até 560 dp, centradas, e o espaço cresce com elas (numa linha
// só, a frase longa se cortava nos radares lado a lado).
static void evo_empty(App *app, Str8 text, f32 width, f32 height)
{
    UI_TextStyle style = app_text_style(app->fonts.regular, APP_TYPE_BODY, app->theme->text_muted);
    f32 text_w = MIN(width, 560.0f);
    App_Lines lines = app_wrap(&style, text, text_w);
    u32 count = MAX(lines.count, 1u);
    f32 h = MAX(height, 22.0f * (f32) count + 24.0f);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(h)})
    {
        f32 top = (h - 22.0f * (f32) count) * 0.5f;
        for (u32 i = 0; i < lines.count; i++) {
            app_text_box(app, str8_trim(lines.line[i]), &style, (width - text_w) * 0.5f,
                         top + 22.0f * (f32) i + app_baseline_center(app, 0.0f, 22.0f, &style),
                         text_w, UI_ALIGN_CENTER);
        }
    }
}

// A divisória horizontal de um cartão, com `before` e `after` dp em volta.
static void evo_rule(App *app, f32 before, f32 after)
{
    app_space_y(app, before);
    app_divider(app);
    app_space_y(app, after);
}
