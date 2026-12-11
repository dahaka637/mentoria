// agente_consultas.c — as operações de leitura que não são uma lista ou um detalhe simples: estado,
// resumo, editais, a árvore do edital, tópico, dia, nota, simulado, desempenho, evolução, sql e
// pedido. O JSON sai do SQLite; aqui se monta o SQL (às vezes conforme as opções) e o envelope.
//
// Os indicadores seguem D9 (brain/API/banco-de-dados.md, "As visões e os indicadores"): `acerto` é
// a primeira tentativa de cada questão; `questoes_feitas` conta questões distintas e `respostas`,
// tentativas.

#ifndef MENTORIA_VERSAO
#    define MENTORIA_VERSAO "desconhecida"
#endif

// Uma consulta que devolve um objeto JSON (a primeira célula) e o envelope de leitura dele.
static int ag_emit_object_query(Ag_Ctx *ctx, const char *sql, const Db_Arg *args, u32 arg_count)
{
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(ctx, sql, args, arg_count, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Str8 record = table.row_count > 0 && table.cells[0].kind != DB_CELL_NULL ? table.cells[0].text
                                                                             : S8("null");
    return ag_emit_read(ctx, &record, 1, false, -1, (Str8) {});
}

// ---- estado -------------------------------------------------------------------------------------

// A pasta do arquivo do banco ("" se não tem barra).
static Str8 ag_dir_of(Str8 path)
{
    for (u64 i = path.len; i > 0; i--) {
        if (path.data[i - 1] == '/' || path.data[i - 1] == '\\') {
            return str8_prefix(path, i - 1);
        }
    }
    return (Str8) {};
}

// A cópia automática mais nova de <pasta>/backup (o instante vem do nome: ...-AAAAMMDD-HHMMSS.db).
static Str8 ag_last_backup(Ag_Ctx *ctx)
{
    Str8 dir = ag_dir_of(ctx->db_path);
    if (dir.len == 0) {
        return (Str8) {};
    }
    Str8 folder = str8_path_join(ctx->arena, dir, S8("backup"));
    Str8List names = {};
    Str8 error = {};
    if (!file_list_dir(ctx->arena, folder, &names, &error)) {
        return (Str8) {};
    }
    Str8 best = {};
    Str8 best_stamp = {};
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        Str8 name = n->string;
        if (!str8_ends_with(name, S8(".db")) || name.len < 3 + 15 ||
            ag_find(name, S8("-manual-")) !=
                UINT64_MAX) { // só as automáticas (a manual é de `copia`)
            continue;
        }
        Str8 stamp = str8_substr(name, name.len - 3 - 15, name.len - 3);
        if (best.len == 0 || memcmp(stamp.data, best_stamp.data, 15) > 0) {
            best = name;
            best_stamp = stamp;
        }
    }
    return best;
}

static int ag_op_estado(Ag_Ctx *ctx)
{
    Str8 backup = ag_last_backup(ctx);
    Db_Arg args[] = {
        {.kind = DB_CELL_TEXT, .s = S8(MENTORIA_VERSAO)},
        {.kind = DB_CELL_TEXT, .s = ctx->db_path},
        {.kind = DB_CELL_TEXT, .s = backup},
    };
    return ag_emit_object_query(
        ctx,
        "SELECT json_object('programa', ?1, 'esquema', (SELECT user_version FROM "
        "pragma_user_version), "
        "'banco', ?2, 'edital_ativo', (SELECT valor FROM configuracao WHERE chave = "
        "'cargo_ativo'), "
        "'edital_em_uso', (SELECT cargo FROM v_escopo), "
        "'app_aberto', (SELECT substr(valor, 1, 19) FROM configuracao WHERE chave = 'app_aberto'), "
        "'revisao', (SELECT coalesce(max(id), 0) FROM mudanca), "
        "'pedidos_pendentes', (SELECT count(*) FROM pedido WHERE estado IN ('recebido', "
        "'em_andamento')), "
        "'ultima_copia', iif(?3 = '', NULL, ?3))",
        args, ARRAY_COUNT(args));
}

// ---- resumo -------------------------------------------------------------------------------------

