// app_screens.c — a tabela das telas (ordem do menu e dos atalhos Ctrl+1 … Ctrl+8, ícone e
// título), a navegação entre elas e o cabeçalho comum das telas do menu. As telas em si ficam em
// screens/*.c.

// Os ganchos de cada tela (App_ScreenInfo, app_internal.h), definidos em screens/*.c.
static void app_assistant_call_cancel(App *app); // app_assistente.c
static void cronograma_load(App *app, bool entering, bool stale);
static void cronograma_destroy(App *app);
static void crono_go_to(App *app, i64 day, bool animate);
static void screen_cronograma(App *app);
static bool cronograma_handle_key(App *app, const InputEvent *event);
static void edital_load(App *app, bool entering, bool stale);
static void screen_edital(App *app);
static void edital_overlay(App *app);
static bool edital_input(App *app, const InputEvent *event);
static void edital_invalidate(App *app, const i32 *map, u32 old_count, bool switched);
static void notas_load(App *app, bool entering, bool stale);
static void screen_notas(App *app);
static bool notas_input(App *app, const InputEvent *event);
static bool notas_undo(App *app, bool apply);
static void notas_invalidate(App *app, const i32 *map, u32 old_count, bool switched);
static void notas_destroy(App *app);
static void questoes_load(App *app, bool entering, bool stale);
static void screen_questoes(App *app);
static void quest_overlay(App *app);
static bool questoes_input(App *app, const InputEvent *event);
static void quest_apply_request(App *app);
static void questoes_invalidate(App *app, const i32 *map, u32 old_count, bool switched);
static void questoes_destroy(App *app);
static void materiais_load(App *app, bool entering, bool stale);
static bool materiais_warm(App *app, bool apply);
static void screen_materiais(App *app);
static bool materiais_input(App *app, const InputEvent *event);
static void materiais_tick(App *app);
static void materiais_schedule(App *app);
static bool materiais_undo(App *app, bool apply);
static void materiais_invalidate(App *app, const i32 *map, u32 old_count, bool switched);
static void materiais_destroy(App *app);
static void simulados_load(App *app, bool entering, bool stale);
static void screen_simulados(App *app);
static void sim_overlay(App *app);
static bool simulados_handle_key(App *app, const InputEvent *event);
static void simulados_tick(App *app);
static void simulados_schedule(App *app);
static void simulados_invalidate(App *app, const i32 *map, u32 old_count, bool switched);
static void simulados_destroy(App *app);
static void evolucao_load(App *app, bool entering, bool stale);
static void screen_evolucao(App *app);
static void evolucao_destroy(App *app);
static void configuracoes_load(App *app, bool entering, bool stale);
static void configuracoes_tick(App *app);
static void screen_configuracoes(App *app);
static void configuracoes_destroy(App *app);

#define APP_DOMAIN(d) (1u << (d))
// O que o estudo do dia mostra (o Cronograma e a Evolução): quase tudo.
#define APP_DOMAINS_STUDY                                                                          \
    (APP_DOMAIN(DB_DOMAIN_EDITAL) | APP_DOMAIN(DB_DOMAIN_CRONOGRAMA) |                             \
     APP_DOMAIN(DB_DOMAIN_MATERIAL) | APP_DOMAIN(DB_DOMAIN_NOTA) | APP_DOMAIN(DB_DOMAIN_QUESTAO) | \
     APP_DOMAIN(DB_DOMAIN_BATERIA) | APP_DOMAIN(DB_DOMAIN_SIMULADO))

