# Arquitetura do código

Como o MentorIA é feito por dentro: a linguagem e as decisões, as camadas, as bibliotecas e os executáveis, o build e a verificação, o que acontece na abertura, num quadro e quando um agente grava, e onde mexer. É um mapa para quem nunca viu o código; o banco tem o seu documento ([banco-de-dados.md](banco-de-dados.md)), e o detalhe do resto está no repositório do código, em `docs/arquitetura.md` (cada seção é citada aqui pelo nome), `docs/convencoes.md`, `docs/dependencias.md` e no parágrafo de abertura de cada cabeçalho público (`src/<módulo>/<módulo>.h`). Para operar o estudo do dono, a ferramenta basta ([README.md](README.md)); aqui está por que ela e o app se comportam como se comportam.

## O que é e por que assim

Software de estudo para concursos dirigido por agentes de IA (Claude Code, Codex, Gemini CLI), nativo para Linux e Windows (x86-64), escrito em **C23** (`-std=c23`, sem extensões GNU), com a interface inteira desenhada pelo próprio programa. A pasta de dados, o banco (`concurseiro.db`) e os formatos dos arquivos guardam o nome antigo, Concurseiro; os executáveis são `mentoria`, `mentoria-agente` e `mentoria-headless`.

O app **não decide nada**: registra e mostra. O agente monta o plano, o dono estuda pelo app, o app grava, o agente lê o histórico e ajusta. Dois objetivos guiam as decisões (`docs/arquitetura.md`, "Intenção"): baixo nível e desempenho (abrir rápido, responder em poucos milissegundos, não gastar CPU parado, ocupar poucos MB) e ser fácil de adaptar por agentes (código pequeno, uniforme e documentado; dados em SQLite e Markdown).

| Decisão | Escolha | Por quê |
|---|---|---|
| Linguagem | C23 | superfície pequena e uniforme, boa para transformar dados (fontes, pixels, layout); compila em segundos |
| Janela e entrada | SDL3, só para a janela, os eventos (teclado com acentos e IME, mouse, DPI, área de transferência) e a apresentação | os dois sistemas sem código de caso de borda; o desenho continua do programa |
| Desenho | rasterizador próprio em CPU (`src/render/`) | determinístico, sem driver de GPU, capturas sem janela; uma tela 1080p cheia de texto custa poucos ms |
| Interface | UI imediata com layout automático no estilo flexbox (`src/ui/`) | não há árvore de widgets para dessincronizar do estado: uma tela é uma função que descreve a árvore a cada quadro |
| Texto | motor TrueType próprio (`src/font/`), fontes embutidas com `#embed` | a mesma aparência em todo lugar, sem fontes do sistema; ícone é glifo de uma fonte |
| Dados | SQLite embutido (amálgama 3.54.1, unidade de compilação separada) | transacional; o agente lê com `sqlite3 -readonly`; o JSON dos agentes é validado no próprio SQLite |
| Notas | Markdown e fórmulas LaTeX com leitor e composição próprios (`src/markdown/`, `src/math/`) | os mesmos pixels do resto, sem JavaScript nem processo externo |
| Build | `build.sh`, uma unidade de compilação por biblioteca e por executável | sem CMake nem Make |
| Windows | compilação cruzada com mingw-w64 e o SDL3 oficial, conferida no Wine | o mesmo script faz os dois sistemas e compara os pixels; o MSVC não tem C23 |

Nada de framework nem de toolkit: em execução, o programa usa a libc, a libm, o SDL3 e, só a partir da primeira busca na rede, a libcurl (Linux) ou o WinHTTP (Windows); o SQLite vai ligado dentro. Não metas: navegador ou celular, recursos sociais, um modelo de IA dentro do app (o assistente conversa com a CLI do agente que o dono já usa), leitor de PDF próprio (o PDF abre no leitor do sistema), scripts complexos (árabe, CJK: os caracteres saem como o glifo do bloco, sem a composição da escrita).

## Camadas e módulos

```
app ──► ui ──► render ──► base
 │       └───► font ──► raster ──► base
 ├───► raster (as imagens padronizadas de Materiais, as formas dos gráficos das notas)
 ├───► svg ──► font, raster (os desenhos das notas)
 ├───► db ──► base, markdown (e o SQLite; o markdown confere as imagens das notas)
 ├───► markdown ──► base
 ├───► math ──► font (as fórmulas das notas)
 ├───► png ──► base
 ├───► import (só o pedido de análise de um edital: a cópia do PDF)
 └───► jpeg ──► base
import ──► db, png, jpeg, base (os arquivos que as notas e as questões citam, decodificados)
agente ──► db, import, base
platform/sdl3 ──► app, import, db, png (e o SDL3; a rede do sistema)
platform/agente ──► agente
platform/headless ──► app, import, db, markdown, png, jpeg
```

| Módulo | O que faz |
|---|---|
| `base` | tipos, `ASSERT`, arenas, strings `Str8` UTF-8, hash e SHA-256, matemática, cores, o vocabulário de entrada (`base_input.h`), o log, os arquivos (`base_file.h`: ler com limite, gravar e copiar de forma atômica, vigiar um arquivo; no Windows pelas APIs largas, `base_file_win32.c`) |
| `raster` | contornos (retas, curvas quadráticas e cúbicas; não-zero e par-ímpar) → máscara de cobertura A8 com antisserrilhado analítico; o traço (junções, pontas, tracejado), as transformações afins, a pintura em RGBA (cor sólida, degradês linear, radial e cônico) e os 28 modos de composição |
| `font` | TrueType: tabelas, métricas, cmap, kerning da GPOS, ligaduras da GSUB, moldagem simples, cache de glifos; os emoji coloridos (COLR v0 e v1, CPAL) e a apresentação do Unicode; a tabela MATH das fórmulas |
| `svg` | o SVG dos desenhos das notas: XML, CSS, caminhos, formas, texto, degradês, marcadores → imagem RGBA, com as cores do tema |
| `render` | comandos de desenho (caixas arredondadas com borda, máscaras, imagens, recortes) → pixels XRGB8888; os resumos por ladrilho que pintam só o que mudou e pulam o quadro igual; faixas paralelas; a reamostragem de imagem |
| `ui` | UI imediata: ids, layout, interação (hover, clique, foco, rolagem), movimento, texto, listas virtuais, campos de texto (UTF-8, seleção, IME, desfazer), modal e popover |
| `math` | LaTeX das notas → glifos posicionados e retângulos, pelo TeXbook |
| `markdown` | Markdown das notas → árvore com o intervalo de origem de cada nó (CommonMark 0.31.2, GFM, o dialeto) |
| `png`, `jpeg` | codificar e decodificar PNG (com inflate e deflate próprios); decodificar JPEG, já reduzido na IDCT |
| `db` | o banco: o esquema versionado, as importações, as leituras das telas, as gravações do dono, o diário de mudanças, as visões `v_*`, a leitura genérica da ferramenta (`db_agente.c`) |
| `import` | a importação fora do banco: ler o JSON com limite, ler e decodificar os arquivos que as notas e as questões citam, reconhecer o formato e chamar a importação certa do `db` |
| `app` | o estado, o tema, as oito telas, os componentes, o renderizador de documento das notas, os gráficos, as miniaturas; lê e grava pelo `db`; pede rede, abrir e o seletor de arquivo à plataforma |
| `agente` | a lógica do `mentoria-agente`: a tabela de operações, os argumentos, o JSON, o servidor MCP |
| `platform` | os `main`: `sdl3/` (o app com janela), `agente/` (a ferramenta), `headless/` (as capturas); `platform_win32.c` (o começo de todo `.exe`); `platform_links.c` (o que se confere antes de abrir um link ou buscar na rede) |
| `targets` | uma unidade de compilação por biblioteca e por executável (`mentoria_*.c`) e a identidade delas (`mentoria_bibliotecas.h`) |

