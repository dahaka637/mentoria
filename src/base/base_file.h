// base_file.h — arquivos: o tipo e o tamanho de um caminho, ler um arquivo comum inteiro com
// limite, gravar e copiar de forma atômica (um temporário ao lado do destino, gravado até o disco,
// que troca de nome por cima dele: quem lê vê o arquivo velho ou o novo inteiro, nunca um pedaço,
// nem depois de uma queda de energia), acrescentar no fim (o log), trocar de nome por cima, apagar,
// criar e listar pastas.
//
// Caminhos em UTF-8 nos dois sistemas, com '/' ou '\' (no Windows) entre as pastas. No POSIX a
// implementação é base_file_posix.c, que entra com o resto da base; no Windows é
// base_file_win32.c (pela base_win32.c), uma unidade de compilação separada (<windows.h> não entra
// na principal: docs/convencoes.md), que converte o caminho para UTF-16 e usa as APIs largas do
// sistema, então um nome com acento funciona mesmo sem a página de código UTF-8 do manifesto.
//
// O sistema de arquivos é dado de fora: nada aqui é ASSERT. Quem pode falhar devolve false com o
// motivo em português em `error`, alocado na arena (sem o caminho: quem chama sabe qual era e o
// põe na mensagem dele). Só se lê arquivo comum: uma pasta, um FIFO (que travaria a leitura), um
// dispositivo ou um soquete são recusados antes de qualquer byte ser lido.
//
// shortcut: no Windows, caminhos acima de MAX_PATH (260) dependem de o sistema ter os caminhos
// longos ligados (o manifesto já declara longPathAware); prefixar com \\?\ se alguém precisar.

#ifndef BASE_FILE_H
#define BASE_FILE_H

typedef enum : u8 {
    FILE_KIND_MISSING,   // o caminho não existe
    FILE_KIND_REGULAR,   // arquivo comum
    FILE_KIND_DIRECTORY, // pasta
    FILE_KIND_OTHER,     // FIFO, dispositivo, soquete...
} FileKind;

typedef struct FileInfo {
    FileKind kind;
    u64 size; // bytes; só com FILE_KIND_REGULAR
} FileInfo;

// As mensagens que quem chama compara ou repete (as notas e o check as citam).
#define FILE_ERROR_NOT_FOUND "o arquivo não foi encontrado"
#define FILE_ERROR_DIRECTORY "o caminho é de uma pasta, não de um arquivo"
#define FILE_ERROR_NOT_REGULAR \
    "não é um arquivo comum (é um FIFO, um dispositivo ou outro arquivo especial)"
#define FILE_ERROR_CHANGED "o arquivo mudou enquanto era lido"

// O tipo e o tamanho de `path`, seguindo os links simbólicos. Um caminho que não existe não é erro
// (FILE_KIND_MISSING); false só quando o sistema não respondeu (sem permissão numa pasta do
// caminho, por exemplo).
[[nodiscard]] bool file_info(Arena *arena, Str8 path, FileInfo *info, Str8 *error);

// O caminho de `path` (arquivo ou pasta) como o sistema o resolve: absoluto, sem "." nem "..",
// com os links simbólicos (e, no Windows, as junções) seguidos e o nome de cada parte como está
// gravado no disco (o Windows acha "Foto.png" pelo nome "foto.png"; aqui volta "Foto.png"), com
// '\' entre as pastas no Windows. false com o motivo em `error` (FILE_ERROR_NOT_FOUND se não
// existe).
[[nodiscard]] bool file_real_path(Arena *arena, Str8 path, Str8 *out, Str8 *error);

// `path` fica dentro da pasta `dir` (os dois resolvidos por file_real_path): começa por ela, com um
// separador do sistema logo depois e algo depois dele. O separador é só '/' no POSIX, onde '\' é
// um caractere do nome ("/a/dados\fora" é uma pasta irmã de "/a/dados"), e '/' ou '\' no
// Windows; a pasta raiz ("/", "C:\") já termina com ele. A pasta não fica dentro de si mesma.
[[nodiscard]] bool file_path_within(Str8 path, Str8 dir);

