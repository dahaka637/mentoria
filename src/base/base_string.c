// base_string.c — implementação de strings, UTF-8 e hash (ver base_string.h).

#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>

// Invariante: data == nullptr implica len == 0. Toda aritmética de ponteiro passa por aqui
// para nunca somar deslocamento a um ponteiro nulo.
static Str8 str8_slice_unchecked(Str8 s, u64 begin, u64 end)
{
    if (s.data == nullptr || begin >= end) {
        return (Str8) {s.data == nullptr ? nullptr : s.data + begin, 0};
    }
    return (Str8) {s.data + begin, end - begin};
}

Str8 str8_cstr(const char *cstr)
{
    if (cstr == nullptr) {
        return (Str8) {nullptr, 0};
    }
    return (Str8) {(const u8 *) cstr, (u64) strlen(cstr)};
}

bool str8_equal(Str8 a, Str8 b)
{
    if (a.len != b.len) {
        return false;
    }
    return a.len == 0 || memcmp(a.data, b.data, a.len) == 0;
}

bool str8_starts_with(Str8 s, Str8 prefix)
{
    return prefix.len <= s.len && str8_equal(str8_prefix(s, prefix.len), prefix);
}

bool str8_ends_with(Str8 s, Str8 suffix)
{
    return suffix.len <= s.len && str8_equal(str8_skip(s, s.len - suffix.len), suffix);
}

Str8 str8_substr(Str8 s, u64 begin, u64 end)
{
    end = MIN(end, s.len);
    begin = MIN(begin, end);
    return str8_slice_unchecked(s, begin, end);
}

Str8 str8_prefix(Str8 s, u64 len) { return str8_substr(s, 0, len); }
Str8 str8_skip(Str8 s, u64 count) { return str8_substr(s, count, s.len); }
Str8 str8_chop(Str8 s, u64 count) { return str8_substr(s, 0, s.len - MIN(count, s.len)); }

static bool is_ascii_space(u8 c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

Str8 str8_trim(Str8 s)
{
    u64 begin = 0;
    u64 end = s.len;
    while (begin < end && is_ascii_space(s.data[begin])) {
        begin++;
    }
    while (end > begin && is_ascii_space(s.data[end - 1])) {
        end--;
    }
    return str8_substr(s, begin, end);
}

u64 str8_find(Str8 s, Str8 needle, u64 start)
{
    if (needle.len == 0) {
        return MIN(start, s.len);
    }
    if (needle.len > s.len) {
        return s.len;
    }
    for (u64 i = start; i <= s.len - needle.len; i++) {
        if (s.data[i] == needle.data[0] && memcmp(s.data + i, needle.data, needle.len) == 0) {
            return i;
        }
    }
    return s.len;
}

Str8 str8_copy(Arena *arena, Str8 s)
{
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, s.len + 1);
    if (s.len > 0) {
        memcpy(data, s.data, s.len);
    }
    // O último dos s.len + 1 bytes recém-pedidos: dentro por construção. O analisador não vê o
    // tamanho da memória da arena e acusa quando s.len vem de fora (o readlink da pasta do
    // programa).
    data[s.len] = 0; // NOLINT(clang-analyzer-security.ArrayBound)
    return (Str8) {data, s.len};
}

const char *str8_to_cstr(Arena *arena, Str8 s) { return (const char *) str8_copy(arena, s).data; }

Str8 str8_path_join(Arena *arena, Str8 dir, Str8 name)
{
    if (dir.len == 0) {
        return str8_copy(arena, name);
    }
    u8 separator = '/';
    for (u64 i = dir.len; i > 0; i--) {
        if (dir.data[i - 1] == '/' || dir.data[i - 1] == '\\') {
            separator = dir.data[i - 1];
            break;
        }
    }
    bool ends = dir.data[dir.len - 1] == '/' || dir.data[dir.len - 1] == '\\';
    u64 len = dir.len + (ends ? 0u : 1u) + name.len;
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, len + 1);
    memcpy(data, dir.data, dir.len);
    u64 at = dir.len;
    if (!ends) {
        data[at++] = separator;
    }
    // Só a / vira \: fora do Windows, a \ é um caractere de nome como outro qualquer.
    for (u64 i = 0; i < name.len; i++) {
        data[at++] = name.data[i] == '/' ? separator : name.data[i];
    }
    data[at] = 0;
    return (Str8) {data, at};
}

