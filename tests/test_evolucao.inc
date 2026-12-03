// Contratos geométricos compartilhados pelos gráficos das notas e da Evolução.
TEST(test_chart_scale)
{
    App_ChartArea area = {.top = 20.0f, .height = 180.0f, .low = 40.0, .high = 100.0};
    CHECK_NEAR(app_chart_y(&area, 40.0), 200.0f, 0.0f);
    CHECK_NEAR(app_chart_y(&area, 70.0), 110.0f, 0.0f);
    CHECK_NEAR(app_chart_y(&area, 100.0), 20.0f, 0.0f);
    area.high = area.low;
    CHECK_NEAR(app_chart_y(&area, 40.0), 200.0f, 0.0f);
    V2 points[] = {{10.0f, 30.0f}, {20.0f, 5.0f}, {-2.0f, 17.0f}};
    Rect bounds = app_chart_bounds(points, ARRAY_COUNT(points), 2.0f);
    CHECK_NEAR(bounds.x0, -4.0f, 0.0f);
    CHECK_NEAR(bounds.y0, 3.0f, 0.0f);
    CHECK_NEAR(bounds.x1, 22.0f, 0.0f);
    CHECK_NEAR(bounds.y1, 32.0f, 0.0f);
}

typedef struct TestChartView {
    App_Chart chart;
    UI_Id id;
} TestChartView;

static void test_chart_view_build(App *app, void *user)
{
    TestChartView *data = user;
    data->id = ui_id(app->ui, S8("grafico"));
    app_chart_view(app, data->id, &data->chart, 760, 300);
}

// Oito séries no gráfico de linhas, com a dica de um ponto em que todas têm valor (a dica guardava
// as linhas em vetores de quatro, e a quinta escrevia fora deles).
typedef struct TestEvoEight {
    Evo_Lines *l;
    UI_Id id;
} TestEvoEight;

static void test_evo_eight_build(App *app, void *user)
{
    TestEvoEight *data = user;
    data->l->surface = app->theme->card;
    data->id = ui_id(app->ui, S8("evo-oito"));
    evo_lines_view(app, APP_EVO_CHART_ACCURACY, data->id, data->l, 0.0f, 760.0f, 300.0f);
}

TEST(test_evolucao_eight_series)
{
    TestApp t;
    test_app_init_ex(&t, 800, 400, 1.0f, false);
    Evo_Lines *l = PUSH_STRUCT(t.arena, Evo_Lines);
    l->count = 3;
    l->series_count = EVO_SERIES_MAX;
    l->left = (Evo_Axis) {.max = 100.0, .step = 25.0};
    l->left_suffix = S8("%");
    l->pills = EVO_PILLS_LAST;
    for (u32 i = 0; i < l->count; i++) {
        l->top[i] = str8_fmt(t.arena, "Sem %u", i + 1u);
    }
    for (u32 s = 0; s < EVO_SERIES_MAX; s++) {
        l->series[s].name = str8_fmt(t.arena, "Matéria %u", s + 1u);
        l->series[s].color = APP_PALETTE_LIGHT.info;
        for (u32 i = 0; i < l->count; i++) {
            l->series[s].values[i] = 50.0;
        }
    }
    t.app->evolucao.charts[APP_EVO_CHART_ACCURACY].seen = true;
    TestEvoEight data = {.l = l};
    for (u32 f = 0; f < 30; f++) { // a entrada termina
        for (u32 s = 0; s < EVO_SERIES_MAX; s++) {
            l->shown[s] = 1.0f;
        }
        test_widget_frame(&t, test_evo_eight_build, &data);
        t.time_us += 16000u;
    }
    Rect rect = ui_rect(t.app->ui, data.id);
    CHECK(!rect_is_empty(rect));
    Evo_LinesGeometry g = evo_lines_geometry(l, 760.0f, 300.0f, 1.0f);
    t.app->mouse = v2(rect.x0 + evo_lines_x(&g, 1), rect.y0 + evo_lines_y(&g, 100.0, 50.0));
    test_mouse_move(&t, t.app->mouse);
    test_widget_frame(&t, test_evo_eight_build, &data);
    test_widget_frame(&t, test_evo_eight_build, &data);
    CHECK(t.app->evolucao.charts[APP_EVO_CHART_ACCURACY].tip_index == 1);
    // Pelo teclado: o gráfico é uma parada do Tab, End e ← andam entre os pontos, e o leitor de
    // tela recebe o período e os valores do escolhido.
    t.app->mouse = v2(0.0f, 0.0f);
    test_mouse_move(&t, t.app->mouse);
    ui_focus_set(t.app->ui, data.id, true);
    test_key(&t, KEY_END, 0);
    test_widget_frame(&t, test_evo_eight_build, &data);
    CHECK_EQ_INT(t.app->evolucao.charts[APP_EVO_CHART_ACCURACY].tip_index, 2);
    test_key(&t, KEY_LEFT, 0);
    test_widget_frame(&t, test_evo_eight_build, &data);
    CHECK_EQ_INT(t.app->evolucao.charts[APP_EVO_CHART_ACCURACY].tip_index, 1);
    Str8 point = evo_lines_point_text(t.app, l, 1);
    CHECK(str8_find(point, S8("Sem 2: Matéria 1 50%"), 0) == 0);
    test_app_free(&t);
}

