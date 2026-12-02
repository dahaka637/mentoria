// questoes_componentes.c — as peças que as telas de Questões compartilham: estilos, textos (tempo,
// origem, números, datas), a coluna centrada de leitura e as linhas quebradas à mão (as
// alternativas precisam saber onde cada linha termina para serem riscadas). Sem moldura; medidas em
// dp; docs/design-visual.md, "Questões".

// A medida da coluna do resolver (o texto-base, o enunciado, as alternativas e a correção, na Inter
// de 17 dp): larga como as outras telas, até 1240 dp, centrada.
static constexpr f32 QUEST_READ_WIDTH = 1240.0f;

static f32 quest_column_width(const App *app, f32 width) { return MIN(width, app->layout.column); }

// O nó externo (a largura da coluna da página, filhos centrados) e o interno (a coluna de
// `width` dp) de uma tela de Questões: `UI_NODE(ui, 0, 0, &outer) { UI_NODE(ui, 0, 0, &inner) {…}
// }`.
static UI_Style quest_outer(const App *app)
{
    return (UI_Style) {.width = ui_fixed(app->layout.column),
                       .direction = UI_DIRECTION_COLUMN,
                       .align_x = UI_ALIGN_CENTER};
}

static UI_Style quest_inner(f32 width)
{
    return (UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN};
}

// ---- Estilos -----------------------------------------------------------------------------------

typedef struct Quest_Styles {
    UI_TextStyle alt;        // alternativa (Inter 17, a leitura)
    UI_TextStyle alt_muted;  // alternativa riscada
    UI_TextStyle alt_why;    // o porquê (Inter 14)
    UI_TextStyle letter;     // A–E no ladrilho (Inter SemiBold 16)
    UI_TextStyle meta;       // Inter 13 secundário
    UI_TextStyle foot;       // rodapé: rótulo (Inter 13 secundário)
    UI_TextStyle foot_value; // rodapé: valor (Inter Medium 13 texto)
} Quest_Styles;

// Os tamanhos na escala do app (12,5, 14,5, 15 e 15,5 saíram).
static constexpr f32 QUEST_ALT_SIZE = APP_TYPE_READING_SANS;
static constexpr f32 QUEST_ALT_LINE = 25.0f;
static constexpr f32 QUEST_WHY_SIZE = APP_TYPE_BODY;
static constexpr f32 QUEST_WHY_LINE = 22.0f;

static Quest_Styles quest_styles(const App *app)
{
    const App_Fonts *f = &app->fonts;
    const App_Theme *t = app->theme;
    return (Quest_Styles) {
        .alt = app_text_style(f->regular, QUEST_ALT_SIZE, t->text),
        .alt_muted = app_text_style(f->regular, QUEST_ALT_SIZE, t->text_faint),
        .alt_why = app_text_style(f->regular, QUEST_WHY_SIZE, t->text),
        .letter = app_text_style(f->semibold, APP_TYPE_ROW, t->text),
        .meta = app_text_style(f->regular, APP_TYPE_META, t->text_muted),
        .foot = app_text_style(f->regular, APP_TYPE_META, t->text_muted),
        .foot_value = app_text_style(f->medium, APP_TYPE_META, t->text),
    };
}

// ---- Textos ------------------------------------------------------------------------------------

// "1.284": o ponto separa os milhares.
static Str8 quest_number(Arena *arena, u64 value)
{
    if (value < 1000u) {
        return str8_fmt(arena, "%llu", (unsigned long long) value);
    }
    Str8 head = quest_number(arena, value / 1000u);
    return str8_fmt(arena, "%.*s.%03llu", (int) head.len, (const char *) head.data,
                    (unsigned long long) (value % 1000u));
}

// "14:32" (com horas, "1:02:05").
static Str8 quest_clock(Arena *arena, i64 seconds)
{
    seconds = MAX(seconds, (i64) 0);
    if (seconds >= 3600) {
        return str8_fmt(arena, "%lld:%02lld:%02lld", (long long) (seconds / 3600),
                        (long long) (seconds / 60 % 60), (long long) (seconds % 60));
    }
    return str8_fmt(arena, "%02lld:%02lld", (long long) (seconds / 60), (long long) (seconds % 60));
}

