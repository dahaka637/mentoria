// db_material.h — os materiais de estudo e o cache do YouTube (db_material.c). Parte de db.h, que o
// inclui: inclua só db/db.h.

#ifndef DB_MATERIAL_H
#define DB_MATERIAL_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Materiais ----------------------------------------------------------------------------------
// Os materiais de estudo (vídeo, PDF ou outro: a tabela material_tipo, que dá o nome, o ícone e os
// rótulos de contagem) ligados aos itens do edital. Quem cadastra são os agentes, por um arquivo no
// formato "concurseiro-materiais" (brain/API/conteudo/materiais.md), e o dono, pelo popup do app
// (db_save_material). "Estudado" é progresso do dono, preso à chave do material. Excluir deixa uma
// lápide: o material some da tela e das visões, e um arquivo escrito antes da exclusão não o traz
// de volta. A tela lê pelas visões dos agentes (v_material_materia, v_material): o que o agente
// conta é o que o dono vê. Instantes "AAAA-MM-DD HH:MM:SS", hora local.
//
// Na tela, o grupo de um material é o assunto (o filho da matéria) que contém o item dele, ou o
// grupo Geral (a própria matéria); um item mais fundo que o assunto aparece como o caminho do
// tópico dentro do grupo. O material cujo item saiu do edital numa reimportação aparece no item
// mais próximo acima dele que ainda existe.
//
// Um link do YouTube (vídeo ou lista) tem cache no banco: título, canal e miniatura, buscados uma
// vez pela plataforma (o app pede pela fila de db_youtube_queue e grava com db_youtube_store) e
// guardados para sempre.

#define DB_MATERIAL_TITLE_MAX       120    // caracteres, uma linha
#define DB_MATERIAL_DESCRIPTION_MAX 300    // caracteres; pode ter "\n"
#define DB_MATERIAL_LINK_MAX        2000   // caracteres
#define DB_MATERIAL_MAX_SECONDS     359999 // 99:59:59
#define DB_YOUTUBE_JSON_MAX         KB(64) // o maior oEmbed que a plataforma entrega
#define DB_YOUTUBE_IMAGE_MAX        MB(1)  // a maior miniatura

// O vídeo (id de 11 caracteres) ou a lista (12 a 64) do YouTube que `link` aponta, como uma fatia
// de `link`; vazio se o link não é do YouTube. `playlist` (pode ser nullptr) diz se é lista. Não
// usa o banco: o popup chama a cada mudança do campo. É a mesma regra que a importação usa (db_open
// a registra na conexão como youtube_id). Regras e casos em brain/API/conteudo/materiais.md.
[[nodiscard]] Str8 db_youtube_id(Str8 link, bool *playlist);

// Por que `link` não serve para um material (texto estático em português, para o campo do popup);
// vazio se serve: http(s) com domínio, caminho completo de arquivo que não é programa, ou o PDF que
// o agente fez (db_material_own). Não confere as regras de texto (vazio, controle, espaço nas
// pontas, tamanho), que vêm antes. A mesma regra da importação (registrada na conexão como
// link_problema).
[[nodiscard]] Str8 db_material_link_problem(Str8 link);

// O material feito pelo agente: o PDF em <pasta do banco>/brain/materiais, com o link
// "materiais/<nome>.pdf" (o nome sem pasta, que não começa por ".", terminado em .pdf sem diferença
// de caixa). O app o abre do brain do banco aberto (o link vale em qualquer máquina) e o marca com
// a estrela dourada (brain/API/modelos/material/README.md).
[[nodiscard]] bool db_material_own(Str8 link);

typedef struct Db_MaterialImportStats {
    Str8 batch_key; // lote.chave do arquivo
    Str8 author;    // lote.autor: "claude", "codex" ou "dono"
    u32 new_count;  // criados (e recriados sobre uma lápide)
    u32 changed_count;
    u32 same_count; // iguais ao que estava (não mudam, nem o autor)
    u32 deleted_count;
} Db_MaterialImportStats;

