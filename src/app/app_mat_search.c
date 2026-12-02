// app_mat_search.c — a busca "inteligente" da aba Materiais, toda em memória (os materiais já
// estão carregados; nada de rede nem de banco). docs/design-visual.md, "Materiais › Busca".
//
// Regras:
//  - Sem diferença de caixa nem de acento (utf8_fold: "licitacao" acha "Licitação").
//  - A consulta vira palavras; o material só aparece se CADA palavra casa com alguma palavra de
//    algum campo (título, descrição, canal ou domínio, matéria, assunto e tópico), em qualquer
//    ordem.
//  - Uma palavra casa como prefixo ("contrat" acha "contratação"); com 5 letras ou mais aceita
//    também um erro de digitação (uma letra trocada, a mais, a menos, ou duas vizinhas invertidas).
//  - A relevância soma, por palavra da consulta, o melhor campo vezes a força do casamento (palavra
//    inteira > prefixo > com erro); o título pesa mais que a descrição.

// Todas as palavras que um campo de 120 caracteres comporta (só as 8 primeiras contavam, e uma nona
// que restringia a busca era ignorada em silêncio).
#define APP_SEARCH_MAX_TERMS  60u
#define APP_SEARCH_MAX_WORD   48u // letras de uma palavra consideradas (o resto é ignorado)
#define APP_SEARCH_MAX_RANGES 24u
#define APP_SEARCH_TYPO_MIN   5u // letras para aceitar um erro de digitação

typedef struct App_SearchQuery {
    u32 count;
    u32 length[APP_SEARCH_MAX_TERMS];
    u32 letters[APP_SEARCH_MAX_TERMS][APP_SEARCH_MAX_WORD];
} App_SearchQuery;

// Um trecho de um campo (bytes) a realçar.
typedef struct App_SearchRange {
    u32 begin, end;
} App_SearchRange;

typedef struct App_SearchRanges {
    App_SearchRange range[APP_SEARCH_MAX_RANGES];
    u32 count;
} App_SearchRanges;

// Letra ou algarismo de uma palavra (depois do utf8_fold, o latim já é ASCII minúsculo).
static bool app_search_is_letter(u32 c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 0xC0u;
}

// Próxima palavra de `text` a partir de `*at`: as letras dobradas em `out` (até
// APP_SEARCH_MAX_WORD), o trecho em bytes. Devolve false no fim do texto.
static bool app_search_next_word(Str8 text, u64 *at, u32 *out, u32 *length, u64 *begin, u64 *end)
{
    u64 i = *at;
    while (i < text.len) {
        UTF8Decode d = utf8_decode(text.data + i, text.len - i);
        if (app_search_is_letter(utf8_fold(d.codepoint))) {
            break;
        }
        i += d.size;
    }
    if (i >= text.len) {
        *at = text.len;
        return false;
    }
    *begin = i;
    u32 n = 0;
    while (i < text.len) {
        UTF8Decode d = utf8_decode(text.data + i, text.len - i);
        u32 c = utf8_fold(d.codepoint);
        if (!app_search_is_letter(c)) {
            break;
        }
        if (n < APP_SEARCH_MAX_WORD) {
            out[n++] = c;
        }
        i += d.size;
    }
    *length = n;
    *end = i;
    *at = i;
    return true;
}

// A consulta em palavras (as primeiras APP_SEARCH_MAX_TERMS).
static App_SearchQuery app_search_parse(Str8 text)
{
    App_SearchQuery query = {0};
    u64 at = 0;
    u64 begin = 0;
    u64 end = 0;
    while (query.count < APP_SEARCH_MAX_TERMS &&
           app_search_next_word(text, &at, query.letters[query.count], &query.length[query.count],
                                &begin, &end)) {
        query.count++;
    }
    return query;
}

