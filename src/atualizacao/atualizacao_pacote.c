// atualizacao_pacote.c — o pacote baixado (atualizacao.h, "O pacote"): o tar.gz do Linux e o zip
// do Windows lidos na memória, cada entrada conferida antes de qualquer coisa ir para o disco; o
// SHA256SUMS de dentro dele; a gravação na pasta de preparo. Incluído por atualizacao.c.

typedef struct Atu_Leitura {
    Arena *arena;
    Str8 raiz;
    Atu_Entrada *entradas;
    u32 total, capacidade;
    u64 soma; // os bytes descomprimidos até aqui
    Str8 *error;
} Atu_Leitura;

static bool atu_falha(Atu_Leitura *l, Str8 motivo)
{
    *l->error = str8_copy(l->arena, motivo);
    return false;
}

static inline u32 atu_le16(const u8 *p) { return (u32) p[0] | (u32) p[1] << 8u; }
static inline u32 atu_le32(const u8 *p)
{
    return (u32) p[0] | (u32) p[1] << 8u | (u32) p[2] << 16u | (u32) p[3] << 24u;
}

// CON, PRN, AUX, NUL, COM1–9 e LPT1–9, com qualquer extensão e em qualquer caixa: o Windows não
// cria um arquivo com esse nome.
static bool atu_nome_reservado(Str8 parte)
{
    u64 dot = str8_find(parte, S8("."), 0);
    Str8 base = str8_prefix(parte, dot);
    if (base.len != 3 && base.len != 4) {
        return false;
    }
    char up[4] = {0};
    for (u64 i = 0; i < base.len; i++) {
        u8 c = base.data[i];
        up[i] = (char) (c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    }
    static const char *const three[] = {"CON", "PRN", "AUX", "NUL"};
    if (base.len == 3) {
        for (u32 i = 0; i < ARRAY_COUNT(three); i++) {
            if (memcmp(up, three[i], 3) == 0) {
                return true;
            }
        }
        return false;
    }
    return (memcmp(up, "COM", 3) == 0 || memcmp(up, "LPT", 3) == 0) && up[3] >= '1' && up[3] <= '9';
}

// O caminho relativo `rest`, com '/', é um que os dois sistemas aceitam: cada parte não vazia, sem
// ".", "..", caractere de controle nem os que o Windows recusa, sem ponto nem espaço no fim, nunca
// um nome reservado.
static bool atu_caminho_valido(Str8 rest)
{
    if (rest.len == 0 || rest.len > 1024 || !utf8_is_valid(rest)) {
        return false;
    }
    u64 start = 0;
    for (u64 at = 0; at <= rest.len; at++) {
        if (at < rest.len && rest.data[at] != '/') {
            u8 c = rest.data[at];
            if (c < 0x20 || c == 0x7f || c == '\\' || c == ':' || c == '<' || c == '>' ||
                c == '"' || c == '|' || c == '?' || c == '*') {
                return false;
            }
            continue;
        }
        Str8 parte = str8_substr(rest, start, at);
        if (parte.len == 0 || parte.len > 255 || str8_equal(parte, S8(".")) ||
            str8_equal(parte, S8("..")) || parte.data[parte.len - 1] == '.' ||
            parte.data[parte.len - 1] == ' ' || atu_nome_reservado(parte)) {
            return false;
        }
        start = at + 1;
    }
    return true;
}

// O caminho `nome` de uma entrada, conferido: dentro de "<raiz>/", relativo, cada parte um nome
// que os dois sistemas aceitam. `out` recebe o resto (vazio na própria raiz); `pasta`, se ele
// terminava em '/'.
static bool atu_caminho(Atu_Leitura *l, Str8 nome, Str8 *out, bool *pasta)
{
    if (nome.len == 0 || nome.len > 1024 || !utf8_is_valid(nome)) {
        return atu_falha(l, S8("o pacote traz um caminho inválido"));
    }
    *pasta = nome.data[nome.len - 1] == '/';
    if (*pasta) {
        nome.len--;
    }
    if (str8_equal(nome, l->raiz)) {
        *out = (Str8) {0};
        *pasta = true;
        return true;
    }
    if (!str8_starts_with(nome, l->raiz) || nome.len <= l->raiz.len + 1 ||
        nome.data[l->raiz.len] != '/') {
        return atu_falha(l, S8("o pacote traz um arquivo fora da pasta dele"));
    }
    Str8 rest = str8_skip(nome, l->raiz.len + 1);
    if (!atu_caminho_valido(rest)) {
        return atu_falha(l, S8("o pacote traz um nome de arquivo inválido"));
    }
    *out = rest;
    return true;
}

// Uma entrada nova (o caminho conferido por atu_caminho), recusando o repetido e os limites.
static bool atu_entrada(Atu_Leitura *l, Str8 nome, Str8 dados, bool pasta, bool executavel)
{
    Str8 caminho = {0};
    bool is_dir = false;
    if (!atu_caminho(l, nome, &caminho, &is_dir)) {
        return false;
    }
    pasta = pasta || is_dir;
    if (caminho.len == 0) {
        return true; // a pasta raiz
    }
    if (pasta && dados.len > 0) {
        return atu_falha(l, S8("o pacote traz uma pasta com conteúdo"));
    }
    if (dados.len > ATU_ARQUIVO_MAX) {
        return atu_falha(l, S8("o pacote traz um arquivo grande demais"));
    }
    for (u32 i = 0; i < l->total; i++) {
        if (str8_equal(l->entradas[i].caminho, caminho)) {
            return atu_falha(l, S8("o pacote traz o mesmo arquivo duas vezes"));
        }
    }
    if (l->total == ATU_ENTRADAS_MAX) {
        return atu_falha(l, S8("o pacote traz arquivos demais"));
    }
    if (l->total == l->capacidade) {
        u32 capacity = MAX(64u, l->capacidade * 2u);
        Atu_Entrada *grown = PUSH_ARRAY(l->arena, Atu_Entrada, capacity);
        if (l->total > 0) {
            memcpy(grown, l->entradas, sizeof(Atu_Entrada) * l->total);
        }
        l->entradas = grown;
        l->capacidade = capacity;
    }
    l->entradas[l->total++] = (Atu_Entrada) {
        .caminho = str8_copy(l->arena, caminho),
        .dados = pasta ? (Str8) {0} : dados,
        .pasta = pasta,
        .executavel = executavel && !pasta,
    };
    return true;
}

// ---- tar.gz -----------------------------------------------------------------------------------

// O gzip `in` (um membro só, nada depois) descomprimido em `out` (na arena), com o CRC e o tamanho
// do rodapé conferidos.
static bool atu_gzip(Atu_Leitura *l, Str8 in, Str8 *out)
{
    const u8 *p = in.data;
    if (in.len < 18 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8) {
        return atu_falha(l, S8("o pacote não é um gzip válido"));
    }
    u32 flags = p[3];
    if ((flags & 0xE0u) != 0) {
        return atu_falha(l, S8("o pacote não é um gzip válido"));
    }
    u64 at = 10;
    u64 end = in.len - 8;
    if ((flags & 4u) != 0) { // FEXTRA
        if (at + 2 > end) {
            return atu_falha(l, S8("o gzip do pacote está truncado"));
        }
        at += 2u + atu_le16(p + at);
    }
    for (u32 bit = 8; bit <= 16; bit *= 2) { // FNAME e FCOMMENT: até o zero
        if ((flags & bit) != 0) {
            while (at < end && p[at] != 0) {
                at++;
            }
            at++;
        }
    }
    if ((flags & 2u) != 0) { // FHCRC
        at += 2;
    }
    if (at >= end) {
        return atu_falha(l, S8("o gzip do pacote está truncado"));
    }
    u32 crc = atu_le32(p + end);
    u64 size = atu_le32(p + end + 4);
    if (size > ATU_TOTAL_MAX + (ATU_ENTRADAS_MAX + 2ull) * 1024u) {
        return atu_falha(l, S8("o pacote descomprimido passa do limite"));
    }
    u8 *data = PUSH_ARRAY_NO_ZERO(l->arena, u8, MAX(size, 1u));
    u64 consumed = 0;
    Str8 error = png_deflate_inflate(str8_substr(in, at, end), data, size, &consumed);
    if (error.len > 0) {
        return atu_falha(l, str8_fmt(l->arena, "o gzip do pacote não descomprime: %.*s",
                                     (int) error.len, (const char *) error.data));
    }
    if (at + consumed != end) {
        return atu_falha(l, S8("o gzip do pacote traz dados a mais"));
    }
    *out = str8(data, size);
    if (png_crc32_of(*out) != crc) {
        return atu_falha(l, S8("o gzip do pacote está corrompido (CRC)"));
    }
    return true;
}

// Um campo octal do cabeçalho do tar (com zeros ou espaços no fim). false se não é.
static bool atu_octal(const u8 *p, u32 len, u64 *out)
{
    u64 v = 0;
    u32 i = 0;
    while (i < len && p[i] == ' ') {
        i++;
    }
    u32 digits = 0;
    for (; i < len && p[i] >= '0' && p[i] <= '7'; i++, digits++) {
        if (v > (UINT64_MAX >> 3u)) {
            return false;
        }
        v = v * 8u + (u64) (p[i] - '0');
    }
    for (; i < len; i++) {
        if (p[i] != 0 && p[i] != ' ') {
            return false;
        }
    }
    *out = v;
    return digits > 0;
}

// Um texto do cabeçalho (até o primeiro zero, no máximo `len` bytes).
static Str8 atu_campo(const u8 *p, u64 len)
{
    u64 n = 0;
    while (n < len && p[n] != 0) {
        n++;
    }
    return str8(p, n);
}

// O "path" de um cabeçalho pax (registros "<tamanho> <chave>=<valor>\n"); `tem` se havia. Um "size"
// (arquivo de 8 GB ou mais) é recusado: os do pacote são pequenos.
static bool atu_pax(Atu_Leitura *l, Str8 dados, Str8 *path, bool *tem)
{
    u64 at = 0;
    while (at < dados.len) {
        u64 space = str8_find(dados, S8(" "), at);
        i64 size = 0;
        if (space >= dados.len || !str8_to_i64(str8_substr(dados, at, space), &size) || size <= 0 ||
            (u64) size > dados.len - at || dados.data[at + (u64) size - 1] != '\n') {
            return atu_falha(l, S8("o pacote traz um cabeçalho pax inválido"));
        }
        Str8 record = str8_substr(dados, space + 1, at + (u64) size - 1);
        u64 eq = str8_find(record, S8("="), 0);
        if (eq >= record.len) {
            return atu_falha(l, S8("o pacote traz um cabeçalho pax inválido"));
        }
        Str8 key = str8_prefix(record, eq);
        if (str8_equal(key, S8("path"))) {
            *path = str8_skip(record, eq + 1);
            *tem = true;
        } else if (str8_equal(key, S8("size")) || str8_equal(key, S8("linkpath"))) {
            return atu_falha(l, S8("o pacote traz um arquivo que não é dos nossos"));
        }
        at += (u64) size;
    }
    return true;
}

static bool atu_tar(Atu_Leitura *l, Str8 tar)
{
    u64 at = 0;
    Str8 long_name = {0};
    bool has_long = false;
    for (;;) {
        if (tar.len - at < 512) {
            return atu_falha(l, S8("o tar do pacote está truncado"));
        }
        const u8 *h = tar.data + at;
        bool zero = true;
        for (u32 i = 0; i < 512 && zero; i++) {
            zero = h[i] == 0;
        }
        if (zero) {
            return !has_long || atu_falha(l, S8("o tar do pacote está truncado"));
        }
        u64 stored = 0;
        u64 sum = 0;
        for (u32 i = 0; i < 512; i++) {
            sum += i >= 148 && i < 156 ? (u64) ' ' : h[i];
        }
        if (!atu_octal(h + 148, 8, &stored) || stored != sum) {
            return atu_falha(l, S8("o tar do pacote está corrompido (soma do cabeçalho)"));
        }
        u64 size = 0;
        u64 mode = 0;
        if (!atu_octal(h + 124, 12, &size) || !atu_octal(h + 100, 8, &mode)) {
            return atu_falha(l, S8("o tar do pacote traz um cabeçalho inválido"));
        }
        u64 blocks = (size + 511u) / 512u;
        if (size > ATU_ARQUIVO_MAX || blocks > (tar.len - at - 512) / 512u) {
            return atu_falha(l, S8("o tar do pacote está truncado"));
        }
        Str8 dados = str8(h + 512, size);
        u8 type = h[156];
        at += 512u + blocks * 512u;
        if (type == 'L' || type == 'x') {
            if (size > KB(64)) {
                return atu_falha(l, S8("o tar do pacote traz um cabeçalho grande demais"));
            }
            if (type == 'L') {
                long_name = atu_campo(dados.data, dados.len);
                has_long = true;
            } else if (!atu_pax(l, dados, &long_name, &has_long)) {
                return false;
            }
            continue;
        }
        if (type == 'g') {
            continue; // o cabeçalho pax global (o comentário do git archive, por exemplo)
        }
        Str8 nome = long_name;
        if (!has_long) {
            nome = atu_campo(h, 100);
            Str8 prefix = memcmp(h + 257, "ustar", 5) == 0 ? atu_campo(h + 345, 155) : (Str8) {0};
            if (prefix.len > 0) {
                nome = str8_fmt(l->arena, "%.*s/%.*s", (int) prefix.len, (const char *) prefix.data,
                                (int) nome.len, (const char *) nome.data);
            }
        }
        has_long = false;
        long_name = (Str8) {0};
        if (type == '0' || type == 0 || type == '7') {
            l->soma += size;
            if (l->soma > ATU_TOTAL_MAX) {
                return atu_falha(l, S8("o pacote descomprimido passa do limite"));
            }
            if (!atu_entrada(l, nome, dados, false, (mode & 0111u) != 0)) {
                return false;
            }
        } else if (type == '5') {
            if (!atu_entrada(l, nome, (Str8) {0}, true, false)) {
                return false;
            }
        } else {
            return atu_falha(l, S8("o pacote traz um link ou um arquivo especial"));
        }
    }
}

// ---- zip --------------------------------------------------------------------------------------

static bool atu_zip(Atu_Leitura *l, Str8 zip)
{
    const u8 *p = zip.data;
    // O fim do diretório central: a assinatura, procurada de trás para a frente (o comentário do
    // zip tem até 65535 bytes), com o comentário indo exatamente até o fim.
    if (zip.len < 22) {
        return atu_falha(l, S8("o zip do pacote está truncado"));
    }
    u64 eocd = zip.len;
    u64 lowest = zip.len - 22 > 65535u ? zip.len - 22 - 65535u : 0;
    for (u64 at = zip.len - 22 + 1; at-- > lowest;) {
        if (atu_le32(p + at) == 0x06054b50u && at + 22 + atu_le16(p + at + 20) == zip.len) {
            eocd = at;
            break;
        }
    }
    if (eocd == zip.len) {
        return atu_falha(l, S8("o zip do pacote está truncado (sem o diretório central)"));
    }
    u32 count = atu_le16(p + eocd + 10);
    u64 cd_size = atu_le32(p + eocd + 12);
    u64 cd_at = atu_le32(p + eocd + 16);
    if (atu_le16(p + eocd + 4) != 0 || atu_le16(p + eocd + 6) != 0 ||
        atu_le16(p + eocd + 8) != count || count == 0xFFFFu || cd_at == 0xFFFFFFFFu ||
        cd_at + cd_size > eocd) {
        return atu_falha(l, S8("o zip do pacote não é dos nossos (vários discos ou zip64)"));
    }
    u64 at = cd_at;
    for (u32 i = 0; i < count; i++) {
        if (at + 46 > cd_at + cd_size || atu_le32(p + at) != 0x02014b50u) {
            return atu_falha(l, S8("o zip do pacote tem o diretório central corrompido"));
        }
        const u8 *c = p + at;
        u32 made_by = atu_le16(c + 4);
        u32 flags = atu_le16(c + 8);
        u32 method = atu_le16(c + 10);
        u32 crc = atu_le32(c + 16);
        u64 csize = atu_le32(c + 20);
        u64 usize = atu_le32(c + 24);
        u32 nlen = atu_le16(c + 28);
        u32 xlen = atu_le16(c + 30);
        u32 klen = atu_le16(c + 32);
        u32 attr = atu_le32(c + 38);
        u64 local = atu_le32(c + 42);
        if (at + 46 + nlen + xlen + klen > cd_at + cd_size) {
            return atu_falha(l, S8("o zip do pacote tem o diretório central corrompido"));
        }
        Str8 nome = str8(c + 46, nlen);
        at += 46u + nlen + xlen + klen;
        if ((flags & 1u) != 0) {
            return atu_falha(l, S8("o zip do pacote está cifrado"));
        }
        if (method != 0 && method != 8) {
            return atu_falha(l, S8("o zip do pacote usa uma compressão que não é dos nossos"));
        }
        if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || local == 0xFFFFFFFFu) {
            return atu_falha(l, S8("o zip do pacote não é dos nossos (zip64)"));
        }
        // O cabeçalho local, com o mesmo nome; os dados logo depois, antes do diretório central.
        if (local + 30 > cd_at || atu_le32(p + local) != 0x04034b50u) {
            return atu_falha(l, S8("o zip do pacote tem um cabeçalho local corrompido"));
        }
        u64 lnlen = atu_le16(p + local + 26);
        u64 lxlen = atu_le16(p + local + 28);
        u64 data_at = local + 30 + lnlen + lxlen;
        if (data_at > cd_at || csize > cd_at - data_at ||
            !str8_equal(str8(p + local + 30, MIN(lnlen, cd_at - local - 30)), nome)) {
            return atu_falha(l, S8("o zip do pacote tem um cabeçalho local corrompido"));
        }
        bool pasta = nlen > 0 && nome.data[nlen - 1] == '/';
        if (pasta) {
            if (!atu_entrada(l, nome, (Str8) {0}, true, false)) {
                return false;
            }
            continue;
        }
        if (usize > ATU_ARQUIVO_MAX) {
            return atu_falha(l, S8("o pacote traz um arquivo grande demais"));
        }
        l->soma += usize;
        if (l->soma > ATU_TOTAL_MAX) {
            return atu_falha(l, S8("o pacote descomprimido passa do limite"));
        }
        Str8 packed = str8(p + data_at, csize);
        Str8 dados = packed;
        if (method == 0) {
            if (csize != usize) {
                return atu_falha(l, S8("o zip do pacote tem um tamanho errado"));
            }
        } else {
            u8 *out = PUSH_ARRAY_NO_ZERO(l->arena, u8, MAX(usize, 1u));
            u64 consumed = 0;
            Str8 error = png_deflate_inflate(packed, out, usize, &consumed);
            if (error.len > 0) {
                return atu_falha(l, str8_fmt(l->arena, "o zip do pacote não descomprime: %.*s",
                                             (int) error.len, (const char *) error.data));
            }
            dados = str8(out, usize);
        }
        if (png_crc32_of(dados) != crc) {
            return atu_falha(l, S8("o zip do pacote está corrompido (CRC)"));
        }
        // O bit de execução, se quem fez o zip foi um Unix (o "feito por" 3) e o gravou.
        bool executavel = (made_by >> 8u) == 3u && ((attr >> 16u) & 0111u) != 0;
        if (!atu_entrada(l, nome, dados, false, executavel)) {
            return false;
        }
    }
    return true;
}

