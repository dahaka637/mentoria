// agente_material.c — o material em PDF que o agente faz (brain/API/modelos/material/README.md):
// `material pdf CHAVE` lê <brain>/materiais/<chave>/material.html, põe nele o molde (o tema, os
// css/*.css e os js/*.js do modelo, em ordem de nome, as fontes do app com os ícones e a marca,
// tudo dentro do HTML, em data:) e os .css que o agente pôs na pasta do material, e imprime em A4
// com um navegador Chromium do sistema (Chrome, Chromium, Edge, Brave; ou o de MENTORIA_NAVEGADOR),
// sem janela, nas duas versões: a clara em <brain>/materiais/<chave>.pdf e a escura em
// <chave>.escuro.pdf (--tema imprime só uma). O link do material é materiais/<chave>.pdf
// (db_material_own): o app abre do brain da pasta do banco a versão do tema em que está.
//
// A política de segurança vai no começo do HTML: nada se carrega de fora dele (nem arquivo, nem
// rede), e só os scripts do modelo rodam (pelo resumo SHA-256 de cada um). O agente do perfil
// restrito só lê a pasta do banco: um <iframe> ou um <img> apontando para um arquivo de fora, ou um
// script dele que navegasse até um (location = "file:///..."), poria esse arquivo no PDF.

#define AG_PDF_HTML_MAX   MB(16)     // o material.html, com as imagens em data:
#define AG_PDF_FILE_MAX   MB(64)     // o PDF lido para conferir
#define AG_PDF_WAIT_US    120000000u // o navegador tem 2 min
#define AG_PDF_OUTPUT_MAX KB(64)     // o que ele escreve, para a mensagem de erro

// As fontes do modelo (em API/modelos/material/fontes/, copiadas de assets/fonts pelo build.sh): a
// família que os css/ do modelo usam, o peso e a inclinação.
static const struct {
    const char *file;
    const char *family;
    u32 weight;
    bool italic;
} AG_PDF_FONTS[] = {
    {"Literata-Regular.ttf", "Literata", 400, false},
    {"Literata-Italic.ttf", "Literata", 400, true},
    {"Literata-SemiBold.ttf", "Literata", 600, false},
    {"Literata-SemiBoldItalic.ttf", "Literata", 600, true},
    {"Literata36pt-SemiBold.ttf", "Literata Titulo", 600, false},
    {"Inter-Regular.ttf", "Inter", 400, false},
    {"Inter-Italic.ttf", "Inter", 400, true},
    {"Inter-Medium.ttf", "Inter", 500, false},
    {"Inter-SemiBold.ttf", "Inter", 600, false},
    {"Inter-SemiBoldItalic.ttf", "Inter", 600, true},
    {"JetBrainsMono-Regular.ttf", "JetBrains Mono", 400, false},
    {"ConcurseiroIcones-Solid.ttf", "Icones", 900, false},
    {"ConcurseiroIcones-Regular.ttf", "Icones Contorno", 400, false},
};

// O que pode ser carregado: só o que está dentro do HTML (estilos e as fontes e imagens em data:);
// os scripts, só os do modelo (o resumo de cada um vem depois).
#define AG_PDF_CSP \
    "default-src 'none'; style-src 'unsafe-inline'; font-src data:; img-src data:; script-src"

static void ag_pdf_base64(Ag_Buf *b, Str8 data)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    u8 *out = PUSH_ARRAY_NO_ZERO(b->arena, u8, (data.len + 2u) / 3u * 4u + 1u);
    u64 n = 0;
    for (u64 i = 0; i < data.len; i += 3) {
        u32 chunk = (u32) data.data[i] << 16u;
        chunk |= i + 1 < data.len ? (u32) data.data[i + 1] << 8u : 0u;
        chunk |= i + 2 < data.len ? (u32) data.data[i + 2] : 0u;
        out[n++] = (u8) digits[(chunk >> 18u) & 63u];
        out[n++] = (u8) digits[(chunk >> 12u) & 63u];
        out[n++] = i + 1 < data.len ? (u8) digits[(chunk >> 6u) & 63u] : (u8) '=';
        out[n++] = i + 2 < data.len ? (u8) digits[chunk & 63u] : (u8) '=';
    }
    ag_buf_str(b, str8(out, n));
}

// `text` sem diferença de caixa ASCII começa em `at` com `prefix`?
static bool ag_pdf_at(Str8 text, u64 at, const char *prefix)
{
    u64 len = strlen(prefix);
    if (at + len > text.len) {
        return false;
    }
    for (u64 i = 0; i < len; i++) {
        u8 c = text.data[at + i];
        c = c >= 'A' && c <= 'Z' ? (u8) (c + 32u) : c;
        if (c != (u8) prefix[i]) {
            return false;
        }
    }
    return true;
}