// Importa materiais numa transação: ou tudo entra, ou nada. Cada material do arquivo é criado,
// substituído ("alterado"), mantido ("igual") ou excluído ("apagar": true, vira lápide); os de fora
// do arquivo não mudam. Recusa o arquivo que mudaria, apagaria ou recriaria um material que mudou
// ou foi excluído depois de lote.escrito_em, que apagaria um material estudado, ou que criaria uma
// chave "dono-...". A importação que muda algo vira uma linha de material_lote, e cada vídeo ou
// lista novo ganha a sua linha no cache. `now` é o instante da importação. A falha vem como
// "caminho: motivo" ("materiais[2].link: ..."). `stats` pode ser nullptr.
[[nodiscard]] bool db_import_materiais(Db *db, Arena *arena, Str8 json, Str8 now,
                                       Db_MaterialImportStats *stats, Str8 *error);

typedef struct Db_MaterialType {
    Str8 key;  // "video", "pdf", "outro"
    Str8 name; // "Vídeo" (o controle segmentado do popup)
    Str8 icon; // nome no índice brain/API/icones.txt (estilo solid)
    Str8 one;  // "vídeo", "PDF": a contagem no singular
    Str8 many; // "vídeos", "PDFs"
} Db_MaterialType;

typedef struct Db_MaterialSummary {
    Str8 materia;  // chave completa (a mesma de Db_Cargo.materias[i].key)
    u32 materials; // materiais vivos
    u32 studied;
    u32 items;            // itens do edital com material, sem contar o grupo Geral
    i64 seconds;          // soma das durações conhecidas
    i64 studied_seconds;  // a parte dos estudados ("faltam" = seconds − studied_seconds)
    u32 without_duration; // materiais sem duração
    u32 *type_counts;     // materiais de cada tipo, na ordem de Db_MaterialOverview.types
} Db_MaterialSummary;

typedef struct Db_MaterialOverview {
    Db_MaterialType *types; // o vocabulário, na ordem de material_tipo
    u32 type_count;
    Db_MaterialSummary *materias; // todas as matérias do cargo ativo, na ordem do edital
    u32 materia_count;
} Db_MaterialOverview;

// A primeira tela de Materiais: os tipos e uma linha por matéria do cargo ativo (as sem material
// também), de v_material_materia, tudo em `arena`. Sem cargo ativo: false com `error` vazio.
// Chame ao entrar na tela e quando db_changed_elsewhere disser que outro processo gravou; nunca
// durante o quadro.
[[nodiscard]] bool db_load_material_overview(Db *db, Arena *arena, Db_MaterialOverview *out,
                                             Str8 *error);

typedef struct Db_Material {
    Str8 key;
    Str8 item;        // a chave gravada (se saiu do edital, `topic` é o item acima dela)
    Str8 topic;       // o item onde o material aparece (v_material.grupo)
    Str8 topic_label; // caminho de `topic` abaixo do assunto do grupo ("Licitação › Modalidades",
                      // partes separadas por " › "); vazio quando é o próprio assunto ou o Geral
    Str8 type;        // "video", "pdf" ou "outro" (material_tipo)
    Str8 type_name;   // "Vídeo"
    Str8 type_icon;   // nome no índice brain/API/icones.txt (estilo solid)
    Str8 title;       // até 120 caracteres
    Str8 link;        // http(s), caminho completo de arquivo ou materiais/<nome>.pdf (own)
    bool own;         // feito pelo agente: o PDF em brain/materiais (db_material_own)
    Str8 origin;      // canal do YouTube ("YouTube" sem ele), domínio sem "www." ou arquivo
    i32 seconds;      // duração; 0 = sem duração
    Str8 description; // até 300 caracteres, pode ter "\n"; vazia = nenhuma
    Str8 author;      // "claude", "codex" ou "dono"
    Str8 created_at;
    Str8 changed_at;    // muda a cada mudança do conteúdo; a edição pelo popup confere
                        // (db_save_material)
    Str8 studied_at;    // vazio = não estudado
    Str8 youtube;       // id do vídeo ou da lista; vazio = não é do YouTube
    bool playlist;      // `youtube` é uma lista
    Str8 youtube_title; // título no YouTube; vazio = ainda não buscado, ou o YouTube não tem
    Str8 thumbnail;     // bytes JPEG como vieram (16:9, ou 4:3 com tarja: recorte o centro 16:9);
                        // só nas ligações do Cronograma: as listas de Materiais trazem só o
                        // tamanho, e os bytes vêm sob demanda (db_youtube_get)
    u32 thumbnail_size; // bytes da miniatura guardada no cache; 0 = nenhuma ainda (prévia
                        // padronizada)
    bool fetching;      // falta buscar algo do YouTube: a fila vai trazer
} Db_Material;

