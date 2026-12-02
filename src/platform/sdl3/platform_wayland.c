// platform_wayland.c — a apresentação pelo Wayland sem GPU (platform_present.c): buffers de memória
// compartilhada (wl_shm) na janela do SDL. Só no Linux; entra na unidade principal por
// platform_present.c.
//
// O SDL continua dono da janela: a superfície dela (SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER), o
// papel (xdg_toplevel), as decorações, a entrada e a escala (com SDL_WINDOW_HIGH_PIXEL_DENSITY, um
// wp_viewport com o tamanho lógico). Os pixels do app vão numa subsuperfície nossa, colada nela em
// (0, 0), com o próprio wp_viewport (o buffer tem o tamanho da janela em pixels; o destino, o
// tamanho lógico) e região de entrada vazia (o mouse continua chegando à janela do SDL). A
// superfície do SDL recebe um buffer de 1 × 1 pixel, que o viewport dela estica por baixo.
//
// Por que não pôr os buffers direto na superfície do SDL: ele mantém nela um frame callback
// permanente e, a cada um, a marca inteira como suja (um contorno para o egl-wayland da NVIDIA, sem
// condição, no SDL 3.4): o dano iria junto em todo commit, e o compositor recopiaria a janela
// inteira a cada quadro. Na subsuperfície, o compositor recebe só o retângulo que mudou, e o frame
// callback do SDL para de girar (a superfície dele não recebe mais commits). Sem subcompositor,
// viewporter ou o viewport do SDL (`direct`, e na abertura, que precisa da opacidade da janela, que
// não chega às subsuperfícies), os buffers vão na superfície do SDL mesmo, com o dano dele.
//
// Nada vai antes de a janela aparecer (o xdg_surface proíbe buffer antes da primeira
// configuração); o primeiro buffer depois disso vai inteiro. Quando o tamanho muda, as duas
// superfícies vão de uma vez (a nossa em sincronia até o commit da do SDL): o compositor mede a
// janela pelas duas nesse commit (present_wl_end).
//
// Buffers: até PRESENT_WL_SLOTS, cada um num arquivo de memória próprio (shm_open apagado na hora,
// com o espaço reservado: sem SIGBUS se o /dev/shm encher) e com o próprio R_Canvas. O quadro vai
// para o buffer que está na tela, se o compositor já o soltou, e então só o que mudou é pintado e
// anunciado; senão, para outro buffer solto, em que o render pinta só o que difere do que ele já
// tinha, e o compositor recebe a diferença entre ele e o que está na tela (app_canvas_difference).
// O KWin solta o buffer quando recebe o seguinte, então dois se alternam. Buffer de outro tamanho é
// destruído quando o compositor o solta. Sem buffer solto e sem vaga, o quadro roda sem alvo e o
// próximo "release" acorda o laço.
//
// Eventos: os objetos daqui ficam na fila padrão da conexão, que o SDL despacha quando lê os
// eventos (SDL_WaitEvent, SDL_PollEvent), na thread principal; o "release" e o frame callback só
// marcam estado e, se o laço espera por eles, postam um SDL_EVENT_USER que o acorda.
//
// A libwayland-client não é ligada ao programa: o SDL já a carregou (é dele a conexão) e daqui ela
// é aberta de novo por dlopen, com as funções por dlsym (como a libcurl, platform_net_curl.c), para
// o mesmo executável rodar onde não há Wayland. Do <wayland-client.h> vêm os tipos, as constantes
// das mensagens e as assinaturas; as funções inline dele (que chamariam a biblioteca pelo nome) não
// são usadas: as requisições saem daqui, por wl_proxy_marshal_flags (libwayland 1.20+). O
// wp_viewporter (protocolo estável, fora da libwayland) tem aqui as tabelas que o wayland-scanner
// geraria.

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h> // offsetof
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#define PRESENT_WL_LIBRARY "libwayland-client.so.0"
#define PRESENT_WL_SLOTS \
    4u // o que está na tela, o que se pinta, e folga para os que esperam o
       // compositor soltar (numa mudança de tamanho)

// Os códigos das requisições do wp_viewporter e do wp_viewport (viewporter.xml).
#define PRESENT_WP_VIEWPORTER_DESTROY       0
#define PRESENT_WP_VIEWPORTER_GET_VIEWPORT  1
#define PRESENT_WP_VIEWPORT_DESTROY         0
#define PRESENT_WP_VIEWPORT_SET_DESTINATION 2

