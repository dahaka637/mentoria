// test_notificacoes.inc — as notificações (incluído por test_app.c; app_notificacoes*.c): o aviso
// do app como notificação do sistema, a troca de lugar dentro ↔ fora, o empilhamento com a fila, o
// fechar, o tempo que para com o mouse em cima e a folha de fora transparente. Com
// TEST_NOTIF_PNG=pasta, grava as capturas das duas pilhas (a de fora sobre um fundo de área de
// trabalho) para ver o desenho.

// Uma notificação de agente na memória, como a do banco viraria.
static App_Notif *test_notif_add(TestApp *t, i64 id, App_NotifKind kind, const char *title,
                                 const char *text)
{
    App_Notif *n = app_notif_push(t->app, id, kind);
    n->title_len = app_notif_copy(n->title, APP_NOTIF_TITLE_BYTES, str8_cstr(title));
    n->text_len = app_notif_copy(n->text, APP_NOTIF_TEXT_BYTES, str8_cstr(text));
    return n;
}

// Quadros por `ms` de relógio (o tempo das notificações anda com eles).
static void test_notif_run(TestApp *t, u32 ms)
{
    for (u32 elapsed = 0; elapsed < ms; elapsed += TEST_FRAME_US / 1000u) {
        test_frame(t);
    }
}

static u32 test_notif_count(const App *app, App_NotifPlace place, App_NotifPhase phase)
{
    u32 count = 0;
    for (u32 i = 0; i < app->notifs.count; i++) {
        count += app->notifs.items[i].place == place && app->notifs.items[i].phase == phase;
    }
    return count;
}

// O aviso do app é uma notificação do sistema dentro da janela, uma por vez (um aviso novo troca o
// anterior), com o tempo dele; o "Desfazer" aparece enquanto vale.
TEST(test_notif_system_notice)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    app_notice(t.app, S8("Primeiro aviso"));
    test_frame(&t);
    CHECK_EQ_INT(t.app->notifs.count, 1);
    CHECK(t.app->notifs.items[0].place == APP_NOTIF_INSIDE && t.app->notifs.items[0].id < 0);
    CHECK(t.app->notifs.items[0].kind == APP_NOTIF_WARNING); // o ícone padrão do aviso
    app_notice_icon(t.app, S8("Segundo aviso"), APP_ICON_CIRCLE_CHECK);
    test_notif_run(&t, 600);
    CHECK_EQ_INT(t.app->notifs.count, 1); // o primeiro saiu animado
    CHECK_STR8(app_notif_title(&t.app->notifs.items[0]), S8("Segundo aviso"));
    CHECK(t.app->notifs.items[0].kind == APP_NOTIF_SUCCESS);
    test_notif_run(&t, 9000);
    CHECK_EQ_INT(t.app->notifs.count, 0); // 8 s e a saída
    test_app_free(&t);
}

// A troca de lugar: com a janela sem foco e a pilha de fora possível, a notificação à vista sai de
// dentro e entra fora (depois da folga), com o tempo que restava; de volta ao foco, volta para
// dentro. Sem pilha de fora, fica dentro e a janela pede atenção.
TEST(test_notif_place_switch)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    App_Notif *n = test_notif_add(&t, 7, APP_NOTIF_INFO, "Materiais atualizados",
                                  "Foram adicionados 12 materiais.");
    n->duration_ms = 0; // fixa: o teste olha só o lugar
    test_notif_run(&t, 500);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN), 1);
    t.away = true;
    t.overlay = true;
    test_notif_run(&t, 100); // dentro da folga: nada muda
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN), 1);
    test_notif_run(&t, 700);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_OUTSIDE, APP_NOTIF_SHOWN), 1);
    CHECK(app_overlay_wanted(t.app));
    t.away = false;
    test_notif_run(&t, 800);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN), 1);
    CHECK(!app_overlay_wanted(t.app));
    // Sem pilha de fora: fica dentro, e a janela pede atenção quando chega outra.
    t.away = true;
    t.overlay = false;
    test_notif_run(&t, 600);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN), 1);
    (void) test_notif_add(&t, 8, APP_NOTIF_SUCCESS, "Pronto", "");
    test_frame(&t);
    CHECK(t.output.attention);
    test_app_free(&t);
}