static u64 ag_pdf_find(Str8 text, u64 from, const char *needle)
{
    for (u64 i = from; i < text.len; i++) {
        if (ag_pdf_at(text, i, needle)) {
            return i;
        }
    }
    return text.len;
}

// O título do material (o <title>), sem espaços sobrando e com os espaços juntos; vazio sem ele.
static Str8 ag_pdf_title(Arena *arena, Str8 html)
{
    u64 open = ag_pdf_find(html, 0, "<title");
    u64 start = open < html.len ? ag_pdf_find(html, open, ">") : html.len;
    u64 end = start < html.len ? ag_pdf_find(html, start, "</title") : html.len;
    if (end >= html.len) {
        return (Str8) {};
    }
    Str8 raw = str8_trim(str8_substr(html, start + 1u, end));
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, raw.len + 1u);
    u64 n = 0;
    for (u64 i = 0; i < raw.len; i++) {
        u8 c = raw.data[i];
        bool space = c == ' ' || c == '\t' || c == '\n' || c == '\r';
        if (space && n > 0 && out[n - 1] == ' ') {
            continue;
        }
        out[n++] = space ? (u8) ' ' : c;
    }
    return str8_utf8_repair(arena, str8(out, n));
}

// `text` como texto de CSS entre aspas: a barra, as aspas e os sinais de < e > escapados (nada no
// título fecha o <style>), até 90 caracteres (com "…").
static void ag_pdf_css_string(Ag_Buf *b, Str8 text)
{
    ag_buf_cstr(b, "\"");
    u64 chars = 0;
    for (u64 i = 0; i < text.len;) {
        UTF8Decode d = utf8_decode(text.data + i, text.len - i);
        if (++chars > 90) {
            ag_buf_cstr(b, "…");
            break;
        }
        u8 c = text.data[i];
        if (c == '\\' || c == '"') {
            ag_buf_str(b, str8_fmt(b->arena, "\\%c", c));
        } else if (c == '<' || c == '>') {
            ag_buf_str(b, str8_fmt(b->arena, "\\%x ", c));
        } else {
            ag_buf_str(b, str8(text.data + i, d.size));
        }
        i += d.size;
    }
    ag_buf_cstr(b, "\"");
}

// O endereço file:// de `path` (os bytes fora do ASCII seguro em %XX; no Windows, as barras
// trocadas e a letra da unidade depois de "file:///").
static Str8 ag_pdf_file_url(Arena *arena, Str8 path)
{
    Ag_Buf b = {.arena = arena};
    ag_buf_cstr(&b, path.len > 0 && path.data[0] == '/' ? "file://" : "file:///");
    for (u64 i = 0; i < path.len; i++) {
        u8 c = path.data[i];
        bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '.' || c == '_' || c == '~' || c == '/' || c == ':';
        if (c == '\\') {
            ag_buf_cstr(&b, "/");
        } else if (safe) {
            ag_buf_str(&b, str8(&path.data[i], 1));
        } else {
            ag_buf_str(&b, str8_fmt(arena, "%%%02X", c));
        }
    }
    return ag_buf_done(&b);
}

static int ag_pdf_name_order(const void *a, const void *b)
{
    Str8 x = *(const Str8 *) a;
    Str8 y = *(const Str8 *) b;
    int c = memcmp(x.data, y.data, (size_t) MIN(x.len, y.len));
    return c != 0 ? c : (x.len < y.len ? -1 : (x.len > y.len ? 1 : 0));
}

// Os temas do material, com as cores dos temas do app (API/modelos/material/temas/<nome>.css): o
// claro no PDF do link (<chave>.pdf), o escuro ao lado (<chave>.escuro.pdf).
static const struct {
    const char *name;   // o valor de --tema e o arquivo temas/<name>.css
    const char *suffix; // o fim do nome do PDF: <chave><suffix>
} AG_PDF_THEMES[] = {
    {"claro", ".pdf"},
    {"escuro", ".escuro.pdf"},
};

// Os arquivos de uma pasta, em ordem de nome: o nome e o conteúdo de cada um.
typedef struct Ag_PdfFiles {
    Str8 *names;
    Str8 *data;
    u64 count;
} Ag_PdfFiles;

