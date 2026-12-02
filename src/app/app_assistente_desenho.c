// app_assistente_desenho.c — o assistente de IA na tela (docs/design-visual.md, "Assistente de
// IA"): o botão no canto inferior direito (a estrela vazada num vidro com a borda verde, que surge,
// cresce no hover, afunda no clique e gira; com o selo de trabalhando, de não lido ou de
// bloqueado), o balão que nasce do botão e volta para ele (o cabeçalho, que arrasta o balão pela
// janela, com os cantos puxando de leve; a conversa; o campo do pedido com os anexos e o enviar,
// que vira parar), o balão expandido no meio da janela e o cartão de uma sugestão (o pedido pronto,
// Cancelar e Aprovar e enviar). Sem agente registrado, o balão explica e leva a Configurações. O
// vidro do balão é translúcido (as peças de dentro, menos); o clique fora dele o fecha, e fora de
// uso (a janela sem o foco) ele fica mais transparente, até o ponteiro voltar.

// O quarto de volta da estrela do botão (o hover, o balão aberto): mais longo que o hover da escala
// de propósito, o gesto da marca do assistente (docs/design-visual.md, "Movimento").
#define APP_ASSIST_SPIN_MS 640u
#define APP_ASSIST_FAB     56.0f
#define APP_ASSIST_MARGIN  24.0f
#define APP_ASSIST_RADIUS  20.0f
#define APP_ASSIST_HEAD    76.0f
#define APP_ASSIST_PAD     18.0f
#define APP_ASSIST_AVATAR  24.0f  // a estrela pequena ao lado da fala do agente
#define APP_ASSIST_WIDTH   560.0f // o balão compacto (largura e altura máximas)
#define APP_ASSIST_HEIGHT  520.0f
#define APP_ASSIST_WIDE    1240.0f // o expandido, com a conversa numa coluna de leitura
#define APP_ASSIST_READ    880.0f
#define APP_ASSIST_PULL    120.0f // dp: a esta distância de um canto, ele começa a puxar o balão
#define APP_ASSIST_SNAP    170.0f // dp: solto até aqui de um canto, o balão vai para ele
#define APP_ASSIST_IDLE    0.42f  // a opacidade do balão enquanto o dono usa o resto da tela

// Ids fixos (fora do escopo de quem chama): o teclado do app e os testes os acham.
static UI_Id app_assistant_input_id(void) { return ui_id_in(0, S8("assistente-campo")); }
static UI_Id app_assistant_fab_id(void) { return ui_id_in(0, S8("assistente-botao")); }
static UI_Id app_assistant_bubble_id(void) { return ui_id_in(0, S8("assistente-balao")); }
// A alça de arrastar: o cabeçalho do balão, por trás dos botões dele.
static UI_Id app_assistant_handle_id(void)
{
    return ui_id_in(app_assistant_bubble_id(), S8("arrastar"));
}

// ---- Curvas -------------------------------------------------------------------------------------

// Saída com um passo de 2% além do alvo e a volta (o balão que nasce do botão, o ponto que salta).
static f32 app_assist_back(f32 t)
{
    f32 u = f32_clamp(t, 0.0f, 1.0f) - 1.0f;
    return 1.0f + 1.8f * u * u * u + 0.8f * u * u;
}

// Entrada e saída cúbicas: o mesmo caminho nos dois sentidos (expandir e reduzir).
static f32 app_assist_in_out(f32 t)
{
    t = f32_clamp(t, 0.0f, 1.0f);
    if (t < 0.5f) {
        return 4.0f * t * t * t;
    }
    f32 u = 2.0f - 2.0f * t;
    return 1.0f - 0.5f * u * u * u;
}

// 0 antes de `a`, 1 depois de `b`, suave entre os dois.
static f32 app_assist_step(f32 a, f32 b, f32 x)
{
    f32 t = f32_clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// ---- Cores --------------------------------------------------------------------------------------

// O vidro do balão: translúcido, a página passa por trás.
static Color app_assistant_glass(const App_Theme *t)
{
    Color base = t->dark ? t->sidebar : t->card;
    return app_alpha(base, t->dark ? 0.78f : 0.82f);
}

// O fundo das peças de dentro (os balões da conversa, o campo, o cartão da sugestão): também
// translúcido, mas menos que o vidro (o texto fica legível sobre o que passa por trás), um degrau
// mais claro com `tint` (o véu neutro; o assistente não tem verde).
static Color app_assistant_piece(const App_Theme *t, f32 tint)
{
    Color base = app_over(t->dark ? t->sidebar : t->card, t->overlay, t->dark ? 0.045f : 0.015f);
    return app_alpha(tint > 0.0f ? app_over(base, t->overlay, tint * 0.4f) : base, 0.94f);
}

// ---- A estrela ----------------------------------------------------------------------------------

typedef struct App_Sparkle {
    Color color;
    f32 stroke;    // dp: a espessura do contorno da estrela vazada
    f32 turn;      // a fração de volta em que ela está girada
    f32 companion; // o tamanho da estrelinha cheia de companhia, no canto de cima à direita
} App_Sparkle;

// Os pontos de uma estrela de quatro pontas (os lados côncavos de uma astroide, |cos|^`sharp`: mais
// alto, mais fina a cintura; 3 é a astroide) de centro `c` e raio `r`, girada `turn` de volta (ela
// é igual a cada quarto de volta: os giros do botão terminam na mesma estrela).
static void app_sparkle_points(V2 *points, u32 count, V2 c, f32 r, f32 sharp, f32 turn)
{
    f32 ca = cosf(turn * 6.2831853f);
    f32 sa = sinf(turn * 6.2831853f);
    for (u32 i = 0; i < count; i++) {
        f32 t = (f32) i / (f32) count * 6.2831853f;
        f32 x = copysignf(powf(fabsf(cosf(t)), sharp), cosf(t));
        f32 y = copysignf(powf(fabsf(sinf(t)), sharp), sinf(t));
        points[i] = v2(c.x + r * (x * ca - y * sa), c.y + r * (x * sa + y * ca));
    }
}

// A área com sinal de um polígono fechado.
static f32 app_sparkle_area(const V2 *points, u32 count)
{
    f32 area = 0.0f;
    for (u32 i = 0; i < count; i++) {
        V2 a = points[i];
        V2 b = points[(i + 1u) % count];
        area += a.x * b.y - b.x * a.y;
    }
    return area;
}

// A marca do assistente: a estrela vazada e a estrelinha cheia ao lado, que gira ao contrário. O
// contorno da estrela é a linha do meio afastada meio traço para fora e o furo, meio traço para
// dentro, no sentido contrário: a cobertura sai exata, sem as emendas de um traço feito de pedaços
// (o rasterizador soma o que se sobrepõe). Perto das pontas, o furo dobra sobre si mesmo; a
// dobra fica dentro do traço, que continua cheio.
static void app_sparkle_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const App_Sparkle *s = data;
    TempArena scratch = scratch_begin(&b->arena, 1);
    Raster_Path path = {0};
    raster_path_begin(&path, scratch.arena, 0.0f);
    f32 side = MIN(w, h);
    f32 half = MAX(0.5f, s->stroke * b->scale * 0.5f);
    constexpr u32 N = 160u;
    V2 line[N];
    V2 normal[N];
    app_sparkle_points(line, N, v2(w * 0.45f, h * 0.55f), side * 0.46f - half - 0.5f, 3.0f,
                       s->turn);
    for (u32 i = 0; i < N; i++) {
        V2 d = v2_sub(line[(i + 1u) % N], line[(i + N - 1u) % N]);
        f32 len = sqrtf(d.x * d.x + d.y * d.y);
        normal[i] = len > 0.0f ? v2(-d.y / len, d.x / len) : v2(0.0f, 0.0f);
    }
    // O lado de fora é o que aumenta a área.
    V2 probe[N];
    for (u32 i = 0; i < N; i++) {
        probe[i] = v2_add(line[i], normal[i]);
    }
    f32 out = fabsf(app_sparkle_area(probe, N)) > fabsf(app_sparkle_area(line, N)) ? half : -half;
    for (u32 i = 0; i < N; i++) {
        V2 p = v2_add(line[i], v2_scale(normal[i], out));
        if (i == 0) {
            raster_move_to(&path, p);
        } else {
            raster_line_to(&path, p);
        }
    }
    raster_close(&path);
    for (u32 i = 0; i < N; i++) {
        V2 p = v2_sub(line[N - 1u - i], v2_scale(normal[N - 1u - i], out));
        if (i == 0) {
            raster_move_to(&path, p);
        } else {
            raster_line_to(&path, p);
        }
    }
    raster_close(&path);
    if (s->companion > 0.0f) {
        V2 small[48];
        app_sparkle_points(small, 48, v2(w * 0.85f, h * 0.16f), side * 0.13f * s->companion, 3.6f,
                           -s->turn);
        app_chart_polygon(&path, v2(0.0f, 0.0f), small, 48);
    }
    app_chart_mask(b, ops, &path, (Rect) {0.0f, 0.0f, w, h}, s->color);
    scratch_end(scratch);
}

// A estrela no nó atual: um nó anônimo que deixa o clique passar, pintado do cache `cache` (um por
// papel: o botão, o cabeçalho, os avatares, que dividem o mesmo).
static void app_sparkle(App *app, const char *cache, f32 x, f32 y, f32 size, const App_Sparkle *s)
{
    u64 hash = hash_str8((Str8) {.data = (const u8 *) s, .len = sizeof *s}, 0);
    app_canvas_node(app, 0, ui_id_in(0, str8_cstr(cache)), 0, hash, x, y, size, size,
                    app_sparkle_paint, s);
}

// O ladrilho da estrela (o cabeçalho, o avatar das respostas).
static void app_sparkle_tile(App *app, const char *cache, f32 x, f32 y, f32 size)
{
    const App_Theme *t = app->theme;
    app_outline_rect(app, x, y, size, size, app_assistant_piece(t, t->dark ? 0.12f : 0.08f),
                     t->border_strong, size * 0.28f);
    f32 inner = floorf(size * 0.66f);
    app_sparkle(app, cache, x + floorf((size - inner) * 0.5f), y + floorf((size - inner) * 0.5f),
                inner,
                &(App_Sparkle) {
                    .color = t->text, .stroke = size >= 40.0f ? 2.2f : 1.6f, .companion = 1.0f});
}

// ---- O botão ------------------------------------------------------------------------------------

// O chamado do botão (app_assistant_call): um pulso de APP_ASSIST_PULSE_US a cada
// APP_ASSIST_CALL_US, contados do começo do chamado. No pulso, a onda sai da borda e some, a
// estrela salta e dá um quarto de volta; na pausa o app não desenha (acorda no pulso seguinte).
#define APP_ASSIST_CALL_US  2600000u
#define APP_ASSIST_PULSE_US 1300000u

// A fase do pulso do chamado agora: 0 a 1 durante o pulso, -1 na pausa (e pede o quadro, ou o
// despertar do pulso seguinte).
static f32 app_assistant_call_phase(App *app)
{
    const App_Assistant *s = &app->assistant;
    u64 since = app->time_us > s->calling_since_us ? app->time_us - s->calling_since_us : 0;
    u64 t = since % APP_ASSIST_CALL_US;
    if (t < APP_ASSIST_PULSE_US) {
        app_request_frame(app);
        return (f32) t / (f32) APP_ASSIST_PULSE_US;
    }
    app_wake_at(app, app->time_us + (APP_ASSIST_CALL_US - t));
    return -1.0f;
}

