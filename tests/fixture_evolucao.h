// fixture_evolucao.h — o cenário de exemplo da Evolução: um retrato inteiro (Db_Evolution) de
// doze semanas de preparação, coerente e relativo ao dia de hoje do app, para as capturas
// (`--evolucao-exemplo`, só no headless) e os testes. Nunca entra no app SDL.
#ifndef TEST_FIXTURE_EVOLUCAO_H
#define TEST_FIXTURE_EVOLUCAO_H

// "AAAA-MM-DD" de um dia do app.
static Str8 app_test_evo_date(Arena *arena, i64 day)
{
    return app_date_format_iso(arena, app_date_from_days(day));
}

// Um número pseudoaleatório estável de 0 a 999 (o mesmo cenário em toda captura).
static u32 app_test_evo_noise(u32 seed)
{
    seed ^= seed << 13u;
    seed ^= seed >> 17u;
    seed ^= seed << 5u;
    return seed % 1000u;
}

static void app_test_evolucao_example(App *app)
{
    App_Evolucao *e = &app->evolucao;
    evolucao_close_docs(app);
    if (e->arena == nullptr) {
        e->arena = arena_create(0);
    }
    arena_clear(e->arena);
    Arena *arena = e->arena;
    e->example = true;
    e->loaded = true;
    e->loaded_today = app->today;
    e->error = (Str8) {0};
    Db_Evolution *s = &e->source;
    *s = (Db_Evolution) {0};
    i64 today = app->today;
    i64 monday = evo_monday(today);
    i64 first = monday - (i64) 11 * 7; // doze semanas, a de hoje inclusive
    s->today = app_test_evo_date(arena, today);
    s->preparation_first = app_test_evo_date(arena, first);
    // A prova do edital ativo, como a contagem da moldura (sem data, 73 dias adiante).
    App_DateTime prova = {0};
    i64 exam = app_date_parse_iso(app->cargo.prova_em, &prova) && app_date_days(prova) > today
                   ? app_date_days(prova)
                   : today + 73;
    s->exam_date = app_test_evo_date(arena, exam);
    s->stage = S8("teoria");
    // O plano de etapas: o estudo teórico até dois quintos do que falta, depois a revisão, os
    // simulados e a revisão final em partes iguais; cada etapa com ao menos um dia, qualquer que
    // seja a distância até a prova.
    i64 span = exam - today;
    i64 cuts[5] = {first, today + span * 2 / 5, today + span * 3 / 5, today + span * 4 / 5, exam};
    for (u32 i = 1; i < 5; i++) {
        cuts[i] = cuts[i] > cuts[i - 1] ? cuts[i] : cuts[i - 1] + 1;
    }
    static const char *const keys[4] = {"teoria", "revisao", "simulados", "reta-final"};
    s->plan = PUSH_ARRAY(arena, Db_EvoStage, 4);
    s->plan_count = 4;
    for (u32 i = 0; i < 4; i++) {
        s->plan[i] = (Db_EvoStage) {.key = str8_cstr(keys[i]),
                                    .start = app_test_evo_date(arena, cuts[i]),
                                    .end = app_test_evo_date(arena, cuts[i + 1] - 1),
                                    .days = (u32) (cuts[i + 1] - cuts[i])};
    }
    s->full_seconds = 3LL * 3600; // o dia cheio sem ajuste (db_evolucao.h)

    // As matérias do edital ativo: completude, revisão, acervo e o último simulado.
    static const u32 done_pct[] = {78, 62, 55, 48, 71, 67};
    static const u32 reviewed_pct[] = {56, 40, 38, 30, 52, 44};
    static const u32 bank_pct[] = {74, 60, 100, 63, 70, 58};
    static const u32 sim_hits[][2] = {{7, 10}, {4, 5}, {5, 5}, {11, 15}, {6, 8}, {5, 6}};
    u32 count = MIN(app->cargo.materia_count, 6u);
    s->materia_count = count;
    s->materias = PUSH_ARRAY(arena, Db_EvoMateria, MAX(count, 1u));
    for (u32 m = 0; m < count; m++) {
        const Db_Item *item = &app->cargo.materias[m];
        Db_EvoMateria *em = &s->materias[m];
        em->key = item->key;
        em->name = item->name;
        em->topics = MAX(item->leaf_count, 1u);
        em->done = em->topics * done_pct[m] / 100u;
        em->reviewed = em->topics * reviewed_pct[m] / 100u;
        em->bank = 40u + 12u * m;
        em->bank_done = em->bank * bank_pct[m] / 100u;
        em->sim_correct = sim_hits[m][0];
        em->sim_total = sim_hits[m][1];
        s->coverage.topics += em->topics;
        s->coverage.done += em->done;
        s->bank += em->bank;
        s->bank_done += em->bank_done;
    }
    s->totals.notes_reviewed = 48;
    s->totals.simulados = 8;
    s->simulado.has = true;
    s->simulado.title = S8("Simulado 8");
    s->simulado.date = app_test_evo_date(arena, today - 2);
    s->simulado.score_cents = 840;
    s->simulado.max_cents = 1000;

    // As semanas: a atividade crescendo, com um tropeço na quinta; o acerto subindo por matéria.
    static const u32 questions[] = {96, 132, 160, 210, 188, 236, 262, 300, 286, 334, 362, 140};
    static const u32 topics[] = {6, 9, 11, 12, 10, 13, 14, 15, 13, 16, 17, 6};
    static const u32 hours[] = {14, 16, 19, 22, 20, 24, 25, 28, 26, 30, 32, 12};
    static const u32 accuracy_start[] = {47, 40, 54, 35, 44, 50};
    static const u32 accuracy_gain[] = {29, 21, 29, 34, 24, 20};
    s->week_count = 12 * count;
    s->weeks = PUSH_ARRAY(arena, Db_EvoWeekPoint, MAX(12 * count, 1u));
    for (u32 w = 0; w < 12; w++) {
        Str8 week = app_test_evo_date(arena, first + (i64) w * 7);
        for (u32 m = 0; m < count; m++) {
            u32 n = 20u + (w * 7u + m * 3u) % 14u;
            f32 dip = w == 4 ? -4.0f : 0.0f; // a semana difícil
            f32 pct = (f32) accuracy_start[m] + (f32) accuracy_gain[m] * (f32) w / 11.0f + dip;
            u32 correct = (u32) ((f32) n * pct / 100.0f + 0.5f);
            s->weeks[(u64) w * count + m] = (Db_EvoWeekPoint) {
                .week = week, .materia = m, .n = n, .correct = correct, .enough = true};
        }
    }
    // A Língua Portuguesa da terceira semana teve poucas questões: o ponto falta (a linha pula).
    if (count > 0) {
        Db_EvoWeekPoint *thin = &s->weeks[(u64) 2 * count];
        thin->n = 5;
        thin->correct = 3;
        thin->enough = false;
    }

    // Os dias da preparação: o plano de cada dia, o feito e o foco (domingo sem plano).
    i64 last = exam;
    s->day_count = (u32) (last - first + 1);
    s->days = PUSH_ARRAY(arena, Db_EvoDay, s->day_count);
    for (u32 i = 0; i < s->day_count; i++) {
        i64 day = first + (i64) i;
        Db_EvoDay *d = &s->days[i];
        d->date = app_test_evo_date(arena, day);
        bool sunday = (i % 7u) == 6u;
        d->blocks = sunday ? 0 : 3;
        d->planned_minutes = sunday ? 0 : 240;
        if (day > today) {
            continue;
        }
        u32 noise = app_test_evo_noise(i * 2654435761u + 17u);
        // A atividade da semana dividida pelos seis dias úteis (o resto no primeiro), e as horas
        // dela pelos blocos feitos de cada dia.
        u32 w = i / 7u;
        if (sunday) {
            d->study_seconds = noise < 350 ? 3600 : 0;
            s->time.seconds += d->study_seconds;
            continue;
        }
        d->answers = questions[w] / 6u + (i % 7u == 0 ? questions[w] % 6u : 0u);
        d->topics = topics[w] / 6u + (i % 7u == 0 ? topics[w] % 6u : 0u);
        d->blocks_done = noise < 90 ? 0 : noise < 260 ? 1 : noise < 420 ? 2 : 3;
        if (day == today) {
            d->blocks_done = 1;
        }
        d->study_seconds = (i64) d->blocks_done * (45 + noise % 30) * 60 * (i64) hours[w] / 24;
        s->time.seconds += d->study_seconds;
        d->questions_planned = 30;
        d->questions_done = d->blocks_done * 12u;
    }
    // O nível de cada dia e as sequências de hoje, pela regra de v_consistencia
    // (brain/API/banco-de-dados.md, "As visões e os indicadores"), que o retrato traria do banco.
    u32 run = 0;
    for (u32 i = 0; i < s->day_count && first + (i64) i <= today; i++) {
        Db_EvoDay *d = &s->days[i];
        bool active = d->blocks_done > 0 || d->study_seconds > 0 || d->questions_done > 0;
        bool full = d->blocks > 0 && d->blocks_done >= d->blocks;
        bool half = (d->blocks > 0 && 2 * d->blocks_done >= d->blocks) || d->study_seconds >= 5400;
        d->level = !active ? 0 : full ? (d->study_seconds >= 10800 ? 4 : 3) : half ? 2 : 1;
        u32 before = run;
        run = d->level > 0 ? run + 1 : 0;
        s->best_streak = MAX(s->best_streak, run);
        s->planned_days += d->blocks > 0 ? 1u : 0u;
        s->done_days += full ? 1u : 0u;
        s->streak = d->level > 0 ? run : before;
    }

    // As notas dos simulados, uma por semana desde a quinta.
    static const i32 scores[] = {520, 580, 640, 690, 670, 750, 810, 840};
    s->score_count = 8;
    s->scores = PUSH_ARRAY(arena, Db_EvoScore, 8);
    for (u32 i = 0; i < 8; i++) {
        s->scores[i] =
            (Db_EvoScore) {.title = str8_fmt(arena, "Simulado %u", i + 1u),
                           .date = app_test_evo_date(arena, today - 2 - (i64) 7 * (7 - i)),
                           .score_cents = scores[i],
                           .max_cents = 1000};
    }
    s->score_summary = (Db_EvoScoreSummary) {.count = 8, .best = 840, .first = 520, .last = 840};

    // O relatório do agente: a situação, os pontos críticos e os positivos lado a lado, o raio-x
    // numa tabela (título, ícone e cor do agente), o plano com uma chamada e a conclusão.
    static const struct {
        const char *kind;
        const char *title;
        const char *icon;
        const char *color;
        const char *width;
        const char *text;
    } report[] = {
        // O texto confere com os números da página (o exemplo dizia 63% com 57% no topo, e a "menor
        // completude" não era a menor).
        {"situacao", "", "", "", "inteira",
         "O estudo teórico chegou a **57%** do edital (93 de 164 tópicos), com mais avanço em "
         "Língua Portuguesa (77%). O último simulado deu **8,40**, **+3,20** pontos desde o "
         "primeiro. A semana passada teve **7 de 7** dias de estudo, mas o plano foi cumprido "
         "inteiro em 34 dos 67 dias com plano, e as horas estão em 52% das previstas."},
        {"atencao", "", "", "", "metade",
         "- **Conhecimentos Específicos:** a menor completude (47%), na matéria de maior peso.\n"
         "- **Conhecimentos Gerais:** a revisão está atrás do estudo (40% contra 60%).\n"
         "- **Licitações:** 8 de 21 certas nas primeiras tentativas, abaixo de 60% há quatro "
         "semanas."},
        {"avanco", "", "", "", "metade",
         "- A nota subiu de 5,20 para 8,40 em oito simulados, com uma queda no quinto (6,70).\n"
         "- O acerto subiu em todas as matérias; Conhecimentos Específicos passou de 35% para "
         "**68%** em doze semanas.\n"
         "- O volume de respostas quase quadruplicou desde a primeira semana."},
        {"outro", "Raio-x por matéria", "table-list", "azul", "inteira",
         "| Matéria | Estudado | Acerto (4 sem.) | Tendência |\n"
         "|---|---:|---:|---|\n"
         "| Língua Portuguesa | 77% | 72% | subindo |\n"
         "| Conhecimentos Gerais | 60% | 58% | estável |\n"
         "| Raciocínio Lógico | 50% | 77% | oscilando |\n"
         "| Conhecimentos Específicos | 47% | 66% | subindo |"},
        {"recomendacao", "", "", "", "inteira",
         "- **Próximas 2 semanas:** avançar em Conhecimentos Específicos (licitações e contratos), "
         "com duas baterias curtas por semana.\n"
         "- Revisar as notas de Conhecimentos Gerais em ciclos de 7 e 21 dias.\n"
         "- **Meta da semana:** um simulado completo até sábado."},
        {"conclusao", "", "", "", "inteira",
         "O ritmo é constante e a nota vem subindo. O que mais pesa agora é Conhecimentos "
         "Específicos: a matéria de maior peso e a menos estudada."},
    };
    Str8 written =
        str8_fmt(arena, "%.*s 04:20:00", (int) s->today.len, (const char *) s->today.data);
    s->observation_count = ARRAY_COUNT(report);
    s->observations = PUSH_ARRAY(arena, Db_Observation, ARRAY_COUNT(report));
    for (u32 i = 0; i < ARRAY_COUNT(report); i++) {
        s->observations[i] = (Db_Observation) {
            .key = str8_fmt(arena, "exemplo-%s", report[i].kind),
            .kind = str8_cstr(report[i].kind),
            .date = s->today,
            .author = S8("claude"),
            .batch = S8("relatorio-exemplo"),
            .text = str8_cstr(report[i].text),
            .base = S8("3.256 questões, 8 simulados e 70 blocos do plano"),
            .written_at = written,
            .title = str8_cstr(report[i].title),
            .icon = str8_cstr(report[i].icon),
            .color = str8_cstr(report[i].color),
            .width = str8_cstr(report[i].width),
        };
    }
    s->observations[4].action = S8("Duas baterias de Licitações na semana que vem");
    s->observations[4].action_day = app_test_evo_date(arena, today + 2);
    evolucao_open_docs(app);
}

#endif
