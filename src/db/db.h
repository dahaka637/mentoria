// db.h — o banco de dados (SQLite): o esquema, as importações dos arquivos dos agentes, as leituras
// das telas e da ferramenta e o que o dono grava pelo app.
//
// O esquema está em brain/API/banco-de-dados.md, e os formatos de importação, em
// brain/API/conteudo/. db_open cria ou atualiza o esquema (migrações numeradas em PRAGMA
// user_version). Tudo o que os agentes escrevem entra por um arquivo JSON validado no próprio
// SQLite e gravado numa transação: o edital (um cargo por arquivo, db_import_edital), o cronograma
// (db_import_cronograma), os materiais (db_import_materiais), as notas (db_import_notas), as
// questões com as baterias e os simulados (db_import_questoes), as discursivas e as correções, as
// observações da Evolução, a ficha do edital, a personalização e as conclusões dos objetivos;
// db_json_format diz qual é o formato de um arquivo. O estudado dos tópicos também é do agente
// (db_set_done, pela ferramenta). O app lê o cargo ativo inteiro para a memória (db_load_cargo) e o
// resto no passo de dados de cada tela, nunca durante o quadro; o dono grava o progresso dele (os
// objetivos, os materiais estudados e os que cadastra, as revisões e as favoritas das notas, as
// respostas, os simulados) e as preferências. A conclusão de um bloco é automática (os itens
// dele), e só o agente conclui um bloco sem itens (db_set_crono_block_done). O guia dos agentes
// (como planejar, importar e analisar) está em brain/API/.
//
// O conteúdo programático é uma árvore de profundidade livre: no topo ficam as matérias da
// prova (cada uma com as questões e o valor da tabela do edital, quando há), e abaixo delas os
// grupos e itens do programa. Um item sem filhos é marcável (concluído ou não).
//
// O arquivo do banco e o JSON são dados de fora: toda falha vira erro com mensagem em
// português (`Str8 *error`, alocada na arena dada), nunca ASSERT. A falha do próprio SQLite
// termina com o diagnóstico dele, em inglês, para o log e a linha de comando: " (SQLite <código
// estendido>: <mensagem>)"; uma interface pode mostrar só o que vem antes. A causa de uma falha
// (o dado, o banco ocupado por outro processo, o próprio banco) vem de db_last_failure. Uma
// conexão é usada por uma thread só.

#ifndef DB_H
#define DB_H

#include "base/base.h"

typedef struct Db Db;

// ---- Abertura, causa das falhas e integridade ---------------------------------------------------
// brain/API/banco-de-dados.md, "O arquivo".

// Quem abre o banco. Muda quanto uma gravação espera por outro processo que esteja gravando (um
// escritor por vez: o SQLite) e se a abertura confere a marca de fechamento sujo do app.
typedef enum Db_Role : u8 {
    DB_ROLE_APP,  // o app (e as capturas): espera 250 ms, porque a interface espera junto; confere
                  // a marca (db_mark_open)
    DB_ROLE_TOOL, // uma ferramenta de linha de comando (a dos agentes, o --importar do app):
                  // espera até 10 s; nunca confere a marca (com o app aberto ela está lá, e cada
                  // chamada pagaria por isso)
} Db_Role;

// A causa de uma falha: o que quem chamou pode fazer a respeito.
typedef enum Db_Failure : u8 {
    DB_FAILURE_DATA,     // o dado, o arquivo de importação ou uma regra do programa: repetir não
                         // resolve
    DB_FAILURE_BUSY,     // outro processo segurava a trava de escrita além da espera do papel
                         // (SQLITE_BUSY): repetir mais tarde resolve, nada mudou
    DB_FAILURE_DATABASE, // o próprio banco: disco, permissão, arquivo corrompido ou de outro
                         // programa, esquema mexido por fora
    DB_FAILURE_CONFLICT, // a escrita condicional (db_guard_revision): o banco mudou depois da
                         // revisão que quem escreve leu; ler de novo e refazer
} Db_Failure;

// O aviso de andamento da abertura (a do app mostra a barra real): `progress(user, feitas, total)`
// depois de abrir e conferir o arquivo (a etapa 1) e depois de cada migração pendente (uma etapa
// cada), na thread que abre.
typedef void Db_OpenProgress(void *user, u32 done, u32 total);

typedef struct Db_OpenOptions {
    Db_Role role;
    Db_OpenProgress *progress; // nulo = nenhum aviso
    void *user;
    // O arquivo inteiro de um banco, já lido (o exemplo embutido do tutorial): com o caminho
    // ":memory:", a conexão nasce com uma cópia dele, só em memória, e segue como qualquer outra
    // (migrações pendentes incluídas). O banco precisa estar fora do modo WAL (journal_mode
    // DELETE): a memória não tem o -wal. Vazio = o banco do caminho.
    Str8 image;
} Db_OpenOptions;

