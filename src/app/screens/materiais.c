// materiais.c — a aba Materiais (docs/design-visual.md, "Materiais"): uma página, como o Edital. O
// cabeçalho com a busca, o "Cadastrar material" e o progresso geral; as matérias do cargo em
// cartões (app_cartao.c: o ícone na cor dela, "7 tópicos · 31 materiais · 9h24", a barra e a
// porcentagem). A matéria abre no lugar, dentro do cartão, várias ao mesmo tempo
// (App_Materia.mat_open; a carga de cada uma numa vaga, App_MatLoad): os grupos (o assunto do
// edital; "Geral" para o que é da matéria inteira), sem caixa, separados pela divisória, cada um
// com o andamento, a duração e "3 de 8"; aberto, as linhas de material: prévia, título, de onde
// vem, descrição, Estudado e Acessar; o lápis abre o popup em Editar (material_popup.c). Os dados
// vêm do banco (app_material.c); nada de material no código.
//
// As matérias abertas são uma tabela de linhas (App_MatRow, cada uma com a matéria dela, na ordem
// dos cartões) montada no começo da construção, antes de tudo, com os ids tirados das chaves: os
// cliques e o teclado resolvem sobre ela, e o quadro
// inteiro já sai com o estado novo (como a árvore do Edital). O teclado é o de uma "treegrid": uma
// parada de Tab só, setas entre as linhas (e, nas pontas, os cartões), → entra nos controles da
// linha (lápis, Estudado, Acessar).

// Medidas da aba (dp; as do Edital estão em app_theme.c).
// A linha do material tem altura constante (a lista virtual não mede): o texto cabe em 92 dp em
// qualquer combinação (o título em até três linhas, a descrição nas que sobram); com as ações numa
// faixa embaixo (o estreito), mais 8 + 36.
#define MAT_TOPIC_HEIGHT 32.0f // o subtítulo de tópico numa linha (18 a mais com duas)
#define MAT_ADD_HEIGHT   36.0f

// ---- Textos ------------------------------------------------------------------------------------

