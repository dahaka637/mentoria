// test_math.c — testes do módulo de matemática (src/math) e da leitura da tabela MATH
// (src/font/font_math.c), com a fonte de matemática embutida (assets/fonts/
// ConcurseiroMatematica.ttf, o STIX Two Math recortado).
//
// Também gera a folha de prova visual: `test_math --folha saida.png` compõe as fórmulas de
// FORMULAS (as de concurso: juros, probabilidade, combinatória, PA e PG, frações, matrizes,
// sistemas, integrais, raízes...) e as rasteriza com o cache de glifos do módulo font, para
// comparar com o LaTeX/KaTeX.

#include "base/base.h"
#include "base/base.c"
#include "raster/raster.c"
#include "font/font.c"
#include "math/math.c"
#include "png/png.c"

#include "test.h"

static const u8 math_font_file[] = {
#embed "../assets/fonts/ConcurseiroMatematica.ttf"
};

static Font_Face *test_face(Arena *arena)
{
    Font_LoadResult result =
        font_face_load(arena, str8(math_font_file, sizeof(math_font_file)), S8("matemática"));
    if (result.face == nullptr) {
        fprintf(stderr, "falha ao carregar a fonte: %.*s\n", (int) result.error.len,
                (const char *) result.error.data);
        exit(1);
    }
    return result.face;
}

// ---- Folha de prova ------------------------------------------------------------------------

typedef struct Sheet_Formula {
    const char *latex;
    bool display;
} Sheet_Formula;

static const Sheet_Formula FORMULAS[] = {
    {"M = C(1+i)^n", true},
    {"M = C \\left(1 + \\frac{i}{100}\\right)^{t}", true},
    {"J = C \\cdot i \\cdot t, \\quad i = 0{,}5\\% \\text{ ao mês}", true},
    {"P(A \\cup B) = P(A) + P(B) - P(A \\cap B)", true},
    {"P(A \\mid B) = \\frac{P(A \\cap B)}{P(B)}", true},
    {"C_{n,p} = \\binom{n}{p} = \\frac{n!}{p!\\,(n-p)!}", true},
    {"A_{n,p} = \\frac{n!}{(n-p)!}, \\qquad P_n = n!", true},
    {"a_n = a_1 + (n-1)\\,r \\qquad S_n = \\frac{(a_1 + a_n)\\,n}{2}", true},
    {"a_n = a_1 \\cdot q^{n-1} \\qquad S_n = \\frac{a_1\\,(q^n - 1)}{q - 1}", true},
    {"S_\\infty = \\frac{a_1}{1-q}, \\quad |q| < 1", true},
    {"x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}, \\quad \\Delta = b^2 - 4ac", true},
    {"\\frac{1}{1 + \\frac{1}{1 + \\frac{1}{x}}} = \\cfrac{1}{2 + \\cfrac{1}{3}}", true},
    {"\\sqrt[3]{x^2 + y^2} \\quad \\sqrt{\\sqrt{2} + \\sqrt{3}} \\quad \\sqrt{\\frac{a}{b}}", true},
    {"\\sum_{i=1}^{n} i = \\frac{n(n+1)}{2} \\qquad \\prod_{k=1}^{n} k = n!", true},
    {"\\int_0^1 x^2\\,dx = \\frac{1}{3} \\qquad \\oint_C \\vec{F} \\cdot d\\vec{r}", true},
    {"\\int_{a}^{b} f(x)\\,\\mathrm{d}x = F(b) - F(a)", true},
    {"\\lim_{x \\to 0} \\frac{\\sin x}{x} = 1 \\qquad "
     "\\lim_{n\\to\\infty}\\left(1+\\frac{1}{n}\\right)^n = e",
     true},
    {"f'(x) = \\lim_{h \\to 0} \\frac{f(x+h) - f(x)}{h}, \\quad f''(x)", true},
    {"A = \\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix} \\quad \\det A = \\begin{vmatrix} a & b "
     "\\\\ c & d \\end{vmatrix} = ad - bc",
     true},
    {"I_3 = \\begin{bmatrix} 1 & 0 & 0 \\\\ 0 & 1 & 0 \\\\ 0 & 0 & 1 \\end{bmatrix} \\quad "
     "\\begin{Vmatrix} x \\end{Vmatrix}",
     true},
    {"\\begin{cases} x + y = 10 \\\\ x - y = 2 \\end{cases}", true},
    {"|x| = \\begin{cases} x, & \\text{se } x \\geq 0 \\\\ -x, & \\text{se } x < 0 \\end{cases}",
     true},
    {"\\begin{aligned} f(x) &= (x+1)^2 \\\\ &= x^2 + 2x + 1 \\end{aligned}", true},
    {"\\log_a b = \\frac{\\log_c b}{\\log_c a} \\qquad \\ln e = 1", true},
    {"\\sin^2\\theta + \\cos^2\\theta = 1 \\qquad \\sen 30^\\circ = \\tfrac{1}{2}", true},
    {"\\bar{x} = \\frac{1}{n}\\sum_{i=1}^{n} x_i \\qquad \\sigma = \\sqrt{\\frac{\\sum (x_i - "
     "\\bar{x})^2}{n}}",
     true},
    {"\\vec{v} = \\overrightarrow{AB} \\quad \\hat{\\imath},\\ \\vec{i},\\ \\tilde{a},\\ "
     "\\dot{x},\\ "
     "\\ddot{y},\\ \\widehat{ABC},\\ \\overline{AB}",
     true},
    {"\\overbrace{1 + 2 + \\cdots + n}^{n \\text{ termos}} \\quad \\underbrace{a + "
     "b}_{\\text{soma}}",
     true},
    {"\\forall x \\in \\mathbb{R},\\ x^2 \\geq 0 \\qquad \\exists\\, n \\in \\mathbb{N} : n "
     "\\notin "
     "\\emptyset",
     true},
    {"A \\subseteq B \\Leftrightarrow \\forall x\\,(x \\in A \\Rightarrow x \\in B)", true},
    {"\\neg(p \\land q) \\equiv \\neg p \\lor \\neg q \\qquad p \\to q", true},
    {"3{,}14 \\approx \\pi \\qquad 1\\,000 \\times 0{,}05 = 50 \\qquad a \\neq b", true},
    {"\\left\\lfloor \\frac{x}{2} \\right\\rfloor + \\left\\lceil \\frac{x}{2} \\right\\rceil = x",
     true},
    {"\\mathcal{L}\\ \\mathfrak{g}\\ \\mathbf{v}\\ \\boldsymbol{\\alpha}\\ \\mathsf{T}\\ "
     "\\mathtt{x}\\ "
     "\\mathbb{Z}\\ \\mathrm{d}x",
     true},
    {"e^{i\\pi} + 1 = 0 \\qquad e^{-x^2/2} \\qquad 2^{2^{x}} \\qquad x_1^2 + x_2^2 \\qquad a_{ij}",
     true},
    {"\\big( \\Big( \\bigg( \\Bigg( \\quad \\Bigg] \\bigg] \\Big] \\big] \\quad \\Bigg\\{ \\Bigg| "
     "\\Bigg\\langle",
     true},
    {"\\left\\{ x \\in \\mathbb{N} \\;\\middle|\\; x < 5 \\right\\} \\qquad \\left| \\frac{a}{b} "
     "\\right|",
     true},
    {"\\alpha\\beta\\gamma\\delta\\epsilon\\varepsilon\\theta\\lambda\\mu\\pi\\rho\\sigma\\phi\\var"
     "phi"
     "\\omega \\quad \\Gamma\\Delta\\Theta\\Lambda\\Sigma\\Phi\\Omega",
     true},
    {"\\textstyle \\sum_{i=1}^n i, \\ \\frac{a}{b}, \\ \\lim_{x\\to 0} f(x), \\ \\int_0^1 f, \\ "
     "\\binom{n}{k}",
     false},
    {"V_n, P^2, T_1, f_n, Y_k, A^2, W^2 \\qquad x \\bmod 3 \\qquad a \\equiv b \\pmod{m}", true},
    {"\\overset{\\text{def}}{=} \\quad \\underset{n}{\\max} \\quad \\stackrel{?}{=} \\quad "
     "\\operatorname{mdc}(a, b) \\quad \\not\\subset",
     true},
};

