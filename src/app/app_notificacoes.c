// app_notificacoes.c — as notificações (docs/arquitetura.md, "Notificações"; o estado em
// app_notificacoes.h): de onde vêm (o aviso do app, app_notice, e os agentes, pelo banco), o tempo
// de cada uma, o lugar (a pilha de dentro, com a janela em foco, ou a de fora, sobre a área de
// trabalho, com ela sem foco ou minimizada) e as fases (entrar, à vista, trocar de lugar, sair). O
// desenho dos cartões e das duas pilhas fica em app_notificacoes_desenho.c.
//
// Uma notificação ativa troca de lugar sozinha quando o foco muda (sai de um, entra no outro, com o
// tempo que restava); a que o dono fechou ou cujo tempo acabou não volta. O tempo só anda com ela à
// vista e sem o mouse em cima; na fila (a pilha cheia) ele espera.

// O movimento curto e sem passar do ponto (360 ms com um rebote demoravam para um aviso pequeno);
// com "Reduzir movimento", as fases saltam (app_notifs_step).
#define APP_NOTIF_ENTER_MS  180.0f        // aparecer
#define APP_NOTIF_LEAVE_MS  150.0f        // sair de vez
#define APP_NOTIF_MOVE_MS   150.0f        // sair de um lugar para entrar no outro
#define APP_NOTIF_SWITCH_US 250000u       // a folga antes da troca de lugar (um Alt+Tab rápido)
#define APP_NOTIF_STALE_US  1800000000ull // processamento sem notícia por 30 min: o cartão diz

// A duração padrão de cada tipo (ms; 0 = fixa). As do agente vêm do banco (a ferramenta grava a
// duração escolhida, com estes mesmos padrões).
static const u32 APP_NOTIF_DEFAULT_MS[APP_NOTIF_KIND_COUNT] = {
    [APP_NOTIF_SUCCESS] = 6000u, [APP_NOTIF_INFO] = 8000u,    [APP_NOTIF_WARNING] = 10000u,
    [APP_NOTIF_ERROR] = 12000u,  [APP_NOTIF_PROCESSING] = 0u,
};

// ---- Texto --------------------------------------------------------------------------------------

// Copia `src` para `dst` (até `cap` bytes, sem cortar um caractere), numa linha só: os caracteres
// de controle viram espaço. O texto vem do banco (validado pela ferramenta) ou do app.
static u16 app_notif_copy(u8 *dst, u32 cap, Str8 src)
{
    u64 len = MIN(src.len, (u64) cap);
    while (len > 0 && len < src.len && (src.data[len] & 0xC0u) == 0x80u) {
        len--;
    }
    for (u64 i = 0; i < len; i++) {
        dst[i] = src.data[i] < 0x20u || src.data[i] == 0x7Fu ? (u8) ' ' : src.data[i];
    }
    return (u16) len;
}

static Str8 app_notif_title(const App_Notif *n) { return str8(n->title, n->title_len); }
static Str8 app_notif_text(const App_Notif *n) { return str8(n->text, n->text_len); }
static Str8 app_notif_context(const App_Notif *n) { return str8(n->context, n->context_len); }
static Str8 app_notif_label(const App_Notif *n) { return str8(n->label, n->label_len); }

// ---- A lista ------------------------------------------------------------------------------------

static App_Notif *app_notif_find(App *app, i64 id)
{
    App_Notifs *s = &app->notifs;
    for (u32 i = 0; i < s->count; i++) {
        if (s->items[i].id == id) {
            return &s->items[i];
        }
    }
    return nullptr;
}

static void app_notif_remove(App *app, u32 index)
{
    App_Notifs *s = &app->notifs;
    ASSERT(index < s->count);
    memmove(&s->items[index], &s->items[index + 1u],
            (u64) (s->count - index - 1u) * sizeof(App_Notif));
    s->count--;
}

