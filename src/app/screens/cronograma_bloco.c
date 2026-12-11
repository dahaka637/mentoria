// cronograma_bloco.c — um bloco do plano num cartão (docs/design-visual.md, "Cronograma › Bloco"):
// o cabeçalho (a lombada e o ladrilho com o número na cor da matéria, o título, a linha de apoio,
// o selo de estado e a seta) e, aberto, o corpo com as seções (cronograma_corpo.c). O selo só diz
// o estado: a conclusão é automática, quando os itens do bloco terminam (o banco a escreve,
// migração 39), e só o agente conclui um bloco sem itens. A onda de concluir e o tom verde do
// cartão concluído vêm de app_selos.c.

// ---- O selo de estado --------------------------------------------------------------------------

typedef enum : u8 {
    CRONO_SEAL_PENDING,    // hoje, nada feito: "Não iniciado"
    CRONO_SEAL_PROGRESS,   // parte dos itens feita: "2 de 4 itens feitos"
    CRONO_SEAL_CORRECTION, // o resto espera a correção das discursivas: "Aguardando correção"
    CRONO_SEAL_AGENT,      // o resto espera o agente (um objetivo dele): "Aguardando o agente"
    CRONO_SEAL_LATE,       // passado sem conclusão nem decisão: "Atrasado"
    CRONO_SEAL_DONE,       // "Concluído"
    CRONO_SEAL_PLANNED,    // futuro: "Planejado"
    CRONO_SEAL_MOVED,      // retomado noutro dia: "Retomado em …" (clicar vai ao dia)
    CRONO_SEAL_DISCARDED,  // descartado pelo agente
    CRONO_SEAL_WAITING,    // o agente ainda vai preparar: "Faltam questões" (o que falta)
} Crono_SealKind;

typedef struct Crono_Seal {
    Crono_SealKind kind;
    Str8 label;
    App_IconId icon;
    Color color;  // ícone e texto
    Color fill;   // fundo da pílula
    Color border; // borda dela
    Str8 tip;     // a dica no mouse (vazia = nenhuma)
} Crono_Seal;

// Todos os itens do bloco feitos ou esperando o agente (a correção das discursivas enviadas, os
// objetivos dele), e algum esperando: o dono fez a parte dele (não é atraso).
static bool crono_block_awaiting_agent(const Db_CronoBlock *block)
{
    u32 waiting = block->items_waiting + block->items_agent;
    return waiting > 0 && block->items_done + waiting == block->items;
}

// O selo do bloco no modo `mode` (crono_mode): o estado, sem clique (a conclusão é automática).
static Crono_SealKind crono_seal_kind(Crono_Build *b, const Db_CronoBlock *block, Crono_Mode mode)
{
    switch (mode) {
    case CRONO_MODE_DONE:
        return CRONO_SEAL_DONE;
    case CRONO_MODE_DECIDED:
        return block->moved_to.len > 0 ? CRONO_SEAL_MOVED : CRONO_SEAL_DISCARDED;
    case CRONO_MODE_FUTURE:
        return b->waiting != 0         ? CRONO_SEAL_WAITING
               : block->items_done > 0 ? CRONO_SEAL_PROGRESS
                                       : CRONO_SEAL_PLANNED;
    case CRONO_MODE_TODAY:
    case CRONO_MODE_LATE:
        break;
    }
    if (b->waiting != 0) {
        return CRONO_SEAL_WAITING;
    }
    if (crono_block_awaiting_agent(block)) {
        return block->items_agent > 0 ? CRONO_SEAL_AGENT : CRONO_SEAL_CORRECTION;
    }
    if (mode == CRONO_MODE_LATE) {
        return CRONO_SEAL_LATE;
    }
    return block->items_done > 0 ? CRONO_SEAL_PROGRESS : CRONO_SEAL_PENDING;
}

