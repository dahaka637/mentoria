// app_discursivas.c — a ligação das discursivas com o banco (db.h, "Questões discursivas"): a lista
// da aba, a discursiva aberta com os documentos dela, a resposta mostrada com a correção, o envio
// da folha (com as linhas que o dono viu), a reescrita, os rascunhos da sessão e o pedido de
// correção ao assistente. O desenho fica em screens/discursivas*.c; docs/design-visual.md,
// "Discursivas".

static Str8 disc_key(const App_Disc *d) { return str8(d->key, d->key_len); }

static bool disc_is_open(const App_Disc *d) { return d->key_len > 0; }

// A curta não tem folha: o campo de uma linha e a conferência na hora.
static bool disc_short(const App_Disc *d) { return d->open_ok && d->d.kind == DB_DISC_CURTA; }

// O ícone de cada tipo (a lista, a página e o bloco do Cronograma).
static App_IconId disc_kind_icon(Db_DiscursiveKind kind)
{
    switch (kind) {
    case DB_DISC_CURTA:
        return APP_ICON_SPELL_CHECK;
    case DB_DISC_DISCURSIVA:
        return APP_ICON_ALIGN_LEFT;
    case DB_DISC_REDACAO:
        return APP_ICON_PEN_NIB;
    case DB_DISC_PECA:
    case DB_DISC_KIND_COUNT:
        break;
    }
    return APP_ICON_SCALE_BALANCED;
}

// "7,25", "7,5" ou "7": uma nota em centésimos.
static Str8 disc_grade_text(Arena *arena, i32 cents)
{
    i32 whole = cents / 100;
    i32 part = cents % 100;
    if (part == 0) {
        return str8_fmt(arena, "%d", whole);
    }
    if (part % 10 == 0) {
        return str8_fmt(arena, "%d,%d", whole, part / 10);
    }
    return str8_fmt(arena, "%d,%02d", whole, part);
}

// A cor de uma nota pela fração da máxima, na régua do acerto: neutra de 70% em diante, âmbar de
// 50%, vermelha abaixo (o verde é do feito e do certo, e uma nota boa não é uma meta cumprida).
static Color disc_grade_color(const App_Theme *theme, i32 grade, i32 max)
{
    f32 f = max > 0 ? (f32) grade / (f32) max : 0.0f;
    return f >= 0.7f ? theme->text : f >= 0.5f ? theme->warn : theme->danger;
}

// O tom do selo de uma nota (app_seal): o da régua, ou nenhum (o selo neutro) no bom.
static Color disc_grade_tone(const App_Theme *theme, i32 grade, i32 max)
{
    Color c = disc_grade_color(theme, grade, max);
    return c == theme->text ? 0 : c;
}

// ---- Rascunhos ---------------------------------------------------------------------------------

// O tempo de escrita até agora (o intervalo em curso incluso).
static u64 disc_spent_us(const App *app)
{
    const App_Disc *d = &app->disc;
    u64 running = d->since_us != 0 && app->time_us > d->since_us ? app->time_us - d->since_us : 0;
    return d->spent_us + running;
}

// Os estilos do texto rico são os do banco: o mesmo byte nos dois lados.
static_assert((u32) UI_RICH_BOLD == (u32) DB_DISC_BOLD &&
              (u32) UI_RICH_ITALIC == (u32) DB_DISC_ITALIC &&
              (u32) UI_RICH_UNDERLINE == (u32) DB_DISC_UNDERLINE &&
              (u32) UI_RICH_ALIGN == (u32) DB_DISC_ALIGN &&
              (u32) UI_RICH_ALIGN_CENTER == (u32) DB_DISC_ALIGN_CENTER &&
              (u32) UI_RICH_ALIGN_END == (u32) DB_DISC_ALIGN_END &&
              (u32) UI_RICH_ALIGN_JUSTIFY == (u32) DB_DISC_ALIGN_JUSTIFY &&
              (u32) UI_RICH_INDENT == (u32) DB_DISC_INDENT);

