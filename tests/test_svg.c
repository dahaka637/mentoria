// test_svg.c — testes dos desenhos em SVG (src/svg): o XML, o CSS, a geometria e o desenho.

#include "base/base.h"
#include "base/base.c"
#include "raster/raster.c"
#include "font/font.c"
#include "svg/svg.c"

#include "test.h"

#include "fuzz_corpus.inc"
#include "fuzz_svg.inc"

static const u8 test_inter[] = {
#embed "../assets/fonts/Inter-Regular.ttf"
};
static const u8 test_emoji[] = {
#embed "../assets/fonts/NotoColorEmoji-Regular.ttf"
};

typedef struct TestSvg {
    Arena *arena;
    Svg_Fonts fonts;
    Svg_Theme theme;
    Svg_Variable variables[2];
} TestSvg;

static void test_svg_init(TestSvg *t)
{
    t->arena = arena_create(0);
    Font_Face *inter =
        font_face_load(t->arena, str8(test_inter, sizeof(test_inter)), S8("Inter")).face;
    Font_Face *emoji =
        font_face_load(t->arena, str8(test_emoji, sizeof(test_emoji)), S8("Emoji")).face;
    ASSERT(inter != nullptr && emoji != nullptr);
    const Font_Face *chain[] = {emoji};
    font_face_set_fallbacks(inter, chain, 1);
    t->fonts = (Svg_Fonts) {inter, inter, inter, inter, inter, inter, inter, inter, inter, inter};
    t->variables[0] = (Svg_Variable) {S8("texto"), 0xFF102030u};
    t->variables[1] = (Svg_Variable) {S8("info"), 0xFF43665Au};
    t->theme = (Svg_Theme) {.current = 0xFF171B22u, .variables = t->variables, .variable_count = 2};
}

static Bitmap test_svg_draw(TestSvg *t, const char *text, i32 width, i32 height)
{
    Svg_ParseResult parsed = svg_parse(t->arena, str8_cstr(text));
    if (parsed.document == nullptr) {
        fprintf(stderr, "erro inesperado: %.*s\n", (int) parsed.error.len,
                (const char *) parsed.error.data);
        return (Bitmap) {0};
    }
    return svg_render(t->arena, parsed.document, (f32) width, width, height, &t->fonts, &t->theme);
}

static u32 test_px(Bitmap b, i32 x, i32 y)
{
    return b.pixels != nullptr ? b.pixels[(i64) y * b.stride + x] : 0xDEADBEEFu;
}

// A soma do alfa (em pixels inteiros) de um trecho.
static f64 test_svg_area(Bitmap b, i32 x0, i32 y0, i32 x1, i32 y1)
{
    f64 sum = 0.0;
    for (i32 y = y0; y < y1; y++) {
        for (i32 x = x0; x < x1; x++) {
            sum += (f64) (test_px(b, x, y) >> 24u) / 255.0;
        }
    }
    return sum;
}

