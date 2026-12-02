// app_notas.h — o estado da aba Notas (a lista, os assuntos, a leitura) (screens/notas*.c).
// Incluído por app_internal.h; nada aqui é contrato com outros módulos (o contrato é app.h).
#ifndef APP_NOTAS_H
#define APP_NOTAS_H

// ---- Notas -------------------------------------------------------------------------------------
// A aba Notas (screens/notas.c): a lista do cargo ativo por matéria e tópico, e a leitura de uma
// nota pelo renderizador de documento.

// As partes de uma linha da lista: a linha da nota e a estrela dela.
typedef enum : u8 {
    APP_NOTE_PART_ROW,
    APP_NOTE_PART_STAR,
    APP_NOTE_PART_COUNT
} App_NotePart;

// O que uma linha da lista é: o cabeçalho de uma matéria, o de um assunto dela (os dois abrem e
// recolhem) ou uma nota.
typedef enum : u8 {
    APP_NOTE_ROW_MATERIA,
    APP_NOTE_ROW_GROUP,
    APP_NOTE_ROW_NOTE,
} App_NoteRowKind;

// Uma linha construída no quadro anterior, na ordem da tela: os cliques e o teclado do quadro
// seguinte são resolvidos com ela (como App_MatRow).
typedef struct App_NoteRow {
    UI_Id ids[APP_NOTE_PART_COUNT]; // nos cabeçalhos, só a linha
    App_NoteRowKind kind;
    i32 materia;    // em App.materias
    i32 note;       // em App_Notes.list.notes; -1 nos cabeçalhos
    Str8 group;     // a chave do assunto (no cabeçalho dele e nas notas); a da matéria no "Geral"
    bool navigable; // entra nas setas e no Tab (todas as linhas da lista)
} App_NoteRow;

// O aberto ou recolhido de uma matéria ou de um assunto da lista (pela chave), lembrado durante a
// sessão; sem registro, a matéria está recolhida e o assunto aberto.
typedef struct App_NoteFold App_NoteFold;
struct App_NoteFold {
    App_NoteFold *next;
    Str8 key;
    bool open;
};

// Uma nota aberta na sessão: o índice dela (App_State.note) e a rolagem da leitura.
typedef struct App_NoteOpen App_NoteOpen;
struct App_NoteOpen {
    App_NoteOpen *next;
    i32 index;
    Str8 key; // em App_Notes.keep_arena
    f32 scroll_dp;
};

// As contas de uma matéria na lista de notas (com ou sem busca): notas, revisadas na versão atual
// e assuntos.
typedef struct App_NoteCount {
    u32 total;
    u32 reviewed;
    u32 groups;
} App_NoteCount;

typedef struct App_Notes {
    Arena *arena;      // a lista (db_load_notes), zerada a cada carga
    Arena *note_arena; // a nota aberta (db_load_note), zerada a cada carga
    Arena *keep_arena; // vale a sessão inteira: notas abertas, palavras, a busca
    Arena *rows_arena; // linhas do quadro anterior
    bool loaded;       // a carga da lista foi feita (com ou sem erro)
    bool stale;        // outro processo gravou: recarregar ao construir
    Str8 error;        // falha da última carga da lista (na arena dela); vazio se não houve
    Db_NoteList list;
    u32 *words;            // por nota da lista
    i32 *materia_of;       // por nota da lista: a matéria dela em App.materias (-1: fora do edital)
    App_NoteCount *counts; // por matéria, calculadas na carga
    u32 *materia_first;    // por matéria: as notas dela na lista estão em [first, end) (a lista
    u32 *materia_end;      // vem na ordem do edital)
    bool *card_alive;      // por matéria: o corpo do cartão foi construído no último quadro
    u64 *key_hash;         // por nota: hash_str8 da chave (os ids das linhas, ui_id_with)
    // As linhas medidas da lista (os títulos e os nomes inteiros em até três linhas), uma vez por
    // largura e escala (`lines_width`, em px, e `lines_scale`): por nota, as do título (0 = ainda
    // não medida) e as do nome do assunto que ela abre, com a contagem dele (`group_count`,
    // reservada ao lado; 0 = não medida). `seal_w`: os selos "Revisada" e "Mudou desde a revisão",
    // medidos junto. `row_width`: o corpo dos cartões no último quadro (dp).
    u8 *title_lines;
    u8 *group_lines;
    u32 *group_count;
    f32 lines_width;
    f32 lines_scale;
    f32 seal_w[2];
    f32 row_width;
    App_SearchIndex *index; // as palavras do título, do caminho e da matéria de cada nota
    u8 *match;              // por nota: casa com a busca `match_query` (valem com `match_valid`)
    u8 match_query[512];
    u32 match_query_len;
    bool match_valid;
    i32 open; // a nota lida em `note` (App_NoteOpen.index); -1 = nenhuma
    Db_Note note;
    u32 note_words;
    Str8 note_error;
    Str8 subtitle; // a linha fina (front matter "subtitulo"), em note_arena
    App_Doc *doc;  // o documento da nota aberta
    App_NoteOpen *opened;
    i32 opened_count;
    f32 list_scroll_dp;
    // No estreito, "No edital", "Versões" e o sumário inteiro da leitura abertos (começam
    // recolhidos); valem a sessão, em todas as notas.
    bool side_open[3];
    App_Search search;
    App_NoteRow *rows; // a lista no quadro anterior
    u32 row_count;
    UI_Id stop; // a parada do Tab da lista (uma linha ou a estrela dela); 0 = o 1º cabeçalho
    App_NoteFold *folds; // em keep_arena
    f32 seen_total;      // a fração revisada vista da última vez (a barra do cabeçalho)
    bool filter_ready;
    App_Combo filter; // "Todas as matérias" (0) ou uma matéria (1 + o índice em App.materias)
    bool state_ready;
    App_Combo state; // "Todas" (0), "Favoritas", "Para revisar" ou "Revisadas" (App_NoteState)
    // O filtro "Notas sobre" (o ícone de nota do Edital): o item, o nome dele e as notas ligadas ao
    // próprio item (os hashes das chaves, como key_hash), em about_arena; `about_item` vazio = sem
    // o filtro. `about_load`: ler as notas no passo de dados.
    Arena *about_arena;
    Str8 about_item;
    Str8 about_error; // a leitura das notas do item falhou (em about_arena): diz e relê
    // A busca, um filtro ou o recorte "Notas sobre" abrem tudo o que casa: a abertura que a tabela,
    // o desenho e o teclado usam (notes_forced: o filtro de estado abria na tabela e não no
    // desenho). O valor do último quadro montado.
    bool forced;
    Str8 about_name;
    u64 *about_hashes;
    u32 about_count;
    bool about_load;
} App_Notes;

#endif // APP_NOTAS_H