// Uma vaga nova no fim da lista, na fila do lugar de agora. Cheia, a mais antiga que não está à
// vista (ou, sem nenhuma, a mais antiga) sai sem animação: a lista nunca passa de APP_NOTIF_MAX.
static App_Notif *app_notif_push(App *app, i64 id, App_NotifKind kind)
{
    App_Notifs *s = &app->notifs;
    if (s->count == APP_NOTIF_MAX) {
        u32 drop = 0;
        for (u32 i = 0; i < s->count; i++) {
            if (s->items[i].phase == APP_NOTIF_WAITING) {
                drop = i;
                break;
            }
        }
        app_notif_remove(app, drop);
    }
    App_Notif *n = &s->items[s->count++];
    *n = (App_Notif) {
        .id = id,
        .kind = kind,
        .duration_ms = APP_NOTIF_DEFAULT_MS[kind],
        .progress = -1,
        .born_us = app->time_us,
        .updated_us = app->time_us,
        .phase = APP_NOTIF_WAITING,
        .place = s->place,
        .screen = APP_SCREEN_COUNT,
        .icon = APP_ICON_COUNT,
    };
    if (s->away && !s->overlay_available) {
        s->attention = true; // ninguém vê agora: a janela pede atenção na barra de tarefas
    }
    return n;
}

// Fecha `n` por `end` (o dono fechou, o tempo acabou, a ação, quem criou fechou): sai animada se
// está à vista; da fila, sai já.
static void app_notif_close(App_Notif *n, App_NotifEnd end)
{
    if (n->phase == APP_NOTIF_LEAVING) {
        return;
    }
    n->end = end;
    if (n->phase == APP_NOTIF_WAITING) {
        n->vis = 0.0f;
    }
    n->phase = APP_NOTIF_LEAVING;
}

// ---- O aviso do app -----------------------------------------------------------------------------
// O aviso de antes (app_notice, app_notice_icon em app_data.c) é uma notificação do sistema: um por
// vez, como era (um aviso novo fecha o anterior). Quem dá o aviso ainda ajusta o tempo, o ícone e o
// "Desfazer" logo depois (App.notice_until_us, notice_icon, notice_undo): o passo espelha esses
// campos no aviso à vista.

// O tipo do aviso pelo ícone que ele tem.
static App_NotifKind app_notif_kind_of_icon(App_IconId icon)
{
    switch (icon) {
    case APP_ICON_TRIANGLE_EXCLAMATION:
    case APP_ICON_CIRCLE_EXCLAMATION:
        return APP_NOTIF_WARNING;
    case APP_ICON_CIRCLE_CHECK:
    case APP_ICON_CHECK:
        return APP_NOTIF_SUCCESS;
    default:
        return APP_NOTIF_INFO;
    }
}

static void app_notifs_system(App *app)
{
    App_Notifs *s = &app->notifs;
    App_Notif *current = s->system_id != 0 ? app_notif_find(app, s->system_id) : nullptr;
    if (app->notice_seq != s->system_seq) {
        // Um aviso novo: o anterior sai, o novo entra.
        s->system_seq = app->notice_seq;
        if (current != nullptr) {
            app_notif_close(current, APP_NOTIF_END_CLOSED);
        }
        current = nullptr;
        s->system_id = 0;
        if (app->notice.len > 0) {
            s->system_id = --s->next_system;
            current = app_notif_push(app, s->system_id, app_notif_kind_of_icon(app->notice_icon));
            current->title_len = app_notif_copy(current->title, APP_NOTIF_TITLE_BYTES, app->notice);
        }
    }
    if (current == nullptr || current->phase == APP_NOTIF_LEAVING) {
        return;
    }
    current->kind = app_notif_kind_of_icon(app->notice_icon);
    current->icon = app->notice_icon;
    u64 start = current->born_us + current->paused_us; // o tempo parado não conta
    current->duration_ms = app->notice_until_us > start
                               ? (u32) MIN((app->notice_until_us - start) / 1000u, (u64) UINT32_MAX)
                               : 1u;
    // O "Desfazer" vale enquanto a tela dona tem o que desfazer (ele expira, ou foi usado).
    const App_ScreenInfo *owner = &APP_SCREENS[app->notice_undo_screen];
    current->undo = app->notice_undo && owner->undo != nullptr && owner->undo(app, false);
}

// ---- O lugar ------------------------------------------------------------------------------------

