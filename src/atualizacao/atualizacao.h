// atualizacao.h — a atualização automática (docs/versoes.md, "A atualização automática"): a parte
// que não depende da janela nem da rede, testável sozinha. A versão e os nomes do release, a lista
// de resumos (o SHA256SUMS) e a assinatura dela, e o pacote baixado: lido inteiro na memória,
// conferido e gravado numa pasta de preparo; e a instalação do Windows: a troca de versão pelos
// nomes, o desfazer, a desinstalação e o pacote no fim do instalador. Quem baixa, decide quando
// instalar e fala com o sistema é a plataforma (platform_atualizar.c, instalador_win32.c).
//
// O pacote é dado de fora: tudo aqui é conferido e vira erro em português, nunca ASSERT. A
// confiança vem da assinatura Ed25519 do SHA256SUMS do release, pela chave do dono embutida no
// programa (atualizacao_chaves.inc); o SHA256SUMS diz o resumo de cada pacote, e cada pacote traz
// o SHA256SUMS dos arquivos dele.

#ifndef ATUALIZACAO_H
#define ATUALIZACAO_H

#include "base/base.h"

// ---- Versões ----------------------------------------------------------------------------------

typedef struct Atu_Versao {
    u32 parte[3]; // MAJOR, MINOR, PATCH
} Atu_Versao;

// "X.Y.Z" (só algarismos, até 9 em cada parte, sem nada antes nem depois) em `out`.
[[nodiscard]] bool atu_versao_ler(Str8 text, Atu_Versao *out);
// Negativo, zero ou positivo: `a` é mais velha, igual ou mais nova que `b`.
i32 atu_versao_comparar(Atu_Versao a, Atu_Versao b);
[[nodiscard]] Str8 atu_versao_texto(Arena *arena, Atu_Versao v);
// A versão do release na resposta de releases/latest: o "tag_name", "vX.Y.Z". false se não há ou
// se é outra coisa.
[[nodiscard]] bool atu_release_versao(Str8 json, Atu_Versao *out);

// ---- O release --------------------------------------------------------------------------------

typedef enum : u8 {
    ATU_LINUX,   // MentorIA-X.Y.Z-linux-x86_64.tar.gz
    ATU_WINDOWS, // MentorIA-X.Y.Z-windows-x86_64.zip
} Atu_Sistema;

// O nome da pasta de dentro do pacote ("MentorIA-X.Y.Z-linux-x86_64") e o do arquivo dele.
[[nodiscard]] Str8 atu_pacote_pasta(Arena *arena, Atu_Versao v, Atu_Sistema sistema);
[[nodiscard]] Str8 atu_pacote_nome(Arena *arena, Atu_Versao v, Atu_Sistema sistema);
// O caminho de um arquivo do release em github.com (o host fica com quem chama):
// "/dahaka637/mentoria/releases/download/vX.Y.Z/<nome>".
[[nodiscard]] Str8 atu_release_caminho(Arena *arena, Atu_Versao v, Str8 nome);

// ---- Os resumos e a assinatura ----------------------------------------------------------------

#define ATU_SOMAS_NOME      "SHA256SUMS"
#define ATU_ASSINATURA_NOME "SHA256SUMS.sig"

// O resumo SHA-256 de `nome` na lista `somas` (o formato do sha256sum: "<64 dígitos>  <nome>" por
// linha, com o '*' do modo binário aceito). false se não está, se está duas vezes ou se a lista é
// outra coisa.
[[nodiscard]] bool atu_somas_resumo(Str8 somas, Str8 nome, u8 resumo[SHA256_DIGEST_BYTES]);

// Uma chave pública confiável: o nome dela (o que a assinatura cita) e os 32 bytes.
typedef struct Atu_Chave {
    const char *nome;
    u8 publica[ED25519_KEY_BYTES];
} Atu_Chave;

// As chaves em que o programa confia (atualizacao_chaves.inc).
const Atu_Chave *atu_chaves(u32 *total);

// A assinatura `assinatura` (o SHA256SUMS.sig: uma linha "<nome da chave> <128 dígitos>" por chave,
// para trocar de chave sem deixar ninguém para trás) vale para `somas` por alguma das `chaves`?
[[nodiscard]] bool atu_assinatura_confere(Str8 somas, Str8 assinatura, const Atu_Chave *chaves,
                                          u32 total);

// ---- O pacote ---------------------------------------------------------------------------------

#define ATU_PACOTE_MAX   (64ull << 20u)  // o arquivo baixado (o maior hoje tem 6 MB)
#define ATU_ARQUIVO_MAX  (128ull << 20u) // um arquivo de dentro
#define ATU_TOTAL_MAX    (256ull << 20u) // todos os de dentro, descomprimidos
#define ATU_ENTRADAS_MAX 4096u

typedef struct Atu_Entrada {
    Str8 caminho; // relativo à pasta do pacote, com '/'
    Str8 dados;   // vazio numa pasta
    bool pasta;
    bool executavel; // o bit de execução do tar (no zip, nunca)
} Atu_Entrada;

typedef struct Atu_Pacote {
    Atu_Entrada *entradas;
    u32 total;
} Atu_Pacote;

// Lê o pacote `arquivo` (tar.gz ou zip, pelos primeiros bytes) inteiro em `arena`. Todas as
// entradas ficam dentro da pasta `raiz` (atu_pacote_pasta), que sai do caminho. Recusa: um caminho
// absoluto, com "..", ".", parte vazia, '\', ':' ou caractere de controle, UTF-8 inválido, um nome
// que o Windows não aceita (CON, NUL, COM1... e o terminado em ponto ou espaço), uma parte acima de
// 255 bytes, o mesmo caminho duas vezes; um link, um dispositivo, um arquivo cifrado; os limites
// acima; o CRC do gzip e de cada arquivo do zip que não fecha, e o cabeçalho do tar com a soma
// errada.
[[nodiscard]] bool atu_pacote_ler(Arena *arena, Str8 arquivo, Str8 raiz, Atu_Pacote *out,
                                  Str8 *error);

