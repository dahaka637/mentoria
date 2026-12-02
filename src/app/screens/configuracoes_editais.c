// configuracoes_editais.c — Configurações › Editais (docs/design-visual.md, "Configurações"): o
// "Adicionar edital" no cabeçalho (a escolha entre o pré-edital e o pós-edital, e o popup de cada
// um: configuracoes_popup.c), o edital em estudo (o seletor dos editais importados), os dados do
// edital escolhido em colunas (as da ficha do agente; sem ficha, o cargo, as datas e o resto), o
// que a análise estruturou e os pedidos ao agente. Tudo o que é texto cresce com ele: os títulos e
// os valores quebram em linhas medidas, em vez de sumir em reticências.

static void config_chooser_open(App *app, UI_Id opener);
static void config_popup_open(App *app, App_ConfigKind kind, UI_Id opener);
static constexpr f32 CONFIG_INFO_ROW = 34.0f;   // a altura mínima de uma linha dos dados
static constexpr f32 CONFIG_INFO_LINE = 19.0f;  // a entrelinha do rótulo e do valor
static constexpr f32 CONFIG_INFO_GAP = 48.0f;   // entre as colunas lado a lado
static constexpr f32 CONFIG_INFO_MIN = 320.0f;  // a largura mínima de uma coluna
static constexpr f32 CONFIG_TITLE_LINE = 26.0f; // o título da ficha (20)
static constexpr f32 CONFIG_SUB_LINE = 20.0f;   // o cargo embaixo dele (14)
static constexpr f32 CONFIG_READ_MAX = 760.0f;  // a medida de leitura dos textos corridos
static constexpr u32 CONFIG_HISTORY_SHOWN = 4u; // os pedidos encerrados à vista, sem "Mostrar"

// ---- Os pedidos: dias e tempo de estudo (a fila e o popup) -----------------------------------

static const char *const CONFIG_DAY_NAMES[7] = {"Seg", "Ter", "Qua", "Qui", "Sex", "Sáb", "Dom"};

// As durações dos seletores de tempo, em minutos: de 30 min a 10 h, de meia em meia hora.
#define CONFIG_DURATION_COUNT 20u
#define CONFIG_WEEKDAY_TIME   5 // 3 h: o padrão sem AUTO (índice)
#define CONFIG_WEEKEND_TIME   9 // 5 h

static u16 config_duration(u32 index) { return (u16) (30u * (index + 1u)); }

// "30 min", "1 h", "1 h 30 min": o formato de duração do app inteiro.
static Str8 config_duration_text(Arena *arena, u32 minutes)
{
    return app_format_minutes(arena, (i64) minutes);
}

// Os dias marcados de `mask` entre `first` e `last` (0 = segunda): "Seg – Sex" quando seguidos
// (dois ou mais), "Qua" sozinho, "Seg, Qua, Sex" salteados; vazio = nenhum.
static Str8 config_days_text(Arena *arena, u8 mask, u32 first, u32 last)
{
    u32 count = 0;
    u32 lo = 7;
    u32 hi = 0;
    for (u32 d = first; d <= last; d++) {
        if ((mask & (1u << d)) != 0) {
            count++;
            lo = MIN(lo, d);
            hi = MAX(hi, d);
        }
    }
    if (count == 0) {
        return (Str8) {0};
    }
    if (count == 1) {
        return str8_cstr(CONFIG_DAY_NAMES[lo]);
    }
    if (hi - lo + 1u == count) {
        return str8_fmt(arena, "%s – %s", CONFIG_DAY_NAMES[lo], CONFIG_DAY_NAMES[hi]);
    }
    Str8List list = {0};
    for (u32 d = lo; d <= hi; d++) {
        if ((mask & (1u << d)) != 0) {
            str8_list_push(arena, &list, str8_cstr(CONFIG_DAY_NAMES[d]));
        }
    }
    return str8_list_join(arena, &list, S8(", "));
}

// Um texto em várias linhas (quebra por palavra) com o topo em (x, y), `width` dp.
static void config_wrapped(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 y, f32 width)
{
    UI_Style box = app_place(x, y, width, 0.0f);
    box.height = ui_fit();
    UI_TextStyle wrapped = *style;
    wrapped.wrap = UI_WRAP_WORDS;
    wrapped.ellipsis = false;
    UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE, &box) { ui_text(app->ui, text, &wrapped); }
}

// As linhas de `text` (quebradas na largura `width`) com a primeira base em `base`, uma a cada
// `line` dp. Devolve quantas.
static u32 config_lines(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 base, f32 width,
                        f32 line)
{
    App_Lines lines = app_wrap(style, text, width);
    for (u32 i = 0; i < lines.count; i++) {
        app_text_box(app, lines.line[i], style, x, base + line * (f32) i, width, UI_ALIGN_START);
    }
    return lines.count;
}

// O título de um bloco: o ícone na cor `tint` e o texto em SemiBold 16, com a base em `baseline`.
static void config_block_title(App *app, App_IconId icon, Color tint, Str8 title, f32 x,
                               f32 baseline, f32 width)
{
    UI_TextStyle style = app_text_style(app->fonts.semibold, APP_TYPE_ROW, app->theme->text);
    app_icon(app, app->icons[icon], 16.0f, tint, x + 9.0f, baseline - app_cap(app, &style) * 0.5f);
    app_text_box(app, title, &style, x + 30.0f, baseline, width - 30.0f, UI_ALIGN_START);
}

