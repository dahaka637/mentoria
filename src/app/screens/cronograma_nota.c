// cronograma_nota.c — a nota do agente em markdown (a do dia, acima dos blocos, e a de cada bloco,
// no começo do corpo aberto): o dialeto das notas na Inter 14,5 das observações da Evolução, sem
// caixa. Até 6 linhas de texto corrido, ela aparece inteira; mais que isso, ou com o que não é
// texto (tabela, gráfico, imagem, código, título), a prévia de 3 linhas do texto sem a marcação (o
// resto fica para a expansão, nunca cortado ao meio) e o "Ler tudo", que abre no fluxo e fica
// lembrado na sessão, como o aberto do bloco.

#define CRONO_NOTE_LINE    21.0f // a entrelinha da prévia (a do texto da nota)
#define CRONO_NOTE_SHORT   6u    // até tantas linhas de texto corrido, inteira
#define CRONO_NOTE_PREVIEW 3u    // as linhas da prévia
#define CRONO_NOTE_BUTTON  36.0f // o "Ler tudo" e o "Recolher"

// Linhas que um parágrafo ocupa em `width` dp: estimativa pela largura total.
static f32 crono_lines(const UI_TextStyle *style, Str8 text, f32 width)
{
    f32 total = app_measure(style, text);
    return width > 1.0f ? MAX(1.0f, ceilf(total / width)) : 1.0f;
}

static UI_TextStyle crono_note_style(const App *app)
{
    UI_TextStyle style = app_text_style(app->fonts.regular, 14.5f, app->theme->text);
    style.ellipsis = false;
    return style;
}

// O texto corrido de um nó (o texto, o código e as fórmulas em linha; as quebras viram espaço); uma
// imagem marca a nota como rica.
static void crono_note_plain(Md_Node *node, Arena *arena, Str8List *out, bool *rich)
{
    Md_Walk walk = md_walk_begin(node);
    while (md_walk_next(&walk)) {
        if (!walk.entering) {
            continue;
        }
        switch (walk.node->type) {
        case MD_TEXT:
        case MD_CODE:
        case MD_MATH:
        case MD_CLOZE:
            str8_list_push(arena, out, walk.node->text);
            break;
        case MD_SOFT_BREAK:
        case MD_LINE_BREAK:
            str8_list_push(arena, out, S8(" "));
            break;
        case MD_IMAGE:
            *rich = true;
            md_walk_skip_children(&walk);
            break;
        default:
            break;
        }
    }
}

// O texto corrido dos blocos de `first` em diante, em `n->blocks`: um parágrafo, um título e cada
// item de lista (com "• " na frente) viram um elemento; a citação, a chamada e a nota de rodapé, os
// blocos de dentro. O que não é parágrafo nem lista marca a nota como rica (com a prévia); a
// tabela, o gráfico, o código e a fórmula não dão texto (aparecem só abertos).
static void crono_note_blocks(App_CronoNote *n, Arena *scratch, Md_Node *first)
{
    for (Md_Node *b = first; b != nullptr; b = b->next) {
        switch (b->type) {
        case MD_PARAGRAPH:
        case MD_HEADING:
        case MD_CALLOUT_TITLE: {
            Str8List parts = {0};
            crono_note_plain(b, scratch, &parts, &n->rich);
            str8_list_push(n->arena, &n->blocks, str8_list_join(n->arena, &parts, S8("")));
            n->rich = n->rich || b->type != MD_PARAGRAPH;
            break;
        }
        case MD_LIST:
            for (Md_Node *item = b->first; item != nullptr; item = item->next) {
                Str8List parts = {0};
                str8_list_push(scratch, &parts, S8("• "));
                crono_note_plain(item, scratch, &parts, &n->rich);
                str8_list_push(n->arena, &n->blocks, str8_list_join(n->arena, &parts, S8("")));
            }
            break;
        case MD_BLOCK_QUOTE:
        case MD_CALLOUT:
        case MD_FOOTNOTE_DEF:
            n->rich = true;
            crono_note_blocks(n, scratch, b->first);
            break;
        case MD_FRONT_MATTER:
            break;
        default:
            n->rich = true;
            break;
        }
    }
}

