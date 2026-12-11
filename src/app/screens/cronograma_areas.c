// cronograma_areas.c — o conteúdo de cada seção do bloco aberto (docs/design-visual.md,
// "Cronograma › Bloco aberto"), numa caixa de borda fina à direita da linha do tempo:
//
//   Tópicos do dia       os itens do edital do bloco, cada um abre o tópico no Edital
//   Notas de revisão     as notas ligadas aos tópicos do bloco, com Acessar; a revisada (marcada
//                        na leitura da nota, desde o dia do bloco) tem o visual do estudado
//   Materiais de estudo  a prévia, o título, o apoio, a ação do tipo (Assistir, Ler, Acessar) e a
//                        caixa de Estudado (a mesma escrita da aba Materiais); o estudado tem o
//                        próprio visual
//
// Só os botões abrem (material, nota, bateria, simulado): as linhas não são clicáveis.
//   Questões             as baterias do bloco: os números e o botão da fase (Resolver, Continuar…)
//   Simulado             o cartão da prova (Acessar simulado) e a revisão dela (a correção)
//
// Sem nada ligado, a seção diz "Sem materiais", "Sem questões" ou "Sem simulado" (o app não
// promete: o plano cita o que existe no banco). As medidas de cada caixa estão em
// crono_section_body_height (cronograma_corpo.c).

// ---- Peças -------------------------------------------------------------------------------------

// A caixa de uma seção em (x, y), com a borda fina e o fundo um degrau abaixo do cartão.
static void crono_box(App *app, f32 x, f32 y, f32 width, f32 height)
{
    const App_Theme *theme = app->theme;
    app_outline_rect(app, x, y, width, height, app_alpha(theme->bg, theme->dark ? 0.42f : 0.55f),
                     theme->border, 10.0f);
}

// A divisória entre duas linhas de uma caixa, em y.
static void crono_box_rule(App *app, f32 x, f32 y, f32 width)
{
    app_rect(app, x + 1.0f, y, width - 2.0f, 1.0f, app->theme->border, 0.0f);
}

// Título e apoio de uma linha: o título em `title_base` e o apoio em `meta_base`, de x até limit.
static void crono_item_text(App *app, Str8 title, Str8 meta, f32 x, f32 title_base, f32 meta_base,
                            f32 limit, bool dim)
{
    UI_TextStyle style = app->text.crono_item;
    if (dim) {
        style.color = app->theme->text_muted;
    }
    app_text_box(app, title, &style, x, title_base, limit - x, UI_ALIGN_START);
    if (meta.len > 0) {
        app_text_box(app, meta, &app->text.crono_item_meta, x, meta_base, limit - x,
                     UI_ALIGN_START);
    }
}

// A largura natural de um botão de linha: as folgas, o ícone (se há) e o rótulo.
static f32 crono_row_button_width(App *app, bool has_icon, Str8 label)
{
    return 14.0f + (has_icon ? 11.0f + APP_BUTTON_ICON_GAP : 0.0f) +
           app_measure(&app->text.button_small, label) + 16.0f;
}

// Um botão de linha (secundário, ou outro `kind`) com a borda direita em `right`, centrado em
// `cy`; `icon` APP_ICON_COUNT = sem ícone; no mínimo `min_width` de largura (os botões de uma
// coluna com a mesma largura). Devolve o sinal; a largura sai em `*width`.
static UI_Signal crono_row_button(App *app, UI_Id id, App_ButtonKind kind, App_IconId icon,
                                  Str8 label, f32 right, f32 cy, f32 height, f32 min_width,
                                  f32 *width)
{
    const UI_TextStyle *style = &app->text.button_small;
    bool has_icon = icon != APP_ICON_COUNT;
    f32 w = MAX(min_width, crono_row_button_width(app, has_icon, label));
    App_Button button = {
        .kind = kind,
        .icon = has_icon ? app->icons[icon] : (App_Icon) {0},
        .icon_size = 11.0f,
        .label = label,
        .text =
            kind == APP_BUTTON_SECONDARY || kind == APP_BUTTON_GHOST ? style : &app->text.button,
        .box = app_place(right - w, cy - height * 0.5f, w, height),
        .flags = UI_NODE_ABSOLUTE,
    };
    button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    if (width != nullptr) {
        *width = w;
    }
    return app_button(app, id, &button);
}

// ---- Linhas de trabalho -------------------------------------------------------------------------

// As colunas de uma linha de trabalho dentro da caixa da seção (a bateria, a discursiva, o
// simulado, a revisão dele): o tipo num ladrilho de 44 dp (neutro; verde quando o item está feito),
// o título e o apoio, o estado em texto à direita (200) e a ação (128, o botão na largura da
// coluna), com 16 entre as colunas. Abaixo de 720 dp úteis, o estado encolhe antes do título. O
// simulado e a revisão dele vêm sem o ladrilho: a seção deles não tem título, e o nó da linha do
// tempo, ao lado da caixa, já mostra o ícone e o progresso.
#define CRONO_LINE_GLYPH       44.0f
#define CRONO_LINE_STATE       200.0f
#define CRONO_LINE_ACTION      128.0f
#define CRONO_LINE_GAP         16.0f
#define CRONO_LINE_INSET_LEFT  14.0f // da borda da caixa ao glifo
#define CRONO_LINE_INSET_RIGHT 16.0f // do botão à borda da caixa

// O ladrilho de uma linha de trabalho em (x, y): o glifo do tipo num quadrado de CRONO_LINE_GLYPH,
// verde com o glifo em `done`.
static void crono_tile(App *app, App_IconId glyph, bool done, f32 x, f32 y)
{
    const App_Theme *theme = app->theme;
    f32 tile = CRONO_LINE_GLYPH;
    app_outline_rect(app, x, y, tile, tile,
                     done ? app_alpha(theme->accent, theme->dark ? 0.14f : 0.10f)
                          : app_alpha(theme->overlay, theme->dark ? 0.05f : 0.04f),
                     done ? app_alpha(theme->accent, theme->dark ? 0.32f : 0.28f) : theme->border,
                     APP_BUTTON_RADIUS);
    app_icon(app, app->icons[glyph], 18.0f, done ? theme->accent : theme->text_muted,
             x + tile * 0.5f, y + tile * 0.5f);
}

// Uma linha de trabalho em (x, y) com `width` e `height`: o ladrilho do tipo (verde em `done`;
// nenhum com `APP_ICON_COUNT`, e o texto começa em x), o título e o apoio, o estado (em
// `state_color`; vazio, nada) e o botão `label` (cheio em `primary`). Devolve true no clique do
// botão `id`.
static bool crono_work_line(App *app, UI_Id id, App_IconId glyph, bool done, Str8 title, Str8 meta,
                            Str8 state, Color state_color, Str8 label, bool primary, f32 x, f32 y,
                            f32 width, f32 height)
{
    UI_State *ui = app->ui;
    bool clicked = false;
    UI_Style row = app_place(x, y, width, height);
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &row)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LISTITEM, .name = title});
        f32 cy = height * 0.5f;
        bool tiled = glyph != APP_ICON_COUNT;
        if (tiled) {
            crono_tile(app, glyph, done, 0.0f, cy - CRONO_LINE_GLYPH * 0.5f);
        }
        f32 action_x = width - CRONO_LINE_ACTION;
        if (label.len > 0) {
            clicked = crono_row_button(app, id, primary ? APP_BUTTON_PRIMARY : APP_BUTTON_SECONDARY,
                                       APP_ICON_COUNT, label, width, cy, CRONO_ITEM_BUTTON,
                                       CRONO_LINE_ACTION, nullptr)
                          .clicked;
        }
        f32 tx = tiled ? CRONO_LINE_GLYPH + CRONO_LINE_GAP : 0.0f;
        f32 state_right = action_x - CRONO_LINE_GAP;
        f32 state_w = MIN(CRONO_LINE_STATE, MAX(0.0f, (state_right - tx) * 0.4f));
        if (state.len > 0 && state_w > 0.0f) {
            UI_TextStyle style = app->text.button_small;
            style.color = state_color;
            app_text_box(app, state, &style, state_right - state_w,
                         app_baseline_center(app, 0.0f, height, &style), state_w, UI_ALIGN_END);
        }
        f32 limit = state_right - state_w - CRONO_LINE_GAP;
        if (meta.len > 0) {
            crono_item_text(app, title, meta, tx, cy - 3.0f, cy + 16.0f, limit, false);
        } else {
            crono_item_text(app, title, (Str8) {0}, tx,
                            app_baseline_center(app, 0.0f, height, &app->text.crono_item), 0.0f,
                            limit, false);
        }
    }
    return clicked;
}

// ---- Sem ligação --------------------------------------------------------------------------------

static constexpr char CRONO_PREPARING_MATERIALS[] = "Nenhum material ligado a este bloco.";
static constexpr char CRONO_PREPARING_QUESTIONS[] = "Nenhuma bateria ligada a este bloco.";
static constexpr char CRONO_PREPARING_SIMULADO[] = "Nenhum simulado ligado a este bloco.";
static constexpr char CRONO_PREPARING_DISCURSIVES[] = "Nenhuma discursiva ligada a este bloco.";
static constexpr char CRONO_NO_NOTES[] = "Nenhuma nota destes tópicos ainda.";

