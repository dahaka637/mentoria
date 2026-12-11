// db_cargo.c — o cargo ativo inteiro para a memória (db_load_cargo) e as escritas de progresso:
// marcações de concluído (db_set_done) e grupos abertos (db_set_open). Ver db.h.
//
// Também o estudo em voltas e partes (migrações 55 e 64): o que o agente marca de um tópico
// (db_set_topic_study).
//
// O banco é dado de fora (um agente pode editá-lo com o sqlite3): a leitura confere a forma da
// árvore, os números e o UTF-8 dos textos, e um banco inconsistente vira erro, nunca memória
// errada.

// Cabeçalho do cargo em uso (v_escopo: o ativo). Sem linha: não há cargo ativo. Chave NULL: o
// cargo sumiu.
static const char DB_SQL_CARGO[] =
    "SELECT a.cargo, c.chave, c.nome, e.orgao, e.numero, e.banca, e.prova_em, "
    "c.nota_minima_centesimos, "
    "(SELECT count(*) FROM item WHERE cargo = c.chave AND pai IS NULL), e.prova_confirmada "
    "FROM v_escopo AS a "
    "LEFT JOIN cargo AS c ON c.chave = a.cargo "
    "LEFT JOIN edital AS e ON e.chave = c.edital";

// A árvore do cargo ?1 em pré-ordem: pai antes dos filhos, irmãos na ordem do edital, até ?2
// níveis. caminho junta, nível a nível, a ordem com 5 dígitos e a chave terminada em espaço (que
// não existe em chave): irmãos com a mesma ordem, possíveis só num banco editado à mão, não
// misturam as subárvores. filhos é a contagem no banco, para conferir que a árvore veio inteira;
// depois vêm as voltas completas e a volta mais recente, com as partes feitas dela e o total
// (migração 64).
// CROSS JOIN fixa a ordem das junções (no SQLite, a tabela da esquerda fica por fora): cada
// passo busca só os filhos de um item pelo índice item_cargo, e cada item da árvore é lido pela
// chave. Sem isso o planejador varre todos os itens a cada passo (quadrático no tamanho).
static const char DB_SQL_ARVORE[] =
    "WITH RECURSIVE arvore (chave, nivel, caminho) AS ("
    "SELECT chave, 1, printf('%05d', ordem) || chave || ' ' FROM item "
    "WHERE cargo = ?1 AND pai IS NULL "
    "UNION ALL "
    "SELECT f.chave, a.nivel + 1, a.caminho || printf('%05d', f.ordem) || f.chave || ' ' "
    "FROM arvore AS a CROSS JOIN item AS f ON f.cargo = ?1 AND f.pai = a.chave "
    "WHERE a.nivel < ?2) "
    "SELECT a.nivel, i.chave, i.pai, i.nome, i.nota, i.icone, i.questoes, i.valor_centesimos, "
    "(SELECT count(*) FROM item AS f WHERE f.pai = i.chave), m.concluido_em, ab.aberto, "
    "coalesce(m.voltas, 0), (SELECT max(e.volta) FROM estudo AS e WHERE e.item = i.chave), "
    "(SELECT count(*) FROM estudo AS e WHERE e.item = i.chave AND e.volta = "
    "(SELECT max(x.volta) FROM estudo AS x WHERE x.item = i.chave)), "
    "(SELECT max(e.partes) FROM estudo AS e WHERE e.item = i.chave AND e.volta = "
    "(SELECT max(x.volta) FROM estudo AS x WHERE x.item = i.chave)) "
    "FROM arvore AS a "
    "CROSS JOIN item AS i ON i.chave = a.chave "
    "LEFT JOIN marcacao AS m ON m.item = i.chave "
    "LEFT JOIN abertura AS ab ON ab.item = i.chave "
    "ORDER BY a.caminho";

// Teto de filhos de um item (e de matérias de um cargo) aceito na leitura: a importação não passa
// de 5000 itens no total; o teto só impede que um banco adulterado peça memória sem fim.
#define DB_MAX_CHILDREN 100000

typedef struct Db_TreeSlot {
    Db_Item *item;
    u32 capacity; // filhos que o banco diz que o item tem
} Db_TreeSlot;

// Uma chave completa válida tem até 649 bytes (edital e cargo de 64, mais 8 níveis de até 64, com
// as barras; brain/API/conteudo/README.md) e sai inteira: cortada, ela apontaria para outra chave.
// Só uma maior que isso (banco adulterado) é cortada, e com "…".
#define DB_KEY_MAX_BYTES 649u

