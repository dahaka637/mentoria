// font_glyf.c — contornos dos glifos: a tabela glyf (glifos simples e compostos) vira uma
// lista de pontos em unidades da fonte, com a marcação de "na curva" e o fim de cada contorno;
// font_outline_emit leva esses pontos a um Raster_Path, por uma transformação afim (a escala e a
// origem de um glifo comum; a do grafo de um glifo colorido).
//
// Glifo inválido (dados truncados, contagens incoerentes, limites estourados) faz a
// decodificação falhar, e quem chama o trata como vazio. Contra fontes maliciosas: a
// profundidade dos componentes é limitada, o total de pontos e de contornos não passa do que
// o maxp declara e o número de referências a componentes seguidas por glifo é limitado.

// Flags dos pontos de glifos simples.
enum : u32 {
    FONT_POINT_ON_CURVE = 0x01,
    FONT_POINT_X_SHORT = 0x02,
    FONT_POINT_Y_SHORT = 0x04,
    FONT_POINT_REPEAT = 0x08,
    FONT_POINT_X_SAME_OR_POSITIVE = 0x10,
    FONT_POINT_Y_SAME_OR_POSITIVE = 0x20,
};

// Flags dos componentes de glifos compostos.
enum : u32 {
    FONT_COMPONENT_ARGS_ARE_WORDS = 0x0001,
    FONT_COMPONENT_ARGS_ARE_XY = 0x0002,
    FONT_COMPONENT_SCALE = 0x0008,
    FONT_COMPONENT_MORE = 0x0020,
    FONT_COMPONENT_XY_SCALE = 0x0040,
    FONT_COMPONENT_TWO_BY_TWO = 0x0080,
    FONT_COMPONENT_SCALED_OFFSET = 0x0800,
    FONT_COMPONENT_UNSCALED_OFFSET = 0x1000,
};

#define FONT_MAX_COMPONENT_DEPTH 8u

// Referências a componentes seguidas por glifo, somando a árvore inteira. Fontes reais usam
// poucas dezenas; o limite impede que componentes repetidos multipliquem o trabalho.
#define FONT_MAX_COMPONENT_VISITS 1024u

typedef struct Font_Outline {
    V2 *points;        // unidades da fonte, y para cima, transformações dos componentes aplicadas
    u8 *on_curve;      // 1: ponto na curva; 0: controle de quadrática
    u32 *contour_ends; // fim (exclusivo) de cada contorno em points
    u32 point_count;
    u32 contour_count;
    u32 point_capacity; // limites do maxp
    u32 contour_capacity;
    u32 visits_left; // referências a componentes que ainda podem ser seguidas
} Font_Outline;

// Transformação afim de componente: (x, y) → (xx·x + yx·y + dx, xy·x + yy·y + dy).
typedef struct Font_Transform {
    f32 xx, xy, yx, yy, dx, dy;
} Font_Transform;

static V2 font_transform_apply(Font_Transform t, V2 p)
{
    return (V2) {t.xx * p.x + t.yx * p.y + t.dx, t.xy * p.x + t.yy * p.y + t.dy};
}

// parent ∘ local: primeiro a transformação do componente, depois a do glifo que o contém.
static Font_Transform font_transform_compose(Font_Transform parent, Font_Transform local)
{
    V2 offset = font_transform_apply(parent, v2(local.dx, local.dy));
    return (Font_Transform) {
        .xx = parent.xx * local.xx + parent.yx * local.xy,
        .xy = parent.xy * local.xx + parent.yy * local.xy,
        .yx = parent.xx * local.yx + parent.yx * local.yy,
        .yy = parent.xy * local.yx + parent.yy * local.yy,
        .dx = offset.x,
        .dy = offset.y,
    };
}

// F2Dot14: ponto fixo com sinal, 14 bits de fração.
static f32 font_f2dot14(Str8 data, u64 at) { return (f32) font_i16(data, at) / 16384.0f; }

// Dados do glifo na glyf (vazio para glifos sem contorno, como o espaço). A loca foi
// validada na carga: deslocamentos crescentes e dentro da glyf.
static Str8 font_glyph_data(const Font_Face *face, u32 glyph)
{
    if (glyph >= face->glyph_count) {
        return (Str8) {nullptr, 0};
    }
    u64 start = 0;
    u64 end = 0;
    if (face->loca_long) {
        start = font_u32(face->loca, 4 * (u64) glyph);
        end = font_u32(face->loca, 4 * (u64) glyph + 4);
    } else {
        start = 2 * (u64) font_u16(face->loca, 2 * (u64) glyph);
        end = 2 * (u64) font_u16(face->loca, 2 * (u64) glyph + 2);
    }
    return end > start ? font_slice(face->glyf, start, end - start) : (Str8) {nullptr, 0};
}

