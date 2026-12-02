// evolucao_data.c — Evolução: a carga do retrato (db_load_evolution, a preparação inteira), refeita
// ao entrar na aba e na virada do dia, e as contas que a tela tira dele, sem desenho: os números do
// cabeçalho com as metas, a etapa do estudo, o calendário da consistência com as sequências, as
// semanas dos gráficos e as escalas.

// O dia (contado desde a época do app) de "AAAA-MM-DD"; -1 se não é um dia.
static i64 evo_day(Str8 date)
{
    App_DateTime parsed = {0};
    return date.len >= 10 && app_date_parse_iso(str8_prefix(date, 10), &parsed)
               ? app_date_days(parsed)
               : -1;
}

// A segunda-feira da semana do dia `day`.
static i64 evo_monday(i64 day)
{
    App_DateTime date = app_date_from_days(day);
    return day - (i64) ((date.weekday + 6) % 7); // weekday: 0 = domingo
}

static void evolucao_close_docs(App *app)
{
    App_Evolucao *e = &app->evolucao;
    for (u32 i = 0; i < e->doc_count; i++) {
        app_doc_close(e->docs[i]);
        e->docs[i] = nullptr;
    }
    e->doc_count = 0;
}

// Abre o texto de cada observação do relatório (markdown na família da interface).
static void evolucao_open_docs(App *app)
{
    App_Evolucao *e = &app->evolucao;
    u32 count = MIN(e->source.observation_count, APP_EVO_DOCS);
    for (u32 i = 0; i < count; i++) {
        const Db_Observation *o = &e->source.observations[i];
        Str8 key = str8_fmt(app->frame_arena, "evolucao/%.*s", (int) o->key.len,
                            (const char *) o->key.data);
        e->docs[i] = app_doc_open(app, key, o->text, nullptr, 0, APP_DOC_SANS | APP_DOC_SMALL);
    }
    e->doc_count = count;
}

// O passo de dados: o retrato, quando a aba abre, quando o dia vira e quando algum domínio que ela
// mostra mudou (`stale`); o cenário de exemplo não relê.
static void evolucao_load(App *app, bool entering, bool stale)
{
    App_Evolucao *e = &app->evolucao;
    if (e->example) {
        return;
    }
    // Entrar não relê: as gerações dizem quando o banco mudou (as gravações do app sobem a do
    // domínio, app_wrote; as de fora chegam pelo diário), e a virada do dia, quando o hoje mudou.
    // Reler a cada entrada custava a página inteira (no volume fogo, 236 ms) sem nada novo.
    (void) entering;
    if (e->loaded && e->loaded_today == app->today && !stale) {
        return;
    }
    evolucao_close_docs(app);
    if (e->arena == nullptr) {
        e->arena = arena_create(0);
    }
    arena_clear(e->arena);
    e->source = (Db_Evolution) {0};
    e->error = (Str8) {0};
    e->loaded = true;
    e->loaded_today = app->today;
    if (app->db == nullptr || !app->has_cargo || !app->local_valid) {
        return;
    }
    Str8 today = app_date_format_iso(e->arena, app_date_from_days(app->today));
    Str8 error = {0};
    if (!db_load_evolution(app->db, e->arena, today, 0, &e->source, &error)) {
        e->source = (Db_Evolution) {0};
        e->error = str8_copy(e->arena, error);
        return;
    }
    evolucao_open_docs(app);
}

// ---- A etapa do estudo -------------------------------------------------------------------------

typedef struct Evo_Stage {
    const char *key; // o valor de "etapa" nas observações (brain/API/conteudo/observacoes.md)
    const char *label;
    App_IconId icon;
} Evo_Stage;

static const Evo_Stage EVO_STAGES[] = {
    {"edital", "Montagem do edital", APP_ICON_FILE_LINES},
    {"planejamento", "Planejamento do cronograma", APP_ICON_CALENDAR_DAYS},
    {"teoria", "Estudo teórico", APP_ICON_BOOK_OPEN},
    {"revisao", "Revisão e bateria de questões", APP_ICON_ARROWS_ROTATE},
    {"simulados", "Simulados", APP_ICON_CLIPBOARD_LIST},
    {"reta-final", "Revisão final", APP_ICON_BULLSEYE},
};

#define EVO_STAGE_COUNT ((u32) ARRAY_COUNT(EVO_STAGES))

// A etapa atual (0 a 5): só a que o relatório mais recente do agente declarou
// (brain/API/banco-de-dados.md, "As visões e os indicadores"); sem declaração (ou com uma que o app
// não conhece), EVO_STAGE_COUNT: não declarada.
static u32 evo_stage(const Db_Evolution *e)
{
    for (u32 i = 0; i < EVO_STAGE_COUNT; i++) {
        if (str8_equal(e->stage, str8_cstr(EVO_STAGES[i].key))) {
            return i;
        }
    }
    return EVO_STAGE_COUNT;
}

