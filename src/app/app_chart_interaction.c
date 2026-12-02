// Inspeção comum dos gráficos nas notas e nas telas. A dica (tooltip) segue o ponteiro, é uma só
// por vez, nunca cobre o ponto sob o cursor (abre 16 dp na diagonal e vira para o outro lado antes
// de sair da janela), aparece 250 ms depois de o ponteiro parar sobre o gráfico, some ao sair e no
// Esc, e também aparece pelo teclado (←/→ percorrem as categorias, a dica fica junto da coluna).

static constexpr f32 APP_CHART_TIP_OFFSET = 16.0f; // dp, do ponteiro ao canto da dica
static constexpr f32 APP_CHART_TIP_MARGIN = 8.0f;  // dp, da dica à borda da janela
static constexpr f32 APP_CHART_TIP_DELAY_MS = 250.0f;

// A posição da dica (dp, no espaço do pai) para um ponteiro em `at`, uma dica de `size`, o pai
// com a origem em `origin` (dp, na janela) e a janela de `window`: 16 dp para a direita e para
// baixo; sem espaço, do outro lado do ponteiro. Pura (testada sem janela).
static V2 app_chart_tip_place(V2 at, V2 size, V2 origin, V2 window)
{
    V2 place = v2(at.x + APP_CHART_TIP_OFFSET, at.y + APP_CHART_TIP_OFFSET);
    if (origin.x + place.x + size.x > window.x - APP_CHART_TIP_MARGIN) {
        place.x = at.x - APP_CHART_TIP_OFFSET - size.x;
    }
    if (origin.y + place.y + size.y > window.y - APP_CHART_TIP_MARGIN) {
        place.y = at.y - APP_CHART_TIP_OFFSET - size.y;
    }
    place.x = MAX(place.x, APP_CHART_TIP_MARGIN - origin.x);
    place.y = MAX(place.y, APP_CHART_TIP_MARGIN - origin.y);
    return place;
}

// A dica de `count` linhas (a primeira em destaque), no espaço do nó atual (o dono `owner`), junto
// de `at` (dp). O alfa anima por `owner`: entra com atraso, sai rápido.
static void app_chart_tip(App *app, UI_Id owner, bool show, V2 at, const Str8 *lines, u32 count)
{
    UI_Motion motion = ui_motion(UI_DURATION_FAST);
    if (show) {
        motion.delay_ms = (u32) APP_CHART_TIP_DELAY_MS;
    }
    f32 alpha = ui_anim_f32(app->ui, owner, APP_PROP_TIP, show ? 1.0f : 0.0f, motion);
    if (alpha <= 0.0f || count == 0) {
        return;
    }
    const App_TextStyles *text = &app->text;
    f32 width = 0.0f;
    for (u32 i = 0; i < count; i++) {
        width = MAX(width, app_measure(i == 0 ? &text->tip : &text->tip_hint, lines[i]));
    }
    width = MIN(width + 24.0f, 420.0f);
    f32 height = 14.0f + 20.0f * (f32) count;
    Rect rect = ui_rect(app->ui, owner);
    V2 origin = v2(rect.x0 / app->scale, rect.y0 / app->scale);
    V2 place = app_chart_tip_place(at, v2(width, height), origin,
                                   v2(app->layout.width, app->layout.height));
    UI_Style tip = {
        .width = ui_fixed(width),
        .height = ui_fixed(height),
        .background = app->theme->tip_bg,
        .border_color = app->theme->tip_border,
        .border_width = color_a(app->theme->tip_border) > 0 ? 1.0f : 0.0f,
        .radius = ui_corners_all(8.0f),
        .fade = 1.0f - alpha,
        .float_offset = place,
    };
    f32 inset = tip.border_width;
    UI_NODE(app->ui, 0, UI_NODE_FLOATING | UI_NODE_PASSTHROUGH, &tip)
    {
        for (u32 i = 0; i < count; i++) {
            app_text_box(app, lines[i], i == 0 ? &text->tip : &text->tip_hint, 12.0f - inset,
                         24.0f + 20.0f * (f32) i - inset, width - 24.0f, UI_ALIGN_START);
        }
    }
}

// A ordem das linhas de um gráfico HBARS (a do rótulo, ou da maior para a menor com `sort`).
static void app_chart_hbars_order(const App_Chart *chart, u32 *order)
{
    const App_ChartSeries *series = &chart->series[0];
    u32 n = chart->label_count;
    for (u32 i = 0; i < n; i++) {
        order[i] = i;
    }
    if (!chart->sort) {
        return;
    }
    for (u32 i = 1; i < n; i++) {
        u32 at = i;
        while (at > 0) {
            u32 a = order[at];
            u32 c = order[at - 1];
            bool a_missing = app_chart_missing(series, a);
            bool c_missing = app_chart_missing(series, c);
            bool before =
                c_missing ? !a_missing : (!a_missing && series->values[a] > series->values[c]);
            if (!before) {
                break;
            }
            order[at] = c;
            order[at - 1] = a;
            at--;
        }
    }
}

