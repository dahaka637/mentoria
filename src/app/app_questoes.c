// app_questoes.c — a ligação da aba Questões com o banco e o relógio: carga da aba, abertura da
// bateria, responder (a tentativa é um evento imutável), dificuldade percebida, marcar para
// revisão, navegação entre as questões e o resumo do fim. As telas (screens/questoes*.c) só leem o
// estado de App.quest e pedem estas ações; nada de conteúdo vive no código (tudo vem do banco).
//
// O tempo de cada questão é o do relógio do quadro (App.time_us), e ele entra no tempo de estudo
// (v_tempo_estudo). Só a bateria tem cronômetro: a prática (as questões soltas do acervo) grava 0
// segundos. O dono pausa a bateria (quest_toggle_pause); em segundo plano o relógio não para (o app
// não pausa sozinho); o tempo gravado na tentativa é limitado por DB_ATTEMPT_MAX_SECONDS.

static constexpr u64 QUEST_SECOND_US = 1000000u;

static void quest_leave(App *app);
static void disc_open(App *app, Str8 key); // app_discursivas.c
static void disc_close(App *app);

static Str8 quest_battery_key(const App_Quest *q) { return str8(q->key, q->key_len); }

// O texto de `key` guardado num vetor fixo (chave longa demais: false e nada muda).
static bool quest_keep(u8 *dest, u8 *len, u64 capacity, Str8 key)
{
    if (key.len == 0 || key.len > capacity) {
        return false;
    }
    memcpy(dest, key.data, key.len);
    *len = (u8) key.len;
    return true;
}

// ---- Documentos da questão mostrada ------------------------------------------------------------

static void quest_close_docs(App *app)
{
    App_Quest *q = &app->quest;
    app_doc_close(q->doc_statement);
    app_doc_close(q->doc_text);
    app_doc_close(q->doc_explain);
    q->doc_statement = nullptr;
    q->doc_text = nullptr;
    q->doc_explain = nullptr;
    q->docs_for = UINT32_MAX;
}

static const Db_Question *quest_current(const App_Quest *q)
{
    return q->battery_ok && q->current < q->battery.question_count
               ? &q->battery.questions[q->current]
               : nullptr;
}

// Uma bateria contada por questão, as objetivas e as discursivas juntas (o resumo do banco traz as
// duas partes à parte): quantas, as respondidas, as que contam no acerto (as objetivas feitas e as
// curtas) e as certas entre elas.
static u32 app_battery_items(const Db_BatterySummary *s) { return s->total + s->discursives; }
static u32 app_battery_answered(const Db_BatterySummary *s)
{
    return s->done + s->discursives_answered;
}
static u32 app_battery_graded(const Db_BatterySummary *s) { return s->done + s->short_graded; }
static u32 app_battery_correct(const Db_BatterySummary *s) { return s->correct + s->short_correct; }

// Os lugares da tira: as objetivas e, depois delas, as discursivas da bateria.
static u32 quest_slot_count(const App_Quest *q)
{
    return q->battery_ok ? q->battery.question_count + q->battery_discs.count : 0u;
}

// A discursiva do lugar `index`; nullptr se ele é de uma objetiva.
static const Db_DiscursiveSummary *quest_disc_slot(const App_Quest *q, u32 index)
{
    if (!q->battery_ok || index < q->battery.question_count || index >= quest_slot_count(q)) {
        return nullptr;
    }
    return &q->battery_discs.items[index - q->battery.question_count];
}

// O lugar tem resposta (a objetiva, uma tentativa; a discursiva, uma resposta enviada).
static bool quest_slot_answered(const App_Quest *q, u32 index)
{
    const Db_DiscursiveSummary *disc = quest_disc_slot(q, index);
    if (disc != nullptr) {
        return disc->state != DB_DISC_NONE;
    }
    return index < q->battery.question_count && q->battery.questions[index].answered;
}

// Relê as discursivas da bateria aberta (uma resposta, uma correção ou uma marca mudou), numa arena
// nova: só uma leitura que dá certo troca a lista. A que falha deixa a última boa, avisa e marca
// `discs_error` (uma falha não pode parecer uma bateria sem discursivas).
static void quest_load_discs(App *app)
{
    App_Quest *q = &app->quest;
    q->discs_stale = false;
    if (!q->battery_ok || q->key_len == 0 || app->db == nullptr) {
        arena_clear(q->discs_arena);
        q->battery_discs = (Db_DiscursiveList) {0};
        q->discs_error = false;
        return;
    }
    Arena *fresh = arena_create(0);
    Db_DiscursiveList list = {0};
    Str8 error = {0};
    if (!db_load_battery_discursives(app->db, fresh, str8(q->key, q->key_len), &list, &error)) {
        // A mensagem mora na arena nova: o registro vem antes de ela sair (no Windows, ler depois
        // derrubava o app).
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        arena_destroy(fresh);
        q->discs_error = true;
        app_notice(app, S8("As discursivas desta bateria não abriram agora; tente de novo daqui a "
                           "pouco."));
        return;
    }
    arena_destroy(q->discs_arena);
    q->discs_arena = fresh;
    q->battery_discs = list;
    q->discs_error = false;
}

// Mostra a discursiva do lugar mostrado dentro do resolver (a página dela, em App.disc); fora de
// uma discursiva, fecha a que estava aberta (o rascunho fica guardado).
static void quest_sync_disc(App *app)
{
    App_Quest *q = &app->quest;
    App_Disc *d = &app->disc;
    const Db_DiscursiveSummary *disc =
        q->view == APP_QUEST_SOLVE ? quest_disc_slot(q, q->current) : nullptr;
    if (disc == nullptr) {
        if (d->embedded) {
            disc_close(app);
            d->embedded = false;
        }
        return;
    }
    if (!d->embedded || !str8_equal(str8(d->key, d->key_len), disc->key)) {
        disc_open(app, disc->key);
        d->embedded = true;
        d->from_other = false;
    }
}

