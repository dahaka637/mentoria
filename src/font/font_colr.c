// font_colr.c — glifos coloridos: as tabelas COLR (versões 0 e 1) e CPAL (a paleta 0), desenhadas
// na pintura do raster (raster.h, "Pintura").
//
// Versão 0: o glifo é uma pilha de camadas, cada uma um contorno numa cor chapada. Versão 1: o
// glifo é um grafo de pinturas — camadas, cores, degradês (linear, radial e cônico), contornos que
// recortam o que vem dentro deles, transformações e a composição de duas superfícies por um dos 28
// modos — desenhado como o algoritmo da especificação ("COLR version 1 rendering algorithm"): as
// folhas pintam por cima (source over) através da interseção dos contornos em volta delas; a
// composição pinta o fundo e a fonte em superfícies próprias, compõe uma na outra e põe o
// resultado por cima. A superfície é a caixa do glifo (a ClipBox; sem ela, a dos contornos que o
// grafo usa), na escala pedida, com y para baixo. Os formatos Var valem pelo valor base: as
// fontes do app são estáticas, sem variação a aplicar.
//
// As tabelas são entrada não confiável: toda leitura é verificada (font_u*), a profundidade e o
// número de pinturas visitadas são limitados (um grafo com ciclo, como um PaintColrGlyph que leva
// a si mesmo, ou grande demais, para de desenhar no limite), e o que não é reconhecido não desenha
// nada (o modo de composição desconhecido vira CLEAR, como a especificação manda).

#define FONT_COLR_MAX_DEPTH  64u    // pinturas uma dentro da outra
#define FONT_COLR_MAX_VISITS 65536u // pinturas visitadas num glifo
#define FONT_COLR_MAX_STOPS  256u   // paradas de um degradê (as do fim ficam de fora)

// Os formatos das pinturas da versão 1 (o Var de cada um é o número seguinte).
enum : u32 {
    FONT_PAINT_COLR_LAYERS = 1,
    FONT_PAINT_SOLID = 2,
    FONT_PAINT_LINEAR = 4,
    FONT_PAINT_RADIAL = 6,
    FONT_PAINT_SWEEP = 8,
    FONT_PAINT_GLYPH = 10,
    FONT_PAINT_COLR_GLYPH = 11,
    FONT_PAINT_TRANSFORM = 12,
    FONT_PAINT_TRANSLATE = 14,
    FONT_PAINT_SCALE = 16,
    FONT_PAINT_SCALE_AROUND = 18,
    FONT_PAINT_SCALE_UNIFORM = 20,
    FONT_PAINT_SCALE_UNIFORM_AROUND = 22,
    FONT_PAINT_ROTATE = 24,
    FONT_PAINT_ROTATE_AROUND = 26,
    FONT_PAINT_SKEW = 28,
    FONT_PAINT_SKEW_AROUND = 30,
    FONT_PAINT_COMPOSITE = 32,
};

static u32 font_u24(Str8 data, u64 at)
{
    return (u32) font_u8(data, at) << 16u | (u32) font_u16(data, at + 1);
}

static f32 font_fixed(Str8 data, u64 at) { return (f32) (i32) font_u32(data, at) / 65536.0f; }

// ---- Carga
// ---------------------------------------------------------------------------------------

