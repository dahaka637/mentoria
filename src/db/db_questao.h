// db_questao.h — as questões objetivas, as baterias, a aba Questões e os tipos das discursivas que
// os simulados usam (db_questao.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_QUESTAO_H
#define DB_QUESTAO_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Questões, baterias, simulados e evolução ---------------------------------------------------
// O banco de questões (múltipla escolha ou certo/errado, ligadas aos itens do edital), as baterias
// (conjuntos ordenados de questões, ligados a um bloco do Cronograma), os simulados (prova com
// tempo, nota pela regra do edital) e as leituras da Evolução. Quem escreve questões, baterias,
// simulados e observações são os agentes, por arquivos "concurseiro-questoes" e
// "concurseiro-observacoes" (brain/API/conteudo/observacoes.md); o dono
// responde (tentativas), marca para revisão e faz as sessões de simulado. As tentativas são
// imutáveis: cada resposta é um evento, repetir não sobrescreve, e só a dificuldade percebida se
// grava depois. A tela lê as mesmas visões v_* dos agentes (brain/API/analise.md): o que o agente
// conta é o que o dono vê.
//
// Regras que as leituras seguem iguais:
// - Só conta (acerto, feitas, acervo) a questão `validada` e viva; suspensa, anulada e excluída
//   ficam fora das contas, e as tentativas dela continuam guardadas.
// - "Primeira tentativa" é a primeira da questão em qualquer contexto (treino ou simulado); as
//   repetições vêm à parte (o acerto de questão memorizada não infla o domínio). Dentro de uma
//   bateria, a tentativa da questão é a primeira feita naquela bateria.
// - Uma sessão de simulado aberta não deixa ver a correção: gabarito, explicações e a nota só saem
//   depois da entrega (db_simulado_deliver); as tentativas dela são gravadas na entrega.
// - Instantes "AAAA-MM-DD HH:MM:SS" (hora local) e dias "AAAA-MM-DD" (dia de estudo) vêm de quem
//   chama; o banco não lê o relógio nas gravações.

#define DB_QUESTION_ALTERNATIVES_MAX 5
#define DB_QUESTION_ORIGINS          4     // real, adaptada, gerada, usuario (questao_origem)
#define DB_ATTEMPT_MAX_SECONDS       86400 // tempo de uma resposta
#define DB_BATTERY_QUESTIONS_MAX     100
#define DB_SIMULADO_QUESTIONS_MAX    300
#define DB_SIMULADO_CALC_VERSION     1 // a regra da nota: acertos × valor da matéria
#define DB_EVO_MIN_WEEK_SAMPLE       8 // um ponto do gráfico: 8 questões na matéria na semana
#define DB_EVO_MIN_CRITICAL_SAMPLE   5 // um ponto crítico: 5 primeiras tentativas no tópico

typedef struct Db_QuestionImportStats {
    Str8 batch_key;    // lote.chave do arquivo
    Str8 author;       // lote.autor: "claude", "codex" ou "dono"
    u32 new_count;     // questões criadas (e recriadas sobre uma lápide)
    u32 changed_count; // alteradas (de conteúdo ou só de estado)
    u32 same_count;    // iguais ao que estava (não mudam, nem o autor)
    u32 deleted_count; // apagados: questões, baterias e simulados juntos
    u32 texts;         // textos-base novos ou alterados
    u32 batteries;     // baterias novas ou alteradas
    u32 simulados;     // simulados novos ou alterados
} Db_QuestionImportStats;

// Importa um arquivo "concurseiro-questoes" (textos-base, questões, baterias, simulados e o que
// apagar) numa transação: ou tudo entra, ou nada. Uma questão alterada guarda a versão nova em
// questao_versao (a tentativa guarda a versão que viu); uma questão com tentativas que muda o
// gabarito ou o formato exige "motivo_versao" no arquivo. Bateria e simulado só levam questões
// validadas; o simulado respeita as questões por matéria do edital. A falha vem como "caminho:
// motivo" ("questoes[2].alternativas[1].texto: ..."). `now`: o instante da importação. `stats`
// pode ser nullptr.
[[nodiscard]] bool db_import_questoes(Db *db, Arena *arena, Str8 json, Str8 now,
                                      Db_QuestionImportStats *stats, Str8 *error);