// Glifo simples: endPtsOfContours[], instruções (ignoradas), flags com repetição e as
// coordenadas x e y como deltas de 1 byte (com sinal na flag), 2 bytes ou repetidas.
static bool font_outline_add_simple(Font_Outline *outline, Str8 data, u32 contour_count,
                                    Font_Transform transform)
{
    if (contour_count == 0) {
        return true;
    }
    if (contour_count > outline->contour_capacity - outline->contour_count) {
        return false;
    }
    u64 at = 10;
    if (!font_fits(data, at, 2 * (u64) contour_count + 2)) {
        return false;
    }
    u32 point_count = 0;
    u32 *ends = outline->contour_ends + outline->contour_count;
    for (u32 c = 0; c < contour_count; c++) {
        u32 end = (u32) font_u16(data, at + 2 * (u64) c) + 1;
        if (end <= point_count) {
            return false; // fins precisam ser estritamente crescentes
        }
        point_count = end;
        ends[c] = outline->point_count + end;
    }
    if (point_count > outline->point_capacity - outline->point_count) {
        return false;
    }
    at += 2 * (u64) contour_count;
    at += 2 + (u64) font_u16(data, at); // pula as instruções

    // Flags, guardadas por enquanto no espaço de on_curve.
    u8 *flags = outline->on_curve + outline->point_count;
    u64 x_bytes = 0;
    u64 y_bytes = 0;
    for (u32 i = 0; i < point_count;) {
        if (!font_fits(data, at, 1)) {
            return false;
        }
        u8 flag = font_u8(data, at++);
        u32 run = 1;
        if ((flag & FONT_POINT_REPEAT) != 0) {
            if (!font_fits(data, at, 1)) {
                return false;
            }
            run += font_u8(data, at++);
        }
        if (run > point_count - i) {
            return false;
        }
        // Bytes de cada delta: 1 (curto), 0 (repete a coordenada anterior) ou 2.
        bool x_short = (flag & FONT_POINT_X_SHORT) != 0;
        bool y_short = (flag & FONT_POINT_Y_SHORT) != 0;
        bool x_same = (flag & FONT_POINT_X_SAME_OR_POSITIVE) != 0;
        bool y_same = (flag & FONT_POINT_Y_SAME_OR_POSITIVE) != 0;
        u32 x_size = x_short ? 1 : (x_same ? 0 : 2);
        u32 y_size = y_short ? 1 : (y_same ? 0 : 2);
        x_bytes += (u64) run * x_size;
        y_bytes += (u64) run * y_size;
        memset(flags + i, flag, run);
        i += run;
    }
    if (!font_fits(data, at, x_bytes + y_bytes)) {
        return false;
    }

    // Coordenadas acumuladas em i32: no máximo 65535 deltas de 16 bits, sem estouro.
    V2 *points = outline->points + outline->point_count;
    i32 x = 0;
    for (u32 i = 0; i < point_count; i++) {
        if ((flags[i] & FONT_POINT_X_SHORT) != 0) {
            i32 delta = font_u8(data, at++);
            x += (flags[i] & FONT_POINT_X_SAME_OR_POSITIVE) != 0 ? delta : -delta;
        } else if ((flags[i] & FONT_POINT_X_SAME_OR_POSITIVE) == 0) {
            x += font_i16(data, at);
            at += 2;
        }
        points[i].x = (f32) x;
    }
    i32 y = 0;
    for (u32 i = 0; i < point_count; i++) {
        if ((flags[i] & FONT_POINT_Y_SHORT) != 0) {
            i32 delta = font_u8(data, at++);
            y += (flags[i] & FONT_POINT_Y_SAME_OR_POSITIVE) != 0 ? delta : -delta;
        } else if ((flags[i] & FONT_POINT_Y_SAME_OR_POSITIVE) == 0) {
            y += font_i16(data, at);
            at += 2;
        }
        points[i].y = (f32) y;
    }

    for (u32 i = 0; i < point_count; i++) {
        points[i] = font_transform_apply(transform, points[i]);
        flags[i] = (u8) (flags[i] & FONT_POINT_ON_CURVE);
    }
    outline->point_count += point_count;
    outline->contour_count += contour_count;
    return true;
}