// O lugar de agora: fora com a janela sem foco (passada a folga) e a pilha de fora possível; senão
// dentro. Na troca, as à vista saem de um lugar e entram no outro, com o tempo que restava.
static void app_notifs_place(App *app, bool away, bool overlay)
{
    App_Notifs *s = &app->notifs;
    if (away != s->away) {
        s->away = away;
        s->away_since_us = app->time_us;
    }
    s->overlay_available = overlay;
    // Longe, sem pilha de fora: as que existem esperam o foco, e a janela pede atenção (também as
    // que já estavam à vista quando ela perdeu o foco).
    if (s->away && !overlay) {
        for (u32 i = 0; i < s->count && !s->attention; i++) {
            s->attention = s->items[i].phase != APP_NOTIF_LEAVING;
        }
    }
    bool settled = app->time_us - s->away_since_us >= APP_NOTIF_SWITCH_US;
    App_NotifPlace want = s->away && overlay ? APP_NOTIF_OUTSIDE : APP_NOTIF_INSIDE;
    if (!overlay) {
        want = APP_NOTIF_INSIDE; // sem pilha de fora, nunca fora (nem esperando a folga)
    } else if (!settled) {
        return;
    }
    if (want == s->place) {
        return;
    }
    s->place = want;
    for (u32 i = 0; i < s->count; i++) {
        App_Notif *n = &s->items[i];
        if (n->phase == APP_NOTIF_WAITING) {
            n->place = want;
        } else if (n->phase == APP_NOTIF_ENTERING || n->phase == APP_NOTIF_SHOWN) {
            n->phase = APP_NOTIF_MOVING;
        }
    }
}

// ---- O fim --------------------------------------------------------------------------------------

// Guarda no banco como a notificação `id` de um agente terminou (o agente lê: `notificacoes`), pela
// fila das gravações: com o banco ocupado, ela espera e grava depois, em vez de o agente nunca
// saber. Uma recusa de vez fica no log.
static void app_notif_record_end(App *app, i64 id, i64 version, App_NotifEnd end)
{
    if (app->db == nullptr || !app->local_valid) {
        return;
    }
    Db_NotifState state = end == APP_NOTIF_END_DISMISSED ? DB_NOTIF_DISPENSADA
                          : end == APP_NOTIF_END_ACTED   ? DB_NOTIF_ACIONADA
                                                         : DB_NOTIF_EXPIRADA;
    Str8 error = {0};
    App_Write write = {
        .kind = APP_WRITE_NOTIF_END,
        .domain = DB_DOMAIN_COUNT, // nada que as telas mostram
        .text = {str8_fmt(app->frame_arena, "%u", (u32) state), app_now_iso(app),
                 str8_fmt(app->frame_arena, "%lld", (long long) version)},
        .number = id,
    };
    if (app_write(app, &write, &error) == APP_WRITE_FAILED) {
        LOG_WARN("notificação %lld: %.*s", (long long) id, (int) error.len,
                 (const char *) error.data);
    }
}

// ---- As do banco --------------------------------------------------------------------------------

// Segundos desde 0001-01-01 de "AAAA-MM-DD HH:MM:SS" (a hora local do banco); −1 se não é isso.
static i64 app_notif_seconds(Str8 at)
{
    App_DateTime date = {0};
    if (at.len != 19 || !app_date_parse_iso(str8_prefix(at, 10), &date) || at.data[10] != ' ') {
        return -1;
    }
    i64 hms[3] = {0};
    for (u32 k = 0; k < 3; k++) {
        u8 a = at.data[11 + 3 * k];
        u8 b = at.data[12 + 3 * k];
        if (a < '0' || a > '9' || b < '0' || b > '9') {
            return -1;
        }
        hms[k] = (i64) (a - '0') * 10 + (i64) (b - '0');
    }
    return app_date_days(date) * 86400 + hms[0] * 3600 + hms[1] * 60 + hms[2];
}