// Guarda o que está na folha como o rascunho da aberta, no banco (migração 47), pela fila: com o
// banco ocupado, ela tenta de novo (e grava ao fechar o app). A folha vazia apaga o rascunho; a que
// não mudou desde a última vez (o texto e o tempo) não grava de novo: sair depois de pensar sem
// digitar guarda o tempo (voltava ao da última gravação). A discursiva de um simulado tem o
// rascunho dela na sessão (sim_essay_save).
static void disc_draft_keep(App *app)
{
    App_Disc *d = &app->disc;
    u64 seconds = MIN(disc_spent_us(app) / 1000000u, 86400u);
    if (!disc_is_open(d) || !d->writing || !d->edit_ready || d->exam ||
        (d->draft_kept && d->edit.revision == d->draft_revision && seconds == d->draft_seconds)) {
        return;
    }
    Str8 text = ui_text_edit_text(&d->edit);
    App_Write write = {
        .kind = APP_WRITE_DISC_DRAFT,
        .domain = DB_DOMAIN_COUNT, // nenhuma tela mostra o rascunho além da própria folha
        .text = {disc_key(d), text, str8(d->edit.style, text.len), app_now_iso(app)},
        .number = (i64) seconds,
        .paragraph = d->edit.first_paragraph,
    };
    Str8 error = {0};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        d->draft_state = APP_DISC_DRAFT_FAILED;
        app_notice_write_failure(app, error);
        return;
    }
    d->draft_state = text.len == 0                ? APP_DISC_DRAFT_NONE // a folha vazia apaga
                     : result == APP_WRITE_QUEUED ? APP_DISC_DRAFT_QUEUED
                                                  : APP_DISC_DRAFT_SAVED;
    d->draft_kept = true;
    d->draft_revision = d->edit.revision;
    d->draft_seconds = seconds;
}

// O passo do quadro: o rascunho da folha aberta, 2 s depois da última mudança.
static void disc_draft_tick(App *app)
{
    App_Disc *d = &app->disc;
    if (!d->writing || !d->edit_ready || d->exam) {
        return;
    }
    // A fila gravou o rascunho (o banco voltou): agora ele está salvo. Enquanto espera, o quadro
    // volta no prazo da fila (a gravação do rascunho não acorda tela nenhuma sozinha).
    if (d->draft_state == APP_DISC_DRAFT_QUEUED) {
        if (app_writes_has(app, APP_WRITE_DISC_DRAFT, disc_key(d))) {
            app_wake_at(app, app->time_us + APP_WRITES_RETRY_US);
        } else {
            d->draft_state = APP_DISC_DRAFT_SAVED;
        }
    }
    if (d->edit.revision != d->draft_seen) {
        d->draft_seen = d->edit.revision;
        d->draft_changed_us = app->time_us;
        if (d->send_warning && d->edit.revision != d->under_revision) {
            d->send_error = (Str8) {0}; // o aviso do mínimo era do texto de antes
            d->send_warning = false;
        }
    }
    if (d->edit.revision != d->draft_revision || !d->draft_kept) {
        if (app->time_us >= d->draft_changed_us + APP_DISC_DRAFT_US) {
            disc_draft_keep(app);
        } else {
            app_wake_at(app, d->draft_changed_us + APP_DISC_DRAFT_US);
        }
    }
}

// ---- A resposta mostrada -----------------------------------------------------------------------

static void disc_close_answer(App *app)
{
    App_Disc *d = &app->disc;
    if (d->doc_correction != nullptr) {
        app_doc_close(d->doc_correction);
        d->doc_correction = nullptr;
    }
    for (u32 i = 0; i < APP_DISC_MARKS_MAX; i++) {
        if (d->doc_marks[i] != nullptr) {
            app_doc_close(d->doc_marks[i]);
            d->doc_marks[i] = nullptr;
        }
    }
    arena_clear(d->answer_arena);
    d->answer = (Db_DiscursiveAnswer) {0};
    d->answer_ok = false;
    d->answer_error = (Str8) {0};
    d->answer_id = 0;
    d->send_error = (Str8) {0};
    d->mark_hot = -1;
    d->mark_pick = -1;
    d->sel = (App_DiscSel) {0};
    d->marks_hidden = false;
}

