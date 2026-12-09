// app_shell.c — a casca da janela: geometria do quadro (menu largo ou trilho, coluna, modo
// compacto), o menu lateral (marca, edital ativo, navegação com o indicador que desliza, o botão de
// recolher), o trilho, a coluna rolável que recebe a tela atual com a entrada animada, o aviso
// discreto e o painel de desempenho (F12). Medidas em app_theme.c; referência em
// docs/design-visual.md.

// ---- Geometria --------------------------------------------------------------------------------

// Pontos de quebra (docs/design-visual.md, "Janela, coluna e pontos de quebra"). `collapsed`: o
// dono recolheu o menu (App_State.menu_collapsed).
static App_Layout app_layout_compute(f32 width, f32 height, bool collapsed)
{
    App_Layout layout = {.width = width, .height = height};
    layout.narrow = width < APP_WIDE_MIN_WIDTH || height < APP_WIDE_MIN_HEIGHT;
    layout.rail = layout.narrow || collapsed;
    layout.fold = layout.rail ? 1.0f : 0.0f;
    layout.menu = layout.rail ? APP_RAIL_WIDTH : APP_MENU_WIDTH;
    f32 area = width - layout.menu;
    // Compacto pela janela, não pelo menu: recolhido numa janela larga, a coluna ganha o espaço
    // inteiro com as margens de sempre.
    layout.compact = layout.narrow || area - 2.0f * APP_MARGIN < APP_COMPACT_BELOW;
    layout.margin = layout.compact ? APP_MARGIN_RAIL : APP_MARGIN;
    // A coluna ocupa a área inteira menos as margens. Uma coluna mínima só para zoom absurdo em
    // janela mínima: nada quebra, a tela rola e corta.
    layout.column = MAX(160.0f, area - 2.0f * layout.margin);
    layout.top = layout.compact ? APP_PAGE_TOP_COMPACT : APP_PAGE_TOP;
    return layout;
}

// A troca entre o menu largo e o trilho, animada no começo do quadro da interface: a largura do
// menu desliza até a do destino e a coluna acompanha (as telas se refazem na largura de cada
// quadro, como ao arrastar a borda da janela). A primeira consulta nasce no destino, sem animar.
static void app_layout_fold(App *app)
{
    App_Layout *layout = &app->layout;
    f32 k = ui_anim_f32(app->ui, ui_id(app->ui, S8("menu-dobra")), APP_PROP_WIDTH,
                        layout->rail ? 1.0f : 0.0f, ui_motion(UI_DURATION_LONG + 40));
    layout->fold = k;
    layout->menu = APP_MENU_WIDTH + (APP_RAIL_WIDTH - APP_MENU_WIDTH) * k;
    layout->column = MAX(160.0f, layout->width - layout->menu - 2.0f * layout->margin);
}

// x do texto da marca e da sessão no menu largo, alinhado à borda esquerda dos itens.
static constexpr f32 APP_BRAND_X = 24.0f;

// ---- Cronômetro ---------------------------------------------------------------------------------

// O motor não tem algarismos tabulares: cada dígito fica centrado numa célula da largura do
// dígito mais largo, e os dois-pontos com a própria largura.
static f32 app_timer_cell(const UI_TextStyle *style)
{
    static const u8 digits[] = "0123456789";
    f32 cell = 0.0f;
    for (u32 i = 0; i < 10; i++) {
        cell = MAX(cell, app_measure(style, str8(&digits[i], 1)));
    }
    return cell;
}

static f32 app_timer_width(const UI_TextStyle *style, Str8 text)
{
    f32 cell = app_timer_cell(style);
    f32 colon = app_measure(style, S8(":"));
    f32 width = 0.0f;
    for (u64 i = 0; i < text.len; i++) {
        width += text.data[i] == ':' ? colon : cell;
    }
    return width;
}

// O cronômetro com a linha de base em `baseline`, começando em x.
static void app_timer_text(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 baseline)
{
    f32 cell = app_timer_cell(style);
    f32 colon = app_measure(style, S8(":"));
    for (u64 i = 0; i < text.len; i++) {
        f32 width = text.data[i] == ':' ? colon : cell;
        app_text_box(app, str8_substr(text, i, i + 1), style, x, baseline, width, UI_ALIGN_CENTER);
        x += width;
    }
}

