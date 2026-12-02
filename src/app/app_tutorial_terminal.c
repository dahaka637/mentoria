// app_tutorial_terminal.c — a cena do terminal no tutorial (docs/design-visual.md, "Tutoriais").
//
// A parada "Colar no Claude Code" (APP_TOUR_SCENE) mostra o caminho inteiro numa janela de terminal
// desenhada pelo app: o terminal aberto, `claude` digitado, o Claude Code abrindo, as instruções
// coladas, o pedido de licença respondido, o agente se registrando e respondendo. Ao lado (embaixo,
// numa janela estreita), os quatro passos da parada acompanham a cena, e as teclas de cada gesto
// aparecem na borda da janela. Nada roda de verdade: a cena é um roteiro de tempo, cada quadro sai
// do tempo desde o começo dela (tour_scene_ms), e o "Rever" a recomeça.
//
// O terminal é escuro nos dois temas, como os de verdade, com as cores do Claude Code; a barra de
// cima é a do Windows Terminal no Windows e a do terminal do GNOME no Linux. A letra é a JetBrains
// Mono do app: o recorte dela não tem as caixas nem os blocos, então as bordas, o ⎿ dos resultados
// e o mascote do Claude Code são retângulos na grade, e o indicador de trabalho é o asterisco dos
// ícones.

// ---- O roteiro ----------------------------------------------------------------------------------

// Os momentos da cena, em ms desde o começo dela.
enum : u32 {
    SCENE_TYPE = 1200,        // "claude" começa a ser digitado (SCENE_TYPE_MS por letra)
    SCENE_RUN_KEY = 2300,     // Enter
    SCENE_CLAUDE = 2700,      // o Claude Code abre
    SCENE_PASTE_STEP = 3800,  // o passo 2 começa
    SCENE_PASTE_KEY = 4800,   // as teclas de colar
    SCENE_PASTED = 5050,      // o texto colado aparece no campo, resumido
    SCENE_SEND_KEY = 6700,    // Enter
    SCENE_SENT = 6950,        // a mensagem sobe e o indicador de trabalho começa
    SCENE_SAY = 7900,         // a primeira fala
    SCENE_READ = 8700,        // a leitura do brain
    SCENE_READ_DONE = 9300,   // e o resultado dela
    SCENE_ASK = 10200,        // o registro pede licença (o passo 3)
    SCENE_DOWN_KEY = 12500,   // ↓: a opção 2
    SCENE_OK_KEY = 13900,     // Enter
    SCENE_ALLOWED = 14150,    // a licença dada: o registro roda
    SCENE_REGISTERED = 14900, // e o resultado dele
    SCENE_TEST = 15500,       // o teste, já sem pedir
    SCENE_TESTED = 16400,     // e o resultado dele
    SCENE_DONE = 17300,       // a resposta final (o passo 4); o indicador para
    SCENE_END = 18600,        // a cena acabou: o passo 4 ganha o ✓ e o cursor para de piscar
};

#define SCENE_TYPE_MS    110u  // uma letra de "claude"
#define SCENE_KEY_MS     1100u // as teclas à vista
#define SCENE_IN_MS      140u  // o que aparece no terminal entra esmaecendo
#define SCENE_BLINK_MS   530u  // o cursor pisca
#define SCENE_COMMAND    "claude"
#define SCENE_STEP_COUNT 4u

// O começo de cada passo do painel.
static const u32 SCENE_STEP_AT[SCENE_STEP_COUNT] = {0, SCENE_PASTE_STEP, SCENE_ASK, SCENE_DONE};

// As teclas de cada gesto, na borda de baixo do terminal, com o que ele faz ao lado.
typedef struct Tour_SceneKeys {
    u32 at;
    const char *keys[3];
    const char *does;
} Tour_SceneKeys;

static const Tour_SceneKeys SCENE_KEYS[] = {
    {SCENE_RUN_KEY, {"Enter"}, "abre o Claude Code"},
#ifdef _WIN32
    {SCENE_PASTE_KEY, {"Ctrl", "V"}, "cola as instruções"},
#else
    // No terminal do Linux, o Ctrl+V é outra coisa.
    {SCENE_PASTE_KEY, {"Ctrl", "Shift", "V"}, "cola as instruções"},
#endif
    {SCENE_SEND_KEY, {"Enter"}, "envia"},
    {SCENE_DOWN_KEY, {"↓"}, "escolhe a opção 2"},
    {SCENE_OK_KEY, {"Enter"}, "confirma"},
};

// O tempo da cena agora (ms; 0 antes do começo), parado um pouco depois do fim.
static u32 tour_scene_ms(const App *app)
{
    const App_Tutorial *t = &app->tour;
    if (app->time_us <= t->scene_at_us) {
        return 0;
    }
    return (u32) MIN((app->time_us - t->scene_at_us) / 1000u, (u64) SCENE_END + 1000u);
}

// O passo da cena no tempo `ms`: 0 a 3, e SCENE_STEP_COUNT depois do fim (todos feitos).
static u32 tour_scene_step(u32 ms)
{
    if (ms >= SCENE_END) {
        return SCENE_STEP_COUNT;
    }
    u32 step = 0;
    while (step + 1u < SCENE_STEP_COUNT && ms >= SCENE_STEP_AT[step + 1u]) {
        step++;
    }
    return step;
}

// Quanto do passo `step` já foi (0 a 1), no tempo `ms`.
static f32 tour_scene_progress(u32 step, u32 ms)
{
    u32 from = SCENE_STEP_AT[MIN(step, SCENE_STEP_COUNT - 1u)];
    u32 to = step + 1u < SCENE_STEP_COUNT ? SCENE_STEP_AT[step + 1u] : SCENE_END;
    return f32_clamp((f32) ((i64) ms - (i64) from) / (f32) (to - from), 0.0f, 1.0f);
}

// O próximo instante (ms) em que a cena muda sozinha depois de `ms`, sem contar o movimento (com
// "Reduzir movimento", o app só acorda nesses); UINT32_MAX depois do fim.
static u32 tour_scene_next_ms(u32 ms)
{
    static const u32 MOMENTS[] = {SCENE_TYPE,      SCENE_RUN_KEY, SCENE_CLAUDE,    SCENE_PASTE_STEP,
                                  SCENE_PASTE_KEY, SCENE_PASTED,  SCENE_SEND_KEY,  SCENE_SENT,
                                  SCENE_SAY,       SCENE_READ,    SCENE_READ_DONE, SCENE_ASK,
                                  SCENE_DOWN_KEY,  SCENE_OK_KEY,  SCENE_ALLOWED,   SCENE_REGISTERED,
                                  SCENE_TEST,      SCENE_TESTED,  SCENE_DONE,      SCENE_END};
    u32 next = UINT32_MAX;
    for (u32 i = 0; i < ARRAY_COUNT(MOMENTS); i++) {
        next = MOMENTS[i] > ms ? MIN(next, MOMENTS[i]) : next;
    }
    for (u32 i = 0; i < ARRAY_COUNT(SCENE_KEYS); i++) {
        u32 gone = SCENE_KEYS[i].at + SCENE_KEY_MS;
        next = gone > ms ? MIN(next, gone) : next;
    }
    return next;
}

// Os nós da cena, com ids fixos (os testes acham o terminal, o painel e as teclas por eles).
static UI_Id tour_scene_term_id(void) { return ui_id_in(0, S8("tutorial-terminal")); }
static UI_Id tour_scene_panel_id(void) { return ui_id_in(0, S8("tutorial-cena-painel")); }
static UI_Id tour_scene_keys_id(void) { return ui_id_in(0, S8("tutorial-teclas")); }

