// app_data.c — o app e o banco: preferências (tema, escala, reduzir movimento, a virada do dia de
// estudo), o edital do cargo ativo em memória, marcações, grupos abertos, o "Marcar todos" com o
// desfazer, a semana do Cronograma com o progresso dela e o aviso discreto de falha.
//
// O cargo é lido inteiro na criação do app (db_load_cargo); cada marcação vai para o banco na
// hora e, se deu certo, para a árvore em memória (contagens refeitas). Uma falha do banco não
// muda a marcação na tela, e um aviso discreto mostra o motivo; abrir e fechar grupos muda a tela
// na hora, e a falha só avisa que o estado não ficou guardado. Quando outro processo muda o edital
// (uma importação, as marcações de um agente) ou o edital em estudo troca, a árvore é relida no
// lugar (app_cargo_reload), e o que o dono tinha aberto volta pela chave.
//
// As gerações por domínio, a conferência do diário (app_db_poll) e a fila das gravações que o
// banco ocupado segurou (App_Writes) estão em "Gerações e mudanças de fora" e "A fila das
// gravações do dono": toda gravação do dono passa por app_write.
//
// O Cronograma lê uma semana por vez (db_load_crono) para crono_arena, no passo de dados da tela:
// ao entrar, ao trocar de semana e quando um domínio que os blocos mostram mudou. Cada escrita de
// progresso vai para o banco e, se deu certo, para a cópia em memória. O tempo de estudo de cada
// dia e de cada bloco vem com a semana (v_tempo_estudo).

#define APP_MICROSECONDS      1000000u
#define APP_NOTICE_US         8000000u // o aviso fica 8 s na tela
#define APP_UNDO_US           5000000u // o "Desfazer" fica 5 s
#define APP_SETTING_THEME     "tema"
#define APP_SETTING_ZOOM      "escala"
#define APP_SETTING_REDUCE    "reduzir_movimento"
#define APP_SETTING_QUESTIONS "edital_questoes_feitas" // "0" esconde as colunas no Edital
#define APP_SETTING_TURN      "dia_vira_as"    // virada do dia de estudo (db.h, "Dia de estudo")
#define APP_SETTING_MENU      "menu_recolhido" // "1": o menu em trilho
#define APP_SETTING_UPDATES   "procurar_atualizacoes" // "0": sem a busca de atualizações

// ---- Aviso -----------------------------------------------------------------------------------

// A frase de uma falha para o dono (copiada em `arena`): a primeira letra maiúscula e sem o
// diagnóstico do SQLite em inglês que as falhas dele trazem no fim (" (SQLite <código>:
// <mensagem>)", db.h), que fica só no log. Os avisos e os estados de tela passam por aqui.
static Str8 app_user_message(Arena *arena, Str8 message)
{
    Str8 suffix = S8(" (SQLite ");
    u64 cut = message.len;
    for (u64 at = str8_find(message, suffix, 0); at < message.len;
         at = str8_find(message, suffix, at + 1)) {
        cut = at;
    }
    u8 *text = PUSH_ARRAY(arena, u8, cut + 1u);
    if (cut > 0) {
        memcpy(text, message.data, cut);
        if (text[0] >= 'a' && text[0] <= 'z') {
            text[0] = (u8) (text[0] - 'a' + 'A');
        }
    }
    return str8(text, cut);
}

// Mostra `message` (copiada) por APP_NOTICE_US e a registra no log, o único rastro de uma falha
// quando não há mais quadros (fechar o app). A tela recebe a frase de app_user_message.
static void app_notice_icon(App *app, Str8 message, App_IconId icon)
{
    arena_clear(app->notice_arena);
    // No tutorial, sobre o exemplo, nenhum aviso: o que o passeio faz lá não é do dono. O vazio
    // fecha o anterior e não abre outro (quem avisou ainda ajusta o tempo).
    bool quiet = app->tour.active && app->tour.on_demo;
    app->notice = quiet ? (Str8) {0} : app_user_message(app->notice_arena, message);
    app->notice_until_us = app->time_us + APP_NOTICE_US;
    app->notice_icon = icon;
    app->notice_undo = false;
    app->notice_seq++; // vira a notificação do sistema no passo seguinte (app_notifs_step)
    app_request_frame(app);
}

static void app_notice(App *app, Str8 message)
{
    LOG_WARN("%.*s", (int) message.len, (const char *) message.data);
    app_notice_icon(app, message, APP_ICON_TRIANGLE_EXCLAMATION);
}

// ---- Gerações e a fila das gravações do dono ----------------------------------------------------
// docs/arquitetura.md, "App aberto".

#define APP_POLL_PERIOD_US   2000000u // sem vigia do -wal: conferir a cada 2 s com a janela visível
#define APP_POLL_RETRY_US    250000u  // uma leitura do diário que falhou: de novo daqui a pouco
#define APP_WRITES_RETRY_US  250000u  // entre as tentativas da fila (cada uma sem esperar a trava)
#define APP_WRITES_NOTICE_US 1000000u // a fila parada há mais que isso: o aviso aparece
// A fila esvaziada de uma vez, cada tentativa esperando a trava (250 ms no app): ao fechar (a
// janela já sumiu), até 15 s (uma importação grande do agente segura a trava por alguns segundos);
// na troca do banco do tutorial (com a janela à vista), até 2 s. O que ainda sobrar vai para o
// arquivo de recuperação.
#define APP_WRITES_CLOSE_TRIES 60u
#define APP_WRITES_SWAP_TRIES  8u
#define APP_NOTICE_MAX_BYTES   400u // o aviso de um agente, no máximo (UTF-8 inteiro)

