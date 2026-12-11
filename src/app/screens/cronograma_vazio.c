// cronograma_vazio.c — os estados vazios do Cronograma (docs/design-visual.md, "Cronograma: estados
// vazios"): nenhum cronograma importado, um dia sem plano e a folga (dia planejado sem blocos).
// Cada um é uma cena centrada na coluna: uma ilustração de traço no sálvia (`info`; o verde é só do
// feito), com um halo suave atrás e um brilho no chão, o título em Literata, o texto, o atalho ao
// próximo plano e uma régua com um ícone (e, onde ajuda, o como fazer).
//
// As ilustrações usam a caneta, a folha e a cena comuns dos estados vazios (app_vazio.c).

// ---- As ilustrações ----------------------------------------------------------------------------

typedef enum Crono_ArtKind : u8 {
    CRONO_ART_NO_CRONO, // a folha do calendário vazia, com brilhos e a varinha: nenhum cronograma
    CRONO_ART_NO_PLAN,  // a folha com o dia vazio em destaque e um selo (ampulheta, ✓ ou nenhum)
    CRONO_ART_REST,     // a folga: o gato dormindo ao lado da caneca e dos livros
} Crono_ArtKind;

typedef struct Crono_ArtSpec {
    Crono_ArtKind kind;
    App_Icon badge; // o selo da folha (CRONO_ART_NO_PLAN); codepoint 0 = nenhum
} Crono_ArtSpec;

// A folha do calendário: as argolas, o cabeçalho e a grade dos dias; `highlight` = o dia vazio em
// destaque (a 2ª linha, 3ª coluna) e `badge`, o selo no canto (codepoint 0 = nenhum).
static void crono_art_calendar(App_Art *a, bool highlight, App_Icon badge, bool sparkles)
{
    const App_Theme *t = a->b->theme;
    App_ArtTones tone = app_art_tones(t);
    Color line = tone.line;
    f32 glow = tone.glow;
    app_art_halo(a, 160.0f, 98.0f, 96.0f, 96.0f, tone.halo, t->info);
    app_art_halo(a, 160.0f, 170.0f, 118.0f, 13.0f, tone.floor, t->info);
    App_Pen p;
    // A grade: 4 × 3 dias, finos, no tom do detalhe (é ela que faz o calendário).
    for (u32 row = 0; row < 3; row++) {
        for (u32 col = 0; col < 4; col++) {
            if (highlight && row == 1 && col == 2) {
                continue;
            }
            f32 x = 116.0f + 24.0f * (f32) col;
            f32 y = 86.0f + 20.0f * (f32) row;
            app_pen_round_rect(&p, x, y, x + 16.0f, y + 12.0f, 3.0f);
            app_art_stroke(a, &p, 1.5f, true);
        }
    }
    app_art_flush(a, tone.detail, 0.0f);
    if (sparkles) {
        app_art_sparkle(a, 82.0f, 62.0f, 6.0f);
        app_art_sparkle(a, 240.0f, 40.0f, 4.5f);
        app_art_sparkle(a, 248.0f, 118.0f, 3.5f);
        app_art_flush(a, tone.soft, 0.0f);
    }
    // A folha, o cabeçalho, as argolas e o dia vazio.
    app_pen_round_rect(&p, 104.0f, 44.0f, 216.0f, 160.0f, 14.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, true);
    app_pen_move(&p, 104.0f, 72.0f);
    app_pen_line(&p, 216.0f, 72.0f);
    app_art_stroke(a, &p, 2.0f, false);
    for (u32 i = 0; i < 2; i++) {
        f32 x = i == 0 ? 136.0f : 184.0f;
        app_pen_move(&p, x, 34.0f);
        app_pen_line(&p, x, 52.0f);
        app_art_stroke(a, &p, 3.4f, false);
    }
    if (highlight) {
        app_pen_round_rect(&p, 164.0f, 106.0f, 180.0f, 118.0f, 3.0f);
        app_art_stroke(a, &p, 2.0f, true);
    }
    app_art_flush(a, line, glow);
    if (badge.codepoint != 0) {
        // O selo cobre o canto da folha: um disco opaco (o tom da página com o sálvia), a borda e o
        // ícone.
        f32 cx = 212.0f, cy = 154.0f, r = 19.0f;
        f32 dp = a->unit / a->b->scale;
        Rect disc = {(cx - r) * a->unit, (cy - r) * a->unit, (cx + r) * a->unit,
                     (cy + r) * a->unit};
        (void) app_doc_box(a->b, a->ops, disc, app_over(t->bg, t->info, t->dark ? 0.12f : 0.10f),
                           r * dp);
        App_Pen ring;
        app_pen_move(&ring, cx, cy - r);
        for (u32 k = 1; k <= 48; k++) {
            V2 q = app_chart_polar(v2(cx, cy), r, (f32) k / 48.0f);
            app_pen_line(&ring, q.x, q.y);
        }
        app_art_stroke(a, &ring, 2.0f, true);
        app_art_flush(a, line, glow);
        app_doc_icon(a->b, a->ops, badge, 17.0f * dp, line, cx * a->unit, cy * a->unit);
    }
}

