// simulados_dados.c — Simulados: o relógio da prova, a lista, a sessão aberta (iniciar, responder,
// marcar, entregar), o resultado e a correção, tudo pelas funções db_simulado_* (a prova grava a
// cada resposta: fechar o app não perde nada). A prova conta pelo relógio do calendário local, não
// por quadros: parada em outra aba ou com o app fechado, o limite continua valendo, e o app acorda
// uma vez por segundo só enquanto a prova está em vista (simulados_schedule).

// shortcut: o relógio da prova é o do calendário local; se o dono mudar a hora do sistema durante a
// prova, o tempo restante muda junto, resolver (relógio monotônico mais o limite do banco) quando
// isso virar problema.

// ---- Relógio -----------------------------------------------------------------------------------

static i64 sim_wall_seconds(App_DateTime date)
{
    return app_date_days(date) * 86400 + (i64) date.hour * 3600 + (i64) date.minute * 60 +
           date.second;
}

// "AAAA-MM-DD HH:MM:SS" (hora local do banco) em segundos do calendário local; false se inválido.
static bool sim_parse_datetime(Str8 text, i64 *out)
{
    App_DateTime date = {0};
    if (text.len != 19 || text.data[10] != ' ' || text.data[13] != ':' || text.data[16] != ':' ||
        !app_date_parse_iso(str8_prefix(text, 10), &date)) {
        return false;
    }
    i32 parts[3] = {0};
    const u64 begins[3] = {11, 14, 17};
    for (u32 p = 0; p < 3; p++) {
        for (u64 i = begins[p]; i < begins[p] + 2; i++) {
            u8 c = text.data[i];
            if (c < '0' || c > '9') {
                return false;
            }
            parts[p] = parts[p] * 10 + (i32) (c - '0');
        }
    }
    if (parts[0] > 23 || parts[1] > 59 || parts[2] > 59) {
        return false;
    }
    date.hour = parts[0];
    date.minute = parts[1];
    date.second = parts[2];
    *out = sim_wall_seconds(date);
    return true;
}

static Str8 sim_now_text(const App *app)
{
    return app_datetime_format_iso(app->frame_arena, app->local);
}

// Segundos que faltam na prova aberta (0 = o tempo acabou); sem relógio válido, o limite não vale.
static i64 sim_remaining(const App *app)
{
    const App_Sim *s = &app->sim;
    if (!s->has_prova || !app->local_valid) {
        return INT64_MAX;
    }
    // Pausada, o que falta fica parado no instante da pausa.
    return MAX(0, s->deadline_s - (s->paused_s > 0 ? s->paused_s : sim_wall_seconds(app->local)));
}

// "2:14:36" como "02:14:36".
static Str8 sim_clock_text(Arena *arena, i64 seconds)
{
    seconds = MAX(0, seconds);
    return str8_fmt(arena, "%02lld:%02lld:%02lld", (long long) (seconds / 3600),
                    (long long) (seconds / 60 % 60), (long long) (seconds % 60));
}

// "3 h 30 min", "45 min", "1 h": a duração prevista, no formato do app (era "3h30" aqui e "3 h 28
// min" no cartão).
static Str8 sim_duration_text(Arena *arena, i64 minutes)
{
    return app_format_minutes(arena, minutes);
}

// "2 h 10 min" para segundos (o tempo que resta, o gasto numa questão): arredonda para o minuto;
// abaixo de 1 min, "45 s".
static Str8 sim_used_text(Arena *arena, i64 seconds)
{
    if (seconds < 60) {
        return str8_fmt(arena, "%lld s", (long long) seconds);
    }
    return sim_duration_text(arena, (seconds + 30) / 60);
}

// "6,85".
static Str8 sim_points_text(Arena *arena, i64 cents)
{
    return app_format_cents(arena, cents, false);
}

// A meta do dono nos simulados: preferência por cargo (db_load_simulado_goal), em centésimos de
// uma prova de 0 a 10 (950 = 9,50, a padrão); vale a mesma fração da nota máxima de cada simulado.
// `goal_cents` 0 (a lista ainda não carregou) é a padrão.
static constexpr i32 SIM_GOAL_DEFAULT = 950;
static constexpr i32 SIM_GOAL_STEP = 10; // o passo do ajuste na tela: 0,10

static i32 sim_goal_of(const App_Sim *s)
{
    return s->goal_cents > 0 ? s->goal_cents : SIM_GOAL_DEFAULT;
}

static i32 sim_goal_cents(i32 max_cents, i32 goal) { return (i32) ((i64) max_cents * goal / 1000); }

static bool sim_goal_reached(const Db_SimuladoRun *run, i32 goal)
{
    return run->max_cents > 0 && run->score_cents >= sim_goal_cents(run->max_cents, goal);
}

