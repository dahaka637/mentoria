// app_widgets.c — componentes compartilhados pela casca e pelas telas: cores derivadas, medidas
// de texto, primitivas posicionadas, cabeçalho de página, bloco de progresso, estado vazio,
// botões, dica, caixa de marcar, controle segmentado, interruptor, tecla, "voltar", campo de
// texto, popup (camada modal) e combobox com busca.
//
// Posicionamento: os componentes do design são medidos em dp a partir do canto de cada caixa
// (docs/design-visual.md). Uma caixa de tamanho fixo entra no fluxo da página (que empilha,
// rola, abre e fecha) e o conteúdo dela é posto com nós UI_NODE_ABSOLUTE nas coordenadas do
// design: textos pela linha de base, ícones pelo centro. Assim as medidas do documento valem
// literalmente, e o fluxo cuida só do que muda de tamanho.

// Propriedades animadas (UI_Id + propriedade = uma chave de ui_anim_*).
enum : u32 {
    APP_PROP_BACKGROUND = 1,
    APP_PROP_BORDER,
    APP_PROP_TEXT,
    APP_PROP_ICON,
    APP_PROP_X,
    APP_PROP_Y,
    APP_PROP_WIDTH,
    APP_PROP_ALPHA,
    APP_PROP_BAR,
    APP_PROP_FILL,
    APP_PROP_CHECK_SCALE,
    APP_PROP_CHECK_ALPHA,
    APP_PROP_REVEAL,
    APP_PROP_CONTENT,
    APP_PROP_TIP,
    APP_PROP_ENTER,
    APP_PROP_SHORTCUT,
    APP_PROP_MATERIA_BAR, // barras dos cartões e do bloco geral: "valor visto" → atual
    APP_PROP_RING,        // borda de foco ou de erro de um campo (opacidade)
    APP_PROP_RING_COLOR,  // e a cor dela
    APP_PROP_HOVER,       // hover, clique, giro e trabalho do botão do assistente (0 a 1)
    APP_PROP_PRESS,
    APP_PROP_SPIN,
    APP_PROP_BUSY,
    APP_PROP_CALL, // o botão do assistente chamando atenção (um pedido pronto espera o clique)
};

// ---- Cores ---------------------------------------------------------------------------------

// `color` com o alfa multiplicado por `alpha`.
static Color app_alpha(Color color, f32 alpha)
{
    return color_with_alpha(color, (f32) color_a(color) / 255.0f * alpha);
}

// O véu `veil` com opacidade `alpha` pintado sobre `base` (opaca): o resultado é opaco.
static Color app_over(Color base, Color veil, f32 alpha)
{
    return color_mix(base, veil | 0xFF000000u, alpha);
}

// Duração de uma troca de cor de hover: entra rápido, sai curto.
static UI_Motion app_hover_motion(bool on)
{
    return ui_motion(on ? UI_DURATION_FAST : UI_DURATION_SHORT);
}

// Pressionado é instantâneo; hover entra rápido; o resto (soltar, sair) é curto.
static UI_Motion app_press_motion(UI_Signal signal)
{
    if (signal.pressed && signal.hovered) {
        return ui_motion(0);
    }
    return app_hover_motion(signal.hovered);
}

// ---- Medidas de texto (dp) -----------------------------------------------------------------
// Fontes escalam linearmente: medir no tamanho em dp dá a medida em dp.

static f32 app_measure(const UI_TextStyle *style, Str8 text)
{
    return font_measure(style->font, style->size, text);
}

static f32 app_text_line_height(const UI_TextStyle *style)
{
    f32 multiplier = style->line_height > 0.0f ? style->line_height : 1.0f;
    return font_vmetrics(style->font, style->size).line_height * multiplier;
}

// Do topo da caixa de uma linha à linha de base, pela regra da UI (a sobra da entrelinha se
// divide igualmente acima e abaixo de ascent + descent, como no CSS).
static f32 app_text_baseline(const UI_TextStyle *style)
{
    Font_VMetrics metrics = font_vmetrics(style->font, style->size);
    return (app_text_line_height(style) - (metrics.ascent + metrics.descent)) * 0.5f +
           metrics.ascent;
}

// Altura das maiúsculas (dp).
static f32 app_cap(const App *app, const UI_TextStyle *style)
{
    f32 ratio = style->font == app->fonts.serif ? APP_LITERATA_CAP : APP_INTER_CAP;
    return style->size * ratio;
}

// Linha de base que centraliza as maiúsculas na faixa vertical (top, height).
static f32 app_baseline_center(const App *app, f32 top, f32 height, const UI_TextStyle *style)
{
    return floorf(top + height * 0.5f + app_cap(app, style) * 0.5f + 0.5f);
}

// ---- Primitivas no fluxo -------------------------------------------------------------------

// Espaço fixo entre irmãos de um pai em coluna.
static void app_space_y(App *app, f32 dp)
{
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.height = ui_fixed(dp)}) {}
}

// O mesmo na horizontal (pai em linha).
static void app_space_x(App *app, f32 dp)
{
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(dp)}) {}
}

// Régua horizontal de 1 dp na largura do pai (pai em coluna).
static void app_rule(App *app, Color color)
{
    UI_Style rule = {.width = ui_grow(1.0f), .height = ui_fixed(1.0f), .background = color};
    UI_NODE(app->ui, 0, 0, &rule) {}
}

// ---- Primitivas posicionadas (UI_NODE_ABSOLUTE, coordenadas em dp no espaço interno do pai) --

static UI_Style app_place(f32 x, f32 y, f32 width, f32 height)
{
    return (UI_Style) {
        .width = ui_fixed(width),
        .height = ui_fixed(height),
        .float_offset = {x, y},
    };
}

// Retângulo cheio, com cantos arredondados.
static void app_rect(App *app, f32 x, f32 y, f32 width, f32 height, Color color, f32 radius)
{
    if (color_a(color) == 0 || width <= 0.0f || height <= 0.0f) {
        return;
    }
    UI_Style box = app_place(x, y, width, height);
    box.background = color;
    box.radius = ui_corners_all(radius);
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box) {}
}

// A âncora `anchor` do tutorial (app_tutorial.h): um nó invisível de `width` × `height` dp em
// (x, y) do nó atual, que só dá o retângulo ao destaque. Fora do tutorial, nada.
static void app_anchor_here(App *app, App_Anchor anchor, f32 x, f32 y, f32 width, f32 height)
{
    if (!app->tour.active) {
        return;
    }
    UI_Id id = ui_id_index(app->ui, S8("ancora-tutorial"), anchor);
    UI_Style box = app_place(x, y, width, height);
    UI_NODE(app->ui, id, UI_NODE_ABSOLUTE, &box) {}
    app->tour.anchors[anchor] = id;
    app->tour.anchor_outset[anchor] = 0.0f;
}

// A âncora `anchor` é o nó `id` que a tela já tem (um cartão com id).
static void app_anchor_node(App *app, App_Anchor anchor, UI_Id id)
{
    app->tour.anchors[anchor] = id;
    app->tour.anchor_outset[anchor] = 0.0f;
}

// O mesmo, do tamanho do espaço interno do nó atual (sem o padding, que `outset` devolve ao
// destaque): para os cartões e painéis de altura que só o layout sabe.
static void app_anchor_fill(App *app, App_Anchor anchor, f32 outset)
{
    if (!app->tour.active) {
        return;
    }
    UI_Id id = ui_id_index(app->ui, S8("ancora-tutorial"), anchor);
    UI_Style box = {.width = ui_grow(1.0f), .height = ui_grow(1.0f)};
    UI_NODE(app->ui, id, UI_NODE_ABSOLUTE, &box) {}
    app->tour.anchors[anchor] = id;
    app->tour.anchor_outset[anchor] = outset;
}

// Um nome para a árvore semântica (ui.h, "Semântica"), formatado só quando o quadro a coleta: sem
// ela, vazio e sem custo.
BASE_PRINTF_FORMAT(2, 3) static Str8 app_semantic_fmt(App *app, const char *fmt, ...)
{
    if (!ui_semantic_active(app->ui)) {
        return (Str8) {0};
    }
    va_list args;
    va_start(args, fmt);
    Str8 out = str8_fmtv(app->frame_arena, fmt, args);
    va_end(args);
    return out;
}

// Texto de uma linha com a linha de base em `baseline`, começando em x, na largura natural.
static void app_text_fit(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 baseline)
{
    UI_Style box = {.float_offset = {x, baseline - app_text_baseline(style)}};
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box) { ui_text(app->ui, text, style); }
}

// ---- Texto quebrado à mão -----------------------------------------------------------------------
// Para quem precisa da altura antes do desenho (as linhas de altura calculada: o enunciado e as
// alternativas de Questões, os objetivos do Cronograma): a quebra e o desenho usam a mesma regra.

#define APP_LINES_MAX 48u

typedef struct App_Lines {
    Str8 line[APP_LINES_MAX];
    u32 count;
} App_Lines;

// O fim do maior pedaço de text[start, end) que cabe em `width` (num limite de caractere UTF-8);
// ao menos um caractere, mesmo que ele sozinho passe da largura.
static u64 app_wrap_fit(const UI_TextStyle *style, Str8 text, u64 start, u64 end, f32 width)
{
    u64 fit = start;
    u64 at = start;
    while (at < end) {
        u64 next = at + 1u;
        while (next < end && (text.data[next] & 0xC0u) == 0x80u) {
            next++;
        }
        if (fit > start && app_measure(style, str8(text.data + start, next - start)) > width) {
            break;
        }
        fit = next;
        at = next;
    }
    return fit;
}

// Quebra `text` nos espaços para a largura `width` (dp), na medida do estilo: a mesma regra de uma
// linha gulosa. Uma palavra sozinha mais larga que a linha (um nome de arquivo, um endereço) quebra
// dentro dela, pelos caracteres, em vez de passar da largura e sumir em reticências.
static App_Lines app_wrap(const UI_TextStyle *style, Str8 text, f32 width)
{
    App_Lines lines = {0};
    u64 start = 0;
    u64 end = 0; // o fim da linha em formação, sem o espaço
    u64 i = 0;
    while (i <= text.len) {
        u64 word_end = i;
        while (word_end < text.len && text.data[word_end] != ' ') {
            word_end++;
        }
        Str8 candidate = str8(text.data + start, word_end - start);
        bool first = end == start;
        if (!first && app_measure(style, candidate) > width && lines.count + 1u < APP_LINES_MAX) {
            lines.line[lines.count++] = str8(text.data + start, end - start);
            start = i;
            first = true;
        }
        while (first && lines.count + 1u < APP_LINES_MAX &&
               app_measure(style, str8(text.data + start, word_end - start)) > width) {
            u64 cut = app_wrap_fit(style, text, start, word_end, width);
            if (cut >= word_end) {
                break;
            }
            lines.line[lines.count++] = str8(text.data + start, cut - start);
            start = cut;
        }
        end = word_end;
        i = word_end + 1u;
    }
    if (end > start || lines.count == 0) {
        lines.line[lines.count++] = str8(text.data + start, end - start);
    }
    return lines;
}

