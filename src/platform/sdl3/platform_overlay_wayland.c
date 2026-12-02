// platform_overlay_wayland.c — a folha das notificações de fora no Wayland (docs/arquitetura.md,
// "Notificações"): uma superfície nossa na camada `overlay` do wlr-layer-shell (o KWin, o Sway, o
// Hyprland a têm; o GNOME não: lá a folha não existe e as notificações esperam o foco dentro da
// janela), ancorada no canto superior direito, sem teclado (não rouba o foco de ninguém), com a
// região de entrada só nos cartões (o clique fora deles passa para o que está atrás). Os pixels são
// ARGB pré-multiplicado (app_overlay_frame), num wl_shm, com o viewport na escala do monitor.
//
// O mouse: um wl_pointer nosso, do mesmo assento do SDL (o compositor manda os eventos a todos os
// ponteiros do cliente); só os da nossa superfície viram entrada da folha, e o SDL ignora os da
// superfície que não é dele. O cursor vem do wp_cursor_shape (a seta e a mão). O clique na ação
// pede ao compositor que ative a janela do app (xdg_activation, com o serial do clique).
//
// Entra na unidade por platform_present.c, depois de platform_wayland.c (a carga da biblioteca, as
// macros das requisições e o buffer em memória compartilhada).

// ---- Os protocolos (as tabelas que o wayland-scanner geraria) -----------------------------------

// zwlr_layer_shell_v1 e zwlr_layer_surface_v1 (wlr-layer-shell-unstable-v1.xml).
#define OVERLAY_WL_LAYER_SHELL_GET_SURFACE     0
#define OVERLAY_WL_LAYER_SHELL_DESTROY         1 // desde a versão 3
#define OVERLAY_WL_LAYER_SURFACE_SET_SIZE      0
#define OVERLAY_WL_LAYER_SURFACE_SET_ANCHOR    1
#define OVERLAY_WL_LAYER_SURFACE_SET_EXCLUSIVE 2
#define OVERLAY_WL_LAYER_SURFACE_SET_MARGIN    3
#define OVERLAY_WL_LAYER_SURFACE_SET_KEYBOARD  4
#define OVERLAY_WL_LAYER_SURFACE_ACK_CONFIGURE 6
#define OVERLAY_WL_LAYER_SURFACE_DESTROY       7
#define OVERLAY_WL_LAYER_OVERLAY               3
#define OVERLAY_WL_ANCHOR_TOP                  1u
#define OVERLAY_WL_ANCHOR_RIGHT                8u
// xdg_activation_v1 e xdg_activation_token_v1 (xdg-activation-v1.xml).
#define OVERLAY_WL_ACTIVATION_DESTROY   0
#define OVERLAY_WL_ACTIVATION_GET_TOKEN 1
#define OVERLAY_WL_ACTIVATION_ACTIVATE  2
#define OVERLAY_WL_TOKEN_SET_SERIAL     0
#define OVERLAY_WL_TOKEN_SET_SURFACE    2
#define OVERLAY_WL_TOKEN_COMMIT         3
#define OVERLAY_WL_TOKEN_DESTROY        4
// wp_cursor_shape_manager_v1 e wp_cursor_shape_device_v1 (cursor-shape-v1.xml).
#define OVERLAY_WL_CURSOR_MANAGER_DESTROY     0
#define OVERLAY_WL_CURSOR_MANAGER_GET_POINTER 1
#define OVERLAY_WL_CURSOR_DEVICE_DESTROY      0
#define OVERLAY_WL_CURSOR_DEVICE_SET_SHAPE    1
#define OVERLAY_WL_SHAPE_DEFAULT              1u
#define OVERLAY_WL_SHAPE_POINTER              2u
#define OVERLAY_WL_BUTTON_LEFT                0x110u // BTN_LEFT, linux/input-event-codes.h

// Os tipos dos argumentos: [0] nada, [1] a superfície de camada, [2] wl_surface, [3] wl_output,
// [4] o token, [5] wl_seat, [6] o dispositivo do cursor, [7] wl_pointer; preenchidos na carga.
static const struct wl_interface *overlay_wl_types[8];

static const struct wl_message OVERLAY_WL_LAYER_SHELL_REQUESTS[] = {
    {"get_layer_surface", "no?ous", overlay_wl_types + 1},
    {"destroy", "3", overlay_wl_types},
};
static const struct wl_interface OVERLAY_WL_LAYER_SHELL = {
    "zwlr_layer_shell_v1", 3, 2, OVERLAY_WL_LAYER_SHELL_REQUESTS, 0, nullptr};
