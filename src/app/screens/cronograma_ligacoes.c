// cronograma_ligacoes.c — o que um bloco leva (db_load_crono_links): os materiais e as baterias de
// questões, em texto e em estado, sem desenhar nada. Alimenta o progresso do dia e as seções do
// bloco aberto (cronograma_areas.c).

typedef enum : u8 {
    CRONO_BATTERY_NONE,    // a bateria não tem questão válida (não aparece)
    CRONO_BATTERY_NEW,     // não começada
    CRONO_BATTERY_RUNNING, // em andamento
    CRONO_BATTERY_FINISHED // terminada
} Crono_BatteryState;

static Crono_BatteryState crono_battery_state(const Db_BatterySummary *battery)
{
    u32 items = app_battery_items(battery); // as objetivas e as discursivas
    u32 answered = app_battery_answered(battery);
    if (items == 0) {
        return CRONO_BATTERY_NONE;
    }
    if (answered == 0) {
        return CRONO_BATTERY_NEW;
    }
    return answered >= items ? CRONO_BATTERY_FINISHED : CRONO_BATTERY_RUNNING;
}

// As baterias do bloco que aparecem (com questão válida) e, em `finished`, as terminadas.
static u32 crono_battery_count(const Db_CronoBlockLinks *links, u32 *finished)
{
    u32 count = 0;
    u32 done = 0;
    for (u32 i = 0; links != nullptr && i < links->battery_count; i++) {
        Crono_BatteryState state = crono_battery_state(&links->batteries[i]);
        count += state != CRONO_BATTERY_NONE ? 1u : 0u;
        done += state == CRONO_BATTERY_FINISHED ? 1u : 0u;
    }
    if (finished != nullptr) {
        *finished = done;
    }
    return count;
}

// As discursivas do bloco e, em `answered`, as que já têm resposta.
static u32 crono_disc_count(const Db_CronoBlockLinks *links, u32 *answered)
{
    u32 count = links != nullptr ? links->discursive_count : 0;
    u32 done = 0;
    for (u32 i = 0; i < count; i++) {
        done += links->discursives[i].state != DB_DISC_NONE ? 1u : 0u;
    }
    if (answered != nullptr) {
        *answered = done;
    }
    return count;
}

// "87% de acerto": certas sobre feitas (primeiras tentativas), com o piso do app_percent.
static Str8 crono_accuracy(Arena *arena, u32 done, u32 correct)
{
    return str8_fmt(arena, "%u%% de acerto", app_percent(correct, done));
}

// De onde vêm as questões da bateria: as provas reais ("Provas da FEPESE, 2018 a 2025") ou, sem
// elas, as outras origens ("Inéditas e adaptadas").
static Str8 crono_battery_origin(Arena *arena, const Db_BatterySummary *battery)
{
    if (battery->banca.len > 0 && battery->year_min > 0) {
        if (battery->year_min == battery->year_max) {
            return str8_fmt(arena, "Prova da %.*s, %d", (int) battery->banca.len,
                            (const char *) battery->banca.data, battery->year_min);
        }
        return str8_fmt(arena, "Provas da %.*s, %d a %d", (int) battery->banca.len,
                        (const char *) battery->banca.data, battery->year_min, battery->year_max);
    }
    // Na ordem de Db_QuestionsHome.origins: real, adaptada, gerada, usuario.
    static const char *const first_name[DB_QUESTION_ORIGINS] = {"Provas", "Adaptadas", "Inéditas",
                                                                "Suas"};
    static const char *const next_name[DB_QUESTION_ORIGINS] = {"provas", "adaptadas", "inéditas",
                                                               "suas"};
    Str8List parts = {0};
    for (u32 i = 0; i < DB_QUESTION_ORIGINS; i++) {
        if (battery->origin_counts[i] > 0) {
            str8_list_push(arena, &parts,
                           str8_cstr(parts.count == 0 ? first_name[i] : next_name[i]));
        }
    }
    return str8_list_join(arena, &parts, S8(" e "));
}

// ---- A preparação -------------------------------------------------------------------------------
// O plano vem primeiro (os dias, os blocos e os tópicos); o conteúdo de cada bloco o agente prepara
// perto do dia. O que o tipo do bloco espera e ainda não tem fica "aguardando preparação": os
// materiais e a bateria da teoria e da leitura, a bateria das questões, as notas da revisão, o
// simulado do simulado, as discursivas do bloco de escrita. Nada a marcar no plano: o bloco fica
// preparado quando o conteúdo chega.

enum : u8 {
    CRONO_PREP_MATERIALS = 1u << 0u,
    CRONO_PREP_QUESTIONS = 1u << 1u,
    CRONO_PREP_NOTES = 1u << 2u,
    CRONO_PREP_SIMULADO = 1u << 3u,
    CRONO_PREP_DISCURSIVES = 1u << 4u,
};
static constexpr u32 CRONO_PREP_KINDS = 5;