typedef struct Sheet {
    u8 *coverage; // 0 = branco, 255 = preto
    i32 width;
    i32 height;
} Sheet;

static void sheet_blend(Sheet *sheet, i32 x, i32 y, u32 value)
{
    if (x < 0 || y < 0 || x >= sheet->width || y >= sheet->height) {
        return;
    }
    u8 *pixel = &sheet->coverage[(i64) y * sheet->width + x];
    *pixel = (u8) (*pixel + (value * (255u - *pixel) + 127u) / 255u);
}

// Retângulo com antisserrilhado pela área coberta de cada pixel.
static void sheet_rect(Sheet *sheet, f32 x0, f32 y0, f32 x1, f32 y1)
{
    for (i32 y = (i32) floorf(y0); y < (i32) ceilf(y1); y++) {
        f32 cover_y = MIN(y1, (f32) y + 1.0f) - MAX(y0, (f32) y);
        for (i32 x = (i32) floorf(x0); x < (i32) ceilf(x1); x++) {
            f32 cover_x = MIN(x1, (f32) x + 1.0f) - MAX(x0, (f32) x);
            sheet_blend(sheet, x, y, (u32) (cover_x * cover_y * 255.0f + 0.5f));
        }
    }
}

// Recorte das peças de montagem (Math_Glyph.clip_*), em pixels da folha: pinta só os pixels
// cujo centro cai em [from, to) no eixo dado.
typedef struct Sheet_Clip {
    bool active;
    bool vertical;
    f32 from, to;
} Sheet_Clip;

static void sheet_glyph(Sheet *sheet, Font_Cache *cache, const Font_Face *face, u32 glyph, f32 x,
                        f32 baseline, f32 size_px, Sheet_Clip clip)
{
    f32 pen = floorf(x);
    u32 subpixel = (u32) ((x - pen) * (f32) FONT_SUBPIXEL_STEPS) % FONT_SUBPIXEL_STEPS;
    Font_GlyphBitmap bitmap = font_cache_glyph(cache, face, glyph, size_px, subpixel, 0xFF000000u);
    if (bitmap.coverage == nullptr) {
        return;
    }
    i32 left = (i32) pen + bitmap.offset_x;
    i32 top = (i32) roundf(baseline) + bitmap.offset_y;
    for (i32 row = 0; row < bitmap.height; row++) {
        for (i32 col = 0; col < bitmap.width; col++) {
            f32 center = (f32) (clip.vertical ? top + row : left + col) + 0.5f;
            if (clip.active && (center < clip.from || center >= clip.to)) {
                continue;
            }
            sheet_blend(sheet, left + col, top + row, bitmap.coverage[row * bitmap.stride + col]);
        }
    }
}

// Texto simples (a legenda com o LaTeX) com a própria fonte de matemática.
static void sheet_text(Sheet *sheet, Arena *arena, Font_Cache *cache, const Font_Face *face,
                       Str8 text, f32 x, f32 baseline, f32 size_px)
{
    Font_Run run = font_shape(arena, face, size_px, text);
    for (u32 i = 0; i < run.count; i++) {
        sheet_glyph(sheet, cache, face, run.glyphs[i].glyph, x + run.glyphs[i].x, baseline, size_px,
                    (Sheet_Clip) {0});
    }
}

static int sheet_write(const char *path, const Sheet_Formula *formulas, u32 count)
{
    Arena *arena = arena_create(MB(8));
    Font_Face *face = test_face(arena);
    Font_Cache *cache = font_cache_create(0);
    const f32 size = 30.0f; // px por em das fórmulas
    const f32 label_size = 13.0f;
    const i32 margin = 24;
    Sheet sheet = {.width = 1500};

    // Primeiro mede, para saber a altura da folha.
    Math_Layout *layouts = PUSH_ARRAY(arena, Math_Layout, count);
    f32 total = (f32) margin;
    for (u32 i = 0; i < count; i++) {
        layouts[i] = math_layout(arena, face, str8_cstr(formulas[i].latex), formulas[i].display);
        f32 height = (layouts[i].height + layouts[i].depth) * size;
        total += label_size * 1.6f + MAX(height, size) + 22.0f;
    }
    sheet.height = (i32) total + margin;
    sheet.coverage = PUSH_ARRAY(arena, u8, (u64) sheet.width * (u64) sheet.height);

    f32 y = (f32) margin;
    for (u32 i = 0; i < count; i++) {
        const Math_Layout *layout = &layouts[i];
        char label[600];
        snprintf(label, sizeof(label), "%u. %s%s", i + 1, formulas[i].display ? "" : "[em linha] ",
                 formulas[i].latex);
        y += label_size * 1.3f;
        sheet_text(&sheet, arena, cache, face, str8_cstr(label), (f32) margin, y, label_size);
        y += label_size * 0.3f;
        if (layout->error.len > 0) {
            char message[400];
            snprintf(message, sizeof(message), "ERRO em %u: %.*s", layout->error_offset,
                     (int) layout->error.len, (const char *) layout->error.data);
            sheet_text(&sheet, arena, cache, face, str8_cstr(message), (f32) margin + 20.0f,
                       y + size, 16.0f);
            y += size + 22.0f;
            continue;
        }
        f32 baseline = roundf(y + MAX(layout->height * size, 0.0f) + 6.0f);
        f32 left = (f32) margin + 20.0f;
        for (u32 g = 0; g < layout->glyph_count; g++) {
            const Math_Glyph *glyph = &layout->glyphs[g];
            f32 origin = glyph->clip_vertical ? baseline : left;
            Sheet_Clip clip = {
                .active = glyph->clip_from != glyph->clip_to,
                .vertical = glyph->clip_vertical,
                .from = roundf(origin + glyph->clip_from * size),
                .to = roundf(origin + glyph->clip_to * size),
            };
            sheet_glyph(&sheet, cache, face, glyph->glyph, left + glyph->x * size,
                        baseline + glyph->y * size, glyph->size * size, clip);
        }
        for (u32 r = 0; r < layout->rect_count; r++) {
            const Math_Rect *rect = &layout->rects[r];
            f32 x0 = left + rect->x * size;
            f32 y0 = baseline + rect->y * size;
            sheet_rect(&sheet, x0, y0, x0 + rect->width * size, y0 + rect->height * size);
        }
        y += MAX((layout->height + layout->depth) * size, size) + 22.0f;
    }

    u32 *pixels = PUSH_ARRAY_NO_ZERO(arena, u32, (u64) sheet.width * (u64) sheet.height);
    for (i64 i = 0; i < (i64) sheet.width * sheet.height; i++) {
        u32 v = 255u - sheet.coverage[i];
        pixels[i] = 0xFF000000u | v << 16u | v << 8u | v;
    }
    Bitmap bitmap = {
        .pixels = pixels, .width = sheet.width, .height = sheet.height, .stride = sheet.width};
    Str8 png = png_encode(arena, bitmap);
    FILE *file = fopen(path, "wb");
    bool ok = file != nullptr && fwrite(png.data, 1, png.len, file) == png.len;
    ok = file != nullptr && fclose(file) == 0 && ok;
    font_cache_destroy(cache);
    arena_destroy(arena);
    if (!ok) {
        fprintf(stderr, "não foi possível gravar %s\n", path);
        return 1;
    }
    printf("%s: %u fórmulas\n", path, count);
    return 0;
}

// ---- Testes ----------------------------------------------------------------------------------
// Valores de referência da fonte conferidos com o fontTools 4.68 (em unidades de 1/1000 em, o
// unitsPerEm do STIX).

#define TOL 1e-4f

static Arena *test_arena;
static Font_Face *test_math;

