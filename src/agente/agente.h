// agente.h — os tipos da ferramenta dos agentes (mentoria-agente, brain/API/): a tabela de
// operações, os argumentos, o contexto de uma chamada e a saída em JSON. Só depende de `base`,
// `db` e `import` (a libmentoria-dados): sem SDL, sem fontes, sem rede.
//
// Uma tabela só (agente_ops.c) descreve cada operação: nome, classe, resumo, parâmetros, exemplo e
// a função. A leitura dos argumentos, a validação, a ajuda, os esquemas JSON e o adaptador MCP
// saem dela; nada é descrito em dois lugares.
//
// A unidade de compilação é agente.c (inclui os outros .c). O `main` mora na plataforma
// (platform_agente.c) e só liga o terminal a agente_run; os testes chamam agente_run direto, com
// argv e um Ag_Io falso, e conferem o JSON e o código de saída.

#ifndef AGENTE_H
#define AGENTE_H

#include "base/base.h"
#include "db/db.h"
#include "import/import.h"

// Os códigos de saída (brain/API/ferramenta.md, "Códigos de saída").
typedef enum Ag_Code : u8 {
    AG_OK = 0,
    AG_DADO_INVALIDO = 1,
    AG_USO = 2,
    AG_OCUPADO = 3,
    AG_CONFLITO = 4,
    AG_NAO_ENCONTRADO = 5,
    AG_BANCO = 6,
} Ag_Code;

// O que a chamada precisa do mundo de fora, trocável nos testes.
typedef struct Ag_Io {
    void *user;
    // Todo o stdin (`-` no lugar de um arquivo). false com o motivo.
    bool (*read_all)(void *user, Arena *arena, Str8 *text, Str8 *error);
    // Uma linha do stdin sem o \n (o servidor MCP), de até `max` bytes: a maior é lida até o fim
    // e descartada, com `*too_long` (a linha volta vazia). false no fim da entrada.
    bool (*read_line)(void *user, Arena *arena, u64 max, Str8 *line, bool *too_long);
    void (*write_out)(void *user, Str8 text); // stdout
    void (*write_err)(void *user, Str8 text); // stderr
    Str8 (*now)(void *user, Arena *arena); // "AAAA-MM-DD HH:MM:SS", hora local; vazio: sem relógio
    Str8 (*default_db)(void *user, Arena *arena); // o banco do dono, quando não há --banco
} Ag_Io;

typedef enum Ag_Class : u8 {
    AG_LEITURA,
    AG_ESCRITA,
    AG_DESTRUTIVA,
} Ag_Class;

typedef enum Ag_Kind : u8 {
    AG_P_STR,
    AG_P_INT,
    AG_P_DATE,   // AAAA-MM-DD
    AG_P_ENUM,   // um de `values` ("a|b|c")
    AG_P_SIMNAO, // sim ou nao
    AG_P_FLAG,   // sem valor: a presença basta
} Ag_Kind;

typedef struct Ag_Param {
    const char *name;
    Ag_Kind kind;
    bool required;
    const char *values; // AG_P_ENUM
    const char *desc;
} Ag_Param;

typedef struct Ag_Ctx Ag_Ctx;
typedef int Ag_Fn(Ag_Ctx *ctx);

// Um filtro de uma lista: `where` é um trecho de SQL com ?1 no lugar do valor do parâmetro
// (`sim`/`nao` viram 1/0, números e textos vão como são); um parâmetro AG_P_FLAG não liga valor.
typedef struct Ag_Filter {
    const char *param;
    const char *where;
} Ag_Filter;

// Uma ordem de lista (--ordenar): `key` é a expressão SQL de texto, única por linha e nunca nula
// (uma chave nula não passa do cursor: a página seguinte voltaria ao começo), pela qual a
// lista é ordenada e paginada (a primeira ordem é a padrão). `numeric`: a chave é um inteiro não
// negativo (um id), ordenado pelo índice; o cursor o leva com 12 algarismos, como texto.
typedef struct Ag_Order {
    const char *name;
    const char *key;
    bool numeric;
} Ag_Order;

