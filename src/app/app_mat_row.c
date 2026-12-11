// app_mat_row.c — o que a aba Materiais e o Cronograma desenham igual numa linha de material: a
// prévia 16:9 (a miniatura guardada do YouTube ou a imagem padronizada do tipo, com o selo de
// duração), a linha de apoio "Tipo · duração · origem" e os controles Estudado e Acessar. Tirado de
// screens/materiais.c para o bloco aberto do Cronograma (que vem antes na unidade) mostrar a mesma
// linha compacta sem copiar o desenho.

// Prévias (dp): a grande da aba e a compacta (a do Cronograma e da aba estreita).
#define MAT_PREVIEW_WIDTH     160.0f
#define MAT_PREVIEW_HEIGHT    90.0f
#define MAT_PREVIEW_COMPACT_W 112.0f
#define MAT_PREVIEW_COMPACT_H 63.0f
#define MAT_CONTROL           32.0f // a altura do Acessar, do lápis e da pílula de Estudado
// A linha do material (a matéria e a busca) tem altura constante (a lista virtual não mede): o
// texto cabe em 92 dp em qualquer combinação; com as ações numa faixa embaixo (o estreito), mais 8
// + 36.
#define MAT_ROW_H         116.0f
#define MAT_ROW_STACKED_H 160.0f
#define MAT_DESC_MAX_W    720.0f // a medida da descrição
#define MAT_RIGHT_PAD     20.0f  // dos controles à borda direita da linha
#define MAT_ACCESS_ICON_W 36.0f  // o Acessar só com o ícone (compacto)

enum : u32 {
    MAT_PROP_THUMB = 120, // miniatura que chega (alfa)
    MAT_PROP_PENCIL,      // o lápis aparecendo
    MAT_PROP_GONE,        // a altura da linha (excluída fecha; criada abre)
    MAT_PROP_GONE_ALPHA,
    MAT_PROP_LABEL, // o título de um estudado vai a muted
    MAT_PROP_CHEVRON,
    MAT_PROP_DONE_ALPHA, // ✓ de grupo completo
    MAT_PROP_DONE_SCALE,
    MAT_PROP_GROUP_ALIVE, // o grupo que esvaziou fecha inteiro
};

// Uma prévia 16:9 (docs/design-visual.md, "Materiais › Prévias") posta em (x, y) no pai: a
// miniatura guardada do YouTube ou a imagem padronizada do tipo, com o selo de duração nos vídeos.
typedef struct Mat_Preview {
    f32 x, y, width, height;
    Str8 type;          // a chave do tipo
    Str8 title;         // o título: a inicial dele é o desenho da imagem padronizada
    Str8 label;         // o domínio do link, que rotula um "Outro" (vazio: "Outro")
    bool empty;         // a prévia vazia do popup (antes de haver tipo)
    Color color;        // a cor da matéria (ou text_muted)
    Str8 video;         // id do YouTube (a chave da miniatura no cache de imagens)
    Str8 thumbnail;     // bytes JPEG; vazio = os do banco (thumbnail_size), ou a imagem padronizada
    u32 thumbnail_size; // bytes da miniatura no banco (Db_Material.thumbnail_size), que o passo de
                        // dados lê quando o cache de imagens não a tem; 0 = nenhuma
    UI_Id fade_id;      // chave da miniatura que chega (alfa em curto)
    i32 seconds; // o selo da duração (fora do vídeo, o tempo estimado: "~45 min"); 0 = nenhum
    bool own;    // feito pelo agente (Db_Material.own): a estrela dourada no canto
} Mat_Preview;

// A estrela dourada do material feito pelo agente (app_estrela.c, que vem depois na unidade).
static void app_star(App *app, f32 x, f32 y, f32 size, Color color);

// O rótulo da imagem padronizada: o nome do tipo; num "Outro", o domínio do link (`label`), se há.
static Str8 mat_preview_label(const Mat_Preview *p)
{
    if (str8_equal(p->type, S8("video"))) {
        return S8("Vídeo");
    }
    if (str8_equal(p->type, S8("pdf"))) {
        return S8("PDF");
    }
    if (str8_equal(p->type, S8("legislacao"))) {
        return S8("Legislação");
    }
    return p->label.len > 0 ? p->label : S8("Outro");
}