// ---- O terminal ---------------------------------------------------------------------------------

#define TOUR_TERM_COLS     76u   // as colunas que as falas pedem (a letra diminui até caberem)
#define TOUR_TERM_ROWS     26u   // as linhas da cena mais alta (a resposta final com o campo)
#define TOUR_TERM_MIN_ROWS 12u   // numa janela baixa, a letra diminui até caberem estas
#define TOUR_TERM_FONT     14.0f // a letra (dp), no máximo
#define TOUR_TERM_FONT_MIN 10.0f
#define TOUR_TERM_LINE     1.42f // a altura da linha, em ems
#define TOUR_TERM_PAD_X    16.0f
#define TOUR_TERM_PAD_Y    12.0f
#define TOUR_TERM_BAR      38.0f // a barra de cima
#define TOUR_TERM_MAX_W    780.0f
#define TOUR_TERM_RADIUS   10.0f
#define TOUR_SCENE_PANEL_W 360.0f
#define TOUR_SCENE_GAP     28.0f
#define TOUR_SCENE_WIDE    1000.0f // daqui para cima, o painel ao lado do terminal; abaixo, embaixo
#define TOUR_SCENE_EDGE    24.0f   // da janela à cena
#define TOUR_SCENE_KEYS    24.0f   // abaixo do terminal, a metade de baixo das teclas

// As cores do terminal: o Claude Code no tema escuro dele, sobre o fundo do Windows Terminal.
#define TERM_BG         color_rgba(18, 18, 18, 255)
#define TERM_BAR        color_rgba(32, 32, 32, 255)
#define TERM_TEXT       color_rgba(235, 235, 235, 255)
#define TERM_SHELL      color_rgba(204, 204, 204, 255)
#define TERM_DIM        color_rgba(153, 153, 153, 255)
#define TERM_RULE       color_rgba(102, 102, 102, 255)
#define TERM_CLAUDE     color_rgba(215, 119, 87, 255)
#define TERM_SHIMMER    color_rgba(250, 178, 150, 255)
#define TERM_GREEN      color_rgba(78, 186, 101, 255)
#define TERM_PERMISSION color_rgba(177, 185, 249, 255)
#define TERM_USER_BG    color_rgba(55, 55, 55, 255)
#define TERM_COMMAND    color_rgba(249, 241, 165, 255) // o comando no PowerShell (o amarelo dele)
#define TERM_HOST       color_rgba(138, 226, 52, 255)  // o usuário@máquina no Linux
#define TERM_PATH       color_rgba(114, 159, 207, 255) // e a pasta

// O sistema da cena: o Windows Terminal com o PowerShell, ou o terminal do GNOME com o bash. Nos
// desenhos, um valor em vez de um #ifdef, para os dois compilarem (e passarem pelo -Werror) nos
// dois sistemas; nos textos, a pasta de quem usa e a do brain.
#ifdef _WIN32
#    define TERM_WINDOWS true
#    define TERM_HOME    "C:\\Users\\voce"
#    define TERM_BRAIN   "AppData\\Roaming\\concurseiro\\brain\\README.md"
#else
#    define TERM_WINDOWS false
#    define TERM_HOME    "~"
#    define TERM_BRAIN   "~/.local/share/concurseiro/brain/README.md"
#endif

// A grade do terminal: onde o roteiro escreve. As linhas contam de cima (`row`); a rolagem sobe as
// que não cabem, como num terminal de verdade. A primeira passada só conta (draw false), para a
// rolagem; a segunda desenha.
typedef struct Tour_Term {
    App *app;
    UI_TextStyle mono;
    f32 cell;   // a largura de uma coluna (dp)
    f32 line;   // a altura de uma linha (dp)
    f32 width;  // a largura da grade (dp)
    f32 height; // a altura visível dela (dp)
    u32 cols;   // as colunas que cabem
    u32 row;    // a linha em que o roteiro escreve
    f32 scroll; // as linhas que subiram (animado)
    u32 ms;     // o tempo da cena
    bool draw;  // false: só conta as linhas
    bool still; // "Reduzir movimento": nada pisca, desliza nem esmaece
} Tour_Term;

// O topo (dp, na grade) da linha `row`.
static f32 term_y(const Tour_Term *tm, f32 row) { return (row - tm->scroll) * tm->line; }

// Se alguma parte da linha `row` está à vista.
static bool term_shown(const Tour_Term *tm, f32 row)
{
    f32 y = term_y(tm, row);
    return tm->draw && y + tm->line > 0.0f && y < tm->height;
}

// A opacidade do que aparece no tempo `at`: entra em SCENE_IN_MS (inteiro sem movimento).
static f32 term_in(const Tour_Term *tm, u32 at)
{
    if (tm->ms < at) {
        return 0.0f;
    }
    return tm->still ? 1.0f : f32_clamp((f32) (tm->ms - at) / (f32) SCENE_IN_MS, 0.0f, 1.0f);
}

// `text` na coluna `col` da linha `row`, na cor `color` com a opacidade `alpha`; `bold` engrossa (a
// JetBrains Mono do app só tem o regular: o texto vai de novo, 0,6 dp à direita). Devolve a coluna
// depois dele (a fonte é mono: uma coluna por caractere).
static f32 term_put(Tour_Term *tm, f32 col, u32 row, Str8 text, Color color, f32 alpha, bool bold)
{
    f32 end = col + (f32) app_tour_chars(text);
    if (text.len == 0 || alpha <= 0.0f || !term_shown(tm, (f32) row)) {
        return end;
    }
    UI_TextStyle style = tm->mono;
    style.color = color;
    for (u32 pass = 0; pass < (bold ? 2u : 1u); pass++) {
        UI_Style box = {
            .float_offset = {col * tm->cell + 0.6f * (f32) pass, term_y(tm, (f32) row)},
            .fade = 1.0f - alpha,
        };
        UI_NODE(tm->app->ui, 0, UI_NODE_ABSOLUTE, &box) { ui_text(tm->app->ui, text, &style); }
    }
    return end;
}

// O cursor de bloco na coluna `col` da linha `row`: aceso com `on`.
static void term_caret(Tour_Term *tm, f32 col, u32 row, bool on)
{
    if (on && term_shown(tm, (f32) row)) {
        f32 h = tm->line * 0.74f;
        app_rect(tm->app, col * tm->cell, term_y(tm, (f32) row) + (tm->line - h) * 0.5f, tm->cell,
                 h, app_alpha(TERM_TEXT, 0.85f), 1.0f);
    }
}

// O ● das falas e das ferramentas na primeira coluna da linha `row`: um círculo de meio em, como o
// ⏺ que o Claude Code usa (o ● da fonte sai pequeno).
static void term_dot(Tour_Term *tm, u32 row, Color color, f32 alpha)
{
    if (alpha <= 0.0f || !term_shown(tm, (f32) row)) {
        return;
    }
    f32 d = roundf(tm->mono.size * 0.5f);
    app_rect(tm->app, (tm->cell - d) * 0.5f, term_y(tm, (f32) row) + (tm->line - d) * 0.5f, d, d,
             app_alpha(color, alpha), d * 0.5f);
}

// O cursor pisca (aceso na primeira metade de cada ciclo); sem movimento e depois do fim, aceso.
static bool term_blink(const Tour_Term *tm)
{
    return tm->still || tm->ms >= SCENE_END || (tm->ms / SCENE_BLINK_MS) % 2u == 0u;
}

