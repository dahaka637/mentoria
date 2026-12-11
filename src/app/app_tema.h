// app_tema.h — as fontes, os ícones e o tema (as cores, os estilos de texto, as escalas de espaço e
// de tipo) (app_fonts.c, app_icons.c, app_theme.c). Incluído por app_internal.h; nada aqui é
// contrato com outros módulos (o contrato é app.h).
#ifndef APP_TEMA_H
#define APP_TEMA_H

// ---- Fontes --------------------------------------------------------------------------

typedef struct App_Fonts {
    const Font_Face *regular;  // Inter Regular
    const Font_Face *medium;   // Inter Medium
    const Font_Face *semibold; // Inter SemiBold
    const Font_Face *serif;    // Literata 36pt SemiBold: só títulos (docs/design-visual.md)
    const Font_Face *icons_solid;
    const Font_Face *icons_regular;
    // A leitura das notas (app_doc*.c; docs/design-visual.md, "Notas: leitura").
    const Font_Face *italic;               // Inter Italic
    const Font_Face *semibold_italic;      // Inter SemiBold Italic
    const Font_Face *read;                 // Literata (texto, 12pt) Regular: o corpo
    const Font_Face *read_italic;          // Literata Italic
    const Font_Face *read_semibold;        // Literata SemiBold
    const Font_Face *read_semibold_italic; // Literata SemiBold Italic
    const Font_Face *mono;                 // JetBrains Mono Regular: código
    const Font_Face *math;                 // Concurseiro Matematica (STIX Two Math recortado)
    // O fim da cadeia de reserva de todo texto (app_fonts.c): os símbolos, os emoji e o último
    // recurso.
    const Font_Face *emoji;       // Noto Color Emoji (COLRv1: os emoji coloridos)
    const Font_Face *symbols2;    // Noto Sans Symbols 2, recortada
    const Font_Face *symbols;     // Noto Sans Symbols, recortada
    const Font_Face *last_resort; // Last Resort HE: o glifo do bloco do que ninguém tem
} App_Fonts;

// ---- Ícones --------------------------------------------------------------------------
// Font Awesome Free convertido (assets/fonts/ConcurseiroIcones-*.ttf). Os ícones fixos do app
// são resolvidos pelo nome no índice embutido (ConcurseiroIcones-codigos.txt) e conferidos na
// fonte ao carregar; os das matérias vêm do banco, com um ícone neutro de reserva.

typedef enum : u8 {
    APP_ICON_SOLID,
    APP_ICON_REGULAR,
} App_IconStyle;

typedef struct App_Icon {
    u32 codepoint;
    App_IconStyle style;
} App_Icon;

