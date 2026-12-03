// test_assistente.inc — o assistente de IA no app (incluído por test_app.c; app_assistente.c,
// app_assistente_desenho.c, screens/configuracoes_agente.c): sem agente, o balão bloqueado leva a
// Configurações; o agente que se registra (outro processo) destrava; o pedido pelo campo (Enter
// envia, Shift+Enter quebra a linha) vira um turno na fila com o contexto da tela e o pedido à
// plataforma de lançar o runner; parar cancela; Esc fecha; a sugestão do Cronograma vazio abre o
// balão com o pedido pronto (Cancelar dispensa, Aprovar envia); Configurações copia o prompt de
// configuração, grava o modelo padrão e as permissões e desvincula com confirmação.

// O agente se registra pela ferramenta (outro processo, `agent`); o vigia do -wal vê a gravação.
static void test_assist_register(TestApp *t, Db *agent)
{
    Str8 error = {0};
    test_ok(db_agent_register(agent, t->arena,
                              &(Db_AgentNew) {.kind = DB_AGENT_CLAUDE,
                                              .command = S8("/bin/sh"),
                                              .version = S8("2.1.325"),
                                              .models = S8("opus,sonnet"),
                                              .efforts = S8("low,high"),
                                              .model = S8("opus")},
                              S8("2026-11-18 09:00:00"), &error),
            error);
    t->db_changed = true;
    test_frame(t);
}

// O balão no último quadro.
static bool test_assist_shown(const TestApp *t)
{
    return !rect_is_empty(ui_rect(t->app->ui, app_assistant_bubble_id()));
}

// Um botão dentro do balão.
static UI_Id test_assist_button(const char *key)
{
    return ui_id_in(app_assistant_bubble_id(), str8_cstr(key));
}

// Sem agente: o botão está lá, o balão abre bloqueado, nada vai para a fila, e "Abrir
// Configurações" leva à tela. O registro de outro processo destrava sem reabrir o app.
TEST(test_assistente_bloqueado)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-bloqueado");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    CHECK(app_assistant_locked(t.app));
    CHECK(!rect_is_empty(ui_rect(t.app->ui, app_assistant_fab_id())));
    test_click_id(&t, app_assistant_fab_id());
    test_frame(&t);
    CHECK(t.app->assistant.open && test_assist_shown(&t));
    CHECK(!app_assistant_request(t.app, S8("Oi"), S8("chat")));
    test_click_id(&t, test_assist_button("ir-configuracoes"));
    test_frame(&t);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CONFIGURACOES);
    CHECK(!t.app->assistant.open);
    test_assist_register(&t, agent);
    CHECK(!app_assistant_locked(t.app));
    CHECK_STR8(t.app->assistant.agent.model, S8("opus"));
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM assistente_turno"), S8("0"));
    test_nucleo_free(&t, agent, "assistente-bloqueado");
}

// O pedido pelo campo: Ctrl+J abre com o foco no campo, Shift+Enter quebra a linha, Enter envia; o
// turno entra na fila (com a tela no contexto) e o app pede à plataforma o runner dele. Com o
// pedido rodando, o botão para (o turno cancelado); Esc fecha o balão.
TEST(test_assistente_pedido)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-pedido");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    CHECK(t.app->assistant.open && test_assist_shown(&t));
    CHECK(ui_focus_id(t.app->ui) == app_assistant_input_id());
    test_type(&t, "Monte o plano");
    test_key_frame(&t, KEY_ENTER, MOD_SHIFT);
    test_type(&t, "de amanhã");
    CHECK_STR8(ui_text_edit_text(&t.app->assistant.input), S8("Monte o plano\nde amanhã"));
    test_key_frame(&t, KEY_ENTER, 0);
    test_frame(&t); // o pedido sai no começo do quadro seguinte
    CHECK_STR8(test_query(&t, "SELECT estado || '|' || origem || '|' || pedido FROM "
                              "assistente_turno"),
               S8("fila|chat|Monte o plano\nde amanhã"));
    CHECK(
        test_contains(test_query(&t, "SELECT contexto FROM assistente_turno"), S8("tela Edital")));
    CHECK_EQ_INT((i64) t.output.agent_run.count, 4);
    CHECK_STR8(t.output.agent_run.args[0], S8("assistente"));
    CHECK_STR8(t.output.agent_run.args[1], S8("rodar"));
    CHECK_STR8(t.output.agent_run.args[3], S8("1"));
    CHECK_STR8(ui_text_edit_text(&t.app->assistant.input), S8("")); // o campo esvazia
    CHECK(app_assistant_busy(t.app));
    test_frame(&t);
    CHECK_EQ_INT((i64) t.output.agent_run.count, 0); // lançado uma vez só
    // Outro pedido com este rodando: recusado.
    CHECK(!app_assistant_request(t.app, S8("E depois?"), S8("chat")));
    // Parar.
    test_click_id(&t, test_assist_button("enviar"));
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT estado FROM assistente_turno"), S8("cancelado"));
    CHECK(!app_assistant_busy(t.app));
    // Esc fecha (o campo com o foco não fica com ele).
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK(!t.app->assistant.open);
    test_frame(&t);
    CHECK(!test_assist_shown(&t));
    test_nucleo_free(&t, agent, "assistente-pedido");
}

// A escolha do seletor chega com o balão fechado (o dono fechou com o seletor aberto): ela não se
// perde e o clipe não fica morto; ao reabrir, o arquivo está anexado.
TEST(test_assistente_anexo_fechado)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-anexo");
    test_frame(&t);
    test_assist_register(&t, agent);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    CHECK(t.app->assistant.open);
    test_click_id(&t, test_assist_button("anexar"));
    u64 request = t.output.choose_file.id;
    CHECK(request != 0 && t.app->assistant.file_request == request);
    test_key_frame(&t, KEY_ESCAPE, 0); // fecha com o seletor do sistema ainda aberto
    CHECK(!t.app->assistant.open);
    Str8 chosen = test_nucleo_file(&t, "edital-anexo.pdf", S8("%PDF-1.7\n%%EOF\n"));
    t.chosen = (App_FileResult) {.id = request, .status = APP_FILE_CHOSEN, .path = chosen};
    test_frame(&t); // a escolha chega com o balão fechado
    test_frame(&t);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    CHECK(t.app->assistant.open);
    CHECK_EQ_INT(t.app->assistant.attachment_count, 1);
    if (t.app->assistant.attachment_count == 1) {
        // A cópia na pasta de arquivos do app, que o agente lê em qualquer perfil.
        Str8 copy = t.app->assistant.attachments[0];
        // Com o separador da pasta do banco (a \ no Windows: str8_path_join).
        CHECK(str8_starts_with(
            copy, str8_path_join(t.arena, db_folder(t.db, t.arena), S8("arquivos/anexos/"))));
        CHECK(str8_ends_with(copy, S8("-edital-anexo.pdf")));
        Str8 data = {0};
        Str8 error = {0};
        CHECK(file_read_all(t.arena, copy, 1024, &data, &error) &&
              str8_equal(data, S8("%PDF-1.7\n%%EOF\n")));
    }
    CHECK_EQ_INT((i64) t.app->assistant.file_request, 0);
    test_click_id(&t, test_assist_button("anexar")); // o clipe vale de novo
    CHECK(t.output.choose_file.id != 0 && t.output.choose_file.id != request);
    test_nucleo_free(&t, agent, "assistente-anexo");
}