Str8 str8_fmtv(Arena *arena, const char *fmt, va_list args)
{
    va_list measure;
    va_copy(measure, args);
    int needed = vsnprintf(nullptr, 0, fmt, measure);
    va_end(measure);
    ASSERT(needed >= 0); // formato inválido é bug do chamador

    u64 len = (u64) needed;
    char *buffer = PUSH_ARRAY_NO_ZERO(arena, char, len + 1);
    int written = vsnprintf(buffer, len + 1, fmt, args);
    ASSERT(written == needed);
    return (Str8) {(const u8 *) buffer, len};
}

Str8 str8_fmt(Arena *arena, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Str8 result = str8_fmtv(arena, fmt, args);
    va_end(args);
    return result;
}

bool str8_to_i64(Str8 s, i64 *out)
{
    ASSERT(out != nullptr);
    u64 i = 0;
    bool negative = false;
    if (i < s.len && (s.data[i] == '+' || s.data[i] == '-')) {
        negative = s.data[i] == '-';
        i++;
    }
    if (i == s.len) {
        return false;
    }
    // Acumula a magnitude em u64; o limite negativo tem um a mais que o positivo.
    u64 limit = negative ? (u64) INT64_MAX + 1u : (u64) INT64_MAX;
    u64 magnitude = 0;
    for (; i < s.len; i++) {
        u8 c = s.data[i];
        if (c < '0' || c > '9') {
            return false;
        }
        if (ckd_mul(&magnitude, magnitude, 10u) ||
            ckd_add(&magnitude, magnitude, (u64) (c - '0')) || magnitude > limit) {
            return false;
        }
    }
    if (negative) {
        *out = magnitude == (u64) INT64_MAX + 1u ? INT64_MIN : -(i64) magnitude;
    } else {
        *out = (i64) magnitude;
    }
    return true;
}

bool str8_to_f64(Str8 s, f64 *out)
{
    ASSERT(out != nullptr);
    char buffer[64];
    if (s.len == 0 || s.len >= sizeof(buffer)) {
        return false;
    }
    // Só a notação decimal comum: recusa "inf", "nan", hexadecimal e espaços,
    // que strtod aceitaria.
    for (u64 i = 0; i < s.len; i++) {
        u8 c = s.data[i];
        bool ok =
            (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.' || c == 'e' || c == 'E';
        if (!ok) {
            return false;
        }
    }
    memcpy(buffer, s.data, s.len);
    buffer[s.len] = 0;
    char *end = nullptr;
    f64 value = strtod(buffer, &end);
    if (end != buffer + s.len || !isfinite(value)) {
        return false;
    }
    *out = value;
    return true;
}

void str8_list_push(Arena *arena, Str8List *list, Str8 s)
{
    Str8Node *node = PUSH_STRUCT(arena, Str8Node);
    node->string = s;
    if (list->last != nullptr) {
        list->last->next = node;
    } else {
        list->first = node;
    }
    list->last = node;
    list->count++;
    list->total_len += s.len;
}

Str8 str8_list_join(Arena *arena, const Str8List *list, Str8 separator)
{
    u64 total = list->total_len;
    if (list->count > 1) {
        total += separator.len * (list->count - 1);
    }
    u8 *data = PUSH_ARRAY_NO_ZERO(arena, u8, total + 1);
    u64 at = 0;
    for (Str8Node *node = list->first; node != nullptr; node = node->next) {
        if (node != list->first && separator.len > 0) {
            memcpy(data + at, separator.data, separator.len);
            at += separator.len;
        }
        if (node->string.len > 0) {
            memcpy(data + at, node->string.data, node->string.len);
            at += node->string.len;
        }
    }
    ASSERT(at == total);
    data[total] = 0;
    return (Str8) {data, total};
}

// ---- UTF-8 ------------------------------------------------------------------------

UTF8Decode utf8_decode(const u8 *data, u64 len)
{
    ASSERT(data != nullptr && len >= 1);
    u8 lead = data[0];
    if (lead < 0x80) {
        return (UTF8Decode) {lead, 1};
    }

    // Faixa válida do segundo byte depende do primeiro (exclui formas longas demais,
    // surrogates e valores acima de U+10FFFF); os demais bytes são sempre 80..BF.
    u32 continuation_count = 0;
    u32 codepoint = 0;
    u8 lo = 0x80;
    u8 hi = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF) {
        continuation_count = 1;
        codepoint = lead & 0x1Fu;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        continuation_count = 2;
        codepoint = lead & 0x0Fu;
        if (lead == 0xE0) {
            lo = 0xA0;
        } else if (lead == 0xED) {
            hi = 0x9F;
        }
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        continuation_count = 3;
        codepoint = lead & 0x07u;
        if (lead == 0xF0) {
            lo = 0x90;
        } else if (lead == 0xF4) {
            hi = 0x8F;
        }
    } else {
        return (UTF8Decode) {UTF8_REPLACEMENT_CHAR, 1};
    }

    for (u32 i = 1; i <= continuation_count; i++) {
        if (i >= len || data[i] < lo || data[i] > hi) {
            return (UTF8Decode) {UTF8_REPLACEMENT_CHAR, i};
        }
        codepoint = (codepoint << 6u) | (data[i] & 0x3Fu);
        lo = 0x80;
        hi = 0xBF;
    }
    return (UTF8Decode) {codepoint, continuation_count + 1};
}