// A ordem do enum App_Screen é a ordem do menu e dos atalhos Ctrl+1 … Ctrl+8.
static const App_ScreenInfo APP_SCREENS[APP_SCREEN_COUNT] = {
    [APP_SCREEN_CRONOGRAMA] =
        {
            .slug = APP_STR8_INIT("cronograma"),
            .title = APP_STR8_INIT("Cronograma"),
            .icon = APP_ICON_CALENDAR_DAYS,
            .icon_size = 16.0f,
            .preparing = APP_STR8_INIT("Preparando o cronograma…"),
            .domains = APP_DOMAINS_STUDY,
            .load = cronograma_load,
            .build = screen_cronograma,
            .input = cronograma_handle_key,
            .destroy = cronograma_destroy,
        },
    [APP_SCREEN_EDITAL] =
        {
            .slug = APP_STR8_INIT("edital"),
            .title = APP_STR8_INIT("Edital"),
            .icon = APP_ICON_FILE_LINES,
            .icon_size = 16.0f,
            .preparing = APP_STR8_INIT("Preparando o edital…"),
            // As revisões e as questões de cada item (as colunas); as marcações vêm do edital
            // relido (app_cargo_reload).
            .domains = APP_DOMAIN(DB_DOMAIN_EDITAL) | APP_DOMAIN(DB_DOMAIN_NOTA) |
                       APP_DOMAIN(DB_DOMAIN_QUESTAO) | APP_DOMAIN(DB_DOMAIN_BATERIA),
            .load = edital_load,
            .build = screen_edital,
            .overlay = edital_overlay,
            .input = edital_input,
            .invalidate = edital_invalidate,
        },
    [APP_SCREEN_NOTAS] =
        {
            .slug = APP_STR8_INIT("notas"),
            .title = APP_STR8_INIT("Notas"),
            .icon = APP_ICON_PEN_TO_SQUARE,
            .icon_size = 16.0f,
            .preparing = APP_STR8_INIT("Preparando as notas…"),
            .domains = APP_DOMAIN(DB_DOMAIN_NOTA) | APP_DOMAIN(DB_DOMAIN_EDITAL),
            .load = notas_load,
            .build = screen_notas,
            .input = notas_input,
            .undo = notas_undo,
            .invalidate = notas_invalidate,
            .destroy = notas_destroy,
        },
    [APP_SCREEN_QUESTOES] =
        {
            .slug = APP_STR8_INIT("questoes"),
            .title = APP_STR8_INIT("Questões"),
            .icon = APP_ICON_RECTANGLE_LIST,
            .icon_size = 16.0f,
            .preparing = APP_STR8_INIT("Preparando as questões…"),
            .domains = APP_DOMAIN(DB_DOMAIN_QUESTAO) | APP_DOMAIN(DB_DOMAIN_BATERIA) |
                       APP_DOMAIN(DB_DOMAIN_EDITAL),
            .load = questoes_load,
            .build = screen_questoes,
            .overlay = quest_overlay,
            .input = questoes_input,
            .tick = quest_apply_request,
            .invalidate = questoes_invalidate,
            .destroy = questoes_destroy,
        },
    [APP_SCREEN_MATERIAIS] =
        {
            .slug = APP_STR8_INIT("materiais"),
            .title = APP_STR8_INIT("Materiais"),
            .icon = APP_ICON_FOLDER_OPEN,
            .icon_size = 16.0f,
            .preparing = APP_STR8_INIT("Preparando os materiais…"),
            .domains = APP_DOMAIN(DB_DOMAIN_MATERIAL) | APP_DOMAIN(DB_DOMAIN_EDITAL),
            .load = materiais_load,
            .warm = materiais_warm,
            .build = screen_materiais,
            .input = materiais_input,
            .tick = materiais_tick,
            .schedule = materiais_schedule,
            .undo = materiais_undo,
            .invalidate = materiais_invalidate,
            .destroy = materiais_destroy,
        },
    [APP_SCREEN_SIMULADOS] =
        {
            .slug = APP_STR8_INIT("simulados"),
            .title = APP_STR8_INIT("Simulados"),
            .icon = APP_ICON_CLIPBOARD,
            .icon_size = 16.0f,
            .preparing = APP_STR8_INIT("Preparando os simulados…"),
            .domains = APP_DOMAIN(DB_DOMAIN_SIMULADO) | APP_DOMAIN(DB_DOMAIN_QUESTAO) |
                       APP_DOMAIN(DB_DOMAIN_EDITAL),
            .load = simulados_load,
            .build = screen_simulados,
            .overlay = sim_overlay,
            .input = simulados_handle_key,
            .tick = simulados_tick,
            .schedule = simulados_schedule,
            .invalidate = simulados_invalidate,
            .destroy = simulados_destroy,
        },
    [APP_SCREEN_EVOLUCAO] =
        {
            .slug = APP_STR8_INIT("evolucao"),
            .title = APP_STR8_INIT("Evolução"),
            .icon = APP_ICON_CHART_LINE,
            .icon_size = 16.0f,
            .preparing = APP_STR8_INIT("Preparando a evolução…"),
            // As configurações: os limiares da consistência e as metas são da personalização.
            .domains = APP_DOMAINS_STUDY | APP_DOMAIN(DB_DOMAIN_OBSERVACAO) |
                       APP_DOMAIN(DB_DOMAIN_CONFIGURACAO),
            .load = evolucao_load,
            .build = screen_evolucao,
            .destroy = evolucao_destroy,
        },
    [APP_SCREEN_CONFIGURACOES] =
        {
            .slug = APP_STR8_INIT("configuracoes"),
            .title = APP_STR8_INIT("Configurações"),
            .icon = APP_ICON_GEAR,
            .icon_size = 14.0f,
            .preparing = APP_STR8_INIT("Preparando as configurações…"),
            // Os editais importados, o edital em estudo e a fila dos pedidos.
            .domains = APP_DOMAIN(DB_DOMAIN_EDITAL) | APP_DOMAIN(DB_DOMAIN_CONFIGURACAO) |
                       APP_DOMAIN(DB_DOMAIN_PEDIDO),
            .load = configuracoes_load,
            .build = screen_configuracoes,
            .tick = configuracoes_tick,
            .destroy = configuracoes_destroy,
        },
};
static_assert(APP_SCREEN_COUNT <= 9, "os atalhos das telas são Ctrl+1 … Ctrl+9");