// O app gravou no domínio `domain`: a geração dele sobe e as telas que o mostram relêem quando
// forem mostradas. `patched` é a tela que já mudou a própria memória com a gravação (não precisa
// reler por causa dela; -1 = nenhuma); se ela já estava atrasada nesse domínio, continua.
// Uma gravação do dono pode concluir (ou reabrir) um bloco de estudo, e o banco dá (ou tira) o
// estudado dos tópicos dele (migração 64), sem passar pela árvore em memória: com uma marcação nova
// no diário desde a última conferência, o edital é relido e as telas dele também. O diário inteiro
// continua com app_db_poll (o id dele não anda aqui).
static void app_wrote_edital(App *app)
{
    if (app->db == nullptr) {
        return;
    }
    u32 domains = 0;
    i64 last = 0;
    Str8 error = {0};
    if (!db_changed_domains(app->db, app->frame_arena, MAX(app->journal_seen, app->journal_own),
                            &domains, &last, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        return;
    }
    app->journal_own = last;
    if ((domains & (1u << DB_DOMAIN_EDITAL)) != 0) {
        app->gens[DB_DOMAIN_EDITAL]++;
        app->cargo_due = true;
    }
}

static void app_wrote(App *app, Db_Domain domain, i32 patched)
{
    if (domain >= DB_DOMAIN_COUNT) {
        return;
    }
    bool current = patched >= 0 && app->seen[patched][domain] == app->gens[domain];
    app->gens[domain]++;
    if (current) {
        app->seen[patched][domain] = app->gens[domain];
    }
    app_wrote_edital(app);
}

// Todas as gerações sobem: o edital em estudo trocou ou foi relido (tudo pode ter mudado).
static void app_wrote_all(App *app)
{
    for (u32 d = 0; d < DB_DOMAIN_COUNT; d++) {
        app->gens[d]++;
    }
}

// Uma falha de gravação: o aviso com o motivo; e, como a causa pode ser uma mudança de fora ainda
// não vista (a chave saiu numa reimportação), o banco é conferido no próximo quadro.
static void app_notice_write_failure(App *app, Str8 error)
{
    app_notice(app, error);
    app->poll_due = true;
}

// A fila das gravações do dono (App_Writes, app_internal.h).

typedef enum : u8 {
    APP_WRITE_OK,     // gravou agora
    APP_WRITE_QUEUED, // o banco estava ocupado (ou a fila não está vazia): vai ser refeita
    APP_WRITE_FAILED, // recusada (o motivo em `error`): repetir não resolve
} App_WriteResult;

// A bateria aberta de Questões recebe a resposta ou a marca que a fila gravou (app_questoes.c).
static void quest_written(App *app, const App_Write *w, const Db_Attempt *attempt);
// A exclusão de um material que a fila gravou oferece o Desfazer; o Salvar que ela recusou volta ao
// formulário (app_material.c).
static void app_mat_written(App *app, const App_Write *w);
static void app_mat_refused(App *app, const App_Write *w);
static void config_written(App *app, const App_Write *w);             // configuracoes.c
static void config_refused(App *app, const App_Write *w, Str8 error); // idem

// A gravação `w` no banco, agora; a tentativa gravada vai em `attempt` (pode ser nulo).
static bool app_write_exec(App *app, const App_Write *w, Db_Attempt *attempt, Str8 *error)
{
    Db *db = app->db;
    Arena *arena = app->frame_arena;
    switch (w->kind) {
    case APP_WRITE_OPEN:
        return db_set_open(db, arena, w->text[0], w->flag, error);
    case APP_WRITE_CRONO_TASK:
        return db_set_crono_task(db, arena, w->text[0], w->text[1], w->text[2], (i32) w->number,
                                 w->text[3], error);
    case APP_WRITE_MATERIAL_STUDIED:
        return db_set_material_studied(db, arena, w->text[0], w->flag, w->text[1], error);
    case APP_WRITE_SETTING:
        return db_set_setting(db, arena, w->text[0], w->text[1], error);
    case APP_WRITE_NOTE_FAVORITE:
        return db_set_note_favorite(db, arena, w->text[0], w->flag, w->text[1], error);
    case APP_WRITE_QUESTION_MARKED:
        return db_set_question_marked(db, arena, w->text[0], w->flag, w->text[1], error);
    case APP_WRITE_INK_ADD: {
        f64 size = 0.0;
        u32 color = 0;
        Str8 hex = w->text[4];
        for (u64 i = 1; i < hex.len; i++) {
            u8 c = hex.data[i];
            color = color * 16u + (c >= 'a' ? (u32) (c - 'a' + 10) : (u32) (c - '0'));
        }
        (void) str8_to_f64(w->text[5], &size);
        Db_InkStroke stroke = {.id = w->number,
                               .question = w->text[1],
                               .marker = w->flag,
                               .color = color & 0x00FFFFFFu,
                               .size = (f32) size,
                               .points = w->text[2],
                               .created = w->text[3]};
        return db_ink_add(db, arena, w->text[0], &stroke, error);
    }
    case APP_WRITE_INK_DELETE: {
        u32 count = (u32) (w->text[0].len / 8u);
        i64 *ids = PUSH_ARRAY_NO_ZERO(arena, i64, MAX(count, 1u));
        for (u32 i = 0; i < count; i++) {
            u64 v = 0;
            for (u32 b = 0; b < 8; b++) {
                v |= (u64) w->text[0].data[i * 8u + b] << (8u * b);
            }
            ids[i] = (i64) v;
        }
        return db_ink_delete(db, arena, ids, count, error);
    }
    case APP_WRITE_INK_CLEAR:
        return db_ink_clear(db, arena, w->text[0], error);
    case APP_WRITE_ATTEMPT: {
        Db_Attempt out = {0};
        return db_add_attempt(db, arena, &w->attempt, attempt != nullptr ? attempt : &out, error);
    }
    case APP_WRITE_NOTE_OPENED:
        return db_mark_note_opened(db, arena, w->text[0], w->text[1], error);
    case APP_WRITE_NOTE_REVIEWED:
        return db_replace_note_review(db, arena, w->text[0], (i32) w->number, w->text[1],
                                      w->text[2], nullptr, error);
    case APP_WRITE_NOTE_UNREVIEWED:
        return db_unmark_note_reviewed_since(db, arena, w->text[0], w->text[1], nullptr, error);
    case APP_WRITE_NOTE_UNDO_REVIEW:
        return db_unmark_note_reviewed(db, arena, w->number, error);
    case APP_WRITE_ACTIVE_CARGO:
        return db_set_active_cargo(db, arena, w->text[0], error);
    case APP_WRITE_REQUEST_CREATE:
        return import_request(db, arena, (Db_RequestKind) w->number, w->text[0], w->text[1],
                              w->text[2], nullptr, error);
    case APP_WRITE_NOTIF_END: {
        i64 state = 0;
        i64 version = 0;
        (void) str8_to_i64(w->text[0], &state);
        (void) str8_to_i64(w->text[2], &version);
        return db_notification_finish(db, arena, w->number, version, (Db_NotifState) state,
                                      w->text[1], error);
    }
    case APP_WRITE_REQUEST_STORED: {
        Db_RequestNew request = {.kind = (Db_RequestKind) w->number,
                                 .file = w->text[0],
                                 .sha256 = w->text[1],
                                 .original_name = w->text[2],
                                 .params = w->text[3]};
        return db_request_create(db, arena, &request, w->text[4], nullptr, error);
    }
    case APP_WRITE_MATERIAL_SAVE: {
        Db_MaterialInput input = {.item = w->text[3],
                                  .type = w->text[4],
                                  .title = w->text[5],
                                  .link = w->text[6],
                                  .seconds = (i32) w->number,
                                  .description = w->text[7]};
        bool saved =
            db_save_material(db, arena, w->text[0], w->text[1], &input, w->text[2], nullptr, error);
        if (!saved && error->len == 0) {
            *error = S8(MAT_CHANGED_TEXT);
        }
        return saved;
    }
    case APP_WRITE_MATERIAL_DELETE:
        return db_delete_material(db, arena, w->text[0], w->text[2], w->text[1], error);
    case APP_WRITE_MATERIAL_RESTORE:
        return db_restore_material(db, arena, w->text[0], error);
    case APP_WRITE_DISC_CHECKED:
        return db_discursive_set_checked(db, arena, w->number, w->flag, w->text[0], error);
    case APP_WRITE_DISC_PERCEIVED:
        return db_discursive_set_perceived(db, arena, w->number, w->text[0], error);
    case APP_WRITE_DISC_MARKED:
        return db_discursive_set_marked(db, arena, w->text[0], w->flag, w->text[1], error);
    case APP_WRITE_DISC_DRAFT:
        return db_disc_draft_save(db, arena, w->text[0], w->text[1],
                                  w->text[2].len > 0 ? w->text[2].data : nullptr, w->paragraph,
                                  (i32) w->number, w->text[3], error);
    case APP_WRITE_REQUEST_CANCEL:
        return db_request_update(db, arena, w->number, DB_REQUEST_CANCELADO, (Str8) {0}, (Str8) {0},
                                 w->text[0], error);
    case APP_WRITE_SIM_DRAFT: {
        // As linhas por cópia (o texto pode vir do arquivo de recuperação, sem alinhamento).
        u32 count = (u32) MIN(w->text[4].len / sizeof(u32), (u64) UINT32_MAX);
        u32 *lines = PUSH_ARRAY(arena, u32, MAX(count, 1u));
        if (count > 0) {
            memcpy(lines, w->text[4].data, (u64) count * sizeof(u32));
        }
        i64 seconds = 0;
        (void) str8_to_i64(w->text[5], &seconds);
        return db_simulado_save_draft(db, arena, w->number, w->text[0], w->text[1],
                                      w->text[2].len > 0 ? w->text[2].data : nullptr, w->paragraph,
                                      lines, MAX(count, 1u), (i32) seconds, w->text[3], error);
    }
    case APP_WRITE_KIND_COUNT:
        break; // não é uma gravação (o arquivo de recuperação confere o tipo antes)
    }
    UNREACHABLE();
}

// Uma cópia de `w` no fim da fila (os textos na arena dela).
static void app_writes_push(App *app, const App_Write *w)
{
    App_Writes *q = &app->writes;
    if (q->arena == nullptr) {
        q->arena = arena_create(0);
    }
    App_Write *copy = PUSH_STRUCT(q->arena, App_Write);
    *copy = *w;
    copy->next = nullptr;
    for (u32 i = 0; i < APP_WRITE_TEXTS; i++) {
        copy->text[i] = str8_copy(q->arena, w->text[i]);
    }
    if (w->kind == APP_WRITE_ATTEMPT) {
        // Os textos da tentativa apontam para as cópias.
        copy->attempt.question = copy->text[0];
        copy->attempt.answer = copy->text[1];
        copy->attempt.perceived = copy->text[2];
        copy->attempt.battery = copy->text[3];
        copy->attempt.now = copy->text[4];
    }
    if (q->last == nullptr) {
        q->first = copy;
        q->since_us = app->time_us;
        q->retry_at_us = app->time_us + APP_WRITES_RETRY_US;
    } else {
        q->last->next = copy;
    }
    q->last = copy;
    q->count++;
}

// Grava `w` agora, se a fila está vazia; com o banco ocupado por outro processo, ou com outras
// gravações ainda na fila (a ordem do dono vale), ela vai para o fim da fila e é refeita fora da
// construção (app_writes_run). Em APP_WRITE_OK, quem chama muda a memória; em APP_WRITE_QUEUED,
// não (a tela relê quando a fila gravar); em APP_WRITE_FAILED, avisa com `error`.
static App_WriteResult app_write(App *app, const App_Write *w, Str8 *error)
{
    if (app->writes.count == 0) {
        if (app_write_exec(app, w, nullptr, error)) {
            return APP_WRITE_OK;
        }
        if (db_last_failure(app->db) != DB_FAILURE_BUSY) {
            return APP_WRITE_FAILED;
        }
        LOG_WARN("banco ocupado; a gravação vai ser repetida: %.*s", (int) error->len,
                 (const char *) error->data);
    }
    app_writes_push(app, w);
    return APP_WRITE_QUEUED;
}

// Para quem grava direto (precisa do que a função do banco devolve): depois de uma falha, `w` vai
// para a fila se o banco estava ocupado (true); false, a falha é do dado e quem chama avisa.
static bool app_write_defer(App *app, const App_Write *w)
{
    if (db_last_failure(app->db) != DB_FAILURE_BUSY) {
        return false;
    }
    app_writes_push(app, w);
    return true;
}

// Uma gravação do tipo `kind` sobre a chave `key` (text[0]) já espera na fila.
static bool app_writes_has(const App *app, App_WriteKind kind, Str8 key)
{
    for (const App_Write *w = app->writes.first; w != nullptr; w = w->next) {
        if (w->kind == kind && str8_equal(w->text[0], key)) {
            return true;
        }
    }
    return false;
}

// A última gravação do tipo `kind` sobre `key` que espera na fila (nullptr: nenhuma): o que o banco
// ainda não tem (o rascunho aberto de novo com o banco ocupado).
static const App_Write *app_writes_last(const App *app, App_WriteKind kind, Str8 key)
{
    const App_Write *last = nullptr;
    for (const App_Write *w = app->writes.first; w != nullptr; w = w->next) {
        if (w->kind == kind && str8_equal(w->text[0], key)) {
            last = w;
        }
    }
    return last;
}

// Tira da fila as gravações do tipo `kind` sobre `key` que perderam a razão (o rascunho de uma
// resposta que acabou de ser enviada). A primeira só sai se não está sendo tentada agora: a fila
// nunca corre durante quem chama (o quadro).
static void app_writes_drop(App *app, App_WriteKind kind, Str8 key)
{
    App_Writes *q = &app->writes;
    if (q->count == 0) {
        return; // nada na fila (e a arena dela pode nem existir ainda)
    }
    App_Write *previous = nullptr;
    for (App_Write *w = q->first; w != nullptr;) {
        App_Write *next = w->next;
        if (w->kind == kind && str8_equal(w->text[0], key)) {
            if (previous == nullptr) {
                q->first = next;
            } else {
                previous->next = next;
            }
            if (q->last == w) {
                q->last = previous;
            }
            q->count--;
        } else {
            previous = w;
        }
        w = next;
    }
    if (q->first == nullptr) {
        q->last = nullptr;
        arena_clear(q->arena);
    }
}

// Tira a primeira da fila (a que acabou de passar ou foi recusada de vez).
static void app_writes_pop(App *app)
{
    App_Writes *q = &app->writes;
    q->first = q->first->next;
    q->count--;
    if (q->first == nullptr) {
        q->last = nullptr;
        arena_clear(q->arena);
    }
}

// Refaz as gravações da fila, na ordem, até a primeira que o banco ainda recusa por estar ocupado
// (então espera APP_WRITES_RETRY_US). Cada uma que passa sobe a geração do domínio dela (as telas
// relêem; o edital, no lugar); uma recusada por outro motivo sai com o aviso. Se a fila demora mais
// que APP_WRITES_NOTICE_US, o aviso diz que o banco está ocupado; quando ela esvazia, que gravou,
// só se nenhuma saiu recusada (o aviso da recusa fica: "Tudo gravado" o cobriria). Com `wait` (só
// ao fechar), cada tentativa espera a trava como uma gravação comum.
static void app_writes_run(App *app, bool wait)
{
    App_Writes *q = &app->writes;
    if (q->count == 0 || app->db == nullptr || app->time_us < q->retry_at_us) {
        return;
    }
    while (q->first != nullptr) {
        Str8 error = {0};
        Db_Attempt attempt = {0};
        // Sem esperar a trava: ocupado de novo, a fila tenta no próximo prazo, sem prender o
        // quadro.
        db_set_busy_wait(app->db, wait);
        bool written = app_write_exec(app, q->first, &attempt, &error);
        db_set_busy_wait(app->db, true);
        if (!written) {
            if (db_last_failure(app->db) == DB_FAILURE_BUSY) {
                q->retry_at_us = app->time_us + APP_WRITES_RETRY_US;
                if (app->time_us >= q->since_us + APP_WRITES_NOTICE_US) {
                    q->noticed = true;
                    app_notice_icon(app,
                                    S8("O banco está em uso por outro programa: o que você fez "
                                       "vai ser gravado assim que ele liberar."),
                                    APP_ICON_HOURGLASS);
                }
                return;
            }
            app_notice_write_failure(app, error);
            app_mat_refused(app, q->first);
            config_refused(app, q->first, error);
            q->refused = true;
        } else {
            app_wrote(app, q->first->domain, -1);
            if (q->first->domain == DB_DOMAIN_EDITAL || q->first->kind == APP_WRITE_ACTIVE_CARGO) {
                app->cargo_due = true; // a árvore em memória não tem a mudança: relida no lugar
            }
            quest_written(app, q->first, &attempt); // a bateria aberta não é relida
            app_mat_written(app, q->first);
            config_written(app, q->first);
        }
        app_writes_pop(app);
        q->since_us = app->time_us;
    }
    // O aviso com Desfazer (um material que a fila excluiu agora) já diz que gravou: fica.
    if (q->noticed && !q->refused && !app->notice_undo) {
        app_notice_icon(app, S8("Tudo gravado."), APP_ICON_CIRCLE_CHECK);
    }
    q->noticed = false;
    q->refused = false;
}

// ---- O arquivo de recuperação da fila -----------------------------------------------------------
// O que o banco ainda recusava quando o app fechou (o agente segurou a trava além da espera) vai
// para <pasta do banco>/fila-pendente.bin, e a abertura seguinte o põe de volta na fila, na ordem,
// e o apaga. Só entra nele o que comprovadamente não gravou: refazer não duplica nada.
//
// shortcut: o app derrubado (sem app_destroy) com o banco ocupado perde a fila em memória; gravar o
// arquivo a cada mudança da fila pediria refazer sem duplicar (uma marca por gravação no banco).
#define APP_PENDING_FILE    "fila-pendente.bin"
#define APP_PENDING_MAGIC   "MNTRFILA"
#define APP_PENDING_VERSION 1u
// O arquivo inteiro, nas duas pontas: a gravação que passaria dele vai para o log como perdida, e
// a leitura não aceita mais (as contagens de dentro valem pelos bytes que ele tem: quem grava e
// quem lê concordam, e uma fila grande, que a memória não limita, não é recusada inteira na volta).
#define APP_PENDING_FILE_MAX MB(512u)
// O menor espaço de uma gravação no arquivo: o cabeçalho, o número, a versão e os segundos da
// tentativa, a contagem das chaves e o tamanho de cada texto.
#define APP_PENDING_WRITE_MIN (4u + 8u + 4u + 4u + 4u + 4u * APP_WRITE_TEXTS)

static Str8 app_pending_path(App *app, Arena *arena)
{
    Str8 folder = app->db != nullptr ? db_folder(app->db, arena) : (Str8) {0};
    return folder.len > 0 ? str8_fmt(arena, "%.*s/" APP_PENDING_FILE, (int) folder.len,
                                     (const char *) folder.data)
                          : (Str8) {0};
}

static void app_pending_u32(Str8List *out, Arena *arena, u32 v)
{
    u8 *b = PUSH_ARRAY_NO_ZERO(arena, u8, 4);
    for (u32 i = 0; i < 4; i++) {
        b[i] = (u8) (v >> (8u * i));
    }
    str8_list_push(arena, out, str8(b, 4));
}

static void app_pending_u64(Str8List *out, Arena *arena, u64 v)
{
    app_pending_u32(out, arena, (u32) v);
    app_pending_u32(out, arena, (u32) (v >> 32u));
}

static void app_pending_text(Str8List *out, Arena *arena, Str8 text)
{
    app_pending_u32(out, arena, (u32) text.len);
    str8_list_push(arena, out, text);
}

// Grava a fila no arquivo de recuperação (atômico; o SHA-256 do conteúdo no fim).
static void app_writes_save_pending(App *app)
{
    TempArena scratch = scratch_begin(nullptr, 0);
    Arena *a = scratch.arena;
    Str8 path = app_pending_path(app, a);
    if (path.len == 0) {
        scratch_end(scratch);
        return;
    }
    Str8List out = {0};
    str8_list_push(a, &out, S8(APP_PENDING_MAGIC));
    app_pending_u32(&out, a, APP_PENDING_VERSION);
    app_pending_u32(&out, a, app->writes.count);
    for (const App_Write *w = app->writes.first; w != nullptr; w = w->next) {
        u8 *head = PUSH_ARRAY_NO_ZERO(a, u8, 4);
        head[0] = (u8) w->kind;
        head[1] = (u8) w->domain;
        head[2] = w->flag ? 1u : 0u;
        head[3] = w->paragraph;
        str8_list_push(a, &out, str8(head, 4));
        app_pending_u64(&out, a, (u64) w->number);
        app_pending_u32(&out, a, (u32) w->attempt.version);
        app_pending_u32(&out, a, (u32) w->attempt.seconds);
        app_pending_u32(&out, a, 0); // as chaves da marcação do dono (que saiu): nenhuma
        for (u32 i = 0; i < APP_WRITE_TEXTS; i++) {
            app_pending_text(&out, a, w->text[i]);
        }
    }
    Str8 body = str8_list_join(a, &out, (Str8) {0});
    // O resumo no fim, pela lista de bytes (str8_fmt pararia no primeiro zero do arquivo).
    u8 *digest = PUSH_ARRAY_NO_ZERO(a, u8, SHA256_DIGEST_BYTES);
    sha256_digest(body, digest);
    str8_list_push(a, &out, str8(digest, SHA256_DIGEST_BYTES));
    Str8 data = str8_list_join(a, &out, (Str8) {0});
    Str8 error = {0};
    bool fits = data.len <= APP_PENDING_FILE_MAX;
    if (!fits) {
        error = S8("a fila passaria de 512 MB");
    }
    if (fits && file_write_atomic(a, path, data, &error)) {
        LOG_WARN(
            "o banco continuou ocupado ao fechar: %u gravações guardadas para a próxima abertura "
            "(%.*s)",
            app->writes.count, (int) path.len, (const char *) path.data);
    } else {
        for (App_Write *w = app->writes.first; w != nullptr; w = w->next) {
            LOG_ERROR("gravação perdida ao fechar (o banco ocupado e o arquivo de recuperação "
                      "recusado: %.*s): %.*s",
                      (int) error.len, (const char *) error.data, (int) w->text[0].len,
                      (const char *) w->text[0].data);
        }
    }
    scratch_end(scratch);
}

// Um leitor dos bytes do arquivo: cada leitura confere o tamanho (`ok` cai e fica).
typedef struct App_PendingReader {
    Str8 data;
    u64 at;
    bool ok;
} App_PendingReader;

static u32 app_pending_read_u32(App_PendingReader *r)
{
    if (!r->ok || r->data.len - r->at < 4) {
        r->ok = false;
        return 0;
    }
    u32 v = 0;
    for (u32 i = 0; i < 4; i++) {
        v |= (u32) r->data.data[r->at + i] << (8u * i);
    }
    r->at += 4;
    return v;
}

static Str8 app_pending_read_text(App_PendingReader *r, Arena *arena)
{
    u32 len = app_pending_read_u32(r);
    if (!r->ok || r->data.len - r->at < len) {
        r->ok = false;
        return (Str8) {0};
    }
    Str8 text = str8_copy(arena, str8(r->data.data + r->at, len));
    r->at += len;
    return text;
}

// Na abertura: as gravações do arquivo de recuperação voltam à fila, na ordem (a fila as tenta no
// primeiro prazo), e o arquivo sai. Um arquivo que não confere (cortado, de outra versão, mexido)
// não é refeito: fica com outro nome, para quem quiser olhar, e o log diz.
static void app_writes_load_pending(App *app)
{
    TempArena scratch = scratch_begin(nullptr, 0);
    Arena *a = scratch.arena;
    Str8 path = app_pending_path(app, a);
    Str8 data = {0};
    Str8 error = {0};
    FileInfo info = {0};
    if (path.len == 0 || !file_info(a, path, &info, &error) || info.kind != FILE_KIND_REGULAR) {
        scratch_end(scratch);
        return;
    }
    bool ok = file_read_all(a, path, APP_PENDING_FILE_MAX, &data, &error) &&
              data.len > 8 + SHA256_DIGEST_BYTES;
    u8 digest[SHA256_DIGEST_BYTES];
    if (ok) {
        Str8 body = str8_prefix(data, data.len - SHA256_DIGEST_BYTES);
        sha256_digest(body, digest);
        ok = memcmp(digest, data.data + body.len, SHA256_DIGEST_BYTES) == 0 &&
             str8_starts_with(body, S8(APP_PENDING_MAGIC));
        data = body;
    }
    App_PendingReader r = {.data = data, .at = 8, .ok = ok};
    ok = ok && app_pending_read_u32(&r) == APP_PENDING_VERSION;
    u32 count = ok ? app_pending_read_u32(&r) : 0;
    ok = ok && r.ok && count <= (data.len - r.at) / APP_PENDING_WRITE_MIN;
    // Lidas todas antes de qualquer uma entrar na fila: um arquivo pela metade não entra pela
    // metade.
    App_Write *writes = ok ? PUSH_ARRAY(a, App_Write, MAX(count, 1u)) : nullptr;
    for (u32 n = 0; ok && n < count; n++) {
        App_Write *w = &writes[n];
        u32 head = app_pending_read_u32(&r);
        w->kind = (App_WriteKind) (head & 0xFFu);
        w->domain = (Db_Domain) ((head >> 8u) & 0xFFu);
        w->flag = ((head >> 16u) & 0xFFu) != 0;
        w->paragraph = (u8) (head >> 24u);
        u64 low = app_pending_read_u32(&r);
        u64 high = app_pending_read_u32(&r);
        w->number = (i64) (low | (high << 32u));
        w->attempt.version = (i32) app_pending_read_u32(&r);
        w->attempt.seconds = (i32) app_pending_read_u32(&r);
        // As chaves só vinham na marcação do dono (o tipo 0, que saiu): lidas e deixadas, como a
        // própria gravação (abaixo).
        u32 keys = app_pending_read_u32(&r);
        ok = r.ok && w->kind < APP_WRITE_KIND_COUNT && w->domain <= DB_DOMAIN_COUNT &&
             keys <= (data.len - r.at) / 4u; // cada chave tem ao menos o tamanho
        for (u32 i = 0; ok && i < keys; i++) {
            (void) app_pending_read_text(&r, a);
        }
        for (u32 i = 0; ok && i < APP_WRITE_TEXTS; i++) {
            w->text[i] = app_pending_read_text(&r, a);
        }
        ok = ok && r.ok;
        if (ok && w->kind == APP_WRITE_ATTEMPT) {
            w->attempt.question = w->text[0];
            w->attempt.answer = w->text[1];
            w->attempt.perceived = w->text[2];
            w->attempt.battery = w->text[3];
            w->attempt.now = w->text[4];
        }
    }
    ok = ok && r.at == data.len;
    if (ok) {
        u32 marks = 0;
        for (u32 n = 0; n < count; n++) {
            if (writes[n].kind == 0) {
                marks++; // a marcação do dono no Edital: o estudado é do agente
                continue;
            }
            app_writes_push(app, &writes[n]);
        }
        if (marks > 0) {
            LOG_WARN("%u marcações do Edital da fila guardada ficaram de fora (o estudado é do "
                     "agente)",
                     marks);
        }
        app->writes.retry_at_us = 0; // na primeira chance
        LOG_INFO("a fila da última vez voltou: %u gravações (o banco estava ocupado ao fechar)",
                 count);
        if (!file_delete(a, path, &error)) {
            LOG_WARN("o arquivo de recuperação da fila não saiu: %.*s", (int) error.len,
                     (const char *) error.data);
        }
    } else {
        Str8 aside = str8_fmt(a, "%.*s.recusado", (int) path.len, (const char *) path.data);
        LOG_ERROR("o arquivo de recuperação da fila não confere e não foi refeito: %.*s",
                  (int) path.len, (const char *) path.data);
        (void) file_rename(a, path, aside, &error);
    }
    scratch_end(scratch);
}

// Ao fechar o app: a fila tem mais tentativas (o agente pode estar terminando); o que o banco ainda
// recusar vai para o arquivo de recuperação.
static void app_writes_flush(App *app, u32 tries)
{
    App_Writes *q = &app->writes;
    for (u32 t = 0; q->count > 0 && app->db != nullptr && t < tries; t++) {
        q->retry_at_us = 0;
        app_writes_run(app, true);
    }
    if (q->count > 0) {
        // Para o arquivo de recuperação do banco delas (a abertura seguinte, ou a volta a ele na
        // troca, as refaz), e a fila esvazia: nunca vão para outro banco.
        app_writes_save_pending(app);
        q->first = nullptr;
        q->last = nullptr;
        q->count = 0;
        arena_clear(q->arena);
    }
}

// ---- Preferências ----------------------------------------------------------------------------

static const char *const APP_THEME_NAMES[] = {
    [APP_THEME_SYSTEM] = "sistema",
    [APP_THEME_LIGHT] = "claro",
    [APP_THEME_DARK] = "escuro",
};

// Lê as preferências do banco para `state`. Valor estranho (editado à mão) é ignorado.
static void app_settings_load(App *app)
{
    if (app->db == nullptr) {
        return;
    }
    TempArena scratch = scratch_begin(nullptr, 0);
    Str8 value = {0};
    Str8 error = {0};
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_THEME), &value, &error)) {
        for (u32 i = 0; i < ARRAY_COUNT(APP_THEME_NAMES); i++) {
            if (str8_equal(value, str8_cstr(APP_THEME_NAMES[i]))) {
                app->state.theme = (App_ThemeChoice) i;
            }
        }
    }
    i64 percent = 0;
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_ZOOM), &value, &error) &&
        str8_to_i64(value, &percent) && percent >= (i64) (APP_ZOOM_MIN * 100.0f) &&
        percent <= (i64) (APP_ZOOM_MAX * 100.0f)) {
        app->state.zoom = (f32) percent / 100.0f;
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_REDUCE), &value, &error)) {
        app->state.reduce_motion = str8_equal(value, S8("1"));
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_QUESTIONS), &value, &error)) {
        app->state.hide_questions = str8_equal(value, S8("0"));
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_MENU), &value, &error)) {
        app->state.menu_collapsed = str8_equal(value, S8("1"));
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_UPDATES), &value, &error)) {
        app->state.skip_updates = str8_equal(value, S8("0"));
    }
    if (db_get_setting(app->db, scratch.arena, S8(APP_SETTING_TURN), &value, &error) &&
        !app_day_turn_parse(value, &app->day_turn)) {
        LOG_WARN("preferência %s inválida no banco; vale %02d:%02d", APP_SETTING_TURN,
                 APP_DAY_TURN_DEFAULT / 60, APP_DAY_TURN_DEFAULT % 60);
    }
    if (error.len > 0) {
        LOG_ERROR("preferências: %.*s", (int) error.len, (const char *) error.data);
    }
    scratch_end(scratch);
    app->saved = app->state;
}