static void font_colr_load(Font_Face *face, Arena *arena, Str8 colr, Str8 cpal)
{
    // CPAL: numPaletteEntries em 2, numPalettes em 4, numColorRecords em 6,
    // colorRecordsArrayOffset em 8 e o primeiro registro de cada paleta a partir de 12; as cores em
    // BGRA.
    if (cpal.len >= 14) {
        u32 entries = font_u16(cpal, 2);
        u32 palettes = font_u16(cpal, 4);
        u32 records = font_u16(cpal, 6);
        u64 array = font_u32(cpal, 8);
        u32 first = font_u16(cpal, 12);
        if (palettes > 0 && entries > 0 && (u64) first + entries <= records &&
            font_fits(cpal, array, 4 * (u64) records)) {
            Color *palette = PUSH_ARRAY_NO_ZERO(arena, Color, entries);
            for (u32 i = 0; i < entries; i++) {
                u64 at = array + 4 * ((u64) first + i);
                palette[i] = color_rgba(font_u8(cpal, at + 2), font_u8(cpal, at + 1),
                                        font_u8(cpal, at), font_u8(cpal, at + 3));
            }
            face->palette = palette;
            face->palette_count = entries;
        }
    }

    // COLR 0: numBaseGlyphRecords em 2, baseGlyphRecordsOffset em 4, layerRecordsOffset em 8,
    // numLayerRecords em 12. Versão 1: baseGlyphListOffset, layerListOffset e clipListOffset em
    // 14, 18 e 22.
    if (colr.len < 14) {
        return;
    }
    u32 version = font_u16(colr, 0);
    u32 base_count = font_u16(colr, 2);
    u64 base_offset = font_u32(colr, 4);
    u64 layer_offset = font_u32(colr, 8);
    u32 layer_count = font_u16(colr, 12);
    if (base_count > 0 && font_fits(colr, base_offset, 6 * (u64) base_count) &&
        font_fits(colr, layer_offset, 4 * (u64) layer_count)) {
        face->colr_v0_bases = font_slice(colr, base_offset, 6 * (u64) base_count);
        face->colr_v0_base_count = base_count;
        face->colr_v0_layers = font_slice(colr, layer_offset, 4 * (u64) layer_count);
        face->colr_v0_layer_count = layer_count;
    }
    if (version < 1 || colr.len < 34) {
        return;
    }
    u64 list_offset = font_u32(colr, 14);
    u64 layers_offset = font_u32(colr, 18);
    u64 clips_offset = font_u32(colr, 22);
    if (list_offset != 0) {
        Str8 list = font_tail(colr, list_offset);
        u32 count = font_u32(list, 0);
        if (font_fits(list, 4, 6 * (u64) count)) {
            face->colr_bases = list;
            face->colr_base_count = count;
        }
    }
    if (layers_offset != 0) {
        Str8 list = font_tail(colr, layers_offset);
        u32 count = font_u32(list, 0);
        if (font_fits(list, 4, 4 * (u64) count)) {
            face->colr_layers = list;
            face->colr_layer_count = count;
        }
    }
    if (clips_offset != 0) {
        Str8 list = font_tail(colr, clips_offset);
        u32 count = font_u32(list, 1);
        if (font_u8(list, 0) == 1 && font_fits(list, 5, 7 * (u64) count)) {
            face->colr_clips = list;
            face->colr_clip_count = count;
        }
    }
}

// ---- Consultas
// -----------------------------------------------------------------------------------

// A pintura da versão 1 do glifo (a fatia a partir dela), vazia se ele não está na BaseGlyphList.
// Registros de 6 bytes a partir de 4: glyphID e o deslocamento (32 bits) desde a lista.
static Str8 font_colr_base_paint(const Font_Face *face, u32 glyph)
{
    u32 lo = 0;
    u32 hi = face->colr_base_count;
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        u32 at = font_u16(face->colr_bases, 4 + 6 * (u64) mid);
        if (at == glyph) {
            return font_tail(face->colr_bases, font_u32(face->colr_bases, 4 + 6 * (u64) mid + 2));
        }
        if (at < glyph) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return (Str8) {nullptr, 0};
}

// As camadas da versão 0 do glifo: true com a primeira e quantas.
static bool font_colr_v0_find(const Font_Face *face, u32 glyph, u32 *first, u32 *count)
{
    u32 lo = 0;
    u32 hi = face->colr_v0_base_count;
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        u64 at = 6 * (u64) mid;
        u32 base = font_u16(face->colr_v0_bases, at);
        if (base == glyph) {
            *first = font_u16(face->colr_v0_bases, at + 2);
            *count = font_u16(face->colr_v0_bases, at + 4);
            return *count > 0;
        }
        if (base < glyph) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return false;
}

static bool font_colr_has(const Font_Face *face, u32 glyph)
{
    if (face->colr_base_count == 0 && face->colr_v0_base_count == 0) {
        return false;
    }
    u32 first, count;
    return font_colr_base_paint(face, glyph).len > 0 ||
           font_colr_v0_find(face, glyph, &first, &count);
}

bool font_glyph_is_color(const Font_Face *face, u32 glyph)
{
    ASSERT(face != nullptr);
    face = font_resolve(face, &glyph);
    return font_colr_has(face, glyph);
}

// A ClipBox do glifo (unidades da fonte, y para cima). Registros de 7 bytes a partir de 5:
// startGlyphID, endGlyphID e o deslocamento (24 bits) da caixa desde a lista; a caixa: o formato
// (1, ou 2 com variação) e xMin, yMin, xMax, yMax.
static bool font_colr_clip_box(const Font_Face *face, u32 glyph, Rect *box)
{
    u32 lo = 0;
    u32 hi = face->colr_clip_count;
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        u64 at = 5 + 7 * (u64) mid;
        u32 start = font_u16(face->colr_clips, at);
        u32 end = font_u16(face->colr_clips, at + 2);
        if (glyph < start) {
            hi = mid;
        } else if (glyph > end) {
            lo = mid + 1;
        } else {
            Str8 clip = font_tail(face->colr_clips, font_u24(face->colr_clips, at + 4));
            u32 format = font_u8(clip, 0);
            if ((format != 1 && format != 2) || clip.len < 9) {
                return false;
            }
            *box =
                (Rect) {font_i16(clip, 1), font_i16(clip, 3), font_i16(clip, 5), font_i16(clip, 7)};
            return box->x1 > box->x0 && box->y1 > box->y0;
        }
    }
    return false;
}