// ---- A consistência ----------------------------------------------------------------------------

#define EVO_HEAT_WEEKS 53u

typedef struct Evo_HeatDay {
    i64 day;
    u8 level;              // 0 sem estudo; 1 a 4, do pouco ao dia cheio
    bool future;           // depois de hoje
    bool before;           // antes do primeiro dia da preparação (a largura que sobrou)
    bool known;            // dentro da faixa com dados (o retrato tem o dia)
    const Db_EvoDay *data; // nulo fora da faixa do retrato
} Evo_HeatDay;

typedef struct Evo_Heat {
    i64 first; // a segunda-feira da primeira coluna
    u32 weeks;
    Evo_HeatDay days[EVO_HEAT_WEEKS * 7u];
    // A consistência de hoje, de v_consistencia (o retrato): as sequências e os dias com plano.
    u32 streak;       // dias seguidos com estudo até hoje (hoje sem estudo ainda não quebra)
    u32 best;         // a maior sequência
    u32 done_days;    // dias com plano cumprido inteiro, até hoje
    u32 planned_days; // dias com plano, até hoje
} Evo_Heat;

// O calendário da preparação inteira: da semana do primeiro dia (o primeiro plano, estudo, resposta
// ou marcação) até a da prova (sem prova, até a semana de hoje), no máximo 53 semanas (as mais
// recentes, e a de hoje sempre dentro). Com menos de `columns` semanas, as que faltam entram antes
// da preparação (o calendário enche a largura com os quadrados no tamanho certo).
static void evo_heat_build(const Db_Evolution *e, i64 today, u32 columns, Evo_Heat *out)
{
    *out = (Evo_Heat) {0};
    i64 start = evo_day(e->preparation_first);
    if (e->day_count > 0) {
        i64 first_day = evo_day(e->days[0].date);
        start = start < 0 ? first_day : MIN(start, first_day);
    }
    if (start < 0 || start > today) {
        start = today;
    }
    i64 end = evo_day(e->exam_date);
    end = end < today ? today : end;
    i64 first = evo_monday(start);
    i64 last = evo_monday(end) + 6;
    i64 weeks = (last - first + 1) / 7;
    if (weeks > (i64) EVO_HEAT_WEEKS) {
        // As mais recentes: a semana de hoje fica, com até 8 semanas de futuro à direita.
        i64 future = MIN((last - evo_monday(today) - 6) / 7, (i64) 8);
        last = evo_monday(today) + 6 + future * 7;
        first = last - (i64) EVO_HEAT_WEEKS * 7 + 1;
        weeks = EVO_HEAT_WEEKS;
    }
    if (weeks < (i64) MIN(columns, EVO_HEAT_WEEKS)) {
        weeks = (i64) MIN(columns, EVO_HEAT_WEEKS);
        first = last - weeks * 7 + 1;
    }
    out->first = first;
    out->weeks = (u32) weeks;
    i64 data_first = e->day_count > 0 ? evo_day(e->days[0].date) : INT64_MAX;
    for (u32 i = 0; i < out->weeks * 7u; i++) {
        Evo_HeatDay *d = &out->days[i];
        d->day = first + (i64) i;
        d->future = d->day > today;
        d->before = d->day < start;
        i64 index = d->day - data_first;
        if (data_first != INT64_MAX && index >= 0 && index < (i64) e->day_count) {
            d->data = &e->days[index];
            d->known = true;
            d->level = d->future ? 0 : d->data->level;
        }
    }
    out->streak = e->streak;
    out->best = e->best_streak;
    out->done_days = e->done_days;
    out->planned_days = e->planned_days;
}

// ---- Escalas e textos --------------------------------------------------------------------------

// Um eixo de 0 a `max` em passos `step`: os dois "redondos" (1, 2, 2,5 ou 5 vezes uma potência de
// 10) com cerca de `ticks` divisões acima do maior valor.
typedef struct Evo_Axis {
    f64 max;
    f64 step;
} Evo_Axis;

static Evo_Axis evo_axis(f64 value, u32 ticks)
{
    value = MAX(value, 1.0);
    f64 raw = value / (f64) MAX(ticks, 1u);
    f64 power = 1.0;
    while (power * 10.0 <= raw) {
        power *= 10.0;
    }
    while (power > raw) {
        power /= 10.0;
    }
    const f64 nice[] = {1.0, 2.0, 2.5, 5.0, 10.0};
    f64 step = power * 10.0;
    for (u32 i = 0; i < ARRAY_COUNT(nice); i++) {
        if (power * nice[i] >= raw) {
            step = power * nice[i];
            break;
        }
    }
    f64 max = ceil(value / step - 1e-9) * step;
    return (Evo_Axis) {.max = max, .step = step};
}

