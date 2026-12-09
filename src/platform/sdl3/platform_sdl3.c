// platform_sdl3.c — plataforma SDL3: o main do app interativo (janela, eventos, apresentação
// e cursor).
//
// Ritmo de quadros (o contrato está em app.h): o laço dorme em SDL_WaitEvent (parado, zero CPU)
// ou, se o app pediu um despertar (wake_at_us), em SDL_WaitEventTimeout até ele. Ao acordar,
// drena todos os eventos pendentes, traduz cada um para InputEvent (base_input.h) numa arena
// que vive até o quadro seguinte e desenha UM quadro: app_frame pinta num alvo da apresentação,
// guardado entre os quadros com o que está pintado nele (R_Canvas, render.h "Quadro igual"), só
// nos ladrilhos que mudaram, e só esse retângulo vai para a tela (platform_present.c: sem GPU, por
// wl_shm no Wayland e pela superfície de janela no X11 e no Windows; com MENTORIA_RENDERER, um
// SDL_Renderer). O quadro que não muda nada visível não é pintado nem apresentado (a janela
// continua mostrando o anterior; exposta, recebe o alvo de novo).
// Enquanto o app pede animação, desenha um quadro por vez que a tela pede: no Wayland, quando o
// compositor manda o frame callback; com o SDL_Renderer, depois do vsync; sem nenhum dos dois
// (a superfície de janela, o vídeo offscreen), espera o resto do período do monitor, acordando
// antes se chegar um evento. O relógio do quadro é o SDL_GetTicksNS (monotônico) em µs.
//
// A janela nasce oculta e só aparece depois do primeiro quadro apresentado (sem piscar).
// Tamanhos de janela são definidos em dp e convertidos para coordenadas de janela, que são
// lógicas no Wayland e pixels no Windows e no X11. O mouse chega em coordenadas de janela e é
// convertido para pixels, a unidade do Bitmap e da UI.
//
// Windows: arrastar a borda prende a thread principal num laço modal dentro do SDL; um event
// watch desenha nos SDL_EVENT_WINDOW_EXPOSED desse laço, sem nunca abrir um quadro dentro de
// outro.
//
// Banco: a plataforma abre o banco antes de criar o app e o fecha depois de destruí-lo. Sem
// --banco, ele fica na pasta de dados do usuário que o SDL escolhe (e cria): Linux
// $XDG_DATA_HOME/concurseiro/ (normalmente ~/.local/share/concurseiro/), Windows
// %APPDATA%\concurseiro\. Se a abertura falha, o app abre mesmo assim, com o motivo
// (App_Config.db_error).
//
// Linha de comando (o uso completo sai em platform_args_error):
//  - --banco ARQUIVO: outro arquivo de banco (":memory:" para um temporário);
//  - --importar ARQUIVO.json: importa um arquivo dos agentes, de qualquer formato (o campo
//    "formato" diz qual; brain/API/conteudo/README.md), e sai, sem janela e sem iniciar o
//    vídeo: 0 com o resumo em stdout, 1 com o motivo em stderr (arquivo, banco ou conteúdo
//    inválido); a leitura, os arquivos que as notas e as questões citam e o resumo são da
//    importação (import.h, na libmentoria-dados); abre o banco como a ferramenta dos agentes
//    (DB_ROLE_TOOL: roda com o app aberto); não se combina com as opções da janela;
//  - --frames N (sai com 0 depois de N quadros; teste de fumaça), --screen <slug> (tela inicial)
//    e --theme sistema|claro|escuro.
// Uso errado sai com 2. Variável de ambiente MENTORIA_RENDERER: força um SDL_Renderer com esse
// driver ("opengl", "vulkan", "direct3d11", "software"...) no lugar da apresentação sem GPU.
//
// Caminhos e argumentos são UTF-8 em todo sistema: no Windows, o SDL_main monta o argv a partir
// da linha de comando em UTF-16, e o SDL e o SQLite convertem de volta ao abrir arquivos.
//
// Pedidos do app ao sistema (app.h, "Pedidos ao sistema"), atendidos depois de cada quadro:
//  - texto: SDL_StartTextInput/SDL_StopTextInput só enquanto um campo tem o foco
//    (App_FrameOutput.text_input), com a janela de candidatos do IME no cursor
//    (SDL_SetTextInputArea); a composição em andamento chega como INPUT_EVENT_TEXT_EDITING; com um
//    campo ativo, Ctrl+V (e Ctrl+Shift+V) e Shift+Insert viram INPUT_EVENT_PASTE com o texto da
//    área de transferência; App_FrameOutput.clipboard vai para SDL_SetClipboardText;
//  - rede: platform_net.h (libcurl no Linux, WinHTTP no Windows), só para as URLs que
//    platform_fetch_allowed aceita; o resultado acorda o laço por um SDL_EVENT_USER;
//  - abrir: SDL_OpenURL com o link ou o arquivo (no Windows o caminho, senão a URI file://;
//    platform_links.c), depois de conferir que o arquivo existe e não é programa; nada de shell;
//  - seletor de arquivo: SDL_ShowOpenFileDialog (o nativo do sistema), assíncrono; a escolha
//    chega por um callback (de qualquer thread) e vai no quadro seguinte.
//
// No Windows o .exe é um programa de janela (-mwindows), sem console: o --importar e os erros de
// uso se ligam ao console de quem o lançou (platform_win32_attach_console, platform_win32.h), e o
// que veio redirecionado (um pipe, um arquivo, como num agente) fica. O cmd.exe e o PowerShell não
// esperam um programa de janela: o código de saída, com `start /wait` ou `Start-Process -Wait`.
//
// Bibliotecas (docs/arquitetura.md, "Bibliotecas e executáveis"): este é o executável inteiro; o
// app vem da libmentoria-interface e a base, o banco e a importação, da libmentoria-dados. A
// primeira coisa do main é conferir que as bibliotecas carregadas são do mesmo build
// (mentoria_*_abi_check): outra versão, com as mesmas funções, é uma instalação misturada, e o
// programa sai com 1 e a mensagem (no Windows, também numa caixa de diálogo, que um programa de
// janela não tem console; nunca no --importar). Uma biblioteca sem alguma função que o programa
// usa nem chega ao main: o carregador do sistema a recusa antes (mentoria_bibliotecas.h).
//
// Nenhum tipo do SDL sai deste arquivo.

#include "app/app.h"
#include "import/import.h"
#include "png/png.h"
#include "targets/mentoria_bibliotecas.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h> // no Windows, fornece o WinMain que chama este main

#include <stdio.h>
#ifdef __GLIBC__
#    include <malloc.h> // malloc_trim
#endif

#include "platform/platform_links.c"
#include "platform/sdl3/platform_net.h"
#ifdef SDL_PLATFORM_WINDOWS
#    include "platform/sdl3/platform_overlay_win32.h" // a folha das notificações (unidade separada)
#endif
#ifdef SDL_PLATFORM_WINDOWS
#    include "platform/platform_win32.h"
#endif
#ifndef SDL_PLATFORM_WINDOWS
#    include "platform/sdl3/platform_net_curl.c" // no Windows, platform_net_winhttp.c (separado)
#endif

// ---- Constantes ----------------------------------------------------------------

#define PLATFORM_APP_NAME "MentorIA"
#define PLATFORM_EXE      "mentoria"    // o nome do executável, nas mensagens
#define PLATFORM_APP_ID   "concurseiro" // o nome da pasta de dados (o banco continua nela)
// O identificador do app para o sistema: o app_id do Wayland, a classe da janela no X11 e o nome do
// .desktop que o build.sh gera (mentoria.desktop, com StartupWMClass=mentoria).
#define PLATFORM_DESKTOP_ID "mentoria"
#define PLATFORM_DB_FILE    "concurseiro.db"

// Ícone da janela (barra de tarefas, Alt+Tab), que o sistema reduz para os tamanhos que usa. No
// Windows o .exe também traz o ícone por recurso (assets/icon/mentoria.rc), o do Explorer.
static const u8 PLATFORM_WINDOW_ICON_PNG[] = {
#embed "../../../assets/icon/mentoria-256.png"
};

// Em unidades do sistema (pixels a 100%; o app escala por cima delas com o zoom e o ajuste da
// janela, app_window_fit); o mínimo vem de docs/design-visual.md.
static constexpr f32 PLATFORM_WINDOW_WIDTH = 1280.0f;
static constexpr f32 PLATFORM_WINDOW_HEIGHT = 800.0f;
static constexpr f32 PLATFORM_WINDOW_MIN_WIDTH = 760.0f;
static constexpr f32 PLATFORM_WINDOW_MIN_HEIGHT = 520.0f;

// Período de quadro quando o monitor não informa a taxa de atualização (60 Hz), e a sobra
// abaixo da qual não vale dormir até o próximo quadro de uma animação.
static constexpr u64 PLATFORM_DEFAULT_FRAME_NS = 16666667;
static constexpr u64 PLATFORM_WAIT_SLACK_NS = 1000000;

// Cursores do sistema, indexados por UI_Cursor.
static const SDL_SystemCursor PLATFORM_SYSTEM_CURSORS[] = {
    [UI_CURSOR_DEFAULT] = SDL_SYSTEM_CURSOR_DEFAULT,
    [UI_CURSOR_POINTER] = SDL_SYSTEM_CURSOR_POINTER,
    [UI_CURSOR_TEXT] = SDL_SYSTEM_CURSOR_TEXT,
    [UI_CURSOR_MOVE] = SDL_SYSTEM_CURSOR_MOVE,
    [UI_CURSOR_RESIZE_EW] = SDL_SYSTEM_CURSOR_EW_RESIZE,
    [UI_CURSOR_RESIZE_NS] = SDL_SYSTEM_CURSOR_NS_RESIZE,
    [UI_CURSOR_RESIZE_NWSE] = SDL_SYSTEM_CURSOR_NWSE_RESIZE,
    [UI_CURSOR_RESIZE_NESW] = SDL_SYSTEM_CURSOR_NESW_RESIZE,
};

// A tradução de teclas usa faixas contíguas dos dois lados.
static_assert(KEY_Z - KEY_A == 25 && SDLK_Z - SDLK_A == 25);
static_assert(KEY_DIGIT_9 - KEY_DIGIT_0 == 9 && SDLK_9 - SDLK_0 == 9);
static_assert(SDLK_KP_9 - SDLK_KP_1 == 8);
static_assert(KEY_F12 - KEY_F1 == 11 && SDLK_F12 - SDLK_F1 == 11);
static_assert(MOUSE_BUTTON_COUNT <= 32); // cabe na máscara Input.mouse_buttons

// Respostas da rede que não passam por ela (URL recusada, sem rede), entregues no quadro seguinte.
#define PLATFORM_IMMEDIATE_MAX 32u
// Respostas da rede entregues num quadro, no máximo (as outras ficam para o seguinte).
#define PLATFORM_FETCHED_MAX 32u

#include "platform/sdl3/platform_present.c" // a apresentação: wl_shm, superfície ou SDL_Renderer

// ---- Threads do desenho ------------------------------------------------------------------
// O executor do render (render.h, "Trabalho em paralelo"): threads que dormem numa condição e, a
// cada trabalho, pegam tarefas de um contador até acabar; a thread do quadro pega junto e só volta
// quando todas as tarefas terminaram e nenhuma thread está mais dentro do trabalho. Uma thread só
// entra num trabalho que ainda tem tarefas pendentes (o que ela copia sob a trava é o trabalho em
// curso, e a thread do quadro espera ela sair): nenhuma roda com os dados de um quadro que acabou.

#define PLATFORM_DRAW_THREADS_MAX 8u // contando a do quadro: o desenho é limitado pela memória

typedef struct Platform_Pool {
    SDL_Mutex *lock;
    SDL_Condition *wake; // trabalho novo (ou o fim)
    SDL_Condition *idle; // o trabalho em curso acabou
    SDL_Thread *threads[PLATFORM_DRAW_THREADS_MAX];
    u32 thread_count; // as de trabalho (a do quadro não conta)
    // O trabalho em curso; tudo sob a trava, menos `next`.
    R_TaskFn *task;
    void *data;
    u32 count;
    SDL_AtomicInt next; // a próxima tarefa a pegar
    u32 pending;        // tarefas ainda não terminadas
    u32 inside;         // threads de trabalho dentro do trabalho em curso
    u64 job;            // muda a cada trabalho
    bool quit;
    R_Executor executor;
} Platform_Pool;

// Roda tarefas do trabalho até o contador passar de `count`; devolve quantas rodou.
static u32 platform_pool_drain(Platform_Pool *pool, R_TaskFn *task, void *data, u32 count)
{
    u32 done = 0;
    for (;;) {
        u32 i = (u32) SDL_AddAtomicInt(&pool->next, 1);
        if (i >= count) {
            return done;
        }
        task(data, i);
        done++;
    }
}

static int SDLCALL platform_pool_worker(void *arg)
{
    Platform_Pool *pool = arg;
    u64 seen = 0;
    SDL_LockMutex(pool->lock);
    for (;;) {
        // Um trabalho que já acabou (acordou tarde) fica para trás.
        while (!pool->quit && (pool->job == seen || pool->pending == 0)) {
            seen = pool->job;
            SDL_WaitCondition(pool->wake, pool->lock);
        }
        if (pool->quit) {
            break;
        }
        seen = pool->job;
        R_TaskFn *task = pool->task;
        void *data = pool->data;
        u32 count = pool->count;
        pool->inside++;
        SDL_UnlockMutex(pool->lock);
        u32 done = platform_pool_drain(pool, task, data, count);
        SDL_LockMutex(pool->lock);
        pool->pending -= done;
        pool->inside--;
        if (pool->pending == 0 && pool->inside == 0) {
            SDL_BroadcastCondition(pool->idle);
        }
    }
    SDL_UnlockMutex(pool->lock);
    return 0;
}