// Abre os documentos (enunciado, texto-base, explicação) da questão mostrada, se ainda não estão. O
// enunciado, o texto-base e a explicação são markdown (brain/API/conteudo/markdown.md): quem os
// desenha é o renderizador de documento. A explicação só é aberta para quem a vê (já respondeu).
static void quest_prepare_docs(App *app, bool want_explanation)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr) {
        return;
    }
    if (q->docs_for != q->current) {
        quest_close_docs(app);
        q->docs_for = q->current;
    }
    Arena *arena = app->frame_arena;
    if (q->doc_statement == nullptr) {
        Str8 key = str8_fmt(arena, "questao/%.*s/%d/enunciado", (int) question->key.len,
                            (const char *) question->key.data, question->version);
        q->doc_statement = app_doc_open(app, key, question->statement, question->images,
                                        question->image_count, APP_DOC_SANS);
    }
    if (q->doc_text == nullptr && question->text_key.len > 0) {
        Str8 key = str8_fmt(arena, "texto/%.*s", (int) question->text_key.len,
                            (const char *) question->text_key.data);
        q->doc_text = app_doc_open(app, key, question->text_markdown, question->text_images,
                                   question->text_image_count, APP_DOC_SANS);
    }
    if (q->doc_explain == nullptr && want_explanation && question->explanation.len > 0) {
        Str8 key = str8_fmt(arena, "questao/%.*s/%d/explicacao", (int) question->key.len,
                            (const char *) question->key.data, question->version);
        q->doc_explain = app_doc_open(app, key, question->explanation, question->images,
                                      question->image_count, APP_DOC_SANS);
    }
}

// ---- Cargas -------------------------------------------------------------------------------------

// O tópico aberto no acervo (a linha do banco); nullptr sem matéria e tópico abertos.
static const Db_QuestionTopicRow *quest_nav_topic(const App_Quest *q)
{
    if (q->nav_materia < 0 || (u32) q->nav_materia >= q->home.materia_count || q->nav_topic < 0) {
        return nullptr;
    }
    const Db_QuestionMateriaRow *materia = &q->home.materias[q->nav_materia];
    return (u32) q->nav_topic < materia->topic_count ? &materia->topics[q->nav_topic] : nullptr;
}

// As questões de um tópico do acervo. O grupo Geral é só o que está preso à própria matéria (a
// leitura por item traz também tudo o que está abaixo dela).
static bool quest_load_topic_questions(App *app, Arena *arena, const Db_QuestionTopicRow *topic,
                                       Db_QuestionList *out, Str8 *error)
{
    if (!db_load_questions_of_item(app->db, arena, topic->item, out, error)) {
        return false;
    }
    if (topic->general) {
        u32 kept = 0;
        for (u32 i = 0; i < out->count; i++) {
            if (str8_equal(out->questions[i].topic, topic->item)) {
                out->questions[kept++] = out->questions[i];
            }
        }
        out->count = kept;
    }
    return true;
}

// O grupo de um item na lista do assunto `parent`: 1 + o filho que o contém, ou 0 (o assunto em
// geral: ele mesmo, ou um item que a árvore não tem).
static u32 quest_group_of(const Db_Item *parent, Str8 item)
{
    for (u32 c = 0; parent != nullptr && c < parent->child_count; c++) {
        if (app_key_within(item, parent->children[c].key)) {
            return c + 1u;
        }
    }
    return 0;
}

// Agrupa as listas do assunto aberto pelos subtópicos (os filhos dele no edital): reordena as
// objetivas e as discursivas (estável: dentro do grupo, a ordem do banco) e monta os grupos que
// têm alguma. O grupo Geral da matéria não se divide.
static void quest_group_topic(App *app, const Db_QuestionTopicRow *topic)
{
    App_Quest *q = &app->quest;
    q->groups = nullptr;
    q->group_count = 0;
    Db_QuestionList *list = &q->topic_list;
    Db_DiscursiveList *discs = &q->topic_discs;
    const Db_Item *parent = topic->general ? nullptr : app_item_by_key(app, topic->item);
    u32 slots = 1u + (parent != nullptr ? parent->child_count : 0u);
    u32 *count = PUSH_ARRAY(app->frame_arena, u32, slots);
    u32 *disc_count = PUSH_ARRAY(app->frame_arena, u32, slots);
    u32 *of = PUSH_ARRAY(app->frame_arena, u32, MAX(list->count, 1u));
    u32 *disc_of = PUSH_ARRAY(app->frame_arena, u32, MAX(discs->count, 1u));
    for (u32 i = 0; i < list->count; i++) {
        of[i] = quest_group_of(parent, list->questions[i].topic);
        count[of[i]]++;
    }
    for (u32 i = 0; i < discs->count; i++) {
        disc_of[i] = quest_group_of(parent, discs->items[i].item);
        disc_count[disc_of[i]]++;
    }
    q->groups = PUSH_ARRAY(q->list_arena, App_QuestGroup, slots);
    u32 *next = PUSH_ARRAY(app->frame_arena, u32, slots);
    u32 *disc_next = PUSH_ARRAY(app->frame_arena, u32, slots);
    u32 at = 0;
    u32 disc_at = 0;
    for (u32 g = 0; g < slots; g++) {
        next[g] = at;
        disc_next[g] = disc_at;
        if (count[g] + disc_count[g] > 0) {
            const Db_Item *child = g > 0 ? &parent->children[g - 1u] : nullptr;
            q->groups[q->group_count++] = (App_QuestGroup) {
                .key = child != nullptr ? child->key : topic->item,
                .name = child != nullptr ? child->name : topic->name,
                .general = child == nullptr,
                .first = at,
                .count = count[g],
                .disc_first = disc_at,
                .disc_count = disc_count[g],
            };
        }
        at += count[g];
        disc_at += disc_count[g];
    }
    Db_Question *questions = PUSH_ARRAY(q->list_arena, Db_Question, MAX(list->count, 1u));
    for (u32 i = 0; i < list->count; i++) {
        questions[next[of[i]]++] = list->questions[i];
    }
    Db_DiscursiveSummary *items =
        PUSH_ARRAY(q->list_arena, Db_DiscursiveSummary, MAX(discs->count, 1u));
    for (u32 i = 0; i < discs->count; i++) {
        items[disc_next[disc_of[i]]++] = discs->items[i];
    }
    list->questions = list->count > 0 ? questions : list->questions;
    discs->items = discs->count > 0 ? items : discs->items;
}

