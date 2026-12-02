// app_configuracoes.h — o estado de Configurações (screens/configuracoes*.c): a lista dos editais
// importados (db_list_cargos), o seletor do edital em estudo (que troca de verdade:
// db_set_active_cargo e o edital relido no lugar), os pedidos ao agente do banco
// (db_load_requests, com os estados que o agente dá), o popup "Adicionar edital" (pré-edital ou
// pós-edital) e o popup de cada um (as respostas para o agente, que viram um pedido: com o PDF do
// edital, import_request; o pré-edital, com o edital anterior opcional).
#ifndef APP_CONFIGURACOES_H
#define APP_CONFIGURACOES_H

#define APP_CONFIG_CARGO_MAX    120u // caracteres do cargo
#define APP_CONFIG_ROUTINE_MAX  2000u
#define APP_CONFIG_DAYS_DEFAULT 0x1Fu // segunda a sexta (bit 0 = segunda … bit 6 = domingo)
#define APP_CONFIG_WEEKDAYS     0x1Fu // os dias de semana (segunda a sexta)
#define APP_CONFIG_WEEKEND      0x60u // o fim de semana (sábado e domingo)
#define APP_CONFIG_FIELD_COUNT  6u // o PDF, o cargo (ou o objetivo), início, previsão, dias, rotina

// O tipo de planejamento: pós-edital (o edital publicado, em PDF: o plano focado nele) ou
// pré-edital (o objetivo e a previsão da prova: o plano amplo, por temas; também para OAB e outras
// provas), escolhido em "Adicionar edital".
typedef enum : u8 {
    APP_CONFIG_POS,
    APP_CONFIG_PRE
} App_ConfigKind;

// As respostas do popup, conferidas: viram os parâmetros do pedido (config_request_params).
typedef struct App_ConfigRequest {
    App_ConfigKind kind;
    Str8 pdf_path;       // o PDF (o edital; no pré-edital, o anterior); vazio = nenhum (só no pré)
    Str8 cargo;          // o cargo (pós) ou o objetivo da preparação (pré)
    i64 start;           // o início dos estudos (dias desde 1970-01-01)
    i32 exam_month;      // pré: a previsão da prova (ano × 12 + mês − 1); −1 = sem previsão
    u8 days;             // os dias em que estuda: bit 0 = segunda … bit 6 = domingo
    bool time_auto;      // AUTO: a IA decide o tempo pela rotina
    u16 weekday_minutes; // sem AUTO: o tempo por dia de semana e por dia do fim de semana
    u16 weekend_minutes;
    Str8 routine;
} App_ConfigRequest;

typedef struct App_ConfigPopup {
    App_Modal modal;
    App_ConfigKind kind;
    Arena *arena;  // o caminho e o nome do PDF (zerada a cada abertura e a cada PDF escolhido)
    Str8 pdf_path; // vazio até o dono escolher
    Str8 pdf_name;
    u64 file_request;       // o seletor do PDF aberto (app_choose_file); 0 = nenhum
    UI_TextEdit cargo;      // o cargo (pós) ou o objetivo (pré)
    UI_TextEdit start;      // "dd/mm/aaaa"
    UI_TextEdit exam;       // pré: a previsão da prova, "mm/aaaa" (opcional)
    UI_TextEdit routine;    // várias linhas
    u8 days;                // os dias marcados: bit 0 = segunda … bit 6 = domingo
    bool time_auto;         // a estimativa pela rotina para os dois (o padrão)
    App_Combo weekday_time; // o tempo por dia de semana (índice na tabela de durações)
    App_Combo weekend_time; // e no fim de semana
    Str8 errors[APP_CONFIG_FIELD_COUNT];
    u8 focus_field;     // 1 + o campo que recebe o foco no próximo quadro; 0 = nenhum
    bool focus_reveal;  // esse foco é visível e rola até o campo (o inválido ao enviar)
    Str8 start_default; // o início com que o popup abriu (hoje): mudar conta como mudança
    bool confirm;       // "Descartar o que você preencheu?" no lugar do rodapé
    bool focus_keep;    // o foco vai ao "Continuar preenchendo" no próximo quadro
    // O envio foi para a fila de gravações (o banco ocupado): os campos ficam como estão até ela
    // gravar; se ela recusar de vez, o popup volta preenchido (`recover`), com o motivo no PDF.
    bool queued;
    bool recover;
} App_ConfigPopup;

typedef struct App_Configuracoes {
    Arena *arena; // a lista dos editais, os pedidos e o seletor (zerada a cada carga)
    bool loaded;
    Db_CargoSummary *cargos;
    u32 cargo_count;
    Str8 error;           // a falha da última carga; vazio se não houve
    App_Combo edital;     // o seletor do edital em estudo (selected = o mostrado embaixo)
    App_ComboItem *items; // um por cargo, na ordem de `cargos`
    Db_Request *requests; // do mais novo ao mais velho (db_load_requests)
    u32 request_count;
    Str8 requests_error;         // a falha da leitura dos pedidos; vazio se não houve
    bool history_all;            // os pedidos encerrados todos, não só os mais novos
    App_Modal chooser;           // "Adicionar edital": pré-edital ou pós-edital
    App_ConfigKind chooser_kind; // o marcado (o pós, ao abrir)
    bool chooser_focus;          // o foco vai ao Continuar no próximo quadro
    App_ConfigPopup popup;       // o popup do tipo escolhido
    // As ações dos cliques, feitas antes do quadro seguinte (configuracoes_tick): trocar o edital
    // em estudo (a chave, em `pending_arena`), enviar o pedido do popup e cancelar um pedido.
    Arena *pending_arena;
    Str8 switch_to;
    bool submit;
    App_ConfigRequest submit_values; // em pending_arena
    i64 cancel; // o pedido a cancelar (o popup de confirmação confirmou); 0 = nenhum
} App_Configuracoes;

#endif