// O empilhamento: no máximo APP_NOTIF_VISIBLE à vista por pilha; as outras esperam, sem o tempo
// correr, e entram quando uma sai.
TEST(test_notif_stack_queue)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    for (i64 i = 1; i <= 6; i++) {
        App_Notif *n = test_notif_add(&t, i, APP_NOTIF_INFO, "Uma notificação", "");
        n->duration_ms = 0;
    }
    test_notif_run(&t, 600);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN), APP_NOTIF_VISIBLE);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_WAITING), 2);
    CHECK_EQ_INT(t.app->notifs.items[5].shown_us, 0);
    app_notif_close(&t.app->notifs.items[0], APP_NOTIF_END_DISMISSED);
    test_notif_run(&t, 700);
    CHECK_EQ_INT(t.app->notifs.count, 5);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN), APP_NOTIF_VISIBLE);
    // As posições assentam sem se sobrepor: cada uma acima da seguinte.
    for (u32 i = 0; i + 1 < t.app->notifs.count; i++) {
        const App_Notif *a = &t.app->notifs.items[i];
        const App_Notif *b = &t.app->notifs.items[i + 1];
        if (a->phase == APP_NOTIF_SHOWN && b->phase == APP_NOTIF_SHOWN) {
            CHECK(a->y >= b->y + b->height); // a mais nova (b) fica embaixo
        }
    }
    test_app_free(&t);
}

// O fechar (×) pelo clique e o tempo que para com o mouse em cima.
TEST(test_notif_close_and_hover)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    App_Notif *n = test_notif_add(&t, 3, APP_NOTIF_SUCCESS, "Cronograma concluído",
                                  "O agente finalizou o seu plano.");
    n->duration_ms = 3000;
    test_notif_run(&t, 500);
    // O mouse em cima do cartão: o tempo para.
    UI_Target targets[256];
    u32 count = ui_targets(t.app->ui, targets, ARRAY_COUNT(targets));
    Rect card_rect = {0};
    Rect close_rect = {0};
    f32 scale = t.app->scale; // px por dp: o cartão tem 468 dp, o × um alvo de 36
    for (u32 i = 0; i < count; i++) {
        Rect r = targets[i].rect;
        f32 w = (r.x1 - r.x0) / scale;
        if (fabsf(w - 468.0f) < 2.0f) {
            card_rect = r;
        } else if (fabsf(w - 36.0f) < 2.0f && r.y0 > 600.0f) { // o alvo vai a pixels inteiros
            close_rect = r;
        }
    }
    CHECK(card_rect.x1 > card_rect.x0 && close_rect.x1 > close_rect.x0);
    test_mouse_move(&t,
                    v2((card_rect.x0 + card_rect.x1) * 0.5f, (card_rect.y0 + card_rect.y1) * 0.5f));
    test_frame(&t);
    u64 before = t.app->notifs.items[0].shown_us;
    test_notif_run(&t, 4000);
    CHECK_EQ_INT(t.app->notifs.count, 1);
    CHECK(t.app->notifs.items[0].shown_us <= before + 20000u);
    test_click(&t,
               v2((close_rect.x0 + close_rect.x1) * 0.5f, (close_rect.y0 + close_rect.y1) * 0.5f));
    test_notif_run(&t, 600);
    CHECK_EQ_INT(t.app->notifs.count, 0);
    test_app_free(&t);
}

