// As peças sem moldura (app_pecas.c) e as regras de gráfico do redesenho: divisória, seção,
// estados, linhas que começam no eixo, barras horizontais e a dica que segue o cursor (PRINCIPIOS
// §1, §10).

static void test_section_build(App *app, void *user)
{
    (void) user;
    app_section_header(app, 400.0f, S8("Notas"), S8("6 notas"));
}

// A seção é título e divisória de 1 dp: nenhum fundo, nenhuma borda em volta.
TEST(test_section_header_frameless)
{
    TestApp t;
    test_app_init_ex(&t, 400, 60, 1.0f, false);
    test_widget_frame(&t, test_section_build, nullptr);
    Color *pixels = t.target.pixels;
    u32 stride = (u32) t.target.stride;
    const App_Theme *theme = &APP_PALETTE_LIGHT;
    Color divider = theme->divider & 0xFFFFFFu;
    Color bg = theme->bg & 0xFFFFFFu;
    // A divisória na última linha do cabeçalho, de ponta a ponta.
    CHECK_EQ_INT(pixels[(u64) (APP_SECTION_HEAD - 1.0f) * stride + 3u] & 0xFFFFFFu, divider);
    CHECK_EQ_INT(pixels[(u64) (APP_SECTION_HEAD - 1.0f) * stride + 396u] & 0xFFFFFFu, divider);
    // Sem moldura: a margem e a faixa acima da divisória são o fundo da página, e abaixo dela
    // também.
    CHECK_EQ_INT(pixels[(u64) 3 * stride + 0u] & 0xFFFFFFu, bg);
    CHECK_EQ_INT(pixels[(u64) 3 * stride + 399u] & 0xFFFFFFu, bg);
    CHECK_EQ_INT(pixels[(u64) (APP_SECTION_HEAD + 5.0f) * stride + 200u] & 0xFFFFFFu, bg);
    CHECK_EQ_INT(pixels[(u64) (APP_SECTION_HEAD - 2.0f) * stride + 200u] & 0xFFFFFFu, bg);
    test_app_free(&t);
}

// A cor de um acerto: sem meta, os limites de sempre (70% e 50%); com a meta da matéria
// (meta.acerto), a cor boa da meta para cima, âmbar até 10 pontos abaixo, vermelho mais.
TEST(test_accuracy_color)
{
    const App_Theme *theme = &APP_PALETTE_DARK;
    Color good = 0x11223344u;
    CHECK_EQ_INT(app_accuracy_color(theme, 70, 0, good), good);
    CHECK_EQ_INT(app_accuracy_color(theme, 69, 0, good), theme->warn);
    CHECK_EQ_INT(app_accuracy_color(theme, 50, 0, good), theme->warn);
    CHECK_EQ_INT(app_accuracy_color(theme, 49, 0, good), theme->danger);
    CHECK_EQ_INT(app_accuracy_color(theme, 80, 80, good), good);
    CHECK_EQ_INT(app_accuracy_color(theme, 79, 80, good), theme->warn);
    CHECK_EQ_INT(app_accuracy_color(theme, 70, 80, good), theme->warn);
    CHECK_EQ_INT(app_accuracy_color(theme, 69, 80, good), theme->danger);
    CHECK_EQ_INT(app_accuracy_color(theme, 0, 5, good), theme->warn); // a meta baixa não fica < 0
}

TEST(test_tone_styles)
{
    for (u32 dark = 0; dark < 2; dark++) {
        const App_Theme *theme = dark ? &APP_PALETTE_DARK : &APP_PALETTE_LIGHT;
        App_ToneStyle correct = app_tone_style(theme, APP_TONE_CORRECT);
        App_ToneStyle wrong = app_tone_style(theme, APP_TONE_WRONG);
        App_ToneStyle explain = app_tone_style(theme, APP_TONE_EXPLAIN);
        CHECK_EQ_INT(correct.text, theme->accent);
        CHECK_EQ_INT(wrong.text, theme->danger);
        CHECK_EQ_INT(explain.text, theme->warn);
        // O fundo é translúcido e fraco (8–10%): nunca uma cor cheia.
        CHECK(color_a(wrong.fill) > 14 && color_a(wrong.fill) < 28);
        CHECK(wrong.text != correct.text && wrong.text != explain.text);
    }
}