// ---- O pacote ---------------------------------------------------------------------------------

bool atu_pacote_ler(Arena *arena, Str8 arquivo, Str8 raiz, Atu_Pacote *out, Str8 *error)
{
    ASSERT(arena != nullptr && out != nullptr && error != nullptr);
    *out = (Atu_Pacote) {0};
    Atu_Leitura l = {.arena = arena, .raiz = raiz, .error = error};
    if (arquivo.len > ATU_PACOTE_MAX) {
        return atu_falha(&l, S8("o pacote passa do tamanho máximo"));
    }
    bool ok = false;
    if (arquivo.len >= 2 && arquivo.data[0] == 0x1f && arquivo.data[1] == 0x8b) {
        Str8 tar = {0};
        ok = atu_gzip(&l, arquivo, &tar) && atu_tar(&l, tar);
    } else if (arquivo.len >= 4 && atu_le32(arquivo.data) == 0x04034b50u) {
        ok = atu_zip(&l, arquivo);
    } else {
        return atu_falha(&l, S8("o pacote não é um tar.gz nem um zip"));
    }
    if (!ok) {
        return false;
    }
    if (l.total == 0) {
        return atu_falha(&l, S8("o pacote está vazio"));
    }
    *out = (Atu_Pacote) {.entradas = l.entradas, .total = l.total};
    return true;
}

