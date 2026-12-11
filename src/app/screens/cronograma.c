// cronograma.c — tela Cronograma, a primeira que o app abre: o plano de estudo de cada dia, que os
// agentes escrevem e importam (brain/API/conteudo/plano.md), com o progresso que o dono registra
// (docs/design-visual.md, "Cronograma").
//
// De cima para baixo: o cabeçalho ("Plano de estudos", a data do dia escolhido e o andamento do
// dia); a faixa com os 7 dias da semana do dia escolhido, numa moldura; a nota do dia;
// os blocos em cartão (lombada e ícone do tipo na cor da matéria, todos recolhidos ao entrar). O
// que se pode fazer num bloco depende do dia (Crono_Mode): hoje tudo, o passado é registro (o
// atrasado aceita um "Concluir" tardio; o retomado ou descartado pelo agente é só leitura) e o
// futuro é só leitura.
//
// Nenhum texto de plano mora aqui: títulos, notas e objetivos vêm do banco (app_data.c lê uma
// semana por vez e grava o progresso). A tela é dividida por responsabilidade, uma parte por
// arquivo, todas incluídas daqui na ordem das dependências:
//
//   cronograma_dados.c      medidas, modos, contagens, tempos e o aberto ou recolhido
//   cronograma_ligacoes.c   o que o bloco leva: materiais e bateria, em estado e em texto
//   cronograma_acoes.c      trocar de dia, abrir, concluir e reabrir
//   cronograma_vazio.c      os estados vazios: sem cronograma, dia sem plano e folga (ilustrados)
//   cronograma_teclado.c    o teclado, tratado antes da UI
//   cronograma_pecas.c      a tabela de linhas, os véus, a borda e a nota
//   cronograma_cabecalho.c  o topo, a faixa da semana e a nota do dia
//   cronograma_areas.c      o conteúdo de cada seção do bloco aberto
//   cronograma_corpo.c      o corpo do bloco aberto: as seções na linha do tempo
//   cronograma_bloco.c      o cartão, o cabeçalho do bloco, o selo e a linha de apoio
//
// O estado concluído, o selo e a onda de concluir são compartilhados com o Edital (app_selos.c). O
// teclado vê a tabela de linhas do quadro anterior (App.crono_rows), como a árvore da matéria; os
// cliques, durante a construção.

#include "app/screens/cronograma_dados.c"
#include "app/screens/cronograma_nota.c"
#include "app/screens/cronograma_ligacoes.c"
#include "app/screens/cronograma_acoes.c"
#include "app/screens/cronograma_vazio.c"
#include "app/screens/cronograma_teclado.c"
#include "app/screens/cronograma_pecas.c"
#include "app/screens/cronograma_cabecalho.c"
#include "app/screens/cronograma_areas.c"
#include "app/screens/cronograma_corpo.c"
#include "app/screens/cronograma_bloco.c"

// ---- Tela -------------------------------------------------------------------------------------

// Linhas do plano de um dia no máximo: o cabeçalho e os tópicos de cada bloco.
static u32 crono_row_capacity(const Db_CronoDay *day)
{
    u32 count = 0;
    for (u32 i = 0; i < day->block_count; i++) {
        count += 1u + day->blocks[i].topic_count;
    }
    return count;
}

// ---- A preparação do dia ------------------------------------------------------------------------

#define CRONO_PREP_DWELL_US 900000u // o dono fica no dia antes de o pedido abrir sozinho

// O que falta, em texto: "os materiais de 2 blocos, as questões de 3 e as notas da revisão".
static Str8 crono_prep_summary(App *app, const Crono_DayPrep *prep)
{
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    u32 n = prep->kinds[0];
    if (n > 0) {
        str8_list_push(arena, &parts,
                       n == 1 ? S8("os materiais de 1 bloco")
                              : str8_fmt(arena, "os materiais de %u blocos", n));
    }
    n = prep->kinds[1];
    if (n > 0) {
        bool first = parts.count == 0;
        str8_list_push(arena, &parts,
                       n == 1  ? S8("as questões de 1 bloco")
                       : first ? str8_fmt(arena, "as questões de %u blocos", n)
                               : str8_fmt(arena, "as questões de %u", n));
    }
    n = prep->kinds[2];
    if (n > 0) {
        str8_list_push(arena, &parts,
                       n == 1 ? S8("as notas da revisão")
                              : str8_fmt(arena, "as notas de %u revisões", n));
    }
    n = prep->kinds[3];
    if (n > 0) {
        str8_list_push(arena, &parts,
                       n == 1 ? S8("o simulado") : str8_fmt(arena, "os %u simulados", n));
    }
    n = prep->kinds[4];
    if (n > 0) {
        str8_list_push(arena, &parts,
                       n == 1 ? S8("as discursivas de 1 bloco")
                              : str8_fmt(arena, "as discursivas de %u blocos", n));
    }
    // "a, b e c".
    Str8 out = {0};
    u32 i = 0;
    for (Str8Node *node = parts.first; node != nullptr; node = node->next, i++) {
        const char *join = i == 0 ? "" : (i + 1u == parts.count ? " e " : ", ");
        out = str8_fmt(arena, "%.*s%s%.*s", (int) out.len, (const char *) out.data, join,
                       (int) node->string.len, (const char *) node->string.data);
    }
    return out;
}