// A imagem padronizada de um material sem miniatura (docs/design-visual.md, "Materiais ›
// Prévias"): só tipografia sobre o fundo neutro. A inicial do título em Literata, grande, e o
// rótulo (PDF, Vídeo, o domínio ou Outro) em Inter pequeno embaixo. Sem ícone, sem cor de matéria.
static void mat_typographic(App *app, const Mat_Preview *p)
{
    const App_Theme *theme = app->theme;
    f32 k = p->width / MAT_PREVIEW_WIDTH;
    f32 pad = 14.0f * k;
    UTF8Decode first = p->title.len > 0 ? utf8_decode(p->title.data, p->title.len)
                                        : (UTF8Decode) {.codepoint = '?', .size = 1};
    u32 letter = first.codepoint;
    if (letter >= 'a' && letter <= 'z') {
        letter -= 32u; // maiúscula: as acentuadas minúsculas são raras no começo de um título
    }
    u8 bytes[4];
    Str8 initial = str8_copy(app->frame_arena, str8(bytes, utf8_encode(letter, bytes)));
    UI_TextStyle big = app->text.material_title;
    big.font = app->fonts.serif; // a inicial grande, na serifa dos títulos
    big.size = 48.0f * k;
    big.color = app_alpha(theme->text, 0.82f);
    f32 big_base = app_baseline_center(app, 0.0f, p->height * 0.62f, &big);
    app_text_box(app, initial, &big, pad, big_base, p->width - 2.0f * pad, UI_ALIGN_START);
    UI_TextStyle small_style = app->text.material_meta;
    small_style.size = MAX(10.5f, 12.0f * k);
    small_style.color = theme->text_muted;
    f32 base = app_baseline_center(app, p->height * 0.66f, p->height * 0.34f, &small_style);
    app_text_box(app, mat_preview_label(p), &small_style, pad, base, p->width - 2.0f * pad,
                 UI_ALIGN_START);
}

// As imagens de PDF, Legislação e Outro (assets/images/, desenhos do MentorIA feitos por
// scripts/gerar_imagens_material.py): PNG de 512 × 512, decodificadas e reduzidas uma vez por
// tamanho (app_image).
static const u8 MAT_IMAGE_PDF[] = {
#embed "../../assets/images/material-pdf.png"
};
static const u8 MAT_IMAGE_LAW[] = {
#embed "../../assets/images/material-legislacao.png"
};
static const u8 MAT_IMAGE_OTHER[] = {
#embed "../../assets/images/material-outro.png"
};

// A imagem do tipo, centrada na prévia (68% da altura). false: o tipo não tem imagem (o vídeo sem
// miniatura fica com a tipográfica).
static bool mat_type_image(App *app, const Mat_Preview *p)
{
    Str8 file = {0};
    Str8 name = {0};
    if (str8_equal(p->type, S8("pdf"))) {
        file = str8(MAT_IMAGE_PDF, sizeof(MAT_IMAGE_PDF));
        name = S8("tipo:pdf");
    } else if (str8_equal(p->type, S8("legislacao"))) {
        file = str8(MAT_IMAGE_LAW, sizeof(MAT_IMAGE_LAW));
        name = S8("tipo:legislacao");
    } else if (!str8_equal(p->type, S8("video"))) {
        file = str8(MAT_IMAGE_OTHER, sizeof(MAT_IMAGE_OTHER));
        name = S8("tipo:outro");
    } else {
        return false;
    }
    UI_State *ui = app->ui;
    f32 side = floorf(p->height * 0.68f);
    i32 px = ui_px_size(ui, side);
    Str8 key = str8_fmt(app->frame_arena, "%.*s:%d", (int) name.len, (const char *) name.data, px);
    Bitmap image = {0};
    if (!app_image(app, key, file, px, px, &image)) {
        return false; // o PNG embutido é conferido nos testes; aqui, só não desenha
    }
    UI_Style box = app_place((p->width - side) * 0.5f, (p->height - side) * 0.5f, side, side);
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &box)
    {
        ui_image(ui, image, &(UI_ImageStyle) {.width = side, .height = side});
    }
    return true;
}