// Qual categoria (e, nas linhas com várias séries, qual série) está sob o ponteiro, em dp locais
// ao nó do gráfico: `x` e `y`, com o desenho a partir de `plot_top` (a altura do cabeçalho do
// gráfico) e `plot_height` de altura. Devolve a série ou UINT32_MAX (todas).
static u32 app_chart_pick(const App_Chart *chart, f32 x, f32 y, f32 width, f32 inset, f32 plot_top,
                          f32 plot_height, u32 *category)
{
    u32 n = chart->label_count;
    f32 inner_width = MAX(1.0f, width - inset * 2.0f);
    *category = 0;
    if (chart->kind == APP_CHART_HBARS) {
        u32 order[APP_CHART_MAX_LABELS];
        app_chart_hbars_order(chart, order);
        f32 row = floorf((y - plot_top - 22.0f) / 40.0f);
        *category = order[(u32) MAX(0.0f, MIN((f32) n - 1.0f, row))];
        return UINT32_MAX;
    }
    f64 low = 0.0;
    f64 high = 1.0;
    app_chart_range(chart, &low, &high);
    App_ChartArea area = app_chart_area(chart, 1.0f, inner_width, 0.0f, plot_height, low, high);
    f32 t = (x - inset - area.x) / area.width;
    if (chart->kind == APP_CHART_LINES) {
        f32 index = n > 1 ? floorf(t * (f32) (n - 1u) + 0.5f) : 0.0f;
        *category = (u32) MAX(0.0f, MIN((f32) n - 1.0f, index));
        if (chart->series_count > 1) {
            u32 best = UINT32_MAX;
            f32 distance = INFINITY;
            for (u32 s = 0; s < chart->series_count; s++) {
                if (app_chart_missing(&chart->series[s], *category)) {
                    continue;
                }
                area.top += plot_top;
                f32 at = app_chart_y(&area, chart->series[s].values[*category]);
                area.top -= plot_top;
                if (fabsf(at - y) < distance) {
                    distance = fabsf(at - y);
                    best = s;
                }
            }
            return best;
        }
        return 0;
    }
    f32 index = floorf(t * (f32) n);
    *category = (u32) MAX(0.0f, MIN((f32) n - 1.0f, index));
    return UINT32_MAX;
}