// O botão do canto: abre e fecha o balão (o balão esmaecido, ele traz de volta). No hover cresce,
// sobe e brilha; no clique afunda; a estrela gira um quarto
// de volta a cada mudança (a mesma estrela, viva) e, com o agente trabalhando, gira e pausa.
// Chamando (um pedido pronto espera o clique), pulsa com o ponto no canto. Mais alto nas telas com
// um rodapé preso ao pé.
static void app_assistant_fab(App *app, f32 lift)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_Id id = app_assistant_fab_id();
    UI_Signal signal = ui_signal(ui, id);
    bool busy = app_assistant_busy(app);
    f32 hover = ui_anim_f32(ui, id, APP_PROP_HOVER, signal.hovered ? 1.0f : 0.0f,
                            ui_motion(signal.hovered ? UI_DURATION_SHORT : UI_DURATION_LONG));
    f32 press = ui_anim_f32(ui, id, APP_PROP_PRESS, signal.pressed ? 1.0f : 0.0f,
                            ui_motion(signal.pressed ? 70u : UI_DURATION_LONG));
    f32 lit =
        ui_anim_f32(ui, id, APP_PROP_FILL, s->open ? 1.0f : 0.0f, ui_motion(UI_DURATION_LONG));
    f32 turn = ui_anim_f32(ui, id, APP_PROP_SPIN,
                           0.25f * (f32) ((signal.hovered ? 1 : 0) + (s->open ? 1 : 0)),
                           ui_motion(APP_ASSIST_SPIN_MS));
    f32 work = ui_anim_f32(ui, id, APP_PROP_BUSY, busy ? 1.0f : 0.0f, ui_motion(UI_DURATION_LONG));
    bool calling = s->calling && !s->open && s->suggestion.active && !busy;
    f32 call =
        ui_anim_f32(ui, id, APP_PROP_CALL, calling ? 1.0f : 0.0f, ui_motion(UI_DURATION_LONG));
    f32 wave = -1.0f; // a fase do pulso (-1: sem pulso agora)
    if (calling && app_attention(app, s->calling_since_us)) {
        wave = app_assistant_call_phase(app);
    }
    f32 hop = 0.0f;
    if (wave >= 0.0f) {
        // O salto no começo do pulso (a primeira metade dele) e o quarto de volta inteiro.
        f32 early = MIN(1.0f, wave * 2.0f);
        hop = call * sinf(early * 3.14159265f);
        turn += call * 0.25f * app_assist_in_out(wave);
    }
    if (work > 0.0f && !app->state.reduce_motion) {
        // Trabalhando: um quarto de volta em 0,8 s e uma pausa, a cada 1,4 s (a estrela tem quatro
        // pontas: a volta seguinte começa onde a anterior parou).
        f32 phase = (f32) (app->time_us % 1400000u) / 1400000.0f;
        turn += work * 0.25f * app_assist_in_out(phase / 0.57f);
        app_request_spin(app);
    }
    // A meio de cada giro, a estrela se encolhe e a estrelinha brilha: uma torção, não um quadrado.
    f32 spin = turn * 4.0f - floorf(turn * 4.0f);
    f32 pulse = 4.0f * spin * (1.0f - spin);
    f32 scale = 1.0f + 0.06f * hover - 0.08f * press + 0.10f * hop;
    f32 size = APP_ASSIST_FAB * scale;
    f32 x = (APP_ASSIST_FAB - size) * 0.5f;
    f32 y = x - 2.0f * hover * (1.0f - press);
    f32 radius = 18.0f * scale;
    Color base = t->dark ? t->sidebar : t->card;
    UI_Style anchor = {
        .width = ui_fixed(APP_ASSIST_FAB),
        .height = ui_fixed(APP_ASSIST_FAB),
        .float_align_x = UI_ALIGN_END,
        .float_align_y = UI_ALIGN_END,
        .float_offset = {-APP_ASSIST_MARGIN, -(APP_ASSIST_MARGIN + lift)},
    };
    UI_Style face = app_place(x, y, size, size);
    UI_Style body = app_place(0.0f, 0.0f, size, size);
    body.radius = ui_corners_all(radius);
    // Neutro: a superfície, a borda `border_strong` e a estrela `text_muted`, acesos no hover; o
    // sálvia só quando ele chama atenção ou trabalha.
    body.background = app_over(base, t->overlay, 0.03f * hover + 0.05f * lit);
    body.border_color = color_mix(t->border_strong, t->text_muted, MAX(hover, lit));
    body.border_width = 1.2f;
    UI_NODE(ui, id, UI_NODE_FLOATING | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &anchor)
    {
        // O que o ponto e os estados querem dizer, também para quem não vê.
        Str8 about = s->unread                   ? S8("Resposta não lida")
                     : calling                   ? S8("Sugestão para preparar o dia")
                     : app_assistant_locked(app) ? S8("Sem agente configurado")
                                                 : (Str8) {0};
        ui_semantic(
            ui, &(UI_Semantic) {
                    .role = UI_ROLE_BUTTON,
                    .name = S8("Assistente de IA"),
                    .states = (u16) ((s->open ? (u32) UI_SEM_EXPANDED : (u32) UI_SEM_COLLAPSED) |
                                     (busy ? (u32) UI_SEM_BUSY : 0u)),
                    .description = about,
                });
        if (wave >= 0.0f) {
            // A onda: um contorno que sai da borda do botão, cresce e some.
            f32 grow = 20.0f * app_assist_in_out(wave);
            f32 fade = (1.0f - wave) * (1.0f - wave);
            UI_Style ring =
                app_place(-grow, -grow, APP_ASSIST_FAB + 2.0f * grow, APP_ASSIST_FAB + 2.0f * grow);
            ring.radius = ui_corners_all(18.0f + grow);
            ring.border_color = app_alpha(t->info, 0.75f * fade * call);
            ring.border_width = 2.0f;
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &ring) {}
        }
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &face)
        {
            f32 calling_glow = call * (wave >= 0.0f ? 1.0f - wave : 0.0f) + 0.4f * call;
            if (calling_glow > 0.0f) {
                app_notif_glow(app, size, size, radius, t->info,
                               0.9f * calling_glow * (t->dark ? 1.0f : 0.6f));
            }
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &body) {}
            f32 star = floorf(34.0f * scale * (1.0f - 0.16f * pulse));
            app_sparkle(app, "assistente-estrela-botao", floorf((size - star) * 0.5f),
                        floorf((size - star) * 0.5f), star,
                        &(App_Sparkle) {.color = color_mix(t->text_muted, t->text, MAX(hover, lit)),
                                        .stroke = 2.4f,
                                        .turn = turn,
                                        .companion = 1.0f + 0.6f * pulse});
        }
        // O selo: trabalhando (os pontos girando), não lido (o ponto verde, que salta), bloqueado
        // (o cadeado).
        f32 dot = app_assist_back(
            ui_anim_f32(ui, id, APP_PROP_CHECK_SCALE, (s->unread || calling) && !busy ? 1.0f : 0.0f,
                        (UI_Motion) {.duration_ms = 420, .curve = UI_CURVE_LINEAR}));
        // Sem agente, nenhum selo (o balão diz: o cadeado parecia impedimento); na fila, o ponto
        // parado (esperar não é processar).
        if (app_assistant_running(app)) {
            app_rect(app, APP_ASSIST_FAB - 18.0f, -6.0f, 24.0f, 24.0f, base, 12.0f);
            app_notif_spinner(app, APP_ASSIST_FAB - 6.0f, 6.0f, 7.0f, t->info);
        } else if (busy) {
            app_rect(app, APP_ASSIST_FAB - 10.0f, 0.0f, 10.0f, 10.0f, t->text_muted, 5.0f);
        } else if (dot > 0.0f) {
            f32 d = 14.0f * dot;
            app_rect(app, APP_ASSIST_FAB - 5.0f - d * 0.5f, 5.0f - d * 0.5f, d, d, t->info,
                     d * 0.5f);
        }
        app_tip(app, id, signal.hovered && !s->open, APP_TIP_ABOVE, APP_ASSIST_FAB, APP_ASSIST_FAB,
                8.0f,
                s->unread ? S8("Assistente de IA · resposta não lida")
                : calling ? S8("O agente tem uma sugestão")
                          : S8("Assistente de IA"),
                S8("Ctrl+J"));
    }
    if (signal.clicked) {
        if (s->revive) {
            s->focus_input = true; // o balão esmaecido volta, sem fechar
            app_request_frame(app);
        } else {
            app_assistant_set_open(app, !s->open);
        }
        s->revive = false;
    }
}

// ---- O botão "Pedir ao agente" das telas --------------------------------------------------------

// O botão das telas que abre o assistente com um pedido pronto: a estrela (que gira um quarto de
// volta no hover, como a do botão do canto) e o rótulo, no verde, com o véu e a borda verdes.
static UI_Signal app_assistant_ask_button(App *app, Str8 key, Str8 label)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_Id id = ui_id_in(
        0, str8_fmt(app->frame_arena, "pedir-agente/%.*s", (int) key.len, (const char *) key.data));
    UI_Signal s = ui_signal(ui, id);
    UI_TextStyle text = app_text_style(app->fonts.semibold, 13.0f, t->text);
    f32 w = 14.0f + 16.0f + 9.0f + app_measure(&text, label) + 16.0f;
    UI_Style box = {
        .width = ui_fixed(w),
        .height = ui_fixed(36.0f),
        .radius = ui_corners_all(APP_BUTTON_RADIUS),
        .background = ui_anim_color(ui, id, APP_PROP_BACKGROUND,
                                    app_alpha(t->overlay, s.hovered ? APP_ALPHA_HOVER : 0.0f),
                                    app_hover_motion(s.hovered)),
        .border_color = t->border_strong,
        .border_width = 1.0f,
    };
    f32 turn =
        ui_anim_f32(ui, id, APP_PROP_SPIN, s.hovered ? 0.25f : 0.0f, ui_motion(APP_ASSIST_SPIN_MS));
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = label});
        app_sparkle(app, "assistente-estrela-pedir", 13.0f, 10.0f, 16.0f,
                    &(App_Sparkle) {
                        .color = t->text_muted, .stroke = 1.5f, .turn = turn, .companion = 1.0f});
        app_text_fit(app, label, &text, 14.0f + 16.0f + 9.0f,
                     app_baseline_center(app, 0.0f, 36.0f, &text));
    }
    return s;
}

// ---- A conversa ---------------------------------------------------------------------------------

// A hora de um pedido: "10:30" hoje, "23/11 10:30" antes.
static Str8 app_assistant_when(App *app, Str8 at)
{
    if (at.len < 16) {
        return (Str8) {0};
    }
    Str8 clock = str8_skip(str8_prefix(at, 16), 11);
    Str8 now = app_now_iso(app);
    if (now.len >= 10 && str8_equal(str8_prefix(now, 10), str8_prefix(at, 10))) {
        return clock;
    }
    return str8_fmt(app->frame_arena, "%.2s/%.2s %.*s", (const char *) at.data + 8,
                    (const char *) at.data + 5, (int) clock.len, (const char *) clock.data);
}

// O pedido do dono, à direita: o texto em várias linhas num balão neutro, e a hora embaixo.
static void app_assistant_user(App *app, const Db_AssistantTurn *turn, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_TextStyle text = app_text_style(app->fonts.regular, 14.0f, t->text);
    text.wrap = UI_WRAP_WORDS;
    text.ellipsis = false;
    UI_NODE(ui, ui_id_index(ui, S8("fala-dono"), (u64) turn->id), 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = UI_DIRECTION_COLUMN,
                         .align_x = UI_ALIGN_END,
                         .gap = 5.0f})
    {
        // As falas agrupadas por autor para o leitor de tela.
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_GROUP, .name = S8("Você")});
        UI_Style box = {
            // A largura do texto, até 82% da conversa (aí ele quebra as linhas).
            .width = (UI_Size) {.kind = UI_SIZE_FIT, .max = floorf(width * 0.82f)},
            .padding = {.left = 14.0f, .right = 14.0f, .top = 9.0f, .bottom = 10.0f},
            .background = app_assistant_piece(t, t->dark ? 0.20f : 0.12f),
            .border_color = t->border_strong,
            .border_width = 1.0f,
            .radius = (UI_Corners) {.top_left = 14.0f,
                                    .top_right = 14.0f,
                                    .bottom_left = 14.0f,
                                    .bottom_right = 4.0f},
        };
        UI_NODE(ui, 0, 0, &box) { ui_text(ui, turn->request, &text); }
        Str8 when = app_assistant_when(app, turn->created_at);
        if (when.len > 0) {
            UI_TextStyle meta = app_text_style(app->fonts.regular, APP_TYPE_CAPTION, t->text_faint);
            UI_NODE(ui, 0, 0, &(UI_Style) {.padding = {.right = 4.0f}})
            {
                ui_text(ui, when, &meta);
            }
        }
    }
}

// O passo do agente como o dono o entende, pelo resultado ("Rodou: mentoria-agente resumo" punha o
// terminal na tela): as operações da ferramenta pelo que consultam ou gravam, os arquivos pelo
// nome, um comando qualquer como comando. O texto técnico fica no banco.
static Str8 app_assistant_step_text(App *app, Str8 text)
{
    static const struct {
        const char *op;
        const char *human;
    } ops[] = {
        {"resumo", "Consultou o resumo do estudo"},
        {"topicos", "Consultou os tópicos do edital"},
        {"questoes", "Consultou as questões"},
        {"desempenho", "Consultou o desempenho"},
        {"atividade", "Consultou a atividade de estudo"},
        {"mudancas", "Conferiu as mudanças recentes"},
        {"sql", "Consultou os dados do app"},
        {"plano", "Consultou o plano"},
        {"dia", "Mexeu no plano do dia"},
        {"bloco", "Mexeu num bloco do plano"},
        {"validar", "Conferiu um arquivo antes de gravar"},
        {"importar", "Gravou no app"},
        {"notas", "Consultou as notas"},
        {"materiais", "Consultou os materiais"},
    };
    u64 colon = str8_find(text, S8(": "), 0);
    Str8 verb = colon < text.len ? str8_prefix(text, colon) : text;
    Str8 detail = colon < text.len ? str8_trim(str8_skip(text, colon + 2u)) : (Str8) {0};
    u64 tool = str8_find(detail, S8("mentoria-agente"), 0);
    bool mcp = str8_starts_with(verb, S8("mcp__mentoria__"));
    if (mcp || (str8_equal(verb, S8("Rodou")) && tool < detail.len)) {
        Str8 rest = mcp ? str8_skip(verb, 15) : str8_trim(str8_skip(detail, tool + 15u));
        u64 end = 0;
        while (end < rest.len && rest.data[end] != ' ' && rest.data[end] != '_') {
            end++;
        }
        Str8 name = str8_prefix(rest, end);
        for (u32 i = 0; i < ARRAY_COUNT(ops); i++) {
            if (str8_equal(name, str8_cstr(ops[i].op))) {
                return str8_cstr(ops[i].human);
            }
        }
        return S8("Usou o MentorIA");
    }
    if (str8_equal(verb, S8("Rodou"))) {
        return S8("Rodou um comando");
    }
    if ((str8_equal(verb, S8("Leu")) || str8_equal(verb, S8("Escreveu")) ||
         str8_equal(verb, S8("Editou"))) &&
        detail.len > 0) {
        u64 slash = detail.len;
        while (slash > 0 && detail.data[slash - 1] != '/' && detail.data[slash - 1] != '\\') {
            slash--;
        }
        Str8 file = str8_skip(detail, slash);
        return str8_fmt(app->frame_arena, "%.*s %.*s", (int) verb.len, (const char *) verb.data,
                        (int) file.len, (const char *) file.data);
    }
    if (str8_equal(verb, S8("Procurou"))) {
        return S8("Procurou nos arquivos");
    }
    if (str8_equal(verb, S8("Listou"))) {
        return S8("Listou arquivos");
    }
    if (str8_equal(verb, S8("Abriu"))) {
        return S8("Abriu uma página da web");
    }
    if (str8_equal(verb, S8("Delegou"))) {
        return S8("Delegou parte do trabalho");
    }
    if (str8_starts_with(verb, S8("mcp__"))) {
        return S8("Usou uma ferramenta");
    }
    return str8_equal(verb, S8("Buscou na web")) ? text : verb;
}