// A dica do selo: o andamento e como o bloco conclui, ou quem o concluiu.
static Str8 crono_seal_tip(App *app, const Db_CronoBlock *block, Crono_SealKind kind)
{
    Arena *arena = app->frame_arena;
    switch (kind) {
    case CRONO_SEAL_DONE:
        if (str8_equal(block->done_by, S8("agente"))) {
            return block->done_note.len > 0
                       ? str8_fmt(arena, "Concluído pelo agente: %.*s", (int) block->done_note.len,
                                  (const char *) block->done_note.data)
                       : S8("Concluído pelo agente");
        }
        return block->items > 0 ? S8("Todos os itens feitos") : (Str8) {0};
    case CRONO_SEAL_CORRECTION:
        return S8("Você fez a sua parte: as discursivas enviadas esperam a correção do agente");
    case CRONO_SEAL_AGENT:
        return block->items_waiting > 0
                   ? S8("Você fez a sua parte: falta o agente concluir o objetivo dele e corrigir "
                        "as discursivas enviadas")
                   : S8("Você fez a sua parte: falta o agente concluir o objetivo dele");
    case CRONO_SEAL_PENDING:
    case CRONO_SEAL_PROGRESS:
    case CRONO_SEAL_LATE:
        if (block->items == 0) {
            return S8("Sem itens para concluir sozinho: o agente conclui este bloco");
        }
        return str8_fmt(arena,
                        "%u de %u itens feitos: o bloco conclui sozinho quando todos "
                        "terminarem",
                        block->items_done, block->items);
    case CRONO_SEAL_PLANNED:
    case CRONO_SEAL_MOVED:
    case CRONO_SEAL_DISCARDED:
    case CRONO_SEAL_WAITING:
        break;
    }
    return (Str8) {0};
}

static Crono_Seal crono_seal_of(Crono_Build *b, const Db_CronoBlock *block, Crono_SealKind kind)
{
    App *app = b->app;
    const App_Theme *theme = app->theme;
    App_DoneColors done = app_done_colors(theme);
    Crono_Seal seal = {
        .kind = kind,
        .icon = APP_ICON_CIRCLE,
        .color = theme->text,
        .fill = app_alpha(theme->overlay, theme->dark ? 0.04f : 0.03f),
        .border = theme->border_strong,
        .tip = crono_seal_tip(app, block, kind),
    };
    switch (kind) {
    case CRONO_SEAL_PENDING:
        seal.label = S8("Não iniciado");
        seal.color = theme->text_muted;
        break;
    case CRONO_SEAL_PROGRESS:
        seal.label =
            str8_fmt(app->frame_arena, "%u de %u itens feitos", block->items_done, block->items);
        break;
    case CRONO_SEAL_CORRECTION:
    case CRONO_SEAL_AGENT:
        seal.label = kind == CRONO_SEAL_CORRECTION ? S8("Aguardando correção")
                     : block->items_waiting > 0    ? S8("Aguardando agente e correção")
                                                   : S8("Aguardando o agente");
        seal.icon = APP_ICON_HOURGLASS;
        seal.color = app_tone_style(theme, APP_TONE_INFO).text;
        seal.border = app_alpha(theme->info, 0.40f);
        break;
    case CRONO_SEAL_LATE:
        seal.label = S8("Atrasado");
        seal.color = theme->warn;
        seal.border = app_alpha(theme->warn, 0.45f);
        break;
    case CRONO_SEAL_DONE:
        seal.label = S8("Concluído");
        seal.icon = APP_ICON_CIRCLE_CHECK;
        seal.color = done.seal_text; // o feito sem pílula: o ícone e a palavra
        seal.fill = 0;
        seal.border = 0;
        break;
    case CRONO_SEAL_PLANNED:
        seal.label = S8("Planejado");
        seal.icon = APP_ICON_CLOCK;
        seal.color = theme->text_muted;
        seal.fill = 0;
        seal.border = theme->border;
        break;
    case CRONO_SEAL_MOVED: {
        i64 moved = app_day_of(block->moved_to);
        Str8 when = app_date_format_near(app->frame_arena, app_date_from_days(moved),
                                         moved - b->day_number);
        seal.label =
            str8_fmt(app->frame_arena, "Retomado %.*s", (int) when.len, (const char *) when.data);
        seal.icon = APP_ICON_ARROW_RIGHT;
        seal.color = theme->info;
        seal.border = app_alpha(theme->info, 0.40f);
        break;
    }
    case CRONO_SEAL_WAITING:
        seal.label = crono_missing_label(b->waiting);
        seal.color = theme->text_muted;
        break;
    case CRONO_SEAL_DISCARDED:
        seal.label = S8("Descartado");
        seal.icon = APP_ICON_XMARK;
        seal.color = theme->text_muted;
        seal.fill = 0;
        seal.border = theme->border;
        break;
    }
    return seal;
}

