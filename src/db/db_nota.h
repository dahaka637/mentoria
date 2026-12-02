// db_nota.h — as notas de revisão (versões, imagens, revisões e favoritas) (db_nota.c). Parte de
// db.h, que o inclui: inclua só db/db.h.

#ifndef DB_NOTA_H
#define DB_NOTA_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Notas --------------------------------------------------------------------------------------
// As notas de revisão: texto em markdown (o dialeto de brain/API/conteudo/markdown.md) escrito
// pelos agentes, ligado a um ou mais itens do edital (um deles o principal, o lugar da nota na
// lista), com imagens PNG ou JPEG guardadas no banco. Quem escreve são os agentes, por um arquivo
// no formato "concurseiro-notas" (brain/API/conteudo/notas.md); nesta fase o dono só lê, marca como
// revisada e favorita. Mudar uma nota guarda a versão anterior inteira (nada se perde), e apagar
// deixa uma lápide, como nos materiais. As revisões e as favoritas são progresso do dono, presas à
// chave da nota. A tela lê pelas visões dos agentes (v_nota, v_nota_item). Instantes "AAAA-MM-DD
// HH:MM:SS", hora local.
//
// O markdown e as imagens de um arquivo de notas podem estar em arquivos ao lado do JSON
// ("arquivo": caminhos relativos a ele). Quem importa (src/import/) pede a lista com
// db_note_files, lê cada arquivo e confere cada imagem decodificando-a de verdade (o banco não
// inclui os decodificadores: docs/convencoes.md, "Camadas"), e entrega tudo a db_import_notas, que
// confere o resto. As imagens que o markdown mostra o banco decide pelo parser da tela
// (src/markdown).

#define DB_NOTE_TITLE_MAX       120    // caracteres, uma linha
#define DB_NOTE_MARKDOWN_MAX    500000 // caracteres (sem os espaços e quebras de linha do fim)
#define DB_NOTE_FILE_MAX        MB(2)  // um arquivo citado: o .md de uma nota ou uma imagem
#define DB_NOTE_IMAGE_SIDE_MAX  4096   // px, a largura e a altura de uma imagem
#define DB_NOTE_IMAGES_MAX      MB(8)  // as imagens de uma nota, somadas
#define DB_NOTE_IMPORT_FILE_MAX MB(64) // os arquivos citados por uma importação, somados

// Por que `path` não serve de "arquivo" num arquivo de notas (texto estático em português); vazio
// se serve: relativo à pasta do JSON, pastas separadas por '/', só a-z, A-Z, 0-9, '.', '_' e '-',
// sem parte que comece por '.' (nem "..") nem que seja um nome de dispositivo do Windows (CON,
// PRN, AUX, NUL, COM0–9, LPT0–9, em qualquer caixa, sozinho ou antes do primeiro ponto), e
// terminado em .md (`image` false) ou em .png, .jpg ou .jpeg (`image` true). A mesma regra da
// importação (registrada na conexão como arquivo_problema).
[[nodiscard]] Str8 db_note_path_problem(Str8 path, bool image);

// Um arquivo que um arquivo de notas cita. db_note_files preenche `path` e `image`; quem importa
// lê o arquivo e preenche o resto.
typedef struct Db_NoteFile {
    Str8 path;    // como está no JSON: relativo à pasta dele, com '/'
    bool image;   // false: o markdown de uma nota ("arquivo"); true: uma imagem
    Str8 bytes;   // o conteúdo; até DB_NOTE_FILE_MAX
    Str8 problem; // por que o arquivo não serve ("o arquivo não foi encontrado...", "a imagem não
                  // decodifica: ..."), em português; vazio = serve
    Str8 type;    // imagem que decodificou: "png" ou "jpeg"
    i32 width;    // px, como o decodificador leu
    i32 height;
} Db_NoteFile;

// Os arquivos que o arquivo de notas `json` cita, sem repetir, na ordem do arquivo (o .md de cada
// nota, depois as imagens dela), em `arena`: só os caminhos que db_note_path_problem aceita (os
// outros a importação recusa sem que nada seja lido). Faz a mesma conferência das importações
// (UTF-8, JSON padrão).
[[nodiscard]] bool db_note_files(Db *db, Arena *arena, Str8 json, Db_NoteFile **files, u32 *count,
                                 Str8 *error);

typedef struct Db_NoteImportStats {
    Str8 batch_key; // lote.chave do arquivo
    Str8 author;    // lote.autor: "claude", "codex" ou "dono"
    u32 new_count;  // criadas (e recriadas sobre uma lápide)
    u32 changed_count;
    u32 same_count; // iguais ao que estava (não mudam, nem o autor)
    u32 deleted_count;
} Db_NoteImportStats;

