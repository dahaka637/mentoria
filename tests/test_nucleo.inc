// test_nucleo.inc — o núcleo do app (incluído por test_app.c): o contrato de tela, nenhuma
// consulta durante a construção do quadro, as gerações por domínio, o aviso e o "atualizar" de um
// agente, o edital em estudo trocado por fora, a fila das gravações com o banco ocupado, a
// conferência periódica sem vigia e a ponta a ponta com o app aberto (o agente grava, o vigia do
// -wal acorda, a tela mostra sem reabrir).

// A pasta própria do banco de um teste ("<temporária>/mentoria-nucleo-<pid>-<nome>"): o banco, os
// arquivos que o app guarda ao lado dele (arquivos/editais/) e os que o teste cria.
static Str8 test_nucleo_dir(Arena *arena, const char *name)
{
    Str8 db = test_temp_db(arena, name); // a pasta temporária do sistema, como os outros
    u64 slash = db.len;
    while (slash > 0 && db.data[slash - 1] != '/') {
        slash--;
    }
    return str8_fmt(arena, "%.*smentoria-nucleo-%d-%s", (int) slash, (const char *) db.data,
                    (int) getpid(), name);
}

// Apaga a pasta `dir` e tudo dentro dela.
static void test_nucleo_rmtree(Arena *arena, Str8 dir)
{
    Str8List names = {0};
    Str8 error = {0};
    if (!file_list_dir(arena, dir, &names, &error)) {
        return;
    }
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 path = str8_fmt(arena, "%.*s/%.*s", (int) dir.len, (const char *) dir.data,
                             (int) n->string.len, (const char *) n->string.data);
        FileInfo info = {0};
        if (file_info(arena, path, &info, &error) && info.kind == FILE_KIND_DIRECTORY) {
            test_nucleo_rmtree(arena, path);
        } else {
            (void) file_delete(arena, path, &error);
        }
    }
    (void) file_remove_dir(arena, dir, &error);
}

// O app com um banco em arquivo (numa pasta própria, test_nucleo_dir) e um agente nele (outra
// conexão, como a ferramenta dos agentes: o ator dela é "agente"), com o edital real importado.
static Db *test_nucleo_init(TestApp *t, const char *name)
{
    test_app_init_ex(t, 1600, 1000, 1.0f, false);
    Str8 dir = test_nucleo_dir(t->arena, name);
    test_nucleo_rmtree(t->arena, dir);
    Str8 error = {0};
    test_ok(file_make_dirs(t->arena, dir, &error), error);
    Str8 path = str8_fmt(t->arena, "%.*s/banco.db", (int) dir.len, (const char *) dir.data);
    t->db = db_open(t->arena, path, &error);
    Db *agent =
        db_open_with(t->arena, path, &(Db_OpenOptions) {.role = DB_ROLE_TOOL}, nullptr, &error);
    ASSERT(t->db != nullptr && agent != nullptr);
    test_ok(
        db_import_edital(t->db, t->arena, str8(TEST_EDITAL, sizeof(TEST_EDITAL)), nullptr, &error),
        error);
    test_app_restart(t);
    return agent;
}

static void test_nucleo_free(TestApp *t, Db *agent, const char *name)
{
    db_close(agent);
    app_destroy(t->app);
    db_close(t->db);
    test_nucleo_rmtree(t->arena, test_nucleo_dir(t->arena, name)); // tudo, já fechado
    arena_destroy(t->arena);
}

// O mesmo edital com outra chave de cargo (um segundo edital no banco).
static Str8 test_nucleo_other_edital(TestApp *t)
{
    Str8 json = str8(TEST_EDITAL, sizeof(TEST_EDITAL));
    Str8 from = S8("\"analista-gestao-administrativa\"");
    u64 at = str8_find(json, from, 0);
    ASSERT(at < json.len);
    return str8_fmt(t->arena, "%.*s\"outro-cargo\"%.*s", (int) at, (const char *) json.data,
                    (int) (json.len - at - from.len), (const char *) json.data + at + from.len);
}

// A tabela das telas: cada uma constrói, tem nome e título, e diz domínios que existem.
TEST(test_nucleo_contract)
{
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        const App_ScreenInfo *info = &APP_SCREENS[s];
        CHECK(info->build != nullptr && info->slug.len > 0 && info->title.len > 0);
        CHECK(info->domains != 0 && (info->domains >> DB_DOMAIN_COUNT) == 0);
        CHECK(info->load != nullptr); // toda tela lê do banco num passo de dados próprio
        for (u32 o = 0; o < s; o++) {
            CHECK(!str8_equal(info->slug, APP_SCREENS[o].slug));
        }
    }
}

// As consultas da conexão do app durante a construção do quadro (App.building).
typedef struct Test_Trace {
    App *app;
    u32 during_build;
    u32 total;
} Test_Trace;

static int test_nucleo_trace(unsigned type, void *context, void *statement, void *sql)
{
    (void) statement;
    (void) sql;
    Test_Trace *trace = context;
    if (type == SQLITE_TRACE_STMT) {
        trace->total++;
        trace->during_build += trace->app->building ? 1u : 0u;
    }
    return 0;
}

// D10: com o banco cheio (o edital, a semana, os materiais, as questões, as notas), entrar em cada
// tela e abrir uma matéria em Materiais não faz nenhuma consulta durante a construção: tudo é lido
// no passo de dados, antes.
TEST(test_nucleo_no_db_in_build)
{
    TestApp t;
    test_ligacoes_init(&t, 1600, 1000);
    test_notes_import(&t, t.db, test_notas_json(t.arena), "2026-11-19 14:00:00");
    Test_Trace trace = {.app = t.app};
    CHECK(sqlite3_trace_v2(t.db->conn, SQLITE_TRACE_STMT, test_nucleo_trace, &trace) == SQLITE_OK);
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        app_set_screen(t.app, (App_Screen) s);
        test_frame(&t);
        test_frame(&t);
    }
    CHECK(trace.total > 0); // os passos de dados leram
    // Uma matéria aberta em Materiais: a carga dela vem no passo de dados do quadro seguinte.
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    u32 index = test_materia_index(&t, S8(TEST_CE));
    CHECK(!t.app->materias[index].mat_open);
    test_click_id(&t, t.app->mat.card_ids[index]);
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->materias[index].mat_open && app_mat_load_of(t.app, (i32) index) != nullptr);
    // A busca de todas as matérias: digitar, ver os resultados e rolar até o fim deles (as linhas
    // completas de cada resultado vêm no passo de dados, mat_search_step).
    test_mat_search_type(&t, "a");
    for (u32 i = 0; i < 40; i++) {
        test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                    .position = {800, 600},
                                    .wheel = {0, -6}});
        test_frame(&t);
    }
    CHECK(t.app->mat.search_hit_count > 0);
    CHECK_EQ_INT((i64) trace.during_build, 0);
    CHECK(sqlite3_trace_v2(t.db->conn, 0, nullptr, nullptr) == SQLITE_OK);
    test_app_free(&t);
}

// As gerações: uma gravação do app deixa velhas as telas que mostram o domínio dela, menos a que já
// mudou a própria memória (se estava em dia); o Cronograma relê a semana quando é mostrado.
TEST(test_nucleo_generations)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    CHECK(!app_screen_stale(t.app, APP_SCREEN_CRONOGRAMA));
    app_wrote(t.app, DB_DOMAIN_MATERIAL, APP_SCREEN_MATERIAIS);
    CHECK(app_screen_stale(t.app, APP_SCREEN_CRONOGRAMA));
    CHECK(app_screen_stale(t.app, APP_SCREEN_EVOLUCAO));
    CHECK(!app_screen_stale(t.app, APP_SCREEN_NOTAS)); // não mostra materiais
    // Materiais estava em dia (nada mudou desde o começo) e mudou a memória: fica em dia.
    CHECK(!app_screen_stale(t.app, APP_SCREEN_MATERIAIS));
    test_frame(&t); // o Cronograma é a tela atual: relê
    CHECK(!app_screen_stale(t.app, APP_SCREEN_CRONOGRAMA));
    // A tela que mudou a memória e estava em dia fica em dia.
    app_wrote(t.app, DB_DOMAIN_CRONOGRAMA, APP_SCREEN_CRONOGRAMA);
    CHECK(!app_screen_stale(t.app, APP_SCREEN_CRONOGRAMA));
    CHECK(app_screen_stale(t.app, APP_SCREEN_EVOLUCAO));
    test_app_free(&t);
}

// As consultas (fora as PRAGMA da conferência do banco) da conexão do app, com a primeira delas.
typedef struct Test_Reads {
    u32 count;
    char first[160];
} Test_Reads;

static int test_nucleo_reads(unsigned type, void *context, void *statement, void *sql)
{
    (void) statement;
    Test_Reads *reads = context;
    const char *text = sql;
    while (type == SQLITE_TRACE_STMT && text != nullptr && (*text == ' ' || *text == '\n')) {
        text++;
    }
    if (type == SQLITE_TRACE_STMT && text != nullptr && strncmp(text, "PRAGMA", 6) != 0) {
        if (reads->count++ == 0) {
            snprintf(reads->first, sizeof(reads->first), "%s", text);
        }
    }
    return 0;
}

