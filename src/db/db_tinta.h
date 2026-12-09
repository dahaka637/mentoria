// db_tinta.h — as marcações do dono nas questões (db_tinta.c; a migração 62): os traços do
// marca-texto e do lápis de um escopo ("bateria:<chave>", "simulado:<sessão>", "pratica:<tópico>").
// Os pontos são do app (app_tinta.c): o banco guarda os bytes como vieram. Parte de db.h, que o
// inclui: inclua só db/db.h.

#ifndef DB_TINTA_H
#define DB_TINTA_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Marcações ----------------------------------------------------------------------------------

#define DB_INK_SCOPE_MAX  400u     // bytes da chave do escopo e da questão
#define DB_INK_POINTS_MAX 4000000u // bytes dos pontos de um traço

typedef struct Db_InkStroke {
    i64 id; // do app: único, > 0
    Str8 question;
    bool marker;  // o marca-texto; senão, o lápis
    u32 color;    // 0xRRGGBB
    f32 size;     // dp: a espessura do lápis, a altura do marca-texto (0,5 a 200)
    Str8 points;  // os bytes do app (1 a DB_INK_POINTS_MAX)
    Str8 created; // "AAAA-MM-DD HH:MM:SS"
} Db_InkStroke;

typedef struct Db_InkStrokes {
    Db_InkStroke *items; // na ordem em que foram feitos (o id)
    u32 count;
} Db_InkStrokes;

// Os traços do escopo `scope`, em `arena`.
[[nodiscard]] bool db_ink_load(Db *db, Arena *arena, Str8 scope, Db_InkStrokes *out, Str8 *error);
// Grava um traço no escopo (o id repetido não grava de novo: a fila refeita depois de uma queda).
[[nodiscard]] bool db_ink_add(Db *db, Arena *arena, Str8 scope, const Db_InkStroke *stroke,
                              Str8 *error);
// Apaga os traços `ids` (a borracha), numa transação; os que já não existem são ignorados.
[[nodiscard]] bool db_ink_delete(Db *db, Arena *arena, const i64 *ids, u32 count, Str8 *error);
// Apaga todos os traços do escopo (o "Limpar tudo").
[[nodiscard]] bool db_ink_clear(Db *db, Arena *arena, Str8 scope, Str8 *error);

#endif // DB_TINTA_H
