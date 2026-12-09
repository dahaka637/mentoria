// app_icons.c — os ícones pelo nome: o índice de assets/fonts/ConcurseiroIcones-codigos.txt (nome →
// código; o brain/API/icones.txt completo, com os estilos e os termos de busca, é de quem escolhe
// ícones), embutido no executável, e a resolução dos ícones fixos do app (conferidos na fonte
// ao carregar) e dos ícones das matérias (vindos do banco; nome desconhecido vira o ícone de
// reserva, nunca um erro).

static const u8 APP_ICON_INDEX_FILE[] = {
#embed "../../assets/fonts/ConcurseiroIcones-codigos.txt"
};

// Os ícones fixos do app (docs/design-visual.md, "Ícones"), na ordem de App_IconId.
static const struct {
    const char *name;
    App_IconStyle style;
} APP_ICON_TABLE[APP_ICON_COUNT] = {
    [APP_ICON_CALENDAR_DAYS] = {"calendar-days", APP_ICON_REGULAR},
    [APP_ICON_FILE_LINES] = {"file-lines", APP_ICON_REGULAR},
    [APP_ICON_PEN_TO_SQUARE] = {"pen-to-square", APP_ICON_REGULAR},
    [APP_ICON_RECTANGLE_LIST] = {"rectangle-list", APP_ICON_REGULAR},
    [APP_ICON_FOLDER_OPEN] = {"folder-open", APP_ICON_REGULAR},
    [APP_ICON_CHART_LINE] = {"chart-line", APP_ICON_SOLID}, // é de traço; não há contorno
    [APP_ICON_GEAR] = {"gear", APP_ICON_SOLID},             // não há contorno no FA Free
    [APP_ICON_BOOK_OPEN] = {"book-open", APP_ICON_SOLID},
    [APP_ICON_CLOCK] = {"clock", APP_ICON_REGULAR},
    [APP_ICON_PLAY] = {"play", APP_ICON_SOLID},
    [APP_ICON_UNDO] = {"arrow-rotate-left", APP_ICON_SOLID},
    [APP_ICON_ARROW_LEFT] = {"arrow-left", APP_ICON_SOLID},
    [APP_ICON_ARROW_RIGHT] = {"arrow-right", APP_ICON_SOLID},
    [APP_ICON_CHEVRON_LEFT] = {"chevron-left", APP_ICON_SOLID},
    [APP_ICON_CHEVRON_RIGHT] = {"chevron-right", APP_ICON_SOLID},
    [APP_ICON_CHEVRON_UP] = {"chevron-up", APP_ICON_SOLID},
    [APP_ICON_CHEVRON_DOWN] = {"chevron-down", APP_ICON_SOLID},
    [APP_ICON_MINUS] = {"minus", APP_ICON_SOLID},
    [APP_ICON_PLUS] = {"plus", APP_ICON_SOLID},
    [APP_ICON_CHECK] = {"check", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_CHECK] = {"circle-check", APP_ICON_SOLID},
    [APP_ICON_CHECK_DOUBLE] = {"check-double", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_INFO] = {"circle-info", APP_ICON_SOLID},
    [APP_ICON_RECTANGLE_LIST_SOLID] = {"rectangle-list", APP_ICON_SOLID},
    [APP_ICON_BULLSEYE] = {"bullseye", APP_ICON_SOLID},
    [APP_ICON_TRIANGLE_EXCLAMATION] = {"triangle-exclamation", APP_ICON_SOLID},
    [APP_ICON_BOOK] = {"book", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_EXCLAMATION] = {"circle-exclamation", APP_ICON_SOLID},
    [APP_ICON_PEN] = {"pen", APP_ICON_SOLID},
    [APP_ICON_XMARK] = {"xmark", APP_ICON_SOLID},
    [APP_ICON_TRASH_CAN] = {"trash-can", APP_ICON_REGULAR},
    [APP_ICON_EXTERNAL] = {"arrow-up-right-from-square", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_PLAY] = {"circle-play", APP_ICON_SOLID},
    [APP_ICON_IMAGE] = {"image", APP_ICON_REGULAR},
    [APP_ICON_LIGHTBULB] = {"lightbulb", APP_ICON_REGULAR},
    [APP_ICON_HAND] = {"hand", APP_ICON_REGULAR},
    [APP_ICON_CIRCLE_QUESTION] = {"circle-question", APP_ICON_REGULAR},
    [APP_ICON_CIRCLE_CHECK_REGULAR] = {"circle-check", APP_ICON_REGULAR},
    [APP_ICON_DATA_TABLE] = {"table", APP_ICON_SOLID},
    [APP_ICON_CHART_COLUMN] = {"chart-column", APP_ICON_SOLID},
    [APP_ICON_CLIPBOARD] = {"clipboard", APP_ICON_REGULAR},
    [APP_ICON_STAR] = {"star", APP_ICON_REGULAR},
    [APP_ICON_STAR_SOLID] = {"star", APP_ICON_SOLID},
    [APP_ICON_ROTATE] = {"rotate", APP_ICON_SOLID},
    [APP_ICON_MAGNIFYING_GLASS] = {"magnifying-glass", APP_ICON_SOLID},
    [APP_ICON_HOURGLASS] = {"hourglass-half", APP_ICON_REGULAR},
    [APP_ICON_BOOKMARK] = {"bookmark", APP_ICON_REGULAR},
    [APP_ICON_BOOKMARK_SOLID] = {"bookmark", APP_ICON_SOLID},
    [APP_ICON_LANDMARK] = {"building-columns", APP_ICON_SOLID},
    [APP_ICON_LIST_CHECK] = {"list-check", APP_ICON_SOLID},
    [APP_ICON_TREND_UP] = {"arrow-trend-up", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_XMARK] = {"circle-xmark", APP_ICON_SOLID},
    [APP_ICON_FLAG_CHECKERED] = {"flag-checkered", APP_ICON_SOLID},
    [APP_ICON_FLAG] = {"flag", APP_ICON_REGULAR},
    [APP_ICON_BOLT] = {"bolt", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_XMARK_REGULAR] = {"circle-xmark", APP_ICON_REGULAR},
    [APP_ICON_LAYER_GROUP] = {"layer-group", APP_ICON_SOLID},
    [APP_ICON_CLIPBOARD_LIST] = {"clipboard-list", APP_ICON_SOLID},
    [APP_ICON_CIRCLE] = {"circle", APP_ICON_REGULAR},
    [APP_ICON_ARROWS_ROTATE] = {"arrows-rotate", APP_ICON_SOLID},
    [APP_ICON_FILE_LINES_SOLID] = {"file-lines", APP_ICON_SOLID},
    [APP_ICON_FOLDER] = {"folder", APP_ICON_REGULAR},
    [APP_ICON_COPY] = {"copy", APP_ICON_REGULAR},
    [APP_ICON_I_CURSOR] = {"i-cursor", APP_ICON_SOLID},
    [APP_ICON_FILE_CODE] = {"file-code", APP_ICON_REGULAR},
    [APP_ICON_TAG] = {"tag", APP_ICON_SOLID},
    [APP_ICON_TROPHY] = {"trophy", APP_ICON_SOLID},
    [APP_ICON_ROBOT] = {"robot", APP_ICON_SOLID},
    [APP_ICON_FIRE] = {"fire-flame-curved", APP_ICON_SOLID},
    [APP_ICON_CROSSHAIRS] = {"crosshairs", APP_ICON_SOLID},
    [APP_ICON_ARROW_UP] = {"arrow-up", APP_ICON_SOLID},
    [APP_ICON_ARROW_DOWN] = {"arrow-down", APP_ICON_SOLID},
    [APP_ICON_ANGLES_LEFT] = {"angles-left", APP_ICON_SOLID},
    [APP_ICON_ANGLES_RIGHT] = {"angles-right", APP_ICON_SOLID},
    [APP_ICON_DISPLAY] = {"display", APP_ICON_SOLID},
    [APP_ICON_FILE_PDF] = {"file-pdf", APP_ICON_REGULAR},
    [APP_ICON_UPLOAD] = {"arrow-up-from-bracket", APP_ICON_SOLID},
    [APP_ICON_BRIEFCASE] = {"briefcase", APP_ICON_SOLID},
    [APP_ICON_WAND] = {"wand-magic-sparkles", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_HALF] = {"circle-half-stroke", APP_ICON_SOLID},
    [APP_ICON_EXPAND] = {"up-right-and-down-left-from-center", APP_ICON_SOLID},
    [APP_ICON_CIRCLE_PAUSE] = {"circle-pause", APP_ICON_REGULAR},
    [APP_ICON_SPELL_CHECK] = {"spell-check", APP_ICON_SOLID},
    [APP_ICON_ALIGN_LEFT] = {"align-left", APP_ICON_SOLID},
    [APP_ICON_PEN_NIB] = {"pen-nib", APP_ICON_SOLID},
    [APP_ICON_FLOPPY_DISK] = {"floppy-disk", APP_ICON_REGULAR},
    [APP_ICON_EYE] = {"eye", APP_ICON_REGULAR},
    [APP_ICON_EYE_SLASH] = {"eye-slash", APP_ICON_REGULAR},
    [APP_ICON_SCALE_BALANCED] = {"scale-balanced", APP_ICON_SOLID},
    [APP_ICON_HIGHLIGHTER] = {"highlighter", APP_ICON_SOLID},
    [APP_ICON_PENCIL] = {"pencil", APP_ICON_SOLID},
    [APP_ICON_ERASER] = {"eraser", APP_ICON_SOLID},
    [APP_ICON_SLIDERS] = {"sliders", APP_ICON_SOLID},
    [APP_ICON_BOLD] = {"bold", APP_ICON_SOLID},
    [APP_ICON_ITALIC] = {"italic", APP_ICON_SOLID},
    [APP_ICON_UNDERLINE] = {"underline", APP_ICON_SOLID},
    [APP_ICON_HEADING] = {"heading", APP_ICON_SOLID},
    [APP_ICON_ALIGN_CENTER] = {"align-center", APP_ICON_SOLID},
    [APP_ICON_ALIGN_RIGHT] = {"align-right", APP_ICON_SOLID},
    [APP_ICON_ALIGN_JUSTIFY] = {"align-justify", APP_ICON_SOLID},
    [APP_ICON_INDENT] = {"indent", APP_ICON_SOLID},
    [APP_ICON_FORWARD] = {"forward", APP_ICON_SOLID},
    [APP_ICON_ARROW_POINTER] = {"arrow-pointer", APP_ICON_SOLID},
    [APP_ICON_COMPASS] = {"compass", APP_ICON_SOLID},
};