TEST(test_chart_view)
{
    TestApp t;
    test_app_init_ex(&t, 800, 400, 1.0f, false);
    TestChartView data = {.chart = {.kind = APP_CHART_LINES, .dashboard = true}};
    test_widget_frame(&t, test_chart_view_build, &data); // sem categorias e sem séries
    data.chart.label_count = 4;
    data.chart.series_count = 4;
    data.chart.has_min = true;
    data.chart.min = 40;
    data.chart.has_max = true;
    data.chart.max = 100;
    for (u32 i = 0; i < 4; i++) {
        data.chart.labels[i] = S8("Semana");
        data.chart.series[i].name = S8("Matéria");
        data.chart.series[i].count = 4;
        for (u32 j = 0; j < 4; j++)
            data.chart.series[i].values[j] = 50 + (f64) (i * 10 + j * 3);
    }
    data.chart.series[1].missing = 1u << 2u;
    test_widget_frame(&t, test_chart_view_build, &data);
    u32 painted = 0;
    for (i32 y = 90; y < 275; y++) {
        for (i32 x = 50; x < 650; x++) {
            Color pixel = t.target.pixels[(u64) y * (u64) t.target.stride + (u64) x];
            if (pixel != APP_PALETTE_LIGHT.bg && pixel != APP_PALETTE_LIGHT.card)
                painted++;
        }
    }
    CHECK(painted > 500); // as máscaras precisam chegar aos pixels, não só existir no cache
    App_ChartCache *cache = t.app->charts;
    CHECK(cache != nullptr && cache->id == data.id);
    u64 hash = cache->hash;
    test_widget_frame(&t, test_chart_view_build, &data);
    CHECK_EQ_INT(cache->hash, hash); // quadro seguinte reutiliza a composição
    ui_focus_set(t.app->ui, data.id, true);
    test_key(&t, KEY_RIGHT, 0);
    test_widget_frame(&t, test_chart_view_build, &data);
    CHECK_EQ_INT(cache->selected, 1);
    test_key(&t, KEY_END, 0);
    test_widget_frame(&t, test_chart_view_build, &data);
    CHECK_EQ_INT(cache->selected, 3);
    data.chart.series[1].missing = 0;
    test_widget_frame(&t, test_chart_view_build, &data);
    CHECK(cache->hash != hash); // mudança de ausência invalida as máscaras
    t.app->mouse = (V2) {60, 140};
    test_mouse_move(&t, t.app->mouse);
    test_widget_frame(&t, test_chart_view_build, &data);
    test_widget_frame(&t, test_chart_view_build, &data);
    CHECK_EQ_INT(cache->selected, 0);
    test_app_free(&t);
}

TEST(test_chart_markers)
{
    Arena *arena = arena_create(0);
    App_DocBuild build = {.arena = arena, .scale = 1.0f};
    u64 hashes[4] = {0};
    for (u32 series = 0; series < 4; series++) {
        App_DocOps ops = {0};
        app_chart_marker(&build, &ops, v2(20, 20), series, 12, 0xFF141E28u);
        CHECK_EQ_INT(ops.count, 1);
        App_DocOp *op = &ops.items[0];
        CHECK_EQ_INT(op->kind, APP_DOC_OP_MASK);
        CHECK(op->mask.width > 0 && op->mask.height > 0);
        hashes[series] =
            hash_bytes(op->mask.coverage, (u64) op->mask.width * (u64) op->mask.height, 0);
        for (u32 previous = 0; previous < series; previous++)
            CHECK(hashes[previous] != hashes[series]);
    }
    arena_destroy(arena);
}