static bool db_fail_item(Arena *arena, const char *context, const char *reason, Str8 key,
                         Str8 *error)
{
    Str8 shown = str8_clip(key, DB_KEY_MAX_BYTES);
    return db_fail(arena, error, "%s: %s (item \"%.*s%s\")", context, reason, (int) shown.len,
                   (const char *) shown.data, shown.len < key.len ? "…" : "");
}

// Texto da coluna copiado para a arena; false quando não é UTF-8. NULL vira texto vazio.
static bool db_column_utf8(sqlite3_stmt *stmt, int column, Arena *arena, Str8 *out)
{
    Str8 text = db_column_view(stmt, column);
    if (!utf8_is_valid(text)) {
        return false;
    }
    *out = text.len > 0 ? str8_copy(arena, text) : (Str8) {};
    return true;
}

// O texto tem caractere de controle (C0, DEL ou C1; `text` é UTF-8 válido), que a importação
// recusa (padrao.controle em db_importar.sql): só um banco escrito por fora o traz, e nas linhas
// de texto da tela uma quebra de linha vazaria do cartão.
static bool db_text_has_control(Str8 text)
{
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c < 0x20 || c == 0x7F ||
            (c == 0xC2 && i + 1 < text.len && text.data[i + 1] <= 0x9F)) { // U+0080..U+009F
            return true;
        }
    }
    return false;
}

// Inteiro opcional da coluna: -1 quando NULL; false quando fora de [0, INT32_MAX].
static bool db_column_optional_i32(sqlite3_stmt *stmt, int column, i32 *out)
{
    if (sqlite3_column_type(stmt, column) == SQLITE_NULL) {
        *out = -1;
        return true;
    }
    i64 value = sqlite3_column_int64(stmt, column);
    if (value < 0 || value > INT32_MAX) {
        return false;
    }
    *out = (i32) value;
    return true;
}

// "AAAA-MM-DD" só com dígitos e hífens (o CHECK do esquema já garante uma data real).
static bool db_is_date_shape(Str8 text)
{
    if (text.len != 10) {
        return false;
    }
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        bool ok = (i == 4 || i == 7) ? c == '-' : (c >= '0' && c <= '9');
        if (!ok) {
            return false;
        }
    }
    return true;
}

// As voltas de uma subárvore (migração 64): a menor quantidade de voltas completas entre as folhas
// e a maior volta a que alguma chegou (completa ou em andamento). A recursão desce no máximo
// DB_MAX_LEVELS níveis.
static void db_item_reach(const Db_Item *item, u32 *least, u32 *most)
{
    if (item->child_count == 0) {
        *least = item->voltas;
        *most = MAX(item->voltas, item->volta_now);
        return;
    }
    u32 lo = UINT32_MAX;
    u32 hi = 0;
    for (u32 i = 0; i < item->child_count; i++) {
        u32 l = 0;
        u32 h = 0;
        db_item_reach(&item->children[i], &l, &h);
        lo = MIN(lo, l);
        hi = MAX(hi, h);
    }
    *least = lo == UINT32_MAX ? 0u : lo;
    *most = hi;
}

// A volta que as contas acompanham: a seguinte à que todas as folhas completaram, quando alguma
// já passou dela; senão a completada por todas (a 1ª, se nenhuma).
static u32 db_round(u32 least, u32 most) { return most > least ? least + 1u : MAX(least, 1u); }

// Folhas, com a volta `round` completa e com ela em andamento, na subárvore.
static void db_item_count_at(const Db_Item *item, u32 round, u32 *leaves, u32 *done, u32 *started)
{
    if (item->child_count == 0) {
        *leaves += 1u;
        *done += item->voltas >= round ? 1u : 0u;
        *started += item->voltas < round && item->volta_now == round ? 1u : 0u;
        return;
    }
    for (u32 i = 0; i < item->child_count; i++) {
        db_item_count_at(&item->children[i], round, leaves, done, started);
    }
}

// As contas de cada item da subárvore, cada uma na volta que ela acompanha.
static void db_item_count(Db_Item *item)
{
    u32 least = 0;
    u32 most = 0;
    db_item_reach(item, &least, &most);
    u32 round = db_round(least, most);
    item->round = (u8) round;
    item->times = (u8) least;
    item->leaf_count = 0;
    item->done_count = 0;
    item->started_count = 0;
    db_item_count_at(item, round, &item->leaf_count, &item->done_count, &item->started_count);
    for (u32 i = 0; i < item->child_count; i++) {
        db_item_count(&item->children[i]);
    }
}

