// app_theme.c — a identidade visual em números: tokens de cor dos temas claro e escuro, as
// opacidades, as medidas do layout (dp) e os estilos de texto derivados dos tokens.
//
// A referência é docs/design-visual.md: mudou lá, muda aqui. Medidas que o documento não fixa
// estão marcadas como escolha do app.

// ---- Cores ---------------------------------------------------------------------------

// O vidro (docs/design-visual.md, "Fundo e vidro"): a opacidade do tom de cada superfície fixa
// sobre o fundo fosco da janela. Alto de propósito: o fundo só transparece.
static constexpr f32 APP_GLASS_SIDEBAR = 0.70f; // o menu lateral
static constexpr f32 APP_GLASS_BAR = 0.86f;     // os rodapés fixos (Edital, Questões, Simulados)

#define APP_RGB(hex) (0xFF000000u | (u32) (hex))
// `hex` com opacidade de `percent` por cento, arredondada para o alfa de 8 bits mais próximo.
#define APP_RGB_ALPHA(hex, percent) (((((u32) (percent) * 255u) + 50u) / 100u) << 24u | (u32) (hex))
// O mesmo com a opacidade em milésimos (7,5% = 75).
#define APP_RGB_PERMILLE(hex, permille) \
    (((((u32) (permille) * 255u) + 500u) / 1000u) << 24u | (u32) (hex))

static const App_Theme APP_PALETTE_DARK = {
    .dark = true,
    .bg = APP_RGB(0x0B1216u),
    .sidebar = APP_RGB(0x0F171Bu),
    .card = APP_RGB(0x172025u),
    .track = APP_RGB(0x2B363Cu),
    .track_strong = APP_RGB(0x3B474Eu),
    .border = APP_RGB(0x222D33u),
    .border_strong = APP_RGB(0x34414Au),
    .hairline = APP_RGB(0x19232Au),
    .divider = APP_RGB(0x202B31u),
    .guide = APP_RGB(0x34414Au),
    .text = APP_RGB(0xF2F6F7u),
    .text_muted = APP_RGB(0xA7B1B6u),
    .text_faint = APP_RGB(0x859299u), // ≥ 4,5:1 no fundo, no cartão e no hover deles
    .note = APP_RGB(0x9AA5ABu),
    .accent = APP_RGB(0x6DE58Cu),
    .success_text = APP_RGB(0x6DE58Cu),
    .on_accent = APP_RGB(0x071B0Cu),
    .glow = APP_RGB(0x7C8682u), // o cinza do grafite, quase neutro (sem o azul)
    .overlay = APP_RGB(0xFFFFFFu),
    .check_border = APP_RGB(0x62707Au),
    .seg_track = APP_RGB(0x080E11u),
    .seg_sel = APP_RGB(0x202B31u),
    .seg_sel_border = APP_RGB(0x34414Au),
    .knob_off = APP_RGB(0xA7B1B6u),
    .knob_off_ring = 0,
    .knob_on = APP_RGB(0x0B1216u), // bg
    .tip_bg = APP_RGB(0x1F2A30u),
    .tip_border = APP_RGB(0x34414Au),
    .tip_text = APP_RGB(0xF2F6F7u),
    .tip_hint = APP_RGB(0x95A0A6u),
    .progress_divider = APP_RGB(0x34414Au), // border_strong
    .footer = APP_RGB(0x859299u),           // text_faint
    .scrollbar = APP_RGB_ALPHA(0xFFFFFFu, 8),
    .scrollbar_active = APP_RGB_ALPHA(0xFFFFFFu, 16),
    .danger = APP_RGB(0xF96F70u), // OKLCH 0,71 / 0,17 / 22
    .scrim = APP_RGB_ALPHA(0x000000u, 55),
    .badge_bg = APP_RGB_ALPHA(0x0B1216u, 80),
    .badge_text = APP_RGB(0xF2F6F7u),
    .selection = APP_RGB_ALPHA(0xA2C8B9u, 28), // info
    .read = APP_RGB(0xDDE4E7u),
    .link = APP_RGB(0xA2C8B9u), // info
    // O verde opaco acinzentado (o azul misturava cores demais), longe do verde do feito pela cor
    // (croma 0,046 contra 0,165) e pelo matiz (169 contra 150).
    .info = APP_RGB(0xA2C8B9u),           // OKLCH 0,80 / 0,046 / 169
    .warn = APP_RGB(0xFBBA4Au),           // OKLCH 0,83 / 0,15 / 78
    .mark = APP_RGB_ALPHA(0xD6BD5Cu, 30), // #48462B sobre o fundo
    .code_inline = APP_RGB_PERMILLE(0xFFFFFFu, 75),
    .code_block = APP_RGB_ALPHA(0xFFFFFFu, 6),
    .callout_neutral = APP_RGB_PERMILLE(0xFFFFFFu, 45),
    .callout_info = APP_RGB_PERMILLE(0xA2C8B9u, 75), // #162022
    .callout_warn = APP_RGB_ALPHA(0xFBBA4Au, 9),     // #21211B
    .quote_rule = APP_RGB(0x34414Au),                // guide
    .preview_tint_alpha = 0.12f,
    .chart_dim_alpha = 0.55f,
    // As matérias (a 1ª em rosa frio: o verde é só do feito): rosa, azul, âmbar, violeta, coral e
    // ciano, vivos sobre o grafite (a lombada e o número do bloco do Cronograma, as séries).
    .subjects = {APP_RGB(0xE3A0CFu), APP_RGB(0x5EA8F2u), APP_RGB(0xF5C04Au), APP_RGB(0xB48CF2u),
                 APP_RGB(0xF2876Bu), APP_RGB(0x5FD3DEu)},
    .review = APP_RGB(0xB48CF2u), // violeta: o bloco de revisão
    .gold = APP_RGB(0xE6C25Fu),   // a estrela do material do agente
};

