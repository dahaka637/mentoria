// cronograma_corpo.c — o corpo de um bloco aberto (docs/design-visual.md, "Cronograma › Bloco
// aberto"): as seções do bloco, uma sob a outra, cada uma com o ícone numa linha do tempo vertical
// (no centro do ladrilho do número) e o conteúdo a partir do x do título (cronograma_areas.c). No
// começo, a nota do agente (o porquê do bloco, em markdown: cronograma_nota.c); no fim, o motivo do
// descarte, em texto discreto.
//
// Quais seções o bloco tem depende do tipo (Crono_Kind) e do que o plano liga a ele. As alturas
// são exatas (linhas de altura fixa), menos as notas do fim, que são estimadas pela largura do
// texto; servem ao acordeão, que escolhe a duração pela altura final, e a quanto rolar ao abrir.

typedef enum : u8 {
    CRONO_SECTION_TOPICS,          // Tópicos do dia
    CRONO_SECTION_NOTES,           // Notas de revisão
    CRONO_SECTION_MATERIALS,       // Materiais de estudo
    CRONO_SECTION_QUESTIONS,       // Questões
    CRONO_SECTION_DISCURSIVES,     // Discursivas
    CRONO_SECTION_SIMULADO,        // o cartão da prova (sem título)
    CRONO_SECTION_SIMULADO_REVIEW, // a revisão dela (sem título)
    CRONO_SECTION_OBJECTIVES,      // Objetivos (os que o agente põe no bloco; sempre a última)
} Crono_SectionKind;

typedef struct Crono_Sections {
    Crono_SectionKind kinds[8];
    u32 count;
} Crono_Sections;

static void crono_sections_push(Crono_Sections *s, Crono_SectionKind kind)
{
    ASSERT(s->count < ARRAY_COUNT(s->kinds));
    s->kinds[s->count++] = kind;
}

static Crono_Sections crono_sections_base(const App *app, const Db_CronoBlock *block,
                                          const Db_CronoBlockLinks *links)
{
    Crono_Sections s = {0};
    bool topics = crono_listed_topics(app, block) > 0;
    bool materials = links != nullptr && links->material_count > 0;
    bool battery = crono_battery_count(links, nullptr) > 0;
    bool discursives = crono_disc_count(links, nullptr) > 0;
    switch (crono_kind(block)) {
    case CRONO_KIND_REVIEW:
        // Só as notas: a revisão é ler cada uma e marcá-la como revisada na leitura (Notas); o
        // bloco mostra a marca sozinho ao voltar. Os tópicos do plano só escolhem as notas.
        crono_sections_push(&s, CRONO_SECTION_NOTES);
        break;
    case CRONO_KIND_SIMULADO:
        crono_sections_push(&s, CRONO_SECTION_SIMULADO);
        if (links != nullptr && links->has_simulado) {
            crono_sections_push(&s, CRONO_SECTION_SIMULADO_REVIEW);
        }
        break;
    case CRONO_KIND_STUDY: {
        if (topics) {
            crono_sections_push(&s, CRONO_SECTION_TOPICS);
        }
        // Teoria e leitura sempre têm as duas áreas (vazias, "Sem materiais"/"Sem questões"); o
        // bloco de questões não precisa de material; os outros mostram só o que o plano ligou.
        bool theory =
            str8_equal(block->type, S8("teoria")) || str8_equal(block->type, S8("leitura"));
        bool questions = str8_equal(block->type, S8("questoes"));
        bool writing = str8_equal(block->type, S8("discursiva"));
        if (materials || theory) {
            crono_sections_push(&s, CRONO_SECTION_MATERIALS);
        }
        if (battery || theory || questions) {
            crono_sections_push(&s, CRONO_SECTION_QUESTIONS);
        }
        // O bloco de escrita sempre tem a área ("Sem discursivas"); os outros, quando o plano liga.
        if (discursives || writing) {
            crono_sections_push(&s, CRONO_SECTION_DISCURSIVES);
        }
        return s;
    }
    }
    // Revisão e simulado: os materiais e a bateria, quando o plano os liga.
    if (materials) {
        crono_sections_push(&s, CRONO_SECTION_MATERIALS);
    }
    if (battery) {
        crono_sections_push(&s, CRONO_SECTION_QUESTIONS);
    }
    if (discursives) {
        crono_sections_push(&s, CRONO_SECTION_DISCURSIVES);
    }
    return s;
}

