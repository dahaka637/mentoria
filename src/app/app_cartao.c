// app_cartao.c — o cartão de matéria das listas do Edital, de Notas e de Materiais
// (docs/design-visual.md, "Cartão de matéria"): sem borda, só um fundo um tico acima da página. O
// cabeçalho, clicável (abre e fecha no lugar), leva o ladrilho com o ícone na cor da matéria, o
// nome, a linha de fatos, a barra, o número à direita e a seta; com a matéria aberta, ele fica um
// degrau mais claro e o corpo se revela de cima para baixo (a altura, a opacidade e um deslize
// curto), recolhendo mais rápido. Aqui também o ritmo de todo acordeão do app e o bloco de
// progresso à direita do cabeçalho das páginas dessas listas.

// Abrir: médio (longo acima de 480 dp); recolher: curto (médio acima de 480 dp). O ritmo de todo
// acordeão do app (cartões, assuntos do Edital, grupos de Materiais e de Notas, blocos do
// Cronograma).
static UI_Motion app_reveal_motion(bool open, f32 height)
{
    bool tall = height > APP_TALL_GROUP;
    if (open) {
        return ui_motion(tall ? UI_DURATION_LONG : UI_DURATION_MEDIUM);
    }
    return ui_motion(tall ? UI_DURATION_MEDIUM : UI_DURATION_SHORT);
}

// Rola a página o mínimo para que o que abre sob `id` (`body` dp) caiba na janela, sem levar `id`
// acima do topo, no ritmo da abertura (a rolagem acompanha o corpo que se revela).
static void app_scroll_reveal(App *app, UI_Id id, f32 body)
{
    if (app->content_id == 0) {
        return;
    }
    Rect rect = ui_rect(app->ui, id);
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    if (rect_is_empty(rect) || rect_is_empty(scroll.view)) {
        return;
    }
    f32 top = rect.y0 - scroll.view.y0 + scroll.offset; // no conteúdo, em px
    f32 bottom = rect.y1 - scroll.view.y0 + scroll.offset + body * app->scale;
    f32 view = rect_height(scroll.view);
    if (bottom > scroll.target + view) {
        ui_scroll_to(app->ui, app->content_id, MIN(top, bottom - view),
                     app_reveal_motion(true, body));
    }
}

// ---- O cartão -----------------------------------------------------------------------------------

// Geometria do cabeçalho de um cartão de largura `width` (dp), com o número à direita numa coluna
// de `value_width` dp (a mesma em todos os cartões da lista: as barras ficam alinhadas).
typedef struct App_CardGeometry {
    f32 height;
    f32 tile;
    f32 name_x;
    f32 chevron_x;   // centro da seta
    f32 value_right; // borda direita do número
    f32 bar_x;
    f32 bar_width;  // 0 = sem barra
    f32 seal_right; // borda direita do selo "Concluído" (a coluna de app_card_reserve_seal)
} App_CardGeometry;

static App_CardGeometry app_card_geometry(f32 width, bool compact, f32 value_width)
{
    App_CardGeometry g = {
        .height = compact ? 64.0f : 78.0f,
        .tile = compact ? 42.0f : 50.0f,
    };
    g.name_x = 16.0f + g.tile + (compact ? 14.0f : 18.0f);
    g.chevron_x = width - (compact ? 24.0f : 32.0f);
    g.value_right = g.chevron_x - (compact ? 28.0f : 36.0f);
    f32 room = value_width + (compact ? 20.0f : 24.0f);
    f32 base = compact ? 460.0f : 564.0f; // o ladrilho, o nome e a meta, antes da barra
    g.bar_width = floorf(MIN(width * 0.18f, width - base - room));
    if (g.bar_width < 80.0f) {
        g.bar_width = 0.0f;
    }
    g.bar_x = g.value_right - room - g.bar_width;
    g.seal_right = g.value_right;
    return g;
}

// Abre na lista a coluna do selo "Concluído", entre o número e a seta, na fração `fraction` (0 a 1,
// animada por quem chama): a barra e o número de todos os cartões vão para a esquerda juntos e
// ficam alinhados, tenha o cartão o selo ou não.
static void app_card_reserve_seal(const App *app, App_CardGeometry *g, f32 fraction)
{
    f32 shift =
        (app_seal_width(app, S8("Concluído")) + (app->layout.compact ? 14.0f : 18.0f)) * fraction;
    g->value_right -= shift;
    g->bar_x -= shift;
}

