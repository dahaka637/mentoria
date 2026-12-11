// app_doc_view.c — o renderizador de documento, última parte: a API das telas (app_internal.h,
// "Documentos"), o cache da composição e o quadro: os recolhíveis animados, a soma das alturas,
// os alvos interativos como nós da UI (links, recolhíveis, rodapés, rolagens horizontais), o
// teclado e a roda, e o desenho do que está visível (ui_node_paint).

static constexpr f32 APP_DOC_JUMP_MARGIN = 24.0f; // dp acima do destino de um salto interno
static constexpr f32 APP_DOC_WHEEL_STEP = 48.0f;  // dp por linha da roda horizontal
static constexpr f32 APP_DOC_KEY_STEP = 64.0f;    // dp por ← ou → numa rolagem horizontal

// ---- Ciclo de vida -----------------------------------------------------------------------------

// O bloco das arenas de um documento: do tamanho dele (a árvore e a composição ficam numas poucas
// vezes o markdown), de 16 KB a 1 MB. Uma fala curta do assistente não reserva o bloco de uma nota
// longa: são dezenas delas abertas na conversa.
static u64 app_doc_block(u64 markdown_len)
{
    u64 want = MAX(markdown_len, 1u) * 8u;
    u64 block = KB(16);
    while (block < want && block < MB(1)) {
        block *= 2u;
    }
    return block;
}

[[maybe_unused]] static App_Doc *app_doc_open(App *app, Str8 key, Str8 markdown,
                                              const Db_NoteImage *images, u32 image_count,
                                              u32 flags)
{
    u64 block = app_doc_block(markdown.len);
    Arena *arena = arena_create(block);
    App_Doc *doc = PUSH_STRUCT(arena, App_Doc);
    doc->app = app;
    doc->arena = arena;
    doc->layout_arena = arena_create(block);
    doc->key = hash_str8(key, 0x646F63756D656E74ULL);
    doc->flags = flags;
    doc->md = md_parse(arena, markdown, MD_CONCURSEIRO);
    if (doc->md.root == nullptr) {
        LOG_WARN("documento recusado pelo markdown: %.*s", (int) doc->md.error.len,
                 (const char *) doc->md.error.data);
    }
    doc->images = PUSH_ARRAY(arena, Db_NoteImage, image_count);
    doc->image_count = image_count;
    for (u32 i = 0; i < image_count; i++) {
        doc->images[i] = images[i];
        doc->images[i].name = str8_copy(arena, images[i].name);
        doc->images[i].type = str8_copy(arena, images[i].type);
        doc->images[i].bytes = str8_copy(arena, images[i].bytes);
    }
    const Md_Node *first = doc->md.root != nullptr ? doc->md.root->first : nullptr;
    while (first != nullptr && first->type == MD_FRONT_MATTER) {
        first = first->next;
    }
    if (first != nullptr && first->type == MD_HEADING && first->heading.level == 1) {
        doc->title = app_doc_plain(arena, first);
    }
    return doc;
}

// Tira o documento das listas do quadro (a roda horizontal) e devolve a memória.
[[maybe_unused]] static void app_doc_close(App_Doc *doc)
{
    if (doc == nullptr) {
        return;
    }
    App *app = doc->app;
    for (u32 i = 0; i < app->doc_view_count; i++) {
        if (app->doc_views[i] == doc) {
            app->doc_views[i] = app->doc_views[--app->doc_view_count];
            break;
        }
    }
    for (u32 i = 0; i < app->doc_view_next_count; i++) {
        if (app->doc_views_next[i] == doc) {
            app->doc_views_next[i] = app->doc_views_next[--app->doc_view_next_count];
            break;
        }
    }
    if (app->preview == doc) {
        app->preview = nullptr;
    }
    if (app->doc_sel == doc) {
        app->doc_sel = nullptr;
    }
    arena_destroy(doc->layout_arena);
    arena_destroy(doc->arena);
}

[[maybe_unused]] static Str8 app_doc_title(const App_Doc *doc) { return doc->title; }

// Compõe na largura `width` px, na escala e no tema do quadro. As rolagens horizontais voltam ao
// começo; o aberto dos recolhíveis vem da sessão.
static void app_doc_compose(App *app, App_Doc *doc, i32 width)
{
    arena_clear(doc->layout_arena);
    doc->layout = (App_DocLayout) {0};
    App_DocBuild b = {
        .app = app,
        .doc = doc,
        .arena = doc->layout_arena,
        .theme = app->theme,
        .scale = app->scale,
        .layout = &doc->layout,
    };
    App_DocBox *root = app_doc_new_box(&b, APP_DOC_STACK, 0.0f, (f32) width);
    doc->layout.root = root;
    if (doc->md.root != nullptr) {
        App_DocStyle body = app_doc_body_style(&b);
        App_DocFlow flow = {.style = &body};
        app_doc_blocks(&b, root, doc->md.root->first, 0.0f, (f32) width, &flow);
    }
    doc->note_back = PUSH_ARRAY(doc->layout_arena, u32, doc->layout.note_count + 1u);
    doc->composed = true;
    doc->width_px = width;
    doc->scale = app->scale;
    doc->dark = app->theme->dark;
    doc->hover = 0;
    doc->hover_link = 0;
    doc->compositions++;
}

// ---- Medida do quadro ---------------------------------------------------------------------------

// A fração aberta de um FOLD (o gráfico mostra o contrário da tabela).
static f32 app_doc_fold_fraction(const App_Doc *doc, const App_DocBox *box)
{
    f32 f = doc->layout.folds[box->fold].fraction;
    return box->invert ? 1.0f - f : f;
}

// Soma as alturas (px) com as frações dos recolhíveis e guarda o topo de cada caixa (px do topo
// do documento) e se ela aparece. A profundidade é a do markdown (limitada): a recursão também.
static f32 app_doc_measure(const App_Doc *doc, App_DocBox *box, f32 left, f32 top, f32 shown)
{
    box->left = left + box->x;
    box->top = top;
    box->shown = shown;
    if (box->kind == APP_DOC_LEAF) {
        return box->height;
    }
    f32 fraction = box->kind == APP_DOC_FOLD ? app_doc_fold_fraction(doc, box) : 1.0f;
    f32 inner_shown = fraction > 0.0f ? shown : 0.0f;
    f32 y = box->pad_top;
    for (App_DocBox *child = box->first; child != nullptr; child = child->next) {
        y += child->space;
        y += app_doc_measure(doc, child, box->left, top + y, inner_shown);
    }
    y += box->pad_bottom;
    box->height = box->kind == APP_DOC_FOLD ? app_doc_round(y * fraction) : y;
    box->offset = y - box->height;
    return box->height;
}

// O id de um alvo: derivado do id do documento (o mesmo antes e dentro do nó dele) e de quem o
// alvo é (os botões de um baralho têm o mesmo id em todas as páginas: o foco fica ao trocar).
static UI_Id app_doc_target_key(const App_Doc *doc, App_DocTargetKind kind, u32 index, u32 part)
{
    u64 key = (u64) kind << 60u ^ (u64) index << 24u ^ (u64) part;
    UI_Id id = hash_u64(doc->id ^ hash_u64(key + 0x7461726765ULL));
    return id != 0 ? id : 1;
}

static UI_Id app_doc_target_id(const App_Doc *doc, const App_DocTarget *target)
{
    return app_doc_target_key(doc, target->kind, target->index, target->part);
}