// A abertura prepara todas as telas (app_prepare): a primeira visita a cada uma, e a busca de
// Materiais, não leem nada do banco. Entrar de novo também não (as gerações dizem quando reler).
TEST(test_nucleo_prepare)
{
    TestApp t;
    test_ligacoes_init(&t, 1600, 1000);
    test_notes_import(&t, t.db, test_notas_json(t.arena), "2026-11-19 14:00:00");
    test_frame(&t); // o primeiro quadro (o Cronograma), como a abertura antes de preparar
    for (u32 s = 0; s < app_prepare_steps(); s++) {
        CHECK(app_prepare_label(s).len > 0);
        app_prepare(t.app, s);
    }
    CHECK(t.app->mat.search_data != nullptr); // a cópia da busca, antes da primeira tecla
    Test_Reads reads = {0};
    CHECK(sqlite3_trace_v2(t.db->conn, SQLITE_TRACE_STMT, test_nucleo_reads, &reads) == SQLITE_OK);
    for (u32 round = 0; round < 2; round++) {
        for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
            if (s == APP_SCREEN_CONFIGURACOES) {
                continue; // relê ao entrar (os editais e a fila: uma consulta pequena)
            }
            app_set_screen(t.app, (App_Screen) s);
            test_frame(&t);
            test_frame(&t);
            if (reads.count > 0) {
                fprintf(stderr, "    a tela %.*s leu: %s\n", (int) APP_SCREENS[s].slug.len,
                        (const char *) APP_SCREENS[s].slug.data, reads.first);
            }
            CHECK_EQ_INT((i64) reads.count, 0);
            reads = (Test_Reads) {0};
        }
    }
    // A busca na lista de Materiais: a primeira letra já acha, sem ler.
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    reads = (Test_Reads) {0};
    t.app->mat.search.was_focused = true; // o campo ganhou o foco
    test_frame(&t);
    CHECK_EQ_INT((i64) reads.count, 0);
    CHECK(sqlite3_trace_v2(t.db->conn, 0, nullptr, nullptr) == SQLITE_OK);
    test_app_free(&t);
}

// O app parado relê as telas fora de vista que ficaram velhas: um agente importa notas com o app no
// Cronograma; enquanto o dono mexe, nada; meio segundo sem entrada, a aba Notas já está em dia (a
// visita seguinte só desenha). Uma tela nunca visitada não é lida. A virada do dia deixa todas
// velhas.
TEST(test_nucleo_idle_refresh)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "parado");
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_frame(&t);
    CHECK_EQ_INT((i64) t.app->notes.list.note_count, 0);
    test_notes_import(&t, agent, test_notas_json(t.arena), "2026-11-19 14:00:00");
    t.db_changed = true;
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = {400, 300}});
    test_frame(&t);
    CHECK(app_screen_stale(t.app, APP_SCREEN_NOTAS)); // o dono acabou de mexer
    CHECK(t.output.wake_at_us != 0);
    for (u32 i = 0; i < 40 && app_screen_stale(t.app, APP_SCREEN_NOTAS); i++) {
        test_frame(&t);
    }
    CHECK(!app_screen_stale(t.app, APP_SCREEN_NOTAS));
    CHECK(t.app->notes.list.note_count > 0);
    CHECK(app_screen_stale(t.app, APP_SCREEN_EDITAL)); // nunca visitada: fica para a visita
    CHECK(t.app->state.screen == APP_SCREEN_CRONOGRAMA);
    t.local.day++;
    test_frame(&t);
    CHECK(app_screen_stale(t.app, APP_SCREEN_EVOLUCAO));
    test_nucleo_free(&t, agent, "parado");
}

// Um "mostrar" do agente no diário (o detalhe como o mentoria-agente grava), visto pelo vigia.
static void test_nucleo_show(TestApp *t, Db *agent, const char *detail)
{
    Str8 error = {0};
    test_ok(db_journal_add(agent, t->arena, DB_DOMAIN_CONFIGURACAO, S8("tela"), S8("mostrar"),
                           str8_cstr(detail), nullptr, &error),
            error);
    t->db_changed = true;
    test_frame(t);
    test_frame(t);
    test_frame(t);
}

// O "mostrar" de um agente leva o app à tela e abre o alvo, como um clique do dono, com o aviso
// junto; com um popup aberto, espera ele fechar; um alvo que não abre deixa só a tela.
TEST(test_nucleo_agent_show)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "mostrar");
    test_notes_import(&t, agent, test_notas_json(t.arena), "2026-11-19 14:00:00");
    test_frame(&t);
    test_nucleo_show(&t, agent,
                     "{\"tela\": \"notas\", \"alvo\": \"lp-crase\", \"texto\": \"Revise esta\", "
                     "\"tipo\": \"sucesso\"}");
    CHECK(t.app->state.screen == APP_SCREEN_NOTAS && t.app->state.note >= 0);
    CHECK_STR8(t.app->notes.note.summary.key, S8("lp-crase"));
    CHECK_STR8(t.app->notice, S8("Revise esta"));
    CHECK(t.app->notice_icon == APP_ICON_CIRCLE_CHECK);
    // A matéria no Edital, aberta.
    test_nucleo_show(&t, agent, "{\"tela\": \"edital\", \"alvo\": \"" TEST_LP "\"}");
    CHECK(t.app->state.screen == APP_SCREEN_EDITAL);
    CHECK(app_materia_open(t.app, (i32) test_materia_index(&t, S8(TEST_LP))));
    // Com o popup Cadastrar aberto em Materiais, o pedido espera; fechado o popup, vale.
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    CHECK(ui_modal_active(t.app->ui));
    test_nucleo_show(&t, agent, "{\"tela\": \"evolucao\"}");
    CHECK(t.app->state.screen == APP_SCREEN_MATERIAIS && t.app->agent_show.pending);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    test_frame(&t);
    CHECK(!ui_modal_active(t.app->ui));
    CHECK(t.app->state.screen == APP_SCREEN_EVOLUCAO && !t.app->agent_show.pending);
    // A nota que saiu do banco depois do pedido: a aba Notas, na lista.
    test_nucleo_show(&t, agent, "{\"tela\": \"notas\", \"alvo\": \"nao-existe\"}");
    CHECK(t.app->state.screen == APP_SCREEN_NOTAS);
    // Uma tela desconhecida (uma linha gravada por fora) não muda nada.
    test_nucleo_show(&t, agent, "{\"tela\": \"inicio\"}");
    CHECK(t.app->state.screen == APP_SCREEN_NOTAS && !t.app->agent_show.pending);
    test_nucleo_free(&t, agent, "mostrar");
}

// O "avisar" de um agente vira o aviso do app, com o ícone do tipo; o "atualizar" de todos os
// domínios (a ferramenta grava uma linha por domínio) deixa todas as telas velhas e relê o edital
// no lugar; uma linha de outro cargo não mexe em nada.
TEST(test_nucleo_agent_notice_and_refresh)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "aviso");
    test_frame(&t);
    Str8 error = {0};
    test_ok(db_journal_add(agent, t.arena, DB_DOMAIN_CONFIGURACAO, S8("aviso"), S8("avisar"),
                           S8("{\"texto\": \"Plano da semana pronto\\nconfira\", "
                              "\"tipo\": \"sucesso\"}"),
                           nullptr, &error),
            error);
    t.db_changed = true;
    test_frame(&t);
    CHECK_STR8(t.app->notice, S8("Plano da semana pronto confira"));
    CHECK(t.app->notice_icon == APP_ICON_CIRCLE_CHECK);

    u32 gens[DB_DOMAIN_COUNT];
    memcpy(gens, t.app->gens, sizeof(gens));
    App_Materia *before = t.app->materias;
    for (u32 d = 0; d < DB_DOMAIN_COUNT; d++) {
        test_ok(db_journal_add(agent, t.arena, (Db_Domain) d, S8("tudo"), S8("atualizar"),
                               (Str8) {0}, nullptr, &error),
                error);
    }
    t.db_changed = true;
    test_frame(&t);
    for (u32 d = 0; d < DB_DOMAIN_COUNT; d++) {
        CHECK(t.app->gens[d] > gens[d]);
    }
    CHECK(t.app->materias != before); // o edital relido no lugar
    CHECK_STR8(t.app->cargo.key, S8(TEST_CARGO));
    test_nucleo_free(&t, agent, "aviso");
}

// Outro processo troca o edital em estudo (um agente importou outro edital e o ativou): o app relê
// o outro no lugar, sem reabrir; a leitura de uma nota volta à lista (era do outro edital) e
// Questões volta à capa. Trocar de volta devolve o primeiro, com a matéria que estava aberta.
TEST(test_nucleo_cargo_switch_elsewhere)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "troca");
    test_open_materia(&t, 1);
    Str8 error = {0};
    test_ok(db_import_edital(agent, t.arena, test_nucleo_other_edital(&t), nullptr, &error), error);
    t.db_changed = true;
    test_frame(&t);
    CHECK_STR8(t.app->cargo.key, S8(TEST_CARGO)); // importar não troca o edital em estudo
    test_ok(db_set_active_cargo(agent, t.arena, S8("concordia-2026/outro-cargo"), &error), error);
    t.db_changed = true;
    test_frame(&t);
    CHECK_STR8(t.app->cargo.key, S8("concordia-2026/outro-cargo"));
    CHECK(t.app->has_cargo && t.app->cargo.materia_count > 0);
    CHECK(t.app->quest.view == APP_QUEST_HOME);
    test_ok(db_set_active_cargo(agent, t.arena, S8(TEST_CARGO), &error), error);
    t.db_changed = true;
    test_frame(&t);
    CHECK_STR8(t.app->cargo.key, S8(TEST_CARGO));
    CHECK(app_materia_open(t.app, 1)); // a abertura é gravada no banco, pela chave
    test_nucleo_free(&t, agent, "troca");
}