// a[0..la) e b[0..lb) diferem em no máximo um engano: uma letra trocada, a mais, a menos, ou duas
// vizinhas invertidas.
static bool app_search_one_edit(const u32 *a, u32 la, const u32 *b, u32 lb)
{
    if (la > lb + 1u || lb > la + 1u) {
        return false;
    }
    if (la == lb) {
        u32 first = 0;
        while (first < la && a[first] == b[first]) {
            first++;
        }
        if (first == la) {
            return true;
        }
        u32 tail = first + 1u;
        bool substitution = true;
        for (u32 i = tail; i < la; i++) {
            substitution = substitution && a[i] == b[i];
        }
        bool swap = first + 1u < la && a[first] == b[first + 1u] && a[first + 1u] == b[first];
        for (u32 i = first + 2u; swap && i < la; i++) {
            swap = a[i] == b[i];
        }
        return substitution || swap;
    }
    const u32 *longer = la > lb ? a : b;
    const u32 *shorter = la > lb ? b : a;
    u32 small = la > lb ? lb : la;
    u32 i = 0;
    while (i < small && longer[i] == shorter[i]) {
        i++;
    }
    for (; i < small; i++) {
        if (longer[i + 1u] != shorter[i]) {
            return false;
        }
    }
    return true;
}

// Casamento de uma palavra da consulta com uma palavra do texto: 3 inteira, 2 prefixo, 1 com um
// engano (só em palavras da consulta com APP_SEARCH_TYPO_MIN letras ou mais), 0 não casa.
// `*matched` é quantas letras da palavra do texto o casamento cobre.
static u32 app_search_match_word(const u32 *word, u32 word_len, const u32 *term, u32 term_len,
                                 u32 *matched)
{
    if (word_len >= term_len) {
        bool prefix = true;
        for (u32 i = 0; prefix && i < term_len; i++) {
            prefix = word[i] == term[i];
        }
        if (prefix) {
            *matched = term_len;
            return word_len == term_len ? 3u : 2u;
        }
    }
    if (term_len >= APP_SEARCH_TYPO_MIN) {
        // O engano pode estar no começo da palavra do texto que a consulta cobre (a consulta
        // tem o tamanho de um prefixo dela, com uma letra a mais ou a menos).
        for (u32 cover = term_len - 1u; cover <= term_len + 1u; cover++) {
            if (cover <= word_len && app_search_one_edit(word, cover, term, term_len)) {
                *matched = cover;
                return 1u;
            }
        }
    }
    return 0;
}

// O melhor casamento da palavra `term` em `field` (0 = nenhum).
static u32 app_search_field_term(Str8 field, const u32 *term, u32 term_len)
{
    u32 word[APP_SEARCH_MAX_WORD];
    u32 best = 0;
    u64 at = 0;
    u64 begin = 0;
    u64 end = 0;
    u32 length = 0;
    while (best < 3u && app_search_next_word(field, &at, word, &length, &begin, &end)) {
        u32 matched = 0;
        best = MAX(best, app_search_match_word(word, length, term, term_len, &matched));
    }
    return best;
}

// A relevância de um material: `fields[i]` com peso `weights[i]`. 0 = não aparece (alguma palavra
// da consulta não casa com nada); sem palavras na consulta, 0. As telas buscam pelo índice
// (abaixo), que dá a mesma conta sem dobrar os textos a cada tecla; esta é a definição que o
// teste compara com ele.
[[maybe_unused]] static u32 app_search_score(const App_SearchQuery *query, const Str8 *fields,
                                             const u32 *weights, u32 field_count)
{
    if (query->count == 0) {
        return 0;
    }
    u32 total = 0;
    for (u32 t = 0; t < query->count; t++) {
        u32 best = 0;
        for (u32 f = 0; f < field_count; f++) {
            best = MAX(best, weights[f] * app_search_field_term(fields[f], query->letters[t],
                                                                query->length[t]));
        }
        if (best == 0) {
            return 0;
        }
        total += best;
    }
    return total;
}

// Os trechos de `field` (bytes) que casam com alguma palavra da consulta: o prefixo coberto, ou a
// parte coberta quando há erro. Trechos vizinhos não são fundidos.
static App_SearchRanges app_search_ranges(const App_SearchQuery *query, Str8 field)
{
    App_SearchRanges ranges = {0};
    u32 word[APP_SEARCH_MAX_WORD];
    u64 at = 0;
    u64 begin = 0;
    u64 end = 0;
    u32 length = 0;
    while (ranges.count < APP_SEARCH_MAX_RANGES &&
           app_search_next_word(field, &at, word, &length, &begin, &end)) {
        u32 covered = 0;
        for (u32 t = 0; t < query->count; t++) {
            u32 matched = 0;
            if (app_search_match_word(word, length, query->letters[t], query->length[t], &matched) >
                0) {
                covered = MAX(covered, matched);
            }
        }
        if (covered == 0) {
            continue;
        }
        // `covered` letras da palavra (a palavra pode ter mais bytes que letras: acentos).
        u64 cut = begin;
        for (u32 n = 0; n < covered && cut < end; n++) {
            cut += utf8_decode(field.data + cut, field.len - cut).size;
        }
        ranges.range[ranges.count++] = (App_SearchRange) {(u32) begin, (u32) cut};
    }
    return ranges;
}