// O alvo está no quadro: a folha dele aparece (fora de um recolhível fechado, na página à vista de
// um baralho) e o recolhível de que ele depende está como ele pede (as alternativas até a resposta,
// o Refazer depois). Os outros não recebem clique, hover nem Tab.
static bool app_doc_target_live(const App_DocLayout *layout, const App_DocTarget *target)
{
    return target->leaf->shown > 0.0f &&
           (target->gate == 0 || layout->folds[target->gate - 1u].open == target->gate_open);
}

static UI_Id app_doc_fold_id(const App_Doc *doc, u32 fold)
{
    UI_Id id = hash_u64(doc->key ^ hash_u64((u64) doc->layout.folds[fold].node + 0xF01DULL));
    return id != 0 ? id : 1;
}

// ---- Ações --------------------------------------------------------------------------------------

// Lembra na sessão o estado `kind` do nó `node` do documento `doc` (App_DocState).
static void app_doc_remember(App *app, u64 doc, App_DocStateKind kind, u32 node, bool open,
                             u32 value)
{
    for (App_DocState *state = app->doc_states; state != nullptr; state = state->next) {
        if (state->doc == doc && state->kind == kind && state->node == node) {
            state->open = open;
            state->value = value;
            return;
        }
    }
    App_DocState *state = PUSH_STRUCT(app->doc_keep_arena, App_DocState);
    *state = (App_DocState) {.next = app->doc_states,
                             .doc = doc,
                             .node = node,
                             .kind = kind,
                             .open = open,
                             .value = value};
    app->doc_states = state;
}

static void app_doc_toggle(App *app, App_Doc *doc, u32 fold, bool open)
{
    App_DocFold *f = &doc->layout.folds[fold];
    f->open = open;
    app_doc_remember(app, doc->key, APP_DOC_STATE_FOLD, f->node, open, 0);
}

// Põe o cartão `card` à vista no baralho `deck` (o que sai desvira).
static void app_doc_deck_go(App *app, App_Doc *doc, u32 deck, u32 card)
{
    App_DocLayout *layout = &doc->layout;
    App_DocDeck *d = &layout->decks[deck];
    if (card == d->current || card >= d->count) {
        return;
    }
    u32 back = d->fold + 2u * d->current + 1u;
    if (layout->folds[back].open) {
        app_doc_toggle(app, doc, back, false);
    }
    layout->folds[d->fold + 2u * d->current].open = false;
    layout->folds[d->fold + 2u * card].open = true;
    d->current = card;
    app_doc_remember(app, doc->key, APP_DOC_STATE_DECK, d->node, false, card);
}

// Responde o teste `quiz` com a alternativa `chosen` (1 + o índice; 0 = de novo, sem resposta).
static void app_doc_quiz_answer(App *app, App_Doc *doc, u32 quiz, u32 chosen)
{
    App_DocLayout *layout = &doc->layout;
    App_DocQuiz *q = &layout->quizzes[quiz];
    q->chosen = chosen;
    layout->folds[q->fold].open = chosen != 0;
    for (u32 k = 0; k < q->count; k++) {
        layout->folds[q->fold + 1u + k].open = chosen == k + 1u;
    }
    app_doc_remember(app, doc->key, APP_DOC_STATE_QUIZ, q->node, false, chosen);
}

// O veredito de um teste respondido ("Você acertou: B." ou "Você marcou A; a certa é B."), na
// arena do quadro; vazio sem resposta.
static Str8 app_doc_quiz_verdict(App *app, const App_DocQuiz *q)
{
    if (q->chosen == 0) {
        return (Str8) {0};
    }
    u32 mine = q->chosen - 1u;
    Str8 letter = str8_prefix(q->names[mine], 1);
    if (q->right[mine]) {
        return str8_fmt(app->frame_arena, "Você acertou: %.*s.", (int) letter.len,
                        (const char *) letter.data);
    }
    u32 right = 0;
    while (right + 1u < q->count && !q->right[right]) {
        right++;
    }
    Str8 good = str8_prefix(q->names[right], 1);
    return str8_fmt(app->frame_arena, "Você marcou %.*s; a certa é %.*s.", (int) letter.len,
                    (const char *) letter.data, (int) good.len, (const char *) good.data);
}

// Rola o contêiner do documento até `y` px do topo dele (com a margem do salto).
static void app_doc_jump(App *app, App_Doc *doc, f32 y)
{
    if (doc->scroll == 0) {
        return;
    }
    UI_State *ui = app->ui;
    Rect rect = ui_rect(ui, doc->id);
    UI_Scroll scroll = ui_scroll(ui, doc->scroll);
    if (rect_is_empty(scroll.view)) {
        return;
    }
    f32 content = rect.y0 - scroll.view.y0 + scroll.offset; // o topo do documento no conteúdo
    f32 target = MAX(0.0f, content + y - APP_DOC_JUMP_MARGIN * app->scale);
    ui_scroll_to(ui, doc->scroll, target, ui_motion(UI_DURATION_MEDIUM));
}

// Abre os recolhíveis que contêm `target` (busca na árvore). true se `box` contém `target`.
static bool app_doc_open_around(App *app, App_Doc *doc, App_DocBox *box, const App_DocBox *target)
{
    if (box == target) {
        return true;
    }
    for (App_DocBox *child = box->first; child != nullptr; child = child->next) {
        if (app_doc_open_around(app, doc, child, target)) {
            const App_DocFold *fold =
                box->kind == APP_DOC_FOLD ? &doc->layout.folds[box->fold] : nullptr;
            if (fold != nullptr && !box->invert && !fold->open) {
                if (fold->role == APP_DOC_FOLD_PAGE) {
                    app_doc_deck_go(app, doc, fold->owner, fold->slot); // o cartão de dentro
                } else {
                    app_doc_toggle(app, doc, box->fold, true);
                }
            }
            return true;
        }
    }
    return false;
}

// O título da âncora `#nome` (exato; senão sem caixa nem acento). UINT32_MAX = nenhum.
static u32 app_doc_find_anchor(const App_Doc *doc, Str8 anchor)
{
    const App_DocLayout *layout = &doc->layout;
    for (u32 i = 0; i < layout->heading_count; i++) {
        if (str8_equal(layout->headings[i].anchor, anchor)) {
            return i;
        }
    }
    for (u32 i = 0; i < layout->heading_count; i++) {
        u64 begin = 0;
        u64 end = 0;
        Str8 other = layout->headings[i].anchor;
        if (str8_find_folded(other, anchor, &begin, &end) && begin == 0 && end == other.len) {
            return i;
        }
    }
    return UINT32_MAX;
}

[[maybe_unused]] static void app_doc_scroll_to(App *app, App_Doc *doc, u32 heading)
{
    if (!doc->composed || heading >= doc->layout.heading_count) {
        return;
    }
    App_DocBox *box = doc->layout.heading_boxes[heading];
    app_doc_open_around(app, doc, doc->layout.root, box);
    app_doc_jump(app, doc, box->top);
}

[[maybe_unused]] static u32 app_doc_headings(const App_Doc *doc, const App_DocHeading **headings)
{
    *headings = doc->layout.headings;
    return doc->composed ? doc->layout.heading_count : 0;
}

// O alvo de uma referência ao rodapé `number` (a primeira), ou UINT32_MAX.
static u32 app_doc_note_ref(const App_Doc *doc, u32 number)
{
    for (u32 i = 0; i < doc->layout.target_count; i++) {
        const App_DocTarget *t = &doc->layout.targets[i];
        if (t->kind == APP_DOC_TARGET_NOTE_REF && t->index == number) {
            return i;
        }
    }
    return UINT32_MAX;
}

static u32 app_doc_note_target(const App_Doc *doc, u32 number)
{
    for (u32 i = 0; i < doc->layout.target_count; i++) {
        const App_DocTarget *t = &doc->layout.targets[i];
        if (t->kind == APP_DOC_TARGET_NOTE && t->index == number) {
            return i;
        }
    }
    return UINT32_MAX;
}