// As linhas de `lines`, uma sobre a outra, cada uma com `line` dp de altura, a partir do topo do
// nó atual; `strike` risca cada linha com um traço de 1,5 dp. Devolve a altura.
static f32 app_lines_draw(App *app, const App_Lines *lines, const UI_TextStyle *style, f32 x,
                          f32 line, bool strike)
{
    f32 baseline = app_text_baseline(style);
    f32 base_offset = (line - app_text_line_height(style)) * 0.5f;
    for (u32 i = 0; i < lines->count; i++) {
        f32 top = (f32) i * line;
        app_text_fit(app, lines->line[i], style, x, top + base_offset + baseline);
        if (strike && lines->line[i].len > 0) {
            f32 w = app_measure(style, lines->line[i]);
            app_rect(app, x, top + line * 0.5f, w, 1.5f, style->color, 0.0f);
        }
    }
    return (f32) lines->count * line;
}

// Texto de uma linha numa caixa de `width` dp a partir de x, alinhado em `align` dentro dela
// (UI_ALIGN_END termina em x + width) e cortado com reticências se não couber. Sem espaço
// (width < 1), nada aparece.
static void app_text_box(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 baseline,
                         f32 width, UI_Align align)
{
    if (width < 1.0f) {
        return;
    }
    UI_Style box = {
        .width = ui_fixed(width),
        .align_x = align,
        .float_offset = {x, baseline - app_text_baseline(style)},
    };
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box) { ui_text(app->ui, text, style); }
}

// Quantas linhas `text` ocupa em `style` na largura `width`, de 1 até `max`.
static u32 app_wrap_count(const UI_TextStyle *style, Str8 text, f32 width, u32 max)
{
    return MAX(1u, MIN(app_wrap(style, text, width).count, max));
}

// `text` em `lines` linhas de `line` dp a partir da base `base`: as primeiras quebradas por palavra
// e a última com o resto, cortado com "…" se ainda não couber (os títulos inteiros das listas).
static void app_text_lines(App *app, const UI_TextStyle *style, f32 line, Str8 text, u32 lines,
                           f32 x, f32 base, f32 width)
{
    App_Lines wrapped = app_wrap(style, text, width);
    u64 used = 0;
    for (u32 k = 0; k + 1u < lines && k < wrapped.count; k++) {
        app_text_box(app, wrapped.line[k], style, x, base + line * (f32) k, width, UI_ALIGN_START);
        used = (u64) (wrapped.line[k].data + wrapped.line[k].len - text.data);
    }
    UI_TextStyle last = *style;
    last.ellipsis = true;
    app_text_box(app, str8_trim(str8_skip(text, used)), &last, x, base + line * (f32) (lines - 1u),
                 width, UI_ALIGN_START);
}

// O mesmo de app_text_box, com o papel de título de nível `level` (ui.h, "Semântica"): os
// títulos das páginas (1) e dos painéis (2).
static void app_heading_box(App *app, u8 level, Str8 text, const UI_TextStyle *style, f32 x,
                            f32 baseline, f32 width)
{
    if (width < 1.0f) {
        return;
    }
    UI_Style box = {
        .width = ui_fixed(width),
        .float_offset = {x, baseline - app_text_baseline(style)},
    };
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box)
    {
        ui_semantic(app->ui,
                    &(UI_Semantic) {.role = UI_ROLE_HEADING, .level = level, .name = text});
        ui_text(app->ui, text, style);
    }
}

static const Font_Face *app_icon_font(const App *app, App_Icon icon)
{
    return app_icon_face(&app->fonts, icon.style);
}

// Ícone de `size` dp centrado em (cx, cy), com escala do glifo e opacidade (1 = visível).
static void app_icon_ex(App *app, App_Icon icon, f32 size, Color color, f32 cx, f32 cy, f32 scale,
                        f32 opacity)
{
    if (opacity <= 0.0f || color_a(color) == 0) {
        return;
    }
    UI_Style box = app_place(cx - size * 0.5f, cy - size * 0.5f, size, size);
    box.fade = 1.0f - f32_clamp(opacity, 0.0f, 1.0f);
    UI_IconStyle style = {
        .font = app_icon_font(app, icon),
        .size = size,
        .color = color,
        .scale = f32_clamp(scale, 0.01f, 1.0f),
    };
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box) { ui_icon(app->ui, icon.codepoint, &style); }
}

static void app_icon(App *app, App_Icon icon, f32 size, Color color, f32 cx, f32 cy)
{
    app_icon_ex(app, icon, size, color, cx, cy, 1.0f, 1.0f);
}

// Barra de progresso: trilho e preenchimento com a fração `shown` (já animada por quem chama).
// Com qualquer progresso, o preenchimento tem pelo menos a altura (vira um círculo).
static void app_bar(App *app, f32 x, f32 y, f32 width, f32 height, f32 shown)
{
    f32 radius = height * 0.5f;
    app_rect(app, x, y, width, height, app->theme->track, radius);
    if (shown > 0.0f) {
        f32 fill = MIN(width, MAX(height, width * f32_clamp(shown, 0.0f, 1.0f)));
        app_rect(app, x, y, fill, height, app->theme->accent, radius);
    }
}

// Fração animada de uma barra (as barras andam em "longo").
static f32 app_bar_value(App *app, UI_Id id, f32 fraction)
{
    return ui_anim_f32(app->ui, id, APP_PROP_BAR, fraction, ui_motion(UI_DURATION_LONG));
}

// Estilo de uma porcentagem de progresso: verde com algum progresso, "0%" em muted.
static UI_TextStyle app_percent_style(const App *app, const UI_TextStyle *style, u32 percent)
{
    UI_TextStyle result = *style;
    if (percent == 0) {
        result.color = app->theme->text_muted;
    }
    return result;
}

// ---- Cabeçalho de página ---------------------------------------------------------------------

// Progresso à direita do cabeçalho (Edital e matéria): `shown` é a fração já animada.
typedef struct App_Progress {
    u32 done;
    u32 total;
    f32 shown;
} App_Progress;

// Bloco de progresso encostado à direita de uma caixa de largura `width`; devolve o x até onde
// o título pode ir.
static f32 app_progress_block(App *app, f32 width, const App_Progress *progress)
{
    const App_TextStyles *text = &app->text;
    Arena *arena = app->frame_arena;
    u32 value = app_percent(progress->done, progress->total);
    Str8 percent = str8_fmt(arena, "%u%%", value);
    UI_TextStyle percent_style = app_percent_style(app, &text->block_percent, value);
    if (app->layout.compact) {
        f32 x = width - APP_BLOCK_WIDTH_COMPACT;
        Str8 detail = str8_fmt(arena, "%u de %u tópicos", progress->done, progress->total);
        app_text_fit(app, percent, &percent_style, x, 22.0f);
        app_text_box(app, detail, &text->block_detail, x, 22.0f, APP_BLOCK_WIDTH_COMPACT,
                     UI_ALIGN_END);
        app_bar(app, x, 35.0f, APP_BLOCK_WIDTH_COMPACT, APP_BAR_GROUP, progress->shown);
        return x - APP_BLOCK_GAP;
    }
    f32 x = width - APP_BLOCK_WIDTH;
    Str8 detail = str8_fmt(arena, "%u de %u tópicos estudados", progress->done, progress->total);
    app_rect(app, x - APP_BLOCK_GAP, 4.0f, 1.0f, 48.0f, app->theme->progress_divider, 0.0f);
    app_text_fit(app, percent, &percent_style, x, 29.0f);
    f32 detail_x = x + app_measure(&text->block_percent, percent) + 10.0f;
    app_text_box(app, detail, &text->block_detail, detail_x, 29.0f, width - detail_x,
                 UI_ALIGN_START);
    app_bar(app, x, 42.0f, APP_BLOCK_WIDTH, APP_BAR_BLOCK, progress->shown);
    return x - 2.0f * APP_BLOCK_GAP;
}

// ---- Dica ------------------------------------------------------------------------------------

typedef enum : u8 {
    APP_TIP_RIGHT, // à direita do dono, centrada na vertical (alfa e x −4 → 0)
    APP_TIP_BELOW, // embaixo do dono, centrada na horizontal (alfa e y −4 → 0)
    APP_TIP_ABOVE, // em cima do dono, alinhada à esquerda dele (alfa e y +4 → 0): os selos
} App_TipPlace;

// Dica flutuante (sem teste de clique) junto do nó atual, `gap` dp depois da borda dele (o espaço
// interno do dono mede owner_width × owner_height): aparece 400 ms depois de `show` ligar (alfa e
// deslize de 4 dp, rápido) e some rápido. Chamada dentro do nó dono, com o id dele. Sem `label`,
// só a tecla (`hint`) aparece: a dica de um botão com texto não repete o texto.
static void app_tip(App *app, UI_Id owner, bool show, App_TipPlace place, f32 owner_width,
                    f32 owner_height, f32 gap, Str8 label, Str8 hint)
{
    UI_Motion motion = ui_motion(UI_DURATION_FAST);
    if (show) {
        motion.delay_ms = (u32) APP_TIP_DELAY_MS;
    }
    f32 alpha = ui_anim_f32(app->ui, owner, APP_PROP_TIP, show ? 1.0f : 0.0f, motion);
    if (alpha <= 0.0f) {
        return;
    }
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    const UI_TextStyle *first = label.len > 0 ? &text->tip : &text->tip_hint;
    Str8 first_text = label.len > 0 ? label : hint;
    f32 width = 10.0f + app_measure(first, first_text) + 10.0f;
    if (label.len > 0 && hint.len > 0) {
        width += 10.0f + app_measure(&text->tip_hint, hint);
    }
    f32 slide = -4.0f * (1.0f - alpha);
    UI_Style tip = {
        .width = ui_fixed(width),
        .height = ui_fixed(APP_TIP_HEIGHT),
        .background = theme->tip_bg,
        .border_color = theme->tip_border,
        .border_width = color_a(theme->tip_border) > 0 ? 1.0f : 0.0f,
        .radius = ui_corners_all(8.0f),
        .fade = 1.0f - alpha,
    };
    if (place == APP_TIP_RIGHT) {
        tip.float_align_y = UI_ALIGN_CENTER;
        tip.float_offset = (V2) {owner_width + gap + slide, 0.0f};
    } else if (place == APP_TIP_ABOVE) {
        tip.float_offset = (V2) {0.0f, -(APP_TIP_HEIGHT + gap) - slide};
    } else {
        tip.float_align_x = UI_ALIGN_CENTER;
        tip.float_offset = (V2) {0.0f, owner_height + gap + slide};
    }
    // A borda ocupa espaço como padding: as posições internas descontam 1 dp quando há borda.
    f32 inset = tip.border_width;
    UI_NODE(app->ui, 0, UI_NODE_FLOATING | UI_NODE_PASSTHROUGH, &tip)
    {
        f32 baseline = app_baseline_center(app, 0.0f, APP_TIP_HEIGHT, &text->tip) - inset;
        app_text_fit(app, first_text, first, 10.0f - inset, baseline);
        if (label.len > 0 && hint.len > 0) {
            app_text_box(app, hint, &text->tip_hint, 0.0f, baseline, width - 10.0f - 2.0f * inset,
                         UI_ALIGN_END);
        }
    }
}

