// test_atualizacao.c — a parte da atualização automática que não depende da janela nem da rede
// (src/atualizacao/): as versões e os nomes do release, o SHA256SUMS e a assinatura dele, e os
// pacotes: os dois bons, feitos pelas ferramentas do dist (o GNU tar com o gzip e o zip), lidos,
// conferidos e gravados; os ruins, um defeito cada, recusados com o motivo
// (tests/dados/atualizacao/, de scripts/gerar_pacotes_teste.py); a instalação do Windows (a troca
// pelos nomes, o desfazer, a desinstalação) numa pasta temporária e o pacote no fim do instalador.

#include "base/base.c"
#include "png/png.c"
#include "atualizacao/atualizacao.c"

#include "test.h"
#include "fuzz_corpus.inc"
#include "fuzz_pacote.inc"

#include <unistd.h> // access, getpid

static const u8 TEST_LINUX[] = {
#embed "dados/atualizacao/linux.tar.gz"
};
static const u8 TEST_WINDOWS[] = {
#embed "dados/atualizacao/windows.zip"
};
static const u8 TEST_PAX[] = {
#embed "dados/atualizacao/pax.tar.gz"
};
static const u8 TEST_USTAR[] = {
#embed "dados/atualizacao/ustar.tar.gz"
};
static const u8 TEST_GUARDADO[] = {
#embed "dados/atualizacao/guardado.zip"
};

#define TEST_RAIZ_LINUX   "MentorIA-9.9.9-linux-x86_64"
#define TEST_RAIZ_WINDOWS "MentorIA-9.9.9-windows-x86_64"
#define TEST_ZEROS \
    "0000000000000000000000000000000000000000000000000000000000000000" // um resumo qualquer
#define TEST_LONGO                                                                        \
    "share/mentoria/brain/API/conteudo/uma-pasta-com-um-nome-bem-comprido/e-outra-ainda/" \
    "arquivo.md"

TEST(test_versoes_e_nomes)
{
    Arena *arena = arena_create(0);
    Atu_Versao v = {0};
    CHECK(atu_versao_ler(S8("0.2.0"), &v) && v.parte[0] == 0 && v.parte[1] == 2 && v.parte[2] == 0);
    CHECK(atu_versao_ler(S8("10.20.300"), &v) && v.parte[2] == 300);
    CHECK(atu_versao_ler(S8(MENTORIA_VERSAO), &v));
    static const char *const invalid[] = {"",      "1",      "1.2",    "1.2.3.4", "v1.2.3",
                                          "1.2.x", " 1.2.3", "1.2.3 ", "1..3",    "1.2.1234567890",
                                          "-1.2.3"};
    for (u32 i = 0; i < ARRAY_COUNT(invalid); i++) {
        CHECK(!atu_versao_ler(str8_cstr(invalid[i]), &v));
    }
    Atu_Versao a = {{0, 9, 9}};
    Atu_Versao b = {{0, 10, 0}};
    Atu_Versao c = {{1, 0, 0}};
    CHECK(atu_versao_comparar(a, b) < 0 && atu_versao_comparar(b, a) > 0);
    CHECK(atu_versao_comparar(b, c) < 0 && atu_versao_comparar(a, a) == 0);
    CHECK_STR8(atu_versao_texto(arena, b), S8("0.10.0"));
    // O "tag_name" da resposta do GitHub; o mesmo nome dentro de um texto (as aspas escapadas) não.
    CHECK(atu_release_versao(S8("{\"url\":\"x\",\"tag_name\": \"v1.4.2\",\"name\":\"M\"}"), &v) &&
          v.parte[0] == 1 && v.parte[1] == 4 && v.parte[2] == 2);
    CHECK(!atu_release_versao(S8("{\"body\":\"o \\\"tag_name\\\":\\\"v9.9.9\\\"\"}"), &v));
    CHECK(!atu_release_versao(S8("{\"tag_name\": \"1.4.2\"}"), &v));
    CHECK(!atu_release_versao(S8("{\"tag_name\": \"v1.4\"}"), &v));
    Atu_Versao n = {{0, 4, 0}};
    CHECK_STR8(atu_pacote_nome(arena, n, ATU_LINUX), S8("MentorIA-0.4.0-linux-x86_64.tar.gz"));
    CHECK_STR8(atu_pacote_nome(arena, n, ATU_WINDOWS), S8("MentorIA-0.4.0-windows-x86_64.zip"));
    CHECK_STR8(atu_pacote_pasta(arena, n, ATU_WINDOWS), S8("MentorIA-0.4.0-windows-x86_64"));
    CHECK_STR8(atu_release_caminho(arena, n, S8("SHA256SUMS")),
               S8("/dahaka637/mentoria/releases/download/v0.4.0/SHA256SUMS"));
    arena_destroy(arena);
}

