// app_materiais.h — o estado da aba Materiais (as linhas, os grupos, as cargas, a fila do cache do
// YouTube, o popup de cadastro) (screens/materiais*.c, screens/material_popup.c, app_material.c,
// app_mat_row.c). Incluído por app_internal.h; nada aqui é contrato com outros módulos (o contrato
// é app.h).
#ifndef APP_MATERIAIS_H
#define APP_MATERIAIS_H

// ---- Materiais ---------------------------------------------------------------------------------
// A aba Materiais (screens/materiais.c, screens/material_popup.c, app_material.c).

// As partes de uma linha da lista da matéria: a linha (ou o cabeçalho de um grupo) e os controles
// dela, na ordem em que → anda (docs/design-visual.md, "Materiais").
typedef enum : u8 {
    APP_MAT_PART_ROW,
    APP_MAT_PART_EDIT,
    APP_MAT_PART_STUDIED,
    APP_MAT_PART_ACCESS,
    APP_MAT_PART_COUNT
} App_MatPart;

// Uma linha construída no quadro anterior (cabeçalho de grupo ou material), na ordem da tela: os
// cliques e o teclado do quadro seguinte são resolvidos com ela antes de a lista ser construída de
// novo (como App_TreeRow), e o quadro inteiro já sai com o estado novo.
typedef struct App_MatRow {
    UI_Id ids[APP_MAT_PART_COUNT]; // num cabeçalho, só a linha
    UI_Id group;                   // o cabeçalho do grupo (o próprio, num cabeçalho)
    i32 materia;                   // a matéria da linha (App.materias; a vaga em App_Mat.loads)
    u32 group_index;               // em data.groups da vaga dela
    i32 material;                  // em groups[group_index].materials; -1 = cabeçalho
    bool navigable;                // visível de fato (grupo aberto, linha não excluída): setas
} App_MatRow;

// O aberto ou fechado de um grupo, lembrado durante a sessão (nunca gravado).
typedef struct App_MatOpen App_MatOpen;
struct App_MatOpen {
    App_MatOpen *next;
    i32 materia;
    UI_Id group; // 0: marca que a matéria já foi vista (a abertura padrão já foi decidida)
    bool open;
};

// Um pedido de rede do cache do YouTube ainda sem resposta.
typedef struct App_MatFetch {
    u64 id;       // do pedido (app_fetch)
    u8 video[64]; // o vídeo ou a lista
    u8 video_len;
    u8 image_of[11]; // a miniatura é deste vídeo (parte DB_YOUTUBE_IMAGE)
    bool image;      // parte: miniatura (senão, o oEmbed)
    bool hq;         // a hqdefault (a mqdefault não existia)
    bool playlist;
} App_MatFetch;

// Os campos do popup, na ordem em que a validação procura o primeiro inválido.
typedef enum : u8 {
    APP_MAT_FIELD_TYPE,
    APP_MAT_FIELD_LINK,
    APP_MAT_FIELD_NAME,
    APP_MAT_FIELD_TOPIC,
    APP_MAT_FIELD_DURATION,
    APP_MAT_FIELD_DESCRIPTION,
    APP_MAT_FIELD_COUNT
} App_MatField;

// O que o popup sabe do link digitado (o estado sob o Tipo).
typedef enum : u8 {
    APP_MAT_LINK_NONE,      // vazio, ou nem http(s) nem caminho completo: nada a dizer
    APP_MAT_LINK_SEARCHING, // YouTube: buscando os dados
    APP_MAT_LINK_YOUTUBE,   // YouTube com dados (ou parte deles)
    APP_MAT_LINK_OFFLINE,   // YouTube: sem conexão (a última resposta da rede veio sem ela)
    APP_MAT_LINK_FAILED,    // YouTube: a consulta falhou por outro motivo
    APP_MAT_LINK_MISSING,   // YouTube: o vídeo não existe (removido ou privado)
    APP_MAT_LINK_FILE,      // arquivo neste computador
    APP_MAT_LINK_WEB,       // página da web (o domínio)
} App_MatLinkState;