typedef struct Db_MaterialGroup {
    Str8 item;              // o assunto (filho da matéria); a própria matéria no grupo Geral
    bool general;           // grupo Geral: material ligado à matéria inteira
    Str8 name;              // nome do assunto (o da matéria no Geral: a tela escreve "Geral")
    Db_Material *materials; // na ordem do edital do tópico; no mesmo tópico, a ordem pedida pelo
                            // agente, depois a criação
    u32 material_count;
    u32 studied_count;
} Db_MaterialGroup;

typedef struct Db_MaterialMateria {
    Str8 materia;
    Db_MaterialGroup *groups; // Geral primeiro (se houver), depois os assuntos na ordem do edital
    u32 group_count;
    u32 material_count;
    u32 studied_count;
    i64 seconds;         // soma das durações conhecidas
    i64 studied_seconds; // a parte dos estudados
} Db_MaterialMateria;

// Os materiais vivos de uma matéria do cargo ativo, em grupos (v_material), tudo em `arena`. As
// miniaturas não vêm (só Db_Material.thumbnail_size): a tela pede as das linhas que mostra
// (db_youtube_get), e a lista de milhares de vídeos não carrega dezenas de MB. Chame ao entrar na
// matéria e quando db_changed_elsewhere disser que outro processo gravou; nunca durante o quadro.
// Matéria sem material: group_count = 0. Chave que não é matéria do cargo ativo: erro.
[[nodiscard]] bool db_load_material_materia(Db *db, Arena *arena, Str8 materia,
                                            Db_MaterialMateria *out, Str8 *error);

// Os materiais vivos de todas as matérias do cargo ativo numa leitura só (a busca da aba): as
// matérias com material, na ordem do edital, cada uma como db_load_material_materia a daria (sem
// as miniaturas), em `*materias` (`*count` delas), tudo em `arena`. Sem cargo ativo ou sem
// material: `*count` = 0 e true.
[[nodiscard]] bool db_load_material_all(Db *db, Arena *arena, Db_MaterialMateria **materias,
                                        u32 *count, Str8 *error);

// Campos do índice de busca, na mesma ordem de db_load_material_all. Sem linhas completas,
// miniaturas ou estado do dono; a linha visível vem por db_load_material_key. Tudo em arena.
typedef struct Db_MaterialSearch {
    Str8 key, title, description, origin, type_name, topic_label, materia;
    Str8 group_name;
    bool general;
} Db_MaterialSearch;
[[nodiscard]] bool db_load_material_search(Db *db, Arena *arena, Db_MaterialSearch **rows,
                                           u32 *count, Str8 *error);
// Um material vivo do cargo ativo, com os mesmos campos da lista (sem bytes da miniatura).
// Ausente ou excluído: false e erro. Tudo em arena.
[[nodiscard]] bool db_load_material_key(Db *db, Arena *arena, Str8 key, Db_Material *out,
                                        Str8 *error);