// A cor de um índice da paleta com o alfa (F2DOT14) multiplicado; 0xFFFF é a cor do texto.
static Color font_colr_color(const Font_Face *face, u32 index, f32 alpha, Color foreground,
                             bool *used_foreground)
{
    Color base;
    if (index == 0xFFFFu) {
        base = foreground;
        *used_foreground = true;
    } else if (index < face->palette_count) {
        base = face->palette[index];
    } else {
        return 0; // fora da paleta: transparente
    }
    f32 a = (f32) color_a(base) * f32_clamp(alpha, 0.0f, 1.0f);
    return (base & 0x00FFFFFFu) | (Color) (u32) (a + 0.5f) << 24u;
}

// ---- Caixa sem ClipBox
// ---------------------------------------------------------------------------

typedef struct Font_ColrBounds {
    const Font_Face *face;
    Rect box;       // unidades da fonte; vazia (x0 > x1) até o primeiro contorno
    bool unbounded; // alguma folha sem contorno em volta
    u32 depth;
    u32 visits;
} Font_ColrBounds;

static void font_colr_bounds_glyph(Font_ColrBounds *b, u32 glyph, Raster_Affine m)
{
    Str8 data = font_glyph_data(b->face, glyph);
    if (data.len < 10) {
        return;
    }
    // A caixa declarada no cabeçalho do glifo: xMin, yMin, xMax, yMax em 2, 4, 6 e 8.
    f32 x0 = font_i16(data, 2), y0 = font_i16(data, 4), x1 = font_i16(data, 6),
        y1 = font_i16(data, 8);
    V2 corners[4] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
    for (u32 i = 0; i < 4; i++) {
        V2 p = raster_affine_apply(m, corners[i]);
        if (isfinite(p.x) && isfinite(p.y)) {
            b->box.x0 = MIN(b->box.x0, p.x);
            b->box.y0 = MIN(b->box.y0, p.y);
            b->box.x1 = MAX(b->box.x1, p.x);
            b->box.y1 = MAX(b->box.y1, p.y);
        }
    }
}

static Raster_Affine font_colr_transform(Str8 paint, u32 format, Str8 *child);

static void font_colr_bounds_walk(Font_ColrBounds *b, Str8 paint, Raster_Affine m)
{
    if (b->depth >= FONT_COLR_MAX_DEPTH || ++b->visits > FONT_COLR_MAX_VISITS) {
        return;
    }
    b->depth++;
    u32 format = font_u8(paint, 0);
    switch (format) {
    case FONT_PAINT_COLR_LAYERS: {
        u32 count = font_u8(paint, 1);
        u64 first = font_u32(paint, 2);
        for (u32 i = 0; i < count && first + i < b->face->colr_layer_count; i++) {
            Str8 layers = b->face->colr_layers;
            font_colr_bounds_walk(b, font_tail(layers, font_u32(layers, 4 + 4 * (first + i))), m);
        }
        break;
    }
    case FONT_PAINT_GLYPH:
        font_colr_bounds_glyph(b, font_u16(paint, 4), m);
        break;
    case FONT_PAINT_COLR_GLYPH:
        font_colr_bounds_walk(b, font_colr_base_paint(b->face, font_u16(paint, 1)), m);
        break;
    case FONT_PAINT_COMPOSITE:
        font_colr_bounds_walk(b, font_tail(paint, font_u24(paint, 1)), m);
        font_colr_bounds_walk(b, font_tail(paint, font_u24(paint, 5)), m);
        break;
    case FONT_PAINT_SOLID:
    case FONT_PAINT_SOLID + 1:
    case FONT_PAINT_LINEAR:
    case FONT_PAINT_LINEAR + 1:
    case FONT_PAINT_RADIAL:
    case FONT_PAINT_RADIAL + 1:
    case FONT_PAINT_SWEEP:
    case FONT_PAINT_SWEEP + 1:
        b->unbounded = true;
        break;
    default:
        if (format >= FONT_PAINT_TRANSFORM && format <= FONT_PAINT_SKEW_AROUND + 1) {
            Str8 child;
            Raster_Affine local = font_colr_transform(paint, format, &child);
            font_colr_bounds_walk(b, child, raster_affine_multiply(m, local));
        }
        break;
    }
    b->depth--;
}