// Abre (ou cria) o banco em `path` (UTF-8; ":memory:" para um banco temporário) e aplica as
// migrações pendentes. Em falha devolve nullptr, escreve o motivo em `error` e a causa em
// `failure` (pode ser nulo). Um banco de versão mais nova que este programa, um banco de outro
// programa, um arquivo que não é banco e um arquivo que só pode ser lido são recusados antes de
// qualquer escrita. Um banco travado por outro processo (o app anterior ainda fechando) é esperado
// na abertura: até 5 s no app, 10 s na ferramenta; aberta, a conexão do app volta à espera curta
// dele (db_set_busy_wait). O arquivo inteiro (PRAGMA quick_check) só é conferido antes de migrar e
// na abertura do app seguinte a um fechamento sujo: um banco corrompido é recusado aí (e por
// db_verify, a pedido); na abertura comum, só quando alguma leitura tropeça nele.
//
// Antes de aplicar a primeira migração pendente de um banco em arquivo que já tinha esquema, a
// abertura confere o arquivo inteiro (um banco corrompido, ou com uma linha que já aponta para um
// registro que não existe, não migra) e copia o banco (VACUUM INTO) para <pasta do
// banco>/backup/<nome>-v<versão>-<AAAAMMDD-HHMMSS>.db (<nome>: o do arquivo, sem .db), deixando só
// as 10 cópias automáticas mais novas dele (outros nomes na pasta nunca são tocados); sem a cópia,
// não migra. Cada migração roda numa transação com as chaves estrangeiras desligadas (reconstruir
// uma tabela-pai não apaga as filhas) e é desfeita inteira se deixar uma linha apontando para um
// registro que não existe.
[[nodiscard]] Db *db_open_with(Arena *arena, Str8 path, const Db_OpenOptions *options,
                               Db_Failure *failure, Str8 *error);
// db_open_with com o papel DB_ROLE_APP.
[[nodiscard]] Db *db_open(Arena *arena, Str8 path, Str8 *error);
void db_close(Db *db);

// A pasta do arquivo do banco (a de backup/ e arquivos/), sem a barra do fim, em `arena`; vazia num
// banco em memória ou temporário. Como toda chamada, esquece a causa da falha anterior.
[[nodiscard]] Str8 db_folder(Db *db, Arena *arena);
// O caminho do arquivo do banco; vazio num banco em memória.
[[nodiscard]] Str8 db_file(Db *db, Arena *arena);

// A causa da falha da última chamada desta conexão que devolveu false com erro. Vale logo depois
// dela, antes de qualquer outra chamada (cada função pública a esquece ao começar). Com
// DB_FAILURE_BUSY, nada foi gravado e a mesma chamada pode ser repetida (o app as põe numa fila; a
// ferramenta dos agentes sai com o código de "ocupado").
[[nodiscard]] Db_Failure db_last_failure(const Db *db);

// Liga ou desliga a espera pela trava de escrita de outro processo (o busy_timeout do papel da
// conexão: 250 ms no app, 10 s na ferramenta). Sem espera, uma gravação que acha o banco ocupado
// falha na hora com DB_FAILURE_BUSY: é o que a fila do app usa ao refazer, para não prender o
// quadro enquanto um agente importa. Volta à espera do papel com `wait` = true.
void db_set_busy_wait(Db *db, bool wait);

// Confere o banco inteiro: a estrutura do arquivo e as restrições (PRAGMA quick_check) e as
// chaves estrangeiras (nenhuma linha aponta para um registro que não existe). Lê o arquivo todo
// (cerca de 0,5 s em 130 MB). false com o primeiro problema em `error` (causa
// DB_FAILURE_DATABASE) ou com a falha da própria leitura.
[[nodiscard]] bool db_verify(Db *db, Arena *arena, Str8 *error);

// A marca de fechamento sujo: o app grava ao receber o banco (db_mark_open) e apaga ao fechar
// (db_mark_closed). Se o app cai ou o computador desliga, a marca fica, e a abertura seguinte do
// app (DB_ROLE_APP) confere o arquivo inteiro antes de escrever. Fica em configuracao, chave
// "app_aberto" ("AAAA-MM-DD HH:MM:SS <ficha>": o instante local e uma ficha aleatória), que
// db_set_setting recusa. db_mark_closed apaga só a marca que esta conexão gravou: com duas
// instâncias do app no mesmo banco, a que fecha primeiro não apaga a da outra (a última marca
// gravada é a que vale). A ferramenta dos agentes nunca grava a marca.
[[nodiscard]] bool db_mark_open(Db *db, Arena *arena, Str8 *error);
[[nodiscard]] bool db_mark_closed(Db *db, Arena *arena, Str8 *error);

