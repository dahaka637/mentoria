// app_vitrine.c — a vitrine dos componentes: uma página com cada peça do app sozinha, nos estados
// dela lado a lado (em repouso, com o mouse em cima, pressionada, com o foco do teclado,
// desabilitada; ligada e desligada; com erro), pelos mesmos widgets das telas, com os estados
// forçados (ui_force_signal). Só para as capturas: o headless a abre com --vitrine
// (app_show_showcase); o app de verdade não a mostra.

#define VIT_LABEL_W 168.0f // a coluna do nome da peça
#define VIT_CELL_W  168.0f // cada estado
#define VIT_ROW_H   64.0f

typedef enum : u8 {
    VIT_REST,
    VIT_HOVER,
    VIT_PRESSED,
    VIT_FOCUS,
    VIT_DISABLED,
    VIT_STATE_COUNT,
} Vit_State;

static const char *const VIT_STATE_NAMES[VIT_STATE_COUNT] = {
    "Repouso", "Mouse em cima", "Pressionado", "Foco do teclado", "Desabilitado",
};

// O estado forçado de `id` para a célula `state` (o desabilitado é de quem constrói).
static void vit_force(App *app, UI_Id id, Vit_State state)
{
    UI_Signal s = {0};
    s.hovered = state == VIT_HOVER || state == VIT_PRESSED;
    s.pressed = state == VIT_PRESSED;
    s.focus_visible = state == VIT_FOCUS;
    if (s.hovered || s.pressed || s.focus_visible) {
        ui_force_signal(app->ui, id, s);
    }
}

// Uma linha da vitrine: o nome à esquerda e as células, cada uma `VIT_CELL_W` de largura, com o
// conteúdo posto por `cell` (em coordenadas da célula).
typedef void (*Vit_Cell)(App *app, UI_Id id, u32 column, f32 width, f32 height);

static void vit_row(App *app, const char *name, const char *key, u32 columns, Vit_Cell cell)
{
    UI_State *ui = app->ui;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {.width = ui_grow(1.0f),
                         .height = ui_fixed(VIT_ROW_H),
                         .direction = UI_DIRECTION_ROW,
                         .align_y = UI_ALIGN_CENTER})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(VIT_LABEL_W)})
        {
            UI_TextStyle label = app->text.row_label;
            label.color = app->theme->text_muted;
            ui_text(ui, str8_cstr(name), &label);
        }
        for (u32 c = 0; c < columns; c++) {
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_fixed(VIT_CELL_W),
                                 .height = ui_fixed(VIT_ROW_H),
                                 .align_y = UI_ALIGN_CENTER})
            {
                cell(app, ui_id_index(ui, str8_cstr(key), c), c, VIT_CELL_W, VIT_ROW_H);
            }
        }
    }
}

// O cabeçalho das colunas: os nomes dos estados (ou dos casos).
static void vit_columns(App *app, const char *const *names, u32 count)
{
    UI_State *ui = app->ui;
    UI_NODE(ui, 0, 0,
            &(UI_Style) {
                .width = ui_grow(1.0f), .height = ui_fixed(28.0f), .direction = UI_DIRECTION_ROW})
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(VIT_LABEL_W)}) {}
        UI_TextStyle style =
            app_text_style(app->fonts.medium, APP_TYPE_CAPTION, app->theme->text_faint);
        for (u32 c = 0; c < count; c++) {
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(VIT_CELL_W)})
            {
                ui_text(ui, str8_cstr(names[c]), &style);
            }
        }
    }
}

// ---- As células ---------------------------------------------------------------------------------

static void vit_button(App *app, UI_Id id, Vit_State state, App_ButtonKind kind, Str8 label,
                       App_IconId icon)
{
    vit_force(app, id, state);
    f32 w = app_measure(&app->text.button, label) + 32.0f + 18.0f;
    App_Button button = {
        .kind = kind,
        .icon = app->icons[icon],
        .icon_size = 13.0f,
        .label = label,
        .text = &app->text.button,
        .box = {.width = ui_fixed(w), .height = ui_fixed(APP_BUTTON_HEIGHT)},
        .flags = state == VIT_DISABLED ? UI_NODE_DISABLED : 0u,
    };
    button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
    (void) app_button(app, id, &button);
}

