// db_diario.h — o diário de mudanças (quem mudou o quê, as gerações por domínio) (db_diario.c).
// Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_DIARIO_H
#define DB_DIARIO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Diário de mudanças -------------------------------------------------------------------------

// A escrita condicional (a ferramenta dos agentes, --revisao N): a próxima transação de escrita da
// conexão, já com a trava presa, confere que o diário não ganhou linha de outro ator depois de
// `revision`; com uma, desfaz e falha com DB_FAILURE_CONFLICT. Vale uma vez (a primeira escrita;
// as seguintes da mesma operação já são do agente). db_guard_clear desarma.
void db_guard_revision(Db *db, i64 revision);
void db_guard_clear(Db *db);
// brain/API/banco-de-dados.md, "O diário de mudanças". Cada escrita no que o dono estuda grava, na
// mesma transação, uma linha em `mudanca`: id crescente (o cursor), instante, ator, cargo (vazio:
// vale para o banco inteiro), domínio, chave estável do registro, ação (um verbo: "marcou",
// "criou", "respondeu"...) e detalhe (um objeto JSON, ou vazio). Gravam: os gatilhos das tabelas de
// progresso, do cadastro de materiais e das preferências (o ator vem da conexão, db_set_actor); as
// importações, uma linha por objeto novo, alterado ou apagado; e db_journal_add. Só inclusão:
// nenhuma linha muda nem sai.

typedef enum Db_Actor : u8 {
    DB_ACTOR_DONO,
    DB_ACTOR_AGENTE,
    DB_ACTOR_APP
} Db_Actor;

typedef enum Db_Domain : u8 {
    DB_DOMAIN_EDITAL,
    DB_DOMAIN_CRONOGRAMA,
    DB_DOMAIN_MATERIAL,
    DB_DOMAIN_NOTA,
    DB_DOMAIN_QUESTAO,
    DB_DOMAIN_BATERIA,
    DB_DOMAIN_SIMULADO,
    DB_DOMAIN_OBSERVACAO,
    DB_DOMAIN_CONFIGURACAO,
    DB_DOMAIN_PEDIDO,
    DB_DOMAIN_COUNT,
} Db_Domain;

// Os nomes no banco ("dono", "edital"...).
[[nodiscard]] Str8 db_actor_name(Db_Actor actor);
[[nodiscard]] Str8 db_domain_name(Db_Domain domain);

// Quem escreve pela conexão daqui em diante. Na abertura: o dono (DB_ROLE_APP) ou um agente
// (DB_ROLE_TOOL). DB_ACTOR_APP é para as gravações que o app faz sozinho, sem ação do dono: a
// entrega de um simulado vencido (db_simulado.c). A marca de aberto, app_aberto, fica fora do
// diário.
void db_set_actor(Db *db, Db_Actor actor);

typedef struct Db_Change {
    i64 id;
    Str8 instant; // "AAAA-MM-DD HH:MM:SS", hora local
    Db_Actor actor;
    Str8 cargo; // vazio: vale para o banco inteiro (preferências, pedidos)
    Db_Domain domain;
    Str8 key;
    Str8 action;
    Str8 detail; // objeto JSON, ou vazio
} Db_Change;

typedef struct Db_ChangeList {
    Db_Change *changes;
    u32 count;
    bool more; // há linhas depois da última da página
} Db_ChangeList;

#define DB_CHANGES_MAX        1000u // linhas por página de db_load_changes
#define DB_JOURNAL_DETAIL_MAX 4096u // bytes do detalhe de db_journal_add

// O id da última linha do diário (0: vazio).
[[nodiscard]] bool db_last_change_id(Db *db, Arena *arena, i64 *id, Str8 *error);

// Há no diário, depois do id `after`, uma linha gravada por um agente (ator "agente")? A
// conferência do app aberto que não depende do PRAGMA data_version (docs/arquitetura.md, "App
// aberto"): percorre só as linhas depois de `after`, pela chave.
[[nodiscard]] bool db_agent_changed_since(Db *db, Arena *arena, i64 after, bool *changed,
                                          Str8 *error);

// Uma página do diário, de todos os cargos: as linhas com id maior que `after`, em ordem, até
// `limit` (de 1 a DB_CHANGES_MAX; fora disso, erro). A próxima página começa no id da última.
[[nodiscard]] bool db_load_changes(Db *db, Arena *arena, i64 after, u32 limit, Db_ChangeList *out,
                                   Str8 *error);

// Sem carregar as linhas: os domínios (bits 1 << Db_Domain) que mudaram depois de `after` no cargo
// em uso ou no banco inteiro (cargo vazio), e o id da última linha, de qualquer cargo, em `*last`
// (o próximo `after`). Um `after` maior que o último id (outro banco, uma cópia restaurada) marca
// todos os domínios.
[[nodiscard]] bool db_changed_domains(Db *db, Arena *arena, i64 after, u32 *domains, i64 *last,
                                      Str8 *error);

// Uma linha avulsa, que não vem de escrita nenhuma: o "atualizar" (o app aberto recarrega o
// domínio) e o "avisar" (o app mostra o detalhe). `key`: de 1 a 1000 caracteres; `action`: de 1 a
// 32 letras minúsculas e _; `detail`: um objeto JSON (até DB_JOURNAL_DETAIL_MAX bytes) ou vazio. O
// cargo é o em uso (nenhum nas preferências e nos pedidos). `id` (pode ser nullptr) recebe o id.
[[nodiscard]] bool db_journal_add(Db *db, Arena *arena, Db_Domain domain, Str8 key, Str8 action,
                                  Str8 detail, i64 *id, Str8 *error);

// O último aviso para o app aberto (uma linha "avisar" com o detalhe {"texto": ..., "tipo":
// "info" | "sucesso" | "alerta"}) depois do id `after`, no cargo em uso ou no banco inteiro: o
// texto e o tipo (vazios quando o detalhe não os traz). false com `error` vazio quando não há.
[[nodiscard]] bool db_load_notice(Db *db, Arena *arena, i64 after, Str8 *text, Str8 *kind,
                                  Str8 *error);

// O último pedido de um agente para o app aberto mostrar algo (uma linha "mostrar", chave "tela",
// com o detalhe {"tela": ..., "alvo": ..., "etapa": ..., "texto": ..., "tipo": ...}; o formato e as
// regras no mentoria-agente, brain/API/operacoes.md, "mostrar") depois do id `after`, no cargo em
// uso ou no banco inteiro. Os campos que o detalhe não traz ficam vazios. false com `error` vazio
// quando não há.
typedef struct Db_Show {
    Str8 screen; // o nome da tela ("notas", App_ScreenInfo.slug)
    Str8 target; // a chave do que abrir nela, ou o dia do Cronograma (AAAA-MM-DD); vazio: só a tela
    Str8 step;   // simulados: "cartao", "resultado" ou "correcao"
    Str8 text;   // o aviso junto, como o do "avisar"
    Str8 kind;
} Db_Show;
[[nodiscard]] bool db_load_show(Db *db, Arena *arena, i64 after, Db_Show *out, Str8 *error);

#endif // DB_DIARIO_H
