// test_tutorial.inc — os tutoriais (src/app/app_tutorial.c), incluído por test_app.c: o da primeira
// abertura (as boas-vindas, os módulos e as Configurações, sem esperar o agente), o de um módulo
// pela bússola, o pedido de edital de exemplo, as marcas de visto e o app fechado no meio. O
// exemplo embutido fica só em memória: nada dele chega ao banco de verdade.

// Um app sobre um banco vazio, num arquivo (a primeira abertura de quem acabou de instalar), numa
// janela de `width` × `height` px, e a conexão de outro processo (a CLI do agente, que grava por
// fora): devolvida.
static Db *test_tutorial_init_at(TestApp *t, const char *name, i32 width, i32 height)
{
    test_app_init_ex(t, width, height, 1.0f, false);
    Str8 dir = test_nucleo_dir(t->arena, name);
    test_nucleo_rmtree(t->arena, dir);
    Str8 error = {0};
    test_ok(file_make_dirs(t->arena, dir, &error), error);
    Str8 path = str8_fmt(t->arena, "%.*s/banco.db", (int) dir.len, (const char *) dir.data);
    t->db = db_open(t->arena, path, &error);
    Db *agent =
        db_open_with(t->arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(t->db != nullptr && agent != nullptr);
    test_app_restart(t);
    return agent;
}

static Db *test_tutorial_init(TestApp *t, const char *name)
{
    return test_tutorial_init_at(t, name, 1920, 1040);
}

// → até a parada seguinte: a demonstração do cursor não se pula, então o tempo corre (quadros de
// 50 ms) até ela terminar e a parada mudar.
static void test_tour_next(TestApp *t)
{
    u32 from = t->app->tour.step;
    test_key_frame(t, KEY_RIGHT, 0);
    for (u32 i = 0; i < 200 && t->app->tour.step == from && t->app->tour.active; i++) {
        t->time_us += 50000u;
        test_frame(t);
    }
}

// O tempo corre (quadros de 50 ms) até a parada mudar sozinha, no máximo `limit_us`.
static void test_tour_wait(TestApp *t, u64 limit_us)
{
    u32 from = t->app->tour.step;
    for (u64 spent = 0; spent < limit_us && t->app->tour.step == from; spent += 50000u) {
        t->time_us += 50000u;
        test_frame(t);
    }
}

// A primeira parada do tutorial `chapter` que destaca `anchor`, e a posição dela nele (o passo de
// app_tutorial_start).
static u32 test_tour_find(u32 chapter, App_Anchor anchor, u32 *at)
{
    u16 order[APP_TOUR_STEP_COUNT];
    u32 count = app_tour_sequence(chapter, order);
    for (u32 k = 0; k < count; k++) {
        if (APP_TOUR_STEPS[order[k]].anchor == anchor) {
            if (at != nullptr) {
                *at = k;
            }
            return order[k];
        }
    }
    ASSERT(false && "parada sem a âncora");
    return 0;
}

// Os quadros até a camada sumir depois do fim.
static void test_tour_gone(TestApp *t)
{
    for (u32 i = 0; i < 40 && t->app->tour.active; i++) {
        t->time_us += 50000u;
        test_frame(t);
    }
}

TEST(test_tutorial_first_run)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-inicio");
    App *app = t.app;
    test_frame(&t);
    CHECK(!app_tutorial_seen(app));
    CHECK(!app->has_cargo);
    CHECK(app_tutorial_start(app, APP_TOUR_INICIO, 0));
    CHECK(!app_tutorial_start(app, APP_TOUR_INICIO, 0)); // já em curso
    test_frame(&t);
    test_frame(&t);
    // As boas-vindas sobre o exemplo, com o hoje dele; o banco de verdade fica intacto.
    CHECK(app->tour.active && app->tour.on_demo);
    CHECK(app->db != t.db);
    CHECK(app->has_cargo);
    CHECK_EQ_INT(app->local.year, 2027);
    CHECK_EQ_INT(app->local.month, 3);
    CHECK_EQ_INT(app->local.day, 17);
    // O da primeira abertura não se pula: Esc não faz nada.
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK(app->tour.active);
    CHECK_EQ_INT(app->tour.step, 0);
    // Logo depois das boas-vindas, onde baixar o agente: as três marcas e o site oficial de cada
    // um, que o botão abre no navegador.
    test_tour_next(&t);
    test_frame(&t);
    CHECK_EQ_INT(APP_TOUR_STEPS[app->tour.step].kind, APP_TOUR_AGENTS);
    t.semantics = true;
    test_frame(&t);
    const char *const sites[][2] = {
        {"Abrir o site oficial do Claude Code", "https://claude.com/product/claude-code"},
        {"Abrir o site oficial do Codex", "https://learn.chatgpt.com/docs/codex/cli"},
        {"Abrir o site oficial do Gemini CLI", "https://geminicli.com"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(sites); i++) {
        const UI_AccessNode *site = test_semantic_find(&t, UI_ROLE_BUTTON, sites[i][0]);
        CHECK(site != nullptr);
        if (site != nullptr) {
            test_click_id(&t, site->id);
            CHECK_STR8(t.output.open.target, str8_cstr(sites[i][1]));
            test_frame(&t);
        }
    }
    CHECK(app->tour.active);
    t.semantics = false;
    // Os módulos e, depois, as Configurações.
    test_tour_next(&t);
    CHECK_EQ_INT(app->tour.step, test_tour_find(APP_TOUR_INICIO, APP_ANCHOR_MENU, nullptr));
    test_tour_next(&t);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CONFIGURACOES);
    // O agente: a parada que ensina a conectar (o agente e como conectar numa só) mostra o painel
    // sem ele; a seguinte, com ele registrado (o exemplo; nada vai ao banco de verdade).
    u32 agent_step = test_tour_find(APP_TOUR_INICIO, APP_ANCHOR_CONFIG_AGENT, nullptr);
    while (app->tour.step < agent_step) {
        test_tour_next(&t);
    }
    test_frame(&t);
    test_frame(&t);
    CHECK(APP_TOUR_STEPS[app->tour.step].emphasis);
    CHECK(!app->assistant.agent.present);
    // O cursor clica em Copiar, e vem a cena do terminal: o agente de exemplo ainda desvinculado
    // (a cena mostra o registro acontecendo); depois dela, o painel com ele registrado.
    test_tour_next(&t);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(APP_TOUR_STEPS[app->tour.step].kind, APP_TOUR_SCENE);
    CHECK(!app->assistant.agent.present);
    test_tour_next(&t);
    test_frame(&t);
    test_frame(&t);
    CHECK(app->assistant.agent.present);
    // Até o fim, sem esperar nada: o cartão do fim já no banco de verdade, sem agente nem pedido.
    for (u32 i = 0;
         i < 40 && app->tour.active && APP_TOUR_STEPS[app->tour.step].part == APP_TOUR_SHOW; i++) {
        test_tour_next(&t);
    }
    test_frame(&t);
    test_frame(&t);
    CHECK(app->tour.active);
    CHECK(!app->tour.on_demo);
    CHECK(app->db == t.db);
    CHECK(!app->has_cargo);
    CHECK(!app->assistant.agent.present);
    CHECK_EQ_INT(app->configuracoes.request_count, 0);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CONFIGURACOES);
    // As teclas das telas atrás não respondem (Ctrl+1 iria ao Cronograma).
    test_key_frame(&t, KEY_DIGIT_1, MOD_CTRL);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CONFIGURACOES);
    // O Tab anda pelos controles do cartão (o tutorial o engolia): o foco vai a um deles, e o
    // cartão continua.
    test_key_frame(&t, KEY_TAB, 0);
    test_frame(&t);
    CHECK(ui_focus_id(app->ui) != 0);
    CHECK(app->tour.active && !app->tour.leaving);
    ui_focus_set(app->ui, 0, false); // o Enter de baixo é o do teclado sem foco num controle

    // O fim: a marca no banco de verdade (a dele e a das Configurações, que vieram nele).
    test_key_frame(&t, KEY_ENTER, 0);
    CHECK(app->tour.leaving);
    test_tour_gone(&t);
    CHECK(!app->tour.active);
    CHECK(app->tour.demo == nullptr);
    CHECK(app_tutorial_seen(app));
    Str8 value = {0};
    Str8 error = {0};
    CHECK(db_get_setting(t.db, t.arena, S8("tutorial_visto.configuracoes"), &value, &error) &&
          value.len > 0);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CONFIGURACOES);
    // Sem bússola em Configurações (fora do tour completo); no Cronograma, a do tour completo.
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_CHAPTER_COUNT);
    test_key_frame(&t, KEY_DIGIT_1, MOD_CTRL);
    test_frame(&t);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CRONOGRAMA);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_COMPLETO);
    test_nucleo_free(&t, agent, "tutorial-inicio");
}