// Os arquivos de `dir` que terminam em `extension`, lidos inteiros, em ordem de nome (os módulos do
// modelo: 01-base.css, 02-capa.css...). Uma pasta que não existe não tem nenhum. false com o motivo
// se um arquivo não deu para ler.
static bool ag_pdf_read_all(Arena *arena, Str8 dir, Str8 extension, Ag_PdfFiles *out, Str8 *error)
{
    *out = (Ag_PdfFiles) {};
    FileInfo info = {};
    if (!file_info(arena, dir, &info, error)) {
        return false;
    }
    if (info.kind != FILE_KIND_DIRECTORY) {
        return true;
    }
    Str8List names = {};
    if (!file_list_dir(arena, dir, &names, error)) {
        return false;
    }
    out->names = PUSH_ARRAY(arena, Str8, names.count + 1u);
    out->data = PUSH_ARRAY(arena, Str8, names.count + 1u);
    for (Str8Node *node = names.first; node != nullptr; node = node->next) {
        if (node->string.len > extension.len && node->string.data[0] != '.' &&
            str8_ends_with(node->string, extension)) {
            out->names[out->count++] = node->string;
        }
    }
    qsort(out->names, out->count, sizeof(*out->names), ag_pdf_name_order);
    for (u64 i = 0; i < out->count; i++) {
        Str8 path = str8_fmt(arena, "%.*s/%.*s", (int) dir.len, dir.data, (int) out->names[i].len,
                             out->names[i].data);
        if (!file_read_all(arena, path, MB(4), &out->data[i], error)) {
            return false;
        }
        if (!utf8_is_valid(out->data[i])) {
            *error = str8_fmt(arena, "%.*s não está em UTF-8", (int) path.len, path.data);
            return false;
        }
    }
    return true;
}

// O conteúdo do arquivo `name` de `files`, ou vazio se não há.
static bool ag_pdf_named(const Ag_PdfFiles *files, Str8 name, Str8 *data)
{
    for (u64 i = 0; i < files->count; i++) {
        if (str8_equal(files->names[i], name)) {
            *data = files->data[i];
            return true;
        }
    }
    return false;
}

// Os estilos de uma versão, em ordem: o tema, os css/ do modelo e os .css da pasta do material. Um
// .css do material com o nome de um módulo (04-tabelas.css) ou do tema da versão (escuro.css) entra
// no lugar dele; o com o nome do outro tema fica fora; os outros vêm depois dos do modelo.
static void ag_pdf_styles(Arena *arena, u32 theme, Str8 theme_css, const Ag_PdfFiles *modules,
                          const Ag_PdfFiles *own, Str8List *out)
{
    Str8 replaced = {};
    Str8 theme_file = str8_fmt(arena, "%s.css", AG_PDF_THEMES[theme].name);
    str8_list_push(arena, out, ag_pdf_named(own, theme_file, &replaced) ? replaced : theme_css);
    for (u64 i = 0; i < modules->count; i++) {
        str8_list_push(arena, out,
                       ag_pdf_named(own, modules->names[i], &replaced) ? replaced
                                                                       : modules->data[i]);
    }
    for (u64 i = 0; i < own->count; i++) {
        bool is_theme = false;
        for (u32 t = 0; t < ARRAY_COUNT(AG_PDF_THEMES); t++) {
            is_theme |= str8_equal(own->names[i], str8_fmt(arena, "%s.css", AG_PDF_THEMES[t].name));
        }
        if (!is_theme && !ag_pdf_named(modules, own->names[i], &replaced)) {
            str8_list_push(arena, out, own->data[i]);
        }
    }
}

// As fontes do modelo em @font-face (em data:) e a marca do app em --logo, as mesmas nas duas
// versões. `missing` recebe as fontes que faltam (o material sai com as do sistema).
static Str8 ag_pdf_fonts(Arena *arena, Str8 model, Str8List *missing)
{
    Ag_Buf b = {.arena = arena};
    for (u32 i = 0; i < ARRAY_COUNT(AG_PDF_FONTS); i++) {
        Str8 path = str8_fmt(arena, "%.*s/fontes/%s", (int) model.len, (const char *) model.data,
                             AG_PDF_FONTS[i].file);
        Str8 data = {};
        Str8 ignored = {};
        if (!file_read_all(arena, path, MB(4), &data, &ignored)) {
            str8_list_push(arena, missing, str8_cstr(AG_PDF_FONTS[i].file));
            continue;
        }
        ag_buf_str(&b, str8_fmt(arena,
                                "@font-face{font-family:\"%s\";font-weight:%u;font-style:%s;"
                                "src:url(data:font/ttf;base64,",
                                AG_PDF_FONTS[i].family, AG_PDF_FONTS[i].weight,
                                AG_PDF_FONTS[i].italic ? "italic" : "normal"));
        ag_pdf_base64(&b, data);
        ag_buf_cstr(&b, ") format(\"truetype\");}\n");
    }
    Str8 logo = {};
    Str8 ignored = {};
    if (file_read_all(
            arena, str8_fmt(arena, "%.*s/mentoria.png", (int) model.len, (const char *) model.data),
            MB(1), &logo, &ignored)) {
        ag_buf_cstr(&b, ":root{--logo:url(\"data:image/png;base64,");
        ag_pdf_base64(&b, logo);
        ag_buf_cstr(&b, "\");}\n");
    }
    return ag_buf_done(&b);
}