// O subtítulo: o tempo que falta estudar e os materiais sem duração, "9 h 49 min para estudar · 7
// sem duração" (a contagem de estudados fica no progresso à direita: ela aparecia duas vezes); tudo
// estudado, "Todos estudados"; vazio sem material.
static Str8 mat_subtitle(App *app, u32 studied, u32 total, i64 remaining, u32 without)
{
    Arena *arena = app->frame_arena;
    if (total == 0) {
        return (Str8) {0};
    }
    Str8List parts = {0};
    if (remaining > 0) {
        Str8 left = app_mat_format_duration(arena, remaining);
        str8_list_push(
            arena, &parts,
            str8_fmt(arena, "%.*s para estudar", (int) left.len, (const char *) left.data));
    } else if (studied == total) {
        str8_list_push(arena, &parts, total == 1 ? S8("Estudado") : S8("Todos estudados"));
    }
    if (without > 0) { // o material sem duração não entra na conta do que falta
        str8_list_push(arena, &parts, str8_fmt(arena, "%u sem duração", without));
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

// Meta de um cartão: "7 assuntos · 31 materiais" e (completa) a duração total conhecida, "· 9 h 24
// min"; sem material, "Nenhum material".
static Str8 mat_card_meta(App *app, const Db_MaterialSummary *summary, bool full)
{
    Arena *arena = app->frame_arena;
    if (summary == nullptr || summary->materials == 0) {
        return S8("Nenhum material");
    }
    Str8List parts = {0};
    if (summary->items > 0) { // os grupos (assuntos) com material, fora o Geral: v_material_materia
        str8_list_push(arena, &parts,
                       app_format_count(arena, summary->items, "assunto", "assuntos"));
    }
    str8_list_push(arena, &parts,
                   app_format_count(arena, summary->materials, "material", "materiais"));
    if (full && summary->seconds > 0) {
        str8_list_push(arena, &parts, app_mat_format_duration(arena, summary->seconds));
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

// ---- Cabeçalho ---------------------------------------------------------------------------------

// Largura do botão "Cadastrar material" (secundário de 36: plus 12 + 8 + o rótulo, folga 16).
static f32 mat_add_width(const App *app)
{
    return 16.0f + 12.0f + 8.0f + app_measure(&app->text.button_small, S8("Cadastrar material")) +
           16.0f;
}

// O cabeçalho da página (app_list_header_begin): "Materiais" e o subtítulo (vazio = nenhum); à
// direita, com `search`, a busca e, com o edital, o "Cadastrar material"; com a busca, o progresso
// geral ("10 de 21 materiais estudados" e a barra). `query` recebe o texto aparado da busca.
// Devolve true no clique do botão.
static bool mat_header(App *app, Str8 subtitle, bool search, u32 studied, u32 total, Str8 *query)
{
    App_Mat *mat = &app->mat;
    // Sem o resumo (que traz os tipos), o cadastro não abre: o botão sai, e o erro da página
    // oferece reler (ele ficava, e o clique não fazia nada).
    bool add = app->has_cargo && app->db != nullptr && mat->error.len == 0;
    App_ListHeader header = {
        .screen = APP_SCREEN_MATERIAIS,
        .subtitle = subtitle,
        .search = search ? &mat->search : nullptr,
        .placeholder = S8("Buscar materiais"), // o que ela procura vai na dica do campo
        .search_arena = mat->keep_arena,
        .search_max = MAT_SEARCH_MAX,
        .tools = add ? mat_add_width(app) : 0.0f,
        .progress = search,
        .done = studied,
        .total = total,
        .detail = str8_fmt(app->frame_arena, "%u de %u %s", studied, total,
                           total == 1 ? "material estudado" : "materiais estudados"),
        .seen = &mat->seen_total,
    };
    bool clicked = false;
    app_list_header_begin(app, &header);
    if (add) {
        App_Button button = {
            .kind = APP_BUTTON_SECONDARY,
            .icon = app->icons[APP_ICON_PLUS],
            .icon_size = 12.0f,
            .label = S8("Cadastrar material"),
            .text = &app->text.button_small,
            // Na linha dos controles (a do cabeçalho, ou a faixa de baixo no estreito).
            .box = app_place(header.tools_x,
                             header.field_y + (APP_FIELD_HEIGHT - MAT_ADD_HEIGHT) * 0.5f,
                             header.tools, MAT_ADD_HEIGHT),
            .flags = UI_NODE_ABSOLUTE,
        };
        button.box.radius = ui_corners_all(APP_BUTTON_RADIUS);
        app_anchor_node(app, APP_ANCHOR_MATERIAL_ADD, ui_id(app->ui, S8("cadastrar")));
        clicked = app_button(app, ui_id(app->ui, S8("cadastrar")), &button).clicked;
    }
    app_list_header_end(app);
    *query = search ? app_search_text(&mat->search) : (Str8) {0};
    return clicked;
}

static void material_popup_open_new(App *app, UI_Id opener, const Db_Item *topic);
// material_popup_open_edit: declarada em materiais_busca.c (que vem antes na unidade).
static void material_popup(App *app);
static void app_mat_popup_tick(App *app);

// ---- Matéria: grupos abertos -------------------------------------------------------------------

static App_MatOpen *mat_open_find(App *app, i32 materia, UI_Id group)
{
    for (App_MatOpen *node = app->mat.open; node != nullptr; node = node->next) {
        if (node->materia == materia && node->group == group) {
            return node;
        }
    }
    return nullptr;
}

static bool mat_is_open(App *app, i32 materia, UI_Id group)
{
    const App_MatOpen *node = mat_open_find(app, materia, group);
    return node != nullptr && node->open;
}

static void mat_set_open(App *app, i32 materia, UI_Id group, bool open)
{
    App_MatOpen *node = mat_open_find(app, materia, group);
    if (node == nullptr) {
        node = PUSH_STRUCT(app->mat.keep_arena, App_MatOpen);
        *node = (App_MatOpen) {.next = app->mat.open, .materia = materia, .group = group};
        app->mat.open = node;
    }
    node->open = open;
}

static UI_Id mat_group_id(App *app, const Db_MaterialGroup *group)
{
    return ui_id_index(app->ui, S8("grupo"), hash_str8(group->item, 0));
}

// As chaves das partes de uma linha de material (ui_id de cada nome): o id de uma parte é
// ui_id_with(base, hash da chave do material), o mesmo de ui_id_index(nome, hash da chave).
static void mat_part_bases(App *app, UI_Id bases[APP_MAT_PART_COUNT])
{
    static const char *const names[APP_MAT_PART_COUNT] = {"material", "editar", "estudado",
                                                          "acessar"};
    for (u32 p = 0; p < APP_MAT_PART_COUNT; p++) {
        bases[p] = ui_id(app->ui, str8_cstr(names[p]));
    }
}

// Primeira visita na sessão: todos os grupos abertos se forem até 3; senão, só o primeiro.
static void mat_first_visit(App *app, const App_MatLoad *load)
{
    i32 materia = load->materia;
    if (mat_open_find(app, materia, 0) != nullptr) {
        return;
    }
    mat_set_open(app, materia, 0, false); // a marca: a abertura padrão já foi decidida
    const Db_MaterialMateria *data = &load->data;
    for (u32 g = 0; g < data->group_count; g++) {
        mat_set_open(app, materia, mat_group_id(app, &data->groups[g]),
                     data->group_count <= 3 || g == 0);
    }
}

// ---- Matéria: alturas --------------------------------------------------------------------------

// Onde começa o texto da linha (a prévia em x 20, 16 dp antes).
static f32 mat_text_x(const App *app) { return app->layout.compact ? 148.0f : 196.0f; }

// A borda direita do texto com as ações na linha: o lápis, Estudado e Acessar, a partir de
// MAT_RIGHT_PAD (as medidas de mat_controls e mat_row_controls).
static f32 mat_inline_limit(const App *app, f32 width)
{
    bool labeled = !app->layout.compact;
    return width - MAT_RIGHT_PAD - mat_access_width(app, labeled) -
           mat_studied_width(app, labeled) - 6.0f - MAT_CONTROL - 16.0f;
}

// As ações descem para uma faixa embaixo do texto quando sobrariam menos de 240 dp a ele.
static bool mat_row_stacked(const App *app, f32 width)
{
    return mat_inline_limit(app, width) - mat_text_x(app) < 240.0f;
}

static f32 mat_row_height(const App *app, f32 width)
{
    return mat_row_stacked(app, width) ? MAT_ROW_STACKED_H : MAT_ROW_H;
}

// As linhas (1 ou 2) do subtítulo de tópico que o material `global` abre, na largura `width`,
// medidas uma vez por largura e escala (App_MatLoad.topic_lines).
static u32 mat_topic_lines(const App *app, App_MatLoad *load, u32 global, Str8 label, f32 width)
{
    f32 px = width * app->scale;
    if (load->topic_width != px || load->topic_scale != app->scale) {
        u32 last = load->data.group_count - 1u;
        u32 total = load->first[last] + load->data.groups[last].material_count;
        memset(load->topic_lines, 0, total);
        load->topic_width = px;
        load->topic_scale = app->scale;
    }
    if (load->topic_lines[global] == 0) {
        load->topic_lines[global] =
            (u8) quest_wrap_count(&app->text.material_topic, label, width - 40.0f, 2u);
    }
    return load->topic_lines[global];
}

static f32 mat_topic_height(u32 lines) { return MAT_TOPIC_HEIGHT + 18.0f * (f32) (lines - 1u); }

// O material `i` do grupo abre uma sequência de um tópico mais fundo que o assunto (subtítulo).
static bool mat_starts_topic(const Db_MaterialGroup *group, u32 i)
{
    const Db_Material *m = &group->materials[i];
    return m->topic_label.len > 0 &&
           (i == 0 || !str8_equal(group->materials[i - 1].topic, m->topic));
}

// Corpo aberto de um grupo da vaga `load` na largura `width`: 8 + subtítulos e linhas vivas + 8.
static f32 mat_body_full(App *app, App_MatLoad *load, u32 g, f32 width)
{
    const Db_MaterialGroup *group = &load->data.groups[g];
    f32 height = 2.0f * APP_BODY_PAD;
    for (u32 i = 0; i < group->material_count; i++) {
        if (load->gone[app_mat_global(load, g, i)]) {
            continue;
        }
        height += mat_row_height(app, width);
        if (mat_starts_topic(group, i)) {
            height += mat_topic_height(mat_topic_lines(app, load, app_mat_global(load, g, i),
                                                       group->materials[i].topic_label, width));
        }
    }
    return height;
}

// ---- Matéria: a tabela de linhas, os cliques e o teclado ---------------------------------------

// Monta a tabela deste quadro (ids das chaves, na ordem da tela): as matérias carregadas na ordem
// dos cartões, cada uma pelos dados e pelo aberto ou fechado dos grupos. As linhas de uma matéria
// fechando (não mat_open) não entram nas setas.
static void mat_rows_build(App *app)
{
    App_Mat *mat = &app->mat;
    arena_clear(mat->rows_arena);
    u32 capacity = 0;
    for (u32 l = 0; l < APP_MAT_LOADS; l++) {
        const App_MatLoad *load = &mat->loads[l];
        for (u32 g = 0; load->materia >= 0 && g < load->data.group_count; g++) {
            capacity += 1u + load->data.groups[g].material_count;
        }
    }
    mat->rows = PUSH_ARRAY(mat->rows_arena, App_MatRow, capacity + 1u);
    mat->row_count = 0;
    UI_Id bases[APP_MAT_PART_COUNT];
    mat_part_bases(app, bases);
    for (u32 index = 0; app->has_cargo && index < app->cargo.materia_count; index++) {
        const App_MatLoad *load = app_mat_load_of(app, (i32) index);
        if (load == nullptr || load->error.len > 0) {
            continue;
        }
        bool live = app->materias[index].mat_open;
        const Db_MaterialMateria *data = &load->data;
        for (u32 g = 0; g < data->group_count; g++) {
            const Db_MaterialGroup *group = &data->groups[g];
            UI_Id gid = mat_group_id(app, group);
            u32 alive = 0;
            for (u32 i = 0; i < group->material_count; i++) {
                alive += load->gone[app_mat_global(load, g, i)] ? 0u : 1u;
            }
            bool open = mat_is_open(app, (i32) index, gid);
            mat->rows[mat->row_count++] = (App_MatRow) {
                .ids = {gid},
                .group = gid,
                .materia = (i32) index,
                .group_index = g,
                .material = -1,
                .navigable = live && alive > 0,
            };
            for (u32 i = 0; i < group->material_count; i++) {
                u32 global = app_mat_global(load, g, i);
                App_MatRow row = {
                    .group = gid,
                    .materia = (i32) index,
                    .group_index = g,
                    .material = (i32) i,
                    .navigable = live && open && alive > 0 && !load->gone[global],
                };
                for (u32 p = 0; p < APP_MAT_PART_COUNT; p++) {
                    row.ids[p] = ui_id_with(bases[p], load->key_hash[global]);
                }
                mat->rows[mat->row_count++] = row;
            }
        }
    }
}

static const Db_Material *mat_row_material(App *app, const App_MatRow *row)
{
    const App_MatLoad *load = app_mat_load_of(app, row->materia);
    if (row->material < 0 || load == nullptr) {
        return nullptr;
    }
    return &load->data.groups[row->group_index].materials[row->material];
}

// A linha da tabela com o id `id` (em qualquer parte); -1 se não está. `part` recebe a parte.
static i32 mat_row_find(const App *app, UI_Id id, App_MatPart *part)
{
    for (u32 r = 0; id != 0 && r < app->mat.row_count; r++) {
        for (u32 p = 0; p < APP_MAT_PART_COUNT; p++) {
            if (app->mat.rows[r].ids[p] == id) {
                if (part != nullptr) {
                    *part = (App_MatPart) p;
                }
                return (i32) r;
            }
        }
    }
    return -1;
}

// Leva o foco (visível) à parte `part` da linha `row` e a lembra como a parada do Tab.
static void mat_focus(App *app, i32 index, u32 row, App_MatPart part, bool visible)
{
    const App_MatRow *r = &app->mat.rows[row];
    if (r->material < 0) {
        part = APP_MAT_PART_ROW;
    }
    App_Materia *materia = &app->materias[index];
    materia->mat_focus = r->ids[part];
    materia->mat_focus_part = part;
    materia->mat_focus_group = r->group;
    ui_focus_set(app->ui, r->ids[part], visible);
}

// Abre ou fecha o grupo da linha `row` (um cabeçalho). Ao abrir, se o fim dele cairia abaixo da
// janela, a página rola junto o mínimo, sem levar o cabeçalho acima do topo.
static void mat_toggle_group(App *app, i32 index, const App_MatRow *row)
{
    bool open = !mat_is_open(app, index, row->group);
    mat_set_open(app, index, row->group, open);
    App_MatLoad *load = app_mat_load_of(app, index);
    if (open && load != nullptr) {
        app_scroll_reveal(app, row->ids[0],
                          mat_body_full(app, load, row->group_index, app->layout.column));
    }
}

// O que o teclado ou o mouse pediu numa parte de uma linha.
static void mat_activate(App *app, i32 index, u32 row, App_MatPart part)
{
    App_MatRow *r = &app->mat.rows[row];
    const Db_Material *m = mat_row_material(app, r);
    if (m == nullptr) {
        mat_toggle_group(app, index, r);
        return;
    }
    switch (part) {
    case APP_MAT_PART_EDIT:
        // Quem abriu é quem tem o foco (a linha, o lápis ou o controle em que o E foi apertado):
        // ele é a parada do Tab e recebe o foco de volta ao fechar.
        material_popup_open_edit(app, 0, m);
        break;
    case APP_MAT_PART_STUDIED:
        app_mat_set_studied(app, index, r->group_index, (u32) r->material, m->studied_at.len == 0);
        break;
    case APP_MAT_PART_ROW:
        break; // a linha só ganha o foco: abrir é só pelo Acessar (nada abre sem querer)
    case APP_MAT_PART_ACCESS:
        app_mat_access(app, m);
        break;
    case APP_MAT_PART_COUNT:
        UNREACHABLE();
    }
}

// Os cliques do quadro (e Enter/Espaço que a UI transformou em clique), sobre a tabela.
static void mat_handle_clicks(App *app)
{
    UI_State *ui = app->ui;
    for (u32 r = 0; r < app->mat.row_count; r++) {
        i32 index = app->mat.rows[r].materia;
        if (!app->mat.rows[r].navigable &&
            (app->mat.rows[r].material >= 0 || !app->materias[index].mat_open)) {
            continue; // num grupo fechado ou na matéria fechando
        }
        for (u32 p = APP_MAT_PART_COUNT; p-- > 0;) {
            UI_Id id = app->mat.rows[r].ids[p];
            if (id == 0) {
                continue;
            }
            UI_Signal signal = ui_signal(ui, id);
            if (!signal.clicked) {
                continue;
            }
            // A parada do Tab vai para o que foi clicado (sem o anel, se veio do mouse).
            mat_focus(app, index, r, (App_MatPart) p, signal.focus_visible);
            mat_activate(app, index, r, (App_MatPart) p);
            break;
        }
    }
}

// A linha navegável da matéria `index` antes (dir < 0) ou depois de `row` (−1 e row_count: as
// pontas); -1 se não há.
static i32 mat_row_step(const App *app, i32 index, i32 row, i32 dir)
{
    for (i32 r = row + dir; r >= 0 && r < (i32) app->mat.row_count; r += dir) {
        if (app->mat.rows[r].materia == index && app->mat.rows[r].navigable) {
            return r;
        }
    }
    return -1;
}

// Teclado da matéria em Materiais (antes da UI), com o foco numa linha ou num controle dela.
// Devolve true se a tecla foi usada (e sai da entrada da UI).
static bool mat_handle_materia_key(App *app, Key key)
{
    App_MatPart part = APP_MAT_PART_ROW;
    i32 current = mat_row_find(app, ui_focus_id(app->ui), &part);
    if (current < 0 || !app->mat.rows[current].navigable) {
        return false;
    }
    const App_MatRow *row = &app->mat.rows[current];
    i32 index = row->materia;
    bool header = row->material < 0;
    switch (key) {
    case KEY_UP:
    case KEY_DOWN: {
        i32 next = mat_row_step(app, index, current, key == KEY_UP ? -1 : 1);
        if (next >= 0) {
            mat_focus(app, index, (u32) next, part, true);
        } else {
            // Nas pontas, o cartão: o da matéria (acima) ou o da seguinte (abaixo).
            i32 card = key == KEY_UP ? index : index + 1;
            if (card < (i32) app->cargo.materia_count && app->mat.card_ids[card] != 0) {
                ui_focus_set(app->ui, app->mat.card_ids[card], true);
            }
        }
        return true;
    }
    case KEY_HOME:
    case KEY_END: {
        i32 edge = key == KEY_HOME ? mat_row_step(app, index, -1, 1)
                                   : mat_row_step(app, index, (i32) app->mat.row_count, -1);
        if (edge >= 0) {
            mat_focus(app, index, (u32) edge, part, true);
        }
        return true;
    }
    case KEY_RIGHT:
        if (header) {
            if (!mat_is_open(app, index, row->group)) {
                mat_toggle_group(app, index, row);
            } else {
                i32 next = mat_row_step(app, index, current, 1);
                if (next >= 0 && app->mat.rows[next].group == row->group) {
                    mat_focus(app, index, (u32) next, APP_MAT_PART_ROW, true);
                }
            }
        } else if (part + 1u < APP_MAT_PART_COUNT) {
            mat_focus(app, index, (u32) current, (App_MatPart) (part + 1u), true);
        }
        return true;
    case KEY_LEFT:
        if (header) {
            if (mat_is_open(app, index, row->group)) {
                mat_toggle_group(app, index, row);
            } else {
                ui_focus_set(app->ui, app->mat.card_ids[index], true); // sobe ao cartão
            }
        } else if (part > APP_MAT_PART_ROW) {
            mat_focus(app, index, (u32) current, (App_MatPart) (part - 1u), true);
        } else {
            for (i32 r = current; r >= 0; r--) {
                if (app->mat.rows[r].material < 0) {
                    mat_focus(app, index, (u32) r, APP_MAT_PART_ROW, true);
                    break;
                }
            }
        }
        return true;
    case KEY_SPACE:
        // Na linha, Espaço marca (abrir é pelo Acessar: → até ele e Enter); num controle, a UI o
        // aciona.
        if (!header && part == APP_MAT_PART_ROW) {
            mat_activate(app, index, (u32) current, APP_MAT_PART_STUDIED);
            return true;
        }
        return false;
    case KEY_E:
        if (!header) {
            mat_activate(app, index, (u32) current, APP_MAT_PART_EDIT);
            return true;
        }
        return false;
    default:
        return false;
    }
}

// Abre (`open`) ou fecha a matéria `index` no lugar, sem mexer nas outras (como no Edital: várias
// abertas ao mesmo tempo). Abrir lê a carga dela e rola o mínimo para mostrar o começo.
static void mat_request(App *app, i32 index, bool open)
{
    App_Materia *materia = &app->materias[index];
    if (!open) {
        materia->mat_open = false;
        app->mat.last = app->mat.last == index ? -1 : app->mat.last;
        return;
    }
    // A carga vem no passo de dados (app_mat_prepare); a matéria abre quando ela chega.
    if (app_mat_load_of(app, index) == nullptr && !app_mat_slot_free(app)) {
        app_notice(app, S8("Muitas matérias abertas: feche uma para abrir outra."));
        return;
    }
    materia->mat_open = true;
    app_request_frame(app);
    app->mat.last = index;
    const Db_MaterialSummary *summary = app_mat_summary(app, index);
    f32 body = summary != nullptr ? (f32) (summary->items + 1u) * APP_GROUP_HEAD +
                                        2.0f * mat_row_height(app, app->layout.column)
                                  : 0.0f;
    app_scroll_reveal(app, app->mat.card_ids[index], body);
}

// Setas, Home e End com o foco num cartão: ↓ entra na matéria (aberta), ↑ volta à última linha da
// de cima (aberta); → abre (ou entra), ← fecha. Devolve true se usou a tecla.
static bool mat_handle_list_key(App *app, Key key)
{
    if (!app->has_cargo || app->mat.card_ids == nullptr) {
        return false;
    }
    u32 count = app->cargo.materia_count;
    UI_Id focused = ui_focus_id(app->ui);
    i32 current = -1;
    for (u32 i = 0; i < count; i++) {
        if (app->mat.card_ids[i] != 0 && app->mat.card_ids[i] == focused) {
            current = (i32) i;
        }
    }
    if (current < 0) {
        return false;
    }
    bool open = app->materias[current].mat_open && app_mat_load_of(app, current) != nullptr;
    i32 first = open ? mat_row_step(app, current, -1, 1) : -1;
    i32 target; // todo caso abaixo define ou sai
    switch (key) {
    case KEY_UP: {
        i32 above = current - 1;
        i32 last = above >= 0 && app->materias[above].mat_open
                       ? mat_row_step(app, above, (i32) app->mat.row_count, -1)
                       : -1;
        if (last >= 0) {
            mat_focus(app, above, (u32) last, APP_MAT_PART_ROW, true);
            return true;
        }
        target = MAX(0, current - 1);
        break;
    }
    case KEY_DOWN:
        if (first >= 0) {
            mat_focus(app, current, (u32) first, APP_MAT_PART_ROW, true);
            return true;
        }
        target = MIN((i32) count - 1, current + 1);
        break;
    case KEY_HOME:
        target = 0;
        break;
    case KEY_END:
        target = (i32) count - 1;
        break;
    case KEY_RIGHT:
        if (first >= 0) {
            mat_focus(app, current, (u32) first, APP_MAT_PART_ROW, true);
        } else if (!open) {
            mat_request(app, current, true);
        }
        return true;
    case KEY_LEFT:
        if (app->materias[current].mat_open) {
            mat_request(app, current, false);
        }
        return true;
    default:
        return false;
    }
    ui_focus_set(app->ui, app->mat.card_ids[target], true);
    return true;
}

// N: "Cadastrar material" nas duas telas (com o tópico do grupo ou da linha em foco, na matéria).
static bool mat_handle_new_key(App *app)
{
    if (!app->has_cargo || app->db == nullptr) {
        return false; // sem edital não há tópico a que ligar
    }
    UI_Id opener = ui_focus_id(app->ui);
    const Db_Item *topic = nullptr;
    App_MatPart part = APP_MAT_PART_ROW;
    i32 row = mat_row_find(app, opener, &part);
    i32 index = row >= 0 ? app->mat.rows[row].materia : app->mat.last;
    if (index >= 0) {
        topic = app->materias[index].item;
        const App_MatLoad *load = app_mat_load_of(app, index);
        if (row >= 0 && load != nullptr) {
            const App_MatRow *r = &app->mat.rows[row];
            const Db_Material *m = mat_row_material(app, r);
            Str8 key = m != nullptr ? m->topic : load->data.groups[r->group_index].item;
            // Pela árvore do edital já carregada: a lista do popup só existe depois do primeiro (o
            // primeiro N caía na matéria inteira).
            Db_Item *found = app_item_by_key(app, key);
            if (found != nullptr) {
                topic = found;
            }
        }
    }
    material_popup_open_new(app, opener, topic);
    return true;
}

// As teclas da aba (antes da UI). Devolve true se usou.
static bool materiais_handle_key(App *app, const InputEvent *event)
{
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    if (mods != 0) {
        return false;
    }
    if (event->key == KEY_N) {
        return mat_handle_new_key(app);
    }
    if (mat_handle_hit_key(app, event->key) || mat_handle_materia_key(app, event->key)) {
        return true;
    }
    return mat_handle_list_key(app, event->key);
}

// ---- Matéria: construção -----------------------------------------------------------------------

// O subtítulo de tópico: o caminho relativo ao grupo ("Administrador público › Poderes", Medium 13
// muted), em até duas linhas (o último nível, o mais específico, não some), na borda da prévia (x
// 20).
static void mat_topic_line(Mat_Build *b, Str8 label, u32 lines, f32 reveal)
{
    App *app = b->app;
    const UI_TextStyle *style = &app->text.material_topic;
    f32 h = mat_topic_height(lines);
    UI_Style box = {.width = ui_grow(1.0f), .height = ui_reveal(reveal), .fade = 1.0f - reveal};
    UI_NODE(app->ui, 0, 0, &box)
    {
        UI_NODE(app->ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f), .height = ui_fixed(h)})
        {
            quest_title_block(app, style, 18.0f, label, lines, 20.0f, 20.0f, b->width - 40.0f);
        }
    }
}

// Os controles de uma linha: Acessar, Estudado (mat_controls) e o lápis, na faixa de `height` que
// começa em `top`. Na linha, da borda direita para a esquerda, e o lápis aparece no hover e no foco
// do teclado (o lugar fica reservado); descidos (`stacked`), a partir do texto, com o lápis visível
// como "Editar". Devolve o x do limite do texto na linha.
static f32 mat_row_controls(Mat_Build *b, const App_MatRow *row, const Db_Material *m, bool stacked,
                            f32 top, f32 height, bool show_pencil, bool row_hover)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    f32 mid = top + height * 0.5f;
    UI_Id edit_id = row->ids[APP_MAT_PART_EDIT];
    Str8 edit_label = S8("Editar");
    f32 edit_w =
        stacked ? 12.0f + 12.0f + 8.0f + app_measure(&app->text.button_small, edit_label) + 12.0f
                : MAT_CONTROL;
    // Descidos, com os rótulos por extenso quando cabem na largura da linha; na linha, só no largo.
    bool labeled = !app->layout.compact;
    if (stacked) {
        labeled = mat_text_x(app) - 10.0f + edit_w + 6.0f + mat_studied_width(app, true) +
                      mat_access_width(app, true) <=
                  b->width - MAT_RIGHT_PAD;
    }
    f32 right = stacked ? mat_text_x(app) - 10.0f + edit_w + 6.0f +
                              mat_studied_width(app, labeled) + mat_access_width(app, labeled)
                        : b->width - MAT_RIGHT_PAD;
    UI_Id studied_id = row->ids[APP_MAT_PART_STUDIED];
    f32 pill_x = mat_controls(app, &(Mat_Controls) {
                                       .right = right,
                                       .top = top,
                                       .height = height,
                                       .studied_id = studied_id,
                                       .access_id = row->ids[APP_MAT_PART_ACCESS],
                                       .studied = m->studied_at.len > 0,
                                       .row_hover = row_hover,
                                       .studied_stop = b->stop == studied_id,
                                       .access_stop = b->stop == row->ids[APP_MAT_PART_ACCESS],
                                       .labeled = labeled,
                                   });
    f32 edit_x = pill_x - 6.0f - edit_w;
    if (stacked) {
        App_Button edit = {
            .kind = APP_BUTTON_GHOST,
            .icon = app->icons[APP_ICON_PEN],
            .icon_size = 12.0f,
            .label = edit_label,
            .text = &app->text.button_small,
            .box = app_place(edit_x, mid - 16.0f, edit_w, MAT_CONTROL),
            .flags = UI_NODE_ABSOLUTE,
            .skip_tab = b->stop != edit_id,
            .tip_hint = S8("E"),
        };
        edit.box.radius = ui_corners_all(8.0f);
        (void) app_button(app, edit_id, &edit);
        return b->width - MAT_RIGHT_PAD;
    }
    // O lápis: aparece no hover e no foco do teclado.
    UI_Signal e = ui_signal(ui, edit_id);
    bool pencil = show_pencil || e.focused;
    f32 shown =
        ui_anim_f32(ui, edit_id, MAT_PROP_PENCIL, pencil ? 1.0f : 0.0f, app_hover_motion(pencil));
    UI_Style edit = app_place(edit_x, mid - 16.0f, MAT_CONTROL, MAT_CONTROL);
    edit.radius = ui_corners_all(8.0f);
    edit.background = app_veil(app, edit_id, e.hovered, e.pressed && e.hovered);
    edit.fade = 1.0f - shown;
    u32 flags =
        UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | (b->stop == edit_id ? UI_NODE_FOCUSABLE : 0u);
    UI_NODE(ui, edit_id, flags, &edit)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON, .name = S8("Editar o material")});
        Color color =
            ui_anim_color(ui, edit_id, APP_PROP_ICON, e.hovered ? theme->text : theme->text_muted,
                          app_hover_motion(e.hovered));
        app_icon(app, app->icons[APP_ICON_PEN], 12.0f, color, MAT_CONTROL * 0.5f,
                 MAT_CONTROL * 0.5f);
        app_tip(app, edit_id, e.hovered, APP_TIP_BELOW, MAT_CONTROL, MAT_CONTROL, 8.0f,
                S8("Editar"), S8("E"));
    }
    return edit_x - 16.0f;
}