// O eixo de uma contagem: o passo é inteiro (>= 1), senão os rótulos arredondados se repetiriam
// ("1 1 1 0 0 0" com poucas questões numa semana).
static Evo_Axis evo_count_axis(f64 value, u32 ticks)
{
    Evo_Axis axis = evo_axis(value, ticks);
    if (axis.step < 1.0) {
        axis = (Evo_Axis) {.max = MAX(ceil(value - 1e-9), 1.0), .step = 1.0};
    }
    return axis;
}

// A nota de um simulado na escala de 0 a 10 (centésimos), para pôr numa linha só os que têm
// máximos diferentes; sem máximo, a nota como veio.
static i32 evo_score_norm(const Db_EvoScore *s)
{
    return s->max_cents > 0
               ? (i32) (((i64) s->score_cents * 1000 + s->max_cents / 2) / s->max_cents)
               : s->score_cents;
}

// "1.250" (milhar com ponto) de um inteiro.
static Str8 evo_thousands(Arena *arena, i64 value)
{
    char digits[32];
    i32 n = snprintf(digits, sizeof(digits), "%lld", (long long) (value < 0 ? -value : value));
    char out[48];
    i32 at = 0;
    if (value < 0) {
        out[at++] = '-';
    }
    for (i32 i = 0; i < n; i++) {
        if (i > 0 && (n - i) % 3 == 0) {
            out[at++] = '.';
        }
        out[at++] = digits[i];
    }
    return str8_copy(arena, str8((const u8 *) out, (u64) at));
}

// O tempo de estudo no formato do app ("57 h 30 min", "45 min": a Evolução tinha o dela, "57h
// 30min", e cortava os minutos de cem horas em diante).
static Str8 evo_hours_text(Arena *arena, i64 seconds)
{
    return app_format_minutes(arena, MAX(seconds, 0) / 60);
}

// "8,40" de centésimos.
static Str8 evo_points(Arena *arena, i32 cents)
{
    i32 magnitude = cents < 0 ? -cents : cents;
    return str8_fmt(arena, "%s%d,%02d", cents < 0 ? "−" : "", magnitude / 100, magnitude % 100);
}

// "dd/mm" de "AAAA-MM-DD".
static Str8 evo_day_month(Arena *arena, Str8 date)
{
    i64 day = evo_day(date);
    if (day < 0) {
        return (Str8) {0};
    }
    App_DateTime d = app_date_from_days(day);
    return str8_fmt(arena, "%02d/%02d", d.day, d.month);
}

// ---- Os números do cabeçalho -------------------------------------------------------------------

typedef enum : u8 {
    EVO_GOAL_HOURS,     // horas de estudo / as previstas no plano até hoje
    EVO_GOAL_QUESTIONS, // questões do acervo já respondidas / as do acervo
    EVO_GOAL_TOPICS,    // tópicos concluídos / os marcáveis do edital
    EVO_GOAL_NOTES,     // notas revisadas (sem meta)
    EVO_GOAL_SIMULADOS, // simulados entregues (sem meta)
    EVO_GOALS,
} Evo_GoalKind;

// Um número do cabeçalho: o valor e a meta (0 = sem meta).
typedef struct Evo_Goal {
    u64 value;
    u64 goal;
} Evo_Goal;

// Os números do cabeçalho, da preparação inteira, no dia `today`. A meta das horas é o plano até
// hoje (os minutos previstos nos blocos dos dias que já chegaram), não o plano inteiro: os agentes
// planejam por semanas, e a meta cresceria a cada semana nova.
static void evo_goals(const Db_Evolution *e, i64 today, Evo_Goal out[EVO_GOALS])
{
    u64 planned = 0;
    for (u32 i = 0; i < e->day_count; i++) {
        i64 day = evo_day(e->days[i].date);
        if (day >= 0 && day <= today && e->days[i].planned_minutes > 0) {
            planned += (u64) e->days[i].planned_minutes * 60u;
        }
    }
    out[EVO_GOAL_HOURS] = (Evo_Goal) {(u64) MAX(e->time.seconds, 0), planned};
    // O acervo do edital inteiro: cada questão uma vez, mesmo ligada a duas matérias (D9).
    out[EVO_GOAL_QUESTIONS] = (Evo_Goal) {e->bank_done, e->bank};
    out[EVO_GOAL_TOPICS] = (Evo_Goal) {e->coverage.done, e->coverage.topics};
    out[EVO_GOAL_NOTES] = (Evo_Goal) {e->totals.notes_reviewed, 0};
    out[EVO_GOAL_SIMULADOS] = (Evo_Goal) {e->totals.simulados, 0};
}