// O clique (ou Enter) num alvo.
static void app_doc_activate(App *app, App_Doc *doc, u32 index, bool keyboard,
                             App_DocEvents *events)
{
    App_DocLayout *layout = &doc->layout;
    App_DocTarget *target = &layout->targets[index];
    switch (target->kind) {
    case APP_DOC_TARGET_LINK: {
        Str8 url = layout->links[target->index].url;
        if (url.len > 0 && url.data[0] == '#') {
            u32 heading = app_doc_find_anchor(doc, str8_skip(url, 1));
            if (heading != UINT32_MAX) {
                app_doc_scroll_to(app, doc, heading);
                events->jumped = true;
            } else if ((doc->flags & APP_DOC_ANCHORS_OUT) != 0) {
                events->anchor = str8_copy(app->frame_arena, str8_skip(url, 1));
            } else {
                app_notice(app,
                           str8_fmt(app->frame_arena, "Este documento não tem a seção \"%.*s\"",
                                    (int) url.len - 1, (const char *) url.data + 1));
            }
        } else if (str8_starts_with(url, S8("https://")) || str8_starts_with(url, S8("http://"))) {
            app->io.link_open = app_open(app, url);
            events->opened = url;
        } else {
            app_notice(app, str8_fmt(app->frame_arena, "O app não abre este link: %.*s",
                                     (int) url.len, (const char *) url.data));
        }
        break;
    }
    case APP_DOC_TARGET_FOLD: {
        App_DocFold *fold = &layout->folds[target->index];
        app_doc_toggle(app, doc, target->index, !fold->open);
        events->fold_toggled = true;
        break;
    }
    case APP_DOC_TARGET_NOTE_REF: {
        u32 number = target->index;
        if (number >= 1 && number <= layout->note_count && layout->notes[number - 1] != nullptr) {
            doc->note_back[number] = index + 1;
            app_doc_jump(app, doc, layout->notes[number - 1]->top);
            events->jumped = true;
            u32 back = app_doc_note_target(doc, number);
            if (keyboard && back != UINT32_MAX) {
                ui_focus_set(app->ui, app_doc_target_id(doc, &layout->targets[back]), true);
            }
        }
        break;
    }
    case APP_DOC_TARGET_NOTE: {
        u32 number = target->index;
        u32 back = number <= layout->note_count && doc->note_back[number] != 0
                       ? doc->note_back[number] - 1
                       : app_doc_note_ref(doc, number);
        if (back != UINT32_MAX) {
            const App_DocTarget *ref = &layout->targets[back];
            app_doc_open_around(app, doc, layout->root, ref->leaf);
            app_doc_jump(app, doc, ref->leaf->top + ref->rect.y0);
            events->jumped = true;
            if (keyboard) {
                ui_focus_set(app->ui, app_doc_target_id(doc, ref), true);
            }
        }
        break;
    }
    case APP_DOC_TARGET_DECK: {
        App_DocDeck *deck = &layout->decks[target->index];
        if (target->part == APP_DOC_DECK_FLIP) {
            u32 back = deck->fold + 2u * deck->current + 1u;
            app_doc_toggle(app, doc, back, !layout->folds[back].open);
        } else {
            u32 step = target->part == APP_DOC_DECK_NEXT ? 1u : deck->count - 1u;
            app_doc_deck_go(app, doc, target->index, (deck->current + step) % deck->count);
        }
        events->fold_toggled = true;
        break;
    }
    case APP_DOC_TARGET_QUIZ: {
        bool redo = target->part == APP_DOC_QUIZ_REDO;
        app_doc_quiz_answer(app, doc, target->index, redo ? 0u : target->part + 1u);
        events->fold_toggled = true;
        // O foco vai para onde a ação continua: o Refazer depois da resposta, a primeira
        // alternativa depois do Refazer (o alvo clicado sai do quadro).
        if (keyboard) {
            ui_focus_set(app->ui,
                         app_doc_target_key(doc, APP_DOC_TARGET_QUIZ, target->index,
                                            redo ? 0u : APP_DOC_QUIZ_REDO),
                         true);
        }
        break;
    }
    case APP_DOC_TARGET_CHART:
    case APP_DOC_TARGET_SCROLL:
        break;
    }
}

// Rola a folha `scroller` em `delta` px (limitado ao conteúdo). true se andou.
static bool app_doc_scroll_by(App_Doc *doc, u32 scroller, f32 delta)
{
    App_DocScroller *s = &doc->layout.scrollers[scroller];
    f32 limit = MAX(0.0f, s->content - rect_width(s->view));
    f32 next = f32_clamp(s->offset + delta, 0.0f, limit);
    bool moved = next != s->offset;
    s->offset = next;
    return moved;
}

// A roda horizontal (ou Shift + roda) sobre uma folha que rola na horizontal, num documento
// desenhado no quadro anterior. Chamada antes da UI: true consome o evento.
static bool app_doc_wheel(App *app, const InputEvent *event)
{
    f32 lines = event->wheel.x;
    if (lines == 0.0f && (event->mods & MOD_SHIFT) != 0) {
        lines = -event->wheel.y;
    }
    if (lines == 0.0f) {
        return false;
    }
    for (u32 d = 0; d < app->doc_view_count; d++) {
        App_Doc *doc = app->doc_views[d];
        for (u32 i = 0; doc->composed && i < doc->layout.scroller_count; i++) {
            if (rect_contains(doc->layout.scrollers[i].screen, event->position)) {
                if (app_doc_scroll_by(doc, i, lines * APP_DOC_WHEEL_STEP * app->scale)) {
                    app_request_frame(app);
                }
                return true;
            }
        }
    }
    return false;
}

// ---- Seleção e cópia de texto -------------------------------------------------------------------
// A seleção é um par de deslocamentos no fluxo de texto da composição (App_DocSelAtom): arrastar,
// duplo clique (palavra), triplo (parágrafo), Shift + clique (estende), Ctrl+A e Ctrl+C. Atravessa
// os blocos na ordem da leitura. A cópia é texto puro: as fórmulas levam o LaTeX, o código as
// linhas, a tabela uma linha por quebra e as células por tabulação.
// shortcut: a cópia não leva o markdown cru (o glifo não guarda o byte de origem), nem os
// marcadores das listas; levar os intervalos de Md_Node se o dono pedir para colar com formatação.

static constexpr f32 APP_DOC_DOUBLE_DP = 5.0f; // o segundo clique, perto (dp) e logo depois
static constexpr u64 APP_DOC_DOUBLE_US = 500000u;
static constexpr f32 APP_DOC_EDGE_DP = 36.0f;       // a faixa do arrasto que rola o documento
static constexpr f32 APP_DOC_AUTOSCROLL_DP = 28.0f; // o máximo por quadro

static Rect app_doc_offset(Rect r, f32 x, f32 y);

typedef struct App_DocHit {
    u32 offset; // o ponto do fluxo mais perto do ponteiro (entre dois átomos)
    u32 atom;   // o átomo sob o ponteiro (início); no fluxo, ele vale a palavra do duplo clique
    f32 dy;     // px de distância da linha (0 = sobre ela)
    f32 dx;
} App_DocHit;

// Um trecho do fluxo que sai do texto à vista: as linhas de uma folha escondida, ou a resposta
// de uma lacuna fechada (que vira "…").
typedef struct App_DocCut {
    u32 begin, end;
    bool cloze;
} App_DocCut;

