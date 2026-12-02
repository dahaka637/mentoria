// db_notificacao.h — as notificações dos agentes e do app (db_notificacao.c). Parte de db.h, que o
// inclui: inclua só db/db.h.

#ifndef DB_NOTIFICACAO_H
#define DB_NOTIFICACAO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Notificações -------------------------------------------------------------------------------
// Textos UTF-8 em uma linha; limites em caracteres, não bytes. Resultados pertencem à arena.
typedef enum Db_NotifKind : u8 {
    DB_NOTIF_SUCESSO,
    DB_NOTIF_INFO,
    DB_NOTIF_ALERTA,
    DB_NOTIF_ERRO,
    DB_NOTIF_PROCESSAMENTO,
    DB_NOTIF_KIND_COUNT
} Db_NotifKind;
typedef enum Db_NotifState : u8 {
    DB_NOTIF_ATIVA,
    DB_NOTIF_DISPENSADA,
    DB_NOTIF_EXPIRADA,
    DB_NOTIF_ACIONADA,
    DB_NOTIF_FECHADA,
    DB_NOTIF_PERDIDA,
    DB_NOTIF_STATE_COUNT
} Db_NotifState;
typedef struct Db_Notification {
    i64 id;
    i64 version; // sobe a cada atualização
    Str8 key;    // a chave do agente; vazia = nenhuma
    Db_NotifKind kind;
    Str8 title;                                     // 1 a 80 caracteres
    Str8 text;                                      // até 240
    Str8 context;                                   // até 100; padrão: nenhum (o cartão limpo)
    Str8 action_label;                              // até 32; vazio = sem ação
    Str8 action_screen, action_target, action_step; // o destino, como no mostrar
    i32 duration_s;                                 // 0 = fixa; máximo 3600
    i32 progress;                                   // -1 = sem; 0 a 100
    i32 estimate_s;                                 // 0 = sem estimativa; máximo 86400
    Str8 created_at, updated_at;                    // AAAA-MM-DD HH:MM:SS, hora local
} Db_Notification;
// As ativas do cargo em uso (ou sem cargo), em ordem de criação.
[[nodiscard]] bool db_load_notifications(Db *db, Arena *arena, Db_Notification **out, u32 *count,
                                         Str8 *error);
// Encerra uma ativa; a já encerrada fica como está. Aceita qualquer estado final. `version` é a que
// quem encerra viu (0: qualquer): com outra, o aviso mudou depois e fica ativo (o fim por tempo não
// apaga uma atualização que chegou enquanto o aviso saía).
[[nodiscard]] bool db_notification_finish(Db *db, Arena *arena, i64 id, i64 version,
                                          Db_NotifState state, Str8 at, Str8 *error);
// Na abertura: as ativas de antes (de todos os cargos) viram perdida.
[[nodiscard]] bool db_notifications_lose_old(Db *db, Arena *arena, Str8 at, Str8 *error);
// id = 0 cria ou substitui a ativa com a mesma chave visível; id > 0 atualiza só a ativa
// com a versão informada (recusa conflito). Retorna id e versão em n. A 21ª criação
// expira a mais antiga que não é processamento; se todas são processamento, recusa sem mudar nada.
[[nodiscard]] bool db_notification_save(Db *db, Arena *arena, Db_Notification *n, Str8 at,
                                        Str8 *error);
[[nodiscard]] Str8 db_notification_kind_name(Db_NotifKind kind);
[[nodiscard]] Str8 db_notification_state_name(Db_NotifState state);

#endif // DB_NOTIFICACAO_H
