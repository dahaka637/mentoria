// app_tinta_painel.c — o lado de fora das marcações (app_tinta.h): os quatro botões no rodapé das
// questões (o marca-texto, o lápis, a borracha e os ajustes), o painel dos ajustes (a cor de cada
// ferramenta, com as amostras e o seletor de cor, as espessuras e o "Limpar tudo") e o cursor de
// cada ferramenta (a ponta dela, no tamanho e na cor, que a plataforma põe no lugar da seta).
// docs/design-visual.md, "Marcações".

static constexpr f32 APP_INK_BUTTON_W = 34.0f;
static constexpr f32 APP_INK_BUTTON_H = 30.0f;
static constexpr f32 APP_INK_BUTTON_GAP = 4.0f;
static constexpr f32 APP_INK_PANEL_W = 312.0f;
static constexpr f32 APP_INK_PANEL_PAD = 16.0f;
static constexpr f32 APP_INK_SWATCH = 22.0f;
static constexpr f32 APP_INK_PICKER_H = 112.0f;
static constexpr f32 APP_INK_HUE_H = 12.0f;

// As amostras prontas: as tintas de caneta do lápis e as cores de marca-texto.
static const u32 APP_INK_PENCIL_SWATCHES[] = {0x4C8DF6, 0xE5484D, 0x30A46C, 0x8E4EC6,
                                              0xF76B15, 0xF2F4F7, 0x1B1F24};
static const u32 APP_INK_MARKER_SWATCHES[] = {0xFFD43B, 0x69DB7C, 0xF783AC,
                                              0x4DABF7, 0xFFA94D, 0xB197FC};

// A largura dos botões no rodapé (as telas reservam o lugar).
static f32 app_ink_toolbar_width(void)
{
    return 4.0f * APP_INK_BUTTON_W + 3.0f * APP_INK_BUTTON_GAP;
}

// ---- Cores -------------------------------------------------------------------------------------

static u32 app_ink_hsv_rgb(f32 h, f32 s, f32 v)
{
    h = h - floorf(h);
    f32 sector = h * 6.0f;
    u32 i = (u32) sector % 6u;
    f32 f = sector - floorf(sector);
    f32 p = v * (1.0f - s);
    f32 q = v * (1.0f - s * f);
    f32 t = v * (1.0f - s * (1.0f - f));
    f32 r = 0.0f, g = 0.0f, b = 0.0f;
    switch (i) {
    case 0:
        r = v, g = t, b = p;
        break;
    case 1:
        r = q, g = v, b = p;
        break;
    case 2:
        r = p, g = v, b = t;
        break;
    case 3:
        r = p, g = q, b = v;
        break;
    case 4:
        r = t, g = p, b = v;
        break;
    default:
        r = v, g = p, b = q;
        break;
    }
    u32 R = (u32) (r * 255.0f + 0.5f);
    u32 G = (u32) (g * 255.0f + 0.5f);
    u32 B = (u32) (b * 255.0f + 0.5f);
    return (MIN(R, 255u) << 16u) | (MIN(G, 255u) << 8u) | MIN(B, 255u);
}

static void app_ink_rgb_hsv(u32 rgb, f32 *h, f32 *s, f32 *v)
{
    f32 r = (f32) ((rgb >> 16u) & 0xFFu) / 255.0f;
    f32 g = (f32) ((rgb >> 8u) & 0xFFu) / 255.0f;
    f32 b = (f32) (rgb & 0xFFu) / 255.0f;
    f32 max = MAX(r, MAX(g, b));
    f32 min = MIN(r, MIN(g, b));
    f32 d = max - min;
    f32 hue = 0.0f;
    if (d > 0.0f) {
        if (max == r) {
            hue = (g - b) / d;
        } else if (max == g) {
            hue = 2.0f + (b - r) / d;
        } else {
            hue = 4.0f + (r - g) / d;
        }
        hue /= 6.0f;
        hue -= floorf(hue);
    }
    *h = hue;
    *s = max > 0.0f ? d / max : 0.0f;
    *v = max;
}

// ---- Os botões no rodapé -----------------------------------------------------------------------

typedef struct App_InkButton {
    App_InkTool tool; // APP_INK_NONE = os ajustes
    App_IconId icon;
    Str8 name;
    Str8 key;
} App_InkButton;