static const struct wl_message OVERLAY_WL_LAYER_SURFACE_REQUESTS[] = {
    {"set_size", "uu", overlay_wl_types},
    {"set_anchor", "u", overlay_wl_types},
    {"set_exclusive_zone", "i", overlay_wl_types},
    {"set_margin", "iiii", overlay_wl_types},
    {"set_keyboard_interactivity", "u", overlay_wl_types},
    {"get_popup", "o", overlay_wl_types},
    {"ack_configure", "u", overlay_wl_types},
    {"destroy", "", overlay_wl_types},
    {"set_layer", "2u", overlay_wl_types},
};
static const struct wl_message OVERLAY_WL_LAYER_SURFACE_EVENTS[] = {
    {"configure", "uuu", overlay_wl_types},
    {"closed", "", overlay_wl_types},
};
static const struct wl_interface OVERLAY_WL_LAYER_SURFACE = {
    "zwlr_layer_surface_v1",           3, 9,
    OVERLAY_WL_LAYER_SURFACE_REQUESTS, 2, OVERLAY_WL_LAYER_SURFACE_EVENTS};

static const struct wl_message OVERLAY_WL_ACTIVATION_REQUESTS[] = {
    {"destroy", "", overlay_wl_types},
    {"get_activation_token", "n", overlay_wl_types + 4},
    {"activate", "so", overlay_wl_types + 1}, // o objeto: uma wl_surface (overlay_wl_types[2])
};
static const struct wl_interface OVERLAY_WL_ACTIVATION = {
    "xdg_activation_v1", 1, 3, OVERLAY_WL_ACTIVATION_REQUESTS, 0, nullptr};
static const struct wl_message OVERLAY_WL_TOKEN_REQUESTS[] = {
    {"set_serial", "uo", overlay_wl_types + 4}, // o objeto: o wl_seat (overlay_wl_types[5])
    {"set_app_id", "s", overlay_wl_types},      {"set_surface", "o", overlay_wl_types + 2},
    {"commit", "", overlay_wl_types},           {"destroy", "", overlay_wl_types},
};
static const struct wl_message OVERLAY_WL_TOKEN_EVENTS[] = {
    {"done", "s", overlay_wl_types},
};
static const struct wl_interface OVERLAY_WL_TOKEN = {
    "xdg_activation_token_v1", 1, 5, OVERLAY_WL_TOKEN_REQUESTS, 1, OVERLAY_WL_TOKEN_EVENTS};

static const struct wl_message OVERLAY_WL_CURSOR_MANAGER_REQUESTS[] = {
    {"destroy", "", overlay_wl_types},
    {"get_pointer", "no", overlay_wl_types + 6},
    {"get_tablet_tool_v2", "no", overlay_wl_types},
};
static const struct wl_interface OVERLAY_WL_CURSOR_MANAGER = {
    "wp_cursor_shape_manager_v1", 1, 3, OVERLAY_WL_CURSOR_MANAGER_REQUESTS, 0, nullptr};
static const struct wl_message OVERLAY_WL_CURSOR_DEVICE_REQUESTS[] = {
    {"destroy", "", overlay_wl_types},
    {"set_shape", "uu", overlay_wl_types},
};
static const struct wl_interface OVERLAY_WL_CURSOR_DEVICE = {
    "wp_cursor_shape_device_v1", 1, 2, OVERLAY_WL_CURSOR_DEVICE_REQUESTS, 0, nullptr};

static void overlay_wl_types_fill(void)
{
    overlay_wl_types[1] = &OVERLAY_WL_LAYER_SURFACE;
    overlay_wl_types[2] = present_wl.surface_interface;
    overlay_wl_types[3] = present_wl.output_interface;
    overlay_wl_types[4] = &OVERLAY_WL_TOKEN;
    overlay_wl_types[5] = present_wl.seat_interface;
    overlay_wl_types[6] = &OVERLAY_WL_CURSOR_DEVICE;
    overlay_wl_types[7] = present_wl.pointer_interface;
}

// ---- O estado -----------------------------------------------------------------------------------

#define OVERLAY_WL_BUFFERS 2u
#define OVERLAY_WL_EVENTS  64u

typedef struct Overlay_WlBuffer {
    struct wl_proxy *buffer; // nullptr: vaga livre
    u32 *pixels;
    u64 bytes;
    i32 width, height;
    bool busy; // com o compositor
} Overlay_WlBuffer;