// Uma caixa de uma linha: a ampulheta, o título e a explicação (o app não promete nada: o que o
// plano não ligou fica dito como está).
static void crono_preparing(App *app, Str8 title, const char *explanation, f32 x, f32 y, f32 width)
{
    const App_Theme *theme = app->theme;
    crono_box(app, x, y, width, CRONO_EMPTY_ROW);
    f32 cy = y + CRONO_EMPTY_ROW * 0.5f;
    app_icon(app, app->icons[APP_ICON_CIRCLE_INFO], 14.0f, theme->text_muted, x + 24.0f, cy);
    UI_TextStyle strong = app->text.crono_item;
    f32 base = app_baseline_center(app, y, CRONO_EMPTY_ROW, &strong);
    app_text_fit(app, title, &strong, x + 44.0f, base);
    f32 tx = x + 44.0f + app_measure(&strong, title) + 12.0f;
    app_text_box(app, str8_cstr(explanation), &app->text.crono_item_meta, tx, base,
                 x + width - 16.0f - tx, UI_ALIGN_START);
}

// O que o agente ainda vai preparar (de hoje em diante): uma caixa de borda tracejada em cinza, a
// ampulheta e o que falta ("Aguardando a preparação dos materiais de estudo"); o resto do bloco
// fica em cinza também (crono_block_waiting).
static void crono_waiting(Crono_Build *b, u8 kind, f32 x, f32 y, f32 width)
{
    App *app = b->app;
    const App_Theme *theme = app->theme;
    const char *what = kind == CRONO_PREP_MATERIALS   ? "dos materiais de estudo"
                       : kind == CRONO_PREP_QUESTIONS ? "da bateria de questões"
                       : kind == CRONO_PREP_NOTES     ? "das notas de revisão"
                       : kind == CRONO_PREP_SIMULADO  ? "do simulado"
                                                      : "das discursivas";
    app_rect(app, x, y, width, CRONO_EMPTY_ROW,
             app_alpha(theme->overlay, theme->dark ? 0.02f : 0.03f), 10.0f);
    app_dashed_box(app, ui_id_in(0, S8("crono-aguardando")), x, y, width, CRONO_EMPTY_ROW, 10.0f,
                   app_alpha(theme->overlay, theme->dark ? 0.24f : 0.30f));
    f32 cy = y + CRONO_EMPTY_ROW * 0.5f;
    app_icon(app, app->icons[APP_ICON_HOURGLASS], 13.0f, theme->text_faint, x + 24.0f, cy);
    UI_TextStyle label = app->text.crono_item;
    label.color = theme->text_muted;
    f32 base = app_baseline_center(app, y, CRONO_EMPTY_ROW, &label);
    app_text_box(app, str8_fmt(app->frame_arena, "Aguardando a preparação %s", what), &label,
                 x + 44.0f, base, width - 44.0f - 16.0f, UI_ALIGN_START);
}

// O que a seção não tem: aguardando o agente (de hoje em diante, a caixa tracejada) ou, no
// passado, a caixa que diz como ficou ("Sem materiais").
static void crono_missing(Crono_Build *b, u8 kind, Str8 title, const char *explanation, f32 x,
                          f32 y, f32 width)
{
    if ((b->waiting & kind) != 0) {
        crono_waiting(b, kind, x, y, width);
    } else {
        crono_preparing(b->app, title, explanation, x, y, width);
    }
}

// ---- Tópicos do dia ----------------------------------------------------------------------------

// Uma linha por tópico: o marcador na cor da seção, o pai em muted ("Licitação ›") e o nome; com
// hover, o véu e a seta. Clicar abre o tópico no Edital; chave que saiu do edital fica sem link.
static void crono_topics_box(Crono_Build *b, u32 index, const Db_CronoBlock *block, f32 x, f32 y,
                             f32 width, Color color)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const UI_TextStyle *style = &app->text.crono_item;
    u32 rows = crono_listed_topics(app, block);
    crono_box(app, x, y, width, 2.0f * CRONO_LIST_PAD + (f32) rows * CRONO_TOPIC_ROW);
    bool waiting = b->waiting != 0; // aguardando preparação: os tópicos em cinza
    if (waiting) {
        color = theme->text_faint;
    }
    f32 ry = y + CRONO_LIST_PAD;
    for (u32 i = 0; i < block->topic_count; i++) {
        const Db_CronoTopic *topic = &block->topics[i];
        if (!crono_topic_listed(app, topic)) {
            continue;
        }
        bool linked = crono_topic_linked(app, topic);
        UI_Id id = ui_id_index(ui, S8("edital"), i);
        UI_Signal signal = linked ? ui_signal(ui, id) : (UI_Signal) {0};
        Str8 name = topic->name.len > 0 ? topic->name : crono_key_tail(topic->key);
        Str8 context = topic->name.len > 0 ? topic->context : (Str8) {0};
        f32 inner = width - 16.0f;
        UI_Style row = app_place(x + 8.0f, ry, inner, CRONO_TOPIC_ROW);
        row.radius = ui_corners_all(APP_ROW_RADIUS);
        if (linked) {
            row.background = app_veil(app, id, signal.hovered, signal.pressed);
            row.focus_ring = (UI_FocusRing) {.inside = true, .radius = APP_ROW_RADIUS};
        }
        u32 flags = UI_NODE_ABSOLUTE;
        if (linked) {
            flags |= UI_NODE_CLICKABLE |
                     (crono_is_stop(b, APP_CRONO_ROW_TOPIC, index, i) ? UI_NODE_FOCUSABLE : 0u);
            if (signal.clicked) {
                crono_take_stop(b, id, signal, APP_CRONO_ROW_TOPIC, index, i);
                crono_open_topic(app, topic);
                flags |= UI_NODE_FOCUSABLE;
            }
        }
        UI_NODE(ui, linked ? id : 0, flags, &row)
        {
            // O estudo que o bloco faz do tópico (migrações 55 e 64), à direita, no sálvia do "Em
            // progresso" do Edital: a parte ("Parte 2 de 5") e, num novo estudo, a volta ("2ª
            // volta", "2ª volta · parte 1 de 3"). O primeiro estudo inteiro não diz nada.
            Str8 part = {0};
            if (topic->volta > 1) {
                part = topic->parts > 0
                           ? str8_fmt(app->frame_arena, "%uª volta · parte %u de %u",
                                      (u32) topic->volta, (u32) topic->part, (u32) topic->parts)
                           : str8_fmt(app->frame_arena, "%uª volta", (u32) topic->volta);
            } else if (topic->parts > 0) {
                part = str8_fmt(app->frame_arena, "Parte %u de %u", (u32) topic->part,
                                (u32) topic->parts);
            }
            if (linked) {
                // O nome do tópico (desenhado à parte, como o título de uma nota).
                Str8 spoken = part.len > 0 ? str8_fmt(app->frame_arena, "%.*s, %.*s",
                                                      (int) name.len, (const char *) name.data,
                                                      (int) part.len, (const char *) part.data)
                                           : name;
                ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = spoken});
            }
            f32 cy = CRONO_TOPIC_ROW * 0.5f;
            app_rect(app, 10.0f, cy - 2.5f, 5.0f, 5.0f, color, 2.5f);
            f32 tx = 26.0f;
            f32 base = app_baseline_center(app, 0.0f, CRONO_TOPIC_ROW, style);
            f32 limit = inner - 30.0f;
            if (part.len > 0) {
                UI_TextStyle tag = app_text_style(app->fonts.medium, APP_TYPE_META,
                                                  waiting ? theme->text_faint : theme->info);
                f32 tag_w = app_measure(&tag, part);
                app_text_fit(app, part, &tag, limit - tag_w,
                             app_baseline_center(app, 0.0f, CRONO_TOPIC_ROW, &tag));
                limit -= tag_w + 12.0f;
            }
            if (context.len > 0 &&
                app_measure(style, context) + app_measure(style, name) + 18.0f < limit - tx) {
                UI_TextStyle muted = *style;
                muted.color = theme->text_muted;
                app_text_fit(app, context, &muted, tx, base);
                tx += app_measure(&muted, context) + 5.0f;
                app_icon(app, app->icons[APP_ICON_CHEVRON_RIGHT], 8.0f, theme->text_muted,
                         tx + 3.0f, cy);
                tx += 13.0f;
            }
            UI_TextStyle label = *style;
            label.color = topic->name.len > 0 && !waiting ? theme->text : theme->text_muted;
            app_text_box(app, name, &label, tx, base, limit - tx, UI_ALIGN_START);
            if (linked && signal.hovered) {
                app_icon(app, app->icons[APP_ICON_ARROW_RIGHT], 11.0f, theme->text_muted,
                         inner - 16.0f, cy);
            }
        }
        ry += CRONO_TOPIC_ROW;
    }
}

// ---- Notas de revisão --------------------------------------------------------------------------

// "~6 min de leitura · revisada 2×" ou "· nunca revisada" (200 palavras por minuto, como Notas).
static Str8 crono_note_meta(App *app, const Db_NoteSummary *note)
{
    Arena *arena = app->frame_arena;
    u32 minutes = MAX(1u, (note->words + 100u) / 200u);
    if (note->review_count == 0) {
        return str8_fmt(arena, "~%u min de leitura · nunca revisada", minutes);
    }
    return str8_fmt(arena, "~%u min de leitura · revisada %u×", minutes, note->review_count);
}

// A nota foi revisada desde o dia do bloco: a última revisão (marcada na leitura, em Notas) caiu
// no dia de estudo do bloco ou depois. O bloco relê as notas ao voltar ao Cronograma.
static bool crono_note_reviewed(Crono_Build *b, const Db_NoteSummary *note)
{
    i64 day = app_date_study_day_of(note->last_review_at, b->app->day_turn);
    return day >= 0 && day >= b->day_number;
}

// O resumo à direita de "Notas de revisão": "2 notas", "1 de 2 revisadas".
static Str8 crono_notes_meta(Crono_Build *b, const Db_CronoBlockLinks *links)
{
    Arena *arena = b->app->frame_arena;
    if (links == nullptr || links->note_count == 0) {
        return (Str8) {0};
    }
    u32 reviewed = 0;
    for (u32 i = 0; i < links->note_count; i++) {
        reviewed += crono_note_reviewed(b, &links->notes[i]) ? 1u : 0u;
    }
    if (reviewed == 0) {
        return app_format_count(arena, links->note_count, "nota", "notas");
    }
    return str8_fmt(arena, "%u de %u revisadas", reviewed, links->note_count);
}