As regras (`docs/convencoes.md`):

- **Uma camada só inclui as de baixo.** `base` não depende de nada; `render` não sabe que fontes existem; `app` não sabe que o SDL existe; só `db` fala SQL e inclui `sqlite3.h` (o resto vê tipos como `Db_Item` e `Db_Cargo`). O `db` não decodifica imagens: por isso a importação, que confere as imagens das notas e das questões, é um módulo acima dele.
- **Sistema operacional só em `src/platform/`** (exceções: os arquivos e os processos da base, `base_file` e `base_process`). O `<windows.h>` nunca entra na unidade principal; vai em unidades separadas de interface estreita (`base_win32.c`, que junta `base_file_win32.c` e `base_process_win32.c`; `platform_win32.c`; `platform_net_winhttp.c`).
- **Um módulo, um cabeçalho.** `src/<m>/<m>.h` é a interface pública (a única coisa que outro módulo inclui) e `src/<m>/<m>.c` inclui as partes `<m>_<parte>.c`. Toda função está no cabeçalho público ou é `static` (`-Wmissing-prototypes`). Includes a partir de `src/`, guardas clássicas. Telas grandes se dividem por responsabilidade (o Cronograma é `screens/cronograma.c` mais `cronograma_{dados,ligacoes,acoes,...}.c`), e `src/app/app.c` inclui todas as partes do app.
- **O SQL longo mora em `.sql`**, ao lado do C, embutido com `#embed`: as migrações, o esquema base (`src/db/db_esquema_<n>.sql`) e as importações (`db_importar_*.sql`).
- **Nomes**: funções `modulo_verbo_objeto`, tipos `Modulo_Nome`, constantes em maiúsculas com o prefixo do módulo; identificadores em inglês, o domínio em português (`APP_SCREEN_CRONOGRAMA`); comentários e mensagens em português, com acentos.

## Bibliotecas e executáveis

```
mentoria (janela, SDL3)   mentoria-headless (capturas)   mentoria-agente (console, agentes)
          \                (unidade única,                          |
   libmentoria-interface    fora do pacote)                         |
   (raster, font, render, ui, math, app, as fontes)                 |
                         \                                          |
             libmentoria-dados (base, markdown, png, jpeg, db, import, o SQLite)
```

| Unidade (`src/targets/`) | Vira | Leva | Exporta |
|---|---|---|---|
| `mentoria_dados.c` | `libmentoria-dados.so`, `mentoria-dados.dll` | base, markdown, png, jpeg, db, import e o SQLite ligado dentro | os cabeçalhos públicos desses módulos; nada do SQLite |
| `mentoria_interface.c` | `libmentoria-interface.so`, `mentoria-interface.dll` | raster, font, render, ui, math, app e as fontes embutidas | só `app.h` |
| `mentoria.c` | `mentoria`, `mentoria.exe` | só a plataforma SDL3 (janela, entrada, apresentação, rede; o `--importar` sem janela nem vídeo) | — |
| `mentoria_agente.c` | `mentoria-agente`, `mentoria-agente.exe` | o `main` do console e o módulo `agente`, só sobre a biblioteca de dados (sem SDL, sem fontes, sem rede) | — |
| `mentoria_headless.c` | `mentoria-headless`, `mentoria-headless.exe` | todos os módulos numa unidade só; ferramenta de desenvolvimento, fora do pacote | — |

