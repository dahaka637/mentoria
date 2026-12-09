// Seleção e cópia de texto do renderizador de documento (app_doc_view.c, "Seleção e cópia de
// texto"): arrastar, duplo e triplo clique, Shift + clique, Ctrl+A, Ctrl+C, a cópia através de
// blocos (parágrafos, fórmula, código, tabela) e o cursor de texto. Incluído por test_app.c.

static const char TEST_SEL_TEXT[] = "# Título\n\n"
                                    "Primeira linha de teste com **negrito** aqui.\n\n"
                                    "Segunda frase aqui, com fórmula $x^2$ no meio.\n\n"
                                    "```\ncodigo()\noutra()\n```\n\n"
                                    "| A | B |\n|---|---|\n| um | dois |\n\n"
                                    "Veja [o link](https://exemplo.com/x) agora.\n";

// O ponto (px da tela) logo dentro do primeiro caractere de `needle` no texto do documento
// (`end`: logo antes do último), no meio da linha dele.
static V2 test_sel_point(const TestApp *t, const App_Doc *doc, const char *needle, bool end)
{
    Str8 hay = str8(doc->layout.text, doc->layout.text_len);
    u64 at = str8_find(hay, str8_cstr(needle), 0);
    ASSERT(at < hay.len);
    u32 target = (u32) (end ? at + strlen(needle) : at);
    Rect origin = ui_rect(t->app->ui, doc->id);
    for (u32 i = 0; i < doc->layout.sel_line_count; i++) {
        const App_DocSelLine *line = &doc->layout.sel_lines[i];
        for (u32 a = 0; a < line->count; a++) {
            const App_DocSelAtom *atom = &doc->layout.sel_atoms[line->first + a];
            if ((!end && atom->begin == target) || (end && atom->end == target)) {
                f32 x = origin.x0 + line->leaf->left + (end ? atom->x1 - 1.0f : atom->x0 + 1.0f);
                f32 y = origin.y0 + line->leaf->top + (line->y0 + line->y1) * 0.5f;
                return v2(x, y);
            }
        }
    }
    ASSERT(false);
    return v2(0, 0);
}

// Botão esquerdo apertado em `from`, ponteiro arrastado até `to` (um quadro por passo) e solto.
static void test_sel_drag(TestApp *t, V2 from, V2 to)
{
    t->input.mouse_buttons = 1u << MOUSE_BUTTON_LEFT;
    test_mouse_move(t, from);
    test_push(t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                               .button = MOUSE_BUTTON_LEFT,
                               .position = from});
    test_frame(t);
    test_mouse_move(t, to);
    test_frame(t);
    t->input.mouse_buttons = 0;
    test_push(t, (InputEvent) {
                     .kind = INPUT_EVENT_MOUSE_UP, .button = MOUSE_BUTTON_LEFT, .position = to});
    test_frame(t);
}

// Ctrl+C: o texto que foi para a área de transferência neste quadro.
static Str8 test_sel_copy(TestApp *t)
{
    test_key_frame(t, KEY_C, MOD_CTRL);
    return t->output.clipboard;
}

static App_Doc *test_sel_show(TestApp *t)
{
    return test_doc_show(t, S8("selecao"), TEST_SEL_TEXT, nullptr, 0);
}

// O fluxo de texto do documento: parágrafos separados por linha em branco, a fórmula como LaTeX,
// o código por linha e a tabela com as células por tabulação.
TEST(test_doc_select_stream)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_sel_show(&t);
    Str8 text = str8(doc->layout.text, doc->layout.text_len);
    CHECK(str8_starts_with(text,
                           S8("Título\n\nPrimeira linha de teste com negrito aqui.\n\nSegunda")));
    CHECK(str8_find(text, S8("fórmula x^2 no meio."), 0) < text.len);
    CHECK(str8_find(text, S8("\n\ncodigo()\noutra()\n\n"), 0) < text.len);
    CHECK(str8_find(text, S8("A\tB\num\tdois"), 0) < text.len);
    // O fluxo não depende da largura: recompor numa janela estreita não o muda.
    u32 length = doc->layout.text_len;
    test_app_free(&t);
    test_app_init_ex(&t, 640, 720, 1.0f, false);
    doc = test_sel_show(&t);
    CHECK_EQ_INT(doc->layout.text_len, length);
    test_app_free(&t);
}