// Opacidades do que sai e do que entra numa troca (o menu largo e o trilho): o antigo some até
// 45% da transição e o novo entra depois, nunca sobrepostos.
static f32 app_transition_out(f32 k) { return f32_clamp(1.0f - k / 0.45f, 0.0f, 1.0f); }
static f32 app_transition_in(f32 k) { return f32_clamp((k - 0.45f) / 0.55f, 0.0f, 1.0f); }

// ---- Menu largo --------------------------------------------------------------------------------

// y do item `screen` (os da navegação e, depois do separador, Configurações).
static f32 app_nav_item_y(App_Screen screen)
{
    f32 step = APP_NAV_ITEM_HEIGHT + APP_NAV_ITEM_GAP;
    if (screen < APP_SCREEN_CONFIGURACOES) {
        return APP_NAV_Y + (f32) screen * step;
    }
    f32 items = (f32) APP_SCREEN_CONFIGURACOES;
    return APP_NAV_Y + items * APP_NAV_ITEM_HEIGHT + (items - 1.0f) * APP_NAV_ITEM_GAP +
           2.0f * APP_NAV_SEPARATOR_GAP + 1.0f;
}

// Item do menu: ícone, rótulo e, no hover, no foco ou com Ctrl segurado, o atalho.
static void app_nav_item(App *app, App_Screen screen, f32 shortcut_hold)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_ScreenInfo *info = &APP_SCREENS[screen];
    UI_Id id = ui_id_index(ui, S8("tela"), screen);
    if (app->tour.active && screen == app->tour.menu_screen) {
        app_anchor_node(app, APP_ANCHOR_MENU_ITEM, id);
    }
    UI_Signal signal = ui_signal(ui, id);
    bool selected = app_menu_screen(app) == screen;
    bool lit = signal.hovered || signal.focus_visible;
    f32 veil = 0.0f;
    if (signal.pressed && signal.hovered) {
        veil = APP_ALPHA_PRESSED;
    } else if (lit && !selected) {
        veil = APP_ALPHA_HOVER;
    }
    UI_Motion motion = app_press_motion(signal);
    UI_Motion short_motion = ui_motion(UI_DURATION_SHORT);
    UI_Style box =
        app_place(APP_NAV_X, app_nav_item_y(screen), APP_NAV_ITEM_WIDTH, APP_NAV_ITEM_HEIGHT);
    box.radius = ui_corners_all(APP_NAV_RADIUS);
    box.background =
        ui_anim_color(ui, id, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil), motion);
    Color icon_color = selected || lit ? theme->text : theme->text_muted;
    Color label_color = selected || lit ? theme->text : theme->text_muted;
    f32 shortcut =
        ui_anim_f32(ui, id, APP_PROP_SHORTCUT, lit ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    shortcut = MAX(shortcut, shortcut_hold);
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_TAB,
                                        .name = info->title,
                                        .states = selected ? (u16) UI_SEM_SELECTED : 0});
        app_icon(app, app->icons[info->icon], info->icon_size,
                 ui_anim_color(ui, id, APP_PROP_ICON, icon_color, short_motion),
                 APP_NAV_ICON_X - APP_NAV_X, APP_NAV_ITEM_HEIGHT * 0.5f);
        UI_TextStyle label = app->text.nav;
        label.color = ui_anim_color(ui, id, APP_PROP_TEXT, label_color, short_motion);
        f32 baseline = app_baseline_center(app, 0.0f, APP_NAV_ITEM_HEIGHT, &label);
        app_text_box(app, info->title, &label, APP_LABEL_X - APP_NAV_X, baseline, 128.0f,
                     UI_ALIGN_START);
        if (shortcut > 0.0f) {
            UI_TextStyle hint = app->text.shortcut;
            hint.color = app_alpha(hint.color, shortcut);
            Str8 text = str8_fmt(app->frame_arena, "Ctrl %d", (int) screen + 1);
            app_text_box(app, text, &hint, 0.0f, baseline, APP_NAV_ITEM_WIDTH - 12.0f,
                         UI_ALIGN_END);
        }
    }
    if (signal.clicked) {
        app_request_screen(app, screen);
    }
}

