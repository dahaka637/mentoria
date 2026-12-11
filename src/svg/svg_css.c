// svg_css.c — os valores e a cascata (svg.c): números, medidas, cores, pinturas e transformações;
// o <style> (as regras, os seletores e a especificidade) e o estilo calculado de cada elemento.
//
// A cascata de um elemento, do mais fraco ao mais forte: o herdado do pai (só as propriedades que
// o SVG herda), os atributos de apresentação (fill="..."), as regras do <style> que casam (em
// ordem de especificidade e, no empate, de texto), o atributo style e, por cima, as declarações
// !important (as do <style>, depois as do style). "inherit" copia o valor do pai.
//
// As cores fixas já saem com o tema (a luminosidade invertida, se Svg_Theme.invert); currentColor
// fica como a palavra até o desenho (vale a propriedade color do elemento, que pode vir depois na
// cascata), e as medidas em em e em % também (dependem do tamanho da fonte e do viewport).

// ---- Números e medidas -------------------------------------------------------------------------

// 10^e exato em f64 para e em [0, 22].
static const f64 svg_powers[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
                                 1e8,  1e9,  1e10, 1e11, 1e12, 1e13, 1e14, 1e15,
                                 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};

// Um número em s[*at]: [+-]? (dígitos [. dígitos?] | . dígitos) ([eE] [+-]? dígitos)?. Anda *at
// até depois dele; false (sem andar) se não há número ali ou ele não é finito. Só + − × ÷ em f64
// (o mesmo resultado em qualquer sistema, sem o strtod e o locale).
static bool svg_number(Str8 s, u64 *at, f32 *out)
{
    u64 i = *at;
    bool negative = false;
    if (i < s.len && (s.data[i] == '+' || s.data[i] == '-')) {
        negative = s.data[i] == '-';
        i++;
    }
    u64 mantissa = 0;
    i32 exponent = 0;
    u32 digits = 0;
    while (i < s.len && s.data[i] >= '0' && s.data[i] <= '9') {
        if (mantissa < 100000000000000000ull) {
            mantissa = mantissa * 10 + (u64) (s.data[i] - '0');
        } else {
            exponent++; // dígitos além da precisão: só a escala conta
        }
        digits++;
        i++;
    }
    if (i < s.len && s.data[i] == '.') {
        u64 j = i + 1;
        u32 fraction = 0;
        while (j < s.len && s.data[j] >= '0' && s.data[j] <= '9') {
            if (mantissa < 100000000000000000ull) {
                mantissa = mantissa * 10 + (u64) (s.data[j] - '0');
                exponent--;
            }
            fraction++;
            j++;
        }
        if (digits > 0 || fraction > 0) {
            digits += fraction;
            i = j;
        }
    }
    if (digits == 0) {
        return false;
    }
    if (i < s.len && (s.data[i] == 'e' || s.data[i] == 'E')) {
        // Só com dígitos depois: "2em" é 2 em, não 2 × 10^m.
        u64 j = i + 1;
        bool negative_exponent = false;
        if (j < s.len && (s.data[j] == '+' || s.data[j] == '-')) {
            negative_exponent = s.data[j] == '-';
            j++;
        }
        if (j < s.len && s.data[j] >= '0' && s.data[j] <= '9') {
            i32 e = 0;
            while (j < s.len && s.data[j] >= '0' && s.data[j] <= '9') {
                e = MIN(e * 10 + (i32) (s.data[j] - '0'), 400);
                j++;
            }
            exponent += negative_exponent ? -e : e;
            i = j;
        }
    }
    f64 value = (f64) mantissa;
    for (i32 e = exponent; e != 0 && value != 0.0;) {
        i32 step = MIN(e > 0 ? e : -e, 22);
        value = e > 0 ? value * svg_powers[step] : value / svg_powers[step];
        e += e > 0 ? -step : step;
    }
    f32 result = (f32) (negative ? -value : value);
    if (!isfinite(result)) {
        return false;
    }
    *at = i;
    *out = result;
    return true;
}

// Pula os espaços e, no máximo, uma vírgula (o separador das listas do SVG).
static void svg_skip_separator(Str8 s, u64 *at)
{
    while (*at < s.len && svg_is_space(s.data[*at])) {
        (*at)++;
    }
    if (*at < s.len && s.data[*at] == ',') {
        (*at)++;
        while (*at < s.len && svg_is_space(s.data[*at])) {
            (*at)++;
        }
    }
}

// Um número sozinho (com espaços em volta).
static bool svg_number_only(Str8 s, f32 *out)
{
    s = str8_trim(s);
    u64 at = 0;
    return svg_number(s, &at, out) && at == s.len;
}

typedef enum : u8 {
    SVG_UNIT_PX, // px, sem unidade e as absolutas convertidas (pt, pc, mm, cm, in)
    SVG_UNIT_PERCENT,
    SVG_UNIT_EM,
    SVG_UNIT_EX,
} Svg_Unit;

typedef struct Svg_Length {
    f32 value;
    Svg_Unit unit;
} Svg_Length;

// Uma medida a partir de s[*at] (o número e a unidade colada a ele).
static bool svg_length_at(Str8 s, u64 *at, Svg_Length *out)
{
    f32 value = 0.0f;
    u64 i = *at;
    if (!svg_number(s, &i, &value)) {
        return false;
    }
    static const struct {
        const char *name;
        Svg_Unit unit;
        f32 scale;
    } units[] = {
        {"px", SVG_UNIT_PX, 1.0f},          {"pt", SVG_UNIT_PX, 4.0f / 3.0f},
        {"pc", SVG_UNIT_PX, 16.0f},         {"mm", SVG_UNIT_PX, 96.0f / 25.4f},
        {"cm", SVG_UNIT_PX, 96.0f / 2.54f}, {"in", SVG_UNIT_PX, 96.0f},
        {"em", SVG_UNIT_EM, 1.0f},          {"rem", SVG_UNIT_EM, 1.0f},
        {"ex", SVG_UNIT_EX, 1.0f},          {"%", SVG_UNIT_PERCENT, 1.0f},
    };
    Svg_Length length = {value, SVG_UNIT_PX};
    for (u32 u = 0; u < ARRAY_COUNT(units); u++) {
        u64 n = strlen(units[u].name);
        if (s.len - i >= n && memcmp(s.data + i, units[u].name, n) == 0) {
            length = (Svg_Length) {value * units[u].scale, units[u].unit};
            i += n;
            break;
        }
    }
    *at = i;
    *out = length;
    return true;
}

static bool svg_length(Str8 s, Svg_Length *out)
{
    s = str8_trim(s);
    u64 at = 0;
    return svg_length_at(s, &at, out) && at == s.len;
}

// A medida em px: em pelo tamanho da fonte (ex, a metade dele), % de `base`.
static f32 svg_length_px(Svg_Length length, f32 font_size, f32 base)
{
    switch (length.unit) {
    case SVG_UNIT_PX:
        return length.value;
    case SVG_UNIT_PERCENT:
        return length.value * base / 100.0f;
    case SVG_UNIT_EM:
        return length.value * font_size;
    case SVG_UNIT_EX:
        return length.value * font_size * 0.5f;
    }
    return 0.0f;
}

// ---- Cores
// ---------------------------------------------------------------------------------------