// O HTML que o navegador imprime: o doctype, o <html> com o tema (data-tema, para um estilo do
// agente valer só num tema), a política de segurança (com o resumo de cada script do modelo), o
// desenho (as fontes e a marca, os estilos e o título no cabeçalho das páginas), os scripts do
// modelo e o material sem o doctype dele.
static Str8 ag_pdf_document(Arena *arena, u32 theme, Str8 fonts, Str8 html, const Str8List *styles,
                            const Ag_PdfFiles *scripts)
{
    Ag_Buf b = {.arena = arena};
    ag_buf_str(
        &b, str8_fmt(arena, "<!DOCTYPE html><html data-tema=\"%s\">", AG_PDF_THEMES[theme].name));
    ag_buf_cstr(&b, "<meta charset=\"utf-8\"><meta "
                    "http-equiv=\"Content-Security-Policy\" content=\"" AG_PDF_CSP);
    if (scripts->count == 0) {
        ag_buf_cstr(&b, " 'none'");
    }
    for (u64 i = 0; i < scripts->count; i++) {
        u8 digest[SHA256_DIGEST_BYTES];
        sha256_digest(scripts->data[i], digest);
        ag_buf_cstr(&b, " 'sha256-");
        ag_pdf_base64(&b, str8(digest, sizeof(digest)));
        ag_buf_cstr(&b, "'");
    }
    ag_buf_cstr(&b, "\"><style>");
    ag_buf_str(&b, fonts);
    for (Str8Node *node = styles->first; node != nullptr; node = node->next) {
        ag_buf_str(&b, node->string);
        ag_buf_cstr(&b, "\n");
    }
    Str8 title = ag_pdf_title(arena, html);
    if (title.len > 0) {
        ag_buf_cstr(&b, "\n@page{@top-right{content:");
        ag_pdf_css_string(&b, title);
        ag_buf_cstr(&b, ";font:400 8pt \"Inter\",sans-serif;color:var(--fraco);"
                        "vertical-align:bottom;padding-bottom:3mm;}}\n");
    }
    ag_buf_cstr(&b, "</style>\n");
    for (u64 i = 0; i < scripts->count; i++) {
        ag_buf_cstr(&b, "<script>");
        ag_buf_str(&b, scripts->data[i]);
        ag_buf_cstr(&b, "</script>\n");
    }
    // O doctype do material sai (o nosso vem antes de tudo: sem ele no começo, a página cairia no
    // modo de compatibilidade); o resto entra como está (os atributos do <html> dele, como o lang,
    // juntam-se aos do nosso).
    u64 at = 0;
    if (ag_pdf_at(html, 0, "\xEF\xBB\xBF")) {
        at = 3;
    }
    while (at < html.len && (html.data[at] == ' ' || html.data[at] == '\t' ||
                             html.data[at] == '\n' || html.data[at] == '\r')) {
        at++;
    }
    if (ag_pdf_at(html, at, "<!doctype")) {
        u64 end = ag_pdf_find(html, at, ">");
        at = end < html.len ? end + 1u : at;
    }
    ag_buf_str(&b, str8_skip(html, at));
    return ag_buf_done(&b);
}

// O navegador: o de MENTORIA_NAVEGADOR, ou o primeiro Chromium achado (no Windows, nas pastas de
// programas; nos outros, no PATH). Vazio se nenhum.
static Str8 ag_pdf_browser(Arena *arena)
{
    const char *env = getenv("MENTORIA_NAVEGADOR");
    if (env != nullptr && env[0] != '\0') {
        return str8_cstr(env);
    }
#ifdef _WIN32
    static const char *const roots[] = {"ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA"};
    static const char *const inside[] = {
        "\\Microsoft\\Edge\\Application\\msedge.exe",
        "\\Google\\Chrome\\Application\\chrome.exe",
        "\\BraveSoftware\\Brave-Browser\\Application\\brave.exe",
        "\\Chromium\\Application\\chrome.exe",
    };
    for (u32 r = 0; r < ARRAY_COUNT(roots); r++) {
        const char *root = getenv(roots[r]);
        for (u32 i = 0; root != nullptr && root[0] != '\0' && i < ARRAY_COUNT(inside); i++) {
            Str8 path = str8_fmt(arena, "%s%s", root, inside[i]);
            if (ag_ai_is_file(arena, path)) {
                return path;
            }
        }
    }
    return (Str8) {};
#else
    static const char *const names[] = {
        "chromium",       "chromium-browser",      "google-chrome", "google-chrome-stable",
        "microsoft-edge", "microsoft-edge-stable", "brave",         "brave-browser",
        "vivaldi",        "vivaldi-stable",
    };
    const char *env_path = getenv("PATH");
    Str8 path_list = str8_cstr(env_path != nullptr ? env_path : "");
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        for (u64 start = 0; start < path_list.len;) {
            u64 end = start;
            while (end < path_list.len && path_list.data[end] != ':') {
                end++;
            }
            Str8 dir = str8_substr(path_list, start, end);
            if (dir.len > 0) {
                Str8 candidate =
                    str8_fmt(arena, "%.*s/%s", (int) dir.len, (const char *) dir.data, names[i]);
                if (ag_ai_is_file(arena, candidate)) {
                    return candidate;
                }
            }
            start = end + 1u;
        }
    }
    return (Str8) {};
