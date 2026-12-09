// atualizacao_instalacao.c — a instalação do Windows (ver atualizacao.h, "A instalação do
// Windows"): a troca de versão pelos nomes, o desfazer, a limpeza, a desinstalação e o pacote no
// fim do instalador. Incluído por atualizacao.c.

// Apaga `path` e tudo dentro dele (até 16 níveis: a árvore é nossa, de um pacote).
static bool atu_apagar_arvore(Arena *arena, Str8 path, u32 depth)
{
    FileInfo info = {0};
    Str8 error = {0};
    if (!file_info(arena, path, &info, &error) || info.kind == FILE_KIND_MISSING) {
        return info.kind == FILE_KIND_MISSING;
    }
    if (info.kind != FILE_KIND_DIRECTORY) {
        return file_delete(arena, path, &error);
    }
    if (depth > 16) {
        return false;
    }
    Str8List names = {0};
    if (!file_list_dir(arena, path, &names, &error)) {
        return false;
    }
    bool ok = true;
    for (Str8Node *n = names.first; n != nullptr; n = n->next) {
        ok = atu_apagar_arvore(arena, str8_path_join(arena, path, n->string), depth + 1) && ok;
    }
    return file_remove_dir(arena, path, &error) && ok;
}

bool atu_apagar_pasta(Arena *arena, Str8 pasta) { return atu_apagar_arvore(arena, pasta, 0); }

static bool atu_existe(Arena *arena, Str8 path)
{
    FileInfo info = {0};
    Str8 error = {0};
    return file_info(arena, path, &info, &error) && info.kind == FILE_KIND_REGULAR;
}

static bool atu_lista_tem(const Str8List *list, Str8 s)
{
    for (const Str8Node *n = list->first; n != nullptr; n = n->next) {
        if (str8_equal(n->string, s)) {
            return true;
        }
    }
    return false;
}

// `a` e o que só `b` tem.
static Str8List atu_uniao(Arena *arena, const Str8List *a, const Str8List *b)
{
    Str8List all = {0};
    for (const Str8Node *n = a->first; n != nullptr; n = n->next) {
        str8_list_push(arena, &all, n->string);
    }
    for (const Str8Node *n = b->first; n != nullptr; n = n->next) {
        if (!atu_lista_tem(a, n->string)) {
            str8_list_push(arena, &all, n->string);
        }
    }
    return all;
}

// "<path>.anterior", ou o k-ésimo nome de uma sobra em uso ("<path>.anterior-k", k de 1 a
// ATU_SOBRAS_MAX).
#define ATU_SOBRAS_MAX 4u
static Str8 atu_guardado(Arena *arena, Str8 path, u32 k)
{
    return k == 0 ? str8_fmt(arena, "%.*s" ATU_ANTERIOR, (int) path.len, (const char *) path.data)
                  : str8_fmt(arena, "%.*s" ATU_ANTERIOR "-%u", (int) path.len,
                             (const char *) path.data, k);
}

Str8List atu_instalados(Arena *arena, Str8 pasta)
{
    Str8List list = {0};
    Str8 sums = {0};
    Str8 error = {0};
    Str8 path = str8_path_join(arena, pasta, S8(ATU_SOMAS_NOME));
    if (!atu_existe(arena, path) || !file_read_all(arena, path, MB(4), &sums, &error)) {
        return list;
    }
    u64 at = 0;
    Str8 line = {0};
    while (atu_next_line(sums, &at, &line)) {
        // Só um nome que o pacote aceitaria: um SHA256SUMS mexido não leva a apagar fora da pasta.
        Str8 name =
            line.len > SHA256_HEX_BYTES + 2 ? str8_skip(line, SHA256_HEX_BYTES + 2) : (Str8) {0};
        if (name.len > 0 && atu_caminho_valido(name) && !atu_lista_tem(&list, name)) {
            str8_list_push(arena, &list, name);
        }
    }
    str8_list_push(arena, &list, S8(ATU_SOMAS_NOME));
    return list;
}

Str8List atu_pacote_arquivos(Arena *arena, const Atu_Pacote *pacote)
{
    Str8List list = {0};
    for (u32 i = 0; i < pacote->total; i++) {
        if (!pacote->entradas[i].pasta) {
            str8_list_push(arena, &list, pacote->entradas[i].caminho);
        }
    }
    return list;
}

