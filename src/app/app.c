// app.c — o aplicativo (ver app.h): as partes da implementação, o estado, o teclado e o ciclo do
// quadro.
//
// Partes, na ordem em que entram na unidade de compilação:
//
//   app_internal.h   tipos internos (estado, tema, estilos de texto, edital, sessão, telas)
//   app_theme.c      tokens de cor, opacidades, medidas e estilos de texto
//   app_fonts.c      fontes embutidas e a carga delas
//   app_icons.c      índice de ícones (nome → código) e os ícones do app
//   app_format.c     porcentagem, pontos, plurais, cronômetro
//   app_date.c       datas: dia da semana, validação, datas do banco, dia de estudo, por extenso
//   app_data.c       banco: preferências, edital em memória, marcações, "Marcar todos", a semana
//                    do Cronograma e o progresso dela, aviso
//   app_io.c         pedidos ao sistema: rede, abrir com o programa padrão, seletor de arquivo
//   app_images.c     imagens (miniaturas JPEG) decodificadas no tamanho de tela, com cache LRU
//   app_material.c   Materiais e o banco: durações, links, cargas, Estudado, excluir e desfazer,
//                    a fila do cache do YouTube
//   app_mat_row.c    o que a linha de material tem de comum em Materiais e no Cronograma: a prévia
//                    16:9, a linha de apoio e os controles Estudado e Acessar
//   app_mat_search.c a busca em memória de Materiais (regras, relevância, trechos a realçar)
//   app_pecas.c      peças sem moldura (divisória, seção, linha de lista, tons de resposta)
//   app_widgets.c    componentes compartilhados (cabeçalho, botões, caixa de marcar, campos de
//                    texto, popup, combobox, ...)
//   app_doc*.c       o renderizador de documento (markdown das notas): composição em caixas com
//                    cache (app_doc.c: texto corrido e lacunas; app_doc_blocks.c: blocos;
//                    app_doc_chart.c: leitura dos gráficos; app_doc_desenho.c: os desenhos em SVG;
//                    app_doc_estudo.c: cartões e testes) e o quadro (app_doc_view.c: alturas,
//                    alvos, desenho)
//   app_chart*.c     composição e inspeção de gráficos, cache das telas e componentes de síntese
//   app_screens.c    tabela das telas, navegação e o cabeçalho das telas do menu
//   app_vazio.c      a cena dos estados vazios (a ilustração, o título, o texto, a régua)
//   app_notificacoes*.c as notificações: o modelo, o lugar, o tempo, as duas pilhas e os cartões
//   screens/*.c      uma função por tela (a matéria aberta é parte do Edital; a de Materiais e o
//                    popup Cadastrar/Editar, de Materiais; a leitura de uma nota, de Notas)
//   app_menu.c       o menu de contexto do texto (clique direito: copiar, selecionar tudo...)
//   app_shell.c      geometria, menu lateral e trilho, coluna de conteúdo, aviso e painel F12
//
// Memória: uma arena permanente (o App, as faces, o índice de ícones), uma do quadro (zerada no
// começo de cada app_frame: árvore da UI, comandos de desenho, textos formatados), uma do edital
// carregado, uma para a tabela de linhas da matéria (vive de um quadro para o seguinte), uma para
// o desfazer, uma para o aviso e três do Cronograma (a semana carregada, o aberto ou recolhido de
// cada bloco durante a sessão e a tabela de linhas do plano). O estado da UI e o cache de glifos
// têm arenas próprias.
//
// Quando as coisas mudam: o teclado (atalhos, voltar, setas da lista e da árvore) é tratado
// antes da construção da UI e já vale no próprio quadro (o do Cronograma também: dias, setas no
// plano, metas, F, Ctrl+Enter); as teclas que o app usa saem da entrada que a UI vê. Cliques nas
// linhas da matéria também são resolvidos antes de a matéria ser construída (pela tabela do quadro
// anterior). Os demais cliques (trocar de tela, de tema, de escala) ficam em App.next e valem a
// partir do quadro seguinte, que o app pede na hora: o quadro em que o clique acontece fica
// coerente do começo ao fim.

#include "app/app.h"
#include "app/app_internal.h"
#include "import/import.h" // o pedido de análise de um edital (o PDF copiado, Configurações)
#include "jpeg/jpeg.h"
#include "markdown/markdown.h"
#include "math/math.h"
#include "svg/svg.h"
#include "png/png.h"
#include "raster/raster.h"

#include "app/app_theme.c"
#include "app/app_fonts.c"
#include "app/app_icons.c"
#include "app/app_format.c"
#include "app/app_date.c"
#include "app/app_data.c"
#include "app/app_io.c"
#include "app/app_images.c"
#include "app/app_fundo.c"
#include "app/app_material.c"
#include "app/app_widgets.c"
#include "app/app_pecas.c"
#include "app/app_selos.c"
#include "app/app_cartao.c"
#include "app/app_mat_row.c"
#include "app/app_mat_search.c"
#include "app/app_doc.c"
#include "app/app_doc_blocks.c"
#include "app/app_chart.c"
#include "app/app_chart_interaction.c"
#include "app/app_doc_chart.c"
#include "app/app_doc_desenho.c"
#include "app/app_doc_estudo.c"
#include "app/app_doc_view.c"
#include "app/app_chart_view.c"
#include "app/app_estrela.c"
#include "app/app_logo.c"
#include "app/app_questoes.c"
#include "app/app_screens.c"
#include "app/app_vazio.c"
#include "app/app_notificacoes.c"
#include "app/app_assistente.c"
#include "app/app_atualizacao.c"
#include "app/app_notificacoes_desenho.c"
#include "app/app_assistente_desenho.c"
#include "app/app_discursivas.c"
#include "app/app_tinta.c"
#include "app/app_tinta_painel.c"
#include "app/screens/cronograma.c"
#include "app/screens/materia.c"
#include "app/screens/edital.c"
#include "app/screens/notas.c"
#include "app/screens/questoes_componentes.c"
#include "app/screens/questoes_alternativas.c"
#include "app/screens/questoes_resolver.c"
#include "app/screens/questoes_fim.c"
#include "app/screens/discursivas_folha.c"
#include "app/screens/discursivas_correcao.c"
#include "app/screens/discursivas.c"
#include "app/screens/questoes_home.c"
#include "app/screens/questoes.c"
#include "app/screens/materiais_busca.c"
#include "app/screens/materiais.c"
#include "app/screens/material_popup.c"
#include "app/screens/simulados.c"
#include "app/screens/evolucao.c"
#include "app/screens/configuracoes.c"
#include "app/app_tutorial.c"
#include "app/app_tutorial_desenho.c"
#include "app/app_tutorial_terminal.c"
#include "app/app_vitrine.c"
#include "app/app_menu.c"
#include "app/app_confirm.c"
#include "app/app_shell.c"
#include "app/app_abertura.c"