// Tamanho máximo de um arquivo de importação (edital, cronograma, materiais ou notas; os arquivos
// que as notas citam têm os limites delas, na seção "Notas"). Um edital real tem dezenas de KB, e
// um cronograma de 400 dias, cerca de 1 MB; o teto só barra arquivos que não são de importação.
// Quem lê o arquivo (import_read, src/import/) usa o mesmo teto para não ler além dele.
#define DB_IMPORT_MAX_BYTES MB(8)

// ---- Relatório de importação --------------------------------------------------------------------
// brain/API/conteudo/README.md, "O que a importação devolve". Toda importação (e a conferência de
// um arquivo: db_json_format, db_note_files, db_question_files) deixa um relatório na conexão.
// Recusado o arquivo, `error` continua com a primeira falha ("caminho: motivo", a mensagem para
// gente), e o relatório traz todas, até DB_IMPORT_MAX_FAILURES, na ordem do arquivo, cada uma com o
// caminho JSON e um código estável: as da forma do arquivo saem todas de uma vez; as que dependem
// do banco (referências a objetos importados, arquivo velho, progresso do dono) aparecem quando a
// forma está certa. Aceito, o relatório diz o que aconteceu com cada objeto do arquivo.

#define DB_IMPORT_MAX_FAILURES 50u

typedef struct Db_ImportFailure {
    Str8 path;    // o caminho JSON, com índices a partir de 0 ("questoes[3].gabarito"); vazio: o
                  // arquivo inteiro
    Str8 code;    // "arquivo", "formato", "ausente", "desconhecido", "repetido", "tipo", "valor",
                  // "faixa", "tamanho", "vazio", "texto", "regra", "referencia", "arquivo_citado",
                  // "passado", "conflito" ou "protegido" (brain/API/conteudo/README.md)
    Str8 message; // o motivo, em português ("campo obrigatório ausente")
} Db_ImportFailure;

typedef struct Db_ImportObject {
    Str8 kind;    // "edital", "cargo", "item", "dia", "descarte", "material", "nota", "texto_base",
                  // "questao", "bateria", "simulado", "observacao" ou "objetivo"
    Str8 key;     // a chave dele no formato (um dia: a data; um descarte: "data/bloco"; um
                  // objetivo: "data/bloco/tarefa"; um item: a chave completa)
    Str8 outcome; // "novo", "alterado", "igual", "apagado" ou "ausente" (o arquivo manda apagar
                  // o que não existia: nada muda); um objetivo: "concluido", "reaberto" ou "igual"
} Db_ImportObject;

typedef struct Db_ImportReport {
    Db_ImportFailure *failures; // vazio com o arquivo aceito, ou quando a falha não é dele (o
                                // banco ocupado, o próprio banco, o instante de quem chama)
    u32 failure_count;
    bool more_failures;       // o arquivo tem mais falhas que estas
    Db_ImportObject *objects; // na ordem do arquivo; os apagados de "apagar" no fim
    u32 object_count;
} Db_ImportReport;

// O relatório da última chamada desta conexão. Vale logo depois dela, como db_last_failure (cada
// função pública o esvazia ao começar); os textos moram na arena dada à chamada.
[[nodiscard]] Db_ImportReport db_last_import_report(const Db *db);

// Os códigos de falha, cada um com o que quer dizer (para a ajuda da ferramenta dos agentes e os
// testes): a lista inteira, na ordem de brain/API/conteudo/README.md, em `count` o tamanho.
typedef struct Db_ImportCode {
    const char *code;
    const char *meaning; // em português: o que fazer para resolver
} Db_ImportCode;

[[nodiscard]] const Db_ImportCode *db_import_codes(u32 *count);

typedef struct Db_ImportStats {
    Str8 cargo_key; // chave completa do cargo importado
    Str8 cargo_name;
    u32 materias; // itens do topo
    u32 itens;    // todos os itens da árvore
    u32 folhas;   // itens marcáveis
} Db_ImportStats;

