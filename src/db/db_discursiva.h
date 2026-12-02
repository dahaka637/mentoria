// db_discursiva.h — as questões discursivas (as respostas, a conferência, as correções, o rascunho)
// (db_discursiva.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_DISCURSIVA_H
#define DB_DISCURSIVA_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Questões discursivas -----------------------------------------------------------------------
// (migração 36; brain/API/conteudo/discursivas.md). Um domínio ao lado das objetivas: a curta
// (o app confere contra as respostas aceitas), a discursiva, a redação e a peça (a folha da prova,
// com os limites de linhas, o padrão de resposta e a grade de critérios). O dono escreve
// (db_discursive_answer_add, imutável) e o agente corrige pelo arquivo "concurseiro-correcoes"
// (db_import_correcoes): o veredito, a nota, os critérios, os apontamentos ancorados em trechos da
// resposta e o documento livre. Nada disso entra no acerto das objetivas.

// (Db_DiscursiveKind, Db_DiscursiveState e Db_Verdict ficam antes dos simulados, que os usam.)

// Uma discursiva na lista da aba (as do cargo em uso, validadas), com a última resposta.
typedef struct Db_DiscursiveSummary {
    Str8 key;
    Db_DiscursiveKind kind;
    Str8 title;
    Str8 materia_name;
    Str8 rotulo;              // o lugar no edital ("Licitação › Modalidades")
    i32 lines_min, lines_max; // 0 = sem (a curta não tem folha)
    i32 minutes;              // o tempo sugerido; 0 = sem
    u32 answers;
    Db_DiscursiveState state; // o da última resposta
    Db_Verdict verdict;
    i32 grade, grade_max; // a nota da última correção (centésimos); grade_max 0 = sem nota
    Str8 origin;          // "gerada", "real"...
    Str8 origin_name;     // "Gerada por IA", "Prova real"...
    Str8 item;            // o item principal (chave completa): o subtópico na lista do assunto
    i32 value;            // numa bateria, o valor dela (centésimos de ponto); 0 fora
    Str8 materia;         // a chave da matéria
    Str8 marked_at;       // marcada para revisão desde (vazio = não)
    i32 seconds;          // o tempo de escrita da última resposta; 0 sem resposta
} Db_DiscursiveSummary;

typedef struct Db_DiscursiveList {
    Db_DiscursiveSummary *items; // na ordem do edital, depois o título
    u32 count;
} Db_DiscursiveList;

// As discursivas validadas do cargo em uso, as curtas primeiro (a lista do acervo, depois das
// objetivas). `item` vazio: todas; com `general`, as presas à matéria `item` (a ligação principal,
// o grupo Geral do acervo); sem, as ligadas ao item ou abaixo dele por qualquer ligação. Sem cargo:
// a lista vazia.
[[nodiscard]] bool db_load_discursives(Db *db, Arena *arena, Str8 item, bool general,
                                       Db_DiscursiveList *out, Str8 *error);

// As discursivas da bateria `battery` (migração 42), na ordem dela, com o valor de cada uma
// (`value`). Bateria sem discursivas (ou que não existe): a lista vazia.
[[nodiscard]] bool db_load_battery_discursives(Db *db, Arena *arena, Str8 battery,
                                               Db_DiscursiveList *out, Str8 *error);

typedef struct Db_DiscursiveCriterion {
    Str8 name;
    i32 points; // centésimos
    Str8 description;
} Db_DiscursiveCriterion;

// Uma resposta na lista da questão (a mais velha primeiro).
typedef struct Db_DiscursiveAttempt {
    i64 id;
    u32 number;
    Str8 sent_at;
    i32 seconds;
    u32 chars;
    u32 lines;
    Db_DiscursiveState state;
    Db_Verdict verdict;
    i32 grade, grade_max;
} Db_DiscursiveAttempt;

typedef struct Db_Discursive {
    Str8 key;
    Db_DiscursiveKind kind;
    u32 version;
    Str8 title;
    Str8 theme;                     // vazio = sem
    Str8 statement;                 // markdown
    Str8 base_title, base_markdown; // o texto-base (vazio = sem)
    Str8 standard;                  // o padrão de resposta (markdown; vazio = sem)
    Str8 *accepted;                 // a curta: as respostas aceitas
    u32 accepted_count;
    i32 lines_min, lines_max, minutes;
    Str8 difficulty, origin, banca, orgao, prova; // nomes ("Média", "Prova real")
    i32 year;
    Str8 materia_name, rotulo;
    Db_DiscursiveCriterion *criteria;
    u32 criterion_count;
    Db_DiscursiveAttempt *attempts;
    u32 attempt_count;
    Str8 marked_at; // marcada para revisão desde (vazio = não; migração 41)
    Str8 materia;   // a chave da matéria (o ladrilho dela)
} Db_Discursive;