// Os campos da linha do banco na notificação `n` (nova, ou atualizada pelo agente: o tempo dela
// recomeça e a estimativa conta de agora).
static void app_notif_from_db(App *app, App_Notif *n, const Db_Notification *row)
{
    n->version = row->version;
    n->kind = row->kind < DB_NOTIF_KIND_COUNT ? (App_NotifKind) row->kind : APP_NOTIF_INFO;
    n->title_len = app_notif_copy(n->title, APP_NOTIF_TITLE_BYTES, row->title);
    n->text_len = app_notif_copy(n->text, APP_NOTIF_TEXT_BYTES, row->text);
    n->context_len = app_notif_copy(n->context, APP_NOTIF_CONTEXT_BYTES, row->context);
    n->label_len = app_notif_copy(n->label, APP_NOTIF_LABEL_BYTES, row->action_label);
    n->screen = APP_SCREEN_COUNT;
    for (u32 s = 0; s < APP_SCREEN_COUNT && row->action_label.len > 0; s++) {
        if (str8_equal(row->action_screen, app_screen_slug((App_Screen) s))) {
            n->screen = (App_Screen) s;
        }
    }
    if (n->screen == APP_SCREEN_COUNT || row->action_target.len > APP_NOTIF_TARGET_BYTES) {
        n->label_len = 0; // um destino que o app não conhece: sem ação
        n->target_len = 0;
    } else {
        if (row->action_target.len > 0) {
            memcpy(n->target, row->action_target.data, row->action_target.len);
        }
        n->target_len = (u16) row->action_target.len;
    }
    n->what = str8_equal(row->action_step, S8("resultado"))  ? APP_SIMULADO_RESULTADO
              : str8_equal(row->action_step, S8("correcao")) ? APP_SIMULADO_CORRECAO
                                                             : APP_SIMULADO_CARTAO;
    n->duration_ms = (u32) CLAMP(row->duration_s, 0, 3600) * 1000u;
    n->progress = CLAMP(row->progress, -1, 100);
    n->estimate_ms = (u32) CLAMP(row->estimate_s, 0, 86400) * 1000u;
    n->shown_us = 0;
    n->updated_us = app->time_us;
    // "Há 12 s": a idade pela hora de criação no banco (a hora local, como a do app).
    i64 created = app_notif_seconds(row->created_at);
    i64 now = app->local_valid
                  ? app_notif_seconds(app_datetime_format_iso(app->frame_arena, app->local))
                  : -1;
    u64 age_us = created >= 0 && now >= created ? (u64) (now - created) * 1000000u : 0u;
    n->born_us = app->time_us > age_us ? app->time_us - age_us : 0u;
}

// A linha do banco `row` é de uma que saiu e cujo fim ainda não chegou lá.
static bool app_notif_ended(const App_Notifs *s, const Db_Notification *row)
{
    for (u32 e = 0; e < s->ended_count; e++) {
        if (s->ended[e].id == row->id &&
            (s->ended[e].version == 0 || s->ended[e].version == row->version)) {
            return true;
        }
    }
    return false;
}

// As ativas do banco, quando o diário diz que mudaram (e uma vez, na abertura, depois de perder as
// de antes): as novas entram na fila, as atualizadas mudam no lugar, as que o agente fechou saem.
static void app_notifs_db(App *app)
{
    App_Notifs *s = &app->notifs;
    if (app->db == nullptr || !app->local_valid) {
        return;
    }
    Str8 error = {0};
    if (app->time_us < s->db_retry_us) {
        return; // uma leitura que falhou espera um pouco para tentar de novo
    }
    if (!s->db_loaded) {
        // Só com o app aberto: as criadas antes dele não aparecem (o agente lê "perdida"). A
        // abertura só conta como feita com elas perdidas de verdade: senão, as de antes viriam na
        // leitura.
        if (s->opened_len == 0) {
            Str8 now = app_now_iso(app);
            s->opened_len = (u32) MIN(now.len, sizeof(s->opened));
            memcpy(s->opened, now.data, s->opened_len);
        }
        Str8 opened = str8(s->opened, s->opened_len);
        if (!db_notifications_lose_old(app->db, app->frame_arena, opened, &error)) {
            LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
            s->db_retry_us = app->time_us + 2000000u;
            app_wake_at(app, s->db_retry_us);
            return;
        }
        s->db_loaded = true;
        s->db_due = true;
    }
    if (!s->db_due) {
        return;
    }
    Db_Notification *rows = nullptr;
    u32 count = 0;
    if (!db_load_notifications(app->db, app->frame_arena, &rows, &count, &error)) {
        LOG_WARN("%.*s", (int) error.len, (const char *) error.data);
        s->db_retry_us = app->time_us + 2000000u; // continua devida, e tenta de novo
        app_wake_at(app, s->db_retry_us);
        return;
    }
    s->db_due = false;
    // As que saíram e o banco já não mostra ativas (naquela versão): o fim delas chegou lá.
    u32 kept = 0;
    for (u32 e = 0; e < s->ended_count; e++) {
        bool pending = false;
        for (u32 r = 0; r < count && !pending; r++) {
            pending = rows[r].id == s->ended[e].id &&
                      (s->ended[e].version == 0 || rows[r].version == s->ended[e].version);
        }
        if (pending) {
            s->ended[kept++] = s->ended[e];
        }
    }
    s->ended_count = kept;
    for (u32 i = 0; i < s->count; i++) {
        App_Notif *n = &s->items[i];
        bool alive = n->id < 0;
        for (u32 r = 0; r < count && !alive; r++) {
            alive = rows[r].id == n->id;
        }
        if (!alive) {
            app_notif_close(n, APP_NOTIF_END_CLOSED); // o agente fechou (ou outro app a encerrou)
        }
    }
    for (u32 r = 0; r < count; r++) {
        App_Notif *n = app_notif_find(app, rows[r].id);
        if (n == nullptr) {
            if (!app_notif_ended(s, &rows[r])) {
                n = app_notif_push(app, rows[r].id, APP_NOTIF_INFO);
                app_notif_from_db(app, n, &rows[r]);
            }
        } else if (n->version != rows[r].version && n->phase != APP_NOTIF_LEAVING) {
            app_notif_from_db(app, n, &rows[r]);
        }
    }
}