// O popup Cadastrar / Editar material.
typedef struct App_MatPopup {
    App_Modal modal;
    bool editing;
    u8 key[64]; // o material editado
    u8 key_len;
    u8 seen[19]; // o changed_at dele quando o popup abriu (db_save_material confere)
    u8 seen_len;
    Arena *arena; // valores com que abriu e os dados do vídeo; zerada a cada abertura
    UI_TextEdit link;
    UI_TextEdit name;
    UI_TextEdit duration;
    UI_TextEdit description;
    App_Combo topic;
    i32 type;         // em App_Mat.overview.types; -1 = nenhum
    bool type_manual; // escolhido à mão: o link não muda mais
    // Os valores com que o popup abriu ("mudança não salva" é qualquer campo diferente deles).
    Str8 initial_link, initial_name, initial_duration, initial_description;
    i32 initial_type, initial_topic;
    Str8 errors[APP_MAT_FIELD_COUNT]; // frases fixas; vazia = sem erro
    bool confirm;                     // a confirmação de descartar está no rodapé
    u32 confirm_serial;               // muda a cada troca do rodapé (a animação recomeça)
    bool closing_saved;               // fechou salvando (o foco vai à linha do material)
    // Reconhecimento do link.
    u32 link_revision; // a revisão do texto já reconhecida
    u64 link_due_us;   // reconhecer neste instante (200 ms depois da última tecla); 0 = nada
    App_MatLinkState link_state;
    bool video_due; // o cache do vídeo reconhecido ainda não foi lido (o passo de dados lê)
    Str8 video;     // id do YouTube reconhecido (em `arena`); vazio = não é do YouTube
    bool playlist;
    Str8 channel;         // canal (oEmbed)
    Str8 type_note;       // por que o Tipo voltou a Vídeo (um link do YouTube); sai com o link
    Str8 thumbnail;       // bytes da miniatura do cache
    Str8 domain;          // de um link http(s), sem "www."
    u32 recognize_serial; // muda a cada reconhecimento: a miniatura que já estava no cache
                          // entra pronta; a que chega depois, por alfa
    bool name_from_video; // o Nome ainda espera o título do oEmbed (estava vazio)
    bool name_auto;       // o Nome é o título que veio do YouTube (o rótulo diz; sai ao editar)
    Str8 save_error;      // o Salvar falhou fora dos campos: a frase fica no formulário, acima do
                          // rodapé, até a próxima tentativa (em `arena`)
    u64 file_request;     // seletor de arquivo aberto; 0 = nenhum
    bool save_requested;  // Ctrl+Enter (o app tira a tecla antes da UI)
    bool keyboard;        // o popup está sendo usado pelo teclado (o anel acompanha)
    u8 focus_field;       // o campo que ganha o foco ao ser construído (App_MatField + 1; 0 =
                          // nenhum; APP_MAT_FIELD_COUNT + 1 = o rodapé de edição, ao voltar da
                          // confirmação sem foco: focus_back, se era botão dele, ou o Salvar)
    bool focus_keep;      // "Continuar editando" ganha o foco ao aparecer
    UI_Id focus_back;     // o foco quando a confirmação apareceu: a edição volta a ele
    bool focus_back_visible;
} App_MatPopup;

// Uma matéria aberta (ou fechando) na aba Materiais: a carga dela (db_load_material_materia, na
// arena da vaga, zerada a cada carga) e os vetores paralelos dos materiais.
typedef struct App_MatLoad {
    i32 materia; // App.materias; -1 = vaga livre
    Arena *arena;
    Db_MaterialMateria data;
    Str8 error;
    u32 *first;    // por grupo de `data`: o índice global do primeiro material
    u64 *key_hash; // por material: hash_str8 da chave (os ids das partes da linha, ui_id_with)
    bool *gone;    // por material (índice global): excluído pelo app, a linha fecha
    // Por material que abre um subtítulo de tópico: as linhas do caminho (1 ou 2; 0 = por medir),
    // medidas uma vez por largura (px) e escala (as alturas da lista virtual não medem a cada
    // quadro).
    u8 *topic_lines;
    f32 topic_width;
    f32 topic_scale;
} App_MatLoad;