// Uma linha do que o agente fez: o ícone e o texto (o passo pelo resultado, numa linha, apagado; o
// aviso em âmbar e o erro em vermelho, em várias linhas).
static void app_assistant_step_row(App *app, Db_EventKind kind, Str8 text, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    Color tone = kind == DB_EVENT_AVISO  ? t->warn
                 : kind == DB_EVENT_ERRO ? t->danger
                                         : t->text_muted;
    App_Icon icon = kind == DB_EVENT_AVISO  ? app->icons[APP_ICON_TRIANGLE_EXCLAMATION]
                    : kind == DB_EVENT_ERRO ? app->icons[APP_ICON_CIRCLE_XMARK]
                                            : app->icons[APP_ICON_CHECK];
    bool step = kind == DB_EVENT_FERRAMENTA;
    UI_TextStyle style = app_text_style(app->fonts.regular, APP_TYPE_META, tone);
    style.wrap = step ? UI_WRAP_NONE : UI_WRAP_WORDS;
    style.ellipsis = step;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = UI_DIRECTION_ROW,
                         .gap = 8.0f,
                         .padding = {.top = 2.0f, .bottom = 2.0f}})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(14.0f), .height = ui_fixed(18.0f)})
        {
            app_icon(app, icon, 11.0f, tone, 7.0f, 9.5f);
        }
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width - 22.0f)})
        {
            ui_text(ui, step ? app_assistant_step_text(app, text) : text, &style);
        }
    }
}

// A linha do andamento enquanto o pedido está aberto, embaixo do que já chegou (ela sumia quando o
// agente começava a falar): "Trabalhando… 0:42 · Consultou o plano", com os pontos girando; na
// fila, "Aguardando o início…", parada (esperar não é processar).
static void app_assistant_working(App *app, const Db_AssistantTurn *turn, Str8 last_step, f32 width)
{
    const App_Theme *t = app->theme;
    bool queued = turn->state == DB_TURN_FILA;
    Str8 label = queued ? S8("Aguardando o início…") : S8("Trabalhando…");
    i64 started = app_iso_seconds(turn->started_at.len > 0 ? turn->started_at : turn->created_at);
    i64 now = app_iso_seconds(app_now_iso(app));
    if (!queued && started >= 0 && now >= started) {
        i64 elapsed = now - started;
        label = str8_fmt(app->frame_arena, "%.*s %lld:%02lld", (int) label.len, label.data,
                         (long long) (elapsed / 60), (long long) (elapsed % 60));
    }
    if (!queued && last_step.len > 0) {
        Str8 step = app_assistant_step_text(app, last_step);
        label = str8_fmt(app->frame_arena, "%.*s · %.*s", (int) label.len, label.data,
                         (int) step.len, step.data);
    }
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(24.0f)})
    {
        if (queued) {
            app_rect(app, 5.0f, 9.0f, 6.0f, 6.0f, t->text_faint, 3.0f);
        } else {
            app_notif_spinner(app, 9.0f, 12.0f, 7.0f, t->info);
        }
        UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_META, t->text_muted);
        app_text_box(app, label, &style, 22.0f, app_baseline_center(app, 0.0f, 24.0f, &style),
                     width - 22.0f, UI_ALIGN_START);
    }
    if (!queued) {
        app_wake_at(app, app->time_us + 1000000u); // o relógio do rótulo (o anel pede o resto)
    }
}

// A fala do agente: sem a cauda nem o ladrilho do avatar (o lugar à esquerda já diz quem fala), a
// superfície interna sustenta a leitura sobre o vidro.
static UI_Style app_assistant_said(const App_Theme *t, f32 width)
{
    return (UI_Style) {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .gap = 8.0f,
        .padding = {.left = 14.0f, .right = 14.0f, .top = 10.0f, .bottom = 11.0f},
        .background = app_assistant_piece(t, 0.0f),
        .border_color = app_alpha(t->overlay, t->dark ? 0.06f : 0.08f),
        .border_width = 1.0f,
        .radius = ui_corners_all(14.0f),
    };
}

// A estrela pequena, sem ladrilho, no começo da fala do agente.
static void app_assistant_avatar(App *app)
{
    UI_NODE(
        app->ui, 0, 0,
        &(UI_Style) {.width = ui_fixed(APP_ASSIST_AVATAR), .height = ui_fixed(APP_ASSIST_AVATAR)})
    {
        app_sparkle(
            app, "assistente-estrela-avatar", 2.0f, 6.0f, APP_ASSIST_AVATAR - 4.0f,
            &(App_Sparkle) {.color = app->theme->text_muted, .stroke = 1.5f, .companion = 1.0f});
    }
}

// "Ver atividade" de um pedido: os passos do agente (o que ele consultou e gravou, os avisos dele),
// recolhidos embaixo da resposta; abertos, um por linha, na ordem.
static void app_assistant_activity_toggle(App *app, const Db_AssistantTurn *turn, u32 steps,
                                          f32 width)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    bool open = s->activity_turn == turn->id;
    Str8 label = open ? S8("Esconder a atividade")
                      : str8_fmt(app->frame_arena, "Ver a atividade (%u %s)", steps,
                                 steps == 1 ? "passo" : "passos");
    f32 w = MIN(width, app_measure(&app->text.button_small, label) + 32.0f + 14.0f);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(30.0f)})
    {
        App_Button button = {
            .kind = APP_BUTTON_GHOST,
            .icon = open ? app->icons[APP_ICON_CHEVRON_UP] : app->icons[APP_ICON_CHEVRON_DOWN],
            .icon_size = 10.0f,
            .icon_after = true,
            .label = label,
            .text = &app->text.button_small,
            .box = app_place(-8.0f, 0.0f, w, 30.0f),
            .flags = UI_NODE_ABSOLUTE,
        };
        button.box.radius = ui_corners_all(8.0f);
        if (app_button(app, ui_id_index(ui, S8("atividade"), (u64) turn->id), &button).clicked) {
            s->activity_turn = open ? 0 : turn->id;
            app_request_frame(app);
        }
    }
}

// Um trecho de `text` (o começo ou o fim, até 60 bytes, num limite de caractere) para conferir se
// ele aparece noutro texto.
static Str8 app_assistant_probe(Str8 text, bool tail)
{
    text = str8_trim(text);
    if (text.len <= 60u) {
        return text;
    }
    u64 at = tail ? text.len - 60u : 60u;
    while (at > 0 && at < text.len && (text.data[at] & 0xC0u) == 0x80u) {
        at += tail ? 1u : (u64) -1;
    }
    return tail ? str8_skip(text, at) : str8_prefix(text, at);
}

// A resposta do agente a um pedido: a estrela e, ao lado, a fala (o texto em markdown como leitura
// principal), a atividade recolhida, o andamento enquanto roda e o fim sempre dito: o erro (com
// "Tentar de novo") ou "Interrompido por você" (o motivo de um erro sumia quando o agente já tinha
// escrito algo).
static void app_assistant_reply(App *app, const Db_AssistantTurn *turn, f32 width, UI_Id scroll)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    f32 column = width - APP_ASSIST_AVATAR - 8.0f;
    f32 inner = column - 28.0f;
    bool running = turn->state == DB_TURN_FILA || turn->state == DB_TURN_RODANDO;
    bool ended = turn->state == DB_TURN_ERRO || turn->state == DB_TURN_CANCELADO;
    bool answered = turn->state == DB_TURN_CONCLUIDO && turn->answer.len > 0;
    if (turn->event_count == 0 && !running && !ended && !answered) {
        return;
    }
    u32 steps = 0;
    bool texts = false;
    bool error_event = false;
    Str8 last_step = {0};
    for (u32 e = 0; e < turn->event_count; e++) {
        const Db_AssistantEvent *event = &s->view.events[turn->first_event + e];
        texts = texts || event->kind == DB_EVENT_TEXTO;
        error_event = error_event || event->kind == DB_EVENT_ERRO;
        if (event->kind == DB_EVENT_FERRAMENTA || event->kind == DB_EVENT_AVISO) {
            steps++;
            if (event->kind == DB_EVENT_FERRAMENTA) {
                last_step = event->text;
            }
        }
    }
    // A resposta final gravada que os pedaços não trazem (um lote recusado no meio, réplica 20b):
    // quando ela já contém o começo da fala (o Codex e o Gemini guardam a fala inteira), ela entra
    // no lugar dos pedaços; quando é só a conclusão (o Claude), entra depois deles.
    bool lost = false;
    bool whole = false;
    if (answered && texts) {
        Str8List spoken = {0};
        Str8 first = {0};
        for (u32 e = 0; e < turn->event_count; e++) {
            const Db_AssistantEvent *event = &s->view.events[turn->first_event + e];
            if (event->kind == DB_EVENT_TEXTO) {
                first = first.len > 0 ? first : event->text;
                str8_list_push(app->frame_arena, &spoken, event->text);
            }
        }
        Str8 said = str8_list_join(app->frame_arena, &spoken, S8("\n"));
        lost = str8_find(said, app_assistant_probe(turn->answer, true), 0) >= said.len;
        whole = lost &&
                str8_find(turn->answer, app_assistant_probe(first, false), 0) < turn->answer.len;
    }
    bool open = s->activity_turn == turn->id;
    UI_Style row = {.width = ui_fixed(width), .direction = UI_DIRECTION_ROW, .gap = 8.0f};
    UI_Style card = app_assistant_said(app->theme, column);
    UI_NODE(ui, ui_id_index(ui, S8("fala-agente"), (u64) turn->id), 0, &row)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_GROUP, .name = S8("Assistente")});
        app_assistant_avatar(app);
        UI_NODE(ui, 0, 0, &card)
        {
            for (u32 e = 0; e < turn->event_count; e++) {
                const Db_AssistantEvent *event = &s->view.events[turn->first_event + e];
                if (event->kind == DB_EVENT_TEXTO && whole) {
                    continue; // a resposta inteira, embaixo, no lugar dos pedaços
                }
                if (event->kind == DB_EVENT_TEXTO) {
                    App_Doc *doc = app_assistant_doc(app, event->id);
                    if (doc != nullptr) {
                        UI_Id id = ui_id_index(ui, S8("texto"), (u64) event->id);
                        (void) app_doc_view(app, doc, id, inner, scroll);
                    } else {
                        // Mais velho que os textos compostos (APP_ASSIST_DOCS): o texto simples.
                        UI_TextStyle plain =
                            app_text_style(app->fonts.regular, APP_TYPE_BODY, app->theme->text);
                        plain.wrap = UI_WRAP_WORDS;
                        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
                        {
                            ui_text(ui, event->text, &plain);
                        }
                    }
                } else if (event->kind == DB_EVENT_ERRO || open) {
                    app_assistant_step_row(app, event->kind, event->text, inner);
                }
            }
            // A resposta final gravada sem os pedaços (uma gravação dos eventos recusada no meio):
            // o texto dela, para a fala não ficar vazia.
            if ((!texts || lost) && answered) {
                UI_TextStyle plain =
                    app_text_style(app->fonts.regular, APP_TYPE_BODY, app->theme->text);
                plain.wrap = UI_WRAP_WORDS;
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
                {
                    ui_text(ui, turn->answer, &plain);
                }
            }
            if (steps > 0) {
                app_assistant_activity_toggle(app, turn, steps, inner);
            }
            if (running) {
                app_assistant_working(app, turn, last_step, inner);
            } else if (turn->state == DB_TURN_CANCELADO) {
                app_assistant_step_row(app, DB_EVENT_FERRAMENTA, S8("Interrompido por você"),
                                       inner);
            } else if (turn->state == DB_TURN_ERRO) {
                if (!error_event) {
                    app_assistant_step_row(app, DB_EVENT_ERRO, turn->error, inner);
                }
                bool latest =
                    s->view.turn_count > 0 && s->view.turns[s->view.turn_count - 1].id == turn->id;
                if (latest) {
                    Str8 label = S8("Tentar de novo");
                    f32 w = app_measure(&app->text.button_small, label) + 32.0f + 13.0f + 8.0f;
                    UI_NODE(ui, 0, 0,
                            &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(34.0f)})
                    {
                        App_Button retry = {
                            .kind = APP_BUTTON_SECONDARY,
                            .icon = app->icons[APP_ICON_UNDO],
                            .icon_size = 12.0f,
                            .label = label,
                            .text = &app->text.button_small,
                            .box = app_place(0.0f, 2.0f, w, 32.0f),
                            .flags = UI_NODE_ABSOLUTE,
                        };
                        retry.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
                        if (app_button(app, ui_id_index(ui, S8("repetir"), (u64) turn->id), &retry)
                                .clicked &&
                            !app_assistant_busy(app)) {
                            (void) app_assistant_retry(app, turn);
                        }
                    }
                }
            }
        }
    }
}