// Botão primário cheio, secundário só contorno (sem fundo), texto sem nenhum dos dois.
TEST(test_button_kinds)
{
    TestApp t;
    test_app_init_ex(&t, 400, 100, 1.0f, false);
    const App_Theme *theme = &APP_PALETTE_LIGHT;
    t.app->theme = theme;
    Color bg = 0;
    Color border = 0;
    Color fg = 0;
    app_button_colors(t.app, APP_BUTTON_SECONDARY, (UI_Signal) {0}, &bg, &border, &fg);
    CHECK_EQ_INT(color_a(bg), 0);
    CHECK_EQ_INT(border, theme->border_strong);
    app_button_colors(t.app, APP_BUTTON_GHOST, (UI_Signal) {0}, &bg, &border, &fg);
    CHECK_EQ_INT(color_a(bg), 0);
    CHECK_EQ_INT(color_a(border), 0);
    // O primário pelo contraste: o fundo `text` e o texto `bg`, sem verde.
    app_button_colors(t.app, APP_BUTTON_PRIMARY, (UI_Signal) {0}, &bg, &border, &fg);
    CHECK_EQ_INT(bg & 0xFFFFFFu, theme->text & 0xFFFFFFu);
    CHECK_EQ_INT(fg, theme->bg);
    test_app_free(&t);
}

// A linha começa no início do eixo X e termina no fim dele; um ponto só fica no meio.
TEST(test_chart_line_starts_at_axis)
{
    App_Chart chart = {.kind = APP_CHART_LINES, .dashboard = true, .label_count = 5};
    f64 low = 0.0;
    f64 high = 1.0;
    chart.series_count = 1;
    for (u32 i = 0; i < 5; i++)
        chart.series[0].values[i] = 50.0 + (f64) i;
    app_chart_range(&chart, &low, &high);
    App_ChartArea area = app_chart_area(&chart, 1.0f, 760.0f, 0.0f, 300.0f, low, high);
    CHECK_NEAR(app_chart_line_x(&area, 5, 0), area.x, 0.001f);
    CHECK_NEAR(app_chart_line_x(&area, 5, 4), area.x + area.width, 0.001f);
    CHECK_NEAR(app_chart_line_x(&area, 5, 2), area.x + area.width * 0.5f, 0.001f);
    CHECK_NEAR(app_chart_line_x(&area, 1, 0), area.x + area.width * 0.5f, 0.001f);
    // O eixo Y é a faixa dos dados com o zero fora quando todos ficam próximos (rótulo declara).
    CHECK(low > 0.0 && high >= 54.0);
}

// A composição das linhas põe o primeiro vértice na borda esquerda da área, sem margem vazia.
TEST(test_chart_line_pixels_touch_axis)
{
    TestApp t;
    test_app_init_ex(&t, 800, 400, 1.0f, false);
    TestChartView data = {.chart = {.kind = APP_CHART_LINES, .dashboard = true}};
    data.chart.label_count = 4;
    data.chart.series_count = 1;
    data.chart.has_min = true;
    data.chart.min = 0;
    data.chart.has_max = true;
    data.chart.max = 100;
    data.chart.series[0].name = S8("Acerto");
    data.chart.series[0].color = APP_PALETTE_LIGHT.info;
    for (u32 j = 0; j < 4; j++) {
        data.chart.labels[j] = S8("S");
        data.chart.series[0].values[j] = 20.0 + (f64) j * 20.0;
    }
    test_widget_frame(&t, test_chart_view_build, &data);
    // Procura a coluna mais à esquerda com um pixel da cor da linha, dentro do desenho.
    i32 first = -1;
    Color line = APP_PALETTE_LIGHT.info;
    for (i32 x = 0; x < 400 && first < 0; x++) {
        for (i32 y = 70; y < 260; y++) {
            Color pixel = t.target.pixels[(u64) y * (u64) t.target.stride + (u64) x];
            if ((pixel & 0xFFFFFFu) == (line & 0xFFFFFFu)) {
                first = x;
                break;
            }
        }
    }
    CHECK(first >= 44 && first <= 52); // a área começa em 48 dp (o eixo Y fica à esquerda dela)
    test_app_free(&t);
}