// O texto de uma linha de material de `tx` até `limit`: o título SemiBold 16 em até três linhas
// (22 dp), o apoio 13 (18 dp) 4 dp abaixo e a descrição 14 (20 dp) 6 dp abaixo, nas linhas que o
// título deixa (uma de título, duas de descrição; duas, uma; três, nenhuma) e numa medida de até
// MAT_DESC_MAX_W. Devolve a altura do texto (a partir de y 12).
static f32 mat_row_texts(App *app, const Db_Material *m, const UI_TextStyle *title, Str8 support,
                         f32 tx, f32 limit)
{
    const App_TextStyles *text = &app->text;
    f32 tw = limit - tx;
    if (tw <= 0.0f) {
        return 0.0f;
    }
    u32 lines = quest_wrap_count(title, m->title, tw, 3u);
    f32 y = 12.0f;
    quest_title_block(app, title, 22.0f, m->title, lines, tx,
                      app_baseline_center(app, y, 22.0f, title), tw);
    y += 22.0f * (f32) lines + 4.0f;
    app_text_box(app, support, &text->material_meta, tx,
                 app_baseline_center(app, y, 18.0f, &text->material_meta), tw, UI_ALIGN_START);
    y += 18.0f;
    u32 desc = m->description.len > 0 ? 3u - lines : 0u;
    desc = MIN(desc, 2u);
    if (desc > 0) {
        // Quebras de linha do texto viram espaço na linha (no popup ficam).
        Str8 note = str8_copy(app->frame_arena, m->description);
        for (u64 i = 0; i < note.len; i++) {
            if (note.data[i] == '\n') {
                ((u8 *) note.data)[i] = ' ';
            }
        }
        f32 dw = MIN(tw, MAT_DESC_MAX_W);
        desc = quest_wrap_count(&text->material_note, note, dw, desc);
        y += 6.0f;
        quest_title_block(app, &text->material_note, 20.0f, note, desc, tx,
                          app_baseline_center(app, y, 20.0f, &text->material_note), dw);
        y += 20.0f * (f32) desc;
    }
    return y - 12.0f;
}