// Um "Z" do sono em (x, y), de lado `s`.
static void crono_art_z(App_Art *a, f32 x, f32 y, f32 s)
{
    App_Pen p;
    app_pen_move(&p, x, y);
    app_pen_line(&p, x + s, y);
    app_pen_line(&p, x, y + s);
    app_pen_line(&p, x + s, y + s);
    app_art_stroke(a, &p, 2.0f, false);
}

// A folga: dois livros com a caneca fumegando em cima e, ao lado, o gato enrolado dormindo, com os
// "z" subindo.
static void crono_art_rest(App_Art *a)
{
    const App_Theme *t = a->b->theme;
    App_ArtTones tone = app_art_tones(t);
    Color line = tone.line;
    Color soft = tone.detail; // os detalhes finos fazem o desenho (a caneca, o gato)
    f32 glow = tone.glow;
    app_art_halo(a, 196.0f, 104.0f, 92.0f, 92.0f, tone.halo, t->info);
    app_art_halo(a, 166.0f, 168.0f, 140.0f, 13.0f, tone.floor, t->info);
    App_Pen p;
    // Os detalhes finos: a lombada dos livros, as folhas, o vapor, o quadril do gato e os "z".
    app_pen_move(&p, 72.0f, 148.0f);
    app_pen_line(&p, 72.0f, 164.0f);
    app_art_stroke(a, &p, 1.6f, false);
    for (u32 i = 0; i < 3; i++) {
        f32 y = 151.0f + 4.5f * (f32) i;
        app_pen_move(&p, 128.0f, y);
        app_pen_line(&p, 145.0f, y);
        app_art_stroke(a, &p, 1.4f, false);
    }
    app_pen_move(&p, 128.0f, 130.0f);
    app_pen_line(&p, 128.0f, 144.0f);
    app_art_stroke(a, &p, 1.6f, false);
    app_pen_move(&p, 93.0f, 88.0f);
    app_pen_cubic(&p, 86.0f, 80.0f, 100.0f, 73.0f, 93.0f, 62.0f);
    app_art_stroke(a, &p, 2.0f, false);
    app_pen_move(&p, 106.0f, 90.0f);
    app_pen_cubic(&p, 99.0f, 82.0f, 113.0f, 76.0f, 106.0f, 67.0f);
    app_art_stroke(a, &p, 2.0f, false);
    app_pen_move(&p, 246.0f, 165.0f);
    app_pen_cubic(&p, 244.0f, 150.0f, 258.0f, 142.0f, 270.0f, 152.0f);
    app_art_stroke(a, &p, 1.8f, false);
    crono_art_z(a, 222.0f, 98.0f, 7.0f);
    crono_art_z(a, 236.0f, 82.0f, 10.0f);
    crono_art_z(a, 253.0f, 62.0f, 13.0f);
    app_art_flush(a, soft, 0.0f);

    // Os livros e a caneca.
    app_pen_round_rect(&p, 58.0f, 146.0f, 150.0f, 166.0f, 4.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, true);
    app_pen_round_rect(&p, 66.0f, 128.0f, 144.0f, 146.0f, 4.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, true);
    app_pen_move(&p, 80.0f, 96.0f);
    app_pen_line(&p, 80.0f, 120.0f);
    app_pen_quad(&p, 80.0f, 128.0f, 88.0f, 128.0f);
    app_pen_line(&p, 112.0f, 128.0f);
    app_pen_quad(&p, 120.0f, 128.0f, 120.0f, 120.0f);
    app_pen_line(&p, 120.0f, 96.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, true);
    app_pen_move(&p, 120.0f, 103.0f);
    app_pen_cubic(&p, 135.0f, 101.0f, 136.0f, 122.0f, 120.0f, 120.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, false);

    // O gato: a cabeça com as orelhas, os olhos fechados, o nariz, os bigodes, as patas, o corpo
    // enrolado e o rabo dando a volta por baixo.
    app_pen_move(&p, 181.0f, 134.0f);
    app_pen_line(&p, 179.0f, 113.0f);
    app_pen_line(&p, 191.0f, 123.0f);
    app_pen_quad(&p, 197.0f, 120.5f, 203.0f, 123.0f);
    app_pen_line(&p, 215.0f, 113.0f);
    app_pen_line(&p, 213.0f, 134.0f);
    app_pen_cubic(&p, 216.0f, 150.0f, 207.0f, 159.0f, 197.0f, 159.0f);
    app_pen_cubic(&p, 187.0f, 159.0f, 178.0f, 150.0f, 181.0f, 134.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, true);
    for (u32 i = 0; i < 2; i++) {
        f32 x = i == 0 ? 187.0f : 201.0f;
        app_pen_move(&p, x, 140.0f);
        app_pen_quad(&p, x + 3.0f, 143.5f, x + 6.0f, 140.0f);
        app_art_stroke(a, &p, 1.8f, false);
    }
    app_pen_move(&p, 195.5f, 146.0f);
    app_pen_quad(&p, 197.0f, 148.0f, 198.5f, 146.0f);
    app_art_stroke(a, &p, 1.6f, false);
    for (u32 i = 0; i < 2; i++) {
        f32 y = 147.0f + 4.0f * (f32) i;
        app_pen_move(&p, 182.0f, y);
        app_pen_line(&p, 170.0f, y - 2.0f + 4.0f * (f32) i);
        app_art_stroke(a, &p, 1.3f, false);
    }
    app_pen_round_rect(&p, 185.0f, 157.0f, 198.0f, 166.0f, 4.0f);
    app_art_stroke(a, &p, 2.0f, true);
    app_pen_round_rect(&p, 198.0f, 157.0f, 211.0f, 166.0f, 4.0f);
    app_art_stroke(a, &p, 2.0f, true);
    app_pen_move(&p, 213.0f, 128.0f);
    app_pen_cubic(&p, 232.0f, 106.0f, 272.0f, 108.0f, 283.0f, 136.0f);
    app_pen_cubic(&p, 289.0f, 152.0f, 284.0f, 166.0f, 268.0f, 166.0f);
    app_pen_line(&p, 211.0f, 166.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, false);
    app_pen_move(&p, 280.0f, 156.0f);
    app_pen_cubic(&p, 292.0f, 178.0f, 246.0f, 182.0f, 222.0f, 174.0f);
    app_pen_quad(&p, 216.0f, 171.0f, 222.0f, 169.0f);
    app_pen_cubic(&p, 244.0f, 175.0f, 270.0f, 173.0f, 273.0f, 166.0f);
    app_art_stroke(a, &p, APP_ART_STROKE, false);
    app_art_flush(a, line, glow);
}