// Passos de Ctrl+= e Ctrl+- (docs/design-visual.md), em ordem crescente.
static const f32 APP_ZOOM_STEPS[] = {0.8f, 0.9f, 1.0f, 1.1f, 1.25f, 1.5f, 1.75f, 2.0f};

// Tolerância ao comparar o zoom com os passos (valores vindos de app_set_zoom, por exemplo).
#define APP_ZOOM_EPSILON 0.001f

// Nenhuma tela construída ainda (o primeiro quadro é sempre uma entrada).
#define APP_VIEW_NONE 0xFFFFFFFFu

// ---- Ciclo de vida -----------------------------------------------------------------------

App *app_create(const App_Config *config)
{
    ASSERT(config != nullptr);
    Arena *arena = arena_create(0);
    App *app = PUSH_STRUCT(arena, App);
    app->arena = arena;
    app->db = config->db;
    app->db_error = str8_copy(arena, config->db_error);
    app->update.enabled = config->updates;
    if (!app_fonts_load_embedded(arena, &app->fonts) || !app_icons_load(app)) {
        arena_destroy(arena);
        return nullptr;
    }
    app->frame_arena = arena_create(0);
    app->cargo_arena = arena_create(0);
    app->rows_arena = arena_create(0);
    app->undo_arena = arena_create(0);
    app->notice_arena = arena_create(0);
    app->crono_arena = arena_create(0);
    app->crono_keep_arena = arena_create(0);
    app->crono_rows_arena = arena_create(0);
    app->study_arena = arena_create(0);
    app->study_spare = arena_create(0);
    app->mat.arena = arena_create(0);
    app->mat.keep_arena = arena_create(0);
    app->mat.rows_arena = arena_create(0);
    app->doc_keep_arena = arena_create(0);
    app->quest.home_arena = arena_create(0);
    app->quest.list_arena = arena_create(0);
    app->quest.nav_materia = -1;
    app->quest.nav_topic = -1;
    app->quest.home_scroll = -1.0f;
    app->quest.battery_arena = arena_create(0);
    app->quest.result_arena = arena_create(0);
    app->quest.discs_arena = arena_create(0);
    app->quest.docs_for = UINT32_MAX;
    app->disc.open_arena = arena_create(0);
    app->disc.answer_arena = arena_create(0);
    app->disc.edit_arena = arena_create(0);
    app->disc.mark_hot = -1;
    app->disc.mark_pick = -1;
    app->notes.arena = arena_create(0);
    app->notes.note_arena = arena_create(0);
    app->notes.keep_arena = arena_create(0);
    app->notes.rows_arena = arena_create(0);
    app->notes.about_arena = arena_create(0);
    app->notes.open = -1;
    app->mat.last = -1;
    for (u32 i = 0; i < APP_MAT_LOADS; i++) {
        app->mat.loads[i].materia = -1;
    }
    app->mat.queue_due = config->db != nullptr; // o cache retoma ao abrir o app
    app->ui = ui_create();
    app->notifs.overlay_ui = ui_create();
    app->font_cache = font_cache_create(0);
    app->state = (App_State) {
        .screen = APP_SCREEN_CRONOGRAMA,
        .note = -1,
        .theme = APP_THEME_SYSTEM,
        .zoom = 1.0f,
    };
    app->saved = app->state;
    app->forward_materia = -1;
    app->focus_card_index = -1;
    app->view_built = APP_VIEW_NONE;
    app->day_turn = APP_DAY_TURN_DEFAULT;
    app->crono_built_week = -1;
    app_ink_init(app);
    app_settings_load(app);
    app_ink_load_prefs(app);
    app_cargo_load(app);
    app_writes_load_pending(app); // o que o banco ocupado segurou da última vez
    return app;
}

void app_attach_db(App *app, Db *db, Str8 db_error)
{
    ASSERT(app != nullptr && app->db == nullptr);
    app->db = db;
    app->db_error = str8_copy(app->arena, db_error);
    // A marca de fechamento sujo (db.h): se o app não chegar a app_destroy, a abertura seguinte
    // confere o banco inteiro. Sem ela o app funciona igual; só perde essa conferência.
    Str8 mark_error = {};
    if (db != nullptr && !db_mark_open(db, app->frame_arena, &mark_error)) {
        LOG_WARN("%.*s", (int) mark_error.len, (const char *) mark_error.data);
    }
    app->mat.queue_due = db != nullptr; // o cache retoma ao abrir o app
    app_settings_load(app);
    app_ink_load_prefs(app);
    app_cargo_load(app);
    app_writes_load_pending(app); // o que o banco ocupado segurou da última vez
}

