// svg_path.c — a geometria (svg.c): os dados de caminho (o atributo d) e as formas viram um
// Raster_Path no espaço do usuário, com os vértices de cada comando para os marcadores.
//
// Os dados de caminho seguem a gramática do SVG: os comandos M L H V C S Q T A Z, absolutos e
// relativos, repetidos sem a letra, os números colados ("M10-5", "0.5.5") e as bandeiras dos arcos
// sem separador ("a10 10 0 0115 20"). Com erro, o caminho vale até o último comando certo (como o
// SVG manda). Os arcos viram cúbicas de até 90° cada, pela parametrização pelo centro (as notas de
// implementação do SVG, F.6.5), com f32_atan2 e f32_sincos: o mesmo resultado em qualquer sistema.

static constexpr f32 SVG_KAPPA = 0.552284749831f; // a cúbica de um quarto de círculo: 4(√2 − 1)/3

typedef struct Svg_Vertex {
    V2 point;
    V2 in;  // a direção de chegada (zero no começo de um contorno aberto)
    V2 out; // a de saída (zero no fim)
} Svg_Vertex;

typedef struct Svg_Shape {
    Raster_Path path; // espaço do usuário
    bool collect;     // guarda os vértices (há marcadores)
    Svg_Vertex *vertices;
    u32 vertex_count;
    u32 vertex_capacity;
} Svg_Shape;

static void svg_shape_begin(Svg_Shape *shape, Arena *arena, f32 tolerance, bool collect)
{
    *shape = (Svg_Shape) {.collect = collect};
    raster_path_begin(&shape->path, arena, tolerance);
}

static void svg_vertex_push(Svg_Shape *shape, V2 point, V2 in, V2 out)
{
    if (!shape->collect) {
        return;
    }
    if (shape->vertex_count == shape->vertex_capacity) {
        u32 capacity = MAX(16u, shape->vertex_capacity * 2);
        Svg_Vertex *grown = PUSH_ARRAY_NO_ZERO(shape->path.arena, Svg_Vertex, capacity);
        if (shape->vertex_count > 0) {
            memcpy(grown, shape->vertices, sizeof(Svg_Vertex) * shape->vertex_count);
        }
        shape->vertices = grown;
        shape->vertex_capacity = capacity;
    }
    shape->vertices[shape->vertex_count++] = (Svg_Vertex) {point, in, out};
}

// A direção de saída do vértice anterior (o último guardado), se ainda não tem.
static void svg_vertex_leave(Svg_Shape *shape, V2 direction)
{
    if (shape->collect && shape->vertex_count > 0) {
        Svg_Vertex *last = &shape->vertices[shape->vertex_count - 1];
        if (last->out.x == 0.0f && last->out.y == 0.0f) {
            last->out = direction;
        }
    }
}

// A primeira direção não nula da lista.
static V2 svg_direction(V2 a, V2 b, V2 c)
{
    if (a.x != 0.0f || a.y != 0.0f) {
        return a;
    }
    if (b.x != 0.0f || b.y != 0.0f) {
        return b;
    }
    return c;
}

// Uma bandeira de arco: um '0' ou um '1' sozinho, com separador antes.
static bool svg_flag(Str8 s, u64 *at, bool *flag)
{
    svg_skip_separator(s, at);
    if (*at < s.len && (s.data[*at] == '0' || s.data[*at] == '1')) {
        *flag = s.data[*at] == '1';
        (*at)++;
        return true;
    }
    return false;
}

// `count` números da lista, cada um depois do separador.
static bool svg_numbers(Str8 s, u64 *at, f32 *out, u32 count)
{
    u64 i = *at;
    for (u32 k = 0; k < count; k++) {
        svg_skip_separator(s, &i);
        if (!svg_number(s, &i, &out[k])) {
            return false;
        }
    }
    *at = i;
    return true;
}