// O programa do agente não abre (a plataforma devolve a falha do pedido no quadro seguinte): o
// turno não fica na fila para sempre, vira erro na conversa, e o próximo pedido pode sair; o teste
// do agente desiste com um aviso em vez de esperar o tempo dele.
TEST(test_assistente_nao_comecou)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-nao-comecou");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    test_frame(&t);
    CHECK(app_assistant_request(t.app, S8("Monte o plano"), S8("chat")));
    test_frame(&t);
    CHECK_EQ_INT((i64) t.output.agent_run.count, 4);
    CHECK(t.output.agent_run.id != 0);
    CHECK(app_assistant_busy(t.app));
    t.agent_failed = t.output.agent_run.id + 1; // outro pedido: não é deste turno
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT estado FROM assistente_turno"), S8("fila"));
    t.agent_failed = t.app->assistant.spawn_id;
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT estado FROM assistente_turno"), S8("erro"));
    CHECK(test_contains(test_query(&t, "SELECT erro FROM assistente_turno"), S8("não começou")));
    test_frame(&t);
    CHECK(!app_assistant_busy(t.app));
    CHECK(app_assistant_request(t.app, S8("E agora?"), S8("chat")));
    test_frame(&t);
    CHECK_EQ_INT((i64) t.output.agent_run.count, 4);
    // O teste do agente.
    App_Assistant *s = &t.app->assistant;
    t.agent_failed = s->spawn_id;
    test_frame(&t); // o segundo turno também falha
    s->test = true;
    test_frame(&t);
    CHECK(s->testing);
    CHECK_STR8(t.output.agent_run.args[0], S8("agente"));
    t.agent_failed = t.output.agent_run.id;
    test_frame(&t);
    CHECK(!s->testing);
    test_nucleo_free(&t, agent, "assistente-nao-comecou");
}

// Um texto qualquer na árvore semântica do último quadro (o nome de algum nó contém `text`).
static bool test_assist_says(TestApp *t, const char *text)
{
    const UI_AccessNode *nodes = nullptr;
    u32 count = ui_access(t->app->ui, &nodes);
    for (u32 i = 0; i < count; i++) {
        if (test_contains(nodes[i].name, str8_cstr(text))) {
            return true;
        }
    }
    return false;
}

// A fala do agente e o que a cerca: o erro de um pedido que já tinha escrito algo aparece no fim,
// com "Tentar de novo", que repete o pedido avisando o agente; os passos ficam recolhidos em "Ver a
// atividade" e são ditos pelo resultado, sem o comando; o interrompido diz que foi o dono e não
// marca resposta nova; a sugestão enviada não leva o rascunho nem os anexos do campo; a chamada da
// tela não apaga o não lido; fechando, o balão sai da árvore e do Tab; e o pedido que outro tipo de
// agente impediu de começar sai da fila como erro.
TEST(test_assistente_conversa)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-conversa");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    App_Assistant *s = &t.app->assistant;
    Str8 error = {0};
    i64 turn = 0;
    Db_AssistantRun run = {0};
    test_ok(db_assistant_send(agent, t.arena, S8("chat"), S8("Monte o plano"), S8("tela Edital"),
                              S8("2026-11-18 09:10:00"), &turn, &error),
            error);
    test_ok(db_assistant_claim(agent, t.arena, turn, 1, S8("2026-11-18 09:10:01"), &run, &error),
            error);
    test_ok(db_assistant_event(agent, t.arena, turn, DB_EVENT_TEXTO, S8("Vou olhar o plano."),
                               false, S8("2026-11-18 09:10:02"), &error),
            error);
    test_ok(db_assistant_event(agent, t.arena, turn, DB_EVENT_FERRAMENTA,
                               S8("Rodou: mentoria-agente resumo --banco /tmp/x.db"), false,
                               S8("2026-11-18 09:10:03"), &error),
            error);
    test_ok(db_assistant_finish(agent, t.arena, turn, DB_TURN_ERRO, (Str8) {0},
                                S8("a CLI parou no meio"), S8("2026-11-18 09:10:04"), &error),
            error);
    t.db_changed = true;
    t.semantics = true;
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    test_frame(&t);
    CHECK(test_assist_says(&t, "a CLI parou no meio")); // o motivo, mesmo depois do texto
    const UI_AccessNode *conversation = test_semantic_find(&t, UI_ROLE_GROUP, "Conversa");
    CHECK(conversation != nullptr && conversation->focusable); // alcançável pelo Tab
    CHECK(!test_assist_says(&t, "mentoria-agente"));           // o passo recolhido, sem o comando
    const UI_AccessNode *activity =
        test_semantic_find(&t, UI_ROLE_BUTTON, "Ver a atividade (1 passo)");
    CHECK(activity != nullptr);
    test_click_id(&t, activity != nullptr ? activity->id : 0);
    test_frame(&t);
    CHECK(test_assist_says(&t, "Consultou o resumo do estudo"));
    CHECK(!test_assist_says(&t, "mentoria-agente"));
    const UI_AccessNode *retry = test_semantic_find(&t, UI_ROLE_BUTTON, "Tentar de novo");
    CHECK(retry != nullptr);
    test_click_id(&t, retry != nullptr ? retry->id : 0);
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM assistente_turno"), S8("2"));
    Str8 again = test_query(&t, "SELECT pedido FROM assistente_turno ORDER BY id DESC LIMIT 1");
    CHECK(test_contains(again, S8("Monte o plano")) && test_contains(again, S8("parou no meio")));
    // Interrompido por outro processo com o balão fechado: sem marca de resposta nova.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    i64 second = s->view.open_turn;
    CHECK(second != 0);
    test_ok(db_assistant_finish(agent, t.arena, second, DB_TURN_CANCELADO, (Str8) {0}, (Str8) {0},
                                S8("2026-11-18 09:11:00"), &error),
            error);
    t.db_changed = true;
    test_frame(&t);
    test_frame(&t);
    CHECK(!app_assistant_busy(t.app) && !s->unread);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    CHECK(test_assist_says(&t, "Interrompido por você"));
    // A sugestão leva só o pedido dela: o rascunho e o anexo do campo ficam.
    test_type(&t, "um rascunho");
    s->attach_arena = s->attach_arena != nullptr ? s->attach_arena : arena_create(0);
    s->attachments[0] = str8_copy(s->attach_arena, S8("/tmp/anexo.pdf"));
    s->attachment_count = 1;
    CHECK(app_assistant_request(t.app, S8("Prepare o dia de amanhã"), S8("sugestao")));
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT pedido FROM assistente_turno ORDER BY id DESC LIMIT 1"),
               S8("Prepare o dia de amanhã"));
    CHECK_STR8(ui_text_edit_text(&s->input), S8("um rascunho"));
    CHECK_EQ_INT(s->attachment_count, 1);
    // A chamada da tela não marca a resposta como lida.
    s->unread = true;
    app_assistant_call(t.app, &(App_AssistSuggestion) {.title = S8("Preparar o dia?"),
                                                       .text = S8("O dia de amanhã."),
                                                       .prompt = S8("Prepare o dia")});
    CHECK(s->unread);
    app_assistant_call_cancel(t.app); // o chamado sai: o balão abre na conversa
    // Fechando, o campo sai da árvore (e do Tab) já no primeiro quadro da saída.
    app_assistant_set_open(t.app, true);
    test_frame(&t);
    test_frame(&t);
    CHECK(test_semantic_find(&t, UI_ROLE_TEXTBOX, "Mensagem ao assistente") != nullptr);
    app_assistant_set_open(t.app, false);
    test_frame(&t);
    CHECK(test_assist_shown(&t)); // ainda saindo
    CHECK(test_semantic_find(&t, UI_ROLE_TEXTBOX, "Mensagem ao assistente") == nullptr);
    // Outro tipo de agente entre o envio e a partida: o turno sai da fila como erro.
    test_ok(db_assistant_finish(agent, t.arena, s->view.open_turn, DB_TURN_CONCLUIDO, S8("Ok"),
                                (Str8) {0}, S8("2026-11-18 09:12:00"), &error),
            error);
    i64 stuck = 0;
    test_ok(db_assistant_send(agent, t.arena, S8("terminal"), S8("Oi"), (Str8) {0},
                              S8("2026-11-18 09:13:00"), &stuck, &error),
            error);
    test_ok(db_agent_register(agent, t.arena,
                              &(Db_AgentNew) {.kind = DB_AGENT_CODEX,
                                              .command = S8("/bin/sh"),
                                              .version = S8("0.140.0"),
                                              .models = S8("gpt-5.5"),
                                              .efforts = S8("high"),
                                              .profile = DB_AGENT_COMPLETO},
                              S8("2026-11-18 09:13:30"), &error),
            error);
    CHECK(!db_assistant_claim(agent, t.arena, stuck, 1, S8("2026-11-18 09:14:00"), &run, &error));
    CHECK_STR8(test_query(&t, "SELECT estado FROM assistente_turno ORDER BY id DESC LIMIT 1"),
               S8("erro"));
    CHECK(
        test_contains(test_query(&t, "SELECT erro FROM assistente_turno ORDER BY id DESC LIMIT 1"),
                      S8("outro agente")));
    test_nucleo_free(&t, agent, "assistente-conversa");
}