// Uma tabela com um cabeçalho que quebra e outro que não: a cópia separa as células da mesma linha
// por tabulação em qualquer largura (o cabeçalho centra o texto de cada célula, e a seleção as
// separava pelo topo do texto, que muda quando uma delas quebra: a rodada 21 do Codex).
TEST(test_doc_select_table_heads)
{
    static const char markdown[] =
        "| Um cabeçalho bem comprido que quebra em várias linhas numa coluna estreita | B |\n"
        "|---|---|\n"
        "| um | dois |\n";
    Arena *keep = arena_create(0); // a cópia larga sobrevive ao primeiro app
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_doc_show(&t, S8("tabela-cabecalho"), markdown, nullptr, 0);
    Str8 wide = str8_copy(keep, str8(doc->layout.text, doc->layout.text_len));
    CHECK(str8_find(wide, S8("estreita\tB\num\tdois"), 0) < wide.len);
    test_app_free(&t);
    test_app_init_ex(&t, 520, 720, 1.0f, false);
    doc = test_doc_show(&t, S8("tabela-cabecalho"), markdown, nullptr, 0);
    Str8 narrow = str8(doc->layout.text, doc->layout.text_len);
    CHECK_STR8(narrow, wide);
    test_app_free(&t);
    arena_destroy(keep);
}

TEST(test_doc_select_drag_across_blocks)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_sel_show(&t);
    CHECK_EQ_INT(test_sel_copy(&t).len, 0); // nada selecionado: nada copiado
    test_sel_drag(&t, test_sel_point(&t, doc, "Primeira", false),
                  test_sel_point(&t, doc, "frase", true));
    CHECK(app_doc_has_selection(doc) && t.app->doc_sel == doc);
    CHECK_STR8(test_sel_copy(&t), S8("Primeira linha de teste com negrito aqui.\n\nSegunda frase"));
    // Para trás (do fim para o começo) dá a mesma seleção.
    test_sel_drag(&t, test_sel_point(&t, doc, "frase", true),
                  test_sel_point(&t, doc, "Primeira", false));
    CHECK_STR8(test_sel_copy(&t), S8("Primeira linha de teste com negrito aqui.\n\nSegunda frase"));
    // Até a tabela, passando pela fórmula e pelo código.
    test_sel_drag(&t, test_sel_point(&t, doc, "com fórmula", false),
                  test_sel_point(&t, doc, "dois", true));
    CHECK_STR8(test_sel_copy(&t),
               S8("com fórmula x^2 no meio.\n\ncodigo()\noutra()\n\nA\tB\num\tdois"));
    // Um clique em outro lugar (fora do texto) tira a seleção.
    test_click(&t, v2(20, 400));
    CHECK(!app_doc_has_selection(doc) && t.app->doc_sel == nullptr);
    CHECK_EQ_INT(test_sel_copy(&t).len, 0);
    test_app_free(&t);
}

TEST(test_doc_select_word_paragraph_shift)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_sel_show(&t);
    V2 word = test_sel_point(&t, doc, "linha", false);
    test_click(&t, word);
    test_click(&t, word);
    CHECK_STR8(test_sel_copy(&t), S8("linha"));
    test_click(&t, word);
    test_click(&t, word);
    test_click(&t, word);
    CHECK_STR8(test_sel_copy(&t), S8("Primeira linha de teste com negrito aqui."));
    // Um clique simples depois do intervalo zera; Shift + clique estende até o segundo.
    t.time_us += 2000000u;
    test_click(&t, test_sel_point(&t, doc, "Primeira", false));
    CHECK(!app_doc_has_selection(doc));
    V2 to = test_sel_point(&t, doc, "linha", true);
    test_mouse_move(&t, to);
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                                .button = MOUSE_BUTTON_LEFT,
                                .mods = MOD_SHIFT,
                                .position = to});
    test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP,
                                .button = MOUSE_BUTTON_LEFT,
                                .mods = MOD_SHIFT,
                                .position = to});
    test_frame(&t);
    CHECK_STR8(test_sel_copy(&t), S8("Primeira linha"));
    test_app_free(&t);
}