void db_cargo_count(Db_Cargo *cargo)
{
    ASSERT(cargo != nullptr);
    u32 lo = UINT32_MAX;
    u32 hi = 0;
    for (u32 i = 0; i < cargo->materia_count; i++) {
        db_item_count(&cargo->materias[i]);
        u32 l = 0;
        u32 h = 0;
        db_item_reach(&cargo->materias[i], &l, &h);
        lo = MIN(lo, l);
        hi = MAX(hi, h);
    }
    u32 least = lo == UINT32_MAX ? 0u : lo;
    u32 round = db_round(least, hi);
    cargo->round = (u8) round;
    cargo->times = (u8) least;
    cargo->leaf_count = 0;
    cargo->done_count = 0;
    u32 started = 0;
    for (u32 i = 0; i < cargo->materia_count; i++) {
        db_item_count_at(&cargo->materias[i], round, &cargo->leaf_count, &cargo->done_count,
                         &started);
    }
}

// Preenche `item` com a linha atual de DB_SQL_ARVORE. `capacity` recebe a quantidade de filhos.
static bool db_read_item(sqlite3_stmt *stmt, Arena *arena, Arena *temp, Db_Item *item,
                         u32 *capacity, const char *context, Str8 *error)
{
    Str8 key = db_column_view(stmt, 1);
    if (!db_column_utf8(stmt, 1, arena, &item->key) ||
        !db_column_utf8(stmt, 3, arena, &item->name) ||
        !db_column_utf8(stmt, 4, arena, &item->note) ||
        !db_column_utf8(stmt, 5, arena, &item->icon)) {
        return db_fail_item(temp, context, "texto que não é UTF-8", key, error);
    }
    if (db_text_has_control(item->key) || db_text_has_control(item->name) ||
        db_text_has_control(item->note) || db_text_has_control(item->icon)) {
        return db_fail_item(temp, context, "texto com caractere de controle", key, error);
    }
    i64 children = sqlite3_column_int64(stmt, 8);
    if (!db_column_optional_i32(stmt, 6, &item->questions) ||
        !db_column_optional_i32(stmt, 7, &item->value_cents) || children < 0 ||
        children > DB_MAX_CHILDREN) {
        return db_fail_item(temp, context, "número fora da faixa", key, error);
    }
    *capacity = (u32) children;
    item->open = -1;
    if (children > 0) {
        item->children = PUSH_ARRAY(arena, Db_Item, children);
        if (sqlite3_column_type(stmt, 10) != SQLITE_NULL) {
            i64 open = sqlite3_column_int64(stmt, 10);
            if (open != 0 && open != 1) {
                return db_fail_item(temp, context, "valor de aberto inválido", key, error);
            }
            item->open = (i8) open;
        }
    } else if (sqlite3_column_type(stmt, 9) != SQLITE_NULL) {
        Str8 done_on = db_column_view(stmt, 9);
        if (!db_is_date_shape(done_on)) {
            return db_fail_item(temp, context, "data de conclusão inválida", key, error);
        }
        item->done = true;
        item->done_on = str8_copy(arena, done_on);
    }
    // As voltas e a mais recente, com as partes dela (o CHECK do esquema garante as faixas; um
    // banco escrito por fora pode não). A mais recente incompleta é a volta em andamento. O estudo
    // de um item que ganhou subitens numa reimportação fica guardado e é ignorado, como a marcação.
    i64 voltas = sqlite3_column_int64(stmt, 11);
    i64 last = sqlite3_column_int64(stmt, 12);
    i64 parts_done = sqlite3_column_int64(stmt, 13);
    i64 parts_total = sqlite3_column_int64(stmt, 14);
    if (last > 0 && children == 0) {
        if (voltas < 0 || voltas > last || last > DB_MAX_VOLTAS || parts_total < 1 ||
            parts_total > DB_MAX_PARTS || parts_done < 1 || parts_done > parts_total ||
            (voltas > 0) != item->done) {
            return db_fail_item(temp, context, "voltas estudadas inválidas", key, error);
        }
        item->voltas = (u8) voltas;
        if (parts_done < parts_total) {
            item->volta_now = (u8) last;
            item->parts_done = (u8) parts_done;
            item->parts_total = (u8) parts_total;
        }
    }
    return true;
}