static void vit_primary(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) w, (void) h;
    vit_button(app, id, (Vit_State) c, APP_BUTTON_PRIMARY, S8("Salvar"), APP_ICON_CHECK);
}
static void vit_secondary(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) w, (void) h;
    vit_button(app, id, (Vit_State) c, APP_BUTTON_SECONDARY, S8("Cadastrar"), APP_ICON_PLUS);
}
static void vit_ghost(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) w, (void) h;
    vit_button(app, id, (Vit_State) c, APP_BUTTON_GHOST, S8("Voltar"), APP_ICON_ARROW_LEFT);
}
static void vit_danger(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) w, (void) h;
    vit_button(app, id, (Vit_State) c, APP_BUTTON_DANGER, S8("Excluir"), APP_ICON_TRASH_CAN);
}

// O botão só de ícone, com a dica que aparece com o mouse em cima.
static void vit_icon_button(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) w, (void) h;
    Vit_State state = (Vit_State) c;
    vit_force(app, id, state);
    App_Button button = {
        .kind = APP_BUTTON_GHOST,
        .icon = app->icons[APP_ICON_PEN],
        .icon_size = 13.0f,
        .box = {.width = ui_fixed(32.0f), .height = ui_fixed(32.0f)},
        .flags = state == VIT_DISABLED ? UI_NODE_DISABLED : 0u,
        .tip = S8("Editar"),
        .tip_hint = S8("E"),
    };
    button.box.radius = ui_corners_all(8.0f);
    (void) app_button(app, id, &button);
}

// O campo de texto: o vazio com a dica, e o preenchido nos estados e com erro.
static void vit_field(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) h;
    App_Showcase *v = app->showcase;
    Vit_State state = (Vit_State) c;
    vit_force(app, id, state);
    App_TextField field = {
        .placeholder = S8("Buscar materiais"),
        .width = w - 16.0f,
        .disabled = state == VIT_DISABLED,
    };
    (void) app_text_field(app, id, &v->fields[c], &field);
}

static void vit_field_cases(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) h;
    App_Showcase *v = app->showcase;
    App_TextField field = {
        .placeholder = S8("Nome do material"),
        .width = w - 16.0f,
        .error = c == 1,
    };
    (void) app_text_field(app, id, &v->filled[c], &field);
}

static void vit_switch(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) w;
    // Desligado, ligado, e os dois com o mouse em cima e com o foco.
    static const Vit_State STATES[] = {VIT_REST, VIT_REST, VIT_HOVER, VIT_FOCUS};
    vit_force(app, id, STATES[c]);
    (void) app_switch(app, id, S8("Mostrar desempenho"), 0.0f, h * 0.5f - 10.0f, c % 2 == 1);
}

static void vit_checkbox(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) w;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(APP_CHECK), .height = ui_fixed(h)})
    {
        app_checkbox(app, id, 0.0f, h * 0.5f - APP_CHECK * 0.5f, c >= 2, c == 1 || c == 3);
    }
}

static void vit_progress(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    static const f32 FRACTIONS[] = {0.0f, 0.35f, 1.0f, 0.6f};
    Color color = c == 3 ? app->theme->info : app->theme->accent;
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(w - 24.0f), .height = ui_fixed(h)})
    {
        app_progress_bar(app, id, 0.0f, h * 0.5f - 3.0f, w - 24.0f, 6.0f, FRACTIONS[c], color);
    }
}

static void vit_tile(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) id, (void) w;
    const App_Theme *t = app->theme;
    Color tones[] = {t->text_muted, t->info, t->accent, t->warn};
    App_IconId icons[] = {APP_ICON_FILE_LINES, APP_ICON_COMPASS, APP_ICON_CIRCLE_CHECK,
                          APP_ICON_TRIANGLE_EXCLAMATION};
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(44.0f), .height = ui_fixed(h)})
    {
        app_icon_tile(app, app->icons[icons[c]], 0.0f, h * 0.5f - 22.0f, 44.0f, 18.0f, tones[c]);
    }
}

// O estado do estudo de um tópico, como na árvore do Edital (materia.c): o marcador e o texto.
static void vit_study(App *app, UI_Id id, u32 c, f32 w, f32 h)
{
    (void) id;
    Db_Item item = {.done = c == 2,
                    .voltas = c == 2 ? 1u : 0u,
                    .volta_now = c == 1 ? 1u : 0u,
                    .parts_done = c == 1 ? 2u : 0u,
                    .parts_total = c == 1 ? 5u : 0u};
    UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_fixed(w - 8.0f), .height = ui_fixed(h)})
    {
        materia_marker(app, &item, 8.0f, h * 0.5f);
        (void) materia_leaf_pill(app, &item, w - 16.0f, h * 0.5f);
    }
}

// ---- A página -----------------------------------------------------------------------------------