- **Unidade única por parte.** O inlining continua dentro de cada biblioteca e de cada executável, e as chamadas entre eles são grossas (a plataforma chama o app uma vez por quadro; o app chama o banco uma vez por carga ou ação). Uma biblioteca por domínio foi descartada: todos dividem a conexão, o esquema, as transações e o estado do app. O SQLite é a exceção: um objeto à parte.
- **A base existe uma vez por processo**, na biblioteca de dados: o log, o gancho do erro fatal e as arenas de rascunho de cada thread (`thread_local`) não se duplicam (o check confere).
- **Só a API pública sai.** No Linux, `-fvisibility=hidden` e um `#pragma GCC visibility push(default)` em volta dos cabeçalhos públicos; no Windows, o `build.sh` gera o `.def` das funções declaradas nesses cabeçalhos (o `-aux-info` do GCC); o check compara as duas listas.
- **Versão de ABI**: os 16 primeiros dígitos do SHA-256 dos cabeçalhos públicos de cada biblioteca (o `build.sh` calcula; a da interface inclui a dos dados). A primeira linha do `main` compara com a sua: diferente, é uma instalação misturada, e o programa sai com 1 e "instale o MentorIA inteiro de novo". Uma biblioteca que falta, ou sem uma função usada, o carregador recusa antes do `main` (no Linux, código 127; o release resolve tudo na partida, `BIND_NOW`). `mentoria-agente --versao` mostra a ABI da de dados. A versão do programa é `VERSAO` no `build.sh` (hoje 0.1.0).
- **RUNPATH** `$ORIGIN/../lib/mentoria` nos executáveis e `$ORIGIN` na interface: o build (`out/<modo>/bin`, `out/<modo>/lib/mentoria`), o pacote e a instalação têm o mesmo layout. Copie a árvore inteira, nunca um binário sozinho.
- **Windows.** As DLLs ficam ao lado do `.exe`, e o `main` começa por `SetDefaultDllDirectories` (`platform_win32.c`): toda DLL carregada depois só vem do System32. Todo `.exe` leva o manifesto (`assets/icon/mentoria.manifest`, pelo `mentoria.rc` com o ícone e a versão): a página de código vira UTF-8 (o `argv` e o `fopen` falam UTF-8), o DPI é PerMonitorV2, os caminhos longos valem. A ferramenta e o headless são de console (a ferramenta troca a saída do console para UTF-8 enquanto roda); `mentoria.exe` é de janela, e a saída do `--importar` dele só aparece redirecionada. A janela recebe os pixels sem GPU: a superfície de janela do SDL (o GDI no Windows, o XShm no X11) e, no Wayland, buffers `wl_shm` numa subsuperfície (`platform_present.c`, `platform_wayland.c`); a variável `MENTORIA_RENDERER` força um `SDL_Renderer` (opengl, vulkan, direct3d11...). **Validado só no Wine** (11.x).
- **Sem arquivos de apoio.** As fontes, os ícones e as imagens dos tipos de material vão na interface (`#embed`), o SQL na de dados, o ícone da janela na plataforma: em execução, o programa lê o banco e os arquivos que importa ou que o dono escolhe.
- **Pacote e instalação.** `./build.sh dist` monta, do release, `out/dist/linux-x86_64/` e `out/dist/windows-x86_64/` (despidos, os símbolos de depuração à parte, `SHA256SUMS`, sem o headless) e, em `out/dist/github/`, os dois como arquivos para os releases (`MentorIA-<versão>-linux-x86_64.tar.gz`, `MentorIA-<versão>-windows-x86_64.zip` e o `SHA256SUMS`). O pacote do Linux leva o `instalar.sh` (`scripts/instalar.sh`): confere o que o app precisa do sistema (a glibc 2.34, a SDL3 3.2, a libcurl 8, o `xdg-open`, o portal ou o `zenity`), instala o que falta pelo gerenciador de pacotes (pacman, apt, dnf ou zypper) e copia o pacote para `~/.local`, cada arquivo por um temporário e um `mv`, só nos caminhos do MentorIA; `--desinstalar` tira. O do Windows leva tudo na pasta. `./build.sh install` passa pelo mesmo script (com `--sem-pacotes`) em `$PREFIX`; a pasta de dados nunca é tocada. Teste só num prefixo temporário: `PREFIX=/tmp/prefixo ./build.sh install`.
- **Endurecimento do release**: `_FORTIFY_SOURCE=3` e o protetor de pilha; no Linux, também a sondagem da pilha, o CET, o RELRO total, a pilha não executável e a coleta de seções sem uso; no Windows, o ASLR de alta entropia, o DEP e a libssp estática.

## Como se constrói e se verifica

Um script só, `build.sh`; o cabeçalho dele documenta cada comando.

| Comando | O que faz |
|---|---|
| `./build.sh` (`debug`) | as bibliotecas e os executáveis com `-O0 -g3`, ASan e UBSan, em `out/debug/` |
| `./build.sh release` | o mesmo com `-O2 -g -march=x86-64-v2` e o endurecimento, em `out/release/`; com o Clang, guiado pelo perfil de uso (PGO: um release instrumentado roda as capturas, a ferramenta e o app, e o final compila com os contadores; refeito só quando o código muda, `PGO=0` desliga) |
| `./build.sh test [módulo...]` | compila e roda `tests/test_<módulo>.c` com GCC e Clang, sob ASan e UBSan (vazamentos inclusive) |
| `./build.sh rapido` | o formato, o app em debug e todos os testes, só com o Clang: o ciclo dos ajustes pequenos |
| `./build.sh check` | a verificação completa (abaixo): verde = pronto |
| `./build.sh shots` | as capturas de todas as telas, sem janela, em `out/shots/*.png` |
| `./build.sh windows` | `out/windows/`: os três `.exe`, as duas DLLs e a `SDL3.dll` (mingw-w64, release) |
| `./build.sh dist`, `install` | os pacotes e os arquivos dos releases; o pacote do Linux em `$PREFIX` |
| `./build.sh fuzz <módulo> [s]` | o libFuzzer do Clang (ASan e UBSan) sobre `markdown`, `math`, `png`, `jpeg`, `font` ou `importar` (os arquivos dos agentes, pela importação inteira) |
| `./build.sh passeio [passos] [semente]` | o passeio aleatório: um usuário sorteado usa o app inteiro, sem janela; `passeio repetir` e `reduzir` refazem e encolhem um registro que falhou |
| `./build.sh volume [grande\|massivo\|ambos]` | os bancos de anos de uso e as medidas do programa inteiro (abaixo, "Os testes") |
| `./build.sh qualificacao` | a qualificação de lançamento (horas): o check, o volume grande com os tetos de `tests/limites.tsv`, os fuzzers por tempo e o passeio longo |
| `./build.sh tidy`, `format [--check]`, `test-wine`, `clean` | o clang-tidy; o clang-format; os testes que passam pelo sistema, no Wine; apaga `$OUT` |

Tudo compila com `-std=c23 -ffp-contract=off` e as flags de aviso do `build.sh` (`WARNINGS`, com `-Wconversion` e `-Werror`), sem nenhum aviso no GCC, no Clang e no mingw-w64; o `clang-tidy` e o `clang-format` passam. O release exige uma CPU x86-64-v2. O SQLite é compilado uma vez por compilador (`out/obj/<compilador>/sqlite3.o`, refeito só quando a fonte, as flags ou o compilador mudam), sem as nossas flags de aviso nem sanitizers, em `-O2`, com as opções de app embarcado (entre elas `SQLITE_THREADSAFE=0`, sem mutexes, e `SQLITE_OMIT_LOAD_EXTENSION`: o banco nunca carrega código de fora). As variáveis: `OUT` (com outros agentes trabalhando, a sua pasta: `OUT=out/<seu-nome> ./build.sh test font`), `CC` (padrão `clang`), `JOBS` (trabalhos ao mesmo tempo: um a cada 1,5 GB de memória livre, entre 2 e os núcleos) e `PREFIX`.

**O check** (`cmd_check`) roda em três levas de trabalhos em paralelo, cada um com o log em `$OUT/trabalhos/`:

| Leva | O quê |
|---|---|
| antes | `format --check`; o exemplo de [conteudo/plano.md](conteudo/plano.md) igual a `tests/dados/ia-exemplo.json`; o SQLite de cada compilador |
| 1. compilar | debug e release com o Clang e com o GCC, o Windows, todos os testes com os dois compiladores, os fuzzers |
| 2. testar | as suítes (as longas em fatias), o clang-tidy, e os testes `base`, `db`, `crono` e `app` compilados para Windows e rodados no Wine |
| 3. o programa real | a importação pelo app real (Linux e Wine); o smoke do debug e do release no vídeo offscreen (Cronograma, Edital e Materiais, 3 quadros); o log em arquivo (a rotação, os descritores, a pasta sem permissão); a libcurl fora da abertura; o `.exe` com janela no Wine; as bibliotecas (a base única, a exportação, o RUNPATH, a ABI, o rascunho por thread, a DLL plantada); o roteiro do `mentoria-agente` (Linux e Wine); a rede sob demanda (num espaço de nomes sem rede, `unshare`); o pacote e a instalação num prefixo temporário (a glibc mínima, o que instalou rodando de `/`); as variantes de capturas do Linux e do Windows, idênticas byte a byte |