// Monta a árvore do cargo `out->key` em `arena` (erros em `temp`). As linhas chegam em pré-ordem;
// `stack[d - 1]` é o último item lido no nível d, que recebe os filhos do nível d + 1. Um item
// sai da pilha quando chega outro no mesmo nível ou acima, e aí precisa estar com todos os
// filhos que o banco diz que ele tem.
static bool db_load_tree(sqlite3 *conn, Arena *arena, Arena *temp, Db_Cargo *out,
                         u32 materia_capacity, const char *context, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_ARVORE, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, out->key);
    db_bind_i64(stmt, 2, DB_MAX_LEVELS);

    Db_TreeSlot stack[DB_MAX_LEVELS] = {};
    u32 depth = 0;
    const char *inconsistent = "a árvore do cargo está inconsistente no banco";
    bool ok = true;
    int rc = SQLITE_ROW;
    while (ok && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        Str8 key = db_column_view(stmt, 1);
        i64 level = sqlite3_column_int64(stmt, 0);
        if (level < 1 || level > (i64) depth + 1 || level > DB_MAX_LEVELS) {
            ok = db_fail_item(temp, context, inconsistent, key, error);
            break;
        }
        for (u32 d = (u32) level; d <= depth; d++) {
            if (stack[d - 1].item->child_count != stack[d - 1].capacity) {
                ok = db_fail_item(temp, context, inconsistent, stack[d - 1].item->key, error);
                break;
            }
        }
        Db_Item *item = nullptr;
        if (!ok) {
            break;
        } else if (level == 1) {
            // Sem matérias, a lista nem existe (o analisador do clang-tidy não liga as duas
            // coisas).
            if (out->materias == nullptr || out->materia_count == materia_capacity) {
                ok = db_fail_item(temp, context, inconsistent, key, error);
                break;
            }
            item = &out->materias[out->materia_count++];
        } else {
            Db_Item *parent = stack[level - 2].item;
            if (!str8_equal(db_column_view(stmt, 2), parent->key) ||
                parent->child_count == stack[level - 2].capacity) {
                ok = db_fail_item(temp, context, inconsistent, key, error);
                break;
            }
            item = &parent->children[parent->child_count++];
        }
        u32 capacity = 0;
        ok = db_read_item(stmt, arena, temp, item, &capacity, context, error);
        stack[level - 1] = (Db_TreeSlot) {item, capacity};
        depth = (u32) level;
    }
    if (ok && rc != SQLITE_DONE) {
        ok = db_fail_sqlite(conn, temp, rc, context, error);
    }
    sqlite3_finalize(stmt);

    // O que ficou na pilha também precisa estar completo, e todas as matérias precisam ter vindo.
    for (u32 d = 1; ok && d <= depth; d++) {
        if (stack[d - 1].item->child_count != stack[d - 1].capacity) {
            ok = db_fail_item(temp, context, inconsistent, stack[d - 1].item->key, error);
        }
    }
    if (ok && out->materia_count != materia_capacity) {
        ok = db_fail(temp, error, "%s: %s", context, inconsistent);
    }
    return ok;
}