// A conversa vazia: uma orientação curta, sem uma fala inventada do agente. O chat é livre: os
// pedidos prontos vêm dos botões "Pedir ao agente" das telas.
static void app_assistant_empty(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .direction = UI_DIRECTION_COLUMN,
                         .gap = 6.0f,
                         .padding = {.top = 8.0f, .left = 2.0f}})
    {
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, t->text);
        ui_text(ui, S8("Peça ajuda com o seu estudo"), &title);
        UI_TextStyle text = app_text_style(app->fonts.regular, APP_TYPE_BODY, t->text_muted);
        text.wrap = UI_WRAP_WORDS;
        text.ellipsis = false;
        ui_text(ui,
                S8("As revisões de amanhã, a explicação de um assunto, novas questões: o agente lê "
                   "o seu estudo e responde aqui."),
                &text);
    }
}

// ---- O balão ------------------------------------------------------------------------------------

// O estado do agente no cabeçalho, com um significado só: "Disponível" (neutro: parado não é
// processar), "Aguardando início" (neutro: a fila é espera), "Trabalhando" (`info`); sem agente,
// nenhum (o corpo diz).
static Str8 app_assistant_state(App *app, Color *tone)
{
    const App_Theme *t = app->theme;
    *tone = t->text_muted;
    if (app_assistant_running(app)) {
        *tone = t->info;
        return S8("Trabalhando");
    }
    return app_assistant_busy(app) ? S8("Aguardando início") : S8("Disponível");
}

// O cabeçalho: a alça (arrasta o balão; dois cliques expandem ou reduzem a conversa), o ladrilho, o
// título com o estado, o agente e o modelo; nova conversa, expandir e, depois de um traço, fechar.
// Os botões ficam com o lugar deles primeiro: o estado que não cabe ao lado do título desce para a
// linha do agente (no balão estreito, a pílula passava por baixo dos botões). Com o pedido pronto:
// o ladrilho, um traço e o título numa linha só, e só o fechar.
static void app_assistant_head(App *app, f32 width)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    Color rule = app_alpha(t->overlay, t->dark ? 0.14f : 0.16f);
    bool locked = app_assistant_locked(app);
    bool card = s->card && !locked;
    bool busy = app_assistant_busy(app);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_ASSIST_HEAD)})
    {
        // Por trás de tudo: os botões ficam por cima dela.
        UI_Id grip_id = app_assistant_handle_id();
        UI_Signal grip = ui_signal(ui, grip_id);
        UI_Style grip_box = app_place(0.0f, 0.0f, width, APP_ASSIST_HEAD);
        UI_NODE(ui, grip_id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW, &grip_box) {}
        if (grip.clicked && !s->drag_moved && !card && !locked) {
            if (s->grip_click_us != 0 && app->time_us - s->grip_click_us <= 400000u) {
                s->expanded = !s->expanded; // a leitura fica onde está
                s->grip_click_us = 0;
            } else {
                s->grip_click_us = app->time_us;
            }
        }
        if (grip.clicked) {
            s->drag_moved = false; // o clique que terminou um arrasto não conta para o próximo
        }
        f32 mid = 15.0f + 23.0f; // o meio do ladrilho
        app_sparkle_tile(app, "assistente-estrela-cabecalho", APP_ASSIST_PAD, 15.0f, 46.0f);
        f32 x = APP_ASSIST_PAD + 46.0f + 14.0f;
        if (card) {
            app_rect(app, x, mid - 13.0f, 1.0f, 26.0f, rule, 0.0f);
            x += 15.0f;
        }
        // Os botões à direita: fechar, o traço, expandir e nova conversa.
        f32 right = width - APP_ASSIST_PAD + 4.0f;
        struct {
            const char *key;
            App_Icon icon;
            Str8 tip;
            Str8 hint;
            bool show;
            bool disabled;
        } buttons[] = {
            {"fechar", app->icons[APP_ICON_XMARK], S8("Fechar"), S8("Esc"), true, false},
            {"expandir",
             s->expanded ? app_icon_for_name(app, S8("down-left-and-up-right-to-center"))
                         : app->icons[APP_ICON_EXPAND],
             s->expanded ? S8("Reduzir") : S8("Expandir"), S8("Dois cliques no topo"),
             !card && !locked, false},
            // Com um pedido aberto, a conversa nova espera (desabilitado de verdade).
            {"nova", app->icons[APP_ICON_PEN_TO_SQUARE],
             busy ? S8("Nova conversa: espere o pedido terminar")
                  : S8("Nova conversa (esta fica no histórico)"),
             (Str8) {0}, !locked && !card && s->view.turn_count > 0, busy},
        };
        for (u32 i = 0; i < ARRAY_COUNT(buttons); i++) {
            if (!buttons[i].show) {
                continue;
            }
            App_Button button = {
                .kind = APP_BUTTON_GHOST,
                .icon = buttons[i].icon,
                .icon_size = 13.0f,
                .box = app_place(right - 32.0f, mid - 16.0f, 32.0f, 32.0f),
                .flags = UI_NODE_ABSOLUTE | (buttons[i].disabled ? UI_NODE_DISABLED : 0u),
                .tip = buttons[i].tip,
                .tip_hint = buttons[i].hint,
            };
            button.box.radius = ui_corners_all(8.0f);
            if (buttons[i].disabled) {
                button.box.fade = 0.45f;
            }
            if (app_button(app, ui_id(ui, str8_cstr(buttons[i].key)), &button).clicked &&
                !buttons[i].disabled) {
                if (i == 0) {
                    app_assistant_set_open(app, false);
                } else if (i == 1) {
                    s->expanded = !s->expanded; // a leitura fica onde está
                } else {
                    s->new_conversation = true;
                    app_request_frame(app);
                }
            }
            right -= 36.0f;
            if (i == 0 && buttons[1].show) {
                app_rect(app, right - 1.0f, mid - 9.0f, 1.0f, 18.0f, rule, 0.0f);
                right -= 9.0f;
            }
        }
        UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, t->text);
        f32 base = card || locked ? mid + app_cap(app, &title) * 0.5f : 37.0f;
        f32 title_w = app_measure(&title, S8("Assistente de IA"));
        app_text_box(app, S8("Assistente de IA"), &title, x, base, right - 8.0f - x,
                     UI_ALIGN_START);
        // Sem agente, nenhum estado nem a linha do agente: o corpo diz, uma vez só.
        if (!locked) {
            // O estado numa pílula: ao lado do título quando cabe antes dos botões; senão, no
            // começo da linha do agente.
            Color tone = 0;
            Str8 state = app_assistant_state(app, &tone);
            UI_TextStyle pill = app_text_style(app->fonts.medium, APP_TYPE_CAPTION, tone);
            f32 pill_w = 24.0f + app_measure(&pill, state);
            UI_TextStyle sub = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
            bool beside = x + title_w + 12.0f + pill_w <= right - 8.0f;
            f32 pill_x = beside ? x + title_w + 12.0f : x;
            f32 pill_y = floorf(
                (beside ? base - app_cap(app, &title) * 0.5f : 58.0f - app_cap(app, &sub) * 0.5f) -
                11.0f);
            bool neutral = tone == t->text_muted;
            app_outline_rect(
                app, pill_x, pill_y, pill_w, 22.0f,
                neutral ? app_alpha(t->overlay, t->dark ? 0.06f : 0.05f) : app_alpha(tone, 0.13f),
                neutral ? app_alpha(t->overlay, 0.14f) : app_alpha(tone, 0.36f), 11.0f);
            app_rect(app, pill_x + 9.0f, pill_y + 8.0f, 6.0f, 6.0f, tone, 3.0f);
            app_text_fit(app, state, &pill, pill_x + 19.0f,
                         app_baseline_center(app, pill_y, 22.0f, &pill));
            if (!card) {
                Str8 who = str8_fmt(
                    app->frame_arena, "%.*s · %.*s", (int) db_agent_kind_label(s->agent.kind).len,
                    db_agent_kind_label(s->agent.kind).data,
                    (int) (s->agent.model.len > 0 ? s->agent.model.len : 17u),
                    s->agent.model.len > 0 ? s->agent.model.data : (const u8 *) "o modelo padrão");
                f32 sub_x = beside ? x : pill_x + pill_w + 8.0f;
                app_text_box(app, who, &sub, sub_x, 58.0f, right - sub_x - 8.0f, UI_ALIGN_START);
            }
        }
    }
}

// Sem agente e sem conversa: uma mensagem só, neutra (é o começo, não uma falha), com o que fazer e
// o botão que leva a Configurações, no fluxo e medidos (centrados quando há espaço).
static void app_assistant_locked_body(App *app, f32 width, f32 height)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    f32 column = MIN(width - 64.0f, 420.0f);
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, t->text);
    title.wrap = UI_WRAP_WORDS;
    title.ellipsis = false;
    title.align = UI_ALIGN_CENTER;
    UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_BODY, t->text_muted);
    body.wrap = UI_WRAP_WORDS;
    body.ellipsis = false;
    body.align = UI_ALIGN_CENTER;
    Str8 head = S8("Configure um agente para conversar por aqui");
    Str8 text = S8("Em Configurações › Agente de IA, copie as instruções de configuração e cole no "
                   "Claude Code, no Codex ou no Gemini CLI.");
    f32 total = 24.0f * (f32) app_wrap(&title, head, column).count + 8.0f +
                20.0f * (f32) app_wrap(&body, text, column).count + 20.0f + APP_BUTTON_HEIGHT;
    f32 top = MAX(24.0f, floorf((height - total) * 0.42f));
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(height),
                         .direction = UI_DIRECTION_COLUMN,
                         .align_x = UI_ALIGN_CENTER,
                         .padding = {.top = top}})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(column)}) { ui_text(ui, head, &title); }
        app_space_y(app, 8.0f);
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(column)}) { ui_text(ui, text, &body); }
        app_space_y(app, 20.0f);
        Str8 label = S8("Abrir Configurações");
        f32 w = app_measure(&app->text.button, label) + 32.0f + 22.0f;
        App_Button go = {
            .kind = APP_BUTTON_PRIMARY,
            .icon = app->icons[APP_ICON_GEAR],
            .icon_size = 13.0f,
            .label = label,
            .text = &app->text.button,
            .box = {.width = ui_fixed(w), .height = ui_fixed(APP_BUTTON_HEIGHT)},
        };
        go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("ir-configuracoes")), &go).clicked) {
            // O pedido pronto fica guardado (fechar o balão o apagaria): ele volta no balão quando
            // o agente estiver configurado.
            App_AssistSuggestion kept = app->assistant.suggestion;
            app_request_screen(app, APP_SCREEN_CONFIGURACOES);
            app_assistant_set_open(app, false);
            app->assistant.suggestion = kept;
        }
    }
}

// Sem agente, com uma conversa: ela continua legível, e o campo dá lugar ao que falta para
// continuar (desvincular fazia o histórico parecer perdido). Devolve a altura.
static constexpr f32 APP_ASSIST_LOCKED_STRIP = 56.0f;

static void app_assistant_locked_strip(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_ASSIST_LOCKED_STRIP)})
    {
        app_outline_rect(app, 0.0f, 0.0f, width, APP_ASSIST_LOCKED_STRIP,
                         app_assistant_piece(t, 0.0f), t->border_strong, 14.0f);
        Str8 label = S8("Abrir Configurações");
        f32 w = app_measure(&app->text.button_small, label) + 32.0f;
        UI_TextStyle text = app_text_style(app->fonts.regular, APP_TYPE_META, t->text_muted);
        app_text_box(app, S8("Configure um agente para continuar a conversa."), &text, 16.0f,
                     app_baseline_center(app, 0.0f, APP_ASSIST_LOCKED_STRIP, &text),
                     width - w - 16.0f - 24.0f, UI_ALIGN_START);
        App_Button go = {
            .kind = APP_BUTTON_SECONDARY,
            .label = label,
            .text = &app->text.button_small,
            .box = app_place(width - w - 10.0f, (APP_ASSIST_LOCKED_STRIP - 36.0f) * 0.5f, w, 36.0f),
            .flags = UI_NODE_ABSOLUTE,
        };
        go.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("ir-configuracoes")), &go).clicked) {
            // O pedido pronto fica guardado (fechar o balão o apagaria): ele volta no balão quando
            // o agente estiver configurado.
            App_AssistSuggestion kept = app->assistant.suggestion;
            app_request_screen(app, APP_SCREEN_CONFIGURACOES);
            app_assistant_set_open(app, false);
            app->assistant.suggestion = kept;
        }
    }
}