// O botão "Adicionar edital" do cabeçalho do painel, com a borda direita em `right`: abre a escolha
// entre o pré-edital e o pós-edital (configuracoes_chooser). Devolve a borda esquerda.
static f32 config_add_button(App *app, f32 right)
{
    UI_State *ui = app->ui;
    App_Configuracoes *c = &app->configuracoes;
    Str8 label = S8("Adicionar edital");
    f32 w = app_measure(&app->text.button, label) + 32.0f + 22.0f;
    UI_Id id = ui_id(ui, S8("adicionar-edital"));
    // O primário marca o próximo passo (no máximo um por tela): sem agente é o "Copiar instruções
    // de configuração"; com agente e sem edital, este; com os dois, nenhum.
    bool next_step = app->assistant.agent.present && c->cargo_count == 0 && c->error.len == 0;
    App_Button button = {
        .kind = next_step ? APP_BUTTON_PRIMARY : APP_BUTTON_SECONDARY,
        .icon = app_icon_for_name(app, S8("square-plus")),
        .icon_size = 14.0f,
        .label = label,
        .text = &app->text.button,
        .box =
            app_place(right - w, (APP_PANEL_HEAD - APP_BUTTON_HEIGHT) * 0.5f, w, APP_BUTTON_HEIGHT),
        .flags = UI_NODE_ABSOLUTE,
    };
    button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    app_anchor_node(app, APP_ANCHOR_CONFIG_ADD, id);
    if (app_button(app, id, &button).clicked && !c->chooser.open && !c->popup.modal.open) {
        if (c->popup.queued || c->popup.recover) {
            // Os campos do formulário são os do pedido que espera a fila: um novo os apagaria, e
            // uma recusa dela não teria o que devolver (réplica 19b).
            app_notice(app, S8("O pedido anterior ainda está sendo guardado: espere um instante "
                               "para adicionar outro."));
        } else {
            config_chooser_open(app, id);
        }
    }
    return right - w;
}

// O seletor fica ao lado do texto só quando sobra largura para identificar órgão, edital e cargo
// (480 dp); abaixo disso, embaixo dele, na largura inteira.
static bool config_current_beside(f32 inner) { return inner >= 900.0f; }

// A faixa do edital em estudo: a altura para a largura `inner`.
static f32 config_current_height(f32 inner)
{
    return config_current_beside(inner) ? 64.0f : 64.0f + APP_FIELD_HEIGHT + 8.0f;
}

// O seletor volta ao edital em estudo de verdade (a troca recusada não deixa outro "escolhido").
static void config_select_active(App_Configuracoes *c)
{
    c->edital.selected = -1;
    for (u32 i = 0; i < c->cargo_count; i++) {
        if (c->cargos[i].active) {
            c->edital.selected = (i32) i;
        }
    }
}

// O edital em estudo: o título e a explicação à esquerda e o seletor dos editais importados à
// direita (ou embaixo).
static void config_current(App *app, f32 inner)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Configuracoes *c = &app->configuracoes;
    bool beside = config_current_beside(inner);
    f32 combo_x = beside ? MAX(floorf(inner * 0.36f), 380.0f) : 0.0f;
    f32 text_w = beside ? combo_x - 24.0f : inner;
    config_block_title(app, APP_ICON_LAYER_GROUP, theme->text_muted, S8("Edital em estudo"), 0.0f,
                       26.0f, text_w);
    UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
    app_text_box(app, S8("Todas as abas mostram só o edital em estudo"), &body, 30.0f, 46.0f,
                 text_w - 30.0f, UI_ALIGN_START);
    i32 before = c->edital.selected;
    Str8 placeholder = c->error.len > 0     ? S8("Não foi possível ler os editais")
                       : c->cargo_count > 0 ? S8("Escolha o edital")
                                            : S8("Nenhum edital adicionado");
    App_ComboResult result = app_combobox(
        app, ui_id(ui, S8("edital-em-estudo")), &c->edital,
        &(App_ComboStyle) {.items = c->items,
                           .count = c->cargo_count,
                           .width = inner - combo_x,
                           .label = S8("Edital em estudo"),
                           .placeholder = placeholder,
                           .empty_prefix = S8("Nenhum edital com “"),
                           .empty_suffix = S8("”."),
                           .flags = UI_NODE_ABSOLUTE,
                           .x = combo_x,
                           .y = beside ? (64.0f - APP_FIELD_HEIGHT) * 0.5f + 4.0f : 64.0f});
    if (result.chosen && c->edital.selected != before && c->edital.selected >= 0 &&
        !c->cargos[c->edital.selected].active) {
        // Troca de verdade, no quadro seguinte (fora da construção): o app inteiro relê o outro.
        config_request_switch(app, c->cargos[c->edital.selected].key);
    }
}

// Uma linha de uma coluna de dados: o rótulo, o valor e o destaque.
typedef struct Config_InfoRow {
    Str8 label;
    Str8 value; // vazio: "—"
    bool highlight;
} Config_InfoRow;

typedef struct Config_InfoStyles {
    UI_TextStyle head;
    UI_TextStyle label;
    UI_TextStyle value;
} Config_InfoStyles;

static Config_InfoStyles config_info_styles(const App *app)
{
    const App_Theme *theme = app->theme;
    return (Config_InfoStyles) {
        .head = app_text_style(app->fonts.semibold, APP_TYPE_ROW, theme->text),
        .label = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted),
        .value = app_text_style(app->fonts.medium, APP_TYPE_BODY, theme->text),
    };
}

// Onde o valor começa numa coluna de `width` dp (o rótulo fica antes).
static f32 config_info_value_x(f32 width) { return MIN(150.0f, floorf(width * 0.4f)); }

// A altura de uma linha: o rótulo e o valor inteiros, quebrados nas larguras deles (34 dp ao
// menos, com o valor de uma linha no meio).
static f32 config_info_row_height(const App *app, const Config_InfoRow *row, f32 width)
{
    Config_InfoStyles st = config_info_styles(app);
    f32 value_x = config_info_value_x(width);
    if (row->highlight) {
        st.value.font = app->fonts.semibold;
    }
    u32 a = app_wrap(&st.label, row->label, value_x - 16.0f).count;
    u32 b = app_wrap(&st.value, row->value.len > 0 ? row->value : S8("—"), width - value_x - 8.0f)
                .count;
    return MAX(CONFIG_INFO_ROW, (f32) MAX(a, b) * CONFIG_INFO_LINE + 15.0f);
}