static void platform_pool_run(void *user, R_TaskFn *task, void *data, u32 count)
{
    Platform_Pool *pool = user;
    SDL_LockMutex(pool->lock);
    pool->task = task;
    pool->data = data;
    pool->count = count;
    pool->pending = count;
    SDL_SetAtomicInt(&pool->next, 0);
    pool->job++;
    SDL_BroadcastCondition(pool->wake);
    SDL_UnlockMutex(pool->lock);
    u32 done = platform_pool_drain(pool, task, data, count);
    SDL_LockMutex(pool->lock);
    pool->pending -= done;
    while (pool->pending > 0 || pool->inside > 0) {
        SDL_WaitCondition(pool->idle, pool->lock);
    }
    SDL_UnlockMutex(pool->lock);
}

// Uma thread de desenho por núcleo lógico, até PLATFORM_DRAW_THREADS_MAX contando a do quadro.
// Sem as primitivas do SDL (ou num núcleo só), o executor é a própria thread do quadro.
static void platform_pool_create(Platform_Pool *pool)
{
    *pool = (Platform_Pool) {0};
    u32 cores = (u32) MAX(SDL_GetNumLogicalCPUCores(), 1);
    u32 wanted = MIN(cores, PLATFORM_DRAW_THREADS_MAX) - 1u;
    pool->lock = SDL_CreateMutex();
    pool->wake = SDL_CreateCondition();
    pool->idle = SDL_CreateCondition();
    if (wanted > 0 && pool->lock != nullptr && pool->wake != nullptr && pool->idle != nullptr) {
        for (u32 i = 0; i < wanted; i++) {
            SDL_Thread *thread = SDL_CreateThread(platform_pool_worker, "desenho", pool);
            if (thread == nullptr) {
                LOG_WARN("thread de desenho não criada: %s", SDL_GetError());
                break;
            }
            pool->threads[pool->thread_count++] = thread;
        }
    }
    pool->executor = (R_Executor) {
        .run = platform_pool_run,
        .user = pool,
        .threads = pool->thread_count + 1u,
    };
}

static void platform_pool_destroy(Platform_Pool *pool)
{
    if (pool->lock != nullptr) {
        SDL_LockMutex(pool->lock);
        pool->quit = true;
        SDL_BroadcastCondition(pool->wake);
        SDL_UnlockMutex(pool->lock);
    }
    for (u32 i = 0; i < pool->thread_count; i++) {
        SDL_WaitThread(pool->threads[i], nullptr);
    }
    if (pool->idle != nullptr) {
        SDL_DestroyCondition(pool->idle);
    }
    if (pool->wake != nullptr) {
        SDL_DestroyCondition(pool->wake);
    }
    SDL_DestroyMutex(pool->lock); // aceita nullptr
    *pool = (Platform_Pool) {0};
}

// ---- Estado ----------------------------------------------------------------------

// O seletor de arquivo em aberto. Estático: o callback do SDL pode chegar de outra thread, e até
// depois do fim do laço; a trava nasce no primeiro pedido e vive até o processo sair.
typedef struct Platform_Dialog {
    SDL_Mutex *lock;
    Arena *arena; // os filtros (válidos até o callback) e o caminho escolhido
    u64 id;       // pedido em aberto; 0 = nenhum
    bool done;    // o callback chegou: status e path valem
    bool closed;  // a plataforma terminou: o callback chega tarde e é ignorado
    App_FileStatus status;
    Str8 path;
    SDL_DialogFileFilter filters[2];
} Platform_Dialog;

static Platform_Dialog platform_dialog;

// A folha das notificações de fora (docs/arquitetura.md, "Notificações"): a camada do compositor
// no Wayland (platform_overlay_wayland.c), a janela em camadas no Windows
// (platform_overlay_win32.c); sem ela, as notificações ficam dentro da janela.
typedef struct Platform_Overlay {
#ifdef SDL_PLATFORM_LINUX
    Overlay_Wl wl;
#elifdef SDL_PLATFORM_WINDOWS
    Overlay_Win *win;
    u32 *scratch; // a segunda pintura da transparência (r_end_transparent)
    u64 scratch_bytes;
#endif
    bool flash; // a janela já pediu atenção desde que perdeu o foco (o piscar, uma vez)
} Platform_Overlay;

typedef struct Platform_Update Platform_Update; // platform_atualizar.c

typedef struct Platform_State {
    SDL_Window *window;
    // Como os pixels chegam à janela, com o alvo do app e o que está pintado nele
    // (platform_present.c).
    Present present;
    Platform_Overlay overlay;
    Platform_Pool pool; // as threads do desenho (o alvo em faixas paralelas)
    SDL_Cursor *cursors[ARRAY_COUNT(PLATFORM_SYSTEM_CURSORS)]; // nullptr se indisponível
    UI_Cursor cursor;                                          // o que está na tela
    // O cursor desenhado pelo app (a ponta de uma ferramenta das marcações) e a chave dele; na
    // tela enquanto `custom_shown`.
    SDL_Cursor *custom;
    u64 custom_key;
    bool custom_shown;
    App *app;

    // Eventos traduzidos desde o último quadro. Tudo (vetor e textos) vive em event_arena,
    // zerada a cada quadro; o vetor dobra de tamanho quando enche.
    Str8 db_path; // o banco aberto (o mentoria-agente que o assistente lança usa o mesmo)
    Arena *event_arena;
    InputEvent *events;
    u32 event_count;
    u32 event_capacity;

    // Estado da entrada depois do último evento traduzido (sobrevive aos quadros).
    V2 mouse_position; // pixels
    bool mouse_inside;
    u32 mouse_buttons; // bit (1u << MouseButton)
    u32 mods;          // MOD_*

    App_DateTime local;   // última data e hora locais válidas
    App_FrameStats stats; // tempos do quadro anterior
    u64 frames_drawn;
    u64 frame_limit; // --frames; 0 = sem limite
    bool in_frame;   // impede que o event watch abra um quadro dentro de outro
    bool quit;

    // Ritmo: o que o último quadro pediu e quando ele começou (SDL_GetTicksNS).
    bool animating;
    u64 wake_at_us;
    u64 frame_start_ns;
    u64 frame_period_ns; // período do monitor da janela

    // Texto e pedidos ao sistema.
    bool text_input;      // SDL_StartTextInput em vigor
    Rect text_input_rect; // px; a área já informada ao IME
    Net *net;             // nullptr: sem rede (as buscas respondem "sem conexão")
    App_FetchResult immediate[PLATFORM_IMMEDIATE_MAX]; // para o próximo quadro
    u32 immediate_count;
    App_OpenResult opened; // para o próximo quadro (id 0 = nenhuma)
    u64 agent_failed;      // o pedido do assistente que não começou, para o próximo quadro
    bool clipboard_failed; // a área de transferência recusou a cópia, para o próximo quadro
    App_FileResult chosen; // falha imediata de um pedido de seletor (id 0 = nenhuma)

    // O vigia do banco (docs/arquitetura.md, "App aberto"): uma thread espera o -wal mudar
    // (file_watch_wait) e só acorda o laço; `changed` junta as mudanças até o próximo quadro.
    FileWatch *watch;
    SDL_Thread *watch_thread;
    SDL_AtomicInt watch_changed;
    // 1 enquanto a thread vigia; 0 quando ela parou por uma falha do sistema (não pelo fim do app):
    // o app volta a conferir o banco sozinho a cada 2 s.
    SDL_AtomicInt watch_alive;
    SDL_AtomicInt watch_stopping; // platform_watch_stop pediu o fim (a parada não é falha)
    // A atualização automática cujo download passou do prazo da abertura e segue com o app aberto
    // (platform_update_background, a cada volta do laço); nullptr fora disso.
    Platform_Update *update;
} Platform_State;

// ---- Janela -----------------------------------------------------------------------

// Escalas do sistema fora de [0.25, 8] (inclusive o 0 que o SDL devolve em falha, NaN e
// infinito) são tratadas como inválidas e viram 1.
static f32 platform_sane_scale(f32 scale) { return scale >= 0.25f && scale <= 8.0f ? scale : 1.0f; }

static i32 platform_units_to_window(f32 units, f32 window_coords_per_unit)
{
    return f32_round_to_i32(units * window_coords_per_unit);
}

// Coordenadas de janela por unidade do sistema = (pixels por unidade) / (pixels por coordenada
// de janela). No
// Wayland e no macOS as coordenadas já são lógicas (1); no Windows e no X11 são pixels, e a
// razão é a escala do monitor.
static f32 platform_window_coords_per_unit(SDL_Window *window)
{
    f32 display_scale = platform_sane_scale(SDL_GetWindowDisplayScale(window));
    f32 pixel_density = platform_sane_scale(SDL_GetWindowPixelDensity(window));
    return display_scale / pixel_density;
}

// Refeito quando a janela muda para um monitor de outra escala.
static void platform_apply_min_size(Platform_State *p)
{
    f32 coords = platform_window_coords_per_unit(p->window);
    if (!SDL_SetWindowMinimumSize(p->window,
                                  platform_units_to_window(PLATFORM_WINDOW_MIN_WIDTH, coords),
                                  platform_units_to_window(PLATFORM_WINDOW_MIN_HEIGHT, coords))) {
        LOG_WARN("falha ao definir o tamanho mínimo da janela: %s", SDL_GetError());
    }
}

// Período de quadro do monitor em que a janela está (taxa de atualização desconhecida: 60 Hz).
static u64 platform_frame_period_ns(SDL_Window *window)
{
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    f32 hz = mode != nullptr ? mode->refresh_rate : 0.0f;
    if (!(hz >= 20.0f && hz <= 1000.0f)) {
        return PLATFORM_DEFAULT_FRAME_NS;
    }
    return (u64) (1e9 / (f64) hz);
}

// Sem ícone a janela funciona igual, então a falha só fica no log de depuração: no Wayland, por
// exemplo, o ícone depende do protocolo xdg-toplevel-icon, que nem todo compositor tem.
static void platform_window_set_icon(SDL_Window *window)
{
    TempArena scratch = scratch_begin(nullptr, 0);
    PNG_Decoded icon =
        png_decode(scratch.arena, str8(PLATFORM_WINDOW_ICON_PNG, sizeof(PLATFORM_WINDOW_ICON_PNG)));
    ASSERT(icon.error.len == 0); // arquivo do repositório, embutido no build: não é dado de fora
    // png_decode entrega 0xAARRGGBB por u32, que é o ARGB8888 do SDL. O SDL copia os pixels.
    SDL_Surface *surface =
        SDL_CreateSurfaceFrom(icon.bitmap.width, icon.bitmap.height, SDL_PIXELFORMAT_ARGB8888,
                              icon.bitmap.pixels, icon.bitmap.stride * (i32) sizeof(u32));
    if (surface == nullptr || !SDL_SetWindowIcon(window, surface)) {
        LOG_DEBUG("ícone da janela não aplicado: %s", SDL_GetError());
    }
    SDL_DestroySurface(surface); // aceita nullptr
    scratch_end(scratch);
}

static void platform_window_create(Platform_State *p)
{
    // A janela nasce no monitor principal. Antes de ela existir, a escala de conteúdo desse
    // monitor já dá a razão de platform_window_coords_per_unit (1 no Wayland; a escala do
    // monitor no Windows e no X11).
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    f32 units = platform_sane_scale(SDL_GetDisplayContentScale(display));
    i32 width = platform_units_to_window(PLATFORM_WINDOW_WIDTH, units);
    i32 height = platform_units_to_window(PLATFORM_WINDOW_HEIGHT, units);

    // Em telas pequenas (ex.: 1366×768 a 100%) a janela não pode passar da área útil, senão a
    // barra de título nasce fora da tela; a folga de 10% cobre as decorações.
    SDL_Rect usable = {};
    if (SDL_GetDisplayUsableBounds(display, &usable) && usable.w > 0 && usable.h > 0) {
        width = MIN(width, usable.w / 10 * 9);
        height = MIN(height, usable.h / 10 * 9);
    }

    SDL_WindowFlags flags =
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    p->window = SDL_CreateWindow(PLATFORM_APP_NAME, width, height, flags);
    if (p->window == nullptr) {
        base_fatal("falha ao criar a janela: %s", SDL_GetError());
    }
    platform_apply_min_size(p);
    platform_window_set_icon(p->window);
}

// ---- Cursor --------------------------------------------------------------------------

static void platform_cursors_create(Platform_State *p)
{
    for (u32 i = 0; i < ARRAY_COUNT(p->cursors); i++) {
        p->cursors[i] = SDL_CreateSystemCursor(PLATFORM_SYSTEM_CURSORS[i]);
        if (p->cursors[i] == nullptr) {
            LOG_WARN("cursor do sistema %u indisponível: %s", i, SDL_GetError());
        }
    }
}

static void platform_cursors_destroy(Platform_State *p)
{
    for (u32 i = 0; i < ARRAY_COUNT(p->cursors); i++) {
        if (p->cursors[i] != nullptr) {
            SDL_DestroyCursor(p->cursors[i]);
            p->cursors[i] = nullptr;
        }
    }
    if (p->custom != nullptr) {
        SDL_DestroyCursor(p->custom);
        p->custom = nullptr;
    }
}

// O cursor do quadro: o desenhado pelo app (App_FrameOutput.cursor_image), feito uma vez por chave,
// ou o do sistema. Sem o desenhado (o sistema recusou a imagem), fica o do sistema.
static void platform_set_cursor(Platform_State *p, const App_FrameOutput *output)
{
    const Bitmap *image = &output->cursor_image;
    if (image->pixels != nullptr && image->width > 0 && image->height > 0) {
        if (p->custom == nullptr || p->custom_key != output->cursor_key) {
            SDL_Surface *surface =
                SDL_CreateSurfaceFrom(image->width, image->height, SDL_PIXELFORMAT_ARGB8888,
                                      image->pixels, image->stride * (int) sizeof(u32));
            SDL_Cursor *made =
                surface != nullptr
                    ? SDL_CreateColorCursor(surface, output->cursor_hot_x, output->cursor_hot_y)
                    : nullptr;
            if (surface != nullptr) {
                SDL_DestroySurface(surface);
            }
            if (made == nullptr) {
                LOG_WARN("o cursor da ferramenta não pôde ser feito: %s", SDL_GetError());
            } else {
                if (p->custom != nullptr) {
                    if (p->custom_shown) {
                        p->custom_shown = false;
                        p->cursor = (UI_Cursor) ARRAY_COUNT(p->cursors); // nenhum conhecido
                    }
                    SDL_DestroyCursor(p->custom);
                }
                p->custom = made;
                p->custom_key = output->cursor_key;
            }
        }
        if (p->custom != nullptr && p->custom_key == output->cursor_key) {
            if (!p->custom_shown && SDL_SetCursor(p->custom)) {
                p->custom_shown = true;
            }
            return;
        }
    }
    UI_Cursor cursor = output->cursor;
    ASSERT((u32) cursor < ARRAY_COUNT(p->cursors));
    if ((cursor != p->cursor || p->custom_shown) && p->cursors[cursor] != nullptr &&
        SDL_SetCursor(p->cursors[cursor])) {
        p->cursor = cursor;
        p->custom_shown = false;
    }
}