// O ícone da tela no menu, que o cabeçalho da página de lista repete (app_list_header_begin).
static App_IconId app_screen_icon(App_Screen screen) { return APP_SCREENS[screen].icon; }

// ---- Navegação ------------------------------------------------------------------------------
// O teclado navega antes de a UI ser construída (vale no próprio quadro, app_navigate); os
// cliques pedem a navegação durante a construção, e ela vale no quadro seguinte (App.next).

// As abas com uma lista e o que ela abre: a matéria (Edital e Materiais) e a nota (Notas).
// As abas com lista e detalhe (a nota de Notas). No Edital e em Materiais as matérias abrem no
// lugar, várias ao mesmo tempo (app_set_materia_open, App_Materia.mat_open): a tela é uma só.
static bool app_screen_has_detail(App_Screen screen) { return screen == APP_SCREEN_NOTAS; }

// O que está aberto na aba `screen`: a nota de Notas (App_NoteOpen.index); -1 = a lista (ou uma
// aba sem lista).
static i32 app_screen_materia(const App_State *state, App_Screen screen)
{
    return screen == APP_SCREEN_NOTAS ? state->note : -1;
}

// A nota aberta na sessão com o índice `index` (App_State.note); nullptr se não há.
static App_NoteOpen *app_note_slot(const App *app, i32 index)
{
    for (App_NoteOpen *n = app->notes.opened; n != nullptr; n = n->next) {
        if (n->index == index) {
            return n;
        }
    }
    return nullptr;
}

// Código da tela (a tela e, em Notas, a nota lida): muda quando a tela muda. Em Materiais a matéria
// abre no lugar, dentro da página (como no Edital): abrir e fechar não troca de tela (nem a
// rolagem nem a entrada animada).
static u32 app_view_code(const App_State *state)
{
    i32 detail = state->screen == APP_SCREEN_NOTAS ? state->note : -1;
    return (u32) state->screen * 65536u + (u32) (detail + 1);
}

// A tela é uma matéria aberta em Materiais ou a leitura de uma nota.
static bool app_in_materia(const App_State *state)
{
    return app_screen_materia(state, state->screen) >= 0;
}

// Rolagem guardada (dp) de uma tela que a retoma (o Cronograma, as listas de matérias e cada
// matéria, no Edital e em Materiais, a lista de notas e cada nota lida).
static f32 *app_view_scroll_slot(App *app, const App_State *state)
{
    if (state->screen == APP_SCREEN_CRONOGRAMA) {
        return &app->crono_scroll_dp;
    }
    if (!app->has_cargo) {
        return nullptr;
    }
    if (state->screen == APP_SCREEN_NOTAS) {
        App_NoteOpen *slot = app_note_slot(app, state->note);
        if (state->note >= 0) {
            return slot != nullptr ? &slot->scroll_dp : nullptr;
        }
        return app->preview == nullptr ? &app->notes.list_scroll_dp : nullptr;
    }
    if (state->screen == APP_SCREEN_MATERIAIS) {
        return &app->mat.list_scroll_dp; // a matéria abre dentro da página: a rolagem é uma só
    }
    if (state->screen != APP_SCREEN_EDITAL) {
        return nullptr;
    }
    return &app->list_scroll_dp; // as matérias abrem dentro da lista: a rolagem é uma só
}