// Todas as notas do bloco revisadas (o ladrilho verde da seção na linha do tempo).
static bool crono_notes_all_reviewed(Crono_Build *b, const Db_CronoBlockLinks *links)
{
    if (links == nullptr || links->note_count == 0) {
        return false;
    }
    for (u32 i = 0; i < links->note_count; i++) {
        if (!crono_note_reviewed(b, &links->notes[i])) {
            return false;
        }
    }
    return true;
}

// As notas do bloco: o ícone, o título, o tempo de leitura e as revisões, e Acessar (só ele abre).
// A revisada (sem fundo verde na linha): o ladrilho verde, o título em muted e "Revisada" no verde
// do feito.
static void crono_notes_box(Crono_Build *b, const Db_CronoBlockLinks *links, f32 x, f32 y,
                            f32 width, Color color)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    if (links == nullptr || links->note_count == 0) {
        crono_missing(b, CRONO_PREP_NOTES, S8("Sem notas"), CRONO_NO_NOTES, x, y, width);
        return;
    }
    crono_box(app, x, y, width, (f32) links->note_count * CRONO_NOTE_ROW);
    for (u32 i = 0; i < links->note_count; i++) {
        const Db_NoteSummary *note = &links->notes[i];
        f32 ry = y + (f32) i * CRONO_NOTE_ROW;
        if (i > 0) {
            crono_box_rule(app, x, ry, width);
        }
        UI_Id id = ui_id_index(ui, S8("nota"), i);
        UI_Id access = ui_id_index(ui, S8("nota-acessar"), i);
        bool reviewed = crono_note_reviewed(b, note);
        f32 tone = ui_anim_f32(ui, id, APP_PROP_ALPHA, reviewed ? 1.0f : 0.0f,
                               ui_motion(reviewed ? UI_DURATION_SHORT : UI_DURATION_FAST));
        UI_Style row = app_place(x + 1.0f, ry + 1.0f, width - 2.0f, CRONO_NOTE_ROW - 2.0f);
        row.radius = ui_corners_all(APP_BUTTON_RADIUS);
        bool open = false;
        UI_NODE(ui, id, UI_NODE_ABSOLUTE, &row)
        {
            f32 h = CRONO_NOTE_ROW - 2.0f;
            f32 tile = 34.0f;
            f32 ty = (h - tile) * 0.5f;
            app_icon_tile(app, app->icons[APP_ICON_FILE_LINES_SOLID], 11.0f, ty, tile, 14.0f,
                          reviewed ? theme->accent : color); // revisada: o ladrilho verde
            f32 button_width = 0.0f;
            if (crono_row_button(app, access, APP_BUTTON_SECONDARY, APP_ICON_BOOK, S8("Acessar"),
                                 width - 2.0f - 14.0f, h * 0.5f, 34.0f, 0.0f, &button_width)
                    .clicked) {
                open = true;
            }
            f32 tx = 11.0f + tile + 14.0f;
            f32 limit = width - 2.0f - 14.0f - button_width - 16.0f;
            UI_TextStyle title = app->text.crono_item;
            title.color = color_mix(theme->text, theme->text_muted, tone);
            app_text_box(app, note->title, &title, tx, h * 0.5f - 3.0f, limit - tx, UI_ALIGN_START);
            f32 mx = tx;
            f32 meta_base = h * 0.5f + 15.0f;
            if (reviewed) {
                UI_TextStyle done = app->text.crono_item_meta;
                done.font = app->fonts.medium;
                done.color = app_done_colors(theme).seal_text;
                Str8 word = S8("Revisada · ");
                app_text_fit(app, word, &done, mx, meta_base);
                mx += app_measure(&done, word);
            }
            app_text_box(app, crono_note_meta(app, note), &app->text.crono_item_meta, mx, meta_base,
                         limit - mx, UI_ALIGN_START);
        }
        if (open) {
            app_open_note(app, note->key);
            app->next.from_crono = true; // o voltar da leitura volta a este dia
        }
    }
}

// ---- Materiais de estudo -----------------------------------------------------------------------

// A ação de um material pelo tipo: o vídeo se assiste, o PDF e a legislação se leem, o resto se
// acessa.
static void crono_material_action(const Db_Material *m, Str8 *label, App_IconId *icon)
{
    if (str8_equal(m->type, S8("video"))) {
        *label = S8("Assistir");
        *icon = APP_ICON_PLAY;
    } else if (str8_equal(m->type, S8("pdf")) || str8_equal(m->type, S8("legislacao"))) {
        *label = S8("Ler");
        *icon = APP_ICON_FILE_LINES;
    } else {
        *label = S8("Acessar");
        *icon = APP_ICON_EXTERNAL;
    }
}

// A largura comum dos botões de ação dos materiais (Assistir, Ler, Acessar): a do maior, para a
// coluna dos botões ficar alinhada.
static f32 crono_material_button_width(App *app)
{
    static const char *const labels[] = {"Assistir", "Ler", "Acessar"};
    f32 width = 0.0f;
    for (u32 i = 0; i < ARRAY_COUNT(labels); i++) {
        width = MAX(width, crono_row_button_width(app, true, str8_cstr(labels[i])));
    }
    return width;
}

// "Vídeo · 28 min · Canal", "PDF · ~45 min de leitura · portal.tcu.gov.br": o tipo, a duração
// (no vídeo, a do YouTube; nos outros, o tempo estimado de leitura ou estudo que o plano informa
// em "duracao") e a origem.
static Str8 crono_material_meta(App *app, const Db_Material *m)
{
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    str8_list_push(arena, &parts, m->playlist ? S8("Lista de vídeos") : m->type_name);
    if (m->seconds > 0) {
        Str8 time = app_mat_format_duration(arena, m->seconds);
        if (!str8_equal(m->type, S8("video"))) {
            bool reading = str8_equal(m->type, S8("pdf")) || str8_equal(m->type, S8("legislacao"));
            time = str8_fmt(arena, "~%.*s de %s", (int) time.len, (const char *) time.data,
                            reading ? "leitura" : "estudo");
        }
        str8_list_push(arena, &parts, time);
    }
    if (m->origin.len > 0) {
        str8_list_push(arena, &parts, m->origin);
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

static f32 crono_material_row_height(const App *app)
{
    return app->layout.compact ? CRONO_MATERIAL_ROW_COMPACT : CRONO_MATERIAL_ROW;
}

// Uma linha de material: a prévia (a miniatura do YouTube ou a imagem do tipo), o título e o apoio,
// a ação do tipo e a caixa de Estudado. Só a ação abre o material (a linha não é clicável, para
// nada abrir sem querer). O estudado (sem fundo verde na linha): a caixa marcada, a prévia
// esmaecida com a borda verde, o título em muted e "Estudado" no verde do feito.
static void crono_material_row(Crono_Build *b, Db_CronoBlockLinks *links, u32 index, f32 x, f32 y,
                               f32 width)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool compact = app->layout.compact;
    Db_Material *m = &links->materials[index];
    UI_Id id = ui_id_index(ui, S8("material"), index);
    UI_Id studied_id = ui_id_index(ui, S8("estudado"), index);
    UI_Id access_id = ui_id_index(ui, S8("acessar"), index);
    UI_Signal studied_signal = ui_signal(ui, studied_id);
    bool studied = m->studied_at.len > 0;
    if (!studied && b->day->block_count > app->tour.block_index &&
        str8_equal(links->block, b->day->blocks[app->tour.block_index].key)) {
        app_anchor_node(app, APP_ANCHOR_CRONO_MATERIAL_CHECK, studied_id); // o cursor do tutorial
    }
    f32 tone = ui_anim_f32(ui, id, APP_PROP_ALPHA, studied ? 1.0f : 0.0f,
                           ui_motion(studied ? UI_DURATION_SHORT : UI_DURATION_FAST));
    i32 materia = app_materia_of(app, m->item);
    Color color = materia >= 0 ? theme->subjects[app->materias[materia].color] : theme->text_muted;
    f32 h = crono_material_row_height(app) - 2.0f;
    f32 pw = compact ? 88.0f : 104.0f;
    f32 ph = compact ? 50.0f : 58.0f;
    f32 py = (h - ph) * 0.5f;
    bool access = false;
    UI_Style row = app_place(x + 1.0f, y + 1.0f, width - 2.0f, h);
    row.radius = ui_corners_all(APP_BUTTON_RADIUS);
    UI_NODE(ui, id, UI_NODE_ABSOLUTE, &row)
    {
        // O material, pelo título: o Acessar e o Estudado de dentro dizem de qual são.
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LISTITEM, .name = m->title});
        UI_Style faded = app_place(0.0f, 0.0f, 10.0f + pw, h);
        faded.fade = 0.45f * tone;
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &faded)
        {
            mat_preview(app, &(Mat_Preview) {
                                 .x = 10.0f,
                                 .y = py,
                                 .width = pw,
                                 .height = ph,
                                 .type = m->type,
                                 .title = m->title,
                                 .label = app_mat_domain(m->link),
                                 .own = m->own,
                                 .color = color,
                                 .video = m->youtube,
                                 .thumbnail = m->thumbnail,
                                 .fade_id = id,
                                 .seconds = m->seconds,
                             });
        }
        if (tone > 0.0f) {
            // Estudado: a borda verde em volta da miniatura, por cima do esmaecido.
            UI_Style ring = app_place(10.0f - 1.5f, py - 1.5f, pw + 3.0f, ph + 3.0f);
            ring.radius = ui_corners_all(7.5f);
            ring.border_color = app_alpha(theme->accent, 0.85f * tone);
            ring.border_width = 1.5f;
            ring.border_fractional = true;
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE | UI_NODE_PASSTHROUGH, &ring) {}
        }
        // A ação do tipo e, na ponta, a caixa de Estudado (nessa ordem também no Tab).
        f32 right = width - 2.0f - 16.0f;
        Str8 label = {0};
        App_IconId icon = APP_ICON_EXTERNAL;
        crono_material_action(m, &label, &icon);
        f32 button_width = 0.0f;
        if (crono_row_button(app, access_id, APP_BUTTON_SECONDARY, icon, label,
                             right - APP_CHECK - 20.0f, h * 0.5f, CRONO_ITEM_BUTTON - 2.0f,
                             crono_material_button_width(app), &button_width)
                .clicked) {
            access = true;
        }
        UI_Style hit =
            app_place(right - APP_CHECK - 6.0f, h * 0.5f - 16.0f, APP_CHECK + 12.0f, 32.0f);
        hit.radius = ui_corners_all(8.0f);
        hit.focus_ring = (UI_FocusRing) {.inside = true, .radius = 8.0f};
        UI_NODE(ui, studied_id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &hit)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_CHECKBOX,
                                            .name = S8("Estudado"),
                                            .states = studied ? (u16) UI_SEM_CHECKED : 0});
            app_checkbox(app, ui_id(ui, S8("caixa")), 6.0f, 16.0f - APP_CHECK * 0.5f, studied,
                         studied_signal.hovered);
            app_tip(app, studied_id, studied_signal.hovered, APP_TIP_BELOW, APP_CHECK + 12.0f,
                    32.0f, 6.0f,
                    studied ? S8("Estudado: clique para desmarcar") : S8("Marcar como estudado"),
                    (Str8) {0});
        }
        f32 tx = 10.0f + pw + 16.0f;
        f32 limit = right - APP_CHECK - 20.0f - button_width - 16.0f;
        UI_TextStyle title = app->text.crono_item;
        title.color = color_mix(theme->text, theme->text_muted, tone);
        app_text_box(app, m->title, &title, tx, h * 0.5f - 3.0f, limit - tx, UI_ALIGN_START);
        f32 mx = tx;
        f32 meta_base = h * 0.5f + 16.0f;
        if (studied) {
            UI_TextStyle done = app->text.crono_item_meta;
            done.font = app->fonts.medium;
            done.color = app_done_colors(theme).seal_text;
            Str8 word = S8("Estudado · ");
            app_text_fit(app, word, &done, mx, meta_base);
            mx += app_measure(&done, word);
        }
        app_text_box(app, crono_material_meta(app, m), &app->text.crono_item_meta, mx, meta_base,
                     limit - mx, UI_ALIGN_START);
    }
    if (studied_signal.clicked) {
        app_crono_set_material_studied(app, links, index, !studied);
    } else if (access) {
        app_mat_access(app, m);
    }
}