// A leitura do assistente falhou antes da primeira boa: diz, com "Tentar de novo", em vez de
// parecer que não há agente (o painel de Configurações faz o mesmo).
static void app_assistant_failed_body(App *app, f32 width, f32 height)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    UI_NODE(
        ui, ui_id(ui, S8("assistente-falhou")), 0,
        &(UI_Style) {.width = ui_fixed(width),
                     .height = ui_fixed(height),
                     .direction = UI_DIRECTION_COLUMN,
                     .padding = {.left = APP_ASSIST_PAD, .right = APP_ASSIST_PAD, .top = 24.0f}})
    {
        if (app_empty_block_in(
                app, width - 2.0f * APP_ASSIST_PAD, S8("Não foi possível carregar o assistente"),
                app_failure_reason(app->frame_arena, str8(s->load_error, s->load_error_len), true),
                app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                .clicked) {
            s->due = true;
            app_request_frame(app);
        }
    }
}

// A altura do pedido pronto: a pergunta (até três linhas) e o texto inteiros, medidos, e os botões.
static f32 app_assistant_card_body(App *app, f32 width)
{
    App_Assistant *s = &app->assistant;
    f32 inner = width - 2.0f * APP_ASSIST_PAD;
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, app->theme->text);
    UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_BODY, app->theme->text_muted);
    f32 lines = (f32) MIN(app_wrap(&title, s->suggestion.title, inner).count, 3u);
    f32 text = (f32) app_wrap(&body, s->suggestion.text, inner).count;
    return 18.0f + 22.0f * lines + 8.0f + 20.0f * text + 22.0f + APP_BUTTON_HEIGHT + 20.0f;
}

// O pedido pronto: a pergunta e o que o agente vai fazer, direto no corpo (o cartão interno, o
// ladrilho da varinha e os traços eram moldura demais para uma pergunta), e, embaixo, Cancelar e o
// botão de enviar, com o verbo do pedido ("Montar cronograma").
static void app_assistant_suggestion(App *app, f32 width)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_ROW, t->text);
    u32 lines = MIN(app_wrap(&title, s->suggestion.title, width).count, 3u);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(22.0f * (f32) lines)})
    {
        app_text_lines(app, &title, 22.0f, s->suggestion.title, lines, 0.0f, 16.0f, width);
    }
    app_space_y(app, 8.0f);
    UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_BODY, t->text_muted);
    body.wrap = UI_WRAP_WORDS;
    body.ellipsis = false;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)})
    {
        ui_text(ui, s->suggestion.text, &body);
    }
    app_space_y(app, 22.0f);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(APP_BUTTON_HEIGHT)})
    {
        f32 send_w = app_measure(&app->text.button, s->suggestion.action) + 32.0f + 22.0f;
        f32 cancel_w = MAX(120.0f, app_measure(&app->text.button, S8("Cancelar")) + 40.0f);
        App_Button cancel = {
            .kind = APP_BUTTON_SECONDARY,
            .label = S8("Cancelar"),
            .text = &app->text.button,
            .box = app_place(width - send_w - 12.0f - cancel_w, 0.0f, cancel_w, APP_BUTTON_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
        };
        cancel.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        App_Button send = {
            .kind = APP_BUTTON_PRIMARY,
            .icon = app_icon_for_name(app, S8("paper-plane")),
            .icon_size = 13.0f,
            .label = s->suggestion.action,
            .text = &app->text.button,
            .box = app_place(width - send_w, 0.0f, send_w, APP_BUTTON_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
        };
        send.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        if (app_button(app, ui_id(ui, S8("cancelar")), &cancel).clicked) {
            app_assistant_set_open(app, false);
        }
        if (app_button(app, ui_id(ui, S8("aprovar")), &send).clicked) {
            if (app_assistant_busy(app)) {
                app_notice(app, S8("O agente ainda está no pedido anterior: envie quando ele "
                                   "terminar."));
            } else if (app_assistant_request(app, s->suggestion.prompt, S8("sugestao"))) {
                s->suggestion.active = false;
            }
        }
    }
}

// O nome de um anexo (depois da última barra).
static Str8 app_assistant_attach_name(Str8 path)
{
    u64 slash = path.len;
    while (slash > 0 && path.data[slash - 1] != '/' && path.data[slash - 1] != '\\') {
        slash--;
    }
    return str8_skip(path, slash);
}

static constexpr f32 APP_ASSIST_CHIP = 36.0f; // a linha de um anexo (o alvo de tirar)

// O arquivo escolhido vai para a pasta de arquivos do app (`arquivos/anexos/`, com a hora na frente
// do nome), que o agente lê em qualquer perfil: o Claude Code no Restrito só lê o brain e essa
// pasta, e um PDF dos Downloads ficaria anexado sem que ele pudesse abri-lo. A cópia que falha diz
// o motivo e o anexo não entra. Devolve o caminho da cópia (vazio em falha).
static Str8 app_assistant_attach_copy(App *app, Str8 path)
{
    Arena *frame = app->frame_arena;
    Str8 name = app_assistant_attach_name(path);
    Str8 folder = app->db != nullptr ? db_folder(app->db, frame) : (Str8) {0};
    Str8 now = app_now_iso(app);
    Str8 error = {0};
    if (folder.len == 0 || now.len < 19) {
        return path; // banco em memória (as capturas) ou sem relógio: o caminho como veio
    }
    // shortcut: a cópia roda no quadro, por isso o teto de 50 MB (a pausa fica curta); uma cópia em
    // segundo plano entra se anexos grandes (vídeos) virarem comuns.
    constexpr u64 LIMIT = 50ull * 1024ull * 1024ull;
    FileInfo info = {0};
    if (file_info(frame, path, &info, &error) && info.kind == FILE_KIND_REGULAR &&
        info.size > LIMIT) {
        app_notice(app, str8_fmt(frame, "“%.*s” passa de 50 MB: anexe um arquivo menor.",
                                 (int) name.len, name.data));
        return (Str8) {0};
    }
    Str8 dir = str8_path_join(frame, folder, S8("arquivos/anexos"));
    Str8 stamp = str8_fmt(frame, "%.4s%.2s%.2s-%.2s%.2s%.2s", now.data, now.data + 5, now.data + 8,
                          now.data + 11, now.data + 14, now.data + 17);
    // O destino é exclusivo: o mesmo nome no mesmo segundo ganha um número, sem substituir a
    // cópia que outro pedido já cita (réplica 20b).
    Str8 to = str8_path_join(
        frame, dir,
        str8_fmt(frame, "%.*s-%.*s", (int) stamp.len, stamp.data, (int) name.len, name.data));
    for (u32 n = 2; n < 100u; n++) {
        FileInfo taken = {0};
        if (!file_info(frame, to, &taken, &error) || taken.kind == FILE_KIND_MISSING) {
            break;
        }
        to = str8_path_join(frame, dir,
                            str8_fmt(frame, "%.*s-%u-%.*s", (int) stamp.len, stamp.data, n,
                                     (int) name.len, name.data));
    }
    if (!file_make_dirs(frame, dir, &error) || !file_copy(frame, path, to, &error)) {
        Str8 reason = app_user_message(frame, error);
        app_notice(app, str8_fmt(frame, "Não foi possível anexar “%.*s”: %.*s", (int) name.len,
                                 name.data, (int) reason.len, reason.data));
        return (Str8) {0};
    }
    return to;
}

// A largura do anexo `i` e quantas linhas os anexos ocupam em `width` (eles quebram de linha, em
// vez de passar da borda do balão).
static f32 app_assistant_chip_width(App *app, u32 i, f32 width)
{
    UI_TextStyle style = app_text_style(app->fonts.medium, APP_TYPE_CAPTION, 0);
    Str8 name = app_assistant_attach_name(app->assistant.attachments[i]);
    return MIN(MIN(240.0f, width), app_measure(&style, name) + 28.0f + 36.0f);
}

static u32 app_assistant_chip_rows(App *app, f32 width)
{
    u32 rows = 0;
    f32 x = width;
    for (u32 i = 0; i < app->assistant.attachment_count; i++) {
        f32 w = app_assistant_chip_width(app, i, width);
        if (x + w > width) {
            rows++;
            x = 0.0f;
        }
        x += w + 8.0f;
    }
    return rows;
}

// O campo do pedido: o clipe (anexar), o texto, enviar ou parar. O texto cresce pelas linhas que o
// dono vê, quebradas na largura do campo, até seis (contava só as quebras digitadas).
static f32 app_assistant_composer_height(App *app, f32 width)
{
    App_Assistant *s = &app->assistant;
    Str8 text = ui_text_edit_text(&s->input);
    f32 text_w = width - 56.0f - 52.0f - 2.0f * APP_FIELD_PAD_X;
    u32 lines = 0;
    u64 start = 0;
    for (u64 i = 0; i <= text.len && lines < 6u; i++) {
        if (i == text.len || text.data[i] == '\n') {
            lines += app_wrap(&app->text.field, str8_substr(text, start, i), text_w).count;
            start = i + 1u;
        }
    }
    lines = CLAMP(lines, 1u, 6u);
    u32 rows = MIN(app_assistant_chip_rows(app, width), 2u); // o resto rola na faixa
    return MAX(48.0f, 24.0f + APP_FIELD_LINE * (f32) lines) +
           (rows > 0 ? (f32) rows * (APP_ASSIST_CHIP + 6.0f) + 2.0f : 0.0f);
}

static void app_assistant_composer(App *app, f32 width)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    f32 height = app_assistant_composer_height(app, width);
    u32 rows = app_assistant_chip_rows(app, width);
    u32 shown_rows = MIN(rows, 2u);
    f32 top = shown_rows > 0 ? (f32) shown_rows * (APP_ASSIST_CHIP + 6.0f) + 2.0f : 0.0f;
    f32 field_h = height - top;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(height)})
    {
        // Os anexos, em linhas: o nome (inteiro no leitor de tela e na dica) e o × de 36 dp. Até
        // duas linhas à vista; o resto rola nelas, e o campo e o enviar ficam sempre no balão
        // (réplica 20b: seis nomes longos expulsavam o campo do balão mínimo).
        UI_Id strip_id = ui_id(ui, S8("anexos"));
        UI_Style strip = app_place(0.0f, 0.0f, width, top);
        UI_NODE(ui, strip_id, UI_NODE_ABSOLUTE | (rows > 2u ? UI_NODE_SCROLL_Y : 0u), &strip)
        {
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(width),
                                 .height = ui_fixed((f32) rows * (APP_ASSIST_CHIP + 6.0f))})
            {}
            f32 ax = 0.0f;
            f32 ay = -(APP_ASSIST_CHIP + 6.0f);
            for (u32 i = 0; i < s->attachment_count; i++) {
                Str8 name = app_assistant_attach_name(s->attachments[i]);
                f32 w = app_assistant_chip_width(app, i, width);
                if (i == 0 || ax + w > width) {
                    ax = 0.0f;
                    ay += APP_ASSIST_CHIP + 6.0f;
                }
                UI_TextStyle style =
                    app_text_style(app->fonts.medium, APP_TYPE_CAPTION, t->text_muted);
                app_outline_rect(app, ax, ay, w, APP_ASSIST_CHIP, app_assistant_piece(t, 0.0f),
                                 app_alpha(t->overlay, 0.12f), 12.0f);
                app_icon(app, app->icons[APP_ICON_FILE_LINES], 10.0f, t->text_muted, ax + 15.0f,
                         ay + APP_ASSIST_CHIP * 0.5f);
                app_text_box(app, name, &style, ax + 28.0f,
                             app_baseline_center(app, ay, APP_ASSIST_CHIP, &style),
                             w - 28.0f - 36.0f, UI_ALIGN_START);
                App_Button remove = {
                    .kind = APP_BUTTON_GHOST,
                    .icon = app->icons[APP_ICON_XMARK],
                    .icon_size = 10.0f,
                    .box = app_place(ax + w - 36.0f, ay, 36.0f, APP_ASSIST_CHIP),
                    .flags = UI_NODE_ABSOLUTE,
                    .tip = name,
                    .name = app_semantic_fmt(app, "Tirar o anexo %.*s", (int) name.len, name.data),
                };
                remove.box.radius = ui_corners_all(12.0f);
                if (app_button(app, ui_id_index(ui, S8("tirar-anexo"), i), &remove).clicked) {
                    for (u32 k = i; k + 1u < s->attachment_count; k++) {
                        s->attachments[k] = s->attachments[k + 1u];
                    }
                    s->attachment_count--;
                    break;
                }
                ax += w + 8.0f;
            }
        }
        bool focused = ui_focus_id(ui) == app_assistant_input_id();
        app_outline_rect(app, 0.0f, top, width, field_h, app_assistant_piece(t, 0.0f),
                         focused ? t->info : t->border_strong, 14.0f);
        // O clipe. O clipe espera o seletor aberto e para nos seis anexos, dizendo por quê.
        bool full = s->attachment_count >= APP_ASSIST_ATTACH;
        bool clip_off = full || s->file_request != 0;
        App_Button clip = {
            .kind = APP_BUTTON_GHOST,
            .icon = app_icon_for_name(app, S8("paperclip")),
            .icon_size = 14.0f,
            .box = app_place(8.0f, top + field_h - 40.0f, 32.0f, 32.0f),
            .flags = UI_NODE_ABSOLUTE | (clip_off ? UI_NODE_DISABLED : 0u),
            .tip = full ? S8("Até seis anexos por pedido") : S8("Anexar um arquivo"),
        };
        clip.box.radius = ui_corners_all(8.0f);
        if (clip_off) {
            clip.box.fade = 0.45f;
        }
        app_rect(app, 47.0f, top + field_h - 36.0f, 1.0f, 24.0f,
                 app_alpha(t->overlay, t->dark ? 0.14f : 0.16f), 0.0f);
        if (app_button(app, ui_id(ui, S8("anexar")), &clip).clicked && s->file_request == 0 &&
            s->attachment_count < APP_ASSIST_ATTACH) {
            s->file_request = app_choose_file(app, (Str8) {0}, (Str8) {0});
        }
        const App_FileResult *file = app_file_result(app, s->file_request);
        if (file != nullptr) {
            s->file_request = 0;
            if (file->status == APP_FILE_FAILED) {
                app_notice(app, S8("O seletor de arquivo do sistema não abriu."));
            } else if (file->status == APP_FILE_CHOSEN && s->attachment_count < APP_ASSIST_ATTACH) {
                Str8 copy = app_assistant_attach_copy(app, file->path);
                if (copy.len > 0) {
                    if (s->attach_arena == nullptr) {
                        s->attach_arena = arena_create(0);
                    }
                    if (s->attachment_count == 0) {
                        arena_clear(s->attach_arena);
                    }
                    s->attachments[s->attachment_count++] = str8_copy(s->attach_arena, copy);
                }
            }
        }
        // O texto.
        bool busy = app_assistant_busy(app);
        if (s->input.data == nullptr) {
            ui_text_edit_init(&s->input, app->arena, APP_ASSIST_INPUT_MAX, true);
            s->input.enter_submits = true; // Enter envia; Shift+Enter quebra a linha
        }
        UI_Id input_id = app_assistant_input_id();
        UI_TextFieldResult typed = app_text_field(
            app, input_id, &s->input,
            &(App_TextField) {.placeholder = busy ? S8("O agente está trabalhando…")
                                                  : S8("Digite um pedido para o agente…"),
                              .width = width - 56.0f - 52.0f,
                              .height = field_h - 4.0f,
                              .flags = UI_NODE_ABSOLUTE,
                              .x = 56.0f,
                              .y = top + 2.0f,
                              .chromeless = true,
                              .semantic = {.name = S8("Mensagem ao assistente")}});
        if (typed.submitted && !busy) {
            (void) app_assistant_request(app, ui_text_edit_text(&s->input), S8("chat"));
        }
        if (s->focus_input && s->open) {
            s->focus_input = false;
            ui_focus_set(ui, input_id, false);
        }
        // Enviar (ou parar). Sem texto, o enviar fica desabilitado de verdade (parecia uma ação);
        // rodando, o mesmo lugar é o parar.
        UI_Id send_id = ui_id(ui, S8("enviar"));
        UI_Signal send_signal = ui_signal(ui, send_id);
        bool empty = !busy && str8_trim(ui_text_edit_text(&s->input)).len == 0;
        Color fill = busy    ? app_alpha(t->danger, send_signal.hovered ? 0.30f : 0.20f)
                     : empty ? app_alpha(t->overlay, t->dark ? 0.10f : 0.08f)
                             : app_over(t->text, t->bg, send_signal.hovered ? 0.08f : 0.0f);
        UI_Style send_box = app_place(width - 46.0f, top + field_h - 42.0f, 36.0f, 36.0f);
        send_box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        send_box.background = fill;
        u32 send_flags =
            UI_NODE_ABSOLUTE | (empty ? UI_NODE_DISABLED : UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE);
        UI_NODE(ui, send_id, send_flags, &send_box)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                            .name = busy ? S8("Parar o pedido") : S8("Enviar"),
                                            .states = empty ? (u16) UI_SEM_DISABLED : 0});
            app_icon(app,
                     busy ? app_icon_for_name(app, S8("stop"))
                          : app_icon_for_name(app, S8("paper-plane")),
                     13.0f,
                     busy    ? t->danger
                     : empty ? t->text_faint
                             : t->bg,
                     18.0f, 18.0f);
            app_tip(app, send_id, send_signal.hovered, APP_TIP_ABOVE, 36.0f, 36.0f, 8.0f,
                    busy ? S8("Parar o pedido") : S8("Enviar"), busy ? (Str8) {0} : S8("Enter"));
        }
        if (send_signal.clicked) {
            if (busy) {
                s->cancel = true;
                app_request_frame(app);
            } else {
                (void) app_assistant_request(app, ui_text_edit_text(&s->input), S8("chat"));
            }
        }
    }
}