// Cada visão é lida uma vez, agrupada por matéria (o ritmo, as revisões, as notas, os materiais e o
// tempo), em vez de uma subconsulta por matéria. As contas são as das visões: topicos e estudados,
// as de v_andamento_materia (os tópicos de v_item da matéria e os marcados; o resto daquela visão,
// os blocos de cada matéria, o resumo não mostra); revisados, os tópicos com revisão em v_contato
// (v_topico.revisoes > 0); o tempo, o dos materiais estudados de v_tempo_estudo (as respostas e os
// simulados não têm item).
static int ag_op_resumo(Ag_Ctx *ctx)
{
    // O dia de hoje vai como valor: com a subconsulta, o filtro não desce para dentro de v_dia, e o
    // dia leria o plano inteiro.
    Db_Arg today = {.kind = DB_CELL_TEXT,
                    .s = ag_scalar(ctx, "SELECT hoje FROM v_virada", nullptr, 0)};
    return ag_emit_object_query(
        ctx,
        "WITH r AS MATERIALIZED (SELECT * FROM v_ritmo), "
        "tm AS MATERIALIZED (SELECT materia, count(*) AS topicos, count(marcado_em) AS marcados "
        "FROM v_item WHERE topico GROUP BY materia), "
        "rev AS MATERIALIZED (SELECT i.materia, count(DISTINCT c.topico) AS n FROM v_contato AS c "
        "JOIN v_item AS i ON i.chave = c.topico AND i.topico WHERE c.tipo = 'revisao' "
        "GROUP BY i.materia), "
        "nt AS MATERIALIZED (SELECT materia, count(*) AS n FROM v_nota GROUP BY materia), "
        "tempo AS MATERIALIZED (SELECT i.materia, sum(e.segundos) AS s FROM v_tempo_estudo AS e "
        "JOIN v_item AS i ON i.chave = e.item WHERE e.origem = 'material' GROUP BY i.materia) "
        "SELECT json_object("
        "'edital', json((SELECT json_object('cargo', c.chave, 'nome', c.nome, 'banca', e.banca, "
        "'prova_em', e.prova_em, 'prova_confirmada', e.prova_confirmada, "
        "'dias_ate_prova', r.dias_ate_prova, 'nota_minima_centesimos', c.nota_minima_centesimos) "
        "FROM r JOIN cargo AS c ON c.chave = r.cargo JOIN edital AS e ON e.chave = c.edital)), "
        "'ritmo', json((SELECT json_object('topicos', r.topicos, 'estudados', r.marcados, "
        "'faltam', r.faltam, "
        "'topicos_por_dia_necessarios', r.topicos_por_dia_necessarios, "
        "'topicos_por_dia_14d', r.topicos_por_dia_14d, 'horas_estudo_7d', r.horas_estudo_7d, "
        "'planejado_ate', r.planejado_ate, 'sem_plano_desde', r.sem_plano_desde, "
        "'dias_sem_plano', r.dias_sem_plano) FROM r)), "
        "'materias', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object("
        "'materia', m.chave, 'nome', m.nome, 'pontos_centesimos', m.questoes * m.valor_centesimos, "
        "'topicos', tm.topicos, 'estudados', tm.marcados, 'revisados', coalesce(rev.n, 0), "
        "'questoes_feitas', coalesce((SELECT q.feitas FROM v_questao_item AS q WHERE q.chave = "
        "m.chave), 0), "
        "'respostas', coalesce((SELECT q.tentativas FROM v_questao_item AS q WHERE q.chave = "
        "m.chave), 0), "
        "'acerto', (SELECT CASE WHEN q.feitas > 0 THEN round(q.primeiras_certas * 1.0 / q.feitas, "
        "4) END FROM v_questao_item AS q WHERE q.chave = m.chave), "
        "'notas', coalesce(nt.n, 0), 'materiais', mm.materiais, "
        "'minutos_estudo', coalesce(tempo.s, 0) / 60) AS j "
        "FROM item AS m JOIN tm ON tm.materia = m.chave LEFT JOIN rev ON rev.materia = m.chave "
        "LEFT JOIN nt ON nt.materia = m.chave LEFT JOIN v_material_materia AS mm "
        "ON mm.materia = m.chave LEFT JOIN tempo ON tempo.materia = m.chave "
        "ORDER BY m.ordem) AS x)), "
        "'hoje', json((SELECT json_object('data', d.data, 'titulo', d.titulo, 'blocos', d.blocos, "
        "'blocos_feitos', d.blocos_feitos, 'minutos_previstos', d.minutos_previstos, "
        "'tarefas', d.tarefas, 'tarefas_feitas', d.tarefas_feitas, "
        "'lista', json((SELECT json_group_array(json(y.j)) FROM (SELECT json_object('bloco', "
        "b.bloco, "
        "'tipo', b.tipo, 'titulo', b.titulo, 'materia', b.materia, 'situacao', b.situacao, "
        "'minutos', b.minutos) AS j FROM v_bloco AS b WHERE b.data = d.data ORDER BY b.ordem) AS "
        "y))) "
        "FROM v_dia AS d WHERE d.data = ?1)), "
        "'ultimo_simulado', json((SELECT json_object('simulado', s.simulado, 'titulo', s.titulo, "
        "'entregue_em', s.entregue_em, 'nota_centesimos', s.nota_centesimos, "
        "'maximo_centesimos', s.maximo_centesimos, 'minimo_centesimos', s.minimo_centesimos, "
        "'acertos', s.acertos, 'erros', s.erros, 'brancas', s.brancas) FROM v_simulado_sessao AS s "
        "WHERE s.entregue_em IS NOT NULL ORDER BY s.entregue_em DESC, s.sessao DESC LIMIT 1)), "
        "'etapa', (SELECT etapa FROM v_etapa ORDER BY escrito_em DESC LIMIT 1), "
        "'pedidos_abertos', (SELECT count(*) FROM pedido WHERE estado IN ('recebido', "
        "'em_andamento')), "
        "'observacoes', (SELECT count(*) FROM v_observacao))",
        &today, 1);
}

// ---- editais ------------------------------------------------------------------------------------