static u32 gid(u32 codepoint) { return font_glyph_index(test_math, codepoint); }

static f32 advance(u32 codepoint, f32 scale)
{
    return font_glyph_advance(test_math, gid(codepoint), scale);
}

static Math_Layout layout_of(const char *latex, bool display)
{
    Math_Layout layout = math_layout(test_arena, test_math, str8_cstr(latex), display);
    if (layout.error.len > 0) {
        fprintf(stderr, "  \"%s\": %.*s (byte %u)\n", latex, (int) layout.error.len,
                (const char *) layout.error.data, layout.error_offset);
    }
    // Sem glifos ou traços (uma falha), o teste reprova pelos valores em vez de quebrar ao indexar.
    static Math_Glyph no_glyphs[64];
    static Math_Rect no_rects[16];
    if (layout.glyphs == nullptr) {
        CHECK(layout.glyph_count == 0);
        layout.glyphs = no_glyphs;
    }
    if (layout.rects == nullptr) {
        CHECK(layout.rect_count == 0);
        layout.rects = no_rects;
    }
    return layout;
}

// O n-ésimo glifo com o índice dado (nullptr se não há).
static const Math_Glyph *find_glyph(const Math_Layout *layout, u32 glyph, u32 nth)
{
    for (u32 i = 0; i < layout->glyph_count; i++) {
        if (layout->glyphs[i].glyph == glyph && nth-- == 0) {
            return &layout->glyphs[i];
        }
    }
    return nullptr;
}

TEST(test_math_table)
{
    Font_Face *face = test_math;
    CHECK(font_math_present(face));
    CHECK_NEAR(font_math_constant(face, FONT_MATH_SCRIPT_PERCENT_SCALE_DOWN, 1.0f), 70, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_SCRIPT_SCRIPT_PERCENT_SCALE_DOWN, 1.0f), 55, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_DELIMITED_SUB_FORMULA_MIN_HEIGHT, 1000.0f), 1325,
               0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_DISPLAY_OPERATOR_MIN_HEIGHT, 1000.0f), 1800, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_MATH_LEADING, 1000.0f), 150, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_AXIS_HEIGHT, 1000.0f), 258, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_AXIS_HEIGHT, 1.0f), 0.258f, 1e-6f);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_SUPERSCRIPT_SHIFT_UP_CRAMPED, 1000.0f), 252, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_FRACTION_RULE_THICKNESS, 1000.0f), 68, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_SKEWED_FRACTION_HORIZONTAL_GAP, 1000.0f), 350, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_RADICAL_KERN_AFTER_DEGREE, 1000.0f), -335, 0);
    CHECK_NEAR(font_math_constant(face, FONT_MATH_RADICAL_DEGREE_BOTTOM_RAISE_PERCENT, 1.0f), 55,
               0);
    CHECK_NEAR(font_math_min_connector_overlap(face, 1000.0f), 100, 0);

    CHECK_NEAR(font_math_italic_correction(face, gid(0x1D453), 1000.0f), 20, 0); // 𝑓
    CHECK_NEAR(font_math_italic_correction(face, gid(0x222B), 1000.0f), 230, 0); // ∫
    CHECK_NEAR(font_math_italic_correction(face, gid('x'), 1000.0f), 0, 0);
    f32 attach = 0.0f;
    CHECK(font_math_top_accent(face, gid(0x1D465), 1000.0f, &attach)); // 𝑥
    CHECK_NEAR(attach, 345, 0);
    CHECK(font_math_top_accent(face, gid(0x302), 1000.0f, &attach)); // circunflexo combinante
    CHECK_NEAR(attach, -230, 0);
    CHECK(!font_math_top_accent(face, gid(0x2211), 1000.0f, &attach));

    // Kerns de canto: 𝑃 embaixo à direita (-219 até 277, -70 acima); 𝐴 em cima à direita.
    CHECK_NEAR(font_math_kern(face, gid(0x1D443), FONT_MATH_BOTTOM_RIGHT, 0, 1000.0f), -219, 0);
    CHECK_NEAR(font_math_kern(face, gid(0x1D443), FONT_MATH_BOTTOM_RIGHT, 300, 1000.0f), -70, 0);
    CHECK_NEAR(font_math_kern(face, gid(0x1D443), FONT_MATH_TOP_RIGHT, 300, 1000.0f), 0, 0);
    CHECK_NEAR(font_math_kern(face, gid(0x1D434), FONT_MATH_TOP_RIGHT, 100, 1000.0f), 58, 0);
    CHECK_NEAR(font_math_kern(face, gid(0x1D434), FONT_MATH_TOP_RIGHT, 300, 1000.0f), -58, 0);
    CHECK_NEAR(font_math_kern(face, gid(0x1D434), FONT_MATH_TOP_RIGHT, 400, 1000.0f), -70, 0);
    CHECK_NEAR(font_math_kern(face, gid(0x1D434), FONT_MATH_BOTTOM_LEFT, 0, 1000.0f), 86, 0);

    // Parêntese: 13 variantes de 933 a 3821 e a montagem de 3 peças com a do meio extensora.
    Font_MathConstruction paren = font_math_construction(test_arena, face, gid('('), true, 1000.0f);
    CHECK_EQ_INT(paren.variant_count, 13);
    CHECK_EQ_INT(paren.variants[0].glyph, gid('('));
    CHECK_NEAR(paren.variants[0].advance, 933, 0);
    CHECK_EQ_INT(paren.variants[1].glyph, 497);
    CHECK_NEAR(paren.variants[12].advance, 3821, 0);
    CHECK_EQ_INT(paren.part_count, 3);
    CHECK_EQ_INT(paren.parts[0].glyph, gid(0x239D)); // ⎝, o gancho de baixo
    CHECK(!paren.parts[0].extender && paren.parts[1].extender && !paren.parts[2].extender);
    CHECK_NEAR(paren.parts[0].end_connector, 250, 0);
    CHECK_NEAR(paren.parts[1].start_connector, 1000, 0);
    CHECK_NEAR(paren.parts[1].full_advance, 1252, 0);
    // O somatório tem duas variantes e nenhuma montagem; ∑ não estica na horizontal.
    Font_MathConstruction sum = font_math_construction(test_arena, face, gid(0x2211), true, 1.0f);
    CHECK_EQ_INT(sum.variant_count, 2);
    CHECK_EQ_INT(sum.variants[1].glyph, 778);
    CHECK(sum.parts == nullptr && sum.part_count == 0);
    CHECK_EQ_INT(font_math_construction(test_arena, face, gid(0x2211), false, 1.0f).variant_count,
                 0);
    // Chave horizontal: 6 variantes e 5 peças.
    Font_MathConstruction brace =
        font_math_construction(test_arena, face, gid(0x23DE), false, 1000.0f);
    CHECK_EQ_INT(brace.variant_count, 6);
    CHECK_NEAR(brace.variants[5].advance, 2601, 0);
    CHECK_EQ_INT(brace.part_count, 5);
    CHECK(brace.parts[1].extender && brace.parts[3].extender && !brace.parts[2].extender);

    Font_GlyphBox box = font_glyph_box(face, gid('('), 1000.0f);
    CHECK_NEAR(box.x_min, 45, 0);
    CHECK_NEAR(box.y_min, -196, 0);
    CHECK_NEAR(box.x_max, 327, 0);
    CHECK_NEAR(box.y_max, 736, 0);
    box = font_glyph_box(face, gid(' '), 1000.0f);
    CHECK(box.x_min == 0 && box.y_min == 0 && box.x_max == 0 && box.y_max == 0);
}

static u32 read_u32(const u8 *p)
{
    return (u32) p[0] << 24u | (u32) p[1] << 16u | (u32) p[2] << 8u | (u32) p[3];
}

