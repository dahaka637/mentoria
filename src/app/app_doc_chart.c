// app_doc_chart.c — o renderizador de documento, terceira parte: os gráficos (o bloco ```grafico,
// brain/API/conteudo/markdown.md, "Gráficos"). O formato é de linhas "chave: valor", lido aqui (o
// projeto só tem um leitor de JSON, o do SQLite, e ele não é do app); barras, linhas, pizza e
// rosca, radar, com título, legenda, valores e a alternativa em tabela ("Ver tabela"). As formas
// que não são retângulos viram máscaras A8 pelo raster, uma vez por composição; senos e cossenos
// saem de polinômios (sem funções transcendentais: os pixels são os mesmos no Linux e no Windows).

// Compara a chave (sem caixa nem acento) com um nome em ASCII.
static bool app_chart_key_is(Str8 key, const char *name)
{
    u64 n = 0;
    for (u64 at = 0; at < key.len;) {
        UTF8Decode decoded = utf8_decode(key.data + at, key.len - at);
        at += decoded.size;
        if (name[n] == '\0' || utf8_fold(decoded.codepoint) != (u32) (u8) name[n]) {
            return false;
        }
        n++;
    }
    return name[n] == '\0';
}

// Número decimal: sinal opcional, algarismos e uma parte decimal com ',' ou '.' (sem separador de
// milhar). `decimals` recebe as casas escritas.
static bool app_chart_number(Str8 text, f64 *value, i32 *decimals)
{
    text = str8_trim(text);
    u64 i = 0;
    bool negative = false;
    if (i < text.len && (text.data[i] == '-' || text.data[i] == '+')) {
        negative = text.data[i] == '-';
        i++;
    }
    u64 mantissa = 0;
    u32 digits = 0;
    i32 places = -1;
    for (; i < text.len; i++) {
        u8 c = text.data[i];
        if ((c == ',' || c == '.') && places < 0 && digits > 0) {
            places = 0;
            continue;
        }
        if (c < '0' || c > '9' || digits >= 15) {
            return false;
        }
        mantissa = mantissa * 10u + (u64) (c - '0');
        digits++;
        places += places >= 0 ? 1 : 0;
    }
    if (digits == 0 || places == 0) {
        return false;
    }
    f64 v = (f64) mantissa;
    for (i32 p = 0; p < places; p++) {
        v /= 10.0;
    }
    *value = negative ? -v : v;
    *decimals = MAX(places, 0);
    return true;
}

// Separa `text` nos '|' (cada parte sem os espaços das pontas).
static u32 app_chart_split(Str8 text, Str8 *parts, u32 capacity)
{
    u32 count = 0;
    u64 from = 0;
    for (u64 i = 0; i <= text.len; i++) {
        if (i == text.len || text.data[i] == '|') {
            if (count < capacity) {
                parts[count] = str8_trim(str8_substr(text, from, i));
            }
            count++;
            from = i + 1;
        }
    }
    return count;
}