// O que falta no dia, bloco a bloco, para os pedidos ao agente: "\n- Título (bloco chave): os
// materiais de estudo e a bateria de questões" por bloco que aguarda.
static Str8 crono_prep_list(Crono_Build *b)
{
    App *app = b->app;
    Arena *arena = app->frame_arena;
    Str8 list = {0};
    for (u32 i = 0; i < b->day->block_count; i++) {
        const Db_CronoBlock *block = &b->day->blocks[i];
        u8 waiting = crono_block_waiting(app, b->day_number, b->day->date, block);
        if (waiting == 0) {
            continue;
        }
        Str8List what = {0};
        if ((waiting & CRONO_PREP_MATERIALS) != 0) {
            str8_list_push(arena, &what, S8("os materiais de estudo"));
        }
        if ((waiting & CRONO_PREP_QUESTIONS) != 0) {
            str8_list_push(arena, &what, S8("a bateria de questões"));
        }
        if ((waiting & CRONO_PREP_NOTES) != 0) {
            str8_list_push(arena, &what, S8("as notas de revisão dos tópicos"));
        }
        if ((waiting & CRONO_PREP_SIMULADO) != 0) {
            str8_list_push(arena, &what, S8("o simulado"));
        }
        if ((waiting & CRONO_PREP_DISCURSIVES) != 0) {
            str8_list_push(arena, &what,
                           S8("as discursivas (respostas escritas que o agente corrige)"));
        }
        Str8 needs = str8_list_join(arena, &what, S8(" e "));
        list = str8_fmt(arena, "%.*s\n- %.*s (bloco %.*s): %.*s", (int) list.len,
                        (const char *) list.data, (int) block->title.len,
                        (const char *) block->title.data, (int) block->key.len,
                        (const char *) block->key.data, (int) needs.len, (const char *) needs.data);
    }
    return list;
}

// O pedido pronto de preparar o dia: a pergunta, o que falta e, no pedido, bloco a bloco. `call`:
// a oferta sozinha (o botão do assistente chama atenção e o balão espera o clique); sem ela, o
// botão "Preparar o dia" (o balão abre na hora).
static void crono_propose_preparation(Crono_Build *b, const Crono_DayPrep *prep, bool call)
{
    App *app = b->app;
    Arena *arena = app->frame_arena;
    App_DateTime date = app_date_from_days(b->day_number);
    Str8 near = crono_day_name(app, b->day_number);
    Str8 full = app_date_format_long(arena, date, true);
    Str8 list = crono_prep_list(b);
    Str8 summary = crono_prep_summary(app, prep);
    app->crono_prep_card = b->day_number;
    App_AssistSuggestion suggestion = {
        .title =
            str8_fmt(arena, "Preparar o plano de %.*s?", (int) near.len, (const char *) near.data),
        .text = str8_fmt(arena,
                         "Faltam %.*s. O agente prepara o conteúdo de cada bloco, e ele "
                         "aparece aqui.",
                         (int) summary.len, (const char *) summary.data),
        .action = S8("Preparar agora"),
        .prompt =
            str8_fmt(arena,
                     "Prepare o dia %.*s do cronograma: o plano já existe, falta o conteúdo dos "
                     "blocos. Para cada um, faça e ligue o que falta, seguindo o método do brain, "
                     "e importe no app:%.*s\n%s",
                     (int) full.len, (const char *) full.data, (int) list.len,
                     (const char *) list.data, APP_DELIVERY_CHECK),
        .icon = APP_ICON_WAND,
    };
    if (call) {
        app_assistant_call(app, &suggestion); // a oferta sozinha: o botão chama, o balão espera
    } else {
        app_assistant_propose(app, &suggestion);
    }
}