static bool app_ink_button(App *app, UI_Id id, const App_InkButton *b, f32 x, f32 cy, bool active,
                           u32 swatch)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    f32 veil = ui_anim_f32(ui, id, APP_PROP_BACKGROUND, signal.hovered ? 1.0f : 0.0f,
                           app_hover_motion(signal.hovered));
    Color fill = active ? app_alpha(theme->info, theme->dark ? 0.22f : 0.18f)
                        : app_alpha(theme->overlay, 0.07f * veil);
    UI_Style box = app_place(x, cy - APP_INK_BUTTON_H * 0.5f, APP_INK_BUTTON_W, APP_INK_BUTTON_H);
    box.background = fill;
    box.radius = ui_corners_all(8.0f);
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(
            ui, &(UI_Semantic) {.role = b->tool == APP_INK_NONE ? UI_ROLE_BUTTON : UI_ROLE_SWITCH,
                                .name = b->name,
                                .states = active ? (u16) UI_SEM_CHECKED : 0});
        Color icon = active ? theme->text : (signal.hovered ? theme->text : theme->text_muted);
        bool bar = swatch != UINT32_MAX;
        app_icon(app, app->icons[b->icon], 14.0f, icon, APP_INK_BUTTON_W * 0.5f,
                 APP_INK_BUTTON_H * 0.5f - (bar ? 2.0f : 0.0f));
        if (bar) { // a cor da ferramenta, embaixo do ícone
            app_rect(app, APP_INK_BUTTON_W * 0.5f - 7.0f, APP_INK_BUTTON_H - 7.0f, 14.0f, 3.0f,
                     color_hex(swatch), 1.5f);
        }
        app_tip(app, id, signal.hovered && !app->ink.panel_open, APP_TIP_ABOVE, APP_INK_BUTTON_W,
                APP_INK_BUTTON_H, 6.0f, b->name, b->key);
    }
    return signal.clicked;
}

static void app_ink_panel(App *app); // abaixo

// Os quatro botões das marcações a partir de `x` (dp, no nó atual do rodapé), centrados em `cy`.
static void app_ink_toolbar(App *app, f32 x, f32 cy)
{
    App_Ink *ink = &app->ink;
    UI_State *ui = app->ui;
    if (!ink->active) {
        return;
    }
    static const App_InkButton buttons[4] = {
        {APP_INK_MARKER, APP_ICON_HIGHLIGHTER, APP_STR8_INIT("Marca-texto"), APP_STR8_INIT("G")},
        {APP_INK_PENCIL, APP_ICON_PENCIL, APP_STR8_INIT("Lápis"), APP_STR8_INIT("L")},
        {APP_INK_ERASER, APP_ICON_ERASER, APP_STR8_INIT("Borracha"), APP_STR8_INIT("O")},
        {APP_INK_NONE, APP_ICON_SLIDERS, APP_STR8_INIT("Ajustes das marcações"), {0}},
    };
    for (u32 i = 0; i < 4; i++) {
        const App_InkButton *b = &buttons[i];
        UI_Id id = ui_id_index(ui, S8("tinta-ferramenta"), i);
        ink->toolbar_ids[i] = id;
        bool active = b->tool == APP_INK_NONE ? ink->panel_open : ink->tool == b->tool;
        u32 swatch = b->tool == APP_INK_MARKER   ? ink->prefs.marker_color
                     : b->tool == APP_INK_PENCIL ? ink->prefs.pencil_color
                                                 : UINT32_MAX;
        f32 bx = x + (f32) i * (APP_INK_BUTTON_W + APP_INK_BUTTON_GAP);
        if (app_ink_button(app, id, b, bx, cy, active, swatch)) {
            if (b->tool == APP_INK_NONE) {
                ink->panel_open = !ink->panel_open;
                ink->picker = 0;
            } else {
                app_ink_set_tool(app, b->tool);
            }
        }
        if (b->tool == APP_INK_NONE) {
            ink->gear_id = id;
        }
    }
    app_ink_panel(app);
}

// ---- O painel dos ajustes ----------------------------------------------------------------------

// Um rótulo de seção do painel (Medium 13, `text`), com a altura de 24 dp.
static void app_ink_panel_label(App *app, Str8 text, f32 width)
{
    UI_TextStyle style = app_text_style(app->fonts.medium, 13.0f, app->theme->text);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(24.0f)})
    {
        app_text_fit(app, text, &style, 0.0f, app_baseline_center(app, 0.0f, 24.0f, &style));
    }
}

