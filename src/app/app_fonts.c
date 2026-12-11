// app_fonts.c — as fontes embutidas no executável e a carga delas: Inter 4.1 (Regular, Medium e
// SemiBold), Literata 36pt SemiBold 3.103 (títulos), os ícones do Font Awesome Free 7.3.1
// convertidos (sólidos e de contorno) e as da leitura das notas: Literata 3.103 de texto (Regular,
// Italic, SemiBold e SemiBold Italic), os itálicos da Inter, a JetBrains Mono 2.304 (código), e a
// de matemática (o STIX Two Math recortado). As de texto, recortadas por
// scripts/recortar_fontes.py. No fim da cadeia de reserva de todo texto, as de símbolos (Noto Sans
// Symbols 2 e Noto Sans Symbols, recortadas), a de emoji (Noto Color Emoji em COLRv1) e a do último
// recurso (Last Resort HE), por scripts/recortar_simbolos.py. Licenças em assets/fonts/; origem em
// docs/dependencias.md.

static const u8 APP_FONT_FILE_REGULAR[] = {
#embed "../../assets/fonts/Inter-Regular.ttf"
};
static const u8 APP_FONT_FILE_MEDIUM[] = {
#embed "../../assets/fonts/Inter-Medium.ttf"
};
static const u8 APP_FONT_FILE_SEMIBOLD[] = {
#embed "../../assets/fonts/Inter-SemiBold.ttf"
};
static const u8 APP_FONT_FILE_SERIF[] = {
#embed "../../assets/fonts/Literata36pt-SemiBold.ttf"
};
static const u8 APP_FONT_FILE_ICONS_SOLID[] = {
#embed "../../assets/fonts/ConcurseiroIcones-Solid.ttf"
};
static const u8 APP_FONT_FILE_ICONS_REGULAR[] = {
#embed "../../assets/fonts/ConcurseiroIcones-Regular.ttf"
};
static const u8 APP_FONT_FILE_ITALIC[] = {
#embed "../../assets/fonts/Inter-Italic.ttf"
};
static const u8 APP_FONT_FILE_SEMIBOLD_ITALIC[] = {
#embed "../../assets/fonts/Inter-SemiBoldItalic.ttf"
};
static const u8 APP_FONT_FILE_READ[] = {
#embed "../../assets/fonts/Literata-Regular.ttf"
};
static const u8 APP_FONT_FILE_READ_ITALIC[] = {
#embed "../../assets/fonts/Literata-Italic.ttf"
};
static const u8 APP_FONT_FILE_READ_SEMIBOLD[] = {
#embed "../../assets/fonts/Literata-SemiBold.ttf"
};
static const u8 APP_FONT_FILE_READ_SEMIBOLD_ITALIC[] = {
#embed "../../assets/fonts/Literata-SemiBoldItalic.ttf"
};
static const u8 APP_FONT_FILE_MONO[] = {
#embed "../../assets/fonts/JetBrainsMono-Regular.ttf"
};
static const u8 APP_FONT_FILE_MATH[] = {
#embed "../../assets/fonts/ConcurseiroMatematica.ttf"
};
static const u8 APP_FONT_FILE_EMOJI[] = {
#embed "../../assets/fonts/NotoColorEmoji-Regular.ttf"
};
static const u8 APP_FONT_FILE_SYMBOLS2[] = {
#embed "../../assets/fonts/NotoSansSymbols2-Regular.ttf"
};
static const u8 APP_FONT_FILE_SYMBOLS[] = {
#embed "../../assets/fonts/NotoSansSymbols-Regular.ttf"
};
static const u8 APP_FONT_FILE_LAST_RESORT[] = {
#embed "../../assets/fonts/LastResortHE-Regular.ttf"
};

typedef struct App_FontFile {
    Str8 name; // para as mensagens de erro
    Str8 data;
} App_FontFile;

// Uma face por campo de App_Fonts, na ordem dos campos.
#define APP_FONT_COUNT 18u

