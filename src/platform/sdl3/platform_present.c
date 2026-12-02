// platform_present.c — a apresentação: como os pixels que o app pinta chegam à janela (parte da
// plataforma SDL3; entra na unidade principal por platform_sdl3.c).
//
// O app pinta tudo na CPU (render.h): a placa de vídeo só copiaria a imagem pronta para a tela, e
// carregar o driver dela custa caro. Medido no Linux (KWin, NVIDIA, a janela parada): pelo OpenGL o
// processo ocupa 116 MB, dos quais ~80 MB são o driver e o Mesa com o LLVM que vêm junto, e o
// primeiro quadro sai ~180 ms depois. Por isso, sem MENTORIA_RENDERER, os pixels vão pelo caminho
// do sistema que não passa pela GPU:
//  - Wayland: buffers de memória compartilhada (wl_shm) na superfície da janela, um R_Canvas por
//    buffer, o compositor recebendo só o que mudou e ditando o ritmo das animações pelos frame
//    callbacks (platform_wayland.c). O SDL3 não tem esse caminho: no Wayland, mesmo o renderizador
//    "software" desenha numa textura OpenGL por baixo.
//  - X11, Windows e o vídeo offscreen dos testes: a superfície de janela do SDL
//  (SDL_GetWindowSurface:
//    XShm no X11, uma DIB do GDI no Windows), em que o app pinta direto, e
//    SDL_UpdateWindowSurfaceRects manda à tela só o retângulo que mudou.
// MENTORIA_RENDERER=<driver> (opengl, vulkan, direct3d11, software...) força um SDL_Renderer com
// uma textura de streaming, que recebe só o que mudou; é também para onde tudo cai se o caminho do
// sistema falha (o motivo fica no log).
//
// Em todos, o alvo do app guarda o que foi pintado de um quadro para o outro, com o R_Canvas que o
// descreve (render.h, "Quadro igual"): o app pinta só os ladrilhos que mudaram e a plataforma manda
// à tela só esse retângulo. A janela que precisa de tudo de novo (exposta, recém-mostrada) recebe o
// alvo inteiro (`pending`).

#ifdef SDL_PLATFORM_LINUX
#    include "platform/sdl3/platform_wayland.c"
#    include "platform/sdl3/platform_overlay_wayland.c"
#endif

typedef enum : u8 {
    PRESENT_NONE,
    PRESENT_WAYLAND,  // wl_shm (Linux)
    PRESENT_SURFACE,  // a superfície de janela do SDL
    PRESENT_RENDERER, // um SDL_Renderer e uma textura
} Present_Kind;

typedef struct Present {
    Present_Kind kind;
    SDL_Window *window;
    bool pending; // a janela precisa receber o alvo inteiro (exposta, recém-mostrada)
    // PRESENT_SURFACE e PRESENT_RENDERER: o que está pintado no alvo.
    R_Canvas canvas;
    // PRESENT_SURFACE: a superfície do quadro em curso, travada se o SDL pede.
    SDL_Surface *surface;
    // PRESENT_RENDERER: a textura do tamanho da janela e o alvo, na memória da plataforma (que só
    // cresce).
    SDL_Renderer *renderer;
    SDL_Texture *texture;
    i32 texture_width, texture_height;
    bool texture_stale; // a textura não tem o alvo (acabou de ser criada): sobe inteiro
    Arena *target_arena;
    u32 *target_pixels;
    u64 target_capacity; // pixels
#ifdef SDL_PLATFORM_LINUX
    Present_Wayland wayland;
#endif
} Present;

// O driver pedido em MENTORIA_RENDERER (nullptr: nenhum, o caminho sem GPU).
static const char *present_renderer_wanted(void)
{
    const char *name = SDL_getenv("MENTORIA_RENDERER");
    return name != nullptr && name[0] != '\0' ? name : nullptr;
}

// Antes do SDL_Init: sem pedido de renderizador (ou com "software"), a superfície de janela tem de
// ser a do sistema; sem a dica, onde ela existe (X11, offscreen) o SDL põe por baixo dela uma
// textura de GPU e carrega o driver inteiro.
static void present_hints(void)
{
    const char *wanted = present_renderer_wanted();
    if (wanted == nullptr || SDL_strcmp(wanted, SDL_SOFTWARE_RENDERER) == 0) {
        SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    }
}

// ---- SDL_Renderer -----------------------------------------------------------------------------

