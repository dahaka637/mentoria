// passeio.c — o passeio aleatório pela interface (./build.sh passeio; docs/arquitetura.md,
// "Passeio aleatório"). Um usuário sorteado usa o app inteiro, em processo e sem janela, sobre um
// banco de verdade: os testes de interface conferem os gestos que alguém imaginou, e o passeio acha
// os outros (em 23/11, o dono achou usando o app um ASSERT que passou por mais de 30 mil
// verificações: abrir o bloco de um dia futuro com uma meta).
//
// Cada ação (clicar, arrastar, rolar, teclar, digitar e compor texto, colar, trocar de tela,
// redimensionar, mudar a escala e o tema, perder o foco, avançar o tempo e o dia, responder à rede,
// ao "abrir" e ao seletor de arquivo, e gravar no banco por outra conexão, como um agente: marcar,
// reescrever uma questão ou uma discursiva, corrigir uma resposta, trocar o edital e voltar) vira
// uma linha legível do registro, gravada antes de acontecer. Os cliques caem, na maior parte, nos
// alvos interativos do último quadro (ui_targets). Um ASSERT ou um erro dos verificadores de
// memória do build de debug encerra o processo com o passo e o registro, que `repetir` refaz
// sozinho e scripts/reduzir_passeio.py encolhe. No fim, o banco é conferido (quick_check e as
// chaves estrangeiras) e sai o relatório: as telas, os alvos alcançados, os quadros mais lentos e a
// memória. Cada quadro coleta a árvore semântica (ui.h, "Semântica"): um alvo do Tab sem papel ou
// um controle sem nome entra no relatório e faz a rodada falhar.
//
// Uso:
//   passeio rodar BANCO PASSOS SEMENTE REGISTRO [AAAA-MM-DD]
//   passeio repetir BANCO REGISTRO
//   passeio gerar BANCO   (o banco do gerador do volume na escala mínima)
// O banco é usado como está (o build.sh passa uma cópia): o app e as mudanças de fora gravam nele.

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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

#define PAS_MAX_WIDTH  3840
#define PAS_MAX_HEIGHT 2160
#define PAS_TARGETS    4096u
#define PAS_PENDING    64u
#define PAS_EVENTS     8u
#define PAS_SLOW       8u
#define PAS_SEEN       65536u // alvos distintos lembrados (o relatório); potência de 2
#define PAS_FRAME_US   16667u
#define PAS_GAPS       48u // lacunas da árvore semântica guardadas para o relatório

// ---- As ações ---------------------------------------------------------------------------------

typedef enum Pas_Kind : u8 {
    PAS_MOVER,    // x y
    PAS_CLIQUE,   // x y botão (0 esquerdo, 1 direito, 2 meio, 3 voltar, 4 avançar)
    PAS_DUPLO,    // x y
    PAS_TRIPLO,   // x y
    PAS_ARRASTAR, // x1 y1 x2 y2
    PAS_ROLAR,    // x y linhas (> 0 para cima)
    PAS_TECLA,    // tecla (PAS_KEYS) mods
    PAS_TEXTO,    // texto (PAS_TEXTS) composição (1: passa pelo IME antes)
    PAS_COLAR,    // texto (PAS_TEXTS)
    PAS_TELA,     // tela
    PAS_JANELA,   // largura altura (px)
    PAS_ESCALA,   // centésimos
    PAS_TEMA,     // escolha (0 sistema, 1 claro, 2 escuro) sistema escuro (0/1)
    PAS_FOCO,     // 0 perde, 1 volta
    PAS_TEMPO,    // milissegundos
    PAS_DIA,      // dias
    PAS_REDE,     // pedido (índice) resposta (PAS_ANSWERS)
    PAS_ABRIR,    // resposta (uma das que o sistema dá ao alvo: link ou arquivo)
    PAS_ARQUIVO,  // resposta (0 escolheu o PDF, 1 cancelou, 2 falhou, 3 um caminho que não existe)
    PAS_MUDANCA,  // tipo (Pas_Change) índice
    PAS_KIND_COUNT
} Pas_Kind;

static const char *const PAS_NAMES[PAS_KIND_COUNT] = {
    "mover", "clique", "duplo", "triplo", "arrastar", "rolar",   "tecla",
    "texto", "colar",  "tela",  "janela", "escala",   "tema",    "foco",
    "tempo", "dia",    "rede",  "abrir",  "arquivo",  "mudanca",
};

// Os pesos do sorteio, por tipo (o resto vem dos alvos e do estado).
static const u32 PAS_WEIGHTS[PAS_KIND_COUNT] = {
    8, 30, 2, 1, 3, 12, 22, 5, 2, 5, 1, 1, 1, 1, 3, 1, 3, 1, 1, 2,
};

typedef struct Pas_Action {
    Pas_Kind kind;
    i32 a, b, c, d;
} Pas_Action;

typedef struct Pas_Key {
    const char *name;
    Key key;
    char text; // o caractere que a tecla digita sem Ctrl nem Alt (0 = nenhum)
} Pas_Key;

static const Pas_Key PAS_KEYS[] = {
    {"tab", KEY_TAB, 0},
    {"enter", KEY_ENTER, 0},
    {"esc", KEY_ESCAPE, 0},
    {"espaco", KEY_SPACE, ' '},
    {"esquerda", KEY_LEFT, 0},
    {"direita", KEY_RIGHT, 0},
    {"cima", KEY_UP, 0},
    {"baixo", KEY_DOWN, 0},
    {"home", KEY_HOME, 0},
    {"end", KEY_END, 0},
    {"pgup", KEY_PAGE_UP, 0},
    {"pgdn", KEY_PAGE_DOWN, 0},
    {"backspace", KEY_BACKSPACE, 0},
    {"delete", KEY_DELETE, 0},
    {"f12", KEY_F12, 0},
    {"a", KEY_A, 'a'},
    {"b", KEY_B, 'b'},
    {"c", KEY_C, 'c'},
    {"d", KEY_D, 'd'},
    {"e", KEY_E, 'e'},
    {"f", KEY_F, 'f'},
    {"m", KEY_M, 'm'},
    {"n", KEY_N, 'n'},
    {"p", KEY_P, 'p'},
    {"r", KEY_R, 'r'},
    {"s", KEY_S, 's'},
    {"t", KEY_T, 't'},
    {"v", KEY_V, 'v'},
    {"x", KEY_X, 'x'},
    {"z", KEY_Z, 'z'},
    {"1", KEY_DIGIT_1, '1'},
    {"2", KEY_DIGIT_2, '2'},
    {"3", KEY_DIGIT_3, '3'},
    {"4", KEY_DIGIT_4, '4'},
    {"5", KEY_DIGIT_5, '5'},
    {"menos", KEY_MINUS, '-'},
    {"igual", KEY_EQUALS, '='},
    {"mais", KEY_PLUS, '+'},
};

static const u32 PAS_MODS[] = {0, 0, 0, MOD_SHIFT, MOD_CTRL, MOD_CTRL | MOD_SHIFT, MOD_ALT};