TEST(test_doc_select_all_and_cursor)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    App_Doc *doc = test_sel_show(&t);
    test_key_frame(&t, KEY_A, MOD_CTRL);
    Str8 all = test_sel_copy(&t);
    CHECK_EQ_INT(all.len, doc->layout.text_len);
    CHECK(str8_starts_with(all, S8("Título\n\nPrimeira")));
    CHECK(str8_find(all, S8("x^2"), 0) < all.len);
    // O cursor vira I sobre o texto e volta ao padrão fora dele.
    test_mouse_move(&t, test_sel_point(&t, doc, "Primeira", false));
    test_frame(&t);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_TEXT);
    test_mouse_move(&t, v2(20, 400));
    test_frame(&t);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_DEFAULT);
    // Sobre um link o cursor é o do link (mão), e clicar nele continua abrindo.
    V2 link = test_sel_point(&t, doc, "o link", false);
    test_mouse_move(&t, link);
    test_frame(&t);
    CHECK_EQ_INT(t.output.cursor, UI_CURSOR_POINTER);
    test_click(&t, link);
    CHECK_STR8(t.output.open.target, S8("https://exemplo.com/x"));
    test_app_free(&t);
}

// Os glifos .notdef (o "tofu") na árvore; *glyphs soma os glifos de texto.
static u32 test_doc_count_notdef(const App_DocBox *box, u32 *glyphs)
{
    u32 notdef = 0;
    for (u32 o = 0; o < box->op_count; o++) {
        const App_DocOp *op = &box->ops[o];
        for (u32 g = 0; op->kind == APP_DOC_OP_GLYPHS && g < op->text.count; g++) {
            notdef += op->text.glyphs[g].glyph == 0 ? 1u : 0u;
            ++*glyphs;
        }
    }
    for (const App_DocBox *child = box->first; child != nullptr; child = child->next) {
        notdef += test_doc_count_notdef(child, glyphs);
    }
    return notdef;
}

// Emoji: a sequência inteira (o keycap, as figuras unidas por ZWJ, o tom de pele) é um glifo só no
// desenho, e a cópia leva os bytes dela; os invisíveis soltos não geram glifo nem texto; o ✔ vem da
// reserva, não do .notdef; o código (outra composição, app_doc_label) faz o mesmo.
TEST(test_doc_emoji)
{
    TestApp t;
    test_app_init_ex(&t, 1280, 720, 1.0f, false);
    static const char markdown[] = "Passo 1\xEF\xB8\x8F\xE2\x83\xA3 feito \xE2\x9C\x94 por "
                                   "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x92\xBB e "
                                   "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD.\n\n"
                                   "```\nok \xE2\x9C\x85\n```\n";
    App_Doc *doc = test_doc_show(&t, S8("emoji"), markdown, nullptr, 0);
    test_key_frame(&t, KEY_A, MOD_CTRL);
    Str8 all = test_sel_copy(&t);
    CHECK(str8_starts_with(all, S8("Passo 1\xEF\xB8\x8F\xE2\x83\xA3 feito \xE2\x9C\x94 por "
                                   "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x92\xBB e "
                                   "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD.")));
    CHECK(str8_find(all, S8("ok \xE2\x9C\x85"), 0) < all.len);
    // Nenhum glifo de texto é o .notdef.
    u32 glyphs = 0;
    CHECK_EQ_INT(test_doc_count_notdef(doc->layout.root, &glyphs), 0);
    CHECK(glyphs > 20);
    test_app_free(&t);
}
