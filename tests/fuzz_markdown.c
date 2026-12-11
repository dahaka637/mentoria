// fuzz_markdown.c — fuzzer de cobertura do módulo markdown, com o libFuzzer do Clang sob
// AddressSanitizer e UBSan: ./build.sh fuzz markdown [segundos].
//
// Entrada: um byte de opções (bit 0: MD_GFM; bit 1: MD_EXTENSOES) e o resto é o texto. Os
// sanitizers acusam leitura fora dos limites, estouro e comportamento indefinido; o alvo confere
// ainda os contratos de markdown.h: todo intervalo cabe na origem e no do pai, irmãos não se
// sobrepõem, todo texto da árvore é UTF-8 válido, a profundidade fica no limite e, com
// MD_EXTENSOES, não sobra HTML cru.

#include "base/base.h"
#include "base/base.c"
#include "markdown/markdown.c"

static Arena *fuzz_arena;

static void fuzz_check_text(Str8 s) { ASSERT(utf8_is_valid(s)); }

// A assinatura e a ligação externa são as que o libFuzzer chama.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const u8 *data, size_t size);

int LLVMFuzzerTestOneInput(const u8 *data, size_t size)
{
    if (fuzz_arena == nullptr) {
        fuzz_arena = arena_create(MB(4));
    }
    if (size == 0) {
        return 0;
    }
    Md_Options options = data[0] & (MD_GFM | MD_EXTENSOES);
    u64 pos = arena_pos(fuzz_arena);
    Md_Document doc = md_parse(fuzz_arena, str8(data + 1, size - 1), options);
    ASSERT(doc.root != nullptr && doc.error.len == 0);
    ASSERT(utf8_is_valid(doc.source));
    u32 depth = 0;
    Md_Walk walk = md_walk_begin(doc.root);
    while (md_walk_next(&walk)) {
        Md_Node *n = walk.node;
        if (!walk.entering) {
            depth--;
            continue;
        }
        depth++;
        // Documento, contêineres, o bloco folha (ou tabela, linha e célula) e os níveis inline.
        ASSERT(depth <= 1 + MD_MAX_NESTING + 3 + MD_MAX_INLINE_NESTING);
        ASSERT(n->begin <= n->end && n->end <= doc.source.len);
        if (n->parent != nullptr) {
            ASSERT(n->begin >= n->parent->begin && n->end <= n->parent->end);
        }
        // Irmãos não se sobrepõem (as notas de rodapé vão para o fim, fora da ordem do texto).
        if (n->prev != nullptr && n->type != MD_FOOTNOTE_DEF) {
            ASSERT(n->prev->end <= n->begin);
        }
        fuzz_check_text(n->text);
        if (n->type == MD_LINK || n->type == MD_IMAGE) {
            fuzz_check_text(n->link.url);
            fuzz_check_text(n->link.title);
        }
        if (n->type == MD_CODE_BLOCK) {
            fuzz_check_text(n->code.info);
        }
        if (n->type == MD_CLOZE) {
            ASSERT(n->text.len > 0 && n->first == nullptr);
            fuzz_check_text(n->cloze.hint);
        }
        if ((options & MD_EXTENSOES) != 0) {
            ASSERT(n->type != MD_HTML_BLOCK && n->type != MD_HTML_INLINE);
        }
        if (n->type == MD_FOOTNOTE_REF) {
            ASSERT(n->footnote_ref.def != nullptr && n->footnote_ref.number >= 1);
        }
    }
    arena_pop_to(fuzz_arena, pos);
    return 0;
}