// O que a réplica 20b pediu: com uma confirmação por cima do balão expandido, Esc é dela (o balão
// fica); a resposta final que os pedaços não trazem aparece (no lugar deles, quando a contém); o
// pedido lançado que não começa em 60 s vira erro; dois anexos de mesmo nome no mesmo segundo
// não se substituem.
TEST(test_assistente_replica)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-replica");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    App_Assistant *s = &t.app->assistant;
    // A resposta parcial: o primeiro pedaço gravado, o resto perdido, a resposta inteira no fim.
    Str8 error = {0};
    i64 turn = 0;
    Db_AssistantRun run = {0};
    test_ok(db_assistant_send(agent, t.arena, S8("chat"), S8("Oi"), (Str8) {0},
                              S8("2026-11-18 09:10:00"), &turn, &error),
            error);
    test_ok(db_assistant_claim(agent, t.arena, turn, 1, S8("2026-11-18 09:10:01"), &run, &error),
            error);
    test_ok(db_assistant_event(agent, t.arena, turn, DB_EVENT_TEXTO, S8("Vou olhar o plano."),
                               false, S8("2026-11-18 09:10:02"), &error),
            error);
    test_ok(db_assistant_finish(agent, t.arena, turn, DB_TURN_CONCLUIDO,
                                S8("Vou olhar o plano.\n\nPronto: três blocos para amanhã."),
                                (Str8) {0}, S8("2026-11-18 09:10:04"), &error),
            error);
    t.db_changed = true;
    t.semantics = true;
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    test_frame(&t);
    CHECK(test_assist_says(&t, "três blocos para amanhã"));
    // Expandido, com a confirmação de desvincular por cima: Esc fecha só ela.
    s->expanded = true;
    test_frame(&t);
    test_frame(&t);
    app_confirm_open(t.app, APP_CONFIRM_AGENT_UNREGISTER, 0, S8("Claude Code"), 0);
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->confirm.modal.open && s->open);
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(!t.app->confirm.modal.open);
    CHECK(s->open && s->expanded);
    // O pedido lançado que não começa: 60 s depois, erro (o runner de mentira nunca reivindica).
    s->expanded = false;
    CHECK(app_assistant_request(t.app, S8("Monte o plano"), S8("chat")));
    test_frame(&t);
    CHECK(s->spawned != 0 && app_assistant_busy(t.app));
    t.time_us += 61000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT estado FROM assistente_turno ORDER BY id DESC LIMIT 1"),
               S8("erro"));
    CHECK(
        test_contains(test_query(&t, "SELECT erro FROM assistente_turno ORDER BY id DESC LIMIT 1"),
                      S8("não começou")));
    // Dois anexos de mesmo nome no mesmo segundo: dois arquivos.
    Str8 path = test_nucleo_file(&t, "nota.txt", S8("primeira"));
    Str8 first = app_assistant_attach_copy(t.app, path);
    test_ok(file_write_atomic(t.arena, path, S8("segunda"), &error), error);
    Str8 second = app_assistant_attach_copy(t.app, path);
    CHECK(first.len > 0 && second.len > 0 && !str8_equal(first, second));
    Str8 data = {0};
    CHECK(file_read_all(t.arena, first, 64, &data, &error) && str8_equal(data, S8("primeira")));
    test_nucleo_free(&t, agent, "assistente-replica");
}