// ---- Transformações
// ------------------------------------------------------------------------------

static Raster_Affine font_affine_translate(f32 dx, f32 dy)
{
    return (Raster_Affine) {1.0f, 0.0f, 0.0f, 1.0f, dx, dy};
}

// `local` em volta do centro (cx, cy): leva o centro à origem, aplica, e volta.
static Raster_Affine font_affine_around(Raster_Affine local, f32 cx, f32 cy)
{
    return raster_affine_multiply(font_affine_translate(cx, cy),
                                  raster_affine_multiply(local, font_affine_translate(-cx, -cy)));
}

// O seno e o cosseno do ângulo de `half_turns` meias-voltas (180° por unidade, como os ângulos da
// COLR): exatos nos múltiplos de 90° (o ângulo da fonte é exato; π/2 em f32 não é, e o cosseno de
// 90° sairia 4·10⁻⁸, o que alarga a caixa em uma coluna).
static void font_colr_sincos(f32 half_turns, f32 *sine, f32 *cosine)
{
    f32 quarters = half_turns * 2.0f;
    if (quarters == floorf(quarters) && fabsf(quarters) < 1e6f) {
        static const f32 exact[4][2] = {{0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, -1.0f}, {-1.0f, 0.0f}};
        i64 q = ((i64) quarters % 4 + 4) % 4;
        *sine = exact[q][0];
        *cosine = exact[q][1];
        return;
    }
    f32_sincos(half_turns * F32_PI, sine, cosine);
}

// A transformação de uma pintura de transformação (formatos 12 a 31) e, em *child, a pintura de
// dentro dela. Os ângulos em F2DOT14 valem 180° por unidade, anti-horários (y para cima).
static Raster_Affine font_colr_transform(Str8 paint, u32 format, Str8 *child)
{
    *child = font_tail(paint, font_u24(paint, 1));
    u32 base = format & ~1u; // o Var tem o mesmo formato mais um
    f32 a = font_f2dot14(paint, 4);
    f32 b = font_f2dot14(paint, 6);
    switch (base) {
    case FONT_PAINT_TRANSFORM: {
        // Affine2x3 (Fixed): xx, yx, xy, yy, dx, dy.
        Str8 m = font_tail(paint, font_u24(paint, 4));
        return (Raster_Affine) {font_fixed(m, 0),  font_fixed(m, 4),  font_fixed(m, 8),
                                font_fixed(m, 12), font_fixed(m, 16), font_fixed(m, 20)};
    }
    case FONT_PAINT_TRANSLATE:
        return font_affine_translate(font_i16(paint, 4), font_i16(paint, 6));
    case FONT_PAINT_SCALE:
        return (Raster_Affine) {a, 0.0f, 0.0f, b, 0.0f, 0.0f};
    case FONT_PAINT_SCALE_AROUND:
        return font_affine_around((Raster_Affine) {a, 0.0f, 0.0f, b, 0.0f, 0.0f},
                                  font_i16(paint, 8), font_i16(paint, 10));
    case FONT_PAINT_SCALE_UNIFORM:
        return (Raster_Affine) {a, 0.0f, 0.0f, a, 0.0f, 0.0f};
    case FONT_PAINT_SCALE_UNIFORM_AROUND:
        return font_affine_around((Raster_Affine) {a, 0.0f, 0.0f, a, 0.0f, 0.0f},
                                  font_i16(paint, 6), font_i16(paint, 8));
    case FONT_PAINT_ROTATE:
    case FONT_PAINT_ROTATE_AROUND: {
        f32 s, c;
        font_colr_sincos(a, &s, &c);
        Raster_Affine rotation = {c, s, -s, c, 0.0f, 0.0f};
        if (base == FONT_PAINT_ROTATE) {
            return rotation;
        }
        return font_affine_around(rotation, font_i16(paint, 6), font_i16(paint, 8));
    }
    case FONT_PAINT_SKEW:
    case FONT_PAINT_SKEW_AROUND: {
        f32 sx, cx, sy, cy;
        font_colr_sincos(a, &sx, &cx);
        font_colr_sincos(b, &sy, &cy);
        Raster_Affine skew = {1.0f, sy / cy, -sx / cx, 1.0f, 0.0f, 0.0f};
        if (base == FONT_PAINT_SKEW) {
            return skew;
        }
        return font_affine_around(skew, font_i16(paint, 8), font_i16(paint, 10));
    }
    default:
        *child = (Str8) {nullptr, 0};
        return raster_affine_identity();
    }
}