bool atu_trocar(Arena *arena, Str8 preparo, Str8 pasta, const Str8List *antes,
                const Str8List *depois, Str8 *error)
{
    Str8List all = atu_uniao(arena, depois, antes);
    // As sobras de uma troca de antes saem primeiro: o desfazer desta não pode confundi-las com o
    // que ela guardou. Uma em uso (a ferramenta dos agentes de uma versão velha, aberta por uma IA)
    // não sai; ela muda de nome, que um programa aberto deixa.
    for (const Str8Node *n = all.first; n != nullptr; n = n->next) {
        Str8 path = str8_path_join(arena, pasta, n->string);
        Str8 saved = atu_guardado(arena, path, 0);
        if (!atu_existe(arena, saved) || file_delete(arena, saved, error)) {
            continue;
        }
        bool moved = false;
        for (u32 k = 1; k <= ATU_SOBRAS_MAX && !moved; k++) {
            Str8 other = atu_guardado(arena, path, k);
            moved = !atu_existe(arena, other) && file_rename(arena, saved, other, error);
        }
        if (!moved) {
            *error = str8_fmt(arena, "a sobra de uma troca anterior não sai (%.*s)",
                              (int) saved.len, (const char *) saved.data);
            return false;
        }
    }
    for (const Str8Node *n = all.first; n != nullptr; n = n->next) {
        Str8 path = str8_path_join(arena, pasta, n->string);
        if (atu_existe(arena, path) &&
            !file_rename(arena, path, atu_guardado(arena, path, 0), error)) {
            return false;
        }
    }
    for (const Str8Node *n = depois->first; n != nullptr; n = n->next) {
        Str8 rel = n->string;
        u64 slash = rel.len;
        while (slash > 0 && rel.data[slash - 1] != '/') {
            slash--;
        }
        if ((slash > 0 &&
             !file_make_dirs(arena, str8_path_join(arena, pasta, str8_prefix(rel, slash - 1)),
                             error)) ||
            !file_copy(arena, str8_path_join(arena, preparo, rel),
                       str8_path_join(arena, pasta, rel), error)) {
            return false;
        }
    }
    return true;
}

bool atu_destrocar(Arena *arena, Str8 pasta, const Str8List *antes, const Str8List *depois,
                   Str8 *error)
{
    bool ok = true;
    Str8List all = atu_uniao(arena, depois, antes);
    for (const Str8Node *n = all.first; n != nullptr; n = n->next) {
        Str8 path = str8_path_join(arena, pasta, n->string);
        Str8 saved = atu_guardado(arena, path, 0);
        if (atu_existe(arena, saved)) {
            ok = file_rename(arena, saved, path, error) && ok;
        } else if (!atu_lista_tem(antes, n->string)) {
            ok = file_delete(arena, path, error) && ok;
        }
    }
    return ok;
}

void atu_troca_limpar(Arena *arena, Str8 pasta, const Str8List *caminhos)
{
    for (const Str8Node *n = caminhos->first; n != nullptr; n = n->next) {
        Str8 path = str8_path_join(arena, pasta, n->string);
        for (u32 k = 0; k <= ATU_SOBRAS_MAX; k++) {
            Str8 saved = atu_guardado(arena, path, k);
            Str8 error = {0};
            if (atu_existe(arena, saved)) {
                (void) file_delete(arena, saved, &error); // em uso, sai na próxima troca
            }
        }
    }
}