// O arco elíptico de `from` a `to` em cúbicas; as direções da primeira e da última, em *first e
// *last (zero sem arco).
static void svg_arc(Svg_Shape *shape, V2 from, f32 rx, f32 ry, f32 angle, bool large, bool sweep,
                    V2 to, V2 *first, V2 *last)
{
    *first = (V2) {0.0f, 0.0f};
    *last = (V2) {0.0f, 0.0f};
    if (from.x == to.x && from.y == to.y) {
        return; // as pontas iguais: o arco some
    }
    rx = fabsf(rx);
    ry = fabsf(ry);
    if (rx == 0.0f || ry == 0.0f) {
        raster_line_to(&shape->path, to);
        *first = v2_sub(to, from);
        *last = *first;
        return;
    }
    f32 sine, cosine;
    svg_sincos_degrees(angle, &sine, &cosine);
    f32 dx = (from.x - to.x) * 0.5f;
    f32 dy = (from.y - to.y) * 0.5f;
    f32 x1 = cosine * dx + sine * dy;
    f32 y1 = -sine * dx + cosine * dy;
    f32 lambda = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry);
    if (lambda > 1.0f) { // os raios pequenos demais crescem até o arco caber
        f32 grow = sqrtf(lambda);
        rx *= grow;
        ry *= grow;
    }
    f32 rx2 = rx * rx;
    f32 ry2 = ry * ry;
    f32 den = rx2 * y1 * y1 + ry2 * x1 * x1;
    f32 num = rx2 * ry2 - den;
    f32 coef = den > 0.0f ? sqrtf(MAX(0.0f, num / den)) : 0.0f;
    if (large == sweep) {
        coef = -coef;
    }
    f32 cxp = coef * rx * y1 / ry;
    f32 cyp = -coef * ry * x1 / rx;
    V2 center = {cosine * cxp - sine * cyp + (from.x + to.x) * 0.5f,
                 sine * cxp + cosine * cyp + (from.y + to.y) * 0.5f};
    f32 ux = (x1 - cxp) / rx;
    f32 uy = (y1 - cyp) / ry;
    f32 vx = (-x1 - cxp) / rx;
    f32 vy = (-y1 - cyp) / ry;
    f32 theta = f32_atan2(uy, ux);
    f32 delta = f32_atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    if (!sweep && delta > 0.0f) {
        delta -= 2.0f * F32_PI;
    } else if (sweep && delta < 0.0f) {
        delta += 2.0f * F32_PI;
    }
    f32 quarters = ceilf(fabsf(delta) / (0.5f * F32_PI) - 1e-4f);
    u32 segments = !(quarters >= 1.0f) ? 1u : (quarters > 4.0f ? 4u : (u32) quarters);
    f32 step = delta / (f32) segments;
    f32 half_sine, half_cosine;
    f32_sincos(step * 0.25f, &half_sine, &half_cosine);
    f32 k = 4.0f / 3.0f * half_sine / half_cosine;
    // Cada pedaço no círculo unitário (as pontas e os controles a k da tangente), levado à elipse
    // girada: o centro + R(ângulo)·(rx·x, ry·y).
    V2 point = from;
    for (u32 i = 0; i < segments; i++) {
        f32 s1, c1, s2, c2;
        f32_sincos(theta + step * (f32) i, &s1, &c1);
        f32_sincos(theta + step * (f32) (i + 1), &s2, &c2);
        V2 e1 = {c1 - k * s1, s1 + k * c1};
        V2 e2 = {c2 + k * s2, s2 - k * c2};
        V2 control1 = {center.x + cosine * rx * e1.x - sine * ry * e1.y,
                       center.y + sine * rx * e1.x + cosine * ry * e1.y};
        V2 control2 = {center.x + cosine * rx * e2.x - sine * ry * e2.y,
                       center.y + sine * rx * e2.x + cosine * ry * e2.y};
        V2 end = i + 1 == segments ? to
                                   : (V2) {center.x + cosine * rx * c2 - sine * ry * s2,
                                           center.y + sine * rx * c2 + cosine * ry * s2};
        raster_cubic_to(&shape->path, control1, control2, end);
        if (i == 0) {
            *first =
                svg_direction(v2_sub(control1, point), v2_sub(control2, point), v2_sub(end, point));
        }
        if (i + 1 == segments) {
            *last = svg_direction(v2_sub(end, control2), v2_sub(end, control1), v2_sub(end, point));
        }
        point = end;
    }
}