// Importa notas numa transação: ou tudo entra, ou nada. Cada nota do arquivo é criada, substituída
// ("alterada": a versão sobe e a anterior vai inteira para nota_versao) ou mantida ("igual"); cada
// chave de "apagar" vira lápide. As de fora do arquivo não mudam. `files` são os arquivos citados
// (de db_note_files, lidos e conferidos por quem importa; um que falte é recusado como não lido).
// Recusa o arquivo que mudaria, apagaria ou recriaria uma nota que mudou ou foi excluída depois de
// lote.escrito_em, ou que apagaria uma favorita do dono. A importação que muda algo vira uma linha
// de nota_lote. `now` é o instante da importação. A falha vem como "caminho: motivo"
// ("notas[2].imagens[0].arquivo: ..."). `stats` pode ser nullptr.
[[nodiscard]] bool db_import_notas(Db *db, Arena *arena, Str8 json, const Db_NoteFile *files,
                                   u32 file_count, Str8 now, Db_NoteImportStats *stats,
                                   Str8 *error);

typedef struct Db_NoteType {
    Str8 key;  // "base", "resumo", "dificuldade", "comparacao", "legislacao", "simulado", "vespera"
    Str8 name; // "Nota-base"
    Str8 icon; // nome no índice brain/API/icones.txt (estilo solid)
} Db_NoteType;

typedef struct Db_NoteSummary {
    Str8 key;
    Str8 type;        // chave de nota_tipo (o nome e o ícone em Db_NoteList.types)
    Str8 title;       // até 120 caracteres
    Str8 materia;     // chave completa da matéria do item principal
    Str8 topic;       // o item principal (se ele saiu do edital, o item acima dele que existe)
    Str8 topic_name;  // nome de `topic` no edital
    Str8 topic_label; // caminho de `topic` abaixo da matéria ("Concordância › Verbal"); o nome da
                      // matéria quando a nota é da matéria inteira
    u32 item_count;   // itens ligados (1 a 30)
    i32 version;      // 1, 2...: sobe a cada mudança do conteúdo
    u32 words;        // palavras do markdown (sequências sem espaço com ao menos uma letra ou um
               // algarismo, acentuados inclusive: "##", "-", "|", "·", "×" e "—" sozinhos não
               // contam); o tempo de leitura da tela
    u32 image_count;
    Str8 author;          // "claude", "codex" ou "dono"
    Str8 created_at;      // a primeira versão
    Str8 changed_at;      // a última mudança
    u32 review_count;     // vezes que o dono marcou como revisada
    Str8 last_review_at;  // vazio = nunca revisada
    i32 reviewed_version; // a versão lida na última revisão (menor que `version`: a nota mudou
                          // depois); 0 = nunca revisada
    Str8 favorite_at;     // vazio = não é favorita
} Db_NoteSummary;

typedef struct Db_NoteList {
    Db_NoteType *types; // o vocabulário, na ordem de nota_tipo
    u32 type_count;
    Db_NoteSummary *notes; // na ordem do edital (matéria, item principal), depois o título
    u32 note_count;
} Db_NoteList;

// A lista de notas do cargo ativo (v_nota), tudo em `arena`; a nota cujo item principal saiu do
// edital junto com a matéria inteira fica de fora (o agente a vê em v_nota). Sem cargo ativo: false
// com `error` vazio. Chame ao entrar na tela e quando db_changed_elsewhere disser que outro
// processo gravou; nunca durante o quadro.
[[nodiscard]] bool db_load_notes(Db *db, Arena *arena, Db_NoteList *out, Str8 *error);

typedef struct Db_NoteItem {
    Str8 key;   // chave completa gravada
    Str8 name;  // nome no edital; vazio se a chave saiu do edital numa reimportação
    Str8 label; // caminho abaixo da matéria; vazio idem
    bool main;  // o item principal (exatamente um por nota)
} Db_NoteItem;

typedef struct Db_NoteImage {
    Str8 name; // como o markdown a refere: ![legenda](name)
    Str8 type; // "png" ou "jpeg"
    i32 width; // px, até DB_NOTE_IMAGE_SIDE_MAX (conferidos na importação)
    i32 height;
    Str8 bytes; // o arquivo, como veio
} Db_NoteImage;

typedef struct Db_NoteVersion {
    i32 version;
    Str8 changed_at; // quando esta versão foi escrita
    Str8 author;     // "claude", "codex" ou "dono"
    Str8 batch;      // chave do lote que a trouxe; vazia = o dono (no app)
    Str8 batch_note; // a nota do lote (lote.nota); vazia = nenhuma
} Db_NoteVersion;

