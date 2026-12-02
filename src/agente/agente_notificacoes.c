// agente_notificacoes.c — notificações persistentes; os destinos são os mesmos do mostrar.
static int ag_notif_action(Ag_Ctx *ctx, const Db_Notification *n)
{
    if (n->action_label.len == 0) {
        return n->action_screen.len == 0 && n->action_target.len == 0 && n->action_step.len == 0
                   ? 0
                   : ag_emit_error(ctx, AG_DADO_INVALIDO,
                                   S8("notificação: a ação precisa de rótulo e tela"), (Str8) {});
    }
    const Ag_ShowTarget *show = nullptr;
    for (u32 i = 0; i < ARRAY_COUNT(AG_SHOW_TARGETS); i++) {
        if (str8_equal(n->action_screen, str8_cstr(AG_SHOW_TARGETS[i].screen))) {
            show = &AG_SHOW_TARGETS[i];
            break;
        }
    }
    if (show == nullptr || (show->param == nullptr && n->action_target.len > 0) ||
        (n->action_step.len > 0 &&
         (!str8_equal(n->action_screen, S8("simulados")) || n->action_target.len == 0))) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             S8("notificação: tela, alvo ou etapa incompatíveis com o mostrar"),
                             (Str8) {});
    }
    if (n->action_target.len > 0) {
        if (str8_equal(n->action_screen, S8("cronograma")) && !ag_date_ok(n->action_target)) {
            return ag_emit_error(ctx, AG_DADO_INVALIDO,
                                 S8("notificação: o alvo do cronograma é uma data AAAA-MM-DD"),
                                 (Str8) {});
        }
        if (show->sql != nullptr) {
            Db_Arg arg = {.kind = DB_CELL_TEXT, .s = n->action_target};
            if (!str8_equal(ag_scalar(ctx, show->sql, &arg, 1), S8("1"))) {
                return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                                     str8_fmt(ctx->arena,
                                              "notificação: %s não existe no edital em estudo",
                                              show->what),
                                     (Str8) {});
            }
        }
    }
    return 0;
}

static int ag_notif_result(Ag_Ctx *ctx, const Db_Notification *n)
{
    Str8 rev = ag_scalar(ctx, "SELECT coalesce(max(id), 0) FROM mudanca", nullptr, 0);
    i64 revision = 0;
    if (ag_parse_i64(rev, &revision)) {
        ctx->revision = revision;
    }
    bool open = str8_equal(
        ag_scalar(ctx, "SELECT count(*) FROM configuracao WHERE chave = 'app_aberto'", nullptr, 0),
        S8("1"));
    return ag_emit_write(
        ctx, str8_fmt(ctx->arena, "{\"id\":%lld,\"versao\":%lld,\"app_aberto\":%s,\"aviso\":%s}",
                      (long long) n->id, (long long) n->version, open ? "true" : "false",
                      open ? "null"
                           : "\"O app está fechado; a notificação foi gravada e não aparecerá na "
                             "próxima abertura.\""));
}