typedef struct Overlay_Wl {
    bool available; // o compositor tem a camada (e a memória compartilhada)
    struct wl_display *display;
    struct wl_surface *app_surface; // a da janela do app (a ativação)
    // Os globais (nullptr: o compositor não tem).
    struct wl_proxy *shm, *compositor, *viewporter, *layer_shell, *seat, *activation,
        *cursor_manager;
    struct wl_proxy *pointer, *cursor_device;
    // A folha (nullptr: fechada).
    struct wl_proxy *surface, *layer, *viewport;
    bool configured;
    bool closed;             // o compositor fechou a folha: refazer
    i32 width_dp, height_dp; // o tamanho combinado com o compositor (dp)
    Overlay_WlBuffer buffers[OVERLAY_WL_BUFFERS];
    u32 *scratch; // a segunda passada do alvo transparente (r_end_transparent)
    u64 scratch_bytes;
    // O mouse na folha.
    bool inside;
    V2 mouse;         // dp
    u32 buttons;      // bits (1 << MouseButton)
    u32 enter_serial; // o do último enter (o cursor)
    u32 press_serial; // o do último botão apertado (a ativação)
    UI_Cursor cursor; // o que o cursor mostra agora
    InputEvent events[OVERLAY_WL_EVENTS];
    u32 event_count;
    struct wl_proxy *token; // o pedido de ativação em curso
} Overlay_Wl;

static void overlay_wl_push(Overlay_Wl *o, InputEvent event)
{
    if (o->event_count < OVERLAY_WL_EVENTS) {
        o->events[o->event_count++] = event;
    }
    present_wl_wake();
}

// ---- O mouse ------------------------------------------------------------------------------------

static void overlay_wl_set_cursor(Overlay_Wl *o, UI_Cursor cursor)
{
    if (o->cursor_device == nullptr || o->enter_serial == 0) {
        return;
    }
    u32 shape = cursor == UI_CURSOR_POINTER ? OVERLAY_WL_SHAPE_POINTER : OVERLAY_WL_SHAPE_DEFAULT;
    PRESENT_WL_SEND(o->cursor_device, OVERLAY_WL_CURSOR_DEVICE_SET_SHAPE, o->enter_serial, shape);
    o->cursor = cursor;
}

static void overlay_wl_enter(void *data, struct wl_pointer *pointer, u32 serial,
                             struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y)
{
    (void) pointer;
    Overlay_Wl *o = data;
    if ((struct wl_proxy *) surface != o->surface || o->surface == nullptr) {
        return;
    }
    o->inside = true;
    o->enter_serial = serial;
    o->mouse = v2((f32) wl_fixed_to_double(x), (f32) wl_fixed_to_double(y));
    overlay_wl_set_cursor(o, UI_CURSOR_DEFAULT);
    overlay_wl_push(o, (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE});
}

static void overlay_wl_leave(void *data, struct wl_pointer *pointer, u32 serial,
                             struct wl_surface *surface)
{
    (void) pointer;
    (void) serial;
    Overlay_Wl *o = data;
    if (!o->inside || (struct wl_proxy *) surface != o->surface) {
        return;
    }
    o->inside = false;
    o->buttons = 0;
    o->enter_serial = 0;
    overlay_wl_push(o, (InputEvent) {.kind = INPUT_EVENT_MOUSE_LEAVE});
}

static void overlay_wl_motion(void *data, struct wl_pointer *pointer, u32 time, wl_fixed_t x,
                              wl_fixed_t y)
{
    (void) pointer;
    (void) time;
    Overlay_Wl *o = data;
    if (!o->inside) {
        return; // o movimento sobre outra superfície do app (a do SDL)
    }
    o->mouse = v2((f32) wl_fixed_to_double(x), (f32) wl_fixed_to_double(y));
    overlay_wl_push(o, (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE});
}

static void overlay_wl_button(void *data, struct wl_pointer *pointer, u32 serial, u32 time,
                              u32 button, u32 state)
{
    (void) pointer;
    (void) time;
    Overlay_Wl *o = data;
    if (!o->inside || button != OVERLAY_WL_BUTTON_LEFT) {
        return;
    }
    bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
    u32 bit = 1u << MOUSE_BUTTON_LEFT;
    o->buttons = down ? o->buttons | bit : o->buttons & ~bit;
    if (down) {
        o->press_serial = serial;
    }
    overlay_wl_push(o, (InputEvent) {.kind = down ? INPUT_EVENT_MOUSE_DOWN : INPUT_EVENT_MOUSE_UP,
                                     .button = MOUSE_BUTTON_LEFT});
}