// O que se digita e cola: palavras do estudo, acentos e composições, símbolos, emoji, escrita da
// direita para a esquerda, espaços de largura zero, um link, um caminho, vazio e longo.
static const char *const PAS_TEXTS[] = {
    "crase",
    "Licitação",
    "ção ãõ ü",
    "e\xCC\x81",
    "📚✅🔥",
    "שלום עולם",
    "a\u200Bb", // um espaço de largura zero no meio
    "1234",
    "%s %n %%",
    "https://www.youtube.com/watch?v=6V80zKVejHU",
    "/home/dono/Estudo/Lei 14.133.pdf",
    "   ",
    "",
    "\t",
    "linha 1\nlinha 2",
    ("Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut "
     "labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud exercitation ullamco "
     "laboris nisi ut aliquip ex ea commodo consequat. Duis aute irure dolor in reprehenderit in "
     "voluptate velit esse cillum dolore eu fugiat nulla pariatur."),
};

// As respostas da rede: a certa (o JSON do oEmbed ou a miniatura, conforme o pedido), um 404, um
// corpo que não é o pedido, vazio, e as falhas sem resposta.
typedef enum Pas_Answer : u8 {
    PAS_ANSWER_OK,
    PAS_ANSWER_404,
    PAS_ANSWER_OUTRO,
    PAS_ANSWER_VAZIO,
    PAS_ANSWER_SEM_REDE,
    PAS_ANSWER_TEMPO,
    PAS_ANSWER_GRANDE,
    PAS_ANSWER_COUNT
} Pas_Answer;

// As gravações de fora (`mudanca`), na ordem do tipo.
typedef enum Pas_Change : u8 {
    PAS_CHANGE_STUDIED,    // um material estudado (ou não)
    PAS_CHANGE_FAVORITE,   // uma nota favorita (ou não)
    PAS_CHANGE_REVIEWED,   // uma nota revisada
    PAS_CHANGE_QUESTION,   // uma questão reescrita (o enunciado), com a bateria talvez aberta
    PAS_CHANGE_DISCURSIVE, // uma discursiva reescrita, com o dono talvez escrevendo
    PAS_CHANGE_CORRECTION, // a correção de uma resposta discursiva
    PAS_CHANGE_CARGO,      // o edital trocado pela ferramenta e devolvido dois quadros depois
    PAS_CHANGE_COUNT
} Pas_Change;

// Os arquivos que o "agente" reimporta (mudados por SQL a cada vez) e o edital do segundo cargo.
#define PAS_QUESTIONS_FILE   "tests/dados/questoes-treino.json"
#define PAS_DISCURSIVES_FILE "tests/dados/discursivas-exemplo.json"
#define PAS_EDITAL_FILE      "dados/editais/concordia-2026-analista-gestao-administrativa.json"

// ---- O estado ---------------------------------------------------------------------------------

typedef struct Pas_Pending {
    u64 id;
    bool oembed; // o JSON do YouTube (senão, uma imagem)
} Pas_Pending;

typedef struct Pas_Gap {
    UI_Id id;
    App_Screen screen;
    Rect rect;
    bool unnamed; // um controle sem nome (senão, um alvo do Tab sem papel)
    UI_Role role;
    u64 step;
    Pas_Action action;
    char parent[96]; // o nome do pai semântico (onde está), cortado
} Pas_Gap;

typedef struct Pas_Slow {
    f64 ms;
    u64 step;
    Pas_Action action;
} Pas_Slow;

typedef struct Pas {
    Arena *arena;
    App *app;
    Db *db;
    Db *other; // a conexão de fora (as gravações de um agente)
    Str8 path;
    u32 *pixels;
    Bitmap target;
    R_Canvas canvas;
    Input input;
    InputEvent events[PAS_EVENTS];
    u32 event_count;
    u64 time_us;
    App_DateTime local;
    f32 scale;
    bool dark;
    App_FrameOutput output;
    // Os pedidos ao sistema ainda sem resposta e as respostas do próximo quadro.
    Pas_Pending pending[PAS_PENDING];
    u32 pending_count;
    App_FetchResult fetched[PAS_PENDING];
    u32 fetched_count;
    u64 open_id;
    bool open_web; // o pedido é de um link http(s) (senão, um arquivo local)
    App_OpenResult opened;
    u64 file_id;
    App_FileResult chosen;
    bool changed;
    // As gravações de fora: os arquivos reimportados e quantas o banco aceitou ou recusou.
    Str8 questions_file;
    Str8 discursives_file;
    u64 change_ok;
    u64 change_refused;
    // Os corpos das respostas (tests/dados/rede) e o PDF do seletor.
    Str8 oembed;
    Str8 image;
    Str8 pdf;
    UI_Target targets[PAS_TARGETS];
    u32 target_count;
    // O registro e o relatório.
    FILE *log;
    u64 step;
    Pas_Action current;
    u64 frames;
    f64 frame_ms;
    u64 screen_frames[APP_SCREEN_COUNT];
    u64 kind_count[PAS_KIND_COUNT];
    UI_Id seen[PAS_SEEN];
    u32 seen_count;
    Pas_Slow slow[PAS_SLOW];
    // A árvore semântica de cada quadro (ui.h, "Semântica"): os alvos do Tab sem papel e os
    // controles sem nome, distintos pelo id, com a tela e a ação que os mostrou.
    Pas_Gap gaps[PAS_GAPS];
    u32 gap_count;
    u64 gap_total; // distintos, inclusive os que não couberam
} Pas;

static Pas *pas_global; // o do gancho fatal

static f64 pas_now_ms(void) { return vol_seconds() * 1e3; }

static void pas_die(const char *message)
{
    fprintf(stderr, "passeio: %s\n", message);
    exit(1);
}

static void pas_line(char *out, u64 size, Pas_Action action)
{
    (void) snprintf(out, size, "%s %d %d %d %d", PAS_NAMES[action.kind], action.a, action.b,
                    action.c, action.d);
}

// O gancho do ASSERT e de base_fatal: o passo e a ação, com o registro já gravado.
static void pas_fatal_hook(const char *message)
{
    (void) message;
    if (pas_global != nullptr) {
        char line[128];
        pas_line(line, sizeof line, pas_global->current);
        fprintf(stderr, "passeio: falha no passo %llu (%s)\n",
                (unsigned long long) pas_global->step, line);
        if (pas_global->log != nullptr) {
            fflush(pas_global->log);
        }
    }
}

// ---- As datas ---------------------------------------------------------------------------------

// `local` andando `minutes` minutos (para a frente).
static App_DateTime pas_add_minutes(App_DateTime local, i64 minutes)
{
    i64 total = (i64) local.hour * 60 + local.minute + minutes;
    i64 days = app_date_days(local) + total / 1440;
    App_DateTime out = app_date_from_days(days);
    out.hour = (i32) ((total % 1440) / 60);
    out.minute = (i32) (total % 60);
    out.second = local.second;
    return out;
}

// ---- O quadro ---------------------------------------------------------------------------------

static void pas_push(Pas *p, InputEvent event)
{
    if (p->event_count < PAS_EVENTS) {
        p->events[p->event_count++] = event;
    }
}

// Um alvo novo visto (o relatório conta os alvos distintos que o passeio alcançou).
static void pas_see(Pas *p, UI_Id id)
{
    if (id == 0 || p->seen_count >= PAS_SEEN / 2u) {
        return;
    }
    u32 slot = (u32) (id & (PAS_SEEN - 1u));
    while (p->seen[slot] != 0 && p->seen[slot] != id) {
        slot = (slot + 1u) & (PAS_SEEN - 1u);
    }
    if (p->seen[slot] == 0) {
        p->seen[slot] = id;
        p->seen_count++;
    }
}

