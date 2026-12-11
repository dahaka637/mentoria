// volume.c — o teste de volume massivo do MentorIA (./build.sh volume; docs/arquitetura.md, "Volume
// massivo"): gera bancos de anos de uso e mede como o programa inteiro reage a eles. Ferramenta de
// desenvolvimento, fora da distribuição e dos testes: compilada em release, sem sanitizers, em
// unidade única com todos os módulos (como o headless). Nunca falha por tempo: só quando a geração
// ou uma operação dá erro.
//
// Uso:
//   volume gerar ESCALA BANCO MEDIDAS      gera o banco da escala (tests/volume_gerar.h), ou
//                                          reaproveita o que tem o mesmo carimbo (BANCO.carimbo)
//   volume medir ESCALA BANCO MEDIDAS [--etapa cargas|quadros] [--capturas PASTA]
//                                          (A, cargas) a carga de cada tela pelas funções da
//                                          biblioteca que as telas chamam e (B, quadros) o quadro
//                                          do app em 1920×1040, sobre BANCO (uma cópia: o app grava
//                                          nele); sem --etapa, as duas. Cada etapa num processo
//                                          mede a memória dela (o pico de um processo não volta).
//                                          --capturas grava o último quadro de cada cena em PNG
//   volume arquivos BANCO PASTA            os arquivos da importação (D) no formato de cada um,
//                                          sobre os itens do cargo ativo de BANCO
//   volume processo ESCALA CHAVE MEDIDAS [--vezes N] [--saida ARQUIVO] -- COMANDO...
//                                          roda o comando N vezes (padrão 1) e grava a mediana do
//                                          tempo de parede, da CPU (usuário + sistema) e do pico de
//                                          memória (wait4); um código de saída diferente de 0 é
//                                          falha. --saida guarda o stdout da última vez
//   volume relatorio MEDIDAS RESULTADO     a tabela de todas as medidas no stdout e o JSON
//   volume conferir MEDIDAS LIMITES        cada limite (escala, chave, teto e unidade, por
//                                          tabulação; # comenta) contra a última medida dele: uma
//                                          que falta, de outra unidade ou acima do teto falha (a
//                                          qualificação de lançamento; tests/limites.tsv)
//
// MEDIDAS é um arquivo de texto acrescentado por cada etapa, uma medida por linha: escala, chave,
// valor e unidade separados por tabulação. A mesma chave medida de novo vale a última.

#include "base/base.c"
#include "markdown/markdown.c"
#include "db/db.c"
#include "png/png.c"
#include "raster/raster.c"
#include "font/font.c"
#include "math/math.c"
#include "svg/svg.c"
#include "render/render.c"
#include "jpeg/jpeg.c"
#include "import/import.c"
#include "ui/ui.c"
#include "app/app.c"

#include "volume_gerar.h"

#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <threads.h>
#include <time.h>
#include <unistd.h>

extern char **environ;
// wait4 é BSD: a glibc só a declara fora do _XOPEN_SOURCE=700 do build (com _DEFAULT_SOURCE).
extern pid_t wait4(pid_t pid, int *status, int options, struct rusage *usage);

// Repetições de cada carga (A): a primeira (fria: o banco acabou de abrir) à parte, a mediana das
// outras.
#define VOL_REPS 6u
// Quadros de cada medida de quadro (B): a mediana deles, a menor de três rodadas.
#define VOL_FRAMES 60u
#define VOL_WIDTH  1920
#define VOL_HEIGHT 1040

static f64 vol_now_ms(void) { return vol_seconds() * 1e3; }

static int vol_compare_f64(const void *a, const void *b)
{
    f64 x = *(const f64 *) a;
    f64 y = *(const f64 *) b;
    return x < y ? -1 : (x > y ? 1 : 0);
}

static f64 vol_median(f64 *values, u32 count)
{
    if (count == 0) {
        return 0.0;
    }
    qsort(values, count, sizeof(f64), vol_compare_f64);
    return count % 2 == 1 ? values[count / 2] : (values[count / 2 - 1] + values[count / 2]) * 0.5;
}

static f64 vol_max(const f64 *values, u32 count)
{
    f64 out = 0.0;
    for (u32 i = 0; i < count; i++) {
        out = MAX(out, values[i]);
    }
    return out;
}

[[noreturn]] static void vol_die(Str8 message)
{
    fprintf(stderr, "volume: %.*s\n", (int) message.len, (const char *) message.data);
    exit(1);
}

// ---- As medidas ---------------------------------------------------------------------------------

typedef struct Vol_Out {
    FILE *file;
    const char *scale;
} Vol_Out;

static Vol_Out vol_out_open(const char *scale, const char *path)
{
    FILE *file = fopen(path, "a");
    if (file == nullptr) {
        fprintf(stderr, "volume: não abri %s: %s\n", path, strerror(errno));
        exit(1);
    }
    return (Vol_Out) {.file = file, .scale = scale};
}

static void vol_put(Vol_Out *out, const char *key, f64 value, const char *unit)
{
    fprintf(out->file, "%s\t%s\t%.6f\t%s\n", out->scale, key, value, unit);
    fflush(out->file);
}

BASE_PRINTF_FORMAT(5, 6)
static void vol_putf(Vol_Out *out, Arena *arena, const char *unit, f64 value, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Str8 key = str8_fmtv(arena, fmt, args);
    va_end(args);
    vol_put(out, str8_to_cstr(arena, key), value, unit);
}

// VmRSS e VmHWM do processo, em MB.
static void vol_memory(f64 *rss, f64 *peak)
{
    *rss = 0.0;
    *peak = 0.0;
    FILE *file = fopen("/proc/self/status", "r");
    if (file == nullptr) {
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), file) != nullptr) {
        if (strncmp(line, "VmRSS:", 6) == 0) {
            *rss = (f64) strtol(line + 6, nullptr, 10) / 1024.0;
        } else if (strncmp(line, "VmHWM:", 6) == 0) {
            *peak = (f64) strtol(line + 6, nullptr, 10) / 1024.0;
        }
    }
    fclose(file);
}

static f64 vol_file_mb(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 ? (f64) st.st_size / (1024.0 * 1024.0) : 0.0;
}

// ---- Uma consulta de apoio (as chaves que as medidas usam) --------------------------------------

