# Convenções de código

Valem para todo o código em `src/` e `tests/`. O objetivo é que o projeto pareça escrito por uma pessoa só, mesmo com várias pessoas e agentes mexendo nele.

## Linguagem e compilação

- **C23** (`-std=c23`), sem extensões GNU. Use o que o C23 oferece: `nullptr`, `bool`, `constexpr`, `static_assert`, `typeof`, `alignof`, `[[nodiscard]]`, `[[noreturn]]`, `[[maybe_unused]]`, enums com tipo base (`enum : u8`), `#embed`, `<stdckdint.h>`.
- O código compila sem nenhum aviso em **GCC e Clang** com as flags do `build.sh` (`-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wdouble-promotion -Wstrict-prototypes -Wmissing-prototypes -Wvla -Wimplicit-fallthrough -Wundef -Wformat=2 -Werror`) e também com o **mingw-w64** (Windows). `-Wconversion` exige conversões explícitas: faça a conversão onde ela é correta, nunca para calar o compilador sem pensar.
- `clang-tidy` (configurado em `.clang-tidy`) passa sem avisos. `clang-format` define a formatação: rode `./build.sh format` antes de entregar.
- Ponto flutuante é determinístico: `-ffp-contract=off` e nada de `-ffast-math`. Nos caminhos de desenho, evite funções transcendentais (`powf`, `expf`, `sinf`...), cujo resultado varia entre bibliotecas C; `sqrtf`, `floorf`, `ceilf`, `roundf` são exatas e podem ser usadas. O `./build.sh check` exige capturas idênticas no Linux e no Windows.

## Build em unidade única

- Cada biblioteca e cada executável é **uma** unidade de compilação (`src/targets/*.c`) que inclui os módulos na ordem das dependências: a `libmentoria-dados` (base, markdown, png, jpeg, db, import), a `libmentoria-interface` (raster, font, render, ui, math, app), o `mentoria` (só a plataforma SDL3) e o `mentoria-agente` (docs/arquitetura.md, "Bibliotecas e executáveis"). O headless e os testes (`tests/test_<módulo>.c`) incluem todos os módulos que usam, numa unidade só.
- Uma biblioteca exporta só os cabeçalhos públicos que a unidade dela põe entre `#pragma GCC visibility push(default)` e `pop` (no Windows, o `.def` que o `build.sh` gera dos mesmos cabeçalhos); o resto fica escondido. Um módulo novo entra na biblioteca da camada dele; uma função que a plataforma passa a chamar direto precisa estar num cabeçalho exportado.
- A base fica só na biblioteca de dados (o estado dela é um só por processo): nenhuma outra unidade da distribuição inclui `base/base.c`.
- Cada módulo tem `src/<módulo>/<módulo>.h` (interface pública, a única coisa que outros módulos incluem) e `src/<módulo>/<módulo>.c` (inclui as partes da implementação, `<módulo>_<parte>.c`, se houver).
- Toda função é **declarada no header público** ou é **`static`**. `-Wmissing-prototypes` garante isso.
- Includes usam o caminho a partir de `src/`: `#include "font/font.h"`.
- Include guards clássicos (`#ifndef FONT_H`), não `#pragma once`.
- **Exceção: o SQLite** (código de terceiros) é uma unidade de compilação separada: `sqlite3.c` vira um objeto por compilador, sem as nossas flags de aviso nem sanitizers, que a biblioteca de dados, o headless e os testes levam junto (`build.sh`, `docs/dependencias.md`). `sqlite3.h` entra por `-isystem` e só o módulo `db` (e o teste dele) o inclui.

## Camadas

```
app ──► ui ──► render ──► base
 │       └───► font ──► raster ──► base
 ├───► raster (as imagens padronizadas de Materiais, as formas dos gráficos das notas)
 ├───► svg ──► font, raster (os desenhos das notas)
 ├───► db ──► base, markdown (e SQLite; o markdown confere as imagens das notas)
 ├───► markdown ──► base (o texto das notas, para o renderizador de documento)
 ├───► math ──► font (as fórmulas das notas)
 ├───► png ──► base (as imagens das notas)
 └───► jpeg ──► base
import ──► db, png, jpeg, base (os arquivos que as notas e as questões citam, decodificados)
platform/sdl3 ──► app, import, db, png (e SDL3; rede: a libcurl ou o WinHTTP do sistema)
platform/agente ──► db, base
platform/headless ──► app, import, db, markdown, png, jpeg
```

Uma camada só inclui as que estão abaixo dela. `base` não depende de nada; `render` não sabe que fontes existem; `app` não sabe que SDL existe; só `db` fala SQL e inclui `sqlite3.h` (o resto do programa vê tipos como `Db_Item` e `Db_Cargo`). Código específico de sistema operacional fica em `src/platform/` (a exceção é `base_file`, os arquivos, que a base implementa para os dois sistemas). `<windows.h>` nunca entra na unidade principal (os macros dele colidem com nomes comuns); se for preciso, vai numa unidade de compilação separada com uma interface C estreita: hoje `src/base/base_win32.c` (os arquivos, `base_file_win32.c`, e os processos filhos, `base_process_win32.c`, na biblioteca de dados), `src/platform/platform_win32.c` (o começo de todo `.exe` e a instalação registrada), `src/platform/sdl3/platform_net_winhttp.c` (a rede) e `src/platform/instalador_win32.c` (o instalador).

## Nomes