static int app_doc_cut_order(const void *a, const void *b)
{
    u32 x = ((const App_DocCut *) a)->begin;
    u32 y = ((const App_DocCut *) b)->begin;
    return x < y ? -1 : (x > y ? 1 : 0);
}

// O texto do documento sem o que não está à vista: as linhas das folhas escondidas (dentro de um
// recolhível fechado, numa página do baralho que não aparece) e as respostas das lacunas fechadas;
// o resto fica na ordem (em `arena`).
static Str8 app_doc_visible_text(Arena *arena, const App_DocLayout *layout)
{
    TempArena scratch = scratch_begin(&arena, 1);
    App_DocCut *cuts = PUSH_ARRAY_NO_ZERO(scratch.arena, App_DocCut,
                                          layout->sel_line_count + layout->fold_count + 1u);
    u32 count = 0;
    for (u32 i = 0; i < layout->sel_line_count; i++) {
        const App_DocSelLine *line = &layout->sel_lines[i];
        if (line->count > 0 && line->leaf->shown <= 0.0f) {
            const App_DocSelAtom *atoms = &layout->sel_atoms[line->first];
            cuts[count++] = (App_DocCut) {atoms[0].begin, atoms[line->count - 1].end, false};
        }
    }
    for (u32 i = 0; i < layout->fold_count; i++) {
        const App_DocFold *fold = &layout->folds[i];
        if (fold->role == APP_DOC_FOLD_CLOZE && !fold->open && fold->text_end > fold->text_begin) {
            cuts[count++] = (App_DocCut) {fold->text_begin, fold->text_end, true};
        }
    }
    qsort(cuts, count, sizeof(*cuts), app_doc_cut_order);
    static const Str8 hidden = APP_STR8_INIT("…");
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, layout->text_len + (u64) count * hidden.len + 1u);
    u32 len = 0;
    u32 cursor = 0;
    for (u32 i = 0; i < count; i++) {
        u32 begin = MIN(cuts[i].begin, layout->text_len);
        u32 end = MIN(MAX(cuts[i].end, begin), layout->text_len);
        if (end <= cursor) {
            continue; // dentro de um trecho já pulado (a lacuna numa folha escondida)
        }
        begin = MAX(begin, cursor);
        memcpy(out + len, layout->text + cursor, begin - cursor);
        len += begin - cursor;
        if (cuts[i].cloze) {
            memcpy(out + len, hidden.data, hidden.len);
            len += (u32) hidden.len;
        }
        cursor = end;
    }
    memcpy(out + len, layout->text + cursor, layout->text_len - cursor);
    len += layout->text_len - cursor;
    scratch_end(scratch);
    return str8(out, len);
}

// A linha selecionável mais perto de `p` (px da tela) e o ponto do fluxo nela. false se o
// documento não tem texto à vista.
static bool app_doc_hit_text(const App_Doc *doc, V2 p, App_DocHit *hit)
{
    const App_DocLayout *layout = &doc->layout;
    Rect origin = ui_rect(doc->app->ui, doc->id);
    bool found = false;
    for (u32 i = 0; i < layout->sel_line_count; i++) {
        const App_DocSelLine *line = &layout->sel_lines[i];
        const App_DocBox *leaf = line->leaf;
        if (leaf->shown <= 0.0f || line->count == 0) {
            continue;
        }
        f32 shift = line->scrolls && leaf->scroller != 0
                        ? layout->scrollers[leaf->scroller - 1].offset
                        : 0.0f;
        f32 ox = origin.x0 + leaf->left - shift;
        f32 y0 = origin.y0 + leaf->top + line->y0;
        f32 y1 = origin.y0 + leaf->top + line->y1;
        const App_DocSelAtom *atoms = &layout->sel_atoms[line->first];
        f32 x0 = ox + atoms[0].x0;
        f32 x1 = ox + atoms[line->count - 1].x1;
        f32 dy = p.y < y0 ? y0 - p.y : (p.y > y1 ? p.y - y1 : 0.0f);
        f32 dx = p.x < x0 ? x0 - p.x : (p.x > x1 ? p.x - x1 : 0.0f);
        if (found && (dy > hit->dy || (dy == hit->dy && dx >= hit->dx))) {
            continue;
        }
        found = true;
        hit->dy = dy;
        hit->dx = dx;
        hit->offset = atoms[line->count - 1].end;
        hit->atom = atoms[line->count - 1].begin;
        for (u32 a = 0; a < line->count; a++) {
            if (p.x < ox + atoms[a].x1) {
                bool left = p.x < ox + (atoms[a].x0 + atoms[a].x1) * 0.5f;
                hit->offset = left ? atoms[a].begin : atoms[a].end;
                hit->atom = atoms[a].begin;
                break;
            }
        }
    }
    return found;
}

// 0 espaço, 1 letra, algarismo ou byte de caractere multibyte, 2 pontuação.
static u32 app_doc_byte_class(u8 c)
{
    if (c == ' ' || c == '\t' || c == '\n') {
        return 0;
    }
    return (c >= 0x80u || c == '_' || (c >= '0' && c <= '9') ||
            ((c | 0x20u) >= 'a' && (c | 0x20u) <= 'z'))
               ? 1u
               : 2u;
}

// A palavra (o trecho de bytes da mesma classe) ou, com `paragraph`, o parágrafo (entre quebras e
// tabulações) que contém o byte `at` do fluxo.
static void app_doc_range_at(const App_Doc *doc, u32 at, bool paragraph, u32 *from, u32 *to)
{
    const u8 *t = doc->layout.text;
    u32 len = doc->layout.text_len;
    if (len == 0) {
        *from = *to = 0;
        return;
    }
    at = MIN(at, len - 1u);
    u32 begin = at;
    u32 end = at + 1u;
    if (paragraph) {
        while (begin > 0 && t[begin - 1u] != '\n' && t[begin - 1u] != '\t') {
            begin--;
        }
        while (end < len && t[end] != '\n' && t[end] != '\t') {
            end++;
        }
    } else {
        u32 cls = app_doc_byte_class(t[at]);
        while (begin > 0 && app_doc_byte_class(t[begin - 1u]) == cls) {
            begin--;
        }
        while (end < len && app_doc_byte_class(t[end]) == cls) {
            end++;
        }
    }
    *from = begin;
    *to = end;
}

static bool app_doc_has_selection(const App_Doc *doc)
{
    return doc != nullptr && doc->sel_anchor != doc->sel_focus;
}

static void app_doc_clear_selection(App *app)
{
    if (app->doc_sel != nullptr) {
        app->doc_sel->sel_anchor = app->doc_sel->sel_focus = 0;
        app->doc_sel->selecting = false;
    }
    app->doc_sel = nullptr;
}

// Move a ponta móvel da seleção para `offset`, sem soltar a faixa do clique (`sel_from`..`sel_to`:
// a palavra ou o parágrafo do duplo e do triplo clique; um ponto no clique simples).
static void app_doc_extend(App_Doc *doc, u32 offset)
{
    if (offset < doc->sel_from) {
        doc->sel_anchor = doc->sel_to;
        doc->sel_focus = offset;
    } else {
        doc->sel_anchor = doc->sel_from;
        doc->sel_focus = MAX(offset, doc->sel_to);
    }
}