// Analisa `markdown` na vaga `n`: o texto corrido (crono_note_blocks) e se há o que não é texto.
static void crono_note_analyze(App_CronoNote *n, Str8 markdown)
{
    TempArena scratch = scratch_begin(&n->arena, 1);
    Md_Document doc = md_parse(scratch.arena, markdown, MD_CONCURSEIRO);
    n->blocks = (Str8List) {0};
    n->rich = doc.root == nullptr;
    if (doc.root != nullptr) {
        crono_note_blocks(n, scratch.arena, doc.root->first);
    }
    scratch_end(scratch);
}

// A vaga da nota `key` com o texto `markdown`: a mesma enquanto o texto não muda; senão a livre ou
// a usada há mais tempo, com o documento composto e a análise. Nunca uma usada neste quadro (o
// documento dela ainda vai ser pintado): sem vaga, nullptr, e a nota sai em texto simples.
static App_CronoNote *crono_note_get(App *app, Str8 key, Str8 markdown)
{
    u64 id = hash_str8(markdown, hash_str8(key, 0x6e6f7461u)) | 1u; // nunca 0 (a vaga livre)
    App_CronoNote *n = nullptr;
    for (u32 i = 0; i < APP_CRONO_NOTES; i++) {
        App_CronoNote *slot = &app->crono_notes[i];
        if (slot->id == id) {
            slot->used = app->frame_serial;
            return slot;
        }
        bool reusable = slot->id == 0 || slot->used != app->frame_serial;
        if (reusable && (n == nullptr || slot->id == 0 || (n->id != 0 && slot->used < n->used))) {
            n = slot;
        }
    }
    if (n == nullptr) {
        return nullptr;
    }
    app_doc_close(n->doc);
    if (n->arena == nullptr) {
        n->arena = arena_create(0);
    }
    arena_clear(n->arena);
    n->id = id;
    n->used = app->frame_serial;
    n->doc = app_doc_open(app, key, markdown, nullptr, 0, APP_DOC_SANS | APP_DOC_SMALL);
    crono_note_analyze(n, markdown);
    return n;
}

// Fecha os documentos das notas (a saída do app).
static void cronograma_destroy(App *app)
{
    for (u32 i = 0; i < APP_CRONO_NOTES; i++) {
        app_doc_close(app->crono_notes[i].doc);
        if (app->crono_notes[i].arena != nullptr) {
            arena_destroy(app->crono_notes[i].arena);
        }
        app->crono_notes[i] = (App_CronoNote) {0};
    }
}

// As linhas do texto corrido da nota em `width` dp; `preview` recebe as 3 primeiras (a última com
// as reticências quando há mais).
static u32 crono_note_lines(const App *app, const App_CronoNote *n, f32 width, App_Lines *preview)
{
    UI_TextStyle style = crono_note_style(app);
    u32 total = 0;
    *preview = (App_Lines) {0};
    for (Str8Node *b = n->blocks.first; b != nullptr; b = b->next) {
        App_Lines lines = app_wrap(&style, b->string, width);
        for (u32 i = 0; i < lines.count && preview->count < CRONO_NOTE_PREVIEW; i++) {
            preview->line[preview->count++] = lines.line[i];
        }
        total += lines.count;
    }
    return total;
}

static Str8 crono_note_state_key(App *app, Str8 key)
{
    return str8_fmt(app->frame_arena, "nota:%.*s", (int) key.len, (const char *) key.data);
}

// A altura da nota na largura `width` (o acordeão do bloco e quanto rolar ao abrir): a do documento
// no quadro anterior, quando ele estava à vista; senão, a conta pelas linhas.
static f32 crono_note_height(App *app, i64 day, Str8 key, Str8 markdown, f32 width)
{
    if (markdown.len == 0) {
        return 0.0f;
    }
    App_CronoNote *n = crono_note_get(app, key, markdown);
    if (n == nullptr) { // sem vaga: o texto simples
        return APP_CRONO_NOTE_LINE * crono_lines(&app->text.crono_note, markdown, width);
    }
    App_Lines preview;
    u32 lines = crono_note_lines(app, n, width, &preview);
    bool whole = !n->rich && lines <= CRONO_NOTE_SHORT;
    App_CronoOpen *open = crono_open_find(app, day, crono_note_state_key(app, key));
    if (whole || (open != nullptr && open->open)) {
        Rect last = ui_rect(app->ui, ui_id_in(0, str8_fmt(app->frame_arena, "nota-doc/%.*s",
                                                          (int) key.len, (const char *) key.data)));
        f32 doc = !rect_is_empty(last) ? (last.y1 - last.y0) / MAX(app->scale, 0.01f)
                                       : (f32) lines * CRONO_NOTE_LINE;
        return doc + (whole ? 0.0f : 8.0f + CRONO_NOTE_BUTTON);
    }
    return (f32) MIN(lines, CRONO_NOTE_PREVIEW) * CRONO_NOTE_LINE + 8.0f + CRONO_NOTE_BUTTON;
}