// Lê a resposta `id` com a correção e abre os documentos dela.
static void disc_load_answer(App *app, i64 id)
{
    App_Disc *d = &app->disc;
    disc_close_answer(app);
    d->answer_id = id;
    if (id <= 0 || app->db == nullptr) {
        return;
    }
    bool found = false;
    Str8 error = {0};
    if (!db_load_discursive_answer(app->db, d->answer_arena, id, &d->answer, &found, &error) ||
        !found) {
        d->answer = (Db_DiscursiveAnswer) {0};
        d->answer_error = error.len > 0 ? error : S8("A resposta não existe mais.");
        LOG_ERROR("%.*s", (int) d->answer_error.len, (const char *) d->answer_error.data);
        return;
    }
    d->answer_ok = true;
    const Db_DiscursiveAnswer *a = &d->answer;
    if (a->state != DB_DISC_CORRECTED) {
        return;
    }
    if (a->document.len > 0) {
        d->doc_correction = app_doc_open(
            app, str8_fmt(app->frame_arena, "discursiva-correcao/%lld", (long long) id),
            a->document, nullptr, 0, APP_DOC_SANS | APP_DOC_ANCHORS_OUT);
    }
    for (u32 i = 0; i < a->mark_count && i < APP_DISC_MARKS_MAX; i++) {
        if (a->marks[i].comment.len > 0) {
            d->doc_marks[i] =
                app_doc_open(app,
                             str8_fmt(app->frame_arena, "discursiva-apontamento/%lld/%u",
                                      (long long) id, a->marks[i].number),
                             a->marks[i].comment, nullptr, 0, APP_DOC_SANS | APP_DOC_SMALL);
        }
    }
}

// ---- A discursiva aberta -----------------------------------------------------------------------

static void disc_close(App *app)
{
    App_Disc *d = &app->disc;
    disc_draft_keep(app);
    disc_close_answer(app);
    App_Doc **docs[] = {&d->doc_statement, &d->doc_base, &d->doc_standard};
    for (u32 i = 0; i < ARRAY_COUNT(docs); i++) {
        if (*docs[i] != nullptr) {
            app_doc_close(*docs[i]);
            *docs[i] = nullptr;
        }
    }
    arena_clear(d->open_arena);
    arena_clear(d->edit_arena);
    d->d = (Db_Discursive) {0};
    d->open_ok = false;
    d->open_error = (Str8) {0};
    d->key_len = 0;
    d->writing = false;
    d->edit_ready = false;
    d->spent_us = 0;
    d->since_us = 0;
    d->sheet_lines = 0;
    d->standard_open = false;
    d->statement_open = false;
    d->draft_error = (Str8) {0};
}

// Começa a escrever: a folha (ou a caixa da curta) com `text` e a formatação dele (nullptr = o
// texto simples), e o relógio a partir de `spent`. As duas são texto rico: a curta, com Enter que
// responde (Shift+Enter quebra a linha). `kept`: o texto já é o rascunho guardado (o lido do banco,
// ou a folha vazia); a reescrita, que começa da resposta, ainda não é, e grava sem esperar uma
// mudança.
static void disc_start_writing(App *app, Str8 text, const u8 *style, u8 first_paragraph, u64 spent,
                               bool kept)
{
    App_Disc *d = &app->disc;
    d->perceived = 0; // a dificuldade da resposta nova se escolhe de novo
    if (!d->edit_ready) {
        // Enter quebra a linha também na curta: envia o botão ou Ctrl+Enter.
        ui_text_edit_init_rich(&d->edit, d->edit_arena, disc_short(d) ? 2000u : APP_DISC_TEXT_MAX);
        d->edit_ready = true;
    }
    ui_text_edit_set_rich(&d->edit, text, style, first_paragraph);
    d->writing = true;
    // O que a folha começa mostrando, se já está guardado, só grava de novo com uma mudança
    // (disc_draft_tick) ou com mais tempo, ao sair (disc_draft_keep).
    d->draft_kept = kept;
    d->draft_state = kept && text.len > 0 ? APP_DISC_DRAFT_SAVED : APP_DISC_DRAFT_NONE;
    d->draft_revision = d->edit.revision;
    d->draft_seen = d->edit.revision;
    d->draft_seconds = spent / 1000000u;
    d->spent_us = spent;
    d->since_us = app->time_us;
    d->send_error = (Str8) {0};
    d->send_warning = false;
    d->under_warned = false;
    d->focus_sheet = true;
    d->mark_hot = -1;
    d->mark_pick = -1;
}