// As cores com nome do CSS (CSS Color 4), em ordem alfabética.
static const struct {
    const char *name;
    u32 rgb;
} svg_named_colors[] = {
    {"aliceblue", 0xF0F8FFu},
    {"antiquewhite", 0xFAEBD7u},
    {"aqua", 0x00FFFFu},
    {"aquamarine", 0x7FFFD4u},
    {"azure", 0xF0FFFFu},
    {"beige", 0xF5F5DCu},
    {"bisque", 0xFFE4C4u},
    {"black", 0x000000u},
    {"blanchedalmond", 0xFFEBCDu},
    {"blue", 0x0000FFu},
    {"blueviolet", 0x8A2BE2u},
    {"brown", 0xA52A2Au},
    {"burlywood", 0xDEB887u},
    {"cadetblue", 0x5F9EA0u},
    {"chartreuse", 0x7FFF00u},
    {"chocolate", 0xD2691Eu},
    {"coral", 0xFF7F50u},
    {"cornflowerblue", 0x6495EDu},
    {"cornsilk", 0xFFF8DCu},
    {"crimson", 0xDC143Cu},
    {"cyan", 0x00FFFFu},
    {"darkblue", 0x00008Bu},
    {"darkcyan", 0x008B8Bu},
    {"darkgoldenrod", 0xB8860Bu},
    {"darkgray", 0xA9A9A9u},
    {"darkgreen", 0x006400u},
    {"darkgrey", 0xA9A9A9u},
    {"darkkhaki", 0xBDB76Bu},
    {"darkmagenta", 0x8B008Bu},
    {"darkolivegreen", 0x556B2Fu},
    {"darkorange", 0xFF8C00u},
    {"darkorchid", 0x9932CCu},
    {"darkred", 0x8B0000u},
    {"darksalmon", 0xE9967Au},
    {"darkseagreen", 0x8FBC8Fu},
    {"darkslateblue", 0x483D8Bu},
    {"darkslategray", 0x2F4F4Fu},
    {"darkslategrey", 0x2F4F4Fu},
    {"darkturquoise", 0x00CED1u},
    {"darkviolet", 0x9400D3u},
    {"deeppink", 0xFF1493u},
    {"deepskyblue", 0x00BFFFu},
    {"dimgray", 0x696969u},
    {"dimgrey", 0x696969u},
    {"dodgerblue", 0x1E90FFu},
    {"firebrick", 0xB22222u},
    {"floralwhite", 0xFFFAF0u},
    {"forestgreen", 0x228B22u},
    {"fuchsia", 0xFF00FFu},
    {"gainsboro", 0xDCDCDCu},
    {"ghostwhite", 0xF8F8FFu},
    {"gold", 0xFFD700u},
    {"goldenrod", 0xDAA520u},
    {"gray", 0x808080u},
    {"green", 0x008000u},
    {"greenyellow", 0xADFF2Fu},
    {"grey", 0x808080u},
    {"honeydew", 0xF0FFF0u},
    {"hotpink", 0xFF69B4u},
    {"indianred", 0xCD5C5Cu},
    {"indigo", 0x4B0082u},
    {"ivory", 0xFFFFF0u},
    {"khaki", 0xF0E68Cu},
    {"lavender", 0xE6E6FAu},
    {"lavenderblush", 0xFFF0F5u},
    {"lawngreen", 0x7CFC00u},
    {"lemonchiffon", 0xFFFACDu},
    {"lightblue", 0xADD8E6u},
    {"lightcoral", 0xF08080u},
    {"lightcyan", 0xE0FFFFu},
    {"lightgoldenrodyellow", 0xFAFAD2u},
    {"lightgray", 0xD3D3D3u},
    {"lightgreen", 0x90EE90u},
    {"lightgrey", 0xD3D3D3u},
    {"lightpink", 0xFFB6C1u},
    {"lightsalmon", 0xFFA07Au},
    {"lightseagreen", 0x20B2AAu},
    {"lightskyblue", 0x87CEFAu},
    {"lightslategray", 0x778899u},
    {"lightslategrey", 0x778899u},
    {"lightsteelblue", 0xB0C4DEu},
    {"lightyellow", 0xFFFFE0u},
    {"lime", 0x00FF00u},
    {"limegreen", 0x32CD32u},
    {"linen", 0xFAF0E6u},
    {"magenta", 0xFF00FFu},
    {"maroon", 0x800000u},
    {"mediumaquamarine", 0x66CDAAu},
    {"mediumblue", 0x0000CDu},
    {"mediumorchid", 0xBA55D3u},
    {"mediumpurple", 0x9370DBu},
    {"mediumseagreen", 0x3CB371u},
    {"mediumslateblue", 0x7B68EEu},
    {"mediumspringgreen", 0x00FA9Au},
    {"mediumturquoise", 0x48D1CCu},
    {"mediumvioletred", 0xC71585u},
    {"midnightblue", 0x191970u},
    {"mintcream", 0xF5FFFAu},
    {"mistyrose", 0xFFE4E1u},
    {"moccasin", 0xFFE4B5u},
    {"navajowhite", 0xFFDEADu},
    {"navy", 0x000080u},
    {"oldlace", 0xFDF5E6u},
    {"olive", 0x808000u},
    {"olivedrab", 0x6B8E23u},
    {"orange", 0xFFA500u},
    {"orangered", 0xFF4500u},
    {"orchid", 0xDA70D6u},
    {"palegoldenrod", 0xEEE8AAu},
    {"palegreen", 0x98FB98u},
    {"paleturquoise", 0xAFEEEEu},
    {"palevioletred", 0xDB7093u},
    {"papayawhip", 0xFFEFD5u},
    {"peachpuff", 0xFFDAB9u},
    {"peru", 0xCD853Fu},
    {"pink", 0xFFC0CBu},
    {"plum", 0xDDA0DDu},
    {"powderblue", 0xB0E0E6u},
    {"purple", 0x800080u},
    {"rebeccapurple", 0x663399u},
    {"red", 0xFF0000u},
    {"rosybrown", 0xBC8F8Fu},
    {"royalblue", 0x4169E1u},
    {"saddlebrown", 0x8B4513u},
    {"salmon", 0xFA8072u},
    {"sandybrown", 0xF4A460u},
    {"seagreen", 0x2E8B57u},
    {"seashell", 0xFFF5EEu},
    {"sienna", 0xA0522Du},
    {"silver", 0xC0C0C0u},
    {"skyblue", 0x87CEEBu},
    {"slateblue", 0x6A5ACDu},
    {"slategray", 0x708090u},
    {"slategrey", 0x708090u},
    {"snow", 0xFFFAFAu},
    {"springgreen", 0x00FF7Fu},
    {"steelblue", 0x4682B4u},
    {"tan", 0xD2B48Cu},
    {"teal", 0x008080u},
    {"thistle", 0xD8BFD8u},
    {"tomato", 0xFF6347u},
    {"turquoise", 0x40E0D0u},
    {"violet", 0xEE82EEu},
    {"wheat", 0xF5DEB3u},
    {"white", 0xFFFFFFu},
    {"whitesmoke", 0xF5F5F5u},
    {"yellow", 0xFFFF00u},
    {"yellowgreen", 0x9ACD32u},
};

// A luminosidade invertida, com o mesmo matiz e a mesma saturação do HSL: cada canal c vira
// c + 1 − máx − mín (o L passa a 1 − L e o croma fica). O alfa fica.
static Color svg_color_invert(Color c)
{
    i32 r = color_r(c);
    i32 g = color_g(c);
    i32 b = color_b(c);
    i32 shift = 255 - MAX(r, MAX(g, b)) - MIN(r, MIN(g, b));
    return color_rgba((u8) (r + shift), (u8) (g + shift), (u8) (b + shift), color_a(c));
}

static u8 svg_unit_byte(f32 v)
{
    v = f32_clamp(v, 0.0f, 1.0f);
    return (u8) (v * 255.0f + 0.5f);
}