// Marca (studied = true) ou desmarca um material como estudado. Ao marcar, `at` é o instante (para
// desfazer uma desmarcação, passe o antigo, de Db_Material.studied_at); ao desmarcar, `at` é
// ignorado. Material que não existe ou foi excluído: erro. Quem chama atualiza a cópia em memória.
[[nodiscard]] bool db_set_material_studied(Db *db, Arena *arena, Str8 key, bool studied, Str8 at,
                                           Str8 *error);

typedef struct Db_MaterialInput {
    Str8 item;        // chave completa de item de edital importado (a matéria = grupo Geral)
    Str8 type;        // chave de material_tipo; "video" num link do YouTube
    Str8 title;       // 1 a 120 caracteres, uma linha, sem espaço nas pontas
    Str8 link;        // já normalizado pelo popup; db_material_link_problem vazio
    i32 seconds;      // 0 = sem duração; até DB_MATERIAL_MAX_SECONDS
    Str8 description; // vazia = nenhuma; até 300, pode ter "\n" (não nas pontas)
} Db_MaterialInput;

// Cadastra (`key` vazia) ou edita (`key` de um material vivo, do dono ou de um agente) um material
// pelo popup. O conteúdo passa a ser do dono (autor "dono", sem lote). Na criação, a chave é gerada
// ("dono-AAAAMMDD-HHMMSS", "-2"... no mesmo segundo) e volta em `out_key` (pode ser nullptr); a
// ordem fica vazia (o material vai para o fim do tópico). Salvar sem mudar nada não muda nada, nem
// o autor. Um link do YouTube ganha a sua linha no cache. As regras são as da importação; o popup
// as confere antes, campo a campo, e o que falhar aqui (o edital reimportado com o popup aberto)
// volta como "campo: motivo". `now`: o instante.
//
// Na edição, `seen` é o Db_Material.changed_at de quando o popup abriu: se o material mudou (uma
// importação com o app aberto) ou foi excluído depois disso, nada é gravado e a função devolve
// false com `error` vazio (a tela avisa e o popup continua aberto). Na criação, `seen` é ignorado.
// O instante tem resolução de um segundo: uma mudança de fora no mesmo segundo da leitura passa.
[[nodiscard]] bool db_save_material(Db *db, Arena *arena, Str8 key, Str8 seen,
                                    const Db_MaterialInput *in, Str8 now, Str8 *out_key,
                                    Str8 *error);

// Exclui um material vivo (do dono ou de um agente): vira lápide, com o progresso guardado. `seen`
// é o Db_Material.changed_at de quando o dono decidiu (o popup aberto; vazio: não confere): se ele
// mudou depois (um agente o reescreveu), nada é excluído, e o motivo diz isso.
[[nodiscard]] bool db_delete_material(Db *db, Arena *arena, Str8 key, Str8 seen, Str8 now,
                                      Str8 *error);

// Desfaz db_delete_material: o material volta exatamente como era, com o progresso. Só vale para
// exclusão feita pelo app (a de um arquivo, não): erro se não houver o que restaurar.
[[nodiscard]] bool db_restore_material(Db *db, Arena *arena, Str8 key, Str8 *error);

// ---- Cache do YouTube ---------------------------------------------------------------------------
// Uma linha por vídeo ou lista; cada parte (o oEmbed e a miniatura) está a buscar, guardada ou
// ausente (o YouTube respondeu que não tem). A plataforma só faz o GET; o app monta as URLs pelo id
// (brain/API/banco-de-dados.md, "O cache do YouTube"), traduz o HTTP em Db_FetchOutcome e grava
// aqui.

typedef enum Db_YoutubeState {
    DB_YOUTUBE_PENDING, // a buscar
    DB_YOUTUBE_OK,
    DB_YOUTUBE_MISSING, // o YouTube respondeu que não tem: a fila não busca de novo
} Db_YoutubeState;

