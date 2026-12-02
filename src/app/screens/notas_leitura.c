// notas_leitura.c — a leitura de uma nota (parte de notas.c): o voltar, o cabeçalho (o caminho no
// edital, o título com a estrela e a linha dos fatos: tipo, tempo de leitura, data e autor), o
// sumário na margem esquerda, o texto pelo renderizador de documento (app_doc*.c) na medida que
// sobra entre as margens (notes_measure) e o painel na margem direita (revisão, itens do edital,
// versões). O sumário e o painel são texto sem caixa e ficam nas margens. Em janela estreita
// (coluna abaixo de NOTES_MEDIUM) descem para baixo do título, lado a lado com uma divisória
// vertical (sem sumário, as partes do painel lado a lado), com "No edital" e "Versões" recolhíveis.

// Uma linha "rótulo" do painel e do sumário ("Nesta nota", "Revisão"...).
static void notes_label(App *app, const Notes_Styles *st, Str8 label)
{
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f), .height = ui_fixed(26.0f)})
    {
        app_text_fit(app, label, &st->label, 0.0f, 13.0f);
    }
}

// Os títulos do sumário: os de nível 2 e 3 (o de nível 1 é o título da nota).
static bool notes_toc_level(u8 level) { return level == 2 || level == 3; }

// O título em que a leitura está: o último cujo topo passou da linha de leitura (30% da janela); no
// fim da rolagem, o último que aparece. Os de dentro de um recolhível fechado não contam (a posição
// deles é a do recolhível). UINT32_MAX = nenhum (antes do primeiro).
static u32 notes_toc_current(App *app, const App_Doc *doc, UI_Id doc_id)
{
    const App_DocHeading *headings = nullptr;
    u32 count = app_doc_headings(doc, &headings);
    Rect rect = ui_rect(app->ui, doc_id);
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    u32 current = UINT32_MAX;
    u32 first = UINT32_MAX;
    if (rect_is_empty(rect) || rect_is_empty(scroll.view)) {
        for (u32 i = 0; i < count && first == UINT32_MAX; i++) {
            first = notes_toc_level(headings[i].level) && !headings[i].hidden ? i : first;
        }
        return first;
    }
    f32 top = rect.y0 - scroll.view.y0 + scroll.offset; // o topo do documento no conteúdo (px)
    f32 view = rect_height(scroll.view);
    bool at_end = scroll.max > 0.0f && scroll.now >= scroll.max - 1.0f;
    f32 line = scroll.now + view * 0.3f;
    for (u32 i = 0; i < count; i++) {
        if (!notes_toc_level(headings[i].level) || headings[i].hidden) {
            continue;
        }
        f32 y = top + headings[i].y * app->scale;
        first = first == UINT32_MAX ? i : first;
        if (y <= line || (at_end && y < scroll.now + view)) {
            current = i;
        }
    }
    return current == UINT32_MAX ? first : current;
}

// Quantos títulos o sumário lista (0 = a nota não tem sumário).
static u32 notes_toc_count(const App_Doc *doc)
{
    const App_DocHeading *headings = nullptr;
    u32 count = app_doc_headings(doc, &headings);
    u32 listed = 0;
    for (u32 i = 0; i < count; i++) {
        listed += notes_toc_level(headings[i].level) ? 1u : 0u;
    }
    return listed;
}

// O botão do fim da prévia do sumário: "Ver o sumário inteiro · 6" e, aberto, "Ver menos".
static void notes_toc_more(App *app, const Notes_Styles *st, bool *whole, u32 listed)
{
    UI_State *ui = app->ui;
    UI_Id id = ui_id(ui, S8("sumario-inteiro"));
    UI_Signal signal = ui_signal(ui, id);
    if (signal.clicked) {
        *whole = !*whole;
    }
    Str8 label =
        *whole ? S8("Ver menos") : str8_fmt(app->frame_arena, "Ver o sumário inteiro · %u", listed);
    UI_Style box = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(NOTES_TOC_ROW),
        .radius = ui_corners_all(6.0f),
        .background = app_veil(app, id, signal.hovered, signal.pressed && signal.hovered),
    };
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                .name = label,
                                .states = *whole ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED});
        UI_TextStyle style = st->toc;
        if (signal.hovered || signal.focus_visible) {
            style.color = app->theme->text;
        }
        f32 base = app_baseline_center(app, 0.0f, NOTES_TOC_ROW, &style);
        app_text_fit(app, label, &style, 14.0f, base);
        app_icon(app, app->icons[*whole ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN], 10.0f,
                 style.color, 14.0f + app_measure(&style, label) + 12.0f,
                 base - app_cap(app, &style) * 0.5f);
    }
}