// Guarda a rolagem da tela construída no último quadro, que está sendo deixada.
static void app_view_leave(App *app)
{
    f32 *slot = app_view_scroll_slot(app, &app->state);
    if (slot != nullptr && app->content_id != 0) {
        *slot = ui_scroll(app->ui, app->content_id).target / app->scale;
    }
}

// Põe em `state` o que está aberto na aba `screen` (a nota de Notas; nas outras, nada).
static void app_state_set_materia(App_State *state, App_Screen screen, i32 materia)
{
    if (screen == APP_SCREEN_NOTAS) {
        state->note = materia;
    }
}

// Troca de tela agora (teclado, antes da construção); `materia` é o que fica aberto na aba nova
// (a matéria de Materiais, a nota de Notas; -1 = a lista).
static void app_navigate(App *app, App_Screen screen, i32 materia, App_Enter enter)
{
    App_State to = app->state;
    to.screen = screen;
    app_state_set_materia(&to, screen, materia);
    if (to.screen == app->state.screen &&
        app_screen_materia(&to, screen) == app_screen_materia(&app->state, screen)) {
        return;
    }
    bool new_view = app_view_code(&to) != app_view_code(&app->state);
    if (new_view) {
        app_view_leave(app);
    }
    // O chamado do assistente (preparar o dia aberto) é do Cronograma: fora dele, o botão sossega e
    // o pedido sai, em vez de oferecer no Edital a preparação de um dia que a tela não mostra.
    if (app->state.screen == APP_SCREEN_CRONOGRAMA && screen != APP_SCREEN_CRONOGRAMA) {
        app_assistant_call_cancel(app);
    }
    if (!app_screen_has_detail(screen) || materia >= 0) {
        app->focus_card = false; // o foco só vai ao cartão na volta à lista
    }
    app->state.screen = screen;
    app_state_set_materia(&app->state, screen, materia);
    app->state.from_crono = false;
    app->state.from_note = false;
    if (new_view) {
        app->enter = enter;
    }
}

static void app_request_screen(App *app, App_Screen screen)
{
    if (app_screen_has_detail(screen) && app->state.screen == screen) {
        app_state_set_materia(&app->next, screen, -1); // a mesma aba de novo: volta à lista
    }
    app->next.screen = screen;
    app->next.from_crono = false;
    app->next.from_note = false;
    app->next_enter = APP_ENTER_MENU;
}

// A tela que o menu mostra como escolhida: a matéria aberta por uma linha "No edital" continua no
// Cronograma (ou em Notas, se veio de uma nota).
static App_Screen app_menu_screen(const App *app)
{
    if (app->state.from_crono) {
        return APP_SCREEN_CRONOGRAMA;
    }
    return app->state.from_note ? APP_SCREEN_NOTAS : app->state.screen;
}

// O foco do teclado está visível agora (o anel aparece).
static bool app_focus_visible(const App *app)
{
    return ui_signal(app->ui, ui_focus_id(app->ui)).focus_visible;
}