// Uma linha de material: prévia, título, apoio, descrição e os controles.
static void mat_row(Mat_Build *b, const App_MatRow *row, const Db_Material *m, u32 global)
{
    App *app = b->app;
    App_Mat *mat = &app->mat;
    App_MatLoad *load = b->load;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const App_TextStyles *text = &app->text;
    bool compact = app->layout.compact;
    UI_Id id = row->ids[APP_MAT_PART_ROW];
    bool stacked = mat_row_stacked(app, b->width);
    f32 height = stacked ? MAT_ROW_STACKED_H : MAT_ROW_H;
    bool gone = load->gone[global];
    if (app->tour.active && app->tour.anchors[APP_ANCHOR_MAT_ROW] == 0) {
        app_anchor_node(app, APP_ANCHOR_MAT_ROW, id); // o tutorial: o primeiro à vista
    }
    // Entrada (criado, devolvido) e saída (excluído): a altura por recorte e a linha por alfa.
    bool appear = mat->appear_len > 0 && str8_equal(str8(mat->appear, mat->appear_len), m->key);
    f32 reveal = 0.0f;
    f32 alpha = 0.0f;
    // A opacidade acompanha a altura, sem esperar a abertura terminar (eram 200 ms de espaço vazio,
    // também com o movimento reduzido, que zera a duração e não a espera).
    if (appear) {
        mat->appear_len = 0;
        reveal = ui_anim_f32_from(ui, id, MAT_PROP_GONE, 0.0f, 1.0f, ui_motion(UI_DURATION_MEDIUM));
        alpha = ui_anim_f32_from(ui, id, MAT_PROP_GONE_ALPHA, 0.0f, 1.0f,
                                 ui_motion(UI_DURATION_MEDIUM));
    } else {
        reveal = ui_anim_f32(ui, id, MAT_PROP_GONE, gone ? 0.0f : 1.0f,
                             ui_motion(gone ? UI_DURATION_SHORT : UI_DURATION_MEDIUM));
        alpha = ui_anim_f32(ui, id, MAT_PROP_GONE_ALPHA, gone ? 0.0f : 1.0f,
                            ui_motion(gone ? UI_DURATION_FAST : UI_DURATION_MEDIUM));
    }
    if (gone && reveal <= 0.0f) {
        return;
    }
    UI_Signal signal = ui_signal(ui, id);
    bool control_hover = false;
    bool control_focus = false;
    for (u32 p = APP_MAT_PART_EDIT; p < APP_MAT_PART_COUNT; p++) {
        UI_Signal s = ui_signal(ui, row->ids[p]);
        control_hover = control_hover || s.hovered;
        control_focus = control_focus || s.focus_visible;
    }
    bool hover = signal.hovered || control_hover;
    bool show_pencil = hover || signal.focus_visible || control_focus;
    u32 flags = UI_NODE_CLICKABLE | (b->stop == id ? UI_NODE_FOCUSABLE : 0u);
    UI_Style wrap = {
        .width = ui_grow(1.0f),
        .height = ui_reveal(reveal),
        .fade = 1.0f - alpha,
    };
    UI_Style box = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(height),
        .focus_ring = {.inside = true, .inset = {8.0f, 1.0f, 8.0f, 1.0f}, .radius = 10.0f},
    };
    UI_NODE(ui, 0, 0, &wrap)
    {
        UI_NODE(ui, id, flags, &box)
        {
            // Um item da lista, não um botão: a linha só ganha o foco, e abrir é pelo Acessar
            // (anunciada como botão, Enter nela parecia quebrado). O título é o nome (desenhado à
            // parte: sem isso, o nome seria a duração da prévia).
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_LISTITEM,
                                            .name = m->title,
                                            .description = mat_support_line(app, m)});
            app_rect(app, 8.0f, 0.0f, b->width - 16.0f, height,
                     app_veil(app, id, hover, signal.pressed && signal.hovered), 10.0f);
            f32 pw = compact ? MAT_PREVIEW_COMPACT_W : MAT_PREVIEW_WIDTH;
            f32 ph = compact ? MAT_PREVIEW_COMPACT_H : MAT_PREVIEW_HEIGHT;
            mat_preview(app, &(Mat_Preview) {
                                 .x = 20.0f,
                                 .y = 12.0f,
                                 .width = pw,
                                 .height = ph,
                                 .type = m->type,
                                 .title = m->title,
                                 .label = app_mat_domain(m->link),
                                 .own = m->own,
                                 .color = b->color,
                                 .video = m->youtube,
                                 .thumbnail = m->thumbnail,
                                 .thumbnail_size = m->thumbnail_size,
                                 .fade_id = id,
                                 .seconds = m->seconds,
                             });
            UI_TextStyle title = text->material_title;
            bool studied = m->studied_at.len > 0;
            // Estudado: o título no verde dos selos de concluído.
            title.color = ui_anim_color(ui, id, MAT_PROP_LABEL,
                                        studied ? app_done_colors(theme).seal_text : theme->text,
                                        ui_motion(studied ? UI_DURATION_SHORT : UI_DURATION_FAST));
            f32 tx = mat_text_x(app);
            f32 limit = stacked ? b->width - MAT_RIGHT_PAD : mat_inline_limit(app, b->width);
            f32 text_h = mat_row_texts(app, m, &title, mat_support_line(app, m), tx, limit);
            // As ações: centradas na primeira linha do título, ou na faixa de 36 dp 8 dp abaixo do
            // texto.
            (void) mat_row_controls(b, row, m, stacked, stacked ? 12.0f + text_h + 8.0f : 7.0f,
                                    stacked ? 36.0f : 32.0f, show_pencil, hover);
            (void) load;
        }
    }
}