typedef struct Present_WlLib {
    typeof(wl_proxy_marshal_flags) *proxy_marshal_flags;
    typeof(wl_proxy_add_listener) *proxy_add_listener;
    typeof(wl_proxy_destroy) *proxy_destroy;
    typeof(wl_proxy_get_version) *proxy_get_version;
    typeof(wl_proxy_set_queue) *proxy_set_queue;
    typeof(wl_proxy_create_wrapper) *proxy_create_wrapper;
    typeof(wl_proxy_wrapper_destroy) *proxy_wrapper_destroy;
    typeof(wl_display_create_queue) *display_create_queue;
    typeof(wl_display_roundtrip_queue) *display_roundtrip_queue;
    typeof(wl_event_queue_destroy) *event_queue_destroy;
    typeof(wl_display_flush) *display_flush;
    const struct wl_interface *registry_interface;
    const struct wl_interface *compositor_interface;
    const struct wl_interface *subcompositor_interface;
    const struct wl_interface *subsurface_interface;
    const struct wl_interface *surface_interface;
    const struct wl_interface *region_interface;
    const struct wl_interface *shm_interface;
    const struct wl_interface *shm_pool_interface;
    const struct wl_interface *buffer_interface;
    const struct wl_interface *callback_interface;
    const struct wl_interface *seat_interface; // a folha das notificações (o próprio ponteiro)
    const struct wl_interface *pointer_interface;
    const struct wl_interface *output_interface;
} Present_WlLib;

static_assert(sizeof(void *) == sizeof(void (*)(void))); // dlsym: void * no lugar da função

static const struct {
    const char *name;
    size_t offset;
} PRESENT_WL_SYMBOLS[] = {
    {"wl_proxy_marshal_flags", offsetof(Present_WlLib, proxy_marshal_flags)},
    {"wl_proxy_add_listener", offsetof(Present_WlLib, proxy_add_listener)},
    {"wl_proxy_destroy", offsetof(Present_WlLib, proxy_destroy)},
    {"wl_proxy_get_version", offsetof(Present_WlLib, proxy_get_version)},
    {"wl_proxy_set_queue", offsetof(Present_WlLib, proxy_set_queue)},
    {"wl_proxy_create_wrapper", offsetof(Present_WlLib, proxy_create_wrapper)},
    {"wl_proxy_wrapper_destroy", offsetof(Present_WlLib, proxy_wrapper_destroy)},
    {"wl_display_create_queue", offsetof(Present_WlLib, display_create_queue)},
    {"wl_display_roundtrip_queue", offsetof(Present_WlLib, display_roundtrip_queue)},
    {"wl_event_queue_destroy", offsetof(Present_WlLib, event_queue_destroy)},
    {"wl_display_flush", offsetof(Present_WlLib, display_flush)},
    {"wl_registry_interface", offsetof(Present_WlLib, registry_interface)},
    {"wl_compositor_interface", offsetof(Present_WlLib, compositor_interface)},
    {"wl_subcompositor_interface", offsetof(Present_WlLib, subcompositor_interface)},
    {"wl_subsurface_interface", offsetof(Present_WlLib, subsurface_interface)},
    {"wl_surface_interface", offsetof(Present_WlLib, surface_interface)},
    {"wl_region_interface", offsetof(Present_WlLib, region_interface)},
    {"wl_shm_interface", offsetof(Present_WlLib, shm_interface)},
    {"wl_shm_pool_interface", offsetof(Present_WlLib, shm_pool_interface)},
    {"wl_buffer_interface", offsetof(Present_WlLib, buffer_interface)},
    {"wl_callback_interface", offsetof(Present_WlLib, callback_interface)},
    {"wl_seat_interface", offsetof(Present_WlLib, seat_interface)},
    {"wl_pointer_interface", offsetof(Present_WlLib, pointer_interface)},
    {"wl_output_interface", offsetof(Present_WlLib, output_interface)},
};

static Present_WlLib present_wl; // carregada uma vez, nunca descarregada

// O wp_viewporter e o wp_viewport, como o wayland-scanner os geraria (os dois sem eventos). Os
// tipos dos argumentos são preenchidos na carga: um deles (wl_surface) vem da biblioteca.
static const struct wl_interface *present_wp_types[6];
static const struct wl_message PRESENT_WP_VIEWPORTER_REQUESTS[] = {
    {"destroy", "", present_wp_types},
    {"get_viewport", "no", present_wp_types + 4},
};
static const struct wl_interface PRESENT_WP_VIEWPORTER = {
    "wp_viewporter", 1, 2, PRESENT_WP_VIEWPORTER_REQUESTS, 0, nullptr};