// Os eventos que a folha não usa (a roda, a moldura dos eventos): a libwayland pede um para cada.
static void overlay_wl_axis(void *data, struct wl_pointer *pointer, u32 time, u32 axis,
                            wl_fixed_t value)
{
    (void) data, (void) pointer, (void) time, (void) axis, (void) value;
}
static void overlay_wl_pointer_frame(void *data, struct wl_pointer *pointer)
{
    (void) data, (void) pointer;
}
static void overlay_wl_axis_source(void *data, struct wl_pointer *pointer, u32 source)
{
    (void) data, (void) pointer, (void) source;
}
static void overlay_wl_axis_stop(void *data, struct wl_pointer *pointer, u32 time, u32 axis)
{
    (void) data, (void) pointer, (void) time, (void) axis;
}
static void overlay_wl_axis_discrete(void *data, struct wl_pointer *pointer, u32 axis, i32 steps)
{
    (void) data, (void) pointer, (void) axis, (void) steps;
}

// Até a versão 5 do ponteiro (o assento é ligado nela): sem eventos que este listener não tenha.
static struct wl_pointer_listener overlay_wl_pointer_listener = {
    .enter = overlay_wl_enter,
    .leave = overlay_wl_leave,
    .motion = overlay_wl_motion,
    .button = overlay_wl_button,
    .axis = overlay_wl_axis,
    .frame = overlay_wl_pointer_frame,
    .axis_source = overlay_wl_axis_source,
    .axis_stop = overlay_wl_axis_stop,
    .axis_discrete = overlay_wl_axis_discrete,
};

static void overlay_wl_capabilities(void *data, struct wl_seat *seat, u32 caps)
{
    Overlay_Wl *o = data;
    if ((caps & (u32) WL_SEAT_CAPABILITY_POINTER) == 0 || o->pointer != nullptr) {
        return;
    }
    o->pointer = PRESENT_WL_CREATE(seat, WL_SEAT_GET_POINTER, present_wl.pointer_interface);
    if (o->pointer == nullptr) {
        return;
    }
    present_wl.proxy_add_listener(o->pointer, (void (**)(void)) &overlay_wl_pointer_listener, o);
    if (o->cursor_manager != nullptr) {
        o->cursor_device =
            PRESENT_WL_CREATE(o->cursor_manager, OVERLAY_WL_CURSOR_MANAGER_GET_POINTER,
                              &OVERLAY_WL_CURSOR_DEVICE, o->pointer);
    }
}

static void overlay_wl_seat_name(void *data, struct wl_seat *seat, const char *name)
{
    (void) data, (void) seat, (void) name;
}

static struct wl_seat_listener overlay_wl_seat_listener = {
    .capabilities = overlay_wl_capabilities,
    .name = overlay_wl_seat_name,
};

// ---- Os globais ---------------------------------------------------------------------------------

static void overlay_wl_global(void *data, struct wl_registry *registry, u32 name,
                              const char *interface, u32 version)
{
    Overlay_Wl *o = data;
    const struct wl_interface *wanted = nullptr;
    struct wl_proxy **slot = nullptr;
    u32 bind = 1;
    if (strcmp(interface, "wl_shm") == 0) {
        wanted = present_wl.shm_interface;
        slot = &o->shm;
    } else if (strcmp(interface, "wl_compositor") == 0 && version >= 4) {
        wanted = present_wl.compositor_interface;
        slot = &o->compositor;
        bind = 4;
    } else if (strcmp(interface, "wp_viewporter") == 0) {
        wanted = &PRESENT_WP_VIEWPORTER;
        slot = &o->viewporter;
    } else if (strcmp(interface, "zwlr_layer_shell_v1") == 0) {
        wanted = &OVERLAY_WL_LAYER_SHELL;
        slot = &o->layer_shell;
        bind = MIN(version, 3u);
    } else if (strcmp(interface, "wl_seat") == 0 && version >= 5) {
        wanted = present_wl.seat_interface;
        slot = &o->seat;
        bind = 5; // o ponteiro na 5: os eventos que overlay_wl_pointer_listener tem
    } else if (strcmp(interface, "xdg_activation_v1") == 0) {
        wanted = &OVERLAY_WL_ACTIVATION;
        slot = &o->activation;
    } else if (strcmp(interface, "wp_cursor_shape_manager_v1") == 0) {
        wanted = &OVERLAY_WL_CURSOR_MANAGER;
        slot = &o->cursor_manager;
    }
    if (slot != nullptr && *slot == nullptr) {
        *slot =
            present_wl.proxy_marshal_flags((struct wl_proxy *) registry, WL_REGISTRY_BIND, wanted,
                                           bind, 0, name, wanted->name, bind, (void *) nullptr);
    }
}