static f32 config_info_column_height(const App *app, const Config_InfoRow *rows, u32 count,
                                     f32 width)
{
    f32 h = 34.0f;
    for (u32 i = 0; i < count; i++) {
        h += config_info_row_height(app, &rows[i], width);
    }
    return h;
}

// Uma coluna de dados: o título (o ícone na cor `tint`) e as linhas (rótulo e valor inteiros), a
// de destaque num fundo da cor que acompanha a altura dela.
static void config_info_column(App *app, App_Icon icon, Color tint, Str8 title,
                               const Config_InfoRow *rows, u32 count, f32 width)
{
    const App_Theme *theme = app->theme;
    Config_InfoStyles st = config_info_styles(app);
    app_icon(app, icon, 16.0f, tint, 9.0f, 18.0f - app_cap(app, &st.head) * 0.5f);
    app_text_box(app, title, &st.head, 30.0f, 18.0f, width - 30.0f, UI_ALIGN_START);
    f32 value_x = config_info_value_x(width);
    f32 top = 34.0f;
    for (u32 i = 0; i < count; i++) {
        f32 h = config_info_row_height(app, &rows[i], width);
        bool next_highlight = i + 1u < count && rows[i + 1u].highlight;
        if (rows[i].highlight) {
            app_rect(app, 0.0f, top + 2.0f, width, h - 4.0f,
                     app_alpha(tint, theme->dark ? 0.13f : 0.11f), 7.0f);
        } else if (i + 1u < count && !next_highlight) {
            app_rect(app, 0.0f, top + h - 1.0f, width, 1.0f, theme->hairline, 0.0f);
        }
        // A primeira linha no meio de uma faixa de 34; as seguintes a cada CONFIG_INFO_LINE.
        f32 base = app_baseline_center(app, top, CONFIG_INFO_ROW, &st.label);
        UI_TextStyle shown = st.value;
        if (rows[i].highlight) {
            shown.color = tint;
            shown.font = app->fonts.semibold;
        }
        Str8 text = rows[i].value.len > 0 ? rows[i].value : S8("—");
        if (rows[i].value.len == 0) {
            shown.color = theme->text_faint;
        }
        (void) config_lines(app, rows[i].label, &st.label, 8.0f, base, value_x - 16.0f,
                            CONFIG_INFO_LINE);
        (void) config_lines(app, text, &shown, value_x, base, width - value_x - 8.0f,
                            CONFIG_INFO_LINE);
        top += h;
    }
}

// Os dias até `date` ("AAAA-MM-DD"), contados hoje: "68 dias", "1 dia", "é hoje", "a data já
// passou"; `left` recebe a conta (vazio e 0 se não é uma data).
static Str8 config_countdown(App *app, Str8 date, i64 *left)
{
    i64 day = app_day_of(date);
    *left = 0;
    if (day < 0) {
        return (Str8) {0};
    }
    *left = day - app->today;
    return *left > 0    ? app_format_count(app->frame_arena, *left, "dia", "dias")
           : *left == 0 ? S8("é hoje")
                        : S8("a data já passou");
}

// A cor de um nome da paleta (brain/API/conteudo/ficha.md): o tom da informação quando vazio,
// "azul" (o padrão do formato: a cor da informação do app, o sálvia) ou desconhecido (a ficha
// informa; o verde é só do feito); o neutro, o secundário.
static Color config_sheet_tone(const App *app, Str8 name)
{
    Color tone = app_tone_style(app->theme, APP_TONE_INFO).text;
    if (str8_equal(name, S8("neutro"))) {
        return app->theme->text_muted;
    }
    if (name.len == 0 || str8_equal(name, S8("azul"))) {
        return tone;
    }
    (void) app_named_tone(app->theme, name, &tone);
    return tone;
}

// O ícone de um nome do índice; vazio: `fallback`.
static App_Icon config_sheet_icon(const App *app, Str8 name, App_IconId fallback)
{
    return name.len > 0 ? app_icon_for_name(app, name) : app->icons[fallback];
}

// Um bloco de texto da ficha (ou o "Conteúdo do edital" de reserva): o título e o texto em várias
// linhas, na medida de leitura (o painel continua largo; a linha de texto, não).
static void config_info_block(App *app, App_Icon icon, Color tint, Str8 title, Str8 text, f32 inner)
{
    UI_State *ui = app->ui;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(22.0f)})
    {
        UI_TextStyle head = app_text_style(app->fonts.semibold, APP_TYPE_ROW, app->theme->text);
        app_icon(app, icon, 16.0f, tint, 9.0f, 15.0f - app_cap(app, &head) * 0.5f);
        app_text_box(app, title, &head, 30.0f, 15.0f, inner - 30.0f, UI_ALIGN_START);
    }
    app_space_y(app, 4.0f);
    UI_TextStyle body = app_text_style(app->fonts.regular, APP_TYPE_BODY, app->theme->text_muted);
    body.wrap = UI_WRAP_WORDS;
    body.ellipsis = false;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(MIN(inner, CONFIG_READ_MAX + 30.0f)),
                         .height = ui_fit(),
                         .padding = {.left = 30.0f}})
    {
        ui_text(ui, text, &body);
    }
}

// O pedido concluído que importou o cargo `key` (a proveniência: o selo "Analisado"); nullptr se
// ele não veio de um pedido.
static const Db_Request *config_analysis_of(const App_Configuracoes *c, Str8 key)
{
    for (u32 i = 0; i < c->request_count; i++) {
        const Db_Request *r = &c->requests[i];
        if (r->state == DB_REQUEST_CONCLUIDO && str8_equal(r->cargo, key)) {
            return r;
        }
    }
    return nullptr;
}

