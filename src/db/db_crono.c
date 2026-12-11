// db_crono.c — o cronograma (ver a seção "Cronograma" de db.h; o formato e o guia
// dos agentes em brain/API/conteudo/plano.md): a importação (db_import_cronograma), a leitura de
// uma faixa de dias para a tela (db_load_crono) e o progresso dos blocos e das tarefas
// (db_set_crono_task, db_set_crono_block_done). O tempo de estudo de cada bloco vem de
// v_bloco_tempo.
//
// A importação é SQL, em db_importar_cronograma.sql, como a do edital: o C confere o arquivo
// (db_check_json), roda o script numa transação com :json e :agora e lê o resumo que ele deixa. A
// leitura são cinco consultas numa transação de leitura, todas pela chave primária a partir da
// data e na mesma ordem (data, posição do bloco, posição do filho): o C monta os dias numa
// passada, sem busca, e confere que cada linha cai onde as contagens dizem (o banco é dado de
// fora: um agente pode editá-lo com o sqlite3).

static const u8 DB_SQL_IMPORTAR_CRONOGRAMA[] = {
#embed "db_importar_cronograma.sql"
};

// ---- Importação ------------------------------------------------------------------------------

// O resumo que o script deixa em temp.importacao_resumo (estado, n) e o plano do arquivo. A
// tabela é apagada aqui, antes do COMMIT: se ficasse, a importação seguinte na mesma conexão
// falharia ao criá-la de novo.
static bool db_crono_import_summary(sqlite3 *conn, Arena *arena, Str8 json,
                                    Db_CronoImportStats *stats, const char *context, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(
        conn, arena,
        "SELECT ?1 ->> '$.plano.chave', ?1 ->> '$.plano.autor', "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'novo'), 0) FROM temp.importacao_resumo), "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'alterado'), 0) "
        "FROM temp.importacao_resumo), "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'igual'), 0) FROM temp.importacao_resumo), "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'apagado'), 0) "
        "FROM temp.importacao_resumo), "
        "(SELECT coalesce(sum(n) FILTER (WHERE estado = 'descartado'), 0) "
        "FROM temp.importacao_resumo)",
        context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, json);
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_fail_sqlite(conn, arena, rc == SQLITE_DONE ? SQLITE_ERROR : rc, context, error);
    } else if (stats != nullptr) {
        // Os textos já passaram pela validação (chave e autor conhecidos); contagens de no máximo
        // 400 dias e 100 descartes.
        stats->plan_key = str8_copy(arena, db_column_view(stmt, 0));
        stats->author = str8_copy(arena, db_column_view(stmt, 1));
        stats->new_days = (u32) sqlite3_column_int(stmt, 2);
        stats->changed_days = (u32) sqlite3_column_int(stmt, 3);
        stats->same_days = (u32) sqlite3_column_int(stmt, 4);
        stats->deleted_days = (u32) sqlite3_column_int(stmt, 5);
        stats->discarded_blocks = (u32) sqlite3_column_int(stmt, 6);
    }
    sqlite3_finalize(stmt);
    return ok && db_exec(conn, arena, "DROP TABLE temp.importacao_resumo", context, error);
}