// Lê "U+XXXX" (1 a 6 dígitos hexadecimais) em `out`.
static bool app_icon_parse_codepoint(Str8 text, u32 *out)
{
    if (text.len < 3 || text.len > 8 || text.data[0] != 'U' || text.data[1] != '+') {
        return false;
    }
    u32 value = 0;
    for (u64 i = 2; i < text.len; i++) {
        u8 c = text.data[i];
        u32 digit = 0;
        if (c >= '0' && c <= '9') {
            digit = (u32) (c - '0');
        } else if (c >= 'A' && c <= 'F') {
            digit = (u32) (c - 'A') + 10u;
        } else {
            return false;
        }
        value = value * 16u + digit;
    }
    *out = value;
    return value != 0 && value <= 0x10FFFFu;
}

// Monta o índice a partir do texto "nome<TAB>U+código" (colunas além dessas são ignoradas), uma
// entrada por linha; linhas com '#' e linhas malformadas ficam de fora. Os nomes apontam para
// `text`.
static App_IconIndex app_icon_index_parse(Arena *arena, Str8 text)
{
    u32 capacity = 0;
    for (u64 i = 0; i < text.len; i++) {
        capacity += text.data[i] == '\n' ? 1u : 0u;
    }
    App_IconIndex index = {.entries = PUSH_ARRAY(arena, App_IconEntry, capacity + 1u)};
    for (u64 begin = 0; begin < text.len;) {
        u64 end = str8_find(text, S8("\n"), begin);
        Str8 line = str8_substr(text, begin, end);
        begin = end + 1;
        if (line.len == 0 || line.data[0] == '#') {
            continue;
        }
        u64 tab = str8_find(line, S8("\t"), 0);
        u64 tab2 = str8_find(line, S8("\t"), tab + 1);
        u32 codepoint = 0;
        if (tab == 0 || tab >= line.len ||
            !app_icon_parse_codepoint(str8_substr(line, tab + 1, tab2), &codepoint)) {
            continue;
        }
        ASSERT(index.count <= capacity);
        index.entries[index.count++] = (App_IconEntry) {str8_prefix(line, tab), codepoint};
    }
    return index;
}