// O cabeçalho da ficha: o ladrilho, o título ("Concórdia (SC) – Edital 001/2026") e o cargo, cada
// um em até três linhas medidas, e o selo "Analisado pelo agente" ao lado quando sobra largura
// para os textos (360 dp), ou numa faixa própria embaixo deles. Devolve a altura.
static f32 config_details_head(App *app, f32 inner, const Db_CargoSummary *s, bool analyzed,
                               bool draw)
{
    const App_Theme *theme = app->theme;
    Str8 orgao = app_orgao_short(s->orgao);
    Str8 title_text =
        str8_fmt(app->frame_arena, "%.*s – Edital %.*s", (int) orgao.len, (const char *) orgao.data,
                 (int) s->edital_numero.len, (const char *) s->edital_numero.data);
    UI_TextStyle title = app_text_style(app->fonts.semibold, APP_TYPE_SECTION, theme->text);
    UI_TextStyle sub = app_text_style(app->fonts.regular, APP_TYPE_BODY, theme->text_muted);
    Str8 seal = S8("Analisado pelo agente");
    f32 seal_w = analyzed ? app_seal_width(app, seal) : 0.0f;
    bool seal_beside = analyzed && inner - 64.0f - seal_w - 24.0f >= 360.0f;
    f32 text_w = inner - 64.0f - (seal_beside ? seal_w + 24.0f : 0.0f);
    u32 title_lines = MIN(app_wrap(&title, title_text, text_w).count, 3u);
    u32 sub_lines = MIN(app_wrap(&sub, s->name, text_w).count, 3u);
    f32 title_base = 25.0f;
    f32 sub_base = title_base + CONFIG_TITLE_LINE * (f32) (title_lines - 1u) + 22.0f;
    f32 text_end = sub_base + CONFIG_SUB_LINE * (f32) (sub_lines - 1u) + 9.0f;
    f32 seal_top = text_end + 8.0f;
    f32 height = MAX(56.0f, analyzed && !seal_beside ? seal_top + APP_SEAL_HEIGHT : text_end);
    if (draw) {
        app_icon_tile(app, app->icons[APP_ICON_BOOK_OPEN], 0.0f, 4.0f, 48.0f, 20.0f,
                      theme->text_muted);
        if (analyzed) {
            Color ink = app_tone_style(theme, APP_TONE_CORRECT).text;
            if (seal_beside) {
                (void) app_seal(app, seal, APP_ICON_CIRCLE_CHECK, ink, theme->accent, inner, 28.0f);
            } else {
                (void) app_seal(app, seal, APP_ICON_CIRCLE_CHECK, ink, theme->accent,
                                64.0f + seal_w, seal_top + APP_SEAL_HEIGHT * 0.5f);
            }
        }
        app_text_lines(app, &title, CONFIG_TITLE_LINE, title_text, title_lines, 64.0f, title_base,
                       text_w);
        app_text_lines(app, &sub, CONFIG_SUB_LINE, s->name, sub_lines, 64.0f, sub_base, text_w);
    }
    return height;
}

