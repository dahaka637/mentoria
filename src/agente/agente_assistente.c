// agente_assistente.c — o assistente de IA integrado pela ferramenta (brain/API/operacoes.md,
// "Assistente de IA"; docs/arquitetura.md, "Assistente de IA"):
// - o registro do agente com o software (agente registrar), o estado (agente), o padrão do dono
//   (agente padrao), o teste e o uso (agente testar) e a remoção (agente remover);
// - os pedidos do chat: o runner (assistente rodar, que o app lança para cada turno: roda a CLI da
//   IA, lê a saída dela linha a linha e grava no banco o que ela faz e diz), o envio pelo terminal
//   (assistente enviar, que roda na hora), a conversa nova, o cancelamento e o histórico;
// - o brain do banco (brain preparar).
//
// Os três adaptadores (Claude Code, Codex, Gemini CLI) montam a linha de comando e traduzem cada
// linha JSON da CLI pelas funções JSON do SQLite (o app nunca lê esse JSON). A sessão da CLI é
// retomada a cada turno: a conversa continua de uma abertura do app para outra.

#define AG_AI_LINE_MAX MB(8) // uma linha da CLI maior que isso é descartada
// O texto que chega aos pedaços vai ao banco junto (o app o mostra a cada gravação): a cada
// AG_AI_FLUSH_US, quando a CLI para de mandar, quando passa de AG_AI_FLUSH_BYTES ou antes de outro
// evento. Gravar cada pedaço refaria o texto inteiro do evento no banco a cada um.
#define AG_AI_FLUSH_US    250000u
#define AG_AI_FLUSH_BYTES KB(16)
#define AG_AI_TAIL        12u  // as últimas linhas que não são JSON (o motivo de uma falha)
#define AG_AI_TOOL_MAX    240u // bytes do resumo de uma ferramenta
// O teste da CLI (agente testar): o prazo dele e o máximo que ela escreve.
#define AG_AI_TEST_US  90000000u // 90 s: o /usage do Claude, com a rede lenta, leva alguns segundos
#define AG_AI_TEST_MAX MB(4)

// ---- Auxiliares ---------------------------------------------------------------------------------

// Uma célula de `t` (linha 0), vazia se não há.
static Str8 ag_ai_cell(const Db_Table *t, u32 column)
{
    return t->row_count > 0 && column < t->column_count ? t->cells[column].text : (Str8) {};
}

// Os textos lidos de uma linha da CLI, em UTF-8 válido: um escape do JSON pode virar texto inválido
// mesmo numa linha ASCII (um "\uD800" sozinho), e o inválido vira U+FFFD. Sem isso o banco recusava
// a resposta, e o turno se perdia.
static void ag_ai_repair(Arena *arena, Db_Table *t)
{
    for (u64 i = 0; i < t->row_count * t->column_count; i++) {
        t->cells[i].text = str8_utf8_repair(arena, t->cells[i].text);
    }
}

// Uma linha só, cortada em `max` bytes (sem partir um caractere), com "…" quando cortada.
static Str8 ag_ai_line(Arena *arena, Str8 text, u64 max)
{
    u64 end = 0;
    while (end < text.len && text.data[end] != '\n' && text.data[end] != '\r') {
        end++;
    }
    bool cut = end < text.len;
    Str8 line = str8_trim(str8_prefix(text, end));
    if (line.len > max) {
        u64 len = max;
        while (len > 0 && (line.data[len] & 0xC0u) == 0x80u) {
            len--;
        }
        line = str8_prefix(line, len);
        cut = true;
    }
    return cut && line.len > 0 ? str8_fmt(arena, "%.*s…", (int) line.len, line.data)
                               : str8_copy(arena, line);
}

// Um identificador no formato de UUID (versão 4) a partir de `seed` (a sessão nova do Claude).
static Str8 ag_ai_uuid(Arena *arena, Str8 seed)
{
    u8 digest[SHA256_DIGEST_BYTES];
    sha256_digest(seed, digest);
    digest[6] = (u8) ((digest[6] & 0x0Fu) | 0x40u);
    digest[8] = (u8) ((digest[8] & 0x3Fu) | 0x80u);
    Str8 hex = sha256_hex(arena, digest);
    return str8_fmt(arena, "%.8s-%.4s-%.4s-%.4s-%.12s", hex.data, hex.data + 8, hex.data + 12,
                    hex.data + 16, hex.data + 20);
}

// Compara versões com pontos ("2.1.325" < "2.1.400"), número a número.
static int ag_ai_version_cmp(Str8 a, Str8 b)
{
    u64 i = 0;
    u64 j = 0;
    while (i < a.len || j < b.len) {
        u64 x = 0;
        u64 y = 0;
        while (i < a.len && a.data[i] >= '0' && a.data[i] <= '9') {
            x = x * 10u + (u64) (a.data[i++] - '0');
        }
        while (j < b.len && b.data[j] >= '0' && b.data[j] <= '9') {
            y = y * 10u + (u64) (b.data[j++] - '0');
        }
        if (x != y) {
            return x < y ? -1 : 1;
        }
        while (i < a.len && !(a.data[i] >= '0' && a.data[i] <= '9')) {
            i++;
        }
        while (j < b.len && !(b.data[j] >= '0' && b.data[j] <= '9')) {
            j++;
        }
    }
    return 0;
}

static bool ag_ai_is_file(Arena *arena, Str8 path)
{
    FileInfo info = {};
    Str8 ignored = {};
    return file_info(arena, path, &info, &ignored) && info.kind == FILE_KIND_REGULAR;
}

// O executável registrado, ou, se ele sumiu e é o da extensão do VS Code (a pasta tem a versão no
// nome e muda a cada atualização), o da versão mais nova na mesma pasta de extensões. Vazio se
// nenhum existe.
static Str8 ag_ai_command(Arena *arena, Str8 registered)
{
    if (ag_ai_is_file(arena, registered)) {
        return registered;
    }
    Str8 marker = S8("/anthropic.claude-code-");
    u64 at = str8_find(registered, marker, 0);
    if (at >= registered.len) {
        marker = S8("\\anthropic.claude-code-");
        at = str8_find(registered, marker, 0);
    }
    if (at >= registered.len) {
        return (Str8) {};
    }
    Str8 root = str8_prefix(registered, at);    // a pasta das extensões
    Str8 rest = str8_skip(registered, at + 1u); // anthropic.claude-code-<v>-<plat>/...
    u64 slash = 0;
    while (slash < rest.len && rest.data[slash] != '/' && rest.data[slash] != '\\') {
        slash++;
    }
    Str8 inside = str8_skip(rest, slash); // /resources/native-binary/claude
    Str8 name = str8_prefix(rest, slash); // anthropic.claude-code-<v>-<plat>
    Str8 prefix = S8("anthropic.claude-code-");
    // A versão vai até o hífen antes de uma letra: o resto é a plataforma ("-linux-x64").
    Str8 platform = {};
    for (u64 i = prefix.len; i < name.len; i++) {
        if (name.data[i] == '-' && i + 1u < name.len &&
            !(name.data[i + 1] >= '0' && name.data[i + 1] <= '9')) {
            platform = str8_skip(name, i);
            break;
        }
    }
    Str8List names = {};
    Str8 error = {};
    if (!file_list_dir(arena, root, &names, &error)) {
        return (Str8) {};
    }
    Str8 best = {};
    Str8 best_version = {};
    for (Str8Node *node = names.first; node != nullptr; node = node->next) {
        Str8 candidate = node->string;
        if (!str8_starts_with(candidate, prefix) || !str8_ends_with(candidate, platform)) {
            continue;
        }
        Str8 version = str8_substr(candidate, prefix.len, candidate.len - platform.len);
        Str8 path = str8_fmt(arena, "%.*s/%.*s%.*s", (int) root.len, root.data, (int) candidate.len,
                             candidate.data, (int) inside.len, inside.data);
        if (ag_ai_is_file(arena, path) &&
            (best.len == 0 || ag_ai_version_cmp(version, best_version) > 0)) {
            best = path;
            best_version = version;
        }
    }
    return best;
}

// O brain do banco: o do programa copiado para <pasta do banco>/brain. A fonte é a pasta de
// MENTORIA_BRAIN (os testes e o desenvolvimento) ou o brain instalado ao lado do programa. Vazio
// (com o motivo em `warning`) se não há pasta do banco ou fonte.
static Str8 ag_ai_brain(Ag_Ctx *ctx, Str8 *warning)
{
    *warning = (Str8) {};
    Str8 folder = db_folder(ctx->db, ctx->arena);
    if (folder.len == 0) {
        *warning = S8("o banco é temporário (em memória): não há onde pôr o brain");
        return (Str8) {};
    }
    Str8 target = str8_path_join(ctx->arena, folder, S8("brain"));
    const char *env = getenv("MENTORIA_BRAIN");
    Str8 source = env != nullptr && env[0] != '\0'
                      ? str8_cstr(env)
                      : import_brain_source(ctx->arena, process_program_dir(ctx->arena));
    Str8 error = {};
    if (source.len == 0) {
        *warning = S8("o brain do programa não foi encontrado: o agente trabalha com o que já há");
        Str8 ignored = {};
        (void) file_make_dirs(ctx->arena, str8_path_join(ctx->arena, target, S8("memoria/diario")),
                              &ignored);
        return target;
    }
    if (!import_brain_sync(ctx->arena, source, target, nullptr, &error)) {
        *warning =
            str8_fmt(ctx->arena, "o brain não foi atualizado: %.*s", (int) error.len, error.data);
    }
    return target;
}

// O caminho desta ferramenta (a mesma que o agente chama).
static Str8 ag_ai_tool_path(Ag_Ctx *ctx)
{
    Str8 dir = process_program_dir(ctx->arena);
#ifdef _WIN32
    return str8_fmt(ctx->arena, "%.*s\\mentoria-agente.exe", (int) dir.len, dir.data);
#else
    return str8_fmt(ctx->arena, "%.*s/mentoria-agente", (int) dir.len, dir.data);
#endif
}

// A pasta dos arquivos dos pedidos (os PDFs), ao lado do brain: o perfil restrito escreve nela.
static Str8 ag_ai_files_dir(Ag_Ctx *ctx)
{
    Str8 folder = db_folder(ctx->db, ctx->arena);
    return folder.len > 0 ? str8_path_join(ctx->arena, folder, S8("arquivos")) : (Str8) {};
}