// O deslizante de `*value` em [low, high] (o rótulo à esquerda, o valor em dp à direita): arrastar
// ou ←/→ com o foco. true quando o valor mudou e o arrasto terminou (a hora de gravar).
static bool app_ink_slider(App *app, UI_Id id, Str8 label, f32 *value, f32 low, f32 high, f32 width,
                           u8 drag_tag)
{
    App_Ink *ink = &app->ink;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    constexpr f32 LABEL_W = 78.0f;
    constexpr f32 VALUE_W = 48.0f;
    constexpr f32 ROW_H = 30.0f;
    f32 track_x = LABEL_W;
    f32 track_w = width - LABEL_W - VALUE_W - 8.0f;
    bool done = false;
    Rect rect = ui_rect(ui, id);
    V2 mouse = {0};
    if (signal.pressed && !rect_is_empty(rect) && ui_mouse(ui, &mouse)) {
        f32 t = (mouse.x - rect.x0) / MAX(rect_width(rect), 1.0f);
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        f32 next = roundf((low + (high - low) * t) * 2.0f) * 0.5f; // passos de meio dp
        if (next != *value) {
            *value = next;
            app_request_frame(app);
        }
        ink->dragging = drag_tag;
    } else if (ink->dragging == drag_tag) {
        ink->dragging = 0;
        done = true;
    }
    if (signal.focused) {
        f32 step = 0.0f;
        if (ui_key_take(ui, id, KEY_LEFT, 0) || ui_key_take(ui, id, KEY_DOWN, 0)) {
            step = -1.0f;
        } else if (ui_key_take(ui, id, KEY_RIGHT, 0) || ui_key_take(ui, id, KEY_UP, 0)) {
            step = 1.0f;
        }
        if (step != 0.0f) {
            f32 next = MIN(MAX(*value + step, low), high);
            done = next != *value;
            *value = next;
        }
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(ROW_H)})
    {
        UI_TextStyle meta = app->text.row_meta;
        app_text_fit(app, label, &meta, 0.0f, app_baseline_center(app, 0.0f, ROW_H, &meta));
        f32 t = (*value - low) / MAX(high - low, 0.001f);
        UI_Style hit = app_place(track_x, 0.0f, track_w, ROW_H);
        hit.radius = ui_corners_all(6.0f);
        UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE | UI_NODE_ARROW,
                &hit)
        {
            ui_semantic(ui, &(UI_Semantic) {
                                .role = UI_ROLE_PROGRESS,
                                .name = label,
                                .value = str8_fmt(app->frame_arena, "%.1f dp", (f64) *value),
                            });
            f32 cy = ROW_H * 0.5f;
            app_rect(app, 0.0f, cy - 2.0f, track_w, 4.0f, app_alpha(theme->overlay, 0.14f), 2.0f);
            app_rect(app, 0.0f, cy - 2.0f, track_w * t, 4.0f, theme->text_muted, 2.0f);
            f32 knob = signal.pressed || signal.hovered ? 16.0f : 14.0f;
            app_rect(app, track_w * t - knob * 0.5f, cy - knob * 0.5f, knob, knob, theme->text,
                     knob * 0.5f);
        }
        UI_TextStyle value_style = app->text.row_meta;
        value_style.color = theme->text;
        Str8 number = app_format_decimal(app->frame_arena, (f64) *value, 1, true);
        Str8 text =
            str8_fmt(app->frame_arena, "%.*s dp", (int) number.len, (const char *) number.data);
        app_text_box(app, text, &value_style, width - VALUE_W,
                     app_baseline_center(app, 0.0f, ROW_H, &value_style), VALUE_W, UI_ALIGN_END);
    }
    return done;
}

// Uma amostra de cor (o círculo), com o anel na escolhida. true no clique.
static bool app_ink_swatch(App *app, UI_Id id, u32 color, bool chosen, f32 x, Str8 name)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    UI_Style box = app_place(x, 0.0f, APP_INK_SWATCH + 6.0f, APP_INK_SWATCH + 6.0f);
    box.radius = ui_corners_all((APP_INK_SWATCH + 6.0f) * 0.5f);
    box.border_color = chosen ? theme->text : (signal.hovered ? theme->border_strong : 0);
    box.border_width = chosen || signal.hovered ? 2.0f : 0.0f;
    box.border_fractional = true;
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_RADIO,
                                        .name = name,
                                        .states = chosen ? (u16) UI_SEM_CHECKED : 0});
        f32 inset = 3.0f - box.border_width;
        // Um contorno discreto: a cor perto do fundo (o preto no escuro, o branco no claro)
        // continua visível.
        app_rect(app, inset - 1.0f, inset - 1.0f, APP_INK_SWATCH + 2.0f, APP_INK_SWATCH + 2.0f,
                 app_alpha(theme->text, 0.28f), APP_INK_SWATCH * 0.5f + 1.0f);
        app_rect(app, inset, inset, APP_INK_SWATCH, APP_INK_SWATCH, color_hex(color),
                 APP_INK_SWATCH * 0.5f);
    }
    return signal.clicked;
}

