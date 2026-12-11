// app_doc_estudo.c — o estudo ativo dentro do documento (brain/API/conteudo/markdown.md, "Cartões"
// e "Teste"), incluído por app.c depois de app_doc_blocks.c: o baralho de cartões e o teste, no
// desenho da pergunta de recuperação ativa (as peças comuns em app_doc_blocks.c). As lacunas
// ({{resposta}}) são texto corrido (app_doc.c, app_doc_cloze).
//
// Os dois são feitos de recolhíveis com dono (App_DocFold): as páginas do baralho e o "respondido"
// e a escolhida do teste são instantâneos, e só o estado deles (App_DocDeck, App_DocQuiz; a sessão
// lembra em App_DocState) os abre e fecha (app_doc_view.c). Trocar de cartão, virar e responder não
// compõem nada.
// shortcut: o que o dono acerta nos cartões e nos testes fica na sessão, não vai para o banco (como
// a pergunta de recuperação ativa, app_doc_question): gravar quando a tabela existir, para o
// agente ver.

// ---- Baralho ------------------------------------------------------------------------------------

// Um cartão: > [!cartao] com a frente (o título). Sem frente, é uma chamada comum.
static bool app_doc_is_card(const Md_Node *node)
{
    return node != nullptr && node->type == MD_CALLOUT && node->callout.kind == MD_CALLOUT_CARTAO &&
           node->first != nullptr && node->first->type == MD_CALLOUT_TITLE &&
           node->first->first != nullptr;
}

// Baralho: os cartões seguidos (> [!cartao] Frente, o corpo é o verso), um por vez: "Cartão 2 de
// 5" com o ícone; à direita Mostrar/Esconder verso e, com mais de um cartão, as setas do anterior e
// do próximo (em ciclo); a frente em Literata 18,5/30 e, virado, régua, "Verso" e o corpo. Cada
// cartão é uma página (um recolhível instantâneo) com o verso (um recolhível animado). `*last`
// volta com o último cartão.
static App_DocBox *app_doc_deck(App_DocBuild *b, const Md_Node *first, const Md_Node **last, f32 x,
                                f32 width)
{
    App_DocLayout *layout = b->layout;
    u32 count = 0;
    for (const Md_Node *card = first; app_doc_is_card(card); card = card->next) {
        *last = card;
        count++;
    }
    const App_DocState *state =
        app_doc_state(b->app, b->doc->key, APP_DOC_STATE_DECK, first->begin);
    u32 current = state != nullptr ? MIN(state->value, count - 1u) : 0u;
    u32 index = layout->deck_count;
    App_DocDeck *deck =
        APP_DOC_PUSH(b->arena, layout->decks, layout->deck_count, layout->deck_capacity);
    *deck = (App_DocDeck) {
        .node = first->begin, .count = count, .current = current, .fold = layout->fold_count};
    // Os recolhíveis de todos os cartões vêm antes do conteúdo deles (que pode ter os seus).
    u32 fold = layout->fold_count;
    const Md_Node *card = first;
    for (u32 k = 0; k < count; k++, card = card->next) {
        u32 page = app_doc_fold(b, APP_DOC_FOLD_PAGE, card->begin, k == current, true);
        u32 back = app_doc_fold(b, APP_DOC_FOLD_BACK, card->begin, false, false);
        layout->folds[page].owner = index;
        layout->folds[page].slot = k;
        layout->folds[back].owner = index;
        layout->folds[back].slot = k;
        if (k != current) { // só o cartão à vista fica virado
            layout->folds[back].open = false;
            layout->folds[back].fraction = 0.0f;
        }
    }
    App_DocStudy s = app_doc_study(b, width);
    App_DocBox *box = app_doc_panel(b, x, width, b->theme->callout_neutral);
    static const Str8 labels[2] = {APP_STR8_INIT("Mostrar verso"), APP_STR8_INIT("Esconder verso")};
    static const App_IconId icons[2] = {APP_ICON_CHEVRON_DOWN, APP_ICON_CHEVRON_UP};
    card = first;
    for (u32 k = 0; k < count; k++, card = card->next) {
        u32 back = fold + 2u * k + 1u;
        App_DocBox *page = app_doc_new_box(b, APP_DOC_FOLD, 0.0f, width);
        page->fold = fold + 2u * k;
        layout->folds[page->fold].box = page;
        App_DocBox *head = app_doc_new_box(b, APP_DOC_LEAF, 0.0f, width);
        App_DocOps ops = {0};
        Str8 label =
            count > 1 ? str8_fmt(b->arena, "Cartão %u de %u", k + 1u, count) : S8("Cartão");
        head->height = app_doc_study_head(b, &ops, &s, APP_ICON_LAYER_GROUP, label);
        // Da direita para a esquerda: o próximo, o anterior e o virar; no Tab, na ordem de leitura.
        f32 right = width - s.pad + app_doc_px(b, 8.0f);
        Rect next = {0};
        Rect previous = {0};
        if (count > 1) {
            next = app_doc_icon_button(b, &ops, APP_ICON_CHEVRON_RIGHT, right);
            previous = app_doc_icon_button(b, &ops, APP_ICON_CHEVRON_LEFT, next.x0);
            right = previous.x0 - app_doc_px(b, 4.0f);
        }
        Rect flip = app_doc_text_button(b, &ops, labels, icons, 2, back, right, false);
        app_doc_button_target(b, APP_DOC_TARGET_DECK, index, APP_DOC_DECK_FLIP, head, flip);
        if (count > 1) {
            app_doc_button_target(b, APP_DOC_TARGET_DECK, index, APP_DOC_DECK_PREVIOUS, head,
                                  previous);
            app_doc_button_target(b, APP_DOC_TARGET_DECK, index, APP_DOC_DECK_NEXT, head, next);
        }
        app_doc_set_ops(head, &ops);
        app_doc_append(page, head, 0.0f);
        app_doc_append(page, app_doc_prompt(b, card, &s), app_doc_px(b, 4.0f));
        app_doc_append(page, app_doc_reveal(b, back, S8("Verso"), app_doc_callout_body(card), &s),
                       0.0f);
        app_doc_append(box, page, 0.0f);
    }
    return box;
}

