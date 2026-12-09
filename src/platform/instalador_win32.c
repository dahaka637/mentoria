// instalador_win32.c — instalador_win32.h (unidade de compilação separada: inclui <windows.h>).
//
// Um programa, três papéis (docs/versoes.md, "O instalador do Windows"):
// - Instalar: com o pacote zip do release no fim do próprio arquivo (atu_instalador_pacote), lê e
//   confere o pacote, pergunta, instala na pasta do usuário (%LOCALAPPDATA%\Programs\MentorIA, a
//   FOLDERID_UserProgramFiles; ou a já registrada, ou a do --pasta) pela troca de nomes do módulo
//   da atualização (atu_instalar: numa falha, a pasta fica como estava), registra em Aplicativos
//   instalados (platform_win32.h) e cria os atalhos do menu Iniciar e, se pedido, da área de
//   trabalho. Sem elevação: tudo é do usuário.
// - Desinstalar: sem o pacote, é o desinstalar.exe da pasta instalada (que vem no pacote e se
//   atualiza com ele). Só age na pasta registrada e só tira o que o SHA256SUMS dela lista
//   (atu_desinstalar): o estudo, na pasta de dados, nunca. Ele mesmo não pode se apagar enquanto
//   roda; por isso, no fim, uma cópia dele na pasta temporária (aberta com
//   FILE_FLAG_DELETE_ON_CLOSE e herdada, então ela some quando sai) espera este processo sair,
//   apaga o desinstalar.exe e a pasta, se ficou vazia.
// - Terminar (--terminar-remocao): essa cópia.
//
// A janela é própria, com os controles do Windows (os botões, a caixa e a barra são os do sistema,
// com o visual do comctl32 6 que o manifesto pede, o teclado e a acessibilidade dele), numa
// composição centralizada: a marca no alto, o título, o texto, a pasta, a caixa e os botões do
// mesmo tamanho, lado a lado. As páginas: confirmar, o MentorIA aberto, o trabalho (numa thread, a
// barra andando), o fim e a falha; e o aviso de uma recusa antes de tudo. Com --silencioso, nada
// aparece: o código de saída e o log dizem o resultado. O log fica em
// %LOCALAPPDATA%\MentorIA\instalador.log, ao lado do do app.

// O Windows mínimo do programa (o 10), antes do primeiro cabeçalho (platform_win32.c).
#define _WIN32_WINNT 0x0A00

#include "base/base.h"
#include "atualizacao/atualizacao.h"
#include "platform/instalador_win32.h"
#include "platform/platform_win32.h"

#ifndef NOMINMAX
#    define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>

#include <stdio.h> // snprintf

#define INST_APP         "mentoria.exe"
#define INST_UNINSTALLER "desinstalar.exe"
#define INST_LINK        "MentorIA.lnk"
#define INST_FINISH      "--terminar-remocao"
#define INST_LOG_MAX     (256u << 10u) // passou disso na abertura, o log começa de novo
#define INST_S(s)        (int) (s).len, (const char *) (s).data // um Str8 para o "%.*s"

enum {
    INST_DONE = 0,
    INST_FAILED = 1,
    INST_USAGE = 2,
    INST_CANCELED = 3
};

typedef enum : u8 {
    INST_PAGE_CONFIRM, // Instalar (Atualizar, Reinstalar, Desinstalar) e Cancelar
    INST_PAGE_BUSY,    // o MentorIA aberto: Tentar de novo e Cancelar
    INST_PAGE_WORK,    // a barra andando, sem botão
    INST_PAGE_DONE,    // o fim
    INST_PAGE_FAIL,    // a falha
    INST_PAGE_NOTICE,  // uma recusa, antes de tudo
} Inst_Page;

typedef enum : u8 {
    INST_ICON_APP,
    INST_ICON_INFO,
    INST_ICON_WARNING,
    INST_ICON_ERROR,
} Inst_Icon;

enum {
    INST_ID_GO = 100,           // o botão que faz (o padrão, o Enter)
    INST_ID_STOP = IDCANCEL,    // o outro (o Esc, o fechar da janela)
    INST_MSG_DONE = WM_APP + 1, // a thread do trabalho terminou
};

// A janela: os controles, as fontes e o ícone da página, no DPI de agora.
typedef struct Inst_Ui {
    HWND window, title, body, path, check, progress, go, stop;
    HFONT title_font, body_font;
    HICON icon;
    Inst_Icon icon_kind;
    RECT icon_rect;
    UINT dpi;
} Inst_Ui;

typedef struct Inst {
    Arena *arena;      // a thread da janela
    Arena *work_arena; // a do trabalho: só ele mexe nela até terminar
    bool remove;       // desinstalar (sem o pacote)
    bool silent;
    Str8 self;   // este programa
    Str8 folder; // a pasta da instalação
    Str8 data;   // a pasta de dados do app (só para dizer onde o estudo fica)
    Str8 state;  // a pasta do log do app (%LOCALAPPDATA%\MentorIA), a deste programa também
    Str8 log;    // o log deste programa
    // Instalar.
    Atu_Pacote pacote;
    Str8 version;  // a do pacote
    Str8 previous; // a instalada nesta pasta, se há
    i32 order;     // a do pacote diante da instalada (atu_versao_comparar; 1 sem instalada)
    u64 size_kb;
    bool desktop; // o atalho na área de trabalho
    bool open;    // abrir o app no fim
    // O trabalho e a janela.
    HANDLE worker;
    bool ok;
    bool copied; // os arquivos já estão no lugar (a falha veio depois: o registro, o atalho)
    Str8 error;
    Inst_Page page;
    Inst_Ui ui;
    // O aviso de uma recusa (INST_PAGE_NOTICE).
    Inst_Icon notice_icon;
    Str8 notice_title, notice_body;
} Inst;

// ---- O log ------------------------------------------------------------------------------------

static Str8 inst_log_path; // fixado antes da primeira thread

static void inst_log_write(void *user, LogLevel level, const char *line, u64 len)
{
    (void) user, (void) level;
    SYSTEMTIME t = {0};
    GetLocalTime(&t);
    char text[32 + LOG_LINE_MAX];
    int stamp = snprintf(text, 32, "%04u-%02u-%02u %02u:%02u:%02u ", (unsigned) t.wYear,
                         (unsigned) t.wMonth, (unsigned) t.wDay, (unsigned) t.wHour,
                         (unsigned) t.wMinute, (unsigned) t.wSecond);
    stamp = stamp > 0 && stamp < 32 ? stamp : 0;
    len = MIN(len, (u64) LOG_LINE_MAX);
    memcpy(text + stamp, line, len);
    TempArena scratch = scratch_begin(nullptr, 0);
    Str8 error = {0};
    (void) file_append(scratch.arena, inst_log_path, str8((const u8 *) text, (u64) stamp + len),
                       &error);
    scratch_end(scratch);
}

// ---- O sistema --------------------------------------------------------------------------------

static Str8 inst_known_folder(Arena *arena, REFKNOWNFOLDERID id)
{
    PWSTR path = nullptr;
    Str8 out = {0};
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &path))) {
        out = platform_win32_utf8(arena, path);
    }
    CoTaskMemFree(path);
    return out;
}