// ---- Tradução de eventos ------------------------------------------------------------

static void platform_push_event(Platform_State *p, InputEvent event)
{
    if (p->event_count == p->event_capacity) {
        ASSERT(p->event_capacity <= UINT32_MAX / 2);
        u32 capacity = p->event_capacity == 0 ? 64 : p->event_capacity * 2;
        InputEvent *events = PUSH_ARRAY_NO_ZERO(p->event_arena, InputEvent, capacity);
        if (p->event_count > 0) {
            memcpy(events, p->events, sizeof(InputEvent) * p->event_count);
        }
        p->events = events;
        p->event_capacity = capacity;
    }
    p->events[p->event_count] = event;
    p->event_count += 1;
}

// O SDL reaproveita a memória do texto do evento: a cópia vai para a arena dos eventos.
static void platform_push_text(Platform_State *p, const char *text)
{
    Str8 utf8 = str8_cstr(text);
    if (utf8.len == 0) {
        return;
    }
    if (!utf8_is_valid(utf8)) {
        LOG_WARN("texto digitado com UTF-8 inválido foi descartado");
        return;
    }
    platform_push_event(
        p, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = str8_copy(p->event_arena, utf8)});
}

// Tecla → Key (base_input.h): pelo símbolo no layout ativo, menos '-', '=' e o '+' do teclado
// numérico, que valem pela posição (com Shift, o símbolo seria '_' ou '+'); KEY_NONE quando não há
// equivalente.
static Key platform_translate_key(SDL_Keycode code, SDL_Scancode scancode)
{
    switch (scancode) {
    case SDL_SCANCODE_MINUS:
    case SDL_SCANCODE_KP_MINUS:
        return KEY_MINUS;
    case SDL_SCANCODE_EQUALS:
        return KEY_EQUALS;
    case SDL_SCANCODE_KP_PLUS:
        return KEY_PLUS;
    default:
        break;
    }
    if (code >= SDLK_A && code <= SDLK_Z) {
        return (Key) (KEY_A + (code - SDLK_A));
    }
    if (code >= SDLK_0 && code <= SDLK_9) {
        return (Key) (KEY_DIGIT_0 + (code - SDLK_0));
    }
    if (code >= SDLK_KP_1 && code <= SDLK_KP_9) { // com Num Lock; sem ele, chegam as setas
        return (Key) (KEY_DIGIT_1 + (code - SDLK_KP_1));
    }
    if (code == SDLK_KP_0) {
        return KEY_DIGIT_0;
    }
    if (code >= SDLK_F1 && code <= SDLK_F12) {
        return (Key) (KEY_F1 + (code - SDLK_F1));
    }
    switch (code) {
    case SDLK_ESCAPE:
        return KEY_ESCAPE;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return KEY_ENTER;
    case SDLK_TAB:
        return KEY_TAB;
    case SDLK_BACKSPACE:
        return KEY_BACKSPACE;
    case SDLK_DELETE:
        return KEY_DELETE;
    case SDLK_INSERT:
        return KEY_INSERT;
    case SDLK_SPACE:
        return KEY_SPACE;
    case SDLK_LEFT:
        return KEY_LEFT;
    case SDLK_RIGHT:
        return KEY_RIGHT;
    case SDLK_UP:
        return KEY_UP;
    case SDLK_DOWN:
        return KEY_DOWN;
    case SDLK_HOME:
        return KEY_HOME;
    case SDLK_END:
        return KEY_END;
    case SDLK_PAGEUP:
        return KEY_PAGE_UP;
    case SDLK_PAGEDOWN:
        return KEY_PAGE_DOWN;
    case SDLK_MINUS:
    case SDLK_KP_MINUS:
        return KEY_MINUS;
    case SDLK_EQUALS:
        return KEY_EQUALS;
    case SDLK_PLUS:
    case SDLK_KP_PLUS:
        return KEY_PLUS;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT:
        return KEY_SHIFT;
    case SDLK_LCTRL:
    case SDLK_RCTRL:
        return KEY_CTRL;
    case SDLK_LALT:
    case SDLK_RALT:
        return KEY_ALT;
    case SDLK_LGUI:
    case SDLK_RGUI:
        return KEY_SUPER;
    default:
        return KEY_NONE;
    }
}

// Com um campo de texto ativo, o atalho de colar do sistema (Ctrl+V, Ctrl+Shift+V, Shift+Insert)
// vira INPUT_EVENT_PASTE com o texto da área de transferência (UTF-8 válido; vazio não vira
// nada). Devolve true se a tecla foi o atalho (e não deve chegar como tecla).
static bool platform_paste(Platform_State *p, Key key)
{
    u32 mods = p->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    bool chord = (key == KEY_V && (mods == MOD_CTRL || mods == (MOD_CTRL | MOD_SHIFT))) ||
                 (key == KEY_INSERT && mods == MOD_SHIFT);
    if (!p->text_input || !chord) {
        return false;
    }
    char *clip = SDL_GetClipboardText(); // nunca nullptr: "" em falha
    Str8 text = str8_cstr(clip);
    if (text.len > 0 && utf8_is_valid(text)) {
        platform_push_event(
            p, (InputEvent) {.kind = INPUT_EVENT_PASTE, .text = str8_copy(p->event_arena, text)});
    } else if (text.len > 0) {
        LOG_WARN("texto colado com UTF-8 inválido foi descartado");
    }
    SDL_free(clip);
    return true;
}

// Lados esquerdo e direito contam igual.
static u32 platform_translate_mods(SDL_Keymod mod)
{
    u32 mods = 0;
    if ((mod & SDL_KMOD_SHIFT) != 0) {
        mods |= MOD_SHIFT;
    }
    if ((mod & SDL_KMOD_CTRL) != 0) {
        mods |= MOD_CTRL;
    }
    if ((mod & SDL_KMOD_ALT) != 0) {
        mods |= MOD_ALT;
    }
    if ((mod & SDL_KMOD_GUI) != 0) {
        mods |= MOD_SUPER;
    }
    return mods;
}

// Os laterais X1 e X2 são "voltar" e "avançar" (como nos navegadores). MOUSE_BUTTON_COUNT
// quando o botão não tem equivalente (botões extras de alguns mouses).
static MouseButton platform_translate_button(u8 button)
{
    switch (button) {
    case SDL_BUTTON_LEFT:
        return MOUSE_BUTTON_LEFT;
    case SDL_BUTTON_RIGHT:
        return MOUSE_BUTTON_RIGHT;
    case SDL_BUTTON_MIDDLE:
        return MOUSE_BUTTON_MIDDLE;
    case SDL_BUTTON_X1:
        return MOUSE_BUTTON_BACK;
    case SDL_BUTTON_X2:
        return MOUSE_BUTTON_FORWARD;
    default:
        return MOUSE_BUTTON_COUNT;
    }
}

// Ao perder o foco do teclado, os modificadores que estavam apertados viram KEY_UP: soltos com
// o foco em outra janela, não chegariam (um KEY_UP repetido, se o SDL também mandar o dele, é
// inofensivo). Assim "Ctrl segurado" nunca fica preso; FOCUS_GAINED relê o estado.
static void platform_release_mods(Platform_State *p)
{
    static const struct {
        u32 mod;
        Key key;
    } modifiers[] = {
        {MOD_SHIFT, KEY_SHIFT},
        {MOD_CTRL, KEY_CTRL},
        {MOD_ALT, KEY_ALT},
        {MOD_SUPER, KEY_SUPER},
    };
    for (u32 i = 0; i < ARRAY_COUNT(modifiers); i++) {
        if ((p->mods & modifiers[i].mod) != 0) {
            p->mods &= ~modifiers[i].mod;
            platform_push_event(p, (InputEvent) {.kind = INPUT_EVENT_KEY_UP,
                                                 .key = modifiers[i].key,
                                                 .mods = p->mods});
        }
    }
}

// O mouse chega em coordenadas de janela; a UI trabalha em pixels. Coordenadas não finitas
// mantêm a posição anterior.
static void platform_set_mouse_position(Platform_State *p, f32 x, f32 y)
{
    if (isfinite(x) && isfinite(y)) {
        f32 density = platform_sane_scale(SDL_GetWindowPixelDensity(p->window));
        p->mouse_position = v2(x * density, y * density);
    }
}

static void platform_handle_event(Platform_State *p, const SDL_Event *event)
{
    switch (event->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        p->quit = true;
        break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        platform_apply_min_size(p);
        break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        p->frame_period_ns = platform_frame_period_ns(p->window); // outro monitor, outra taxa
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        // Modificadores apertados ou soltos com o foco em outra janela não geram eventos.
        p->mods = platform_translate_mods(SDL_GetModState());
        platform_push_event(p, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED, .mods = p->mods});
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        platform_release_mods(p);
        break;
    case SDL_EVENT_RENDER_DEVICE_RESET:
        present_device_reset(&p->present); // a textura, recriada no próximo quadro
        break;
    case SDL_EVENT_WINDOW_EXPOSED:
        present_expose(&p->present); // o sistema pode ter perdido o que a janela mostrava
        break;
    case SDL_EVENT_RENDER_DEVICE_LOST:
        present_device_lost(&p->present, true);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        p->mods = platform_translate_mods(event->key.mod);
        Key key = platform_translate_key(event->key.key, event->key.scancode);
        if (event->type == SDL_EVENT_KEY_DOWN && platform_paste(p, key)) {
            break; // a tecla de colar virou o texto colado
        }
        if (key != KEY_NONE) {
            bool down = event->type == SDL_EVENT_KEY_DOWN;
            platform_push_event(p, (InputEvent) {
                                       .kind = down ? INPUT_EVENT_KEY_DOWN : INPUT_EVENT_KEY_UP,
                                       .key = key,
                                       .repeat = down && event->key.repeat,
                                       .mods = p->mods,
                                   });
        }
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        platform_push_text(p, event->text.text);
        break;
    case SDL_EVENT_TEXT_EDITING:
        // A composição inteira até agora (vazia: acabou), validada e copiada como o texto.
        if (utf8_is_valid(str8_cstr(event->edit.text))) {
            platform_push_event(
                p, (InputEvent) {.kind = INPUT_EVENT_TEXT_EDITING,
                                 .text = str8_copy(p->event_arena, str8_cstr(event->edit.text))});
        }
        break;
    case SDL_EVENT_USER:
        break; // um resultado da rede ou do seletor chegou: o quadro seguinte o entrega
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
        p->mouse_inside = true;
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        p->mouse_inside = false;
        platform_push_event(p, (InputEvent) {.kind = INPUT_EVENT_MOUSE_LEAVE});
        break;
    case SDL_EVENT_MOUSE_MOTION:
        platform_set_mouse_position(p, event->motion.x, event->motion.y);
        p->mouse_inside = true;
        platform_push_event(
            p, (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = p->mouse_position});
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        MouseButton button = platform_translate_button(event->button.button);
        if (button == MOUSE_BUTTON_COUNT) {
            break;
        }
        platform_set_mouse_position(p, event->button.x, event->button.y);
        bool down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        u32 bit = 1u << button;
        p->mouse_buttons = down ? (p->mouse_buttons | bit) : (p->mouse_buttons & ~bit);
        platform_push_event(p, (InputEvent) {
                                   .kind = down ? INPUT_EVENT_MOUSE_DOWN : INPUT_EVENT_MOUSE_UP,
                                   .button = button,
                                   .position = p->mouse_position,
                                   .mods = p->mods,
                               });
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        platform_set_mouse_position(p, event->wheel.mouse_x, event->wheel.mouse_y);
        // Os valores já vêm na direção que o usuário configurou no sistema (rolagem natural
        // inclusive) e seguem a convenção de base_input.h (y > 0 rola para cima). FLIPPED
        // avisa que eles estão invertidos em relação ao movimento físico; desfazer isso
        // contrariaria a configuração do usuário (o protocolo do Wayland recomenda usar os
        // valores como vêm para rolar conteúdo).
        V2 wheel = v2(event->wheel.x, event->wheel.y);
        bool valid = isfinite(wheel.x) && isfinite(wheel.y);
        if (valid && (wheel.x != 0.0f || wheel.y != 0.0f)) {
            platform_push_event(p, (InputEvent) {
                                       .kind = INPUT_EVENT_MOUSE_WHEEL,
                                       .position = p->mouse_position,
                                       .wheel = wheel,
                                       .mods = p->mods,
                                   });
        }
        break;
    }
    default:
        break;
    }
}

// ---- Quadro ------------------------------------------------------------------------------

// Data e hora locais de agora; em falha (relógio indisponível, valor fora de faixa) mantém as
// anteriores. Lidas a cada quadro: a virada do dia aparece no primeiro quadro depois dela, e o
// app pede um despertar para ela (wake_at_us) quando a tela depende da data.
static void platform_update_local(Platform_State *p)
{
    SDL_Time now = 0;
    SDL_DateTime local = {};
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &local, true)) {
        LOG_WARN("data local indisponível: %s", SDL_GetError());
        return;
    }
    bool valid = local.month >= 1 && local.month <= 12 && local.day >= 1 && local.day <= 31 &&
                 local.day_of_week >= 0 && local.day_of_week <= 6 && local.hour >= 0 &&
                 local.hour <= 23 && local.minute >= 0 && local.minute <= 59 && local.second >= 0 &&
                 local.second <= 60;
    if (valid) {
        p->local = (App_DateTime) {
            .year = local.year,
            .month = local.month,
            .day = local.day,
            .weekday = local.day_of_week,
            .hour = local.hour,
            .minute = local.minute,
            .second = MIN(local.second, 59), // segundo bissexto
        };
    }
}