// Os dados do edital escolhido: o cabeçalho e as colunas (as da ficha do agente, ou a reserva), e
// o que ele tem.
static void config_details(App *app, f32 inner, const Db_CargoSummary *s)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *frame = app->frame_arena;
    const Db_Request *analysis = config_analysis_of(&app->configuracoes, s->key);
    f32 head_h = config_details_head(app, inner, s, analysis != nullptr, false);
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(head_h)})
    {
        (void) config_details_head(app, inner, s, analysis != nullptr, true);
    }
    app_space_y(app, 18.0f);

    // As colunas: as da ficha do agente; sem ficha, o que o cargo tem (o cargo, as datas, o resto).
    const Db_Sheet *sheet = &s->sheet;
    Config_InfoRow rows[DB_SHEET_COLUMNS][DB_SHEET_ROWS] = {};
    u32 counts[DB_SHEET_COLUMNS] = {};
    App_Icon icons[DB_SHEET_COLUMNS] = {};
    Color tints[DB_SHEET_COLUMNS] = {};
    Str8 titles[DB_SHEET_COLUMNS] = {};
    u32 columns = 0;
    bool missing = false; // a reserva tem um "—": a legenda diz o que ele quer dizer
    Color blue = app_tone_style(theme, APP_TONE_INFO).text;
    if (sheet->present) {
        columns = MIN(sheet->column_count, DB_SHEET_COLUMNS);
        for (u32 k = 0; k < columns; k++) {
            const Db_SheetColumn *col = &sheet->columns[k];
            titles[k] = col->title;
            icons[k] = config_sheet_icon(app, col->icon, APP_ICON_CIRCLE_INFO);
            tints[k] = config_sheet_tone(app, col->color);
            counts[k] = MIN(col->row_count, DB_SHEET_ROWS);
            for (u32 r = 0; r < counts[k]; r++) {
                const Db_SheetRow *row = &col->rows[r];
                i64 left = 0;
                rows[k][r] = (Config_InfoRow) {
                    .label = row->label,
                    .value = row->countdown.len > 0 ? config_countdown(app, row->countdown, &left)
                                                    : row->value,
                    .highlight = row->highlight,
                };
            }
        }
    } else {
        columns = 3;
        titles[0] = S8("Dados do cargo");
        titles[1] = S8("Datas principais");
        titles[2] = S8("Outras informações");
        icons[0] = app->icons[APP_ICON_BRIEFCASE];
        icons[1] = app->icons[APP_ICON_CALENDAR_DAYS];
        icons[2] = app->icons[APP_ICON_CIRCLE_INFO];
        tints[0] = tints[2] = theme->text_muted;
        tints[1] = blue; // a prova é o que a reserva destaca
        i64 left = 0;
        Str8 countdown = config_countdown(app, s->prova_em, &left);
        // A contagem pelo que ela é: "Faltam 74 dias", "Prova: é hoje", "Situação: realizada".
        // Uma previsão continua previsão quando a data chega (réplica 19b).
        bool sure = s->prova_confirmada;
        Config_InfoRow count_row = {S8("Faltam"), countdown, false};
        if (countdown.len > 0 && left == 0) {
            count_row = (Config_InfoRow) {
                S8("Situação"), sure ? S8("A prova é hoje") : S8("Data prevista para hoje"), false};
        } else if (countdown.len > 0 && left < 0) {
            count_row = (Config_InfoRow) {
                S8("Situação"), sure ? S8("Prova realizada") : S8("A data prevista já passou"),
                false};
        }
        Config_InfoRow cargo_rows[] = {
            {S8("Cargo"), s->name, false},
            {S8("Vagas"), s->vagas, false},
            {S8("Carga horária"), s->carga_horaria, false},
            {S8("Vencimento"),
             s->salary_cents >= 0 ? config_money(frame, s->salary_cents) : (Str8) {0}, false},
            {S8("Requisito"), s->requisito, false},
        };
        Config_InfoRow date_rows[] = {
            {S8("Publicação"), config_date_br(frame, s->publicado_em), false},
            // A banca ainda não confirmou: a data é uma previsão, e o rótulo diz.
            {s->prova_confirmada ? S8("Prova") : S8("Prova prevista"),
             config_date_br(frame, s->prova_em), true},
            count_row,
        };
        Config_InfoRow other_rows[] = {
            {S8("Banca"), s->banca, false},
            {S8("Órgão"), s->orgao, false},
            {S8("Nota mínima"),
             s->min_score_cents >= 0
                 ? str8_fmt(frame, "%d,%02d", s->min_score_cents / 100, s->min_score_cents % 100)
                 : (Str8) {0},
             false},
            {S8("Fonte"), s->fonte, false},
        };
        counts[0] = ARRAY_COUNT(cargo_rows);
        counts[1] = ARRAY_COUNT(date_rows);
        counts[2] = ARRAY_COUNT(other_rows);
        memcpy(rows[0], cargo_rows, sizeof(cargo_rows));
        memcpy(rows[1], date_rows, sizeof(date_rows));
        memcpy(rows[2], other_rows, sizeof(other_rows));
        for (u32 k = 0; k < columns; k++) {
            for (u32 r = 0; r < counts[k]; r++) {
                missing = missing || rows[k][r].value.len == 0;
            }
        }
    }
    // Quantas colunas por linha: todas quando cabem 320 dp cada; senão, de duas em duas, na ordem
    // do agente; uma só na janela estreita.
    u32 per_line = columns;
    while (per_line > 1u &&
           inner < CONFIG_INFO_MIN * (f32) per_line + CONFIG_INFO_GAP * (f32) (per_line - 1u)) {
        per_line = per_line > 2u ? 2u : 1u;
    }
    per_line = MAX(per_line, 1u);
    f32 col = floorf((inner - CONFIG_INFO_GAP * (f32) (per_line - 1u)) / (f32) per_line);
    f32 line_h[DB_SHEET_COLUMNS] = {};
    f32 total = 0.0f;
    for (u32 k = 0; k < columns; k++) {
        u32 line = k / per_line;
        line_h[line] = MAX(line_h[line], config_info_column_height(app, rows[k], counts[k], col));
    }
    u32 lines = columns > 0 ? (columns + per_line - 1u) / per_line : 0u;
    for (u32 l = 0; l < lines; l++) {
        total += line_h[l] + (l > 0 ? 24.0f : 0.0f);
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(total)})
    {
        f32 y = 0.0f;
        for (u32 l = 0; l < lines; l++) {
            for (u32 k = l * per_line; k < MIN(columns, (l + 1u) * per_line); k++) {
                u32 slot = k - l * per_line;
                f32 x = (col + CONFIG_INFO_GAP) * (f32) slot;
                if (slot > 0) {
                    app_rect(app, x - CONFIG_INFO_GAP * 0.5f, y + 6.0f, 1.0f, line_h[l] - 6.0f,
                             theme->divider, 0.0f);
                }
                UI_Style one = app_place(x, y, col, line_h[l]);
                UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &one)
                {
                    config_info_column(app, icons[k], tints[k], titles[k], rows[k], counts[k], col);
                }
            }
            y += line_h[l] + 24.0f;
        }
    }
    if (missing) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(26.0f)})
        {
            UI_TextStyle note =
                app_text_style(app->fonts.regular, APP_TYPE_CAPTION, theme->text_faint);
            app_text_box(app, S8("— o edital não informa"), &note, 8.0f, 20.0f, inner - 8.0f,
                         UI_ALIGN_START);
        }
    }
    // Os blocos de texto da ficha; sem ficha, o que a análise estruturou.
    if (!sheet->present || sheet->block_count > 0) {
        app_space_y(app, 16.0f);
        app_divider(app);
        app_space_y(app, 14.0f);
    }
    if (sheet->present) {
        for (u32 b = 0; b < MIN(sheet->block_count, DB_SHEET_BLOCKS); b++) {
            const Db_SheetBlock *block = &sheet->blocks[b];
            if (b > 0) {
                app_space_y(app, 14.0f);
            }
            config_info_block(app, config_sheet_icon(app, block->icon, APP_ICON_FILE_LINES),
                              config_sheet_tone(app, block->color), block->title, block->text,
                              inner);
        }
    } else {
        // A contagem que se confere, sem prometer o que talvez não esteja preenchido.
        Str8 materias = app_format_count(frame, s->materia_count, "matéria", "matérias");
        Str8 topics =
            app_format_count(frame, s->leaf_count, "tópico marcável", "tópicos marcáveis");
        config_info_block(
            app, app->icons[APP_ICON_FILE_LINES], theme->text_muted,
            analysis != nullptr ? S8("Conteúdo analisado pelo agente") : S8("Conteúdo do edital"),
            str8_fmt(frame, "%.*s · %.*s", (int) materias.len, (const char *) materias.data,
                     (int) topics.len, (const char *) topics.data),
            inner);
    }
}

