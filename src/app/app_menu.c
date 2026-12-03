// app_menu.c — o menu de contexto do texto (docs/design-visual.md, "Menu de contexto"): o clique
// direito sobre um documento (a leitura de uma nota, o enunciado de uma questão, o documento
// solto), sobre a leitura da folha de uma discursiva ou sobre um tópico do Edital abre, no ponto do
// clique, um popover com Copiar e Selecionar tudo e, na leitura de uma nota, Copiar a nota em
// Markdown, Marcar como revisada e Favoritar. Cada linha tem o ícone, o rótulo e o atalho; a
// desabilitada (Copiar sem seleção) fica apagada. Fecha no clique fora, no Esc, ao escolher, ao
// trocar de tela ou quando o documento sai da tela. Teclado: ↑ ↓ Home End andam entre as linhas
// habilitadas, Enter e Espaço escolhem.

static constexpr f32 APP_CONTEXT_WIDTH = 288.0f;
static constexpr f32 APP_CONTEXT_ROW = 36.0f;
static constexpr f32 APP_CONTEXT_PAD = 6.0f;  // da borda às linhas
static constexpr f32 APP_CONTEXT_SEP = 11.0f; // a divisória entre os grupos

typedef struct App_MenuItem {
    App_MenuAction action;
    App_IconId icon;
    Str8 label;
    Str8 hint; // o atalho à direita; vazio = nenhum
    bool enabled;
    bool separated; // uma divisória antes da linha
} App_MenuItem;

// O documento do menu, se ainda está na tela (desenhado no quadro anterior).
static App_Doc *app_menu_doc(const App *app)
{
    for (u32 d = 0; d < app->doc_view_count; d++) {
        if (app->doc_views[d]->id == app->menu.doc) {
            return app->doc_views[d];
        }
    }
    return nullptr;
}

// O menu foi aberto sobre a leitura da folha de uma discursiva, ainda na tela (Copiar e
// Selecionar tudo, sobre a resposta).
static bool app_menu_on_sheet(const App *app)
{
    return app->menu.doc == disc_reader_text_id() && app->disc.sheet_shown;
}

// O tópico do Edital sob o menu (a linha dele na tabela de linhas, App.rows); nullptr se o menu
// não é de um tópico ou ele saiu da tela.
static Db_Item *app_menu_item(const App *app)
{
    const App_Menu *menu = &app->menu;
    if (menu->item_len == 0) {
        return nullptr;
    }
    Str8 key = str8(menu->item, menu->item_len);
    for (u32 i = 0; i < app->row_count; i++) {
        if (app->rows[i].item != nullptr && str8_equal(app->rows[i].item->key, key)) {
            return app->rows[i].item;
        }
    }
    return nullptr;
}

// As linhas do menu de um tópico do Edital: só o que ele tem, com quantos (as notas ligadas a ele,
// os materiais dele, as questões do acervo nele e abaixo). Devolve quantas (0: o tópico não tem
// menu).
static u32 app_menu_item_entries(App *app, const Db_Item *item, App_MenuItem out[5])
{
    const Db_ItemStudy *study = item != nullptr ? app_study_of(app, item->key) : nullptr;
    if (study == nullptr) {
        return 0;
    }
    u32 count = 0;
    if (study->own_notes > 0) {
        out[count++] = (App_MenuItem) {APP_MENU_ITEM_NOTES,
                                       APP_ICON_FILE_LINES,
                                       S8("Ver as notas"),
                                       str8_fmt(app->frame_arena, "%u", study->own_notes),
                                       true,
                                       false};
    }
    if (study->materials > 0) {
        out[count++] = (App_MenuItem) {APP_MENU_ITEM_MATERIALS,
                                       APP_ICON_FOLDER_OPEN,
                                       S8("Ver os materiais"),
                                       str8_fmt(app->frame_arena, "%u", study->materials),
                                       true,
                                       false};
    }
    if (study->questions > 0) {
        out[count++] = (App_MenuItem) {APP_MENU_ITEM_QUESTIONS,
                                       APP_ICON_RECTANGLE_LIST,
                                       S8("Ver as questões"),
                                       str8_fmt(app->frame_arena, "%u", study->questions),
                                       true,
                                       false};
    }
    return count;
}

// O menu de um tópico do Edital em `at` (px): o clique direito na linha, ou o clique (ou Enter)
// num tópico fora do modo de edição. false (nada abre) se ele não tem notas, materiais nem
// questões.
static bool app_menu_open_item(App *app, const Db_Item *item, V2 at)
{
    App_MenuItem items[5];
    if (item == nullptr || item->key.len > sizeof(app->menu.item) ||
        app_menu_item_entries(app, item, items) == 0) {
        return false;
    }
    app->menu = (App_Menu) {
        .open = true,
        .at = at,
        .view = app_view_code(&app->state),
        .active = -1,
        .serial = app->menu.serial + 1u,
        .item_len = (u16) item->key.len,
    };
    memcpy(app->menu.item, item->key.data, item->key.len);
    app_request_frame(app);
    return true;
}

