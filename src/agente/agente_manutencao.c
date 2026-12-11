// agente_manutencao.c — a descoberta (operacoes, ajuda, esquema) e a manutenção (verificar, copia).
// A descoberta é gerada da tabela de operações (agente_ops.c): o JSON Schema de cada operação, a
// ajuda e a lista saem dos mesmos parâmetros que a validação dos argumentos usa.

static const char *ag_kind_type(Ag_Kind kind)
{
    switch (kind) {
    case AG_P_INT:
        return "integer";
    case AG_P_FLAG:
        return "boolean";
    case AG_P_STR:
    case AG_P_DATE:
    case AG_P_ENUM:
    case AG_P_SIMNAO:
        return "string";
    }
    return "string";
}

static const char *ag_class_name(Ag_Class class)
{
    return class == AG_LEITURA ? "leitura" : class == AG_ESCRITA ? "escrita" : "destrutiva";
}

// Uma propriedade de JSON Schema: "nome": {...}.
static void ag_schema_property(Ag_Buf *b, const char *name, const char *type, const char *values,
                               const char *desc, const char *format)
{
    ag_buf_json_string(b, str8_cstr(name));
    ag_buf_str(b, str8_fmt(b->arena, ":{\"type\":\"%s\"", type));
    if (format != nullptr) {
        ag_buf_str(b, str8_fmt(b->arena, ",\"format\":\"%s\"", format));
    }
    if (values != nullptr) {
        ag_buf_cstr(b, ",\"enum\":[");
        Str8 rest = str8_cstr(values);
        bool first = true;
        while (rest.len > 0) {
            u64 bar = ag_find(rest, S8("|"));
            Str8 one = bar == UINT64_MAX ? rest : str8_prefix(rest, bar);
            ag_buf_cstr(b, first ? "" : ",");
            ag_buf_json_string(b, one);
            first = false;
            rest = bar == UINT64_MAX ? (Str8) {} : str8_skip(rest, bar + 1);
        }
        ag_buf_cstr(b, "]");
    }
    ag_buf_cstr(b, ",\"description\":");
    ag_buf_json_string(b, str8_cstr(desc));
    ag_buf_cstr(b, "}");
}

// O JSON Schema dos argumentos de uma operação (também o inputSchema das ferramentas do MCP): os
// parâmetros próprios, as opções globais de quem pagina, e "argumentos" com os posicionais.
static void ag_op_schema(Ag_Buf *b, const Ag_Op *op)
{
    ag_buf_cstr(b, "{\"type\":\"object\",\"properties\":{");
    bool first = true;
    for (u32 i = 0; i < op->param_count; i++) {
        const Ag_Param *p = &op->params[i];
        ag_buf_cstr(b, first ? "" : ",");
        first = false;
        ag_schema_property(b, p->name, ag_kind_type(p->kind),
                           p->kind == AG_P_ENUM     ? p->values
                           : p->kind == AG_P_SIMNAO ? "sim|nao"
                                                    : nullptr,
                           p->desc, p->kind == AG_P_DATE ? "date" : nullptr);
    }
    if (op->positional != nullptr) {
        ag_buf_cstr(b, first ? "" : ",");
        first = false;
        ag_buf_cstr(
            b,
            "\"argumentos\":{\"type\":\"array\",\"items\":{\"type\":\"string\"},\"description\":");
        ag_buf_json_string(b, str8_fmt(b->arena, "argumentos posicionais: %s", op->positional));
        ag_buf_str(b, str8_fmt(b->arena, ",\"minItems\":%u,\"maxItems\":%u}", op->positional_min,
                               op->positional_max));
    }
    if (op->list != nullptr || op->detail != nullptr || op->run == ag_op_edital) {
        ag_buf_cstr(b, first ? "" : ",");
        if (op->list != nullptr || op->run == ag_op_edital) {
            ag_schema_property(b, "limite", "integer", nullptr,
                               "tamanho da página (1 a 1000; padrão 50)", nullptr);
            ag_buf_cstr(b, ",");
            ag_schema_property(b, "depois", "string", nullptr,
                               "o cursor \"proximo\" da página anterior", nullptr);
            ag_buf_cstr(b, ",");
            ag_schema_property(b, "campos", "string", nullptr,
                               "resumo, completo ou nomes separados por vírgula", nullptr);
            ag_buf_cstr(b, ",");
        }
        ag_schema_property(b, "edital", "string", nullptr,
                           "ler outro edital sem trocar o ativo (a chave do cargo)", nullptr);
    }
    ag_buf_cstr(b, "},\"required\":[");
    bool req = true;
    for (u32 i = 0; i < op->param_count; i++) {
        if (op->params[i].required) {
            ag_buf_cstr(b, req ? "" : ",");
            ag_buf_json_string(b, str8_cstr(op->params[i].name));
            req = false;
        }
    }
    if (op->positional_min > 0) {
        ag_buf_cstr(b, req ? "" : ",");
        ag_buf_cstr(b, "\"argumentos\"");
    }
    ag_buf_cstr(b, "]}");
}

