// base_string.h — strings, UTF-8 e hash.
//
// Strings são fatias (ponteiro + tamanho em bytes), sempre UTF-8, sem terminador '\0'
// obrigatório. Funções que devolvem strings novas alocam na arena recebida; as demais
// apenas recortam a fatia original (sem copiar).

#ifndef BASE_STRING_H
#define BASE_STRING_H

typedef struct Str8 {
    const u8 *data;
    u64 len;
} Str8;

// Apenas para literais: S8("texto"). A concatenação com "" recusa qualquer outra coisa.
#define S8(literal) ((Str8) {(const u8 *) ("" literal ""), sizeof(literal) - 1})

static inline Str8 str8(const u8 *data, u64 len) { return (Str8) {data, len}; }
Str8 str8_cstr(const char *cstr); // nullptr vira string vazia

bool str8_equal(Str8 a, Str8 b);
bool str8_starts_with(Str8 s, Str8 prefix);
bool str8_ends_with(Str8 s, Str8 suffix);

// Recortes com limites saturados (nunca leem fora da string).
Str8 str8_substr(Str8 s, u64 begin, u64 end);
Str8 str8_prefix(Str8 s, u64 len);
Str8 str8_skip(Str8 s, u64 count);
Str8 str8_chop(Str8 s, u64 count); // remove `count` bytes do fim
Str8 str8_trim(Str8 s);            // remove espaço ASCII (' ', \t, \r, \n, \v, \f) das pontas

// Índice da primeira ocorrência de `needle` a partir de `start`; s.len se não houver.
u64 str8_find(Str8 s, Str8 needle, u64 start);

// `dir` e `name` juntos com o separador que `dir` já usa (a última / ou \ dele; sem nenhuma, a /),
// que vale também para as / de `name`: "C:\dados" + "brain/memoria" vira "C:\dados\brain\memoria".
// Os caminhos que alguém lê (a saída da ferramenta, o texto do agente, o log) saem com um separador
// só, como os do sistema. `dir` vazio devolve uma cópia de `name`.
Str8 str8_path_join(Arena *arena, Str8 dir, Str8 name);

// Cópia com um '\0' extra depois do último byte (não contado em len), útil para APIs em C.
Str8 str8_copy(Arena *arena, Str8 s);
const char *str8_to_cstr(Arena *arena, Str8 s);

// O texto formatado, na arena. `%.*s` para no primeiro byte nulo (é o printf): dado binário vai
// por Str8List (str8_list_join), nunca por aqui.
BASE_PRINTF_FORMAT(2, 3) Str8 str8_fmt(Arena *arena, const char *fmt, ...);
BASE_PRINTF_FORMAT(2, 0) Str8 str8_fmtv(Arena *arena, const char *fmt, va_list args);

// Conversões estritas: a string inteira precisa ser um número válido, sem espaços.
bool str8_to_i64(Str8 s, i64 *out); // decimal com sinal opcional; falha em estouro
bool str8_to_f64(Str8 s, f64 *out); // notação decimal; usa o locale "C" (o programa nunca o muda)

// ---- Lista de strings -----------------------------------------------------------

typedef struct Str8Node {
    struct Str8Node *next;
    Str8 string;
} Str8Node;

typedef struct Str8List {
    Str8Node *first;
    Str8Node *last;
    u64 count;
    u64 total_len;
} Str8List;

void str8_list_push(Arena *arena, Str8List *list, Str8 s);
Str8 str8_list_join(Arena *arena, const Str8List *list, Str8 separator);

// ---- UTF-8 ------------------------------------------------------------------------

#define UTF8_REPLACEMENT_CHAR 0xFFFDu
#define UTF8_MAX_CODEPOINT    0x10FFFFu

typedef struct UTF8Decode {
    u32 codepoint; // U+FFFD para sequências inválidas
    u32 size;      // bytes consumidos; sempre >= 1 quando len >= 1
} UTF8Decode;

// Decodifica o codepoint no início de [data, data + len). len precisa ser >= 1.
// Sequências inválidas (bytes de continuação soltos, formas longas demais, surrogates,
// valores acima de U+10FFFF, sequências truncadas) produzem U+FFFD consumindo a maior
// subparte válida, conforme a recomendação do Unicode (seção 3.9, "maximal subpart").
UTF8Decode utf8_decode(const u8 *data, u64 len);

// Escreve 1 a 4 bytes em `out` e devolve quantos. Codepoints inválidos viram U+FFFD.
u32 utf8_encode(u32 codepoint, u8 out[static 4]);

bool utf8_is_valid(Str8 s);

// `s` em UTF-8 válido: cada sequência inválida (um byte de outra codificação, um surrogate, um
// caractere cortado) vira U+FFFD, como no utf8_decode. Sem nada inválido, volta `s` sem cópia.
Str8 str8_utf8_repair(Arena *arena, Str8 s);

// O maior começo de `s` com até `max` bytes que não parte um caractere (para cortar um texto para
// um log, uma mensagem, um campo com limite em bytes); `s` inteira se cabe.
Str8 str8_clip(Str8 s, u64 max);

// O ponto de código sem caixa nem acento, para buscas: letras latinas (ASCII, Latin-1 e Latin
// Extended-A) viram a letra ASCII minúscula de base ("Ç" → 'c', "Ã" → 'a', "Ł" → 'l'); o resto
// fica como está.
u32 utf8_fold(u32 codepoint);

// Primeira ocorrência de `needle` em `haystack` comparando pontos de código por utf8_fold
// ("Licitação" contém "LICITACAO"). true com [*begin, *end) em bytes de `haystack` (num começo de
// caractere); false se não há (ou se `needle` é vazia).
bool str8_find_folded(Str8 haystack, Str8 needle, u64 *begin, u64 *end);

// O texto com os acentos decompostos compostos: uma letra ASCII seguida de um acento combinante
// (U+0300–U+036F, o NFD que o macOS, a cópia de um PDF e alguns editores gravam) vira a letra
// pronta, como no NFC ("a" + U+0303 → "ã"); a fonte não põe o acento solto sobre a letra, e a busca
// e as contagens de caracteres contam a letra pronta. O resto fica como está, bytes inválidos
// inclusive; `s` sem acento combinante volta sem cópia. O texto composto nunca é maior.
// shortcut: compõe só o que tem letra pronta no Latin-1 e no Latin Extended-A (o português e as
// línguas da Europa ocidental) e um acento por letra; o NFC inteiro (as outras escritas, a ordem
// de dois acentos) se aparecer texto assim decomposto.
Str8 str8_compose(Arena *arena, Str8 s);

// A letra pronta da letra ASCII `base` com o acento combinante `mark` (U+0300–U+036F), a mesma
// regra de str8_compose; 0 se não há.
u32 utf8_compose(u32 base, u32 mark);

// ---- Hash ---------------------------------------------------------------------------
// Não criptográfico: identidade de nós de UI e chaves de cache.

u64 hash_bytes(const void *data, u64 len, u64 seed);
static inline u64 hash_str8(Str8 s, u64 seed) { return hash_bytes(s.data, s.len, seed); }

// Mistura de 64 bits (finalizador do splitmix64): bijetora, boa avalanche.
static inline u64 hash_u64(u64 x)
{
    x ^= x >> 30u;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27u;
    x *= 0x94D049BB133111EBull;
    x ^= x >> 31u;
    return x;
}

#endif // BASE_STRING_H
