// app_selos.c — o estado "concluído" que as telas compartilham: as cores (o texto do selo) e a fase
// de concluir (o selo que entra). O Cronograma e o Edital usam as
// mesmas peças (docs/design-visual.md, "Selos e o estado concluído"), e o selo de estado de todas
// as telas (app_seal: Estudado, Concluído, Certa, Errada, Pendente...).
//
// Tudo é desenhado em coordenadas do pai (UI_NODE_ABSOLUTE, dp), como os outros componentes do
// app, e só com tokens do tema: nenhuma cor nasce aqui além das misturas do estado concluído. As
// funções de medida e de fase são puras (testadas sem UI).

enum : u32 {
    APP_SEAL_PROP_DONE = 300, // fase de concluir de um cartão (0 → 1 ao concluir; 1 → 0 ao reabrir)
};

// ---- Estado concluído: cores -------------------------------------------------------------------

// As cores do estado concluído (o feito sem fundo nem borda verdes): a linha fica como as outras, e
// o sinal é o selo, só texto e ícone no verde legível (`seal_text`); o hover dele, um véu de
// `overlay`.
typedef struct App_DoneColors {
    Color seal_hover; // véu do hover do selo interativo (o do Cronograma reabre o bloco)
    Color seal_text;  // texto e ícone do selo
} App_DoneColors;

static App_DoneColors app_done_colors(const App_Theme *theme)
{
    return (App_DoneColors) {
        .seal_hover = app_alpha(theme->overlay, APP_ALPHA_HOVER),
        .seal_text = theme->success_text,
    };
}

// ---- Estado concluído: a fase ------------------------------------------------------------------

// A fase de uma linha que conclui (docs/design-visual.md, "Concluir"): o progresso `t` vai de 0 a
// 1 em UI_DURATION_CONCLUDE ao concluir e de 1 a 0 em UI_DURATION_SHORT ao reabrir. Concluindo:
// "Concluir" some em 60 ms e o selo entra de 200 a 360 ms (só alfa); reabrindo, os dois trocam de
// lugar juntos. Sem fundo nem onda: o feito é o selo.
typedef struct App_DonePhase {
    f32 settled; // 0..1: o quanto o estado concluído já vale (a lombada, o ladrilho)
    f32 out;     // alfa do botão "Concluir"
    f32 seal;    // alfa do selo
} App_DonePhase;

// ---- Selo de estado ----------------------------------------------------------------------------

static constexpr f32 APP_SEAL_HEIGHT = 26.0f;

// A largura do selo com o rótulo `label`.
static f32 app_seal_width(const App *app, Str8 label)
{
    UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_META, 0);
    return 10.0f + 12.0f + 6.0f + app_measure(&style, label) + 11.0f;
}

// O selo de estado, o mesmo em todas as telas: uma pílula de 26 dp com o ícone (11) e o rótulo
// (Medium 12,5) em `ink`, a borda direita em `right` e centrada em `cy`. Com `tone` (alfa > 0), o
// fundo é o tom a 13% e a borda a 38% (Errada, Atrasado: o tom é o warn ou o danger, e `ink` a
// versão legível dele); com `tone` 0, o neutro, só o véu de `overlay` (Não estudado, Pendente). O
// feito (o tom é o `accent`: Estudado, Concluído, Certa) não tem pílula, só o ícone e a palavra (o
// verde discreto). Devolve a borda esquerda (a da caixa, a mesma nos três).
static f32 app_seal(App *app, Str8 label, App_IconId icon, Color ink, Color tone, f32 right, f32 cy)
{
    const App_Theme *theme = app->theme;
    bool neutral = color_a(tone) == 0;
    bool success = (tone & 0xFFFFFFu) == (theme->accent & 0xFFFFFFu) && !neutral;
    Color fill = success   ? 0
                 : neutral ? app_alpha(theme->overlay, theme->dark ? 0.05f : 0.045f)
                           : app_alpha(tone, 0.13f);
    Color border = neutral || success ? 0 : app_alpha(tone, 0.38f);
    UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_META, ink);
    f32 width = app_seal_width(app, label);
    f32 x = right - width;
    app_outline_rect(app, x, cy - APP_SEAL_HEIGHT * 0.5f, width, APP_SEAL_HEIGHT, fill, border,
                     APP_SEAL_HEIGHT * 0.5f);
    app_icon(app, app->icons[icon], 11.0f, ink, x + 10.0f + 6.0f, cy);
    app_text_fit(app, label, &style, x + 10.0f + 12.0f + 6.0f,
                 app_baseline_center(app, cy - APP_SEAL_HEIGHT * 0.5f, APP_SEAL_HEIGHT, &style));
    return x;
}

// A fase é uma função pura de (done, t).
static App_DonePhase app_done_phase(bool done, f32 t)
{
    if (!done) {
        return (App_DonePhase) {.settled = t, .out = 1.0f - t, .seal = t};
    }
    f32 ms = t * (f32) UI_DURATION_CONCLUDE;
    return (App_DonePhase) {
        .settled = t,
        .out = f32_clamp(1.0f - ms / 60.0f, 0.0f, 1.0f),
        .seal = f32_clamp((ms - 200.0f) / 160.0f, 0.0f, 1.0f),
    };
}

// A fase animada do cartão `id` (a mesma chave a cada quadro). Com "Reduzir movimento" a fase salta
// para o fim.
static App_DonePhase app_done_animate(App *app, UI_Id id, bool done)
{
    UI_Motion motion = {.duration_ms = done ? (u32) UI_DURATION_CONCLUDE : (u32) UI_DURATION_SHORT,
                        .curve = UI_CURVE_LINEAR};
    f32 t = ui_anim_f32(app->ui, id, APP_SEAL_PROP_DONE, done ? 1.0f : 0.0f, motion);
    return app_done_phase(done, t);
}