static Str8 vol_text(Db *db, Arena *arena, const char *sql)
{
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        vol_die(str8_fmt(arena, "%s (%s)", sqlite3_errmsg(db->conn), sql));
    }
    Str8 out = {0};
    if (sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
        out = str8_copy(arena, str8_cstr((const char *) sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);
    return out;
}

static i64 vol_int(Db *db, Arena *arena, const char *sql)
{
    Str8 text = vol_text(db, arena, sql);
    return text.len > 0 ? strtoll(str8_to_cstr(arena, text), nullptr, 10) : 0;
}

// VOLUME_SQL_LENTO=<ms>: cada comando SQL que leva mais que isso sai em stderr, com o tempo e o
// texto (com os parâmetros), pelo perfil do próprio SQLite (SQLITE_TRACE_PROFILE): é como se acha
// a consulta que pesa numa carga, sem adivinhar.
static int vol_sql_profile(unsigned kind, void *user, void *statement, void *elapsed_ns)
{
    f64 limit_ms = *(const f64 *) user;
    f64 ms = (f64) * (const sqlite3_int64 *) elapsed_ns / 1e6;
    if (kind == SQLITE_TRACE_PROFILE && ms >= limit_ms) {
        char *sql = sqlite3_expanded_sql(statement);
        fprintf(stderr, "  SQL %8.1f ms  %.300s\n", ms, sql != nullptr ? sql : "?");
        sqlite3_free(sql);
    }
    return 0;
}

static Db *vol_open(Arena *arena, const char *path, Db_Role role)
{
    Str8 error = {0};
    Db_OpenOptions options = {.role = role};
    Db *db = db_open_with(arena, str8_cstr(path), &options, nullptr, &error);
    if (db == nullptr) {
        vol_die(
            str8_fmt(arena, "banco %s: %.*s", path, (int) error.len, (const char *) error.data));
    }
    static f64 slow_ms = 0; // o limite vive enquanto a conexão (o perfil guarda o ponteiro)
    const char *slow = getenv("VOLUME_SQL_LENTO");
    slow_ms = slow != nullptr ? strtod(slow, nullptr) : 0.0;
    if (slow_ms > 0) {
        (void) sqlite3_trace_v2(db->conn, SQLITE_TRACE_PROFILE, vol_sql_profile, &slow_ms);
    }
    return db;
}

// ---- gerar --------------------------------------------------------------------------------------

typedef struct Vol_Gen {
    Vol_Out *out;
    Arena *arena;
    Str8List lines; // as medidas, também para o carimbo
} Vol_Gen;

static void vol_gen_phase(void *user, Str8 phase, f64 seconds)
{
    Vol_Gen *gen = user;
    fprintf(stderr, "  %-14.*s %8.2f s\n", (int) phase.len, (const char *) phase.data, seconds);
    str8_list_push(gen->arena, &gen->lines,
                   str8_fmt(gen->arena, "geracao.fase.%.*s\t%.6f\ts", (int) phase.len,
                            (const char *) phase.data, seconds));
}

// As linhas do carimbo viram medidas (a geração reaproveitada conta a de quando foi feita).
static void vol_gen_emit(Vol_Out *out, Arena *arena, Str8 lines)
{
    u64 start = 0;
    bool first = true;
    while (start < lines.len) {
        u64 end = str8_find(lines, S8("\n"), start);
        if (end > lines.len) {
            end = lines.len;
        }
        Str8 line = str8_substr(lines, start, end);
        start = end + 1;
        if (first) { // a primeira é o carimbo
            first = false;
            continue;
        }
        u64 tab = str8_find(line, S8("\t"), 0);
        u64 tab2 = str8_find(line, S8("\t"), tab + 1);
        if (tab >= line.len || tab2 >= line.len) {
            continue;
        }
        Str8 key = str8_substr(line, 0, tab);
        Str8 value = str8_substr(line, tab + 1, tab2);
        Str8 unit = str8_skip(line, tab2 + 1);
        vol_put(out, str8_to_cstr(arena, key), strtod(str8_to_cstr(arena, value), nullptr),
                str8_to_cstr(arena, unit));
    }
}

// As contagens que descrevem o banco (também as do banco pequeno, que não sai do gerador).
static void vol_counts(Vol_Out *out, Db *db, Arena *arena)
{
    static const char *const tables[][2] = {
        {"questao", "questoes"},
        {"tentativa", "tentativas"},
        {"bateria_todos", "baterias"},
        {"simulado_todos", "simulados"},
        {"simulado_sessao", "sessoes"},
        {"nota", "notas"},
        {"nota_versao", "versoes_de_nota"},
        {"material", "materiais"},
        {"crono_dia_todos", "dias_de_plano"},
        {"crono_bloco_todos", "blocos"},
        {"observacao_todos", "observacoes"},
        {"item", "itens_do_edital"},
        {"mudanca", "linhas_do_diario"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(tables); i++) {
        i64 n =
            vol_int(db, arena,
                    str8_to_cstr(arena, str8_fmt(arena, "SELECT count(*) FROM %s", tables[i][0])));
        vol_putf(out, arena, "n", (f64) n, "banco.%s", tables[i][1]);
    }
}

static int vol_cmd_gerar(Arena *arena, const char *scale_name, const char *path,
                         const char *results)
{
    const Vol_Scale *scale = vol_scale(scale_name);
    if (scale == nullptr) {
        fprintf(stderr, "volume: escala desconhecida: %s (minima, grande, massiva ou fogo)\n",
                scale_name);
        return 2;
    }
    Vol_Out out = vol_out_open(scale_name, results);
    Str8 stamp_path = str8_fmt(arena, "%s.carimbo", path);
    Str8 stamp = str8_fmt(arena, "volume: gerador %d, esquema %lld, escala %s, hoje %s",
                          VOL_GERADOR_VERSAO, (long long) DB_SCHEMA_VERSION, scale_name, VOL_HOJE);
    Str8 old = {0};
    Str8 error = {0};
    FileInfo info = {0};
    if (file_info(arena, str8_cstr(path), &info, &error) && info.kind == FILE_KIND_REGULAR &&
        file_read_all(arena, stamp_path, MB(1), &old, &error) && str8_starts_with(old, stamp) &&
        old.len > stamp.len && old.data[stamp.len] == '\n') {
        fprintf(stderr, "volume: %s reaproveitado (%.*s)\n", path, (int) stamp.len,
                (const char *) stamp.data);
        vol_gen_emit(&out, arena, old);
        fclose(out.file);
        return 0;
    }
    // Um banco novo: o velho (de outro carimbo, ou pela metade) sai antes, com o carimbo.
    const char *suffixes[] = {"", "-wal", "-shm", "-journal", ".carimbo"};
    for (u32 i = 0; i < ARRAY_COUNT(suffixes); i++) {
        (void) file_delete(arena, str8_fmt(arena, "%s%s", path, suffixes[i]), &error);
    }
    fprintf(stderr, "volume: gerando a escala %s em %s\n", scale_name, path);
    f64 started = vol_seconds();
    Db *db = vol_open(arena, path, DB_ROLE_APP);
    Vol_Gen gen = {.out = &out, .arena = arena};
    if (!vol_generate(db, arena, scale, vol_gen_phase, &gen, &error)) {
        db_close(db);
        vol_die(error);
    }
    db_close(db);
    f64 total = vol_seconds() - started;
    fprintf(stderr, "  %-14s %8.2f s, %.1f MB\n", "total", total, vol_file_mb(path));
    str8_list_push(arena, &gen.lines, str8_fmt(arena, "geracao.total\t%.6f\ts", total));
    str8_list_push(arena, &gen.lines,
                   str8_fmt(arena, "geracao.tamanho\t%.6f\tMB", vol_file_mb(path)));
    // As contagens, pela mesma conexão de leitura de quem mede.
    db = vol_open(arena, path, DB_ROLE_TOOL);
    Vol_Out counts = {.file = tmpfile(), .scale = scale_name};
    if (counts.file == nullptr) {
        vol_die(S8("tmpfile falhou"));
    }
    vol_counts(&counts, db, arena);
    db_close(db);
    if (fseek(counts.file, 0, SEEK_SET) != 0) {
        vol_die(S8("fseek falhou"));
    }
    char line[512];
    while (fgets(line, sizeof(line), counts.file) != nullptr) {
        // "escala\tchave\tvalor\tunidade": o carimbo guarda sem a escala.
        char *tab = strchr(line, '\t');
        if (tab != nullptr) {
            Str8 rest = str8_cstr(tab + 1);
            str8_list_push(arena, &gen.lines, str8_copy(arena, str8_chop(rest, 1)));
        }
    }
    fclose(counts.file);
    Str8 body = str8_fmt(arena, "%.*s\n", (int) stamp.len, (const char *) stamp.data);
    Str8 rest = str8_list_join(arena, &gen.lines, S8("\n"));
    Str8 all = str8_fmt(arena, "%.*s%.*s\n", (int) body.len, (const char *) body.data,
                        (int) rest.len, (const char *) rest.data);
    if (!file_write_atomic(arena, stamp_path, all, &error)) {
        vol_die(error);
    }
    vol_gen_emit(&out, arena, all);
    fclose(out.file);
    return 0;
}

// ---- medir (A): as cargas das telas -------------------------------------------------------------

// As chaves das medidas, achadas no banco: o que a tela mais pesada de cada aba mostraria.
typedef struct Vol_Keys {
    Db *db;
    Str8 today;      // o dia de estudo de "agora"
    Str8 monday;     // a segunda-feira da semana dele
    Str8 materia;    // a matéria com mais materiais
    Str8 note;       // a maior nota viva do cargo
    Str8 battery;    // a bateria com mais tentativas
    Str8 topic;      // o tópico com mais questões
    i64 session;     // a última sessão de simulado entregue
    Str8 disc;       // uma discursiva longa com respostas corrigidas (0 linhas: vazio)
    i64 disc_answer; // a resposta corrigida dela com mais apontamentos
    Str8 *materias;  // as matérias do cargo (a busca de Materiais lê todas)
    u32 materia_count;
} Vol_Keys;

typedef bool Vol_LoadFn(const Vol_Keys *k, Arena *arena, Str8 *error);

static bool vol_a_cargo(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Cargo cargo = {0};
    return db_load_cargo(k->db, arena, &cargo, error);
}

static bool vol_a_week(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Crono crono = {0};
    Db_CronoLinks links = {0};
    i64 seconds[7] = {0};
    return db_load_crono(k->db, arena, k->monday, 7, &crono, error) &&
           db_load_crono_links(k->db, arena, k->monday, 7, &links, error) &&
           db_study_seconds_on(k->db, arena, k->monday, 7, seconds, error);
}

// As partes da semana: o plano, as ligações dos blocos e o tempo de estudo de cada dia.
static bool vol_a_week_plan(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Crono crono = {0};
    return db_load_crono(k->db, arena, k->monday, 7, &crono, error);
}

static bool vol_a_week_links(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_CronoLinks links = {0};
    return db_load_crono_links(k->db, arena, k->monday, 7, &links, error);
}

static bool vol_a_week_time(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    i64 seconds[7] = {0};
    return db_study_seconds_on(k->db, arena, k->monday, 7, seconds, error);
}

static bool vol_a_day(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Crono crono = {0};
    Db_CronoLinks links = {0};
    i64 seconds = 0;
    return db_load_crono(k->db, arena, k->today, 1, &crono, error) &&
           db_load_crono_links(k->db, arena, k->today, 1, &links, error) &&
           db_study_seconds_on(k->db, arena, k->today, 1, &seconds, error);
}

static bool vol_a_study(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_ItemStudyList study = {0};
    return db_load_item_study(k->db, arena, &study, error);
}

static bool vol_a_material_overview(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_MaterialOverview overview = {0};
    return db_load_material_overview(k->db, arena, &overview, error);
}

static bool vol_a_material_materia(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_MaterialMateria materia = {0};
    return db_load_material_materia(k->db, arena, k->materia, &materia, error);
}

// A busca lê todas as matérias numa leitura só (mat_search_load_all).
// A cópia da busca de Materiais como o app a lê (só os campos do índice; as linhas completas dos
// resultados vêm depois, só as que a lista mostra).
static bool vol_a_material_search(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_MaterialSearch *rows = nullptr;
    u32 count = 0;
    return db_load_material_search(k->db, arena, &rows, &count, error);
}

static bool vol_a_notes(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_NoteList list = {0};
    return db_load_notes(k->db, arena, &list, error);
}

static bool vol_a_note(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Note note = {0};
    return db_load_note(k->db, arena, k->note, &note, error);
}

static bool vol_a_questions_home(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_QuestionsHome home = {0};
    return db_load_questions_home(k->db, arena, k->today, &home, error);
}

static bool vol_a_battery(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Battery battery = {0};
    Db_BatteryResult result = {0};
    return db_load_battery(k->db, arena, k->battery, &battery, error) &&
           db_load_battery_result(k->db, arena, k->battery, &result, error);
}

static bool vol_a_topic(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_QuestionList list = {0};
    return db_load_questions_of_item(k->db, arena, k->topic, &list, error);
}

static bool vol_a_simulados(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_SimuladoList list = {0};
    Db_SimuladoGoal goal = {0};
    return db_load_simulados(k->db, arena, &list, error) &&
           db_load_simulado_goal(k->db, arena, &goal, error);
}

// Como simulados_open_result: o resultado, a revisão e a nota do simulado (sim_note_of, pelo nome).
static bool vol_a_simulado_result(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    if (k->session == 0) {
        return true;
    }
    Db_SimuladoResult result = {0};
    Db_SimuladoSession review = {0};
    Str8 note = {0};
    return db_load_simulado_result(k->db, arena, k->session, &result, error) &&
           db_load_simulado_review(k->db, arena, k->session, &review, error) &&
           db_find_simulado_note(k->db, arena, result.run.simulado, result.run.title, &note, error);
}

static bool vol_a_evolution(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Evolution evolution = {0};
    return db_load_evolution(k->db, arena, k->today, 0, &evolution, error);
}

static bool vol_a_settings(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_CargoSummary *cargos = nullptr;
    u32 cargo_count = 0;
    Db_Request *requests = nullptr;
    u32 request_count = 0;
    return db_list_cargos(k->db, arena, &cargos, &cargo_count, error) &&
           db_load_requests(k->db, arena, &requests, &request_count, error);
}

// O acervo das discursivas (todas, as curtas primeiro), como o da aba Questões.
static bool vol_a_discursives(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_DiscursiveList list = {0};
    return db_load_discursives(k->db, arena, (Str8) {0}, false, &list, error);
}

// A página de uma discursiva: ela com a grade e as respostas, e a resposta corrigida aberta.
static bool vol_a_discursive(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    if (k->disc.len == 0) {
        return true;
    }
    Db_Discursive disc = {0};
    Db_DiscursiveAnswer answer = {0};
    bool found = false;
    return db_load_discursive(k->db, arena, k->disc, &disc, &found, error) &&
           db_load_discursive_answer(k->db, arena, k->disc_answer, &answer, &found, error);
}

// A conversa com o agente como o balão a carrega (os 40 pedidos mais novos e os eventos deles).
static bool vol_a_assistant(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_AssistantView view = {0};
    return db_assistant_load(k->db, arena, 40, &view, error);
}

static bool vol_a_notifications(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_Notification *list = nullptr;
    u32 count = 0;
    return db_load_notifications(k->db, arena, &list, &count, error);
}

// A sondagem de cada quadro sem mudança (um PRAGMA).
static bool vol_a_poll_still(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    (void) arena;
    (void) error;
    (void) db_changed_elsewhere(k->db);
    return true;
}

// A sondagem depois de uma gravação de fora: os domínios das últimas linhas do diário.
static bool vol_a_poll_changed(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    i64 last = 0;
    u32 domains = 0;
    i64 seen = 0;
    return db_last_change_id(k->db, arena, &last, error) &&
           db_changed_domains(k->db, arena, MAX(last - 3, 0), &domains, &seen, error);
}

// O pior caso: os domínios do diário inteiro (um id 0, de um banco restaurado).
static bool vol_a_poll_all(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    u32 domains = 0;
    i64 seen = 0;
    return db_changed_domains(k->db, arena, 0, &domains, &seen, error);
}

static bool vol_a_changes(const Vol_Keys *k, Arena *arena, Str8 *error)
{
    Db_ChangeList list = {0};
    i64 last = 0;
    return db_last_change_id(k->db, arena, &last, error) &&
           db_load_changes(k->db, arena, last / 2, DB_CHANGES_MAX, &list, error);
}

static void vol_time_load(Vol_Out *out, Arena *arena, const Vol_Keys *k, const char *name,
                          Vol_LoadFn *fn)
{
    f64 times[VOL_REPS];
    u64 memory = 0;
    Arena *work = arena_create(0);
    for (u32 i = 0; i < VOL_REPS; i++) {
        arena_clear(work);
        Str8 error = {0};
        f64 t0 = vol_now_ms();
        bool ok = fn(k, work, &error);
        times[i] = vol_now_ms() - t0;
        if (!ok) {
            vol_die(str8_fmt(arena, "a carga %s falhou: %.*s", name, (int) error.len,
                             (const char *) error.data));
        }
        memory = MAX(memory, arena_pos(work));
    }
    arena_destroy(work);
    f64 cold = times[0];
    f64 warm = vol_median(times + 1, VOL_REPS - 1);
    fprintf(stderr, "  A %-28s %9.2f ms (fria %9.2f ms) %8.2f MB\n", name, warm, cold,
            (f64) memory / (1024.0 * 1024.0));
    vol_putf(out, arena, "ms", cold, "A.%s.fria", name);
    vol_putf(out, arena, "ms", warm, "A.%s", name);
    vol_putf(out, arena, "MB", (f64) memory / (1024.0 * 1024.0), "A.%s.memoria", name);
}

// A segunda-feira da semana de `date` ("AAAA-MM-DD").
static Str8 vol_monday(Arena *arena, Str8 date)
{
    App_DateTime day = {0};
    if (!app_date_parse_iso(date, &day)) {
        vol_die(S8("data inválida"));
    }
    i32 weekday = app_date_weekday(day.year, day.month, day.day); // 0 = domingo
    return app_date_format_iso(arena,
                               app_date_from_days(app_date_days(day) - (i64) ((weekday + 6) % 7)));
}

static Vol_Keys vol_keys(Db *db, Arena *arena)
{
    Vol_Keys k = {.db = db, .today = S8(VOL_HOJE)};
    k.monday = vol_monday(arena, k.today);
    k.materia = vol_text(db, arena,
                         "SELECT a.materia FROM material AS m JOIN item_arvore AS a "
                         "ON a.item = m.item WHERE m.excluido_em IS NULL "
                         "AND a.cargo = (SELECT cargo FROM v_escopo) "
                         "GROUP BY a.materia ORDER BY count(*) DESC, a.materia LIMIT 1");
    k.note = vol_text(db, arena,
                      "SELECT n.chave FROM nota AS n JOIN nota_item AS i ON i.nota = n.chave "
                      "AND i.principal JOIN item_arvore AS a ON a.item = i.item "
                      "WHERE n.excluido_em IS NULL AND a.cargo = (SELECT cargo FROM v_escopo) "
                      "ORDER BY length(n.markdown) DESC, n.chave LIMIT 1");
    k.battery = vol_text(db, arena,
                         "SELECT t.bateria FROM tentativa AS t JOIN bateria AS b "
                         "ON b.chave = t.bateria WHERE t.bateria IS NOT NULL "
                         "GROUP BY t.bateria ORDER BY count(*) DESC, t.bateria LIMIT 1");
    k.topic = vol_text(db, arena,
                       "SELECT i.item FROM questao_item AS i JOIN item_arvore AS a "
                       "ON a.item = i.item WHERE i.principal AND a.cargo = "
                       "(SELECT cargo FROM v_escopo) GROUP BY i.item "
                       "ORDER BY count(*) DESC, i.item LIMIT 1");
    k.session =
        vol_int(db, arena,
                "SELECT max(sessao) FROM v_simulado_sessao WHERE simulado = (SELECT simulado FROM "
                "simulado_sessao GROUP BY simulado ORDER BY count(*) DESC, simulado LIMIT 1)");
    k.disc = vol_text(db, arena,
                      "SELECT d.chave FROM discursiva AS d JOIN discursiva_item AS i "
                      "ON i.discursiva = d.chave AND i.principal JOIN item_arvore AS a "
                      "ON a.item = i.item WHERE d.tipo = 'redacao' AND a.cargo = "
                      "(SELECT cargo FROM v_escopo) ORDER BY d.chave LIMIT 1");
    k.disc_answer = vol_int(db, arena,
                            "SELECT coalesce(max(r.id), 0) FROM discursiva_resposta AS r JOIN "
                            "discursiva_correcao AS c ON c.resposta = r.id WHERE r.discursiva = "
                            "(SELECT d.chave FROM discursiva AS d JOIN discursiva_item AS i "
                            "ON i.discursiva = d.chave AND i.principal JOIN item_arvore AS a "
                            "ON a.item = i.item WHERE d.tipo = 'redacao' AND a.cargo = "
                            "(SELECT cargo FROM v_escopo) ORDER BY d.chave LIMIT 1)");
    Db_Cargo cargo = {0};
    Str8 error = {0};
    if (!db_load_cargo(db, arena, &cargo, &error)) {
        vol_die(error);
    }
    k.materia_count = cargo.materia_count;
    k.materias = PUSH_ARRAY(arena, Str8, MAX(cargo.materia_count, 1u));
    for (u32 i = 0; i < cargo.materia_count; i++) {
        k.materias[i] = cargo.materias[i].key;
    }
    return k;
}

static void vol_measure_loads(Vol_Out *out, Arena *arena, const Vol_Keys *k)
{
    static const struct {
        const char *name;
        Vol_LoadFn *fn;
    } loads[] = {
        {"edital.cargo", vol_a_cargo},
        {"cronograma.semana", vol_a_week},
        {"cronograma.semana.plano", vol_a_week_plan},
        {"cronograma.semana.ligacoes", vol_a_week_links},
        {"cronograma.semana.tempo_de_estudo", vol_a_week_time},
        {"cronograma.dia", vol_a_day},
        {"edital.indicadores", vol_a_study},
        {"materiais.visao_geral", vol_a_material_overview},
        {"materiais.maior_materia", vol_a_material_materia},
        {"materiais.busca", vol_a_material_search},
        {"notas.lista", vol_a_notes},
        {"notas.maior_nota", vol_a_note},
        {"questoes.aba", vol_a_questions_home},
        {"questoes.bateria", vol_a_battery},
        {"questoes.topico", vol_a_topic},
        {"simulados.lista", vol_a_simulados},
        {"simulados.resultado", vol_a_simulado_result},
        {"evolucao", vol_a_evolution},
        {"configuracoes", vol_a_settings},
        {"discursivas.acervo", vol_a_discursives},
        {"discursivas.pagina", vol_a_discursive},
        {"assistente.conversa", vol_a_assistant},
        {"notificacoes", vol_a_notifications},
        {"diario.sondagem_parado", vol_a_poll_still},
        {"diario.sondagem_mudou", vol_a_poll_changed},
        {"diario.sondagem_tudo", vol_a_poll_all},
        {"diario.pagina_do_meio", vol_a_changes},
    };
    for (u32 i = 0; i < ARRAY_COUNT(loads); i++) {
        vol_time_load(out, arena, k, loads[i].name, loads[i].fn);
    }
}

// ---- medir (B): o quadro do app ----------------------------------------------------------------

// O executor do desenho em faixas, com threads C11 que ficam (como o da plataforma SDL): uma por
// núcleo, até 8 contando a do quadro.
typedef struct Vol_Pool {
    mtx_t lock;
    cnd_t wake, idle;
    thrd_t threads[8];
    u32 thread_count;
    R_TaskFn *task;
    void *data;
    u32 count;
    atomic_uint next;
    u32 pending, inside;
    u64 job;
    bool quit;
} Vol_Pool;

static u32 vol_pool_drain(Vol_Pool *pool, R_TaskFn *task, void *data, u32 count)
{
    u32 done = 0;
    for (;;) {
        u32 i = atomic_fetch_add(&pool->next, 1u);
        if (i >= count) {
            return done;
        }
        task(data, i);
        done++;
    }
}

static int vol_pool_worker(void *arg)
{
    Vol_Pool *pool = arg;
    u64 seen = 0;
    mtx_lock(&pool->lock);
    for (;;) {
        while (!pool->quit && (pool->job == seen || pool->pending == 0)) {
            seen = pool->job;
            cnd_wait(&pool->wake, &pool->lock);
        }
        if (pool->quit) {
            break;
        }
        seen = pool->job;
        R_TaskFn *task = pool->task;
        void *data = pool->data;
        u32 count = pool->count;
        pool->inside++;
        mtx_unlock(&pool->lock);
        u32 done = vol_pool_drain(pool, task, data, count);
        mtx_lock(&pool->lock);
        pool->pending -= done;
        pool->inside--;
        if (pool->pending == 0 && pool->inside == 0) {
            cnd_broadcast(&pool->idle);
        }
    }
    mtx_unlock(&pool->lock);
    scratch_release_thread();
    return 0;
}

static void vol_pool_run(void *user, R_TaskFn *task, void *data, u32 count)
{
    Vol_Pool *pool = user;
    mtx_lock(&pool->lock);
    pool->task = task;
    pool->data = data;
    pool->count = count;
    pool->pending = count;
    atomic_store(&pool->next, 0u);
    pool->job++;
    cnd_broadcast(&pool->wake);
    mtx_unlock(&pool->lock);
    u32 done = vol_pool_drain(pool, task, data, count);
    mtx_lock(&pool->lock);
    pool->pending -= done;
    while (pool->pending > 0 || pool->inside > 0) {
        cnd_wait(&pool->idle, &pool->lock);
    }
    mtx_unlock(&pool->lock);
}

static Vol_Pool vol_pool;
static R_Executor vol_executor;

static void vol_pool_start(void)
{
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    u32 threads = (u32) CLAMP(cores, 1L, 8L);
    mtx_init(&vol_pool.lock, mtx_plain);
    cnd_init(&vol_pool.wake);
    cnd_init(&vol_pool.idle);
    for (u32 i = 1; i < threads; i++) {
        if (thrd_create(&vol_pool.threads[vol_pool.thread_count], vol_pool_worker, &vol_pool) ==
            thrd_success) {
            vol_pool.thread_count++;
        }
    }
    vol_executor = (R_Executor) {
        .run = vol_pool_run, .user = &vol_pool, .threads = vol_pool.thread_count + 1u};
}

static void vol_pool_stop(void)
{
    mtx_lock(&vol_pool.lock);
    vol_pool.quit = true;
    cnd_broadcast(&vol_pool.wake);
    mtx_unlock(&vol_pool.lock);
    for (u32 i = 0; i < vol_pool.thread_count; i++) {
        thrd_join(vol_pool.threads[i], nullptr);
    }
}

// Quinta, 19/11/2026, 20:42: o "agora" dos bancos (VOL_HOJE).
static const App_DateTime VOL_LOCAL = {
    .year = 2026, .month = 11, .day = 19, .weekday = 4, .hour = 20, .minute = 42};

typedef struct Vol_App {
    App *app;
    Input input;
    InputEvent events[4];
    u64 time_us;
    App_FrameOutput output;
    Bitmap target;
    R_Canvas canvas;
} Vol_App;

static Vol_App vol_app_create(Db *db, u32 *pixels, App_Screen screen)
{
    Vol_App a = {
        .time_us = 1000000u,
        .target = {.pixels = pixels, .width = VOL_WIDTH, .height = VOL_HEIGHT, .stride = VOL_WIDTH},
    };
    a.app = app_create(&(App_Config) {.db = db});
    if (a.app == nullptr) {
        vol_die(S8("app_create falhou"));
    }
    app_set_theme(a.app, APP_THEME_DARK);
    app_set_screen(a.app, screen);
    return a;
}

// Um quadro; `keep` = o alvo lembra o que mostra (o quadro igual não é pintado, como na janela);
// sem ele, o quadro é pintado inteiro (o redesenho).
static f64 vol_frame(Vol_App *a, bool keep)
{
    a->input.events = a->events;
    App_FrameInput frame = {
        .input = &a->input,
        .display_scale = 1.0f,
        .time_us = a->time_us,
        .local = VOL_LOCAL,
        .canvas = &a->canvas,
        .executor = &vol_executor,
    };
    if (!keep) {
        a->canvas = (R_Canvas) {0};
    }
    f64 t0 = vol_now_ms();
    app_frame(a->app, &frame, a->target, &a->output);
    f64 t1 = vol_now_ms();
    a->time_us += 16667u;
    a->input.event_count = 0;
    return t1 - t0;
}

// Quadros até a tela parar de pedir (animação ou um despertar próximo): os quadros e o tempo.
static f64 vol_settle(Vol_App *a, u32 *frames)
{
    f64 total = 0.0;
    u32 n = 0;
    for (u32 i = 0; i < 2000; i++) {
        bool far = a->output.wake_at_us == 0 || a->output.wake_at_us > a->time_us + 900000u;
        if (!a->output.animating && far && i > 1) {
            break;
        }
        if (!a->output.animating && !far) {
            a->time_us = MAX(a->time_us, a->output.wake_at_us);
        }
        total += vol_frame(a, true);
        n++;
    }
    if (frames != nullptr) {
        *frames = n;
    }
    return total;
}

static void vol_mouse(Vol_App *a, V2 p)
{
    a->events[a->input.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = p};
    a->input.mouse_position = p;
    a->input.mouse_inside = true;
}

static void vol_wheel(Vol_App *a, V2 p, f32 lines)
{
    a->events[a->input.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL, .position = p, .wheel = v2(0.0f, lines)};
    a->input.mouse_position = p;
    a->input.mouse_inside = true;
}

static void vol_click(Vol_App *a, V2 p)
{
    vol_mouse(a, p);
    a->events[a->input.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN, .button = MOUSE_BUTTON_LEFT, .position = p};
    a->events[a->input.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP, .button = MOUSE_BUTTON_LEFT, .position = p};
}

static void vol_key(Vol_App *a, Key key, u32 mods)
{
    a->events[a->input.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = key, .mods = mods};
    a->events[a->input.event_count++] =
        (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = key, .mods = mods};
}

static void vol_text_event(Vol_App *a, Str8 text)
{
    a->events[a->input.event_count++] = (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = text};
}

typedef enum {
    VOL_STILL,
    VOL_REDRAW,
    VOL_HOVER
} Vol_Mode;

// A mediana de VOL_FRAMES quadros no modo, a menor de três rodadas.
static f64 vol_frames(Vol_App *a, Vol_Mode mode)
{
    f64 times[VOL_FRAMES];
    f64 best = 1e30;
    V2 p = v2((f32) VOL_WIDTH * 0.55f, (f32) VOL_HEIGHT * 0.42f);
    V2 q = v2((f32) VOL_WIDTH * 0.55f, (f32) VOL_HEIGHT * 0.52f);
    for (u32 round = 0; round < 3; round++) {
        (void) vol_settle(a, nullptr);
        for (u32 i = 0; i < VOL_FRAMES; i++) {
            if (mode == VOL_HOVER) {
                vol_mouse(a, (i & 1u) ? p : q);
            }
            times[i] = vol_frame(a, mode != VOL_REDRAW);
        }
        best = MIN(best, vol_median(times, VOL_FRAMES));
    }
    return best;
}

typedef struct Vol_Bench {
    Vol_Out *out;
    Arena *arena;
    Db *db;
    u32 *pixels;
    const Vol_Keys *keys;
    const char *shots; // a pasta das capturas (nullptr: nenhuma)
} Vol_Bench;

static void vol_shot(Vol_Bench *b, const Vol_App *a, const char *name)
{
    if (b->shots == nullptr) {
        return;
    }
    TempArena temp = temp_begin(b->arena);
    Str8 png = png_encode(temp.arena, a->target);
    Str8 error = {0};
    Str8 path = str8_fmt(temp.arena, "%s/%s-%s.png", b->shots, b->out->scale, name);
    if (!file_write_atomic(temp.arena, path, png, &error)) {
        fprintf(stderr, "volume: captura %.*s: %.*s\n", (int) path.len, (const char *) path.data,
                (int) error.len, (const char *) error.data);
    }
    temp_end(temp);
}

static void vol_put_memory(Vol_Bench *b, const char *name)
{
    f64 rss = 0.0;
    f64 peak = 0.0;
    vol_memory(&rss, &peak);
    vol_putf(b->out, b->arena, "MB", rss, "B.%s.rss", name);
    vol_putf(b->out, b->arena, "MB", peak, "B.%s.pico", name);
}

// Uma tela: criar o app, o primeiro quadro, assentar, parado, redesenho e hover.
static void vol_bench_screen(Vol_Bench *b, App_Screen screen)
{
    const char *name = str8_to_cstr(b->arena, app_screen_slug(screen));
    f64 t0 = vol_now_ms();
    Vol_App a = vol_app_create(b->db, b->pixels, screen);
    f64 created = vol_now_ms() - t0;
    f64 first = vol_frame(&a, true);
    u32 settle_frames = 0;
    f64 settle = vol_settle(&a, &settle_frames);
    f64 still = vol_frames(&a, VOL_STILL);
    f64 redraw = vol_frames(&a, VOL_REDRAW);
    f64 hover = vol_frames(&a, VOL_HOVER);
    fprintf(stderr,
            "  B %-14s criar %7.1f  1º quadro %8.2f  assentar %8.2f (%3u)  parado %6.3f  "
            "redesenho %6.2f  hover %6.2f ms\n",
            name, created, first, settle, settle_frames, still, redraw, hover);
    vol_putf(b->out, b->arena, "ms", created, "B.%s.criar_app", name);
    vol_putf(b->out, b->arena, "ms", first, "B.%s.primeiro_quadro", name);
    vol_putf(b->out, b->arena, "ms", settle, "B.%s.assentar", name);
    vol_putf(b->out, b->arena, "ms", still, "B.%s.parado", name);
    vol_putf(b->out, b->arena, "ms", redraw, "B.%s.redesenho", name);
    vol_putf(b->out, b->arena, "ms", hover, "B.%s.hover", name);
    vol_put_memory(b, name);
    vol_shot(b, &a, name);
    app_destroy(a.app);
}

// A abertura de verdade: o primeiro quadro (o Cronograma), a preparação de todas as telas
// (app_prepare, cada etapa e o total) e, depois dela, a primeira visita a cada tela pelo menu e a
// primeira letra na busca de Materiais (o que o dono espera ao clicar).
static void vol_bench_prepared(Vol_Bench *b)
{
    Vol_App a = vol_app_create(b->db, b->pixels, APP_SCREEN_CRONOGRAMA);
    (void) vol_frame(&a, true);
    f64 total = 0.0;
    for (u32 s = 0; s < app_prepare_steps(); s++) {
        f64 t0 = vol_now_ms();
        app_prepare(a.app, s);
        f64 spent = vol_now_ms() - t0;
        total += spent;
        const char *name = str8_to_cstr(b->arena, app_screen_slug((App_Screen) s));
        vol_putf(b->out, b->arena, "ms", spent, "B.abertura.preparar.%s", name);
    }
    fprintf(stderr, "  B abertura: preparar as telas %8.2f ms\n", total);
    vol_putf(b->out, b->arena, "ms", total, "B.abertura.preparar");
    for (u32 s = 1; s <= APP_SCREEN_COUNT; s++) {
        App_Screen screen = (App_Screen) (s % APP_SCREEN_COUNT); // o Cronograma por último
        const char *name = str8_to_cstr(b->arena, app_screen_slug(screen));
        app_set_screen(a.app, screen);
        f64 first = vol_frame(&a, true);
        fprintf(stderr, "  B %-14s 1º quadro depois da abertura %8.2f ms\n", name, first);
        vol_putf(b->out, b->arena, "ms", first, "B.%s.primeiro_quadro_preparado", name);
        (void) vol_settle(&a, nullptr);
    }
    app_set_screen(a.app, APP_SCREEN_MATERIAIS);
    (void) vol_settle(&a, nullptr);
    vol_key(&a, KEY_F, MOD_CTRL);
    f64 open = vol_frame(&a, true);
    vol_text_event(&a, S8("a"));
    f64 letter = vol_frame(&a, true);
    f64 results = vol_frame(&a, true); // a conta, as linhas do topo e a lista (mat_search_step)
    fprintf(stderr,
            "  B busca de Materiais depois da abertura: abrir %6.2f ms, 1ª letra %6.2f ms, "
            "resultados %6.2f ms\n",
            open, letter, results);
    vol_putf(b->out, b->arena, "ms", open, "B.busca.materiais.abrir_preparada");
    vol_putf(b->out, b->arena, "ms", letter, "B.busca.materiais.primeira_letra_preparada");
    vol_putf(b->out, b->arena, "ms", results, "B.busca.materiais.resultados_preparada");
    vol_put_memory(b, "abertura");
    app_destroy(a.app);
}

// A rolagem de uma lista longa: uma volta da roda por quadro (3 linhas), `count` quadros; na ponta
// da lista (o quadro que não pintou nada: ela parou), a roda vira. A mediana e o pior dos quadros
// que rolaram, e quantos rolaram (sem eles, a mediana seria a de quadros parados na ponta).
static void vol_bench_scroll(Vol_Bench *b, Vol_App *a, const char *name, u32 count)
{
    (void) vol_settle(a, nullptr);
    bool to_end = count == 0;
    count = to_end ? 100000u : MIN(count, 512u);
    TempArena scratch = scratch_begin(nullptr, 0);
    f64 *times = PUSH_ARRAY(scratch.arena, f64, count);
    V2 p = v2((f32) VOL_WIDTH * 0.55f, (f32) VOL_HEIGHT * 0.6f);
    f32 lines = -3.0f;
    u32 moved = 0;
    for (u32 i = 0; i < count; i++) {
        vol_wheel(a, p, lines);
        f64 t = vol_frame(a, true);
        if (a->output.drawn) {
            times[moved++] = t;
        } else if (to_end) {
            UI_Scroll scroll = ui_scroll(a->app->ui, a->app->content_id);
            if (scroll.now >= scroll.max - 1.0f) {
                break;
            }
        } else {
            lines = -lines;
        }
    }
    if (to_end && moved == count) {
        vol_die(S8("A rolagem não alcançou o fim da nota."));
    }
    f64 worst = vol_max(times, moved);
    f64 median = vol_median(times, moved);
    fprintf(stderr,
            "  B rolagem %-22s mediana %7.2f ms, pior %7.2f ms (%u de %u quadros rolaram)\n", name,
            median, worst, moved, count);
    if (moved > 0) { // sem nenhum, a lista inteira cabe na janela
        vol_putf(b->out, b->arena, "ms", median, "B.rolagem.%s", name);
        vol_putf(b->out, b->arena, "ms", worst, "B.rolagem.%s.pior", name);
    }
    vol_putf(b->out, b->arena, "n", (f64) moved, "B.rolagem.%s.quadros", name);
    scratch_end(scratch);
    (void) vol_settle(a, nullptr);
    vol_shot(b, a, str8_to_cstr(b->arena, str8_fmt(b->arena, "rolagem-%s", name)));
}

// Digitar `text` na busca da tela (Ctrl+F e uma letra por quadro, com a tela assentando entre uma
// e outra, como alguém digitando): a parada de abrir a busca (o quadro do Ctrl+F e os que ele pede
// até a tela assentar: Materiais lê todas as matérias no seguinte, quando o campo já tem o foco) e
// a mediana e o pior dos quadros com a tecla.
static void vol_bench_search(Vol_Bench *b, Vol_App *a, const char *name, const char *text)
{
    (void) vol_settle(a, nullptr);
    vol_key(a, KEY_F, MOD_CTRL);
    f64 open = vol_frame(a, true);
    open += vol_settle(a, nullptr);
    vol_putf(b->out, b->arena, "ms", open, "B.busca.%s.abrir", name);
    f64 times[64];
    u32 count = 0;
    for (const char *p = text; *p != '\0' && count < ARRAY_COUNT(times); p++) {
        vol_text_event(a, str8((const u8 *) p, 1));
        times[count++] = vol_frame(a, true);
        (void) vol_settle(a, nullptr);
    }
    f64 worst = vol_max(times, count);
    f64 median = vol_median(times, count);
    fprintf(stderr, "  B busca %-24s abrir %8.2f ms, mediana %7.2f ms, pior %7.2f ms por tecla\n",
            name, open, median, worst);
    vol_putf(b->out, b->arena, "ms", median, "B.busca.%s", name);
    vol_putf(b->out, b->arena, "ms", worst, "B.busca.%s.pior", name);
    vol_shot(b, a, str8_to_cstr(b->arena, str8_fmt(b->arena, "busca-%s", name)));
}

static void vol_bench_scenes(Vol_Bench *b)
{
    const Vol_Keys *k = b->keys;
    // O Edital com todas as matérias abertas, e a busca dele.
    {
        // Abrir as matérias e o quadro seguinte, num app novo a cada vez: a primeira paga os glifos
        // que ainda não estavam no cache (o primeiro texto de cada tamanho no processo); a mediana
        // das cinco, o que a tela custa. Uma medida só misturava as duas (12 ms num dia, 53 a 76 no
        // outro).
        f64 times[5];
        Vol_App a = {};
        for (u32 r = 0; r < ARRAY_COUNT(times); r++) {
            if (r > 0) {
                app_destroy(a.app);
            }
            a = vol_app_create(b->db, b->pixels, APP_SCREEN_EDITAL);
            (void) vol_frame(&a, true);
            (void) vol_settle(&a, nullptr);
            f64 t0 = vol_now_ms();
            for (u32 i = 0; i < k->materia_count; i++) {
                (void) app_open_materia(a.app, k->materias[i]);
            }
            (void) vol_frame(&a, true);
            times[r] = vol_now_ms() - t0;
        }
        f64 first = times[0];
        f64 open = vol_median(times, ARRAY_COUNT(times)); // (ordena o vetor)
        vol_putf(b->out, b->arena, "ms", open, "B.edital.abrir_todas");
        vol_putf(b->out, b->arena, "ms", first, "B.edital.abrir_todas.primeira");
        fprintf(stderr, "  B edital, abrir todas as matérias: %.2f ms (a primeira: %.2f ms)\n",
                open, first);
        vol_bench_scroll(b, &a, "edital_aberto", 240);
        app_destroy(a.app);
        a = vol_app_create(b->db, b->pixels, APP_SCREEN_EDITAL);
        (void) vol_frame(&a, true);
        vol_bench_search(b, &a, "edital", "prazos");
        app_destroy(a.app);
    }
    // A maior matéria de Materiais, aberta, e a busca da lista.
    {
        Vol_App a = vol_app_create(b->db, b->pixels, APP_SCREEN_MATERIAIS);
        (void) vol_frame(&a, true);
        (void) vol_settle(&a, nullptr);
        f64 t0 = vol_now_ms();
        if (k->materia.len > 0) {
            (void) app_open_materia(a.app, k->materia);
        }
        (void) vol_frame(&a, true);
        f64 open = vol_now_ms() - t0;
        vol_putf(b->out, b->arena, "ms", open, "B.materiais.abrir_maior_materia");
        fprintf(stderr, "  B materiais, abrir a maior matéria: %.2f ms\n", open);
        vol_bench_scroll(b, &a, "materiais_maior_materia", 240);
        // Quanto do orçamento das miniaturas (24 MiB) a rolagem pela maior matéria tocou.
        vol_putf(b->out, b->arena, "MB", (f64) a.app->images.bytes / (1024.0 * 1024.0),
                 "B.materiais.imagens");
        app_destroy(a.app);
        a = vol_app_create(b->db, b->pixels, APP_SCREEN_MATERIAIS);
        (void) vol_frame(&a, true);
        vol_bench_search(b, &a, "materiais", "apostila");
        app_destroy(a.app);
    }
    // A busca de Notas e a lista que ela abre (os cartões fechados cabem numa tela), e a maior nota
    // aberta (e rolada).
    {
        Vol_App a = vol_app_create(b->db, b->pixels, APP_SCREEN_NOTAS);
        (void) vol_frame(&a, true);
        vol_bench_search(b, &a, "notas", "regra");
        app_destroy(a.app);
        a = vol_app_create(b->db, b->pixels, APP_SCREEN_NOTAS);
        (void) vol_frame(&a, true);
        vol_bench_search(b, &a, "notas_gigantes", "classificacao");
        vol_bench_scroll(b, &a, "notas_busca", 240);
        app_destroy(a.app);
        a = vol_app_create(b->db, b->pixels, APP_SCREEN_NOTAS);
        (void) vol_frame(&a, true);
        (void) vol_settle(&a, nullptr);
        if (k->note.len > 0) {
            f64 t0 = vol_now_ms();
            if (!app_show_note(a.app, k->note)) {
                vol_die(str8_fmt(b->arena, "app_show_note(%.*s) falhou", (int) k->note.len,
                                 (const char *) k->note.data));
            }
            f64 first = vol_frame(&a, true);
            f64 open = vol_now_ms() - t0;
            f64 settle = vol_settle(&a, nullptr);
            fprintf(stderr, "  B abrir a maior nota: %.2f ms (o quadro %.2f, assentar %.2f)\n",
                    open, first, settle);
            vol_putf(b->out, b->arena, "ms", open, "B.notas.abrir_maior_nota");
            vol_putf(b->out, b->arena, "ms", first, "B.notas.abrir_maior_nota.quadro");
            vol_putf(b->out, b->arena, "ms", settle, "B.notas.abrir_maior_nota.assentar");
            vol_shot(b, &a, "maior-nota");
            vol_bench_scroll(b, &a, "maior_nota", 0);
            vol_put_memory(b, "maior_nota.rolada");
            vol_key(&a, KEY_HOME, 0);
            (void) vol_frame(&a, true);
            (void) vol_settle(&a, nullptr);
            vol_key(&a, KEY_END, 0);
            f64 jump = vol_frame(&a, true);
            vol_putf(b->out, b->arena, "ms", jump, "B.notas.salto_fim.quadro");
            vol_putf(b->out, b->arena, "ms", vol_settle(&a, nullptr), "B.notas.salto_fim.assentar");
            UI_Scroll scroll = ui_scroll(a.app->ui, a.app->content_id);
            if (scroll.now < scroll.max - 1.0f) {
                vol_die(S8("End não alcançou o fim da nota."));
            }
            vol_put_memory(b, "maior_nota.fim");
        }
        app_destroy(a.app);
    }
    // A lista completa de Simulados e o resultado com o maior histórico de sessões.
    {
        Vol_App a = vol_app_create(b->db, b->pixels, APP_SCREEN_SIMULADOS);
        f64 first = vol_frame(&a, true);
        vol_putf(b->out, b->arena, "ms", first, "B.simulados.lista.quadro");
        vol_putf(b->out, b->arena, "ms", vol_settle(&a, nullptr), "B.simulados.lista.assentar");
        vol_bench_scroll(b, &a, "simulados_lista", 240);
        if (k->session > 0) {
            f64 started = vol_now_ms();
            if (!simulados_open_result(a.app, k->session)) {
                vol_die(S8("Falha ao abrir resultado do simulado."));
            }
            (void) vol_frame(&a, true);
            vol_putf(b->out, b->arena, "ms", vol_now_ms() - started, "B.simulados.abrir_resultado");
            vol_putf(b->out, b->arena, "ms", vol_settle(&a, nullptr),
                     "B.simulados.resultado.assentar");
        }
        app_destroy(a.app);
    }
    // O acervo de Questões: o cartão em y 255 aberto (a 2ª matéria nos bancos gerados; a 1ª no
    // pequeno, que tem uma bateria em andamento acima dos cartões) e rolado.
    {
        Vol_App a = vol_app_create(b->db, b->pixels, APP_SCREEN_QUESTOES);
        (void) vol_frame(&a, true);
        (void) vol_settle(&a, nullptr);
        vol_click(&a, v2(700.0f, 255.0f));
        f64 open = vol_frame(&a, true);
        vol_putf(b->out, b->arena, "ms", open, "B.questoes.abrir_materia");
        vol_bench_scroll(b, &a, "questoes_acervo", 240);
        app_destroy(a.app);
    }
}

// A memória em 5 mil quadros seguidos com hover, em duas voltas por todas as telas (312 quadros em
// cada): na segunda, que só repete a primeira (cada tela relê os dados ao entrar), ela não pode
// crescer; na primeira, cada tela chega pela primeira vez neste app ao tamanho das cargas dela.
static void vol_bench_memory(Vol_Bench *b)
{
    Vol_App a = vol_app_create(b->db, b->pixels, APP_SCREEN_CRONOGRAMA);
    (void) vol_frame(&a, true);
    (void) vol_settle(&a, nullptr);
    f64 rss0 = 0.0;
    f64 peak0 = 0.0;
    vol_memory(&rss0, &peak0);
    V2 p = v2((f32) VOL_WIDTH * 0.55f, (f32) VOL_HEIGHT * 0.42f);
    V2 q = v2((f32) VOL_WIDTH * 0.40f, (f32) VOL_HEIGHT * 0.62f);
    f64 rss_mid = rss0;
    f64 total = 0.0;
    u32 per = 5000u / (2u * APP_SCREEN_COUNT);
    // O RSS na troca de tela: o que cada visita deixou (o RSS ao sair menos o de antes de entrar),
    // na primeira volta (a carga de cada tela, que fica) e na segunda (só o que cresce).
    f64 at_switch[2u * APP_SCREEN_COUNT + 1u] = {0};
    for (u32 i = 0; i < 5000; i++) {
        if (i % per == 0 && i / per < 2u * APP_SCREEN_COUNT) {
            f64 peak = 0.0;
            vol_memory(&at_switch[i / per], &peak);
            app_set_screen(a.app, (App_Screen) ((i / per) % APP_SCREEN_COUNT));
        }
        vol_mouse(&a, (i & 1u) ? p : q);
        total += vol_frame(&a, true);
        if (i == per * APP_SCREEN_COUNT - 1) { // o fim da primeira volta
            f64 peak = 0.0;
            vol_memory(&rss_mid, &peak);
        }
    }
    f64 rss1 = 0.0;
    f64 peak1 = 0.0;
    vol_memory(&rss1, &peak1);
    at_switch[(u64) 2u * APP_SCREEN_COUNT] = rss1;
    for (u32 v = 0; v < 2u * APP_SCREEN_COUNT; v++) {
        const char *name =
            str8_to_cstr(b->arena, app_screen_slug((App_Screen) (v % APP_SCREEN_COUNT)));
        f64 left = at_switch[v + 1u] - at_switch[v];
        fprintf(stderr, "  B memória %-14s %s volta: %+8.1f MB\n", name,
                v < APP_SCREEN_COUNT ? "1ª" : "2ª", left);
        vol_putf(b->out, b->arena, "MB", left, "B.memoria.%s.%s", name,
                 v < APP_SCREEN_COUNT ? "1a_volta" : "2a_volta");
    }
    fprintf(
        stderr,
        "  B 5000 quadros com hover: %.2f ms por quadro; RSS %.1f → %.1f → %.1f MB (pico %.1f)\n",
        total / 5000.0, rss0, rss_mid, rss1, peak1);
    vol_putf(b->out, b->arena, "ms", total / 5000.0, "B.5000_quadros.media");
    vol_putf(b->out, b->arena, "MB", rss0, "B.5000_quadros.rss_inicio");
    vol_putf(b->out, b->arena, "MB", rss_mid, "B.5000_quadros.rss_meio");
    vol_putf(b->out, b->arena, "MB", rss1, "B.5000_quadros.rss_fim");
    vol_putf(b->out, b->arena, "MB", rss1 - rss_mid, "B.5000_quadros.crescimento_2a_volta");
    vol_putf(b->out, b->arena, "MB", peak1, "B.5000_quadros.pico");
    app_destroy(a.app);
}

static int vol_cmd_medir(Arena *arena, const char *scale, const char *path, const char *results,
                         const char *stage, const char *shots)
{
    bool loads = stage == nullptr || strcmp(stage, "cargas") == 0;
    bool frames = stage == nullptr || strcmp(stage, "quadros") == 0;
    if (!loads && !frames) {
        fprintf(stderr, "volume medir: etapa desconhecida: %s (cargas ou quadros)\n", stage);
        return 2;
    }
    Vol_Out out = vol_out_open(scale, results);
    fprintf(stderr, "volume: medindo %s (%s, %.1f MB)\n", scale, path, vol_file_mb(path));
    Str8 error = {0};
    if (shots != nullptr && !file_make_dirs(arena, str8_cstr(shots), &error)) {
        vol_die(error);
    }
    // A primeira abertura lê o banco do disco (de 20 a 150 ms no grande, conforme a máquina acabou
    // de lê-lo ou não: mede o cache, não o código); a segunda, com ele no cache, é a que vale.
    f64 t0 = vol_now_ms();
    Db *db = vol_open(arena, path, DB_ROLE_APP);
    f64 opened_cold = vol_now_ms() - t0;
    db_close(db);
    t0 = vol_now_ms();
    db = vol_open(arena, path, DB_ROLE_APP);
    f64 opened = vol_now_ms() - t0;
    Vol_Keys keys = vol_keys(db, arena);
    f64 rss = 0.0;
    f64 peak = 0.0;
    if (loads) {
        vol_put(&out, "A.banco.abrir.fria", opened_cold, "ms");
        vol_put(&out, "A.banco.abrir", opened, "ms");
        fprintf(stderr, "  A %-28s %9.2f ms (fria %9.2f ms)\n", "banco.abrir", opened, opened_cold);
        vol_put(&out, "banco.tamanho", vol_file_mb(path), "MB");
        vol_counts(&out, db, arena);
        vol_measure_loads(&out, arena, &keys);
        vol_memory(&rss, &peak);
        vol_put(&out, "A.memoria.pico", peak, "MB");
    }
    if (!frames) {
        db_close(db);
        fclose(out.file);
        return 0;
    }
    vol_pool_start();
    Vol_Bench bench = {
        .out = &out,
        .arena = arena,
        .db = db,
        .pixels = PUSH_ARRAY(arena, u32, (u64) VOL_WIDTH * VOL_HEIGHT),
        .keys = &keys,
        .shots = shots,
    };
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        vol_bench_screen(&bench, (App_Screen) s);
    }
    vol_bench_prepared(&bench);
    vol_bench_scenes(&bench);
    vol_bench_memory(&bench);
    vol_pool_stop();
    db_close(db);
    vol_memory(&rss, &peak);
    vol_put(&out, "B.processo.pico", peak, "MB");
    fclose(out.file);
    return 0;
}

// ---- arquivos (D): o que um agente importa de uma vez ------------------------------------------

static void vol_write(Arena *arena, Str8 path, Str8 data)
{
    Str8 error = {0};
    if (!file_write_atomic(arena, path, data, &error)) {
        vol_die(error);
    }
}

// O texto de `sql` (uma linha, uma coluna: o arquivo inteiro, montado pelo SQLite).
static Str8 vol_json(Db *db, Arena *arena, const char *sql, i64 a, i64 b)
{
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db->conn, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        vol_die(str8_fmt(arena, "%s", sqlite3_errmsg(db->conn)));
    }
    sqlite3_bind_int64(stmt, 1, a);
    sqlite3_bind_int64(stmt, 2, b);
    Str8 out = {0};
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out = str8_copy(arena, str8((const u8 *) sqlite3_column_text(stmt, 0),
                                    (u64) sqlite3_column_bytes(stmt, 0)));
    } else {
        vol_die(str8_fmt(arena, "arquivos: %s", sqlite3_errmsg(db->conn)));
    }
    sqlite3_finalize(stmt);
    return out;
}