static void crono_materials_box(Crono_Build *b, Db_CronoBlockLinks *links, f32 x, f32 y, f32 width)
{
    App *app = b->app;
    if (links == nullptr || links->material_count == 0) {
        crono_missing(b, CRONO_PREP_MATERIALS, S8("Sem materiais"), CRONO_PREPARING_MATERIALS, x, y,
                      width);
        return;
    }
    f32 row = crono_material_row_height(app);
    crono_box(app, x, y, width, (f32) links->material_count * row);
    for (u32 i = 0; i < links->material_count; i++) {
        if (i > 0) {
            crono_box_rule(app, x, y + (f32) i * row, width);
        }
        crono_material_row(b, links, i, x, y + (f32) i * row, width);
    }
}

// O resumo à direita do título "Materiais de estudo": "3 materiais · ~1h20", "1 de 3 estudados".
static Str8 crono_materials_meta(App *app, const Db_CronoBlockLinks *links)
{
    Arena *arena = app->frame_arena;
    if (links == nullptr || links->material_count == 0) {
        return (Str8) {0};
    }
    Str8 count =
        links->studied_count > 0
            ? str8_fmt(arena, "%u de %u estudados", links->studied_count, links->material_count)
            : app_format_count(arena, links->material_count, "material", "materiais");
    if (links->seconds <= 0) {
        return count;
    }
    Str8 time = app_format_minutes(arena, (links->seconds + 59) / 60);
    return str8_fmt(arena, "%.*s · ~%.*s", (int) count.len, (const char *) count.data,
                    (int) time.len, (const char *) time.data);
}

// ---- Questões ----------------------------------------------------------------------------------

// Uma bateria do bloco num cartão: o alvo, o título e a origem das questões; à direita os números
// em pílulas (as feitas, o tempo e o acerto; antes de começar, as questões) e o botão da fase
// (Resolver e Continuar cheios em `next`, a primeira por fazer do bloco, e em contorno nas outras;
// Rever erros e Ver resultado em contorno). Terminada, o cartão fica como os outros: o feito é o
// selo "Bateria concluída" da seção; o acerto, com o ícone âmbar. O bloco que o tutorial mostra: o
// botão dele que o cursor simulado clica se marca (a bateria, a discursiva, o simulado).
static bool crono_tour_block(const Crono_Build *b)
{
    const App *app = b->app;
    return app->tour.active && b->block != nullptr && b->day_number == app->tour.block_day &&
           app->tour.block_index < b->day->block_count &&
           b->block == &b->day->blocks[app->tour.block_index];
}

// Os minutos que faltam numa bateria: sem resposta, 3 por objetiva e 10 por discursiva; começada,
// as objetivas que faltam no ritmo das respondidas (os segundos delas) e as discursivas sem
// resposta. 0 = nada falta.
// shortcut: 3 e 10 minutos fixos (as discursivas de bateria costumam ser as curtas); quando houver
// histórico, usar o ritmo do dono por dificuldade (brain/API/conteudo/questoes.md, "Tempo por
// questão").
static i64 crono_battery_minutes_left(const Db_BatterySummary *battery)
{
    u32 objective_left = battery->total > battery->done ? battery->total - battery->done : 0u;
    u32 written_left = battery->discursives > battery->discursives_answered
                           ? battery->discursives - battery->discursives_answered
                           : 0u;
    i64 per_question = 180; // segundos
    if (battery->done >= 3 && battery->seconds > 0) {
        per_question = CLAMP(battery->seconds / (i64) battery->done, 30, 900);
    }
    i64 seconds = (i64) objective_left * per_question + (i64) written_left * 600;
    return (seconds + 59) / 60;
}

static void crono_battery_card(Crono_Build *b, const Db_BatterySummary *battery, u32 index, f32 x,
                               f32 y, f32 width, bool next)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    Crono_BatteryState state = crono_battery_state(battery);
    bool finished = state == CRONO_BATTERY_FINISHED;
    u32 items = app_battery_items(battery);
    u32 answered = app_battery_answered(battery);
    u32 graded = app_battery_graded(battery);
    u32 correct = app_battery_correct(battery);
    Str8 label = state == CRONO_BATTERY_NEW       ? S8("Resolver")
                 : state == CRONO_BATTERY_RUNNING ? S8("Continuar")
                 : graded > correct               ? S8("Rever erros")
                                                  : S8("Ver resultado");
    // O estado em texto: antes de começar, quantas; depois, as feitas e o acerto (o tempo vai no
    // apoio, com a origem).
    Str8 status = app_format_count(arena, items, "questão", "questões");
    if (answered > 0) {
        status = str8_fmt(arena, "%u de %u feitas", answered, items);
        if (graded > 0) {
            Str8 accuracy = crono_accuracy(arena, graded, correct);
            status = str8_fmt(arena, "%.*s · %.*s", (int) status.len, (const char *) status.data,
                              (int) accuracy.len, (const char *) accuracy.data);
        }
    }
    Str8 meta = crono_battery_origin(arena, battery);
    i64 seconds = battery->seconds + battery->discursive_seconds; // com a escrita das discursivas
    // O tempo previsto: antes de começar, o da bateria inteira; começada, o que falta, no ritmo
    // dela.
    i64 left = crono_battery_minutes_left(battery);
    if (!finished && left > 0) {
        Str8 time = app_format_minutes(arena, left);
        Str8 estimate = str8_fmt(arena, "~%.*s %s", (int) time.len, (const char *) time.data,
                                 answered > 0 ? "restantes" : "previstos");
        meta = meta.len > 0
                   ? str8_fmt(arena, "%.*s · %.*s", (int) meta.len, (const char *) meta.data,
                              (int) estimate.len, (const char *) estimate.data)
                   : estimate;
    }
    if (seconds > 0) {
        Str8 spent = app_format_spent(arena, seconds);
        meta =
            meta.len > 0
                ? str8_fmt(arena, "%.*s · %.*s registrados", (int) meta.len,
                           (const char *) meta.data, (int) spent.len, (const char *) spent.data)
                : str8_fmt(arena, "%.*s registrados", (int) spent.len, (const char *) spent.data);
    }
    UI_Id id = ui_id_index(ui, S8("bateria"), index);
    if (crono_tour_block(b)) {
        app_anchor_node(app, APP_ANCHOR_CRONO_GO, id);
    }
    if (crono_work_line(app, id, APP_ICON_BULLSEYE, finished, battery->title, meta, status,
                        finished ? theme->text_muted : theme->text, label, next && !finished, x, y,
                        width, CRONO_BATTERY_ROW)) {
        app_open_battery(app, battery->key);
    }
}