// As linhas de um grupo aberto (os subtítulos de tópico e os materiais) numa lista virtual (ui.h,
// "Listas longas"): só as que aparecem viram nós, e só elas pedem a miniatura. Um item por
// subtítulo e um por material, com a altura assentada (0 o que saiu); ficam fixados (construídos
// fora da faixa) os que estão em transição (entrando, saindo), a linha com o foco, a parada do Tab
// e a que vai ser trazida à tela (mat_scroll_to_row).
static void mat_rows_list(Mat_Build *b, u32 g, u32 row_index, UI_Id gid, const UI_Style *style)
{
    App *app = b->app;
    App_Mat *mat = &app->mat;
    const App_MatLoad *load = b->load;
    UI_State *ui = app->ui;
    const Db_MaterialGroup *group = &load->data.groups[g];
    u32 capacity = MAX(2u * group->material_count, 1u);
    f32 *heights = PUSH_ARRAY_NO_ZERO(app->frame_arena, f32, capacity);
    i32 *material = PUSH_ARRAY_NO_ZERO(app->frame_arena, i32, capacity); // < 0: subtítulo de −1 − i
    f32 *shown = PUSH_ARRAY_NO_ZERO(app->frame_arena, f32, capacity);
    bool *pinned = PUSH_ARRAY_NO_ZERO(app->frame_arena, bool, capacity);
    UI_Id focus = ui_focus_id(ui);
    u32 count = 0;
    for (u32 i = 0; i < group->material_count; i++) {
        const Db_Material *m = &group->materials[i];
        if (mat_starts_topic(group, i)) {
            // O subtítulo fecha junto quando todos os materiais dele saem.
            bool any = false;
            for (u32 j = i;
                 j < group->material_count && str8_equal(group->materials[j].topic, m->topic);
                 j++) {
                any = any || !load->gone[app_mat_global(load, g, j)];
            }
            UI_Id topic =
                ui_id_index(ui, S8("topico"), hash_str8(m->topic, hash_str8(group->item, 0)));
            f32 target = any ? 1.0f : 0.0f;
            shown[count] = ui_anim_f32(ui, topic, MAT_PROP_GONE, target,
                                       ui_motion(any ? UI_DURATION_MEDIUM : UI_DURATION_SHORT));
            u32 lines =
                mat_topic_lines(app, b->load, app_mat_global(load, g, i), m->topic_label, b->width);
            heights[count] = any ? mat_topic_height(lines) : 0.0f;
            pinned[count] = shown[count] != target;
            material[count++] = -1 - (i32) i;
        }
        const App_MatRow *row = &mat->rows[row_index + 1u + i];
        bool gone = load->gone[app_mat_global(load, g, i)];
        // A linha que entra (criada, devolvida) anima de 0 em mat_row: não é consultada aqui.
        bool moving = mat->appear_len > 0 && str8_equal(str8(mat->appear, mat->appear_len), m->key);
        if (!moving) {
            f32 target = gone ? 0.0f : 1.0f;
            f32 reveal = ui_anim_f32(ui, row->ids[APP_MAT_PART_ROW], MAT_PROP_GONE, target,
                                     ui_motion(gone ? UI_DURATION_SHORT : UI_DURATION_MEDIUM));
            moving = reveal != target;
        }
        bool held = false;
        for (u32 p = 0; p < APP_MAT_PART_COUNT; p++) {
            UI_Id id = row->ids[p];
            held = held || id == focus || id == b->stop || id == mat->scroll_to;
        }
        heights[count] = gone ? 0.0f : mat_row_height(app, b->width);
        shown[count] = 1.0f;
        pinned[count] = moving || held;
        material[count++] = (i32) i;
    }
    UI_List list = ui_list_begin(
        ui, ui_id_index(ui, S8("linhas"), gid),
        &(UI_ListParams) {.scroll = app->content_id, .heights = heights, .count = count}, style);
    for (u32 k = 0; k < count; k++) {
        if (!ui_list_item(ui, &list, k, pinned[k])) {
            continue;
        }
        if (material[k] < 0) {
            u32 i = (u32) (-1 - material[k]);
            if (shown[k] > 0.0f) {
                mat_topic_line(b, group->materials[i].topic_label,
                               mat_topic_lines(app, b->load, app_mat_global(load, g, i),
                                               group->materials[i].topic_label, b->width),
                               shown[k]);
            }
        } else {
            u32 i = (u32) material[k];
            mat_row(b, &mat->rows[row_index + 1u + i], &group->materials[i],
                    app_mat_global(load, g, i));
        }
    }
    ui_list_end(ui);
}