static const struct wl_message PRESENT_WP_VIEWPORT_REQUESTS[] = {
    {"destroy", "", present_wp_types},
    {"set_source", "ffff", present_wp_types},
    {"set_destination", "ii", present_wp_types},
};
static const struct wl_interface PRESENT_WP_VIEWPORT = {
    "wp_viewport", 1, 3, PRESENT_WP_VIEWPORT_REQUESTS, 0, nullptr};

// Uma requisição para `proxy` na versão dele: sem objeto novo, que destrói `proxy`, ou que cria um
// objeto de `interface` (o lugar do new_id nos argumentos é um ponteiro nulo).
#define PRESENT_WL_SEND(proxy, opcode, ...)                                                   \
    present_wl.proxy_marshal_flags((struct wl_proxy *) (proxy), (opcode), nullptr,            \
                                   present_wl.proxy_get_version((struct wl_proxy *) (proxy)), \
                                   0 __VA_OPT__(, ) __VA_ARGS__)
#define PRESENT_WL_DESTROY(proxy, opcode)                                                     \
    present_wl.proxy_marshal_flags((struct wl_proxy *) (proxy), (opcode), nullptr,            \
                                   present_wl.proxy_get_version((struct wl_proxy *) (proxy)), \
                                   WL_MARSHAL_FLAG_DESTROY)
#define PRESENT_WL_CREATE(proxy, opcode, interface, ...)                                         \
    present_wl.proxy_marshal_flags((struct wl_proxy *) (proxy), (opcode), (interface),           \
                                   present_wl.proxy_get_version((struct wl_proxy *) (proxy)), 0, \
                                   (void *) nullptr __VA_OPT__(, ) __VA_ARGS__)

// Carrega a libwayland-client e acha o que este arquivo usa; uma vez por processo.
static bool present_wl_load(void)
{
    static bool tried = false;
    static bool loaded = false;
    if (tried) {
        return loaded;
    }
    tried = true;
    void *library = dlopen(PRESENT_WL_LIBRARY, RTLD_NOW | RTLD_LOCAL);
    if (library == nullptr) {
        const char *reason = dlerror();
        LOG_WARN("wl_shm indisponível: %s", reason != nullptr ? reason : PRESENT_WL_LIBRARY);
        return false;
    }
    Present_WlLib lib = {0};
    for (u32 i = 0; i < ARRAY_COUNT(PRESENT_WL_SYMBOLS); i++) {
        void *symbol = dlsym(library, PRESENT_WL_SYMBOLS[i].name);
        if (symbol == nullptr) {
            LOG_WARN("wl_shm indisponível: a " PRESENT_WL_LIBRARY " não tem %s (é anterior à 1.20)",
                     PRESENT_WL_SYMBOLS[i].name);
            return false;
        }
        memcpy((u8 *) &lib + PRESENT_WL_SYMBOLS[i].offset, &symbol, sizeof symbol);
    }
    present_wl = lib;
    present_wp_types[4] = &PRESENT_WP_VIEWPORT;
    present_wp_types[5] = lib.surface_interface;
    loaded = true;
    return true;
}

// Acorda o laço da plataforma (seguro em qualquer ponto da thread principal).
static void present_wl_wake(void)
{
    SDL_Event event = {.type = SDL_EVENT_USER};
    (void) SDL_PushEvent(&event);
}

typedef struct Present_Wayland Present_Wayland;

typedef struct Present_WlBuffer {
    Present_Wayland *owner;
    struct wl_buffer *buffer; // nullptr: vaga livre
    u32 *pixels;
    u64 bytes;
    i32 width, height; // pixels; stride = width
    bool busy;         // com o compositor (anexado e ainda não solto)
    bool retired;      // de outro tamanho: destruído quando o compositor o soltar
    R_Canvas canvas;   // o que está pintado nele
} Present_WlBuffer;

// Os globais do compositor que a apresentação usa (nullptr: o compositor não tem).
typedef struct Present_WlGlobals {
    struct wl_proxy *shm;
    struct wl_proxy *compositor;
    struct wl_proxy *subcompositor;
    struct wl_proxy *viewporter;
} Present_WlGlobals;