typedef enum : u8 {
    APP_ICON_CALENDAR_DAYS,
    APP_ICON_FILE_LINES,
    APP_ICON_PEN_TO_SQUARE,
    APP_ICON_RECTANGLE_LIST,
    APP_ICON_FOLDER_OPEN,
    APP_ICON_CHART_LINE,
    APP_ICON_GEAR,
    APP_ICON_BOOK_OPEN,
    APP_ICON_CLOCK,
    APP_ICON_PLAY,
    APP_ICON_UNDO, // arrow-rotate-left
    APP_ICON_ARROW_LEFT,
    APP_ICON_ARROW_RIGHT,
    APP_ICON_CHEVRON_LEFT,
    APP_ICON_CHEVRON_RIGHT,
    APP_ICON_CHEVRON_UP,
    APP_ICON_CHEVRON_DOWN,
    APP_ICON_MINUS,
    APP_ICON_PLUS,
    APP_ICON_CHECK,
    APP_ICON_CIRCLE_CHECK,
    APP_ICON_CHECK_DOUBLE,
    APP_ICON_CIRCLE_INFO,
    APP_ICON_RECTANGLE_LIST_SOLID, // faixa de números da matéria
    APP_ICON_BULLSEYE,
    APP_ICON_TRIANGLE_EXCLAMATION,
    APP_ICON_BOOK,               // matéria sem ícone conhecido
    APP_ICON_CIRCLE_EXCLAMATION, // frase de erro de um campo
    APP_ICON_PEN,                // editar um material
    APP_ICON_XMARK,              // fechar o popup
    APP_ICON_TRASH_CAN,          // excluir (regular)
    APP_ICON_EXTERNAL,           // arrow-up-right-from-square: Acessar
    APP_ICON_CIRCLE_PLAY,        // estado do link: vídeo do YouTube
    APP_ICON_IMAGE,              // prévia vazia (regular)
    // A leitura das notas (app_doc*.c): chamadas e o "Ver tabela" dos gráficos.
    APP_ICON_LIGHTBULB,            // Dica (regular)
    APP_ICON_HAND,                 // Cuidado (regular)
    APP_ICON_CIRCLE_QUESTION,      // Pergunta (regular)
    APP_ICON_CIRCLE_CHECK_REGULAR, // Resposta
    APP_ICON_DATA_TABLE,           // Ver tabela
    APP_ICON_CHART_COLUMN,         // Ver gráfico
    APP_ICON_CLIPBOARD,            // Simulados (regular)
    // A aba Notas.
    APP_ICON_STAR,             // favoritar (regular)
    APP_ICON_STAR_SOLID,       // favorita
    APP_ICON_ROTATE,           // selo "Revisado"
    APP_ICON_MAGNIFYING_GLASS, // busca
    APP_ICON_HOURGLASS,        // ampulheta (hourglass-half, regular): "Aguardando o agente"
    // A aba Simulados.
    APP_ICON_BOOKMARK,       // marcar para revisar (regular)
    APP_ICON_BOOKMARK_SOLID, // marcada para revisar
    APP_ICON_LANDMARK,       // órgão (building-columns)
    APP_ICON_LIST_CHECK,     // questões do simulado
    APP_ICON_TREND_UP,       // variação sobre o anterior
    APP_ICON_CIRCLE_XMARK,   // abaixo do mínimo, errada
    APP_ICON_FLAG_CHECKERED, // entregar
    // A aba Questões.
    APP_ICON_FLAG,                 // sinalizar problema (flag, regular)
    APP_ICON_BOLT,                 // maior sequência de certas
    APP_ICON_CIRCLE_XMARK_REGULAR, // resposta errada (regular)
    APP_ICON_LAYER_GROUP,          // Cronograma: a seção Materiais de estudo do bloco
    APP_ICON_CLIPBOARD_LIST,       // Cronograma: o simulado do bloco
    APP_ICON_CIRCLE,               // Cronograma: o selo "Pendente" (regular)
    APP_ICON_ARROWS_ROTATE,        // Cronograma: a revisão do simulado
    APP_ICON_FILE_LINES_SOLID,     // Cronograma: uma nota de revisão
    APP_ICON_FOLDER,               // Notas: um assunto da matéria (regular)
    APP_ICON_COPY,                 // menu de contexto: Copiar (regular)
    APP_ICON_I_CURSOR,             // menu de contexto: Selecionar tudo
    APP_ICON_FILE_CODE,            // menu de contexto: Copiar em Markdown (regular)
    APP_ICON_TAG,                  // Notas: o selo do tipo da nota
    APP_ICON_TROPHY,               // Edital: a nota mínima, no rodapé
    APP_ICON_ROBOT,                // Evolução: as observações do agente
    APP_ICON_FIRE,                 // Evolução: a consistência
    APP_ICON_CROSSHAIRS,           // Evolução: os pontos críticos
    APP_ICON_ARROW_UP,             // Evolução: a variação que subiu
    APP_ICON_ARROW_DOWN,           // Evolução: a variação que desceu
    APP_ICON_ANGLES_LEFT,          // menu: recolher (o botão no canto)
    APP_ICON_ANGLES_RIGHT,         // menu recolhido: expandir
    APP_ICON_DISPLAY,              // Configurações: a aparência
    APP_ICON_FILE_PDF,             // Configurações: o edital em PDF (regular)
    APP_ICON_UPLOAD,               // Configurações: enviar o PDF
    APP_ICON_BRIEFCASE,            // Configurações: o cargo
    APP_ICON_WAND,                 // Configurações: o que o agente faz com as respostas
    APP_ICON_CIRCLE_HALF,          // Configurações: o tema
    APP_ICON_EXPAND,               // Configurações: a escala da interface
    APP_ICON_CIRCLE_PAUSE,         // Configurações: reduzir movimento (regular)
    APP_ICON_SPELL_CHECK,          // Discursivas: a resposta curta
    APP_ICON_ALIGN_LEFT,           // Discursivas: a discursiva
    APP_ICON_PEN_NIB,              // Discursivas: a redação
    APP_ICON_SCALE_BALANCED,       // Discursivas: a peça
    APP_ICON_HIGHLIGHTER,          // Discursivas: os apontamentos da correção; o marca-texto
    APP_ICON_PENCIL,               // Marcações: o lápis
    APP_ICON_ERASER,               // Marcações: a borracha
    APP_ICON_SLIDERS,              // Marcações: os ajustes
    APP_ICON_FLOPPY_DISK,          // Simulados: o rascunho da discursiva salvo (regular)
    APP_ICON_EYE,                  // Discursivas: mostrar as marcações da correção (regular)
    APP_ICON_EYE_SLASH,            // e ocultá-las (regular)
    APP_ICON_BOLD,                 // a barra do editor: negrito
    APP_ICON_ITALIC,               // itálico
    APP_ICON_UNDERLINE,            // sublinhado
    APP_ICON_HEADING,              // título
    APP_ICON_ALIGN_CENTER,         // centralizar
    APP_ICON_ALIGN_RIGHT,          // alinhar à direita
    APP_ICON_ALIGN_JUSTIFY,        // justificar
    APP_ICON_INDENT,               // recuo do parágrafo
    APP_ICON_FORWARD,              // Cronograma: antecipar o dia
    APP_ICON_ARROW_POINTER,        // tutorial: o cursor simulado
    APP_ICON_COMPASS,              // tutoriais: a bússola de cada tela
    APP_ICON_COUNT
} App_IconId;

