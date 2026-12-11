// app_estrela.c — a estrela dourada que marca o que o agente fez: o material em PDF dele, na prévia
// das linhas de Materiais e do Cronograma (app_mat_row.c). Uma estrela de quatro pontas cheia com a
// estrelinha ao lado, a família da marca do assistente de IA (app_assistente_desenho.c), no dourado
// do tema (App_Theme.gold). Em curvas quadráticas, sem trigonometria: os mesmos pixels nos dois
// sistemas. Incluído por app.c depois de app_chart_view.c (app_canvas_node).

typedef struct App_Star {
    Color color;
} App_Star;

// Uma estrela de quatro pontas de raio `r` em `c` (as pontas em cima, à direita, embaixo e à
// esquerda), com os lados em curva que passa perto do centro (`waist`: a cintura, em frações do
// raio).
static void app_star_path(Raster_Path *path, V2 c, f32 r, f32 waist)
{
    f32 k = r * waist;
    raster_move_to(path, v2(c.x, c.y - r));
    raster_quad_to(path, v2(c.x + k, c.y - k), v2(c.x + r, c.y));
    raster_quad_to(path, v2(c.x + k, c.y + k), v2(c.x, c.y + r));
    raster_quad_to(path, v2(c.x - k, c.y + k), v2(c.x - r, c.y));
    raster_quad_to(path, v2(c.x - k, c.y - k), v2(c.x, c.y - r));
    raster_close(path);
}

static void app_star_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const App_Star *s = data;
    TempArena scratch = scratch_begin(&b->arena, 1);
    Raster_Path path = {0};
    raster_path_begin(&path, scratch.arena, 0.0f);
    f32 side = MIN(w, h);
    app_star_path(&path, v2(w * 0.42f, h * 0.58f), side * 0.42f, 0.13f);
    app_star_path(&path, v2(w * 0.85f, h * 0.16f), side * 0.15f, 0.15f);
    app_chart_mask(b, ops, &path, (Rect) {0.0f, 0.0f, w, h}, s->color);
    scratch_end(scratch);
}

// A estrela de `color` num quadrado de `size` dp em (x, y) no nó atual. Deixa o clique passar. Um
// cache por tamanho em px (as prévias grandes e as compactas aparecem juntas na mesma tela).
static void app_star(App *app, f32 x, f32 y, f32 size, Color color)
{
    App_Star star = {.color = color};
    u64 hash = hash_str8((Str8) {.data = (const u8 *) &star, .len = sizeof star}, 0);
    i32 px = MAX(1, f32_round_to_i32(size * app->scale));
    UI_Id cache = ui_id_in(0, str8_fmt(app->frame_arena, "estrela-dourada:%d", px));
    app_canvas_node(app, 0, cache, 0, hash, x, y, size, size, app_star_paint, &star);
}