| O quê | Forma | Exemplo |
|---|---|---|
| Funções | `modulo_verbo_objeto`, minúsculas | `font_face_load`, `ui_node_begin` |
| Tipos | `Modulo_Nome` (base: só `Nome`) | `UI_Style`, `R_Box`, `Arena`, `Str8` |
| Constantes, enums, macros | `MAIÚSCULAS` com prefixo do módulo | `UI_SIZE_GROW`, `R_MAX_CLIP_DEPTH` |
| Variáveis e campos | `snake_case`, palavras inteiras | `line_height`, `glyph_count` |

Prefixos: `os_`/`platform_` (plataforma), `r_`/`R_` (render), `raster_`, `font_`, `math_`, `svg_`/`Svg_`, `ui_`, `png_`, `jpeg_`/`JPEG_`, `md_`/`Md_`/`MD_` (markdown), `db_`/`Db_`, `app_`. Identificadores em inglês; domínio do app em português (`APP_SCREEN_CRONOGRAMA`, `screen_questoes`). Comentários e mensagens em **português**, com acentuação correta.

## Memória

- Toda alocação vem de **arenas** (`base/base_arena.h`). `malloc`/`free` só existem dentro da implementação das arenas.
- Padrões: arena permanente por subsistema; arena do quadro (zerada a cada quadro); `scratch_begin`/`scratch_end` para temporários dentro de uma função. Quem recebe uma `Arena *` para o resultado aloca o resultado nela e nada mais.
- Ponteiros para memória da arena do quadro não sobrevivem ao quadro.
- A única alocação fora das arenas é a do SQLite, contida na conexão (`db_close` devolve tudo). O que o `db` devolve ao chamador (árvore, textos, erros) vem na arena dele.
- Sob o AddressSanitizer (builds de debug e testes), a parte livre das arenas fica envenenada: ler além da última alocação ou usar memória depois de `arena_pop_to`, `temp_end` ou `scratch_end` é acusado na hora.

## Strings

- `Str8` (ponteiro + tamanho), sempre UTF-8. Literais com `S8("...")`.
- Nunca dependa de `'\0'`; quando uma API C exigir, use `str8_to_cstr`.
- Não chame `setlocale`: o programa inteiro roda no locale "C".

## Erros

- **Bug do programa** (invariante violada, uso errado de API interna): `ASSERT`, que fica ligado também em release.
- **Dado de fora** (arquivo, fonte, PNG, evento do sistema, banco): validado e devolvido como erro com mensagem em português. Nunca `ASSERT` em dado de fora, nunca ler fora dos limites por causa de dado de fora.
- **Irrecuperável** (falta de memória, falha ao iniciar o vídeo): `base_fatal`.
- Funções que podem falhar devolvem o erro no próprio resultado (`Font_LoadResult`, `PNG_Decoded`) e são `[[nodiscard]]`.

## Animação

O contrato está em `ui.h` ("Movimento") e as decisões em `docs/arquitetura.md` ("Movimento").

- **Determinística:** o valor de uma animação só depende do relógio do quadro (`App_FrameInput.time_us`, o mesmo para o quadro inteiro), nunca de quantos quadros já passaram nem do relógio do sistema lido no meio do quadro. A mesma entrada dá sempre os mesmos pixels, no Linux e no Windows (curvas em `f32` sem função transcendental; o `./build.sh check` compara as capturas).
- **Só pelos tokens:** durações `UI_DURATION_*` e a curva única de `ui_motion`; nada de número solto de milissegundos numa tela. Toda animação tem fim (nada roda em laço), e `reduce_motion` zera todas as durações.
- **Chave estável:** anime por (id, propriedade) com o id do dado (a chave do item), não da posição. Animar não muda o layout de ninguém (fade, translate, `ui_reveal`).
- **Temporizadores não são animação:** o que precisa acontecer num instante (cronômetro, "Desfazer" que expira) pede `app_wake_at`; nunca quadros seguidos esperando o tempo passar.
- **A entrada nunca espera:** cliques e teclas valem desde o primeiro quadro, sobre o que está desenhado.
- Testes de tela conferem o estado assentado com e sem "Reduzir movimento" (pixels iguais).

## Comentários

- Comente o **porquê** e os contratos (unidades, limites, quem é dono da memória), não o que o código já diz.
- Cada header público abre com um parágrafo explicando o módulo.

## Testes

- Cada módulo tem `tests/test_<módulo>.c`, rodado por `./build.sh test <módulo>` com GCC e Clang sob AddressSanitizer e UBSan (vazamentos inclusive).
- Lógica nova não trivial (laço, parser, layout, rasterização) vem com teste.
- Entradas não confiáveis (fontes, PNG, JPEG) têm testes com dados corrompidos e truncados.
- Testes de imagem comparam pixel a pixel com referências em `tests/golden/` (lidas com `png_decode`); para regerar uma referência depois de uma mudança visual intencional, o teste aceita `--update-golden` (ex.: `out/test/clang/test_render --update-golden`, da raiz do repositório). Confira as imagens novas antes de aceitar.

- Todo controle se anota (`ui_semantic`, `ui.h`, "Semântica"): as peças do app já o fazem; um controle que a tela desenha à mão diz o papel, o nome e o estado dele. O passeio e `test_semantic_screens` acusam o que ficou sem papel ou sem nome.
- `TEST_ONLY=nome` roda só o teste desse nome (ex.: `TEST_ONLY=test_semantic_screens out/test/clang/test_app`).

## Atalhos conscientes

Quando uma limitação é aceita de propósito, ela fica registrada no código assim:

```c
// shortcut: <a limitação>, <quando vale a pena resolver>
```
