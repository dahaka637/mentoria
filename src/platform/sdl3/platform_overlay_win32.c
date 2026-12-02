// platform_overlay_win32.c — platform_overlay_win32.h: a folha das notificações de fora no Windows,
// uma janela WS_POPUP em camadas (WS_EX_LAYERED | TOPMOST | TOOLWINDOW | NOACTIVATE), sem dono
// (uma janela com dono some quando ele é minimizado), pintada por UpdateLayeredWindow a partir de
// um DIB de 32 bits que o app pinta direto (o ARGB pré-multiplicado do r_end_transparent é o BGRA
// pré-multiplicado que o sistema quer, na ordem dos bytes do x86). O clique não a ativa
// (WM_MOUSEACTIVATE → MA_NOACTIVATE): o foco fica onde o usuário estava.
//
// Unidade de compilação separada (build.sh, alvo windows): <windows.h> não entra na principal.
// Só usa a base (log, tipos), que vem da libmentoria-dados.

// O Windows mínimo do programa (o 10: docs/arquitetura.md, "Compatibilidade"), antes do primeiro
// cabeçalho: as APIs dele (GetDpiForWindow) só são declaradas com ele, e o padrão do mingw-w64 muda
// (0x0A00 no do Arch, 0x0601 no do MSYS2).
#define _WIN32_WINNT 0x0A00

#include "platform/sdl3/platform_overlay_win32.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#define UNICODE // os IDC_* em UTF-16, como as funções W que a folha chama
#include <windows.h>
#include <windowsx.h> // GET_X_LPARAM, GET_Y_LPARAM

#include <stdlib.h>

struct Overlay_Win {
    HWND hwnd; // a folha
    HWND app;  // a janela do app
    HDC dc;    // de memória, com o DIB selecionado
    HBITMAP dib;
    HGDIOBJ old_bitmap; // o que o dc tinha antes do DIB
    u32 *bits;
    i32 width; // px do DIB
    i32 height;
    bool visible;
    bool tracking; // o WM_MOUSELEAVE pedido (TrackMouseEvent vale até ele chegar)
    bool hand;     // o cursor sobre a folha
    void (*wake)(void *user);
    void *user;
    V2 mouse; // px da folha
    bool inside;
    u32 buttons;
    InputEvent events[OVERLAY_WIN_EVENTS];
    u32 event_count;
};

static const wchar_t OVERLAY_WIN_CLASS[] = L"MentorIA.Notificacoes";

static void overlay_win_push(Overlay_Win *o, InputEvent event)
{
    event.position = o->mouse;
    if (o->event_count < OVERLAY_WIN_EVENTS) {
        o->events[o->event_count++] = event;
    }
    o->wake(o->user);
}