// ---- Pedidos ao sistema --------------------------------------------------------------------

static void platform_wake(void *user)
{
    (void) user;
    SDL_Event event = {.type = SDL_EVENT_USER};
    (void) SDL_PushEvent(&event); // seguro de qualquer thread; acorda o SDL_WaitEvent
}

// No Windows, a espera do vigia tem prazo, e o prazo vencido acorda o laço como um aviso: o app
// confere o banco (PRAGMA data_version, microssegundos) e só relê se algo mudou. O NTFS perde
// avisos do -wal, que a conexão do app mantém aberto: o tamanho e a data dele chegam à pasta mais
// tarde, às vezes só na gravação seguinte. Num Windows 11 de verdade, várias gravações de um agente
// ficam sem aviso nenhum por mais de 15 s, e o Edital, as notificações e o chat parariam até alguém
// mexer. Com o prazo, a gravação aparece em até
// 2 s, com a janela visível ou não (as notificações de fora). No Linux, o inotify não perde.
#ifdef SDL_PLATFORM_WINDOWS
#    define PLATFORM_WATCH_RECHECK_MS 2000
#else
#    define PLATFORM_WATCH_RECHECK_MS (-1)
#endif

// A thread do vigia: a cada mudança do -wal (outro processo gravou, ou o próprio app), e no
// Windows também a cada prazo vencido, marca e acorda o laço, uma vez até o quadro seguinte
// consumir a marca. Termina com file_watch_cancel.
static int SDLCALL platform_watch_thread(void *user)
{
    Platform_State *p = user;
    while (file_watch_wait(p->watch, PLATFORM_WATCH_RECHECK_MS) != FILE_WATCH_CLOSED) {
        if (SDL_SetAtomicInt(&p->watch_changed, 1) == 0) {
            platform_wake(nullptr);
        }
    }
    // A espera acabou sem o fim do app: o sistema falhou. Sem a marca, o app acharia que o banco
    // continua vigiado e não conferiria mais as gravações de fora.
    if (SDL_GetAtomicInt(&p->watch_stopping) == 0) {
        SDL_SetAtomicInt(&p->watch_alive, 0);
        LOG_WARN("o vigia do banco parou (o app confere a cada 2 s)");
        platform_wake(nullptr);
    }
    return 0;
}

// Vigia o -wal do banco em `path` (um arquivo; nada num banco em memória). Sem vigia (o sistema
// recusou, a thread não nasceu), o app confere o banco sozinho a cada 2 s com a janela visível.
static void platform_watch_start(Platform_State *p, Arena *arena, Str8 path)
{
    if (path.len == 0 || str8_equal(path, S8(":memory:"))) {
        return;
    }
    Str8 error = {0};
    Str8 wal = str8_fmt(arena, "%.*s-wal", (int) path.len, (const char *) path.data);
    p->watch = file_watch_open(arena, wal, &error);
    if (p->watch == nullptr) {
        LOG_WARN("o banco não é vigiado (o app confere a cada 2 s): %.*s", (int) error.len,
                 (const char *) error.data);
        return;
    }
    SDL_SetAtomicInt(&p->watch_alive, 1);
    SDL_SetAtomicInt(&p->watch_stopping, 0);
    p->watch_thread = SDL_CreateThread(platform_watch_thread, "vigia do banco", p);
    if (p->watch_thread == nullptr) {
        LOG_WARN("o banco não é vigiado (o app confere a cada 2 s): %s", SDL_GetError());
        file_watch_close(p->watch);
        p->watch = nullptr;
    }
}

static void platform_watch_stop(Platform_State *p)
{
    if (p->watch_thread != nullptr) {
        SDL_SetAtomicInt(&p->watch_stopping, 1);
        file_watch_cancel(p->watch);
        SDL_WaitThread(p->watch_thread, nullptr);
        p->watch_thread = nullptr;
    }
    file_watch_close(p->watch);
    p->watch = nullptr;
}

static App_FetchStatus platform_fetch_status(Net_Status status)
{
    switch (status) {
    case NET_OK:
        return APP_FETCH_OK;
    case NET_OFFLINE:
        return APP_FETCH_OFFLINE;
    case NET_TIMEOUT:
        return APP_FETCH_TIMEOUT;
    case NET_TOO_LARGE:
        return APP_FETCH_TOO_LARGE;
    case NET_CANCELLED:
        return APP_FETCH_CANCELLED;
    case NET_DISK: // só um download grava em disco, e o app não pede download
        return APP_FETCH_OFFLINE;
    }
    UNREACHABLE();
}

// Resposta que não passa pela rede, entregue no quadro seguinte.
static void platform_fetch_reply(Platform_State *p, u64 id, App_FetchStatus status)
{
    if (p->immediate_count < PLATFORM_IMMEDIATE_MAX) {
        p->immediate[p->immediate_count++] = (App_FetchResult) {.id = id, .status = status};
    } else {
        LOG_WARN("pedido de rede sem resposta: fila de respostas cheia");
    }
}

static void SDLCALL platform_dialog_done(void *userdata, const char *const *files, int filter)
{
    (void) userdata;
    (void) filter;
    SDL_LockMutex(platform_dialog.lock);
    if (!platform_dialog.closed && platform_dialog.id != 0) {
        if (files == nullptr) {
            LOG_WARN("o seletor de arquivo falhou: %s", SDL_GetError());
            platform_dialog.status = APP_FILE_FAILED;
        } else if (files[0] == nullptr) {
            platform_dialog.status = APP_FILE_CANCELLED;
        } else {
            platform_dialog.status = APP_FILE_CHOSEN;
            platform_dialog.path = str8_copy(platform_dialog.arena, str8_cstr(files[0]));
        }
        platform_dialog.done = true;
    }
    SDL_UnlockMutex(platform_dialog.lock);
    platform_wake(nullptr);
}

// Abre o seletor nativo (assíncrono). Um de cada vez: com outro em aberto, o pedido falha.
static void platform_dialog_open(Platform_State *p, const App_FileRequest *request)
{
    if (platform_dialog.lock == nullptr) {
        platform_dialog.lock = SDL_CreateMutex();
        platform_dialog.arena = arena_create(KB(4));
    }
    if (platform_dialog.lock == nullptr) {
        p->chosen = (App_FileResult) {.id = request->id, .status = APP_FILE_FAILED};
        return;
    }
    SDL_LockMutex(platform_dialog.lock);
    bool busy = platform_dialog.id != 0;
    if (!busy) {
        arena_clear(platform_dialog.arena);
        Arena *arena = platform_dialog.arena;
        u32 count = 0;
        if (request->filter_name.len > 0 && request->filter_pattern.len > 0) {
            platform_dialog.filters[count++] = (SDL_DialogFileFilter) {
                .name = str8_to_cstr(arena, request->filter_name),
                .pattern = str8_to_cstr(arena, request->filter_pattern),
            };
        }
        platform_dialog.filters[count++] =
            (SDL_DialogFileFilter) {.name = "Todos os arquivos", .pattern = "*"};
        platform_dialog.id = request->id;
        platform_dialog.done = false;
        platform_dialog.path = (Str8) {0};
        SDL_UnlockMutex(platform_dialog.lock);
        // O SDL copia o que precisa; os filtros ficam na arena até o callback, por garantia.
        SDL_ShowOpenFileDialog(platform_dialog_done, nullptr, p->window, platform_dialog.filters,
                               (int) count, nullptr, false);
        return;
    }
    SDL_UnlockMutex(platform_dialog.lock);
    LOG_WARN("seletor de arquivo pedido com outro aberto: ignorado");
    p->chosen = (App_FileResult) {.id = request->id, .status = APP_FILE_FAILED};
}

// As respostas que o app recebe neste quadro, copiadas para a arena dos eventos.
static void platform_io_input(Platform_State *p, App_FrameInput *frame)
{
    u32 capacity = PLATFORM_IMMEDIATE_MAX + PLATFORM_FETCHED_MAX;
    App_FetchResult *fetched = PUSH_ARRAY(p->event_arena, App_FetchResult, capacity);
    u32 count = 0;
    for (u32 i = 0; i < p->immediate_count; i++) {
        fetched[count++] = p->immediate[i];
    }
    p->immediate_count = 0;
    if (p->net != nullptr) {
        Net_Result results[PLATFORM_FETCHED_MAX];
        u32 taken = net_take(p->net, p->event_arena, results, PLATFORM_FETCHED_MAX);
        for (u32 i = 0; i < taken; i++) {
            fetched[count++] = (App_FetchResult) {
                .id = results[i].id,
                .status = platform_fetch_status(results[i].status),
                .http_status = results[i].http_status,
                .body = results[i].body,
            };
        }
    }
    frame->fetched = fetched;
    frame->fetched_count = count;
    frame->db_watched = p->watch_thread != nullptr && SDL_GetAtomicInt(&p->watch_alive) != 0;
    frame->db_changed = SDL_SetAtomicInt(&p->watch_changed, 0) != 0;
    frame->opened = p->opened;
    frame->chosen = p->chosen;
    frame->agent_failed = p->agent_failed;
    frame->clipboard_failed = p->clipboard_failed;
    p->opened = (App_OpenResult) {0};
    p->chosen = (App_FileResult) {0};
    p->agent_failed = 0;
    p->clipboard_failed = false;
    if (platform_dialog.lock != nullptr) {
        SDL_LockMutex(platform_dialog.lock);
        // O quadro leva uma resposta de seletor: se já leva a recusa de outro pedido, a do seletor
        // fica para o quadro seguinte (nenhuma das duas se perde).
        bool deferred = platform_dialog.done && frame->chosen.id != 0;
        if (platform_dialog.done && !deferred) {
            frame->chosen = (App_FileResult) {
                .id = platform_dialog.id,
                .status = platform_dialog.status,
                .path = str8_copy(p->event_arena, platform_dialog.path),
            };
            platform_dialog.id = 0;
            platform_dialog.done = false;
        }
        SDL_UnlockMutex(platform_dialog.lock);
        if (deferred) {
            platform_wake(nullptr);
        }
    }
}

// Abre `target` com o programa padrão (sem shell): o link como está; um arquivo, se existe e
// não é programa, pelo caminho (Windows) ou pela URI file:// (platform_file_target).
static App_OpenStatus platform_open(Platform_State *p, Str8 target)
{
    Str8 uri = {0};
    App_OpenStatus status = platform_open_target(p->event_arena, target, &uri);
    if (status == APP_OPEN_OK && !platform_is_web_link(target)) {
        SDL_PathInfo info = {};
        if (!SDL_GetPathInfo(str8_to_cstr(p->event_arena, target), &info) ||
            info.type == SDL_PATHTYPE_NONE) {
            status = APP_OPEN_NOT_FOUND;
        }
    }
    if (status == APP_OPEN_OK && !SDL_OpenURL(str8_to_cstr(p->event_arena, uri))) {
        LOG_WARN("o sistema não abriu o link: %s", SDL_GetError());
        status = APP_OPEN_FAILED;
    }
    return status;
}

// f32 → int de uma coordenada de janela: NaN vira 0 e o que passa de ±2^30 satura (a conversão
// fora da faixa seria comportamento indefinido; o retângulo vem do layout, sem teto próprio).
static int platform_window_coord(f32 v)
{
    return isfinite(v) ? (int) f32_clamp(v, -1073741824.0f, 1073741824.0f) : 0;
}

// Os pedidos do quadro: entrada de texto, área de transferência, rede, abrir e seletor.
// O assistente de IA (app.h, "O assistente de IA"): a ferramenta dos agentes ao lado do programa,
// lançada solta com o banco aberto, e o processo de um pedido cancelado, morto com o grupo dele.
static void platform_agent_output(Platform_State *p, const App_FrameOutput *output)
{
    if (output->agent_kill > 0 && !process_kill_tree(output->agent_kill)) {
        LOG_WARN("o processo %lld do assistente já tinha terminado",
                 (long long) output->agent_kill);
    }
    const App_AgentRun *run = &output->agent_run;
    if (run->count == 0) {
        return;
    }
    if (p->db_path.len == 0) {
        LOG_WARN("o assistente não roda sem um banco em arquivo");
        p->agent_failed = run->id;
        p->animating = true; // a falha chega no próximo quadro, sem esperar evento
        return;
    }
    Str8 dir = process_program_dir(p->event_arena);
#ifdef SDL_PLATFORM_WINDOWS
    Str8 tool = str8_fmt(p->event_arena, "%.*s\\mentoria-agente.exe", (int) dir.len, dir.data);
#else
    Str8 tool = str8_fmt(p->event_arena, "%.*s/mentoria-agente", (int) dir.len, dir.data);
#endif
    // A operação primeiro (a ferramenta a lê antes das opções), o banco do app no fim.
    Str8 argv[3 + APP_AGENT_ARGS_MAX] = {tool};
    u32 argc = 1;
    for (u32 i = 0; i < run->count && i < APP_AGENT_ARGS_MAX; i++) {
        argv[argc++] = run->args[i];
    }
    argv[argc++] = S8("--banco");
    argv[argc++] = p->db_path;
    Str8 error = {0};
    if (process_start(p->event_arena,
                      &(ProcessOptions) {.argv = argv, .argc = argc, .cwd = dir, .detach = true},
                      &error) == nullptr &&
        error.len > 0) {
        LOG_WARN("o assistente não começou: %.*s", (int) error.len, (const char *) error.data);
        p->agent_failed = run->id;
        p->animating = true;
    }
}