// A folha de fora: transparente fora dos cartões (o clique passa), opaca no meio de um cartão, e as
// regiões do mouse são os cartões.
TEST(test_notif_overlay_sheet)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    t.away = true;
    t.overlay = true;
    App_Notif *n = test_notif_add(&t, 11, APP_NOTIF_ERROR, "Falha na importação do edital",
                                  "Não foi possível processar o arquivo.");
    n->duration_ms = 0;
    test_notif_run(&t, 900);
    CHECK(app_overlay_wanted(t.app));
    i32 w = (i32) APP_OVERLAY_WIDTH;
    i32 h = 400;
    Bitmap target = {.pixels = PUSH_ARRAY(t.arena, u32, (u64) w * (u64) h),
                     .width = w,
                     .height = h,
                     .stride = w};
    Bitmap scratch = {.pixels = PUSH_ARRAY(t.arena, u32, (u64) w * (u64) h),
                      .width = w,
                      .height = h,
                      .stride = w};
    Input input = {0};
    App_OverlayOutput out = {0};
    app_overlay_frame(t.app,
                      &(App_OverlayInput) {.input = &input, .scale = 1.0f, .time_us = t.time_us},
                      target, scratch, &out);
    CHECK_EQ_INT(out.region_count, 1);
    RectI r = out.regions[0];
    CHECK(r.x1 <= w && r.x0 > 0 && r.y0 > 0);
    CHECK_EQ_INT(target.pixels[0] >> 24u, 0); // o canto da folha: transparente
    u32 middle = target.pixels[(u64) ((r.y0 + r.y1) / 2) * (u64) w + (u64) ((r.x0 + r.x1) / 2)];
    CHECK((middle >> 24u) >= 240u); // o cartão: quase opaco
    test_app_free(&t);
}

// Grava `bitmap` em <pasta de TEST_NOTIF_PNG>/<name>.png (sem a variável, nada).
static void test_notif_png(Arena *arena, Bitmap bitmap, const char *name)
{
    const char *dir = getenv("TEST_NOTIF_PNG");
    if (dir == nullptr) {
        return;
    }
    Str8 error = {0};
    Str8 path = str8_fmt(arena, "%s/%s.png", dir, name);
    if (!file_write_atomic(arena, path, png_encode(arena, bitmap), &error)) {
        fprintf(stderr, "    %.*s\n", (int) error.len, (const char *) error.data);
    }
}

