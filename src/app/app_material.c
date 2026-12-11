// app_material.c — a aba Materiais e o banco: formatos de duração, o que o app deduz de um link, a
// carga do resumo e da matéria aberta (db_load_material_overview, db_load_material_materia),
// Estudado, excluir e desfazer, e a fila do cache do YouTube (brain/API/banco-de-dados.md, "O cache
// do YouTube").
//
// As cargas acontecem no passo de dados da tela (materiais_load, antes da construção): ao entrar,
// quando um material mudou (a geração do domínio; com o popup aberto, espera ele fechar) e quando o
// próprio app gravou algo que muda a lista (salvar, uma miniatura que chegou: `dirty`). Marcar
// Estudado, excluir e desfazer mudam o banco e, se deu certo, a cópia em memória, sem reler: a
// linha excluída fica em memória marcada (`gone`) e fecha animada, e o Desfazer a reabre.
//
// O cache do YouTube anda sozinho, com qualquer tela aberta (app_mat_youtube_dispatch, no começo do
// quadro): pede a fila ao banco (db_youtube_queue) ao abrir o app, quando outro processo grava e a
// cada resposta, manda os pedidos à plataforma sem repetir um que ainda está em andamento, grava
// cada resposta (db_youtube_store) e, sem nada a buscar agora, dorme até a próxima tentativa adiada
// (`next_at`). Uma falha passageira adia aquele vídeo (1, 4, 16... minutos, no banco); a primeira
// resposta boa depois de uma falta de rede antecipa os adiados. Nada aqui espera: a resposta chega
// num quadro seguinte.

#define APP_MAT_LINK_DELAY_US 200000u  // o link é reconhecido 200 ms depois da última tecla
#define APP_MAT_QUEUE_BATCH   6u       // vídeos pedidos à fila de uma vez
#define APP_MAT_BUSY_WAIT_US  2000000u // a fila parada pela trava de outro processo tenta de novo
#define APP_MAT_POPUP_SLOTS   2u       // pedidos de rede guardados para o popup
#define APP_MAT_ANTICIPATE    8u       // passos da antecipação quando a rede volta

// ---- Durações ----------------------------------------------------------------------------------

// O formato das durações do app (app_format_minutes: aqui era "2h16"): "42 min" abaixo de uma hora
// (no mínimo "1 min"), "1 h 5 min" e "2 h" acima, arredondado ao minuto mais próximo.
static Str8 app_mat_format_duration(Arena *arena, i64 seconds)
{
    return app_format_minutes(arena, MAX((i64) 1, (seconds + 30) / 60));
}

// O campo Duração normalizado: com segundos, "42:18" ou "1:05:30"; sem, "35 min", "1 h 20 min" ou
// "2 h" (o formato do app, que o campo também lê).
// 0 = vazio.
static Str8 app_mat_duration_field(Arena *arena, i32 seconds)
{
    if (seconds <= 0) {
        return (Str8) {0};
    }
    i32 hours = seconds / 3600;
    i32 minutes = seconds / 60 % 60;
    i32 rest = seconds % 60;
    if (rest != 0) {
        if (hours > 0) {
            return str8_fmt(arena, "%d:%02d:%02d", hours, minutes, rest);
        }
        return str8_fmt(arena, "%d:%02d", minutes, rest);
    }
    return app_format_minutes(arena, hours * 60 + minutes); // "35 min", "1 h 20 min", "2 h"
}

// Lê um número de até 6 algarismos em text[*at]; false sem algarismo.
static bool app_mat_number(Str8 text, u64 *at, i32 *value)
{
    u64 begin = *at;
    i32 result = 0;
    while (*at < text.len && text.data[*at] >= '0' && text.data[*at] <= '9' && *at - begin < 6) {
        result = result * 10 + (i32) (text.data[*at] - '0');
        (*at)++;
    }
    *value = result;
    return *at > begin && (*at == text.len || text.data[*at] < '0' || text.data[*at] > '9');
}

// `text` em text[*at] (ASCII minúsculo): avança e devolve true.
static bool app_mat_word(Str8 text, u64 *at, const char *word)
{
    Str8 w = str8_cstr(word);
    if (text.len - *at < w.len || memcmp(text.data + *at, w.data, w.len) != 0) {
        return false;
    }
    *at += w.len;
    return true;
}

// O campo Duração (docs/design-visual.md, "Materiais"): "35" (minutos), "35 min", "35min", "35m",
// "42:18" (min:s), "1:05:30" (h:min:s), "1h", "1h20", "1h 20", "1h20min", "1 h 20 min", sem
// diferença de espaços e de caixa; em m:s e h:m:s, minutos e segundos abaixo de 60. Vazio vale 0
// (sem duração). false para o ilegível, zero ou acima de 99:59:59.
static bool app_mat_parse_duration(Str8 text, i32 *seconds)
{
    *seconds = 0;
    u8 buffer[32];
    u64 len = 0;
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c == ' ' || c == '\t') {
            continue;
        }
        if (len == sizeof(buffer)) {
            return false;
        }
        buffer[len++] = c >= 'A' && c <= 'Z' ? (u8) (c - 'A' + 'a') : c;
    }
    if (len == 0) {
        return true;
    }
    Str8 s = str8(buffer, len);
    u64 at = 0;
    i32 first = 0;
    if (!app_mat_number(s, &at, &first)) {
        return false;
    }
    i64 total = 0;
    if (at == s.len) {
        total = (i64) first * 60; // só o número: minutos
    } else if (s.data[at] == ':') {
        i32 second = 0;
        at++;
        u64 begin = at;
        if (!app_mat_number(s, &at, &second) || at - begin != 2 || second >= 60) {
            return false;
        }
        if (at == s.len) {
            if (first >= 60) {
                return false;
            }
            total = (i64) first * 60 + second; // m:s
        } else {
            i32 third = 0;
            at++;
            begin = at;
            if (s.data[at - 1] != ':' || !app_mat_number(s, &at, &third) || at - begin != 2 ||
                third >= 60 || at != s.len) {
                return false;
            }
            total = (i64) first * 3600 + (i64) second * 60 + third; // h:m:s
        }
    } else if (s.data[at] == 'h') {
        at++;
        total = (i64) first * 3600;
        if (at < s.len) {
            i32 minutes = 0;
            if (!app_mat_number(s, &at, &minutes) || minutes >= 60) {
                return false;
            }
            (void) (app_mat_word(s, &at, "min") || app_mat_word(s, &at, "m"));
            if (at != s.len) {
                return false;
            }
            total += (i64) minutes * 60;
        }
    } else if (app_mat_word(s, &at, "min") || app_mat_word(s, &at, "m")) {
        if (at != s.len) {
            return false;
        }
        total = (i64) first * 60;
    } else {
        return false;
    }
    if (total <= 0 || total > DB_MATERIAL_MAX_SECONDS) {
        return false;
    }
    *seconds = (i32) total;
    return true;
}