bool atu_instalar(Arena *arena, const Atu_Pacote *pacote, Str8 pasta, Str8 preparo, Str8 *error)
{
    ASSERT(arena != nullptr && pacote != nullptr && error != nullptr);
    if (!atu_apagar_pasta(arena, preparo) || !atu_pacote_gravar(arena, pacote, preparo, error)) {
        if (error->len == 0) {
            *error = S8("a pasta de preparo de antes não sai");
        }
        (void) atu_apagar_pasta(arena, preparo);
        return false;
    }
    Str8List antes = atu_instalados(arena, pasta);
    Str8List depois = atu_pacote_arquivos(arena, pacote);
    bool ok = file_make_dirs(arena, pasta, error) &&
              atu_trocar(arena, preparo, pasta, &antes, &depois, error);
    if (ok) {
        Str8List all = atu_uniao(arena, &depois, &antes);
        atu_troca_limpar(arena, pasta, &all);
    } else {
        Str8 undo = {0};
        if (!atu_destrocar(arena, pasta, &antes, &depois, &undo)) {
            LOG_WARN("instalação: o desfazer não voltou tudo: %.*s", (int) undo.len,
                     (const char *) undo.data);
        }
    }
    (void) atu_apagar_pasta(arena, preparo);
    return ok;
}

bool atu_desinstalar(Arena *arena, Str8 pasta, Str8 manter, Str8 *error)
{
    ASSERT(arena != nullptr && error != nullptr);
    Str8List files = atu_instalados(arena, pasta);
    if (files.first == nullptr) {
        *error = S8("a pasta não tem uma instalação do MentorIA (falta o SHA256SUMS)");
        return false;
    }
    // O SHA256SUMS sai por último: até lá, uma desinstalação interrompida pode ser repetida.
    bool ok = true;
    Str8List dirs = {0};
    for (const Str8Node *n = files.first; n != nullptr; n = n->next) {
        Str8 rel = n->string;
        Str8 path = str8_path_join(arena, pasta, rel);
        for (u32 k = 0; k <= ATU_SOBRAS_MAX; k++) {
            Str8 saved = atu_guardado(arena, path, k);
            if (atu_existe(arena, saved)) {
                ok = file_delete(arena, saved, error) && ok;
            }
        }
        if (!str8_equal(rel, manter) && !str8_equal(rel, S8(ATU_SOMAS_NOME))) {
            ok = file_delete(arena, path, error) && ok;
        }
        for (u64 slash = rel.len; slash > 0; slash--) {
            if (rel.data[slash - 1] == '/' && !atu_lista_tem(&dirs, str8_prefix(rel, slash - 1))) {
                str8_list_push(arena, &dirs, str8_prefix(rel, slash - 1));
            }
        }
    }
    if (!ok) {
        return false;
    }
    if (!file_delete(arena, str8_path_join(arena, pasta, S8(ATU_SOMAS_NOME)), error)) {
        return false;
    }
    // As pastas do pacote que ficaram vazias, das mais fundas para cima (as com algo que não é do
    // pacote ficam, como a própria pasta da instalação).
    for (u32 depth = 16; depth > 0; depth--) {
        for (const Str8Node *n = dirs.first; n != nullptr; n = n->next) {
            u32 slashes = 1;
            for (u64 i = 0; i < n->string.len; i++) {
                slashes += n->string.data[i] == '/';
            }
            Str8 ignore = {0};
            if (slashes == depth) {
                (void) file_remove_dir(arena, str8_path_join(arena, pasta, n->string), &ignore);
            }
        }
    }
    Str8 ignore = {0};
    (void) file_remove_dir(arena, pasta, &ignore);
    return true;
}

// ---- O pacote no fim do instalador ------------------------------------------------------------

#define ATU_RODAPE_MAGIA "MentorIA-pacote!" // 16 bytes

bool atu_instalador_pacote(Str8 programa, Str8 *pacote, Atu_Versao *versao)
{
    ASSERT(pacote != nullptr && versao != nullptr);
    if (programa.len < ATU_RODAPE_BYTES) {
        return false;
    }
    const u8 *tail = programa.data + programa.len - ATU_RODAPE_BYTES;
    if (memcmp(tail + 24, ATU_RODAPE_MAGIA, 16) != 0) {
        return false;
    }
    u64 size = 0;
    for (u32 k = 0; k < 8; k++) {
        size |= (u64) tail[16 + k] << (8u * k);
    }
    u64 text = 0;
    while (text < 16 && tail[text] != 0) {
        text++;
    }
    u64 room = programa.len - ATU_RODAPE_BYTES;
    if (size == 0 || size > ATU_PACOTE_MAX || size > room ||
        !atu_versao_ler(str8(tail, text), versao)) {
        return false;
    }
    *pacote = str8_substr(programa, room - size, room);
    return true;
}