// As imagens que o arquivo de questões `json` cita ("imagens" de cada texto-base e de cada questão,
// migração 17), sem repetir, na ordem do arquivo, em `arena` (todas com `image`): como
// db_note_files, só os caminhos que db_note_path_problem aceita. Quem importa lê cada uma e confere
// que decodifica (src/import/import.c), e entrega a lista a db_import_questoes_files.
[[nodiscard]] bool db_question_files(Db *db, Arena *arena, Str8 json, Db_NoteFile **files,
                                     u32 *count, Str8 *error);

// db_import_questoes com as imagens lidas: o enunciado e a explicação de uma questão e o markdown
// de um texto-base mostram só as imagens que vieram com eles (`![legenda](nome.png)`), e cada
// imagem que veio aparece no texto. db_import_questoes é esta sem arquivos.
[[nodiscard]] bool db_import_questoes_files(Db *db, Arena *arena, Str8 json,
                                            const Db_NoteFile *files, u32 file_count, Str8 now,
                                            Db_QuestionImportStats *stats, Str8 *error);

typedef struct Db_ObservationImportStats {
    Str8 batch_key;
    Str8 author;
    u32 new_count;
    u32 same_count; // iguais ao que estava
} Db_ObservationImportStats;

// Importa um arquivo "concurseiro-observacoes" (as observações do agente na Evolução), numa
// transação. Uma observação é registro: a chave que já existe com outro texto é recusada.
[[nodiscard]] bool db_import_observacoes(Db *db, Arena *arena, Str8 json, Str8 now,
                                         Db_ObservationImportStats *stats, Str8 *error);

typedef struct Db_ConclusionImportStats {
    Str8 author;
    u32 done_count;     // objetivos concluídos (novos, ou com outro instante ou nota)
    u32 reopened_count; // reabertos
    u32 same_count;     // já estavam assim
} Db_ConclusionImportStats;

// Importa um arquivo "concurseiro-conclusoes": os objetivos do Cronograma que só o agente conclui
// (crono_tarefa.conclui = 'agente'), concluídos ou reabertos, com a nota dele, numa transação. Um
// objetivo fora do plano ou do dono é recusado.
[[nodiscard]] bool db_import_conclusoes(Db *db, Arena *arena, Str8 json, Str8 now,
                                        Db_ConclusionImportStats *stats, Str8 *error);

// ---- Questões: tipos ----

typedef struct Db_QuestionAlternative {
    Str8 letter; // "A" a "E"
    Str8 text;
    Str8 explanation; // por que está certa ou errada (vazia numa sessão de simulado aberta)
} Db_QuestionAlternative;

// Uma tentativa (uma resposta). Imutável, menos `perceived`.
typedef struct Db_Attempt {
    i64 id;
    Str8 question;
    i32 version; // a versão da questão que o dono viu
    i32 number;  // 1 = a primeira tentativa da questão (qualquer contexto)
    Str8 answer; // "A".."E", "certo" ou "errado"
    bool correct;
    i32 seconds;
    Str8 perceived; // "", "facil", "media" ou "dificil" (db_set_attempt_difficulty)
    Str8 context;   // "treino" ou "simulado"
    Str8 battery;   // chave da bateria; vazia = fora de bateria (ou simulado)
    i64 session;    // sessão de simulado; 0 = treino
    Str8 at;        // quando respondeu
} Db_Attempt;

typedef struct Db_Question {
    Str8 key;
    i32 version;
    Str8 format;      // "multipla" ou "certo_errado"
    Str8 statement;   // markdown
    Str8 answer;      // o gabarito ("B", "certo"); vazio numa sessão de simulado aberta
    Str8 explanation; // markdown; vazia numa sessão de simulado aberta
    Str8 text_key;    // texto-base (vazios = nenhum)
    Str8 text_title;
    Str8 text_markdown;
    // As imagens que o markdown cita (migração 17), na ordem do nome: as do enunciado e da
    // explicação, e as do texto-base.
    Db_NoteImage *images;
    u32 image_count;
    Db_NoteImage *text_images;
    u32 text_image_count;
    Str8 difficulty;      // estimada: "facil", "media" ou "dificil"
    Str8 difficulty_name; // "Fácil"
    Str8 origin;          // "real", "adaptada", "gerada" ou "usuario"
    Str8 origin_name;     // "Prova real", "Gerada por IA"...
    Str8 banca;           // vazios (e 0) quando não há: nunca na gerada
    i32 year;
    Str8 orgao;
    Str8 cargo;
    Str8 prova;
    i32 number;
    Str8 source;
    Str8 state;      // "candidata", "validada", "suspensa" ou "anulada"
    Str8 validation; // como foi validada; vazia sem validação
    Str8 validated_on;
    Str8 author;
    Str8 materia; // chave da matéria do item principal
    Str8 materia_name;
    Str8 topic;       // o item principal (chave completa)
    Str8 topic_label; // caminho abaixo da matéria ("Concordância › Verbal"); o nome da matéria
                      // quando a questão é da matéria inteira
    Db_QuestionAlternative *alternatives; // vazia no certo/errado
    u32 alternative_count;
    Str8 marked_at;     // vazio = não marcada para revisão
    u32 attempt_count;  // todas as tentativas, de qualquer contexto
    bool answered;      // há tentativa no contexto pedido (a bateria; a primeira dela)...
    Db_Attempt attempt; // ...e é esta
} Db_Question;