// Carrega as faces de `files` em `arena`; as faces apontam para os bytes de `files`, que
// precisam viver tanto quanto elas. Em falha, registra o motivo e devolve false.
static bool app_fonts_load(Arena *arena, const App_FontFile files[static APP_FONT_COUNT],
                           App_Fonts *fonts)
{
    const Font_Face **slots[APP_FONT_COUNT] = {
        &fonts->regular,       &fonts->medium,
        &fonts->semibold,      &fonts->serif,
        &fonts->icons_solid,   &fonts->icons_regular,
        &fonts->italic,        &fonts->semibold_italic,
        &fonts->read,          &fonts->read_italic,
        &fonts->read_semibold, &fonts->read_semibold_italic,
        &fonts->mono,          &fonts->math,
        &fonts->emoji,         &fonts->symbols2,
        &fonts->symbols,       &fonts->last_resort,
    };
    Font_Face *loaded[APP_FONT_COUNT];
    for (u32 i = 0; i < APP_FONT_COUNT; i++) {
        Font_LoadResult result = font_face_load(arena, files[i].data, files[i].name);
        if (result.face == nullptr) {
            LOG_ERROR("falha ao carregar a fonte %.*s: %.*s", (int) files[i].name.len,
                      (const char *) files[i].name.data, (int) result.error.len,
                      (const char *) result.error.data);
            return false;
        }
        loaded[i] = result.face;
        *slots[i] = result.face;
    }
    // A cadeia de reserva de cada face de texto (docs/arquitetura.md, "Documentos"): a leitura, os
    // títulos e o código caem primeiro na Inter do mesmo peso e inclinação; todas, depois, na de
    // matemática, nas de símbolos, na mono (os desenhos de caixa, os blocos e o U+FFFD), na de
    // emoji e no último recurso. O emoji por padrão e as sequências pulam direto para a de emoji
    // (font_glyph_at).
    const struct {
        const Font_Face *face;
        const Font_Face *inter; // nullptr nas da própria Inter
    } chains[] = {
        {fonts->regular, nullptr},
        {fonts->medium, nullptr},
        {fonts->semibold, nullptr},
        {fonts->italic, nullptr},
        {fonts->semibold_italic, nullptr},
        {fonts->serif, fonts->semibold},
        {fonts->read, fonts->regular},
        {fonts->read_italic, fonts->italic},
        {fonts->read_semibold, fonts->semibold},
        {fonts->read_semibold_italic, fonts->semibold_italic},
        {fonts->mono, fonts->regular},
    };
    for (u32 c = 0; c < ARRAY_COUNT(chains); c++) {
        const Font_Face *chain[FONT_FALLBACK_MAX];
        u32 count = 0;
        if (chains[c].inter != nullptr) {
            chain[count++] = chains[c].inter;
        }
        chain[count++] = fonts->math;
        chain[count++] = fonts->symbols2;
        chain[count++] = fonts->symbols;
        if (chains[c].face != fonts->mono) {
            chain[count++] = fonts->mono;
        }
        chain[count++] = fonts->emoji;
        chain[count++] = fonts->last_resort;
        for (u32 i = 0; i < APP_FONT_COUNT; i++) {
            if (loaded[i] == chains[c].face) {
                font_face_set_fallbacks(loaded[i], chain, count);
            }
        }
    }
    return true;
}

#define APP_FONT_EMBEDDED(name, bytes) {S8(name), str8((bytes), sizeof(bytes))}

static bool app_fonts_load_embedded(Arena *arena, App_Fonts *fonts)
{
    const App_FontFile files[APP_FONT_COUNT] = {
        APP_FONT_EMBEDDED("Inter Regular", APP_FONT_FILE_REGULAR),
        APP_FONT_EMBEDDED("Inter Medium", APP_FONT_FILE_MEDIUM),
        APP_FONT_EMBEDDED("Inter SemiBold", APP_FONT_FILE_SEMIBOLD),
        APP_FONT_EMBEDDED("Literata 36pt SemiBold", APP_FONT_FILE_SERIF),
        APP_FONT_EMBEDDED("ConcurseiroIcones Solid", APP_FONT_FILE_ICONS_SOLID),
        APP_FONT_EMBEDDED("ConcurseiroIcones Regular", APP_FONT_FILE_ICONS_REGULAR),
        APP_FONT_EMBEDDED("Inter Italic", APP_FONT_FILE_ITALIC),
        APP_FONT_EMBEDDED("Inter SemiBold Italic", APP_FONT_FILE_SEMIBOLD_ITALIC),
        APP_FONT_EMBEDDED("Literata Regular", APP_FONT_FILE_READ),
        APP_FONT_EMBEDDED("Literata Italic", APP_FONT_FILE_READ_ITALIC),
        APP_FONT_EMBEDDED("Literata SemiBold", APP_FONT_FILE_READ_SEMIBOLD),
        APP_FONT_EMBEDDED("Literata SemiBold Italic", APP_FONT_FILE_READ_SEMIBOLD_ITALIC),
        APP_FONT_EMBEDDED("JetBrains Mono Regular", APP_FONT_FILE_MONO),
        APP_FONT_EMBEDDED("Concurseiro Matematica", APP_FONT_FILE_MATH),
        APP_FONT_EMBEDDED("Noto Color Emoji", APP_FONT_FILE_EMOJI),
        APP_FONT_EMBEDDED("Noto Sans Symbols 2", APP_FONT_FILE_SYMBOLS2),
        APP_FONT_EMBEDDED("Noto Sans Symbols", APP_FONT_FILE_SYMBOLS),
        APP_FONT_EMBEDDED("Last Resort High-Efficiency", APP_FONT_FILE_LAST_RESORT),
    };
    return app_fonts_load(arena, files, fonts);
}
