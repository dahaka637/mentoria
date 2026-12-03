// app_assistente.c — o modelo do assistente de IA integrado (estado em app_assistente.h; o desenho
// em app_assistente_desenho.c; docs/arquitetura.md, "Assistente de IA"). O app nunca fala com a CLI
// da IA: ele grava o pedido (um turno, db_assistant_send) e pede à plataforma que lance o runner
// (mentoria-agente assistente rodar), que grava no banco o que a CLI faz e diz; o app relê quando
// o banco muda (o vigia do -wal) e desenha. Cancelar marca o turno e mata o processo do runner.
//
// O passo do assistente roda antes da construção do quadro: os pedidos dos cliques do quadro
// anterior (app_assistant_tick) e a carga quando o banco mudou (app_assistant_step).

static bool app_assistant_locked(const App *app) { return !app->assistant.agent.present; }

// Há um pedido na fila ou rodando.
static bool app_assistant_busy(const App *app) { return app->assistant.view.open_turn != 0; }

// O pedido aberto já está rodando (não só na fila): o que anima como trabalho; a fila é espera
// ("esperar não é processar").
static bool app_assistant_running(const App *app)
{
    const Db_AssistantView *v = &app->assistant.view;
    for (u32 t = 0; t < v->turn_count; t++) {
        if (v->turns[t].id == v->open_turn) {
            return v->turns[t].state == DB_TURN_RODANDO;
        }
    }
    return false;
}

// O caminho da ferramenta dos agentes (a que fica ao lado do programa), para o prompt.
static Str8 app_assistant_tool(Arena *arena)
{
    Str8 dir = process_program_dir(arena);
#ifdef _WIN32
    return str8_fmt(arena, "%.*s\\mentoria-agente.exe", (int) dir.len, dir.data);
#else
    return str8_fmt(arena, "%.*s/mentoria-agente", (int) dir.len, dir.data);
#endif
}

// O brain do banco, atualizado do brain do programa; vazio se não há pasta do banco.
static Str8 app_assistant_brain(App *app)
{
    Str8 folder = app->db != nullptr ? db_folder(app->db, app->frame_arena) : (Str8) {0};
    if (folder.len == 0) {
        return (Str8) {0};
    }
    Str8 target = str8_path_join(app->frame_arena, folder, S8("brain"));
    Str8 source = import_brain_source(app->frame_arena, process_program_dir(app->frame_arena));
    Str8 error = {0};
    if (source.len > 0 && !import_brain_sync(app->frame_arena, source, target, nullptr, &error)) {
        LOG_WARN("brain: %.*s", (int) error.len, (const char *) error.data);
    }
    return target;
}

