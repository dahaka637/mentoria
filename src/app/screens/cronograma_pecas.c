// cronograma_pecas.c — peças pequenas da construção da tela: a tabela de linhas do teclado e a
// parada do Tab do plano, os véus de hover, a borda e a nota escrita pelo agente.

static void crono_push_row(Crono_Build *b, UI_Id id, App_CronoRowKind kind, u32 block, u32 index)
{
    App *app = b->app;
    if (app->crono_day != b->day_number) {
        return; // um clique trocou de dia no meio da construção: a tabela fica para o dia novo
    }
    ASSERT(app->crono_row_count < b->row_capacity);
    app->crono_rows[app->crono_row_count++] =
        (App_CronoRow) {.id = id, .kind = kind, .block = block, .index = index};
}

static bool crono_is_stop(const Crono_Build *b, App_CronoRowKind kind, u32 block, u32 index)
{
    return b->stop.kind == kind && b->stop.block == block &&
           (kind == APP_CRONO_ROW_HEAD || b->stop.index == index);
}

// A linha `row` existe neste quadro (está num bloco aberto, aceita foco no modo do dia).
static bool crono_row_exists(Crono_Build *b, const App_CronoRow *row)
{
    App *app = b->app;
    if (row->block >= b->day->block_count) {
        return false;
    }
    const Db_CronoBlock *block = &b->day->blocks[row->block];
    if (!crono_block_shown(block)) {
        return false;
    }
    switch (row->kind) {
    case APP_CRONO_ROW_HEAD:
        return true;
    case APP_CRONO_ROW_TOPIC:
        return crono_lists_topics(block) && row->index < block->topic_count &&
               crono_is_open(app, b->day_number, block) &&
               crono_topic_listed(app, &block->topics[row->index]) &&
               crono_topic_linked(app, &block->topics[row->index]);
    }
    return false;
}

// A parada do Tab do plano: a linha lembrada (ou o cabeçalho dela, se o bloco recolheu); sem ela,
// o cabeçalho do bloco aberto ou o do primeiro bloco.
static App_CronoRow crono_resolve_stop(Crono_Build *b)
{
    App *app = b->app;
    App_CronoRow none = {.block = UINT32_MAX};
    if (app->crono_stop_set) {
        App_CronoRow stop = app->crono_stop;
        if (crono_row_exists(b, &stop)) {
            return stop;
        }
        stop.kind = APP_CRONO_ROW_HEAD;
        if (crono_row_exists(b, &stop)) {
            return stop;
        }
    }
    App_CronoRow first = none;
    for (u32 i = 0; i < b->day->block_count; i++) {
        App_CronoRow head = {.kind = APP_CRONO_ROW_HEAD, .block = i};
        if (!crono_row_exists(b, &head)) {
            continue;
        }
        if (crono_is_open(app, b->day_number, &b->day->blocks[i])) {
            return head;
        }
        first = first.block == UINT32_MAX ? head : first;
    }
    return first;
}

// O tom do vidro dos cartões da tela (a faixa da semana e os blocos): no escuro, um degrau acima do
// fundo da página (o grafite das referências); no claro, o branco dos cartões, quase firme.
static Color crono_card_fill(const App *app)
{
    const App_Theme *theme = app->theme;
    return theme->dark ? app_alpha(theme->overlay, 0.028f) : app_alpha(theme->card, 0.82f);
}

// Toma o clique de uma linha: a parada do Tab vai para ela (como na árvore da matéria), já neste
// quadro (a linha é construída focável).
static void crono_take_stop(Crono_Build *b, UI_Id id, UI_Signal signal, App_CronoRowKind kind,
                            u32 block, u32 index)
{
    App *app = b->app;
    app->crono_stop = (App_CronoRow) {.id = id, .kind = kind, .block = block, .index = index};
    app->crono_stop_set = true;
    b->stop = app->crono_stop;
    if (!signal.focused) {
        ui_focus_set(app->ui, id, false);
    }
}