// Abrir um dia que o agente ainda não preparou (de hoje em diante) faz o botão do assistente chamar
// atenção, com o pedido de prepará-lo à espera do clique (o balão nunca abre sozinho): depois de o
// dono ficar um pouco no dia (passar pelos dias com as setas não chama), uma vez por dia em cada
// abertura do app, com o agente registrado, nada rodando e o balão fechado (não interrompe uma
// conversa).
static void crono_offer_preparation(Crono_Build *b, const Crono_DayPrep *prep)
{
    App *app = b->app;
    if (app->crono_prep_day != b->day_number) {
        // O pedido de preparar outro dia sai com a troca de dia; o do dia novo vem depois da
        // espera.
        App_Assistant *s = &app->assistant;
        if (app->crono_prep_card != 0 && s->open && s->suggestion.active) {
            app_assistant_set_open(app, false);
        }
        if (app->crono_prep_card != 0) {
            app_assistant_call_cancel(app);
        }
        app->crono_prep_card = 0;
        app->crono_prep_day = b->day_number;
        app->crono_prep_since_us = app->time_us;
    }
    for (u32 i = 0; i < app->crono_prep_offered_count; i++) {
        if (app->crono_prep_offered[i] == b->day_number) {
            return;
        }
    }
    if (prep->blocks == 0 || app_assistant_locked(app) || app_assistant_busy(app) ||
        app->assistant.open || app->assistant.calling || !app->assistant.loaded) {
        return;
    }
    u64 due = app->crono_prep_since_us + CRONO_PREP_DWELL_US;
    if (app->time_us < due && !app->state.reduce_motion) {
        app_wake_at(app, due);
        return;
    }
    u32 slot = app->crono_prep_offered_count % ARRAY_COUNT(app->crono_prep_offered);
    app->crono_prep_offered[slot] = b->day_number;
    app->crono_prep_offered_count +=
        app->crono_prep_offered_count < ARRAY_COUNT(app->crono_prep_offered) ? 1u : 0u;
    crono_propose_preparation(b, prep, true);
}

// ---- Antecipar o dia ----------------------------------------------------------------------------

// O bloco que ainda pede o dono: nem adicional, nem concluído, nem decidido pelo agente, nem só à
// espera do agente (a correção das discursivas enviadas, os objetivos dele).
static bool crono_block_pending(const Db_CronoBlock *block)
{
    if (block->extra || crono_block_done(block) || crono_block_decided(block)) {
        return false;
    }
    return block->items == 0 ||
           block->items_done + block->items_waiting + block->items_agent < block->items;
}

// Hoje: na semana carregada ou, quando ela começa amanhã, lido junto (crono_eve); nullptr sem ele.
static const Db_CronoDay *crono_today(App *app)
{
    const Db_CronoDay *day = app_crono_day(app, app->today);
    if (day == nullptr && app->crono_eve.day_count == 1 &&
        app_day_of(app->crono_eve.days[0].date) == app->today) {
        day = &app->crono_eve.days[0];
    }
    return day;
}

// O que o "Antecipar o dia" traria: os blocos de amanhã que ainda não foram feitos e o tempo deles.
// Só no dia seguinte a hoje e com hoje sem nada pendente (concluído, folga ou sem plano); blocks 0
// = não se oferece.
typedef struct Crono_Ahead {
    u32 blocks;
    i64 minutes;
} Crono_Ahead;

static Crono_Ahead crono_ahead(Crono_Build *b)
{
    App *app = b->app;
    Crono_Ahead ahead = {0};
    const Db_CronoDay *today = crono_today(app);
    if (b->day_number != app->today + 1 || today == nullptr) {
        return ahead;
    }
    for (u32 i = 0; i < today->block_count; i++) {
        if (crono_block_pending(&today->blocks[i])) {
            return ahead;
        }
    }
    for (u32 i = 0; i < b->day->block_count; i++) {
        const Db_CronoBlock *block = &b->day->blocks[i];
        if (!block->extra && !crono_block_done(block)) {
            ahead.blocks++;
            ahead.minutes += block->minutes;
        }
    }
    return ahead;
}

// "3 blocos, 2h10".
static Str8 crono_ahead_size(App *app, const Crono_Ahead *ahead)
{
    Arena *arena = app->frame_arena;
    Str8 time = app_format_minutes(arena, ahead->minutes);
    return ahead->blocks == 1
               ? str8_fmt(arena, "1 bloco, %.*s", (int) time.len, (const char *) time.data)
               : str8_fmt(arena, "%u blocos, %.*s", ahead->blocks, (int) time.len,
                          (const char *) time.data);
}