typedef enum Db_YoutubePart {
    DB_YOUTUBE_DATA,  // o oEmbed: título, canal (e, numa lista, o vídeo da miniatura)
    DB_YOUTUBE_IMAGE, // a miniatura
} Db_YoutubePart;

typedef enum Db_FetchOutcome {
    DB_FETCH_OK,      // HTTP 200, com o corpo
    DB_FETCH_MISSING, // HTTP 400, 401, 403, 404 ou 410 (na miniatura, mqdefault e hqdefault)
    DB_FETCH_FAILED,  // passageira: sem rede, tempo esgotado, 429, 5xx, grande demais, corpo que
                      // não serve (JSON inválido, imagem que não é JPEG ou não decodifica)
} Db_FetchOutcome;

typedef struct Db_YoutubeFetch {
    Str8 id; // vídeo ou lista
    bool playlist;
    bool need_data; // buscar o oEmbed
    Str8 image_of;  // buscar a miniatura deste vídeo; vazio = não agora (numa lista, só depois
                    // do oEmbed, que diz qual é o primeiro vídeo)
} Db_YoutubeFetch;

typedef struct Db_YoutubeQueue {
    Db_YoutubeFetch *items; // primeiro o que nunca falhou
    u32 count;
    Str8 next_at; // quando a fila volta a ter algo adiado; vazio = nada adiado
} Db_YoutubeQueue;

// O que buscar no instante `now`, dos vídeos e listas de materiais vivos, até `max` itens (1 a
// 1000). Quem chama não repete um pedido que ainda está em andamento. Para 0% de CPU parado, o app
// dorme até `next_at` quando não há nada agora.
[[nodiscard]] bool db_youtube_queue(Db *db, Arena *arena, Str8 now, u32 max, Db_YoutubeQueue *out,
                                    Str8 *error);

// Grava o resultado de uma busca. `body`: o JSON do oEmbed ou os bytes da miniatura (só com
// DB_FETCH_OK). O JSON é lido aqui, pelas funções JSON do SQLite; corpo acima de
// DB_YOUTUBE_JSON_MAX ou DB_YOUTUBE_IMAGE_MAX, JSON inválido (ou que não é UTF-8) e imagem que não
// começa por FF D8 FF contam como falha passageira. Um oEmbed sem título aceitável conta como
// "o YouTube não tem". Uma falha passageira soma uma tentativa e adia a próxima (1, 4, 16, 64, 256,
// 1024 minutos, depois 1 dia); DB_FETCH_FAILED na imagem de uma miniatura já guardada (o
// decodificador a recusou) descarta os bytes e a busca de novo. Uma resposta boa vale também sobre
// "ausente" (a busca que o popup refaz quando o dono cola o link de novo); "ausente" não desfaz o
// que já está guardado. Cria a linha do cache se ela não existe (a busca do popup, antes de
// salvar). `id` que não é id de vídeo ou lista: erro.
[[nodiscard]] bool db_youtube_store(Db *db, Arena *arena, Str8 id, Db_YoutubePart part,
                                    Db_FetchOutcome outcome, Str8 body, Str8 now, Str8 *error);

typedef struct Db_YoutubeCache {
    bool found; // false: nunca buscado (os campos abaixo vazios)
    bool playlist;
    Db_YoutubeState data;
    Db_YoutubeState image;
    Str8 title; // vazio sem oEmbed
    Str8 channel;
    Str8 image_of;
    Str8 thumbnail; // bytes JPEG; vazio sem miniatura
} Db_YoutubeCache;

// O cache de um vídeo ou lista (o popup, ao reconhecer um link: com as duas partes OK, nada a
// buscar).
[[nodiscard]] bool db_youtube_get(Db *db, Arena *arena, Str8 id, Db_YoutubeCache *out, Str8 *error);

#endif // DB_MATERIAL_H