// O quadrado de saturação e brilho da cor `h` e a faixa das cores, no tamanho de tela (guardados
// enquanto o matiz e o tamanho não mudam).
static void app_ink_picker_bitmaps(App *app, i32 width, i32 height, i32 hue_h)
{
    App_Ink *ink = &app->ink;
    if (ink->picker_square.pixels != nullptr && ink->picker_square_hue == ink->picker_h &&
        ink->picker_square_px == width && ink->picker_square.height == height &&
        ink->picker_hue.height == hue_h) {
        return;
    }
    arena_clear(ink->picker_arena);
    u32 *square = PUSH_ARRAY_NO_ZERO(ink->picker_arena, u32, (u64) width * (u64) height);
    for (i32 y = 0; y < height; y++) {
        f32 v = 1.0f - (f32) y / (f32) MAX(height - 1, 1);
        for (i32 x = 0; x < width; x++) {
            f32 s = (f32) x / (f32) MAX(width - 1, 1);
            square[(i64) y * width + x] = 0xFF000000u | app_ink_hsv_rgb(ink->picker_h, s, v);
        }
    }
    u32 *hue = PUSH_ARRAY_NO_ZERO(ink->picker_arena, u32, (u64) width * (u64) hue_h);
    for (i32 x = 0; x < width; x++) {
        u32 c = 0xFF000000u | app_ink_hsv_rgb((f32) x / (f32) MAX(width, 1), 1.0f, 1.0f);
        for (i32 y = 0; y < hue_h; y++) {
            hue[(i64) y * width + x] = c;
        }
    }
    ink->picker_square = (Bitmap) {square, width, height, width, bitmap_id_new()};
    ink->picker_hue = (Bitmap) {hue, width, hue_h, width, bitmap_id_new()};
    ink->picker_square_hue = ink->picker_h;
    ink->picker_square_px = width;
}

// O seletor de cor da ferramenta `which` (1 o lápis, 2 o marca-texto): o quadrado (saturação na
// horizontal, brilho na vertical) e a faixa das cores, arrastáveis. Muda a cor na hora; grava ao
// soltar.
static void app_ink_picker(App *app, u8 which, f32 width)
{
    App_Ink *ink = &app->ink;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    u32 *target = which == 1 ? &ink->prefs.pencil_color : &ink->prefs.marker_color;
    i32 sw = ui_px_size(ui, width);
    i32 sh = ui_px_size(ui, APP_INK_PICKER_H);
    i32 hh = ui_px_size(ui, APP_INK_HUE_H);
    app_ink_picker_bitmaps(app, sw, sh, hh);
    UI_Id square_id = ui_id(ui, S8("tinta-quadrado"));
    UI_Id hue_id = ui_id(ui, S8("tinta-matiz"));
    V2 mouse = {0};
    bool changed = false;
    UI_Signal sq = ui_signal(ui, square_id);
    Rect sr = ui_rect(ui, square_id);
    if (sq.pressed && !rect_is_empty(sr) && ui_mouse(ui, &mouse)) {
        ink->picker_s = MIN(MAX((mouse.x - sr.x0) / MAX(rect_width(sr), 1.0f), 0.0f), 1.0f);
        ink->picker_v = 1.0f - MIN(MAX((mouse.y - sr.y0) / MAX(rect_height(sr), 1.0f), 0.0f), 1.0f);
        ink->dragging = 10;
        changed = true;
    }
    UI_Signal hs = ui_signal(ui, hue_id);
    Rect hr = ui_rect(ui, hue_id);
    if (hs.pressed && !rect_is_empty(hr) && ui_mouse(ui, &mouse)) {
        ink->picker_h = MIN(MAX((mouse.x - hr.x0) / MAX(rect_width(hr), 1.0f), 0.0f), 0.999f);
        ink->dragging = 11;
        changed = true;
    }
    if (changed) {
        *target = app_ink_hsv_rgb(ink->picker_h, ink->picker_s, ink->picker_v);
        app_request_frame(app);
    } else if (ink->dragging == 10 || ink->dragging == 11) {
        ink->dragging = 0;
        app_ink_save_pref(app,
                          which == 1 ? APP_SETTING_INK_PENCIL_COLOR : APP_SETTING_INK_MARKER_COLOR,
                          app_ink_color_text(app->frame_arena, *target));
    }
    app_space_y(app, APP_SPACE_2);
    UI_NODE(ui, square_id, UI_NODE_CLICKABLE | UI_NODE_ARROW,
            &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_INK_PICKER_H)})
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_IMAGE, .name = S8("Saturação e brilho")});
        ui_image(ui, ink->picker_square,
                 &(UI_ImageStyle) {.width = width, .height = APP_INK_PICKER_H, .radius = 8.0f});
        f32 cx = ink->picker_s * width;
        f32 cy = (1.0f - ink->picker_v) * APP_INK_PICKER_H;
        UI_Style ring = app_place(cx - 7.0f, cy - 7.0f, 14.0f, 14.0f);
        ring.border_color = ink->picker_v > 0.55f ? color_hex(0x111111) : color_hex(0xFFFFFF);
        ring.border_width = 2.0f;
        ring.radius = ui_corners_all(7.0f);
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &ring) {}
    }
    app_space_y(app, APP_SPACE_2);
    UI_NODE(ui, hue_id, UI_NODE_CLICKABLE | UI_NODE_ARROW,
            &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_INK_HUE_H)})
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_IMAGE, .name = S8("Cor")});
        ui_image(ui, ink->picker_hue,
                 &(UI_ImageStyle) {.width = width, .height = APP_INK_HUE_H, .radius = 6.0f});
        f32 x = ink->picker_h * width;
        UI_Style knob = app_place(x - 4.0f, -2.0f, 8.0f, APP_INK_HUE_H + 4.0f);
        knob.border_color = theme->text;
        knob.border_width = 2.0f;
        knob.radius = ui_corners_all(4.0f);
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &knob) {}
    }
}

