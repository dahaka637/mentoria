// db_agente.h — a leitura para a ferramenta dos agentes (as visões, o sql somente leitura, os lotes
// de leitura) (db_agente.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_AGENTE_H
#define DB_AGENTE_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Leitura para a ferramenta dos agentes ------------------------------------------------------
// brain/API/ e docs/arquitetura.md, "mentoria-agente". A ferramenta monta o SQL das suas leituras
// (sobre as visões v_*) e o banco só as executa: db_read_begin abre uma transação de leitura (todas
// as consultas até db_read_end veem o mesmo retrato do banco: a página, o total e a revisão saem
// juntos), db_select roda uma consulta do próprio programa com parâmetros ligados e devolve as
// células em texto, e db_select_sandbox roda o SQL de um agente (a operação `sql`) sem poder
// escrever nada.

typedef enum Db_CellKind : u8 {
    DB_CELL_NULL,
    DB_CELL_INT,
    DB_CELL_REAL,
    DB_CELL_TEXT,
    DB_CELL_BLOB, // `text` só diz o tamanho ("blob de N bytes"); o conteúdo não sai
} Db_CellKind;

typedef struct Db_Cell {
    Db_CellKind kind;
    Str8 text; // INT e REAL: o número como o SQLite o escreve; vazio em NULL
} Db_Cell;

typedef struct Db_Arg {
    Db_CellKind kind; // DB_CELL_NULL, DB_CELL_INT (`i`) ou DB_CELL_TEXT (`s`)
    i64 i;
    Str8 s;
} Db_Arg;

typedef struct Db_Table {
    u32 column_count;
    Str8 *columns; // os nomes
    u64 row_count;
    Db_Cell *cells; // row_count × column_count, linha a linha
    bool truncated; // havia mais linhas (ou bytes) que os tetos
} Db_Table;

// Copia o banco inteiro para o arquivo novo `file` (VACUUM INTO; o destino não pode existir). Fora
// de qualquer transação.
[[nodiscard]] bool db_copy_to(Db *db, Arena *arena, Str8 file, Str8 *error);

// Abre e fecha a transação de leitura. db_read_end nunca falha (desfaz o que houver).
[[nodiscard]] bool db_read_begin(Db *db, Arena *arena, Str8 *error);
void db_read_end(Db *db);

// Roda `sql` (uma instrução só; os `?` na ordem de `args`) e lê até `max_rows` linhas e `max_bytes`
// de texto. Falha com a causa em db_last_failure (o SQL é do programa: falha dele é do banco).
[[nodiscard]] bool db_select(Db *db, Arena *arena, Str8 sql, const Db_Arg *args, u32 arg_count,
                             u64 max_rows, u64 max_bytes, Db_Table *out, Str8 *error);

// O SQL de um agente: uma instrução SELECT só, sem parâmetros, numa conexão que não grava (PRAGMA
// query_only mais o autorizador do SQLite: só leitura de tabelas e visões; recusa ATTACH, PRAGMA
// que escreve, funções que tocam arquivo ou carregam código e tudo que não é SELECT). Um teto de
// trabalho interrompe a consulta que não acaba (fim de memória, laço recursivo). false com o
// motivo em `error` (causa DB_FAILURE_DATA quando o SQL é que não serve).
[[nodiscard]] bool db_select_sandbox(Db *db, Arena *arena, Str8 sql, u64 max_rows, u64 max_bytes,
                                     Db_Table *out, Str8 *error);

#endif // DB_AGENTE_H