struct Present_Wayland {
    struct wl_display *display;
    struct wl_surface *window; // a superfície da janela (do SDL)
    Present_WlGlobals globals;
    // A subsuperfície com os pixels (nullptr: eles vão na superfície da janela).
    struct wl_proxy *content;
    struct wl_proxy *subsurface;
    struct wl_proxy *viewport;
    i32 destination_width, destination_height; // o destino do viewport em vigor (tamanho lógico)
    Present_WlBuffer backing;                  // 1 × 1, na superfície da janela, por baixo
    struct wl_callback *frame; // o frame callback pedido no último commit (nullptr: nenhum)
    bool frame_done;           // e ele já chegou: o compositor espera o próximo quadro
    bool wake_on_frame;        // o laço espera o frame callback
    bool wake_on_release;      // o laço espera um buffer solto
    i32 front;                 // o buffer na tela (-1: nenhum)
    i32 current;               // o entregue para o quadro em curso (-1: nenhum)
    i32 last;                  // o último pintado, mesmo sem ter ido para a tela (-1: nenhum)
    Present_WlBuffer slots[PRESENT_WL_SLOTS];
};

// ---- Os globais -------------------------------------------------------------------------------

static void present_wl_global(void *data, struct wl_registry *registry, u32 name,
                              const char *interface, u32 version)
{
    Present_WlGlobals *g = data;
    const struct wl_interface *wanted = nullptr;
    struct wl_proxy **slot = nullptr;
    u32 bind = 1;
    if (strcmp(interface, "wl_shm") == 0) {
        wanted = present_wl.shm_interface; // a versão 1 basta (create_pool, XRGB8888)
        slot = &g->shm;
    } else if (strcmp(interface, "wl_compositor") == 0 && version >= 4) {
        wanted = present_wl.compositor_interface; // a 4 traz o damage_buffer da superfície
        slot = &g->compositor;
        bind = 4;
    } else if (strcmp(interface, "wl_subcompositor") == 0) {
        wanted = present_wl.subcompositor_interface;
        slot = &g->subcompositor;
    } else if (strcmp(interface, "wp_viewporter") == 0) {
        wanted = &PRESENT_WP_VIEWPORTER;
        slot = &g->viewporter;
    }
    if (slot != nullptr && *slot == nullptr) {
        *slot =
            present_wl.proxy_marshal_flags((struct wl_proxy *) registry, WL_REGISTRY_BIND, wanted,
                                           bind, 0, name, wanted->name, bind, (void *) nullptr);
    }
}

static void present_wl_global_remove(void *data, struct wl_registry *registry, u32 name)
{
    (void) data;
    (void) registry;
    (void) name;
}

// Os listeners não são const: a libwayland os recebe por ponteiro não const.
static struct wl_registry_listener present_wl_registry_listener = {
    .global = present_wl_global,
    .global_remove = present_wl_global_remove,
};

// Os globais da conexão do SDL, achados numa fila própria (os eventos do registro não passam pelo
// SDL) e depois postos na fila padrão.
static void present_wl_bind(struct wl_display *display, Present_WlGlobals *g)
{
    struct wl_event_queue *queue = present_wl.display_create_queue(display);
    if (queue == nullptr) {
        return;
    }
    struct wl_display *wrapper = present_wl.proxy_create_wrapper(display);
    if (wrapper != nullptr) {
        present_wl.proxy_set_queue((struct wl_proxy *) wrapper, queue);
        struct wl_proxy *registry =
            PRESENT_WL_CREATE(wrapper, WL_DISPLAY_GET_REGISTRY, present_wl.registry_interface);
        present_wl.proxy_wrapper_destroy(wrapper);
        if (registry != nullptr) {
            present_wl.proxy_add_listener(registry, (void (**)(void)) &present_wl_registry_listener,
                                          g);
            (void) present_wl.display_roundtrip_queue(display, queue);
            present_wl.proxy_destroy(registry);
        }
    }
    struct wl_proxy *all[] = {g->shm, g->compositor, g->subcompositor, g->viewporter};
    for (u32 i = 0; i < ARRAY_COUNT(all); i++) {
        if (all[i] != nullptr) {
            present_wl.proxy_set_queue(all[i], nullptr); // a fila padrão
        }
    }
    present_wl.event_queue_destroy(queue);
}

static void present_wl_unbind(Present_WlGlobals *g)
{
    if (g->viewporter != nullptr) {
        PRESENT_WL_DESTROY(g->viewporter, PRESENT_WP_VIEWPORTER_DESTROY);
    }
    if (g->subcompositor != nullptr) {
        PRESENT_WL_DESTROY(g->subcompositor, WL_SUBCOMPOSITOR_DESTROY);
    }
    if (g->compositor != nullptr) {
        present_wl.proxy_destroy(g->compositor); // o wl_compositor não tem destroy
    }
    if (g->shm != nullptr) {
        present_wl.proxy_destroy(g->shm); // o release do wl_shm é da versão 2
    }
    *g = (Present_WlGlobals) {0};
}

// ---- Buffers -------------------------------------------------------------------------------

