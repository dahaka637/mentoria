// agente.c — a ferramenta dos agentes de IA (mentoria-agente): a leitura da linha de comando, o
// despacho pela tabela de operações (agente_ops.c) e a conexão com o banco. Unidade de compilação
// que inclui os outros arquivos da pasta; o main (platform_agente.c) e os testes chamam agente_run.
//
// Cada chamada: lê os argumentos contra a tabela, abre o banco como ferramenta (DB_ROLE_TOOL:
// espera até 10 s pela trava e grava como "agente"), escolhe o edital (--edital), roda a operação e
// devolve o código de saída. As leituras rodam numa transação de leitura só (a revisão, o total e a
// página saem do mesmo retrato do banco); as escritas, cada uma na sua transação, pelos caminhos
// validados da biblioteca de dados.

#include "agente/agente.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static i32 ag_param_index(const Ag_Op *op, Str8 name);
static bool ag_parse_i64(Str8 text, i64 *value);
static bool ag_date_ok(Str8 text);
static int ag_run_op(Ag_Ctx *ctx, const Ag_Op *op, int argc, char *argv[], int first);
static int ag_open_db(Ag_Ctx *ctx);

#include "agente/agente_saida.c"
#include "agente/agente_leitura.c"
#include "agente/agente_ops.c"
#include "agente/agente_consultas.c"
#include "agente/agente_escrita.c"
#include "agente/agente_realocar.c"
#include "agente/agente_notificacoes.c"
#include "agente/agente_assistente.c"
#include "agente/agente_material.c"
#include "agente/agente_manutencao.c"
#include "agente/agente_mcp.c"

// ---- Argumentos ---------------------------------------------------------------------------------

static i32 ag_param_index(const Ag_Op *op, Str8 name)
{
    for (u32 i = 0; i < op->param_count; i++) {
        if (str8_equal(name, str8_cstr(op->params[i].name))) {
            return (i32) i;
        }
    }
    return -1;
}

Str8 ag_arg(const Ag_Ctx *ctx, const char *name)
{
    i32 i = ag_param_index(ctx->op, str8_cstr(name));
    return i >= 0 && ctx->args.has[i] ? ctx->args.values[i] : (Str8) {};
}

bool ag_has(const Ag_Ctx *ctx, const char *name)
{
    i32 i = ag_param_index(ctx->op, str8_cstr(name));
    return i >= 0 && ctx->args.has[i];
}

static bool ag_parse_i64(Str8 text, i64 *value)
{
    if (text.len == 0 || text.len > 18) {
        return false;
    }
    i64 v = 0;
    u64 i = text.data[0] == '-' ? 1 : 0;
    if (i == text.len) {
        return false;
    }
    for (; i < text.len; i++) {
        if (text.data[i] < '0' || text.data[i] > '9') {
            return false;
        }
        v = v * 10 + (text.data[i] - '0');
    }
    *value = text.data[0] == '-' ? -v : v;
    return true;
}