// ---- A cena do terminal -------------------------------------------------------------------------

// A parada da cena do terminal no tutorial `chapter` e a posição dela nele (o passo de
// app_tutorial_start).
static u32 test_tour_scene(u32 chapter, u32 *at)
{
    u16 order[APP_TOUR_STEP_COUNT];
    u32 count = app_tour_sequence(chapter, order);
    for (u32 k = 0; k < count; k++) {
        if (APP_TOUR_STEPS[order[k]].kind == APP_TOUR_SCENE) {
            *at = k;
            return order[k];
        }
    }
    ASSERT(false && "tutorial sem a cena do terminal");
    return 0;
}

// O quadro no tempo `ms` da cena (o relógio do teste pula até lá) e o seguinte (o painel se mede).
static void test_scene_at(TestApp *t, u32 ms)
{
    t->time_us = t->app->tour.scene_at_us + (u64) ms * 1000u;
    test_frame(t);
    test_frame(t);
}

// `inner` inteiro dentro de `outer` (px, com meio pixel de folga).
static bool test_rect_inside(Rect inner, Rect outer)
{
    return inner.x0 >= outer.x0 - 0.5f && inner.y0 >= outer.y0 - 0.5f &&
           inner.x1 <= outer.x1 + 0.5f && inner.y1 <= outer.y1 + 0.5f;
}

// A cena cabe na janela: o terminal e o painel inteiros nela, sem se cobrirem nem descerem até o
// trilho, e os botões dentro do painel.
static void test_scene_fits(TestApp *t)
{
    App *app = t->app;
    Rect term = ui_rect(app->ui, tour_scene_term_id());
    Rect panel = ui_rect(app->ui, tour_scene_panel_id());
    Rect window = {0.0f, 0.0f, (f32) t->target.width, (f32) t->target.height};
    CHECK(!rect_is_empty(term) && !rect_is_empty(panel));
    CHECK(test_rect_inside(term, window));
    CHECK(test_rect_inside(panel, window));
    CHECK(rect_is_empty(rect_intersect(term, panel)));
    f32 dock = tour_dock_rect(app, app_tour_step(app->tour.step), false).y0 * app->scale;
    if (term.y1 > dock || panel.y1 > dock) {
        fprintf(stderr, "cena %dx%d, %u ms: terminal %.1f-%.1f, painel %.1f-%.1f, trilho %.1f\n",
                t->target.width, t->target.height, tour_scene_ms(app), (f64) term.y0, (f64) term.y1,
                (f64) panel.y0, (f64) panel.y1, (f64) dock);
    }
    CHECK(term.y1 <= dock && panel.y1 <= dock);
    // As teclas, quando aparecem, também (a metade de baixo delas passa da borda do terminal).
    Rect keys = ui_rect(app->ui, tour_scene_keys_id());
    if (!rect_is_empty(keys)) {
        CHECK(test_rect_inside(keys, window) && keys.y1 <= dock);
        CHECK(rect_is_empty(rect_intersect(keys, panel)));
    }
    const char *buttons[] = {"Voltar", "Rever", "Entendi"};
    for (u32 i = 0; i < ARRAY_COUNT(buttons); i++) {
        const UI_AccessNode *node = test_semantic_find(t, UI_ROLE_BUTTON, buttons[i]);
        CHECK(node != nullptr && test_rect_inside(ui_rect(app->ui, node->id), panel));
    }
}