// Volta da matéria aberta (Materiais) ou da nota lida à lista, ou do que o Cronograma abriu (o
// Edital por uma linha "No edital", uma nota, um simulado: state.from_crono) ao Cronograma, ou do
// Edital aberto por uma nota à nota. `focus_visible`: o foco do teclado estava visível e vai ao
// cartão da matéria (no Cronograma, à linha que abriu a tela). `now`: teclado (já neste quadro) ou
// clique (no seguinte).
static void app_go_back(App *app, bool focus_visible, bool now)
{
    App_Screen screen = app->state.screen;
    if (screen != APP_SCREEN_CRONOGRAMA && app->state.from_crono) {
        app->crono_focus_back = focus_visible; // à linha que abriu a tela
        // A nota lida a partir do Cronograma não fica aberta na aba Notas (o estado de agora só
        // muda depois de deixar a tela: o clique chega no meio da construção dela).
        if (now) {
            app_navigate(app, APP_SCREEN_CRONOGRAMA, -1, APP_ENTER_BACK);
            app_state_set_materia(&app->state, APP_SCREEN_NOTAS, -1);
        } else {
            app->next.screen = APP_SCREEN_CRONOGRAMA;
            app->next.from_crono = false;
            app->next_enter = APP_ENTER_BACK;
        }
        app_state_set_materia(&app->next, APP_SCREEN_NOTAS, -1);
        return;
    }
    if (screen == APP_SCREEN_EDITAL && app->state.from_note) {
        // De volta à leitura da nota que abriu o Edital (state.note continua o dela).
        if (now) {
            app_navigate(app, APP_SCREEN_NOTAS, app->state.note, APP_ENTER_BACK);
        } else {
            app->next.screen = APP_SCREEN_NOTAS;
            app->next.from_note = false;
            app->next_enter = APP_ENTER_BACK;
        }
        return;
    }
    i32 materia = app_screen_materia(&app->state, screen);
    if (materia < 0) {
        return;
    }
    app->forward_materia = materia;
    app->forward_screen = screen;
    app->focus_card = focus_visible;
    app->focus_card_index = materia;
    if (now) {
        app_navigate(app, screen, -1, APP_ENTER_BACK);
    } else {
        app_state_set_materia(&app->next, screen, -1);
        app->next_enter = APP_ENTER_BACK;
    }
}

// Avançar: reabre a matéria (ou a nota) de onde se voltou (só na lista da mesma aba).
static void app_go_forward(App *app)
{
    App_Screen screen = app->state.screen;
    i32 materia = app->forward_materia;
    u32 count = screen == APP_SCREEN_NOTAS ? (u32) app->notes.opened_count
                                           : (app->has_cargo ? app->cargo.materia_count : 0u);
    if (screen != app->forward_screen || app_screen_materia(&app->state, screen) >= 0 ||
        materia < 0 || !app->has_cargo || (u32) materia >= count) {
        return;
    }
    app->forward_materia = -1;
    app_navigate(app, screen, materia, APP_ENTER_OPEN);
}

// A matéria do cargo a que a chave completa `key` pertence (a própria matéria ou um item abaixo
// dela); -1 se nenhuma.
static i32 app_materia_of(const App *app, Str8 key)
{
    for (u32 i = 0; app->has_cargo && i < app->cargo.materia_count; i++) {
        Str8 materia = app->cargo.materias[i].key;
        if (str8_equal(key, materia) || (str8_starts_with(key, materia) && key.len > materia.len &&
                                         key.data[materia.len] == '/')) {
            return (i32) i;
        }
    }
    return -1;
}

// Abre o item `key` no Edital no quadro seguinte: a matéria dele (as outras ficam como estão), com
// os grupos acima abertos e a linha em foco e à vista (o anel aparece mesmo com o mouse). Quem
// chama diz de onde veio (from_crono, from_note: o voltar volta para lá). false se a chave não
// está no edital em memória (saiu numa reimportação com o app aberto).
static bool app_open_topic(App *app, Str8 key)
{
    i32 m = app_materia_of(app, key);
    if (m < 0) {
        return false;
    }
    App_Materia *materia = &app->materias[m];
    Db_Item *item = materia->item;
    while (!str8_equal(item->key, key)) {
        Db_Item *next = nullptr;
        for (u32 i = 0; i < item->child_count && next == nullptr; i++) {
            Db_Item *child = &item->children[i];
            if (str8_equal(child->key, key) ||
                (str8_starts_with(key, child->key) && key.len > child->key.len &&
                 key.data[child->key.len] == '/')) {
                next = child;
            }
        }
        if (next == nullptr) {
            return false;
        }
        if (item != materia->item && !app_item_is_open(item)) {
            app_set_open(app, item, true);
        }
        item = next;
    }
    if (item != materia->item && item->child_count > 0 && !app_item_is_open(item)) {
        app_set_open(app, item, true);
    }
    materia->first_visit = false; // os assuntos abertos são os do caminho até o item
    app_set_materia_open(app, m, true);
    if (item != materia->item) {
        materia->focus = item;
        app->reveal_item = item;
    }
    app->forward_materia = -1;
    app->next.screen = APP_SCREEN_EDITAL;
    app->next_enter = APP_ENTER_OPEN;
    return true;
}