// O edital ou os materiais relidos com o Cadastrar de Materiais na tela: a releitura espera o popup
// sumir de vez (os tópicos dele são da árvore; o tipo, da visão geral). Antes (o passeio achou,
// 27/11), ela esperava só o fechar começar: o popup, ainda desenhado na animação de saída, lia o
// tópico ou o tipo escolhido numa lista que tinha saído. Fechado, tudo é relido (o mesmo edital, os
// materiais, ou outro edital em estudo) e o popup reabre nas listas novas.
TEST(test_nucleo_material_popup_reload)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "popup");
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    App_MatPopup *popup = &t.app->mat.popup;
    Str8 error = {0};
    for (u32 round = 0; round < 3; round++) {
        const Db_Item *topic = &t.app->cargo.materias[1].children[0];
        material_popup_open_new(t.app, 0, topic);
        popup->type = 0;
        test_frame(&t);
        CHECK(popup->modal.open && popup->topic.selected >= 0);
        App_Materia *before = t.app->materias;
        u32 generation = t.app->mat.generation;
        if (round < 2) { // o mesmo edital ou os materiais, mexidos por um agente
            test_ok(db_journal_add(agent, t.arena,
                                   round == 0 ? DB_DOMAIN_EDITAL : DB_DOMAIN_MATERIAL, S8("tudo"),
                                   S8("atualizar"), (Str8) {0}, nullptr, &error),
                    error);
        } else { // outro edital em estudo
            test_ok(db_import_edital(agent, t.arena, test_nucleo_other_edital(&t), nullptr, &error),
                    error);
            test_ok(db_set_active_cargo(agent, t.arena, S8("concordia-2026/outro-cargo"), &error),
                    error);
        }
        t.db_changed = true;
        test_frame(&t);
        // O popup aberto: espera (o edital e a visão geral dos materiais).
        CHECK(t.app->materias == before && t.app->mat.generation == generation);
        material_popup_dismiss(t.app);
        for (u32 i = 0; i < 60 && popup->modal.visible; i++) {
            test_frame(&t); // a saída do popup, ainda desenhado
            CHECK(t.app->materias == before && t.app->mat.generation == generation);
        }
        CHECK(!popup->modal.visible);
        test_frame(&t);
        // Sumiu: relido (o edital, menos na volta dos materiais; a visão geral, sempre).
        CHECK((t.app->materias != before) == (round != 1));
        CHECK(t.app->mat.generation != generation);
    }
    CHECK_STR8(t.app->cargo.key, S8("concordia-2026/outro-cargo"));
    test_nucleo_free(&t, agent, "popup");
}

// A fila guardada no fechamento volta inteira, mesmo grande: a fila em memória não tem teto, e a
// leitura recusava mais de 4096 gravações (o arquivo ia para .recusado, e a fila se perdia toda na
// volta). Agora as contagens valem pelos bytes do arquivo, e as duas pontas têm o mesmo teto.
TEST(test_nucleo_writes_many_recovered)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "fila-grande");
    Str8 key = t.app->cargo.materias[0].key;
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    for (u32 i = 0; i < 5000; i++) {
        app_writes_push(t.app, &(App_Write) {.kind = APP_WRITE_OPEN,
                                             .domain = DB_DOMAIN_COUNT,
                                             .text = {key},
                                             .flag = i % 2 == 0});
    }
    app_writes_flush(t.app, 1); // o fechamento que desiste: a fila vai para o arquivo
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    test_app_restart(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 5000);
    app_writes_flush(t.app, 1); // de novo para o arquivo, que a pasta do teste leva junto
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    test_nucleo_free(&t, agent, "fila-grande");
}

// D3: com outra conexão segurando a trava de escrita, marcar no Edital não se perde: a gravação vai
// para a fila (a tela não mostra o que não foi gravado), a seguinte entra atrás dela, o aviso
// aparece se demorar, e quando a trava sai as duas são gravadas na ordem e a tela as mostra (o
// edital relido no lugar).
// Um quadro, em milissegundos do relógio de verdade.
static i64 test_nucleo_frame_ms(TestApp *t)
{
    struct timespec before = {}, after = {};
    timespec_get(&before, TIME_UTC);
    test_frame(t);
    timespec_get(&after, TIME_UTC);
    return (i64) (after.tv_sec - before.tv_sec) * 1000 + (after.tv_nsec - before.tv_nsec) / 1000000;
}

// A fila do cache do YouTube com o banco ocupado por outro processo quando as respostas chegam: ela
// pausa e tenta de novo, em vez de parar até reabrir o app. A resposta que não gravou é pedida
// outra vez, e grava quando a trava passa.
TEST(test_nucleo_youtube_ocupado)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "youtube-ocupado");
    Str8 error = {0};
    Db_MaterialImportStats stats = {0};
    test_ok(db_import_materiais(t.db, t.arena, str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS)),
                                S8("2026-11-19 14:00:00"), &stats, &error),
            error);
    t.local = TEST_MAT_DATE;
    t.db_changed = true;
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    CHECK(test_net_asked(&t, "i.ytimg.com/vi/" TEST_CRASE_VIDEO "/mqdefault.jpg"));
    Test_NetRule crase_ok[] = {
        {"v%3D" TEST_CRASE_VIDEO, APP_FETCH_OK, 200,
         str8(TEST_OEMBED_CRASE, sizeof(TEST_OEMBED_CRASE))},
        {TEST_CRASE_VIDEO "/mqdefault", APP_FETCH_OK, 200,
         str8(TEST_MQ_CRASE, sizeof(TEST_MQ_CRASE))},
    };
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    CHECK_EQ_INT(test_net_answer(&t, crase_ok, ARRAY_COUNT(crase_ok)), 2);
    test_frame(&t);
    CHECK(!t.app->mat.queue_stopped);
    CHECK(test_youtube(&t, TEST_CRASE_VIDEO).data != DB_YOUTUBE_OK);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    // Depois da pausa, a aula de crase é pedida de novo e grava.
    t.time_us += 3000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK(test_net_answer(&t, crase_ok, ARRAY_COUNT(crase_ok)) >= 2);
    test_frame(&t);
    Db_YoutubeCache crase = test_youtube(&t, TEST_CRASE_VIDEO);
    CHECK(crase.data == DB_YOUTUBE_OK && crase.image == DB_YOUTUBE_OK);
    test_nucleo_free(&t, agent, "youtube-ocupado");
}

// Editar um material de novo enquanto a primeira edição dele espera o banco ocupado: o popup não
// abre sobre o material de antes (a segunda edição seria recusada quando a primeira gravasse, e
// perdida com o popup fechado: a rodada 19 do Codex). Depois que a fila grava, abre com o nome
// novo.
TEST(test_nucleo_material_editado_na_fila)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "material-fila");
    App *app = t.app;
    Str8 error = {0};
    Db_MaterialImportStats stats = {0};
    test_ok(db_import_materiais(t.db, t.arena, str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS)),
                                S8("2026-11-19 14:00:00"), &stats, &error),
            error);
    t.local = TEST_MAT_DATE;
    t.db_changed = true;
    app_set_screen(app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    Str8 lp = S8(TEST_LP);
    test_mat_open(&t, lp);
    test_frame(&t);
    app_edit_material(app, S8(TEST_CRASE_KEY));
    test_frame(&t);
    CHECK(app->mat.popup.modal.open && app->mat.popup.editing);
    // O banco ocupado: salvar põe a edição na fila e fecha o popup.
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    ui_text_edit_set(&app->mat.popup.name, S8("Crase: o nome novo"));
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    test_frame(&t);
    test_frame(&t);
    CHECK(!app->mat.popup.modal.open);
    CHECK(app->writes.count == 1);
    // Editar de novo, com a primeira na fila: recusado, com o aviso.
    app_edit_material(app, S8(TEST_CRASE_KEY));
    test_frame(&t);
    test_frame(&t);
    CHECK(!app->mat.popup.modal.open);
    CHECK(str8_find(app->notice, S8("ainda está sendo gravado"), 0) < app->notice.len);
    // A trava passa, a fila grava, e o Editar abre com o nome novo.
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK(app->writes.count == 0);
    bool found = false;
    Db_Material saved = test_mat_in_db(&t, lp, S8(TEST_CRASE_KEY), &found);
    CHECK(found);
    CHECK_STR8(saved.title, S8("Crase: o nome novo"));
    app_edit_material(app, S8(TEST_CRASE_KEY));
    test_frame(&t);
    test_frame(&t);
    CHECK(app->mat.popup.modal.open);
    CHECK_STR8(ui_text_edit_text(&app->mat.popup.name), S8("Crase: o nome novo"));
    test_nucleo_free(&t, agent, "material-fila");
}

// O Salvar do popup que espera o banco ocupado e é recusado quando grava (uma importação mudou o
// material nesse meio tempo): o que o dono preencheu volta ao formulário, sobre a versão nova, e
// salvar de novo grava (o popup já tinha fechado, e a edição se perdia).
TEST(test_nucleo_material_conflito_na_fila)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "material-conflito");
    App *app = t.app;
    Str8 error = {0};
    test_ok(db_import_materiais(t.db, t.arena, str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS)),
                                S8("2026-11-19 14:00:00"), nullptr, &error),
            error);
    t.local = TEST_MAT_DATE;
    t.db_changed = true;
    app_set_screen(app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    Str8 lp = S8(TEST_LP);
    test_mat_open(&t, lp);
    test_frame(&t);
    app_edit_material(app, S8(TEST_CRASE_KEY));
    test_frame(&t);
    CHECK(app->mat.popup.modal.open && app->mat.popup.editing);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado e da recusa a seguir são esperados)\n");
    ui_text_edit_set(&app->mat.popup.name, S8("Crase: o que o dono escreveu"));
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    test_frame(&t);
    CHECK(!app->mat.popup.modal.open);
    CHECK(app->writes.count == 1);
    // A importação muda o material antes de a trava passar: a versão que o popup viu é velha.
    CHECK(sqlite3_exec(agent->conn,
                       "UPDATE material SET titulo = 'Crase: importado', alterado_em = "
                       "'2026-11-20 10:00:00' WHERE chave = '" TEST_CRASE_KEY "'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    test_frame(&t);
    CHECK(app->writes.count == 0);
    bool found = false;
    CHECK_STR8(test_mat_in_db(&t, lp, S8(TEST_CRASE_KEY), &found).title, S8("Crase: importado"));
    // O formulário volta com o que o dono escreveu, e salvar grava sobre a versão nova.
    CHECK(app->mat.popup.modal.open && app->mat.popup.editing);
    CHECK_STR8(ui_text_edit_text(&app->mat.popup.name), S8("Crase: o que o dono escreveu"));
    test_key_frame(&t, KEY_ENTER, MOD_CTRL);
    test_frame(&t);
    test_frame(&t);
    CHECK(!app->mat.popup.modal.open);
    CHECK_STR8(test_mat_in_db(&t, lp, S8(TEST_CRASE_KEY), &found).title,
               S8("Crase: o que o dono escreveu"));
    test_nucleo_free(&t, agent, "material-conflito");
}

// A estrela de uma nota com o banco ocupado: o primeiro clique vai para a fila (a memória segue com
// o que está gravado), e o segundo não repete a mesma intenção: espera a primeira gravar, com o
// aviso (dois cliques terminavam com a nota favorita).
TEST(test_nucleo_favorita_na_fila)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "favorita-fila");
    test_notes_import(&t, t.db, test_notas_json(t.arena), "2026-11-19 14:00:00");
    t.local = TEST_MAT_DATE;
    t.db_changed = true;
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    notes_set_favorite(t.app, S8("rl-regra"), true);
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    notes_set_favorite(t.app, S8("rl-regra"), true); // a memória ainda diz "não favorita"
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    CHECK(str8_find(t.app->notice, S8("ainda está sendo gravada"), 0) < t.app->notice.len);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    CHECK(test_note_in_db(&t, "rl-regra").favorite_at.len > 0);
    test_nucleo_free(&t, agent, "favorita-fila");
}