// O pedido pronto de antecipar: o dia inteiro vem para hoje e o agente replaneja dali em diante
// pelo guia do plano ("Antecipar o dia"); se amanhã ainda aguarda preparação, o mesmo pedido a
// faz. Uma parte só do dia o dono combina no chat.
static void crono_propose_ahead(Crono_Build *b, const Crono_Ahead *ahead)
{
    App *app = b->app;
    Arena *arena = app->frame_arena;
    Str8 today = app_date_format_long(arena, app_date_from_days(app->today), true);
    Str8 day = app_date_format_long(arena, app_date_from_days(b->day_number), true);
    Str8 blocks = {0};
    for (u32 i = 0; i < b->day->block_count; i++) {
        const Db_CronoBlock *block = &b->day->blocks[i];
        if (block->extra || crono_block_done(block)) {
            continue;
        }
        blocks = str8_fmt(arena, "%.*s\n- %.*s (bloco %.*s), %d min", (int) blocks.len,
                          (const char *) blocks.data, (int) block->title.len,
                          (const char *) block->title.data, (int) block->key.len,
                          (const char *) block->key.data, block->minutes);
    }
    Str8 prep = crono_prep_list(b);
    if (prep.len > 0) {
        prep = str8_fmt(arena,
                        "\nO dia ainda aguarda preparação; prepare também, nos blocos que vierem "
                        "para hoje:%.*s",
                        (int) prep.len, (const char *) prep.data);
    }
    Str8 size = crono_ahead_size(app, ahead);
    app->crono_prep_card = b->day_number;
    App_AssistSuggestion suggestion = {
        .title = S8("Antecipar o dia de amanhã?"),
        .text = str8_fmt(arena, "O agente traz %.*s para hoje e ajusta o resto do plano.",
                         (int) size.len, (const char *) size.data),
        .action = S8("Antecipar agora"),
        .prompt = str8_fmt(
            arena,
            "Antecipe para hoje (%.*s) o dia %.*s do cronograma: o dono concluiu o plano de hoje "
            "e quer estudar o dia seguinte já hoje. Traga o dia inteiro e replaneje de amanhã em "
            "diante, seguindo o brain (o guia do plano, \"Antecipar o dia\"): o que tem data "
            "certa fica no dia dele, e as revisões do conteúdo antecipado vêm um dia antes. Os "
            "blocos de amanhã:%.*s%.*s\n%s\nNo fim, conte ao dono o que veio para hoje e o que "
            "mudou nos próximos dias.",
            (int) today.len, (const char *) today.data, (int) day.len, (const char *) day.data,
            (int) blocks.len, (const char *) blocks.data, (int) prep.len, (const char *) prep.data,
            APP_DELIVERY_CHECK),
        .icon = APP_ICON_FORWARD,
    };
    app_assistant_propose(app, &suggestion);
}