// O que o agente precisa saber de si e do lugar (no começo de cada conversa), pelo perfil.
static Str8 ag_ai_preamble(Ag_Ctx *ctx, Str8 brain, const Db_AssistantRun *run)
{
    Str8 head = str8_fmt(
        ctx->arena,
        "Você é o assistente de IA integrado ao MentorIA, o app de estudo para concursos do dono. "
        "Ele fala com você pelo chat do app: responda em português do Brasil, direto, em markdown "
        "(listas e títulos curtos), sem enrolar e sem emojis (as fontes do app não os têm: viram "
        "um quadrado).\n\n"
        "- O brain (o método de estudo, a API da ferramenta, a sua memória e o diário) está em "
        "\"%.*s\". Comece pelo README.md dele, que diz o que ler para cada trabalho.\n"
        "- O método (metodologias/ no brain) é o norte do trabalho: siga-o, e se o dono combinar "
        "outro jeito, vale o combinado, com o motivo em memoria/decisoes.md. Cada trabalho tem "
        "uma ficha de conferência (fichas/README.md no brain): as perguntas do que uma entrega "
        "completa tem. Leia a do trabalho no começo, se ajudar, e reconfira o que fez por ela no "
        "fim, na fonte (o banco, o PDF, o link) e não de memória.\n"
        "- Leia um arquivo por vez, e os longos por partes: uma saída grande volta cortada, e o "
        "que foi cortado não chega a você.\n"
        "- Esta conversa é do edital em estudo (o contexto de cada pedido diz a chave dele), e "
        "cada edital tem a sua: não misture os editais.\n"
        "- Em todo pedido, confira duas vezes o que entrega, no banco e não de memória: cada "
        "parte pedida está lá e ligada onde deve; os materiais estão em português do Brasil e no "
        "nível do cargo e do aluno (nada em inglês para quem não lê, nada acadêmico para um cargo "
        "de nível médio: API/conteudo/materiais.md, \"Para quem é\"); as questões e as notas "
        "estão certas. Na segunda passada, olhe como o aluno vai ver e troque o que ele não "
        "conseguiria usar.\n"
        "- O planejamento vem um pedido de cada vez, e cada um entrega a sua parte inteira: a "
        "análise do edital, o Edital, as fichas e o plano de etapas com as datas; a etapa, o "
        "cronograma de todos os dias dela. Antes de dizer que terminou, veja na operação conferir "
        "o que ainda falta e reconfira pela ficha do trabalho (fichas/); o que faltar, diga ao "
        "dono, nunca como pronto.\n"
        "- O diário é obrigatório: toda sessão (cada pedido deste chat) deixa o seu arquivo no "
        "diário do edital, memoria/editais/<chave do edital>/diario/ (sem edital, em "
        "memoria/diario/; as regras em memoria/diario/README.md). Atualize a memória quando "
        "aprender algo do dono.\n",
        (int) brain.len, brain.data);
    if (run->profile == DB_AGENT_RESTRITO) {
        Str8 files = ag_ai_files_dir(ctx);
        return str8_fmt(
            ctx->arena,
            "%.*s- Tudo no app se lê e se grava pelas ferramentas do servidor MCP mentoria, uma "
            "por "
            "operação da ferramenta (\"dia definir\" vira dia_definir; os posicionais vão em "
            "\"argumentos\"), já ligadas ao banco do app (o guia do chat: API/assistente.md; a "
            "lista: a ferramenta operacoes). Elas importam planos, notas, questões e materiais "
            "(escreva o JSON no brain e passe o caminho dele), leem o andamento, mostram uma tela "
            "ao dono (mostrar) e notificam (notificar). O app se atualiza sozinho quando você "
            "grava.\n"
            "- Você roda no perfil restrito: lê e escreve só no brain e na pasta dos arquivos dos "
            "pedidos (\"%.*s\")%s. O registro do agente e as configurações dele são só do "
            "dono.\n",
            (int) head.len, head.data, (int) files.len, files.data,
            run->kind == DB_AGENT_CLAUDE
                ? ", sem terminal"
                : "; os comandos rodam num sandbox, sem rede e sem escrever fora dessas pastas");
    }
    Str8 tool = ag_ai_tool_path(ctx);
    return str8_fmt(
        ctx->arena,
        "%.*s- Tudo no app se lê e se grava pela ferramenta, com a operação primeiro e o banco do "
        "app aberto no fim: \"%.*s\" <operação> [opções] --banco \"%.*s\" (a lista das "
        "operações: a operação ajuda; o guia do chat: API/assistente.md). Ela importa planos, "
        "notas, questões e materiais, lê o andamento, mostra uma tela ao dono (mostrar) e notifica "
        "(notificar). O app se atualiza sozinho quando você grava.\n"
        "- Você tem acesso livre ao computador, mas trabalhe no brain e pela ferramenta; não mexa "
        "no código do programa nem em arquivos do dono sem ele pedir.\n",
        (int) head.len, head.data, (int) tool.len, tool.data, (int) ctx->db_path.len,
        ctx->db_path.data);
}

// ---- O runner ----------------------------------------------------------------------------------

typedef struct Ag_AiRun {
    Ag_Ctx *ctx;
    Db_AssistantRun run;
    Str8 session;
    bool session_saved;
    // A sessão nova do Claude (--session-id): gravada na conversa só quando a CLI a começa (a linha
    // init), nunca antes de ela rodar. Gravada antes, um pedido que nem lançava a CLI deixava a
    // conversa presa a uma sessão que nunca existiu, e todo pedido seguinte falhava no --resume.
    bool session_pending;
    bool session_missing; // o Claude não achou a sessão retomada ("No conversation found")
    // Os arquivos do turno que levam ao script (.cmd) o que não passa pela linha de comando do
    // cmd.exe (ag_ai_run_file); apagados no fim do turno.
    Str8 run_files[2];
    u32 run_file_count;
    Str8 final_text;  // a resposta que a CLI deu por inteiro (o "result" do Claude)
    Str8List texts;   // os textos do agente em pedaços, na ordem, com os "\n\n" entre os blocos
    Str8List pending; // o texto que chegou e ainda não foi ao banco (os pedaços)
    bool pending_new; // ele abre um evento de texto novo (senão, continua o último gravado)
    u64 flushed_us;   // a última ida dele ao banco (process_clock_us)
    bool failed;
    Str8 reason;
    Str8 tail[AG_AI_TAIL]; // as últimas linhas que não são JSON
    u32 tail_count;
    Db_AgentWindow windows[DB_AGENT_WINDOW_MAX];
    u32 window_count;
    bool event_failed; // uma gravação de evento falhou (o banco ocupado): o resto segue
    bool last_text;    // o último evento gravado é um texto (o que chega continua nele)
    bool new_block;    // um bloco de texto novo começou: o próximo pedaço abre um parágrafo
} Ag_AiRun;

static bool ag_ai_write_event(Ag_AiRun *r, Db_EventKind kind, Str8 text, bool append)
{
    Str8 error = {};
    if (!db_assistant_event(r->ctx->db, r->ctx->arena, r->run.turn, kind, text, append,
                            r->ctx->io->now(r->ctx->io->user, r->ctx->arena), &error)) {
        r->event_failed = true;
        return false;
    }
    return true;
}

// O texto que esperava vai ao banco, numa gravação só. Recusada (o banco ocupado), ele continua
// esperando e vai junto na próxima ida, em vez de sumir da conversa.
static void ag_ai_flush(Ag_AiRun *r)
{
    r->flushed_us = process_clock_us();
    if (r->pending.count == 0) {
        return;
    }
    Str8 text = str8_list_join(r->ctx->arena, &r->pending, S8(""));
    if (!ag_ai_write_event(r, DB_EVENT_TEXTO, text, !r->pending_new)) {
        r->pending = (Str8List) {};
        str8_list_push(r->ctx->arena, &r->pending, text); // um pedaço só, para não juntar de novo
        return;
    }
    r->pending = (Str8List) {};
    r->pending_new = false; // o resto deste texto continua o evento que acabou de ir
}

// Um evento que não é o texto do agente (uma ferramenta, um aviso, um erro): o texto que esperava
// vai antes, para a ordem ficar a de chegada.
static void ag_ai_event(Ag_AiRun *r, Db_EventKind kind, Str8 text, bool append)
{
    if (text.len == 0) {
        return;
    }
    ag_ai_flush(r);
    r->last_text = false;
    ag_ai_write_event(r, kind, text, append);
}

static void ag_ai_save_session(Ag_AiRun *r, Str8 session)
{
    if (session.len == 0 || r->session_saved) {
        return;
    }
    r->session = str8_copy(r->ctx->arena, session);
    Str8 error = {};
    r->session_saved =
        db_assistant_set_session(r->ctx->db, r->ctx->arena, r->run.conversation, r->session,
                                 r->ctx->io->now(r->ctx->io->user, r->ctx->arena), &error);
}

// A CLI começou (ou terminou) a sessão: a nova do Claude é a que o turno criou (--session-id); as
// outras, a que a CLI diz (o Codex e o Gemini dão a deles).
static void ag_ai_session_started(Ag_AiRun *r, Str8 reported)
{
    ag_ai_save_session(r, r->session_pending ? r->session : reported);
}

// Um texto do agente: com `append`, continua o texto anterior quando o último evento foi texto (os
// pedaços que chegam aos poucos); um bloco novo (new_block) continua num parágrafo novo. Ele espera
// em `pending` (ag_ai_flush); cada pedaço é copiado uma vez e nunca juntado de novo aos anteriores.
static void ag_ai_text(Ag_AiRun *r, Str8 text, bool append)
{
    if (text.len == 0) {
        return;
    }
    Arena *arena = r->ctx->arena;
    append = append && r->last_text;
    if (append && r->new_block) {
        str8_list_push(arena, &r->pending, S8("\n\n"));
        str8_list_push(arena, &r->texts, S8("\n\n"));
    }
    r->new_block = false;
    if (!append) {
        ag_ai_flush(r); // o texto de antes era de outro evento
        r->pending_new = true;
        if (r->texts.count > 0) {
            str8_list_push(arena, &r->texts, S8("\n\n"));
        }
    }
    r->last_text = true;
    Str8 piece = str8_copy(arena, text);
    str8_list_push(arena, &r->pending, piece);
    str8_list_push(arena, &r->texts, piece);
    if (r->pending.total_len >= AG_AI_FLUSH_BYTES) {
        ag_ai_flush(r);
    }
}

// Uma ferramenta: o verbo da ação e o resumo (o comando, o arquivo, a busca), numa linha.
static void ag_ai_tool(Ag_AiRun *r, Str8 name, Str8 detail)
{
    static const struct {
        const char *name;
        const char *verb;
    } verbs[] = {
        {"Bash", "Rodou"},
        {"Read", "Leu"},
        {"Write", "Escreveu"},
        {"Edit", "Editou"},
        {"MultiEdit", "Editou"},
        {"NotebookEdit", "Editou"},
        {"Grep", "Procurou"},
        {"Glob", "Listou"},
        {"WebSearch", "Buscou na web"},
        {"WebFetch", "Abriu"},
        {"Task", "Delegou"},
        {"Agent", "Delegou"},
        {"run_shell_command", "Rodou"},
        {"read_file", "Leu"},
        {"write_file", "Escreveu"},
        {"replace", "Editou"},
        {"glob", "Listou"},
        {"search_file_content", "Procurou"},
        {"google_web_search", "Buscou na web"},
        {"web_fetch", "Abriu"},
    };
    if (str8_equal(name, S8("TodoWrite")) || str8_equal(name, S8("write_todos"))) {
        return; // a lista de tarefas da própria CLI: ruído no chat
    }
    Str8 verb = name;
    for (u32 i = 0; i < ARRAY_COUNT(verbs); i++) {
        if (str8_equal(name, str8_cstr(verbs[i].name))) {
            verb = str8_cstr(verbs[i].verb);
            break;
        }
    }
    Arena *arena = r->ctx->arena;
    Str8 line = ag_ai_line(arena, detail, AG_AI_TOOL_MAX);
    ag_ai_event(r, DB_EVENT_FERRAMENTA,
                line.len > 0 ? str8_fmt(arena, "%.*s: %.*s", (int) verb.len, verb.data,
                                        (int) line.len, line.data)
                             : verb,
                false);
}

static void ag_ai_fail(Ag_AiRun *r, Str8 reason)
{
    r->failed = true;
    if (r->reason.len == 0 && reason.len > 0) {
        r->reason = ag_ai_line(r->ctx->arena, reason, 1000);
    }
}