// As amostras da ferramenta `which` (1 o lápis, 2 o marca-texto) e o botão da cor livre (o
// arco-íris), que abre o seletor embaixo.
static void app_ink_swatches(App *app, u8 which, f32 width)
{
    App_Ink *ink = &app->ink;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const u32 *list = which == 1 ? APP_INK_PENCIL_SWATCHES : APP_INK_MARKER_SWATCHES;
    u32 count = which == 1 ? (u32) ARRAY_COUNT(APP_INK_PENCIL_SWATCHES)
                           : (u32) ARRAY_COUNT(APP_INK_MARKER_SWATCHES);
    u32 *target = which == 1 ? &ink->prefs.pencil_color : &ink->prefs.marker_color;
    const char *key = which == 1 ? APP_SETTING_INK_PENCIL_COLOR : APP_SETTING_INK_MARKER_COLOR;
    bool custom = true;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_INK_SWATCH + 6.0f)})
    {
        f32 step = APP_INK_SWATCH + 10.0f;
        for (u32 i = 0; i < count; i++) {
            bool chosen = (*target & 0x00FFFFFFu) == list[i];
            custom = custom && !chosen;
            Str8 name = str8_fmt(app->frame_arena, "Cor %u", i + 1u);
            UI_Id id =
                ui_id_index(ui, which == 1 ? S8("tinta-cor-lapis") : S8("tinta-cor-marca"), i);
            if (app_ink_swatch(app, id, list[i], chosen, (f32) i * step, name)) {
                *target = list[i];
                app_ink_save_pref(app, key, app_ink_color_text(app->frame_arena, list[i]));
                ink->picker = 0;
            }
        }
        // A cor livre: o anel com as cores do arco-íris; aberto, o seletor embaixo.
        UI_Id id = ui_id(ui, which == 1 ? S8("tinta-livre-lapis") : S8("tinta-livre-marca"));
        UI_Signal signal = ui_signal(ui, id);
        bool open = ink->picker == which;
        UI_Style box =
            app_place((f32) count * step, 0.0f, APP_INK_SWATCH + 6.0f, APP_INK_SWATCH + 6.0f);
        box.radius = ui_corners_all((APP_INK_SWATCH + 6.0f) * 0.5f);
        box.border_color =
            open || custom ? theme->text : (signal.hovered ? theme->border_strong : 0);
        box.border_width = open || custom || signal.hovered ? 2.0f : 0.0f;
        box.border_fractional = true;
        UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                            .name = S8("Outra cor"),
                                            .states = open ? (u16) UI_SEM_EXPANDED : 0});
            f32 inset = 3.0f - box.border_width;
            app_rect(app, inset, inset, APP_INK_SWATCH, APP_INK_SWATCH,
                     custom ? color_hex(*target) : app_alpha(theme->overlay, 0.10f),
                     APP_INK_SWATCH * 0.5f);
            if (!custom) {
                app_icon(app, app->icons[APP_ICON_PLUS], 11.0f, theme->text_muted,
                         inset + APP_INK_SWATCH * 0.5f, inset + APP_INK_SWATCH * 0.5f);
            }
        }
        if (signal.clicked) {
            ink->picker = open ? 0 : which;
            if (!open) {
                app_ink_rgb_hsv(*target, &ink->picker_h, &ink->picker_s, &ink->picker_v);
            }
        }
    }
    if (ink->picker == which) {
        app_ink_picker(app, which, width);
    }
}