TEST(test_chart_hbars_order)
{
    App_Chart chart = {.kind = APP_CHART_HBARS, .label_count = 4, .series_count = 1, .sort = true};
    f64 values[4] = {30, 90, 60, 10};
    for (u32 i = 0; i < 4; i++)
        chart.series[0].values[i] = values[i];
    chart.series[0].missing = 1u << 3u; // a quarta sem amostra vai por último, mesmo valendo 10
    u32 order[APP_CHART_MAX_LABELS];
    app_chart_hbars_order(&chart, order);
    CHECK_EQ_INT(order[0], 1);
    CHECK_EQ_INT(order[1], 2);
    CHECK_EQ_INT(order[2], 0);
    CHECK_EQ_INT(order[3], 3);
    chart.sort = false;
    app_chart_hbars_order(&chart, order);
    CHECK_EQ_INT(order[0], 0);
    CHECK_EQ_INT(order[3], 3);
}

// Barras horizontais: a base é o zero (nenhuma barra à esquerda do eixo) e a mais alta é mais
// longa.
TEST(test_chart_hbars_view)
{
    TestApp t;
    test_app_init_ex(&t, 800, 400, 1.0f, false);
    TestChartView data = {.chart = {.kind = APP_CHART_HBARS}};
    data.chart.dashboard = true;
    data.chart.embedded = true;
    data.chart.label_count = 2;
    data.chart.series_count = 1;
    data.chart.has_max = true;
    data.chart.max = 100;
    data.chart.suffix = S8("%");
    data.chart.labels[0] = S8("Língua Portuguesa");
    data.chart.labels[1] = S8("Raciocínio Lógico");
    data.chart.series[0].color = APP_PALETTE_LIGHT.accent;
    data.chart.series[0].values[0] = 90;
    data.chart.series[0].values[1] = 30;
    test_widget_frame(&t, test_chart_view_build, &data);
    Color bar = APP_PALETTE_LIGHT.accent & 0xFFFFFFu;
    i32 extent[2] = {-1, -1};
    i32 left[2] = {10000, 10000};
    for (u32 row = 0; row < 2; row++) {
        for (i32 y = 30 + (i32) row * 40; y < 70 + (i32) row * 40; y++) {
            for (i32 x = 0; x < 760; x++) {
                Color pixel = t.target.pixels[(u64) y * (u64) t.target.stride + (u64) x];
                if ((pixel & 0xFFFFFFu) == bar) {
                    extent[row] = MAX(extent[row], x);
                    left[row] = MIN(left[row], x);
                }
            }
        }
    }
    CHECK(extent[0] > extent[1] + 100);
    CHECK_EQ_INT(left[0], left[1]); // as duas nascem na mesma base
    test_app_free(&t);
}

// A dica abre 16 dp na diagonal do cursor, vira para o outro lado antes de sair da janela e nunca
// contém o cursor.
TEST(test_chart_tip_place)
{
    V2 window = v2(1000, 600);
    V2 size = v2(200, 60);
    V2 origin = v2(100, 100);
    V2 at = v2(300, 200);
    V2 place = app_chart_tip_place(at, size, origin, window);
    CHECK_NEAR(place.x, 316.0f, 0.001f);
    CHECK_NEAR(place.y, 216.0f, 0.001f);
    // Perto da borda direita: vai para a esquerda do cursor.
    place = app_chart_tip_place(v2(780, 200), size, origin, window);
    CHECK(place.x + size.x < 780.0f);
    CHECK(origin.x + place.x + size.x <= window.x);
    // Perto da borda de baixo: vai para cima do cursor.
    place = app_chart_tip_place(v2(300, 440), size, origin, window);
    CHECK(place.y + size.y < 440.0f);
    // Em qualquer canto, o cursor fica fora do retângulo da dica.
    for (u32 i = 0; i < 25; i++) {
        u32 row = i / 5u;
        V2 p = v2((f32) (i - row * 5u) * 220.0f, (f32) row * 130.0f);
        V2 q = app_chart_tip_place(p, size, origin, window);
        bool inside = p.x >= q.x && p.x <= q.x + size.x && p.y >= q.y && p.y <= q.y + size.y;
        CHECK(!inside);
        CHECK(origin.x + q.x >= APP_CHART_TIP_MARGIN - 0.001f);
        CHECK(origin.y + q.y >= APP_CHART_TIP_MARGIN - 0.001f);
    }
}