// O ⎿ de um resultado, na coluna `col` da linha `row`: um traço que desce e vira à direita.
static void term_elbow(Tour_Term *tm, f32 col, u32 row, Color color)
{
    if (!term_shown(tm, (f32) row)) {
        return;
    }
    f32 x = (col + 0.35f) * tm->cell;
    f32 y0 = term_y(tm, (f32) row) + tm->line * 0.16f;
    f32 y1 = term_y(tm, (f32) row) + tm->line * 0.56f;
    app_rect(tm->app, x, y0, 1.0f, y1 - y0 + 1.0f, color, 0.0f);
    app_rect(tm->app, x, y1, tm->cell * 1.2f, 1.0f, color, 0.0f);
}

// Uma régua na largura da grade, no meio da linha `row` (as do campo do Claude Code).
static void term_rule(Tour_Term *tm, u32 row)
{
    if (term_shown(tm, (f32) row)) {
        app_rect(tm->app, 0.0f, term_y(tm, (f32) row) + floorf(tm->line * 0.5f), tm->width, 1.0f,
                 TERM_RULE, 0.0f);
    }
}

// O mascote do Claude Code na linha `row` (tour_mascot, com a meia célula do terminal).
static void term_mascot(Tour_Term *tm, u32 row, f32 alpha)
{
    if (!tm->draw || alpha <= 0.0f) {
        return;
    }
    tour_mascot(tm->app, 0.0f, term_y(tm, (f32) row), tm->cell * 0.5f, tm->line * 0.5f,
                app_alpha(TERM_CLAUDE, alpha));
}

// ---- O conteúdo ---------------------------------------------------------------------------------

// O prompt do shell na linha `row`; devolve a coluna depois dele.
static f32 term_prompt(Tour_Term *tm, u32 row)
{
    if (TERM_WINDOWS) {
        return term_put(tm, 0.0f, row, S8("PS " TERM_HOME "> "), TERM_SHELL, 1.0f, false);
    }
    f32 col = term_put(tm, 0.0f, row, S8("voce@computador"), TERM_HOST, 1.0f, true);
    col = term_put(tm, col, row, S8(":"), TERM_SHELL, 1.0f, false);
    col = term_put(tm, col, row, S8("~"), TERM_PATH, 1.0f, true);
    return term_put(tm, col, row, S8("$ "), TERM_SHELL, 1.0f, false);
}

// Antes do Claude Code: o shell, `claude` digitado letra a letra e o Enter.
static void term_shell(Tour_Term *tm)
{
    u32 ms = tm->ms;
    u32 count = (u32) (sizeof(SCENE_COMMAND) - 1u);
    u32 typed = ms < SCENE_TYPE ? 0u
                : tm->still     ? count
                                : MIN((ms - SCENE_TYPE) / SCENE_TYPE_MS + 1u, count);
    u32 row = tm->row++;
    f32 col = term_prompt(tm, row);
    Color command = TERM_WINDOWS ? TERM_COMMAND : TERM_SHELL;
    col = term_put(tm, col, row, str8_prefix(S8(SCENE_COMMAND), typed), command, 1.0f, false);
    if (ms >= SCENE_RUN_KEY) {
        term_caret(tm, 0.0f, tm->row++, true); // o Enter: o comando roda, o cursor desce
        return;
    }
    bool typing = typed > 0u && typed < count;
    term_caret(tm, col, row, typing || term_blink(tm));
}

// Uma fala do Claude Code: o ● claro e as linhas, a partir do tempo `at`, e a linha em branco.
static void term_say(Tour_Term *tm, u32 at, const Str8 *lines, u32 count)
{
    f32 a = term_in(tm, at);
    for (u32 i = 0; i < count; i++) {
        u32 row = tm->row++;
        if (i == 0) {
            term_dot(tm, row, TERM_TEXT, a);
        }
        term_put(tm, 2.0f, row, lines[i], TERM_TEXT, a, false);
    }
    tm->row++;
}

// Uma ferramenta, do tempo `at`: "● Nome(argumento)", o ● cinza (parado na espera da licença,
// piscando enquanto roda a partir de `run_at`, verde quando acaba em `done_at`) e o resultado
// embaixo, com o ⎿.
static void term_tool(Tour_Term *tm, u32 at, u32 run_at, u32 done_at, Str8 name, Str8 arg,
                      Str8 result)
{
    u32 ms = tm->ms;
    f32 a = term_in(tm, at);
    bool done = ms >= done_at;
    bool running = ms >= run_at && !done;
    f32 blink = running && !tm->still && (ms / 450u) % 2u == 1u ? 0.3f : 1.0f;
    u32 row = tm->row++;
    term_dot(tm, row, done ? TERM_GREEN : TERM_DIM, a * blink);
    f32 col = term_put(tm, 2.0f, row, name, TERM_TEXT, a, true);
    col = term_put(tm, col, row, S8("("), TERM_TEXT, a, false);
    col = term_put(tm, col, row, arg, TERM_TEXT, a, false);
    term_put(tm, col, row, S8(")"), TERM_TEXT, a, false);
    if (done) {
        u32 below = tm->row++;
        f32 b = term_in(tm, done_at);
        term_elbow(tm, 2.0f, below, app_alpha(TERM_DIM, b));
        term_put(tm, 5.0f, below, result, TERM_DIM, b, false);
    }
    tm->row++;
}

// O indicador de trabalho: o asterisco laranja que pulsa, "Clauding…" com o brilho que corre pelas
// letras e o "(esc to interrupt)"; e a linha em branco.
static void term_spinner(Tour_Term *tm)
{
    u32 row = tm->row++;
    tm->row++;
    if (!term_shown(tm, (f32) row)) {
        return;
    }
    App *app = tm->app;
    u32 ms = tm->ms;
    static const f32 PULSE[] = {0.55f, 0.68f, 0.82f, 0.95f, 0.82f, 0.68f};
    f32 scale = tm->still ? 0.82f : PULSE[(ms / 120u) % ARRAY_COUNT(PULSE)];
    app_icon_ex(app, app_icon_for_name(app, S8("asterisk")), tm->mono.size, TERM_CLAUDE,
                tm->cell * 0.5f, term_y(tm, (f32) row) + tm->line * 0.5f, scale, 1.0f);
    Str8 word = S8("Clauding…");
    u32 letters = app_tour_chars(word);
    f32 head = (f32) ((ms / 70u) % (letters + 8u)) - 3.0f; // o brilho anda de letra em letra
    u64 at = 0;
    for (u32 i = 0; i < letters; i++) {
        u64 next = at + 1u;
        while (next < word.len && (word.data[next] & 0xC0u) == 0x80u) {
            next++;
        }
        f32 glow = tm->still ? 0.0f : f32_clamp(1.0f - fabsf((f32) i - head) / 2.5f, 0.0f, 1.0f);
        term_put(tm, 2.0f + (f32) i, row, str8(word.data + at, next - at),
                 color_mix(TERM_CLAUDE, TERM_SHIMMER, glow), 1.0f, false);
        at = next;
    }
    term_put(tm, 3.0f + (f32) letters, row, S8("(esc to interrupt)"), TERM_DIM, 1.0f, false);
}