static void present_wl_buffer_destroy(Present_WlBuffer *b)
{
    if (b->buffer != nullptr) {
        PRESENT_WL_DESTROY(b->buffer, WL_BUFFER_DESTROY);
    }
    if (b->pixels != nullptr) {
        munmap(b->pixels, b->bytes);
    }
    Present_Wayland *owner = b->owner;
    if (b >= owner->slots && b < owner->slots + PRESENT_WL_SLOTS) {
        i32 index = (i32) (b - owner->slots);
        if (owner->front == index) {
            owner->front = -1;
        }
        if (owner->last == index) {
            owner->last = -1;
        }
    }
    *b = (Present_WlBuffer) {.owner = owner};
}

static void present_wl_release(void *data, struct wl_buffer *buffer)
{
    (void) buffer;
    ASSERT(SDL_IsMainThread()); // o SDL despacha a fila padrão na thread principal
    Present_WlBuffer *b = data;
    Present_Wayland *wl = b->owner;
    b->busy = false;
    if (b->retired) {
        present_wl_buffer_destroy(b);
    }
    if (wl->wake_on_release) {
        wl->wake_on_release = false;
        present_wl_wake();
    }
}

static struct wl_buffer_listener present_wl_buffer_listener = {.release = present_wl_release};

// Um wl_buffer de width × height pixels no formato `format` (WL_SHM_FORMAT_*), na memória
// compartilhada (`pixels`, `bytes`: o mapeamento, que quem chama desfaz com munmap). nullptr (com o
// motivo no log) se o sistema não dá a memória.
static struct wl_proxy *present_wl_shm_buffer(struct wl_proxy *shm, i32 width, i32 height,
                                              u32 format, u32 **pixels_out, u64 *bytes_out)
{
    u64 bytes = (u64) width * (u64) height * sizeof(u32);
    if (bytes > (u64) INT32_MAX) { // o tamanho do pool é um int32 no protocolo
        LOG_ERROR("wl_shm: janela grande demais (%dx%d pixels)", width, height);
        return nullptr;
    }
    // Um nome só para criar, apagado na hora: o arquivo existe só enquanto houver quem o use.
    static u32 serial = 0;
    char name[64];
    (void) snprintf(name, sizeof name, "/mentoria-%ld-%u", (long) getpid(), ++serial);
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        LOG_ERROR("wl_shm: shm_open: %s", strerror(errno));
        return nullptr;
    }
    (void) shm_unlink(name);
    int reserved = posix_fallocate(fd, 0, (off_t) bytes);
    if (reserved != 0) {
        LOG_ERROR("wl_shm: sem memória para um quadro de %dx%d pixels: %s", width, height,
                  strerror(reserved));
        close(fd);
        return nullptr;
    }
    void *pixels = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (pixels == MAP_FAILED) {
        LOG_ERROR("wl_shm: mmap: %s", strerror(errno));
        close(fd);
        return nullptr;
    }
    struct wl_proxy *pool =
        PRESENT_WL_CREATE(shm, WL_SHM_CREATE_POOL, present_wl.shm_pool_interface, fd, (i32) bytes);
    close(fd); // o compositor recebeu a cópia dele; a nossa fica no mmap
    struct wl_proxy *buffer = nullptr;
    if (pool != nullptr) {
        buffer = PRESENT_WL_CREATE(pool, WL_SHM_POOL_CREATE_BUFFER, present_wl.buffer_interface, 0,
                                   width, height, width * (i32) sizeof(u32), format);
        PRESENT_WL_DESTROY(pool, WL_SHM_POOL_DESTROY); // o buffer segura a memória do pool
    }
    if (buffer == nullptr) {
        LOG_ERROR("wl_shm: o buffer não foi criado");
        munmap(pixels, bytes);
        return nullptr;
    }
    *pixels_out = pixels;
    *bytes_out = bytes;
    return buffer;
}

// Um buffer de width × height pixels em `b`. false (com o motivo no log) se o sistema não dá a
// memória.
static bool present_wl_buffer_create(Present_Wayland *wl, Present_WlBuffer *b, i32 width,
                                     i32 height)
{
    u32 *pixels = nullptr;
    u64 bytes = 0;
    struct wl_proxy *buffer = present_wl_shm_buffer(wl->globals.shm, width, height,
                                                    (u32) WL_SHM_FORMAT_XRGB8888, &pixels, &bytes);
    if (buffer == nullptr) {
        return false;
    }
    *b = (Present_WlBuffer) {
        .owner = wl,
        .buffer = (struct wl_buffer *) buffer,
        .pixels = pixels,
        .bytes = bytes,
        .width = width,
        .height = height,
    };
    present_wl.proxy_add_listener(buffer, (void (**)(void)) &present_wl_buffer_listener, b);
    return true;
}

