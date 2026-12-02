// test_relatorio.inc — conferências do relatório de importação (db_last_import_report, db.h),
// comuns aos testes das importações: test_db.c, test_crono.c, test_material.c, test_notas.c e
// test_questoes.c o incluem depois de db.c e de test.h.

// `code` está na lista de db_import_codes?
[[maybe_unused]] static bool test_report_code_known(Str8 code)
{
    u32 count = 0;
    const Db_ImportCode *codes = db_import_codes(&count);
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(code, str8_cstr(codes[i].code))) {
            return true;
        }
    }
    return false;
}

// O texto de uma falha, como a importação o põe em `error`: "caminho: motivo", ou só o motivo.
[[maybe_unused]] static bool test_report_matches(Db_ImportFailure failure, Str8 error)
{
    if (failure.path.len == 0) {
        return str8_equal(error, failure.message);
    }
    return error.len == failure.path.len + 2 + failure.message.len &&
           str8_starts_with(error, failure.path) &&
           str8_equal(str8_substr(error, failure.path.len, failure.path.len + 2), S8(": ")) &&
           str8_equal(str8_skip(error, failure.path.len + 2), failure.message);
}

// Depois de uma importação recusada: ou a falha é do arquivo (o relatório traz as falhas, a
// primeira é `error`, todo código é conhecido e todo motivo tem texto, e nenhum objeto), ou não é
// (o relatório vazio, e `error` é uma falha do programa ou do banco, "erro ao ...").
[[maybe_unused]] static void test_report_refused(Db *db, Str8 error)
{
    Db_ImportReport report = db_last_import_report(db);
    CHECK_EQ_INT(report.object_count, 0);
    CHECK(report.failure_count <= DB_IMPORT_MAX_FAILURES);
    CHECK(!report.more_failures || report.failure_count == DB_IMPORT_MAX_FAILURES);
    if (report.failure_count == 0) {
        CHECK(str8_starts_with(error, S8("erro ao ")));
        if (!str8_starts_with(error, S8("erro ao "))) {
            fprintf(stderr, "    sem falha no relatório: \"%.*s\"\n", (int) error.len,
                    (const char *) error.data);
        }
        return;
    }
    CHECK_EQ_INT(db_last_failure(db), DB_FAILURE_DATA);
    CHECK(test_report_matches(report.failures[0], error));
    for (u32 i = 0; i < report.failure_count; i++) {
        Db_ImportFailure f = report.failures[i];
        CHECK(test_report_code_known(f.code));
        CHECK(f.message.len > 0);
        if (!test_report_code_known(f.code) || f.message.len == 0) {
            fprintf(stderr, "    falha %u: [%.*s] %.*s: %.*s\n", i, (int) f.code.len,
                    (const char *) f.code.data, (int) f.path.len, (const char *) f.path.data,
                    (int) f.message.len, (const char *) f.message.data);
        }
    }
}

// O código da primeira falha do relatório (vazio se não há).
[[maybe_unused]] static Str8 test_report_first_code(Db *db)
{
    Db_ImportReport report = db_last_import_report(db);
    return report.failure_count > 0 ? report.failures[0].code : (Str8) {};
}

// O resultado de `kind` `key` no relatório da última importação aceita; vazio se ele não está.
[[maybe_unused]] static Str8 test_report_outcome(Db *db, const char *kind, const char *key)
{
    Db_ImportReport report = db_last_import_report(db);
    for (u32 i = 0; i < report.object_count; i++) {
        Db_ImportObject o = report.objects[i];
        if (str8_equal(o.kind, str8_cstr(kind)) && str8_equal(o.key, str8_cstr(key))) {
            return o.outcome;
        }
    }
    return (Str8) {};
}

// Quantos objetos de `kind` com o resultado `outcome` (nullptr = qualquer um) o relatório tem.
[[maybe_unused]] static u32 test_report_count(Db *db, const char *kind, const char *outcome);

// Depois de uma importação aceita: nenhuma falha, e as contagens de `kind` no relatório batem com
// as do resumo (novos, alterados, iguais e apagados; os "ausente" do apagar não entram no resumo).
[[maybe_unused]] static void test_report_agrees(Db *db, const char *kind, u32 news, u32 changed,
                                                u32 same, u32 deleted)
{
    CHECK_EQ_INT(db_last_import_report(db).failure_count, 0);
    CHECK_EQ_INT(test_report_count(db, kind, "novo"), news);
    CHECK_EQ_INT(test_report_count(db, kind, "alterado"), changed);
    CHECK_EQ_INT(test_report_count(db, kind, "igual"), same);
    CHECK_EQ_INT(test_report_count(db, kind, "apagado"), deleted);
}