u32 utf8_encode(u32 codepoint, u8 out[static 4])
{
    if (codepoint > UTF8_MAX_CODEPOINT || (codepoint >= 0xD800 && codepoint <= 0xDFFF)) {
        codepoint = UTF8_REPLACEMENT_CHAR;
    }
    if (codepoint < 0x80) {
        out[0] = (u8) codepoint;
        return 1;
    }
    if (codepoint < 0x800) {
        out[0] = (u8) (0xC0u | (codepoint >> 6u));
        out[1] = (u8) (0x80u | (codepoint & 0x3Fu));
        return 2;
    }
    if (codepoint < 0x10000) {
        out[0] = (u8) (0xE0u | (codepoint >> 12u));
        out[1] = (u8) (0x80u | ((codepoint >> 6u) & 0x3Fu));
        out[2] = (u8) (0x80u | (codepoint & 0x3Fu));
        return 3;
    }
    out[0] = (u8) (0xF0u | (codepoint >> 18u));
    out[1] = (u8) (0x80u | ((codepoint >> 12u) & 0x3Fu));
    out[2] = (u8) (0x80u | ((codepoint >> 6u) & 0x3Fu));
    out[3] = (u8) (0x80u | (codepoint & 0x3Fu));
    return 4;
}

Str8 str8_utf8_repair(Arena *arena, Str8 s)
{
    if (utf8_is_valid(s)) {
        return s;
    }
    // Um byte inválido vira os 3 de U+FFFD; os 4 do fim são a folga do utf8_encode.
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, 3u * s.len + 4u);
    u64 n = 0;
    for (u64 i = 0; i < s.len;) {
        UTF8Decode d = utf8_decode(s.data + i, s.len - i);
        n += utf8_encode(d.codepoint, out + n);
        i += d.size;
    }
    return str8(out, n);
}

Str8 str8_clip(Str8 s, u64 max)
{
    if (s.len <= max) {
        return s;
    }
    u64 len = max;
    while (len > 0 && (s.data[len] & 0xC0u) == 0x80u) {
        len--; // o byte em `len` continua um caractere: o corte volta ao começo dele
    }
    return str8_prefix(s, len);
}

bool utf8_is_valid(Str8 s)
{
    u64 i = 0;
    while (i < s.len) {
        UTF8Decode d = utf8_decode(s.data + i, s.len - i);
        // U+FFFD legítimo (EF BF BD) é válido; o devolvido por erro não.
        if (d.codepoint == UTF8_REPLACEMENT_CHAR &&
            !(d.size == 3 && s.data[i] == 0xEF && s.data[i + 1] == 0xBF && s.data[i + 2] == 0xBD)) {
            return false;
        }
        i += d.size;
    }
    return true;
}

// ---- Acentos decompostos ----------------------------------------------------------