// A nota com a versão 2 da regra de três (o resto do lote de teste fica como está).
static const char TEST_NOTA_V2[] =
    "{\"formato\": \"concurseiro-notas\", \"versao\": 1, \"lote\": {\"chave\": \"notas-v2\", "
    "\"autor\": \"claude\", \"escrito_em\": \"2026-11-19 14:20:00\"}, \"notas\": ["
    "{\"chave\": \"rl-regra\", \"tipo\": \"resumo\", \"titulo\": \"Regra de três\", \"itens\": "
    "[{\"item\": \"" TEST_CARGO "/raciocinio-logico/aritmetica/regra-de-tres\", \"principal\": "
    "true}], \"markdown\": \"Grandezas proporcionais, agora com exemplos.\"}]}";

// A revisão de hoje de uma versão anterior trocada pela da versão nova, com o banco ocupado: dois
// cliques enfileiram uma gravação só, que troca as duas na mesma transação (a fila recebia apagar,
// marcar, apagar, e a revisão nova sumia).
TEST(test_nucleo_revisao_trocada_na_fila)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "revisao-fila");
    test_notes_import(&t, t.db, test_notas_json(t.arena), "2026-11-19 14:00:00");
    Str8 error = {0};
    CHECK(db_mark_note_reviewed(t.db, t.arena, S8("rl-regra"), 1, S8("2026-11-19 14:10:00"),
                                nullptr, &error));
    test_notes_import(&t, t.db, str8_cstr(TEST_NOTA_V2), "2026-11-19 14:30:00");
    t.local = TEST_MAT_DATE;
    t.db_changed = true;
    t.app->state.screen = APP_SCREEN_NOTAS;
    t.app->state.note = notes_slot(t.app, S8("rl-regra"));
    test_frame(&t);
    test_frame(&t);
    App *app = t.app;
    const Db_NoteSummary *s = &app->notes.note.summary;
    CHECK_EQ_INT(s->version, 2);
    CHECK(notes_reviewed_today(app, s) && !notes_reviewed_today_current(app, s));
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    notes_mark_reviewed(app);
    notes_mark_reviewed(app); // a memória ainda diz "a revisão de hoje é da v1"
    CHECK_EQ_INT((i64) app->writes.count, 1);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) app->writes.count, 0);
    Db_NoteSummary stored = test_note_in_db(&t, "rl-regra");
    CHECK_EQ_INT(stored.review_count, 1);
    CHECK_EQ_INT(stored.reviewed_version, 2);
    // A troca que falha não apaga a revisão de antes (uma transação só).
    CHECK(db_mark_note_reviewed(t.db, t.arena, S8("lp-crase"), 1, S8("2026-11-19 14:12:00"),
                                nullptr, &error));
    CHECK(!db_replace_note_review(t.db, t.arena, S8("lp-crase"), 9, S8("2026-11-19 15:00:00"),
                                  S8("2026-11-19 04:00:00"), nullptr, &error));
    CHECK_EQ_INT(test_note_in_db(&t, "lp-crase").review_count, 1);
    test_nucleo_free(&t, agent, "revisao-fila");
}

TEST(test_nucleo_write_queue_busy)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "ocupado");
    test_open_materia(&t, 0);
    // As gravações do dono no Edital são os assuntos abertos e fechados (o estudado é do agente):
    // abrir um assunto, outro, e fechar o primeiro de novo, com o banco preso.
    Str8 first = S8(TEST_LP "/morfologia");
    Str8 second = S8(TEST_LP "/sintaxe");
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    test_click_row(&t, first);
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    CHECK_EQ_INT(test_item(&t, first)->open, 1); // a tela abre na hora; a lembrança, na fila
    test_frame(&t);
    test_click_row(&t, second); // a fila não está vazia: entra atrás, sem tentar
    CHECK_EQ_INT((i64) t.app->writes.count, 2);
    test_frame(&t);
    test_click_row(&t, first);
    CHECK_EQ_INT((i64) t.app->writes.count, 3);
    CHECK(t.output.wake_at_us != 0 && t.output.wake_at_us <= t.time_us + APP_WRITES_RETRY_US);
    i64 idle_ms = test_nucleo_frame_ms(&t);                  // antes do prazo: a fila não tenta
    t.time_us += APP_WRITES_NOTICE_US + APP_WRITES_RETRY_US; // ainda presa: o aviso
    // A tentativa não espera a trava (os 250 ms do papel APP): o quadro não fica preso.
    CHECK(test_nucleo_frame_ms(&t) < idle_ms + 150);
    CHECK_EQ_INT((i64) t.app->writes.count, 3);
    CHECK(str8_starts_with(t.app->notice, S8("O banco está em uso por outro programa")));
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += APP_WRITES_RETRY_US;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    CHECK_STR8(t.app->notice, S8("Tudo gravado."));
    // Na ordem: o primeiro abriu e fechou (o fechar, depois), o segundo ficou aberto.
    CHECK_EQ_INT(test_item_in_db(&t, first).open, 0);
    CHECK_EQ_INT(test_item_in_db(&t, second).open, 1);
    CHECK(app_materia_open(t.app, 0));
    test_nucleo_free(&t, agent, "ocupado");
}