// A discursiva `key` (viva, do cargo em uso) com a grade e as respostas. `*found` false: não há.
[[nodiscard]] bool db_load_discursive(Db *db, Arena *arena, Str8 key, Db_Discursive *out,
                                      bool *found, Str8 *error);

typedef enum : u8 {
    DB_MARK_ERROR,      // erro (vermelho)
    DB_MARK_ATTENTION,  // atenção (âmbar)
    DB_MARK_GOOD,       // acerto (verde)
    DB_MARK_SUGGESTION, // sugestão (azul)
} Db_MarkKind;

// Um apontamento: o trecho da resposta em bytes do texto [begin, end).
typedef struct Db_DiscursiveMark {
    u32 number;
    Db_MarkKind kind;
    u32 begin, end;
    Str8 category; // vazio = sem
    Str8 title;
    Str8 comment;    // markdown (vazio = sem)
    Str8 suggestion; // vazio = sem
} Db_DiscursiveMark;

typedef struct Db_DiscursiveScore {
    Str8 name;
    i32 grade, max; // centésimos
    Str8 comment;
} Db_DiscursiveScore;

// A formatação de uma resposta: um byte por byte do texto, com as marcas do caractere e, num
// '\n', o estilo do parágrafo que ele abre (o do primeiro à parte). Os mesmos bits do texto rico
// da UI (UI_RICH_*, ui.h; o app confere que batem). No banco, vira o JSON da coluna formatacao
// (brain/API/conteudo/discursivas.md, "A formatação da resposta").
enum : u8 {
    DB_DISC_BOLD = 1u << 0u,
    DB_DISC_ITALIC = 1u << 1u,
    DB_DISC_UNDERLINE = 1u << 2u,
    DB_DISC_MARKS = 0x07u,
    DB_DISC_ALIGN_CENTER = 1u << 4u,
    DB_DISC_ALIGN_END = 2u << 4u,
    DB_DISC_ALIGN_JUSTIFY = 3u << 4u,
    DB_DISC_ALIGN = 3u << 4u,
    DB_DISC_INDENT = 1u << 6u,
    DB_DISC_PARAGRAPH = 0x70u,
};

typedef struct Db_DiscursiveAnswer {
    i64 id;
    Str8 key; // a discursiva
    u32 number, version;
    Str8 text;
    u8 *style; // a formatação, um byte por byte de `text` (nullptr = o texto simples)
    u8 first_paragraph;
    u32 *lines; // o byte em que cada linha da folha começa
    u32 line_count;
    i32 seconds;
    Str8 sent_at;
    Db_DiscursiveState state;
    bool adjusted;  // a curta: a conferência marcada pelo dono (não a do app)
    Str8 perceived; // a dificuldade que o dono sentiu: "", "facil", "media" ou "dificil"
    // A correção (state DB_DISC_CORRECTED); na curta (DB_DISC_CHECKED), só o veredito, que é a
    // conferência.
    Db_Verdict verdict;
    i32 grade, grade_max; // grade_max 0 = sem nota
    Str8 summary, document, author, corrected_at;
    Db_DiscursiveScore *scores;
    u32 score_count;
    Db_DiscursiveMark *marks; // pelo número
    u32 mark_count;
} Db_DiscursiveAnswer;

// A resposta `id` com a correção. `*found` false: não há.
[[nodiscard]] bool db_load_discursive_answer(Db *db, Arena *arena, i64 id, Db_DiscursiveAnswer *out,
                                             bool *found, Str8 *error);