// Os argumentos de rgb() e hsl(): até 4 números (com o % de cada um), separados por vírgula,
// espaço ou a barra do alfa.
static u32 svg_color_args(Str8 s, f32 *values, bool *percent)
{
    u32 count = 0;
    u64 at = 0;
    while (count < 4) {
        while (at < s.len && (svg_is_space(s.data[at]) || s.data[at] == ',' || s.data[at] == '/')) {
            at++;
        }
        if (at >= s.len) {
            break;
        }
        f32 value = 0.0f;
        if (!svg_number(s, &at, &value)) {
            return 0;
        }
        percent[count] = at < s.len && s.data[at] == '%';
        // Unidades do matiz: deg (o padrão), rad, grad, turn.
        if (at < s.len && s.data[at] == '%') {
            at++;
        } else if (s.len - at >= 4 && memcmp(s.data + at, "turn", 4) == 0) {
            value *= 360.0f;
            at += 4;
        } else if (s.len - at >= 4 && memcmp(s.data + at, "grad", 4) == 0) {
            value *= 0.9f;
            at += 4;
        } else if (s.len - at >= 3 && memcmp(s.data + at, "rad", 3) == 0) {
            value *= 180.0f / F32_PI;
            at += 3;
        } else if (s.len - at >= 3 && memcmp(s.data + at, "deg", 3) == 0) {
            at += 3;
        }
        values[count++] = value;
    }
    while (at < s.len && svg_is_space(s.data[at])) {
        at++;
    }
    return at == s.len ? count : 0;
}

static f32 svg_hue_channel(f32 p, f32 q, f32 t)
{
    t -= floorf(t);
    if (t < 1.0f / 6.0f) {
        return p + (q - p) * 6.0f * t;
    }
    if (t < 0.5f) {
        return q;
    }
    if (t < 2.0f / 3.0f) {
        return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    }
    return p;
}