TEST(test_doc_chart_inspection)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 800, 1.0f, false);
    App_Doc *doc =
        test_doc_show(&t, S8("inspecao-grafico"),
                      "```grafico\ntipo: linhas\nrotulos: primeira | segunda | terceira\n"
                      "serie: Português | 40 | 60 | 80\nsufixo: %\n```\n",
                      nullptr, 0);
    u32 index = test_doc_target(doc, APP_DOC_TARGET_CHART, 0);
    App_DocTarget *target = &doc->layout.targets[index];
    CHECK(target->chart != nullptr);
    CHECK_EQ_INT(target->chart->label_count, 3);
    UI_Id id = app_doc_target_id(doc, target);
    ui_focus_set(t.app->ui, id, true);
    test_key_frame(&t, KEY_END, 0);
    CHECK_EQ_INT(target->selected, 2);
    test_key_frame(&t, KEY_HOME, 0);
    CHECK_EQ_INT(target->selected, 0);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK_EQ_INT(target->selected, 1);
    Rect rect = ui_rect(t.app->ui, id);
    test_mouse_move(&t, v2(rect.x0 + (rect.x1 - rect.x0) * 0.9f, (rect.y0 + rect.y1) * 0.5f));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(target->selected, 2);
    test_app_free(&t);
}

// A dica do radar aponta o eixo que o desenho mostra, mesmo com a nota longa embaixo dele: o centro
// vem da mesma conta do desenho, não da altura do alvo. O ponteiro um pouco abaixo do centro de
// verdade escolhe o eixo de baixo (o terceiro de quatro).
TEST(test_doc_radar_inspection)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 800, 1.0f, false);
    App_Doc *doc = test_doc_show(
        &t, S8("inspecao-radar"),
        "```grafico\ntipo: radar\nrotulos: norte | leste | sul | oeste\n"
        "serie: Acerto | 40 | 60 | 80 | 50\nsufixo: %\n"
        "nota: Uma nota longa o bastante para ocupar várias linhas embaixo do radar, como as "
        "que os agentes escrevem para explicar o que o gráfico mostra e o que fazer com ele, com "
        "mais uma frase para garantir a terceira linha numa coluna estreita de leitura.\n```\n",
        nullptr, 0);
    u32 index = test_doc_target(doc, APP_DOC_TARGET_CHART, 0);
    App_DocTarget *target = &doc->layout.targets[index];
    CHECK(target->chart != nullptr);
    UI_Id id = app_doc_target_id(doc, target);
    Rect rect = ui_rect(t.app->ui, id);
    f32 scale = t.app->scale;
    f32 width = (rect.x1 - rect.x0) / scale;
    f32 r = MIN(130.0f, width * 0.30f);
    V2 center = v2((rect.x0 + rect.x1) * 0.5f, rect.y0 + (r + 28.0f) * scale);
    CHECK(rect.y1 - rect.y0 > 2.0f * (r + 28.0f) * scale + 40.0f * scale); // a nota está no alvo
    test_mouse_move(&t, v2(center.x, center.y + 12.0f * scale));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(target->selected, 2);
    test_mouse_move(&t, v2(center.x, center.y - 12.0f * scale));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(target->selected, 0);
    test_app_free(&t);
}

