// platform_win32.h — o que todo executável do Windows faz antes de tudo, numa unidade de
// compilação separada (platform_win32.c): <windows.h> não entra na principal (docs/convencoes.md).
//
// - Carregamento de DLL: SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32). Toda DLL carregada
//   depois, pelo programa ou pelo SDL (a winhttp da rede, as do vídeo e da entrada que o SDL
//   carrega por nome), só é procurada no System32: nem na pasta do .exe, nem no diretório atual,
//   nem no PATH, então uma DLL plantada ao lado do programa (numa pasta de downloads, por exemplo)
//   não entra no processo. As DLLs que o .exe importa direto (as nossas e a SDL3.dll, ao lado dele)
//   o carregador já resolveu antes do main, pela pasta do .exe; as que a SDL3.dll importa direto
//   (VERSION, WINMM...) também, e essas continuam seguindo a busca padrão do Windows (o limite que
//   resta: o MentorIA vai numa pasta só do usuário, não numa gravável por outros).
// - Fuso: o do sistema, como o da janela (o SDL lê a API do Windows). Um TZ no ambiente sai do
//   processo antes de qualquer hora local: o CRT o leria no formato dele, e um nome do Unix
//   ("America/Sao_Paulo", que o MSYS2, o Cygwin e o Wine repassam) vira UTC no 'localtime' do
//   SQLite e no relógio da ferramenta.
// - Console (`console`, só nos programas de console): a página de código de saída vira UTF-8
//   enquanto o programa roda (as mensagens têm acento) e volta à de antes na saída. Os argumentos
//   já chegam em UTF-8 pela página de código do manifesto (assets/icon/mentoria.manifest).

#ifndef PLATFORM_WIN32_H
#define PLATFORM_WIN32_H

void platform_win32_startup(bool console);

// O stdout é um console (não um pipe, um arquivo ou nada): a ferramenta dos agentes escreve o JSON
// em UTF-8 no console e em ASCII no resto (ag_json_ascii, agente.h).
bool platform_win32_stdout_console(void);

// O mentoria.exe é um programa de janela (-mwindows): lançado de um terminal sem redirecionar, ele
// não tem onde escrever. Para o que é de console (o --importar, os erros de uso), ele se liga ao
// console de quem o lançou (AttachConsole) e escreve nele, em UTF-8, o stdout e o stderr que não
// recebeu; os que vieram (um pipe, um arquivo) ficam. O cmd.exe e o PowerShell não esperam um
// programa de janela: a saída chega depois do prompt, e o código de saída só com `start /wait` ou
// `Start-Process -Wait` (docs/arquitetura.md, "Compatibilidade").
void platform_win32_attach_console(void);

// UTF-8 → UTF-16 terminado em zero, na arena; nullptr se não é UTF-8 válido. E o contrário (vazio
// num texto inválido).
wchar_t *platform_win32_wide(Arena *arena, Str8 text);
Str8 platform_win32_utf8(Arena *arena, const wchar_t *text);

// ---- A instalação registrada ------------------------------------------------------------------
// A entrada do MentorIA em Aplicativos instalados (Configurações › Aplicativos e o Painel de
// Controle › Programas e Recursos), na chave Uninstall\MentorIA de HKEY_CURRENT_USER (a
// instalação é só do usuário, sem pedir elevação; PLATFORM_WIN32_UNINSTALL_KEY). Quem grava
// e apaga é o instalador (docs/versoes.md, "O instalador do Windows"); a versão, o app que abre da
// pasta registrada acerta (a atualização automática troca os arquivos, e a versão nova se anuncia).

typedef struct Win32_Install {
    Str8 folder;  // InstallLocation
    Str8 version; // DisplayVersion
} Win32_Install;

// A instalação registrada; false se não há.
bool platform_win32_install_read(Arena *arena, Win32_Install *out);
// Registra a instalação de `folder` (ou a regrava): o nome, a versão, o publicador, o ícone, a
// pasta, o desinstalador (desinstalar.exe, e com --silencioso), o tamanho em KB e a data de hoje,
// sem "Modificar" nem "Reparar".
bool platform_win32_install_write(Arena *arena, Str8 folder, Str8 version, u64 size_kb,
                                  Str8 *error);
// Apaga a entrada (uma que não existe não é erro).
bool platform_win32_install_remove(Str8 *error);
// `a` e `b` são a mesma pasta: o caminho completo de cada um, sem diferença de caixa, de barra nem
// da barra no fim.
bool platform_win32_same_folder(Arena *arena, Str8 a, Str8 b);
// Na abertura do app: se `folder` (a do programa) é a registrada e a versão de lá é outra, acerta
// a versão. Falhas só vão para o log.
void platform_win32_install_refresh(Arena *arena, Str8 folder, Str8 version);

#endif // PLATFORM_WIN32_H