// O grupo de chave `key` está recolhido (só na sessão).
static bool quest_group_collapsed(const App_Quest *q, Str8 key)
{
    u64 hash = hash_str8(key, 0);
    for (u32 i = 0; i < q->collapsed_count; i++) {
        if (q->collapsed[i] == hash) {
            return true;
        }
    }
    return false;
}

// Recolhe ou abre o grupo de chave `key` (até 64 recolhidos de uma vez; além, o mais antigo abre).
static void quest_group_toggle(App_Quest *q, Str8 key)
{
    u64 hash = hash_str8(key, 0);
    for (u32 i = 0; i < q->collapsed_count; i++) {
        if (q->collapsed[i] == hash) {
            q->collapsed[i] = q->collapsed[--q->collapsed_count];
            return;
        }
    }
    if (q->collapsed_count == ARRAY_COUNT(q->collapsed)) {
        memmove(q->collapsed, q->collapsed + 1, (ARRAY_COUNT(q->collapsed) - 1u) * sizeof(u64));
        q->collapsed_count--;
    }
    q->collapsed[q->collapsed_count++] = hash;
}

static void quest_load_home(App *app)
{
    App_Quest *q = &app->quest;
    // O acervo aberto vale pela chave, copiada antes de a carga velha sair: as posições mudam na
    // releitura (um tópico que ganha questões entra antes do aberto, as matérias seguem o edital),
    // e a posição velha abriria outro tópico.
    Str8 keep_materia = {0};
    Str8 keep_topic = {0};
    bool keep_general = false;
    if (q->nav_materia >= 0 && (u32) q->nav_materia < q->home.materia_count) {
        keep_materia = str8_copy(app->frame_arena, q->home.materias[q->nav_materia].materia);
        const Db_QuestionTopicRow *open = quest_nav_topic(q);
        if (open != nullptr) {
            keep_topic = str8_copy(app->frame_arena, open->item);
            keep_general = open->general;
        }
    }
    q->nav_materia = -1;
    q->nav_topic = -1;
    arena_clear(q->home_arena);
    arena_clear(q->list_arena);
    q->home = (Db_QuestionsHome) {0};
    q->topic_list = (Db_QuestionList) {0};
    q->topic_discs = (Db_DiscursiveList) {0};
    q->groups = nullptr;
    q->group_count = 0;
    q->list_error = (Str8) {0};
    q->home_error = (Str8) {0};
    q->home_loaded = true;
    q->stale = false;
    if (app->db == nullptr || !app->has_cargo) {
        return;
    }
    Str8 today = app->local_valid
                     ? app_date_format_iso(app->frame_arena, app_date_from_days(app->today))
                     : (Str8) {0};
    Str8 error = {0};
    if (!db_load_questions_home(app->db, q->home_arena, today, &q->home, &error)) {
        q->home = (Db_QuestionsHome) {0};
        if (error.len > 0) {
            q->home_error = error;
            LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        }
        return;
    }
    for (u32 m = 0; keep_materia.len > 0 && m < q->home.materia_count; m++) {
        const Db_QuestionMateriaRow *materia = &q->home.materias[m];
        if (!str8_equal(materia->materia, keep_materia)) {
            continue;
        }
        q->nav_materia = (i32) m;
        for (u32 t = 0; keep_topic.len > 0 && t < materia->topic_count; t++) {
            const Db_QuestionTopicRow *topic = &materia->topics[t];
            if (topic->general == keep_general && str8_equal(topic->item, keep_topic)) {
                q->nav_topic = (i32) t;
                break;
            }
        }
        break;
    }
    // O item pedido pelo Edital: a matéria e o assunto do acervo que o contêm (ou o Geral, se ele
    // é a própria matéria).
    if (q->goto_item_len > 0) {
        Str8 item = str8(q->goto_item, q->goto_item_len);
        q->goto_item_len = 0;
        for (u32 m = 0; m < q->home.materia_count; m++) {
            const Db_QuestionMateriaRow *materia = &q->home.materias[m];
            if (!app_key_within(item, materia->materia)) {
                continue;
            }
            q->nav_materia = (i32) m;
            q->nav_topic = -1;
            for (u32 t = 0; t < materia->topic_count; t++) {
                const Db_QuestionTopicRow *topic = &materia->topics[t];
                if (topic->general ? str8_equal(item, materia->materia)
                                   : app_key_within(item, topic->item)) {
                    q->nav_topic = (i32) t;
                    break;
                }
            }
            break;
        }
    }
    // O acervo aberto continua valendo só se a matéria e o tópico ainda existem.
    if (q->nav_materia >= 0 && ((u32) q->nav_materia >= q->home.materia_count ||
                                q->home.materias[q->nav_materia].total == 0)) {
        q->nav_materia = -1;
    }
    if (q->nav_materia < 0 ||
        (q->nav_topic >= 0 && (u32) q->nav_topic >= q->home.materias[q->nav_materia].topic_count)) {
        q->nav_topic = -1;
    }
    Str8 list_error = {0};
    bool ok = true;
    const Db_QuestionTopicRow *topic = quest_nav_topic(q);
    if (q->home_tab == APP_QUEST_TAB_STOCK && topic != nullptr) {
        ok = quest_load_topic_questions(app, q->list_arena, topic, &q->topic_list, &list_error) &&
             db_load_discursives(app->db, q->list_arena, topic->item, topic->general,
                                 &q->topic_discs, &list_error);
        if (ok) {
            quest_group_topic(app, topic);
        }
    }
    if (!ok) {
        q->topic_list = (Db_QuestionList) {0};
        q->topic_discs = (Db_DiscursiveList) {0};
        q->groups = nullptr;
        q->group_count = 0;
        q->list_error = list_error.len > 0 ? list_error : S8("Não foi possível ler as questões.");
        LOG_ERROR("%.*s", (int) q->list_error.len, (const char *) q->list_error.data);
    }
}