// As baterias do bloco, uma abaixo da outra (CRONO_BATTERY_GAP entre elas), com o botão cheio só
// na primeira por fazer (um primário por tela); sem nenhuma com questão, "Sem questões".
static void crono_battery_box(Crono_Build *b, const Db_CronoBlockLinks *links, f32 x, f32 y,
                              f32 width)
{
    if (crono_battery_count(links, nullptr) == 0) {
        crono_missing(b, CRONO_PREP_QUESTIONS, S8("Sem questões"), CRONO_PREPARING_QUESTIONS, x, y,
                      width);
        return;
    }
    // Uma caixa para a seção, uma linha por bateria, a divisória entre elas (como os materiais).
    App *app = b->app;
    u32 count = crono_battery_count(links, nullptr);
    crono_box(app, x, y, width, (f32) count * CRONO_BATTERY_ROW);
    bool next = true;
    bool first = true;
    for (u32 i = 0; i < links->battery_count; i++) {
        const Db_BatterySummary *battery = &links->batteries[i];
        Crono_BatteryState state = crono_battery_state(battery);
        if (state == CRONO_BATTERY_NONE) {
            continue;
        }
        bool pending = state != CRONO_BATTERY_FINISHED;
        if (!first) {
            crono_box_rule(app, x, y, width);
        }
        first = false;
        crono_battery_card(b, battery, i, x + CRONO_LINE_INSET_LEFT, y,
                           width - CRONO_LINE_INSET_LEFT - CRONO_LINE_INSET_RIGHT, next && pending);
        next = next && !pending;
        y += CRONO_BATTERY_ROW;
    }
}

// ---- Discursivas --------------------------------------------------------------------------------

// O estado de uma discursiva do bloco, em texto: a nota da correção, o veredito, a espera da
// correção; sem resposta, nada (o tamanho e o tempo vão no apoio). Em `tint`, a cor: o veredito no
// tom dele, a espera em `info`, a nota em `text` (a nota diz o resultado sozinha).
static Str8 crono_disc_state(App *app, const Db_DiscursiveSummary *s, Color *tint)
{
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    *tint = theme->text;
    switch (s->state) {
    case DB_DISC_NONE:
        return (Str8) {0};
    case DB_DISC_PENDING:
        *tint = app_tone_style(theme, APP_TONE_INFO).text;
        return S8("Aguardando correção");
    case DB_DISC_CHECKED: // a curta: a conferência é o veredito
    case DB_DISC_CORRECTED:
        break;
    }
    if (s->grade_max > 0) {
        Str8 grade = disc_grade_text(arena, s->grade);
        Str8 max = disc_grade_text(arena, s->grade_max);
        return str8_fmt(arena, "Nota %.*s de %.*s", (int) grade.len, (const char *) grade.data,
                        (int) max.len, (const char *) max.data);
    }
    *tint = s->verdict == DB_VERDICT_RIGHT     ? app_tone_style(theme, APP_TONE_CORRECT).text
            : s->verdict == DB_VERDICT_PARTIAL ? theme->warn
                                               : theme->danger;
    return s->verdict == DB_VERDICT_RIGHT     ? S8("Certa")
           : s->verdict == DB_VERDICT_PARTIAL ? S8("Parcialmente certa")
                                              : S8("Errada");
}

// Uma discursiva do bloco numa linha: o glifo do tipo, o título e o apoio ("Peça · Conhecimentos
// Específicos · 40–60 linhas · ~90 min previstos"), o estado em texto e o botão (Escrever ou
// Responder, cheio em `next`, a primeira sem resposta do bloco; Ver resposta e Ver correção em
// contorno). O botão abre a página da discursiva, e o voltar dela traz ao Cronograma.
static void crono_disc_card(Crono_Build *b, const Db_DiscursiveSummary *s, u32 index, f32 x, f32 y,
                            f32 width, bool next)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    Arena *arena = app->frame_arena;
    bool curta = s->kind == DB_DISC_CURTA;
    Str8 label = s->state == DB_DISC_NONE        ? (curta ? S8("Responder") : S8("Escrever"))
                 : s->state == DB_DISC_CORRECTED ? S8("Ver correção")
                                                 : S8("Ver resposta");
    Str8List parts = {0};
    str8_list_push(arena, &parts, db_discursive_kind_label(s->kind));
    if (s->materia_name.len > 0) {
        str8_list_push(arena, &parts, s->materia_name);
    }
    if (s->lines_max > 0) {
        str8_list_push(arena, &parts,
                       s->lines_min > 0
                           ? str8_fmt(arena, "%d–%d linhas", s->lines_min, s->lines_max)
                           : str8_fmt(arena, "até %d linhas", s->lines_max));
    }
    if (s->state == DB_DISC_NONE && s->minutes > 0) {
        Str8 time = app_format_minutes(arena, s->minutes);
        str8_list_push(
            arena, &parts,
            str8_fmt(arena, "~%.*s previstos", (int) time.len, (const char *) time.data));
    }
    Color tint = 0;
    Str8 state = crono_disc_state(app, s, &tint);
    UI_Id id = ui_id_index(ui, S8("discursiva"), index);
    if (!curta && crono_tour_block(b)) { // o tutorial abre a dissertativa
        app_anchor_node(app, APP_ANCHOR_CRONO_GO, id);
    }
    // Feita (o ladrilho verde): conferida ou corrigida, menos a curta errada (o erro vence o
    // feito).
    bool finished = (s->state == DB_DISC_CHECKED || s->state == DB_DISC_CORRECTED) &&
                    !(s->grade_max <= 0 && s->verdict == DB_VERDICT_WRONG);
    if (crono_work_line(app, id, disc_kind_icon(s->kind), finished, s->title,
                        str8_list_join(arena, &parts, S8(" · ")), state, tint, label,
                        next && s->state == DB_DISC_NONE, x, y, width, CRONO_DISC_ROW)) {
        app_open_discursive(app, s->key);
    }
}

// As discursivas do bloco, uma abaixo da outra, com o botão cheio só na primeira sem resposta;
// sem nenhuma, "Sem discursivas" (ou a espera da preparação, no bloco de escrita).
static void crono_disc_box(Crono_Build *b, const Db_CronoBlockLinks *links, f32 x, f32 y, f32 width)
{
    if (crono_disc_count(links, nullptr) == 0) {
        crono_missing(b, CRONO_PREP_DISCURSIVES, S8("Sem discursivas"), CRONO_PREPARING_DISCURSIVES,
                      x, y, width);
        return;
    }
    App *app = b->app;
    crono_box(app, x, y, width, (f32) links->discursive_count * CRONO_DISC_ROW);
    bool next = true;
    for (u32 i = 0; i < links->discursive_count; i++) {
        const Db_DiscursiveSummary *s = &links->discursives[i];
        if (i > 0) {
            crono_box_rule(app, x, y, width);
        }
        crono_disc_card(b, s, i, x + CRONO_LINE_INSET_LEFT, y,
                        width - CRONO_LINE_INSET_LEFT - CRONO_LINE_INSET_RIGHT, next);
        next = next && s->state != DB_DISC_NONE;
        y += CRONO_DISC_ROW;
    }
}

// ---- Objetivos ---------------------------------------------------------------------------------
// Os objetivos que o agente põe no bloco (crono_tarefa): a caixa que o dono marca, o contador com −
// e + e o objetivo que só o agente conclui, com o "Pedir ao agente". Numa caixa como a dos
// materiais e das baterias, uma linha de trabalho por objetivo, com a divisória: o ladrilho do
// jeito (o robô do agente, o lápis da caixa do dono, a bandeira da meta; verde com o ✓ quando
// feito), o texto e a descrição inteiros, e à direita a caixa de marcar, o contador ou o pedido.
// 72 dp no mínimo, crescendo com o texto; a cor e o ícone que o agente escolhe não aparecem. Os
// objetivos contam na conclusão do bloco (migração 50).

#define CRONO_OBJ_ROW_MIN 72.0f  // a linha de um objetivo, no mínimo
#define CRONO_OBJ_PAD     14.0f  // a folga em cima e embaixo do texto
#define CRONO_OBJ_LINE    20.0f  // uma linha do texto
#define CRONO_OBJ_DESC    18.0f  // uma linha da descrição
#define CRONO_OBJ_STEP    28.0f  // o − e o + (num alvo de 36)
#define CRONO_OBJ_NARROW  240.0f // abaixo disso, o estado e as ações descem para baixo do texto

// O aviso do agente (migração 58): o painel sob o objetivo que ele concluiu, com a nota dele.
// Uma anotação na margem, sem caixa (o dono, 30/11: sem "cara de slop"): o fio à esquerda, o
// cabeçalho em cinza e o texto.
#define CRONO_NOTICE_GAP    12.0f // do texto do objetivo à anotação
#define CRONO_NOTICE_PAD    2.0f  // a folga em cima e embaixo, dentro do fio
#define CRONO_NOTICE_INDENT 14.0f // do fio ao texto
#define CRONO_NOTICE_HEAD   18.0f // o cabeçalho "O agente · 30/11 às 20:15"
#define CRONO_NOTICE_LINE   20.0f // uma linha do texto
#define CRONO_NOTICE_PARA   6.0f  // o respiro antes de um parágrafo ou item novo
#define CRONO_NOTICE_BULLET 16.0f // o recuo do texto de um item de lista

// A marca de cada linha do aviso: começo de parágrafo, continuação dele, item de lista (com o •) e
// continuação do item (recuada como ele).
enum : u8 {
    CRONO_NOTICE_PARAGRAPH,
    CRONO_NOTICE_TEXT,
    CRONO_NOTICE_ITEM,
    CRONO_NOTICE_ITEM_TEXT,
};

typedef struct Crono_ObjNotice {
    App_CronoNote *doc; // o documento da nota (a vaga das notas do Cronograma); nulo = as linhas
    UI_Id doc_id;
    App_Lines lines; // o texto corrido: a estimativa da altura e, sem vaga, o que se desenha
    u8 kind[APP_LINES_MAX];
    f32 height; // o painel inteiro; 0 = sem aviso
} Crono_ObjNotice;