// O atributo d.
static void svg_path_data(Svg_Shape *shape, Str8 d)
{
    Raster_Path *path = &shape->path;
    u64 at = 0;
    u8 command = 0;
    u8 previous = 0;
    V2 current = {0.0f, 0.0f};
    V2 start = {0.0f, 0.0f};
    V2 control = {0.0f, 0.0f}; // o último controle (o reflexo do S e do T)
    u32 subpath_first = 0;     // o vértice que começou o contorno
    bool open = false;         // há contorno em curso (desde um M ou depois de um Z)
    for (;;) {
        svg_skip_separator(d, &at);
        if (at >= d.len || path->point_count > SVG_MAX_SHAPE_POINTS) {
            return;
        }
        u8 c = d.data[at];
        bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (letter) {
            command = c;
            at++;
            if (c == 'Z' || c == 'z') {
                // Fecha: o segmento de volta ao começo, se ele não é nulo, é um vértice a mais.
                V2 back = v2_sub(start, current);
                if (open) {
                    if (back.x != 0.0f || back.y != 0.0f) {
                        svg_vertex_leave(shape, back);
                        svg_vertex_push(shape, start, back, (V2) {0.0f, 0.0f});
                    }
                    if (shape->collect && subpath_first < shape->vertex_count) {
                        Svg_Vertex *first_vertex = &shape->vertices[subpath_first];
                        Svg_Vertex *last_vertex = &shape->vertices[shape->vertex_count - 1];
                        last_vertex->out = first_vertex->out;
                        first_vertex->in = last_vertex->in;
                    }
                    raster_close(path);
                }
                current = start;
                previous = 'Z';
                open = false;
                continue;
            }
        } else if (command == 0 || command == 'Z' || command == 'z') {
            return; // número sem comando: o caminho para aqui
        }
        if (previous == 0 && command != 'M' && command != 'm') {
            return; // o caminho precisa começar pelo M
        }
        bool relative = command >= 'a' && command <= 'z';
        u8 upper = relative ? (u8) (command - 'a' + 'A') : command;
        V2 base = relative ? current : (V2) {0.0f, 0.0f};
        f32 v[7];
        // Depois de um Z sem M, o contorno recomeça no mesmo ponto.
        if (upper != 'M' && !open) {
            raster_move_to(path, current);
            subpath_first = shape->vertex_count;
            svg_vertex_push(shape, current, (V2) {0.0f, 0.0f}, (V2) {0.0f, 0.0f});
            open = true;
        }
        switch (upper) {
        case 'M': {
            if (!svg_numbers(d, &at, v, 2)) {
                return;
            }
            current = (V2) {base.x + v[0], base.y + v[1]};
            start = current;
            raster_move_to(path, current);
            subpath_first = shape->vertex_count;
            svg_vertex_push(shape, current, (V2) {0.0f, 0.0f}, (V2) {0.0f, 0.0f});
            open = true;
            command = relative ? 'l' : 'L'; // os pares seguintes são retas
            previous = 'M';
            continue;
        }
        case 'L':
        case 'H':
        case 'V': {
            V2 to = current;
            if (upper == 'L') {
                if (!svg_numbers(d, &at, v, 2)) {
                    return;
                }
                to = (V2) {base.x + v[0], base.y + v[1]};
            } else if (!svg_numbers(d, &at, v, 1)) {
                return;
            } else if (upper == 'H') {
                to.x = base.x + v[0];
            } else {
                to.y = base.y + v[0];
            }
            V2 direction = v2_sub(to, current);
            raster_line_to(path, to);
            svg_vertex_leave(shape, direction);
            svg_vertex_push(shape, to, direction, (V2) {0.0f, 0.0f});
            current = to;
            break;
        }
        case 'C':
        case 'S': {
            V2 c1, c2, to;
            if (upper == 'C') {
                if (!svg_numbers(d, &at, v, 6)) {
                    return;
                }
                c1 = (V2) {base.x + v[0], base.y + v[1]};
                c2 = (V2) {base.x + v[2], base.y + v[3]};
                to = (V2) {base.x + v[4], base.y + v[5]};
            } else {
                if (!svg_numbers(d, &at, v, 4)) {
                    return;
                }
                bool smooth = previous == 'C' || previous == 'S';
                c1 = smooth ? (V2) {2.0f * current.x - control.x, 2.0f * current.y - control.y}
                            : current;
                c2 = (V2) {base.x + v[0], base.y + v[1]};
                to = (V2) {base.x + v[2], base.y + v[3]};
            }
            raster_cubic_to(path, c1, c2, to);
            svg_vertex_leave(shape, svg_direction(v2_sub(c1, current), v2_sub(c2, current),
                                                  v2_sub(to, current)));
            svg_vertex_push(shape, to,
                            svg_direction(v2_sub(to, c2), v2_sub(to, c1), v2_sub(to, current)),
                            (V2) {0.0f, 0.0f});
            control = c2;
            current = to;
            break;
        }
        case 'Q':
        case 'T': {
            V2 q, to;
            if (upper == 'Q') {
                if (!svg_numbers(d, &at, v, 4)) {
                    return;
                }
                q = (V2) {base.x + v[0], base.y + v[1]};
                to = (V2) {base.x + v[2], base.y + v[3]};
            } else {
                if (!svg_numbers(d, &at, v, 2)) {
                    return;
                }
                bool smooth = previous == 'Q' || previous == 'T';
                q = smooth ? (V2) {2.0f * current.x - control.x, 2.0f * current.y - control.y}
                           : current;
                to = (V2) {base.x + v[0], base.y + v[1]};
            }
            raster_quad_to(path, q, to);
            svg_vertex_leave(
                shape, svg_direction(v2_sub(q, current), v2_sub(to, current), (V2) {0.0f, 0.0f}));
            svg_vertex_push(shape, to,
                            svg_direction(v2_sub(to, q), v2_sub(to, current), (V2) {0.0f, 0.0f}),
                            (V2) {0.0f, 0.0f});
            control = q;
            current = to;
            break;
        }
        case 'A': {
            bool large = false;
            bool sweep = false;
            if (!svg_numbers(d, &at, v, 3) || !svg_flag(d, &at, &large) ||
                !svg_flag(d, &at, &sweep) || !svg_numbers(d, &at, v + 3, 2)) {
                return;
            }
            V2 to = {base.x + v[3], base.y + v[4]};
            V2 first, last;
            svg_arc(shape, current, v[0], v[1], v[2], large, sweep, to, &first, &last);
            if (first.x != 0.0f || first.y != 0.0f) {
                svg_vertex_leave(shape, first);
                svg_vertex_push(shape, to, last, (V2) {0.0f, 0.0f});
            }
            current = to;
            break;
        }
        default:
            return; // letra que não é comando: o caminho para aqui
        }
        previous = upper;
    }
}