// As seções do bloco: as do tipo e, por último, os Objetivos, quando o plano os traz (migração 50:
// eles contam na conclusão).
static Crono_Sections crono_sections(const App *app, const Db_CronoBlock *block,
                                     const Db_CronoBlockLinks *links)
{
    Crono_Sections s = crono_sections_base(app, block, links);
    if (block->task_count > 0) {
        crono_sections_push(&s, CRONO_SECTION_OBJECTIVES);
    }
    return s;
}

static bool crono_section_titled(Crono_SectionKind kind)
{
    return kind != CRONO_SECTION_SIMULADO && kind != CRONO_SECTION_SIMULADO_REVIEW;
}

// A altura do conteúdo de uma seção (sem o título).
static f32 crono_section_body_height(App *app, const Db_CronoBlock *block,
                                     const Db_CronoBlockLinks *links, Crono_SectionKind kind)
{
    u32 topics = crono_listed_topics(app, block);
    switch (kind) {
    case CRONO_SECTION_TOPICS:
        return 2.0f * CRONO_LIST_PAD + (f32) topics * CRONO_TOPIC_ROW;
    case CRONO_SECTION_NOTES:
        return links != nullptr && links->note_count > 0 ? (f32) links->note_count * CRONO_NOTE_ROW
                                                         : CRONO_EMPTY_ROW;
    case CRONO_SECTION_MATERIALS:
        return links != nullptr && links->material_count > 0
                   ? (f32) links->material_count * crono_material_row_height(app)
                   : CRONO_EMPTY_ROW;
    case CRONO_SECTION_QUESTIONS: {
        u32 count = crono_battery_count(links, nullptr);
        return count > 0 ? (f32) count * CRONO_BATTERY_ROW + (f32) (count - 1u) * CRONO_BATTERY_GAP
                         : CRONO_EMPTY_ROW;
    }
    case CRONO_SECTION_DISCURSIVES: {
        u32 count = crono_disc_count(links, nullptr);
        return count > 0 ? (f32) count * CRONO_DISC_ROW + (f32) (count - 1u) * CRONO_BATTERY_GAP
                         : CRONO_EMPTY_ROW;
    }
    case CRONO_SECTION_SIMULADO:
        return links != nullptr && links->has_simulado ? CRONO_SIM_CARD : CRONO_EMPTY_ROW;
    case CRONO_SECTION_SIMULADO_REVIEW:
        return CRONO_SIM_REVIEW;
    case CRONO_SECTION_OBJECTIVES: {
        Crono_HeadCols cols = crono_head_cols(app->layout.column, app->layout.compact);
        return crono_objectives_height(app, block, cols.right - cols.title_x);
    }
    }
    return 0.0f;
}

static f32 crono_section_height(App *app, const Db_CronoBlock *block,
                                const Db_CronoBlockLinks *links, Crono_SectionKind kind)
{
    return (crono_section_titled(kind) ? CRONO_SECTION_HEAD : 0.0f) +
           crono_section_body_height(app, block, links, kind);
}

static Str8 crono_discard_note(const Db_CronoBlock *block)
{
    return block->moved_to.len == 0 ? block->discard_reason : (Str8) {0};
}

// A chave da nota do bloco (cronograma_nota.c): o dia e o bloco.
static Str8 crono_block_note_key(App *app, Str8 date, const Db_CronoBlock *block)
{
    return str8_fmt(app->frame_arena, "bloco/%.*s/%.*s", (int) date.len, (const char *) date.data,
                    (int) block->key.len, (const char *) block->key.data);
}

#define CRONO_NOTE_TOP   16.0f // do cabeçalho do bloco à nota dele
#define CRONO_NOTE_AFTER 24.0f // da nota à linha do tempo
#define CRONO_PREP_LINE  52.0f // "Faltam questões" com o "Pedir preparação"

static void crono_propose_preparation(Crono_Build *b, const Crono_DayPrep *prep, bool call);