// Uma janela de uso: `fraction` de 0 a 1 (o Claude) ou de 0 a 100 (`percent`), e o fim em segundos
// desde 1970 (ou milissegundos), já como hora local pelo SQLite.
static void ag_ai_window(Ag_AiRun *r, const char *name, i32 minutes, Str8 used, bool percent,
                         Str8 resets_local)
{
    if (used.len == 0 || r->window_count >= DB_AGENT_WINDOW_MAX) {
        return;
    }
    f64 value = 0.0;
    if (!str8_to_f64(str8_trim(used), &value)) {
        return; // um uso que não é número não vira janela
    }
    value = percent ? value : value * 100.0;
    for (u32 i = 0; i < r->window_count; i++) {
        if (str8_equal(r->windows[i].name, str8_cstr(name))) {
            r->windows[i].used = (f32) CLAMP(value, 0.0, 100.0);
            r->windows[i].resets_at = resets_local;
            return;
        }
    }
    r->windows[r->window_count++] = (Db_AgentWindow) {
        .name = str8_cstr(name),
        .used = (f32) CLAMP(value, 0.0, 100.0),
        .resets_at = str8_copy(r->ctx->arena, resets_local),
        .minutes = minutes,
    };
}

// O fim de uma janela em segundos (ou milissegundos) desde 1970, como hora local.
#define AG_AI_LOCAL(x)                                                           \
    "coalesce(datetime(CASE WHEN " x " > 100000000000 THEN " x " / 1000 ELSE " x \
    " END, 'unixepoch', 'localtime'), '')"

// ---- Claude Code ----

static const char AG_AI_CLAUDE_SQL[] =
    "SELECT ?1 ->> '$.type', ?1 ->> '$.subtype', ?1 ->> '$.session_id', "
    "?1 ->> '$.event.type', ?1 ->> '$.event.delta.type', ?1 ->> '$.event.delta.text', "
    "?1 ->> '$.result', coalesce(?1 ->> '$.is_error', 0), "
    "?1 ->> '$.rate_limit_info.unifiedWindows.five_hour.utilization', " AG_AI_LOCAL(
        "(?1 ->> '$.rate_limit_info.unifiedWindows.five_hour.resetsAt')") ", "
                                                                          "?1 ->> "
                                                                          "'$.rate_limit_info."
                                                                          "unifiedWindows.seven_"
                                                                          "day.utilization',"
                                                                          " " AG_AI_LOCAL(
                                                                              "(?1 ->> "
                                                                              "'$.rate_limit_info."
                                                                              "unifiedWindows."
                                                                              "seven_day.resetsAt'"
                                                                              ")") ", "
                                                                                   "?1 ->> "
                                                                                   "'$.event."
                                                                                   "content_block."
                                                                                   "type', "
                                                                                   "?1 ->> "
                                                                                   "'$.errors[0]'";

// Os blocos de uma mensagem do Claude: as ferramentas que ele chamou (o nome e o resumo da
// entrada) e as que falharam.
static const char AG_AI_CLAUDE_BLOCKS[] =
    "SELECT b.value ->> '$.type', coalesce(b.value ->> '$.name', ''), "
    "coalesce(b.value ->> '$.input.command', b.value ->> '$.input.file_path', "
    "b.value ->> '$.input.path', b.value ->> '$.input.pattern', b.value ->> '$.input.query', "
    "b.value ->> '$.input.url', b.value ->> '$.input.description', "
    "b.value ->> '$.input.prompt', ''), coalesce(b.value ->> '$.is_error', 0), "
    "coalesce(CASE json_type(b.value, '$.content') WHEN 'text' THEN b.value ->> '$.content' "
    "ELSE (SELECT group_concat(c.value ->> '$.text', ' ') FROM json_each(b.value, '$.content') "
    "AS c) END, '') "
    "FROM json_each(?1, '$.message.content') AS b";

static void ag_ai_claude_line(Ag_AiRun *r, Arena *tmp, Str8 line)
{
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = line};
    Db_Table t = {};
    Str8 error = {};
    if (!db_select(r->ctx->db, tmp, str8_cstr(AG_AI_CLAUDE_SQL), &arg, 1, 1, MB(64), &t, &error)) {
        return;
    }
    ag_ai_repair(tmp, &t);
    Str8 type = ag_ai_cell(&t, 0);
    if (str8_equal(type, S8("system")) && str8_equal(ag_ai_cell(&t, 1), S8("init"))) {
        ag_ai_session_started(r, ag_ai_cell(&t, 2));
    } else if (str8_equal(type, S8("stream_event"))) {
        Str8 event = ag_ai_cell(&t, 3);
        if (str8_equal(event, S8("content_block_delta")) &&
            str8_equal(ag_ai_cell(&t, 4), S8("text_delta"))) {
            ag_ai_text(r, ag_ai_cell(&t, 5), true);
        } else if (str8_equal(event, S8("content_block_start")) &&
                   str8_equal(ag_ai_cell(&t, 12), S8("text"))) {
            r->new_block = true; // depois de outro texto, o parágrafo novo começa separado
        }
    } else if (str8_equal(type, S8("assistant")) || str8_equal(type, S8("user"))) {
        Db_Table blocks = {};
        if (!db_select(r->ctx->db, tmp, str8_cstr(AG_AI_CLAUDE_BLOCKS), &arg, 1, 256, MB(64),
                       &blocks, &error)) {
            return;
        }
        ag_ai_repair(tmp, &blocks);
        for (u64 i = 0; i < blocks.row_count; i++) {
            const Db_Cell *row = &blocks.cells[i * blocks.column_count];
            if (str8_equal(row[0].text, S8("tool_use"))) {
                ag_ai_tool(r, row[1].text, row[2].text);
            } else if (str8_equal(row[0].text, S8("tool_result")) &&
                       str8_equal(row[3].text, S8("1"))) {
                Str8 what = ag_ai_line(tmp, row[4].text, 300);
                ag_ai_event(r, DB_EVENT_AVISO,
                            str8_fmt(tmp, "A ferramenta falhou: %.*s", (int) what.len, what.data),
                            false);
            }
        }
    } else if (str8_equal(type, S8("rate_limit_event"))) {
        ag_ai_window(r, "Janela de 5 horas", 300, ag_ai_cell(&t, 8), false, ag_ai_cell(&t, 9));
        ag_ai_window(r, "Semanal", 10080, ag_ai_cell(&t, 10), false, ag_ai_cell(&t, 11));
    } else if (str8_equal(type, S8("result"))) {
        // O primeiro dos erros diz o motivo de uma falha sem texto ("error_during_execution" só
        // diz que falhou). A sessão retomada que não existe (nunca criada, ou apagada) não é
        // gravada de novo: o turno recomeça numa nova (ag_ai_execute).
        Str8 first_error = ag_ai_cell(&t, 13);
        if (str8_starts_with(first_error, S8("No conversation found"))) {
            r->session_missing = true;
        } else {
            ag_ai_session_started(r, ag_ai_cell(&t, 2));
        }
        r->final_text = str8_copy(r->ctx->arena, ag_ai_cell(&t, 6));
        if (str8_equal(ag_ai_cell(&t, 7), S8("1")) ||
            !str8_equal(ag_ai_cell(&t, 1), S8("success"))) {
            ag_ai_fail(r, r->final_text.len > 0 ? r->final_text
                          : first_error.len > 0 ? first_error
                                                : ag_ai_cell(&t, 1));
        }
    }
}

// ---- Codex ----

static const char AG_AI_CODEX_SQL[] =
    "SELECT ?1 ->> '$.type', ?1 ->> '$.thread_id', "
    "coalesce(?1 ->> '$.item.type', ?1 ->> '$.item.item_type', ''), "
    "coalesce(?1 ->> '$.item.text', ''), coalesce(?1 ->> '$.item.command', ''), "
    "?1 ->> '$.item.exit_code', "
    "coalesce((SELECT group_concat(c.value ->> '$.path', ', ') FROM json_each(?1, "
    "'$.item.changes') AS c), ''), "
    "coalesce(?1 ->> '$.item.server', '') || iif(?1 ->> '$.item.tool' IS NULL, '', '.' || "
    "(?1 ->> '$.item.tool')), coalesce(?1 ->> '$.item.query', ''), "
    "coalesce(?1 ->> '$.error.message', ?1 ->> '$.message', '')";

static void ag_ai_codex_line(Ag_AiRun *r, Arena *tmp, Str8 line)
{
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = line};
    Db_Table t = {};
    Str8 error = {};
    if (!db_select(r->ctx->db, tmp, str8_cstr(AG_AI_CODEX_SQL), &arg, 1, 1, MB(64), &t, &error)) {
        return;
    }
    ag_ai_repair(tmp, &t);
    Str8 type = ag_ai_cell(&t, 0);
    Str8 item = ag_ai_cell(&t, 2);
    if (str8_equal(type, S8("thread.started"))) {
        ag_ai_save_session(r, ag_ai_cell(&t, 1));
    } else if (str8_equal(type, S8("item.started"))) {
        if (str8_equal(item, S8("command_execution"))) {
            ag_ai_tool(r, S8("Bash"), ag_ai_cell(&t, 4));
        }
    } else if (str8_equal(type, S8("item.completed"))) {
        if (str8_equal(item, S8("agent_message"))) {
            r->new_block = true;
            ag_ai_text(r, ag_ai_cell(&t, 3), true);
        } else if (str8_equal(item, S8("command_execution"))) {
            Str8 code = ag_ai_cell(&t, 5);
            if (code.len > 0 && !str8_equal(code, S8("0"))) {
                ag_ai_event(r, DB_EVENT_AVISO,
                            str8_fmt(tmp, "O comando terminou com o código %.*s", (int) code.len,
                                     code.data),
                            false);
            }
        } else if (str8_equal(item, S8("file_change"))) {
            ag_ai_tool(r, S8("Edit"), ag_ai_cell(&t, 6));
        } else if (str8_equal(item, S8("mcp_tool_call"))) {
            ag_ai_tool(r, S8("Usou"), ag_ai_cell(&t, 7));
        } else if (str8_equal(item, S8("web_search"))) {
            ag_ai_tool(r, S8("WebSearch"), ag_ai_cell(&t, 8));
        }
    } else if (str8_equal(type, S8("turn.failed")) || str8_equal(type, S8("error"))) {
        Str8 message = ag_ai_cell(&t, 9);
        if (str8_equal(type, S8("turn.failed"))) {
            ag_ai_fail(r, message);
        } else {
            ag_ai_event(r, DB_EVENT_AVISO, message, false);
            r->reason = r->reason.len == 0 ? str8_copy(r->ctx->arena, message) : r->reason;
        }
    }
}