// Lê a discursiva aberta de novo (outro processo gravou, ou o app enviou): a questão, a lista das
// respostas e a mostrada (`show`; 0 = a última). A escrita em curso fica como está.
static void disc_reload(App *app, i64 show)
{
    App_Disc *d = &app->disc;
    d->stale = false;
    App_Doc **docs[] = {&d->doc_statement, &d->doc_base, &d->doc_standard};
    for (u32 i = 0; i < ARRAY_COUNT(docs); i++) {
        if (*docs[i] != nullptr) {
            app_doc_close(*docs[i]);
            *docs[i] = nullptr;
        }
    }
    arena_clear(d->open_arena);
    d->d = (Db_Discursive) {0};
    d->open_ok = false;
    d->open_error = (Str8) {0};
    if (app->db == nullptr) {
        return;
    }
    bool found = false;
    Str8 error = {0};
    Str8 key = str8_copy(d->open_arena, disc_key(d));
    if (!db_load_discursive(app->db, d->open_arena, key, &d->d, &found, &error) || !found) {
        d->d = (Db_Discursive) {0};
        d->open_error = error.len > 0 ? error : S8("A discursiva não está mais no edital.");
        LOG_ERROR("%.*s", (int) d->open_error.len, (const char *) d->open_error.data);
        disc_close_answer(app);
        return;
    }
    d->open_ok = true;
    const Db_Discursive *q = &d->d;
    Str8 doc_key = str8_fmt(app->frame_arena, "discursiva/%.*s/%u", (int) key.len,
                            (const char *) key.data, q->version);
    d->doc_statement = app_doc_open(app, doc_key, q->statement, nullptr, 0, APP_DOC_SANS);
    if (q->base_markdown.len > 0) {
        d->doc_base = app_doc_open(app,
                                   str8_fmt(app->frame_arena, "%.*s/texto-base", (int) doc_key.len,
                                            (const char *) doc_key.data),
                                   q->base_markdown, nullptr, 0, APP_DOC_SANS);
    }
    if (q->standard.len > 0) {
        d->doc_standard = app_doc_open(app,
                                       str8_fmt(app->frame_arena, "%.*s/padrao", (int) doc_key.len,
                                                (const char *) doc_key.data),
                                       q->standard, nullptr, 0, APP_DOC_SANS);
    }
    // A mostrada: a pedida, se ainda é desta discursiva; senão, a última.
    i64 target = 0;
    for (u32 i = 0; i < q->attempt_count; i++) {
        if (q->attempts[i].id == show) {
            target = show;
        }
    }
    if (target == 0 && q->attempt_count > 0) {
        target = q->attempts[q->attempt_count - 1].id;
    }
    disc_load_answer(app, target);
}

// Abre a discursiva `key`: a última resposta, ou a folha (com o rascunho da sessão) se ainda não
// há resposta.
static void disc_open(App *app, Str8 key)
{
    App_Disc *d = &app->disc;
    disc_close(app);
    if (key.len == 0 || key.len > sizeof d->key) {
        return;
    }
    memcpy(d->key, key.data, key.len);
    d->key_len = (u8) key.len;
    d->scroll_top = true;
    disc_reload(app, 0);
    if (!d->open_ok) {
        return;
    }
    d->standard_open = d->d.kind == DB_DISC_CURTA; // a explicação é o retorno da curta
    // O rascunho: o que espera na fila (o banco estava ocupado), senão o do banco.
    Db_DiscDraft draft = {0};
    bool has_draft = false;
    const App_Write *pending = app_writes_last(app, APP_WRITE_DISC_DRAFT, key);
    if (pending != nullptr) {
        draft = (Db_DiscDraft) {.text = pending->text[1],
                                .style = pending->text[2].len > 0 ? (u8 *) pending->text[2].data
                                                                  : nullptr,
                                .first_paragraph = pending->paragraph,
                                .seconds = (i32) pending->number};
        has_draft = str8_trim(draft.text).len > 0;
    } else {
        Str8 error = {0};
        if (!db_disc_draft_load(app->db, app->frame_arena, key, &draft, &has_draft, &error)) {
            // Não ler não é não ter: a folha não abre vazia por cima de um rascunho que existe. A
            // página mostra o erro e "Tentar de novo".
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
            d->draft_error =
                str8_copy(d->open_arena, error.len > 0 ? error : S8("erro ao ler o rascunho"));
            return;
        }
    }
    if (d->d.attempt_count == 0 || has_draft) {
        disc_start_writing(app, has_draft ? draft.text : (Str8) {0},
                           has_draft ? draft.style : nullptr, has_draft ? draft.first_paragraph : 0,
                           has_draft ? (u64) draft.seconds * 1000000u : 0, true);
        d->focus_sheet = d->d.attempt_count == 0; // a primeira vez, a folha já recebe o teclado
    }
}