// A nota do agente que concluiu o bloco ("Concluído pelo agente: …"), quando há.
static Str8 crono_done_note(App *app, const Db_CronoBlock *block)
{
    if (!str8_equal(block->done_by, S8("agente")) || block->done_note.len == 0) {
        return (Str8) {0};
    }
    return str8_fmt(app->frame_arena, "Concluído pelo agente: %.*s", (int) block->done_note.len,
                    (const char *) block->done_note.data);
}

// A altura das linhas de antes das seções: a do que falta preparar e a nota de quem concluiu.
static f32 crono_lead_height(App *app, i64 day, const Db_CronoDay *plan, const Db_CronoBlock *block,
                             f32 width)
{
    f32 height = 0.0f;
    if (plan != nullptr && crono_block_waiting(app, day, plan->date, block) != 0) {
        height += CRONO_PREP_LINE + 16.0f;
    }
    Str8 done = crono_done_note(app, block);
    if (done.len > 0) {
        height += APP_CRONO_NOTE_LINE * crono_lines(&app->text.crono_note, done, width) + 16.0f;
    }
    return height;
}

// Altura do corpo aberto (dp): o topo, as seções com os espaços entre elas, as notas e o fim.
static f32 crono_body_height(App *app, i64 day, const Db_CronoBlock *block)
{
    if (app->text.crono_item.font == nullptr) {
        return 0.0f; // nenhum quadro ainda: sem estilos de texto
    }
    const Db_CronoDay *plan = app_crono_day(app, day);
    const Db_CronoBlockLinks *links =
        plan != nullptr ? app_crono_links(app, plan->date, block->key) : nullptr;
    Crono_HeadCols cols = crono_head_cols(app->layout.column, app->layout.compact);
    Crono_Sections sections = crono_sections(app, block, links);
    f32 height = CRONO_BODY_BOTTOM;
    if (block->note.len > 0 && plan != nullptr) {
        height += CRONO_NOTE_TOP +
                  crono_note_height(app, day, crono_block_note_key(app, plan->date, block),
                                    block->note, cols.right - cols.title_x) +
                  (sections.count > 0 ? CRONO_NOTE_AFTER : 0.0f);
    } else {
        height += CRONO_BODY_TOP;
    }
    height += crono_lead_height(app, day, plan, block, cols.right - cols.title_x);
    for (u32 i = 0; i < sections.count; i++) {
        height += crono_section_height(app, block, links, sections.kinds[i]) +
                  (i > 0 ? CRONO_SECTION_GAP : 0.0f);
    }
    Str8 discard = crono_discard_note(block);
    if (discard.len > 0) {
        height += (sections.count > 0 || block->note.len > 0 ? 16.0f : 0.0f) +
                  APP_CRONO_NOTE_LINE *
                      crono_lines(&app->text.crono_note, discard, cols.right - cols.title_x);
    }
    return height;
}

// O título da seção (com o resumo à direita) numa faixa de CRONO_SECTION_HEAD.
static void crono_section_title(App *app, Str8 title, Str8 meta, f32 x, f32 right)
{
    f32 base = CRONO_SECTION_HEAD * 0.5f + 4.0f;
    f32 meta_width = meta.len > 0 ? app_measure(&app->text.crono_section_meta, meta) : 0.0f;
    if (meta_width > 0.0f) {
        app_text_box(app, meta, &app->text.crono_section_meta, right - meta_width, base,
                     meta_width + 1.0f, UI_ALIGN_START);
    }
    app_text_box(app, title, &app->text.crono_section, x, base, right - x - meta_width - 16.0f,
                 UI_ALIGN_START);
}