static void quest_load_result(App *app)
{
    App_Quest *q = &app->quest;
    arena_clear(q->result_arena);
    q->result = (Db_BatteryResult) {0};
    q->result_error = (Str8) {0};
    q->result_ok = false;
    Str8 error = {0};
    if (app->db != nullptr && db_load_battery_result(app->db, q->result_arena, quest_battery_key(q),
                                                     &q->result, &error)) {
        q->result_ok = true;
        return;
    }
    q->result = (Db_BatteryResult) {0};
    q->result_error = error.len > 0 ? error : S8("O resumo da bateria não foi encontrado.");
}

// O primeiro lugar sem resposta a partir de `from` (dando a volta; as discursivas depois das
// objetivas); UINT32_MAX se todos têm.
static u32 quest_next_open(const App_Quest *q, u32 from)
{
    u32 count = quest_slot_count(q);
    for (u32 k = 0; k < count; k++) {
        u32 i = (from + k) % count;
        if (!quest_slot_answered(q, i)) {
            return i;
        }
    }
    return UINT32_MAX;
}
static void quest_close_battery(App *app);

// A aba volta ao começo, sem trocar de tela: fecha a bateria ou a discursiva abertas e desiste
// das aberturas pedidas que ainda não aconteceram (o voltar da bateria, o "ver no acervo", o
// tutorial ao sair de uma parada).
static void quest_go_home(App *app)
{
    App_Quest *q = &app->quest;
    if (q->view == APP_QUEST_DISC) {
        disc_close(app);
    } else if (q->view != APP_QUEST_HOME) {
        quest_close_battery(app);
    }
    q->request_len = 0;
    if (app->disc.act == APP_DISC_ACT_OPEN) {
        app->disc.act = APP_DISC_ACT_NONE;
    }
    app->disc.from_other = false;
    q->view = APP_QUEST_HOME;
    q->reviewing = false;
    q->from_other = false;
    q->stale = true;
    q->scroll_top = true;
}

// Abre o acervo de Questões no assunto do item `item` do Edital (o "Ver as questões" do menu do
// tópico). A bateria ou a discursiva aberta fecha antes (as respostas já estão gravadas).
static void quest_open_item(App *app, Str8 item)
{
    App_Quest *q = &app->quest;
    if (!quest_keep(q->goto_item, &q->goto_item_len, sizeof(q->goto_item), item)) {
        return;
    }
    quest_go_home(app);
    q->home_tab = APP_QUEST_TAB_STOCK;
    app_navigate(app, APP_SCREEN_QUESTOES, -1, APP_ENTER_OPEN);
}

static void quest_close_battery(App *app)
{
    App_Quest *q = &app->quest;
    quest_close_docs(app);
    arena_clear(q->battery_arena);
    arena_clear(q->result_arena);
    arena_clear(q->discs_arena);
    q->battery_discs = (Db_DiscursiveList) {0};
    q->discs_stale = false;
    q->discs_error = false;
    q->battery = (Db_Battery) {0};
    q->slots = nullptr;
    q->battery_ok = false;
    q->battery_error = (Str8) {0};
    q->result_ok = false;
    q->result_error = (Str8) {0};
    q->key_len = 0;
    q->current = 0;
    q->practice = false;
    q->paused = false;
    q->reviewing = false;
    quest_sync_disc(app); // a discursiva mostrada no resolver fecha junto
}

// O cronômetro anda: na bateria (não na prática), na questão mostrada, sem pausa.
static bool quest_clock_running(const App_Quest *q)
{
    return !q->paused && !q->practice && q->view == APP_QUEST_SOLVE;
}

static void quest_enter(App *app, App_QuestView view)
{
    App_Quest *q = &app->quest;
    q->view = view;
    q->scroll_top = true;
    q->since_us = app->time_us;
    if (view == APP_QUEST_END && q->key_len > 0) {
        quest_load_result(app);
    }
    quest_sync_disc(app);
}

// O índice da resposta `answer` ("A".."E", "certo", "errado") na questão; -1 se não é uma.
static i32 quest_answer_index(const Db_Question *question, Str8 answer)
{
    if (str8_equal(question->format, S8("certo_errado"))) {
        return str8_equal(answer, S8("certo")) ? 0 : (str8_equal(answer, S8("errado")) ? 1 : -1);
    }
    for (u32 i = 0; i < question->alternative_count; i++) {
        if (str8_equal(question->alternatives[i].letter, answer)) {
            return (i32) i;
        }
    }
    return -1;
}

// Abre a bateria `key`: na primeira questão sem resposta; com todas respondidas, no fim dela.
static void quest_open(App *app, Str8 key)
{
    App_Quest *q = &app->quest;
    quest_close_battery(app);
    if (!quest_keep(q->key, &q->key_len, sizeof q->key, key)) {
        q->battery_error = S8("A chave da bateria é longa demais.");
        quest_enter(app, APP_QUEST_SOLVE);
        return;
    }
    q->opened_us = app->time_us;
    Str8 error = {0};
    if (app->db == nullptr ||
        !db_load_battery(app->db, q->battery_arena, key, &q->battery, &error)) {
        q->battery = (Db_Battery) {0};
        q->battery_error = error.len > 0 ? error : S8("A bateria não foi encontrada.");
        quest_enter(app, APP_QUEST_SOLVE);
        return;
    }
    q->battery_ok = true;
    quest_load_discs(app);
    q->slots = PUSH_ARRAY(q->battery_arena, App_QuestSlot, q->battery.question_count + 1u);
    for (u32 i = 0; i < q->battery.question_count; i++) {
        const Db_Question *question = &q->battery.questions[i];
        q->slots[i].chosen = -1;
        if (question->answered) {
            q->slots[i].chosen = quest_answer_index(question, question->attempt.answer);
        }
    }
    u32 first = quest_next_open(q, 0);
    q->current = first == UINT32_MAX ? 0u : first;
    quest_enter(app, first == UINT32_MAX ? APP_QUEST_END : APP_QUEST_SOLVE);
}