// O nome da última entrada de `path` como está gravado, sem resolver o link dessa entrada.
// A pasta anterior pode conter links. No POSIX, prefere o nome exato; se não existe, procura
// também sem distinguir a caixa ASCII, para diagnosticar pacotes feitos no Windows.
// false com o motivo em `error` se não encontra ou não consegue consultar a pasta.
[[nodiscard]] bool file_entry_name(Arena *arena, Str8 path, Str8 *out, Str8 *error);

// Lê o arquivo comum `path` em `arena`: ele inteiro se tiver até `max` bytes, ou os primeiros
// max + 1 (o byte a mais diz a quem chama que o arquivo passa do limite, sem ler o resto). O
// tamanho é o que o sistema dá ao abrir: um arquivo que cresce ou encolhe durante a leitura é
// FILE_ERROR_CHANGED (nunca um pedaço dele). A memória é a do que foi lido, mais um byte.
[[nodiscard]] bool file_read_upto(Arena *arena, Str8 path, u64 max, Str8 *out, Str8 *error);

// Lê o arquivo comum `path` inteiro em `arena`; mais que `max` bytes é erro ("o arquivo passa de
// ...", sem ler o resto).
[[nodiscard]] bool file_read_all(Arena *arena, Str8 path, u64 max, Str8 *out, Str8 *error);

// Grava `data` em `path` de forma atômica: num temporário da mesma pasta, criado só para isso,
// gravado até o disco e trocado de nome por cima de `path` (a pasta também vai para o disco). Em
// falha, o temporário é apagado e `path` fica como estava; a única exceção é a pasta não ir para o
// disco depois da troca (POSIX, o fsync dela falhou): o arquivo novo já está no lugar, e o erro diz
// que a troca pode não sobreviver a uma queda de energia.
[[nodiscard]] bool file_write_atomic(Arena *arena, Str8 path, Str8 data, Str8 *error);

// Copia o arquivo comum `from` para `to` em blocos (a memória não depende do tamanho), com a mesma
// garantia de file_write_atomic no destino.
[[nodiscard]] bool file_copy(Arena *arena, Str8 from, Str8 to, Str8 *error);

// Lê o arquivo comum `path` do começo ao fim, em blocos, e descarta o que leu: ele fica no cache
// do sistema para quem vai lê-lo inteiro fora de ordem logo depois (o PRAGMA quick_check e o
// VACUUM INTO do SQLite, página a página). A frio, num disco cifrado com btrfs, ler assim um banco
// de 330 MB levou de 17 a 29 s; lido antes em sequência, 0,25 s (medido em 01/12; o aviso
// POSIX_FADV_WILLNEED não adiantou). É só um adianto: uma falha é ignorada, e quem lê depois diz o
// erro de verdade.
void file_preload(Arena *arena, Str8 path);

// Acrescenta `data` no fim de `path`, criado se não existe (só para o usuário: 0600 no POSIX): o
// log em arquivo da plataforma. O arquivo fica aberto só durante a chamada e nenhum programa que o
// processo lança o herda (no POSIX, O_CLOEXEC; no Windows, o handle não é herdável); cada chamada
// grava no fim mesmo com outro processo acrescentando ao mesmo tempo (O_APPEND, FILE_APPEND_DATA).
// Sem fsync: uma queda de energia pode levar o que foi acrescentado por último. Um FIFO sem leitor
// não trava a abertura (é erro).
[[nodiscard]] bool file_append(Arena *arena, Str8 path, Str8 data, Str8 *error);

// Troca o nome de `from` para `to`, substituindo `to` se ele existe (no POSIX e no Windows, de uma
// vez: quem abre `to` vê o velho ou o novo), e grava a troca no disco (a pasta, no POSIX; a
// gravação direta, no Windows): ela sobrevive a uma queda de energia. Os dois na mesma pasta ou no
// mesmo volume.
[[nodiscard]] bool file_rename(Arena *arena, Str8 from, Str8 to, Str8 *error);

// Apaga o arquivo `path`; um que não existe não é erro.
[[nodiscard]] bool file_delete(Arena *arena, Str8 path, Str8 *error);

// Cria a pasta `path` e as que faltam antes dela (como mkdir -p), só para o usuário (0700 no
// POSIX, como pede a especificação XDG); uma que já existe não é erro.
[[nodiscard]] bool file_make_dirs(Arena *arena, Str8 path, Str8 *error);