// O dono responde a discursiva `key` (validada e viva): `text` (1 a 40 000 caracteres, sem os de
// controle além da quebra de linha), a formatação (`style`, um byte por byte do texto, e o estilo
// do primeiro parágrafo; nullptr = o texto simples), `lines` (o byte em que cada linha da folha
// começa: 0 primeiro, crescentes, dentro do texto, cada um num começo de caractere; a curta, só o
// 0), o tempo e o instante. A curta
// é conferida aqui contra as respostas aceitas (sem acento, maiúsculas, espaços repetidos nem
// pontuação no fim; a formatação não conta). `*id` recebe a resposta nova; `*checked`, a
// conferência (DB_VERDICT_RIGHT, DB_VERDICT_WRONG ou DB_VERDICT_NONE fora da curta). `version` é a
// versão da questão que o dono viu (0: a de agora, para quem não a mostra): se um agente a
// reescreveu depois, a resposta é recusada com o motivo (ela seria gravada, e a curta conferida,
// pela versão nova), como a tentativa de uma objetiva.
[[nodiscard]] bool db_discursive_answer_add(Db *db, Arena *arena, Str8 key, u32 version, Str8 text,
                                            const u8 *style, u8 first_paragraph, const u32 *lines,
                                            u32 line_count, i32 seconds, Str8 now, i64 *id,
                                            Db_Verdict *checked, Str8 *error);

// A conferência da curta: `answer` bate com alguma das aceitas (a mesma regra da gravação).
bool db_discursive_matches(Str8 answer, const Str8 *accepted, u32 count);

// O rascunho da discursiva `key` (fora de um simulado; migração 47): a folha que o dono escreve e
// ainda não enviou, com a formatação e o tempo de escrita até ali. A resposta enviada
// (db_discursive_answer_add) apaga o dela na mesma transação.
typedef struct Db_DiscDraft {
    Str8 text;
    u8 *style;          // um byte por byte do texto (nullptr: o texto simples)
    u8 first_paragraph; // o estilo do primeiro parágrafo
    i32 seconds;
} Db_DiscDraft;
// Grava o rascunho (o texto vazio ou só de espaços o apaga). As mesmas regras do texto da resposta.
[[nodiscard]] bool db_disc_draft_save(Db *db, Arena *arena, Str8 key, Str8 text, const u8 *style,
                                      u8 first_paragraph, i32 seconds, Str8 now, Str8 *error);
// Lê o rascunho de `key` (`*found` false: não há).
[[nodiscard]] bool db_disc_draft_load(Db *db, Arena *arena, Str8 key, Db_DiscDraft *out,
                                      bool *found, Str8 *error);

// O dono marca a conferência da curta `id` à mão (`right`: certa; senão, errada), no instante
// `now` (ajustada_em, migração 40): quando a conferência do app errou. Recusa a resposta que não é
// de uma curta (só a curta tem conferência).
[[nodiscard]] bool db_discursive_set_checked(Db *db, Arena *arena, i64 id, bool right, Str8 now,
                                             Str8 *error);

// A dificuldade que o dono sentiu na resposta `id`: "facil", "media" ou "dificil"; vazia tira a
// escolha (migração 41; como db_set_attempt_difficulty nas objetivas).
[[nodiscard]] bool db_discursive_set_perceived(Db *db, Arena *arena, i64 id, Str8 perceived,
                                               Str8 *error);

// Marca (desde `at`) ou desmarca a discursiva `key` para revisão (como db_set_question_marked; ao
// desmarcar, `at` é ignorado). Discursiva que não existe: erro.
[[nodiscard]] bool db_discursive_set_marked(Db *db, Arena *arena, Str8 key, bool marked, Str8 at,
                                            Str8 *error);

typedef struct Db_DiscursiveImportStats {
    Str8 batch_key;
    Str8 author;
    u32 new_count, changed_count, same_count, deleted_count;
} Db_DiscursiveImportStats;

// Importa um arquivo "concurseiro-discursivas", numa transação (as falhas no relatório).
[[nodiscard]] bool db_import_discursivas(Db *db, Arena *arena, Str8 json, Str8 now,
                                         Db_DiscursiveImportStats *stats, Str8 *error);

typedef struct Db_CorrectionImportStats {
    Str8 author;
    u32 new_count, changed_count;
} Db_CorrectionImportStats;

// Importa um arquivo "concurseiro-correcoes" (as correções do agente), numa transação.
[[nodiscard]] bool db_import_correcoes(Db *db, Arena *arena, Str8 json, Str8 now,
                                       Db_CorrectionImportStats *stats, Str8 *error);

#endif // DB_DISCURSIVA_H