// A lista assinada por uma chave de teste (feita pelo openssl: o lado que assina é ele, no build).
#define TEST_SOMAS                                                       \
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa  " \
    "MentorIA-9.9.9-linux-x86_64.tar.gz\n"                               \
    "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb  " \
    "MentorIA-9.9.9-windows-x86_64.zip\n"
#define TEST_ASSINATURA                                                \
    "9d68fc8ce6916617d5efd79cecf291f2c984a34763268e9e13ee8a689c45ebe3" \
    "875df664e8456ba224a3cf9963348355f837216702051a7eb3b18c46d6c1d109"

static const Atu_Chave TEST_CHAVE = {"teste", {0xd4, 0xf1, 0x48, 0x54, 0xc2, 0x03, 0x7d, 0xfe,
                                               0xde, 0xfd, 0x32, 0xa0, 0xf2, 0xeb, 0x4b, 0xaa,
                                               0x98, 0xcb, 0xdb, 0x86, 0x29, 0xdb, 0xb1, 0x9d,
                                               0x55, 0x08, 0xb8, 0x0e, 0x72, 0xab, 0x6e, 0x6f}};

TEST(test_somas_e_assinatura)
{
    u8 digest[SHA256_DIGEST_BYTES] = {0};
    CHECK(atu_somas_resumo(S8(TEST_SOMAS), S8("MentorIA-9.9.9-windows-x86_64.zip"), digest));
    CHECK(digest[0] == 0xbb && digest[31] == 0xbb);
    CHECK(!atu_somas_resumo(S8(TEST_SOMAS), S8("MentorIA-9.9.9-windows-x86_64"), digest));
    CHECK(!atu_somas_resumo(S8(TEST_SOMAS), S8(""), digest));
    // O '*' do modo binário e o fim de linha do Windows valem; uma linha torta derruba a lista; o
    // mesmo nome duas vezes, também.
    CHECK(atu_somas_resumo(
              S8("cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc *a\r\n"),
              S8("a"), digest) &&
          digest[0] == 0xcc);
    CHECK(!atu_somas_resumo(S8(TEST_SOMAS "lixo\n"), S8("MentorIA-9.9.9-windows-x86_64.zip"),
                            digest));
    CHECK(!atu_somas_resumo(S8(TEST_SOMAS TEST_SOMAS), S8("MentorIA-9.9.9-windows-x86_64.zip"),
                            digest));
    CHECK(
        !atu_somas_resumo(S8("xyz" TEST_SOMAS), S8("MentorIA-9.9.9-linux-x86_64.tar.gz"), digest));
    // A assinatura: vale pela chave citada; outra chave, outro nome, a lista mudada ou a
    // assinatura mudada, não. Linhas que não são de chave conhecida são puladas.
    CHECK(
        atu_assinatura_confere(S8(TEST_SOMAS), S8("teste " TEST_ASSINATURA "\n"), &TEST_CHAVE, 1));
    CHECK(atu_assinatura_confere(S8(TEST_SOMAS), S8("outra 00\nteste " TEST_ASSINATURA),
                                 &TEST_CHAVE, 1));
    CHECK(
        !atu_assinatura_confere(S8(TEST_SOMAS), S8("outra " TEST_ASSINATURA "\n"), &TEST_CHAVE, 1));
    CHECK(
        !atu_assinatura_confere(S8(TEST_SOMAS "x"), S8("teste " TEST_ASSINATURA), &TEST_CHAVE, 1));
    CHECK(!atu_assinatura_confere(S8(TEST_SOMAS), S8("teste 0" TEST_ASSINATURA), &TEST_CHAVE, 1));
    Atu_Chave outra = TEST_CHAVE;
    outra.publica[0] ^= 1u;
    CHECK(!atu_assinatura_confere(S8(TEST_SOMAS), S8("teste " TEST_ASSINATURA), &outra, 1));
    CHECK(!atu_assinatura_confere(S8(TEST_SOMAS), S8("teste " TEST_ASSINATURA), nullptr, 0));
    // As chaves do programa: a lista existe (vazia até o dono criar a dele).
    u32 total = 99;
    const Atu_Chave *chaves = atu_chaves(&total);
    CHECK(chaves != nullptr && total < 8);
}

