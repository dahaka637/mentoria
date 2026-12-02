// simulados_discursivas.c — Simulados: as discursivas da prova. Elas vêm depois das objetivas, numa
// seção "Discursivas" com uma linha por questão ("Questão 36 · Redação · 20 pontos", o título e o
// andamento: "Em branco" ou "Rascunho · 12 linhas"); escrever abre a página da discursiva dentro da
// prova (App.disc, `embedded` e `exam`: a escrita, sem Enviar nem conferência), na coluna dela, com
// "Voltar à prova" em cima e o relógio da prova embaixo. O que o dono escreve é o rascunho da
// sessão: gravado a cada 2 s de mudança, ao voltar à prova e antes da entrega
// (db_simulado_save_draft); a entrega faz dele a resposta.

static constexpr u64 SIM_ESSAY_SAVE_US = 2000000u; // o intervalo do rascunho enquanto o texto muda

// A discursiva aberta na prova (índice em prova.essays); -1 = nenhuma.
static i32 sim_essay_index(const App_Sim *s) { return (i32) s->essay_slot - 1; }

// O rascunho tem texto (fora os espaços e as quebras): a discursiva está preenchida.
static bool sim_essay_filled(const Db_SimuladoEssay *e) { return str8_trim(e->text).len > 0; }

// O rascunho da folha aberta na prova, pronto para gravar: o texto, as linhas da folha, o tempo
// gasto e o instante. Depois do limite (o sistema suspenso com a folha por gravar: o texto é de
// antes dele), o instante é o do limite, que o banco aceita; com o de agora, recusado sempre, a
// entrega esperaria para sempre por ele.
typedef struct Sim_EssayDraft {
    Db_SimuladoEssay *essay;
    Str8 text;
    u32 *lines;
    u32 count;
    i32 seconds;
    Str8 now;
} Sim_EssayDraft;

static Sim_EssayDraft sim_essay_draft(App *app)
{
    App_Sim *s = &app->sim;
    App_Disc *d = &app->disc;
    Sim_EssayDraft draft = {.essay = &s->prova.essays[sim_essay_index(s)]};
    draft.text = ui_text_edit_text(&d->edit);
    static const u32 one_line[] = {0};
    if (draft.essay->kind != DB_DISC_CURTA) {
        UI_TextStyle sheet = disc_sheet_text(app);
        draft.count = ui_text_field_lines(app->ui, disc_sheet_id(), &d->edit, &sheet,
                                          app->frame_arena, &draft.lines);
    }
    if (draft.count == 0) { // a curta, ou a folha ainda não desenhada
        draft.lines = (u32 *) one_line;
        draft.count = 1;
    }
    draft.seconds = (i32) MIN(disc_spent_us(app) / QUEST_SECOND_US, 86400u);
    draft.now = sim_wall_seconds(app->local) > s->deadline_s && s->prova.deadline.len > 0
                    ? s->prova.deadline
                    : sim_now_text(app);
    return draft;
}

// A folha aberta na prova com algo por gravar (o índice dela, ou -1): o texto mudou, ou o tempo de
// escrita passou do gravado (ler sem digitar e voltar à prova perdia o tempo).
static i32 sim_essay_dirty(const App *app, bool force)
{
    const App_Sim *s = &app->sim;
    const App_Disc *d = &app->disc;
    i32 index = sim_essay_index(s);
    if (index < 0 || !s->has_prova || (u32) index >= s->prova.essay_count || !d->edit_ready) {
        return -1;
    }
    i32 seconds = (i32) MIN(disc_spent_us(app) / QUEST_SECOND_US, 86400u);
    if (!force && d->edit.revision == s->essay_revision &&
        seconds == s->prova.essays[index].seconds) {
        return -1;
    }
    return index;
}