// ---- Índice: o vocabulário dobrado de muitos registros -----------------------------------------
//
// Dobrar e separar as palavras de todos os campos a cada tecla custava 77 ms com 30 mil materiais.
// O índice faz isso uma vez por carga: cada palavra dobrada fica uma vez só (o vocabulário), com
// os pares (registro, campo) em que aparece, e cada palavra da consulta percorre o vocabulário
// (milhares de palavras, não milhões de letras) e soma nos registros das que casam. A conta é a de
// app_search_score, registro a registro (o teste compara as duas): a melhor força de cada palavra
// da consulta em cada campo vezes o peso dele, e zero se alguma não casa com nada. Um texto igual a
// um já indexado (o caminho do edital, que se repete em todos os materiais de um tópico; o canal;
// o tipo) reaproveita as palavras dele, sem dobrar de novo.

#define APP_SEARCH_INDEX_FIELDS 8u // campos por registro (o par guarda registro × 8 + campo)

// Uma palavra do vocabulário durante a montagem.
typedef struct App_SearchWord {
    u32 start, length; // as letras, em App_SearchIndex.letters
    u32 hash;
    u32 last;  // o último par posto (o mesmo texto não repete o par)
    u32 posts; // quantos pares
} App_SearchWord;

// Um texto já indexado: as palavras dele em App_SearchIndex.text_words[first, first + count).
typedef struct App_SearchText {
    Str8 text;
    u64 hash;
    u32 first, count;
} App_SearchText;

typedef struct App_SearchIndex {
    Arena *arena; // o índice pronto (zerada a cada montagem)
    Arena *build; // os vetores da montagem; sai em app_search_index_end
    u32 record_count;
    u32 field_count;
    u32 weights[APP_SEARCH_INDEX_FIELDS];
    // Pronto: as letras da palavra w em letters[word_start[w], word_start[w + 1]) e os pares dela
    // em posts[post_start[w], post_start[w + 1]), na ordem dos registros.
    u32 word_count;
    u32 *word_start;
    u32 *letters;
    u32 *post_start;
    u32 *posts;
    // Montagem.
    App_SearchWord *words;
    u32 word_capacity;
    u32 letter_count, letter_capacity;
    u32 *table; // id da palavra + 1; 0 = vaga
    u32 table_size;
    App_SearchText *texts; // text.data nullptr = vaga
    u32 text_size, text_count;
    u32 *text_words;
    u32 text_word_count, text_word_capacity;
    u32 *raw; // os pares na ordem em que chegam: palavra, par
    u32 raw_count, raw_capacity;
} App_SearchIndex;

// Cresce `*items` (`*capacity` elementos de `size` bytes) para caber `need`, dobrando.
static void app_search_grow(Arena *arena, void **items, u32 *capacity, u32 need, u64 size)
{
    if (need <= *capacity) {
        return;
    }
    u32 grown = MAX(need, MAX(*capacity * 2u, 256u));
    void *fresh = arena_push_array(arena, size, grown, alignof(max_align_t));
    if (*capacity > 0) {
        memcpy(fresh, *items, size * *capacity);
    }
    *items = fresh;
    *capacity = grown;
}

// A tabela das palavras com `size` vagas (potência de 2), com as palavras que já existem.
static void app_search_rehash_words(App_SearchIndex *x, u32 size)
{
    x->table = PUSH_ARRAY(x->build, u32, size);
    x->table_size = size;
    for (u32 w = 0; w < x->word_count; w++) {
        u32 at = x->words[w].hash & (size - 1u);
        while (x->table[at] != 0) {
            at = (at + 1u) & (size - 1u);
        }
        x->table[at] = w + 1u;
    }
}