// A fila que esvazia com uma gravação recusada (não por ocupação) não diz "Tudo gravado.": o aviso
// da recusa fica (ele cobria o aviso da gravação que não foi feita).
TEST(test_nucleo_write_queue_refused)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "recusada");
    test_open_materia(&t, 0);
    Str8 first = S8(TEST_LP "/morfologia");
    Str8 second = S8(TEST_LP "/sintaxe");
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado e da recusa a seguir são esperados)\n");
    test_click_row(&t, first);
    test_frame(&t);
    test_click_row(&t, second);
    CHECK_EQ_INT((i64) t.app->writes.count, 2);
    t.time_us += APP_WRITES_NOTICE_US + APP_WRITES_RETRY_US;
    test_frame(&t);
    CHECK(str8_starts_with(t.app->notice, S8("O banco está em uso por outro programa")));
    // A segunda vai ser recusada de vez, a primeira passa.
    Str8 trigger = str8_fmt(t.arena,
                            "CREATE TEMP TRIGGER recusa BEFORE INSERT ON main.abertura "
                            "WHEN NEW.item = '%.*s' BEGIN SELECT RAISE(ABORT, 'recusada'); END",
                            (int) second.len, (const char *) second.data);
    CHECK(sqlite3_exec(t.db->conn, (const char *) trigger.data, nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += APP_WRITES_RETRY_US;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    CHECK_EQ_INT(test_item_in_db(&t, first).open, 1);
    CHECK_EQ_INT(test_item_in_db(&t, second).open, -1);
    CHECK(!str8_equal(t.app->notice, S8("Tudo gravado."))); // o aviso da recusa fica
    CHECK(t.app->notice.len > 0);
    // A fila seguinte, sem recusa, volta a dizer que gravou.
    CHECK(sqlite3_exec(t.db->conn, "DROP TRIGGER temp.recusa", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    CHECK(!t.app->writes.refused && !t.app->writes.noticed);
    test_nucleo_free(&t, agent, "recusada");
}

// Tirar da fila as gravações que perderam a razão (os rascunhos de uma resposta que acabou de ser
// enviada), no começo, no meio e no fim da lista: sai só o tipo e a chave pedidos, as outras ficam
// na ordem, e a contagem e o último ficam certos; a fila esvaziada zera.
TEST(test_nucleo_writes_drop)
{
    TestApp t;
    test_app_init(&t, 800, 600, 1.0f);
    App *app = t.app;
    struct {
        App_WriteKind kind;
        const char *key;
    } queue[] = {
        {APP_WRITE_DISC_DRAFT, "x"}, {APP_WRITE_OPEN, "a"},       {APP_WRITE_DISC_DRAFT, "x"},
        {APP_WRITE_OPEN, "b"},       {APP_WRITE_DISC_DRAFT, "y"}, {APP_WRITE_DISC_DRAFT, "x"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(queue); i++) {
        app_writes_push(app, &(App_Write) {.kind = queue[i].kind,
                                           .domain = DB_DOMAIN_COUNT,
                                           .text = {str8_cstr(queue[i].key)}});
    }
    CHECK_EQ_INT((i64) app->writes.count, 6);
    app_writes_drop(app, APP_WRITE_DISC_DRAFT, S8("x")); // o primeiro, um do meio e o último
    CHECK_EQ_INT((i64) app->writes.count, 3);
    const char *left[] = {"a", "b", "y"};
    u32 n = 0;
    for (App_Write *w = app->writes.first; w != nullptr; w = w->next, n++) {
        CHECK(n < 3 && str8_equal(w->text[0], str8_cstr(left[n])));
    }
    CHECK_EQ_INT(n, 3);
    CHECK(app->writes.last != nullptr && str8_equal(app->writes.last->text[0], S8("y")));
    app_writes_drop(app, APP_WRITE_DISC_DRAFT, S8("y")); // o último: o anterior vira o último
    CHECK(app->writes.last != nullptr && str8_equal(app->writes.last->text[0], S8("b")));
    app_writes_drop(app, APP_WRITE_OPEN, S8("a"));
    app_writes_drop(app, APP_WRITE_OPEN, S8("b"));
    CHECK_EQ_INT((i64) app->writes.count, 0);
    CHECK(app->writes.first == nullptr && app->writes.last == nullptr);
    app_writes_drop(app, APP_WRITE_OPEN, S8("b")); // a fila vazia: nada
    test_app_free(&t);
}

// O app que fecha com o banco ainda ocupado guarda a fila num arquivo de recuperação, e a abertura
// seguinte a refaz, na ordem; um arquivo que não confere (mexido) não é refeito.
TEST(test_nucleo_write_queue_recovery)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "recuperacao");
    test_open_materia(&t, 0);
    Str8 first = S8(TEST_LP "/morfologia");
    Str8 second = S8(TEST_LP "/sintaxe");
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    test_click_row(&t, first);
    test_frame(&t);
    test_click_row(&t, second);
    CHECK_EQ_INT((i64) t.app->writes.count, 2);
    app_writes_flush(t.app, 1); // o fechamento que desiste (uma tentativa, para o teste ser curto)
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    Str8 file = app_pending_path(t.app, t.arena);
    FileInfo info = {0};
    Str8 error = {0};
    CHECK(file_info(t.arena, file, &info, &error) && info.kind == FILE_KIND_REGULAR);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    // A abertura seguinte (um app novo no mesmo banco): as duas voltam à fila e gravam.
    test_app_restart(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 2);
    CHECK(file_info(t.arena, file, &info, &error) && info.kind == FILE_KIND_MISSING);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    CHECK_EQ_INT(test_item_in_db(&t, first).open, 1);
    CHECK_EQ_INT(test_item_in_db(&t, second).open, 1);
    // A marcação do dono de uma versão anterior (o tipo 0, que saiu em 30/11: o estudado é do
    // agente) fica de fora; as outras gravações do arquivo voltam. (Reaberto antes: a fila refeita
    // grava no banco, e a árvore em memória só a vê relida.)
    test_app_restart(&t);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    test_open_materia(&t, 0);
    test_click_row(&t, first); // fecha, na fila
    test_frame(&t);
    test_click_row(&t, second); // fecha, na fila
    CHECK_EQ_INT((i64) t.app->writes.count, 2);
    app_writes_flush(t.app, 1);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    Str8 data = {0};
    CHECK(file_read_all(t.arena, file, MB(1), &data, &error));
    u8 *old = PUSH_ARRAY(t.arena, u8, data.len);
    memcpy(old, data.data, data.len);
    old[16] = 0; // o tipo da primeira (depois de "MNTRFILA", da versão e da contagem)
    sha256_digest(str8(old, data.len - SHA256_DIGEST_BYTES), old + data.len - SHA256_DIGEST_BYTES);
    CHECK(file_write_atomic(t.arena, file, str8(old, data.len), &error));
    test_app_restart(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(test_item_in_db(&t, first).open, 1); // a "marcação" não foi refeita
    CHECK_EQ_INT(test_item_in_db(&t, second).open, 0);
    // Um arquivo mexido (um byte trocado) não entra: fica de lado, com outro nome.
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    test_open_materia(&t, 0);
    test_click_row(&t, first); // fecha, na fila
    CHECK_EQ_INT((i64) t.app->writes.count, 1);
    app_writes_flush(t.app, 1);
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK(file_read_all(t.arena, file, MB(1), &data, &error));
    u8 *bytes = PUSH_ARRAY(t.arena, u8, data.len);
    memcpy(bytes, data.data, data.len);
    bytes[data.len / 2] ^= 0x5Au;
    CHECK(file_write_atomic(t.arena, file, str8(bytes, data.len), &error));
    test_app_restart(&t);
    CHECK_EQ_INT((i64) t.app->writes.count, 0);
    CHECK(file_info(t.arena, file, &info, &error) && info.kind == FILE_KIND_MISSING);
    Str8 aside = str8_fmt(t.arena, "%.*s.recusado", (int) file.len, (const char *) file.data);
    CHECK(file_info(t.arena, aside, &info, &error) && info.kind == FILE_KIND_REGULAR);
    CHECK_EQ_INT(test_item_in_db(&t, first).open, 1); // o fechar mexido não foi refeito
    test_nucleo_free(&t, agent, "recuperacao");
}

// Com o banco ocupado por outra conexão, salvar, excluir e restaurar um material não se perdem: o
// popup fecha, as gravações entram na fila (em ordem) e a tela mostra tudo quando ela passa.
TEST(test_nucleo_material_writes_busy)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "mat-ocupado");
    Str8 error = {0};
    test_ok(db_import_materiais(t.db, t.arena, str8(TEST_MATERIAIS, sizeof(TEST_MATERIAIS)),
                                S8("2026-11-19 14:00:00"), nullptr, &error),
            error);
    t.local = TEST_MAT_DATE;
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    test_mat_open(&t, S8(TEST_CE));
    App *app = t.app;
    App_MatPopup *popup = &app->mat.popup;
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    CHECK(popup->modal.open);
    ui_text_edit_set(&popup->link, S8("https://www.planalto.gov.br/ocupado.pdf"));
    ui_text_edit_set(&popup->name, S8("Material do banco ocupado"));
    popup->type = app_mat_type_index(app, S8("pdf"));
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    CHECK_EQ_INT(mat_popup_save(app), APP_MAT_FIELD_COUNT);
    test_frame(&t);
    CHECK(!popup->modal.open);
    CHECK_EQ_INT((i64) app->writes.count, 1);
    // Excluir um material existente também entra na fila, atrás do Salvar.
    Str8 key = S8("ce-principios-video");
    CHECK(app_mat_delete(app, key, (Str8) {0}));
    CHECK_EQ_INT((i64) app->writes.count, 2);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM material WHERE titulo = 'Material do banco "
                              "ocupado'"),
               S8("0"));
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += APP_WRITES_RETRY_US;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) app->writes.count, 0);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM material WHERE titulo = 'Material do banco "
                              "ocupado'"),
               S8("1"));
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM material WHERE chave = 'ce-principios-video' "
                              "AND excluido_em IS NOT NULL"),
               S8("1"));
    CHECK(test_mat_row(&t, key) == nullptr || !test_mat_row(&t, key)->navigable);
    // A exclusão que a fila gravou oferece o Desfazer agora, e ele devolve o material (pela fila, o
    // Desfazer não vinha).
    CHECK(app->undo.kind == APP_UNDO_DELETE_MATERIAL && app->notice_undo);
    CHECK_STR8(app->notice, S8("Material excluído"));
    app_mat_restore(app);
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM material WHERE chave = 'ce-principios-video' "
                              "AND excluido_em IS NULL"),
               S8("1"));
    test_nucleo_free(&t, agent, "mat-ocupado");
}

// Sem vigia (a plataforma não conseguiu vigiar o -wal), o app pede um despertar a cada 2 s com a
// janela visível e confere o banco nele; com vigia, parado, não pede nada.
TEST(test_nucleo_periodic_poll)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "periodica");
    test_frame(&t);
    test_settle(&t, 60);
    CHECK(test_idle(&t)); // com vigia
    t.no_watch = true;
    test_frame(&t);
    CHECK(t.output.wake_at_us != 0 && t.output.wake_at_us <= t.time_us + APP_POLL_PERIOD_US);
    u32 crono = t.app->gens[DB_DOMAIN_CRONOGRAMA];
    Str8 error = {0};
    test_ok(db_journal_add(agent, t.arena, DB_DOMAIN_CRONOGRAMA, S8("tudo"), S8("atualizar"),
                           (Str8) {0}, nullptr, &error),
            error);
    t.time_us = MAX(t.time_us, t.output.wake_at_us);
    test_frame(&t);
    CHECK(t.app->gens[DB_DOMAIN_CRONOGRAMA] > crono);
    test_nucleo_free(&t, agent, "periodica");
}