// Os nomes das cores das matérias, na ordem de App_Theme.subjects: as opções da escolha
// aparencia.materia.cor da personalização (db_esquema_49.sql; test_materia_cor confere).
static const char *const APP_SUBJECT_COLOR_NAMES[APP_SUBJECT_COLOR_COUNT] = {
    "rosa", "azul", "ambar", "violeta", "coral", "ciano",
};

static const App_Theme APP_PALETTE_LIGHT = {
    .dark = false,
    .bg = APP_RGB(0xF4F6F8u),
    .sidebar = APP_RGB(0xEDEFF3u),
    .card = APP_RGB(0xFFFFFFu),
    .track = APP_RGB(0xDBDEE3u),
    .track_strong = APP_RGB(0xC3C8CEu),
    .border = APP_RGB(0xE0E3E8u),
    .border_strong = APP_RGB(0xCACED4u),
    .hairline = APP_RGB(0xE5E8ECu),
    .divider = APP_RGB(0xE5E8ECu),
    .guide = APP_RGB(0xCDD1D7u),
    .text = APP_RGB(0x171B22u),
    .text_muted = APP_RGB(0x4A505Au),
    .text_faint = APP_RGB(0x61676Eu), // ≥ 4,5:1 no fundo, no cartão e no hover deles
    .note = APP_RGB(0x5D636Cu),
    .accent = APP_RGB(0x027634u),
    .success_text = APP_RGB(0x07692Fu), // o accent (4,3:1) não alcança 4,5:1 sobre o fundo
    .on_accent = APP_RGB(0xFFFFFFu),
    .glow = APP_RGB(0x747F7Au),
    .overlay = APP_RGB(0x171B22u),
    .check_border = APP_RGB(0x848891u),
    .seg_track = APP_RGB(0xE9EBEFu),
    .seg_sel = APP_RGB(0xFFFFFFu),
    .seg_sel_border = APP_RGB(0xD4D8DDu),
    .knob_off = APP_RGB(0xFFFFFFu),
    .knob_off_ring = APP_RGB(0xCACED4u), // border_strong
    .knob_on = APP_RGB(0xF4F6F8u),       // bg
    .tip_bg = APP_RGB(0x1B1F27u),
    .tip_border = 0,
    .tip_text = APP_RGB(0xF3F5F8u),
    .tip_hint = APP_RGB(0x9A9FA6u),
    .progress_divider = APP_RGB(0xE0E3E8u), // border
    .footer = APP_RGB(0x4A505Au),           // text_muted
    .scrollbar = APP_RGB_ALPHA(0x171B22u, 10),
    .scrollbar_active = APP_RGB_ALPHA(0x171B22u, 20),
    .danger = APP_RGB(0xBF232Eu), // OKLCH 0,52 / 0,19 / 24
    .scrim = APP_RGB_ALPHA(0x171B22u, 32),
    .badge_bg = APP_RGB_ALPHA(0x0F1114u, 78),
    .badge_text = APP_RGB(0xF3F5F8u),
    .selection = APP_RGB_ALPHA(0x43665Au, 18), // info
    .read = APP_RGB(0x1F232Au),
    .link = APP_RGB(0x43665Au),           // info
    .info = APP_RGB(0x43665Au),           // OKLCH 0,48 / 0,045 / 171 (5,9:1 no fundo)
    .warn = APP_RGB(0x905505u),           // OKLCH 0,51 / 0,11 / 65
    .mark = APP_RGB_ALPHA(0xFFEA6Eu, 75), // #FCED90 sobre o fundo
    .code_inline = APP_RGB_PERMILLE(0x171B22u, 55),
    .code_block = APP_RGB_PERMILLE(0x171B22u, 44),
    .callout_neutral = APP_RGB_PERMILLE(0x171B22u, 35),
    .callout_info = APP_RGB_PERMILLE(0x43665Au, 65), // #E8EDEE
    .callout_warn = APP_RGB_PERMILLE(0x905505u, 75), // #EDEAE6
    .quote_rule = APP_RGB(0xCACED4u),                // border_strong
    .preview_tint_alpha = 0.10f,
    .chart_dim_alpha = 0.72f,
    // As mesmas matizes do escuro, mais fundas para o contraste sobre o fundo claro.
    .subjects = {APP_RGB(0x96477Cu), APP_RGB(0x2468B8u), APP_RGB(0x9A6500u), APP_RGB(0x6D4BC2u),
                 APP_RGB(0xB4502Fu), APP_RGB(0x00808Au)},
    .review = APP_RGB(0x6D4BC2u),
    .gold = APP_RGB(0x9C7410u),
};