// A seção inteira feita (o ladrilho dela fica verde na linha do tempo): os materiais todos
// estudados, as notas revisadas, as baterias terminadas, as discursivas respondidas, o simulado
// entregue; com o bloco concluído, todas.
static bool crono_section_done(Crono_Build *b, const Db_CronoBlock *block,
                               const Db_CronoBlockLinks *links, Crono_SectionKind kind)
{
    if (crono_mode(b->app, b->day_number, block) == CRONO_MODE_DONE) {
        return true;
    }
    u32 done = 0;
    switch (kind) {
    case CRONO_SECTION_NOTES:
        return crono_notes_all_reviewed(b, links);
    case CRONO_SECTION_MATERIALS:
        return links != nullptr && links->material_count > 0 &&
               links->studied_count >= links->material_count;
    case CRONO_SECTION_QUESTIONS: {
        u32 count = crono_battery_count(links, &done);
        return count > 0 && done >= count;
    }
    case CRONO_SECTION_DISCURSIVES: {
        u32 count = crono_disc_count(links, &done);
        return count > 0 && done >= count;
    }
    case CRONO_SECTION_SIMULADO:
        return links != nullptr && links->has_simulado && links->simulado.delivered_count > 0 &&
               links->simulado.open_session == 0;
    case CRONO_SECTION_OBJECTIVES: {
        u32 count = 0;
        return crono_objectives_done(block, &count) >= count && count > 0;
    }
    case CRONO_SECTION_TOPICS:
    case CRONO_SECTION_SIMULADO_REVIEW:
        return false;
    }
    return false;
}

// O título "Questões" com, quando todas as baterias do bloco terminaram, o selo verde "Bateria
// concluída" ("Baterias concluídas") ao lado; com várias, "1 de 2 concluídas" à direita até lá.
static void crono_questions_title(App *app, const Db_CronoBlockLinks *links, f32 x, f32 right)
{
    const App_Theme *theme = app->theme;
    u32 finished = 0;
    u32 count = crono_battery_count(links, &finished);
    Str8 meta = count > 1 && finished < count
                    ? str8_fmt(app->frame_arena, "%u de %u concluídas", finished, count)
                    : (Str8) {0};
    crono_section_title(app, S8("Questões"), meta, x, right);
    if (count == 0 || finished < count) {
        return;
    }
    Str8 label = count == 1 ? S8("Bateria concluída") : S8("Baterias concluídas");
    const UI_TextStyle *title = &app->text.crono_section;
    f32 left = x + app_measure(title, S8("Questões")) + 14.0f;
    f32 cy = CRONO_SECTION_HEAD * 0.5f + 4.0f - app_cap(app, title) * 0.5f;
    app_seal(app, label, APP_ICON_CHECK, app_tone_style(theme, APP_TONE_CORRECT).text,
             theme->accent, left + app_seal_width(app, label), cy);
}

// O título "Discursivas" com, quando todas têm resposta, o selo verde "Respondida" ("Todas
// respondidas"); com várias, "1 de 3 respondidas" à direita até lá.
static void crono_discursives_title(App *app, const Db_CronoBlockLinks *links, f32 x, f32 right)
{
    const App_Theme *theme = app->theme;
    u32 answered = 0;
    u32 count = crono_disc_count(links, &answered);
    // "3 de 4 enviadas · 1 aguardando correção": o que ainda depende do agente fica dito.
    u32 pending = 0;
    for (u32 i = 0; links != nullptr && i < links->discursive_count; i++) {
        pending += links->discursives[i].state == DB_DISC_PENDING ? 1u : 0u;
    }
    Arena *arena = app->frame_arena;
    Str8 waiting = pending > 0 ? str8_fmt(arena, "%u aguardando correção", pending) : (Str8) {0};
    Str8 meta = count > 1 && answered < count
                    ? str8_fmt(arena, "%u de %u enviadas", answered, count)
                    : (Str8) {0};
    if (waiting.len > 0) {
        meta = meta.len > 0
                   ? str8_fmt(arena, "%.*s · %.*s", (int) meta.len, (const char *) meta.data,
                              (int) waiting.len, (const char *) waiting.data)
                   : waiting;
    }
    crono_section_title(app, S8("Discursivas"), meta, x, right);
    if (count == 0 || answered < count) {
        return;
    }
    Str8 label = count == 1 ? S8("Enviada") : S8("Todas enviadas");
    const UI_TextStyle *title = &app->text.crono_section;
    f32 left = x + app_measure(title, S8("Discursivas")) + 14.0f;
    f32 cy = CRONO_SECTION_HEAD * 0.5f + 4.0f - app_cap(app, title) * 0.5f;
    app_seal(app, label, APP_ICON_CHECK, app_tone_style(theme, APP_TONE_CORRECT).text,
             theme->accent, left + app_seal_width(app, label), cy);
}