// Uma miniatura que o desenho pediu e o cache de imagens não tinha: os bytes vêm do banco no passo
// de dados seguinte (as listas de Materiais trazem só o tamanho: Db_Material.thumbnail_size).
typedef struct App_MatThumb {
    u8 video[64];
    u8 video_len;
    u32 size;          // Db_Material.thumbnail_size: a identidade dos bytes na chave do cache
    i32 width, height; // px, o tamanho do desenho
} App_MatThumb;

// Miniaturas pedidas entre dois passos de dados: as linhas construídas de um quadro (a área
// visível e a folga da lista virtual) cabem; as que passarem disso vêm no quadro seguinte.
#define APP_MAT_THUMB_WANTS 64u

// Matérias abertas ao mesmo tempo na aba (uma vaga de carga cada).
#define APP_MAT_LOADS 32u
// Miniaturas quebradas anotadas entre dois passos de dados. As que passarem disso ficam no banco
// até a imagem ser decodificada de novo (o cache das imagens lembra a falha até sair dele).
#define APP_MAT_BROKEN_MAX 16u

// A busca de uma página de lista (app_search_field, no cabeçalho de app_list_header): o texto, o
// campo, o Ctrl+F e o Esc. Igual em Edital, Materiais, Notas e Simulados.
typedef struct App_Search {
    UI_TextEdit edit;
    bool ready;       // `edit` iniciado (na primeira construção do campo)
    bool focus;       // Ctrl+F: o campo ganha o foco ao ser construído
    bool was_focused; // o campo estava focado no último quadro (Esc o limpa)
    UI_Id id;         // o campo, no último quadro em que foi construído
} App_Search;

// O índice das palavras de uma busca (app_mat_search.c), e um resultado da busca de Materiais
// (screens/materiais_busca.c).
typedef struct App_SearchIndex App_SearchIndex;
struct Mat_Hit;

// Os caracteres da busca dos materiais (o campo do cabeçalho).
#define MAT_SEARCH_MAX 120u