// Uma lista paginada: o SQL de cada operação de lista (`topicos`, `questoes`, `notas`...).
typedef struct Ag_List {
    const char *from;     // a cláusula FROM (as visões v_*)
    const char *base;     // condição fixa, ou nullptr
    const char *resumo;   // a expressão JSON do registro em resumo
    const char *completo; // ... e com todos os campos (nullptr: igual ao resumo)
    const Ag_Filter *filters;
    u32 filter_count;
    const Ag_Order *orders;
    u32 order_count;
    // Sem filtro, ou só com os de `scan_with` (nomes entre vírgulas: os que não escolhem por
    // índice), na ordem padrão: o FROM que percorre a lista na ordem do índice e a chave dele (a
    // página para nos registros dela, sem ordenar a lista inteira). nullptr: `from` e a ordem.
    const char *scan;
    const char *scan_key;
    const char *scan_with;
    // Outra forma de um filtro para a contagem do total (pelo nome): a mesma condição, escrita para
    // partir das linhas que casam em vez de conferir uma a uma.
    const Ag_Filter *count_filters;
    u32 count_filter_count;
    // O FROM da contagem, quando os filtros pedidos estão todos em `count_with` (nomes entre
    // vírgulas; sem nenhum, sempre): as mesmas linhas de `from`, sem as junções que só dão colunas.
    // nullptr: `from`.
    const char *count_from;
    const char *count_with;
    // O total de uma conta pronta (SQL de um valor, com os parâmetros dos filtros), quando os
    // filtros pedidos estão todos em `total_with` (nomes entre vírgulas; nullptr: nenhum).
    // nullptr: a contagem da lista.
    const char *total;
    const char *total_with;
} Ag_List;

typedef struct Ag_Op {
    const char *name; // "questoes" ou "edital ativar" (duas palavras)
    Ag_Class class;
    const char *summary;
    const Ag_Param *params;
    u32 param_count;
    const char *positional; // o nome dos posicionais ("chave", "arquivo..."), ou nullptr
    u32 positional_min;
    u32 positional_max;
    const char *example;
    Ag_Fn *run;
    const Ag_List *list; // as operações de lista usam ag_run_list
    const char *detail;  // SQL de um registro (?1 = a chave; uma coluna JSON): ag_run_detail
    bool own_txn; // a operação cuida das próprias transações (validar, mcp): sem leitura aberta
    // Só do dono: mexe no agente registrado, roda uma CLI ou grava fora do banco (o registro, o
    // perfil, rodar um pedido, a cópia). O servidor MCP restrito (mcp --restrito, o do perfil
    // restrito do assistente) não a mostra nem a roda: o agente não se promove por ela.
    bool owner_only;
} Ag_Op;

#define AG_MAX_PARAMS    24
#define AG_MAX_POS       64
#define AG_LIMIT_DEFAULT 50u
#define AG_LIMIT_MAX     1000u

typedef struct Ag_Args {
    Str8 values[AG_MAX_PARAMS]; // por índice de parâmetro da operação
    bool has[AG_MAX_PARAMS];
    Str8 positional[AG_MAX_POS];
    u32 positional_count;
    // globais
    Str8 db_path;
    Str8 edital;
    u32 limit;
    Str8 after;
    Str8 fields;
    bool jsonl;
    bool has_revision;
    i64 revision;
} Ag_Args;

struct Ag_Ctx {
    Arena *arena;
    Ag_Io *io;
    const Ag_Op *op;
    Ag_Args args;
    Db *db;
    Str8 now;       // o instante local
    i64 revision;   // o último id do diário no retrato lido
    Str8 cargo;     // o cargo em uso (vazio: sem edital)
    Str8 db_path;   // o banco aberto
    Str8 *out_text; // não nulo (o MCP): o envelope vai para cá em vez do stdout
    // O servidor MCP restrito: sem as operações só do dono, e os arquivos lidos só dentro da pasta
    // do banco (o brain e os arquivos).
    bool confined;
    const Ag_List *list_override; // a lista montada em tempo de execução (edital, nota, ...)
};

// ---- Saída (agente_saida.c) ---------------------------------------------------------------------