// O título "Objetivos" com "1 de 3" à direita até todos; depois, o selo verde "Objetivos
// concluídos" ("Objetivo concluído") ao lado.
static void crono_objectives_title(App *app, const Db_CronoBlock *block, f32 x, f32 right)
{
    const App_Theme *theme = app->theme;
    u32 count = 0;
    u32 done = crono_objectives_done(block, &count);
    Str8 meta = count > 1 && done < count ? str8_fmt(app->frame_arena, "%u de %u", done, count)
                                          : (Str8) {0};
    crono_section_title(app, S8("Objetivos"), meta, x, right);
    if (count == 0 || done < count) {
        return;
    }
    Str8 label = count == 1 ? S8("Objetivo concluído") : S8("Objetivos concluídos");
    const UI_TextStyle *title = &app->text.crono_section;
    f32 left = x + app_measure(title, S8("Objetivos")) + 14.0f;
    f32 cy = CRONO_SECTION_HEAD * 0.5f + 4.0f - app_cap(app, title) * 0.5f;
    app_seal(app, label, APP_ICON_CHECK, app_tone_style(theme, APP_TONE_CORRECT).text,
             theme->accent, left + app_seal_width(app, label), cy);
}

// A seção que espera o agente (o conteúdo que falta, e os tópicos de um bloco que aguarda): o ícone
// e a linha do tempo dela ficam em cinza.
static bool crono_section_waits(const Crono_Build *b, Crono_SectionKind kind)
{
    switch (kind) {
    case CRONO_SECTION_TOPICS:
        return b->waiting != 0;
    case CRONO_SECTION_NOTES:
        return (b->waiting & CRONO_PREP_NOTES) != 0;
    case CRONO_SECTION_MATERIALS:
        return (b->waiting & CRONO_PREP_MATERIALS) != 0;
    case CRONO_SECTION_QUESTIONS:
        return (b->waiting & CRONO_PREP_QUESTIONS) != 0;
    case CRONO_SECTION_DISCURSIVES:
        return (b->waiting & CRONO_PREP_DISCURSIVES) != 0;
    case CRONO_SECTION_SIMULADO:
        return (b->waiting & CRONO_PREP_SIMULADO) != 0;
    default:
        return false;
    }
}

static App_IconId crono_section_icon(Crono_SectionKind kind)
{
    switch (kind) {
    case CRONO_SECTION_TOPICS:
        return APP_ICON_BOOK;
    case CRONO_SECTION_NOTES:
        return APP_ICON_FILE_LINES;
    case CRONO_SECTION_MATERIALS:
        return APP_ICON_LAYER_GROUP;
    case CRONO_SECTION_QUESTIONS:
        return APP_ICON_CIRCLE_QUESTION;
    case CRONO_SECTION_DISCURSIVES:
        return APP_ICON_PEN_NIB;
    case CRONO_SECTION_SIMULADO:
        return APP_ICON_CLIPBOARD_LIST;
    case CRONO_SECTION_SIMULADO_REVIEW:
        return APP_ICON_ARROWS_ROTATE;
    case CRONO_SECTION_OBJECTIVES:
        return APP_ICON_LIST_CHECK;
    }
    return APP_ICON_BOOK;
}

// O centro do ícone de uma seção, a partir do topo dela: no meio do título, ou no meio do
// conteúdo numa seção sem título.
static f32 crono_node_cy(App *app, const Db_CronoBlock *block, const Db_CronoBlockLinks *links,
                         Crono_SectionKind kind)
{
    if (crono_section_titled(kind)) {
        return CRONO_SECTION_HEAD * 0.5f;
    }
    return crono_section_body_height(app, block, links, kind) * 0.5f;
}