// O painel dos ajustes, sobre o botão deles (abre para cima: o rodapé fica no pé da janela).
static void app_ink_panel(App *app)
{
    App_Ink *ink = &app->ink;
    if (!ink->panel_open || ink->gear_id == 0) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Rect anchor = ui_rect(ui, ink->gear_id);
    if (rect_is_empty(anchor)) {
        app_request_frame(app); // o botão ainda não foi medido
        return;
    }
    f32 inner = APP_INK_PANEL_W - 2.0f * APP_INK_PANEL_PAD;
    u32 shown = app_ink_visible_count(ink);
    f32 height = APP_INK_PANEL_PAD * 2.0f + 24.0f + (APP_INK_SWATCH + 6.0f) + 8.0f + 30.0f + 16.0f +
                 24.0f + (APP_INK_SWATCH + 6.0f) + 8.0f + 30.0f + 16.0f + 24.0f + 30.0f + 16.0f +
                 1.0f + 12.0f + 36.0f;
    if (ink->picker != 0) {
        height += APP_SPACE_2 + APP_INK_PICKER_H + APP_SPACE_2 + APP_INK_HUE_H;
    }
    UI_PopoverStyle style = {
        .box = {.width = ui_fixed(APP_INK_PANEL_W),
                .height = ui_fixed(height),
                .direction = UI_DIRECTION_COLUMN,
                .padding = {APP_INK_PANEL_PAD, APP_INK_PANEL_PAD, APP_INK_PANEL_PAD,
                            APP_INK_PANEL_PAD},
                .background = theme->card,
                .border_color = theme->border_strong,
                .border_width = 1.0f,
                .radius = ui_corners_all(12.0f)},
        .anchor = anchor,
        .gap = 8.0f,
        .margin = 8.0f,
        .opacity = 1.0f,
    };
    UI_Id id = ui_id(ui, S8("tinta-painel"));
    UI_PopoverSignal signal = ui_popover_begin(ui, id, &style);
    ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_DIALOG, .name = S8("Ajustes das marcações")});
    app_ink_panel_label(app, S8("Lápis"), inner);
    app_ink_swatches(app, 1, inner);
    app_space_y(app, 8.0f);
    if (app_ink_slider(app, ui_id(ui, S8("tinta-espessura")), S8("Espessura"),
                       &ink->prefs.pencil_size, APP_INK_PENCIL_MIN, APP_INK_PENCIL_MAX, inner, 1)) {
        app_ink_save_pref(app, APP_SETTING_INK_PENCIL_SIZE,
                          str8_fmt(app->frame_arena, "%.1f", (f64) ink->prefs.pencil_size));
    }
    app_space_y(app, 16.0f);
    app_ink_panel_label(app, S8("Marca-texto"), inner);
    app_ink_swatches(app, 2, inner);
    app_space_y(app, 8.0f);
    if (app_ink_slider(app, ui_id(ui, S8("tinta-altura")), S8("Altura"), &ink->prefs.marker_size,
                       APP_INK_MARKER_MIN, APP_INK_MARKER_MAX, inner, 2)) {
        app_ink_save_pref(app, APP_SETTING_INK_MARKER_SIZE,
                          str8_fmt(app->frame_arena, "%.1f", (f64) ink->prefs.marker_size));
    }
    app_space_y(app, 16.0f);
    app_ink_panel_label(app, S8("Borracha"), inner);
    if (app_ink_slider(app, ui_id(ui, S8("tinta-borracha")), S8("Tamanho"), &ink->prefs.eraser_size,
                       APP_INK_ERASER_MIN, APP_INK_ERASER_MAX, inner, 3)) {
        app_ink_save_pref(app, APP_SETTING_INK_ERASER_SIZE,
                          str8_fmt(app->frame_arena, "%.1f", (f64) ink->prefs.eraser_size));
    }
    app_space_y(app, 16.0f);
    app_divider(app);
    app_space_y(app, 12.0f);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(36.0f)})
    {
        Str8 what = str8_fmt(app->frame_arena, shown == 1 ? "%u marcação" : "%u marcações", shown);
        UI_TextStyle meta = app->text.row_meta;
        app_text_fit(app, what, &meta, 0.0f, app_baseline_center(app, 0.0f, 36.0f, &meta));
        f32 w =
            26.0f + 12.0f + 8.0f + app_measure(&app->text.button_small, S8("Limpar tudo")) + 16.0f;
        App_Button clear = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_TRASH_CAN],
            .icon_size = 12.0f,
            .label = S8("Limpar tudo"),
            .text = &app->text.button_small,
            .box = app_place(inner - w, 3.0f, w, 30.0f),
            .flags = UI_NODE_ABSOLUTE | (shown == 0 ? UI_NODE_DISABLED : 0u),
        };
        clear.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("tinta-limpar")), &clear).clicked && shown > 0) {
            ink->panel_open = false;
            app_confirm_open(app, APP_CONFIRM_INK_CLEAR, shown,
                             app->state.screen == APP_SCREEN_SIMULADOS ? S8("deste simulado")
                                                                       : S8("desta bateria"),
                             ink->gear_id);
        }
    }
    ui_popover_end(ui);
    if (signal.dismissed || signal.escape) {
        ink->panel_open = false;
        ink->picker = 0;
    }
}

