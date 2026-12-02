// ui_field.c — campos de texto (ver ui.h, "Campos de texto"): a edição de um UI_TextEdit
// (inserir, apagar e andar por caractere UTF-8 inteiro ou por palavra, seleção, desfazer de um
// nível), os eventos do nó com foco (guardados em ui_begin, consumidos aqui na construção, em
// ordem), ui_text_field e o desenho da seleção, da composição do IME e do cursor.
//
// O mouse é resolvido com a geometria do quadro anterior (o retângulo do nó do texto e a quebra
// de linhas naquela largura), como o resto da interação; o texto é shapeado de novo só quando um
// evento precisa dele. O cursor pisca enquanto há teclas recentes e para aceso depois de
// UI_CARET_STEADY_US: parado, o campo não pede quadro nenhum.

// ---- UTF-8 no texto do campo --------------------------------------------------------------
// O texto de um UI_TextEdit é sempre UTF-8 válido (tudo o que entra passa por
// ui_edit_sanitize), então andar de caractere em caractere é pular bytes de continuação.

static bool ui_utf8_is_continuation(u8 byte) { return (byte & 0xC0u) == 0x80u; }

static u32 ui_utf8_next(const u8 *data, u32 len, u32 pos)
{
    if (pos >= len) {
        return len;
    }
    pos++;
    while (pos < len && ui_utf8_is_continuation(data[pos])) {
        pos++;
    }
    return pos;
}

static u32 ui_utf8_prev(const u8 *data, u32 pos)
{
    if (pos == 0) {
        return 0;
    }
    pos--;
    while (pos > 0 && ui_utf8_is_continuation(data[pos])) {
        pos--;
    }
    return pos;
}

// Um índice guardado (o texto pode ter mudado por baixo dele) levado à fronteira de caractere:
// `floor`, ao começo do caractere em que cai; senão, ao fim dele.
static u32 ui_utf8_snap(const u8 *data, u32 len, u32 pos, bool floor)
{
    pos = MIN(pos, len);
    while (pos > 0 && pos < len && ui_utf8_is_continuation(data[pos])) {
        pos = floor ? pos - 1u : pos + 1u;
    }
    return pos;
}

// Pontos de código em [data, data + len).
static u32 ui_utf8_count(const u8 *data, u32 len)
{
    u32 count = 0;
    for (u32 i = 0; i < len; i++) {
        count += ui_utf8_is_continuation(data[i]) ? 0u : 1u;
    }
    return count;
}

static u32 ui_utf8_at(const u8 *data, u32 len, u32 pos)
{
    return pos < len ? utf8_decode(data + pos, len - pos).codepoint : 0;
}

// ---- Palavras -----------------------------------------------------------------------------
// Ctrl+←/→, Ctrl+Backspace/Delete e o duplo clique andam por trechos da mesma classe: espaços,
// pontuação ou palavra (letras, algarismos e o resto). Um '\n' conta como espaço para andar, mas
// o duplo clique não o atravessa.

typedef enum : u8 {
    UI_CHAR_SPACE,
    UI_CHAR_PUNCT,
    UI_CHAR_WORD,
} UI_CharClass;