// O sumário: "Nesta nota" e os títulos inteiros, em até três linhas de 20 dp (a linha tem no mínimo
// NOTES_TOC_ROW: eram 32 dp e uma linha); clique rola até eles. Na prévia (`preview`: embaixo do
// título, no estreito), passando de NOTES_TOC_PREVIEW + 1 títulos, só os primeiros e "Ver o sumário
// inteiro" (o sumário empurrava o texto).
#define NOTES_TOC_PREVIEW 3u

static void notes_toc(App *app, const Notes_Styles *st, App_Doc *doc, UI_Id doc_id, f32 width,
                      bool preview)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_DocHeading *headings = nullptr;
    u32 count = app_doc_headings(doc, &headings);
    if (notes_toc_count(doc) == 0) {
        return;
    }
    u32 current = notes_toc_current(app, doc, doc_id);
    notes_label(app, st, S8("Nesta nota"));
    u32 listed = notes_toc_count(doc);
    bool *whole = &app->notes.side_open[2];
    bool cut = preview && listed > NOTES_TOC_PREVIEW + 1u;
    u32 shown = 0;
    for (u32 i = 0; i < count; i++) {
        if (!notes_toc_level(headings[i].level)) {
            continue;
        }
        if (cut && !*whole && shown == NOTES_TOC_PREVIEW) {
            break;
        }
        shown++;
        UI_Id id = ui_id_index(ui, S8("sumario"), i);
        UI_Signal signal = ui_signal(ui, id);
        bool active = i == current;
        bool deep = headings[i].level == 3;
        UI_TextStyle text =
            active ? app_text_style(app->fonts.medium, deep ? 13.0f : 14.0f, theme->text)
                   : (deep ? st->toc_small : st->toc);
        if (signal.hovered || signal.focus_visible) {
            text.color = theme->text;
        }
        f32 x = deep ? 28.0f : 14.0f;
        u32 lines = app_wrap_count(&text, headings[i].text, width - x - 4.0f, 3u);
        f32 extra = 20.0f * (f32) (lines - 1u);
        UI_Style row = {
            .width = ui_fixed(width),
            .height = ui_fixed(NOTES_TOC_ROW + extra),
            .radius = ui_corners_all(6.0f),
            .background = app_veil(app, id, signal.hovered, signal.pressed && signal.hovered),
        };
        UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &row)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LINK,
                                            .name = headings[i].text,
                                            .states = active ? (u16) UI_SEM_SELECTED : 0});
            if (active) {
                app_rect(app, 0.0f, (NOTES_TOC_ROW - 18.0f) * 0.5f, 2.0f, 18.0f + extra,
                         theme->text, 1.0f);
            }
            app_text_lines(app, &text, 20.0f, headings[i].text, lines, x,
                           app_baseline_center(app, 0.0f, NOTES_TOC_ROW, &text), width - x - 4.0f);
        }
        if (signal.clicked) {
            app_doc_scroll_to(app, doc, i);
        }
    }
    if (cut) {
        notes_toc_more(app, st, whole, listed);
    }
}

// Os pais de um item do edital no painel ("Aritmética", do rótulo "Aritmética › Razões"); vazio
// se ele é de primeiro nível.
static Str8 notes_item_parents(const Db_NoteItem *item)
{
    u64 cut = item->label.len;
    for (u64 at = str8_find(item->label, S8(" › "), 0); at < item->label.len;
         at = str8_find(item->label, S8(" › "), at + 1)) {
        cut = at;
    }
    return cut < item->label.len ? str8_prefix(item->label, cut) : (Str8) {0};
}