// Indicador do item selecionado (o véu neutro e a barra de 3 dp à esquerda, em `text`: navegar não
// é verde) que desliza entre os itens.
static void app_nav_indicator(App *app, f32 x, f32 target_y, f32 width, f32 height)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Id id = ui_id(ui, S8("indicador"));
    f32 y = ui_anim_f32(ui, id, APP_PROP_Y, target_y, ui_motion(UI_DURATION_MEDIUM));
    UI_Style box = app_place(x, y, width, height);
    box.background = app_alpha(theme->overlay, 0.07f);
    box.radius = ui_corners_all(APP_NAV_RADIUS);
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &box)
    {
        app_rect(app, 0.0f, (height - APP_NAV_BAR_HEIGHT) * 0.5f, APP_NAV_BAR_WIDTH,
                 APP_NAV_BAR_HEIGHT, theme->text, APP_NAV_BAR_WIDTH * 0.5f);
    }
}

// A marca do MentorIA (app_logo.c) no quadrado de APP_BRAND_TILE dp em (x, y), um pouco maior que
// o quadrado (a arte tem margem própria).
static void app_brand_tile(App *app, f32 x, f32 y)
{
    constexpr f32 GROW = 6.0f;
    app_logo_view(app, ui_id(app->ui, S8("marca")), x - GROW * 0.5f, y - GROW * 0.5f,
                  APP_BRAND_TILE + GROW, false, 1.0f);
}

// O nome: "Mentor" na cor do texto e "IA" no verde, a partir de `x`, na linha de base `baseline`,
// cortado em `width`.
static void app_brand_name(App *app, f32 x, f32 baseline, f32 width)
{
    UI_TextStyle ia = app->text.brand;
    ia.color = app->theme->accent;
    f32 mentor = app_measure(&app->text.brand, S8("Mentor"));
    app_text_box(app, S8("Mentor"), &app->text.brand, x, baseline, width, UI_ALIGN_START);
    if (mentor < width) {
        app_text_box(app, S8("IA"), &ia, x + mentor, baseline, width - mentor, UI_ALIGN_START);
    }
}

// O órgão curto, para o menu e os cartões: sem o prefixo genérico ("Município de Concórdia (SC)"
// vira "Concórdia (SC)") e sem a unidade depois do travessão ("Abelardo Luz (SC) — Secretaria
// Municipal de Educação" vira "Abelardo Luz (SC)"). O nome completo continua no banco.
static Str8 app_orgao_short(Str8 orgao)
{
    static const char *const prefixes[] = {"Município de ", "Prefeitura Municipal de ",
                                           "Prefeitura de ", "Câmara Municipal de "};
    for (u32 i = 0; i < ARRAY_COUNT(prefixes); i++) {
        Str8 prefix = str8_cstr(prefixes[i]);
        if (str8_starts_with(orgao, prefix) && orgao.len > prefix.len) {
            orgao = str8_skip(orgao, prefix.len);
            break;
        }
    }
    static const char *const cuts[] = {" — ", " – ", " - "};
    for (u32 i = 0; i < ARRAY_COUNT(cuts); i++) {
        for (u64 at = 1; at + 1 < orgao.len; at++) {
            if (str8_starts_with(str8_skip(orgao, at), str8_cstr(cuts[i]))) {
                orgao.len = at;
                break;
            }
        }
    }
    return orgao;
}

// Contexto do edital ativo sob a marca: "Concórdia (SC) · 001/2026"; sem o número quando os dois
// não cabem em `width`.
static Str8 app_edital_context(App *app, f32 width)
{
    if (!app->has_cargo) {
        return S8("Nenhum edital em estudo");
    }
    Str8 orgao = app_orgao_short(app->cargo.orgao);
    Str8 numero = app->cargo.edital_numero;
    if (numero.len == 0) {
        return orgao;
    }
    Str8 both = str8_fmt(app->frame_arena, "%.*s · %.*s", (int) orgao.len,
                         (const char *) orgao.data, (int) numero.len, (const char *) numero.data);
    return app_measure(&app->text.context, both) <= width ? both : orgao;
}

// A contagem até a prova sob o edital, sempre de hoje: "Prova em 73 dias", "Prova amanhã", "Prova
// hoje", "Prova realizada"; sem data, nada.
static Str8 app_exam_countdown(App *app)
{
    App_DateTime exam = {0};
    if (!app->has_cargo || !app->local_valid || !app_date_parse_iso(app->cargo.prova_em, &exam)) {
        return (Str8) {0};
    }
    i64 days = app_date_days(exam) - app->today;
    return days > 1    ? str8_fmt(app->frame_arena, "Prova em %lld dias", (long long) days)
           : days == 1 ? S8("Prova amanhã")
           : days == 0 ? S8("Prova hoje")
                       : S8("Prova realizada");
}