// Lê o cabeçalho e a árvore numa transação de leitura (um retrato só, mesmo com outro processo
// escrevendo). `found` false: não há cargo ativo.
static bool db_load_active(sqlite3 *conn, Arena *arena, Arena *temp, Db_Cargo *out, bool *found,
                           const char *context, Str8 *error)
{
    *found = false;
    sqlite3_stmt *stmt = db_prepare(conn, temp, DB_SQL_CARGO, context, error);
    if (stmt == nullptr) {
        return false;
    }
    int rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        bool ok = rc == SQLITE_DONE || db_fail_sqlite(conn, temp, rc, context, error);
        sqlite3_finalize(stmt);
        return ok; // SQLITE_DONE: nenhum cargo ativo
    }
    bool ok = true;
    i64 materias = sqlite3_column_int64(stmt, 8);
    if (sqlite3_column_type(stmt, 1) == SQLITE_NULL) {
        Str8 active = db_excerpt(db_column_view(stmt, 0));
        ok = db_fail(temp, error, "%s: o cargo ativo \"%.*s\" não existe no banco", context,
                     (int) active.len, (const char *) active.data);
    } else if (!db_column_utf8(stmt, 1, arena, &out->key) ||
               !db_column_utf8(stmt, 2, arena, &out->name) ||
               !db_column_utf8(stmt, 3, arena, &out->orgao) ||
               !db_column_utf8(stmt, 4, arena, &out->edital_numero) ||
               !db_column_utf8(stmt, 5, arena, &out->banca) ||
               !db_column_utf8(stmt, 6, arena, &out->prova_em)) {
        ok = db_fail_item(temp, context, "texto que não é UTF-8", db_column_view(stmt, 1), error);
    } else if (db_text_has_control(out->key) || db_text_has_control(out->name) ||
               db_text_has_control(out->orgao) || db_text_has_control(out->edital_numero) ||
               db_text_has_control(out->banca) || db_text_has_control(out->prova_em)) {
        ok = db_fail_item(temp, context, "texto com caractere de controle", out->key, error);
    } else if (!db_column_optional_i32(stmt, 7, &out->min_score_cents) || materias < 0 ||
               materias > DB_MAX_CHILDREN || (unsigned) sqlite3_column_int(stmt, 9) > 1u) {
        ok = db_fail_item(temp, context, "número fora da faixa", out->key, error);
    } else {
        out->prova_confirmada = sqlite3_column_int(stmt, 9) == 1;
    }
    sqlite3_finalize(stmt);
    if (!ok) {
        return false;
    }
    *found = true;
    if (materias > 0) {
        out->materias = PUSH_ARRAY(arena, Db_Item, materias);
    }
    if (!db_load_tree(conn, arena, temp, out, (u32) materias, context, error)) {
        return false;
    }
    db_cargo_count(out);
    return true;
}

bool db_load_cargo(Db *db, Arena *arena, Db_Cargo *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    db_call_begin(db, error);
    *out = (Db_Cargo) {};
    const char *context = "erro ao ler o edital do banco";
    // Em falha, a arena volta aonde estava e recebe só a mensagem (montada no rascunho).
    u64 start = arena_pos(arena);
    TempArena scratch = scratch_begin(&arena, 1);
    Str8 message = {};
    bool found = false;
    bool ok = db_exec(db->conn, scratch.arena, "BEGIN", context, &message) &&
              db_load_active(db->conn, arena, scratch.arena, out, &found, context, &message);
    db_rollback(db->conn); // encerra a transação de leitura
    if (!ok) {
        // Nada aqui vem de quem chama: a falha que não é do SQLite é um banco inconsistente.
        if (db->failure == DB_FAILURE_DATA) {
            db->failure = DB_FAILURE_DATABASE;
        }
        arena_pop_to(arena, start);
        *out = (Db_Cargo) {};
        *error = str8_copy(arena, message);
    }
    scratch_end(scratch);
    return ok && found;
}

// ---- Escritas de progresso -------------------------------------------------------------------

typedef enum : u8 {
    DB_ITEM_MISSING,     // a chave não existe
    DB_ITEM_OTHER_CARGO, // existe, mas em outro cargo
    DB_ITEM_LEAF,        // do cargo ativo, sem filhos (marcável)
    DB_ITEM_GROUP,       // do cargo ativo, com filhos
} Db_ItemKind;

// (é do cargo ativo, tem filhos) da chave ?1; nenhuma linha quando ela não existe.
static const char DB_SQL_ITEM_KIND[] = "SELECT i.cargo IS (SELECT cargo FROM v_escopo), "
                                       "EXISTS (SELECT 1 FROM item AS f WHERE f.pai = i.chave) "
                                       "FROM item AS i WHERE i.chave = ?1";

static bool db_item_kind(sqlite3 *conn, sqlite3_stmt *stmt, Arena *arena, Str8 key,
                         const char *context, Db_ItemKind *kind, Str8 *error)
{
    if (key.len == 0 || key.len > DB_MAX_KEY_BYTES) {
        *kind = DB_ITEM_MISSING; // nenhuma chave do banco tem esse tamanho
        return true;
    }
    sqlite3_reset(stmt);
    db_bind_text(stmt, 1, key);
    int rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        bool active = sqlite3_column_int(stmt, 0) == 1;
        bool group = sqlite3_column_int(stmt, 1) == 1;
        *kind = !active ? DB_ITEM_OTHER_CARGO : group ? DB_ITEM_GROUP : DB_ITEM_LEAF;
    } else if (rc == SQLITE_DONE) {
        *kind = DB_ITEM_MISSING;
    } else {
        return db_fail_sqlite(conn, arena, rc, context, error);
    }
    sqlite3_reset(stmt);
    return true;
}