Nos ajustes pequenos, cada um passa pelo `rapido`, e o `check` roda uma vez no fim da leva.

**Dependências fixadas** (a origem, a licença e o SHA-256 de cada uma estão em `docs/dependencias.md`):

| Dependência | Versão | Como entra |
|---|---|---|
| SQLite | 3.54.1 | amálgama oficial baixada para `out/third_party/sqlite/`, com o SHA-256 conferido |
| SDL3 | 3.4.20 no Windows; a do sistema (3.4.x) no Linux | o pacote oficial mingw em `out/third_party/sdl3-mingw/`, SHA-256 conferido, com a `SDL3.dll` junto; `pkg-config sdl3` |
| libcurl (Linux), WinHTTP (Windows) | a do sistema (libcurl 8.x) | carregadas na primeira busca (`dlopen`; `LoadLibraryExW` do System32); da libcurl, o build só usa os cabeçalhos |
| fontes, ícones, dados Unicode | Inter 4.1, Literata 3.103, JetBrains Mono 2.304, STIX Two Math 2.13, Font Awesome Free 7.3.1, Unicode 17.0.0 | em `assets/fonts/` (recortadas e convertidas por `scripts/`) e em `src/markdown/markdown_tabelas.c`, embutidas |

**O Wine** é onde o Windows é conferido: os testes que passam pelo sistema, a ferramenta com um argumento acentuado, o `.exe` com janela e as capturas comparadas com as do Linux. Ele não repassa as variáveis `SDL_*` ao programa: defina-as dentro dele (`wine cmd /c "set SDL_VIDEO_DRIVER=offscreen&& set LOCALAPPDATA=out\estado-wine&& out\windows\mentoria.exe --banco teste.db --frames 3"`); o `--importar` e o `mentoria-agente.exe` rodam direto com `wine`. Nunca rode de propósito no Wine um programa que cai: o depurador dele fica preso esperando.

**Compatibilidade** (o detalhe em `docs/arquitetura.md`, "Compatibilidade"): o pacote do Linux pede a glibc 2.34 (o check recusa um binário que peça mais: `check_glibc`; o `-fno-math-errno` evita o `sqrtf` novo da glibc) e a SDL3 3.2.0 do sistema, e roda de qualquer pasta pelo RUNPATH; o Windows pede o 10 1903 e só foi visto no Wine (o vídeo offscreen; o GDI de verdade não). Os `.exe` ignoram um `TZ` do ambiente (o CRT leria `America/Sao_Paulo` como UTC) e seguem o fuso do sistema, como a janela. Os testes do banco, da ferramenta e do cronograma passam em `C`, `pt_BR.UTF-8` e `tr_TR.UTF-8` e nos fusos UTC, São Paulo e Tóquio (o programa nunca chama `setlocale`; os instantes ficam na hora local). Na importação, o `.md` com CRLF vira LF, os acentos decompostos (NFD) viram a letra pronta e um arquivo citado com outra caixa que a gravada é recusado também no Windows. Caminhos com acento, espaço e mais de 260 caracteres passam no Linux e no Wine (num Windows de verdade, acima de 259 dependem dos caminhos longos do sistema).

Para ver a interface sem abrir janela, as capturas (`./build.sh shots`); para exercitar o executável real, o vídeo offscreen com banco e log temporários: `SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME=/tmp/estado out/debug/bin/mentoria --banco /tmp/teste.db --frames 3`; um Wayland de verdade, num KWin virtual (`docs/arquitetura.md`, "Apresentação sem GPU").

## Como opera

### A abertura

1. `app_create` sem banco: só as fontes, os ícones e o estado, o bastante para desenhar.
2. Uma thread (`platform_db_job`) abre o banco e roda as migrações pendentes (antes delas, a cópia de segurança em `<pasta do banco>/backup/`); logo que ele abre, outra (`platform_db_preload`) lê o arquivo inteiro em sequência (até 512 MB), para as leituras seguintes acharem o banco no cache do sistema. A principal anima a janela sem moldura da marca (`app_splash_frame`), com a barra do carregamento real: o banco vale 40%, as preferências e o edital 10%, a janela e o primeiro quadro 20%, a preparação das telas 30%. Nunca um relógio.
3. A thread do banco termina, e `app_attach_db`, na principal, grava a marca de fechamento sujo (`db_mark_open`, que `app_destroy` apaga: é o `app_aberto` do `mentoria-agente estado`), lê as preferências, carrega o edital ativo inteiro na memória (`db_load_cargo`) e entrega os simulados cujo tempo acabou com o app fechado. A plataforma liga o vigia.
4. A janela do app nasce oculta e desenha o primeiro quadro (o Cronograma do dia de estudo); depois, cada tela se prepara (`app_prepare`). As etapas curtas vão juntas num quadro da abertura, até 12 ms de trabalho; uma longa segue sozinha, e a abertura continua animando.
5. Com tudo pronto, a barra aparece cheia, a janela do app aparece e a da marca fecha: a abertura fica só o que o carregamento precisa. `app_splash_end` devolve o que só a abertura usava, e o `malloc_trim` (glibc) devolve ao sistema o que ela e a thread do banco soltaram.

Se o banco não abre, o app abre mesmo assim e mostra o motivo. Ao fechar, a janela some, o vigia para, `app_destroy` tenta mais vezes o que ficou na fila das gravações, o banco fecha depois do app e a rede por último (`docs/arquitetura.md`, "Abertura" e "Fluxo dos dados").

### Um quadro

```
plataforma  dorme no SDL_WaitEvent (ou até o wake_at_us pedido; com animação, até o próximo vsync)
            drena os eventos → Input (base_input.h); o relógio em µs e a data local → App_FrameInput
app_frame   1. o tick de todas as telas (ações adiadas, relógios) e o teclado (os atalhos do app,
               depois o input da tela atual)
            2. o passo de dados (app_data_step): o diário, a fila das gravações, o edital relido;
               as respostas da rede
            3. a escala, o tema e a geometria do quadro; o load da tela atual (só o que ficou velho)
            4. r_begin → o fundo → ui_begin → app_shell (o menu, a moldura, build e overlay da tela)
               → ui_end (layout, comandos de desenho) → r_end_canvas (os pixels, ou nenhum)
            5. os cliques viram estado (aparecem no quadro seguinte); preferências; despertares
plataforma  sobe para a textura o que foi pintado, apresenta (vsync), guarda animating e wake_at_us
```