// O fundo do cartão de largura `width`, aberto na fração `opened`: vidro (o fundo fosco da janela
// atrás) com, no escuro, `overlay` a 1,6%; no claro, o branco dos cartões a 55%, firme na aberta.
static UI_Style app_card_style(const App *app, f32 width, f32 opened)
{
    const App_Theme *theme = app->theme;
    return (UI_Style) {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .background = theme->dark ? app_alpha(theme->overlay, 0.016f)
                                  : app_alpha(theme->card, 0.55f + 0.45f * opened),
        .radius = ui_corners_all(APP_CARD_RADIUS),
        .backdrop = true,
    };
}

// O que o cabeçalho mostra.
typedef struct App_CardHead {
    UI_Id id;       // o cabeçalho (clicável)
    bool focusable; // a parada do Tab da lista
    App_Icon icon;
    Color tint; // a cor da matéria
    Str8 name;
    Str8 meta;
    f32 fraction; // a barra
    f32 *seen;    // a fração vista da última vez (só anima o que mudou); nullptr = nenhuma
    Str8 value;   // à direita da barra ("16%", "1 de 2 revisadas (50%)")
    UI_TextStyle value_style;
    Str8 note; // embaixo do valor, em texto secundário (a nota média das discursivas); vazia = nada
    bool open;
    App_HeaderToggle *toggle; // ao lado do nome, com a matéria aberta (o lápis do Edital)
    // O estado concluído (0 a 1, animado): o selo "Concluído" antes da seta, na coluna que a lista
    // abriu (app_card_reserve_seal; a matéria do Edital com todos os tópicos).
    f32 done;
} App_CardHead;