// A dificuldade percebida da linha da matéria (a objetiva e a discursiva): o rótulo e o seletor
// Fácil/Média/Difícil antes da divisória dos botões da direita, ou, quando deixariam menos de
// 240 dp ao nome (que começa em `name_x`), inteiros numa faixa de QUEST_DIFFICULTY_BAND embaixo
// (antes o rótulo sumia e o seletor ficava sem dizer de quê).
static constexpr f32 QUEST_DIFFICULTY_BAND = 44.0f;
static const Str8 QUEST_DIFFICULTY_LABELS[3] = {APP_STR8_INIT("Fácil"), APP_STR8_INIT("Média"),
                                                APP_STR8_INIT("Difícil")};

static UI_TextStyle quest_difficulty_prompt(const App *app)
{
    return app_text_style(app->fonts.regular, APP_TYPE_BODY, app->theme->text_muted);
}

// Se a dificuldade desce, numa linha de `width` com `toggles` dp de botões à direita.
static bool quest_difficulty_stacked(const App *app, f32 width, f32 toggles, f32 name_x)
{
    UI_TextStyle prompt = quest_difficulty_prompt(app);
    f32 seg = 0.0f;
    f32 seg_w = app_segmented_width(app, QUEST_DIFFICULTY_LABELS, 3, &seg);
    f32 group = 34.0f + seg_w + 12.0f + app_measure(&prompt, S8("Dificuldade percebida")) + 24.0f;
    return width - toggles - group - name_x < 240.0f;
}

// A borda direita do nome e do caminho na linha da matéria, com os botões da direita começando em
// `right` (o mesmo que quest_difficulty devolve em `limit`, antes de desenhar: a altura da linha
// depende de quantas linhas o caminho ocupa).
static f32 quest_difficulty_limit(const App *app, f32 right, bool stacked)
{
    if (stacked) {
        return right - 16.0f;
    }
    UI_TextStyle prompt = quest_difficulty_prompt(app);
    f32 seg = 0.0f;
    f32 seg_w = app_segmented_width(app, QUEST_DIFFICULTY_LABELS, 3, &seg);
    return right - 34.0f - seg_w - 12.0f - app_measure(&prompt, S8("Dificuldade percebida")) -
           24.0f;
}

// A linha da matéria cresce 18 dp quando o caminho do tópico precisa de duas linhas ("Contratação
// di…" cortava onde o assunto começava a se distinguir).
static constexpr f32 QUEST_PATH_LINE = 18.0f;

// Desenha a dificuldade (`selected` 0..2, 3 nenhuma) com os botões da direita começando em `right`,
// numa linha de `row_h`; descida, na faixa abaixo dela. Devolve a escolha (-1 nenhuma) e, em
// `limit`, a borda direita do nome.
static i32 quest_difficulty(App *app, f32 right, f32 row_h, bool stacked, u32 selected, f32 *limit)
{
    UI_TextStyle prompt = quest_difficulty_prompt(app);
    Str8 label = S8("Dificuldade percebida");
    f32 prompt_w = app_measure(&prompt, label);
    f32 seg = 0.0f;
    f32 seg_w = app_segmented_width(app, QUEST_DIFFICULTY_LABELS, 3, &seg);
    f32 seg_x = stacked ? prompt_w + 12.0f : right - 34.0f - seg_w;
    f32 seg_top = stacked ? row_h + (QUEST_DIFFICULTY_BAND - 34.0f) * 0.5f : (row_h - 34.0f) * 0.5f;
    i32 picked = app_segmented(app, ui_id(app->ui, S8("dificuldade")), label, seg_x, seg_top,
                               QUEST_DIFFICULTY_LABELS, 3, selected);
    f32 prompt_x = stacked ? 0.0f : seg_x - 12.0f - prompt_w;
    app_text_fit(app, label, &prompt, prompt_x,
                 app_baseline_center(app, stacked ? row_h : 0.0f,
                                     stacked ? QUEST_DIFFICULTY_BAND : row_h, &prompt));
    if (!stacked) {
        app_rect(app, right - 17.0f, 16.0f, 1.0f, row_h - 32.0f, app->theme->divider, 0.0f);
    }
    *limit = stacked ? right - 16.0f : prompt_x - 24.0f;
    return picked;
}

// "10:41" de um instante; vazio se não é um.
static Str8 quest_hour(App *app, Str8 at)
{
    App_DateTime date = {0};
    if (!app_datetime_parse_iso(at, &date)) {
        return (Str8) {0};
    }
    return str8_fmt(app->frame_arena, "%02d:%02d", date.hour, date.minute);
}