static void mat_preview(App *app, const Mat_Preview *p)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool small = p->width < 140.0f;
    f32 radius = small ? 6.0f : 8.0f;
    // A miniatura, decodificada uma vez por tamanho (app_image). Com os bytes na mão (o bloco do
    // Cronograma, o popup), decodifica aqui; sem eles (as listas de Materiais, que trazem só o
    // tamanho), pede ao passo de dados seguinte (app_mat_thumb_want), que lê os bytes do banco e
    // decodifica antes do desenho. Bytes que não decodificam saem do banco (a fila busca de novo)
    // na primeira tentativa: o desenho só anota o vídeo, e o passo de dados grava (materiais_tick).
    Bitmap image = {0};
    bool has_image = false;
    bool waiting = false; // os bytes vêm no próximo passo de dados
    u32 size = p->thumbnail.len > 0 ? (u32) p->thumbnail.len : p->thumbnail_size;
    if (size > 0 && p->video.len > 0) {
        Str8 key = app_mat_thumb_key(app->frame_arena, p->video, size);
        i32 px_w = ui_px_size(ui, p->width);
        i32 px_h = ui_px_size(ui, p->height);
        if (p->thumbnail.len > 0) {
            u32 decoded = app->images.decoded;
            has_image = app_image(app, key, p->thumbnail, px_w, px_h, &image);
            if (!has_image && app->images.decoded != decoded) {
                app_mat_thumbnail_broken(app, p->video);
            }
        } else if (app_image_cached(app, key, px_w, px_h, &image)) {
            has_image = image.pixels != nullptr;
        } else {
            waiting = true;
            app_mat_thumb_want(app, p->video, size, px_w, px_h);
        }
    }
    // A chegada por alfa é a da miniatura que veio depois da prévia padronizada (a rede); a que só
    // espera a leitura do banco aparece pronta, como se os bytes já estivessem na memória.
    f32 alpha = has_image ? 1.0f : 0.0f;
    bool shown = !waiting; // sem animação de antes, o quadro da espera mostra só o fundo
    if (p->fade_id != 0 && waiting) {
        shown = ui_anim_f32_keep(ui, p->fade_id, MAT_PROP_THUMB, &alpha);
    } else if (p->fade_id != 0) {
        alpha = ui_anim_f32(ui, p->fade_id, MAT_PROP_THUMB, has_image ? 1.0f : 0.0f,
                            ui_motion(UI_DURATION_SHORT));
    }
    UI_Style frame = app_place(p->x, p->y, p->width, p->height);
    UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &frame)
    {
        app_rect(app, 0.0f, 0.0f, p->width, p->height,
                 p->empty ? app_alpha(p->color, theme->preview_tint_alpha) : theme->track, radius);
        if (p->empty) {
            app_icon(app, app->icons[APP_ICON_IMAGE], 22.0f * p->width / MAT_PREVIEW_WIDTH,
                     app_alpha(p->color, 0.45f), p->width * 0.5f, p->height * 0.5f);
        } else if (shown && alpha < 1.0f && !mat_type_image(app, p)) {
            mat_typographic(app, p);
        }
        if (has_image && alpha > 0.0f) {
            UI_Style box = app_place(0.0f, 0.0f, p->width, p->height);
            box.fade = 1.0f - alpha;
            UI_NODE(ui, 0, UI_NODE_ABSOLUTE, &box)
            {
                ui_image(
                    ui, image,
                    &(UI_ImageStyle) {
                        .width = p->width, .height = p->height, .radius = radius, .opaque = true});
            }
        }
        if (p->own && !p->empty) {
            // O material que o agente fez: a estrela dourada no canto de cima, sutil.
            f32 star = small ? 13.0f : 16.0f;
            f32 inset = small ? 5.0f : 6.0f;
            app_star(app, p->width - inset - star, inset, star, theme->gold);
        }
        if (p->seconds > 0 && !p->empty && str8_equal(p->type, S8("video"))) {
            // A duração do vídeo é a que o agente ou o dono declarou (o app não a busca no
            // YouTube). O selo é só do vídeo: num documento a duração é estimativa de estudo e vai
            // na linha de apoio, "~45 min".
            Str8 text = app_mat_format_duration(app->frame_arena, p->seconds);
            const UI_TextStyle *style = &app->text.badge;
            f32 h = small ? 16.0f : 18.0f;
            f32 w = app_measure(style, text) + 12.0f;
            f32 bx = p->width - 6.0f - w;
            f32 by = p->height - 6.0f - h;
            app_rect(app, bx, by, w, h, theme->badge_bg, 5.0f);
            app_text_fit(app, text, style, bx + 6.0f, app_baseline_center(app, by, h, style));
        }
    }
}

// A linha de apoio: "Tipo · origem" e, fora do vídeo (cujo selo está na prévia), o tempo estimado,
// "~45 min" (e "indisponível no YouTube" num vídeo removido).
static Str8 mat_support_line(App *app, const Db_Material *m)
{
    Arena *arena = app->frame_arena;
    Str8List parts = {0};
    str8_list_push(arena, &parts, m->playlist ? S8("Lista de vídeos") : m->type_name);
    if (m->origin.len > 0) {
        str8_list_push(arena, &parts, m->origin);
    }
    if (m->seconds > 0 && !str8_equal(m->type, S8("video"))) {
        Str8 time = app_mat_format_duration(arena, m->seconds);
        str8_list_push(arena, &parts,
                       str8_fmt(arena, "~%.*s", (int) time.len, (const char *) time.data));
    }
    // O YouTube já respondeu (nada mais a buscar) e não deu título nem miniatura: removido ou
    // privado. Sem isto, é igual a um vídeo cuja miniatura ainda não chegou.
    if (m->youtube.len > 0 && !m->fetching && m->youtube_title.len == 0 && m->thumbnail_size == 0) {
        str8_list_push(arena, &parts, S8("indisponível no YouTube"));
    }
    return str8_list_join(arena, &parts, S8(" · "));
}