// O resumo de um assunto (a barra e o relógio saíram; o "3 de 8" dizia pouco): "1 h 10 min · 0 de 4
// estudados" (13 muted) e, completo, o ✓ verde à direita.
static Str8 mat_group_summary(App *app, i64 seconds, u32 studied, u32 total)
{
    Arena *arena = app->frame_arena;
    Str8 count =
        str8_fmt(arena, "%u de %u %s", studied, total, total == 1 ? "estudado" : "estudados");
    if (seconds <= 0) {
        return count;
    }
    Str8 time = app_mat_format_duration(arena, seconds);
    return str8_fmt(arena, "%.*s · %.*s", (int) time.len, (const char *) time.data, (int) count.len,
                    (const char *) count.data);
}

// O ✓ de completo, com a borda direita em `right`, centrado em `cy`.
static void mat_group_check(Mat_Build *b, UI_Id id, f32 right, f32 cy, bool complete)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    f32 alpha = ui_anim_f32(ui, id, MAT_PROP_DONE_ALPHA, complete ? 1.0f : 0.0f,
                            ui_motion(complete ? UI_DURATION_SHORT : UI_DURATION_FAST));
    f32 scale = 1.0f;
    if (complete) {
        scale = ui_anim_f32_from(ui, id, MAT_PROP_DONE_SCALE, alpha < 1.0f ? 0.7f : 1.0f, 1.0f,
                                 ui_motion(UI_DURATION_SHORT));
    }
    app_icon_ex(app, app->icons[APP_ICON_CIRCLE_CHECK], 16.0f, app->theme->accent, right - 8.0f, cy,
                scale, alpha);
}

// A geometria do cabeçalho de um assunto na largura `width`: o nome (SemiBold 16) em até três
// linhas, de x 20; o resumo à direita, 16 dp depois dele, ou embaixo dele quando o nome ficaria com
// menos de 240 dp. 52 dp + 22 por linha a mais do nome (+ 22 com o resumo embaixo).
typedef struct Mat_GroupHead {
    u32 lines;
    bool below;
    f32 name_w;
    f32 height;
} Mat_GroupHead;

static constexpr f32 MAT_GROUP_NAME_X = 20.0f;

static Mat_GroupHead mat_group_head(App *app, Str8 name, Str8 summary, f32 width)
{
    f32 right = width - MAT_RIGHT_PAD - 16.0f - 8.0f; // o lugar do ✓
    f32 summary_w = app_measure(&app->text.row_meta, summary);
    f32 inline_w = right - summary_w - 16.0f - MAT_GROUP_NAME_X;
    Mat_GroupHead h = {.below = inline_w < 240.0f};
    h.name_w = h.below ? right - MAT_GROUP_NAME_X : inline_w;
    h.lines = quest_wrap_count(&app->text.group_name, name, h.name_w, 3u);
    h.height = 52.0f + 22.0f * (f32) (h.lines - 1u) + (h.below ? 22.0f : 0.0f);
    return h;
}

// Um grupo, sem caixa (como os assuntos do Edital): o cabeçalho (a seta, o nome e, à direita, a
// barra, o relógio com a duração dos materiais e "3 de 8" com o ✓ de completo; aberto, um degrau
// mais claro) e, aberto, as linhas. `first`: o primeiro (sem a divisória de cima).
static void mat_group(Mat_Build *b, u32 g, u32 row_index, bool first)
{
    App *app = b->app;
    App_Mat *mat = &app->mat;
    const App_MatLoad *load = b->load;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    const Db_MaterialGroup *group = &load->data.groups[g];
    const App_MatRow *head = &mat->rows[row_index];
    UI_Id id = head->ids[0];
    u32 alive = 0;
    u32 studied = 0;
    i64 seconds = 0;
    for (u32 i = 0; i < group->material_count; i++) {
        if (!load->gone[app_mat_global(load, g, i)]) {
            alive++;
            studied += group->materials[i].studied_at.len > 0 ? 1u : 0u;
            seconds += (i64) group->materials[i].seconds;
        }
    }
    // O grupo que esvaziou (tudo excluído) fecha inteiro, em curto.
    f32 kept = ui_anim_f32(ui, id, MAT_PROP_GROUP_ALIVE, alive > 0 ? 1.0f : 0.0f,
                           ui_motion(alive > 0 ? UI_DURATION_MEDIUM : UI_DURATION_SHORT));
    if (alive == 0 && kept <= 0.0f) {
        return;
    }
    UI_Signal signal = ui_signal(ui, id);
    bool hover = signal.hovered;
    bool open = mat_is_open(app, b->index, id);
    f32 full = mat_body_full(app, b->load, g, b->width);
    f32 reveal =
        ui_anim_f32(ui, id, APP_PROP_REVEAL, open ? 1.0f : 0.0f, app_reveal_motion(open, full));
    f32 content =
        ui_anim_f32(ui, id, APP_PROP_CONTENT, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    f32 lifted =
        ui_anim_f32(ui, id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    f32 width = b->width;
    Str8 summary = mat_group_summary(app, seconds, studied, alive);
    Mat_GroupHead gh =
        mat_group_head(app, group->general ? S8("Geral") : group->name, summary, width);
    UI_Style outer = {
        .width = ui_fixed(width),
        .height = ui_reveal(kept),
        .direction = UI_DIRECTION_COLUMN,
        .fade = 1.0f - kept,
    };
    UI_Style header = {
        .width = ui_grow(1.0f),
        .height = ui_fixed(gh.height),
        .background = app_veil(app, id, hover, signal.pressed && hover),
        .radius = ui_corners_all(8.0f),
        .focus_ring = {.inside = true, .inset = {4.0f, 2.0f, 4.0f, 2.0f}, .radius = 8.0f},
    };
    u32 flags = UI_NODE_CLICKABLE | (b->stop == id ? UI_NODE_FOCUSABLE : 0u);
    UI_NODE(ui, 0, 0, &outer)
    {
        if (!first) { // entre os grupos, só a divisória fina
            UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_grow(1.0f), .height = ui_fixed(1.0f)})
            {
                app_rect(app, 12.0f, 0.0f, width - 24.0f, 1.0f, theme->divider, 0.0f);
            }
        }
        UI_NODE(ui, id, flags, &header)
        {
            ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_BUTTON,
                                            .states = open ? (u16) UI_SEM_EXPANDED
                                                           : (u16) UI_SEM_COLLAPSED});
            app_group_lift(app, width, gh.height, lifted);
            Color chevron = ui_anim_color(ui, id, MAT_PROP_CHEVRON,
                                          hover || open ? theme->text : theme->text_muted,
                                          app_hover_motion(hover));
            // A seta fora da borda do texto (x 0–16), o nome na da prévia (a escada de recuos).
            constexpr f32 mid1 = 26.0f; // o meio da primeira linha (52 dp)
            app_icon(app, app->icons[open ? APP_ICON_CHEVRON_DOWN : APP_ICON_CHEVRON_RIGHT], 12.0f,
                     chevron, 8.0f, mid1);
            f32 check_right = width - MAT_RIGHT_PAD;
            mat_group_check(b, id, check_right, mid1, alive > 0 && studied == alive);
            const UI_TextStyle *name = &app->text.group_name;
            Str8 label = group->general ? S8("Geral") : group->name;
            quest_title_block(app, name, 22.0f, label, gh.lines, MAT_GROUP_NAME_X,
                              app_baseline_center(app, mid1 - 10.0f, 20.0f, name), gh.name_w);
            UI_TextStyle meta = app->text.row_meta;
            if (gh.below) {
                app_text_box(
                    app, summary, &meta, MAT_GROUP_NAME_X,
                    app_baseline_center(app, mid1 + 22.0f * (f32) gh.lines - 10.0f, 20.0f, &meta),
                    gh.name_w, UI_ALIGN_START);
            } else {
                f32 w = app_measure(&meta, summary);
                app_text_fit(app, summary, &meta, check_right - 16.0f - 8.0f - w,
                             app_baseline_center(app, mid1 - 10.0f, 20.0f, &meta));
            }
        }
        if (open || reveal > 0.0f) {
            UI_Style body = {
                .width = ui_grow(1.0f),
                .height = ui_reveal(reveal),
                .direction = UI_DIRECTION_COLUMN,
                .padding = {.top = APP_BODY_PAD, .bottom = APP_BODY_PAD},
            };
            UI_NODE(ui, 0, 0, &body)
            {
                UI_Style rows = {
                    .width = ui_grow(1.0f),
                    .direction = UI_DIRECTION_COLUMN,
                    .fade = 1.0f - content,
                };
                mat_rows_list(b, g, row_index, id, &rows);
            }
        }
    }
}

// A parada do Tab da lista: a lembrada, se está na tela; senão o cabeçalho do grupo dela, ou o
// primeiro cabeçalho.
static void mat_resolve_stop(Mat_Build *b)
{
    App *app = b->app;
    App_Materia *materia = b->materia;
    i32 row = mat_row_find(app, materia->mat_focus, nullptr);
    if (row >= 0 && app->mat.rows[row].navigable) {
        b->stop = materia->mat_focus;
        return;
    }
    i32 group = mat_row_find(app, materia->mat_focus_group, nullptr);
    if (group >= 0 && app->mat.rows[group].navigable) {
        b->stop = app->mat.rows[group].ids[0];
        return;
    }
    i32 first = mat_row_step(app, b->index, -1, 1);
    b->stop = first >= 0 ? app->mat.rows[first].ids[0] : 0;
}