// "22/11 às 10:30" de "2026-11-22 10:30:00"; vazio se não é um instante.
static Str8 config_when(Arena *arena, Str8 instant)
{
    App_DateTime d = {0};
    if (instant.len < 16 || !app_date_parse_iso(str8_prefix(instant, 10), &d)) {
        return (Str8) {0};
    }
    return str8_fmt(arena, "%02d/%02d às %.*s", d.day, d.month, 5,
                    (const char *) instant.data + 11);
}

// Os parâmetros de um pedido numa linha ("início 24/11 · Seg – Sex · 1 h 30 min por dia"): o tempo
// só dos grupos de dias marcados (o fim de semana sem sábado nem domingo não aparece); vazio
// quando o pedido não os traz.
static Str8 config_request_summary(Arena *arena, const Db_Request *r)
{
    Str8List parts = {0};
    App_DateTime d = {0};
    if (r->start.len == 10 && app_date_parse_iso(r->start, &d)) {
        str8_list_push(arena, &parts, str8_fmt(arena, "início %02d/%02d", d.day, d.month));
    }
    if (r->exam_month.len == 7) {
        str8_list_push(arena, &parts,
                       str8_fmt(arena, "prova prevista para %.*s/%.*s", 2,
                                (const char *) r->exam_month.data + 5, 4,
                                (const char *) r->exam_month.data));
    }
    u8 mask = (u8) (r->days & 0x7Fu);
    Str8 days = config_days_text(arena, mask, 0, 6);
    if (days.len > 0) {
        str8_list_push(arena, &parts, days);
    }
    bool weekdays = (mask & APP_CONFIG_WEEKDAYS) != 0;
    bool weekend = (mask & APP_CONFIG_WEEKEND) != 0;
    if (r->weekday_minutes >= 0 && r->weekend_minutes >= 0) {
        Str8 week = config_duration_text(arena, (u32) r->weekday_minutes);
        Str8 end = config_duration_text(arena, (u32) r->weekend_minutes);
        if (weekdays && weekend && r->weekday_minutes != r->weekend_minutes) {
            str8_list_push(arena, &parts,
                           str8_fmt(arena, "%.*s por dia útil e %.*s no fim de semana",
                                    (int) week.len, (const char *) week.data, (int) end.len,
                                    (const char *) end.data));
        } else if (weekdays || weekend) {
            Str8 one = weekdays ? week : end;
            str8_list_push(arena, &parts,
                           str8_fmt(arena, "%.*s por dia", (int) one.len, (const char *) one.data));
        }
    } else if (parts.count > 0) {
        str8_list_push(arena, &parts, S8("tempo estimado pela rotina"));
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

// O selo de um estado: o rótulo, o ícone, a tinta e o tom (0: neutro, sem cor). Na fila é espera,
// não processamento (neutro); em análise, sálvia; concluído, o verde discreto do feito; não deu
// certo, vermelho; cancelado, neutro.
static Str8 config_request_seal(const App_Theme *theme, Db_RequestState state, App_IconId *icon,
                                Color *ink, Color *tone)
{
    switch (state) {
    case DB_REQUEST_RECEBIDO:
        *icon = APP_ICON_CLOCK;
        *ink = theme->text_muted;
        *tone = 0;
        return S8("Aguardando análise");
    case DB_REQUEST_EM_ANDAMENTO:
        *icon = APP_ICON_GEAR;
        *ink = app_tone_style(theme, APP_TONE_INFO).text;
        *tone = *ink;
        return S8("Em análise");
    case DB_REQUEST_CONCLUIDO:
        *icon = APP_ICON_CIRCLE_CHECK;
        *ink = app_tone_style(theme, APP_TONE_CORRECT).text;
        *tone = theme->accent;
        return S8("Concluído");
    case DB_REQUEST_ERRO:
        *icon = APP_ICON_TRIANGLE_EXCLAMATION;
        *ink = app_tone_style(theme, APP_TONE_WRONG).text;
        *tone = theme->danger;
        return S8("Não deu certo");
    case DB_REQUEST_CANCELADO:
    case DB_REQUEST_STATE_COUNT:
        break;
    }
    *icon = APP_ICON_XMARK;
    *ink = theme->text_muted;
    *tone = 0;
    return S8("Cancelado");
}

// O nome do cargo `key` na lista dos editais ("Concórdia (SC) – Analista..."); a chave se ele não
// está nela.
static Str8 config_cargo_label(const App_Configuracoes *c, Str8 key)
{
    for (u32 i = 0; i < c->cargo_count; i++) {
        if (str8_equal(c->cargos[i].key, key)) {
            return c->items[i].label;
        }
    }
    return key;
}

// Um pedido ainda à espera de uma ação (do agente ou do dono): na fila, em análise ou com erro.
static bool config_request_open(const Db_Request *r)
{
    return r->state == DB_REQUEST_RECEBIDO || r->state == DB_REQUEST_EM_ANDAMENTO ||
           r->state == DB_REQUEST_ERRO;
}

// O título de um pedido pela intenção: "Análise do edital · Analista de Gestão Administrativa"
// (sem o cargo, o PDF), "Plano pré-edital · Polícia Federal".
static Str8 config_request_title(Arena *arena, const Db_Request *r)
{
    if (str8_equal(r->kind, db_request_kind_name(DB_REQUEST_PRE_EDITAL))) {
        return str8_fmt(arena, "Plano pré-edital · %.*s", (int) r->goal.len,
                        (const char *) r->goal.data);
    }
    Str8 what = r->want_cargo.len > 0 ? r->want_cargo : r->original_name;
    return str8_fmt(arena, "Análise do edital · %.*s", (int) what.len, (const char *) what.data);
}

static constexpr f32 CONFIG_REQ_TITLE_LINE = 22.0f;
static constexpr f32 CONFIG_REQ_META_LINE = 19.0f;

// Um pedido numa linha de altura medida: o ícone, o título inteiro, "enviado em … · o PDF", os
// parâmetros e o que o agente disse (o motivo de um erro em vermelho, na medida de leitura); o
// selo do estado e o × que desiste dos que não acabaram. Devolve a altura.
static f32 config_request_row(App *app, const Db_Request *r, f32 inner, bool draw)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Configuracoes *c = &app->configuracoes;
    Arena *frame = app->frame_arena;
    bool cancellable = config_request_open(r);
    App_IconId icon = APP_ICON_CLOCK;
    Color ink = 0;
    Color tone = 0;
    Str8 label = config_request_seal(theme, r->state, &icon, &ink, &tone);
    f32 right = cancellable ? inner - 44.0f : inner;
    f32 seal_x = right - app_seal_width(app, label);
    f32 text_x = 40.0f;
    f32 title_w = seal_x - 24.0f - text_x;
    f32 text_w = MIN(inner - text_x - 16.0f, CONFIG_READ_MAX);
    const UI_TextStyle *title_style = &app->text.row_title;
    UI_TextStyle meta = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
    UI_TextStyle said = meta;
    if (r->state == DB_REQUEST_ERRO) {
        said.color = app_tone_style(theme, APP_TONE_WRONG).text;
    }
    Str8 title = config_request_title(frame, r);
    Str8List facts = {0};
    Str8 when = config_when(frame, r->created_at);
    if (when.len > 0) {
        str8_list_push(
            frame, &facts,
            str8_fmt(frame, "enviado em %.*s", (int) when.len, (const char *) when.data));
    }
    if (r->original_name.len > 0) {
        str8_list_push(frame, &facts, r->original_name);
    }
    if (r->state == DB_REQUEST_CONCLUIDO && r->cargo.len > 0) {
        Str8 cargo = config_cargo_label(c, r->cargo);
        str8_list_push(frame, &facts,
                       str8_fmt(frame, "edital: %.*s", (int) cargo.len, (const char *) cargo.data));
    }
    Str8 fact_line = str8_list_join(frame, &facts, S8(" · "));
    Str8 summary = config_request_summary(frame, r);
    u32 title_lines = MIN(app_wrap(title_style, title, title_w).count, 3u);
    u32 summary_lines = summary.len > 0 ? app_wrap(&meta, summary, text_w).count : 0u;
    u32 said_lines = r->message.len > 0 ? app_wrap(&said, r->message, text_w).count : 0u;
    f32 base = 24.0f;
    f32 facts_base = base + CONFIG_REQ_TITLE_LINE * (f32) (title_lines - 1u) + 21.0f;
    f32 summary_base = facts_base + CONFIG_REQ_META_LINE;
    f32 said_base = summary_base + CONFIG_REQ_META_LINE * (f32) summary_lines;
    f32 height = MAX(74.0f, said_base + CONFIG_REQ_META_LINE * (f32) said_lines -
                                CONFIG_REQ_META_LINE + 18.0f);
    if (!draw) {
        return height;
    }
    bool pre = str8_equal(r->kind, db_request_kind_name(DB_REQUEST_PRE_EDITAL));
    app_icon(app, pre ? app->icons[APP_ICON_LAYER_GROUP] : app->icons[APP_ICON_FILE_PDF],
             pre ? 17.0f : 20.0f, theme->text_muted, 14.0f, 24.0f);
    (void) app_seal(app, label, icon, ink, tone, right, 24.0f);
    app_text_lines(app, title_style, CONFIG_REQ_TITLE_LINE, title, title_lines, text_x, base,
                   title_w);
    app_text_box(app, fact_line, &meta, text_x, facts_base, inner - text_x - 16.0f, UI_ALIGN_START);
    if (summary_lines > 0) {
        (void) config_lines(app, summary, &meta, text_x, summary_base, text_w,
                            CONFIG_REQ_META_LINE);
    }
    if (said_lines > 0) {
        (void) config_lines(app, r->message, &said, text_x, said_base, text_w,
                            CONFIG_REQ_META_LINE);
    }
    if (cancellable) {
        App_Button remove = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_XMARK],
            .icon_size = 13.0f,
            .box = app_place(inner - 36.0f, 24.0f - 18.0f, 36.0f, 36.0f),
            .flags = UI_NODE_ABSOLUTE,
            .tip = S8("Desistir do pedido"),
        };
        remove.box.radius = ui_corners_all(8.0f);
        UI_Id id = ui_id_index(ui, S8("desistir-do-pedido"), (u64) r->id);
        if (app_button(app, id, &remove).clicked) {
            app_confirm_open(app, APP_CONFIRM_REQUEST_CANCEL, r->id, title, id);
        }
    }
    return height;
}