// O cabeçalho do cartão, de largura `width`. Devolve o sinal.
static UI_Signal app_card_head(App *app, const App_CardHead *h, const App_CardGeometry *g,
                               f32 width)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    bool compact = app->layout.compact;
    UI_Signal signal = ui_signal(ui, h->id);
    // O nome inteiro, em até três linhas: o cabeçalho cresce com ele, e o ladrilho, a barra, o
    // número e a seta ficam no meio da altura. A borda direita do nome é a da barra (ou a do
    // número), como antes.
    f32 value_w = app_measure(&h->value_style, h->value);
    if (h->note.len > 0) {
        UI_TextStyle note = text->block_meta;
        value_w = MAX(value_w, app_measure(&note, h->note));
    }
    f32 limit = g->bar_width > 0.0f ? g->bar_x - 32.0f : g->value_right - value_w - 32.0f;
    f32 toggle_room = h->open && h->toggle != nullptr ? 48.0f : 0.0f;
    f32 name_room = limit - g->name_x - toggle_room;
    u32 lines = app_wrap_count(&text->block_title, h->name, name_room, 3u);
    f32 line = compact ? 22.0f : 26.0f;
    f32 extra = line * (f32) (lines - 1u);
    f32 height = g->height + extra;
    f32 mid = height * 0.5f;
    f32 shown = h->seen != nullptr ? ui_anim_f32_from(ui, h->id, APP_PROP_MATERIA_BAR, *h->seen,
                                                      h->fraction, ui_motion(UI_DURATION_LONG))
                                   : app_bar_value(app, h->id, h->fraction);
    if (h->seen != nullptr) {
        *h->seen = h->fraction;
    }
    f32 lifted =
        ui_anim_f32(ui, h->id, APP_PROP_ALPHA, h->open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    UI_Style head = {
        .width = ui_fixed(width),
        .height = ui_fixed(height),
        .background = app_row_veil(app, h->id, signal),
        .radius = ui_corners_all(APP_CARD_RADIUS),
        .focus_ring = {.inside = true, .inset = {3.0f, 3.0f, 3.0f, 3.0f}, .radius = 10.0f},
    };
    UI_NODE(ui, h->id, UI_NODE_CLICKABLE | (h->focusable ? UI_NODE_FOCUSABLE : 0u), &head)
    {
        // Um botão que abre e fecha o cartão: o nome da matéria, e o andamento como descrição.
        ui_semantic(ui, &(UI_Semantic) {
                            .role = UI_ROLE_BUTTON,
                            .name = h->name,
                            .value = h->value,
                            .description = h->meta,
                            .states = h->open ? (u16) UI_SEM_EXPANDED : (u16) UI_SEM_COLLAPSED,
                        });
        if (lifted > 0.0f) { // aberto: o cabeçalho um degrau mais claro
            app_rect(app, 0.0f, 0.0f, width, height,
                     app_alpha(theme->overlay, (theme->dark ? 0.03f : 0.035f) * lifted),
                     APP_CARD_RADIUS);
        }
        app_icon_tile(app, h->icon, 16.0f, mid - g->tile * 0.5f, g->tile, compact ? 18.0f : 21.0f,
                      h->tint);
        Color chevron = ui_anim_color(ui, h->id, APP_PROP_ICON,
                                      signal.hovered || h->open ? theme->text : theme->text_muted,
                                      app_hover_motion(signal.hovered));
        app_icon(app, app->icons[h->open ? APP_ICON_CHEVRON_UP : APP_ICON_CHEVRON_DOWN], 13.0f,
                 chevron, g->chevron_x, mid);
        if (h->done > 0.0f) {
            App_DoneColors done = app_done_colors(theme);
            (void) app_seal(app, S8("Concluído"), APP_ICON_CHECK,
                            app_alpha(done.seal_text, h->done), app_alpha(theme->accent, h->done),
                            g->seal_right, mid);
        }
        // Com a nota, o valor sobe 10 dp e ela fica embaixo: a barra no centro do par.
        f32 value_mid = h->note.len > 0 ? mid - 10.0f : mid;
        app_text_box(app, h->value, &h->value_style, 0.0f,
                     app_baseline_center(app, value_mid - 10.0f, 20.0f, &h->value_style),
                     g->value_right, UI_ALIGN_END);
        if (h->note.len > 0) {
            UI_TextStyle note = text->block_meta;
            note.color = theme->text_muted;
            app_text_box(app, h->note, &note, 0.0f, app_baseline_center(app, mid, 20.0f, &note),
                         g->value_right, UI_ALIGN_END);
        }
        if (g->bar_width > 0.0f) {
            app_bar(app, g->bar_x, mid - 4.0f, g->bar_width, 8.0f, shown);
        }
        // O nome e a linha de fatos, centrados juntos na altura.
        f32 title_y = mid - (compact ? 3.0f : 4.0f) - extra * 0.5f;
        if (toggle_room > 0.0f) {
            App_Lines first = app_wrap(&text->block_title, h->name, name_room);
            f32 name_w =
                MIN(app_measure(&text->block_title, first.count > 0 ? first.line[0] : h->name),
                    name_room);
            app_header_toggle(app, h->toggle, g->name_x + name_w + 8.0f,
                              title_y - 6.0f - APP_HEADER_TOGGLE_SIZE * 0.5f);
        }
        app_text_lines(app, &text->block_title, line, h->name, lines, g->name_x, title_y,
                       name_room);
        app_text_box(app, h->meta, &text->block_meta, g->name_x,
                     mid + (compact ? 15.0f : 18.0f) + extra * 0.5f, limit - g->name_x,
                     UI_ALIGN_START);
    }
    return signal;
}

// O cabeçalho de um grupo aberto dentro do cartão (o assunto do Edital e de Notas, o grupo de
// Materiais), de `width` × `height` no nó atual, aberto na fração `lifted`: só um tico mais claro
// que o cartão (o grupo não pode parecer encapsulado numa moldura).
static void app_group_lift(App *app, f32 width, f32 height, f32 lifted)
{
    const App_Theme *theme = app->theme;
    if (lifted > 0.0f) {
        app_rect(app, 0.0f, 0.0f, width, height,
                 app_alpha(theme->overlay, (theme->dark ? 0.012f : 0.016f) * lifted), 8.0f);
    }
}

// A revelação do corpo do cartão `id`: a fração da altura e a do conteúdo (opacidade e deslize).
// `full`: a altura aberta estimada (dp), para o ritmo.
typedef struct App_CardReveal {
    f32 reveal;
    f32 content;
} App_CardReveal;

