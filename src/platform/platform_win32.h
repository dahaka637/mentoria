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

#endif // PLATFORM_WIN32_H