// ---- Teste --------------------------------------------------------------------------------------

static constexpr u32 APP_DOC_QUIZ_MAX = 26; // alternativas, de A a Z

// As alternativas de um teste: a primeira lista do corpo com uma tarefa feita ([x], a certa), de 2
// a APP_DOC_QUIZ_MAX itens. Nula sem ela: o teste aparece como uma chamada comum.
static const Md_Node *app_doc_quiz_list(const Md_Node *callout)
{
    for (const Md_Node *block = app_doc_callout_body(callout); block != nullptr;
         block = block->next) {
        if (block->type != MD_LIST) {
            continue;
        }
        u32 items = 0;
        bool right = false;
        for (const Md_Node *item = block->first; item != nullptr; item = item->next) {
            items++;
            right = right || item->item.task == MD_TASK_DONE;
        }
        if (right) {
            return items >= 2 && items <= APP_DOC_QUIZ_MAX ? block : nullptr;
        }
    }
    return nullptr;
}

// O texto de uma alternativa como peças: os parágrafos do item em sequência (uma quebra entre
// eles) e o texto puro dos outros blocos.
static void app_doc_item_pieces(App_DocBuild *b, Arena *arena, const Md_Node *item,
                                App_DocPieces *pieces)
{
    for (const Md_Node *block = item->first; block != nullptr; block = block->next) {
        if (pieces->count > 0) {
            app_doc_piece(arena, pieces, APP_DOC_PIECE_BREAK, (Str8) {0}, 0, 0);
        }
        if (block->type == MD_PARAGRAPH) {
            app_doc_flatten(b, arena, pieces, block, 0, 0);
        } else {
            app_doc_piece(arena, pieces, APP_DOC_PIECE_TEXT, app_doc_plain(arena, block), 0, 0);
        }
    }
}