// Abre a discursiva `key` mostrando a resposta `answer` (a de uma sessão de simulado), não a última
// nem o rascunho: a leitura do que produziu aquela nota (a revisão do resultado abria a resposta
// mais nova, feita depois no treino). O rascunho fica no banco.
static void disc_open_answer(App *app, Str8 key, i64 answer)
{
    App_Disc *d = &app->disc;
    disc_open(app, key);
    if (answer <= 0 || !d->open_ok) {
        return;
    }
    d->writing = false;
    d->since_us = 0;
    disc_reload(app, answer);
}

// ---- Enviar ------------------------------------------------------------------------------------

// ---- A marca para revisão e a dificuldade sentida -----------------------------------------------

static const Str8 DISC_PERCEIVED[3] = {APP_STR8_INIT("facil"), APP_STR8_INIT("media"),
                                       APP_STR8_INIT("dificil")};

// A dificuldade `name` na resposta `id` (pela fila, se o banco está ocupado); true se gravou agora.
static bool disc_write_perceived(App *app, i64 id, Str8 name)
{
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_DISC_PERCEIVED,
                       .domain = DB_DOMAIN_QUESTAO,
                       .text = {name},
                       .number = id};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        app_notice_write_failure(app, error);
    } else if (result == APP_WRITE_OK) {
        app_wrote(app, DB_DOMAIN_QUESTAO, APP_SCREEN_QUESTOES);
    }
    return result == APP_WRITE_OK;
}

// A dificuldade sentida, como nas objetivas: escrevendo (ou sem resposta), fica para a próxima
// resposta; com uma resposta mostrada, grava nela. A mesma de novo desfaz.
static void disc_set_difficulty(App *app, i32 level)
{
    App_Disc *d = &app->disc;
    if (!d->open_ok || level < 1 || level > 3) {
        return;
    }
    if (d->writing || !d->answer_ok) {
        d->perceived = d->perceived == level ? 0 : (u8) level;
        return;
    }
    Str8 name = str8_equal(d->answer.perceived, DISC_PERCEIVED[level - 1])
                    ? (Str8) {0}
                    : DISC_PERCEIVED[level - 1];
    if (disc_write_perceived(app, d->answer_id, name)) {
        d->answer.perceived = name; // um dos textos estáticos (ou vazio)
    }
}

// Marca ou desmarca a discursiva aberta para revisão.
static void disc_toggle_marked(App *app)
{
    App_Disc *d = &app->disc;
    if (!d->open_ok) {
        return;
    }
    bool mark = d->d.marked_at.len == 0;
    Str8 now = quest_now(app);
    if (mark && now.len == 0) {
        app_notice(app, S8("A data do sistema é inválida: a marca não foi gravada."));
        return;
    }
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_DISC_MARKED,
                       .domain = DB_DOMAIN_QUESTAO,
                       .text = {d->d.key, now},
                       .flag = mark};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        app_notice_write_failure(app, error);
    } else if (result == APP_WRITE_OK) {
        app_wrote(app, DB_DOMAIN_QUESTAO, APP_SCREEN_QUESTOES);
        app->quest.stale = true; // a lista da aba relê
        app->quest.discs_stale = true;
        d->d.marked_at = mark ? str8_copy(d->open_arena, now) : (Str8) {0};
    }
}

// O texto como vai para o banco: sem os espaços e as quebras do fim. Com as linhas da folha (o
// começo de cada uma no último quadro), as que começam depois dele saem.
static Str8 disc_trimmed(Str8 text)
{
    while (text.len > 0 && (text.data[text.len - 1] == ' ' || text.data[text.len - 1] == '\n')) {
        text.len--;
    }
    return text;
}