// ---- Frame callback ------------------------------------------------------------------------

static void present_wl_frame_done(void *data, struct wl_callback *callback, u32 time)
{
    (void) time;
    ASSERT(SDL_IsMainThread());
    Present_Wayland *wl = data;
    present_wl.proxy_destroy((struct wl_proxy *) callback);
    wl->frame = nullptr;
    wl->frame_done = true;
    if (wl->wake_on_frame) {
        wl->wake_on_frame = false;
        present_wl_wake();
    }
}

static struct wl_callback_listener present_wl_frame_listener = {.done = present_wl_frame_done};

// ---- A subsuperfície -----------------------------------------------------------------------

// A subsuperfície dos pixels sobre a janela: sem entrada, fora de sincronia com a janela (cada
// commit nosso vale na hora), com o próprio viewport. false se o compositor ou o SDL não dão o
// que ela precisa (os pixels vão na superfície da janela).
static bool present_wl_content_open(Present_Wayland *wl, SDL_Window *window)
{
    const Present_WlGlobals *g = &wl->globals;
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    if (g->compositor == nullptr || g->subcompositor == nullptr || g->viewporter == nullptr ||
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_VIEWPORT_POINTER, nullptr) ==
            nullptr) {
        return false;
    }
    wl->content = PRESENT_WL_CREATE(g->compositor, WL_COMPOSITOR_CREATE_SURFACE,
                                    present_wl.surface_interface);
    if (wl->content == nullptr) {
        return false;
    }
    wl->subsurface = PRESENT_WL_CREATE(g->subcompositor, WL_SUBCOMPOSITOR_GET_SUBSURFACE,
                                       present_wl.subsurface_interface, wl->content, wl->window);
    wl->viewport = PRESENT_WL_CREATE(g->viewporter, PRESENT_WP_VIEWPORTER_GET_VIEWPORT,
                                     &PRESENT_WP_VIEWPORT, wl->content);
    struct wl_proxy *region =
        PRESENT_WL_CREATE(g->compositor, WL_COMPOSITOR_CREATE_REGION, present_wl.region_interface);
    if (wl->subsurface == nullptr || wl->viewport == nullptr || region == nullptr) {
        if (region != nullptr) {
            PRESENT_WL_DESTROY(region, WL_REGION_DESTROY);
        }
        return false;
    }
    PRESENT_WL_SEND(wl->subsurface, WL_SUBSURFACE_SET_DESYNC);
    PRESENT_WL_SEND(wl->content, WL_SURFACE_SET_INPUT_REGION, region); // vazia: a entrada passa
    PRESENT_WL_DESTROY(region, WL_REGION_DESTROY);
    return true;
}

static void present_wl_content_close(Present_Wayland *wl)
{
    if (wl->viewport != nullptr) {
        PRESENT_WL_DESTROY(wl->viewport, PRESENT_WP_VIEWPORT_DESTROY);
    }
    if (wl->subsurface != nullptr) {
        PRESENT_WL_DESTROY(wl->subsurface, WL_SUBSURFACE_DESTROY);
    }
    if (wl->content != nullptr) {
        PRESENT_WL_DESTROY(wl->content, WL_SURFACE_DESTROY);
    }
    wl->viewport = nullptr;
    wl->subsurface = nullptr;
    wl->content = nullptr;
}

// A superfície da janela com o buffer de 1 × 1 que o viewport dela estica (o mapa da janela: sem
// buffer, ela não aparece, nem a subsuperfície). De novo a cada vez que a janela aparece (o SDL
// tira o buffer ao mostrá-la).
static bool present_wl_backing(Present_Wayland *wl)
{
    if (wl->backing.buffer == nullptr && !present_wl_buffer_create(wl, &wl->backing, 1, 1)) {
        return false;
    }
    wl->backing.pixels[0] = 0x050F0Du; // o fundo da abertura, se algo dele aparecer
    PRESENT_WL_SEND(wl->window, WL_SURFACE_ATTACH, wl->backing.buffer, 0, 0);
    PRESENT_WL_SEND(wl->window, WL_SURFACE_DAMAGE_BUFFER, 0, 0, 1, 1);
    PRESENT_WL_SEND(wl->window, WL_SURFACE_COMMIT);
    return true;
}

// ---- A apresentação ------------------------------------------------------------------------