// Opacidade dos atalhos com Ctrl segurado sozinho (aparecem depois de 400 ms, rápido).
static f32 app_ctrl_hold(App *app)
{
    UI_Motion motion = ui_motion(UI_DURATION_FAST);
    bool held = app->ctrl_since_us != 0;
    if (held) {
        motion.delay_ms = (u32) APP_TIP_DELAY_MS;
    }
    return ui_anim_f32(app->ui, ui_id(app->ui, S8("ctrl")), APP_PROP_SHORTCUT, held ? 1.0f : 0.0f,
                       motion);
}

// O alvo do botão de recolher o menu (os 28 dp dos ícones de cabeçalho eram pequenos para o
// controle mais usado da moldura); o glifo continua discreto.
#define APP_MENU_FOLD_SIZE 36.0f

// O botão do canto que recolhe o menu (no largo) ou o expande (no trilho), com o canto em (x, y):
// o ícone discreto dos cabeçalhos (app_header_toggle), cinza em repouso e claro no hover, com a
// dica à direita a `gap` dp dele (6 dp depois do menu) e o atalho.
static void app_menu_fold_button(App *app, f32 x, f32 y, f32 gap)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool collapsed = app->state.menu_collapsed;
    UI_Id id = ui_id(ui, S8("menu-recolher"));
    UI_Signal signal = ui_signal(ui, id);
    bool lit = signal.hovered || signal.focus_visible;
    Color color = ui_anim_color(ui, id, APP_PROP_TEXT, lit ? theme->text : theme->text_faint,
                                app_hover_motion(lit));
    f32 veil = signal.pressed && signal.hovered ? APP_ALPHA_PRESSED : lit ? APP_ALPHA_HOVER : 0.0f;
    UI_Style box = app_place(x, y, APP_MENU_FOLD_SIZE, APP_MENU_FOLD_SIZE);
    box.radius = ui_corners_all(8.0f);
    box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil),
                                   app_press_motion(signal));
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui,
                    &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                    .name = collapsed ? S8("Expandir menu") : S8("Recolher menu")});
        app_icon(app, app->icons[collapsed ? APP_ICON_ANGLES_RIGHT : APP_ICON_ANGLES_LEFT], 13.0f,
                 color, APP_MENU_FOLD_SIZE * 0.5f, APP_MENU_FOLD_SIZE * 0.5f);
        app_tooltip(app, id, lit, APP_MENU_FOLD_SIZE, gap,
                    collapsed ? S8("Expandir menu") : S8("Recolher menu"), S8("Ctrl B"));
    }
    if (signal.clicked) {
        app->next.menu_collapsed = !collapsed;
    }
}

// O rodapé do menu largo, num menu de `height` dp: a versão, discreta; com uma mais nova publicada
// (a busca de atualizações, app_atualizacao.c), em cima dela o link para a página da nova.
static void app_sidebar_version(App *app, f32 height)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_TextStyle faint = app->text.context;
    faint.color = theme->text_faint;
    f32 baseline = height - 20.0f;
    app_text_box(app, S8("Versão " MENTORIA_VERSAO), &faint, APP_BRAND_X, baseline, 192.0f,
                 UI_ALIGN_START);
    const App_Update *u = &app->update;
    if (!u->available || app->state.skip_updates) {
        return;
    }
    UI_Id id = ui_id(ui, S8("versao-nova"));
    UI_Signal signal = ui_signal(ui, id);
    bool lit = signal.hovered || signal.focus_visible;
    f32 veil = signal.pressed && signal.hovered ? APP_ALPHA_PRESSED : lit ? APP_ALPHA_HOVER : 0.0f;
    Str8 label = str8_fmt(app->frame_arena, "Versão %u.%u.%u disponível", u->latest[0],
                          u->latest[1], u->latest[2]);
    UI_TextStyle link = app->text.context;
    link.color = ui_anim_color(ui, id, APP_PROP_TEXT, lit ? theme->text : theme->info,
                               app_hover_motion(lit));
    constexpr f32 ROW = 32.0f;
    UI_Style box = app_place(APP_NAV_X, baseline - 16.0f - ROW, APP_NAV_ITEM_WIDTH, ROW);
    box.radius = ui_corners_all(8.0f);
    box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil),
                                   app_press_motion(signal));
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LINK, .name = label});
        f32 x = APP_BRAND_X - APP_NAV_X;
        app_icon(app, app->icons[APP_ICON_EXTERNAL], 11.0f, link.color, x + 5.5f, ROW * 0.5f);
        app_text_box(app, label, &link, x + 18.0f, app_baseline_center(app, 0.0f, ROW, &link),
                     APP_NAV_ITEM_WIDTH - x - 18.0f, UI_ALIGN_START);
    }
    if (signal.clicked) {
        app_update_open(app);
    }
}