static bool pas_control(UI_Role role)
{
    return role == UI_ROLE_BUTTON || role == UI_ROLE_CHECKBOX || role == UI_ROLE_SWITCH ||
           role == UI_ROLE_RADIO || role == UI_ROLE_TEXTBOX || role == UI_ROLE_COMBOBOX ||
           role == UI_ROLE_OPTION || role == UI_ROLE_TAB || role == UI_ROLE_LINK ||
           role == UI_ROLE_MENUITEM;
}

static void pas_gap(Pas *p, UI_Id id, Rect rect, bool unnamed, UI_Role role, Str8 parent)
{
    for (u32 i = 0; i < p->gap_count; i++) {
        if (p->gaps[i].id == id && p->gaps[i].unnamed == unnamed) {
            return;
        }
    }
    p->gap_total++;
    if (p->gap_total == 1) {
        // A primeira: a árvore semântica inteira do quadro (um nó sem tamanho nem pai só se acha
        // pelos vizinhos dele).
        TempArena scratch = scratch_begin(nullptr, 0);
        Str8 tree = ui_access_dump(p->app->ui, scratch.arena);
        fprintf(stderr,
                "passeio: a árvore semântica do quadro da primeira lacuna (passo %llu):\n%.*s\n",
                (unsigned long long) p->step, (int) tree.len, (const char *) tree.data);
        scratch_end(scratch);
    }
    if (p->gap_count < PAS_GAPS) {
        p->gaps[p->gap_count++] = (Pas_Gap) {.id = id,
                                             .screen = p->app->state.screen,
                                             .rect = rect,
                                             .unnamed = unnamed,
                                             .role = role,
                                             .step = p->step,
                                             .action = p->current};
        Pas_Gap *g = &p->gaps[p->gap_count - 1u];
        u64 n = MIN(parent.len, sizeof g->parent - 1u);
        if (n > 0) {
            memcpy(g->parent, parent.data, n);
        }
        g->parent[n] = '\0';
    }
}

// Os alvos do Tab do quadro que ninguém anotou e os controles sem nome.
static void pas_semantic_check(Pas *p)
{
    const UI_AccessNode *nodes = nullptr;
    u32 count = ui_access(p->app->ui, &nodes);
    TempArena scratch = scratch_begin(nullptr, 0);
    u32 capacity = 64;
    while (capacity < 2u * count) {
        capacity *= 2u;
    }
    UI_Id *set = PUSH_ARRAY(scratch.arena, UI_Id, capacity); // os ids com papel
    for (u32 i = 0; i < count; i++) {
        if (pas_control(nodes[i].role) && nodes[i].name.len == 0) {
            Str8 parent = nodes[i].parent != UINT32_MAX ? nodes[nodes[i].parent].name : (Str8) {0};
            pas_gap(p, nodes[i].id, nodes[i].rect, true, nodes[i].role, parent);
        }
        if (nodes[i].id == 0 || nodes[i].role == UI_ROLE_TEXT) {
            continue;
        }
        u32 slot = (u32) (nodes[i].id & (capacity - 1u));
        while (set[slot] != 0 && set[slot] != nodes[i].id) {
            slot = (slot + 1u) & (capacity - 1u);
        }
        set[slot] = nodes[i].id;
    }
    for (u32 i = 0; i < p->target_count; i++) {
        const UI_Target *target = &p->targets[i];
        if ((target->flags & UI_NODE_FOCUSABLE) == 0) {
            continue;
        }
        u32 slot = (u32) (target->id & (capacity - 1u));
        while (set[slot] != 0 && set[slot] != target->id) {
            slot = (slot + 1u) & (capacity - 1u);
        }
        if (set[slot] != target->id) {
            pas_gap(p, target->id, target->rect, false, UI_ROLE_NONE, (Str8) {0});
        }
    }
    scratch_end(scratch);
}

static void pas_frame(Pas *p)
{
    p->input.events = p->events;
    p->input.event_count = p->event_count;
    App_FrameInput in = {
        .input = &p->input,
        .display_scale = p->scale,
        .system_dark = p->dark,
        .time_us = p->time_us,
        .local = p->local,
        .canvas = &p->canvas,
        .fetched = p->fetched,
        .fetched_count = p->fetched_count,
        .opened = p->opened,
        .chosen = p->chosen,
        .db_watched = true,
        .db_changed = p->changed,
        .semantics = true,
    };
    f64 started = pas_now_ms();
    app_frame(p->app, &in, p->target, &p->output);
    f64 ms = pas_now_ms() - started;
    p->event_count = 0;
    p->fetched_count = 0;
    p->opened = (App_OpenResult) {0};
    p->chosen = (App_FileResult) {0};
    p->changed = false;
    p->time_us += PAS_FRAME_US;
    p->frames++;
    p->frame_ms += ms;
    p->screen_frames[p->app->state.screen]++;
    // Os mais lentos, com a ação que os causou.
    u32 low = 0;
    for (u32 i = 1; i < PAS_SLOW; i++) {
        low = p->slow[i].ms < p->slow[low].ms ? i : low;
    }
    if (ms > p->slow[low].ms) {
        p->slow[low] = (Pas_Slow) {.ms = ms, .step = p->step, .action = p->current};
    }
    // Os pedidos deste quadro: a resposta vem numa ação `rede`, `abrir` ou `arquivo`.
    for (u32 i = 0; i < p->output.fetch_count && p->pending_count < PAS_PENDING; i++) {
        Str8 url = p->output.fetches[i].url;
        p->pending[p->pending_count++] = (Pas_Pending) {
            .id = p->output.fetches[i].id,
            .oembed = str8_find(url, S8("oembed"), 0) < url.len,
        };
    }
    if (p->output.open.id != 0) {
        p->open_id = p->output.open.id;
        p->open_web = str8_starts_with(p->output.open.target, S8("http"));
    }
    if (p->output.choose_file.id != 0) {
        p->file_id = p->output.choose_file.id;
    }
    p->target_count = MIN(ui_targets(p->app->ui, p->targets, PAS_TARGETS), PAS_TARGETS);
    pas_semantic_check(p);
}

// O quadro da ação e os que a animação dela pede logo depois (até três).
static void pas_settle(Pas *p)
{
    pas_frame(p);
    for (u32 i = 0; i < 3 && p->output.animating; i++) {
        pas_frame(p);
    }
}

// ---- Aplicar uma ação -------------------------------------------------------------------------

static V2 pas_point(i32 x, i32 y) { return v2((f32) x, (f32) y); }

static void pas_mouse(Pas *p, InputEventKind kind, V2 at, MouseButton button)
{
    p->input.mouse_position = at;
    p->input.mouse_inside = true;
    if (kind == INPUT_EVENT_MOUSE_DOWN) {
        p->input.mouse_buttons |= 1u << button;
    } else if (kind == INPUT_EVENT_MOUSE_UP) {
        p->input.mouse_buttons &= ~(1u << button);
    }
    pas_push(p,
             (InputEvent) {.kind = kind, .button = button, .position = at, .mods = p->input.mods});
}

static void pas_click(Pas *p, V2 at, MouseButton button)
{
    pas_mouse(p, INPUT_EVENT_MOUSE_MOVE, at, button);
    pas_mouse(p, INPUT_EVENT_MOUSE_DOWN, at, button);
    pas_frame(p);
    pas_mouse(p, INPUT_EVENT_MOUSE_UP, at, button);
}