// As linhas do menu aberto: as do tópico ou as do documento (`doc`; nullptr: a folha).
static u32 app_menu_entries(App *app, const App_Doc *doc, App_MenuItem out[5]);

// O menu foi aberto sobre o texto da nota que a aba Notas lê agora.
static bool app_menu_on_note(const App *app, const App_Doc *doc)
{
    const App_Notes *n = &app->notes;
    return doc != nullptr && app->state.screen == APP_SCREEN_NOTAS && app->state.note >= 0 &&
           n->open == app->state.note && n->doc == doc;
}

// As linhas do menu para o documento `doc`, em `out` (até 5). Devolve quantas.
static u32 app_menu_items(const App *app, const App_Doc *doc, App_MenuItem out[5])
{
    u32 count = 0;
    bool selection = doc != nullptr ? app->doc_sel == doc && app_doc_has_selection(doc)
                                    : disc_sel_any(&app->disc);
    out[count++] =
        (App_MenuItem) {APP_MENU_COPY, APP_ICON_COPY, S8("Copiar"), S8("Ctrl C"), selection, false};
    out[count++] = (App_MenuItem) {
        APP_MENU_SELECT_ALL, APP_ICON_I_CURSOR, S8("Selecionar tudo"), S8("Ctrl A"), true, false};
    if (app_menu_on_note(app, doc)) {
        const Db_NoteSummary *note = &app->notes.note.summary;
        bool favorite = note->favorite_at.len > 0;
        out[count++] = (App_MenuItem) {APP_MENU_COPY_MARKDOWN,
                                       APP_ICON_FILE_CODE,
                                       S8("Copiar a nota em Markdown"),
                                       (Str8) {0},
                                       true,
                                       true};
        bool today = notes_reviewed_today_current(app, note);
        out[count++] =
            (App_MenuItem) {APP_MENU_REVIEW,
                            today ? APP_ICON_UNDO : APP_ICON_CHECK,
                            today ? S8("Desmarcar a revisão de hoje") : S8("Marcar como revisada"),
                            (Str8) {0},
                            true,
                            true};
        out[count++] = (App_MenuItem) {APP_MENU_FAVORITE,
                                       favorite ? APP_ICON_STAR_SOLID : APP_ICON_STAR,
                                       favorite ? S8("Tirar das favoritas") : S8("Favoritar"),
                                       (Str8) {0},
                                       true,
                                       false};
    }
    return count;
}

static void app_menu_close(App *app)
{
    app->menu.open = false;
    app->menu.active = -1;
    app_request_frame(app);
}

// O clique direito em `p` (px): abre o menu se ele caiu sobre o texto de um documento. Devolve
// true se abriu (o clique foi usado).
static bool app_menu_open_at(App *app, V2 p)
{
    for (u32 d = 0; d < app->doc_view_count; d++) {
        const App_Doc *doc = app->doc_views[d];
        Rect rect = ui_rect(app->ui, doc->id);
        if (!rect_is_empty(rect) && rect_contains(rect, p)) {
            app->menu = (App_Menu) {
                .open = true,
                .at = p,
                .doc = doc->id,
                .view = app_view_code(&app->state),
                .active = -1,
                .serial = app->menu.serial + 1u,
            };
            app_request_frame(app);
            return true;
        }
    }
    if (app->state.screen == APP_SCREEN_EDITAL) {
        // Um tópico do Edital (a linha dele): o menu do que ele tem.
        for (u32 i = 0; i < app->row_count; i++) {
            const App_TreeRow *row = &app->rows[i];
            Rect rect = row->navigable ? ui_rect(app->ui, row->id) : (Rect) {0};
            if (row->item != nullptr && !rect_is_empty(rect) && rect_contains(rect, p)) {
                return app_menu_open_item(app, row->item, p);
            }
        }
    }
    Rect sheet = app->disc.sheet_shown ? ui_rect(app->ui, disc_reader_text_id()) : (Rect) {0};
    if (!rect_is_empty(sheet) && rect_contains(sheet, p)) {
        app->menu = (App_Menu) {
            .open = true,
            .at = p,
            .doc = disc_reader_text_id(),
            .view = app_view_code(&app->state),
            .active = -1,
            .serial = app->menu.serial + 1u,
        };
        app_request_frame(app);
        return true;
    }
    return false;
}

static u32 app_menu_entries(App *app, const App_Doc *doc, App_MenuItem out[5])
{
    const Db_Item *item = app_menu_item(app);
    return item != nullptr ? app_menu_item_entries(app, item, out) : app_menu_items(app, doc, out);
}