// ---- O "mostrar" de um agente -------------------------------------------------------------------

// O dono está num popup ou resolvendo (a prova de um simulado, uma bateria): o "mostrar" espera ele
// sair, para não tirar ninguém do meio de uma resposta.
static bool app_agent_show_waits(const App *app)
{
    return ui_modal_active(app->ui) ||
           (app->state.screen == APP_SCREEN_SIMULADOS && app->sim.view == APP_SIM_PROVA) ||
           (app->state.screen == APP_SCREEN_QUESTOES && app->quest.view == APP_QUEST_SOLVE);
}

// O "mostrar" pendente de um agente (app_agent_show_load), como um clique do dono no fim do quadro
// (os mesmos caminhos: abrir uma nota, uma bateria, um tópico no Edital): a tela e o alvo dela, ou
// só a tela quando o alvo não abre (a chave saiu do banco depois de a ferramenta conferir).
static void app_agent_show_apply(App *app)
{
    if (!app->agent_show.pending || app_agent_show_waits(app)) {
        return;
    }
    app->agent_show.pending = false;
    App_Screen screen = app->agent_show.screen;
    Str8 target = str8(app->agent_show.target, app->agent_show.target_len);
    bool opened = false;
    if (target.len > 0) {
        switch (screen) {
        case APP_SCREEN_CRONOGRAMA: {
            App_DateTime date = {0};
            if (app_date_parse_iso(target, &date)) {
                crono_go_to(app, app_date_days(date), false);
            }
            break;
        }
        case APP_SCREEN_EDITAL:
            opened = app_open_topic(app, target);
            break;
        case APP_SCREEN_NOTAS:
            app_open_note(app, target);
            opened = true;
            break;
        case APP_SCREEN_QUESTOES:
            app_open_battery(app, target); // a aba de Questões a abre no tick seguinte
            opened = true;
            break;
        case APP_SCREEN_MATERIAIS: {
            i32 m = app_materia_of(app, target);
            if (m >= 0 && str8_equal(app->materias[m].item->key, target)) {
                app->materias[m].mat_open = true; // a carga vem no passo de dados (app_mat_prepare)
                app->mat.last = m;
            }
            break;
        }
        case APP_SCREEN_SIMULADOS:
            app_open_simulado(app, target, app->agent_show.what); // no tick seguinte
            opened = true;
            break;
        default:
            break;
        }
    }
    if (!opened) {
        app_request_screen(app, screen);
        app->next_enter = APP_ENTER_OPEN;
    }
    app_request_frame(app);
}

// Cabeçalho das telas do menu (título em serifa, sem ícone), a divisória e o espaço até o
// conteúdo: régua em topo + 88 e conteúdo em topo + 116 (compacto: + 64 e + 84).
static void app_screen_header(App *app, App_Screen screen, Str8 subtitle,
                              const App_Progress *progress)
{
    bool compact = app->layout.compact;
    const App_ScreenInfo *info = &APP_SCREENS[screen];
    app_page_header(app, info->title, subtitle, progress);
    app_space_y(app, compact ? 20.0f : 32.0f);
    app_divider(app);
    app_space_y(app, compact ? 19.0f : 27.0f);
}

// ---- Passo de dados ----------------------------------------------------------------------------
// As telas relêem o banco antes da construção do quadro, só quando precisam (App_ScreenInfo.load):
// ao entrar e quando a geração de um domínio delas (App.gens) passou da que viram (App.seen).

// Algum domínio da tela `screen` mudou desde a última carga dela.
static bool app_screen_stale(const App *app, App_Screen screen)
{
    u32 domains = APP_SCREENS[screen].domains;
    for (u32 d = 0; d < DB_DOMAIN_COUNT; d++) {
        if ((domains & (1u << d)) != 0 && app->seen[screen][d] != app->gens[d]) {
            return true;
        }
    }
    return false;
}

// A tela atual relida no passo de dados seguinte, como se um domínio dela tivesse mudado: o "Tentar
// de novo" dos estados de falha (app_state_load_error). Cada tela relê o que relê com uma mudança
// de fora.
static void app_screen_invalidate(App *app)
{
    App_Screen screen = app->state.screen;
    for (u32 d = 0; d < DB_DOMAIN_COUNT; d++) {
        app->seen[screen][d] = app->gens[d] - 1u;
    }
    app_request_frame(app);
}

