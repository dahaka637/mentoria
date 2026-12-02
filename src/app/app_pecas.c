// app_pecas.c — as peças sem moldura que as telas compartilham (docs/design-visual.md, "Princípios"
// e "Peças sem moldura"): a seção é título + espaço + divisória de 1 dp, a lista é de linhas
// separadas por divisória com hover por fundo sutil, e o tom de uma resposta (certa, errada,
// explicação) é cor de texto e marcador, fundo só a 9%.
//
// Nada aqui tem borda em volta nem fundo permanente: superfície com fundo é só sobreposição, o
// objeto navegável da lista fechada do PRINCIPIOS e o campo de entrada. Tudo em dp, só com tokens.

// ---- Divisória -----------------------------------------------------------------------------

// Divisória de 1 dp no fluxo, na largura do pai (pai em coluna): o token `divider`.
static void app_divider(App *app) { app_rule(app, app->theme->divider); }

// A mesma divisória, posicionada no espaço interno do pai (x, y e largura em dp).
static void app_divider_at(App *app, f32 x, f32 y, f32 width)
{
    app_rect(app, x, y, width, 1.0f, app->theme->divider, 0.0f);
}

// ---- Seção ---------------------------------------------------------------------------------

// Cabeçalho de seção na largura `width`: o título em Literata à esquerda, a contagem (`meta`,
// vazia = nenhuma) em texto discreto à direita, e a divisória embaixo. Altura APP_SECTION_HEAD;
// o espaço acima da seção (APP_SPACE_6 a APP_SPACE_7) é de quem chama. Sem ícone, sem caixa.
static void app_section_header(App *app, f32 width, Str8 title, Str8 meta)
{
    const App_TextStyles *text = &app->text;
    UI_Style box = {.width = ui_fixed(width), .height = ui_fixed(APP_SECTION_HEAD)};
    UI_NODE(app->ui, 0, 0, &box)
    {
        f32 baseline = APP_SECTION_HEAD - 14.0f;
        f32 meta_width = meta.len > 0 ? app_measure(&text->section_meta, meta) : 0.0f;
        app_text_box(app, title, &text->section, 0.0f, baseline,
                     width - (meta_width > 0.0f ? meta_width + APP_SPACE_4 : 0.0f), UI_ALIGN_START);
        if (meta_width > 0.0f) {
            app_text_box(app, meta, &text->section_meta, width - meta_width - 1.0f, baseline,
                         meta_width + 1.0f, UI_ALIGN_END);
        }
        app_divider_at(app, 0.0f, APP_SECTION_HEAD - 1.0f, width);
    }
}

// ---- Linha de lista ------------------------------------------------------------------------

// O véu de uma linha de lista ou de um controle sem moldura, o mesmo em todas as telas: nenhum em
// repouso, `overlay` a APP_ALPHA_HOVER no hover e a APP_ALPHA_PRESSED pressionado com o ponteiro
// em cima (sem borda, sem elevação). Anima pelo `id` (pressionar é instantâneo). Use em
// `UI_Style.background` ou num app_rect.
static Color app_veil(App *app, UI_Id id, bool hovered, bool pressed)
{
    pressed = pressed && hovered;
    f32 veil = pressed ? APP_ALPHA_PRESSED : hovered ? APP_ALPHA_HOVER : 0.0f;
    return ui_anim_color(app->ui, id, APP_PROP_BACKGROUND, app_alpha(app->theme->overlay, veil),
                         pressed ? ui_motion(0) : app_hover_motion(hovered));
}

// O mesmo pelo sinal do nó.
static Color app_row_veil(App *app, UI_Id id, UI_Signal signal)
{
    return app_veil(app, id, signal.hovered, signal.pressed);
}

// A divisória de baixo de uma linha de `height` dp e `width` dp, dentro do nó dela. A última linha
// de uma lista não leva (a seção seguinte já abre com espaço).
static void app_row_rule(App *app, f32 width, f32 height)
{
    app_divider_at(app, 0.0f, height - 1.0f, width);
}

// ---- Tons de uma resposta ---------------------------------------------------------------

typedef enum : u8 {
    APP_TONE_CORRECT, // alternativa certa (accent)
    APP_TONE_WRONG,   // alternativa marcada errada (danger)
    APP_TONE_EXPLAIN, // o porquê das erradas (warn)
    APP_TONE_INFO,    // informação, dias futuros (info)
} App_Tone;

// Cores de um estado: `text` (e o marcador) com contraste de texto sobre o fundo da página, `fill`
// o fundo suave (a cor a 9%, claro 7,5%, translúcido: vale sobre o fundo e sobre o hover). O
// sinal nunca é só a cor: quem usa escreve o estado ou põe o marcador.
typedef struct App_ToneStyle {
    Color text;
    Color fill;
} App_ToneStyle;