// As contas da Evolução, sem desenho: a etapa, o calendário e as sequências, os eixos e os textos.
TEST(test_evolucao_logic)
{
    // A etapa: só a declarada pelo agente, entre as reais do estudo; sem ela, com a montagem do
    // edital ou o planejamento (que não são etapas da trilha), ou com uma desconhecida, nenhuma.
    Db_Evolution e = {0};
    CHECK_EQ_INT(evo_stage(&e), EVO_STAGE_COUNT);
    e.day_count = 3;
    CHECK_EQ_INT(evo_stage(&e), EVO_STAGE_COUNT); // um cronograma não declara etapa
    e.stage = S8("simulados");
    CHECK_EQ_INT(evo_stage(&e), 2);
    e.stage = S8("edital");
    CHECK_EQ_INT(evo_stage(&e), EVO_STAGE_COUNT);
    e.stage = S8("outra");
    CHECK_EQ_INT(evo_stage(&e), EVO_STAGE_COUNT);
    // Sem o plano de etapas, a trilha tem as quatro etapas e a atual pela declaração.
    e.stage = S8("revisao");
    Evo_Trail trail = evo_trail(&e, 1000);
    CHECK_EQ_INT(trail.count, 4);
    CHECK(!trail.planned);
    CHECK_EQ_INT(trail.current, 1);
    CHECK(trail.fill[0] == 1.0f && trail.fill[1] == 0.0f);
    // Com o plano, as etapas dele: a de hoje pela data, os dias de cada uma, e a ligação até a
    // seguinte enche do começo da etapa ao começo da próxima, com os dias que faltam.
    Db_EvoStage stages[] = {
        {.key = S8("teoria"), .start = S8("2026-12-03"), .end = S8("2026-12-11"), .days = 9},
        {.key = S8("revisao"), .start = S8("2026-12-12"), .end = S8("2026-12-15"), .days = 4},
        {.key = S8("reta-final"), .start = S8("2026-12-16"), .end = S8("2026-12-19"), .days = 4},
    };
    e.plan = stages;
    e.plan_count = 3;
    i64 day0 = evo_day(S8("2026-12-03"));
    trail = evo_trail(&e, day0 + 3); // 06/12
    CHECK_EQ_INT(trail.count, 3);
    CHECK(trail.planned);
    CHECK_EQ_INT(trail.stage[2], 3); // a revisão final, sem os simulados
    CHECK_EQ_INT(trail.current, 0);
    CHECK_EQ_INT(trail.days[0], 9);
    CHECK_EQ_INT(trail.left[0], 6);
    CHECK_EQ_INT(trail.left[1], 10);
    CHECK(trail.fill[0] > 0.33f && trail.fill[0] < 0.34f && trail.fill[1] == 0.0f);
    CHECK_EQ_INT(evo_trail(&e, day0 - 1).current, -1); // antes do começo
    CHECK_EQ_INT(evo_trail(&e, day0 + 13).current, 2); // 16/12, a revisão final
    CHECK_EQ_INT(evo_trail(&e, day0 + 17).current, 3); // 20/12, a prova: todas cumpridas
    CHECK_EQ_INT(evo_trail(&e, day0 + 13).left[1], 0);
    e.plan = nullptr;
    e.plan_count = 0;
    // O eixo de contagem tem passo inteiro (poucas questões não repetem rótulos) e a nota de um
    // simulado vai para a escala de 0 a 10, qualquer que seja o máximo dele.
    Evo_Axis few = evo_count_axis(1.0, 6);
    CHECK(few.step >= 1.0 && few.max >= 1.0);
    CHECK(evo_count_axis(0.0, 6).step >= 1.0);
    CHECK(evo_count_axis(40.0, 6).step >= 1.0);
    CHECK_EQ_INT(evo_score_norm(&(Db_EvoScore) {.score_cents = 685, .max_cents = 1000}), 685);
    CHECK_EQ_INT(evo_score_norm(&(Db_EvoScore) {.score_cents = 15, .max_cents = 20}), 750);
    CHECK_EQ_INT(evo_score_norm(&(Db_EvoScore) {.score_cents = 300, .max_cents = 0}), 300);
    // O calendário: de segunda, 16/11/2026, a domingo, 22/11; hoje é quinta. O nível de cada dia e
    // as sequências vêm do retrato (v_consistencia, testada em test_questoes.c); o calendário só os
    // põe no lugar, com os dias depois de hoje apagados.
    Arena *arena = arena_create(0);
    App_DateTime monday = {.year = 2026, .month = 11, .day = 16};
    i64 first = app_date_days(monday);
    Db_EvoDay days[7] = {
        {.date = S8("2026-11-16"), .blocks = 2, .blocks_done = 2, .level = 3},
        {.date = S8("2026-11-17"), .blocks = 2, .blocks_done = 1, .level = 2},
        {.date = S8("2026-11-18"), .blocks = 2},
        {.date = S8("2026-11-19"), .blocks = 2, .blocks_done = 2, .level = 3},
        {.date = S8("2026-11-20"), .blocks = 2, .level = 1},
        {.date = S8("2026-11-21"), .blocks = 2},
        {.date = S8("2026-11-22")},
    };
    Db_Evolution plan = {.days = days,
                         .day_count = 7,
                         .preparation_first = S8("2026-11-16"),
                         .streak = 1,
                         .best_streak = 2,
                         .done_days = 2,
                         .planned_days = 4};
    Evo_Heat *heat = PUSH_STRUCT(arena, Evo_Heat);
    evo_heat_build(&plan, first + 3, 0, heat);
    CHECK(heat->first == first && heat->weeks == 1);
    CHECK_EQ_INT(heat->streak, 1);
    CHECK_EQ_INT(heat->best, 2);
    CHECK(heat->done_days == 2 && heat->planned_days == 4);
    CHECK(heat->days[4].future && !heat->days[3].future);
    CHECK(heat->days[0].level == 3 && heat->days[2].level == 0 && heat->days[3].level == 3);
    CHECK_EQ_INT(heat->days[4].level, 0); // amanhã: apagado, mesmo com nível no retrato
    // A largura que sobra vira semanas antes da preparação; a da prova continua a última.
    evo_heat_build(&plan, first + 3, 4, heat);
    CHECK(heat->weeks == 4 && heat->first == first - 21);
    CHECK(heat->days[0].before && !heat->days[21].before);
    CHECK_EQ_INT(heat->streak, 1);
    // Os eixos e os textos.
    Evo_Axis axis = evo_axis(362.0, 6);
    CHECK(axis.step == 100.0 && axis.max == 400.0);
    axis = evo_axis(32.5, 4);
    CHECK(axis.step == 10.0 && axis.max == 40.0);
    axis = evo_axis(0.0, 5);
    CHECK(axis.max > 0.0);
    CHECK_STR8(evo_thousands(arena, 3240), S8("3.240"));
    CHECK_STR8(evo_thousands(arena, 1250000), S8("1.250.000"));
    CHECK_STR8(evo_thousands(arena, 999), S8("999"));
    // As horas no formato do app ("57h 30min", e "274h" sem os minutos).
    CHECK_STR8(evo_hours_text(arena, (i64) 45 * 60), S8("45 min"));
    CHECK_STR8(evo_hours_text(arena, (i64) 57 * 3600 + (i64) 30 * 60), S8("57 h 30 min"));
    CHECK_STR8(evo_hours_text(arena, (i64) 274 * 3600 + (i64) 59 * 60), S8("274 h 59 min"));
    CHECK_STR8(evo_points(arena, 840), S8("8,40"));
    CHECK_STR8(evo_points(arena, -125), S8("−1,25"));
    CHECK_STR8(evo_score_label(S8("Simulado 3: com os erros dos anteriores")), S8("Simulado 3"));
    CHECK_STR8(evo_score_label(S8("Simulado 2")), S8("Simulado 2"));
    // A meta das horas é o plano até hoje: os dias que ainda vêm não contam.
    plan.days[0].planned_minutes = 120;
    plan.days[5].planned_minutes = 90; // sábado, depois de hoje
    plan.time.seconds = 3600;
    plan.coverage.topics = 10;
    plan.coverage.done = 4;
    Evo_Goal goals[EVO_GOALS];
    evo_goals(&plan, first + 3, goals);
    CHECK(goals[EVO_GOAL_HOURS].value == 3600 && goals[EVO_GOAL_HOURS].goal == 7200);
    CHECK(goals[EVO_GOAL_TOPICS].value == 4 && goals[EVO_GOAL_TOPICS].goal == 10);
    CHECK(goals[EVO_GOAL_QUESTIONS].goal == 0 && goals[EVO_GOAL_NOTES].goal == 0);
    // A dica só aparece perto de uma linha à vista: a distância vertical do ponteiro à linha (entre
    // dois pontos com amostra) ou ao ponto mais perto.
    Evo_Lines *l = PUSH_STRUCT(arena, Evo_Lines);
    l->count = 3;
    l->series_count = 1;
    l->left = (Evo_Axis) {.max = 100.0, .step = 10.0};
    l->series[0].values[1] = 50.0;
    l->series[0].values[2] = 100.0;
    l->shown[0] = 1.0f;
    Evo_LinesGeometry g = evo_lines_geometry(l, 600.0f, 300.0f, 1.0f);
    f32 mid = (evo_lines_x(&g, 0) + evo_lines_x(&g, 1)) * 0.5f;
    f32 line = (evo_lines_y(&g, 100.0, 0.0) + evo_lines_y(&g, 100.0, 50.0)) * 0.5f;
    CHECK(evo_lines_reach(l, &g, mid, line + 3.0f, 0) < 3.5f);
    CHECK(evo_lines_reach(l, &g, mid, line - 80.0f, 0) > EVO_TIP_REACH);
    l->series[0].missing = 1u << 1u; // sem o ponto do meio, a linha se interrompe
    CHECK(evo_lines_reach(l, &g, mid, line + 3.0f, 0) > EVO_TIP_REACH);
    l->series[0].missing = 0;
    l->shown[0] = 0.0f; // desligada na legenda
    CHECK(evo_lines_reach(l, &g, mid, line, 0) > 1e6f);
    arena_destroy(arena);
}