// A resposta `answer` ao pedido de rede `pending`.
static void pas_answer(Pas *p, Pas_Pending pending, Pas_Answer answer)
{
    App_FetchResult *r = &p->fetched[p->fetched_count++];
    *r = (App_FetchResult) {.id = pending.id, .status = APP_FETCH_OK, .http_status = 200};
    switch (answer) {
    case PAS_ANSWER_OK:
        r->body = pending.oembed ? p->oembed : p->image;
        break;
    case PAS_ANSWER_404:
        r->http_status = 404;
        break;
    case PAS_ANSWER_OUTRO:
        r->body = pending.oembed ? p->image : p->oembed; // o JSON no lugar da imagem e vice-versa
        break;
    case PAS_ANSWER_VAZIO:
        break;
    case PAS_ANSWER_SEM_REDE:
        r->status = APP_FETCH_OFFLINE;
        break;
    case PAS_ANSWER_TEMPO:
        r->status = APP_FETCH_TIMEOUT;
        break;
    case PAS_ANSWER_GRANDE:
    case PAS_ANSWER_COUNT:
        r->status = APP_FETCH_TOO_LARGE;
        break;
    }
}

// A `index`-ésima chave (em volta) de `sql`, na arena; vazia se não há.
static Str8 pas_key(Pas *p, const char *sql, i32 index)
{
    Str8 error = {0};
    i64 count = 0;
    Str8 count_sql = str8_fmt(p->arena, "SELECT count(*) FROM (%s)", sql);
    if (!db_query_i64(p->other->conn, p->arena, str8_to_cstr(p->arena, count_sql), "passeio",
                      &count, &error) ||
        count <= 0) {
        return (Str8) {0};
    }
    sqlite3_stmt *stmt =
        db_prepare(p->other->conn, p->arena,
                   str8_to_cstr(p->arena, str8_fmt(p->arena, "%s LIMIT 1 OFFSET %lld", sql,
                                                   (long long) (index % count))),
                   "passeio", &error);
    Str8 key = {0};
    if (stmt != nullptr && sqlite3_step(stmt) == SQLITE_ROW) {
        key = str8_copy(p->arena, db_column_view(stmt, 0));
    }
    sqlite3_finalize(stmt);
    return key;
}

// O texto de `sql` (?1 e ?2 ligados a `a` e `b`, ?3 a `n`) na conexão de fora; vazio se não há.
static Str8 pas_text(Pas *p, const char *sql, Str8 a, Str8 b, i64 n)
{
    Str8 error = {0};
    sqlite3_stmt *stmt = db_prepare(p->other->conn, p->arena, sql, "passeio", &error);
    if (stmt == nullptr) {
        pas_die(str8_to_cstr(p->arena, error));
    }
    int params = sqlite3_bind_parameter_count(stmt);
    if (params >= 1) {
        db_bind_text(stmt, 1, a);
    }
    if (params >= 2) {
        db_bind_text(stmt, 2, b);
    }
    if (params >= 3) {
        sqlite3_bind_int64(stmt, 3, n);
    }
    Str8 out = {0};
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        out = str8_copy(p->arena, db_column_view(stmt, 0));
    }
    sqlite3_finalize(stmt);
    return out;
}

// O arquivo do agente com o lote escrito agora e o enunciado do objeto `index` (em volta) de
// `list` com ou sem " (revista)", pela paridade: metade das vezes, uma versão nova.
static Str8 pas_rewrite(Pas *p, Str8 file, const char *list, Str8 now, i32 index)
{
    Str8 sql = str8_fmt(p->arena,
                        "SELECT json_set(?1, '$.lote.escrito_em', ?2, "
                        "'$.%s[' || (?3 %% json_array_length(?1, '$.%s')) || '].enunciado', "
                        "json_extract(?1, '$.%s[' || (?3 %% json_array_length(?1, '$.%s')) "
                        "|| '].enunciado') || iif(?3 %% 2 = 1, ' (revista)', ''))",
                        list, list, list, list);
    return pas_text(p, str8_to_cstr(p->arena, sql), file, now, index);
}

// Uma gravação de fora, como a de um agente pela ferramenta: a próxima conferência do app a vê.
// Uma recusa (a nota que não tem a versão 1, o banco ocupado, o arquivo velho) é resposta válida
// do banco: o passeio segue, como o agente seguiria, e o relatório conta as duas.
static void pas_change(Pas *p, i32 kind, i32 index)
{
    Str8 error = {0};
    Str8 now = str8_fmt(p->arena, "%04d-%02d-%02d %02d:%02d:00", p->local.year, p->local.month,
                        p->local.day, p->local.hour, p->local.minute);
    bool ok = true;
    switch ((Pas_Change) (((kind % PAS_CHANGE_COUNT) + PAS_CHANGE_COUNT) % PAS_CHANGE_COUNT)) {
    case PAS_CHANGE_STUDIED: {
        Str8 key = pas_key(p,
                           "SELECT m.chave FROM material AS m WHERE m.excluido_em IS NULL "
                           "ORDER BY m.chave",
                           index);
        if (key.len > 0) {
            bool studied =
                pas_text(p, "SELECT 1 FROM material_feito WHERE material = ?1", key, (Str8) {0}, 0)
                    .len > 0;
            ok = db_set_material_studied(p->other, p->arena, key, !studied, now, &error);
        }
    } break;
    case PAS_CHANGE_FAVORITE: {
        Str8 key =
            pas_key(p, "SELECT chave FROM nota WHERE excluido_em IS NULL ORDER BY chave", index);
        if (key.len > 0) {
            ok = db_set_note_favorite(p->other, p->arena, key, index % 2 == 0, now, &error);
        }
    } break;
    case PAS_CHANGE_REVIEWED: {
        Str8 key =
            pas_key(p, "SELECT chave FROM nota WHERE excluido_em IS NULL ORDER BY chave", index);
        if (key.len > 0) {
            i64 review = 0;
            ok = db_mark_note_reviewed(p->other, p->arena, key, 1, now, &review, &error);
        }
    } break;
    case PAS_CHANGE_QUESTION:
        ok = db_import_questoes(p->other, p->arena,
                                pas_rewrite(p, p->questions_file, "questoes", now, index), now,
                                nullptr, &error);
        break;
    case PAS_CHANGE_DISCURSIVE:
        ok = db_import_discursivas(p->other, p->arena,
                                   pas_rewrite(p, p->discursives_file, "discursivas", now, index),
                                   now, nullptr, &error);
        break;
    case PAS_CHANGE_CORRECTION: {
        // Uma resposta longa (a curta, o app confere), corrigida com a metade de cada critério e
        // um apontamento na primeira palavra; a resposta já corrigida ganha a correção nova.
        Str8 file = pas_text(
            p,
            "WITH r AS (SELECT r.id, r.discursiva, "
            "substr(ltrim(r.texto), 1, instr(ltrim(r.texto) || ' ', ' ') - 1) AS palavra, "
            "coalesce((SELECT sum(c.pontos) FROM discursiva_criterio AS c "
            "WHERE c.discursiva = r.discursiva), 1000) AS pontos "
            "FROM discursiva_resposta AS r JOIN discursiva AS d ON d.chave = r.discursiva "
            "WHERE d.tipo <> 'curta') "
            "SELECT json_object('formato', 'concurseiro-correcoes', 'versao', 1, "
            "'autor', 'codex', 'correcoes', json_array(json_object("
            "'resposta', r.id, 'nota', round(r.pontos / 200.0, 2), 'nota_max', r.pontos / 100.0, "
            "'resumo', 'A correção do passeio.', "
            "'criterios', (SELECT json_group_array(json_object('nome', c.nome, "
            "'nota', round(c.pontos / 200.0, 2), 'max', c.pontos / 100.0)) "
            "FROM discursiva_criterio AS c WHERE c.discursiva = r.discursiva), "
            "'apontamentos', iif(r.palavra = '', json('[]'), json_array(json_object('numero', 1, "
            "'tipo', 'atencao', 'trecho', r.palavra, 'titulo', 'Do passeio'))), "
            "'documento', 'Veja o [apontamento 1](#apontamento-1).'))) "
            "FROM r ORDER BY r.id LIMIT 1 OFFSET (?3 % max(1, (SELECT count(*) FROM r)))",
            (Str8) {0}, (Str8) {0}, index);
        if (file.len > 0) {
            ok = db_import_correcoes(p->other, p->arena, file, now, nullptr, &error);
        }
    } break;
    case PAS_CHANGE_CARGO: {
        // A troca pela ferramenta (`edital ativar`) e a volta: o app relê o edital nas duas.
        Str8 active = pas_key(p, "SELECT valor FROM configuracao WHERE chave = 'cargo_ativo'", 0);
        Str8 other = pas_key(p,
                             "SELECT chave FROM cargo WHERE chave IS NOT "
                             "(SELECT valor FROM configuracao WHERE chave = 'cargo_ativo') "
                             "ORDER BY chave",
                             index);
        if (active.len > 0 && other.len > 0) {
            ok = db_set_active_cargo(p->other, p->arena, other, &error);
            if (ok) {
                p->changed = true;
                pas_frame(p);
                pas_frame(p);
                ok = db_set_active_cargo(p->other, p->arena, active, &error);
            }
        }
    } break;
    case PAS_CHANGE_COUNT:
        break;
    }
    if (ok) {
        p->change_ok++;
    } else {
        p->change_refused++;
    }
    p->changed = true;
}