// A pasta temporária de um teste, vazia.
static Str8 test_temp_dir(Arena *arena, const char *name)
{
    const char *dir = getenv("TMPDIR");
    return str8_fmt(arena, "%s/concurseiro-test-atualizacao-%s-%d",
                    dir != nullptr && dir[0] != '\0' ? dir : "/tmp", name, (int) getpid());
}

static const Atu_Entrada *test_entrada(const Atu_Pacote *p, Str8 caminho)
{
    for (u32 i = 0; i < p->total; i++) {
        if (str8_equal(p->entradas[i].caminho, caminho)) {
            return &p->entradas[i];
        }
    }
    return nullptr;
}

// Os arquivos de um pacote bom lidos, conferidos e gravados (e apagados depois).
static void test_pacote_bom(Arena *arena, Str8 bytes, Str8 raiz, bool linux_package)
{
    Atu_Pacote p = {0};
    Str8 error = {0};
    CHECK(atu_pacote_ler(arena, bytes, raiz, &p, &error));
    CHECK_STR8(error, S8(""));
    CHECK(atu_pacote_confere(arena, &p, &error));
    CHECK_STR8(error, S8(""));
    if (linux_package) {
        const Atu_Entrada *program = test_entrada(&p, S8("bin/mentoria"));
        const Atu_Entrada *license = test_entrada(&p, S8("LICENSE.md"));
        const Atu_Entrada *deep = test_entrada(&p, S8(TEST_LONGO));
        CHECK(program != nullptr && program->executavel &&
              str8_equal(program->dados, S8("o programa\n")));
        CHECK(license != nullptr && !license->executavel);
        CHECK(deep != nullptr &&
              str8_equal(deep->dados, S8("# Um arquivo fundo\n\nCom acento: ação.\n")));
    } else {
        const Atu_Entrada *exe = test_entrada(&p, S8("mentoria.exe"));
        CHECK(exe != nullptr && exe->dados.len == (u64) 14 * 40);
        CHECK(test_entrada(&p, S8("brain/README.md")) != nullptr);
    }
    Str8 dir = test_temp_dir(arena, linux_package ? "linux" : "windows");
    Str8 path = str8_path_join(arena, dir, S8("preparo"));
    CHECK(atu_pacote_gravar(arena, &p, path, &error));
    CHECK_STR8(error, S8(""));
    // Gravar de novo na mesma pasta é recusado: nunca se mistura com o que sobrou.
    CHECK(!atu_pacote_gravar(arena, &p, path, &error));
    for (u32 i = 0; i < p.total; i++) {
        const Atu_Entrada *e = &p.entradas[i];
        if (e->pasta) {
            continue;
        }
        Str8 file = str8_path_join(arena, path, e->caminho);
        Str8 read = {0};
        CHECK(file_read_all(arena, file, 1u << 20u, &read, &error) && str8_equal(read, e->dados));
        CHECK((access(str8_to_cstr(arena, file), X_OK) == 0) == e->executavel);
    }
    // Apaga o que gravou: os arquivos e as pastas, das mais fundas para as de cima.
    for (u32 i = 0; i < p.total; i++) {
        if (!p.entradas[i].pasta) {
            CHECK(file_delete(arena, str8_path_join(arena, path, p.entradas[i].caminho), &error));
        }
    }
    for (u32 round = 0; round < 8; round++) {
        for (u32 i = 0; i < p.total; i++) {
            Str8 caminho = p.entradas[i].caminho;
            for (u64 at = caminho.len; at > 0; at--) {
                if (caminho.data[at - 1] == '/' || at == caminho.len) {
                    Str8 sub = str8_prefix(caminho, at == caminho.len ? at : at - 1);
                    (void) file_remove_dir(arena, str8_path_join(arena, path, sub), &error);
                }
            }
        }
    }
    CHECK(file_remove_dir(arena, path, &error));
    CHECK(file_remove_dir(arena, dir, &error));
}