// A bateria aberta relida no lugar, quando outro processo mudou as questões (o agente reescreveu
// uma): o banco recusa a tentativa de uma versão que não é mais a atual (ela guarda o que a tela
// mostrou), então o texto novo aparece antes da resposta. O que o dono fez fica, casado pela chave
// da questão: as respondidas (do banco), a questão mostrada, o tempo e, numa questão que não mudou
// de versão, a escolhida e as riscadas. Lê numa arena nova e só troca se a leitura der certo; com
// gravações na fila (o banco ocupado), espera a próxima mudança.
static void quest_reload_battery(App *app)
{
    App_Quest *q = &app->quest;
    if (!q->battery_ok || q->practice || q->reviewing || q->key_len == 0 || app->db == nullptr ||
        app->writes.count > 0) {
        return;
    }
    Arena *fresh_arena = arena_create(0);
    Db_Battery fresh = {0};
    Str8 error = {0};
    if (!db_load_battery(app->db, fresh_arena, str8(q->key, q->key_len), &fresh, &error)) {
        arena_destroy(fresh_arena); // a bateria some do banco: fica a que está aberta
        return;
    }
    App_QuestSlot *slots = PUSH_ARRAY(fresh_arena, App_QuestSlot, fresh.question_count + 1u);
    // A discursiva mostrada vale pela chave, copiada antes de a lista dela ser relida (a ordem pode
    // mudar: a posição velha mostraria outra, ou cairia numa objetiva).
    const Db_DiscursiveSummary *shown = quest_disc_slot(q, q->current);
    Str8 shown_disc = shown != nullptr ? str8_copy(app->frame_arena, shown->key) : (Str8) {0};
    u32 current = UINT32_MAX;
    bool shown_changed = false;
    for (u32 i = 0; i < fresh.question_count; i++) {
        const Db_Question *now = &fresh.questions[i];
        slots[i].chosen = now->answered ? quest_answer_index(now, now->attempt.answer) : -1;
        for (u32 j = 0; j < q->battery.question_count; j++) {
            const Db_Question *before = &q->battery.questions[j];
            if (!str8_equal(before->key, now->key)) {
                continue;
            }
            slots[i].spent_us = q->slots[j].spent_us;
            slots[i].difficulty = q->slots[j].difficulty;
            bool same = before->version == now->version;
            if (!now->answered && same) {
                slots[i].chosen = q->slots[j].chosen;
                slots[i].struck = q->slots[j].struck;
            }
            if (j == q->current) {
                current = i;
                shown_changed = !same && !now->answered;
            }
            break;
        }
    }
    quest_close_docs(app); // os enunciados recompõem com o texto novo
    arena_destroy(q->battery_arena);
    q->battery_arena = fresh_arena;
    q->battery = fresh;
    q->slots = slots;
    quest_load_discs(app); // antes de escolher o lugar: as discursivas contam nele
    for (u32 i = 0; shown_disc.len > 0 && i < q->battery_discs.count; i++) {
        if (str8_equal(q->battery_discs.items[i].key, shown_disc)) {
            current = fresh.question_count + i;
            break;
        }
    }
    if (current == UINT32_MAX) {
        u32 first = quest_next_open(q, 0);
        current = first == UINT32_MAX ? 0u : first;
    }
    u32 places = quest_slot_count(q);
    q->current = MIN(current, places > 0 ? places - 1u : 0u);
    quest_sync_disc(app); // a página da discursiva é a do lugar novo
    if (shown_changed) {
        app_notice(app, S8("O agente atualizou esta questão: leia de novo antes de responder."));
    }
}

// ---- O que a tela pergunta ---------------------------------------------------------------------

// Segundos gastos na questão mostrada: congelados na resposta; senão, o gasto antes mais o
// intervalo em curso.
static i32 quest_question_seconds(const App *app, u32 index)
{
    const App_Quest *q = &app->quest;
    const Db_Question *question = &q->battery.questions[index];
    if (question->answered) {
        return question->attempt.seconds;
    }
    if (q->practice) {
        return 0; // fora de bateria não há cronômetro
    }
    u64 us = q->slots[index].spent_us;
    if (index == q->current && quest_clock_running(q)) {
        us += app->time_us - q->since_us;
    }
    return (i32) MIN(us / QUEST_SECOND_US, (u64) DB_ATTEMPT_MAX_SECONDS);
}

static u64 disc_spent_us(const App *app); // app_discursivas.c

// Segundos na bateria: os gravados (as tentativas) e, nas sem resposta, o tempo já gasto nelas
// (quest_question_seconds: o guardado no lugar e, na atual, o intervalo em curso). Pular uma
// questão não tira o tempo dela do total. As discursivas entram com o tempo da última resposta; a
// que está sendo escrita, com o da escrita em curso no lugar dele (a resposta nova o substitui: uma
// regra só para o cabeçalho, o rodapé e o resultado).
static i64 quest_battery_seconds(const App *app)
{
    const App_Quest *q = &app->quest;
    i64 total = 0;
    for (u32 i = 0; i < q->battery.question_count; i++) {
        total += quest_question_seconds(app, i);
    }
    const App_Disc *page = &app->disc;
    for (u32 i = 0; q->battery_ok && i < q->battery_discs.count; i++) {
        const Db_DiscursiveSummary *d = &q->battery_discs.items[i];
        bool writing = q->current == q->battery.question_count + i && page->writing &&
                       str8_equal(str8(page->key, page->key_len), d->key);
        total += writing ? (i64) (disc_spent_us(app) / QUEST_SECOND_US) : d->seconds;
    }
    return total;
}