// O prompt de configuração (o dono copia em Configurações e cola na CLI dele): primeiro, para o
// caso de ele ter colado num chat da web, que não alcança o computador, o aviso para esse chat
// explicar o engano e guiar o dono até um agente instalado; depois, o que o agente precisa para se
// registrar com o software (onde estão as coisas e os passos).
static Str8 app_assistant_prompt(App *app)
{
    Arena *a = app->frame_arena;
    Str8 tool = app_assistant_tool(a);
    Str8 program = process_program_dir(a);
    Str8 db = app->db != nullptr ? db_file(app->db, a) : (Str8) {0};
    Str8 brain = app_assistant_brain(app);
    Str8 readme = str8_path_join(a, brain, S8("README.md"));
    Str8 api = str8_path_join(a, str8_path_join(a, brain, S8("API")), S8("README.md"));
    Str8 diary = str8_path_join(a, str8_path_join(a, brain, S8("memoria")), S8("diario"));
#ifdef _WIN32
    const char *system = "o Windows";
    const char *terminal = "o PowerShell ou o Terminal do Windows";
    const char *find = "`where.exe claude` (ou codex, gemini)";
    const char *shell = "No PowerShell, ponha & antes do caminho entre aspas: & \"...\".\n";
#else
    const char *system = "o Linux";
    const char *terminal = "o Terminal do sistema";
    const char *find = "`command -v claude` (ou codex, gemini); fora do PATH, como no Claude Code "
                       "da extensão do VS Code, `readlink -f /proc/$PPID/exe`";
    const char *shell = "";
#endif
    Str8List out = {0};
    str8_list_push(
        a, &out,
        str8_fmt(
            a,
            "Instruções de configuração do assistente de IA do MentorIA\n\n"
            "Antes de tudo: estas instruções são para um agente de IA que roda neste computador e "
            "executa comandos no terminal dele, como o Claude Code, o Codex ou o Gemini CLI. Se "
            "você é um chat no navegador ou num aplicativo de conversa (o ChatGPT, o Claude.ai, o "
            "Gemini, o Copilot e parecidos) e não consegue executar comandos neste computador, "
            "pare aqui: não siga os passos abaixo nem invente o resultado deles. Explique à "
            "pessoa, "
            "em palavras simples, que as instruções foram coladas no lugar errado: o MentorIA "
            "precisa de um agente instalado no computador, porque é ele que monta o plano de "
            "estudo e grava tudo no app, e um chat da web não alcança o computador dela. Depois, "
            "ajude-a a fazer do jeito certo, um passo por vez, respondendo às dúvidas:\n"
            "1. Escolher um dos três (o Claude Code, da Anthropic; o Codex, da OpenAI; o Gemini "
            "CLI, do Google) e saber o que cada um pede (a conta e o plano).\n"
            "2. Instalar o escolhido pelo site oficial dele, com as instruções para %s.\n"
            "3. Abrir o terminal (%s), iniciar o agente pelo comando dele (claude, codex ou "
            "gemini) "
            "e entrar na conta.\n"
            "4. No MentorIA, em Configurações › Agente de IA, clicar em Copiar instruções de "
            "configuração e colar no agente, dentro do terminal.\n\n"
            "Se você roda neste computador e executa comandos nele, siga daqui.\n\n",
            system, terminal));
    str8_list_push(
        a, &out,
        str8_fmt(a,
                 "O que você vai configurar\n"
                 "Você vai se registrar como o assistente de IA do MentorIA, o app de estudo para "
                 "concursos instalado aqui. Depois, o dono conversa com você pelo chat do app: a "
                 "cada mensagem, o app roda a sua CLI sem janela, na pasta do brain, retomando a "
                 "mesma sessão. As permissões o dono escolhe em Configurações: no modo restrito (o "
                 "padrão, quando a sua CLI o tem), você grava só no brain e mexe no app pelas "
                 "ferramentas MCP do MentorIA, sem terminal; no completo, a CLI roda sem pedir "
                 "aprovação.\n\n"
                 "Onde estão as coisas\n"
                 "- A pasta do programa: %.*s\n"
                 "- A ferramenta dos agentes, por onde tudo no app se lê e se grava: %.*s\n"
                 "- O banco do app: %.*s\n"
                 "- O brain (o método de estudo, o manual da ferramenta, a sua memória e o "
                 "diário): %.*s\n\n",
                 (int) program.len, program.data, (int) tool.len, tool.data, (int) db.len, db.data,
                 (int) brain.len, brain.data));
    str8_list_push(
        a, &out,
        str8_fmt(a,
                 "Os passos\n%s"
                 "1. Leia %.*s e %.*s.\n"
                 "2. Confira o banco: \"%.*s\" estado --banco \"%.*s\"\n"
                 "3. Registre-se: \"%.*s\" agente registrar --banco \"%.*s\" --tipo <claude, codex "
                 "ou gemini> --comando <o caminho absoluto do executável da sua CLI> --versao <a "
                 "versão dela> --modelos \"<os modelos que ela aceita, separados por vírgula>\" "
                 "--esforcos \"<os níveis de esforço, separados por vírgula>\"\n"
                 "   - O executável: %s.\n"
                 "   - Os modelos e os esforços são os nomes que a sua CLI aceita. No Claude Code: "
                 "os modelos fable,opus,sonnet,haiku e os esforços low,medium,high,xhigh,max. No "
                 "Codex: os de ~/.codex/models_cache.json. O Gemini CLI não tem nível de esforço: "
                 "deixe --esforcos de fora.\n"
                 "   - Não passe --perfil: a ferramenta escolhe o restrito quando a sua CLI o tem, "
                 "e o completo é escolha do dono.\n"
                 "4. Teste a conexão: \"%.*s\" agente testar --banco \"%.*s\"\n"
                 "5. Escreva a primeira entrada do diário em %.*s, pelas regras do README.md de "
                 "lá.\n"
                 "6. Responda ao dono, em português, com um resumo curto do que ficou configurado. "
                 "O chat do app abre assim que o registro termina.\n\n"
                 "Se um passo falhar, não contorne: nada de mexer no banco com outro programa nem "
                 "nos arquivos do MentorIA. Mostre ao dono a mensagem de erro e o que ela pede.\n",
                 shell, (int) readme.len, readme.data, (int) api.len, api.data, (int) tool.len,
                 tool.data, (int) db.len, db.data, (int) tool.len, tool.data, (int) db.len, db.data,
                 find, (int) tool.len, tool.data, (int) db.len, db.data, (int) diary.len,
                 diary.data));
    return str8_list_join(a, &out, (Str8) {0});
}

// A linha do que o dono vê no app, que vai com cada pedido ("Tela: Cronograma; dia aberto:
// 2026-11-25").
static Str8 app_assistant_context(App *app)
{
    Arena *a = app->frame_arena;
    const App_ScreenInfo *screen = &APP_SCREENS[app->state.screen];
    Str8List parts = {0};
    str8_list_push(a, &parts,
                   str8_fmt(a, "tela %.*s", (int) screen->title.len, screen->title.data));
    if (app->local_valid) {
        str8_list_push(a, &parts,
                       str8_fmt(a, "agora: %.*s", 16, app_datetime_format_iso(a, app->local).data));
    }
    if (app->state.screen == APP_SCREEN_CRONOGRAMA && app->crono_started) {
        Str8 day = app_date_format_iso(a, app_date_from_days(app->crono_day));
        str8_list_push(a, &parts,
                       str8_fmt(a, "dia aberto no cronograma: %.*s", (int) day.len, day.data));
    }
    if (app->has_cargo && app->cargo.key.len > 0) {
        str8_list_push(
            a, &parts,
            str8_fmt(a, "edital em estudo: %.*s", (int) app->cargo.key.len, app->cargo.key.data));
    }
    return str8_list_join(a, &parts, S8("; "));
}

// ---- A carga ------------------------------------------------------------------------------------