TEST(test_math_table_absent_or_broken)
{
    Arena *arena = arena_create(MB(8));
    u8 *file = PUSH_ARRAY_NO_ZERO(arena, u8, sizeof(math_font_file));
    memcpy(file, math_font_file, sizeof(math_font_file));
    Str8 bytes = str8(file, sizeof(math_font_file));
    // A tabela MATH no diretório de tabelas.
    u64 record = 0;
    for (u32 i = 0; i < ((u32) file[4] << 8u | file[5]); i++) {
        if (memcmp(file + 12 + 16 * (u64) i, "MATH", 4) == 0) {
            record = 12 + 16 * (u64) i;
        }
    }
    u64 offset = read_u32(file + record + 8);
    u64 length = read_u32(file + record + 12);
    CHECK(record > 0 && offset > 0 && length > 1000);

    // Sem a tabela (a tag trocada): a face vale para texto, e a composição dá erro.
    memcpy(file + record, "MATX", 4);
    Font_LoadResult loaded = font_face_load(arena, bytes, S8("sem MATH"));
    CHECK(loaded.face != nullptr);
    if (loaded.face != nullptr) {
        CHECK(!font_math_present(loaded.face));
        CHECK_NEAR(font_math_constant(loaded.face, FONT_MATH_AXIS_HEIGHT, 1.0f), 0, 0);
        CHECK_EQ_INT(font_math_construction(arena, loaded.face, 3, true, 1.0f).variant_count, 0);
        Math_Layout layout = math_layout(arena, loaded.face, S8("x^2"), false);
        CHECK_STR8(layout.error, S8("a fonte não tem a tabela MATH"));
        CHECK(layout.glyph_count == 0 && layout.width == 0.0f);
    }

    // Tabela truncada (o tamanho declarado no diretório) e corrompida byte a byte: nada lê fora
    // (o ASan acusaria), e a composição termina com números finitos.
    static const u32 lengths[] = {0, 4, 10, 64, 220, 1000};
    u64 seed = 0x9E3779B97F4A7C15ull;
    u32 composed = 0;
    for (u32 round = 0; round < ARRAY_COUNT(lengths) + 300; round++) {
        memcpy(file, math_font_file, sizeof(math_font_file));
        if (round < ARRAY_COUNT(lengths)) {
            file[record + 12] = (u8) (lengths[round] >> 24u);
            file[record + 13] = (u8) (lengths[round] >> 16u);
            file[record + 14] = (u8) (lengths[round] >> 8u);
            file[record + 15] = (u8) lengths[round];
        } else {
            // As subtabelas pequenas (cabeçalhos, constantes, coverages, montagens) concentram as
            // estruturas: metade das mutações cai nos primeiros 2 KiB da tabela.
            u32 changes = 1 + (u32) ((seed = hash_u64(seed + 1)) % 12);
            for (u32 c = 0; c < changes; c++) {
                seed = hash_u64(seed + 1);
                u64 span = (seed & 1u) != 0 ? MIN(length, 2048u) : length;
                u64 at = offset + (seed >> 8u) % span;
                file[at] = (seed >> 40u) % 3 == 0 ? (u8) (seed >> 48u) : (u8) (file[at] ^ 0xFFu);
            }
        }
        TempArena temp = temp_begin(arena);
        Font_LoadResult result = font_face_load(arena, bytes, S8("mutante"));
        if (result.face != nullptr && font_math_present(result.face)) {
            composed++;
            for (u32 i = 0; i < ARRAY_COUNT(FORMULAS); i++) {
                Math_Layout layout =
                    math_layout(arena, result.face, str8_cstr(FORMULAS[i].latex), (i & 1u) != 0);
                CHECK(isfinite(layout.width) && isfinite(layout.height) && isfinite(layout.depth));
            }
        }
        temp_end(temp);
    }
    CHECK(composed > 200); // a maioria das mutações ainda tem a tabela e é exercitada
    arena_destroy(arena);
}