typedef struct Quest_Tally {
    u32 answered, correct; // as objetivas e as curtas (a curta conferida conta como uma objetiva)
    u32 streak;  // as certas seguidas até a última respondida, na ordem em que foram respondidas
    u32 waiting; // as discursivas longas enviadas que esperam a correção
} Quest_Tally;

static Quest_Tally quest_tally(const App_Quest *q)
{
    Quest_Tally t = {0};
    i64 last_wrong = 0; // a errada mais recente, pelo id da tentativa (a ordem em que foram dadas)
    for (u32 i = 0; q->battery_ok && i < q->battery.question_count; i++) {
        const Db_Question *question = &q->battery.questions[i];
        if (!question->answered) {
            continue;
        }
        t.answered++;
        t.correct += question->attempt.correct ? 1u : 0u;
        if (!question->attempt.correct && question->attempt.id > last_wrong) {
            last_wrong = question->attempt.id;
        }
    }
    // As discursivas da bateria: a curta conferida soma nos acertos; a longa enviada espera (a
    // sequência é só das objetivas).
    for (u32 i = 0; q->battery_ok && i < q->battery_discs.count; i++) {
        const Db_DiscursiveSummary *d = &q->battery_discs.items[i];
        if (d->state == DB_DISC_CHECKED) {
            t.answered++;
            t.correct += d->verdict == DB_VERDICT_RIGHT ? 1u : 0u;
        } else if (d->state == DB_DISC_PENDING) {
            t.waiting++;
        }
    }
    // A sequência: as certas depois da última errada, na ordem das tentativas (o id cresce a cada
    // uma, então duas no mesmo segundo ficam na ordem em que foram dadas).
    for (u32 i = 0; q->battery_ok && i < q->battery.question_count; i++) {
        const Db_Question *question = &q->battery.questions[i];
        if (question->answered && question->attempt.correct && question->attempt.id > last_wrong) {
            t.streak++;
        }
    }
    return t;
}

// ---- Ações --------------------------------------------------------------------------------------

static Str8 quest_now(App *app)
{
    return app->local_valid ? app_datetime_format_iso(app->frame_arena, app->local) : (Str8) {0};
}

static void quest_goto(App *app, u32 index)
{
    App_Quest *q = &app->quest;
    if (!q->battery_ok || index >= quest_slot_count(q)) {
        return;
    }
    if (q->current < q->battery.question_count && quest_clock_running(q)) {
        q->slots[q->current].spent_us += app->time_us - q->since_us;
    }
    q->current = index;
    q->since_us = app->time_us;
    q->paused = false; // ir a outra questão retoma o cronômetro
    q->scroll_top = true;
    quest_sync_disc(app);
}

// Pausa ou continua o cronômetro da bateria (o botão do rodapé, P): pausar guarda o tempo da
// questão até aqui; continuar volta a contar dali.
static void quest_toggle_pause(App *app)
{
    App_Quest *q = &app->quest;
    if (q->practice || q->view != APP_QUEST_SOLVE || !q->battery_ok) {
        return;
    }
    if (quest_clock_running(q) && q->current < q->battery.question_count) {
        q->slots[q->current].spent_us += app->time_us - q->since_us;
    }
    q->paused = !q->paused;
    q->since_us = app->time_us;
}

// A resposta da escolha da questão (a alternativa, ou "certo"/"errado"); vazia sem escolha.
static Str8 quest_answer_text(const App_Quest *q, u32 index)
{
    const Db_Question *question = &q->battery.questions[index];
    i32 chosen = q->slots[index].chosen;
    if (chosen < 0) {
        return (Str8) {0};
    }
    if (str8_equal(question->format, S8("certo_errado"))) {
        return chosen == 0 ? S8("certo") : S8("errado");
    }
    return (u32) chosen < question->alternative_count ? question->alternatives[chosen].letter
                                                      : (Str8) {0};
}

// Responder: grava a tentativa (um evento novo) com os segundos da questão e passa a mostrar a
// correção. Em falha, o aviso aparece e a questão continua aberta.
// A questão `index` da bateria aberta foi respondida com `attempt` (já gravada): a tela mostra a
// correção, e a aba e o Cronograma (o bloco da bateria) relêem o andamento.
static void quest_answered(App *app, u32 index, const Db_Attempt *attempt)
{
    App_Quest *q = &app->quest;
    Db_Question *question = &q->battery.questions[index];
    question->answered = true;
    Db_Attempt *kept = &question->attempt;
    *kept = *attempt; // os textos, para a arena da bateria (a fila grava na do quadro)
    kept->question = str8_copy(q->battery_arena, attempt->question);
    kept->answer = str8_copy(q->battery_arena, attempt->answer);
    kept->perceived = str8_copy(q->battery_arena, attempt->perceived);
    kept->context = str8_copy(q->battery_arena, attempt->context);
    kept->battery = str8_copy(q->battery_arena, attempt->battery);
    kept->at = str8_copy(q->battery_arena, attempt->at);
    question->attempt_count++;
    q->scroll_answer = index == q->current;
    q->stale = true; // a aba recarrega o andamento
    app_wrote(app, DB_DOMAIN_QUESTAO, APP_SCREEN_QUESTOES);
    if (index == q->current) {
        q->paused = false; // responder retoma o cronômetro (a próxima questão conta)
    }
}

// A fila gravou uma resposta ou uma marca que o banco ocupado tinha segurado: a bateria aberta, se
// ainda é a dela, mostra (ela não é relida do banco).
static void quest_written(App *app, const App_Write *w, const Db_Attempt *attempt)
{
    App_Quest *q = &app->quest;
    if ((w->kind != APP_WRITE_ATTEMPT && w->kind != APP_WRITE_QUESTION_MARKED) || !q->battery_ok) {
        return;
    }
    if (w->kind == APP_WRITE_ATTEMPT && !str8_equal(w->attempt.battery, quest_battery_key(q))) {
        return;
    }
    for (u32 i = 0; i < q->battery.question_count; i++) {
        Db_Question *question = &q->battery.questions[i];
        if (!str8_equal(question->key, w->text[0])) {
            continue;
        }
        if (w->kind == APP_WRITE_ATTEMPT && !question->answered) {
            quest_answered(app, i, attempt);
        } else if (w->kind == APP_WRITE_QUESTION_MARKED) {
            question->marked_at = w->flag ? str8_copy(q->battery_arena, w->text[1]) : (Str8) {0};
        }
        return;
    }
}