// Opacidades comuns aos dois temas (pintadas sobre o que estiver embaixo).
static constexpr f32 APP_ALPHA_HOVER = 0.045f;   // véu de hover
static constexpr f32 APP_ALPHA_PRESSED = 0.075f; // véu de pressionado

// ---- Medidas (dp) ----------------------------------------------------------------------

// Ajuste da janela (app_window_fit; docs/design-visual.md, "Janela, coluna e pontos de
// quebra"): a interface inteira acompanha o tamanho da janela. O desenho de referência é a
// janela maximizada do dono, 1920 × 1040 em unidades do sistema (pixels a 100%), com
// APP_FIT_BASE pixels por dp; as outras janelas escalam na mesma proporção, pelo lado que
// aperta mais.
static constexpr f32 APP_FIT_REFERENCE_WIDTH = 1920.0f;
static constexpr f32 APP_FIT_REFERENCE_HEIGHT = 1040.0f;
static constexpr f32 APP_FIT_BASE = 0.875f; // o menor texto (11,5 dp) fica com ≈ 10 px
// Abaixo do piso o texto fica ilegível: em janelas menores a escala para e a tela mostra mais
// conteúdo (os pontos de quebra abaixo, em dp, continuam valendo).
static constexpr f32 APP_FIT_MIN = 0.8f;
static constexpr f32 APP_FIT_MAX = 2.5f;
// Passos de 1/40: redimensionar não cria um tamanho novo de glifo e de imagem a cada pixel.
static constexpr f32 APP_FIT_STEPS = 40.0f;