// O corpo do balão: a conversa (rolando), ou a sugestão, ou o bloqueio; e o campo. Expandido, a
// conversa e o campo ficam numa coluna de leitura no meio.
static void app_assistant_body(App *app, f32 width, f32 height)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    f32 side = MAX(APP_ASSIST_PAD, floorf((width - APP_ASSIST_READ) * 0.5f));
    f32 inner = width - 2.0f * side;
    bool locked = app_assistant_locked(app);
    if (!s->loaded && s->load_error_len > 0) {
        app_assistant_failed_body(app, width, height);
        return;
    }
    // Sem agente, o pedido pronto também fica bloqueado (o tamanho já é o da conversa: `card` em
    // app_assistant_bubble), mesmo com conversas antigas: nada a enviar sem quem atenda.
    if (locked && (s->view.turn_count == 0 || s->card)) {
        app_assistant_locked_body(app, width, height);
        return;
    }
    if (s->card) {
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(width),
                             .height = ui_fixed(height),
                             .direction = UI_DIRECTION_COLUMN,
                             .padding = {.left = side, .right = side, .top = 18.0f}})
        {
            app_assistant_suggestion(app, inner);
        }
        return;
    }
    f32 composer = locked ? APP_ASSIST_LOCKED_STRIP : app_assistant_composer_height(app, inner);
    f32 list_h = height - composer - 2.0f * 14.0f;
    UI_Id scroll_id = ui_id(ui, S8("conversa"));
    // A conversa acompanha o fim só quando ele anda (chegou texto, o balão encolheu) e o dono
    // estava nele (8 dp de folga); um passo da roda para cima já fica onde o dono deixou.
    UI_Scroll before = ui_scroll(ui, scroll_id);
    bool grew = before.max > s->scroll_max + 0.5f;
    bool follow = grew && s->scroll_max - before.target < 8.0f * app->scale;
    s->scroll_max = before.max;
    // Lendo mais acima: o caminho de volta ao fim, e o aviso quando chegou algo lá.
    bool away = before.max - before.target > 160.0f * app->scale;
    if (!away) {
        s->news_below = false;
    } else if (grew && !follow) {
        s->news_below = true;
    }
    // A conversa é uma parada do Tab (só o mouse a rolava): PgUp, PgDn, Home e End rolam pela UI; ↑
    // e ↓, uma linha.
    for (u32 k = 0; k < 2; k++) {
        Key key = k == 0 ? KEY_UP : KEY_DOWN;
        while (ui_key_take(ui, scroll_id, key, 0)) {
            f32 line = 48.0f * app->scale * (k == 0 ? -1.0f : 1.0f);
            ui_scroll_to(ui, scroll_id, CLAMP(before.target + line, 0.0f, before.max),
                         ui_motion(UI_DURATION_SHORT));
            before.target = CLAMP(before.target + line, 0.0f, before.max);
        }
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(MAX(list_h, 0.0f))})
    {
        UI_NODE(
            ui, scroll_id, UI_NODE_SCROLL_Y | UI_NODE_FOCUSABLE,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(MAX(list_h, 0.0f)),
                         .direction = UI_DIRECTION_COLUMN,
                         .gap = 16.0f,
                         .padding = {.left = side, .right = side, .top = 16.0f, .bottom = 8.0f}})
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_GROUP, .name = S8("Conversa")});
            if (s->view.turn_count == 0) {
                app_assistant_empty(app, inner);
            }
            if (s->load_error_len > 0) {
                // Uma releitura falhou: a conversa de antes fica, e a linha diz que pode estar
                // velha.
                UI_TextStyle warn =
                    app_text_style(app->fonts.regular, APP_TYPE_META, app->theme->warn);
                warn.wrap = UI_WRAP_WORDS;
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
                {
                    ui_text(
                        ui,
                        S8("Não foi possível atualizar a conversa: o app tenta de novo sozinho."),
                        &warn);
                }
            }
            if (!locked && s->view.turn_count > 0 && s->view.kind != s->agent.kind) {
                // A conversa à vista foi com outro agente: o próximo pedido começa outra, com o
                // registrado agora (db_assistant_send), e a linha diz.
                Str8 was = db_agent_kind_label(s->view.kind);
                Str8 now = db_agent_kind_label(s->agent.kind);
                UI_TextStyle note =
                    app_text_style(app->fonts.regular, APP_TYPE_META, app->theme->text_muted);
                note.wrap = UI_WRAP_WORDS;
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
                {
                    ui_text(ui,
                            str8_fmt(app->frame_arena,
                                     "Esta conversa foi com o %.*s; o próximo pedido começa uma "
                                     "conversa nova com o %.*s.",
                                     (int) was.len, was.data, (int) now.len, now.data),
                            &note);
                }
            }
            if (s->view.turn_total > s->view.turn_count) {
                UI_TextStyle faint =
                    app_text_style(app->fonts.regular, APP_TYPE_CAPTION, app->theme->text_faint);
                faint.wrap = UI_WRAP_WORDS;
                faint.align = UI_ALIGN_CENTER;
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
                {
                    ui_text(ui,
                            str8_fmt(app->frame_arena,
                                     "Aqui estão os %u pedidos mais recentes; os %u mais antigos "
                                     "desta conversa ficam guardados.",
                                     s->view.turn_count, s->view.turn_total - s->view.turn_count),
                            &faint);
                }
            }
            for (u32 i = 0; i < s->view.turn_count; i++) {
                const Db_AssistantTurn *turn = &s->view.turns[i];
                app_assistant_user(app, turn, inner);
                app_assistant_reply(app, turn, inner, scroll_id);
            }
            if (s->stick_bottom || follow) {
                ui_scroll_to(ui, scroll_id, 1.0e9f,
                             ui_motion(s->stick_bottom ? 0 : UI_DURATION_SHORT));
                s->stick_bottom = false;
            }
        }
        if (away) {
            Str8 label = s->news_below ? S8("Resposta nova abaixo") : S8("Ir para o fim");
            f32 w = app_measure(&app->text.button_small, label) + 32.0f + 12.0f + 8.0f;
            App_Button jump = {
                .kind = APP_BUTTON_SECONDARY,
                .icon = app->icons[APP_ICON_CHEVRON_DOWN],
                .icon_size = 11.0f,
                .label = label,
                .text = &app->text.button_small,
                .box = app_place(floorf((width - w) * 0.5f), MAX(list_h, 0.0f) - 44.0f, w, 34.0f),
                .flags = UI_NODE_ABSOLUTE,
            };
            jump.box.radius = ui_corners_all(17.0f);
            // Um fundo firme por baixo: o botão passa por cima do texto da conversa.
            app_outline_rect(app, floorf((width - w) * 0.5f), MAX(list_h, 0.0f) - 44.0f, w, 34.0f,
                             app_assistant_piece(app->theme, app->theme->dark ? 0.10f : 0.06f), 0,
                             17.0f);
            if (app_button(app, ui_id(ui, S8("ir-para-o-fim")), &jump).clicked) {
                ui_scroll_to(ui, scroll_id, 1.0e9f, ui_motion(UI_DURATION_MEDIUM));
                s->news_below = false;
            }
        }
    }
    app_space_y(app, 14.0f);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width), .padding = {.left = side, .right = side}})
    {
        if (locked) {
            app_assistant_locked_strip(app, inner);
        } else {
            app_assistant_composer(app, inner);
        }
    }
}

// ---- O lugar e o arrasto ------------------------------------------------------------------------

// A área dos cantos (dp, no espaço da janela): à direita do menu, acima do rodapé preso ao pé.
static Rect app_assist_area(const App *app, f32 lift)
{
    return (Rect) {app->layout.menu, 0.0f, app->layout.width, app->layout.height - lift};
}

// A distância das bordas de um canto quando o balão está nele (o de baixo à direita, acima do
// botão).
static V2 app_assist_snap(u32 dock)
{
    return v2(APP_ASSIST_MARGIN, dock == APP_DOCK_BOTTOM_RIGHT
                                     ? APP_ASSIST_MARGIN + APP_ASSIST_FAB + 16.0f
                                     : APP_ASSIST_MARGIN);
}