// Grava o rascunho da discursiva aberta, se o texto mudou desde a última gravação (ou `force`), e
// deixa a cópia da prova (o andamento das linhas da seção) igual a ele. false: o banco recusou (o
// texto continua na folha; quem fecha a folha ou entrega espera, e a próxima tentativa vem 2 s
// depois, sem prender cada quadro na trava).
static bool sim_essay_save(App *app, bool force)
{
    App_Sim *s = &app->sim;
    App_Disc *d = &app->disc;
    if (sim_essay_dirty(app, force) < 0) {
        return true;
    }
    Sim_EssayDraft draft = sim_essay_draft(app);
    Db_SimuladoEssay *e = draft.essay;
    Str8 error = {0};
    if (!db_simulado_save_draft(app->db, app->frame_arena, s->prova.id, e->key, draft.text,
                                d->edit.style, d->edit.first_paragraph, draft.lines, draft.count,
                                draft.seconds, draft.now, &error)) {
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
        s->essay_saved_us = app->time_us; // a próxima tentativa, 2 s depois (sim_essay_tick)
        s->essay_save_failed = true;
        return false;
    }
    s->essay_revision = d->edit.revision;
    s->essay_saved_us = app->time_us;
    s->essay_save_failed = false;
    // A cópia da prova fica igual ao gravado: o texto e a formatação dele (um byte por byte do
    // texto), que a folha reaberta lê; com a formatação de antes, um texto maior a leria além do
    // fim.
    e->text = str8_copy(s->run_arena, draft.text);
    e->style = nullptr;
    if (d->edit.style != nullptr && draft.text.len > 0) {
        e->style = PUSH_ARRAY_NO_ZERO(s->run_arena, u8, draft.text.len);
        memcpy(e->style, d->edit.style, draft.text.len);
    }
    e->first_paragraph = d->edit.first_paragraph;
    e->seconds = draft.seconds;
    e->lines = str8_trim(draft.text).len > 0 ? draft.count : 0;
    return true;
}

// Na saída do app: o rascunho da folha aberta na prova vai para a fila (com o banco ocupado, ela
// tenta de novo e, no fim, o arquivo de recuperação), como o da discursiva comum (disc_draft_keep);
// sem isso, o texto desde a última gravação se perdia.
static void sim_essay_keep(App *app)
{
    App_Disc *d = &app->disc;
    if (!d->exam || sim_essay_dirty(app, false) < 0) {
        return;
    }
    Sim_EssayDraft draft = sim_essay_draft(app);
    App_Write write = {
        .kind = APP_WRITE_SIM_DRAFT,
        .domain = DB_DOMAIN_COUNT, // nenhuma tela mostra o rascunho além da própria folha
        .number = app->sim.prova.id,
        .text = {draft.essay->key, draft.text,
                 d->edit.style != nullptr ? str8(d->edit.style, draft.text.len) : (Str8) {0},
                 draft.now, str8((const u8 *) draft.lines, (u64) draft.count * sizeof(u32)),
                 str8_fmt(app->frame_arena, "%d", draft.seconds)},
        .paragraph = d->edit.first_paragraph,
    };
    Str8 error = {0};
    if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
        LOG_ERROR("o rascunho da discursiva do simulado não gravou: %.*s", (int) error.len,
                  (const char *) error.data);
    }
}

// Fecha a discursiva aberta na prova (o rascunho gravado antes) e volta à página da prova, na
// seção das discursivas. false: o rascunho não gravou (o banco ocupado) e a folha fica aberta, com
// o texto; a entrega e a troca de discursiva esperam.
static bool sim_essay_close(App *app)
{
    App_Sim *s = &app->sim;
    App_Disc *d = &app->disc;
    if (s->essay_slot == 0) {
        return true;
    }
    if (d->exam) { // ainda é a dela (outra tela não abriu outra discursiva por cima)
        if (!sim_essay_save(app, false)) {
            // "Em uso" só quando é (qualquer falha se dizia ocupação).
            if (db_last_failure(app->db) == DB_FAILURE_BUSY) {
                app_notice_icon(app,
                                S8("O banco está em uso por outro programa: a folha fica aberta "
                                   "até o rascunho ser gravado."),
                                APP_ICON_HOURGLASS);
            } else {
                app_notice(app, S8("O rascunho não foi gravado: a folha fica aberta, com o texto, "
                                   "e a gravação é tentada de novo."));
            }
            return false;
        }
        disc_close(app);
        d->embedded = false;
        d->exam = false;
    }
    s->essay_slot = 0;
    s->scroll_essays = true;
    return true;
}

// Abre a discursiva `index` da prova para escrever, com o rascunho da sessão (o texto, a
// formatação e o tempo já gasto).
static void sim_essay_open(App *app, u32 index)
{
    App_Sim *s = &app->sim;
    App_Disc *d = &app->disc;
    if (!s->has_prova || index >= s->prova.essay_count || s->paused_s > 0) {
        return;
    }
    if (!sim_essay_close(app)) {
        return; // a folha aberta ainda não gravou: a outra espera
    }
    const Db_SimuladoEssay *e = &s->prova.essays[index];
    disc_open(app, e->key);
    if (!d->open_ok) {
        disc_close(app);
        app_notice(app, S8("A discursiva não existe mais."));
        return;
    }
    d->embedded = true;
    d->exam = true;
    d->from_other = false;
    disc_start_writing(app, e->text, e->style, e->first_paragraph,
                       (u64) e->seconds * QUEST_SECOND_US, true); // o simulado guarda o dele
    s->essay_slot = index + 1u;
    s->essay_revision = d->edit.revision;
    s->essay_saved_us = app->time_us;
    s->essay_save_failed = false;
    s->essay_scroll_top = true;
}