TEST(test_parse_errors)
{
    static const struct {
        const char *latex;
        const char *message;
        u32 offset;
    } cases[] = {
        {"\\frac{1}{2", "falta a '}' que fecha esta '{'", 8},
        {"x^2^3", "expoente duplo: use chaves, como em x^{a^b}", 3},
        {"x_1_2", "índice duplo: use chaves, como em x^{a^b}", 3},
        {"a + \\foo", "comando desconhecido: \\foo", 4},
        {"\\left( x", "\\left sem o \\right correspondente", 0},
        {"x \\right)", "\\right sem o \\left correspondente", 2},
        {"x \\middle|", "\\middle fora de \\left...\\right", 2},
        {"a & b", "'&' fora de um ambiente (matrix, cases, aligned...)", 2},
        {"a \\\\ b", "\\\\ fora de um ambiente (use aligned ou gathered)", 2},
        {"\\begin{pmatrix} a & b", "falta \\end{pmatrix}", 0},
        {"\\begin{pmatrix} a \\end{bmatrix}", "\\end{bmatrix} fecha \\begin{pmatrix}", 18},
        {"\\begin{tabular}", "ambiente desconhecido: tabular", 0},
        {"\\begin pmatrix", "\\begin precisa do nome do ambiente entre chaves", 0},
        {"a }", "'}' sem a '{' correspondente", 2},
        {"\\end{matrix}", "\\end sem o \\begin correspondente", 0},
        {"\\frac{1}", "falta o argumento de \\frac", 0},
        {"x^", "falta o índice depois de '^'", 1},
        {"x_}", "falta o índice depois de '_'", 1},
        {"\\sqrt[3{x}", "falta a ']' que fecha o índice da raiz", 5},
        {"\\left< x \\right", "delimitador inválido depois de \\right", 15},
        {"\\left\\alpha x \\right)", "delimitador inválido depois de \\left", 5},
        {"\\not\\alpha",
         "\\not só funciona com relações conhecidas (=, \\in, \\equiv, \\subset...)", 0},
        {"\\text{a $b$}", "fórmula dentro de \\text não é suportada", 8},
        {"\\text{a \\textbf{b}}", "\\textbf não é suportado dentro de \\text", 8},
        {"\\text{a \\é}", "\\é não é suportado dentro de \\text", 8},
        {"\\text{a \\", "\\ não é suportado dentro de \\text", 8},
        {"\\text{a", "falta a '}' que fecha esta '{'", 5},
        {"\\text x", "\\text precisa do texto entre chaves", 6},
        {"x + \\", "barra invertida sozinha no fim da fórmula", 4},
        {"a # b", "o caractere '#' não é permitido numa fórmula", 2},
        {"\\limits", "\\limits só vale logo depois de um operador", 0},
        {"x\\nolimits", "\\nolimits só vale logo depois de um operador", 1},
        {"\\begin{matrix} a \\\\[abc] b \\end{matrix}",
         "espaçamento inválido depois de \\\\ (use, por exemplo, \\\\[4pt])", 19},
        {"\\frac{a}{\\sqrt{", "falta a '}' que fecha esta '{'", 14},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Math_Layout layout = math_layout(test_arena, test_math, str8_cstr(cases[i].latex), true);
        if (!str8_equal(layout.error, str8_cstr(cases[i].message)) ||
            layout.error_offset != cases[i].offset) {
            fprintf(stderr, "  \"%s\": \"%.*s\" em %u\n", cases[i].latex, (int) layout.error.len,
                    (const char *) layout.error.data, layout.error_offset);
        }
        CHECK_STR8(layout.error, str8_cstr(cases[i].message));
        CHECK_EQ_INT(layout.error_offset, cases[i].offset);
        CHECK(layout.glyph_count == 0 && layout.rect_count == 0 && layout.width == 0.0f);
    }

    // Limites: profundidade, tamanho do texto e células.
    char deep[128] = {0};
    for (u32 i = 0; i < 50; i++) {
        deep[i] = '{';
        deep[99 - i] = '}';
    }
    Math_Layout layout = math_layout(test_arena, test_math, str8_cstr(deep), true);
    CHECK_STR8(layout.error, S8("fórmula aninhada demais (mais de 40 níveis)"));
    Str8List chain = {0};
    for (u32 i = 0; i < 100; i++) {
        str8_list_push(test_arena, &chain, S8("\\sqrt"));
    }
    str8_list_push(test_arena, &chain, S8("x"));
    layout = math_layout(test_arena, test_math, str8_list_join(test_arena, &chain, S8("")), true);
    CHECK_STR8(layout.error, S8("fórmula aninhada demais (mais de 40 níveis)"));
    u8 *long_text = PUSH_ARRAY(test_arena, u8, MATH_MAX_INPUT + 1);
    memset(long_text, 'x', MATH_MAX_INPUT + 1);
    layout = math_layout(test_arena, test_math, str8(long_text, MATH_MAX_INPUT + 1), true);
    CHECK_STR8(layout.error, S8("fórmula longa demais (mais de 16384 bytes)"));
    layout = math_layout(test_arena, test_math, str8(long_text, MATH_MAX_INPUT), false);
    CHECK(layout.error.len == 0 && layout.glyph_count == MATH_MAX_INPUT);
    Str8List cells = {0};
    str8_list_push(test_arena, &cells, S8("\\begin{matrix}"));
    for (u32 i = 0; i < 5000; i++) {
        str8_list_push(test_arena, &cells, S8("&"));
    }
    str8_list_push(test_arena, &cells, S8("\\end{matrix}"));
    layout = math_layout(test_arena, test_math, str8_list_join(test_arena, &cells, S8("")), true);
    CHECK_STR8(layout.error, S8("matriz grande demais (mais de 4096 células)"));
    // Um nome de comando enorme corta a mensagem, nunca no meio de um caractere: com qualquer
    // tamanho, o corte cai antes ou depois do "ã" de "não", e a mensagem fica em UTF-8.
    for (u32 name = 180; name < 196; name++) {
        Str8List text = {0};
        str8_list_push(test_arena, &text, S8("\\text{\\"));
        for (u32 i = 0; i < name; i++) {
            str8_list_push(test_arena, &text, S8("h"));
        }
        str8_list_push(test_arena, &text, S8("}"));
        layout =
            math_layout(test_arena, test_math, str8_list_join(test_arena, &text, S8("")), true);
        CHECK(layout.error.len > 0 && utf8_is_valid(layout.error));
    }

    // A saída também tem teto: cada \middle estica até a altura da matriz inteira (uma montagem
    // de até 1024 peças); 16 KiB disso davam 1,5 milhão de glifos. O erro aponta o delimitador
    // em que a fórmula passa do teto.
    Str8List tall = {0};
    str8_list_push(test_arena, &tall, S8("\\left(\\begin{matrix}"));
    for (u32 i = 0; i < 1500; i++) {
        str8_list_push(test_arena, &tall, S8("a\\\\"));
    }
    str8_list_push(test_arena, &tall, S8("a\\end{matrix}"));
    for (u32 i = 0; i < 1479; i++) {
        str8_list_push(test_arena, &tall, S8("\\middle|"));
    }
    str8_list_push(test_arena, &tall, S8("\\right)"));
    Str8 tall_text = str8_list_join(test_arena, &tall, S8(""));
    CHECK(tall_text.len <= MATH_MAX_INPUT);
    layout = math_layout(test_arena, test_math, tall_text, true);
    CHECK_STR8(layout.error,
               S8("fórmula grande demais para desenhar (mais de 65536 glifos e traços)"));
    CHECK(layout.glyph_count == 0 && layout.rect_count == 0);
    Str8 at = str8_skip(tall_text, layout.error_offset);
    CHECK(str8_starts_with(at, S8("\\middle|")) || str8_starts_with(at, S8("\\left(")));
    // Uma matriz alta com poucos \middle continua cabendo.
    Str8List few = {0};
    str8_list_push(test_arena, &few, S8("\\left(\\begin{matrix}"));
    for (u32 i = 0; i < 1500; i++) {
        str8_list_push(test_arena, &few, S8("a\\\\"));
    }
    str8_list_push(test_arena, &few, S8("a\\end{matrix}\\middle|\\right)"));
    layout = math_layout(test_arena, test_math, str8_list_join(test_arena, &few, S8("")), true);
    CHECK(layout.error.len == 0 && layout.glyph_count > 1500 &&
          layout.glyph_count < MATH_MAX_ITEMS);
}

TEST(test_parse_accepts)
{
    static const char *const accepted[] = {
        "",
        "   % só um comentário",
        "{}",
        "^2",
        "x^{}_{}",
        "\\frac{}{}",
        "\\sqrt{}",
        "\\frac12 + \\sqrt2 + x^\\alpha + x^\\frac12",
        "\\left. \\frac{a}{b} \\right|_{x=0}",
        "\\left( x \\middle\\| y \\middle/ z \\right\\rangle",
        "\\left\\lfloor x \\right\\rceil \\left\\lvert y \\right\\rVert",
        "\\left\\uparrow z \\right\\Downarrow \\left\\langle z \\right\\rgroup",
        "\\begin{matrix}\\end{matrix}",
        "\\begin{pmatrix} 1 & 2 \\\\ 3 \\\\ \\end{pmatrix}",
        "\\begin{aligned} a &= b \\\\[4pt] &= c \\\\[-0.5em] &= d \\end{aligned}",
        "\\begin{gathered} a \\\\ b \\end{gathered}",
        "\\begin{Bmatrix} a \\end{Bmatrix} \\begin{Vmatrix} a \\end{Vmatrix}",
        "\\sum\\limits_{i} \\int\\nolimits_0^1 \\lim\\limits_{x} \\operatorname*{arg\\,max}_x f",
        "\\mathop{\\mathrm{op}}_a^b \\mathbin{\\star} \\mathrel{\\sim} \\mathopen{[}",
        "\\mathclose{]} \\mathpunct{;} \\mathinner{\\ldots} \\mathord{+}",
        "\\displaystyle \\frac{a}{b} \\textstyle \\frac{a}{b}",
        "\\scriptstyle x \\scriptscriptstyle y",
        "x\\,y\\:z\\;w\\!v\\quad u\\qquad t\\ s~r\\enspace q",
        "f'(x) + f''(x) + f'''(x) + f''''(x) + f'''''(x) + {}'",
        "\\text{um {texto} com \\{chaves\\}, \\% e~espaço}",
        "\\overset{!}{=} \\underset{x}{\\lim} \\stackrel{\\text{def}}{\\iff}",
        "\\not= \\not< \\not\\in \\not\\equiv \\not\\exists",
        "\\binom{n}{k} \\dbinom{n}{k} \\tbinom{n}{k} \\dfrac{1}{2} \\tfrac{1}{2} \\cfrac{1}{2}",
        "a \\bmod b \\pmod{n} \\mdc(a, b) \\sen x \\tg x \\cossec x",
        "α ≤ β → ∑ ∫ ℝ ∞ é",
        "\\widetilde{xyz} \\widehat{xyz} \\widecheck{x} \\overleftarrow{AB}",
        "\\overleftrightarrow{AB} \\underline{x} \\overline{\\overline{x}}",
        "\\Big\\{ \\bigl( \\bigr) \\Bigm| \\biggl[ \\Biggr] \\big.",
        "x \\% \\# \\& \\$ \\_ \\{ \\}",
    };
    for (u32 i = 0; i < ARRAY_COUNT(accepted); i++) {
        CHECK(layout_of(accepted[i], (i & 1u) != 0).error.len == 0);
    }
}