static UI_CharClass ui_char_class(u32 cp)
{
    if (cp == ' ' || cp == '\t' || cp == '\n' || cp == 0xA0u || (cp >= 0x2000u && cp <= 0x200Au) ||
        cp == 0x202Fu || cp == 0x3000u) {
        return UI_CHAR_SPACE;
    }
    if (cp < 0x80u) {
        bool alnum = (cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') ||
                     (cp >= 'a' && cp <= 'z') || cp == '_';
        return alnum ? UI_CHAR_WORD : UI_CHAR_PUNCT;
    }
    switch (cp) {
    case 0x00A7: // §
    case 0x00AB: // «
    case 0x00B7: // ·
    case 0x00BB: // »
    case 0x2013: // –
    case 0x2014: // —
    case 0x2018: // ‘
    case 0x2019: // ’
    case 0x201C: // “
    case 0x201D: // ”
    case 0x2022: // •
    case 0x2026: // …
    case 0x203A: // ›
        return UI_CHAR_PUNCT;
    default:
        return UI_CHAR_WORD;
    }
}

static UI_CharClass ui_class_at(const u8 *data, u32 len, u32 pos)
{
    return ui_char_class(ui_utf8_at(data, len, pos));
}

// Ctrl+→: o fim do trecho em que o cursor está (se não for de espaços) e os espaços depois dele:
// o começo da palavra seguinte.
static u32 ui_word_right(const u8 *data, u32 len, u32 pos)
{
    if (pos >= len) {
        return len;
    }
    UI_CharClass start = ui_class_at(data, len, pos);
    if (start != UI_CHAR_SPACE) {
        while (pos < len && ui_class_at(data, len, pos) == start) {
            pos = ui_utf8_next(data, len, pos);
        }
    }
    while (pos < len && ui_class_at(data, len, pos) == UI_CHAR_SPACE) {
        pos = ui_utf8_next(data, len, pos);
    }
    return pos;
}

// Ctrl+←: os espaços antes do cursor e o trecho antes deles: o começo da palavra anterior.
static u32 ui_word_left(const u8 *data, u32 len, u32 pos)
{
    while (pos > 0 && ui_class_at(data, len, ui_utf8_prev(data, pos)) == UI_CHAR_SPACE) {
        pos = ui_utf8_prev(data, pos);
    }
    if (pos == 0) {
        return 0;
    }
    UI_CharClass start = ui_class_at(data, len, ui_utf8_prev(data, pos));
    while (pos > 0 && ui_class_at(data, len, ui_utf8_prev(data, pos)) == start) {
        pos = ui_utf8_prev(data, pos);
    }
    return pos;
}

// O trecho de mesma classe que contém o caractere em `pos` (no fim do texto, o anterior), sem
// atravessar quebras de linha: o duplo clique.
static void ui_word_at(const u8 *data, u32 len, u32 pos, u32 *begin, u32 *end)
{
    if (len == 0) {
        *begin = 0;
        *end = 0;
        return;
    }
    u32 at = pos < len ? pos : ui_utf8_prev(data, len);
    if (data[at] == '\n') {
        *begin = at;
        *end = at;
        return;
    }
    UI_CharClass kind = ui_class_at(data, len, at);
    u32 b = at;
    while (b > 0) {
        u32 prev = ui_utf8_prev(data, b);
        if (data[prev] == '\n' || ui_class_at(data, len, prev) != kind) {
            break;
        }
        b = prev;
    }
    u32 e = ui_utf8_next(data, len, at);
    while (e < len && data[e] != '\n' && ui_class_at(data, len, e) == kind) {
        e = ui_utf8_next(data, len, e);
    }
    *begin = b;
    *end = e;
}

// ---- Edição -------------------------------------------------------------------------------

// Edição contínua em curso (UI_TextEdit.run): o desfazer guarda o texto de antes dela.
enum : u8 {
    UI_EDIT_RUN_NONE,
    UI_EDIT_RUN_TYPE,   // digitação
    UI_EDIT_RUN_DELETE, // Backspace e Delete
    UI_EDIT_RUN_OTHER,  // colar, recortar, apagar a seleção: cada uma sozinha
};

void ui_text_edit_init(UI_TextEdit *edit, Arena *arena, u32 max_chars, bool multiline)
{
    ASSERT(edit != nullptr && arena != nullptr);
    ASSERT(max_chars > 0 && max_chars <= UI_TEXT_EDIT_MAX_CHARS);
    u32 capacity = max_chars * 4u; // um ponto de código tem até 4 bytes
    *edit = (UI_TextEdit) {
        .data = PUSH_ARRAY_NO_ZERO(arena, u8, capacity),
        .capacity = capacity,
        .max_chars = max_chars,
        .multiline = multiline,
        .undo = PUSH_ARRAY_NO_ZERO(arena, u8, capacity),
        .goal_x = -1.0f,
    };
}

void ui_text_edit_init_rich(UI_TextEdit *edit, Arena *arena, u32 max_chars)
{
    ui_text_edit_init(edit, arena, max_chars, true);
    edit->style = PUSH_ARRAY(arena, u8, edit->capacity);
    edit->undo_style = PUSH_ARRAY(arena, u8, edit->capacity);
}

Str8 ui_text_edit_text(const UI_TextEdit *edit)
{
    ASSERT(edit != nullptr);
    return str8(edit->data, edit->len);
}

u32 ui_text_edit_chars(const UI_TextEdit *edit)
{
    ASSERT(edit != nullptr);
    return ui_utf8_count(edit->data, edit->len);
}

// Copia `in` para `out` como o campo aceita, até `max_chars` pontos de código ou `capacity`
// bytes (cortando num caractere inteiro): UTF-8 inválido vira U+FFFD; "\r\n" e "\r" viram
// "\n", e '\n' vira espaço num campo de uma linha; tabulação vira espaço; os outros caracteres
// de controle (C0, DEL e C1) saem. Devolve os bytes escritos.
static u32 ui_edit_sanitize(Str8 in, bool multiline, u8 *out, u32 capacity, u32 max_chars)
{
    u32 written = 0;
    u32 chars = 0;
    u64 i = 0;
    while (i < in.len && chars < max_chars) {
        UTF8Decode decoded = utf8_decode(in.data + i, in.len - i);
        u32 cp = decoded.codepoint;
        i += decoded.size;
        if (cp == '\r') {
            if (i < in.len && in.data[i] == '\n') {
                continue; // "\r\n": o '\n' vem a seguir
            }
            cp = '\n';
        }
        if (cp == '\n' && !multiline) {
            cp = ' ';
        } else if (cp == '\t') {
            cp = ' ';
        } else if (cp != '\n' && (cp < 0x20u || (cp >= 0x7Fu && cp <= 0x9Fu))) {
            continue;
        }
        u8 bytes[4];
        u32 size = utf8_encode(cp, bytes);
        if (written + size > capacity) {
            break;
        }
        memcpy(out + written, bytes, size);
        written += size;
        chars++;
    }
    return written;
}

void ui_text_edit_set(UI_TextEdit *edit, Str8 text)
{
    ASSERT(edit != nullptr && edit->data != nullptr);
    edit->len =
        ui_edit_sanitize(text, edit->multiline, edit->data, edit->capacity, edit->max_chars);
    edit->cursor = edit->len;
    edit->anchor = edit->len;
    edit->undo_valid = false;
    edit->run = UI_EDIT_RUN_NONE;
    edit->goal_x = -1.0f;
    edit->revision++;
    if (edit->style != nullptr) {
        memset(edit->style, 0, edit->len);
        edit->first_paragraph = 0;
        edit->typing = 0;
    }
}

void ui_text_edit_set_rich(UI_TextEdit *edit, Str8 text, const u8 *style, u8 first_paragraph)
{
    ASSERT(edit != nullptr && edit->style != nullptr);
    ui_text_edit_set(edit, text);
    bool same =
        edit->len == text.len && (text.len == 0 || memcmp(edit->data, text.data, text.len) == 0);
    if (style != nullptr && same) {
        for (u32 i = 0; i < edit->len; i++) {
            u8 keep = edit->data[i] == '\n' ? UI_RICH_PARAGRAPH : UI_RICH_MARKS;
            edit->style[i] = style[i] & keep;
        }
        edit->first_paragraph = first_paragraph & UI_RICH_PARAGRAPH;
    }
    edit->typing = edit->len > 0 && edit->data[edit->len - 1] != '\n'
                       ? edit->style[edit->len - 1] & UI_RICH_MARKS
                       : 0;
}

static u32 ui_edit_min(const UI_TextEdit *e) { return MIN(e->cursor, e->anchor); }
static u32 ui_edit_max(const UI_TextEdit *e) { return MAX(e->cursor, e->anchor); }

// As marcas de quem digita no byte `pos`: as do caractere antes dele (no começo de um parágrafo,
// as do primeiro dele); num parágrafo vazio, as que já valiam.
static u8 ui_edit_marks_at(const UI_TextEdit *e, u32 pos, u8 fallback)
{
    if (pos > 0 && e->data[pos - 1] != '\n') {
        u32 lead = pos - 1;
        while (lead > 0 && ui_utf8_is_continuation(e->data[lead])) {
            lead--;
        }
        return e->style[lead] & UI_RICH_MARKS;
    }
    if (pos < e->len && e->data[pos] != '\n') {
        return e->style[pos] & UI_RICH_MARKS;
    }
    return fallback;
}

// O estilo do parágrafo em que está o byte `pos`.
static u8 ui_edit_paragraph_at(const UI_TextEdit *e, u32 pos)
{
    for (u32 i = pos; i > 0; i--) {
        if (e->data[i - 1] == '\n') {
            return e->style[i - 1] & UI_RICH_PARAGRAPH;
        }
    }
    return e->first_paragraph;
}

static void ui_edit_move_to(UI_TextEdit *e, u32 pos, bool extend)
{
    e->cursor = pos;
    if (!extend) {
        e->anchor = pos;
    }
    e->run = UI_EDIT_RUN_NONE;
    if (e->style != nullptr) {
        e->typing = ui_edit_marks_at(e, pos, e->typing);
    }
}

// Antes de mudar o texto: começa uma edição contínua nova (guardando o texto para o desfazer) se
// ela é de outro tipo, se o cursor andou desde a anterior ou se há seleção.
static void ui_edit_begin(UI_TextEdit *e, u8 run)
{
    bool continues = run != UI_EDIT_RUN_OTHER && run == e->run && e->cursor == e->anchor &&
                     e->cursor == e->run_end;
    if (!continues) {
        memcpy(e->undo, e->data, e->len);
        e->undo_len = e->len;
        e->undo_cursor = e->cursor;
        e->undo_anchor = e->anchor;
        e->undo_valid = true;
        if (e->style != nullptr) {
            memcpy(e->undo_style, e->style, e->len);
            e->undo_first = e->first_paragraph;
            e->undo_typing = e->typing;
        }
    }
    e->run = run;
}

// Troca [begin, end) por `bytes` e põe o cursor depois do que entrou.
static void ui_edit_replace(UI_TextEdit *e, u32 begin, u32 end, const u8 *bytes, u32 count)
{
    ASSERT(begin <= end && end <= e->len && e->len - (end - begin) + count <= e->capacity);
    if (e->style != nullptr) {
        // Os estilos andam com o texto: o que entra leva as marcas de quem digita, e a quebra de
        // parágrafo, o estilo do parágrafo em que nasce.
        u8 paragraph = ui_edit_paragraph_at(e, begin);
        memmove(e->style + begin + count, e->style + end, e->len - end);
        for (u32 i = 0; i < count; i++) {
            e->style[begin + i] = bytes[i] == '\n' ? paragraph : (u8) (e->typing & UI_RICH_MARKS);
        }
    }
    memmove(e->data + begin + count, e->data + end, e->len - end);
    if (count > 0) {
        memcpy(e->data + begin, bytes, count);
    }
    e->len = e->len - (end - begin) + count;
    e->cursor = begin + count;
    e->anchor = e->cursor;
    e->run_end = e->cursor;
    e->goal_x = -1.0f;
    e->revision++;
}

// Insere `text` no lugar da seleção, até o limite de caracteres. false se nada mudou (o
// limite já foi alcançado, ou o texto não tinha nada que o campo aceita).
static bool ui_edit_insert(UI_TextEdit *e, Str8 text, u8 run)
{
    u32 begin = ui_edit_min(e);
    u32 end = ui_edit_max(e);
    u32 kept = ui_utf8_count(e->data, e->len) - ui_utf8_count(e->data + begin, end - begin);
    u32 room = e->max_chars > kept ? e->max_chars - kept : 0;
    TempArena scratch = scratch_begin(nullptr, 0);
    // Cabe `room` caracteres de até 4 bytes (um byte inválido vira U+FFFD, de 3: a saída pode
    // ser maior que a entrada).
    u32 size = room * 4u;
    u8 *clean = PUSH_ARRAY_NO_ZERO(scratch.arena, u8, size + 1u);
    u32 count = ui_edit_sanitize(text, e->multiline, clean, size, room);
    bool changed = count > 0 || begin != end;
    if (changed) {
        ui_edit_begin(e, begin != end ? UI_EDIT_RUN_OTHER : run);
        ui_edit_replace(e, begin, end, clean, count);
    }
    scratch_end(scratch);
    return changed;
}

// Apaga a seleção ou, sem ela, um caractere (ou uma palavra) antes ou depois do cursor.
static bool ui_edit_delete(UI_TextEdit *e, bool forward, bool word)
{
    u32 begin = ui_edit_min(e);
    u32 end = ui_edit_max(e);
    if (begin == end) {
        if (forward) {
            end = word ? ui_word_right(e->data, e->len, end) : ui_utf8_next(e->data, e->len, end);
        } else {
            begin = word ? ui_word_left(e->data, e->len, begin) : ui_utf8_prev(e->data, begin);
        }
        if (begin == end) {
            return false;
        }
        ui_edit_begin(e, UI_EDIT_RUN_DELETE);
    } else {
        ui_edit_begin(e, UI_EDIT_RUN_OTHER);
    }
    ui_edit_replace(e, begin, end, nullptr, 0);
    return true;
}

static bool ui_edit_undo(UI_TextEdit *e)
{
    if (!e->undo_valid) {
        return false;
    }
    memcpy(e->data, e->undo, e->undo_len);
    if (e->style != nullptr) {
        memcpy(e->style, e->undo_style, e->undo_len);
        e->first_paragraph = e->undo_first;
        e->typing = e->undo_typing; // as marcas de quem digita voltam com o texto
    }
    e->len = e->undo_len;
    e->cursor = e->undo_cursor;
    e->anchor = e->undo_anchor;
    e->undo_valid = false;
    e->run = UI_EDIT_RUN_NONE;
    e->goal_x = -1.0f;
    e->revision++;
    return true;
}

// ---- O estilo de um campo rico -------------------------------------------------------------

u8 ui_text_edit_marks(const UI_TextEdit *edit)
{
    ASSERT(edit != nullptr);
    if (edit->style == nullptr) {
        return 0;
    }
    u32 begin = ui_edit_min(edit);
    u32 end = ui_edit_max(edit);
    u8 all = UI_RICH_MARKS;
    bool any = false;
    for (u32 i = begin; i < end; i++) {
        if (edit->data[i] != '\n') {
            all &= edit->style[i];
            any = true;
        }
    }
    return any ? (u8) (all & UI_RICH_MARKS) : edit->typing;
}

void ui_text_edit_toggle_marks(UI_TextEdit *edit, u8 marks)
{
    ASSERT(edit != nullptr);
    marks &= UI_RICH_MARKS;
    if (edit->style == nullptr || marks == 0) {
        return;
    }
    u32 begin = ui_edit_min(edit);
    u32 end = ui_edit_max(edit);
    bool on = (ui_text_edit_marks(edit) & marks) != marks;
    u8 keep = (u8) ~(u32) marks; // as outras marcas, sem o ~ sobre int
    if (begin == end) {
        edit->typing = on ? (u8) (edit->typing | marks) : (u8) (edit->typing & keep);
        return;
    }
    ui_edit_begin(edit, UI_EDIT_RUN_OTHER);
    for (u32 i = begin; i < end; i++) {
        if (edit->data[i] != '\n') {
            edit->style[i] = on ? (u8) (edit->style[i] | marks) : (u8) (edit->style[i] & keep);
        }
    }
    edit->typing = on ? (u8) (edit->typing | marks) : (u8) (edit->typing & keep);
    edit->run = UI_EDIT_RUN_NONE;
    edit->revision++;
}

u8 ui_text_edit_paragraph(const UI_TextEdit *edit)
{
    ASSERT(edit != nullptr);
    return edit->style != nullptr ? ui_edit_paragraph_at(edit, edit->cursor) : 0;
}

void ui_text_edit_set_paragraph(UI_TextEdit *edit, u8 value, u8 mask)
{
    ASSERT(edit != nullptr);
    mask &= UI_RICH_PARAGRAPH;
    if (edit->style == nullptr || mask == 0) {
        return;
    }
    ui_edit_begin(edit, UI_EDIT_RUN_OTHER);
    u32 begin = ui_edit_min(edit);
    u32 end = ui_edit_max(edit);
    u8 keep = (u8) ~(u32) mask;
    // O parágrafo do começo da seleção e os que se abrem dentro dela.
    u32 start = begin;
    while (start > 0 && edit->data[start - 1] != '\n') {
        start--;
    }
    for (u32 at = start;;) {
        u8 *slot = at == 0 ? &edit->first_paragraph : &edit->style[at - 1];
        u8 kept = *slot & keep;
        u8 put = value & mask;
        *slot = (u8) (kept | put);
        u32 next = at;
        while (next < edit->len && edit->data[next] != '\n') {
            next++;
        }
        if (next >= edit->len || next + 1 >= end) {
            break;
        }
        at = next + 1;
    }
    edit->run = UI_EDIT_RUN_NONE;
    edit->revision++;
}

// ---- Geometria do texto ----------------------------------------------------------------
// Posições em bytes ↔ (linha, x) sobre um bloco já quebrado em linhas (UI_TextLine). Uma linha
// vai do primeiro glifo dela até o primeiro da seguinte do mesmo parágrafo (os espaços
// pendurados no fim de uma quebra são dela); a última de um parágrafo termina no '\n'.

// Byte em que começa cada parágrafo de `text` (block->paragraph_count entradas).
static u32 *ui_field_paragraphs(Arena *arena, Str8 text, u32 count)
{
    u32 *start = PUSH_ARRAY_NO_ZERO(arena, u32, count);
    start[0] = 0;
    u32 p = 1;
    for (u64 i = 0; i < text.len && p < count; i++) {
        if (text.data[i] == '\n') {
            start[p++] = (u32) i + 1;
        }
    }
    ASSERT(p == count);
    return start;
}

// Glifo depois do último da linha `l` para o cursor (os pendurados inclusos).
static u32 ui_field_line_next(const UI_TextBlock *b, u32 l)
{
    const UI_TextLine *line = &b->lines[l];
    if (l + 1 < b->line_count && b->lines[l + 1].paragraph == line->paragraph) {
        return b->lines[l + 1].begin;
    }
    return b->paragraph_end[line->paragraph];
}

static u32 ui_field_line_start(const UI_TextBlock *b, const u32 *paragraph_start, u32 l)
{
    const UI_TextLine *line = &b->lines[l];
    bool first = l == 0 || b->lines[l - 1].paragraph != line->paragraph;
    return first ? paragraph_start[line->paragraph] : b->run.glyphs[line->begin].byte_offset;
}

// Fim da linha: o começo da seguinte numa quebra automática, o '\n' (ou o fim do texto) na
// última linha do parágrafo.
static u32 ui_field_line_stop(const UI_TextBlock *b, const u32 *paragraph_start, u32 text_len,
                              u32 l)
{
    const UI_TextLine *line = &b->lines[l];
    if (l + 1 < b->line_count && b->lines[l + 1].paragraph == line->paragraph) {
        return ui_field_line_start(b, paragraph_start, l + 1);
    }
    u32 p = line->paragraph;
    return p + 1 < b->paragraph_count ? paragraph_start[p + 1] - 1 : text_len;
}

static u32 ui_field_line_of(const UI_TextBlock *b, const u32 *paragraph_start, u32 pos)
{
    u32 found = 0;
    for (u32 l = 0; l < b->line_count; l++) {
        if (ui_field_line_start(b, paragraph_start, l) > pos) {
            break;
        }
        found = l;
    }
    return found;
}

// x do byte `pos` na linha `l`, a partir da borda esquerda do texto (px): no texto rico, com o
// lugar da linha (o recuo e o alinhamento) e os espaços justificados antes dele.
static f32 ui_field_x(const UI_TextBlock *b, u32 l, u32 pos)
{
    const UI_TextLine *line = &b->lines[l];
    u32 next = ui_field_line_next(b, l);
    if (line->begin >= next) {
        return line->x;
    }
    const Font_Glyph *glyphs = b->run.glyphs;
    f32 origin = glyphs[line->begin].x;
    f32 extra = 0.0f;
    for (u32 g = line->begin; g < next; g++) {
        if (glyphs[g].byte_offset >= pos) {
            return line->x + glyphs[g].x - origin + extra;
        }
        if (g < line->end && ui_glyph_is_space(&glyphs[g])) {
            extra += line->gap;
        }
    }
    return line->x + ui_glyph_right(&glyphs[next - 1]) - origin + extra;
}

// Byte mais perto de `x` (px da origem) na linha `l`: a fronteira entre caracteres do lado da
// metade do glifo em que x cai; com `inside`, o começo do glifo sob x (o duplo clique).
static u32 ui_field_hit_line(const UI_TextBlock *b, const u32 *paragraph_start, u32 text_len, u32 l,
                             f32 x, bool inside)
{
    const UI_TextLine *line = &b->lines[l];
    u32 next = ui_field_line_next(b, l);
    const Font_Glyph *glyphs = b->run.glyphs;
    if (line->begin < next) {
        f32 origin = glyphs[line->begin].x;
        f32 extra = 0.0f;
        for (u32 g = line->begin; g < next; g++) {
            bool gapped = g < line->end && ui_glyph_is_space(&glyphs[g]);
            f32 advance = glyphs[g].advance + (gapped ? line->gap : 0.0f);
            f32 left = line->x + glyphs[g].x - origin + extra;
            f32 limit = inside ? left + advance : left + advance * 0.5f;
            if (x < limit) {
                return glyphs[g].byte_offset;
            }
            extra += gapped ? line->gap : 0.0f;
        }
    }
    // shortcut: depois do fim de uma linha quebrada automaticamente, o cursor vai para o começo
    // da seguinte (a mesma posição); resolver com "afinidade" do cursor se incomodar.
    return ui_field_line_stop(b, paragraph_start, text_len, l);
}

// A geometria de um campo para o mouse e para ↑/↓/Home/End: o texto atual quebrado na largura
// do último layout, e onde o nó do texto estava.
typedef struct UI_FieldGeom {
    UI_TextBlock *block;
    u32 *paragraph_start;
    u32 text_len;
    Rect text_rect; // px; vazio: o campo nunca foi desenhado
    bool valid;     // vale para o texto atual
} UI_FieldGeom;

static bool ui_field_geom(UI_State *ui, UI_FieldGeom *g, const UI_TextEdit *e,
                          const UI_TextStyle *style)
{
    if (rect_is_empty(g->text_rect)) {
        return false;
    }
    if (!g->valid) {
        Str8 text = ui_text_edit_text(e);
        UI_TextStyle shaped = *style;
        shaped.wrap = e->multiline ? UI_WRAP_WORDS : UI_WRAP_NONE;
        shaped.ellipsis = false;
        g->block = e->style != nullptr ? ui_text_block_rich(ui, text, &shaped, e->style,
                                                            e->first_paragraph, nullptr)
                                       : ui_text_block(ui, text, &shaped);
        ui_text_wrap(ui->frame_arena, g->block,
                     e->multiline ? rect_width(g->text_rect) : (f32) INFINITY);
        g->paragraph_start = ui_field_paragraphs(ui->frame_arena, text, g->block->paragraph_count);
        g->text_len = e->len;
        g->valid = true;
    }
    return true;
}

// Byte sob o ponto `point` (px da janela).
static u32 ui_field_hit(const UI_FieldGeom *g, V2 point, bool inside)
{
    const UI_TextBlock *b = g->block;
    f32 y = (point.y - g->text_rect.y0) / b->line_height;
    u32 l = y <= 0.0f ? 0 : MIN((u32) y, b->line_count - 1);
    return ui_field_hit_line(b, g->paragraph_start, g->text_len, l, point.x - g->text_rect.x0,
                             inside);
}

u32 ui_rich_text_caret(UI_State *ui, UI_Id id, Str8 text, const UI_TextStyle *style,
                       const UI_RichText *rich, V2 point, bool inside)
{
    ASSERT(ui != nullptr && style != nullptr && rich != nullptr);
    Rect rect = ui_rect(ui, id);
    if (rect_is_empty(rect) || text.len == 0) {
        return 0;
    }
    UI_FieldGeom g = {.block = ui_rich_block(ui, text, style, rich),
                      .text_len = (u32) text.len,
                      .text_rect = rect,
                      .valid = true};
    ui_text_wrap(ui->frame_arena, g.block, rect_width(rect));
    if (g.block->line_count == 0) {
        return 0;
    }
    g.paragraph_start = ui_field_paragraphs(ui->frame_arena, text, g.block->paragraph_count);
    return ui_field_hit(&g, point, inside);
}

void ui_text_word_at(Str8 text, u32 pos, u32 *begin, u32 *end)
{
    ASSERT(begin != nullptr && end != nullptr);
    ui_word_at(text.data, (u32) text.len, MIN(pos, (u32) text.len), begin, end);
}

// ---- Eventos do campo -----------------------------------------------------------------------

// ↑/↓ num campo de várias linhas: a linha visual vizinha, na coluna lembrada (goal_x). Na
// primeira (última) linha, vai ao começo (fim) do texto.
static void ui_field_vertical(UI_State *ui, UI_TextEdit *e, UI_FieldGeom *g,
                              const UI_TextStyle *style, bool down, bool extend)
{
    if (!ui_field_geom(ui, g, e, style)) {
        return;
    }
    const UI_TextBlock *b = g->block;
    u32 l = ui_field_line_of(b, g->paragraph_start, e->cursor);
    f32 x = e->goal_x >= 0.0f ? e->goal_x : ui_field_x(b, l, e->cursor);
    u32 pos = 0;
    if (!down && l == 0) {
        pos = 0;
    } else if (down && l + 1 >= b->line_count) {
        pos = e->len;
    } else {
        u32 target = down ? l + 1 : l - 1;
        pos = ui_field_hit_line(b, g->paragraph_start, g->text_len, target, x, false);
    }
    ui_edit_move_to(e, pos, extend);
    e->goal_x = x;
}

// Home e End: o começo e o fim da linha visual (num campo de uma linha, do texto). O fim de uma
// linha quebrada automaticamente fica antes dos espaços pendurados.
static void ui_field_home_end(UI_State *ui, UI_TextEdit *e, UI_FieldGeom *g,
                              const UI_TextStyle *style, bool end, bool whole, bool extend)
{
    u32 pos = end ? e->len : 0;
    if (e->multiline && !whole && ui_field_geom(ui, g, e, style)) {
        const UI_TextBlock *b = g->block;
        u32 l = ui_field_line_of(b, g->paragraph_start, e->cursor);
        if (!end) {
            pos = ui_field_line_start(b, g->paragraph_start, l);
        } else {
            u32 next = ui_field_line_next(b, l);
            const UI_TextLine *line = &b->lines[l];
            bool wrapped = l + 1 < b->line_count && b->lines[l + 1].paragraph == line->paragraph;
            pos = wrapped && line->end < next
                      ? b->run.glyphs[line->end].byte_offset
                      : ui_field_line_stop(b, g->paragraph_start, g->text_len, l);
        }
    }
    ui_edit_move_to(e, pos, extend);
    e->goal_x = -1.0f;
}

// Copia a seleção para a área de transferência do quadro (UI_FrameResult.clipboard).
static void ui_field_copy(UI_State *ui, const UI_TextEdit *e)
{
    u32 begin = ui_edit_min(e);
    u32 end = ui_edit_max(e);
    if (begin < end) {
        ui->clipboard = str8_copy(ui->frame_arena, str8(e->data + begin, end - begin));
    }
}

static void ui_field_key(UI_State *ui, UI_TextEdit *e, const UI_FieldEvent *event, UI_FieldGeom *g,
                         const UI_TextStyle *style, UI_TextFieldResult *result)
{
    bool shift = (event->mods & MOD_SHIFT) != 0;
    bool ctrl = (event->mods & MOD_CTRL) != 0;
    if ((event->mods & (MOD_ALT | MOD_SUPER)) != 0) {
        return; // AltGr e atalhos do sistema: o caractere, se houver, chega como texto
    }
    bool selection = e->cursor != e->anchor;
    switch (event->key) {
    case KEY_LEFT:
        if (selection && !shift) {
            ui_edit_move_to(e, ui_edit_min(e), false);
        } else {
            u32 pos =
                ctrl ? ui_word_left(e->data, e->len, e->cursor) : ui_utf8_prev(e->data, e->cursor);
            ui_edit_move_to(e, pos, shift);
        }
        e->goal_x = -1.0f;
        break;
    case KEY_RIGHT:
        if (selection && !shift) {
            ui_edit_move_to(e, ui_edit_max(e), false);
        } else {
            u32 pos = ctrl ? ui_word_right(e->data, e->len, e->cursor)
                           : ui_utf8_next(e->data, e->len, e->cursor);
            ui_edit_move_to(e, pos, shift);
        }
        e->goal_x = -1.0f;
        break;
    case KEY_UP:
    case KEY_DOWN:
        if (e->multiline && !ctrl) {
            ui_field_vertical(ui, e, g, style, event->key == KEY_DOWN, shift);
        }
        break;
    case KEY_HOME:
    case KEY_END:
        ui_field_home_end(ui, e, g, style, event->key == KEY_END, ctrl, shift);
        break;
    case KEY_BACKSPACE:
    case KEY_DELETE:
        ui_edit_delete(e, event->key == KEY_DELETE, ctrl);
        break;
    case KEY_ENTER:
        if (ctrl || !e->multiline || (e->enter_submits && !shift)) {
            result->submitted = true;
        } else if (!shift || e->enter_submits) {
            ui_edit_insert(e, S8("\n"), UI_EDIT_RUN_TYPE);
        }
        break;
    case KEY_A:
        if (ctrl && !shift) {
            e->anchor = 0;
            e->cursor = e->len;
            e->run = UI_EDIT_RUN_NONE;
        }
        break;
    case KEY_C:
        if (ctrl && !shift) {
            ui_field_copy(ui, e);
        }
        break;
    case KEY_X:
        if (ctrl && !shift && selection) {
            ui_field_copy(ui, e);
            ui_edit_delete(e, false, false);
        }
        break;
    case KEY_Z:
        if (ctrl && !shift) {
            ui_edit_undo(e);
        }
        break;
    default:
        break;
    }
}

static void ui_field_compose(UI_State *ui, UI_Id id, Str8 text)
{
    // Corta num caractere inteiro se a composição passar do que é guardado.
    u32 len = (u32) MIN(text.len, (u64) UI_COMPOSE_MAX);
    while (len > 0 && len < text.len && ui_utf8_is_continuation(text.data[len])) {
        len--;
    }
    if (len > 0) { // a composição que acabou chega vazia, e o texto vazio pode não ter ponteiro
        memcpy(ui->compose, text.data, len);
    }
    ui->compose_len = len;
    ui->compose_id = len > 0 ? id : 0;
}

static void ui_field_apply(UI_State *ui, UI_Id id, UI_TextEdit *e, const UI_FieldEvent *event,
                           UI_FieldGeom *g, const UI_TextStyle *style, UI_TextFieldResult *result)
{
    u32 revision = e->revision;
    switch (event->kind) {
    case UI_FIELD_EVENT_KEY:
        ui_field_key(ui, e, event, g, style, result);
        break;
    case UI_FIELD_EVENT_TEXT:
        ui_edit_insert(e, event->text, UI_EDIT_RUN_TYPE);
        break;
    case UI_FIELD_EVENT_PASTE:
        // O colado de fora pode vir com os acentos decompostos (NFD): entra com a letra pronta.
        ui_edit_insert(e, str8_compose(ui->frame_arena, event->text), UI_EDIT_RUN_OTHER);
        break;
    case UI_FIELD_EVENT_COMPOSE:
        ui_field_compose(ui, id, event->text);
        break;
    case UI_FIELD_EVENT_PRESS:
    case UI_FIELD_EVENT_DRAG: {
        bool drag = event->kind == UI_FIELD_EVENT_DRAG;
        if (!ui_field_geom(ui, g, e, style)) {
            ui_edit_move_to(e, e->len, drag);
            break;
        }
        u32 begin = 0;
        u32 end = 0;
        if (!drag && event->clicks >= 2) {
            ui_word_at(e->data, e->len, ui_field_hit(g, event->position, true), &begin, &end);
            ui->press_word_begin = begin;
            ui->press_word_end = end;
            e->anchor = begin;
            e->cursor = end;
            e->run = UI_EDIT_RUN_NONE;
        } else if (drag && ui->press_id == id && ui->press_clicks >= 2) {
            // Arrastar depois do duplo clique: a seleção anda de palavra em palavra, sem nunca
            // soltar a palavra do clique.
            u32 hit = ui_field_hit(g, event->position, false);
            // As pontas da palavra do clique, nas fronteiras do texto de agora (digitar com o botão
            // apertado muda o texto debaixo delas).
            u32 word_begin = ui_utf8_snap(e->data, e->len, ui->press_word_begin, true);
            u32 word_end = ui_utf8_snap(e->data, e->len, ui->press_word_end, false);
            ui_word_at(e->data, e->len, hit, &begin, &end);
            if (hit > word_end) {
                e->anchor = word_begin;
                e->cursor = MAX(end, hit);
            } else if (hit < word_begin) {
                e->anchor = word_end;
                e->cursor = MIN(begin, hit);
            } else {
                e->anchor = word_begin;
                e->cursor = word_end;
            }
            e->run = UI_EDIT_RUN_NONE;
        } else {
            bool extend = drag || (event->mods & MOD_SHIFT) != 0;
            ui_edit_move_to(e, ui_field_hit(g, event->position, false), extend);
        }
        e->goal_x = -1.0f;
        break;
    }
    }
    if (e->revision != revision) {
        g->valid = false;
    }
    ui->caret_id = id;
    ui->caret_since_us = ui->now_us;
}

bool ui_key_take(UI_State *ui, UI_Id id, Key key, u32 mods)
{
    ASSERT(ui != nullptr && ui->in_frame);
    for (u32 i = 0; i < ui->field_event_count; i++) {
        UI_FieldEvent *event = &ui->field_events[i];
        if (!event->taken && event->kind == UI_FIELD_EVENT_KEY && event->id == id &&
            event->key == key && event->mods == mods) {
            event->taken = true;
            return true;
        }
    }
    return false;
}

bool ui_text_focused(const UI_State *ui)
{
    ASSERT(ui != nullptr);
    return ui_field_kind(ui, ui->focus_id) != UI_FIELD_NONE;
}

// ---- O campo ------------------------------------------------------------------------------

// Ids dos nós internos de um campo, derivados do id dele.
static UI_Id ui_field_child_id(UI_Id id, u64 salt)
{
    UI_Id child = hash_u64(id ^ hash_u64(salt + 0x6669656C64ULL)); // "field"
    return child != 0 ? child : 1;
}

// Cursor aceso agora? Pisca seco enquanto houve tecla há menos de UI_CARET_STEADY_US e pede o
// despertar da próxima troca; depois, fica aceso sem pedir nada. Reduzir movimento: aceso.
static bool ui_field_caret_on(UI_State *ui)
{
    u64 elapsed = ui->now_us - ui->caret_since_us;
    if (ui->reduce_motion || elapsed >= UI_CARET_STEADY_US) {
        return true;
    }
    u64 phase = elapsed / UI_CARET_BLINK_US;
    u64 next = ui->caret_since_us + (phase + 1u) * UI_CARET_BLINK_US;
    ui_wake_at(ui, MIN(next, ui->caret_since_us + UI_CARET_STEADY_US));
    return phase % 2u == 0;
}

// x do byte `pos` num bloco de uma linha só (px da origem do texto).
static f32 ui_field_run_x(const Font_Run *run, u32 pos)
{
    for (u32 g = 0; g < run->count; g++) {
        if (run->glyphs[g].byte_offset >= pos) {
            return run->glyphs[g].x;
        }
    }
    return run->width;
}

// Folha de texto do campo com o que o desenho dele precisa (seleção, composição, cursor).
static UI_Node *ui_field_text_node(UI_State *ui, UI_Id id, UI_TextBlock *block, Str8 shown,
                                   const UI_FieldPaint *paint)
{
    UI_FieldPaint *copy = PUSH_STRUCT(ui->frame_arena, UI_FieldPaint);
    *copy = *paint;
    copy->paragraph_start = ui_field_paragraphs(ui->frame_arena, shown, block->paragraph_count);
    copy->text_len = (u32) shown.len;
    block->field = copy;
    return ui_text_node(ui, id, block);
}

static void ui_field_placeholder(UI_State *ui, const UI_TextFieldStyle *style, bool multiline)
{
    UI_TextStyle text = style->text;
    text.color = style->placeholder_color;
    text.wrap = multiline ? UI_WRAP_WORDS : UI_WRAP_NONE;
    text.ellipsis = !multiline;
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &(UI_Style) {.width = ui_grow(1.0f)})
    {
        ui_text(ui, style->placeholder, &text);
    }
}