static V2 app_assist_from_dock(Rect area, u32 dock, V2 offset, V2 size)
{
    bool left = dock == APP_DOCK_TOP_LEFT || dock == APP_DOCK_BOTTOM_LEFT;
    bool top = dock == APP_DOCK_TOP_LEFT || dock == APP_DOCK_TOP_RIGHT;
    return v2(left ? area.x0 + offset.x : area.x1 - offset.x - size.x,
              top ? area.y0 + offset.y : area.y1 - offset.y - size.y);
}

// O canto do quadrante em que o balão caiu e a distância das bordas dele.
static void app_assist_to_dock(Rect area, V2 pos, V2 size, u8 *dock, V2 *offset)
{
    bool left = pos.x + size.x * 0.5f < (area.x0 + area.x1) * 0.5f;
    bool top = pos.y + size.y * 0.5f < (area.y0 + area.y1) * 0.5f;
    *dock = top ? (left ? APP_DOCK_TOP_LEFT : APP_DOCK_TOP_RIGHT)
                : (left ? APP_DOCK_BOTTOM_LEFT : APP_DOCK_BOTTOM_RIGHT);
    *offset = v2(left ? pos.x - area.x0 : area.x1 - pos.x - size.x,
                 top ? pos.y - area.y0 : area.y1 - pos.y - size.y);
}

// O balão inteiro dentro da janela, com 8 dp de folga.
static V2 app_assist_clamp(const App *app, V2 pos, V2 size)
{
    f32 edge = 8.0f;
    return v2(f32_clamp(pos.x, edge, MAX(edge, app->layout.width - size.x - edge)),
              f32_clamp(pos.y, edge, MAX(edge, app->layout.height - size.y - edge)));
}

// O canto mais perto de `pos`: `*corner` é o lugar do balão nele, `*distance` a distância (dp). Só
// conta o que falta andar em direção ao canto: o balão que passou do lugar, rumo às bordas da
// janela (por cima do menu, colado no topo), já está no canto.
static u8 app_assist_nearest(const App *app, Rect area, V2 pos, V2 size, V2 *corner, f32 *distance)
{
    u8 best = APP_DOCK_BOTTOM_RIGHT;
    for (u32 dock = 0; dock < 4u; dock++) {
        V2 at = app_assist_clamp(app, app_assist_from_dock(area, dock, app_assist_snap(dock), size),
                                 size);
        bool left = dock == APP_DOCK_TOP_LEFT || dock == APP_DOCK_BOTTOM_LEFT;
        bool top = dock == APP_DOCK_TOP_LEFT || dock == APP_DOCK_TOP_RIGHT;
        V2 d = v2(MAX(0.0f, left ? pos.x - at.x : at.x - pos.x),
                  MAX(0.0f, top ? pos.y - at.y : at.y - pos.y));
        f32 far = sqrtf(d.x * d.x + d.y * d.y);
        if (dock == 0 || far < *distance) {
            best = (u8) dock;
            *corner = at;
            *distance = far;
        }
    }
    return best;
}

// O lugar do balão compacto neste quadro (o canto de cima à esquerda, dp). O dono arrasta pelo
// cabeçalho; perto de um canto, ele puxa o balão de leve (mais perto, mais forte), como se o balão
// quisesse ir para lá. Solto, o canto perto de onde o gesto o levava (o impulso conta) fica com
// ele; longe dos cantos, ele fica onde caiu. Uma mola, um pouco menos que crítica, o assenta no
// lugar com um passo além mínimo.
static V2 app_assistant_place(App *app, V2 size, f32 lift)
{
    App_Assistant *s = &app->assistant;
    Rect area = app_assist_area(app, lift);
    if (!s->moved) {
        s->dock = APP_DOCK_BOTTOM_RIGHT;
        s->offset = app_assist_snap(APP_DOCK_BOTTOM_RIGHT);
    }
    V2 home = app_assist_clamp(app, app_assist_from_dock(area, s->dock, s->offset, size), size);
    f32 dt = s->step_us != 0 && app->time_us > s->step_us
                 ? MIN((f32) (app->time_us - s->step_us) * 1.0e-6f, 0.05f)
                 : 0.0f;
    s->step_us = app->time_us;
    V2 mouse = v2_scale(app->mouse, 1.0f / app->scale);
    if (!s->dragging && !s->expanded && s->resizing == 0 &&
        ui_signal(app->ui, app_assistant_handle_id()).pressed) {
        s->dragging = true;
        s->settling = false;
        s->refocus = s->had_focus;
        s->press = mouse;
        s->grab = v2_sub(mouse, s->pos);
        s->vel = v2(0.0f, 0.0f);
    }
    V2 corner = home;
    f32 distance = 0.0f;
    if (s->dragging && app->mouse_down && !s->expanded) {
        V2 moved = v2_sub(mouse, s->press);
        s->drag_moved = s->drag_moved || fabsf(moved.x) + fabsf(moved.y) > 3.0f;
        V2 pos = app_assist_clamp(app, v2_sub(mouse, s->grab), size);
        (void) app_assist_nearest(app, area, pos, size, &corner, &distance);
        if (distance < APP_ASSIST_PULL) {
            f32 pull = 1.0f - distance / APP_ASSIST_PULL;
            pos = v2_add(pos, v2_scale(v2_sub(corner, pos), 0.45f * pull * pull));
        }
        if (dt > 0.0f) {
            // A velocidade do gesto, suavizada; o mouse parado por um tempo (sem quadros) a zera.
            V2 velocity = v2_scale(v2_sub(pos, s->pos), 1.0f / dt);
            s->vel = v2_add(s->vel,
                            v2_scale(v2_sub(velocity, s->vel), MAX(0.4f, MIN(1.0f, dt / 0.05f))));
        }
        s->pos = pos; // o quadro seguinte vem do próximo movimento do mouse
        return pos;
    }
    if (s->dragging) {
        s->dragging = false;
        s->moved = true;
        s->settling = true;
        if (s->refocus) {
            s->focus_input = true; // o campo tinha o foco: ele volta depois do arrasto
        }
        // Para onde o gesto levava: 0,12 s adiante na velocidade dele, até 200 dp.
        V2 throw = v2_scale(s->vel, 0.12f);
        f32 reach = sqrtf(throw.x * throw.x + throw.y * throw.y);
        if (reach > 200.0f) {
            throw = v2_scale(throw, 200.0f / reach);
        }
        V2 aim = app_assist_clamp(app, v2_add(s->pos, throw), size);
        u8 dock = app_assist_nearest(app, area, aim, size, &corner, &distance);
        if (distance < APP_ASSIST_SNAP) {
            s->dock = dock;
            s->offset = app_assist_snap(dock);
        } else {
            app_assist_to_dock(area, aim, size, &s->dock, &s->offset);
        }
        home = app_assist_clamp(app, app_assist_from_dock(area, s->dock, s->offset, size), size);
    }
    if (s->settling && !app->state.reduce_motion) {
        constexpr f32 STIFF = 210.0f; // ω² (ω ≈ 14,5 por segundo)
        constexpr f32 DAMP = 22.6f;   // 2ζω, com ζ ≈ 0,78: um passo além de uns 2%
        u32 steps = (u32) ceilf(dt * 240.0f);
        for (u32 i = 0; i < steps; i++) {
            f32 h = dt / (f32) steps;
            V2 force = v2_sub(v2_scale(v2_sub(home, s->pos), STIFF), v2_scale(s->vel, DAMP));
            s->vel = v2_add(s->vel, v2_scale(force, h));
            s->pos = v2_add(s->pos, v2_scale(s->vel, h));
        }
        V2 gap = v2_sub(home, s->pos);
        if (fabsf(gap.x) + fabsf(gap.y) > 0.3f || fabsf(s->vel.x) + fabsf(s->vel.y) > 6.0f) {
            app_request_frame(app);
            return s->pos;
        }
    }
    s->settling = false;
    s->pos = home;
    return home;
}

// ---- O tamanho ----------------------------------------------------------------------------------

#define APP_ASSIST_MIN_W 380.0f // o menor balão que o dono consegue deixar
#define APP_ASSIST_MIN_H 340.0f
#define APP_ASSIST_SNUG  12.0f // dp: perto do tamanho padrão, o balão encaixa nele

// As 8 alças de redimensionar (as bordas e os cantos), na ordem dos ids: as bordas que cada uma
// move.
static const u8 APP_ASSIST_EDGES[8] = {
    APP_EDGE_LEFT,
    APP_EDGE_RIGHT,
    APP_EDGE_TOP,
    APP_EDGE_BOTTOM,
    APP_EDGE_TOP | APP_EDGE_LEFT,
    APP_EDGE_TOP | APP_EDGE_RIGHT,
    APP_EDGE_BOTTOM | APP_EDGE_LEFT,
    APP_EDGE_BOTTOM | APP_EDGE_RIGHT,
};

static UI_Id app_assistant_edge_id(u32 i)
{
    return ui_id_with(ui_id_in(app_assistant_bubble_id(), S8("borda")), i);
}

// O retângulo da alça `i` num balão de w × h (dp, no espaço do balão): uma faixa de 10 dp em cima
// da borda (6 fora, 4 dentro) e os cantos de 18 × 18.
static Rect app_assist_edge_rect(u32 i, f32 w, f32 h)
{
    constexpr f32 OUT = 6.0f;
    constexpr f32 IN = 4.0f;
    constexpr f32 CORNER = 18.0f;
    switch (i) {
    case 0:
        return (Rect) {-OUT, CORNER - OUT, IN, h - CORNER + OUT};
    case 1:
        return (Rect) {w - IN, CORNER - OUT, w + OUT, h - CORNER + OUT};
    case 2:
        return (Rect) {CORNER - OUT, -OUT, w - CORNER + OUT, IN};
    case 3:
        return (Rect) {CORNER - OUT, h - IN, w - CORNER + OUT, h + OUT};
    case 4:
        return (Rect) {-OUT, -OUT, CORNER - OUT, CORNER - OUT};
    case 5:
        return (Rect) {w - CORNER + OUT, -OUT, w + OUT, CORNER - OUT};
    case 6:
        return (Rect) {-OUT, h - CORNER + OUT, CORNER - OUT, h + OUT};
    default:
        return (Rect) {w - CORNER + OUT, h - CORNER + OUT, w + OUT, h + OUT};
    }
}

// O cursor das bordas que andam: ↔, ↕ ou as diagonais dos cantos.
static UI_Cursor app_assist_edge_cursor(u8 edges)
{
    bool across = (edges & (u8) (APP_EDGE_LEFT | APP_EDGE_RIGHT)) != 0;
    bool along = (edges & (u8) (APP_EDGE_TOP | APP_EDGE_BOTTOM)) != 0;
    if (across && along) {
        return ((edges & APP_EDGE_LEFT) != 0) == ((edges & APP_EDGE_TOP) != 0)
                   ? UI_CURSOR_RESIZE_NWSE
                   : UI_CURSOR_RESIZE_NESW;
    }
    return across ? UI_CURSOR_RESIZE_EW : UI_CURSOR_RESIZE_NS;
}

// O dono redimensiona o balão compacto pelas bordas e pelos cantos: a borda segue o ponteiro, o
// lado oposto fica parado, o balão não passa da janela nem fica menor que 380 × 340, e perto do
// tamanho padrão (12 dp) encaixa nele. O lugar continua preso ao mesmo canto. `*size` sai com o
// tamanho deste quadro.
static void app_assistant_resize(App *app, V2 *size, f32 lift)
{
    App_Assistant *s = &app->assistant;
    V2 mouse = v2_scale(app->mouse, 1.0f / app->scale);
    if (s->resizing == 0 && !s->dragging) {
        for (u32 i = 0; i < ARRAY_COUNT(APP_ASSIST_EDGES); i++) {
            if (ui_signal(app->ui, app_assistant_edge_id(i)).pressed) {
                s->resizing = APP_ASSIST_EDGES[i];
                s->resize_pos = s->pos;
                s->resize_size = *size;
                s->resize_mouse = mouse;
                s->settling = false;
                break;
            }
        }
    }
    if (s->resizing == 0) {
        return;
    }
    if (!app->mouse_down) {
        s->resizing = 0;
        return;
    }
    V2 d = v2_sub(mouse, s->resize_mouse);
    f32 edge = 8.0f;
    f32 x0 = s->resize_pos.x;
    f32 y0 = s->resize_pos.y;
    f32 x1 = x0 + s->resize_size.x;
    f32 y1 = y0 + s->resize_size.y;
    u8 e = s->resizing;
    if ((e & APP_EDGE_LEFT) != 0) {
        x0 = f32_clamp(x0 + d.x, edge, x1 - APP_ASSIST_MIN_W);
        x0 = fabsf(x1 - x0 - APP_ASSIST_WIDTH) < APP_ASSIST_SNUG ? x1 - APP_ASSIST_WIDTH : x0;
    }
    if ((e & APP_EDGE_RIGHT) != 0) {
        x1 = f32_clamp(x1 + d.x, x0 + APP_ASSIST_MIN_W, app->layout.width - edge);
        x1 = fabsf(x1 - x0 - APP_ASSIST_WIDTH) < APP_ASSIST_SNUG ? x0 + APP_ASSIST_WIDTH : x1;
    }
    if ((e & APP_EDGE_TOP) != 0) {
        y0 = f32_clamp(y0 + d.y, edge, y1 - APP_ASSIST_MIN_H);
        y0 = fabsf(y1 - y0 - APP_ASSIST_HEIGHT) < APP_ASSIST_SNUG ? y1 - APP_ASSIST_HEIGHT : y0;
    }
    if ((e & APP_EDGE_BOTTOM) != 0) {
        y1 = f32_clamp(y1 + d.y, y0 + APP_ASSIST_MIN_H, app->layout.height - edge);
        y1 = fabsf(y1 - y0 - APP_ASSIST_HEIGHT) < APP_ASSIST_SNUG ? y0 + APP_ASSIST_HEIGHT : y1;
    }
    *size = v2(x1 - x0, y1 - y0);
    s->size = *size;
    Rect area = app_assist_area(app, lift);
    bool left = s->dock == APP_DOCK_TOP_LEFT || s->dock == APP_DOCK_BOTTOM_LEFT;
    bool top = s->dock == APP_DOCK_TOP_LEFT || s->dock == APP_DOCK_TOP_RIGHT;
    s->offset = v2(left ? x0 - area.x0 : area.x1 - x1, top ? y0 - area.y0 : area.y1 - y1);
    s->moved = true;
}