// "AAAA-MM-DD" com mês e dia possíveis (o banco confere o calendário de verdade nas escritas).
static bool ag_date_ok(Str8 text)
{
    if (text.len != 10 || text.data[4] != '-' || text.data[7] != '-') {
        return false;
    }
    for (u64 i = 0; i < 10; i++) {
        if (i != 4 && i != 7 && (text.data[i] < '0' || text.data[i] > '9')) {
            return false;
        }
    }
    i64 month = (text.data[5] - '0') * 10 + (text.data[6] - '0');
    i64 day = (text.data[8] - '0') * 10 + (text.data[9] - '0');
    return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

static bool ag_enum_has(const char *values, Str8 value)
{
    Str8 rest = str8_cstr(values);
    while (true) {
        u64 bar = ag_find(rest, S8("|"));
        Str8 one = bar == UINT64_MAX ? rest : str8_prefix(rest, bar);
        if (str8_equal(one, value)) {
            return true;
        }
        if (bar == UINT64_MAX) {
            return false;
        }
        rest = str8_skip(rest, bar + 1);
    }
}

// Lê as opções e os posicionais de argv[first..] contra a operação. false com o motivo (uso).
static bool ag_parse(Ag_Ctx *ctx, int argc, char *argv[], int first, Str8 *error)
{
    Ag_Args *a = &ctx->args;
    const Ag_Op *op = ctx->op;
    a->limit = AG_LIMIT_DEFAULT;
    for (int i = first; i < argc; i++) {
        Str8 token = str8_cstr(argv[i]);
        bool option = token.len > 2 && token.data[0] == '-' && token.data[1] == '-';
        if (!option) {
            if (a->positional_count >= AG_MAX_POS) {
                *error = S8("argumentos demais");
                return false;
            }
            a->positional[a->positional_count++] = token;
            continue;
        }
        Str8 name = str8_skip(token, 2);
        i32 index = ag_param_index(op, name);
        bool global = str8_equal(name, S8("banco")) || str8_equal(name, S8("edital")) ||
                      str8_equal(name, S8("limite")) || str8_equal(name, S8("depois")) ||
                      str8_equal(name, S8("campos")) || str8_equal(name, S8("formato")) ||
                      str8_equal(name, S8("revisao"));
        if (index < 0 && !global) {
            *error = str8_fmt(ctx->arena, "opção desconhecida: --%.*s (veja: ajuda %s)",
                              (int) name.len, (const char *) name.data, op->name);
            return false;
        }
        bool flag = index >= 0 && op->params[index].kind == AG_P_FLAG;
        Str8 value = {};
        if (!flag) {
            if (i + 1 >= argc) {
                *error = str8_fmt(ctx->arena, "falta o valor de --%.*s", (int) name.len,
                                  (const char *) name.data);
                return false;
            }
            value = str8_cstr(argv[++i]);
        }
        if (index >= 0) {
            const Ag_Param *p = &op->params[index];
            i64 n = 0;
            bool ok = true;
            switch (p->kind) {
            case AG_P_INT:
                ok = ag_parse_i64(value, &n);
                break;
            case AG_P_DATE:
                ok = ag_date_ok(value);
                break;
            case AG_P_ENUM:
                ok = ag_enum_has(p->values, value);
                break;
            case AG_P_SIMNAO:
                ok = str8_equal(value, S8("sim")) || str8_equal(value, S8("nao"));
                break;
            case AG_P_STR:
                ok = value.len > 0 && utf8_is_valid(value);
                break;
            case AG_P_FLAG:
                break;
            }
            if (!ok) {
                *error =
                    str8_fmt(ctx->arena, "--%.*s: valor inválido \"%.*s\" (%s)", (int) name.len,
                             (const char *) name.data, (int) value.len, (const char *) value.data,
                             p->kind == AG_P_INT      ? "um número inteiro"
                             : p->kind == AG_P_DATE   ? "uma data AAAA-MM-DD"
                             : p->kind == AG_P_SIMNAO ? "sim ou nao"
                             : p->kind == AG_P_ENUM   ? p->values
                                                      : "texto não vazio");
                return false;
            }
            a->has[index] = true;
            a->values[index] = value;
            continue;
        }
        if (str8_equal(name, S8("banco"))) {
            a->db_path = value;
        } else if (str8_equal(name, S8("edital"))) {
            a->edital = value;
        } else if (str8_equal(name, S8("depois"))) {
            a->after = value;
        } else if (str8_equal(name, S8("campos"))) {
            a->fields = value;
        } else if (str8_equal(name, S8("formato"))) {
            if (!str8_equal(value, S8("json")) && !str8_equal(value, S8("jsonl"))) {
                *error = S8("--formato: json ou jsonl");
                return false;
            }
            a->jsonl = str8_equal(value, S8("jsonl"));
        } else {
            i64 n = 0;
            bool is_limit = str8_equal(name, S8("limite"));
            if (!ag_parse_i64(value, &n) || n < (is_limit ? 1 : 0) ||
                (is_limit && n > (i64) AG_LIMIT_MAX)) {
                *error = str8_fmt(
                    ctx->arena, "--%.*s: %s", (int) name.len, (const char *) name.data,
                    is_limit ? "um número de 1 a 1000" : "um número inteiro (o id do diário)");
                return false;
            }
            if (is_limit) {
                a->limit = (u32) n;
            } else {
                a->revision = n;
                a->has_revision = true;
            }
        }
    }
    for (u32 i = 0; i < op->param_count; i++) {
        if (op->params[i].required && !a->has[i]) {
            *error =
                str8_fmt(ctx->arena, "falta --%s (veja: ajuda %s)", op->params[i].name, op->name);
            return false;
        }
    }
    if (a->positional_count < op->positional_min || a->positional_count > op->positional_max) {
        *error = str8_fmt(
            ctx->arena, "%s: %s (veja: ajuda %s)",
            a->positional_count < op->positional_min ? "falta argumento" : "argumentos demais",
            op->positional != nullptr ? op->positional : "nenhum argumento é esperado", op->name);
        return false;
    }
    return true;
}

// ---- Consultas do contexto ----------------------------------------------------------------------

bool ag_select(Ag_Ctx *ctx, const char *sql, const Db_Arg *args, u32 arg_count, Db_Table *out,
               Str8 *err)
{
    return db_select(ctx->db, ctx->arena, str8_cstr(sql), args, arg_count, UINT32_MAX, MB(64), out,
                     err);
}

Str8 ag_scalar(Ag_Ctx *ctx, const char *sql, const Db_Arg *args, u32 arg_count)
{
    Db_Table t = {};
    Str8 err = {};
    if (!ag_select(ctx, sql, args, arg_count, &t, &err) || t.row_count == 0 ||
        t.column_count == 0) {
        return (Str8) {};
    }
    return t.cells[0].text;
}

// ---- Relógio ------------------------------------------------------------------------------------

// O instante local para a ferramenta (o relógio do sistema; os testes trocam por um fixo).
[[maybe_unused]] static Str8 ag_system_now(Arena *arena) // o main (platform_agente.c) usa
{
    time_t t = time(nullptr);
    struct tm local = {};
#ifdef _WIN32
    if (localtime_s(&local, &t) != 0) {
        return (Str8) {};
    }
#else
    if (localtime_r(&t, &local) == nullptr) {
        return (Str8) {};
    }
#endif
    return str8_fmt(arena, "%04d-%02d-%02d %02d:%02d:%02d", local.tm_year + 1900, local.tm_mon + 1,
                    local.tm_mday, local.tm_hour, local.tm_min, MIN(local.tm_sec, 59));
}

// ---- Despacho -----------------------------------------------------------------------------------

const Ag_Op *ag_find_op(Str8 name)
{
    u32 count = 0;
    const Ag_Op *ops = ag_ops(&count);
    for (u32 i = 0; i < count; i++) {
        if (str8_equal(name, str8_cstr(ops[i].name))) {
            return &ops[i];
        }
    }
    return nullptr;
}

static bool ag_op_needs_db(const Ag_Op *op, const Ag_Ctx *ctx)
{
    if (strcmp(op->name, "operacoes") == 0 || strcmp(op->name, "ajuda") == 0 ||
        strcmp(op->name, "mcp") == 0) {
        return false;
    }
    if (strcmp(op->name, "esquema") == 0) {
        i32 i = ag_param_index(op, S8("visoes"));
        return i >= 0 && ctx->args.has[i];
    }
    return true;
}

// Verifica a escrita condicional (--revisao N): conflito se o diário tem linhas depois de N.
static bool ag_revision_conflict(Ag_Ctx *ctx)
{
    if (!ctx->args.has_revision || ctx->op->class == AG_LEITURA) {
        return false;
    }
    Db_Arg arg = {.kind = DB_CELL_INT, .i = ctx->args.revision};
    Str8 count =
        ag_scalar(ctx, "SELECT count(*) FROM mudanca WHERE id > ?1 AND ator <> 'agente'", &arg, 1);
    return !str8_equal(count, S8("0"));
}

static int ag_open_db(Ag_Ctx *ctx)
{
    Str8 path = ctx->args.db_path;
    if (path.len == 0) {
        path = ctx->io->default_db(ctx->io->user, ctx->arena);
    }
    if (path.len == 0) {
        return ag_emit_error(ctx, AG_BANCO,
                             S8("não achei a pasta de dados do usuário: passe --banco ARQUIVO"),
                             (Str8) {});
    }
    ctx->db_path = path;
    Db_Failure failure = DB_FAILURE_DATA;
    Str8 error = {};
    Db_OpenOptions options = {.role = DB_ROLE_TOOL};
    ctx->db = db_open_with(ctx->arena, path, &options, &failure, &error);
    if (ctx->db == nullptr) {
        return ag_emit_error(
            ctx, failure == DB_FAILURE_BUSY ? AG_OCUPADO : AG_BANCO,
            str8_fmt(ctx->arena, "%.*s", (int) error.len, (const char *) error.data), (Str8) {});
    }
    return AG_OK;
}

static int ag_select_edital(Ag_Ctx *ctx)
{
    Str8 error = {};
    if (ctx->args.edital.len > 0) {
        Db_Arg arg = {.kind = DB_CELL_TEXT, .s = ctx->args.edital};
        Str8 found = ag_scalar(ctx, "SELECT count(*) FROM cargo WHERE chave = ?1", &arg, 1);
        if (!str8_equal(found, S8("1"))) {
            return ag_emit_error(
                ctx, AG_NAO_ENCONTRADO,
                str8_fmt(ctx->arena, "o edital \"%.*s\" não foi importado (veja: editais)",
                         (int) ctx->args.edital.len, (const char *) ctx->args.edital.data),
                (Str8) {});
        }
        if (!db_use_cargo(ctx->db, ctx->arena, ctx->args.edital, &error)) {
            return ag_emit_db_error(ctx, error);
        }
    }
    return AG_OK;
}

// Roda `op` com as opções de argv[first..]: lê os argumentos, abre o banco (se o contexto ainda não
// tem um: o servidor MCP mantém o seu), escolhe o edital, roda a operação e fecha o que abriu.
static int ag_run_op(Ag_Ctx *ctx, const Ag_Op *op, int argc, char *argv[], int first)
{
    Arena *arena = ctx->arena;
    Ag_Io *io = ctx->io;
    ctx->op = op;
    Str8 error = {};
    if (!ag_parse(ctx, argc, argv, first, &error)) {
        io->write_err(io->user, str8_fmt(arena, "mentoria-agente: %.*s\n", (int) error.len,
                                         (const char *) error.data));
        return ag_emit_error(ctx, AG_USO, error, (Str8) {});
    }
    ctx->now = io->now(io->user, arena);
    if (!ag_op_needs_db(op, ctx)) {
        return op->run(ctx);
    }
    bool own_db = ctx->db == nullptr;
    int code = own_db ? ag_open_db(ctx) : AG_OK;
    if (code != AG_OK) {
        return code;
    }
    if (strcmp(op->name, "editais") != 0) {
        code = ag_select_edital(ctx);
    }
    bool reading = op->class == AG_LEITURA && !op->own_txn;
    if (code == AG_OK && reading && !db_read_begin(ctx->db, arena, &error)) {
        code = ag_emit_db_error(ctx, error);
    }
    if (code == AG_OK) {
        // A primeira leitura da transação fixa o retrato: a revisão e o cargo saem dele.
        Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
        i64 id = 0;
        ctx->revision = ag_parse_i64(rev, &id) ? id : 0;
        ctx->cargo = ag_scalar(ctx, "SELECT cargo FROM v_escopo", nullptr, 0);
    }
    if (code == AG_OK && op->class != AG_LEITURA && ag_revision_conflict(ctx)) {
        code = ag_emit_error(ctx, AG_CONFLITO,
                             S8("o banco mudou depois da revisão informada: leia de novo e refaça "
                                "a escrita"),
                             (Str8) {});
    }
    if (code == AG_OK && op->class != AG_LEITURA && ctx->args.has_revision) {
        // A conferência de cima é a rápida; a que vale é a da transação de escrita, com a trava.
        db_guard_revision(ctx->db, ctx->args.revision);
    }
    if (code == AG_OK) {
        code = op->run(ctx);
    }
    db_guard_clear(ctx->db);
    if (reading) {
        db_read_end(ctx->db);
    }
    if (own_db) {
        db_close(ctx->db);
        ctx->db = nullptr;
    } else if (ctx->args.edital.len > 0) {
        Str8 ignored = {};
        (void) db_use_cargo(ctx->db, arena, (Str8) {}, &ignored); // volta ao edital ativo
    }
    return code;
}

int agente_run(Arena *arena, Ag_Io *io, int argc, char *argv[])
{
    Ag_Ctx ctx = {.arena = arena, .io = io};
    // A operação: a primeira palavra (e a segunda, se juntas formam um nome).
    const Ag_Op *op = nullptr;
    int first = 1;
    if (argc >= 2 && argv[1][0] != '-') {
        if (argc >= 3 && argv[2][0] != '-') {
            op = ag_find_op(str8_fmt(arena, "%s %s", argv[1], argv[2]));
            first = op != nullptr ? 3 : 1;
        }
        if (op == nullptr) {
            op = ag_find_op(str8_cstr(argv[1]));
            first = 2;
        }
    } else if (argc >= 2 && (strcmp(argv[1], "--ajuda") == 0 || strcmp(argv[1], "-h") == 0)) {
        op = ag_find_op(S8("ajuda"));
        first = 2;
    }
    if (op == nullptr) {
        ctx.op = ag_find_op(S8("ajuda"));
        Str8 message =
            argc < 2 ? S8("falta o que fazer: use \"ajuda\" ou \"operacoes\"")
                     : str8_fmt(arena, "comando desconhecido: \"%s\" (use \"operacoes\")", argv[1]);
        io->write_err(io->user, str8_fmt(arena, "mentoria-agente: %.*s\n", (int) message.len,
                                         (const char *) message.data));
        return ag_emit_error(&ctx, AG_USO, message, (Str8) {});
    }
    return ag_run_op(&ctx, op, argc, argv, first);
}