// Código do ícone `name` no índice; 0 se ele não existe.
static u32 app_icon_lookup(const App_IconIndex *index, Str8 name)
{
    for (u32 i = 0; i < index->count; i++) {
        if (str8_equal(index->entries[i].name, name)) {
            return index->entries[i].codepoint;
        }
    }
    return 0;
}

static const Font_Face *app_icon_face(const App_Fonts *fonts, App_IconStyle style)
{
    return style == APP_ICON_REGULAR ? fonts->icons_regular : fonts->icons_solid;
}

// O ícone `name` no estilo dado, se o índice o conhece e a fonte tem o glifo.
static bool app_icon_resolve(const App_IconIndex *index, const App_Fonts *fonts, Str8 name,
                             App_IconStyle style, App_Icon *icon)
{
    u32 codepoint = app_icon_lookup(index, name);
    if (codepoint == 0 || font_glyph_index(app_icon_face(fonts, style), codepoint) == 0) {
        return false;
    }
    *icon = (App_Icon) {.codepoint = codepoint, .style = style};
    return true;
}

// Monta o índice e resolve os ícones fixos. Falha (registrada) é defeito dos recursos
// embutidos: o app não abre.
static bool app_icons_load(App *app)
{
    app->icon_index =
        app_icon_index_parse(app->arena, str8(APP_ICON_INDEX_FILE, sizeof(APP_ICON_INDEX_FILE)));
    for (u32 i = 0; i < APP_ICON_COUNT; i++) {
        Str8 name = str8_cstr(APP_ICON_TABLE[i].name);
        if (!app_icon_resolve(&app->icon_index, &app->fonts, name, APP_ICON_TABLE[i].style,
                              &app->icons[i])) {
            LOG_ERROR("ícone \"%s\" ausente do índice ou da fonte de ícones",
                      APP_ICON_TABLE[i].name);
            return false;
        }
    }
    return true;
}

// Ícone de uma matéria pelo nome vindo do banco (sólido); nome vazio, desconhecido ou sem
// glifo vira o ícone de reserva.
static App_Icon app_icon_for_name(const App *app, Str8 name)
{
    App_Icon icon = app->icons[APP_ICON_BOOK];
    if (name.len > 0) {
        (void) app_icon_resolve(&app->icon_index, &app->fonts, name, APP_ICON_SOLID, &icon);
    }
    return icon;
}
