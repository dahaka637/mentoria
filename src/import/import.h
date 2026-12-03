// import.h — a importação dos arquivos dos agentes (brain/API/conteudo/README.md), tudo o que
// acontece fora do banco: ler o arquivo JSON com o limite de um arquivo de importação; ler os
// arquivos que ele cita (o .md de uma nota e as imagens das notas e das questões, relativos à pasta
// dele) e conferir que cada imagem decodifica de verdade, com os decodificadores do próprio
// programa (png, jpeg), que é o que o app usará para mostrá-la — o banco não decodifica (db não
// depende de png nem de jpeg: docs/convencoes.md, "Camadas"); reconhecer o formato pelo campo
// "formato" e chamar a importação certa do banco; e escrever o resumo de uma linha do --importar.
//
// Faz parte da libmentoria-dados: a janela (--importar), o headless e a ferramenta dos agentes
// importam pelo mesmo código.
//
// Os arquivos citados são conferidos antes de custar memória: o tamanho de cada um (pelo sistema,
// antes de lê-lo) e a soma deles; o tipo (só arquivo comum: nada de FIFO, que travaria a leitura,
// nem dispositivo); a pasta (um link simbólico não leva para fora da do JSON); o nome, igual ao
// gravado letra por letra (o Windows acharia "Foto.png" pelo nome "foto.png", o Linux não: a mesma
// pasta dá o mesmo resultado nos dois); e, numa imagem, as dimensões do cabeçalho antes de
// decodificá-la. Um problema num arquivo (não abre, grande demais,
// não decodifica) não para a leitura: vai em Db_NoteFile.problem, e a importação o acusa no
// caminho JSON certo, na ordem do arquivo, como qualquer outra falha.

#ifndef IMPORT_H
#define IMPORT_H

#include "base/base.h"
#include "db/db.h"

// O tamanho do arquivo `path` pelo sistema, antes de lê-lo. false com o motivo em `error` se ele
// não existe ou não é arquivo comum (FILE_ERROR_NOT_FOUND, FILE_ERROR_DIRECTORY,
// FILE_ERROR_NOT_REGULAR de base_file.h).
typedef bool Import_FileSize(Arena *arena, const char *path, u64 *size, Str8 *error);

// Lê até max + 1 bytes do arquivo `path` (um byte a mais revela o arquivo que cresceu). false com
// o motivo em `error` se ele não abre ou não lê.
typedef bool Import_ReadUpTo(Arena *arena, const char *path, u64 max, Str8 *out, Str8 *error);

// Lê o arquivo de importação `path` inteiro em `arena`, até DB_IMPORT_MAX_BYTES. false com o
// motivo em `error` (sem o caminho).
[[nodiscard]] bool import_read(Arena *arena, Str8 path, Str8 *json, Str8 *error);

// Importa `json`, lido de `path` (os arquivos que ele cita são relativos à pasta dele, lidos do
// disco), pelo campo "formato": edital, cronograma, materiais, notas, questões, observações ou
// conclusões. `now` é o instante local ("AAAA-MM-DD HH:MM:SS") que os formatos datados pedem
// (vazio: o relógio não está disponível, e só o edital importa). true com a primeira linha do
// resumo em `summary` ("Importado: ...", a mesma do --importar; pode ser nullptr); false com o
// motivo em `error`. A importação é uma transação: recusada, nada muda no banco. Antes de tudo, os
// acentos decompostos das strings, crus ou em escape, viram a letra pronta (str8_compose).
[[nodiscard]] bool import_json(Db *db, Arena *arena, Str8 json, Str8 path, Str8 now, Str8 *summary,
                               Str8 *error);

// As notas e as questões com os arquivos citados lidos por `size` e `read` (o disco em
// import_json; um sistema de arquivos falso nos testes). O texto de um .md citado chega ao banco
// com LF no lugar do fim de linha do Windows (CRLF) e os acentos compostos. `stats` pode ser
// nullptr.
[[nodiscard]] bool import_notas(Db *db, Arena *arena, Str8 json, Str8 json_path, Str8 now,
                                Import_FileSize *size, Import_ReadUpTo *read,
                                Db_NoteImportStats *stats, Str8 *error);