// Inspeção de um gráfico: as setas e o ponteiro escolhem a categoria (`selected`) e a dica mostra
// o valor. `width` é a do nó dono, `inset` o recuo do desenho nele e `plot_top` e `plot_height` a
// posição e a altura do desenho (dp, 0 e 0 nas notas, onde o nó já começa no desenho).
static void app_chart_inspect(App *app, UI_Id id, const App_Chart *chart, u32 *selected, f32 width,
                              f32 inset, f32 plot_top, f32 plot_height)
{
    u32 n = chart->label_count;
    *selected = n > 0 ? MIN(*selected, n - 1u) : 0;
    bool keys = false;
    if (n > 0) {
        if (ui_key_take(app->ui, id, KEY_RIGHT, 0)) {
            *selected = (*selected + 1u) % n;
            keys = true;
        }
        if (ui_key_take(app->ui, id, KEY_LEFT, 0)) {
            *selected = (*selected + n - 1u) % n;
            keys = true;
        }
        if (ui_key_take(app->ui, id, KEY_HOME, 0)) {
            *selected = 0;
            keys = true;
        }
        if (ui_key_take(app->ui, id, KEY_END, 0)) {
            *selected = n - 1u;
            keys = true;
        }
    }
    UI_Signal signal = ui_signal(app->ui, id);
    bool hover = signal.hovered && n > 0;
    bool moved =
        app->mouse.x != app->chart_tip_off_mouse.x || app->mouse.y != app->chart_tip_off_mouse.y;
    if (app->escape_pressed && (hover || signal.focus_visible || ui_focus_id(app->ui) == id)) {
        app->chart_tip_off = id;
        app->chart_tip_off_mouse = app->mouse;
    } else if (app->chart_tip_off == id && (keys || (hover && moved))) {
        app->chart_tip_off = 0; // mexer o ponteiro ou as setas traz a dica de volta
    }
    bool hidden = app->chart_tip_off == id;
    bool keyboard = !hover && signal.focus_visible && ui_focus_id(app->ui) == id;
    Rect rect = ui_rect(app->ui, id);
    V2 local = v2((app->mouse.x - rect.x0) / app->scale, (app->mouse.y - rect.y0) / app->scale);
    u32 series_pick = UINT32_MAX;
    if (hover) {
        if (chart->kind == APP_CHART_PIE || chart->kind == APP_CHART_DONUT) {
            f32 diameter = MIN(200.0f, MAX(1.0f, width - inset * 2.0f) * 0.42f);
            V2 center =
                v2(rect.x0 + (inset + diameter * 0.5f + 8.0f) * app->scale,
                   rect.y0 + (plot_top + MAX(diameter, (f32) n * 26.0f) * 0.5f) * app->scale);
            V2 mouse = v2_sub(app->mouse, center);
            f64 total = 0;
            for (u32 i = 0; i < n; i++) {
                total += chart->series[0].values[i];
            }
            f64 start = 0;
            for (u32 i = 0; i < n && total > 0; i++) {
                f64 share = chart->series[0].values[i] / total;
                if (share > 0) {
                    V2 a = app_chart_polar(v2(0, 0), 1, (f32) start);
                    V2 b = app_chart_polar(v2(0, 0), 1, (f32) (start + share));
                    bool after = a.x * mouse.y - a.y * mouse.x >= 0;
                    bool before = mouse.x * b.y - mouse.y * b.x >= 0;
                    if ((share <= 0.5 && after && before) || (share > 0.5 && (after || before))) {
                        *selected = i;
                        break;
                    }
                }
                start += share;
            }
        } else if (chart->kind == APP_CHART_RADAR) {
            // Mais próximo do eixo, sem atan2: produto escalar com os vetores determinísticos. O
            // centro é o do desenho (composto com o topo no começo do trecho e a altura dele).
            f32 r = 0.0f;
            f32 label_room = 0.0f;
            app_chart_radar_size(chart, width, 0.0f, plot_height, 1.0f, &r, &label_room);
            f32 center_y = rect.y0 + (plot_top + r + label_room) * app->scale;
            V2 mouse = v2_sub(app->mouse, v2((rect.x0 + rect.x1) * 0.5f, center_y));
            f32 best = -INFINITY;
            for (u32 i = 0; i < n; i++) {
                V2 axis = app_chart_polar(v2(0, 0), 1.0f, (f32) i / (f32) n);
                f32 dot = mouse.x * axis.x + mouse.y * axis.y;
                if (dot > best) {
                    *selected = i;
                    best = dot;
                }
            }
        } else {
            series_pick = app_chart_pick(chart, local.x, local.y, width, inset, plot_top,
                                         plot_height, selected);
        }
    }
    bool show = (hover || keyboard) && chart->series_count > 0 && !hidden;
    if (!show &&
        ui_anim_f32(app->ui, id, APP_PROP_TIP, 0.0f, ui_motion(UI_DURATION_FAST)) <= 0.0f) {
        return;
    }
    // O texto: com uma série (ou a série sob o ponteiro) o valor em cima e a categoria embaixo;
    // com várias, a categoria e uma linha por série.
    Str8 lines[APP_CHART_MAX_SERIES + 1] = {0};
    u32 count = 0;
    u32 index = *selected;
    bool single = chart->series_count == 1 || series_pick != UINT32_MAX;
    for (u32 s = 0; s < chart->series_count; s++) {
        if (single && s != (series_pick == UINT32_MAX ? 0u : series_pick)) {
            continue;
        }
        Str8 value =
            app_chart_missing(&chart->series[s], index)
                ? S8("Dados insuficientes")
                : app_chart_format(app->frame_arena, chart, chart->series[s].values[index]);
        Str8 detail = chart->series[s].details[index];
        if (detail.len == 0 && chart->kind == APP_CHART_RADAR) {
            detail = chart->labels_detail[index];
        }
        if (detail.len == 0 && chart->kind == APP_CHART_HBARS) {
            detail = chart->labels_detail[index];
        }
        Str8 name = chart->series[s].name;
        if (single) {
            lines[count++] =
                chart->series_count > 1 || name.len > 0
                    ? str8_fmt(app->frame_arena, "%.*s: %.*s", (int) name.len,
                               (const char *) name.data, (int) value.len, (const char *) value.data)
                    : value;
            lines[count++] = detail.len > 0 ? str8_fmt(app->frame_arena, "%.*s · %.*s",
                                                       (int) chart->labels[index].len,
                                                       (const char *) chart->labels[index].data,
                                                       (int) detail.len, (const char *) detail.data)
                                            : chart->labels[index];
        } else {
            if (count == 0) {
                lines[count++] = chart->labels[index];
            }
            lines[count++] = detail.len > 0 ? str8_fmt(app->frame_arena, "%.*s: %.*s · %.*s",
                                                       (int) name.len, (const char *) name.data,
                                                       (int) value.len, (const char *) value.data,
                                                       (int) detail.len, (const char *) detail.data)
                                            : str8_fmt(app->frame_arena, "%.*s: %.*s",
                                                       (int) name.len, (const char *) name.data,
                                                       (int) value.len, (const char *) value.data);
        }
    }
    V2 at = local;
    if (!hover) {
        // Pelo teclado, a dica fica junto da categoria escolhida, no alto do desenho.
        f64 low = 0.0;
        f64 high = 1.0;
        f32 x = width * 0.5f;
        if (chart->kind == APP_CHART_BARS || chart->kind == APP_CHART_LINES) {
            app_chart_range(chart, &low, &high);
            App_ChartArea area = app_chart_area(chart, 1.0f, MAX(1.0f, width - inset * 2.0f), 0.0f,
                                                plot_height, low, high);
            x = inset + (chart->kind == APP_CHART_LINES
                             ? app_chart_line_x(&area, n, *selected)
                             : area.x + area.width * ((f32) *selected + 0.5f) / (f32) n);
        }
        at = v2(x - APP_CHART_TIP_OFFSET + 6.0f, plot_top + 8.0f);
    }
    app_chart_tip(app, id, show, at, lines, count);
}