static bool font_outline_add_glyph(const Font_Face *face, Font_Outline *outline, u32 glyph,
                                   Font_Transform transform, u32 depth);

// Glifo composto: lista de componentes, cada um com flags, índice do glifo, dois argumentos
// (deslocamento ou par de pontos) e, opcionalmente, escala, escalas x/y ou matriz 2x2.
static bool font_outline_add_composite(const Font_Face *face, Font_Outline *outline, Str8 data,
                                       Font_Transform transform, u32 depth)
{
    if (depth >= FONT_MAX_COMPONENT_DEPTH) {
        return false;
    }
    u64 at = 10;
    u32 flags = 0;
    do {
        if (outline->visits_left == 0 || !font_fits(data, at, 4)) {
            return false;
        }
        outline->visits_left--;
        flags = font_u16(data, at);
        u32 component = font_u16(data, at + 2);
        at += 4;

        bool xy_values = (flags & FONT_COMPONENT_ARGS_ARE_XY) != 0;
        i32 arg1 = 0;
        i32 arg2 = 0;
        if ((flags & FONT_COMPONENT_ARGS_ARE_WORDS) != 0) {
            if (!font_fits(data, at, 4)) {
                return false;
            }
            arg1 = xy_values ? font_i16(data, at) : font_u16(data, at);
            arg2 = xy_values ? font_i16(data, at + 2) : font_u16(data, at + 2);
            at += 4;
        } else {
            if (!font_fits(data, at, 2)) {
                return false;
            }
            u32 byte1 = font_u8(data, at);
            u32 byte2 = font_u8(data, at + 1);
            arg1 = xy_values && byte1 >= 0x80 ? (i32) byte1 - 0x100 : (i32) byte1;
            arg2 = xy_values && byte2 >= 0x80 ? (i32) byte2 - 0x100 : (i32) byte2;
            at += 2;
        }

        // Matriz na ordem do arquivo: xscale, scale01, scale10, yscale.
        Font_Transform local = {.xx = 1.0f, .yy = 1.0f};
        if ((flags & FONT_COMPONENT_SCALE) != 0) {
            if (!font_fits(data, at, 2)) {
                return false;
            }
            local.xx = local.yy = font_f2dot14(data, at);
            at += 2;
        } else if ((flags & FONT_COMPONENT_XY_SCALE) != 0) {
            if (!font_fits(data, at, 4)) {
                return false;
            }
            local.xx = font_f2dot14(data, at);
            local.yy = font_f2dot14(data, at + 2);
            at += 4;
        } else if ((flags & FONT_COMPONENT_TWO_BY_TWO) != 0) {
            if (!font_fits(data, at, 8)) {
                return false;
            }
            local.xx = font_f2dot14(data, at);
            local.xy = font_f2dot14(data, at + 2);
            local.yx = font_f2dot14(data, at + 4);
            local.yy = font_f2dot14(data, at + 6);
            at += 8;
        }

        if (!xy_values) {
            // shortcut: componentes posicionados por casamento de pontos (ARGS_ARE_XY_VALUES
            // desligado) são ignorados; resolver se alguma fonte usada precisar (o Inter não
            // usa).
            continue;
        }
        f32 dx = (f32) arg1;
        f32 dy = (f32) arg2;
        if ((flags & FONT_COMPONENT_SCALED_OFFSET) != 0 &&
            (flags & FONT_COMPONENT_UNSCALED_OFFSET) == 0) {
            // Deslocamento escalado (convenção da Apple, como no FreeType): cada eixo pelo
            // comprimento da coluna correspondente da matriz.
            dx *= sqrtf(local.xx * local.xx + local.xy * local.xy);
            dy *= sqrtf(local.yx * local.yx + local.yy * local.yy);
        }
        local.dx = dx;
        local.dy = dy;
        if (component >= face->glyph_count ||
            !font_outline_add_glyph(face, outline, component,
                                    font_transform_compose(transform, local), depth + 1)) {
            return false;
        }
    } while ((flags & FONT_COMPONENT_MORE) != 0);
    return true;
}