// O cursor sobre o balão: as setas de redimensionar nas bordas, a cruz de mover no cabeçalho que
// arrasta (e durante o arrasto e o redimensionar).
static UI_Cursor app_assistant_cursor(const App *app, UI_Cursor current)
{
    const App_Assistant *s = &app->assistant;
    if (s->resizing != 0) {
        return app_assist_edge_cursor(s->resizing);
    }
    for (u32 i = 0; i < ARRAY_COUNT(APP_ASSIST_EDGES); i++) {
        if (ui_signal(app->ui, app_assistant_edge_id(i)).hovered) {
            return app_assist_edge_cursor(APP_ASSIST_EDGES[i]);
        }
    }
    if (s->dragging ||
        (s->open && !s->expanded && ui_signal(app->ui, app_assistant_handle_id()).hovered)) {
        return UI_CURSOR_MOVE;
    }
    return current;
}

// O botão esquerdo apertado em `at` (px): no balão ou no botão, ele fica em uso; fora, ele esmaece.
// No botão com o balão esmaecido, o clique o traz de volta em vez de fechar.
static void app_assistant_mouse_down(App *app, V2 at)
{
    App_Assistant *s = &app->assistant;
    bool on_fab = rect_contains(ui_rect(app->ui, app_assistant_fab_id()), at);
    // O balão com as bordas de arrastar (6 dp por fora: app_assist_edge_rect).
    f32 edge = 6.0f * app->scale;
    Rect bubble = ui_rect(app->ui, app_assistant_bubble_id());
    bool on_bubble =
        !rect_is_empty(bubble) &&
        rect_contains(
            (Rect) {bubble.x0 - edge, bubble.y0 - edge, bubble.x1 + edge, bubble.y1 + edge}, at);
    s->revive = s->open && !s->engaged && on_fab;
    s->engaged = s->open && (on_fab || on_bubble);
    // O clique fora fecha o balão (ele ficava aberto, só mais transparente); a conversa continua e
    // volta ao abrir. Não com um diálogo aberto (a confirmação de desistir do pedido fica fora do
    // balão) nem no tutorial, que abre e fecha o balão ele mesmo.
    if (s->open && !on_fab && !on_bubble && !ui_modal_active(app->ui) && !app->tour.active) {
        app_assistant_set_open(app, false);
    }
}

// ---- O balão inteiro ----------------------------------------------------------------------------

// O balão: o vidro com a borda verde e o brilho. `shown` (0 a 1, linear no tempo) é a presença:
// abrindo, o retângulo sai do botão e vai ao lugar dele (com um passo além e a volta), o vidro
// aparece primeiro e o conteúdo logo depois; fechando, o mesmo caminho ao contrário. `wide` (0 a 1)
// é o caminho do compacto ao expandido, com o conteúdo refeito na largura de cada quadro. `focus`
// (0 a 1): o balão em uso; fora de uso, tudo fica mais transparente (o expandido, com o véu, não).
static void app_assistant_bubble(App *app, f32 lift, f32 shown, f32 wide, f32 focus)
{
    App_Assistant *s = &app->assistant;
    UI_State *ui = app->ui;
    const App_Theme *t = app->theme;
    f32 window_w = app->layout.width;
    f32 window_h = app->layout.height;
    if (s->open) {
        s->card = s->suggestion.active;
    }
    bool card = s->card && !app_assistant_locked(app);
    // O tamanho: o pedido pronto tem o do conteúdo (sem redimensionar nem expandir); a conversa, o
    // que o dono escolheu pelas bordas, ou o padrão (que cabe acima do botão). A janela minúscula
    // (ou minimizada, sem tamanho) não dá medidas negativas: o balão é cortado.
    V2 compact;
    if (card) {
        compact.x = MAX(MIN(APP_ASSIST_WIDTH, window_w - 48.0f), 300.0f);
        compact.y = APP_ASSIST_HEAD + 1.0f + app_assistant_card_body(app, compact.x);
    } else if (s->size.x > 0.0f) {
        compact = v2(MAX(MIN(s->size.x, window_w - 16.0f), 300.0f),
                     MAX(MIN(s->size.y, window_h - 16.0f), 240.0f));
    } else {
        compact = v2(MAX(MIN(APP_ASSIST_WIDTH, window_w - 48.0f), 300.0f),
                     MAX(MIN(APP_ASSIST_HEIGHT,
                             window_h - APP_ASSIST_FAB - 2.0f * APP_ASSIST_MARGIN - lift - 40.0f),
                         240.0f));
    }
    bool sizable = !card && !s->expanded && s->open && shown >= 1.0f;
    if (sizable) {
        app_assistant_resize(app, &compact, lift);
    } else {
        s->resizing = 0;
    }
    V2 big = v2(MAX(MIN(APP_ASSIST_WIDE, window_w - 96.0f), compact.x),
                MAX(window_h - 96.0f, compact.y));
    V2 at = app_assistant_place(app, compact, lift);
    f32 w = floorf(f32_lerp(compact.x, big.x, wide));
    f32 h = floorf(f32_lerp(compact.y, big.y, wide));
    f32 x = f32_lerp(at.x, (window_w - big.x) * 0.5f, wide);
    f32 y = f32_lerp(at.y, (window_h - big.y) * 0.5f, wide);
    f32 grow = app_assist_back(shown);
    f32 vx = f32_lerp(window_w - APP_ASSIST_MARGIN - APP_ASSIST_FAB, x, grow);
    f32 vy = f32_lerp(window_h - APP_ASSIST_MARGIN - lift - APP_ASSIST_FAB, y, grow);
    f32 vw = MAX(f32_lerp(APP_ASSIST_FAB, w, grow), 1.0f);
    f32 vh = MAX(f32_lerp(APP_ASSIST_FAB, h, grow), 1.0f);
    f32 radius = f32_lerp(18.0f, APP_ASSIST_RADIUS, MIN(grow, 1.0f));
    f32 glass = app_assist_step(0.0f, 0.22f, shown);
    f32 presence = f32_lerp(f32_lerp(APP_ASSIST_IDLE, 1.0f, focus), 1.0f, wide);
    // O véu do expandido: fora do balão, clicar reduz.
    f32 dim = wide * glass;
    if (dim > 0.0f) {
        bool live = s->open && s->expanded;
        UI_Id scrim_id = ui_id(ui, S8("assistente-veu"));
        if (live && ui_signal(ui, scrim_id).clicked) {
            s->expanded = false;
        }
        UI_Style scrim = {
            .width = ui_grow(1.0f),
            .height = ui_grow(1.0f),
            .background = app_alpha(t->scrim, 0.85f * dim),
        };
        UI_NODE(ui, live ? scrim_id : 0,
                UI_NODE_FLOATING | (live ? UI_NODE_CLICKABLE | UI_NODE_ARROW : UI_NODE_PASSTHROUGH),
                &scrim)
        {}
    }
    UI_Style box = {
        .width = ui_fixed(vw),
        .height = ui_fixed(vh),
        .float_align_x = UI_ALIGN_START,
        .float_align_y = UI_ALIGN_START,
        .float_offset = v2(vx, vy),
        .fade = 1.0f - glass * presence,
    };
    UI_Style body = app_place(0.0f, 0.0f, vw, vh);
    body.background = app_assistant_glass(t);
    body.border_color = t->border_strong;
    body.border_width = 1.2f;
    body.radius = ui_corners_all(radius);
    UI_Style content = app_place(x - vx, y - vy, w, h);
    content.direction = UI_DIRECTION_COLUMN;
    content.fade = 1.0f - app_assist_step(0.32f, 0.95f, shown);
    // Um painel por cima da tela (cobre o que está embaixo, com a seta: só os botões dele têm a
    // mão). Fechando, o clique já passa para a tela.
    u32 flags = UI_NODE_FLOATING | (s->open ? 0u : UI_NODE_PASSTHROUGH);
    UI_NODE(ui, app_assistant_bubble_id(), flags, &box)
    {
        // Fechando, o conteúdo inteiro fica inerte (o campo e os botões seguiam clicáveis e no Tab
        // durante a saída).
        app->doc_views_inert = !s->open; // os textos do balão que sai não pegam seleção
        if (!s->open) {
            ui_node_inert(ui);
        } else if (s->expanded) {
            // Expandido, o balão é modal: o véu cobre o mouse, e o Tab e as teclas não passam para
            // a página atrás. Compacto, ele convive com a página.
            ui_node_modal(ui);
        }
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_GROUP, .name = S8("Assistente de IA")});
        app_notif_glow(app, vw, vh, radius, t->glow,
                       (t->dark ? 1.0f : 0.55f) * f32_lerp(0.5f, 1.0f, focus));
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE | UI_NODE_CLIP, &body)
        {
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &content)
            {
                app_assistant_head(app, w);
                app_rect(app, 0.0f, APP_ASSIST_HEAD, w, 1.0f, app_alpha(t->divider, 0.8f), 0.0f);
                app_assistant_body(app, w, h - APP_ASSIST_HEAD - 1.0f - 14.0f);
            }
        }
        // As alças de redimensionar, por cima de tudo (só a conversa compacta, aberta).
        if (sizable) {
            for (u32 i = 0; i < ARRAY_COUNT(APP_ASSIST_EDGES); i++) {
                Rect r = app_assist_edge_rect(i, vw, vh);
                UI_Style zone = app_place(r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0);
                UI_NODE(ui, app_assistant_edge_id(i),
                        UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_ARROW, &zone)
                {}
            }
        }
    }
}

// A camada do assistente, por cima da tela (app_shell): o balão (aberto, abrindo ou fechando) e o
// botão.
static void app_assistant_layer(App *app)
{
    App_Assistant *s = &app->assistant;
    if (app->db == nullptr) {
        return;
    }
    UI_State *ui = app->ui;
    UI_Id id = app_assistant_bubble_id();
    f32 lift = app->footer_h; // acima do rodapé preso ao pé da tela
    // Consultados a cada quadro: os dois sentidos animam. Reaberto do zero, o balão já nasce no
    // tamanho escolhido (o expandir não anima de fora da tela).
    f32 shown =
        ui_anim_f32(ui, id, APP_PROP_ENTER, s->open ? 1.0f : 0.0f,
                    (UI_Motion) {.duration_ms = s->open ? 440u : 280u, .curve = UI_CURVE_LINEAR});
    f32 wide = ui_anim_f32(
        ui, id, APP_PROP_WIDTH, s->expanded ? 1.0f : 0.0f,
        (UI_Motion) {.duration_ms = shown > 0.0f ? 340u : 0u, .curve = UI_CURVE_LINEAR});
    // Em uso: o último clique, o arrasto, o ponteiro em cima ou o foco em qualquer controle do
    // balão (só o campo contava, e o Tab num link da resposta o deixava esmaecido).
    Rect focused = ui_rect(ui, ui_focus_id(ui));
    bool focus_inside = ui_focus_id(ui) != 0 &&
                        rect_contains(ui_rect(ui, id), v2(focused.x0 + 1.0f, focused.y0 + 1.0f));
    bool engaged =
        s->engaged || s->dragging || focus_inside || rect_contains(ui_rect(ui, id), app->mouse);
    f32 focus = ui_anim_f32(ui, id, APP_PROP_ALPHA, engaged ? 1.0f : 0.0f,
                            ui_motion(engaged ? UI_DURATION_MEDIUM : 520u));
    // Os textos compostos acompanham o balão à vista (aberto ou fechando), por qualquer caminho que
    // o tenha aberto; quando ele some, saem.
    if ((shown > 0.0f) != s->docs_on) {
        s->docs_on = shown > 0.0f;
        app_assistant_docs(app);
    }
    if (shown > 0.0f) {
        app_assistant_bubble(app, lift, shown, app_assist_in_out(wide), focus);
        app->doc_views_inert = false;
    } else {
        s->dragging = false;
        s->settling = false;
    }
    app_assistant_fab(app, lift);
    s->had_focus = ui_focus_id(ui) == app_assistant_input_id();
}