- **Parado, zero CPU.** Sem animação nem despertar pedido, a plataforma dorme no `SDL_WaitEvent`. O app pede quadros só enquanto anima, e despertares só para o que tem hora (o relógio da prova, o "Desfazer" que some em 5 s, a virada do dia de estudo).
- **Nenhuma consulta durante a construção.** Cada tela lê o que mostra no `load`, antes de `ui_begin`; `build` e `overlay` só leem memória (o teste `test_nucleo_no_db_in_build` conta as consultas da conexão com `App.building`). As gravações acontecem nas ações (clique, tecla), que a UI imediata resolve durante a construção.
- **UI imediata.** Entre os quadros, a UI guarda só um cache por id (o retângulo do quadro anterior, a rolagem, o foco, os valores animados). `ui_begin` resolve hover, clique, foco e rolagem com os retângulos do quadro anterior; `ui_end` calcula o layout e emite os comandos. Os estilos são em dp, e todo retângulo final cai em pixel inteiro.
- **Quadro igual.** Antes de pintar, o render calcula um resumo de 64 bits do quadro (o tamanho, o fundo, cada comando com o recorte, as máscaras e os pixels das imagens; das imagens com id, como o fundo e as miniaturas em cache, só a identidade). Igual ao do que o alvo já mostra, nada é pintado e a janela nem recebe nada: é o caso de quase todo evento, como o mouse andando dentro de um botão. E o resumo é por ladrilho de 128 × 32: o quadro que muda pouco pinta só os ladrilhos que mudaram, e a plataforma manda à tela só esse retângulo (`App_FrameOutput.dirty`), com os mesmos pixels da pintura inteira (os testes comparam quadro a quadro).
- **Sem GPU até a tela.** O app pinta na CPU e a janela recebe os pixels pelo caminho do sistema (`wl_shm` no Wayland, a superfície de janela no X11 e no Windows): nenhum driver de vídeo é carregado, o que poupa a memória dele e o tempo de abri-lo.
- **Faixas paralelas.** O render não cria threads: a plataforma empresta um executor (`R_Executor`), e o que há a pintar (de um quarto de megapixel para cima) vai em faixas de linhas, até duas por thread, de pelo menos 32 linhas, com os mesmos pixels de uma thread só (o teste compara, também sob o ThreadSanitizer). O headless roda as faixas em sequência.
- **Texto moldado entre quadros e listas virtuais.** A UI guarda os textos já moldados em duas gerações, a deste quadro e a do anterior (`ui_text.c`); as listas longas (`ui_list_begin`) constroem só os itens que aparecem, com meia tela de folga.
- **Movimento.** Cinco durações (`UI_DURATION_*`, de 100 a 400 ms) e uma curva só; o valor animado fica preso a (id, propriedade) e só depende do relógio do quadro, então a mesma entrada dá os mesmos pixels. Toda animação acaba, e "Reduzir movimento" zera as durações.
- **O Bitmap é a única fronteira** entre o app e a plataforma: por isso o headless desenha exatamente os pixels da janela.

A interface acompanha a janela: a cada quadro, `app_frame` calcula os pixels por dp (a escala do sistema × o zoom das Configurações × o ajuste da janela, `app_window_fit`, em passos de 1/40 entre 0,8 e 2,5; 0,875 na janela de referência, 1920 × 1040). A plataforma só entrega o alvo em pixels e a escala do sistema; o headless e os testes passam pelo mesmo caminho (`--size`, `--scale`).

### As telas

São oito: Cronograma (em que o app abre), Edital, Notas, Questões, Materiais, Simulados, Evolução e Configurações, uma linha cada na tabela `APP_SCREENS` (`src/app/app_screens.c`). `app.c` e `app_shell.c` só percorrem a tabela: uma tela nova é escrever os ganchos de `App_ScreenInfo` (`src/app/app_internal.h`) e acrescentar uma linha.

| Gancho | Quando | O quê |
|---|---|---|
| `domains` | — | os domínios do diário que a tela mostra |
| `load(app, entering, stale)` | antes de `ui_begin`, só na tela atual | lê do banco para a memória dela: ao entrar e quando um domínio dela mudou |
| `build`, `overlay` | entre `ui_begin` e `ui_end` | a coluna e o que fica preso por cima dela; só memória |
| `input` | antes da construção | as teclas que os atalhos do app não usaram e o clique direito |
| `tick`, `schedule` | todo quadro, em qualquer tela | as ações adiadas dos cliques e os relógios; os despertares |
| `undo` | `Ctrl+Z` e o "Desfazer" do aviso | diz se há o que desfazer e desfaz |
| `invalidate` | o edital relido no lugar | remapeia os índices das matérias (a árvore velha vai sair) |
| `destroy` | `app_destroy` | as arenas e os documentos da tela |

As ações que trocam o que o quadro em curso ainda desenha (abrir uma bateria, entregar um simulado, trocar o edital em estudo, enviar um pedido) ficam para o `tick` do quadro seguinte. O dia de estudo é calculado a cada quadro pelo relógio local (vira na preferência `dia_vira_as`, à meia-noite por padrão), e o app acorda na virada, sem polling.

### Os dados no app

- **Entrar.** O conteúdo dos agentes entra por importação: `import_json` (`src/import/`) reconhece o formato e chama `db_import_*`, que valida o JSON inteiro no SQLite e grava numa transação (tudo ou nada). O progresso do dono fica preso às chaves e sobrevive à reimportação. O `mentoria --importar`, o headless e a ferramenta importam pelo mesmo código.
- **Ler.** O edital ativo fica inteiro na memória do app; as outras telas leem a sua parte no `load` (o Cronograma, ~0,6 ms para 7 dias), ao entrar e quando um domínio delas muda.
- **Gravar.** O que o dono faz (marcar, estudar, revisar, favoritar, responder...) grava primeiro no banco e só então muda a memória: se o banco recusar, a tela não muda e um aviso discreto dá o motivo. A gravação do próprio app sobe na hora a geração do domínio dela (`app_wrote`).

### Quando um agente grava

O banco é o canal entre o app e os agentes, cada um na sua conexão e no seu processo: nada de soquete nem servidor (`docs/arquitetura.md`, "App aberto").

```
agente ──► banco (WAL) ◄── app
             │ o -wal muda
plataforma: vigia (inotify / ReadDirectoryChangesW) ──acorda──► app_frame (db_changed)
app_db_poll: PRAGMA data_version mudou? → db_changed_domains(desde o último id) → App.gens++
          → as telas que mostram um domínio velho releem no passo de dados (load)
          → o edital mudou, ou o edital em estudo trocou → app_cargo_reload (no lugar)
          → um "avisar" do agente → o aviso discreto (db_load_notice)
```