// Outro processo gravou preferências (tema, zoom, virada do dia...): relê as do banco, menos as que
// o dono mudou e ainda não foram gravadas. Mudar a virada do dia refaz o Cronograma (o dia de
// estudo de cada marca depende dela).
static void app_settings_refresh(App *app)
{
    App_State pending = app->state;
    App_State was = app->saved;
    i32 turn = app->day_turn;
    app_settings_load(app);
    App_State fresh = app->state;
    app->state = pending;
    app->saved = was;
#define KEEP_FRESH(field)               \
    if (pending.field == was.field) {   \
        app->state.field = fresh.field; \
        app->saved.field = fresh.field; \
    }
    KEEP_FRESH(theme)
    KEEP_FRESH(zoom)
    KEEP_FRESH(reduce_motion)
    KEEP_FRESH(hide_questions)
    KEEP_FRESH(menu_collapsed)
    KEEP_FRESH(skip_updates)
#undef KEEP_FRESH
    if (turn != app->day_turn) {
        app->gens[DB_DOMAIN_CRONOGRAMA]++;
    }
}

// Grava uma preferência (pela fila: com o banco ocupado, ela é refeita depois). Uma recusada
// avisa uma vez; as outras do mesmo quadro são tentadas mesmo assim.
static void app_setting_write(App *app, const char *key, Str8 value)
{
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_SETTING,
                       .domain = DB_DOMAIN_CONFIGURACAO,
                       .text = {str8_cstr(key), value}};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        // O ajuste vale nesta sessão; o aviso diz que ele não ficou guardado (a escolha aplicada e
        // a guardada são estados diferentes).
        Str8 reason = app_user_message(app->frame_arena, error);
        app_notice(app, str8_fmt(app->frame_arena,
                                 "O ajuste vale agora, mas não foi guardado para a próxima vez: "
                                 "%.*s",
                                 (int) reason.len, (const char *) reason.data));
    } else if (result == APP_WRITE_OK) {
        app_wrote(app, DB_DOMAIN_CONFIGURACAO, APP_SCREEN_CONFIGURACOES);
    }
}