static void pas_apply(Pas *p, Pas_Action x)
{
    p->current = x;
    p->kind_count[x.kind]++;
    MouseButton buttons[] = {MOUSE_BUTTON_LEFT, MOUSE_BUTTON_RIGHT, MOUSE_BUTTON_MIDDLE,
                             MOUSE_BUTTON_BACK, MOUSE_BUTTON_FORWARD};
    switch (x.kind) {
    case PAS_MOVER:
        pas_mouse(p, INPUT_EVENT_MOUSE_MOVE, pas_point(x.a, x.b), MOUSE_BUTTON_LEFT);
        break;
    case PAS_CLIQUE:
        pas_click(p, pas_point(x.a, x.b), buttons[((x.c % 5) + 5) % 5]);
        break;
    case PAS_DUPLO:
    case PAS_TRIPLO:
        for (i32 i = 0; i < (x.kind == PAS_DUPLO ? 2 : 3); i++) {
            pas_click(p, pas_point(x.a, x.b), MOUSE_BUTTON_LEFT);
            pas_frame(p);
        }
        break;
    case PAS_ARRASTAR:
        pas_mouse(p, INPUT_EVENT_MOUSE_MOVE, pas_point(x.a, x.b), MOUSE_BUTTON_LEFT);
        pas_mouse(p, INPUT_EVENT_MOUSE_DOWN, pas_point(x.a, x.b), MOUSE_BUTTON_LEFT);
        pas_frame(p);
        pas_mouse(p, INPUT_EVENT_MOUSE_MOVE, pas_point((x.a + x.c) / 2, (x.b + x.d) / 2),
                  MOUSE_BUTTON_LEFT);
        pas_frame(p);
        pas_mouse(p, INPUT_EVENT_MOUSE_MOVE, pas_point(x.c, x.d), MOUSE_BUTTON_LEFT);
        pas_frame(p);
        pas_mouse(p, INPUT_EVENT_MOUSE_UP, pas_point(x.c, x.d), MOUSE_BUTTON_LEFT);
        break;
    case PAS_ROLAR:
        pas_mouse(p, INPUT_EVENT_MOUSE_MOVE, pas_point(x.a, x.b), MOUSE_BUTTON_LEFT);
        pas_push(p, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                  .position = pas_point(x.a, x.b),
                                  .wheel = {0.0f, (f32) x.c},
                                  .mods = p->input.mods});
        break;
    case PAS_TECLA: {
        const Pas_Key *k =
            &PAS_KEYS[((x.a % (i32) ARRAY_COUNT(PAS_KEYS)) + (i32) ARRAY_COUNT(PAS_KEYS)) %
                      (i32) ARRAY_COUNT(PAS_KEYS)];
        u32 mods = (u32) x.b & (MOD_SHIFT | MOD_CTRL | MOD_ALT);
        p->input.mods = mods;
        pas_push(p, (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = k->key, .mods = mods});
        if (k->text != 0 && (mods & (MOD_CTRL | MOD_ALT)) == 0) {
            static char typed[2];
            typed[0] = (mods & MOD_SHIFT) != 0 && k->text >= 'a' && k->text <= 'z'
                           ? (char) (k->text - 32)
                           : k->text;
            pas_push(p,
                     (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = str8((const u8 *) typed, 1)});
        }
        pas_push(p, (InputEvent) {.kind = INPUT_EVENT_KEY_UP, .key = k->key, .mods = mods});
        p->input.mods = 0;
    } break;
    case PAS_TEXTO:
    case PAS_COLAR: {
        Str8 text = str8_cstr(
            PAS_TEXTS[((x.a % (i32) ARRAY_COUNT(PAS_TEXTS)) + (i32) ARRAY_COUNT(PAS_TEXTS)) %
                      (i32) ARRAY_COUNT(PAS_TEXTS)]);
        if (x.kind == PAS_COLAR) {
            pas_push(p, (InputEvent) {.kind = INPUT_EVENT_PASTE, .text = text});
        } else {
            if (x.b != 0) { // a composição do IME antes do texto pronto
                pas_push(p, (InputEvent) {.kind = INPUT_EVENT_TEXT_EDITING, .text = text});
                pas_frame(p);
                pas_push(p, (InputEvent) {.kind = INPUT_EVENT_TEXT_EDITING});
            }
            pas_push(p, (InputEvent) {.kind = INPUT_EVENT_TEXT, .text = text});
        }
    } break;
    case PAS_TELA:
        app_set_screen(p->app, (App_Screen) (((x.a % APP_SCREEN_COUNT) + APP_SCREEN_COUNT) %
                                             APP_SCREEN_COUNT));
        break;
    case PAS_JANELA:
        p->target.width = CLAMP(x.a, 320, PAS_MAX_WIDTH);
        p->target.height = CLAMP(x.b, 240, PAS_MAX_HEIGHT);
        p->target.stride = p->target.width;
        p->canvas = (R_Canvas) {0};
        break;
    case PAS_ESCALA:
        p->scale = (f32) CLAMP(x.a, 50, 300) / 100.0f;
        break;
    case PAS_TEMA:
        app_set_theme(p->app, (App_ThemeChoice) (((x.a % 3) + 3) % 3));
        p->dark = x.b != 0;
        break;
    case PAS_FOCO:
        if (x.a != 0) {
            pas_push(p, (InputEvent) {.kind = INPUT_EVENT_FOCUS_GAINED});
        } else {
            pas_push(p, (InputEvent) {.kind = INPUT_EVENT_MOUSE_LEAVE});
            p->input.mouse_inside = false;
            p->input.mouse_buttons = 0;
        }
        break;
    case PAS_TEMPO: {
        i64 ms = CLAMP(x.a, 0, 3 * 3600 * 1000);
        p->time_us += (u64) ms * 1000u;
        p->local = pas_add_minutes(p->local, ms / 60000);
    } break;
    case PAS_DIA:
        p->local = pas_add_minutes(p->local, (i64) CLAMP(x.a, 0, 30) * 1440);
        break;
    case PAS_REDE:
        if (p->pending_count > 0 && p->fetched_count < PAS_PENDING) {
            u32 at = (u32) x.a % p->pending_count;
            pas_answer(p, p->pending[at], (Pas_Answer) ((u32) x.b % PAS_ANSWER_COUNT));
            p->pending[at] = p->pending[--p->pending_count];
        }
        break;
    case PAS_ABRIR:
        if (p->open_id != 0) {
            // Só o que o sistema responde de verdade: um link abre ou o sistema recusa; um arquivo
            // pode também não existir ou ser um programa.
            static const App_OpenStatus web[] = {APP_OPEN_OK, APP_OPEN_FAILED};
            static const App_OpenStatus local[] = {APP_OPEN_OK, APP_OPEN_NOT_FOUND,
                                                   APP_OPEN_PROGRAM, APP_OPEN_FAILED};
            App_OpenStatus status = p->open_web ? web[(u32) x.a % ARRAY_COUNT(web)]
                                                : local[(u32) x.a % ARRAY_COUNT(local)];
            p->opened = (App_OpenResult) {.id = p->open_id, .status = status};
            p->open_id = 0;
        }
        break;
    case PAS_ARQUIVO:
        if (p->file_id != 0) {
            static const App_FileStatus statuses[] = {APP_FILE_CHOSEN, APP_FILE_CANCELLED,
                                                      APP_FILE_FAILED, APP_FILE_CHOSEN};
            u32 which = (u32) x.a % 4u;
            p->chosen = (App_FileResult) {
                .id = p->file_id,
                .status = statuses[which],
                .path = which == 0   ? p->pdf
                        : which == 3 ? S8("/caminho/que/nao/existe/edital.pdf")
                                     : (Str8) {0},
            };
            p->file_id = 0;
        }
        break;
    case PAS_MUDANCA:
        pas_change(p, x.a, x.b);
        break;
    case PAS_KIND_COUNT:
        break;
    }
    pas_settle(p);
    for (u32 i = 0; i < p->target_count; i++) {
        if ((p->targets[i].flags & UI_NODE_CLICKABLE) != 0) {
            pas_see(p, p->targets[i].id);
        }
    }
}