static int ag_op_editais(Ag_Ctx *ctx)
{
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(ctx,
                   "SELECT json_object('chave', c.chave, 'nome', c.nome, 'edital', e.chave, "
                   "'orgao', e.orgao, 'banca', e.banca, 'prova_em', e.prova_em, "
                   "'ativo', json(iif(c.chave = (SELECT valor FROM configuracao WHERE chave = "
                   "'cargo_ativo'), 'true', 'false')), "
                   "'origem', CASE WHEN EXISTS (SELECT 1 FROM pedido AS p WHERE p.cargo = c.chave "
                   "AND p.estado = 'concluido') "
                   "THEN 'pedido' ELSE 'importacao' END, "
                   "'materias', (SELECT count(*) FROM item AS i WHERE i.cargo = c.chave AND i.pai "
                   "IS NULL), "
                   "'itens', (SELECT count(*) FROM item AS i WHERE i.cargo = c.chave), "
                   "'questoes', (SELECT count(DISTINCT qi.questao) FROM questao_item AS qi "
                   "WHERE qi.item > c.chave || '/' AND qi.item < c.chave || '0'), "
                   "'notas', (SELECT count(DISTINCT ni.nota) FROM nota_item AS ni "
                   "WHERE ni.item > c.chave || '/' AND ni.item < c.chave || '0')) "
                   "FROM cargo AS c JOIN edital AS e ON e.chave = c.edital ORDER BY c.chave",
                   nullptr, 0, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Str8 *records = PUSH_ARRAY(ctx->arena, Str8, table.row_count + 1);
    for (u64 i = 0; i < table.row_count; i++) {
        records[i] = table.cells[i].text;
    }
    return ag_emit_read(ctx, records, table.row_count, true, (i64) table.row_count, (Str8) {});
}

// A personalização (D4): cada chave do catálogo, com o tipo, os limites, o padrão e o que ela muda,
// e o que vale nela no cargo em uso, por alvo, de onde vem (o dono vence o agente) e o porquê do
// agente.
static int ag_op_personalizacao(Ag_Ctx *ctx)
{
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(
            ctx,
            "SELECT json_object('chave', c.chave, 'parte', c.parte, 'tipo', c.tipo, "
            "'minimo', c.minimo, 'maximo', c.maximo, 'opcoes', json(c.opcoes), "
            "'unidade', nullif(c.unidade, ''), 'alvo', c.alvo, 'escopos', c.escopos, "
            "'padrao', json(c.padrao), 'descricao', c.descricao, "
            // json(): o subtipo JSON não atravessa a subconsulta.
            "'vale', json((SELECT v.valor FROM v_personalizacao AS v "
            "WHERE v.chave = c.chave AND v.alvo = '')), "
            "'ajustes', json((SELECT json_group_array(json_object('alvo', nullif(v.alvo, ''), "
            "'valor', json(v.valor), 'origem', v.origem, "
            "'global', json(iif(v.global, 'true', 'false')), 'dono', json(v.dono), "
            "'agente', json(v.agente), 'motivo', v.motivo)) "
            "FROM v_personalizacao AS v WHERE v.chave = c.chave AND v.origem <> 'padrao'))) "
            "FROM personalizacao_catalogo AS c ORDER BY c.chave",
            nullptr, 0, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Str8 *records = PUSH_ARRAY(ctx->arena, Str8, table.row_count + 1);
    for (u64 i = 0; i < table.row_count; i++) {
        records[i] = table.cells[i].text;
    }
    return ag_emit_read(ctx, records, table.row_count, true, (i64) table.row_count, (Str8) {});
}

// A árvore do edital: a lista é montada conforme --com (os joins só entram se pedidos).
static int ag_op_edital(Ag_Ctx *ctx)
{
    static const Ag_Filter filters[] = {
        {"materia", "i.materia = ?1"},
        {"ate-nivel", "i.nivel <= ?1"},
    };
    static const Ag_Order orders[] = {{"posicao", "i.pos", false}};
    Ag_Buf from = {.arena = ctx->arena};
    Ag_Buf record = {.arena = ctx->arena};
    ag_buf_cstr(&from, "v_item AS i");
    ag_buf_cstr(
        &record,
        "json_object('chave', i.chave, 'nome', i.nome, 'rotulo', i.rotulo, 'nivel', i.nivel, "
        "'pai', i.pai, 'marcavel', i.topico, 'materia', i.materia, "
        "'estudado_em', i.marcado_em");
    Str8 com = ag_arg(ctx, "com");
    Str8 names[8];
    u32 count = ag_split_fields(com, names, 8);
    for (u32 k = 0; k < count; k++) {
        Str8 n = names[k];
        if (str8_equal(n, S8("estudo"))) {
            ag_buf_cstr(&from, " LEFT JOIN v_topico AS t ON t.chave = i.chave");
            ag_buf_cstr(&record, ", 'revisoes', t.revisoes, 'ultima_revisao', t.ultima_revisao, "
                                 "'dias_sem_contato', t.dias_sem_contato, 'blocos', t.blocos, "
                                 "'blocos_feitos', t.blocos_feitos");
        } else if (str8_equal(n, S8("questoes"))) {
            ag_buf_cstr(&from, " LEFT JOIN v_questao_item AS qi ON qi.chave = i.chave");
            ag_buf_cstr(
                &record,
                ", 'questoes', coalesce(qi.questoes, 0), 'questoes_feitas', coalesce(qi.feitas, "
                "0), "
                "'respostas', coalesce(qi.tentativas, 0), 'acerto', CASE WHEN qi.feitas > 0 "
                "THEN round(qi.primeiras_certas * 1.0 / qi.feitas, 4) END");
        } else if (str8_equal(n, S8("notas"))) {
            ag_buf_cstr(&from, " LEFT JOIN v_revisao_item AS ri ON ri.chave = i.chave");
            ag_buf_cstr(&record, ", 'notas', coalesce(ri.notas, 0), 'notas_revisadas', "
                                 "coalesce(ri.notas_revisadas, 0)");
        } else if (str8_equal(n, S8("materiais"))) {
            ag_buf_cstr(&from, " LEFT JOIN v_material_topico AS mt ON mt.chave = i.chave");
            ag_buf_cstr(&record, ", 'materiais', coalesce(mt.materiais, 0), 'materiais_estudados', "
                                 "coalesce(mt.estudados, 0)");
        } else {
            return ag_emit_error(
                ctx, AG_USO,
                str8_fmt(ctx->arena,
                         "--com: \"%.*s\" não é conhecido (estudo, questoes, notas, materiais)",
                         (int) n.len, (const char *) n.data),
                (Str8) {});
        }
    }
    ag_buf_cstr(&record, ")");
    Ag_List list = {
        .from = ag_buf_cstring(&from),
        .resumo = ag_buf_cstring(&record),
        .filters = filters,
        .filter_count = ARRAY_COUNT(filters),
        .orders = orders,
        .order_count = 1,
    };
    ctx->list_override = &list;
    return ag_run_list(ctx);
}

// ---- tópico -------------------------------------------------------------------------------------

static int ag_op_topico(Ag_Ctx *ctx)
{
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = ctx->args.positional[0]};
    Db_Table table = {};
    Str8 error = {};
    const char *sql =
        "SELECT json_object('chave', t.chave, 'nome', t.nome, 'rotulo', t.rotulo, 'materia', "
        "t.materia, "
        "'materia_nome', t.materia_nome, "
        "'ancestrais', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('chave', "
        "a.chave, "
        "'nome', a.nome) AS j FROM item AS a WHERE t.chave > a.chave || '/' AND t.chave < a.chave "
        "|| '0' "
        "ORDER BY length(a.chave)) AS x)), "
        "'estudo', json_object('estudado_em', t.marcado_em, 'voltas', coalesce((SELECT m.voltas "
        "FROM marcacao AS m WHERE m.item = t.chave), 0), "
        "'partes', json((SELECT json_object('feitas', p.feitas, 'de', p.partes, 'ultima', "
        "p.ultima, 'volta', p.volta) FROM v_topico_partes AS p WHERE p.chave = t.chave)), "
        "'historico', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('volta', "
        "e.volta, 'partes', max(e.partes), 'feitas', count(*), 'ultima', max(e.concluido_em), "
        "'pelo_plano', json(iif(min(e.plano) = 1, 'true', 'false'))) AS j FROM estudo AS e WHERE "
        "e.item = t.chave GROUP BY e.volta ORDER BY e.volta) AS x)), "
        "'estudos', t.estudos, 'revisoes', "
        "t.revisoes, "
        "'primeiro_estudo', t.primeiro_estudo, 'ultima_revisao', t.ultima_revisao, "
        "'ultimo_contato', t.ultimo_contato, 'proximo', t.proximo, 'dias_sem_contato', "
        "t.dias_sem_contato, "
        "'segundos_foco', t.segundos_foco, 'atrasos', t.atrasos), "
        "'questoes', json_object('questoes', coalesce(qi.questoes, 0), 'questoes_feitas', "
        "coalesce(qi.feitas, 0), "
        "'respostas', coalesce(qi.tentativas, 0), 'acerto', CASE WHEN qi.feitas > 0 "
        "THEN round(qi.primeiras_certas * 1.0 / qi.feitas, 4) END, 'ultima_em', qi.ultima_em), "
        "'notas', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('chave', "
        "n.chave, "
        "'titulo', n.titulo, 'versao', n.versao, 'revisoes', n.revisoes, 'ultima_revisao', "
        "n.ultima_revisao) AS j "
        "FROM v_nota_item AS ni JOIN v_nota AS n ON n.chave = ni.nota WHERE ni.item = t.chave "
        "ORDER BY n.chave) AS x)), "
        "'materiais', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('chave', "
        "m.chave, "
        "'tipo', m.tipo, 'titulo', m.titulo, 'estudado_em', m.estudado_em) AS j FROM v_material AS "
        "m "
        "WHERE m.item = t.chave ORDER BY m.chave) AS x)), "
        "'blocos', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('data', "
        "b.data, "
        "'bloco', b.bloco, 'tipo', b.tipo, 'titulo', b.titulo, 'situacao', b.situacao, "
        "'concluido_em', b.concluido_em) AS j FROM v_bloco_topico AS bt JOIN v_bloco AS b "
        "ON b.data = bt.data AND b.bloco = bt.bloco WHERE bt.topico = t.chave ORDER BY b.data, "
        "b.ordem) AS x)), "
        "'mudancas', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('id', m.id, "
        "'instante', m.instante, 'ator', m.ator, 'acao', m.acao) AS j FROM v_mudanca AS m "
        "WHERE m.dominio = 'edital' AND m.chave = t.chave ORDER BY m.id DESC LIMIT 20) AS x))) "
        "FROM v_topico AS t LEFT JOIN v_questao_item AS qi ON qi.chave = t.chave WHERE t.chave = "
        "?1";
    if (!ag_select(ctx, sql, &arg, 1, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if (table.row_count == 0) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                             str8_fmt(ctx->arena,
                                      "o tópico \"%.*s\" não existe neste edital (veja: topicos)",
                                      (int) arg.s.len, (const char *) arg.s.data),
                             (Str8) {});
    }
    return ag_emit_read(ctx, &table.cells[0].text, 1, false, -1, (Str8) {});
}

// ---- dia ----------------------------------------------------------------------------------------

#define AG_DIA_ITENS(sel, from, order)                                              \
    "json((SELECT json_group_array(json(y.j)) FROM (SELECT " sel " AS j FROM " from \
    " ORDER BY " order ") AS y))"

static int ag_op_dia(Ag_Ctx *ctx)
{
    Str8 date = ctx->args.positional[0];
    if (!ag_date_ok(date)) {
        return ag_emit_error(ctx, AG_USO, S8("dia: a data é AAAA-MM-DD"), (Str8) {});
    }
    Db_Arg arg = {.kind = DB_CELL_TEXT, .s = date};
    Db_Table table = {};
    Str8 error = {};
    const char *sql =
        "SELECT json_object('data', d.data, 'dia_semana', d.dia_semana, 'titulo', d.titulo, "
        "'plano', d.plano, 'blocos', d.blocos, 'blocos_feitos', d.blocos_feitos, "
        "'minutos_previstos', d.minutos_previstos, 'tarefas', d.tarefas, 'tarefas_feitas', "
        "d.tarefas_feitas, "
        "'questoes_previstas', d.questoes_previstas, 'questoes_feitas', d.questoes_feitas, "
        "'tempo_estudado_segundos', (SELECT coalesce(sum(e.segundos), 0) FROM v_tempo_estudo AS e "
        "WHERE e.dia = d.data), "
        "'lista', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('bloco', "
        "b.bloco, "
        "'ordem', b.ordem, 'tipo', b.tipo, 'titulo', b.titulo, 'inicio', b.inicio, 'minutos', "
        "b.minutos, "
        "'principal', b.principal, 'adicional', b.adicional, 'materia', b.materia, 'situacao', "
        "b.situacao, "
        "'concluido_em', b.concluido_em, 'concluido_por', b.concluido_por, 'destino', b.destino, "
        "'itens', b.itens, 'itens_feitos', b.itens_feitos, 'itens_aguardando', b.itens_aguardando, "
        "'itens_agente', b.itens_agente, "
        "'tempo_estudado_segundos', (SELECT bt.segundos FROM v_bloco_tempo AS bt WHERE bt.data = "
        "b.data AND bt.bloco = b.bloco), "
        "'topicos', " AG_DIA_ITENS(
            "json_object('chave', bi.item, 'rotulo', i.rotulo, 'estudado_em', i.marcado_em, "
            "'parte', bi.parte, 'de', bi.partes, 'parte_estudada_em', (SELECT ep.concluido_em "
            "FROM estudo AS ep WHERE ep.item = bi.item AND ep.volta = coalesce(bi.volta, 1) "
            "AND ep.parte = coalesce(bi.parte, 1) AND bi.parte IS NOT NULL), 'volta', bi.volta)",
            "crono_bloco_item AS bi JOIN v_item AS i ON i.chave = bi.item "
            "WHERE bi.data = b.data AND bi.bloco = b.bloco",
            "bi.ordem") ", "
                        "'materiais', " AG_DIA_ITENS(
                            "json_object('chave', m.chave, 'tipo', m.tipo, 'titulo', m.titulo, "
                            "'estudado_em', m.estudado_em)",
                            "crono_bloco_material AS bm JOIN v_material AS m ON m.chave = "
                            "bm.material "
                            "WHERE bm.data = b.data AND bm.bloco = b.bloco",
                            "bm.ordem") ", "
                                        "'baterias', " AG_DIA_ITENS(
                                            "json_object('chave', vb.chave, 'titulo', vb.titulo, "
                                            "'questoes', vb.questoes, "
                                            "'questoes_feitas', vb.feitas, 'certas', vb.certas, "
                                            "'terminada_em', vb.terminada_em)",
                                            "crono_bloco_bateria AS bb JOIN v_bateria AS vb ON "
                                            "vb.chave = bb.bateria "
                                            "WHERE bb.data = b.data AND bb.bloco = b.bloco",
                                            "bb.ordem") ", "
                                                        "'discursivas', " AG_DIA_ITENS(
                                                            "json_object('chave', vd.chave, "
                                                            "'tipo', vd.tipo, 'titulo', vd.titulo, "
                                                            "'respostas', vd.respostas, "
                                                            "'pendentes', vd.pendentes, "
                                                            "'ultima', json((SELECT "
                                                            "json_object('id', r.id, 'estado', "
                                                            "r.estado, 'veredito', "
                                                            "r.veredito, 'nota', r.nota / 100.0, "
                                                            "'nota_max', r.nota_max / 100.0, "
                                                            "'enviada_em', r.enviada_em) "
                                                            "FROM v_discursiva_resposta AS r WHERE "
                                                            "r.discursiva = vd.chave "
                                                            "ORDER BY r.numero DESC LIMIT 1)))",
                                                            "crono_bloco_discursiva AS bd JOIN "
                                                            "v_discursiva AS vd ON vd.chave = "
                                                            "bd.discursiva "
                                                            "WHERE bd.data = b.data AND bd.bloco = "
                                                            "b.bloco",
                                                            "bd.ordem") ", "
                                                                        "'objetivos',"
                                                                        " " AG_DIA_ITENS(
                                                                            "json_object('chave', "
                                                                            "t.chave, "
                                                                            "'texto', t.texto, "
                                                                            "'meta', t.meta, "
                                                                            "'unidade', t.unidade, "
                                                                            "'item', t.item, "
                                                                            "'conclui', t.conclui, "
                                                                            "'descricao', "
                                                                            "t.descricao, "
                                                                            "'acao', t.acao, "
                                                                            "'pedido', t.pedido, "
                                                                            "'feito', "
                                                                            "coalesce(f.quantidade,"
                                                                            " 0), "
                                                                            "'atualizado_em', "
                                                                            "f.atualizado_em, "
                                                                            "'por', f.por, 'nota', "
                                                                            "f.nota)",
                                                                            "crono_tarefa AS t "
                                                                            "LEFT JOIN "
                                                                            "crono_tarefa_feito AS "
                                                                            "f ON f.data = "
                                                                            "t.data "
                                                                            "AND f.bloco = t.bloco "
                                                                            "AND f.tarefa = "
                                                                            "t.chave "
                                                                            "WHERE t.data = b.data "
                                                                            "AND t.bloco = "
                                                                            "b.bloco",
                                                                            "t.ordem") ") AS j "
                                                                                       "FROM "
                                                                                       "v_bloco AS "
                                                                                       "b WHERE "
                                                                                       "b.data = "
                                                                                       "d.data "
                                                                                       "ORDER BY "
                                                                                       "b.ordem) "
                                                                                       "AS x))) "
                                                                                       "FROM v_dia "
                                                                                       "AS d WHERE "
                                                                                       "d.data = "
                                                                                       "?1";
    if (!ag_select(ctx, sql, &arg, 1, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if (table.row_count == 0) {
        return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                             str8_fmt(ctx->arena, "não há plano para %.*s (veja: cronograma)",
                                      (int) date.len, (const char *) date.data),
                             (Str8) {});
    }
    return ag_emit_read(ctx, &table.cells[0].text, 1, false, -1, (Str8) {});
}

// ---- nota ---------------------------------------------------------------------------------------

static int ag_op_nota(Ag_Ctx *ctx)
{
    Ag_Buf sql = {.arena = ctx->arena};
    ag_buf_cstr(
        &sql, "SELECT json_patch(" AG_NOTAS_COMPLETO ", json_object('itens', "
              "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('item', ni.item, "
              "'rotulo', ni.item_rotulo, 'principal', ni.principal) AS j FROM v_nota_item AS ni "
              "WHERE ni.nota = n.chave ORDER BY ni.ordem) AS x))");
    if (ag_has(ctx, "conteudo")) {
        ag_buf_cstr(&sql,
                    ", 'markdown', (SELECT m.markdown FROM nota AS m WHERE m.chave = n.chave)");
    }
    if (ag_has(ctx, "versoes")) {
        // As anteriores ficam em nota_versao; a atual, na própria nota.
        ag_buf_cstr(
            &sql, ", 'versoes', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object("
                  "'versao', v.versao, 'titulo', v.titulo, 'autor', v.autor, "
                  "'alterado_em', v.alterado_em, 'caracteres', length(v.markdown)) AS j "
                  "FROM (SELECT versao, titulo, autor, alterado_em, markdown FROM nota_versao "
                  "WHERE nota = n.chave "
                  "UNION ALL SELECT versao, titulo, autor, alterado_em, markdown FROM nota WHERE "
                  "chave = n.chave) AS v "
                  "ORDER BY v.versao) AS x))");
    }
    ag_buf_cstr(&sql, ")) FROM " AG_NOTAS_FROM " WHERE n.chave = ?1");
    Ag_Op detail_op = *ctx->op;
    detail_op.detail = ag_buf_cstring(&sql);
    ctx->op = &detail_op;
    int code = ag_run_detail(ctx);
    return code;
}

// ---- simulado -----------------------------------------------------------------------------------

static int ag_op_simulado(Ag_Ctx *ctx)
{
    Ag_Buf sql = {.arena = ctx->arena};
    ag_buf_cstr(
        &sql,
        "SELECT json_patch(" AG_SIMULADOS_RESUMO ", json_object('sessoes', "
        "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('sessao', ss.sessao, "
        "'iniciada_em', ss.iniciada_em, 'entregue_em', ss.entregue_em, "
        "'entregue_por', ss.entregue_por, 'acertos', ss.acertos, 'erros', ss.erros, "
        "'brancas', ss.brancas, 'nota_centesimos', ss.nota_centesimos, "
        "'pct_nota', ss.pct_nota, 'passou_minimo', ss.passou_minimo, "
        "'segundos', ss.segundos) AS j FROM v_simulado_sessao AS ss "
        "WHERE ss.simulado = s.chave ORDER BY ss.sessao) AS x))");
    if (ag_has(ctx, "resultado")) {
        ag_buf_cstr(
            &sql,
            ", 'resultado', json((SELECT json_object('sessao', r.sessao, 'entregue_em', "
            "r.entregue_em, "
            "'nota_centesimos', r.nota_centesimos, 'maximo_centesimos', r.maximo_centesimos, "
            "'minimo_centesimos', r.minimo_centesimos, 'passou_minimo', r.passou_minimo, "
            "'acertos', r.acertos, 'erros', r.erros, 'brancas', r.brancas, 'segundos', r.segundos, "
            "'por_materia', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object("
            "'materia', m.materia, 'nome', m.materia_nome, 'questoes', m.questoes, 'acertos', "
            "m.acertos, "
            "'erros', m.erros, 'brancas', m.brancas, 'nota_centesimos', m.nota_centesimos, "
            "'maximo_centesimos', m.maximo_centesimos, 'pct_acerto', m.pct_acerto) AS j "
            "FROM v_simulado_materia AS m WHERE m.sessao = r.sessao ORDER BY m.materia_ordem) AS "
            "x)), "
            "'erros_lista', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object("
            "'ordem', a.ordem, 'questao', a.questao, 'materia', a.materia, 'resposta', a.resposta, "
            "'gabarito', (SELECT q.gabarito FROM questao AS q WHERE q.chave = a.questao), "
            "'em_branco', a.em_branco, 'segundos', a.segundos) AS j FROM v_simulado_resposta AS a "
            "WHERE a.sessao = r.sessao AND NOT a.certa ORDER BY a.ordem) AS x))) "
            "FROM v_simulado_sessao AS r WHERE r.simulado = s.chave AND r.entregue_em IS NOT NULL "
            "ORDER BY r.entregue_em DESC, r.sessao DESC LIMIT 1))");
    }
    ag_buf_cstr(&sql, ")) FROM v_simulado AS s WHERE s.chave = ?1");
    Ag_Op detail_op = *ctx->op;
    detail_op.detail = ag_buf_cstring(&sql);
    ctx->op = &detail_op;
    return ag_run_detail(ctx);
}

// ---- desempenho ---------------------------------------------------------------------------------

// As colunas de cada grupo, nas duas formas: g, nome, questoes_feitas, respostas, primeiras,
// primeiras_certas, ultimas_certas, segundos.
//
// Sem período (--de, --ate), as contas prontas (brain/API/banco-de-dados.md, "As contas prontas"):
// por item, resumo_item e resumo_item_resposta; por semana, resumo_resposta; por dificuldade, as
// contas de cada questão contada do cargo (resumo_questao e resumo_questao_tempo). Com período, ou
// por semana e dificuldade com --materia (a do item principal, que as contas não separam), as
// respostas de v_tentativa da janela: segundos no volume massivo.
static const char AG_DESEMPENHO_ITEM[] =
    "SELECT i.chave AS g, %s AS nome, sum(r.feitas), sum(r.tentativas), sum(r.primeiras), "
    "sum(r.primeiras_certas), x.ultimas_certas, x.segundos "
    "FROM v_item AS i JOIN resumo_item AS r ON r.item = i.chave "
    "JOIN resumo_item_resposta AS x ON x.item = i.chave WHERE %s%s "
    "GROUP BY i.chave ORDER BY g";
static const char AG_DESEMPENHO_SEMANA[] =
    "SELECT semana AS g, semana AS nome, questoes, respostas, primeiras, primeiras_certas, "
    "ultimas_certas, segundos FROM resumo_resposta WHERE cargo = (SELECT cargo FROM v_escopo) "
    "ORDER BY g";
static const char AG_DESEMPENHO_DIFICULDADE[] =
    "SELECT q.dificuldade AS g, q.dificuldade AS nome, count(*), sum(r.tentativas), "
    "count(r.primeira_certa), coalesce(sum(r.primeira_certa), 0), sum(r.ultima_certa), "
    "sum(s.segundos) FROM questao AS q JOIN resumo_questao AS r ON r.questao = q.chave "
    "JOIN resumo_questao_tempo AS s ON s.questao = q.chave "
    "WHERE q.estado = 'validada' AND q.excluido_em IS NULL AND EXISTS (SELECT 1 FROM questao_item "
    "AS p WHERE p.questao = q.chave AND p.principal AND p.item > (SELECT cargo FROM v_escopo) || "
    "'/' AND p.item < (SELECT cargo FROM v_escopo) || '0') GROUP BY 1 ORDER BY 1";

static int ag_op_desempenho(Ag_Ctx *ctx)
{
    Str8 by = ag_arg(ctx, "por");
    bool by_item = !str8_equal(by, S8("semana")) && !str8_equal(by, S8("dificuldade"));
    bool window = ag_has(ctx, "de") || ag_has(ctx, "ate");
    Db_Arg binds[4];
    u32 n = 0;
    Ag_Buf sql = {.arena = ctx->arena};
    if (!window && (by_item || !ag_has(ctx, "materia"))) {
        if (by_item) {
            bool topic = str8_equal(by, S8("topico"));
            if (ag_has(ctx, "materia")) {
                binds[n++] = (Db_Arg) {.kind = DB_CELL_TEXT, .s = ag_arg(ctx, "materia")};
            }
            ag_buf_str(&sql, str8_fmt(ctx->arena, AG_DESEMPENHO_ITEM, topic ? "i.rotulo" : "i.nome",
                                      topic ? "i.topico" : "i.nivel = 1",
                                      n > 0 ? " AND i.materia = ?1" : ""));
        } else {
            ag_buf_cstr(&sql, str8_equal(by, S8("semana")) ? AG_DESEMPENHO_SEMANA
                                                           : AG_DESEMPENHO_DIFICULDADE);
        }
    } else {
        // Por matéria e por tópico a questão conta em cada um a que pertence, por qualquer ligação
        // (v_item_questao, a mesma conta do Edital e da Evolução, brain/API/banco-de-dados.md, "As
        // visões e os indicadores"); por semana e dificuldade cada resposta conta uma vez.
        const char *source = "v_tentativa AS t JOIN v_item_questao AS iq ON iq.questao = t.questao "
                             "JOIN v_item AS i ON i.chave = iq.item AND i.nivel = 1";
        const char *group = "i.chave";
        const char *name = "i.nome";
        const char *materia_column = "i.materia";
        if (str8_equal(by, S8("topico"))) {
            source = "v_tentativa AS t JOIN v_item_questao AS iq ON iq.questao = t.questao "
                     "JOIN v_item AS i ON i.chave = iq.item AND i.topico";
            name = "i.rotulo";
        } else if (str8_equal(by, S8("semana"))) {
            source = "v_tentativa AS t";
            group = "date(t.dia, '-6 days', 'weekday 1')";
            name = group;
            materia_column = "t.materia";
        } else if (str8_equal(by, S8("dificuldade"))) {
            source = "v_tentativa AS t";
            group = "coalesce(t.dificuldade_estimada, '')";
            name = group;
            materia_column = "t.materia";
        }
        Ag_Buf where = {.arena = ctx->arena};
        ag_buf_cstr(&where, "t.conta");
        const struct {
            const char *param;
            const char *clause;
        } filters[] = {{"de", "t.dia >="}, {"ate", "t.dia <="}, {"materia", nullptr}};
        for (u32 i = 0; i < ARRAY_COUNT(filters); i++) {
            if (ag_has(ctx, filters[i].param)) {
                binds[n++] = (Db_Arg) {.kind = DB_CELL_TEXT, .s = ag_arg(ctx, filters[i].param)};
                ag_buf_cstr(&where, " AND ");
                ag_buf_str(&where, filters[i].clause != nullptr
                                       ? str8_fmt(ctx->arena, "%s ?%u", filters[i].clause, n)
                                       : str8_fmt(ctx->arena, "%s = ?%u", materia_column, n));
            }
        }
        // `ultima`: a tentativa mais recente de cada questão dentro da janela; `acerto` é a
        // primeira. Só as colunas que a conta lê passam pela janela.
        ag_buf_str(
            &sql,
            str8_fmt(ctx->arena,
                     "WITH t AS (SELECT t.questao, t.primeira, t.certa, t.segundos, "
                     "t.numero = max(t.numero) OVER (PARTITION BY t.questao) AS ultima, "
                     "%s AS g, %s AS nome FROM %s WHERE %.*s) "
                     "SELECT g, nome, count(DISTINCT questao) AS questoes_feitas, "
                     "count(*) AS respostas, count(*) FILTER (WHERE primeira) AS primeiras, "
                     "coalesce(sum(certa) FILTER (WHERE primeira), 0) AS primeiras_certas, "
                     "coalesce(sum(certa) FILTER (WHERE ultima), 0) AS ultimas_certas, "
                     "coalesce(sum(segundos), 0) AS segundos FROM t GROUP BY g, nome ORDER BY g",
                     group, name, source, (int) ag_buf_done(&where).len,
                     (const char *) ag_buf_done(&where).data));
    }
    // (os nomes e o grupo vêm das expressões acima, que são constantes do programa)
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(ctx, (const char *) str8_to_cstr(ctx->arena, ag_buf_done(&sql)), binds, n,
                   &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    u64 rows = MIN((u64) ctx->args.limit, table.row_count);
    Str8 *records = PUSH_ARRAY(ctx->arena, Str8, rows + 1);
    for (u64 i = 0; i < rows; i++) {
        const Db_Cell *c = &table.cells[i * 8];
        Ag_Buf b = {.arena = ctx->arena};
        i64 feitas = 0, primeiras = 0, certas = 0, ultimas = 0;
        (void) ag_parse_i64(c[2].text, &feitas);
        (void) ag_parse_i64(c[4].text, &primeiras);
        (void) ag_parse_i64(c[5].text, &certas);
        (void) ag_parse_i64(c[6].text, &ultimas);
        ag_buf_cstr(&b, "{\"grupo\":");
        ag_buf_json_string(&b, c[0].text);
        ag_buf_cstr(&b, ",\"nome\":");
        ag_buf_json_string(&b, c[1].text);
        ag_buf_cstr(&b, ",\"questoes_feitas\":");
        ag_buf_str(&b, c[2].text);
        ag_buf_cstr(&b, ",\"respostas\":");
        ag_buf_str(&b, c[3].text);
        ag_buf_cstr(&b, ",\"acerto\":");
        ag_buf_str(&b, primeiras > 0
                           ? str8_fmt(ctx->arena, "%.4f", (double) certas / (double) primeiras)
                           : S8("null"));
        ag_buf_cstr(&b, ",\"acerto_ultima\":");
        ag_buf_str(&b, feitas > 0 ? str8_fmt(ctx->arena, "%.4f", (double) ultimas / (double) feitas)
                                  : S8("null"));
        ag_buf_cstr(&b, ",\"amostra_suficiente\":");
        ag_buf_cstr(&b, feitas >= 8 ? "true" : "false");
        ag_buf_cstr(&b, ",\"segundos\":");
        ag_buf_str(&b, c[7].text);
        ag_buf_cstr(&b, "}");
        records[i] = ag_buf_done(&b);
    }
    return ag_emit_read(ctx, records, rows, true, (i64) table.row_count, (Str8) {});
}

// ---- evolução -----------------------------------------------------------------------------------

static int ag_op_evolucao(Ag_Ctx *ctx)
{
    static const struct {
        const char *name;
        const char *sql;
    } sections[] = {
        {"etapas", "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('etapa', "
                   "etapa, 'escrito_em', escrito_em) AS j "
                   "FROM v_etapa ORDER BY escrito_em) AS x))"},
        {"plano_etapas",
         "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('etapa', etapa, "
         "'inicio', inicio, 'fim', fim, 'dias', dias) AS j FROM v_etapa_plano ORDER BY ordem) "
         "AS x))"},
        {"consistencia",
         "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('semana', semana, "
         "'fim', date(semana, '+6 days'), 'blocos', sum(blocos), 'blocos_feitos', "
         "sum(blocos_feitos), 'minutos_previstos', sum(minutos_previstos), "
         "'minutos_estudo', sum(segundos_estudo) / 60, 'questoes_previstas', "
         "sum(questoes_bateria), 'questoes_feitas', sum(questoes_bateria_feitas), "
         "'topicos_estudados', sum(topicos_marcados), 'respostas', sum(respostas), "
         "'dias_com_estudo', count(*) FILTER (WHERE nivel > 0)) AS j "
         "FROM (SELECT *, date(data, '-6 days', 'weekday 1') AS semana FROM v_consistencia) "
         "GROUP BY semana ORDER BY semana) AS x))"},
        {"sequencia", "json((SELECT json_object('hoje', hoje, 'atual', atual, 'melhor', melhor, "
                      "'dias_cumpridos', dias_cumpridos, 'dias_planejados', dias_planejados) "
                      "FROM v_sequencia))"},
        {"acerto", "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('semana', "
                   "semana, 'materia', materia, "
                   "'modo', modo, 'respostas', n, 'certas', certas, 'amostra_suficiente', "
                   "amostra_suficiente) AS j "
                   "FROM v_acerto_semana ORDER BY semana, materia_ordem, modo) AS x))"},
        // As linhas de v_tempo_estudo contadas por dia e origem: os materiais e o treino das contas
        // do dia (resumo_dia, as mesmas de v_tempo_estudo_dia), os simulados e as discursivas
        // avulsas (migração 54) da própria visão.
        {"atividade",
         "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('dia', a.dia, "
         "'origem', a.origem, 'registros', a.registros, 'segundos', a.segundos) AS j FROM ("
         "SELECT dia, 'material' AS origem, materiais AS registros, segundos_material AS segundos "
         "FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0 "
         "UNION ALL SELECT dia, 'questao', treinos, segundos_treino FROM resumo_dia "
         "WHERE cargo = (SELECT cargo FROM v_escopo) AND treinos > 0 "
         "UNION ALL SELECT e.dia, e.origem, count(*), sum(e.segundos) FROM v_tempo_estudo AS e "
         "WHERE e.origem IN ('simulado', 'discursiva') GROUP BY e.dia, e.origem) AS a "
         "ORDER BY a.dia, a.origem) AS x))"},
        {"simulados",
         "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('simulado', "
         "s.simulado, "
         "'sessao', s.sessao, 'entregue_em', s.entregue_em, 'nota_centesimos', s.nota_centesimos, "
         "'maximo_centesimos', s.maximo_centesimos, 'minimo_centesimos', s.minimo_centesimos, "
         "'pct_nota', s.pct_nota, 'acertos', s.acertos, 'erros', s.erros, 'brancas', s.brancas, "
         "'segundos', s.segundos) AS j FROM v_simulado_sessao AS s WHERE s.entregue_em IS NOT NULL "
         "ORDER BY s.entregue_em) AS x))"},
        {"progresso",
         "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('materia', a.materia, "
         "'nome', a.nome, "
         "'topicos', a.topicos, 'estudados', a.marcados, 'faltam', a.faltam, 'blocos_feitos', "
         "a.blocos_feitos, "
         "'blocos_atrasados', a.blocos_atrasados, 'questoes_feitas', "
         "coalesce((SELECT q.feitas FROM v_questao_item AS q WHERE q.chave = a.materia), 0), "
         "'ultimo_estudo', a.ultimo_marcado) AS j FROM v_andamento_materia AS a ORDER BY a.ordem) "
         "AS x))"},
    };
    Str8 only = ag_arg(ctx, "secao");
    Ag_Buf sql = {.arena = ctx->arena};
    ag_buf_cstr(&sql, "SELECT json_object(");
    bool first = true;
    for (u32 i = 0; i < ARRAY_COUNT(sections); i++) {
        if (only.len > 0 && !str8_equal(only, str8_cstr(sections[i].name))) {
            continue;
        }
        ag_buf_str(&sql, str8_fmt(ctx->arena, "%s'%s', %s", first ? "" : ", ", sections[i].name,
                                  sections[i].sql));
        first = false;
    }
    ag_buf_cstr(&sql, ")");
    return ag_emit_object_query(ctx, ag_buf_cstring(&sql), nullptr, 0);
}

// ---- sql ----------------------------------------------------------------------------------------

static int ag_op_sql(Ag_Ctx *ctx)
{
    u64 max_rows = 200;
    if (ag_has(ctx, "maximo")) {
        i64 n = 0;
        if (!ag_parse_i64(ag_arg(ctx, "maximo"), &n) || n < 1 || n > 5000) {
            return ag_emit_error(ctx, AG_USO, S8("--maximo: de 1 a 5000"), (Str8) {});
        }
        max_rows = (u64) n;
    }
    Db_Table table = {};
    Str8 error = {};
    if (!db_select_sandbox(ctx->db, ctx->arena, ctx->args.positional[0], max_rows, MB(4), &table,
                           &error)) {
        return ag_emit_db_error(ctx, error);
    }
    Ag_Buf b = {.arena = ctx->arena};
    ag_buf_cstr(&b, "{\"colunas\":[");
    for (u32 c = 0; c < table.column_count; c++) {
        ag_buf_cstr(&b, c > 0 ? "," : "");
        ag_buf_json_string(&b, table.columns[c]);
    }
    ag_buf_cstr(&b, "],\"linhas\":[");
    for (u64 r = 0; r < table.row_count; r++) {
        ag_buf_cstr(&b, r > 0 ? ",[" : "[");
        for (u32 c = 0; c < table.column_count; c++) {
            const Db_Cell *cell = &table.cells[r * table.column_count + c];
            ag_buf_cstr(&b, c > 0 ? "," : "");
            switch (cell->kind) {
            case DB_CELL_NULL:
                ag_buf_cstr(&b, "null");
                break;
            case DB_CELL_INT:
                ag_buf_str(&b, cell->text);
                break;
            case DB_CELL_REAL:
                // Inf e NaN não existem em JSON.
                ag_buf_str(&b, cell->text.len > 0 &&
                                       (cell->text.data[0] == '-' ||
                                        (cell->text.data[0] >= '0' && cell->text.data[0] <= '9')) &&
                                       ag_find(cell->text, S8("Inf")) == UINT64_MAX
                                   ? cell->text
                                   : S8("null"));
                break;
            case DB_CELL_TEXT:
            case DB_CELL_BLOB:
                ag_buf_json_string(&b, cell->text);
                break;
            }
        }
        ag_buf_cstr(&b, "]");
    }
    ag_buf_cstr(&b, "],\"truncado\":");
    ag_buf_cstr(&b, table.truncated ? "true" : "false");
    ag_buf_cstr(&b, "}");
    Str8 record = ag_buf_done(&b);
    return ag_emit_read(ctx, &record, 1, false, (i64) table.row_count, (Str8) {});
}

// ---- pedido -------------------------------------------------------------------------------------

static int ag_op_pedido(Ag_Ctx *ctx)
{
    i64 id = 0;
    if (!ag_parse_i64(ctx->args.positional[0], &id)) {
        return ag_emit_error(ctx, AG_USO, S8("pedido: o id é um número"), (Str8) {});
    }
    Str8 dir = ag_dir_of(ctx->db_path);
    Db_Arg args[] = {
        {.kind = DB_CELL_INT, .i = id},
        {.kind = DB_CELL_TEXT, .s = dir},
    };
    Db_Table table = {};
    Str8 error = {};
    if (!ag_select(ctx,
                   "SELECT json_object('id', p.id, 'tipo', p.tipo, 'estado', p.estado, "
                   "'nome_original', p.nome_original, 'sha256', p.sha256, 'arquivo', p.arquivo, "
                   "'arquivo_absoluto', ?2 || '/' || p.arquivo, 'parametros', json(p.parametros), "
                   "'mensagem', p.mensagem, 'cargo', p.cargo, 'criado_em', p.criado_em, "
                   "'atualizado_em', p.atualizado_em) FROM v_pedido AS p WHERE p.id = ?1",
                   args, 2, &table, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    if (table.row_count == 0) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            str8_fmt(ctx->arena, "o pedido %lld não existe (veja: pedidos)", (long long) id),
            (Str8) {});
    }
    return ag_emit_read(ctx, &table.cells[0].text, 1, false, -1, (Str8) {});
}

// ---- conferir -----------------------------------------------------------------------------------

// A conferência da entrega de planejamento (agente_conferir.sql), terminada em zero para o
// ag_select.
static const u8 AG_CHECK_SQL[] = {
#embed "agente_conferir.sql"
    , 0};

// A conferência da preparação de um dia (agente_conferir_dia.sql), terminada em zero.
static const u8 AG_CHECK_DAY_SQL[] = {
#embed "agente_conferir_dia.sql"
    , 0};

// Roda a conferência `sql` (o objeto com "completo" e "pendencias") com o argumento `arg`: o objeto
// em `report`, `complete` sem pendência e as pendências (o vetor JSON) em `pending`. false: a
// leitura falhou.
static bool ag_check_run(Ag_Ctx *ctx, const u8 *sql, Db_Arg arg, Str8 *report, bool *complete,
                         Str8 *pending, Str8 *error)
{
    Db_Table t = {};
    if (!ag_select(ctx, (const char *) sql, &arg, 1, &t, error)) {
        return false;
    }
    *report = t.row_count > 0 ? t.cells[0].text : (Str8) {};
    Db_Arg json = {.kind = DB_CELL_TEXT, .s = *report};
    Db_Table parts = {};
    if (!ag_select(ctx, "SELECT json_extract(?1, '$.completo'), json_extract(?1, '$.pendencias')",
                   &json, 1, &parts, error)) {
        return false;
    }
    *complete = parts.row_count > 0 && str8_equal(parts.cells[0].text, S8("1"));
    *pending = parts.row_count > 0 ? parts.cells[1].text : S8("[]");
    return true;
}

// A conferência do edital em uso para o pedido `request` (0: sem pedido).
static bool ag_plan_check(Ag_Ctx *ctx, i64 request, Str8 *report, bool *complete, Str8 *pending,
                          Str8 *error)
{
    Db_Arg arg = request > 0 ? (Db_Arg) {.kind = DB_CELL_INT, .i = request}
                             : (Db_Arg) {.kind = DB_CELL_NULL};
    return ag_check_run(ctx, AG_CHECK_SQL, arg, report, complete, pending, error);
}

// A conferência da preparação do dia `date` (AAAA-MM-DD, já conferida).
static bool ag_day_check(Ag_Ctx *ctx, Str8 date, Str8 *report, bool *complete, Str8 *pending,
                         Str8 *error)
{
    return ag_check_run(ctx, AG_CHECK_DAY_SQL, (Db_Arg) {.kind = DB_CELL_TEXT, .s = date}, report,
                        complete, pending, error);
}

static int ag_op_conferir(Ag_Ctx *ctx)
{
    i64 request = 0;
    Str8 id = ag_arg(ctx, "pedido");
    if (id.len > 0 && !ag_parse_i64(id, &request)) {
        return ag_emit_error(ctx, AG_USO, S8("conferir: --pedido é um número"), (Str8) {});
    }
    Str8 day = ag_arg(ctx, "dia");
    if (day.len > 0 && id.len > 0) {
        return ag_emit_error(ctx, AG_USO,
                             S8("conferir: --dia confere um dia, --pedido a entrega do edital: "
                                "use um dos dois"),
                             (Str8) {});
    }
    Str8 report = {};
    Str8 pending = {};
    Str8 error = {};
    bool complete = false;
    bool ok = day.len > 0 ? ag_day_check(ctx, day, &report, &complete, &pending, &error)
                          : ag_plan_check(ctx, request, &report, &complete, &pending, &error);
    if (!ok) {
        return ag_emit_db_error(ctx, error);
    }
    return ag_emit_read(ctx, &report, 1, false, -1, (Str8) {});
}