// Lê o bloco. false com a mensagem ("linha 3: ...") em `error`.
static bool app_chart_parse(Arena *arena, Str8 text, App_Chart *chart, Str8 *error)
{
    *chart = (App_Chart) {.decimals = -1};
    bool has_kind = false;
    i32 written = 0;
    u32 line = 0;
    u32 highlight_line = 0;
    for (u64 at = 0; at < text.len;) {
        u64 end = at;
        while (end < text.len && text.data[end] != '\n') {
            end++;
        }
        Str8 row = str8_trim(str8_substr(text, at, end));
        at = end + 1;
        line++;
        if (row.len == 0 || row.data[0] == '#') {
            continue;
        }
        u64 colon = str8_find(row, S8(":"), 0);
        if (colon >= row.len) {
            *error = str8_fmt(arena, "linha %u: falta o ':' entre a chave e o valor", line);
            return false;
        }
        Str8 key = str8_trim(str8_prefix(row, colon));
        Str8 value = str8_trim(str8_skip(row, colon + 1));
        if (app_chart_key_is(key, "tipo")) {
            static const struct {
                const char *name;
                App_ChartKind kind;
            } kinds[] = {{"barras", APP_CHART_BARS},
                         {"linhas", APP_CHART_LINES},
                         {"pizza", APP_CHART_PIE},
                         {"rosca", APP_CHART_DONUT},
                         {"radar", APP_CHART_RADAR}};
            has_kind = false;
            for (u32 k = 0; k < ARRAY_COUNT(kinds); k++) {
                if (app_chart_key_is(value, kinds[k].name)) {
                    chart->kind = kinds[k].kind;
                    has_kind = true;
                }
            }
            if (!has_kind) {
                *error = str8_fmt(arena,
                                  "linha %u: tipo \"%.*s\" não existe (barras, linhas, pizza, "
                                  "rosca ou radar)",
                                  line, (int) value.len, (const char *) value.data);
                return false;
            }
        } else if (app_chart_key_is(key, "titulo")) {
            chart->title = value;
        } else if (app_chart_key_is(key, "subtitulo")) {
            chart->subtitle = value;
        } else if (app_chart_key_is(key, "nota")) {
            chart->note = value;
        } else if (app_chart_key_is(key, "prefixo")) {
            chart->prefix = value;
        } else if (app_chart_key_is(key, "sufixo")) {
            chart->suffix = value;
        } else if (app_chart_key_is(key, "rotulos")) {
            chart->label_count = app_chart_split(value, chart->labels, APP_CHART_MAX_LABELS);
            if (chart->label_count > APP_CHART_MAX_LABELS) {
                *error =
                    str8_fmt(arena, "linha %u: no máximo %u rótulos", line, APP_CHART_MAX_LABELS);
                return false;
            }
        } else if (app_chart_key_is(key, "serie")) {
            if (chart->series_count == APP_CHART_MAX_SERIES) {
                *error =
                    str8_fmt(arena, "linha %u: no máximo %u séries", line, APP_CHART_MAX_SERIES);
                return false;
            }
            Str8 parts[APP_CHART_MAX_LABELS + 1] = {0};
            u32 count = app_chart_split(value, parts, APP_CHART_MAX_LABELS + 1);
            if (count < 2 || count > APP_CHART_MAX_LABELS + 1) {
                *error = str8_fmt(arena, "linha %u: a série é \"nome | valor | valor ...\"", line);
                return false;
            }
            App_ChartSeries *series = &chart->series[chart->series_count++];
            series->name = parts[0];
            series->count = count - 1;
            series->line = line;
            for (u32 i = 1; i < count; i++) {
                i32 places = 0;
                if (!app_chart_number(parts[i], &series->values[i - 1], &places)) {
                    *error = str8_fmt(arena,
                                      "linha %u: \"%.*s\" não é um número (use 1234,5 ou 1234.5, "
                                      "sem separador de milhar)",
                                      line, (int) parts[i].len, (const char *) parts[i].data);
                    return false;
                }
                written = MAX(written, places);
            }
        } else if (app_chart_key_is(key, "casas")) {
            f64 places = 0.0;
            i32 ignored = 0;
            if (!app_chart_number(value, &places, &ignored) || places < 0.0 || places > 4.0 ||
                ignored != 0) {
                *error = str8_fmt(arena, "linha %u: casas vai de 0 a 4", line);
                return false;
            }
            chart->decimals = (i32) places;
        } else if (app_chart_key_is(key, "destaque")) {
            f64 index = 0.0;
            i32 places = 0;
            // A faixa conferida antes da conversão: fora de u32, ela seria indefinida; o número
            // além dos rótulos é recusado depois, com eles lidos.
            if (!app_chart_number(value, &index, &places) || places != 0 || index < 1.0 ||
                index > (f64) UINT32_MAX) {
                *error =
                    str8_fmt(arena, "linha %u: destaque é o número do rótulo (1, 2, ...)", line);
                return false;
            }
            chart->highlight = (u32) index;
            highlight_line = line;
        } else if (app_chart_key_is(key, "max")) {
            i32 places = 0;
            if (!app_chart_number(value, &chart->max, &places) || !(chart->max > 0.0)) {
                *error = str8_fmt(arena, "linha %u: max precisa ser um número maior que 0", line);
                return false;
            }
            chart->has_max = true;
        } else {
            *error = str8_fmt(arena,
                              "linha %u: chave \"%.*s\" desconhecida (tipo, titulo, subtitulo, "
                              "rotulos, serie, prefixo, sufixo, casas, destaque, max, nota)",
                              line, (int) key.len, (const char *) key.data);
            return false;
        }
    }
    if (!has_kind) {
        *error = S8("falta a linha \"tipo: barras\" (ou linhas, pizza, rosca, radar)");
        return false;
    }
    if (chart->label_count == 0) {
        *error = S8("falta a linha \"rotulos: a | b | c\"");
        return false;
    }
    if (chart->series_count == 0) {
        *error = S8("falta uma linha \"serie: nome | valor | valor ...\"");
        return false;
    }
    for (u32 s = 0; s < chart->series_count; s++) {
        const App_ChartSeries *series = &chart->series[s];
        if (series->count != chart->label_count) {
            *error = str8_fmt(arena, "linha %u: %u valores para %u rótulos", series->line,
                              series->count, chart->label_count);
            return false;
        }
    }
    bool round = chart->kind == APP_CHART_PIE || chart->kind == APP_CHART_DONUT;
    if (round) {
        if (chart->series_count != 1) {
            *error = S8("pizza e rosca têm uma série só");
            return false;
        }
        for (u32 i = 0; i < chart->label_count; i++) {
            if (chart->series[0].values[i] < 0.0) {
                *error = S8("pizza e rosca não têm valores negativos");
                return false;
            }
        }
    }
    if (chart->kind == APP_CHART_RADAR && chart->label_count < 3) {
        *error = S8("o radar precisa de pelo menos 3 rótulos");
        return false;
    }
    if (chart->highlight > chart->label_count) {
        *error = str8_fmt(arena, "linha %u: destaque %u passa dos %u rótulos", highlight_line,
                          chart->highlight, chart->label_count);
        return false;
    }
    if (chart->decimals < 0) {
        chart->decimals = MIN(written, 4);
    }
    return true;
}