typedef struct Db_NoteReview {
    i32 version; // a versão que o dono leu ao revisar
    Str8 at;     // quando marcou como revisada
} Db_NoteReview;

typedef struct Db_Note {
    Db_NoteSummary summary;
    Str8 markdown;      // até DB_NOTE_MARKDOWN_MAX caracteres; LF e tabulação, sem outro controle
    Db_NoteItem *items; // na ordem do arquivo
    u32 item_count;
    Db_NoteImage *images; // as da versão atual, pelo nome
    u32 image_count;
    Db_NoteVersion
        *versions; // todas, da mais nova (a atual) para a mais antiga: o painel "Versões"
    u32 version_count;
    Db_NoteReview *reviews; // todas as revisões do dono, da mais nova para a mais antiga
    u32 review_count;       // igual a summary.review_count
} Db_Note;

// Uma nota viva do cargo ativo inteira (o texto, os itens, as imagens e as versões), tudo em
// `arena`, numa transação de leitura. Chave que não é de nota viva do cargo ativo: erro.
[[nodiscard]] bool db_load_note(Db *db, Arena *arena, Str8 key, Db_Note *out, Str8 *error);

// A nota de simulado (tipo "simulado", viva, do cargo ativo) de um simulado, pelo nome: a primeira,
// na ordem da lista das notas, cuja chave contém `simulado` ou cujo título contém `title` (vazio:
// só a chave). `key` recebe a chave dela, em `arena`; vazia quando não há.
//
// shortcut: a ligação é por nome (o banco não liga nota a simulado); trocar por uma coluna quando a
// nota ganhar a ligação.
[[nodiscard]] bool db_find_simulado_note(Db *db, Arena *arena, Str8 simulado, Str8 title, Str8 *key,
                                         Str8 *error);

// "Marcar como revisada": grava uma revisão da nota `key` (viva) na versão `version` (a que a tela
// mostrou, de Db_NoteSummary.version; se a nota mudou depois, a revisão é da versão lida), no
// instante `at`. `id` (pode ser nullptr) recebe o registro, para db_unmark_note_reviewed. Nota que
// não existe ou foi excluída, ou versão que ela não teve: erro.
[[nodiscard]] bool db_mark_note_reviewed(Db *db, Arena *arena, Str8 key, i32 version, Str8 at,
                                         i64 *id, Str8 *error);

// O mesmo de db_mark_note_reviewed, trocando na mesma transação as revisões da nota gravadas a
// partir de `since` (o começo do dia de estudo) pela nova: a revisão de hoje de uma versão anterior
// dá lugar à da versão atual (uma por dia). Uma falha não apaga nada.
[[nodiscard]] bool db_replace_note_review(Db *db, Arena *arena, Str8 key, i32 version, Str8 at,
                                          Str8 since, i64 *id, Str8 *error);

// Desfaz db_mark_note_reviewed: apaga a revisão `id`. Revisão que não existe: erro.
[[nodiscard]] bool db_unmark_note_reviewed(Db *db, Arena *arena, i64 id, Str8 *error);

// "Desmarcar a revisão de hoje": apaga as revisões da nota `key` gravadas a partir de `since` (o
// começo do dia de estudo, "AAAA-MM-DD HH:MM:SS"), as de um clique a mais inclusive. `removed`
// (pode ser nullptr) recebe quantas saíram (0 não é erro). Instante inválido: erro.
[[nodiscard]] bool db_unmark_note_reviewed_since(Db *db, Arena *arena, Str8 key, Str8 since,
                                                 u32 *removed, Str8 *error);

// Favorita (favorite = true, desde `at`) ou desfavorita a nota viva `key`. Para desfazer uma
// desfavoritada, passe o instante antigo (Db_NoteSummary.favorite_at); ao desfavoritar, `at` é
// ignorado. Nota que não existe ou foi excluída: erro.
[[nodiscard]] bool db_set_note_favorite(Db *db, Arena *arena, Str8 key, bool favorite, Str8 at,
                                        Str8 *error);

// O dono abriu a nota viva `key` em `at` (brain/API/banco-de-dados.md, "A leitura das notas"): a
// primeira abertura fica, a última anda para a frente. Aberta não é revisada (db_mark_note_reviewed
// é a caixa). Não entra no diário de mudanças. Nota que não existe ou foi excluída: erro.
[[nodiscard]] bool db_mark_note_opened(Db *db, Arena *arena, Str8 key, Str8 at, Str8 *error);

#endif // DB_NOTA_H