// Um exemplo de cada tipo, nas duas pilhas (para ver o desenho; as verificações são poucas: os
// cartões à vista e a folha pintada).
TEST(test_notif_visual)
{
    for (u32 dark = 0; dark < 2; dark++) {
        TestApp t;
        test_app_init(&t, 1920, 1040, 1.0f);
        app_set_theme(t.app, dark ? APP_THEME_DARK : APP_THEME_LIGHT);
        test_frame(&t);
        static const struct {
            App_NotifKind kind;
            const char *title, *text, *label;
            i32 progress;
        } samples[] = {
            {APP_NOTIF_SUCCESS, "Cronograma concluído",
             "O agente finalizou a elaboração do seu plano de estudos. Foram organizados 69 dias "
             "de preparação.",
             "Abrir cronograma", -1},
            {APP_NOTIF_INFO, "Materiais atualizados",
             "Foram adicionados 12 novos materiais na disciplina de Direito Administrativo.",
             "Ver materiais", -1},
            {APP_NOTIF_WARNING, "Revisão pendente", "Você possui 3 revisões programadas para hoje.",
             "Abrir revisões", -1},
            {APP_NOTIF_ERROR, "Falha na importação do edital",
             "Não foi possível processar o arquivo informado. Verifique o formato e tente "
             "novamente.",
             "Ver detalhes", -1},
            {APP_NOTIF_PROCESSING, "Gerando simulados",
             "O agente está criando um simulado personalizado.", "", 76},
        };
        for (u32 i = 0; i < ARRAY_COUNT(samples); i++) {
            App_Notif *n =
                test_notif_add(&t, (i64) i + 1, samples[i].kind, samples[i].title, samples[i].text);
            n->duration_ms = 0;
            n->progress = samples[i].progress;
            n->label_len =
                app_notif_copy(n->label, APP_NOTIF_LABEL_BYTES, str8_cstr(samples[i].label));
            n->screen = n->label_len > 0 ? APP_SCREEN_CRONOGRAMA : APP_SCREEN_COUNT;
        }
        test_notif_run(&t, 900);
        test_notif_png(t.arena, t.target, dark ? "dentro-escuro" : "dentro-claro");
        CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN), APP_NOTIF_VISIBLE);
        // A pilha de fora, sobre um fundo de área de trabalho (um degradê escuro).
        t.away = true;
        t.overlay = true;
        test_notif_run(&t, 1200);
        i32 w = (i32) APP_OVERLAY_WIDTH;
        i32 h = (i32) APP_OVERLAY_HEIGHT;
        Bitmap sheet = {.pixels = PUSH_ARRAY(t.arena, u32, (u64) w * (u64) h),
                        .width = w,
                        .height = h,
                        .stride = w};
        Bitmap scratch = {.pixels = PUSH_ARRAY(t.arena, u32, (u64) w * (u64) h),
                          .width = w,
                          .height = h,
                          .stride = w};
        Input input = {0};
        App_OverlayOutput out = {0};
        app_overlay_frame(
            t.app, &(App_OverlayInput) {.input = &input, .scale = 1.0f, .time_us = t.time_us},
            sheet, scratch, &out);
        CHECK_EQ_INT(out.region_count, APP_NOTIF_VISIBLE);
        Bitmap desk = {.pixels = PUSH_ARRAY(t.arena, u32, (u64) w * (u64) h),
                       .width = w,
                       .height = h,
                       .stride = w};
        for (i32 y = 0; y < h; y++) {
            for (i32 x = 0; x < w; x++) {
                u32 g = (u32) (24 + 40 * y / h);
                u32 back = (g / 2u) << 16u | g << 8u | (g + 10u);
                u32 p = sheet.pixels[(u64) y * (u64) w + (u64) x];
                u32 a = p >> 24u;
                u32 out_px = 0;
                for (u32 sh = 0; sh < 24; sh += 8) {
                    u32 c =
                        ((p >> sh) & 0xFFu) + (((back >> sh) & 0xFFu) * (255u - a) + 127u) / 255u;
                    out_px |= MIN(c, 255u) << sh;
                }
                desk.pixels[(u64) y * (u64) w + (u64) x] = out_px;
            }
        }
        test_notif_png(t.arena, desk, dark ? "fora-escuro" : "fora-claro");
        test_app_free(&t);
    }
}

// O estado da notificação `id` no banco do app ("ativa", "dispensada", ...).
static Str8 test_notif_state(TestApp *t, i64 id)
{
    sqlite3_stmt *stmt = nullptr;
    Str8 state = {0};
    if (sqlite3_prepare_v2(t->db->conn, "SELECT estado FROM notificacao WHERE id = ?1", -1, &stmt,
                           nullptr) == SQLITE_OK) {
        sqlite3_bind_int64(stmt, 1, id);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            state = str8_copy(t->arena, str8_cstr((const char *) sqlite3_column_text(stmt, 0)));
        }
    }
    sqlite3_finalize(stmt);
    return state;
}

// Uma notificação gravada por `db` (o agente, outra conexão), como o `notificar` grava.
static i64 test_notif_save(TestApp *t, Db *db, Db_NotifKind kind, const char *title, i32 progress)
{
    Db_Notification n = {
        .kind = kind,
        .title = str8_cstr(title),
        .text = S8("Pelo agente."),
        .duration_s = 0,
        .progress = progress,
    };
    Str8 error = {0};
    test_ok(db_notification_save(db, t->arena, &n, S8("2026-11-18 09:00:00"), &error), error);
    return n.id;
}