// O último retrato de uso no arquivo da sessão do Codex (`path`): as duas janelas (a de 5 horas e
// a semanal), em `r`.
static void ag_ai_codex_rollout_usage(Ag_AiRun *r, Arena *tmp, Str8 path)
{
    Str8 data = {};
    Str8 error = {};
    if (!file_read_all(tmp, path, MB(256), &data, &error)) {
        return;
    }
    Str8 needle = S8("\"rate_limits\"");
    u64 at = data.len;
    for (u64 i = data.len; i > 0 && at == data.len; i--) {
        if (data.data[i - 1] == '\n' || i == 1) {
            u64 start = data.data[i - 1] == '\n' ? i : 0;
            u64 end = start;
            while (end < data.len && data.data[end] != '\n') {
                end++;
            }
            Str8 line = str8_substr(data, start, end);
            if (str8_find(line, needle, 0) < line.len &&
                str8_find(line, S8("\"used_percent\""), 0) < line.len) {
                at = start;
            }
        }
    }
    if (at == data.len) {
        return;
    }
    u64 end = at;
    while (end < data.len && data.data[end] != '\n') {
        end++;
    }
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = str8_substr(data, at, end)};
    Db_Table t = {};
    if (!db_select(
            r->ctx->db, tmp,
            str8_cstr(
                "SELECT ?1 ->> '$.payload.rate_limits.primary.used_percent', "
                "?1 ->> '$.payload.rate_limits.primary.window_minutes', " AG_AI_LOCAL(
                    "(?1 ->> '$.payload.rate_limits.primary.resets_at')") ", "
                                                                          "?1 ->> "
                                                                          "'$.payload.rate_limits."
                                                                          "secondary.used_percent',"
                                                                          " "
                                                                          "?1 ->> "
                                                                          "'$.payload.rate_limits."
                                                                          "secondary.window_"
                                                                          "minutes', " AG_AI_LOCAL(
                                                                              "(?1 ->> "
                                                                              "'$.payload.rate_"
                                                                              "limits.secondary."
                                                                              "resets_at')")),
            &arg, 1, 1, MB(1), &t, &error)) {
        return;
    }
    for (u32 w = 0; w < 2; w++) {
        Str8 minutes = ag_ai_cell(&t, w * 3u + 1u);
        i64 m64 = 0;
        i32 m = str8_to_i64(minutes, &m64) && m64 > 0 && m64 <= INT32_MAX ? (i32) m64 : 0;
        const char *name = m == 300 ? "Janela de 5 horas" : m == 10080 ? "Semanal" : nullptr;
        if (name == nullptr && m > 0) {
            name = str8_to_cstr(r->ctx->arena, m % 1440 == 0
                                                   ? str8_fmt(tmp, "Janela de %d dias", m / 1440)
                                                   : str8_fmt(tmp, "Janela de %d horas", m / 60));
        }
        if (name != nullptr) {
            ag_ai_window(r, name, m, ag_ai_cell(&t, w * 3u), true, ag_ai_cell(&t, w * 3u + 2u));
        }
    }
}

// A pasta das sessões do Codex ($CODEX_HOME/sessions ou ~/.codex/sessions).
static Str8 ag_ai_codex_sessions(Arena *arena)
{
    const char *home = getenv("CODEX_HOME");
    if (home != nullptr && home[0] != '\0') {
        return str8_fmt(arena, "%s/sessions", home);
    }
#ifdef _WIN32
    home = getenv("USERPROFILE");
#else
    home = getenv("HOME");
#endif
    return home != nullptr && home[0] != '\0' ? str8_fmt(arena, "%s/.codex/sessions", home)
                                              : (Str8) {};
}

// O nome mais "alto" de uma pasta (os anos, os meses e os dias do Codex são numéricos), ou o
// arquivo de sessão mais novo de um dia (o nome começa com a data e a hora).
static Str8 ag_ai_highest(Arena *arena, Str8 dir, Str8 suffix)
{
    Str8List names = {};
    Str8 error = {};
    Str8 best = {};
    if (!file_list_dir(arena, dir, &names, &error)) {
        return best;
    }
    for (Str8Node *node = names.first; node != nullptr; node = node->next) {
        if (suffix.len > 0 && !str8_ends_with(node->string, suffix)) {
            continue;
        }
        if (best.len == 0 || ag_ai_version_cmp(node->string, best) > 0 ||
            (ag_ai_version_cmp(node->string, best) == 0 &&
             memcmp(node->string.data, best.data, MIN(node->string.len, best.len)) > 0)) {
            best = node->string;
        }
    }
    return best;
}

// O arquivo da sessão `thread` do Codex (nos últimos dias), ou o mais novo de todos se `thread` é
// vazio; vazio se não há.
static Str8 ag_ai_codex_rollout(Arena *arena, Str8 thread)
{
    Str8 root = ag_ai_codex_sessions(arena);
    if (root.len == 0) {
        return (Str8) {};
    }
    Str8 year = ag_ai_highest(arena, root, (Str8) {});
    Str8 year_dir =
        str8_fmt(arena, "%.*s/%.*s", (int) root.len, root.data, (int) year.len, year.data);
    Str8 month = ag_ai_highest(arena, year_dir, (Str8) {});
    Str8 month_dir = str8_fmt(arena, "%.*s/%.*s", (int) year_dir.len, year_dir.data,
                              (int) month.len, month.data);
    if (year.len == 0 || month.len == 0) {
        return (Str8) {};
    }
    // Os dias do mês, do mais novo ao mais velho (até 7).
    Str8List days = {};
    Str8 error = {};
    if (!file_list_dir(arena, month_dir, &days, &error)) {
        return (Str8) {};
    }
    Str8 suffix = thread.len > 0 ? str8_fmt(arena, "%.*s.jsonl", (int) thread.len, thread.data)
                                 : S8(".jsonl");
    for (u32 tries = 0; tries < 7; tries++) {
        Str8 best = {};
        for (Str8Node *node = days.first; node != nullptr; node = node->next) {
            if (node->string.len > 0 &&
                (best.len == 0 || ag_ai_version_cmp(node->string, best) > 0)) {
                best = node->string;
            }
        }
        if (best.len == 0) {
            break;
        }
        Str8 day_dir = str8_fmt(arena, "%.*s/%.*s", (int) month_dir.len, month_dir.data,
                                (int) best.len, best.data);
        Str8 file = ag_ai_highest(arena, day_dir, suffix);
        if (file.len > 0) {
            return str8_fmt(arena, "%.*s/%.*s", (int) day_dir.len, day_dir.data, (int) file.len,
                            file.data);
        }
        for (Str8Node *node = days.first; node != nullptr; node = node->next) {
            if (str8_equal(node->string, best)) {
                node->string = (Str8) {}; // o próximo mais novo
            }
        }
    }
    return (Str8) {};
}

// ---- Gemini CLI ----

static const char AG_AI_GEMINI_SQL[] =
    "SELECT ?1 ->> '$.type', ?1 ->> '$.session_id', coalesce(?1 ->> '$.role', ''), "
    "coalesce(?1 ->> '$.content', ''), coalesce(?1 ->> '$.delta', 0), "
    "coalesce(?1 ->> '$.tool_name', ''), coalesce(?1 ->> '$.parameters.command', "
    "?1 ->> '$.parameters.file_path', ?1 ->> '$.parameters.absolute_path', "
    "?1 ->> '$.parameters.path', ?1 ->> '$.parameters.pattern', ?1 ->> '$.parameters.query', "
    "?1 ->> '$.parameters.url', ''), coalesce(?1 ->> '$.status', ''), "
    "coalesce(?1 ->> '$.error.message', ?1 ->> '$.message', ?1 ->> '$.output', '')";

static void ag_ai_gemini_line(Ag_AiRun *r, Arena *tmp, Str8 line)
{
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = line};
    Db_Table t = {};
    Str8 error = {};
    if (!db_select(r->ctx->db, tmp, str8_cstr(AG_AI_GEMINI_SQL), &arg, 1, 1, MB(64), &t, &error)) {
        return;
    }
    ag_ai_repair(tmp, &t);
    Str8 type = ag_ai_cell(&t, 0);
    if (str8_equal(type, S8("init"))) {
        ag_ai_save_session(r, ag_ai_cell(&t, 1));
    } else if (str8_equal(type, S8("message")) && str8_equal(ag_ai_cell(&t, 2), S8("assistant"))) {
        ag_ai_text(r, ag_ai_cell(&t, 3), true);
    } else if (str8_equal(type, S8("tool_use"))) {
        ag_ai_tool(r, ag_ai_cell(&t, 5), ag_ai_cell(&t, 6));
    } else if (str8_equal(type, S8("tool_result")) && str8_equal(ag_ai_cell(&t, 7), S8("error"))) {
        Str8 what = ag_ai_line(tmp, ag_ai_cell(&t, 8), 300);
        ag_ai_event(r, DB_EVENT_AVISO,
                    str8_fmt(tmp, "A ferramenta falhou: %.*s", (int) what.len, what.data), false);
    } else if (str8_equal(type, S8("error"))) {
        ag_ai_event(r, DB_EVENT_AVISO, ag_ai_cell(&t, 8), false);
    } else if (str8_equal(type, S8("result")) && !str8_equal(ag_ai_cell(&t, 7), S8("success"))) {
        ag_ai_fail(r, ag_ai_cell(&t, 8));
    }
}

// ---- Rodar ----

static void ag_ai_line_any(Ag_AiRun *r, Str8 line)
{
    // Uma saída em outra codificação (os bytes de um Latin-1): o inválido vira U+FFFD.
    line = str8_trim(str8_utf8_repair(r->ctx->arena, line));
    if (line.len == 0) {
        return;
    }
    if (line.data[0] != '{') {
        // A saída de erro da CLI (avisos, o motivo de uma falha): as últimas linhas ficam.
        if (r->tail_count == AG_AI_TAIL) {
            memmove(r->tail, r->tail + 1, sizeof(r->tail[0]) * (AG_AI_TAIL - 1u));
            r->tail_count--;
        }
        r->tail[r->tail_count++] = ag_ai_line(r->ctx->arena, line, 400);
        return;
    }
    TempArena tmp = scratch_begin(&r->ctx->arena, 1);
    switch (r->run.kind) {
    case DB_AGENT_CLAUDE:
        ag_ai_claude_line(r, tmp.arena, line);
        break;
    case DB_AGENT_CODEX:
        ag_ai_codex_line(r, tmp.arena, line);
        break;
    case DB_AGENT_GEMINI:
    case DB_AGENT_KIND_COUNT:
        ag_ai_gemini_line(r, tmp.arena, line);
        break;
    }
    scratch_end(tmp);
}

// As ferramentas da CLI do Claude no perfil restrito: as de arquivo (presas pelo --restricted à
// pasta de trabalho e às --add-dir) e a busca na web; nada que rode comando.
#define AG_AI_CLAUDE_TOOLS "Read,Write,Edit,Glob,Grep,WebSearch,WebFetch"

// A CLI é um script do cmd.exe: o .cmd que o npm instala no Windows (claude.cmd, codex.cmd,
// gemini.cmd). Por ele, um argumento com aspas, %, ! ou quebra de linha não passa sem mudar, e
// base_process_win32.c o recusa: o que tem disso vai por arquivo (ag_ai_run_file), pela entrada
// padrão ou numa forma sem aspas duplas (ag_ai_toml). Fora do Windows, nunca.
static bool ag_ai_is_script(Str8 command)
{
#ifdef _WIN32
    if (command.len < 4) {
        return false;
    }
    Str8 tail = str8_skip(command, command.len - 4u);
    u8 low[4];
    for (u32 i = 0; i < 4; i++) {
        u8 c = tail.data[i];
        low[i] = c >= 'A' && c <= 'Z' ? (u8) (c + 32) : c;
    }
    return memcmp(low, ".cmd", 4) == 0 || memcmp(low, ".bat", 4) == 0;
#else
    (void) command;
    return false;
#endif
}

// Um arquivo do turno com `content`, em <pasta do banco>/assistente/turno-<N>-<nome>, para o que a
// linha de comando de um script não leva; ag_ai_run_files_delete o apaga no fim. Vazio, com a
// falha no turno, se não pôde ser gravado.
static Str8 ag_ai_run_file(Ag_AiRun *r, const char *name, Str8 content)
{
    Ag_Ctx *ctx = r->ctx;
    ASSERT(r->run_file_count < ARRAY_COUNT(r->run_files));
    Str8 folder = db_folder(ctx->db, ctx->arena);
    Str8 error = S8("o banco é temporário (em memória)");
    Str8 dir = folder.len > 0 ? str8_path_join(ctx->arena, folder, S8("assistente")) : (Str8) {};
    Str8 file = str8_fmt(ctx->arena, "turno-%lld-%s", (long long) r->run.turn, name);
    Str8 path = str8_path_join(ctx->arena, dir, file);
    if (dir.len == 0 || !file_make_dirs(ctx->arena, dir, &error) ||
        !file_write_atomic(ctx->arena, path, content, &error)) {
        ag_ai_fail(r, str8_fmt(ctx->arena,
                               "o arquivo do pedido para a CLI (%s) não pôde ser gravado: %.*s",
                               name, (int) error.len, error.data));
        return (Str8) {};
    }
    r->run_files[r->run_file_count++] = path;
    return path;
}