TEST(test_alphabets)
{
    static const struct {
        const char *latex;
        u32 codepoint;
    } cases[] = {
        {"x", 0x1D465},
        {"h", 0x210E},
        {"A", 0x1D434},
        {"1", '1'},
        {"\\alpha", 0x1D6FC},
        {"\\Gamma", 0x393},
        {"\\epsilon", 0x1D716},
        {"\\varphi", 0x1D711},
        {"\\partial", 0x2202},
        {"\\mathrm{x}", 'x'},
        {"\\mathrm{\\alpha}", 0x3B1},
        {"\\mathit{\\Gamma}", 0x1D6E4},
        {"\\mathbf{x}", 0x1D431},
        {"\\mathbf{7}", 0x1D7D5},
        {"\\mathbf{\\Omega}", 0x1D6C0},
        {"\\boldsymbol{\\alpha}", 0x1D736},
        {"\\boldsymbol{x}", 0x1D499},
        {"\\mathsf{T}", 0x1D5B3},
        {"\\mathtt{x}", 0x1D6A1},
        {"\\mathcal{L}", 0x2112},
        {"\\mathcal{A}", 0x1D49C},
        {"\\mathscr{e}", 0x212F},
        {"\\mathbb{R}", 0x211D},
        {"\\mathbb{Z}", 0x2124},
        {"\\mathbb{1}", 0x1D7D9},
        {"\\mathbb{k}", 0x1D55C},
        {"\\mathfrak{g}", 0x1D524},
        {"\\mathfrak{R}", 0x211C},
        {"-", 0x2212},
        {"*", 0x2217},
        {"'", 0x2032},
        {"\\vec{i}", 0x1D6A4},
        {"\\not\\subset", 0x2284},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Math_Layout layout = layout_of(cases[i].latex, false);
        CHECK(gid(cases[i].codepoint) != 0);
        if (find_glyph(&layout, gid(cases[i].codepoint), 0) == nullptr) {
            fprintf(stderr, "  \"%s\" não tem U+%04X\n", cases[i].latex, cases[i].codepoint);
        }
        CHECK(find_glyph(&layout, gid(cases[i].codepoint), 0) != nullptr);
    }
}

TEST(test_char_and_scripts)
{
    // 𝑥: avanço 559, correção itálica 10, tinta de -10 a 479.
    Math_Layout x = layout_of("x", false);
    CHECK_EQ_INT(x.glyph_count, 1);
    CHECK_EQ_INT(x.glyphs[0].glyph, gid(0x1D465));
    CHECK(x.glyphs[0].x == 0.0f && x.glyphs[0].y == 0.0f && x.glyphs[0].size == 1.0f);
    CHECK(x.glyphs[0].clip_from == x.glyphs[0].clip_to);
    CHECK_NEAR(x.width, 0.569f, TOL);
    CHECK_NEAR(x.height, 0.479f, TOL);
    CHECK_NEAR(x.depth, 0.010f, TOL);

    // x^2: núcleo de um caractere (sem quedas), expoente a SuperscriptShiftUp depois da correção
    // itálica, no tamanho dos índices (70 %); depois dele, SpaceAfterScript.
    Math_Layout sup = layout_of("x^2", false);
    const Math_Glyph *two = find_glyph(&sup, gid('2'), 0);
    CHECK(two != nullptr);
    if (two != nullptr) {
        CHECK_NEAR(two->x, 0.569f, TOL);
        CHECK_NEAR(two->y, -0.360f, TOL);
        CHECK_NEAR(two->size, 0.7f, TOL);
    }
    CHECK_NEAR(sup.width, 0.569f + 0.495f * 0.7f + 0.040f, TOL);
    CHECK_NEAR(sup.height, 0.360f + 0.644f * 0.7f, TOL);

    // Comprimido (dentro da raiz): SuperscriptShiftUpCramped.
    Math_Layout cramped = layout_of("\\sqrt{x^2}", false);
    two = find_glyph(&cramped, gid('2'), 0);
    CHECK(two != nullptr && fabsf(two->y + 0.252f) < TOL);

    // x_2: o índice a SubscriptShiftDown, sem a correção itálica.
    Math_Layout sub = layout_of("x_2", false);
    two = find_glyph(&sub, gid('2'), 0);
    CHECK(two != nullptr && fabsf(two->x - 0.559f) < TOL && fabsf(two->y - 0.210f) < TOL);

    // x_2^2: a folga entre os dois (0,1192) é menor que SubSuperscriptGapMin (0,15): o índice
    // desce 0,0308; o fundo do expoente fica abaixo de SuperscriptBottomMaxWithSubscript (0,38),
    // então os dois sobem 0,02.
    Math_Layout both = layout_of("x_2^2", false);
    const Math_Glyph *upper = find_glyph(&both, gid('2'), 0);
    const Math_Glyph *lower = find_glyph(&both, gid('2'), 1);
    CHECK(upper != nullptr && lower != nullptr);
    if (upper != nullptr && lower != nullptr) {
        CHECK_NEAR(upper->y, -0.380f, TOL);
        CHECK_NEAR(lower->y, 0.2208f, TOL);
        CHECK_NEAR(upper->x, 0.569f, TOL);
        CHECK_NEAR(lower->x, 0.559f, TOL);
    }

    // Kern de canto: o índice de 𝑃 entra 0,219 sob a barriga dele.
    Math_Layout p = layout_of("P_2", false);
    two = find_glyph(&p, gid('2'), 0);
    CHECK(two != nullptr && fabsf(two->x - (0.569f - 0.219f)) < TOL);

    // Núcleo que não é caractere: o expoente sobe até a altura menos SuperscriptBaselineDropMax.
    Math_Layout group = layout_of("{(x)}^2", false);
    two = find_glyph(&group, gid('2'), 0);
    CHECK(two != nullptr && fabsf(two->y + (0.736f - 0.230f)) < TOL);
}

TEST(test_spacing)
{
    // a + b: binário com espaço médio (4 mu); a = b: relação com espaço grosso (5 mu).
    Math_Layout plus = layout_of("a+b", false);
    CHECK_NEAR(plus.glyphs[1].x, 0.555f + 4.0f / 18.0f, TOL);
    CHECK_NEAR(plus.glyphs[2].x, 0.555f + 0.720f + 8.0f / 18.0f, TOL);
    CHECK_NEAR(plus.width, 0.555f + 0.720f + 8.0f / 18.0f + 0.518f + 0.005f, TOL);
    Math_Layout equal = layout_of("a=b", true);
    CHECK_NEAR(equal.glyphs[2].x, 0.555f + 0.720f + 10.0f / 18.0f, TOL);
    // Menos no começo, depois de relação ou de abre-parêntese: vira Ord (sem espaço).
    Math_Layout unary = layout_of("-a", false);
    CHECK_NEAR(unary.glyphs[1].x, 0.720f, TOL);
    Math_Layout after_rel = layout_of("a=-b", false);
    CHECK_NEAR(after_rel.glyphs[3].x - after_rel.glyphs[2].x, 0.720f, TOL);
    Math_Layout trailing = layout_of("a+", false); // binário no fim também vira Ord
    CHECK_NEAR(trailing.glyphs[1].x, 0.555f, TOL);
    // Pontuação: espaço fino depois da vírgula; {,} é a vírgula decimal (sem espaço).
    Math_Layout comma = layout_of("a,b", false);
    CHECK_NEAR(comma.glyphs[2].x, 0.555f + 0.245f + 3.0f / 18.0f, TOL);
    Math_Layout decimal = layout_of("3{,}14", false);
    CHECK_NEAR(decimal.glyphs[2].x, advance('3', 1.0f) + 0.245f, TOL);
    // Nos índices não há espaço médio nem grosso; o fino entre Op e Ord continua.
    Math_Layout script = layout_of("x^{a+b}", false);
    CHECK_NEAR(script.glyphs[2].x - script.glyphs[1].x, 0.555f * 0.7f, TOL);
    Math_Layout op = layout_of("\\sin x", false);
    CHECK_NEAR(op.glyphs[3].x, font_measure(test_math, 1.0f, S8("sin")) + 3.0f / 18.0f, TOL);
    // Espaços explícitos somam-se aos da tabela.
    Math_Layout quad = layout_of("a\\quad b", false);
    CHECK_NEAR(quad.glyphs[1].x, 0.555f + 1.0f, TOL);
    Math_Layout negative = layout_of("a\\!b", false);
    CHECK_NEAR(negative.glyphs[1].x, 0.555f - 3.0f / 18.0f, TOL);
    // Na coluna da direita do aligned, o "=" ganha o espaço de relação (o {} do amsmath).
    Math_Layout aligned = layout_of("\\begin{aligned} a &= b \\end{aligned}", true);
    const Math_Glyph *eq = find_glyph(&aligned, gid('='), 0);
    CHECK(eq != nullptr && fabsf(eq->x - (0.555f + 5.0f / 18.0f)) < TOL);
}

