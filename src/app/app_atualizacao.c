// app_atualizacao.c — a busca de atualizações (docs/versoes.md, "A busca de atualizações"): a
// versão mais nova publicada no GitHub, pela API dos releases, pouco depois de abrir e uma vez por
// dia com o app aberto. Uma mais nova que esta aparece no rodapé do menu (app_shell.c) e numa
// notificação, uma vez por versão e sessão, com o link da página dela. Só com a rede de verdade
// (App_Config.updates) e com a preferência ligada (o rodapé de Configurações); sem rede, nada
// aparece, e a próxima tentativa fica para dali a uma hora.

#define APP_UPDATE_URL       "https://api.github.com/repos/dahaka637/mentoria/releases/latest"
#define APP_UPDATE_PAGE      "https://github.com/dahaka637/mentoria/releases/latest"
#define APP_UPDATE_MAX_BYTES (256u << 10u)      // o JSON de um release, com as notas e os arquivos
#define APP_UPDATE_FIRST_US  UINT64_C(10000000) // depois de abrir: não disputa a abertura
#define APP_UPDATE_EVERY_US  UINT64_C(86400000000) // com resposta: um dia
#define APP_UPDATE_RETRY_US  UINT64_C(3600000000)  // sem resposta (sem rede, limite): uma hora

// "X.Y.Z" (só algarismos, até 9 em cada parte) em `out`; false se `text` não é exatamente isso.
static bool app_version_parse(Str8 text, u32 out[3])
{
    u64 at = 0;
    for (u32 k = 0; k < 3; k++) {
        if (k > 0) {
            if (at >= text.len || text.data[at] != '.') {
                return false;
            }
            at++;
        }
        u64 start = at;
        u32 value = 0;
        while (at < text.len && at - start < 9 && text.data[at] >= '0' && text.data[at] <= '9') {
            value = value * 10u + (u32) (text.data[at] - '0');
            at++;
        }
        if (at == start) {
            return false;
        }
        out[k] = value;
    }
    return at == text.len;
}

// Negativo, zero ou positivo: `a` é mais velha, igual ou mais nova que `b`.
static i32 app_version_compare(const u32 a[3], const u32 b[3])
{
    for (u32 k = 0; k < 3; k++) {
        if (a[k] != b[k]) {
            return a[k] < b[k] ? -1 : 1;
        }
    }
    return 0;
}

// A versão do release em `json` (a resposta de releases/latest): o "tag_name", "vX.Y.Z". false se
// não há ou se é outra coisa. A chave entre aspas só aparece como chave (dentro de um texto, as
// aspas vêm escapadas), e no release só o dele tem esse nome.
static bool app_update_tag(Str8 json, u32 out[3])
{
    Str8 key = S8("\"tag_name\"");
    u64 at = str8_find(json, key, 0);
    if (at >= json.len) {
        return false;
    }
    at += key.len;
    while (at < json.len && (json.data[at] == ' ' || json.data[at] == '\n' ||
                             json.data[at] == '\r' || json.data[at] == '\t')) {
        at++;
    }
    if (at >= json.len || json.data[at] != ':') {
        return false;
    }
    at++;
    while (at < json.len && (json.data[at] == ' ' || json.data[at] == '\n' ||
                             json.data[at] == '\r' || json.data[at] == '\t')) {
        at++;
    }
    if (at + 2 > json.len || json.data[at] != '"' || json.data[at + 1] != 'v') {
        return false;
    }
    u64 start = at + 2;
    u64 end = str8_find(json, S8("\""), start);
    return end < json.len && app_version_parse(str8_substr(json, start, end), out);
}

// Abre a página da versão mais nova no navegador (o aviso diz se o sistema não abriu).
static void app_update_open(App *app) { app->io.link_open = app_open(app, S8(APP_UPDATE_PAGE)); }

void app_update_protected(App *app, Str8 folder, Str8 hint, bool installer)
{
    ASSERT(app != nullptr);
    App_Update *u = &app->update;
    u->protected_install = true;
    u->installer = installer;
    u->folder_len = app_notif_copy(u->folder, sizeof u->folder, folder);
    u->hint_len = app_notif_copy(u->hint, sizeof u->hint, hint);
}

// O que diz que esta instalação não se atualiza sozinha e o que fazer (vazio se ela pode).
static Str8 app_update_protected_text(Arena *arena, const App_Update *u)
{
    if (!u->protected_install) {
        return (Str8) {0};
    }
    if (u->installer) {
        return str8_fmt(arena,
                        "O MentorIA está em %.*s, uma pasta que só o administrador altera, e por "
                        "isso não se atualiza sozinho. Instale a versão nova pelo instalador do "
                        "GitHub, que o põe em %.*s, só para você: os seus dados ficam onde estão.",
                        (int) u->folder_len, (const char *) u->folder, (int) u->hint_len,
                        (const char *) u->hint);
    }
    return str8_fmt(arena,
                    "O MentorIA foi instalado para todos os usuários, em %.*s, que só o "
                    "administrador altera, e por isso não se atualiza sozinho. Instale de novo só "
                    "para você (o instalar.sh sem sudo, em %.*s): os seus dados ficam onde estão.",
                    (int) u->folder_len, (const char *) u->folder, (int) u->hint_len,
                    (const char *) u->hint);
}