// Os estados comuns (não iniciado, planejado, o andamento, o que falta, descartado) são texto
// alinhado à direita; a pílula fica para o que pede atenção (atrasado, aguardando correção ou o
// agente) e para o "Retomado", que é botão.
static bool crono_seal_plain(Crono_SealKind kind)
{
    return kind == CRONO_SEAL_PENDING || kind == CRONO_SEAL_PLANNED ||
           kind == CRONO_SEAL_PROGRESS || kind == CRONO_SEAL_WAITING ||
           kind == CRONO_SEAL_DISCARDED;
}

static f32 crono_seal_width(App *app, const Crono_Seal *seal)
{
    f32 label = app_measure(&app->text.button_small, seal->label);
    return crono_seal_plain(seal->kind) ? label : 12.0f + 14.0f + 8.0f + label + 14.0f;
}

// A pílula do selo com a borda direita em `right`, centrada em `cy`, com a opacidade `alpha`. Só
// o "Retomado" é um botão (vai ao dia); os outros só mostram a dica no mouse. Devolve o sinal
// (vazio se está invisível).
static UI_Signal crono_seal(App *app, UI_Id id, const Crono_Seal *seal, f32 right, f32 cy,
                            f32 alpha)
{
    if (alpha <= 0.0f) {
        return (UI_Signal) {0};
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool compact = app->layout.compact;
    f32 height = compact ? 30.0f : 32.0f;
    f32 width = crono_seal_width(app, seal);
    bool button = seal->kind == CRONO_SEAL_MOVED;
    bool hoverable = button || seal->tip.len > 0;
    bool plain = crono_seal_plain(seal->kind);
    UI_Signal signal = hoverable ? ui_signal(ui, id) : (UI_Signal) {0};
    bool hover = signal.hovered && button;
    UI_Style box = app_place(right - width, cy - height * 0.5f, width, height);
    if (!plain) {
        box.radius = ui_corners_all(height * 0.5f);
        box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND,
                                       hover ? app_over(seal->fill, theme->overlay, APP_ALPHA_HOVER)
                                             : seal->fill,
                                       app_hover_motion(hover));
        box.border_color = seal->border;
        box.border_width = 1.0f;
    }
    box.fade = 1.0f - f32_clamp(alpha, 0.0f, 1.0f);
    u32 flags =
        UI_NODE_ABSOLUTE | (hoverable ? UI_NODE_CLICKABLE | (button ? 0u : UI_NODE_ARROW) : 0u);
    UI_NODE(ui, id, flags, &box)
    {
        if (button) {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = seal->label});
        }
        UI_TextStyle label = app->text.button_small;
        label.color = seal->color;
        if (plain) {
            app_text_fit(app, seal->label, &label, 0.0f,
                         app_baseline_center(app, 0.0f, height, &label));
        } else {
            app_icon(app, app->icons[seal->icon], 14.0f, seal->color, 12.0f + 7.0f, height * 0.5f);
            app_text_fit(app, seal->label, &label, 12.0f + 14.0f + 8.0f,
                         app_baseline_center(app, 0.0f, height, &label));
        }
        if (seal->tip.len > 0) {
            app_tip(app, id, signal.hovered, APP_TIP_BELOW, width - 2.0f, height - 2.0f, 9.0f,
                    seal->tip, (Str8) {0});
        }
    }
    return signal;
}