// Os pedidos ao agente que estão no banco (os mais novos primeiro): todos os que esperam uma ação
// (na fila, em análise, com erro) e o histórico encerrado recolhido nos CONFIG_HISTORY_SHOWN mais
// novos, com "Mostrar os anteriores". A falha da leitura diz e relê, sem a lista sumir calada.
static void config_requests_list(App *app, f32 inner, u32 open)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Configuracoes *c = &app->configuracoes;
    Arena *frame = app->frame_arena;
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(24.0f)})
    {
        config_block_title(app, APP_ICON_LIST_CHECK, theme->text_muted,
                           open > 0 ? str8_fmt(frame, "Pedidos ao agente · %u em aberto", open)
                                    : S8("Pedidos ao agente"),
                           0.0f, 17.0f, inner);
    }
    if (c->requests_error.len > 0) {
        app_space_y(app, 8.0f);
        UI_NODE(ui, ui_id(ui, S8("pedidos-falhou")), 0,
                &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_COLUMN})
        {
            if (app_empty_block_in(app, inner, S8("Não foi possível ler os pedidos"),
                                   app_user_message(frame, c->requests_error),
                                   app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                    .clicked) {
                app_screen_invalidate(app);
            }
        }
        return;
    }
    if (open > 0) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(22.0f)})
        {
            UI_TextStyle hint =
                app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
            app_text_box(app, S8("O agente analisa os pedidos quando você o chama."), &hint, 30.0f,
                         16.0f, inner - 30.0f, UI_ALIGN_START);
        }
    }
    app_space_y(app, 8.0f);
    u32 closed = 0;
    u32 hidden = 0;
    u32 drawn = 0;
    for (u32 i = 0; i < c->request_count; i++) {
        const Db_Request *r = &c->requests[i];
        if (!config_request_open(r)) {
            if (closed++ >= CONFIG_HISTORY_SHOWN && !c->history_all) {
                hidden++;
                continue;
            }
        }
        if (drawn++ > 0) {
            app_divider(app);
        }
        f32 h = config_request_row(app, r, inner, false);
        UI_NODE(ui, ui_id_index(ui, S8("pedido"), (u64) r->id), 0,
                &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(h)})
        {
            (void) config_request_row(app, r, inner, true);
        }
    }
    if (hidden > 0 || (c->history_all && closed > CONFIG_HISTORY_SHOWN)) {
        app_space_y(app, 8.0f);
        Str8 label = c->history_all ? S8("Mostrar menos")
                                    : str8_fmt(frame, "Mostrar os %u pedidos anteriores", hidden);
        f32 w = app_measure(&app->text.button_small, label) + 32.0f;
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(36.0f)})
        {
            App_Button more = {
                .kind = APP_BUTTON_GHOST,
                .label = label,
                .text = &app->text.button_small,
                .box = app_place(30.0f, 0.0f, w, 36.0f),
                .flags = UI_NODE_ABSOLUTE,
            };
            more.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
            if (app_button(app, ui_id(ui, S8("pedidos-anteriores")), &more).clicked) {
                c->history_all = !c->history_all;
                app_request_frame(app);
            }
        }
    }
}