// `text` é a palavra `word`, sem caixa nem acento.
static bool app_doc_is_word(Str8 text, Str8 word)
{
    u64 begin = 0;
    u64 end = 0;
    return str8_find_folded(text, word, &begin, &end) && begin == 0 && end == text.len;
}

// Uma alternativa: o cartão sem borda (o fundo um tico acima do da chamada, raio 10) com a letra
// num ladrilho de 28 e o texto em Literata 18/29, clicável até a resposta, como em Questões
// (questoes_alternativas.c). Respondido: a certa com o fundo verde leve, o ladrilho cheio e o
// `circle-check`; a escolhida errada com o fundo e a borda vermelhos e o `circle-xmark`; as outras
// erradas ficam neutras. As duas faces seguem o recolhível da linha: o "respondido" na certa, o
// "escolhida" na errada.
static App_DocBox *app_doc_quiz_row(App_DocBuild *b, u32 quiz, u32 k, const Md_Node *item,
                                    Str8 letter, f32 x, f32 width)
{
    const App_Theme *theme = b->theme;
    u32 answered = b->layout->quizzes[quiz].fold;
    bool right = b->layout->quizzes[quiz].right[k];
    u32 fold = right ? answered : answered + 1u + k;
    App_DocBox *row = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    f32 pad = app_doc_px(b, 12.0f);
    f32 badge = app_doc_round(app_doc_px(b, 28.0f));
    f32 text_x = pad + badge + app_doc_px(b, 14.0f);
    f32 mark = app_doc_px(b, 32.0f);
    f32 text_width = MAX(app_doc_px(b, 80.0f), width - text_x - mark - pad);
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_DocPieces pieces = {0};
    app_doc_item_pieces(b, scratch.arena, item, &pieces);
    App_DocStyle style =
        app_doc_style(b, APP_DOC_READ, 0, APP_DOC_INNER, APP_DOC_INNER_LINE, theme->read);
    App_DocInline measure =
        app_doc_inline(b, nullptr, row, &pieces, &style, 0.0f, 0.0f, text_width, 0);
    f32 pad_y = app_doc_px(b, 10.0f);
    f32 height = app_doc_round(MAX(badge, measure.height) + 2.0f * pad_y);
    f32 text_y = app_doc_round((height - measure.height) * 0.5f);
    if (measure.line_count > 1) {
        text_y = pad_y;
    }
    f32 line = app_doc_px(b, APP_DOC_INNER_LINE);
    f32 middle = text_y + line * 0.5f; // o meio da primeira linha: o ladrilho e o ícone
    f32 badge_y = app_doc_round(MAX(pad_y, middle - badge * 0.5f));
    Rect tile = {pad, badge_y, pad + badge, badge_y + badge};
    f32 letter_base =
        app_doc_round(badge_y + badge * 0.5f + app_doc_px(b, 14.0f) * APP_DOC_INTER_CAP * 0.5f);
    const Font_Face *letter_face = b->app->fonts.semibold;
    // Antes da resposta (e, na errada, sem ser a escolhida): neutra.
    u32 first = ops.count;
    app_doc_box(b, &ops, (Rect) {0.0f, 0.0f, width, height},
                app_alpha(theme->overlay, theme->dark ? 0.022f : 0.03f), 10.0f);
    app_doc_box(b, &ops, tile, app_alpha(theme->overlay, theme->dark ? 0.07f : 0.06f), 7.0f);
    app_doc_label(b, &ops, letter, letter_face, 14.0f, theme->text, (tile.x0 + tile.x1) * 0.5f,
                  letter_base, MD_ALIGN_CENTER, 0);
    app_doc_ops_when(&ops, first, fold, APP_DOC_OP_IF_CLOSED);
    // Depois: a certa em verde, a escolhida errada em vermelho.
    first = ops.count;
    App_ToneStyle tone = app_tone_style(theme, right ? APP_TONE_CORRECT : APP_TONE_WRONG);
    App_DocOp *fill = app_doc_box(
        b, &ops, (Rect) {0.0f, 0.0f, width, height},
        right ? app_alpha(theme->accent, 0.08f) : app_alpha(theme->danger, 0.10f), 10.0f);
    if (!right) {
        fill->box.border = app_alpha(theme->danger, 0.50f);
        fill->box.border_width = app_doc_crisp(b, 1.0f);
    }
    app_doc_box(b, &ops, tile, right ? theme->accent : app_alpha(theme->danger, 0.22f), 7.0f);
    app_doc_label(b, &ops, letter, letter_face, 14.0f, right ? theme->bg : tone.text,
                  (tile.x0 + tile.x1) * 0.5f, letter_base, MD_ALIGN_CENTER, 0);
    app_doc_icon(b, &ops,
                 b->app->icons[right ? APP_ICON_CIRCLE_CHECK : APP_ICON_CIRCLE_XMARK_REGULAR],
                 16.0f, tone.text, width - pad - app_doc_px(b, 8.0f), middle);
    app_doc_ops_when(&ops, first, fold, APP_DOC_OP_IF_OPEN);
    App_DocInline text =
        app_doc_inline(b, &ops, row, &pieces, &style, text_x, text_y, text_width, 0);
    scratch_end(scratch);
    row->height = height;
    row->first_baseline = text_y + text.first_baseline;
    app_doc_set_ops(row, &ops);
    App_DocTarget *target =
        app_doc_target(b, APP_DOC_TARGET_QUIZ, quiz, row, (Rect) {0.0f, 0.0f, width, height});
    target->part = k;
    target->veil = true;
    target->inside = true;
    target->radius = app_doc_px(b, 10.0f);
    target->gate = answered + 1u; // até a resposta
    target->gate_open = false;
    return row;
}