UI_TextFieldResult ui_text_field(UI_State *ui, UI_Id id, UI_TextEdit *edit,
                                 const UI_TextFieldStyle *style)
{
    ASSERT(ui != nullptr && edit != nullptr && style != nullptr && id != 0);
    ASSERT(edit->data != nullptr && "UI_TextEdit sem ui_text_edit_init");
    bool multiline = edit->multiline;
    UI_Id view_id = ui_field_child_id(id, 1);
    UI_Id text_id = ui_field_child_id(id, 2);
    UI_CacheEntry *last = ui_cache_find(ui, id); // o quadro anterior (nullptr no primeiro)
    UI_Signal signal = ui_signal(ui, id);
    bool focused = signal.focused && !style->disabled;
    bool was_focused = last != nullptr && last->field_focused;
    UI_TextFieldResult result = {
        .signal = signal,
        .focus_gained = focused && !was_focused,
        .focus_lost = was_focused && !focused,
    };
    u32 revision = edit->revision;
    if (result.focus_gained) {
        ui->caret_id = id;
        ui->caret_since_us = ui->now_us;
        edit->goal_x = -1.0f;
        if (signal.focus_visible) {
            // Pelo teclado (Tab): o texto todo selecionado, como nos campos do sistema.
            edit->anchor = 0;
            edit->cursor = edit->len;
        }
    }

    // Os eventos endereçados ao campo, na ordem (mesmo os que chegaram antes de um Tab que já
    // levou o foco embora: o texto digitado vale).
    UI_TextStyle text_style = style->text;
    text_style.align = UI_ALIGN_START;
    UI_FieldGeom geom = {.text_rect = ui_rect(ui, text_id)};
    for (u32 i = 0; i < ui->field_event_count && !style->disabled; i++) {
        UI_FieldEvent *event = &ui->field_events[i];
        if (!event->taken && event->id == id) {
            event->taken = true;
            ui_field_apply(ui, id, edit, event, &geom, &text_style, &result);
        }
    }
    result.changed = edit->revision != revision;
    if (result.changed && style->filter != nullptr) {
        style->filter(edit);
    }
    if (!focused && ui->compose_id == id) {
        ui->compose_id = 0; // a composição não sobrevive à saída do campo
        ui->compose_len = 0;
    }

    // O texto mostrado: com a composição do IME no lugar do cursor, sublinhada.
    Str8 text = ui_text_edit_text(edit);
    bool composing = focused && ui->compose_id == id && ui->compose_len > 0;
    Str8 shown = text;
    UI_FieldPaint paint = {
        .caret = UINT32_MAX,
        .select_begin = ui_edit_min(edit),
        .select_end = ui_edit_max(edit),
        .caret_color = style->caret,
        .selection_color = style->selection,
        .underline_color = style->text.color,
        .caret_width = ui_px(ui, style->caret_width),
        .selection_radius = ui_px(ui, UI_SELECTION_RADIUS_DP),
        .input_rect = focused,
    };
    u32 caret = edit->cursor;
    if (composing) {
        Str8List parts = {0};
        str8_list_push(ui->frame_arena, &parts, str8_prefix(text, edit->cursor));
        str8_list_push(ui->frame_arena, &parts, str8(ui->compose, ui->compose_len));
        str8_list_push(ui->frame_arena, &parts, str8_skip(text, edit->cursor));
        shown = str8_list_join(ui->frame_arena, &parts, (Str8) {0});
        paint.under_begin = edit->cursor;
        paint.under_end = edit->cursor + ui->compose_len;
        paint.select_begin = paint.select_end = 0;
        caret = paint.under_end;
    }
    if (!focused) {
        paint.select_begin = paint.select_end = 0;
    }
    UI_TextStyle draw_style = text_style;
    draw_style.wrap = multiline ? UI_WRAP_WORDS : UI_WRAP_NONE;
    draw_style.ellipsis = !multiline && !focused; // sem foco, o que não cabe some em "…"
    UI_TextBlock *block = nullptr;
    if (edit->style != nullptr) {
        // O texto rico: a composição do IME entra com as marcas do que se digita.
        const u8 *style_bytes = edit->style;
        if (composing) {
            u8 *mixed = PUSH_ARRAY_NO_ZERO(ui->frame_arena, u8, MAX(shown.len, 1u));
            memcpy(mixed, edit->style, edit->cursor);
            memset(mixed + edit->cursor, edit->typing & UI_RICH_MARKS, ui->compose_len);
            memcpy(mixed + edit->cursor + ui->compose_len, edit->style + edit->cursor,
                   edit->len - edit->cursor);
            style_bytes = mixed;
        }
        block =
            ui_text_block_rich(ui, shown, &draw_style, style_bytes, edit->first_paragraph, nullptr);
    } else {
        block = ui_text_block(ui, shown, &draw_style);
    }
    f32 line_height = block->line_height;
    paint.caret_height = style->caret_height > 0.0f ? ui_px(ui, style->caret_height) : line_height;
    if (focused) {
        paint.caret = caret;
        paint.caret_on = ui_field_caret_on(ui);
        ui->text_input = true;
    }

    // Rolagem horizontal (uma linha): o cursor fica dentro da área do texto, com a largura dele.
    // Em px inteiros, com o cursor na posição em que é desenhado (arredondada).
    f32 scroll = 0.0f;
    f32 view_width = rect_width(ui_rect(ui, view_id));
    if (!multiline && focused && view_width > 0.0f) {
        f32 caret_x = ui_round(ui_field_run_x(&block->run, caret));
        scroll = last != nullptr ? last->field_scroll : 0.0f;
        if (caret_x < scroll) {
            scroll = caret_x;
        } else if (caret_x + paint.caret_width > scroll + view_width) {
            scroll = ceilf(caret_x + paint.caret_width - view_width);
        }
        f32 max_scroll = MAX(0.0f, ceilf(block->run.width + paint.caret_width - view_width));
        scroll = f32_clamp(scroll, 0.0f, max_scroll);
    }
    // Várias linhas: a linha do cursor vem para a área visível quando o cursor anda.
    bool moved = result.changed || ui->caret_since_us == ui->now_us;
    if (multiline && focused && moved && !rect_is_empty(geom.text_rect)) {
        UI_Scroll view = ui_scroll(ui, view_id);
        if (!rect_is_empty(view.view)) {
            ui_text_wrap(ui->frame_arena, block, rect_width(geom.text_rect));
            u32 *starts = ui_field_paragraphs(ui->frame_arena, shown, block->paragraph_count);
            f32 pad_top = ui_px(ui, style->box.padding.top);
            f32 pad_bottom = ui_px(ui, style->box.padding.bottom);
            f32 top = pad_top + (f32) ui_field_line_of(block, starts, caret) * line_height;
            f32 target = view.target;
            if (top - pad_top < target) {
                target = top - pad_top;
            } else if (top + line_height + pad_bottom > target + rect_height(view.view)) {
                target = top + line_height + pad_bottom - rect_height(view.view);
            }
            ui_scroll_to(ui, view_id, target, ui_motion(0));
        }
    }

    // Os nós: a caixa (clicável, focável, cursor de texto, sem anel: a borda mostra o foco) e,
    // dentro, a área do texto com o padding da caixa.
    UI_Style box = style->box;
    box.padding = (UI_Edges) {0};
    // Desabilitado, continua cobrindo o que está embaixo, sem interagir.
    u32 flags = UI_NODE_CLICKABLE | (style->disabled ? UI_NODE_DISABLED : UI_NODE_FOCUSABLE);
    ui_node_begin(ui, id, flags, &box);
    if (ui->semantics) {
        UI_Semantic semantic = style->semantic;
        semantic.role = semantic.role != UI_ROLE_NONE ? semantic.role : UI_ROLE_TEXTBOX;
        semantic.name = semantic.name.len > 0 ? semantic.name : style->placeholder;
        semantic.value = semantic.value.len > 0 || semantic.role != UI_ROLE_TEXTBOX
                             ? semantic.value
                             : ui_text_edit_text(edit);
        semantic.states =
            (u16) ((u32) semantic.states | (style->disabled ? (u32) UI_SEM_DISABLED : 0u));
        ui_semantic(ui, &semantic);
    }
    UI_Node *field = ui->current;
    field->cursor = UI_CURSOR_TEXT;
    field->ring_none = true;
    field->entry->field = multiline ? UI_FIELD_MULTI : UI_FIELD_SINGLE;
    field->entry->field_focused = focused;
    field->entry->field_scroll = scroll;
    bool placeholder = edit->len == 0 && !composing && style->placeholder.len > 0;
    if (multiline) {
        UI_Style view = {
            .width = ui_grow(1.0f),
            .height = ui_grow(1.0f),
            .direction = UI_DIRECTION_COLUMN,
            .padding = style->box.padding,
        };
        UI_NODE(ui, view_id, UI_NODE_SCROLL_Y, &view)
        {
            if (placeholder) {
                ui_field_placeholder(ui, style, true);
            }
            UI_Node *node = ui_field_text_node(ui, text_id, block, shown, &paint);
            node->axis[UI_AXIS_X].kind = UI_SIZE_GROW;
            node->axis[UI_AXIS_X].value = 1.0f;
        }
    } else {
        UI_Style pad = {
            .width = ui_grow(1.0f),
            .height = ui_grow(1.0f),
            .align_y = UI_ALIGN_CENTER,
            .padding = style->box.padding,
        };
        UI_NODE(ui, 0, 0, &pad)
        {
            UI_NODE(ui, view_id, UI_NODE_CLIP, &(UI_Style) {.width = ui_grow(1.0f)})
            {
                if (placeholder) {
                    ui_field_placeholder(ui, style, false);
                }
                UI_Node *node = ui_field_text_node(ui, text_id, block, shown, &paint);
                node->translate = v2(-scroll, 0.0f);
            }
        }
    }
    ui_node_end(ui);
    return result;
}