static bool present_renderer_open(Present *pr, const char *name, bool vsync)
{
    pr->renderer = SDL_CreateRenderer(pr->window, name);
    if (pr->renderer == nullptr && name != nullptr) {
        LOG_WARN("renderizador \"%s\" indisponível (%s); usando a escolha do SDL", name,
                 SDL_GetError());
        pr->renderer = SDL_CreateRenderer(pr->window, nullptr);
    }
    if (pr->renderer == nullptr) {
        LOG_ERROR("falha ao criar o renderizador: %s", SDL_GetError());
        return false;
    }
    if (vsync && !SDL_SetRenderVSync(pr->renderer, 1)) {
        LOG_WARN("vsync indisponível: %s", SDL_GetError());
    }
    pr->kind = PRESENT_RENDERER;
    return true;
}

static void present_texture_destroy(Present *pr)
{
    if (pr->texture != nullptr) {
        SDL_DestroyTexture(pr->texture);
        pr->texture = nullptr;
    }
    pr->texture_width = 0;
    pr->texture_height = 0;
}

static void present_renderer_close(Present *pr)
{
    present_texture_destroy(pr);
    if (pr->renderer != nullptr) {
        SDL_DestroyRenderer(pr->renderer);
        pr->renderer = nullptr;
    }
}

// Uma textura do tamanho dado (outra, quando o tamanho muda) e o alvo.
static Bitmap present_renderer_begin(Present *pr, i32 width, i32 height)
{
    if (pr->texture == nullptr || pr->texture_width != width || pr->texture_height != height) {
        present_texture_destroy(pr);
        pr->texture = SDL_CreateTexture(pr->renderer, SDL_PIXELFORMAT_XRGB8888,
                                        SDL_TEXTUREACCESS_STREAMING, width, height);
        if (pr->texture == nullptr) {
            LOG_ERROR("falha ao criar a textura de %dx%d pixels: %s", width, height,
                      SDL_GetError());
            return (Bitmap) {0};
        }
        // Mesmo tamanho da saída: cada pixel do Bitmap vira exatamente um pixel da tela.
        SDL_SetTextureScaleMode(pr->texture, SDL_SCALEMODE_NEAREST);
        pr->texture_width = width;
        pr->texture_height = height;
        pr->texture_stale = true;
    }
    u64 needed = (u64) width * (u64) height;
    if (pr->target_arena == nullptr) {
        pr->target_arena = arena_create(KB(64));
    }
    if (needed > pr->target_capacity) {
        arena_clear(pr->target_arena);
        pr->target_pixels = PUSH_ARRAY_NO_ZERO(pr->target_arena, u32, needed);
        pr->target_capacity = needed;
        pr->canvas = (R_Canvas) {0};
    }
    return (Bitmap) {
        .pixels = pr->target_pixels, .width = width, .height = height, .stride = width};
}

static void present_renderer_end(Present *pr, Bitmap target, RectI dirty)
{
    if (pr->texture_stale || pr->pending) {
        dirty = (RectI) {0, 0, target.width, target.height};
    }
    if (!recti_is_empty(dirty)) {
        SDL_Rect rect = {dirty.x0, dirty.y0, recti_width(dirty), recti_height(dirty)};
        const u32 *first = target.pixels + (i64) dirty.y0 * target.stride + dirty.x0;
        if (SDL_UpdateTexture(pr->texture, &rect, first, target.stride * (int) sizeof(u32))) {
            pr->texture_stale = false;
        } else {
            LOG_ERROR("falha ao atualizar a textura: %s", SDL_GetError());
            pr->texture_stale = true; // o quadro seguinte reenvia o alvo inteiro
            return;
        }
        // Sem SDL_RenderClear: a textura cobre a saída inteira.
        if (!SDL_RenderTexture(pr->renderer, pr->texture, nullptr, nullptr) ||
            !SDL_RenderPresent(pr->renderer)) {
            LOG_ERROR("falha ao apresentar o quadro: %s", SDL_GetError());
        }
    }
    pr->pending = false;
}

// ---- Superfície de janela ---------------------------------------------------------------------

// A superfície serve se é XRGB8888 (ou ARGB8888, com o alfa ignorado pela janela) e alinhada.
static bool present_surface_usable(const SDL_Surface *surface)
{
    return surface != nullptr && surface->pixels != nullptr && surface->w > 0 && surface->h > 0 &&
           (surface->format == SDL_PIXELFORMAT_XRGB8888 ||
            surface->format == SDL_PIXELFORMAT_ARGB8888) &&
           surface->pitch % (int) sizeof(u32) == 0 && surface->pitch / 4 >= surface->w &&
           (uintptr_t) surface->pixels % alignof(u32) == 0;
}