// ---- Questões: a aba ----

typedef struct Db_QuestionOrigin {
    Str8 key;  // "real"...
    Str8 name; // "Prova real"
} Db_QuestionOrigin;

// Uma bateria com o andamento: a linha de "Hoje", do histórico e o cartão do bloco do Cronograma.
// "Feita" é a questão com tentativa na bateria; o acerto é o da primeira tentativa de cada uma.
typedef struct Db_BatterySummary {
    Str8 key;
    Str8 title;
    Str8 objective;  // vazio = nenhum
    Str8 block_date; // o bloco do Cronograma que a cita (o primeiro, pela data); vazios = avulsa
    Str8 block_key;
    i32 planned_minutes; // minutos do bloco; 0 sem bloco
    Str8 materia;        // chave, quando todas as questões são de uma matéria; vazia senão
    u32 total;           // questões na bateria
    u32 done;
    u32 correct;
    u32 marked;       // marcadas para revisão
    i64 seconds;      // soma do tempo das tentativas
    Str8 started_at;  // a primeira tentativa; vazio = não começada
    Str8 last_at;     // a última
    Str8 finished_at; // quando a última questão foi respondida; vazio = não terminada
    u32 origin_counts[DB_QUESTION_ORIGINS]; // questões por origem, na ordem de
                                            // Db_QuestionsHome.origins
    Str8 banca;   // a banca mais comum entre as reais; vazia = nenhuma real
    i32 year_min; // anos das reais; 0 = nenhuma
    i32 year_max;
    // As discursivas da bateria (migração 42), depois das objetivas (`total`, `done` e `correct`
    // são só as objetivas), pela última resposta de cada uma.
    u32 discursives;          // quantas
    u32 discursives_answered; // com resposta
    u32 discursives_done;     // feitas: a curta respondida, a longa corrigida
    u32 short_graded;         // as curtas respondidas (contam nos acertos, com as objetivas)
    u32 short_correct;        // dessas, as certas
    // A nota geral (centésimos de ponto): a objetiva vale 1 ponto; a discursiva, o valor que o
    // agente deu, vezes a fração obtida. points_max é a soma dos valores de todas (o denominador
    // completo: a nota é parcial enquanto falta responder ou corrigir).
    i64 points;
    i64 points_max;
    // O tempo de escrita das discursivas (a última resposta de cada uma; `seconds` é só o das
    // objetivas): o tempo da bateria é a soma dos dois.
    i64 discursive_seconds;
} Db_BatterySummary;

// As discursivas longas (discursiva, redação, peça) de um grupo do acervo: o resultado delas é uma
// nota, que fica fora do acerto % (a "nota média das discursivas").
typedef struct Db_EssayStats {
    u32 total;  // as longas entre as questões do grupo
    u32 graded; // as corrigidas (pela última resposta)
    u32 points; // a soma das notas das corrigidas, em milésimos da máxima (a média: points/graded)
} Db_EssayStats;