static void platform_io_output(Platform_State *p, const App_FrameOutput *output)
{
    if (output->text_input != p->text_input) {
        bool ok = output->text_input ? SDL_StartTextInput(p->window) : SDL_StopTextInput(p->window);
        if (!ok) {
            LOG_WARN("entrada de texto: %s", SDL_GetError());
        }
        p->text_input = output->text_input;
        p->text_input_rect = (Rect) {0};
    }
    Rect rect = output->text_input_rect;
    Rect last = p->text_input_rect;
    bool moved =
        rect.x0 != last.x0 || rect.y0 != last.y0 || rect.x1 != last.x1 || rect.y1 != last.y1;
    if (p->text_input && moved) {
        f32 density = platform_sane_scale(SDL_GetWindowPixelDensity(p->window));
        SDL_Rect area = {platform_window_coord(rect.x0 / density),
                         platform_window_coord(rect.y0 / density),
                         platform_window_coord((rect.x1 - rect.x0) / density) + 1,
                         platform_window_coord((rect.y1 - rect.y0) / density) + 1};
        (void) SDL_SetTextInputArea(p->window, &area, 0);
        p->text_input_rect = rect;
    }
    if (output->clipboard.len > 0 &&
        !SDL_SetClipboardText(str8_to_cstr(p->event_arena, output->clipboard))) {
        LOG_WARN("área de transferência: %s", SDL_GetError());
        p->clipboard_failed = true;
    }
    platform_agent_output(p, output);
    for (u32 i = 0; i < output->fetch_count; i++) {
        const App_FetchRequest *request = &output->fetches[i];
        Str8 host = {0};
        Str8 path = {0};
        if (!platform_fetch_allowed(request->url, &host, &path) ||
            request->max_bytes > APP_FETCH_MAX_BYTES) {
            Str8 shown = str8_clip(request->url, 200u);
            LOG_WARN("pedido de rede recusado: %.*s", (int) shown.len, (const char *) shown.data);
            platform_fetch_reply(p, request->id, APP_FETCH_REFUSED);
        } else if (p->net == nullptr) {
            platform_fetch_reply(p, request->id, APP_FETCH_OFFLINE);
        } else {
            net_get(p->net, request->id, host, path, request->max_bytes);
        }
    }
    if (output->open.id != 0) {
        p->opened = (App_OpenResult) {.id = output->open.id,
                                      .status = platform_open(p, output->open.target)};
    }
    if (output->choose_file.id != 0) {
        platform_dialog_open(p, &output->choose_file);
    }
    // O que já tem resposta chega no próximo quadro, sem esperar evento.
    if (p->immediate_count > 0 || p->opened.id != 0 || p->chosen.id != 0) {
        p->animating = true;
    }
}

static f64 platform_elapsed_ms(u64 begin, u64 end)
{
    return (f64) (end - begin) * 1000.0 / (f64) SDL_GetPerformanceFrequency();
}

// ---- A folha das notificações de fora -----------------------------------------------------------

static void platform_overlay_open(Platform_State *p)
{
    p->overlay = (Platform_Overlay) {0};
#ifdef SDL_PLATFORM_LINUX
    const char *video = SDL_GetCurrentVideoDriver();
    if (video != nullptr && strcmp(video, "wayland") == 0) {
        overlay_wl_open(&p->overlay.wl, p->window);
    }
#elifdef SDL_PLATFORM_WINDOWS
    void *hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(p->window),
                                        SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    p->overlay.win = overlay_win_create(hwnd, platform_wake, nullptr);
#endif
}

static bool platform_overlay_available(const Platform_State *p)
{
#ifdef SDL_PLATFORM_LINUX
    return p->overlay.wl.available;
#elifdef SDL_PLATFORM_WINDOWS
    return p->overlay.win != nullptr;
#else
    (void) p;
    return false;
#endif
}

static void platform_overlay_close(Platform_State *p)
{
#ifdef SDL_PLATFORM_LINUX
    overlay_wl_close(&p->overlay.wl);
#elifdef SDL_PLATFORM_WINDOWS
    overlay_win_destroy(p->overlay.win);
    free(p->overlay.scratch);
    p->overlay = (Platform_Overlay) {0};
#else
    (void) p;
#endif
}

#ifdef SDL_PLATFORM_WINDOWS
// A folha no Windows: do tamanho que cabe na área de trabalho, pintada nos bits da janela em
// camadas com o mouse dela; escondida (e a memória devolvida) quando o app não a quer.
static App_OverlayOutput platform_overlay_win_frame(Platform_Overlay *s, App *app, u64 time_us)
{
    App_OverlayOutput out = {0};
    if (s->win == nullptr) {
        return out;
    }
    if (!app_overlay_wanted(app)) {
        overlay_win_hide(s->win);
        free(s->scratch);
        s->scratch = nullptr;
        s->scratch_bytes = 0;
        return out;
    }
    f32 scale = 1.0f;
    i32 work_height = 0;
    overlay_win_metrics(s->win, &scale, &work_height);
    scale = platform_sane_scale(scale);
    i32 height = MIN((i32) APP_OVERLAY_HEIGHT, MAX((i32) ((f32) work_height / scale) - 16, 200));
    i32 px_w = MAX(1, (i32) ceilf((f32) APP_OVERLAY_WIDTH * scale));
    i32 px_h = MAX(1, (i32) ceilf((f32) height * scale));
    u32 *pixels = overlay_win_pixels(s->win, px_w, px_h);
    u64 bytes = (u64) px_w * (u64) px_h * sizeof(u32);
    if (s->scratch_bytes != bytes) {
        free(s->scratch);
        s->scratch = malloc(bytes);
        s->scratch_bytes = s->scratch != nullptr ? bytes : 0;
    }
    if (pixels == nullptr || s->scratch == nullptr) {
        return out;
    }
    Overlay_WinInput mouse = {0};
    overlay_win_input(s->win, &mouse);
    Input input = {
        .events = mouse.events,
        .event_count = mouse.event_count,
        .mouse_position = mouse.mouse,
        .mouse_inside = mouse.inside,
        .mouse_buttons = mouse.buttons,
    };
    Bitmap target = {.pixels = pixels, .width = px_w, .height = px_h, .stride = px_w};
    Bitmap scratch = {.pixels = s->scratch, .width = px_w, .height = px_h, .stride = px_w};
    app_overlay_frame(app,
                      &(App_OverlayInput) {.input = &input, .scale = scale, .time_us = time_us},
                      target, scratch, &out);
    overlay_win_consume(s->win);
    (void) overlay_win_show(s->win);
    overlay_win_cursor(s->win, out.cursor == UI_CURSOR_POINTER);
    if (out.activate) {
        overlay_win_activate(s->win);
    }
    return out;
}
#endif

// Depois do app_frame: a folha (aberta, pintada ou fechada, como o app quer) e o piscar da janela
// quando uma notificação espera o foco sem a folha. Os pedidos da folha (animação, despertar)
// somam aos da janela.
static void platform_overlay_after(Platform_State *p, u64 time_us, const App_FrameOutput *output)
{
    SDL_WindowFlags flags = SDL_GetWindowFlags(p->window);
    if ((flags & SDL_WINDOW_INPUT_FOCUS) != 0) {
        p->overlay.flash = false;
    } else if (output->attention && !p->overlay.flash) {
        p->overlay.flash = true;
        (void) SDL_FlashWindow(p->window, SDL_FLASH_UNTIL_FOCUSED);
    }
#ifdef SDL_PLATFORM_LINUX
    SDL_DisplayID display = SDL_GetDisplayForWindow(p->window);
    f32 scale = platform_sane_scale(SDL_GetDisplayContentScale(display));
    SDL_Rect usable = {0};
    i32 height = SDL_GetDisplayUsableBounds(display, &usable) ? usable.h : 1080;
    App_OverlayOutput out = overlay_wl_frame(&p->overlay.wl, p->app, time_us, scale, height);
#elifdef SDL_PLATFORM_WINDOWS
    App_OverlayOutput out = platform_overlay_win_frame(&p->overlay, p->app, time_us);
#else
    App_OverlayOutput out = {0};
    (void) time_us;
#endif
    p->animating = p->animating || out.animating;
    if (out.wake_at_us != 0 && (p->wake_at_us == 0 || out.wake_at_us < p->wake_at_us)) {
        p->wake_at_us = out.wake_at_us;
    }
}

// Desenha e apresenta um quadro com os eventos pendentes e guarda os pedidos do app (animação,
// despertar). Janela minimizada: o app roda sem alvo (entrada e temporizadores, como o relógio de
// um simulado) e o despertar dele vale. Em erro, não há pedidos: o próximo evento acorda.
static void platform_draw_frame(Platform_State *p)
{
    p->animating = false;
    p->wake_at_us = 0;
    i32 width = 0;
    i32 height = 0;
    if (!SDL_GetWindowSizeInPixels(p->window, &width, &height)) {
        LOG_ERROR("tamanho da janela indisponível: %s", SDL_GetError());
        return;
    }
    R_Canvas *canvas = nullptr;
    Bitmap target = {0};
    if (width > 0 && height > 0) {
        target = present_begin(&p->present, width, height, &canvas);
    }

    platform_update_local(p);
    Input input = {
        .events = p->events,
        .event_count = p->event_count,
        .mouse_position = p->mouse_position,
        .mouse_inside = p->mouse_inside,
        .mouse_buttons = p->mouse_buttons,
        .mods = p->mods,
    };
    p->frame_start_ns = SDL_GetTicksNS();
    App_FrameInput frame_input = {
        .input = &input,
        .display_scale = platform_sane_scale(SDL_GetWindowDisplayScale(p->window)),
        .system_dark = SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK,
        .time_us = p->frame_start_ns / 1000,
        .local = p->local,
        .stats = p->stats,
    };
    platform_io_input(p, &frame_input);
    SDL_WindowFlags window_flags = SDL_GetWindowFlags(p->window);
    frame_input.away =
        (window_flags & SDL_WINDOW_INPUT_FOCUS) == 0 ||
        (window_flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN | SDL_WINDOW_OCCLUDED)) != 0;
    frame_input.overlay = platform_overlay_available(p);
    App_FrameOutput output = {};
    if (target.pixels == nullptr) {
        // Minimizada, ou sem onde pintar agora (a apresentação acorda o laço quando tiver).
        app_frame(p->app, &frame_input, (Bitmap) {}, &output);
        present_end(&p->present, target, false, (RectI) {0});
        p->animating = output.animating;
        p->wake_at_us = output.wake_at_us;
        p->quit = p->quit || output.quit;
        platform_io_output(p, &output);
        platform_overlay_after(p, frame_input.time_us, &output);
        return;
    }
    frame_input.canvas = canvas;
    frame_input.executor = &p->pool.executor;

    u64 begin = SDL_GetPerformanceCounter();
    app_frame(p->app, &frame_input, target, &output);
    u64 drawn = SDL_GetPerformanceCounter();
    // Para a janela vai só o que mudou; o quadro igual não é apresentado, a não ser que a janela
    // precise do alvo de novo.
    present_end(&p->present, target, output.drawn, output.dirty);
    u64 presented = SDL_GetPerformanceCounter();

    p->stats = (App_FrameStats) {
        .frame_ms = platform_elapsed_ms(begin, drawn),
        .present_ms = platform_elapsed_ms(drawn, presented),
    };
    p->frames_drawn += 1;
    p->animating = output.animating;
    p->wake_at_us = output.wake_at_us;
    platform_set_cursor(p, &output);
    platform_io_output(p, &output);
    platform_overlay_after(p, frame_input.time_us, &output);
    if (output.quit || (p->frame_limit > 0 && p->frames_drawn >= p->frame_limit)) {
        p->quit = true;
    }
}

// Um quadro consome os eventos pendentes: entregues ao app (também com a janela minimizada, que
// roda o app sem alvo) ou, em erro, descartados. O estado da entrada (mouse, modificadores)
// segue.
static void platform_frame(Platform_State *p)
{
    ASSERT(!p->in_frame);
    p->in_frame = true;
    platform_draw_frame(p);
    arena_clear(p->event_arena);
    p->events = nullptr;
    p->event_count = 0;
    p->event_capacity = 0;
    p->in_frame = false;
}

// Redimensionamento ao vivo no Windows: o laço modal do sistema prende a thread principal
// dentro do SDL (o laço principal fica parado em SDL_WaitEvent ou SDL_PollEvent) e só os
// event watches são chamados. O SDL marca esses EXPOSED com data1 = 1; os demais chegam pela
// fila e acordam o laço principal normalmente.
static bool SDLCALL platform_event_watch(void *userdata, SDL_Event *event)
{
    Platform_State *p = userdata;
    bool live_resize = event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.data1 == 1;
    if (live_resize && !p->in_frame && !p->quit && SDL_IsMainThread()) {
        present_expose(&p->present);
        platform_frame(p);
    }
    return true; // ignorado em event watches
}

// Dorme até o que vier primeiro: um evento, o despertar pedido pelo app ou, com animação, o
// próximo período do monitor (só quando a apresentação não esperou o vsync). Sem pedido
// nenhum, SDL_WaitEvent: parado, zero CPU.
static void platform_wait(Platform_State *p)
{
    u64 now = SDL_GetTicksNS();
    u64 deadline = 0; // ns no relógio do SDL_GetTicksNS; 0 = sem prazo
    if (p->animating) {
        deadline = present_next_frame(&p->present, p->frame_start_ns, p->frame_period_ns);
        if (deadline <= now + PLATFORM_WAIT_SLACK_NS) {
            return; // o vsync (ou o compositor) já segurou o quadro: o próximo é agora
        }
    } else if (p->wake_at_us != 0) {
        deadline = p->wake_at_us * 1000;
        if (deadline <= now) {
            return;
        }
    }
    SDL_Event event;
    bool got_event = false;
    if (deadline == 0) {
        present_idle(&p->present);
        if (!SDL_WaitEvent(&event)) {
            base_fatal("falha ao esperar eventos: %s", SDL_GetError());
        }
        got_event = true;
    } else {
        // Arredonda para cima: acordar um pouco antes do prazo só faria o laço esperar de novo.
        u64 remaining_ms = (deadline - now + 999999) / 1000000;
        got_event = SDL_WaitEventTimeout(&event, (Sint32) MIN(remaining_ms, (u64) INT32_MAX));
    }
    if (got_event) {
        platform_handle_event(p, &event);
    }
}

static void platform_update_background(Platform_Update *up); // platform_atualizar.c