// A cor da nota diante da meta: verde na meta ou acima; abaixo, contínua do vermelho (até a metade
// da meta) ao amarelo (encostando nela). A nota parcial (uma discursiva esperando a correção) ainda
// não se compara com a meta: neutra.
static Color sim_goal_color(const App_Theme *theme, const Db_SimuladoRun *run, i32 goal)
{
    if (run->essays_waiting > 0) {
        return theme->text;
    }
    if (sim_goal_reached(run, goal)) {
        return theme->accent;
    }
    i32 target = sim_goal_cents(run->max_cents, goal);
    f32 near = target > 0 ? (f32) run->score_cents / (f32) target : 0.0f;
    return color_mix(theme->danger, theme->warn, (near - 0.5f) / 0.5f);
}

// ---- Respostas ---------------------------------------------------------------------------------

// As opções de uma questão: múltipla escolha tem as suas alternativas; certo/errado, duas.
static u32 sim_option_count(const Db_Question *q)
{
    return str8_equal(q->format, S8("certo_errado")) ? 2u : q->alternative_count;
}

static Str8 sim_option_answer(const Db_Question *q, u32 option)
{
    static const u8 letters[] = "ABCDE";
    static const u8 certo[] = "certo";
    static const u8 errado[] = "errado";
    if (str8_equal(q->format, S8("certo_errado"))) {
        return option == 0 ? str8(certo, 5) : str8(errado, 6);
    }
    ASSERT(option < sizeof(letters) - 1u);
    return str8(&letters[option], 1);
}

// O rótulo da opção na tela: "A".."E", "C" (certo) e "E" (errado).
static Str8 sim_option_label(const Db_Question *q, u32 option)
{
    static const u8 letters[] = "ABCDE";
    static const u8 ce[] = "CE";
    if (str8_equal(q->format, S8("certo_errado"))) {
        return str8(&ce[option], 1);
    }
    return str8(&letters[option], 1);
}

static Str8 sim_option_text(const Db_Question *q, u32 option)
{
    if (str8_equal(q->format, S8("certo_errado"))) {
        return option == 0 ? S8("Certo") : S8("Errado");
    }
    return q->alternatives[option].text;
}

// A explicação da opção (só na correção); vazia no certo/errado.
static Str8 sim_option_explanation(const Db_Question *q, u32 option)
{
    return str8_equal(q->format, S8("certo_errado")) ? (Str8) {0}
                                                     : q->alternatives[option].explanation;
}

// O índice da opção marcada em `answer`; -1 = em branco.
static i32 sim_option_of(const Db_Question *q, Str8 answer)
{
    for (u32 i = 0; answer.len > 0 && i < sim_option_count(q); i++) {
        if (str8_equal(sim_option_answer(q, i), answer)) {
            return (i32) i;
        }
    }
    return -1;
}

// ---- Documentos --------------------------------------------------------------------------------

static void sim_docs_close(App *app)
{
    App_Sim *s = &app->sim;
    for (u32 i = 0; i < s->item_doc_count; i++) {
        app_doc_close(s->item_docs[i]);
    }
    s->item_docs = nullptr; // a memória é da run_arena ou da view_arena: quem as zera fecha antes
    s->item_doc_count = 0;
    s->docs_view = -1;
}

// A sessão da vista: a prova aberta ou a corrigida (resultado e revisão).
static const Db_SimuladoSession *sim_session(const App_Sim *s)
{
    return s->view == APP_SIM_PROVA ? &s->prova : &s->review;
}

static const Db_SimuladoItem *sim_item(const App_Sim *s)
{
    const Db_SimuladoSession *session = sim_session(s);
    return s->current < session->item_count ? &session->items[s->current] : nullptr;
}

// Abre os documentos (texto-base, enunciado, explicação) de uma questão; `prefix` separa os da
// prova dos da correção. `out` recebe APP_SIM_DOC_COUNT ponteiros (vazios quando a parte não
// existe).
static void sim_docs_open_item(App *app, const Db_Question *q, const char *prefix, bool review,
                               App_Doc **out)
{
    Str8 parts[APP_SIM_DOC_COUNT] = {q->text_markdown, q->statement, q->explanation};
    const char *names[APP_SIM_DOC_COUNT] = {"texto", "enunciado", "explicacao"};
    for (u32 i = 0; i < APP_SIM_DOC_COUNT; i++) {
        out[i] = nullptr;
        if (parts[i].len == 0 || (i == APP_SIM_DOC_EXPLANATION && !review)) {
            continue;
        }
        Str8 key = str8_fmt(app->frame_arena, "sim/%s/%.*s/%s", prefix, (int) q->key.len,
                            (const char *) q->key.data, names[i]);
        // As imagens: as do texto-base no texto; as da questão no enunciado e na explicação.
        bool text = i == APP_SIM_DOC_TEXT;
        out[i] = app_doc_open(app, key, parts[i], text ? q->text_images : q->images,
                              text ? q->text_image_count : q->image_count,
                              APP_DOC_SANS); // como em Questões
    }
}