bool atu_pacote_confere(Arena *arena, const Atu_Pacote *pacote, Str8 *error)
{
    ASSERT(arena != nullptr && pacote != nullptr && error != nullptr);
    Str8 somas = {0};
    bool tem_somas = false;
    u32 arquivos = 0;
    for (u32 i = 0; i < pacote->total; i++) {
        const Atu_Entrada *e = &pacote->entradas[i];
        if (e->pasta) {
            continue;
        }
        if (str8_equal(e->caminho, S8(ATU_SOMAS_NOME))) {
            somas = e->dados;
            tem_somas = true;
        } else {
            arquivos++;
        }
    }
    if (!tem_somas) {
        *error = S8("o pacote não traz o SHA256SUMS dos arquivos dele");
        return false;
    }
    u32 linhas = 0;
    u64 at = 0;
    Str8 line = {0};
    while (atu_next_line(somas, &at, &line)) {
        linhas += line.len > 0 ? 1u : 0u;
    }
    if (linhas != arquivos) {
        *error = S8("o SHA256SUMS do pacote não lista exatamente os arquivos dele");
        return false;
    }
    for (u32 i = 0; i < pacote->total; i++) {
        const Atu_Entrada *e = &pacote->entradas[i];
        if (e->pasta || str8_equal(e->caminho, S8(ATU_SOMAS_NOME))) {
            continue;
        }
        u8 esperado[SHA256_DIGEST_BYTES];
        u8 real[SHA256_DIGEST_BYTES];
        sha256_digest(e->dados, real);
        if (!atu_somas_resumo(somas, e->caminho, esperado) ||
            memcmp(esperado, real, SHA256_DIGEST_BYTES) != 0) {
            *error = str8_fmt(arena, "o arquivo %.*s do pacote não confere com o SHA256SUMS dele",
                              (int) e->caminho.len, (const char *) e->caminho.data);
            return false;
        }
    }
    return true;
}