static int ag_notif_find(Ag_Ctx *ctx, Str8 ref, Db_Notification *out)
{
    Db_Notification *list = nullptr;
    u32 count = 0;
    Str8 error = {};
    if (!db_load_notifications(ctx->db, ctx->arena, &list, &count, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    // A referência é o id ou a chave (uma chave pode ser só de algarismos): o id de uma e a chave
    // de outra é recusado, para não mexer na errada.
    i64 id = 0;
    bool numeric = ag_parse_i64(ref, &id);
    const Db_Notification *by_id = nullptr;
    const Db_Notification *by_key = nullptr;
    for (u32 i = 0; i < count; i++) {
        by_id = numeric && list[i].id == id ? &list[i] : by_id;
        by_key = str8_equal(ref, list[i].key) ? &list[i] : by_key;
    }
    if (by_id != nullptr && by_key != nullptr && by_id != by_key) {
        return ag_emit_error(
            ctx, AG_USO,
            str8_fmt(ctx->arena,
                     "\"%.*s\" é o id de uma notificação ativa e a chave de outra (id %lld): use "
                     "o id da que quer",
                     (int) ref.len, (const char *) ref.data, (long long) by_key->id),
            (Str8) {});
    }
    if (by_id != nullptr || by_key != nullptr) {
        *out = by_id != nullptr ? *by_id : *by_key;
        return 0;
    }
    return ag_emit_error(ctx, AG_NAO_ENCONTRADO,
                         S8("notificação ativa não encontrada no edital em estudo"), (Str8) {});
}

static int ag_notif_fields(Ag_Ctx *ctx, Db_Notification *n)
{
    if (ag_has(ctx, "contexto") && ag_has(ctx, "sem-contexto")) {
        return ag_emit_error(ctx, AG_DADO_INVALIDO,
                             S8("use --contexto ou --sem-contexto, uma opção só"), (Str8) {});
    }
    if (ag_has(ctx, "tipo")) {
        Str8 kind = ag_arg(ctx, "tipo");
        for (u32 i = 0; i < DB_NOTIF_KIND_COUNT; i++) {
            if (str8_equal(kind, db_notification_kind_name((Db_NotifKind) i))) {
                n->kind = (Db_NotifKind) i;
            }
        }
    }
    if (ag_has(ctx, "titulo")) {
        n->title = ag_arg(ctx, "titulo");
    }
    if (ag_has(ctx, "texto")) {
        n->text = ag_arg(ctx, "texto");
    }
    if (ag_has(ctx, "contexto")) {
        n->context = ag_arg(ctx, "contexto");
    }
    if (ag_has(ctx, "sem-contexto")) {
        n->context = (Str8) {};
    }
    if (ag_has(ctx, "acao")) {
        n->action_label = ag_arg(ctx, "acao");
        if (n->action_label.len == 0) {
            n->action_screen = n->action_target = n->action_step = (Str8) {};
        }
    }
    if (ag_has(ctx, "acao-tela")) {
        n->action_screen = ag_arg(ctx, "acao-tela");
    }
    if (ag_has(ctx, "acao-alvo")) {
        n->action_target = ag_arg(ctx, "acao-alvo");
    }
    if (ag_has(ctx, "acao-etapa")) {
        n->action_step = ag_arg(ctx, "acao-etapa");
    }
    const char *params[] = {"duracao", "progresso", "estimativa"};
    i32 *values[] = {&n->duration_s, &n->progress, &n->estimate_s};
    const i64 mins[] = {0, -1, 0}, maxs[] = {3600, 100, 86400};
    for (u32 i = 0; i < ARRAY_COUNT(params); i++) {
        if (!ag_has(ctx, params[i])) {
            continue;
        }
        i64 v = 0;
        Str8 text = ag_arg(ctx, params[i]);
        bool fixed = i == 0 && str8_equal(text, S8("fixa"));
        if ((!fixed && !ag_parse_i64(text, &v)) || v < mins[i] || v > maxs[i]) {
            return ag_emit_error(ctx, AG_DADO_INVALIDO,
                                 str8_fmt(ctx->arena, "--%s: use %lld a %lld%s", params[i],
                                          (long long) mins[i], (long long) maxs[i],
                                          i == 0 ? " ou fixa" : ""),
                                 (Str8) {});
        }
        *values[i] = (i32) v;
    }
    return ag_notif_action(ctx, n);
}

static int ag_notif_save(Ag_Ctx *ctx, Db_Notification *n)
{
    int code = ag_notif_fields(ctx, n);
    if (code != 0) {
        return code;
    }
    Str8 error = {};
    if (!db_notification_save(ctx->db, ctx->arena, n, ctx->now, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    return ag_notif_result(ctx, n);
}

static int ag_op_notificar(Ag_Ctx *ctx)
{
    Db_Notification n = {
        .title = ctx->args.positional[1], .key = ag_arg(ctx, "chave"), .progress = -1};
    bool found = false;
    for (u32 i = 0; i < DB_NOTIF_KIND_COUNT; i++) {
        if (str8_equal(ctx->args.positional[0], db_notification_kind_name((Db_NotifKind) i))) {
            n.kind = (Db_NotifKind) i;
            found = true;
            break;
        }
    }
    if (!found || (ag_has(ctx, "chave") && n.key.len == 0)) {
        return ag_emit_error(
            ctx, AG_DADO_INVALIDO,
            S8("notificar: informe tipo (sucesso, info, alerta, erro, processamento) e título nos "
               "posicionais; a chave opcional não pode ser vazia"),
            (Str8) {});
    }
    const i32 durations[] = {6, 8, 10, 12, 0};
    n.duration_s = durations[n.kind];
    // Sem contexto por padrão: o cartão limpo; só o --contexto o põe.
    return ag_notif_save(ctx, &n);
}

static int ag_op_notificacao_atualizar(Ag_Ctx *ctx)
{
    Db_Notification n = {};
    int code = ag_notif_find(ctx, ctx->args.positional[0], &n);
    return code != 0 ? code : ag_notif_save(ctx, &n);
}

static int ag_op_notificacao_fechar(Ag_Ctx *ctx)
{
    Db_Notification n = {};
    int code = ag_notif_find(ctx, ctx->args.positional[0], &n);
    if (code != 0) {
        return code;
    }
    Str8 error = {};
    if (!db_notification_finish(ctx->db, ctx->arena, n.id, 0, DB_NOTIF_FECHADA, ctx->now, &error)) {
        return ag_emit_db_error(ctx, error);
    }
    n.version++;
    return ag_notif_result(ctx, &n);
}