// Uma notificação saiu da lista: a de um agente guarda no banco por quê (o dono fechou, o tempo
// acabou, ele clicou na ação); a que o agente fechou já está fechada lá. O fim por tempo vale só
// para a versão que a tela mostrou: se o agente a mudou enquanto ela saía (a releitura não mexe na
// que sai), ela fica ativa no banco, e a releitura a traz de volta com o texto novo. O que o dono
// fez vale para qualquer versão (um progresso que muda a cada segundo ainda se fecha).
static void app_notif_finished(App *app, const App_Notif *n)
{
    if (n->id <= 0 || n->end == APP_NOTIF_END_CLOSED || n->end == APP_NOTIF_END_NONE) {
        return;
    }
    bool expired = n->end == APP_NOTIF_END_EXPIRED;
    i64 version = expired ? n->version : 0;
    app_notif_record_end(app, n->id, version, n->end);
    // Até a gravação chegar ao banco (a fila pode segurá-la), a releitura não a traz de volta (com
    // o banco ocupado, o cartão vencido voltava igual).
    App_Notifs *s = &app->notifs;
    if (s->ended_count == APP_NOTIF_MAX) {
        memmove(&s->ended[0], &s->ended[1], (u64) (APP_NOTIF_MAX - 1u) * sizeof(s->ended[0]));
        s->ended_count--;
    }
    s->ended[s->ended_count].id = n->id;
    s->ended[s->ended_count].version = version;
    s->ended_count++;
    s->db_due = s->db_due || expired;
}

// ---- O passo ------------------------------------------------------------------------------------

// Quantas ocupam vaga na pilha `place` (à vista, aparecendo, trocando ou saindo dela). As que estão
// trocando de lugar já reservam a vaga no lugar novo: a fila não a toma antes de elas chegarem (a
// troca mudava quais cartões apareciam).
static u32 app_notifs_in(const App *app, App_NotifPlace place)
{
    const App_Notifs *s = &app->notifs;
    u32 count = 0;
    for (u32 i = 0; i < s->count; i++) {
        const App_Notif *n = &s->items[i];
        bool here = n->place == place && n->phase != APP_NOTIF_WAITING;
        bool coming = n->phase == APP_NOTIF_MOVING && place == s->place && n->place != place;
        count += here || coming ? 1u : 0u;
    }
    return count;
}

static f32 app_notif_height(App *app, App_Notif *n, App_NotifPlace place); // o desenho

// A altura útil da pilha `place` (dp): a folha de fora, ou a janela sem as margens da pilha.
static f32 app_notifs_room(const App *app, App_NotifPlace place)
{
    const App_Notifs *s = &app->notifs;
    return place == APP_NOTIF_OUTSIDE
               ? (s->overlay_height > 0.0f ? s->overlay_height - 40.0f : 1.0e9f)
               : app->layout.height - 120.0f;
}