// Entre a nota do dia e os blocos (de hoje em diante), a faixa sálvia: com algo a preparar, a
// ampulheta, o que falta e o "Preparar o dia" (o mesmo pedido que abre sozinho); no dia seguinte a
// hoje, com hoje sem nada pendente, o "Antecipar o dia" ao lado dele ou, no dia já preparado,
// sozinho na faixa.
static void crono_preparation(Crono_Build *b)
{
    App *app = b->app;
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    Arena *arena = app->frame_arena;
    Crono_DayPrep prep = crono_day_prep(app, b->day_number, b->day);
    crono_offer_preparation(b, &prep);
    Crono_Ahead ahead = crono_ahead(b);
    // Com parte do dia por preparar, o que falta fica no bloco (crono_body_lead) e o estado dele
    // diz o quê; a faixa fica para o dia inteiro sem preparo, ou para antecipar.
    bool whole = prep.blocks > 0 && prep.blocks == b->day->block_count;
    if (!whole) {
        prep.blocks = 0;
    }
    if (prep.blocks == 0 && ahead.blocks == 0) {
        return;
    }
    UI_TextStyle title = app->text.crono_item;
    title.font = app->fonts.semibold;
    UI_TextStyle body = app->text.crono_item_meta;
    body.wrap = UI_WRAP_WORDS;
    body.ellipsis = false;
    App_IconId icon = APP_ICON_HOURGLASS;
    Str8 heading = S8("O agente ainda não preparou este dia");
    Str8 text = {0};
    if (prep.blocks > 0) {
        Str8 summary = crono_prep_summary(app, &prep);
        text = str8_fmt(arena, "Faltam %.*s.", (int) summary.len, (const char *) summary.data);
    } else {
        Str8 size = crono_ahead_size(app, &ahead);
        icon = APP_ICON_FORWARD;
        heading = S8("Hoje já está concluído");
        text = str8_fmt(arena,
                        "Dá para estudar este dia já hoje: %.*s. O agente traz tudo e ajusta o "
                        "resto do plano.",
                        (int) size.len, (const char *) size.data);
    }
    UI_Style strip = {
        .width = ui_fixed(b->width),
        .direction = UI_DIRECTION_ROW,
        .align_y = UI_ALIGN_CENTER,
        .gap = 14.0f,
        .padding = {.left = 16.0f, .right = 14.0f, .top = 12.0f, .bottom = 12.0f},
        .background = app_alpha(theme->info, theme->dark ? 0.07f : 0.06f),
        .border_color = app_alpha(theme->info, theme->dark ? 0.32f : 0.30f),
        .border_width = 1.0f,
        .radius = ui_corners_all(12.0f),
    };
    bool asked = false;
    bool ahead_asked = false;
    app_anchor_node(app, APP_ANCHOR_CRONO_PREP, ui_id(ui, S8("preparacao")));
    UI_NODE(ui, ui_id(ui, S8("preparacao")), 0, &strip)
    {
        UI_NODE(ui, 0, 0, &(UI_Style) {.width = ui_fixed(18.0f), .height = ui_fixed(18.0f)})
        {
            app_icon(app, app->icons[icon], 15.0f, theme->info, 9.0f, 9.0f);
        }
        UI_NODE(ui, 0, 0,
                &(UI_Style) {.width = ui_grow(1.0f), .direction = UI_DIRECTION_COLUMN, .gap = 3.0f})
        {
            ui_text(ui, heading, &title);
            ui_text(ui, text, &body);
        }
        UI_NODE(ui, 0, 0, &(UI_Style) {.direction = UI_DIRECTION_ROW, .gap = 8.0f})
        {
            if (ahead.blocks > 0) {
                ahead_asked =
                    app_assistant_ask_button(app, S8("cronograma-antecipar"), S8("Antecipar o dia"))
                        .clicked;
            }
            if (prep.blocks > 0) {
                asked =
                    app_assistant_ask_button(app, S8("cronograma-preparar"), S8("Pedir preparação"))
                        .clicked;
                asked = asked || app->tour.click_prepare; // o cursor do tutorial
            }
            app->tour.click_prepare = false;
        }
    }
    app_space_y(app, b->compact ? 12.0f : 16.0f);
    if (ahead_asked) {
        crono_propose_ahead(b, &ahead);
    } else if (asked) {
        crono_propose_preparation(b, &prep, false);
    }
}

// O plano do dia escolhido: a nota do dia, o que falta preparar e os blocos que a tela mostra
// (crono_block_shown), ou o estado vazio do dia: sem plano, ou com o plano todo superado.
static void crono_day(Crono_Build *b)
{
    App *app = b->app;
    if (!b->day->planned || crono_day_replanned(b->day)) {
        crono_empty_day(b);
        return;
    }
    crono_day_note(b);
    if (b->day->block_count > 0) {
        crono_preparation(b);
    }
    UI_Style blocks = {
        .width = ui_fixed(b->width),
        .direction = UI_DIRECTION_COLUMN,
        .gap = b->compact ? CRONO_BLOCK_GAP_COMPACT : CRONO_BLOCK_GAP,
    };
    crono_time_column(b);
    UI_NODE(app->ui, 0, 0, &blocks)
    {
        for (u32 i = 0; i < b->day->block_count; i++) {
            if (crono_block_shown(&b->day->blocks[i])) {
                crono_block(b, i);
            }
        }
    }
}

// O passo de dados: a semana do dia escolhido, relida ao trocar de semana, quando um domínio que
// os blocos mostram mudou (o plano, os materiais, as baterias, os simulados, as notas de revisão,
// o edital) e, ao entrar, se a leitura de antes falhou. Entrar não relê: as gerações dizem quando
// o banco mudou (App_ScreenInfo.load), e a abertura já leu a semana.
static void cronograma_load(App *app, bool entering, bool stale)
{
    if (entering) {
        // Entrada da tela: nada desliza (a coluna inteira já entra), e a tabela era de outra tela.
        app->crono_slide = 0;
        app->crono_row_count = 0;
    }
    if (app->crono_started && app->db != nullptr) {
        i64 week = app_week_of(app->crono_day);
        bool retry = entering && app->crono_error.len > 0;
        if (!app->crono_loaded || stale || retry || week != app->crono_week) {
            app_crono_load(app, week);
        }
    }
}