// O documento sob `p` (px) cujo texto um clique começa a selecionar: o ponteiro dentro do nó dele e
// da área visível, e fora dos alvos (links, recolhíveis, gráficos), que são cliques.
static bool app_doc_press_area(const App *app, const App_Doc *doc, V2 p)
{
    if (!doc->composed || doc->layout.text_len == 0) {
        return false;
    }
    Rect rect = ui_rect(app->ui, doc->id);
    if (rect_is_empty(rect) || !rect_contains(rect, p)) {
        return false;
    }
    if (doc->scroll != 0) {
        Rect view = ui_scroll(app->ui, doc->scroll).view;
        if (!rect_is_empty(view) && !rect_contains(view, p)) {
            return false;
        }
    }
    const App_DocLayout *layout = &doc->layout;
    for (u32 i = 0; i < layout->target_count; i++) {
        const App_DocTarget *target = &layout->targets[i];
        const App_DocBox *leaf = target->leaf;
        if (!app_doc_target_live(layout, target)) {
            continue;
        }
        f32 shift = target->scrolls && leaf->scroller != 0
                        ? layout->scrollers[leaf->scroller - 1].offset
                        : 0.0f;
        Rect at = {
            rect.x0 + leaf->left + target->rect.x0 - shift, rect.y0 + leaf->top + target->rect.y0,
            rect.x0 + leaf->left + target->rect.x1 - shift, rect.y0 + leaf->top + target->rect.y1};
        if (rect_contains(at, p)) {
            return false;
        }
    }
    return true;
}

// O botão esquerdo apertado em `event->position`: começa uma seleção no documento sob o ponteiro
// (um clique simples zera a anterior) ou, fora de qualquer texto, tira a seleção. Não consome o
// evento.
static void app_doc_mouse_down(App *app, const InputEvent *event)
{
    for (u32 d = 0; d < app->doc_view_count; d++) {
        App_Doc *doc = app->doc_views[d];
        App_DocHit hit;
        if (!app_doc_press_area(app, doc, event->position) ||
            !app_doc_hit_text(doc, event->position, &hit)) {
            continue;
        }
        bool had_caret = app->doc_sel == doc; // um clique anterior deixou o ponto de partida
        if (!had_caret) {
            app_doc_clear_selection(app);
        }
        app->doc_sel = doc;
        f32 near = APP_DOC_DOUBLE_DP * app->scale;
        V2 delta = v2_sub(event->position, doc->sel_click_at);
        bool again = doc->sel_clicks > 0 && app->time_us - doc->sel_click_us <= APP_DOC_DOUBLE_US &&
                     delta.x * delta.x + delta.y * delta.y <= near * near;
        doc->sel_clicks = again ? doc->sel_clicks + 1u : 1u;
        doc->sel_click_us = app->time_us;
        doc->sel_click_at = event->position;
        if (doc->sel_clicks >= 2) {
            app_doc_range_at(doc, hit.atom, doc->sel_clicks >= 3, &doc->sel_from, &doc->sel_to);
            doc->sel_anchor = doc->sel_from;
            doc->sel_focus = doc->sel_to;
        } else if ((event->mods & MOD_SHIFT) != 0 && had_caret) {
            doc->sel_from = doc->sel_to = doc->sel_anchor;
            app_doc_extend(doc, hit.offset);
        } else {
            doc->sel_from = doc->sel_to = doc->sel_anchor = doc->sel_focus = hit.offset;
        }
        doc->selecting = true;
        app_request_frame(app);
        return;
    }
    if (app->doc_sel != nullptr) {
        app_doc_clear_selection(app);
        app_request_frame(app);
    }
}

// O texto selecionado (na arena do quadro); vazio sem seleção.
// O papel e o nome de um alvo do documento (ui.h, "Semântica").
static void app_doc_target_semantic(App *app, const App_DocLayout *layout,
                                    const App_DocTarget *target)
{
    UI_Semantic s = {0};
    switch (target->kind) {
    case APP_DOC_TARGET_LINK: {
        // O texto do link é o nome, e o destino, a descrição (o nome era a URL).
        const App_DocLink *link = &layout->links[target->index];
        s = (UI_Semantic) {.role = UI_ROLE_LINK,
                           .name = link->name.len > 0 ? link->name : link->url,
                           .description = link->name.len > 0 ? link->url : (Str8) {0}};
        break;
    }
    case APP_DOC_TARGET_FOLD: {
        // Cada botão diz o que abre: a pergunta pelo número, o recolhível pelo título, o gráfico
        // pela troca, a lacuna pela resposta quando aberta (eram todos "Mostrar a resposta" ou
        // "Recolhível").
        const App_DocFold *fold = &layout->folds[target->index];
        Str8 name = fold->name.len > 0 ? fold->name : S8("Recolhível");
        Str8 description = {0};
        switch (fold->role) {
        case APP_DOC_FOLD_QUESTION:
            name = app_semantic_fmt(app, "%s a resposta da pergunta %u",
                                    fold->open ? "Esconder" : "Mostrar", fold->number);
            break;
        case APP_DOC_FOLD_CHART:
            name = fold->open ? S8("Ver gráfico") : S8("Ver tabela");
            break;
        case APP_DOC_FOLD_CLOZE:
            name = fold->open ? fold->name : S8("Mostrar a lacuna");
            description = fold->open ? S8("Lacuna")
                          : fold->hint.len > 0
                              ? app_semantic_fmt(app, "Dica: %.*s", (int) fold->hint.len,
                                                 (const char *) fold->hint.data)
                              : (Str8) {0};
            break;
        default:
            break;
        }
        s = (UI_Semantic) {
            .role = UI_ROLE_BUTTON,
            .name = name,
            .description = description,
            .states = fold->open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED,
        };
        break;
    }
    case APP_DOC_TARGET_DECK: {
        const App_DocDeck *deck = &layout->decks[target->index];
        if (target->part == APP_DOC_DECK_FLIP) {
            bool open = layout->folds[deck->fold + 2u * deck->current + 1u].open;
            s = (UI_Semantic) {
                .role = UI_ROLE_BUTTON,
                .name = app_semantic_fmt(app, "%s o verso do cartão %u de %u",
                                         open ? "Esconder" : "Mostrar", deck->current + 1u,
                                         deck->count),
                .states = open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED,
            };
        } else {
            s = (UI_Semantic) {.role = UI_ROLE_BUTTON,
                               .name = target->part == APP_DOC_DECK_NEXT ? S8("Próximo cartão")
                                                                         : S8("Cartão anterior")};
        }
        break;
    }
    case APP_DOC_TARGET_QUIZ: {
        const App_DocQuiz *quiz = &layout->quizzes[target->index];
        if (target->part == APP_DOC_QUIZ_REDO) {
            s = (UI_Semantic) {.role = UI_ROLE_BUTTON,
                               .name = app_semantic_fmt(app, "Refazer o teste %u", quiz->number),
                               .description = app_doc_quiz_verdict(app, quiz)};
        } else {
            s = (UI_Semantic) {.role = UI_ROLE_RADIO, .name = quiz->names[target->part]};
        }
        break;
    }
    case APP_DOC_TARGET_NOTE_REF:
        s = (UI_Semantic) {.role = UI_ROLE_LINK,
                           .name = app_semantic_fmt(app, "Nota %u", target->index)};
        break;
    case APP_DOC_TARGET_NOTE:
        s = (UI_Semantic) {.role = UI_ROLE_LINK,
                           .name =
                               app_semantic_fmt(app, "Voltar ao texto da nota %u", target->index)};
        break;
    case APP_DOC_TARGET_CHART:
        s = (UI_Semantic) {.role = UI_ROLE_IMAGE,
                           .name = target->chart != nullptr && target->chart->title.len > 0
                                       ? target->chart->title
                                       : S8("Gráfico")};
        break;
    case APP_DOC_TARGET_SCROLL:
        s = (UI_Semantic) {.role = UI_ROLE_GROUP, .name = S8("Conteúdo que rola na horizontal")};
        break;
    }
    ui_semantic(app->ui, &s);
}