// Erro para uma chave que não é do tipo pedido (`wanted`: DB_ITEM_LEAF ou DB_ITEM_GROUP).
static bool db_fail_kind(Arena *arena, const char *context, Str8 key, Db_ItemKind kind,
                         Db_ItemKind wanted, Str8 *error)
{
    const char *reason = "a chave não existe no banco";
    if (kind == DB_ITEM_OTHER_CARGO) {
        reason = "o item não é do cargo ativo";
    } else if (kind == DB_ITEM_GROUP && wanted == DB_ITEM_LEAF) {
        reason = "o item tem subitens e não é marcável";
    } else if (kind == DB_ITEM_LEAF && wanted == DB_ITEM_GROUP) {
        reason = "o item não tem subitens";
    }
    return db_fail_item(arena, context, reason, key, error);
}

// O estudo que o agente marca e desmarca (migração 64): ?1 o tópico, ?2 a volta, ?3 a parte, ?4 o
// total, ?5 a data. O tópico que ele toca passa a ser dele (as marcas do plano nele viram do
// agente, `plano` = 0). Marcar tira a desmarcação guardada; desmarcar a guarda, e o plano não o
// marca de novo pelas conclusões de blocos até ela.
#define DB_SQL_AGENT_OWNS    "UPDATE estudo SET plano = 0 WHERE item = ?1"
#define DB_SQL_UNDONE_FORGET "DELETE FROM estudo_desmarcado WHERE item = ?1"
#define DB_SQL_UNDONE_KEEP                                             \
    ("INSERT INTO estudo_desmarcado (item, em) "                       \
     "VALUES (?1, strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime')) " \
     "ON CONFLICT (item) DO UPDATE SET em = excluded.em")

// A volta inteira: as partes que faltam dela (sem partes, a parte 1 de 1), com a data. O tópico
// inteiro já marcado fica com a data nova; as partes já marcadas, com as delas.
static const char *const DB_SQL_VOLTA_DONE[] = {
    ("WITH RECURSIVE n (k) AS (SELECT 1 UNION ALL SELECT k + 1 FROM n WHERE k < 20) "
     "INSERT INTO estudo (item, volta, parte, partes, concluido_em) "
     "SELECT ?1, ?2, n.k, t.total, ?5 FROM n, "
     "(SELECT coalesce(max(partes), 1) AS total FROM estudo WHERE item = ?1 AND volta = ?2) AS t "
     "WHERE n.k <= t.total "
     "ON CONFLICT (item, volta, parte) DO UPDATE SET concluido_em = excluded.concluido_em "
     "WHERE estudo.partes = 1"),
    DB_SQL_AGENT_OWNS,
    DB_SQL_UNDONE_FORGET,
};
// Uma parte: a volta refeita em outro número de partes leva as já marcadas para o total novo (as
// que passam dele saem); com todas, a volta fica completa (a visão marcacao a conta).
static const char *const DB_SQL_PART_DONE[] = {
    "DELETE FROM estudo WHERE item = ?1 AND volta = ?2 AND parte > ?4",
    "UPDATE estudo SET partes = ?4 WHERE item = ?1 AND volta = ?2 AND partes <> ?4",
    ("INSERT INTO estudo (item, volta, parte, partes, concluido_em) VALUES (?1, ?2, ?3, ?4, ?5) "
     "ON CONFLICT (item, volta, parte) DO UPDATE SET concluido_em = excluded.concluido_em"),
    DB_SQL_AGENT_OWNS,
    DB_SQL_UNDONE_FORGET,
};
// Desmarcar: a volta ?2 (0: todas) e a parte ?3 dela (0: a volta inteira).
static const char *const DB_SQL_STUDY_UNDONE[] = {
    "DELETE FROM estudo WHERE item = ?1 AND (?2 = 0 OR volta = ?2) AND (?3 = 0 OR parte = ?3)",
    DB_SQL_AGENT_OWNS,
    DB_SQL_UNDONE_KEEP,
};
// A volta de uma marca sem volta dita: a em andamento (a mais recente, incompleta); sem ela, a 1ª.
static const char DB_SQL_VOLTA_NOW[] =
    "SELECT coalesce((SELECT volta FROM estudo WHERE item = ?1 GROUP BY volta "
    "HAVING count(*) < max(partes) ORDER BY volta DESC LIMIT 1), 1)";
// A volta de uma parte desmarcada sem volta dita: a mais recente que tem a parte.
static const char DB_SQL_VOLTA_OF_PART[] =
    "SELECT coalesce(max(volta), 0) FROM estudo WHERE item = ?1 AND parte = ?2";

