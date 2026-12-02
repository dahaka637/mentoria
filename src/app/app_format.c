// app_format.c — números como o app os escreve (docs/design-visual.md, "Dados e formatos"):
// porcentagem de progresso, pontos com vírgula, plurais, o cronômetro e decimais do painel F12.
// Tudo com aritmética inteira: o texto não depende do printf de ponto flutuante, que varia entre
// bibliotecas C (as capturas do Linux e do Windows precisam ser iguais).

// Porcentagem de `done` em `total`: 0 sem nada feito, 100 só com tudo feito; entre os dois,
// o piso, mas pelo menos 1 e no máximo 99.
static u32 app_percent(u32 done, u32 total)
{
    if (total == 0 || done == 0) {
        return 0;
    }
    if (done >= total) {
        return 100;
    }
    u64 floor_percent = (u64) done * 100u / total;
    return (u32) MIN(99u, MAX(1u, floor_percent));
}

// Fração exibida numa barra (0..1).
static f32 app_fraction(u32 done, u32 total)
{
    return total == 0 ? 0.0f : f32_clamp((f32) done / (f32) total, 0.0f, 1.0f);
}

// Centésimos como "3,00"; com `trim`, um valor inteiro sai sem a vírgula ("10").
static Str8 app_format_cents(Arena *arena, i64 cents, bool trim)
{
    const char *sign = cents < 0 ? "-" : "";
    u64 magnitude = cents < 0 ? (u64) 0 - (u64) cents : (u64) cents;
    if (trim && magnitude % 100u == 0) {
        return str8_fmt(arena, "%s%llu", sign, (unsigned long long) (magnitude / 100u));
    }
    return str8_fmt(arena, "%s%llu,%02llu", sign, (unsigned long long) (magnitude / 100u),
                    (unsigned long long) (magnitude % 100u));
}

// "1 tópico", "33 tópicos".
static Str8 app_format_count(Arena *arena, i64 count, const char *singular, const char *plural)
{
    return str8_fmt(arena, "%lld %s", (long long) count, count == 1 ? singular : plural);
}

// Um tempo em minutos numa convenção só: "50 min", "1 h", "1 h 30 min" (o previsto e o registrado
// do Cronograma e do histórico das Questões).
static Str8 app_format_minutes(Arena *arena, i64 minutes)
{
    if (minutes < 60) {
        return str8_fmt(arena, "%lld min", (long long) minutes);
    }
    i64 rest = minutes % 60;
    if (rest == 0) {
        return str8_fmt(arena, "%lld h", (long long) (minutes / 60));
    }
    return str8_fmt(arena, "%lld h %lld min", (long long) (minutes / 60), (long long) rest);
}

// "18 min 42 s" ("42 s" abaixo de um minuto, "1 h 05 min" de uma hora): o tempo gasto numa bateria
// (o cartão do Cronograma e o fim da bateria).
static Str8 app_format_spent(Arena *arena, i64 seconds)
{
    seconds = MAX(seconds, 0);
    if (seconds < 60) {
        return str8_fmt(arena, "%lld s", (long long) seconds);
    }
    if (seconds < 3600) {
        return str8_fmt(arena, "%lld min %lld s", (long long) (seconds / 60),
                        (long long) (seconds % 60));
    }
    return str8_fmt(arena, "%lld h %02lld min", (long long) (seconds / 3600),
                    (long long) (seconds % 3600 / 60));
}

// Número com vírgula decimal ("0,84") e `decimals` casas (sem os zeros do fim, se `trim`).
static Str8 app_format_decimal(Arena *arena, f64 value, u32 decimals, bool trim)
{
    ASSERT(decimals <= 6);
    if (!isfinite(value) || fabs(value) >= 1e12) {
        return S8("—");
    }
    u64 unit = 1;
    for (u32 i = 0; i < decimals; i++) {
        unit *= 10;
    }
    u64 scaled = (u64) round(fabs(value) * (f64) unit);
    u64 fraction = scaled % unit;
    u32 digits = decimals;
    while (trim && digits > 0 && fraction % 10 == 0) {
        fraction /= 10;
        digits--;
    }
    const char *sign = value < 0.0 && scaled > 0 ? "-" : "";
    if (digits == 0) {
        return str8_fmt(arena, "%s%llu", sign, (unsigned long long) (scaled / unit));
    }
    return str8_fmt(arena, "%s%llu,%0*llu", sign, (unsigned long long) (scaled / unit),
                    (int) digits, (unsigned long long) fraction);
}

// `text` (UTF-8) como texto JSON, com as aspas: as aspas, a barra invertida e os caracteres de
// controle escapados (os parâmetros de um pedido, que o banco ainda confere como JSON).
static Str8 app_json_string(Arena *arena, Str8 text)
{
    u8 *out = PUSH_ARRAY(arena, u8, text.len * 6u + 3u);
    u64 n = 0;
    out[n++] = '"';
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = c;
        } else if (c == '\n') {
            out[n++] = '\\';
            out[n++] = 'n';
        } else if (c < 0x20u || c == 0x7Fu) {
            static const char hex[] = "0123456789abcdef";
            out[n++] = '\\';
            out[n++] = 'u';
            out[n++] = '0';
            out[n++] = '0';
            out[n++] = (u8) hex[(u32) c >> 4u];
            out[n++] = (u8) hex[(u32) c & 15u];
        } else {
            out[n++] = c;
        }
    }
    out[n++] = '"';
    return str8(out, n);
}