static void platform_run(Platform_State *p)
{
    while (!p->quit) {
        // --frames conta quadros sem esperar (teste de fumaça).
        if (p->frame_limit == 0) {
            platform_wait(p);
        }
        // Termina no fim do ciclo atual mesmo com eventos chegando sem parar.
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            platform_handle_event(p, &event);
        }
        if (p->update != nullptr) {
            platform_update_background(p->update); // o fim de um download acorda o laço
        }
        if (p->quit) {
            break;
        }
        platform_frame(p);
    }
}

// ---- Linha de comando --------------------------------------------------------------------

typedef struct Platform_Options {
    Str8 db_path;     // --banco; vazio = o padrão, na pasta de dados do usuário
    Str8 import_path; // --importar; vazio = abrir a janela
    u64 frame_limit;  // --frames N; 0 = sem limite
    bool has_screen;
    App_Screen screen;
    bool has_theme;
    App_ThemeChoice theme;
    // A atualização automática: esta é a versão nova, aberta pela antiga, que espera o aviso dela
    // neste arquivo (platform_atualizar.c). Os argumentos são os de quem a abriu, para a nova abrir
    // com os mesmos.
    Str8 handover_path;
    int argc;
    char *const *argv;
} Platform_Options;

// Explica o erro e o uso em stderr e devolve false; o chamador sai com código 2.
BASE_PRINTF_FORMAT(1, 2) static bool platform_args_error(const char *fmt, ...)
{
#ifdef SDL_PLATFORM_WINDOWS
    platform_win32_attach_console(); // o .exe de janela, lançado de um terminal, escreve nele
#endif
    fputs(PLATFORM_EXE ": ", stderr);
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputs("\nuso: " PLATFORM_EXE " [--banco ARQUIVO] [--frames N] [--screen ", stderr);
    for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
        Str8 slug = app_screen_slug((App_Screen) i);
        fprintf(stderr, "%s%.*s", i == 0 ? "" : "|", (int) slug.len, (const char *) slug.data);
    }
    fputs("] [--theme sistema|claro|escuro]\n"
          "     " PLATFORM_EXE " [--banco ARQUIVO] --importar ARQUIVO.json\n",
          stderr);
    return false;
}

// false quando o valor não serve para a opção (que já se sabe ser uma das conhecidas).
static bool platform_parse_option(Str8 name, Str8 value, Platform_Options *options)
{
    if (str8_equal(name, S8("--banco"))) {
        options->db_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--depois-de-atualizar"))) {
        options->handover_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--importar"))) {
        options->import_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--frames"))) {
        i64 frames = 0;
        if (!str8_to_i64(value, &frames) || frames < 1) {
            return false;
        }
        options->frame_limit = (u64) frames;
        return true;
    }
    if (str8_equal(name, S8("--screen"))) {
        for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
            if (str8_equal(value, app_screen_slug((App_Screen) i))) {
                options->has_screen = true;
                options->screen = (App_Screen) i;
                return true;
            }
        }
        return false;
    }
    ASSERT(str8_equal(name, S8("--theme")));
    const struct {
        Str8 name;
        App_ThemeChoice theme;
    } themes[] = {
        {S8("sistema"), APP_THEME_SYSTEM},
        {S8("claro"), APP_THEME_LIGHT},
        {S8("escuro"), APP_THEME_DARK},
    };
    for (u32 i = 0; i < ARRAY_COUNT(themes); i++) {
        if (str8_equal(value, themes[i].name)) {
            options->has_theme = true;
            options->theme = themes[i].theme;
            return true;
        }
    }
    return false;
}

// false (com a explicação já impressa) quando algum argumento é desconhecido ou inválido.
static bool platform_parse_args(int argc, char *const argv[], Platform_Options *options)
{
    static const char *const known_options[] = {"--banco",  "--importar", "--frames",
                                                "--screen", "--theme",    "--depois-de-atualizar"};
    for (int i = 1; i < argc; i++) {
        Str8 name = str8_cstr(argv[i]);
        bool known = false;
        for (u32 k = 0; k < ARRAY_COUNT(known_options); k++) {
            known = known || str8_equal(name, str8_cstr(known_options[k]));
        }
        if (!known) {
            return platform_args_error("argumento desconhecido: %s", argv[i]);
        }
        if (i + 1 >= argc) {
            return platform_args_error("%s precisa de um valor", argv[i]);
        }
        if (!platform_parse_option(name, str8_cstr(argv[i + 1]), options)) {
            return platform_args_error("valor inválido para %s: \"%s\"", argv[i], argv[i + 1]);
        }
        i += 1;
    }
    bool window_options = options->frame_limit > 0 || options->has_screen || options->has_theme;
    if (options->import_path.len > 0 && window_options) {
        return platform_args_error("--importar não abre a janela: não use --frames, --screen nem "
                                   "--theme com ele");
    }
    return true;
}

// ---- Banco e importação ----------------------------------------------------------------------

// Abre o banco de --banco ou, sem ela, o da pasta de dados do usuário (o SDL a escolhe e cria),
// com o papel de quem o usa (o app, ou a ferramenta no --importar). `path` recebe o caminho usado
// (vazio se a pasta de dados não existe). nullptr em falha, com o motivo em `error`.
static Db *platform_db_open(Arena *arena, Str8 option_path, Db_Role role, Str8 *path, Str8 *error,
                            Db_OpenProgress *progress, void *user)
{
    *path = option_path;
    if (path->len == 0) {
        char *dir = SDL_GetPrefPath("", PLATFORM_APP_ID); // termina no separador do sistema
        if (dir == nullptr) {
            *error = str8_fmt(arena, "a pasta de dados do usuário não está disponível (%s)",
                              SDL_GetError());
            return nullptr;
        }
        *path = str8_fmt(arena, "%s%s", dir, PLATFORM_DB_FILE);
        SDL_free(dir);
    }
    Db_OpenOptions open = {.role = role, .progress = progress, .user = user};
    return db_open_with(arena, *path, &open, nullptr, error);
}

// Agora, em hora local, "AAAA-MM-DD HH:MM:SS": o instante de uma importação de cronograma (que
// decide por ele o que já passou), de materiais ou de notas. Vazio se o relógio não estiver
// disponível (import_json recusa então os formatos datados).
static Str8 platform_local_now(Arena *arena)
{
    SDL_Time now = 0;
    SDL_DateTime local = {};
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &local, true)) {
        LOG_WARN("data e hora locais indisponíveis: %s", SDL_GetError());
        return (Str8) {};
    }
    return str8_fmt(arena, "%04d-%02d-%02d %02d:%02d:%02d", local.year, local.month, local.day,
                    local.hour, local.minute, MIN(local.second, 59)); // 60: segundo bissexto
}

// Cópia de `text` com os caracteres de controle ASCII (< 0x20 e DEL) trocados por '?': as
// mensagens de falha citam trechos do JSON, e um ESC cru mexeria no terminal de quem importa.
// Os bytes de UTF-8 multibyte são todos ≥ 0x80 e passam intactos.
static Str8 platform_printable(Arena *arena, Str8 text)
{
    u8 *out = PUSH_ARRAY(arena, u8, text.len + 1u);
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        out[i] = c < 0x20 || c == 0x7F ? (u8) '?' : c;
    }
    return str8(out, text.len);
}

// --importar: lê o arquivo, abre o banco e importa pelo formato do arquivo (import_json), sem
// janela e sem vídeo. Devolve o código de saída: 0 com o resumo em stdout; 1 com o motivo em
// stderr. O arquivo é lido antes de o banco ser aberto: um caminho errado não cria banco nem pasta.
static int platform_import(Arena *arena, const Platform_Options *options)
{
#ifdef SDL_PLATFORM_WINDOWS
    platform_win32_attach_console(); // o .exe de janela, lançado de um terminal, escreve nele
#endif
    const char *json_path = str8_to_cstr(arena, options->import_path);
    Str8 json = {};
    Str8 error = {};
    if (!import_read(arena, options->import_path, &json, &error)) {
        error = platform_printable(arena, error);
        fprintf(stderr, PLATFORM_EXE ": %s: %.*s\n", json_path, (int) error.len,
                (const char *) error.data);
        return 1;
    }
    Str8 db_path = {};
    // Quem importa pela linha de comando são os agentes, com o app aberto ou não: o papel da
    // ferramenta espera a trava até 10 s, não confere a marca de aberto do app (ela está lá
    // enquanto ele roda) e grava no diário como agente.
    Db *db =
        platform_db_open(arena, options->db_path, DB_ROLE_TOOL, &db_path, &error, nullptr, nullptr);
    if (db == nullptr) {
        error = platform_printable(arena, error);
        fprintf(stderr, PLATFORM_EXE ": %.*s\n", (int) error.len, (const char *) error.data);
        return 1;
    }
    Str8 summary = {};
    bool imported = import_json(db, arena, json, options->import_path, platform_local_now(arena),
                                &summary, &error);
    db_close(db);
    if (!imported) {
        error = platform_printable(arena, error);
        fprintf(stderr, PLATFORM_EXE ": %s: %.*s\n", json_path, (int) error.len,
                (const char *) error.data);
        return 1;
    }
    summary = platform_printable(arena, summary);
    printf("%.*s\nBanco: %.*s\n", (int) summary.len, (const char *) summary.data, (int) db_path.len,
           (const char *) db_path.data);
    // Um script lê o resumo: saída que não chegou (pipe fechado, disco cheio) é falha.
    if (fflush(stdout) != 0 || ferror(stdout) != 0) {
        fputs(PLATFORM_EXE ": falha ao escrever o resumo da importação\n", stderr);
        return 1;
    }
    return 0;
}

// ---- Log em arquivo ------------------------------------------------------------------------
// docs/arquitetura.md, "Diagnóstico": aberto pelo menu do sistema, o app não tem terminal, e os
// avisos (o app abriu sem banco, a rede indisponível, o renderizador trocado, um erro fatal) iriam
// para lugar nenhum. O app com janela grava cada linha do log também em
//   Linux:   $XDG_STATE_HOME/mentoria/mentoria.log (sem a variável: ~/.local/state/mentoria/)
//   Windows: %LOCALAPPDATA%\MentorIA\mentoria.log
// com a data e a hora na frente e uma linha de abertura por sessão. Rotação: passou de
// PLATFORM_LOG_MAX_BYTES, o arquivo vira mentoria.log.1 (o .1 anterior se perde) e um novo começa;
// o disco gasta no máximo o dobro disso. Sem a pasta ou sem permissão, o app segue só com o
// stderr (o motivo vai nele). O --importar e as outras ferramentas não gravam arquivo: rodam num
// terminal ou num agente, que leem o stderr.
//
// Cada linha é um file_append (base_file.h): o arquivo fica aberto só durante a escrita, então um
// programa que o app lança (o xdg-open de um link, o que ele abre) não o herda, e outra janela do
// app, ou um editor, pode abrir o mesmo log.

#define PLATFORM_LOG_MAX_BYTES MB(1)
#define PLATFORM_LOG_STAMP_MAX 32u // "AAAA-MM-DD HH:MM:SS " e o '\0'

typedef struct Platform_Log {
    SDL_Mutex *lock; // as linhas chegam de qualquer thread
    // Os caminhos e os motivos de cada escrita, com a trava: a thread que escreve (a do seletor de
    // arquivo, que o SDL cria) não ganha arenas de rascunho que ninguém soltaria.
    Arena *arena;
    bool on;   // grava (desliga numa falha e no fechamento)
    bool busy; // dentro de uma escrita: um erro fatal dela volta ao log, que não grava de novo
    Str8 path; // mentoria.log
    Str8 old;  // mentoria.log.1
    u64 size;  // bytes no arquivo atual
} Platform_Log;

// Vive até o processo sair: o destino fica registrado (um aviso tardio de outra thread, como o do
// seletor de arquivo, não corre com o fechamento) e só para de gravar no platform_log_close.
static Platform_Log platform_log;

// A pasta do log, vazia se o sistema não diz onde fica a pasta do usuário.
static Str8 platform_log_dir(Arena *arena)
{
#ifdef SDL_PLATFORM_WINDOWS
    const char *local = SDL_getenv("LOCALAPPDATA"); // em UTF-8 (o SDL lê o ambiente em UTF-16)
    return local != nullptr && local[0] != '\0' ? str8_fmt(arena, "%s\\MentorIA", local)
                                                : (Str8) {0};
#else
    // A especificação XDG: só um caminho absoluto vale; senão, o padrão dentro de $HOME.
    const char *state = SDL_getenv("XDG_STATE_HOME");
    if (state != nullptr && state[0] == '/') {
        return str8_fmt(arena, "%s/mentoria", state);
    }
    const char *home = SDL_getenv("HOME");
    return home != nullptr && home[0] == '/' ? str8_fmt(arena, "%s/.local/state/mentoria", home)
                                             : (Str8) {0};
#endif
}

// "AAAA-MM-DD HH:MM:SS " em hora local (vazio, sem o relógio).
static u64 platform_log_stamp(char *out, u64 size)
{
    SDL_Time now = 0;
    SDL_DateTime t = {};
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &t, true)) {
        return 0;
    }
    int len = SDL_snprintf(out, size, "%04d-%02d-%02d %02d:%02d:%02d ", t.year, t.month, t.day,
                           t.hour, t.minute, MIN(t.second, 59));
    return len > 0 ? MIN((u64) len, size - 1u) : 0;
}

// O log em arquivo para (segue só no stderr), com o motivo no stderr: daqui não se chama o log.
static void platform_log_stop(Platform_Log *log, Str8 error)
{
    log->on = false;
    fprintf(stderr, "[aviso] log em arquivo parado (%.*s): %.*s\n", (int) log->path.len,
            (const char *) log->path.data, (int) error.len, (const char *) error.data);
}