// Os pedidos, depois dos dados do edital (o tutorial a destaca).
static void config_requests(App *app, f32 inner)
{
    App_Configuracoes *c = &app->configuracoes;
    u32 open = 0;
    for (u32 i = 0; i < c->request_count; i++) {
        open += config_request_open(&c->requests[i]) ? 1u : 0u;
    }
    app_space_y(app, 18.0f);
    app_divider(app);
    app_space_y(app, 16.0f);
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_COLUMN})
    {
        app_anchor_fill(app, APP_ANCHOR_CONFIG_QUEUE, 0.0f);
        config_requests_list(app, inner, open);
    }
}

static void configuracoes_editais(App *app, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Configuracoes *c = &app->configuracoes;
    f32 inner = app_panel_inner(width);
    UI_Style panel = app_panel(app, width);
    UI_NODE(ui, 0, 0, &panel)
    {
        app_anchor_fill(app, APP_ANCHOR_CONFIG_EDITAIS, APP_PANEL_PAD_X);
        Str8 subtitle =
            S8("Adicione um edital para o agente analisar e escolha o edital em estudo");
        f32 limit = inner - app_measure(&app->text.button, S8("Adicionar edital")) - 54.0f - 24.0f;
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner),
                             .height = ui_fixed(app_panel_head_height(app, subtitle, limit))})
        {
            (void) config_add_button(app, inner);
            app_panel_head_wrapped(app, APP_ICON_BOOK_OPEN, theme->text_muted, S8("Editais"),
                                   (Str8) {0}, subtitle, limit);
        }
        app_space_y(app, 14.0f);
        app_divider(app);
        app_space_y(app, 6.0f);
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(inner),
                             .height = ui_fixed(config_current_height(inner))})
        {
            config_current(app, inner);
        }
        app_space_y(app, 22.0f);
        app_divider(app);
        app_space_y(app, 20.0f);
        if (c->error.len > 0) {
            // A leitura falhou: diz e relê, sem dizer "nenhum edital" de uma consulta que não
            // aconteceu.
            UI_NODE(ui, ui_id(ui, S8("editais-falhou")), 0,
                    &(UI_Style) {.width = ui_fixed(inner), .direction = UI_DIRECTION_COLUMN})
            {
                if (app_empty_block_in(app, inner, S8("Não foi possível ler os editais"),
                                       app_failure_reason(app->frame_arena, c->error, true),
                                       app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                        .clicked) {
                    app_screen_invalidate(app);
                }
            }
        } else if (c->edital.selected >= 0 && (u32) c->edital.selected < c->cargo_count) {
            config_details(app, inner, &c->cargos[c->edital.selected]);
        } else {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(inner), .height = ui_fixed(40.0f)})
            {
                app_text_box(app,
                             c->cargo_count > 0
                                 ? S8("Nenhum edital em estudo: escolha um na lista acima.")
                                 : S8("Nenhum edital ainda: adicione um para o agente "
                                      "analisar."),
                             &app->text.row_meta, 0.0f, 24.0f, inner, UI_ALIGN_START);
            }
        }
        if (c->request_count > 0 || c->requests_error.len > 0) {
            config_requests(app, inner);
        }
    }
}