TEST(test_pacotes_bons)
{
    Arena *arena = arena_create(0);
    test_pacote_bom(arena, str8(TEST_LINUX, sizeof(TEST_LINUX)), S8(TEST_RAIZ_LINUX), true);
    test_pacote_bom(arena, str8(TEST_WINDOWS, sizeof(TEST_WINDOWS)), S8(TEST_RAIZ_WINDOWS), false);
    // O caminho longo do tar nas outras duas formas (o "path" do pax e o prefixo do ustar) e o zip
    // do Python (outro compressor) também.
    Atu_Pacote p = {0};
    Str8 error = {0};
    CHECK(
        atu_pacote_ler(arena, str8(TEST_PAX, sizeof(TEST_PAX)), S8(TEST_RAIZ_LINUX), &p, &error) &&
        test_entrada(&p, S8(TEST_LONGO)) != nullptr && atu_pacote_confere(arena, &p, &error));
    CHECK(atu_pacote_ler(arena, str8(TEST_USTAR, sizeof(TEST_USTAR)), S8(TEST_RAIZ_LINUX), &p,
                         &error) &&
          test_entrada(&p, S8(TEST_LONGO)) != nullptr && atu_pacote_confere(arena, &p, &error));
    CHECK(atu_pacote_ler(arena, str8(TEST_GUARDADO, sizeof(TEST_GUARDADO)), S8(TEST_RAIZ_WINDOWS),
                         &p, &error) &&
          atu_pacote_confere(arena, &p, &error));
    // A raiz errada (outro pacote, outra versão) é recusada.
    CHECK(!atu_pacote_ler(arena, str8(TEST_LINUX, sizeof(TEST_LINUX)),
                          S8("MentorIA-9.9.8-linux-x86_64"), &p, &error));
    CHECK_STR8(error, S8("o pacote traz um arquivo fora da pasta dele"));
    arena_destroy(arena);
}