static void platform_log_write(void *user, LogLevel level, const char *line, u64 len)
{
    (void) level;
    Platform_Log *log = user;
    SDL_LockMutex(log->lock); // a do SDL é recursiva: o erro fatal desta mesma thread volta aqui
    if (log->on && !log->busy) {
        log->busy = true;
        char text[PLATFORM_LOG_STAMP_MAX + LOG_LINE_MAX]; // a data e a linha numa escrita só
        u64 stamp_len = platform_log_stamp(text, PLATFORM_LOG_STAMP_MAX);
        len = MIN(len, (u64) LOG_LINE_MAX);
        memcpy(text + stamp_len, line, len);
        TempArena temp = temp_begin(log->arena);
        Str8 error = {0};
        // Passou do máximo: o arquivo vira o .1 (o anterior se perde) e esta linha começa outro.
        if (log->size > 0 && log->size + stamp_len + len > PLATFORM_LOG_MAX_BYTES) {
            if (file_rename(log->arena, log->path, log->old, &error)) {
                log->size = 0;
            } else {
                platform_log_stop(log, error);
            }
        }
        if (log->on) {
            if (file_append(log->arena, log->path, str8((const u8 *) text, stamp_len + len),
                            &error)) {
                log->size += stamp_len + len;
            } else { // disco cheio, por exemplo: para de tentar a cada linha
                platform_log_stop(log, error);
            }
        }
        temp_end(temp);
        log->busy = false;
    }
    SDL_UnlockMutex(log->lock);
}

// Abre o log em arquivo (ver acima) e registra o destino no log da base. Antes das threads.
static void platform_log_open(Arena *arena)
{
    Str8 dir = platform_log_dir(arena);
    Str8 error = {0};
    if (dir.len == 0) {
        LOG_WARN("sem o log em arquivo: a pasta do usuário não é conhecida");
        return;
    }
    if (!file_make_dirs(arena, dir, &error)) {
        LOG_WARN("sem o log em arquivo em %.*s: %.*s", (int) dir.len, (const char *) dir.data,
                 (int) error.len, (const char *) error.data);
        return;
    }
    Platform_Log *log = &platform_log;
    log->path = str8_path_join(arena, dir, S8("mentoria.log"));
    log->old = str8_copy(
        arena, str8_fmt(arena, "%.*s.1", (int) log->path.len, (const char *) log->path.data));
    FileInfo info = {0};
    if (file_info(arena, log->path, &info, &error) && info.kind == FILE_KIND_REGULAR &&
        info.size >= PLATFORM_LOG_MAX_BYTES && !file_rename(arena, log->path, log->old, &error)) {
        LOG_WARN("log em arquivo: a rotação de %.*s falhou: %.*s", (int) log->path.len,
                 (const char *) log->path.data, (int) error.len, (const char *) error.data);
    }
    if (!file_info(arena, log->path, &info, &error)) {
        info = (FileInfo) {0};
    }
    log->lock = log->lock != nullptr ? log->lock : SDL_CreateMutex();
    if (log->lock == nullptr) {
        LOG_WARN("sem o log em arquivo: %s", SDL_GetError());
        return;
    }
    log->arena = log->arena != nullptr ? log->arena : arena_create(KB(4));
    log->size = info.kind == FILE_KIND_REGULAR ? info.size : 0;
    log->on = true;
    // A linha de abertura cria o arquivo; se ela não grava, o motivo já foi para o stderr.
    static const char header[] = "---- " PLATFORM_APP_NAME " " APP_VERSION " abriu\n";
    platform_log_write(log, LOG_LEVEL_INFO, header, sizeof header - 1u);
    if (log->on) {
        log_set_sink(platform_log_write, log);
    }
}

// Para de gravar (o destino continua registrado e não grava mais).
static void platform_log_close(void)
{
    if (platform_log.lock == nullptr) {
        return;
    }
    SDL_LockMutex(platform_log.lock);
    platform_log.on = false;
    arena_destroy(platform_log.arena); // ninguém mais escreve: `on` desligou com a trava
    platform_log.arena = nullptr;
    SDL_UnlockMutex(platform_log.lock);
}

// ---- main ----------------------------------------------------------------------------------

// No Windows não há terminal visível: o erro fatal do app com janela também aparece numa caixa
// de diálogo. O --importar não instala o gancho: roda sem janela (agentes, scripts), e uma caixa
// modal prenderia o processo até alguém clicar; o erro vai só para stderr.
static void platform_fatal_hook(const char *message)
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, PLATFORM_APP_NAME, message, nullptr);
}

// ---- Abertura ------------------------------------------------------------------------------
// docs/arquitetura.md, "Abertura": antes da janela do app, uma janela sem moldura com a marca e a
// barra do carregamento real. O app nasce sem banco (as fontes bastam para desenhar a abertura); o
// banco abre (e migra) numa thread que começa antes de a abertura aparecer; depois, nesta thread, o
// app recebe o banco (as preferências e o edital) e a janela do app nasce oculta e desenha o
// primeiro quadro (o Cronograma da semana); por fim, cada tela se prepara (app_prepare). A barra é
// o que já foi feito, de verdade: o banco vale 40% (repartidos entre abrir e conferir o arquivo e
// cada migração pendente), as preferências e o edital 10%, a janela e o primeiro quadro 20%, as
// telas 30%; ela só corre até esse valor, nunca à frente. A abertura fica o que o carregamento
// precisar, e aparece subindo a opacidade (onde o sistema deixa; no resto, só o conteúdo aparece
// aos poucos).

// O tempo mínimo da abertura: nenhum, ela fica só o que o carregamento precisar (500000000ull a
// seguraria pelo menos 0,5 s).
#define PLATFORM_SPLASH_MIN_NS   0ull
#define PLATFORM_SPLASH_FADE_NS  250000000ull // e a janela aparece em 250 ms
#define PLATFORM_SPLASH_FRAME_NS 16000000ull // sem vsync (vídeo offscreen), ~60 quadros por segundo
// O trabalho do carregamento entre dois quadros da abertura: as etapas curtas (o edital, cada tela)
// vão juntas no mesmo quadro até este tanto, sem esperar um quadro cada uma; uma longa segue
// sozinha e a abertura continua animando.
#define PLATFORM_SPLASH_WORK_NS 12000000ull

// A abertura do banco, na thread dela: só lê o que recebe e escreve o resultado; a principal espera
// `done` antes de ler qualquer campo (a arena é só dela até lá).
typedef struct Platform_DbJob {
    Arena *arena;
    Str8 option_path;
    Str8 path;
    Str8 error;
    Db *db;
    SDL_AtomicInt progress; // milésimos das etapas do banco já feitas (Db_OpenProgress)
    SDL_AtomicInt done;
} Platform_DbJob;

static void platform_db_progress(void *user, u32 done, u32 total)
{
    Platform_DbJob *job = user;
    SDL_SetAtomicInt(&job->progress, total > 0 ? (int) (1000u * MIN(done, total) / total) : 1000);
}

// O banco até este tamanho é lido inteiro, em sequência, numa thread à parte logo que abre
// (platform_db_preload), enquanto a abertura prepara as telas (app_prepare) página a página. Com o
// cache do sistema frio (o computador recém-ligado), essas leituras soltas esperavam o disco a cada
// página; com a leitura em sequência ao lado, a abertura do banco de volume grande (330 MB) caiu de
// 0,88–1,01 s para 0,64–0,76 s, e a primeira visita a uma tela depois dela já acha o banco no cache
// (a aba Questões levava 895 ms no primeiro quadro, frio, e 43 ms quente). Quente, a leitura custa
// ~40 ms de CPU na thread dela, que a abertura não espera. Acima do limite, ler a cada abertura
// custaria segundos de disco e tiraria do cache o que os outros programas usam.
#define PLATFORM_DB_PRELOAD_MAX MB(512)

// O pedido da thread da leitura, na arena dela (a thread apaga a arena no fim).
typedef struct Platform_Preload {
    Arena *arena;
    Str8 path;
} Platform_Preload;

static int SDLCALL platform_db_preload(void *data)
{
    Platform_Preload *job = data;
    (void) SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    FileInfo info = {};
    Str8 ignored = {};
    if (file_info(job->arena, job->path, &info, &ignored) && info.kind == FILE_KIND_REGULAR &&
        info.size <= PLATFORM_DB_PRELOAD_MAX) {
        file_preload(job->arena, job->path);
    }
    scratch_release_thread();
    arena_destroy(job->arena);
    return 0;
}

// Começa a leitura do banco em `path` numa thread solta (sem ninguém esperar por ela); sem a
// thread, nada acontece: é só um adianto.
static void platform_db_preload_start(Str8 path)
{
    if (path.len == 0) {
        return;
    }
    Arena *arena = arena_create(KB(16));
    Platform_Preload *job = PUSH_STRUCT(arena, Platform_Preload);
    job->arena = arena;
    job->path = str8_copy(arena, path);
    SDL_Thread *thread = SDL_CreateThread(platform_db_preload, "leitura do banco", job);
    if (thread == nullptr) {
        arena_destroy(arena);
        return;
    }
    SDL_DetachThread(thread);
}

static int SDLCALL platform_db_job(void *data)
{
    Platform_DbJob *job = data;
    job->db = platform_db_open(job->arena, job->option_path, DB_ROLE_APP, &job->path, &job->error,
                               platform_db_progress, job);
    if (job->db != nullptr) {
        platform_db_preload_start(job->path);
    }
    SDL_SetAtomicInt(&job->progress, 1000);
    scratch_release_thread();
    SDL_SetAtomicInt(&job->done, 1);
    return 0;
}

#include "platform/sdl3/platform_atualizar.c"

typedef struct Platform_Splash {
    SDL_Window *window;
    Present present;   // pelo mesmo caminho da janela do app (sem GPU, se der)
    i32 width, height; // pixels
    bool opacity;      // o sistema aceita mudar a opacidade da janela
    u64 start_ns;      // a primeira apresentação
    u64 last_ns;       // o quadro anterior (a barra anda pelo tempo)
    f32 shown;         // o que a barra mostra (anda até o alvo)
} Platform_Splash;