static bool font_outline_add_glyph(const Font_Face *face, Font_Outline *outline, u32 glyph,
                                   Font_Transform transform, u32 depth)
{
    Str8 data = font_glyph_data(face, glyph);
    if (data.len == 0) {
        return true; // sem contorno
    }
    if (data.len < 10) {
        return false;
    }
    // numberOfContours >= 0: glifo simples; negativo: composto.
    i32 contour_count = font_i16(data, 0);
    if (contour_count >= 0) {
        return font_outline_add_simple(outline, data, (u32) contour_count, transform);
    }
    return font_outline_add_composite(face, outline, data, transform, depth);
}

// Decodifica o glifo em `outline`, com memória de `arena`. false: glifo inválido.
static bool font_outline_decode(const Font_Face *face, u32 glyph, Arena *arena,
                                Font_Outline *outline)
{
    *outline = (Font_Outline) {
        .points = PUSH_ARRAY_NO_ZERO(arena, V2, face->max_points),
        .on_curve = PUSH_ARRAY_NO_ZERO(arena, u8, face->max_points),
        .contour_ends = PUSH_ARRAY_NO_ZERO(arena, u32, face->max_contours),
        .point_capacity = face->max_points,
        .contour_capacity = face->max_contours,
        .visits_left = FONT_MAX_COMPONENT_VISITS,
    };
    Font_Transform identity = {.xx = 1.0f, .yy = 1.0f};
    return font_outline_add_glyph(face, outline, glyph, identity, 0);
}

// ---- Emissão ----------------------------------------------------------------------------

static V2 font_midpoint(V2 a, V2 b) { return (V2) {0.5f * (a.x + b.x), 0.5f * (a.y + b.y)}; }

// Um contorno TrueType: entre dois pontos fora da curva consecutivos há um ponto na curva
// implícito (o ponto médio). O contorno começa no primeiro ponto na curva; se ele começa
// fora da curva, no último ponto (se estiver na curva) ou no ponto médio entre o último e o
// primeiro.
static void font_contour_emit(Raster_Path *path, const V2 *points, const u8 *on_curve, u32 count,
                              Raster_Affine m)
{
    V2 start;
    u32 first = 0; // primeiro ponto percorrido depois do início
    u32 steps = 0; // quantos pontos são percorridos
    if (on_curve[0] != 0) {
        start = raster_affine_apply(m, points[0]);
        first = 1;
        steps = count - 1;
    } else if (on_curve[count - 1] != 0) {
        start = raster_affine_apply(m, points[count - 1]);
        steps = count - 1;
    } else {
        start = font_midpoint(raster_affine_apply(m, points[count - 1]),
                              raster_affine_apply(m, points[0]));
        steps = count;
    }
    raster_move_to(path, start);
    bool has_control = false;
    V2 control = start;
    for (u32 k = 0; k < steps; k++) {
        u32 i = first + k;
        V2 p = raster_affine_apply(m, points[i]);
        if (on_curve[i] != 0) {
            if (has_control) {
                raster_quad_to(path, control, p);
                has_control = false;
            } else {
                raster_line_to(path, p);
            }
        } else {
            if (has_control) {
                raster_quad_to(path, control, font_midpoint(control, p));
            }
            control = p;
            has_control = true;
        }
    }
    if (has_control) {
        raster_quad_to(path, control, start);
    }
    raster_close(path);
}

static void font_outline_emit(const Font_Outline *outline, Raster_Path *path, Raster_Affine m)
{
    u32 begin = 0;
    for (u32 c = 0; c < outline->contour_count; c++) {
        u32 end = outline->contour_ends[c];
        if (end > begin) {
            font_contour_emit(path, outline->points + begin, outline->on_curve + begin, end - begin,
                              m);
        }
        begin = end;
    }
}

bool font_glyph_outline(const Font_Face *face, u32 glyph, f32 size, Raster_Path *path,
                        Raster_Affine m)
{
    ASSERT(face != nullptr && path != nullptr);
    face = font_resolve(face, &glyph);
    if (glyph >= face->glyph_count || !(size > 0.0f) || !isfinite(size)) {
        return false;
    }
    f32 scale = font_scale(face, size);
    m = raster_affine_multiply(m, (Raster_Affine) {scale, 0.0f, 0.0f, -scale, 0.0f, 0.0f});
    TempArena scratch = scratch_begin(&path->arena, 1);
    Font_Outline outline;
    bool drawn =
        font_outline_decode(face, glyph, scratch.arena, &outline) && outline.point_count > 0;
    if (drawn) {
        font_outline_emit(&outline, path, m);
    }
    scratch_end(scratch);
    return drawn;
}