// Um item do edital no painel: o nome inteiro em até três linhas de 20 dp, com a seta no fim da
// última (o nome era cortado); abre o tópico no Edital.
static void notes_panel_item(App *app, const Notes_Styles *st, const Db_NoteItem *item, u32 index,
                             f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    if (item->name.len == 0) {
        // Saiu do edital numa reimportação: a chave fica, sem ligação.
        u64 slash = item->key.len;
        while (slash > 0 && item->key.data[slash - 1] != '/') {
            slash--;
        }
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(24.0f)})
        {
            app_text_box(app, str8_skip(item->key, slash), &st->path, 0.0f, 16.0f, width,
                         UI_ALIGN_START);
        }
        return;
    }
    UI_Id id = ui_id_index(ui, S8("no-edital"), index);
    UI_Signal signal = ui_signal(ui, id);
    bool lit = signal.hovered || signal.focus_visible;
    const UI_TextStyle *link = &st->panel_link;
    f32 name_w = MAX(1.0f, width - 14.0f - 24.0f); // a seta e a folga dela no fim
    App_Lines wrapped = app_wrap(link, item->name, name_w);
    u32 lines = MAX(1u, MIN(wrapped.count, 3u));
    f32 last_w = lines < wrapped.count || wrapped.count == 0
                     ? name_w
                     : MIN(name_w, app_measure(link, wrapped.line[lines - 1u]));
    UI_Style box = {
        .width = ui_fixed(width),
        .height = ui_fixed(6.0f + 20.0f * (f32) lines),
        .radius = ui_corners_all(6.0f),
    };
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LINK, .name = item->name});
        f32 base = 16.0f;
        f32 mid = base - app_cap(app, link) * 0.5f;
        app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 8.0f, theme->text_muted, 4.0f, mid);
        app_text_lines(app, link, 20.0f, item->name, lines, 14.0f, base, name_w);
        f32 shift =
            ui_anim_f32(ui, id, APP_PROP_X, lit ? 3.0f : 0.0f, ui_motion(UI_DURATION_SHORT));
        app_icon(app, app->icons[APP_ICON_ARROW_RIGHT], 11.0f,
                 ui_anim_color(ui, id, APP_PROP_ICON, lit ? theme->text : theme->text_muted,
                               app_hover_motion(lit)),
                 14.0f + last_w + 12.0f + shift, mid + 20.0f * (f32) (lines - 1u));
    }
    if (signal.clicked && app_open_topic(app, item->key)) {
        app->next.from_note = true;
        app->next.from_crono = false; // o voltar do Edital é para a nota
    }
}

// Uma linha de texto do painel, quebrando por palavras.
static void notes_panel_text(App *app, const UI_TextStyle *style, Str8 text)
{
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f)}) { ui_text(app->ui, text, style); }
}

static void notes_panel_rule(App *app, f32 space)
{
    app_space_y(app, space);
    app_rule(app, app->theme->divider);
    app_space_y(app, space);
}

static void notes_panel_review_history(App *app, const Notes_Styles *st);

// O rótulo de uma parte do painel. No estreito (`fold`), um botão que abre e recolhe a parte ("No
// edital · 3" e a seta), que começa recolhida (o texto da nota começava longe do título); devolve
// se a parte está aberta.
static bool notes_part_head(App *app, const Notes_Styles *st, Str8 label, u32 count, bool fold,
                            bool *open)
{
    if (!fold) {
        notes_label(app, st, label);
        return true;
    }
    UI_State *ui = app->ui;
    UI_Id id = ui_id_index(ui, S8("parte"), hash_str8(label, 0));
    UI_Signal signal = ui_signal(ui, id);
    if (signal.clicked) {
        *open = !*open;
    }
    UI_Style box = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(30.0f),
        .radius = ui_corners_all(6.0f),
        .background = app_veil(app, id, signal.hovered, signal.pressed && signal.hovered),
    };
    UI_NODE(ui, id, UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &box)
    {
        ui_semantic(
            ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                .name = label,
                                .states = *open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED});
        Str8 text = str8_fmt(app->frame_arena, "%.*s · %u", (int) label.len,
                             (const char *) label.data, count);
        UI_TextStyle style = st->label;
        if (signal.hovered || signal.focus_visible) {
            style.color = app->theme->text;
        }
        // Na linha de base dos rótulos (notes_label), alinhado com "Revisão" ao lado.
        f32 base = 13.0f;
        app_text_fit(app, text, &style, 0.0f, base);
        app_icon(app, app->icons[*open ? APP_ICON_CHEVRON_DOWN : APP_ICON_CHEVRON_RIGHT], 10.0f,
                 style.color, app_measure(&style, text) + 14.0f,
                 base - app_cap(app, &style) * 0.5f);
    }
    return *open;
}