// A personalização gravada pelo agente (outra conexão) chega ao app aberto: a cor de uma matéria
// (aparencia.materia.cor, e as outras desviam dela) e as seções da Evolução
// (organizacao.evolucao.secoes), com o aviso das ocultas no fim da página e o Mostrar, que as traz
// sem gravar nada.
TEST(test_nucleo_personalizacao)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "personalizacao");
    t.semantics = true;
    t.local = TEST_THURSDAY;
    Str8 error = {0};
    test_ok(db_import_cronograma(agent, t.arena, str8(TEST_SEMANA, sizeof(TEST_SEMANA)),
                                 S8("2026-11-15 20:41:00"), nullptr, &error),
            error);
    t.db_changed = true;
    test_frame(&t);
    i32 lp = app_materia_of(t.app, S8(TEST_LP));
    ASSERT(lp >= 0);
    CHECK_EQ_INT(t.app->materias[lp].color, (u32) lp % APP_SUBJECT_COLOR_COUNT); // pela ordem

    // Os nomes da paleta do app são as opções do catálogo, na mesma ordem.
    Str8List names = {0};
    for (u32 c = 0; c < APP_SUBJECT_COLOR_COUNT; c++) {
        str8_list_push(t.arena, &names, str8_cstr(APP_SUBJECT_COLOR_NAMES[c]));
    }
    sqlite3_stmt *stmt = nullptr;
    ASSERT(sqlite3_prepare_v2(t.db->conn,
                              "SELECT group_concat(o.value, ',' ORDER BY o.key) FROM "
                              "personalizacao_catalogo AS c, json_each(c.opcoes) AS o "
                              "WHERE c.chave = 'aparencia.materia.cor'",
                              -1, &stmt, nullptr) == SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW);
    CHECK_STR8(db_column_view(stmt, 0), str8_list_join(t.arena, &names, S8(",")));
    sqlite3_finalize(stmt);

    Str8 file = S8("{\"formato\": \"concurseiro-personalizacao\", \"versao\": 1, \"lote\": "
                   "{\"chave\": \"fase\", \"autor\": \"claude\", \"escrito_em\": "
                   "\"2026-11-19 07:00:00\"}, \"ajustes\": [{\"chave\": \"aparencia.materia.cor\", "
                   "\"alvo\": \"" TEST_CE "\", \"valor\": \"ambar\"}, {\"chave\": "
                   "\"organizacao.evolucao.secoes\", \"valor\": [\"consistencia\", "
                   "\"observacoes\"]}, {\"chave\": \"meta.acerto\", \"alvo\": \"" TEST_LP
                   "\", \"valor\": 80}]}");
    test_ok(
        db_import_personalizacao(agent, t.arena, file, S8("2026-11-19 08:00:00"), nullptr, &error),
        error);
    t.db_changed = true;
    test_frame(&t);
    // O âmbar (a terceira da paleta) é a cor da ordem de outra matéria: ela desvia para a próxima
    // livre, e as quatro ficam diferentes; a Língua Portuguesa fica com a dela.
    i32 ce = app_materia_of(t.app, S8(TEST_CE));
    ASSERT(ce >= 0 && t.app->cargo.materia_count <= APP_SUBJECT_COLOR_COUNT);
    CHECK_EQ_INT(t.app->materias[ce].color, 2u);
    // A meta de acerto chega à matéria dela (as cores do acerto e a capa de Questões a usam).
    CHECK_EQ_INT(t.app->materias[lp].accuracy_goal, 80u);
    CHECK_EQ_INT(t.app->materias[ce].accuracy_goal, 0u);
    CHECK_EQ_INT(t.app->materias[lp].color, (u32) lp % APP_SUBJECT_COLOR_COUNT);
    u32 seen = 0;
    for (u32 m = 0; m < t.app->cargo.materia_count; m++) {
        CHECK((seen & (1u << t.app->materias[m].color)) == 0);
        seen |= 1u << t.app->materias[m].color;
    }

    // A Evolução: só as duas seções, na ordem do arquivo, e o aviso das seis ocultas.
    app_set_screen(t.app, APP_SCREEN_EVOLUCAO);
    test_frame(&t);
    test_frame(&t);
    App_Evolucao *e = &t.app->evolucao;
    CHECK_STR8(e->source.sections, S8("consistencia,observacoes"));
    Str8 notice = S8("6 seções ocultas pelo seu agente: Etapas da preparação, Estudo teórico e "
                     "último simulado, Evolução da taxa de acerto, Atividade de estudo, Evolução "
                     "da nota nos simulados e Progresso por disciplina.");
    CHECK(ui_access_find(t.app->ui, UI_ROLE_TEXT, notice) != nullptr);
    CHECK(ui_access_find(t.app->ui, UI_ROLE_HEADING, S8("Estudo teórico")) == nullptr);
    CHECK(ui_access_find(t.app->ui, UI_ROLE_HEADING, S8("Consistência")) != nullptr);
    CHECK_STR8(test_semantic_gaps(&t), S8(""));
    const UI_AccessNode *show = ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Mostrar"));
    CHECK(show != nullptr);
    if (show != nullptr) {
        test_click_id(&t, show->id);
        test_frame(&t);
        test_frame(&t);
    }
    CHECK(e->show_hidden);
    CHECK(ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Ocultar")) != nullptr);
    CHECK(ui_access_find(t.app->ui, UI_ROLE_HEADING, S8("Estudo teórico")) != nullptr);
    CHECK_STR8(e->source.sections, S8("consistencia,observacoes")); // nada gravado
    test_nucleo_free(&t, agent, "personalizacao");
}

// Preferências gravadas por outro processo (tema, virada do dia) chegam ao app aberto no quadro
// seguinte; a que o dono mudou e ainda não foi gravada fica como está.
TEST(test_nucleo_settings_elsewhere)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "preferencias");
    test_frame(&t);
    CHECK_EQ_INT(t.app->state.theme, APP_THEME_SYSTEM);
    i32 turn = t.app->day_turn;
    u32 crono = t.app->gens[DB_DOMAIN_CRONOGRAMA];
    Str8 error = {0};
    test_ok(db_set_setting(agent, t.arena, S8("tema"), S8("escuro"), &error), error);
    test_ok(db_set_setting(agent, t.arena, S8("dia_vira_as"), S8("06:30"), &error), error);
    t.db_changed = true;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.app->state.theme, APP_THEME_DARK);
    CHECK_EQ_INT(t.app->day_turn, 6 * 60 + 30);
    CHECK(t.app->day_turn != turn);
    CHECK(t.app->gens[DB_DOMAIN_CRONOGRAMA] > crono);
    CHECK_EQ_INT(t.app->saved.theme,
                 APP_THEME_DARK); // relida, não "mudada pelo dono": sem regravar
    // O dono mudou o zoom e a gravação ainda não rodou: a leitura de fora não o desfaz.
    t.app->state.zoom = 1.25f;
    test_ok(db_set_setting(agent, t.arena, S8("tema"), S8("claro"), &error), error);
    t.db_changed = true;
    app_db_poll(t.app);
    app_settings_refresh(t.app);
    CHECK_EQ_INT(t.app->state.theme, APP_THEME_LIGHT);
    CHECK(t.app->state.zoom == 1.25f && t.app->saved.zoom != 1.25f);
    test_nucleo_free(&t, agent, "preferencias");
}

// Ponta a ponta com o app aberto: o agente (outra conexão, como a ferramenta dos agentes) grava um
// bloco no cronograma, uma nota e troca o edital em estudo; o vigia do -wal (file_watch_*, o mesmo
// da plataforma) acorda a cada gravação, e o app mostra cada mudança no quadro seguinte, sem
// reabrir e sem troca de tela.
TEST(test_nucleo_end_to_end)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "ponta");
    t.local = TEST_THURSDAY;
    Str8 wal = str8_fmt(t.arena, "%s-wal", sqlite3_db_filename(t.db->conn, "main"));
    Str8 error = {0};
    FileWatch *watch = file_watch_open(t.arena, wal, &error);
    ASSERT(watch != nullptr);
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->state.screen == APP_SCREEN_CRONOGRAMA && !t.app->crono.has_plan);

    // Um bloco (a semana de teste).
    test_ok(db_import_cronograma(agent, t.arena, str8(TEST_SEMANA, sizeof(TEST_SEMANA)),
                                 S8("2026-11-15 20:41:00"), nullptr, &error),
            error);
    CHECK(file_watch_wait(watch, 5000) == FILE_WATCH_CHANGED);
    t.db_changed = true;
    test_frame(&t);
    const Db_CronoDay *today = app_crono_day(t.app, t.app->crono_day);
    CHECK(t.app->crono.has_plan && today != nullptr && today->block_count > 0);

    // Uma nota, com a aba Notas aberta.
    app_set_screen(t.app, APP_SCREEN_NOTAS);
    test_frame(&t);
    u32 notes = t.app->notes.list.note_count;
    test_notes_import(&t, agent, test_notas_json(t.arena), "2026-11-19 14:00:00");
    while (file_watch_wait(watch, 50) == FILE_WATCH_CHANGED) {
    }
    t.db_changed = true;
    test_frame(&t);
    CHECK(t.app->notes.list.note_count > notes);

    // O edital em estudo trocado pelo agente: o app inteiro passa a mostrar o outro.
    test_ok(db_import_edital(agent, t.arena, test_nucleo_other_edital(&t), nullptr, &error), error);
    test_ok(db_set_active_cargo(agent, t.arena, S8("concordia-2026/outro-cargo"), &error), error);
    CHECK(file_watch_wait(watch, 5000) == FILE_WATCH_CHANGED);
    t.db_changed = true;
    test_frame(&t);
    CHECK_STR8(t.app->cargo.key, S8("concordia-2026/outro-cargo"));
    CHECK_EQ_INT((i64) t.app->notes.list.note_count, 0); // as notas eram do outro edital
    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_frame(&t);
    CHECK(!t.app->crono.has_plan); // o plano também
    file_watch_cancel(watch);
    file_watch_close(watch);
    test_nucleo_free(&t, agent, "ponta");
}