#endif
}

// As páginas do PDF: os objetos /Type /Page (não /Pages).
static u32 ag_pdf_pages(Str8 pdf)
{
    u32 pages = 0;
    Str8 marker = S8("/Type /Page");
    for (u64 at = str8_find(pdf, marker, 0); at < pdf.len; at = str8_find(pdf, marker, at + 1u)) {
        u64 next = at + marker.len;
        pages += next >= pdf.len || pdf.data[next] != 's' ? 1u : 0u;
    }
    return pages;
}

// O Chromium repete o texto de um título nos marcadores do PDF quando o empurra para a página
// seguinte (o break-after: avoid, que não deixa um título sozinho no pé da página): "As tabelasAs
// tabelas", ou só o texto depois do número, "1.3 RecupereRecupere". Num marcador (o /Title de um
// dicionário com /Parent), a parte repetida (a partir do começo ou de um espaço, com 3 letras ou
// mais) fica uma vez só, completada com espaços até o tamanho de antes, então a tabela xref do PDF
// continua certa. Muda `pdf` no lugar e devolve quantos consertou.
static u32 ag_pdf_fix_outline(u8 *pdf, u64 len)
{
    Str8 text = str8(pdf, len);
    Str8 key = S8("/Title");
    u32 fixed = 0;
    for (u64 at = str8_find(text, key, 0); at < len; at = str8_find(text, key, at + 1u)) {
        u64 i = at + key.len;
        while (i < len && (pdf[i] == ' ' || pdf[i] == '\n' || pdf[i] == '\r')) {
            i++;
        }
        if (i >= len || (pdf[i] != '(' && pdf[i] != '<')) {
            continue;
        }
        bool hex = pdf[i] == '<';
        u64 start = i + 1u;
        u64 end = start;
        u32 depth = 1;
        for (; end < len; end++) {
            u8 c = pdf[end];
            if (hex ? c == '>' : (c == ')' && --depth == 0)) {
                break;
            }
            if (!hex && c == '\\') {
                end++; // o caractere escapado não abre nem fecha
            } else if (!hex && c == '(') {
                depth++;
            }
        }
        if (end >= len ||
            str8_find(text, S8("/Parent"), end) >= str8_find(text, S8("endobj"), end)) {
            continue; // não é um marcador (é, por exemplo, o título do documento)
        }
        // O texto: os bytes da string, ou os grupos de 4 dígitos (UTF-16, depois do FEFF).
        u8 *body = pdf + start;
        u64 n = end - start;
        u64 unit = 1;
        if (hex) {
            bool utf16 = n >= 4 && memcmp(body, "FEFF", 4) == 0;
            body += utf16 ? 4u : 0u;
            n -= utf16 ? 4u : 0u;
            unit = utf16 ? 4u : 2u;
        }
        const char *space = unit == 4 ? "0020" : (unit == 2 ? "20" : " ");
        for (u64 from = 0; from + 6u * unit <= n; from += unit) {
            u64 rest = n - from;
            u64 half = rest / 2u;
            bool boundary = from == 0 || memcmp(body + from - unit, space, unit) == 0;
            if (!boundary || rest % (2u * unit) != 0 ||
                memcmp(body + from, body + from + half, half) != 0) {
                continue;
            }
            u64 slashes = 0;
            while (!hex && slashes < half && body[from + half - 1u - slashes] == '\\') {
                slashes++;
            }
            if (slashes % 2u != 0) {
                continue; // a metade terminaria no meio de um escape
            }
            for (u64 k = from + half; k < n; k += unit) {
                memcpy(body + k, space, unit);
            }
            fixed++;
            break;
        }
    }
    return fixed;
}