// As três partes do painel. Revisão: o estado e "Marcar como revisada".
static void notes_panel_review(App *app, const Notes_Styles *st, f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Notes *n = &app->notes;
    const Db_NoteSummary *s = &n->note.summary;
    Arena *arena = app->frame_arena;
    notes_label(app, st, S8("Revisão"));
    if (notes_reviewed_today_current(app, s)) {
        // Revisada hoje: o estado em verde e o botão que desmarca (uma marcação acidental).
        UI_TextStyle done =
            app_text_style(app->fonts.medium, 13.5f, app_done_colors(theme).seal_text);
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(22.0f)})
        {
            app_icon(app, app->icons[APP_ICON_CIRCLE_CHECK], 13.0f, done.color, 6.5f, 11.0f);
            app_text_fit(app, S8("Revisada hoje"), &done, 20.0f,
                         app_baseline_center(app, 0.0f, 22.0f, &done));
        }
        if (s->review_count > 1) {
            notes_panel_text(app, &st->panel,
                             str8_fmt(arena, "%u revisões ao todo", s->review_count));
            notes_panel_review_history(app, st);
        }
        app_space_y(app, 12.0f);
        Str8 undo = S8("Desmarcar a revisão de hoje");
        f32 undo_width = MIN(width, 16.0f + 11.0f + APP_BUTTON_ICON_GAP +
                                        app_measure(&app->text.button_small, undo) + 18.0f);
        App_Button button = {
            .kind = APP_BUTTON_SECONDARY,
            .icon = app->icons[APP_ICON_UNDO],
            .icon_size = 11.0f,
            .label = undo,
            .text = &app->text.button_small,
            .box = {.width = ui_fixed(undo_width),
                    .height = ui_fixed(36.0f),
                    .radius = ui_corners_all(APP_BUTTON_RADIUS)},
        };
        if (app_button(app, ui_id(ui, S8("desmarcar")), &button).clicked) {
            notes_unmark_today(app);
        }
        return;
    }
    App_DateTime last = {0};
    if (s->review_count == 0 || !app_datetime_parse_iso(s->last_review_at, &last)) {
        notes_panel_text(app, &st->panel, S8("Ainda não revisada."));
    } else {
        Str8 day = notes_day(app, last);
        Str8 text =
            s->review_count == 1
                ? str8_fmt(arena, "Revisada 1×, em %.*s", (int) day.len, (const char *) day.data)
                : str8_fmt(arena, "Revisada %u×, a última em %.*s", s->review_count, (int) day.len,
                           (const char *) day.data);
        notes_panel_text(app, &st->panel, text);
        if (s->reviewed_version > 0 && s->reviewed_version < s->version) {
            UI_TextStyle note = st->panel;
            note.color = theme->note;
            notes_panel_text(app, &note,
                             str8_fmt(arena, "A nota mudou depois: a revisão foi da versão %d.",
                                      s->reviewed_version));
        }
        notes_panel_review_history(app, st);
    }
    app_space_y(app, 12.0f);
    // O verde profundo das referências, na largura do rótulo. A nota que mudou depois da revisão
    // diz que é a versão nova que se marca.
    Str8 review = s->review_count > 0 && s->reviewed_version < s->version
                      ? str8_fmt(arena, "Marcar a v%d como revisada", s->version)
                      : S8("Marcar como revisada");
    f32 review_width = MIN(width, 16.0f + 11.0f + APP_BUTTON_ICON_GAP +
                                      app_measure(&app->text.button_small, review) + 18.0f);
    App_Button button = {
        .kind = APP_BUTTON_PRIMARY,
        .icon = app->icons[APP_ICON_CHECK],
        .icon_size = 11.0f,
        .label = review,
        .text = &app->text.button_small,
        .box =
            {
                .width = ui_fixed(review_width),
                .height = ui_fixed(36.0f),
                .radius = ui_corners_all(APP_BUTTON_RADIUS),
            },
    };
    app_anchor_node(app, APP_ANCHOR_NOTE_REVIEWED, ui_id(ui, S8("revisada")));
    if (app_button(app, ui_id(ui, S8("revisada")), &button).clicked) {
        notes_mark_reviewed(app);
    }
}

// As últimas revisões (versão lida e dia), da mais nova para a mais antiga; a primeira já é a
// "última em" do texto acima, então só aparecem com duas ou mais.
#define NOTES_REVIEWS_SHOWN 4u

static void notes_panel_review_history(App *app, const Notes_Styles *st)
{
    const Db_Note *note = &app->notes.note;
    if (note->review_count < 2) {
        return;
    }
    u32 shown = MIN(note->review_count, NOTES_REVIEWS_SHOWN);
    for (u32 i = 0; i < shown; i++) {
        App_DateTime at = {0};
        if (!app_datetime_parse_iso(note->reviews[i].at, &at)) {
            continue;
        }
        Str8 day = notes_day(app, at);
        notes_panel_text(app, &st->meta,
                         str8_fmt(app->frame_arena, "v%d, %.*s", note->reviews[i].version,
                                  (int) day.len, (const char *) day.data));
    }
    if (note->review_count > shown) {
        notes_panel_text(app, &st->meta,
                         str8_fmt(app->frame_arena, "e mais %u antes", note->review_count - shown));
    }
}