// Depois de salvar: o material salvo (numa das matérias abertas) abre o grupo dele, vira a parada
// do Tab, ganha o foco e vem para a tela (a rolagem acompanha a linha que abre).
static void mat_reveal_saved(App *app)
{
    App_Mat *mat = &app->mat;
    if (mat->reveal_len == 0) {
        return;
    }
    Str8 key = str8(mat->reveal, mat->reveal_len);
    mat->reveal_len = 0;
    for (u32 r = 0; r < mat->row_count; r++) {
        const Db_Material *m = mat_row_material(app, &mat->rows[r]);
        i32 index = mat->rows[r].materia;
        if (m != nullptr && str8_equal(m->key, key) && app->materias[index].mat_open) {
            mat_set_open(app, index, mat->rows[r].group, true);
            mat_rows_build(app); // a linha agora é navegável
            mat_focus(app, index, r, APP_MAT_PART_ROW, mat->reveal_visible);
            mat->scroll_to = mat->rows[r].ids[0];
            mat->scroll_tries = 0;
            return;
        }
    }
    mat->appear_len = 0; // salvo numa matéria fechada: nada entra
}

// Rola o mínimo para mostrar a linha que acabou de entrar (no quadro seguinte ao dela: precisa do
// retângulo).
static void mat_scroll_to_row(App *app)
{
    App_Mat *mat = &app->mat;
    if (mat->scroll_to == 0) {
        return;
    }
    Rect rect = ui_rect(app->ui, mat->scroll_to);
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    if (rect_is_empty(rect) || rect_is_empty(scroll.view)) {
        if (++mat->scroll_tries > 3) {
            mat->scroll_to = 0;
        }
        return;
    }
    mat->scroll_to = 0;
    f32 top = rect.y0 - scroll.view.y0 + scroll.offset;
    f32 bottom = top + rect_height(rect); // a altura que a linha tem (px)
    f32 view = rect_height(scroll.view);
    f32 target = scroll.target;
    if (top < target) {
        target = top;
    } else if (bottom > target + view) {
        target = bottom - view;
    }
    if (target != scroll.target) {
        ui_scroll_to(app->ui, app->content_id, target, ui_motion(UI_DURATION_MEDIUM));
    }
}

// A matéria `index` aberta (ou fechando, `live` falso) dentro do cartão dela, na largura `width`:
// os grupos, um sob o outro, separados pela divisória. A tabela de linhas já foi montada e os
// cliques resolvidos (mat_list).
static void mat_card_body(App *app, i32 index, f32 width, bool live)
{
    App_Mat *mat = &app->mat;
    App_Materia *materia = &app->materias[index];
    App_MatLoad *load = app_mat_load_of(app, index);
    if (load != nullptr && load->error.len > 0) {
        // Reler a matéria (e o resumo) no passo de dados seguinte: fechar e abrir o cartão
        // reaproveitava a carga que falhou.
        if (app_empty_block(app, S8("Não foi possível ler os materiais"),
                            app_failure_reason(app->frame_arena, load->error, true),
                            app->icons[APP_ICON_UNDO], S8("Tentar de novo"))
                .clicked) {
            mat->dirty = true;
            app_request_frame(app);
        }
        return;
    }
    if (load == nullptr || load->data.group_count == 0) {
        // A matéria sem material: o que fazer, e o cadastro já nela (a frase quebrava à mão numa
        // altura fixa).
        if (live && app_empty_block(app, S8("Nenhum material nesta matéria"),
                                    S8("Cadastre um ou peça materiais ao agente."),
                                    app->icons[APP_ICON_PLUS], S8("Cadastrar material"))
                        .clicked) {
            material_popup_open_new(app, 0, materia->item);
        }
        return;
    }
    Mat_Build b = {
        .app = app,
        .index = index,
        .materia = materia,
        .load = load,
        .width = width,
        .color = app->theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT],
    };
    mat_resolve_stop(&b);
    UI_Style groups = {.width = ui_fixed(width), .direction = UI_DIRECTION_COLUMN};
    // As linhas de cada grupo aberto são uma lista virtual (mat_rows_list): fora da tela, só a
    // altura.
    UI_NODE(app->ui, 0, 0, &groups)
    {
        bool first = true;
        for (u32 r = 0; r < mat->row_count; r++) {
            if (mat->rows[r].materia == index && mat->rows[r].material < 0) {
                mat_group(&b, mat->rows[r].group_index, r, first);
                first = false;
            }
        }
    }
}

// As matérias carregadas (abertas ou fechando): a tabela de linhas deste quadro, os cliques sobre a
// do anterior, o material salvo que vem à tela e o Editar pedido por app_edit_material.
static void mat_rows_prepare(App *app)
{
    App_Mat *mat = &app->mat;
    mat->row_count = 0;
    for (u32 l = 0; l < APP_MAT_LOADS; l++) {
        const App_MatLoad *load = &mat->loads[l];
        if (load->materia >= 0 && load->error.len == 0 && app->materias[load->materia].mat_open) {
            mat_first_visit(app, load);
        }
    }
    mat_rows_build(app);
    mat_handle_clicks(app);
    mat_rows_build(app); // um clique pode ter aberto ou fechado um grupo
    mat_reveal_saved(app);
    mat_scroll_to_row(app);
    if (mat->edit_request_len > 0) {
        // app_edit_material (capturas e testes): o Editar do material pedido.
        Str8 key = str8(mat->edit_request, mat->edit_request_len);
        for (u32 r = 0; r < mat->row_count; r++) {
            const Db_Material *m = mat_row_material(app, &mat->rows[r]);
            if (m != nullptr && str8_equal(m->key, key) &&
                app->materias[mat->rows[r].materia].mat_open) {
                material_popup_open_edit(app, mat->rows[r].ids[APP_MAT_PART_ROW], m);
            }
        }
        mat->edit_request_len = 0;
    }
}

// O cartão da matéria `index` (app_card_style): o cabeçalho (app_card_head) e, aberta, a matéria
// dentro dele, revelada de cima para baixo.
static void mat_card(App *app, u32 index, const App_CardGeometry *g, bool full_meta)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    App_Materia *materia = &app->materias[index];
    const Db_MaterialSummary *summary = app_mat_summary(app, (i32) index);
    u32 total = summary != nullptr ? summary->materials : 0;
    u32 studied = summary != nullptr ? summary->studied : 0;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    bool open = materia->mat_open;
    UI_Id id = ui_id_index(ui, S8("materia"), index);
    app->mat.card_ids[index] = id;
    UI_Id card_id = ui_id_index(ui, S8("cartao"), index);
    f32 opened =
        ui_anim_f32(ui, card_id, APP_PROP_ALPHA, open ? 1.0f : 0.0f, ui_motion(UI_DURATION_FAST));
    u32 percent = app_percent(studied, total);
    UI_TextStyle value = app_percent_style(app, &app->text.card_percent, percent);
    UI_Style card = app_card_style(app, width, opened);
    UI_NODE(ui, card_id, 0, &card)
    {
        UI_Signal head = app_card_head(
            app,
            &(App_CardHead) {
                .id = id,
                .focusable = true,
                .icon = materia->icon,
                .tint = theme->subjects[materia->color % APP_SUBJECT_COLOR_COUNT],
                .name = materia->item->name,
                .meta = mat_card_meta(app, summary, full_meta),
                .fraction = app_fraction(studied, total),
                .seen = &materia->mat_seen_bar,
                .value = total > 0 ? str8_fmt(app->frame_arena, "%u%%", percent) : (Str8) {0},
                .value_style = value,
                .open = open,
            },
            g, width);
        if (head.clicked) {
            mat_request(app, (i32) index, !open);
            open = materia->mat_open;
        }
        // Fechando, a vaga continua com a carga dela até outra matéria precisar: o recolher anima.
        bool loaded = app_mat_load_of(app, (i32) index) != nullptr;
        u32 rows = 0;
        for (u32 r = 0; r < app->mat.row_count; r++) {
            rows += app->mat.rows[r].materia == (i32) index ? 1u : 0u;
        }
        f32 full = (f32) rows * APP_GROUP_HEAD;
        App_CardReveal reveal = app_card_reveal(app, card_id, open && loaded, full);
        if ((open && loaded) || (loaded && reveal.reveal > 0.0f)) {
            f32 left = compact ? 8.0f : 24.0f;
            f32 right = compact ? 8.0f : 16.0f;
            UI_Style body = app_card_body_style(width, left, right, reveal);
            UI_NODE(ui, 0, 0, &body)
            {
                mat_card_body(app, (i32) index, width - left - right, open);
            }
        }
    }
}