static u32 test_tip_pixels(TestApp *t, i32 x0, i32 y0, i32 x1, i32 y1)
{
    u32 tip = 0;
    for (i32 y = y0; y < y1; y++) {
        for (i32 x = x0; x < x1; x++) {
            Color pixel = t->target.pixels[(u64) y * (u64) t->target.stride + (u64) x];
            if ((pixel & 0xFFFFFFu) == (APP_PALETTE_LIGHT.tip_bg & 0xFFFFFFu)) {
                tip++;
            }
        }
    }
    return tip;
}

// A dica segue o cursor: depois do atraso ela está junto do ponteiro, não cobre o pixel sob ele e
// acompanha o ponteiro quando ele se move; fora do gráfico, some.
TEST(test_chart_tip_follows_cursor)
{
    TestApp t;
    test_app_init_ex(&t, 800, 420, 1.0f, false);
    TestChartView data = {.chart = {.kind = APP_CHART_LINES, .dashboard = true}};
    data.chart.label_count = 4;
    data.chart.series_count = 1;
    data.chart.has_min = true;
    data.chart.min = 0;
    data.chart.has_max = true;
    data.chart.max = 100;
    data.chart.suffix = S8("%");
    data.chart.series[0].name = S8("Acerto");
    for (u32 j = 0; j < 4; j++) {
        data.chart.labels[j] = S8("Semana");
        data.chart.series[0].values[j] = 40.0 + (f64) j * 10.0;
    }
    test_widget_frame(&t, test_chart_view_build, &data);
    V2 first = v2(200, 150);
    t.app->mouse = first;
    test_mouse_move(&t, first);
    for (u32 i = 0; i < 30; i++) // 30 quadros ≈ 500 ms: passa o atraso de 250 ms
        test_widget_frame(&t, test_chart_view_build, &data);
    // Abre 16 dp à direita e abaixo do cursor.
    CHECK(test_tip_pixels(&t, 216, 166, 320, 210) > 400);
    // Nunca cobre o ponto sob o cursor.
    CHECK_EQ_INT(test_tip_pixels(&t, 190, 140, 210, 160), 0);
    // O ponteiro se move: a dica vai atrás, e o lugar antigo fica livre.
    V2 second = v2(500, 250);
    t.app->mouse = second;
    test_mouse_move(&t, second);
    for (u32 i = 0; i < 3; i++)
        test_widget_frame(&t, test_chart_view_build, &data);
    CHECK(test_tip_pixels(&t, 516, 266, 620, 310) > 400);
    CHECK_EQ_INT(test_tip_pixels(&t, 216, 166, 320, 210), 0);
    // Esc some com a dica enquanto o ponteiro fica parado.
    t.app->escape_pressed = true; // app_handle_input marca o Esc; a harness não passa por ele
    test_widget_frame(&t, test_chart_view_build, &data);
    t.app->escape_pressed = false;
    for (u32 i = 0; i < 12; i++)
        test_widget_frame(&t, test_chart_view_build, &data);
    CHECK_EQ_INT(test_tip_pixels(&t, 516, 266, 620, 310), 0);
    // Fora do gráfico não há dica.
    V2 outside = v2(500, 405);
    t.app->mouse = outside;
    test_mouse_move(&t, outside);
    for (u32 i = 0; i < 20; i++)
        test_widget_frame(&t, test_chart_view_build, &data);
    CHECK_EQ_INT(test_tip_pixels(&t, 0, 0, 800, 420), 0);
    test_app_free(&t);
}
