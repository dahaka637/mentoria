// app_io.c — pedidos ao sistema (contrato em app.h, "Pedidos ao sistema"): GET HTTPS, abrir um
// link ou arquivo com o programa padrão e o seletor de arquivo nativo. Quem pede guarda o id e
// procura a resposta nos quadros seguintes (app_fetch_result, app_open_result,
// app_file_result): ela vale só no quadro em que chega, menos a do seletor, que fica até chegar
// outra (app_io_receive).
//
// Respostas de rede chegam com qualquer tela aberta: quem precisa guardá-las (o cache do YouTube
// no banco) as trata em app_io_dispatch, chamado no começo de app_frame, e não na construção de
// uma tela, que pode não estar aberta no quadro em que a resposta chega.

// Pede um GET de `url` (https://<host permitido>/...) com corpo de até `max_bytes`. Devolve o id
// do pedido, ou 0 se já há APP_FETCH_MAX_PENDING sem resposta (peça de novo num quadro
// seguinte).
static u64 app_fetch(App *app, Str8 url, u32 max_bytes)
{
    ASSERT(url.len > 0 && max_bytes > 0 && max_bytes <= APP_FETCH_MAX_BYTES);
    App_IO *io = &app->io;
    if (io->pending_count == APP_FETCH_MAX_PENDING) {
        return 0;
    }
    if (io->fetches == nullptr) {
        io->fetches = PUSH_ARRAY(app->frame_arena, App_FetchRequest, APP_FETCH_MAX_PENDING);
    }
    u64 id = ++io->next_id;
    io->pending[io->pending_count++] = id;
    io->fetches[io->fetch_count++] = (App_FetchRequest) {
        .id = id,
        .url = str8_copy(app->frame_arena, url),
        .max_bytes = max_bytes,
    };
    return id;
}

// O pedido de rede `id` ainda está sem resposta.
static bool app_fetch_pending(const App *app, u64 id)
{
    for (u32 i = 0; i < app->io.pending_count; i++) {
        if (app->io.pending[i] == id) {
            return true;
        }
    }
    return false;
}

// A resposta do pedido de rede `id`, se chegou neste quadro.
static const App_FetchResult *app_fetch_result(const App *app, u64 id)
{
    for (u32 i = 0; i < app->io.fetched_count && id != 0; i++) {
        if (app->io.fetched[i].id == id) {
            return &app->io.fetched[i];
        }
    }
    return nullptr;
}

// Roda a ferramenta dos agentes, solta, com `args` depois de "--banco <o banco>" (app.h, "O
// assistente de IA"). Um pedido por quadro (o último vale).
static u64 app_agent_spawn(App *app, const Str8 *args, u32 count)
{
    ASSERT(count > 0 && count <= APP_AGENT_ARGS_MAX);
    App_AgentRun *run = &app->io.agent_run;
    *run = (App_AgentRun) {.id = ++app->io.next_id, .count = count};
    for (u32 i = 0; i < count; i++) {
        run->args[i] = str8_copy(app->frame_arena, args[i]);
    }
    return run->id;
}

// Abre `target` (link http(s) ou caminho completo de arquivo) com o programa padrão do sistema.
// Um pedido por quadro (o último vale). Devolve o id.
static u64 app_open(App *app, Str8 target)
{
    App_IO *io = &app->io;
    io->open =
        (App_OpenRequest) {.id = ++io->next_id, .target = str8_copy(app->frame_arena, target)};
    return io->open.id;
}

static const App_OpenResult *app_open_result(const App *app, u64 id)
{
    return id != 0 && app->io.opened.id == id ? &app->io.opened : nullptr;
}

// Abre o seletor de arquivo do sistema, com um filtro opcional ("PDF", "pdf") além de "Todos os
// arquivos". Devolve o id; a resposta chega quando a pessoa escolhe ou fecha o seletor.
static u64 app_choose_file(App *app, Str8 filter_name, Str8 filter_pattern)
{
    App_IO *io = &app->io;
    io->choose_file = (App_FileRequest) {
        .id = ++io->next_id,
        .filter_name = str8_copy(app->frame_arena, filter_name),
        .filter_pattern = str8_copy(app->frame_arena, filter_pattern),
    };
    return io->choose_file.id;
}

static const App_FileResult *app_file_result(const App *app, u64 id)
{
    return id != 0 && app->io.chosen.id == id ? &app->io.chosen : nullptr;
}

// Começo do quadro: as respostas que chegaram (válidas até o fim do quadro) e os pedidos de rede
// que deixam de estar pendentes. Respostas a ids que o app não pediu são ignoradas.
static void app_io_receive(App *app, const App_FrameInput *input)
{
    App_IO *io = &app->io;
    io->fetches = nullptr;
    io->fetch_count = 0;
    io->open = (App_OpenRequest) {0};
    io->choose_file = (App_FileRequest) {0};
    io->agent_run = (App_AgentRun) {0};
    io->agent_kill = 0;
    io->fetched = input->fetched;
    io->fetched_count = input->fetched != nullptr ? input->fetched_count : 0;
    io->opened = input->opened;
    // A resposta do seletor fica até chegar outra: quem pediu pode não ser desenhado no quadro em
    // que ela chega (a janela minimizada, o balão fechado) e a acha depois pelo id, que não se
    // repete; quem desistiu zerou o id dele.
    if (input->chosen.id != 0) {
        if (io->chosen_arena == nullptr) {
            io->chosen_arena = arena_create(0);
        }
        arena_clear(io->chosen_arena);
        io->chosen = input->chosen;
        io->chosen.path = str8_copy(io->chosen_arena, input->chosen.path);
    }
    io->agent_failed = input->agent_failed;
    if (input->clipboard_failed) {
        // O "copiado" que o quadro anterior disse não vale.
        app_notice(app, S8("Não foi possível copiar: a área de transferência do sistema recusou. "
                           "Tente de novo."));
    }
    for (u32 i = 0; i < io->fetched_count; i++) {
        for (u32 p = 0; p < io->pending_count; p++) {
            if (io->pending[p] == io->fetched[i].id) {
                io->pending[p] = io->pending[--io->pending_count];
                break;
            }
        }
    }
}

static void app_mat_youtube_dispatch(App *app);

// Onde as respostas de rede são guardadas, com qualquer tela aberta (antes da UI do quadro): o
// cache do YouTube (brain/API/banco-de-dados.md, "O cache do YouTube") e as respostas de Acessar
// (app_material.c).
static void app_io_dispatch(App *app)
{
    app_mat_youtube_dispatch(app);
    // O link de uma nota: se o sistema não abriu, o aviso diz (o clique não some em silêncio).
    const App_OpenResult *opened = app_open_result(app, app->io.link_open);
    if (opened != nullptr) {
        app->io.link_open = 0;
        if (opened->status != APP_OPEN_OK) {
            app_notice(app, S8("Não foi possível abrir o link."));
        }
    }
}

// Fim do quadro: os pedidos deste quadro vão para a plataforma.
static void app_io_send(const App *app, App_FrameOutput *output)
{
    output->agent_run = app->io.agent_run;
    output->agent_kill = app->io.agent_kill;
    output->fetches = app->io.fetches;
    output->fetch_count = app->io.fetch_count;
    output->open = app->io.open;
    output->choose_file = app->io.choose_file;
}