// As letras prontas do Latin-1 e do Latin Extended-A com a decomposição canônica do Unicode 17:
// a letra ASCII e o acento combinante (U+0300 + mark).
static const struct {
    u16 composed;
    u8 base;
    u8 mark;
} BASE_COMPOSE[] = {
    {0x0C0, 'A', 0x00}, {0x0C1, 'A', 0x01}, {0x0C2, 'A', 0x02}, {0x0C3, 'A', 0x03},
    {0x0C4, 'A', 0x08}, {0x0C5, 'A', 0x0A}, {0x0C7, 'C', 0x27}, {0x0C8, 'E', 0x00},
    {0x0C9, 'E', 0x01}, {0x0CA, 'E', 0x02}, {0x0CB, 'E', 0x08}, {0x0CC, 'I', 0x00},
    {0x0CD, 'I', 0x01}, {0x0CE, 'I', 0x02}, {0x0CF, 'I', 0x08}, {0x0D1, 'N', 0x03},
    {0x0D2, 'O', 0x00}, {0x0D3, 'O', 0x01}, {0x0D4, 'O', 0x02}, {0x0D5, 'O', 0x03},
    {0x0D6, 'O', 0x08}, {0x0D9, 'U', 0x00}, {0x0DA, 'U', 0x01}, {0x0DB, 'U', 0x02},
    {0x0DC, 'U', 0x08}, {0x0DD, 'Y', 0x01}, {0x0E0, 'a', 0x00}, {0x0E1, 'a', 0x01},
    {0x0E2, 'a', 0x02}, {0x0E3, 'a', 0x03}, {0x0E4, 'a', 0x08}, {0x0E5, 'a', 0x0A},
    {0x0E7, 'c', 0x27}, {0x0E8, 'e', 0x00}, {0x0E9, 'e', 0x01}, {0x0EA, 'e', 0x02},
    {0x0EB, 'e', 0x08}, {0x0EC, 'i', 0x00}, {0x0ED, 'i', 0x01}, {0x0EE, 'i', 0x02},
    {0x0EF, 'i', 0x08}, {0x0F1, 'n', 0x03}, {0x0F2, 'o', 0x00}, {0x0F3, 'o', 0x01},
    {0x0F4, 'o', 0x02}, {0x0F5, 'o', 0x03}, {0x0F6, 'o', 0x08}, {0x0F9, 'u', 0x00},
    {0x0FA, 'u', 0x01}, {0x0FB, 'u', 0x02}, {0x0FC, 'u', 0x08}, {0x0FD, 'y', 0x01},
    {0x0FF, 'y', 0x08}, {0x100, 'A', 0x04}, {0x101, 'a', 0x04}, {0x102, 'A', 0x06},
    {0x103, 'a', 0x06}, {0x104, 'A', 0x28}, {0x105, 'a', 0x28}, {0x106, 'C', 0x01},
    {0x107, 'c', 0x01}, {0x108, 'C', 0x02}, {0x109, 'c', 0x02}, {0x10A, 'C', 0x07},
    {0x10B, 'c', 0x07}, {0x10C, 'C', 0x0C}, {0x10D, 'c', 0x0C}, {0x10E, 'D', 0x0C},
    {0x10F, 'd', 0x0C}, {0x112, 'E', 0x04}, {0x113, 'e', 0x04}, {0x114, 'E', 0x06},
    {0x115, 'e', 0x06}, {0x116, 'E', 0x07}, {0x117, 'e', 0x07}, {0x118, 'E', 0x28},
    {0x119, 'e', 0x28}, {0x11A, 'E', 0x0C}, {0x11B, 'e', 0x0C}, {0x11C, 'G', 0x02},
    {0x11D, 'g', 0x02}, {0x11E, 'G', 0x06}, {0x11F, 'g', 0x06}, {0x120, 'G', 0x07},
    {0x121, 'g', 0x07}, {0x122, 'G', 0x27}, {0x123, 'g', 0x27}, {0x124, 'H', 0x02},
    {0x125, 'h', 0x02}, {0x128, 'I', 0x03}, {0x129, 'i', 0x03}, {0x12A, 'I', 0x04},
    {0x12B, 'i', 0x04}, {0x12C, 'I', 0x06}, {0x12D, 'i', 0x06}, {0x12E, 'I', 0x28},
    {0x12F, 'i', 0x28}, {0x130, 'I', 0x07}, {0x134, 'J', 0x02}, {0x135, 'j', 0x02},
    {0x136, 'K', 0x27}, {0x137, 'k', 0x27}, {0x139, 'L', 0x01}, {0x13A, 'l', 0x01},
    {0x13B, 'L', 0x27}, {0x13C, 'l', 0x27}, {0x13D, 'L', 0x0C}, {0x13E, 'l', 0x0C},
    {0x143, 'N', 0x01}, {0x144, 'n', 0x01}, {0x145, 'N', 0x27}, {0x146, 'n', 0x27},
    {0x147, 'N', 0x0C}, {0x148, 'n', 0x0C}, {0x14C, 'O', 0x04}, {0x14D, 'o', 0x04},
    {0x14E, 'O', 0x06}, {0x14F, 'o', 0x06}, {0x150, 'O', 0x0B}, {0x151, 'o', 0x0B},
    {0x154, 'R', 0x01}, {0x155, 'r', 0x01}, {0x156, 'R', 0x27}, {0x157, 'r', 0x27},
    {0x158, 'R', 0x0C}, {0x159, 'r', 0x0C}, {0x15A, 'S', 0x01}, {0x15B, 's', 0x01},
    {0x15C, 'S', 0x02}, {0x15D, 's', 0x02}, {0x15E, 'S', 0x27}, {0x15F, 's', 0x27},
    {0x160, 'S', 0x0C}, {0x161, 's', 0x0C}, {0x162, 'T', 0x27}, {0x163, 't', 0x27},
    {0x164, 'T', 0x0C}, {0x165, 't', 0x0C}, {0x168, 'U', 0x03}, {0x169, 'u', 0x03},
    {0x16A, 'U', 0x04}, {0x16B, 'u', 0x04}, {0x16C, 'U', 0x06}, {0x16D, 'u', 0x06},
    {0x16E, 'U', 0x0A}, {0x16F, 'u', 0x0A}, {0x170, 'U', 0x0B}, {0x171, 'u', 0x0B},
    {0x172, 'U', 0x28}, {0x173, 'u', 0x28}, {0x174, 'W', 0x02}, {0x175, 'w', 0x02},
    {0x176, 'Y', 0x02}, {0x177, 'y', 0x02}, {0x178, 'Y', 0x08}, {0x179, 'Z', 0x01},
    {0x17A, 'z', 0x01}, {0x17B, 'Z', 0x07}, {0x17C, 'z', 0x07}, {0x17D, 'Z', 0x0C},
    {0x17E, 'z', 0x0C},
};