static Str8 inst_self_path(Arena *arena)
{
    wchar_t path[32768];
    DWORD len = GetModuleFileNameW(nullptr, path, ARRAY_COUNT(path));
    return len == 0 || len >= ARRAY_COUNT(path) ? (Str8) {0} : platform_win32_utf8(arena, path);
}

static Str8 inst_temp_dir(Arena *arena)
{
    wchar_t path[MAX_PATH + 1];
    DWORD len = GetTempPathW(ARRAY_COUNT(path), path);
    return len == 0 || len > MAX_PATH ? (Str8) {0} : platform_win32_utf8(arena, path);
}

// A pasta de `path` (sem a barra do fim).
static Str8 inst_parent(Str8 path)
{
    u64 slash = path.len;
    while (slash > 0 && path.data[slash - 1] != '\\' && path.data[slash - 1] != '/') {
        slash--;
    }
    return str8_prefix(path, slash > 0 ? slash - 1 : 0);
}

// `path` está aberto por um programa: o Windows não deixa abrir para escrita o .exe ou a DLL de um
// processo que roda (abrir assim não muda nada no arquivo).
static bool inst_in_use(Arena *arena, Str8 path)
{
    wchar_t *wide = platform_win32_wide(arena, path);
    if (wide == nullptr) {
        return false;
    }
    HANDLE file =
        CreateFileW(wide, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_SHARING_VIOLATION;
    }
    CloseHandle(file);
    return false;
}

// Algum programa da instalação está aberto? Para instalar, só o app importa (a ferramenta dos
// agentes aberta por uma IA muda de nome na troca); para desinstalar, todo .exe e .dll, menos este.
static bool inst_busy(Inst *inst)
{
    TempArena temp = temp_begin(inst->arena);
    bool busy = false;
    if (!inst->remove) {
        busy = inst_in_use(temp.arena, str8_path_join(temp.arena, inst->folder, S8(INST_APP)));
    } else {
        Str8List files = atu_instalados(temp.arena, inst->folder);
        for (Str8Node *n = files.first; n != nullptr && !busy; n = n->next) {
            bool program =
                str8_ends_with(n->string, S8(".exe")) || str8_ends_with(n->string, S8(".dll"));
            busy = program && !str8_equal(n->string, S8(INST_UNINSTALLER)) &&
                   inst_in_use(temp.arena, str8_path_join(temp.arena, inst->folder, n->string));
        }
    }
    temp_end(temp);
    return busy;
}

static bool inst_exists(Arena *arena, Str8 path)
{
    FileInfo info = {0};
    Str8 error = {0};
    return file_info(arena, path, &info, &error) && info.kind == FILE_KIND_REGULAR;
}

// ---- Os atalhos -------------------------------------------------------------------------------

static Str8 inst_hresult(Arena *arena, const char *what, HRESULT hr)
{
    return str8_fmt(arena, "%s (0x%08lx)", what, (unsigned long) hr);
}

// O atalho `link` para o app de `folder` (o ícone é o do próprio .exe).
static bool inst_link_write(Arena *arena, Str8 link, Str8 folder, Str8 *error)
{
    wchar_t *target = platform_win32_wide(arena, str8_path_join(arena, folder, S8(INST_APP)));
    wchar_t *dir = platform_win32_wide(arena, folder);
    wchar_t *where = platform_win32_wide(arena, link);
    if (target == nullptr || dir == nullptr || where == nullptr) {
        *error = S8("o caminho do atalho não é UTF-8 válido");
        return false;
    }
    IShellLinkW *shell = nullptr;
    IPersistFile *file = nullptr;
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, &IID_IShellLinkW,
                                  (void **) &shell);
    if (SUCCEEDED(hr)) {
        hr = IShellLinkW_SetPath(shell, target);
    }
    if (SUCCEEDED(hr)) {
        hr = IShellLinkW_SetWorkingDirectory(shell, dir);
    }
    if (SUCCEEDED(hr)) {
        hr = IShellLinkW_SetDescription(shell,
                                        L"Estudo para concursos, com o plano dos agentes de IA");
    }
    if (SUCCEEDED(hr)) {
        hr = IShellLinkW_SetIconLocation(shell, target, 0);
    }
    if (SUCCEEDED(hr)) {
        hr = IShellLinkW_QueryInterface(shell, &IID_IPersistFile, (void **) &file);
    }
    if (SUCCEEDED(hr)) {
        hr = IPersistFile_Save(file, where, TRUE);
    }
    if (file != nullptr) {
        IPersistFile_Release(file);
    }
    if (shell != nullptr) {
        IShellLinkW_Release(shell);
    }
    if (FAILED(hr)) {
        *error = inst_hresult(arena, "o atalho não foi criado", hr);
        return false;
    }
    return true;
}

// O atalho `link` existe e abre o app de `folder` (um atalho de outra coisa, com o mesmo nome, não
// é nosso).
static bool inst_link_ours(Arena *arena, Str8 link, Str8 folder)
{
    wchar_t *where = platform_win32_wide(arena, link);
    if (where == nullptr || !inst_exists(arena, link)) {
        return false;
    }
    IShellLinkW *shell = nullptr;
    IPersistFile *file = nullptr;
    wchar_t target[32768] = {0};
    HRESULT hr = CoCreateInstance(&CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, &IID_IShellLinkW,
                                  (void **) &shell);
    if (SUCCEEDED(hr)) {
        hr = IShellLinkW_QueryInterface(shell, &IID_IPersistFile, (void **) &file);
    }
    if (SUCCEEDED(hr)) {
        hr = IPersistFile_Load(file, where, STGM_READ);
    }
    if (SUCCEEDED(hr)) {
        hr = IShellLinkW_GetPath(shell, target, ARRAY_COUNT(target), nullptr, SLGP_RAWPATH);
    }
    if (file != nullptr) {
        IPersistFile_Release(file);
    }
    if (shell != nullptr) {
        IShellLinkW_Release(shell);
    }
    return hr == S_OK && platform_win32_same_folder(arena, platform_win32_utf8(arena, target),
                                                    str8_path_join(arena, folder, S8(INST_APP)));
}

static Str8 inst_link_path(Arena *arena, REFKNOWNFOLDERID where)
{
    Str8 dir = inst_known_folder(arena, where);
    return dir.len == 0 ? dir : str8_path_join(arena, dir, S8(INST_LINK));
}

// ---- O trabalho -------------------------------------------------------------------------------