// A cena do terminal: o terminal e o painel cabem sem se cobrirem; os quatro passos andam com o
// tempo da cena, do shell ao Claude Code e ao fim; sem movimento, o app acorda só nos momentos em
// que ela muda; o "Rever" recomeça; o Voltar leva à parada de conectar, de onde o cursor traz a
// cena de novo; depois dela, o agente aparece, e o Voltar de lá volta a ela. Numa janela estreita,
// o painel fica embaixo, só com o passo atual.
TEST(test_tutorial_terminal_scene)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-terminal");
    App *app = t.app;
    t.semantics = true;
    test_frame(&t);
    u32 at = 0;
    u32 scene = test_tour_scene(APP_TOUR_INICIO, &at);
    CHECK_EQ_INT(app_tour_count_in(APP_TOUR_INICIO, scene, nullptr), 14);
    CHECK(app_tutorial_start(app, APP_TOUR_INICIO, at));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(app->tour.step, scene);
    CHECK(!app->assistant.agent.present); // a cena mostra o registro: o exemplo ainda sem ele
    // O começo: o shell, e o primeiro passo.
    test_scene_at(&t, 0);
    CHECK_EQ_INT(tour_scene_step(tour_scene_ms(app)), 0);
    const UI_AccessNode *term =
        test_semantic_find(&t, UI_ROLE_IMAGE, "O Claude Code no terminal (simulação)");
    ASSERT(term != nullptr);
    CHECK(test_contains(term->description, TERM_WINDOWS ? S8("PS C:") : S8("voce@computador")));
    test_scene_fits(&t);
    // O Claude Code aberto: o cabeçalho dele. Sem movimento (o padrão dos testes), o app acorda no
    // próximo momento da cena, não a cada quadro.
    test_scene_at(&t, SCENE_CLAUDE + 10u);
    term = test_semantic_find(&t, UI_ROLE_IMAGE, "O Claude Code no terminal (simulação)");
    ASSERT(term != nullptr);
    CHECK(test_contains(term->description, S8("Sonnet 5.5")));
    u64 next = app->tour.scene_at_us + (u64) tour_scene_next_ms(SCENE_CLAUDE + 10u) * 1000u;
    CHECK(!t.output.animating);
    CHECK(t.output.wake_at_us > 0 && t.output.wake_at_us <= next);
    // Os passos andam: a colagem, a licença, a resposta e, no fim, todos feitos.
    test_scene_at(&t, SCENE_PASTE_STEP + 10u);
    CHECK_EQ_INT(tour_scene_step(tour_scene_ms(app)), 1);
    test_scene_at(&t, SCENE_ASK + 200u);
    CHECK_EQ_INT(tour_scene_step(tour_scene_ms(app)), 2);
    test_scene_fits(&t);
    test_scene_at(&t, SCENE_DOWN_KEY + 300u); // a seta, com o que ela faz ao lado
    CHECK(!rect_is_empty(ui_rect(app->ui, tour_scene_keys_id())));
    CHECK(test_semantic_find(&t, UI_ROLE_TEXT, "escolhe a opção 2") != nullptr);
    test_scene_fits(&t);
    test_scene_at(&t, SCENE_DONE + 10u);
    CHECK_EQ_INT(tour_scene_step(tour_scene_ms(app)), 3);
    test_scene_at(&t, SCENE_END + 10u);
    CHECK_EQ_INT(tour_scene_step(tour_scene_ms(app)), SCENE_STEP_COUNT);
    test_scene_fits(&t);
    // O "Rever" recomeça do shell, na mesma parada.
    const UI_AccessNode *replay = test_semantic_find(&t, UI_ROLE_BUTTON, "Rever");
    ASSERT(replay != nullptr);
    test_click_id(&t, replay->id);
    test_frame(&t);
    CHECK_EQ_INT(app->tour.step, scene);
    CHECK(tour_scene_ms(app) < SCENE_TYPE);
    // O Voltar: a parada de conectar; o "Copiar as instruções" dela traz a cena de novo.
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(APP_TOUR_STEPS[app->tour.step].anchor, APP_ANCHOR_CONFIG_AGENT);
    test_tour_next(&t);
    CHECK_EQ_INT(app->tour.step, scene);
    CHECK(tour_scene_ms(app) < SCENE_TYPE);
    // Depois dela, o painel com o agente; e o Voltar de lá volta à cena.
    test_tour_next(&t);
    test_frame(&t);
    test_frame(&t);
    CHECK(app->assistant.agent.present);
    test_key_frame(&t, KEY_LEFT, 0);
    CHECK_EQ_INT(app->tour.step, scene);
    test_nucleo_free(&t, agent, "tutorial-terminal");

    // A menor janela do app (760 × 520): o terminal em cima e o passo atual embaixo.
    agent = test_tutorial_init_at(&t, "tutorial-terminal-estreita", 760, 520);
    app = t.app;
    t.semantics = true;
    test_frame(&t);
    CHECK(app_tutorial_start(app, APP_TOUR_INICIO, at));
    test_frame(&t);
    test_frame(&t);
    test_scene_at(&t, SCENE_DOWN_KEY + 300u);
    test_scene_fits(&t);
    Rect term_rect = ui_rect(app->ui, tour_scene_term_id());
    Rect panel_rect = ui_rect(app->ui, tour_scene_panel_id());
    CHECK(panel_rect.y0 >= term_rect.y1);
    CHECK(test_semantic_find(&t, UI_ROLE_TEXT, "Passo 3 de 4") != nullptr);
    CHECK(!rect_is_empty(ui_rect(app->ui, tour_scene_keys_id())));
    test_nucleo_free(&t, agent, "tutorial-terminal-estreita");
}