static bool crono_task_done(const Db_CronoTask *task)
{
    return task->amount >= MAX(task->target, 1);
}

static UI_TextStyle crono_obj_text(const App *app)
{
    UI_TextStyle style = app_text_style(app->fonts.medium, 14.0f, app->theme->text);
    style.ellipsis = false;
    return style;
}

static UI_TextStyle crono_obj_desc(const App *app)
{
    UI_TextStyle style = app_text_style(app->fonts.regular, 13.0f, app->theme->text_muted);
    style.ellipsis = false;
    return style;
}

static UI_TextStyle crono_obj_meta(const App *app, Color color)
{
    return app_text_style(app->fonts.medium, 13.0f, color);
}

// "5 de 12 cartões" (passar da meta vale: "14 de 12").
static Str8 crono_obj_count(App *app, const Db_CronoTask *task)
{
    Str8 unit = task->target == 1 ? task->unit_one : task->unit_many;
    return str8_fmt(app->frame_arena, "%d de %d %.*s", task->amount, task->target, (int) unit.len,
                    (const char *) unit.data);
}

static UI_TextStyle crono_notice_text(const App *app)
{
    UI_TextStyle style = app_text_style(app->fonts.regular, 13.5f, app->theme->text);
    style.ellipsis = false;
    return style;
}

// Acrescenta `text` quebrado em `width` ao aviso, a primeira linha com a marca `first` e as outras
// com `rest`; o que passa de APP_LINES_MAX fica de fora (a nota tem até 1000 caracteres).
static void crono_notice_push(Crono_ObjNotice *n, const UI_TextStyle *style, Str8 text, f32 width,
                              u8 first, u8 rest)
{
    App_Lines wrapped = app_wrap(style, text, width);
    for (u32 i = 0; i < wrapped.count && n->lines.count < APP_LINES_MAX; i++) {
        n->kind[n->lines.count] = i == 0 ? first : rest;
        n->lines.line[n->lines.count++] = wrapped.line[i];
    }
}

// O aviso com que o agente concluiu o objetivo dele (a nota, em markdown) do bloco `block`, em
// `width` dp: o documento, como a nota do bloco (o negrito, as listas), na altura que ele teve no
// quadro anterior; antes disso, ou sem vaga para o documento, a conta pelo texto corrido (os
// parágrafos e os itens de lista, sem a marcação de dentro deles), que também é o que se desenha
// sem vaga. Sem nota, ou o objetivo não feito pelo agente, altura 0.
static Crono_ObjNotice crono_obj_notice(App *app, Str8 block, const Db_CronoTask *task, f32 width)
{
    Crono_ObjNotice n = {0};
    if (!task->agent || !crono_task_done(task) || task->agent_note.len == 0) {
        return n;
    }
    Arena *arena = app->frame_arena;
    Str8 key = str8_fmt(arena, "aviso/%.*s/%.*s", (int) block.len, (const char *) block.data,
                        (int) task->key.len, (const char *) task->key.data);
    n.doc = crono_note_get(app, key, task->agent_note);
    n.doc_id = ui_id_in(0, str8_fmt(arena, "aviso-doc/%.*s", (int) key.len, key.data));
    UI_TextStyle style = crono_notice_text(app);
    f32 inner = width - CRONO_NOTICE_INDENT;
    Md_Document doc = md_parse(arena, task->agent_note, MD_CONCURSEIRO);
    bool rich = false;
    for (Md_Node *b = doc.root != nullptr ? doc.root->first : nullptr; b != nullptr; b = b->next) {
        if (b->type == MD_LIST) {
            for (Md_Node *item = b->first; item != nullptr; item = item->next) {
                Str8List parts = {0};
                crono_note_plain(item, arena, &parts, &rich);
                crono_notice_push(&n, &style, str8_list_join(arena, &parts, S8("")),
                                  inner - CRONO_NOTICE_BULLET, CRONO_NOTICE_ITEM,
                                  CRONO_NOTICE_ITEM_TEXT);
            }
        } else if (b->type != MD_FRONT_MATTER) {
            Str8List parts = {0};
            crono_note_plain(b, arena, &parts, &rich);
            Str8 text = str8_trim(str8_list_join(arena, &parts, S8("")));
            if (text.len > 0) {
                crono_notice_push(&n, &style, text, inner, CRONO_NOTICE_PARAGRAPH,
                                  CRONO_NOTICE_TEXT);
            }
        }
    }
    if (n.lines.count == 0) { // nada de texto (uma tabela sozinha): a nota como veio
        crono_notice_push(&n, &style, task->agent_note, inner, CRONO_NOTICE_PARAGRAPH,
                          CRONO_NOTICE_TEXT);
    }
    f32 body = (f32) n.lines.count * CRONO_NOTICE_LINE;
    for (u32 i = 1; i < n.lines.count; i++) {
        body += n.kind[i] == CRONO_NOTICE_PARAGRAPH || n.kind[i] == CRONO_NOTICE_ITEM
                    ? CRONO_NOTICE_PARA
                    : 0.0f;
    }
    Rect last = n.doc != nullptr ? ui_rect(app->ui, n.doc_id) : (Rect) {0};
    if (!rect_is_empty(last)) {
        body = (last.y1 - last.y0) / MAX(app->scale, 0.01f);
    }
    n.height = 2.0f * CRONO_NOTICE_PAD + CRONO_NOTICE_HEAD + 6.0f + body;
    return n;
}

// "30/11 às 20:15", de "2026-11-30 20:15:00"; vazio se não for desse jeito.
static Str8 crono_notice_when(App *app, Str8 at)
{
    if (at.len < 16) {
        return (Str8) {0};
    }
    return str8_fmt(app->frame_arena, "%.2s/%.2s às %.5s", (const char *) at.data + 8,
                    (const char *) at.data + 5, (const char *) at.data + 11);
}

// A anotação `n` em (x, y), na largura `width`: o fio de 2 dp à esquerda (a borda forte, sem cor),
// "O agente · 30/11 às 20:15" em cinza, e o texto (o documento, ou as linhas com o • dos itens).
static void crono_obj_notice_draw(App *app, const Db_CronoTask *task, const Crono_ObjNotice *n,
                                  f32 x, f32 y, f32 width)
{
    const App_Theme *theme = app->theme;
    app_rect(app, x, y, 2.0f, n->height, theme->border_strong, 1.0f);
    f32 hx = x + CRONO_NOTICE_INDENT;
    f32 hy = y + CRONO_NOTICE_PAD;
    UI_TextStyle who = app_text_style(app->fonts.medium, 12.5f, theme->text_muted);
    f32 base = app_baseline_center(app, hy, CRONO_NOTICE_HEAD, &who);
    Str8 when = crono_notice_when(app, task->updated_at);
    Str8 head = when.len > 0 ? str8_fmt(app->frame_arena, "O agente · %.*s", (int) when.len,
                                        (const char *) when.data)
                             : S8("O agente");
    app_text_box(app, head, &who, hx, base, x + width - hx, UI_ALIGN_START);
    f32 ly = hy + CRONO_NOTICE_HEAD + 6.0f;
    f32 inner = width - CRONO_NOTICE_INDENT;
    if (n->doc != nullptr) {
        UI_NODE(app->ui, 0, UI_NODE_ABSOLUTE,
                &(UI_Style) {.float_offset = {hx, ly},
                             .width = ui_fixed(inner),
                             .direction = UI_DIRECTION_COLUMN})
        {
            (void) app_doc_view(app, n->doc->doc, n->doc_id, inner, app->content_id);
        }
        return;
    }
    UI_TextStyle text = crono_notice_text(app);
    for (u32 i = 0; i < n->lines.count; i++) {
        u8 kind = n->kind[i];
        if (i > 0 && (kind == CRONO_NOTICE_PARAGRAPH || kind == CRONO_NOTICE_ITEM)) {
            ly += CRONO_NOTICE_PARA;
        }
        bool item = kind == CRONO_NOTICE_ITEM || kind == CRONO_NOTICE_ITEM_TEXT;
        f32 tx = hx + (item ? CRONO_NOTICE_BULLET : 0.0f);
        f32 lb = app_baseline_center(app, ly, CRONO_NOTICE_LINE, &text);
        if (kind == CRONO_NOTICE_ITEM) {
            app_text_fit(app, S8("•"), &text, hx + 3.0f, lb);
        }
        app_text_box(app, n->lines.line[i], &text, tx, lb, inner - (tx - hx), UI_ALIGN_START);
        ly += CRONO_NOTICE_LINE;
    }
}

// O botão do objetivo do agente: o nome que quem planejou deu (migração 57: "Começar a revisão",
// "Pedir a análise da semana") ou "Pedir ao agente".
static Str8 crono_obj_action(const Db_CronoTask *task)
{
    return task->action.len > 0 ? task->action : S8("Pedir ao agente");
}

// A largura do que fica à direita do texto: a caixa de marcar do dono; o contador com − e +; o
// "Aguardando o agente" com o botão do pedido; nada no feito do agente.
static f32 crono_obj_controls_width(App *app, const Db_CronoTask *task)
{
    if (task->agent) {
        if (crono_task_done(task)) {
            return 0.0f;
        }
        UI_TextStyle meta = crono_obj_meta(app, app->theme->info);
        UI_TextStyle ask = app_text_style(app->fonts.semibold, 13.0f, app->theme->text);
        return 13.0f + 6.0f + app_measure(&meta, S8("Aguardando o agente")) + 16.0f +
               (14.0f + 16.0f + 9.0f + app_measure(&ask, crono_obj_action(task)) + 16.0f);
    }
    if (task->target > 0) {
        UI_TextStyle meta = crono_obj_meta(app, app->theme->text_muted);
        return app_measure(&meta, crono_obj_count(app, task)) + 12.0f + 2.0f * 36.0f;
    }
    return APP_CHECK + 12.0f;
}