static void inst_install(Inst *inst)
{
    Arena *a = inst->work_arena;
    Str8 error = {0};
    Str8 temp = inst_temp_dir(a);
    if (temp.len == 0) {
        inst->error = S8("a pasta temporária do Windows não foi achada");
        return;
    }
    Str8 stage = str8_path_join(
        a, temp, str8_fmt(a, "MentorIA-instalacao-%lu", (unsigned long) GetCurrentProcessId()));
    LOG_INFO("instalando a %.*s em %.*s (antes: %.*s)", (int) inst->version.len,
             (const char *) inst->version.data, (int) inst->folder.len,
             (const char *) inst->folder.data, (int) inst->previous.len,
             (const char *) inst->previous.data);
    if (!atu_instalar(a, &inst->pacote, inst->folder, stage, &error)) {
        inst->error = str8_fmt(a, "os arquivos não foram instalados: %.*s", (int) error.len,
                               (const char *) error.data);
        return;
    }
    inst->copied = true;
    // Uma atualização automática que ficou pela metade não é desfeita por cima desta instalação.
    if (inst->state.len > 0) {
        Str8 journal = str8_path_join(a, str8_path_join(a, inst->state, S8(ATU_PASTA_TRABALHO)),
                                      S8(ATU_DIARIO));
        if (!file_delete(a, journal, &error)) {
            LOG_WARN("o diário de uma atualização não saiu: %.*s", INST_S(error));
        }
    }
    if (!platform_win32_install_write(a, inst->folder, inst->version, inst->size_kb, &error)) {
        inst->error = error;
        return;
    }
    Str8 start = inst_link_path(a, &FOLDERID_Programs);
    if (start.len == 0 || !inst_link_write(a, start, inst->folder, &error)) {
        inst->error = start.len == 0 ? S8("a pasta do menu Iniciar não foi achada")
                                     : str8_fmt(a, "o atalho do menu Iniciar: %.*s",
                                                (int) error.len, (const char *) error.data);
        return;
    }
    Str8 desktop = inst_link_path(a, &FOLDERID_Desktop);
    if (desktop.len > 0 && inst->desktop && !inst_link_write(a, desktop, inst->folder, &error)) {
        LOG_WARN("o atalho da área de trabalho não foi criado: %.*s", (int) error.len,
                 (const char *) error.data);
    } else if (desktop.len > 0 && !inst->desktop && inst_link_ours(a, desktop, inst->folder)) {
        (void) file_delete(a, desktop, &error); // desmarcado numa reinstalação: sai
    }
    inst->ok = true;
    LOG_INFO("instalado");
}

static void inst_remove(Inst *inst)
{
    Arena *a = inst->work_arena;
    Str8 error = {0};
    LOG_INFO("desinstalando a %.*s de %.*s", (int) inst->previous.len,
             (const char *) inst->previous.data, (int) inst->folder.len,
             (const char *) inst->folder.data);
    if (!atu_desinstalar(a, inst->folder, S8(INST_UNINSTALLER), &error)) {
        inst->error =
            str8_fmt(a, "os arquivos não saíram: %.*s", (int) error.len, (const char *) error.data);
        return;
    }
    const KNOWNFOLDERID *links[] = {&FOLDERID_Programs, &FOLDERID_Desktop};
    for (u32 i = 0; i < ARRAY_COUNT(links); i++) {
        Str8 link = inst_link_path(a, links[i]);
        if (link.len > 0 && inst_link_ours(a, link, inst->folder) &&
            !file_delete(a, link, &error)) {
            LOG_WARN("um atalho não saiu: %.*s", (int) error.len, (const char *) error.data);
        }
    }
    if (!platform_win32_install_remove(&error)) {
        inst->error = error;
        return;
    }
    // O que o programa guardava para se atualizar (os downloads, o preparo, a versão baixada): é
    // dele, não do estudo. O log fica, para quem precisar ver o que houve.
    if (inst->state.len > 0) {
        Str8 work = str8_path_join(a, inst->state, S8(ATU_PASTA_TRABALHO));
        if (!atu_apagar_pasta(a, work)) {
            LOG_WARN("a pasta da atualização não saiu inteira (%.*s)", INST_S(work));
        }
    }
    inst->ok = true;
    LOG_INFO("desinstalado");
}

static void inst_work(Inst *inst)
{
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (inst->remove) {
        inst_remove(inst);
    } else {
        inst_install(inst);
    }
    if (!inst->ok) {
        LOG_ERROR("%.*s", (int) inst->error.len, (const char *) inst->error.data);
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
}

static DWORD WINAPI inst_worker(void *data)
{
    Inst *inst = data;
    inst_work(inst);
    (void) scratch_release_thread();
    PostMessageW(inst->ui.window, INST_MSG_DONE, 0, 0); // a janela junta a thread e mostra o fim
    return 0;
}

// ---- As páginas -------------------------------------------------------------------------------

// `text` com a primeira letra maiúscula (os motivos dos módulos são pedaços de frase: "os arquivos
// não foram instalados: …"): a de A a Z e as acentuadas do Latin-1, que em UTF-8 são 0xC3 0xA0 a
// 0xC3 0xBE (menos ÷), 32 abaixo na maiúscula.
static Str8 inst_sentence(Arena *arena, Str8 text)
{
    if (text.len == 0) {
        return text;
    }
    Str8 out = str8_copy(arena, text);
    u8 *d = (u8 *) out.data;
    if (d[0] >= 'a' && d[0] <= 'z') {
        d[0] = (u8) (d[0] - 32u);
    } else if (out.len > 1 && d[0] == 0xC3u && d[1] >= 0xA0u && d[1] <= 0xBEu && d[1] != 0xB7u) {
        d[1] = (u8) (d[1] - 32u);
    }
    return out;
}

static const wchar_t *inst_w(Inst *inst, Str8 text)
{
    const wchar_t *wide = platform_win32_wide(inst->arena, text);
    return wide != nullptr ? wide : L"";
}

BASE_PRINTF_FORMAT(2, 3) static const wchar_t *inst_wf(Inst *inst, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    Str8 text = str8_fmtv(inst->arena, fmt, args);
    va_end(args);
    return inst_w(inst, text);
}

// ---- A janela ----------------------------------------------------------------------------------

// As medidas da composição, em dp (px a 96 DPI).
enum {
    INST_DP_WIDTH = 440,      // a largura de dentro
    INST_DP_SIDE = 36,        // a margem dos lados
    INST_DP_TOP = 30,         // a de cima
    INST_DP_BOTTOM = 26,      // a de baixo
    INST_DP_ICON = 56,        // a marca (os ícones do sistema, 8 a menos)
    INST_DP_BUTTON_H = 32,    // os botões
    INST_DP_BUTTON_W = 120,   // a largura mínima de cada um
    INST_DP_BUTTON_PAD = 24,  // de cada lado do nome mais longo
    INST_DP_BUTTON_GAP = 10,  // entre os dois
    INST_DP_PROGRESS_W = 280, // a barra
    INST_DP_PROGRESS_H = 6,
};

static i32 inst_px(const Inst *inst, i32 dp) { return MulDiv(dp, (i32) inst->ui.dpi, 96); }

static const wchar_t *inst_title_text(const Inst *inst)
{
    return inst->remove ? L"Desinstalação do MentorIA" : L"Instalação do MentorIA";
}

// As fontes do DPI de agora: a das mensagens do sistema (a Segoe UI) e o título maior, semibold.
static void inst_ui_fonts(Inst *inst)
{
    Inst_Ui *ui = &inst->ui;
    if (ui->title_font != nullptr) {
        DeleteObject(ui->title_font);
    }
    if (ui->body_font != nullptr) {
        DeleteObject(ui->body_font);
    }
    NONCLIENTMETRICSW metrics = {.cbSize = sizeof(metrics)};
    LOGFONTW body = {0};
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0,
                                   ui->dpi)) {
        body = metrics.lfMessageFont;
    } else {
        body.lfHeight = -MulDiv(9, (i32) ui->dpi, 72);
        body.lfWeight = FW_NORMAL;
        wcscpy(body.lfFaceName, L"Segoe UI");
    }
    body.lfQuality = CLEARTYPE_QUALITY;
    LOGFONTW title = body;
    title.lfHeight = body.lfHeight * 3 / 2;
    title.lfWeight = FW_SEMIBOLD;
    ui->body_font = CreateFontIndirectW(&body);
    ui->title_font = CreateFontIndirectW(&title);
}

