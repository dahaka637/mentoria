// db_personalizacao.h — a personalização pelo agente (db_personalizacao.c; a migração 49): o
// catálogo do que se ajusta, os valores por camadas (o dono, pelo app, e o agente, por arquivo;
// cada um no edital ou no global) e o que vale no cargo em uso. Parte de db.h, que o inclui: inclua
// só db/db.h.
//
// O que vale: o dono no edital, o dono global, o agente no edital, o agente global e o padrão do
// programa, nessa ordem (v_personalizacao). O agente grava só a camada dele, por arquivo, e nunca
// apaga uma escolha do dono.

#ifndef DB_PERSONALIZACAO_H
#define DB_PERSONALIZACAO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Personalização -----------------------------------------------------------------------------

typedef struct Db_PersonalizationImportStats {
    Str8 batch_key; // o lote do arquivo
    Str8 author;
    u32 new_count, changed_count, same_count, deleted_count;
} Db_PersonalizationImportStats;

// Importa um arquivo "concurseiro-personalizacao" (brain/API/conteudo/personalizacao.md, "O
// formato") na camada do agente, no cargo do arquivo (o de "cargo", o das matérias citadas ou o
// cargo em uso). Recusa com o caminho e o motivo: a forma, a chave fora do catálogo, o escopo ou o
// alvo que a chave não aceita, o valor fora do tipo ou dos limites, o arquivo velho (o ajuste que
// outro lote gravou depois de lote.escrito_em) e uma regra entre chaves quebrada pelo estado final
// (o meio dia da consistência acima do dia cheio). Uma recusa não grava nada.
[[nodiscard]] bool db_import_personalizacao(Db *db, Arena *arena, Str8 json, Str8 now,
                                            Db_PersonalizationImportStats *stats, Str8 *error);

// Um valor que vale no cargo em uso.
typedef struct Db_PersonalizationValue {
    Str8 key;    // a chave do catálogo
    Str8 target; // o alvo (a chave da matéria); vazio quando a chave não tem
    Str8 value;  // o texto de uma escolha; o JSON dos outros tipos (950, true, ["etapas", ...])
    Str8 origin; // "dono", "agente" ou "padrao"
} Db_PersonalizationValue;

typedef struct Db_Personalization {
    Db_PersonalizationValue *values;
    u32 count;
} Db_Personalization;

// O que vale no cargo em uso, de todas as chaves (as sem valor nenhum ficam de fora), na ordem da
// chave e do alvo. Numa transação de leitura; o que vem do banco é conferido.
[[nodiscard]] bool db_load_personalization(Db *db, Arena *arena, Db_Personalization *out,
                                           Str8 *error);

// O inteiro que vale de `key` (com o alvo `target`, vazio quando a chave não tem); `fallback`
// quando não há valor ou ele não é um inteiro.
i64 db_personalization_int(const Db_Personalization *p, Str8 key, Str8 target, i64 fallback);

// O texto que vale de uma escolha `key` (com o alvo `target`); vazio quando não há valor.
Str8 db_personalization_text(const Db_Personalization *p, Str8 key, Str8 target);

#endif // DB_PERSONALIZACAO_H