// Grava as preferências que mudaram desde a última gravação, cada uma por si. O estado salvo é
// igualado mesmo numa falha: o aviso aparece uma vez, não a cada quadro.
static void app_settings_save(App *app)
{
    if (app->db == nullptr) {
        return;
    }
    Arena *arena = app->frame_arena;
    if (app->state.theme != app->saved.theme) {
        app_setting_write(app, APP_SETTING_THEME, str8_cstr(APP_THEME_NAMES[app->state.theme]));
    }
    if (app->state.zoom != app->saved.zoom) {
        app_setting_write(app, APP_SETTING_ZOOM,
                          str8_fmt(arena, "%d", f32_round_to_i32(app->state.zoom * 100.0f)));
    }
    if (app->state.reduce_motion != app->saved.reduce_motion) {
        app_setting_write(app, APP_SETTING_REDUCE, app->state.reduce_motion ? S8("1") : S8("0"));
    }
    if (app->state.hide_questions != app->saved.hide_questions) {
        app_setting_write(app, APP_SETTING_QUESTIONS,
                          app->state.hide_questions ? S8("0") : S8("1"));
    }
    if (app->state.menu_collapsed != app->saved.menu_collapsed) {
        app_setting_write(app, APP_SETTING_MENU, app->state.menu_collapsed ? S8("1") : S8("0"));
    }
    if (app->state.skip_updates != app->saved.skip_updates) {
        app_setting_write(app, APP_SETTING_UPDATES, app->state.skip_updates ? S8("0") : S8("1"));
    }
    app->saved.theme = app->state.theme;
    app->saved.zoom = app->state.zoom;
    app->saved.reduce_motion = app->state.reduce_motion;
    app->saved.hide_questions = app->state.hide_questions;
    app->saved.menu_collapsed = app->state.menu_collapsed;
    app->saved.skip_updates = app->state.skip_updates;
}