static i32 inst_icon_dp(Inst_Icon kind)
{
    return kind == INST_ICON_APP ? INST_DP_ICON : INST_DP_ICON - 8;
}

// O ícone da página no tamanho do DPI de agora: a marca do MentorIA (o ícone do programa) ou o do
// sistema (informação, atenção, erro).
static void inst_ui_icon(Inst *inst, Inst_Icon kind)
{
    Inst_Ui *ui = &inst->ui;
    if (ui->icon != nullptr) {
        DestroyIcon(ui->icon);
        ui->icon = nullptr;
    }
    ui->icon_kind = kind;
    i32 size = inst_px(inst, inst_icon_dp(kind));
    HINSTANCE module = kind == INST_ICON_APP ? GetModuleHandleW(nullptr) : nullptr;
    // O ícone 1 do programa (assets/icon/mentoria.rc) ou os do sistema pelos números deles (os IDI_
    // dos cabeçalhos são os da versão estreita das funções): informação, atenção, erro.
    i32 id = kind == INST_ICON_APP       ? 1
             : kind == INST_ICON_INFO    ? 32516
             : kind == INST_ICON_WARNING ? 32515
                                         : 32513;
    PCWSTR name = MAKEINTRESOURCEW(id);
    if (FAILED(LoadIconWithScaleDown(module, name, size, size, &ui->icon))) {
        ui->icon = nullptr;
    }
}

// A altura de `text` na fonte `font`, quebrado na largura `width` (px).
static i32 inst_text_height(HWND window, HFONT font, const wchar_t *text, i32 width)
{
    if (text == nullptr || text[0] == L'\0') {
        return 0;
    }
    HDC dc = GetDC(window);
    HGDIOBJ old = SelectObject(dc, font);
    RECT r = {0, 0, width, 0};
    DrawTextW(dc, text, -1, &r,
              DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL | DT_CENTER);
    SelectObject(dc, old);
    ReleaseDC(window, dc);
    return r.bottom - r.top;
}

// A largura de `text` numa linha, na fonte `font` (px).
static i32 inst_text_width(HWND window, HFONT font, const wchar_t *text)
{
    HDC dc = GetDC(window);
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size = {0};
    GetTextExtentPoint32W(dc, text, (int) wcslen(text), &size);
    SelectObject(dc, old);
    ReleaseDC(window, dc);
    return size.cx;
}

static bool inst_shown(HWND control)
{
    return (GetWindowLongW(control, GWL_STYLE) & WS_VISIBLE) != 0;
}

static wchar_t *inst_control_text(Inst *inst, HWND control)
{
    i32 len = GetWindowTextLengthW(control);
    wchar_t *text = PUSH_ARRAY(inst->arena, wchar_t, (u64) MAX(len, 0) + 1u);
    GetWindowTextW(control, text, len + 1);
    return text;
}

