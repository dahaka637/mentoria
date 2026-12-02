// platform_overlay_win32.h — a folha das notificações de fora no Windows (docs/arquitetura.md,
// "Notificações"): uma janela em camadas (WS_EX_LAYERED, UpdateLayeredWindow com o alfa por pixel)
// sempre por cima, que não rouba o foco nem aparece na barra de tarefas nem no Alt+Tab, no canto
// superior direito da área de trabalho do monitor da janela do app. Onde a folha é transparente, o
// clique passa para o que está atrás (o sistema faz isso nas janelas em camadas com alfa 0).
//
// Unidade separada (platform_overlay_win32.c, alvo windows do build.sh): <windows.h> não entra na
// principal (docs/convencoes.md). As mensagens da janela chegam pelo laço do SDL, que despacha as
// de toda a thread; o mouse sobre ela vira eventos do app e chama `wake`, que acorda o laço.
#ifndef PLATFORM_OVERLAY_WIN32_H
#define PLATFORM_OVERLAY_WIN32_H

#include "base/base.h"

#define OVERLAY_WIN_EVENTS 64u

typedef struct Overlay_Win Overlay_Win;

// O mouse sobre a folha desde a última leitura (px da folha).
typedef struct Overlay_WinInput {
    V2 mouse;
    bool inside;
    u32 buttons; // bits (1u << MouseButton)
    const InputEvent *events;
    u32 event_count;
} Overlay_WinInput;

// A folha da janela do app `app_hwnd` (o HWND do SDL), sem nada na tela até o primeiro
// overlay_win_show. nullptr se o sistema não a dá (o motivo no log): as notificações ficam dentro
// da janela.
[[nodiscard]] Overlay_Win *overlay_win_create(void *app_hwnd, void (*wake)(void *user), void *user);
void overlay_win_destroy(Overlay_Win *o);

// A escala (px por dp: o DPI do monitor da janela do app / 96) e a altura da área de trabalho
// dele (px, sem a barra de tarefas).
void overlay_win_metrics(const Overlay_Win *o, f32 *scale, i32 *work_height);

// Os pixels da folha de width × height px (ARGB pré-multiplicado, linhas seguidas) para o app
// pintar; valem até a próxima chamada. nullptr se o sistema não deu a memória.
[[nodiscard]] u32 *overlay_win_pixels(Overlay_Win *o, i32 width, i32 height);

// Mostra (ou atualiza) a folha com o que foi pintado nos pixels, no canto superior direito da área
// de trabalho. false se o sistema recusou (o motivo no log).
bool overlay_win_show(Overlay_Win *o);
void overlay_win_hide(Overlay_Win *o);

// O mouse desde a última leitura; os eventos valem até overlay_win_consume.
void overlay_win_input(const Overlay_Win *o, Overlay_WinInput *out);
void overlay_win_consume(Overlay_Win *o);

// O cursor sobre a folha: a mão (sobre um botão) ou a seta.
void overlay_win_cursor(Overlay_Win *o, bool hand);

// Traz a janela do app para a frente (restaurada, se minimizada): o clique na ação.
void overlay_win_activate(Overlay_Win *o);

#endif // PLATFORM_OVERLAY_WIN32_H
