// instalador_win32.h — o instalador e o desinstalador do Windows (docs/versoes.md, "O instalador do
// Windows"), numa unidade de compilação separada (instalador_win32.c: <windows.h> não entra na
// principal, src/targets/mentoria_instalador.c).

#ifndef INSTALADOR_WIN32_H
#define INSTALADOR_WIN32_H

// O programa inteiro: instala (com o pacote no fim do próprio arquivo), desinstala (sem ele, da
// pasta de uma instalação) ou termina uma desinstalação (a cópia temporária). O código de saída:
// 0 feito, 1 falhou, 2 uso errado, 3 cancelado.
int instalador_main(int argc, char **argv);

#endif // INSTALADOR_WIN32_H