// A tela com o cenário de exemplo: todas as seções, a legenda pelo teclado e a página que rola.
TEST(test_evolucao_screen)
{
    TestApp t;
    test_app_init(&t, 1920, 1040, 1.0f);
    t.local = (App_DateTime) {.year = 2026, .month = 11, .day = 19, .weekday = 4, .hour = 20};
    app_set_screen(t.app, APP_SCREEN_EVOLUCAO);
    test_frame(&t);
    CHECK(!t.app->evolucao.example);
    app_test_evolucao_example(t.app);
    test_frame(&t);
    test_settle(&t, 200); // a entrada das linhas e das barras
    App_Evolucao *e = &t.app->evolucao;
    CHECK(e->example && e->source.week_count > 0 && e->source.score_count == 8);
    CHECK_EQ_INT(e->doc_count, 6);
    CHECK_EQ_INT(evo_stage(&e->source), 0); // o exemplo declara "teoria"
    CHECK_EQ_INT(e->source.plan_count, 4);  // e tem o plano das quatro etapas
    // Os nomes dos eixos do radar quebram pela largura medida (pelos bytes).
    App_DocBuild build = {.app = t.app, .scale = 1.0f};
    Str8 lines[2];
    CHECK_EQ_INT(evo_split(&build, t.app->fonts.regular, 13.0f, S8("Simulados"), 124.0f, lines), 1);
    CHECK_EQ_INT(evo_split(&build, t.app->fonts.regular, 13.0f, S8("Conhecimentos Específicos"),
                           124.0f, lines),
                 2);
    CHECK_STR8(lines[0], S8("Conhecimentos"));
    CHECK_STR8(lines[1], S8("Específicos"));
    // Os desenhos entram no cache (radares, linhas) e não recompõem no quadro seguinte.
    u32 caches = 0;
    for (App_ChartCache *cache = t.app->charts; cache != nullptr; cache = cache->next) {
        caches++;
    }
    CHECK(caches >= 2);
    u64 hash = t.app->charts->hash;
    test_frame(&t);
    CHECK_EQ_INT(t.app->charts->hash, hash);
    // A legenda pelo teclado: o primeiro alvo à direita é o item da primeira matéria no gráfico do
    // acerto; Enter a desliga e o desenho se recompõe sem ela; Enter de novo a liga.
    UI_Id legend = 0;
    for (u32 i = 0; i < t.app->ui->focus_order_count; i++) {
        UI_Id candidate = t.app->ui->focus_order[i];
        if (ui_rect(t.app->ui, candidate).x0 / t.app->scale > 1000) {
            legend = candidate;
            break;
        }
    }
    CHECK(legend != 0);
    ui_focus_set(t.app->ui, legend, true);
    test_key_frame(&t, KEY_ENTER, 0);
    CHECK_EQ_INT(e->charts[APP_EVO_CHART_ACCURACY].hidden, 1);
    test_settle(&t, 200);
    test_key_frame(&t, KEY_ENTER, 0);
    CHECK_EQ_INT(e->charts[APP_EVO_CHART_ACCURACY].hidden, 0);
    test_settle(&t, 200);
    // O calendário pelo teclado: começa em hoje, ← vai à semana anterior.
    t.semantics = true;
    test_frame(&t);
    const UI_AccessNode *grid =
        ui_access_find(t.app->ui, UI_ROLE_IMAGE, S8("Calendário da consistência"));
    CHECK(grid != nullptr);
    if (grid != nullptr) {
        ui_focus_set(t.app->ui, grid->id, true);
        test_frame(&t);
        u32 today_pick = e->heat_pick;
        CHECK(today_pick > 7u);
        test_key_frame(&t, KEY_LEFT, 0);
        CHECK_EQ_INT(e->heat_pick, today_pick - 7u);
    }
    t.semantics = false;
    // A página é comprida: rola até o fim (as observações).
    UI_Scroll scroll = ui_scroll(t.app->ui, t.app->content_id);
    CHECK(scroll.max > 2000.0f);
    ui_scroll_to(t.app->ui, t.app->content_id, scroll.max, ui_motion(0));
    test_frame(&t);
    CHECK(ui_scroll(t.app->ui, t.app->content_id).offset > 0.0f);
    test_app_free(&t);
}