// A altura que a pilha `place` ocupa sem `skip`, com os vãos: cada uma medida no formato dessa
// pilha, as que chegam da outra inclusive (as ainda sem desenho contavam 72 dp, e quatro cartões
// ricos passavam como 442 dp precisando de 756). `with_leaving` conta as que saem (ainda ocupam o
// lugar); `count` recebe quantas.
static f32 app_notifs_used(App *app, App_NotifPlace place, const App_Notif *skip, bool with_leaving,
                           u32 *count)
{
    App_Notifs *s = &app->notifs;
    f32 used = 0.0f;
    u32 found = 0;
    for (u32 i = 0; i < s->count; i++) {
        App_Notif *other = &s->items[i];
        bool here = other->place == place &&
                    (other->phase == APP_NOTIF_ENTERING || other->phase == APP_NOTIF_SHOWN ||
                     (with_leaving && other->phase == APP_NOTIF_LEAVING));
        bool coming = other->phase == APP_NOTIF_MOVING && place == s->place; // termina aqui
        if (other != skip && (here || coming)) {
            used += app_notif_height(app, other, place) + 12.0f;
            found++;
        }
    }
    *count = found;
    return used;
}

// A notificação `n` cabe na pilha `place` agora: a altura das que estão nela, a dela e os vãos,
// dentro da altura útil (quatro cartões ricos passavam da folha numa tela baixa e ficavam cortados,
// com o tempo correndo). A primeira sempre cabe. As alturas usam o tema e a coluna do quadro
// anterior: antes do primeiro, sem a abertura desenhada (um app aberto minimizado), só a primeira
// entra, e as outras esperam o quadro seguinte, que a entrada dela pede.
static bool app_notifs_fit(App *app, App_Notif *n, App_NotifPlace place)
{
    if (app->theme == nullptr) {
        return app_notifs_in(app, place) == 0;
    }
    u32 count = 0;
    f32 used = app_notifs_used(app, place, n, true, &count);
    return count == 0 || used + app_notif_height(app, n, place) <= app_notifs_room(app, place);
}

// A pilha `place` que deixou de caber (a janela ficou mais baixa, um texto cresceu, as que vieram
// da outra pilha): a mais nova à vista volta para a fila, com o tempo que tinha, até caber; a
// primeira fica sempre.
static void app_notifs_reframe(App *app, App_NotifPlace place)
{
    App_Notifs *s = &app->notifs;
    u32 count = 0;
    f32 used = app_notifs_used(app, place, nullptr, false, &count);
    f32 room = app_notifs_room(app, place);
    for (u32 i = s->count; i-- > 0 && count > 1 && used - 12.0f > room;) {
        App_Notif *n = &s->items[i];
        if (n->place == place && (n->phase == APP_NOTIF_ENTERING || n->phase == APP_NOTIF_SHOWN)) {
            used -= app_notif_height(app, n, place) + 12.0f;
            count--;
            n->phase = APP_NOTIF_WAITING;
            n->vis = 0.0f;
            n->placed = false;
        }
    }
}

// Ela está à vista de verdade: dentro, com a janela em foco; fora, com a pilha de fora (sem a folha
// de fora, o tempo corria com a janela longe e ela vencia sem ser vista).
static bool app_notif_exposed(const App *app, const App_Notif *n)
{
    const App_Notifs *s = &app->notifs;
    return n->place == APP_NOTIF_INSIDE ? !s->away : s->overlay_available;
}