// "ontem", "hoje" ou "ter, 17/11": o dia de um instante, em relação ao dia de estudo de hoje.
static Str8 quest_when(App *app, Str8 at)
{
    App_DateTime date = {0};
    if (!app_datetime_parse_iso(at, &date)) {
        return (Str8) {0};
    }
    i64 delta = app_date_days(date) - app->today;
    if (delta == 0) {
        return S8("hoje");
    }
    if (delta == -1) {
        return S8("ontem");
    }
    return app_date_format_near(app->frame_arena, date, delta);
}

static Str8 quest_author_name(Str8 author)
{
    if (str8_equal(author, S8("claude"))) {
        return S8("Claude");
    }
    if (str8_equal(author, S8("codex"))) {
        return S8("Codex");
    }
    if (str8_equal(author, S8("gemini"))) {
        return S8("Gemini");
    }
    return str8_equal(author, S8("dono")) ? S8("você") : author;
}

// A origem como o desenho a escreve, numa linha: "Prova real · FEPESE 2023 · órgão · cargo" ou
// "Gerada por IA · Claude · validada em 18/11". A especificação proíbe inventar banca, ano e
// órgão: só sai o que o banco tem.
static Str8 quest_origin_text(App *app, const Db_Question *q)
{
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    str8_list_push(arena, &parts, q->origin_name);
    bool real = str8_equal(q->origin, S8("real")) || str8_equal(q->origin, S8("adaptada"));
    if (real) {
        if (q->banca.len > 0 && q->year > 0) {
            str8_list_push(arena, &parts,
                           str8_fmt(arena, "%.*s %d", (int) q->banca.len,
                                    (const char *) q->banca.data, q->year));
        } else if (q->banca.len > 0) {
            str8_list_push(arena, &parts, q->banca);
        } else if (q->year > 0) {
            str8_list_push(arena, &parts, str8_fmt(arena, "%d", q->year));
        }
        if (q->orgao.len > 0) {
            str8_list_push(arena, &parts, q->orgao);
        }
        if (q->cargo.len > 0) {
            str8_list_push(arena, &parts, q->cargo);
        }
    } else {
        if (q->author.len > 0 && !str8_equal(q->origin, S8("usuario"))) {
            str8_list_push(arena, &parts, quest_author_name(q->author));
        }
        App_DateTime validated = {0};
        if (q->validated_on.len >= 10 &&
            app_date_parse_iso(str8_prefix(q->validated_on, 10), &validated)) {
            str8_list_push(
                arena, &parts,
                str8_fmt(arena, "validada em %02d/%02d", validated.day, validated.month));
        }
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

// O nome da matéria de uma chave de item do cargo; vazio se não está no edital.
static Str8 quest_materia_name(const App *app, Str8 key)
{
    i32 m = app_materia_of(app, key);
    return m < 0 ? (Str8) {0} : app->materias[m].item->name;
}

// O caminho do tópico no edital abaixo da matéria ("Assunto › Tópico"), ou o nome da matéria.
static Str8 quest_topic_path(const App *app, const Db_Question *question)
{
    return question->topic_label.len > 0 ? question->topic_label
                                         : quest_materia_name(app, question->materia);
}

// "Texto em uma linha" de um markdown: o começo do enunciado sem a marcação, para as listas.
static Str8 quest_excerpt(Arena *arena, Str8 markdown, u64 max_bytes);

// ---- Texto quebrado à mão -----------------------------------------------------------------------
// (a quebra e o desenho das linhas são as peças comuns app_wrap e app_lines_draw, app_widgets.c)

// O texto sem a marcação em linha do markdown (`**`, `__`, `*`, `_` em torno de palavras e
// crases), em linha única (quebras viram espaço).
//
// shortcut: negrito, itálico e fórmulas das alternativas e dos "porquês" saem como texto simples (o
// enunciado, o texto-base e a explicação usam o renderizador de documento); passar as alternativas
// por ele quando o desenho pedir o rico.
static Str8 quest_plain(Arena *arena, Str8 text)
{
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, text.len + 1u);
    u64 n = 0;
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c == '`' || c == '*') {
            continue;
        }
        if (c == '_' && i + 1u < text.len && text.data[i + 1u] == '_') {
            i++;
            continue;
        }
        out[n++] = (c == '\n' || c == '\r') ? ' ' : c;
    }
    return str8(out, n);
}