// Um construtor de texto JSON.
typedef struct Ag_Buf {
    Arena *arena;
    Str8List list;
} Ag_Buf;

void ag_buf_str(Ag_Buf *b, Str8 text);
void ag_buf_cstr(Ag_Buf *b, const char *text);
void ag_buf_json_string(Ag_Buf *b, Str8 text);
void ag_buf_i64(Ag_Buf *b, i64 value);
Str8 ag_buf_done(Ag_Buf *b);

// O envelope de uma leitura: `records` (cada um um valor JSON) em "dados" (uma lista, ou o valor só
// com `as_array` falso); `total` < 0 omite; `next` vazio vira null.
int ag_emit_read(Ag_Ctx *ctx, const Str8 *records, u64 count, bool as_array, i64 total, Str8 next);
// O envelope de uma escrita: "resultado" é um valor JSON.
int ag_emit_write(Ag_Ctx *ctx, Str8 result);
// O envelope de um erro; `extra` são membros a mais de "erro" já em JSON (",\"falhas\":[...]"), ou
// vazio.
int ag_emit_error(Ag_Ctx *ctx, Ag_Code code, Str8 message, Str8 extra);
// Um erro vindo do banco (a causa de db_last_failure decide o código).
// O código de saída da última falha do banco: ocupado (3), a falha dele (6), o conflito com a
// revisão informada (4) ou o dado inválido (1).
Ag_Code ag_failure_code(const Ag_Ctx *ctx);
int ag_emit_db_error(Ag_Ctx *ctx, Str8 message);

[[nodiscard]] const char *ag_code_name(Ag_Code code);

// ---- Argumentos e despacho (agente_args.c, agente_ops.c) ---------------------------------------

[[nodiscard]] Str8 ag_arg(const Ag_Ctx *ctx, const char *name); // vazio: ausente
[[nodiscard]] bool ag_has(const Ag_Ctx *ctx, const char *name);
[[nodiscard]] const Ag_Op *ag_ops(u32 *count);
[[nodiscard]] const Ag_Op *ag_find_op(Str8 name);

// Roda uma chamada: argv[1..] (argv[0] é o nome do programa). O código de saída.
int agente_run(Arena *arena, Ag_Io *io, int argc, char *argv[]);

// O texto de um JSON com cada caractere fora do ASCII trocado pelo escape \uXXXX (acima de U+FFFF,
// o par de surrogates; um byte inválido, �): o mesmo JSON, que qualquer leitor decodifica certo
// em qualquer página de código. É a saída da ferramenta no Windows quando o stdout não é um console
// (um pipe, um arquivo): o Windows PowerShell 5.1 a leria na página OEM do console, e
// "interpretação" virava "interpreta├º├úo" (brain/API/ferramenta.md, "A chamada"). Os caracteres
// fora do ASCII só aparecem dentro das strings do JSON, então o escape vale em qualquer ponto.
// `carry` guarda o começo de um caractere cortado no fim de `text`, para a chamada seguinte (zerado
// antes da primeira).
typedef struct Ag_AsciiCarry {
    u8 bytes[4];
    u32 len;
} Ag_AsciiCarry;
[[nodiscard]] Str8 ag_json_ascii(Arena *arena, Str8 text, Ag_AsciiCarry *carry);

// Os modos de leitura de ctx->db. ag_select: uma consulta do programa (db_select) com os
// parâmetros; falha já deixa o erro em `err`.
[[nodiscard]] bool ag_select(Ag_Ctx *ctx, const char *sql, const Db_Arg *args, u32 arg_count,
                             Db_Table *out, Str8 *err);
// Uma consulta de um valor só (a primeira célula da primeira linha); vazio se não há linha.
[[nodiscard]] Str8 ag_scalar(Ag_Ctx *ctx, const char *sql, const Db_Arg *args, u32 arg_count);

int ag_run_list(Ag_Ctx *ctx);
int ag_run_detail(Ag_Ctx *ctx);

// Os servidores MCP (agente_mcp.c).
int ag_run_mcp(Ag_Ctx *ctx);

#endif // AGENTE_H
