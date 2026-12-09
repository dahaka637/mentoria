// atualizacao.c — a parte da atualização automática que não depende da janela nem da rede (ver
// atualizacao.h): as versões, os nomes do release, os resumos e a assinatura aqui; o pacote em
// atualizacao_pacote.c; a instalação do Windows em atualizacao_instalacao.c.

#include "atualizacao/atualizacao.h"
#include "png/png.h" // o deflate e o CRC-32 do gzip e do zip

// ---- Versões ----------------------------------------------------------------------------------

bool atu_versao_ler(Str8 text, Atu_Versao *out)
{
    ASSERT(out != nullptr);
    u64 at = 0;
    Atu_Versao v = {0};
    for (u32 k = 0; k < 3; k++) {
        if (k > 0) {
            if (at >= text.len || text.data[at] != '.') {
                return false;
            }
            at++;
        }
        u64 start = at;
        u32 value = 0;
        while (at < text.len && at - start < 9 && text.data[at] >= '0' && text.data[at] <= '9') {
            value = value * 10u + (u32) (text.data[at] - '0');
            at++;
        }
        if (at == start) {
            return false;
        }
        v.parte[k] = value;
    }
    if (at != text.len) {
        return false;
    }
    *out = v;
    return true;
}

i32 atu_versao_comparar(Atu_Versao a, Atu_Versao b)
{
    for (u32 k = 0; k < 3; k++) {
        if (a.parte[k] != b.parte[k]) {
            return a.parte[k] < b.parte[k] ? -1 : 1;
        }
    }
    return 0;
}

Str8 atu_versao_texto(Arena *arena, Atu_Versao v)
{
    return str8_fmt(arena, "%u.%u.%u", v.parte[0], v.parte[1], v.parte[2]);
}

static u64 atu_skip_space(Str8 text, u64 at)
{
    while (at < text.len && (text.data[at] == ' ' || text.data[at] == '\n' ||
                             text.data[at] == '\r' || text.data[at] == '\t')) {
        at++;
    }
    return at;
}

bool atu_release_versao(Str8 json, Atu_Versao *out)
{
    ASSERT(out != nullptr);
    // A chave entre aspas só aparece como chave (dentro de um texto as aspas vêm escapadas), e no
    // release só ele tem esse nome.
    Str8 key = S8("\"tag_name\"");
    u64 at = str8_find(json, key, 0);
    if (at >= json.len) {
        return false;
    }
    at = atu_skip_space(json, at + key.len);
    if (at >= json.len || json.data[at] != ':') {
        return false;
    }
    at = atu_skip_space(json, at + 1);
    if (at + 2 > json.len || json.data[at] != '"' || json.data[at + 1] != 'v') {
        return false;
    }
    u64 start = at + 2;
    u64 end = str8_find(json, S8("\""), start);
    return end < json.len && atu_versao_ler(str8_substr(json, start, end), out);
}

// ---- O release --------------------------------------------------------------------------------

Str8 atu_pacote_pasta(Arena *arena, Atu_Versao v, Atu_Sistema sistema)
{
    return str8_fmt(arena, "MentorIA-%u.%u.%u-%s-x86_64", v.parte[0], v.parte[1], v.parte[2],
                    sistema == ATU_LINUX ? "linux" : "windows");
}

Str8 atu_pacote_nome(Arena *arena, Atu_Versao v, Atu_Sistema sistema)
{
    Str8 pasta = atu_pacote_pasta(arena, v, sistema);
    return str8_fmt(arena, "%.*s%s", (int) pasta.len, (const char *) pasta.data,
                    sistema == ATU_LINUX ? ".tar.gz" : ".zip");
}

Str8 atu_release_caminho(Arena *arena, Atu_Versao v, Str8 nome)
{
    return str8_fmt(arena, "/dahaka637/mentoria/releases/download/v%u.%u.%u/%.*s", v.parte[0],
                    v.parte[1], v.parte[2], (int) nome.len, (const char *) nome.data);
}