// ---- O cursor ----------------------------------------------------------------------------------

// Pinta a cobertura `mask` (w × h) com `color` (alfa incluso) por cima de `out` (ARGB não
// pré-multiplicado), a conta "por cima" com o alfa.
static void app_ink_cursor_blit(u32 *out, const u8 *mask, i32 w, i32 h, u32 color)
{
    u32 ca = color >> 24u;
    for (i64 i = 0; i < (i64) w * h; i++) {
        u32 a = (u32) mask[i] * ca / 255u;
        if (a == 0) {
            continue;
        }
        u32 d = out[i];
        u32 da = d >> 24u;
        u32 oa = a + da * (255u - a) / 255u;
        u32 rgb = 0;
        for (u32 shift = 0; shift < 24u; shift += 8u) {
            u32 sc = (color >> shift) & 0xFFu;
            u32 dc = (d >> shift) & 0xFFu;
            u32 c = oa > 0 ? (sc * a + dc * da * (255u - a) / 255u) / oa : 0u;
            rgb |= MIN(c, 255u) << shift;
        }
        out[i] = (oa << 24u) | rgb;
    }
}

// O disco de raio `r` em volta de `c`, em `color` (alfa incluso), pela conta da tinta (a cobertura
// pela distância ao centro: a borda suavizada em 1 px).
static void app_ink_cursor_disc(u32 *out, i32 side, Arena *arena, V2 c, f32 r, u32 color)
{
    u8 *mask = PUSH_ARRAY(arena, u8, (u64) side * (u64) side);
    app_ink_capsule(mask, side, side, side, c, c, r);
    app_ink_cursor_blit(out, mask, side, side, color);
}

// Um anel de `r` (o raio do meio) e `thick` px em `color`: a cobertura pela distância à
// circunferência.
static void app_ink_cursor_ring(u32 *out, i32 side, Arena *arena, V2 c, f32 r, f32 thick, u32 color)
{
    u8 *mask = PUSH_ARRAY(arena, u8, (u64) side * (u64) side);
    f32 half = thick * 0.5f;
    for (i32 y = 0; y < side; y++) {
        for (i32 x = 0; x < side; x++) {
            f32 dx = (f32) x + 0.5f - c.x;
            f32 dy = (f32) y + 0.5f - c.y;
            f32 away = fabsf(sqrtf(dx * dx + dy * dy) - r);
            f32 cover = half + 0.5f - away;
            cover = cover < 0.0f ? 0.0f : (cover > 1.0f ? 1.0f : cover);
            mask[(i64) y * side + x] = (u8) f32_round_to_i32(cover * 255.0f);
        }
    }
    app_ink_cursor_blit(out, mask, side, side, color);
}