// ---- Links -------------------------------------------------------------------------------------

// Caminho completo de arquivo: "/...", "C:\...", "C:/..." ou "\\servidor\..." (a regra do banco).
static bool app_mat_is_local_path(Str8 link)
{
    if (link.len >= 1 && link.data[0] == '/') {
        return true;
    }
    if (link.len >= 2 && link.data[0] == '\\' && link.data[1] == '\\') {
        return true;
    }
    u8 c = link.len >= 3 ? (u8) (link.data[0] | 0x20u) : 0;
    return c >= 'a' && c <= 'z' && link.data[1] == ':' &&
           (link.data[2] == '\\' || link.data[2] == '/');
}

static bool app_mat_is_web(Str8 link)
{
    return str8_starts_with(link, S8("http://")) || str8_starts_with(link, S8("https://")) ||
           str8_starts_with(link, S8("HTTP://")) || str8_starts_with(link, S8("HTTPS://"));
}

// O nome do arquivo de um caminho (depois da última / ou \).
static Str8 app_mat_file_name(Str8 path)
{
    u64 at = path.len;
    while (at > 0 && path.data[at - 1] != '/' && path.data[at - 1] != '\\') {
        at--;
    }
    return str8_skip(path, at);
}

// O domínio de um link http(s), sem "www." e sem porta ("planalto.gov.br").
static Str8 app_mat_domain(Str8 link)
{
    u64 start = str8_find(link, S8("://"), 0);
    if (start >= link.len) {
        return (Str8) {0};
    }
    Str8 rest = str8_skip(link, start + 3);
    u64 end = 0;
    while (end < rest.len && rest.data[end] != '/' && rest.data[end] != '?' &&
           rest.data[end] != '#' && rest.data[end] != ':') {
        end++;
    }
    Str8 host = str8_prefix(rest, end);
    if (host.len > 4 && (host.data[0] | 0x20u) == 'w' && (host.data[1] | 0x20u) == 'w' &&
        (host.data[2] | 0x20u) == 'w' && host.data[3] == '.') {
        host = str8_skip(host, 4);
    }
    return host;
}

// O texto termina com o sufixo ASCII minúsculo `lower`, sem diferença de caixa.
static bool app_mat_ends_nocase(Str8 text, const char *lower)
{
    Str8 suffix = str8_cstr(lower);
    if (text.len < suffix.len) {
        return false;
    }
    for (u64 i = 0; i < suffix.len; i++) {
        u8 c = text.data[text.len - suffix.len + i];
        if ((c >= 'A' && c <= 'Z' ? (u8) (c + 32) : c) != suffix.data[i]) {
            return false;
        }
    }
    return true;
}

// Espaço das pontas de um link colado: o ASCII, os do Unicode e o BOM.
static bool app_mat_is_space(u32 c)
{
    return c == ' ' || (c >= 0x09 && c <= 0x0D) || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200B) || c == 0x2028 || c == 0x2029 || c == 0x202F ||
           c == 0x205F || c == 0x3000 || c == 0xFEFF;
}