static void ag_op_object(Ag_Buf *b, const Ag_Op *op)
{
    ag_buf_cstr(b, "{\"nome\":");
    ag_buf_json_string(b, str8_cstr(op->name));
    ag_buf_cstr(b, ",\"classe\":");
    ag_buf_json_string(b, str8_cstr(ag_class_name(op->class)));
    ag_buf_cstr(b, ",\"resumo\":");
    ag_buf_json_string(b, str8_cstr(op->summary));
    ag_buf_cstr(b, ",\"parametros\":");
    ag_op_schema(b, op);
    ag_buf_cstr(b, ",\"exemplo\":");
    ag_buf_json_string(b, str8_cstr(op->example));
    ag_buf_cstr(b, "}");
}

static int ag_op_operacoes(Ag_Ctx *ctx)
{
    u32 count = 0;
    const Ag_Op *ops = ag_ops(&count);
    Ag_Buf *b = &(Ag_Buf) {.arena = ctx->arena};
    ag_buf_cstr(b, "[");
    for (u32 i = 0; i < count; i++) {
        ag_buf_cstr(b, i > 0 ? "," : "");
        ag_op_object(b, &ops[i]);
    }
    ag_buf_cstr(b, "]");
    Str8 record = ag_buf_done(b);
    return ag_emit_read(ctx, &record, 1, false, (i64) count, (Str8) {});
}

static const char AG_GLOBAL_OPTIONS[] =
    "[{\"opcao\":\"--banco CAMINHO\",\"significado\":\"o arquivo do banco (padrão: o do dono, na "
    "pasta de dados do usuário; nos testes, sempre um temporário)\"},"
    "{\"opcao\":\"--edital CARGO\",\"significado\":\"ler (e escrever em) outro edital sem trocar o "
    "ativo\"},"
    "{\"opcao\":\"--limite N\",\"significado\":\"tamanho da página das listas (padrão 50, máximo "
    "1000)\"},"
    "{\"opcao\":\"--depois CURSOR\",\"significado\":\"a página seguinte: o \\\"proximo\\\" da "
    "resposta anterior, com os mesmos filtros\"},"
    "{\"opcao\":\"--campos LISTA\",\"significado\":\"resumo (padrão), completo ou nomes de campos "
    "separados por vírgula\"},"
    "{\"opcao\":\"--formato json|jsonl\",\"significado\":\"jsonl: um registro por linha e, na "
    "última, o envelope sem dados\"},"
    "{\"opcao\":\"--revisao N\",\"significado\":\"escrita condicional: conflito (saída 4) se o "
    "banco mudou depois da revisão N\"}]";

static const char AG_EXIT_CODES[] =
    "{\"0\":\"ok\",\"1\":\"dado_invalido: o dado, o arquivo ou uma regra do programa recusou "
    "(repetir igual não resolve)\","
    "\"2\":\"uso: opção, valor ou argumento errado\",\"3\":\"ocupado: outro processo segurava a "
    "trava de escrita por mais de 10 s (repita)\","
    "\"4\":\"conflito: o banco mudou depois da --revisao informada\",\"5\":\"nao_encontrado\","
    "\"6\":\"banco: falha do banco ou do arquivo\"}";

