// app_date.c — datas do calendário gregoriano: dia da semana, validação do App_DateTime recebido,
// datas do banco ("AAAA-MM-DD"), dias desde 1970-01-01 (ida e volta), o dia de estudo (que vira
// na hora de "dia_vira_as", db.h) e as formas escritas em português ("quarta-feira, 18 de
// novembro de 2026", "31/01/2027", "sex, 20/11", "16 nov").

#define APP_DATE_MIN_YEAR 1
#define APP_DATE_MAX_YEAR 9999

static bool app_date_is_leap_year(i32 year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

static i32 app_date_days_in_month(i32 year, i32 month)
{
    static const i32 days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return month == 2 && app_date_is_leap_year(year) ? 29 : days[month - 1];
}

i32 app_date_weekday(i32 year, i32 month, i32 day)
{
    if (year < APP_DATE_MIN_YEAR || year > APP_DATE_MAX_YEAR || month < 1 || month > 12 ||
        day < 1 || day > app_date_days_in_month(year, month)) {
        return -1;
    }
    // Método de Sakamoto: janeiro e fevereiro contam como meses do ano anterior, para o dia
    // 29 de fevereiro cair no fim do ano; os deslocamentos são os dos primeiros dias dos meses.
    static const i32 month_offsets[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    i32 y = month < 3 ? year - 1 : year;
    return (y + y / 4 - y / 100 + y / 400 + month_offsets[month - 1] + day) % 7;
}

// A data existe, o dia da semana confere e a hora está em 00:00:00..23:59:59.
static bool app_date_is_valid(App_DateTime date)
{
    i32 weekday = app_date_weekday(date.year, date.month, date.day);
    bool time = date.hour >= 0 && date.hour <= 23 && date.minute >= 0 && date.minute <= 59 &&
                date.second >= 0 && date.second <= 59;
    return weekday >= 0 && weekday == date.weekday && time;
}

static const char *const APP_WEEKDAYS[7] = {
    "domingo",      "segunda-feira", "terça-feira", "quarta-feira",
    "quinta-feira", "sexta-feira",   "sábado",
};
static const char *const APP_WEEKDAYS_SHORT[7] = {"dom", "seg", "ter", "qua", "qui", "sex", "sáb"};
static const char *const APP_MONTHS[12] = {
    "janeiro", "fevereiro", "março",    "abril",   "maio",     "junho",
    "julho",   "agosto",    "setembro", "outubro", "novembro", "dezembro",
};
static const char *const APP_MONTHS_SHORT[12] = {"jan", "fev", "mar", "abr", "mai", "jun",
                                                 "jul", "ago", "set", "out", "nov", "dez"};

// "quarta-feira, 18 de novembro de 2026" (sem o ano: "quarta-feira, 18 de novembro"); o dia 1 é
// "1º", como se escreve no Brasil. Data inválida devolve a string vazia.
static Str8 app_date_format_long(Arena *arena, App_DateTime date, bool year)
{
    if (!app_date_is_valid(date)) {
        return (Str8) {0};
    }
    Str8 text = str8_fmt(arena, "%s, %d%s de %s", APP_WEEKDAYS[date.weekday], date.day,
                         date.day == 1 ? "º" : "", APP_MONTHS[date.month - 1]);
    return year ? str8_fmt(arena, "%.*s de %d", (int) text.len, (const char *) text.data, date.year)
                : text;
}

// O número do dia como a faixa do Cronograma o escreve: "19", "1º"; com o mês, "16 nov", "1º dez".
static Str8 app_date_format_day(Arena *arena, App_DateTime date, bool month)
{
    const char *first = date.day == 1 ? "º" : "";
    if (!month) {
        return str8_fmt(arena, "%d%s", date.day, first);
    }
    return str8_fmt(arena, "%d%s %s", date.day, first, APP_MONTHS_SHORT[date.month - 1]);
}

// Uma data perto de outra (até 6 dias de distância) com o dia da semana, "sex, 20/11"; mais longe,
// só "05/12".
static Str8 app_date_format_near(Arena *arena, App_DateTime date, i64 days_from_reference)
{
    if (days_from_reference > -7 && days_from_reference < 7) {
        return str8_fmt(arena, "%s, %02d/%02d", APP_WEEKDAYS_SHORT[date.weekday], date.day,
                        date.month);
    }
    return str8_fmt(arena, "%02d/%02d", date.day, date.month);
}

// "31/01/2027".
static Str8 app_date_format_short(Arena *arena, App_DateTime date)
{
    return str8_fmt(arena, "%02d/%02d/%04d", date.day, date.month, date.year);
}

// "AAAA-MM-DD" (datas do banco).
static Str8 app_date_format_iso(Arena *arena, App_DateTime date)
{
    return str8_fmt(arena, "%04d-%02d-%02d", date.year, date.month, date.day);
}

// "AAAA-MM-DD HH:MM:SS" (sessões de foco no banco).
static Str8 app_datetime_format_iso(Arena *arena, App_DateTime date)
{
    return str8_fmt(arena, "%04d-%02d-%02d %02d:%02d:%02d", date.year, date.month, date.day,
                    date.hour, date.minute, date.second);
}

// Lê uma data "AAAA-MM-DD" que existe (meia-noite). Texto em outro formato ou data que não
// existe: false.
static bool app_date_parse_iso(Str8 text, App_DateTime *out)
{
    if (text.len != 10 || text.data[4] != '-' || text.data[7] != '-') {
        return false;
    }
    i32 parts[3] = {0};
    const u64 begins[3] = {0, 5, 8};
    const u64 ends[3] = {4, 7, 10};
    for (u32 p = 0; p < 3; p++) {
        for (u64 i = begins[p]; i < ends[p]; i++) {
            u8 c = text.data[i];
            if (c < '0' || c > '9') {
                return false;
            }
            parts[p] = parts[p] * 10 + (i32) (c - '0');
        }
    }
    i32 weekday = app_date_weekday(parts[0], parts[1], parts[2]);
    if (weekday < 0) {
        return false;
    }
    *out =
        (App_DateTime) {.year = parts[0], .month = parts[1], .day = parts[2], .weekday = weekday};
    return true;
}

// Data e hora de "AAAA-MM-DD HH:MM[:SS]" (um instante do banco); false se não é um instante.
static bool app_datetime_parse_iso(Str8 at, App_DateTime *date)
{
    if (at.len < 16 || !app_date_parse_iso(str8_prefix(at, 10), date)) {
        return false;
    }
    const u8 *d = at.data;
    if (d[10] != ' ' || d[13] != ':' || d[11] < '0' || d[11] > '9' || d[12] < '0' || d[12] > '9' ||
        d[14] < '0' || d[14] > '9' || d[15] < '0' || d[15] > '9') {
        return false;
    }
    date->hour = (d[11] - '0') * 10 + (d[12] - '0');
    date->minute = (d[14] - '0') * 10 + (d[15] - '0');
    return true;
}

// Dias desde 1970-01-01 (negativo antes), para uma data que existe. Algoritmo de Howard
// Hinnant ("days_from_civil"): conta eras de 400 anos a partir de 1º de março.
static i64 app_date_days(App_DateTime date)
{
    i64 y = date.month <= 2 ? date.year - 1 : date.year;
    i64 era = (y >= 0 ? y : y - 399) / 400;
    i64 year_of_era = y - era * 400;
    i64 month = date.month > 2 ? date.month - 3 : date.month + 9;
    i64 day_of_year = (153 * month + 2) / 5 + date.day - 1;
    i64 day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + day_of_era - 719468;
}

// A data de `days` dias desde 1970-01-01 (o inverso de app_date_days), à meia-noite. Algoritmo de
// Howard Hinnant ("civil_from_days").
static App_DateTime app_date_from_days(i64 days)
{
    i64 z = days + 719468;
    i64 era = (z >= 0 ? z : z - 146096) / 146097;
    i64 day_of_era = z - era * 146097;
    i64 year_of_era =
        (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    i64 day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    i64 month_index = (5 * day_of_year + 2) / 153; // março = 0
    i64 day = day_of_year - (153 * month_index + 2) / 5 + 1;
    i64 month = month_index < 10 ? month_index + 3 : month_index - 9;
    i64 year = year_of_era + era * 400 + (month <= 2 ? 1 : 0);
    i64 weekday = ((days % 7) + 7 + 4) % 7; // 1970-01-01 foi uma quinta-feira
    return (App_DateTime) {
        .year = (i32) year, .month = (i32) month, .day = (i32) day, .weekday = (i32) weekday};
}

// Minutos de 00:00 até a virada do dia de estudo quando a preferência falta (db.h, "Dia de
// estudo").
#define APP_DAY_TURN_DEFAULT 0 // a meia-noite (migração 37; antes, as 04:00)

// Lê "HH:MM" de 00:00 a 11:59 (a faixa de "dia_vira_as") em minutos; false fora do formato.
static bool app_day_turn_parse(Str8 text, i32 *minutes)
{
    if (text.len != 5 || text.data[2] != ':') {
        return false;
    }
    for (u64 i = 0; i < 5; i++) {
        if (i != 2 && (text.data[i] < '0' || text.data[i] > '9')) {
            return false;
        }
    }
    i32 hour = (text.data[0] - '0') * 10 + (text.data[1] - '0');
    i32 minute = (text.data[3] - '0') * 10 + (text.data[4] - '0');
    if (hour > 11 || minute > 59) {
        return false;
    }
    *minutes = hour * 60 + minute;
    return true;
}

// O dia de estudo do instante `local` (dias desde 1970-01-01): antes da virada, `turn` minutos
// depois da meia-noite, ainda é o dia anterior.
static i64 app_date_study_day(App_DateTime local, i32 turn)
{
    bool before = local.hour * 60 + local.minute < turn;
    return app_date_days(local) - (before ? 1 : 0);
}

// O dia de estudo de um instante "AAAA-MM-DD HH:MM:SS" do banco (a virada `turn` vale: 02:00 ainda
// é o dia anterior); -1 se o texto não é um instante.
static i64 app_date_study_day_of(Str8 instant, i32 turn)
{
    App_DateTime local = {0};
    if (instant.len < 16 || instant.data[10] != ' ' || instant.data[13] != ':' ||
        !app_date_parse_iso(str8_prefix(instant, 10), &local)) {
        return -1;
    }
    const u8 *t = instant.data + 11;
    for (u32 i = 0; i < 5; i++) {
        if (i != 2 && (t[i] < '0' || t[i] > '9')) {
            return -1;
        }
    }
    local.hour = (t[0] - '0') * 10 + (t[1] - '0');
    local.minute = (t[3] - '0') * 10 + (t[4] - '0');
    return app_date_study_day(local, turn);
}

// O começo do dia de estudo `day` (a virada `turn`, em minutos), "AAAA-MM-DD HH:MM:00".
static Str8 app_date_study_day_start(Arena *arena, i64 day, i32 turn)
{
    App_DateTime start = app_date_from_days(day);
    start.hour = turn / 60;
    start.minute = turn % 60;
    start.second = 0;
    return app_datetime_format_iso(arena, start);
}

// Segundos de `local` até a próxima virada do dia de estudo (1 a 86400).
static i64 app_date_seconds_to_turn(App_DateTime local, i32 turn)
{
    i64 now = (i64) local.hour * 3600 + (i64) local.minute * 60 + local.second;
    i64 at = (i64) turn * 60;
    return now < at ? at - now : 86400 - now + at;
}

// ---- Instantes do relógio local

// Agora, "AAAA-MM-DD HH:MM:SS" (na arena do quadro); vazio sem relógio válido.
static Str8 app_now_iso(App *app)
{
    return app->local_valid ? app_datetime_format_iso(app->frame_arena, app->local) : (Str8) {0};
}

// Segundos desde 1970 de "AAAA-MM-DD HH:MM:SS" (hora local); -1 se não é um instante.
static i64 app_iso_seconds(Str8 at)
{
    App_DateTime date = {0};
    if (at.len != 19 || !app_date_parse_iso(str8_prefix(at, 10), &date) || at.data[10] != ' ' ||
        at.data[13] != ':' || at.data[16] != ':') {
        return -1;
    }
    i32 parts[3] = {0};
    for (u32 p = 0; p < 3; p++) {
        for (u64 i = 11 + p * 3u; i < 13 + p * 3u; i++) {
            u8 c = at.data[i];
            if (c < '0' || c > '9') {
                return -1;
            }
            parts[p] = parts[p] * 10 + (i32) (c - '0');
        }
    }
    return app_date_days(date) * 86400 + (i64) parts[0] * 3600 + (i64) parts[1] * 60 + parts[2];
}