// Janela e coluna.
static constexpr f32 APP_MENU_WIDTH = 240.0f;      // menu largo, com a linha da borda
static constexpr f32 APP_RAIL_WIDTH = 64.0f;       // trilho
static constexpr f32 APP_WIDE_MIN_WIDTH = 1000.0f; // abaixo disso, trilho
static constexpr f32 APP_WIDE_MIN_HEIGHT = 580.0f; // abaixo disso, trilho
// Altura do menu inteiro (largo / trilho): numa janela mais baixa, ele rola. O largo vai até a
// Configurações (y = 409, 40 de altura) e, 24 dp abaixo, o rodapé da versão (até 74 dp, com o link
// da versão nova); o trilho até a Configurações dele (y = 361, 40 de altura) e, 24 dp abaixo, o
// link da versão nova (40, com 16 embaixo).
static constexpr f32 APP_WIDE_MENU_HEIGHT = 547.0f;
static constexpr f32 APP_RAIL_MENU_HEIGHT = 481.0f;
static constexpr f32 APP_MARGIN = 56.0f;         // margem da coluna com o menu largo
static constexpr f32 APP_MARGIN_RAIL = 24.0f;    // com o trilho
static constexpr f32 APP_COMPACT_BELOW = 920.0f; // coluna menor que isso: conteúdo compacto
static constexpr f32 APP_PAGE_TOP = 40.0f;       // cabeçalho das telas do menu
static constexpr f32 APP_PAGE_TOP_COMPACT = 24.0f;
// O fim da coluna rolável: a última linha sobe acima do botão do assistente (24 de margem + 56 do
// botão + 16), nunca embaixo dele. As telas com rodapé preso somam o dele, e o rodapé flutua com
// esta mesma distância (ela compensa a folga da coluna).
static constexpr f32 APP_PAGE_END = 96.0f;

// Menu lateral.
static constexpr f32 APP_BRAND_TILE = 32.0f;
static constexpr f32 APP_LABEL_X = 60.0f;
static constexpr f32 APP_NAV_X = 12.0f;
static constexpr f32 APP_NAV_Y = 92.0f;
static constexpr f32 APP_NAV_ITEM_WIDTH = 216.0f;
static constexpr f32 APP_NAV_ITEM_HEIGHT = 40.0f;
static constexpr f32 APP_NAV_ITEM_GAP = 2.0f;
static constexpr f32 APP_NAV_RADIUS = 10.0f;
static constexpr f32 APP_NAV_ICON_X = 36.0f; // centro do ícone
static constexpr f32 APP_NAV_SEPARATOR_GAP = 12.0f;
static constexpr f32 APP_NAV_BAR_WIDTH = 3.0f;
static constexpr f32 APP_NAV_BAR_HEIGHT = 20.0f;
static constexpr f32 APP_RAIL_ITEM_Y = 56.0f;
static constexpr f32 APP_RAIL_ITEM_STEP = 42.0f;
static constexpr f32 APP_RAIL_ICON_X = 32.0f;

// Botões.
static constexpr f32 APP_BUTTON_HEIGHT = 40.0f;
static constexpr f32 APP_BUTTON_RADIUS = 10.0f;
static constexpr f32 APP_BUTTON_ICON_GAP = 8.0f;