// ---- Pintura
// -------------------------------------------------------------------------------------

// O recorte em vigor: a máscara do trecho `area` da superfície (a interseção dos contornos em
// volta, só na caixa deles: uma camada pequena não custa a superfície inteira) ou, sem máscara, a
// superfície inteira.
typedef struct Font_ColrClip {
    const u8 *mask; // largura × altura de area; nullptr = sem recorte
    RectI area;     // px da superfície
} Font_ColrClip;

typedef struct Font_ColrPainter {
    const Font_Face *face;
    Arena *arena;   // rascunho: máscaras e superfícies, desfeitas na volta de cada pintura
    Bitmap surface; // onde as folhas pintam (troca dentro de uma composição)
    Color foreground;
    bool used_foreground;
    u32 depth;
    u32 visits;
    u32 active[FONT_COLR_MAX_DEPTH]; // os PaintColrGlyph em curso (contra ciclos)
    u32 active_count;
} Font_ColrPainter;

// O recorte do contorno do glifo pela transformação dentro de `clip`, em *out, na caixa do
// contorno; false se o glifo não tem contorno ou ele fica fora do recorte (nada a pintar).
static bool font_colr_glyph_mask(Font_ColrPainter *p, u32 glyph, Raster_Affine m,
                                 const Font_ColrClip *clip, Font_ColrClip *out)
{
    Font_Outline outline;
    if (!font_outline_decode(p->face, glyph, p->arena, &outline) || outline.point_count == 0) {
        return false;
    }
    Raster_Path path;
    raster_path_begin(&path, p->arena, FONT_FLATTEN_TOLERANCE);
    font_outline_emit(&outline, &path, m);
    Rect box = raster_path_bounds(&path);
    f32 x0 = MAX(floorf(box.x0), (f32) clip->area.x0);
    f32 y0 = MAX(floorf(box.y0), (f32) clip->area.y0);
    f32 x1 = MIN(ceilf(box.x1), (f32) clip->area.x1);
    f32 y1 = MIN(ceilf(box.y1), (f32) clip->area.y1);
    if (!(x1 > x0 && y1 > y0)) {
        return false;
    }
    RectI area = {(i32) x0, (i32) y0, (i32) x1, (i32) y1};
    i32 w = area.x1 - area.x0;
    i32 h = area.y1 - area.y0;
    u8 *mask = PUSH_ARRAY_NO_ZERO(p->arena, u8, (u64) w * (u64) h);
    raster_fill_area(&path, mask, area, w, RASTER_NONZERO);
    if (clip->mask != nullptr) {
        i32 clip_width = clip->area.x1 - clip->area.x0;
        for (i32 y = 0; y < h; y++) {
            const u8 *outer = clip->mask + (i64) (y + area.y0 - clip->area.y0) * clip_width +
                              (area.x0 - clip->area.x0);
            u8 *row = mask + (i64) y * w;
            for (i32 x = 0; x < w; x++) {
                row[x] = (u8) (((u32) row[x] * outer[x] + 127u) / 255u);
            }
        }
    }
    *out = (Font_ColrClip) {mask, area};
    return true;
}

// As paradas da ColorLine (stopOffset, paletteIndex, alpha; mais varIndexBase na VarColorLine),
// em ordem de offset (a ordem da fonte entre iguais).
static u32 font_colr_stops(Font_ColrPainter *p, Str8 line, bool var, Raster_Stop *stops,
                           Raster_Extend *extend)
{
    u32 extend_value = font_u8(line, 0);
    *extend = extend_value == 1 ? RASTER_EXTEND_REPEAT
                                : (extend_value == 2 ? RASTER_EXTEND_REFLECT : RASTER_EXTEND_PAD);
    u32 count = MIN((u32) font_u16(line, 1), FONT_COLR_MAX_STOPS);
    u64 size = var ? 10 : 6;
    u32 n = 0;
    for (u32 i = 0; i < count; i++) {
        u64 at = 3 + size * i;
        if (!font_fits(line, at, size)) {
            break;
        }
        Raster_Stop stop = {
            .offset = font_f2dot14(line, at),
            .color = font_colr_color(p->face, font_u16(line, at + 2), font_f2dot14(line, at + 4),
                                     p->foreground, &p->used_foreground),
        };
        // Inserção estável: fica depois das de offset igual.
        u32 k = n;
        while (k > 0 && stops[k - 1].offset > stop.offset) {
            stops[k] = stops[k - 1];
            k--;
        }
        stops[k] = stop;
        n++;
    }
    return n;
}