// Cada arquivo do pacote confere com o SHA256SUMS de dentro dele, que lista todos os outros: nem
// um a mais, nem um a menos, nem um resumo diferente.
[[nodiscard]] bool atu_pacote_confere(Arena *arena, const Atu_Pacote *pacote, Str8 *error);

// Grava o pacote na pasta `destino` (criada aqui; uma que já existe é erro, para nunca misturar
// com o que sobrou de outra vez), cada arquivo de forma atômica, os executáveis com o bit (POSIX).
[[nodiscard]] bool atu_pacote_gravar(Arena *arena, const Atu_Pacote *pacote, Str8 destino,
                                     Str8 *error);

// ---- A instalação do Windows -----------------------------------------------------------------
// A pasta instalada no Windows é a do pacote, e o SHA256SUMS dela diz o que é da instalação. Trocar
// de versão é trocar nomes: cada arquivo da versão de agora vira "<nome>.anterior" (o .exe e as
// DLLs de um programa aberto podem mudar de nome, não ser sobrescritos), e os novos entram;
// desfazer é o contrário. Usam: a atualização automática do Windows (platform_atualizar.c) e o
// instalador (docs/versoes.md, "O instalador do Windows").

#define ATU_ANTERIOR ".anterior"

// A pasta de trabalho da atualização automática, dentro da do log do app (%LOCALAPPDATA%\MentorIA
// no Windows), e o diário da transação nela (platform_atualizar.c). O instalador apaga o diário de
// uma atualização que ficou pela metade: a instalação dele vale por cima, e a abertura seguinte não
// pode desfazer a atualização velha sobre ela.
#define ATU_PASTA_TRABALHO "atualizacao"
#define ATU_DIARIO         "transacao.txt"

// Apaga a pasta `pasta` e tudo dentro dela (até 16 níveis; uma que não existe não é erro).
[[nodiscard]] bool atu_apagar_pasta(Arena *arena, Str8 pasta);

// Os arquivos da instalação em `pasta`: os que o SHA256SUMS dela lista (só os caminhos que um
// pacote aceitaria) e ele mesmo. Vazia sem o SHA256SUMS.
[[nodiscard]] Str8List atu_instalados(Arena *arena, Str8 pasta);
// Os arquivos (não as pastas) do pacote, com o SHA256SUMS dele.
[[nodiscard]] Str8List atu_pacote_arquivos(Arena *arena, const Atu_Pacote *pacote);

// Troca a instalação de `pasta` (os arquivos `antes`) pela de `preparo` (os `depois`): as sobras
// .anterior de uma troca de antes saem (uma em uso muda para .anterior-1...), cada arquivo de
// `antes` e `depois` que existe vira .anterior, e os de `depois` são copiados. Numa falha, para; o
// atu_destrocar desfaz o que foi feito.
[[nodiscard]] bool atu_trocar(Arena *arena, Str8 preparo, Str8 pasta, const Str8List *antes,
                              const Str8List *depois, Str8 *error);
// Põe a de antes de volta: cada .anterior volta ao nome, e o que só a nova trouxe sai. Segue até o
// fim mesmo com uma falha no meio, para desfazer o máximo; false se algo ficou.
[[nodiscard]] bool atu_destrocar(Arena *arena, Str8 pasta, const Str8List *antes,
                                 const Str8List *depois, Str8 *error);
// Depois da troca confirmada: os .anterior (e as sobras) de `caminhos` saem; um em uso fica para a
// próxima troca.
void atu_troca_limpar(Arena *arena, Str8 pasta, const Str8List *caminhos);

// Instala o pacote em `pasta` (nova ou com uma instalação de qualquer versão): grava em `preparo`
// (que é apagada antes e depois), troca e limpa; numa falha, desfaz, e a pasta fica como estava.
[[nodiscard]] bool atu_instalar(Arena *arena, const Atu_Pacote *pacote, Str8 pasta, Str8 preparo,
                                Str8 *error);

// Tira a instalação de `pasta`: só os arquivos do SHA256SUMS dela, com os .anterior deles, menos
// `manter` (o desinstalador em execução, que sai depois); as pastas do pacote que ficaram vazias e
// a própria `pasta`, se vazia. Nada que não é do pacote sai. O SHA256SUMS sai por último: uma
// desinstalação interrompida pode ser repetida. false, com o motivo, se a pasta não tem uma
// instalação ou se um arquivo não saiu.
[[nodiscard]] bool atu_desinstalar(Arena *arena, Str8 pasta, Str8 manter, Str8 *error);

// O instalador do Windows é o programa dele com o pacote zip do release no fim e um rodapé de
// ATU_RODAPE_BYTES: a versão "X.Y.Z" (16 bytes, completados com zeros), o tamanho do zip (u64
// little-endian) e a marca "MentorIA-pacote!" (16). Monta: o build.sh (dist_instalador).
#define ATU_RODAPE_BYTES 40u

// O pacote e a versão no fim de `programa` (os bytes do instalador). false se não há rodapé ou se
// ele não fecha (o desinstalador, o mesmo programa sem pacote, cai aqui).
[[nodiscard]] bool atu_instalador_pacote(Str8 programa, Str8 *pacote, Atu_Versao *versao);

#endif // ATUALIZACAO_H