u32 ui_text_field_lines(UI_State *ui, UI_Id id, const UI_TextEdit *edit, const UI_TextStyle *style,
                        Arena *arena, u32 **starts)
{
    ASSERT(ui != nullptr && edit != nullptr && style != nullptr && arena != nullptr &&
           starts != nullptr);
    *starts = nullptr;
    UI_TextStyle text_style = *style;
    text_style.align = UI_ALIGN_START;
    UI_FieldGeom geom = {.text_rect = ui_rect(ui, ui_field_child_id(id, 2))};
    if (!edit->multiline || !ui_field_geom(ui, &geom, edit, &text_style)) {
        return 0;
    }
    const UI_TextBlock *block = geom.block;
    u32 *out = PUSH_ARRAY_NO_ZERO(arena, u32, MAX(block->line_count, 1u));
    for (u32 l = 0; l < block->line_count; l++) {
        out[l] = ui_field_line_start(block, geom.paragraph_start, l);
    }
    *starts = out;
    return block->line_count;
}

// ---- Desenho -------------------------------------------------------------------------------

// Canto esquerdo e topo do texto do nó (px), como ui_text_draw os calcula.
static V2 ui_field_origin(const UI_Node *node)
{
    return v2(node->axis[UI_AXIS_X].pos + node->shift.x, node->axis[UI_AXIS_Y].pos + node->shift.y);
}