// A escala de tempo dos gráficos: por dia até 6 semanas (só a atividade), por semana até 26 e por
// mês depois; os períodos e os rótulos de cada escala; e o acerto termina no último período com
// ponto (a semana em curso sem 8 questões não estica o eixo), e o mês soma as semanas.
TEST(test_evolucao_escala)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t); // o tema
    App *app = t.app;
    Db_Evolution *e = &app->evolucao.source;
    i64 today = test_day(2026, 11, 26);
    app->today = today;
    e->preparation_first = S8("2026-11-07");
    CHECK(evo_grain(e, today, true) == EVO_GRAIN_DAY);
    CHECK(evo_grain(e, today, false) == EVO_GRAIN_WEEK);
    e->preparation_first = S8("2026-07-01");
    CHECK(evo_grain(e, today, true) == EVO_GRAIN_WEEK);
    e->preparation_first = S8("2026-01-05");
    CHECK(evo_grain(e, today, true) == EVO_GRAIN_MONTH);
    // Os meses de 15/01 a 02/03: três, do dia 1; o 20/02 cai no segundo.
    Evo_Periods *p = PUSH_STRUCT(t.arena, Evo_Periods);
    evo_periods(p, EVO_GRAIN_MONTH, test_day(2026, 1, 15), test_day(2026, 3, 2));
    CHECK_EQ_INT(p->count, 3);
    CHECK_EQ_INT(p->start[1], test_day(2026, 2, 1));
    CHECK_EQ_INT(evo_period_of(p, test_day(2026, 2, 20)), 1);
    CHECK_EQ_INT(evo_period_of(p, test_day(2026, 4, 1)), UINT32_MAX);
    // Os rótulos: o mês e o ano ("em curso" no de hoje); o dia e o dia da semana ("hoje").
    Evo_Lines *l = PUSH_STRUCT(t.arena, Evo_Lines);
    evo_periods(p, EVO_GRAIN_MONTH, test_day(2026, 10, 3), today);
    evo_period_labels(app, p, l, false);
    CHECK_EQ_INT(l->count, 2);
    CHECK_STR8(l->top[0], S8("out"));
    CHECK_STR8(l->bottom[0], S8("2026"));
    CHECK_STR8(l->bottom[1], S8("em curso"));
    CHECK(l->open_last); // o período de hoje é parcial: o trecho até ele vai tracejado
    // Pelas quintas-feiras (o acerto), o mês em curso é o da quinta desta semana: na segunda 30/11,
    // dezembro.
    app->today = test_day(2026, 11, 30);
    evo_periods(p, EVO_GRAIN_MONTH, test_day(2026, 11, 5), test_day(2026, 12, 3));
    evo_period_labels(app, p, l, true);
    CHECK_STR8(l->top[1], S8("dez"));
    CHECK_STR8(l->bottom[1], S8("em curso"));
    CHECK_STR8(l->bottom[0], S8("2026"));
    app->today = today;
    evo_periods(p, EVO_GRAIN_DAY, today - 1, today);
    evo_period_labels(app, p, l, false);
    CHECK_STR8(l->top[0], S8("25/11"));
    CHECK_STR8(l->bottom[0], S8("qua"));
    CHECK_STR8(l->bottom[1], S8("hoje"));
    // O acerto: a semana em curso, com 5 questões, não vira ponto e não estica o eixo.
    e->preparation_first = S8("2026-11-02");
    Db_EvoMateria materia = {.key = S8("x"), .name = S8("Português")};
    Db_EvoWeekPoint weeks[] = {
        {.week = S8("2026-11-09"), .n = 10, .correct = 6, .enough = true},
        {.week = S8("2026-11-16"), .n = 9, .correct = 3, .enough = true},
        {.week = S8("2026-11-23"), .n = 5, .correct = 4},
    };
    e->materias = &materia;
    e->materia_count = 1;
    e->weeks = weeks;
    e->week_count = 3;
    *l = (Evo_Lines) {0};
    CHECK(evo_accuracy_lines(app, EVO_GRAIN_WEEK, l));
    CHECK_EQ_INT(l->count, 2);
    CHECK_STR8(l->top[1], S8("Sem 3"));
    CHECK((l->series[0].missing & 3u) == 0);
    // Por mês, as três semanas somam 24 questões em novembro: um ponto só, com 13 certas.
    *l = (Evo_Lines) {0};
    CHECK(evo_accuracy_lines(app, EVO_GRAIN_MONTH, l));
    CHECK_EQ_INT(l->count, 1);
    CHECK(fabs(l->series[0].values[0] - 100.0 * 13.0 / 24.0) < 1e-9);
    *e = (Db_Evolution) {0};
    test_app_free(&t);
}