// Cabeçalho de página.
static constexpr f32 APP_TILE = 56.0f;
static constexpr f32 APP_TILE_COMPACT = 44.0f;
static constexpr f32 APP_BLOCK_WIDTH = 320.0f; // bloco de progresso
static constexpr f32 APP_BLOCK_WIDTH_COMPACT = 168.0f;
static constexpr f32 APP_BLOCK_GAP = 32.0f; // divisor → bloco; título → divisor

// Barras.
static constexpr f32 APP_BAR_GROUP = 6.0f;
static constexpr f32 APP_BAR_BLOCK = 10.0f;

// Edital: cartões de matéria.
static constexpr f32 APP_CARD_RADIUS = 12.0f; // cartão de matéria, painel, cartão de simulado

// Matéria: grupos e linhas.
static constexpr f32 APP_GROUP_HEAD = 56.0f;
static constexpr f32 APP_GROUP_BAR = 140.0f;
static constexpr f32 APP_GROUP_BAR_MIN_WIDTH = 700.0f; // grupo mais estreito: sem barra
static constexpr f32 APP_BODY_PAD = 8.0f;
static constexpr f32 APP_GROUP_NOTE_HEIGHT = 32.0f;
static constexpr f32 APP_ROW_HEIGHT = 40.0f;
static constexpr f32 APP_ROW_NOTE_HEIGHT = 56.0f;
static constexpr f32 APP_LEVEL_INDENT = 32.0f;
static constexpr f32 APP_CHECK = 20.0f;
static constexpr f32 APP_CHECK_RADIUS = 6.0f;
static constexpr f32 APP_CHECK_BORDER = 1.5f;
static constexpr f32 APP_TALL_GROUP = 480.0f; // corpo mais alto: abre em "longo"

// Cronograma (docs/design-visual.md, "Cronograma"); o resto das medidas fica em cronograma.c.
static constexpr f32 APP_CRONO_NOTE_LINE = 20.0f; // entrelinha das notas do dia e do bloco
static constexpr f32 APP_CRONO_GOAL_LINE = 22.0f; // entrelinha do objetivo

// Estado vazio.
static constexpr f32 APP_EMPTY_TEXT_WIDTH = 560.0f;
static constexpr f32 APP_EMPTY_LINE = 22.0f; // entrelinha do texto

// Campos de texto, popup e combobox (docs/design-visual.md, "Campos e popups").
static constexpr f32 APP_FIELD_HEIGHT = 40.0f;
static constexpr f32 APP_FIELD_RADIUS = 10.0f;
static constexpr f32 APP_FIELD_PAD_X = 12.0f;
static constexpr f32 APP_FIELD_PAD_TOP = 10.0f; // campo de várias linhas
static constexpr f32 APP_FIELD_FOCUS_BORDER = 1.5f;
static constexpr f32 APP_FIELD_LINE = 20.0f; // entrelinha do campo de várias linhas
static constexpr f32 APP_CARET_WIDTH = 1.5f;
static constexpr f32 APP_CARET_HEIGHT = 18.0f;
static constexpr f32 APP_MODAL_WIDTH = 600.0f;
static constexpr f32 APP_MODAL_MARGIN = 24.0f; // da caixa às bordas da janela
static constexpr f32 APP_MODAL_RADIUS = 16.0f;
static constexpr f32 APP_MODAL_PAD = 24.0f;
static constexpr f32 APP_MODAL_ENTER_Y = 8.0f; // a caixa entra subindo 8 dp
static constexpr f32 APP_COMBO_ROW = 36.0f;
static constexpr f32 APP_COMBO_VISIBLE = 8.0f; // linhas visíveis da lista; o resto rola
static constexpr f32 APP_COMBO_PAD = 8.0f;
static constexpr f32 APP_COMBO_RADIUS = 12.0f;
static constexpr f32 APP_COMBO_GAP = 4.0f;     // do campo à lista
static constexpr f32 APP_COMBO_ENTER_Y = 4.0f; // a lista entra descendo 4 dp
static constexpr f32 APP_COMBO_INDENT = 20.0f; // por nível da árvore
static constexpr f32 APP_SPINE_WIDTH = 3.0f;   // "lombadinha" da matéria no combobox
static constexpr f32 APP_SPINE_HEIGHT = 16.0f;