// ---- O sorteio --------------------------------------------------------------------------------

static u32 pas_random(u64 *state)
{
    // xorshift64*: rápido, com período 2^64 − 1 e sem dependência de plataforma.
    *state ^= *state >> 12u;
    *state ^= *state << 25u;
    *state ^= *state >> 27u;
    return (u32) ((*state * 2685821657736338717ull) >> 32u);
}

static i32 pas_between(u64 *state, i32 low, i32 high)
{
    return low + (i32) (pas_random(state) % (u32) (high - low + 1));
}

// Um ponto: quase sempre dentro de um alvo interativo do último quadro (um clique esperto); às
// vezes em qualquer lugar da janela.
static V2 pas_pick_point(Pas *p, u64 *state, u32 flags)
{
    if (p->target_count > 0 && pas_random(state) % 100u < 80u) {
        for (u32 tries = 0; tries < 8; tries++) {
            const UI_Target *t = &p->targets[pas_random(state) % p->target_count];
            if ((t->flags & flags) != 0) {
                f32 w = MAX(rect_width(t->rect) - 2.0f, 0.0f);
                f32 h = MAX(rect_height(t->rect) - 2.0f, 0.0f);
                return v2(t->rect.x0 + 1.0f + w * (f32) (pas_random(state) % 1000u) / 1000.0f,
                          t->rect.y0 + 1.0f + h * (f32) (pas_random(state) % 1000u) / 1000.0f);
            }
        }
    }
    return v2((f32) (pas_random(state) % (u32) p->target.width),
              (f32) (pas_random(state) % (u32) p->target.height));
}

static Pas_Action pas_draw(Pas *p, u64 *state)
{
    u32 total = 0;
    for (u32 i = 0; i < PAS_KIND_COUNT; i++) {
        total += PAS_WEIGHTS[i];
    }
    u32 pick = pas_random(state) % total;
    Pas_Kind kind = PAS_MOVER;
    for (u32 i = 0; i < PAS_KIND_COUNT; i++) {
        if (pick < PAS_WEIGHTS[i]) {
            kind = (Pas_Kind) i;
            break;
        }
        pick -= PAS_WEIGHTS[i];
    }
    Pas_Action x = {.kind = kind};
    V2 at = pas_pick_point(p, state, kind == PAS_ROLAR ? UI_NODE_SCROLL_Y : UI_NODE_CLICKABLE);
    switch (kind) {
    case PAS_MOVER:
    case PAS_DUPLO:
    case PAS_TRIPLO:
        x.a = (i32) at.x;
        x.b = (i32) at.y;
        break;
    case PAS_CLIQUE:
        x.a = (i32) at.x;
        x.b = (i32) at.y;
        x.c = pas_random(state) % 10u < 8u ? 0 : pas_between(state, 1, 4);
        break;
    case PAS_ARRASTAR: {
        V2 to = pas_pick_point(p, state, UI_NODE_CLICKABLE);
        x = (Pas_Action) {kind, (i32) at.x, (i32) at.y, (i32) to.x, (i32) to.y};
    } break;
    case PAS_ROLAR:
        x.a = (i32) at.x;
        x.b = (i32) at.y;
        x.c =
            pas_random(state) % 10u < 8u ? pas_between(state, -6, 6) : pas_between(state, -80, 80);
        break;
    case PAS_TECLA:
        x.a = pas_between(state, 0, (i32) ARRAY_COUNT(PAS_KEYS) - 1);
        x.b = (i32) PAS_MODS[pas_random(state) % ARRAY_COUNT(PAS_MODS)];
        break;
    case PAS_TEXTO:
        x.a = pas_between(state, 0, (i32) ARRAY_COUNT(PAS_TEXTS) - 1);
        x.b = pas_random(state) % 4u == 0 ? 1 : 0;
        break;
    case PAS_COLAR:
        x.a = pas_between(state, 0, (i32) ARRAY_COUNT(PAS_TEXTS) - 1);
        break;
    case PAS_TELA:
        x.a = pas_between(state, 0, APP_SCREEN_COUNT - 1);
        break;
    case PAS_JANELA: {
        static const i32 sizes[][2] = {{1920, 1040}, {1280, 720},  {1024, 640},  {800, 600},
                                       {640, 480},   {2560, 1440}, {3840, 2160}, {1440, 900}};
        u32 s = pas_random(state) % ARRAY_COUNT(sizes);
        x.a = sizes[s][0] + pas_between(state, -40, 40);
        x.b = sizes[s][1] + pas_between(state, -40, 40);
    } break;
    case PAS_ESCALA: {
        static const i32 scales[] = {100, 125, 150, 175, 200, 90};
        x.a = scales[pas_random(state) % ARRAY_COUNT(scales)];
    } break;
    case PAS_TEMA:
        x.a = pas_between(state, 0, 2);
        x.b = pas_between(state, 0, 1);
        break;
    case PAS_FOCO:
        x.a = pas_between(state, 0, 1);
        break;
    case PAS_TEMPO: {
        static const i32 spans[] = {50, 300, 1500, 60000, 15 * 60000, 3 * 3600000};
        x.a = spans[pas_random(state) % ARRAY_COUNT(spans)];
    } break;
    case PAS_DIA:
        x.a = pas_between(state, 1, 3);
        break;
    case PAS_REDE:
        x.a = pas_between(state, 0, 63);
        x.b = pas_between(state, 0, PAS_ANSWER_COUNT - 1);
        break;
    case PAS_ABRIR:
        x.a = pas_between(state, 0, 4);
        break;
    case PAS_ARQUIVO:
        x.a = pas_between(state, 0, 3);
        break;
    case PAS_MUDANCA:
        x.a = pas_between(state, 0, PAS_CHANGE_COUNT - 1);
        x.b = pas_between(state, 0, 9999);
        break;
    case PAS_KIND_COUNT:
        break;
    }
    return x;
}