u32 utf8_compose(u32 base, u32 mark)
{
    if (base >= 0x80u || mark < 0x300u || mark > 0x36Fu) {
        return 0;
    }
    for (u32 i = 0; i < ARRAY_COUNT(BASE_COMPOSE); i++) {
        if (BASE_COMPOSE[i].base == base && BASE_COMPOSE[i].mark == mark - 0x300u) {
            return BASE_COMPOSE[i].composed;
        }
    }
    return 0;
}

Str8 str8_compose(Arena *arena, Str8 s)
{
    // U+0300–U+036F em UTF-8 começam por CC ou CD: sem eles, nada a compor.
    bool marks = false;
    for (u64 i = 0; i < s.len && !marks; i++) {
        marks = s.data[i] == 0xCCu || s.data[i] == 0xCDu;
    }
    if (!marks) {
        return s;
    }
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, s.len);
    u64 n = 0;
    u64 letter = UINT64_MAX; // onde está em `out` a letra ASCII escrita por último, se foi a última
    for (u64 i = 0; i < s.len;) {
        UTF8Decode d = utf8_decode(s.data + i, s.len - i);
        u32 composed = letter != UINT64_MAX ? utf8_compose(out[letter], d.codepoint) : 0;
        if (composed != 0) {
            // A letra (1 byte) e o acento (2) viram 2 bytes no lugar da letra.
            u8 bytes[4];
            u32 size = utf8_encode(composed, bytes);
            memcpy(out + letter, bytes, size);
            n = letter + size;
            letter = UINT64_MAX;
        } else {
            memcpy(out + n, s.data + i, d.size);
            letter = d.size == 1 && d.codepoint < 0x80u ? n : UINT64_MAX;
            n += d.size;
        }
        i += d.size;
    }
    return str8(out, n);
}

// ---- Hash ---------------------------------------------------------------------------

u64 hash_bytes(const void *data, u64 len, u64 seed)
{
    // FNV-1a 64 bits semeado, com finalizador para espalhar os bits altos.
    const u8 *bytes = data;
    u64 h = 0xCBF29CE484222325ull ^ hash_u64(seed);
    for (u64 i = 0; i < len; i++) {
        h ^= bytes[i];
        h *= 0x100000001B3ull;
    }
    return hash_u64(h);
}