// A tabela dos textos com `size` vagas, com os que já existem.
static void app_search_rehash_texts(App_SearchIndex *x, u32 size)
{
    App_SearchText *old = x->texts;
    u32 old_size = x->text_size;
    x->texts = PUSH_ARRAY(x->build, App_SearchText, size);
    x->text_size = size;
    for (u32 i = 0; i < old_size; i++) {
        if (old[i].text.data != nullptr) {
            u32 at = (u32) old[i].hash & (size - 1u);
            while (x->texts[at].text.data != nullptr) {
                at = (at + 1u) & (size - 1u);
            }
            x->texts[at] = old[i];
        }
    }
}

// O id da palavra `letters` (`length` letras), criada se ainda não está no vocabulário.
static u32 app_search_index_word(App_SearchIndex *x, const u32 *letters, u32 length)
{
    u32 hash = (u32) hash_bytes(letters, sizeof(u32) * length, 0x766F6361ULL);
    u32 mask = x->table_size - 1u;
    u32 at = hash & mask;
    for (u32 slot = x->table[at]; slot != 0; slot = x->table[at]) {
        const App_SearchWord *w = &x->words[slot - 1u];
        if (w->hash == hash && w->length == length &&
            memcmp(x->letters + w->start, letters, sizeof(u32) * length) == 0) {
            return slot - 1u;
        }
        at = (at + 1u) & mask;
    }
    u32 id = x->word_count++;
    app_search_grow(x->build, (void **) &x->words, &x->word_capacity, x->word_count,
                    sizeof(App_SearchWord));
    app_search_grow(x->build, (void **) &x->letters, &x->letter_capacity, x->letter_count + length,
                    sizeof(u32));
    memcpy(x->letters + x->letter_count, letters, sizeof(u32) * length);
    x->words[id] = (App_SearchWord) {
        .start = x->letter_count, .length = length, .hash = hash, .last = UINT32_MAX};
    x->letter_count += length;
    x->table[at] = id + 1u;
    if (2u * x->word_count > x->table_size) {
        app_search_rehash_words(x, 2u * x->table_size);
    }
    return id;
}

// Começa um índice de `records` registros, com o peso de cada campo (até
// APP_SEARCH_INDEX_FIELDS, cada peso até 8), que fica pronto em `arena` (os textos indexados
// precisam valer enquanto o índice existir: ele guarda só as palavras dobradas).
static void app_search_index_begin(App_SearchIndex *x, Arena *arena, u32 records,
                                   const u32 *weights, u32 field_count)
{
    ASSERT(field_count >= 1 && field_count <= APP_SEARCH_INDEX_FIELDS);
    ASSERT(records <= UINT32_MAX / APP_SEARCH_INDEX_FIELDS);
    for (u32 f = 0; f < field_count; f++) {
        ASSERT(weights[f] >= 1 && weights[f] <= 8);
    }
    *x = (App_SearchIndex) {.arena = arena,
                            .build = arena_create(0),
                            .record_count = records,
                            .field_count = field_count};
    memcpy(x->weights, weights, sizeof(u32) * field_count);
    app_search_rehash_words(x, 1024u);
    app_search_rehash_texts(x, 1024u);
}

// As palavras de `text` no campo `field` do registro `record` (os registros em ordem crescente).
// `text` precisa valer até app_search_index_end.
static void app_search_index_add(App_SearchIndex *x, u32 record, u32 field, Str8 text)
{
    ASSERT(x->build != nullptr && record < x->record_count && field < x->field_count);
    if (text.len == 0) {
        return;
    }
    u64 hash = hash_str8(text, 0x74657874ULL);
    u32 mask = x->text_size - 1u;
    u32 at = (u32) hash & mask;
    while (x->texts[at].text.data != nullptr &&
           !(x->texts[at].hash == hash && str8_equal(x->texts[at].text, text))) {
        at = (at + 1u) & mask;
    }
    if (x->texts[at].text.data == nullptr) {
        // Texto novo: as palavras, dobradas uma vez só.
        App_SearchText seen = {.text = text, .hash = hash, .first = x->text_word_count};
        u32 letters[APP_SEARCH_MAX_WORD];
        u32 length = 0;
        u64 cursor = 0;
        u64 begin = 0;
        u64 end = 0;
        while (app_search_next_word(text, &cursor, letters, &length, &begin, &end)) {
            u32 w = app_search_index_word(x, letters, length);
            app_search_grow(x->build, (void **) &x->text_words, &x->text_word_capacity,
                            x->text_word_count + 1u, sizeof(u32));
            x->text_words[x->text_word_count++] = w;
        }
        seen.count = x->text_word_count - seen.first;
        x->texts[at] = seen;
        if (2u * ++x->text_count > x->text_size) {
            app_search_rehash_texts(x, 2u * x->text_size);
            mask = x->text_size - 1u;
            at = (u32) hash & mask;
            while (!(x->texts[at].hash == hash && str8_equal(x->texts[at].text, text))) {
                at = (at + 1u) & mask;
            }
        }
    }
    const App_SearchText *seen = &x->texts[at];
    u32 code = record * APP_SEARCH_INDEX_FIELDS + field;
    for (u32 i = 0; i < seen->count; i++) {
        App_SearchWord *w = &x->words[x->text_words[seen->first + i]];
        if (w->last == code) {
            continue; // a palavra repetida no mesmo campo do mesmo registro
        }
        w->last = code;
        w->posts++;
        app_search_grow(x->build, (void **) &x->raw, &x->raw_capacity, 2u * (x->raw_count + 1u),
                        sizeof(u32));
        x->raw[(u64) 2u * x->raw_count] = x->text_words[seen->first + i];
        x->raw[(u64) 2u * x->raw_count + 1u] = code;
        x->raw_count++;
    }
}