void app_destroy(App *app)
{
    if (app == nullptr) {
        return;
    }
    app_tour_destroy(app); // o banco de verdade volta antes das últimas gravações
    disc_draft_keep(app);  // a folha aberta guarda o rascunho, que a fila grava abaixo
    sim_essay_keep(app);   // e a folha aberta na prova do simulado, a dela
    // O que o banco ocupado segurou, antes de qualquer tela devolver a memória dela: uma gravação
    // que passa atualiza o estado de quem a fez (a bateria aberta, em quest_written).
    app_writes_flush(app, APP_WRITES_CLOSE_TRIES);
    app_chart_close_all(app);
    app_doc_close(app->preview);
    app_assistant_destroy(app);
    app_ink_destroy(app);
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        if (APP_SCREENS[s].destroy != nullptr) {
            APP_SCREENS[s].destroy(app);
        }
    }
    // Depois da última gravação: o banco foi fechado direito.
    Str8 mark_error = {};
    if (app->db != nullptr && !db_mark_closed(app->db, app->frame_arena, &mark_error)) {
        LOG_WARN("%.*s", (int) mark_error.len, (const char *) mark_error.data);
    }
    app_backdrop_destroy(app);
    arena_destroy(app->doc_keep_arena);
    app_images_destroy(app);
    arena_destroy(app->writes.arena);
    arena_destroy(app->io.chosen_arena);
    ui_destroy(app->notifs.overlay_ui);
    ui_destroy(app->ui);
    font_cache_destroy(app->font_cache); // antes das faces, que moram na arena permanente
    arena_destroy(app->crono_rows_arena);
    arena_destroy(app->study_arena);
    arena_destroy(app->study_spare);
    arena_destroy(app->crono_keep_arena);
    arena_destroy(app->crono_arena);
    arena_destroy(app->notice_arena);
    arena_destroy(app->undo_arena);
    arena_destroy(app->rows_arena);
    arena_destroy(app->cargo_arena);
    arena_destroy(app->frame_arena);
    arena_destroy(app->arena); // o próprio App mora nela
}

// ---- Estado ------------------------------------------------------------------------------
// Controle direto (headless e testes): vale como estado inicial e não é gravado no banco.

void app_set_screen(App *app, App_Screen screen)
{
    ASSERT(app != nullptr && screen < APP_SCREEN_COUNT);
    app->state.screen = screen;
}

App_Screen app_screen(const App *app)
{
    ASSERT(app != nullptr);
    return app->state.screen;
}

void app_set_theme(App *app, App_ThemeChoice theme)
{
    ASSERT(app != nullptr && theme <= APP_THEME_DARK);
    app->state.theme = theme;
    app->saved.theme = theme;
}

void app_set_zoom(App *app, f32 zoom)
{
    ASSERT(app != nullptr);
    app->state.zoom = isfinite(zoom) ? f32_clamp(zoom, APP_ZOOM_MIN, APP_ZOOM_MAX) : 1.0f;
    app->saved.zoom = app->state.zoom;
}

void app_set_reduce_motion(App *app, bool reduce)
{
    ASSERT(app != nullptr);
    app->state.reduce_motion = reduce;
    app->saved.reduce_motion = reduce;
}

bool app_open_materia(App *app, Str8 key)
{
    ASSERT(app != nullptr);
    for (u32 i = 0; app->has_cargo && i < app->cargo.materia_count; i++) {
        if (str8_equal(app->cargo.materias[i].key, key)) {
            if (app->state.screen == APP_SCREEN_MATERIAIS) {
                app->materias[i].mat_open = true; // a carga vem ao construir (app_mat_prepare)
                app->mat.last = (i32) i;
            } else {
                app->state.screen = APP_SCREEN_EDITAL;
                app_set_materia_open(app, (i32) i, true);
            }
            return true;
        }
    }
    return false;
}

void app_show_document(App *app, Str8 key, Str8 markdown, const Db_NoteImage *images,
                       u32 image_count)
{
    ASSERT(app != nullptr);
    app_doc_close(app->preview);
    app->preview = app_doc_open(app, key, markdown, images, image_count, 0);
    app->state.screen = APP_SCREEN_NOTAS;
}

bool app_show_note(App *app, Str8 key)
{
    ASSERT(app != nullptr);
    if (app->db == nullptr) {
        return false;
    }
    TempArena scratch = scratch_begin(nullptr, 0);
    Db_Note note = {0};
    Str8 error = {0};
    bool ok = db_load_note(app->db, scratch.arena, key, &note, &error);
    if (ok) {
        app_doc_close(app->preview); // a leitura no lugar de um documento solto
        app->preview = nullptr;
        app->state.screen = APP_SCREEN_NOTAS;
        app->state.note = notes_slot(app, key);
    } else {
        LOG_WARN("nota %.*s: %.*s", (int) key.len, (const char *) key.data, (int) error.len,
                 (const char *) error.data);
    }
    scratch_end(scratch);
    return ok;
}

void app_edit_material(App *app, Str8 key)
{
    ASSERT(app != nullptr);
    (void) app_mat_keep(app->mat.edit_request, &app->mat.edit_request_len,
                        sizeof(app->mat.edit_request), key); // chave longa demais: nenhum pedido
}

void app_open_battery(App *app, Str8 battery_key)
{
    ASSERT(app != nullptr);
    quest_request_battery(app, battery_key);
}

void app_open_discursive(App *app, Str8 key)
{
    ASSERT(app != nullptr);
    if (key.len == 0) {
        app->quest.act = APP_QUEST_ACT_HOME_TAB;
        app->quest.act_arg = APP_QUEST_TAB_STOCK;
        if (app->state.screen != APP_SCREEN_QUESTOES) {
            app_navigate(app, APP_SCREEN_QUESTOES, -1, APP_ENTER_OPEN);
        }
        return;
    }
    disc_request_open(app, key);
}