static Str8 app_doc_selected_text(const App *app)
{
    const App_Doc *doc = app->doc_sel;
    if (!app_doc_has_selection(doc)) {
        return (Str8) {0};
    }
    u32 from = MIN(MIN(doc->sel_anchor, doc->sel_focus), doc->layout.text_len);
    u32 to = MIN(MAX(doc->sel_anchor, doc->sel_focus), doc->layout.text_len);
    return str8_copy(app->frame_arena, str8(doc->layout.text + from, to - from));
}

// Ctrl+C: o texto selecionado vai para a área de transferência. true se havia o que copiar.
static bool app_doc_copy(App *app)
{
    Str8 text = app_doc_selected_text(app);
    if (text.len == 0) {
        return false;
    }
    app->doc_clip = text;
    return true;
}

// Seleciona o documento inteiro (o Ctrl+A e o "Selecionar tudo" do menu de contexto). false se ele
// não tem texto.
static bool app_doc_select_document(App *app, App_Doc *target)
{
    if (target == nullptr || !target->composed || target->layout.text_len == 0) {
        return false;
    }
    if (app->doc_sel != target) {
        app_doc_clear_selection(app);
    }
    app->doc_sel = target;
    target->sel_anchor = target->sel_from = 0;
    target->sel_focus = target->sel_to = target->layout.text_len;
    app_request_frame(app);
    return true;
}

// Ctrl+A: seleciona o documento sob o ponteiro, senão o da seleção, senão o primeiro à vista.
// true se havia um documento.
static bool app_doc_select_all(App *app)
{
    App_Doc *target = nullptr;
    for (u32 d = 0; d < app->doc_view_count && target == nullptr; d++) {
        Rect rect = ui_rect(app->ui, app->doc_views[d]->id);
        target =
            !rect_is_empty(rect) && rect_contains(rect, app->mouse) ? app->doc_views[d] : nullptr;
    }
    target = target != nullptr ? target : app->doc_sel;
    target = target != nullptr ? target : (app->doc_view_count > 0 ? app->doc_views[0] : nullptr);
    return app_doc_select_document(app, target);
}

// O cursor sobre um texto selecionável (o I do texto), se o ponteiro está num e nenhum outro nó o
// quer: o do quadro (`current`) só muda se era o padrão.
static UI_Cursor app_doc_cursor(const App *app, UI_Cursor current)
{
    if (current != UI_CURSOR_DEFAULT || ui_modal_active(app->ui)) {
        return current;
    }
    for (u32 d = 0; d < app->doc_view_count; d++) {
        const App_Doc *doc = app->doc_views[d];
        App_DocHit hit;
        if (app_doc_press_area(app, doc, app->mouse) && app_doc_hit_text(doc, app->mouse, &hit) &&
            hit.dy == 0.0f && hit.dx == 0.0f) {
            return UI_CURSOR_TEXT;
        }
    }
    return current;
}

// O arrasto em curso, uma vez por quadro: a ponta móvel vai ao ponteiro e, com ele fora da área
// visível, o documento rola (mais depressa quanto mais longe).
static void app_doc_drag(App *app, App_Doc *doc)
{
    if (!doc->selecting) {
        return;
    }
    if (!app->mouse_down) {
        doc->selecting = false;
        return;
    }
    App_DocHit hit;
    if (app_doc_hit_text(doc, app->mouse, &hit)) {
        app_doc_extend(doc, hit.offset);
    }
    if (doc->scroll != 0) {
        UI_Scroll scroll = ui_scroll(app->ui, doc->scroll);
        f32 edge = APP_DOC_EDGE_DP * app->scale;
        f32 upper = scroll.view.y0 + edge;
        f32 lower = scroll.view.y1 - edge;
        f32 away = app->mouse.y < upper ? app->mouse.y - upper
                                        : (app->mouse.y > lower ? app->mouse.y - lower : 0.0f);
        if (away != 0.0f && !rect_is_empty(scroll.view)) {
            f32 step = f32_clamp(away * 0.25f, -APP_DOC_AUTOSCROLL_DP * app->scale,
                                 APP_DOC_AUTOSCROLL_DP * app->scale);
            ui_scroll_to(app->ui, doc->scroll, scroll.offset + step, ui_motion(0));
        }
    }
    app_request_frame(app); // enquanto o botão estiver apertado, o próximo quadro já vem
}

// O realce da seleção nas linhas de `box`, atrás do texto dele.
static void app_doc_draw_selection(const App_Doc *doc, R_Frame *render, const App_DocBox *box,
                                   f32 left, f32 top, Rect visible)
{
    if (!app_doc_has_selection(doc) || box->sel_count == 0) {
        return;
    }
    u32 from = MIN(doc->sel_anchor, doc->sel_focus);
    u32 to = MAX(doc->sel_anchor, doc->sel_focus);
    const App_DocLayout *layout = &doc->layout;
    const App_DocScroller *scroller =
        box->scroller != 0 ? &layout->scrollers[box->scroller - 1] : nullptr;
    for (u32 i = box->sel_first; i < box->sel_first + box->sel_count; i++) {
        const App_DocSelLine *line = &layout->sel_lines[i];
        const App_DocSelAtom *atoms = &layout->sel_atoms[line->first];
        f32 x0 = 0.0f;
        f32 x1 = 0.0f;
        bool any = false;
        for (u32 a = 0; a < line->count; a++) {
            if (atoms[a].end > from && atoms[a].begin < to) {
                x0 = any ? x0 : atoms[a].x0;
                x1 = atoms[a].x1;
                any = true;
            }
        }
        if (!any || x1 <= x0) {
            continue;
        }
        f32 shift = line->scrolls && scroller != nullptr ? app_doc_round(scroller->offset) : 0.0f;
        Rect rect = {left + x0 - shift, top + line->y0, left + x1 - shift, top + line->y1};
        Rect clip = line->scrolls && scroller != nullptr
                        ? rect_intersect(visible, app_doc_offset(scroller->view, left, top))
                        : visible;
        rect = rect_intersect(rect, clip);
        if (rect_is_empty(rect)) {
            continue;
        }
        R_Box box_fill = {.rect = rect, .fill = doc->app->theme->selection};
        r_box(render, &box_fill);
    }
}

// ---- Desenho ------------------------------------------------------------------------------------

static void app_doc_draw_glyph(Font_Cache *cache, R_Frame *render, const Font_Face *face, u32 glyph,
                               f32 size, f32 pen_x, f32 baseline, Color color, Rect clip)
{
    f32 steps = (f32) FONT_SUBPIXEL_STEPS;
    f32 quantized = floorf(pen_x * steps + 0.5f);
    f32 pixel = floorf(quantized / steps);
    u32 subpixel = (u32) (quantized - pixel * steps);
    Font_GlyphBitmap mask = font_cache_glyph(cache, face, glyph, size, subpixel, color);
    if (mask.coverage == nullptr && mask.pixels == nullptr) {
        return;
    }
    i32 x = (i32) pixel + mask.offset_x;
    i32 y = (i32) baseline + mask.offset_y;
    if ((f32) x >= clip.x1 || (f32) (x + mask.width) <= clip.x0 || (f32) y >= clip.y1 ||
        (f32) (y + mask.height) <= clip.y0) {
        return;
    }
    ui_draw_glyph(render, x, y, mask, color);
}

static Rect app_doc_offset(Rect r, f32 x, f32 y)
{
    return (Rect) {r.x0 + x, r.y0 + y, r.x1 + x, r.y1 + y};
}