// Com o banco de verdade (a semana de teste): o retrato carrega e a tela mostra o que há.
TEST(test_evolucao_real_data)
{
    TestApp t;
    test_crono_init(&t, 1920, 1040);
    // Uma sessão de foco antiga é histórico: não entra no tempo de estudo.
    Str8 error = {0};
    CHECK(db_add_focus_session(t.db, t.arena, S8("2026-11-19 09:00:00"), S8("2026-11-19 09:30:00"),
                               1800, (Str8) {0}, (Str8) {0}, nullptr, &error));
    app_set_screen(t.app, APP_SCREEN_EVOLUCAO);
    test_frame(&t);
    App_Evolucao *e = &t.app->evolucao;
    CHECK(!e->example && e->loaded && e->error.len == 0);
    CHECK_EQ_INT(e->source.coverage.topics, t.app->cargo.leaf_count);
    CHECK_EQ_INT(e->source.time.seconds, 0);
    CHECK(e->source.day_count >= 1);                      // desde o primeiro dia da preparação
    CHECK_EQ_INT(evo_stage(&e->source), EVO_STAGE_COUNT); // nenhuma etapa declarada
    CHECK_EQ_INT(e->source.period_days, 0);               // a preparação inteira
    CHECK_EQ_INT(e->source.totals.simulados, 0);
    test_app_free(&t);
}