// O cursor da ferramenta em uso, no tamanho de tela e na cor dela: a bolinha do lápis, o disco
// translúcido do marca-texto (a ponta redonda dele), o círculo vazio da borracha (com o botão
// direito apertado, a borracha). Feito de novo só quando a ferramenta, a cor, o tamanho, a escala
// ou o tema mudam.
static void app_ink_cursor_update(App *app)
{
    App_Ink *ink = &app->ink;
    App_InkTool tool = ink->right_button ? APP_INK_ERASER : ink->tool;
    if (tool == APP_INK_NONE) {
        ink->cursor_key = 0;
        return;
    }
    bool dark = app->theme->dark;
    f32 scale = app->scale;
    u32 color = tool == APP_INK_MARKER   ? ink->prefs.marker_color
                : tool == APP_INK_PENCIL ? ink->prefs.pencil_color
                                         : 0;
    f32 size = tool == APP_INK_MARKER   ? ink->prefs.marker_size
               : tool == APP_INK_PENCIL ? ink->prefs.pencil_size
                                        : ink->prefs.eraser_size;
    u64 key = app_ink_hash(1469598103934665603ull, &tool, sizeof(tool));
    key = app_ink_hash(key, &color, sizeof(color));
    key = app_ink_hash(key, &size, sizeof(size));
    key = app_ink_hash(key, &scale, sizeof(scale));
    key = app_ink_hash(key, &dark, sizeof(dark));
    if (key == ink->cursor_key && ink->cursor.pixels != nullptr) {
        return;
    }
    f32 half = size * scale * 0.5f;
    f32 reach = MAX(half, tool == APP_INK_PENCIL ? 5.0f : 3.0f) + 3.0f;
    i32 side = MIN((i32) ceilf(reach * 2.0f), 255);
    side += side % 2 == 0 ? 1 : 0;
    arena_clear(ink->cursor_arena);
    u32 *pixels = PUSH_ARRAY(ink->cursor_arena, u32, (u64) side * (u64) side);
    V2 c = v2((f32) side * 0.5f, (f32) side * 0.5f);
    u32 edge = dark ? 0xE6FFFFFFu : 0xE6202428u; // o contorno que aparece em qualquer fundo
    u32 shadow = dark ? 0x99000000u : 0x99FFFFFFu;
    f32 room = c.x - 2.0f; // o maior raio que cabe com o contorno
    TempArena scratch = scratch_begin(&ink->cursor_arena, 1);
    if (tool == APP_INK_ERASER) {
        f32 r = MIN(half, room);
        app_ink_cursor_ring(pixels, side, scratch.arena, c, r + 1.0f, 1.0f, shadow);
        app_ink_cursor_ring(pixels, side, scratch.arena, c, r, 1.2f, edge);
    } else if (tool == APP_INK_PENCIL) {
        f32 r = MAX(MAX(half, 0.45f), 0.8f);
        app_ink_cursor_disc(pixels, side, scratch.arena, c, r, 0xFF000000u | color);
        // A ponta fina ganha um anel em volta, para ser achada; a grossa, o contorno.
        f32 ring = MAX(r + 1.5f, 4.5f);
        app_ink_cursor_ring(pixels, side, scratch.arena, c, ring, 1.0f, edge);
    } else {
        // O marca-texto: a ponta translúcida, com o contorno na cor cheia.
        f32 r = MIN(half, room);
        app_ink_cursor_disc(pixels, side, scratch.arena, c, r, 0x8C000000u | color);
        app_ink_cursor_ring(pixels, side, scratch.arena, c, r - 0.6f, 1.2f, 0xFF000000u | color);
    }
    scratch_end(scratch);
    ink->cursor = (Bitmap) {pixels, side, side, side, 0};
    ink->cursor_hot_x = side / 2;
    ink->cursor_hot_y = side / 2;
    ink->cursor_key = key;
}

// O cursor do quadro: o da ferramenta enquanto o mouse está na área que desenha (ou o traço está
// em curso), sem painel nem diálogo por cima.
static void app_ink_cursor_output(App *app, App_FrameOutput *output)
{
    App_Ink *ink = &app->ink;
    bool busy = ink->drawing || ink->erasing;
    V2 mouse = {0};
    const App_InkFrame *f = app_ink_building(ink);
    bool over = ink->active && ui_mouse(app->ui, &mouse) && app_ink_on_sheet(f, mouse);
    if (ink->cursor_key == 0 || ink->cursor.pixels == nullptr || ink->panel_open ||
        ui_modal_active(app->ui) || !(busy || over)) {
        return;
    }
    output->cursor_image = ink->cursor;
    output->cursor_hot_x = ink->cursor_hot_x;
    output->cursor_hot_y = ink->cursor_hot_y;
    output->cursor_key = ink->cursor_key;
}