// O acervo de um assunto (ou da matéria inteira, no grupo Geral). As discursivas contam como
// questões: no total e nas feitas; a curta, também no acerto (graded); as longas, na nota média
// (essays).
typedef struct Db_QuestionTopicRow {
    Str8 item; // o assunto (filho da matéria); a própria matéria no Geral
    Str8 name; // nome do assunto (o da matéria no Geral: a tela escreve "Geral")
    bool general;
    u32 total;
    u32 origin_counts[DB_QUESTION_ORIGINS];
    u32 done;    // questões com ao menos uma tentativa (a discursiva: uma resposta)
    u32 graded;  // as que contam no acerto: as objetivas feitas e as curtas respondidas
    u32 correct; // dessas, as certas (a objetiva, na primeira tentativa; a curta, na última)
    Db_EssayStats essays;
} Db_QuestionTopicRow;

typedef struct Db_QuestionMateriaRow {
    Str8 materia;
    Str8 name;
    u32 total;
    u32 origin_counts[DB_QUESTION_ORIGINS];
    u32 done;
    u32 graded;
    u32 correct;
    Db_EssayStats essays;
    Db_QuestionTopicRow
        *topics; // Geral primeiro (se houver), depois os assuntos na ordem do edital
    u32 topic_count;
} Db_QuestionMateriaRow;

typedef struct Db_QuestionsHome {
    Db_QuestionOrigin origins[DB_QUESTION_ORIGINS];
    Db_BatterySummary *today; // as baterias dos blocos de `today`, na ordem do dia
    u32 today_count;
    Db_QuestionMateriaRow *materias; // todas as matérias do cargo ativo, na ordem do edital
    u32 materia_count;
    Db_BatterySummary *history; // as baterias com tentativa que não são de hoje, da mais recente
    u32 history_count;          // (até 20)
    u32 stock_total;            // o acervo (as questões e as discursivas validadas do cargo ativo)
    u32 stock_origin[DB_QUESTION_ORIGINS];
    u32 done;    // com tentativa (a discursiva: com resposta)
    u32 graded;  // as que contam no acerto (as objetivas feitas e as curtas respondidas)
    u32 correct; // dessas, as certas
    Db_EssayStats essays;
    u32 wrong_to_review; // questões cuja última tentativa foi errada
    u32 marked_count;    // marcadas para revisão
} Db_QuestionsHome;

// A aba Questões: as baterias dos blocos do dia de estudo `today`, o acervo por matéria e assunto,
// o histórico e os números de "Para rever". Sem cargo ativo: false com `error` vazio. Chame ao
// entrar na tela e quando db_changed_elsewhere disser que outro processo gravou; nunca durante o
// quadro.
[[nodiscard]] bool db_load_questions_home(Db *db, Arena *arena, Str8 today, Db_QuestionsHome *out,
                                          Str8 *error);

// ---- Questões: resolver ----

typedef struct Db_Battery {
    Db_BatterySummary summary;
    Db_Question *questions; // na ordem da bateria; `answered`/`attempt` = a tentativa nela
    u32 question_count;
} Db_Battery;

// Abre a bateria `key` (viva, do cargo ativo): as questões em ordem, com texto-base, alternativas,
// gabarito e explicação (o treino mostra a correção depois da resposta; a tela é quem espera).
// Bateria que não existe ou foi excluída: erro.
[[nodiscard]] bool db_load_battery(Db *db, Arena *arena, Str8 key, Db_Battery *out, Str8 *error);

// As questões do item `item` (assunto, tópico ou matéria) e abaixo dele, validadas e vivas, na
// ordem do edital (a lista do acervo). `attempt`/`answered` = a última tentativa.
typedef struct Db_QuestionList {
    Db_Question *questions;
    u32 count;
} Db_QuestionList;
[[nodiscard]] bool db_load_questions_of_item(Db *db, Arena *arena, Str8 item, Db_QuestionList *out,
                                             Str8 *error);

// Uma resposta de treino como a tela a mostrou.
typedef struct Db_AttemptNew {
    Str8 question;
    i32 version;    // a versão da questão que a tela mostrou (Db_Question.version); 0 = a atual
    Str8 answer;    // "A".."E" (múltipla escolha) ou "certo"/"errado"
    i32 seconds;    // de 0 a DB_ATTEMPT_MAX_SECONDS
    Str8 perceived; // a dificuldade escolhida antes de responder: "", "facil", "media", "dificil"
    Str8 battery;   // vazia = fora de bateria; senão a questão precisa estar nela
    Str8 now;       // "AAAA-MM-DD HH:MM:SS"
} Db_AttemptNew;