Str8 app_questoes_stage(const App *app)
{
    ASSERT(app != nullptr);
    const App_Quest *q = &app->quest;
    if (app->state.screen != APP_SCREEN_QUESTOES) {
        return (Str8) {0};
    }
    if (q->view == APP_QUEST_DISC) {
        // A discursiva aberta: escrevendo, ou o estado da resposta mostrada.
        const App_Disc *d = &app->disc;
        bool curta = d->open_ok && d->d.kind == DB_DISC_CURTA;
        if (!d->open_ok) {
            return S8("discursiva");
        }
        if (d->writing) {
            return curta ? S8("discursiva-curta") : S8("discursiva-folha");
        }
        switch (d->answer.state) {
        case DB_DISC_CORRECTED:
            return S8("discursiva-corrigida");
        case DB_DISC_CHECKED:
            return S8("discursiva-conferida");
        case DB_DISC_PENDING:
            return S8("discursiva-aguardando");
        case DB_DISC_NONE:
            break;
        }
        return S8("discursiva");
    }
    if (q->view == APP_QUEST_HOME) {
        // Os níveis da capa (as matérias fechadas são a captura sem etapa; com um cartão aberto,
        // "materia").
        if (q->home_tab == APP_QUEST_TAB_HISTORY) {
            return S8("aba-historico");
        }
        if (q->nav_topic >= 0) {
            return S8("topico");
        }
        for (u32 i = 0; app->has_cargo && i < app->cargo.materia_count; i++) {
            if (app->materias[i].quest_open) {
                return S8("materia");
            }
        }
        return (Str8) {0};
    }
    if (q->view == APP_QUEST_END) {
        return S8("fim");
    }
    if (q->reviewing) {
        return S8("revisao");
    }
    const Db_Question *question = quest_current(q);
    return question != nullptr && question->answered ? S8("correcao") : S8("resolver");
}

Str8 app_screen_slug(App_Screen screen)
{
    ASSERT(screen < APP_SCREEN_COUNT);
    return APP_SCREENS[screen].slug;
}

Str8 app_screen_title(App_Screen screen)
{
    ASSERT(screen < APP_SCREEN_COUNT);
    return APP_SCREENS[screen].title;
}

static bool app_state_equal(const App_State *a, const App_State *b)
{
    return a->screen == b->screen && a->note == b->note && a->from_note == b->from_note &&
           a->theme == b->theme && a->zoom == b->zoom && a->perf_panel == b->perf_panel &&
           a->reduce_motion == b->reduce_motion && a->hide_questions == b->hide_questions &&
           a->menu_collapsed == b->menu_collapsed && a->skip_updates == b->skip_updates;
}

// O mais próximo de dois despertares (0 = nenhum).
static u64 app_wake_earliest(u64 a, u64 b)
{
    if (a == 0) {
        return b;
    }
    return b == 0 ? a : MIN(a, b);
}

// ---- Teclado e botões laterais ----------------------------------------------------------------

// O passo seguinte ao zoom atual na direção dada (> 0 aumenta); nos extremos, fica onde está.
static f32 app_zoom_step(f32 zoom, i32 direction)
{
    u32 count = ARRAY_COUNT(APP_ZOOM_STEPS);
    for (u32 i = 0; i < count; i++) {
        f32 step = direction > 0 ? APP_ZOOM_STEPS[i] : APP_ZOOM_STEPS[count - 1 - i];
        if (direction > 0 ? step > zoom + APP_ZOOM_EPSILON : step < zoom - APP_ZOOM_EPSILON) {
            return step;
        }
    }
    return zoom;
}

// Ctrl+Z: desfaz a última ação desfazível da tela atual enquanto o "Desfazer" dela está na tela.
static void app_undo(App *app)
{
    const App_ScreenInfo *screen = &APP_SCREENS[app->state.screen];
    if (screen->undo != nullptr && screen->undo(app, false)) {
        (void) screen->undo(app, true);
    }
}

// Atalhos globais (docs/design-visual.md, "Teclado e mouse"). Valem com Ctrl e sem Alt nem
// Super: no Windows o AltGr chega como Ctrl+Alt, e AltGr+1 é um caractere, não um atalho. Shift
// é aceito (no layout americano, "+" é Shift+=). Devolve true se a tecla foi usada.
static bool app_handle_shortcut(App *app, const InputEvent *event, App_FrameOutput *output)
{
    constexpr u32 shortcut_mods = MOD_CTRL | MOD_ALT | MOD_SUPER;
    u32 mods = event->mods & shortcut_mods;
    if (event->key == KEY_F12 && mods == 0) {
        if (!event->repeat) { // segurar F12 não pisca o painel
            app->state.perf_panel = !app->state.perf_panel;
        }
        return true;
    }
    if (mods != MOD_CTRL) {
        return false;
    }
    u32 digit = (u32) event->key - (u32) KEY_DIGIT_1; // Ctrl+1 é a primeira tela
    if (event->key >= KEY_DIGIT_1 && digit < (u32) APP_SCREEN_COUNT) {
        App_Screen screen = (App_Screen) digit;
        // Notas de novo: volta à lista; outra aba: a nota que ela tinha aberta (o Edital e
        // Materiais abrem as matérias no lugar: a tela é uma só).
        bool again = screen == app->state.screen;
        app_navigate(app, screen, again ? -1 : app_screen_materia(&app->state, screen),
                     APP_ENTER_MENU);
        return true;
    }
    switch (event->key) {
    case KEY_EQUALS:
    case KEY_PLUS:
        app->state.zoom = app_zoom_step(app->state.zoom, +1);
        return true;
    case KEY_MINUS:
        app->state.zoom = app_zoom_step(app->state.zoom, -1);
        return true;
    case KEY_DIGIT_0:
        app->state.zoom = 1.0f;
        return true;
    case KEY_Q:
        output->quit = true;
        return true;
    case KEY_B:
        // Na folha de uma discursiva (o campo rico com foco), Ctrl+B é o negrito.
        if (app->disc.writing && ui_text_focused(app->ui)) {
            return false;
        }
        // Recolhe ou expande o menu (o botão do canto); na janela estreita o trilho é obrigatório.
        if (!event->repeat && !app->layout.narrow) {
            app->state.menu_collapsed = !app->state.menu_collapsed;
        }
        return true;
    case KEY_F:
        // Em Materiais: a busca (a lista e cada matéria).
        if (app->state.screen == APP_SCREEN_MATERIAIS && app->preview == nullptr) {
            app->mat.search.focus = true;
            return true;
        }
        // Na lista de notas: a busca. No recorte "Notas sobre" ela não aparece: volta a todas.
        if (app->state.screen == APP_SCREEN_NOTAS && app->state.note < 0 &&
            app->preview == nullptr) {
            if (app->notes.about_item.len > 0) {
                notes_clear_about(app);
            }
            app->notes.search.focus = true;
            return true;
        }
        // No Edital e na lista de Simulados: a busca do cabeçalho (app_list_header_begin).
        if (app->state.screen == APP_SCREEN_EDITAL && app->has_cargo && app->preview == nullptr) {
            app->edital_search.focus = true;
            return true;
        }
        if (app->state.screen == APP_SCREEN_SIMULADOS && app->sim.view == APP_SIM_LIST &&
            app->sim.search.ready && app->preview == nullptr) {
            app->sim.search.focus = true;
            return true;
        }
        return false;
    case KEY_Z:
        if (!event->repeat) {
            app_undo(app);
        }
        return true;
    case KEY_J:
        // O balão do assistente de IA (o botão do canto inferior direito).
        if (!event->repeat && app->db != nullptr) {
            App_Assistant *s = &app->assistant;
            if (s->open && !s->engaged) {
                s->engaged = true; // o balão esmaecido volta (com o foco no campo), sem fechar
                s->focus_input = true;
                app_request_frame(app);
            } else {
                app_assistant_set_open(app, !s->open);
            }
        }
        return true;
    default:
        return false;
    }
}