// O pedido pronto vem de um botão da tela: nada abre sozinho. O Cronograma sem plano tem o "Pedir
// ao agente", que abre o balão com o cartão (sem expandir nem redimensionar); Cancelar fecha e o
// botão abre de novo; enviar põe o pedido na fila com a origem "sugestao".
TEST(test_assistente_sugestao)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-sugestao");
    test_frame(&t);
    test_assist_register(&t, agent);
    test_frame(&t);
    CHECK_EQ_INT(app_screen(t.app), APP_SCREEN_CRONOGRAMA);
    App_Assistant *s = &t.app->assistant;
    CHECK(!s->open); // nada abre sozinho
    UI_Id ask = ui_id_in(0, S8("pedir-agente/cronograma-novo"));
    test_click_id(&t, ask);
    test_frame(&t);
    CHECK(s->open && s->suggestion.active);
    CHECK_STR8(s->suggestion.action, S8("Montar etapa"));
    CHECK(test_assist_shown(&t));
    CHECK(rect_is_empty(ui_rect(t.app->ui, test_assist_button("expandir"))));
    CHECK(rect_is_empty(ui_rect(t.app->ui, app_assistant_edge_id(0))));
    test_click_id(&t, test_assist_button("cancelar"));
    test_frame(&t);
    CHECK(!s->open && !s->suggestion.active);
    // O botão abre de novo; enviar.
    test_click_id(&t, ask);
    test_frame(&t);
    CHECK(s->open && s->suggestion.active);
    test_click_id(&t, test_assist_button("aprovar"));
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT estado || '|' || origem FROM assistente_turno"),
               S8("fila|sugestao"));
    CHECK(test_contains(test_query(&t, "SELECT pedido FROM assistente_turno"),
                        S8("Monte a próxima etapa do meu cronograma")));
    CHECK(!s->suggestion.active);
    test_nucleo_free(&t, agent, "assistente-sugestao");
}

// Configurações › Agente de IA: sem agente, o prompt de configuração vai para a área de
// transferência com a ferramenta, o banco e o brain; com agente, o modelo escolhido é gravado e
// "Desvincular" pede confirmação antes de tirar o registro.
TEST(test_assistente_configuracoes)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-config");
    app_set_screen(t.app, APP_SCREEN_CONFIGURACOES);
    test_frame(&t);
    t.app->assistant.copy_prompt = true; // o clique em "Copiar instruções de configuração"
    test_frame(&t);
    Str8 prompt = t.output.clipboard;
    CHECK(str8_find(prompt, S8("agente registrar --banco"), 0) < prompt.len);
    CHECK(str8_find(prompt, db_file(t.db, t.arena), 0) < prompt.len);
    CHECK(str8_find(prompt, str8_path_join(t.arena, db_folder(t.db, t.arena), S8("brain")), 0) <
          prompt.len);
    CHECK(str8_find(t.app->notice, S8("Instruções copiadas"), 0) < t.app->notice.len);

    test_assist_register(&t, agent);
    App_Assistant *s = &t.app->assistant;
    // A escolha do combobox (config_agent_pick): o padrão gravado no banco, para o registro que
    // estava na tela.
    s->pick_seen = app_agent_seen(&s->agent);
    s->pick_model = S8("sonnet");
    s->pick_effort = S8("high");
    s->set_defaults = true;
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT modelo || '|' || esforco FROM agente_ia"), S8("sonnet|high"));
    CHECK_STR8(s->agent.model, S8("sonnet"));
    // As permissões: o registro nasceu restrito; o completo escolhido é gravado.
    CHECK_STR8(test_query(&t, "SELECT perfil FROM agente_ia"), S8("restrito"));
    s->pick_profile = DB_AGENT_COMPLETO;
    s->set_profile = true;
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT perfil FROM agente_ia"), S8("completo"));
    CHECK(s->agent.profile == DB_AGENT_COMPLETO);
    // Outro registro chega com a escolha a caminho (a CLI se registrou de novo): ela não vale para
    // ele, e o aviso diz por quê.
    App_AgentSeen before = s->pick_seen;
    Str8 again = {0};
    test_ok(db_agent_register(agent, t.arena,
                              &(Db_AgentNew) {.kind = DB_AGENT_CLAUDE,
                                              .command = S8("/bin/sh"),
                                              .version = S8("2.1.326"),
                                              .models = S8("opus,sonnet"),
                                              .efforts = S8("low,high"),
                                              .model = S8("opus")},
                              S8("2026-11-18 09:10:00"), &again),
            again);
    s->pick_seen = before;
    s->pick_model = S8("sonnet");
    s->pick_effort = S8("low");
    s->set_defaults = true;
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT modelo FROM agente_ia"), S8("opus"));
    CHECK(str8_find(t.app->notice, S8("outro agente se registrou"), 0) < t.app->notice.len);
    t.db_changed = true;
    test_frame(&t);
    CHECK_STR8(s->agent.version, S8("2.1.326"));
    // O teste que não volta: o painel diz que não terminou e oferece repetir, sem o resultado de
    // antes.
    s->testing = true;
    s->testing_since_us = t.app->time_us;
    t.time_us += CONFIG_TEST_LIMIT_US + 1u;
    test_frame(&t);
    CHECK(!s->testing && s->test_issue == APP_TEST_ISSUE_NOT_FINISHED);
    t.semantics = true;
    test_frame(&t);
    CHECK(ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Tentar de novo")) != nullptr);
    t.semantics = false;
    // Desvincular: a confirmação primeiro (o botão do painel guarda o registro que ela mostra).
    t.semantics = true;
    test_frame(&t);
    const UI_AccessNode *button = ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Desvincular"));
    CHECK(button != nullptr);
    UI_Id unregister = button != nullptr ? button->id : 0;
    test_click_id(&t, unregister);
    test_frame(&t);
    CHECK(t.app->confirm.modal.open);
    // Outro registro chega com ela aberta (o Codex, pela CLI): confirmar não o apaga.
    Str8 error = {0};
    test_ok(db_agent_register(agent, t.arena,
                              &(Db_AgentNew) {.kind = DB_AGENT_CODEX,
                                              .command = S8("/bin/sh"),
                                              .version = S8("0.140.0"),
                                              .models = S8("gpt-5.5"),
                                              .efforts = S8("high"),
                                              // o restrito do Codex não vale no Windows
                                              .profile = DB_AGENT_COMPLETO},
                              S8("2026-11-18 09:30:00"), &error),
            error);
    t.db_changed = true;
    app_confirm_run(t.app);
    test_frame(&t);
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT tipo FROM agente_ia"), S8("codex"));
    CHECK(str8_find(t.app->notice, S8("nada foi desvinculado"), 0) < t.app->notice.len);
    CHECK(!app_assistant_locked(t.app));
    // De novo, sobre o registro que está na tela: sai.
    button = ui_access_find(t.app->ui, UI_ROLE_BUTTON, S8("Desvincular"));
    CHECK(button != nullptr);
    test_click_id(&t, button != nullptr ? button->id : 0);
    test_frame(&t);
    CHECK(t.app->confirm.modal.open);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM agente_ia"), S8("1"));
    app_confirm_run(t.app);
    test_frame(&t);
    test_frame(&t);
    CHECK_STR8(test_query(&t, "SELECT count(*) FROM agente_ia"), S8("0"));
    CHECK(app_assistant_locked(t.app));
    test_nucleo_free(&t, agent, "assistente-config");
}