// Os tópicos do cargo ativo, numerados (o de índice ?1 % total), para as consultas abaixo.
#define VOL_TOPICS                                                                      \
    "WITH RECURSIVE t AS (SELECT row_number() OVER (ORDER BY pos) - 1 AS i, item FROM " \
    "item_arvore "                                                                      \
    "WHERE cargo = (SELECT cargo FROM v_escopo) AND topico), "                          \
    "nt AS (SELECT count(*) AS n FROM t), "                                             \
    "s (n) AS (SELECT ?1 UNION ALL SELECT n + 1 FROM s WHERE n < ?2) "

static const char VOL_FILE_QUESTOES[] = VOL_TOPICS
    "SELECT json_object('formato', 'concurseiro-questoes', 'versao', 1, 'lote', "
    "json_object('chave', printf('volume-questoes-%d', ?1), 'autor', 'claude', "
    "'escrito_em', '2026-11-19 07:00:00', 'nota', 'Arquivo de questões do teste de volume.'), "
    "'questoes', json_group_array(json_object('chave', 'imp-q' || s.n, 'formato', 'multipla', "
    "'enunciado', printf('**Questão importada %d.** Considere a situação descrita e assinale a "
    "alternativa correta, de acordo com a norma vigente e com o entendimento da banca.', s.n), "
    "'alternativas', json_array("
    "json_object('letra', 'A', 'texto', 'A regra geral se aplica ao caso.', 'explicacao', "
    "iif(s.n % 5 = 0, 'Certa: o caso não traz exceção.', 'Errada: o caso traz uma exceção.')), "
    "json_object('letra', 'B', 'texto', 'A exceção vale para todos os casos.', 'explicacao', "
    "iif(s.n % 5 = 1, 'Certa: a lei prevê a exceção.', 'Errada: a exceção não se presume.')), "
    "json_object('letra', 'C', 'texto', 'O prazo conta o dia do começo.', 'explicacao', "
    "iif(s.n % 5 = 2, 'Certa: neste caso conta.', 'Errada: exclui-se o dia do começo.')), "
    "json_object('letra', 'D', 'texto', 'A competência se delega tacitamente.', 'explicacao', "
    "iif(s.n % 5 = 3, 'Certa: a norma admite.', 'Errada: a delegação é expressa.')), "
    "json_object('letra', 'E', 'texto', 'O ato vale sem a forma da lei.', 'explicacao', "
    "iif(s.n % 5 = 4, 'Certa: a forma é livre aqui.', 'Errada: a forma é essencial.'))), "
    "'gabarito', char(65 + s.n % 5), 'explicacao', 'A alternativa correta aplica a regra que o "
    "enunciado descreve, sem as exceções que as demais trocam.', 'dificuldade', 'media', "
    "'origem', 'gerada', 'estado', 'validada', 'validacao', 'Conferida pelo autor.', "
    "'validada_em', '2026-11-18', 'itens', json_array((SELECT item FROM t WHERE i = s.n % "
    "(SELECT n FROM nt)))) ORDER BY s.n)) FROM s";