// O campo do Claude Code: as réguas, o "> " com o que há nele (a dica, o texto colado resumido ou
// nada) e o cursor, e a linha das dicas embaixo; antes, o indicador, enquanto ele trabalha.
static void term_input(Tour_Term *tm)
{
    u32 ms = tm->ms;
    if (ms >= SCENE_SENT && ms < SCENE_DONE) {
        term_spinner(tm);
    }
    term_rule(tm, tm->row++);
    u32 row = tm->row++;
    term_put(tm, 0.0f, row, S8(">"), TERM_TEXT, 1.0f, false);
    bool on = term_blink(tm);
    if (ms < SCENE_PASTED) {
        // A dica, com o cursor sobre a primeira letra (como o Claude Code a mostra).
        term_caret(tm, 2.0f, row, on);
        term_put(tm, 2.0f, row, S8("T"), on ? TERM_BG : TERM_DIM, 1.0f, false);
        term_put(tm, 3.0f, row, S8("ry \"fix lint errors\""), TERM_DIM, 1.0f, false);
    } else if (ms < SCENE_SENT) {
        f32 col = term_put(tm, 2.0f, row, S8("[Pasted text #1 +13 lines]"), TERM_TEXT,
                           term_in(tm, SCENE_PASTED), false);
        term_caret(tm, col, row, on);
    } else {
        term_caret(tm, 2.0f, row, on);
    }
    term_rule(tm, tm->row++);
    term_put(tm, 2.0f, tm->row++, S8("? for shortcuts"), TERM_DIM, 1.0f, false);
}

// O pedido de licença do registro, no lugar do campo: a caixa com a borda da licença, o comando,
// o que ele faz, a pergunta e as três opções (o ❯ na escolhida: a 1, e a 2 depois da seta).
static void term_permission(Tour_Term *tm)
{
    u32 top = tm->row;
    tm->row += 12u;
    if (!tm->draw) {
        return;
    }
    f32 a = term_in(tm, SCENE_ASK + 120u);
    Color border = app_alpha(TERM_PERMISSION, a);
    if (term_shown(tm, (f32) top) || term_shown(tm, (f32) top + 11.0f)) {
        f32 y0 = term_y(tm, (f32) top + 0.5f);
        f32 y1 = term_y(tm, (f32) top + 11.5f);
        UI_Style box = app_place(tm->cell * 0.5f, y0, tm->width - tm->cell, y1 - y0);
        box.border_color = border;
        box.border_width = 1.0f;
        box.radius = ui_corners_all(tm->cell * 0.9f);
        UI_NODE(tm->app->ui, 0, UI_NODE_ABSOLUTE, &box) {}
    }
    bool second = tm->ms >= SCENE_DOWN_KEY + 140u;
    term_put(tm, 2.0f, top + 1u, S8("Bash command"), TERM_PERMISSION, a, true);
    term_put(tm, 4.0f, top + 3u, S8("mentoria-agente agente registrar --tipo claude --comando …"),
             TERM_TEXT, a, false);
    term_put(tm, 4.0f, top + 4u, S8("Registra o Claude Code como o agente do MentorIA"), TERM_DIM,
             a, false);
    term_put(tm, 2.0f, top + 6u, S8("Do you want to proceed?"), TERM_TEXT, a, false);
    term_put(tm, 2.0f, top + (second ? 8u : 7u), S8("❯"), TERM_PERMISSION, a, false);
    term_put(tm, 4.0f, top + 7u, S8("1. Yes"), second ? TERM_TEXT : TERM_PERMISSION, a, false);
    Color option = second ? TERM_PERMISSION : TERM_TEXT;
    term_put(tm, 4.0f, top + 8u, S8("2. Yes, and don't ask again for mentoria-agente commands in"),
             option, a, false);
    term_put(tm, 7.0f, top + 9u, S8(TERM_HOME), option, a, false);
    term_put(tm, 4.0f, top + 10u, S8("3. No, and tell Claude what to do differently (esc)"),
             TERM_TEXT, a, false);
}

// Depois do `claude`: o cabeçalho com o mascote, a conversa até onde a cena chegou e, embaixo, o
// campo (ou o pedido de licença).
static void term_claude(Tour_Term *tm)
{
    u32 ms = tm->ms;
    f32 a = term_in(tm, SCENE_CLAUDE);
    u32 head = tm->row;
    tm->row += 4u;
    term_mascot(tm, head, a);
    f32 col = term_put(tm, 11.0f, head, S8("Claude Code"), TERM_TEXT, a, true);
    term_put(tm, col + 1.0f, head, S8("v2.1"), TERM_DIM, a, false);
    term_put(tm, 11.0f, head + 1u, S8("Sonnet 5.5 · Claude Pro"), TERM_DIM, a, false);
    term_put(tm, 11.0f, head + 2u, S8(TERM_HOME), TERM_DIM, a, false);
    if (ms >= SCENE_SENT) {
        u32 row = tm->row++;
        tm->row++;
        f32 b = term_in(tm, SCENE_SENT);
        if (term_shown(tm, (f32) row)) {
            app_rect(tm->app, -4.0f, term_y(tm, (f32) row), tm->width + 8.0f, tm->line,
                     app_alpha(TERM_USER_BG, b), 2.0f);
        }
        f32 at = term_put(tm, 0.0f, row, S8("> "), TERM_DIM, b, false);
        term_put(tm, at, row, S8("[Pasted text #1 +13 lines]"), TERM_TEXT, b, false);
    }
    if (ms >= SCENE_SAY) {
        Str8 say[] = {S8("Vou me configurar como o assistente do MentorIA. Primeiro, o brain.")};
        term_say(tm, SCENE_SAY, say, ARRAY_COUNT(say));
    }
    if (ms >= SCENE_READ) {
        term_tool(tm, SCENE_READ, SCENE_READ, SCENE_READ_DONE, S8("Read"), S8(TERM_BRAIN),
                  S8("Read 186 lines"));
    }
    if (ms >= SCENE_ASK) {
        term_tool(tm, SCENE_ASK, SCENE_ALLOWED, SCENE_REGISTERED, S8("Bash"),
                  S8("mentoria-agente agente registrar --tipo claude --comando …"),
                  S8("{\"tipo\":\"claude\",\"nome\":\"Claude Code\",\"perfil\":\"restrito\",…}"));
    }
    if (ms >= SCENE_TEST) {
        term_tool(tm, SCENE_TEST, SCENE_TEST, SCENE_TESTED, S8("Bash"),
                  S8("mentoria-agente agente testar"),
                  S8("{\"ok\":true,\"mensagem\":\"Conectado: a CLI respondeu.\",\"janelas\":2}"));
    }
    if (ms >= SCENE_DONE) {
        Str8 done[] = {
            S8("Pronto! Estou configurado como o assistente do MentorIA:"),
            S8("- registrado como Claude Code, no perfil restrito;"),
            S8("- teste de conexão: a CLI respondeu."),
            S8("Agora é só conversar comigo pelo assistente do app."),
        };
        term_say(tm, SCENE_DONE, done, ARRAY_COUNT(done));
    }
    if (ms >= SCENE_ASK && ms < SCENE_ALLOWED) {
        term_permission(tm);
    } else {
        term_input(tm);
    }
}

// O conteúdo inteiro da grade no tempo da cena.
static void term_content(Tour_Term *tm)
{
    tm->row = 0;
    if (tm->ms < SCENE_CLAUDE) {
        term_shell(tm);
    } else {
        term_claude(tm);
    }
}

// ---- A janela do terminal -----------------------------------------------------------------------

// Os botões da janela do Windows à direita da barra de `width` dp (o minimizar, o maximizar e o
// fechar): 46 dp cada, só os traços.
static void term_buttons_windows(App *app, f32 width)
{
    Color glyph = color_rgba(220, 220, 220, 255);
    f32 x = width - 46.0f * 3.0f;
    f32 cy = TOUR_TERM_BAR * 0.5f;
    app_rect(app, x + 18.0f, cy, 10.0f, 1.0f, glyph, 0.0f);
    app_outline_rect(app, x + 46.0f + 18.0f, cy - 5.0f, 10.0f, 10.0f, 0, glyph, 1.5f);
    app_icon(app, app->icons[APP_ICON_XMARK], 13.0f, glyph, x + 92.0f + 23.0f, cy);
}