// O texto da nota sem a marcação, os parágrafos em linhas: para onde o markdown não é desenhado (a
// cena da folga).
static Str8 crono_note_text(App *app, Str8 key, Str8 markdown)
{
    if (markdown.len == 0) {
        return (Str8) {0};
    }
    App_CronoNote *n = crono_note_get(app, key, markdown);
    return n != nullptr ? str8_list_join(app->frame_arena, &n->blocks, S8("\n")) : markdown;
}

// A nota `markdown` (a chave `key`: "dia" ou "bloco/<chave>") do dia `day`, no nó aberto, na
// largura `width`: inteira, ou a prévia com o "Ler tudo" (e, aberta, o documento com o "Recolher").
static void crono_note_view(App *app, i64 day, Str8 key, Str8 markdown, f32 width)
{
    if (markdown.len == 0) {
        return;
    }
    UI_State *ui = app->ui;
    App_CronoNote *n = crono_note_get(app, key, markdown);
    if (n == nullptr) { // sem vaga neste quadro: o texto como está
        UI_TextStyle style = crono_note_style(app);
        style.wrap = UI_WRAP_WORDS;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)}) { ui_text(ui, markdown, &style); }
        return;
    }
    App_Lines preview;
    u32 lines = crono_note_lines(app, n, width, &preview);
    bool whole = !n->rich && lines <= CRONO_NOTE_SHORT;
    Str8 state = crono_note_state_key(app, key);
    App_CronoOpen *node = crono_open_find(app, day, state);
    bool open = whole || (node != nullptr && node->open);
    Str8 doc_key =
        str8_fmt(app->frame_arena, "nota-doc/%.*s", (int) key.len, (const char *) key.data);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN})
    {
        if (open) {
            (void) app_doc_view(app, n->doc, ui_id_in(0, doc_key), width, app->content_id);
        } else if (preview.count > 0) {
            UI_TextStyle style = crono_note_style(app);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(width),
                                 .height = ui_fixed((f32) preview.count * CRONO_NOTE_LINE)})
            {
                // As linhas da prévia; a última com as reticências quando a nota continua.
                App_Lines head = preview;
                head.count = lines > preview.count ? preview.count - 1u : preview.count;
                (void) app_lines_draw(app, &head, &style, 0.0f, CRONO_NOTE_LINE, false);
                if (head.count < preview.count) {
                    Str8 last =
                        str8_fmt(app->frame_arena, "%.*s…", (int) preview.line[head.count].len,
                                 (const char *) preview.line[head.count].data);
                    UI_TextStyle cut = style;
                    cut.ellipsis = true;
                    f32 top = (f32) head.count * CRONO_NOTE_LINE;
                    app_text_box(app, last, &cut, 0.0f,
                                 top + (CRONO_NOTE_LINE - app_text_line_height(&cut)) * 0.5f +
                                     app_text_baseline(&cut),
                                 width, UI_ALIGN_START);
                }
            }
        }
        if (!whole) {
            app_space_y(app, 8.0f);
            Str8 label = open                ? S8("Recolher")
                         : preview.count > 0 ? S8("Ler tudo")
                                             : S8("Ver a nota do agente");
            const UI_TextStyle *text = &app->text.button_small;
            f32 w = 12.0f + 11.0f + APP_BUTTON_ICON_GAP + app_measure(text, label) + 14.0f;
            App_Button button = {
                .kind = APP_BUTTON_GHOST,
                .icon = app->icons[open ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN],
                .icon_size = 11.0f,
                .label = label,
                .text = text,
                .box = {.width = ui_fixed(w), .height = ui_fixed(CRONO_NOTE_BUTTON)},
                .icon_after = true,
            };
            button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            Str8 button_key =
                str8_fmt(app->frame_arena, "nota-ler/%.*s", (int) key.len, (const char *) key.data);
            if (app_button(app, ui_id_in(0, button_key), &button).clicked) {
                if (node != nullptr) {
                    node->open = !open;
                } else {
                    crono_open_push(app, day, state, true);
                }
                app_request_frame(app);
            }
        }
    }
}