static int ag_op_ajuda(Ag_Ctx *ctx)
{
    Ag_Buf *b = &(Ag_Buf) {.arena = ctx->arena};
    if (ctx->args.positional_count == 0) {
        u32 count = 0;
        const Ag_Op *ops = ag_ops(&count);
        ag_buf_cstr(b, "{\"uso\":\"uso: mentoria-agente <operacao> [subcomando] [--opcao valor]... "
                       "[argumentos]\","
                       "\"primeira_sessao\":[\"mentoria-agente estado\",\"mentoria-agente resumo\","
                       "\"mentoria-agente topicos --ordenar acerto --limite 10\",\"mentoria-agente "
                       "ajuda <operacao>\"],"
                       "\"saida\":\"sempre JSON no stdout: {ok, operacao, edital, revisao, total, "
                       "proximo, dados} numa leitura, "
                       "{ok, operacao, revisao, resultado} numa escrita, {ok:false, erro:{codigo, "
                       "mensagem, falhas}} num erro\","
                       "\"opcoes_globais\":");
        ag_buf_cstr(b, AG_GLOBAL_OPTIONS);
        ag_buf_cstr(b, ",\"codigos_de_saida\":");
        ag_buf_cstr(b, AG_EXIT_CODES);
        ag_buf_cstr(b, ",\"operacoes\":[");
        for (u32 i = 0; i < count; i++) {
            ag_buf_cstr(b, i > 0 ? "," : "");
            ag_buf_json_string(b, str8_cstr(ops[i].name));
        }
        ag_buf_cstr(b, "]}");
    } else {
        Str8 name = ctx->args.positional[0];
        if (ctx->args.positional_count == 2) {
            name = str8_fmt(ctx->arena, "%.*s %.*s", (int) name.len, (const char *) name.data,
                            (int) ctx->args.positional[1].len,
                            (const char *) ctx->args.positional[1].data);
        }
        const Ag_Op *op = ag_find_op(name);
        if (op == nullptr) {
            return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                                 str8_fmt(ctx->arena,
                                          "não há a operação \"%.*s\" (veja: operacoes)",
                                          (int) name.len, (const char *) name.data),
                                 (Str8) {});
        }
        ag_buf_cstr(b, "{\"nome\":");
        ag_buf_json_string(b, str8_cstr(op->name));
        ag_buf_cstr(b, ",\"classe\":");
        ag_buf_json_string(b, str8_cstr(ag_class_name(op->class)));
        ag_buf_cstr(b, ",\"resumo\":");
        ag_buf_json_string(b, str8_cstr(op->summary));
        ag_buf_cstr(b, ",\"uso\":");
        ag_buf_json_string(b, str8_fmt(ctx->arena, "mentoria-agente %s%s%s", op->name,
                                       op->positional != nullptr ? " " : "",
                                       op->positional != nullptr ? op->positional : ""));
        ag_buf_cstr(b, ",\"parametros\":[");
        for (u32 i = 0; i < op->param_count; i++) {
            const Ag_Param *p = &op->params[i];
            ag_buf_cstr(b, i > 0 ? ",{\"nome\":" : "{\"nome\":");
            ag_buf_json_string(b, str8_cstr(p->name));
            ag_buf_str(b, str8_fmt(ctx->arena, ",\"tipo\":\"%s\",\"obrigatorio\":%s",
                                   p->kind == AG_P_INT      ? "inteiro"
                                   : p->kind == AG_P_DATE   ? "data AAAA-MM-DD"
                                   : p->kind == AG_P_ENUM   ? "um de"
                                   : p->kind == AG_P_SIMNAO ? "sim|nao"
                                   : p->kind == AG_P_FLAG   ? "opção sem valor"
                                                            : "texto",
                                   p->required ? "true" : "false"));
            if (p->values != nullptr) {
                ag_buf_cstr(b, ",\"valores\":");
                ag_buf_json_string(b, str8_cstr(p->values));
            }
            ag_buf_cstr(b, ",\"descricao\":");
            ag_buf_json_string(b, str8_cstr(p->desc));
            ag_buf_cstr(b, "}");
        }
        ag_buf_cstr(b, "],\"exemplo\":");
        ag_buf_json_string(b, str8_cstr(op->example));
        ag_buf_cstr(b, ",\"opcoes_globais\":");
        ag_buf_cstr(b, AG_GLOBAL_OPTIONS);
        ag_buf_cstr(b, ",\"esquema\":");
        ag_op_schema(b, op);
        ag_buf_cstr(b, "}");
    }
    Str8 record = ag_buf_done(b);
    return ag_emit_read(ctx, &record, 1, false, -1, (Str8) {});
}