// Abre os documentos que a vista precisa, se ainda não estão: os de todas as questões (a prova e a
// revisão são uma página só: `item_docs`, 3 por questão), sem a explicação na prova.
static void sim_docs_sync(App *app)
{
    App_Sim *s = &app->sim;
    if (s->docs_view == (i32) s->view && s->item_docs != nullptr) {
        return;
    }
    sim_docs_close(app);
    bool review = s->view != APP_SIM_PROVA;
    const Db_SimuladoSession *session = sim_session(s);
    u32 count = session->item_count * APP_SIM_DOC_COUNT;
    s->item_docs = PUSH_ARRAY(review ? s->view_arena : s->run_arena, App_Doc *, count + 1u);
    s->item_doc_count = count;
    for (u32 i = 0; i < session->item_count; i++) {
        sim_docs_open_item(app, &session->items[i].question, review ? "correcao" : "prova", review,
                           &s->item_docs[(u64) i * APP_SIM_DOC_COUNT]);
    }
    s->docs_view = (i32) s->view;
}

// ---- Vistas ------------------------------------------------------------------------------------

static void sim_ensure_arenas(App_Sim *s)
{
    if (s->arena == nullptr) {
        s->arena = arena_create(0);
        s->keep_arena = arena_create(0);
        s->run_arena = arena_create(0);
        s->view_arena = arena_create(0);
        s->docs_view = -1;
    }
}

static void simulados_destroy(App *app)
{
    App_Sim *s = &app->sim;
    sim_docs_close(app);
    arena_destroy(s->view_arena);
    arena_destroy(s->run_arena);
    arena_destroy(s->arena);
    arena_destroy(s->keep_arena);
    *s = (App_Sim) {0};
}

static void sim_set_view(App *app, App_SimView view)
{
    App_Sim *s = &app->sim;
    sim_docs_close(app);
    s->view = view;
    s->confirm = false;
    s->focus_keep = false;
    s->scroll_item = -1;
    s->scroll_gabarito = false;
    s->scroll_review = view == APP_SIM_REVIEW;
    s->scroll_final = false;
    s->text_return = 0;
    if (view == APP_SIM_LIST) {
        s->current = 0;
    }
    if (app->content_id != 0) {
        ui_scroll_to(app->ui, app->content_id, 0.0f, ui_motion(0));
    }
    app_request_frame(app);
}

// ---- Lista -------------------------------------------------------------------------------------

// Lê a sessão aberta `id` do banco (retomar depois de fechar o app, ou ao abrir a aba).
static bool sim_resume(App *app, i64 id)
{
    App_Sim *s = &app->sim;
    if (s->docs_view == APP_SIM_PROVA) {
        sim_docs_close(app); // os documentos da prova moram na run_arena
    }
    arena_clear(s->run_arena);
    s->prova = (Db_SimuladoSession) {0};
    s->has_prova = false;
    Str8 error = {0};
    if (!db_load_simulado_session(app->db, s->run_arena, id, &s->prova, &error)) {
        app_notice_write_failure(app, error);
        return false;
    }
    i64 deadline = 0;
    i64 paused = 0;
    if (!sim_parse_datetime(s->prova.deadline, &deadline) ||
        (s->prova.paused_at.len > 0 && !sim_parse_datetime(s->prova.paused_at, &paused))) {
        app_notice(app, S8("O limite de tempo deste simulado está inválido."));
        return false;
    }
    s->deadline_s = deadline;
    s->paused_s = paused;
    s->has_prova = true;
    return true;
}

// O resultado do realizado aberto na lista ("s:<sessão>"), lido uma vez depois de abrir o cartão
// ou de recarregar a lista.
static void sim_card_load(App *app)
{
    App_Sim *s = &app->sim;
    Str8 card = str8(s->open_card, s->open_card_len);
    i64 session = 0;
    if (s->card_loaded || app->db == nullptr || !str8_starts_with(card, S8("s:")) ||
        !str8_to_i64(str8_skip(card, 2), &session)) {
        return;
    }
    Str8 error = {0};
    s->card_result = (Db_SimuladoResult) {0};
    s->card_error = (Str8) {0};
    if (!db_load_simulado_result(app->db, s->arena, session, &s->card_result, &error)) {
        // Falhar não é não ter: o corpo do cartão diz e oferece tentar de novo, em vez de uma
        // tabela vazia.
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        s->card_result = (Db_SimuladoResult) {0};
        s->card_error = str8_copy(s->arena, error.len > 0 ? error : S8("erro ao ler o resultado"));
    }
    s->card_loaded = true;
}