// Dica à direita do nó atual (menu, trilho e botões da sessão).
static void app_tooltip(App *app, UI_Id owner, bool show, f32 owner_width, f32 gap, Str8 label,
                        Str8 hint)
{
    app_tip(app, owner, show, APP_TIP_RIGHT, owner_width, 0.0f, gap, label, hint);
}

// Um ícone sutil, sem moldura, ao lado do título (o lápis do modo de edição do Edital): cinza em
// repouso, mais claro no hover e sálvia (`info`) enquanto `active`. A dica abre abaixo, no hover.
typedef struct App_HeaderToggle {
    UI_Id id;
    App_Icon icon;
    bool active;
    Color tint;    // a cor ligado (0 = `info`; a bandeira de revisão de Questões é `warn`)
    Str8 tip;      // "Editar marcações"
    Str8 tip_hint; // a tecla ("E")
    bool clicked;  // saída: clicado neste quadro
} App_HeaderToggle;

// O alvo de 36 dp (o mínimo do toque, como a legenda dos gráficos); o ícone de 14 no centro.
#define APP_HEADER_TOGGLE_SIZE 36.0f

// O botão do `toggle` com o canto em (x, y) do nó atual (36 dp).
static void app_header_toggle(App *app, App_HeaderToggle *toggle, f32 x, f32 y)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, toggle->id);
    Color on = color_a(toggle->tint) > 0 ? toggle->tint : theme->info;
    Color rest = toggle->active ? on : theme->text_faint;
    Color hover = toggle->active ? on : theme->text;
    Color color = ui_anim_color(ui, toggle->id, APP_PROP_TEXT, signal.hovered ? hover : rest,
                                app_hover_motion(signal.hovered));
    UI_Style box = app_place(x, y, APP_HEADER_TOGGLE_SIZE, APP_HEADER_TOGGLE_SIZE);
    box.radius = ui_corners_all(8.0f);
    UI_NODE(ui, toggle->id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_SWITCH,
                                        .name = toggle->tip,
                                        .states = toggle->active ? (u16) UI_SEM_CHECKED : 0});
        app_icon(app, toggle->icon, 14.0f, color, APP_HEADER_TOGGLE_SIZE * 0.5f,
                 APP_HEADER_TOGGLE_SIZE * 0.5f);
        app_tip(app, toggle->id, signal.hovered, APP_TIP_BELOW, APP_HEADER_TOGGLE_SIZE,
                APP_HEADER_TOGGLE_SIZE, 6.0f, toggle->tip, toggle->tip_hint);
    }
    toggle->clicked = signal.clicked;
}

// Cabeçalho de página: título em serifa, subtítulo (vazio = nenhum) e, opcionalmente, o bloco de
// progresso e o `toggle` ao lado do título. Sem ícone nem ladrilho (PRINCIPIOS §4: o título
// basta). Uma caixa da largura da coluna, com a altura de APP_TILE.
static void app_page_header_ex(App *app, Str8 title, Str8 subtitle, const App_Progress *progress,
                               App_HeaderToggle *toggle)
{
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    f32 height = compact ? APP_TILE_COMPACT : APP_TILE;
    UI_Style header = {.width = ui_fixed(width), .height = ui_fixed(height)};
    UI_NODE(app->ui, 0, 0, &header)
    {
        ui_semantic(app->ui, &(UI_Semantic) {.role = UI_ROLE_HEADING,
                                             .level = 1,
                                             .name = title,
                                             .description = subtitle});
        f32 limit = width;
        if (progress != nullptr) {
            limit = app_progress_block(app, width, progress);
        }
        const UI_TextStyle *title_style = &app->text.page_title;
        f32 baseline = 0.0f;
        if (subtitle.len == 0) {
            baseline = app_baseline_center(app, 0.0f, height, title_style);
            app_text_box(app, title, title_style, 0.0f, baseline, limit, UI_ALIGN_START);
        } else {
            baseline = compact ? 22.0f : 29.0f;
            app_text_box(app, title, title_style, 0.0f, baseline, limit, UI_ALIGN_START);
            app_text_box(app, subtitle, &app->text.page_subtitle, 0.0f, compact ? 41.0f : 52.0f,
                         limit, UI_ALIGN_START);
        }
        if (toggle != nullptr) {
            f32 x =
                MIN(app_measure(title_style, title) + APP_SPACE_2, limit - APP_HEADER_TOGGLE_SIZE);
            f32 cy = baseline - app_cap(app, title_style) * 0.5f;
            app_header_toggle(app, toggle, x, cy - APP_HEADER_TOGGLE_SIZE * 0.5f);
        }
    }
}

static void app_page_header(App *app, Str8 title, Str8 subtitle, const App_Progress *progress)
{
    app_page_header_ex(app, title, subtitle, progress, nullptr);
}

// ---- Botões ----------------------------------------------------------------------------------

typedef enum : u8 {
    APP_BUTTON_PRIMARY,   // o contraste (fundo `text`, texto `bg`): no máximo UM por tela
    APP_BUTTON_SECONDARY, // contorno discreto de 1 dp, sem fundo (a affordance é a borda)
    APP_BUTTON_GHOST,     // botão de texto: só ícone e rótulo; véu no hover
    APP_BUTTON_DANGER,    // véu e borda vermelhos, texto vermelho: a ação que perde algo (resetar)
} App_ButtonKind;

typedef struct App_Button {
    App_ButtonKind kind;
    App_Icon icon; // codepoint 0 = sem ícone
    f32 icon_size;
    Str8 label; // vazio = só o ícone
    const UI_TextStyle *text;
    UI_Style box; // tamanho, raio e, com UI_NODE_ABSOLUTE em `flags`, a posição
    u32 flags;    // 0 (no fluxo) ou UI_NODE_ABSOLUTE
    // Fora da ordem do Tab: o teclado chega à ação por um atalho (os botões dos blocos do
    // Cronograma, que ficam numa parada só de Tab com o plano inteiro).
    bool skip_tab;
    bool icon_after; // o ícone vem depois do rótulo ("Começar →")
    // Dica 8 dp abaixo do botão, no hover (app_tip): o texto e a tecla; os dois vazios = nenhuma.
    Str8 tip;
    Str8 tip_hint;
    // O nome para quem não vê, quando o rótulo e a dica não dizem (um ✕ sem dica); vazio = o
    // rótulo, ou a dica num botão só de ícone.
    Str8 name;
} App_Button;

// Cores de um botão no estado do sinal (fundo, borda, texto).
static void app_button_colors(const App *app, App_ButtonKind kind, UI_Signal signal, Color *bg,
                              Color *border, Color *fg)
{
    const App_Theme *theme = app->theme;
    bool hover = signal.hovered;
    bool pressed = signal.pressed && signal.hovered;
    switch (kind) {
    case APP_BUTTON_PRIMARY:
        // A ação principal se destaca pelo contraste, não pela cor (o verde é do feito).
        *bg = app_over(theme->text, theme->bg, pressed ? 0.16f : (hover ? 0.08f : 0.0f));
        *border = *bg;
        *fg = theme->bg;
        return;
    case APP_BUTTON_SECONDARY: {
        f32 veil = pressed ? APP_ALPHA_PRESSED : (hover ? APP_ALPHA_HOVER : 0.0f);
        *bg = app_alpha(theme->overlay, veil);
        *border = theme->border_strong;
        *fg = theme->text;
        return;
    }
    case APP_BUTTON_GHOST: {
        f32 veil = pressed ? APP_ALPHA_PRESSED : (hover ? APP_ALPHA_HOVER : 0.0f);
        *bg = app_alpha(theme->overlay, veil);
        *border = 0;
        *fg = hover || pressed ? theme->text : theme->text_muted;
        return;
    }
    case APP_BUTTON_DANGER:
        *bg = app_alpha(theme->danger, pressed ? 0.30f : (hover ? 0.22f : 0.14f));
        *border = app_alpha(theme->danger, hover || pressed ? 0.60f : 0.42f);
        *fg = theme->danger;
        return;
    }
    UNREACHABLE();
}

// Ícone e rótulo de um botão, centralizados na caixa (o Inter centraliza as maiúsculas na caixa
// da linha, então o alinhamento do fluxo já é o óptico).
static void app_button_content(App *app, App_Icon icon, f32 icon_size, Str8 label,
                               const UI_TextStyle *text, Color color)
{
    if (icon.codepoint != 0) {
        UI_IconStyle style = {.font = app_icon_font(app, icon), .size = icon_size, .color = color};
        ui_icon(app->ui, icon.codepoint, &style);
    }
    if (label.len > 0) {
        UI_TextStyle style = *text;
        style.color = color;
        ui_text(app->ui, label, &style);
    }
}

// Botão primário, secundário ou fantasma, clicável e focável, com as cores animadas.
static UI_Signal app_button(App *app, UI_Id id, const App_Button *button)
{
    UI_State *ui = app->ui;
    UI_Signal signal = ui_signal(ui, id);
    // Desabilitado: esmaecido a 50% e sem resposta ao mouse (cada tela fazia o esmaecimento à mão).
    bool disabled = (button->flags & UI_NODE_DISABLED) != 0;
    if (disabled) {
        signal.hovered = false;
        signal.pressed = false;
    }
    Color bg = 0;
    Color border = 0;
    Color fg = 0;
    app_button_colors(app, button->kind, signal, &bg, &border, &fg);
    UI_Motion motion = app_press_motion(signal);
    UI_Style box = button->box;
    if (disabled) {
        box.fade = MAX(box.fade, 0.5f);
    }
    box.direction = UI_DIRECTION_ROW;
    box.align_x = UI_ALIGN_CENTER;
    box.align_y = UI_ALIGN_CENTER;
    box.gap = APP_BUTTON_ICON_GAP;
    box.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, bg, motion);
    if (color_a(border) > 0) {
        box.border_color = ui_anim_color(ui, id, APP_PROP_BORDER, border, motion);
        box.border_width = 1.0f;
    }
    Color text = ui_anim_color(ui, id, APP_PROP_TEXT, fg, motion);
    u32 flags = UI_NODE_CLICKABLE | (button->skip_tab ? 0u : UI_NODE_FOCUSABLE) | button->flags;
    UI_NODE(ui, id, flags, &box)
    {
        // O nome: o rótulo; num botão só de ícone, a dica.
        bool labeled = button->label.len > 0;
        ui_semantic(
            ui,
            &(UI_Semantic) {
                .role = UI_ROLE_BUTTON,
                .name = button->name.len > 0 ? button->name
                        : labeled            ? button->label
                                             : button->tip,
                .description = labeled ? button->tip : (Str8) {0},
                .states = (button->flags & UI_NODE_DISABLED) != 0 ? (u16) UI_SEM_DISABLED : (u16) 0,
            });
        if (button->icon_after) {
            app_button_content(app, (App_Icon) {0}, 0.0f, button->label, button->text, text);
            app_button_content(app, button->icon, button->icon_size, (Str8) {0}, button->text,
                               text);
        } else {
            app_button_content(app, button->icon, button->icon_size, button->label, button->text,
                               text);
        }
        if (button->tip.len > 0 || button->tip_hint.len > 0) {
            // As medidas do espaço interno: a borda, quando há, ocupa 1 dp de cada lado.
            f32 inset = box.border_width;
            app_tip(app, id, signal.hovered, APP_TIP_BELOW, box.width.value - 2.0f * inset,
                    box.height.value - 2.0f * inset, 8.0f + inset, button->tip, button->tip_hint);
        }
    }
    return signal;
}