// ---- esquema ------------------------------------------------------------------------------------

static const char AG_SCHEMA_TEXT[] =
    "{\"modelo\":\"O MentorIA guarda o estudo de UM edital por vez em foco (o cargo ativo); os "
    "outros ficam no banco, separados. "
    "Tudo pertence a um cargo. Todo registro tem uma chave estável (a mesma dos arquivos de "
    "importação).\","
    "\"entidades\":{"
    "\"cargo\":\"edital + cargo, chave 'edital/cargo' (ex.: "
    "concordia-2026/analista-gestao-administrativa)\","
    "\"item\":\"árvore do edital: matéria (nível 1) > assunto > tópico (folha, marcável); chave "
    "'<cargo>/<materia>/<assunto>/<topico>'\","
    "\"material\":\"vídeo, PDF, livro, site ligado a um item; estudado_em marca o estudo\","
    "\"nota\":\"texto em markdown ligado a itens, com versões; o dono as lê, revisa e favorita\","
    "\"questao\":\"múltipla escolha ou certo/errado ligada a itens; tentativas imutáveis; estado "
    "candidata|validada|suspensa|anulada\","
    "\"discursiva\":\"questão aberta ligada a itens: curta (o app confere pelas respostas "
    "aceitas e o dono marca certa ou errada; o agente não a corrige), discursiva, redação ou peça "
    "(a folha com linhas, o padrão e a grade de critérios); "
    "estado candidata|validada|suspensa|anulada\","
    "\"resposta\":\"o texto que o dono escreveu numa discursiva (imutável, com as linhas da "
    "folha); espera a correção do agente (pendente), salvo a curta, conferida na hora\","
    "\"correcao\":\"a correção do agente a uma resposta: veredito, nota, critérios, "
    "apontamentos ancorados em trechos do texto e o documento livre em markdown\","
    "\"bateria\":\"um conjunto de questões ligado a um bloco do cronograma\","
    "\"simulado\":\"prova cronometrada; cada entrega (sessão) tem nota\","
    "\"cronograma\":\"dias com blocos (teoria, questões, revisão, discursiva...), com tópicos, "
    "materiais, baterias, discursivas e objetivos\","
    "\"observacao\":\"o relatório do agente na aba Evolução (e a etapa da preparação)\","
    "\"pedido\":\"a fila do agente: o dono envia o PDF de um edital e o agente o analisa\","
    "\"mudanca\":\"o diário: id crescente, instante, ator, cargo, dominio, chave, acao, detalhe "
    "(só inclusão)\"},"
    "\"chaves\":\"minúsculas, dígitos e hífen; as de item levam '/' entre os níveis; a chave de um "
    "bloco é única no dia; um objetivo é data/bloco/tarefa\","
    "\"glossario\":{"
    "\"questoes_feitas\":\"questões distintas respondidas\",\"respostas\":\"tentativas (a mesma "
    "questão pode ter várias)\","
    "\"acerto\":\"a primeira tentativa de cada questão (D9); por tópico, qualquer questão ligada a "
    "ele; por matéria e no edital, questões distintas\","
    "\"acerto_ultima\":\"o acerto contando só a tentativa mais recente de cada questão\","
    "\"voltas\":\"estudos completos do tópico; não são revisões\","
    "\"estudado_em\":\"quando ficou estudado: bloco de estudo concluído (pelo_plano) ou topico "
    "marcar\",\"partes\":\"o "
    "tópico estudado em partes: as feitas e o total\",\"revisoes\":\"revisões do "
    "tópico registradas nos blocos do plano\","
    "\"previsto\":\"o que o plano pede\",\"feito\":\"o que o dono concluiu\",\"meta\":\"quantidade "
    "do objetivo (ex.: 20 questões)\","
    "\"nota\":\"a nota de um simulado, em centésimos (nota_centesimos); nas discursivas, nota "
    "e nota_max em decimais, como no arquivo de correções\",\"revisao\":\"o último id "
    "do diário no retrato lido\"},"
    "\"indicadores\":{"
    "\"acerto\":\"primeira tentativa de cada questão; amostra_suficiente quando há 8 ou mais "
    "questões\","
    "\"resultado_da_bateria\":\"a primeira tentativa feita na bateria\","
    "\"tempo_de_estudo\":\"sem cronômetro: a duração dos materiais estudados, as respostas de "
    "treino e os simulados entregues\","
    "\"dia_de_estudo\":\"vira à meia-noite, ou na hora da configuração dia_vira_as (com "
    "04:00, a madrugada conta para o dia anterior); hoje = o dia de estudo\","
    "\"meta_do_simulado\":\"9,50 (950 centésimos) por padrão, com a nota mínima do edital ao "
    "lado\","
    "\"etapa\":\"só a declarada pelo agente nas observações; sem declaração, não declarada\"},"
    "\"estados\":{\"estudo\":\"nao_estudado|em_progresso|estudado|revisado\",\"bateria\":"
    "\"pendente|em_"
    "andamento|concluida\","
    "\"pedido\":\"recebido > em_andamento > concluido|erro (cancelado, pelo dono)\"},"
    "\"onde_o_dono_manda\":\"respostas, notas lidas e revisadas, simulados e pedidos cancelados "
    "são "
    "do dono: o agente lê, não escreve; o estudado dos tópicos vem do bloco de teoria ou leitura "
    "concluído e do agente (topico marcar e desmarcar)\"}";