static void ag_ai_run_files_delete(Ag_AiRun *r)
{
    for (u32 i = 0; i < r->run_file_count; i++) {
        Str8 ignored = {};
        (void) file_delete(r->ctx->arena, r->run_files[i], &ignored);
    }
    r->run_file_count = 0;
}

// O servidor MCP restrito da ferramenta, no JSON do --mcp-config do Claude.
static Str8 ag_ai_claude_mcp(Ag_Ctx *ctx)
{
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"mcpServers\":{\"mentoria\":{\"command\":");
    ag_buf_json_string(&b, ag_ai_tool_path(ctx));
    ag_buf_cstr(&b, ",\"args\":[\"mcp\",\"--restrito\",\"--banco\",");
    ag_buf_json_string(&b, ctx->db_path);
    ag_buf_cstr(&b, "]}}}");
    return ag_buf_done(&b);
}

// Uma string TOML num valor de -c do Codex: a string JSON serve (as mesmas sequências de escape,
// sem o \/). Para um script (`literal`), a string literal do TOML, entre aspas simples e sem
// escapes, sem as aspas duplas que o cmd.exe não passa; um valor com aspa simples ou quebra de
// linha (que a literal não leva) continua na JSON, e o script o recusa com o motivo.
static void ag_ai_toml_text(Ag_Buf *b, Str8 value, bool literal)
{
    bool plain = literal;
    for (u64 i = 0; plain && i < value.len; i++) {
        plain = value.data[i] != '\'' && value.data[i] != '\n' && value.data[i] != '\r';
    }
    if (!plain) {
        ag_buf_json_string(b, value);
        return;
    }
    ag_buf_cstr(b, "'");
    ag_buf_str(b, value);
    ag_buf_cstr(b, "'");
}

static Str8 ag_ai_toml(Ag_Ctx *ctx, const char *key, Str8 value, bool literal)
{
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, key);
    ag_buf_cstr(&b, "=");
    ag_ai_toml_text(&b, value, literal);
    return ag_buf_done(&b);
}

#define AG_AI_ARGV_MAX 48u

// A linha de comando da CLI para o turno (e a entrada padrão com o pedido). O perfil restrito troca
// a liberação total pelos limites de cada CLI (docs/arquitetura.md, "Assistente de IA"); quem chama
// já recusou o restrito onde ele não existe.
static u32 ag_ai_argv(Ag_AiRun *r, Str8 command, Str8 brain, Str8 *argv, Str8 *input)
{
    Ag_Ctx *ctx = r->ctx;
    const Db_AssistantRun *run = &r->run;
    bool restricted = run->profile == DB_AGENT_RESTRITO;
    Str8 preamble = ag_ai_preamble(ctx, brain, run);
    Str8 request = run->context.len > 0
                       ? str8_fmt(ctx->arena, "Contexto do app: %.*s\n\nPedido do dono:\n%.*s",
                                  (int) run->context.len, run->context.data, (int) run->request.len,
                                  run->request.data)
                       : run->request;
    bool first = run->session.len == 0;
    bool script = ag_ai_is_script(command);
    u32 n = 0;
    argv[n++] = command;
    switch (run->kind) {
    case DB_AGENT_CLAUDE: {
        // Por um script (o claude.cmd do npm), o JSON do servidor MCP e o preâmbulo (aspas e
        // quebras de linha) vão em arquivos, que o Claude aceita no lugar do texto.
        argv[n++] = S8("-p");
        argv[n++] = S8("--output-format");
        argv[n++] = S8("stream-json");
        argv[n++] = S8("--verbose");
        argv[n++] = S8("--include-partial-messages");
        if (restricted) {
            // Sem terminal; as ferramentas de arquivo só no brain e nos arquivos; sem as
            // configurações e os MCP do usuário (ganchos, permissões, outros servidores); o que
            // pediria aprovação é negado (ninguém responde num -p).
            argv[n++] = S8("--restricted");
            argv[n++] = S8("--tools");
            argv[n++] = S8(AG_AI_CLAUDE_TOOLS);
            argv[n++] = S8("--permission-mode");
            argv[n++] = S8("dontAsk");
            argv[n++] = S8("--permission-prompts");
            argv[n++] = S8("none");
            argv[n++] = S8("--allowedTools");
            argv[n++] = S8("mcp__mentoria " AG_AI_CLAUDE_TOOLS);
            argv[n++] = S8("--strict-mcp-config");
            argv[n++] = S8("--mcp-config");
            argv[n++] = script ? ag_ai_run_file(r, "mcp.json", ag_ai_claude_mcp(ctx))
                               : ag_ai_claude_mcp(ctx);
            argv[n++] = S8("--add-dir");
            argv[n++] = ag_ai_files_dir(ctx);
        } else {
            argv[n++] = S8("--dangerously-skip-permissions");
            // Sem os ganchos e os plugins do usuário: o assistente do app é previsível.
            argv[n++] = S8("--setting-sources");
            argv[n++] = S8("project,local");
        }
        if (script) {
            argv[n++] = S8("--append-system-prompt-file");
            argv[n++] = ag_ai_run_file(r, "sistema.md", preamble);
        } else {
            argv[n++] = S8("--append-system-prompt");
            argv[n++] = preamble;
        }
        if (first) {
            r->session = ag_ai_uuid(ctx->arena,
                                    str8_fmt(ctx->arena, "%lld|%lld|%lld|%.*s",
                                             (long long) run->turn, (long long) run->conversation,
                                             (long long) process_current_pid(), (int) ctx->now.len,
                                             ctx->now.data));
            r->session_pending = true; // gravada quando a CLI a começa (ag_ai_session_started)
            argv[n++] = S8("--session-id");
            argv[n++] = r->session;
        } else {
            argv[n++] = S8("--resume");
            argv[n++] = run->session;
        }
        if (run->model.len > 0) {
            argv[n++] = S8("--model");
            argv[n++] = run->model;
        }
        if (run->effort.len > 0) {
            argv[n++] = S8("--effort");
            argv[n++] = run->effort;
        }
        *input = request;
        break;
    }
    case DB_AGENT_CODEX:
        argv[n++] = S8("exec");
        if (!first) {
            argv[n++] = S8("resume");
        }
        argv[n++] = S8("--json");
        argv[n++] = S8("--skip-git-repo-check");
        if (restricted) {
            // O sandbox dele: os comandos escrevem só no brain (a pasta de trabalho) e nos
            // arquivos, sem o /tmp e sem rede; nada pede aprovação. Sem a configuração e as regras
            // do usuário (outros servidores MCP rodariam fora do sandbox). Tudo por -c, que o
            // resume também aceita.
            // Por um script (o codex.cmd do npm), as strings TOML vão entre aspas simples
            // (ag_ai_toml_text): as duplas não passam pelo cmd.exe.
            argv[n++] = S8("--ignore-user-config");
            argv[n++] = S8("--ignore-rules");
            argv[n++] = S8("-c");
            argv[n++] = ag_ai_toml(ctx, "sandbox_mode", S8("workspace-write"), script);
            argv[n++] = S8("-c");
            argv[n++] = ag_ai_toml(ctx, "approval_policy", S8("never"), script);
            argv[n++] = S8("-c");
            Ag_Buf roots = {.arena = ctx->arena};
            ag_buf_cstr(&roots, "sandbox_workspace_write.writable_roots=[");
            ag_ai_toml_text(&roots, ag_ai_files_dir(ctx), script);
            ag_buf_cstr(&roots, "]");
            argv[n++] = ag_buf_done(&roots);
            argv[n++] = S8("-c");
            argv[n++] = S8("sandbox_workspace_write.exclude_slash_tmp=true");
            argv[n++] = S8("-c");
            argv[n++] = S8("sandbox_workspace_write.exclude_tmpdir_env_var=true");
            argv[n++] = S8("-c");
            argv[n++] =
                ag_ai_toml(ctx, "mcp_servers.mentoria.command", ag_ai_tool_path(ctx), script);
            argv[n++] = S8("-c");
            Ag_Buf args = {.arena = ctx->arena};
            ag_buf_cstr(&args, "mcp_servers.mentoria.args=[");
            const Str8 server[] = {S8("mcp"), S8("--restrito"), S8("--banco"), ctx->db_path};
            for (u32 i = 0; i < ARRAY_COUNT(server); i++) {
                ag_buf_cstr(&args, i > 0 ? "," : "");
                ag_ai_toml_text(&args, server[i], script);
            }
            ag_buf_cstr(&args, "]");
            argv[n++] = ag_buf_done(&args);
            // As ferramentas dele já aprovadas: sem isso, as que gravam pediriam aprovação, que o
            // approval_policy="never" nega. O servidor roda fora do sandbox, com as regras dele.
            argv[n++] = S8("-c");
            argv[n++] = ag_ai_toml(ctx, "mcp_servers.mentoria.default_tools_approval_mode",
                                   S8("approve"), script);
        } else {
            argv[n++] = S8("--dangerously-bypass-approvals-and-sandbox");
        }
        if (run->model.len > 0) {
            argv[n++] = S8("-m");
            argv[n++] = run->model;
        }
        if (run->effort.len > 0) {
            argv[n++] = S8("-c");
            argv[n++] = ag_ai_toml(ctx, "model_reasoning_effort", run->effort, script);
        }
        if (!first) {
            argv[n++] = run->session;
        }
        argv[n++] = S8("-");
        *input = first ? str8_fmt(ctx->arena, "%.*s\n---\n\n%.*s", (int) preamble.len,
                                  preamble.data, (int) request.len, request.data)
                       : request;
        break;
    case DB_AGENT_GEMINI:
    case DB_AGENT_KIND_COUNT:
        argv[n++] = S8("--output-format");
        argv[n++] = S8("stream-json");
        argv[n++] = S8("--yolo");
        argv[n++] = S8("--skip-trust");
        if (!first) {
            argv[n++] = S8("--resume");
            argv[n++] = run->session;
        }
        if (run->model.len > 0) {
            argv[n++] = S8("-m");
            argv[n++] = run->model;
        }
        Str8 text = first ? str8_fmt(ctx->arena, "%.*s\n---\n\n%.*s", (int) preamble.len,
                                     preamble.data, (int) request.len, request.data)
                          : request;
#ifdef _WIN32
        // No Windows o gemini é um .cmd, e o texto livre (as quebras de linha, o %) não passa pelo
        // cmd.exe: vai pela entrada padrão, que a CLI lê sem terminal. shortcut: o --resume com a
        // entrada padrão não foi conferido numa CLI do Gemini de verdade no Windows; conferir num
        // Windows de verdade.
        *input = text;
#else
        // O pedido vai no argumento (a entrada padrão não vale com --resume em algumas versões).
        argv[n++] = str8_fmt(ctx->arena, "--prompt=%.*s", (int) text.len, text.data);
        *input = (Str8) {};
#endif
        break;
    }
    ASSERT(n <= AG_AI_ARGV_MAX);
    return n;
}

static void ag_ai_launch(Ag_AiRun *r, const Str8 *argv, u32 argc, Str8 input, Str8 cwd);