static void font_colr_fill(Font_ColrPainter *p, const Raster_Paint *paint,
                           const Font_ColrClip *clip)
{
    raster_paint_fill(p->surface, clip->mask, clip->area, clip->area.x1 - clip->area.x0, paint);
}

// Um degradê (formatos 4 a 9) pela transformação m, através de clip.
static void font_colr_gradient(Font_ColrPainter *p, Str8 paint, u32 format, Raster_Affine m,
                               const Font_ColrClip *clip)
{
    bool var = (format & 1u) != 0;
    Raster_Stop stops[FONT_COLR_MAX_STOPS];
    Raster_Paint fill = {.transform = m};
    fill.stops = stops;
    fill.stop_count =
        font_colr_stops(p, font_tail(paint, font_u24(paint, 1)), var, stops, &fill.extend);
    switch (format & ~1u) {
    case FONT_PAINT_LINEAR: {
        // As cores correm de p0 a p1 em linhas paralelas a p0p2: o mesmo que de p0 a p3, a
        // projeção de p0p1 na perpendicular a p0p2.
        V2 p0 = {font_i16(paint, 4), font_i16(paint, 6)};
        V2 p1 = {font_i16(paint, 8), font_i16(paint, 10)};
        V2 p2 = {font_i16(paint, 12), font_i16(paint, 14)};
        V2 perpendicular = {-(p2.y - p0.y), p2.x - p0.x};
        f32 length_sq = perpendicular.x * perpendicular.x + perpendicular.y * perpendicular.y;
        V2 v = v2_sub(p1, p0);
        f32 along = v.x * perpendicular.x + v.y * perpendicular.y;
        if (length_sq == 0.0f || (v.x == 0.0f && v.y == 0.0f) || along == 0.0f) {
            return; // mal formado: não se desenha
        }
        fill.kind = RASTER_PAINT_LINEAR;
        fill.p0 = p0;
        fill.p1 = v2_add(p0, v2_scale(perpendicular, along / length_sq));
        break;
    }
    case FONT_PAINT_RADIAL:
        fill.kind = RASTER_PAINT_RADIAL;
        fill.p0 = (V2) {font_i16(paint, 4), font_i16(paint, 6)};
        fill.r0 = font_u16(paint, 8);
        fill.p1 = (V2) {font_i16(paint, 10), font_i16(paint, 12)};
        fill.r1 = font_u16(paint, 14);
        break;
    case FONT_PAINT_SWEEP:
        // Os ângulos com o viés de 1,0: (valor + 1)·180°.
        fill.kind = RASTER_PAINT_SWEEP;
        fill.p0 = (V2) {font_i16(paint, 4), font_i16(paint, 6)};
        fill.start = (font_f2dot14(paint, 8) + 1.0f) * 180.0f;
        fill.end = (font_f2dot14(paint, 10) + 1.0f) * 180.0f;
        break;
    default:
        return;
    }
    font_colr_fill(p, &fill, clip);
}