static int ag_op_esquema(Ag_Ctx *ctx)
{
    if (!ag_has(ctx, "visoes")) {
        Str8 record = str8_cstr(AG_SCHEMA_TEXT);
        return ag_emit_read(ctx, &record, 1, false, -1, (Str8) {});
    }
    return ag_emit_object_query(
        ctx,
        "SELECT json_group_array(json(x.j)) FROM (SELECT json_object('nome', m.name, 'colunas', "
        "json((SELECT json_group_array(json_object('nome', c.name, 'tipo', c.type)) FROM "
        "pragma_table_info(m.name) AS c))) AS j "
        "FROM sqlite_schema AS m WHERE m.type = 'view' AND m.name LIKE 'v\\_%' ESCAPE '\\' ORDER "
        "BY m.name) AS x",
        nullptr, 0);
}

// ---- verificar e copia --------------------------------------------------------------------------

static int ag_op_verificar(Ag_Ctx *ctx)
{
    Str8 error = {};
    if (!db_verify(ctx->db, ctx->arena, &error)) {
        return ag_emit_error(ctx, AG_BANCO, error, (Str8) {});
    }
    if (!db_read_begin(ctx->db, ctx->arena, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    int code = ag_emit_object_query(
        ctx,
        "SELECT json_object('integridade', 'ok', 'chaves_estrangeiras', 'ok', "
        "'notas_sem_topico', (SELECT count(*) FROM v_nota WHERE NOT principal_existe), "
        "'materiais_sem_topico', (SELECT count(*) FROM v_material WHERE NOT geral AND NOT "
        "item_existe), "
        "'questoes_sem_item', (SELECT count(*) FROM v_questao_sem_item))",
        nullptr, 0);
    db_read_end(ctx->db);
    return code;
}

// Copia a árvore `from` para `to` (as pastas criadas; os arquivos comuns copiados de forma atômica;
// o que não é arquivo nem pasta fica de fora). `count` soma os arquivos copiados.
static bool ag_copy_tree(Arena *arena, Str8 from, Str8 to, u32 depth, u32 *count, Str8 *error)
{
    if (depth > 32) {
        *error = str8_fmt(arena, "a pasta \"%.*s\" é funda demais", (int) from.len, from.data);
        return false;
    }
    Str8List names = {};
    if (!file_make_dirs(arena, to, error) || !file_list_dir(arena, from, &names, error)) {
        return false;
    }
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 src = str8_fmt(arena, "%.*s/%.*s", (int) from.len, from.data, (int) n->string.len,
                            n->string.data);
        Str8 dst = str8_fmt(arena, "%.*s/%.*s", (int) to.len, to.data, (int) n->string.len,
                            n->string.data);
        FileInfo info = {};
        if (!file_info(arena, src, &info, error)) {
            return false;
        }
        if (info.kind == FILE_KIND_DIRECTORY) {
            if (!ag_copy_tree(arena, src, dst, depth + 1u, count, error)) {
                return false;
            }
        } else if (info.kind == FILE_KIND_REGULAR) {
            if (!file_copy(arena, src, dst, error)) {
                return false;
            }
            (*count)++;
        }
    }
    return true;
}

static int ag_op_copia(Ag_Ctx *ctx)
{
    if (ctx->now.len < 19 || ctx->db_path.len == 0 || str8_equal(ctx->db_path, S8(":memory:"))) {
        return ag_emit_error(ctx, AG_BANCO,
                             S8("a cópia precisa de um banco em arquivo e do relógio"), (Str8) {});
    }
    Str8 dir = ag_dir_of(ctx->db_path);
    Str8 name = str8_skip(ctx->db_path, dir.len > 0 ? dir.len + 1 : 0);
    Str8 stem = str8_ends_with(name, S8(".db")) ? str8_chop(name, 3) : name;
    Str8 folder = str8_path_join(ctx->arena, dir, S8("backup"));
    Str8 stamp = str8_fmt(ctx->arena, "%.4s%.2s%.2s-%.2s%.2s%.2s", (const char *) ctx->now.data,
                          (const char *) ctx->now.data + 5, (const char *) ctx->now.data + 8,
                          (const char *) ctx->now.data + 11, (const char *) ctx->now.data + 14,
                          (const char *) ctx->now.data + 17);
    bool all = ag_has(ctx, "tudo");
    // O conjunto: uma pasta com o banco e, ao lado dele, o brain e os arquivos (a mesma forma da
    // pasta de dados: restaurar é trocar uma pela outra, com o app fechado).
    Str8 set = str8_path_join(ctx->arena, folder,
                              str8_fmt(ctx->arena, "%.*s-conjunto-%.*s", (int) stem.len,
                                       (const char *) stem.data, (int) stamp.len,
                                       (const char *) stamp.data));
    Str8 file = all ? str8_path_join(ctx->arena, set, name)
                    : str8_path_join(ctx->arena, folder,
                                     str8_fmt(ctx->arena, "%.*s-manual-%.*s.db", (int) stem.len,
                                              (const char *) stem.data, (int) stamp.len,
                                              (const char *) stamp.data));
    Str8 error = {};
    if (!file_make_dirs(ctx->arena, all ? set : folder, &error)) {
        return ag_emit_error(ctx, AG_BANCO, error, (Str8) {});
    }
    if (!db_copy_to(ctx->db, ctx->arena, file, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    u32 copied = 0;
    static const char *const parts[] = {"brain", "arquivos"};
    for (u32 i = 0; all && i < ARRAY_COUNT(parts); i++) {
        Str8 from = str8_fmt(ctx->arena, "%.*s%s%s", (int) dir.len, (const char *) dir.data,
                             dir.len > 0 ? "/" : "", parts[i]);
        // A pasta que não existe não tem o que copiar; a que não se lê (um link em ciclo) ou que
        // não é pasta derruba a cópia: o conjunto incompleto nunca sai como restaurável.
        FileInfo info = {};
        if (!file_info(ctx->arena, from, &info, &error)) {
            return ag_emit_error(ctx, AG_BANCO, error, (Str8) {});
        }
        if (info.kind == FILE_KIND_MISSING) {
            continue;
        }
        if (info.kind != FILE_KIND_DIRECTORY) {
            return ag_emit_error(
                ctx, AG_BANCO,
                str8_fmt(ctx->arena, "\"%.*s\" não é uma pasta: o conjunto não foi copiado inteiro",
                         (int) from.len, (const char *) from.data),
                (Str8) {});
        }
        if (!ag_copy_tree(ctx->arena, from, str8_path_join(ctx->arena, set, str8_cstr(parts[i])), 0,
                          &copied, &error)) {
            return ag_emit_error(ctx, AG_BANCO, error, (Str8) {});
        }
    }
    Ag_Buf r = {.arena = ctx->arena};
    ag_buf_cstr(&r, "{\"caminho\":");
    ag_buf_json_string(&r, all ? set : file);
    if (all) {
        ag_buf_cstr(&r, ",\"banco\":");
        ag_buf_json_string(&r, file);
        ag_buf_cstr(&r, ",\"arquivos_copiados\":");
        ag_buf_i64(&r, copied);
    }
    ag_buf_cstr(&r, "}");
    return ag_emit_write(ctx, ag_buf_done(&r));
}