static void mat_list(App *app)
{
    UI_State *ui = app->ui;
    App_Mat *mat = &app->mat;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    bool ready = app->db != nullptr && app->has_cargo && mat->error.len == 0;
    u32 total = 0;
    u32 studied = 0;
    i64 remaining = 0;
    u32 without = 0;
    for (u32 i = 0; ready && i < mat->overview.materia_count; i++) {
        const Db_MaterialSummary *s = &mat->overview.materias[i];
        without += s->without_duration;
        total += s->materials;
        studied += s->studied;
        remaining += s->seconds - s->studied_seconds;
    }
    Str8 subtitle = mat_subtitle(app, studied, total, remaining, without);
    Str8 query = {0};
    if (mat_header(app, subtitle, ready && total > 0, studied, total, &query)) {
        i32 last = mat->last;
        material_popup_open_new(app, ui_id(ui, S8("cadastrar")),
                                last >= 0 ? app->materias[last].item : nullptr);
    }
    app_space_y(app, compact ? 16.0f : 24.0f);
    if (app_state_no_cargo(app, S8("Os materiais são organizados pelos tópicos do edital.")) ||
        app_state_load_error(app, S8("os materiais"), mat->error)) {
        return;
    }
    bool any_open = false;
    for (u32 i = 0; i < app->cargo.materia_count; i++) {
        any_open = any_open || app->materias[i].mat_open;
    }
    if (total == 0 && !any_open) {
        (void) app_empty_module(
            app, S8("Nenhum material ainda"),
            S8("Peça ao agente referências para um tópico do edital, ou cadastre as suas em "
               "Cadastrar material."),
            &(App_EmptyOffer) {
                .ask = S8("Pedir materiais"),
                .ask_key = S8("materiais-vazio"),
                .suggest =
                    {
                        .title = S8("Buscar materiais?"),
                        .text = S8("O agente escolhe os tópicos pelo seu andamento e reúne "
                                   "leituras, leis e vídeos para eles, que aparecem aqui."),
                        .action = S8("Buscar materiais"),
                        .prompt = S8("Reúna materiais de estudo para o edital em estudo: escolha "
                                     "os tópicos pelo meu andamento e pelo plano, busque leituras, "
                                     "leis e vídeos confiáveis, siga o método do brain e importe "
                                     "os materiais no app."),
                        .icon = APP_ICON_FOLDER_OPEN,
                    },
            });
        return;
    }
    query = mat_search_shown(app, query);
    if (query.len > 0) {
        mat->row_count = 0;
        mat_search_results(app, query);
        return;
    }
    mat_rows_prepare(app);
    App_CardGeometry geometry = app_card_geometry(width, compact, compact ? 40.0f : 52.0f);
    f32 name_room = (geometry.bar_width > 0.0f ? geometry.bar_x : geometry.value_right - 60.0f) -
                    32.0f - geometry.name_x;
    bool full_meta = !compact;
    for (u32 i = 0; i < app->cargo.materia_count && full_meta; i++) {
        const Db_MaterialSummary *s = app_mat_summary(app, (i32) i);
        full_meta = app_measure(&app->text.block_meta, mat_card_meta(app, s, true)) <= name_room;
    }
    UI_Style cards = {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .gap = compact ? 8.0f : 12.0f,
    };
    UI_NODE(ui, 0, 0, &cards)
    {
        app_anchor_fill(app, APP_ANCHOR_MATERIAIS, 0.0f);
        for (u32 i = 0; i < app->cargo.materia_count; i++) {
            mat_card(app, i, &geometry, full_meta);
        }
    }
    // Na volta de uma matéria com o foco visível, o foco vai ao cartão dela.
    if (app->focus_card && app->focus_card_index >= 0 &&
        (u32) app->focus_card_index < app->cargo.materia_count) {
        ui_focus_set(ui, mat->card_ids[app->focus_card_index], true);
    }
    app->focus_card = false;
}

static void mat_recover_open(App *app); // material_popup.c

static void screen_materiais(App *app)
{
    mat_recover_open(app); // um Salvar que a fila recusou volta ao formulário
    mat_list(app);
    material_popup(app);
}

// ---- Ganchos da tela (App_ScreenInfo) ----------------------------------------------------------

// O passo de dados: a entrada começa sem busca e sem a tabela de outra tela; o resumo e as matérias
// abertas relêem quando precisam (app_mat_prepare); as miniaturas que o quadro anterior pediu são
// lidas e decodificadas (app_mat_thumbs_load); a busca na lista lê todas as matérias assim que o
// campo ganha o foco (antes da primeira letra: os resultados não piscam vazios).
static void materiais_load(App *app, bool entering, bool stale)
{
    App_Mat *mat = &app->mat;
    if (entering) {
        mat->row_count = 0;
        mat->scroll_to = 0;
        mat->thumb_count = 0;           // pedidas na visita de antes
        app_search_clear(&mat->search); // cada entrada começa sem busca
    }
    app_mat_prepare(app, stale);
    app_mat_thumbs_load(app);
    if (app->has_cargo && mat->card_ids == nullptr) {
        mat->card_ids = PUSH_ARRAY(app->cargo_arena, UI_Id, app->cargo.materia_count + 1u);
    }
    if (mat_search_wanted(app)) {
        mat_search_load_all(app);
        mat_search_step(app);
    }
}

// A cópia da busca de todas as matérias fica pronta antes da primeira tecla (a abertura, o app
// parado): o campo não espera a leitura de todos os materiais.
static bool materiais_warm(App *app, bool apply)
{
    bool due = app->db != nullptr && app->has_cargo && app->mat.loaded && !mat_search_ready(app);
    if (due && apply) {
        mat_search_load_all(app);
    }
    return due;
}

// Esc limpa a busca antes de tudo; depois, N (Cadastrar) e as setas da lista e das matérias.
static bool materiais_input(App *app, const InputEvent *event)
{
    if (event->kind != INPUT_EVENT_KEY_DOWN) {
        return false;
    }
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    if (mods == 0 && event->key == KEY_ESCAPE && app_search_text(&app->mat.search).len > 0) {
        app_search_clear(&app->mat.search);
        return true;
    }
    return materiais_handle_key(app, event);
}

// Antes do quadro, em qualquer tela: as miniaturas que não decodificaram no desenho saem do banco
// (db_youtube_store com DB_FETCH_FAILED: a fila busca de novo), e Materiais e o Cronograma relêem.
static void materiais_tick(App *app)
{
    App_Mat *mat = &app->mat;
    app_mat_popup_tick(app);
    if (mat->broken_count == 0) {
        return;
    }
    for (u32 i = 0; app->db != nullptr && app->local_valid && i < mat->broken_count; i++) {
        Str8 error = {0};
        if (!db_youtube_store(app->db, app->frame_arena, str8(mat->broken[i], mat->broken_len[i]),
                              DB_YOUTUBE_IMAGE, DB_FETCH_FAILED, (Str8) {0}, app_now_iso(app),
                              &error)) {
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        }
    }
    mat->broken_count = 0;
    mat->dirty = true;
    app_wrote(app, DB_DOMAIN_MATERIAL, -1);
}

// A próxima tentativa adiada do cache do YouTube (em qualquer tela).
static void materiais_schedule(App *app)
{
    if (app->mat.queue_wake_us != 0) {
        app_wake_at(app, app->mat.queue_wake_us);
    }
}

static bool materiais_undo(App *app, bool apply)
{
    bool active = app_mat_undo_active(app);
    if (active && apply) {
        app_mat_restore(app);
    }
    return active;
}

// O edital relido: as vagas, a última matéria aberta e o aberto dos grupos passam pelo mapa; as
// tabelas do quadro anterior, os cartões, os tópicos do Cadastrar e a busca, que apontavam para a
// árvore velha ou para os índices dela, saem.
static void materiais_invalidate(App *app, const i32 *map, u32 old_count, bool switched)
{
    (void) switched;
    App_Mat *mat = &app->mat;
    for (u32 i = 0; i < APP_MAT_LOADS; i++) {
        i32 m = mat->loads[i].materia;
        mat->loads[i].materia = m >= 0 && (u32) m < old_count ? map[m] : -1;
    }
    mat->last = mat->last >= 0 && (u32) mat->last < old_count ? map[mat->last] : -1;
    for (App_MatOpen *o = mat->open; o != nullptr; o = o->next) {
        o->materia = o->materia >= 0 && (u32) o->materia < old_count ? map[o->materia] : -1;
    }
    mat->row_count = 0;
    // Na arena do edital novo (a velha ainda não saiu, mas vai): zerados, como na primeira vez.
    mat->card_ids = app->has_cargo
                        ? PUSH_ARRAY(app->cargo_arena, UI_Id, app->cargo.materia_count + 1u)
                        : nullptr;
    mat->topics = nullptr;
    mat->topic_items = nullptr;
    mat->topic_count = 0;
    mat_search_release(mat); // os registros apontavam para a carga de antes
}

static void mat_popup_destroy(App *app); // material_popup.c

static void materiais_destroy(App *app)
{
    App_Mat *mat = &app->mat;
    mat_popup_destroy(app);
    arena_destroy(mat->rows_arena);
    arena_destroy(mat->keep_arena);
    for (u32 i = 0; i < APP_MAT_LOADS; i++) {
        arena_destroy(mat->loads[i].arena);
    }
    mat_search_release(mat);
    arena_destroy(mat->recover_arena);
    arena_destroy(mat->arena);
}