// O terminal tem as linhas que a cena pede: em nenhum momento o conteúdo passa de TOUR_TERM_ROWS
// (a altura que ele pede mostra tudo sem rolar, numa janela alta), e os passos só andam para a
// frente.
TEST(test_tutorial_terminal_rows)
{
    TestApp t;
    test_app_init_ex(&t, 1920, 1040, 1.0f, false);
    test_frame(&t);
    Tour_Term tm = {.app = t.app};
    u32 most = 0;
    u32 step = 0;
    for (u32 ms = 0; ms <= SCENE_END + 500u; ms += 25u) {
        tm.ms = ms;
        term_content(&tm);
        most = MAX(most, tm.row);
        u32 now = tour_scene_step(ms);
        CHECK(now >= step);
        step = now;
        f32 progress = tour_scene_progress(MIN(now, SCENE_STEP_COUNT - 1u), ms);
        CHECK(progress >= 0.0f && progress <= 1.0f);
    }
    CHECK_EQ_INT(most, TOUR_TERM_ROWS);
    CHECK_EQ_INT(step, SCENE_STEP_COUNT);
    test_app_free(&t);
}

// A bússola chama atenção só no começo da visita (APP_ATTENTION_US) e com a janela em foco: depois,
// o app parado não desenha mais por ela. A volta do foco a reanima.
TEST(test_tutorial_beacon_settles)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-bussola");
    App *app = t.app;
    Str8 error = {0};
    test_ok(db_set_setting(t.db, t.arena, S8("tutorial_visto"), S8("2026-11-27 10:00:00"), &error),
            error);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_COMPLETO);
    u64 cycle = 8000000u; // TOUR_BEACON_CYCLE_US
    // Com "reduzir movimento" (o padrão dos testes), passada a dica da primeira visita, nada anda.
    t.time_us += 7000000u;
    test_frame(&t);
    (void) test_settle(&t, 600);
    CHECK(!t.output.animating);
    CHECK(t.output.wake_at_us == 0 || t.output.wake_at_us > t.time_us + 10u * cycle);
    app_set_reduce_motion(app, false);
    t.time_us += 1000000u;
    test_frame(&t);
    CHECK(t.output.animating ||
          (t.output.wake_at_us != 0 && t.output.wake_at_us <= t.time_us + cycle));
    // Passado o começo da visita: nem quadros nem despertar por ela.
    t.time_us += APP_ATTENTION_US;
    test_frame(&t);
    (void) test_settle(&t, 600);
    CHECK(!t.output.animating);
    CHECK(t.output.wake_at_us == 0 || t.output.wake_at_us > t.time_us + 10u * cycle);
    // A janela sai e volta: a bússola anda de novo.
    t.away = true;
    test_frame(&t);
    t.away = false;
    test_frame(&t);
    CHECK(t.output.animating ||
          (t.output.wake_at_us != 0 && t.output.wake_at_us <= t.time_us + cycle));
    test_nucleo_free(&t, agent, "tutorial-bussola");
}

// O tutorial de um módulo, pelo painel: começa sobre o exemplo, mostra o bloco, a questão e a
// discursiva, e no fim volta à tela de antes, com a marca de visto. A bússola (a do tour completo)
// fica; deixado no meio (Esc), ele some até o app fechar, e "Ignorar" o tira de vez. A roda numa
// parada com o destaque mais alto que a janela: a página rola dentro dele, do topo dele no alto ao
// fim dele embaixo, e não sai disso; a parada fica.
TEST(test_tutorial_tall_highlight)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 400, 1.0f, false);
    Str8 dir = test_nucleo_dir(t.arena, "tutorial-roda");
    test_nucleo_rmtree(t.arena, dir);
    Str8 error = {0};
    test_ok(file_make_dirs(t.arena, dir, &error), error);
    Str8 path = str8_fmt(t.arena, "%.*s/banco.db", (int) dir.len, (const char *) dir.data);
    t.db = db_open(t.arena, path, &error);
    Db *agent =
        db_open_with(t.arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(t.db != nullptr && agent != nullptr);
    test_app_restart(&t);
    App *app = t.app;
    test_ok(db_set_setting(t.db, t.arena, S8("tutorial_visto"), S8("2026-11-27 10:00:00"), &error),
            error);
    test_frame(&t);
    app->tour.beacons.start = APP_TOUR_EDITAL + 1u;
    test_frame(&t);
    test_frame(&t);
    u32 card = test_tour_find(APP_TOUR_EDITAL, APP_ANCHOR_EDITAL, nullptr);
    while (app->tour.active && app->tour.step < card) {
        test_tour_next(&t);
    }
    CHECK_EQ_INT(app->tour.step, card);
    for (u32 i = 0; i < 20; i++) { // a parada traz o cartão para cima
        t.time_us += 50000u;
        test_frame(&t);
    }
    Tour_ScrollFrame f = {0};
    ASSERT(tour_scroll_frame(app, app_tour_step(app->tour.step), &f));
    CHECK(rect_height(f.target) > f.floor - f.top); // o cartão aberto não cabe
    f32 before = f.scroll.offset;
    // Uma linha da roda para baixo: a página desce.
    test_push(&t, (InputEvent) {
                      .kind = INPUT_EVENT_MOUSE_WHEEL, .position = {640, 240}, .wheel = {0, -1}});
    for (u32 i = 0; i < 10; i++) {
        t.time_us += 50000u;
        test_frame(&t);
    }
    ASSERT(tour_scroll_frame(app, app_tour_step(app->tour.step), &f));
    CHECK(f.scroll.offset > before);
    // Muitas: para com o fim do cartão embaixo, não passa dele.
    for (u32 i = 0; i < 30; i++) {
        test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                    .position = {640, 240},
                                    .wheel = {0, -1}});
        t.time_us += 50000u;
        test_frame(&t);
    }
    for (u32 i = 0; i < 10; i++) {
        t.time_us += 50000u;
        test_frame(&t);
    }
    ASSERT(tour_scroll_frame(app, app_tour_step(app->tour.step), &f));
    CHECK(fabsf(f.target.y1 - f.floor) < 1.5f);
    // E de volta: para com o topo do cartão no alto.
    for (u32 i = 0; i < 30; i++) {
        test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                    .position = {640, 240},
                                    .wheel = {0, 1}});
        t.time_us += 50000u;
        test_frame(&t);
    }
    for (u32 i = 0; i < 10; i++) {
        t.time_us += 50000u;
        test_frame(&t);
    }
    ASSERT(tour_scroll_frame(app, app_tour_step(app->tour.step), &f));
    CHECK(fabsf(f.target.y0 - f.top) < 1.5f);
    CHECK(app->tour.active && app->tour.step == card);
    test_nucleo_free(&t, agent, "tutorial-roda");
}