// O GitHub respondeu com `latest`: mais nova que esta, ela aparece no menu e, a primeira vez nesta
// sessão, numa notificação.
static void app_update_found(App *app, const u32 latest[3])
{
    App_Update *u = &app->update;
    u32 current[3] = {0};
    bool newer =
        app_version_parse(S8(MENTORIA_VERSAO), current) && app_version_compare(latest, current) > 0;
    bool news = newer && (!u->available || app_version_compare(latest, u->latest) != 0);
    u->available = newer;
    if (!news) {
        return;
    }
    memcpy(u->latest, latest, sizeof(u->latest));
    Arena *a = app->frame_arena;
    App_Notif *n = app_notif_push(app, --app->notifs.next_system, APP_NOTIF_INFO);
    n->title_len = app_notif_copy(
        n->title, APP_NOTIF_TITLE_BYTES,
        str8_fmt(a, "A versão %u.%u.%u do MentorIA saiu", latest[0], latest[1], latest[2]));
    Str8 text = S8("Você usa a " MENTORIA_VERSAO ". O link no pé do menu abre a página dela no "
                   "GitHub, com o que mudou e os arquivos.");
    if (u->pending && app_version_compare(latest, u->pending_version) == 0) {
        text = S8("Ela está sendo baixada e entra sozinha na próxima vez que o MentorIA abrir.");
    }
    Str8 protected_text = app_update_protected_text(a, u);
    if (protected_text.len > 0) {
        text = protected_text; // a pasta protegida explica por que ela não veio sozinha
    }
    n->text_len = app_notif_copy(n->text, APP_NOTIF_TEXT_BYTES, text);
    n->label_len = app_notif_copy(n->label, APP_NOTIF_LABEL_BYTES, S8("Ver no GitHub"));
    n->icon = APP_ICON_ARROWS_ROTATE;
    n->update = true;
}

void app_update_pending(App *app, Str8 version)
{
    ASSERT(app != nullptr);
    App_Update *u = &app->update;
    u->pending = app_version_parse(version, u->pending_version);
}

void app_update_announce(App *app, Str8 version)
{
    ASSERT(app != nullptr);
    u32 latest[3] = {0};
    if (app_version_parse(version, latest)) {
        app_update_found(app, latest);
    }
}

// Todo quadro, antes da interface: a resposta da consulta em andamento e, na hora marcada, a
// próxima (com o despertar pedido até lá). Com a preferência desligada, nada sai, e uma resposta
// que ainda chegue é ignorada.
static void app_update_step(App *app)
{
    App_Update *u = &app->update;
    if (!u->enabled || app->state.skip_updates) {
        u->fetch = 0;
        return;
    }
    if (u->fetch != 0) {
        const App_FetchResult *result = app_fetch_result(app, u->fetch);
        if (result == nullptr && app_fetch_pending(app, u->fetch)) {
            return; // a resposta acorda o app quando chegar
        }
        u->fetch = 0;
        u32 latest[3] = {0};
        bool read = result != nullptr && result->status == APP_FETCH_OK &&
                    result->http_status == 200 && app_update_tag(result->body, latest);
        u->next_us = app->time_us + (read ? APP_UPDATE_EVERY_US : APP_UPDATE_RETRY_US);
        if (read) {
            app_update_found(app, latest);
        }
    }
    if (u->next_us == 0) {
        u->next_us = app->time_us + APP_UPDATE_FIRST_US;
    }
    if (app->time_us >= u->next_us) {
        u->fetch = app_fetch(app, S8(APP_UPDATE_URL), APP_UPDATE_MAX_BYTES);
        if (u->fetch != 0) {
            return;
        }
        u->next_us = app->time_us + APP_UPDATE_FIRST_US; // sem vaga na rede: daqui a pouco
    }
    app_wake_at(app, u->next_us);
}

// ---- O que a atualização da abertura fez --------------------------------------------------------

void app_update_report(App *app, Str8 previous, Str8 failed)
{
    ASSERT(app != nullptr);
    Arena *a = app->frame_arena;
    if (previous.len > 0) {
        // Sucinto: a versão nova e que nada se perdeu; o que mudou fica na página dela (o botão).
        App_Notif *n = app_notif_push(app, --app->notifs.next_system, APP_NOTIF_SUCCESS);
        n->title_len = app_notif_copy(n->title, APP_NOTIF_TITLE_BYTES,
                                      S8("O MentorIA foi atualizado para a " APP_VERSION));
        n->text_len =
            app_notif_copy(n->text, APP_NOTIF_TEXT_BYTES, S8("Seus dados continuam como estavam."));
        n->label_len = app_notif_copy(n->label, APP_NOTIF_LABEL_BYTES, S8("Ver o que mudou"));
        n->icon = APP_ICON_ARROWS_ROTATE;
        n->update = true;
        LOG_INFO("atualização: de %.*s para " APP_VERSION, (int) previous.len,
                 (const char *) previous.data);
    }
    if (failed.len > 0) {
        App_Notif *n = app_notif_push(app, --app->notifs.next_system, APP_NOTIF_WARNING);
        n->title_len = app_notif_copy(n->title, APP_NOTIF_TITLE_BYTES,
                                      str8_fmt(a, "A atualização para a %.*s foi desfeita",
                                               (int) failed.len, (const char *) failed.data));
        n->text_len = app_notif_copy(
            n->text, APP_NOTIF_TEXT_BYTES,
            S8("A versão nova não abriu neste computador, e o MentorIA voltou à " APP_VERSION
               ", com os seus dados como estavam. Ela não é instalada de novo sozinha."));
        n->label_len = app_notif_copy(n->label, APP_NOTIF_LABEL_BYTES, S8("Ver no GitHub"));
        n->icon = APP_ICON_ARROWS_ROTATE;
        n->update = true;
    }
    app_request_frame(app);
}