// Importa um edital no formato JSON de brain/API/conteudo/edital.md, numa transação: ou tudo entra,
// ou nada. O edital é criado ou atualizado; o cargo é apagado e recriado com a árvore do arquivo.
// As marcações de concluído ficam (são presas às chaves, que o arquivo mantém estáveis). O primeiro
// cargo importado vira o cargo ativo. `stats` pode ser nullptr. Arquivo inválido: a primeira falha,
// na ordem do arquivo, sai em `error` com o caminho JSON e o motivo ("materias[3].itens[1].chave:
// ..."), pronta para mostrar a quem montou o arquivo, e todas vão para o relatório
// (db_last_import_report), como em toda importação; aceito, o relatório diz o que aconteceu com o
// edital, o cargo e cada item.
[[nodiscard]] bool db_import_edital(Db *db, Arena *arena, Str8 json, Db_ImportStats *stats,
                                    Str8 *error);

// ---- Dia de estudo ----------------------------------------------------------------------------
// O dia de estudo vira na hora da preferência "dia_vira_as" ("HH:MM", de "00:00" a "11:59";
// ausente = "00:00", a meia-noite; até a migração 37, "04:00"): um instante antes dela conta para o
// dia anterior (com "04:00", a sessão das 23h50 e a das 00h30 são do mesmo dia de estudo). Seguem
// esta regra, iguais: o "hoje" do app, a regra de dia passado de db_import_cronograma, o dia de
// db_study_seconds_on e as visões de análise (brain/API/analise.md). db_set_setting recusa
// "dia_vira_as" fora do formato. O app lê a preferência ao abrir (db_get_setting) e calcula o dia
// de estudo pelo relógio local com a mesma regra.

// ---- Importação ---------------------------------------------------------------------------------

// Lê o campo "formato" de um arquivo JSON ("concurseiro-edital", "concurseiro-cronograma",
// "concurseiro-materiais", "concurseiro-notas", "concurseiro-questoes",
// "concurseiro-observacoes", "concurseiro-conclusoes"), para o --importar escolher a função. Faz a
// mesma conferência das importações (UTF-8, JSON padrão) e devolve false com `error` preenchido (e
// a falha no relatório de importação) se ela falhar ou se "formato" não for um texto. O valor volta
// como está no arquivo (em `arena`): quem chama recusa o que não conhece.
[[nodiscard]] bool db_json_format(Db *db, Arena *arena, Str8 json, Str8 *format, Str8 *error);

// Diz se outra conexão (outro processo: um agente que rodou --importar) gravou no banco desde a
// chamada anterior. É barata (PRAGMA data_version, sem ler páginas) e serve para o app recarregar
// o que mostra quando a janela ganha foco e ao entrar numa tela; não é para cada quadro. A
// primeira chamada devolve false; falha da consulta também devolve false.
[[nodiscard]] bool db_changed_elsewhere(Db *db);

// ---- Preferências -----------------------------------------------------------------------
// Pares chave/valor do app (tema, escala, reduzir movimento, a virada do dia de estudo...). A
// chave "cargo_ativo" é do banco e não pode ser escrita por aqui; "dia_vira_as" só aceita "HH:MM"
// de "00:00" a "11:59" (seção "Dia de estudo").

// Lê uma preferência. Devolve false com `error` vazio quando ela não existe.
[[nodiscard]] bool db_get_setting(Db *db, Arena *arena, Str8 key, Str8 *value, Str8 *error);
[[nodiscard]] bool db_set_setting(Db *db, Arena *arena, Str8 key, Str8 value, Str8 *error);

// Um lote: várias importações numa transação só. db_batch_begin abre a transação de escrita
// (esperando a trava como qualquer escrita); cada importação (db_import_*, import_json) vira um
// ponto de salvamento dentro dela, de modo que uma recusada se desfaz sozinha e as outras ficam, e
// as seguintes enxergam o que as anteriores gravaram. db_batch_end(true) confirma tudo (false
// desfaz tudo: é como a ferramenta dos agentes confere arquivos, `validar`, e como `importar
// --lote` volta atrás). Não chame outras gravações no meio.
[[nodiscard]] bool db_batch_begin(Db *db, Arena *arena, Str8 *error);
[[nodiscard]] bool db_batch_end(Db *db, Arena *arena, bool commit, Str8 *error);

// ---- Os domínios
// --------------------------------------------------------------------------------- Um cabeçalho
// por domínio, na ordem em que um usa os tipos do outro (inclua só este).
#include "db/db_edital.h"
#include "db/db_diario.h"
#include "db/db_pedido.h"
#include "db/db_crono.h"
#include "db/db_material.h"
#include "db/db_nota.h"
#include "db/db_questao.h"
#include "db/db_simulado.h"
#include "db/db_evolucao.h"
#include "db/db_agente.h"
#include "db/db_notificacao.h"
#include "db/db_discursiva.h"
#include "db/db_assistente.h"
#include "db/db_personalizacao.h"
#include "db/db_tinta.h"

#endif // DB_H