// O tutorial devolve o lugar de onde a pessoa saiu: a nota que estava aberta em Notas volta aberta,
// pela chave, depois do banco de verdade relido.
TEST(test_tutorial_returns_place)
{
    TestApp t;
    test_notes_init(&t, 1600, 1000);
    App *app = t.app;
    Str8 error = {0};
    test_ok(db_set_setting(t.db, t.arena, S8("tutorial_visto"), S8("2026-11-27 10:00:00"), &error),
            error);
    app->state.note = notes_slot(app, S8("rl-regra")); // o estado que app_open_note deixa
    test_frame(&t);
    test_frame(&t);
    ASSERT(app->state.note >= 0 && app->notes.open == app->state.note);
    CHECK_STR8(app->notes.note.summary.key, S8("rl-regra"));
    app->tour.beacons.start = APP_TOUR_NOTAS + 1u;
    test_frame(&t);
    test_frame(&t);
    CHECK(app->tour.active && app->tour.on_demo);
    // Sair do tutorial (Esc) no meio: a camada some, o banco de verdade volta, e a nota também.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_tour_gone(&t);
    CHECK(!app->tour.active);
    for (u32 i = 0; i < 4; i++) {
        test_frame(&t);
    }
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_NOTAS);
    CHECK(app->state.note >= 0 && app->notes.open == app->state.note);
    CHECK_STR8(app->notes.note.summary.key, S8("rl-regra"));
    test_app_free(&t);
}

TEST(test_tutorial_chapter)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-capitulo");
    App *app = t.app;
    Str8 error = {0};
    test_ok(db_set_setting(t.db, t.arena, S8("tutorial_visto"), S8("2026-11-27 10:00:00"), &error),
            error);
    test_frame(&t);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CRONOGRAMA);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_COMPLETO);
    // O botão do Cronograma no painel Tutoriais.
    app->tour.beacons.start = APP_TOUR_CRONOGRAMA + 1u;
    test_frame(&t);
    test_frame(&t);
    CHECK(app->tour.active && app->tour.on_demo);
    CHECK_EQ_INT(app->tour.chapter, APP_TOUR_CRONOGRAMA);
    CHECK_EQ_INT(app->tour.step,
                 test_tour_find(APP_TOUR_CRONOGRAMA, APP_ANCHOR_CRONO_WEEK, nullptr));
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_CHAPTER_COUNT); // no tutorial, sem ela
    // Um bloco por dentro: o passeio abre o primeiro bloco do dia.
    u32 block = test_tour_find(APP_TOUR_CRONOGRAMA, APP_ANCHOR_CRONO_BLOCK, nullptr);
    while (app->tour.step < block) {
        test_tour_next(&t);
    }
    test_frame(&t);
    const Db_CronoDay *day = app_crono_day(app, app->crono_day);
    CHECK(day != nullptr && day->block_count > 0);
    CHECK(day != nullptr && crono_is_open(app, app->crono_day, &day->blocks[0]));
    // A demonstração não se pula: no bloco com o material por estudar, o "Entendi" espera o
    // cursor marcar o material.
    u32 materials = test_tour_find(APP_TOUR_CRONOGRAMA, APP_ANCHOR_CRONO_MATERIALS, nullptr);
    while (app->tour.step < materials) {
        test_tour_next(&t);
    }
    test_key_frame(&t, KEY_RIGHT, 0);
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK_EQ_INT(app->tour.step, materials);
    test_tour_wait(&t, 6000000u);
    CHECK(app->tour.step > materials);
    // A questão: o cursor clica na bateria, que abre no resolvedor; voltando, ela fecha.
    test_tour_next(&t);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_QUESTOES);
    CHECK_EQ_INT((i64) app->quest.view, APP_QUEST_SOLVE);
    test_key_frame(&t, KEY_LEFT, 0);
    test_frame(&t);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CRONOGRAMA);
    CHECK_EQ_INT((i64) app->quest.view, APP_QUEST_HOME);
    // A discursiva corrigida, aberta pelo cursor (o resultado do simulado é do tutorial de
    // Simulados: o do Cronograma ensina o dia).
    u32 grade = test_tour_find(APP_TOUR_CRONOGRAMA, APP_ANCHOR_DISC_GRADE, nullptr);
    bool graded = false;
    for (u32 i = 0; i < 40 && app->tour.active && app->tour.step < grade; i++) {
        test_tour_next(&t);
        test_frame(&t);
        if (app->tour.step == grade) {
            test_frame(&t);
            test_frame(&t);
            graded = app->quest.view == APP_QUEST_DISC;
        }
    }
    CHECK(graded);
    u16 order[APP_TOUR_STEP_COUNT];
    u32 steps = app_tour_sequence(APP_TOUR_CRONOGRAMA, order);
    CHECK(steps <= 13u);
    for (u32 k = 0; k < steps; k++) {
        CHECK(APP_TOUR_STEPS[order[k]].anchor != APP_ANCHOR_SIM_RESULT);
    }
    // Até o fim: o banco de verdade volta, a tela também, e a marca de visto fica.
    for (u32 i = 0; i < 20 && app->tour.active && !app->tour.leaving; i++) {
        test_tour_next(&t);
    }
    test_tour_gone(&t);
    CHECK(!app->tour.active);
    CHECK(app->db == t.db);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CRONOGRAMA);
    CHECK_EQ_INT((i64) app->quest.view, APP_QUEST_HOME);
    Str8 value = {0};
    CHECK(db_get_setting(t.db, t.arena, S8("tutorial_visto.cronograma"), &value, &error) &&
          value.len > 0);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_COMPLETO);
    // O tour completo deixado no meio: a bússola some até o app fechar, sem a marca de visto.
    CHECK(app_tutorial_start(app, APP_TOUR_COMPLETO, 0));
    test_frame(&t);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_tour_gone(&t);
    CHECK(!app->tour.active);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_CHAPTER_COUNT);
    value = (Str8) {0};
    CHECK(!db_get_setting(t.db, t.arena, S8("tutorial_visto.completo"), &value, &error) ||
          value.len == 0);
    // Na próxima abertura ela volta; o "Ignorar" a tira de vez.
    test_app_restart(&t);
    app = t.app;
    test_frame(&t);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_COMPLETO);
    app_tour_mark_seen(app, APP_TOUR_COMPLETO, true);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_CHAPTER_COUNT);
    CHECK(db_get_setting(t.db, t.arena, S8("tutorial_visto.completo"), &value, &error) &&
          str8_equal(value, S8("ignorado")));
    test_app_restart(&t);
    app = t.app;
    test_frame(&t);
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_CHAPTER_COUNT);
    test_nucleo_free(&t, agent, "tutorial-capitulo");
}