static void crono_art_paint(App_DocBuild *b, App_DocOps *ops, f32 w, f32 h, const void *data)
{
    const Crono_ArtSpec *spec = data;
    TempArena scratch = scratch_begin(&b->arena, 1);
    App_Art a = {
        .b = b, .ops = ops, .unit = w / APP_ART_W, .w = w, .h = h, .scratch = scratch.arena};
    app_art_reset(&a);
    switch (spec->kind) {
    case CRONO_ART_NO_CRONO:
        crono_art_calendar(&a, false, spec->badge, true);
        break;
    case CRONO_ART_NO_PLAN:
        crono_art_calendar(&a, true, spec->badge, false);
        break;
    case CRONO_ART_REST:
        crono_art_rest(&a);
        break;
    }
    scratch_end(scratch);
}

// A chave do desenho no cache (app_canvas): o tipo e o selo.
static u64 crono_art_hash(const Crono_ArtSpec *art)
{
    return ((u64) art->kind << 32u) ^ art->badge.codepoint ^ ((u64) art->badge.style << 40u) ^
           0x63726f6e6fu; // "crono"
}

// ---- Os três estados -------------------------------------------------------------------------

// O próximo dia com plano a mostrar depois de `day` (o 1º da faixa, ou o primeiro depois dela): o
// dia com todos os blocos superados não conta, a folga conta (como db_load_crono). −1 = nenhum.
static i64 crono_next_planned(const App *app, i64 day)
{
    for (u32 i = 0; i < app->crono.day_count; i++) {
        i64 candidate = app->crono_week + (i64) i;
        const Db_CronoDay *planned = &app->crono.days[i];
        if (candidate > day && planned->planned && !crono_day_replanned(planned)) {
            return candidate;
        }
    }
    return app->crono.next_planned.len > 0 ? app_day_of(app->crono.next_planned) : -1;
}