// Com um popup aberto (modal) ou um campo de texto com foco, as teclas são deles: o app só fica
// com F12 e Ctrl+Q e, num campo fora de popup, com os atalhos de tela e de zoom (Ctrl+Z é o
// desfazer do campo). Devolve true se a tecla foi usada.
static bool app_handle_layer_key(App *app, const InputEvent *event, App_FrameOutput *output,
                                 bool modal)
{
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER);
    bool global = (event->key == KEY_F12 && mods == 0) || (event->key == KEY_Q && mods == MOD_CTRL);
    if (global || (!modal && event->key != KEY_Z)) {
        return app_handle_shortcut(app, event, output);
    }
    if (modal && mods == 0 && config_chooser_key(app, event->key)) {
        return true; // ←/→ trocam o tipo em "Adicionar edital"
    }
    if (modal && app->mat.popup.modal.open && event->key == KEY_ENTER && mods == MOD_CTRL) {
        app->mat.popup.save_requested = true; // Ctrl+Enter salva o popup, de qualquer campo
        return true;
    }
    return false;
}

// Trata o que é do app (atalhos, voltar e avançar, setas da lista e da árvore, Ctrl segurado)
// e devolve a entrada que a UI vê: os mesmos eventos, menos as teclas que o app usou.
static Input app_handle_input(App *app, const Input *input, App_FrameOutput *output)
{
    // Do último quadro: um popup aberto ou um campo de texto com foco ficam com o teclado. O balão
    // expandido do assistente é modal sem ser um popup: a página atrás não recebe nada, mas os
    // textos dele (seleção, menu, Ctrl+A/C, a roda horizontal) continuam valendo (réplica 20b).
    bool modal = ui_modal_active(app->ui);
    bool bubble =
        modal && !ui_layer_modal_active(app->ui) && app->assistant.open && app->assistant.expanded;
    bool typing = ui_text_focused(app->ui);
    app->pasted = false;
    app->escape_pressed = false;
    Input filtered = *input;
    // Primeiro as marcações, com o mouse: ficam com os arrastos sobre a folha (nem o app nem a UI
    // veem a seleção de texto ou a alternativa), e o clique sem arrasto volta inteiro, aperto e
    // solto juntos no lugar do solto, para o app (o clique direito que risca a alternativa, o menu
    // de contexto, o começo da seleção) e para a UI, como qualquer clique. Um a mais na lista: o
    // aperto de um clique do mesmo quadro não entrou, então só o primeiro do quadro soma um.
    InputEvent *routed = PUSH_ARRAY(app->frame_arena, InputEvent, input->event_count + 2u);
    u32 routed_count = 0;
    app->ink.mods = input->mods;
    for (u32 i = 0; i < input->event_count; i++) {
        const InputEvent *event = &input->events[i];
        if (!modal && !typing) {
            InputEvent replay[2];
            App_InkMouse ink = app_ink_mouse(app, event, replay);
            if (ink == APP_INK_REPLAY) {
                routed[routed_count++] = replay[0];
                routed[routed_count++] = replay[1];
            }
            if (ink != APP_INK_PASS) {
                continue;
            }
        } else if (app->ink.pending || app->ink.drawing || app->ink.erasing) {
            app_ink_finish(app); // um modal ou um campo no meio do traço: ele acaba ali
        }
        routed[routed_count++] = *event;
    }
    InputEvent *events = PUSH_ARRAY(app->frame_arena, InputEvent, routed_count + 1u);
    u32 kept = 0;
    for (u32 i = 0; i < routed_count; i++) {
        const InputEvent *event = &routed[i];
        bool used = false;
        switch (event->kind) {
        case INPUT_EVENT_KEY_DOWN: {
            // Ctrl sozinho: conta do primeiro KEY_DOWN; qualquer outra tecla cancela.
            if (event->key == KEY_CTRL) {
                if (!event->repeat && (event->mods & ~MOD_CTRL) == 0) {
                    app->ctrl_since_us = app->time_us;
                }
                break;
            }
            app->ctrl_since_us = 0;
            u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
            if (event->key == KEY_ESCAPE && mods == 0) {
                app->escape_pressed =
                    true; // as dicas dos gráficos somem no Esc (e a UI tira o foco)
            }
            // Uma tecla anterior do mesmo quadro pode ter trocado de tela.
            const App_ScreenInfo *screen = &APP_SCREENS[app->state.screen];
            i32 tour = app_tour_key(app, event);
            if (tour > 0) {
                used = true; // o tutorial fica com o teclado (as telas atrás não respondem)
            } else if (tour < 0) {
                // O Tab e a ativação de um controle do tutorial: só a UI recebe.
            } else if (app->menu.open && mods == 0 && app_menu_key(app, event)) {
                used = true; // o menu de contexto aberto fica com as setas, Enter e Esc
            } else if (event->key == KEY_ESCAPE && mods == 0 && (!modal || bubble) &&
                       app->assistant.open &&
                       (!typing || ui_focus_id(app->ui) == app_assistant_input_id())) {
                app_assistant_set_open(app, false); // Esc fecha o balão (antes da tela)
                used = true;
            } else if (bubble && !typing && mods == MOD_CTRL && event->key == KEY_C &&
                       app_doc_copy(app)) {
                used = true;
            } else if (bubble && !typing && mods == MOD_CTRL && event->key == KEY_A &&
                       app_doc_select_all(app)) {
                used = true;
            } else if (modal || typing) {
                used = app_handle_layer_key(app, event, output, modal);
            } else if (mods == MOD_CTRL && event->key == KEY_C &&
                       (app_doc_copy(app) || disc_sheet_copy(app))) {
                used = true;
            } else if (mods == MOD_CTRL && event->key == KEY_A &&
                       (disc_sheet_select_all(app, true) || app_doc_select_all(app) ||
                        disc_sheet_select_all(app, false))) {
                used = true;
            } else if (app_ink_key(app, event)) {
                used = true; // as marcações (G, L, O, Esc, Ctrl+Z) antes dos atalhos e da tela
            } else if (app_handle_shortcut(app, event, output)) {
                used = true;
            } else if (mods == MOD_ALT && event->key == KEY_LEFT) {
                app_go_back(app, app_focus_visible(app), true);
                used = true;
            } else if (mods == MOD_ALT && event->key == KEY_RIGHT) {
                app_go_forward(app);
                used = true;
            } else if (screen->input != nullptr) {
                used = screen->input(app, event); // as teclas da tela (App_ScreenInfo)
            }
            break;
        }
        case INPUT_EVENT_KEY_UP:
            if (event->key == KEY_CTRL) {
                app->ctrl_since_us = 0;
            }
            break;
        case INPUT_EVENT_TEXT:
        case INPUT_EVENT_TEXT_EDITING:
            used = app_tour_holds(app); // no tutorial, os campos atrás não recebem o texto
            break;
        case INPUT_EVENT_PASTE:
            used = app_tour_holds(app);
            app->pasted = !used; // o link colado no popup é reconhecido na hora
            break;
        case INPUT_EVENT_MOUSE_WHEEL:
            if ((event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER)) == MOD_CTRL) {
                // Ctrl + roda: o zoom, um passo por "linha" da roda; o touchpad manda frações,
                // somadas até dar um passo. A página não rola.
                app->zoom_wheel += event->wheel.y;
                while (app->zoom_wheel >= 1.0f || app->zoom_wheel <= -1.0f) {
                    i32 direction = app->zoom_wheel > 0.0f ? +1 : -1;
                    app->state.zoom = app_zoom_step(app->state.zoom, direction);
                    app->zoom_wheel -= (f32) direction;
                }
                used = true;
                break;
            }
            app->zoom_wheel = 0.0f;
            // No tutorial, a roda rola dentro do destaque mais alto que a janela.
            if (app_tour_wheel(app, event->wheel.y)) {
                used = true;
                break;
            }
            // A roda horizontal (ou Shift + roda) sobre um bloco que rola na horizontal num
            // documento (código, tabela, fórmula larga): a rolagem vertical não a vê.
            used = (!modal || bubble) && app_doc_wheel(app, event);
            break;
        case INPUT_EVENT_FOCUS_GAINED:
            // O usuário voltou ao app (talvez depois de um agente importar um plano): confere o
            // banco neste quadro, antes da carga da tela.
            app->poll_due = true;
            break;
        case INPUT_EVENT_MOUSE_DOWN:
            app->ctrl_since_us = 0;
            if (modal && !bubble) {
                break; // voltar e avançar não passam por cima de um popup
            }
            if (event->button == MOUSE_BUTTON_LEFT) {
                if (!app->menu.open) {
                    // Começa uma seleção de texto (não consome); com o menu de contexto aberto, o
                    // clique é dele (o Copiar não pode perder a seleção que vai copiar).
                    app_doc_mouse_down(app, event);
                    disc_sheet_mouse_down(app, event);
                }
                app_assistant_mouse_down(app, event->position); // o balão em uso, ou não
            }
            if (event->button == MOUSE_BUTTON_RIGHT) {
                // A tela usa o clique direito primeiro (em Questões, riscar uma alternativa); sobre
                // um texto, ele abre o menu de contexto (app_menu.c).
                const App_ScreenInfo *screen = &APP_SCREENS[app->state.screen];
                used = !bubble && screen->input != nullptr && screen->input(app, event);
                if (!used) {
                    used = app_menu_open_at(app, event->position);
                }
            } else if (event->button == MOUSE_BUTTON_BACK && !bubble) {
                app_go_back(app, app_focus_visible(app), true);
                used = true;
            } else if (event->button == MOUSE_BUTTON_FORWARD && !bubble) {
                app_go_forward(app);
                used = true;
            }
            break;
        default:
            break;
        }
        if (!used) {
            events[kept++] = *event;
        }
    }
    filtered.events = events;
    filtered.event_count = kept;
    return filtered;
}