// Uma conversa pronta, gravada pelo agente (outro processo): `count` pedidos concluídos, cada um
// com uma resposta longa o bastante para a conversa rolar.
static void test_assist_conversation(TestApp *t, Db *agent, u32 count)
{
    Str8 error = {0};
    for (u32 i = 0; i < count; i++) {
        i64 turn = 0;
        Db_AssistantRun run = {0};
        test_ok(db_assistant_send(agent, t->arena, S8("chat"), S8("Como está o meu andamento?"),
                                  S8("tela Edital"), S8("2026-11-18 09:10:00"), &turn, &error),
                error);
        test_ok(
            db_assistant_claim(agent, t->arena, turn, 1, S8("2026-11-18 09:10:01"), &run, &error),
            error);
        test_ok(db_assistant_event(agent, t->arena, turn, DB_EVENT_TEXTO,
                                   S8("Você está **bem**: três matérias em dia, duas revisões para "
                                      "amanhã e uma bateria de Português a fazer.\n\n- Revise "
                                      "crase\n- Faça a bateria\n- Leia a nota de concordância"),
                                   false, S8("2026-11-18 09:10:05"), &error),
                error);
        test_ok(db_assistant_finish(agent, t->arena, turn, DB_TURN_CONCLUIDO, S8("Pronto."),
                                    (Str8) {0}, S8("2026-11-18 09:10:06"), &error),
                error);
    }
    t->db_changed = true;
    test_frame(t);
}

// O botão esquerdo apertado em `point` (fica apertado: um arrasto começa).
static void test_assist_press(TestApp *t, V2 point)
{
    test_mouse_move(t, point);
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                               .button = MOUSE_BUTTON_LEFT,
                               .position = point});
    t->input.mouse_buttons |= 1u << MOUSE_BUTTON_LEFT;
    test_frame(t);
}

// Solta o botão esquerdo onde o mouse está; o balão assenta.
static void test_assist_release(TestApp *t)
{
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP,
                               .button = MOUSE_BUTTON_LEFT,
                               .position = t->input.mouse_position});
    t->input.mouse_buttons &= ~(1u << MOUSE_BUTTON_LEFT);
    test_frame(t);
    test_frame(t);
}

// Arrasta o balão pelo cabeçalho de modo que o canto de cima à esquerda dele vá a `to` (dp); o
// mouse para ali alguns quadros antes de soltar (sem impulso).
static void test_assist_drag(TestApp *t, V2 to)
{
    Rect bubble = ui_rect(t->app->ui, app_assistant_bubble_id());
    Rect grip = ui_rect(t->app->ui, app_assistant_handle_id());
    V2 at = v2(grip.x0 + 40.0f, (grip.y0 + grip.y1) * 0.5f); // fora dos botões
    test_assist_press(t, at);
    V2 target =
        v2(at.x + to.x * t->app->scale - bubble.x0, at.y + to.y * t->app->scale - bubble.y0);
    test_mouse_move(t, v2(f32_lerp(at.x, target.x, 0.5f), f32_lerp(at.y, target.y, 0.5f)));
    test_frame(t);
    test_mouse_move(t, target);
    test_frame(t);
    CHECK(t->app->assistant.dragging);
    CHECK_EQ_INT(t->output.cursor, UI_CURSOR_MOVE);
    for (u32 i = 0; i < 12; i++) {
        test_frame(t);
    }
    test_assist_release(t);
    CHECK(!t->app->assistant.dragging);
}

// O balão arrasta pelo cabeçalho. Solto perto de um canto (mesmo passando dele, por cima do menu),
// vai para o canto e fica preso nele; solto longe dos cantos, fica onde caiu; a janela que muda de
// tamanho leva junto o canto. O cursor é a seta no balão (a mão só nos botões) e a cruz de mover no
// cabeçalho.
TEST(test_assistente_arrastar)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-arrastar");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    App_Assistant *s = &t.app->assistant;
    f32 scale = t.app->scale;
    Rect bubble = ui_rect(t.app->ui, app_assistant_bubble_id());
    // O lugar padrão: acima do botão, no canto de baixo à direita.
    CHECK(fabsf(bubble.x1 - (t.app->layout.width - APP_ASSIST_MARGIN) * scale) <= 1.0f);
    // O cursor: a seta no meio do balão (fora dos botões), a cruz no cabeçalho.
    test_mouse_move(&t, v2(bubble.x0 + 10.0f * scale, (bubble.y0 + bubble.y1) * 0.5f));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_DEFAULT);
    Rect grip = ui_rect(t.app->ui, app_assistant_handle_id());
    test_mouse_move(&t, v2(grip.x0 + 40.0f, (grip.y0 + grip.y1) * 0.5f));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_MOVE);

    // Passando do canto de cima à esquerda (por cima do menu): vai para o canto, ao lado do menu.
    test_assist_drag(&t, v2(10.0f, 10.0f));
    CHECK(s->moved);
    CHECK_EQ_INT(s->dock, APP_DOCK_TOP_LEFT);
    bubble = ui_rect(t.app->ui, app_assistant_bubble_id());
    CHECK(fabsf(bubble.x0 - (t.app->layout.menu + APP_ASSIST_MARGIN) * scale) <= 1.0f);
    CHECK(fabsf(bubble.y0 - APP_ASSIST_MARGIN * scale) <= 1.0f);

    // Longe dos cantos: fica onde caiu.
    test_assist_drag(&t, v2(560.0f, 220.0f));
    bubble = ui_rect(t.app->ui, app_assistant_bubble_id());
    CHECK(fabsf(bubble.x0 - 560.0f * scale) <= 2.0f);
    CHECK(fabsf(bubble.y0 - 220.0f * scale) <= 2.0f);

    // Perto do canto de baixo à direita: volta ao lugar padrão, acima do botão; a janela maior leva
    // o canto junto.
    test_assist_drag(&t, v2(t.app->layout.width - 700.0f, t.app->layout.height - 680.0f));
    CHECK_EQ_INT(s->dock, APP_DOCK_BOTTOM_RIGHT);
    t.target = (Bitmap) {.pixels = PUSH_ARRAY(t.arena, u32, 1800u * 1000u),
                         .width = 1800,
                         .height = 1000,
                         .stride = 1800};
    test_frame(&t);
    test_frame(&t);
    bubble = ui_rect(t.app->ui, app_assistant_bubble_id());
    CHECK(fabsf(bubble.x1 - (t.app->layout.width - APP_ASSIST_MARGIN) * t.app->scale) <= 1.0f);
    test_nucleo_free(&t, agent, "assistente-arrastar");
}