// As operações de uma caixa com o canto em (left, top) px na tela.
static void app_doc_draw_ops(App_Doc *doc, R_Frame *render, const App_DocBox *box, f32 left,
                             f32 top, Rect visible)
{
    App *app = doc->app;
    const App_DocLayout *layout = &doc->layout;
    const App_DocScroller *scroller =
        box->scroller != 0 ? &layout->scrollers[box->scroller - 1] : nullptr;
    Rect scroll_clip = scroller != nullptr ? app_doc_offset(scroller->view, left, top) : visible;
    f32 shift = scroller != nullptr ? app_doc_round(scroller->offset) : 0.0f;
    for (u32 i = 0; i < box->op_count; i++) {
        const App_DocOp *op = &box->ops[i];
        if ((op->flags & (APP_DOC_OP_IF_OPEN | APP_DOC_OP_IF_CLOSED)) != 0) {
            bool open = layout->folds[op->ref].open;
            if (open != ((op->flags & APP_DOC_OP_IF_OPEN) != 0)) {
                continue;
            }
        }
        bool scrolls = scroller != nullptr && (op->flags & APP_DOC_OP_SCROLLS) != 0;
        f32 x = left - (scrolls ? shift : 0.0f);
        Rect rect = app_doc_offset(op->rect, x, top);
        if ((op->flags & APP_DOC_OP_STRETCH) != 0) {
            rect.y1 = top + box->height + op->rect.y1;
        }
        Rect clip = scrolls ? rect_intersect(visible, scroll_clip) : visible;
        if (rect.y0 >= clip.y1 || rect.y1 <= clip.y0 || rect.x0 >= clip.x1 || rect.x1 <= clip.x0) {
            continue;
        }
        if (scrolls) {
            r_push_clip(render, clip);
        }
        switch (op->kind) {
        case APP_DOC_OP_BOX: {
            Color fill = op->color;
            if ((op->flags & APP_DOC_OP_LINK) != 0 && doc->hover_link == op->ref) {
                fill = app->theme->link;
            }
            R_Box r = {
                .rect = rect,
                .fill = fill,
                .border_color = op->box.border,
                .border_width = op->box.border_width,
                .radius = op->box.radius,
            };
            r_box(render, &r);
            break;
        }
        case APP_DOC_OP_GLYPHS: {
            bool clipped = (op->flags & APP_DOC_OP_CLIP) != 0;
            Rect glyph_clip = clip;
            if (clipped) {
                glyph_clip = rect_intersect(clip, app_doc_offset(op->text.clip, x, top));
                r_push_clip(render, glyph_clip);
            }
            f32 baseline = top + op->text.baseline;
            for (u32 g = 0; g < op->text.count; g++) {
                app_doc_draw_glyph(app->font_cache, render, op->text.face, op->text.glyphs[g].glyph,
                                   op->text.size, x + op->text.glyphs[g].x, baseline, op->color,
                                   glyph_clip);
            }
            if (clipped) {
                r_pop_clip(render);
            }
            break;
        }
        case APP_DOC_OP_CHEVRON: {
            bool open = layout->folds[op->ref].open;
            app_doc_draw_glyph(app->font_cache, render, op->chevron.face,
                               open ? op->chevron.open : op->chevron.closed, op->chevron.size,
                               x + (open ? op->chevron.open_x : op->chevron.closed_x),
                               top + op->chevron.baseline, op->color, clip);
            break;
        }
        case APP_DOC_OP_IMAGE: {
            const Db_NoteImage *image = &doc->images[op->image.index];
            i32 w = (i32) rect_width(op->rect);
            i32 h = (i32) rect_height(op->rect);
            Bitmap bitmap = {0};
            Str8 key = str8_fmt(app->frame_arena, "doc-%llx-%u", (unsigned long long) doc->key,
                                op->image.index);
            f32 r = op->image.radius;
            if (w > 0 && h > 0 && app_image(app, key, image->bytes, w, h, &bitmap)) {
                r_image(render, (i32) floorf(rect.x0), (i32) floorf(rect.y0), bitmap,
                        (R_Corners) {r, r, r, r}, str8_equal(image->type, S8("jpeg")));
            } else {
                R_Box placeholder = {
                    .rect = rect, .fill = app->theme->track, .radius = {r, r, r, r}};
                r_box(render, &placeholder);
                // A imagem que não decodifica vira o aviso na composição seguinte (era só o
                // retângulo cinza, que parecia parte do desenho).
                u64 bit = op->image.index < 64u ? 1ull << op->image.index : 0u;
                if (w > 0 && h > 0 && bit != 0 && (doc->failed_images & bit) == 0) {
                    doc->failed_images |= bit;
                    doc->width_px = 0; // recompõe (o sumário segue com os títulos até lá)
                    app_request_frame(app);
                }
            }
            break;
        }
        case APP_DOC_OP_MASK:
            r_mask(render, (i32) rect.x0, (i32) rect.y0, op->mask.coverage, op->mask.width,
                   op->mask.height, op->mask.width, op->color);
            break;
        case APP_DOC_OP_BITMAP:
            r_image(render, (i32) floorf(rect.x0), (i32) floorf(rect.y0), op->drawing.bitmap,
                    (R_Corners) {0}, false);
            break;
        }
        if (scrolls) {
            r_pop_clip(render);
        }
    }
}

// Véu de hover (o fundo dos botões e cabeçalhos dos recolhíveis) dos alvos desta caixa.
static void app_doc_draw_veil(const App_Doc *doc, R_Frame *render, const App_DocBox *box, f32 left,
                              f32 top)
{
    if (doc->hover == 0) {
        return;
    }
    const App_DocTarget *target = &doc->layout.targets[doc->hover - 1];
    if (target->leaf != box || !target->veil) {
        return;
    }
    f32 r = target->radius;
    R_Box veil = {
        .rect = app_doc_offset(target->rect, left, top),
        .fill = color_with_alpha(doc->app->theme->overlay, APP_ALPHA_HOVER),
        .radius = {r, r, r, r},
    };
    r_box(render, &veil);
}

static void app_doc_draw_box(App_Doc *doc, R_Frame *render, App_DocBox *box, f32 parent_left,
                             f32 doc_top, Rect visible)
{
    f32 left = parent_left + box->x;
    f32 top = doc_top + box->top;
    if (box->shown <= 0.0f || top >= visible.y1 || top + box->height <= visible.y0) {
        return;
    }
    app_doc_draw_veil(doc, render, box, left, top);
    app_doc_draw_selection(doc, render, box, left, top, visible);
    app_doc_draw_ops(doc, render, box, left, top, visible);
    if (box->scroller != 0) {
        // A janela na tela (a roda horizontal do próximo quadro) e o polegar embaixo.
        App_DocScroller *s = &doc->layout.scrollers[box->scroller - 1];
        Rect view = app_doc_offset(s->view, left, top);
        s->screen = rect_intersect(view, visible);
        f32 width = rect_width(view);
        if (s->content > width) {
            f32 scale = doc->app->scale;
            f32 thumb = MAX(24.0f * scale, width * width / s->content);
            f32 travel = width - thumb;
            f32 x0 = view.x0 + travel * s->offset / (s->content - width);
            f32 h = floorf(4.0f * scale + 0.5f);
            f32 y1 = view.y1 - floorf(3.0f * scale + 0.5f);
            R_Box bar = {
                .rect = {floorf(x0 + 0.5f), y1 - h, floorf(x0 + thumb + 0.5f), y1},
                .fill = doc->app->theme->scrollbar_active,
                .radius = {h * 0.5f, h * 0.5f, h * 0.5f, h * 0.5f},
            };
            r_box(render, &bar);
        }
    }
    if (box->kind == APP_DOC_LEAF) {
        return;
    }
    bool clip = box->kind == APP_DOC_FOLD && box->offset > 0.0f;
    Rect inner = visible;
    if (clip) {
        inner = rect_intersect(visible, (Rect) {visible.x0, top, visible.x1, top + box->height});
        if (rect_is_empty(inner)) {
            return;
        }
        r_push_clip(render, inner);
    }
    for (App_DocBox *child = box->first; child != nullptr; child = child->next) {
        app_doc_draw_box(doc, render, child, left, doc_top, inner);
    }
    if (clip) {
        r_pop_clip(render);
    }
}