- **O vigia.** A plataforma vigia o arquivo `-wal` do banco (`file_watch_*`, `base_file.h`: o inotify na pasta dele no Linux, `ReadDirectoryChangesW` no Windows) numa thread que só acorda o laço; parado, o app segue sem gastar CPU. Sem vigia (o sistema recusou, o banco em memória, o headless), o app confere a cada 2 s com a janela visível. Também confere ao ganhar o foco, ao trocar de tela e depois de uma falha de gravação.
- **As gerações.** `App.gens[Db_Domain]` só cresce, uma por domínio do diário (edital, cronograma, material, nota, questão, bateria, simulado, observação, configuração, pedido); as gravações de outro processo chegam pelo diário (`mudanca`). Cada tela guarda a geração que viu de cada domínio (`App.seen`); a que ficou para trás recebe `stale` no `load` e relê.
- **O edital no lugar.** `app_cargo_reload` lê o cargo numa arena nova e devolve, pela chave, o que o dono tinha aberto (as matérias abertas, o foco da árvore); as telas remapeiam os índices (`invalidate`), e só então a arena velha sai. Com o popup de Materiais aberto, espera ele fechar.
- **Os recados.** `avisar` grava no diário o aviso que o app mostra; `atualizar` grava uma linha por domínio, e todas as telas releem; `mostrar` grava a tela e o alvo (`db_load_show` lê o último), e o app os aplica no fim do quadro como um clique do dono (`app_agent_show_apply`, `app_screens.c`), esperando ele sair de um popup, de uma bateria ou da prova de um simulado.

### Banco ocupado: a fila das gravações

O SQLite aceita um escritor por vez; as escritas usam `BEGIN IMMEDIATE`, e o WAL faz quem lê nunca esperar quem escreve. O app espera a trava 250 ms (`DB_ROLE_APP`); a ferramenta e o `--importar`, até 10 s (`DB_ROLE_TOOL`; sem a trava, a ferramenta sai com 3). Com um agente segurando a trava além dos 250 ms (`DB_FAILURE_BUSY`), `app_write` copia a gravação para a fila (`App.writes`), e o passo de dados a refaz, na ordem, a cada 250 ms, sem esperar a trava: o quadro não fica preso enquanto o agente importa. A tela só mostra o que foi gravado; passado 1 s, o aviso diz que o banco está em uso, e ao esvaziar, "Tudo gravado.". Ao fechar, oito tentativas esperando a trava (cerca de 2 s); o resto vai para o log (teste: `test_nucleo_write_queue_busy`). Por isso nunca segure uma transação de escrita por fora: o `sqlite3` só com `-readonly`.

### Quanto custa

Despidos, o `mentoria` e o `mentoria-agente` são executáveis finos (centenas de KB); o peso está nas bibliotecas: a de dados (com o SQLite) e a de interface (com as fontes). Um quadro do Cronograma em 1920 × 1040 se pinta em cerca de um milissegundo, e o quadro igual não se pinta. Parado, o app não desenha nada e gasta o mesmo de um programa vazio. As medidas e o método estão em `docs/arquitetura.md`, "Bibliotecas e executáveis" e "Movimento".

## Memória, threads, texto, imagens e rede

### Memória e erros

- **Arenas em todo lugar** (`base/base_arena.h`): alocar é avançar um ponteiro, liberar é voltar a uma posição ou zerar; `malloc` e `free` só existem dentro das arenas. O app tem uma arena permanente, uma de quadro (zerada a cada quadro: ponteiro para ela não sobrevive a ele) e arenas por papel (o edital carregado, a árvore, o desfazer, o aviso, as de cada tela), reaproveitadas inteiras quando o papel se renova; os temporários usam o rascunho da thread (`scratch_begin`, `scratch_end`; o primeiro bloco do rascunho é de 1 MiB, menor que uma página enorme transparente do Linux). Liberar devolve os blocos ao malloc, menos o maior (até 64 MiB), guardado para o próximo que faltar. Sob o ASan, a parte livre das arenas fica envenenada. A composição do processo e o que cada parte custa: `docs/arquitetura.md`, "Memória" ("O piso do processo").
- **Caches com orçamento**: os glifos, 32 MiB (o cache se esvazia no começo de um quadro quando passa); as miniaturas e as imagens das notas, 24 MiB (uma arena por imagem, já no tamanho da tela; sai a menos usada). A janela guarda o alvo entre os quadros (8 MB em 1920 × 1040), o preço de pular o quadro igual. As exceções às arenas: o SQLite aloca dentro da conexão (`db_close` devolve tudo), e a libcurl ou o WinHTTP, dentro da sessão de rede.
- **Erros**: bug do programa é `ASSERT`, ligado também no release; dado de fora (arquivo, fonte, imagem, evento, banco) é validado e volta como erro com mensagem em português, nunca `ASSERT` nem leitura fora dos limites; o irrecuperável (sem memória, sem vídeo) é `base_fatal`. Uma função que pode falhar devolve o erro no resultado e é `[[nodiscard]]`.
- **Texto** é `Str8` (ponteiro e tamanho), sempre UTF-8, sem depender de `'\0'`; o programa roda no locale "C". No Windows, os caminhos viram UTF-16 nas APIs largas (`base_file_win32.c`).

### Threads

| Thread | Onde | O que faz |
|---|---|---|
| a principal | a plataforma | os eventos, `app_frame` e todo o estado do app: o app nunca é tocado por duas threads |
| desenho | `Platform_Pool` em `platform_sdl3.c` | uma por núcleo lógico, até 8 contando a principal; pintam as faixas do quadro e a ampliação do fundo, sem alocar nada (cada faixa recebe pronto o que usa), e dormem numa condição entre os quadros |
| banco | `platform_db_job` | abre e migra o banco durante a abertura; termina antes de `app_attach_db` |
| leitura do banco | `platform_db_preload` | lê o arquivo do banco em sequência logo que ele abre (até 512 MB), para o cache do sistema; não toca a conexão |
| vigia do banco | `platform_watch_thread` | dorme na vigia do `-wal` e só acorda o laço |
| rede | `platform_net_curl.c`, `platform_net_winhttp.c` | nascem na primeira busca: no Linux, uma thread no `curl_multi_poll`; no Windows, uma por busca em andamento |

Uma conexão do SQLite é usada por uma thread de cada vez (ele é compilado sem mutexes): a do app abre na thread do banco e passa à principal quando ela termina. A ferramenta não cria threads para o banco: a conexão fica na thread que conduz a operação (no Windows, o runner do assistente tem a thread que alimenta a entrada da CLI, `base_process_win32.c`, sem tocar no banco).

### Texto e fontes