static void svg_shape_rect(Svg_Shape *shape, f32 x, f32 y, f32 w, f32 h, f32 rx, f32 ry)
{
    Raster_Path *p = &shape->path;
    if (rx <= 0.0f || ry <= 0.0f) {
        raster_move_to(p, (V2) {x, y});
        raster_line_to(p, (V2) {x + w, y});
        raster_line_to(p, (V2) {x + w, y + h});
        raster_line_to(p, (V2) {x, y + h});
        raster_close(p);
        return;
    }
    f32 kx = rx * SVG_KAPPA;
    f32 ky = ry * SVG_KAPPA;
    raster_move_to(p, (V2) {x + rx, y});
    raster_line_to(p, (V2) {x + w - rx, y});
    raster_cubic_to(p, (V2) {x + w - rx + kx, y}, (V2) {x + w, y + ry - ky}, (V2) {x + w, y + ry});
    raster_line_to(p, (V2) {x + w, y + h - ry});
    raster_cubic_to(p, (V2) {x + w, y + h - ry + ky}, (V2) {x + w - rx + kx, y + h},
                    (V2) {x + w - rx, y + h});
    raster_line_to(p, (V2) {x + rx, y + h});
    raster_cubic_to(p, (V2) {x + rx - kx, y + h}, (V2) {x, y + h - ry + ky}, (V2) {x, y + h - ry});
    raster_line_to(p, (V2) {x, y + ry});
    raster_cubic_to(p, (V2) {x, y + ry - ky}, (V2) {x + rx - kx, y}, (V2) {x + rx, y});
    raster_close(p);
}