// O tour completo, do começo ao fim: os módulos na ordem do menu, sem as Configurações, cada parada
// uma vez só; o cursor marca um tópico do Edital, favorita uma nota, abre o Cadastrar material e
// o cartão de um simulado; no fim, o banco de verdade, a tela de antes e a marca de visto.
TEST(test_tutorial_complete_tour)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-completo");
    App *app = t.app;
    test_frame(&t);
    // A ordem: o Cronograma primeiro; o resolver logo depois da bateria do bloco; o acervo de
    // Questões depois do Cronograma; nenhuma parada repetida nem das Configurações.
    u16 order[APP_TOUR_STEP_COUNT];
    u32 count = app_tour_sequence(APP_TOUR_COMPLETO, order);
    CHECK(count > 40);
    CHECK_EQ_INT(order[0], test_tour_find(APP_TOUR_CRONOGRAMA, APP_ANCHOR_CRONO_WEEK, nullptr));
    u32 at_questions = 0;
    u32 at_acervo = 0;
    u32 at_evolution = 0;
    (void) test_tour_find(APP_TOUR_COMPLETO, APP_ANCHOR_CRONO_QUESTIONS, &at_questions);
    (void) test_tour_find(APP_TOUR_COMPLETO, APP_ANCHOR_QUESTOES, &at_acervo);
    (void) test_tour_find(APP_TOUR_COMPLETO, APP_ANCHOR_EVOLUCAO, &at_evolution);
    u32 solve = 0;
    for (u32 k = 0; k < count; k++) {
        solve = APP_TOUR_STEPS[order[k]].action == APP_TOUR_DO_BATTERY && solve == 0 ? k : solve;
        CHECK(APP_TOUR_STEPS[order[k]].screen != APP_SCREEN_CONFIGURACOES);
        for (u32 j = 0; j < k; j++) {
            CHECK(order[j] != order[k]);
        }
    }
    CHECK_EQ_INT(solve, at_questions + 1u);
    CHECK(at_acervo > solve && at_evolution > at_acervo);
    // O passeio inteiro, pelo "Mostrar" da bússola. O banco de verdade guarda só as marcas de
    // visto: o que o cursor favorita e responde fica no exemplo.
    const char *content = "SELECT count(*) || '|' || coalesce(max(id), 0) FROM mudanca "
                          "WHERE dominio <> 'configuracao'";
    Str8 real_before = test_query(&t, content);
    app_tour_seen_load(app);
    app->tour.beacons.seen |= 1u << APP_TOUR_INICIO; // o da primeira abertura já visto
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_COMPLETO);
    app->tour.beacons.start = APP_TOUR_COMPLETO + 1u;
    test_frame(&t);
    test_frame(&t);
    CHECK(app->tour.active && app->tour.chapter == APP_TOUR_COMPLETO);
    bool favorite = false;
    bool popup = false;
    bool card = false;
    bool end = false;
    for (u32 i = 0; i < count + 5u && app->tour.active && !app->tour.leaving; i++) {
        test_tour_next(&t);
        test_frame(&t);
        test_frame(&t);
        favorite = favorite || app->notes.note.summary.favorite_at.len > 0;
        popup = popup || app->mat.popup.modal.open;
        card = card || app->sim.open_card_len > 0;
        end = end || app->quest.view == APP_QUEST_END;
    }
    test_tour_gone(&t);
    CHECK(!app->tour.active);
    CHECK(favorite);
    CHECK(popup);
    CHECK(card);
    CHECK(end);
    CHECK(app->db == t.db);
    CHECK_STR8(test_query(&t, content), real_before);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CRONOGRAMA);
    Str8 value = {0};
    Str8 error = {0};
    CHECK(db_get_setting(t.db, t.arena, S8("tutorial_visto.completo"), &value, &error) &&
          value.len > 0 && !str8_equal(value, S8("ignorado")));
    // Os módulos que ele percorreu também ficam vistos; as Configurações, não.
    CHECK(db_get_setting(t.db, t.arena, S8("tutorial_visto.cronograma"), &value, &error) &&
          value.len > 0);
    CHECK(db_get_setting(t.db, t.arena, S8("tutorial_visto.evolucao"), &value, &error) &&
          value.len > 0);
    CHECK(!(db_get_setting(t.db, t.arena, S8("tutorial_visto.configuracoes"), &value, &error) &&
            value.len > 0));
    CHECK_EQ_INT(app_tour_beacon_chapter(app), APP_TOUR_CHAPTER_COUNT);
    test_nucleo_free(&t, agent, "tutorial-completo");
}