static App_CardReveal app_card_reveal(App *app, UI_Id id, bool open, f32 full)
{
    UI_State *ui = app->ui;
    return (App_CardReveal) {
        .reveal =
            ui_anim_f32(ui, id, APP_PROP_REVEAL, open ? 1.0f : 0.0f, app_reveal_motion(open, full)),
        .content = ui_anim_f32(ui, id, APP_PROP_CONTENT, open ? 1.0f : 0.0f,
                               ui_motion(open ? UI_DURATION_LONG : UI_DURATION_FAST)),
    };
}

// O estilo do corpo do cartão na revelação `r`, com o recuo `left` e `right` (dp): a altura e a
// opacidade, sem o deslize (a árvore expande, não flutua dentro do cartão).
static UI_Style app_card_body_style(f32 width, f32 left, f32 right, App_CardReveal r)
{
    return (UI_Style) {
        .width = ui_fixed(width),
        .height = ui_reveal(r.reveal),
        .direction = UI_DIRECTION_COLUMN,
        .padding = {.left = left, .right = right, .top = 4.0f, .bottom = 18.0f},
        .fade = 1.0f - r.content,
    };
}

// ---- O progresso do cabeçalho da página ---------------------------------------------------------

// À direita do cabeçalho de uma página de lista (Edital, Notas, Materiais), em `x` com a largura
// `width` e a altura `height` do cabeçalho: a divisória vertical antes, a porcentagem grande, o
// detalhe ao lado ("23 de 164 tópicos concluídos") e a barra embaixo. `seen`: a fração vista da
// última vez (a barra só anima o que mudou).
static void app_header_progress(App *app, UI_Id id, f32 x, f32 width, f32 height, u32 done,
                                u32 total, Str8 detail, f32 *seen)
{
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    bool compact = app->layout.compact;
    f32 fraction = app_fraction(done, total);
    f32 shown = ui_anim_f32_from(app->ui, id, APP_PROP_MATERIA_BAR, *seen, fraction,
                                 ui_motion(UI_DURATION_LONG));
    *seen = fraction;
    app_rect(app, x - 17.0f, 6.0f, 1.0f, height - 12.0f, theme->divider, 0.0f);
    u32 percent = app_percent(done, total);
    UI_TextStyle big = app_percent_style(app, &text->block_percent, percent);
    Str8 number = str8_fmt(app->frame_arena, "%u%%", percent);
    f32 top = compact ? 22.0f : 30.0f;
    app_text_fit(app, number, &big, x, top);
    f32 nx = x + app_measure(&big, number) + 12.0f;
    app_text_box(app, detail, &text->block_detail, nx, top - 2.0f, x + width - nx, UI_ALIGN_START);
    app_bar(app, x, height - 18.0f, width, 8.0f, shown);
}

// ---- O cabeçalho da página de lista -------------------------------------------------------------
// Edital, Materiais, Notas, Questões e Simulados (docs/design-visual.md, "Cabeçalho das páginas de
// lista"), numa caixa da largura da coluna com 64 dp (52 no compacto): à esquerda o ícone da tela
// (o do menu, em `text_muted`, sem ladrilho), o título em serifa e o subtítulo; à direita, da
// direita para a esquerda, o progresso depois de uma divisória (app_header_progress), os controles
// da própria tela (filtros, um botão: `tools` dp, desenhados por ela entre app_list_header_begin e
// app_list_header_end a partir de `tools_x`) e a busca (app_search_field). O espaço do título vai
// do começo até a busca: APP_LIST_TITLE_ROOM ou, se o título e o subtítulo pedem mais, o que eles
// pedem. A busca encolhe até APP_LIST_SEARCH_MIN antes; depois sai o progresso.

static App_IconId app_screen_icon(App_Screen screen); // app_screens.c

static constexpr f32 APP_LIST_SEARCH_MIN = 160.0f;
static constexpr f32 APP_LIST_SEARCH_MAX = 360.0f;
static constexpr f32 APP_LIST_TITLE_ROOM = 420.0f; // do começo do cabeçalho até a busca, no mínimo
static constexpr f32 APP_LIST_GAP = 16.0f;         // entre a busca e os controles, e entre eles