// Roda o turno já reivindicado (r->run): a CLI, a saída lida linha a linha, o fim gravado. O
// estado final em `state` e a resposta em `answer`.
static void ag_ai_execute(Ag_AiRun *r, Db_TurnState *state, Str8 *answer)
{
    Ag_Ctx *ctx = r->ctx;
    Str8 warning = {};
    Str8 brain = ag_ai_brain(ctx, &warning);
    if (warning.len > 0) {
        ag_ai_event(r, DB_EVENT_AVISO, warning, false);
    }
    Str8 command = ag_ai_command(ctx->arena, r->run.command);
    if (command.len == 0) {
        ag_ai_fail(r, str8_fmt(ctx->arena,
                               "o executável do agente (%.*s) não existe mais: registre o agente "
                               "de novo (Configurações › Copiar instruções de configuração)",
                               (int) r->run.command.len, r->run.command.data));
        *state = DB_TURN_ERRO;
        return;
    }
    const char *reason = "";
    if (r->run.profile == DB_AGENT_RESTRITO &&
        !db_agent_restricted_available(r->run.kind, &reason)) {
        // Nunca vira completo sozinho: o dono escolhe o completo em Configurações.
        ag_ai_fail(r, str8_fmt(ctx->arena,
                               "o agente está no perfil restrito, que o %.*s não tem aqui (%s): "
                               "escolha as permissões completas em Configurações para usá-lo",
                               (int) db_agent_kind_label(r->run.kind).len,
                               db_agent_kind_label(r->run.kind).data, reason));
        *state = DB_TURN_ERRO;
        return;
    }
    if (r->run.profile == DB_AGENT_RESTRITO) {
        Str8 files = ag_ai_files_dir(ctx);
        Str8 ignored = {};
        if (brain.len == 0 || files.len == 0 || !file_make_dirs(ctx->arena, files, &ignored)) {
            ag_ai_fail(r, S8("o perfil restrito precisa das pastas do brain e dos arquivos ao "
                             "lado do banco, e elas não puderam ser criadas"));
            *state = DB_TURN_ERRO;
            return;
        }
    }
    Str8 argv[AG_AI_ARGV_MAX];
    for (u32 attempt = 0;; attempt++) {
        Str8 input = {};
        u32 argc = ag_ai_argv(r, command, brain, argv, &input);
        if (!r->failed) {
            ag_ai_launch(r, argv, argc, input, brain);
        }
        ag_ai_run_files_delete(r);
        // A sessão retomada que o Claude não tem (a de um pedido que nem chegou a lançar a CLI,
        // antes de a sessão nova esperar por ela, ou uma apagada): o mesmo pedido, uma vez, numa
        // sessão nova, com o aviso de que a conversa recomeçou. Sem isso, a conversa ficava presa
        // e todo pedido falhava com "error_during_execution".
        if (r->session_missing && attempt == 0 && r->texts.count == 0) {
            r->run.session = (Str8) {};
            r->session_missing = false;
            r->failed = false;
            r->reason = (Str8) {};
            r->final_text = (Str8) {};
            r->tail_count = 0;
            ag_ai_event(r, DB_EVENT_AVISO,
                        S8("A conversa anterior não existe mais no Claude: este pedido começou "
                           "uma conversa nova."),
                        false);
            continue;
        }
        break;
    }
    *answer = r->final_text.len > 0 ? r->final_text : str8_list_join(ctx->arena, &r->texts, S8(""));
    *state = r->failed ? DB_TURN_ERRO : DB_TURN_CONCLUIDO;
}

// Lança a CLI com `argv` (a entrada padrão `input`, na pasta `cwd`) e lê a saída dela, linha a
// linha, até ela terminar. A falha (ela não começou, ou terminou com erro sem dizer por quê) fica
// no turno (ag_ai_fail).
static void ag_ai_launch(Ag_AiRun *r, const Str8 *argv, u32 argc, Str8 input, Str8 cwd)
{
    Ag_Ctx *ctx = r->ctx;
    Str8 error = {};
    Process *process = process_start(
        ctx->arena, &(ProcessOptions) {.argv = argv, .argc = argc, .cwd = cwd, .input = input},
        &error);
    if (process == nullptr) {
        ag_ai_fail(r, error);
        return;
    }
    // A saída, linha a linha (uma linha maior que o teto é descartada inteira).
    u8 *buffer = PUSH_ARRAY_NO_ZERO(ctx->arena, u8, AG_AI_LINE_MAX);
    u64 len = 0;
    bool skipping = false;
    r->flushed_us = process_clock_us();
    for (;;) {
        // Com texto esperando, a leitura tem prazo: o fim dele manda o texto ao banco.
        i32 wait = -1;
        if (r->pending.count > 0) {
            u64 since = process_clock_us() - r->flushed_us;
            wait = since >= AG_AI_FLUSH_US ? 0 : (i32) ((AG_AI_FLUSH_US - since + 999u) / 1000u);
        }
        i64 got = process_read_timeout(process, buffer + len, AG_AI_LINE_MAX - len, wait);
        if (got == PROCESS_READ_TIMEOUT) {
            ag_ai_flush(r);
            continue;
        }
        if (got <= 0) {
            break;
        }
        u64 end = len + (u64) got;
        u64 start = 0;
        for (u64 i = len; i < end; i++) {
            if (buffer[i] == '\n') {
                if (!skipping) {
                    ag_ai_line_any(r, str8(buffer + start, i - start));
                }
                skipping = false;
                start = i + 1u;
            }
        }
        len = end - start;
        memmove(buffer, buffer + start, len);
        if (r->pending.count > 0 && process_clock_us() - r->flushed_us >= AG_AI_FLUSH_US) {
            ag_ai_flush(r); // a CLI não para de mandar: o texto vai mesmo assim, no ritmo
        }
        if (len == AG_AI_LINE_MAX) {
            skipping = true; // longa demais: o resto dela também sai
            len = 0;
        }
    }
    if (len > 0 && !skipping) {
        ag_ai_line_any(r, str8(buffer, len));
    }
    ag_ai_flush(r);
    i32 code = -1;
    (void) process_wait(process, &code);
    process_close(process);
    if (r->run.kind == DB_AGENT_CODEX && r->session.len > 0) {
        TempArena tmp = scratch_begin(&ctx->arena, 1);
        ag_ai_codex_rollout_usage(r, tmp.arena, ag_ai_codex_rollout(tmp.arena, r->session));
        // As janelas ficam em ctx->arena (ag_ai_window copia); o rascunho sai.
        for (u32 i = 0; i < r->window_count; i++) {
            r->windows[i].resets_at = str8_copy(ctx->arena, r->windows[i].resets_at);
        }
        scratch_end(tmp);
    }
    if (code != 0 && !r->failed) {
        Str8List lines = {};
        for (u32 i = 0; i < r->tail_count; i++) {
            str8_list_push(ctx->arena, &lines, r->tail[i]);
        }
        Str8 tail = str8_list_join(ctx->arena, &lines, S8(" "));
        ag_ai_fail(r, tail.len > 0 ? tail
                                   : str8_fmt(ctx->arena, "a CLI terminou com o código %d", code));
    }
}