static void app_sidebar_wide(App *app, f32 height)
{
    const App_Theme *theme = app->theme;
    // A marca: o "M" do MentorIA e, ao lado, o nome e o edital ativo; no canto, o botão de
    // recolher, centrado na linha do nome (o edital, embaixo, fica com a largura inteira).
    app_brand_tile(app, APP_BRAND_X - 4.0f, 29.0f);
    f32 brand_x = APP_BRAND_X - 4.0f + APP_BRAND_TILE + 12.0f;
    f32 fold_x = APP_MENU_WIDTH - 1.0f - 8.0f - APP_MENU_FOLD_SIZE;
    f32 name_y = 40.0f - app_cap(app, &app->text.brand) * 0.5f;
    app_menu_fold_button(app, fold_x, name_y - APP_MENU_FOLD_SIZE * 0.5f,
                         APP_MENU_WIDTH - fold_x - APP_MENU_FOLD_SIZE + 6.0f);
    app_brand_name(app, brand_x, 40.0f, fold_x - 6.0f - brand_x);
    app_text_box(app, app_edital_context(app, 228.0f - brand_x), &app->text.context, brand_x, 58.0f,
                 228.0f - brand_x, UI_ALIGN_START);
    Str8 countdown = app_exam_countdown(app);
    if (countdown.len > 0) {
        UI_TextStyle faint = app->text.context;
        faint.color = theme->text_faint;
        app_text_box(app, countdown, &faint, brand_x, 74.0f, 228.0f - brand_x, UI_ALIGN_START);
    }
    app_nav_indicator(app, APP_NAV_X, app_nav_item_y(app_menu_screen(app)), APP_NAV_ITEM_WIDTH,
                      APP_NAV_ITEM_HEIGHT);
    f32 hold = app_ctrl_hold(app);
    for (u32 screen = 0; screen < APP_SCREEN_COUNT; screen++) {
        app_nav_item(app, (App_Screen) screen, hold);
    }
    f32 first = app_nav_item_y(APP_SCREEN_CRONOGRAMA);
    app_anchor_here(app, APP_ANCHOR_MENU, APP_NAV_X, first, APP_NAV_ITEM_WIDTH,
                    app_nav_item_y(APP_SCREEN_CONFIGURACOES) + APP_NAV_ITEM_HEIGHT - first);
    f32 separator = app_nav_item_y(APP_SCREEN_CONFIGURACOES) - APP_NAV_SEPARATOR_GAP - 1.0f;
    app_rect(app, 24.0f, separator, 192.0f, 1.0f, theme->hairline, 0.0f);
    app_sidebar_version(app, height);
}

// ---- Trilho -------------------------------------------------------------------------------------

static f32 app_rail_item_y(App_Screen screen)
{
    if (screen < APP_SCREEN_CONFIGURACOES) {
        return APP_RAIL_ITEM_Y + (f32) screen * APP_RAIL_ITEM_STEP;
    }
    return APP_RAIL_ITEM_Y + (f32) (APP_SCREEN_CONFIGURACOES - 1) * APP_RAIL_ITEM_STEP +
           APP_NAV_ITEM_HEIGHT + 13.0f;
}