typedef struct App_ListHeader {
    App_Screen screen; // o título e o ícone
    Str8 subtitle;     // vazio = nenhum (o título centrado na altura)
    Str8 note; // uma linha a mais embaixo do subtítulo (o cabeçalho cresce 20 dp); vazia = nada
    // A busca (nullptr = sem): o texto, de até `search_max` caracteres (pontos de código; em
    // UTF-8, até 4 bytes cada), iniciado em `search_arena`.
    App_Search *search;
    Str8 placeholder;
    Arena *search_arena;
    u32 search_max;
    f32 tools; // a largura dos controles da tela à direita da busca (0 = nenhum)
    // O progresso: "done de total" com o `detail` e a barra animada desde `seen`.
    bool progress;
    u32 done;
    u32 total;
    Str8 detail;
    f32 *seen;
    // Saída de app_list_header_begin, no espaço do cabeçalho.
    f32 height;
    f32 title_x; // onde começam o título e o subtítulo
    f32 limit;   // onde eles terminam (o que passa é cortado)
    f32 tools_x; // onde começam os controles da tela
    f32 field_y; // o y de um controle de APP_FIELD_HEIGHT centrado na altura
    UI_TextFieldResult search_result;
} App_ListHeader;

// A largura de um filtro (combobox) no cabeçalho.
static f32 app_list_filter_width(const App *app) { return app->layout.compact ? 180.0f : 230.0f; }

// Abre o cabeçalho (um nó: feche com app_list_header_end) e desenha o que é comum; a tela desenha
// os controles dela entre as duas chamadas, com UI_NODE_ABSOLUTE, em `h->tools_x` e `h->field_y`.
static void app_list_header_begin(App *app, App_ListHeader *h)
{
    UI_State *ui = app->ui;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    f32 note_h = h->note.len > 0 && h->subtitle.len > 0 ? 20.0f : 0.0f;
    f32 height = (compact ? 52.0f : 64.0f) + note_h;
    f32 progress_w = compact ? 200.0f : 330.0f;
    bool search = h->search != nullptr;
    f32 icon = compact ? 24.0f : 30.0f;
    const UI_TextStyle *title = &app->text.page_title;
    Str8 name = app_screen_title(h->screen);
    h->title_x = icon + (compact ? 22.0f : 28.0f);
    f32 text_w = MAX(app_measure(title, name), app_measure(&app->text.page_subtitle, h->subtitle));
    f32 room = MAX(APP_LIST_TITLE_ROOM, h->title_x + text_w + 24.0f);
    f32 tools = h->tools > 0.0f ? h->tools + (search ? APP_LIST_GAP : 0.0f) : 0.0f;
    f32 needed = progress_w + 33.0f + tools + (search ? APP_LIST_SEARCH_MIN : 0.0f);
    bool progress = h->progress && width - needed >= room;
    f32 right = progress ? width - progress_w - 33.0f : width;
    // O progresso que não coube vira a frase dele no fim do subtítulo (sem a faixa de baixo, ele
    // sumia).
    Str8 subtitle = h->subtitle;
    if (h->progress && !progress && h->detail.len > 0 && h->subtitle.len > 0) {
        subtitle = str8_fmt(app->frame_arena, "%.*s · %.*s", (int) h->subtitle.len,
                            (const char *) h->subtitle.data, (int) h->detail.len,
                            (const char *) h->detail.data);
        text_w = MAX(text_w, app_measure(&app->text.page_subtitle, subtitle));
        room = MAX(APP_LIST_TITLE_ROOM, h->title_x + text_w + 24.0f);
    }
    // Quando o título e o subtítulo não cabem inteiros ao lado da busca e dos controles, eles ficam
    // em cima, com a largura toda, e a busca e os controles descem para uma faixa de 40 dp, 12 dp
    // abaixo; o subtítulo quebra em até duas linhas (no estreito, o subtítulo e a dica da busca
    // eram cortados). Com o progresso à direita, ele sempre cabe: sem faixa.
    bool band = (search || h->tools > 0.0f) &&
                right - tools - (search ? APP_LIST_SEARCH_MIN : 0.0f) - 24.0f < h->title_x + text_w;
    u32 subtitle_lines = 1;
    if (band) {
        subtitle_lines = app_wrap_count(&app->text.page_subtitle, subtitle, width - h->title_x, 2u);
    }
    f32 line_h = (f32) (subtitle_lines - 1u) * 20.0f;
    f32 top = height + line_h; // a altura da parte do título
    f32 field =
        search ? (band ? width - tools
                       : MIN(APP_LIST_SEARCH_MAX, MAX(APP_LIST_SEARCH_MIN, right - tools - room)))
               : 0.0f;
    f32 field_x = band ? 0.0f : right - tools - field;
    h->height = band ? top + 12.0f + 40.0f : height;
    h->tools_x = right - h->tools;
    h->limit = band ? width : (search ? field_x : h->tools_x) - 24.0f;
    h->field_y =
        band ? top + 12.0f + (40.0f - APP_FIELD_HEIGHT) * 0.5f : (height - APP_FIELD_HEIGHT) * 0.5f;
    h->search_result = (UI_TextFieldResult) {0};
    ui_node_begin(ui, 0, 0, &(UI_Style) {.width = ui_fixed(width), .height = ui_fixed(h->height)});
    app_anchor_fill(app, APP_ANCHOR_LIST_HEADER, 0.0f); // o tutorial: a busca e o progresso
    app_icon(app, app->icons[app_screen_icon(h->screen)], icon, app->theme->text_muted,
             icon * 0.5f + 4.0f, height * 0.5f);
    f32 text_room = h->limit - h->title_x;
    if (subtitle.len == 0) {
        app_heading_box(app, 1, name, title, h->title_x,
                        app_baseline_center(app, 0.0f, height, title), text_room);
    } else {
        app_heading_box(app, 1, name, title, h->title_x, compact ? 23.0f : 28.0f, text_room);
        app_text_lines(app, &app->text.page_subtitle, 20.0f, subtitle, subtitle_lines, h->title_x,
                       compact ? 43.0f : 52.0f, text_room);
        if (note_h > 0.0f) {
            UI_TextStyle note = app->text.page_subtitle;
            note.color = app->theme->text_muted;
            app_text_box(app, h->note, &note, h->title_x,
                         (compact ? 43.0f : 52.0f) + note_h + line_h, text_room, UI_ALIGN_START);
        }
    }
    if (search) {
        h->search_result =
            app_search_field(app, h->search, ui_id(ui, S8("busca")), h->placeholder,
                             h->search_arena, h->search_max, field_x, h->field_y, field);
    }
    if (progress) {
        app_header_progress(app, ui_id_index(ui, S8("progresso"), h->screen), width - progress_w,
                            progress_w, height, h->done, h->total, h->detail, h->seen);
    }
}