// O passo de dados da tela atual, antes de ui_begin. A tela fica em dia com as gerações de agora;
// o que mudar durante a carga (ela mesma grava) já conta para a próxima.
static void app_screen_load(App *app)
{
    App_Screen screen = app->state.screen;
    const App_ScreenInfo *info = &APP_SCREENS[screen];
    bool entering = app->view_built != app_view_code(&app->state);
    bool stale = app_screen_stale(app, screen);
    memcpy(app->seen[screen], app->gens, sizeof(app->gens));
    app->loaded_screens |= 1u << screen;
    if (info->load != nullptr) {
        info->load(app, entering, stale);
    }
}

// A tela `screen` fora de vista, pronta para a visita seguinte só desenhar: o passo de dados dela
// (sem ser uma entrada) e o que ela ainda leria (`warm`). A tela atual não muda.
static void app_screen_prepare(App *app, App_Screen screen)
{
    const App_ScreenInfo *info = &APP_SCREENS[screen];
    if (screen != app->state.screen) {
        bool stale = app_screen_stale(app, screen);
        memcpy(app->seen[screen], app->gens, sizeof(app->gens));
        app->loaded_screens |= 1u << screen;
        if (info->load != nullptr) {
            info->load(app, false, stale);
        }
    }
    if (info->warm != nullptr && info->warm(app, false)) {
        (void) info->warm(app, true);
    }
}

// Tempo sem entrada até o app parado preparar as telas que ficaram velhas: um usuário que ainda
// mexe não espera pela carga de outra tela.
#define APP_REFRESH_IDLE_US 500000u

// A primeira tela já carregada com o que preparar (velha fora de vista, ou `warm` pendente);
// APP_SCREEN_COUNT se nenhuma.
static App_Screen app_screen_pending(App *app)
{
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        const App_ScreenInfo *info = &APP_SCREENS[s];
        if ((app->loaded_screens & (1u << s)) == 0) {
            continue;
        }
        bool away = s != app->state.screen && app_screen_stale(app, (App_Screen) s);
        if (away || (info->warm != nullptr && info->warm(app, false))) {
            return (App_Screen) s;
        }
    }
    return APP_SCREEN_COUNT;
}

// O app parado (nenhuma entrada há APP_REFRESH_IDLE_US, nada animando): prepara uma tela por
// quadro, para que o que um agente mudou já esteja na memória quando o dono voltar a ela. Antes
// disso, só pede o despertar.
static void app_screens_refresh(App *app)
{
    if (app->db == nullptr || app->building) {
        return;
    }
    App_Screen screen = app_screen_pending(app);
    if (screen == APP_SCREEN_COUNT) {
        return;
    }
    u64 idle_at = app->input_at_us + APP_REFRESH_IDLE_US;
    if (app->time_us < idle_at) {
        app_wake_at(app, idle_at);
        return;
    }
    app_screen_prepare(app, screen);
    App_Screen next = app_screen_pending(app);
    if (next != APP_SCREEN_COUNT && next != screen) {
        // A próxima no quadro seguinte. A mesma de novo (a carga dela deixou a tela velha) espera
        // a entrada seguinte: o app parado nunca gira à toa.
        app_wake_at(app, app->time_us);
    }
}

u32 app_prepare_steps(void) { return APP_SCREEN_COUNT; }

Str8 app_prepare_label(u32 step)
{
    ASSERT(step < APP_SCREEN_COUNT);
    return APP_SCREENS[step].preparing;
}

void app_prepare(App *app, u32 step)
{
    ASSERT(app != nullptr && step < APP_SCREEN_COUNT);
    if (app->db != nullptr) {
        app_screen_prepare(app, (App_Screen) step);
    }
}

// O edital foi relido (app_cargo_reload): cada tela passa os índices dela pelo mapa.
static void app_screens_invalidate(App *app, const i32 *map, u32 old_count, bool switched)
{
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        if (APP_SCREENS[s].invalidate != nullptr) {
            APP_SCREENS[s].invalidate(app, map, old_count, switched);
        }
    }
}