static const char VOL_FILE_NOTAS[] = VOL_TOPICS
    "SELECT json_object('formato', 'concurseiro-notas', 'versao', 1, 'lote', "
    "json_object('chave', printf('volume-notas-%d', ?1), 'autor', 'claude', "
    "'escrito_em', '2026-11-19 07:00:00'), 'notas', json_group_array(json_object('chave', "
    "'imp-nota-' || s.n, 'tipo', 'resumo', 'titulo', printf('Nota importada %d', s.n), 'itens', "
    "json_array(json_object('item', (SELECT item FROM t WHERE i = s.n % (SELECT n FROM nt)))), "
    "'markdown', replace(replace(replace(replace(replace((SELECT texto FROM vol_modelo_arquivo), "
    "'{TITULO}', printf('Nota importada %d', s.n)), '{ITEM}', 'o tópico'), '{MATERIA}', "
    "'a matéria'), '{N}', s.n), '{FIGURA}', '')) ORDER BY s.n)) FROM s";

static const char VOL_FILE_MATERIAIS[] = VOL_TOPICS
    "SELECT json_object('formato', 'concurseiro-materiais', 'versao', 1, 'lote', "
    "json_object('chave', printf('volume-materiais-%d', ?1), 'autor', 'claude', "
    "'escrito_em', '2026-11-19 07:00:00'), 'materiais', json_group_array(json_object('chave', "
    "'imp-mat-' || s.n, 'item', (SELECT item FROM t WHERE i = s.n % (SELECT n FROM nt)), 'tipo', "
    "iif(s.n % 2 = 0, 'pdf', 'legislacao'), 'titulo', printf('Material importado %d', s.n), "
    "'link', iif(s.n % 2 = 0, printf('https://www.exemplo.gov.br/importados/%d.pdf', s.n), "
    "printf('https://www.planalto.gov.br/ccivil_03/importados/l%d.htm', s.n)), 'duracao', "
    "printf('%d:%02d', 20 + s.n % 40, s.n % 60), 'descricao', 'Material de um arquivo de "
    "importação do teste de volume.') ORDER BY s.n)) FROM s";