// O passo do quadro: o rascunho da discursiva aberta, 2 s depois da última gravação se mudou.
static void sim_essay_tick(App *app)
{
    App_Sim *s = &app->sim;
    if (s->essay_slot > 0 && app->disc.exam && app->disc.edit_ready &&
        app->disc.edit.revision != s->essay_revision &&
        app->time_us >= s->essay_saved_us + SIM_ESSAY_SAVE_US) {
        sim_essay_save(app, false);
    }
}

// "Questão 36 · Redação · 20 pontos".
static Str8 sim_essay_head(Arena *arena, const Db_SimuladoEssay *e)
{
    Str8 kind = db_discursive_kind_label(e->kind);
    Str8 points = disc_grade_text(arena, e->value_cents);
    return str8_fmt(arena, "Questão %u · %.*s · %.*s %s", e->ordinal, SIM_S(kind), SIM_S(points),
                    e->value_cents == 100 ? "ponto" : "pontos");
}

// As discursivas preenchidas da prova (para o rodapé e o gabarito).
static u32 sim_essays_filled(const Db_SimuladoSession *session)
{
    u32 n = 0;
    for (u32 i = 0; i < session->essay_count; i++) {
        n += sim_essay_filled(&session->essays[i]) ? 1u : 0u;
    }
    return n;
}

// A geometria de uma linha de discursiva (a prova e o resultado): o título inteiro em até três
// linhas (Medium 16) e o metadado embaixo, a partir de x 44; à direita, `reserve` dp fixos (a seta)
// e `side` dp do que desce para uma linha própria, alinhada à direita, quando sobrariam menos de
// 240 dp ao texto. Uma linha: 72 dp; o que fica à direita no meio da primeira.
typedef struct Sim_EssayRow {
    f32 text_w;
    u32 lines;
    f32 height;
    f32 side_y; // o centro do que fica à direita
    f32 meta_y; // a linha de base do metadado
} Sim_EssayRow;

static constexpr f32 SIM_ESSAY_TEXT_X = 44.0f;

static Sim_EssayRow sim_essay_row(const App *app, Str8 title, f32 width, f32 reserve, f32 side)
{
    f32 inline_w = width - reserve - side - SIM_ESSAY_TEXT_X;
    bool stacked = inline_w < 240.0f;
    Sim_EssayRow r = {.text_w = stacked ? width - reserve - SIM_ESSAY_TEXT_X : inline_w};
    r.lines = quest_title_lines(app, title, r.text_w);
    f32 extra = QUEST_ROW_LINE * (f32) (r.lines - 1u);
    r.meta_y = 52.0f + extra;
    r.height = 72.0f + extra + (stacked ? 40.0f : 0.0f);
    r.side_y = stacked ? 82.0f + extra : 36.0f;
    return r;
}

// O ícone do tipo, o título e o metadado de uma linha de discursiva.
static void sim_essay_row_texts(App *app, const Sim_EssayRow *r, const Db_SimuladoEssay *e,
                                Str8 meta)
{
    app_icon(app, app->icons[disc_kind_icon(e->kind)], 18.0f, app->theme->text, 18.0f, 36.0f);
    quest_row_title(app, e->title, r->lines, SIM_ESSAY_TEXT_X, 33.0f, r->text_w);
    app_text_box(app, meta, &app->text.row_meta, SIM_ESSAY_TEXT_X, r->meta_y, r->text_w,
                 UI_ALIGN_START);
}