static i32 app_mat_hex(u8 c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    c = (u8) (c | 0x20u);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// O link como o popup o grava (brain/API/banco-de-dados.md, "No app e na plataforma"): sem os
// espaços das pontas; "file://" (ou "file://localhost") seguido de "/" vira o caminho, com %XX
// decodificado (UTF-8 válido; senão fica como está) e, em "/C:/...", sem a primeira barra; um texto
// que começa por "www." (sem espaço) ganha "https://". Em `arena`, ou uma fatia de `link`.
static Str8 app_mat_normalize_link(Arena *arena, Str8 link)
{
    while (link.len > 0) {
        UTF8Decode d = utf8_decode(link.data, link.len);
        if (!app_mat_is_space(d.codepoint)) {
            break;
        }
        link = str8_skip(link, d.size);
    }
    while (link.len > 0) {
        u64 start = link.len - 1;
        while (start > 0 && (link.data[start] & 0xC0u) == 0x80u) {
            start--;
        }
        UTF8Decode d = utf8_decode(link.data + start, link.len - start);
        if (!app_mat_is_space(d.codepoint)) {
            break;
        }
        link = str8_prefix(link, start);
    }
    Str8 path = {0};
    if (str8_starts_with(link, S8("file://localhost/"))) {
        path = str8_skip(link, 16);
    } else if (str8_starts_with(link, S8("file:///"))) {
        path = str8_skip(link, 7);
    }
    if (path.len > 0) {
        u8 *out = PUSH_ARRAY(arena, u8, path.len);
        u64 n = 0;
        for (u64 i = 0; i < path.len; i++) {
            i32 hi = i + 2 < path.len && path.data[i] == '%' ? app_mat_hex(path.data[i + 1]) : -1;
            i32 lo = hi >= 0 ? app_mat_hex(path.data[i + 2]) : -1;
            if (lo >= 0) {
                out[n++] = (u8) (hi * 16 + lo);
                i += 2;
            } else {
                out[n++] = path.data[i];
            }
        }
        Str8 decoded = str8(out, n);
        if (!utf8_is_valid(decoded) || memchr(decoded.data, 0, decoded.len) != nullptr) {
            return link; // a conferência do link diz o que há de errado
        }
        u8 drive = decoded.len >= 4 ? (u8) (decoded.data[1] | 0x20u) : 0;
        if (drive >= 'a' && drive <= 'z' && decoded.data[2] == ':' &&
            (decoded.data[3] == '/' || decoded.data[3] == '\\')) {
            decoded = str8_skip(decoded, 1); // "/C:/..." → "C:/..."
        }
        return decoded;
    }
    if (str8_starts_with(link, S8("www.")) && memchr(link.data, ' ', link.len) == nullptr) {
        return str8_fmt(arena, "https://%.*s", (int) link.len, (const char *) link.data);
    }
    return link;
}

// O tipo deduzido do link (a chave em material_tipo), ou vazio (nada a deduzir): YouTube é vídeo;
// ".pdf" é PDF; outro http(s) ou arquivo local é outro (vídeo para .mp4, .mkv, .webm, .mov,
// .avi e .m4v).
static Str8 app_mat_deduce_type(Str8 link)
{
    if (link.len == 0) {
        return (Str8) {0};
    }
    if (db_youtube_id(link, nullptr).len > 0) {
        return S8("video");
    }
    bool web = app_mat_is_web(link);
    bool local = app_mat_is_local_path(link);
    if (!web && !local) {
        return (Str8) {0};
    }
    // O caminho sem a consulta nem o fragmento.
    Str8 path = link;
    for (u64 i = 0; web && i < path.len; i++) {
        if (path.data[i] == '?' || path.data[i] == '#') {
            path = str8_prefix(path, i);
            break;
        }
    }
    if (app_mat_ends_nocase(path, ".pdf")) {
        return S8("pdf");
    }
    if (web) {
        return S8("outro");
    }
    const char *videos[] = {".mp4", ".mkv", ".webm", ".mov", ".avi", ".m4v"};
    for (u32 i = 0; i < ARRAY_COUNT(videos); i++) {
        if (app_mat_ends_nocase(path, videos[i])) {
            return S8("video");
        }
    }
    return S8("outro");
}

// ---- Instantes ---------------------------------------------------------------------------------

// ---- Cópias em buffers fixos -------------------------------------------------------------------

static bool app_mat_keep(u8 *buffer, u8 *len, u32 capacity, Str8 text)
{
    if (text.len > capacity) {
        *len = 0;
        return false;
    }
    memcpy(buffer, text.data, text.len);
    *len = (u8) text.len;
    return true;
}

// ---- Resumo e matéria em memória ---------------------------------------------------------------

// O resumo da matéria `index` do cargo (nullptr sem resumo, ou se o resumo não a tem).
static Db_MaterialSummary *app_mat_summary(App *app, i32 index)
{
    if (!app->has_cargo || index < 0 || (u32) index >= app->cargo.materia_count) {
        return nullptr;
    }
    Str8 key = app->cargo.materias[index].key;
    for (u32 i = 0; i < app->mat.overview.materia_count; i++) {
        if (str8_equal(app->mat.overview.materias[i].materia, key)) {
            return &app->mat.overview.materias[i];
        }
    }
    return nullptr;
}

// Índice do tipo `key` no vocabulário; -1 se não está.
static i32 app_mat_type_index(const App *app, Str8 key)
{
    for (u32 i = 0; i < app->mat.overview.type_count; i++) {
        if (str8_equal(app->mat.overview.types[i].key, key)) {
            return (i32) i;
        }
    }
    return -1;
}

// Lê o resumo (os tipos e uma linha por matéria). Em falha, `error` diz o motivo (a tela o mostra).
static void app_mat_load_overview(App *app)
{
    App_Mat *mat = &app->mat;
    arena_clear(mat->arena);
    mat->overview = (Db_MaterialOverview) {0};
    mat->error = (Str8) {0};
    mat->loaded = true;
    mat->generation++;
    if (app->db == nullptr || !app->has_cargo) {
        return;
    }
    Str8 error = {0};
    if (!db_load_material_overview(app->db, mat->arena, &mat->overview, &error) && error.len > 0) {
        mat->error = error;
        LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
    }
}

// A vaga da matéria `index` (aberta ou fechando); nullptr se ela não está carregada.
static bool app_mat_slot_free(const App *app);
static void app_navigate(App *app, App_Screen screen, i32 materia,
                         App_Enter enter); // app_screens.c

// Abre a aba Materiais com a matéria do item `item` aberta (o "Ver os materiais" do menu do tópico
// no Edital). Sem vaga para mais uma matéria aberta, o aviso.
static void app_mat_open_item(App *app, Str8 item)
{
    for (u32 i = 0; app->has_cargo && i < app->cargo.materia_count; i++) {
        if (!app_key_within(item, app->cargo.materias[i].key)) {
            continue;
        }
        if (!app->materias[i].mat_open && !app_mat_slot_free(app)) {
            app_notice(app,
                       S8("Muitas matérias abertas em Materiais: feche uma para abrir outra."));
            return;
        }
        app->materias[i].mat_open = true; // a carga vem ao construir (app_mat_prepare)
        app->mat.last = (i32) i;
        app_navigate(app, APP_SCREEN_MATERIAIS, -1, APP_ENTER_OPEN);
        return;
    }
}

static App_MatLoad *app_mat_load_of(App *app, i32 index)
{
    for (u32 i = 0; index >= 0 && i < APP_MAT_LOADS; i++) {
        if (app->mat.loads[i].materia == index) {
            return &app->mat.loads[i];
        }
    }
    return nullptr;
}

// Lê a matéria `index` (os grupos, com as miniaturas) e prepara os vetores paralelos, na vaga dela
// (ou numa livre, ou na de uma matéria fechada). nullptr se não há vaga: mais de APP_MAT_LOADS
// matérias abertas.
static App_MatLoad *app_mat_load_materia(App *app, i32 index)
{
    App_Mat *mat = &app->mat;
    App_MatLoad *load = app_mat_load_of(app, index);
    for (u32 i = 0; load == nullptr && i < APP_MAT_LOADS; i++) {
        i32 holder = mat->loads[i].materia;
        if (holder < 0 || !app->materias[holder].mat_open) {
            load = &mat->loads[i];
        }
    }
    if (load == nullptr) {
        return nullptr;
    }
    if (load->arena == nullptr) {
        load->arena = arena_create(0);
    }
    arena_clear(load->arena);
    *load = (App_MatLoad) {.materia = index, .arena = load->arena};
    mat->row_count = 0; // a tabela apontava para a carga anterior
    if (app->db == nullptr || !app->has_cargo || index < 0) {
        return load;
    }
    Str8 error = {0};
    // shortcut: a matéria aberta lê todos os materiais dela, também os dos grupos fechados (~13 µs
    // por material na v_material: a maior do banco de volume massivo, 6 mil, ~0,11 s e 5 MB); ler
    // só os grupos abertos (os outros com as contas do resumo) quando uma matéria de verdade passar
    // de uns 2 mil materiais.
    if (!db_load_material_materia(app->db, load->arena, app->cargo.materias[index].key, &load->data,
                                  &error)) {
        load->data = (Db_MaterialMateria) {0};
        load->error = error.len > 0 ? error : S8("erro ao ler os materiais do banco");
        LOG_ERROR("%.*s", (int) load->error.len, (const char *) load->error.data);
        return load;
    }
    u32 total = 0;
    load->first = PUSH_ARRAY(load->arena, u32, load->data.group_count + 1u);
    for (u32 g = 0; g < load->data.group_count; g++) {
        load->first[g] = total;
        total += load->data.groups[g].material_count;
    }
    load->gone = PUSH_ARRAY(load->arena, bool, total + 1u);
    load->topic_lines = PUSH_ARRAY(load->arena, u8, total + 1u);
    load->key_hash = PUSH_ARRAY_NO_ZERO(load->arena, u64, total + 1u);
    for (u32 g = 0; g < load->data.group_count; g++) {
        const Db_MaterialGroup *group = &load->data.groups[g];
        for (u32 i = 0; i < group->material_count; i++) {
            load->key_hash[load->first[g] + i] = hash_str8(group->materials[i].key, 0);
        }
    }
    return load;
}

// A miniatura do vídeo `video` não decodificou no desenho: anota para o passo de dados tirá-la do
// banco (materiais_tick). Repetida ou sem lugar, não anota.
static void app_mat_thumbnail_broken(App *app, Str8 video)
{
    App_Mat *mat = &app->mat;
    if (video.len == 0 || video.len > sizeof(mat->broken[0])) {
        return;
    }
    for (u32 i = 0; i < mat->broken_count; i++) {
        if (str8_equal(str8(mat->broken[i], mat->broken_len[i]), video)) {
            return;
        }
    }
    if (mat->broken_count == APP_MAT_BROKEN_MAX) {
        return;
    }
    memcpy(mat->broken[mat->broken_count], video.data, video.len);
    mat->broken_len[mat->broken_count++] = (u8) video.len;
    app_request_frame(app); // o passo de dados do próximo quadro grava e relê sem os bytes
}

// A chave da miniatura do vídeo `video` no cache de imagens: o id e o tamanho dos bytes (uma
// miniatura buscada de novo tem outros bytes). shortcut: uma miniatura nova com exatamente o mesmo
// tamanho da de antes reaproveita a imagem decodificada (ou a falha) dela até o app reabrir; pôr na
// chave uma revisão da miniatura (o buscado_em do cache, que as listas não leem) se isso aparecer
// de verdade.
static Str8 app_mat_thumb_key(Arena *arena, Str8 video, u32 size)
{
    return str8_fmt(arena, "%.*s:%u", (int) video.len, (const char *) video.data, size);
}

// O desenho quer a miniatura do vídeo `video` (os bytes de `size` no banco) em width × height px
// e o cache de imagens não a tem: anota para o passo de dados seguinte (app_mat_thumbs_load) e
// pede o quadro. Repetida, ou sem lugar (vem num quadro seguinte), não anota.
static void app_mat_thumb_want(App *app, Str8 video, u32 size, i32 width, i32 height)
{
    App_Mat *mat = &app->mat;
    app_request_frame(app);
    if (video.len == 0 || video.len > sizeof(mat->thumbs[0].video) ||
        mat->thumb_count == APP_MAT_THUMB_WANTS) {
        return;
    }
    for (u32 i = 0; i < mat->thumb_count; i++) {
        const App_MatThumb *t = &mat->thumbs[i];
        if (t->size == size && t->width == width && t->height == height &&
            str8_equal(str8(t->video, t->video_len), video)) {
            return;
        }
    }
    App_MatThumb *t = &mat->thumbs[mat->thumb_count++];
    *t = (App_MatThumb) {
        .video_len = (u8) video.len, .size = size, .width = width, .height = height};
    memcpy(t->video, video.data, video.len);
}

// As miniaturas pedidas pelo desenho do quadro anterior: os bytes do cache do YouTube no banco
// (db_youtube_get), decodificados já no tamanho do desenho (app_image) antes da construção, que
// as acha prontas. Os bytes não ficam na memória (só a imagem, no cache de imagens, com o
// orçamento dele). Bytes que não decodificam vão para o conserto (app_mat_thumbnail_broken); uma
// miniatura que sumiu do banco (o banco mudou: as cargas são relidas) fica como falha no cache,
// sem pedir de novo a cada quadro.
static void app_mat_thumbs_load(App *app)
{
    App_Mat *mat = &app->mat;
    for (u32 i = 0; i < mat->thumb_count; i++) {
        const App_MatThumb *t = &mat->thumbs[i];
        Str8 video = str8(t->video, t->video_len);
        TempArena scratch = scratch_begin(nullptr, 0);
        Str8 key = app_mat_thumb_key(scratch.arena, video, t->size);
        Bitmap image = {0};
        if (!app_image_cached(app, key, t->width, t->height, &image)) {
            Db_YoutubeCache cache = {0};
            Str8 error = {0};
            if (app->db != nullptr &&
                !db_youtube_get(app->db, scratch.arena, video, &cache, &error)) {
                LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
            }
            u32 decoded = app->images.decoded;
            if (!app_image(app, key, cache.thumbnail, t->width, t->height, &image) &&
                cache.thumbnail.len > 0 && app->images.decoded != decoded) {
                app_mat_thumbnail_broken(app, video);
            }
        }
        scratch_end(scratch);
    }
    mat->thumb_count = 0;
}

// Há vaga para abrir mais uma matéria (uma livre, ou a de uma matéria fechada).
static bool app_mat_slot_free(const App *app)
{
    for (u32 i = 0; i < APP_MAT_LOADS; i++) {
        i32 holder = app->mat.loads[i].materia;
        if (holder < 0 || !app->materias[holder].mat_open) {
            return true;
        }
    }
    return false;
}

// Recarrega o que a tela vai mostrar, se preciso: na primeira vez, quando um material mudou
// (`stale`, o domínio; nunca com o popup na tela, que confere a versão ao salvar e é desenhado com
// o tipo escolhido até o fim da animação de saída: a recarga espera ele sumir) e quando o app
// gravou. Entrar não relê (as gerações dizem quando o banco mudou). As
// matérias abertas são relidas; as fechadas largam a vaga na recarga (a próxima abertura relê); a
// que acabou de abrir é lida agora.
static void app_mat_prepare(App *app, bool stale)
{
    App_Mat *mat = &app->mat;
    bool popup = mat->popup.modal.visible;
    mat->stale = mat->stale || stale;
    bool fresh = mat->dirty || (mat->stale && !popup);
    if (!mat->loaded || fresh) {
        app_mat_load_overview(app);
    }
    for (u32 i = 0; i < APP_MAT_LOADS; i++) {
        i32 index = mat->loads[i].materia;
        if (index >= 0 && fresh &&
            (!app->has_cargo || (u32) index >= app->cargo.materia_count ||
             !app->materias[index].mat_open)) {
            mat->loads[i].materia = -1;
            mat->row_count = 0;
        }
    }
    for (u32 i = 0; app->has_cargo && i < app->cargo.materia_count; i++) {
        if (app->materias[i].mat_open && (fresh || app_mat_load_of(app, (i32) i) == nullptr)) {
            (void) app_mat_load_materia(app, (i32) i);
        }
    }
    mat->dirty = false;
    if (!popup) {
        mat->stale = false;
    }
}

// O índice global do material (g, i) nos vetores paralelos da vaga.
static u32 app_mat_global(const App_MatLoad *load, u32 group, u32 index)
{
    return load->first[group] + index;
}

// Soma (sign = +1) ou tira (−1) um material das contagens em memória (a matéria da vaga e o
// resumo).
static void app_mat_account(App *app, App_MatLoad *load, const Db_Material *m, i32 sign)
{
    Db_MaterialMateria *data = &load->data;
    bool studied = m->studied_at.len > 0;
    data->material_count = (u32) ((i32) data->material_count + sign);
    data->seconds += sign * (i64) m->seconds;
    if (studied) {
        data->studied_count = (u32) ((i32) data->studied_count + sign);
        data->studied_seconds += sign * (i64) m->seconds;
    }
    Db_MaterialSummary *summary = app_mat_summary(app, load->materia);
    if (summary == nullptr) {
        return;
    }
    summary->materials = (u32) ((i32) summary->materials + sign);
    summary->seconds += sign * (i64) m->seconds;
    if (m->seconds == 0) {
        summary->without_duration = (u32) ((i32) summary->without_duration + sign);
    }
    if (studied) {
        summary->studied = (u32) ((i32) summary->studied + sign);
        summary->studied_seconds += sign * (i64) m->seconds;
    }
    i32 type = app_mat_type_index(app, m->type);
    if (type >= 0 && summary->type_counts != nullptr) {
        summary->type_counts[type] = (u32) ((i32) summary->type_counts[type] + sign);
    }
}

// Grava "Estudado" (ou desmarca) do material `m`: primeiro o banco, e só então o que a memória
// guarda para o desfazer (desmarcar e marcar de novo em até 5 s devolve o instante antigo). `*at`
// recebe o novo instante (vazio ao desmarcar), em `arena`. false: nada foi gravado (o aviso diz o
// motivo; com o banco ocupado, a gravação vai para a fila e a tela muda quando ela passar).
static bool app_mat_studied_commit(App *app, const Db_Material *m, bool studied, Arena *arena,
                                   Str8 *at)
{
    App_Mat *mat = &app->mat;
    *at = (Str8) {0};
    if (studied) {
        if (app->time_us < mat->unmarked_until &&
            str8_equal(str8(mat->unmarked, mat->unmarked_len), m->key)) {
            *at = str8_copy(arena, str8(mat->unmarked_at, sizeof(mat->unmarked_at)));
        } else if (app->local_valid) {
            *at = app_datetime_format_iso(arena, app->local);
        } else {
            app_notice(app, S8("A data do sistema é inválida: a marcação não foi salva."));
            return false;
        }
    }
    Str8 error = {0};
    App_Write write = {.kind = APP_WRITE_MATERIAL_STUDIED,
                       .domain = DB_DOMAIN_MATERIAL,
                       .text = {m->key, *at},
                       .flag = studied};
    App_WriteResult result = app_write(app, &write, &error);
    if (result != APP_WRITE_OK) {
        if (result == APP_WRITE_FAILED) {
            app_notice(app, error);
        }
        return false;
    }
    app_wrote(app, DB_DOMAIN_MATERIAL, APP_SCREEN_MATERIAIS);
    mat->search_stale = true; // a busca guarda uma cópia dos materiais
    if (!studied && m->studied_at.len == sizeof(mat->unmarked_at) &&
        app_mat_keep(mat->unmarked, &mat->unmarked_len, sizeof(mat->unmarked), m->key)) {
        memcpy(mat->unmarked_at, m->studied_at.data, sizeof(mat->unmarked_at));
        mat->unmarked_until = app->time_us + APP_UNDO_US;
    }
    return true;
}

// Marca ou desmarca o material (g, i) da matéria `materia` como estudado (app_mat_studied_commit)
// e muda a memória: as contagens e a linha. Em falha nada muda.
static void app_mat_set_studied(App *app, i32 materia, u32 group, u32 index, bool studied)
{
    App_MatLoad *load = app_mat_load_of(app, materia);
    if (load == nullptr) {
        return;
    }
    Db_MaterialGroup *g = &load->data.groups[group];
    Db_Material *m = &g->materials[index];
    Str8 at = {0};
    if ((m->studied_at.len > 0) == studied || app->db == nullptr ||
        !app_mat_studied_commit(app, m, studied, load->arena, &at)) {
        return;
    }
    app_mat_account(app, load, m, -1);
    m->studied_at = at;
    app_mat_account(app, load, m, +1);
    g->studied_count = (u32) ((i32) g->studied_count + (studied ? 1 : -1));
}

// O aviso "Material excluído" com o Desfazer de APP_UNDO_US (pelo aviso ou por Ctrl+Z), do material
// `key` excluído agora (`materia`: a matéria aberta em que a linha estava, ou -1). Só depois da
// exclusão gravada: na hora ou quando a fila a grava (app_writes_run: com o banco ocupado, o
// Desfazer não vinha).
static void app_mat_offer_undo(App *app, Str8 key)
{
    arena_clear(app->undo_arena);
    app->undo = (App_Undo) {
        .kind = APP_UNDO_DELETE_MATERIAL,
        .expires_us = app->time_us + APP_UNDO_US,
        .material = str8_copy(app->undo_arena, key),
    };
    app_notice(app, S8("Material excluído"));
    app->notice_until_us = app->undo.expires_us;
    app->notice_icon = APP_ICON_TRASH_CAN;
    app->notice_undo = true;
    app->notice_undo_screen = APP_SCREEN_MATERIAIS;
}

// A gravação da fila `w` passou: a exclusão de um material oferece o Desfazer agora (a tela relê
// com a geração que a fila sobe).
static void app_mat_written(App *app, const App_Write *w)
{
    if (w->kind == APP_WRITE_MATERIAL_DELETE) {
        app_mat_offer_undo(app, w->text[0]);
    }
}

// Os materiais vivos do grupo `g` da carga (os excluídos pelo app não contam).
static u32 app_mat_group_live(const App_MatLoad *load, u32 g)
{
    u32 live = 0;
    for (u32 i = 0; i < load->data.groups[g].material_count; i++) {
        live += load->gone[app_mat_global(load, g, i)] ? 0u : 1u;
    }
    return live;
}

// O grupo `g` ganhou o primeiro material vivo (+1) ou perdeu o último (−1): o resumo conta os
// grupos com material, fora o Geral (o cartão seguia contando o assunto vazio).
static void app_mat_account_group(App *app, const App_MatLoad *load, u32 g, i32 sign)
{
    Db_MaterialSummary *summary = app_mat_summary(app, load->materia);
    if (summary != nullptr && !load->data.groups[g].general) {
        summary->items = (u32) ((i32) summary->items + sign);
    }
}

// A gravação da fila `w` foi recusada de vez: o Salvar do popup guarda o preenchimento para o
// formulário voltar com ele (mat_recover_open), e o aviso diz isso.
static void app_mat_refused(App *app, const App_Write *w)
{
    if (w->kind != APP_WRITE_MATERIAL_SAVE) {
        return;
    }
    App_Mat *mat = &app->mat;
    if (mat->recover_arena == nullptr) {
        mat->recover_arena = arena_create(0);
    }
    arena_clear(mat->recover_arena);
    Arena *a = mat->recover_arena;
    mat->recover_key = str8_copy(a, w->text[0]);
    mat->recover_item = str8_copy(a, w->text[3]);
    mat->recover_type = str8_copy(a, w->text[4]);
    mat->recover_title = str8_copy(a, w->text[5]);
    mat->recover_link = str8_copy(a, w->text[6]);
    mat->recover_description = str8_copy(a, w->text[7]);
    mat->recover_seconds = (i32) w->number;
    mat->recover_pending = true;
    app_notice(app, S8("O material mudou enquanto esperava ser gravado: o que você "
                       "preencheu volta ao formulário em Materiais."));
    app_request_frame(app);
}

// "Excluir" no popup: o material (pela chave) vira lápide no banco; na memória, a linha fica
// marcada (fecha animada) e as contagens o perdem. O desfazer vale APP_UNDO_US, pelo aviso ou por
// Ctrl+Z. false em falha (o aviso diz o motivo).
static bool app_mat_delete(App *app, Str8 key, Str8 seen)
{
    App_Mat *mat = &app->mat;
    Str8 now = app_now_iso(app);
    if (now.len == 0) {
        app_notice(app, S8("A data do sistema é inválida: o material não foi excluído."));
        return false;
    }
    Str8 error = {0};
    App_Write write = {
        .kind = APP_WRITE_MATERIAL_DELETE, .domain = DB_DOMAIN_MATERIAL, .text = {key, now, seen}};
    App_WriteResult result = app_write(app, &write, &error);
    if (result == APP_WRITE_FAILED) {
        app_notice(app, error);
        return false;
    }
    if (result == APP_WRITE_QUEUED) {
        return true; // a tela muda, com o Desfazer, quando a fila gravar (app_mat_written)
    }
    app_wrote(app, DB_DOMAIN_MATERIAL, APP_SCREEN_MATERIAIS);
    mat->search_stale = true;
    i32 materia = -1; // a matéria aberta em que a linha estava
    for (u32 l = 0; l < APP_MAT_LOADS; l++) {
        App_MatLoad *load = &mat->loads[l];
        for (u32 g = 0; load->materia >= 0 && g < load->data.group_count; g++) {
            Db_MaterialGroup *group = &load->data.groups[g];
            for (u32 i = 0; i < group->material_count; i++) {
                u32 at = app_mat_global(load, g, i);
                if (str8_equal(group->materials[i].key, key) && !load->gone[at]) {
                    load->gone[at] = true;
                    materia = load->materia;
                    app_mat_account(app, load, &group->materials[i], -1);
                    if (group->materials[i].studied_at.len > 0) {
                        group->studied_count--;
                    }
                    if (app_mat_group_live(load, g) == 0) {
                        app_mat_account_group(app, load, g, -1);
                    }
                }
            }
        }
    }
    if (materia < 0) {
        mat->dirty = true; // excluído fora das matérias abertas: o resumo é relido
    }
    app_mat_offer_undo(app, key);
    return true;
}

static bool app_mat_undo_active(const App *app)
{
    return app->undo.kind == APP_UNDO_DELETE_MATERIAL && app->time_us < app->undo.expires_us;
}

// Desfaz a exclusão: o material volta como era, com o progresso; a linha reabre (ou, se a matéria
// foi relida, entra de novo).
static void app_mat_restore(App *app)
{
    App_Mat *mat = &app->mat;
    Str8 key = app->undo.material;
    Str8 error = {0};
    App_Write write = {
        .kind = APP_WRITE_MATERIAL_RESTORE, .domain = DB_DOMAIN_MATERIAL, .text = {key}};
    App_WriteResult result = app_write(app, &write, &error);
    app->undo = (App_Undo) {0};
    app->notice = (Str8) {0}; // o aviso do Desfazer sai junto
    app->notice_undo = false;
    if (result != APP_WRITE_OK) {
        if (result == APP_WRITE_FAILED) {
            app_notice(app, error);
        }
        arena_clear(app->undo_arena); // na fila, a tela volta a mostrar quando ela gravar
        return;
    }
    app_wrote(app, DB_DOMAIN_MATERIAL, APP_SCREEN_MATERIAIS);
    mat->search_stale = true;
    bool found = false;
    for (u32 l = 0; l < APP_MAT_LOADS; l++) {
        App_MatLoad *load = &mat->loads[l];
        for (u32 g = 0; load->materia >= 0 && g < load->data.group_count; g++) {
            Db_MaterialGroup *group = &load->data.groups[g];
            for (u32 i = 0; i < group->material_count; i++) {
                u32 at = app_mat_global(load, g, i);
                if (str8_equal(group->materials[i].key, key) && load->gone[at]) {
                    load->gone[at] = false;
                    app_mat_account(app, load, &group->materials[i], +1);
                    if (group->materials[i].studied_at.len > 0) {
                        group->studied_count++;
                    }
                    if (app_mat_group_live(load, g) == 1) {
                        app_mat_account_group(app, load, g, +1);
                    }
                    found = true;
                }
            }
        }
    }
    if (!found) {
        (void) app_mat_keep(mat->appear, &mat->appear_len, sizeof(mat->appear), key);
        mat->dirty = true;
    }
    arena_clear(app->undo_arena);
}

// ---- Cache do YouTube --------------------------------------------------------------------------

// A URL do pedido (brain/API/banco-de-dados.md, "O cache do YouTube"): o oEmbed pelo id do vídeo ou
// da lista, a miniatura pelo vídeo dela.
static Str8 app_mat_fetch_url(Arena *arena, const App_MatFetch *fetch)
{
    if (fetch->image) {
        return str8_fmt(arena, "https://i.ytimg.com/vi/%.*s/%s", (int) sizeof(fetch->image_of),
                        (const char *) fetch->image_of,
                        fetch->hq ? "hqdefault.jpg" : "mqdefault.jpg");
    }
    return str8_fmt(arena,
                    "https://www.youtube.com/oembed?format=json&url=https%%3A%%2F%%2Fwww.youtube."
                    "com%%2F%s%%3F%s%%3D%.*s",
                    fetch->playlist ? "playlist" : "watch", fetch->playlist ? "list" : "v",
                    (int) fetch->video_len, (const char *) fetch->video);
}

// O pedido da parte (`image` ou o oEmbed) do vídeo `video` ainda está sem resposta.
static bool app_mat_fetching(const App *app, Str8 video, bool image)
{
    for (u32 i = 0; i < app->mat.fetch_count; i++) {
        const App_MatFetch *f = &app->mat.fetches[i];
        if (f->image == image && str8_equal(str8(f->video, f->video_len), video)) {
            return true;
        }
    }
    return false;
}

// Pede uma parte de um vídeo ou lista (sem repetir um pedido em andamento). false se não há vaga
// (peça de novo depois).
static bool app_mat_fetch_start(App *app, Str8 video, bool playlist, bool image, Str8 image_of,
                                bool hq)
{
    App_Mat *mat = &app->mat;
    if (app_mat_fetching(app, video, image)) {
        return true;
    }
    if (mat->fetch_count == APP_FETCH_MAX_PENDING || video.len > sizeof(mat->fetches[0].video) ||
        (image && image_of.len != sizeof(mat->fetches[0].image_of))) {
        return false;
    }
    App_MatFetch fetch = {.image = image, .hq = hq, .playlist = playlist};
    (void) app_mat_keep(fetch.video, &fetch.video_len, sizeof(fetch.video), video);
    if (image) {
        memcpy(fetch.image_of, image_of.data, sizeof(fetch.image_of));
    }
    Str8 url = app_mat_fetch_url(app->frame_arena, &fetch);
    fetch.id = app_fetch(app, url, image ? DB_YOUTUBE_IMAGE_MAX : DB_YOUTUBE_JSON_MAX);
    if (fetch.id == 0) {
        return false;
    }
    mat->fetches[mat->fetch_count++] = fetch;
    return true;
}

// Há vaga para mais um pedido da fila (as de rede menos as guardadas para o popup).
static bool app_mat_queue_room(const App *app)
{
    return app->mat.fetch_count + APP_MAT_POPUP_SLOTS < APP_FETCH_MAX_PENDING;
}

// Manda à plataforma o que a fila tem (o que já está em andamento fica de fora), vagas permitindo.
static void app_mat_queue_send(App *app, const Db_YoutubeQueue *queue)
{
    for (u32 i = 0; i < queue->count; i++) {
        const Db_YoutubeFetch *item = &queue->items[i];
        if (item->need_data && !app_mat_fetching(app, item->id, false)) {
            if (!app_mat_queue_room(app)) {
                return;
            }
            (void) app_mat_fetch_start(app, item->id, item->playlist, false, (Str8) {0}, false);
        }
        if (item->image_of.len > 0 && !app_mat_fetching(app, item->id, true)) {
            if (!app_mat_queue_room(app)) {
                return;
            }
            (void) app_mat_fetch_start(app, item->id, item->playlist, true, item->image_of, false);
        }
    }
}

// Pede a fila ao banco no instante `at` e manda o que vence. Os pedidos em andamento também vêm
// (o banco não sabe deles): a fila pede a mais para não ficar só com eles. Devolve o próximo
// vencimento depois de `at` (vazio = nada adiado), ou vazio sem vaga ou em falha.
static Str8 app_mat_queue_step(App *app, Str8 at)
{
    if (!app_mat_queue_room(app)) {
        return (Str8) {0}; // sem vaga: a próxima resposta pede de novo
    }
    Db_YoutubeQueue queue = {0};
    Str8 error = {0};
    if (!db_youtube_queue(app->db, app->frame_arena, at, app->mat.fetch_count + APP_MAT_QUEUE_BATCH,
                          &queue, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        return (Str8) {0};
    }
    app_mat_queue_send(app, &queue);
    return queue.next_at;
}

// A fila anda: o que vence agora vai para a plataforma; sem nada agora, o app dorme até o próximo
// vencimento. Com `anticipate` (a rede voltou), os adiados vão também, de vencimento em vencimento.
// Mais pedidos que vagas: os seguintes saem quando chegarem as respostas (cada uma pede a fila).
static void app_mat_queue_run(App *app, bool anticipate)
{
    App_Mat *mat = &app->mat;
    Str8 now = app_now_iso(app);
    mat->queue_due = false;
    mat->queue_wake_us = 0;
    if (app->db == nullptr || now.len == 0 || mat->queue_stopped) {
        return;
    }
    Str8 at = now;
    for (u32 step = 0; anticipate && step < APP_MAT_ANTICIPATE && at.len > 0; step++) {
        at = app_mat_queue_step(app, at);
    }
    Str8 next = app_mat_queue_step(app, now);
    if (next.len > 0) {
        i64 wait = app_iso_seconds(next) - app_iso_seconds(now);
        mat->queue_wake_us = app->time_us + (u64) MAX((i64) 1, wait) * APP_MICROSECONDS;
    }
}

// Lê o cache do vídeo do popup e acerta o estado do link (chamado ao reconhecer o link, com
// `answered` nulo, e a cada resposta do vídeo dele, já gravada, com a parte que ela respondeu).
static void app_mat_popup_video_refresh(App *app, const Db_YoutubePart *answered);

// A resposta HTTP de um pedido de rede como o banco a grava.
static Db_FetchOutcome app_mat_outcome(const App_FetchResult *result)
{
    if (result->status != APP_FETCH_OK) {
        return DB_FETCH_FAILED;
    }
    switch (result->http_status) {
    case 200:
        return DB_FETCH_OK;
    case 400:
    case 401:
    case 403:
    case 404:
    case 410:
        return DB_FETCH_MISSING;
    default:
        return DB_FETCH_FAILED;
    }
}

// Começo do quadro, com qualquer tela: as respostas da rede vão para o banco, a fila anda e as
// respostas de Acessar viram aviso.
static void app_mat_youtube_dispatch(App *app)
{
    App_Mat *mat = &app->mat;
    bool any_ok = false;      // alguma resposta HTTP: a rede funciona
    bool any_offline = false; // alguma sem conexão (ou tempo esgotado)
    bool busy = false;        // o banco estava ocupado ao gravar uma resposta
    bool was_offline = mat->offline;
    for (u32 i = 0; i < mat->fetch_count;) {
        App_MatFetch fetch = mat->fetches[i];
        const App_FetchResult *result = app_fetch_result(app, fetch.id);
        if (result == nullptr && app_fetch_pending(app, fetch.id)) {
            i++;
            continue;
        }
        mat->fetches[i] = mat->fetches[--mat->fetch_count];
        if (result == nullptr) {
            continue; // sem resposta e sem pedido (não deveria acontecer): a fila refaz
        }
        Str8 video = str8(fetch.video, fetch.video_len);
        Db_FetchOutcome outcome = app_mat_outcome(result);
        any_ok = any_ok || result->status == APP_FETCH_OK;
        any_offline = any_offline || result->status == APP_FETCH_OFFLINE ||
                      result->status == APP_FETCH_TIMEOUT;
        // O estado da rede já desta resposta: o popup, logo abaixo, diz "sem conexão" só com ela.
        if (any_ok || any_offline) {
            mat->offline = !any_ok;
        }
        if (fetch.image && !fetch.hq && outcome == DB_FETCH_MISSING) {
            // Sem a mqdefault: a hqdefault (4:3 com tarja; o app recorta o centro).
            if (app_mat_fetch_start(app, video, fetch.playlist, true,
                                    str8(fetch.image_of, sizeof(fetch.image_of)), true)) {
                continue;
            }
            outcome = DB_FETCH_FAILED;
        }
        Str8 now = app_now_iso(app);
        Str8 error = {0};
        if (app->db != nullptr && now.len > 0 &&
            !db_youtube_store(app->db, app->frame_arena, video,
                              fetch.image ? DB_YOUTUBE_IMAGE : DB_YOUTUBE_DATA, outcome,
                              outcome == DB_FETCH_OK ? result->body : (Str8) {0}, now, &error)) {
            if (db_last_failure(app->db) == DB_FAILURE_BUSY) {
                // Outro processo segura a trava (uma importação): a resposta se perde, e o vídeo,
                // ainda sem cache, volta à fila depois da pausa.
                busy = true;
            } else {
                // O banco não grava: a fila para (pedir de novo seria um laço) até o app reabrir.
                LOG_ERROR("%.*s", (int) error.len, (const char *) error.data);
                mat->queue_stopped = true;
            }
        }
        mat->dirty = mat->dirty || outcome != DB_FETCH_FAILED;
        if (outcome != DB_FETCH_FAILED) {
            app_wrote(app, DB_DOMAIN_MATERIAL,
                      -1); // o bloco aberto do Cronograma mostra a miniatura
        }
        mat->queue_due = true;
        App_MatPopup *popup = &app->mat.popup;
        if (popup->modal.visible && str8_equal(popup->video, video)) {
            Db_YoutubePart part = fetch.image ? DB_YOUTUBE_IMAGE : DB_YOUTUBE_DATA;
            app_mat_popup_video_refresh(app, &part);
        }
    }
    if (busy) { // a fila espera a trava passar, sem refazer os pedidos a cada resposta
        mat->queue_due = false;
        mat->queue_wake_us = app->time_us + APP_MAT_BUSY_WAIT_US;
    }
    // A rede voltou (uma resposta depois de quadros só sem conexão): os adiados vão já.
    bool anticipate = was_offline && any_ok;
    if (mat->queue_wake_us != 0 && app->time_us >= mat->queue_wake_us) {
        mat->queue_due = true;
    }
    if (mat->queue_due || anticipate) {
        app_mat_queue_run(app, anticipate);
    }
    // Acessar: o sistema respondeu.
    const App_OpenResult *opened = app_open_result(app, mat->open_request);
    if (opened != nullptr) {
        mat->open_request = 0;
        if (opened->status == APP_OPEN_NOT_FOUND) {
            app_notice(app, str8_fmt(app->frame_arena, "Arquivo não encontrado: %.*s",
                                     (int) mat->open_name_len, (const char *) mat->open_name));
        } else if (opened->status != APP_OPEN_OK) {
            app_notice(app, S8("Não foi possível abrir o link."));
        }
    }
}

// O PDF do material feito pelo agente (o link materiais/<nome>.pdf) no brain de `folder`, a pasta
// do banco: a versão do tema do app (<nome>.pdf, a clara; <nome>.escuro.pdf, a escura), ou a outra
// se o agente imprimiu só uma. Sem nenhuma das duas, a clara (o aviso diz o nome do link).
static Str8 app_mat_own_file(Arena *arena, Str8 folder, Str8 link, bool dark)
{
    Str8 light = str8_path_join(
        arena, folder, str8_fmt(arena, "brain/%.*s", (int) link.len, (const char *) link.data));
    if (!str8_ends_with(light, S8(".pdf"))) {
        return light;
    }
    Str8 escuro = str8_fmt(arena, "%.*s.escuro.pdf", (int) (light.len - 4u), light.data);
    Str8 order[2] = {dark ? escuro : light, dark ? light : escuro};
    for (u32 i = 0; i < 2; i++) {
        FileInfo info = {0};
        Str8 error = {0};
        if (file_info(arena, order[i], &info, &error) && info.kind == FILE_KIND_REGULAR) {
            return order[i];
        }
    }
    return light;
}

// O que Acessar abre: o link, ou, no material feito pelo agente, o PDF no brain da pasta do banco
// aberto (o mesmo link vale em qualquer máquina), na versão do tema do app.
static Str8 app_mat_target(App *app, const Db_Material *m)
{
    Str8 folder = m->own && app->db != nullptr ? db_folder(app->db, app->frame_arena) : (Str8) {0};
    if (folder.len == 0) {
        return m->link;
    }
    return app_mat_own_file(app->frame_arena, folder, m->link, app->theme->dark);
}

// Acessar: abre o link (ou o arquivo) com o programa padrão; o aviso, se falhar, vem depois.
static void app_mat_access(App *app, const Db_Material *m)
{
    App_Mat *mat = &app->mat;
    Str8 target = app_mat_target(app, m);
    mat->open_request = app_open(app, target);
    Str8 name = app_mat_is_local_path(target) ? app_mat_file_name(target) : target;
    mat->open_name_len = (u32) MIN(name.len, (u64) sizeof(mat->open_name));
    // Cortado num caractere inteiro (o nome vai para o aviso).
    while (mat->open_name_len > 0 && mat->open_name_len < name.len &&
           (name.data[mat->open_name_len] & 0xC0u) == 0x80u) {
        mat->open_name_len--;
    }
    memcpy(mat->open_name, name.data, mat->open_name_len);
}