// Grava uma resposta de treino (um evento novo; repetir não sobrescreve), com a versão que o dono
// viu e a dificuldade numa transação só. Só questão validada e viva se responde. Com `version` > 0
// e a questão já em outra versão (um agente a mudou com a tela aberta), recusa, sem gravar: a
// correção seria a do gabarito novo, e a tela mostraria a do antigo. `out` (pode ser nullptr)
// recebe a tentativa, com `correct`.
[[nodiscard]] bool db_add_attempt(Db *db, Arena *arena, const Db_AttemptNew *in, Db_Attempt *out,
                                  Str8 *error);

// Grava a dificuldade percebida da tentativa `id` depois de responder: "facil", "media" ou
// "dificil"; vazia tira a escolha (o desfazer). A única coisa de uma tentativa que muda.
[[nodiscard]] bool db_set_attempt_difficulty(Db *db, Arena *arena, i64 id, Str8 perceived,
                                             Str8 *error);

// Marca (marked = true, desde `at`) ou desmarca a questão para revisão. Para desfazer uma
// desmarcação, passe o instante antigo (Db_Question.marked_at); ao desmarcar, `at` é ignorado.
// Questão que não existe: erro.
[[nodiscard]] bool db_set_question_marked(Db *db, Arena *arena, Str8 question, bool marked, Str8 at,
                                          Str8 *error);

// ---- Questões: o fim da bateria ----

typedef struct Db_BatteryTopicResult {
    Str8 item;  // o item principal das questões (chave completa)
    Str8 label; // caminho abaixo da matéria
    u32 total;  // questões da bateria nele
    u32 correct;
    u32 before_total;   // as tentativas dele em outras baterias e fora delas, antes desta
    u32 before_correct; // (as primeiras tentativas; "Antes" na tela)
} Db_BatteryTopicResult;

typedef struct Db_BatteryAnswer {
    u32 ordinal; // 1 a N, na ordem da bateria
    Str8 question;
    Str8 excerpt; // o começo do enunciado (até 160 caracteres)
    Str8 topic_label;
    bool answered;
    bool correct;
    Str8 answer;     // o que o dono marcou; vazio = não respondeu
    Str8 key_answer; // o gabarito
    i32 seconds;
    Str8 perceived;
    bool marked;
} Db_BatteryAnswer;

typedef struct Db_BatteryResult {
    Db_BatterySummary summary;
    u32 answered;
    u32 correct;
    u32 wrong;
    u32 unanswered;
    u32 marked;
    i64 seconds;             // = summary.seconds
    i32 seconds_average;     // por questão respondida; 0 sem resposta
    u32 best_streak;         // a maior sequência de certas, na ordem da bateria
    u32 perceived_counts[3]; // fácil, média, difícil
    u32 perceived_unset;
    Db_BatteryTopicResult *topics; // na ordem do edital
    u32 topic_count;
    Db_BatteryAnswer *answers; // na ordem da bateria
    u32 answer_count;
} Db_BatteryResult;

// O resumo de uma bateria (feita ou em andamento): acerto, tempo, por tópico, erradas e marcadas.
[[nodiscard]] bool db_load_battery_result(Db *db, Arena *arena, Str8 key, Db_BatteryResult *out,
                                          Str8 *error);

// ---- Discursivas: os tipos que os simulados também usam (o resto em "Questões discursivas") ----

typedef enum : u8 {
    DB_DISC_CURTA,
    DB_DISC_DISCURSIVA,
    DB_DISC_REDACAO,
    DB_DISC_PECA,
    DB_DISC_KIND_COUNT,
} Db_DiscursiveKind;

// O nome do tipo ("Resposta curta", "Redação").
Str8 db_discursive_kind_label(Db_DiscursiveKind kind);

// O estado da última resposta (ou de uma): nenhuma, esperando o agente, a curta conferida (certa ou
// errada, no veredito: pelo app ou pelo dono), corrigida pelo agente.
typedef enum : u8 {
    DB_DISC_NONE,
    DB_DISC_PENDING,
    DB_DISC_CHECKED,
    DB_DISC_CORRECTED,
} Db_DiscursiveState;

typedef enum : u8 {
    DB_VERDICT_NONE,
    DB_VERDICT_RIGHT,   // certa
    DB_VERDICT_PARTIAL, // parcial
    DB_VERDICT_WRONG,   // errada
} Db_Verdict;

#endif // DB_QUESTAO_H