// Põe cada controle à mostra no lugar, de cima para baixo e no centro, e acerta o tamanho da janela
// (o centro dela fica onde estava; com `center`, vai para o centro da área de trabalho do monitor).
static void inst_ui_layout(Inst *inst, bool center)
{
    Inst_Ui *ui = &inst->ui;
    i32 width = inst_px(inst, INST_DP_WIDTH);
    i32 side = inst_px(inst, INST_DP_SIDE);
    i32 column = width - 2 * side;
    i32 y = inst_px(inst, INST_DP_TOP);
    i32 icon = inst_px(inst, inst_icon_dp(ui->icon_kind));
    ui->icon_rect = (RECT) {(width - icon) / 2, y, (width - icon) / 2 + icon, y + icon};
    y += icon + inst_px(inst, 14);
    i32 h =
        inst_text_height(ui->window, ui->title_font, inst_control_text(inst, ui->title), column);
    MoveWindow(ui->title, side, y, column, h, FALSE);
    y += h;
    if (inst_shown(ui->body)) {
        y += inst_px(inst, 8);
        h = inst_text_height(ui->window, ui->body_font, inst_control_text(inst, ui->body), column);
        MoveWindow(ui->body, side, y, column, h, FALSE);
        y += h;
    }
    if (inst_shown(ui->path)) {
        y += inst_px(inst, 6);
        h = inst_text_height(ui->window, ui->body_font, L"C:", column);
        MoveWindow(ui->path, side, y, column, h, FALSE);
        y += h;
    }
    if (inst_shown(ui->check)) {
        y += inst_px(inst, 16);
        i32 box = GetSystemMetricsForDpi(SM_CXMENUCHECK, ui->dpi);
        i32 w = box + inst_px(inst, 10) +
                inst_text_width(ui->window, ui->body_font, inst_control_text(inst, ui->check));
        w = MIN(w, column);
        h = MAX(box, inst_text_height(ui->window, ui->body_font, L"Ag", column)) + inst_px(inst, 4);
        MoveWindow(ui->check, (width - w) / 2, y, w, h, FALSE);
        y += h;
    }
    if (inst_shown(ui->progress)) {
        y += inst_px(inst, 20);
        i32 bar = inst_px(inst, INST_DP_PROGRESS_W);
        i32 bar_h = MAX(inst_px(inst, INST_DP_PROGRESS_H), 4);
        MoveWindow(ui->progress, (width - bar) / 2, y, bar, bar_h, FALSE);
        y += bar_h;
    }
    // Os botões: o mesmo tamanho (o do nome mais longo, com o mínimo), lado a lado, no centro.
    bool go = inst_shown(ui->go);
    bool stop = inst_shown(ui->stop);
    if (go || stop) {
        y += inst_px(inst, 26);
        i32 pad = 2 * inst_px(inst, INST_DP_BUTTON_PAD);
        i32 bw = inst_px(inst, INST_DP_BUTTON_W);
        if (go) {
            bw = MAX(bw,
                     inst_text_width(ui->window, ui->body_font, inst_control_text(inst, ui->go)) +
                         pad);
        }
        if (stop) {
            bw = MAX(bw,
                     inst_text_width(ui->window, ui->body_font, inst_control_text(inst, ui->stop)) +
                         pad);
        }
        i32 bh = inst_px(inst, INST_DP_BUTTON_H);
        i32 gap = inst_px(inst, INST_DP_BUTTON_GAP);
        i32 x = (width - (go && stop ? 2 * bw + gap : bw)) / 2;
        if (go) {
            MoveWindow(ui->go, x, y, bw, bh, FALSE);
            x += bw + gap;
        }
        if (stop) {
            MoveWindow(ui->stop, x, y, bw, bh, FALSE);
        }
        y += bh;
    }
    i32 height = y + inst_px(inst, INST_DP_BOTTOM);
    // O tamanho de fora para essa área de dentro, no DPI da janela.
    DWORD style = (DWORD) GetWindowLongW(ui->window, GWL_STYLE);
    DWORD ex = (DWORD) GetWindowLongW(ui->window, GWL_EXSTYLE);
    RECT outer = {0, 0, width, height};
    (void) AdjustWindowRectExForDpi(&outer, style, FALSE, ex, ui->dpi);
    i32 ow = outer.right - outer.left;
    i32 oh = outer.bottom - outer.top;
    RECT now = {0};
    GetWindowRect(ui->window, &now);
    i32 cx = (now.left + now.right) / 2;
    i32 cy = (now.top + now.bottom) / 2;
    MONITORINFO monitor = {.cbSize = sizeof(monitor)};
    if (center &&
        GetMonitorInfoW(MonitorFromWindow(ui->window, MONITOR_DEFAULTTOPRIMARY), &monitor)) {
        cx = (monitor.rcWork.left + monitor.rcWork.right) / 2;
        cy = (monitor.rcWork.top + monitor.rcWork.bottom) / 2;
    }
    SetWindowPos(ui->window, nullptr, cx - ow / 2, cy - oh / 2, ow, oh,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(ui->window, nullptr, TRUE);
}

// O texto de um controle e se ele aparece (nullptr: escondido).
static void inst_ui_set(HWND control, const wchar_t *text)
{
    SetWindowTextW(control, text != nullptr ? text : L"");
    ShowWindow(control, text != nullptr ? SW_SHOWNA : SW_HIDE);
}

// Mostra a página `page`: os textos, o que aparece, o ícone e o foco (no botão que faz).
static void inst_ui_page(Inst *inst, Inst_Page page)
{
    Inst_Ui *ui = &inst->ui;
    inst->page = page;
    const wchar_t *title = nullptr;
    const wchar_t *body = nullptr;
    const wchar_t *path = nullptr;
    const wchar_t *check = nullptr;
    const wchar_t *go = nullptr;
    const wchar_t *stop = nullptr;
    bool checked = false;
    Inst_Icon icon = INST_ICON_APP;
    switch (page) {
    case INST_PAGE_CONFIRM:
        stop = L"Cancelar";
        if (inst->remove) {
            title = inst_wf(inst, "Desinstalar o MentorIA %.*s?", INST_S(inst->previous));
            body = L"O programa e os atalhos saem deste computador. O seu estudo fica onde "
                   L"está: instale de novo, e ele volta.";
            go = L"Desinstalar";
            break;
        }
        path = inst_w(inst, inst->folder);
        check = L"Criar um atalho na área de trabalho";
        checked = inst->desktop;
        if (inst->previous.len == 0) {
            title = inst_wf(inst, "Instalar o MentorIA %.*s", INST_S(inst->version));
            body = L"Só para o seu usuário, com um atalho no menu Iniciar, nesta pasta:";
            go = L"Instalar";
        } else if (inst->order > 0) {
            title = inst_wf(inst, "Atualizar o MentorIA para a %.*s", INST_S(inst->version));
            body = inst_wf(inst,
                           "A versão %.*s dá lugar à %.*s, na mesma pasta:", INST_S(inst->previous),
                           INST_S(inst->version));
            go = L"Atualizar";
        } else if (inst->order == 0) {
            title = inst_wf(inst, "Reinstalar o MentorIA %.*s", INST_S(inst->version));
            body = L"Os arquivos do programa são gravados de novo, do jeito que vieram, na "
                   L"pasta:";
            go = L"Reinstalar";
        } else {
            title = inst_wf(inst, "Instalar a %.*s no lugar da %.*s", INST_S(inst->version),
                            INST_S(inst->previous));
            body = L"A versão instalada é mais nova que esta, e uma versão mais antiga pode não "
                   L"abrir o estudo que a mais nova já gravou. A pasta:";
            go = L"Instalar";
        }
        break;
    case INST_PAGE_BUSY:
        icon = INST_ICON_WARNING;
        title = L"O MentorIA está aberto";
        body = inst->remove ? L"Feche o MentorIA, e os agentes de IA que usam a ferramenta "
                              L"dele, para continuar."
                            : L"Feche o MentorIA para continuar.";
        go = L"Tentar de novo";
        stop = L"Cancelar";
        break;
    case INST_PAGE_WORK:
        if (inst->remove) {
            title = L"Desinstalando o MentorIA…";
            body = L"Tirando os arquivos do programa, os atalhos e a entrada de Aplicativos "
                   L"instalados.";
        } else {
            title = inst_wf(inst, "Instalando o MentorIA %.*s…", INST_S(inst->version));
            body = L"Conferindo e copiando os arquivos e criando os atalhos.";
        }
        break;
    case INST_PAGE_DONE:
        if (inst->remove) {
            title = L"O MentorIA foi desinstalado";
            body = inst_wf(inst, "Seu estudo continua em %.*s.", INST_S(inst->data));
            go = L"Fechar";
        } else {
            title = inst_wf(inst, "O MentorIA %.*s está instalado", INST_S(inst->version));
            body = inst_wf(inst,
                           "Ele está no menu Iniciar%s. As versões novas chegam sozinhas, quando "
                           "ele abre.",
                           inst->desktop ? " e na área de trabalho" : "");
            check = L"Abrir o MentorIA agora";
            checked = true;
            go = L"Concluir";
        }
        break;
    case INST_PAGE_FAIL:
        icon = INST_ICON_ERROR;
        title = inst->remove ? L"A desinstalação não terminou" : L"A instalação não terminou";
        body = inst_wf(inst, "%.*s.\n\n%sOs detalhes estão em %.*s.",
                       INST_S(inst_sentence(inst->arena, inst->error)),
                       inst->remove   ? ""
                       : inst->copied ? "Os arquivos do programa já estão na pasta; rode o "
                                        "instalador de novo para terminar. "
                                      : "A pasta do programa ficou como estava. ",
                       INST_S(inst->log));
        go = L"Fechar";
        break;
    case INST_PAGE_NOTICE:
        icon = inst->notice_icon;
        title = inst_w(inst, inst->notice_title);
        body = inst_w(inst, inst->notice_body);
        go = L"OK";
        break;
    }
    inst_ui_icon(inst, icon);
    inst_ui_set(ui->title, title);
    inst_ui_set(ui->body, body);
    inst_ui_set(ui->path, path);
    inst_ui_set(ui->check, check);
    SendMessageW(ui->check, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
    ShowWindow(ui->progress, page == INST_PAGE_WORK ? SW_SHOWNA : SW_HIDE);
    SendMessageW(ui->progress, PBM_SETMARQUEE, page == INST_PAGE_WORK, 30);
    inst_ui_set(ui->go, go);
    inst_ui_set(ui->stop, stop);
    inst_ui_layout(inst, false);
    SetFocus(go != nullptr ? ui->go : ui->window);
}

// A caixa do atalho na área de trabalho, lida na confirmação (as outras páginas a escondem).
static void inst_ui_keep_desktop(Inst *inst)
{
    if (inst->page == INST_PAGE_CONFIRM && !inst->remove) {
        inst->desktop = SendMessageW(inst->ui.check, BM_GETCHECK, 0, 0) == (LRESULT) BST_CHECKED;
    }
}

// Começa o trabalho (a página dele e a thread); sem a thread, a falha.
static void inst_ui_start(Inst *inst)
{
    inst_ui_keep_desktop(inst);
    inst_ui_page(inst, INST_PAGE_WORK);
    inst->worker = CreateThread(nullptr, 0, inst_worker, inst, 0, nullptr);
    if (inst->worker == nullptr) {
        inst->error = S8("o trabalho não começou (o Windows não criou a thread)");
        LOG_ERROR("%.*s", INST_S(inst->error));
        inst_ui_page(inst, INST_PAGE_FAIL);
    }
}

// O botão que faz (ou o Enter) e o outro (o Esc, o fechar da janela), em cada página.
static void inst_ui_command(Inst *inst, i32 id)
{
    Inst_Ui *ui = &inst->ui;
    bool go = id == INST_ID_GO;
    switch (inst->page) {
    case INST_PAGE_CONFIRM:
    case INST_PAGE_BUSY:
        if (!go) {
            DestroyWindow(ui->window); // cancelado
        } else if (!inst_busy(inst)) {
            inst_ui_start(inst);
        } else if (inst->page == INST_PAGE_BUSY) {
            MessageBeep(MB_ICONWARNING); // ainda aberto
        } else {
            inst_ui_keep_desktop(inst);
            inst_ui_page(inst, INST_PAGE_BUSY);
        }
        break;
    case INST_PAGE_WORK:
        break; // o trabalho não para no meio
    case INST_PAGE_DONE:
        inst->open = !inst->remove && go &&
                     SendMessageW(ui->check, BM_GETCHECK, 0, 0) == (LRESULT) BST_CHECKED;
        DestroyWindow(ui->window);
        break;
    case INST_PAGE_FAIL:
    case INST_PAGE_NOTICE:
        DestroyWindow(ui->window);
        break;
    }
}

// A marca (ou o ícone do sistema) da página, em `dc`.
static void inst_ui_draw_icon(const Inst *inst, HDC dc)
{
    if (inst != nullptr && inst->ui.icon != nullptr) {
        const RECT *r = &inst->ui.icon_rect;
        DrawIconEx(dc, r->left, r->top, inst->ui.icon, r->right - r->left, r->bottom - r->top, 0,
                   nullptr, DI_NORMAL);
    }
}

static LRESULT CALLBACK inst_ui_proc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    Inst *inst = (Inst *) GetWindowLongPtrW(window, GWLP_USERDATA);
    switch (message) {
    case WM_NCCREATE: {
        const CREATESTRUCTW *create = (const CREATESTRUCTW *) l;
        SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR) create->lpCreateParams);
        break;
    }
    case WM_COMMAND:
        if (inst != nullptr && HIWORD(w) == BN_CLICKED &&
            (LOWORD(w) == INST_ID_GO || LOWORD(w) == INST_ID_STOP)) {
            inst_ui_command(inst, LOWORD(w));
            return 0;
        }
        break;
    case DM_GETDEFID: // o Enter: o botão que faz, quando ele está à mostra
        if (inst != nullptr && inst_shown(inst->ui.go)) {
            return MAKELRESULT(INST_ID_GO, DC_HASDEFID);
        }
        return 0;
    case WM_CLOSE:
        if (inst != nullptr) {
            inst_ui_command(inst, INST_ID_STOP);
        }
        return 0;
    case INST_MSG_DONE:
        if (inst != nullptr && inst->worker != nullptr) {
            WaitForSingleObject(inst->worker, INFINITE);
            CloseHandle(inst->worker);
            inst->worker = nullptr;
            inst_ui_page(inst, inst->ok ? INST_PAGE_DONE : INST_PAGE_FAIL);
        }
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        // O fundo da janela atrás dos textos e da caixa; a pasta, mais clara.
        HDC dc = (HDC) w;
        bool muted = inst != nullptr && (HWND) l == inst->ui.path;
        SetTextColor(dc, GetSysColor(muted ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        SetBkColor(dc, GetSysColor(COLOR_WINDOW));
        return (LRESULT) GetSysColorBrush(COLOR_WINDOW);
    }
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);
        inst_ui_draw_icon(inst, dc);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_PRINTCLIENT: // a miniatura, a animação, as ferramentas de acessibilidade
        inst_ui_draw_icon(inst, (HDC) w);
        return 0;
    case WM_DPICHANGED:
        if (inst != nullptr) {
            // Outro monitor: as fontes, o ícone e as medidas do DPI novo, onde o Windows sugere.
            Inst_Ui *ui = &inst->ui;
            ui->dpi = HIWORD(w);
            inst_ui_fonts(inst);
            HWND all[] = {ui->title, ui->body, ui->path, ui->check, ui->go, ui->stop};
            for (u32 i = 0; i < ARRAY_COUNT(all); i++) {
                SendMessageW(all[i], WM_SETFONT, (WPARAM) (i == 0 ? ui->title_font : ui->body_font),
                             FALSE);
            }
            inst_ui_icon(inst, ui->icon_kind);
            const RECT *suggested = (const RECT *) l;
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            inst_ui_layout(inst, false);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, w, l);
}