TEST(test_svg_xml_errors)
{
    Arena *arena = arena_create(0);
    static const struct {
        const char *text;
        const char *error;
    } cases[] = {
        {"<rect/>", "linha 1: o desenho começa por <rect>; precisa ser o <svg>"},
        {"<svg>\n<g>\n<rect>\n</g>\n</svg>", "linha 4: </g> fecha <rect>, aberta na linha 3"},
        {"<svg width=100></svg>", "linha 1: o valor do atributo width precisa de aspas"},
        {"<svg a=\"1\" a=\"2\"></svg>", "linha 1: o atributo a aparece duas vezes"},
        {"<svg hidden></svg>", "linha 1: o atributo hidden não tem valor (hidden=\"...\")"},
        {"<svg>\n<!-- sem fim\n</svg>", "linha 2: o comentário não fecha (falta o -->)"},
        {"texto <svg></svg>", "linha 1: texto fora do <svg>"},
        {"<svg></svg>\n<svg></svg>", "linha 2: <svg> depois do </svg>: o desenho é um <svg> só"},
        {"<svg>\n<g>", "linha 2: o <g> da linha 2 não fecha (falta </g>)"},
        {"", "linha 1: não há <svg>"},
        {"<svg><rect x=\"1\"", "linha 1: a tag <rect> não fecha (falta o > ou o />)"},
        {"<svg>< rect/></svg>", "linha 1: '<' sem o nome de uma tag (para escrever <, use &lt;)"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Svg_ParseResult r = svg_parse(arena, str8_cstr(cases[i].text));
        CHECK(r.document == nullptr);
        if (!str8_equal(r.error, str8_cstr(cases[i].error))) {
            fprintf(stderr, "caso %u: \"%.*s\"\n", i, (int) r.error.len,
                    (const char *) r.error.data);
            CHECK(false);
        }
    }
    // O aceito: a declaração, o DOCTYPE, os comentários, o CDATA, as entidades, os prefixos.
    Svg_ParseResult ok = svg_parse(arena, S8("<?xml version=\"1.0\"?>\n"
                                             "<!DOCTYPE svg [ <!ENTITY x \"y\"> ]>\n"
                                             "<!-- antes -->\n"
                                             "<svg xmlns=\"http://www.w3.org/2000/svg\" "
                                             "xmlns:xlink=\"http://www.w3.org/1999/xlink\">"
                                             "<title> Fases &amp; prazos&#x21;&nbsp;</title>"
                                             "<style><![CDATA[ .a { fill: red } ]]></style>"
                                             "<use xlink:href=\"#r\"/><rect id=\"r\"/></svg>\n"));
    CHECK(ok.document != nullptr);
    if (ok.document != nullptr) {
        CHECK(str8_equal(svg_title(ok.document), S8("Fases & prazos!\xC2\xA0")));
        CHECK_EQ_INT(ok.document->rule_count, 1);
        CHECK(svg_by_id(ok.document, S8("r")) != nullptr);
        CHECK(svg_by_id(ok.document, S8("nao")) == nullptr);
    }
    arena_destroy(arena);
}

TEST(test_svg_size)
{
    Arena *arena = arena_create(0);
    static const struct {
        const char *text;
        f32 width, height;
    } cases[] = {
        {"<svg width=\"200\" height=\"100\"/>", 200.0f, 100.0f},
        {"<svg viewBox=\"0 0 40 30\"/>", 40.0f, 30.0f},
        {"<svg width=\"80\" viewBox=\"0 0 40 30\"/>", 80.0f, 60.0f},
        {"<svg height=\"60\" viewBox=\"0,0,40,30\"/>", 80.0f, 60.0f},
        {"<svg width=\"50%\" viewBox=\"0 0 40 30\"/>", 500.0f, 375.0f},
        {"<svg width=\"100%\" height=\"100%\" viewBox=\"0 0 40 30\"/>", 1000.0f, 750.0f},
        {"<svg width=\"3in\" height=\"72pt\"/>", 288.0f, 96.0f},
        {"<svg/>", 300.0f, 150.0f},
        {"<svg width=\"-5\" viewBox=\"0 0 0 30\"/>", 300.0f, 150.0f},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Svg_ParseResult r = svg_parse(arena, str8_cstr(cases[i].text));
        CHECK(r.document != nullptr);
        if (r.document != nullptr) {
            V2 size = svg_size(r.document, 1000.0f);
            CHECK_NEAR(size.x, cases[i].width, 1e-3);
            CHECK_NEAR(size.y, cases[i].height, 1e-3);
        }
    }
    arena_destroy(arena);
}

TEST(test_svg_values)
{
    // Números, cores e transformações.
    f32 v = 0.0f;
    u64 at = 0;
    CHECK(svg_number(S8("-1.5e2px"), &at, &v) && v == -150.0f && at == 6);
    at = 0;
    CHECK(svg_number(S8(".5.5"), &at, &v) && v == 0.5f && at == 2);
    at = 0;
    CHECK(svg_number(S8("2em"), &at, &v) && v == 2.0f && at == 1);
    at = 0;
    CHECK(!svg_number(S8("abc"), &at, &v) && at == 0);
    at = 0;
    CHECK(!svg_number(S8("1e999"), &at, &v));
    Color c = 0;
    CHECK(svg_color_fixed(S8("#f80"), &c) && c == 0xFFFF8800u);
    CHECK(svg_color_fixed(S8("#11223344"), &c) && c == 0x44112233u);
    CHECK(svg_color_fixed(S8("rgb(255, 0, 0)"), &c) && c == 0xFFFF0000u);
    CHECK(svg_color_fixed(S8("rgba(0 128 0 / 50%)"), &c) && c == 0x80008000u);
    CHECK(svg_color_fixed(S8("hsl(120, 100%, 25%)"), &c) && c == 0xFF008000u);
    CHECK(svg_color_fixed(S8("CornflowerBlue"), &c) && c == 0xFF6495EDu);
    CHECK(svg_color_fixed(S8("transparent"), &c) && c == 0);
    CHECK(!svg_color_fixed(S8("azul"), &c));
    CHECK(!svg_color_fixed(S8("#12"), &c));
    // A inversão da luminosidade: o branco vira preto, o vermelho fica.
    CHECK_EQ_INT(svg_color_invert(0xFFFFFFFFu), 0xFF000000u);
    CHECK_EQ_INT(svg_color_invert(0xFFFF0000u), 0xFFFF0000u);
    CHECK_EQ_INT(svg_color_invert(0x80333333u), 0x80CCCCCCu);
    Raster_Affine m = svg_transform(S8("translate(10, 20) rotate(90) scale(2)"));
    V2 p = raster_affine_apply(m, (V2) {1.0f, 0.0f});
    CHECK_NEAR(p.x, 10.0, 1e-5);
    CHECK_NEAR(p.y, 22.0, 1e-5);
    m = svg_transform(S8("matrix(1 0 0 1 5 6) skewX(45)"));
    p = raster_affine_apply(m, (V2) {0.0f, 2.0f});
    CHECK_NEAR(p.x, 7.0, 1e-5);
    CHECK_NEAR(p.y, 8.0, 1e-5);
    m = svg_transform(S8("rotate(90 10 10)"));
    p = raster_affine_apply(m, (V2) {20.0f, 10.0f});
    CHECK_NEAR(p.x, 10.0, 1e-5);
    CHECK_NEAR(p.y, 20.0, 1e-5);
    m = svg_transform(S8("translate(1,2) bogus(3)"));
    CHECK(m.dx == 0.0f && m.dy == 0.0f && m.xx == 1.0f);
}

TEST(test_svg_shapes)
{
    TestSvg t;
    test_svg_init(&t);
    // Um retângulo vermelho, um círculo azul e um caminho com arcos (um círculo em dois arcos).
    Bitmap b = test_svg_draw(&t,
                             "<svg width=\"100\" height=\"100\">"
                             "<rect x=\"10\" y=\"10\" width=\"20\" height=\"20\" fill=\"red\"/>"
                             "<circle cx=\"70\" cy=\"30\" r=\"10\" fill=\"#00f\"/>"
                             "<path d=\"M40 70 a10 10 0 1 0 20 0 a10 10 0 1 0 -20 0z\" "
                             "fill=\"lime\"/></svg>",
                             100, 100);
    CHECK_EQ_INT(test_px(b, 20, 20), 0xFFFF0000u);
    CHECK_EQ_INT(test_px(b, 5, 5), 0);
    CHECK_NEAR(test_svg_area(b, 0, 0, 50, 50), 400.0, 0.5);
    CHECK_EQ_INT(test_px(b, 70, 30), 0xFF0000FFu);
    CHECK_NEAR(test_svg_area(b, 55, 15, 85, 45), 3.14159265 * 100.0, 1.5);
    CHECK_EQ_INT(test_px(b, 50, 70), 0xFF00FF00u);
    CHECK_NEAR(test_svg_area(b, 35, 55, 65, 85), 3.14159265 * 100.0, 1.5);
    // O viewBox escala; o preserveAspectRatio centra (meet) ou estica (none).
    b = test_svg_draw(&t,
                      "<svg viewBox=\"0 0 10 10\"><rect x=\"5\" y=\"5\" width=\"5\" height=\"5\" "
                      "fill=\"red\"/></svg>",
                      40, 20);
    CHECK_NEAR(test_svg_area(b, 0, 0, 40, 20), 100.0, 0.5); // 10 × 10 a partir de (20, 10)
    CHECK_EQ_INT(test_px(b, 25, 15), 0xFFFF0000u);
    CHECK_EQ_INT(test_px(b, 15, 15), 0);
    b = test_svg_draw(&t,
                      "<svg viewBox=\"0 0 10 10\" preserveAspectRatio=\"none\"><rect width=\"10\" "
                      "height=\"10\"/></svg>",
                      40, 20);
    CHECK_NEAR(test_svg_area(b, 0, 0, 40, 20), 800.0, 0.5);
    // Os cantos arredondados, a elipse, a linha (só traço) e o polígono.
    b = test_svg_draw(&t,
                      "<svg width=\"100\" height=\"100\">"
                      "<rect width=\"40\" height=\"40\" rx=\"10\"/>"
                      "<ellipse cx=\"75\" cy=\"20\" rx=\"20\" ry=\"10\"/>"
                      "<line x1=\"0\" y1=\"60\" x2=\"40\" y2=\"60\" stroke=\"black\" "
                      "stroke-width=\"4\" fill=\"red\"/>"
                      "<polygon points=\"60,60 100,60 100,100\"/></svg>",
                      100, 100);
    CHECK_NEAR(test_svg_area(b, 0, 0, 50, 50), 1600.0 - 400.0 + 3.14159265 * 100.0, 1.5);
    CHECK_NEAR(test_svg_area(b, 50, 0, 100, 50), 3.14159265 * 200.0, 2.0);
    CHECK_NEAR(test_svg_area(b, 0, 50, 50, 70), 160.0, 0.5);
    CHECK_NEAR(test_svg_area(b, 50, 50, 100, 100), 800.0, 0.5);
    arena_destroy(t.arena);
}

TEST(test_svg_style)
{
    TestSvg t;
    test_svg_init(&t);
    // A especificidade, o style e o !important; o padrão é a cor do texto do tema; currentColor
    // e as cores do tema.
    Bitmap b = test_svg_draw(
        &t,
        "<svg width=\"65\" height=\"10\">"
        "<style>rect { fill: green } .a { fill: red } #b { fill: blue } g > .c { fill: yellow }"
        " .i { fill: navy !important } svg .d:hover { fill: pink }</style>"
        "<rect class=\"a\" id=\"b\" width=\"10\" height=\"10\"/>"
        "<rect class=\"a\" x=\"10\" width=\"10\" height=\"10\" style=\"fill: purple\"/>"
        "<g><rect class=\"c\" x=\"20\" width=\"10\" height=\"10\"/></g>"
        "<rect class=\"i\" x=\"30\" width=\"10\" height=\"10\" style=\"fill: lime\"/>"
        "<path class=\"d\" d=\"M40 0h10v10h-10z\"/>"
        "<g color=\"#ff8000\"><path d=\"M50 0h5v10h-5z\" fill=\"currentColor\"/>"
        "<rect x=\"55\" width=\"5\" height=\"10\" style=\"fill: var(--texto)\"/>"
        "<rect x=\"60\" width=\"5\" height=\"10\" fill=\"blue\"/></g></svg>",
        65, 10);
    CHECK_EQ_INT(test_px(b, 5, 5), 0xFF0000FFu);
    CHECK_EQ_INT(test_px(b, 15, 5), 0xFF800080u);
    CHECK_EQ_INT(test_px(b, 25, 5), 0xFFFFFF00u);
    CHECK_EQ_INT(test_px(b, 35, 5), 0xFF000080u);
    CHECK_EQ_INT(test_px(b, 45, 5), 0xFF171B22u); // a pseudo-classe não casa: o padrão
    CHECK_EQ_INT(test_px(b, 52, 5), 0xFFFF8000u);
    CHECK_EQ_INT(test_px(b, 57, 5), 0xFF102030u);
    CHECK_EQ_INT(test_px(b, 62, 5), 0xFF008000u); // o atributo perde para a regra do <style>
    // No tema escuro: as cores fixas invertem a luminosidade; as do tema, não.
    t.theme.invert = true;
    b = test_svg_draw(&t,
                      "<svg width=\"30\" height=\"10\"><rect width=\"10\" height=\"10\" "
                      "fill=\"white\"/><rect x=\"10\" width=\"10\" height=\"10\" fill=\"#e3f2fd\"/>"
                      "<rect x=\"20\" width=\"10\" height=\"10\" fill=\"var(--info)\"/></svg>",
                      30, 10);
    CHECK_EQ_INT(test_px(b, 5, 5), 0xFF000000u);
    CHECK_EQ_INT(test_px(b, 15, 5), 0xFF02111Cu); // #e3f2fd: 227 242 253, menos 225
    CHECK_EQ_INT(test_px(b, 25, 5), 0xFF43665Au);
    arena_destroy(t.arena);
}

TEST(test_svg_stroke_and_gradient)
{
    TestSvg t;
    test_svg_init(&t);
    // O traço (largura, tracejado), o degradê linear na caixa e o radial no espaço do usuário.
    Bitmap b = test_svg_draw(
        &t,
        "<svg width=\"100\" height=\"60\"><defs>"
        "<linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"black\"/>"
        "<stop offset=\"100%\" stop-color=\"white\"/></linearGradient>"
        "<linearGradient id=\"h\" href=\"#g\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\"/>"
        "<radialGradient id=\"r\" gradientUnits=\"userSpaceOnUse\" cx=\"80\" cy=\"40\" r=\"10\">"
        "<stop offset=\".5\" stop-color=\"red\"/><stop offset=\"1\" stop-color=\"blue\"/>"
        "</radialGradient></defs>"
        "<rect x=\"0\" y=\"0\" width=\"50\" height=\"10\" fill=\"url(#g)\"/>"
        "<rect x=\"0\" y=\"20\" width=\"10\" height=\"40\" fill=\"url(#h)\"/>"
        "<circle cx=\"80\" cy=\"40\" r=\"10\" fill=\"url(#r)\"/>"
        "<rect x=\"20\" y=\"20\" width=\"20\" height=\"20\" fill=\"url(#nada) #0f0\"/>"
        "<path d=\"M60 5 H100\" stroke=\"black\" stroke-width=\"4\" "
        "stroke-dasharray=\"5 5\"/></svg>",
        100, 60);
    u32 left = test_px(b, 0, 5) & 0xFFu;
    u32 right = test_px(b, 49, 5) & 0xFFu;
    CHECK(left < 8 && right > 247);
    CHECK_NEAR((f64) (test_px(b, 25, 5) & 0xFFu), 130.0, 2.0);
    // O href empresta as paradas; a direção é a dele (vertical).
    CHECK((test_px(b, 5, 20) & 0xFFu) < 6 && (test_px(b, 5, 59) & 0xFFu) > 249);
    // Até a metade do raio, o vermelho da primeira parada; perto da borda, quase azul.
    CHECK_EQ_INT(test_px(b, 80, 40), 0xFFFF0000u);
    CHECK((test_px(b, 80, 31) & 0xFFu) > 170);     // t = 0,85: 70% do caminho até o azul
    CHECK_EQ_INT(test_px(b, 30, 30), 0xFF00FF00u); // a reserva do url que não existe
    // Traços de 5 em 5: o primeiro de 60 a 65.
    CHECK_EQ_INT(test_px(b, 62, 5), 0xFF000000u);
    CHECK_EQ_INT(test_px(b, 67, 5), 0);
    CHECK_NEAR(test_svg_area(b, 55, 0, 100, 10), 4.0 * 20.0, 0.5);
    arena_destroy(t.arena);
}

TEST(test_svg_groups)
{
    TestSvg t;
    test_svg_init(&t);
    // A opacidade de um grupo vem numa camada: onde as formas se cruzam, o mesmo alfa.
    Bitmap b = test_svg_draw(&t,
                             "<svg width=\"30\" height=\"10\"><g opacity=\"0.5\">"
                             "<rect width=\"20\" height=\"10\" fill=\"red\"/>"
                             "<rect x=\"10\" width=\"20\" height=\"10\" fill=\"red\"/></g></svg>",
                             30, 10);
    CHECK_EQ_INT(test_px(b, 5, 5) >> 24u, 128);
    CHECK_EQ_INT(test_px(b, 15, 5) >> 24u, 128);
    // <use> com x e y, o <symbol> com viewBox, display:none e o <use> de um ancestral (ignorado).
    b = test_svg_draw(
        &t,
        "<svg width=\"40\" height=\"20\"><defs>"
        "<rect id=\"q\" width=\"5\" height=\"5\" fill=\"blue\"/>"
        "<symbol id=\"s\" viewBox=\"0 0 1 1\"><rect width=\"1\" height=\"1\"/></symbol>"
        "</defs><use href=\"#q\" x=\"10\" y=\"10\"/>"
        "<use href=\"#s\" x=\"20\" width=\"10\" height=\"10\" fill=\"red\"/>"
        "<g id=\"loop\"><use href=\"#loop\"/></g>"
        "<rect x=\"30\" width=\"10\" height=\"10\" display=\"none\"/></svg>",
        40, 20);
    CHECK_EQ_INT(test_px(b, 12, 12), 0xFF0000FFu);
    CHECK_EQ_INT(test_px(b, 2, 2), 0);
    CHECK_EQ_INT(test_px(b, 25, 5), 0xFFFF0000u);
    CHECK_EQ_INT(test_px(b, 35, 5), 0);
    arena_destroy(t.arena);
}

TEST(test_svg_markers)
{
    TestSvg t;
    test_svg_init(&t);
    // Uma seta no fim de uma linha para a direita e de outra para baixo (orient auto).
    Bitmap b = test_svg_draw(
        &t,
        "<svg width=\"100\" height=\"100\"><defs>"
        "<marker id=\"seta\" viewBox=\"0 0 10 10\" refX=\"10\" refY=\"5\" markerWidth=\"4\" "
        "markerHeight=\"4\" orient=\"auto\"><path d=\"M0 0 L10 5 L0 10 z\" fill=\"red\"/></marker>"
        "</defs><line x1=\"10\" y1=\"20\" x2=\"60\" y2=\"20\" stroke=\"black\" stroke-width=\"2\" "
        "marker-end=\"url(#seta)\"/><path d=\"M80 10 V70\" stroke=\"black\" stroke-width=\"2\" "
        "marker-end=\"url(#seta)\"/></svg>",
        100, 100);
    // A ponta da seta (8 × 8 px: 4 vezes a largura do traço) termina no fim da linha.
    CHECK_EQ_INT(test_px(b, 57, 20), 0xFFFF0000u);
    CHECK_EQ_INT(test_px(b, 62, 20), 0);
    CHECK(test_svg_area(b, 50, 14, 61, 27) > 25.0);
    CHECK_EQ_INT(test_px(b, 80, 67), 0xFFFF0000u);
    CHECK(test_svg_area(b, 73, 60, 88, 71) > 25.0);
    arena_destroy(t.arena);
}

TEST(test_svg_text)
{
    TestSvg t;
    test_svg_init(&t);
    // O texto centrado no meio (text-anchor middle, dominant-baseline middle): a tinta fica em
    // volta de (50, 20).
    Bitmap b = test_svg_draw(&t,
                             "<svg width=\"100\" height=\"40\"><text x=\"50\" y=\"20\" "
                             "font-size=\"16\" text-anchor=\"middle\" dominant-baseline=\"middle\" "
                             "fill=\"black\">  Prazo   de\n posse </text></svg>",
                             100, 40);
    f64 left = test_svg_area(b, 0, 0, 50, 40);
    f64 right = test_svg_area(b, 50, 0, 100, 40);
    f64 top = test_svg_area(b, 0, 0, 100, 20);
    f64 bottom = test_svg_area(b, 0, 20, 100, 40);
    CHECK(left > 20.0 && right > 20.0);
    CHECK_NEAR(left / right, 1.0, 0.35);
    CHECK_NEAR(top / bottom, 1.0, 0.6);
    CHECK_EQ_INT(test_px(b, 2, 2), 0);
    // Duas linhas em <tspan>, cada uma com x: a segunda 20 abaixo; um emoji colorido no meio.
    b = test_svg_draw(&t,
                      "<svg width=\"100\" height=\"60\"><text x=\"10\" y=\"20\" font-size=\"16\">"
                      "<tspan x=\"10\">Um</tspan> <tspan x=\"10\" dy=\"20\">Dois \xF0\x9F\x92\xA1"
                      "</tspan></text></svg>",
                      100, 60);
    CHECK(test_svg_area(b, 0, 0, 100, 22) > 10.0);
    CHECK(test_svg_area(b, 0, 26, 100, 45) > 10.0);
    // O 💡 (amarelo): algum pixel com o vermelho e o verde altos e o azul baixo.
    bool yellow = false;
    for (i32 y = 26; y < 45 && !yellow; y++) {
        for (i32 x = 40; x < 100 && !yellow; x++) {
            u32 p = test_px(b, x, y);
            yellow = (p >> 24u) == 255 && (p >> 16u & 0xFFu) > 200 && (p >> 8u & 0xFFu) > 150 &&
                     (p & 0xFFu) < 100;
        }
    }
    CHECK(yellow);
    arena_destroy(t.arena);
}

TEST(test_svg_hostile)
{
    TestSvg t;
    test_svg_init(&t);
    // Nada disso derruba: números absurdos, caminhos quebrados, ciclos, profundidade.
    static const char *const cases[] = {
        "<svg width=\"10\" height=\"10\"><path d=\"M1e30 1e30 L-1e30 5 Z\" stroke=\"red\" "
        "stroke-width=\"1e20\"/></svg>",
        "<svg width=\"10\" height=\"10\"><path d=\"L5 5 M 1 1 L 2\"/><path d=\"M0 0 A 0 0 0 1 1 "
        "5 5 a1 1 0 2 1 3 3\"/></svg>",
        "<svg width=\"10\" height=\"10\"><rect width=\"5\" height=\"5\" transform=\"scale(0)\"/>"
        "<rect width=\"5\" height=\"5\" stroke=\"red\" stroke-dasharray=\"0.000001\"/></svg>",
        "<svg width=\"10\" height=\"10\"><g id=\"a\"><use href=\"#b\"/></g><g id=\"b\"><use "
        "href=\"#a\"/></g><use href=\"#a\"/></svg>",
        "<svg width=\"10\" height=\"10\"><defs><marker id=\"m\"><path d=\"M0 0L1 1\" "
        "marker-end=\"url(#m)\" stroke=\"red\"/></marker></defs><path d=\"M0 0 L5 5\" "
        "marker-end=\"url(#m)\" stroke=\"red\"/></svg>",
        "<svg width=\"10\" height=\"10\"><linearGradient id=\"g\" href=\"#g\"/><rect width=\"5\" "
        "height=\"5\" fill=\"url(#g)\"/><text font-size=\"1e9\">x</text>"
        "<text font-size=\"-3\">y</text></svg>",
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Bitmap b = test_svg_draw(&t, cases[i], 10, 10);
        CHECK(b.pixels != nullptr);
    }
    // 64 grupos uns dentro dos outros passam; 65, não.
    char deep[2048];
    u64 n = 0;
    n += (u64) snprintf(deep + n, sizeof(deep) - n, "<svg>");
    for (u32 i = 0; i < 63; i++) {
        n += (u64) snprintf(deep + n, sizeof(deep) - n, "<g>");
    }
    for (u32 i = 0; i < 63; i++) {
        n += (u64) snprintf(deep + n, sizeof(deep) - n, "</g>");
    }
    snprintf(deep + n, sizeof(deep) - n, "</svg>");
    CHECK(svg_parse(t.arena, str8_cstr(deep)).document != nullptr);
    n = (u64) snprintf(deep, sizeof(deep), "<svg>");
    for (u32 i = 0; i < 64; i++) {
        n += (u64) snprintf(deep + n, sizeof(deep) - n, "<g>");
    }
    CHECK(svg_parse(t.arena, str8_cstr(deep)).document == nullptr);
    arena_destroy(t.arena);
}

static void test_fuzz_svg_one(void *user, const u8 *data, u64 size)
{
    fuzz_svg_input(user, data, size);
}

// O corpus mínimo do fuzzer (tests/fuzz/svg/, ./build.sh fuzz svg) pelo mesmo alvo dele.
TEST(test_fuzz_corpus)
{
    Arena *arena = arena_create(0);
    Fuzz_Svg svg;
    fuzz_svg_init(&svg);
    CHECK(fuzz_corpus_replay(arena, "tests/fuzz/svg", test_fuzz_svg_one, &svg) >= 5);
    fuzz_svg_free(&svg);
    arena_destroy(arena);
}

int main(void)
{
    RUN_TEST(test_svg_xml_errors);
    RUN_TEST(test_svg_size);
    RUN_TEST(test_svg_values);
    RUN_TEST(test_svg_shapes);
    RUN_TEST(test_svg_style);
    RUN_TEST(test_svg_stroke_and_gradient);
    RUN_TEST(test_svg_groups);
    RUN_TEST(test_svg_markers);
    RUN_TEST(test_svg_text);
    RUN_TEST(test_svg_hostile);
    RUN_TEST(test_fuzz_corpus);
    scratch_release_thread();
    return test_finish("svg");
}