// Os textos do agente compostos pelo renderizador, dos mais novos para os mais velhos (os
// APP_ASSIST_DOCS mais recentes; os de antes aparecem como texto simples), só com o balão à vista
// (`s->docs_on`: aberto, ou fechando): os que continuam iguais ficam; os que mudaram (o texto
// chegando aos pedaços) e os novos compõem de novo; os que saíram fecham. Com o balão fechado,
// nenhum: uma conversa longa não pesa na memória de quem não a está lendo.
static void app_assistant_docs(App *app)
{
    App_Assistant *s = &app->assistant;
    App_AssistDoc keep[APP_ASSIST_DOCS];
    u32 kept = 0;
    bool used[APP_ASSIST_DOCS] = {0};
    for (u32 back = s->docs_on ? s->view.event_count : 0; back > 0 && kept < APP_ASSIST_DOCS;
         back--) {
        const Db_AssistantEvent *event = &s->view.events[back - 1u];
        if (event->kind != DB_EVENT_TEXTO) {
            continue;
        }
        i32 found = -1;
        for (u32 d = 0; d < s->doc_count; d++) {
            if (!used[d] && s->docs[d].event == event->id && s->docs[d].len == event->text.len) {
                found = (i32) d;
                break;
            }
        }
        if (found >= 0) {
            used[found] = true;
            keep[kept++] = s->docs[found];
            continue;
        }
        Str8 key = str8_fmt(app->frame_arena, "assistente/%lld/%llu", (long long) event->id,
                            (unsigned long long) event->text.len);
        App_Doc *doc =
            app_doc_open(app, key, event->text, nullptr, 0, APP_DOC_SANS | APP_DOC_SMALL);
        if (doc != nullptr) {
            keep[kept++] = (App_AssistDoc) {.event = event->id, .len = event->text.len, .doc = doc};
        }
    }
    for (u32 d = 0; d < s->doc_count; d++) {
        if (!used[d]) {
            app_doc_close(s->docs[d].doc);
        }
    }
    memcpy(s->docs, keep, sizeof(keep[0]) * kept);
    s->doc_count = kept;
}

static App_Doc *app_assistant_doc(App *app, i64 event)
{
    App_Assistant *s = &app->assistant;
    for (u32 d = 0; d < s->doc_count; d++) {
        if (s->docs[d].event == event) {
            return s->docs[d].doc;
        }
    }
    return nullptr;
}

// O último turno da conversa; nullptr se não há.
static const Db_AssistantTurn *app_assistant_last(const App *app)
{
    const Db_AssistantView *v = &app->assistant.view;
    return v->turn_count > 0 ? &v->turns[v->turn_count - 1] : nullptr;
}

// A prévia de uma resposta para a notificação: o último parágrafo (a conclusão, não o "Vou olhar o
// plano" do começo), sem as marcas do markdown; vazio se não há texto.
static Str8 app_assistant_preview(Arena *arena, Str8 answer)
{
    // O último parágrafo: as linhas depois da última linha em branco (as de uma lista também).
    Str8 last = {0};
    u64 start = 0;
    u64 para = 0;      // o começo do parágrafo em formação
    bool blank = true; // a linha anterior estava em branco
    for (u64 i = 0; i <= answer.len; i++) {
        if (i == answer.len || answer.data[i] == '\n') {
            Str8 line = str8_trim(str8_substr(answer, start, i));
            if (line.len > 0) {
                para = blank ? start : para;
                last = str8_trim(str8_substr(answer, para, i));
            }
            blank = line.len == 0;
            start = i + 1u;
        }
    }
    while (last.len > 0 && (last.data[0] == '#' || last.data[0] == '-' || last.data[0] == '>' ||
                            last.data[0] == '*' || last.data[0] == ' ')) {
        last = str8_skip(last, 1);
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, last.len + 1u);
    u64 n = 0;
    for (u64 i = 0; i < last.len; i++) {
        u8 c = last.data[i];
        if (c == '\n') {
            c = ' '; // as linhas do parágrafo numa só
        }
        if (c != '*' && c != '`' && !(c == ' ' && n > 0 && out[n - 1] == ' ')) {
            out[n++] = c;
        }
    }
    return str8(out, n);
}

// O turno acompanhado terminou: com a janela longe, a notificação; com o balão fechado, a marca de
// não lido no botão.
static void app_assistant_finished(App *app, const Db_AssistantTurn *turn)
{
    App_Assistant *s = &app->assistant;
    // O agente acabou de trabalhar no banco: o app relê tudo (as telas, o edital, o registro), sem
    // depender só do diário, para nada ficar velho até reabrir o app.
    app_wrote_all(app);
    app->cargo_due = true;
    app->journal_pending = true;
    s->due = true;
    if (turn->state == DB_TURN_CANCELADO) {
        return; // interrompido pelo dono: não há resposta nova para avisar
    }
    if (!s->open) {
        s->unread = true;
    }
    if (!app->notifs.away) {
        return;
    }
    bool ok = turn->state == DB_TURN_CONCLUIDO;
    App_Notif *n =
        app_notif_push(app, --app->notifs.next_system, ok ? APP_NOTIF_SUCCESS : APP_NOTIF_ERROR);
    n->title_len = app_notif_copy(n->title, APP_NOTIF_TITLE_BYTES,
                                  ok ? S8("O agente respondeu") : S8("O pedido ao agente falhou"));
    Str8 text = ok ? app_assistant_preview(app->frame_arena, turn->answer) : turn->error;
    if (ok && text.len == 0) {
        text = S8("A resposta está no assistente.");
    }
    u64 cut = MIN(text.len, 200u);
    while (cut > 0 && cut < text.len && (text.data[cut] & 0xC0u) == 0x80u) {
        cut--;
    }
    Str8 shown = str8_prefix(text, cut);
    if (cut < text.len) {
        shown = str8_fmt(app->frame_arena, "%.*s…", (int) shown.len, (const char *) shown.data);
    }
    n->text_len = app_notif_copy(n->text, APP_NOTIF_TEXT_BYTES, shown);
    n->label_len = app_notif_copy(n->label, APP_NOTIF_LABEL_BYTES, S8("Ver no chat"));
    n->assistant = true;
    n->conversation = app->assistant.view.conversation;
    n->duration_ms = 12000;
}