bool db_import_cronograma(Db *db, Arena *arena, Str8 json, Str8 now, Db_CronoImportStats *stats,
                          Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    if (stats != nullptr) {
        *stats = (Db_CronoImportStats) {};
    }
    const char *context = "erro ao importar o cronograma";
    bool now_ok = false;
    if (!db_is_valid_time(db->conn, arena, now, true, context, &now_ok, error)) {
        return false;
    }
    if (!now_ok) {
        Str8 bad = db_excerpt(now);
        return db_fail(arena, error,
                       "%s: o instante da importação \"%.*s\" não é uma data e hora "
                       "(AAAA-MM-DD HH:MM:SS)",
                       context, (int) bad.len, (const char *) bad.data);
    }
    if (!db_check_json(db, arena, &json, error) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    Str8 script = str8(DB_SQL_IMPORTAR_CRONOGRAMA, sizeof(DB_SQL_IMPORTAR_CRONOGRAMA));
    bool switched = false;
    bool ok = db_import_scope_begin(db, arena, DB_SQL_CARGO_CRONOGRAMA, json, context, &switched,
                                    error) &&
              db_run_script(db->conn, arena, script, json, now, context, db, error) &&
              db_crono_import_summary(db->conn, arena, json, stats, context, error) &&
              db_import_objects(db, arena, context, error) &&
              db_import_scope_end(db, arena, switched, context, error);
    if (!ok) {
        db_rollback(db->conn); // desfaz também as tabelas temporárias do script
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

// ---- Leitura para a tela -----------------------------------------------------------------------

// Os `?2` dias a partir de ?1, com ou sem plano, e quantos blocos cada um tem.
static const char DB_SQL_CRONO_DIAS[] =
    "WITH RECURSIVE faixa (data, n) AS ("
    "SELECT ?1, 1 UNION ALL SELECT date(data, '+1 day'), n + 1 FROM faixa WHERE n < ?2) "
    "SELECT f.data, d.data IS NOT NULL, d.titulo, d.nota, "
    "(SELECT count(*) FROM crono_bloco AS b WHERE b.data = f.data) "
    "FROM faixa AS f LEFT JOIN crono_dia AS d ON d.data = f.data "
    "ORDER BY f.data";

// O bloco `b` superado (Db_CronoBlock.superseded): o agente o retomou noutro dia (a origem de outro
// bloco) ou o descartou, e nada foi estudado nele (v_bloco_tempo). Só se retoma ou descarta um
// bloco de hoje ou de um dia que passou (a importação recusa o resto), então a regra não depende
// da data. Uma definição só, para os blocos e para o próximo dia com plano.
#define DB_SQL_CRONO_SUPERADO                                       \
    "((EXISTS (SELECT 1 FROM crono_bloco_origem AS so "             \
    "WHERE so.origem_data = b.data AND so.origem_bloco = b.chave) " \
    "OR EXISTS (SELECT 1 FROM crono_bloco_descarte AS sd "          \
    "WHERE sd.data = b.data AND sd.bloco = b.chave)) "              \
    "AND coalesce((SELECT st.segundos FROM v_bloco_tempo AS st "    \
    "WHERE st.data = b.data AND st.bloco = b.chave), 0) = 0)"

// Os blocos de [?1, ?2] na ordem do arquivo, com o progresso, o tempo de estudo, a matéria (quando
// todos os itens são de uma só), a situação de um bloco passado (destino: a data do primeiro
// bloco que o retoma; descarte: o motivo; as mesmas regras de v_bloco), quantas tarefas e itens
// do edital ele tem e se ele foi superado (DB_SQL_CRONO_SUPERADO).
static const char DB_SQL_CRONO_BLOCOS[] =
    "SELECT b.data, b.chave, b.tipo, t.nome, t.icone, b.titulo, b.inicio, b.minutos, b.principal, "
    "b.adicional, b.nota, b.objetivo, f.concluido_em, "
    "(SELECT bt.segundos FROM v_bloco_tempo AS bt WHERE bt.data = b.data AND bt.bloco = b.chave), "
    "(SELECT iif(count(DISTINCT m.chave) = 1, min(m.chave), NULL) "
    "FROM crono_bloco_item AS bi "
    "JOIN item AS m ON m.pai IS NULL "
    "AND (bi.item = m.chave OR substr(bi.item, 1, length(m.chave) + 1) = m.chave || '/') "
    "WHERE bi.data = b.data AND bi.bloco = b.chave), "
    "(SELECT min(o.data) FROM crono_bloco_origem AS o "
    "WHERE o.origem_data = b.data AND o.origem_bloco = b.chave), "
    "(SELECT d.motivo FROM crono_bloco_descarte AS d WHERE d.data = b.data AND d.bloco = b.chave), "
    "(SELECT count(*) FROM crono_tarefa AS x WHERE x.data = b.data AND x.bloco = b.chave), "
    "(SELECT count(*) FROM crono_bloco_item AS x WHERE x.data = b.data AND x.bloco = b.chave), "
    "f.por, f.nota, coalesce(an.itens, 0), coalesce(an.feitos, 0), coalesce(an.aguardando, 0), "
    "coalesce(an.agente, 0), " DB_SQL_CRONO_SUPERADO " "
    "FROM crono_bloco AS b "
    "JOIN crono_tipo AS t ON t.chave = b.tipo "
    "LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave "
    "LEFT JOIN crono_bloco_andamento AS an ON an.data = b.data AND an.bloco = b.chave "
    "WHERE b.data BETWEEN ?1 AND ?2 "
    "ORDER BY b.data, b.ordem";

// As tarefas de [?1, ?2], na ordem dos blocos e, dentro de cada um, na do arquivo (a importação
// exige as caixas de marcar antes das metas).
static const char DB_SQL_CRONO_TAREFAS[] =
    "SELECT t.data, t.bloco, t.chave, t.texto, t.meta, t.unidade, u.singular, u.plural, "
    "coalesce(tf.quantidade, 0), tf.atualizado_em, t.descricao, t.icone, t.cor, "
    "t.conclui = 'agente', coalesce(tf.por = 'agente', 0), tf.nota, t.pedido, t.acao "
    "FROM crono_tarefa AS t "
    "JOIN crono_bloco AS b ON b.data = t.data AND b.chave = t.bloco "
    "LEFT JOIN crono_unidade AS u ON u.chave = t.unidade "
    "LEFT JOIN crono_tarefa_feito AS tf "
    "ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave "
    "WHERE t.data BETWEEN ?1 AND ?2 "
    "ORDER BY t.data, b.ordem, t.ordem";

// Os itens do edital ligados aos blocos de [?1, ?2], na mesma ordem. nome NULL: a chave saiu do
// edital numa reimportação. contexto: o nome do pai quando ele não é a matéria. folhas e
// feitas: os itens marcáveis sob o item (o próprio, num tópico) e quantos têm alguma volta completa
// (o que a visão marcacao conta, direto na tabela, sem a visão agregada a cada linha); depois,
// a parte que o bloco estuda e o total (migração 55; 0 e 0: o tópico inteiro) e a volta (migração
// 64). As chaves só têm
// a-z, 0-9, '-' e '/', então os descendentes de K são as chaves entre 'K/' e 'K0'.
static const char DB_SQL_CRONO_ITENS[] =
    "SELECT bi.data, bi.bloco, bi.item, i.nome, p.nome, "
    "(SELECT count(*) FROM item AS f "
    "WHERE (f.chave = bi.item OR (f.chave > bi.item || '/' AND f.chave < bi.item || '0')) "
    "AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = f.chave)), "
    "(SELECT count(*) FROM item AS f "
    "WHERE (f.chave = bi.item OR (f.chave > bi.item || '/' AND f.chave < bi.item || '0')) "
    "AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = f.chave) "
    "AND EXISTS (SELECT 1 FROM estudo AS e WHERE e.item = f.chave GROUP BY e.volta "
    "HAVING count(*) = max(e.partes))), "
    "coalesce(bi.parte, 0), coalesce(bi.partes, 0), coalesce(bi.volta, 1) "
    "FROM crono_bloco_item AS bi "
    "JOIN crono_bloco AS b ON b.data = bi.data AND b.chave = bi.bloco "
    "LEFT JOIN item AS i ON i.chave = bi.item "
    "LEFT JOIN item AS p ON p.chave = i.pai AND p.pai IS NOT NULL "
    "WHERE bi.data BETWEEN ?1 AND ?2 "
    "ORDER BY bi.data, b.ordem, bi.ordem";

// O primeiro dia com plano a mostrar depois de ?2 (NULL = nenhum) e se há plano em algum dia. Não
// conta o dia que teve todos os blocos superados (os adicionais não contam): ele não tem mais
// plano a mostrar. A folga (dia sem blocos) conta.
static const char DB_SQL_CRONO_VIZINHOS[] =
    "SELECT (SELECT d.data FROM crono_dia AS d WHERE d.data > ?2 "
    "AND NOT (EXISTS (SELECT 1 FROM crono_bloco AS b WHERE b.data = d.data AND NOT b.adicional) "
    "AND NOT EXISTS (SELECT 1 FROM crono_bloco AS b WHERE b.data = d.data AND NOT b.adicional "
    "AND NOT " DB_SQL_CRONO_SUPERADO ")) "
    "ORDER BY d.data LIMIT 1), EXISTS (SELECT 1 FROM crono_dia)";

// Teto de blocos de um dia e de tarefas ou itens de um bloco aceito na leitura. A importação não
// passa de 12; o esquema, de 100 (ordem de 0 a 99). O teto só impede que um banco adulterado peça
// memória sem fim.
#define DB_CRONO_MAX_CHILDREN 1000

// O estado da leitura: os blocos na ordem das consultas e quantos filhos cada um precisa
// receber (as contagens de DB_SQL_CRONO_BLOCOS). Fica no rascunho.
typedef struct Db_CronoLoad {
    sqlite3 *conn;
    Arena *arena; // o resultado
    Arena *temp;  // erros e o estado da leitura
    const char *context;
    Db_Crono *out;
    Str8 last; // o último dia da faixa
    Db_CronoBlock **blocks;
    u32 *block_day; // o índice do dia de cada bloco
    u32 *task_capacity;
    u32 *topic_capacity;
    u32 block_count;
    u32 block_capacity;
} Db_CronoLoad;

// Erro de um banco que não bate com as contagens (editado por fora): no dia `date` ou no bloco
// `date`/`key`.
static bool db_crono_inconsistent(Db_CronoLoad *load, Str8 date, Str8 key, Str8 *error)
{
    db_set_failure(load->conn, DB_FAILURE_DATABASE);
    Str8 shown_date = db_excerpt(date);
    Str8 shown_key = db_excerpt(key);
    if (key.len == 0) {
        return db_fail(load->temp, error,
                       "%s: o cronograma está inconsistente no banco (dia \"%.*s\")", load->context,
                       (int) shown_date.len, (const char *) shown_date.data);
    }
    return db_fail(load->temp, error,
                   "%s: o cronograma está inconsistente no banco (bloco \"%.*s/%.*s\")",
                   load->context, (int) shown_date.len, (const char *) shown_date.data,
                   (int) shown_key.len, (const char *) shown_key.data);
}

// Contagem da coluna (count(*) de uma subconsulta): false fora de [0, DB_CRONO_MAX_CHILDREN].
static bool db_crono_column_count(sqlite3_stmt *stmt, int column, u32 *out)
{
    i64 value = sqlite3_column_int64(stmt, column);
    if (value < 0 || value > DB_CRONO_MAX_CHILDREN) {
        return false;
    }
    *out = (u32) value;
    return true;
}

// Prepara uma das consultas da faixa, com ?1 = primeiro dia e ?2 = último.
static sqlite3_stmt *db_crono_prepare_range(Db_CronoLoad *load, const char *sql, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(load->conn, load->temp, sql, load->context, error);
    if (stmt != nullptr) {
        db_bind_text(stmt, 1, load->out->days[0].date);
        db_bind_text(stmt, 2, load->last);
    }
    return stmt;
}

// Termina um laço de sqlite3_step: SQLITE_DONE é o fim normal.
static bool db_crono_finish(Db_CronoLoad *load, sqlite3_stmt *stmt, int rc, bool ok, Str8 *error)
{
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(load->conn, load->temp, rc, load->context, error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

static bool db_crono_load_days(Db_CronoLoad *load, Str8 first, u32 count, Str8 *error)
{
    Db_Crono *out = load->out;
    sqlite3_stmt *stmt =
        db_prepare(load->conn, load->temp, DB_SQL_CRONO_DIAS, load->context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, first);
    db_bind_i64(stmt, 2, count);
    out->days = PUSH_ARRAY(load->arena, Db_CronoDay, count);
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8 date = db_column_view(stmt, 0);
        u32 blocks = 0;
        if (out->day_count == count || !db_is_date_shape(date) ||
            !db_crono_column_count(stmt, 4, &blocks)) {
            ok = db_crono_inconsistent(load, date, (Str8) {}, error);
            break;
        }
        Db_CronoDay *day = &out->days[out->day_count++];
        day->date = str8_copy(load->arena, date);
        day->planned = sqlite3_column_int(stmt, 1) != 0;
        if (!db_column_utf8(stmt, 2, load->arena, &day->title) ||
            !db_column_utf8(stmt, 3, load->arena, &day->note)) {
            ok = db_crono_inconsistent(load, date, (Str8) {}, error);
            break;
        }
        if (blocks > 0 && !day->planned) {
            // Blocos sem o dia: só com as chaves estrangeiras desligadas (o sqlite3 de fora).
            ok = db_crono_inconsistent(load, date, (Str8) {}, error);
            break;
        }
        if (blocks > 0) {
            day->blocks = PUSH_ARRAY(load->arena, Db_CronoBlock, blocks);
        }
        // A capacidade de cada dia é guardada em block_count até os blocos chegarem.
        day->block_count = blocks;
        load->block_capacity += blocks;
    }
    ok = db_crono_finish(load, stmt, rc, ok, error);
    if (ok && out->day_count != count) {
        ok = db_crono_inconsistent(load, first, (Str8) {}, error);
    }
    if (ok) {
        load->last = out->days[count - 1].date;
    }
    return ok;
}

// Divide o objetivo ("linha\nlinha") em linhas.
static void db_crono_split_goals(Arena *arena, Str8 text, Db_CronoBlock *block)
{
    if (text.len == 0) {
        return;
    }
    u32 lines = 1;
    for (u64 i = 0; i < text.len; i++) {
        lines += text.data[i] == '\n' ? 1u : 0u;
    }
    block->goals = PUSH_ARRAY(arena, Str8, lines);
    u64 begin = 0;
    for (u64 i = 0; i <= text.len; i++) {
        if (i == text.len || text.data[i] == '\n') {
            block->goals[block->goal_count++] = str8_substr(text, begin, i);
            begin = i + 1;
        }
    }
}

// Preenche `block` com a linha atual de DB_SQL_CRONO_BLOCOS.
static bool db_crono_read_block(Db_CronoLoad *load, sqlite3_stmt *stmt, Db_CronoBlock *block,
                                u32 *tasks, u32 *topics)
{
    Arena *arena = load->arena;
    Str8 goals = {};
    i64 minutes = sqlite3_column_int64(stmt, 7);
    block->study_seconds = sqlite3_column_int64(stmt, 13);
    block->main = sqlite3_column_int(stmt, 8) != 0;
    block->extra = sqlite3_column_int(stmt, 9) != 0;
    block->superseded = sqlite3_column_int(stmt, 25) != 0;
    if (minutes < 0 || minutes > INT32_MAX || block->study_seconds < 0 ||
        !db_column_utf8(stmt, 1, arena, &block->key) ||
        !db_column_utf8(stmt, 2, arena, &block->type) ||
        !db_column_utf8(stmt, 3, arena, &block->type_name) ||
        !db_column_utf8(stmt, 4, arena, &block->type_icon) ||
        !db_column_utf8(stmt, 5, arena, &block->title) ||
        !db_column_utf8(stmt, 6, arena, &block->start) ||
        !db_column_utf8(stmt, 10, arena, &block->note) ||
        !db_column_utf8(stmt, 11, arena, &goals) ||
        !db_column_utf8(stmt, 12, arena, &block->done_at) ||
        !db_column_utf8(stmt, 14, arena, &block->materia) ||
        !db_column_utf8(stmt, 15, arena, &block->moved_to) ||
        !db_column_utf8(stmt, 16, arena, &block->discard_reason) ||
        !db_crono_column_count(stmt, 17, tasks) || !db_crono_column_count(stmt, 18, topics) ||
        !db_column_utf8(stmt, 19, arena, &block->done_by) ||
        !db_column_utf8(stmt, 20, arena, &block->done_note) ||
        !db_crono_column_count(stmt, 21, &block->items) ||
        !db_crono_column_count(stmt, 22, &block->items_done) ||
        !db_crono_column_count(stmt, 23, &block->items_waiting) ||
        !db_crono_column_count(stmt, 24, &block->items_agent) ||
        block->items_done + block->items_waiting + block->items_agent > block->items) {
        return false;
    }
    block->minutes = (i32) minutes;
    db_crono_split_goals(arena, goals, block);
    return true;
}

static bool db_crono_load_blocks(Db_CronoLoad *load, Str8 *error)
{
    Db_Crono *out = load->out;
    load->blocks = PUSH_ARRAY(load->temp, Db_CronoBlock *, MAX(load->block_capacity, 1u));
    load->block_day = PUSH_ARRAY(load->temp, u32, MAX(load->block_capacity, 1u));
    load->task_capacity = PUSH_ARRAY(load->temp, u32, MAX(load->block_capacity, 1u));
    load->topic_capacity = PUSH_ARRAY(load->temp, u32, MAX(load->block_capacity, 1u));
    // As capacidades dos dias saem de block_count, que volta a zero e conta o que chega.
    u32 *day_capacity = PUSH_ARRAY(load->temp, u32, out->day_count);
    for (u32 i = 0; i < out->day_count; i++) {
        day_capacity[i] = out->days[i].block_count;
        out->days[i].block_count = 0;
    }
    sqlite3_stmt *stmt = db_crono_prepare_range(load, DB_SQL_CRONO_BLOCOS, error);
    if (stmt == nullptr) {
        return false;
    }
    u32 day = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8 date = db_column_view(stmt, 0);
        while (day < out->day_count && out->days[day].block_count == day_capacity[day]) {
            day++;
        }
        if (day == out->day_count || !str8_equal(out->days[day].date, date) ||
            load->block_count == load->block_capacity) {
            ok = db_crono_inconsistent(load, date, db_column_view(stmt, 1), error);
            break;
        }
        Db_CronoDay *target = &out->days[day];
        Db_CronoBlock *block = &target->blocks[target->block_count++];
        u32 tasks = 0;
        u32 topics = 0;
        if (!db_crono_read_block(load, stmt, block, &tasks, &topics)) {
            ok = db_crono_inconsistent(load, date, db_column_view(stmt, 1), error);
            break;
        }
        if (tasks > 0) {
            block->tasks = PUSH_ARRAY(load->arena, Db_CronoTask, tasks);
        }
        if (topics > 0) {
            block->topics = PUSH_ARRAY(load->arena, Db_CronoTopic, topics);
        }
        load->blocks[load->block_count] = block;
        load->block_day[load->block_count] = day;
        load->task_capacity[load->block_count] = tasks;
        load->topic_capacity[load->block_count] = topics;
        load->block_count++;
    }
    ok = db_crono_finish(load, stmt, rc, ok, error);
    for (u32 i = 0; ok && i < out->day_count; i++) {
        if (out->days[i].block_count != day_capacity[i]) {
            ok = db_crono_inconsistent(load, out->days[i].date, (Str8) {}, error);
        }
    }
    return ok;
}

// O bloco que recebe o próximo filho (tarefa ou item) da linha atual, cujas colunas 0 e 1 são a
// data e a chave do bloco: avança `*cursor` pelos blocos que já receberam todos os filhos e
// confere que a linha é do bloco seguinte. nullptr: a linha não cabe em bloco nenhum.
static Db_CronoBlock *db_crono_next_parent(Db_CronoLoad *load, sqlite3_stmt *stmt, u32 *cursor,
                                           bool tasks)
{
    const u32 *capacity = tasks ? load->task_capacity : load->topic_capacity;
    for (; *cursor < load->block_count; (*cursor)++) {
        const Db_CronoBlock *block = load->blocks[*cursor];
        if ((tasks ? block->task_count : block->topic_count) < capacity[*cursor]) {
            break;
        }
    }
    if (*cursor == load->block_count) {
        return nullptr;
    }
    Db_CronoBlock *block = load->blocks[*cursor];
    Str8 date = load->out->days[load->block_day[*cursor]].date;
    bool same = str8_equal(db_column_view(stmt, 0), date) &&
                str8_equal(db_column_view(stmt, 1), block->key);
    return same ? block : nullptr;
}

// Confere, no fim, que cada bloco recebeu todos os filhos que as contagens disseram.
static bool db_crono_check_children(Db_CronoLoad *load, bool tasks, Str8 *error)
{
    const u32 *capacity = tasks ? load->task_capacity : load->topic_capacity;
    for (u32 i = 0; i < load->block_count; i++) {
        const Db_CronoBlock *block = load->blocks[i];
        if ((tasks ? block->task_count : block->topic_count) != capacity[i]) {
            return db_crono_inconsistent(load, load->out->days[load->block_day[i]].date, block->key,
                                         error);
        }
    }
    return true;
}

static bool db_crono_load_tasks(Db_CronoLoad *load, Str8 *error)
{
    sqlite3_stmt *stmt = db_crono_prepare_range(load, DB_SQL_CRONO_TAREFAS, error);
    if (stmt == nullptr) {
        return false;
    }
    Arena *arena = load->arena;
    u32 cursor = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Db_CronoBlock *block = db_crono_next_parent(load, stmt, &cursor, true);
        if (block == nullptr) {
            ok = db_crono_inconsistent(load, db_column_view(stmt, 0), db_column_view(stmt, 1),
                                       error);
            break;
        }
        Db_CronoTask *task = &block->tasks[block->task_count++];
        i32 target = -1;
        i64 amount = sqlite3_column_int64(stmt, 8);
        ok = db_column_optional_i32(stmt, 4, &target) && amount >= 0 && amount <= INT32_MAX &&
             db_column_utf8(stmt, 2, arena, &task->key) &&
             db_column_utf8(stmt, 3, arena, &task->text) &&
             db_column_utf8(stmt, 5, arena, &task->unit) &&
             db_column_utf8(stmt, 6, arena, &task->unit_one) &&
             db_column_utf8(stmt, 7, arena, &task->unit_many) &&
             db_column_utf8(stmt, 9, arena, &task->updated_at) &&
             db_column_utf8(stmt, 10, arena, &task->description) &&
             db_column_utf8(stmt, 11, arena, &task->icon) &&
             db_column_utf8(stmt, 12, arena, &task->color) &&
             db_column_utf8(stmt, 15, arena, &task->agent_note) &&
             db_column_utf8(stmt, 16, arena, &task->request) &&
             db_column_utf8(stmt, 17, arena, &task->action);
        if (!ok) {
            ok = db_crono_inconsistent(load, db_column_view(stmt, 0), db_column_view(stmt, 1),
                                       error);
            break;
        }
        task->target = MAX(target, 0); // NULL (caixa de marcar) vira 0
        task->amount = (i32) amount;
        task->agent = sqlite3_column_int(stmt, 13) != 0;
        task->by_agent = sqlite3_column_int(stmt, 14) != 0;
    }
    ok = db_crono_finish(load, stmt, rc, ok, error);
    return ok && db_crono_check_children(load, true, error);
}

static bool db_crono_load_topics(Db_CronoLoad *load, Str8 *error)
{
    sqlite3_stmt *stmt = db_crono_prepare_range(load, DB_SQL_CRONO_ITENS, error);
    if (stmt == nullptr) {
        return false;
    }
    Arena *arena = load->arena;
    u32 cursor = 0;
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Db_CronoBlock *block = db_crono_next_parent(load, stmt, &cursor, false);
        i64 leaves = sqlite3_column_int64(stmt, 5);
        i64 done = sqlite3_column_int64(stmt, 6);
        i64 part = sqlite3_column_int64(stmt, 7);
        i64 parts = sqlite3_column_int64(stmt, 8);
        i64 volta = sqlite3_column_int64(stmt, 9);
        Db_CronoTopic *topic = block != nullptr ? &block->topics[block->topic_count++] : nullptr;
        // A parte: nenhuma, ou de 1 ao total, com o total de 2 a DB_MAX_PARTS (o CHECK do esquema).
        bool part_ok = (part == 0 && parts == 0) ||
                       (parts >= 2 && parts <= DB_MAX_PARTS && part >= 1 && part <= parts);
        ok = topic != nullptr && leaves >= 0 && leaves <= UINT32_MAX && done >= 0 &&
             done <= leaves && part_ok && volta >= 1 && volta <= DB_MAX_VOLTAS &&
             db_column_utf8(stmt, 2, arena, &topic->key) &&
             db_column_utf8(stmt, 3, arena, &topic->name) &&
             db_column_utf8(stmt, 4, arena, &topic->context);
        if (!ok) {
            ok = db_crono_inconsistent(load, db_column_view(stmt, 0), db_column_view(stmt, 1),
                                       error);
            break;
        }
        topic->leaf_count = (u32) leaves;
        topic->done_count = (u32) done;
        topic->part = (u8) part;
        topic->parts = (u8) parts;
        topic->volta = (u8) volta;
    }
    ok = db_crono_finish(load, stmt, rc, ok, error);
    return ok && db_crono_check_children(load, false, error);
}

static bool db_crono_load_neighbors(Db_CronoLoad *load, Str8 *error)
{
    sqlite3_stmt *stmt = db_crono_prepare_range(load, DB_SQL_CRONO_VIZINHOS, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (ok) {
        Str8 next = db_column_view(stmt, 0);
        ok = next.len == 0 || db_is_date_shape(next);
        if (ok) {
            load->out->next_planned = next.len > 0 ? str8_copy(load->arena, next) : (Str8) {};
            load->out->has_plan = sqlite3_column_int(stmt, 1) != 0;
        } else {
            db_crono_inconsistent(load, next, (Str8) {}, error);
        }
    } else {
        db_fail_sqlite(load->conn, load->temp, rc == SQLITE_DONE ? SQLITE_ERROR : rc, load->context,
                       error);
    }
    sqlite3_finalize(stmt);
    return ok;
}

bool db_load_crono(Db *db, Arena *arena, Str8 first, u32 count, Db_Crono *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    ASSERT(count >= 1 && count <= 62);
    db_call_begin(db, error);
    *out = (Db_Crono) {};
    const char *context = "erro ao ler o cronograma do banco";
    // Em falha, a arena volta aonde estava e recebe só a mensagem (montada no rascunho).
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    bool valid = false;
    bool ok = db_is_valid_time(db->conn, scratch.arena, first, false, context, &valid, &message);
    if (ok && !valid) {
        Str8 bad = db_excerpt(first);
        ok = db_fail(scratch.arena, &message, "%s: \"%.*s\" não é uma data (AAAA-MM-DD)", context,
                     (int) bad.len, (const char *) bad.data);
    }
    Db_CronoLoad load = {
        .conn = db->conn, .arena = arena, .temp = scratch.arena, .context = context, .out = out};
    // Uma transação de leitura: as cinco consultas veem o mesmo retrato do banco, mesmo com outro
    // processo importando no meio.
    ok = ok && db_exec(db->conn, scratch.arena, "BEGIN", context, &message) &&
         db_crono_load_days(&load, first, count, &message) &&
         db_crono_load_blocks(&load, &message) && db_crono_load_tasks(&load, &message) &&
         db_crono_load_topics(&load, &message) && db_crono_load_neighbors(&load, &message);
    db_rollback(db->conn); // encerra a transação de leitura
    if (!ok) {
        arena_pop_to(arena, start);
        *out = (Db_Crono) {};
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok;
}

// ---- Progresso -------------------------------------------------------------------------------

// Confere o instante de uma escrita de progresso ("AAAA-MM-DD HH:MM:SS").
static bool db_crono_check_at(sqlite3 *conn, Arena *arena, Str8 at, const char *context,
                              Str8 *error)
{
    bool valid = false;
    if (!db_is_valid_time(conn, arena, at, true, context, &valid, error)) {
        return false;
    }
    if (!valid) {
        Str8 bad = db_excerpt(at);
        return db_fail(arena, error, "%s: \"%.*s\" não é uma data e hora (AAAA-MM-DD HH:MM:SS)",
                       context, (int) bad.len, (const char *) bad.data);
    }
    return true;
}

// Roda uma escrita de progresso: os textos em ?1, ?2... e, se `number` não é negativo, o número
// no parâmetro seguinte.
static bool db_crono_write(sqlite3 *conn, Arena *arena, const char *sql, const Str8 *texts,
                           u32 text_count, i64 number, const char *context, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    for (u32 i = 0; i < text_count; i++) {
        db_bind_text(stmt, (int) i + 1, texts[i]);
    }
    if (number >= 0) {
        db_bind_i64(stmt, (int) text_count + 1, number);
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
    sqlite3_finalize(stmt);
    return ok;
}

// Termina uma escrita de progresso: confirma se deu certo, desfaz se não.
static bool db_crono_end_write(sqlite3 *conn, Arena *arena, bool ok, const char *context,
                               Str8 *error)
{
    if (!ok) {
        db_rollback(conn);
        return false;
    }
    return db_commit(conn, arena, context, error);
}

bool db_set_crono_task(Db *db, Arena *arena, Str8 date, Str8 block_key, Str8 task_key, i32 amount,
                       Str8 at, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar a tarefa";
    if (amount < 0 || amount > 9999) {
        return db_fail(arena, error, "%s: quantidade %d fora da faixa (0 a 9999)", context,
                       (int) amount);
    }
    if ((amount > 0 && !db_crono_check_at(db->conn, arena, at, context, error)) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    // A tarefa existe? E é caixa de marcar (meta NULL)?
    int rc = SQLITE_DONE;
    bool checkbox = false;
    bool agent = false;
    bool ok = true;
    if (date.len <= DB_MAX_KEY_BYTES && block_key.len <= DB_MAX_KEY_BYTES &&
        task_key.len <= DB_MAX_KEY_BYTES) {
        sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                        "SELECT meta IS NULL, conclui = 'agente' FROM crono_tarefa "
                                        "WHERE data = ?1 AND bloco = ?2 AND chave = ?3",
                                        context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, date);
            db_bind_text(stmt, 2, block_key);
            db_bind_text(stmt, 3, task_key);
            rc = sqlite3_step(stmt);
            checkbox = rc == SQLITE_ROW && sqlite3_column_int(stmt, 0) != 0;
            agent = rc == SQLITE_ROW && sqlite3_column_int(stmt, 1) != 0;
            if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
                ok = db_fail_sqlite(db->conn, arena, rc, context, error);
            }
            sqlite3_finalize(stmt);
        }
    }
    Str8 shown_task = db_excerpt(task_key);
    if (ok && rc == SQLITE_DONE) {
        Str8 shown_date = db_excerpt(date);
        Str8 shown_block = db_excerpt(block_key);
        ok = db_fail(arena, error, "%s: a tarefa \"%.*s\" do bloco \"%.*s/%.*s\" não está no plano",
                     context, (int) shown_task.len, (const char *) shown_task.data,
                     (int) shown_date.len, (const char *) shown_date.data, (int) shown_block.len,
                     (const char *) shown_block.data);
    } else if (ok && agent) {
        ok = db_fail(arena, error,
                     "%s: a tarefa \"%.*s\" é do agente: só ele a conclui (concurseiro-conclusoes)",
                     context, (int) shown_task.len, (const char *) shown_task.data);
    } else if (ok && checkbox && amount > 1) {
        ok = db_fail(arena, error, "%s: a tarefa \"%.*s\" é uma caixa de marcar (0 ou 1, não %d)",
                     context, (int) shown_task.len, (const char *) shown_task.data, (int) amount);
    }
    if (ok) {
        // Sem linha = nada feito: a quantidade 0 apaga.
        Str8 texts[] = {date, block_key, task_key, at};
        ok = amount == 0 ? db_crono_write(db->conn, arena,
                                          "DELETE FROM crono_tarefa_feito_todos "
                                          "WHERE cargo = (SELECT cargo FROM v_escopo) "
                                          "AND data = ?1 AND bloco = ?2 AND tarefa = ?3",
                                          texts, 3, -1, context, error)
                         : db_crono_write(db->conn, arena,
                                          "INSERT INTO crono_tarefa_feito_todos (cargo, data, "
                                          "bloco, tarefa, quantidade, atualizado_em) VALUES "
                                          "((SELECT cargo FROM v_escopo), ?1, ?2, ?3, ?5, ?4) "
                                          "ON CONFLICT (cargo, data, bloco, tarefa) DO UPDATE SET "
                                          "quantidade = excluded.quantidade, "
                                          "atualizado_em = excluded.atualizado_em",
                                          texts, 4, amount, context, error);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}

bool db_set_crono_block_done(Db *db, Arena *arena, Str8 date, Str8 block_key, bool done, Str8 at,
                             Str8 note, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = done ? "erro ao concluir o bloco" : "erro ao reabrir o bloco";
    u64 note_chars = 0;
    for (u64 i = 0; i < note.len; i++) {
        note_chars += (note.data[i] & 0xC0u) != 0x80u; // os caracteres, não os bytes
    }
    if (done && (!utf8_is_valid(note) || note_chars > 300 || str8_trim(note).len != note.len)) {
        *error = S8("a nota da conclusão tem até 300 caracteres, em UTF-8, sem espaço nas pontas");
        return false;
    }
    if ((done && !db_crono_check_at(db->conn, arena, at, context, error)) ||
        !db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    bool extra = false;
    bool ok = db_find_crono_block(db->conn, arena, date, block_key, context, &extra, error);
    // Um bloco com itens conclui sozinho, pelos itens (migração 39): nem o agente o conclui.
    i64 items = 0;
    i64 finished = 0;
    if (ok) {
        sqlite3_stmt *stmt = db_prepare(db->conn, arena,
                                        "SELECT itens, feitos FROM crono_bloco_andamento "
                                        "WHERE data = ?1 AND bloco = ?2",
                                        context, error);
        ok = stmt != nullptr;
        if (ok) {
            db_bind_text(stmt, 1, date);
            db_bind_text(stmt, 2, block_key);
            int rc = sqlite3_step(stmt);
            if (rc == SQLITE_ROW) {
                items = sqlite3_column_int64(stmt, 0);
                finished = sqlite3_column_int64(stmt, 1);
            } else if (rc != SQLITE_DONE) {
                ok = db_fail_sqlite(db->conn, arena, rc, context, error);
            }
            sqlite3_finalize(stmt);
        }
    }
    if (ok && items > 0) {
        *error =
            str8_fmt(arena,
                     "o bloco \"%.*s\" de %.*s tem %lld %s (%lld %s) e conclui sozinho "
                     "quando todos terminam: o material estudado, a bateria respondida, a "
                     "discursiva corrigida, o simulado entregue, a nota revisada, o objetivo feito",
                     (int) block_key.len, (const char *) block_key.data, (int) date.len,
                     (const char *) date.data, (long long) items, items == 1 ? "item" : "itens",
                     (long long) finished, finished == 1 ? "feito" : "feitos");
        ok = false;
    }
    if (ok) {
        Str8 texts[] = {date, block_key, at, note};
        ok = done ? db_crono_write(db->conn, arena,
                                   "INSERT INTO crono_bloco_feito_todos (cargo, data, bloco, "
                                   "concluido_em, por, nota) VALUES ((SELECT cargo FROM "
                                   "v_escopo), ?1, ?2, ?3, 'agente', nullif(?4, '')) "
                                   "ON CONFLICT (cargo, data, bloco) DO UPDATE SET "
                                   "concluido_em = excluded.concluido_em, por = 'agente', "
                                   "nota = excluded.nota",
                                   texts, 4, -1, context, error)
                  : db_crono_write(db->conn, arena,
                                   "DELETE FROM crono_bloco_feito_todos WHERE cargo = (SELECT "
                                   "cargo FROM v_escopo) AND data = ?1 AND bloco = ?2",
                                   texts, 2, -1, context, error);
    }
    return db_crono_end_write(db->conn, arena, ok, context, error);
}