// Os do GNOME: círculos de 24 dp com o ícone no meio.
static void term_buttons_gnome(App *app, f32 width)
{
    static const char *const NAMES[] = {"window-minimize", "window-maximize", "xmark"};
    for (u32 i = 0; i < 3; i++) {
        f32 cx = width - 22.0f - 32.0f * (f32) (2u - i);
        app_rect(app, cx - 12.0f, TOUR_TERM_BAR * 0.5f - 12.0f, 24.0f, 24.0f,
                 color_rgba(255, 255, 255, 26), 12.0f);
        app_icon(app, app_icon_for_name(app, str8_cstr(NAMES[i])), 10.0f,
                 color_rgba(220, 220, 220, 255), cx, TOUR_TERM_BAR * 0.5f);
    }
}

// A barra do Windows Terminal: a aba do perfil (o PowerShell), da cor do terminal e encostada
// embaixo, que troca de título quando o Claude Code abre (o asterisco laranja e "Claude Code"), o
// + e o ⌄, e os botões da janela.
static void term_bar_windows(App *app, f32 width, bool claude)
{
    UI_TextStyle title = app_text_style(app->fonts.regular, 12.5f, color_rgba(240, 240, 240, 255));
    f32 tab_w = MIN(240.0f, width * 0.42f);
    UI_Style tab = app_place(8.0f, 6.0f, tab_w, TOUR_TERM_BAR - 6.0f);
    tab.background = TERM_BG;
    tab.radius = (UI_Corners) {7.0f, 7.0f, 0.0f, 0.0f};
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &tab) {}
    f32 cy = 6.0f + (TOUR_TERM_BAR - 6.0f) * 0.5f;
    // O ícone do perfil: o quadrado azul com o >_.
    app_rect(app, 20.0f, cy - 8.0f, 16.0f, 16.0f, color_rgba(1, 88, 168, 255), 3.0f);
    app_icon(app, app_icon_for_name(app, S8("terminal")), 9.0f, color_rgba(255, 255, 255, 255),
             28.0f, cy);
    f32 x = 44.0f;
    if (claude) {
        app_icon(app, app_icon_for_name(app, S8("asterisk")), 11.0f, TERM_CLAUDE, x + 6.0f, cy);
        x += 16.0f;
    }
    app_text_box(app, claude ? S8("Claude Code") : S8("Windows PowerShell"), &title, x,
                 app_baseline_center(app, 6.0f, TOUR_TERM_BAR - 6.0f, &title),
                 tab_w - (x - 8.0f) - 30.0f, UI_ALIGN_START);
    Color faint = color_rgba(200, 200, 200, 255);
    app_icon(app, app->icons[APP_ICON_XMARK], 10.0f, faint, 8.0f + tab_w - 16.0f, cy);
    app_icon(app, app->icons[APP_ICON_PLUS], 11.0f, faint, 8.0f + tab_w + 20.0f, cy);
    app_icon(app, app->icons[APP_ICON_CHEVRON_DOWN], 9.0f, faint, 8.0f + tab_w + 48.0f, cy);
    term_buttons_windows(app, width);
}

// A barra do terminal do GNOME: o título no meio (o usuário e a pasta; com o Claude Code, o
// asterisco e o nome dele) e os botões redondos.
static void term_bar_gnome(App *app, f32 width, bool claude)
{
    UI_TextStyle title = app_text_style(app->fonts.semibold, 12.5f, color_rgba(240, 240, 240, 255));
    Str8 name = claude ? S8("Claude Code") : S8("voce@computador: ~");
    f32 text_w = app_measure(&title, name) + (claude ? 18.0f : 0.0f);
    f32 x = roundf((width - text_w) * 0.5f);
    if (claude) {
        app_icon(app, app_icon_for_name(app, S8("asterisk")), 11.0f, TERM_CLAUDE, x + 5.0f,
                 TOUR_TERM_BAR * 0.5f);
        x += 18.0f;
    }
    app_text_fit(app, name, &title, x, app_baseline_center(app, 0.0f, TOUR_TERM_BAR, &title));
    term_buttons_gnome(app, width);
}

// A barra de cima, dentro da borda de 1 dp da janela: a do Windows Terminal no Windows, a do
// terminal do GNOME no Linux.
static void term_bar(App *app, f32 width, bool claude)
{
    UI_Style bar = app_place(1.0f, 1.0f, width - 2.0f, TOUR_TERM_BAR - 1.0f);
    bar.background = TERM_BAR;
    bar.radius = (UI_Corners) {TOUR_TERM_RADIUS - 1.0f, TOUR_TERM_RADIUS - 1.0f, 0.0f, 0.0f};
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &bar) {}
    if (TERM_WINDOWS) {
        term_bar_windows(app, width, claude);
    } else {
        term_bar_gnome(app, width, claude);
    }
}

// A janela do terminal em (x, y), de `w` × `h` dp, com a letra `font`: a sombra, a moldura, a barra
// e a grade, que rola para a última linha caber.
static void term_window(App *app, f32 x, f32 y, f32 w, f32 h, f32 font, u32 ms, f32 alpha, f32 rise)
{
    UI_State *ui = app->ui;
    UI_Style frame = app_place(x, y, w, h);
    frame.fade = 1.0f - alpha;
    frame.translate = (V2) {0.0f, rise};
    UI_NODE(ui, tour_scene_term_id(), UI_NODE_ABSOLUTE, &frame)
    {
        ui_semantic(ui, &(UI_Semantic) {
                            .role = UI_ROLE_IMAGE,
                            .name = S8("O Claude Code no terminal (simulação)"),
                        });
        // A sombra (escura nos dois temas) e a janela com a borda clara de 1 dp.
        for (u32 k = 4; k >= 1; k--) {
            f32 grow = 4.0f * (f32) k;
            app_rect(app, -grow, -grow + 6.0f, w + 2.0f * grow, h + 2.0f * grow,
                     color_rgba(0, 0, 0, (u8) (36u / k)), TOUR_TERM_RADIUS + grow);
        }
        app_outline_rect(app, 0.0f, 0.0f, w, h, TERM_BG, color_rgba(255, 255, 255, 30),
                         TOUR_TERM_RADIUS);
        term_bar(app, w, ms >= SCENE_CLAUDE);
        Tour_Term tm = {
            .app = app,
            .mono = app_text_style(app->fonts.mono, font, TERM_TEXT),
            .ms = ms,
            .still = app->state.reduce_motion,
        };
        tm.cell = app_measure(&tm.mono, S8("M"));
        tm.line = roundf(font * TOUR_TERM_LINE);
        tm.mono.line_height = tm.line / font_vmetrics(tm.mono.font, font).line_height;
        tm.width = w - 2.0f * TOUR_TERM_PAD_X;
        tm.height = h - TOUR_TERM_BAR - 2.0f * TOUR_TERM_PAD_Y;
        tm.cols = (u32) MAX(tm.width / tm.cell, 1.0f);
        // A primeira passada conta as linhas; a rolagem sobe as que não cabem (a última fica
        // embaixo, como num terminal), deslizando um pouco.
        term_content(&tm);
        f32 rows = tm.height / tm.line;
        f32 target = MAX((f32) tm.row - rows, 0.0f);
        tm.scroll = ui_anim_f32(ui, ui_id(ui, S8("tutorial-terminal-rolagem")), TOUR_PROP_Y, target,
                                ui_motion(UI_DURATION_FAST));
        tm.draw = true;
        UI_Style body =
            app_place(TOUR_TERM_PAD_X, TOUR_TERM_BAR + TOUR_TERM_PAD_Y, tm.width, tm.height);
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE | UI_NODE_CLIP, &body) { term_content(&tm); }
    }
}