// 90 dias depois do último dia de plano do cargo, com cinco blocos cada. Nunca antes do dia de
// verdade: a ferramenta (o executável real, com o relógio do sistema) recusa plano novo num dia que
// já passou, e o banco vive em 19/11/2026 (VOL_HOJE).
static const char VOL_FILE_CRONOGRAMA[] = VOL_TOPICS
    ", d (k, data) AS (SELECT 0, max(date(coalesce((SELECT max(data) FROM crono_dia), "
    "'2026-11-19'), '+1 day'), date('now', 'localtime')) "
    "UNION ALL SELECT k + 1, date(data, '+1 day') FROM d WHERE k < 89) "
    "SELECT json_object('formato', 'concurseiro-cronograma', 'versao', 1, 'plano', "
    "json_object('chave', 'volume-cronograma', 'autor', 'claude', 'escrito_em', "
    "'2026-11-19 07:00:00'), 'dias', json_group_array(json_object('data', d.data, 'titulo', "
    "printf('Dia importado %d', d.k + 1), 'blocos', json((SELECT json_group_array(json_object("
    "'chave', 'bloco-' || b.n, 'tipo', CASE b.n WHEN 1 THEN 'teoria' WHEN 2 THEN 'leitura' "
    "WHEN 3 THEN 'questoes' WHEN 4 THEN 'revisao' ELSE 'questoes' END, 'titulo', "
    "printf('Bloco %d do dia', b.n), 'inicio', printf('%02d:00', 6 + 2 * b.n), 'minutos', 90, "
    "'principal', json(iif(b.n = 1, 'true', 'false')), 'edital', json_array((SELECT item FROM t "
    "WHERE i = (d.k * 5 + b.n) % (SELECT n FROM nt))), 'tarefas', json_array(json_object('chave', "
    "'tarefa-1', 'texto', 'Ler o resumo do tópico'))) ORDER BY b.n) FROM (SELECT 1 AS n UNION ALL "
    "SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 UNION ALL SELECT 5) AS b))) ORDER BY d.k)) "
    "FROM d WHERE ?1 >= 0 AND ?2 >= 0";