// ---- Caixa de marcar ---------------------------------------------------------------------------

// Caixa de 20 dp em (x, y), animada pela chave `id`: marcar enche o fundo (rápido) e faz o ✓
// crescer de 55% (curto) e aparecer (rápido); desmarcar apaga fundo e ✓ (rápido).
static void app_checkbox(App *app, UI_Id id, f32 x, f32 y, bool done, bool hover)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    f32 target = done ? 1.0f : 0.0f;
    UI_Motion fast = ui_motion(UI_DURATION_FAST);
    f32 fill = ui_anim_f32(ui, id, APP_PROP_FILL, target, fast);
    f32 check_alpha = ui_anim_f32(ui, id, APP_PROP_CHECK_ALPHA, target, fast);
    f32 scale = 1.0f;
    if (done) {
        // Nasce no tamanho cheio quando a caixa já estava cheia (tela que abre) e em 55% quando
        // acabou de ser marcada; desmarcada, a chave some e o próximo ✓ cresce de novo.
        scale = ui_anim_f32_from(ui, id, APP_PROP_CHECK_SCALE, fill < 1.0f ? 0.55f : 1.0f, 1.0f,
                                 ui_motion(UI_DURATION_SHORT));
    }
    Color border = hover ? theme->text_muted : theme->check_border;
    UI_Style box = app_place(x, y, APP_CHECK, APP_CHECK);
    box.radius = ui_corners_all(APP_CHECK_RADIUS);
    box.background = app_alpha(theme->accent, fill);
    box.border_color = app_alpha(border, 1.0f - fill);
    box.border_width = APP_CHECK_BORDER;
    box.border_fractional = true;
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &box) {}
    app_icon_ex(app, app->icons[APP_ICON_CHECK], 12.0f, theme->on_accent, x + APP_CHECK * 0.5f,
                y + APP_CHECK * 0.5f, scale, check_alpha);
}

// ---- Configurações: segmentado, interruptor e tecla ---------------------------------------------

// Largura do controle segmentado com estes rótulos.
static f32 app_segmented_width(const App *app, const Str8 *labels, u32 count, f32 *segment)
{
    f32 widest = 0.0f;
    for (u32 i = 0; i < count; i++) {
        widest = MAX(widest, app_measure(&app->text.segment, labels[i]));
    }
    *segment = widest + 24.0f;
    return 6.0f + *segment * (f32) count + 2.0f * (f32) (count - 1u);
}

// Controle segmentado `name` (o nome do grupo, para quem não vê) em (x, y): um botão por opção,
// todos da largura do rótulo mais largo, e o escolhido deslizando por baixo (médio). `selected`
// fora de [0, count) não marca nenhum: os rótulos ficam apagados, o hover ganha véu e o primeiro
// escolhido aparece por alfa, no lugar (sem deslizar). Com o foco numa opção, ← e → escolhem a
// vizinha (sem escolha, a primeira) e levam o foco junto. Cada opção é uma parada do Tab
// (Configurações) ou, com `roving`, o controle inteiro é uma parada só (a opção escolhida, ou a
// primeira sem escolha: o Tipo do popup de Materiais). `take_focus` dá o foco (visível) à parada
// neste quadro. Devolve o índice clicado (ou escolhido pelas setas) neste quadro, ou -1.
static i32 app_segmented_ex(App *app, UI_Id id, Str8 name, f32 x, f32 y, const Str8 *labels,
                            u32 count, u32 selected, bool roving, bool take_focus)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    f32 segment = 0.0f;
    f32 width = app_segmented_width(app, labels, count, &segment);
    UI_Style track = app_place(x, y, width, 34.0f);
    track.background = theme->seg_track;
    track.border_color = theme->border;
    track.border_width = 1.0f;
    track.radius = ui_corners_all(10.0f);
    track.padding = ui_edges_all(2.0f); // + a borda = 3 dp até os segmentos
    track.gap = 2.0f;
    i32 clicked = -1;
    UI_NODE(ui, id, UI_NODE_ABSOLUTE, &track)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_GROUP, .name = name});
        // As setas antes dos nós: a opção que recebe o foco já é focável no quadro (com `roving`,
        // só ela e a parada do Tab são).
        u32 focus_to = UINT32_MAX;
        bool focus_visible = false;
        for (u32 i = 0; i < count; i++) {
            UI_Id option = ui_id_index(ui, S8("segmento"), i);
            i32 step = 0;
            while (ui_key_take(ui, option, KEY_LEFT, 0)) {
                step--;
            }
            while (ui_key_take(ui, option, KEY_RIGHT, 0)) {
                step++;
            }
            if (step != 0) {
                i32 from = selected < count ? (i32) selected : (step > 0 ? -1 : 1);
                clicked = CLAMP(from + step, 0, (i32) count - 1);
                focus_to = (u32) clicked;
                focus_visible = ui_signal(ui, option).focus_visible;
            }
        }
        // Nasce no estado em que o controle aparece; a primeira escolha entra por alfa.
        f32 shown = ui_anim_f32(ui, id, APP_PROP_ALPHA, selected < count ? 1.0f : 0.0f,
                                ui_motion(UI_DURATION_MEDIUM));
        if (selected < count) {
            f32 target = (f32) selected * (segment + 2.0f);
            f32 sx = ui_anim_f32(ui, id, APP_PROP_X, target, ui_motion(UI_DURATION_MEDIUM));
            UI_Style indicator = app_place(sx, 0.0f, segment, 28.0f);
            indicator.background = theme->seg_sel;
            indicator.border_color = theme->seg_sel_border;
            indicator.border_width = 1.0f;
            indicator.radius = ui_corners_all(APP_ROW_RADIUS);
            indicator.fade = 1.0f - shown;
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &indicator) {}
        }
        u32 stop = selected < count ? selected : 0u;
        for (u32 i = 0; i < count; i++) {
            UI_Id option = ui_id_index(ui, S8("segmento"), i);
            UI_Signal signal = ui_signal(ui, option);
            bool lit = i == selected || signal.hovered;
            UI_TextStyle text = app->text.segment;
            text.color =
                ui_anim_color(ui, option, APP_PROP_TEXT, lit ? theme->text : theme->text_muted,
                              ui_motion(UI_DURATION_FAST));
            f32 veil = selected >= count && signal.hovered ? APP_ALPHA_HOVER : 0.0f;
            UI_Style box = {
                .width = ui_fixed(segment),
                .height = ui_fixed(28.0f),
                .align_x = UI_ALIGN_CENTER,
                .align_y = UI_ALIGN_CENTER,
                .radius = ui_corners_all(APP_ROW_RADIUS),
                .background =
                    ui_anim_color(ui, option, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil),
                                  app_hover_motion(signal.hovered)),
            };
            bool focusable =
                !roving || i == stop || i == focus_to || (signal.focused && focus_to == UINT32_MAX);
            UI_NODE(ui, option, UI_NODE_CLICKABLE | (focusable ? UI_NODE_FOCUSABLE : 0u), &box)
            {
                ui_semantic(ui,
                            &(UI_Semantic) {.role = UI_ROLE_RADIO,
                                            .name = labels[i],
                                            .states = i == selected ? (u16) UI_SEM_CHECKED : 0});
                ui_text(ui, labels[i], &text);
            }
            if (signal.clicked) {
                clicked = (i32) i;
            }
        }
        if (focus_to != UINT32_MAX) {
            ui_focus_set(ui, ui_id_index(ui, S8("segmento"), focus_to), focus_visible);
        } else if (take_focus) {
            ui_focus_set(ui, ui_id_index(ui, S8("segmento"), stop), true);
        }
    }
    return clicked;
}

static i32 app_segmented(App *app, UI_Id id, Str8 name, f32 x, f32 y, const Str8 *labels, u32 count,
                         u32 selected)
{
    return app_segmented_ex(app, id, name, x, y, labels, count, selected, false, false);
}

// Interruptor `name` de 36 × 20 em (x, y): a bolinha desliza e o trilho muda de cor (curto).
// Devolve true no clique (ou Enter/Espaço com foco).
static bool app_switch(App *app, UI_Id id, Str8 name, f32 x, f32 y, bool on)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    f32 t = ui_anim_f32(ui, id, APP_PROP_X, on ? 1.0f : 0.0f, ui_motion(UI_DURATION_SHORT));
    UI_Style track = app_place(x, y, 36.0f, 20.0f);
    Color base = color_mix(theme->track_strong, theme->text, t); // ligado: o contraste
    // O mouse em cima: um degrau na direção do outro estado (o interruptor era a única peça
    // clicável sem resposta ao hover).
    Color lit = color_mix(base, on ? theme->bg : theme->text, 0.12f);
    track.background = ui_anim_color(ui, id, APP_PROP_BACKGROUND, signal.hovered ? lit : base,
                                     app_hover_motion(signal.hovered));
    track.radius = ui_corners_all(10.0f);
    UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &track)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_SWITCH,
                                        .name = name,
                                        .states = on ? (u16) UI_SEM_CHECKED : 0});
        UI_Style knob = app_place(2.0f + 16.0f * t, 2.0f, 16.0f, 16.0f);
        knob.background = color_mix(theme->knob_off, theme->knob_on, t);
        knob.radius = ui_corners_all(8.0f);
        if (color_a(theme->knob_off_ring) > 0 && t < 0.5f) {
            knob.border_color = theme->knob_off_ring;
            knob.border_width = 1.0f;
        }
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &knob) {}
    }
    return signal.clicked;
}

// ---- Voltar -------------------------------------------------------------------------------------

// "← Edital" no topo da matéria: alvo de 32 dp de altura cujo conteúdo começa em x (a pílula do
// hover começa 10 dp antes). Devolve true no clique.
static bool app_back_link_in(App *app, UI_Id id, Str8 label, f32 row_width);