static void ui_field_draw_selection(R_Frame *render, const UI_Node *node)
{
    const UI_TextBlock *b = node->text;
    const UI_FieldPaint *paint = b->field;
    if (paint->select_begin >= paint->select_end || color_a(paint->selection_color) == 0) {
        return;
    }
    V2 origin = ui_field_origin(node);
    // A quebra de linha selecionada aparece como um espaço estreito no fim da linha.
    f32 newline = b->size_px * 0.3f;
    f32 radius = paint->selection_radius;
    for (u32 l = 0; l < b->line_count; l++) {
        u32 start = ui_field_line_start(b, paint->paragraph_start, l);
        u32 stop = ui_field_line_stop(b, paint->paragraph_start, paint->text_len, l);
        u32 s0 = MAX(paint->select_begin, start);
        u32 s1 = MIN(paint->select_end, stop);
        bool past = paint->select_end > stop && stop < paint->text_len &&
                    (l + 1 >= b->line_count || b->lines[l + 1].paragraph != b->lines[l].paragraph);
        if (s0 > s1 || (s0 == s1 && !past)) {
            continue;
        }
        f32 x0 = ui_field_x(b, l, s0);
        f32 x1 = ui_field_x(b, l, s1) + (past ? newline : 0.0f);
        f32 top = origin.y + (f32) l * b->line_height;
        R_Box box = {
            .rect = {origin.x + x0, top, origin.x + x1, top + b->line_height},
            .fill = paint->selection_color,
            .radius = {radius, radius, radius, radius},
        };
        r_box(render, &box);
    }
}