// ---- A linha de apoio --------------------------------------------------------------------------

// A ordem: a matéria, a quantidade ou o tipo, a previsão (no concluído, a conclusão) e o registro,
// sem inventar o que não há: "Língua Portuguesa · 1 tópico · ~50 min previstos · 39 min
// registrados"; "Conhecimentos Específicos · 1 tópico · concluído às 20:05 · 4 h 38 min
// registrados"; "Prova inteira · 35 questões · ~3 h 40 min previstos".
static Str8 crono_support_text(Crono_Build *b, const Db_CronoBlock *block, Crono_Mode mode,
                               bool time_apart)
{
    App *app = b->app;
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    i32 m = block->materia.len > 0 ? crono_materia_index(app, block->materia) : -1;
    if (m >= 0 && app->materias[m].item != nullptr) {
        str8_list_push(arena, &parts, app->materias[m].item->name);
    }
    const Db_CronoBlockLinks *links = app_crono_links(app, b->day->date, block->key);
    if (crono_kind(block) == CRONO_KIND_SIMULADO && links != nullptr && links->has_simulado) {
        const Db_SimuladoSummary *sim = &links->simulado;
        str8_list_push(arena, &parts, sim->complete ? S8("Prova inteira") : S8("Simulado"));
        str8_list_push(arena, &parts,
                       app_format_count(arena, sim->question_count, "questão", "questões"));
    } else if (crono_kind(block) == CRONO_KIND_REVIEW && links != nullptr &&
               links->note_count > 0) {
        str8_list_push(arena, &parts, app_format_count(arena, links->note_count, "nota", "notas"));
    } else {
        u32 topics = crono_listed_topics(app, block);
        const Db_CronoTopic *only =
            topics == 1 && block->topic_count == 1 ? &block->topics[0] : nullptr;
        if (only != nullptr && (only->parts > 0 || only->volta > 1)) {
            // O bloco de um tópico só, estudado em partes ou de novo (migrações 55 e 64): "1
            // tópico, parte 2 de 3", "1 tópico, 2ª volta", "1 tópico, 2ª volta, parte 1 de 3".
            Str8 volta =
                only->volta > 1 ? str8_fmt(arena, ", %uª volta", (u32) only->volta) : (Str8) {0};
            Str8 part = only->parts > 0 ? str8_fmt(arena, ", parte %u de %u", (u32) only->part,
                                                   (u32) only->parts)
                                        : (Str8) {0};
            str8_list_push(arena, &parts,
                           str8_fmt(arena, "1 tópico%.*s%.*s", (int) volta.len,
                                    (const char *) volta.data, (int) part.len,
                                    (const char *) part.data));
        } else if (topics > 0) {
            str8_list_push(arena, &parts, app_format_count(arena, topics, "tópico", "tópicos"));
        } else if (block->type_name.len > 0) {
            str8_list_push(arena, &parts, block->type_name);
        }
    }
    if (mode == CRONO_MODE_DONE) {
        Crono_DoneText done = crono_done_text(arena, b->day, block, 0);
        Str8 label = done.label;
        // "Concluído às 19:52" → "concluído às 19:52"; o agente que concluiu, "concluído pelo
        // agente às 19:52" (a nota dele fica no corpo aberto).
        bool agent = str8_equal(block->done_by, S8("agente"));
        Str8 word = S8("Concluído"); // 10 bytes: o "í" tem dois
        if (str8_starts_with(label, word)) {
            Str8 rest = str8_substr(label, word.len, label.len);
            label = str8_fmt(arena, "concluído%s%.*s", agent ? " pelo agente" : "", (int) rest.len,
                             (const char *) rest.data);
        }
        str8_list_push(arena, &parts, label);
    } else if (block->minutes > 0 && !time_apart) {
        Str8 planned = app_format_minutes(arena, block->minutes);
        str8_list_push(
            arena, &parts,
            str8_fmt(arena, "~%.*s previstos", (int) planned.len, (const char *) planned.data));
    }
    i64 studied = block->study_seconds / 60;
    if (studied > 0) {
        Str8 time = app_format_minutes(arena, studied);
        str8_list_push(
            arena, &parts,
            str8_fmt(arena, "%.*s registrados", (int) time.len, (const char *) time.data));
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

// ---- Cabeçalho ---------------------------------------------------------------------------------

static UI_TextStyle crono_time_style(const App *app, bool compact, bool done)
{
    return app_text_style(app->fonts.medium, compact ? 13.0f : 14.0f,
                          done ? app->theme->text_muted : app->theme->text);
}

static Str8 crono_time_text(App *app, const Db_CronoBlock *block)
{
    Str8 planned = app_format_minutes(app->frame_arena, block->minutes);
    return str8_fmt(app->frame_arena, "~%.*s", (int) planned.len, (const char *) planned.data);
}

// A coluna do tempo previsto do dia: a largura do maior estado entre os blocos e a do maior tempo,
// para o relógio de todos os cabeçalhos ficar no mesmo lugar, também nos concluídos (sem estado).
static void crono_time_column(Crono_Build *b)
{
    App *app = b->app;
    b->seal_column = 0.0f;
    b->time_column = 0.0f;
    UI_TextStyle style = crono_time_style(app, b->compact, false);
    for (u32 i = 0; i < b->day->block_count; i++) {
        const Db_CronoBlock *block = &b->day->blocks[i];
        if (!crono_block_shown(block)) {
            continue;
        }
        if (block->minutes > 0) {
            b->time_column = MAX(b->time_column,
                                 13.0f + 6.0f + app_measure(&style, crono_time_text(app, block)));
        }
        if (crono_mode(app, b->day_number, block) != CRONO_MODE_DONE) {
            b->waiting = crono_block_waiting(app, b->day_number, b->day->date, block);
            Crono_Mode open_mode = crono_open_mode(app, b->day_number, block);
            Crono_Seal seal = crono_seal_of(b, block, crono_seal_kind(b, block, open_mode));
            b->seal_column = MAX(b->seal_column, crono_seal_width(app, &seal));
        }
    }
    b->waiting = 0;
}

// O cabeçalho do bloco `index`: a lombada, o ladrilho com o ícone do tipo (✓ no
// concluído), o título, a linha de apoio, o selo e a seta.
static void crono_block_head(Crono_Build *b, u32 index, UI_Id id, bool open, f32 width,
                             const App_DonePhase *phase)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    Db_CronoBlock *block = &b->day->blocks[index];
    bool compact = b->compact;
    Crono_Mode mode = crono_mode(app, b->day_number, block);
    Crono_Mode open_mode = crono_open_mode(app, b->day_number, block);
    UI_Signal signal = ui_signal(ui, id);
    f32 height = compact ? CRONO_HEAD_COMPACT : CRONO_HEAD;
    f32 mid = height * 0.5f;
    Crono_HeadCols cols = crono_head_cols(width, compact);
    // A lombada diz a matéria, também com a preparação incompleta (o estado diz o que falta).
    Color color = crono_block_color(app, block);
    f32 opened =
        ui_anim_f32(ui, id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    UI_Style header = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(height),
        .background = app_veil(app, id, signal.hovered, signal.pressed),
        .radius = ui_corners_all(CRONO_CARD_RADIUS),
        .focus_ring = {.inside = true, .inset = {6.0f, 4.0f, 6.0f, 4.0f}, .radius = 10.0f},
    };
    u32 flags = UI_NODE_CLICKABLE |
                (crono_is_stop(b, APP_CRONO_ROW_HEAD, index, 0) ? UI_NODE_FOCUSABLE : 0u);
    UI_NODE(ui, id, flags, &header)
    {
        ui_semantic(ui, &(UI_Semantic) {
                            .role = UI_ROLE_BUTTON,
                            .name = block->title,
                            .states = open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED,
                        });
        // Aberto, o cabeçalho fica um degrau mais claro que o corpo (as referências).
        if (opened > 0.0f) {
            app_rect(app, 0.0f, 0.0f, width - 2.0f, height,
                     app_alpha(theme->overlay, (theme->dark ? 0.022f : 0.018f) * opened),
                     CRONO_CARD_RADIUS);
        }
        // A lombada na cor da matéria e o ladrilho neutro com o ícone do tipo (o livro, as setas da
        // revisão, a prancheta do simulado): a cor da matéria uma vez só. Concluído, o ✓ verde
        // entra no lugar do ícone.
        f32 spine = compact ? 30.0f : 36.0f;
        app_rect(app, CRONO_SPINE_X, mid - spine * 0.5f, 4.0f, spine, color, 2.0f);
        f32 badge_y = mid - cols.badge * 0.5f;
        app_rect(app, cols.badge_x, badge_y, cols.badge, cols.badge,
                 app_alpha(theme->overlay, theme->dark ? 0.06f : 0.05f), APP_BUTTON_RADIUS);
        f32 icon_size = compact ? 17.0f : 20.0f;
        if (phase->seal > 0.0f) {
            app_icon_ex(app, app->icons[APP_ICON_CHECK], icon_size,
                        app_done_colors(theme).seal_text, cols.node_cx, mid, 1.0f, phase->seal);
        }
        if (phase->seal < 1.0f) {
            app_icon_ex(app, app_icon_for_name(app, block->type_icon), icon_size, theme->text_muted,
                        cols.node_cx, mid, 1.0f, 1.0f - phase->seal);
        }

        // A seta.
        Color chevron = ui_anim_color(ui, id, CRONO_PROP_CHEVRON,
                                      signal.hovered ? theme->text : theme->text_muted,
                                      app_hover_motion(signal.hovered));
        app_icon(app, app->icons[open ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN], 13.0f,
                 chevron, cols.chevron, mid);

        // O estado: o concluído não tem (a borda verde, o ✓ e o apoio já dizem), e na animação de
        // concluir o estado de antes some; o "Retomado" leva ao dia.
        f32 limit = cols.seal_end;
        bool done = mode == CRONO_MODE_DONE;
        if (phase->out > 0.0f || !done) {
            Crono_Seal seal = crono_seal_of(b, block, crono_seal_kind(b, block, open_mode));
            UI_Id state_id = ui_id(ui, S8("estado"));
            if (crono_seal(app, state_id, &seal, cols.seal_end, mid, done ? phase->out : 1.0f)
                    .clicked &&
                seal.kind == CRONO_SEAL_MOVED) {
                crono_go_to(app, app_day_of(block->moved_to), true);
            }
            limit = MIN(limit, cols.seal_end - crono_seal_width(app, &seal));
        }
        limit -= compact ? 16.0f : 24.0f;

        // O tempo previsto, à parte, antes do estado: o relógio e "~1 h 30 min" em texto forte; no
        // concluído, em cinza. Na coluna do dia (crono_time_column), alinhado nos cabeçalhos todos.
        // Sem lugar para ele e um título de 240 dp, volta para o apoio.
        bool time_apart = false;
        if (block->minutes > 0) {
            UI_TextStyle time_style = crono_time_style(app, compact, done);
            Str8 time = crono_time_text(app, block);
            f32 gap = compact ? 16.0f : 24.0f;
            f32 time_w = MAX(b->time_column, 13.0f + 6.0f + app_measure(&time_style, time));
            f32 tx = MIN(limit + gap, cols.seal_end - b->seal_column) - gap - time_w;
            if (tx - cols.title_x >= 240.0f) {
                time_apart = true;
                app_icon(app, app->icons[APP_ICON_CLOCK], 13.0f, theme->text_muted, tx + 6.5f, mid);
                app_text_fit(app, time, &time_style, tx + 19.0f,
                             app_baseline_center(app, mid - 10.0f, 20.0f, &time_style));
                limit = tx - gap;
            }
        }

        // Título e linha de apoio.
        UI_TextStyle title = text->block_title;
        app_text_box(app, block->title, &title, cols.title_x, mid - (compact ? 3.0f : 4.0f),
                     limit - cols.title_x, UI_ALIGN_START);
        f32 sx = cols.title_x;
        f32 sbase = mid + (compact ? 15.0f : 18.0f);
        app_text_box(app, crono_support_text(b, block, mode, time_apart), &text->block_meta, sx,
                     sbase, limit - sx, UI_ALIGN_START);
    }
    if (signal.clicked) {
        crono_take_stop(b, id, signal, APP_CRONO_ROW_HEAD, index, 0);
        crono_toggle(app, index, id);
    }
}

// ---- O cartão ----------------------------------------------------------------------------------

// Um bloco do plano: cartão com o cabeçalho e, aberto, o corpo (acordeão). O concluído ganha o tom
// verde no fundo e na borda; ao concluir, a onda o leva da lombada à ponta direita.
static void crono_block(Crono_Build *b, u32 index)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Db_CronoBlock *block = &b->day->blocks[index];
    f32 width = b->width;
    b->block = block;
    b->waiting = crono_block_waiting(app, b->day_number, b->day->date, block);
    UI_Id card_id = ui_id(ui, block->key);
    if (index == app->tour.block_index) {
        app_anchor_node(app, APP_ANCHOR_CRONO_BLOCK, card_id);
    }
    bool done = crono_mode(app, b->day_number, block) == CRONO_MODE_DONE;
    App_DonePhase phase = app_done_animate(app, card_id, done);
    // Concluído, a borda do cartão fica verde, fina e translúcida, e só ela: o fundo e os cartões
    // de dentro (materiais, baterias, discursivas) não mudam.
    Color done_border = app_alpha(theme->accent, theme->dark ? 0.50f : 0.55f);
    UI_Style card = {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .background = crono_card_fill(app),
        .border_color = color_mix(theme->border, done_border, phase.settled),
        .border_width = 1.0f,
        .radius = ui_corners_all(CRONO_CARD_RADIUS),
        .backdrop = true,
    };
    UI_NODE(ui, card_id, 0, &card)
    {
        // Os ids das linhas saem todos do cartão, para a tabela do teclado seguir a ordem da tela
        // (cabeçalho → tópicos), não a da construção.
        UI_Id head = ui_id(ui, S8("cabecalho"));
        bool open = crono_is_open(app, b->day_number, block);
        f32 full = crono_body_height(app, b->day_number, block);
        UI_Motion motion = app_reveal_motion(open, full);
        f32 reveal = ui_anim_f32(ui, head, APP_PROP_REVEAL, open ? 1.0f : 0.0f, motion);
        f32 content = ui_anim_f32(ui, head, APP_PROP_CONTENT, open ? 1.0f : 0.0f,
                                  ui_motion(UI_DURATION_FAST));
        crono_push_row(b, head, APP_CRONO_ROW_HEAD, index, 0);
        if (open && crono_lists_topics(block)) {
            for (u32 i = 0; i < block->topic_count; i++) {
                const Db_CronoTopic *topic = &block->topics[i];
                if (crono_topic_listed(app, topic) && crono_topic_linked(app, topic)) {
                    crono_push_row(b, ui_id_index(ui, S8("edital"), i), APP_CRONO_ROW_TOPIC, index,
                                   i);
                }
            }
        }
        crono_block_head(b, index, head, open || reveal > 0.0f, width, &phase);
        if (open || reveal > 0.0f) {
            crono_block_body(b, index, width, reveal, content, theme->border);
        }
    }
}