static bool app_back_link(App *app, UI_Id id, Str8 label)
{
    return app_back_link_in(app, id, label, app->layout.column);
}

// O mesmo "voltar" numa coluna de `row_width` dp (a coluna centrada das telas de leitura).
static bool app_back_link_in(App *app, UI_Id id, Str8 label, f32 row_width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    bool lit = signal.hovered || signal.focus_visible;
    f32 width = 10.0f + 14.0f + 8.0f + app_measure(&app->text.back, label) + 12.0f;
    UI_Motion motion = app_press_motion(signal);
    f32 veil = signal.pressed && signal.hovered ? APP_ALPHA_PRESSED
                                                : (signal.hovered ? APP_ALPHA_HOVER : 0.0f);
    UI_Style row = {.width = ui_fixed(row_width), .height = ui_fixed(32.0f)};
    UI_Style pill = {
        .width = ui_fixed(width),
        .height = ui_fixed(32.0f),
        .background =
            ui_anim_color(ui, id, APP_PROP_BACKGROUND, app_alpha(theme->overlay, veil), motion),
        .radius = ui_corners_all(8.0f),
        .translate = {-10.0f, 0.0f},
    };
    Color color =
        ui_anim_color(ui, id, APP_PROP_TEXT, lit ? theme->text : theme->text_muted, motion);
    UI_TextStyle text = app->text.back;
    text.color = color;
    UI_NODE(ui, 0, 0, &row)
    {
        UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &pill)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                            .name = app_semantic_fmt(app, "Voltar a %.*s",
                                                                     (int) label.len, label.data)});
            app_icon(app, app->icons[APP_ICON_ARROW_LEFT], 13.0f, color, 17.0f, 16.0f);
            app_text_fit(app, label, &text, 32.0f, app_baseline_center(app, 0.0f, 32.0f, &text));
        }
    }
    return signal.clicked;
}

// ---- Estado vazio ------------------------------------------------------------------------------

// Bloco vazio alinhado à coluna, onde o conteúdo começaria: título em serifa (base +22; inteiro em
// até duas linhas de 28, medidas na largura do texto, e o cabeçalho do bloco na árvore semântica),
// texto de até 560 dp (primeira base 27 dp abaixo da última do título, entrelinha 22) e uma ação
// opcional 20 dp abaixo (botão secundário; `action` vazio = nenhuma). Devolve o sinal do botão
// (zerado sem ação). `room`: o espaço que o bloco recebe (num cartão ou no balão, menor que a
// coluna: o título medido pela coluna passava da área).
static UI_Signal app_empty_block_in(App *app, f32 room, Str8 title, Str8 text, App_Icon action_icon,
                                    Str8 action)
{
    UI_State *ui = app->ui;
    const App_TextStyles *styles = &app->text;
    const UI_TextStyle *text_style = &styles->empty_text;
    f32 title_w = MIN(APP_EMPTY_TEXT_WIDTH, room);
    u32 title_lines = app_wrap_count(&styles->empty_title, title, title_w, 2u);
    // O título fica posto pela linha de base numa faixa que vai até o topo da caixa do texto
    // (a Literata tem ascendente alto: no fluxo, a base desceria).
    f32 text_top = 49.0f + 28.0f * (f32) (title_lines - 1u) - app_text_baseline(text_style);
    UI_Size width = ui_grow(1.0f);
    width.max = APP_EMPTY_TEXT_WIDTH;
    UI_Style block = {.width = ui_grow(1.0f), .direction = UI_DIRECTION_COLUMN};
    UI_Signal signal = {0};
    UI_NODE(ui, 0, 0, &block)
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f), .height = ui_fixed(text_top)})
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_HEADING, .level = 2, .name = title});
            app_text_lines(app, &styles->empty_title, 28.0f, title, title_lines, 0.0f, 22.0f,
                           title_w);
        }
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = width}) { ui_text(ui, text, text_style); }
        if (action.len > 0) {
            // 20 dp abaixo da última linha de 22 dp (que começa em +34 + 22 × n no desenho).
            app_space_y(app, 20.0f - (49.0f - app_text_baseline(text_style) - 34.0f));
            f32 label_width = app_measure(&styles->button_small, action);
            App_Button button = {
                .kind = APP_BUTTON_SECONDARY,
                .icon = action_icon,
                .icon_size = 13.0f,
                .label = action,
                .text = &styles->button_small,
                .box =
                    {
                        .width = ui_fixed(16.0f + 13.0f + 8.0f + label_width + 16.0f),
                        .height = ui_fixed(36.0f),
                        .radius = ui_corners_all(APP_BUTTON_RADIUS),
                    },
            };
            signal = app_button(app, ui_id(ui, S8("acao-vazio")), &button);
        }
    }
    return signal;
}

// O bloco na coluna da página.
static UI_Signal app_empty_block(App *app, Str8 title, Str8 text, App_Icon action_icon, Str8 action)
{
    return app_empty_block_in(app, app->layout.column, title, text, action_icon, action);
}

// ---- Estados de tela ---------------------------------------------------------------------------
// Os mesmos em todas as telas (docs/design-visual.md, "Estados de tela"), com app_empty_block e a
// frase da falha limpa por app_user_message (sem o diagnóstico do SQLite em inglês).

// A causa de uma falha no texto de um estado, cujo título já diz o que falhou ("Erro ao ler as
// notas: o banco está em uso…" repetia o título e não dizia o que fazer): sem o "erro ao …:" do
// começo nem o diagnóstico do SQLite, com o ponto final e, com `hint`, o que fazer nas causas que
// passam sozinhas ou que o dono resolve.
static Str8 app_failure_reason(Arena *arena, Str8 error, bool hint)
{
    Str8 text = str8_trim(app_user_message(arena, error));
    if (str8_starts_with(text, S8("Erro ao ")) || str8_starts_with(text, S8("Falha ao "))) {
        u64 colon = str8_find(text, S8(": "), 0);
        if (colon < text.len) {
            text = str8_trim(str8_skip(text, colon + 2u));
        }
    }
    while (text.len > 0 && (text.data[text.len - 1u] == '.' || text.data[text.len - 1u] == ':')) {
        text.len--;
    }
    if (text.len == 0) {
        return S8("A causa ficou no registro do app.");
    }
    Str8 what = S8("");
    if (hint && (str8_find(text, S8("em uso por outro programa"), 0) < text.len ||
                 str8_find(text, S8("travado"), 0) < text.len)) {
        what = S8(" Tente de novo em instantes.");
    } else if (hint && str8_find(text, S8("disco está cheio"), 0) < text.len) {
        what = S8(" Libere espaço no disco e tente de novo.");
    }
    u8 first =
        text.data[0] >= 'a' && text.data[0] <= 'z' ? (u8) (text.data[0] - 'a' + 'A') : text.data[0];
    return str8_fmt(arena, "%c%.*s.%.*s", first, (int) text.len - 1, (const char *) text.data + 1,
                    (int) what.len, (const char *) what.data);
}

// Sem banco, ou com a abertura dele falha: o estado e true (a tela não tem o que mostrar). O título
// diz o que falhou e o texto, o que fazer: o banco só abre no começo, então a saída é abrir o app
// de novo ("indisponível" misturava a abertura e a leitura do edital).
static bool app_state_no_db(App *app)
{
    if (app->db != nullptr) {
        return false;
    }
    if (app->db_error.len == 0) {
        (void) app_empty_block(app, S8("Sem banco de dados"),
                               S8("O app foi aberto sem banco de dados."), (App_Icon) {0},
                               (Str8) {0});
        return true;
    }
    Str8 reason = app_failure_reason(app->frame_arena, app->db_error, false);
    Str8 text = str8_fmt(app->frame_arena,
                         "%.*s\nO banco é aberto quando o app começa: resolva isso e abra o "
                         "MentorIA de novo.",
                         (int) reason.len, (const char *) reason.data);
    (void) app_empty_block(app, S8("Não foi possível abrir o banco de dados"), text, (App_Icon) {0},
                           (Str8) {0});
    return true;
}

static void app_request_screen(App *app, App_Screen screen); // app_screens.c