// "Próximo plano: amanhã" (vazio quando não há).
static Str8 crono_next_label(const App *app, i64 day, i64 next)
{
    if (next < 0) {
        return (Str8) {0};
    }
    Str8 when = app_date_format_near(app->frame_arena, app_date_from_days(next), next - day);
    return str8_fmt(app->frame_arena, "Próximo plano: %.*s", (int) when.len,
                    (const char *) when.data);
}

// Nenhum plano no banco: a folha vazia com a varinha e quem monta os planos.
static void crono_empty_no_plan(App *app)
{
    Crono_ArtSpec art = {CRONO_ART_NO_CRONO, app->icons[APP_ICON_WAND]};
    App_EmptyScene s = {
        .paint = crono_art_paint,
        .art = &art,
        .art_hash = crono_art_hash(&art),
        .action_id = &app->crono_empty_action,
        .title = S8("Nenhum cronograma ainda"),
        .text = S8("O agente de IA monta o plano a partir do edital, do seu ritmo e do tempo "
                   "até a prova.\nPeça o seu: cada dia aparece aqui com os blocos, os materiais e "
                   "as questões."),
        .rule_icon = app_icon_for_name(app, S8("calendar")),
    };
    if (!app->has_cargo) {
        // Sem edital, o primeiro passo é escolher um (o pedido do plano vinha antes).
        s.title = S8("Escolha um edital para montar o seu plano");
        s.text = S8("O plano de cada dia sai do edital em estudo. Escolha o seu em Configurações, "
                    "ou envie por lá o PDF oficial: o agente monta o edital.");
        s.action = S8("Abrir Configurações");
    }
    bool asked = false;
    if (app->has_cargo) {
        s.ask = S8("Pedir ao agente");
        s.ask_key = S8("cronograma-novo");
        s.asked = &asked;
    }
    if (app_empty_scene(app, ui_id(app->ui, S8("vazio-sem-cronograma")), &s, app->layout.column)
            .clicked) {
        app_request_screen(app, APP_SCREEN_CONFIGURACOES);
    }
    if (asked) {
        app_assistant_propose(
            app, &(App_AssistSuggestion) {
                     // O que o dono autoriza, sem o mecanismo.
                     .title = S8("Montar a primeira etapa?"),
                     .text = S8("O agente monta os dias da primeira etapa do estudo, pelo "
                                "edital, pelo seu tempo e pelas datas das etapas. O cronograma "
                                "aparece aqui quando estiver pronto."),
                     .action = S8("Montar etapa"),
                     .prompt = app_assistant_plan_prompt(app, false),
                     .icon = APP_ICON_WAND,
                 });
    }
}