static void app_rail_item(App *app, App_Screen screen)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_ScreenInfo *info = &APP_SCREENS[screen];
    UI_Id id = ui_id_index(ui, S8("tela"), screen);
    if (app->tour.active && screen == app->tour.menu_screen) {
        app_anchor_node(app, APP_ANCHOR_MENU_ITEM, id);
    }
    UI_Signal signal = ui_signal(ui, id);
    bool selected = app_menu_screen(app) == screen;
    bool lit = signal.hovered || signal.focus_visible;
    f32 veil = 0.0f;
    if (signal.pressed && signal.hovered) {
        veil = APP_ALPHA_PRESSED;
    } else if (lit && !selected) {
        veil = APP_ALPHA_HOVER;
    }
    UI_Style box = app_place(APP_NAV_X, app_rail_item_y(screen), 40.0f, 40.0f);
    box.radius = ui_corners_all(APP_NAV_RADIUS);
    box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil),
                                   app_press_motion(signal));
    Color color = selected || lit ? theme->text : theme->text_muted;
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_TAB,
                                        .name = info->title,
                                        .states = selected ? (u16) UI_SEM_SELECTED : 0});
        app_icon(app, app->icons[info->icon], info->icon_size,
                 ui_anim_color(ui, id, APP_PROP_ICON, color, ui_motion(UI_DURATION_SHORT)),
                 APP_RAIL_ICON_X - APP_NAV_X, 20.0f);
        Str8 hint = str8_fmt(app->frame_arena, "Ctrl %d", (int) screen + 1);
        // 6 dp à direita do trilho: o item termina em 52, o trilho em 64.
        app_tooltip(app, id, lit, 40.0f, 18.0f, info->title, hint);
    }
    if (signal.clicked) {
        app_request_screen(app, screen);
    }
}

// O link da versão nova no trilho, num menu de `height` dp: o ícone no pé, com o rótulo na dica (o
// rodapé do menu largo não cabe; a versão instalada fica só no largo).
static void app_rail_update(App *app, f32 height)
{
    const App_Update *u = &app->update;
    if (!u->available || app->state.skip_updates) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Id id = ui_id(ui, S8("versao-nova"));
    UI_Signal signal = ui_signal(ui, id);
    bool lit = signal.hovered || signal.focus_visible;
    f32 veil = signal.pressed && signal.hovered ? APP_ALPHA_PRESSED : lit ? APP_ALPHA_HOVER : 0.0f;
    Str8 label = str8_fmt(app->frame_arena, "Versão %u.%u.%u disponível", u->latest[0],
                          u->latest[1], u->latest[2]);
    UI_Style box = app_place(APP_NAV_X, height - 16.0f - 40.0f, 40.0f, 40.0f);
    box.radius = ui_corners_all(APP_NAV_RADIUS);
    box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil),
                                   app_press_motion(signal));
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LINK, .name = label});
        app_icon(app, app->icons[APP_ICON_EXTERNAL], 13.0f,
                 ui_anim_color(ui, id, APP_PROP_ICON, lit ? theme->text : theme->info,
                               app_hover_motion(lit)),
                 APP_RAIL_ICON_X - APP_NAV_X, 20.0f);
        app_tooltip(app, id, lit, 40.0f, 18.0f, label, S8("GitHub"));
    }
    if (signal.clicked) {
        app_update_open(app);
    }
}

static void app_sidebar_rail(App *app, f32 height)
{
    const App_Theme *theme = app->theme;
    // Em cima, a marca; recolhido pelo dono (a janela comporta o menu largo), o botão de expandir
    // no lugar dela, com o mesmo centro.
    if (app->layout.narrow) {
        app_brand_tile(app, 16.0f, 12.0f);
    } else {
        f32 x = 16.0f + (APP_BRAND_TILE - APP_MENU_FOLD_SIZE) * 0.5f;
        app_menu_fold_button(app, x, 12.0f + (APP_BRAND_TILE - APP_MENU_FOLD_SIZE) * 0.5f,
                             APP_RAIL_WIDTH - x - APP_MENU_FOLD_SIZE + 6.0f);
    }
    app_nav_indicator(app, APP_NAV_X, app_rail_item_y(app_menu_screen(app)), 40.0f, 40.0f);
    for (u32 screen = 0; screen < APP_SCREEN_COUNT; screen++) {
        app_rail_item(app, (App_Screen) screen);
    }
    f32 first = app_rail_item_y(APP_SCREEN_CRONOGRAMA);
    app_anchor_here(app, APP_ANCHOR_MENU, APP_NAV_X, first, 40.0f,
                    app_rail_item_y(APP_SCREEN_CONFIGURACOES) + 40.0f - first);
    app_rect(app, 16.0f, app_rail_item_y(APP_SCREEN_CONFIGURACOES) - 7.0f, 32.0f, 1.0f,
             theme->hairline, 0.0f);
    app_rail_update(app, height);
}