// A janela, da página `first` até ser fechada; false se ela não abriu.
static bool inst_ui_run(Inst *inst, Inst_Page first)
{
    Inst_Ui *ui = &inst->ui;
    HINSTANCE module = GetModuleHandleW(nullptr);
    INITCOMMONCONTROLSEX controls = {.dwSize = sizeof(controls), .dwICC = ICC_PROGRESS_CLASS};
    (void) InitCommonControlsEx(&controls);
    WNDCLASSEXW wc = {
        .cbSize = sizeof(wc),
        .lpfnWndProc = inst_ui_proc,
        .hInstance = module,
        .hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)), // a seta (IDC_ARROW)
        .hbrBackground = (HBRUSH) (COLOR_WINDOW + 1),
        .lpszClassName = L"MentorIA.Instalador",
    };
    (void) LoadIconWithScaleDown(module, MAKEINTRESOURCEW(1), GetSystemMetrics(SM_CXICON),
                                 GetSystemMetrics(SM_CYICON), &wc.hIcon);
    (void) LoadIconWithScaleDown(module, MAKEINTRESOURCEW(1), GetSystemMetrics(SM_CXSMICON),
                                 GetSystemMetrics(SM_CYSMICON), &wc.hIconSm);
    if (RegisterClassExW(&wc) == 0) {
        LOG_ERROR("a janela não abriu (erro %lu)", (unsigned long) GetLastError());
        return false;
    }
    ui->window =
        CreateWindowExW(0, wc.lpszClassName, inst_title_text(inst),
                        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, CW_USEDEFAULT,
                        CW_USEDEFAULT, 200, 200, nullptr, nullptr, module, inst);
    if (ui->window == nullptr) {
        LOG_ERROR("a janela não abriu (erro %lu)", (unsigned long) GetLastError());
        return false;
    }
    ui->dpi = GetDpiForWindow(ui->window);
    if (ui->dpi == 0) {
        ui->dpi = 96;
    }
    inst_ui_fonts(inst);
    DWORD text = WS_CHILD | SS_CENTER | SS_NOPREFIX;
    ui->title =
        CreateWindowExW(0, L"STATIC", L"", text, 0, 0, 0, 0, ui->window, nullptr, module, nullptr);
    ui->body =
        CreateWindowExW(0, L"STATIC", L"", text, 0, 0, 0, 0, ui->window, nullptr, module, nullptr);
    ui->path = CreateWindowExW(0, L"STATIC", L"", text | SS_PATHELLIPSIS, 0, 0, 0, 0, ui->window,
                               nullptr, module, nullptr);
    ui->check = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0,
                                0, ui->window, nullptr, module, nullptr);
    ui->progress = CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | PBS_MARQUEE, 0, 0, 0, 0,
                                   ui->window, nullptr, module, nullptr);
    ui->go = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 0, 0,
                             0, ui->window, (HMENU) (INT_PTR) INST_ID_GO, module, nullptr);
    ui->stop = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0,
                               ui->window, (HMENU) (INT_PTR) INST_ID_STOP, module, nullptr);
    HWND all[] = {ui->title, ui->body, ui->path, ui->check, ui->go, ui->stop};
    for (u32 i = 0; i < ARRAY_COUNT(all); i++) {
        SendMessageW(all[i], WM_SETFONT, (WPARAM) (i == 0 ? ui->title_font : ui->body_font), FALSE);
    }
    inst_ui_page(inst, first);
    inst_ui_layout(inst, true);
    ShowWindow(ui->window, SW_SHOW);
    SetForegroundWindow(ui->window);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(ui->window, &message)) { // o Tab, o Enter e o Esc dos diálogos
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (ui->icon != nullptr) {
        DestroyIcon(ui->icon);
    }
    DeleteObject(ui->title_font);
    DeleteObject(ui->body_font);
    return true;
}