// O edital em estudo existe, mas a leitura dele falhou (`cargo_error`): o estado e true, com
// "Tentar de novo", que relê no passo de dados seguinte. As telas que não passam por
// app_state_no_cargo (o Cronograma, com o vazio próprio) também o chamam.
static bool app_state_cargo_error(App *app)
{
    if (app->has_cargo || app->cargo_error.len == 0) {
        return false;
    }
    if (app_empty_block(app, S8("Não foi possível carregar o edital"),
                        app_failure_reason(app->frame_arena, app->cargo_error, true),
                        app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
            .clicked) {
        app->cargo_due = true;
        app_request_frame(app);
    }
    return true;
}

// Sem banco ou sem edital em estudo: o estado e true. `subject` é a primeira frase do texto, a
// ligação da tela com o edital ("As notas se organizam pelos tópicos do edital."); vazia, a do
// Edital.
static bool app_state_no_cargo(App *app, Str8 subject)
{
    if (app_state_no_db(app)) {
        return true;
    }
    if (app->has_cargo) {
        return false;
    }
    if (app_state_cargo_error(app)) {
        return true;
    }
    // O efeito na tela, numa frase dela, e o caminho comum, com a ação que leva até ele ("Sem
    // nenhum, envie o PDF" deixava o objeto e o lugar implícitos, sem botão).
    Str8 how = S8("Escolha o seu edital em Configurações. Para adicionar um, envie o PDF oficial "
                  "por lá: o agente monta o edital.");
    Str8 text = subject.len == 0
                    ? how
                    : str8_fmt(app->frame_arena, "%.*s\n%.*s", (int) subject.len,
                               (const char *) subject.data, (int) how.len, (const char *) how.data);
    if (app_empty_module(app, S8("Nenhum edital em estudo"), text,
                         &(App_EmptyOffer) {.action = S8("Abrir Configurações")})) {
        app_request_screen(app, APP_SCREEN_CONFIGURACOES);
    }
    return true;
}

static void app_screen_invalidate(App *app); // app_screens.c

// A carga da tela falhou (`error` vazio = leu bem): "Não foi possível ler <what>", a frase da falha
// e "Tentar de novo", que relê a tela no passo de dados seguinte (a falha não tinha saída além de
// sair e voltar); true se desenhou.
static bool app_state_load_error(App *app, Str8 what, Str8 error)
{
    if (error.len == 0) {
        return false;
    }
    Str8 title = str8_fmt(app->frame_arena, "Não foi possível ler %.*s", (int) what.len,
                          (const char *) what.data);
    if (app_empty_block(app, title, app_failure_reason(app->frame_arena, error, true),
                        app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
            .clicked) {
        app_screen_invalidate(app);
    }
    return true;
}

// ---- Campo de texto --------------------------------------------------------------------------
// O campo da UI (ui_text_field) no visual do app (docs/design-visual.md, "Campos e popups"):
// trilho `seg_track`, borda de 1 dp (`border`; hover `border_strong`) e, por cima dela, a de
// foco (1,5 dp `info`) ou de erro (1,5 dp `danger`, que vence o foco na cor), que entram por
// opacidade em rápido. Texto Inter 14,5 a 12 dp da borda, dica em `note`, cursor 1,5 × 18
// `info`, seleção `selection`.

typedef struct App_TextField {
    Str8 placeholder;
    f32 width;     // dp; 0 = a largura do pai
    f32 height;    // dp; 0 = APP_FIELD_HEIGHT (uma linha)
    bool error;    // a borda de erro (a frase fica com quem chama: app_field_error)
    bool disabled; // apagado (50%) e sem interação
    u32 flags;     // 0 (no fluxo) ou UI_NODE_ABSOLUTE, com a posição em (x, y)
    f32 x, y;
    f32 pad_left;  // dp; 0 = APP_FIELD_PAD_X (o combobox abre espaço para a lombadinha)
    f32 pad_right; // dp; 0 = APP_FIELD_PAD_X
    void (*filter)(UI_TextEdit *edit); // a máscara do texto (UI_TextFieldStyle.filter); nullptr
    bool chromeless; // sem fundo, borda nem anel: a caixa é de quem chama (o chat do assistente)
    // A semântica (UI_TextFieldStyle.semantic): o nome quando a dica não serve, ou o papel e o
    // valor de quem é outro controle (o combobox).
    UI_Semantic semantic;
} App_TextField;

static UI_TextFieldResult app_text_field(App *app, UI_Id id, UI_TextEdit *edit,
                                         const App_TextField *field)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Signal signal = ui_signal(ui, id);
    bool focused = signal.focused && !field->disabled;
    bool multiline = edit->multiline;
    f32 height = field->height > 0.0f ? field->height : APP_FIELD_HEIGHT;
    UI_Motion fast = ui_motion(UI_DURATION_FAST);
    Color border = signal.hovered && !field->disabled ? theme->border_strong : theme->border;
    border = ui_anim_color(ui, id, APP_PROP_BORDER, border, fast);
    f32 ring = ui_anim_f32(ui, id, APP_PROP_RING,
                           !field->chromeless && (field->error || focused) ? 1.0f : 0.0f, fast);
    Color ring_color = ui_anim_color(ui, id, APP_PROP_RING_COLOR,
                                     field->error ? theme->danger : theme->info, fast);
    UI_TextStyle text = app->text.field;
    if (multiline) {
        text.line_height = APP_FIELD_LINE / font_vmetrics(text.font, text.size).line_height;
    }
    f32 left = field->pad_left > 0.0f ? field->pad_left : APP_FIELD_PAD_X;
    f32 right = field->pad_right > 0.0f ? field->pad_right : APP_FIELD_PAD_X;
    // A borda ocupa espaço como o padding: o texto fica a `left` dp da borda de fora.
    UI_Edges padding = {left - 1.0f, multiline ? APP_FIELD_PAD_TOP - 1.0f : 0.0f, right - 1.0f,
                        multiline ? APP_FIELD_PAD_TOP - 1.0f : 0.0f};
    UI_Style wrap = {
        .width = field->width > 0.0f ? ui_fixed(field->width) : ui_grow(1.0f),
        .height = ui_fixed(height),
        .float_offset = {field->x, field->y},
        .fade = field->disabled ? 0.5f : 0.0f,
    };
    UI_TextFieldResult result = {0};
    UI_NODE(ui, 0, field->flags, &wrap)
    {
        UI_TextFieldStyle style = {
            .box =
                {
                    .width = ui_grow(1.0f),
                    .height = ui_grow(1.0f),
                    .padding = padding,
                    .background = field->chromeless ? 0u : theme->seg_track,
                    .border_color = field->chromeless ? 0u : border,
                    .border_width = 1.0f,
                    .radius = ui_corners_all(APP_FIELD_RADIUS),
                },
            .text = text,
            .placeholder = field->placeholder,
            .placeholder_color = theme->note,
            .selection = theme->selection,
            .caret = theme->info,
            .caret_width = APP_CARET_WIDTH,
            .caret_height = APP_CARET_HEIGHT,
            .disabled = field->disabled,
            .filter = field->filter,
            .semantic = field->semantic,
        };
        style.semantic.states =
            (u16) ((u32) style.semantic.states | (field->error ? (u32) UI_SEM_INVALID : 0u));
        result = ui_text_field(ui, id, edit, &style);
        if (ring > 0.0f) {
            UI_Style overlay = {
                .width = ui_grow(1.0f),
                .height = ui_grow(1.0f),
                .border_color = app_alpha(ring_color, ring),
                .border_width = APP_FIELD_FOCUS_BORDER,
                .border_fractional = true,
                .radius = ui_corners_all(APP_FIELD_RADIUS),
            };
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &overlay) {}
        }
    }
    return result;
}

// ---- Busca de página -------------------------------------------------------------------------

// A busca de uma página de lista no nó atual, em (x, y) com `width`: o campo com a lupa por dentro
// (13 dp, `text_muted`, centrada a 18 dp da borda). Ctrl+F (search->focus) dá o foco; Esc com o
// campo focado limpa o texto (e a UI tira o foco). O texto, de até `max` bytes, é iniciado em
// `arena` (a de longa duração da tela) na primeira construção.
static UI_TextFieldResult app_search_field(App *app, App_Search *search, UI_Id id, Str8 placeholder,
                                           Arena *arena, u32 max, f32 x, f32 y, f32 width)
{
    if (!search->ready) {
        ui_text_edit_init(&search->edit, arena, max, false);
        search->ready = true;
    }
    search->id = id;
    if (search->focus) {
        ui_focus_set(app->ui, id, true);
        search->focus = false;
    }
    if (app->escape_pressed && search->was_focused) {
        ui_text_edit_set(&search->edit, (Str8) {0});
    }
    UI_TextFieldResult result = app_text_field(app, id, &search->edit,
                                               &(App_TextField) {
                                                   .placeholder = placeholder,
                                                   .width = width,
                                                   .flags = UI_NODE_ABSOLUTE,
                                                   .x = x,
                                                   .y = y,
                                                   .pad_left = 36.0f,
                                                   .pad_right = 14.0f,
                                               });
    search->was_focused = result.signal.focused;
    app_icon(app, app->icons[APP_ICON_MAGNIFYING_GLASS], 13.0f, app->theme->text_muted, x + 18.0f,
             y + APP_FIELD_HEIGHT * 0.5f);
    return result;
}

// O texto aparado da busca (vazio antes da primeira construção).
static Str8 app_search_text(const App_Search *search)
{
    return search->ready ? str8_trim(ui_text_edit_text(&search->edit)) : (Str8) {0};
}

// Esvazia a busca (nada a fazer se ela ainda não foi construída).
static void app_search_clear(App_Search *search)
{
    if (search->ready) {
        ui_text_edit_set(&search->edit, (Str8) {0});
    }
}

// Frase de erro de um campo, com a linha de base em `baseline` (dp no espaço do pai, como as
// primitivas posicionadas): `circle-exclamation` 12 centrado em x + 6 e o texto (Inter 12,5
// `danger`) de x + 20 até x + width, que entram por alfa em rápido (o espaço já é de quem chama).
static void app_field_error(App *app, UI_Id owner, Str8 message, f32 x, f32 baseline, f32 width)
{
    f32 alpha =
        ui_anim_f32_from(app->ui, owner, APP_PROP_TIP, 0.0f, 1.0f, ui_motion(UI_DURATION_FAST));
    Color color = app_alpha(app->theme->danger, alpha);
    const UI_TextStyle *style = &app->text.field_error;
    f32 cap = app_cap(app, style);
    app_icon(app, app->icons[APP_ICON_CIRCLE_EXCLAMATION], 12.0f, color, x + 6.0f,
             baseline - cap * 0.5f);
    UI_TextStyle text = *style;
    text.color = color;
    app_text_box(app, message, &text, x + 20.0f, baseline, width - 20.0f, UI_ALIGN_START);
}

static constexpr f32 APP_FIELD_ERROR_H = 20.0f; // um bloco de campo cresce isso com o erro

// A altura que a frase de erro `error` acrescenta a um bloco de `width` dp: APP_FIELD_ERROR_H com
// uma linha e 18 por linha a mais (ela quebra, em vez das reticências: os motivos do banco são
// longos e a Duração de Materiais tem 160 dp). 0 sem erro.
static f32 app_field_error_height(const App *app, Str8 error, f32 width)
{
    if (error.len == 0) {
        return 0.0f;
    }
    u32 lines = MAX(1u, app_wrap(&app->text.field_error, error, width - 20.0f).count);
    return APP_FIELD_ERROR_H + 18.0f * (f32) (lines - 1u);
}

// A frase de erro de um bloco (base 18 dp abaixo do campo que termina em `field_bottom`), quebrada
// na largura `width`: a primeira linha com o ícone (app_field_error), as outras 18 dp abaixo.
static void app_field_error_lines(App *app, UI_Id owner, Str8 error, f32 x, f32 field_bottom,
                                  f32 width)
{
    if (error.len == 0) {
        return;
    }
    App_Lines lines = app_wrap(&app->text.field_error, error, width - 20.0f);
    if (lines.count <= 1u) {
        app_field_error(app, owner, error, x, field_bottom + 18.0f, width);
        return;
    }
    app_field_error(app, owner, lines.line[0], x, field_bottom + 18.0f, width);
    f32 alpha =
        ui_anim_f32_from(app->ui, owner, APP_PROP_TIP, 0.0f, 1.0f, ui_motion(UI_DURATION_FAST));
    UI_TextStyle text = app->text.field_error;
    text.color = app_alpha(app->theme->danger, alpha);
    for (u32 k = 1; k < lines.count; k++) {
        app_text_box(app, lines.line[k], &text, x + 20.0f, field_bottom + 18.0f + 18.0f * (f32) k,
                     width - 20.0f, UI_ALIGN_START);
    }
}

// ---- Popup (camada modal) --------------------------------------------------------------------
// A camada modal da UI no visual do app: véu `scrim` na janela inteira, caixa `card` com borda
// `border_strong`, raio 16 e folga 24, largura min(600 ou a do popup, janela − 48), no topo
// fixado ao abrir.
// Entra por opacidade e subindo 8 dp (médio) e sai só por opacidade (curto); com "Reduzir
// movimento", aparece e some na hora. Quem chama decide o que fazem Esc e o clique no véu (o
// sinal volta em app_modal_begin), dá o foco inicial e chama app_modal_close, que devolve o foco
// a quem abriu.

// Abre o popup de altura prevista `height` dp (a caixa fica centrada nessa altura, a pelo menos
// 24 dp do topo, e cresce para baixo se o conteúdo crescer). `opener`: quem recebe o foco de
// volta ao fechar (0 = o foco de agora).
static void app_modal_open(App *app, App_Modal *modal, UI_Id opener, f32 height)
{
    UI_Id focus = opener != 0 ? opener : ui_focus_id(app->ui);
    *modal = (App_Modal) {
        .open = true,
        .visible = true,
        .serial = modal->serial + 1u,
        .top = MAX(APP_MODAL_MARGIN, (app->layout.height - height) * 0.5f),
        .opener = focus,
        .opener_visible = ui_signal(app->ui, focus).focus_visible,
    };
}