// O balão em uso e fora de uso: o clique na tela o esmaece (sem fechar); o ponteiro em cima, Ctrl+J
// ou o botão o trazem de volta, e o botão só fecha o balão em uso.
TEST(test_assistente_uso)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-uso");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    App_Assistant *s = &t.app->assistant;
    CHECK(s->open && s->engaged);
    // O clique fora fecha o balão.
    test_click(&t, test_dp(&t, 700.0f, 300.0f)); // a tela, fora do balão
    test_frame(&t);
    CHECK(!s->open);
    // Ctrl+J o traz de volta, com o foco no campo.
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    CHECK(s->open && s->engaged);
    CHECK(ui_focus_id(t.app->ui) == app_assistant_input_id());
    // O botão também: abre, e o segundo clique fecha.
    test_click(&t, test_dp(&t, 700.0f, 300.0f));
    test_frame(&t);
    CHECK(!s->open);
    test_click_id(&t, app_assistant_fab_id());
    test_frame(&t);
    CHECK(s->open && s->engaged);
    test_click_id(&t, app_assistant_fab_id());
    test_frame(&t);
    CHECK(!s->open);
    test_nucleo_free(&t, agent, "assistente-uso");
}

// Com o movimento ligado: o balão abre e fecha a partir do botão e depois o app para (a conversa
// que rola até o fim não pede quadros para sempre).
TEST(test_assistente_parado)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-parado");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    test_assist_conversation(&t, agent, 4);
    // Fechado, a conversa não compõe os textos (a memória fica para quem a lê).
    CHECK_EQ_INT(t.app->assistant.doc_count, 0);
    app_set_reduce_motion(t.app, false);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    CHECK_EQ_INT(t.app->assistant.doc_count, 4); // à vista, os quatro textos
    // Abrindo: o vidro sai do botão, menor que o balão.
    Rect fab = ui_rect(t.app->ui, app_assistant_fab_id());
    Rect opening = ui_rect(t.app->ui, app_assistant_bubble_id());
    CHECK(t.output.animating);
    CHECK(rect_width(opening) < APP_ASSIST_WIDTH * t.app->scale * 0.9f);
    CHECK(opening.x1 > fab.x0);
    (void) test_settle(&t, 120);
    CHECK(!t.output.animating); // parado (o cursor do campo com o foco ainda pisca)
    Rect open = ui_rect(t.app->ui, app_assistant_bubble_id());
    CHECK(fabsf(rect_width(open) - APP_ASSIST_WIDTH * t.app->scale) <= 1.0f);
    UI_Scroll scroll = ui_scroll(t.app->ui, ui_id_in(app_assistant_bubble_id(), S8("conversa")));
    CHECK(scroll.max > 0.0f && fabsf(scroll.offset - scroll.max) <= 1.0f); // no fim da conversa
    // A roda para cima rola e a conversa fica onde o dono deixou (não volta sozinha ao fim), nem
    // quando chega um pedido novo com ele lá em cima.
    V2 over = test_rect_center(scroll.view);
    test_mouse_move(&t, over);
    test_push(&t,
              (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL, .position = over, .wheel = {0, 1}});
    test_frame(&t);
    (void) test_settle(&t, 120);
    UI_Id list = ui_id_in(app_assistant_bubble_id(), S8("conversa"));
    UI_Scroll up = ui_scroll(t.app->ui, list);
    CHECK(up.offset < up.max - 20.0f);
    test_assist_conversation(&t, agent, 1);
    (void) test_settle(&t, 120);
    CHECK(fabsf(ui_scroll(t.app->ui, list).offset - up.offset) <= 1.0f);
    t.time_us += 1000000u; // a barra da rolagem volta ao repouso
    test_frame(&t);
    (void) test_settle(&t, 120);
    // Expandir e reduzir animam e param.
    test_click_id(&t, test_assist_button("expandir"));
    CHECK(t.output.animating);
    (void) test_settle(&t, 120);
    CHECK(test_idle(&t));
    CHECK(rect_width(ui_rect(t.app->ui, app_assistant_bubble_id())) > rect_width(open));
    // Fechar: o balão volta ao botão e some.
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK(!t.app->assistant.open);
    CHECK(test_assist_shown(&t)); // ainda fechando, com os textos
    CHECK_EQ_INT(t.app->assistant.doc_count, 5);
    (void) test_settle(&t, 120);
    CHECK(test_idle(&t));
    CHECK(!test_assist_shown(&t));
    CHECK_EQ_INT(t.app->assistant.doc_count, 0); // sumiu: os textos compostos saíram
    test_nucleo_free(&t, agent, "assistente-parado");
}

// A conversa maior que o cache dos textos compostos (a tabela de falhas do Codex: "as mensagens
// recentes continuam visíveis"): 40 pedidos (APP_ASSIST_TURNS) com três textos cada, 120 textos do
// agente; os 96 mais novos (APP_ASSIST_DOCS) são compostos, os de antes aparecem em texto simples,
// e a conversa abre no fim, com a resposta mais nova composta.
TEST(test_assistente_alem_do_cache)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-cache");
    test_frame(&t);
    test_assist_register(&t, agent);
    Str8 error = {0};
    for (u32 i = 0; i < APP_ASSIST_TURNS; i++) {
        i64 turn = 0;
        Db_AssistantRun run = {0};
        test_ok(db_assistant_send(agent, t.arena, S8("chat"), S8("E agora?"), (Str8) {0},
                                  S8("2026-11-18 09:10:00"), &turn, &error),
                error);
        test_ok(
            db_assistant_claim(agent, t.arena, turn, 1, S8("2026-11-18 09:10:01"), &run, &error),
            error);
        for (u32 k = 0; k < 3; k++) { // texto, ferramenta, texto, ferramenta, texto
            if (k > 0) {
                test_ok(db_assistant_event(agent, t.arena, turn, DB_EVENT_FERRAMENTA,
                                           S8("mentoria-agente resumo"), false,
                                           S8("2026-11-18 09:10:02"), &error),
                        error);
            }
            test_ok(db_assistant_event(agent, t.arena, turn, DB_EVENT_TEXTO,
                                       str8_fmt(t.arena, "Resposta **%u.%u**.", i, k), false,
                                       S8("2026-11-18 09:10:03"), &error),
                    error);
        }
        test_ok(db_assistant_finish(agent, t.arena, turn, DB_TURN_CONCLUIDO, S8("Pronto."),
                                    (Str8) {0}, S8("2026-11-18 09:10:06"), &error),
                error);
    }
    t.db_changed = true;
    test_frame(&t);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    (void) test_settle(&t, 120);
    const App_Assistant *s = &t.app->assistant;
    CHECK_EQ_INT(s->view.turn_count, APP_ASSIST_TURNS);
    i64 oldest = 0;
    i64 newest = 0;
    u32 texts = 0;
    for (u32 e = 0; e < s->view.event_count; e++) {
        if (s->view.events[e].kind == DB_EVENT_TEXTO) {
            oldest = oldest == 0 ? s->view.events[e].id : oldest;
            newest = s->view.events[e].id;
            texts++;
        }
    }
    CHECK_EQ_INT(texts, 3u * APP_ASSIST_TURNS);
    CHECK_EQ_INT(s->doc_count, APP_ASSIST_DOCS);
    CHECK(app_assistant_doc(t.app, newest) != nullptr);
    CHECK(app_assistant_doc(t.app, oldest) == nullptr); // velho demais: o texto simples
    UI_Scroll scroll = ui_scroll(t.app->ui, ui_id_in(app_assistant_bubble_id(), S8("conversa")));
    CHECK(scroll.max > 0.0f && fabsf(scroll.offset - scroll.max) <= 1.0f); // no fim da conversa
    test_nucleo_free(&t, agent, "assistente-cache");
}