// Antes das seções: o que falta preparar, com o "Pedir preparação" (o pedido do dia inteiro, que
// lista bloco a bloco), e a nota do agente que concluiu o bloco.
static void crono_body_lead(Crono_Build *b, const Db_CronoBlock *block, f32 x, f32 width)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    if (b->waiting != 0) {
        bool asked = false;
        UI_Style line = {.width = ui_grow(1.0f),
                         .height = ui_fixed(CRONO_PREP_LINE),
                         .direction = UI_DIRECTION_ROW,
                         .align_y = UI_ALIGN_CENTER,
                         .gap = 16.0f,
                         .padding = {.left = x, .right = app->layout.compact ? 16.0f : 24.0f}};
        UI_NODE(ui, 0, 0, &line)
        {
            UI_NODE(
                ui, 0, 0,
                &(UI_Style) {.width = ui_grow(1.0f), .direction = UI_DIRECTION_COLUMN, .gap = 3.0f})
            {
                UI_TextStyle title = app->text.crono_item;
                title.font = app->fonts.semibold;
                ui_text(ui, crono_missing_label(b->waiting), &title);
                ui_text(ui,
                        S8("O resto do bloco já dá para estudar; o agente prepara o que falta."),
                        &app->text.crono_item_meta);
            }
            Str8 key = str8_fmt(app->frame_arena, "cronograma-preparar/%.*s", (int) block->key.len,
                                (const char *) block->key.data);
            asked = app_assistant_ask_button(app, key, S8("Pedir preparação")).clicked;
        }
        app_space_y(app, 16.0f);
        if (asked) {
            Crono_DayPrep prep = crono_day_prep(app, b->day_number, b->day);
            crono_propose_preparation(b, &prep, false);
        }
    }
    Str8 done = crono_done_note(app, block);
    if (done.len > 0) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f), .padding = {.left = x}})
        {
            UI_TextStyle style = app->text.crono_note;
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)}) { ui_text(ui, done, &style); }
        }
        app_space_y(app, 16.0f);
    }
}