// Uma cor fixa do CSS: o nome, transparent, #rgb, #rgba, #rrggbb, #rrggbbaa, rgb()/rgba() e
// hsl()/hsla() (com vírgulas ou espaços, a barra do alfa e os %). Sem o tema.
static bool svg_color_fixed(Str8 s, Color *out)
{
    s = str8_trim(s);
    if (s.len == 0) {
        return false;
    }
    if (s.data[0] == '#') {
        u32 v = 0;
        for (u64 i = 1; i < s.len; i++) {
            u8 d = s.data[i];
            u32 h = d >= '0' && d <= '9'   ? (u32) (d - '0')
                    : d >= 'a' && d <= 'f' ? (u32) (d - 'a' + 10)
                    : d >= 'A' && d <= 'F' ? (u32) (d - 'A' + 10)
                                           : 16u;
            if (h == 16u) {
                return false;
            }
            v = v << 4u | h;
        }
        switch (s.len - 1) {
        case 3: // #rgb
            *out = color_rgba((u8) ((v >> 8u & 0xFu) * 17u), (u8) ((v >> 4u & 0xFu) * 17u),
                              (u8) ((v & 0xFu) * 17u), 255);
            return true;
        case 4: // #rgba
            *out = color_rgba((u8) ((v >> 12u & 0xFu) * 17u), (u8) ((v >> 8u & 0xFu) * 17u),
                              (u8) ((v >> 4u & 0xFu) * 17u), (u8) ((v & 0xFu) * 17u));
            return true;
        case 6:
            *out = 0xFF000000u | v;
            return true;
        case 8: // #rrggbbaa
            *out = (v & 0xFFu) << 24u | v >> 8u;
            return true;
        default:
            return false;
        }
    }
    u64 open = 0;
    while (open < s.len && s.data[open] != '(') {
        open++;
    }
    if (open < s.len) {
        if (s.data[s.len - 1] != ')') {
            return false;
        }
        Str8 function = str8_trim(str8_prefix(s, open));
        Str8 inside = str8_substr(s, open + 1, s.len - 1);
        f32 v[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        bool percent[4] = {false, false, false, false};
        u32 count = svg_color_args(inside, v, percent);
        if (count < 3) {
            return false;
        }
        f32 alpha = count == 4 ? (percent[3] ? v[3] / 100.0f : v[3]) : 1.0f;
        if (svg_equal_nocase(function, "rgb") || svg_equal_nocase(function, "rgba")) {
            f32 c[3];
            for (u32 i = 0; i < 3; i++) {
                c[i] = percent[i] ? v[i] / 100.0f : v[i] / 255.0f;
            }
            *out = color_rgba(svg_unit_byte(c[0]), svg_unit_byte(c[1]), svg_unit_byte(c[2]),
                              svg_unit_byte(alpha));
            return true;
        }
        if (svg_equal_nocase(function, "hsl") || svg_equal_nocase(function, "hsla")) {
            f32 h = v[0] / 360.0f;
            f32 sat = f32_clamp(v[1] / 100.0f, 0.0f, 1.0f);
            f32 light = f32_clamp(v[2] / 100.0f, 0.0f, 1.0f);
            f32 q = light < 0.5f ? light * (1.0f + sat) : light + sat - light * sat;
            f32 p = 2.0f * light - q;
            *out = color_rgba(svg_unit_byte(svg_hue_channel(p, q, h + 1.0f / 3.0f)),
                              svg_unit_byte(svg_hue_channel(p, q, h)),
                              svg_unit_byte(svg_hue_channel(p, q, h - 1.0f / 3.0f)),
                              svg_unit_byte(alpha));
            return true;
        }
        return false;
    }
    if (svg_equal_nocase(s, "transparent")) {
        *out = 0;
        return true;
    }
    u32 lo = 0;
    u32 hi = ARRAY_COUNT(svg_named_colors);
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        Str8 name = str8_cstr(svg_named_colors[mid].name);
        // Ordem sem caixa: os nomes da tabela estão em minúsculas.
        i32 cmp = 0;
        for (u64 i = 0; i < MIN(s.len, name.len) && cmp == 0; i++) {
            u8 c = s.data[i];
            if (c >= 'A' && c <= 'Z') {
                c = (u8) (c - 'A' + 'a');
            }
            cmp = (i32) c - (i32) name.data[i];
        }
        if (cmp == 0) {
            cmp = s.len < name.len ? -1 : (s.len > name.len ? 1 : 0);
        }
        if (cmp == 0) {
            *out = 0xFF000000u | svg_named_colors[mid].rgb;
            return true;
        }
        if (cmp < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return false;
}

// ---- Pinturas
// ------------------------------------------------------------------------------------

typedef enum : u8 {
    SVG_PAINT_NONE,
    SVG_PAINT_COLOR,   // a cor, já com o tema
    SVG_PAINT_CURRENT, // currentColor: a propriedade color do elemento, no desenho
    SVG_PAINT_URL,     // um degradê (url(#id)), com a reserva em fallback
} Svg_PaintKind;

typedef struct Svg_Paint {
    Svg_PaintKind kind;
    Color color;
    Str8 url;                    // URL: o id, sem o #
    Svg_PaintKind fallback_kind; // URL: NONE, COLOR ou CURRENT (sem reserva, NONE)
    Color fallback;
} Svg_Paint;

typedef struct Svg_Context {
    const Svg_Document *doc;
    const Svg_Theme *theme;
} Svg_Context;

// Uma cor do tema pelo nome de var(--nome), com a reserva de var(--nome, reserva).
static bool svg_paint_parse(const Svg_Context *c, Str8 s, Svg_Paint *out);

static bool svg_var(const Svg_Context *c, Str8 s, Svg_Paint *out)
{
    // var( --nome [, reserva] )
    Str8 inside = str8_trim(str8_substr(s, 4, s.len - 1));
    u64 comma = 0;
    while (comma < inside.len && inside.data[comma] != ',') {
        comma++;
    }
    Str8 name = str8_trim(str8_prefix(inside, comma));
    if (!str8_starts_with(name, S8("--"))) {
        return false;
    }
    name = str8_skip(name, 2);
    for (u32 i = 0; i < c->theme->variable_count; i++) {
        if (str8_equal(c->theme->variables[i].name, name)) {
            *out = (Svg_Paint) {.kind = SVG_PAINT_COLOR, .color = c->theme->variables[i].color};
            return true;
        }
    }
    return comma < inside.len && svg_paint_parse(c, str8_skip(inside, comma + 1), out);
}

// Uma cor (fixa, currentColor ou do tema) como pintura.
static bool svg_color_paint(const Svg_Context *c, Str8 s, Svg_Paint *out)
{
    s = str8_trim(s);
    if (svg_equal_nocase(s, "currentcolor")) {
        *out = (Svg_Paint) {.kind = SVG_PAINT_CURRENT};
        return true;
    }
    if (str8_starts_with(s, S8("var(")) && s.len > 5 && s.data[s.len - 1] == ')') {
        return svg_var(c, s, out) && out->kind != SVG_PAINT_URL;
    }
    Color color;
    if (!svg_color_fixed(s, &color)) {
        return false;
    }
    if (c->theme->invert) {
        color = svg_color_invert(color);
    }
    *out = (Svg_Paint) {.kind = SVG_PAINT_COLOR, .color = color};
    return true;
}

static bool svg_paint_parse(const Svg_Context *c, Str8 s, Svg_Paint *out)
{
    s = str8_trim(s);
    if (svg_equal_nocase(s, "none")) {
        *out = (Svg_Paint) {.kind = SVG_PAINT_NONE};
        return true;
    }
    if (str8_starts_with(s, S8("url("))) {
        u64 close = 4;
        while (close < s.len && s.data[close] != ')') {
            close++;
        }
        if (close >= s.len) {
            return false;
        }
        Str8 target = str8_trim(str8_substr(s, 4, close));
        if (target.len >= 2 && (target.data[0] == '"' || target.data[0] == '\'') &&
            target.data[target.len - 1] == target.data[0]) {
            target = str8_substr(target, 1, target.len - 1);
        }
        if (!str8_starts_with(target, S8("#"))) {
            return false; // só referências dentro do desenho
        }
        *out = (Svg_Paint) {.kind = SVG_PAINT_URL, .url = str8_skip(target, 1)};
        Str8 rest = str8_trim(str8_skip(s, close + 1));
        Svg_Paint fallback;
        if (rest.len > 0 &&
            (svg_equal_nocase(rest, "none") || svg_color_paint(c, rest, &fallback))) {
            if (svg_equal_nocase(rest, "none")) {
                fallback = (Svg_Paint) {.kind = SVG_PAINT_NONE};
            }
            out->fallback_kind = fallback.kind;
            out->fallback = fallback.color;
        }
        return true;
    }
    return svg_color_paint(c, s, out);
}

// ---- Transformações
// ------------------------------------------------------------------------------

// Seno e cosseno de `degrees`, exatos nos múltiplos de 90°.
static void svg_sincos_degrees(f32 degrees, f32 *sine, f32 *cosine)
{
    f32 quarters = degrees / 90.0f;
    if (quarters == floorf(quarters) && fabsf(quarters) < 1e6f) {
        static const f32 exact[4][2] = {{0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}};
        i64 q = ((i64) quarters % 4 + 4) % 4;
        *sine = exact[q][0];
        *cosine = exact[q][1];
        return;
    }
    f32_sincos(degrees * (F32_PI / 180.0f), sine, cosine);
}

// O atributo transform (ou o gradientTransform): a lista de funções, compostas da esquerda para a
// direita (a primeira é a de fora). Uma lista com erro vale como a identidade, como no SVG.
static Raster_Affine svg_transform(Str8 s)
{
    Raster_Affine m = raster_affine_identity();
    u64 at = 0;
    for (;;) {
        while (at < s.len && (svg_is_space(s.data[at]) || s.data[at] == ',')) {
            at++;
        }
        if (at >= s.len) {
            return m;
        }
        u64 name_begin = at;
        while (at < s.len && ((s.data[at] >= 'a' && s.data[at] <= 'z') ||
                              (s.data[at] >= 'A' && s.data[at] <= 'Z'))) {
            at++;
        }
        Str8 name = str8_substr(s, name_begin, at);
        while (at < s.len && svg_is_space(s.data[at])) {
            at++;
        }
        if (at >= s.len || s.data[at] != '(') {
            return raster_affine_identity();
        }
        at++;
        f32 v[6] = {0};
        u32 count = 0;
        for (;;) {
            svg_skip_separator(s, &at);
            if (at < s.len && s.data[at] == ')') {
                at++;
                break;
            }
            if (count == 6 || !svg_number(s, &at, &v[count])) {
                return raster_affine_identity();
            }
            count++;
        }
        Raster_Affine t;
        if (str8_equal(name, S8("matrix")) && count == 6) {
            t = (Raster_Affine) {v[0], v[1], v[2], v[3], v[4], v[5]};
        } else if (str8_equal(name, S8("translate")) && (count == 1 || count == 2)) {
            t = (Raster_Affine) {1.0f, 0.0f, 0.0f, 1.0f, v[0], count == 2 ? v[1] : 0.0f};
        } else if (str8_equal(name, S8("scale")) && (count == 1 || count == 2)) {
            t = (Raster_Affine) {v[0], 0.0f, 0.0f, count == 2 ? v[1] : v[0], 0.0f, 0.0f};
        } else if (str8_equal(name, S8("rotate")) && (count == 1 || count == 3)) {
            f32 sine, cosine;
            svg_sincos_degrees(v[0], &sine, &cosine);
            t = (Raster_Affine) {cosine, sine, -sine, cosine, 0.0f, 0.0f};
            if (count == 3) { // em volta de (cx, cy)
                Raster_Affine to = {1.0f, 0.0f, 0.0f, 1.0f, v[1], v[2]};
                Raster_Affine back = {1.0f, 0.0f, 0.0f, 1.0f, -v[1], -v[2]};
                t = raster_affine_multiply(to, raster_affine_multiply(t, back));
            }
        } else if ((str8_equal(name, S8("skewX")) || str8_equal(name, S8("skewY"))) && count == 1) {
            f32 sine, cosine;
            svg_sincos_degrees(v[0], &sine, &cosine);
            f32 tangent = sine / cosine;
            t = name.data[4] == 'X' ? (Raster_Affine) {1.0f, 0.0f, tangent, 1.0f, 0.0f, 0.0f}
                                    : (Raster_Affine) {1.0f, tangent, 0.0f, 1.0f, 0.0f, 0.0f};
        } else {
            return raster_affine_identity();
        }
        m = raster_affine_multiply(m, t);
    }
}

// ---- O <style> -------------------------------------------------------------------------------

// Pula os espaços e os comentários /* */ do CSS.
static void svg_css_skip(Str8 s, u64 *at)
{
    for (;;) {
        while (*at < s.len && svg_is_space(s.data[*at])) {
            (*at)++;
        }
        if (s.len - *at >= 2 && s.data[*at] == '/' && s.data[*at + 1] == '*') {
            u64 end = *at + 2;
            while (end + 1 < s.len && !(s.data[end] == '*' && s.data[end + 1] == '/')) {
                end++;
            }
            *at = MIN(end + 2, s.len);
            continue;
        }
        return;
    }
}

// As declarações "propriedade: valor [!important]; ..." (de um bloco ou do atributo style), na
// arena. Os ; dentro de parênteses ou aspas não separam.
static Svg_Declaration *svg_css_declarations(Arena *arena, Str8 s, u32 *count)
{
    u32 capacity = 8;
    Svg_Declaration *list = PUSH_ARRAY_NO_ZERO(arena, Svg_Declaration, capacity);
    *count = 0;
    u64 at = 0;
    while (at < s.len) {
        u64 begin = at;
        u32 parens = 0;
        u8 quote = 0;
        while (at < s.len && !(s.data[at] == ';' && parens == 0 && quote == 0)) {
            u8 c = s.data[at];
            if (quote != 0) {
                quote = c == quote ? 0 : quote;
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '(') {
                parens++;
            } else if (c == ')' && parens > 0) {
                parens--;
            }
            at++;
        }
        Str8 item = str8_substr(s, begin, at);
        at += at < s.len ? 1u : 0u;
        u64 colon = 0;
        while (colon < item.len && item.data[colon] != ':') {
            colon++;
        }
        if (colon >= item.len) {
            continue;
        }
        Str8 property = str8_trim(str8_prefix(item, colon));
        Str8 value = str8_trim(str8_skip(item, colon + 1));
        bool important = false;
        if (str8_ends_with(value, S8("!important"))) {
            important = true;
            value = str8_trim(str8_chop(value, 10));
        }
        if (property.len == 0 || value.len == 0) {
            continue;
        }
        // A propriedade em minúsculas (os nomes do CSS não diferenciam caixa).
        u8 *lower = PUSH_ARRAY_NO_ZERO(arena, u8, property.len);
        for (u64 i = 0; i < property.len; i++) {
            u8 c = property.data[i];
            lower[i] = c >= 'A' && c <= 'Z' ? (u8) (c - 'A' + 'a') : c;
        }
        if (*count == capacity) {
            capacity *= 2;
            Svg_Declaration *grown = PUSH_ARRAY_NO_ZERO(arena, Svg_Declaration, capacity);
            memcpy(grown, list, sizeof(Svg_Declaration) * *count);
            list = grown;
        }
        list[(*count)++] = (Svg_Declaration) {str8(lower, property.len), value, important};
    }
    return list;
}

static bool svg_css_ident_char(u8 c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '_' || c >= 0x80;
}

// Um seletor (sem vírgula) em partes; false se não dá para ler (a regra é ignorada).
static bool svg_css_selector(Str8 s, Svg_Rule *rule)
{
    rule->part_count = 0;
    rule->specificity = 0;
    u64 at = 0;
    u8 combinator = 0;
    for (;;) {
        bool spaced = false;
        while (at < s.len && svg_is_space(s.data[at])) {
            at++;
            spaced = true;
        }
        if (at >= s.len) {
            break;
        }
        if (s.data[at] == '>' || s.data[at] == '+' || s.data[at] == '~') {
            if (rule->part_count == 0) {
                return false;
            }
            combinator = s.data[at];
            at++;
            continue;
        }
        if (rule->part_count > 0 && combinator == 0) {
            if (!spaced) {
                return false;
            }
            combinator = ' ';
        }
        if (rule->part_count == SVG_MAX_SELECTOR) {
            return false;
        }
        Svg_Compound *part = &rule->parts[rule->part_count++];
        *part = (Svg_Compound) {.combinator = combinator};
        // Os irmãos (+, ~) não são seguidos: a regra não casa.
        part->never = combinator == '+' || combinator == '~';
        combinator = 0;
        if (s.data[at] == '*') {
            at++;
        } else if (svg_css_ident_char(s.data[at])) {
            u64 begin = at;
            while (at < s.len && svg_css_ident_char(s.data[at])) {
                at++;
            }
            part->type = str8_substr(s, begin, at);
            rule->specificity += 1;
        }
        while (at < s.len && !svg_is_space(s.data[at]) && s.data[at] != '>' && s.data[at] != '+' &&
               s.data[at] != '~') {
            u8 c = s.data[at++];
            u64 begin = at;
            if (c == '#' || c == '.') {
                while (at < s.len && svg_css_ident_char(s.data[at])) {
                    at++;
                }
                Str8 name = str8_substr(s, begin, at);
                if (name.len == 0) {
                    return false;
                }
                if (c == '#') {
                    part->id = name;
                    rule->specificity += 10000;
                } else {
                    if (part->class_count < ARRAY_COUNT(part->classes)) {
                        part->classes[part->class_count++] = name;
                    }
                    rule->specificity += 100;
                }
            } else if (c == ':' || c == '[') {
                // Pseudo-classe, pseudo-elemento ou atributo: nunca casa aqui.
                part->never = true;
                u8 end = c == '[' ? ']' : 0;
                u32 parens = 0;
                while (at < s.len) {
                    u8 d = s.data[at];
                    if (end != 0) {
                        at++;
                        if (d == end) {
                            break;
                        }
                        continue;
                    }
                    if (d == '(') {
                        parens++;
                    } else if (d == ')' && parens > 0) {
                        parens--;
                    } else if (parens == 0 && (svg_is_space(d) || d == '.' || d == '#' ||
                                               d == '>' || d == ':' || d == '[')) {
                        break;
                    }
                    at++;
                }
                rule->specificity += 100;
            } else {
                return false;
            }
        }
    }
    return rule->part_count > 0 && combinator == 0;
}

// As regras de um <style> no documento, a partir da ordem *order.
static void svg_css_parse(Arena *arena, Svg_Document *doc, Str8 css, u32 *order)
{
    u64 at = 0;
    while (at < css.len) {
        svg_css_skip(css, &at);
        if (at >= css.len) {
            return;
        }
        if (css.data[at] == '@') {
            // @media, @import, @font-face...: até o ; ou o bloco inteiro (com os de dentro).
            u32 depth = 0;
            while (at < css.len) {
                u8 c = css.data[at++];
                if (c == '{') {
                    depth++;
                } else if (c == '}') {
                    if (depth <= 1) {
                        break;
                    }
                    depth--;
                } else if (c == ';' && depth == 0) {
                    break;
                }
            }
            continue;
        }
        u64 begin = at;
        while (at < css.len && css.data[at] != '{') {
            at++;
        }
        if (at >= css.len) {
            return;
        }
        Str8 selectors = str8_substr(css, begin, at);
        u64 body = ++at;
        while (at < css.len && css.data[at] != '}') {
            at++;
        }
        Str8 block = str8_substr(css, body, at);
        at += at < css.len ? 1u : 0u;
        u32 count = 0;
        const Svg_Declaration *declarations = svg_css_declarations(arena, block, &count);
        if (count == 0) {
            continue;
        }
        // Uma regra por seletor da lista "a, b".
        u64 from = 0;
        while (from <= selectors.len) {
            u64 to = from;
            while (to < selectors.len && selectors.data[to] != ',') {
                to++;
            }
            Svg_Rule rule;
            if (doc->rule_count < SVG_MAX_RULES &&
                svg_css_selector(str8_trim(str8_substr(selectors, from, to)), &rule)) {
                rule.order = (*order)++;
                rule.declarations = declarations;
                rule.declaration_count = count;
                doc->rules[doc->rule_count++] = rule;
            }
            from = to + 1;
        }
    }
}

static bool svg_compound_matches(const Svg_Compound *part, const Svg_Node *node)
{
    if (part->never || node->is_text) {
        return false;
    }
    if (part->type.len > 0 && !str8_equal(part->type, node->name)) {
        return false;
    }
    if (part->id.len > 0 && !str8_equal(part->id, node->id)) {
        return false;
    }
    for (u32 k = 0; k < part->class_count; k++) {
        bool found = false;
        Str8 list = node->classes;
        u64 at = 0;
        while (at < list.len && !found) {
            while (at < list.len && svg_is_space(list.data[at])) {
                at++;
            }
            u64 begin = at;
            while (at < list.len && !svg_is_space(list.data[at])) {
                at++;
            }
            found = str8_equal(str8_substr(list, begin, at), part->classes[k]);
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

// A parte `i` do seletor casa com `node`, e as de antes casam com os ancestrais pelos
// combinadores (com volta atrás, num orçamento de passos).
static bool svg_rule_matches_at(const Svg_Rule *rule, u32 i, const Svg_Node *node, u32 *budget)
{
    if (*budget == 0 || node == nullptr) {
        return false;
    }
    (*budget)--;
    if (!svg_compound_matches(&rule->parts[i], node)) {
        return false;
    }
    if (i == 0) {
        return true;
    }
    if (rule->parts[i].combinator == '>') {
        return svg_rule_matches_at(rule, i - 1, node->parent, budget);
    }
    for (const Svg_Node *up = node->parent; up != nullptr; up = up->parent) {
        if (svg_rule_matches_at(rule, i - 1, up, budget)) {
            return true;
        }
    }
    return false;
}

static bool svg_rule_matches(const Svg_Rule *rule, const Svg_Node *node)
{
    u32 budget = 4096;
    return svg_rule_matches_at(rule, rule->part_count - 1, node, &budget);
}

// Todas as regras dos <style> do documento.
static void svg_css_collect(Arena *arena, Svg_Document *doc)
{
    doc->rules = PUSH_ARRAY(arena, Svg_Rule, SVG_MAX_RULES);
    u32 order = 0;
    const Svg_Node *node = doc->root;
    while (node != nullptr) {
        if (node->tag == SVG_TAG_STYLE) {
            for (const Svg_Node *child = node->first; child != nullptr; child = child->next) {
                if (child->is_text) {
                    svg_css_parse(arena, doc, child->text, &order);
                }
            }
        }
        if (node->first != nullptr) {
            node = node->first;
            continue;
        }
        while (node != nullptr && node->next == nullptr) {
            node = node->parent;
        }
        if (node != nullptr) {
            node = node->next;
        }
    }
}

// ---- O estilo calculado ------------------------------------------------------------------------

typedef enum : u8 {
    SVG_FAMILY_SANS,
    SVG_FAMILY_SERIF,
    SVG_FAMILY_MONO,
} Svg_Family;

typedef enum : u8 {
    SVG_ANCHOR_START,
    SVG_ANCHOR_MIDDLE,
    SVG_ANCHOR_END,
} Svg_Anchor;

typedef enum : u8 {
    SVG_BASELINE_ALPHABETIC,
    SVG_BASELINE_MIDDLE,  // middle, central: o meio do em em cima da linha
    SVG_BASELINE_HANGING, // hanging, text-top, text-before-edge: o topo
    SVG_BASELINE_BOTTOM,  // text-bottom, text-after-edge, ideographic: o pé
} Svg_Baseline;

typedef struct Svg_Style {
    // Herdadas.
    Svg_Paint fill;
    Svg_Paint stroke;
    f32 fill_opacity;
    f32 stroke_opacity;
    Raster_FillRule fill_rule;
    Svg_Length stroke_width;
    Raster_Join join;
    Raster_Cap cap;
    f32 miter_limit;
    Svg_Length dashes[SVG_MAX_DASHES];
    u32 dash_count; // 0: contínuo
    Svg_Length dash_offset;
    f32 font_size; // px
    u16 font_weight;
    bool italic;
    Svg_Family family;
    Svg_Anchor anchor;
    Svg_Baseline baseline;
    bool visible;
    Color color;                               // a propriedade color (currentColor), já com o tema
    Str8 marker_start, marker_mid, marker_end; // os ids
    // Não herdadas.
    f32 opacity;
    bool display_none;
    Svg_Paint stop_color;
    f32 stop_opacity;
} Svg_Style;

// O estilo da raiz: os valores iniciais do SVG, menos o preenchimento (currentColor, a cor do
// texto do tema, no lugar do preto).
static Svg_Style svg_style_initial(const Svg_Theme *theme)
{
    return (Svg_Style) {
        .fill = {.kind = SVG_PAINT_CURRENT},
        .stroke = {.kind = SVG_PAINT_NONE},
        .fill_opacity = 1.0f,
        .stroke_opacity = 1.0f,
        .fill_rule = RASTER_NONZERO,
        .stroke_width = {1.0f, SVG_UNIT_PX},
        .join = RASTER_JOIN_MITER,
        .cap = RASTER_CAP_BUTT,
        .miter_limit = 4.0f,
        .font_size = 16.0f,
        .font_weight = 400,
        .visible = true,
        .color = theme->current,
        .opacity = 1.0f,
        .stop_color = {.kind = SVG_PAINT_COLOR, .color = theme->invert ? 0xFFFFFFFFu : 0xFF000000u},
        .stop_opacity = 1.0f,
    };
}

static f32 svg_opacity_value(Str8 value, f32 fallback)
{
    value = str8_trim(value);
    u64 at = 0;
    f32 v = 0.0f;
    if (!svg_number(value, &at, &v)) {
        return fallback;
    }
    if (at < value.len && value.data[at] == '%') {
        v /= 100.0f;
        at++;
    }
    return at == value.len ? f32_clamp(v, 0.0f, 1.0f) : fallback;
}

// font-family: a primeira família da lista que dá para reconhecer (as genéricas e alguns nomes
// conhecidos); o resto vale a sem serifa.
static Svg_Family svg_family(Str8 value)
{
    u64 at = 0;
    while (at < value.len) {
        u64 begin = at;
        while (at < value.len && value.data[at] != ',') {
            at++;
        }
        Str8 name = str8_trim(str8_substr(value, begin, at));
        at++;
        if (name.len >= 2 && (name.data[0] == '"' || name.data[0] == '\'')) {
            name = str8_substr(name, 1, name.len - 1);
        }
        static const struct {
            const char *name;
            Svg_Family family;
        } known[] = {
            {"monospace", SVG_FAMILY_MONO},      {"courier", SVG_FAMILY_MONO},
            {"courier new", SVG_FAMILY_MONO},    {"consolas", SVG_FAMILY_MONO},
            {"menlo", SVG_FAMILY_MONO},          {"monaco", SVG_FAMILY_MONO},
            {"jetbrains mono", SVG_FAMILY_MONO}, {"serif", SVG_FAMILY_SERIF},
            {"times", SVG_FAMILY_SERIF},         {"times new roman", SVG_FAMILY_SERIF},
            {"georgia", SVG_FAMILY_SERIF},       {"literata", SVG_FAMILY_SERIF},
            {"sans-serif", SVG_FAMILY_SANS},     {"arial", SVG_FAMILY_SANS},
            {"helvetica", SVG_FAMILY_SANS},      {"inter", SVG_FAMILY_SANS},
            {"system-ui", SVG_FAMILY_SANS},
        };
        for (u32 i = 0; i < ARRAY_COUNT(known); i++) {
            if (svg_equal_nocase(name, known[i].name)) {
                return known[i].family;
            }
        }
    }
    return SVG_FAMILY_SANS;
}

static void svg_font_size(Svg_Style *s, const Svg_Style *parent, Str8 value)
{
    static const struct {
        const char *name;
        f32 size;
    } keywords[] = {
        {"xx-small", 9.0f}, {"x-small", 10.0f}, {"small", 13.0f},    {"medium", 16.0f},
        {"large", 18.0f},   {"x-large", 24.0f}, {"xx-large", 32.0f},
    };
    for (u32 i = 0; i < ARRAY_COUNT(keywords); i++) {
        if (svg_equal_nocase(value, keywords[i].name)) {
            s->font_size = keywords[i].size;
            return;
        }
    }
    if (svg_equal_nocase(value, "smaller")) {
        s->font_size = parent->font_size / 1.2f;
        return;
    }
    if (svg_equal_nocase(value, "larger")) {
        s->font_size = parent->font_size * 1.2f;
        return;
    }
    Svg_Length length;
    if (svg_length(value, &length)) {
        f32 size = svg_length_px(length, parent->font_size, parent->font_size);
        if (size >= 0.0f && size <= 10000.0f) {
            s->font_size = size;
        }
    }
}

static void svg_font_weight(Svg_Style *s, const Svg_Style *parent, Str8 value)
{
    if (svg_equal_nocase(value, "normal")) {
        s->font_weight = 400;
    } else if (svg_equal_nocase(value, "bold")) {
        s->font_weight = 700;
    } else if (svg_equal_nocase(value, "bolder")) {
        s->font_weight = parent->font_weight < 600 ? 700 : 900;
    } else if (svg_equal_nocase(value, "lighter")) {
        s->font_weight = parent->font_weight > 500 ? 400 : 100;
    } else {
        f32 weight = 0.0f;
        if (svg_number_only(value, &weight) && weight >= 1.0f && weight <= 1000.0f) {
            s->font_weight = (u16) weight;
        }
    }
}

// font: [estilo] [peso] tamanho[/entrelinha] família (o resumo do CSS, no que o desenho usa).
static void svg_font_shorthand(Svg_Style *s, const Svg_Style *parent, Str8 value)
{
    u64 at = 0;
    while (at < value.len) {
        while (at < value.len && svg_is_space(value.data[at])) {
            at++;
        }
        u64 begin = at;
        while (at < value.len && !svg_is_space(value.data[at])) {
            at++;
        }
        Str8 word = str8_substr(value, begin, at);
        if (word.len == 0) {
            break;
        }
        if (svg_equal_nocase(word, "italic") || svg_equal_nocase(word, "oblique")) {
            s->italic = true;
            continue;
        }
        if (svg_equal_nocase(word, "bold") || svg_equal_nocase(word, "bolder") ||
            svg_equal_nocase(word, "lighter") ||
            (word.data[0] >= '1' && word.data[0] <= '9' && word.len == 3 && word.data[1] == '0')) {
            svg_font_weight(s, parent, word);
            continue;
        }
        if (svg_equal_nocase(word, "normal")) {
            continue;
        }
        // O tamanho (sem a entrelinha) e, depois dele, a família.
        u64 slash = 0;
        while (slash < word.len && word.data[slash] != '/') {
            slash++;
        }
        svg_font_size(s, parent, str8_prefix(word, slash));
        s->family = svg_family(str8_trim(str8_skip(value, at)));
        return;
    }
}

// O valor de uma propriedade (de um atributo de apresentação, de uma regra ou do style).
static void svg_style_set(const Svg_Context *c, Svg_Style *s, const Svg_Style *parent,
                          Str8 property, Str8 value)
{
    value = str8_trim(value);
    bool inherit = svg_equal_nocase(value, "inherit");
    Svg_Paint paint;
    if (str8_equal(property, S8("fill"))) {
        if (inherit) {
            s->fill = parent->fill;
        } else if (svg_paint_parse(c, value, &paint)) {
            s->fill = paint;
        }
    } else if (str8_equal(property, S8("stroke"))) {
        if (inherit) {
            s->stroke = parent->stroke;
        } else if (svg_paint_parse(c, value, &paint)) {
            s->stroke = paint;
        }
    } else if (str8_equal(property, S8("color"))) {
        if (inherit || svg_equal_nocase(value, "currentcolor")) {
            s->color = parent->color;
        } else if (svg_color_paint(c, value, &paint) && paint.kind == SVG_PAINT_COLOR) {
            s->color = paint.color;
        }
    } else if (str8_equal(property, S8("fill-opacity"))) {
        s->fill_opacity =
            inherit ? parent->fill_opacity : svg_opacity_value(value, s->fill_opacity);
    } else if (str8_equal(property, S8("stroke-opacity"))) {
        s->stroke_opacity =
            inherit ? parent->stroke_opacity : svg_opacity_value(value, s->stroke_opacity);
    } else if (str8_equal(property, S8("opacity"))) {
        s->opacity = inherit ? parent->opacity : svg_opacity_value(value, s->opacity);
    } else if (str8_equal(property, S8("fill-rule"))) {
        if (inherit) {
            s->fill_rule = parent->fill_rule;
        } else if (svg_equal_nocase(value, "evenodd")) {
            s->fill_rule = RASTER_EVENODD;
        } else if (svg_equal_nocase(value, "nonzero")) {
            s->fill_rule = RASTER_NONZERO;
        }
    } else if (str8_equal(property, S8("stroke-width"))) {
        Svg_Length length;
        if (inherit) {
            s->stroke_width = parent->stroke_width;
        } else if (svg_length(value, &length) && length.value >= 0.0f) {
            s->stroke_width = length;
        }
    } else if (str8_equal(property, S8("stroke-linecap"))) {
        if (inherit) {
            s->cap = parent->cap;
        } else if (svg_equal_nocase(value, "round")) {
            s->cap = RASTER_CAP_ROUND;
        } else if (svg_equal_nocase(value, "square")) {
            s->cap = RASTER_CAP_SQUARE;
        } else if (svg_equal_nocase(value, "butt")) {
            s->cap = RASTER_CAP_BUTT;
        }
    } else if (str8_equal(property, S8("stroke-linejoin"))) {
        if (inherit) {
            s->join = parent->join;
        } else if (svg_equal_nocase(value, "round")) {
            s->join = RASTER_JOIN_ROUND;
        } else if (svg_equal_nocase(value, "bevel")) {
            s->join = RASTER_JOIN_BEVEL;
        } else if (svg_equal_nocase(value, "miter") || svg_equal_nocase(value, "miter-clip") ||
                   svg_equal_nocase(value, "arcs")) {
            s->join = RASTER_JOIN_MITER;
        }
    } else if (str8_equal(property, S8("stroke-miterlimit"))) {
        f32 limit = 0.0f;
        if (inherit) {
            s->miter_limit = parent->miter_limit;
        } else if (svg_number_only(value, &limit) && limit >= 1.0f) {
            s->miter_limit = limit;
        }
    } else if (str8_equal(property, S8("stroke-dasharray"))) {
        if (inherit) {
            memcpy(s->dashes, parent->dashes, sizeof(s->dashes));
            s->dash_count = parent->dash_count;
        } else if (svg_equal_nocase(value, "none")) {
            s->dash_count = 0;
        } else {
            Svg_Length dashes[SVG_MAX_DASHES];
            u32 count = 0;
            u64 at = 0;
            bool valid = true;
            while (valid && at < value.len) {
                svg_skip_separator(value, &at);
                if (at >= value.len) {
                    break;
                }
                valid = count < SVG_MAX_DASHES && svg_length_at(value, &at, &dashes[count]) &&
                        dashes[count].value >= 0.0f;
                count++;
            }
            if (valid) {
                memcpy(s->dashes, dashes, sizeof(Svg_Length) * count);
                s->dash_count = count;
            }
        }
    } else if (str8_equal(property, S8("stroke-dashoffset"))) {
        Svg_Length length;
        if (inherit) {
            s->dash_offset = parent->dash_offset;
        } else if (svg_length(value, &length)) {
            s->dash_offset = length;
        }
    } else if (str8_equal(property, S8("font-size"))) {
        if (inherit) {
            s->font_size = parent->font_size;
        } else {
            svg_font_size(s, parent, value);
        }
    } else if (str8_equal(property, S8("font-weight"))) {
        if (inherit) {
            s->font_weight = parent->font_weight;
        } else {
            svg_font_weight(s, parent, value);
        }
    } else if (str8_equal(property, S8("font-style"))) {
        s->italic = inherit
                        ? parent->italic
                        : svg_equal_nocase(value, "italic") || svg_equal_nocase(value, "oblique");
    } else if (str8_equal(property, S8("font-family"))) {
        s->family = inherit ? parent->family : svg_family(value);
    } else if (str8_equal(property, S8("font"))) {
        if (!inherit) {
            svg_font_shorthand(s, parent, value);
        }
    } else if (str8_equal(property, S8("text-anchor"))) {
        if (inherit) {
            s->anchor = parent->anchor;
        } else if (svg_equal_nocase(value, "middle")) {
            s->anchor = SVG_ANCHOR_MIDDLE;
        } else if (svg_equal_nocase(value, "end")) {
            s->anchor = SVG_ANCHOR_END;
        } else if (svg_equal_nocase(value, "start")) {
            s->anchor = SVG_ANCHOR_START;
        }
    } else if (str8_equal(property, S8("dominant-baseline")) ||
               str8_equal(property, S8("alignment-baseline"))) {
        if (inherit) {
            s->baseline = parent->baseline;
        } else if (svg_equal_nocase(value, "middle") || svg_equal_nocase(value, "central")) {
            s->baseline = SVG_BASELINE_MIDDLE;
        } else if (svg_equal_nocase(value, "hanging") || svg_equal_nocase(value, "text-top") ||
                   svg_equal_nocase(value, "text-before-edge") ||
                   svg_equal_nocase(value, "before-edge")) {
            s->baseline = SVG_BASELINE_HANGING;
        } else if (svg_equal_nocase(value, "text-bottom") ||
                   svg_equal_nocase(value, "text-after-edge") ||
                   svg_equal_nocase(value, "after-edge") ||
                   svg_equal_nocase(value, "ideographic")) {
            s->baseline = SVG_BASELINE_BOTTOM;
        } else if (svg_equal_nocase(value, "auto") || svg_equal_nocase(value, "alphabetic") ||
                   svg_equal_nocase(value, "baseline")) {
            s->baseline = SVG_BASELINE_ALPHABETIC;
        }
    } else if (str8_equal(property, S8("visibility"))) {
        s->visible = inherit ? parent->visible : svg_equal_nocase(value, "visible");
    } else if (str8_equal(property, S8("display"))) {
        s->display_none = inherit ? parent->display_none : svg_equal_nocase(value, "none");
    } else if (str8_equal(property, S8("marker-start")) || str8_equal(property, S8("marker-mid")) ||
               str8_equal(property, S8("marker-end")) || str8_equal(property, S8("marker"))) {
        Str8 id = {nullptr, 0};
        if (inherit) {
            // O do pai, abaixo, por propriedade.
        } else if (str8_starts_with(value, S8("url(#")) && str8_ends_with(value, S8(")"))) {
            id = str8_trim(str8_substr(value, 5, value.len - 1));
        }
        bool all = str8_equal(property, S8("marker"));
        if (all || property.data[7] == 's') {
            s->marker_start = inherit ? parent->marker_start : id;
        }
        if (all || property.data[7] == 'm') {
            s->marker_mid = inherit ? parent->marker_mid : id;
        }
        if (all || property.data[7] == 'e') {
            s->marker_end = inherit ? parent->marker_end : id;
        }
    } else if (str8_equal(property, S8("stop-color"))) {
        if (inherit) {
            s->stop_color = parent->stop_color;
        } else if (svg_color_paint(c, value, &paint)) {
            s->stop_color = paint;
        }
    } else if (str8_equal(property, S8("stop-opacity"))) {
        s->stop_opacity =
            inherit ? parent->stop_opacity : svg_opacity_value(value, s->stop_opacity);
    }
}

// As propriedades que valem como atributo de apresentação (fill="...").
static bool svg_is_presentation(Str8 name)
{
    static const char *const names[] = {
        "fill",
        "stroke",
        "color",
        "fill-opacity",
        "stroke-opacity",
        "opacity",
        "fill-rule",
        "stroke-width",
        "stroke-linecap",
        "stroke-linejoin",
        "stroke-miterlimit",
        "stroke-dasharray",
        "stroke-dashoffset",
        "font-size",
        "font-weight",
        "font-style",
        "font-family",
        "text-anchor",
        "dominant-baseline",
        "alignment-baseline",
        "visibility",
        "display",
        "marker-start",
        "marker-mid",
        "marker-end",
        "stop-color",
        "stop-opacity",
    };
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        if (str8_equal(name, str8_cstr(names[i]))) {
            return true;
        }
    }
    return false;
}

typedef struct Svg_Match {
    const Svg_Declaration *declaration;
    u32 specificity;
    u32 order;
} Svg_Match;

static int svg_match_order(const void *pa, const void *pb)
{
    const Svg_Match *a = pa;
    const Svg_Match *b = pb;
    if (a->specificity != b->specificity) {
        return a->specificity < b->specificity ? -1 : 1;
    }
    return a->order < b->order ? -1 : (a->order > b->order ? 1 : 0);
}

// O estilo calculado de `node` a partir do do pai (os valores herdados) e da cascata.
static void svg_style_compute(const Svg_Context *c, Arena *scratch, const Svg_Node *node,
                              const Svg_Style *parent, Svg_Style *out)
{
    *out = *parent;
    out->opacity = 1.0f;
    out->display_none = false;
    out->stop_color = svg_style_initial(c->theme).stop_color;
    out->stop_opacity = 1.0f;
    // 1. Os atributos de apresentação.
    for (u32 i = 0; i < node->attr_count; i++) {
        if (svg_is_presentation(node->attrs[i].name)) {
            svg_style_set(c, out, parent, node->attrs[i].name, node->attrs[i].value);
        }
    }
    // 2. As regras do <style> que casam, e 3. o style, cada um em normal e depois !important.
    TempArena temp = temp_begin(scratch);
    u32 count = 0;
    u32 capacity = 0;
    for (u32 r = 0; r < c->doc->rule_count; r++) {
        const Svg_Rule *rule = &c->doc->rules[r];
        if (svg_rule_matches(rule, node)) {
            capacity += rule->declaration_count;
        }
    }
    Svg_Match *matches = PUSH_ARRAY_NO_ZERO(temp.arena, Svg_Match, MAX(capacity, 1u));
    for (u32 r = 0; r < c->doc->rule_count && capacity > 0; r++) {
        const Svg_Rule *rule = &c->doc->rules[r];
        if (!svg_rule_matches(rule, node)) {
            continue;
        }
        for (u32 d = 0; d < rule->declaration_count; d++) {
            matches[count++] =
                (Svg_Match) {&rule->declarations[d], rule->specificity, rule->order * 1024u + d};
        }
    }
    qsort(matches, count, sizeof(Svg_Match), svg_match_order);
    u32 inline_count = 0;
    Str8 style_attr = svg_attr(node, S8("style"));
    const Svg_Declaration *inline_list =
        style_attr.len > 0 ? svg_css_declarations(temp.arena, style_attr, &inline_count) : nullptr;
    for (u32 pass = 0; pass < 2; pass++) {
        bool important = pass == 1;
        for (u32 i = 0; i < count; i++) {
            if (matches[i].declaration->important == important) {
                svg_style_set(c, out, parent, matches[i].declaration->property,
                              matches[i].declaration->value);
            }
        }
        for (u32 i = 0; i < inline_count; i++) {
            if (inline_list[i].important == important) {
                svg_style_set(c, out, parent, inline_list[i].property, inline_list[i].value);
            }
        }
    }
    temp_end(temp);
}