// Termina a montagem: o vocabulário e os pares de cada palavra (na ordem dos registros) vão para
// a arena do índice, e a da montagem sai.
static void app_search_index_end(App_SearchIndex *x)
{
    ASSERT(x->build != nullptr);
    u32 words = x->word_count;
    // As letras já estão na ordem das palavras (cada uma entrou no fim ao ser criada).
    u32 *letters = PUSH_ARRAY_NO_ZERO(x->arena, u32, MAX(x->letter_count, 1u));
    if (x->letter_count > 0) {
        memcpy(letters, x->letters, sizeof(u32) * x->letter_count);
    }
    x->letters = letters;
    x->word_start = PUSH_ARRAY_NO_ZERO(x->arena, u32, words + 1u);
    x->post_start = PUSH_ARRAY_NO_ZERO(x->arena, u32, words + 1u);
    u32 *fill = PUSH_ARRAY_NO_ZERO(x->build, u32, words + 1u);
    u32 posts = 0;
    for (u32 w = 0; w < words; w++) {
        x->word_start[w] = x->words[w].start;
        x->post_start[w] = posts;
        fill[w] = posts;
        posts += x->words[w].posts;
    }
    x->word_start[words] = x->letter_count;
    x->post_start[words] = posts;
    // Os pares de cada palavra juntos, na ordem em que chegaram (a dos registros).
    x->posts = PUSH_ARRAY_NO_ZERO(x->arena, u32, MAX(posts, 1u));
    for (u32 i = 0; i < x->raw_count; i++) {
        x->posts[fill[x->raw[(u64) 2u * i]]++] = x->raw[(u64) 2u * i + 1u];
    }
    arena_destroy(x->build);
    x->build = nullptr;
    x->words = nullptr;
    x->table = nullptr;
    x->texts = nullptr;
    x->text_words = nullptr;
    x->raw = nullptr;
}

// A relevância de cada registro para `query` em `scores` (record_count deles; 0 = não aparece),
// com `best` de rascunho (record_count também). Devolve quantos registros aparecem. Sem palavras
// na consulta, nenhum.
static u32 app_search_index_score(const App_SearchIndex *x, const App_SearchQuery *query,
                                  u32 *scores, u32 *best)
{
    ASSERT(x->build == nullptr && "índice ainda em montagem");
    u32 records = x->record_count;
    memset(scores, 0, sizeof(u32) * records);
    if (query->count == 0 || records == 0) {
        return 0;
    }
    for (u32 t = 0; t < query->count; t++) {
        memset(best, 0, sizeof(u32) * records);
        for (u32 w = 0; w < x->word_count; w++) {
            u32 matched = 0;
            u32 strength = app_search_match_word(x->letters + x->word_start[w],
                                                 x->word_start[w + 1u] - x->word_start[w],
                                                 query->letters[t], query->length[t], &matched);
            for (u32 p = x->post_start[w]; strength > 0 && p < x->post_start[w + 1u]; p++) {
                u32 code = x->posts[p];
                u32 record = code / APP_SEARCH_INDEX_FIELDS;
                u32 value = x->weights[code % APP_SEARCH_INDEX_FIELDS] * strength;
                best[record] = MAX(best[record], value);
            }
        }
        // Cada palavra da consulta precisa casar com alguma do registro.
        for (u32 r = 0; r < records; r++) {
            scores[r] = (t == 0 || scores[r] > 0) && best[r] > 0 ? scores[r] + best[r] : 0;
        }
    }
    u32 count = 0;
    for (u32 r = 0; r < records; r++) {
        count += scores[r] > 0 ? 1u : 0u;
    }
    return count;
}