// No edital: os itens da nota (abrem o tópico no Edital), sob os pais deles, ditos uma vez por
// sequência ("Aritmética" se repetia em cada um).
static void notes_panel_edital(App *app, const Notes_Styles *st, f32 width, bool fold)
{
    App_Notes *n = &app->notes;
    if (!notes_part_head(app, st, S8("No edital"), n->note.item_count, fold, &n->side_open[0])) {
        return;
    }
    Str8 shown = {0};
    for (u32 i = 0; i < n->note.item_count; i++) {
        const Db_NoteItem *item = &n->note.items[i];
        Str8 parents = item->name.len > 0 ? notes_item_parents(item) : (Str8) {0};
        if (parents.len > 0 && (i == 0 || !str8_equal(parents, shown))) {
            if (i > 0) {
                app_space_y(app, 6.0f);
            }
            notes_panel_text(app, &st->meta, parents);
            shown = parents;
        }
        notes_panel_item(app, st, item, i, width);
    }
}

// Versões: todas, da mais nova (a atual) para a mais antiga, com a data, o autor e a nota do lote
// (o porquê da mudança). Passando de NOTES_VERSIONS_SHOWN, as mais antigas viram uma contagem.
#define NOTES_VERSIONS_SHOWN 6u

static void notes_panel_versions(App *app, const Notes_Styles *st, f32 width, bool fold)
{
    UI_State *ui = app->ui;
    App_Notes *n = &app->notes;
    const Db_Note *note = &n->note;
    Arena *arena = app->frame_arena;
    if (!notes_part_head(app, st, S8("Versões"), note->version_count, fold, &n->side_open[1])) {
        return;
    }
    u32 shown = MIN(note->version_count, NOTES_VERSIONS_SHOWN);
    for (u32 i = 0; i < shown; i++) {
        const Db_NoteVersion *v = &note->versions[i];
        App_DateTime changed = {0};
        Str8 line = S8("data inválida");
        if (app_datetime_parse_iso(v->changed_at, &changed)) {
            Str8 day = notes_day(app, changed);
            Str8 by = notes_by(v->author);
            line =
                str8_fmt(arena, "%.*s às %02d:%02d, %.*s", (int) day.len, (const char *) day.data,
                         changed.hour, changed.minute, (int) by.len, (const char *) by.data);
        }
        // A versão, e ao lado a data com o autor e, embaixo, o porquê da mudança inteiro (numa
        // linha de 40 dp, ele era cortado).
        if (i > 0) {
            app_space_y(app, 8.0f);
        }
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .direction = UI_DIRECTION_ROW})
        {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(28.0f)})
            {
                ui_text(ui, str8_fmt(arena, "v%d", v->version), &st->version);
            }
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(MAX(1.0f, width - 28.0f)),
                                 .direction = UI_DIRECTION_COLUMN})
            {
                notes_panel_text(app, &st->meta, line);
                if (v->batch_note.len > 0) {
                    notes_panel_text(app, &st->meta, v->batch_note);
                }
            }
        }
    }
    if (note->version_count > shown) {
        notes_panel_text(app, &st->meta,
                         str8_fmt(arena, "e mais %u versões antigas", note->version_count - shown));
    }
}

// O painel numa coluna (na margem direita, ou ao lado do sumário na coluna estreita): Revisão, No
// edital e Versões, separados por réguas; no estreito (`fold`), as duas últimas recolhíveis.
static void notes_panel(App *app, const Notes_Styles *st, f32 width, bool fold)
{
    UI_Style column = {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN};
    UI_NODE(app->ui, 0, 0, &column)
    {
        app_anchor_fill(app, APP_ANCHOR_NOTE_PANEL, 0.0f);
        notes_panel_review(app, st, width);
        f32 space = fold ? 10.0f : 18.0f;
        if (app->notes.note.item_count > 0) {
            notes_panel_rule(app, space);
            notes_panel_edital(app, st, width, fold);
        }
        notes_panel_rule(app, space);
        notes_panel_versions(app, st, width, fold);
    }
}

// Uma divisória vertical que estica na altura da linha (entre as colunas da coluna estreita).
static void notes_vertical_rule(App *app)
{
    UI_Style rule = {
        .width = ui_fixed(1.0f),
        .height = ui_grow(1.0f),
        .background = app->theme->divider,
    };
    UI_NODE(app->ui, 0, 0, &rule) {}
}

// O painel em linha (coluna estreita sem sumário): a Revisão à esquerda e, à direita da divisória
// vertical, "No edital" e "Versões" (recolhíveis) um sob o outro, para não sobrar um buraco à
// esquerda; quando uma metade ficaria abaixo de NOTES_PART_MIN (o botão da revisão com o rótulo
// inteiro), tudo numa coluna (três colunas de 149 dp, e depois colunas vazias com um rótulo cada).
#define NOTES_PART_MIN 220.0f