// A seção "Discursivas" da prova: uma linha de 72 dp (ou mais, com o título medido) por discursiva
// (o cabeçalho dela, o título e o andamento), com "Escrever" (ou "Continuar", com rascunho) à
// direita.
static void sim_essays_section(App *app, f32 width)
{
    App_Sim *s = &app->sim;
    const Db_SimuladoSession *session = &s->prova;
    if (session->essay_count == 0) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    UI_Id anchor = ui_id(ui, S8("sim-discursivas"));
    s->scroll_essays = sim_scroll_anchor(app, anchor, s->scroll_essays);
    UI_NODE(ui, anchor, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(40.0f)})
    {
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
        app_text_box(app, S8("Discursivas"), &title, 0.0f, 28.0f, width, UI_ALIGN_START);
    }
    app_space_y(app, APP_SPACE_2);
    for (u32 i = 0; i < session->essay_count; i++) {
        const Db_SimuladoEssay *e = &session->essays[i];
        bool filled = sim_essay_filled(e);
        Str8 label = filled ? S8("Continuar") : S8("Escrever");
        f32 w = 26.0f + 12.0f + 8.0f + app_measure(&app->text.button, label) + 20.0f;
        Str8 state = !filled                    ? S8("Em branco")
                     : e->kind == DB_DISC_CURTA ? S8("Preenchida") // ainda não entregue
                                                : str8_fmt(frame, "Rascunho · %u %s", e->lines,
                                                           e->lines == 1 ? "linha" : "linhas");
        Sim_EssayRow r = sim_essay_row(app, e->title, width, 0.0f,
                                       w + 24.0f + app_seal_width(app, state) + 24.0f);
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(r.height)})
        {
            f32 cy = r.side_y;
            if (i > 0) {
                app_rect(app, 0.0f, 0.0f, width, 1.0f, theme->hairline, 0.0f);
            }
            App_Button go = {
                .kind = APP_BUTTON_SECONDARY,
                .icon = app->icons[APP_ICON_PEN],
                .icon_size = 12.0f,
                .label = label,
                .text = &app->text.button,
                .box = app_place(width - w, cy - 18.0f, w, 36.0f),
                .flags = UI_NODE_ABSOLUTE,
            };
            go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id_index(ui, S8("sim-escrever"), i), &go).clicked) {
                s->pending_essay = (i32) i + 1; // abre no começo do quadro seguinte
            }
            (void) app_seal(app, state, filled ? APP_ICON_FLOPPY_DISK : APP_ICON_CIRCLE_QUESTION,
                            filled ? theme->text : theme->text_muted, 0, width - w - 24.0f, cy);
            sim_essay_row_texts(app, &r, e, sim_essay_head(frame, e));
        }
    }
}

// A discursiva aberta na prova: "← Voltar à prova", "Questão 36 · Redação · 20 pontos" e o título
// na coluna dela, e a página dela (a linha da matéria, o enunciado e a escrita).
static void sim_essay_page(App *app)
{
    App_Sim *s = &app->sim;
    App_Disc *d = &app->disc;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_SimuladoEssay *e = &s->prova.essays[sim_essay_index(s)];
    f32 width = disc_column(app);
    if (s->essay_scroll_top) {
        ui_scroll_to(ui, app->content_id, 0.0f, ui_motion(0));
        s->essay_scroll_top = false;
    }
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(app->layout.column),
                         .direction = UI_DIRECTION_COLUMN,
                         .align_x = UI_ALIGN_CENTER})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
        {
            if (app_back_link_in(app, ui_id(ui, S8("sim-voltar-prova")), S8("Voltar à prova"),
                                 width)) {
                s->pending_essay = -1; // fecha no começo do quadro seguinte
            }
            app_space_y(app, APP_SPACE_2);
            // O título inteiro, em até três linhas, como na discursiva comum.
            constexpr f32 TILE = 48.0f;
            f32 tx = TILE + 16.0f;
            u32 lines = sim_page_title_lines(app, e->title, tx, width);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(width),
                                 .height = ui_fixed(sim_page_head_height(app, lines))})
            {
                app_icon_tile(app, app->icons[disc_kind_icon(e->kind)], 0.0f,
                              (sim_page_head_height(app, 1u) - TILE) * 0.5f, TILE, 20.0f,
                              theme->text_muted);
                sim_page_title(app, e->title, lines, sim_essay_head(app->frame_arena, e), tx,
                               width);
            }
            app_space_y(app, APP_SPACE_3);
        }
        disc_page_body(app, width, true);
        app_space_y(app, sim_footer_height(app) + APP_SPACE_6);
    }
    // O relógio da escrita anda: o próximo quadro quando o segundo virar.
    if (d->writing && d->since_us != 0) {
        u64 spent = disc_spent_us(app);
        app_wake_at(app, app->time_us + (QUEST_SECOND_US - spent % QUEST_SECOND_US));
    }
}