// Um dia sem plano: o que aconteceu nele (passado) ou que ainda não foi planejado, e o atalho para
// o próximo dia planejado, se existe. Também o dia que teve o plano todo superado
// (crono_day_replanned), sem nada do plano antigo.
static void crono_empty_day(Crono_Build *b)
{
    App *app = b->app;
    Arena *arena = app->frame_arena;
    i64 day = b->day_number;
    App_DateTime date = app_date_from_days(day);
    // Sem selo: a ampulheta dizia trabalho em andamento sem nenhum pedido; o dia vazio em destaque
    // já diz a falta.
    Crono_ArtSpec art = {CRONO_ART_NO_PLAN, {0}};
    App_EmptyScene s = {
        .paint = crono_art_paint,
        .art = &art,
        .action_id = &app->crono_empty_action,
        .title = day == app->today
                     ? S8("Nenhum plano para hoje")
                     : str8_fmt(arena, "Nenhum plano para %s", APP_WEEKDAYS[date.weekday]),
        .text = S8("O agente de IA ainda não planejou este dia.\nPeça o plano quando quiser: "
                   "ele aparece aqui assim que ficar pronto."),
        .rule_icon = app_icon_for_name(app, S8("calendar")),
    };
    if (day < app->today) {
        // O passado é registro: sem pedido de plano, só o que ficou do dia. O dia com o plano todo
        // superado não fala do plano antigo, que não existe mais.
        i64 minutes = crono_day_study(app, day) / 60;
        art.badge = minutes > 0 ? app->icons[APP_ICON_CHECK] : (App_Icon) {0};
        if (minutes > 0) {
            Str8 time = app_format_minutes(arena, minutes);
            s.text = str8_fmt(arena, "%.*s de estudo registrado neste dia, fora de um plano.",
                              (int) time.len, (const char *) time.data);
        } else {
            s.text = b->day->planned ? S8("Nenhum estudo registrado neste dia.")
                                     : S8("Nada foi planejado nem registrado neste dia.");
        }
    }
    s.art_hash = crono_art_hash(&art);
    i64 next = crono_next_planned(app, day);
    s.action = crono_next_label(app, day, next);
    // Hoje ou adiante, sem plano: o pedido do plano ao agente, pronto para enviar.
    bool asked = false;
    if (day >= app->today && app->has_cargo) {
        s.ask = S8("Pedir o plano ao agente");
        s.ask_key = S8("cronograma-dia");
        s.asked = &asked;
    }
    if (app_empty_scene(app, ui_id(app->ui, S8("vazio-dia")), &s, b->width).clicked) {
        crono_go_to(app, next, true);
    }
    if (asked) {
        // O cronograma é montado uma etapa por vez (método 02): um dia sem plano depois do último
        // planejado pede a próxima etapa; um no meio dele, completar a etapa. Nunca um dia solto.
        bool hole = next >= 0;
        Str8 full = app_date_format_long(arena, date, true);
        Str8 plan = app_assistant_plan_prompt(app, hole);
        app_assistant_propose(
            app, &(App_AssistSuggestion) {
                     .title = hole ? S8("Completar a etapa?") : S8("Montar a próxima etapa?"),
                     .text = hole ? S8("Este dia ficou sem plano. O agente completa os dias que "
                                       "faltam na etapa, pelo seu andamento.")
                                  : S8("Este dia ainda não tem plano. O agente monta a próxima "
                                       "etapa do estudo, pelo seu desempenho até aqui e pelo que "
                                       "falta do edital."),
                     .action = hole ? S8("Completar agora") : S8("Montar agora"),
                     .prompt = str8_fmt(arena, "%.*s\n(Um dos dias sem plano: %.*s.)",
                                        (int) plan.len, (const char *) plan.data, (int) full.len,
                                        (const char *) full.data),
                     .icon = APP_ICON_CALENDAR_DAYS,
                 });
    }
}

// A folga (dia planejado sem blocos): o gato dormindo, a nota do agente (ou a frase do dia) e o
// atalho ao próximo plano.
static void crono_empty_rest(Crono_Build *b)
{
    App *app = b->app;
    Arena *arena = app->frame_arena;
    i64 day = b->day_number;
    App_DateTime date = app_date_from_days(day);
    Str8 title = S8("Hoje é dia de folga");
    if (day != app->today) {
        Str8 weekday = str8_cstr(APP_WEEKDAYS[date.weekday]);
        // A primeira letra maiúscula (os dias começam por letra ASCII).
        title = str8_fmt(arena, "%c%.*s de folga", weekday.data[0] - 'a' + 'A',
                         (int) weekday.len - 1, (const char *) weekday.data + 1);
    }
    // A nota do agente em texto corrido (o markdown sem a marcação: cronograma_nota.c).
    Str8 text = crono_note_text(
        app, str8_fmt(arena, "dia/%.*s", (int) b->day->date.len, (const char *) b->day->date.data),
        b->day->note);
    if (text.len == 0) {
        // As frases padrão em duas linhas (a nota do agente quebra sozinha). Sem prometer amanhã: o
        // dia seguinte pode ser outra folga.
        text = day == app->today ? S8("Hoje não há estudo no plano.\nAproveite a folga para "
                                      "descansar e recuperar o foco.")
               : day < app->today
                   ? S8("O plano deixou este dia livre de estudo.")
                   : S8("O plano deixa este dia livre de estudo.\nDescanso também faz parte da "
                        "preparação.");
    }
    Crono_ArtSpec art = {CRONO_ART_REST, {0}};
    App_EmptyScene s = {
        .paint = crono_art_paint,
        .art = &art,
        .art_hash = crono_art_hash(&art),
        .action_id = &app->crono_empty_action,
        .title = title,
        .text = text,
        .rule_icon = app_icon_for_name(app, S8("leaf")),
    };
    i64 next = day >= app->today ? crono_next_planned(app, day) : -1;
    s.action = crono_next_label(app, day, next);
    if (app_empty_scene(app, ui_id(app->ui, S8("vazio-folga")), &s, b->width).clicked) {
        crono_go_to(app, next, true);
    }
}