// A disposição de uma linha: o texto, a descrição e a nota quebrados na largura que sobra, e a
// altura (a mesma conta no cálculo do corpo e no desenho).
typedef struct Crono_ObjLayout {
    App_Lines text, desc;
    Crono_ObjNotice notice; // o aviso do agente que concluiu
    f32 text_x, text_w, controls_w;
    bool stacked; // estreito: o estado e as ações descem para baixo do texto
    f32 body;     // a altura do texto (e das ações, empilhadas)
    f32 height;
} Crono_ObjLayout;

static Crono_ObjLayout crono_obj_layout(App *app, Str8 block, const Db_CronoTask *task, f32 width)
{
    UI_TextStyle text = crono_obj_text(app);
    UI_TextStyle desc = crono_obj_desc(app);
    Crono_ObjLayout l = {.text_x = CRONO_LINE_INSET_LEFT + CRONO_LINE_GLYPH + CRONO_LINE_GAP};
    l.controls_w = crono_obj_controls_width(app, task);
    f32 room = width - l.text_x - CRONO_LINE_INSET_RIGHT;
    l.stacked = l.controls_w > 0.0f && room - l.controls_w - 16.0f < CRONO_OBJ_NARROW;
    l.text_w = l.controls_w > 0.0f && !l.stacked ? room - l.controls_w - 16.0f : room;
    l.text = app_wrap(&text, task->text, l.text_w);
    if (task->description.len > 0) {
        l.desc = app_wrap(&desc, task->description, l.text_w);
    }
    l.notice = crono_obj_notice(app, block, task, l.text_w);
    l.body = (f32) l.text.count * CRONO_OBJ_LINE;
    l.body += l.desc.count > 0 ? 4.0f + (f32) l.desc.count * CRONO_OBJ_DESC : 0.0f;
    l.body += l.notice.height > 0.0f ? CRONO_NOTICE_GAP + l.notice.height : 0.0f;
    l.body += l.stacked ? 10.0f + CRONO_ITEM_BUTTON : 0.0f;
    l.height = MAX(CRONO_OBJ_ROW_MIN, l.body + 2.0f * CRONO_OBJ_PAD);
    return l;
}

// A altura da lista dos objetivos do bloco, em `width` dp.
static f32 crono_objectives_height(App *app, const Db_CronoBlock *block, f32 width)
{
    f32 height = 0.0f;
    for (u32 i = 0; i < block->task_count; i++) {
        height += crono_obj_layout(app, block->key, &block->tasks[i], width).height;
    }
    return height;
}

// Os objetivos feitos de um bloco; `count` recebe quantos ele tem.
static u32 crono_objectives_done(const Db_CronoBlock *block, u32 *count)
{
    u32 done = 0;
    for (u32 i = 0; i < block->task_count; i++) {
        done += crono_task_done(&block->tasks[i]) ? 1u : 0u;
    }
    if (count != nullptr) {
        *count = block->task_count;
    }
    return done;
}

// O pedido pronto de um objetivo do agente: ele faz a parte dele com o dono e o conclui no plano.
// Quem planejou escolhe (migração 57): com o `pedido` do objetivo, o app manda o que ele escreveu
// (o que analisar, como conduzir, o que entregar); sem ele, o pedido genérico, com o objetivo e a
// descrição. Os dois dizem onde está o bloco inteiro e como concluir.
static Str8 crono_obj_prompt(App *app, Str8 date, Str8 day, const Db_CronoBlock *block,
                             const Db_CronoTask *task)
{
    Arena *arena = app->frame_arena;
    Str8 detail = task->description.len > 0
                      ? str8_fmt(arena, " (%.*s)", (int) task->description.len,
                                 (const char *) task->description.data)
                      : (Str8) {0};
    Str8 head =
        str8_fmt(arena, "No bloco “%.*s” de %.*s, o objetivo “%.*s”%.*s é seu",
                 (int) block->title.len, (const char *) block->title.data, (int) day.len,
                 (const char *) day.data, (int) task->text.len, (const char *) task->text.data,
                 (int) detail.len, (const char *) detail.data);
    Str8 body = task->request.len > 0
                    ? str8_fmt(arena,
                               "%.*s, e o dono pediu agora. Quem planejou deixou o que fazer:\n\n"
                               "%.*s\n\n",
                               (int) head.len, (const char *) head.data, (int) task->request.len,
                               (const char *) task->request.data)
                    : str8_fmt(arena,
                               "%.*s: faça a sua parte com o dono agora, seguindo o método do "
                               "brain. ",
                               (int) head.len, (const char *) head.data);
    return str8_fmt(arena,
                    "%.*sO bloco inteiro está na operação dia %.*s. Ao terminar, reconfira o "
                    "trabalho com a ficha de conferência dele (brain/fichas/analise.md numa "
                    "análise de desempenho, que lê os boletins anteriores; "
                    "brain/fichas/correcao.md numa correção) e conclua o objetivo no plano (a "
                    "operação objetivo "
                    "concluir: data %.*s, bloco %.*s, tarefa %.*s), com uma nota curta do que "
                    "fizeram.",
                    (int) body.len, (const char *) body.data, (int) date.len,
                    (const char *) date.data, (int) date.len, (const char *) date.data,
                    (int) block->key.len, (const char *) block->key.data, (int) task->key.len,
                    (const char *) task->key.data);
}

static void crono_obj_ask(Crono_Build *b, const Db_CronoBlock *block, const Db_CronoTask *task)
{
    App *app = b->app;
    Arena *arena = app->frame_arena;
    Str8 day = app_date_format_long(arena, app_date_from_days(b->day_number), true);
    App_AssistSuggestion suggestion = {
        .title = S8("Fazer este objetivo com o agente?"),
        .text = str8_fmt(arena,
                         "“%.*s”. O agente faz a parte dele com você e conclui o objetivo "
                         "no plano.",
                         (int) task->text.len, (const char *) task->text.data),
        .action = task->action.len > 0 ? task->action : S8("Começar"),
        .prompt = crono_obj_prompt(app, b->day->date, day, block, task),
        .icon = APP_ICON_ROBOT,
    };
    app_assistant_propose(app, &suggestion);
}