[[nodiscard]] bool import_questoes(Db *db, Arena *arena, Str8 json, Str8 json_path, Str8 now,
                                   Import_FileSize *size, Import_ReadUpTo *read,
                                   Db_QuestionImportStats *stats, Str8 *error);

// ---- Pedido ao agente ---------------------------------------------------------------------------
// brain/API/banco-de-dados.md, "Os pedidos". O PDF que o dono envia (Configurações › Adicionar
// edital) fica com os dados do app: o conteúdo é conferido (começa como um PDF), resumido (SHA-256)
// e copiado de forma atômica para <pasta do banco>/arquivos/editais/<sha256>.pdf (o mesmo PDF
// enviado de novo cai no mesmo arquivo), e o pedido "recebido" é criado com o nome original e os
// parâmetros (db_request_create).

#define IMPORT_PDF_MAX_BYTES MB(64) // um edital real tem de centenas de KB a poucos MB

// O PDF de um pedido guardado na pasta de dados: o caminho relativo à pasta do banco
// (arquivos/editais/<sha256>.pdf), o SHA-256 em hexadecimal e o nome do arquivo de origem.
typedef struct Import_Pdf {
    Str8 file;
    Str8 sha256;
    Str8 original_name;
} Import_Pdf;

// O primeiro passo de import_request: lê o PDF `pdf_path` e o guarda, por cópia atômica, em
// <pasta do banco>/arquivos/editais/<sha256>.pdf. false com o motivo em `error` (o banco em
// memória, o arquivo que não abre, é grande demais ou não é PDF, a cópia que falhou). Quem cria o
// pedido depois (db_request_create) não depende mais do arquivo de origem: o app guarda o pedido na
// fila, com o banco ocupado, pela cópia.
[[nodiscard]] bool import_request_pdf(Db *db, Arena *arena, Str8 pdf_path, Import_Pdf *out,
                                      Str8 *error);

// Cria o pedido do tipo `kind` com o PDF `pdf_path` (vazio: sem PDF, só no pré-edital) e `params`
// (um objeto JSON) em `now`; o id em `id` (pode ser nullptr). false com o motivo em `error`: o
// banco sem pasta (em memória), o arquivo que não abre, é grande demais ou não é PDF, a cópia que
// falhou, o pedido recusado (a análise sem PDF, o mesmo PDF com um pedido aberto; db_last_failure
// diz se foi o banco ocupado, e repetir a chamada resolve). O PDF guardado fica mesmo com o pedido
// recusado (apagá-lo apagaria o de outro processo que pedisse o mesmo PDF ao mesmo tempo).
[[nodiscard]] bool import_request(Db *db, Arena *arena, Db_RequestKind kind, Str8 pdf_path,
                                  Str8 params, Str8 now, i64 *id, Str8 *error);

// ---- O brain do banco ---------------------------------------------------------------------------
// docs/arquitetura.md, "Assistente de IA". O agente trabalha no brain que fica ao lado do banco
// (`<pasta do banco>/brain`): o do programa (instalado com ele) é copiado para lá, e lá ficam a
// memória e o diário do agente, que nenhuma reinstalação apaga.

// O brain instalado com o programa da pasta `program_dir` (a dos executáveis): `../share/mentoria/
// brain` (Linux, e o build de desenvolvimento, que tem o mesmo desenho) ou `brain` ao lado (o
// pacote do Windows). Vazio se não há nenhum.
[[nodiscard]] Str8 import_brain_source(Arena *arena, Str8 program_dir);

// Copia o brain do programa (`from`) para o do banco (`to`): o README, a API, as metodologias, as
// fichas de conferência e as regras da memória (memoria/README.md e memoria/diario/README.md)
// trocam quando mudaram; os outros arquivos da memória (os modelos) entram só quando faltam, nunca
// por cima do que o agente escreveu. Em API/, metodologias/ e fichas/, que são só do programa, sai
// o que o programa não traz mais (um método reescrito não convive com os documentos velhos); a
// memória nunca perde nada. Na raiz de
// `to`, AGENTS.md, CLAUDE.md e GEMINI.md apontam para o README (cada CLI lê o seu). `changed` (pode
// ser nullptr) recebe quantos arquivos foram gravados. false com o motivo.
[[nodiscard]] bool import_brain_sync(Arena *arena, Str8 from, Str8 to, u32 *changed, Str8 *error);

#endif // IMPORT_H