// O passo do quadro, antes da construção (e com a janela minimizada, que roda sem alvo): o aviso
// do app, o lugar, o tempo de cada uma, as fases e a fila. Pede os quadros das animações e das
// barras (o tempo correndo, o anel girando) e o despertar do fim de cada uma.
static void app_notifs_step(App *app, bool away, bool overlay)
{
    App_Notifs *s = &app->notifs;
    u64 now = app->time_us;
    u64 dt_us = s->last_us != 0 && now > s->last_us ? now - s->last_us : 0u;
    s->last_us = now;
    f32 dt_ms = (f32) MIN(dt_us, 1000000u) / 1000.0f; // as animações não pulam mais de 1 s
    s->frame_ms = dt_ms;
    // Com "Reduzir movimento", entrar, sair e trocar de lugar acontecem de uma vez.
    f32 jump = app->state.reduce_motion ? 1.0e6f : 1.0f;
    // O tempo do intervalo desde o passo anterior, pelo estado em que ele passou: o de cada uma só
    // à vista de verdade e sem o mouse em cima (em microssegundos: o resto de cada quadro não se
    // perde). O "Desfazer" vale o tempo que o cartão oferece: parado no cartão (o mouse, a fila, a
    // troca de lugar, a janela longe), o prazo dele anda junto, antes de o aviso conferir a
    // validade dele e de a expiração apagá-lo (um intervalo sem quadros maior que o resto do prazo
    // o apagava com o cartão parado).
    for (u32 i = 0; i < s->count; i++) {
        App_Notif *n = &s->items[i];
        bool counting = (n->phase == APP_NOTIF_ENTERING || n->phase == APP_NOTIF_SHOWN) &&
                        !n->hovered && app_notif_exposed(app, n);
        if (counting) {
            n->shown_us += dt_us;
        } else if (n->undo && n->id == s->system_id && n->phase != APP_NOTIF_LEAVING) {
            app->undo.expires_us += dt_us;
            app->notice_until_us += dt_us;
            n->paused_us += dt_us; // a duração do cartão fica a mesma (app_notifs_system)
        }
    }
    app_notifs_system(app);
    app_notifs_db(app);
    app_notifs_place(app, away, overlay);
    for (u32 i = 0; i < s->count;) {
        App_Notif *n = &s->items[i];
        switch (n->phase) {
        case APP_NOTIF_WAITING:
            break;
        case APP_NOTIF_ENTERING:
            n->vis = MIN(1.0f, n->vis + jump * dt_ms / APP_NOTIF_ENTER_MS);
            n->phase = n->vis >= 1.0f ? APP_NOTIF_SHOWN : APP_NOTIF_ENTERING;
            break;
        case APP_NOTIF_SHOWN:
            break;
        case APP_NOTIF_MOVING:
            n->vis = MAX(0.0f, n->vis - jump * MAX(dt_ms, 1.0f) / APP_NOTIF_MOVE_MS);
            if (n->vis <= 0.0f) {
                n->place = s->place; // a vaga já era dela (app_notifs_in)
                n->placed = false;
                n->phase = APP_NOTIF_ENTERING;
            }
            break;
        case APP_NOTIF_LEAVING:
            n->vis = MAX(0.0f, n->vis - jump * MAX(dt_ms, 1.0f) / APP_NOTIF_LEAVE_MS);
            if (n->vis <= 0.0f) {
                app_notif_finished(app, n);
                app_notif_remove(app, i);
                continue;
            }
            break;
        }
        if (n->phase != APP_NOTIF_LEAVING && n->duration_ms > 0 &&
            n->shown_us >= (u64) n->duration_ms * 1000u) {
            app_notif_close(n, APP_NOTIF_END_EXPIRED);
        }
        i++;
    }
    app_notifs_reframe(app, APP_NOTIF_INSIDE);
    app_notifs_reframe(app, APP_NOTIF_OUTSIDE);
    // A fila, em ordem de chegada: a mais antiga que espera entra quando a pilha dela tem vaga e
    // altura; a que não cabe segura as de depois (uma menor não passa na frente).
    for (u32 i = 0; i < s->count; i++) {
        App_Notif *n = &s->items[i];
        if (n->phase != APP_NOTIF_WAITING) {
            continue;
        }
        if (app_notifs_in(app, n->place) >= APP_NOTIF_VISIBLE ||
            !app_notifs_fit(app, n, n->place)) {
            break;
        }
        n->place = s->place;
        n->phase = APP_NOTIF_ENTERING;
        n->vis = 0.0f;
        n->placed = false;
    }
}

// Os pedidos de quadro do passo: as animações (entrar, sair, trocar, a pilha se ajeitando), as
// barras e o anel (com uma à vista que tem tempo ou é de processamento) e o despertar do fim da
// mais próxima.
static void app_notifs_schedule(App *app)
{
    const App_Notifs *s = &app->notifs;
    for (u32 i = 0; i < s->count; i++) {
        const App_Notif *n = &s->items[i];
        if (n->phase == APP_NOTIF_WAITING) {
            continue;
        }
        bool moving = n->phase != APP_NOTIF_SHOWN || !n->placed || n->settling;
        bool ticking = !n->hovered && n->duration_ms > 0;
        if (moving || ticking) {
            app_request_frame(app);
            return;
        }
        if (!n->hovered && n->kind == APP_NOTIF_PROCESSING) {
            // A barra estimada anda devagar: um quadro por segundo basta (o anel, quando gira,
            // pede os dele).
            app_wake_at(app, app->time_us + 1000000u);
        }
    }
}