// Os controles Estudado e Acessar de uma linha de material da aba: o Acessar fantasma (o contorno
// em cada linha pesava como o "Cadastrar material"; `text_muted`, `text` e o véu no hover e no
// foco; só o ícone no compacto, 36 × 32) com a borda direita em `right`, e à esquerda dele a pílula
// de Estudado (caixa de 20 e o rótulo; só a caixa no compacto). Os controles ficam centrados na
// faixa de `height` que começa em `top`. `*_stop`: o controle é parada do Tab (a aba usa uma parada
// só para a tabela inteira).
typedef struct Mat_Controls {
    f32 right;
    f32 top;
    f32 height;
    UI_Id studied_id, access_id;
    bool studied;
    bool row_hover; // o mouse está na linha: a caixa de marcar aparece em hover
    bool studied_stop, access_stop;
    bool labeled; // os rótulos "Estudado" e "Acessar" (sem eles, só a caixa e o ícone, com a dica)
} Mat_Controls;

// A largura do Acessar (só o ícone sem rótulo).
static f32 mat_access_width(const App *app, bool labeled)
{
    return labeled ? 11.0f + 8.0f + app_measure(&app->text.button_small, S8("Acessar")) + 24.0f
                   : MAT_ACCESS_ICON_W;
}

// A largura da pílula de Estudado mais o espaço até o Acessar.
static f32 mat_studied_width(const App *app, bool labeled)
{
    // As medidas de mat_controls: do Acessar à borda esquerda da pílula.
    return labeled
               ? 24.0f + APP_CHECK + 8.0f + app_measure(&app->text.count, S8("Estudado")) + 10.0f
               : 16.0f + APP_CHECK + 6.0f;
}

// Devolve o x da borda esquerda da pílula de Estudado.
static f32 mat_controls(App *app, const Mat_Controls *c)
{
    UI_State *ui = app->ui;
    const App_Theme *theme = app->theme;
    bool compact = !c->labeled;
    f32 mid = c->top + c->height * 0.5f;
    App_Button access = {
        .kind = APP_BUTTON_GHOST,
        .icon = app->icons[APP_ICON_EXTERNAL],
        .icon_size = 11.0f,
        .text = &app->text.button_small,
        .flags = UI_NODE_ABSOLUTE,
        .skip_tab = !c->access_stop,
    };
    f32 access_width = mat_access_width(app, c->labeled);
    if (compact) {
        access.tip = S8("Acessar");
        access.tip_hint = S8("Enter");
    } else {
        access.label = S8("Acessar");
    }
    f32 access_x = c->right - access_width;
    access.box = app_place(access_x, mid - 16.0f, access_width, MAT_CONTROL);
    access.box.radius = ui_corners_all(8.0f);
    (void) app_button(app, c->access_id, &access);

    UI_Signal s = ui_signal(ui, c->studied_id);
    Str8 label = S8("Estudado");
    f32 label_width = compact ? 0.0f : app_measure(&app->text.count, label);
    f32 check_x =
        compact ? access_x - 16.0f - APP_CHECK : access_x - 24.0f - label_width - 8.0f - APP_CHECK;
    f32 pill_pad = compact ? 6.0f : 10.0f;
    f32 pill_x = check_x - pill_pad;
    f32 pill_width = compact ? APP_CHECK + 2.0f * pill_pad : APP_CHECK + 8.0f + label_width + 20.0f;
    UI_Style pill = app_place(pill_x, mid - 16.0f, pill_width, MAT_CONTROL);
    pill.radius = ui_corners_all(8.0f);
    pill.background = app_veil(app, c->studied_id, s.hovered, s.pressed && s.hovered);
    u32 flags = UI_NODE_ABSOLUTE | UI_NODE_CLICKABLE | (c->studied_stop ? UI_NODE_FOCUSABLE : 0u);
    UI_NODE(ui, c->studied_id, flags, &pill)
    {
        ui_semantic(ui, &(UI_Semantic) {.role = UI_ROLE_CHECKBOX,
                                        .name = S8("Estudado"),
                                        .states = c->studied ? (u16) UI_SEM_CHECKED : 0});
        app_checkbox(app, c->studied_id, pill_pad, 6.0f, c->studied, s.hovered || c->row_hover);
        if (!compact) {
            UI_TextStyle text = app->text.count;
            text.color = ui_anim_color(ui, c->studied_id, APP_PROP_TEXT,
                                       s.hovered ? theme->text : theme->text_muted,
                                       app_hover_motion(s.hovered));
            app_text_fit(app, label, &text, pill_pad + APP_CHECK + 8.0f,
                         app_baseline_center(app, 0.0f, MAT_CONTROL, &text));
        } else {
            app_tip(app, c->studied_id, s.hovered, APP_TIP_BELOW, pill_width, MAT_CONTROL, 8.0f,
                    S8("Estudado"), S8("Espaço"));
        }
    }
    return pill_x;
}