// Roda o navegador até o fim (no máximo AG_PDF_WAIT_US). false com o motivo e o que ele escreveu.
static bool ag_pdf_print(Arena *arena, Str8 browser, Str8 profile, Str8 html_path, Str8 pdf_path,
                         Str8 *error)
{
    Str8 argv[20];
    u32 argc = 0;
    argv[argc++] = browser;
    argv[argc++] = S8("--headless");
    argv[argc++] = S8("--disable-gpu");
    argv[argc++] = S8("--no-first-run");
    argv[argc++] = S8("--no-default-browser-check");
    argv[argc++] = S8("--disable-extensions");
    argv[argc++] = S8("--disable-sync");
    // Nada de rede: o navegador não baixa componentes nem listas enquanto imprime um arquivo local.
    argv[argc++] = S8("--disable-background-networking");
    argv[argc++] = S8("--disable-component-update");
    argv[argc++] = str8_fmt(arena, "--user-data-dir=%.*s", (int) profile.len, profile.data);
    argv[argc++] = S8("--no-pdf-header-footer"); // os dois nomes: o novo e o das versões antigas
    argv[argc++] = S8("--print-to-pdf-no-header");
    // Os marcadores do PDF (a navegação do leitor) com os títulos: numa apostila de centenas de
    // páginas, os capítulos e as seções a um clique (o js/material.js tira os títulos dos blocos).
    argv[argc++] = S8("--generate-pdf-document-outline");
    argv[argc++] = str8_fmt(arena, "--print-to-pdf=%.*s", (int) pdf_path.len, pdf_path.data);
    argv[argc++] = ag_pdf_file_url(arena, html_path);
    Str8 start_error = {};
    Process *process =
        process_start(arena, &(ProcessOptions) {.argv = argv, .argc = argc}, &start_error);
    if (process == nullptr) {
        *error = str8_fmt(arena, "o navegador %.*s não abriu: %.*s", (int) browser.len,
                          browser.data, (int) start_error.len, start_error.data);
        return false;
    }
    u8 *buffer = PUSH_ARRAY_NO_ZERO(arena, u8, AG_PDF_OUTPUT_MAX);
    u64 used = 0;
    u64 deadline = process_clock_us() + AG_PDF_WAIT_US;
    bool late = false;
    for (;;) {
        u64 now = process_clock_us();
        if (now >= deadline) {
            late = true;
            (void) process_kill_tree(process_pid(process));
            break;
        }
        u8 scrap[4096];
        bool room = used < AG_PDF_OUTPUT_MAX;
        i32 wait = (i32) MIN((deadline - now) / 1000u + 1u, 1000u);
        i64 got = process_read_timeout(process, room ? buffer + used : scrap,
                                       room ? AG_PDF_OUTPUT_MAX - used : sizeof(scrap), wait);
        if (got == PROCESS_READ_TIMEOUT) {
            continue;
        }
        if (got <= 0) {
            break;
        }
        used += room ? (u64) got : 0u;
    }
    i32 code = -1;
    (void) process_wait(process, &code);
    process_close(process);
    if (late) {
        *error = S8("o navegador não terminou o PDF em 2 min");
        return false;
    }
    if (code != 0) {
        Str8 said = str8_trim(str8_utf8_repair(arena, str8(buffer, used)));
        *error = str8_fmt(arena, "o navegador saiu com o código %d: %.*s", code,
                          (int) MIN(said.len, 600u), said.data);
        return false;
    }
    return true;
}

// A chave de um material: a-z, 0-9 e hífen, sem hífen nas pontas nem dois seguidos, até 64 (a
// regra da importação, brain/API/conteudo/README.md).
static bool ag_pdf_key_valid(Str8 key)
{
    if (key.len == 0 || key.len > 64 || key.data[0] == '-' || key.data[key.len - 1] == '-') {
        return false;
    }
    for (u64 i = 0; i < key.len; i++) {
        u8 c = key.data[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!ok || (c == '-' && key.data[i + 1] == '-')) {
            return false;
        }
    }
    return true;
}

// Uma versão impressa e conferida, esperando para trocar a anterior.
typedef struct Ag_PdfPrinted {
    Str8 temp;  // o PDF na pasta de trabalho
    Str8 final; // o lugar dele em brain/materiais
    u32 pages;
    u64 bytes;
} Ag_PdfPrinted;