// Um objetivo em (x, y), na largura `width`, com a disposição `l`.
static void crono_objective_row(Crono_Build *b, Db_CronoBlock *block, u32 index, f32 x, f32 y,
                                f32 width, const Crono_ObjLayout *l)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    Db_CronoTask *task = &block->tasks[index];
    bool done = crono_task_done(task);
    Str8 key =
        str8_fmt(arena, "objetivo/%.*s/%.*s", (int) block->key.len, (const char *) block->key.data,
                 (int) task->key.len, (const char *) task->key.data);
    UI_Id box_id = ui_id(ui, str8_fmt(arena, "%.*s/caixa", (int) key.len, (const char *) key.data));
    UI_Id less_id =
        ui_id(ui, str8_fmt(arena, "%.*s/menos", (int) key.len, (const char *) key.data));
    UI_Id more_id = ui_id(ui, str8_fmt(arena, "%.*s/mais", (int) key.len, (const char *) key.data));
    UI_Signal box_signal = ui_signal(ui, box_id);
    i32 amount = task->amount;
    bool ask = false;
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE,
            &(UI_Style) {
                .float_offset = {x, y}, .width = ui_fixed(width), .height = ui_fixed(l->height)})
    {
        f32 top = (l->height - l->body) * 0.5f; // o texto centrado na linha
        // O ladrilho de quem conclui: centrado no texto, ou no topo dele quando ele é mais alto.
        f32 tile_y = l->body >= CRONO_LINE_GLYPH ? top : top + (l->body - CRONO_LINE_GLYPH) * 0.5f;
        // O robô do agente, o lápis da caixa do dono (um produto do estudo), a bandeira da meta;
        // feito, o ✓, menos no do agente, que fica o robô no verde (o robô sinaliza o que o agente
        // fez).
        crono_tile(app,
                   task->agent        ? APP_ICON_ROBOT
                   : done             ? APP_ICON_CHECK
                   : task->target > 0 ? APP_ICON_FLAG
                                      : APP_ICON_PEN_TO_SQUARE,
                   done, CRONO_LINE_INSET_LEFT, tile_y);
        // O texto, a descrição e a nota do agente.
        UI_TextStyle text = crono_obj_text(app);
        UI_TextStyle desc = crono_obj_desc(app);
        f32 ty = top;
        UI_NODE(ui, 0, UI_NODE_ABSOLUTE,
                &(UI_Style) {.float_offset = {l->text_x, ty}, .width = ui_fixed(l->text_w)})
        {
            f32 h = app_lines_draw(app, &l->text, &text, 0.0f, CRONO_OBJ_LINE, false);
            if (l->desc.count > 0) {
                UI_NODE(
                    ui, 0, UI_NODE_ABSOLUTE,
                    &(UI_Style) {.float_offset = {0.0f, h + 4.0f}, .width = ui_fixed(l->text_w)})
                {
                    h += 4.0f + app_lines_draw(app, &l->desc, &desc, 0.0f, CRONO_OBJ_DESC, false);
                }
            }
            if (l->notice.height > 0.0f) {
                crono_obj_notice_draw(app, task, &l->notice, 0.0f, h + CRONO_NOTICE_GAP, l->text_w);
            }
        }
        // À direita (ou embaixo do texto, estreito): a caixa de marcar do dono, o contador com − e
        // +, ou a espera do agente com o "Pedir ao agente".
        f32 cy = l->stacked ? top + l->body - CRONO_ITEM_BUTTON * 0.5f : l->height * 0.5f;
        f32 left = l->stacked ? l->text_x : width - CRONO_LINE_INSET_RIGHT - l->controls_w;
        if (task->target == 0 && !task->agent) {
            UI_Style hit = app_place(left, cy - 16.0f, APP_CHECK + 12.0f, 32.0f);
            hit.radius = ui_corners_all(8.0f);
            hit.focus_ring = (UI_FocusRing) {.inside = true, .radius = 8.0f};
            UI_NODE(ui, box_id, UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE, &hit)
            {
                ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_CHECKBOX,
                                                .name = task->text,
                                                .states = done ? (u16) UI_SEM_CHECKED : 0});
                app_checkbox(app, ui_id(ui, S8("caixa")), 6.0f, 16.0f - APP_CHECK * 0.5f, done,
                             box_signal.hovered);
                app_tip(app, box_id, box_signal.hovered, APP_TIP_BELOW, APP_CHECK + 12.0f, 32.0f,
                        6.0f, done ? S8("Feito: clique para desmarcar") : S8("Marcar como feito"),
                        (Str8) {0});
            }
        } else if (task->agent && !done) {
            UI_TextStyle meta = crono_obj_meta(app, app_tone_style(theme, APP_TONE_INFO).text);
            app_icon(app, app->icons[APP_ICON_HOURGLASS], 13.0f, meta.color, left + 6.5f, cy);
            Str8 waiting = S8("Aguardando o agente");
            app_text_fit(app, waiting, &meta, left + 19.0f,
                         app_baseline_center(app, cy - 10.0f, 20.0f, &meta));
            f32 bx = left + 19.0f + app_measure(&meta, waiting) + 16.0f;
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE,
                    &(UI_Style) {.float_offset = {bx, cy - CRONO_ITEM_BUTTON * 0.5f}})
            {
                ask = app_assistant_ask_button(app, key, crono_obj_action(task)).clicked;
            }
        } else if (task->target > 0 && !task->agent) {
            Str8 count = crono_obj_count(app, task);
            UI_TextStyle meta =
                crono_obj_meta(app, done ? app_done_colors(theme).seal_text : theme->text_muted);
            app_text_fit(app, count, &meta, left,
                         app_baseline_center(app, cy - 10.0f, 20.0f, &meta));
            f32 sx = left + app_measure(&meta, count) + 12.0f;
            struct {
                UI_Id id;
                App_IconId icon;
                Str8 name;
                bool enabled;
                i32 delta;
            } steps[2] = {
                {less_id, APP_ICON_MINUS, S8("Menos um"), amount > 0, -1},
                {more_id, APP_ICON_PLUS, S8("Mais um"), amount < 9999, +1},
            };
            for (u32 i = 0; i < 2; i++) {
                UI_Signal signal = ui_signal(ui, steps[i].id);
                UI_Style hit = app_place(sx + (f32) i * 36.0f, cy - 18.0f, 36.0f, 36.0f);
                hit.radius = ui_corners_all(APP_BUTTON_RADIUS);
                hit.focus_ring = (UI_FocusRing) {.inside = true, .radius = APP_BUTTON_RADIUS};
                u32 flags = UI_NODE_ABSOLUTE |
                            (steps[i].enabled ? (u32) (UI_NODE_CLICKABLE | UI_NODE_FOCUSABLE)
                                              : (u32) UI_NODE_DISABLED);
                UI_NODE(ui, steps[i].id, flags, &hit)
                {
                    ui_semantic(ui, &(UI_Semantic) {
                                        .role = UI_ROLE_BUTTON,
                                        .name = str8_fmt(
                                            arena, "%.*s: %.*s", (int) steps[i].name.len,
                                            (const char *) steps[i].name.data, (int) task->text.len,
                                            (const char *) task->text.data),
                                        .states = steps[i].enabled ? 0 : (u16) UI_SEM_DISABLED});
                    bool lit = steps[i].enabled && (signal.hovered || signal.focus_visible);
                    f32 inset = (36.0f - CRONO_OBJ_STEP) * 0.5f;
                    app_outline_rect(app, inset, inset, CRONO_OBJ_STEP, CRONO_OBJ_STEP,
                                     app_alpha(theme->overlay, lit ? APP_ALPHA_HOVER : 0.0f),
                                     steps[i].enabled ? theme->border_strong : theme->border, 8.0f);
                    app_icon(app, app->icons[steps[i].icon], 11.0f,
                             steps[i].enabled ? theme->text : theme->text_faint, 18.0f, 18.0f);
                }
                if (steps[i].enabled && signal.clicked) {
                    amount = task->amount + steps[i].delta;
                }
            }
        }
    }
    if (box_signal.clicked) {
        app_crono_set_task(app, b->day->date, block, index, done ? 0 : 1);
    } else if (amount != task->amount) {
        app_crono_set_task(app, b->day->date, block, index, amount);
    } else if (ask) {
        crono_obj_ask(b, block, task);
    }
}

// Os objetivos do bloco numa caixa, um embaixo do outro, com a divisória entre eles.
static void crono_objectives_box(Crono_Build *b, Db_CronoBlock *block, f32 x, f32 y, f32 width)
{
    App *app = b->app;
    crono_box(app, x, y, width, crono_objectives_height(app, block, width));
    for (u32 i = 0; i < block->task_count; i++) {
        Crono_ObjLayout l = crono_obj_layout(app, block->key, &block->tasks[i], width);
        if (i > 0) {
            crono_box_rule(app, x, y, width);
        }
        crono_objective_row(b, block, i, x, y, width, &l);
        y += l.height;
    }
}

// ---- Simulado ----------------------------------------------------------------------------------

// "35 questões · 3h00 de prova · todo o edital".
static Str8 crono_simulado_meta(App *app, const Db_SimuladoSummary *sim)
{
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    str8_list_push(arena, &parts,
                   app_format_count(arena, sim->question_count, "questão", "questões"));
    if (sim->duration_minutes > 0) {
        Str8 time = app_format_minutes(arena, sim->duration_minutes);
        str8_list_push(arena, &parts,
                       str8_fmt(arena, "%.*s de prova", (int) time.len, (const char *) time.data));
    }
    str8_list_push(arena, &parts, sim->complete ? S8("Prova inteira") : S8("Parte do edital"));
    return str8_list_join(arena, &parts, S8(" · "));
}

// Abre o simulado na aba Simulados (app_open_simulado) com o voltar para este dia.
static void crono_open_simulado(App *app, Str8 key, App_SimuladoOpen what)
{
    app_open_simulado(app, key, what);
    app->sim.open_from_crono = true;
}

// A prova numa linha: o glifo, o título e o apoio (as questões, o tempo e a parte do edital), o
// estado em texto e o botão (Acessar simulado, Continuar simulado cheios; depois da entrega, Ver
// resultado em contorno). Sem as etiquetas em caixa alta.
static void crono_simulado_card(Crono_Build *b, const Db_CronoBlockLinks *links, f32 x, f32 y,
                                f32 width)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    if (links == nullptr || !links->has_simulado) {
        crono_missing(b, CRONO_PREP_SIMULADO, S8("Sem simulado"), CRONO_PREPARING_SIMULADO, x, y,
                      width);
        return;
    }
    const Db_SimuladoSummary *sim = &links->simulado;
    crono_box(app, x, y, width, CRONO_SIM_CARD);
    bool delivered = sim->delivered_count > 0 && sim->open_session == 0;
    Str8 label = sim->open_session != 0 ? S8("Continuar")
                 : delivered            ? S8("Ver resultado")
                                        : S8("Começar");
    Str8 state = sim->open_session != 0 ? S8("Em andamento")
                 : delivered            ? S8("Entregue")
                                        : (Str8) {0};
    UI_Id id = ui_id(ui, S8("simulado"));
    if (crono_tour_block(b)) {
        app_anchor_node(app, APP_ANCHOR_CRONO_GO, id);
    }
    if (crono_work_line(app, id, APP_ICON_COUNT, false, sim->title, crono_simulado_meta(app, sim),
                        state, theme->text_muted, label, !delivered, x + CRONO_LINE_INSET_LEFT, y,
                        width - CRONO_LINE_INSET_LEFT - CRONO_LINE_INSET_RIGHT, CRONO_SIM_CARD)) {
        // Começar leva ao cartão do simulado, de onde o dono começa a prova; Continuar retoma a
        // sessão aberta.
        crono_open_simulado(app, sim->key,
                            delivered                ? APP_SIMULADO_RESULTADO
                            : sim->open_session != 0 ? APP_SIMULADO_PROVA
                                                     : APP_SIMULADO_CARTAO);
    }
}

// A revisão do simulado: depois da entrega, "Revisar" abre a correção da última sessão; antes,
// o estado diz "Depois da entrega".
static void crono_simulado_review(Crono_Build *b, const Db_CronoBlockLinks *links, f32 x, f32 y,
                                  f32 width)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool ready = links != nullptr && links->has_simulado && links->simulado_session != 0;
    crono_box(app, x, y, width, CRONO_SIM_REVIEW);
    if (crono_work_line(app, ui_id(ui, S8("simulado-revisao")), APP_ICON_COUNT, false,
                        S8("Revisão do simulado"),
                        S8("Todas as questões: acertos, erros e dúvidas"),
                        ready ? (Str8) {0} : S8("Depois da entrega"), theme->text_muted,
                        ready ? S8("Revisar") : (Str8) {0}, false, x + CRONO_LINE_INSET_LEFT, y,
                        width - CRONO_LINE_INSET_LEFT - CRONO_LINE_INSET_RIGHT, CRONO_SIM_REVIEW) &&
        ready) {
        crono_open_simulado(app, links->simulado.key, APP_SIMULADO_CORRECAO);
    }
}
