// test_platform.c — o que as plataformas conferem antes de mandar algo para fora do programa
// (src/platform/platform_links.c): caminho → o que o sistema abre (POSIX: URI file:// com
// percent-encoding; Windows com unidade e de rede: o próprio caminho), arquivos que são programas
// (também como o Windows resolve o nome), o que abrir para cada pedido do app e as URLs que a rede
// aceita (só https, só os hosts e caminhos permitidos).

#include "base/base.c"
#include "platform/platform_links.c"

#include "test.h"

TEST(test_file_target)
{
    Arena *arena = arena_create(0);
    struct {
        const char *path;
        const char *target;
    } cases[] = {
        // brain/API/banco-de-dados.md, "No app e na plataforma". POSIX: a URI file://.
        {"/home/dahaka/Área de trabalho/Lei 90.pdf",
         "file:///home/dahaka/%C3%81rea%20de%20trabalho/Lei%2090.pdf"},
        {"/home/dahaka/C#/a?b%.pdf", "file:///home/dahaka/C%23/a%3Fb%25.pdf"},
        {"/home/dahaka/a\\b.pdf", "file:///home/dahaka/a%5Cb.pdf"},
        // Windows: o próprio caminho, com '\', sem codificar nada (o ShellExecuteW não acha
        // "Ação.pdf" pela URI com o UTF-8 em %XX).
        {"C:\\Users\\dahaka\\Documentos\\Ação.pdf", "C:\\Users\\dahaka\\Documentos\\Ação.pdf"},
        {"C:/Users/dahaka/a b.pdf", "C:\\Users\\dahaka\\a b.pdf"},
        {"\\\\servidor\\pasta\\a.pdf", "\\\\servidor\\pasta\\a.pdf"},
        {"d:\\x#1%.pdf", "d:\\x#1%.pdf"},
        // Os que passam como estão e os reservados de URI.
        {"/a-b_c.d~e/f", "file:///a-b_c.d~e/f"},
        {"/x:y;z=1&w+v,u'(t)", "file:///x%3Ay%3Bz%3D1%26w%2Bv%2Cu%27%28t%29"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        CHECK_STR8(platform_file_target(arena, str8_cstr(cases[i].path)),
                   str8_cstr(cases[i].target));
    }
    // O que não é caminho completo não vira alvo.
    const char *relative[] = {"", "/", "apostila.pdf", "~/a.pdf", "C:", "C:x", "\\\\\\x", "./a"};
    for (u32 i = 0; i < ARRAY_COUNT(relative); i++) {
        CHECK(platform_file_target(arena, str8_cstr(relative[i])).len == 0);
    }
    arena_destroy(arena);
}

TEST(test_programs)
{
    const char *programs[] = {"/home/dahaka/instalar.exe",
                              "C:\\x\\atalho.LNK",
                              "/home/dahaka/script.sh",
                              "/home/dahaka/app.AppImage",
                              "/a/b.Desktop",
                              "\\\\s\\p\\x.BAT",
                              "/a/.b.js"};
    for (u32 i = 0; i < ARRAY_COUNT(programs); i++) {
        CHECK(platform_path_is_program(str8_cstr(programs[i])));
    }
    // Como o Windows resolve o nome: sem os '.' e ' ' do fim ("a.exe." abre a.exe), e cada fluxo
    // do NTFS (depois de ':') conta.
    const char *resolved[] = {"C:\\x\\a.exe.",      "C:\\x\\a.exe . .",
                              "/home/dahaka/a.sh ", "C:\\x\\a.exe::$DATA",
                              "C:\\x\\a.exe:fluxo", "C:\\x\\a.pdf:b.exe",
                              "C:\\x\\a.pdf:.exe",  "C:\\x\\a.pdf:b.exe:$DATA"};
    for (u32 i = 0; i < ARRAY_COUNT(resolved); i++) {
        CHECK(platform_path_is_program(str8_cstr(resolved[i])));
    }
    const char *documents[] = {"/home/dahaka/sem-extensao",
                               "/home/dahaka/pasta.exe/apostila.pdf",
                               "/home/dahaka/.bashrc",
                               "/a/b.exe.pdf",
                               "C:\\a\\b.shx",
                               "/a/b.",
                               "/a/b.jsx",
                               "C:\\x\\a.pdf.",
                               "/home/dahaka/Aula 1: Crase.pdf"};
    for (u32 i = 0; i < ARRAY_COUNT(documents); i++) {
        CHECK(!platform_path_is_program(str8_cstr(documents[i])));
    }
}

TEST(test_open_target)
{
    Arena *arena = arena_create(0);
    Str8 uri = {0};
    CHECK(platform_open_target(arena, S8("https://www.planalto.gov.br/x.htm#art37"), &uri) ==
          APP_OPEN_OK);
    CHECK_STR8(uri, S8("https://www.planalto.gov.br/x.htm#art37"));
    CHECK(platform_open_target(arena, S8("HTTP://exemplo.com"), &uri) == APP_OPEN_OK);
    CHECK(platform_open_target(arena, S8("/home/dahaka/a b.pdf"), &uri) == APP_OPEN_OK);
    CHECK_STR8(uri, S8("file:///home/dahaka/a%20b.pdf"));
    CHECK(platform_open_target(arena, S8("C:/Aulas/Ação.mp4"), &uri) == APP_OPEN_OK);
    CHECK_STR8(uri, S8("C:\\Aulas\\Ação.mp4"));
    // Programa: nunca abre (nem por link de arquivo, nem com o nome que o Windows encurta).
    CHECK(platform_open_target(arena, S8("/home/dahaka/x.sh"), &uri) == APP_OPEN_PROGRAM);
    CHECK(uri.len == 0);
    CHECK(platform_open_target(arena, S8("C:\\x\\a.exe."), &uri) == APP_OPEN_PROGRAM);
    // Nem http(s), nem caminho completo; link com espaço ou controle.
    const char *invalid[] = {"file:///home/a.pdf", "javascript:alert(1)", "ftp://x/y", "a.pdf",
                             "https://a b.com",    "https://x\x01y",      "https://",  ""};
    for (u32 i = 0; i < ARRAY_COUNT(invalid); i++) {
        CHECK(platform_open_target(arena, str8_cstr(invalid[i]), &uri) == APP_OPEN_INVALID);
    }
    arena_destroy(arena);
}

TEST(test_fetch_allowed)
{
    Str8 host = {0};
    Str8 path = {0};
    CHECK(platform_fetch_allowed(S8("https://www.youtube.com/oembed?format=json&url=https%3A%2F%2F"
                                    "www.youtube.com%2Fwatch%3Fv%3D5uMooAjtVis"),
                                 &host, &path));
    CHECK_STR8(host, S8("www.youtube.com"));
    CHECK(str8_starts_with(path, S8("/oembed?format=json")));
    CHECK(platform_fetch_allowed(S8("https://i.ytimg.com/vi/5uMooAjtVis/mqdefault.jpg"), &host,
                                 &path));
    CHECK_STR8(path, S8("/vi/5uMooAjtVis/mqdefault.jpg"));
    CHECK(platform_fetch_allowed(
        S8("https://api.github.com/repos/dahaka637/mentoria/releases/latest"), &host, &path));
    CHECK_STR8(host, S8("api.github.com"));
    const char *refused[] = {
        "http://i.ytimg.com/vi/x/mqdefault.jpg",                       // sem TLS
        "https://i.ytimg.com:443/vi/x/mqdefault.jpg",                  // porta
        "https://user@i.ytimg.com/vi/x/mqdefault.jpg",                 // usuário
        "https://I.YTIMG.COM/vi/x/mqdefault.jpg",                      // o host é comparado exato
        "https://i.ytimg.com.evil.com/vi/x.jpg",                       // outro host
        "https://evil.com/i.ytimg.com/vi/x.jpg",                       // outro host
        "https://www.youtube.com/watch?v=5uMooAjtVis",                 // caminho fora da lista
        "https://i.ytimg.com/an/x.jpg",                                // idem
        "https://api.github.com/repos/outro/mentoria/releases/latest", // outro repositório
        "https://api.github.com/user",                                 // o resto da API
        "https://i.ytimg.com",                                         // sem caminho
        "https://i.ytimg.com/vi/a b/mqdefault.jpg",                    // espaço
        "https://i.ytimg.com/vi/é/mqdefault.jpg",                      // fora do ASCII
        "file:///etc/passwd",
        "",
    };
    for (u32 i = 0; i < ARRAY_COUNT(refused); i++) {
        CHECK(!platform_fetch_allowed(str8_cstr(refused[i]), &host, &path));
        CHECK(
            !platform_update_allowed(str8_cstr(refused[i]), &host, &path) ||
            str8_starts_with(str8_cstr(refused[i]), S8("https://api.github.com/repos/dahaka637")));
    }
    // A atualização: os arquivos dos releases e os destinos do redirecionamento do GitHub; o app
    // não os pede (nem o resto do github.com).
    CHECK(platform_update_allowed(
        S8("https://github.com/dahaka637/mentoria/releases/download/v0.4.0/SHA256SUMS"), &host,
        &path));
    CHECK_STR8(host, S8("github.com"));
    CHECK(!platform_fetch_allowed(
        S8("https://github.com/dahaka637/mentoria/releases/download/v0.4.0/SHA256SUMS"), &host,
        &path));
    CHECK(platform_update_allowed(
        S8("https://release-assets.githubusercontent.com/github-production-release-asset/"
           "1/2?sp=r&sv=2018-11-09&sr=b&spr=https&se=2026-12-09&sig=abc%2Fdef"),
        &host, &path));
    CHECK(platform_update_allowed(
        S8("https://objects.githubusercontent.com/github-production-release-asset-2e65be/1/2?x=y"),
        &host, &path));
    CHECK(platform_update_allowed(
        S8("https://api.github.com/repos/dahaka637/mentoria/releases/latest"), &host, &path));
    const char *update_refused[] = {
        "https://github.com/dahaka637/outro/releases/download/v1.0.0/x",
        "https://github.com/dahaka637/mentoria/archive/refs/tags/v1.0.0.zip",
        "https://github.com.evil.com/dahaka637/mentoria/releases/download/v1/x",
        "https://release-assets.githubusercontent.com/outra-coisa/1",
        "https://raw.githubusercontent.com/dahaka637/mentoria/main/build.sh",
        "http://github.com/dahaka637/mentoria/releases/download/v1.0.0/x",
    };
    for (u32 i = 0; i < ARRAY_COUNT(update_refused); i++) {
        CHECK(!platform_update_allowed(str8_cstr(update_refused[i]), &host, &path));
    }
}

int main(void)
{
    RUN_TEST(test_file_target);
    RUN_TEST(test_programs);
    RUN_TEST(test_open_target);
    RUN_TEST(test_fetch_allowed);
    scratch_release_thread();
    return test_finish("platform");
}