// Liga à janela; false (com o motivo no log) se não der (falta a biblioteca, a superfície ou o
// wl_shm). `direct`: os pixels na superfície da janela, sem a subsuperfície.
static bool present_wl_open(Present_Wayland *wl, SDL_Window *window, bool direct)
{
    *wl = (Present_Wayland) {.front = -1, .current = -1, .last = -1};
    wl->backing.owner = wl;
    for (u32 i = 0; i < PRESENT_WL_SLOTS; i++) {
        wl->slots[i].owner = wl;
    }
    if (!present_wl_load()) {
        return false;
    }
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    wl->display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
    wl->window = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    if (wl->display == nullptr || wl->window == nullptr) {
        LOG_WARN("wl_shm indisponível: a janela não tem superfície Wayland");
        return false;
    }
    present_wl_bind(wl->display, &wl->globals);
    if (wl->globals.shm == nullptr) {
        LOG_WARN("wl_shm indisponível: o compositor não o anuncia");
        return false;
    }
    if (present_wl.proxy_get_version((struct wl_proxy *) wl->window) <
        WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION) {
        LOG_WARN("wl_shm indisponível: a superfície da janela é anterior ao damage_buffer");
        return false;
    }
    if (!direct && !present_wl_content_open(wl, window)) {
        present_wl_content_close(wl);
        LOG_INFO("wl_shm sem subsuperfície: o compositor recebe a janela inteira a cada quadro");
    }
    return true;
}

static void present_wl_close(Present_Wayland *wl)
{
    if (wl->display == nullptr) {
        return;
    }
    if (wl->frame != nullptr) {
        present_wl.proxy_destroy((struct wl_proxy *) wl->frame);
    }
    present_wl_content_close(wl);
    for (u32 i = 0; i < PRESENT_WL_SLOTS; i++) {
        present_wl_buffer_destroy(&wl->slots[i]);
    }
    present_wl_buffer_destroy(&wl->backing);
    present_wl_unbind(&wl->globals);
    (void) present_wl.display_flush(wl->display);
    *wl = (Present_Wayland) {0};
}

// O buffer do quadro: o da tela, se solto; senão outro solto do tamanho; senão um novo numa vaga.
static Bitmap present_wl_begin(Present_Wayland *wl, i32 width, i32 height, R_Canvas **canvas)
{
    wl->current = -1;
    for (u32 i = 0; i < PRESENT_WL_SLOTS; i++) {
        Present_WlBuffer *b = &wl->slots[i];
        if (b->buffer == nullptr || (b->width == width && b->height == height)) {
            continue;
        }
        if (b->busy) {
            b->retired = true;
        } else {
            present_wl_buffer_destroy(b);
        }
    }
    i32 chosen = -1;
    if (wl->front >= 0 && !wl->slots[wl->front].busy && !wl->slots[wl->front].retired) {
        chosen = wl->front;
    }
    for (u32 i = 0; i < PRESENT_WL_SLOTS && chosen < 0; i++) {
        const Present_WlBuffer *b = &wl->slots[i];
        if (b->buffer != nullptr && !b->busy && !b->retired) {
            chosen = (i32) i;
        }
    }
    for (u32 i = 0; i < PRESENT_WL_SLOTS && chosen < 0; i++) {
        if (wl->slots[i].buffer == nullptr) {
            if (!present_wl_buffer_create(wl, &wl->slots[i], width, height)) {
                return (Bitmap) {0};
            }
            chosen = (i32) i;
        }
    }
    if (chosen < 0) {
        wl->wake_on_release = true; // todos com o compositor: o próximo "release" acorda o laço
        return (Bitmap) {0};
    }
    Present_WlBuffer *b = &wl->slots[chosen];
    wl->current = chosen;
    *canvas = &b->canvas;
    return (Bitmap) {.pixels = b->pixels, .width = width, .height = height, .stride = width};
}