static void overlay_wl_global_remove(void *data, struct wl_registry *registry, u32 name)
{
    (void) data, (void) registry, (void) name;
}

static struct wl_registry_listener overlay_wl_registry_listener = {
    .global = overlay_wl_global,
    .global_remove = overlay_wl_global_remove,
};

// Liga aos globais da conexão do SDL (numa fila própria, depois na padrão, como present_wl_bind).
// Sem a camada ou a memória compartilhada, a folha não existe (`available` falso).
static void overlay_wl_open(Overlay_Wl *o, SDL_Window *window)
{
    *o = (Overlay_Wl) {.cursor = UI_CURSOR_DEFAULT};
    if (!present_wl_load()) {
        return;
    }
    overlay_wl_types_fill();
    SDL_PropertiesID props = SDL_GetWindowProperties(window);
    o->display = SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
    o->app_surface =
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
    if (o->display == nullptr || o->app_surface == nullptr) {
        return;
    }
    struct wl_event_queue *queue = present_wl.display_create_queue(o->display);
    struct wl_display *wrapper =
        queue != nullptr ? present_wl.proxy_create_wrapper(o->display) : nullptr;
    if (wrapper != nullptr) {
        present_wl.proxy_set_queue((struct wl_proxy *) wrapper, queue);
        struct wl_proxy *registry =
            PRESENT_WL_CREATE(wrapper, WL_DISPLAY_GET_REGISTRY, present_wl.registry_interface);
        present_wl.proxy_wrapper_destroy(wrapper);
        if (registry != nullptr) {
            present_wl.proxy_add_listener(registry, (void (**)(void)) &overlay_wl_registry_listener,
                                          o);
            (void) present_wl.display_roundtrip_queue(o->display, queue);
            present_wl.proxy_destroy(registry);
        }
    }
    struct wl_proxy *all[] = {o->shm,  o->compositor, o->viewporter,    o->layer_shell,
                              o->seat, o->activation, o->cursor_manager};
    for (u32 i = 0; i < ARRAY_COUNT(all); i++) {
        if (all[i] != nullptr) {
            present_wl.proxy_set_queue(all[i], nullptr); // a fila padrão: o SDL despacha
        }
    }
    if (queue != nullptr) {
        present_wl.event_queue_destroy(queue);
    }
    if (o->seat != nullptr) {
        present_wl.proxy_add_listener(o->seat, (void (**)(void)) &overlay_wl_seat_listener, o);
    }
    o->available = o->shm != nullptr && o->compositor != nullptr && o->layer_shell != nullptr &&
                   o->viewporter != nullptr;
    LOG_INFO("notificações de fora: %s",
             o->available ? "a camada do compositor (wlr-layer-shell)"
                          : "o compositor não tem a camada; ficam dentro da janela");
    (void) present_wl.display_flush(o->display);
}

// ---- A folha ------------------------------------------------------------------------------------

static void overlay_wl_buffer_free(Overlay_WlBuffer *b)
{
    if (b->buffer != nullptr) {
        PRESENT_WL_DESTROY(b->buffer, WL_BUFFER_DESTROY);
    }
    if (b->pixels != nullptr) {
        munmap(b->pixels, b->bytes);
    }
    *b = (Overlay_WlBuffer) {0};
}

static void overlay_wl_release(void *data, struct wl_buffer *buffer)
{
    (void) buffer;
    Overlay_WlBuffer *b = data;
    b->busy = false;
}

static struct wl_buffer_listener overlay_wl_buffer_listener = {.release = overlay_wl_release};

static void overlay_wl_configure(void *data, struct wl_proxy *layer, u32 serial, u32 width,
                                 u32 height)
{
    Overlay_Wl *o = data;
    PRESENT_WL_SEND(layer, OVERLAY_WL_LAYER_SURFACE_ACK_CONFIGURE, serial);
    if (width > 0) {
        o->width_dp = (i32) width;
    }
    if (height > 0) {
        o->height_dp = (i32) height;
    }
    o->configured = true;
    present_wl_wake();
}