TEST(test_pacotes_ruins)
{
    // Cada pacote ruim, com o começo do motivo: a leitura recusa, ou (os do SHA256SUMS) a
    // conferência.
    static const struct {
        const char *file;
        const char *raiz;
        const char *motivo;
        bool na_conferencia;
    } cases[] = {
        {"fora.tar.gz", TEST_RAIZ_LINUX, "o pacote traz um arquivo fora da pasta dele", false},
        {"subida.tar.gz", TEST_RAIZ_LINUX, "o pacote traz um nome de arquivo inválido", false},
        {"absoluto.tar.gz", TEST_RAIZ_LINUX, "o pacote traz um arquivo fora da pasta dele", false},
        {"link.tar.gz", TEST_RAIZ_LINUX, "o pacote traz um link ou um arquivo especial", false},
        {"repetido.tar.gz", TEST_RAIZ_LINUX, "o pacote traz o mesmo arquivo duas vezes", false},
        {"reservado.tar.gz", TEST_RAIZ_LINUX, "o pacote traz um nome de arquivo inválido", false},
        {"cortado.tar.gz", TEST_RAIZ_LINUX, "o tar do pacote está truncado", false},
        {"tamanho.tar.gz", TEST_RAIZ_LINUX, "o gzip do pacote não descomprime", false},
        {"crc.tar.gz", TEST_RAIZ_LINUX, "o gzip do pacote está corrompido (CRC)", false},
        {"cabecalho.tar.gz", TEST_RAIZ_LINUX, "o tar do pacote está corrompido", false},
        {"soma.tar.gz", TEST_RAIZ_LINUX, "o arquivo bin/mentoria do pacote não confere", true},
        {"sobrando.tar.gz", TEST_RAIZ_LINUX, "o SHA256SUMS do pacote não lista exatamente", true},
        {"reservado.zip", TEST_RAIZ_WINDOWS, "o pacote traz um nome de arquivo inválido", false},
        {"barra.zip", TEST_RAIZ_WINDOWS, "o pacote traz um arquivo fora da pasta dele", false},
        {"fora.zip", TEST_RAIZ_WINDOWS, "o pacote traz um arquivo fora da pasta dele", false},
        {"crc.zip", TEST_RAIZ_WINDOWS, "o zip do pacote está corrompido (CRC)", false},
        {"cifrado.zip", TEST_RAIZ_WINDOWS, "o zip do pacote está cifrado", false},
        {"cortado.zip", TEST_RAIZ_WINDOWS, "o zip do pacote está truncado", false},
    };
    Arena *arena = arena_create(0);
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        Str8 path = str8_fmt(arena, "tests/dados/atualizacao/%s", cases[i].file);
        Str8 bytes = {0};
        Str8 error = {0};
        CHECK(file_read_all(arena, path, 1u << 20u, &bytes, &error));
        Atu_Pacote p = {0};
        bool read = atu_pacote_ler(arena, bytes, str8_cstr(cases[i].raiz), &p, &error);
        if (cases[i].na_conferencia) {
            CHECK(read);
            CHECK(!atu_pacote_confere(arena, &p, &error));
        } else {
            CHECK(!read);
        }
        if (!str8_starts_with(error, str8_cstr(cases[i].motivo))) {
            fprintf(stderr, "  %s: \"%.*s\"\n", cases[i].file, (int) error.len,
                    (const char *) error.data);
            CHECK(false);
        }
    }
    // Lixo, vazio, e nem tar.gz nem zip.
    Atu_Pacote p = {0};
    Str8 error = {0};
    CHECK(!atu_pacote_ler(arena, S8(""), S8(TEST_RAIZ_LINUX), &p, &error));
    CHECK(!atu_pacote_ler(arena, S8("PK\x03\x04"), S8(TEST_RAIZ_LINUX), &p, &error));
    CHECK(!atu_pacote_ler(arena, S8("\x1f\x8b\x08"), S8(TEST_RAIZ_LINUX), &p, &error));
    CHECK(!atu_pacote_ler(arena, S8("<html>"), S8(TEST_RAIZ_LINUX), &p, &error));
    CHECK_STR8(error, S8("o pacote não é um tar.gz nem um zip"));
    arena_destroy(arena);
}

// O corpus mínimo do fuzzer (tests/fuzz/pacote/, ./build.sh fuzz pacote) pelo mesmo alvo dele.
// ---- A instalação do Windows (a troca pelos nomes, o desfazer, a desinstalação) -------------

static bool test_arquivo(Arena *arena, Str8 path, Str8 *data)
{
    Str8 error = {0};
    FileInfo info = {0};
    return file_info(arena, path, &info, &error) && info.kind == FILE_KIND_REGULAR &&
           (data == nullptr || file_read_all(arena, path, 1u << 20u, data, &error));
}

// Algum ".anterior" (ou sobra dele) em `pasta`, até dois níveis?
static bool test_sobrou_anterior(Arena *arena, Str8 pasta)
{
    Str8List names = {0};
    Str8 error = {0};
    if (!file_list_dir(arena, pasta, &names, &error)) {
        return false;
    }
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        if (str8_find(n->string, S8(ATU_ANTERIOR), 0) < n->string.len ||
            test_sobrou_anterior(arena, str8_path_join(arena, pasta, n->string))) {
            return true;
        }
    }
    return false;
}