static int ag_op_material_pdf(Ag_Ctx *ctx)
{
    Arena *arena = ctx->arena;
    Str8 key = ctx->args.positional[0];
    if (!ag_pdf_key_valid(key)) {
        return ag_emit_error(ctx, AG_USO,
                             str8_fmt(arena,
                                      "material pdf: \"%.*s\" não é uma chave de material (a-z, "
                                      "0-9 e hífen, até 64)",
                                      (int) MIN(key.len, 80u), key.data),
                             (Str8) {});
    }
    // As versões: as duas, ou a de --tema (a outra, de antes, sai: ficaria velha).
    bool wanted[ARRAY_COUNT(AG_PDF_THEMES)] = {};
    for (u32 t = 0; t < ARRAY_COUNT(AG_PDF_THEMES); t++) {
        wanted[t] = !ag_has(ctx, "tema") ||
                    str8_equal(ag_arg(ctx, "tema"), str8_cstr(AG_PDF_THEMES[t].name));
    }
    Str8 warning = {};
    Str8 brain = ag_ai_brain(ctx, &warning);
    if (brain.len == 0) {
        return ag_emit_error(ctx, AG_USO,
                             str8_fmt(arena, "material pdf: %.*s", (int) warning.len, warning.data),
                             (Str8) {});
    }
    Str8 folder = str8_fmt(arena, "%.*s/materiais", (int) brain.len, brain.data);
    Str8 source = str8_fmt(arena, "%.*s/%.*s/material.html", (int) folder.len, folder.data,
                           (int) key.len, key.data);
    Str8 html = {};
    Str8 error = {};
    if (!file_read_all(arena, source, AG_PDF_HTML_MAX, &html, &error)) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            str8_fmt(arena,
                     "material pdf: não deu para ler %.*s (%.*s). Escreva o material ali, a partir "
                     "do modelo em API/modelos/material/ (o README de lá diz como)",
                     (int) source.len, source.data, (int) error.len, error.data),
            (Str8) {});
    }
    if (!utf8_is_valid(html)) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             S8("material pdf: o material.html não está em UTF-8"), (Str8) {});
    }
    Str8 model = str8_fmt(arena, "%.*s/API/modelos/material", (int) brain.len, brain.data);
    Ag_PdfFiles modules = {};
    Ag_PdfFiles scripts = {};
    Ag_PdfFiles themes = {};
    if (!ag_pdf_read_all(arena, str8_fmt(arena, "%.*s/css", (int) model.len, model.data),
                         S8(".css"), &modules, &error) ||
        !ag_pdf_read_all(arena, str8_fmt(arena, "%.*s/js", (int) model.len, model.data), S8(".js"),
                         &scripts, &error) ||
        !ag_pdf_read_all(arena, str8_fmt(arena, "%.*s/temas", (int) model.len, model.data),
                         S8(".css"), &themes, &error)) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            str8_fmt(arena, "material pdf: o modelo do brain: %.*s", (int) error.len, error.data),
            (Str8) {});
    }
    Str8 theme_css[ARRAY_COUNT(AG_PDF_THEMES)] = {};
    bool complete = modules.count > 0;
    for (u32 t = 0; t < ARRAY_COUNT(AG_PDF_THEMES); t++) {
        complete &=
            ag_pdf_named(&themes, str8_fmt(arena, "%s.css", AG_PDF_THEMES[t].name), &theme_css[t]);
    }
    if (!complete) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            str8_fmt(arena,
                     "material pdf: o modelo do brain não foi achado inteiro "
                     "(%.*s: css/ e temas/): rode `mentoria-agente brain preparar`",
                     (int) model.len, model.data),
            (Str8) {});
    }
    // Os estilos do material: os .css da pasta dele (um com o nome de um módulo o substitui).
    Ag_PdfFiles own = {};
    if (!ag_pdf_read_all(
            arena,
            str8_fmt(arena, "%.*s/%.*s", (int) folder.len, folder.data, (int) key.len, key.data),
            S8(".css"), &own, &error)) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             str8_fmt(arena, "material pdf: %.*s", (int) error.len, error.data),
                             (Str8) {});
    }
    Str8 browser = ag_pdf_browser(arena);
    if (browser.len == 0) {
        return ag_emit_error(
            ctx, AG_NAO_ENCONTRADO,
            S8("material pdf: nenhum navegador Chromium (Chrome, Chromium, Edge, Brave) foi achado "
               "para imprimir o PDF: peça ao dono para instalar um, ou diga o caminho dele em "
               "MENTORIA_NAVEGADOR"),
            (Str8) {});
    }
    Str8List missing = {};
    Str8 fonts = ag_pdf_fonts(arena, model, &missing);
    // O trabalho fica numa pasta escondida do brain (a sincronização pula as que começam com "."):
    // o HTML impresso, os PDFs até serem conferidos e o perfil do navegador (separado do do dono,
    // que pode estar aberto).
    Str8 work = str8_fmt(arena, "%.*s/.impressao", (int) folder.len, folder.data);
    Str8 profile = str8_fmt(arena, "%.*s/perfil", (int) work.len, work.data);
    if (!file_make_dirs(arena, profile, &error)) {
        return ag_emit_error(ctx, AG_BANCO,
                             str8_fmt(arena, "material pdf: %.*s", (int) error.len, error.data),
                             (Str8) {});
    }
    // Cada versão: o HTML, o navegador e o PDF conferido. Só depois de todas darem certo os PDFs
    // trocam os de antes (uma falha deixa os anteriores como estavam).
    Ag_PdfPrinted printed[ARRAY_COUNT(AG_PDF_THEMES)] = {};
    Str8 ignored = {};
    for (u32 t = 0; t < ARRAY_COUNT(AG_PDF_THEMES); t++) {
        printed[t].final = str8_fmt(arena, "%.*s/%.*s%s", (int) folder.len, folder.data,
                                    (int) key.len, key.data, AG_PDF_THEMES[t].suffix);
        if (!wanted[t]) {
            continue;
        }
        Str8List styles = {};
        ag_pdf_styles(arena, t, theme_css[t], &modules, &own, &styles);
        Str8 document = ag_pdf_document(arena, t, fonts, html, &styles, &scripts);
        Str8 html_path = str8_fmt(arena, "%.*s/%.*s.%s.html", (int) work.len, work.data,
                                  (int) key.len, key.data, AG_PDF_THEMES[t].name);
        printed[t].temp = str8_fmt(arena, "%.*s/%.*s.%s.pdf", (int) work.len, work.data,
                                   (int) key.len, key.data, AG_PDF_THEMES[t].name);
        bool ok = file_write_atomic(arena, html_path, document, &error) &&
                  file_delete(arena, printed[t].temp, &error) &&
                  ag_pdf_print(arena, browser, profile, html_path, printed[t].temp, &error);
        (void) file_delete(arena, html_path, &ignored);
        Str8 pdf = {};
        if (ok) {
            Str8 read_error = {};
            if (!file_read_all(arena, printed[t].temp, AG_PDF_FILE_MAX, &pdf, &read_error) ||
                !str8_starts_with(pdf, S8("%PDF-")) || ag_pdf_pages(pdf) == 0) {
                ok = false;
                error = read_error.len > 0 ? str8_fmt(arena, "o navegador não gravou o PDF (%.*s)",
                                                      (int) read_error.len, read_error.data)
                                           : S8("o navegador gravou um arquivo que não é um PDF");
            }
        }
        if (!ok) {
            for (u32 u = 0; u <= t; u++) {
                if (printed[u].temp.len > 0) {
                    (void) file_delete(arena, printed[u].temp, &ignored);
                }
            }
            return ag_emit_error(ctx, AG_BANCO,
                                 str8_fmt(arena, "material pdf (a versão %s): %.*s",
                                          AG_PDF_THEMES[t].name, (int) error.len, error.data),
                                 (Str8) {});
        }
        u8 *copy = PUSH_ARRAY_NO_ZERO(arena, u8, pdf.len);
        memcpy(copy, pdf.data, pdf.len);
        if (ag_pdf_fix_outline(copy, pdf.len) > 0 &&
            !file_write_atomic(arena, printed[t].temp, str8(copy, pdf.len), &error)) {
            for (u32 u = 0; u <= t; u++) {
                (void) file_delete(arena, printed[u].temp, &ignored);
            }
            return ag_emit_error(ctx, AG_BANCO,
                                 str8_fmt(arena, "material pdf: %.*s", (int) error.len, error.data),
                                 (Str8) {});
        }
        printed[t].pages = ag_pdf_pages(pdf);
        printed[t].bytes = pdf.len;
    }
    for (u32 t = 0; t < ARRAY_COUNT(AG_PDF_THEMES); t++) {
        bool ok = wanted[t] ? file_rename(arena, printed[t].temp, printed[t].final, &error)
                            : file_delete(arena, printed[t].final, &error);
        if (!ok) {
            return ag_emit_error(ctx, AG_BANCO,
                                 str8_fmt(arena, "material pdf: %.*s", (int) error.len, error.data),
                                 (Str8) {});
        }
    }
    Ag_Buf b = {.arena = arena};
    ag_buf_cstr(&b, "{\"link\":");
    ag_buf_json_string(&b, str8_fmt(arena, "materiais/%.*s.pdf", (int) key.len, key.data));
    ag_buf_cstr(&b, ",\"versoes\":[");
    bool first = true;
    for (u32 t = 0; t < ARRAY_COUNT(AG_PDF_THEMES); t++) {
        if (!wanted[t]) {
            continue;
        }
        ag_buf_cstr(&b, first ? "{\"tema\":" : ",{\"tema\":");
        first = false;
        ag_buf_json_string(&b, str8_cstr(AG_PDF_THEMES[t].name));
        ag_buf_cstr(&b, ",\"pdf\":");
        ag_buf_json_string(&b, printed[t].final);
        ag_buf_cstr(&b, ",\"paginas\":");
        ag_buf_i64(&b, printed[t].pages);
        ag_buf_cstr(&b, ",\"bytes\":");
        ag_buf_i64(&b, (i64) printed[t].bytes);
        ag_buf_cstr(&b, "}");
    }
    ag_buf_cstr(&b, "],\"navegador\":");
    ag_buf_json_string(&b, browser);
    ag_buf_cstr(&b, ",\"aviso\":");
    if (missing.count > 0) {
        Str8 names = str8_list_join(arena, &missing, S8(", "));
        ag_buf_json_string(&b, str8_fmt(arena,
                                        "faltam fontes do modelo (o PDF saiu com as do sistema): "
                                        "%.*s",
                                        (int) names.len, names.data));
    } else if (warning.len > 0) {
        ag_buf_json_string(&b, warning);
    } else {
        ag_buf_cstr(&b, "null");
    }
    ag_buf_cstr(&b, "}");
    return ag_emit_write(ctx, ag_buf_done(&b));
}