// O passo de dados: a lista, ao entrar na aba, depois de gravar (`dirty`) e quando um simulado
// ou uma questão mudou (`stale`: um agente importou simulados). Uma sessão aberta no banco (o app
// foi fechado no meio da prova) volta para a memória, para o tempo contar e a entrega pelo tempo
// acontecer mesmo sem a pessoa voltar à aba.
static void simulados_load_list(App *app)
{
    App_Sim *s = &app->sim;
    arena_clear(s->arena);
    s->list = (Db_SimuladoList) {0};
    s->card_loaded = false; // o resultado do cartão aberto estava nesta arena
    s->card_error = (Str8) {0};
    s->error = (Str8) {0};
    s->loaded = true;
    s->dirty = false;
    if (app->db == nullptr || !app->has_cargo) {
        return;
    }
    Str8 error = {0};
    if (!db_load_simulados(app->db, s->arena, &s->list, &error)) {
        s->list = (Db_SimuladoList) {0};
        s->error = error;
        return;
    }
    Db_SimuladoGoal goal = {0};
    s->goal_failed = !db_load_simulado_goal(app->db, s->arena, &goal, &error);
    if (s->goal_failed) {
        // A meta e o mínimo de antes (talvez de outro cargo) não ficam na tela como se valessem.
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        s->goal_cents = 0;
        s->min_cents = -1;
    } else {
        s->goal_cents = goal.goal_cents;
        s->min_cents = goal.min_cents;
    }
    for (u32 i = 0; i < s->list.upcoming_count && !s->has_prova; i++) {
        if (s->list.upcoming[i].open_session != 0) {
            (void) sim_resume(app, s->list.upcoming[i].open_session);
        }
    }
}

static Str8 sim_note_of(App *app, Str8 simulado, Str8 title, Arena *arena);

// O resultado aberto relido no lugar, quando outro processo gravou (uma correção de discursiva
// chegou: a nota parcial vira a final): numa arena nova, que só troca a da página se a leitura der
// certo; a rolagem fica. Em falha, a página continua com o de antes.
static void sim_result_refresh(App *app)
{
    App_Sim *s = &app->sim;
    if (!s->has_result || app->db == nullptr) {
        return;
    }
    i64 session = s->result.run.session;
    Arena *fresh = arena_create(0);
    Db_SimuladoResult result = {0};
    Db_SimuladoSession review = {0};
    Str8 error = {0};
    if (!db_load_simulado_result(app->db, fresh, session, &result, &error) ||
        !db_load_simulado_review(app->db, fresh, session, &review, &error)) {
        LOG_ERROR("o resultado do simulado não foi relido: %.*s", (int) error.len,
                  (const char *) error.data);
        arena_destroy(fresh);
        return;
    }
    sim_docs_close(app); // os documentos da correção moram na arena que sai
    arena_destroy(s->view_arena);
    s->view_arena = fresh;
    s->result = result;
    s->review = review;
    s->duration_minutes = review.duration_minutes;
    s->note_key = sim_note_of(app, result.run.simulado, result.run.title, s->view_arena);
}

static void simulados_load(App *app, bool entering, bool stale)
{
    App_Sim *s = &app->sim;
    sim_ensure_arenas(s);
    bool retry = entering && s->error.len > 0; // entrar só relê o que falhou (as gerações)
    if (!s->loaded || s->dirty || stale || retry) {
        simulados_load_list(app);
    }
    if (stale && s->has_result && s->view == APP_SIM_RESULT) {
        sim_result_refresh(app);
    }
    sim_card_load(app);
}

// ---- Prova -------------------------------------------------------------------------------------

// Começa (ou retoma) o simulado `key` e abre a prova, na primeira questão em branco.
static bool simulados_start(App *app, Str8 key)
{
    App_Sim *s = &app->sim;
    sim_ensure_arenas(s);
    if (app->db == nullptr || !app->has_cargo) {
        return false;
    }
    if (!app->local_valid) {
        app_notice(app, S8("A data do sistema é inválida: o simulado não pode começar."));
        return false;
    }
    if (s->has_prova && !str8_equal(s->prova.simulado, key)) {
        app_notice(app, S8("Entregue o simulado em andamento antes de começar outro."));
        return false;
    }
    if (!s->has_prova) {
        if (s->docs_view == APP_SIM_PROVA) {
            sim_docs_close(app);
        }
        arena_clear(s->run_arena);
        s->prova = (Db_SimuladoSession) {0};
        Str8 error = {0};
        if (!db_simulado_start(app->db, s->run_arena, key, sim_now_text(app), &s->prova, &error)) {
            app_notice_write_failure(app, error);
            return false;
        }
        i64 deadline = 0;
        if (!sim_parse_datetime(s->prova.deadline, &deadline)) {
            app_notice(app, S8("O limite de tempo deste simulado está inválido."));
            return false;
        }
        s->deadline_s = deadline;
        s->paused_s = 0;
        s->has_prova = true;
        s->dirty = true;
    }
    u32 first = 0;
    while (first < s->prova.item_count && s->prova.items[first].answer.len > 0) {
        first++;
    }
    s->current = first < s->prova.item_count ? first : 0;
    s->entered_s = sim_wall_seconds(app->local);
    s->tick_second = -1;
    sim_set_view(app, APP_SIM_PROVA);
    s->scroll_item = first > 0 && first < s->prova.item_count ? (i32) first : -1; // a 1ª em branco
    return true;
}

// Pausa ou continua a prova aberta (o botão do rodapé ou P): no banco (a pausa vale com o app
// fechado) e relida dele, com o limite novo. Pausada, as questões somem; o tempo pausado não vai
// para nenhuma questão.
static bool sim_essay_save(App *app, bool force); // simulados_discursivas.c