// ---- Quadro ------------------------------------------------------------------------------

// Escala do sistema (pixels por unidade do sistema) inválida (≤ 0, NaN, infinita) vale 1.
static f32 app_display_scale(f32 display_scale)
{
    return display_scale > 0.0f && isfinite(display_scale) ? display_scale : 1.0f;
}

// Ajuste da janela de `width` × `height` pixels (APP_FIT_* em app_theme.c): APP_FIT_BASE na
// janela de referência, na proporção do lado que aperta mais nas outras (a tela cabe na janela
// larga e baixa), em passos de 1/APP_FIT_STEPS, entre APP_FIT_MIN e APP_FIT_MAX. Sem tamanho
// (janela minimizada), APP_FIT_BASE.
static f32 app_window_fit(i32 width, i32 height, f32 display_scale)
{
    if (width <= 0 || height <= 0) {
        return APP_FIT_BASE;
    }
    f32 units = app_display_scale(display_scale);
    f32 ratio = MIN((f32) width / units / APP_FIT_REFERENCE_WIDTH,
                    (f32) height / units / APP_FIT_REFERENCE_HEIGHT);
    f32 fit = roundf(APP_FIT_BASE * ratio * APP_FIT_STEPS) / APP_FIT_STEPS;
    return f32_clamp(fit, APP_FIT_MIN, APP_FIT_MAX);
}