// O corpo aberto do bloco `index`. `divider` é a cor da linha de cima (a do estado concluído
// quando o bloco está).
static void crono_block_body(Crono_Build *b, u32 index, f32 width, f32 reveal, f32 content,
                             Color divider)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Db_CronoBlock *block = &b->day->blocks[index];
    Db_CronoBlockLinks *links = app_crono_links(app, b->day->date, block->key);
    bool compact = b->compact;
    Crono_HeadCols cols = crono_head_cols(width, compact);
    Crono_Sections sections = crono_sections(app, block, links);
    Color color = crono_kind_color(app, crono_kind(block));
    f32 node = compact ? CRONO_NODE_COMPACT : CRONO_NODE;
    f32 x = cols.title_x;
    f32 box_width = cols.right - x;
    UI_Style body = {
        .width = ui_grow(1.0f),
        .height = ui_reveal(reveal),
        .direction = UI_DIRECTION_COLUMN,
    };
    UI_NODE(ui, 0, 0, &body)
    {
        app_rect(app, 1.0f, 0.0f, width - 2.0f, 1.0f, divider, 0.0f);
        UI_Style inner = {
            .width = ui_grow(1.0f),
            .direction = UI_DIRECTION_COLUMN,
            .fade = 1.0f - content,
        };
        UI_NODE(ui, 0, 0, &inner)
        {
            if (block->note.len > 0) { // a nota do agente, antes da linha do tempo
                app_space_y(app, CRONO_NOTE_TOP);
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f), .padding = {.left = x}})
                {
                    crono_note_view(app, b->day_number,
                                    crono_block_note_key(app, b->day->date, block), block->note,
                                    box_width);
                }
                app_space_y(app, sections.count > 0 ? CRONO_NOTE_AFTER : 0.0f);
            } else {
                app_space_y(app, CRONO_BODY_TOP);
            }
            crono_body_lead(b, block, x, box_width);
            for (u32 i = 0; i < sections.count; i++) {
                Crono_SectionKind kind = sections.kinds[i];
                f32 height = crono_section_height(app, block, links, kind);
                f32 head = crono_section_titled(kind) ? CRONO_SECTION_HEAD : 0.0f;
                if (i > 0) {
                    app_space_y(app, CRONO_SECTION_GAP);
                }
                UI_Style slot = {.width = ui_grow(1.0f),
                                 .height = ui_fixed(height),
                                 .direction = UI_DIRECTION_COLUMN};
                UI_NODE(ui, 0, 0, &slot)
                {
                    if (index == app->tour.block_index) { // o bloco que o tutorial mostra
                        App_Anchor anchor = APP_ANCHOR_NONE;
                        switch (kind) {
                        case CRONO_SECTION_TOPICS:
                            anchor = APP_ANCHOR_CRONO_TOPICS;
                            break;
                        case CRONO_SECTION_NOTES:
                            anchor = APP_ANCHOR_CRONO_NOTES;
                            break;
                        case CRONO_SECTION_MATERIALS:
                            anchor = APP_ANCHOR_CRONO_MATERIALS;
                            break;
                        case CRONO_SECTION_QUESTIONS:
                            anchor = APP_ANCHOR_CRONO_QUESTIONS;
                            break;
                        default:
                            break;
                        }
                        if (anchor != APP_ANCHOR_NONE) {
                            app_anchor_fill(app, anchor, 0.0f);
                        }
                    }
                    // A linha do tempo: do ícone desta seção ao da próxima (por baixo dos dois).
                    // A seção feita tem o ladrilho verde; a linha fica neutra.
                    bool waits = crono_section_waits(b, kind);
                    Color tone = waits ? theme->text_faint : color;
                    Color tile =
                        !waits && crono_section_done(b, block, links, kind) ? theme->accent : tone;
                    f32 cy = crono_node_cy(app, block, links, kind);
                    if (i + 1 < sections.count) {
                        Crono_SectionKind next = sections.kinds[i + 1];
                        f32 next_cy =
                            height + CRONO_SECTION_GAP + crono_node_cy(app, block, links, next);
                        app_rect(app, cols.node_cx - 1.0f, cy + node * 0.5f, 2.0f,
                                 next_cy - cy - node, app_alpha(tone, 0.38f), 1.0f);
                    }
                    app_icon_tile(app, app->icons[crono_section_icon(kind)],
                                  cols.node_cx - node * 0.5f, cy - node * 0.5f, node,
                                  compact ? 14.0f : 16.5f, tile);
                    switch (kind) {
                    case CRONO_SECTION_TOPICS:
                        crono_section_title(app, S8("Tópicos do dia"), (Str8) {0}, x, cols.right);
                        crono_topics_box(b, index, block, x, head, box_width, color);
                        break;
                    case CRONO_SECTION_NOTES:
                        crono_section_title(app, S8("Notas de revisão"), crono_notes_meta(b, links),
                                            x, cols.right);
                        crono_notes_box(b, links, x, head, box_width, color);
                        break;
                    case CRONO_SECTION_MATERIALS:
                        crono_section_title(app, S8("Materiais de estudo"),
                                            crono_materials_meta(app, links), x, cols.right);
                        crono_materials_box(b, links, x, head, box_width);
                        break;
                    case CRONO_SECTION_QUESTIONS:
                        crono_questions_title(app, links, x, cols.right);
                        crono_battery_box(b, links, x, head, box_width);
                        break;
                    case CRONO_SECTION_DISCURSIVES:
                        crono_discursives_title(app, links, x, cols.right);
                        crono_disc_box(b, links, x, head, box_width);
                        break;
                    case CRONO_SECTION_SIMULADO:
                        crono_simulado_card(b, links, x, 0.0f, box_width);
                        break;
                    case CRONO_SECTION_SIMULADO_REVIEW:
                        crono_simulado_review(b, links, x, 0.0f, box_width);
                        break;
                    case CRONO_SECTION_OBJECTIVES:
                        crono_objectives_title(app, block, x, cols.right);
                        crono_objectives_box(b, block, x, head, box_width);
                        break;
                    }
                }
            }
            Str8 discard = crono_discard_note(block); // o motivo do descarte, discreto
            if (discard.len > 0) {
                if (sections.count > 0 || block->note.len > 0) {
                    app_space_y(app, 16.0f);
                }
                UI_Style band = {.width = ui_grow(1.0f), .padding = {.left = x}};
                UI_NODE(ui, 0, 0, &band)
                {
                    UI_TextStyle style = app->text.crono_note;
                    style.color = theme->text_faint;
                    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(box_width)})
                    {
                        ui_text(ui, discard, &style);
                    }
                }
            }
            app_space_y(app, CRONO_BODY_BOTTOM);
        }
    }
}