// Uma entrada do índice de ícones: nome e código (os estilos ficam por conta da fonte).
typedef struct App_IconEntry {
    Str8 name;
    u32 codepoint;
} App_IconEntry;

typedef struct App_IconIndex {
    App_IconEntry *entries; // na ordem do arquivo
    u32 count;
} App_IconIndex;

// ---- Tema ----------------------------------------------------------------------------
// Tokens de docs/design-visual.md ("Cores"). Os valores ficam em app_theme.c; telas e
// componentes só usam cores daqui.

#define APP_SUBJECT_COLOR_COUNT 6u

typedef struct App_Theme {
    bool dark;
    Color bg;            // fundo do conteúdo (e cor de limpeza do quadro)
    Color sidebar;       // menu e trilho
    Color card;          // cartões, grupos, faixa, ajustes, botão secundário
    Color track;         // trilho das barras, teclas
    Color track_strong;  // interruptor desligado
    Color border;        // borda de cartões e grupos
    Color border_strong; // borda do botão secundário
    Color hairline;      // borda do menu e separadores dele
    Color divider;       // réguas e divisórias internas
    Color guide;         // guia vertical da árvore
    Color text;
    Color text_muted;
    Color text_faint; // o terceiro nível do texto, legível (≥ 4,5:1 no fundo, no cartão e no hover)
    Color note;       // nota do edital sob o tópico
    // As cores têm papéis (docs/design-visual.md, "Os papéis das cores"): o grafite organiza (o
    // menu, a estrutura, as ações); `info` é o sálvia do foco, dos links e do "aqui"; o verde só
    // confirma o feito e o certo (e a marca, pequena).
    Color accent;       // o verde do feito: o preenchimento da barra, a caixa marcada, o ✓
    Color success_text; // o verde legível dos rótulos do feito ("Estudado", "Concluído", "Certa")
    Color on_accent;    // o ✓ sobre o verde cheio
    Color glow;         // as ondas de luz do fundo (app_fundo.c)
    Color overlay;      // véus (aplicados com as opacidades de APP_ALPHA_*)
    Color check_border;
    Color seg_track;
    Color seg_sel;
    Color seg_sel_border;
    Color knob_off;
    Color knob_off_ring; // anel da bolinha desligada (alfa 0 no escuro)
    Color knob_on;       // a bolinha do interruptor ligado (o trilho ligado é `text`)
    Color tip_bg;
    Color tip_border; // alfa 0 no claro
    Color tip_text;
    Color tip_hint;
    Color progress_divider; // divisor vertical dos blocos de progresso
    Color footer;           // rodapé do Edital
    Color scrollbar;
    Color scrollbar_active;
    Color danger;   // borda e frase de erro de campo
    Color scrim;    // véu da camada modal (com o alfa dele)
    Color badge_bg; // selo sobre imagem (a duração na miniatura): escuro nos dois temas
    Color badge_text;
    Color selection; // fundo do texto selecionado nos campos
    // A leitura das notas (docs/design-visual.md, "Notas: leitura"). As com alfa são pintadas
    // sobre o que estiver embaixo (o fundo, uma chamada).
    Color read;            // corpo do texto
    Color link;            // links e o número do rodapé (o sálvia de `info`)
    Color info;            // o sálvia: foco, links, "aqui", chamadas Dica e Importante, séries
    Color warn;            // chamadas Atenção e Cuidado
    Color mark;            // fundo do ==destaque==
    Color code_inline;     // fundo do `código` em linha
    Color code_block;      // fundo do bloco de código
    Color callout_neutral; // fundo das chamadas neutras e das perguntas
    Color callout_info;
    Color callout_warn;
    Color quote_rule; // régua das citações
    // Opacidades que mudam com o tema (as comuns são APP_ALPHA_*).
    f32 preview_tint_alpha; // fundo das imagens padronizadas: a cor da matéria a 12% (10%)
    f32 chart_dim_alpha;    // barras não destacadas de um gráfico de uma série
    Color subjects[APP_SUBJECT_COLOR_COUNT]; // cores das matérias, pela ordem na prova
    Color review; // o bloco de revisão do Cronograma (a linha do tempo e os ícones dele)
    Color gold;   // a estrela do material feito pelo agente (na prévia, em Materiais e no
                  // Cronograma): o dourado, longe do âmbar da atenção
} App_Theme;