// As discursivas no resultado (depois do gabarito final): uma linha de 72 dp por questão, com o
// título, "Questão 5 · Resposta curta" embaixo e, à direita, os pontos ("4,35 de 6 pontos", na cor
// da fração; em branco, "0 de 6 pontos") ou "Aguardando correção". O clique abre a página dela (a
// resposta desta prova, a correção e o "Pedir correção").
static void sim_essays_result(App *app, f32 width)
{
    App_Sim *s = &app->sim;
    const Db_SimuladoSession *review = &s->review;
    if (review->essay_count == 0) {
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(36.0f)})
    {
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
        app_text_box(app, S8("Discursivas"), &title, 0.0f, 26.0f, width, UI_ALIGN_START);
    }
    if (s->result.run.essays_waiting > 0) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(24.0f)})
        {
            UI_TextStyle note =
                app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text_muted);
            app_text_box(app, S8("Pontos já obtidos; faltam as correções das discursivas."), &note,
                         0.0f, app_baseline_center(app, 0.0f, 24.0f, &note), width, UI_ALIGN_START);
        }
    }
    app_space_y(app, APP_SPACE_2);
    for (u32 i = 0; i < review->essay_count; i++) {
        const Db_SimuladoEssay *e = &review->essays[i];
        // À direita, a nota ("4,50 de 6 pontos", na régua do acerto) ou "Aguardando correção".
        Str8 grade = {0};
        UI_TextStyle grade_style = {0};
        f32 side = 0.0f;
        if (e->points >= 0) {
            Str8 got = disc_grade_text(frame, e->points);
            Str8 max = disc_grade_text(frame, e->value_cents);
            grade = str8_fmt(frame, "%.*s de %.*s %s", SIM_S(got), SIM_S(max),
                             e->value_cents == 100 ? "ponto" : "pontos");
            grade_style = app_text_style(app->fonts.semibold, APP_TYPE_ROW,
                                         disc_grade_color(theme, e->points, e->value_cents));
            side = app_measure(&grade_style, grade) + 24.0f;
        } else {
            side = app_seal_width(app, S8("Aguardando correção")) + 24.0f;
        }
        Sim_EssayRow r = sim_essay_row(app, e->title, width, 40.0f, side);
        UI_Id id = ui_id_index(ui, S8("sim-discursiva-resultado"), i);
        UI_Signal signal = ui_signal(ui, id);
        // A em branco não abre nada: sem o véu, o foco e a seta (a seta prometia uma página que o
        // clique não abria).
        bool live = e->answer != 0;
        UI_Style row = {
            .width = ui_fixed(width),
            .height = ui_fixed(r.height),
            .background = live ? app_row_veil(app, id, signal) : 0u,
            .radius = ui_corners_all(APP_CARD_RADIUS),
            .focus_ring = {.inside = true, .inset = {3.0f, 3.0f, 3.0f, 3.0f}, .radius = 10.0f},
        };
        UI_NODE(ui, id, live ? UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE : 0u, &row)
        {
            // A que abre é um botão; a outra, o título dela, que a coleta já lê como texto.
            if (live) {
                ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = e->title});
            }
            f32 cy = r.side_y;
            if (i > 0) {
                app_rect(app, 12.0f, 0.0f, width - 24.0f, 1.0f, theme->hairline, 0.0f);
            }
            if (live) {
                app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 12.0f,
                         signal.hovered ? theme->text : theme->text_muted, width - 20.0f, 36.0f);
            }
            f32 right = width - 40.0f;
            if (e->points >= 0) {
                f32 w = app_measure(&grade_style, grade);
                app_text_fit(app, grade, &grade_style, right - w,
                             app_baseline_center(app, cy - 10.0f, 20.0f, &grade_style));
            } else {
                // Esperar não é processar: o círculo, sem a ampulheta.
                (void) app_seal(app, S8("Aguardando correção"), APP_ICON_CIRCLE,
                                app_tone_style(theme, APP_TONE_INFO).text, theme->info, right, cy);
            }
            Str8 kind = db_discursive_kind_label(e->kind);
            Str8 meta = str8_fmt(frame, "Questão %u · %.*s%s", e->ordinal, SIM_S(kind),
                                 e->answer == 0 ? " · em branco" : "");
            sim_essay_row_texts(app, &r, e, meta);
        }
        if (signal.clicked && e->answer != 0) {
            app_open_discursive(app, e->key);
            app->disc.act_answer = e->answer; // a resposta desta sessão, não a mais nova
        }
    }
}