static bool present_surface_open(Present *pr)
{
    SDL_Surface *surface = SDL_GetWindowSurface(pr->window);
    if (surface == nullptr) {
        LOG_WARN("superfície de janela indisponível: %s", SDL_GetError());
        return false;
    }
    if (!present_surface_usable(surface)) {
        LOG_WARN("superfície de janela em formato que o app não usa (%s)",
                 SDL_GetPixelFormatName(surface->format));
        (void) SDL_DestroyWindowSurface(pr->window);
        return false;
    }
    pr->kind = PRESENT_SURFACE;
    return true;
}

// A superfície do quadro (o SDL a refaz quando a janela muda de tamanho: outro endereço, que o
// canvas não conhece, e o alvo é pintado inteiro).
static Bitmap present_surface_begin(Present *pr)
{
    SDL_Surface *surface = SDL_GetWindowSurface(pr->window);
    if (!present_surface_usable(surface)) {
        LOG_ERROR("superfície de janela indisponível: %s", SDL_GetError());
        return (Bitmap) {0};
    }
    if (SDL_MUSTLOCK(surface) && !SDL_LockSurface(surface)) {
        LOG_ERROR("falha ao travar a superfície de janela: %s", SDL_GetError());
        return (Bitmap) {0};
    }
    pr->surface = surface;
    return (Bitmap) {.pixels = surface->pixels,
                     .width = surface->w,
                     .height = surface->h,
                     .stride = surface->pitch / (int) sizeof(u32)};
}

static void present_surface_end(Present *pr, RectI dirty)
{
    SDL_Surface *surface = pr->surface;
    pr->surface = nullptr;
    if (surface == nullptr) {
        return;
    }
    if (SDL_MUSTLOCK(surface)) {
        SDL_UnlockSurface(surface);
    }
    if (pr->pending) {
        dirty = (RectI) {0, 0, surface->w, surface->h};
    }
    if (recti_is_empty(dirty)) {
        return;
    }
    SDL_Rect rect = {dirty.x0, dirty.y0, recti_width(dirty), recti_height(dirty)};
    if (SDL_UpdateWindowSurfaceRects(pr->window, &rect, 1)) {
        pr->pending = false;
    } else {
        LOG_ERROR("falha ao apresentar o quadro: %s", SDL_GetError());
    }
}

// ---- A apresentação ---------------------------------------------------------------------------

// Liga a apresentação à janela (criada, oculta ou não): o caminho sem GPU do sistema ou, pedido ou
// na falta dele, um SDL_Renderer (com vsync, se `vsync`). `fades`: a janela muda de opacidade (a
// abertura), o que no Wayland pede os pixels na superfície dela (platform_wayland.c). false só se
// nem o SDL_Renderer abre.
static bool present_open(Present *pr, SDL_Window *window, bool vsync, [[maybe_unused]] bool fades)
{
    *pr = (Present) {.window = window, .pending = true};
    const char *wanted = present_renderer_wanted();
    if (wanted == nullptr) {
#ifdef SDL_PLATFORM_LINUX
        const char *video = SDL_GetCurrentVideoDriver();
        if (video != nullptr && SDL_strcmp(video, "wayland") == 0) {
            if (present_wl_open(&pr->wayland, window, fades)) {
                pr->kind = PRESENT_WAYLAND;
                return true;
            }
            present_wl_close(&pr->wayland);
            return present_renderer_open(pr, nullptr, vsync);
        }
#endif
        if (present_surface_open(pr)) {
            return true;
        }
    }
    return present_renderer_open(pr, wanted, vsync);
}

static void present_close(Present *pr)
{
    switch (pr->kind) {
    case PRESENT_WAYLAND:
#ifdef SDL_PLATFORM_LINUX
        present_wl_close(&pr->wayland);
#endif
        break;
    case PRESENT_SURFACE:
        (void) SDL_DestroyWindowSurface(pr->window);
        break;
    case PRESENT_RENDERER:
        present_renderer_close(pr);
        break;
    case PRESENT_NONE:
        break;
    }
    if (pr->target_arena != nullptr) {
        arena_destroy(pr->target_arena);
    }
    *pr = (Present) {0};
}