// O dia nos pedidos ao agente: "hoje", "amanhã" ou "sex, 27/11".
static Str8 crono_day_name(App *app, i64 day_number)
{
    i64 delta = day_number - app->today;
    if (delta == 0) {
        return S8("hoje");
    }
    if (delta == 1) {
        return S8("amanhã");
    }
    return app_date_format_near(app->frame_arena, app_date_from_days(day_number), delta);
}

// O que falta ao bloco pelo tipo dele (sem olhar a data nem a conclusão). A atividade adicional, o
// retomado noutro dia e o descartado não esperam nada.
static u8 crono_block_missing(App *app, Str8 date, const Db_CronoBlock *block)
{
    if (block->extra || block->moved_to.len > 0 || block->discard_reason.len > 0) {
        return 0;
    }
    const Db_CronoBlockLinks *links = app_crono_links(app, date, block->key);
    u8 missing = 0;
    switch (crono_kind(block)) {
    case CRONO_KIND_REVIEW:
        missing = links == nullptr || links->note_count == 0 ? CRONO_PREP_NOTES : 0;
        break;
    case CRONO_KIND_SIMULADO:
        missing = links == nullptr || !links->has_simulado ? CRONO_PREP_SIMULADO : 0;
        break;
    case CRONO_KIND_STUDY: {
        bool theory =
            str8_equal(block->type, S8("teoria")) || str8_equal(block->type, S8("leitura"));
        bool questions = str8_equal(block->type, S8("questoes"));
        bool writing = str8_equal(block->type, S8("discursiva"));
        if (theory && (links == nullptr || links->material_count == 0)) {
            missing |= CRONO_PREP_MATERIALS;
        }
        if ((theory || questions) && crono_battery_count(links, nullptr) == 0) {
            missing |= CRONO_PREP_QUESTIONS;
        }
        if (writing && crono_disc_count(links, nullptr) == 0) {
            missing |= CRONO_PREP_DISCURSIVES;
        }
        break;
    }
    }
    return missing;
}

// O que falta preparar num bloco, para o estado dele: "Faltam questões", "Faltam materiais"; mais
// de uma coisa, "Preparação incompleta" (o corpo diz o quê).
static Str8 crono_missing_label(u8 waiting)
{
    switch (waiting) {
    case CRONO_PREP_QUESTIONS:
        return S8("Faltam questões");
    case CRONO_PREP_MATERIALS:
        return S8("Faltam materiais");
    case CRONO_PREP_NOTES:
        return S8("Faltam as notas");
    case CRONO_PREP_SIMULADO:
        return S8("Falta o simulado");
    case CRONO_PREP_DISCURSIVES:
        return S8("Faltam discursivas");
    default:
        return S8("Preparação incompleta");
    }
}

// O que o agente ainda vai preparar no bloco: só de hoje em diante e sem concluir (o passado é
// registro).
static u8 crono_block_waiting(App *app, i64 day_number, Str8 date, const Db_CronoBlock *block)
{
    if (day_number < app->today || crono_block_done(block)) {
        return 0;
    }
    return crono_block_missing(app, date, block);
}

// O que falta preparar num dia: quantos blocos aguardam e, por tipo de conteúdo, em quantos.
typedef struct Crono_DayPrep {
    u32 blocks;                  // blocos que aguardam
    u32 kinds[CRONO_PREP_KINDS]; // por CRONO_PREP_* (materiais, questões, notas, simulado,
                                 // discursivas)
} Crono_DayPrep;

static Crono_DayPrep crono_day_prep(App *app, i64 day_number, const Db_CronoDay *day)
{
    Crono_DayPrep prep = {0};
    for (u32 i = 0; day != nullptr && i < day->block_count; i++) {
        u8 waiting = crono_block_waiting(app, day_number, day->date, &day->blocks[i]);
        prep.blocks += waiting != 0 ? 1u : 0u;
        for (u32 k = 0; k < CRONO_PREP_KINDS; k++) {
            prep.kinds[k] += (waiting & (1u << k)) != 0 ? 1u : 0u;
        }
    }
    return prep;
}

// O dia que o agente já preparou (a faixa o pinta de sálvia): tem plano com blocos e nenhum espera
// conteúdo (os passados também: o que tinham).
static bool crono_day_prepared(App *app, const Db_CronoDay *day)
{
    if (day == nullptr || !day->planned || day->block_count == 0) {
        return false;
    }
    for (u32 i = 0; i < day->block_count; i++) {
        if (crono_block_missing(app, day->date, &day->blocks[i]) != 0) {
            return false;
        }
    }
    return true;
}