static void app_showcase_build(App *app)
{
    App_Showcase *v = app->showcase;
    if (!v->ready) {
        for (u32 i = 0; i < ARRAY_COUNT(v->fields); i++) {
            ui_text_edit_init(&v->fields[i], app->arena, 200u, false);
        }
        for (u32 i = 0; i < ARRAY_COUNT(v->filled); i++) {
            ui_text_edit_init(&v->filled[i], app->arena, 200u, false);
            ui_text_edit_set(&v->filled[i], S8("Lei 14.133 comentada"));
        }
        ui_text_edit_set(&v->fields[VIT_FOCUS], S8("crase"));
        v->ready = true;
    }
    f32 width = app->layout.column;
    app_page_header(app, S8("Vitrine dos componentes"),
                    S8("Cada peça do app sozinha, nos estados dela"), nullptr);
    app_space_y(app, 24.0f);

    app_section_header(app, width, S8("Botões"), S8("primário, secundário, fantasma e perigo"));
    vit_columns(app, VIT_STATE_NAMES, VIT_STATE_COUNT);
    vit_row(app, "Primário", "vit-primario", VIT_STATE_COUNT, vit_primary);
    vit_row(app, "Secundário", "vit-secundario", VIT_STATE_COUNT, vit_secondary);
    vit_row(app, "Fantasma", "vit-fantasma", VIT_STATE_COUNT, vit_ghost);
    vit_row(app, "Perigo", "vit-perigo", VIT_STATE_COUNT, vit_danger);
    vit_row(app, "Ícone com dica", "vit-icone", VIT_STATE_COUNT, vit_icon_button);
    app_space_y(app, 24.0f);

    app_section_header(app, width, S8("Campos"), S8("o texto, a dica e o erro"));
    vit_columns(app, VIT_STATE_NAMES, VIT_STATE_COUNT);
    vit_row(app, "Campo de texto", "vit-campo", VIT_STATE_COUNT, vit_field);
    static const char *const FIELD_CASES[] = {"Preenchido", "Com erro"};
    vit_columns(app, FIELD_CASES, 2);
    vit_row(app, "Campo preenchido", "vit-preenchido", 2, vit_field_cases);
    app_space_y(app, 24.0f);

    app_section_header(app, width, S8("Escolhas"), S8("o interruptor e a caixa de marcar"));
    static const char *const SWITCH_CASES[] = {"Desligado", "Ligado", "Mouse em cima",
                                               "Foco do teclado"};
    vit_columns(app, SWITCH_CASES, 4);
    vit_row(app, "Interruptor", "vit-interruptor", 4, vit_switch);
    static const char *const CHECK_CASES[] = {"Vazia", "Vazia, mouse em cima", "Marcada",
                                              "Marcada, mouse em cima"};
    vit_columns(app, CHECK_CASES, 4);
    vit_row(app, "Caixa de marcar", "vit-caixa", 4, vit_checkbox);
    app_space_y(app, 24.0f);

    app_section_header(app, width, S8("Andamento e estado"),
                       S8("as barras, os ladrilhos e o estudo"));
    static const char *const BAR_CASES[] = {"Vazia", "35 %", "Completa", "Sálvia, 60 %"};
    vit_columns(app, BAR_CASES, 4);
    vit_row(app, "Barra de progresso", "vit-barra", 4, vit_progress);
    static const char *const TILE_CASES[] = {"Neutro", "Sálvia (info)", "Verde (feito)",
                                             "Âmbar (alerta)"};
    vit_columns(app, TILE_CASES, 4);
    vit_row(app, "Ladrilho do ícone", "vit-ladrilho", 4, vit_tile);
    static const char *const STUDY_CASES[] = {"Não estudado", "Em progresso", "Estudado"};
    vit_columns(app, STUDY_CASES, 3);
    vit_row(app, "Estudo do tópico", "vit-estudo", 3, vit_study);
    app_space_y(app, 24.0f);

    app_section_header(app, width, S8("Estado vazio"), S8("o bloco das telas sem conteúdo"));
    app_space_y(app, 16.0f);
    (void) app_empty_block(app, S8("Nenhum material ainda"),
                           S8("Os materiais que o agente indicar aparecem aqui, por matéria."),
                           app->icons[APP_ICON_PLUS], S8("Cadastrar material"));
}

void app_show_showcase(App *app)
{
    ASSERT(app != nullptr);
    if (app->showcase == nullptr) {
        app->showcase = PUSH_STRUCT(app->arena, App_Showcase);
    }
    app->state.screen =
        APP_SCREEN_CRONOGRAMA; // a moldura de uma tela qualquer; o conteúdo é a vitrine
}