static void notes_panel_row(App *app, const Notes_Styles *st, f32 width)
{
    constexpr f32 GAP = 28.0f;
    f32 part = (width - 2.0f * GAP - 1.0f) * 0.5f;
    if (part < NOTES_PART_MIN) {
        notes_panel(app, st, width, true);
        return;
    }
    UI_Style row = {.width = ui_fixed(width), .direction = UI_DIRECTION_ROW, .gap = GAP};
    UI_NODE(app->ui, 0, 0, &row)
    {
        UI_Style column = {.width = ui_fixed(part), .direction = UI_DIRECTION_COLUMN};
        UI_NODE(app->ui, 0, 0, &column) { notes_panel_review(app, st, part); }
        notes_vertical_rule(app);
        UI_NODE(app->ui, 0, 0, &column)
        {
            if (app->notes.note.item_count > 0) {
                notes_panel_edital(app, st, part, true);
                app_space_y(app, 6.0f);
            }
            notes_panel_versions(app, st, part, true);
        }
    }
}

// O caminho "a › b › c" em `style` a partir de x, na linha de base dada, até `right`, com
// chevron-right 8 no lugar de " › " (vão de 18); a última parte em `last`.
static void notes_path_parts(App *app, Str8 path, const UI_TextStyle *style,
                             const UI_TextStyle *last, f32 x, f32 baseline, f32 right)
{
    Str8 separator = S8(" › ");
    Str8 rest = path;
    while (rest.len > 0 && x < right) {
        u64 cut = str8_find(rest, separator, 0);
        bool final = cut >= rest.len;
        const UI_TextStyle *s = final ? last : style;
        Str8 part = str8_prefix(rest, cut);
        app_text_box(app, part, s, x, baseline, right - x, UI_ALIGN_START);
        x += app_measure(s, part);
        if (final) {
            break;
        }
        rest = str8_skip(rest, cut + separator.len);
        app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 8.0f, app->theme->text_muted, x + 9.0f,
                 baseline - app_cap(app, style) * 0.5f);
        x += 18.0f;
    }
}

// O caminho no edital acima do título (o último nível em `text`): numa linha, se cabe; senão, os
// ancestrais na primeira (cortados com "…" se preciso) e o último nível inteiro embaixo, em até
// duas linhas (numa linha só, um ancestral longo escondia o tópico da nota).
static void notes_reading_path(App *app, const Notes_Styles *st, Str8 path, f32 width)
{
    UI_TextStyle last = st->path;
    last.color = app->theme->text;
    Str8 separator = S8(" › ");
    u64 split = path.len;
    f32 full = 0.0f;
    for (u64 at = 0; at < path.len;) {
        u64 cut = str8_find(path, separator, at);
        full += app_measure(cut >= path.len ? &last : &st->path, str8_substr(path, at, cut)) +
                (cut < path.len ? 18.0f : 0.0f);
        split = cut < path.len ? cut : split;
        at = cut < path.len ? cut + separator.len : path.len;
    }
    bool two = full > width && split < path.len;
    Str8 tail = two ? str8_skip(path, split + separator.len) : (Str8) {0};
    u32 lines = two ? app_wrap_count(&last, tail, width, 2u) : 0u; // as do último nível
    UI_NODE(app->ui, 0, 0,
            &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(22.0f + 20.0f * (f32) lines)})
    {
        if (!two) {
            notes_path_parts(app, path, &st->path, &last, 0.0f, 16.0f, width);
        } else {
            notes_path_parts(app, str8_prefix(path, split), &st->path, &st->path, 0.0f, 16.0f,
                             width);
            app_text_lines(app, &last, 20.0f, tail, lines, 0.0f, 36.0f, width);
        }
    }
}