// A janela da abertura, oculta, do tamanho de APP_SPLASH_* em unidades do sistema. false se o SDL
// não a dá (o app segue sem abertura).
static bool platform_splash_open(Platform_Splash *s)
{
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    f32 units = platform_sane_scale(SDL_GetDisplayContentScale(display));
    SDL_WindowFlags flags =
        SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    s->window =
        SDL_CreateWindow(PLATFORM_APP_NAME, platform_units_to_window(APP_SPLASH_WIDTH, units),
                         platform_units_to_window(APP_SPLASH_HEIGHT, units), flags);
    if (s->window == nullptr) {
        LOG_WARN("sem a janela da abertura: %s", SDL_GetError());
        return false;
    }
    platform_window_set_icon(s->window);
    (void) SDL_SetWindowPosition(s->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    if (!SDL_GetWindowSizeInPixels(s->window, &s->width, &s->height) || s->width <= 0 ||
        s->height <= 0 || !present_open(&s->present, s->window, true, true)) {
        LOG_WARN("sem a abertura: %s", SDL_GetError());
        return false;
    }
    s->opacity = SDL_SetWindowOpacity(s->window, 0.0f);
    if (!SDL_ShowWindow(s->window)) {
        LOG_WARN("sem a abertura: %s", SDL_GetError());
        return false;
    }
    return true;
}

static void platform_splash_close(Platform_Splash *s)
{
    present_close(&s->present);
    if (s->window != nullptr) {
        SDL_DestroyWindow(s->window);
    }
    *s = (Platform_Splash) {0};
}

// Um quadro da abertura: a barra anda até `target` (o que já foi feito), a janela sobe a
// opacidade, e o app desenha a cena.
static void platform_splash_frame(Platform_Splash *s, App *app, f32 target, Str8 status)
{
    u64 now = SDL_GetTicksNS();
    if (s->start_ns == 0) {
        s->start_ns = now;
    }
    // A barra corre para o alvo e nunca volta: a parte do caminho anda pelo tempo do quadro (35% a
    // 60 Hz), não pela conta dos quadros (numa apresentação lenta, ela se arrastava).
    f32 dt = s->last_ns != 0 ? (f32) (now - s->last_ns) / 1e6f : 16.7f; // ms
    s->last_ns = now;
    f32 k = dt / (dt + 31.0f);
    s->shown = MAX(s->shown, s->shown + (target - s->shown) * k);
    if (target - s->shown < 0.002f) {
        s->shown = target;
    }
    if (s->opacity) {
        f32 t = MIN(1.0f, (f32) (now - s->start_ns) / (f32) PLATFORM_SPLASH_FADE_NS);
        (void) SDL_SetWindowOpacity(s->window, t * (2.0f - t)); // desacelera no fim
    }
    // A cena muda a cada quadro e é pintada inteira, por fora do canvas (que fica sem saber nada).
    R_Canvas *canvas = nullptr;
    Bitmap bitmap = present_begin(&s->present, s->width, s->height, &canvas);
    if (bitmap.pixels != nullptr) {
        App_SplashInput input = {
            .display_scale = (f32) bitmap.width / APP_SPLASH_WIDTH,
            .time_us = now / 1000,
            .start_us = s->start_ns / 1000,
            .progress = s->shown,
            .status = status,
        };
        app_splash_frame(app, &input, bitmap);
        *canvas = (R_Canvas) {0};
    }
    present_end(&s->present, bitmap, bitmap.pixels != nullptr,
                (RectI) {0, 0, bitmap.width, bitmap.height});
    // Sem vsync, o laço não pode girar solto.
    u64 spent = SDL_GetTicksNS() - now;
    if (spent < PLATFORM_SPLASH_FRAME_NS) {
        SDL_DelayNS(PLATFORM_SPLASH_FRAME_NS - spent);
    }
}

// A janela do app, oculta, com o primeiro quadro desenhado (o que ela mostra ao aparecer).
static void platform_main_window_prepare(Platform_State *p, const Platform_Options *options)
{
    platform_pool_create(&p->pool);
    platform_window_create(p);
    p->frame_period_ns = platform_frame_period_ns(p->window);
    if (!present_open(&p->present, p->window, true, false)) {
        base_fatal("falha ao preparar a apresentação da janela: %s", SDL_GetError());
    }
    platform_cursors_create(p);
    platform_overlay_open(p);
    p->event_arena = arena_create(0);
    p->net = net_create(platform_wake, nullptr);
    if (options->has_screen) {
        app_set_screen(p->app, options->screen);
    }
    if (options->has_theme) {
        app_set_theme(p->app, options->theme);
    }
    platform_frame(p);
}

// A abertura inteira: as etapas do carregamento entre os quadros dela (o banco, o edital, a janela
// com o primeiro quadro e a preparação de cada tela, app_prepare). Devolve false se o dono a fechou
// antes do fim (Alt+F4, o fim da sessão): o app não chega a abrir.
static bool platform_startup(Platform_State *p, const Platform_Options *options,
                             Platform_DbJob *job, SDL_Thread **thread, Platform_Update *up)
{
    Platform_Splash splash = {0};
    bool has_splash = platform_splash_open(&splash);
    if (!has_splash) {
        platform_splash_close(&splash);
    }
    // 0: o banco; 1: as preferências e o edital; 2: a janela do app e o primeiro quadro; 3: as
    // telas (app_prepare, `step`); 4: pronto. Entre dois quadros, as etapas que couberem em
    // PLATFORM_SPLASH_WORK_NS.
    u32 stage = 0;
    u32 step = 0;
    u32 steps = app_prepare_steps();
    bool quit = false;
    bool handed_over = false; // a versão nova abriu: este processo sai sem a janela dele
    bool splash_hidden = false;
    while (true) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            quit = quit || event.type == SDL_EVENT_QUIT ||
                   event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        }
        u64 work_end = SDL_GetTicksNS() + PLATFORM_SPLASH_WORK_NS;
        do {
            if (stage == 0 && SDL_GetAtomicInt(&job->done) != 0) {
                if (*thread != nullptr) {
                    SDL_WaitThread(*thread, nullptr);
                    *thread = nullptr;
                }
                stage = 1;
            } else if (stage == 1 && !quit) {
                // A atualização automática, com o banco aberto e antes do edital: enquanto ela
                // trabalha, a abertura espera (platform_atualizar.c).
                Upd_Step update = platform_update_step(up, job);
                if (update == UPD_WAIT) {
                    break;
                }
                if (update == UPD_EXIT) {
                    handed_over = true;
                    quit = true;
                    break;
                }
                if (update == UPD_REOPEN_DB) {
                    // A versão nova não abriu e foi desfeita: o banco (fechado para ela) abre de
                    // novo, nesta versão.
                    *job = (Platform_DbJob) {.arena = job->arena, .option_path = job->option_path};
                    *thread = SDL_CreateThread(platform_db_job, "banco", job);
                    if (*thread == nullptr) {
                        (void) platform_db_job(job);
                    }
                    stage = 0;
                    break;
                }
                if (job->db == nullptr) {
                    LOG_WARN("o app abre sem banco: %.*s", (int) job->error.len,
                             (const char *) job->error.data);
                }
                app_attach_db(p->app, job->db, job->error);
                Str8 pending = platform_update_pending(up);
                if (pending.len > 0) {
                    app_update_pending(p->app, pending); // a versão que segue baixando
                }
                if (job->db != nullptr) {
                    platform_watch_start(p, job->arena, job->path);
                    p->db_path = job->path;
                }
                stage = 2;
            } else if (stage == 2 && !quit) {
                platform_main_window_prepare(p, options);
                stage = job->db != nullptr ? 3 : 4; // sem banco, nada a preparar
            } else if (stage == 3 && !quit) {
                app_prepare(p->app, step++);
                stage = step < steps ? 3 : 4;
            }
        } while (stage >= 1 && stage <= 3 && !quit && SDL_GetTicksNS() < work_end);
        // O feito, de verdade: o banco (as etapas dele), as preferências e o edital, a janela e o
        // primeiro quadro, as telas.
        f32 database = (f32) SDL_GetAtomicInt(&job->progress) / 1000.0f;
        f32 screens = stage >= 4 ? 1.0f : (stage == 3 ? (f32) step / (f32) steps : 0.0f);
        // A atualização automática, entre o banco e o edital, anda dentro da parte do edital.
        f32 update = stage == 1 ? 0.10f * platform_update_fraction(up) : 0.0f;
        f32 done = 0.40f * (stage == 0 ? database : 1.0f) + (stage >= 2 ? 0.10f : update) +
                   (stage >= 3 ? 0.20f : 0.0f) + 0.30f * screens;
        Str8 label = app_splash_label(stage, step, stage < 2 || job->db != nullptr);
        Str8 update_label = platform_update_label(up);
        if (update_label.len > 0) {
            label = update_label;
        }
        if (stage == 4 && PLATFORM_SPLASH_MIN_NS == 0) {
            splash.shown = 1.0f; // sem tempo mínimo, a barra não segura a abertura: este quadro a
                                 // mostra cheia
        }
        // A versão nova abrindo: a janela dela é que aparece, e esta espera sem a sua.
        bool hide = platform_update_handing_over(up);
        if (has_splash && hide != splash_hidden) {
            (void) (hide ? SDL_HideWindow(splash.window) : SDL_ShowWindow(splash.window));
            splash_hidden = hide;
        }
        if (has_splash && !splash_hidden) {
            platform_splash_frame(&splash, p->app, done, label);
        } else if (stage <= 1) {
            SDL_DelayNS(PLATFORM_SPLASH_FRAME_NS);
        }
        // Pronto quando tudo carregou, a barra chegou ao fim e a abertura ficou o mínimo (se
        // houver; o instante, não a diferença: com o mínimo em 0, "diferença >= 0" é sempre
        // verdade, e o GCC avisa).
        bool shown = !has_splash || (splash.shown >= 1.0f &&
                                     SDL_GetTicksNS() >= splash.start_ns + PLATFORM_SPLASH_MIN_NS);
        if (quit || (stage == 4 && shown)) {
            break;
        }
    }
    if (quit && !handed_over) {
        platform_update_closed(up); // a nova, fechada na abertura: a antiga não desfaz
    }
    if (quit && stage == 0 && *thread != nullptr) {
        // A abertura some já (ficava parada na tela depois do Alt+F4); o banco termina de abrir,
        // sem pressa, para fechar inteiro.
        if (has_splash) {
            (void) SDL_HideWindow(splash.window);
        }
        SDL_WaitThread(*thread, nullptr);
        *thread = nullptr;
    }
    // O tutorial da primeira abertura, por cima do primeiro quadro (ele entra esmaecendo). Os
    // quadros contados (--frames: o check, o volume) não o abrem.
    if (!quit && !p->quit && options->frame_limit == 0 && !app_tutorial_seen(p->app)) {
        (void) app_tutorial_start(p->app, APP_TOUR_INICIO, 0);
    }
    if (!quit && !p->quit) {
        if (!SDL_ShowWindow(p->window)) {
            base_fatal("falha ao mostrar a janela: %s", SDL_GetError());
        }
        // O quadro pintado com a janela oculta vai agora (no Wayland, nenhum buffer pode ir antes).
        present_expose(&p->present);
        present_end(&p->present, (Bitmap) {0}, false, (RectI) {0});
        platform_update_shown(up); // esta é a versão nova? A antiga pode sair
        app_update_report(p->app, up->confirm ? up->previous_text : (Str8) {0}, up->failed_version);
        if (up->protected_install) {
#ifdef SDL_PLATFORM_WINDOWS
            bool installer = true; // o instalador põe na pasta do usuário
#else
            bool installer = false; // instalada como root: de novo, só para o usuário
#endif
            app_update_protected(p->app, up->install, up->suggestion, installer);
        }
    }
    platform_splash_close(&splash);
    app_splash_end(p->app);
#ifdef __GLIBC__
    // O que a abertura soltou (a abertura, o rascunho da thread do banco) fica residente no malloc,
    // que só devolve o topo de cada região: volta ao sistema agora, de uma vez.
    malloc_trim(0);
#endif
    return !quit;
}

// O app com janela, até o usuário sair (ou até --frames). Devolve o código de saída.
static int platform_run_app(Arena *arena, const Platform_Options *options, u64 start)
{
    platform_log_open(arena); // antes de qualquer thread e de qualquer aviso da abertura
    base_set_fatal_hook(platform_fatal_hook);
    // O padrão do SDL impede o protetor de tela (e o bloqueio da sessão) enquanto a janela
    // existir, o que serve a jogos, não a um app que fica aberto horas.
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    present_hints(); // a superfície de janela do sistema, sem GPU por baixo (platform_present.c)
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        base_fatal("falha ao iniciar o vídeo: %s", SDL_GetError());
    }

    Platform_State platform = {
        .cursor = UI_CURSOR_DEFAULT,
        .local = {.year = 1970, .month = 1, .day = 1, .weekday = 4}, // até a 1ª leitura
        .frame_limit = options->frame_limit,
    };
    Platform_State *p = &platform;
    // O app nasce sem banco: as fontes bastam para a abertura. O banco abre (e migra) numa thread;
    // sem thread, aqui mesmo. Sem banco, o app abre mesmo assim e mostra o motivo.
    p->app = app_create(&(App_Config) {.updates = true});
    if (p->app == nullptr) {
        base_fatal("falha ao iniciar o aplicativo (o motivo está no log)");
    }
    Platform_DbJob job = {.arena = arena, .option_path = options->db_path};
    SDL_Thread *thread = SDL_CreateThread(platform_db_job, "banco", &job);
    if (thread == nullptr) {
        LOG_WARN("o banco abre sem thread: %s", SDL_GetError());
        (void) platform_db_job(&job);
    }
#ifdef SDL_PLATFORM_WINDOWS
    // Instalado pelo instalador: a versão em Aplicativos instalados acompanha a que abriu (a
    // atualização automática troca os arquivos sem ele).
    platform_win32_install_refresh(arena, process_program_dir(arena), S8(APP_VERSION));
#endif
    Platform_Update update = {0};
    platform_update_init(&update, platform_log_dir(arena), options->handover_path,
                         options->frame_limit > 0, options->argc, options->argv);
    bool opened = platform_startup(p, options, &job, &thread, &update);
    if (!opened) {
        platform_update_end(&update);
        // Fechada na abertura: o app não chegou a abrir.
        platform_watch_stop(p);
        app_destroy(p->app);
        db_close(job.db);
        if (p->window != nullptr) {
            platform_cursors_destroy(p);
            platform_overlay_close(p);
            present_close(&p->present);
            SDL_DestroyWindow(p->window);
            net_destroy(p->net);
            arena_destroy(p->event_arena);
            platform_pool_destroy(&p->pool);
        }
        return 0;
    }
    Db *db = job.db;
    const char *video = SDL_GetCurrentVideoDriver();
    LOG_INFO("primeiro quadro em %.1f ms (vídeo %s, %s)",
             platform_elapsed_ms(start, SDL_GetPerformanceCounter()),
             video != nullptr ? video : "?", present_name(&p->present));

    if (!SDL_AddEventWatch(platform_event_watch, p)) {
        LOG_WARN("sem redesenho durante o redimensionamento: %s", SDL_GetError());
    }
    p->update = &update; // um download que passou do prazo da abertura segue com o app aberto
    platform_run(p);
    SDL_RemoveEventWatch(platform_event_watch, p);

    // A janela some na hora, e o app grava o que tem em curso (um simulado aberto) e fecha o banco
    // antes de a rede parar: o que a saída ainda fizer não fica numa janela congelada nem põe a
    // gravação em risco. A rede cancela o que estiver em andamento; um seletor de arquivo ainda
    // aberto fica sem resposta.
    (void) SDL_HideWindow(p->window);
    if (p->text_input) {
        (void) SDL_StopTextInput(p->window);
    }
    platform_watch_stop(p);
    app_destroy(p->app); // pode gravar no banco (o que está em curso)
    db_close(db);
    net_destroy(p->net);
    p->update = nullptr;
    platform_update_end(&update); // o download em segundo plano que não terminou é cancelado
    if (platform_dialog.lock != nullptr) {
        SDL_LockMutex(platform_dialog.lock);
        platform_dialog.closed = true;
        bool idle = platform_dialog.id == 0;
        SDL_UnlockMutex(platform_dialog.lock);
        if (idle) { // sem seletor aberto, nenhum callback pode chegar
            arena_destroy(platform_dialog.arena);
            SDL_DestroyMutex(platform_dialog.lock);
            platform_dialog = (Platform_Dialog) {0};
        }
    }
    arena_destroy(p->event_arena);
    platform_pool_destroy(&p->pool);
    platform_cursors_destroy(p);
    platform_overlay_close(p);
    present_close(&p->present);
    SDL_DestroyWindow(p->window);
    return 0;
}

int main(int argc, char *argv[])
{
    u64 start = SDL_GetPerformanceCounter();
#ifdef SDL_PLATFORM_WINDOWS
    platform_win32_startup(false);
#endif
    char mismatch[512];
    if (!mentoria_dados_abi_check(mismatch, sizeof mismatch) ||
        !mentoria_interface_abi_check(mismatch, sizeof mismatch)) {
#ifdef SDL_PLATFORM_WINDOWS
        // A caixa só para quem ia abrir a janela: o --importar roda num agente ou num script, que
        // lê o stderr, e uma caixa modal o prenderia até alguém clicar (como platform_fatal_hook);
        // ele escreve no console de quem o lançou. Os argumentos ainda não foram lidos (o leitor
        // usa as bibliotecas recusadas).
        bool window = true;
        for (int i = 1; i < argc; i++) {
            window = window && strcmp(argv[i], "--importar") != 0;
        }
        if (!window) {
            platform_win32_attach_console();
        }
        fprintf(stderr, PLATFORM_EXE ": %s\n", mismatch);
        if (window) {
            (void) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, PLATFORM_APP_NAME, mismatch,
                                            nullptr);
        }
#else
        fprintf(stderr, PLATFORM_EXE ": %s\n", mismatch);
#endif
        return 1;
    }

    Platform_Options options = {.argc = argc, .argv = argv};
    if (!platform_parse_args(argc, argv, &options)) {
        return 2;
    }

    SDL_SetAppMetadata(PLATFORM_APP_NAME, APP_VERSION, PLATFORM_DESKTOP_ID);
    Arena *arena = arena_create(0); // banco, caminhos e mensagens: vive até o fim
    int status = options.import_path.len > 0 ? platform_import(arena, &options)
                                             : platform_run_app(arena, &options, start);
    platform_log_close(); // os caminhos dele moram em `arena`
    arena_destroy(arena);
    SDL_Quit();
    scratch_release_thread();
    return status;
}