// As teclas do gesto da vez, no meio da borda de baixo do terminal (`cx`, `bottom`), e ao lado o
// que ele faz, numa pílula escura: entram subindo, o aperto as afunda 2 dp, e saem.
static void term_keys(App *app, f32 cx, f32 bottom, u32 ms)
{
    const Tour_SceneKeys *now = nullptr;
    for (u32 i = 0; i < ARRAY_COUNT(SCENE_KEYS); i++) {
        if (ms >= SCENE_KEYS[i].at && ms < SCENE_KEYS[i].at + SCENE_KEY_MS) {
            now = &SCENE_KEYS[i];
        }
    }
    if (now == nullptr) {
        return;
    }
    bool still = app->state.reduce_motion;
    u32 since = ms - now->at;
    f32 alpha = still ? 1.0f
                      : f32_clamp((f32) since / 120.0f, 0.0f, 1.0f) *
                            f32_clamp((f32) (SCENE_KEY_MS - since) / 220.0f, 0.0f, 1.0f);
    f32 lift = still ? 0.0f : 8.0f * (1.0f - f32_clamp((f32) since / 160.0f, 0.0f, 1.0f));
    f32 press = !still && since >= 200u && since < 360u ? 2.0f : 0.0f;
    UI_TextStyle label = app_text_style(app->fonts.semibold, 14.0f, color_rgba(28, 28, 30, 255));
    UI_TextStyle plus = app_text_style(app->fonts.semibold, 15.0f, color_rgba(255, 255, 255, 255));
    UI_TextStyle does = app_text_style(app->fonts.medium, 13.5f, color_rgba(245, 245, 245, 255));
    constexpr f32 H = 36.0f;
    constexpr f32 PLUS = 22.0f;
    constexpr f32 GAP = 10.0f;
    f32 widths[3] = {0};
    u32 count = 0;
    f32 keys_w = 0.0f;
    for (; count < 3 && now->keys[count] != nullptr; count++) {
        widths[count] = MAX(app_measure(&label, str8_cstr(now->keys[count])) + 26.0f, 42.0f);
        keys_w += widths[count] + (count > 0 ? PLUS : 0.0f);
    }
    Str8 says = str8_cstr(now->does);
    f32 says_w = app_measure(&does, says) + 28.0f;
    f32 total = keys_w + GAP + says_w;
    f32 x = roundf(cx - total * 0.5f);
    f32 y = roundf(bottom - H * 0.5f + lift);
    UI_Style group = app_place(x - 8.0f, y - 8.0f, total + 16.0f, H + 16.0f);
    group.fade = 1.0f - alpha;
    UI_NODE(app->ui, tour_scene_keys_id(), UI_NODE_ABSOLUTE, &group)
    {
        f32 at = 8.0f;
        for (u32 i = 0; i < count; i++) {
            if (i > 0) {
                app_text_fit(app, S8("+"), &plus, at + (PLUS - app_measure(&plus, S8("+"))) * 0.5f,
                             app_baseline_center(app, 8.0f, H, &plus));
                at += PLUS;
            }
            // A sombra, o corpo da tecla (a base mais escura embaixo) e o nome.
            app_rect(app, at, 8.0f + 4.0f, widths[i], H, color_rgba(0, 0, 0, 90), 9.0f);
            app_rect(app, at, 8.0f + press, widths[i], H - press, color_rgba(176, 180, 188, 255),
                     8.0f);
            app_rect(app, at, 8.0f + press, widths[i], H - 4.0f, color_rgba(250, 250, 251, 255),
                     8.0f);
            Str8 key = str8_cstr(now->keys[i]);
            app_text_fit(app, key, &label, at + (widths[i] - app_measure(&label, key)) * 0.5f,
                         app_baseline_center(app, 8.0f + press, H - 4.0f, &label));
            at += widths[i];
        }
        // O que o gesto faz, legível sobre o terminal e sobre o véu.
        at += GAP;
        app_outline_rect(app, at, 8.0f, says_w, H, color_rgba(28, 28, 30, 240),
                         color_rgba(255, 255, 255, 36), H * 0.5f);
        app_text_fit(app, says, &does, at + 14.0f, app_baseline_center(app, 8.0f, H, &does));
    }
}

// ---- O painel dos passos ------------------------------------------------------------------------
// Ao lado do terminal, alinhado ao topo dele: o sobretítulo, o título e uma linha, e os quatro
// passos numa linha do tempo vertical. Só o passo atual se abre com a explicação (a que fecha e a
// que abre trocam de altura juntas: o painel não muda de tamanho), e o fio que liga um passo ao
// seguinte enche em sálvia com o andamento do atual. Embaixo, Voltar, Rever e Entendi.

#define SCENE_PANEL_PAD 24.0f
#define SCENE_ROW_H     24.0f // a linha do título de um passo
#define SCENE_ROW_GAP   14.0f // de um passo ao seguinte
#define SCENE_RAIL_X    8.0f  // o centro da coluna dos marcadores
#define SCENE_TEXT_X    30.0f // o texto dos passos
#define SCENE_DOT       16.0f // o marcador

// A explicação de um passo, com a entrelinha de leitura.
static UI_TextStyle tour_scene_body(const App *app, f32 size)
{
    UI_TextStyle style = app_text_style(app->fonts.regular, size, app->theme->text_muted);
    style.wrap = UI_WRAP_WORDS;
    style.ellipsis = false;
    style.line_height = 1.3f;
    return style;
}

// A altura (dp) da explicação mais longa dos passos em `style`, na largura `width`: a do passo
// aberto é sempre essa, e o painel não muda de altura de um passo para o outro (a altura medida
// chega um quadro depois, e a cena se posiciona por ela).
static f32 tour_scene_body_h(const App_TourStep *step, const UI_TextStyle *style, f32 width)
{
    u32 lines = 1;
    for (u32 i = 0; i < MIN(step->point_count, SCENE_STEP_COUNT); i++) {
        lines = MAX(lines, app_wrap_count(style, step->points[i].text, width, 8u));
    }
    return ceilf((f32) lines * app_text_line_height(style));
}

// O marcador do passo em (cx, cy): o atual cheio em sálvia, com um halo (o ✓ nele no fim); o feito,
// o ✓ num disco sálvia claro; o que falta, só o contorno.
static void tour_scene_dot(App *app, f32 cx, f32 cy, bool current, bool done)
{
    const App_Theme *theme = app->theme;
    f32 r = SCENE_DOT * 0.5f;
    if (current) {
        app_rect(app, cx - r - 4.0f, cy - r - 4.0f, SCENE_DOT + 8.0f, SCENE_DOT + 8.0f,
                 app_alpha(theme->info, 0.16f), r + 4.0f);
        app_rect(app, cx - r, cy - r, SCENE_DOT, SCENE_DOT, theme->info, r);
        if (done) {
            app_icon(app, app->icons[APP_ICON_CHECK], 9.0f, theme->bg, cx, cy);
        } else {
            app_rect(app, cx - 3.0f, cy - 3.0f, 6.0f, 6.0f, theme->bg, 3.0f);
        }
    } else if (done) {
        app_rect(app, cx - r, cy - r, SCENE_DOT, SCENE_DOT, app_alpha(theme->info, 0.18f), r);
        app_icon(app, app->icons[APP_ICON_CHECK], 9.0f, theme->info, cx, cy);
    } else {
        app_outline_rect(app, cx - r, cy - r, SCENE_DOT, SCENE_DOT, 0,
                         app_alpha(theme->text_faint, 0.8f), r);
    }
}