// Configurações: o edital em estudo troca de verdade (db_set_active_cargo e o edital relido no
// lugar), e a lista mostra o escolhido como o ativo. Com o agente num pedido, a troca é recusada
// (ele grava no edital em estudo); a conversa do chat é a do edital e troca com ele.
TEST(test_nucleo_config_switch)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "config-troca");
    Str8 error = {0};
    test_ok(db_import_edital(agent, t.arena, test_nucleo_other_edital(&t), nullptr, &error), error);
    Str8 now = S8("2026-11-19 10:00:00");
    Db_AgentNew reg = {.kind = DB_AGENT_CLAUDE,
                       .command = S8("/opt/claude/claude"),
                       .version = S8("2.1"),
                       .models = S8("opus"),
                       .efforts = S8("high")};
    test_ok(db_agent_register(agent, t.arena, &reg, now, &error), error);
    i64 turn = 0;
    test_ok(
        db_assistant_send(agent, t.arena, S8("terminal"), S8("Oi"), (Str8) {0}, now, &turn, &error),
        error);
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    t.db_changed = true;
    test_frame(&t);
    App_Configuracoes *c = &t.app->configuracoes;
    CHECK_EQ_INT((i64) c->cargo_count, 2);
    Str8 before = str8_copy(t.arena, t.app->cargo.key);
    i64 conversation = t.app->assistant.view.conversation;
    CHECK(conversation != 0 && t.app->assistant.view.open_turn == turn);
    // O seletor escolhe o outro (como o combobox faz) e a troca é recusada: ele volta ao edital em
    // estudo de verdade, sem a ficha mostrar o recusado.
    for (u32 i = 0; i < c->cargo_count; i++) {
        if (!c->cargos[i].active) {
            c->edital.selected = (i32) i;
        }
    }
    config_request_switch(t.app, S8("concordia-2026/outro-cargo"));
    test_frame(&t);
    test_frame(&t);
    CHECK_STR8(t.app->cargo.key, before);
    CHECK(str8_find(t.app->notice, S8("espere a resposta"), 0) < t.app->notice.len);
    ASSERT(c->edital.selected >= 0);
    CHECK(c->cargos[c->edital.selected].active);
    CHECK_STR8(c->cargos[c->edital.selected].key, before);
    test_ok(db_assistant_finish(agent, t.arena, turn, DB_TURN_CONCLUIDO, S8("Ok"), (Str8) {0}, now,
                                &error),
            error);
    t.db_changed = true;
    test_frame(&t);
    config_request_switch(t.app, S8("concordia-2026/outro-cargo"));
    test_frame(&t);
    test_frame(&t);
    CHECK_STR8(t.app->cargo.key, S8("concordia-2026/outro-cargo"));
    CHECK_EQ_INT(t.app->assistant.view.conversation, 0); // o outro edital ainda não conversou
    CHECK_STR8(test_query(&t, "SELECT valor FROM configuracao WHERE chave = 'cargo_ativo'"),
               S8("concordia-2026/outro-cargo"));
    ASSERT(c->edital.selected >= 0);
    CHECK(c->cargos[c->edital.selected].active);
    CHECK_STR8(c->cargos[c->edital.selected].key, S8("concordia-2026/outro-cargo"));
    test_nucleo_free(&t, agent, "config-troca");
}

// Um arquivo na pasta do banco de teste.
static Str8 test_nucleo_file(TestApp *t, const char *name, Str8 data)
{
    Str8 folder = db_folder(t->db, t->arena);
    Str8 path = str8_fmt(t->arena, "%.*s/%s", (int) folder.len, (const char *) folder.data, name);
    Str8 error = {0};
    test_ok(file_write_atomic(t->arena, path, data, &error), error);
    return path;
}

// Abre o popup do pós-edital com o PDF `path` e preenche o cargo e a rotina.
static void test_nucleo_popup(TestApp *t, Str8 path)
{
    config_popup_open(t->app, APP_CONFIG_POS, 0);
    config_popup_set_pdf(t->app, path);
    App_ConfigPopup *p = &t->app->configuracoes.popup;
    ui_text_edit_set(&p->cargo, S8("Analista de Gestão"));
    ui_text_edit_set(&p->routine, S8("Trabalho das 8 às 17; estudo à noite."));
    test_frame(t);
}

// O envio do PDF cria um pedido de verdade: o PDF copiado para a pasta de dados com o SHA-256 no
// nome, a linha "recebido" com os parâmetros, a fila mostrada a partir do banco. Um arquivo que não
// é PDF é recusado e o popup continua aberto, com o que foi preenchido. Fechar com algo preenchido
// pede confirmação. O agente conclui o pedido: o selo "Analisado" vem da proveniência. O dono
// desiste de outro pedido. O pedido enviado com o banco ocupado vai para a fila com a cópia do PDF,
// não com o arquivo de origem: o dono apaga o original antes de a fila gravar, e o pedido grava
// mesmo assim, com o nome original.
TEST(test_nucleo_pedido_na_fila)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "pedido-fila");
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    test_frame(&t);
    App_ConfigPopup *p = &t.app->configuracoes.popup;
    Str8 pdf = S8("%PDF-1.7\n1 0 obj\n<< /Type /Catalog >>\nendobj\n%%EOF\n");
    Str8 original = test_nucleo_file(&t, "Edital da fila.pdf", pdf);
    test_nucleo_popup(&t, original);
    CHECK(sqlite3_exec(agent->conn, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK);
    fprintf(stderr, "  (os avisos de banco ocupado a seguir são esperados)\n");
    CHECK_EQ_INT((i64) config_popup_send(t.app), APP_CONFIG_FIELD_COUNT);
    test_frame(&t);
    test_frame(&t);
    CHECK(!p->modal.open);
    CHECK(t.app->writes.count == 1);
    Str8 error = {0};
    test_ok(file_delete(t.arena, original, &error), error); // o dono tira o PDF de onde estava
    CHECK(sqlite3_exec(agent->conn, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK);
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->writes.count == 0);
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_digest(pdf, digest);
    Str8 hex = sha256_hex(t.arena, digest);
    CHECK_STR8(test_query(&t, "SELECT estado || '|' || nome_original || '|' || sha256 FROM pedido"),
               str8_fmt(t.arena, "recebido|Edital da fila.pdf|%.*s", (int) hex.len,
                        (const char *) hex.data));
    test_nucleo_free(&t, agent, "pedido-fila");
}

TEST(test_nucleo_config_requests)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "config-pedido");
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    test_frame(&t);
    App_Configuracoes *c = &t.app->configuracoes;
    App_ConfigPopup *p = &c->popup;
    CHECK_EQ_INT((i64) c->request_count, 0);

    // Não é PDF: recusado, o popup fica.
    test_nucleo_popup(&t, test_nucleo_file(&t, "edital.txt", S8("texto qualquer")));
    CHECK_EQ_INT((i64) config_popup_send(t.app), APP_CONFIG_FIELD_COUNT);
    test_frame(&t);
    CHECK(p->modal.open);
    // O motivo fica junto do PDF, não num aviso passageiro.
    CHECK(str8_find(p->errors[CONFIG_FIELD_PDF], S8("não é um PDF"), 0) <
          p->errors[CONFIG_FIELD_PDF].len);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM pedido"), S8("0"));
    // Fechar com algo preenchido: a confirmação; de novo, volta a preencher.
    config_popup_request_close(t.app);
    CHECK(p->modal.open && p->confirm);
    config_popup_request_close(t.app);
    CHECK(p->modal.open && !p->confirm);
    app_modal_close(t.app, &p->modal);
    test_frame(&t);

    // Um PDF: o pedido de verdade.
    Str8 pdf = S8("%PDF-1.7\n1 0 obj\n<< /Type /Catalog >>\nendobj\n%%EOF\n");
    test_nucleo_popup(&t, test_nucleo_file(&t, "Edital Concórdia.pdf", pdf));
    CHECK_EQ_INT((i64) config_popup_send(t.app), APP_CONFIG_FIELD_COUNT);
    test_frame(&t);
    test_frame(&t);
    CHECK(!p->modal.open);
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_digest(pdf, digest);
    Str8 hex = sha256_hex(t.arena, digest);
    CHECK_STR8(test_query(&t, "SELECT estado || '|' || nome_original || '|' || sha256 FROM pedido"),
               str8_fmt(t.arena, "recebido|Edital Concórdia.pdf|%.*s", (int) hex.len,
                        (const char *) hex.data));
    CHECK_STR8(test_query(&t, "SELECT (parametros ->> '$.cargo') || '|' || (parametros ->> "
                              "'$.tempo') || '|' || json_array_length(parametros, '$.dias') "
                              "FROM pedido"),
               S8("Analista de Gestão|auto|5"));
    Str8 folder = db_folder(t.db, t.arena);
    Str8 copy = {0};
    Str8 error = {0};
    test_ok(
        file_read_all(t.arena,
                      str8_fmt(t.arena, "%.*s/arquivos/editais/%.*s.pdf", (int) folder.len,
                               (const char *) folder.data, (int) hex.len, (const char *) hex.data),
                      KB(64), &copy, &error),
        error);
    CHECK_STR8(copy, pdf);
    CHECK_EQ_INT((i64) c->request_count, 1);
    ASSERT(c->request_count == 1);
    CHECK(c->requests[0].state == DB_REQUEST_RECEBIDO);
    CHECK(config_analysis_of(c, S8(TEST_CARGO)) == nullptr);

    // O pedido que o banco recusa (os parâmetros não são um objeto) deixa o PDF na pasta (apagá-lo
    // apagava o de outro processo que pedisse o mesmo PDF ao mesmo tempo: a rodada 10 do Codex); o
    // mesmo PDF de um pedido aberto, recusado, não leva o arquivo do outro.
    Str8 refused_pdf = S8("%PDF-1.7\n% recusado\n%%EOF\n");
    sha256_digest(refused_pdf, digest);
    Str8 refused_hex = sha256_hex(t.arena, digest);
    Str8 refused_copy = str8_fmt(t.arena, "%.*s/arquivos/editais/%.*s.pdf", (int) folder.len,
                                 (const char *) folder.data, (int) refused_hex.len,
                                 (const char *) refused_hex.data);
    CHECK(!import_request(t.db, t.arena, DB_REQUEST_ANALISE_EDITAL,
                          test_nucleo_file(&t, "recusado.pdf", refused_pdf), S8("[1]"),
                          S8("2026-11-18 09:30:00"), nullptr, &error));
    FileInfo kept = {0};
    CHECK(file_info(t.arena, refused_copy, &kept, &error) && kept.kind == FILE_KIND_REGULAR);
    CHECK(!import_request(t.db, t.arena, DB_REQUEST_ANALISE_EDITAL,
                          test_nucleo_file(&t, "de novo.pdf", pdf), S8("{}"),
                          S8("2026-11-18 09:31:00"), nullptr, &error));
    test_ok(
        file_read_all(t.arena,
                      str8_fmt(t.arena, "%.*s/arquivos/editais/%.*s.pdf", (int) folder.len,
                               (const char *) folder.data, (int) hex.len, (const char *) hex.data),
                      KB(64), &copy, &error),
        error);

    // O agente analisa e conclui: o selo vem do pedido.
    i64 id = c->requests[0].id;
    test_ok(db_request_update(agent, t.arena, id, DB_REQUEST_EM_ANDAMENTO, (Str8) {0}, (Str8) {0},
                              S8("2026-11-18 10:00:00"), &error),
            error);
    test_ok(db_request_update(agent, t.arena, id, DB_REQUEST_CONCLUIDO, S8("Edital importado"),
                              S8(TEST_CARGO), S8("2026-11-18 10:05:00"), &error),
            error);
    t.db_changed = true;
    test_frame(&t);
    CHECK(c->requests[0].state == DB_REQUEST_CONCLUIDO);
    CHECK(config_analysis_of(c, S8(TEST_CARGO)) != nullptr);

    // Outro pedido, de um PDF num caminho com acento, espaço e mais de 260 caracteres (no Windows,
    // valem pelos caminhos longos do manifesto e do sistema), e o dono desiste dele (a confirmação
    // confirmou). Num Windows sem os caminhos longos ligados, o caminho é o limite e não o
    // programa: o pedido se faz num caminho curto (o Wine não impõe o limite).
    Str8 deep = str8_fmt(t.arena, "%.*s/Pasta com espaço ção/%0200d", (int) folder.len,
                         (const char *) folder.data, 0);
    u64 length = 0;
    if (file_path_too_long(
            t.arena,
            str8_fmt(t.arena, "%.*s/outro edital.pdf", (int) deep.len, (const char *) deep.data),
            &length)) {
        fprintf(stderr, "  (os caminhos longos estão desligados neste Windows: o pedido vai num "
                        "caminho curto)\n");
        deep = str8_fmt(t.arena, "%.*s/Pasta com espaço ção", (int) folder.len,
                        (const char *) folder.data);
    }
    test_ok(file_make_dirs(t.arena, deep, &error), error);
    Str8 far = str8_fmt(t.arena, "%.*s/outro edital.pdf", (int) deep.len, (const char *) deep.data);
    CHECK(far.len > 260 || length > 0);
    test_ok(file_write_atomic(t.arena, far, S8("%PDF-1.4 outro"), &error), error);
    test_nucleo_popup(&t, far);
    CHECK_EQ_INT((i64) config_popup_send(t.app), APP_CONFIG_FIELD_COUNT);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) c->request_count, 2);
    CHECK_STR8(test_query(&t, "SELECT nome_original FROM pedido ORDER BY id DESC LIMIT 1"),
               S8("outro edital.pdf"));
    ASSERT(c->request_count == 2);
    c->cancel = c->requests[0].id; // o mais novo primeiro
    test_frame(&t);
    test_frame(&t);
    CHECK(c->requests[0].state == DB_REQUEST_CANCELADO);
    CHECK_STR8(test_query(&t, "SELECT ator FROM mudanca WHERE dominio = 'pedido' ORDER BY id DESC "
                              "LIMIT 1"),
               S8("dono"));
    test_nucleo_free(&t, agent, "config-pedido");
}