static App_ToneStyle app_tone_style(const App_Theme *theme, App_Tone tone)
{
    Color color = theme->info;
    switch (tone) {
    case APP_TONE_CORRECT:
        color = theme->accent;
        break;
    case APP_TONE_WRONG:
        color = theme->danger;
        break;
    case APP_TONE_EXPLAIN:
        color = theme->warn;
        break;
    case APP_TONE_INFO:
        break;
    }
    return (App_ToneStyle) {.text = color, .fill = app_alpha(color, theme->dark ? 0.09f : 0.075f)};
}

// ---- A cor de um acerto ---------------------------------------------------------------------

// A cor de um acerto de `percent`: `good` na meta ou acima, âmbar até 10 pontos abaixo, vermelho
// mais. A meta é a da matéria (meta.acerto, a personalização); sem ela (0), os limites de sempre,
// 70% e 50%.
static Color app_accuracy_color(const App_Theme *theme, u32 percent, u32 goal, Color good)
{
    u32 high = goal > 0 ? goal : 70u;
    u32 low = goal > 0 ? (goal > 10u ? goal - 10u : 0u) : 50u;
    return percent >= high ? good : percent >= low ? theme->warn : theme->danger;
}

// ---- Moldura, ladrilho de ícone e barra (o Cronograma e as Notas) -------------------------------

// Um retângulo com fundo e borda de 1 dp em (x, y) no pai (nó absoluto, sem id).
static void app_outline_rect(App *app, f32 x, f32 y, f32 width, f32 height, Color fill,
                             Color border, f32 radius)
{
    UI_Style box = app_place(x, y, width, height);
    box.background = fill;
    box.radius = ui_corners_all(radius);
    if (color_a(border) > 0) {
        box.border_color = border;
        box.border_width = 1.0f;
    }
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box) {}
}

// O ladrilho de um ícone tingido pela cor `color`: fundo a 14%, borda a 32%, o ícone na cor.
static void app_icon_tile(App *app, App_Icon icon, f32 x, f32 y, f32 size, f32 icon_size,
                          Color color)
{
    const App_Theme *theme = app->theme;
    app_outline_rect(app, x, y, size, size, app_alpha(color, theme->dark ? 0.14f : 0.10f),
                     app_alpha(color, theme->dark ? 0.32f : 0.28f), size * 0.24f);
    app_icon(app, icon, icon_size, color, x + size * 0.5f, y + size * 0.5f);
}

// O cabeçalho de página com o ladrilho do ícone (Configurações e Evolução; o Cronograma tem o seu,
// nas mesmas medidas, com o progresso do dia): o ladrilho verde de 56 dp (44 no compacto), o título
// na base 28 (23) e o subtítulo na base 52 (43), numa caixa de 64 dp (52) da largura da coluna.
// Quem chama deixa 24 dp (18) até o conteúdo.
static void app_page_tile_header(App *app, App_Icon icon, Str8 title, Str8 subtitle)
{
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    f32 height = compact ? 52.0f : 64.0f;
    f32 tile = compact ? 44.0f : 56.0f;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        app_icon_tile(app, icon, 0.0f, (height - tile) * 0.5f, tile, compact ? 19.0f : 24.0f,
                      app->theme->text_muted); // estrutura: neutro
        f32 x = tile + (compact ? 14.0f : 18.0f);
        app_heading_box(app, 1, title, &app->text.page_title, x, compact ? 23.0f : 28.0f,
                        width - x);
        if (subtitle.len > 0) {
            app_text_box(app, subtitle, &app->text.page_subtitle, x, compact ? 43.0f : 52.0f,
                         width - x, UI_ALIGN_START);
        }
    }
}

// A barra de progresso (trilho e preenchimento, pontas redondas) em (x, y).
static void app_progress_bar(App *app, UI_Id id, f32 x, f32 y, f32 width, f32 height, f32 fraction,
                             Color color)
{
    const App_Theme *theme = app->theme;
    app_rect(app, x, y, width, height, theme->track, height * 0.5f);
    f32 shown = app_bar_value(app, id, fraction);
    if (shown > 0.0f) {
        app_rect(app, x, y, MIN(width, MAX(height, width * shown)), height, color, height * 0.5f);
    }
}

// A cor de nome `name` no tema, a paleta que os agentes usam nos arquivos (as observações da
// Evolução, os objetivos do Cronograma: brain/API/conteudo/plano.md): verde, sálvia, violeta,
// ambar, laranja, ciano e vermelho; false se não é uma delas (nem "neutro", que não tem tom).
static bool app_named_tone(const App_Theme *theme, Str8 name, Color *tone)
{
    static const char *const names[] = {"verde",   "azul",  "violeta", "ambar",
                                        "laranja", "ciano", "vermelho"};
    const Color tones[] = {
        app_tone_style(theme, APP_TONE_CORRECT).text,
        theme->subjects[1],
        theme->review,
        theme->warn,
        theme->subjects[4],
        theme->subjects[5],
        theme->danger,
    };
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        if (str8_equal(name, str8_cstr(names[i]))) {
            *tone = tones[i];
            return true;
        }
    }
    return false;
}