TEST(test_chart_empty_kinds)
{
    TestApp t;
    test_app_init_ex(&t, 800, 400, 1.0f, false);
    TestChartView data = {0};
    for (u32 kind = APP_CHART_BARS; kind <= APP_CHART_HBARS; kind++) {
        for (u32 state = 0; state < 4; state++) {
            data.chart = (App_Chart) {.kind = (App_ChartKind) kind,
                                      .dashboard = true,
                                      .label_count = state == 0 ? 0 : 3,
                                      .series_count = state == 1 ? 0 : 1};
            if (state == 3 && kind != APP_CHART_PIE && kind != APP_CHART_DONUT)
                continue;
            for (u32 i = 0; i < 3; i++) {
                data.chart.labels[i] = S8("Categoria");
                data.chart.series[0].values[i] = state == 3 ? 0 : 50;
            }
            if (state == 2)
                data.chart.series[0].missing = UINT64_MAX;
            test_widget_frame(&t, test_chart_view_build, &data);
            App_DocBox *box = t.app->charts->doc.layout.root;
            CHECK(box != nullptr && box->op_count > 0);
            for (u32 i = 0; i < box->op_count; i++)
                CHECK_EQ_INT(box->ops[i].kind, APP_DOC_OP_GLYPHS);
        }
    }
    test_app_free(&t);
}