// ---- Os resumos e a assinatura ----------------------------------------------------------------

static i32 atu_hex_digit(u8 c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// Os `count` bytes de `hex` (2·count dígitos) em `out`.
static bool atu_hex_bytes(Str8 hex, u8 *out, u32 count)
{
    if (hex.len != (u64) count * 2u) {
        return false;
    }
    for (u64 i = 0; i < count; i++) {
        i32 hi = atu_hex_digit(hex.data[2u * i]);
        i32 lo = atu_hex_digit(hex.data[2u * i + 1u]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = (u8) (hi * 16 + lo);
    }
    return true;
}

// A próxima linha de `text` a partir de `*at` (sem o '\n' nem o '\r'); false no fim.
static bool atu_next_line(Str8 text, u64 *at, Str8 *line)
{
    if (*at >= text.len) {
        return false;
    }
    u64 end = *at;
    while (end < text.len && text.data[end] != '\n') {
        end++;
    }
    Str8 l = str8_substr(text, *at, end);
    if (l.len > 0 && l.data[l.len - 1] == '\r') {
        l.len--;
    }
    *line = l;
    *at = end < text.len ? end + 1 : end;
    return true;
}

bool atu_somas_resumo(Str8 somas, Str8 nome, u8 resumo[SHA256_DIGEST_BYTES])
{
    ASSERT(resumo != nullptr);
    if (somas.len > (4u << 20u) || nome.len == 0) {
        return false;
    }
    u64 at = 0;
    Str8 line = {0};
    u32 found = 0;
    while (atu_next_line(somas, &at, &line)) {
        if (line.len == 0) {
            continue;
        }
        // "<64 dígitos>" + "  " (texto) ou " *" (binário) + o nome.
        if (line.len < SHA256_HEX_BYTES + 3 || line.data[SHA256_HEX_BYTES] != ' ' ||
            (line.data[SHA256_HEX_BYTES + 1] != ' ' && line.data[SHA256_HEX_BYTES + 1] != '*')) {
            return false;
        }
        u8 digest[SHA256_DIGEST_BYTES];
        if (!atu_hex_bytes(str8_prefix(line, SHA256_HEX_BYTES), digest, SHA256_DIGEST_BYTES)) {
            return false;
        }
        if (str8_equal(str8_skip(line, SHA256_HEX_BYTES + 2), nome)) {
            memcpy(resumo, digest, SHA256_DIGEST_BYTES);
            found++;
        }
    }
    return found == 1;
}

bool atu_assinatura_confere(Str8 somas, Str8 assinatura, const Atu_Chave *chaves, u32 total)
{
    ASSERT(chaves != nullptr || total == 0);
    if (assinatura.len > KB(64)) {
        return false;
    }
    u64 at = 0;
    Str8 line = {0};
    while (atu_next_line(assinatura, &at, &line)) {
        u64 space = str8_find(line, S8(" "), 0);
        if (space >= line.len) {
            continue;
        }
        Str8 nome = str8_prefix(line, space);
        u8 signature[ED25519_SIGNATURE_BYTES];
        if (!atu_hex_bytes(str8_skip(line, space + 1), signature, ED25519_SIGNATURE_BYTES)) {
            continue;
        }
        for (u32 k = 0; k < total; k++) {
            if (str8_equal(nome, str8_cstr(chaves[k].nome)) &&
                ed25519_verify(signature, somas, chaves[k].publica)) {
                return true;
            }
        }
    }
    return false;
}

const Atu_Chave *atu_chaves(u32 *total)
{
    ASSERT(total != nullptr);
#include "atualizacao/atualizacao_chaves.inc"
    *total = ARRAY_COUNT(ATU_CHAVES) - 1u; // a última é a sentinela
    return ATU_CHAVES;
}

#include "atualizacao/atualizacao_pacote.c"
#include "atualizacao/atualizacao_instalacao.c"