static void app_doc_paint(void *user, R_Frame *render, Rect rect, Rect visible)
{
    App_Doc *doc = user;
    if (doc->composed) {
        app_doc_draw_box(doc, render, doc->layout.root, rect.x0, rect.y0, visible);
    }
}

// ---- Quadro -------------------------------------------------------------------------------------

[[maybe_unused]] static App_DocEvents app_doc_view(App *app, App_Doc *doc, UI_Id id, f32 width,
                                                   UI_Id scroll)
{
    UI_State *ui = app->ui;
    App_DocEvents events = {0};
    i32 width_px = MAX(1, (i32) floorf(width * app->scale + 0.5f));
    if (!doc->composed || doc->width_px != width_px || doc->scale != app->scale ||
        doc->dark != app->theme->dark) {
        app_doc_compose(app, doc, width_px);
    }
    doc->id = id;
    doc->scroll = scroll;
    App_DocLayout *layout = &doc->layout;
    doc->sel_anchor = MIN(doc->sel_anchor, layout->text_len); // o fluxo não muda ao recompor
    doc->sel_focus = MIN(doc->sel_focus, layout->text_len);
    app_doc_drag(app, doc);

    // 1. Os cliques, o teclado e o hover (do quadro anterior), antes das alturas deste quadro.
    doc->hover = 0;
    doc->hover_link = 0;
    for (u32 i = 0; i < layout->target_count; i++) {
        App_DocTarget *target = &layout->targets[i];
        if (!app_doc_target_live(layout, target)) {
            continue; // fora do quadro anterior (e os botões das outras páginas têm o mesmo id)
        }
        UI_Id tid = app_doc_target_id(doc, target);
        UI_Signal signal = ui_signal(ui, tid);
        if (signal.hovered) {
            doc->hover = i + 1;
            if (target->kind == APP_DOC_TARGET_LINK) {
                doc->hover_link = target->index + 1;
            }
        }
        if (signal.clicked) {
            app_doc_activate(app, doc, i, signal.focus_visible, &events);
        }
        if (target->kind == APP_DOC_TARGET_SCROLL && signal.focused) {
            f32 step = APP_DOC_KEY_STEP * app->scale;
            while (ui_key_take(ui, tid, KEY_LEFT, 0)) {
                app_doc_scroll_by(doc, target->index, -step);
            }
            while (ui_key_take(ui, tid, KEY_RIGHT, 0)) {
                app_doc_scroll_by(doc, target->index, step);
            }
        }
        if (target->kind == APP_DOC_TARGET_DECK && signal.focused) {
            // ← e → trocam de cartão com o foco em qualquer botão do baralho.
            App_DocDeck *deck = &layout->decks[target->index];
            bool moved = false;
            while (ui_key_take(ui, tid, KEY_LEFT, 0)) {
                app_doc_deck_go(app, doc, target->index,
                                (deck->current + deck->count - 1u) % deck->count);
                moved = true;
            }
            while (ui_key_take(ui, tid, KEY_RIGHT, 0)) {
                app_doc_deck_go(app, doc, target->index, (deck->current + 1u) % deck->count);
                moved = true;
            }
            events.fold_toggled = events.fold_toggled || moved;
        }
    }
    // 2. As frações dos recolhíveis (o gráfico ⇄ a tabela troca na hora).
    for (u32 i = 0; i < layout->fold_count; i++) {
        App_DocFold *fold = &layout->folds[i];
        f32 target = fold->open ? 1.0f : 0.0f;
        fold->fraction = fold->instant ? target
                                       : ui_anim_f32(ui, app_doc_fold_id(doc, i), APP_PROP_REVEAL,
                                                     target, ui_motion(UI_DURATION_MEDIUM));
    }
    // 3. As alturas e as posições.
    doc->height = app_doc_measure(doc, layout->root, 0.0f, 0.0f, 1.0f);
    for (u32 i = 0; i < layout->heading_count; i++) {
        const App_DocBox *box = layout->heading_boxes[i];
        layout->headings[i].y = box->top / app->scale;
        layout->headings[i].hidden = box->shown <= 0.0f;
    }

    // 4. O nó do documento, com o desenho próprio e os alvos por cima.
    f32 scale = app->scale;
    UI_Style style = {.width = ui_fixed(width), .height = ui_fixed(doc->height / scale)};
    UI_NODE(ui, id, 0, &style)
    {
        // Para quem não vê o desenho: o texto puro, na ordem da leitura, só o que está à vista (a
        // resposta de uma pergunta de recuperação ativa fechada não vai junto). A seleção e a cópia
        // em Markdown seguem com o documento inteiro.
        Str8 value = str8(layout->text, layout->text_len);
        if (layout->fold_count > 0 && ui_semantic_active(ui)) {
            value = app_doc_visible_text(app->frame_arena, layout);
        }
        ui_semantic(ui,
                    &(UI_Semantic) {.role = UI_ROLE_DOCUMENT, .name = doc->title, .value = value});
        ui_node_paint(ui, app_doc_paint, doc);
        for (u32 i = 0; i < layout->target_count; i++) {
            const App_DocTarget *target = &layout->targets[i];
            const App_DocBox *leaf = target->leaf;
            if (!app_doc_target_live(layout, target)) {
                continue; // dentro de um recolhível fechado, ou fora de hora: nem clique nem Tab
            }
            f32 shift = 0.0f;
            if (target->scrolls && leaf->scroller != 0) {
                shift = layout->scrollers[leaf->scroller - 1].offset;
            }
            Rect rect = target->rect;
            u32 flags = UI_NODE_ABSOLUTE;
            if (target->kind != APP_DOC_TARGET_SCROLL) {
                flags |= UI_NODE_CLICKABLE;
            }
            if (target->focusable) {
                flags |= UI_NODE_FOCUSABLE;
            }
            if (target->kind == APP_DOC_TARGET_CHART) {
                flags |= UI_NODE_HOME_END | UI_NODE_ARROW; // a dica e as setas, sem a mão
            }
            UI_Style node = {
                .width = ui_fixed(rect_width(rect) / scale),
                .height = ui_fixed(rect_height(rect) / scale),
                .float_offset = {(leaf->left + rect.x0 - shift) / scale,
                                 (leaf->top + rect.y0) / scale},
                .radius = ui_corners_all(target->radius / scale),
                .focus_ring = {.inside = target->inside, .radius = target->radius / scale},
            };
            UI_NODE(ui, app_doc_target_id(doc, target), flags, &node)
            {
                app_doc_target_semantic(app, layout, target);
                if (target->kind == APP_DOC_TARGET_CHART) {
                    App_DocTarget *inspection = &layout->targets[i];
                    app_chart_inspect(app, app_doc_target_id(doc, target), target->chart,
                                      &inspection->selected, rect_width(rect) / scale, 0.0f, 0.0f,
                                      rect_height(rect) / scale);
                }
            }
        }
    }
    // Um documento num painel que sai (o balão do assistente fechando) não entra na seleção nem
    // no menu: ele já não recebe o mouse (réplica 20b).
    if (app->doc_view_next_count < APP_DOC_VIEWS && !app->doc_views_inert) {
        app->doc_views_next[app->doc_view_next_count++] = doc;
    }
    return events;
}