static void app_list_header_end(App *app) { ui_node_end(app->ui); }

// ---- Painel ------------------------------------------------------------------------------------
// Uma seção da página num cartão discreto (a Evolução e Configurações; docs/design-visual.md,
// "Evolução" e "Configurações"): o fundo quase o da página, sem borda, e o cabeçalho com o ícone
// num ladrilho tingido, a divisória vertical, o título e o subtítulo. Medidas em dp.

static constexpr f32 APP_PANEL_PAD_X = 22.0f;   // da borda do cartão ao conteúdo
static constexpr f32 APP_PANEL_PAD_TOP = 18.0f; // idem, em cima
static constexpr f32 APP_PANEL_PAD_BOTTOM = 20.0f;
static constexpr f32 APP_PANEL_HEAD = 48.0f; // o cabeçalho de um cartão
static constexpr f32 APP_PANEL_TILE = 38.0f; // o ladrilho do ícone no cabeçalho

// O tom do vidro do painel: o do cartão de matéria (app_card_style), quase o da página, para a
// seção não parecer encaixotada.
static Color app_panel_glass(const App *app)
{
    const App_Theme *t = app->theme;
    return t->dark ? app_alpha(t->overlay, 0.018f) : app_alpha(t->card, 0.6f);
}

// O mesmo, opaco sobre a página (o que os desenhos usam para "furar" um traço: o miolo dos pontos).
static Color app_panel_surface(const App *app)
{
    const App_Theme *t = app->theme;
    return t->dark ? app_over(t->bg, t->overlay, 0.018f) : app_over(t->bg, t->card, 0.6f);
}

static UI_Style app_panel(const App *app, f32 width)
{
    return (UI_Style) {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .padding = {.left = APP_PANEL_PAD_X,
                    .right = APP_PANEL_PAD_X,
                    .top = APP_PANEL_PAD_TOP,
                    .bottom = APP_PANEL_PAD_BOTTOM},
        .background = app_panel_glass(app),
        .radius = ui_corners_all(APP_CARD_RADIUS),
        .backdrop = true,
    };
}