// O cabeçalho da nota, na medida do texto: o caminho no edital, o título, a linha fina, a linha dos
// fatos (o tipo, o tempo de leitura, a data e o autor) e a estrela; depois, a régua (no estreito,
// mais perto: o sumário e o painel vêm embaixo).
static void notes_reading_header(App *app, const Notes_Styles *st, f32 width, bool narrow)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Notes *n = &app->notes;
    const Db_NoteSummary *s = &n->note.summary;
    Arena *arena = app->frame_arena;
    UI_Id star = ui_id(ui, S8("favorita"));
    app_anchor_node(app, APP_ANCHOR_NOTE_STAR, star);
    i32 materia = app_materia_of(app, s->materia);
    Str8 path = materia >= 0 ? app->materias[materia].item->name : (Str8) {0};
    if (!str8_equal(s->topic, s->materia) && s->topic_label.len > 0) {
        path = str8_fmt(arena, "%.*s › %.*s", (int) path.len, (const char *) path.data,
                        (int) s->topic_label.len, (const char *) s->topic_label.data);
    }
    notes_reading_path(app, st, path, width);
    app_space_y(app, 4.0f);
    // O título com a estrela à direita, na altura da primeira linha.
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width - NOTES_CONTROL - 16.0f)})
        {
            ui_text(ui, s->title, &st->title);
        }
        notes_star(app, star, width - NOTES_CONTROL, 8.0f, s->favorite_at.len > 0, true, true);
    }
    if (n->subtitle.len > 0) {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)})
        {
            ui_text(ui, n->subtitle, &st->subtitle);
        }
    }
    app_space_y(app, 12.0f);
    // Os fatos numa linha de texto que quebra (eram quatro selos, o tipo em verde, que é só do
    // feito; a versão fica no painel).
    Str8List facts = {0};
    str8_list_push(arena, &facts, notes_type_name(app, s->type));
    Str8 minutes = app_format_minutes(arena, notes_minutes(n->note_words));
    str8_list_push(
        arena, &facts,
        str8_fmt(arena, "~%.*s de leitura", (int) minutes.len, (const char *) minutes.data));
    App_DateTime changed = {0};
    if (app_datetime_parse_iso(s->changed_at, &changed)) {
        bool today = notes_is_today(app, changed);
        Str8 day = today ? S8("hoje") : notes_day(app, changed);
        Str8 by = notes_by(s->author);
        str8_list_push(arena, &facts,
                       str8_fmt(arena, "Atualizada %s%.*s às %02d:%02d %.*s", today ? "" : "em ",
                                (int) day.len, (const char *) day.data, changed.hour,
                                changed.minute, (int) by.len, (const char *) by.data));
    }
    UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width)})
    {
        ui_text(ui, str8_list_join(arena, &facts, S8(" · ")), &st->facts);
    }
    if (ui_signal(ui, star).clicked) {
        notes_set_favorite(app, s->key, s->favorite_at.len == 0);
    }
    app_space_y(app, narrow ? 16.0f : 20.0f);
    app_rule(app, theme->divider);
    app_space_y(app, narrow ? 24.0f : 36.0f);
}

// A medida do texto da leitura (aproveitar a largura): o espaço entre o sumário e o painel, com
// NOTES_GUTTER de cada lado, de 760 a NOTES_MEASURE_MAX dp; sem as margens (coluna estreita), a
// coluna inteira até o máximo.
static f32 notes_measure(f32 column, f32 rail)
{
    f32 room = rail > 0.0f ? column - 2.0f * (rail + NOTES_GUTTER) : column;
    return MIN(column, f32_clamp(room, APP_NOTE_MEASURE, NOTES_MEASURE_MAX));
}

