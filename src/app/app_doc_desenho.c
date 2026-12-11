// app_doc_desenho.c — os desenhos das notas (o bloco ```svg; brain/API/conteudo/markdown.md,
// "Desenhos"), incluído por app.c depois de app_doc_blocks.c.
//
// O SVG é lido e desenhado pelo módulo svg uma vez por composição (a largura, a escala ou o tema
// mudaram), com as fontes e as cores do app: currentColor é a cor do corpo do texto, as variáveis
// var(--nome) são as do tema, e no tema escuro as cores fixas têm a luminosidade invertida
// (svg.h). Ele aparece como uma figura: no tamanho que pede (o width/height do <svg>, ou o
// viewBox), encolhido até a coluna, centrado, sem moldura (o fundo é do desenho), com a legenda
// "Figura N." do <title>. O inválido aparece como o código, em vermelho, com o motivo e a linha.

// As cores do tema pelo nome (var(--nome) nos desenhos).
static u32 app_doc_svg_variables(const App_Theme *theme, Svg_Variable *out)
{
    const Svg_Variable fixed[] = {
        {S8("texto"), theme->text},
        {S8("corpo"), theme->read},
        {S8("suave"), theme->text_muted},
        {S8("fraco"), theme->text_faint},
        {S8("fundo"), theme->bg},
        {S8("cartao"), theme->card},
        {S8("borda"), theme->border_strong},
        {S8("linha"), theme->divider},
        {S8("info"), theme->info},
        {S8("alerta"), theme->warn},
        {S8("erro"), theme->danger},
        {S8("certo"), theme->accent},
        {S8("destaque"), theme->mark},
    };
    u32 count = 0;
    for (u32 i = 0; i < ARRAY_COUNT(fixed); i++) {
        out[count++] = fixed[i];
    }
    static const Str8 subjects[APP_SUBJECT_COLOR_COUNT] = {
        APP_STR8_INIT("materia-1"), APP_STR8_INIT("materia-2"), APP_STR8_INIT("materia-3"),
        APP_STR8_INIT("materia-4"), APP_STR8_INIT("materia-5"), APP_STR8_INIT("materia-6")};
    for (u32 i = 0; i < APP_SUBJECT_COLOR_COUNT; i++) {
        out[count++] = (Svg_Variable) {subjects[i], theme->subjects[i]};
    }
    return count;
}

static App_DocBox *app_doc_drawing(App_DocBuild *b, const Md_Node *node, f32 x, f32 width)
{
    const App_Fonts *fonts = &b->app->fonts;
    TempArena scratch = scratch_begin(&b->arena, 1);
    Svg_ParseResult parsed = svg_parse(scratch.arena, node->text);
    if (parsed.document == nullptr) {
        Str8 text = str8_fmt(b->arena, "%.*s<!-- desenho inválido: %.*s -->", (int) node->text.len,
                             (const char *) node->text.data, (int) parsed.error.len,
                             (const char *) parsed.error.data);
        scratch_end(scratch);
        return app_doc_code(b, text, S8("svg"), x, width, true);
    }
    // O tamanho em dp, encolhido até a coluna e, se preciso, até os limites da imagem.
    f32 available = width / b->scale;
    V2 natural = svg_size(parsed.document, available);
    f32 shrink = MIN(1.0f, available / natural.x);
    f32 w = app_doc_round(natural.x * shrink * b->scale);
    f32 h = app_doc_round(natural.y * shrink * b->scale);
    f32 limit = MIN(MIN((f32) SVG_MAX_SIDE / MAX(w, 1.0f), (f32) SVG_MAX_SIDE / MAX(h, 1.0f)),
                    sqrtf((f32) SVG_MAX_PIXELS / MAX(w * h, 1.0f)));
    if (limit < 1.0f) {
        w = floorf(w * limit);
        h = floorf(h * limit);
    }
    w = MAX(w, 1.0f);
    h = MAX(h, 1.0f);

    Svg_Fonts svg_fonts = {
        .sans = fonts->regular,
        .sans_medium = fonts->medium,
        .sans_bold = fonts->semibold,
        .sans_italic = fonts->italic,
        .sans_bold_italic = fonts->semibold_italic,
        .serif = fonts->read,
        .serif_bold = fonts->read_semibold,
        .serif_italic = fonts->read_italic,
        .serif_bold_italic = fonts->read_semibold_italic,
        .mono = fonts->mono,
    };
    Svg_Variable variables[32];
    Svg_Theme theme = {
        .current = b->theme->read,
        .invert = b->theme->dark,
        .variables = variables,
        .variable_count = app_doc_svg_variables(b->theme, variables),
    };
    Bitmap image =
        svg_render(b->arena, parsed.document, available, (i32) w, (i32) h, &svg_fonts, &theme);
    image.id = bitmap_id_new();

    App_DocBox *leaf = app_doc_new_box(b, APP_DOC_LEAF, x, width);
    App_DocOps ops = {0};
    f32 left = app_doc_round((width - w) * 0.5f);
    App_DocOp *op = app_doc_op(b->arena, &ops, APP_DOC_OP_BITMAP);
    op->rect = (Rect) {left, 0.0f, left + w, h};
    op->drawing.bitmap = image;
    f32 y = h;
    Str8 title = svg_title(parsed.document);
    if (title.len > 0) {
        y = app_doc_caption(b, &ops, leaf, str8_copy(b->arena, title), left, w, width, y);
    }
    scratch_end(scratch);
    leaf->height = app_doc_round(y);
    app_doc_set_ops(leaf, &ops);
    return leaf;
}