static Str8 quest_excerpt(Arena *arena, Str8 markdown, u64 max_bytes)
{
    Str8 plain = quest_plain(arena, markdown);
    if (plain.len <= max_bytes) {
        return plain;
    }
    // Corta num espaço (e nunca no meio de um caractere UTF-8).
    u64 cut = max_bytes;
    while (cut > 0 && plain.data[cut] != ' ') {
        cut--;
    }
    if (cut == 0) { // sem espaço: recua até o início de um caractere (continuação é 10xxxxxx)
        cut = max_bytes;
        while (cut > 0 && (plain.data[cut] & 0xC0u) == 0x80u) {
            cut--;
        }
    }
    return str8(plain.data, cut);
}

// ---- Títulos de linha em várias linhas ----------------------------------------------------------
// (o título é inteiro, em até três linhas, e a linha cresce com ele)

// A entrelinha dos títulos de linha (Inter Medium 16): cada linha a mais soma isto à linha.
static constexpr f32 QUEST_ROW_LINE = 22.0f;

// Quantas linhas `text` ocupa em `style` na largura `text_w`, até `max`.
static u32 quest_wrap_count(const UI_TextStyle *style, Str8 text, f32 text_w, u32 max)
{
    return app_wrap_count(style, text, text_w, max);
}

// Quantas linhas um título de linha ocupa na largura `text_w` (até 3: o título é inteiro, não é
// prévia).
static u32 quest_title_lines(const App *app, Str8 title, f32 text_w)
{
    return quest_wrap_count(&app->text.row_title, title, text_w, 3u);
}

// Um título em `lines` linhas de `line` dp a partir da base `base`: as primeiras quebradas por
// palavra e a última com o resto, cortado com "…" se ainda não couber.
static void quest_title_block(App *app, const UI_TextStyle *style, f32 line, Str8 text, u32 lines,
                              f32 x, f32 base, f32 text_w)
{
    app_text_lines(app, style, line, text, lines, x, base, text_w);
}

// O título de uma linha (Inter Medium 16, QUEST_ROW_LINE entre as linhas).
static void quest_row_title(App *app, Str8 text, u32 lines, f32 x, f32 base, f32 text_w)
{
    quest_title_block(app, &app->text.row_title, QUEST_ROW_LINE, text, lines, x, base, text_w);
}

// ---- Abas de texto ------------------------------------------------------------------------------

// Abas de texto sobre uma divisória: a escolhida em texto primário com o traço de 2 dp do acento
// embaixo, as outras em texto secundário. Altura 40 dp na largura `width`. Devolve a aba clicada
// neste quadro, ou -1.
static i32 quest_tabs(App *app, f32 width, const Str8 *labels, u32 count, u32 selected)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    i32 picked = -1;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(40.0f)})
    {
        f32 x = 0.0f;
        for (u32 i = 0; i < count; i++) {
            bool on = i == selected;
            UI_TextStyle style = app_text_style(on ? app->fonts.semibold : app->fonts.medium,
                                                APP_TYPE_ROW, on ? theme->text : theme->text_muted);
            f32 w = app_measure(&style, labels[i]);
            UI_Id id = ui_id_index(ui, S8("aba"), i);
            UI_Signal signal = ui_signal(ui, id);
            if (!on && signal.hovered) {
                style.color = theme->text;
            }
            UI_Style box = app_place(x, 0.0f, w + 32.0f, 40.0f);
            box.focus_ring =
                (UI_FocusRing) {.inside = true, .inset = {4.0f, 4.0f, 4.0f, 6.0f}, .radius = 6.0f};
            UI_NODE(ui, id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
            {
                ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_TAB,
                                                .name = labels[i],
                                                .states = on ? (u16) UI_SEM_SELECTED : 0});
                app_text_fit(app, labels[i], &style, 16.0f,
                             app_baseline_center(app, 0.0f, 38.0f, &style));
                if (on) {
                    app_rect(app, 16.0f, 37.0f, w, 2.0f, theme->text, 1.0f); // a aba: neutra
                }
            }
            if (signal.clicked) {
                picked = (i32) i;
            }
            x += w + 32.0f;
        }
        app_divider_at(app, 0.0f, 39.0f, width);
        // O traço do acento sobe por cima da divisória.
    }
    return picked;
}