static LRESULT CALLBACK overlay_win_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NCCREATE) {
        const CREATESTRUCTW *create = (const CREATESTRUCTW *) lparam;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR) create->lpCreateParams);
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
    Overlay_Win *o = (Overlay_Win *) GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (o == nullptr) {
        return DefWindowProcW(hwnd, message, wparam, lparam);
    }
    switch (message) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, o->hand ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (!o->tracking) {
            TRACKMOUSEEVENT track = {
                .cbSize = sizeof track, .dwFlags = TME_LEAVE, .hwndTrack = hwnd};
            o->tracking = TrackMouseEvent(&track) != 0;
        }
        o->inside = true;
        o->mouse = v2((f32) GET_X_LPARAM(lparam), (f32) GET_Y_LPARAM(lparam));
        overlay_win_push(o, (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE});
        return 0;
    case WM_MOUSELEAVE:
        o->tracking = false;
        if (GetCapture() != hwnd) {
            o->inside = false;
            o->buttons = 0;
            overlay_win_push(o, (InputEvent) {.kind = INPUT_EVENT_MOUSE_LEAVE});
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP: {
        bool down = message == WM_LBUTTONDOWN;
        u32 bit = 1u << MOUSE_BUTTON_LEFT;
        o->buttons = down ? o->buttons | bit : o->buttons & ~bit;
        o->mouse = v2((f32) GET_X_LPARAM(lparam), (f32) GET_Y_LPARAM(lparam));
        // Segura o mouse entre o aperto e a soltura: soltar fora da folha também chega.
        if (down) {
            SetCapture(hwnd);
        } else if (GetCapture() == hwnd) {
            ReleaseCapture();
        }
        overlay_win_push(o,
                         (InputEvent) {.kind = down ? INPUT_EVENT_MOUSE_DOWN : INPUT_EVENT_MOUSE_UP,
                                       .button = MOUSE_BUTTON_LEFT});
        RECT client = {0};
        POINT at = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (!down && GetClientRect(hwnd, &client) && !PtInRect(&client, at)) {
            o->inside = false; // soltou fora: o WM_MOUSELEAVE não vem com o mouse seguro
            overlay_win_push(o, (InputEvent) {.kind = INPUT_EVENT_MOUSE_LEAVE});
        }
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (o->buttons != 0) {
            o->buttons = 0; // o sistema tirou o mouse no meio de um aperto: o clique não vale
            overlay_win_push(o, (InputEvent) {.kind = INPUT_EVENT_MOUSE_LEAVE});
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

Overlay_Win *overlay_win_create(void *app_hwnd, void (*wake)(void *user), void *user)
{
    if (app_hwnd == nullptr || wake == nullptr) {
        return nullptr;
    }
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW window_class = {
        .cbSize = sizeof window_class,
        .lpfnWndProc = overlay_win_proc,
        .hInstance = instance,
        .hCursor = LoadCursorW(nullptr, IDC_ARROW),
        .lpszClassName = OVERLAY_WIN_CLASS,
    };
    if (RegisterClassExW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        LOG_WARN("notificações de fora indisponíveis: RegisterClassExW (erro %lu)", GetLastError());
        return nullptr;
    }
    Overlay_Win *o = calloc(1, sizeof *o);
    if (o == nullptr) {
        return nullptr;
    }
    o->app = (HWND) app_hwnd;
    o->wake = wake;
    o->user = user;
    o->dc = CreateCompatibleDC(nullptr);
    o->hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                              OVERLAY_WIN_CLASS, L"MentorIA — notificações", WS_POPUP, 0, 0, 1, 1,
                              nullptr, nullptr, instance, o);
    if (o->hwnd == nullptr || o->dc == nullptr) {
        LOG_WARN("notificações de fora indisponíveis: CreateWindowExW (erro %lu)", GetLastError());
        overlay_win_destroy(o);
        return nullptr;
    }
    return o;
}

static void overlay_win_free_dib(Overlay_Win *o)
{
    if (o->dib != nullptr) {
        SelectObject(o->dc, o->old_bitmap);
        DeleteObject(o->dib);
    }
    o->dib = nullptr;
    o->bits = nullptr;
    o->width = 0;
    o->height = 0;
}

void overlay_win_destroy(Overlay_Win *o)
{
    if (o == nullptr) {
        return;
    }
    if (o->hwnd != nullptr) {
        SetWindowLongPtrW(o->hwnd, GWLP_USERDATA, 0);
        DestroyWindow(o->hwnd);
    }
    if (o->dc != nullptr) {
        overlay_win_free_dib(o);
        DeleteDC(o->dc);
    }
    free(o);
}

// A área de trabalho do monitor da janela do app (px da tela virtual).
static RECT overlay_win_work(const Overlay_Win *o)
{
    MONITORINFO info = {.cbSize = sizeof info};
    HMONITOR monitor = MonitorFromWindow(o->app, MONITOR_DEFAULTTOPRIMARY);
    if (monitor == nullptr || !GetMonitorInfoW(monitor, &info)) {
        return (RECT) {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    }
    return info.rcWork;
}

void overlay_win_metrics(const Overlay_Win *o, f32 *scale, i32 *work_height)
{
    UINT dpi = GetDpiForWindow(o->app);
    *scale = dpi > 0 ? (f32) dpi / (f32) USER_DEFAULT_SCREEN_DPI : 1.0f;
    RECT work = overlay_win_work(o);
    *work_height = (i32) (work.bottom - work.top);
}

u32 *overlay_win_pixels(Overlay_Win *o, i32 width, i32 height)
{
    if (width <= 0 || height <= 0) {
        return nullptr;
    }
    if (o->dib != nullptr && o->width == width && o->height == height) {
        return o->bits;
    }
    overlay_win_free_dib(o);
    // De cima para baixo (a altura negativa), 32 bits: as linhas seguidas, como o alvo do app.
    BITMAPINFO info = {.bmiHeader = {
                           .biSize = sizeof info.bmiHeader,
                           .biWidth = width,
                           .biHeight = -height,
                           .biPlanes = 1,
                           .biBitCount = 32,
                           .biCompression = BI_RGB,
                       }};
    void *bits = nullptr;
    HBITMAP dib = CreateDIBSection(o->dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib == nullptr || bits == nullptr) {
        LOG_WARN("folha das notificações: CreateDIBSection %d × %d (erro %lu)", width, height,
                 GetLastError());
        if (dib != nullptr) {
            DeleteObject(dib);
        }
        return nullptr;
    }
    o->dib = dib;
    o->old_bitmap = SelectObject(o->dc, dib);
    o->bits = bits;
    o->width = width;
    o->height = height;
    return o->bits;
}

bool overlay_win_show(Overlay_Win *o)
{
    if (o->dib == nullptr) {
        return false;
    }
    GdiFlush(); // o app pintou direto nos bits do DIB
    f32 scale = 1.0f;
    i32 work_height = 0;
    overlay_win_metrics(o, &scale, &work_height);
    RECT work = overlay_win_work(o);
    LONG margin = (LONG) (8.0f * scale + 0.5f);
    POINT position = {work.right - o->width - margin, work.top + margin};
    SIZE size = {o->width, o->height};
    POINT source = {0, 0};
    BLENDFUNCTION blend = {
        .BlendOp = AC_SRC_OVER, .SourceConstantAlpha = 255, .AlphaFormat = AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(o->hwnd, nullptr, &position, &size, o->dc, &source, 0, &blend,
                             ULW_ALPHA)) {
        LOG_WARN("folha das notificações: UpdateLayeredWindow (erro %lu)", GetLastError());
        return false;
    }
    if (!o->visible) {
        // Por cima de tudo, sem ativar: o foco fica onde o usuário estava.
        SetWindowPos(o->hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        o->visible = true;
    }
    return true;
}

void overlay_win_hide(Overlay_Win *o)
{
    if (o->visible) {
        ShowWindow(o->hwnd, SW_HIDE);
        o->visible = false;
    }
    if (GetCapture() == o->hwnd) {
        ReleaseCapture();
    }
    o->inside = false;
    o->buttons = 0;
    o->tracking = false;
    o->event_count = 0;
    overlay_win_free_dib(o); // a memória da folha só existe enquanto ela aparece
}

void overlay_win_input(const Overlay_Win *o, Overlay_WinInput *out)
{
    *out = (Overlay_WinInput) {
        .mouse = o->mouse,
        .inside = o->inside,
        .buttons = o->buttons,
        .events = o->events,
        .event_count = o->event_count,
    };
}

void overlay_win_consume(Overlay_Win *o) { o->event_count = 0; }

void overlay_win_cursor(Overlay_Win *o, bool hand)
{
    if (o->hand == hand) {
        return;
    }
    o->hand = hand;
    if (o->inside) {
        SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
    }
}

void overlay_win_activate(Overlay_Win *o)
{
    if (IsIconic(o->app)) {
        ShowWindow(o->app, SW_RESTORE);
    }
    // O processo acabou de receber o clique (na folha): o sistema deixa trazer a janela à frente.
    SetForegroundWindow(o->app);
}