// A largura do conteúdo de um painel de `width` dp.
static f32 app_panel_inner(f32 width) { return width - 2.0f * APP_PANEL_PAD_X; }

// O cabeçalho de um painel em (0, 0) do nó atual (APP_PANEL_HEAD de altura): o ladrilho com o ícone
// em `tint`, o título (o de bloco, 20; 16 no compacto; `accent`, se houver, continua a mesma frase)
// e o subtítulo (13, secundário), cortados em `limit`. Rodada 18 de layout: sem a divisória
// vertical entre o ladrilho e o título, o título numa cor só e no degrau de seção da escala.
static void app_panel_head_ex(App *app, App_IconId icon, Color tint, Str8 title, Str8 accent,
                              Str8 subtitle, f32 limit, u32 lines);

static void app_panel_head(App *app, App_IconId icon, Color tint, Str8 title, Str8 accent,
                           Str8 subtitle, f32 limit)
{
    app_panel_head_ex(app, icon, tint, title, accent, subtitle, limit, 1u);
}

static constexpr f32 APP_PANEL_SUB_LINE = 17.0f; // a entrelinha do subtítulo que quebra
static constexpr u32 APP_PANEL_SUB_MAX = 3u;

// A altura do cabeçalho com o subtítulo quebrado na largura `limit` (app_panel_head_wrapped).
static f32 app_panel_head_height(App *app, Str8 subtitle, f32 limit)
{
    UI_TextStyle sub = app_text_style(app->fonts.regular, APP_TYPE_META, 0);
    u32 lines = app_wrap_count(&sub, subtitle, limit - APP_PANEL_TILE - 14.0f, APP_PANEL_SUB_MAX);
    return APP_PANEL_HEAD + APP_PANEL_SUB_LINE * (f32) (lines - 1u);
}

// O mesmo de app_panel_head, com o subtítulo inteiro em até três linhas (o nó tem a altura de
// app_panel_head_height): os painéis com um botão no cabeçalho, que na janela estreita cortavam a
// frase.
static void app_panel_head_wrapped(App *app, App_IconId icon, Color tint, Str8 title, Str8 accent,
                                   Str8 subtitle, f32 limit)
{
    app_panel_head_ex(app, icon, tint, title, accent, subtitle, limit, APP_PANEL_SUB_MAX);
}

static void app_panel_head_ex(App *app, App_IconId icon, Color tint, Str8 title, Str8 accent,
                              Str8 subtitle, f32 limit, u32 lines)
{
    const App_Theme *theme = app->theme;
    constexpr f32 TILE = APP_PANEL_TILE;
    bool compact = app->layout.compact;
    app_outline_rect(app, 0.0f, (APP_PANEL_HEAD - TILE) * 0.5f, TILE, TILE,
                     app_alpha(tint, theme->dark ? 0.11f : 0.09f), 0, 11.0f);
    app_icon(app, app->icons[icon], 16.0f, tint, TILE * 0.5f, APP_PANEL_HEAD * 0.5f);
    f32 x = TILE + 14.0f;
    Str8 whole = accent.len > 0 ? str8_fmt(app->frame_arena, "%.*s%.*s", (int) title.len,
                                           (const char *) title.data, (int) accent.len,
                                           (const char *) accent.data)
                                : title;
    app_heading_box(app, 2, whole, &app->text.block_title, x, compact ? 18.0f : 21.0f, limit - x);
    UI_TextStyle sub = app_text_style(app->fonts.regular, APP_TYPE_META, theme->text_muted);
    app_text_lines(app, &sub, APP_PANEL_SUB_LINE, subtitle,
                   app_wrap_count(&sub, subtitle, limit - x, lines), x, compact ? 37.0f : 41.0f,
                   limit - x);
}

// A largura que o título e o subtítulo do cabeçalho pedem (para saber se os números cabem ao lado).
static f32 app_panel_head_width(App *app, Str8 title, Str8 accent, Str8 subtitle)
{
    UI_TextStyle sub = app_text_style(app->fonts.regular, APP_TYPE_META, 0);
    return APP_PANEL_TILE + 14.0f +
           MAX(app_measure(&app->text.block_title, title) +
                   app_measure(&app->text.block_title, accent),
               app_measure(&sub, subtitle));
}