static void simulados_toggle_pause(App *app)
{
    App_Sim *s = &app->sim;
    if (!s->has_prova || s->view != APP_SIM_PROVA || !app->local_valid) {
        return;
    }
    bool pause = s->paused_s == 0;
    i64 paused_at = s->paused_s;
    i64 id = s->prova.id;
    Str8 error = {0};
    if (!db_simulado_pause(app->db, app->frame_arena, id, pause, sim_now_text(app), &error)) {
        app_notice_write_failure(app, error);
        return;
    }
    if (pause) {
        // O tempo da questão até aqui fica para quando ela for marcada. A folha aberta (uma
        // discursiva) fica presa à prova: grava o rascunho agora (o texto e o tempo) e o relógio
        // dela para; ao continuar, ela volta (a pausa soltava a folha antes da gravação).
        s->paused_s = sim_wall_seconds(app->local);
        if (s->essay_slot > 0 && app->disc.exam) {
            (void) sim_essay_save(app, false);
            App_Disc *d = &app->disc;
            if (d->since_us != 0 && app->time_us > d->since_us) {
                d->spent_us += app->time_us - d->since_us;
            }
            d->since_us = 0;
        }
        return;
    }
    if (s->essay_slot > 0 && app->disc.exam) {
        app->disc.since_us = app->time_us; // o relógio da folha volta a andar
    }
    if (sim_resume(app, id)) {
        s->entered_s += MAX(0, sim_wall_seconds(app->local) - paused_at); // a pausa não conta
        s->tick_second = -1;
    }
}

// Grava a questão `index` com a resposta, a marcação e a dificuldade dadas. O tempo desde a última
// marcação vai para ela (a página mostra todas: quem marca acabou de resolver). A tela só muda se o
// banco aceitou; a questão vira a do teclado.
static bool sim_write(App *app, u32 index, Str8 answer, bool flagged, Str8 perceived)
{
    App_Sim *s = &app->sim;
    if (!s->has_prova || index >= s->prova.item_count) {
        return false;
    }
    Db_SimuladoItem *item = &s->prova.items[index];
    i64 now_s = sim_wall_seconds(app->local);
    i64 seconds = MIN(item->seconds + MAX(0, now_s - s->entered_s), DB_ATTEMPT_MAX_SECONDS);
    Str8 error = {0};
    if (!db_simulado_answer(app->db, app->frame_arena, s->prova.id, item->question.key, answer,
                            flagged, perceived, (i32) seconds, sim_now_text(app), &error)) {
        app_notice_write_failure(app, error);
        return false;
    }
    // As escolhas da tela são constantes ou vêm da questão: a run_arena guarda a cópia.
    item->answer = str8_copy(s->run_arena, answer);
    item->flagged = flagged;
    item->perceived = str8_copy(s->run_arena, perceived);
    item->seconds = (i32) seconds;
    s->entered_s = now_s;
    s->current = index;
    return true;
}

// Marca a opção `option` da questão `index`; a mesma opção de novo limpa a resposta.
static void simulados_answer_at(App *app, u32 index, u32 option)
{
    App_Sim *s = &app->sim;
    if (s->view != APP_SIM_PROVA || !s->has_prova || index >= s->prova.item_count) {
        return;
    }
    const Db_SimuladoItem *item = &s->prova.items[index];
    if (option >= sim_option_count(&item->question)) {
        return;
    }
    Str8 answer = sim_option_answer(&item->question, option);
    bool same = str8_equal(item->answer, answer);
    (void) sim_write(app, index, same ? (Str8) {0} : answer, item->flagged, item->perceived);
}

// Marca ou desmarca a questão `index` para revisar.
static void simulados_flag_at(App *app, u32 index)
{
    App_Sim *s = &app->sim;
    if (s->view != APP_SIM_PROVA || !s->has_prova || index >= s->prova.item_count) {
        return;
    }
    const Db_SimuladoItem *item = &s->prova.items[index];
    (void) sim_write(app, index, item->answer, !item->flagged, item->perceived);
}

// A dificuldade sentida na questão `index` (1 Fácil, 2 Média, 3 Difícil); a mesma de novo a tira.
static void simulados_difficulty_at(App *app, u32 index, i32 level)
{
    App_Sim *s = &app->sim;
    if (s->view != APP_SIM_PROVA || !s->has_prova || index >= s->prova.item_count || level < 1 ||
        level > 3) {
        return;
    }
    static const Str8 names[3] = {APP_STR8_INIT("facil"), APP_STR8_INIT("media"),
                                  APP_STR8_INIT("dificil")};
    const Db_SimuladoItem *item = &s->prova.items[index];
    Str8 name = str8_equal(item->perceived, names[level - 1]) ? (Str8) {0} : names[level - 1];
    (void) sim_write(app, index, item->answer, item->flagged, name);
}