// ---- O começo e o fim -------------------------------------------------------------------------

static Str8 pas_read(Arena *arena, const char *path)
{
    Str8 data = {0};
    Str8 error = {0};
    if (!file_read_all(arena, str8_cstr(path), MB(4), &data, &error)) {
        pas_die(str8_to_cstr(arena, error));
    }
    return data;
}

static Db *pas_open(Arena *arena, Str8 path, Db_Role role)
{
    Str8 error = {0};
    Db_OpenOptions options = {.role = role};
    Db *db = db_open_with(arena, path, &options, nullptr, &error);
    if (db == nullptr) {
        pas_die(str8_to_cstr(arena, error));
    }
    return db;
}

// Um segundo cargo (o edital real com outra chave), se o banco não tem, para a troca de edital,
// a do app e a de fora, ter para onde ir; o edital em estudo continua o de antes.
static void pas_second_cargo(Pas *p)
{
    if (str8_equal(pas_text(p, "SELECT count(*) >= 2 FROM cargo", (Str8) {0}, (Str8) {0}, 0),
                   S8("1"))) {
        return;
    }
    Str8 active = pas_key(p, "SELECT valor FROM configuracao WHERE chave = 'cargo_ativo'", 0);
    Str8 edital = pas_text(p, "SELECT json_set(?1, '$.cargo.chave', 'passeio-outro')",
                           pas_read(p->arena, PAS_EDITAL_FILE), (Str8) {0}, 0);
    Str8 error = {0};
    if (!db_import_edital(p->other, p->arena, edital, nullptr, &error) ||
        (active.len > 0 && !db_set_active_cargo(p->other, p->arena, active, &error))) {
        pas_die(str8_to_cstr(p->arena, error));
    }
}

static void pas_begin(Pas *p, Arena *arena, Str8 path, App_DateTime local)
{
    *p = (Pas) {
        .arena = arena,
        .path = path,
        .time_us = 1000000u,
        .local = local,
        .scale = 1.0f,
        .dark = true,
    };
    pas_global = p;
    base_set_fatal_hook(pas_fatal_hook);
    p->oembed = pas_read(arena, "tests/dados/rede/oembed-5uMooAjtVis.json");
    p->image = pas_read(arena, "tests/dados/rede/mq-5uMooAjtVis.jpg");
    // O PDF que o seletor "escolhe" (o envio de um edital em Configurações), ao lado do banco.
    p->pdf = str8_fmt(arena, "%.*s.pdf", (int) path.len, (const char *) path.data);
    Str8 error = {0};
    if (!file_write_atomic(arena, p->pdf,
                           S8("%PDF-1.4\n1 0 obj << >> endobj\ntrailer << >>\n%%EOF\n"), &error)) {
        pas_die(str8_to_cstr(arena, error));
    }
    p->questions_file = pas_read(arena, PAS_QUESTIONS_FILE);
    p->discursives_file = pas_read(arena, PAS_DISCURSIVES_FILE);
    p->db = pas_open(arena, path, DB_ROLE_APP);
    p->other = pas_open(arena, path, DB_ROLE_TOOL);
    pas_second_cargo(p);
    p->app = app_create(&(App_Config) {.db = p->db});
    if (p->app == nullptr) {
        pas_die("app_create falhou");
    }
    p->pixels = PUSH_ARRAY(arena, u32, (u64) PAS_MAX_WIDTH * PAS_MAX_HEIGHT);
    p->target = (Bitmap) {.pixels = p->pixels, .width = 1600, .height = 1000, .stride = 1600};
    p->input.mouse_position = v2(800.0f, 500.0f);
    p->input.mouse_inside = true;
    pas_settle(p);
}

// O banco conferido e o relatório. Devolve o código de saída.
static int pas_end(Pas *p, f64 started)
{
    app_destroy(p->app);
    int code = 0;
    Str8 error = {0};
    sqlite3_stmt *stmt =
        db_prepare(p->other->conn, p->arena, "PRAGMA quick_check", "passeio", &error);
    if (stmt == nullptr || sqlite3_step(stmt) != SQLITE_ROW ||
        !str8_equal(db_column_view(stmt, 0), S8("ok"))) {
        fprintf(stderr, "passeio: o banco não passou no quick_check\n");
        code = 1;
    }
    sqlite3_finalize(stmt);
    stmt = db_prepare(p->other->conn, p->arena, "PRAGMA foreign_key_check", "passeio", &error);
    if (stmt == nullptr || sqlite3_step(stmt) != SQLITE_DONE) {
        fprintf(stderr, "passeio: o banco tem uma chave estrangeira quebrada\n");
        code = 1;
    }
    sqlite3_finalize(stmt);
    if (p->gap_total > 0) {
        // Um controle que o leitor de tela não leria: o check não deixa passar (ui.h, "Semântica").
        fprintf(stderr, "passeio: %llu lacunas na árvore semântica (o relatório diz onde)\n",
                (unsigned long long) p->gap_total);
        code = 1;
    }
    db_close(p->other);
    db_close(p->db);
    struct rusage usage = {0};
    (void) getrusage(RUSAGE_SELF, &usage);
    printf("passeio: %llu passos, %llu quadros em %.1f s (%.2f ms por quadro), %u alvos "
           "distintos, pico de memória %.0f MB\n",
           (unsigned long long) p->step, (unsigned long long) p->frames,
           (pas_now_ms() - started) / 1000.0, p->frames > 0 ? p->frame_ms / (f64) p->frames : 0.0,
           p->seen_count, (f64) usage.ru_maxrss / 1024.0);
    printf("  quadros por tela:");
    for (u32 s = 0; s < APP_SCREEN_COUNT; s++) {
        Str8 slug = app_screen_slug((App_Screen) s);
        printf(" %.*s %llu", (int) slug.len, (const char *) slug.data,
               (unsigned long long) p->screen_frames[s]);
    }
    printf("\n  ações:");
    for (u32 k = 0; k < PAS_KIND_COUNT; k++) {
        printf(" %s %llu", PAS_NAMES[k], (unsigned long long) p->kind_count[k]);
    }
    printf("\n  gravações de fora: %llu aceitas, %llu recusadas\n",
           (unsigned long long) p->change_ok, (unsigned long long) p->change_refused);
    printf("  árvore semântica: %llu lacunas distintas\n", (unsigned long long) p->gap_total);
    for (u32 i = 0; i < p->gap_count; i++) {
        const Pas_Gap *g = &p->gaps[i];
        char line[128];
        pas_line(line, sizeof line, g->action);
        Str8 slug = app_screen_slug(g->screen);
        Str8 role = ui_role_name(g->role);
        printf("    %s %.*s em %.*s (%.0f,%.0f %.0f×%.0f) dentro de “%s”, passo %llu  %s\n",
               g->unnamed ? "sem nome:" : "sem papel:", g->unnamed ? (int) role.len : 4,
               g->unnamed ? (const char *) role.data : "alvo", (int) slug.len,
               (const char *) slug.data, (double) g->rect.x0, (double) g->rect.y0,
               (double) rect_width(g->rect), (double) rect_height(g->rect), g->parent,
               (unsigned long long) g->step, line);
    }
    printf("  quadros mais lentos:\n");
    for (u32 i = 0; i < PAS_SLOW; i++) {
        if (p->slow[i].ms > 0.0) {
            char line[128];
            pas_line(line, sizeof line, p->slow[i].action);
            printf("    %8.2f ms  passo %llu  %s\n", p->slow[i].ms,
                   (unsigned long long) p->slow[i].step, line);
        }
    }
    return code;
}