// O gráfico: cabeçalho (título, subtítulo, "Ver tabela"), o desenho e, trocando com ele, a mesma
// informação numa tabela. Bloco inválido: o texto dele e o motivo, como código com erro.
static App_DocBox *app_doc_chart(App_DocBuild *b, const Md_Node *node, f32 x, f32 width)
{
    const App_Theme *theme = b->theme;
    const App_Fonts *fonts = &b->app->fonts;
    App_Chart *chart = PUSH_STRUCT(b->arena, App_Chart);
    Str8 error = {0};
    if (!app_chart_parse(b->arena, node->text, chart, &error)) {
        Str8 text =
            str8_fmt(b->arena, "%.*s# gráfico inválido: %.*s", (int) node->text.len,
                     (const char *) node->text.data, (int) error.len, (const char *) error.data);
        return app_doc_code(b, text, S8("grafico"), x, width, true);
    }
    u32 fold = app_doc_fold(b, APP_DOC_FOLD_CHART, node->begin, false, true);
    App_DocBox *box = app_doc_new_box(b, APP_DOC_STACK, x, width);

    // Cabeçalho.
    App_DocBox *head = app_doc_new_box(b, APP_DOC_LEAF, 0.0f, width);
    App_DocOps ops = {0};
    f32 y = 0.0f;
    Str8 toggles[2] = {S8("Ver tabela"), S8("Ver gráfico")};
    App_IconId toggle_icons[2] = {APP_ICON_DATA_TABLE, APP_ICON_CHART_COLUMN};
    f32 toggle_width = 0.0f;
    for (u32 i = 0; i < 2; i++) {
        toggle_width = MAX(toggle_width, app_doc_label(b, nullptr, toggles[i], fonts->medium, 13.0f,
                                                       0, 0.0f, 0.0f, MD_ALIGN_LEFT, 0));
    }
    toggle_width += app_doc_px(b, 12.0f + 6.0f);
    f32 title_width = width - toggle_width - app_doc_px(b, 16.0f);
    if (chart->title.len > 0) {
        App_DocStyle style = app_doc_style(b, APP_DOC_UI, 2, 14.5f, 20.0f, theme->text);
        style.base = 0.75f;
        TempArena scratch = scratch_begin(&b->arena, 1);
        App_DocPieces pieces = app_doc_text_pieces(scratch.arena, chart->title, 0);
        App_DocInline text =
            app_doc_inline(b, &ops, head, &pieces, &style, 0.0f, 0.0f, title_width, 0);
        scratch_end(scratch);
        y += text.height;
    }
    if (chart->subtitle.len > 0) {
        App_DocStyle style = app_doc_style(b, APP_DOC_UI, 0, 13.0f, 20.0f, theme->text_muted);
        TempArena scratch = scratch_begin(&b->arena, 1);
        App_DocPieces pieces = app_doc_text_pieces(scratch.arena, chart->subtitle, 0);
        App_DocInline text =
            app_doc_inline(b, &ops, head, &pieces, &style, 0.0f, y, title_width, 0);
        scratch_end(scratch);
        y += text.height;
    }
    f32 toggle_base = app_doc_round(app_doc_px(b, 15.0f));
    for (u32 i = 0; i < 2; i++) {
        u32 first = ops.count;
        app_doc_label(b, &ops, toggles[i], fonts->medium, 13.0f, theme->text_muted, width,
                      toggle_base, MD_ALIGN_RIGHT, 0);
        f32 w = app_doc_label(b, nullptr, toggles[i], fonts->medium, 13.0f, 0, 0.0f, 0.0f,
                              MD_ALIGN_LEFT, 0);
        app_doc_icon(b, &ops, b->app->icons[toggle_icons[i]], 12.0f, theme->text_muted,
                     width - w - app_doc_px(b, 6.0f + 6.0f), toggle_base - app_doc_px(b, 4.5f));
        for (u32 k = first; k < ops.count; k++) {
            ops.items[k].flags |= i == 0 ? APP_DOC_OP_IF_CLOSED : APP_DOC_OP_IF_OPEN;
            ops.items[k].ref = fold;
        }
    }
    App_DocTarget *target = app_doc_target(
        b, APP_DOC_TARGET_FOLD, fold, head,
        (Rect) {width - toggle_width - app_doc_px(b, 8.0f), toggle_base - app_doc_px(b, 17.0f),
                width + app_doc_px(b, 6.0f), toggle_base + app_doc_px(b, 7.0f)});
    target->veil = true;
    target->radius = app_doc_px(b, 6.0f);
    if (chart->series_count > 1 && chart->kind != APP_CHART_PIE && chart->kind != APP_CHART_DONUT) {
        y += app_doc_px(b, 8.0f);
        y += app_chart_legend(b, &ops, chart, 0.0f, y + app_doc_px(b, 14.0f), width);
    }
    head->height = app_doc_round(MAX(y + app_doc_px(b, 16.0f), app_doc_px(b, 36.0f)));
    app_doc_set_ops(head, &ops);
    app_doc_append(box, head, 0.0f);

    // O desenho.
    App_DocBox *drawing = app_doc_new_box(b, APP_DOC_FOLD, 0.0f, width);
    drawing->fold = fold;
    drawing->invert = true;
    App_DocBox *plot = app_doc_new_box(b, APP_DOC_LEAF, 0.0f, width);
    App_DocOps plot_ops = {0};
    f32 top = app_doc_px(b, 20.0f);
    f32 height = app_chart_plot(b, &plot_ops, chart, width, top, 0.0f);
    if (chart->note.len > 0) {
        App_DocStyle style = app_doc_style(b, APP_DOC_UI, 0, 13.0f, 19.0f, theme->text_muted);
        TempArena scratch = scratch_begin(&b->arena, 1);
        App_DocPieces pieces = app_doc_text_pieces(scratch.arena, chart->note, 0);
        height += app_doc_px(b, 8.0f);
        App_DocInline text =
            app_doc_inline(b, &plot_ops, plot, &pieces, &style, 0.0f, height, width, 0);
        height += text.height;
        scratch_end(scratch);
    }
    App_DocTarget *inspection =
        app_doc_target(b, APP_DOC_TARGET_CHART, fold, plot, (Rect) {0, top, width, height});
    inspection->chart = chart;
    inspection->inside = true;
    plot->height = app_doc_round(height);
    app_doc_set_ops(plot, &plot_ops);
    app_doc_append(drawing, plot, 0.0f);
    app_doc_append(box, drawing, 0.0f);

    // A tabela: rótulo e uma coluna por série (pizza e rosca: valor e %).
    bool round_chart = chart->kind == APP_CHART_PIE || chart->kind == APP_CHART_DONUT;
    u32 columns = 1 + (round_chart ? 2u : chart->series_count);
    u32 rows = 1 + chart->label_count;
    App_DocPieces *cells = PUSH_ARRAY(b->arena, App_DocPieces, (u64) rows * columns);
    Md_Align *align = PUSH_ARRAY(b->arena, Md_Align, columns);
    f64 total = 0.0;
    for (u32 i = 0; i < chart->label_count; i++) {
        total += chart->series[0].values[i];
    }
    for (u32 c = 1; c < columns; c++) {
        align[c] = MD_ALIGN_RIGHT;
        Str8 name =
            round_chart ? (c == 1 ? chart->series[0].name : S8("%")) : chart->series[c - 1].name;
        cells[c] = app_doc_text_pieces(b->arena, name, 0);
    }
    for (u32 i = 0; i < chart->label_count; i++) {
        App_DocPieces *row = &cells[(u64) (i + 1) * columns];
        row[0] = app_doc_text_pieces(b->arena, chart->labels[i], 0);
        for (u32 c = 1; c < columns; c++) {
            f64 v = round_chart ? chart->series[0].values[i] : chart->series[c - 1].values[i];
            Str8 text = app_chart_format(b->arena, chart, v);
            if (round_chart && c == 2) {
                Str8 share =
                    app_format_decimal(b->arena, total > 0.0 ? v * 100.0 / total : 0.0, 1, true);
                text = str8_fmt(b->arena, "%.*s%%", (int) share.len, (const char *) share.data);
            }
            row[c] = app_doc_text_pieces(b->arena, text, 0);
        }
    }
    App_DocBox *table = app_doc_new_box(b, APP_DOC_FOLD, 0.0f, width);
    table->fold = fold;
    table->pad_top = app_doc_px(b, 12.0f);
    app_doc_append(table, app_doc_grid(b, cells, rows, columns, align, 0.0f, width), 0.0f);
    app_doc_append(box, table, 0.0f);
    b->layout->folds[fold].box = table;
    return box;
}