// ---- Edital em memória ------------------------------------------------------------------------

// Completo na volta que acompanha (Db_Item.round): todas as folhas com ela.
static bool app_item_complete(const Db_Item *item) { return item->done_count == item->leaf_count; }

// Refaz as contagens do cargo inteiro (db_cargo_count, pelas voltas) e os assuntos completos de
// cada matéria.
static void app_cargo_recount(App *app)
{
    Db_Cargo *cargo = &app->cargo;
    db_cargo_count(cargo);
    for (u32 m = 0; m < cargo->materia_count; m++) {
        Db_Item *materia = &cargo->materias[m];
        u32 complete = 0;
        for (u32 i = 0; i < materia->child_count; i++) {
            complete += app_item_complete(&materia->children[i]) ? 1u : 0u;
        }
        app->materias[m].complete = complete;
    }
}

// Algum item com filhos da subárvore já foi aberto ou fechado.
static bool app_item_has_open_state(const Db_Item *item)
{
    if (item->child_count > 0 && item->open >= 0) {
        return true;
    }
    for (u32 i = 0; i < item->child_count; i++) {
        if (app_item_has_open_state(&item->children[i])) {
            return true;
        }
    }
    return false;
}

// O que a personalização diz de cada matéria (relido quando as configurações mudam; numa falha de
// leitura, fica como estava): a cor (aparencia.materia.cor, um nome da paleta; sem escolha, a da
// ordem na prova) e a meta de acerto (meta.acerto; sem ajuste, nenhuma).
static void app_materia_personalization(App *app)
{
    if (app->db == nullptr || !app->has_cargo) {
        return;
    }
    TempArena scratch = scratch_begin(nullptr, 0);
    Db_Personalization pers = {0};
    Str8 error = {0};
    if (!db_load_personalization(app->db, scratch.arena, &pers, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        scratch_end(scratch);
        return;
    }
    // Primeiro as escolhidas; depois as outras, cada uma com a cor da ordem ou, se ela já foi
    // dada, a próxima livre (até seis matérias, nenhuma repete; sem escolha, as de sempre).
    constexpr u32 all = (1u << APP_SUBJECT_COLOR_COUNT) - 1u;
    u32 used = 0;
    for (u32 m = 0; m < app->cargo.materia_count; m++) {
        Str8 key = app->materias[m].item->key;
        i64 goal = db_personalization_int(&pers, S8("meta.acerto"), key, 0);
        app->materias[m].accuracy_goal = goal >= 1 && goal <= 100 ? (u32) goal : 0u;
        Str8 name = db_personalization_text(&pers, S8("aparencia.materia.cor"), key);
        app->materias[m].color = UINT32_MAX;
        for (u32 c = 0; c < APP_SUBJECT_COLOR_COUNT; c++) {
            if (str8_equal(name, str8_cstr(APP_SUBJECT_COLOR_NAMES[c]))) {
                app->materias[m].color = c;
                used |= 1u << c;
            }
        }
    }
    for (u32 m = 0; m < app->cargo.materia_count; m++) {
        if (app->materias[m].color != UINT32_MAX) {
            continue;
        }
        u32 color = m % APP_SUBJECT_COLOR_COUNT;
        while (used != all && (used & (1u << color)) != 0) {
            color = (color + 1u) % APP_SUBJECT_COLOR_COUNT;
        }
        used |= 1u << color;
        app->materias[m].color = color;
    }
    scratch_end(scratch);
}

// Põe o cargo `cargo` (lido em cargo_arena) na memória: App.materias, as contagens e as barras.
static void app_cargo_install(App *app, const Db_Cargo *cargo)
{
    app->has_cargo = true;
    app->cargo = *cargo;
    u32 count = app->cargo.materia_count;
    app->materias = PUSH_ARRAY(app->cargo_arena, App_Materia, count + 1u);
    app->card_ids = PUSH_ARRAY(app->cargo_arena, UI_Id, count + 1u);
    for (u32 m = 0; m < count; m++) {
        Db_Item *item = &app->cargo.materias[m];
        app->materias[m] = (App_Materia) {
            .item = item,
            .icon = app_icon_for_name(app, item->icon),
            .color = m % APP_SUBJECT_COLOR_COUNT,
            .first_visit = !app_item_has_open_state(item),
        };
    }
    app_materia_personalization(app);
    app_cargo_recount(app);
    for (u32 m = 0; m < count; m++) {
        Db_Item *item = app->materias[m].item;
        app->materias[m].seen_bar = app_fraction(item->done_count, item->leaf_count);
    }
    app->seen_total_bar = app_fraction(app->cargo.done_count, app->cargo.leaf_count);
}

// Lê o cargo ativo. Sem banco, sem cargo ou em falha, o app segue sem edital (cargo_error diz o
// motivo, quando há, e as telas oferecem reler: a falha ficava como se o banco não tivesse aberto,
// mesmo depois de uma releitura boa). É o ponto de partida de app_db_poll: o que outro processo
// gravar depois desta leitura (data_version e o último id do diário).
static void app_cargo_load(App *app)
{
    if (app->db == nullptr) {
        return;
    }
    (void) db_changed_elsewhere(app->db);
    Str8 error = {0};
    app->journal_own = 0;
    if (!db_last_change_id(app->db, app->frame_arena, &app->journal_seen, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        app->journal_pending = true; // confere o diário de novo na primeira oportunidade
    }
    app->deliver_due = true; // os simulados cujo tempo acabou com o app fechado
    Db_Cargo cargo = {0};
    if (!db_load_cargo(app->db, app->cargo_arena, &cargo, &error)) {
        // A mensagem mora na própria cargo_arena (db.h): copiada antes de limpar.
        if (error.len > 0) {
            app->cargo_error = str8_copy(app->arena, error);
            LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        }
        arena_clear(app->cargo_arena);
        return;
    }
    app_cargo_install(app, &cargo);
}

// O pai de `item` na matéria `materia` (nullptr para os filhos diretos dela, os assuntos).
static Db_Item *app_item_parent_in(Db_Item *node, const Db_Item *item)
{
    for (u32 i = 0; i < node->child_count; i++) {
        Db_Item *child = &node->children[i];
        if (child == item) {
            return node;
        }
        Db_Item *found = app_item_parent_in(child, item);
        if (found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

static Db_Item *app_item_parent(App *app, i32 materia, const Db_Item *item)
{
    ASSERT(materia >= 0 && (u32) materia < app->cargo.materia_count);
    Db_Item *root = app->materias[materia].item;
    Db_Item *parent = app_item_parent_in(root, item);
    return parent == root ? nullptr : parent;
}

// ---- Mudanças de fora: o diário e o edital relido no lugar -------------------------------------
// docs/arquitetura.md, "App aberto". Cada domínio do diário (Db_Domain) tem uma geração em
// App.gens, que só cresce: uma gravação do app sobe a do domínio dela na hora (app_wrote), e uma
// de outro processo chega pelo diário (app_db_poll, db_changed_domains). Cada tela guarda a
// geração que viu de cada domínio dela (App.seen) e, no passo de dados, relê quando alguma ficou
// para trás. O edital é relido no lugar (app_cargo_reload) quando ele mudou ou o edital em estudo
// trocou.

// As telas do app (app_screens.c): o gancho `invalidate` delas.
static void app_screens_invalidate(App *app, const i32 *map, u32 old_count, bool switched);

// A chave `key` é o item `root` ou um item abaixo dele ("a/b" está em "a"; "a/bc" não).
static bool app_key_within(Str8 key, Str8 root)
{
    return str8_equal(key, root) ||
           (str8_starts_with(key, root) && key.len > root.len && key.data[root.len] == '/');
}

// O item de chave `key` da árvore em memória; nullptr se não está nela.
static Db_Item *app_item_by_key(App *app, Str8 key)
{
    for (u32 m = 0; app->has_cargo && m < app->cargo.materia_count; m++) {
        Db_Item *item = &app->cargo.materias[m];
        if (!app_key_within(key, item->key)) {
            continue;
        }
        while (!str8_equal(item->key, key)) {
            Db_Item *next = nullptr;
            for (u32 i = 0; i < item->child_count && next == nullptr; i++) {
                Db_Item *child = &item->children[i];
                if (app_key_within(key, child->key)) {
                    next = child;
                }
            }
            if (next == nullptr) {
                return nullptr;
            }
            item = next;
        }
        return item;
    }
    return nullptr;
}

// Devolve à árvore nova (`app->cargo`) o que só vive na sessão, item a item pela chave: o
// assunto-folha com descrição aberto (Db_Item.open de uma folha não vai ao banco).
static void app_items_keep_open(App *app, const Db_Item *old)
{
    if (old->child_count == 0) {
        Db_Item *now = old->open > 0 ? app_item_by_key(app, old->key) : nullptr;
        if (now != nullptr && now->child_count == 0) {
            now->open = old->open;
        }
        return;
    }
    for (u32 i = 0; i < old->child_count; i++) {
        app_items_keep_open(app, &old->children[i]);
    }
}

// Relê o edital no lugar: outro processo o mudou (uma reimportação, as marcações de um agente) ou
// o edital em estudo trocou. Ele vai para uma arena nova; App.materias é refeito, e o que o dono
// tinha aberto volta pela chave da matéria (o aberto em cada aba, o modo de edição, o foco da
// árvore, as barras vistas) e do item (os assuntos-folha abertos; os grupos abertos já vêm do
// banco). As telas passam os índices delas pelo mapa (velho → novo) e soltam o que apontava para a
// árvore velha (`invalidate`); só então a arena velha sai. Não relê com o popup de Materiais na
// tela (os tópicos dele são da árvore): espera ele sumir, até o fim da animação de saída, em que
// ele ainda é desenhado com o tópico escolhido. Uma falha deixa o edital que estava (o banco
// ocupado tenta de novo no próximo quadro; outra falha avisa).
static void app_cargo_reload(App *app)
{
    app->cargo_due = false;
    if (app->db == nullptr) {
        return;
    }
    if (app->mat.popup.modal.visible) {
        app->cargo_due = true;
        return;
    }
    Arena *fresh = arena_create(0);
    Db_Cargo cargo = {0};
    Str8 error = {0};
    bool loaded = db_load_cargo(app->db, fresh, &cargo, &error);
    if (!loaded && error.len > 0) {
        bool busy = db_last_failure(app->db) == DB_FAILURE_BUSY;
        Str8 copy = str8_copy(app->frame_arena, error);
        arena_destroy(fresh);
        LOG_WARN("%.*s", (int) copy.len, (const char *) copy.data);
        if (busy) {
            app->cargo_due = true;
            app->poll_at_us = app->time_us + APP_POLL_RETRY_US;
        } else if (!app->has_cargo) {
            app->cargo_error = str8_copy(app->arena, copy); // as telas dizem, com "Tentar de novo"
        } else {
            app_notice(app, copy);
        }
        return;
    }
    app->cargo_error = (Str8) {0}; // leu: a falha de antes passou
    Arena *old_arena = app->cargo_arena;
    bool had = app->has_cargo;
    u32 old_count = had ? app->cargo.materia_count : 0u;
    App_Materia *old = app->materias;
    bool switched = !had || !loaded || !str8_equal(app->cargo.key, cargo.key);
    app->cargo_arena = fresh;
    app->has_cargo = false;
    app->cargo = (Db_Cargo) {0};
    app->materias = nullptr;
    app->card_ids = nullptr;
    if (loaded) {
        app_cargo_install(app, &cargo);
    }
    // O mapa das matérias, pela chave; o que é da sessão volta para a matéria nova.
    i32 *map = PUSH_ARRAY(app->frame_arena, i32, old_count + 1u);
    for (u32 o = 0; o < old_count; o++) {
        map[o] = -1;
        for (u32 m = 0; app->has_cargo && m < app->cargo.materia_count && map[o] < 0; m++) {
            if (str8_equal(old[o].item->key, app->cargo.materias[m].key)) {
                map[o] = (i32) m;
            }
        }
        if (map[o] < 0) {
            continue;
        }
        App_Materia *now = &app->materias[map[o]];
        const App_Materia *was = &old[o];
        now->focus = was->focus != nullptr ? app_item_by_key(app, was->focus->key) : nullptr;
        now->seen_bar = was->seen_bar;
        now->first_visit = was->first_visit && now->first_visit;
        now->mat_focus = was->mat_focus;
        now->mat_focus_group = was->mat_focus_group;
        now->mat_focus_part = was->mat_focus_part;
        now->mat_seen_bar = was->mat_seen_bar;
        now->mat_open = was->mat_open;
        now->quest_open = was->quest_open;
        app_items_keep_open(app, was->item);
    }
    app_screens_invalidate(app, map, old_count, switched);
    arena_destroy(old_arena);
    app_wrote_all(app);
    app->deliver_due = app->deliver_due || switched;     // os simulados vencidos do outro edital
    app->assistant.due = app->assistant.due || switched; // a conversa do chat é a do edital
    LOG_INFO("edital relido no lugar: %.*s%s", (int) app->cargo.key.len,
             (const char *) app->cargo.key.data, switched ? " (outro edital)" : "");
}

// Troca o banco das telas (o tutorial: o exemplo em memória na apresentação; o de verdade de
// volta na configuração). O que o banco velho segurava na fila vai para ele antes; o diário passa
// a ser o do novo a partir de `seen` (< 0: do último id dele; voltando ao de verdade, o id de
// quando ele saiu, e o que outro processo gravou nesse meio tempo entra pela conferência). Tudo é
// relido como numa troca de edital (o edital, cada tela, a conversa, as notificações); as
// preferências ficam as da sessão.
static void app_db_swap(App *app, Db *db, i64 seen)
{
    app_writes_flush(app, APP_WRITES_SWAP_TRIES);
    app->db = db;
    app_writes_load_pending(
        app); // de volta ao de verdade: o que ficou dele (o exemplo não tem pasta)
    (void) db_changed_elsewhere(db);
    Str8 error = {0};
    app->journal_own = 0; // os ids do diário são de outro banco
    if (seen >= 0) {
        app->journal_seen = seen;
    } else if (!db_last_change_id(db, app->frame_arena, &app->journal_seen, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
    }
    app->journal_pending = true;
    app->has_cargo = false; // o edital relido é outro (app_cargo_reload: switched)
    app->cargo_due = true;
    app->crono_started = false; // o dia escolhido volta ao hoje do banco novo
    app->mat.queue_due = true;
    // As notificações do banco anterior saem da memória sem gravar nada (continuam ativas nele e
    // voltam com ele): os ids de dois bancos não se confundem.
    App_Notifs *notifs = &app->notifs;
    u32 kept = 0;
    for (u32 i = 0; i < notifs->count; i++) {
        if (notifs->items[i].id <= 0) {
            notifs->items[kept++] = notifs->items[i];
        }
    }
    notifs->count = kept;
    notifs->ended_count = 0;
    notifs->db_due = true;
    app->assistant.due = true;
    app_request_frame(app);
}

// O aviso de um agente ("avisar" no diário, depois do id `after`): o texto e o ícone do tipo.
// O aviso `text` de um agente (do "avisar" ou do "mostrar"), com o ícone do tipo `kind`.
static void app_agent_say(App *app, Str8 text, Str8 kind)
{
    // Uma linha só, sem caractere de controle, até APP_NOTICE_MAX_BYTES (sem cortar um caractere).
    u64 len = str8_clip(text, APP_NOTICE_MAX_BYTES).len;
    u8 *clean = PUSH_ARRAY(app->frame_arena, u8, len + 1u);
    for (u64 i = 0; i < len; i++) {
        clean[i] = text.data[i] < 0x20u || text.data[i] == 0x7Fu ? (u8) ' ' : text.data[i];
    }
    Str8 message = str8_trim(str8(clean, len));
    if (message.len == 0) {
        return;
    }
    App_IconId icon = str8_equal(kind, S8("sucesso"))  ? APP_ICON_CIRCLE_CHECK
                      : str8_equal(kind, S8("alerta")) ? APP_ICON_TRIANGLE_EXCLAMATION
                                                       : APP_ICON_CIRCLE_INFO;
    LOG_INFO("aviso do agente: %.*s", (int) message.len, (const char *) message.data);
    app_notice_icon(app, message, icon);
}

static void app_agent_notice(App *app, i64 after)
{
    Str8 text = {0};
    Str8 kind = {0};
    Str8 error = {0};
    if (!db_load_notice(app->db, app->frame_arena, after, &text, &kind, &error)) {
        if (error.len > 0) {
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        }
        return;
    }
    app_agent_say(app, text, kind);
}

// O último "mostrar" de um agente depois do id `after` (db_load_show): fica pendente até o fim do
// quadro (app_agent_show_apply); o aviso junto aparece já. Tela desconhecida ou alvo grande demais
// (a ferramenta não grava, mas o diário aceita linhas de fora): só o log.
static void app_agent_show_load(App *app, i64 after)
{
    Db_Show show = {0};
    Str8 error = {0};
    if (!db_load_show(app->db, app->frame_arena, after, &show, &error)) {
        if (error.len > 0) {
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        }
        return;
    }
    if (show.text.len > 0) {
        app_agent_say(app, show.text, show.kind);
    }
    App_Screen screen = APP_SCREEN_COUNT;
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        screen = str8_equal(show.screen, app_screen_slug((App_Screen) s)) ? (App_Screen) s : screen;
    }
    if (screen == APP_SCREEN_COUNT || show.target.len > sizeof(app->agent_show.target)) {
        LOG_WARN("mostrar: tela \"%.*s\" desconhecida ou alvo grande demais", (int) show.screen.len,
                 (const char *) show.screen.data);
        return;
    }
    app->agent_show.pending = true;
    app->agent_show.screen = screen;
    app->agent_show.what = str8_equal(show.step, S8("resultado"))  ? APP_SIMULADO_RESULTADO
                           : str8_equal(show.step, S8("correcao")) ? APP_SIMULADO_CORRECAO
                                                                   : APP_SIMULADO_CARTAO;
    if (show.target.len > 0) {
        memcpy(app->agent_show.target, show.target.data, show.target.len);
    }
    app->agent_show.target_len = (u16) show.target.len;
    LOG_INFO("o agente pediu para mostrar %.*s %.*s", (int) show.screen.len,
             (const char *) show.screen.data, (int) show.target.len,
             (const char *) show.target.data);
}

// O edital em estudo do banco é outro que o da memória (o dono trocou noutro app, ou um agente)?
static bool app_cargo_switched(App *app)
{
    Str8 active = {0};
    Str8 error = {0};
    if (!db_get_setting(app->db, app->frame_arena, S8("cargo_ativo"), &active, &error) &&
        error.len > 0) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        return false;
    }
    return app->has_cargo ? !str8_equal(active, app->cargo.key) : active.len > 0;
}

// Outro processo gravou? Barata (um PRAGMA quando nada mudou): roda quando o vigia do -wal acorda
// o app, na conferência periódica (sem vigia), no foco, na troca de tela e de novo depois de uma
// falha; nunca durante a construção. Com mudança, lê só os domínios que mudaram desde o último id
// visto (db_changed_domains), sobe a geração deles, mostra o aviso de um agente e marca o edital
// para ser relido quando ele mudou ou o edital em estudo trocou.
static void app_db_poll(App *app)
{
    app->poll_due = false;
    if (app->db == nullptr) {
        return;
    }
    // A conferência barata é o PRAGMA data_version. Por redundância, no máximo a cada
    // APP_POLL_PERIOD_US (o vigia, o foco, a troca de tela), o banco mesmo: o edital em estudo
    // trocado por fora (o primeiro que um agente importa) e uma gravação de agente no diário depois
    // do último id visto. Um aviso perdido nunca deixa a tela velha até reabrir o app.
    bool deep = app->time_us >= app->poll_deep_at_us;
    if (deep) {
        app->poll_deep_at_us = app->time_us + APP_POLL_PERIOD_US;
        if (!app->cargo_due && app->cargo_error.len == 0 && app_cargo_switched(app)) {
            app->cargo_due = true;
        }
    }
    bool agent = false;
    if (!db_changed_elsewhere(app->db) && !app->journal_pending) {
        if (!deep) {
            return;
        }
        Str8 error = {0};
        if (!db_agent_changed_since(app->db, app->frame_arena, app->journal_seen, &agent, &error)) {
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        }
        if (!agent) {
            return;
        }
        LOG_INFO("gravação de agente achada pelo diário, sem o aviso do banco");
    }
    u32 domains = 0;
    i64 last = 0;
    Str8 error = {0};
    if (!db_changed_domains(app->db, app->frame_arena, app->journal_seen, &domains, &last,
                            &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        app->journal_pending = true;
        app->poll_at_us = app->time_us + APP_POLL_RETRY_US;
        return;
    }
    app->journal_pending = false;
    app->assistant.peek_due = true; // os eventos de um pedido não entram no diário
    i64 after = app->journal_seen;
    app->journal_seen = last;
    for (u32 d = 0; d < DB_DOMAIN_COUNT; d++) {
        if ((domains & (1u << d)) != 0) {
            app->gens[d]++;
        }
    }
    if ((domains & (1u << DB_DOMAIN_MATERIAL)) != 0) {
        app->mat.queue_due = true; // vídeos novos de um arquivo importado entram na fila do cache
    }
    if ((domains & (1u << DB_DOMAIN_CONFIGURACAO)) != 0) {
        app->assistant.due = true; // o registro do agente ou um pedido mudou
        app_agent_notice(app, after);
        app_agent_show_load(app, after);
        app->notifs.db_due = true; // uma notificação nova ou mudada (o passo seguinte relê)
        app_request_frame(app);
        app->settings_due = true;
        app_materia_personalization(app); // a cor ou a meta de uma matéria, pelo agente
        app->cargo_due = app->cargo_due || app_cargo_switched(app);
    }
    if ((domains & (1u << DB_DOMAIN_EDITAL)) != 0) {
        app->cargo_due = true;
    }
}

// Os simulados abertos cujo tempo acabou com o app fechado (ou noutro edital em estudo) são
// entregues no limite deles (db_simulado_deliver_overdue, pelo ator "app"), com um aviso. O banco
// ocupado tenta de novo daqui a pouco.
static void app_deliver_overdue(App *app)
{
    u32 delivered = 0;
    Str8 error = {0};
    Str8 now = app_datetime_format_iso(app->frame_arena, app->local);
    bool ok = db_simulado_deliver_overdue(app->db, app->frame_arena, now, &delivered, &error);
    if (!ok && db_last_failure(app->db) == DB_FAILURE_BUSY) {
        app->poll_at_us = app->time_us + APP_POLL_RETRY_US; // o despertar do passo de dados
        return;
    }
    app->deliver_due = false;
    if (!ok) {
        app_notice(app, error);
    }
    if (delivered > 0) {
        app_wrote(app, DB_DOMAIN_SIMULADO, -1);
        app_notice_icon(app,
                        delivered == 1
                            ? S8("O tempo de um simulado acabou com o app fechado: ele foi "
                                 "entregue.")
                            : str8_fmt(app->frame_arena,
                                       "O tempo de %u simulados acabou com o app fechado: eles "
                                       "foram entregues.",
                                       delivered),
                        APP_ICON_CIRCLE_INFO);
    }
}

// O passo de dados do app, fora da construção do quadro: confere o banco (quando o vigia acordou,
// no foco, numa tela nova, na conferência periódica sem vigia e de novo depois de uma falha),
// refaz a fila das gravações e relê o edital quando ele mudou.
static void app_data_step(App *app, bool visible)
{
    if (app->db == nullptr) {
        return;
    }
    bool periodic = !app->db_watched && visible;
    if (app->time_us >= app->poll_at_us && (periodic || app->journal_pending)) {
        app->poll_due = true;
    }
    if (app->poll_due) {
        app_db_poll(app);
        if (app->poll_at_us <= app->time_us) {
            app->poll_at_us = app->time_us + APP_POLL_PERIOD_US;
        }
    }
    app_writes_run(app, false);
    if (app->settings_due && app->writes.count == 0) {
        app->settings_due = false;
        app_settings_refresh(app);
    }
    if (app->cargo_due) {
        app_cargo_reload(app);
    }
    if (app->deliver_due && app->local_valid) {
        app_deliver_overdue(app);
    }
}

// Os despertares do passo de dados: a próxima tentativa da fila e, sem vigia, a conferência
// periódica com a janela visível.
static void app_data_schedule(App *app)
{
    if (app->db == nullptr) {
        return;
    }
    if (app->writes.count > 0) {
        app_wake_at(app, app->writes.retry_at_us);
    }
    bool visible = app->width > 0 && app->height > 0;
    bool reload = app->cargo_due && !app->mat.popup.modal.visible; // o popup saindo anima sozinho
    bool deliver = app->deliver_due && app->local_valid;           // sem relógio, nada a entregar
    if (app->journal_pending || reload || deliver || (!app->db_watched && visible)) {
        app_wake_at(app, app->poll_at_us);
    }
}

// ---- Mudanças ---------------------------------------------------------------------------------

// Abre ou fecha um item com filhos e lembra no banco (falha: a tela muda mesmo assim, e o aviso
// diz que não ficou guardado).
static void app_set_open(App *app, Db_Item *item, bool open)
{
    ASSERT(item->child_count > 0);
    item->open = open ? 1 : 0;
    Str8 error = {0};
    App_Write write = {
        .kind = APP_WRITE_OPEN, .domain = DB_DOMAIN_COUNT, .text = {item->key}, .flag = open};
    if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
        app_notice_write_failure(app, error);
    }
}

static bool app_item_is_open(const Db_Item *item)
{
    return item->child_count > 0 && item->open > 0;
}

// Primeira visita a uma matéria: abre o primeiro assunto com subitens pendentes.
static void app_materia_first_visit(App *app, i32 materia)
{
    App_Materia *m = &app->materias[materia];
    if (!m->first_visit) {
        return;
    }
    m->first_visit = false;
    for (u32 i = 0; i < m->item->child_count; i++) {
        Db_Item *group = &m->item->children[i];
        if (group->child_count > 0 && !app_item_complete(group)) {
            app_set_open(app, group, true);
            return;
        }
    }
}

// A matéria `index` aberta na lista do Edital: várias ao mesmo tempo, cada uma lembrada no banco
// como os assuntos (abertura).
static bool app_materia_open(const App *app, i32 index)
{
    return app_item_is_open(app->materias[index].item);
}

// Abre ou fecha a matéria `index` no Edital. Abrir relê as revisões e as questões e, na primeira
// visita, abre o primeiro assunto pendente.
static void app_set_materia_open(App *app, i32 index, bool open)
{
    App_Materia *m = &app->materias[index];
    if (m->item->child_count == 0 || app_materia_open(app, index) == open) {
        return;
    }
    app_set_open(app, m->item, open);
    if (open) {
        app_materia_first_visit(app, index);
        app->study_stale = true;
    }
}

// ---- Cronograma --------------------------------------------------------------------------------

// A segunda-feira da semana de `day` (dias desde 1970-01-01).
static i64 app_week_of(i64 day) { return day - (i64) ((app_date_from_days(day).weekday + 6) % 7); }

// Dia (dias desde 1970-01-01) de uma data "AAAA-MM-DD" do banco; -1 se ela não é uma data.
static i64 app_day_of(Str8 date)
{
    App_DateTime parsed = {0};
    return app_date_parse_iso(date, &parsed) ? app_date_days(parsed) : -1;
}

// O dia `day` na semana carregada; nullptr fora dela (ou sem semana).
static Db_CronoDay *app_crono_day(App *app, i64 day)
{
    i64 index = day - app->crono_week;
    if (!app->crono_loaded || app->crono_error.len > 0 || index < 0 ||
        index >= (i64) app->crono.day_count) {
        return nullptr;
    }
    return &app->crono.days[index];
}

// Lê a semana que começa em `week` (segunda-feira) e o foco gravado em cada dia dela, numa arena
// zerada. Em falha, crono_error diz o motivo (a tela o mostra). Nunca durante o quadro de outra
// tela: só quando o Cronograma é construído e precisa.
static void app_crono_load(App *app, i64 week)
{
    arena_clear(app->crono_arena);
    app->crono = (Db_Crono) {0};
    app->crono_eve = (Db_Crono) {0};
    app->crono_links = (Db_CronoLinks) {0};
    app->crono_error = (Str8) {0};
    app->crono_week = week;
    app->crono_loaded = true;
    app->crono_row_count = 0; // a tabela de linhas apontava para a semana anterior
    for (u32 i = 0; i < ARRAY_COUNT(app->crono_study); i++) {
        app->crono_study[i] = 0;
    }
    if (app->db == nullptr) {
        return;
    }
    Arena *arena = app->crono_arena;
    Str8 first = app_date_format_iso(arena, app_date_from_days(week));
    Str8 error = {0};
    if (!db_load_crono(app->db, arena, first, ARRAY_COUNT(app->crono_study), &app->crono, &error)) {
        app->crono_error = error.len > 0 ? error : S8("erro ao ler o cronograma do banco");
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        return;
    }
    // Os materiais e a bateria de cada bloco, na mesma carga: o corpo aberto e a linha de apoio.
    if (!db_load_crono_links(app->db, arena, first, ARRAY_COUNT(app->crono_study),
                             &app->crono_links, &error)) {
        app->crono_error = error.len > 0 ? error : S8("erro ao ler os materiais dos blocos");
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        return;
    }
    if (week == app->today + 1) {
        Str8 today = app_date_format_iso(arena, app_date_from_days(app->today));
        if (!db_load_crono(app->db, arena, today, 1, &app->crono_eve, &error)) {
            app->crono_eve = (Db_Crono) {0}; // sem ele, o "Antecipar o dia" não aparece
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        }
    }
    TempArena scratch = scratch_begin(&arena, 1);
    if (!db_study_seconds_on(app->db, scratch.arena, first, ARRAY_COUNT(app->crono_study),
                             app->crono_study, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data); // os dias ficam em 0
    }
    scratch_end(scratch);
}

// Os materiais e a bateria do bloco (date, key) na semana carregada; nullptr se ele não cita
// nenhum.
static Db_CronoBlockLinks *app_crono_links(App *app, Str8 date, Str8 key)
{
    for (u32 i = 0; app->crono_loaded && i < app->crono_links.count; i++) {
        Db_CronoBlockLinks *links = &app->crono_links.blocks[i];
        if (str8_equal(links->date, date) && str8_equal(links->block, key)) {
            return links;
        }
    }
    return nullptr;
}

// ---- O estudo por item do edital (as colunas de revisão e questões da matéria) -----------------

// Lê as revisões e as questões de cada item do cargo ativo no passo de dados do Edital: na primeira
// vez, quando uma matéria abre (study_stale) e quando as revisões ou as questões mudaram. A leitura
// entra na arena de reserva e só troca de lugar com a que vale se der certo: numa falha, a última
// leitura boa fica (as colunas zeravam, como se não houvesse estudo), e as colunas dizem que o
// desempenho não foi lido, com "Tentar de novo" (o motivo vai ao log).
static void app_study_load(App *app)
{
    app->study_stale = false;
    app->study_loaded = true;
    app->study_loads++;
    app->study_failed = false;
    if (app->db == nullptr || !app->has_cargo) {
        arena_clear(app->study_arena);
        app->study = (Db_ItemStudyList) {0};
        app->study_good = false;
        return;
    }
    arena_clear(app->study_spare);
    Db_ItemStudyList fresh = {0};
    Str8 error = {0};
    // A leitura vale para o edital e o banco de agora: a boa de outro edital (ou de outro banco,
    // com as mesmas chaves) não fica no lugar de uma que falhou.
    u64 ctx = hash_str8(app->cargo.key, (u64) (uintptr_t) app->db);
    if (!db_load_item_study(app->db, app->study_spare, &fresh, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        app->study_failed = true;
        if (app->study_ctx != ctx) {
            arena_clear(app->study_arena);
            app->study = (Db_ItemStudyList) {0};
            app->study_good = false;
        }
        return;
    }
    app->study_ctx = ctx;
    Arena *used = app->study_arena;
    app->study_arena = app->study_spare;
    app->study_spare = used;
    app->study = fresh;
    app->study_good = true;
}

// O estudo do item de chave completa `key`; nullptr se ele não tem nota, revisão nem questão.
static const Db_ItemStudy *app_study_of(const App *app, Str8 key)
{
    u32 low = 0;
    u32 high = app->study.count;
    while (low < high) {
        u32 mid = low + (high - low) / 2u;
        Str8 at = app->study.items[mid].item;
        int order = memcmp(at.data, key.data, MIN(at.len, key.len));
        if (order == 0) {
            order = at.len < key.len ? -1 : (at.len > key.len ? 1 : 0);
        }
        if (order == 0) {
            return &app->study.items[mid];
        }
        if (order < 0) {
            low = mid + 1u;
        } else {
            high = mid;
        }
    }
    return nullptr;
}

// O relógio local é usado no instante de cada escrita: sem ele, nada é gravado.
static bool app_crono_can_write(App *app)
{
    if (app->db == nullptr) {
        return false;
    }
    if (!app->local_valid) {
        app_notice(app, S8("A data do sistema é inválida: o progresso não foi salvo."));
        return false;
    }
    return true;
}

// Marca ou desmarca o material `index` do bloco como estudado (a mesma escrita da aba Materiais,
// db_set_material_studied), no banco e na semana em memória. Em falha nada muda e o aviso aparece.
// A geração dos materiais sobe: a aba Materiais e o tempo de estudo do dia e dos blocos (o mesmo
// material pode estar em mais de um), na semana relida no quadro seguinte, mostram a gravação.
static void app_crono_set_material_studied(App *app, Db_CronoBlockLinks *links, u32 index,
                                           bool studied)
{
    Db_Material *m = &links->materials[index];
    if ((m->studied_at.len > 0) == studied || !app_crono_can_write(app)) {
        return;
    }
    Str8 at = studied ? app_datetime_format_iso(app->crono_arena, app->local) : (Str8) {0};
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_MATERIAL_STUDIED,
                       .domain = DB_DOMAIN_MATERIAL,
                       .text = {m->key, at},
                       .flag = studied};
    App_WriteResult result = app_write(app, &write, &error);
    if (result != APP_WRITE_OK) {
        if (result == APP_WRITE_FAILED) {
            app_notice(app, error);
        }
        return;
    }
    m->studied_at = at;
    links->studied_count = (u32) ((i32) links->studied_count + (studied ? 1 : -1));
    links->studied_seconds += (studied ? 1 : -1) * (i64) m->seconds;
    app_wrote(app, DB_DOMAIN_MATERIAL, -1); // o Cronograma também relê: o tempo do dia
}

// Grava quanto foi feito do objetivo `index` do bloco (db_set_crono_task: a caixa, 1 ou 0; o
// contador, de 0 a 9999), no banco e na semana em memória. O do agente só ele conclui: o app não o
// grava. Em falha nada muda e o aviso aparece. Os objetivos contam na conclusão do bloco (migração
// 50): o andamento e o selo chegam na semana relida no quadro seguinte.
static void app_crono_set_task(App *app, Str8 date, Db_CronoBlock *block, u32 index, i32 amount)
{
    ASSERT(index < block->task_count);
    Db_CronoTask *task = &block->tasks[index];
    if (task->agent || amount < 0 || amount > 9999 || task->amount == amount ||
        !app_crono_can_write(app)) {
        return;
    }
    Str8 at = amount > 0 ? app_datetime_format_iso(app->crono_arena, app->local) : (Str8) {0};
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_CRONO_TASK,
                       .domain = DB_DOMAIN_CRONOGRAMA,
                       .text = {date, block->key, task->key, at},
                       .number = amount};
    App_WriteResult result = app_write(app, &write, &error);
    if (result != APP_WRITE_OK) {
        if (result == APP_WRITE_FAILED) {
            app_notice(app, error);
        }
        return;
    }
    task->amount = amount;
    task->updated_at = at;
    app_wrote(app, DB_DOMAIN_CRONOGRAMA, -1);
}