// Arrasta a alça de redimensionar `edge` em `dx` × `dy` dp e solta.
static void test_assist_resize(TestApp *t, u32 edge, f32 dx, f32 dy)
{
    Rect r = ui_rect(t->app->ui, app_assistant_edge_id(edge));
    V2 at = test_rect_center(r);
    test_assist_press(t, at);
    test_mouse_move(t, v2(at.x + dx * t->app->scale, at.y + dy * t->app->scale));
    test_frame(t);
    CHECK(t->app->assistant.resizing != 0);
    test_assist_release(t);
    CHECK(t->app->assistant.resizing == 0);
}

// A conversa redimensiona pelas bordas e pelos cantos: o cursor de cada uma, a borda que segue o
// ponteiro com a oposta parada, o mínimo, o encaixe no tamanho padrão; dois cliques no cabeçalho
// expandem.
TEST(test_assistente_redimensionar)
{
    TestApp t;
    Db *agent = test_nucleo_init(&t, "assistente-redimensionar");
    app_set_screen(t.app, APP_SCREEN_EDITAL);
    test_frame(&t);
    test_assist_register(&t, agent);
    test_key_frame(&t, KEY_J, MOD_CTRL);
    test_frame(&t);
    App_Assistant *s = &t.app->assistant;
    f32 scale = t.app->scale;
    // Os cursores: ↔ na borda esquerda, a diagonal no canto de cima à esquerda.
    test_mouse_move(&t, test_rect_center(ui_rect(t.app->ui, app_assistant_edge_id(0))));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_RESIZE_EW);
    test_mouse_move(&t, test_rect_center(ui_rect(t.app->ui, app_assistant_edge_id(4))));
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_RESIZE_NWSE);
    // A borda esquerda 200 dp para fora: mais largo, a direita parada.
    Rect before = ui_rect(t.app->ui, app_assistant_bubble_id());
    test_assist_resize(&t, 0, -200.0f, 0.0f);
    Rect after = ui_rect(t.app->ui, app_assistant_bubble_id());
    CHECK(fabsf(after.x1 - before.x1) <= 1.0f);
    CHECK(fabsf(rect_width(after) - (APP_ASSIST_WIDTH + 200.0f) * scale) <= 2.0f);
    CHECK(fabsf(s->size.x - (APP_ASSIST_WIDTH + 200.0f)) <= 0.5f);
    // Para dentro além do mínimo: para no mínimo.
    test_assist_resize(&t, 0, 2000.0f, 0.0f);
    CHECK(fabsf(s->size.x - APP_ASSIST_MIN_W) <= 0.5f);
    // A 8 dp do tamanho padrão: encaixa nele.
    test_assist_resize(&t, 0, -(APP_ASSIST_WIDTH - APP_ASSIST_MIN_W - 8.0f), 0.0f);
    CHECK(fabsf(s->size.x - APP_ASSIST_WIDTH) <= 0.5f);
    // O canto de cima: a altura também.
    test_assist_resize(&t, 4, 0.0f, -60.0f);
    CHECK(fabsf(s->size.y - (APP_ASSIST_HEIGHT + 60.0f)) <= 0.5f);
    // Dois cliques no cabeçalho expandem (e lá não há alças).
    Rect grip = ui_rect(t.app->ui, app_assistant_handle_id());
    V2 head = v2(grip.x0 + 40.0f, (grip.y0 + grip.y1) * 0.5f);
    test_click(&t, head);
    test_click(&t, head);
    test_frame(&t);
    test_frame(&t);
    CHECK(s->expanded);
    CHECK(rect_is_empty(ui_rect(t.app->ui, app_assistant_edge_id(0))));
    test_nucleo_free(&t, agent, "assistente-redimensionar");
}

// ---- A preparação do dia no Cronograma ----------------------------------------------------------

// Um bloco do dia `day` que aguarda preparação (o primeiro); nullptr se nenhum.
static const Db_CronoBlock *test_prep_block(App *app, i64 day)
{
    const Db_CronoDay *d = app_crono_day(app, day);
    for (u32 i = 0; d != nullptr && i < d->block_count; i++) {
        if (crono_block_waiting(app, day, d->date, &d->blocks[i]) != 0) {
            return &d->blocks[i];
        }
    }
    return nullptr;
}

// A semana de teste não liga conteúdo aos blocos: de hoje em diante, eles aguardam preparação (o
// passado não) e o dia não está preparado. Com parte do dia por preparar, a faixa do dia não
// aparece: o bloco aberto diz o que falta e o "Pedir preparação" dele abre o pedido pronto com o
// que falta bloco a bloco (sem agente, o balão abre bloqueado, e o pedido fica lá).
TEST(test_crono_preparacao)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    App *app = t.app;
    const Db_CronoDay *today = app_crono_day(app, app->today);
    Crono_DayPrep prep = crono_day_prep(app, app->today, today);
    CHECK(prep.blocks > 0);
    CHECK(prep.kinds[1] > 0); // as questões
    CHECK(!crono_day_prepared(app, today));
    CHECK_EQ_INT(
        (i64) crono_day_prep(app, app->today - 3, app_crono_day(app, app->today - 3)).blocks, 0);
    const Db_CronoBlock *waiting = test_prep_block(app, app->today);
    CHECK(waiting != nullptr);
    CHECK(prep.blocks < today->block_count); // parte do dia: sem a faixa
    CHECK(rect_is_empty(ui_rect(app->ui, ui_id_in(0, S8("pedir-agente/cronograma-preparar")))));
    if (waiting == nullptr) {
        test_app_free(&t);
        return;
    }
    crono_set_open(app, app->today, waiting, true);
    test_frame(&t);
    test_frame(&t);
    UI_Id ask = ui_id_in(0, str8_fmt(t.arena, "pedir-agente/cronograma-preparar/%.*s",
                                     (int) waiting->key.len, (const char *) waiting->key.data));
    CHECK(!rect_is_empty(ui_rect(app->ui, ask)));
    test_click_id(&t, ask);
    test_frame(&t);
    App_Assistant *s = &app->assistant;
    CHECK(s->open && s->suggestion.active);
    CHECK_STR8(s->suggestion.action, S8("Preparar agora"));
    CHECK_STR8(s->suggestion.title, S8("Preparar o plano de hoje?"));
    CHECK(test_contains(s->suggestion.prompt, waiting->key));
    test_app_free(&t);
}