bool atu_pacote_gravar(Arena *arena, const Atu_Pacote *pacote, Str8 destino, Str8 *error)
{
    ASSERT(arena != nullptr && pacote != nullptr && error != nullptr);
    FileInfo info = {0};
    if (!file_info(arena, destino, &info, error)) {
        return false;
    }
    if (info.kind != FILE_KIND_MISSING) {
        *error = S8("a pasta de preparo já existe");
        return false;
    }
    if (!file_make_dirs(arena, destino, error)) {
        return false;
    }
    for (u32 i = 0; i < pacote->total; i++) {
        const Atu_Entrada *e = &pacote->entradas[i];
        Str8 path = str8_path_join(arena, destino, e->caminho);
        if (e->pasta) {
            if (!file_make_dirs(arena, path, error)) {
                return false;
            }
            continue;
        }
        u64 slash = e->caminho.len;
        while (slash > 0 && e->caminho.data[slash - 1] != '/') {
            slash--;
        }
        if (slash > 0 &&
            !file_make_dirs(
                arena, str8_path_join(arena, destino, str8_prefix(e->caminho, slash - 1)), error)) {
            return false;
        }
        if (!file_write_atomic(arena, path, e->dados, error) ||
            (e->executavel && !file_set_executable(arena, path, error))) {
            return false;
        }
    }
    return true;
}