// ---- O fim da desinstalação -------------------------------------------------------------------

// A cópia temporária que apaga este programa da pasta depois que ele sai: aberta com
// FILE_FLAG_DELETE_ON_CLOSE e herdada por ela, então o Windows a apaga quando ela sai. Ela recebe
// um handle deste processo (herdado) para esperar por ele, e a pasta.
static void inst_finisher_start(Inst *inst)
{
    Arena *a = inst->arena;
    Str8 temp = inst_temp_dir(a);
    Str8 copy = str8_path_join(
        a, temp,
        str8_fmt(a, "MentorIA-desinstalar-%lu.exe", (unsigned long) GetCurrentProcessId()));
    wchar_t *self = platform_win32_wide(a, inst->self);
    wchar_t *wide = platform_win32_wide(a, copy);
    wchar_t *temp_wide = platform_win32_wide(a, temp);
    if (temp.len == 0 || self == nullptr || wide == nullptr || !CopyFileW(self, wide, FALSE)) {
        LOG_WARN("a cópia que apaga o desinstalador não foi criada (erro %lu): o desinstalar.exe "
                 "fica na pasta",
                 (unsigned long) GetLastError());
        return;
    }
    SECURITY_ATTRIBUTES inherit = {.nLength = sizeof(inherit), .bInheritHandle = TRUE};
    HANDLE file = CreateFileW(wide, DELETE | GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              &inherit, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    HANDLE me = nullptr;
    (void) DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &me,
                           SYNCHRONIZE, TRUE, 0);
    Str8 line = str8_fmt(a, "\"%.*s\" " INST_FINISH " %llu \"%.*s\"", INST_S(copy),
                         (unsigned long long) (uintptr_t) me, INST_S(inst->folder));
    wchar_t *command = platform_win32_wide(a, line);
    STARTUPINFOW start = {.cb = sizeof(start)};
    PROCESS_INFORMATION process = {0};
    if (command == nullptr || me == nullptr ||
        !CreateProcessW(wide, command, nullptr, nullptr, TRUE, 0, nullptr, temp_wide, &start,
                        &process)) {
        LOG_WARN("a cópia que apaga o desinstalador não abriu (erro %lu): o desinstalar.exe fica "
                 "na pasta",
                 (unsigned long) GetLastError());
        if (file == INVALID_HANDLE_VALUE) {
            (void) DeleteFileW(wide);
        }
    } else {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    if (me != nullptr) {
        CloseHandle(me);
    }
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file); // com a cópia aberta, o arquivo fica até ela sair; sem ela, sai já
    }
}

// A cópia: espera o desinstalador sair e apaga o que ele não pôde.
static int inst_finish(Arena *arena, Str8 handle_text, Str8 folder)
{
    i64 value = 0;
    if (str8_to_i64(handle_text, &value) && value > 0) {
        HANDLE parent = (HANDLE) (uintptr_t) value;
        (void) WaitForSingleObject(parent, 60000);
        CloseHandle(parent);
    }
    Str8 uninstaller = str8_path_join(arena, folder, S8(INST_UNINSTALLER));
    Str8 error = {0};
    bool deleted = false;
    for (u32 k = 0; k < 50 && !deleted; k++) { // o Windows solta o arquivo logo depois do processo
        deleted = file_delete(arena, uninstaller, &error);
        if (!deleted) {
            Sleep(100);
        }
    }
    if (!deleted) {
        LOG_WARN("o desinstalar.exe não saiu da pasta: %.*s", INST_S(error));
        return INST_FAILED;
    }
    (void) file_remove_dir(arena, folder, &error); // só vazia: o que não era do pacote fica
    LOG_INFO("o desinstalador saiu da pasta");
    return INST_DONE;
}

// ---- O começo ---------------------------------------------------------------------------------

static void inst_launch(Inst *inst)
{
    Str8 argv[1] = {str8_path_join(inst->arena, inst->folder, S8(INST_APP))};
    ProcessOptions options = {.argv = argv, .argc = 1, .cwd = inst->folder, .detach = true};
    Str8 error = {0};
    Process *process = process_start(inst->arena, &options, &error);
    if (process != nullptr) {
        process_close(process);
    }
    if (error.len > 0) {
        LOG_WARN("o MentorIA não abriu: %.*s", INST_S(error));
    }
}

// Uma recusa antes de qualquer página (o pacote danificado, uma pasta que não é instalação...),
// na janela, com o ícone dela (`icon`: o erro, ou a informação quando não há nada de errado, só
// um motivo).
static int inst_refuse(Inst *inst, Inst_Icon icon, Str8 title, Str8 reason)
{
    LOG_ERROR("%.*s: %.*s", INST_S(title), INST_S(reason));
    if (!inst->silent) {
        inst->notice_icon = icon;
        inst->notice_title = title;
        inst->notice_body = reason;
        (void) inst_ui_run(inst, INST_PAGE_NOTICE);
    }
    return INST_FAILED;
}

// O pacote no fim deste programa: lido e conferido (cada arquivo e o SHA256SUMS de dentro).
static bool inst_read_package(Inst *inst, Str8 program, Str8 *reason)
{
    Str8 zip = {0};
    Atu_Versao version = {0};
    if (!atu_instalador_pacote(program, &zip, &version)) {
        return false;
    }
    inst->version = atu_versao_texto(inst->arena, version);
    Str8 error = {0};
    if (!atu_pacote_ler(inst->arena, zip, atu_pacote_pasta(inst->arena, version, ATU_WINDOWS),
                        &inst->pacote, &error) ||
        !atu_pacote_confere(inst->arena, &inst->pacote, &error)) {
        *reason = error;
        return true;
    }
    u64 bytes = 0;
    for (u32 i = 0; i < inst->pacote.total; i++) {
        bytes += inst->pacote.entradas[i].dados.len;
    }
    inst->size_kb = (bytes + 1023u) / 1024u;
    return true;
}