// A linha do tempo dos passos (os tópicos da parada) na largura `width`: o marcador, o título e,
// no atual, a explicação, recortada na altura que abre e fecha.
static void tour_scene_timeline(App *app, const App_TourStep *step, f32 width, u32 ms)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    u32 now = tour_scene_step(ms);
    u32 shown = MIN(now, SCENE_STEP_COUNT - 1u);
    u32 count = MIN(step->point_count, SCENE_STEP_COUNT);
    f32 text_w = width - SCENE_TEXT_X;
    UI_TextStyle body = tour_scene_body(app, 13.5f);
    f32 body_h = tour_scene_body_h(step, &body, text_w) + 4.0f;
    f32 open[SCENE_STEP_COUNT] = {0};
    f32 total = 0.0f;
    for (u32 i = 0; i < count; i++) {
        open[i] = ui_anim_f32(ui, ui_id_index(ui, S8("tutorial-cena-passo"), i), TOUR_PROP_H,
                              i == shown ? body_h : 0.0f, ui_motion(UI_DURATION_MEDIUM));
        total += SCENE_ROW_H + open[i] + (i + 1u < count ? SCENE_ROW_GAP : 0.0f);
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(total)})
    {
        f32 y = 0.0f;
        for (u32 i = 0; i < count; i++) {
            const App_TourPoint *p = &step->points[i];
            bool current = i == shown;
            bool done = i < now;
            f32 cy = y + SCENE_ROW_H * 0.5f;
            f32 next = y + SCENE_ROW_H + open[i] + SCENE_ROW_GAP;
            if (i + 1u < count) {
                // O fio até o seguinte: sálvia no que já foi, enchendo com o andamento do atual.
                f32 y0 = cy + SCENE_DOT * 0.5f + 5.0f;
                f32 len = MAX(next + SCENE_ROW_H * 0.5f - SCENE_DOT * 0.5f - 5.0f - y0, 0.0f);
                f32 fill = done ? 1.0f : current ? tour_scene_progress(now, ms) : 0.0f;
                app_rect(app, SCENE_RAIL_X - 1.0f, y0, 2.0f, len,
                         app_alpha(theme->text_faint, 0.22f), 1.0f);
                app_rect(app, SCENE_RAIL_X - 1.0f, y0, 2.0f, len * fill,
                         app_alpha(theme->info, 0.75f), 1.0f);
            }
            tour_scene_dot(app, SCENE_RAIL_X, cy, current, done);
            UI_TextStyle name = current
                                    ? app_text_style(app->fonts.semibold, 15.0f, theme->text)
                                    : app_text_style(app->fonts.medium, 14.0f,
                                                     done ? theme->text_muted : theme->text_faint);
            app_text_box(app, p->title, &name, SCENE_TEXT_X,
                         app_baseline_center(app, y, SCENE_ROW_H, &name), text_w, UI_ALIGN_START);
            if (open[i] > 0.5f) {
                UI_Style clip = app_place(SCENE_TEXT_X, y + SCENE_ROW_H, text_w, open[i]);
                clip.fade = 1.0f - f32_clamp(open[i] / body_h, 0.0f, 1.0f);
                UI_NODE(ui, 0, UI_NODE_ABSOLUTE | UI_NODE_CLIP, &clip)
                {
                    UI_Style text = {.width = ui_fixed(text_w), .float_offset = {0.0f, 2.0f}};
                    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &text) { ui_text(ui, p->text, &body); }
                }
            }
            y = next;
        }
    }
}

// Só o passo atual (o nível 2, numa janela estreita ou baixa): os quatro traços do andamento,
// "Passo 2 de 4", o nome e a explicação.
static void tour_scene_current(App *app, const App_TourStep *step, f32 width, u32 ms)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    u32 now = tour_scene_step(ms);
    u32 shown = MIN(now, SCENE_STEP_COUNT - 1u);
    constexpr f32 GAP = 6.0f;
    f32 segment = (width - GAP * (f32) (SCENE_STEP_COUNT - 1u)) / (f32) SCENE_STEP_COUNT;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(3.0f)})
    {
        for (u32 i = 0; i < SCENE_STEP_COUNT; i++) {
            f32 x = (segment + GAP) * (f32) i;
            f32 fill = i < now ? 1.0f : i == now ? tour_scene_progress(now, ms) : 0.0f;
            app_rect(app, x, 0.0f, segment, 3.0f, app_alpha(theme->text_faint, 0.22f), 1.5f);
            app_rect(app, x, 0.0f, segment * fill, 3.0f, app_alpha(theme->info, 0.8f), 1.5f);
        }
    }
    app_space_y(app, 14.0f);
    UI_TextStyle kicker = app_text_style(app->fonts.semibold, APP_TYPE_CAPTION, theme->info);
    ui_text(ui, str8_fmt(app->frame_arena, "Passo %u de %u", shown + 1u, SCENE_STEP_COUNT),
            &kicker);
    app_space_y(app, 4.0f);
    UI_TextStyle name = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
    ui_text(ui, step->points[shown].title, &name);
    app_space_y(app, 6.0f);
    UI_TextStyle body = tour_scene_body(app, 14.0f);
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width),
                         .height = ui_fixed(tour_scene_body_h(step, &body, width))})
    {
        ui_text(ui, step->points[shown].text, &body);
    }
}

// O painel da cena em `at` (dp), de `w` dp: o vidro com a borda sálvia leve (a parada em
// destaque), o sobretítulo com o terminal, o título, a linha de baixo (nível 0), a linha do tempo
// (ou só o passo atual, no nível 2) e os botões.
static void tour_scene_panel(App *app, const App_TourStep *step, V2 at, f32 w, u32 level, u32 ms,
                             f32 fade, f32 enter)
{
    UI_State *ui = app->ui;
    App_Tutorial *t = &app->tour;
    const App_Theme *theme = app->theme;
    constexpr f32 PAD = SCENE_PANEL_PAD;
    constexpr f32 TOP = 22.0f;
    f32 inner = w - 2.0f * PAD;
    bool measured = t->scene_h > 0.0f && t->scene_step == t->step + 1u;
    f32 bh = t->scene_h > 0.0f ? t->scene_h : 420.0f;
    UI_Id id = tour_scene_panel_id();
    UI_Style box = {
        .width = ui_fixed(w),
        .direction = UI_DIRECTION_COLUMN,
        .padding = {.left = PAD, .right = PAD, .top = TOP, .bottom = 20.0f},
        .float_offset = {at.x, at.y},
        .fade = MAX(1.0f - fade * enter, measured ? 0.0f : 1.0f),
        .translate = {0.0f, 10.0f * (1.0f - enter)},
    };
    UI_NODE(ui, id, UI_NODE_ABSOLUTE, &box)
    {
        tour_glass(app, -PAD, -TOP, w, bh, 16.0f);
        app_outline_rect(app, -PAD, -TOP, w, bh, 0, app_alpha(theme->info, 0.30f), 16.0f);
        if (level < 2u) {
            // O sobretítulo (o terminal e o nome da parada, em sálvia), o título e a linha de
            // baixo.
            UI_TextStyle kicker =
                app_text_style(app->fonts.semibold, APP_TYPE_CAPTION, theme->info);
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(16.0f)})
            {
                app_icon(app, app_icon_for_name(app, S8("terminal")), 11.0f, theme->info, 6.0f,
                         8.0f);
                app_text_fit(app, step->kicker, &kicker, 18.0f,
                             app_baseline_center(app, 0.0f, 16.0f, &kicker));
            }
            app_space_y(app, 8.0f);
            UI_TextStyle title = app_text_style(app->fonts.semibold, 20.0f, theme->text);
            ui_text(ui, step->title, &title);
            if (level == 0u) {
                app_space_y(app, 6.0f);
                UI_TextStyle sub = tour_scene_body(app, 13.5f);
                UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner)})
                {
                    ui_text(ui, step->text, &sub);
                }
            }
            app_space_y(app, 24.0f);
            tour_scene_timeline(app, step, inner, ms);
        } else {
            tour_scene_current(app, step, inner, ms);
        }
        app_space_y(app, 24.0f);
        bool replay = false;
        tour_buttons(app, inner, S8("Entendi"), tour_can_back(app, step), S8("Rever"),
                     APP_ICON_UNDO, &replay);
        if (replay) {
            t->scene_at_us = app->time_us + 250000u; // do começo, depois de o clique assentar
            app_request_frame(app);
        }
    }
    tour_measure(app, id, &t->scene_h, &t->scene_step);
}