static void overlay_wl_closed(void *data, struct wl_proxy *layer)
{
    (void) layer;
    Overlay_Wl *o = data;
    o->configured = false;
    o->closed = true; // o compositor fechou (o monitor saiu): o quadro seguinte abre outra
    present_wl_wake();
}

// Os eventos da superfície de camada (as assinaturas que a libwayland chama, pela tabela).
static struct {
    void (*configure)(void *, struct wl_proxy *, u32, u32, u32);
    void (*closed)(void *, struct wl_proxy *);
} overlay_wl_layer_listener = {.configure = overlay_wl_configure, .closed = overlay_wl_closed};

static void overlay_wl_hide(Overlay_Wl *o)
{
    for (u32 i = 0; i < OVERLAY_WL_BUFFERS; i++) {
        overlay_wl_buffer_free(&o->buffers[i]);
    }
    if (o->viewport != nullptr) {
        PRESENT_WL_DESTROY(o->viewport, PRESENT_WP_VIEWPORT_DESTROY);
    }
    if (o->layer != nullptr) {
        PRESENT_WL_DESTROY(o->layer, OVERLAY_WL_LAYER_SURFACE_DESTROY);
    }
    if (o->surface != nullptr) {
        PRESENT_WL_DESTROY(o->surface, WL_SURFACE_DESTROY);
    }
    free(o->scratch);
    o->scratch = nullptr;
    o->scratch_bytes = 0;
    o->surface = o->layer = o->viewport = nullptr;
    o->configured = false;
    o->inside = false;
    o->buttons = 0;
    o->event_count = 0;
    (void) present_wl.display_flush(o->display);
}

// Cria a folha de width × height dp no canto superior direito (o compositor responde com o
// configure; os pixels vão no quadro seguinte a ele).
static bool overlay_wl_show(Overlay_Wl *o, i32 width, i32 height)
{
    o->surface = PRESENT_WL_CREATE(o->compositor, WL_COMPOSITOR_CREATE_SURFACE,
                                   present_wl.surface_interface);
    if (o->surface == nullptr) {
        return false;
    }
    o->layer = PRESENT_WL_CREATE(o->layer_shell, OVERLAY_WL_LAYER_SHELL_GET_SURFACE,
                                 &OVERLAY_WL_LAYER_SURFACE, o->surface, (void *) nullptr,
                                 (u32) OVERLAY_WL_LAYER_OVERLAY, "mentoria-notificacoes");
    o->viewport = PRESENT_WL_CREATE(o->viewporter, PRESENT_WP_VIEWPORTER_GET_VIEWPORT,
                                    &PRESENT_WP_VIEWPORT, o->surface);
    if (o->layer == nullptr || o->viewport == nullptr) {
        overlay_wl_hide(o);
        return false;
    }
    present_wl.proxy_add_listener(o->layer, (void (**)(void)) &overlay_wl_layer_listener, o);
    PRESENT_WL_SEND(o->layer, OVERLAY_WL_LAYER_SURFACE_SET_SIZE, (u32) width, (u32) height);
    PRESENT_WL_SEND(o->layer, OVERLAY_WL_LAYER_SURFACE_SET_ANCHOR,
                    OVERLAY_WL_ANCHOR_TOP | OVERLAY_WL_ANCHOR_RIGHT);
    PRESENT_WL_SEND(o->layer, OVERLAY_WL_LAYER_SURFACE_SET_MARGIN, 8, 8, 0, 0);
    PRESENT_WL_SEND(o->layer, OVERLAY_WL_LAYER_SURFACE_SET_KEYBOARD, 0u); // sem teclado
    // Nenhuma região de entrada até o primeiro quadro: nada de clique preso na folha vazia.
    struct wl_proxy *region =
        PRESENT_WL_CREATE(o->compositor, WL_COMPOSITOR_CREATE_REGION, present_wl.region_interface);
    if (region != nullptr) {
        PRESENT_WL_SEND(o->surface, WL_SURFACE_SET_INPUT_REGION, region);
        PRESENT_WL_DESTROY(region, WL_REGION_DESTROY);
    }
    PRESENT_WL_SEND(o->surface, WL_SURFACE_COMMIT);
    o->width_dp = width;
    o->height_dp = height;
    (void) present_wl.display_flush(o->display);
    return true;
}