// Teste (> [!teste] Enunciado): "Teste N" com o ícone e, respondido, Refazer à direita; o enunciado
// (o título e os blocos antes das alternativas), as alternativas (a primeira lista com uma tarefa
// marcada: as [x] são as certas; "Certo" e "Errado" ganham as letras C e E) e, respondido, régua,
// "Comentário" e os blocos depois da lista. Sem alternativas, nulo.
static App_DocBox *app_doc_quiz(App_DocBuild *b, const Md_Node *callout, f32 x, f32 width)
{
    const Md_Node *list = app_doc_quiz_list(callout);
    if (list == nullptr) {
        return nullptr;
    }
    App_DocLayout *layout = b->layout;
    u32 count = 0;
    for (const Md_Node *item = list->first; item != nullptr; item = item->next) {
        count++;
    }
    const App_DocState *state =
        app_doc_state(b->app, b->doc->key, APP_DOC_STATE_QUIZ, callout->begin);
    u32 chosen = state != nullptr && state->value <= count ? state->value : 0u;
    bool *right = PUSH_ARRAY(b->arena, bool, count);
    Str8 *names = PUSH_ARRAY(b->arena, Str8, count);
    Str8 *texts = PUSH_ARRAY(b->arena, Str8, count);
    const Md_Node *item = list->first;
    for (u32 k = 0; k < count; k++, item = item->next) {
        right[k] = item->item.task == MD_TASK_DONE;
        texts[k] = app_doc_plain(b->arena, item);
    }
    bool judge = count == 2 && app_doc_is_word(texts[0], S8("Certo")) &&
                 app_doc_is_word(texts[1], S8("Errado"));
    Str8 *letters = PUSH_ARRAY(b->arena, Str8, count);
    for (u32 k = 0; k < count; k++) {
        letters[k] =
            judge ? (k == 0 ? S8("C") : S8("E")) : str8_fmt(b->arena, "%c", (int) ('A' + k));
        names[k] =
            str8_fmt(b->arena, "%.*s. %.*s", (int) letters[k].len, (const char *) letters[k].data,
                     (int) texts[k].len, (const char *) texts[k].data);
    }
    u32 index = layout->quiz_count;
    App_DocQuiz *quiz =
        APP_DOC_PUSH(b->arena, layout->quizzes, layout->quiz_count, layout->quiz_capacity);
    *quiz = (App_DocQuiz) {
        .node = callout->begin,
        .number = ++b->quizzes,
        .count = count,
        .fold = layout->fold_count,
        .chosen = chosen,
        .right = right,
        .names = names,
    };
    // Os recolhíveis antes do conteúdo (que pode ter os seus).
    u32 answered = app_doc_fold(b, APP_DOC_FOLD_ANSWERED, callout->begin, chosen != 0, true);
    layout->folds[answered].owner = index;
    item = list->first;
    for (u32 k = 0; k < count; k++, item = item->next) {
        u32 fold = app_doc_fold(b, APP_DOC_FOLD_CHOSEN, item->begin, chosen == k + 1u, true);
        layout->folds[fold].owner = index;
        layout->folds[fold].slot = k;
    }

    App_DocStudy s = app_doc_study(b, width);
    App_DocBox *box = app_doc_panel(b, x, width, b->theme->callout_neutral);
    App_DocBox *head = app_doc_new_box(b, APP_DOC_LEAF, 0.0f, width);
    App_DocOps ops = {0};
    head->height =
        app_doc_study_head(b, &ops, &s, APP_ICON_LIST_CHECK,
                           str8_fmt(b->arena, "Teste %u", layout->quizzes[index].number));
    static const Str8 redo[1] = {APP_STR8_INIT("Refazer")};
    static const App_IconId redo_icon[1] = {APP_ICON_UNDO};
    u32 first = ops.count;
    Rect button = app_doc_text_button(b, &ops, redo, redo_icon, 1, answered,
                                      width - s.pad + app_doc_px(b, 8.0f), true);
    app_doc_ops_when(&ops, first, answered, APP_DOC_OP_IF_OPEN);
    App_DocTarget *target =
        app_doc_button_target(b, APP_DOC_TARGET_QUIZ, index, APP_DOC_QUIZ_REDO, head, button);
    target->gate = answered + 1u; // só respondido
    target->gate_open = true;
    app_doc_set_ops(head, &ops);
    app_doc_append(box, head, 0.0f);
    // O enunciado: o título e os blocos antes da lista.
    const Md_Node *body = app_doc_callout_body(callout);
    bool titled = callout->first != nullptr && callout->first->type == MD_CALLOUT_TITLE;
    if (titled) {
        app_doc_append(box, app_doc_prompt(b, callout, &s), app_doc_px(b, 4.0f));
    }
    if (body != list) {
        App_DocStyle style = app_doc_answer_style(b);
        App_DocFlow flow = {.style = &style, .inner = true};
        App_DocBox *stem = app_doc_new_box(b, APP_DOC_STACK, s.text_x, s.text_width);
        stem->pad_bottom = app_doc_px(b, 18.0f);
        app_doc_blocks_range(b, stem, body, list, 0.0f, s.text_width, &flow);
        app_doc_append(box, stem, titled ? 0.0f : app_doc_px(b, 4.0f));
    }
    // As alternativas, de lado a lado da chamada (menos a folga), 8 dp entre elas.
    App_DocBox *rows = app_doc_new_box(b, APP_DOC_STACK, s.pad, width - 2.0f * s.pad);
    rows->pad_bottom = app_doc_px(b, 20.0f);
    item = list->first;
    for (u32 k = 0; k < count; k++, item = item->next) {
        App_DocBox *row = app_doc_quiz_row(b, index, k, item, letters[k], 0.0f, rows->width);
        app_doc_append(rows, row, k == 0 ? 0.0f : app_doc_px(b, 8.0f));
    }
    app_doc_append(box, rows, titled || body != list ? 0.0f : app_doc_px(b, 4.0f));
    if (list->next != nullptr) {
        app_doc_append(box, app_doc_reveal(b, answered, S8("Comentário"), list->next, &s), 0.0f);
    }
    return box;
}