// O "Antecipar o dia": só no dia seguinte a hoje e com hoje sem nada pendente, na faixa do dia (o
// que falta preparar em parte de amanhã fica nos blocos dele), e o pedido pronto leva os blocos e o
// que falta preparar. De domingo para segunda (a semana de amanhã é outra), hoje é lido junto.
TEST(test_crono_antecipar)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    App *app = t.app;
    UI_Id ahead = ui_id_in(0, S8("pedir-agente/cronograma-antecipar"));
    UI_Id prepare = ui_id_in(0, S8("pedir-agente/cronograma-preparar"));
    crono_go_to(app, app->today + 1, true);
    test_frame(&t);
    test_frame(&t);
    CHECK(rect_is_empty(ui_rect(app->ui, prepare))); // parte de amanhã: o pedido fica nos blocos
    CHECK(rect_is_empty(ui_rect(app->ui, ahead)));   // hoje ainda tem blocos por fazer
    Db_CronoDay *today = app_crono_day(app, app->today);
    for (u32 i = 0; i < today->block_count; i++) {
        today->blocks[i].done_at = S8("2026-11-19 20:00:00");
    }
    test_frame(&t);
    test_frame(&t);
    CHECK(!rect_is_empty(ui_rect(app->ui, ahead)));
    CHECK(rect_is_empty(ui_rect(app->ui, prepare)));
    test_click_id(&t, ahead);
    test_frame(&t);
    App_Assistant *s = &app->assistant;
    CHECK(s->open && s->suggestion.active);
    CHECK_STR8(s->suggestion.action, S8("Antecipar agora"));
    CHECK_STR8(s->suggestion.title, S8("Antecipar o dia de amanhã?"));
    CHECK(test_contains(s->suggestion.prompt, S8("ce-contratos")));
    CHECK(test_contains(s->suggestion.prompt, S8("\"Antecipar o dia\"")));
    CHECK(test_contains(s->suggestion.prompt, S8("aguarda preparação")));
    app_assistant_set_open(app, false);
    // Depois de amanhã, não.
    crono_go_to(app, app->today + 2, true);
    test_frame(&t);
    test_frame(&t);
    CHECK(rect_is_empty(ui_rect(app->ui, ahead)));
    // Domingo (folga) olhando a segunda, que é de outra semana.
    Str8 error = {0};
    test_ok(db_import_cronograma(
                t.db, t.arena,
                S8("{\"formato\":\"concurseiro-cronograma\",\"versao\":1,\"plano\":{\"chave\":"
                   "\"virada\",\"autor\":\"claude\",\"escrito_em\":\"2026-11-22 09:00:00\"},"
                   "\"dias\":[{\"data\":\"2026-11-22\",\"blocos\":[]},{\"data\":\"2026-11-23\","
                   "\"blocos\":[{\"chave\":\"seg\",\"tipo\":\"teoria\",\"titulo\":\"Segunda\","
                   "\"minutos\":30,\"edital\":[\"concordia-2026/analista-gestao-administrativa/"
                   "conhecimentos-especificos/licitacoes-contratos/contratos/execucao\"]}]}]}"),
                S8("2026-11-22 10:00:00"), nullptr, &error),
            error);
    t.local = (App_DateTime) {.year = 2026, .month = 11, .day = 22, .weekday = 0, .hour = 20};
    test_frame(&t);
    crono_go_to(app, app->today + 1, true);
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT((i64) app->crono_eve.day_count, 1);
    CHECK(app_crono_day(app, app->today) == nullptr);
    CHECK(!rect_is_empty(ui_rect(app->ui, ahead)));
    test_app_free(&t);
}

// Com o agente registrado, um dia sem preparação faz o botão do assistente chamar atenção com o
// pedido de prepará-lo (o balão nunca abre sozinho), depois de o dono ficar um pouco no dia; o
// clique no botão abre o balão com o pedido. Trocar de dia tira o chamado do anterior e o do novo
// vem depois da espera; cancelado, o pedido do dia não volta nesta abertura do app.
TEST(test_crono_preparacao_sozinha)
{
    TestApp t;
    test_crono_init(&t, 1600, 1000);
    Str8 error = {0};
    test_ok(db_agent_register(t.db, t.arena,
                              &(Db_AgentNew) {.kind = DB_AGENT_CLAUDE,
                                              .command = S8("/bin/sh"),
                                              .version = S8("2.1.325"),
                                              .models = S8("opus"),
                                              .efforts = S8("high")},
                              S8("2026-11-18 09:00:00"), &error),
            error);
    App *app = t.app;
    App_Assistant *s = &app->assistant;
    app_set_reduce_motion(app, false);
    s->due = true;
    test_frame(&t);
    CHECK(!app_assistant_locked(app));
    CHECK(!s->calling && !s->open); // ainda não: o dono acabou de chegar ao dia
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK(s->calling && !s->open && s->suggestion.active);
    CHECK_STR8(s->suggestion.title, S8("Preparar o plano de hoje?"));
    CHECK(t.output.animating); // o primeiro pulso
    // Na pausa entre os pulsos, nenhum quadro: o app acorda no pulso seguinte.
    t.time_us = s->calling_since_us + APP_ASSIST_PULSE_US + 100000u;
    test_frame(&t);
    test_frame(&t);
    CHECK(!t.output.animating);
    CHECK_EQ_INT(t.output.wake_at_us, s->calling_since_us + APP_ASSIST_CALL_US);
    // Amanhã: o chamado de hoje sai; o de amanhã vem depois da espera.
    crono_go_to(app, app->today + 1, true);
    test_frame(&t);
    test_frame(&t);
    CHECK(!s->calling && !s->open && !s->suggestion.active);
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK(s->calling && !s->open);
    CHECK_STR8(s->suggestion.title, S8("Preparar o plano de amanhã?"));
    // O clique no botão abre o balão com o pedido.
    test_click_id(&t, app_assistant_fab_id());
    test_frame(&t);
    CHECK(s->open && s->suggestion.active && !s->calling);
    CHECK_STR8(s->suggestion.title, S8("Preparar o plano de amanhã?"));
    // Cancelado, ele não volta: nem ao sair e voltar para o dia.
    app_assistant_set_open(app, false);
    crono_go_to(app, app->today, true);
    test_frame(&t);
    crono_go_to(app, app->today + 1, true);
    test_frame(&t);
    t.time_us += 1000000u;
    test_frame(&t);
    test_frame(&t);
    CHECK(!s->open && !s->calling);
    test_app_free(&t);
}