// O registro de `agent` como a tela o viu (App_AgentSeen) e de volta como o banco o confere.
static App_AgentSeen app_agent_seen(const Db_Agent *agent)
{
    App_AgentSeen seen = {.kind = agent->kind,
                          .at_len = (u8) MIN(agent->registered_at.len, sizeof(seen.at))};
    if (seen.at_len > 0) {
        memcpy(seen.at, agent->registered_at.data, seen.at_len);
    }
    return seen;
}

static Db_AgentSeen app_agent_seen_db(const App_AgentSeen *seen)
{
    return (Db_AgentSeen) {.kind = seen->kind, .registered_at = str8(seen->at, seen->at_len)};
}

static void app_assistant_load(App *app)
{
    App_Assistant *s = &app->assistant;
    if (app->db == nullptr) {
        return;
    }
    if (s->arena == nullptr) {
        s->arena = arena_create(0);
    }
    // A conversa nova (lida inteira) só troca a velha se a leitura deu certo.
    Arena *fresh = arena_create(0);
    Db_Agent agent = {0};
    Db_AssistantView view = {0};
    Str8 error = {0};
    if (!db_agent_load(app->db, fresh, &agent, &error) ||
        !db_assistant_load(app->db, fresh, APP_ASSIST_TURNS, &view, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        s->load_error_len = (u8) app_notif_copy(s->load_error, sizeof(s->load_error), error);
        arena_destroy(fresh);
        s->due = true;
        app->poll_at_us = app->time_us + APP_POLL_RETRY_US;
        return;
    }
    i64 previous_open = s->view.open_turn;
    // Outro registro chegou (ou o agente saiu): os seletores abertos sobre o anterior fecham, sem
    // levar a escolha para o novo, e o teste dele não vale mais.
    bool replaced =
        s->loaded && (agent.present != s->agent.present || agent.kind != s->agent.kind ||
                      !str8_equal(agent.registered_at, s->agent.registered_at));
    if (replaced) {
        app_combo_close(&s->model);
        app_combo_close(&s->effort);
        app_combo_close(&s->profile);
        s->testing = false;
        s->test_issue = APP_TEST_ISSUE_NONE;
    }
    // Um resultado novo de teste (pela ferramenta, por exemplo) vale mais que a falha local de um
    // pedido anterior (réplica 19b).
    if (s->loaded && !str8_equal(agent.tested_at, s->agent.tested_at)) {
        s->test_issue = APP_TEST_ISSUE_NONE;
    }
    s->load_error_len = 0;
    s->agent = agent;
    s->view = view;
    arena_destroy(s->arena);
    s->arena = fresh;
    s->loaded = true;
    s->due = false;
    s->seen = view.last_event;
    app_assistant_docs(app); // o que chegou: a conversa acompanha se o dono está no fim
    // O teste pedido em Configurações terminou quando o registro dele muda.
    if (s->testing && hash_str8(agent.tested_at, 0) != s->tested_before) {
        s->testing = false;
        s->test_issue = APP_TEST_ISSUE_NONE;
    }
    // Os pedidos que terminaram desde a leitura anterior avisam, o mais novo deles (só o
    // acompanhado avisava, e o que outro processo começou e terminou entre duas leituras passava
    // calado). A primeira leitura de uma conversa só marca o que já terminou.
    bool known = s->announced_in == view.conversation;
    const Db_AssistantTurn *done = nullptr;
    i64 newest = known ? s->announced : 0;
    for (u32 t = 0; t < view.turn_count; t++) {
        const Db_AssistantTurn *turn = &view.turns[t];
        bool final = turn->state == DB_TURN_CONCLUIDO || turn->state == DB_TURN_ERRO ||
                     turn->state == DB_TURN_CANCELADO;
        if (final && turn->id > newest) {
            if (known) {
                done = turn;
            }
            newest = turn->id;
        }
    }
    s->announced = newest;
    s->announced_in = view.conversation;
    if (done != nullptr) {
        app_assistant_finished(app, done);
    }
    s->watched = view.open_turn;
    // Um turno que ficou rodando com o processo morto (o computador desligou no meio) vira erro;
    // um na fila que este app não lançou (o app fechou antes) é lançado agora.
    for (u32 t = 0; t < view.turn_count; t++) {
        const Db_AssistantTurn *turn = &view.turns[t];
        if (turn->id != view.open_turn) {
            continue;
        }
        if (turn->state == DB_TURN_RODANDO && turn->pid > 0 && !process_alive(turn->pid) &&
            app->local_valid) {
            (void) db_assistant_finish(app->db, app->frame_arena, turn->id, DB_TURN_ERRO,
                                       (Str8) {0},
                                       S8("o processo do agente parou antes de terminar (o app "
                                          "ou o computador fechou no meio?)"),
                                       app_now_iso(app), &error);
            s->due = true;
        } else if (turn->state == DB_TURN_FILA && s->spawned != turn->id) {
            Str8 turn_text = str8_fmt(app->frame_arena, "%lld", (long long) turn->id);
            Str8 args[] = {S8("assistente"), S8("rodar"), S8("--turno"), turn_text};
            s->spawn_id = app_agent_spawn(app, args, ARRAY_COUNT(args));
            s->spawn_turn = turn->id;
            s->spawned = turn->id;
            s->spawned_us = app->time_us;
        }
    }
    (void) previous_open;
    app_request_frame(app);
}

// O passo de dados do assistente: relê quando o diário mudou (o registro, um turno) ou quando a
// conferência barata (o maior evento) diz que a conversa andou.
static void app_assistant_step(App *app)
{
    App_Assistant *s = &app->assistant;
    if (app->db == nullptr) {
        return;
    }
    if (!s->loaded) {
        s->due = true;
    }
    if (!s->due && s->peek_due) {
        i64 last = 0;
        i64 open = 0;
        Str8 error = {0};
        if (db_assistant_peek(app->db, app->frame_arena, &last, &open, &error) && last != s->seen) {
            s->due = true;
        }
    }
    s->peek_due = false;
    if (s->due) {
        app_assistant_load(app);
    }
    // O pedido que este app lançou e que continua na fila 60 s depois não começou (o runner abriu
    // e saiu antes de reivindicá-lo: a trava do banco, por exemplo): vira erro, com o "Tentar de
    // novo" da conversa, em vez de ficar "Aguardando o início" para sempre (réplica 20b).
    constexpr u64 START_LIMIT_US = 60000000u;
    if (s->spawned == 0 || s->view.open_turn != s->spawned || !app->local_valid) {
        return;
    }
    for (u32 t = 0; t < s->view.turn_count; t++) {
        const Db_AssistantTurn *turn = &s->view.turns[t];
        if (turn->id != s->spawned || turn->state != DB_TURN_FILA) {
            continue;
        }
        if (app->time_us - s->spawned_us < START_LIMIT_US) {
            app_wake_at(app, s->spawned_us + START_LIMIT_US);
            break;
        }
        Str8 error = {0};
        if (db_assistant_abandon(app->db, app->frame_arena, turn->id,
                                 S8("o agente não começou o pedido em 1 minuto"), app_now_iso(app),
                                 &error)) {
            s->due = true;
        } else {
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        }
        s->spawned_us = app->time_us; // não repete a cada quadro
        break;
    }
}

// ---- Os pedidos ---------------------------------------------------------------------------------

static Arena *app_assistant_pending(App *app)
{
    App_Assistant *s = &app->assistant;
    if (s->pending_arena == nullptr) {
        s->pending_arena = arena_create(0);
    }
    return s->pending_arena;
}

#define APP_ASSIST_REQUEST_MAX 20000u // bytes do pedido com os anexos (db_assistant_send)

// Envia `text` ao agente no quadro seguinte; o do campo (`origin` "chat") leva os anexos e, quando
// grava, esvazia o campo; a sugestão leva só o pedido dela e deixa o rascunho e os anexos como
// estão. false se não dá agora (sem agente, com outro pedido rodando, vazio, grande demais: o texto
// fica onde está).
static bool app_assistant_request_ex(App *app, Str8 text, Str8 origin, bool draft)
{
    App_Assistant *s = &app->assistant;
    text = str8_trim(text);
    if (text.len == 0 || app_assistant_locked(app) || app_assistant_busy(app) ||
        s->send_text.len > 0) {
        return false;
    }
    Arena *a = app_assistant_pending(app);
    if (draft && s->attachment_count > 0) {
        Str8List lines = {0};
        str8_list_push(a, &lines, text);
        str8_list_push(a, &lines, S8("\nArquivos que o dono anexou:"));
        for (u32 i = 0; i < s->attachment_count; i++) {
            str8_list_push(
                a, &lines,
                str8_fmt(a, "- %.*s", (int) s->attachments[i].len, s->attachments[i].data));
        }
        text = str8_list_join(a, &lines, S8("\n"));
    }
    if (text.len > APP_ASSIST_REQUEST_MAX) {
        app_notice(app, S8("O pedido, com os anexos, passa do tamanho que o agente recebe: "
                           "encurte o texto ou tire um anexo."));
        return false;
    }
    s->send_text = str8_copy(a, text);
    s->send_origin = origin;
    s->send_draft = draft;
    app_request_frame(app);
    return true;
}

static bool app_assistant_request(App *app, Str8 text, Str8 origin)
{
    return app_assistant_request_ex(app, text, origin, str8_equal(origin, S8("chat")));
}

// "Tentar de novo" num pedido que falhou: o mesmo pedido, sem o rascunho nem os anexos do campo;
// quando a tentativa anterior já tinha feito algo, o agente é avisado para conferir antes de
// refazer.
static bool app_assistant_retry(App *app, const Db_AssistantTurn *turn)
{
    Str8 text = turn->request;
    if (turn->event_count > 0) {
        text = str8_fmt(app->frame_arena,
                        "%.*s\n\n(Uma tentativa anterior deste pedido parou no meio: confira o "
                        "que já foi feito antes de refazer.)",
                        (int) turn->request.len, (const char *) turn->request.data);
    }
    return app_assistant_request_ex(app, text, S8("chat"), false);
}

// Um pedido pronto de um botão da tela ("Pedir ao agente"): o balão abre com o cartão (a pergunta,
// o que o agente vai fazer, Cancelar e o botão de enviar) no tamanho dele, sem redimensionar nem
// expandir. O dono envia ou desiste; fechar o balão desiste. Sem agente, o balão abre bloqueado (e
// diz o que fazer).
static void app_assistant_propose(App *app, const App_AssistSuggestion *p)
{
    App_Assistant *s = &app->assistant;
    if (s->suggest_arena == nullptr) {
        s->suggest_arena = arena_create(0);
    }
    arena_clear(s->suggest_arena);
    s->suggestion = (App_AssistSuggestion) {
        .active = true,
        .title = str8_copy(s->suggest_arena, p->title),
        .text = str8_copy(s->suggest_arena, p->text),
        .action = str8_copy(s->suggest_arena, p->action.len > 0 ? p->action : S8("Enviar")),
        .prompt = str8_copy(s->suggest_arena, p->prompt),
        .icon = p->icon,
    };
    s->open = true;
    s->engaged = true;
    s->expanded = false;
    s->unread = false;
    app_request_frame(app);
}

// As conferências que fecham os pedidos de planejamento: o agente reconfere pela ficha do trabalho
// e pela conferir, no banco e não de memória. É guia, não trava: o combinado com o dono vale
// (brain/fichas/README.md). As perguntas são as que mais falharam nos testes; o resto está na
// ficha.
static const char APP_EDITAL_CHECK[] =
    "Antes de dizer que terminou, reconfira a entrega com a ficha brain/fichas/edital.md, no banco "
    "e não de memória, e veja em `mentoria-agente conferir` o que ainda falta. As perguntas que "
    "mais pesam: o Edital tem cada frase do conteúdo programático do cargo, na ordem do PDF, sem "
    "nada resumido nem pulado? O plano de etapas vai do início dos estudos à véspera da prova, "
    "sem buraco, com a divisão do método para este horizonte e a conta do tempo do aluno? A ficha "
    "de regras está na memória e a ficha do edital no app? Uma resposta \"não\" volta ao trabalho "
    "daquela parte.";

static const char APP_STAGE_CHECK[] =
    "Antes de dizer que terminou, reconfira a entrega com a ficha brain/fichas/etapa.md, no banco "
    "e não de memória, e veja em `mentoria-agente conferir` o que ainda falta. As perguntas que "
    "mais pesam: o cronograma cobre todos os dias da etapa, sem buraco? Na etapa teórica, todos "
    "os tópicos têm a primeira passada? Nenhum dia passa do tempo do aluno, e os blocos têm o "
    "tamanho do método (teoria e leitura de 40 a 90 minutos, sem blocos picados)? As questões e "
    "as revisões estão na proporção da etapa? Uma resposta \"não\" volta ao trabalho daquela "
    "parte.";

// A conferência que fecha todo pedido de conteúdo (preparar ou antecipar um dia): duas passadas,
// a do que foi pedido e a do aluno, com o idioma e o nível dos materiais.
static const char APP_DELIVERY_CHECK[] =
    "Ao terminar, reconfira o dia com a ficha brain/fichas/dia.md e veja em `mentoria-agente "
    "conferir --dia <data>` o que ainda aguarda. Confira a entrega duas vezes, no banco "
    "(`mentoria-agente dia <data>`) e não de memória. Primeira passada: cada bloco recebeu tudo o "
    "que este pedido lista, ligado a ele, e nenhum ficou aguardando preparação. Segunda passada, "
    "como o aluno vai ver: os materiais estão em português do Brasil e no nível do cargo e do "
    "aluno (memoria/estudante.md; brain/API/conteudo/materiais.md, \"Para quem é\"): nada em "
    "outro idioma sem o edital cobrar a língua ou o aluno pedir, nada acadêmico demais nem raso "
    "demais para o que a banca cobra, e cada link abre; as questões são do conteúdo do edital, no "
    "estilo da banca, com o gabarito e a explicação conferidos; as notas estão certas no "
    "conteúdo. O que o aluno não conseguiria usar, troque, e confira de novo.";

static void app_assistant_propose_analysis(App *app, i64 request)
{
    Arena *arena = app->frame_arena;
    Str8 which = request > 0
                     ? str8_fmt(arena, "o pedido de edital %lld (`mentoria-agente pedido %lld`)",
                                (long long) request, (long long) request)
                     : S8("o pedido de edital que acabei de enviar (o mais novo em "
                          "`mentoria-agente pedidos --estado recebido`)");
    app_assistant_propose(
        app,
        &(App_AssistSuggestion) {
            .title = S8("Analisar o edital?"),
            .text = S8("O agente monta o edital completo, a ficha com as regras da prova e as "
                       "etapas do estudo com as datas. O cronograma vem depois, uma etapa por "
                       "vez. Funciona melhor com um modelo forte, no esforço alto."),
            .action = S8("Analisar agora"),
            .prompt = str8_fmt(
                arena,
                "Atenda %.*s, enviado em Configurações. É a análise do edital, pelo fluxo \"Um "
                "pedido de edital\" de brain/API/fluxos.md e pelo método "
                "(brain/metodologias/01-edital-e-etapas.md). Não monte o cronograma: ele é o "
                "pedido seguinte, uma etapa por vez. Leia um arquivo por vez (uma leitura grande "
                "volta cortada). Em resumo:\n"
                "1. Assuma o pedido (`pedido assumir`).\n"
                "2. O Edital no app: todas as matérias, assuntos e tópicos do conteúdo "
                "programático do cargo, na redação e na ordem do PDF, com a segunda leitura "
                "contra ele (método 01 §1 e §2); importe o edital.\n"
                "3. A ficha de regras em memoria/edital.md e a ficha do edital no app (método 01 "
                "§3).\n"
                "4. O plano de etapas: as etapas do estudo com as datas de início e de fim, do "
                "início dos estudos à véspera da prova, pela capacidade do aluno e pelo tamanho "
                "do edital (método 01 §4). Grave-o na Evolução (observações com \"etapas\" e a "
                "etapa atual) e em memoria/plano.md, com a conta do tempo e as razões.\n"
                "5. %s\n"
                "6. Conclua o pedido (`pedido concluir`; a saída mostra o que a conferência ainda "
                "vê) e conte ao dono, em poucas linhas e sem termos técnicos, o que o edital "
                "pede, as etapas com as datas e que o próximo passo é montar a primeira etapa no "
                "Cronograma (método 01 §6).",
                (int) which.len, (const char *) which.data, APP_EDITAL_CHECK),
            .icon = APP_ICON_WAND,
        });
}

// O pedido de montar uma etapa do cronograma: a que falta (a primeira, a atual que ficou pela
// metade ou a seguinte) ou, com `complete`, os dias sem plano dentro dela. Uma etapa por pedido:
// a seguinte usa o desempenho desta (método 04 §6).
static Str8 app_assistant_plan_prompt(App *app, bool complete)
{
    Str8 today = app_date_format_long(app->frame_arena, app->local, true);
    return str8_fmt(
        app->frame_arena,
        "%s. Hoje é %.*s. Siga o fluxo \"Montar a etapa\" de brain/API/fluxos.md e o método "
        "(brain/metodologias/02-montar-a-etapa.md): leia o plano de etapas (`mentoria-agente "
        "evolucao --secao plano_etapas` e memoria/plano.md), o edital, a ficha de regras, o aluno "
        "(memoria/estudante.md e o que ele escreveu ao enviar o edital) e, da segunda etapa em "
        "diante, o desempenho da anterior. Monte todos os dias da etapa, do primeiro ao último "
        "(folga é um dia com \"blocos\": []), na capacidade real do aluno, com as horas de cada "
        "matéria pelo peso, o tamanho de cada tópico e as partes, as questões, as revisões e os "
        "fixos da etapa; o conteúdo dos blocos (materiais, questões, simulados) fica para a "
        "preparação de cada dia, e o formato é o de brain/API/conteudo/plano.md. Só esta etapa: a "
        "seguinte é outro pedido, quando esta acabar. Se o plano de etapas ainda não existe, "
        "defina-o primeiro (método 01 §4). %s Conte ao dono, em poucas linhas e sem termos "
        "técnicos, o que vem nesta etapa e nesta semana (método 02 §8).",
        complete ? "O meu cronograma tem dias sem plano dentro da etapa. Complete a etapa, sem "
                   "mexer no que já começou"
                 : "Monte a próxima etapa do meu cronograma: a primeira, se ele está vazio; a "
                   "atual, se ela ainda não está montada até o último dia; senão, a seguinte do "
                   "plano de etapas",
        (int) today.len, (const char *) today.data, APP_STAGE_CHECK);
}

// O pedido pronto que espera o dono, sem abrir o balão: o botão chama atenção (pulsa) até o
// clique nele, que abre o balão com o cartão. Para os pedidos que a tela oferece sozinha (o dia
// que falta preparar): o balão nunca abre sem o dono pedir.
static void app_assistant_call(App *app, const App_AssistSuggestion *p)
{
    App_Assistant *s = &app->assistant;
    bool unread = s->unread; // a resposta não lida continua não lida: o balão não abriu
    app_assistant_propose(app, p);
    s->unread = unread;
    s->open = false;
    s->engaged = false;
    s->calling = true;
    s->calling_since_us = app->time_us;
}

// O chamado que perdeu a razão (o dono foi a outro dia): o botão sossega e o pedido sai.
static void app_assistant_call_cancel(App *app)
{
    App_Assistant *s = &app->assistant;
    if (s->calling && !s->open) {
        s->suggestion.active = false;
        app_request_frame(app);
    }
    s->calling = false;
}

static void app_assistant_set_open(App *app, bool open)
{
    App_Assistant *s = &app->assistant;
    s->calling = false; // aberto ou fechado, o chamado foi atendido
    if (!open) {
        s->suggestion.active = false; // o balão fecha como estava (expandido, ele volta ao botão)
        // O foco que estava no balão volta ao botão da estrela, em vez de sumir com o campo.
        Rect focused = ui_rect(app->ui, ui_focus_id(app->ui));
        if (s->open && ui_focus_id(app->ui) != 0 &&
            rect_contains(ui_rect(app->ui, ui_id_in(0, S8("assistente-balao"))),
                          v2(focused.x0, focused.y0))) {
            app->focus_after = ui_id_in(0, S8("assistente-botao"));
            app->focus_after_visible = ui_signal(app->ui, ui_focus_id(app->ui)).focus_visible;
        }
    } else {
        s->unread = false;
        s->focus_input = true;
        s->stick_bottom = true;
        s->expanded = false;
    }
    s->engaged = open;
    s->open = open;
    app_request_frame(app);
}

// Fecha os textos compostos e devolve as arenas (app_destroy).
static void app_assistant_destroy(App *app)
{
    App_Assistant *s = &app->assistant;
    for (u32 d = 0; d < s->doc_count; d++) {
        app_doc_close(s->docs[d].doc);
    }
    s->doc_count = 0;
    arena_destroy(s->arena);
    arena_destroy(s->attach_arena);
    arena_destroy(s->suggest_arena);
    arena_destroy(s->pending_arena);
    *s = (App_Assistant) {0};
}

// Os pedidos dos cliques do quadro anterior.
static void app_assistant_tick(App *app)
{
    App_Assistant *s = &app->assistant;
    if (app->db == nullptr) {
        s->send_text = (Str8) {0};
        return;
    }
    Str8 error = {0};
    Str8 now = app->local_valid ? app_now_iso(app) : (Str8) {0};
    // O pedido do quadro anterior não começou (o programa do agente não abriu): o turno dele não
    // fica na fila para sempre, vira erro na conversa; o teste desiste com um aviso.
    if (s->spawn_id != 0 && app->io.agent_failed == s->spawn_id) {
        s->spawn_id = 0;
        if (s->spawn_turn == 0) {
            s->testing = false;
            s->test_issue = APP_TEST_ISSUE_NOT_STARTED; // o painel diz e oferece repetir
        } else if (now.len > 0) {
            if (!db_assistant_finish(app->db, app->frame_arena, s->spawn_turn, DB_TURN_ERRO,
                                     (Str8) {0},
                                     S8("o agente não começou: o programa dele não abriu (os "
                                        "detalhes estão no log do app)"),
                                     now, &error)) {
                app_notice(app, error);
            }
            s->due = true;
        }
    }
    if (s->send_text.len > 0 && now.len > 0) {
        i64 turn = 0;
        Str8 context = app_assistant_context(app);
        if (db_assistant_send(app->db, app->frame_arena, s->send_origin, s->send_text, context, now,
                              &turn, &error)) {
            Str8 turn_text = str8_fmt(app->frame_arena, "%lld", (long long) turn);
            Str8 args[] = {S8("assistente"), S8("rodar"), S8("--turno"), turn_text};
            s->spawn_id = app_agent_spawn(app, args, ARRAY_COUNT(args));
            s->spawn_turn = turn;
            s->spawned = turn;
            s->spawned_us = app->time_us;
            s->watched = turn;
            // Só o envio do campo consome o rascunho e os anexos (a sugestão leva só o dela).
            if (s->send_draft) {
                if (s->input.data != nullptr) {
                    ui_text_edit_set(&s->input, (Str8) {0});
                }
                s->attachment_count = 0;
            }
            s->stick_bottom = true;
            s->due = true;
        } else {
            app_notice(app, error);
        }
        s->send_text = (Str8) {0};
    }
    if (s->cancel && now.len > 0) {
        s->cancel = false;
        const Db_AssistantTurn *last = app_assistant_last(app);
        i64 open = s->view.open_turn;
        if (open != 0 && db_assistant_finish(app->db, app->frame_arena, open, DB_TURN_CANCELADO,
                                             (Str8) {0}, (Str8) {0}, now, &error)) {
            if (last != nullptr && last->id == open && last->pid > 0) {
                app->io.agent_kill = last->pid;
            }
            s->due = true;
        } else if (error.len > 0) {
            app_notice(app, error);
        }
    }
    if (s->new_conversation && now.len > 0) {
        s->new_conversation = false;
        if (db_assistant_new_conversation(app->db, app->frame_arena, now, &error)) {
            s->due = true;
            app_notice_icon(app, S8("Conversa nova: o agente começa uma sessão do zero."),
                            APP_ICON_CIRCLE_CHECK);
        } else {
            app_notice(app, error);
        }
    }
    if (s->copy_prompt) {
        s->copy_prompt = false;
        app->doc_clip = app_assistant_prompt(app);
        app_notice_icon(app,
                        S8("Instruções copiadas: cole no Claude Code, no Codex ou no Gemini CLI."),
                        APP_ICON_CIRCLE_CHECK);
    }
    if (s->test) {
        s->test = false;
        if (!app_assistant_locked(app)) {
            Str8 args[] = {S8("agente"), S8("testar")};
            s->spawn_id = app_agent_spawn(app, args, ARRAY_COUNT(args));
            s->spawn_turn = 0;
            s->testing = true;
            s->test_issue = APP_TEST_ISSUE_NONE;
            s->tested_before = hash_str8(s->agent.tested_at, 0);
            s->testing_since_us = app->time_us;
        }
    }
    if (s->set_defaults) {
        s->set_defaults = false;
        Db_AgentSeen seen = app_agent_seen_db(&s->pick_seen);
        if (db_agent_set_defaults(app->db, app->frame_arena, &seen, s->pick_model, s->pick_effort,
                                  &error)) {
            s->due = true;
        } else {
            app_notice(app, error);
        }
    }
    if (s->set_profile) {
        s->set_profile = false;
        Db_AgentSeen seen = app_agent_seen_db(&s->pick_seen);
        if (db_agent_set_profile(app->db, app->frame_arena, &seen, s->pick_profile, &error)) {
            s->due = true;
        } else {
            app_notice(app, error);
            s->due = true; // o seletor volta ao que o banco tem
        }
    }
    if (s->pending_arena != nullptr && s->send_text.len == 0) {
        arena_clear(s->pending_arena); // tudo o que os cliques pediram já foi feito
        s->pick_model = s->pick_effort = (Str8) {0};
    }
    if (s->unregister) {
        s->unregister = false;
        Str8 seen = str8(s->unregister_seen.at, s->unregister_seen.at_len);
        if (db_agent_unregister_seen(app->db, app->frame_arena, s->unregister_seen.kind, seen,
                                     &error)) {
            s->due = true;
            app_assistant_set_open(app, false);
            app_notice_icon(app,
                            S8("O agente foi desvinculado: o chat fica bloqueado até um novo "
                               "registro."),
                            APP_ICON_CIRCLE_CHECK);
        } else {
            app_notice(app, error);
            s->due = true; // o registro novo aparece
        }
    }
}