// O pedido de edital nas Configurações: o cursor abre a escolha, marca o pré-edital, escreve no
// formulário, envia, e o pedido fica na fila do exemplo (nunca na do banco de verdade); depois, o
// pedido de análise pronto no assistente.
TEST(test_tutorial_edital_request)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-edital");
    App *app = t.app;
    test_frame(&t);
    u32 at = 0;
    u32 editais = test_tour_find(APP_TOUR_CONFIGURACOES, APP_ANCHOR_CONFIG_EDITAIS, &at);
    CHECK(app_tutorial_start(app, APP_TOUR_CONFIGURACOES, at));
    for (u32 i = 0; i < 4; i++) {
        test_frame(&t);
    }
    CHECK_EQ_INT(app->tour.step, editais);
    CHECK_EQ_INT((i64) app->state.screen, APP_SCREEN_CONFIGURACOES);
    App_Configuracoes *c = &app->configuracoes;
    // O "Entendi" solta o cursor, que clica em Adicionar edital: a escolha abre.
    test_key_frame(&t, KEY_RIGHT, 0);
    CHECK_EQ_INT(app->tour.step, editais);
    test_tour_wait(&t, 4000000u);
    CHECK_EQ_INT(app->tour.step,
                 test_tour_find(APP_TOUR_CONFIGURACOES, APP_ANCHOR_CHOOSER, nullptr));
    CHECK(c->chooser.open);
    // Daí em diante, sem pausa: o pré-edital e o Continuar, o objetivo e a prova escritos aos
    // poucos, o sábado e a rotina, até a parada do envio, que espera.
    u32 send = test_tour_find(APP_TOUR_CONFIGURACOES, APP_ANCHOR_FORM_SEND, nullptr);
    for (u32 i = 0; i < 1200 && app->tour.step != send; i++) {
        t.time_us += 50000u;
        test_frame(&t);
    }
    CHECK_EQ_INT(app->tour.step, send);
    CHECK(!c->chooser.open);
    CHECK(c->popup.modal.open);
    CHECK_EQ_INT((i64) c->popup.kind, APP_CONFIG_PRE);
    CHECK(str8_equal(ui_text_edit_text(&c->popup.cargo),
                     S8("Câmara Municipal de Vila Aurora, técnico legislativo")));
    CHECK(str8_equal(ui_text_edit_text(&c->popup.exam), S8("09/2027")));
    CHECK((c->popup.days & (1u << 5u)) != 0);
    CHECK(ui_text_edit_text(&c->popup.routine).len > 0);
    // A pausa: o envio espera; sem o "Enviar o pedido", nada vai para a fila.
    for (u32 i = 0; i < 100; i++) {
        t.time_us += 50000u;
        test_frame(&t);
    }
    CHECK_EQ_INT(app->tour.step, send);
    CHECK(!app->tour.queued);
    // O envio: o pedido na fila do exemplo, e a parada da fila vem sozinha.
    test_key_frame(&t, KEY_RIGHT, 0);
    test_tour_wait(&t, 10000000u);
    CHECK_EQ_INT(app->tour.step,
                 test_tour_find(APP_TOUR_CONFIGURACOES, APP_ANCHOR_CONFIG_QUEUE, nullptr));
    test_frame(&t);
    test_frame(&t);
    CHECK(!c->popup.modal.open);
    CHECK(app->tour.queued);
    CHECK_EQ_INT(c->request_count, 1);
    CHECK_EQ_INT((i64) c->requests[0].state, DB_REQUEST_RECEBIDO);
    // A análise: o assistente com o pedido pronto (o cursor não envia).
    test_tour_next(&t);
    test_frame(&t);
    CHECK(app->assistant.open && app->assistant.suggestion.active);
    CHECK(str8_equal(app->assistant.suggestion.title, S8("Analisar o pedido?")));
    // Sair: o banco de verdade volta sem pedido nenhum, e as Configurações relidas dele. O
    // assistente fecha e não reabre com a análise: o pedido era do exemplo.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_tour_gone(&t);
    test_frame(&t);
    CHECK(!app->assistant.open && !app->assistant.suggestion.active);
    CHECK(app->db == t.db);
    CHECK(!c->popup.modal.open && !c->chooser.open);
    Db_Request *requests = nullptr;
    u32 count = 99;
    Str8 error = {0};
    test_ok(db_load_requests(t.db, t.arena, &requests, &count, &error), error);
    CHECK_EQ_INT(count, 0);
    app_navigate(app, APP_SCREEN_CONFIGURACOES, -1, APP_ENTER_MENU);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(c->request_count, 0);
    test_nucleo_free(&t, agent, "tutorial-edital");
}

// Entra no tutorial de Configurações e sai dele (Esc); true se o assistente ficou aberto com o
// pedido de análise.
static bool test_tour_exit_proposes(TestApp *t)
{
    App *app = t->app;
    test_frame(t);
    u32 at = 0;
    (void) test_tour_find(APP_TOUR_CONFIGURACOES, APP_ANCHOR_CONFIG_EDITAIS, &at);
    CHECK(app_tutorial_start(app, APP_TOUR_CONFIGURACOES, at));
    for (u32 i = 0; i < 4; i++) {
        test_frame(t);
    }
    CHECK(app->tour.on_demo);
    test_key_frame(t, KEY_ESCAPE, 0);
    test_tour_gone(t);
    test_frame(t);
    CHECK(app->db == t->db);
    return app->assistant.open && app->assistant.suggestion.active &&
           str8_equal(app->assistant.suggestion.title, S8("Analisar o pedido?"));
}