// "Adicionar edital": ←/→ trocam o tipo na escolha; o pré-edital vai para a fila sem PDF, com o
// objetivo e a previsão da prova ("AAAA-MM"), que não pode vir antes do início; o pós-edital sem
// o PDF é recusado no popup.
TEST(test_nucleo_config_pre_edital)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "config-pre");
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    test_frame(&t);
    App_Configuracoes *c = &t.app->configuracoes;
    App_ConfigPopup *p = &c->popup;

    config_chooser_open(t.app, 0);
    test_frame(&t);
    CHECK(c->chooser.open && c->chooser_kind == APP_CONFIG_POS);
    CHECK(config_chooser_key(t.app, KEY_LEFT));
    CHECK(c->chooser_kind == APP_CONFIG_PRE);
    CHECK(config_chooser_key(t.app, KEY_RIGHT));
    CHECK(c->chooser_kind == APP_CONFIG_POS);
    app_modal_close(t.app, &c->chooser);
    test_frame(&t);
    CHECK(!config_chooser_key(t.app, KEY_LEFT)); // fechada, as setas são da tela

    // Pós-edital sem o PDF: o popup pede o arquivo.
    config_popup_open(t.app, APP_CONFIG_POS, 0);
    ui_text_edit_set(&p->cargo, S8("Analista"));
    ui_text_edit_set(&p->routine, S8("À noite."));
    test_frame(&t);
    CHECK_EQ_INT((i64) config_popup_send(t.app), CONFIG_FIELD_PDF);
    CHECK_STR8(p->errors[CONFIG_FIELD_PDF], S8("Escolha o PDF do edital."));
    app_modal_close(t.app, &p->modal);
    test_frame(&t);

    // A máscara das datas: só algarismos, as barras sozinhas (o texto colado de uma vez, com o
    // cursor no fim: só a barra que acabou de ser digitada completa com zero).
    UI_TextEdit *day = &p->start;
    const char *const day_cases[][2] = {
        {"24112026", "24/11/2026"},
        {"5465465", "54/65/465"},
        {"1/5/2027", "1/5/2027"},
        {"24/", "24/"},
        {"2a4-1", "24/1"},
        {"241120261999", "24/11/2026"},
        {"", ""},
    };
    for (u32 i = 0; i < ARRAY_COUNT(day_cases); i++) {
        ui_text_edit_set(day, str8_cstr(day_cases[i][0]));
        config_mask_day(day);
        CHECK_STR8(ui_text_edit_text(day), str8_cstr(day_cases[i][1]));
        CHECK_EQ_INT(day->cursor, day->len);
    }
    ui_text_edit_set(&p->exam, S8("032027"));
    config_mask_month(&p->exam);
    CHECK_STR8(ui_text_edit_text(&p->exam), S8("03/2027"));
    ui_text_edit_set(&p->exam, S8("3/2027"));
    config_mask_month(&p->exam);
    CHECK_STR8(ui_text_edit_text(&p->exam), S8("3/2027"));
    // O cursor no meio fica depois do mesmo algarismo: "24|112026" vira "24|/11/2026".
    ui_text_edit_set(day, S8("24112026"));
    day->cursor = day->anchor = 2;
    config_mask_day(day);
    CHECK_EQ_INT(day->cursor, 2);
    // A edição no meio, tecla a tecla (o texto e o cursor logo depois da tecla, a barra "|"): a
    // barra digitada completa com zero; apagar deixa o grupo curto, sem zero, e o algarismo novo
    // entra nele; num grupo cheio, o digitado sobrescreve o seguinte (no fim do grupo, o primeiro
    // do próximo); no fim da data inteira, nada entra.
    const char *const edits[][2] = {
        {"1/|", "01/|"},
        {"02/1|/2026", "02/1|/2026"},
        {"02/15|/2026", "02/15|/2026"},
        {"02/15|2/2026", "02/15|/2026"},
        {"025|/12/2026", "02/5|2/2026"},
        {"0|/12/2026", "0|/12/2026"},
        {"0/12/20261|", "0/12/2026|"},
        {"02/12/20267|", "02/12/2026|"},
        {"5|02/12/2026", "5|2/12/2026"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(edits); i++) {
        Str8 typed = str8_cstr(edits[i][0]);
        Str8 want = str8_cstr(edits[i][1]);
        u64 at = str8_find(typed, S8("|"), 0);
        u64 want_at = str8_find(want, S8("|"), 0);
        ui_text_edit_set(day, str8_fmt(t.arena, "%.*s%.*s", (int) at, (const char *) typed.data,
                                       (int) (typed.len - at - 1u),
                                       (const char *) typed.data + at + 1u));
        day->cursor = day->anchor = (u32) at;
        config_mask_day(day);
        CHECK_STR8(ui_text_edit_text(day),
                   str8_fmt(t.arena, "%.*s%.*s", (int) want_at, (const char *) want.data,
                            (int) (want.len - want_at - 1u),
                            (const char *) want.data + want_at + 1u));
        CHECK_EQ_INT(day->cursor, want_at);
    }

    // Pré-edital: a previsão inválida e antes do início; depois, o pedido sem PDF.
    config_popup_open(t.app, APP_CONFIG_PRE, 0);
    ui_text_edit_set(&p->cargo, S8("Polícia Federal"));
    ui_text_edit_set(&p->routine, S8("Trabalho de dia; estudo à noite."));
    ui_text_edit_set(&p->exam, S8("13/2027"));
    test_frame(&t);
    CHECK_EQ_INT((i64) config_popup_send(t.app), CONFIG_FIELD_EXAM);
    CHECK_STR8(p->errors[CONFIG_FIELD_EXAM], S8("Use mm/aaaa (por exemplo, 03/2027)."));
    ui_text_edit_set(&p->exam, S8("10/2026"));
    CHECK_EQ_INT((i64) config_popup_send(t.app), CONFIG_FIELD_EXAM);
    CHECK_STR8(p->errors[CONFIG_FIELD_EXAM], S8("A prova não pode vir antes do início."));
    ui_text_edit_set(&p->exam, S8("3/2027"));
    CHECK_EQ_INT((i64) config_popup_send(t.app), APP_CONFIG_FIELD_COUNT);
    test_frame(&t);
    test_frame(&t);
    CHECK(!p->modal.open);
    CHECK_STR8(test_query(&t, "SELECT tipo || '|' || estado || '|' || (arquivo IS NULL) || '|' || "
                              "(parametros ->> '$.objetivo') || '|' || "
                              "(parametros ->> '$.previsao_prova') FROM pedido"),
               S8("plano_pre_edital|recebido|1|Polícia Federal|2027-03"));
    CHECK_EQ_INT((i64) c->request_count, 1);
    if (c->request_count == 1) {
        CHECK_STR8(c->requests[0].goal, S8("Polícia Federal"));
    }
    test_nucleo_free(&t, agent, "config-pre");
}