// Roda `steps` para o tópico `key`, com a volta, a parte, o total e a data nos parâmetros ?2 a ?5
// (cada instrução liga os que usa).
static bool db_study_steps(sqlite3 *conn, Arena *arena, const char *const *steps, u32 count,
                           Str8 key, i64 volta, i64 part, i64 parts, Str8 date, const char *context,
                           Str8 *error)
{
    bool ok = true;
    for (u32 step = 0; ok && step < count; step++) {
        sqlite3_stmt *write = db_prepare(conn, arena, steps[step], context, error);
        ok = write != nullptr;
        if (ok) {
            int params = sqlite3_bind_parameter_count(write);
            db_bind_text(write, 1, key);
            if (params >= 2) {
                db_bind_i64(write, 2, volta);
            }
            if (params >= 3) {
                db_bind_i64(write, 3, part);
            }
            if (params >= 4) {
                db_bind_i64(write, 4, parts);
            }
            if (params >= 5) {
                db_bind_text(write, 5, date);
            }
            int rc = sqlite3_step(write);
            ok = rc == SQLITE_DONE || db_fail_sqlite(conn, arena, rc, context, error);
        }
        sqlite3_finalize(write);
    }
    return ok;
}

// Um inteiro de `sql` com ?1 = `key` e ?2 = `value`.
static bool db_study_scalar(sqlite3 *conn, Arena *arena, const char *sql, Str8 key, i64 value,
                            i64 *out, const char *context, Str8 *error)
{
    sqlite3_stmt *stmt = db_prepare(conn, arena, sql, context, error);
    if (stmt == nullptr) {
        return false;
    }
    db_bind_text(stmt, 1, key);
    if (sqlite3_bind_parameter_count(stmt) >= 2) {
        db_bind_i64(stmt, 2, value);
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW || db_fail_sqlite(conn, arena, rc, context, error);
    if (rc == SQLITE_ROW) {
        *out = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return ok;
}

// A data de uma marcação, conferida.
static bool db_study_date(sqlite3 *conn, Arena *arena, Str8 date, const char *context, Str8 *error)
{
    bool valid = false;
    if (!db_is_valid_time(conn, arena, date, false, context, &valid, error)) {
        return false;
    }
    if (!valid) {
        Str8 bad = db_excerpt(date);
        return db_fail(arena, error, "%s: \"%.*s\" não é uma data (AAAA-MM-DD)", context,
                       (int) bad.len, (const char *) bad.data);
    }
    return true;
}

bool db_set_done(Db *db, Arena *arena, const Str8 *item_keys, u32 count, bool done, Str8 date,
                 Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    ASSERT(count == 0 || item_keys != nullptr);
    db_call_begin(db, error);
    const char *context = done ? "erro ao marcar como concluído" : "erro ao desmarcar";
    if (count == 0) {
        return true;
    }
    if (done && !db_study_date(db->conn, arena, date, context, error)) {
        return false;
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    // Todas as chaves são conferidas antes da primeira escrita: uma ruim recusa o lote inteiro.
    sqlite3_stmt *check = db_prepare(db->conn, arena, DB_SQL_ITEM_KIND, context, error);
    bool ok = check != nullptr;
    for (u32 i = 0; ok && i < count; i++) {
        Db_ItemKind kind = DB_ITEM_MISSING;
        ok = db_item_kind(db->conn, check, arena, item_keys[i], context, &kind, error);
        if (ok && kind != DB_ITEM_LEAF) {
            ok = db_fail_kind(arena, context, item_keys[i], kind, DB_ITEM_LEAF, error);
        }
    }
    sqlite3_finalize(check);
    for (u32 i = 0; ok && i < count; i++) {
        i64 volta = 0;
        ok = done ? db_study_scalar(db->conn, arena, DB_SQL_VOLTA_NOW, item_keys[i], 0, &volta,
                                    context, error) &&
                        db_study_steps(db->conn, arena, DB_SQL_VOLTA_DONE,
                                       ARRAY_COUNT(DB_SQL_VOLTA_DONE), item_keys[i], volta, 0, 0,
                                       date, context, error)
                  : db_study_steps(db->conn, arena, DB_SQL_STUDY_UNDONE,
                                   ARRAY_COUNT(DB_SQL_STUDY_UNDONE), item_keys[i], 0, 0, 0, date,
                                   context, error);
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

bool db_set_topic_study(Db *db, Arena *arena, Str8 item_key, i32 volta, i32 part, i32 parts,
                        bool done, Str8 date, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = done ? (part > 0 ? "erro ao marcar a parte" : "erro ao marcar a volta")
                               : "erro ao desmarcar";
    if (volta < 0 || volta > (i32) DB_MAX_VOLTAS) {
        return db_fail(arena, error, "%s: a volta %d está fora da faixa (1 a %u)", context,
                       (int) volta, DB_MAX_VOLTAS);
    }
    bool range = done ? part == 0 || (parts >= 2 && parts <= (i32) DB_MAX_PARTS && part >= 1 &&
                                      part <= parts)
                      : part >= 0 && part <= (i32) DB_MAX_PARTS;
    if (!range) {
        return done ? db_fail(arena, error,
                              "%s: a parte %d de %d está fora da faixa (de 2 a %u "
                              "partes, a parte de 1 ao total)",
                              context, (int) part, (int) parts, DB_MAX_PARTS)
                    : db_fail(arena, error, "%s: a parte %d está fora da faixa (1 a %u)", context,
                              (int) part, DB_MAX_PARTS);
    }
    if (done && !db_study_date(db->conn, arena, date, context, error)) {
        return false;
    }
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *check = db_prepare(db->conn, arena, DB_SQL_ITEM_KIND, context, error);
    Db_ItemKind kind = DB_ITEM_MISSING;
    bool ok =
        check != nullptr && db_item_kind(db->conn, check, arena, item_key, context, &kind, error);
    sqlite3_finalize(check);
    if (ok && kind != DB_ITEM_LEAF) {
        ok = db_fail_kind(arena, context, item_key, kind, DB_ITEM_LEAF, error);
    }
    i64 v = volta;
    if (ok && v == 0 && done) {
        ok = db_study_scalar(db->conn, arena, DB_SQL_VOLTA_NOW, item_key, 0, &v, context, error);
    } else if (ok && v == 0 && part > 0) {
        ok = db_study_scalar(db->conn, arena, DB_SQL_VOLTA_OF_PART, item_key, part, &v, context,
                             error);
    }
    if (ok) {
        if (!done) {
            ok = db_study_steps(db->conn, arena, DB_SQL_STUDY_UNDONE,
                                ARRAY_COUNT(DB_SQL_STUDY_UNDONE), item_key, v, part, 0, date,
                                context, error);
        } else if (part > 0) {
            ok = db_study_steps(db->conn, arena, DB_SQL_PART_DONE, ARRAY_COUNT(DB_SQL_PART_DONE),
                                item_key, v, part, parts, date, context, error);
        } else {
            ok = db_study_steps(db->conn, arena, DB_SQL_VOLTA_DONE, ARRAY_COUNT(DB_SQL_VOLTA_DONE),
                                item_key, v, 0, 0, date, context, error);
        }
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}

bool db_set_open(Db *db, Arena *arena, Str8 item_key, bool open, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && error != nullptr);
    db_call_begin(db, error);
    const char *context = "erro ao gravar o grupo aberto";
    if (!db_begin_write(db->conn, arena, context, error)) {
        return false;
    }
    sqlite3_stmt *check = db_prepare(db->conn, arena, DB_SQL_ITEM_KIND, context, error);
    Db_ItemKind kind = DB_ITEM_MISSING;
    bool ok =
        check != nullptr && db_item_kind(db->conn, check, arena, item_key, context, &kind, error);
    sqlite3_finalize(check);
    if (ok && kind != DB_ITEM_GROUP) {
        ok = db_fail_kind(arena, context, item_key, kind, DB_ITEM_GROUP, error);
    }
    sqlite3_stmt *write =
        ok ? db_prepare(db->conn, arena,
                        "INSERT INTO abertura (item, aberto) VALUES (?1, ?2) "
                        "ON CONFLICT (item) DO UPDATE SET aberto = excluded.aberto",
                        context, error)
           : nullptr;
    if (write != nullptr) {
        db_bind_text(write, 1, item_key);
        db_bind_i64(write, 2, open ? 1 : 0);
        int rc = sqlite3_step(write);
        ok = rc == SQLITE_DONE || db_fail_sqlite(db->conn, arena, rc, context, error);
        sqlite3_finalize(write);
    } else {
        ok = false;
    }
    if (!ok) {
        db_rollback(db->conn);
        return false;
    }
    return db_commit(db->conn, arena, context, error);
}