static void quest_answer(App *app)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr || question->answered) {
        return;
    }
    Str8 answer = quest_answer_text(q, q->current);
    Str8 now = quest_now(app);
    if (answer.len == 0) {
        return;
    }
    if (now.len == 0) {
        app_notice(app, S8("A data do sistema é inválida: a resposta não pode ser gravada."));
        return;
    }
    Db_Attempt attempt = {0};
    Str8 error = {0};
    i32 seconds = quest_question_seconds(app, q->current);
    i32 level = q->slots[q->current].difficulty; // a escolhida antes de responder
    static const char *const names[] = {"facil", "media", "dificil"};
    // A versão que a tela mostra e a dificuldade vão na mesma transação da resposta.
    Db_AttemptNew in = {
        .question = question->key,
        .version = question->version,
        .answer = answer,
        .seconds = seconds,
        .perceived = level >= 1 && level <= 3 ? str8_cstr(names[level - 1]) : (Str8) {0},
        .battery = quest_battery_key(q),
        .now = now,
    };
    App_Write write = {.kind = APP_WRITE_ATTEMPT,
                       .domain = DB_DOMAIN_QUESTAO,
                       .text = {in.question, in.answer, in.perceived, in.battery, in.now},
                       .attempt = in};
    if (app_writes_has(app, APP_WRITE_ATTEMPT, in.question)) {
        return; // a resposta desta questão já espera o banco (Enter de novo não grava duas)
    }
    if (app->writes.count > 0) {
        app_writes_push(app, &write); // atrás das outras: a ordem do dono vale
        return;
    }
    if (!db_add_attempt(app->db, q->battery_arena, &in, &attempt, &error)) {
        if (!app_write_defer(app, &write)) {
            app_notice(app, error.len > 0 ? error : S8("Não foi possível gravar a resposta."));
        }
        return;
    }
    quest_answered(app, q->current, &attempt);
}

// Responder de novo a questão mostrada: a tela a abre sem resposta (a escolha, os riscos e a
// dificuldade zerados) e a próxima resposta é uma tentativa nova; as anteriores ficam no banco.
// Só na prática: numa bateria o resultado é a primeira tentativa (D9), e repetir não o muda.
static void quest_reset(App *app)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr || !question->answered || !q->practice) {
        return;
    }
    Db_Question *mutable_question = &q->battery.questions[q->current];
    mutable_question->answered = false;
    mutable_question->attempt = (Db_Attempt) {0};
    q->slots[q->current] = (App_QuestSlot) {.chosen = -1};
    q->since_us = app->time_us; // o cronômetro da questão recomeça
    q->paused = false;
}

static void quest_set_difficulty(App *app, i32 level)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr || level < 1 || level > 3) {
        return;
    }
    if (!question->answered) {
        // Antes de responder, a escolha fica na tela e vai junto com a resposta (quest_answer).
        App_QuestSlot *slot = &q->slots[q->current];
        slot->difficulty = slot->difficulty == level ? 0 : level;
        return;
    }
    static const char *const names[] = {"facil", "media", "dificil"};
    Str8 name = str8_cstr(names[level - 1]);
    // Escolher de novo a mesma tira a escolha (o desfazer da dificuldade).
    if (str8_equal(question->attempt.perceived, name)) {
        name = (Str8) {0};
    }
    Str8 error = {0};
    if (!db_set_attempt_difficulty(app->db, q->battery_arena, question->attempt.id, name, &error)) {
        app_notice(app, error.len > 0 ? error : S8("Não foi possível gravar a dificuldade."));
        return;
    }
    q->battery.questions[q->current].attempt.perceived = name;
    q->slots[q->current].difficulty = name.len > 0 ? level : 0;
}

static void quest_toggle_marked(App *app)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr) {
        return;
    }
    bool mark = question->marked_at.len == 0;
    Str8 now = quest_now(app);
    if (mark && now.len == 0) {
        return;
    }
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_QUESTION_MARKED,
                       .domain = DB_DOMAIN_QUESTAO,
                       .text = {question->key, now},
                       .flag = mark};
    App_WriteResult result = app_write(app, &write, &error);
    if (result != APP_WRITE_OK) {
        if (result == APP_WRITE_FAILED) {
            app_notice(app, error.len > 0 ? error : S8("Não foi possível marcar a questão."));
        }
        return;
    }
    q->battery.questions[q->current].marked_at =
        mark ? str8_copy(q->battery_arena, now) : (Str8) {0};
    q->stale = true;
    app_wrote(app, DB_DOMAIN_QUESTAO, APP_SCREEN_QUESTOES);
}

// Termina a bateria (todas respondidas) e mostra o fim; a prática, que não tem resumo, volta à
// capa.
static void quest_finish(App *app)
{
    if (app->quest.practice) {
        quest_leave(app);
        return;
    }
    quest_enter(app, APP_QUEST_END);
}

// Próxima questão sem resposta depois da atual; com todas respondidas, o fim. A pulada continua
// sem resposta e fica para o fim da volta.
static void quest_next(App *app)
{
    App_Quest *q = &app->quest;
    if (!q->battery_ok) {
        return;
    }
    u32 next = quest_next_open(q, (q->current + 1u) % MAX(quest_slot_count(q), 1u));
    if (next == UINT32_MAX && q->discs_error) {
        quest_load_discs(app); // a bateria não conclui sem as discursivas: tenta reler antes
        next = quest_next_open(q, (q->current + 1u) % MAX(quest_slot_count(q), 1u));
        if (q->discs_error) {
            return;
        }
    }
    if (next == UINT32_MAX) {
        quest_finish(app);
        return;
    }
    quest_goto(app, next);
}