// Envia a folha (ou a curta): a resposta nova é gravada, a lista e a discursiva relidas, e a tela
// mostra a enviada. Em falha (o banco ocupado, a data do sistema), o texto fica na folha.
static void disc_send(App *app, UI_Id sheet, const UI_TextStyle *sheet_style)
{
    App_Disc *d = &app->disc;
    if (!d->open_ok || !d->writing || !d->edit_ready) {
        return;
    }
    d->send_warning = false; // só o aviso do mínimo, abaixo, é âmbar
    Str8 text = disc_trimmed(ui_text_edit_text(&d->edit));
    if (str8_trim(text).len == 0) {
        d->send_error = S8("Escreva a resposta antes de enviar.");
        return;
    }
    Str8 now = quest_now(app);
    if (now.len == 0) {
        d->send_error = S8("A data do sistema é inválida: a resposta não pode ser gravada.");
        return;
    }
    u32 *lines = nullptr;
    u32 count = 0;
    static const u32 one_line[] = {0};
    if (disc_short(d)) {
        lines = (u32 *) one_line;
        count = 1;
    } else {
        count =
            ui_text_field_lines(app->ui, sheet, &d->edit, sheet_style, app->frame_arena, &lines);
        while (count > 1 && lines[count - 1] >= text.len) {
            count--; // as linhas vazias do fim, que o corte tirou
        }
        if (count == 0) {
            d->send_error = S8("A folha ainda não foi desenhada: tente de novo.");
            return;
        }
        if (d->d.lines_max > 0 && count > (u32) d->d.lines_max) {
            d->send_error = str8_fmt(
                d->answer_arena, "A resposta tem %u linhas e a folha, %d: corte antes de enviar.",
                count, d->d.lines_max);
            d->send_warning = false;
            d->under_warned = false;
            return;
        }
        // Abaixo do mínimo: a banca zera. O primeiro Enviar avisa; o segundo manda assim mesmo,
        // se o texto ainda é o avisado (mudou: avisa de novo).
        bool confirmed = d->under_warned && d->under_revision == d->edit.revision;
        if (d->d.lines_min > 0 && count < (u32) d->d.lines_min && !confirmed) {
            d->send_error = str8_fmt(d->answer_arena,
                                     "A resposta tem %u %s e o mínimo é %d: abaixo dele, a banca "
                                     "zera. Envie de novo para mandar assim mesmo.",
                                     count, count == 1 ? "linha" : "linhas", d->d.lines_min);
            d->send_warning = true;
            d->under_warned = true;
            d->under_revision = d->edit.revision;
            return;
        }
    }
    i64 id = 0;
    Db_Verdict checked = DB_VERDICT_NONE;
    Str8 error = {0};
    i32 seconds = (i32) MIN(disc_spent_us(app) / QUEST_SECOND_US, 86400u);
    if (!db_discursive_answer_add(app->db, app->frame_arena, disc_key(d), d->d.version, text,
                                  d->edit.style, d->edit.first_paragraph, lines, count, seconds,
                                  now, &id, &checked, &error)) {
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        // O erro em linguagem de gente, e o que importa: a resposta não se perdeu (a recusa da
        // versão mudada, do banco, já diz que o texto continua na folha).
        Str8 reason = app_user_message(
            app->frame_arena, error.len > 0 ? error : S8("não foi possível gravar a resposta"));
        d->send_error =
            str8_find(reason, S8("folha"), 0) < reason.len
                ? str8_copy(d->answer_arena, reason)
                : str8_fmt(d->answer_arena, "%.*s. A resposta continua na folha: envie de novo.",
                           (int) reason.len, (const char *) reason.data);
        d->send_warning = false;
        return;
    }
    // Enviada: o rascunho saiu junto no banco (e o que esperava na fila perde a razão), e a tela
    // mostra a resposta nova (a curta, já conferida).
    app_writes_drop(app, APP_WRITE_DISC_DRAFT, disc_key(d));
    if (d->perceived > 0) {
        (void) disc_write_perceived(app, id, DISC_PERCEIVED[d->perceived - 1]);
        d->perceived = 0;
    }
    d->writing = false;
    d->since_us = 0;
    d->spent_us = 0;
    app->quest.stale = true;       // a lista da aba relê o estado
    app->quest.discs_stale = true; // e a bateria que a mostra, a tira
    disc_reload(app, id);
    d->scroll_top = true;
}

// ---- Reescrever e responder de novo -------------------------------------------------------------