// Dicas.
static constexpr f32 APP_TIP_HEIGHT = 28.0f;
static constexpr f32 APP_TIP_DELAY_MS = 400.0f;

// Painel de desempenho (F12).
static constexpr f32 APP_PERF_MARGIN = 16.0f;
static constexpr f32 APP_PERF_RADIUS = 8.0f;
static constexpr UI_Edges APP_PERF_PADDING = {
    .left = 10.0f, .top = 8.0f, .right = 10.0f, .bottom = 8.0f};
static constexpr f32 APP_PERF_LINE_GAP = 2.0f; // escolha do app: entre as duas linhas

// Escala de espaço (docs/design-visual.md, "Escala de espaço e de tipo"): dentro do bloco 4–12,
// entre elementos relacionados 16, entre grupos 32, entre seções 48. O espaço agrupa: nada de uma
// distância só para tudo.
static constexpr f32 APP_SPACE_1 = 4.0f;
static constexpr f32 APP_SPACE_2 = 8.0f;
static constexpr f32 APP_SPACE_3 = 12.0f;
static constexpr f32 APP_SPACE_4 = 16.0f;
static constexpr f32 APP_SPACE_5 = 24.0f;
static constexpr f32 APP_SPACE_6 = 32.0f;
static constexpr f32 APP_SPACE_7 = 48.0f;

// Escala tipográfica (docs/design-visual.md, "Tipografia"): seis degraus gerais, escolhidos pelo
// papel (nunca pelo número mais perto), e as exceções nomeadas. Nada abaixo de 12. O compacto desce
// um degrau só nos títulos e nos números grandes.
static constexpr f32 APP_TYPE_CAPTION = 12.0f;      // legenda, atalho, anotação auxiliar
static constexpr f32 APP_TYPE_META = 13.0f;         // metadado, descrição curta, contagem
static constexpr f32 APP_TYPE_BODY = 14.0f;         // corpo da interface, controles
static constexpr f32 APP_TYPE_ROW = 16.0f;          // título de linha, de grupo, de item
static constexpr f32 APP_TYPE_SECTION = 20.0f;      // seção, popup, bloco
static constexpr f32 APP_TYPE_PAGE = 28.0f;         // título de página
static constexpr f32 APP_TYPE_PAGE_COMPACT = 24.0f; // o mesmo no conteúdo compacto
// As exceções: a leitura (a serifada das notas e a das questões), os números grandes e a marca. A
// folha da discursiva (Literata 18, pauta 36) e as chamadas da correção têm a geometria delas.
static constexpr f32 APP_TYPE_READING = 18.0f;      // Literata, a leitura
static constexpr f32 APP_TYPE_READING_SANS = 17.0f; // Inter, o enunciado das questões
static constexpr f32 APP_TYPE_NUMBER = 28.0f;       // um número de destaque
static constexpr f32 APP_TYPE_DISPLAY = 40.0f;      // o número de uma página de resultado
static constexpr f32 APP_TYPE_HERO = 56.0f;         // o maior número de uma tela
static constexpr f32 APP_TYPE_BRAND = 17.0f;        // a marca no menu

// Peças sem moldura (app_pecas.c).
static constexpr f32 APP_SECTION_HEAD = 40.0f; // do topo do título à divisória (inclusive)
static constexpr f32 APP_ROW_RADIUS = 8.0f;    // o hover de uma linha (o raio dos controles)

// ---- Tipografia ------------------------------------------------------------------------

// Altura das maiúsculas em em (OS/2 sCapHeight): Inter 1490/2048, Literata 36pt 710/1000. O
// módulo de fontes não expõe essa métrica; test_app confere os valores rasterizando um "H".
#define APP_INTER_CAP    (1490.0f / 2048.0f)
#define APP_LITERATA_CAP 0.710f

