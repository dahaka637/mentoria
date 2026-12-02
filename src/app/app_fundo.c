// app_fundo.c — o fundo da janela (docs/design-visual.md, "Fundo e vidro"): o tom do tema com
// brilhos suaves e duas ondas de luz embaixo, e a versão fosca dele, que os painéis de vidro
// mostram atrás de si (UI_Style.backdrop). As duas são desenhadas uma vez por tamanho de janela e
// tema, em resolução reduzida (o fundo é todo suave) e ampliadas (r_image_resample). Só + − × ÷,
// floor e sqrt (como o render): o mesmo quadro no Linux e no Windows.

// O seno de `turns` voltas (1 = 2π), pela fórmula de Bhaskara (erro abaixo de 0,002: é desenho).
static f32 app_fundo_sin(f32 turns)
{
    f32 t = turns - floorf(turns);
    f32 sign = t < 0.5f ? 1.0f : -1.0f;
    f32 a = t < 0.5f ? t : t - 0.5f;
    f32 p = a * (0.5f - a); // θ(π − θ) / 4π², com θ = 2πa
    return sign * 64.0f * p / (5.0f - 16.0f * p);
}

// Um brilho que cai suave com a distância: 1 no centro, 1/4 em `radius`.
static f32 app_fundo_glow(f32 distance, f32 radius)
{
    f32 q = distance / radius;
    f32 k = 1.0f / (1.0f + q * q);
    return k * k;
}

// As ondas, em frações da altura: a de cima sobe à direita (a mais clara); a de baixo cruza mais
// funda pela esquerda e pelo meio.
static f32 app_fundo_wave_a(f32 u)
{
    return 0.815f + 0.055f * app_fundo_sin(0.85f * u + 0.18f) +
           0.022f * app_fundo_sin(1.9f * u + 0.62f);
}

static f32 app_fundo_wave_b(f32 u)
{
    return 0.875f + 0.030f * app_fundo_sin(1.15f * u + 0.05f) +
           0.012f * app_fundo_sin(2.6f * u + 0.4f);
}

typedef struct App_FundoColors {
    f32 top[3], bottom[3]; // o tom da página em cima e embaixo
    f32 glow[3];           // os brilhos e as ondas: o cinza do grafite (`glow`, quase neutro)
    f32 glow_cool[3];      // o brilho da direita: o mesmo tom (o fundo sem verde)
    f32 strength;          // o quanto os brilhos aparecem
    bool dark;
} App_FundoColors;

// As cores do fundo saem da paleta: a página é `bg` em cima e um pouco mais funda embaixo, e a luz
// é o cinza do grafite (sem o azul), com metade da força de antes (o verde é só do feito). Tudo
// discreto: o fundo fica atrás do conteúdo, não compete.
static App_FundoColors app_fundo_colors(const App_Theme *theme)
{
    App_FundoColors c = {.dark = theme->dark, .strength = theme->dark ? 0.5f : 0.25f};
    Color glow = theme->glow;
    Color cool = theme->glow;
    f32 deeper = theme->dark ? 0.62f : 0.965f;
    for (u32 k = 0; k < 3; k++) {
        u32 shift = 16u - 8u * k;
        c.top[k] = (f32) ((theme->bg >> shift) & 255u);
        c.bottom[k] = c.top[k] * deeper;
        c.glow[k] = (f32) ((glow >> shift) & 255u);
        c.glow_cool[k] = (f32) ((cool >> shift) & 255u);
    }
    return c;
}

// Um ruído estável de −0,5 a 0,5 por pixel (o degradê escuro sem faixas).
static f32 app_fundo_noise(u32 x, u32 y)
{
    u32 h = x * 0x9E3779B1u ^ y * 0x85EBCA77u;
    h ^= h >> 15u;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12u;
    return (f32) (h & 255u) / 255.0f - 0.5f;
}