static void screen_cronograma(App *app)
{
    UI_State *ui = app->ui;
    bool compact = app->layout.compact;
    f32 width = app->layout.column;
    bool focus_back = app->crono_focus_back;
    app->crono_focus_back = false;
    // O dia que este quadro mostra: um clique durante a construção (seta da faixa, "Voltar a
    // hoje", "retomado em …") troca o dia escolhido, mas o quadro termina com o dia e a semana
    // que começou; o seguinte lê a semana nova.
    i64 shown = app->crono_day;

    // A parada do Tab do plano segue o foco do teclado (Tab, setas, clique): a linha focada no
    // quadro anterior continua sendo a parada mesmo que o bloco atual mude (concluir abre outro).
    UI_Id focused = ui_focus_id(ui);
    for (u32 i = 0; focused != 0 && i < app->crono_row_count; i++) {
        if (app->crono_rows[i].id == focused) {
            app->crono_stop = app->crono_rows[i];
            app->crono_stop_set = true;
        }
    }

    crono_header(app);
    app_space_y(app, compact ? 16.0f : 24.0f);

    arena_clear(app->crono_rows_arena);
    app->crono_rows = nullptr;
    app->crono_row_count = 0;
    app->crono_empty_action = 0;
    if (app_state_no_db(app) || app_state_cargo_error(app)) {
        return;
    }
    if (!app->crono_started) {
        (void) app_empty_block(app, S8("Data do sistema inválida"),
                               S8("O Cronograma precisa da data de hoje para mostrar o plano."),
                               (App_Icon) {0}, (Str8) {0});
        return;
    }
    if (app_state_load_error(app, S8("o cronograma"), app->crono_error)) {
        return;
    }
    if (!app->crono.has_plan) {
        crono_empty_no_plan(app);
        return;
    }
    bool animate_week = app->crono_slide != 0 && app->crono_built_week >= 0 &&
                        app->crono_built_week != app->crono_week;
    crono_strip(app, animate_week);
    app_space_y(app, compact ? 16.0f : 22.0f);

    // Os blocos começam recolhidos: o dia inteiro numa olhada; abrir um é escolha da sessão,
    // lembrada em App.crono_open.
    Db_CronoDay *day = app_crono_day(app, shown);
    ASSERT(day != nullptr); // a semana carregada é a do dia mostrado
    Crono_Build b = {
        .app = app,
        .day = day,
        .day_number = shown,
        .compact = compact,
        .width = width,
        .row_capacity = crono_row_capacity(day),
    };
    app->crono_rows = PUSH_ARRAY(app->crono_rows_arena, App_CronoRow, b.row_capacity + 1u);
    b.stop = crono_resolve_stop(&b);

    // O dia novo entra do lado de onde vem (x ±16 → 0, alfa 0,35 → 1); o antigo some na hora.
    UI_Id day_id = ui_id_index(ui, S8("dia"), (u64) shown);
    f32 v = ui_anim_f32_from(ui, day_id, APP_PROP_ENTER, app->crono_slide != 0 ? 0.0f : 1.0f, 1.0f,
                             ui_motion(UI_DURATION_MEDIUM));
    UI_Style plan = {
        .width = ui_fixed(width),
        .direction = UI_DIRECTION_COLUMN,
        .fade = 0.65f * (1.0f - v),
        .translate = {(f32) app->crono_slide * 16.0f * (1.0f - v), 0.0f},
    };
    UI_NODE(ui, day_id, 0, &plan)
    {
        app_anchor_fill(app, APP_ANCHOR_CRONO_DAY, 0.0f);
        crono_day(&b);
    }
    app->crono_built_week = app->crono_week;
    // Na volta do Edital com o foco visível, ele vai à parada do plano: a linha "No edital" que o
    // abriu (ou o cabeçalho do bloco dela), como a lista faz com o cartão da matéria.
    for (u32 i = 0; focus_back && i < app->crono_row_count; i++) {
        const App_CronoRow *row = &app->crono_rows[i];
        if (crono_is_stop(&b, row->kind, row->block, row->index)) {
            ui_focus_set(ui, row->id, true);
        }
    }
}