// ---- Busca sem caixa nem acento ------------------------------------------------------------

// U+00C0..U+00FF e U+0100..U+017F: a letra de base de cada um; '.' = fica como está (×, ÷, Æ, Œ,
// Ĳ, Þ...).
static const char BASE_FOLD_LATIN1[64 + 1] =
    "aaaaaa.ceeeeiiiidnooooo.ouuuuy.saaaaaa.ceeeeiiiidnooooo.ouuuuy.y";
static const char BASE_FOLD_EXTENDED_A[128 + 1] =
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiii..jjkkklllllll"
    "lllnnnnnnnnnoooooo..rrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";

u32 utf8_fold(u32 codepoint)
{
    if (codepoint >= 'A' && codepoint <= 'Z') {
        return codepoint + ('a' - 'A');
    }
    char base = '.';
    if (codepoint >= 0xC0u && codepoint <= 0xFFu) {
        base = BASE_FOLD_LATIN1[codepoint - 0xC0u];
    } else if (codepoint >= 0x100u && codepoint <= 0x17Fu) {
        base = BASE_FOLD_EXTENDED_A[codepoint - 0x100u];
    }
    return base != '.' ? (u32) (u8) base : codepoint;
}

// O ponto de código dobrado em `data` (ASCII sem decodificar) e quantos bytes ele ocupa.
static inline u32 str8_fold_at(const u8 *data, u64 len, u32 *size)
{
    u8 c = data[0];
    if (c < 0x80u) {
        *size = 1;
        return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
    }
    UTF8Decode d = utf8_decode(data, len);
    *size = d.size;
    return utf8_fold(d.codepoint);
}

#define STR8_FOLD_NEEDLE_MAX 256u // pontos de código da agulha dobrada de uma vez

bool str8_find_folded(Str8 haystack, Str8 needle, u64 *begin, u64 *end)
{
    if (needle.len == 0) {
        return false;
    }
    // A agulha dobrada uma vez só; a primeira letra filtra as posições: um byte ASCII que não é ela
    // (em nenhuma caixa) é pulado sem decodificar (um não ASCII pode dobrar para ela: "é" → 'e').
    u32 folded[STR8_FOLD_NEEDLE_MAX];
    u32 count = 0;
    u64 consumed = 0;
    while (consumed < needle.len && count < STR8_FOLD_NEEDLE_MAX) {
        u32 size = 0;
        folded[count++] = str8_fold_at(needle.data + consumed, needle.len - consumed, &size);
        consumed += size;
    }
    if (consumed == needle.len) {
        u32 first = folded[0];
        u8 upper = first >= 'a' && first <= 'z' ? (u8) (first - ('a' - 'A')) : (u8) first;
        for (u64 start = 0; start < haystack.len;) {
            u8 c = haystack.data[start];
            if (c < 0x80u && c != first && c != upper) {
                start++;
                continue;
            }
            u32 size = 0;
            u32 cp = str8_fold_at(haystack.data + start, haystack.len - start, &size);
            if (cp == first) {
                u64 h = start + size;
                u32 k = 1;
                while (k < count && h < haystack.len) {
                    u32 step = 0;
                    if (str8_fold_at(haystack.data + h, haystack.len - h, &step) != folded[k]) {
                        break;
                    }
                    h += step;
                    k++;
                }
                if (k == count) {
                    *begin = start;
                    *end = h;
                    return true;
                }
            }
            start += size;
        }
        return false;
    }
    // Uma agulha de mais de STR8_FOLD_NEEDLE_MAX pontos: o caminho geral.
    for (u64 start = 0; start < haystack.len;) {
        u64 h = start;
        u64 n = 0;
        while (n < needle.len && h < haystack.len) {
            UTF8Decode a = utf8_decode(haystack.data + h, haystack.len - h);
            UTF8Decode b = utf8_decode(needle.data + n, needle.len - n);
            if (utf8_fold(a.codepoint) != utf8_fold(b.codepoint)) {
                break;
            }
            h += a.size;
            n += b.size;
        }
        if (n == needle.len) {
            *begin = start;
            *end = h;
            return true;
        }
        start += utf8_decode(haystack.data + start, haystack.len - start).size;
    }
    return false;
}