// Pinta o fundo em `out` (w × h), para uma janela de `width` × `height` px; `soft`: a versão fosca
// (as linhas borradas, como atrás de um vidro). `scratch` guarda a altura das ondas por coluna.
static void app_fundo_paint(Arena *scratch, Bitmap out, i32 width, i32 height,
                            const App_Theme *theme, bool soft)
{
    App_FundoColors c = app_fundo_colors(theme);
    // As ondas só dependem da coluna: a altura delas uma vez por coluna, não por pixel.
    f32 *wave_a = PUSH_ARRAY_NO_ZERO(scratch, f32, (u64) out.width);
    f32 *wave_b = PUSH_ARRAY_NO_ZERO(scratch, f32, (u64) out.width);
    for (i32 x = 0; x < out.width; x++) {
        f32 u = ((f32) x + 0.5f) / (f32) out.width;
        wave_a[x] = app_fundo_wave_a(u);
        wave_b[x] = app_fundo_wave_b(u);
    }
    f32 aspect = (f32) width / (f32) MAX(height, 1);
    // A espessura do traço e do halo (frações da altura). O fosco é o mesmo desenho borrado: cada
    // largura cresce com o borrão e o brilho cai na mesma proporção (borrar espalha a luz, não a
    // aumenta; senão o vidro acenderia mais que a onda).
    constexpr f32 CORE = 0.0016f;
    constexpr f32 HALO = 0.030f;
    f32 blur = soft ? 0.020f : 0.0f;
    f32 core = sqrtf(CORE * CORE + blur * blur);
    f32 halo = sqrtf(HALO * HALO + blur * blur);
    f32 core_gain = CORE / core;
    f32 halo_gain = HALO / halo;
    for (i32 y = 0; y < out.height; y++) {
        f32 v = ((f32) y + 0.5f) / (f32) out.height;
        f32 base[3];
        for (u32 k = 0; k < 3; k++) {
            base[k] = c.top[k] + (c.bottom[k] - c.top[k]) * v;
        }
        u32 *row = out.pixels + (u64) y * (u64) out.stride;
        for (i32 x = 0; x < out.width; x++) {
            f32 u = ((f32) x + 0.5f) / (f32) out.width;
            f32 px = u * aspect; // em alturas: os brilhos ficam redondos
            // Os brilhos: em cima à esquerda (verde), à direita no meio (cinza) e um
            // largo embaixo, sob as ondas.
            f32 dx1 = px - 0.10f * aspect, dy1 = v - 0.02f;
            f32 dx2 = px - 0.93f * aspect, dy2 = v - 0.58f;
            f32 dx3 = px - 0.62f * aspect, dy3 = v - 1.02f;
            f32 warm = 0.07f * app_fundo_glow(sqrtf(dx1 * dx1 + dy1 * dy1), 0.45f) +
                       0.035f * app_fundo_glow(sqrtf(dx3 * dx3 + dy3 * dy3), 0.45f);
            f32 cool = 0.045f * app_fundo_glow(sqrtf(dx2 * dx2 + dy2 * dy2), 0.40f);
            // As ondas: o traço fino, o halo e, sob a de cima, a luz que desce dela.
            f32 da = v - wave_a[x];
            f32 db = v - wave_b[x];
            f32 along_a = 0.30f + 0.70f * u;
            f32 along_b = 0.75f - 0.35f * u;
            f32 line = along_a * (0.26f * core_gain * app_fundo_glow(da, core) +
                                  0.08f * halo_gain * app_fundo_glow(da, halo)) +
                       along_b * (0.13f * core_gain * app_fundo_glow(db, core) +
                                  0.04f * halo_gain * app_fundo_glow(db, halo));
            f32 below = da > 0.0f ? 0.03f * along_a * app_fundo_glow(da, 0.10f) : 0.0f;
            warm += line + below;
            // A vinheta: os cantos um pouco mais fundos.
            f32 cx = u - 0.5f, cy = v - 0.45f;
            f32 vignette = 1.0f - 0.22f * (cx * cx + cy * cy);
            f32 noise = app_fundo_noise((u32) x, (u32) y);
            u32 pixel = 0xFF000000u;
            for (u32 k = 0; k < 3; k++) {
                f32 value = 0.0f;
                if (c.dark) {
                    value = base[k] * vignette +
                            c.strength * (warm * c.glow[k] + cool * c.glow_cool[k]);
                } else {
                    f32 mix = MIN(1.0f, c.strength * (warm + cool));
                    f32 tint = (warm * c.glow[k] + cool * c.glow_cool[k]) / MAX(warm + cool, 1e-6f);
                    value = (base[k] + (tint - base[k]) * mix) * (0.5f + 0.5f * vignette);
                }
                value = f32_clamp(value + noise, 0.0f, 255.0f);
                pixel |= (u32) (value + 0.5f) << (16u - 8u * k);
            }
            row[x] = pixel;
        }
    }
}

// ---- As imagens da janela -------------------------------------------------------------------
//
// As duas pinturas reduzidas (a nítida a 1/2, a fosca a 1/8: é borrada de propósito) são feitas
// para um tamanho de janela e um tema, e ampliadas para a janela em ponto fixo (r_image_enlarge).
// Num arraste de redimensionar, cada tamanho novo só amplia de novo as pinturas que já existem
// (esticadas um pouco: o desenho foi feito para a proporção de antes); a pintura no tamanho certo
// vem quando o tamanho fica parado por APP_BACKDROP_SETTLE_US (um despertar pedido para isso) ou
// quando um dos lados se afasta mais de APP_BACKDROP_DRIFT do pintado (o esticado apareceria).

#define APP_BACKDROP_SETTLE_US 150000u
#define APP_BACKDROP_DRIFT     0.15f

// Uma arena com um primeiro bloco de pelo menos `bytes` (as imagens sem malloc a cada tamanho):
// zerada se o bloco já basta, refeita maior (com 1/8 de folga, para o arraste que cresce) se não.
static void app_backdrop_room(Arena **arena, u64 *capacity, u64 bytes)
{
    if (*arena != nullptr && bytes <= *capacity) {
        arena_clear(*arena);
        return;
    }
    arena_destroy(*arena);
    *capacity = bytes + bytes / 8u + KB(64);
    *arena = arena_create(*capacity);
}