// ---- A cena -------------------------------------------------------------------------------------

// A letra do terminal (dp) para `w` dp de largura e, no máximo, `body_h` dp de grade: as colunas
// das falas cabem, e numa janela baixa ao menos TOUR_TERM_MIN_ROWS linhas.
static f32 tour_scene_font(App *app, f32 w, f32 body_h)
{
    UI_TextStyle mono = app_text_style(app->fonts.mono, TOUR_TERM_FONT, TERM_TEXT);
    f32 em = app_measure(&mono, S8("M")) / TOUR_TERM_FONT; // a coluna, em ems
    f32 by_width = (w - 2.0f * TOUR_TERM_PAD_X) / ((f32) TOUR_TERM_COLS * em);
    f32 by_height = body_h / ((f32) TOUR_TERM_MIN_ROWS * TOUR_TERM_LINE);
    return f32_clamp(MIN(MIN(by_width, by_height), TOUR_TERM_FONT), TOUR_TERM_FONT_MIN,
                     TOUR_TERM_FONT);
}

// A altura que o terminal pede com a letra `font` (todas as linhas da cena mais alta).
static f32 tour_scene_term_h(f32 font)
{
    return TOUR_TERM_BAR + 2.0f * TOUR_TERM_PAD_Y +
           (f32) TOUR_TERM_ROWS * roundf(font * TOUR_TERM_LINE);
}

static void tour_scene(App *app, const App_TourStep *step, f32 fade)
{
    UI_State *ui = app->ui;
    App_Tutorial *t = &app->tour;
    f32 W = tour_window_w(app);
    f32 H = tour_window_h(app);
    u32 ms = tour_scene_ms(app);
    // A faixa livre: da margem de cima ao trilho.
    f32 top = TOUR_SCENE_EDGE;
    f32 bottom = H - TOUR_DOCK_BOTTOM - TOUR_DOCK_H - 16.0f;
    f32 room = MAX(bottom - top, 120.0f);
    bool wide = W >= TOUR_SCENE_WIDE;
    // O painel numa janela baixa, como o cartão do meio: mede, e tira o que não cabe.
    bool measured = t->scene_h > 0.0f && t->scene_step == t->step + 1u;
    if (!measured || W != t->scene_room_w || H != t->scene_room_h) {
        t->scene_level =
            measured && W == t->scene_room_w && H == t->scene_room_h ? t->scene_level : 0u;
        t->scene_room_w = W;
        t->scene_room_h = H;
    } else if (wide && t->scene_h > room && t->scene_level < 2u) {
        t->scene_level++;
        app_request_frame(app);
    }
    u32 level = wide ? t->scene_level : 2u;
    f32 panel_h = t->scene_h > 0.0f ? t->scene_h : (wide ? 460.0f : 180.0f);
    f32 term_w = 0.0f;
    f32 term_h = 0.0f;
    f32 font = TOUR_TERM_FONT;
    f32 panel_w = 0.0f;
    V2 term_at = {0};
    V2 panel_at = {0};
    if (wide) {
        panel_w = TOUR_SCENE_PANEL_W;
        term_w = MIN(TOUR_TERM_MAX_W, W - 2.0f * TOUR_SCENE_EDGE - TOUR_SCENE_GAP - panel_w);
        f32 term_room = room - TOUR_SCENE_KEYS;
        font = tour_scene_font(app, term_w, term_room - TOUR_TERM_BAR - 2.0f * TOUR_TERM_PAD_Y);
        term_h = MIN(tour_scene_term_h(font), term_room);
        f32 block = MAX(term_h, panel_h);
        f32 y0 = top + MAX((room - block) * 0.5f, 0.0f);
        f32 x0 = roundf((W - (term_w + TOUR_SCENE_GAP + panel_w)) * 0.5f);
        // Os dois alinhados pelo topo: o painel lê como a legenda do terminal.
        term_at = v2(x0, roundf(y0));
        panel_at = v2(x0 + term_w + TOUR_SCENE_GAP, roundf(y0));
    } else {
        // Estreita: o terminal em cima, o passo atual embaixo (com folga para as teclas, que
        // ficam na borda de baixo do terminal).
        constexpr f32 BELOW = TOUR_SCENE_KEYS + 6.0f;
        term_w = MIN(TOUR_TERM_MAX_W, W - 2.0f * 16.0f);
        panel_w = term_w;
        f32 term_room = MAX(room - panel_h - BELOW, 140.0f);
        font = tour_scene_font(app, term_w, term_room - TOUR_TERM_BAR - 2.0f * TOUR_TERM_PAD_Y);
        term_h = MIN(tour_scene_term_h(font), term_room);
        f32 block = term_h + BELOW + panel_h;
        f32 y0 = top + MAX((room - block) * 0.5f, 0.0f);
        f32 x0 = roundf((W - term_w) * 0.5f);
        term_at = v2(x0, roundf(y0));
        panel_at = v2(x0, roundf(y0 + term_h + BELOW));
    }
    // A cena entra junto (a janela sobe 14 dp e aparece; o painel, 10 dp).
    f32 enter = ui_anim_f32_from(ui, ui_id_index(ui, S8("tutorial-cena"), t->step), TOUR_PROP_IN,
                                 0.0f, 1.0f, TOUR_CARD_IN);
    // Um véu a mais atrás da cena, nos dois temas: a tela de trás recua (com só o do tutorial, ela
    // competia com o terminal).
    app_rect(app, 0.0f, 0.0f, W, H, color_rgba(0, 0, 0, (u8) (110.0f * fade * enter)), 0.0f);
    term_window(app, term_at.x, term_at.y, term_w, term_h, font, ms, fade * enter,
                14.0f * (1.0f - enter));
    tour_scene_panel(app, step, panel_at, panel_w, level, ms, fade, enter);
    term_keys(app, term_at.x + term_w * 0.5f, term_at.y + term_h, ms);
    // Os quadros da cena: sem movimento, só nos momentos em que ela muda; com ele, 30 por
    // segundo (o terminal anda em passos de letra e de linha), e as animações da UI pedem os delas.
    if (app->time_us < t->scene_at_us) {
        app_wake_at(app, t->scene_at_us);
    } else if (ms < SCENE_END + 400u) {
        if (app->state.reduce_motion) {
            u32 next = tour_scene_next_ms(ms);
            if (next != UINT32_MAX) {
                app_wake_at(app, t->scene_at_us + (u64) next * 1000u);
            }
        } else {
            app_wake_at(app, app->time_us + 33333u);
        }
    }
}