// Pixels por dp: a escala do sistema × o zoom (Configurações, "Escala") × o ajuste da janela.
// Um produto que não cabe num f32 (escala do sistema absurda) vira 1.
static f32 app_effective_scale(f32 display_scale, f32 zoom, f32 fit)
{
    f32 scale = app_display_scale(display_scale) * zoom * fit;
    return scale > 0.0f && isfinite(scale) ? scale : 1.0f;
}

// Despertares do que o app temporiza: "Desfazer" e aviso que expiram, e a virada do
// dia de estudo (a contagem até a prova e o "hoje" do Cronograma mudam nela, sem polling).
static void app_schedule(App *app)
{
    if (app->local_valid) {
        u64 turn_us = (u64) app_date_seconds_to_turn(app->local, app->day_turn) * APP_MICROSECONDS;
        app_wake_at(app, app->time_us + turn_us);
    }
    if (app->undo.kind != APP_UNDO_NONE) {
        app_wake_at(app, app->undo.expires_us);
    }
    if (app->notice.len > 0) {
        app_wake_at(app, app->notice_until_us);
    }
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        if (APP_SCREENS[s].schedule != nullptr) {
            APP_SCREENS[s].schedule(app);
        }
    }
    app_data_schedule(app); // a fila de gravações e a conferência periódica do banco
    app_notifs_schedule(app);
}

// Expira o desfazer e o aviso cujo tempo passou.
static void app_expire(App *app)
{
    if (app->undo.kind != APP_UNDO_NONE && app->time_us >= app->undo.expires_us) {
        app->undo = (App_Undo) {0};
        arena_clear(app->undo_arena);
    }
    if (app->notice.len > 0 && app->time_us >= app->notice_until_us) {
        app->notice = (Str8) {0};
        arena_clear(app->notice_arena);
    }
}

RectI app_canvas_difference(const R_Canvas *a, const R_Canvas *b, i32 width, i32 height)
{
    ASSERT(a != nullptr && b != nullptr);
    // O canvas zerado (r_canvas_difference o lê como "nem tamanho tem": vazio) não conhece o
    // quadro.
    if (a->digest == 0 || a->width != width || a->height != height) {
        return (RectI) {0, 0, MAX(width, 0), MAX(height, 0)};
    }
    return r_canvas_difference(a, b);
}