// As do banco: a criada antes da abertura vira perdida; a criada com o app aberto aparece; o
// progresso atualizado muda no lugar; o dono fecha e o banco guarda "dispensada"; o agente fecha e
// ela sai.
TEST(test_notif_database)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "notificacoes");
    i64 old = test_notif_save(&t, agent, DB_NOTIF_INFO, "De antes", -1);
    test_frame(&t); // a abertura: as de antes viram perdidas
    test_frame(&t);
    CHECK_EQ_INT(t.app->notifs.count, 0);
    Str8 error = {0};
    CHECK_STR8(test_notif_state(&t, old), S8("perdida"));
    i64 work = test_notif_save(&t, agent, DB_NOTIF_PROCESSAMENTO, "Gerando simulados", 10);
    i64 done = test_notif_save(&t, agent, DB_NOTIF_SUCESSO, "Plano pronto", -1);
    t.db_changed = true;
    test_notif_run(&t, 600);
    App_Notif *w = app_notif_find(t.app, work);
    CHECK(w != nullptr && w->phase == APP_NOTIF_SHOWN && w->progress == 10);
    CHECK(app_notif_find(t.app, done) != nullptr);
    // O agente atualiza o progresso: o mesmo cartão muda.
    Db_Notification update = {.id = work,
                              .version = w != nullptr ? w->version : 1,
                              .kind = DB_NOTIF_PROCESSAMENTO,
                              .title = S8("Gerando simulados"),
                              .progress = 76};
    test_ok(db_notification_save(agent, t.arena, &update, S8("2026-11-18 09:00:05"), &error),
            error);
    t.db_changed = true;
    test_notif_run(&t, 100);
    w = app_notif_find(t.app, work);
    CHECK(w != nullptr && w->progress == 76);
    // O dono fecha a de sucesso: o banco guarda "dispensada".
    App_Notif *d = app_notif_find(t.app, done);
    if (d != nullptr) {
        app_notif_close(d, APP_NOTIF_END_DISMISSED);
    }
    test_notif_run(&t, 600);
    CHECK(app_notif_find(t.app, done) == nullptr);
    CHECK_STR8(test_notif_state(&t, done), S8("dispensada"));
    // O agente fecha a de processamento: ela sai da tela.
    test_ok(db_notification_finish(agent, t.arena, work, 0, DB_NOTIF_FECHADA,
                                   S8("2026-11-18 09:00:09"), &error),
            error);
    t.db_changed = true;
    test_notif_run(&t, 600);
    CHECK(app_notif_find(t.app, work) == nullptr);
    test_nucleo_free(&t, agent, "notificacoes");
}

// A atualização do agente que chega enquanto o aviso sai por tempo não se perde: o fim por tempo
// confere a versão que a tela viu, o aviso fica ativo e volta com o texto novo.
TEST(test_notif_expired_update)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "notificacoes-expirada");
    app_set_reduce_motion(t.app, false); // a saída anima: o agente a muda no meio dela
    test_frame(&t);                      // a abertura
    test_frame(&t);
    i64 id = test_notif_save(&t, agent, DB_NOTIF_INFO, "Plano pronto", -1);
    t.db_changed = true;
    test_notif_run(&t, 600);
    App_Notif *n = app_notif_find(t.app, id);
    CHECK(n != nullptr && n->phase == APP_NOTIF_SHOWN);
    i64 seen = n != nullptr ? n->version : 1;
    if (n != nullptr) {
        app_notif_close(n, APP_NOTIF_END_EXPIRED); // o tempo dela acabou: começa a sair
    }
    test_frame(&t);
    Db_Notification update = {.id = id,
                              .version = seen,
                              .kind = DB_NOTIF_INFO,
                              .title = S8("Plano refeito"),
                              .text = S8("Com a revisão de sábado.")};
    Str8 error = {0};
    test_ok(db_notification_save(agent, t.arena, &update, S8("2026-11-18 09:00:05"), &error),
            error);
    t.db_changed = true;
    test_notif_run(&t, 1200);
    CHECK_STR8(test_notif_state(&t, id), S8("ativa"));
    n = app_notif_find(t.app, id);
    CHECK(n != nullptr && n->phase != APP_NOTIF_LEAVING);
    CHECK(n != nullptr && str8_equal((Str8) {n->title, n->title_len}, S8("Plano refeito")));
    // Sem atualização no meio, o fim por tempo grava "expirada", como antes.
    if (n != nullptr) {
        app_notif_close(n, APP_NOTIF_END_EXPIRED);
    }
    test_notif_run(&t, 1200);
    CHECK(app_notif_find(t.app, id) == nullptr);
    CHECK_STR8(test_notif_state(&t, id), S8("expirada"));
    test_nucleo_free(&t, agent, "notificacoes-expirada");
}