// Uma discursiva entra na revisão marcada, ou a curta conferida errada; a longa, só marcada (a nota
// não tem um limite de "errada" a inventar).
static bool quest_disc_reviewable(const Db_DiscursiveSummary *d)
{
    bool checked = d->state == DB_DISC_CHECKED || d->state == DB_DISC_CORRECTED;
    return d->marked_at.len > 0 ||
           (d->kind == DB_DISC_CURTA && checked && d->verdict == DB_VERDICT_WRONG);
}

// O lugar a rever (a objetiva errada ou marcada, a discursiva de quest_disc_reviewable) a partir
// de `from`, sem dar a volta, nas objetivas e nas discursivas da tira; UINT32_MAX = nenhum.
static u32 quest_next_review(const App_Quest *q, u32 from)
{
    for (u32 i = from; i < quest_slot_count(q); i++) {
        const Db_DiscursiveSummary *disc = quest_disc_slot(q, i);
        if (disc != nullptr) {
            if (quest_disc_reviewable(disc)) {
                return i;
            }
            continue;
        }
        if (i >= q->battery.question_count) {
            continue; // um lugar de discursiva sem a dela (a lista ainda não releu)
        }
        const Db_Question *question = &q->battery.questions[i];
        if (question->answered && (!question->attempt.correct || question->marked_at.len > 0)) {
            return i;
        }
    }
    return UINT32_MAX;
}

// Quantos lugares a revisão percorre (o "2 para rever nesta bateria" do resolver na revisão).
static u32 quest_review_count(const App_Quest *q)
{
    u32 n = 0;
    for (u32 i = quest_next_review(q, 0); i != UINT32_MAX; i = quest_next_review(q, i + 1u)) {
        n++;
    }
    return n;
}

// "Rever questões": o resolver, na correção da primeira errada (ou marcada) da bateria, com tudo o
// que ele mostra (o mesmo sistema das questões); a Próxima anda só entre elas e, depois da última,
// volta ao fim. Sem nenhuma, nada muda.
static void quest_open_review(App *app)
{
    App_Quest *q = &app->quest;
    if (!q->battery_ok) {
        return;
    }
    u32 first = quest_next_review(q, 0);
    if (first == UINT32_MAX) {
        return;
    }
    q->reviewing = true;
    quest_enter(app, APP_QUEST_SOLVE);
    quest_goto(app, first);
}

// "Próxima": depois de corrigida, a próxima sem resposta e, sem nenhuma, o fim; na revisão, a
// próxima a rever e, depois da última, o fim.
static void quest_advance(App *app)
{
    App_Quest *q = &app->quest;
    if (!q->reviewing) {
        quest_next(app);
        return;
    }
    u32 next = quest_next_review(q, q->current + 1u);
    if (next == UINT32_MAX) {
        q->reviewing = false;
        quest_enter(app, APP_QUEST_END);
        return;
    }
    quest_goto(app, next);
}

// A prática: as questões do tópico aberto no acervo, resolvidas como uma bateria sem chave (a
// tentativa fica fora de bateria). A já respondida aparece respondida, com a última tentativa (o
// "responder de novo" a abre para uma tentativa nova). Começa na questão `start` da lista.
static void quest_open_practice(App *app, u32 start)
{
    App_Quest *q = &app->quest;
    const Db_QuestionTopicRow *topic = quest_nav_topic(q);
    // O nome vem de home_arena, que a bateria não segura: copiado antes de fechá-la.
    Str8 title = topic != nullptr ? (topic->general ? S8("Geral") : topic->name) : S8("Prática");
    title = str8_copy(app->frame_arena, title);
    Str8 item = topic != nullptr ? str8_copy(app->frame_arena, topic->item) : (Str8) {0};
    bool general = topic != nullptr && topic->general;
    quest_close_battery(app);
    Db_QuestionList list = {0};
    Str8 error = {0};
    bool ok = app->db != nullptr;
    if (ok && item.len > 0) {
        Db_QuestionTopicRow row = {.item = item, .general = general};
        ok = quest_load_topic_questions(app, q->battery_arena, &row, &list, &error);
    } else {
        ok = false;
    }
    if (!ok || list.count == 0) {
        q->battery_error = error.len > 0 ? error : S8("Não há questões para praticar aqui.");
        quest_enter(app, APP_QUEST_SOLVE);
        return;
    }
    Str8 materia = list.questions[0].materia;
    for (u32 i = 0; i < list.count; i++) {
        Db_Question *question = &list.questions[i];
        if (!str8_equal(question->materia, materia)) {
            materia = (Str8) {0};
        }
    }
    q->battery = (Db_Battery) {
        .summary = {.title = str8_copy(q->battery_arena, title),
                    .materia = materia,
                    .total = list.count},
        .questions = list.questions,
        .question_count = list.count,
    };
    q->battery_ok = true;
    q->practice = true;
    q->opened_us = app->time_us;
    q->slots = PUSH_ARRAY(q->battery_arena, App_QuestSlot, list.count + 1u);
    for (u32 i = 0; i < list.count; i++) {
        q->slots[i].chosen = -1;
    }
    q->current = MIN(start, list.count - 1u);
    quest_enter(app, APP_QUEST_SOLVE);
}

// Pedido de app_open_battery (app.h): guarda a chave; quest_apply_request troca de tela e abre.
static void quest_request_battery(App *app, Str8 key)
{
    App_Quest *q = &app->quest;
    if (quest_keep(q->request, &q->request_len, sizeof q->request, key)) {
        q->from_other = app->state.screen != APP_SCREEN_QUESTOES;
        if (q->from_other) {
            q->origin = app->state.screen;
        }
    }
}

static void quest_destroy(App *app)
{
    App_Quest *q = &app->quest;
    quest_close_docs(app);
    arena_destroy(q->result_arena);
    arena_destroy(q->battery_arena);
    arena_destroy(q->discs_arena);
    arena_destroy(q->home_arena);
    arena_destroy(q->list_arena);
}