// Os registros que aparecem (scores > 0) por relevância, a maior primeiro, e na ordem deles no
// empate, em `order` (que cabe `count` deles), com `counts` de rascunho (APP_SEARCH_SCORE_MAX + 1).
// Contagem por relevância: estável, e sem o custo quadrático da inserção com milhares de achados.
#define APP_SEARCH_SCORE_MAX \
    (APP_SEARCH_MAX_TERMS * 3u * 8u) // 3 = palavra inteira; 8 = o maior peso
static void app_search_rank(const u32 *scores, u32 records, u32 *order, u32 *counts)
{
    memset(counts, 0, sizeof(u32) * (APP_SEARCH_SCORE_MAX + 1u));
    for (u32 r = 0; r < records; r++) {
        counts[MIN(scores[r], APP_SEARCH_SCORE_MAX)]++;
    }
    // A posição do primeiro de cada relevância, da maior para a menor (o zero fica de fora).
    u32 at = 0;
    for (u32 s = APP_SEARCH_SCORE_MAX; s > 0; s--) {
        u32 n = counts[s];
        counts[s] = at;
        at += n;
    }
    for (u32 r = 0; r < records; r++) {
        u32 s = MIN(scores[r], APP_SEARCH_SCORE_MAX);
        if (s > 0) {
            order[counts[s]++] = r;
        }
    }
}

// ---- O realce (as listas de Materiais e de Notas) ----------------------------------------------

// Um texto de uma linha com os trechos que casaram sobre um fundo suave de sálvia (`info`) (o texto
// continua na cor dele: o realce não muda o contraste). A linha de base é a de app_text_box.
static void app_search_hl_text(App *app, Str8 text, const UI_TextStyle *style, f32 x, f32 baseline,
                               f32 width, const App_SearchQuery *query)
{
    if (width <= 0.0f) {
        return;
    }
    App_SearchRanges ranges = app_search_ranges(query, text);
    f32 cap = app_cap(app, style);
    // O texto que não cabe sai cortado com "…": o realce para antes dele.
    f32 room = app_measure(style, text) > width ? width - app_measure(style, S8("…")) : width;
    for (u32 r = 0; r < ranges.count; r++) {
        Str8 before = str8_prefix(text, ranges.range[r].begin);
        Str8 hit = str8_substr(text, ranges.range[r].begin, ranges.range[r].end);
        f32 left = app_measure(style, before);
        if (left >= room) {
            break;
        }
        f32 w = MIN(app_measure(style, hit), room - left);
        app_rect(app, x + left - 1.0f, baseline - cap - 3.0f, w + 2.0f, cap + 7.0f,
                 app_alpha(app->theme->info, app->theme->dark ? 0.26f : 0.20f), 3.0f);
    }
    app_text_box(app, text, style, x, baseline, width, UI_ALIGN_START);
}

// `text` em até `lines` linhas de `line` dp (a primeira com a base em `baseline`), quebrado por
// palavra e com o realce em cada linha (as palavras não se partem na quebra); a última com o resto,
// cortado com "…".
static void app_search_hl_lines(App *app, Str8 text, const UI_TextStyle *style, f32 line, u32 lines,
                                f32 x, f32 baseline, f32 width, const App_SearchQuery *query)
{
    App_Lines wrapped = app_wrap(style, text, width);
    u64 used = 0;
    for (u32 k = 0; k + 1u < lines && k < wrapped.count; k++) {
        app_search_hl_text(app, wrapped.line[k], style, x, baseline + line * (f32) k, width, query);
        used = (u64) (wrapped.line[k].data + wrapped.line[k].len - text.data);
    }
    UI_TextStyle last = *style;
    last.ellipsis = true;
    app_search_hl_text(app, str8_trim(str8_skip(text, used)), &last, x,
                       baseline + line * (f32) (lines - 1u), width, query);
}