static void ui_field_draw_caret(UI_State *ui, R_Frame *render, const UI_Node *node)
{
    const UI_TextBlock *b = node->text;
    const UI_FieldPaint *paint = b->field;
    V2 origin = ui_field_origin(node);
    // Composição do IME: sublinhado de 1 dp na cor do texto, logo abaixo da linha de base.
    if (paint->under_begin < paint->under_end) {
        f32 thickness = MAX(1.0f, ui_round(ui->scale));
        for (u32 l = 0; l < b->line_count; l++) {
            u32 start = ui_field_line_start(b, paint->paragraph_start, l);
            u32 stop = ui_field_line_stop(b, paint->paragraph_start, paint->text_len, l);
            u32 s0 = MAX(paint->under_begin, start);
            u32 s1 = MIN(paint->under_end, stop);
            if (s0 >= s1) {
                continue;
            }
            f32 y = ui_round(origin.y + (f32) l * b->line_height + b->baseline) + thickness;
            Rect rect = {origin.x + ui_field_x(b, l, s0), y, origin.x + ui_field_x(b, l, s1),
                         y + thickness};
            r_rect(render, rect, paint->underline_color);
        }
    }
    if (paint->caret == UINT32_MAX) {
        return;
    }
    u32 l = ui_field_line_of(b, paint->paragraph_start, paint->caret);
    f32 x = ui_round(origin.x + ui_field_x(b, l, paint->caret));
    f32 top = ui_round(origin.y + (f32) l * b->line_height +
                       (b->line_height - paint->caret_height) * 0.5f);
    Rect rect = {x, top, x + paint->caret_width, top + paint->caret_height};
    if (paint->input_rect) {
        ui->text_input_rect = rect;
    }
    if (paint->caret_on && !rect_is_empty(rect_intersect(rect, node->clip))) {
        r_rect(render, rect, paint->caret_color);
    }
}