void app_frame(App *app, const App_FrameInput *input, Bitmap target, App_FrameOutput *output)
{
    ASSERT(app != nullptr && input != nullptr && input->input != nullptr && output != nullptr);
    ASSERT(target.width >= 0 && target.height >= 0 && target.stride >= target.width);
    arena_clear(app->frame_arena);
    *output = (App_FrameOutput) {.cursor = UI_CURSOR_DEFAULT};
    app->doc_clip = (Str8) {0};
    app->time_us = MAX(app->time_us, input->time_us); // o relógio nunca volta (app.h)
    app->local = input->local;
    app->local_system = input->local;
    bool demo_day = app_tour_date(app); // na apresentação do tutorial, o hoje é o do exemplo
    app->local_valid = app_date_is_valid(app->local);
    if (app->local_valid) {
        // O dia de estudo vira na hora de "dia_vira_as" (db.h); o dia escolhido no Cronograma
        // nasce nele e nunca muda sozinho.
        app->today =
            demo_day ? app->tour.demo_today : app_date_study_day(app->local, app->day_turn);
        if (!app->crono_started) {
            app->crono_started = true;
            app->crono_day = app->today;
        }
    }
    if (app->today != app->gens_today) {
        // A virada do dia de estudo: o "hoje" de cada tela (as revisões a fazer, as baterias do
        // dia, a semana) muda, e todas ficam velhas (as fora de vista, o app parado relê).
        if (app->gens_today != 0) {
            app_wrote_all(app);
        }
        app->gens_today = app->today;
    }
    if (input->input->event_count > 0) {
        app->input_at_us = app->time_us;
    }
    app->mouse = input->input->mouse_position;
    app->mouse_down = (input->input->mouse_buttons & (1u << MOUSE_BUTTON_LEFT)) != 0;
    app->stats = input->stats;
    app->animating = false;
    app->wake_at_us = 0;
    // As notificações antes da expiração: o "Desfazer" de um aviso parado (o mouse, a fila, a troca
    // de lugar) anda o prazo no passo, e só depois vence (um intervalo sem quadros maior que o
    // resto do prazo o apagava com o cartão parado).
    app_notifs_step(app, input->away, input->overlay);
    app_expire(app);
    output->attention = app->notifs.attention;
    app->notifs.attention = false;
    app_io_receive(app, input);
    app_images_begin_frame(app);
    app->frame_serial++;
    // Os documentos desenhados no quadro anterior (a roda horizontal procura neles).
    memcpy(app->doc_views, app->doc_views_next, sizeof(app->doc_views));
    app->doc_view_count = app->doc_view_next_count;
    app->doc_view_next_count = 0;
    // A leitura da folha de uma discursiva desenhada no quadro anterior (o mesmo para ela).
    app->disc.sheet_shown = app->disc.sheet_next;
    app->disc.sheet_next = false;
    app->disc.sheet_cursor = UI_CURSOR_DEFAULT;
    app_ink_frame_begin(app); // o registro das marcações do quadro anterior vira o mostrado

    app->db_watched = input->db_watched;
    app->poll_due = app->poll_due || input->db_changed;
    // 1. As ações adiadas das telas (os cliques do quadro anterior, o relógio de um simulado) e o
    //    que é do app no teclado e nos botões laterais (já vale neste quadro).
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        if (APP_SCREENS[s].tick != nullptr) {
            APP_SCREENS[s].tick(app);
        }
    }
    app_menu_go(app); // a linha escolhida no menu de um tópico do Edital (vai a outra tela)
    Input ui_input = app_handle_input(app, input->input, output);
    app_tour_apply(app); // os passos do tutorial (o teclado deste quadro, os cliques do anterior)
    // 2. Os dados, fora da construção: o que outro processo gravou (o diário), as gravações que o
    //    banco ocupado segurou, o edital relido e as respostas da rede; uma tela nova confere o
    //    banco.
    bool visible = target.width > 0 && target.height > 0;
    if (app_view_code(&app->state) != app->view_built) {
        app->poll_due = true;
    }
    app_data_step(app, visible);
    app_io_dispatch(app);    // respostas da rede, com qualquer tela aberta
    app_update_step(app);    // a busca de atualizações (a consulta e a resposta)
    app_assistant_tick(app); // os pedidos do assistente de IA (os cliques do quadro anterior)
    app_assistant_step(app); // e a conversa relida quando o banco mudou

    // 3. Escala, geometria e tema do quadro, e o contexto que as telas leem.
    bool dark = app->state.theme == APP_THEME_DARK ||
                (app->state.theme == APP_THEME_SYSTEM && input->system_dark);
    app->theme = dark ? &APP_PALETTE_DARK : &APP_PALETTE_LIGHT;
    app->fit = app_window_fit(target.width, target.height, input->display_scale);
    app->scale = app_effective_scale(input->display_scale, app->state.zoom, app->fit);
    app->width = target.width;
    app->height = target.height;
    app->layout = app_layout_compute((f32) target.width / app->scale,
                                     (f32) target.height / app->scale, app->state.menu_collapsed);
    app->text = app_text_styles(&app->fonts, app->theme, app->layout.compact);
    app->next = app->state;
    app->next_enter = APP_ENTER_NONE;
    if (target.width == 0 || target.height == 0) {
        // Nada a desenhar (janela minimizada), mas os temporizadores seguem (o relógio de um
        // simulado entrega a prova no fim do tempo) e pedem o próximo despertar; as notificações
        // na folha de fora animam (app_overlay_frame) e pedem os quadros delas.
        app_schedule(app);
        output->animating = app->animating;
        output->wake_at_us = app->wake_at_us;
        app_io_send(app, output);
        return;
    }

    // 4. O passo de dados da tela atual (só lê do banco o que ficou velho) e a interface e os
    //    pixels, só de memória.
    app_screen_load(app);
    R_Frame *render = r_begin(app->frame_arena, target, app->theme->bg);
    app_backdrop_update(app, target.width, target.height, input->executor);
    if (app->backdrop.sharp.pixels != nullptr) {
        r_image(render, 0, 0, app->backdrop.sharp, (R_Corners) {0}, true);
    }
    UI_FrameParams params = {
        .arena = app->frame_arena,
        .font_cache = app->font_cache, // ui_begin chama font_cache_begin_frame
        .width = target.width,
        .height = target.height,
        .scale = app->scale,
        .input = &ui_input,
        .time_us = input->time_us,
        .reduce_motion = app->state.reduce_motion,
        .focus_ring = app->theme->info,
        .scrollbar = app->theme->scrollbar,
        .scrollbar_active = app->theme->scrollbar_active,
        .backdrop = app->backdrop.soft,
        .semantics = input->semantics,
    };
    ui_begin(app->ui, &params);
    app->building = true;
    app_shell(app);
    app->building = false;
    UI_FrameResult result = {0};
    ui_end(app->ui, render, &result);
    R_Stats drawn = input->canvas != nullptr ? r_end_canvas(render, input->canvas, input->executor)
                                             : r_end(render);
    output->drawn = drawn.drawn;
    output->dirty = drawn.dirty;
    app_focus_after(app);
    app_agent_show_apply(app); // o "mostrar" de um agente, como um clique deste quadro

    // 5. Os cliques deste quadro viram estado agora e aparecem no quadro seguinte.
    app->view_built = app_view_code(&app->state);
    bool changed = !app_state_equal(&app->next, &app->state);
    if (app_view_code(&app->next) != app->view_built) {
        app_view_leave(app);
        app->enter = app->next_enter;
    }
    app->state = app->next;
    app_settings_save(app);
    app_schedule(app);
    if (!result.animating && !app->animating && !changed) {
        app_screens_refresh(app); // parado: as telas fora de vista que ficaram velhas
    }

    // 6. Saída: os pedidos da UI e os do app.
    output->cursor =
        app_assistant_cursor(app, disc_sheet_cursor(app, app_doc_cursor(app, result.cursor)));
    app_ink_cursor_output(app, output);
    output->animating = result.animating || app->animating || changed;
    output->wake_at_us = app_wake_earliest(result.wake_at_us, app->wake_at_us);
    output->text_input = result.text_input;
    output->text_input_rect = result.text_input_rect;
    output->clipboard = result.clipboard.len > 0 ? result.clipboard : app->doc_clip;
    app->doc_clip = (Str8) {0};
    app_io_send(app, output);
}