// O token de ativação chegou: o compositor traz a janela do app para a frente (e a restaura).
static void overlay_wl_token_done(void *data, struct wl_proxy *token, const char *text)
{
    Overlay_Wl *o = data;
    if (o->activation != nullptr && o->app_surface != nullptr) {
        PRESENT_WL_SEND(o->activation, OVERLAY_WL_ACTIVATION_ACTIVATE, text, o->app_surface);
    }
    PRESENT_WL_DESTROY(token, OVERLAY_WL_TOKEN_DESTROY);
    if (o->token == token) {
        o->token = nullptr;
    }
    (void) present_wl.display_flush(o->display);
}

static struct {
    void (*done)(void *, struct wl_proxy *, const char *);
} overlay_wl_token_listener = {.done = overlay_wl_token_done};

// Pede ao compositor a janela do app na frente, com o serial do último clique na folha.
static void overlay_wl_activate(Overlay_Wl *o)
{
    if (o->activation == nullptr || o->seat == nullptr || o->surface == nullptr ||
        o->token != nullptr) {
        return;
    }
    o->token = PRESENT_WL_CREATE(o->activation, OVERLAY_WL_ACTIVATION_GET_TOKEN, &OVERLAY_WL_TOKEN);
    if (o->token == nullptr) {
        return;
    }
    present_wl.proxy_add_listener(o->token, (void (**)(void)) &overlay_wl_token_listener, o);
    PRESENT_WL_SEND(o->token, OVERLAY_WL_TOKEN_SET_SERIAL, o->press_serial, o->seat);
    PRESENT_WL_SEND(o->token, OVERLAY_WL_TOKEN_SET_SURFACE, o->surface);
    PRESENT_WL_SEND(o->token, OVERLAY_WL_TOKEN_COMMIT);
    (void) present_wl.display_flush(o->display);
}