// Uma imagem de `width` × `height` em `arena` (sem zerar: quem chama pinta todos os pixels).
static Bitmap app_backdrop_image(Arena *arena, i32 width, i32 height)
{
    return (Bitmap) {
        .pixels = PUSH_ARRAY_NO_ZERO(arena, u32, (u64) width * (u64) height),
        .width = width,
        .height = height,
        .stride = width,
    };
}

// Pinta as duas imagens reduzidas para a janela de `width` × `height` no tema do quadro.
static void app_backdrop_paint(App *app, i32 width, i32 height)
{
    App_Backdrop *b = &app->backdrop;
    i32 sw = MAX(1, (width + 1) / 2);
    i32 sh = MAX(1, (height + 1) / 2);
    i32 fw = MAX(1, (width + 7) / 8);
    i32 fh = MAX(1, (height + 7) / 8);
    u64 bytes = ((u64) sw * (u64) sh + (u64) fw * (u64) fh) * sizeof(u32) + 2u * KB(4);
    app_backdrop_room(&b->paint_arena, &b->paint_capacity, bytes);
    b->small_sharp = app_backdrop_image(b->paint_arena, sw, sh);
    b->small_soft = app_backdrop_image(b->paint_arena, fw, fh);
    TempArena scratch = scratch_begin(&b->paint_arena, 1);
    app_fundo_paint(scratch.arena, b->small_sharp, width, height, app->theme, false);
    app_fundo_paint(scratch.arena, b->small_soft, width, height, app->theme, true);
    scratch_end(scratch);
    b->painted_width = width;
    b->painted_height = height;
    b->painted_theme = app->theme;
}

// Amplia as pinturas reduzidas para a janela de `width` × `height`. As pinturas nunca passam do
// tamanho da janela para a qual foram feitas (1/2 e 1/8, arredondados para cima), e esta é no
// máximo APP_BACKDROP_DRIFT maior ou menor: a reduzida cabe, salvo em janelas de poucos pixels,
// que repintam.
static void app_backdrop_enlarge(App *app, i32 width, i32 height, const R_Executor *executor)
{
    App_Backdrop *b = &app->backdrop;
    u64 bytes = 2u * (u64) width * (u64) height * sizeof(u32) + 2u * KB(4);
    app_backdrop_room(&b->arena, &b->capacity, bytes);
    b->sharp = app_backdrop_image(b->arena, width, height);
    b->soft = app_backdrop_image(b->arena, width, height);
    r_image_enlarge(b->sharp, b->small_sharp, executor);
    r_image_enlarge(b->soft, b->small_soft, executor);
    // Pixels novos: outra identidade para o resumo do quadro (render.h, "Quadro igual").
    b->sharp.id = bitmap_id_new();
    b->soft.id = bitmap_id_new();
}

// O lado `size` se afastou mais de APP_BACKDROP_DRIFT de `painted`, ou a pintura não cabe nele.
static bool app_backdrop_drifted(i32 size, i32 painted, i32 small)
{
    f32 ratio = (f32) size / (f32) MAX(painted, 1);
    return small > size || ratio > 1.0f + APP_BACKDROP_DRIFT || ratio < 1.0f - APP_BACKDROP_DRIFT;
}

// O fundo e a versão fosca da janela de `width` × `height` px no tema do quadro (ver o começo da
// seção): pintados de novo no primeiro quadro, na troca de tema, no tamanho assentado e quando o
// tamanho se afasta demais do pintado; nos outros tamanhos, só ampliados (em faixas paralelas, com
// o executor do quadro).
static void app_backdrop_update(App *app, i32 width, i32 height, const R_Executor *executor)
{
    App_Backdrop *b = &app->backdrop;
    if (width <= 0 || height <= 0) {
        return;
    }
    bool resized =
        b->sharp.pixels == nullptr || b->sharp.width != width || b->sharp.height != height;
    bool settled = b->resized_us != 0 && app->time_us >= b->resized_us + APP_BACKDROP_SETTLE_US;
    bool repaint = b->small_sharp.pixels == nullptr || b->painted_theme != app->theme ||
                   app_backdrop_drifted(width, b->painted_width, b->small_sharp.width) ||
                   app_backdrop_drifted(height, b->painted_height, b->small_sharp.height) ||
                   (settled && !resized);
    if (repaint) {
        if (b->painted_width != width || b->painted_height != height ||
            b->painted_theme != app->theme || b->small_sharp.pixels == nullptr) {
            app_backdrop_paint(app, width, height);
            resized = true;
        }
        b->resized_us = 0;
    } else if (resized) {
        b->resized_us = app->time_us; // no meio de um arraste: a pintura certa quando assentar
    }
    if (resized) {
        app_backdrop_enlarge(app, width, height, executor);
    }
    if (b->resized_us != 0) {
        app_wake_at(app, b->resized_us + APP_BACKDROP_SETTLE_US);
    }
}

static void app_backdrop_destroy(App *app)
{
    App_Backdrop *b = &app->backdrop;
    arena_destroy(b->paint_arena);
    arena_destroy(b->arena);
    arena_destroy(b->splash_arena);
    *b = (App_Backdrop) {0};
}
