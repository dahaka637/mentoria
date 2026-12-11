// fuzz_svg.inc — o alvo do fuzzer de desenhos (tests/fuzz_svg.c), também repassado pelo test_svg.c
// em cada arquivo do corpus mínimo versionado (tests/fuzz/svg/).
//
// Entrada: um byte de opções (bit 0: o tema escuro, com a inversão das cores; os bits 1 a 3: o
// lado da imagem, de 8 a 64 px) e o resto é o SVG. O desenho lido é desenhado na imagem: os
// sanitizers acusam leitura fora dos limites e comportamento indefinido, e o alvo confere que o
// erro vem com mensagem em UTF-8 e que o tamanho natural sai finito e dentro dos limites.

static const u8 fuzz_svg_font[] = {
#embed "../assets/fonts/Inter-Regular.ttf"
};

typedef struct Fuzz_Svg {
    Arena *arena;
    Svg_Fonts fonts;
} Fuzz_Svg;

static void fuzz_svg_init(Fuzz_Svg *f)
{
    *f = (Fuzz_Svg) {.arena = arena_create(MB(8))};
    Font_Face *face =
        font_face_load(f->arena, str8(fuzz_svg_font, sizeof(fuzz_svg_font)), S8("Inter")).face;
    ASSERT(face != nullptr);
    f->fonts = (Svg_Fonts) {face, face, face, face, face, face, face, face, face, face};
}

// O libFuzzer nunca libera (o processo sai); o teste que repassa o corpus, sim.
[[maybe_unused]] static void fuzz_svg_free(Fuzz_Svg *f) { arena_destroy(f->arena); }

static void fuzz_svg_input(Fuzz_Svg *f, const u8 *data, u64 size)
{
    if (size == 0) {
        return;
    }
    u32 options = data[0];
    bool dark = (options & 1u) != 0;
    i32 side = 8 * (1 + (i32) ((options >> 1u) & 7u));
    TempArena temp = temp_begin(f->arena);
    Svg_ParseResult parsed = svg_parse(temp.arena, str8(data + 1, size - 1));
    if (parsed.document == nullptr) {
        ASSERT(parsed.error.len > 0 && utf8_is_valid(parsed.error));
    } else {
        ASSERT(parsed.error.len == 0);
        V2 natural = svg_size(parsed.document, (f32) side);
        ASSERT(natural.x >= 1.0f && natural.x <= 100000.0f);
        ASSERT(natural.y >= 1.0f && natural.y <= 100000.0f);
        Svg_Variable variables[] = {{S8("texto"), 0xFF102030u}};
        Svg_Theme theme = {
            .current = 0xFF171B22u, .invert = dark, .variables = variables, .variable_count = 1};
        Bitmap image =
            svg_render(temp.arena, parsed.document, (f32) side, side, side, &f->fonts, &theme);
        ASSERT(image.pixels != nullptr && image.width == side && image.height == side);
    }
    temp_end(temp);
}