// A elipse de centro (cx, cy), começando em (cx + rx, cy) e andando para y positivo (o sentido do
// SVG, que é onde o tracejado começa).
static void svg_shape_ellipse(Svg_Shape *shape, f32 cx, f32 cy, f32 rx, f32 ry)
{
    Raster_Path *p = &shape->path;
    f32 kx = rx * SVG_KAPPA;
    f32 ky = ry * SVG_KAPPA;
    raster_move_to(p, (V2) {cx + rx, cy});
    raster_cubic_to(p, (V2) {cx + rx, cy + ky}, (V2) {cx + kx, cy + ry}, (V2) {cx, cy + ry});
    raster_cubic_to(p, (V2) {cx - kx, cy + ry}, (V2) {cx - rx, cy + ky}, (V2) {cx - rx, cy});
    raster_cubic_to(p, (V2) {cx - rx, cy - ky}, (V2) {cx - kx, cy - ry}, (V2) {cx, cy - ry});
    raster_cubic_to(p, (V2) {cx + kx, cy - ry}, (V2) {cx + rx, cy - ky}, (V2) {cx + rx, cy});
    raster_close(p);
}

// Os pontos de polyline e polygon (pares; um número sobrando é ignorado, como no SVG).
static void svg_shape_points(Svg_Shape *shape, Str8 points, bool closed)
{
    u64 at = 0;
    bool first = true;
    V2 previous = {0.0f, 0.0f};
    V2 start = {0.0f, 0.0f};
    u32 first_vertex = shape->vertex_count;
    f32 v[2];
    while (shape->path.point_count <= SVG_MAX_SHAPE_POINTS && svg_numbers(points, &at, v, 2)) {
        V2 p = {v[0], v[1]};
        if (first) {
            raster_move_to(&shape->path, p);
            svg_vertex_push(shape, p, (V2) {0.0f, 0.0f}, (V2) {0.0f, 0.0f});
            start = p;
            first = false;
        } else {
            V2 direction = v2_sub(p, previous);
            raster_line_to(&shape->path, p);
            svg_vertex_leave(shape, direction);
            svg_vertex_push(shape, p, direction, (V2) {0.0f, 0.0f});
        }
        previous = p;
    }
    if (closed && !first) {
        V2 back = v2_sub(start, previous);
        if (back.x != 0.0f || back.y != 0.0f) {
            svg_vertex_leave(shape, back);
            svg_vertex_push(shape, start, back, (V2) {0.0f, 0.0f});
        }
        if (shape->collect && first_vertex < shape->vertex_count) {
            Svg_Vertex *a = &shape->vertices[first_vertex];
            Svg_Vertex *b = &shape->vertices[shape->vertex_count - 1];
            b->out = a->out;
            a->in = b->in;
        }
        raster_close(&shape->path);
    }
}