// Começa a sair (a camada some em curto, já sem prender nada) e devolve o foco a quem abriu, no
// fim do quadro (app_focus_after): neste, a camada já foi declarada aberta, a ordem do foco só
// tem os nós dela, e o foco dado agora a quem abriu sumiria no ui_end.
static void app_modal_close(App *app, App_Modal *modal)
{
    if (!modal->open) {
        return;
    }
    modal->open = false;
    app->focus_after = modal->opener;
    app->focus_after_visible = modal->opener_visible;
}

// Depois do ui_end: o foco pedido para o fim do quadro (quem abriu um popup que fechou nele).
// Quem pedir outro foco no quadro seguinte (a linha do material salvo) vence.
static void app_focus_after(App *app)
{
    if (app->focus_after != 0) {
        ui_focus_set(app->ui, app->focus_after, app->focus_after_visible);
        app->focus_after = 0;
    }
}

// Largura da caixa (dp) no quadro: min(a do popup, 600 por padrão; janela − 48).
static f32 app_modal_width(const App *app, const App_Modal *modal)
{
    f32 width = modal->width > 0.0f ? modal->width : APP_MODAL_WIDTH;
    return MIN(width, app->layout.width - 2.0f * APP_MODAL_MARGIN);
}

// Começa a camada `id` (a caixa, em coluna, é o nó aberto até app_modal_end; o espaço interno
// tem a largura app_modal_width − 48). false se o popup não está na tela: não chame
// app_modal_end. `signal` recebe o clique no véu e o Esc.
static bool app_modal_begin(App *app, App_Modal *modal, UI_Id id, UI_ModalSignal *signal)
{
    *signal = (UI_ModalSignal) {0};
    if (!modal->visible) {
        return false;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    UI_Id key = hash_u64(id ^ (u64) modal->serial);
    f32 shown =
        modal->open
            ? ui_anim_f32_from(ui, key, APP_PROP_ENTER, 0.0f, 1.0f, ui_motion(UI_DURATION_MEDIUM))
            : ui_anim_f32(ui, key, APP_PROP_ENTER, 0.0f, ui_motion(UI_DURATION_SHORT));
    if (!modal->open && shown <= 0.0f) {
        modal->visible = false;
        return false;
    }
    // A borda ocupa espaço como o padding: o conteúdo começa a 24 dp da borda de fora.
    UI_ModalStyle style = {
        .scrim = theme->scrim,
        .box =
            {
                .width = ui_fixed(app_modal_width(app, modal)),
                .direction = UI_DIRECTION_COLUMN,
                .padding = ui_edges_all(APP_MODAL_PAD - 1.0f),
                .background = theme->card,
                .border_color = theme->border_strong,
                .border_width = 1.0f,
                .radius = ui_corners_all(APP_MODAL_RADIUS),
            },
        .top = modal->top,
        .opacity = shown,
        .offset_y = modal->open ? APP_MODAL_ENTER_Y * (1.0f - shown) : 0.0f,
        .closing = !modal->open,
    };
    *signal = ui_modal_begin(ui, id, &style);
    ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_DIALOG});
    return true;
}

static void app_modal_end(App *app) { ui_modal_end(app->ui); }

// ---- Combobox com busca ----------------------------------------------------------------------
// Um campo de texto em que se digita a busca e a lista dos itens num popover
// (docs/design-visual.md, "Campos e popups"). Fechado e sem busca, o campo mostra o escolhido: a
// lombadinha na cor da matéria, os pais em `text_muted` separados por `chevron-right` 8 (os de fora
// saem primeiro quando falta espaço; o item fica sempre) e o item em `text`. Lista: linhas de 36,
// até 8 visíveis (rola), a linha ativa com véu de 4,5 %, ✓ no escolhido. Sem busca, a árvore (recuo
// de 20 dp por nível, a raiz em SemiBold, rolada até o escolhido); digitando, os itens cujo nome
// contém a busca sem caixa nem acento, na ordem, com o trecho em SemiBold e o caminho depois.
//
// Teclado (o foco fica no campo; a linha ativa é só desenho): ↓ ou Alt+↓ abrem; ↑/↓ andam,
// PgUp/PgDn de 8 em 8, Home/End às pontas (com a lista aberta), Enter escolhe, Esc fecha (o valor
// fica), Tab fecha e segue. Digitar abre a lista filtrada. Sair do campo com uma busca não
// escolhida a descarta (texto livre não vale).

typedef struct App_ComboStyle {
    const App_ComboItem *items;
    u32 count;
    f32 width;      // dp do campo
    f32 list_width; // dp da lista (que começa no x do campo); 0 = a do campo
    Str8 placeholder;
    // A frase da busca sem resultado: prefixo + busca + sufixo ("Nenhum tópico com “", "”.").
    Str8 empty_prefix;
    Str8 empty_suffix;
    bool error;
    u32 flags; // 0 (no fluxo) ou UI_NODE_ABSOLUTE, com a posição em (x, y)
    f32 x, y;
    Str8 label; // o nome para quem não vê (o rótulo ao lado); vazio = a dica
} App_ComboStyle;

typedef struct App_ComboResult {
    UI_TextFieldResult field;
    bool chosen; // um item foi escolhido neste quadro (combo->selected mudou ou foi confirmado)
} App_ComboResult;

static void app_combo_init(App_Combo *combo, Arena *arena)
{
    *combo = (App_Combo) {.selected = -1, .active = -1};
    ui_text_edit_init(&combo->query, arena, 120, false);
}

// Os itens que a lista mostra agora: todos (sem busca) ou os que casam com a busca, com o trecho
// que casou ([match_begin, match_end) em bytes do nome). Na arena do quadro.
typedef struct App_ComboShown {
    u32 *items;
    u64 *match_begin;
    u64 *match_end;
    u32 count;
    bool searching;
} App_ComboShown;

static App_ComboShown app_combo_filter(Arena *arena, const App_Combo *combo,
                                       const App_ComboItem *items, u32 count)
{
    Str8 query = str8_trim(ui_text_edit_text(&combo->query));
    App_ComboShown shown = {
        .items = PUSH_ARRAY_NO_ZERO(arena, u32, MAX(count, 1u)),
        .match_begin = PUSH_ARRAY(arena, u64, MAX(count, 1u)),
        .match_end = PUSH_ARRAY(arena, u64, MAX(count, 1u)),
        .searching = query.len > 0,
    };
    for (u32 i = 0; i < count; i++) {
        u64 begin = 0;
        u64 end = 0;
        if (!shown.searching || str8_find_folded(items[i].label, query, &begin, &end)) {
            shown.items[shown.count] = i;
            shown.match_begin[shown.count] = begin;
            shown.match_end[shown.count] = end;
            shown.count++;
        }
    }
    return shown;
}

// Posição de `item` na lista mostrada, ou -1.
static i32 app_combo_index_of(const App_ComboShown *shown, i32 item)
{
    for (u32 i = 0; i < shown->count && item >= 0; i++) {
        if (shown->items[i] == (u32) item) {
            return (i32) i;
        }
    }
    return -1;
}

static void app_combo_close(App_Combo *combo)
{
    combo->open = false;
    combo->active = -1;
    if (combo->query.len > 0) {
        ui_text_edit_set(&combo->query, (Str8) {0});
    }
}

// As teclas da lista, tiradas do campo antes de ele as ver. Devolve true se um item foi
// escolhido (Enter).
static bool app_combo_keys(App *app, UI_Id id, App_Combo *combo, const App_ComboShown *shown)
{
    UI_State *ui = app->ui;
    i32 last = (i32) shown->count - 1;
    i32 move = 0;
    bool jump_first = false;
    bool jump_last = false;
    while (ui_key_take(ui, id, KEY_DOWN, 0) || ui_key_take(ui, id, KEY_DOWN, MOD_ALT)) {
        if (!combo->open) {
            // Aberta pelo teclado: rolada até o escolhido, que fica ativo.
            combo->open = true;
            combo->serial++;
            combo->active = MAX(0, app_combo_index_of(shown, combo->selected));
            combo->reveal = true;
        } else {
            move++;
        }
    }
    if (combo->open) {
        while (ui_key_take(ui, id, KEY_UP, 0)) {
            move--;
        }
        while (ui_key_take(ui, id, KEY_PAGE_DOWN, 0)) {
            move += (i32) APP_COMBO_VISIBLE;
        }
        while (ui_key_take(ui, id, KEY_PAGE_UP, 0)) {
            move -= (i32) APP_COMBO_VISIBLE;
        }
        jump_first = ui_key_take(ui, id, KEY_HOME, 0);
        jump_last = ui_key_take(ui, id, KEY_END, 0);
    }
    if (combo->open && last >= 0) {
        i32 active = combo->active < 0 ? 0 : combo->active + move;
        active = jump_first ? 0 : (jump_last ? last : active);
        if (active != combo->active || move != 0) {
            combo->reveal = true;
        }
        combo->active = CLAMP(active, 0, last);
    }
    if (combo->open && combo->active >= 0 && combo->active <= last &&
        ui_key_take(ui, id, KEY_ENTER, 0)) {
        combo->selected = (i32) shown->items[combo->active];
        app_combo_close(combo);
        return true;
    }
    return false;
}

// O escolhido no campo fechado: a lombadinha (fora daqui) e o caminho, os pais saindo pela
// esquerda quando não cabem. (x, width) em dp no espaço do campo.
static void app_combo_value(App *app, const App_ComboItem *item, f32 x, f32 width)
{
    const App_Theme *theme = app->theme;
    UI_TextStyle muted = app->text.field;
    muted.color = theme->text_muted;
    const UI_TextStyle *strong = &app->text.field;
    f32 baseline = app_baseline_center(app, 0.0f, APP_FIELD_HEIGHT, strong);
    f32 chevron = 18.0f; // o vão entre as partes, com o chevron de 8 no meio
    f32 needed = app_measure(strong, item->label);
    u32 first = item->parent_count;
    while (first > 0) {
        f32 part = app_measure(&muted, item->parents[first - 1]) + chevron;
        if (needed + part > width) {
            break;
        }
        needed += part;
        first--;
    }
    f32 cursor = x;
    for (u32 p = first; p < item->parent_count; p++) {
        app_text_fit(app, item->parents[p], &muted, cursor, baseline);
        cursor += app_measure(&muted, item->parents[p]);
        app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 8.0f, theme->text_muted,
                 cursor + chevron * 0.5f, APP_FIELD_HEIGHT * 0.5f);
        cursor += chevron;
    }
    app_text_box(app, item->label, strong, cursor, baseline, x + width - cursor, UI_ALIGN_START);
}