static void notes_reading(App *app)
{
    UI_State *ui = app->ui;
    App_Notes *n = &app->notes;
    bool compact = app->layout.compact;
    App_Screen back = app->state.from_crono ? APP_SCREEN_CRONOGRAMA : APP_SCREEN_NOTAS;
    if (app_back_link(app, ui_id(ui, S8("voltar")), APP_SCREENS[back].title)) {
        app_go_back(app, false, false);
    }
    f32 gap = compact ? 10.0f : 20.0f;
    app_space_y(app, gap);
    if (n->note_error.len > 0 || n->open != app->state.note || n->doc == nullptr) {
        // A nota que saiu do banco não volta com outra tentativa (o caminho é o voltar); a leitura
        // que falhou, sim (as duas eram a mesma frase, sem saída).
        bool gone =
            n->note_error.len == 0 || str8_equal(n->note_error, S8("A nota não foi encontrada."));
        if (gone) {
            (void) app_empty_block(app, S8("Esta nota não existe mais"),
                                   S8("Ela foi removida ou trocada por outra. Volte às notas."),
                                   (App_Icon) {0}, (Str8) {0});
        } else if (app_empty_block(app, S8("Não foi possível abrir a nota"),
                                   app_failure_reason(app->frame_arena, n->note_error, true),
                                   app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                       .clicked) {
            app_screen_invalidate(app); // relê a nota no passo de dados seguinte
        }
        return;
    }
    Notes_Styles st = notes_styles(app);
    f32 column = app->layout.column;
    // Sumário e painel com a mesma largura: o texto fica centrado na coluna, e as margens (vazias
    // abaixo do texto) são só delas.
    f32 rail = column >= NOTES_WIDE ? 280.0f : (column >= NOTES_MEDIUM ? 240.0f : 0.0f);
    f32 toc = rail;
    f32 panel = rail;
    f32 measure = notes_measure(column, rail);
    App_Doc *doc = n->doc;
    if (!doc->composed) {
        app_request_frame(app); // o sumário precisa dos títulos, que saem da composição
    }
    UI_Id doc_id = ui_id(ui, S8("documento"));
    UI_Id toc_id = ui_id(ui, S8("sumario"));
    UI_Id panel_id = ui_id(ui, S8("painel"));
    UI_Id row_id = ui_id(ui, S8("leitura"));
    // As colunas do lado rolam com o texto até ficarem a 32 dp do topo da janela, e param ali (sem
    // passar do fim da leitura). A rolagem é a deste quadro (UI_Scroll.now): nada treme.
    f32 sticky = 0.0f;
    if (toc > 0.0f) {
        f32 row_top = (compact ? 12.0f : 24.0f) + 32.0f + gap; // o topo da linha no conteúdo
        UI_Scroll scroll = ui_scroll(ui, app->content_id);
        sticky = MAX(0.0f, roundf(scroll.now) / app->scale - (row_top - NOTES_STICKY_TOP));
        Rect row = ui_rect(ui, row_id);
        f32 side = MAX(rect_height(ui_rect(ui, toc_id)), rect_height(ui_rect(ui, panel_id)));
        if (!rect_is_empty(row)) {
            sticky = MIN(sticky, MAX(0.0f, (rect_height(row) - side) / app->scale));
        }
    }
    UI_Style row = {.width = ui_fixed(column), .align_x = UI_ALIGN_CENTER};
    app_anchor_node(app, APP_ANCHOR_NOTE_READING, row_id);
    UI_NODE(ui, row_id, 0, &row)
    {
        if (toc > 0.0f) {
            UI_Style side = {
                .width = ui_fixed(toc),
                .direction = UI_DIRECTION_COLUMN,
                .translate = {0.0f, sticky},
            };
            UI_NODE(ui, toc_id, 0, &side) { notes_toc(app, &st, doc, doc_id, toc, false); }
            ui_spacer(ui);
        }
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_fixed(measure), .direction = UI_DIRECTION_COLUMN})
        {
            notes_reading_header(app, &st, measure, toc == 0.0f);
            if (toc == 0.0f) {
                // Coluna estreita: o sumário à esquerda e o painel à direita, com a divisória
                // vertical entre eles; sem sumário, as partes do painel lado a lado. Abaixo de
                // 560 dp, um sob o outro.
                bool has_toc = notes_toc_count(doc) > 0;
                bool beside = measure >= 560.0f;
                constexpr f32 GAP = 32.0f;
                if (!beside) {
                    UI_Style top = {
                        .width = ui_fixed(measure), .direction = UI_DIRECTION_COLUMN, .gap = 24.0f};
                    UI_NODE(ui, 0, 0, &top)
                    {
                        if (has_toc) {
                            UI_NODE(ui, toc_id, 0,
                                    &(UI_Style) {.width = ui_fixed(measure),
                                                 .direction = UI_DIRECTION_COLUMN})
                            {
                                notes_toc(app, &st, doc, doc_id, measure, true);
                            }
                        }
                        notes_panel(app, &st, measure, true);
                    }
                } else if (!has_toc) {
                    notes_panel_row(app, &st, measure);
                } else {
                    f32 part = (measure - 2.0f * GAP - 1.0f) * 0.5f;
                    UI_Style top = {
                        .width = ui_fixed(measure), .direction = UI_DIRECTION_ROW, .gap = GAP};
                    UI_NODE(ui, 0, 0, &top)
                    {
                        UI_NODE(
                            ui, toc_id, 0,
                            &(UI_Style) {.width = ui_fixed(part), .direction = UI_DIRECTION_COLUMN})
                        {
                            notes_toc(app, &st, doc, doc_id, part, true);
                        }
                        notes_vertical_rule(app);
                        notes_panel(app, &st, part, true);
                    }
                }
                app_space_y(app, 24.0f);
                app_rule(app, app->theme->divider);
                app_space_y(app, 24.0f);
            }
            (void) app_doc_view(app, doc, doc_id, measure, app->content_id);
        }
        if (panel > 0.0f) {
            ui_spacer(ui);
            UI_Style side = {
                .width = ui_fixed(panel),
                .direction = UI_DIRECTION_COLUMN,
                .translate = {0.0f, sticky},
            };
            UI_NODE(ui, panel_id, 0, &side) { notes_panel(app, &st, panel, false); }
        }
    }
}