static void disc_rewrite(App *app)
{
    App_Disc *d = &app->disc;
    if (!d->open_ok) {
        return;
    }
    Str8 text = d->answer_ok ? d->answer.text : (Str8) {0};
    disc_start_writing(app, text, d->answer_ok ? d->answer.style : nullptr,
                       d->answer_ok ? d->answer.first_paragraph : 0, 0, text.len == 0);
    d->scroll_top = true;
}

// Larga a escrita (o rascunho fica guardado) e volta à resposta mostrada.
static void disc_discard(App *app)
{
    App_Disc *d = &app->disc;
    disc_draft_keep(app);
    d->writing = false;
    d->since_us = 0;
    d->send_error = (Str8) {0};
}

// ---- A curta marcada pelo dono ------------------------------------------------------------------

// O dono marca a curta mostrada como certa ou errada (quando a conferência do app errou).
static void disc_set_verdict(App *app, bool right)
{
    App_Disc *d = &app->disc;
    if (!d->open_ok || !d->answer_ok || d->d.kind != DB_DISC_CURTA) {
        return;
    }
    Str8 now = quest_now(app);
    if (now.len == 0) {
        app_notice(app, S8("A data do sistema é inválida: a marcação não foi gravada."));
        return;
    }
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_DISC_CHECKED,
                       .domain = DB_DOMAIN_QUESTAO,
                       .text = {now},
                       .number = d->answer_id,
                       .flag = right};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        app_notice_write_failure(app, error);
    } else if (result == APP_WRITE_OK) {
        app_wrote(app, DB_DOMAIN_QUESTAO, APP_SCREEN_QUESTOES);
        app->quest.stale = true; // a lista da aba relê o estado
        app->quest.discs_stale = true;
        disc_reload(app, d->answer_id);
    }
}

// ---- O pedido de correção ao assistente ---------------------------------------------------------

static void disc_ask(App *app)
{
    App_Disc *d = &app->disc;
    // A curta não passa pelo agente: o app confere e o dono marca (disc_set_verdict).
    if (!d->open_ok || !d->answer_ok || d->d.kind == DB_DISC_CURTA) {
        return;
    }
    Arena *arena = app->frame_arena;
    const Db_Discursive *q = &d->d;
    Str8 kind = db_discursive_kind_label(q->kind);
    app_assistant_propose(
        app,
        &(App_AssistSuggestion) {
            .title = S8("Pedir a correção ao agente?"),
            .text = S8("O agente corrige pela grade da questão: a nota, os apontamentos no seu "
                       "texto e uma explicação. A correção aparece aqui."),
            .action = S8("Corrigir agora"),
            .prompt = str8_fmt(
                arena,
                "Corrija a resposta %lld do dono à discursiva \"%.*s\" (%.*s, chave %.*s). Leia "
                "com `mentoria-agente resposta %lld`, siga brain/API/conteudo/discursivas.md "
                "(\"Corrigir uma resposta\"), valide e importe a correção. Ao terminar, "
                "reconfira a correção com a ficha de conferência (brain/fichas/correcao.md).",
                (long long) d->answer_id, (int) q->title.len, (const char *) q->title.data,
                (int) kind.len, (const char *) kind.data, (int) q->key.len,
                (const char *) q->key.data, (long long) d->answer_id),
            .icon = APP_ICON_HIGHLIGHTER,
        });
}

// ---- O ciclo ------------------------------------------------------------------------------------

// Pede para abrir a discursiva `key` no quadro seguinte (a lista, ou outra tela).
static void disc_request_open(App *app, Str8 key)
{
    App_Disc *d = &app->disc;
    if (key.len == 0 || key.len > sizeof d->act_key) {
        return;
    }
    memcpy(d->act_key, key.data, key.len);
    d->act_key_len = (u8) key.len;
    d->act_answer = 0;
    d->act = APP_DISC_ACT_OPEN;
    app->quest.home_scroll = -1.0f; // a linha do acervo guarda a rolagem depois de pedir
    d->from_other = app->state.screen != APP_SCREEN_QUESTOES;
    if (d->from_other) {
        d->origin = app->state.screen;
    }
}

static void disc_destroy(App *app)
{
    App_Disc *d = &app->disc;
    disc_close(app);
    arena_destroy(d->open_arena);
    arena_destroy(d->answer_arena);
    arena_destroy(d->edit_arena);
}