// Reivindica e roda o turno `turn` e grava o fim; o envelope de saída.
static int ag_ai_run_turn(Ag_Ctx *ctx, i64 turn)
{
    process_lead_group(); // quem cancelar mata o grupo: a CLI e os filhos dela vão junto
    Ag_AiRun r = {.ctx = ctx};
    Str8 error = {};
    if (!db_assistant_claim(ctx->db, ctx->arena, turn, process_current_pid(),
                            ctx->io->now(ctx->io->user, ctx->arena), &r.run, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    r.session = r.run.session;
    Db_TurnState state = DB_TURN_ERRO;
    Str8 answer = {};
    ag_ai_execute(&r, &state, &answer);
    if (r.window_count > 0) {
        // O turno conta só as janelas que a CLI mandou (o Claude: a de 5 horas e a semanal); as
        // outras que o teste leu (a semanal do Fable) continuam, com o valor de antes.
        Db_Agent before = {};
        if (db_agent_load(ctx->db, ctx->arena, &before, &error)) {
            for (u32 i = 0; i < before.window_count && r.window_count < DB_AGENT_WINDOW_MAX; i++) {
                bool sent = false;
                for (u32 k = 0; k < r.window_count && !sent; k++) {
                    sent = str8_equal(r.windows[k].name, before.windows[i].name);
                }
                if (!sent) {
                    r.windows[r.window_count++] = before.windows[i];
                }
            }
        }
        // Só para o registro que atendeu: um agente registrado no meio não herda este uso.
        Db_AgentSeen seen = {.kind = r.run.kind, .registered_at = r.run.registered_at};
        (void) db_agent_set_usage(ctx->db, ctx->arena, &seen, r.windows, r.window_count, (Str8) {},
                                  ctx->io->now(ctx->io->user, ctx->arena), &error);
    }
    if (state == DB_TURN_ERRO && r.reason.len > 0) {
        ag_ai_event(&r, DB_EVENT_ERRO, r.reason, false);
    }
    if (!db_assistant_finish(ctx->db, ctx->arena, turn, state, answer, r.reason,
                             ctx->io->now(ctx->io->user, ctx->arena), &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"turno\":");
    ag_buf_i64(&b, turn);
    ag_buf_cstr(&b, ",\"estado\":");
    ag_buf_json_string(&b, db_turn_state_name(state));
    ag_buf_cstr(&b, ",\"resposta\":");
    ag_buf_json_string(&b, answer);
    ag_buf_cstr(&b, ",\"erro\":");
    if (state == DB_TURN_ERRO) {
        ag_buf_json_string(&b, r.reason);
    } else {
        ag_buf_cstr(&b, "null");
    }
    ag_buf_cstr(&b, "}");
    return ag_emit_write(ctx, ag_buf_done(&b));
}

static int ag_op_assistente_rodar(Ag_Ctx *ctx)
{
    i64 turn = 0;
    if (!ag_parse_i64(ag_arg(ctx, "turno"), &turn) || turn <= 0) {
        return ag_emit_error(ctx, AG_USO, S8("assistente rodar: --turno é o número do pedido"),
                             (Str8) {});
    }
    return ag_ai_run_turn(ctx, turn);
}

static int ag_op_assistente_enviar(Ag_Ctx *ctx)
{
    Str8 origin = ag_has(ctx, "origem") ? ag_arg(ctx, "origem") : S8("terminal");
    i64 turn = 0;
    Str8 error = {};
    if (!db_assistant_send(ctx->db, ctx->arena, origin, ctx->args.positional[0],
                           ag_arg(ctx, "contexto"), ctx->now, &turn, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    return ag_ai_run_turn(ctx, turn);
}

static int ag_op_assistente_nova(Ag_Ctx *ctx)
{
    Str8 error = {};
    if (!db_assistant_new_conversation(ctx->db, ctx->arena, ctx->now, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    return ag_emit_write(ctx, S8("{\"conversa\":\"nova\"}"));
}

static int ag_op_assistente_cancelar(Ag_Ctx *ctx)
{
    i64 open = 0;
    i64 last = 0;
    Str8 error = {};
    if (!db_assistant_peek(ctx->db, ctx->arena, &last, &open, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if (open == 0) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO, S8("nenhum pedido em andamento"), (Str8) {});
    }
    Db_Arg arg = {.kind = DB_CELL_INT, .i = open};
    i64 pid = 0;
    (void) ag_parse_i64(
        ag_scalar(ctx, "SELECT coalesce(pid, 0) FROM assistente_turno WHERE id = ?1", &arg, 1),
        &pid);
    if (!db_assistant_finish(ctx->db, ctx->arena, open, DB_TURN_CANCELADO, (Str8) {}, (Str8) {},
                             ctx->now, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    bool killed = pid > 0 && process_kill_tree(pid);
    return ag_emit_write(ctx, str8_fmt(ctx->arena, "{\"turno\":%lld,\"processo_parado\":%s}",
                                       (long long) open, killed ? "true" : "false"));
}

// ---- O agente ----------------------------------------------------------------------------------

static int ag_op_agente_registrar(Ag_Ctx *ctx)
{
    Db_AgentNew agent = {
        .command = ag_arg(ctx, "comando"),
        .version = ag_arg(ctx, "versao"),
        .models = ag_arg(ctx, "modelos"),
        .efforts = ag_arg(ctx, "esforcos"),
        .model = ag_arg(ctx, "modelo"),
        .effort = ag_arg(ctx, "esforco"),
    };
    if (!db_agent_kind_parse(ag_arg(ctx, "tipo"), &agent.kind)) {
        return ag_emit_error(ctx, AG_USO, S8("agente registrar: --tipo é claude, codex ou gemini"),
                             (Str8) {});
    }
    // Sem --perfil: o restrito quando a CLI o tem neste sistema; senão o completo, com o aviso.
    const char *reason = "";
    bool restricted_ok = db_agent_restricted_available(agent.kind, &reason);
    if (ag_has(ctx, "perfil")) {
        (void) db_agent_profile_parse(ag_arg(ctx, "perfil"), &agent.profile);
    } else {
        agent.profile = restricted_ok ? DB_AGENT_RESTRITO : DB_AGENT_COMPLETO;
    }
    if (!ag_ai_is_file(ctx->arena, agent.command)) {
        return ag_emit_error(
            ctx, AG_DADO_INVALIDO,
            str8_fmt(ctx->arena,
                     "agente registrar: \"%.*s\" não é um arquivo; --comando é o caminho absoluto "
                     "do executável da sua CLI (no Linux, `command -v claude`; fora do PATH, "
                     "`readlink -f /proc/$PPID/exe`)",
                     (int) agent.command.len, agent.command.data),
            (Str8) {});
    }
    Str8 error = {};
    if (!db_agent_register(ctx->db, ctx->arena, &agent, ctx->now, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Str8 warning = {};
    Str8 brain = ag_ai_brain(ctx, &warning);
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"tipo\":");
    ag_buf_json_string(&b, db_agent_kind_name(agent.kind));
    ag_buf_cstr(&b, ",\"nome\":");
    ag_buf_json_string(&b, db_agent_kind_label(agent.kind));
    ag_buf_cstr(&b, ",\"comando\":");
    ag_buf_json_string(&b, agent.command);
    ag_buf_cstr(&b, ",\"perfil\":");
    ag_buf_json_string(&b, db_agent_profile_name(agent.profile));
    ag_buf_cstr(&b, ",\"brain\":");
    ag_buf_json_string(&b, brain);
    if (agent.profile == DB_AGENT_COMPLETO) {
        Str8 full = str8_fmt(ctx->arena,
                             "perfil completo: a CLI roda comandos no computador sem pedir%s%s%s",
                             restricted_ok ? "" : " (o restrito não existe para ela aqui: ",
                             restricted_ok ? "" : reason, restricted_ok ? "" : ")");
        warning = warning.len > 0 ? str8_fmt(ctx->arena, "%.*s; %.*s", (int) warning.len,
                                             warning.data, (int) full.len, full.data)
                                  : full;
    }
    ag_buf_cstr(&b, ",\"aviso\":");
    if (warning.len > 0) {
        ag_buf_json_string(&b, warning);
    } else {
        ag_buf_cstr(&b, "null");
    }
    ag_buf_cstr(&b, ",\"proximo\":\"teste a conexão: agente testar (o app mostra o agente em "
                    "Configurações e abre o chat)\"}");
    return ag_emit_write(ctx, ag_buf_done(&b));
}

static int ag_op_agente(Ag_Ctx *ctx)
{
    Db_Agent agent = {};
    Str8 error = {};
    if (!db_agent_load(ctx->db, ctx->arena, &agent, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if (!agent.present) {
        Str8 none = S8("null");
        return ag_emit_read(ctx, &none, 1, false, -1, (Str8) {});
    }
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"tipo\":");
    ag_buf_json_string(&b, db_agent_kind_name(agent.kind));
    ag_buf_cstr(&b, ",\"nome\":");
    ag_buf_json_string(&b, db_agent_kind_label(agent.kind));
    ag_buf_cstr(&b, ",\"comando\":");
    ag_buf_json_string(&b, agent.command);
    ag_buf_cstr(&b, ",\"versao\":");
    ag_buf_json_string(&b, agent.version);
    const char *reason = "";
    bool restricted_ok = db_agent_restricted_available(agent.kind, &reason);
    ag_buf_cstr(&b, ",\"perfil\":");
    ag_buf_json_string(&b, db_agent_profile_name(agent.profile));
    ag_buf_cstr(&b, restricted_ok ? ",\"restrito\":{\"disponivel\":true,\"motivo\":null}"
                                  : ",\"restrito\":{\"disponivel\":false,\"motivo\":");
    if (!restricted_ok) {
        ag_buf_json_string(&b, str8_cstr(reason));
        ag_buf_cstr(&b, "}");
    }
    const Str8 *lists[2] = {agent.models, agent.efforts};
    u32 counts[2] = {agent.model_count, agent.effort_count};
    const char *keys[2] = {",\"modelos\":[", ",\"esforcos\":["};
    for (u32 l = 0; l < 2; l++) {
        ag_buf_cstr(&b, keys[l]);
        for (u32 i = 0; i < counts[l]; i++) {
            if (i > 0) {
                ag_buf_cstr(&b, ",");
            }
            ag_buf_json_string(&b, lists[l][i]);
        }
        ag_buf_cstr(&b, "]");
    }
    ag_buf_cstr(&b, ",\"modelo\":");
    ag_buf_json_string(&b, agent.model);
    ag_buf_cstr(&b, ",\"esforco\":");
    ag_buf_json_string(&b, agent.effort);
    ag_buf_cstr(&b, ",\"registrado_em\":");
    ag_buf_json_string(&b, agent.registered_at);
    ag_buf_cstr(&b, ",\"teste\":");
    if (agent.tested_at.len > 0) {
        ag_buf_cstr(&b, agent.test_ok ? "{\"ok\":true,\"em\":" : "{\"ok\":false,\"em\":");
        ag_buf_json_string(&b, agent.tested_at);
        ag_buf_cstr(&b, ",\"mensagem\":");
        ag_buf_json_string(&b, agent.test_message);
        ag_buf_cstr(&b, "}");
    } else {
        ag_buf_cstr(&b, "null");
    }
    ag_buf_cstr(&b, ",\"uso\":{\"em\":");
    ag_buf_json_string(&b, agent.usage_at);
    ag_buf_cstr(&b, ",\"nota\":");
    ag_buf_json_string(&b, agent.usage_note);
    ag_buf_cstr(&b, ",\"janelas\":[");
    for (u32 i = 0; i < agent.window_count; i++) {
        const Db_AgentWindow *w = &agent.windows[i];
        ag_buf_cstr(&b, i > 0 ? ",{\"nome\":" : "{\"nome\":");
        ag_buf_json_string(&b, w->name);
        ag_buf_str(&b, str8_fmt(ctx->arena, ",\"usado\":%.1f,\"minutos\":%d,\"volta_em\":",
                                (double) w->used, w->minutes));
        ag_buf_json_string(&b, w->resets_at);
        ag_buf_cstr(&b, "}");
    }
    ag_buf_cstr(&b, "]}}");
    Str8 record = ag_buf_done(&b);
    return ag_emit_read(ctx, &record, 1, false, -1, (Str8) {});
}

static int ag_op_agente_padrao(Ag_Ctx *ctx)
{
    Db_Agent agent = {};
    Str8 error = {};
    if (!db_agent_load(ctx->db, ctx->arena, &agent, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Str8 model = ag_has(ctx, "modelo") ? ag_arg(ctx, "modelo") : agent.model;
    Str8 effort = ag_has(ctx, "esforco") ? ag_arg(ctx, "esforco") : agent.effort;
    if (!db_agent_set_defaults(ctx->db, ctx->arena, nullptr, model, effort, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"modelo\":");
    ag_buf_json_string(&b, model);
    ag_buf_cstr(&b, ",\"esforco\":");
    ag_buf_json_string(&b, effort);
    ag_buf_cstr(&b, "}");
    return ag_emit_write(ctx, ag_buf_done(&b));
}

static int ag_op_agente_perfil(Ag_Ctx *ctx)
{
    Db_AgentProfile profile = DB_AGENT_RESTRITO;
    (void) db_agent_profile_parse(ag_arg(ctx, "perfil"), &profile); // o enum já foi conferido
    Str8 error = {};
    if (!db_agent_set_profile(ctx->db, ctx->arena, nullptr, profile, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"perfil\":");
    ag_buf_json_string(&b, db_agent_profile_name(profile));
    ag_buf_cstr(&b, "}");
    return ag_emit_write(ctx, ag_buf_done(&b));
}

static int ag_op_agente_remover(Ag_Ctx *ctx)
{
    Str8 error = {};
    if (!db_agent_unregister(ctx->db, ctx->arena, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    return ag_emit_write(ctx, S8("{\"agente\":null}"));
}

// O mês ("Nov") em número; 0 se não é um.
static i32 ag_ai_month(Str8 name)
{
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    for (u32 i = 0; i < ARRAY_COUNT(months); i++) {
        if (str8_starts_with(name, str8_cstr(months[i]))) {
            return (i32) i + 1;
        }
    }
    return 0;
}

// "resets Nov 24, 7am" (ou "7:30pm") em "AAAA-MM-DD HH:MM:00", no ano de `now` (ou no seguinte, se
// o mês já passou); vazio se não dá.
static Str8 ag_ai_reset_text(Arena *arena, Str8 text, Str8 now)
{
    u64 at = str8_find(text, S8("resets "), 0);
    if (at >= text.len || now.len < 10) {
        return (Str8) {};
    }
    Str8 rest = str8_skip(text, at + 7u);
    i32 month = ag_ai_month(rest);
    u64 i = 3;
    while (i < rest.len && rest.data[i] == ' ') {
        i++;
    }
    i32 day = 0;
    while (i < rest.len && rest.data[i] >= '0' && rest.data[i] <= '9') {
        day = day * 10 + (rest.data[i++] - '0');
    }
    while (i < rest.len && (rest.data[i] == ',' || rest.data[i] == ' ')) {
        i++;
    }
    i32 hour = -1;
    i32 minute = 0;
    if (i < rest.len && rest.data[i] >= '0' && rest.data[i] <= '9') {
        hour = 0;
        while (i < rest.len && rest.data[i] >= '0' && rest.data[i] <= '9') {
            hour = hour * 10 + (rest.data[i++] - '0');
        }
        if (i < rest.len && rest.data[i] == ':') {
            i++;
            while (i < rest.len && rest.data[i] >= '0' && rest.data[i] <= '9') {
                minute = minute * 10 + (rest.data[i++] - '0');
            }
        }
        bool pm = i + 1u < rest.len && (rest.data[i] == 'p' || rest.data[i] == 'P');
        bool am = i + 1u < rest.len && (rest.data[i] == 'a' || rest.data[i] == 'A');
        hour = pm && hour < 12 ? hour + 12 : (am && hour == 12 ? 0 : hour);
    }
    if (month == 0 || day < 1 || day > 31 || hour < 0 || hour > 23 || minute > 59) {
        return (Str8) {};
    }
    // `now` é "AAAA-MM-DD HH:MM:SS" (o relógio da ferramenta).
    i64 year64 = 0;
    i64 month64 = 0;
    if (!str8_to_i64(str8_prefix(now, 4), &year64) ||
        !str8_to_i64(str8_substr(now, 5, 7), &month64)) {
        return (Str8) {};
    }
    i32 year = (i32) year64;
    i32 now_month = (i32) month64;
    if (month < now_month) {
        year++; // "resets Jan 2" visto em dezembro
    }
    return str8_fmt(arena, "%04d-%02d-%02d %02d:%02d:00", year, month, day, hour, minute);
}

// O texto do /usage do Claude em janelas ("Current session: 23% used · resets Nov 24, 7am").
static void ag_ai_claude_usage_text(Ag_AiRun *r, Str8 text)
{
    Arena *arena = r->ctx->arena;
    u64 start = 0;
    for (u64 i = 0; i <= text.len; i++) {
        if (i < text.len && text.data[i] != '\n') {
            continue;
        }
        Str8 line = str8_trim(str8_substr(text, start, i));
        start = i + 1u;
        if (!str8_starts_with(line, S8("Current "))) {
            continue;
        }
        u64 colon = str8_find(line, S8(":"), 0);
        u64 percent = str8_find(line, S8("% used"), 0);
        if (colon >= line.len || percent >= line.len) {
            continue;
        }
        Str8 label = str8_substr(line, 8, colon);
        u64 p = percent;
        while (p > 0 &&
               ((line.data[p - 1] >= '0' && line.data[p - 1] <= '9') || line.data[p - 1] == '.')) {
            p--;
        }
        Str8 used = str8_substr(line, p, percent);
        const char *name = nullptr;
        i32 minutes = 0;
        if (str8_equal(label, S8("session"))) {
            name = "Janela de 5 horas";
            minutes = 300;
        } else if (str8_equal(label, S8("week (all models)"))) {
            name = "Semanal";
            minutes = 10080;
        } else if (str8_starts_with(label, S8("week ("))) {
            Str8 model = str8_substr(label, 6, label.len - 1u);
            name =
                str8_to_cstr(arena, str8_fmt(arena, "Semanal (%.*s)", (int) model.len, model.data));
            minutes = 10080;
        }
        if (name != nullptr) {
            ag_ai_window(r, name, minutes, used, true, ag_ai_reset_text(arena, line, r->ctx->now));
        }
    }
}

// Testa a CLI de verdade sem gastar: o Claude responde o /usage (sem turno do modelo, com o uso
// das janelas); o Codex e o Gemini mostram a versão, e o uso do Codex vem do arquivo da sessão mais
// nova dele. Grava o teste e o uso.
static int ag_op_agente_testar(Ag_Ctx *ctx)
{
    Db_Agent agent = {};
    Str8 error = {};
    if (!db_agent_load(ctx->db, ctx->arena, &agent, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if (!agent.present) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                             S8("nenhum agente de IA registrado (agente registrar)"), (Str8) {});
    }
    Ag_AiRun r = {.ctx = ctx};
    r.run.kind = agent.kind;
    Str8 command = ag_ai_command(ctx->arena, agent.command);
    bool ok = command.len > 0;
    Str8 message = ok ? (Str8) {}
                      : str8_fmt(ctx->arena, "o executável %.*s não existe mais",
                                 (int) agent.command.len, agent.command.data);
    Str8 note = {};
    Str8 warning = {};
    Str8 brain = ag_ai_brain(ctx, &warning);
    if (ok) {
        Str8 argv[12];
        u32 argc = 0;
        argv[argc++] = command;
        if (agent.kind == DB_AGENT_CLAUDE) {
            argv[argc++] = S8("-p");
            argv[argc++] = S8("/usage");
            argv[argc++] = S8("--output-format");
            argv[argc++] = S8("stream-json");
            argv[argc++] = S8("--verbose");
            argv[argc++] = S8("--setting-sources");
            argv[argc++] = S8("project,local");
        } else {
            argv[argc++] = S8("--version");
        }
        Process *process = process_start(
            ctx->arena, &(ProcessOptions) {.argv = argv, .argc = argc, .cwd = brain}, &error);
        ok = process != nullptr;
        message = error;
        Str8List out = {};
        u8 *buffer = PUSH_ARRAY_NO_ZERO(ctx->arena, u8, KB(64));
        // Com prazo e teto: uma CLI que trava, ou que escreve sem parar, não prende o teste (ela
        // morre, com os filhos).
        u64 deadline = process_clock_us() + AG_AI_TEST_US;
        u64 total = 0;
        Str8 stuck = {};
        while (ok) {
            u64 now = process_clock_us();
            if (now >= deadline || total >= AG_AI_TEST_MAX) {
                stuck = now >= deadline ? S8("a CLI não respondeu ao teste em 90 s")
                                        : S8("a CLI escreveu mais de 4 MB no teste sem terminar");
                (void) process_kill_tree(process_pid(process));
                break;
            }
            i32 wait = (i32) MIN((deadline - now) / 1000u + 1u, 1000u);
            i64 got = process_read_timeout(process, buffer, KB(64), wait);
            if (got == PROCESS_READ_TIMEOUT) {
                continue;
            }
            if (got <= 0) {
                break;
            }
            total += (u64) got;
            str8_list_push(ctx->arena, &out, str8_copy(ctx->arena, str8(buffer, (u64) got)));
        }
        i32 code = -1;
        if (ok) {
            (void) process_wait(process, &code);
            process_close(process);
        }
        Str8 all = str8_utf8_repair(ctx->arena, str8_list_join(ctx->arena, &out, (Str8) {}));
        if (stuck.len > 0) {
            ok = false;
            message = stuck;
        } else if (ok && agent.kind == DB_AGENT_CLAUDE) {
            u64 start = 0;
            for (u64 i = 0; i <= all.len; i++) {
                if (i == all.len || all.data[i] == '\n') {
                    ag_ai_line_any(&r, str8_substr(all, start, i));
                    start = i + 1u;
                }
            }
            ag_ai_claude_usage_text(&r, r.final_text);
            ok = !r.failed && code == 0;
            message = ok ? S8("Conectado: a CLI respondeu.") : (r.reason.len > 0 ? r.reason : all);
        } else if (ok) {
            // Só a versão: o Codex e o Gemini não têm como conferir a conta sem gastar um turno, e
            // a mensagem o diz (antes ela era só a versão, e uma conta recusada passava por ok).
            ok = code == 0;
            Str8 version = ag_ai_line(ctx->arena, all, 200);
            message = ok ? str8_fmt(ctx->arena,
                                    "A CLI respondeu (%.*s). A conta dela só é conferida no "
                                    "primeiro pedido do chat.",
                                    (int) version.len, version.data)
                         : version;
            if (agent.kind == DB_AGENT_CODEX) {
                TempArena tmp = scratch_begin(&ctx->arena, 1);
                ag_ai_codex_rollout_usage(&r, tmp.arena, ag_ai_codex_rollout(tmp.arena, (Str8) {}));
                for (u32 i = 0; i < r.window_count; i++) {
                    r.windows[i].resets_at = str8_copy(ctx->arena, r.windows[i].resets_at);
                }
                scratch_end(tmp);
                note = r.window_count == 0 ? S8("o Codex ainda não registrou o uso numa sessão")
                                           : (Str8) {};
            } else {
                note = S8("o Gemini CLI não informa janelas de uso");
            }
        }
    }
    message = ag_ai_line(ctx->arena, message.len > 0 ? message : S8("sem resposta da CLI"), 1500);
    // O resultado é do registro testado: outro que se registrou durante o teste não o herda (a
    // recusa sai como erro, e o app espera o teste do novo).
    Db_AgentSeen seen = {.kind = agent.kind, .registered_at = agent.registered_at};
    if (!db_agent_set_test(ctx->db, ctx->arena, &seen, ok, message, ctx->now, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if ((r.window_count > 0 || note.len > 0) &&
        !db_agent_set_usage(ctx->db, ctx->arena, &seen, r.windows, r.window_count, note, ctx->now,
                            &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, ok ? "{\"ok\":true,\"mensagem\":" : "{\"ok\":false,\"mensagem\":");
    ag_buf_json_string(&b, message);
    ag_buf_str(&b, str8_fmt(ctx->arena, ",\"janelas\":%u}", r.window_count));
    return ag_emit_write(ctx, ag_buf_done(&b));
}

static int ag_op_brain_preparar(Ag_Ctx *ctx)
{
    Str8 warning = {};
    Str8 brain = ag_ai_brain(ctx, &warning);
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"brain\":");
    ag_buf_json_string(&b, brain);
    ag_buf_cstr(&b, ",\"aviso\":");
    if (warning.len > 0) {
        ag_buf_json_string(&b, warning);
    } else {
        ag_buf_cstr(&b, "null");
    }
    ag_buf_cstr(&b, "}");
    return ag_emit_write(ctx, ag_buf_done(&b));
}

static int ag_op_assistente_historico(Ag_Ctx *ctx)
{
    i64 turns = 10;
    if (ag_has(ctx, "turnos") &&
        (!ag_parse_i64(ag_arg(ctx, "turnos"), &turns) || turns < 1 || turns > 200)) {
        return ag_emit_error(ctx, AG_USO, S8("assistente historico: --turnos vai de 1 a 200"),
                             (Str8) {});
    }
    Db_AssistantView view = {};
    Str8 error = {};
    if (!db_assistant_load(ctx->db, ctx->arena, (u32) turns, &view, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"conversa\":");
    ag_buf_i64(&b, view.conversation);
    ag_buf_cstr(&b, ",\"tipo\":");
    if (view.conversation != 0) {
        ag_buf_json_string(&b, db_agent_kind_name(view.kind));
    } else {
        ag_buf_cstr(&b, "null");
    }
    ag_buf_str(&b,
               str8_fmt(ctx->arena, ",\"turnos_na_conversa\":%u,\"turnos\":[", view.turn_total));
    for (u32 t = 0; t < view.turn_count; t++) {
        const Db_AssistantTurn *turn = &view.turns[t];
        ag_buf_cstr(&b, t > 0 ? ",{\"id\":" : "{\"id\":");
        ag_buf_i64(&b, turn->id);
        ag_buf_cstr(&b, ",\"origem\":");
        ag_buf_json_string(&b, turn->origin);
        ag_buf_cstr(&b, ",\"pedido\":");
        ag_buf_json_string(&b, turn->request);
        ag_buf_cstr(&b, ",\"estado\":");
        ag_buf_json_string(&b, db_turn_state_name(turn->state));
        ag_buf_cstr(&b, ",\"resposta\":");
        ag_buf_json_string(&b, turn->answer);
        ag_buf_cstr(&b, ",\"erro\":");
        ag_buf_json_string(&b, turn->error);
        ag_buf_cstr(&b, ",\"criado_em\":");
        ag_buf_json_string(&b, turn->created_at);
        ag_buf_cstr(&b, ",\"terminado_em\":");
        ag_buf_json_string(&b, turn->finished_at);
        ag_buf_cstr(&b, ",\"eventos\":[");
        for (u32 e = 0; e < turn->event_count; e++) {
            const Db_AssistantEvent *event = &view.events[turn->first_event + e];
            ag_buf_cstr(&b, e > 0 ? ",{\"tipo\":" : "{\"tipo\":");
            ag_buf_json_string(&b, db_event_kind_name(event->kind));
            ag_buf_cstr(&b, ",\"texto\":");
            ag_buf_json_string(&b, event->text);
            ag_buf_cstr(&b, "}");
        }
        ag_buf_cstr(&b, "]}");
    }
    ag_buf_cstr(&b, "]}");
    Str8 record = ag_buf_done(&b);
    return ag_emit_read(ctx, &record, 1, false, -1, (Str8) {});
}