As fontes ficam em `assets/fonts/` e entram com `#embed` (`src/app/app_fonts.c`): Inter 4.1 (a interface), Literata (os títulos e o texto das notas), JetBrains Mono (o código das notas), STIX Two Math recortado (as fórmulas) e o Font Awesome Free convertido para TrueType (os ícones). O `font` lê TrueType estático (cmap 4 e 12, glifos simples e compostos, kerning de pares da GPOS, a tabela MATH), ignora o hinting e rasteriza pelo `raster`, com antisserrilhado analítico e posição subpixel na horizontal; o cache de glifos tem a chave (face, glifo, tamanho em 1/64 px). A moldagem é simples: sem GSUB (ligaduras), sem scripts complexos, sem CFF nem fontes variáveis.

### Notas: Markdown, fórmulas e o documento

- `src/markdown/`: o algoritmo do spec, como o cmark (os blocos linha a linha, depois o inline), com CommonMark 0.31.2 (os 652 exemplos idênticos byte a byte), GFM e o dialeto das notas (matemática, chamadas, `<details>`, HTML seguro, rodapés). Cada nó guarda o intervalo na origem, e o tempo é linear também nos casos patológicos.
- `src/math/`: LaTeX → átomos do TeXbook → a composição do apêndice G com as constantes OpenType MATH da fonte → glifos e retângulos em ems. Poucos µs por fórmula, sem cache.
- `src/app/app_doc*.c`, o renderizador de documento, fica no `app` porque depende do tema, das fontes, dos ícones e do cache de imagens. Compõe a árvore uma vez em caixas com o desenho já em pixels (vale enquanto a largura, a escala e o tema não mudam); cada quadro só soma as alturas e desenha o que aparece. A face de cada caractere sai de uma cadeia de reserva (a do estilo, a Inter do mesmo peso, a de matemática, as de símbolos, a mono, a de emoji colorido e a do último recurso, que dá a todo caractere um glifo), e uma sequência de emoji vira um glifo só, colorido. Faz também a seleção e a cópia de texto, os gráficos do bloco `grafico` (`app_chart.c`, que a Evolução também usa), os desenhos do bloco `svg` (pelo módulo `svg`) e o estudo ativo (os cartões, os testes e as lacunas, `app_doc_estudo.c`), cujo estado fica na sessão.
- Para quem escreve notas: o dialeto e as fórmulas em [conteudo/markdown.md](conteudo/markdown.md), o guia em [conteudo/notas.md](conteudo/notas.md).

### Imagens

`png` codifica (as capturas, as referências dos testes) e decodifica (as imagens das notas), com inflate e deflate próprios e saída determinística. `jpeg` decodifica as miniaturas do YouTube (que ficam no banco como os bytes JPEG que vieram) e as imagens JPEG das notas: baseline e progressivo, já reduzido a 1/2, 1/4 ou 1/8 na IDCT, com os mesmos pixels da libjpeg-turbo (o teste compara byte a byte). A importação decodifica cada imagem citada antes de aceitar o arquivo; o app decodifica cada uma uma vez por tamanho de tela, só quando ela aparece (`app_images.c`). Os dois tratam o arquivo como hostil (todo tamanho e marcador conferido, limites de dimensão) e têm fuzzers.

### Rede, abrir e escolher arquivo

- A rede é da plataforma, nunca do app: o app pede um GET com um id no `App_FrameOutput` e recebe a resposta num quadro seguinte. A tela de Materiais pede ao oEmbed do YouTube (título e canal) e a `i.ytimg.com` (a miniatura), e a busca de atualizações (`app_atualizacao.c`, `docs/versoes.md`) ao último release do MentorIA na API do GitHub; outra URL é recusada sem tocar a rede (`platform_fetch_allowed`, `platform_links.c`). Sem cookies, conta nem chave de API; 10 s por busca, o corpo até 64 KiB (JSON), 1 MiB (imagem) ou 256 KiB (o release), sem redirecionamentos, até 3 buscas juntas.
- **Sob demanda**: o executável não é ligado à biblioteca de rede, e a primeira busca carrega a libcurl 8 ou o WinHTTP. Sem a libcurl, o motivo vai uma vez para o log e toda busca volta "sem conexão": o app segue. O headless e os testes não têm rede (o headless responde de um manifesto, `--rede`).
- Abrir um link ou um arquivo (`SDL_OpenURL`, sem shell, recusando programas) e o seletor de arquivo nativo (`SDL_ShowOpenFileDialog`, assíncrono) também são da plataforma.

### Diagnóstico e determinismo

- O `mentoria` com janela grava o log em `$XDG_STATE_HOME/mentoria/mentoria.log` (`~/.local/state/mentoria/`) ou `%LOCALAPPDATA%\MentorIA\mentoria.log`, trocado ao passar de 1 MiB: o banco que não abriu, a rede indisponível, o renderizador trocado, o tempo do primeiro quadro, o erro fatal. O `--importar`, a ferramenta e o headless escrevem só no stderr.
- **Os mesmos pixels nos dois sistemas**: `-ffp-contract=off`, nada de `-ffast-math`, nenhuma função transcendental nos caminhos de desenho (`sqrtf`, `floorf` e afins são exatas; os senos e cossenos dos gráficos saem de polinômios) e o headless com o relógio de 1/60 s por quadro. O check compara as capturas do Linux e do Windows byte a byte.

## A ferramenta dos agentes por dentro

| Arquivo | O quê |
|---|---|
| `src/agente/agente.c` | a unidade (inclui os outros), os argumentos, o despacho, a abertura do banco |
| `src/agente/agente_ops.c` | **a tabela de operações** |
| `src/agente/agente_leitura.c` | a lista paginada e o detalhe genéricos |
| `src/agente/agente_consultas.c` | as consultas próprias (`resumo`, `estado`, `topico`, `dia`, `desempenho`, `evolucao`, `sql`...) |
| `src/agente/agente_escrita.c` | `importar`, `validar`, o cronograma por bloco, os pedidos, `atualizar`, `avisar`, `mostrar` |
| `src/agente/agente_realocar.c` | `cronograma deslocar`, `cronograma realocar` e o `bloco mover` de um atrasado: o SQL que monta os dias (`agente_realocar.sql`, `agente_deslocar.sql`) e a conferência depois da gravação (`agente_realocar_relatorio.sql`) |
| `src/agente/agente_manutencao.c` | `operacoes`, `ajuda`, `esquema`, `verificar`, `copia` |
| `src/agente/agente_mcp.c`, `agente_saida.c` | o servidor MCP; o envelope e o JSON |
| `src/platform/agente/platform_agente.c` | o `main`: liga o argv, o stdin, o stdout, o stderr, o relógio e a pasta de dados a `agente_run` |
| `src/db/db_agente.c` | a leitura genérica (`db_select`), o `sql` sem poder escrever (`db_select_sandbox`), os lotes (`db_batch_*`), o retrato de leitura (`db_read_begin`) |