static bool inst_absolute(Str8 path)
{
    return path.len >= 3 && path.data[1] == ':' && (path.data[2] == '\\' || path.data[2] == '/');
}

int instalador_main(int argc, char **argv)
{
    platform_win32_startup(false);
    Inst state = {.arena = arena_create(0), .work_arena = arena_create(0)};
    Inst *inst = &state;
    Arena *a = inst->arena;
    // As opções.
    Str8 folder_option = {0};
    Str8 finish_handle = {0};
    for (int i = 1; i < argc; i++) {
        Str8 arg = str8_cstr(argv[i]);
        if (str8_equal(arg, S8("--silencioso"))) {
            inst->silent = true;
        } else if (str8_equal(arg, S8("--pasta")) && i + 1 < argc) {
            folder_option = str8_cstr(argv[++i]);
        } else if (str8_equal(arg, S8(INST_FINISH)) && i + 2 < argc) {
            finish_handle = str8_cstr(argv[++i]);
            folder_option = str8_cstr(argv[++i]);
        } else {
            return INST_USAGE;
        }
    }
    // O log, ao lado do do app.
    Str8 local = inst_known_folder(a, &FOLDERID_LocalAppData);
    Str8 error = {0};
    if (local.len > 0 && file_make_dirs(a, str8_path_join(a, local, S8("MentorIA")), &error)) {
        inst->state = str8_path_join(a, local, S8("MentorIA"));
        inst->log = str8_path_join(a, inst->state, S8("instalador.log"));
        FileInfo info = {0};
        if (file_info(a, inst->log, &info, &error) && info.kind == FILE_KIND_REGULAR &&
            info.size > INST_LOG_MAX) {
            (void) file_delete(a, inst->log, &error);
        }
        inst_log_path = inst->log;
        log_set_sink(inst_log_write, nullptr);
    }
    if (finish_handle.len > 0) {
        return inst_finish(a, finish_handle, folder_option);
    }
    inst->self = inst_self_path(a);
    Str8 roaming = inst_known_folder(a, &FOLDERID_RoamingAppData);
    inst->data = roaming.len > 0 ? str8_path_join(a, roaming, S8("concurseiro"))
                                 : S8("a pasta de dados do seu usuário");
    // Uma instalação de cada vez.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\MentorIA-instalador");
    if (single != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        return inst_refuse(inst, INST_ICON_INFO, S8("Outra instalação do MentorIA está aberta"),
                           S8("Termine a outra antes de começar esta."));
    }
    Str8 program = {0};
    if (inst->self.len == 0 ||
        !file_read_all(a, inst->self, ATU_PACOTE_MAX + MB(16), &program, &error)) {
        return inst_refuse(
            inst, INST_ICON_ERROR, S8("O instalador não se leu"),
            str8_fmt(a, "Este programa não conseguiu ler o próprio arquivo: %.*s", INST_S(error)));
    }
    Str8 reason = {0};
    inst->remove = !inst_read_package(inst, program, &reason);
    LOG_INFO("---- %s do MentorIA (%.*s)", inst->remove ? "desinstalador" : "instalador",
             INST_S(inst->self));
    if (reason.len > 0) {
        // O motivo técnico fica no log; quem baixou precisa saber só que o arquivo veio quebrado.
        LOG_ERROR("o pacote não confere: %.*s", INST_S(reason));
        return inst_refuse(inst, INST_ICON_ERROR, S8("Este instalador está danificado"),
                           S8("O arquivo não chegou inteiro: a conferência dele falhou. Baixe-o de "
                              "novo na página do MentorIA no GitHub."));
    }
    // A pasta e o que já está nela.
    Win32_Install registered = {0};
    bool has_registered = platform_win32_install_read(a, &registered);
    if (inst->remove) {
        Str8 here = inst_parent(inst->self);
        if (!has_registered || !platform_win32_same_folder(a, registered.folder, here) ||
            !inst_exists(a, str8_path_join(a, here, S8(ATU_SOMAS_NOME)))) {
            return inst_refuse(
                inst, INST_ICON_INFO, S8("Esta pasta não é uma instalação do MentorIA"),
                S8("O desinstalador só tira o MentorIA posto pelo instalador. Uma cópia extraída "
                   "do zip sai apagando a pasta dela (o seu estudo fica na pasta de dados)."));
        }
        inst->folder = here;
        inst->previous = registered.version;
    } else {
        if (folder_option.len > 0 && !inst_absolute(folder_option)) {
            return INST_USAGE;
        }
        Str8 programs = inst_known_folder(a, &FOLDERID_UserProgramFiles);
        inst->folder = folder_option.len > 0 ? folder_option
                       : has_registered      ? registered.folder
                       : programs.len > 0    ? str8_path_join(a, programs, S8("MentorIA"))
                       : local.len > 0       ? str8_path_join(a, local, S8("Programs\\MentorIA"))
                                             : (Str8) {0};
        if (inst->folder.len == 0) {
            return inst_refuse(inst, INST_ICON_ERROR,
                               S8("A pasta de programas do usuário não foi achada"),
                               S8("O Windows não disse onde ficam os programas do usuário."));
        }
        if (has_registered && platform_win32_same_folder(a, registered.folder, inst->folder)) {
            inst->previous = registered.version;
        }
        Atu_Versao mine = {0};
        Atu_Versao theirs = {0};
        inst->order = inst->previous.len > 0 && atu_versao_ler(inst->version, &mine) &&
                              atu_versao_ler(inst->previous, &theirs)
                          ? atu_versao_comparar(mine, theirs)
                          : 1;
        // A caixa do atalho: marcada numa instalação nova; numa por cima, como está hoje.
        Str8 desktop = inst_link_path(a, &FOLDERID_Desktop);
        inst->desktop = inst->previous.len == 0 || (desktop.len > 0 && inst_exists(a, desktop));
    }
    // Sem janela: o trabalho aqui mesmo.
    if (inst->silent) {
        if (inst_busy(inst)) {
            LOG_ERROR("o MentorIA está aberto: feche-o e rode de novo");
            return INST_FAILED;
        }
        inst_work(inst);
        if (inst->ok && inst->remove) {
            inst_finisher_start(inst);
        }
        return inst->ok ? INST_DONE : INST_FAILED;
    }
    if (!inst_ui_run(inst, INST_PAGE_CONFIRM)) {
        return INST_FAILED;
    }
    if (inst->page == INST_PAGE_CONFIRM || inst->page == INST_PAGE_BUSY) {
        LOG_INFO("cancelado");
        return INST_CANCELED;
    }
    if (inst->ok && inst->remove) {
        inst_finisher_start(inst);
    }
    if (inst->ok && !inst->remove && inst->open) {
        inst_launch(inst);
    }
    return inst->ok ? INST_DONE : INST_FAILED;
}