// Faz o que a linha pede e fecha o menu.
static void app_menu_run(App *app, App_Doc *doc, App_MenuAction action)
{
    switch (action) {
    case APP_MENU_ITEM_NOTES:
    case APP_MENU_ITEM_MATERIALS:
    case APP_MENU_ITEM_QUESTIONS:
        // A navegação fica para o começo do quadro seguinte (app_menu_go).
        app->menu.go = action;
        app->menu.go_len = app->menu.item_len;
        memcpy(app->menu.go_item, app->menu.item, app->menu.item_len);
        break;
    case APP_MENU_COPY:
        (void) (doc != nullptr ? app_doc_copy(app) : disc_sheet_copy(app));
        break;
    case APP_MENU_SELECT_ALL:
        (void) (doc != nullptr ? app_doc_select_document(app, doc)
                               : disc_sheet_select_all(app, false));
        break;
    case APP_MENU_COPY_MARKDOWN:
        app->doc_clip = str8_copy(app->frame_arena, app->notes.note.markdown);
        break;
    case APP_MENU_REVIEW:
        if (notes_reviewed_today_current(app, &app->notes.note.summary)) {
            notes_unmark_today(app);
        } else {
            notes_mark_reviewed(app);
        }
        break;
    case APP_MENU_FAVORITE:
        notes_set_favorite(app, app->notes.note.summary.key,
                           app->notes.note.summary.favorite_at.len == 0);
        break;
    }
    app_menu_close(app);
}

// A linha escolhida no menu de um tópico, no começo do quadro (antes da entrada e da construção):
// as notas dele, os materiais, as questões. O tópico que saiu do edital: nada.
static void app_menu_go(App *app)
{
    App_Menu *menu = &app->menu;
    if (menu->go_len == 0) {
        return;
    }
    Db_Item *item =
        app_item_by_key(app, str8_copy(app->frame_arena, str8(menu->go_item, menu->go_len)));
    App_MenuAction go = menu->go;
    menu->go_len = 0;
    if (item == nullptr) {
        return;
    }
    switch (go) {
    case APP_MENU_ITEM_NOTES:
        notes_open_about(app, item->key, item->name);
        break;
    case APP_MENU_ITEM_MATERIALS:
        app_mat_open_item(app, item->key);
        break;
    case APP_MENU_ITEM_QUESTIONS:
        quest_open_item(app, item->key);
        break;
    default:
        break;
    }
    app_request_frame(app);
}

// A próxima linha habilitada a partir de `from` no sentido `dir` (com volta); -1 se nenhuma.
static i32 app_menu_step(const App_MenuItem *items, u32 count, i32 from, i32 dir)
{
    for (u32 k = 1; k <= count; k++) {
        i32 i = ((from + dir * (i32) k) % (i32) count + (i32) count) % (i32) count;
        if (items[i].enabled) {
            return i;
        }
    }
    return -1;
}

// As teclas com o menu aberto (antes de tudo). Devolve true se usou; outra tecla fecha o menu e
// segue adiante.
static bool app_menu_key(App *app, const InputEvent *event)
{
    App_Doc *doc = app_menu_doc(app);
    if (doc == nullptr && app_menu_item(app) == nullptr && !app_menu_on_sheet(app)) {
        app_menu_close(app);
        return false;
    }
    App_MenuItem items[5];
    u32 count = app_menu_entries(app, doc, items);
    App_Menu *menu = &app->menu;
    switch (event->key) {
    case KEY_UP:
        menu->active = app_menu_step(items, count, menu->active < 0 ? 0 : menu->active, -1);
        break;
    case KEY_DOWN:
        menu->active = app_menu_step(items, count, menu->active < 0 ? -1 : menu->active, 1);
        break;
    case KEY_HOME:
        menu->active = app_menu_step(items, count, -1, 1);
        break;
    case KEY_END:
        menu->active = app_menu_step(items, count, 0, -1);
        break;
    case KEY_ENTER:
    case KEY_SPACE:
        if (menu->active >= 0 && items[menu->active].enabled) {
            app_menu_run(app, doc, items[menu->active].action);
        }
        break;
    case KEY_ESCAPE:
        app_menu_close(app);
        break;
    default:
        app_menu_close(app);
        return false;
    }
    app_request_frame(app);
    return true;
}