- **Uma tabela só.** Cada operação é um `Ag_Op` (`agente.h`): nome, classe (`leitura`, `escrita` ou `destrutiva`), resumo, parâmetros tipados, posicionais, exemplo e a função; as listas são dados (`Ag_List`: o `FROM` sobre as visões `v_*`, os filtros, as ordens, a expressão JSON do registro). Dela saem a leitura e a validação dos argumentos, a `ajuda`, os esquemas JSON de `operacoes` e as ferramentas do MCP. As destrutivas são só `bloco remover` e `personalizacao voltar`.
- **O JSON sai do SQLite.** Cada registro é um `json_object` sobre as visões; o C monta só o envelope (`ok`, `operacao`, `edital`, `revisao`, `total`, `proximo`, `dados`). Não há leitor de JSON próprio: a importação e o MCP leem o JSON pelo SQLite.
- **Retrato consistente.** Toda leitura roda numa transação de leitura: a `revisao` (o último id do diário), o total e a página saem do mesmo retrato. A paginação é por chave (`WHERE chave > ? ORDER BY chave LIMIT n + 1`, com o cursor opaco): a página seguinte não repete nem pula.
- **Escrita só pelos caminhos validados.** `importar` e `validar` usam `import_json`, o mesmo do `mentoria --importar`; as escritas por registro (`bloco mover`, `objetivo concluir`) e as realocações (`cronograma deslocar`, `cronograma realocar`) montam um documento no formato de importação e o importam. O ator do diário é `agente`.
- **O `sql`** combina o `PRAGMA query_only`, o autorizador do SQLite (só leitura, sem as funções que tocam arquivo), uma instrução só e os tetos de trabalho e de tamanho.
- **O MCP** é `mentoria-agente mcp`: um servidor por stdio, JSON-RPC 2.0 com uma mensagem por linha (`initialize`, `ping`, `tools/list`, `tools/call`), cada ferramenta uma operação (o espaço vira `_`), o envelope de sempre como texto do resultado, sem rede ([mcp.md](mcp.md)).
- **Operação nova** é uma linha na tabela de `agente_ops.c` e um teste; o `test_catalogo` exige que cada operação e cada parâmetro tenham a sua seção em [operacoes.md](operacoes.md).

## Os testes

- **As suítes.** `tests/test_<nome>.c`, uma por módulo ou área; cada uma é um executável que inclui os módulos que testa e o arcabouço `tests/test.h` (`TEST`, `RUN_TEST`; uma verificação que falha não interrompe o teste). Rodam com o GCC e o Clang sob ASan e UBSan; as longas, em fatias (`TEST_SHARD=k/n`, `TEST_SHARDS` no `build.sh`: `app` em 8, `questoes` e `agente` em 3, `simulados`, `questoes_app`, `db`, `crono` e `notas` em 2); `TEST_TIMES=1` mostra o tempo de cada teste.
- **O app de verdade.** `test_app.c` (com `test_nucleo.inc`: o contrato de tela, as gerações, o vigia e a fila) roda as telas com banco em memória e o quadro inteiro. Exemplo: `test_frame_same_skipped` roda dois apps, um pulando o quadro igual e outro pintando tudo, e compara os pixels a cada quadro.
- **Imagens de referência**: `tests/golden/` (as do render), comparadas pixel a pixel; depois de uma mudança visual intencional, `out/test/clang/test_render --update-golden`, e confira os PNG.
- **Capturas**: `./build.sh shots` desenha as telas sem janela em `out/shots/`, com o edital real e os dados de `tests/dados/` (cronogramas, materiais, notas, questões, roteiros de progresso, o manifesto da rede); o check compara as variantes do Linux e do Windows byte a byte.
- **Fuzzers**: libFuzzer com ASan e UBSan para `markdown`, `math`, `png`, `jpeg`, `font` e `importar`; o corpus versionado (`tests/fuzz/<módulo>/`: `png`, `jpeg`, `font` e `importar`) é repassado pelo teste do módulo em todo `./build.sh test`.
- **O executável real**, no check: a importação, o smoke no vídeo offscreen, o roteiro da ferramenta (`agente_roteiro`, Linux e Wine), as bibliotecas (`tests/check_bibliotecas.c`), a DLL plantada (`tests/check_rede_windows.c`), a rede sob demanda e a instalação.
- **O volume massivo**: `./build.sh volume [grande|massivo|ambos]` gera bancos de anos de uso (o grande, com 30 mil questões e 150 mil respostas; o massivo, dez vezes isso) e mede a carga de cada tela, o quadro do app (rolagem, busca, a maior nota, 5 mil quadros seguidos), a ferramenta, a importação, a abertura do app real e o Windows pelo Wine, com tempo e memória (`tests/volume.c`; `docs/arquitetura.md`, "Volume massivo"). É uma ferramenta de medida, compilada em release; o check só a compila.
- **Nenhum teste toca o banco do dono**: tudo leva `--banco` com um arquivo temporário, e o terminal falso do `test_agente.c` falha se a ferramenta pedir o banco padrão.
- **A regra**: lógica nova não trivial vem com teste; entrada não confiável, com dados corrompidos e truncados; as telas conferem o estado assentado com e sem "Reduzir movimento".

## Onde mexer

O `docs/mapa.md` aponta o arquivo de cada assunto: cada tela e as partes dela, os selos, os atalhos, o banco de cada domínio, a ferramenta, o build. Confirme o estado real com `rg` e com o build antes de mexer.

| Mudança | Como |
|---|---|
| tela nova | os ganchos de `App_ScreenInfo` e uma linha em `APP_SCREENS` |
| operação nova da ferramenta | uma linha em `agente_ops.c`, a seção em [operacoes.md](operacoes.md) e um teste |
| esquema do banco | um `src/db/db_esquema_<n>.sql` novo (uma migração publicada nunca muda) e [banco-de-dados.md](banco-de-dados.md) |
| módulo novo | entra na biblioteca da camada dele; uma função que a plataforma passa a chamar precisa estar num cabeçalho exportado |
| cabeçalho público | os comentários dele e a documentação (`docs/` e o `brain/API/`) no mesmo trabalho (a versão de ABI muda sozinha) |
| limitação aceita | registrada no código: `// shortcut: <limite>, <quando resolver>` |

O que não se negocia: compila sem avisos no GCC, no Clang e no mingw-w64; o `clang-tidy` e o `clang-format` passam; os testes passam sob os sanitizers; memória só por arenas; dado de fora vira erro; comentários em português. `./build.sh check` verde é pronto.