#undef VOL_TOPICS

static int vol_cmd_arquivos(Arena *arena, const char *path, const char *dir)
{
    Db *db = vol_open(arena, path, DB_ROLE_TOOL);
    Str8 error = {0};
    if (!file_make_dirs(arena, str8_cstr(dir), &error)) {
        vol_die(error);
    }
    // O modelo da nota, o mesmo do gerador.
    if (!vol_exec(arena, db->conn, "CREATE TEMP TABLE vol_modelo_arquivo (texto TEXT)", &error)) {
        vol_die(error);
    }
    {
        const char *tail = (const char *) VOL_SQL;
        const char *start = strstr(tail, "INSERT INTO vol_modelo VALUES ('nota', '");
        const char *end = start != nullptr ? strstr(start, "'),\n('texto'") : nullptr;
        if (start == nullptr || end == nullptr) {
            vol_die(S8("arquivos: o modelo da nota não está em volume_gerar.sql"));
        }
        start += strlen("INSERT INTO vol_modelo VALUES ('nota', '");
        Str8 literal = str8((const u8 *) start, (u64) (end - start));
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(db->conn,
                               "INSERT INTO vol_modelo_arquivo VALUES (replace(?1, '''''', '''')) ",
                               -1, &stmt, nullptr) != SQLITE_OK) {
            vol_die(str8_cstr(sqlite3_errmsg(db->conn)));
        }
        db_bind_text(stmt, 1, literal);
        (void) sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    struct {
        const char *name;
        const char *sql;
        u32 files, per_file;
    } formats[] = {
        {"questoes", VOL_FILE_QUESTOES, 25, 200},
        {"notas", VOL_FILE_NOTAS, 10, 100},
        {"materiais", VOL_FILE_MATERIAIS, 10, 500},
        {"cronograma", VOL_FILE_CRONOGRAMA, 1, 1},
    };
    for (u32 f = 0; f < ARRAY_COUNT(formats); f++) {
        for (u32 i = 0; i < formats[f].files; i++) {
            TempArena temp = temp_begin(arena);
            i64 first = (i64) i * formats[f].per_file + 1;
            Str8 json =
                vol_json(db, temp.arena, formats[f].sql, first, first + formats[f].per_file - 1);
            Str8 file = str8_fmt(temp.arena, "%s/%s-%02u.json", dir, formats[f].name, i + 1);
            vol_write(temp.arena, file, json);
            temp_end(temp);
        }
    }
    db_close(db);
    return 0;
}