// Os inteiros de `text` separados por `separator` (com espaços em volta), até `count`; true se
// vieram exatamente `count` e nada mais. strtol confere cada um (sem estouro, sem lixo).
static bool pas_parse_ints(const char *text, char separator, i32 *out, u32 count)
{
    const char *at = text;
    for (u32 i = 0; i < count; i++) {
        while (*at == ' ' || (i > 0 && *at == separator)) {
            at++;
        }
        char *end = nullptr;
        errno = 0;
        long value = strtol(at, &end, 10);
        if (end == at || errno != 0 || value < INT32_MIN || value > INT32_MAX) {
            return false;
        }
        out[i] = (i32) value;
        at = end;
    }
    while (*at == ' ' || *at == '\n' || *at == '\r') {
        at++;
    }
    return *at == '\0';
}

static bool pas_parse_date(const char *text, App_DateTime *out)
{
    App_DateTime d = {.hour = 20, .minute = 42};
    i32 parts[3] = {0};
    if (!pas_parse_ints(text, '-', parts, 3) || parts[1] < 1 || parts[1] > 12 || parts[2] < 1 ||
        parts[2] > 31) {
        return false;
    }
    d.year = parts[0];
    d.month = parts[1];
    d.day = parts[2];
    *out = pas_add_minutes(d, 0); // o dia da semana
    out->hour = 20;
    out->minute = 42;
    return true;
}

static int pas_cmd_rodar(Arena *arena, int argc, char **argv)
{
    if (argc < 6) {
        pas_die("uso: passeio rodar BANCO PASSOS SEMENTE REGISTRO [AAAA-MM-DD]");
    }
    u64 steps = strtoull(argv[3], nullptr, 10);
    u64 seed = strtoull(argv[4], nullptr, 10);
    App_DateTime local = {0};
    if (!pas_parse_date(argc >= 7 ? argv[6] : "2026-11-19", &local)) {
        pas_die("data inválida (AAAA-MM-DD)");
    }
    FILE *log = fopen(argv[5], "w");
    if (log == nullptr) {
        pas_die("não foi possível criar o registro");
    }
    fprintf(log, "# passeio 1 %04d-%02d-%02d semente %llu\n", local.year, local.month, local.day,
            (unsigned long long) seed);
    fflush(log);
    f64 started = pas_now_ms();
    static Pas p;
    pas_begin(&p, arena, str8_cstr(argv[2]), local);
    p.log = log;
    u64 state = seed * 0x9E3779B97F4A7C15ull + 1u;
    for (p.step = 1; p.step <= steps; p.step++) {
        TempArena scratch = temp_begin(arena);
        Pas_Action x = pas_draw(&p, &state);
        char line[128];
        pas_line(line, sizeof line, x);
        fprintf(log, "%s\n", line);
        fflush(log); // gravada antes de acontecer: uma falha deixa a ação culpada no registro
        pas_apply(&p, x);
        temp_end(scratch);
    }
    p.step = steps;
    fclose(log);
    p.log = nullptr;
    return pas_end(&p, started);
}

static int pas_cmd_repetir(Arena *arena, int argc, char **argv)
{
    if (argc < 4) {
        pas_die("uso: passeio repetir BANCO REGISTRO");
    }
    FILE *log = fopen(argv[3], "r");
    if (log == nullptr) {
        pas_die("não foi possível ler o registro");
    }
    char line[256];
    App_DateTime local = {0};
    char date[16] = {0};
    if (fgets(line, sizeof line, log) == nullptr || sscanf(line, "# passeio 1 %15s", date) != 1 ||
        !pas_parse_date(date, &local)) {
        pas_die("registro sem o cabeçalho \"# passeio 1 AAAA-MM-DD\"");
    }
    f64 started = pas_now_ms();
    static Pas p;
    pas_begin(&p, arena, str8_cstr(argv[2]), local);
    while (fgets(line, sizeof line, log) != nullptr) {
        // "<tipo> a b c d": o nome e os quatro inteiros (uma linha estranha é pulada).
        Pas_Action x = {0};
        char *space = strchr(line, ' ');
        i32 values[4] = {0};
        u32 k = 0;
        if (line[0] != '#' && space != nullptr) {
            *space = '\0';
            while (k < PAS_KIND_COUNT && strcmp(PAS_NAMES[k], line) != 0) {
                k++;
            }
        }
        if (line[0] == '#' || space == nullptr || k == PAS_KIND_COUNT ||
            !pas_parse_ints(space + 1, ' ', values, 4)) {
            continue;
        }
        x = (Pas_Action) {(Pas_Kind) k, values[0], values[1], values[2], values[3]};
        p.step++;
        TempArena scratch = temp_begin(arena);
        pas_apply(&p, x);
        temp_end(scratch);
    }
    fclose(log);
    return pas_end(&p, started);
}

static int pas_cmd_gerar(Arena *arena, int argc, char **argv)
{
    if (argc < 3) {
        pas_die("uso: passeio gerar BANCO");
    }
    Str8 error = {0};
    Db *db = pas_open(arena, str8_cstr(argv[2]), DB_ROLE_APP);
    if (!vol_generate(db, arena, vol_scale("minima"), nullptr, nullptr, &error)) {
        pas_die(str8_to_cstr(arena, error));
    }
    db_close(db);
    return 0;
}

int main(int argc, char **argv)
{
    Arena *arena = arena_create(0);
    if (argc >= 2 && strcmp(argv[1], "rodar") == 0) {
        return pas_cmd_rodar(arena, argc, argv);
    }
    if (argc >= 2 && strcmp(argv[1], "repetir") == 0) {
        return pas_cmd_repetir(arena, argc, argv);
    }
    if (argc >= 2 && strcmp(argv[1], "gerar") == 0) {
        return pas_cmd_gerar(arena, argc, argv);
    }
    fprintf(stderr, "uso: passeio rodar|repetir|gerar ... (o começo de tests/passeio.c)\n");
    return 2;
}