static void font_colr_paint(Font_ColrPainter *p, Str8 paint, Raster_Affine m,
                            const Font_ColrClip *clip)
{
    if (p->depth >= FONT_COLR_MAX_DEPTH || ++p->visits > FONT_COLR_MAX_VISITS || paint.len == 0) {
        return;
    }
    p->depth++;
    u32 format = font_u8(paint, 0);
    switch (format) {
    case FONT_PAINT_COLR_LAYERS: {
        // numLayers (8 bits) e firstLayerIndex (32 bits): as camadas da LayerList, de baixo para
        // cima, por cima umas das outras.
        u32 count = font_u8(paint, 1);
        u64 first = font_u32(paint, 2);
        for (u32 i = 0; i < count && first + i < p->face->colr_layer_count; i++) {
            Str8 layers = p->face->colr_layers;
            font_colr_paint(p, font_tail(layers, font_u32(layers, 4 + 4 * (first + i))), m, clip);
        }
        break;
    }
    case FONT_PAINT_SOLID:
    case FONT_PAINT_SOLID + 1: {
        Raster_Paint fill = {
            .kind = RASTER_PAINT_SOLID,
            .color = font_colr_color(p->face, font_u16(paint, 1), font_f2dot14(paint, 3),
                                     p->foreground, &p->used_foreground),
        };
        font_colr_fill(p, &fill, clip);
        break;
    }
    case FONT_PAINT_LINEAR:
    case FONT_PAINT_LINEAR + 1:
    case FONT_PAINT_RADIAL:
    case FONT_PAINT_RADIAL + 1:
    case FONT_PAINT_SWEEP:
    case FONT_PAINT_SWEEP + 1:
        font_colr_gradient(p, paint, format, m, clip);
        break;
    case FONT_PAINT_GLYPH: {
        TempArena temp = temp_begin(p->arena);
        Font_ColrClip inner;
        if (font_colr_glyph_mask(p, font_u16(paint, 4), m, clip, &inner)) {
            font_colr_paint(p, font_tail(paint, font_u24(paint, 1)), m, &inner);
        }
        temp_end(temp);
        break;
    }
    case FONT_PAINT_COLR_GLYPH: {
        u32 glyph = font_u16(paint, 1);
        bool cycle = false;
        for (u32 i = 0; i < p->active_count; i++) {
            cycle = cycle || p->active[i] == glyph;
        }
        if (!cycle && p->active_count < FONT_COLR_MAX_DEPTH) {
            p->active[p->active_count++] = glyph;
            font_colr_paint(p, font_colr_base_paint(p->face, glyph), m, clip);
            p->active_count--;
        }
        break;
    }
    case FONT_PAINT_COMPOSITE: {
        // sourcePaintOffset (24), compositeMode (8), backdropPaintOffset (24).
        u32 mode = font_u8(paint, 4);
        TempArena temp = temp_begin(p->arena);
        Bitmap saved = p->surface;
        i32 w = saved.width;
        i32 h = saved.height;
        Bitmap backdrop = {PUSH_ARRAY(p->arena, u32, (u64) w * (u64) h), w, h, w, 0};
        Bitmap source = {PUSH_ARRAY(p->arena, u32, (u64) w * (u64) h), w, h, w, 0};
        p->surface = backdrop;
        font_colr_paint(p, font_tail(paint, font_u24(paint, 5)), m, clip);
        p->surface = source;
        font_colr_paint(p, font_tail(paint, font_u24(paint, 1)), m, clip);
        p->surface = saved;
        raster_composite(
            backdrop, source,
            mode < RASTER_COMPOSITE_COUNT ? (Raster_Composite) mode : RASTER_COMPOSITE_CLEAR, 1.0f);
        raster_composite(saved, backdrop, RASTER_COMPOSITE_SRC_OVER, 1.0f);
        temp_end(temp);
        break;
    }
    default:
        if (format >= FONT_PAINT_TRANSFORM && format <= FONT_PAINT_SKEW_AROUND + 1) {
            Str8 child;
            Raster_Affine local = font_colr_transform(paint, format, &child);
            font_colr_paint(p, child, raster_affine_multiply(m, local), clip);
        }
        break; // formato desconhecido: nada
    }
    p->depth--;
}

// Pinta o glifo colorido `glyph` da própria face em `surface` (pré-multiplicada, por cima do que
// há) pela transformação `base` (unidades da fonte → px da superfície): o grafo da versão 1 (a
// pintura `root`) ou as camadas da versão 0. *used_foreground diz se a cor do texto entrou.
static void font_colr_draw(const Font_Face *face, u32 glyph, Str8 root, u32 v0_first, u32 v0_count,
                           Bitmap surface, Raster_Affine base, Color foreground, Arena *conflict,
                           bool *used_foreground)
{
    TempArena scratch = scratch_begin(&conflict, 1);
    Font_ColrPainter painter = {
        .face = face,
        .arena = scratch.arena,
        .surface = surface,
        .foreground = foreground,
        .active = {glyph},
        .active_count = 1,
    };
    Font_ColrClip whole = {nullptr, {0, 0, surface.width, surface.height}};
    if (root.len > 0) {
        font_colr_paint(&painter, root, base, &whole);
    } else {
        // Versão 0: cada camada é um contorno na cor da paleta.
        for (u32 i = 0; i < v0_count; i++) {
            u64 at = 4 * ((u64) v0_first + i);
            if ((u64) v0_first + i >= face->colr_v0_layer_count) {
                break;
            }
            TempArena temp = temp_begin(scratch.arena);
            Font_ColrClip layer;
            if (font_colr_glyph_mask(&painter, font_u16(face->colr_v0_layers, at), base, &whole,
                                     &layer)) {
                Raster_Paint fill = {
                    .kind = RASTER_PAINT_SOLID,
                    .color = font_colr_color(face, font_u16(face->colr_v0_layers, at + 2), 1.0f,
                                             foreground, &painter.used_foreground),
                };
                font_colr_fill(&painter, &fill, &layer);
            }
            temp_end(temp);
        }
    }
    scratch_end(scratch);
    *used_foreground = painter.used_foreground;
}