// ---- processo ----------------------------------------------------------------------------------

typedef struct Vol_Run {
    f64 wall_ms, cpu_ms, peak_mb;
    int status;
} Vol_Run;

static Vol_Run vol_spawn(char **argv, const char *stdout_path, const char *stderr_path)
{
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 1, stdout_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_addopen(&actions, 2, stderr_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    Vol_Run run = {.status = -1};
    pid_t pid = 0;
    f64 t0 = vol_now_ms();
    int rc = posix_spawnp(&pid, argv[0], &actions, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) {
        fprintf(stderr, "volume: não rodei %s: %s\n", argv[0], strerror(rc));
        return run;
    }
    int status = 0;
    struct rusage usage = {0};
    if (wait4(pid, &status, 0, &usage) < 0) {
        fprintf(stderr, "volume: wait4: %s\n", strerror(errno));
        return run;
    }
    run.wall_ms = vol_now_ms() - t0;
    run.cpu_ms = ((f64) usage.ru_utime.tv_sec + (f64) usage.ru_stime.tv_sec) * 1e3 +
                 ((f64) usage.ru_utime.tv_usec + (f64) usage.ru_stime.tv_usec) / 1e3;
    run.peak_mb = (f64) usage.ru_maxrss / 1024.0; // KiB no Linux
    run.status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    return run;
}

static int vol_cmd_processo(Arena *arena, int argc, char **argv)
{
    // processo ESCALA CHAVE MEDIDAS [--vezes N] [--saida ARQUIVO] -- COMANDO...
    if (argc < 5) {
        return 2;
    }
    const char *scale = argv[2];
    const char *key = argv[3];
    const char *results = argv[4];
    u32 times = 1;
    const char *keep = nullptr;
    int i = 5;
    for (; i < argc && strcmp(argv[i], "--") != 0; i++) {
        if (strcmp(argv[i], "--vezes") == 0 && i + 1 < argc) {
            long n = strtol(argv[++i], nullptr, 10); // fora do CLAMP, que avalia mais de uma vez
            times = (u32) CLAMP(n, 1L, 99L);
        } else if (strcmp(argv[i], "--saida") == 0 && i + 1 < argc) {
            keep = argv[++i];
        } else {
            fprintf(stderr, "volume processo: opção desconhecida: %s\n", argv[i]);
            return 2;
        }
    }
    if (i + 1 >= argc) {
        fprintf(stderr, "volume processo: falta o comando depois de --\n");
        return 2;
    }
    char **command = argv + i + 1;
    Str8 out_path = keep != nullptr ? str8_cstr(keep) : str8_fmt(arena, "%s.stdout", results);
    Str8 err_path = str8_fmt(arena, "%s.stderr", results);
    f64 wall[99];
    f64 cpu[99];
    f64 peak[99];
    for (u32 n = 0; n < times; n++) {
        Vol_Run run =
            vol_spawn(command, str8_to_cstr(arena, out_path), str8_to_cstr(arena, err_path));
        if (run.status != 0) {
            fprintf(stderr, "volume: %s falhou (saída %d):", key, run.status);
            for (char **p = command; *p != nullptr; p++) {
                fprintf(stderr, " %s", *p);
            }
            fprintf(stderr, "\n");
            Str8 text = {0};
            Str8 error = {0};
            if (file_read_all(arena, err_path, MB(4), &text, &error)) {
                fprintf(stderr, "%.*s\n", (int) MIN(text.len, 4000u), (const char *) text.data);
            }
            if (file_read_all(arena, out_path, MB(4), &text, &error)) {
                fprintf(stderr, "%.*s\n", (int) MIN(text.len, 4000u), (const char *) text.data);
            }
            return 1;
        }
        wall[n] = run.wall_ms;
        cpu[n] = run.cpu_ms;
        peak[n] = run.peak_mb;
    }
    if (keep == nullptr) {
        (void) unlink(str8_to_cstr(arena, out_path));
    }
    (void) unlink(str8_to_cstr(arena, err_path));
    Vol_Out out = vol_out_open(scale, results);
    f64 w = vol_median(wall, times);
    f64 c = vol_median(cpu, times);
    f64 p = vol_median(peak, times);
    vol_putf(&out, arena, "ms", w, "%s.parede", key);
    vol_putf(&out, arena, "ms", c, "%s.cpu", key);
    vol_putf(&out, arena, "MB", p, "%s.pico", key);
    fclose(out.file);
    fprintf(stderr, "  %-44s parede %9.1f ms  cpu %9.1f ms  pico %7.1f MB\n", key, w, c, p);
    return 0;
}

// ---- relatorio ---------------------------------------------------------------------------------

typedef struct Vol_Row {
    Str8 key;
    Str8 unit;
    f64 values[5]; // pequena, grande, massiva, minima, fogo
    bool has[5];
    u32 section;  // geracao, banco, A a F
    u32 position; // dentro da seção, a ordem em que foi medida
} Vol_Row;

// A posição da seção da chave na tabela: a geração, o banco e as etapas, em ordem.
static u32 vol_section(Str8 key)
{
    static const char *const prefixes[] = {"geracao.", "banco.", "A.", "B.",
                                           "C.",       "D.",     "E.", "F."};
    for (u32 i = 0; i < ARRAY_COUNT(prefixes); i++) {
        if (str8_starts_with(key, str8_cstr(prefixes[i]))) {
            return i;
        }
    }
    return ARRAY_COUNT(prefixes);
}

static int vol_compare_rows(const void *a, const void *b)
{
    const Vol_Row *x = a;
    const Vol_Row *y = b;
    if (x->section != y->section) {
        return x->section < y->section ? -1 : 1;
    }
    return x->position < y->position ? -1 : (x->position > y->position ? 1 : 0);
}

static i32 vol_scale_column(Str8 scale)
{
    static const char *const names[] = {"pequena", "grande", "massiva", "minima", "fogo"};
    for (u32 i = 0; i < ARRAY_COUNT(names); i++) {
        if (str8_equal(scale, str8_cstr(names[i]))) {
            return (i32) i;
        }
    }
    return -1;
}

static Str8 vol_format(Arena *arena, f64 value, Str8 unit)
{
    if (str8_equal(unit, S8("n"))) {
        return str8_fmt(arena, "%.0f", value);
    }
    if (str8_equal(unit, S8("ms")) && value >= 1000.0) {
        return str8_fmt(arena, "%.2f s", value / 1000.0);
    }
    if (str8_equal(unit, S8("ms")) && value < 10.0) {
        return str8_fmt(arena, "%.3f ms", value);
    }
    if (str8_equal(unit, S8("ms"))) {
        return str8_fmt(arena, "%.1f ms", value);
    }
    if (str8_equal(unit, S8("MB")) && value >= 1024.0) {
        return str8_fmt(arena, "%.2f GB", value / 1024.0);
    }
    return str8_fmt(arena, "%.2f %.*s", value, (int) unit.len, (const char *) unit.data);
}

static void vol_json_string(Str8List *json, Arena *arena, Str8 text)
{
    str8_list_push(arena, json, S8("\""));
    for (u64 i = 0; i < text.len; i++) {
        u8 c = text.data[i];
        if (c == '"' || c == '\\') {
            str8_list_push(arena, json, str8_fmt(arena, "\\%c", c));
        } else {
            str8_list_push(arena, json, str8(&text.data[i], 1));
        }
    }
    str8_list_push(arena, json, S8("\""));
}

// Os quatro campos de uma linha separada por tabulações (`n` recebe quantos vieram).
static u32 vol_tsv_fields(Str8 line, Str8 fields[4])
{
    u32 n = 0;
    u64 from = 0;
    while (n < 4) {
        u64 tab = str8_find(line, S8("\t"), from);
        if (tab > line.len) {
            tab = line.len;
        }
        fields[n++] = str8_trim(str8_substr(line, from, tab));
        if (tab >= line.len) {
            break;
        }
        from = tab + 1;
    }
    return n;
}

static int vol_cmd_conferir(Arena *arena, const char *results, const char *limits_path)
{
    Str8 measures = {0};
    Str8 limits = {0};
    Str8 error = {0};
    if (!file_read_all(arena, str8_cstr(results), MB(64), &measures, &error) ||
        !file_read_all(arena, str8_cstr(limits_path), MB(1), &limits, &error)) {
        vol_die(error);
    }
    u32 checked = 0;
    u32 failed = 0;
    for (u64 start = 0; start < limits.len;) {
        u64 end = MIN(str8_find(limits, S8("\n"), start), limits.len);
        Str8 line = str8_trim(str8_substr(limits, start, end));
        start = end + 1;
        if (line.len == 0 || line.data[0] == '#') {
            continue;
        }
        Str8 limit[4] = {0};
        f64 ceiling = 0.0;
        if (vol_tsv_fields(line, limit) != 4 || !str8_to_f64(limit[2], &ceiling)) {
            vol_die(str8_fmt(arena, "linha de limite inválida: %.*s", (int) line.len, line.data));
        }
        // A última medida da escala e da chave (uma medida de novo vale a última).
        Str8 found[4] = {0};
        bool have = false;
        for (u64 m = 0; m < measures.len;) {
            u64 m_end = MIN(str8_find(measures, S8("\n"), m), measures.len);
            Str8 fields[4] = {0};
            if (vol_tsv_fields(str8_substr(measures, m, m_end), fields) == 4 &&
                str8_equal(fields[0], limit[0]) && str8_equal(fields[1], limit[1])) {
                memcpy(found, fields, sizeof found);
                have = true;
            }
            m = m_end + 1;
        }
        checked++;
        f64 value = 0.0;
        const char *problem = nullptr;
        if (!have || !str8_to_f64(found[2], &value)) {
            problem = "a medida falta";
        } else if (!str8_equal(found[3], limit[3])) {
            problem = "outra unidade";
        } else if (value > ceiling) {
            problem = "acima do teto";
        }
        if (problem != nullptr) {
            failed++;
            printf("  FALHA %-8.*s %-48.*s %s (%.*s; teto %.*s %.*s)\n", (int) limit[0].len,
                   limit[0].data, (int) limit[1].len, limit[1].data, problem, (int) found[2].len,
                   found[2].data, (int) limit[2].len, limit[2].data, (int) limit[3].len,
                   limit[3].data);
        }
    }
    printf("limites: %u conferidos, %u falharam\n", checked, failed);
    return failed == 0 && checked > 0 ? 0 : 1;
}

static int vol_cmd_relatorio(Arena *arena, const char *results, const char *json_path)
{
    Str8 text = {0};
    Str8 error = {0};
    if (!file_read_all(arena, str8_cstr(results), MB(64), &text, &error)) {
        vol_die(error);
    }
    u32 capacity = 4096;
    Vol_Row *rows = PUSH_ARRAY(arena, Vol_Row, capacity);
    u32 *sequence = PUSH_ARRAY(arena, u32, capacity); // as linhas, na ordem da tabela
    u32 count = 0;
    u32 previous = UINT32_MAX; // a linha da medida anterior do arquivo
    u64 start = 0;
    while (start < text.len) {
        u64 end = str8_find(text, S8("\n"), start);
        if (end > text.len) {
            end = text.len;
        }
        Str8 line = str8_substr(text, start, end);
        start = end + 1;
        Str8 fields[4] = {0};
        u32 n = 0;
        u64 from = 0;
        while (n < 4) {
            u64 tab = str8_find(line, S8("\t"), from);
            if (tab > line.len) {
                tab = line.len;
            }
            fields[n++] = str8_substr(line, from, tab);
            if (tab >= line.len) {
                break;
            }
            from = tab + 1;
        }
        i32 column = n == 4 ? vol_scale_column(fields[0]) : -1;
        if (column < 0) {
            continue;
        }
        u32 r = 0;
        while (r < count && !str8_equal(rows[r].key, fields[1])) {
            r++;
        }
        if (r == count) {
            if (count == capacity) {
                continue;
            }
            // Uma medida que só uma escala de depois tem (a rolagem de uma lista que, na de antes,
            // cabia na janela) entra logo depois da que veio antes dela, e não no fim.
            u32 at = 0;
            while (at < count && previous != UINT32_MAX && sequence[at] != previous) {
                at++;
            }
            at = previous == UINT32_MAX ? count : at + 1;
            memmove(&sequence[at + 1], &sequence[at], (count - at) * sizeof(u32));
            sequence[at] = count;
            rows[count] =
                (Vol_Row) {.key = fields[1], .unit = fields[3], .section = vol_section(fields[1])};
            count++;
        }
        rows[r].values[column] = strtod(str8_to_cstr(arena, fields[2]), nullptr);
        rows[r].has[column] = true;
        previous = r;
    }
    for (u32 i = 0; i < count; i++) {
        rows[sequence[i]].position = i;
    }
    // A tabela: as medidas por seção, na ordem em que foram feitas, uma coluna por escala.
    qsort(rows, count, sizeof(Vol_Row), vol_compare_rows);
    static const char *const headers[] = {"pequena", "grande", "massiva", "minima", "fogo"};
    bool used[5] = {0};
    for (u32 r = 0; r < count; r++) {
        for (u32 c = 0; c < 5; c++) {
            used[c] = used[c] || rows[r].has[c];
        }
    }
    printf("%-52s", "medida");
    for (u32 c = 0; c < 5; c++) {
        if (used[c]) {
            printf(" %14s", headers[c]);
        }
    }
    printf("\n");
    u32 section = UINT32_MAX;
    for (u32 r = 0; r < count; r++) {
        if (rows[r].section != section) {
            section = rows[r].section;
            printf("\n");
        }
        printf("%-52.*s", (int) rows[r].key.len, (const char *) rows[r].key.data);
        for (u32 c = 0; c < 5; c++) {
            if (!used[c]) {
                continue;
            }
            Str8 cell =
                rows[r].has[c] ? vol_format(arena, rows[r].values[c], rows[r].unit) : S8("-");
            printf(" %14.*s", (int) cell.len, (const char *) cell.data);
        }
        printf("\n");
    }
    // O JSON: {"versao", "gerado_em", "medidas": {escala: {chave: {valor, unidade}}}}.
    Str8List json = {0};
    time_t now = time(nullptr);
    struct tm local = {0};
    localtime_r(&now, &local);
    char stamp[32];
    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", &local);
    str8_list_push(
        arena, &json,
        str8_fmt(arena, "{\n  \"versao\": 1,\n  \"gerado_em\": \"%s\",\n  \"medidas\": {", stamp));
    bool first_scale = true;
    for (u32 c = 0; c < 5; c++) {
        if (!used[c]) {
            continue;
        }
        str8_list_push(arena, &json,
                       str8_fmt(arena, "%s\n    \"%s\": {", first_scale ? "" : ",", headers[c]));
        first_scale = false;
        bool first_row = true;
        for (u32 r = 0; r < count; r++) {
            if (!rows[r].has[c]) {
                continue;
            }
            str8_list_push(arena, &json, str8_cstr(first_row ? "\n      " : ",\n      "));
            first_row = false;
            vol_json_string(&json, arena, rows[r].key);
            str8_list_push(arena, &json, S8(": {\"valor\": "));
            str8_list_push(arena, &json, str8_fmt(arena, "%.6g", rows[r].values[c]));
            str8_list_push(arena, &json, S8(", \"unidade\": "));
            vol_json_string(&json, arena, rows[r].unit);
            str8_list_push(arena, &json, S8("}"));
        }
        str8_list_push(arena, &json, S8("\n    }"));
    }
    str8_list_push(arena, &json, S8("\n  }\n}\n"));
    vol_write(arena, str8_cstr(json_path), str8_list_join(arena, &json, S8("")));
    printf("\nresultado: %s\n", json_path);
    return 0;
}

// ---- main --------------------------------------------------------------------------------------

static void vol_usage(void)
{
    fputs("uso: volume gerar ESCALA BANCO MEDIDAS\n"
          "     volume medir ESCALA BANCO MEDIDAS [--etapa cargas|quadros] [--capturas PASTA]\n"
          "     volume arquivos BANCO PASTA\n"
          "     volume processo ESCALA CHAVE MEDIDAS [--vezes N] [--saida ARQUIVO] -- COMANDO...\n"
          "     volume relatorio MEDIDAS RESULTADO.json\n"
          "     volume conferir MEDIDAS LIMITES\n",
          stderr);
}

int main(int argc, char **argv)
{
    // O SQLite é compilado com SQLITE_OMIT_AUTOINIT (db_open o inicializa; as consultas de apoio
    // vêm depois dele).
    Arena *arena = arena_create(0);
    int rc = 2;
    if (argc == 5 && strcmp(argv[1], "gerar") == 0) {
        rc = vol_cmd_gerar(arena, argv[2], argv[3], argv[4]);
    } else if (argc >= 5 && argc % 2 == 1 && strcmp(argv[1], "medir") == 0) {
        const char *stage = nullptr;
        const char *shots = nullptr;
        bool known = true;
        for (int i = 5; i + 1 < argc; i += 2) {
            if (strcmp(argv[i], "--etapa") == 0) {
                stage = argv[i + 1];
            } else if (strcmp(argv[i], "--capturas") == 0) {
                shots = argv[i + 1];
            } else {
                known = false;
            }
        }
        rc = known ? vol_cmd_medir(arena, argv[2], argv[3], argv[4], stage, shots) : 2;
    } else if (argc == 4 && strcmp(argv[1], "arquivos") == 0) {
        rc = vol_cmd_arquivos(arena, argv[2], argv[3]);
    } else if (argc >= 7 && strcmp(argv[1], "processo") == 0) {
        rc = vol_cmd_processo(arena, argc, argv);
    } else if (argc == 4 && strcmp(argv[1], "relatorio") == 0) {
        rc = vol_cmd_relatorio(arena, argv[2], argv[3]);
    } else if (argc == 4 && strcmp(argv[1], "conferir") == 0) {
        rc = vol_cmd_conferir(arena, argv[2], argv[3]);
    }
    if (rc == 2) {
        vol_usage();
    }
    arena_destroy(arena);
    return rc;
}