// O caminho, para o log ("wl_shm, sem GPU", "superfície da janela, sem GPU", "renderizador
// opengl").
static const char *present_name(const Present *pr)
{
    static char name[64];
    switch (pr->kind) {
    case PRESENT_WAYLAND:
        return "wl_shm, sem GPU";
    case PRESENT_SURFACE:
        return "superfície da janela, sem GPU";
    case PRESENT_RENDERER: {
        const char *driver = SDL_GetRendererName(pr->renderer);
        (void) SDL_snprintf(name, sizeof name, "renderizador %s", driver != nullptr ? driver : "?");
        return name;
    }
    case PRESENT_NONE:
        break;
    }
    return "sem apresentação";
}

// O alvo do quadro, de width × height pixels (o tamanho da janela; na superfície de janela, o
// dela), e o canvas que diz o que já está pintado nele. Bitmap vazio: o quadro não tem onde pintar
// agora (o app roda sem alvo; a apresentação acorda o laço quando tiver).
static Bitmap present_begin(Present *pr, i32 width, i32 height, R_Canvas **canvas)
{
    *canvas = &pr->canvas;
    switch (pr->kind) {
    case PRESENT_WAYLAND:
#ifdef SDL_PLATFORM_LINUX
        return present_wl_begin(&pr->wayland, width, height, canvas);
#else
        break;
#endif
    case PRESENT_SURFACE:
        return present_surface_begin(pr);
    case PRESENT_RENDERER:
        return present_renderer_begin(pr, width, height);
    case PRESENT_NONE:
        break;
    }
    return (Bitmap) {0};
}

// Manda à janela o quadro pintado em `target` (o de present_begin; vazio se o quadro não pintou):
// `drawn` e `dirty` são os do app. Sem quadro novo, manda o último se a janela precisa dele.
static void present_end(Present *pr, Bitmap target, bool drawn, RectI dirty)
{
    if (!drawn) {
        dirty = (RectI) {0};
    }
    switch (pr->kind) {
    case PRESENT_WAYLAND:
#ifdef SDL_PLATFORM_LINUX
        pr->pending = !present_wl_end(&pr->wayland, pr->window, drawn, dirty, pr->pending);
#endif
        break;
    case PRESENT_SURFACE:
        present_surface_end(pr, dirty);
        break;
    case PRESENT_RENDERER:
        if (pr->texture != nullptr && target.pixels == pr->target_pixels) {
            present_renderer_end(pr, target, dirty);
        } else if (pr->texture != nullptr && pr->pending) { // sem quadro novo: a textura de novo
            present_renderer_end(pr,
                                 (Bitmap) {.pixels = pr->target_pixels,
                                           .width = pr->texture_width,
                                           .height = pr->texture_height,
                                           .stride = pr->texture_width},
                                 (RectI) {0});
        }
        break;
    case PRESENT_NONE:
        break;
    }
}

// A janela foi exposta (o sistema pode ter perdido o que ela mostrava) ou acabou de aparecer.
static void present_expose(Present *pr) { pr->pending = true; }

// O SDL_Renderer perdeu a textura (recriada no próximo quadro) ou o dispositivo inteiro.
static void present_device_reset(Present *pr)
{
    if (pr->kind == PRESENT_RENDERER) {
        present_texture_destroy(pr);
    }
}

static void present_device_lost(Present *pr, bool vsync)
{
    if (pr->kind != PRESENT_RENDERER) {
        return;
    }
    LOG_WARN("o dispositivo de vídeo foi perdido; recriando o renderizador");
    present_renderer_close(pr);
    if (!present_renderer_open(pr, present_renderer_wanted(), vsync)) {
        base_fatal("falha ao recriar o renderizador: %s", SDL_GetError());
    }
    pr->pending = true;
}

// O laço vai dormir sem prazo (o app parado): a apresentação devolve a memória de que não precisa.
static void present_idle(Present *pr)
{
#ifdef SDL_PLATFORM_LINUX
    if (pr->kind == PRESENT_WAYLAND) {
        present_wl_trim(&pr->wayland);
    }
#endif
    (void) pr;
}

// Quando começar o próximo quadro de uma animação que começou o último em `start` (ns do
// SDL_GetTicksNS), com o monitor de período `period`: com o SDL_Renderer e a superfície, um período
// depois (se a apresentação esperou o vsync, esse momento já passou); no Wayland, quando o
// compositor pedir (platform_wayland.c).
static u64 present_next_frame(Present *pr, u64 start, u64 period)
{
#ifdef SDL_PLATFORM_LINUX
    if (pr->kind == PRESENT_WAYLAND) {
        return present_wl_next_frame(&pr->wayland, start, period);
    }
#endif
    (void) pr;
    return start + period;
}