// O teclado vale para a questão do teclado (a última em que o dono mexeu).
// A tecla vale para a questão do teclado (a última em que o dono mexeu); se ela saiu da janela, a
// primeira tecla só rola até ela (para ele ver o que vai mudar) e a mudança fica para a seguinte.
static bool sim_key_needs_scroll(App *app)
{
    App_Sim *s = &app->sim;
    if (s->view != APP_SIM_PROVA || !s->has_prova || s->current_visible) {
        return false;
    }
    s->scroll_item = (i32) s->current;
    s->current_visible = true; // evita rolar de novo se a tecla repetir antes do quadro
    return true;
}

static void simulados_answer(App *app, u32 option)
{
    if (!sim_key_needs_scroll(app)) {
        simulados_answer_at(app, app->sim.current, option);
    }
}

static void simulados_clear_answer(App *app)
{
    App_Sim *s = &app->sim;
    if (sim_key_needs_scroll(app)) {
        return;
    }
    if (s->view == APP_SIM_PROVA && s->has_prova && s->current < s->prova.item_count) {
        const Db_SimuladoItem *item = &s->prova.items[s->current];
        (void) sim_write(app, s->current, (Str8) {0}, item->flagged, item->perceived);
    }
}

static void simulados_flag(App *app)
{
    if (!sim_key_needs_scroll(app)) {
        simulados_flag_at(app, app->sim.current);
    }
}

// Vai à questão `index` (a do teclado), rolando a página até ela.
static void simulados_goto(App *app, u32 index)
{
    App_Sim *s = &app->sim;
    const Db_SimuladoSession *session = sim_session(s);
    if (index >= session->item_count) {
        return;
    }
    s->current = index;
    s->scroll_item = (i32) index;
    app_request_frame(app);
}

static void simulados_step(App *app, i32 delta)
{
    const Db_SimuladoSession *session = sim_session(&app->sim);
    i64 target = (i64) app->sim.current + delta;
    if (target >= 0 && target < (i64) session->item_count) {
        simulados_goto(app, (u32) target);
    }
}

// Contagens da prova aberta.
static void sim_counts(const App_Sim *s, u32 *answered, u32 *blank, u32 *flagged)
{
    *answered = 0;
    *blank = 0;
    *flagged = 0;
    for (u32 i = 0; i < s->prova.item_count; i++) {
        const Db_SimuladoItem *item = &s->prova.items[i];
        *answered += item->answer.len > 0;
        *blank += item->answer.len == 0;
        *flagged += item->flagged;
    }
}

// ---- Resultado e correção -----------------------------------------------------------------------