TEST(test_fractions_and_radicals)
{
    // \frac{1}{2} em exibição: numerador e denominador a 0,640 (as folgas mínimas não pesam),
    // barra de 0,068 centrada no eixo (0,258), \nulldelimiterspace de 0,12 dos dois lados.
    Math_Layout display = layout_of("\\frac{1}{2}", true);
    CHECK_EQ_INT(display.glyph_count, 2);
    CHECK_EQ_INT(display.rect_count, 1);
    CHECK_NEAR(display.glyphs[0].x, 0.12f, TOL);
    CHECK_NEAR(display.glyphs[0].y, -0.640f, TOL);
    CHECK_NEAR(display.glyphs[1].y, 0.640f, TOL);
    CHECK_NEAR(display.rects[0].x, 0.12f, TOL);
    CHECK_NEAR(display.rects[0].y, -(0.258f + 0.034f), TOL);
    CHECK_NEAR(display.rects[0].width, 0.495f, TOL);
    CHECK_NEAR(display.rects[0].height, 0.068f, TOL);
    CHECK_NEAR(display.width, 0.495f + 0.24f, TOL);
    CHECK_NEAR(display.height, 0.640f + 0.639f, TOL);
    CHECK_NEAR(display.depth, 0.640f, TOL);
    // Em linha: os dois no estilo dos índices, a 0,585.
    Math_Layout inline_frac = layout_of("\\frac{1}{2}", false);
    CHECK_NEAR(inline_frac.glyphs[0].size, 0.7f, TOL);
    CHECK_NEAR(inline_frac.glyphs[0].y, -0.585f, TOL);
    CHECK_NEAR(inline_frac.glyphs[1].y, 0.585f, TOL);
    // \dfrac em linha é como em exibição; \tfrac em exibição, como em linha.
    Math_Layout dfrac = layout_of("\\dfrac{1}{2}", false);
    CHECK_NEAR(dfrac.glyphs[0].y, -0.640f, TOL);
    Math_Layout tfrac = layout_of("\\tfrac{1}{2}", true);
    CHECK_NEAR(tfrac.glyphs[0].y, -0.585f, TOL);
    // \binom: sem barra, com parênteses de 2,39 em (a variante de 2,625) em exibição.
    Math_Layout binom = layout_of("\\binom{n}{k}", true);
    CHECK_EQ_INT(binom.rect_count, 0);
    CHECK(find_glyph(&binom, 503, 0) != nullptr);

    // \sqrt{x}: o sinal cobre x + RadicalVerticalGap + o traço; a sobra se divide.
    Math_Layout root = layout_of("\\sqrt{x}", false);
    CHECK_EQ_INT(root.rect_count, 1);
    CHECK_EQ_INT(root.glyphs[1].glyph, gid(0x221A));
    f32 sign_width = advance(0x221A, 1.0f);
    CHECK_NEAR(root.rects[0].x, sign_width, TOL);
    CHECK_NEAR(root.rects[0].height, 0.068f, TOL);
    CHECK_NEAR(root.rects[0].width, 0.569f, TOL);
    f32 excess = (0.922f + 0.265f) - (0.479f + 0.010f + 0.085f + 0.068f);
    f32 rule_top = 0.479f + 0.085f + excess / 2.0f + 0.068f;
    CHECK_NEAR(root.rects[0].y, -rule_top, TOL);
    CHECK_NEAR(root.glyphs[1].y, -(rule_top - 0.922f), TOL); // topo do sinal no topo do traço
    CHECK_NEAR(root.height, rule_top + 0.078f, TOL);
    CHECK_NEAR(root.width, sign_width + 0.569f, TOL);
    // Com índice: o 3 no estilo SS (55 %), depois de RadicalKernBeforeDegree.
    Math_Layout cube = layout_of("\\sqrt[3]{x}", false);
    const Math_Glyph *three = find_glyph(&cube, gid('3'), 0);
    CHECK(three != nullptr && fabsf(three->x - 0.065f) < TOL && fabsf(three->size - 0.55f) < TOL);
}

TEST(test_delimiters_and_limits)
{
    // \left( x \right): o conteúdo pede 0,483 (regra 19) e o parêntese normal já cobre, centrado
    // no eixo: a tinta vai de -0,196 a 0,736, o meio está 0,012 acima do eixo.
    Math_Layout small = layout_of("\\left(x\\right)", false);
    CHECK_EQ_INT(small.glyphs[1].glyph, gid('('));
    CHECK_NEAR(small.glyphs[1].y, 0.012f, TOL);
    CHECK_NEAR(small.glyphs[0].x, advance('(', 1.0f), TOL);
    // Em volta de uma fração em exibição: 1,64 em → a variante de 1,667.
    Math_Layout frac = layout_of("\\left(\\frac{a}{b}\\right)", true);
    CHECK(find_glyph(&frac, 499, 0) != nullptr);
    // \big a \Bigg: 1,2 a 3 em × 0,901.
    static const char *const bigs[] = {"\\big(", "\\Big(", "\\bigg(", "\\Bigg("};
    static const u32 variants[] = {497, 499, 502, 504};
    for (u32 i = 0; i < 4; i++) {
        Math_Layout big = layout_of(bigs[i], false);
        CHECK_EQ_INT(big.glyphs[0].glyph, variants[i]);
    }
    // Maior que a maior variante: montagem por peças, recortadas sem buraco nem sobreposição.
    Math_Layout tall = layout_of(
        "\\left(\\begin{matrix}a\\\\b\\\\c\\\\d\\\\e\\\\f\\\\g\\\\h\\end{matrix}\\right.", true);
    u32 parts = 0;
    const Math_Glyph *previous = nullptr;
    for (u32 i = 0; i < tall.glyph_count; i++) {
        const Math_Glyph *glyph = &tall.glyphs[i];
        if (!glyph->clip_vertical) {
            continue;
        }
        CHECK(glyph->glyph == gid(0x239B) || glyph->glyph == gid(0x239C) ||
              glyph->glyph == gid(0x239D)); // as peças ⎛ ⎜ ⎝
        CHECK(glyph->clip_from < glyph->clip_to);
        if (previous != nullptr) {
            CHECK_NEAR(glyph->clip_to, previous->clip_from, 1e-6f); // de baixo para cima
        }
        previous = glyph;
        parts++;
    }
    CHECK(parts >= 5);
    CHECK(tall.height + tall.depth > 8.6f);

    // Somatório em exibição: a variante grande (1326 < DisplayOperatorMinHeight: a maior) e os
    // limites centrados acima e abaixo; em linha, o ∑ normal e os índices ao lado.
    Math_Layout sum = layout_of("\\sum_{i=1}^{n}", true);
    const Math_Glyph *sigma = find_glyph(&sum, 778, 0);
    const Math_Glyph *n = find_glyph(&sum, gid(0x1D45B), 0);
    CHECK(sigma != nullptr && n != nullptr);
    if (sigma != nullptr && n != nullptr) {
        f32 sigma_center = sigma->x + font_glyph_advance(test_math, 778, 1.0f) / 2.0f;
        CHECK_NEAR(n->x + font_glyph_advance(test_math, n->glyph, 0.7f) / 2.0f, sigma_center, TOL);
        CHECK(n->y < sigma->y - font_glyph_box(test_math, 778, 1.0f).y_max);
    }
    Math_Layout sum_inline = layout_of("\\sum_{i=1}^{n}", false);
    sigma = find_glyph(&sum_inline, gid(0x2211), 0);
    n = find_glyph(&sum_inline, gid(0x1D45B), 0);
    CHECK(sigma != nullptr && n != nullptr && n->x >= advance(0x2211, 1.0f));
    // Integral em exibição: índices ao lado; o de baixo recua pela correção itálica.
    Font_MathConstruction integral =
        font_math_construction(test_arena, test_math, gid(0x222B), true, 1.0f);
    u32 large = integral.variants[1].glyph;
    Math_Layout area = layout_of("\\int_0^1", true);
    const Math_Glyph *one = find_glyph(&area, gid('1'), 0);
    const Math_Glyph *zero = find_glyph(&area, gid('0'), 0);
    f32 width = font_glyph_advance(test_math, large, 1.0f);
    f32 italic = font_math_italic_correction(test_math, large, 1.0f);
    CHECK(find_glyph(&area, large, 0) != nullptr && one != nullptr && zero != nullptr);
    CHECK(one != nullptr && fabsf(one->x - width) < TOL);
    CHECK(zero != nullptr && fabsf(zero->x - (width - italic)) < TOL);
    // \lim com limite embaixo só em exibição.
    Math_Layout lim = layout_of("\\lim_{x}", true);
    CHECK(lim.glyphs[3].y > 0.6f && lim.glyphs[3].x < lim.width);
}