TEST(test_instalacao_windows)
{
    Arena *arena = arena_create(0);
    Atu_Pacote p = {0};
    Str8 error = {0};
    CHECK(atu_pacote_ler(arena, str8(TEST_WINDOWS, sizeof(TEST_WINDOWS)), S8(TEST_RAIZ_WINDOWS), &p,
                         &error));
    Str8 dir = test_temp_dir(arena, "instalacao");
    Str8 pasta = str8_path_join(arena, dir, S8("Programas/MentorIA"));
    Str8 preparo = str8_path_join(arena, dir, S8("preparo"));
    Str8 exe = str8_path_join(arena, pasta, S8("mentoria.exe"));
    const Atu_Entrada *novo = test_entrada(&p, S8("mentoria.exe"));
    CHECK(novo != nullptr);
    // Numa pasta nova: tudo do pacote, nada guardado, o preparo apagado.
    CHECK(atu_instalar(arena, &p, pasta, preparo, &error));
    Str8List files = atu_pacote_arquivos(arena, &p);
    for (Str8Node *n = files.first; n != nullptr; n = n->next) {
        Str8 data = {0};
        const Atu_Entrada *e = test_entrada(&p, n->string);
        CHECK(test_arquivo(arena, str8_path_join(arena, pasta, n->string), &data) &&
              str8_equal(data, e->dados));
    }
    CHECK(!test_sobrou_anterior(arena, pasta) && !test_arquivo(arena, preparo, nullptr));
    // A lista da pasta instalada tem os arquivos do pacote, nem um a mais, nem um a menos.
    Str8List instalados = atu_instalados(arena, pasta);
    u32 count = 0;
    for (Str8Node *n = instalados.first; n != nullptr; n = n->next) {
        CHECK(atu_lista_tem(&files, n->string));
        count++;
    }
    for (Str8Node *n = files.first; n != nullptr; n = n->next) {
        CHECK(atu_lista_tem(&instalados, n->string));
        count--;
    }
    CHECK(count == 0);
    // Por cima de uma "versão velha": um .exe diferente, um arquivo que só ela tinha (no
    // SHA256SUMS dela), uma sobra de outra troca e um arquivo de quem usa, que fica.
    Str8 sums = {0};
    CHECK(test_arquivo(arena, str8_path_join(arena, pasta, S8(ATU_SOMAS_NOME)), &sums));
    Str8 velho_sums = str8_fmt(arena, "%.*s%.64s  so-na-velha.dll\n%.64s  ../fora.txt\n",
                               (int) sums.len, (const char *) sums.data, TEST_ZEROS, TEST_ZEROS);
    CHECK(file_write_atomic(arena, str8_path_join(arena, pasta, S8(ATU_SOMAS_NOME)), velho_sums,
                            &error));
    CHECK(file_write_atomic(arena, str8_path_join(arena, pasta, S8("so-na-velha.dll")), S8("v"),
                            &error));
    CHECK(file_write_atomic(arena, exe, S8("velho"), &error));
    CHECK(file_write_atomic(arena, str8_path_join(arena, pasta, S8("mentoria.exe" ATU_ANTERIOR)),
                            S8("sobra"), &error));
    CHECK(file_write_atomic(arena, str8_path_join(arena, pasta, S8("meu.txt")), S8("meu"), &error));
    // O caminho que sai da pasta, num SHA256SUMS mexido, não entra na lista.
    instalados = atu_instalados(arena, pasta);
    for (Str8Node *n = instalados.first; n != nullptr; n = n->next) {
        CHECK(!str8_equal(n->string, S8("../fora.txt")));
    }
    // Uma troca que falha no meio (um nome guardado que não pode ser criado) desfaz tudo.
    Str8 bloqueio = str8_path_join(arena, pasta, S8("brain/README.md" ATU_ANTERIOR));
    CHECK(file_make_dirs(arena, bloqueio, &error));
    CHECK(!atu_instalar(arena, &p, pasta, preparo, &error));
    Str8 data = {0};
    CHECK(test_arquivo(arena, exe, &data) && str8_equal(data, S8("velho")));
    CHECK(test_arquivo(arena, str8_path_join(arena, pasta, S8("so-na-velha.dll")), nullptr));
    CHECK(!test_arquivo(arena, preparo, nullptr));
    CHECK(file_remove_dir(arena, bloqueio, &error));
    // De novo, sem o bloqueio: a nova no lugar, o que só a velha tinha sai, o de quem usa fica.
    CHECK(atu_instalar(arena, &p, pasta, preparo, &error));
    CHECK(test_arquivo(arena, exe, &data) && str8_equal(data, novo->dados));
    CHECK(!test_arquivo(arena, str8_path_join(arena, pasta, S8("so-na-velha.dll")), nullptr));
    CHECK(test_arquivo(arena, str8_path_join(arena, pasta, S8("meu.txt")), nullptr));
    CHECK(!test_sobrou_anterior(arena, pasta));
    // A desinstalação: só o que é do pacote (menos o que fica), as pastas dele vazias saem, e a
    // pasta com o arquivo de quem usa fica.
    CHECK(atu_desinstalar(arena, pasta, S8("mentoria.exe"), &error));
    CHECK(test_arquivo(arena, exe, nullptr) &&
          test_arquivo(arena, str8_path_join(arena, pasta, S8("meu.txt")), nullptr));
    CHECK(!test_arquivo(arena, str8_path_join(arena, pasta, S8(ATU_SOMAS_NOME)), nullptr));
    FileInfo info = {0};
    CHECK(file_info(arena, str8_path_join(arena, pasta, S8("brain")), &info, &error) &&
          info.kind == FILE_KIND_MISSING);
    // Sem o SHA256SUMS, não é instalação: nada sai.
    CHECK(!atu_desinstalar(arena, pasta, S8(""), &error));
    CHECK(test_arquivo(arena, exe, nullptr));
    CHECK(atu_apagar_pasta(arena, dir));
    CHECK(file_info(arena, dir, &info, &error) && info.kind == FILE_KIND_MISSING);
    arena_destroy(arena);
}