// Um pedido de edital de verdade, na fila do agente.
static void test_tour_real_request(TestApp *t)
{
    Str8 error = {0};
    Db_RequestNew request = {
        .file = S8("arquivos/editais/"
                   "0000000000000000000000000000000000000000000000000000000000000001.pdf"),
        .sha256 = S8("0000000000000000000000000000000000000000000000000000000000000001"),
        .original_name = S8("edital-novo.pdf"),
        .params = S8("{\"cargo\":\"Analista\",\"dias\":[1,2,3]}"),
    };
    test_ok(
        db_request_create(t->db, t->arena, &request, S8("2026-11-22 09:00:00"), nullptr, &error),
        error);
}

// O fim do tutorial propõe a análise pelo banco de verdade: com o pedido dele na fila e nenhum
// edital, abre; com um edital em estudo, não (a memória ainda tem o cargo e a fila do exemplo).
TEST(test_tutorial_analysis_real)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-analise");
    test_tour_real_request(&t);
    CHECK(test_tour_exit_proposes(&t));
    test_nucleo_free(&t, agent, "tutorial-analise");

    agent = test_tutorial_init(&t, "tutorial-analise-edital");
    test_tour_real_request(&t);
    Str8 error = {0};
    test_ok(
        db_import_edital(t.db, t.arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error),
        error);
    CHECK(!test_tour_exit_proposes(&t));
    test_nucleo_free(&t, agent, "tutorial-analise-edital");
}

// O pedido de preparar o dia, no Cronograma: o cursor clica em "Preparar o dia" e o pedido pronto
// aparece no assistente; voltando e seguindo, o mesmo pedido.
TEST(test_tutorial_prepare_day)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-preparar");
    App *app = t.app;
    test_frame(&t);
    u32 at = 0;
    u32 prep = test_tour_find(APP_TOUR_CRONOGRAMA, APP_ANCHOR_CRONO_PREP, &at);
    CHECK(app_tutorial_start(app, APP_TOUR_CRONOGRAMA, at));
    for (u32 i = 0; i < 4; i++) {
        test_frame(&t);
    }
    CHECK_EQ_INT(app->tour.step, prep);
    test_key_frame(&t, KEY_RIGHT, 0);
    test_tour_wait(&t, 4000000u);
    test_frame(&t);
    CHECK(app->assistant.open && app->assistant.suggestion.active);
    CHECK(str8_starts_with(app->assistant.suggestion.title, S8("Preparar o plano")));
    test_key_frame(&t, KEY_LEFT, 0);
    test_frame(&t);
    CHECK(!app->assistant.open);
    test_tour_next(&t);
    test_frame(&t);
    test_frame(&t);
    CHECK(app->assistant.open && app->assistant.suggestion.active);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_tour_gone(&t);
    CHECK(!app->assistant.open);
    test_nucleo_free(&t, agent, "tutorial-preparar");
}

// Fechado no meio do da primeira abertura: o banco de verdade volta para as últimas gravações (a
// marca de fechamento é dele), o exemplo é fechado, e ele aparece de novo na próxima abertura.
TEST(test_tutorial_closed_midway)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-meio");
    test_frame(&t);
    CHECK(app_tutorial_start(t.app, APP_TOUR_INICIO, 2));
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->tour.on_demo && t.app->db != t.db);
    test_app_restart(&t); // app_destroy no meio + um app novo no mesmo banco
    test_frame(&t);
    CHECK(!t.app->tour.active);
    CHECK(t.app->db == t.db);
    CHECK(!app_tutorial_seen(t.app));
    test_nucleo_free(&t, agent, "tutorial-meio");
}

// Sair do tutorial devolve a data do sistema no mesmo quadro em que o banco de verdade volta: um
// simulado de verdade em andamento não é entregue como "vencido" pelo dia do exemplo, que é outro
// (o resto do quadro gravava no banco de verdade com a data de 2027).
TEST(test_tutorial_real_date)
{
    TestApp t;
    Db *agent = test_tutorial_init(&t, "tutorial-data");
    Str8 error = {0};
    test_ok(
        db_import_edital(t.db, t.arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error),
        error);
    test_ok(db_import_questoes(t.db, t.arena, str8(TEST_QUESTOES, sizeof(TEST_QUESTOES)),
                               S8("2026-11-19 18:30:00"), nullptr, &error),
            error);
    // A virada às 04:00 e o relógio às 02:00: o hoje do exemplo continua o dia dele, não a véspera.
    test_ok(db_set_setting(t.db, t.arena, S8("dia_vira_as"), S8("04:00"), &error), error);
    t.local.hour = 2;
    Str8 now = app_datetime_format_iso(t.arena, t.local);
    Db_SimuladoSession session = {0};
    test_ok(db_simulado_start(t.db, t.arena, S8("simulado-curto"), now, &session, &error), error);
    test_app_restart(&t);
    test_frame(&t);
    CHECK(app_tutorial_start(t.app, APP_TOUR_COMPLETO, 0)); // o completo se deixa com Esc
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->tour.on_demo);
    CHECK_EQ_INT(t.app->today, t.app->tour.demo_today);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_tour_gone(&t);
    CHECK(!t.app->tour.active && t.app->db == t.db);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM simulado_sessao WHERE entregue_em IS NULL"),
               S8("1"));
    CHECK_EQ_INT(t.app->today, app_date_study_day(t.local, t.app->day_turn));
    test_nucleo_free(&t, agent, "tutorial-data");
}