TEST(test_arrays)
{
    // 2 × 2 em linha: linhas com o \strut (0,84 acima e 0,36 abaixo), a grade centrada no eixo,
    // colunas centradas e separadas por 1 em.
    Math_Layout matrix = layout_of("\\begin{matrix} a & b \\\\ c & d \\end{matrix}", false);
    CHECK_EQ_INT(matrix.glyph_count, 4);
    CHECK_NEAR(matrix.height, 0.258f + 1.2f, TOL);
    CHECK_NEAR(matrix.depth, 1.2f - 0.258f, TOL);
    CHECK_NEAR(matrix.glyphs[0].y, -(0.258f + 1.2f - 0.84f), TOL);
    CHECK_NEAR(matrix.glyphs[2].y, -(0.258f + 1.2f - 0.84f - 1.2f), TOL);
    f32 c_width =
        advance(0x1D450, 1.0f) + font_math_italic_correction(test_math, gid(0x1D450), 1.0f);
    f32 column = MAX(0.555f, c_width);
    CHECK_NEAR(matrix.glyphs[0].x, (column - 0.555f) / 2.0f, TOL);
    CHECK(matrix.glyphs[1].x >= column + 1.0f);
    // pmatrix: os parênteses em volta; cases: só a chave à esquerda e as colunas à esquerda.
    // (uma linha só tem 1,2 em com o \strut: pede a primeira variante maior dos parênteses).
    Math_Layout paren = layout_of("\\begin{pmatrix} a \\end{pmatrix}", false);
    CHECK_EQ_INT(paren.glyph_count, 3);
    CHECK(find_glyph(&paren, 497, 0) != nullptr);
    Math_Layout cases = layout_of("\\begin{cases} a & b \\\\ cc & d \\end{cases}", false);
    CHECK(find_glyph(&cases, gid('}'), 0) == nullptr);
    const Math_Glyph *a = find_glyph(&cases, gid(0x1D44E), 0);
    const Math_Glyph *c = find_glyph(&cases, gid(0x1D450), 0);
    CHECK(a != nullptr && c != nullptr && a->x == c->x);
    // aligned: linhas a 1,2 + \jot (0,3) e \\[4pt] (0,4) a mais.
    Math_Layout aligned = layout_of("\\begin{aligned} a \\\\[4pt] b \\\\ c \\end{aligned}", true);
    CHECK_NEAR(aligned.glyphs[1].y - aligned.glyphs[0].y, 1.2f + 0.3f + 0.4f, TOL);
    CHECK_NEAR(aligned.glyphs[2].y - aligned.glyphs[1].y, 1.2f + 0.3f, TOL);
}

TEST(test_accents_and_text)
{
    // \hat{x}: o ponto de acento do circunflexo (-0,230) sobre o do 𝑥 (0,345); x é mais baixo que
    // AccentBaseHeight, então o acento fica na altura da fonte.
    Math_Layout hat = layout_of("\\hat{x}", false);
    const Math_Glyph *accent = find_glyph(&hat, gid(0x302), 0);
    CHECK(accent != nullptr && fabsf(accent->x - (0.345f + 0.230f)) < TOL && accent->y == 0.0f);
    CHECK_NEAR(hat.width, 0.569f, TOL);
    // Sobre uma maiúscula, sobe o que ela passa de AccentBaseHeight (0,480).
    Math_Layout tall = layout_of("\\hat{A}", false);
    accent = find_glyph(&tall, gid(0x302), 0);
    CHECK(accent != nullptr && fabsf(accent->y + (0.661f - 0.480f)) < TOL);
    // \overline: traço de OverbarRuleThickness a OverbarVerticalGap da base.
    Math_Layout bar = layout_of("\\overline{x}", false);
    CHECK_EQ_INT(bar.rect_count, 1);
    CHECK_NEAR(bar.rects[0].y, -(0.479f + 0.175f + 0.068f), TOL);
    CHECK_NEAR(bar.height, 0.479f + 0.175f + 0.068f + 0.068f, TOL);
    // \text: o texto reto com os espaços, no tamanho do estilo.
    Math_Layout text = layout_of("\\text{a b}", false);
    CHECK_EQ_INT(text.glyph_count, 3);
    CHECK_EQ_INT(text.glyphs[0].glyph, gid('a'));
    CHECK_NEAR(text.width, font_measure(test_math, 1.0f, S8("a b")), TOL);
    Math_Layout small = layout_of("x^{\\text{a}}", false);
    CHECK_NEAR(small.glyphs[1].size, 0.7f, TOL);
}

TEST(test_determinism)
{
    for (u32 i = 0; i < ARRAY_COUNT(FORMULAS); i++) {
        Math_Layout a = layout_of(FORMULAS[i].latex, FORMULAS[i].display);
        Math_Layout b = layout_of(FORMULAS[i].latex, FORMULAS[i].display);
        CHECK(a.error.len == 0);
        CHECK(a.glyph_count == b.glyph_count && a.rect_count == b.rect_count);
        CHECK(a.glyph_count == 0 ||
              memcmp(a.glyphs, b.glyphs, sizeof(Math_Glyph) * a.glyph_count) == 0);
        CHECK(a.rect_count == 0 || memcmp(a.rects, b.rects, sizeof(Math_Rect) * a.rect_count) == 0);
        CHECK(a.width == b.width && a.height == b.height && a.depth == b.depth);
        // Tudo dentro da caixa, com folga para as tintas que passam do avanço (itálicos).
        for (u32 g = 0; g < a.glyph_count; g++) {
            CHECK(a.glyphs[g].x >= -0.5f && a.glyphs[g].x <= a.width + 0.5f);
            CHECK(a.glyphs[g].y >= -a.height - 0.5f && a.glyphs[g].y <= a.depth + 0.5f);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--folha") == 0) {
        int code = sheet_write(argv[2], FORMULAS, ARRAY_COUNT(FORMULAS));
        scratch_release_thread();
        return code;
    }
    test_arena = arena_create(MB(16));
    test_math = test_face(test_arena);
    RUN_TEST(test_math_table);
    RUN_TEST(test_math_table_absent_or_broken);
    RUN_TEST(test_parse_errors);
    RUN_TEST(test_parse_accepts);
    RUN_TEST(test_alphabets);
    RUN_TEST(test_char_and_scripts);
    RUN_TEST(test_spacing);
    RUN_TEST(test_fractions_and_radicals);
    RUN_TEST(test_delimiters_and_limits);
    RUN_TEST(test_arrays);
    RUN_TEST(test_accents_and_text);
    RUN_TEST(test_determinism);
    arena_destroy(test_arena);
    scratch_release_thread();
    return test_finish("math");
}