// Apaga a pasta vazia `path`; uma que não existe não é erro (uma com conteúdo é: nada aqui apaga
// em cascata).
[[nodiscard]] bool file_remove_dir(Arena *arena, Str8 path, Str8 *error);

// Deixa o arquivo `path` executável pelo dono e legível por todos (0755 no POSIX: o que o pacote
// do Linux instala nos programas). No Windows, onde executar não depende de um bit, não faz nada.
[[nodiscard]] bool file_set_executable(Arena *arena, Str8 path, Str8 *error);

// Os bytes livres para quem escreve no disco da pasta `path` (o que um usuário comum pode usar);
// false com o motivo se o sistema não disse.
[[nodiscard]] bool file_disk_free(Arena *arena, Str8 path, u64 *bytes, Str8 *error);

// `path`, com o que se cria ao lado dele (até 4 caracteres a mais: o "-wal" de um banco), passa do
// limite que o sistema impõe a este processo: no Windows, os 259 caracteres do caminho completo
// quando os caminhos longos não estão ligados (o manifesto os declara; o registro decide). O
// tamanho do caminho completo, em caracteres, vai em `length`. Fora do Windows, nunca. Para dizer o
// motivo certo de uma falha ao abrir, que o sistema só diz como "não encontrado".
[[nodiscard]] bool file_path_too_long(Arena *arena, Str8 path, u64 *length);

// Os nomes das entradas da pasta `path` (arquivos, pastas e o resto; sem "." e ".."), em qualquer
// ordem, acrescentados a `names` (strings na arena). No POSIX um nome vem com os bytes que o
// sistema dá (pode não ser UTF-8 válido); no Windows, convertido de UTF-16 (um UTF-16 inválido vira
// U+FFFD). false com o motivo se a pasta não abre ou a leitura dela falha no meio (então `names`
// pode ter recebido parte dos nomes).
[[nodiscard]] bool file_list_dir(Arena *arena, Str8 path, Str8List *names, Str8 *error);

// ---- Vigia --------------------------------------------------------------------------------------
// Avisa quando um arquivo muda, pelo sistema e sem consultar (parado, nenhuma CPU): no Linux, o
// inotify na pasta dele; no Windows, ReadDirectoryChangesW. O arquivo pode ainda não existir (o
// -wal de um banco nasce na primeira gravação): a pasta é vigiada, e só o nome dele conta. Uma
// thread espera (file_watch_wait); qualquer outra pode encerrar a espera (file_watch_cancel). O app
// aberto vigia o -wal do banco assim (docs/arquitetura.md, "App aberto"). No Windows, o aviso de
// um arquivo que outro processo mantém aberto pode atrasar ou faltar (o NTFS leva o tamanho e a
// data à pasta mais tarde): quem precisa saber espera com prazo e confere por conta própria quando
// ele vence (o app: PLATFORM_WATCH_RECHECK_MS, platform_sdl3.c).

typedef struct FileWatch FileWatch;

// Começa a vigiar `path` (a criação, as gravações, a troca de nome por cima). nullptr com o motivo
// em `error` se o sistema não vigia (outro sistema, o limite de vigias do inotify, a pasta que não
// abre): quem chama consulta de tempos em tempos.
[[nodiscard]] FileWatch *file_watch_open(Arena *arena, Str8 path, Str8 *error);

typedef enum : u8 {
    FILE_WATCH_CHANGED, // o arquivo mudou (as mudanças que já chegaram contam como uma só)
    FILE_WATCH_TIMEOUT, // o prazo passou sem mudança
    FILE_WATCH_CLOSED,  // a vigia foi encerrada (file_watch_cancel) ou o sistema falhou
} FileWatchEvent;

// Espera até o arquivo mudar, o prazo de `timeout_ms` passar (-1: sem prazo) ou a vigia ser
// encerrada. Uma thread só espera de cada vez.
[[nodiscard]] FileWatchEvent file_watch_wait(FileWatch *watch, i32 timeout_ms);

// Encerra a vigia: a espera em curso (e toda espera seguinte) volta com false. De qualquer thread.
void file_watch_cancel(FileWatch *watch);

// Fecha a vigia, depois que nenhuma thread espera mais nela.
void file_watch_close(FileWatch *watch);

#endif // BASE_FILE_H