// A linha `index` da lista mostrada, de largura `width`, no fluxo do conteúdo rolável. Devolve
// true no clique.
static bool app_combo_row(App *app, App_Combo *combo, const App_ComboStyle *style,
                          const App_ComboShown *shown, u32 index, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    u32 item_index = shown->items[index];
    const App_ComboItem *item = &style->items[item_index];
    UI_Id id = ui_id_index(ui, S8("linha"), item_index);
    UI_Signal signal = ui_signal(ui, id);
    if (signal.hovered && combo->active != (i32) index) {
        combo->active = (i32) index; // o mouse também move a linha ativa (sem rolar)
    }
    bool active = combo->active == (i32) index;
    UI_Style row = {.width = ui_fixed(width), .height = ui_fixed(APP_COMBO_ROW)};
    bool clicked = false;
    UI_NODE(ui, id, UI_NODE_CLICKABLE, &row)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_OPTION,
                                        .name = item->label,
                                        .states = (i32) item_index == combo->selected
                                                      ? (u16) UI_SEM_SELECTED
                                                      : (u16) 0});
        f32 veil = active ? APP_ALPHA_HOVER : 0.0f;
        app_rect(app, 4.0f, 0.0f, width - 8.0f, APP_COMBO_ROW, app_alpha(theme->overlay, veil),
                 8.0f);
        f32 mid = APP_COMBO_ROW * 0.5f;
        if (item->color != UINT32_MAX && (shown->searching || item->level == 0)) {
            Color spine = theme->subjects[item->color % APP_SUBJECT_COLOR_COUNT];
            app_rect(app, 16.0f - APP_SPINE_WIDTH * 0.5f, mid - APP_SPINE_HEIGHT * 0.5f,
                     APP_SPINE_WIDTH, APP_SPINE_HEIGHT, spine, APP_SPINE_WIDTH * 0.5f);
        }
        f32 right = width - 40.0f; // o ✓ em width − 22
        const UI_TextStyle *regular = &app->text.combo_item;
        const UI_TextStyle *strong = &app->text.combo_strong;
        f32 baseline = app_baseline_center(app, 0.0f, APP_COMBO_ROW, regular);
        if (!shown->searching) {
            f32 x = 28.0f + (item->level > 1 ? APP_COMBO_INDENT * (f32) (item->level - 1) : 0.0f);
            app_text_box(app, item->label, item->level == 0 ? strong : regular, x, baseline,
                         right - x, UI_ALIGN_START);
        } else {
            // O nome com o trecho buscado em SemiBold e, 12 dp depois, o caminho.
            Str8 label = item->label;
            Str8 parts[3] = {
                str8_prefix(label, shown->match_begin[index]),
                str8_substr(label, shown->match_begin[index], shown->match_end[index]),
                str8_skip(label, shown->match_end[index]),
            };
            f32 x = 28.0f;
            for (u32 p = 0; p < 3 && x < right; p++) {
                const UI_TextStyle *style_part = p == 1 ? strong : regular;
                app_text_box(app, parts[p], style_part, x, baseline, right - x, UI_ALIGN_START);
                x += app_measure(style_part, parts[p]);
            }
            if (item->parent_count > 0 && x + 12.0f < right) {
                Str8List path = {0};
                for (u32 p = 0; p < item->parent_count; p++) {
                    str8_list_push(app->frame_arena, &path, item->parents[p]);
                }
                Str8 joined = str8_list_join(app->frame_arena, &path, S8(" › "));
                app_text_box(app, joined, &app->text.combo_path, x + 12.0f, baseline,
                             right - x - 12.0f, UI_ALIGN_START);
            }
        }
        if ((i32) item_index == combo->selected) {
            app_icon(app, app->icons[APP_ICON_CHECK], 12.0f, theme->text, width - 22.0f, mid);
        }
        clicked = signal.clicked;
    }
    return clicked;
}

static App_ComboResult app_combobox(App *app, UI_Id id, App_Combo *combo,
                                    const App_ComboStyle *style)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_ComboResult result = {0};
    App_ComboShown shown = app_combo_filter(app->frame_arena, combo, style->items, style->count);
    result.chosen = app_combo_keys(app, id, combo, &shown);
    bool has_value = combo->selected >= 0 && (u32) combo->selected < style->count;
    const App_ComboItem *value = has_value ? &style->items[combo->selected] : nullptr;
    bool spine = value != nullptr && value->color != UINT32_MAX;

    UI_Style frame = {
        .width = ui_fixed(style->width),
        .height = ui_fixed(APP_FIELD_HEIGHT),
        .float_offset = {style->x, style->y},
    };
    UI_NODE(ui, 0, style->flags, &frame)
    {
        App_TextField field = {
            .placeholder = has_value ? (Str8) {0} : style->placeholder,
            .width = style->width,
            .error = style->error,
            .pad_left = spine ? 24.0f : 0.0f,
            .pad_right = 32.0f,
            .semantic =
                {
                    .role = UI_ROLE_COMBOBOX,
                    .name = style->label.len > 0 ? style->label : style->placeholder,
                    .value = value != nullptr ? value->label : (Str8) {0},
                    .states = combo->open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED,
                },
        };
        result.field = app_text_field(app, id, &combo->query, &field);
        if (spine) {
            Color color = theme->subjects[value->color % APP_SUBJECT_COLOR_COUNT];
            app_rect(app, 12.0f, 12.0f, APP_SPINE_WIDTH, APP_SPINE_HEIGHT, color,
                     APP_SPINE_WIDTH * 0.5f);
        }
        // shortcut: uma composição do IME com a busca vazia aparece por cima do escolhido; resolver
        // escondendo-o se alguém compuser acentos no começo da busca.
        if (value != nullptr && combo->query.len == 0) {
            app_combo_value(app, value, 24.0f, style->width - 24.0f - 32.0f);
        }
        App_IconId chevron = combo->open ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN;
        app_icon(app, app->icons[chevron], 11.0f, theme->text_muted, style->width - 20.0f,
                 APP_FIELD_HEIGHT * 0.5f);
    }
    UI_TextFieldResult *f = &result.field;
    if (f->changed) {
        // Digitar abre a lista filtrada, com o primeiro resultado ativo.
        if (!combo->open) {
            combo->serial++;
        }
        combo->open = true;
        App_ComboShown filtered =
            app_combo_filter(app->frame_arena, combo, style->items, style->count);
        combo->active = filtered.count > 0 ? 0 : -1;
        combo->reveal = true;
        shown = filtered;
    } else if (f->signal.clicked && !combo->open) {
        combo->open = true;
        combo->serial++;
        combo->active = MAX(0, app_combo_index_of(&shown, combo->selected));
        combo->reveal = true;
    }
    if (f->focus_lost) {
        app_combo_close(combo);
    }

    // A lista, no popover, enquanto aberta ou saindo (só por alfa).
    UI_Id list = hash_u64(id ^ 0x6C697374ULL); // "list"
    UI_Id key = hash_u64(list ^ (u64) combo->serial);
    f32 shown_alpha =
        combo->open
            ? ui_anim_f32_from(ui, key, APP_PROP_ENTER, 0.0f, 1.0f, ui_motion(UI_DURATION_FAST))
            : ui_anim_f32(ui, key, APP_PROP_ENTER, 0.0f, ui_motion(UI_DURATION_FAST));
    if (shown_alpha <= 0.0f) {
        return result;
    }
    f32 width = style->list_width > 0.0f ? style->list_width : style->width;
    u32 rows = MAX(1u, MIN(shown.count, (u32) APP_COMBO_VISIBLE));
    f32 height = (f32) rows * APP_COMBO_ROW + 2.0f * APP_COMBO_PAD;
    UI_PopoverStyle popover = {
        .box =
            {
                .width = ui_fixed(width),
                .height = ui_fixed(height),
                .direction = UI_DIRECTION_COLUMN,
                .padding = {0.0f, APP_COMBO_PAD - 1.0f, 0.0f, APP_COMBO_PAD - 1.0f},
                .background = theme->card,
                .border_color = theme->border_strong,
                .border_width = 1.0f,
                .radius = ui_corners_all(APP_COMBO_RADIUS),
            },
        .anchor = ui_rect(ui, id),
        .gap = APP_COMBO_GAP,
        .margin = 8.0f,
        .opacity = shown_alpha,
        .offset_y = combo->open ? APP_COMBO_ENTER_Y * (shown_alpha - 1.0f) : 0.0f,
        .closing = !combo->open,
    };
    UI_PopoverSignal signal = ui_popover_begin(ui, list, &popover);
    UI_Id scroll = ui_id(ui, S8("rolagem"));
    f32 inner = width - 2.0f; // a borda
    UI_NODE(ui, scroll, UI_NODE_SCROLL_Y,
            &(UI_Style) {
                .width = ui_grow(1.0f), .height = ui_grow(1.0f), .direction = UI_DIRECTION_COLUMN})
    {
        if (combo->reveal && combo->open && combo->active >= 0) {
            // A linha ativa à vista, com a menor rolagem.
            UI_Scroll now = ui_scroll(ui, scroll);
            f32 row = APP_COMBO_ROW * app->scale;
            f32 top = (f32) combo->active * row;
            f32 view = rect_height(now.view);
            f32 target = now.target;
            if (top < target) {
                target = top;
            } else if (view > 0.0f && top + row > target + view) {
                target = top + row - view;
            }
            ui_scroll_to(ui, scroll, target, ui_motion(UI_DURATION_FAST));
            combo->reveal = view <= 0.0f; // sem layout ainda: tenta de novo no próximo quadro
        }
        if (shown.count == 0) {
            Str8 query = ui_text_edit_text(&combo->query);
            Str8 empty = str8_fmt(app->frame_arena, "%.*s%.*s%.*s", (int) style->empty_prefix.len,
                                  (const char *) style->empty_prefix.data, (int) query.len,
                                  (const char *) query.data, (int) style->empty_suffix.len,
                                  (const char *) style->empty_suffix.data);
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(APP_COMBO_ROW)})
            {
                const UI_TextStyle *text = &app->text.combo_empty;
                app_text_box(app, empty, text, 16.0f,
                             app_baseline_center(app, 0.0f, APP_COMBO_ROW, text), inner - 32.0f,
                             UI_ALIGN_START);
            }
        }
        for (u32 i = 0; i < shown.count; i++) {
            if (app_combo_row(app, combo, style, &shown, i, inner) && combo->open) {
                combo->selected = (i32) shown.items[i];
                app_combo_close(combo);
                result.chosen = true;
            }
        }
    }
    ui_popover_end(ui);
    if (combo->open && (signal.dismissed || signal.escape)) {
        // O campo (o chevron) e a lista já saíram abertos neste quadro: o seguinte os mostra
        // fechando (sem ele, a lista ficaria na tela até o próximo evento).
        app_combo_close(combo);
        app_request_frame(app);
    }
    return result;
}