// Manda à tela o buffer pintado neste quadro (ou, sem ele, o último pintado, se a janela precisa
// recebê-lo: `pending`). Devolve false se a janela continua precisando (ainda oculta).
static bool present_wl_end(Present_Wayland *wl, SDL_Window *window, bool drawn, RectI dirty,
                           bool pending)
{
    i32 index = wl->current >= 0 ? wl->current : wl->last;
    wl->current = -1;
    if (index < 0) {
        return !pending;
    }
    wl->last = index;
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) != 0) {
        return false; // sem buffer antes de a janela aparecer; o primeiro depois vai inteiro
    }
    Present_WlBuffer *b = &wl->slots[index];
    // O tamanho lógico da janela agora contra o que a subsuperfície mostra: conferido a cada
    // quadro, sem depender do EXPOSED que o SDL manda depois de uma configuração.
    struct wl_proxy *surface =
        wl->content != nullptr ? wl->content : (struct wl_proxy *) wl->window;
    i32 w = 0;
    i32 h = 0;
    bool resized = wl->content != nullptr && SDL_GetWindowSize(window, &w, &h) && w > 0 && h > 0 &&
                   (w != wl->destination_width || h != wl->destination_height);
    RectI damage = {0, 0, b->width, b->height};
    if (!pending && !resized && wl->front == index) {
        damage = drawn ? dirty : (RectI) {0};
    } else if (!pending && !resized && wl->front >= 0) {
        damage =
            app_canvas_difference(&b->canvas, &wl->slots[wl->front].canvas, b->width, b->height);
    }
    if (recti_is_empty(damage)) {
        return true;
    }
    // A janela que mudou de tamanho (ou acabou de aparecer) recebe as duas superfícies de uma vez:
    // a nossa em sincronia, guardada até o commit da do SDL, que leva a confirmação do tamanho
    // (o ack_configure do SDL vale nele). O compositor mede a janela pelas duas superfícies; a
    // nossa ainda no tamanho velho nesse commit deixaria a moldura no tamanho velho (encolher a
    // janela deixava um vão sem nada), e o commit só dela não mede a janela de novo.
    bool together = wl->content != nullptr && (pending || resized);
    if (together && wl->backing.buffer == nullptr &&
        !present_wl_buffer_create(wl, &wl->backing, 1, 1)) {
        return false;
    }
    if (together) {
        PRESENT_WL_SEND(wl->subsurface, WL_SUBSURFACE_SET_SYNC);
    }
    if (resized) {
        PRESENT_WL_SEND(wl->viewport, PRESENT_WP_VIEWPORT_SET_DESTINATION, w, h);
        wl->destination_width = w;
        wl->destination_height = h;
    }
    PRESENT_WL_SEND(surface, WL_SURFACE_ATTACH, b->buffer, 0, 0);
    PRESENT_WL_SEND(surface, WL_SURFACE_DAMAGE_BUFFER, damage.x0, damage.y0, recti_width(damage),
                    recti_height(damage));
    if (wl->frame == nullptr) {
        wl->frame = (struct wl_callback *) PRESENT_WL_CREATE(surface, WL_SURFACE_FRAME,
                                                             present_wl.callback_interface);
        if (wl->frame != nullptr) {
            present_wl.proxy_add_listener((struct wl_proxy *) wl->frame,
                                          (void (**)(void)) &present_wl_frame_listener, wl);
        }
    }
    wl->frame_done = false;
    wl->wake_on_frame = false;
    PRESENT_WL_SEND(surface, WL_SURFACE_COMMIT);
    if (together) {
        (void) present_wl_backing(wl); // o buffer já existe: só o commit da janela
        PRESENT_WL_SEND(wl->subsurface, WL_SUBSURFACE_SET_DESYNC);
    }
    (void) present_wl.display_flush(wl->display);
    b->busy = true;
    wl->front = index;
    return true;
}

// O app vai ficar parado: ficam o buffer da tela e um de reserva (os quadros alternam entre os
// dois); os outros soltos, criados quando o compositor demorou a soltar um buffer numa animação (a
// abertura), saem. Cada um tem o tamanho da janela (8 MB numa de 1920 × 1040), e sem isto os da
// abertura ficariam até o fim.
static void present_wl_trim(Present_Wayland *wl)
{
    bool spare = false;
    for (u32 i = 0; i < PRESENT_WL_SLOTS; i++) {
        Present_WlBuffer *b = &wl->slots[i];
        if (b->buffer == nullptr || (i32) i == wl->front || b->busy) {
            continue;
        }
        if (!spare && !b->retired) {
            spare = true;
        } else {
            present_wl_buffer_destroy(b);
        }
    }
}

// Quando começar o próximo quadro de uma animação: quando o compositor pedir (o frame callback
// pendente; até dois períodos, se ele não vier, como com a janela minimizada), já (ele já pediu)
// ou, sem commit no último quadro, um período depois.
static u64 present_wl_next_frame(Present_Wayland *wl, u64 start, u64 period)
{
    if (wl->frame != nullptr) {
        wl->wake_on_frame = true;
        return start + 2 * period;
    }
    if (wl->frame_done) {
        // O compositor já pediu este quadro; o pedido vale uma vez: sem commit novo (só a folha
        // das notificações animando, a janela igual), o seguinte espera um período.
        wl->frame_done = false;
        return start;
    }
    return start + period;
}