// Um quadro da folha: aberta se o app a quer (e fechada se não), pintada num buffer solto, com a
// região de entrada nos cartões. `scale`: px por dp do monitor; `max_height`: a altura útil (dp).
// Devolve o que o app pediu da folha (animação, despertar, ativar).
static App_OverlayOutput overlay_wl_frame(Overlay_Wl *o, App *app, u64 time_us, f32 scale,
                                          i32 max_height)
{
    App_OverlayOutput out = {0};
    if (!o->available) {
        return out;
    }
    if (!app_overlay_wanted(app) || o->closed) {
        if (o->surface != nullptr) {
            overlay_wl_hide(o);
        }
        o->closed = false;
        if (!app_overlay_wanted(app)) {
            return out;
        }
    }
    i32 width = (i32) APP_OVERLAY_WIDTH;
    i32 height = MIN((i32) APP_OVERLAY_HEIGHT, MAX(max_height - 16, 200));
    if (o->surface == nullptr && !overlay_wl_show(o, width, height)) {
        return out;
    }
    if (!o->configured) {
        out.animating = true; // o configure acorda o laço; até lá, nada a pintar
        return out;
    }
    i32 px_w = MAX(1, (i32) ceilf((f32) o->width_dp * scale));
    i32 px_h = MAX(1, (i32) ceilf((f32) o->height_dp * scale));
    Overlay_WlBuffer *b = nullptr;
    for (u32 i = 0; i < OVERLAY_WL_BUFFERS && b == nullptr; i++) {
        Overlay_WlBuffer *c = &o->buffers[i];
        if (c->buffer != nullptr && !c->busy && (c->width != px_w || c->height != px_h)) {
            overlay_wl_buffer_free(c); // de outro tamanho (a escala mudou)
        }
        if (c->buffer == nullptr) {
            c->buffer = present_wl_shm_buffer(o->shm, px_w, px_h, (u32) WL_SHM_FORMAT_ARGB8888,
                                              &c->pixels, &c->bytes);
            if (c->buffer == nullptr) {
                return out;
            }
            c->width = px_w;
            c->height = px_h;
            present_wl.proxy_add_listener(c->buffer, (void (**)(void)) &overlay_wl_buffer_listener,
                                          c);
        }
        if (!c->busy) {
            b = c;
        }
    }
    if (b == nullptr) {
        out.animating = true; // os dois com o compositor: o próximo quadro tenta de novo
        return out;
    }
    u64 scratch_bytes = (u64) px_w * (u64) px_h * sizeof(u32);
    if (o->scratch_bytes != scratch_bytes) {
        free(o->scratch);
        o->scratch = malloc(scratch_bytes);
        o->scratch_bytes = o->scratch != nullptr ? scratch_bytes : 0;
        if (o->scratch == nullptr) {
            return out;
        }
    }
    Input input = {
        .events = o->events,
        .event_count = o->event_count,
        .mouse_position = v2(o->mouse.x * scale, o->mouse.y * scale),
        .mouse_inside = o->inside,
        .mouse_buttons = o->buttons,
    };
    // Os eventos levam a posição de agora (o último movimento): a folha recebe poucos.
    for (u32 i = 0; i < o->event_count; i++) {
        o->events[i].position = input.mouse_position;
    }
    Bitmap target = {.pixels = b->pixels, .width = px_w, .height = px_h, .stride = px_w};
    Bitmap scratch = {.pixels = o->scratch, .width = px_w, .height = px_h, .stride = px_w};
    app_overlay_frame(app,
                      &(App_OverlayInput) {.input = &input, .scale = scale, .time_us = time_us},
                      target, scratch, &out);
    o->event_count = 0;
    // A região de entrada: os cartões (dp, arredondados para fora).
    struct wl_proxy *region =
        PRESENT_WL_CREATE(o->compositor, WL_COMPOSITOR_CREATE_REGION, present_wl.region_interface);
    if (region != nullptr) {
        for (u32 i = 0; i < out.region_count; i++) {
            RectI r = out.regions[i];
            i32 x0 = (i32) floorf((f32) r.x0 / scale);
            i32 y0 = (i32) floorf((f32) r.y0 / scale);
            i32 x1 = (i32) ceilf((f32) r.x1 / scale);
            i32 y1 = (i32) ceilf((f32) r.y1 / scale);
            PRESENT_WL_SEND(region, WL_REGION_ADD, x0, y0, x1 - x0, y1 - y0);
        }
        PRESENT_WL_SEND(o->surface, WL_SURFACE_SET_INPUT_REGION, region);
        PRESENT_WL_DESTROY(region, WL_REGION_DESTROY);
    }
    PRESENT_WL_SEND(o->viewport, PRESENT_WP_VIEWPORT_SET_DESTINATION, o->width_dp, o->height_dp);
    PRESENT_WL_SEND(o->surface, WL_SURFACE_ATTACH, b->buffer, 0, 0);
    PRESENT_WL_SEND(o->surface, WL_SURFACE_DAMAGE_BUFFER, 0, 0, px_w, px_h);
    PRESENT_WL_SEND(o->surface, WL_SURFACE_COMMIT);
    b->busy = true;
    if (out.cursor != o->cursor && o->inside) {
        overlay_wl_set_cursor(o, out.cursor);
    }
    if (out.activate) {
        overlay_wl_activate(o);
    }
    (void) present_wl.display_flush(o->display);
    return out;
}

static void overlay_wl_close(Overlay_Wl *o)
{
    if (o->display == nullptr) {
        return;
    }
    overlay_wl_hide(o);
    if (o->token != nullptr) {
        PRESENT_WL_DESTROY(o->token, OVERLAY_WL_TOKEN_DESTROY);
    }
    if (o->cursor_device != nullptr) {
        PRESENT_WL_DESTROY(o->cursor_device, OVERLAY_WL_CURSOR_DEVICE_DESTROY);
    }
    if (o->pointer != nullptr) {
        present_wl.proxy_destroy(o->pointer); // a release da versão 3+ não é necessária ao sair
    }
    if (o->cursor_manager != nullptr) {
        PRESENT_WL_DESTROY(o->cursor_manager, OVERLAY_WL_CURSOR_MANAGER_DESTROY);
    }
    if (o->activation != nullptr) {
        PRESENT_WL_DESTROY(o->activation, OVERLAY_WL_ACTIVATION_DESTROY);
    }
    if (o->layer_shell != nullptr) {
        if (present_wl.proxy_get_version(o->layer_shell) >= 3) {
            PRESENT_WL_DESTROY(o->layer_shell, OVERLAY_WL_LAYER_SHELL_DESTROY);
        } else {
            present_wl.proxy_destroy(o->layer_shell);
        }
    }
    struct wl_proxy *rest[] = {o->seat, o->viewporter, o->compositor, o->shm};
    for (u32 i = 0; i < ARRAY_COUNT(rest); i++) {
        if (rest[i] != nullptr) {
            present_wl.proxy_destroy(rest[i]);
        }
    }
    (void) present_wl.display_flush(o->display);
    *o = (Overlay_Wl) {0};
}