// O cartão de dentro: o título e o texto quebram em até 6 linhas (a última com reticências quando
// ainda não cabe) e o cartão cresce com eles; a barra do tempo que falta aparece
// em quem fecha sozinho (e o lugar dela entra na altura), não em quem fica até ser fechado.
TEST(test_notif_compact_lines)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    App_Notif *short_one = test_notif_add(&t, 1, APP_NOTIF_SUCCESS, "Plano salvo", "");
    short_one->duration_ms = 0;
    App_NotifLayout one = app_notif_compact_layout(t.app, short_one, APP_NOTIF_IN_WIDTH);
    CHECK_EQ_INT(one.title.count, 1);
    CHECK(one.height == 64.0f);
    App_Notif *long_one = test_notif_add(
        &t, 2, APP_NOTIF_SUCCESS,
        "Prompt copiado: cole no Claude Code, no Codex ou no Gemini CLI. O agente se registra "
        "sozinho, e o chat abre aqui assim que ele terminar o registro e testar a conexão.",
        "");
    long_one->duration_ms = 5000;
    App_NotifLayout two = app_notif_compact_layout(t.app, long_one, APP_NOTIF_IN_WIDTH);
    // Até seis linhas, nenhuma mais larga que a coluna (o título inteiro, medido).
    CHECK(two.title.count >= 2 && two.title.count <= 6);
    App_NotifText st = app_notif_text_styles(t.app);
    for (u32 i = 0; i < two.title.count; i++) {
        CHECK(app_measure(&st.title, two.title.line[i]) <=
              APP_NOTIF_IN_WIDTH - APP_NOTIF_IN_TEXT - APP_NOTIF_TARGET - 8.0f + 0.5f);
    }
    CHECK(two.height > one.height);
    CHECK(app_notif_bar(t.app, long_one) == 1.0f); // cheia: o tempo ainda não andou
    CHECK(app_notif_bar(t.app, short_one) < 0.0f);
    test_app_free(&t);
}

static f32 test_notif_used(TestApp *t, App_NotifPlace place)
{
    u32 count = 0;
    return app_notifs_used(t->app, place, nullptr, false, &count) - (count > 0 ? 12.0f : 0.0f);
}

// A pilha cabe na altura: cada cartão medido no formato dela (os ainda sem desenho também), a fila
// em ordem de chegada; a janela que fica mais baixa devolve à fila a mais nova até caber, com o
// tempo que tinha (os sem desenho contavam 72 dp e a pilha passava da altura).
TEST(test_notif_fit_measured)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    test_frame(&t);
    for (i64 i = 1; i <= 4; i++) {
        App_Notif *n = test_notif_add(
            &t, i, APP_NOTIF_INFO, "Materiais novos na disciplina de Direito Constitucional",
            "Foram adicionados doze materiais novos: as leituras dos direitos fundamentais, os "
            "resumos do controle de constitucionalidade e duas videoaulas sobre o processo "
            "legislativo, com as questões comentadas de cada tópico.");
        n->duration_ms = 0;
    }
    test_notif_run(&t, 600);
    u32 tall = test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN);
    CHECK(tall >= 2);
    CHECK(test_notif_used(&t, APP_NOTIF_INSIDE) <= app_notifs_room(t.app, APP_NOTIF_INSIDE));
    t.target.height = 520; // a janela mais baixa
    test_notif_run(&t, 600);
    u32 low = test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_SHOWN);
    CHECK(low >= 1 && low < tall);
    CHECK(low == 1 ||
          test_notif_used(&t, APP_NOTIF_INSIDE) <= app_notifs_room(t.app, APP_NOTIF_INSIDE));
    // As à vista são as mais antigas (a fila não deixa uma passar na frente).
    for (u32 i = 0; i < t.app->notifs.count; i++) {
        CHECK((t.app->notifs.items[i].phase == APP_NOTIF_SHOWN) == (i < low));
    }
    test_app_free(&t);
}