// Quantos objetos de `kind` com o resultado `outcome` (nullptr = qualquer um) o relatório tem.
[[maybe_unused]] static u32 test_report_count(Db *db, const char *kind, const char *outcome)
{
    Db_ImportReport report = db_last_import_report(db);
    u32 count = 0;
    for (u32 i = 0; i < report.object_count; i++) {
        Db_ImportObject o = report.objects[i];
        count += str8_equal(o.kind, str8_cstr(kind)) &&
                         (outcome == nullptr || str8_equal(o.outcome, str8_cstr(outcome)))
                     ? 1u
                     : 0u;
    }
    return count;
}

// O banco em `path` aberto pelo programa só até a versão `version` do esquema (as migrações
// seguintes rodam na próxima abertura comum): os testes das migrações antigas conferem que elas
// não mudam nada do que havia, sem as de depois, que mudam a forma das tabelas de propósito (o
// que a 18, vários editais, faz com um banco v17 está em test_db.c, test_open_v17_database).
[[maybe_unused]] static Db *test_open_at(Arena *arena, Str8 path, i64 version, Str8 *error)
{
    ASSERT(version >= 1 && version <= DB_SCHEMA_VERSION);
    return db_open_schema(arena, path, &(Db_OpenOptions) {.role = DB_ROLE_APP},
                          &(Db_Schema) {.migrations = DB_MIGRATIONS, .count = version}, nullptr,
                          error);
}

// O id da última linha do diário de mudanças.
[[maybe_unused]] static i64 test_journal_last(Db *db, Arena *arena)
{
    i64 id = -1;
    Str8 error = {};
    CHECK(db_last_change_id(db, arena, &id, &error));
    return id;
}

// As linhas do diário depois de `after`, uma por linha, como "ator|dominio|chave|acao" (o cargo e
// o detalhe, quem precisa lê da tabela).
[[maybe_unused]] static Str8 test_journal_since(Db *db, Arena *arena, i64 after)
{
    Db_ChangeList list = {};
    Str8 error = {};
    CHECK(db_load_changes(db, arena, after, DB_CHANGES_MAX, &list, &error));
    CHECK(!list.more);
    Str8List lines = {};
    for (u32 i = 0; i < list.count; i++) {
        Db_Change c = list.changes[i];
        Str8 actor = db_actor_name(c.actor);
        Str8 domain = db_domain_name(c.domain);
        str8_list_push(
            arena, &lines,
            str8_fmt(arena, "%.*s|%.*s|%.*s|%.*s", (int) actor.len, (const char *) actor.data,
                     (int) domain.len, (const char *) domain.data, (int) c.key.len,
                     (const char *) c.key.data, (int) c.action.len, (const char *) c.action.data));
    }
    return str8_list_join(arena, &lines, S8("\n"));
}

// Apaga as cópias automáticas de antes de migrar (db.c, db_backup) do banco de teste em `path`:
// ficam em <pasta dele>/backup/<nome>-v<versão>-<instante>.db, e sem isto cada rodada deixaria as
// suas na pasta temporária.
[[maybe_unused]] static void test_remove_backups(Arena *arena, Str8 path)
{
    Str8 dir = {};
    Str8 name = {};
    u8 separator = 0;
    db_path_split(path, &dir, &name, &separator);
    if (str8_ends_with(name, S8(".db"))) {
        name = str8_substr(name, 0, name.len - 3);
    }
    Str8 backup =
        str8_fmt(arena, "%.*s%cbackup", (int) dir.len, (const char *) dir.data, (char) separator);
    Str8List names = {};
    Str8 error = {};
    if (!file_list_dir(arena, backup, &names, &error)) {
        return; // sem a pasta: nenhuma cópia
    }
    Str8 prefix = str8_fmt(arena, "%.*s-v", (int) name.len, (const char *) name.data);
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        if (str8_starts_with(n->string, prefix)) {
            CHECK(file_delete(arena,
                              str8_fmt(arena, "%.*s%c%.*s", (int) backup.len,
                                       (const char *) backup.data, (char) separator,
                                       (int) n->string.len, (const char *) n->string.data),
                              &error));
        }
    }
}

// A versão em dia do esquema, como PRAGMA user_version a mostra.
[[maybe_unused]] static Str8 test_schema_text(Arena *arena)
{
    return str8_fmt(arena, "%lld", (long long) DB_SCHEMA_VERSION);
}