// O menu aberto, por cima de tudo (chamado pelo shell depois do conteúdo).
static void app_menu_build(App *app)
{
    App_Menu *menu = &app->menu;
    if (!menu->open) {
        return;
    }
    App_Doc *doc = app_menu_doc(app);
    bool target = doc != nullptr || app_menu_item(app) != nullptr || app_menu_on_sheet(app);
    if (!target || menu->view != app_view_code(&app->state)) {
        app_menu_close(app);
        return;
    }
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_MenuItem items[5];
    u32 count = app_menu_entries(app, doc, items);
    if (count == 0) {
        app_menu_close(app);
        return;
    }
    f32 height = 2.0f * APP_CONTEXT_PAD;
    for (u32 i = 0; i < count; i++) {
        height += APP_CONTEXT_ROW + (items[i].separated ? APP_CONTEXT_SEP : 0.0f);
    }
    UI_Id id = ui_id_index(ui, S8("menu-contexto"), menu->serial);
    f32 shown = ui_anim_f32_from(ui, id, APP_PROP_ENTER, 0.0f, 1.0f, ui_motion(UI_DURATION_FAST));
    UI_PopoverStyle style = {
        .box =
            {
                .width = ui_fixed(APP_CONTEXT_WIDTH),
                .height = ui_fixed(height),
                .direction = UI_DIRECTION_COLUMN,
                .padding = {APP_CONTEXT_PAD, APP_CONTEXT_PAD, APP_CONTEXT_PAD, APP_CONTEXT_PAD},
                .background = theme->card, // a superfície das listas suspensas: o texto é o do tema
                .border_color = theme->border_strong,
                .border_width = 1.0f,
                .radius = ui_corners_all(12.0f),
            },
        .anchor = {menu->at.x, menu->at.y, menu->at.x + 1.0f, menu->at.y + 1.0f},
        .gap = 2.0f,
        .margin = 8.0f,
        .opacity = shown,
        .offset_y = -4.0f * (1.0f - shown),
    };
    UI_PopoverSignal signal = ui_popover_begin(ui, id, &style);
    i32 run = -1;
    for (u32 i = 0; i < count; i++) {
        const App_MenuItem *item = &items[i];
        if (item->separated) {
            UI_NODE(ui, 0, 0,
                    &(UI_Style) {.width = ui_grow(1.0f), .height = ui_fixed(APP_CONTEXT_SEP)})
            {
                app_rect(app, 8.0f, APP_CONTEXT_SEP * 0.5f,
                         APP_CONTEXT_WIDTH - 2.0f * APP_CONTEXT_PAD - 16.0f, 1.0f,
                         app_alpha(theme->overlay, theme->dark ? 0.10f : 0.12f), 0.0f);
            }
        }
        UI_Id row_id = ui_id_index(ui, S8("menu-linha"), i);
        UI_Signal row = ui_signal(ui, row_id);
        if (row.hovered && item->enabled && menu->active != (i32) i) {
            menu->active = (i32) i;
        }
        bool active = menu->active == (i32) i && item->enabled;
        UI_Style box = {
            .width = ui_grow(1.0f),
            .height = ui_fixed(APP_CONTEXT_ROW),
            .radius = ui_corners_all(8.0f),
            .background = ui_anim_color(ui, row_id, APP_PROP_BACKGROUND,
                                        app_alpha(theme->overlay, active ? 0.07f : 0.0f),
                                        app_hover_motion(active)),
        };
        UI_NODE(ui, row_id, item->enabled ? UI_NODE_CLICKABLE : 0u, &box)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_MENUITEM,
                                            .name = item->label,
                                            .description = item->hint,
                                            .states = item->enabled ? 0 : (u16) UI_SEM_DISABLED});
            Color ink = item->enabled ? theme->text : theme->text_faint;
            Color icon = !item->enabled ? theme->text_faint
                         : item->action == APP_MENU_FAVORITE && item->icon == APP_ICON_STAR_SOLID
                             ? theme->warn
                             : (active ? theme->text : theme->text_muted);
            app_icon(app, app->icons[item->icon], 13.0f, icon, 20.0f, APP_CONTEXT_ROW * 0.5f);
            UI_TextStyle label = app->text.button_small;
            label.color = ink;
            f32 base = app_baseline_center(app, 0.0f, APP_CONTEXT_ROW, &label);
            app_text_fit(app, item->label, &label, 40.0f, base);
            if (item->hint.len > 0) {
                UI_TextStyle hint = app->text.shortcut;
                hint.color = item->enabled ? theme->text_muted : theme->text_faint;
                f32 width = app_measure(&hint, item->hint);
                app_text_fit(app, item->hint, &hint,
                             APP_CONTEXT_WIDTH - 2.0f * APP_CONTEXT_PAD - 14.0f - width,
                             app_baseline_center(app, 0.0f, APP_CONTEXT_ROW, &hint));
            }
        }
        if (row.clicked && item->enabled) {
            run = (i32) i;
        }
    }
    ui_popover_end(ui);
    if (run >= 0) {
        app_menu_run(app, doc, items[run].action);
    } else if (signal.dismissed || signal.escape) {
        app_menu_close(app);
    }
}