// Uma das duas faces do menu (`rail`: o trilho; senão, o largo) numa camada própria (os ids de
// dentro não se cruzam com os da outra face enquanto as duas aparecem), com a opacidade `alpha`.
static void app_sidebar_face(App *app, Str8 key, bool rail, f32 height, f32 alpha)
{
    if (alpha <= 0.0f) {
        return;
    }
    UI_Style face = app_place(0.0f, 0.0f, rail ? APP_RAIL_WIDTH : APP_MENU_WIDTH, height);
    face.fade = 1.0f - alpha;
    UI_NODE(app->ui, ui_id(app->ui, key), UI_NODE_ABSOLUTE, &face)
    {
        if (rail) {
            app_sidebar_rail(app, height);
        } else {
            app_sidebar_wide(app, height);
        }
    }
}

// Menu (largo ou trilho), com a linha de 1 dp na borda direita. Rola só quando a janela é mais
// baixa que o menu inteiro (zoom alto em janela pequena). Na troca (layout.fold), a largura
// desliza; o menu largo some na primeira parte e o trilho aparece na segunda, nunca sobrepostos.
static void app_sidebar(App *app)
{
    UI_State *ui = app->ui;
    const App_Layout *layout = &app->layout;
    f32 min_height = layout->rail ? APP_RAIL_MENU_HEIGHT : APP_WIDE_MENU_HEIGHT;
    f32 height = MAX(layout->height, min_height);
    UI_Style outer = {
        .width = ui_fixed(layout->menu),
        .height = ui_grow(1.0f),
        .background = app_alpha(app->theme->sidebar, APP_GLASS_SIDEBAR),
        .backdrop = true,
    };
    UI_Style scroll = {.width = ui_grow(1.0f), .height = ui_grow(1.0f)};
    UI_Style canvas = {.width = ui_grow(1.0f), .height = ui_fixed(height)};
    UI_NODE(ui, 0, 0, &outer)
    {
        UI_NODE(ui, ui_id(ui, S8("menu")), UI_NODE_SCROLL_Y, &scroll)
        {
            UI_NODE(ui, 0, 0, &canvas)
            {
                app_sidebar_face(app, S8("menu-largo"), false, height,
                                 app_transition_out(layout->fold));
                app_sidebar_face(app, S8("menu-trilho"), true, height,
                                 app_transition_in(layout->fold));
            }
        }
        UI_Style hairline = {
            .width = ui_fixed(1.0f),
            .height = ui_grow(1.0f),
            .background = app->theme->hairline,
            .float_offset = {layout->menu - 1.0f, 0.0f},
        };
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &hairline) {}
    }
}

// ---- Conteúdo -----------------------------------------------------------------------------------

// Id do contêiner rolável da tela atual: um por tela (e por matéria), para que a entrada animada
// e a rolagem de cada uma sejam próprias.
static UI_Id app_content_id(const App *app)
{
    return ui_id_index(app->ui, S8("conteudo"), app_view_code(&app->state));
}