// A nota de simulado ligada a este simulado, pelo nome (db_find_simulado_note); vazia quando não há
// ou o banco falhou (a falha vai para o log: o resultado abre sem o atalho da nota).
static Str8 sim_note_of(App *app, Str8 simulado, Str8 title, Arena *arena)
{
    Str8 found = {0};
    Str8 error = {0};
    if (!db_find_simulado_note(app->db, arena, simulado, title, &found, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
    }
    return found;
}

// Abre o resultado da sessão entregue `session`.
static bool simulados_open_result(App *app, i64 session)
{
    App_Sim *s = &app->sim;
    sim_ensure_arenas(s);
    sim_docs_close(app); // antes de zerar a arena que guarda a lista de documentos da correção
    arena_clear(s->view_arena);
    s->has_result = false;
    s->result = (Db_SimuladoResult) {0};
    s->review = (Db_SimuladoSession) {0};
    s->note_key = (Str8) {0};
    if (app->db == nullptr) {
        return false;
    }
    Str8 error = {0};
    if (!db_load_simulado_result(app->db, s->view_arena, session, &s->result, &error) ||
        !db_load_simulado_review(app->db, s->view_arena, session, &s->review, &error)) {
        app_notice(app, error.len > 0 ? error : S8("Não foi possível abrir o resultado."));
        return false;
    }
    s->has_result = true;
    s->duration_minutes = s->review.duration_minutes;
    s->note_key = sim_note_of(app, s->result.run.simulado, s->result.run.title, s->view_arena);
    s->current = 0;
    sim_set_view(app, APP_SIM_RESULT);
    return true;
}

// A revisão de todas: a mesma página do resultado, rolada até ela.
static void simulados_open_review(App *app)
{
    App_Sim *s = &app->sim;
    if (s->has_result && s->review.item_count > 0) {
        s->current = 0;
        sim_set_view(app, APP_SIM_REVIEW);
    }
}

// Abre a nota de revisão no Notas (a leitura dela), se há uma ligada.
static void simulados_open_note(App *app)
{
    App_Sim *s = &app->sim;
    if (s->note_key.len == 0) {
        return;
    }
    app->next.screen = APP_SCREEN_NOTAS;
    app->next.note = notes_slot(app, s->note_key);
    app->next.from_note = false;
    app->next_enter = APP_ENTER_OPEN;
}

// ---- Entrega -----------------------------------------------------------------------------------

// Entrega a prova aberta (`by_time`: o tempo acabou) e abre o resultado se a pessoa está na aba.
static bool sim_essay_close(App *app); // simulados_discursivas.c
static void sim_essay_open(App *app, u32 index);
static void sim_essay_tick(App *app);

static void simulados_deliver(App *app, bool by_time)
{
    App_Sim *s = &app->sim;
    if (!s->has_prova) {
        return;
    }
    // O rascunho da discursiva aberta vai antes da entrega: sem ele, a entrega espera, como com o
    // banco ocupado (a versão de antes nunca vai como se fosse a atual).
    if (!sim_essay_close(app)) {
        s->deliver_retry_us = app->time_us + APP_WRITES_RETRY_US;
        s->deliver_by_time = by_time;
        return;
    }
    Db_SimuladoRun run = {0};
    Str8 error = {0};
    // A entrega pelo tempo é do app, não do dono (o ator no diário).
    db_set_actor(app->db, by_time ? DB_ACTOR_APP : DB_ACTOR_DONO);
    bool ok = db_simulado_deliver(app->db, app->frame_arena, s->prova.id, by_time,
                                  sim_now_text(app), &run, &error);
    Db_Failure failure = db_last_failure(app->db);
    db_set_actor(app->db, DB_ACTOR_DONO);
    s->deliver_retry_us = 0;
    if (!ok && failure == DB_FAILURE_BUSY) {
        // O banco ocupado não perde a entrega: ela é refeita fora do quadro, até passar.
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        s->deliver_retry_us = app->time_us + APP_WRITES_RETRY_US;
        s->deliver_by_time = by_time;
        app_notice_icon(app,
                        S8("O banco está em uso por outro programa: o simulado vai ser entregue "
                           "assim que ele liberar."),
                        APP_ICON_HOURGLASS);
        return;
    }
    if (!ok) {
        app_notice_write_failure(app, error);
        return;
    }
    app_wrote(app, DB_DOMAIN_SIMULADO, -1);
    bool watching = app->state.screen == APP_SCREEN_SIMULADOS && s->view == APP_SIM_PROVA;
    sim_docs_close(app); // antes de zerar a run_arena, que guarda a lista dos da prova
    s->has_prova = false;
    s->prova = (Db_SimuladoSession) {0};
    arena_clear(s->run_arena);
    s->dirty = true;
    s->confirm = false;
    if (by_time) {
        app_notice(app, S8("O tempo acabou: o simulado foi entregue."));
    }
    if (watching) {
        if (!simulados_open_result(app, run.session)) {
            sim_set_view(app, APP_SIM_LIST);
        }
    } else {
        if (s->view == APP_SIM_PROVA) {
            sim_set_view(app, APP_SIM_LIST);
        }
    }
}

// Reseta o simulado da sessão entregue `session` (o popup de confirmação confirmou): a sessão
// sai da lista e o simulado volta a pendente (db_simulado_discard); o cartão aberto fecha.
// Volta à lista (o pedido é atendido no tick, como os de fora).
static void sim_show_list(App *app)
{
    app->sim.pending = APP_SIM_PENDING_VIEW;
    app->sim.pending_view = APP_SIM_LIST;
}

// Fecha o cartão aberto de um simulado (nenhum aberto).
static void sim_close_card(App *app) { app->sim.open_card_len = 0; }

static void simulados_reset(App *app, i64 session)
{
    App_Sim *s = &app->sim;
    Str8 error = {0};
    if (app->db == nullptr ||
        !db_simulado_discard(app->db, app->frame_arena, session, sim_now_text(app), &error)) {
        app_notice_write_failure(app, error);
        return;
    }
    s->open_card_len = 0;
    s->card_loaded = false;
    s->card_error = (Str8) {0};
    s->dirty = true;
    app_notice(app, S8("Tentativa descartada: o simulado voltou para os pendentes."));
}

// Grava a meta do cargo (1 a 1000 centésimos de uma prova de 0 a 10; fora disso, nada muda).
static void sim_set_goal(App *app, i32 goal_cents)
{
    App_Sim *s = &app->sim;
    Str8 error = {0};
    if (app->db == nullptr || goal_cents < 1 || goal_cents > 1000) {
        return;
    }
    if (!db_set_simulado_goal(app->db, app->frame_arena, goal_cents, &error)) {
        app_notice_write_failure(app, error);
        return;
    }
    app_wrote(app, DB_DOMAIN_CONFIGURACAO, -1);
    s->goal_cents = goal_cents; // o quadro seguinte já a usa; a lista relê da mesma fonte
    s->dirty = true;
}

// Pede uma ação para o começo do quadro seguinte (ver App_SimPending).
static void sim_defer(App *app, App_SimPending kind, Str8 key, i64 session, App_SimView view)
{
    App_Sim *s = &app->sim;
    s->pending = kind;
    s->pending_key_len = (u8) MIN(key.len, sizeof(s->pending_key));
    if (s->pending_key_len > 0) {
        memcpy(s->pending_key, key.data, s->pending_key_len);
    }
    s->pending_session = session;
    s->pending_view = view;
    app_request_frame(app);
}

// Um quadro antes da UI: as ações pedidas pelos cliques, o pedido de abertura do headless e a
// entrega pelo tempo.
static void simulados_tick(App *app)
{
    App_Sim *s = &app->sim;
    App_SimPending pending = s->pending;
    s->pending = APP_SIM_PENDING_NONE;
    switch (pending) {
    case APP_SIM_PENDING_START:
        (void) simulados_start(app, str8(s->pending_key, s->pending_key_len));
        break;
    case APP_SIM_PENDING_RESULT:
        (void) simulados_open_result(app, s->pending_session);
        break;
    case APP_SIM_PENDING_RESET:
        simulados_reset(app, s->pending_session);
        break;
    case APP_SIM_PENDING_DELIVER:
        simulados_deliver(app, false);
        break;
    case APP_SIM_PENDING_VIEW:
        sim_set_view(app, s->pending_view);
        break;
    case APP_SIM_PENDING_NONE:
        break;
    }
    // A discursiva da prova: abrir, voltar à prova, e o rascunho enquanto o texto muda.
    i32 essay = s->pending_essay;
    s->pending_essay = 0;
    if (essay > 0) {
        sim_essay_open(app, (u32) essay - 1u);
    } else if (essay < 0) {
        (void) sim_essay_close(app); // a que não gravou fica aberta (o aviso diz por quê)
    }
    // Pausada, a folha aberta não fecha: ela foi gravada na pausa (simulados_toggle_pause), fica
    // escondida atrás do aviso, com o relógio parado, e volta ao continuar.
    sim_essay_tick(app);
    if (s->open_request_len > 0 && app->db != nullptr && app->local_valid) {
        Str8 key = str8(s->open_request, s->open_request_len);
        App_SimuladoOpen what = s->open_what;
        s->open_request_len = 0;
        app->state.screen = APP_SCREEN_SIMULADOS;
        app->state.from_crono = s->open_from_crono;
        s->open_from_crono = false;
        simulados_load(app, true, false);
        if (what == APP_SIMULADO_PROVA) {
            (void) simulados_start(app, key);
        } else if (what == APP_SIMULADO_CARTAO) {
            // O cartão do pendente ("p:<chave>", sim_card_open), aberto e levado à vista.
            static_assert(sizeof s->open_card >= sizeof s->open_request + 2u, "p: e a chave");
            sim_set_view(app, APP_SIM_LIST);
            memcpy(s->open_card, "p:", 2);
            memcpy(s->open_card + 2, key.data, key.len);
            s->open_card_len = (u8) (key.len + 2u);
            s->card_loaded = false;
            s->card_error = (Str8) {0};
            s->scroll_card = true;
        } else {
            bool found = false;
            for (u32 i = 0; i < s->list.history_count && !found; i++) {
                if (str8_equal(s->list.history[i].simulado, key)) {
                    found = true;
                    if (simulados_open_result(app, s->list.history[i].session) &&
                        what == APP_SIMULADO_CORRECAO) {
                        simulados_open_review(app);
                    }
                }
            }
            if (!found) {
                app_notice(app, S8("Esse simulado ainda não foi entregue."));
            }
        }
    }
    if (s->view == APP_SIM_PROVA && !s->has_prova) {
        s->view = APP_SIM_LIST; // a prova foi entregue por outro caminho
    }
    if (s->deliver_retry_us != 0) {
        if (app->time_us >= s->deliver_retry_us) {
            simulados_deliver(app, s->deliver_by_time);
        }
    } else if (s->has_prova && app->local_valid && sim_remaining(app) == 0) {
        simulados_deliver(app, true);
    }
}

// Despertares: o limite da prova (uma vez, em qualquer aba) e, com a prova em vista, a virada de
// cada segundo do relógio local (temporizador, não animação).
static void simulados_schedule(App *app)
{
    App_Sim *s = &app->sim;
    if (s->deliver_retry_us != 0) {
        app_wake_at(app, s->deliver_retry_us); // a entrega que o banco ocupado segurou
        return;
    }
    if (!s->has_prova || !app->local_valid) {
        return;
    }
    if (s->paused_s > 0) {
        return; // pausada: o relógio não anda
    }
    i64 remaining = sim_remaining(app);
    if (remaining == 0) {
        app_request_frame(app);
        return;
    }
    app_wake_at(app, app->time_us + (u64) remaining * APP_MICROSECONDS);
    if (app->state.screen == APP_SCREEN_SIMULADOS && s->view == APP_SIM_PROVA) {
        if (app->local.second != s->tick_second) {
            s->tick_second = app->local.second;
            s->tick_anchor_us = app->time_us;
        }
        u64 into = (app->time_us - s->tick_anchor_us) % APP_MICROSECONDS;
        app_wake_at(app, app->time_us + APP_MICROSECONDS - into);
    }
}

void app_open_simulado(App *app, Str8 key, App_SimuladoOpen what)
{
    ASSERT(app != nullptr);
    App_Sim *s = &app->sim;
    if (key.len == 0 || key.len > sizeof(s->open_request)) {
        return;
    }
    memcpy(s->open_request, key.data, key.len);
    s->open_request_len = (u8) key.len;
    s->open_what = what;
}