// Duas na fila antes do primeiro quadro (o relato da atualização da abertura), sem a abertura
// desenhada (um app aberto minimizado, o passeio): a primeira entra nele, e a outra no seguinte,
// já com o tema e a coluna para medir (a segunda media a primeira com o tema nulo).
TEST(test_notif_first_frame)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    app_update_report(t.app, S8("0.0.1"), S8("9.9.9"));
    test_frame(&t);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_WAITING), 1);
    test_frame(&t);
    CHECK_EQ_INT(test_notif_count(t.app, APP_NOTIF_INSIDE, APP_NOTIF_WAITING), 0);
    CHECK_EQ_INT(t.app->notifs.count, 2);
    test_app_free(&t);
}

// O "Desfazer" de um aviso parado (a janela longe, sem pilha de fora) não vence num intervalo sem
// quadros maior que o prazo: a pausa anda o prazo antes da expiração. O nascimento fica: a idade do
// cartão continua certa.
TEST(test_notif_undo_paused)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    test_mat_open(&t, S8(TEST_CE));
    test_frame(&t);
    CHECK(app_mat_delete(t.app, S8("ce-principios-video"), (Str8) {0}));
    test_frame(&t);
    CHECK(t.app->undo.kind == APP_UNDO_DELETE_MATERIAL && t.app->notice_undo);
    App_Notif *n = app_notif_find(t.app, t.app->notifs.system_id);
    CHECK(n != nullptr && n->undo);
    u64 born = n != nullptr ? n->born_us : 0;
    t.away = true; // longe, sem pilha de fora: ninguém vê, o tempo para
    test_frame(&t);
    t.time_us += 20000000u; // 20 s sem quadros (uma suspensão)
    test_frame(&t);
    CHECK(t.app->undo.kind != APP_UNDO_NONE);
    n = app_notif_find(t.app, t.app->notifs.system_id);
    CHECK(n != nullptr && n->undo && n->born_us == born && n->paused_us >= 20000000u);
    // De volta: o tempo anda de novo, e o Desfazer vence com o cartão.
    t.away = false;
    test_notif_run(&t, 12000);
    CHECK(t.app->undo.kind == APP_UNDO_NONE);
    CHECK(app_notif_find(t.app, t.app->notifs.system_id) == nullptr);
    test_app_free(&t);
}

// Com a fila das gravações segurada (outro processo com a trava), a que o dono fechou não volta na
// releitura enquanto o fim dela espera; quando a trava sai, o banco guarda "dispensada" (a
// releitura achava a mesma versão ativa e o cartão ressuscitava).
TEST(test_notif_ended_pending)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "notificacoes-pendente");
    test_frame(&t); // a abertura
    test_frame(&t);
    i64 id = test_notif_save(&t, agent, DB_NOTIF_INFO, "Plano pronto", -1);
    t.db_changed = true;
    test_notif_run(&t, 600);
    App_Notif *n = app_notif_find(t.app, id);
    CHECK(n != nullptr && n->phase == APP_NOTIF_SHOWN);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    if (n != nullptr) {
        app_notif_close(n, APP_NOTIF_END_DISMISSED);
    }
    test_notif_run(&t, 600);
    t.db_changed = true;
    test_notif_run(&t, 600);
    CHECK(app_notif_find(t.app, id) == nullptr);
    CHECK_STR8(test_notif_state(&t, id), S8("ativa"));
    CHECK_EQ_INT(t.app->notifs.ended_count, 1);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    for (u32 i = 0; i < 400 && !str8_equal(test_notif_state(&t, id), S8("dispensada")); i++) {
        t.time_us += 100000u;
        test_frame(&t);
    }
    CHECK_STR8(test_notif_state(&t, id), S8("dispensada"));
    t.app->notifs.db_due = true; // a próxima releitura (a gravação do próprio app não a pede)
    test_notif_run(&t, 100);
    CHECK(app_notif_find(t.app, id) == nullptr);
    CHECK_EQ_INT(t.app->notifs.ended_count, 0); // o fim chegou: a lista se limpa
    test_nucleo_free(&t, agent, "notificacoes-pendente");
}