// Desenha o glifo colorido `glyph` da própria face (sem reserva) em `arena`: false se ele não é
// colorido. Os pixels saem não pré-multiplicados (o formato de r_image), com um id novo; vazios se
// a caixa é vazia ou absurda. *used_foreground diz se o desenho usou a cor do texto.
static bool font_colr_render(Arena *arena, const Font_Face *face, u32 glyph, f32 size_px,
                             u32 subpixel, Color foreground, Font_GlyphBitmap *out,
                             bool *used_foreground)
{
    *used_foreground = false;
    if (face->colr_base_count == 0 && face->colr_v0_base_count == 0) {
        return false;
    }
    Str8 root = font_colr_base_paint(face, glyph);
    u32 v0_first = 0;
    u32 v0_count = 0;
    if (root.len == 0 && !font_colr_v0_find(face, glyph, &v0_first, &v0_count)) {
        return false;
    }
    *out = (Font_GlyphBitmap) {0};

    // A caixa em unidades da fonte: a ClipBox; sem ela, a dos contornos (com uma folha fora de
    // contorno, também a do avanço e das métricas verticais).
    Rect units;
    if (!font_colr_clip_box(face, glyph, &units)) {
        Font_ColrBounds bounds = {.face = face, .box = {INFINITY, INFINITY, -INFINITY, -INFINITY}};
        if (root.len > 0) {
            font_colr_bounds_walk(&bounds, root, raster_affine_identity());
        } else {
            for (u32 i = 0; i < v0_count; i++) {
                u32 layer = font_u16(face->colr_v0_layers, 4 * ((u64) v0_first + i));
                font_colr_bounds_glyph(&bounds, layer, raster_affine_identity());
            }
        }
        if (bounds.unbounded) {
            bounds.box.x0 = MIN(bounds.box.x0, 0.0f);
            bounds.box.y0 = MIN(bounds.box.y0, (f32) -face->descent);
            bounds.box.x1 = MAX(bounds.box.x1, (f32) font_advance_units(face, glyph));
            bounds.box.y1 = MAX(bounds.box.y1, (f32) face->ascent);
        }
        units = bounds.box;
    }
    f32 scale = font_scale(face, size_px);
    f32 shift = (f32) subpixel / (f32) FONT_SUBPIXEL_STEPS;
    f32 x0 = floorf(units.x0 * scale + shift);
    f32 y0 = floorf(-units.y1 * scale);
    f32 width = ceilf(units.x1 * scale + shift) - x0;
    f32 height = ceilf(-units.y0 * scale) - y0;
    bool sane = width > 0.0f && height > 0.0f && width <= FONT_GLYPH_MAX_SIDE &&
                height <= FONT_GLYPH_MAX_SIDE && fabsf(x0) <= 1e6f && fabsf(y0) <= 1e6f;
    if (!sane) {
        return true; // colorido, mas sem nada a desenhar
    }
    i32 w = (i32) width;
    i32 h = (i32) height;
    Bitmap surface = {PUSH_ARRAY(arena, u32, (u64) w * (u64) h), w, h, w, 0};
    // Unidades da fonte (y para cima) → pixels da superfície (y para baixo).
    Raster_Affine base = {scale, 0.0f, 0.0f, -scale, shift - x0, -y0};
    font_colr_draw(face, glyph, root, v0_first, v0_count, surface, base, foreground, arena,
                   used_foreground);
    raster_image_unpremultiply(surface);
    *out = (Font_GlyphBitmap) {
        .pixels = surface.pixels,
        .id = bitmap_id_new(),
        .width = w,
        .height = h,
        .stride = w,
        .offset_x = (i32) x0,
        .offset_y = (i32) y0,
    };
    return true;
}

bool font_glyph_paint(const Font_Face *face, u32 glyph, f32 size, Bitmap image, Raster_Affine m,
                      Color foreground)
{
    ASSERT(face != nullptr);
    face = font_resolve(face, &glyph);
    if (!(size > 0.0f) || !isfinite(size)) {
        return false;
    }
    f32 scale = font_scale(face, size);
    m = raster_affine_multiply(m, (Raster_Affine) {scale, 0.0f, 0.0f, -scale, 0.0f, 0.0f});
    Str8 root = font_colr_base_paint(face, glyph);
    u32 v0_first = 0;
    u32 v0_count = 0;
    if (root.len == 0 && !font_colr_v0_find(face, glyph, &v0_first, &v0_count)) {
        return false;
    }
    if (image.width <= 0 || image.height <= 0) {
        return true;
    }
    ASSERT(image.pixels != nullptr && image.stride >= image.width);
    bool used = false;
    font_colr_draw(face, glyph, root, v0_first, v0_count, image, m, foreground, nullptr, &used);
    return true;
}