static UI_TextStyle app_text_style(const Font_Face *font, f32 size, Color color)
{
    return (UI_TextStyle) {.font = font, .size = size, .color = color, .ellipsis = true};
}

// Os papéis da tabela "Tipografia" com as cores do tema dado; `compact` troca os tamanhos do
// conteúdo compacto. Tudo é uma linha só, cortada com reticências, menos os parágrafos.
static App_TextStyles app_text_styles(const App_Fonts *fonts, const App_Theme *theme, bool compact)
{
    const Font_Face *regular = fonts->regular;
    const Font_Face *medium = fonts->medium;
    const Font_Face *semibold = fonts->semibold;
    const Font_Face *serif = fonts->serif;
    Color text = theme->text;
    Color muted = theme->text_muted;
    App_TextStyles s = {
        .brand = app_text_style(semibold, APP_TYPE_BRAND, text),
        .context = app_text_style(regular, APP_TYPE_CAPTION, muted),
        .nav = app_text_style(medium, APP_TYPE_BODY, muted),
        .shortcut = app_text_style(medium, APP_TYPE_CAPTION, muted),
        .button = app_text_style(semibold, APP_TYPE_BODY, text),
        .button_small = app_text_style(medium, APP_TYPE_META, text),
        .tip = app_text_style(medium, APP_TYPE_META, theme->tip_text),
        .tip_hint = app_text_style(medium, APP_TYPE_CAPTION, theme->tip_hint),
        .page_title =
            app_text_style(semibold, compact ? APP_TYPE_PAGE_COMPACT : APP_TYPE_PAGE, text),
        .page_subtitle = app_text_style(regular, compact ? APP_TYPE_META : APP_TYPE_BODY, muted),
        .block_percent =
            app_text_style(semibold, compact ? APP_TYPE_SECTION : APP_TYPE_NUMBER, text),
        .block_detail = app_text_style(regular, APP_TYPE_META, muted),
        .back = app_text_style(medium, APP_TYPE_BODY, muted),
        .exam_date = app_text_style(regular, compact ? APP_TYPE_META : APP_TYPE_BODY, muted),
        .day_label = app_text_style(medium, compact ? APP_TYPE_META : APP_TYPE_BODY, muted),
        .day_number = app_text_style(medium, compact ? APP_TYPE_BODY : APP_TYPE_ROW, text),
        .crono_note = app_text_style(regular, APP_TYPE_META, muted),
        .block_title = app_text_style(semibold, compact ? APP_TYPE_ROW : APP_TYPE_SECTION, text),
        .block_meta = app_text_style(regular, compact ? APP_TYPE_META : APP_TYPE_BODY, muted),
        .crono_section = app_text_style(semibold, compact ? APP_TYPE_BODY : APP_TYPE_ROW, text),
        .crono_section_meta =
            app_text_style(regular, compact ? APP_TYPE_META : APP_TYPE_BODY, muted),
        .crono_item = app_text_style(medium, compact ? APP_TYPE_META : APP_TYPE_BODY, text),
        .crono_item_meta = app_text_style(regular, APP_TYPE_META, muted),
        .crono_special = app_text_style(semibold, compact ? APP_TYPE_ROW : APP_TYPE_SECTION, text),
        .crono_progress = app_text_style(semibold, compact ? APP_TYPE_META : APP_TYPE_BODY, text),
        .crono_percent = app_text_style(semibold, compact ? APP_TYPE_ROW : APP_TYPE_SECTION, text),
        .goal = app_text_style(regular, APP_TYPE_BODY, text),
        .empty_command = app_text_style(medium, APP_TYPE_BODY, text),
        .card_percent = app_text_style(semibold, APP_TYPE_ROW, text),
        .footer = app_text_style(regular, APP_TYPE_META, theme->footer),
        .group_name = app_text_style(semibold, APP_TYPE_ROW, text),
        .group_note = app_text_style(regular, APP_TYPE_META, muted),
        .row_label = app_text_style(regular, APP_TYPE_ROW, text),
        .topic_label = app_text_style(medium, APP_TYPE_ROW, text),
        .row_note = app_text_style(regular, APP_TYPE_META, theme->note),
        .count = app_text_style(medium, APP_TYPE_META, muted),
        .empty_title = app_text_style(serif, APP_TYPE_SECTION, text),
        .empty_text = app_text_style(regular, APP_TYPE_BODY, muted),
        .segment = app_text_style(medium, APP_TYPE_META, muted),
        .key = app_text_style(medium, APP_TYPE_CAPTION, text),
        .credits = app_text_style(regular, APP_TYPE_META, muted),
        .notice = app_text_style(regular, APP_TYPE_META, text),
        .perf = app_text_style(medium, APP_TYPE_CAPTION, theme->tip_text),
        .field = app_text_style(regular, APP_TYPE_BODY, text),
        .field_label = app_text_style(medium, APP_TYPE_META, text),
        .field_optional = app_text_style(regular, APP_TYPE_META, muted),
        .field_counter = app_text_style(regular, APP_TYPE_META, muted),
        .field_error = app_text_style(regular, APP_TYPE_META, theme->danger),
        .modal_title = app_text_style(serif, APP_TYPE_SECTION, text),
        .combo_item = app_text_style(regular, APP_TYPE_BODY, text),
        .combo_strong = app_text_style(semibold, APP_TYPE_BODY, text),
        .combo_path = app_text_style(regular, APP_TYPE_META, muted),
        .combo_empty = app_text_style(regular, APP_TYPE_BODY, muted),
        .material_title = app_text_style(semibold, APP_TYPE_ROW, text), // 16 também no compacto
        .material_meta = app_text_style(regular, APP_TYPE_META, muted),
        .material_note = app_text_style(regular, APP_TYPE_BODY, theme->note),
        .material_topic = app_text_style(medium, APP_TYPE_META, muted),
        .badge = app_text_style(semibold, APP_TYPE_CAPTION, theme->badge_text),
        .link_state = app_text_style(regular, APP_TYPE_META, muted),
        .confirm = app_text_style(medium, APP_TYPE_BODY, text),
        .section = app_text_style(serif, APP_TYPE_SECTION, text),
        .section_meta = app_text_style(regular, APP_TYPE_META, muted),
        .row_title = app_text_style(medium, APP_TYPE_ROW, text),
        .row_body = app_text_style(regular, APP_TYPE_BODY, text),
        .row_meta = app_text_style(regular, APP_TYPE_META, muted),
    };
    // Parágrafos: quebram por palavras; o texto do estado vazio tem entrelinha de 22 dp.
    s.empty_text.ellipsis = false;
    s.empty_text.wrap = UI_WRAP_WORDS;
    s.empty_text.line_height =
        APP_EMPTY_LINE / font_vmetrics(regular, s.empty_text.size).line_height;
    // Notas e objetivos do Cronograma: entrelinhas de 20 e 22 dp.
    s.crono_note.ellipsis = false;
    s.crono_note.wrap = UI_WRAP_WORDS;
    s.crono_note.line_height =
        APP_CRONO_NOTE_LINE / font_vmetrics(regular, s.crono_note.size).line_height;
    s.goal.ellipsis = false;
    s.goal.wrap = UI_WRAP_WORDS;
    s.goal.line_height = APP_CRONO_GOAL_LINE / font_vmetrics(regular, s.goal.size).line_height;
    s.credits.ellipsis = false;
    s.credits.wrap = UI_WRAP_WORDS;
    s.notice.ellipsis = false;
    s.notice.wrap = UI_WRAP_WORDS;
    s.perf.ellipsis = false;
    return s;
}