// Estilos de texto do quadro, derivados das fontes, do tema e do modo compacto (app_text_styles).
typedef struct App_TextStyles {
    UI_TextStyle brand;   // "MentorIA" (o "IA" no verde)
    UI_TextStyle context; // edital ativo, sob a marca
    UI_TextStyle nav;     // item do menu (a cor muda com o estado)
    UI_TextStyle shortcut;
    UI_TextStyle button;       // primário e secundário
    UI_TextStyle button_small; // ação do estado vazio
    UI_TextStyle tip;
    UI_TextStyle tip_hint;
    UI_TextStyle page_title;
    UI_TextStyle page_subtitle;
    UI_TextStyle block_percent;
    UI_TextStyle block_detail;
    UI_TextStyle back;
    UI_TextStyle exam_date;  // "Prova no domingo, 31/01/2027 (data provável)"
    UI_TextStyle day_label;  // faixa de 7 dias: "seg", "hoje", "prova"
    UI_TextStyle day_number; // faixa de 7 dias: "16 nov", "17"
    UI_TextStyle crono_note; // nota do dia e do bloco (parágrafo, entrelinha 20)
    UI_TextStyle block_title;
    UI_TextStyle block_meta;    // linha de apoio do bloco
    UI_TextStyle crono_section; // título de seção do bloco aberto: "Tópicos do dia", "Questões"
    UI_TextStyle crono_section_meta; // à direita do título: "3 materiais · ~1h20"
    UI_TextStyle crono_item;         // linha de uma seção: tópico, material, bateria, nota
    UI_TextStyle crono_item_meta;    // a linha de apoio dela: "Vídeo · 28 min"
    UI_TextStyle crono_special;      // título do cartão do simulado
    UI_TextStyle crono_progress;     // "Progresso do dia"
    UI_TextStyle crono_percent;      // "40%"
    UI_TextStyle goal;               // objetivo (parágrafo, entrelinha 22)
    UI_TextStyle empty_command; // um trecho em destaque no texto do estado vazio (o nome do botão)
    UI_TextStyle card_percent;
    UI_TextStyle footer;
    UI_TextStyle group_name;
    UI_TextStyle group_note;
    UI_TextStyle row_label;
    UI_TextStyle topic_label;
    UI_TextStyle row_note;
    UI_TextStyle count;
    UI_TextStyle empty_title;
    UI_TextStyle empty_text;
    UI_TextStyle segment;
    UI_TextStyle key;
    UI_TextStyle credits;
    UI_TextStyle notice;
    UI_TextStyle perf;
    UI_TextStyle field;          // texto e dica dos campos (a dica troca a cor por `note`)
    UI_TextStyle field_label;    // rótulo acima do campo
    UI_TextStyle field_optional; // "opcional", depois do rótulo
    UI_TextStyle field_counter;  // "n de 120"
    UI_TextStyle field_error;    // frase de erro sob o campo
    UI_TextStyle modal_title;    // título do popup
    UI_TextStyle combo_item;     // linha da lista do combobox
    UI_TextStyle combo_strong;   // matéria na lista e o trecho buscado
    UI_TextStyle combo_path;     // caminho do resultado da busca
    UI_TextStyle combo_empty;    // "Nenhum tópico com ..."
    UI_TextStyle material_title; // título do material (Inter SemiBold, como no Edital)
    UI_TextStyle material_meta;  // "Vídeo · TecConcursos"
    UI_TextStyle material_note;  // descrição do material
    UI_TextStyle material_topic; // subtítulo de tópico dentro do grupo
    UI_TextStyle badge;          // selo de duração sobre a miniatura
    UI_TextStyle link_state;     // estado do link no popup
    UI_TextStyle confirm;        // "Descartar as alterações?"
    // A escala do redesenho (app_theme.c, APP_TYPE_*), usada pelas peças de app_pecas.c.
    UI_TextStyle section;      // título de seção (Literata 21)
    UI_TextStyle section_meta; // contagem discreta à direita do título de seção
    UI_TextStyle row_title;    // título de uma linha de lista (Inter Medium 15,5)
    UI_TextStyle row_body;     // corpo da interface (Inter 14)
    UI_TextStyle row_meta;     // metadado (Inter 12,5, secundário)
} App_TextStyles;

#endif // APP_TEMA_H