// O instalador: o programa, o zip e o rodapé (a versão, o tamanho e a marca).
static Str8 test_instalador(Arena *arena, Str8 zip, const char *versao, u64 size, const char *marca)
{
    u8 tail[ATU_RODAPE_BYTES] = {0};
    memcpy(tail, versao, strlen(versao) + 1u); // com o zero do fim, como o rodapé
    for (u32 k = 0; k < 8; k++) {
        tail[16 + k] = (u8) (size >> (8u * k));
    }
    memcpy(tail + 24, marca, 16);
    Str8 stub = S8("MZ o programa");
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, stub.len + zip.len + sizeof(tail));
    memcpy(out, stub.data, stub.len);
    memcpy(out + stub.len, zip.data, zip.len);
    memcpy(out + stub.len + zip.len, tail, sizeof(tail));
    return str8(out, stub.len + zip.len + sizeof(tail));
}

TEST(test_instalador_pacote)
{
    Arena *arena = arena_create(0);
    Str8 zip = str8(TEST_WINDOWS, sizeof(TEST_WINDOWS));
    Str8 pacote = {0};
    Atu_Versao v = {0};
    Str8 bom = test_instalador(arena, zip, "9.9.9", zip.len, "MentorIA-pacote!");
    CHECK(atu_instalador_pacote(bom, &pacote, &v));
    CHECK(str8_equal(pacote, zip) && v.parte[0] == 9 && v.parte[1] == 9 && v.parte[2] == 9);
    // O desinstalador (sem rodapé), a marca errada, o tamanho maior que o arquivo ou zero e a
    // versão que não é versão: nenhum pacote.
    CHECK(!atu_instalador_pacote(S8("MZ o programa"), &pacote, &v));
    CHECK(!atu_instalador_pacote(test_instalador(arena, zip, "9.9.9", zip.len, "MentorIA-pacote?"),
                                 &pacote, &v));
    CHECK(!atu_instalador_pacote(
        test_instalador(arena, zip, "9.9.9", zip.len + 100u, "MentorIA-pacote!"), &pacote, &v));
    CHECK(!atu_instalador_pacote(test_instalador(arena, zip, "9.9.9", 0, "MentorIA-pacote!"),
                                 &pacote, &v));
    CHECK(!atu_instalador_pacote(test_instalador(arena, zip, "9.9", zip.len, "MentorIA-pacote!"),
                                 &pacote, &v));
    arena_destroy(arena);
}

static void test_fuzz_pacote_one(void *user, const u8 *data, u64 size)
{
    fuzz_pacote_input(user, data, size);
}

TEST(test_fuzz_corpus)
{
    Arena *arena = arena_create(MB(4));
    CHECK(fuzz_corpus_replay(arena, "tests/fuzz/pacote", test_fuzz_pacote_one, arena) >= 10);
    arena_destroy(arena);
}

int main(void)
{
    RUN_TEST(test_versoes_e_nomes);
    RUN_TEST(test_somas_e_assinatura);
    RUN_TEST(test_pacotes_bons);
    RUN_TEST(test_pacotes_ruins);
    RUN_TEST(test_instalacao_windows);
    RUN_TEST(test_instalador_pacote);
    RUN_TEST(test_fuzz_corpus);
    scratch_release_thread();
    return test_finish("atualizacao");
}