typedef struct App_Mat {
    Arena *arena;      // o resumo (db_load_material_overview), zerada a cada carga
    Arena *keep_arena; // vale a sessão inteira: o aberto ou fechado de cada grupo
    Arena *rows_arena; // linhas do quadro anterior
    bool loaded;       // a carga do resumo foi feita (com ou sem erro)
    bool stale;        // outro processo gravou: recarregar ao construir (fora do popup)
    bool dirty;        // o app gravou (salvar, miniatura nova): recarregar ao construir
    Str8 error;        // falha da última carga (na arena dela); vazio se não houve
    Db_MaterialOverview overview;
    // As matérias abertas (ou fechando), várias ao mesmo tempo: a carga de cada uma numa vaga. O
    // aberto de cada matéria é App_Materia.mat_open.
    App_MatLoad loads[APP_MAT_LOADS];
    i32 last;           // a última matéria aberta: o tópico do Cadastrar e a busca; -1 = nenhuma
    f32 list_scroll_dp; // rolagem da página (a matéria abre dentro dela)
    f32 seen_total;     // a fração estudada vista da última vez (a barra do cabeçalho)
    UI_Id *card_ids;    // cartões da lista no último quadro em que ela foi construída
    App_MatRow *rows;   // as linhas das matérias abertas (ou fechando), na ordem dos cartões
    u32 row_count;
    App_MatOpen *open;
    // Material que entra (criado, devolvido pelo Desfazer, movido de grupo): a altura abre e a
    // linha aparece por alfa; e o que ganha o foco e vem para a tela depois de salvo.
    u8 appear[64];
    u8 appear_len;
    u8 reveal[64];
    u8 reveal_len;
    bool reveal_visible; // o anel aparece (o popup foi usado pelo teclado)
    UI_Id scroll_to;     // rolar o mínimo para mostrar esta linha (que acabou de entrar)
    u32 scroll_tries;
    // A última desmarcação de Estudado: marcar de novo em seguida devolve o instante antigo.
    u8 unmarked[64];
    u8 unmarked_len;
    u8 unmarked_at[19];
    u64 unmarked_until;
    // Acessar: o pedido em andamento e o nome do arquivo (para o aviso).
    u64 open_request;
    u8 open_name[256];
    u32 open_name_len;
    // Cache do YouTube: os pedidos sem resposta, a fila e quando ela volta a ter algo.
    App_MatFetch fetches[APP_FETCH_MAX_PENDING];
    u32 fetch_count;
    bool queue_due;     // pedir a fila no próximo quadro (abertura, gravação de fora, resposta)
    u64 queue_wake_us;  // a fila adiada vence neste instante; 0 = nada adiado
    bool offline;       // a última resposta foi sem conexão: a próxima boa antecipa a fila
    bool queue_stopped; // o banco recusou gravar uma resposta (não a trava, que só pausa a fila):
                        // a fila para até a próxima abertura
    // Os tópicos do combobox: o edital do cargo inteiro, na ordem (montados na primeira vez).
    App_ComboItem *topics;
    Db_Item **topic_items;
    u32 topic_count;
    // A busca (screens/materiais_busca.c): o campo, o foco por Ctrl+F e a carga de todas as
    // matérias (cache; `generation` muda a cada recarga das cargas), com o índice das palavras
    // (app_mat_search.c) e os resultados do último texto. Sai inteira quando a tela sai.
    App_Search search;
    u32 generation;
    Arena *search_arena;             // a carga, os registros e o índice
    Str8 search_error;               // a carga falhou (em search_arena): o motivo, até reler
    Db_MaterialMateria *search_data; // por matéria do cargo; nullptr = sem cache
    struct Mat_Hit *search_records;  // um por material, na ordem da carga
    u32 search_record_count;
    App_SearchIndex *search_index;
    u32 search_generation;
    bool search_stale;     // uma escrita desta tela mudou um material: a cópia da busca é relida
    Arena *results_arena;  // os resultados do texto de agora
    u32 *search_order;     // os registros que casam, por relevância
    u32 search_want[64];   // os registros que a construção mostrou sem a linha completa (lidos no
    u32 search_want_count; // passo de dados seguinte: mat_search_step)
    u32 search_hit_count;
    // O texto deles: o campo tem até MAT_SEARCH_MAX caracteres, até 4 bytes cada (com 128 bytes,
    // uma busca acentuada longa não cabia, e a lista ficava sem resultado).
    u8 search_text[MAT_SEARCH_MAX * 4u];
    u32 search_text_len;
    bool search_results_valid;
    u32 search_focus_hit;  // a linha de resultado com o foco no último quadro (a posição)
    u64 search_focus_key;  // e a chave dela (hash): o foco segue a linha se a ordem muda
    u32 search_focus_part; // e a parte dela com o foco (App_MatPart)
    // O teclado nos resultados (mat_handle_hit_key): a linha e a parte que ganham o foco na próxima
    // construção da lista, onde os ids existem (o teclado só chegava ao primeiro resultado).
    bool search_nav;
    u32 search_nav_hit;
    u32 search_nav_part;
    App_MatPopup popup;
    // Um Salvar do popup que a fila recusou (o material mudou no banco enquanto ela esperava): o
    // que o dono preencheu volta ao formulário quando a aba estiver à vista (mat_recover_open: o
    // popup já tinha fechado, e a única cópia saía com a fila). Em recover_arena.
    Arena *recover_arena;
    bool recover_pending;
    Str8 recover_key; // vazia: um material novo
    Str8 recover_item, recover_type, recover_title, recover_link, recover_description;
    i32 recover_seconds;
    u8 edit_request[64]; // app_edit_material: abrir o Editar deste material (0 = nenhum)
    u8 edit_request_len;
    // As miniaturas que não decodificaram, pelo vídeo: o passo de dados as tira do banco
    // (materiais_tick), e a fila do cache busca de novo.
    u8 broken[APP_MAT_BROKEN_MAX][64];
    u8 broken_len[APP_MAT_BROKEN_MAX];
    u32 broken_count;
    // As miniaturas que o desenho pediu (app_mat_thumbs_load as lê no passo de dados seguinte).
    App_MatThumb thumbs[APP_MAT_THUMB_WANTS];
    u32 thumb_count;
} App_Mat;

#endif // APP_MATERIAIS_H