static void app_content(App *app)
{
    UI_State *ui = app->ui;
    const App_Layout *layout = &app->layout;
    UI_Id id = app_content_id(app);
    bool entering = app->view_built != app_view_code(&app->state);
    // A entrada só onde ela diz para onde se foi: abrir desliza da direita, voltar da esquerda. A
    // troca pelo menu entra parada (o indicador do menu já mostra a troca; um esmaecimento de seção
    // seria só decoração).
    bool moves = app->enter == APP_ENTER_OPEN || app->enter == APP_ENTER_BACK;
    f32 v = ui_anim_f32_from(ui, id, APP_PROP_ENTER, moves ? 0.0f : 1.0f, 1.0f,
                             ui_motion(UI_DURATION_MEDIUM));
    V2 shift = {0};
    switch (app->enter) {
    case APP_ENTER_MENU:
        break;
    case APP_ENTER_OPEN:
        shift = v2(16.0f * (1.0f - v), 0.0f);
        break;
    case APP_ENTER_BACK:
        shift = v2(-16.0f * (1.0f - v), 0.0f);
        break;
    case APP_ENTER_NONE:
        break;
    }
    // O topo menor é o da página com o "voltar" (a nota lida); no Edital e em Materiais a matéria
    // abre dentro da lista.
    bool detail = app->state.screen == APP_SCREEN_NOTAS && app->state.note >= 0;
    f32 top = detail ? (layout->compact ? 12.0f : 24.0f) : layout->top;
    UI_Style content = {
        .width = ui_grow(1.0f),
        .height = ui_grow(1.0f),
        .direction = UI_DIRECTION_COLUMN,
        .align_x = UI_ALIGN_CENTER,
        .padding = {.left = layout->margin,
                    .top = top,
                    .right = layout->margin,
                    .bottom = APP_PAGE_END},
    };
    UI_Style column = {
        .width = ui_fixed(layout->column),
        .direction = UI_DIRECTION_COLUMN,
        .fade = 0.65f * (1.0f - v),
        .translate = shift,
    };
    app->content_id = id;
    UI_NODE(ui, id, UI_NODE_SCROLL_Y, &content)
    {
        f32 *slot = app_view_scroll_slot(app, &app->state);
        if (entering && slot != nullptr) {
            ui_scroll_to(ui, id, *slot * app->scale, ui_motion(0));
        }
        const App_ScreenInfo *screen = &APP_SCREENS[app->state.screen];
        UI_NODE(ui, 0, 0, &column)
        {
            if (app->showcase != nullptr) {
                app_showcase_build(app); // as capturas da vitrine (app_vitrine.c)
            } else {
                screen->build(app);
            }
        }
        app->footer_h = 0.0f;
        if (app->showcase == nullptr) {
            app_ink_layer(app); // as marcações, por cima da tela e por baixo do rodapé preso
        }
        if (screen->overlay != nullptr && app->showcase == nullptr) {
            screen->overlay(app); // o rodapé preso ao pé da tela (Edital, resolver, prova)
        }
        // A pilha de dentro, por cima da tela (16 dp na margem da página); com o tutorial na
        // frente, ela vai para a camada dele (app_tutorial_layer), por cima do véu.
        if (!app->tour.active) {
            app_notifs_inside_at(app, 16.0f);
        }
    }
}

// ---- Painel de desempenho ----------------------------------------------------------------------

static void app_perf_panel(App *app)
{
    UI_State *ui = app->ui;
    Arena *arena = app->frame_arena;
    Str8 frame_ms = app_format_decimal(arena, app->stats.frame_ms, 2, false);
    Str8 present_ms = app_format_decimal(arena, app->stats.present_ms, 2, false);
    // Os passos do ajuste são de 1/40: três casas mostram o valor exato.
    Str8 scale = app_format_decimal(arena, (f64) app->scale, 3, true);
    Str8 fit = app_format_decimal(arena, (f64) app->fit, 3, true);
    Str8 timing = str8_fmt(arena, "quadro %.*s ms · apresentação %.*s ms", (int) frame_ms.len,
                           (const char *) frame_ms.data, (int) present_ms.len,
                           (const char *) present_ms.data);
    Str8 target = str8_fmt(arena, "%d × %d px · escala %.*s (janela %.*s)", app->width, app->height,
                           (int) scale.len, (const char *) scale.data, (int) fit.len,
                           (const char *) fit.data);
    UI_Style panel = {
        .direction = UI_DIRECTION_COLUMN,
        .padding = APP_PERF_PADDING,
        .gap = APP_PERF_LINE_GAP,
        .background = app->theme->tip_bg,
        .radius = ui_corners_all(APP_PERF_RADIUS),
        .float_align_x = UI_ALIGN_END,
        .float_align_y = UI_ALIGN_START,
        .float_offset = {-APP_PERF_MARGIN, APP_PERF_MARGIN},
    };
    UI_NODE(ui, 0, UI_NODE_FLOATING | UI_NODE_PASSTHROUGH, &panel)
    {
        ui_text(ui, timing, &app->text.perf);
        ui_text(ui, target, &app->text.perf);
    }
}

// ---- Janela -------------------------------------------------------------------------------------

// Menu | conteúdo, e o painel por cima (a raiz da UI é uma linha do tamanho da janela).
static void app_shell(App *app)
{
    app_layout_fold(app);
    app_sidebar(app);
    app_content(app);
    app_assistant_layer(app);   // o botão do assistente de IA e o balão, por cima da tela
    app_tour_beacon_layer(app); // a bússola do tutorial do módulo, no canto de cima
    app_confirm_build(app);
    app_menu_build(app);
    app_tutorial_layer(app); // o tutorial de primeiro uso, por cima de tudo
    if (app->state.perf_panel) {
        app_perf_panel(app);
    }
}
