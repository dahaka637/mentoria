#!/usr/bin/env bash
# build.sh — compila, testa e verifica o MentorIA.
#
# Uso: ./build.sh <comando> [argumentos]
#
#   debug              bibliotecas e executáveis de depuração (ASan + UBSan) em $OUT/debug, no
#                      layout da distribuição: bin/{mentoria,mentoria-agente,mentoria-headless} e
#                      lib/mentoria/libmentoria-{dados,interface}.so (docs/arquitetura.md,
#                      "Bibliotecas e executáveis")
#   release            os mesmos, otimizados, em $OUT/release; com o Clang, guiados pelo perfil de
#                      uso (PGO: o treino roda as capturas, a ferramenta dos agentes e o app num
#                      release instrumentado, refeito só quando o código muda; ver pgo_profile)
#   run [args]         compila em debug e abre o app (args vão para o app)
#   shots [args]       capturas de todas as telas pelo modo headless, com o edital real importado,
#                      da matéria aberta com itens marcados, do Cronograma com a semana de teste
#                      (hoje, um dia passado e um futuro), da aba Notas com as notas de exemplo (a
#                      lista e a leitura de uma nota), de Simulados (a lista, a prova, o resultado
#                      e a correção) e do renderizador das notas (a vitrine), em $OUT/shots
#   test [módulos]     compila e roda tests/test_<módulo>.c com GCC e Clang (todos, sem argumentos)
#   fuzz <módulo> [s]  roda tests/fuzz_<módulo>.c (libFuzzer do Clang, ASan + UBSan) por s segundos
#                      (padrão: 60), com o dicionário tests/fuzz_<módulo>.dict, as sementes do corpus
#                      versionado em tests/fuzz/<módulo>/ (que os testes repassam) e o corpus em
#                      $OUT/fuzz/<módulo>, que cresce de uma rodada para a outra; módulos em FUZZERS
#   volume [escala]    o teste de volume massivo (tests/volume.c, docs/arquitetura.md, "Volume
#                      massivo"): gera em $OUT/volume/ os bancos de anos de uso (grande: três anos
#                      de uso intenso; massivo: dez vezes um usuário pesado; fogo: a prova de
#                      fogo; ambos: grande e massivo; padrão: grande), reaproveitando o de mesmo carimbo, e mede sobre cópias
#                      deles e sobre o banco das capturas (a referência) as cargas das telas, o
#                      quadro do app, a ferramenta dos agentes, a importação, o app real no vídeo
#                      offscreen e, com o Wine, o Windows: a tabela no stdout e
#                      $OUT/volume/resultado.json. Release, sem sanitizers; só falha por erro
#   qualificacao       a qualificação de lançamento (horas): o check, o volume grande com os tetos de
#                      tests/limites.tsv, os fuzzers por tempo (QUAL_FUZZ s cada) e o passeio longo
#                      (QUAL_PASSOS passos, semente QUAL_SEMENTE); os logs em $OUT/qualificacao/
#                      (docs/arquitetura.md, "Qualificação de lançamento")
#   windows            $OUT/windows/: mentoria.exe, mentoria-agente.exe, mentoria-headless.exe e
#                      desinstalar.exe (o instalador, sem o pacote), as DLLs mentoria-dados e
#                      mentoria-interface, com mingw-w64 e o SDL3 oficial (o ícone e o manifesto nos
#                      .exe, a SDL3.dll e as licenças)
#   dist               os pacotes, do release: $OUT/dist/linux-x86_64/ (bin/, lib/mentoria/,
#                      share/ com o .desktop, os ícones e as licenças; os símbolos em
#                      linux-x86_64-simbolos/) e $OUT/dist/windows-x86_64/ (os .exe e as DLLs; os
#                      símbolos em windows-x86_64-simbolos/), despidos, com SHA256SUMS; sem o
#                      headless (ferramenta de desenvolvimento); e, em $OUT/dist/github/, o que vai
#                      para os releases: MentorIA-<versão>-linux-x86_64.tar.gz,
#                      MentorIA-<versão>-windows-x86_64.zip, o instalador do Windows
#                      MentorIA-<versão>-windows-x86_64-instalador.exe, o SHA256SUMS deles e a assinatura
#                      dele, SHA256SUMS.sig (as chaves privadas em $ASSINATURA_DIR; ASSINAR=0
#                      monta sem assinar, para um teste: esse release não atualiza ninguém sozinho)
#   atualizacao        a atualização automática de ponta a ponta, sem sair do computador: três builds
#                      de teste, uma instalada e as outras publicadas numa pasta no lugar do
#                      GitHub; a que atualiza, a que cai e é desfeita (Linux e, com o Wine, Windows,
#                      com o instalador: instalar, atualizar, reinstalar e desinstalar)
#   chave [nome]       cria o par de chaves Ed25519 da assinatura dos releases (padrão: mentoria-1):
#                      a privada em ~/.config/mentoria/assinatura/<nome>.der, só do dono, e a pública
#                      em src/atualizacao/atualizacao_chaves.inc (docs/versoes.md, "A assinatura")
#   install            o pacote do Linux em $PREFIX (padrão: ~/.local): bin/, lib/mentoria/,
#                      share/applications/mentoria.desktop e os ícones; a pasta de dados (o banco)
#                      não é tocada, e o que a instalação anterior pôs e a nova não traz sai
#   test-wine          testes que passam pelo sistema (banco) compilados para Windows, no Wine
#   tidy               análise estática com clang-tidy
#   format [--check]   formata o código com clang-format (--check só verifica)
#   compdb             out/compile_commands.json, para o clangd (o editor)
#   rapido             a verificação dos ajustes pequenos: o formato, o app com o Clang e todos os
#                      testes com o Clang (em fatias, em paralelo); o check fica para o fim de cada
#                      leva de trabalho
#   check              tudo: formato, o exemplo de brain/API/conteudo/plano.md, builds GCC e Clang (debug e
#                      release), testes (também no Wine), tidy, windows, importação pelo app real
#                      (Linux e Wine, em bancos temporários), smoke do debug e do release, o .exe
#                      com janela no Wine, as bibliotecas, o agente, a rede sob demanda, o pacote e
#                      a instalação num prefixo temporário e a comparação pixel a pixel entre as
#                      capturas do Linux e do Windows (cmd_check, no fim do arquivo)
#   clean              apaga $OUT
#
# Variáveis de ambiente:
#   OUT   pasta de saída (padrão: out). Builds em paralelo usam pastas distintas.
#   CC    compilador de debug/release/run/shots (padrão: clang)
#   PGO   0: o release sem o perfil de uso; 1: também nas capturas (padrão: o release do Clang
#         com, as capturas sem, para o polimento visual não esperar o treino)
#   PREFIX  onde o install põe o programa (caminho absoluto; padrão: ~/.local)
#   JOBS  trabalhos ao mesmo tempo em test, tidy e check (padrão: o número de núcleos). A memória
#         segura o resto: cada trabalho declara o pico dele (PAR_PESO), e o que não cabe na
#         memória disponível no começo espera (ver parallel_run)
#   LEVE  1: o modo leve (para usar o computador ao mesmo tempo): qualquer comando
#         roda com a menor prioridade de CPU e de disco (nice 19, ionice ocioso), preso aos últimos
#         LEVE_CPUS núcleos (padrão: 2) e com JOBS=2 (um JOBS explícito vence). O resultado é o
#         mesmo; só demora mais. Ex.: LEVE=1 ./build.sh rapido

set -euo pipefail
# Num pipeline, grep -c >/dev/null em vez de grep -q: o -q sai na primeira linha que casa, quem
# escreve leva SIGPIPE e o pipefail faz do pipeline uma falha (às vezes, conforme o tamanho da
# saída).
cd "$(dirname "${BASH_SOURCE[0]}")" # a pasta do build.sh, também quando lido com source

OUT="${OUT:-out}"
# As dependências baixadas (versão e SHA-256 fixados), fora de $OUT: uma cópia só para todas as
# pastas de saída, que o `clean` não apaga.
THIRD_PARTY="out/third_party"
CC="${CC:-clang}"

# O modo leve (LEVE=1, ver o cabeçalho): o script roda de novo dentro dos limites, uma vez só
# (LEVE_DENTRO), e tudo o que ele lança os herda. Lido com `source`, não faz nada.
if [[ "${LEVE:-0}" == 1 && -z "${LEVE_DENTRO:-}" && "${BASH_SOURCE[0]}" == "$0" ]]; then
    export LEVE_DENTRO=1
    export JOBS="${JOBS:-2}"
    leve_total="$(nproc 2>/dev/null || echo 2)"
    leve_cpus="${LEVE_CPUS:-2}"
    (( leve_cpus < 1 )) && leve_cpus=1
    (( leve_cpus > leve_total )) && leve_cpus=$leve_total
    leve=(nice -n 19)
    command -v ionice >/dev/null && leve=(ionice -c 3 "${leve[@]}")
    command -v taskset >/dev/null &&
        leve+=(taskset -c "$((leve_total - leve_cpus))-$((leve_total - 1))")
    printf '\033[1m==> modo leve: %s núcleo(s), %s trabalho(s), prioridade mínima\033[0m\n' \
        "$leve_cpus" "$JOBS" >&2
    exec "${leve[@]}" bash "${BASH_SOURCE[0]}" "$@"
fi

# A versão do programa: a única definição (o app, as bibliotecas, os recursos do .exe e o pacote a
# recebem daqui). X.Y.Z, só números, pelas regras de docs/versoes.md; cada uma tem a sua seção no
# CHANGELOG.md.
VERSAO="0.6.0"
# Só o teste de ponta a ponta da atualização automática (check_atualizacao) muda estes dois: outra
# versão, e a chave de teste que o programa passa a aceitar (atualizacao_chaves.inc). O dist recusa
# montar um release com qualquer um deles.
VERSAO="${ATUALIZACAO_TESTE_VERSAO:-$VERSAO}"
if [[ ! "$VERSAO" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]]; then
    printf 'erro: VERSAO "%s" não é X.Y.Z (docs/versoes.md)\n' "$VERSAO" >&2
    exit 1
fi

# SDL3 para Windows: pacote oficial de desenvolvimento mingw, versão e SHA-256 fixados.
# No Linux usamos o SDL3 do sistema (pkg-config).
SDL3_MINGW_VERSION="3.4.20"
SDL3_MINGW_SHA256="d2d3bf3fb97a90b22e908a306d7362631ef1bab229d988fe6669595dc29cd9ed"
SDL3_MINGW_DIR="$THIRD_PARTY/sdl3-mingw"
MINGW_CC="x86_64-w64-mingw32-gcc"
MINGW_WINDRES="x86_64-w64-mingw32-windres"

# SQLite: amálgama oficial com versão e SHA-256 fixados, baixada se faltar. É código de terceiros:
# compilado como unidade separada (fora do build em unidade única), sem as nossas flags de aviso
# e sem sanitizers (o ASan continua interceptando o malloc/free dele), um objeto por compilador
# em $OUT/obj/<compilador>/sqlite3.o, refeito só quando a fonte, as flags ou o compilador mudam.
SQLITE_VERSION="3.54.1"
SQLITE_ZIP="sqlite-amalgamation-3540100"
SQLITE_URL="https://www.sqlite.org/2026/$SQLITE_ZIP.zip"
SQLITE_SHA256="0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9"
SQLITE_DIR="$THIRD_PARTY/sqlite"
# Opções recomendadas pelo SQLite para um app embarcado (sqlite.org/compile.html#rcmd). -O2, não
# -Os: medido em 22/11 (docs/arquitetura.md, "Bibliotecas e executáveis"), o -Os tira 331 KB da
# libmentoria-dados despida, mas as importações e as leituras das telas ficam 2 a 7% mais lentas.
SQLITE_FLAGS=(
    -O2
    -fno-omit-frame-pointer             # pilhas do ASan atravessam o SQLite até o nosso código
    -DSQLITE_DQS=0                      # "aspas duplas" só nomeiam colunas: texto assim é erro de SQL
    -DSQLITE_THREADSAFE=0               # uma conexão usada por uma thread só: sem mutexes
    -DSQLITE_DEFAULT_MEMSTATUS=0        # sem contabilizar memória: malloc mais rápido
    -DSQLITE_DEFAULT_WAL_SYNCHRONOUS=1  # o padrão em WAL; as conexões do programa ligam FULL (db_setup)
    -DSQLITE_LIKE_DOESNT_MATCH_BLOBS    # LIKE/GLOB ignoram BLOBs, o que libera a otimização por índice
    -DSQLITE_MAX_EXPR_DEPTH=0           # sem limite: o SQL de fora (a operação sql, até 64 KB) para na
                                        # pilha do analisador ("Recursion limit"; test_sql_deep)
    -DSQLITE_OMIT_DECLTYPE              # sqlite3_column_decltype não é usado
    -DSQLITE_OMIT_DEPRECATED            # nenhuma interface obsoleta
    # (sqlite3_progress_handler fica: o `sql` dos agentes usa o teto de trabalho,
    # agente/db_agente.c)
    -DSQLITE_OMIT_SHARED_CACHE          # cache compartilhado não é usado
    -DSQLITE_OMIT_LOAD_EXTENSION        # o banco nunca carrega código de fora (e dispensa dlopen/-ldl)
    -DSQLITE_OMIT_AUTOINIT              # db_open chama sqlite3_initialize; as demais APIs não conferem
    -DSQLITE_USE_ALLOCA                 # temporários grandes na pilha em vez de malloc
    -DSQLITE_STRICT_SUBTYPE=1           # função que usa subtipo sem declarar vira erro
)

WARNINGS=(
    -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wdouble-promotion -Wstrict-prototypes
    -Wmissing-prototypes -Wvla -Wimplicit-fallthrough -Wundef -Wformat=2 -Werror
)
# _XOPEN_SOURCE: a plataforma confere os arquivos que as notas citam com realpath (POSIX, XSI), que
# o -std=c23 sozinho esconde na glibc; no mingw-w64 (sem realpath) só acrescenta declarações, e o
# printf de C99 que ele liga já vem ligado. -fno-math-errno: ninguém lê o errno das funções
# matemáticas, e com ele o sqrtf é a instrução, sem a chamada à libm para o argumento negativo (na
# glibc 2.43 o sqrtf ganhou versão nova, que sozinha subia a glibc mínima de 2.34 para 2.43;
# docs/arquitetura.md, "Compatibilidade").
COMMON=(-std=c23 -Isrc -isystem "$SQLITE_DIR" -ffp-contract=off -fno-math-errno -pipe
        -D_XOPEN_SOURCE=700 "${WARNINGS[@]}")
# shellcheck disable=SC2054  # a vírgula separa os sanitizers de uma flag só, não elementos
DEBUG=(-O0 -g3 -DBUILD_DEBUG=1 -fsanitize=address,undefined -fno-sanitize-recover=all
       -fno-omit-frame-pointer)
RELEASE=(-O2 -g -DBUILD_DEBUG=0 -march=x86-64-v2)
LIBS=(-lm)
# O release endurecido (os tamanhos medidos estão em docs/arquitetura.md, "Bibliotecas e
# executáveis"): o _FORTIFY_SOURCE=3 confere o tamanho do destino nas cópias da libc quando o
# compilador o conhece, e o protetor de pilha guarda as funções com vetores locais. No Linux,
# também a sondagem da pilha (stack clash), o CET (-fcf-protection) e, na ligação, o RELRO total
# (as tabelas de ligação ficam só leitura depois da carga, com tudo resolvido na partida), a pilha
# não executável, só as bibliotecas usadas e a coleta das seções que ninguém referencia (cada
# função e cada dado na sua seção). No Windows, o ASLR (alta entropia) e o DEP já são o padrão do
# ld; o protetor de pilha usa a libssp estática (sem a libssp-0.dll junto); a coleta de seções fica
# de fora (no PE, ela pode levar as seções da TLS).
HARDEN=(-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 -fstack-protector-strong)
HARDEN_LINUX=(-fstack-clash-protection -fcf-protection -ffunction-sections -fdata-sections)
HARDEN_LINUX_LINK=(-Wl,-z,relro,-z,now -Wl,-z,noexecstack -Wl,--as-needed -Wl,--gc-sections
                   -Wl,-O1)
HARDEN_WINDOWS_LINK=(-Wl,-Bstatic -lssp -Wl,-Bdynamic)

# As unidades de compilação (docs/arquitetura.md, "Bibliotecas e executáveis"): as duas bibliotecas,
# os dois executáveis finos sobre elas e o headless, que continua em unidade única (ferramenta de
# desenvolvimento, fora da distribuição; os testes também).
DADOS_TARGET="src/targets/mentoria_dados.c"
INTERFACE_TARGET="src/targets/mentoria_interface.c"
APP_TARGET="src/targets/mentoria.c"
AGENTE_TARGET="src/targets/mentoria_agente.c"
HEADLESS_TARGET="src/targets/mentoria_headless.c"
# A versão de ABI de cada biblioteca (src/targets/mentoria_bibliotecas.h) é o resumo dos cabeçalhos
# públicos dela: os que a unidade exporta (os dados) e os que app.h expõe (a interface, que inclui o
# resumo dos dados).
# (Os da base em ordem de bytes: a ordem de um glob depende da língua do sistema, e a versão não.)
mapfile -t BASE_HEADERS < <(printf '%s\n' src/base/*.h | LC_ALL=C sort)
mapfile -t DB_HEADERS < <(printf '%s\n' src/db/*.h | LC_ALL=C sort) # db.h e os domínios dele
DADOS_HEADERS=("${BASE_HEADERS[@]}" src/markdown/markdown.h src/png/png.h src/jpeg/jpeg.h
               "${DB_HEADERS[@]}" src/import/import.h src/atualizacao/atualizacao.h
               src/targets/mentoria_bibliotecas.h)
INTERFACE_HEADERS=(src/app/app.h src/ui/ui.h src/render/render.h src/font/font.h
                   src/raster/raster.h src/math/math.h)
DADOS_ABI="$(cat "${DADOS_HEADERS[@]}" | sha256sum | cut -c1-16)"
INTERFACE_ABI="$({ echo "$DADOS_ABI"; cat "${INTERFACE_HEADERS[@]}"; } | sha256sum | cut -c1-16)"
COMMON+=(-DMENTORIA_VERSAO=\"$VERSAO\" -DMENTORIA_DADOS_ABI=\"$DADOS_ABI\"
         -DMENTORIA_INTERFACE_ABI=\"$INTERFACE_ABI\")
[[ -z "${ATUALIZACAO_TESTE_CHAVE:-}" ]] || COMMON+=("-DATU_CHAVE_DE_TESTE=$ATUALIZACAO_TESTE_CHAVE")
# As bibliotecas no Linux: código independente de posição, só a API pública visível (o pragma das
# unidades de src/targets/) e as chamadas de dentro da biblioteca diretas (nada de dentro dela pode
# ser trocado por outro objeto com o mesmo nome).
SHARED=(-fPIC -fvisibility=hidden -fno-semantic-interposition -shared)
# Onde cada executável acha as bibliotecas: a pasta lib/mentoria ao lado da pasta dele, a mesma no
# build e na instalação. A interface acha a de dados na própria pasta.
RUNPATH_BIN='-Wl,-rpath,$ORIGIN/../lib/mentoria'
RUNPATH_LIB='-Wl,-rpath,$ORIGIN'

# O edital real (brain/API/conteudo/edital.md), importado pelas capturas, pelo smoke e pela
# comparação Linux × Windows, cada um no próprio banco temporário (o headless usa ":memory:").
EDITAL="dados/editais/concordia-2026-analista-gestao-administrativa.json"
# Um cronograma de teste (brain/API/conteudo/plano.md) sobre o edital real, com dias no fim do
# calendário aceito, que nunca passam: o check o importa pelo executável real, no Linux e no Wine.
CRONOGRAMA="tests/dados/check-cronograma.json"
# As notas de exemplo (brain/API/conteudo/notas.md), com os .md e as imagens que elas citam ao lado,
# em tests/dados/notas/: o check as importa pelo executável real, no Linux e no Wine (os caminhos
# relativos ao JSON e os decodificadores de imagem da plataforma).
NOTAS="tests/dados/notas-exemplo.json"
# As questões e as observações de exemplo (brain/API/conteudo/questoes.md e observacoes.md),
# importadas pelo check sobre o edital real.
QUESTOES="tests/dados/questoes-exemplo.json"
OBSERVACOES="tests/dados/observacoes-exemplo.json"
# A tela da matéria nas capturas: Língua Portuguesa aberta, com assuntos do topo e um subitem de
# grupo marcados (chaves completas).
MATERIA="concordia-2026/analista-gestao-administrativa/lingua-portuguesa"
# As colunas de revisão e questões vêm das notas e das respostas de tests/dados/roteiro-edital.txt;
# o clique em (900, 559) abre o assunto "Concordância, regência e crase" e o em (900, 633), dentro
# dele, "Concordância", com a concordância verbal estudada em partes (2 de 5, "Em progresso").
MATERIA_ARGS=(--screen edital --abrir "$MATERIA" --marcar "$MATERIA/leitura-interpretacao/compreensao-interpretacao"
              --marcar "$MATERIA/leitura-interpretacao/tipologia-textual" --marcar "$MATERIA/leitura-interpretacao/niveis-linguagem"
              --marcar "$MATERIA/fonologia-ortografia/normas-ortograficas/acentuacao"
              --importar tests/dados/notas-exemplo.json --importar tests/dados/questoes-exemplo.json
              --importar tests/dados/baterias-ligacoes.json --roteiro tests/dados/roteiro-edital.txt
              --date 2026-11-19 --hora 20:42 --clique 900,559 --clique 900,633)
# Materiais nas capturas: os materiais de exemplo (tests/dados/materiais-exemplo.json) importados
# "às 15:00 de quinta", com as respostas gravadas do YouTube (oEmbed e miniaturas) pela rede falsa
# do headless; a matéria aberta é Conhecimentos Específicos, e o popup Cadastrar recebe um link do
# YouTube colado e a duração digitada.
MATERIAIS_ARGS=(--screen materiais --importar tests/dados/materiais-exemplo.json
                --rede tests/dados/rede/manifesto.txt --date 2026-11-19 --hora 15:00)
MATERIAIS_MATERIA="concordia-2026/analista-gestao-administrativa/conhecimentos-especificos"
MATERIAIS_POPUP=(--abrir "$MATERIAIS_MATERIA" --tecla n --colar https://youtu.be/CJCksN6jzFI
                 --tecla tab --tecla tab --tecla tab --tecla tab --digitar 25 --tecla tab)
# A aba Notas nas capturas: as notas de exemplo importadas "às 15:00 de quinta", com revisões e
# favoritas do dono (tests/dados/roteiro-notas.txt): a lista (notas-<tema>.png) e a leitura de uma
# nota rica (imagem, fórmulas, gráfico, perguntas: notas-rl-regra-de-tres-porcentagem-<tema>.png);
# e o renderizador sozinho com a vitrine (todos os elementos do markdown).
VITRINE="tests/dados/markdown/vitrine.md"
NOTAS_ARGS=(--screen notas --importar "$NOTAS" --roteiro tests/dados/roteiro-notas.txt
            --date 2026-11-19 --hora 15:00)
NOTA_ARGS=("${NOTAS_ARGS[@]}" --abrir rl-regra-de-tres-porcentagem)
# Simulados nas capturas: a prova inteira de teste (tests/dados/simulados-exemplo.json: 35 questões,
# quatro simulados) com três sessões entregues em domingos anteriores (roteiro-simulados.txt) e,
# para a prova, o Simulado 4 aberto às 09:00 (roteiro-simulados-prova.txt); domingo, 22/11, 10:20. A
# lista, a prova, o resultado e a correção (os dois últimos, da última sessão entregue do Simulado
# 3). Gerados por tests/dados/gerar_simulados.py.
SIMULADOS_BASE=(--importar tests/dados/simulados-exemplo.json --date 2026-11-22 --hora 10:20)
SIMULADOS_LISTA=("${SIMULADOS_BASE[@]}" --screen simulados --roteiro tests/dados/roteiro-simulados.txt)
SIMULADOS_PROVA=("${SIMULADOS_BASE[@]}" --roteiro tests/dados/roteiro-simulados-prova.txt
                 --simulado simulado-exemplo-4)
SIMULADOS_RESULTADO=("${SIMULADOS_BASE[@]}" --roteiro tests/dados/roteiro-simulados.txt
                     --simulado simulado-exemplo-3/resultado)
SIMULADOS_CORRECAO=("${SIMULADOS_BASE[@]}" --roteiro tests/dados/roteiro-simulados.txt
                    --simulado simulado-exemplo-3/correcao)
# Questões nas capturas (docs/design-visual.md, "Questões"): a aba com o Cronograma de teste (as
# baterias de hoje, uma terminada e uma em andamento), o acervo e o histórico, com o treino
# (tests/dados/questoes-treino.json: 8 questões, a primeira com texto-base) respondido até a 6ª pelo
# roteiro (a aba usa o roteiro de quinta mais o das Questões, juntos em
# $OUT/roteiro-questoes-aba.txt) e as discursivas de exemplo no mesmo acervo
# (tests/dados/discursivas-exemplo.json); e a bateria de treino aberta no resolver, na correção da
# 1ª (uma resposta errada, B) e no fim (as duas últimas respondidas pelas ações). Quinta, 19/11,
# 20:42.
QUESTOES_TREINO="tests/dados/questoes-treino.json"
QUESTOES_BATERIA="bateria-treino-licitacoes"
QUESTOES_ABA=(--screen questoes --importar tests/dados/materiais-exemplo.json
              --importar "$QUESTOES" --importar tests/dados/baterias-ligacoes.json
              --importar "$QUESTOES_TREINO" --importar tests/dados/discursivas-exemplo.json
              --roteiro "$OUT/roteiro-questoes-aba.txt" --date 2026-11-19 --hora 20:42)
QUESTOES_BASE=(--importar "$QUESTOES_TREINO" --date 2026-11-19 --hora 20:42
               --bateria "$QUESTOES_BATERIA")
QUESTOES_RESOLVER=("${QUESTOES_BASE[@]}" --tecla b --mouse 700,511 --botao direito)
QUESTOES_CORRECAO=("${QUESTOES_BASE[@]}" --tecla b --tecla enter)
QUESTOES_FIM=(--importar "$QUESTOES_TREINO" --roteiro tests/dados/roteiro-questoes.txt
              --date 2026-11-19 --hora 20:42 --bateria "$QUESTOES_BATERIA"
              --tecla c --tecla enter --tecla enter --tecla e --tecla enter --tecla enter)
QUESTOES_REVISAO=("${QUESTOES_FIM[@]}" --tecla r)
# As marcações (docs/design-visual.md, "Marcações"), na 1ª questão do treino (1920×1040): o
# marca-texto em "prêmio em dinheiro" (texto-base) e num trecho do 3º parágrafo, o lápis em volta de
# "Concurso" (a alternativa C) e sublinhando o enunciado, e o cursor do lápis; depois, a mesma
# questão respondida (B, errada), com os traços sobre as mesmas palavras.
QUESTOES_TRACOS=(--tecla g --apertar 681,366 --mover 700,366 --mover 740,365 --mover 780,366
                 --mover 823,365 --soltar --apertar 1056,404 --mover 1100,404 --mover 1200,404
                 --mover 1300,403 --mover 1330,404 --soltar
                 --tecla l --apertar 309,671 --mover 318,659 --mover 347,654 --mover 378,658
                 --mover 390,670 --mover 379,682 --mover 347,687 --mover 318,682 --mover 308,668
                 --soltar --apertar 315,529 --mover 500,529 --mover 700,530 --mover 860,529 --soltar)
QUESTOES_MARCACOES=("${QUESTOES_BASE[@]}" "${QUESTOES_TRACOS[@]}" --mover 1500,600
                    --nome questoes-marcacoes)
QUESTOES_MARCACOES_CORRECAO=("${QUESTOES_BASE[@]}" "${QUESTOES_TRACOS[@]}" --tecla esc --tecla b
                             --tecla enter --nome questoes-marcacoes-correcao)
# Os níveis da capa por clique (1920×1040, escala 1; o cabeçalho sem a nota média): o cartão da 1ª
# matéria em y 255 (abre no lugar); o tópico misto, Licitações (as objetivas do treino e a peça),
# no cartão de Conhecimentos Específicos (y 491), em y 595; a aba Histórico em (370, 118).
QUESTOES_MATERIA=("${QUESTOES_ABA[@]}" --clique 700,255)
QUESTOES_TOPICO=("${QUESTOES_ABA[@]}" --clique 700,491 --clique 700,595)
QUESTOES_HISTORICO=("${QUESTOES_ABA[@]}" --clique 370,118)
# As discursivas nas capturas (docs/design-visual.md, "Discursivas"), com o exemplo
# (tests/dados/discursivas-exemplo.json) e as respostas e a correção do roteiro
# (tests/dados/roteiro-discursivas.txt): a folha da peça com o começo de um parecer, a discursiva
# esperando a correção, a curta conferida e a redação corrigida (a página inteira). Sábado, 21/11,
# 21:10. (Elas ficam no acervo da capa, com as objetivas: as capturas de Questões.)
DISCURSIVAS_BASE=(--importar tests/dados/discursivas-exemplo.json
                  --roteiro tests/dados/roteiro-discursivas.txt --date 2026-11-21 --hora 21:10)
DISCURSIVAS_FOLHA=("${DISCURSIVAS_BASE[@]}" --discursiva peca-parecer-dispensa
                   --digitar "Senhor Secretário, trata-se de pedido de contratação direta, por \
dispensa de licitação, para a manutenção emergencial de equipamentos hospitalares.")
DISCURSIVAS_AGUARDANDO=("${DISCURSIVAS_BASE[@]}" --discursiva ce-eficiencia-discursiva)
DISCURSIVAS_CURTA=("${DISCURSIVAS_BASE[@]}" --discursiva cg-bioma-sc)
DISCURSIVAS_CORRIGIDA=("${DISCURSIVAS_BASE[@]}" --discursiva red-eficiencia-servicos
                       --size 1920x3400)
# O bloco de escrita no Cronograma (cronograma-escrita-<tema>.png): o sábado, 21/11, com o
# simulado, a correção e o bloco que cita as quatro discursivas de exemplo
# (tests/dados/discursivas-cronograma.json, no fim do roteiro $OUT/roteiro-crono-discursivas.txt,
# que questoes_roteiro escreve), aberto por um clique: a curta certa, a discursiva esperando, a
# redação corrigida e a peça por escrever.
CRONO_ESCRITA=(--screen cronograma --importar tests/dados/materiais-exemplo.json
               --importar tests/dados/questoes-exemplo.json
               --importar tests/dados/baterias-ligacoes.json
               --importar tests/dados/simulados-exemplo.json
               --importar tests/dados/notas-exemplo.json
               --importar tests/dados/discursivas-exemplo.json
               --rede tests/dados/rede/manifesto.txt
               --roteiro "$OUT/roteiro-crono-discursivas.txt" --date 2026-11-21 --hora 21:10
               --clique 900,437)
# O roteiro da aba Questões: o de quinta (a semana, as baterias dos blocos) e as respostas do
# treino.
questoes_roteiro() {
    mkdir -p "$OUT"
    cat tests/dados/roteiro-quinta.txt tests/dados/roteiro-questoes.txt >"$OUT/roteiro-questoes-aba.txt"
    # O Cronograma: o de quinta mais os blocos de revisão (sexta) e de simulado (sábado) e a sessão
    # entregue.
    cat tests/dados/roteiro-quinta.txt tests/dados/roteiro-portais.txt >"$OUT/roteiro-cronograma.txt"
    # O bloco de escrita: o do Cronograma, as respostas e a correção das discursivas e o plano dele.
    {
        cat "$OUT/roteiro-cronograma.txt" tests/dados/roteiro-discursivas.txt
        echo "crono|tests/dados/discursivas-cronograma.json|2026-11-21 20:57:00"
    } >"$OUT/roteiro-crono-discursivas.txt"
}
# O Cronograma nas capturas: a semana de teste com o progresso até quinta, 19/11, às 20:42
# (tests/dados/roteiro-quinta.txt). Os blocos de 19 e 20/11 citam materiais e baterias: importados
# antes do roteiro, com as respostas gravadas do YouTube para as miniaturas. As notas e os simulados
# de exemplo entram para os blocos de revisão (sexta) e de simulado (sábado); o roteiro é o de
# quinta mais tests/dados/roteiro-portais.txt ($OUT/roteiro-cronograma.txt, que questoes_roteiro
# escreve).
CRONO_ARGS=(--screen cronograma --importar tests/dados/materiais-exemplo.json
            --importar tests/dados/questoes-exemplo.json --importar tests/dados/baterias-ligacoes.json
            --importar tests/dados/simulados-exemplo.json --importar tests/dados/notas-exemplo.json
            --rede tests/dados/rede/manifesto.txt --roteiro "$OUT/roteiro-cronograma.txt"
            --date 2026-11-19 --hora 20:42)

# Vazamentos dentro de bibliotecas do sistema (drivers de vídeo, SDL, D-Bus) não são nossos.
# As aspas simples protegem caminhos com espaço (ex.: "Área de trabalho").
# fast_unwind_on_malloc=0: o driver de vídeo (ex.: libEGL_nvidia, que vaza 64 bytes por
# eglSwapBuffers) é descarregado no SDL_Quit antes do relatório, e o desenrolador rápido para
# na primeira função dele (sem frame pointers); o lento chega ao libSDL3, que a supressão
# reconhece. Custo medido: o app de debug abre em ~0,35 s em vez de ~0,1 s; os testes não mudam.
LSAN_BASE="suppressions='$PWD/scripts/lsan-suppressions.txt':print_suppressions=0"
export LSAN_OPTIONS="$LSAN_BASE:fast_unwind_on_malloc=0"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"

log() { printf '\033[1m==> %s\033[0m\n' "$*" >&2; }
die() { printf '\033[31merro:\033[0m %s\n' "$*" >&2; exit 1; }

# ---- Trabalhos em paralelo ----------------------------------------------------------------------
# A verificação inteira é feita de trabalhos independentes (compilar e rodar cada teste com cada
# compilador, cada arquivo do clang-tidy, cada captura do Linux × Windows). parallel_run os põe
# numa fila, e parallel_pump lança o que couber: uma vaga por núcleo (JOBS), e a memória dentro de
# PAR_MEMORIA, a disponível no começo menos 1 GB de folga para o resto da máquina. Cada trabalho
# declara o pico dele em MB (PAR_PESO, medido; sem ele, PAR_PESO_PADRAO). Quando o primeiro da fila
# não cabe, os menores atrás dele entram no que sobra; com nada rodando, o primeiro entra mesmo
# maior que a memória. Cada um escreve num log próprio; a tela mostra uma linha quando ele termina
# (com a última linha do log, o resumo dos testes) e o log inteiro só de quem falhou, no fim. Quem
# lança garante que os trabalhos não escrevem nos mesmos arquivos (o SQLite de cada compilador é
# compilado antes).

JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"
PAR_MEMORIA="$(awk '/^MemAvailable:/ { m = int($2 / 1024) - 1024; print (m < 2048 ? 2048 : m) }' \
    /proc/meminfo 2>/dev/null || echo 4096)"
PAR_PESO_PADRAO=300
PAR_DIR=""
PAR_NAMES=()            # o nome de cada trabalho, pelo índice
PAR_COUNT=0
PAR_PESO_DE=()          # o peso (MB) de cada trabalho, pelo índice
PAR_FILA=()             # os índices ainda não lançados, na ordem em que chegaram
PAR_ENCHIMENTO=()       # os de enchimento (PAR_ENCHER=1): entram só nas vagas que a fila deixa
PAR_MARCADOS=()         # os marcados (PAR_MARCAR=1), que parallel_wait_marked espera
declare -A PAR_PESOS=() # o pid de cada trabalho lançado -> o peso dele

parallel_begin() {
    PAR_DIR="$OUT/trabalhos/$1"
    rm -rf "$PAR_DIR"
    mkdir -p "$PAR_DIR"
    local -a velhos=("${!PAR_CMD_@}")
    ((${#velhos[@]} == 0)) || unset "${velhos[@]}"
    PAR_NAMES=()
    PAR_COUNT=0
    PAR_PESO_DE=()
    PAR_FILA=()
    PAR_ENCHIMENTO=()
    PAR_MARCADOS=()
    PAR_PESOS=()
}

# parallel_run <nome> <comando...>: põe o comando (uma função deste arquivo ou um programa) na
# fila, com o peso PAR_PESO, e lança o que já couber. PAR_MARCAR=1 marca o trabalho para
# parallel_wait_marked; PAR_ENCHER=1 o põe na fila de enchimento. Os argumentos valem como
# estavam na chamada; dentro do trabalho, set -e vale como no resto do script e `die` só encerra
# ele.
parallel_run() {
    local name="$1" i=$PAR_COUNT
    shift
    PAR_NAMES+=("$name")
    PAR_COUNT=$((PAR_COUNT + 1))
    PAR_PESO_DE[i]="${PAR_PESO:-$PAR_PESO_PADRAO}"
    declare -ga "PAR_CMD_$i"
    local -n novo="PAR_CMD_$i"
    # shellcheck disable=SC2034  # novo é o nome de PAR_CMD_<i>: a atribuição grava nele
    novo=("$@")
    [[ -z "${PAR_MARCAR:-}" ]] || PAR_MARCADOS+=("$i")
    if [[ -n "${PAR_ENCHER:-}" ]]; then
        PAR_ENCHIMENTO+=("$i")
    else
        PAR_FILA+=("$i")
    fi
    parallel_pump
}

# Em PAR_USADA, a memória (MB) que os trabalhos ainda rodando declararam (sem subshell: o jobs
# do subshell da substituição de comando é o desta shell só no primeiro nível).
PAR_USADA=0
parallel_memoria() {
    local pid
    PAR_USADA=0
    for pid in $(jobs -rp); do
        PAR_USADA=$((PAR_USADA + ${PAR_PESOS[$pid]:-0}))
    done
}

# Lança o trabalho `i`.
parallel_launch() {
    local i="$1" file="$PAR_DIR/$1" name="${PAR_NAMES[$1]}"
    local -n trabalho="PAR_CMD_$i"
    (
        set +e
        local start=$SECONDS
        (set -e; "${trabalho[@]}") >"$file.log" 2>&1
        local status=$?
        echo "$status" >"$file.status"
        local last
        last="$(tail -n 1 "$file.log" | tr -d '\r')"
        if [[ $status -eq 0 ]]; then
            printf '   ok  %s · %ds%s\n' "$name" $((SECONDS - start)) "${last:+ · $last}" >&2
        else
            printf '\033[31m   FALHOU\033[0m  %s · %ds\n' "$name" $((SECONDS - start)) >&2
        fi
    ) &
    PAR_PESOS[$!]=${PAR_PESO_DE[i]}
}

# Lança, na ordem, cada trabalho da fila que couber (menos de JOBS rodando e o peso dele dentro de
# PAR_MEMORIA com os que rodam); depois, do mesmo jeito, os de enchimento.
parallel_pump() {
    local rodando fila i
    rodando="$(jobs -rp | wc -l)"
    parallel_memoria
    for fila in PAR_FILA PAR_ENCHIMENTO; do
        local -n itens="$fila"
        local -a resto=()
        for i in "${itens[@]}"; do
            if ((rodando == 0 || (rodando < JOBS && PAR_USADA + PAR_PESO_DE[i] <= PAR_MEMORIA))); then
                parallel_launch "$i"
                rodando=$((rodando + 1))
                PAR_USADA=$((PAR_USADA + PAR_PESO_DE[i]))
            else
                resto+=("$i")
            fi
        done
        itens=("${resto[@]}")
        unset -n itens
    done
}

# Espera os trabalhos marcados (PAR_MARCAR) acabarem, lançando a fila enquanto isso; os outros
# seguem. Devolve 1 se algum dos marcados falhou (o log dele aparece no parallel_wait do fim).
parallel_wait_marked() {
    local i falta=1
    while ((falta)); do
        falta=0
        for i in "${PAR_MARCADOS[@]}"; do
            [[ -f "$PAR_DIR/$i.status" ]] || { falta=1; break; }
        done
        ((falta)) || break
        wait -n 2>/dev/null || true
        parallel_pump
    done
    for i in "${PAR_MARCADOS[@]}"; do
        [[ "$(cat "$PAR_DIR/$i.status")" == 0 ]] || return 1
    done
}

# Espera todos, lançando o que falta da fila; mostra o log inteiro de quem falhou. Devolve 1 se
# algum falhou.
parallel_wait() {
    while ((${#PAR_FILA[@]} + ${#PAR_ENCHIMENTO[@]} > 0)); do
        wait -n 2>/dev/null || true
        parallel_pump
    done
    wait || true
    local i failed=0
    for ((i = 0; i < PAR_COUNT; i++)); do
        if [[ "$(cat "$PAR_DIR/$i.status" 2>/dev/null)" != 0 ]]; then
            log "${PAR_NAMES[$i]}: falhou"
            cat "$PAR_DIR/$i.log" >&2
            failed=1
        fi
    done
    return $failed
}

# O Wayland sem GPU (platform_wayland.c): a libwayland-client que o SDL já carregou, aberta de novo
# por dlopen; como a libcurl, só os cabeçalhos entram no build (1.20 ou mais nova).
sdl_flags() {
    pkg-config --exists sdl3 || die "SDL3 não encontrado (Arch: pacman -S sdl3)"
    pkg-config --exists 'wayland-client >= 1.20' \
        || die "cabeçalhos da libwayland-client 1.20+ não encontrados (Arch: pacman -S wayland)"
    pkg-config --cflags --libs sdl3
    pkg-config --cflags wayland-client
}

# A rede do app no Linux (platform_net_curl.c): a libcurl do sistema, 8.x, carregada na primeira
# busca (dlopen): o executável não é ligado a ela, só precisa dos cabeçalhos para compilar. Só o
# executável com janela a usa; o headless e os testes não têm rede.
curl_flags() {
    pkg-config --exists 'libcurl >= 8.0' || die "libcurl 8.x não encontrada (Arch: pacman -S curl)"
    pkg-config --cflags libcurl
}

# Baixa (se faltar) e extrai sqlite3.c e sqlite3.h para $SQLITE_DIR. Os arquivos entram no lugar
# por mv e o .version por último, então um build paralelo nunca vê a extração pela metade.
fetch_sqlite() {
    if [[ -f "$SQLITE_DIR/.version" && "$(cat "$SQLITE_DIR/.version")" == "$SQLITE_VERSION" &&
          -f "$SQLITE_DIR/sqlite3.c" && -f "$SQLITE_DIR/sqlite3.h" ]]; then
        return
    fi
    command -v unzip >/dev/null || die "unzip não encontrado (Arch: pacman -S unzip)"
    local zip="$THIRD_PARTY/downloads/$SQLITE_ZIP.zip"
    mkdir -p "$THIRD_PARTY/downloads"
    if [[ ! -f "$zip" ]]; then
        log "baixando $SQLITE_ZIP.zip"
        curl -fsSL -o "$zip.part" "$SQLITE_URL"
        mv "$zip.part" "$zip"
    fi
    if ! echo "$SQLITE_SHA256  $zip" | sha256sum -c --quiet - >/dev/null 2>&1; then
        rm -f "$zip"
        die "SHA-256 do $SQLITE_ZIP.zip não confere (arquivo removido)"
    fi
    local tmp="$SQLITE_DIR.tmp.$$"
    rm -rf "$tmp"
    mkdir -p "$tmp" "$SQLITE_DIR"
    unzip -q -j "$zip" "$SQLITE_ZIP/sqlite3.c" "$SQLITE_ZIP/sqlite3.h" -d "$tmp"
    mv -f "$tmp/sqlite3.c" "$tmp/sqlite3.h" "$SQLITE_DIR/"
    rm -rf "$tmp"
    echo "$SQLITE_VERSION" > "$SQLITE_DIR/.version"
}

# sqlite_object_path <compilador> [variante do PGO]: o objeto do SQLite de cada um.
sqlite_object_path() { echo "$OUT/obj/${1##*/}${2:+-$2}/sqlite3.o"; }

# Compila o objeto do SQLite para o compilador $1, se ele não estiver em dia. O carimbo ao lado
# do objeto guarda versão do compilador, flags e versão do SQLite. No Linux, o mesmo objeto entra na
# libmentoria-dados e nos executáveis em unidade única (headless, testes): independente de posição e
# com tudo escondido (a biblioteca não exporta nada do SQLite). Leva o endurecimento do release
# (HARDEN) nos dois sistemas: o CET só vale num binário em que todo objeto o tem.
build_sqlite() {
    local cc="$1" variant="${2:-}"
    shift
    [[ $# -eq 0 ]] || shift
    local obj version stamp
    obj="$(sqlite_object_path "$cc" "$variant")"
    fetch_sqlite
    local -a flags=("${SQLITE_FLAGS[@]}" "${HARDEN[@]}")
    [[ "$cc" == "$MINGW_CC" ]] || flags+=(-fPIC -fvisibility=hidden "${HARDEN_LINUX[@]}")
    flags+=("$@") # as do PGO, na variante dele
    version="$("$cc" --version)"
    stamp="${version%%$'\n'*} | ${flags[*]} | $SQLITE_VERSION"
    [[ "$variant" != pgo ]] || stamp+=" | perfil $(cat "$PGO_DIR/perfil.carimbo")"
    if [[ -f "$obj" && -f "$obj.stamp" && "$(cat "$obj.stamp")" == "$stamp" &&
          ! "$SQLITE_DIR/sqlite3.c" -nt "$obj" ]]; then
        return
    fi
    log "sqlite $SQLITE_VERSION (${cc##*/}${variant:+, $variant})"
    mkdir -p "$(dirname "$obj")"
    "$cc" "${flags[@]}" -c "$SQLITE_DIR/sqlite3.c" -o "$obj.tmp.$$"
    mv -f "$obj.tmp.$$" "$obj"
    echo "$stamp" > "$obj.stamp"
}

# mode_flags <modo> <compilador>: as flags de um comando que compila e liga de uma vez (todo comando
# do build do Linux e o build_target), antes dos arquivos. No Windows, o HARDEN_WINDOWS_LINK vai no
# fim do comando (a libssp estática resolve o que os objetos antes dela pedem).
mode_flags() {
    if [[ "$1" == debug ]]; then
        echo "${DEBUG[@]}"
    elif [[ "$2" == "$MINGW_CC" ]]; then
        echo "${RELEASE[@]} ${HARDEN[@]}"
    else
        echo "${RELEASE[@]} ${HARDEN[@]} ${HARDEN_LINUX[@]} ${HARDEN_LINUX_LINK[@]}"
    fi
}

# build_target <compilador> <modo: debug|release> <fonte> <saída> [flags extras...]: um executável
# em unidade única (o headless, os testes), com o objeto do SQLite do mesmo compilador. No Windows
# leva também a base_win32.c (a parte da base que inclui <windows.h>, uma unidade separada).
build_target() {
    local cc="$1" mode="$2" src="$3" out="$4"
    shift 4
    local -a flags extra=() link=()
    read -ra flags <<<"$(mode_flags "$mode" "$cc")"
    if [[ "$cc" == "$MINGW_CC" ]]; then
        extra=(src/base/base_win32.c)
        link=("${HARDEN_WINDOWS_LINK[@]}")
    fi
    build_sqlite "$cc"
    mkdir -p "$(dirname "$out")"
    "$cc" "${COMMON[@]}" "${flags[@]}" "$src" "${extra[@]}" "$(sqlite_object_path "$cc")" \
        -o "$out" "$@" "${LIBS[@]}" "${link[@]}"
}

# copy_brain <destino>: o brain do programa (o método, a API, as regras e os modelos da memória),
# que o agente do assistente de IA usa (docs/arquitetura.md, "Assistente de IA"): o app e a
# ferramenta o copiam para <pasta do banco>/brain. No Linux, em share/mentoria/brain (ao lado de
# bin/); no Windows, em brain\ ao lado do .exe. Da memória vão só as regras e os modelos vazios
# (BRAIN_MEMORIA): a memória de quem estuda nasce e vive na pasta de dados, e nada que uma sessão
# de estudo deixe em brain/memoria/ chega a um pacote.
BRAIN_MEMORIA=(README.md decisoes.md edital.md estudante.md plano.md diario/README.md)
# As fontes do app (com as licenças) e a marca que o modelo dos materiais em PDF põe no material
# (brain/API/modelos/material/; src/agente/agente_material.c): copiadas de assets/ para não
# duplicar arquivos no repositório.
BRAIN_MATERIAL_FONTES=(Literata-Regular.ttf Literata-Italic.ttf Literata-SemiBold.ttf
                       Literata-SemiBoldItalic.ttf Literata36pt-SemiBold.ttf Literata-LICENSE.txt
                       Inter-Regular.ttf Inter-Italic.ttf Inter-Medium.ttf Inter-SemiBold.ttf
                       Inter-SemiBoldItalic.ttf Inter-LICENSE.txt JetBrainsMono-Regular.ttf
                       JetBrainsMono-LICENSE.txt ConcurseiroIcones-Solid.ttf
                       ConcurseiroIcones-Regular.ttf FontAwesome-LICENSE.txt)
copy_brain() {
    rm -rf "${1:?}"
    mkdir -p "$1/memoria/diario"
    local entry
    for entry in brain/*; do
        [[ "$entry" == brain/memoria ]] || cp -r "$entry" "$1/"
    done
    for entry in "${BRAIN_MEMORIA[@]}"; do
        cp "brain/memoria/$entry" "$1/memoria/$entry"
    done
    mkdir -p "$1/API/modelos/material/fontes"
    for entry in "${BRAIN_MATERIAL_FONTES[@]}"; do
        cp "assets/fonts/$entry" "$1/API/modelos/material/fontes/$entry"
    done
    cp assets/icon/mentoria-256.png "$1/API/modelos/material/mentoria.png"
    # As classes dos ícones pelo nome (<i class="icone i-gavel">), do índice brain/API/icones.txt.
    {
        printf '/* 09-icones-nomes.css — gerado pelo build.sh (copy_brain) de brain/API/icones.txt: '
        printf 'a classe i-<nome> de cada ícone. Não edite. */\n'
        awk -F'\t' '!/^#/ && NF >= 2 && $2 ~ /^U\+/ {
            printf ".i-%s::before{content:\"\\%s\"}\n", $1, tolower(substr($2, 3))
        }' brain/API/icones.txt
    } > "$1/API/modelos/material/css/09-icones-nomes.css"
}

# build_mode <modo> [pasta]: as bibliotecas e os executáveis de `modo` com $CC, em $OUT/<modo> (ou
# em `pasta`), no layout da distribuição (bin/, lib/mentoria/, com o RUNPATH entre eles, e
# share/mentoria/brain).
build_mode() {
    local mode="$1" dir="${2:-$OUT/$1}"
    # O PGO (pgo_profile): o release instrumentado do treino, ou o release com o perfil.
    local variant=""
    local -a pgo=()
    if [[ "$mode" == release && "${PGO_FASE:-}" == gerar ]]; then
        variant=pgo-gerar
        pgo=(-fprofile-instr-generate)
    elif [[ "$mode" == release ]] && pgo_enabled; then
        pgo_profile
        variant=pgo
        pgo=(-fprofile-instr-use="$PGO_DIR/perfil.profdata" "${PGO_NO_WARN[@]}")
    fi
    log "$mode ($CC${variant:+, $variant})"
    copy_brain "$dir/share/mentoria/brain"
    local -a flags
    read -ra flags <<<"$(mode_flags "$mode" "$CC")"
    flags+=("${pgo[@]}")
    local bin="$dir/bin" lib="$dir/lib/mentoria"
    build_sqlite "$CC" "$variant" "${pgo[@]}"
    mkdir -p "$bin" "$lib"
    "$CC" "${COMMON[@]}" "${flags[@]}" "${SHARED[@]}" "$DADOS_TARGET" \
        "$(sqlite_object_path "$CC" "$variant")" \
        -o "$lib/libmentoria-dados.so" -Wl,-soname,libmentoria-dados.so "${LIBS[@]}"
    "$CC" "${COMMON[@]}" "${flags[@]}" "${SHARED[@]}" "$INTERFACE_TARGET" \
        -o "$lib/libmentoria-interface.so" -Wl,-soname,libmentoria-interface.so "$RUNPATH_LIB" \
        -L"$lib" -lmentoria-dados "${LIBS[@]}"
    # shellcheck disable=SC2046  # as flags do pkg-config precisam ser divididas em palavras
    "$CC" "${COMMON[@]}" "${flags[@]}" "$APP_TARGET" -o "$bin/mentoria" "$RUNPATH_BIN" \
        -L"$lib" -lmentoria-interface -lmentoria-dados $(sdl_flags) $(curl_flags) "${LIBS[@]}"
    "$CC" "${COMMON[@]}" "${flags[@]}" "$AGENTE_TARGET" -o "$bin/mentoria-agente" "$RUNPATH_BIN" \
        -L"$lib" -lmentoria-dados "${LIBS[@]}"
    if [[ "$variant" == pgo-gerar ]]; then # o motor das capturas do treino, sobre as bibliotecas
        "$CC" "${COMMON[@]}" "${flags[@]}" "$TREINO_TARGET" -o "$bin/mentoria-treino" \
            "$RUNPATH_BIN" -L"$lib" -lmentoria-interface -lmentoria-dados "${LIBS[@]}"
    else # a ferramenta de desenvolvimento, em unidade única (sem o perfil, que não lhe serve)
        build_target "$CC" "$mode" "$HEADLESS_TARGET" "$bin/mentoria-headless"
    fi
}

# ---- PGO (docs/arquitetura.md, "PGO") ------------------------------------------------------------
#
# O release do Clang é otimizado com o perfil de uso (PGO por instrumentação): um release
# instrumentado em $OUT/pgo/gen roda o treino (pgo_treino), o llvm-profdata junta os contadores e o
# release compila com eles as bibliotecas, o SQLite, o app e a ferramenta. O perfil muda só a
# disposição do código e as escolhas do otimizador, nunca o resultado (sem -ffast-math e com
# -ffp-contract=off, as contas são as mesmas; os testes e as capturas não mudam). Medido no banco
# massivo (o treino é no pequeno): as cargas das telas 10 a 26% mais rápidas, o quadro parado 13 a
# 21% (docs/arquitetura.md). O perfil é refeito só quando o carimbo muda (o código, os dados do
# treino, este arquivo, o compilador). O headless e os testes não usam o perfil: o Clang dá às
# funções static o nome da unidade em que foram compiladas, e as deles são outras.
PGO_DIR="$OUT/pgo"
TREINO_TARGET="src/targets/mentoria_treino.c"
# O que mudou depois do treino só fica sem perfil (o código continua certo): sem aviso.
PGO_NO_WARN=(-Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date
             -Wno-profile-instr-missing)

# Se o release leva o perfil: com o Clang e o llvm-profdata, a não ser que PGO=0.
pgo_enabled() {
    [[ "${PGO:-1}" != 0 && "$CC" == *clang* ]] || return 1
    if ! command -v llvm-profdata >/dev/null; then
        log "release sem PGO: llvm-profdata não encontrado (Arch: pacman -S llvm)"
        return 1
    fi
}

# O carimbo do perfil: o compilador, este arquivo, o SQLite, o código e os dados do treino. Sem a
# linha da VERSAO: subir a versão muda só um texto do programa, não o código que o perfil mede, e o
# perfil de antes continua valendo.
pgo_stamp() {
    {
        "$CC" --version | head -n 1
        sed '/^VERSAO=/d' build.sh
        find "$SQLITE_DIR/sqlite3.c" src tests/dados dados/editais -type f -print0 \
            | LC_ALL=C sort -z | xargs -0 cat
    } | sha256sum | cut -c1-16
}

# O perfil do release, refeito quando o carimbo muda: o release instrumentado e o treino.
pgo_profile() {
    local stamp
    stamp="$(pgo_stamp)"
    if [[ -f "$PGO_DIR/perfil.profdata" && "$(cat "$PGO_DIR/perfil.carimbo" 2>/dev/null)" == "$stamp" ]]; then
        return
    fi
    rm -rf "$PGO_DIR"
    PGO_FASE=gerar build_mode release "$PGO_DIR/gen"
    pgo_treino "$PGO_DIR/gen"
    llvm-profdata merge -o "$PGO_DIR/perfil.profdata" "$PGO_DIR"/raw/*.profraw
    echo "$stamp" >"$PGO_DIR/perfil.carimbo"
}

# O treino: o uso de verdade com os dados de teste, numa pasta própria (nada do dono, nada de rede):
# as importações pelo app; as capturas de todas as telas pelo headless sobre as bibliotecas
# (shots_run: cliques, teclas, busca, rolagem, as provas e as correções); o roteiro inteiro da
# ferramenta dos agentes; e o app no vídeo offscreen. Cada módulo instrumentado (o executável e cada
# biblioteca) grava os contadores num arquivo próprio (%m), um por processo (%p).
pgo_treino() {
    local gen="$1" t="$PGO_DIR/treino"
    log "PGO: o treino (importação, capturas, ferramenta dos agentes e o app offscreen)"
    mkdir -p "$t" "$PGO_DIR/raw"
    local -x LLVM_PROFILE_FILE="$PGO_DIR/raw/%m-%p.profraw"
    local f screen
    for f in "$EDITAL" tests/dados/materiais-exemplo.json "$NOTAS" "$QUESTOES" "$CRONOGRAMA" \
        "$OBSERVACOES"; do
        "$gen/bin/mentoria" --banco "$t/app.db" --importar "$f" >/dev/null
    done
    shots_run "$gen/bin/mentoria-treino" "$t/capturas" treino >/dev/null
    agente_roteiro "treino do PGO" "$t/agente.db" "" "$gen/bin/mentoria-agente" >/dev/null
    for screen in cronograma edital materiais notas questoes simulados evolucao configuracoes; do
        SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$(abs_path "$t/estado")" \
            "$gen/bin/mentoria" --banco "$t/app.db" --screen "$screen" --frames 5 2>/dev/null
    done
}

# As suítes longas rodam em fatias (TEST_SHARD=k/n, tests/test.h), cada uma num processo: o número
# de fatias de cada uma (as outras, uma só).
declare -A TEST_SHARDS=([app]=8 [simulados]=2 [questoes_app]=2 [questoes]=3 [agente]=3 [db]=2
                         [crono]=2 [notas]=2)
TEST_MODULES=()
TEST_COMPILERS=(gcc clang)
# O pico de memória (MB) de uma fatia de cada suíte sob ASan e o da compilação de cada uma (a
# unidade única, com os sanitizers), medidos em 11/12/2026 (parallel_run, PAR_PESO); as outras,
# PAR_PESO_PADRAO. Medir de novo quando uma suíte crescer muito.
declare -A TEST_PESO=([questoes]=1850 [db]=1450 [material]=1250 [agente]=1250 [crono]=1150
                      [notas]=1100 [app]=1000 [discursivas]=800 [discursivas_app]=800
                      [questoes_app]=700 [simulados]=700 [personalizacao]=600 [markdown]=350)
# A compilação de um teste que inclui o app ou o banco chega a 1,1 GB; as dos módulos pequenos,
# ao padrão.
declare -A TEST_PESO_COMPILAR=([app]=1150 [questoes_app]=1150 [simulados]=1150
                               [discursivas_app]=1150 [notas]=1150 [personalizacao]=1150
                               [crono]=1000 [questoes]=1000 [db]=1000 [material]=1000
                               [agente]=1000 [discursivas]=1000)
# As outras compilações e os outros trabalhos do check (MB, medidos em 11/12/2026): um build
# inteiro, uma unidade de cada vez, chega a 1,1 GB; o clang-tidy de uma unidade, a 450 MB; o
# passeio, a 600 MB; a atualização de ponta a ponta compila três builds de teste ao mesmo tempo.
PESO_BUILD=1100
PESO_TIDY=450
PESO_PASSEIO=600
PESO_WINE=600
PESO_ATUALIZACAO=3000

# Os módulos `módulos` (todos, sem argumentos) em TEST_MODULES, os mais longos primeiro.
test_modules() {
    TEST_MODULES=("$@")
    if [[ ${#TEST_MODULES[@]} -eq 0 ]]; then
        TEST_MODULES=(app crono questoes_app simulados notas material questoes)
        for f in tests/test_*.c; do
            local name="${f#tests/test_}"
            name="${name%.c}"
            [[ " ${TEST_MODULES[*]} " == *" $name "* ]] || TEST_MODULES+=("$name")
        done
    fi
    for m in "${TEST_MODULES[@]}"; do
        [[ -f "tests/test_$m.c" ]] || die "teste inexistente: tests/test_$m.c"
    done
}

test_build_one() { build_target "$1" debug "tests/test_$2.c" "$OUT/test/$1/test_$2"; }

# Roda tests/test_<módulo> de `compilador`, inteiro ou só a fatia `k/n`.
test_run_one() {
    # Os testes não carregam driver de vídeo: o desenrolador rápido basta (o lento deixaria o
    # test_crono 10× mais lento, porque o SQLite aloca muito).
    TEST_SHARD="${3:-}" LSAN_OPTIONS="$LSAN_BASE" "$OUT/test/$1/test_$2"
}

# Enfileira a compilação dos testes de TEST_MODULES com TEST_COMPILERS.
test_build_jobs() {
    for m in "${TEST_MODULES[@]}"; do
        for cc in "${TEST_COMPILERS[@]}"; do
            PAR_PESO="${TEST_PESO_COMPILAR[$m]:-$PAR_PESO_PADRAO}" \
                parallel_run "compilar teste $m ($cc)" test_build_one "$cc" "$m"
        done
    done
}

# Enfileira os testes de TEST_MODULES (já compilados), as suítes longas em fatias.
test_run_jobs() {
    for m in "${TEST_MODULES[@]}"; do
        local n="${TEST_SHARDS[$m]:-1}"
        for cc in "${TEST_COMPILERS[@]}"; do
            local PAR_PESO="${TEST_PESO[$m]:-$PAR_PESO_PADRAO}"
            if [[ $n -eq 1 ]]; then
                parallel_run "teste $m ($cc)" test_run_one "$cc" "$m"
                continue
            fi
            local k
            for ((k = 0; k < n; k++)); do
                parallel_run "teste $m ($cc) $((k + 1))/$n" test_run_one "$cc" "$m" "$k/$n"
            done
        done
    done
}

cmd_test() {
    build_sqlite gcc
    build_sqlite clang
    test_modules "$@"
    log "testes com GCC e Clang ($JOBS de cada vez): compilar"
    parallel_begin test-compilar
    test_build_jobs
    parallel_wait || die "a compilação dos testes falhou"
    log "testes com GCC e Clang ($JOBS de cada vez): rodar"
    parallel_begin test
    test_run_jobs
    parallel_wait || die "há testes falhando"
}

# Os ajustes pequenos: o formato, o app e o headless em debug e
# todos os testes, só com o Clang, compilando e rodando em paralelo. O check completo (GCC,
# clang-tidy, Windows, Wine, o app real e as capturas do Linux × Windows) fica para o fim da leva.
cmd_rapido() {
    cmd_format --check
    check_defer_loop
    build_sqlite clang
    TEST_COMPILERS=(clang)
    test_modules
    log "rápido: compilar com o Clang ($JOBS de cada vez)"
    parallel_begin rapido-compilar
    parallel_run "debug (clang)" build_with clang debug
    test_build_jobs
    parallel_wait || die "a compilação falhou"
    log "rápido: testes com o Clang ($JOBS de cada vez)"
    parallel_begin rapido
    test_run_jobs
    parallel_wait || die "há testes falhando"
    log "rápido: tudo passou (o check completo fica para o fim da leva)"
}

# Os fuzzers (tests/fuzz_<módulo>.c): o check compila todos, para que nenhum fique para trás quando
# uma interface muda.
FUZZERS=(markdown math png jpeg font svg importar pacote)
# Os que usam o banco (o objeto do SQLite junto) e o tamanho máximo de uma entrada de cada um (o
# padrão, 4 KB; um arquivo de importação passa disso).
FUZZERS_DB=(importar)
declare -A FUZZ_MAX_LEN=([importar]=65536)

fuzz_build() {
    mkdir -p "$OUT/fuzz"
    local -a sqlite=()
    if [[ " ${FUZZERS_DB[*]} " == *" $1 "* ]]; then
        build_sqlite clang
        sqlite=("$(sqlite_object_path clang)")
    fi
    # shellcheck disable=SC2054  # a vírgula separa os sanitizers de uma flag só
    clang "${COMMON[@]}" -O1 -g -DBUILD_DEBUG=1 -fsanitize=fuzzer,address,undefined \
        -fno-sanitize-recover=all -fno-omit-frame-pointer "tests/fuzz_$1.c" "${sqlite[@]}" \
        -o "$OUT/fuzz/fuzz_$1" "${LIBS[@]}"
}

cmd_fuzz() {
    local module="${1:-}" seconds="${2:-60}"
    [[ " ${FUZZERS[*]} " == *" $module "* ]] || die "fuzzer inexistente: $module (há: ${FUZZERS[*]})"
    local exe="$OUT/fuzz/fuzz_$module" corpus="$OUT/fuzz/$module"
    local -a dict=() seeds=()
    [[ -f "tests/fuzz_$module.dict" ]] && dict=(-dict="tests/fuzz_$module.dict")
    # O corpus versionado entra como sementes (só leitura); o que o fuzzer acha fica em $OUT.
    [[ -d "tests/fuzz/$module" ]] && seeds=("tests/fuzz/$module")
    mkdir -p "$corpus"
    log "fuzz $module (clang, libFuzzer, $seconds s)"
    fuzz_build "$module"
    "$exe" -max_total_time="$seconds" -max_len="${FUZZ_MAX_LEN[$module]:-4096}" \
        -print_final_stats=1 "${dict[@]}" "$corpus" \
        "${seeds[@]}"
}

# ---- Volume massivo -----------------------------------------------------------------------------
# docs/arquitetura.md, "Volume massivo": tests/volume.c, em release e sem sanitizers, gera bancos de
# anos de uso em $OUT/volume/ (reaproveitando o de mesmo carimbo) e mede o programa inteiro sobre
# cópias deles (cp --reflink: no btrfs, a cópia de 1 GB não custa nada) e sobre o banco das
# capturas (a escala pequena, a referência do uso de hoje). Cada etapa acrescenta medidas a
# $OUT/volume/medidas.tsv; o relatório junta tudo numa tabela e em $OUT/volume/resultado.json. Não
# falha por tempo: só quando a geração ou uma operação dá erro.

VOLUME_EXE=""
VOLUME_MEDIDAS=""

# volume_proc <escala> <chave> [opções do processo] -- <comando...>: mede o comando (wall, CPU,
# pico).
volume_proc() {
    local escala="$1" key="$2"
    shift 2
    "$VOLUME_EXE" processo "$escala" "$key" "$VOLUME_MEDIDAS" "$@"
}

# Uma medida que o shell tira (um valor de um log, se dois resultados são iguais).
volume_put() { printf '%s\t%s\t%s\t%s\n' "$1" "$2" "$3" "$4" >>"$VOLUME_MEDIDAS"; }

# O banco das capturas (o de hoje): o edital real e os dados de tests/dados importados pelo
# headless, com o progresso dos roteiros (o de quinta, as baterias, as notas e os simulados), em
# quinta, 19/11, 20:42, e as miniaturas pela rede gravada (nada sai do computador); o headless o
# grava (--gravar) depois da captura do Cronograma.
volume_pequena() {
    local db="$OUT/volume/pequena.db" roteiro="$OUT/volume/roteiro-pequena.txt"
    log "volume: o banco pequeno (o das capturas) em $db"
    rm -rf "$db" "$db-wal" "$db-shm" "$OUT/volume/pequena-captura"
    mkdir -p "$OUT/volume/pequena-captura"
    # O simulado 3 é entregue pelo roteiro dos portais: o dos simulados entra sem ele.
    { cat tests/dados/roteiro-quinta.txt tests/dados/roteiro-portais.txt \
          tests/dados/roteiro-questoes.txt tests/dados/roteiro-notas.txt
      grep -v 'simulado-exemplo-3' tests/dados/roteiro-simulados.txt; } >"$roteiro"
    "$OUT/release/bin/mentoria-headless" --gravar "$db" --out "$OUT/volume/pequena-captura" \
        --theme escuro --screen cronograma --importar "$EDITAL" \
        --importar tests/dados/materiais-exemplo.json --importar "$QUESTOES" \
        --importar tests/dados/baterias-ligacoes.json --importar tests/dados/simulados-exemplo.json \
        --importar "$NOTAS" --importar "$QUESTOES_TREINO" --importar "$OBSERVACOES" \
        --rede tests/dados/rede/manifesto.txt --roteiro "$roteiro" --date 2026-11-19 --hora 20:42 \
        >/dev/null
}

# (C) A ferramenta dos agentes de release, como processo, numa cópia do banco: as leituras de
# sempre, as páginas, a busca, o diário inteiro, uma consulta pesada nas visões, a conferência e a
# cópia de segurança.
volume_agente() {
    local escala="$1" db="$2" work="$3"
    local -a ag=("$OUT/release/bin/mentoria-agente")
    log "volume ($escala): a ferramenta dos agentes"
    volume_proc "$escala" C.estado --vezes 3 --saida "$work/estado.json" -- \
        "${ag[@]}" estado --banco "$db"
    volume_proc "$escala" C.resumo --vezes 3 -- "${ag[@]}" resumo --banco "$db"
    volume_proc "$escala" C.topicos.primeira_pagina --vezes 3 --saida "$work/topicos.json" -- \
        "${ag[@]}" topicos --limite 50 --banco "$db"
    # A página do meio: os cursores das de antes, sem medir.
    local total cursor i
    total="$(sed -n 's/.*"total":\([0-9]*\).*/\1/p' "$work/topicos.json")"
    cursor="$(sed -n 's/.*"proximo":"\([0-9a-f]*\)".*/\1/p' "$work/topicos.json")"
    for ((i = 2; i <= (total + 49) / 50 / 2 && ${#cursor} > 0; i++)); do
        cursor="$("${ag[@]}" topicos --limite 50 --depois "$cursor" --banco "$db" \
            | sed -n 's/.*"proximo":"\([0-9a-f]*\)".*/\1/p')"
    done
    if [[ -n "$cursor" ]]; then
        volume_proc "$escala" C.topicos.pagina_do_meio --vezes 3 -- \
            "${ag[@]}" topicos --limite 50 --depois "$cursor" --banco "$db"
    fi
    volume_proc "$escala" C.questoes.busca --vezes 3 -- \
        "${ag[@]}" questoes --busca licitação --banco "$db"
    volume_proc "$escala" C.desempenho.topico --vezes 3 -- \
        "${ag[@]}" desempenho --por topico --banco "$db"
    volume_proc "$escala" C.desempenho.semana --vezes 3 -- \
        "${ag[@]}" desempenho --por semana --banco "$db"
    volume_proc "$escala" C.erros --vezes 3 -- "${ag[@]}" erros --banco "$db"
    volume_proc "$escala" C.evolucao --vezes 3 -- "${ag[@]}" evolucao --banco "$db"
    volume_proc "$escala" C.mudancas.primeira_pagina --vezes 3 -- \
        "${ag[@]}" mudancas --desde 0 --limite 1000 --banco "$db"
    local last
    last="$(sed -n 's/.*"revisao":\([0-9]*\).*/\1/p' "$work/estado.json")"
    volume_proc "$escala" C.mudancas.pagina_do_meio --vezes 3 -- \
        "${ag[@]}" mudancas --desde "$(( ${last:-0} / 2 ))" --limite 1000 --banco "$db"
    volume_proc "$escala" C.sql.acerto_por_materia_e_mes --vezes 3 -- "${ag[@]}" sql \
        "SELECT materia_nome, strftime('%Y-%m', dia) AS mes, count(*) AS respostas, round(100.0 * avg(certa), 1) AS acerto FROM v_tentativa WHERE primeira AND conta GROUP BY 1, 2 ORDER BY 1, 2" \
        --maximo 5000 --banco "$db"
    volume_proc "$escala" C.verificar -- "${ag[@]}" verificar --banco "$db"
    volume_proc "$escala" C.copia -- "${ag[@]}" copia --banco "$db"
    rm -rf "$work/backup"
}

# (D) A importação pela ferramenta: os arquivos que um agente escreveria (5 mil questões, mil notas,
# 5 mil materiais, 90 dias de plano), validados e importados numa cópia do banco.
volume_importacao() {
    local escala="$1" db="$2" work="$3"
    local -a ag=("$OUT/release/bin/mentoria-agente")
    log "volume ($escala): a importação"
    "$VOLUME_EXE" arquivos "$db" "$work/arquivos"
    cp --reflink=auto "$db" "$work/importar.db"
    local f
    for f in questoes notas materiais cronograma; do
        local -a files=("$work/arquivos/$f-"*.json)
        volume_proc "$escala" "D.$f.validar" -- \
            "${ag[@]}" validar "${files[@]}" --banco "$work/importar.db"
        volume_proc "$escala" "D.$f.importar" -- \
            "${ag[@]}" importar "${files[@]}" --banco "$work/importar.db"
    done
}

# (E) O app real de release no vídeo offscreen, sem rede (unshare, onde houver), até o terceiro
# quadro: a mediana de cinco aberturas, e o "primeiro quadro em" que o próprio app registra no log.
volume_app() {
    local escala="$1" db="$2" work="$3"
    log "volume ($escala): o app real (offscreen)"
    cp --reflink=auto "$db" "$work/app.db"
    local estado
    estado="$(abs_path "$work/estado")"
    rm -rf "$estado"
    local -a semrede=()
    unshare -rn true 2>/dev/null && semrede=(unshare -rn)
    volume_proc "$escala" E.app.abrir_ate_3_quadros --vezes 5 -- env SDL_VIDEO_DRIVER=offscreen \
        XDG_STATE_HOME="$estado" "${semrede[@]}" \
        "$OUT/release/bin/mentoria" --banco "$work/app.db" --frames 3
    local first
    first="$(sed -n 's/.*primeiro quadro em \([0-9.]*\) ms.*/\1/p' "$estado/mentoria/mentoria.log" \
        | sort -n | awk '{ v[NR] = $1 } END { if (NR) print v[int((NR + 1) / 2)] }')"
    [[ -z "$first" ]] || volume_put "$escala" E.app.primeiro_quadro_no_log "$first" ms
}

# (F) No Wine: a ferramenta e o headless do Windows sobre o mesmo banco, o tempo e se dão o mesmo
# resultado que os do Linux (o JSON igual, a captura igual byte a byte).
volume_wine() {
    local escala="$1" db="$2" work="$3"
    if ! command -v wine >/dev/null || ! command -v "$MINGW_CC" >/dev/null; then
        log "wine ou $MINGW_CC não encontrado: o Windows ficou de fora do volume"
        return
    fi
    log "volume ($escala): o Windows (Wine)"
    cmd_windows
    local -a ag=("$OUT/release/bin/mentoria-agente")
    local -a wag=(env WINEDEBUG=-all wine "$OUT/windows/mentoria-agente.exe")
    cp --reflink=auto "$db" "$work/linux.db"
    cp --reflink=auto "$db" "$work/wine.db"
    local op key igual
    for op in estado resumo "topicos --limite 50" "desempenho --por semana" evolucao; do
        local -a args=()
        read -ra args <<<"$op"
        key="${args[0]}"
        volume_proc "$escala" "F.agente.$key.linux" --vezes 3 --saida "$work/f-linux-$key.json" -- \
            "${ag[@]}" "${args[@]}" --banco "$work/linux.db"
        volume_proc "$escala" "F.agente.$key.wine" --vezes 3 --saida "$work/f-wine-$key.json" -- \
            "${wag[@]}" "${args[@]}" --banco "$work/wine.db"
        # (O estado diz o caminho do banco: cada sistema tem o seu arquivo.) O mesmo JSON, não os
        # mesmos bytes: no Windows, com o stdout num arquivo, o não ASCII sai como \uXXXX
        # (ag_json_ascii); o jq decodifica os dois.
        igual=0
        cmp -s <(jq -cS . "$work/f-linux-$key.json" | sed "s#$work/linux.db#BANCO#g") \
            <(jq -cS . "$work/f-wine-$key.json" | sed "s#$work/wine.db#BANCO#g") && igual=1
        volume_put "$escala" "F.agente.$key.igual" "$igual" n
    done
    cp --reflink=auto "$db" "$work/headless-linux.db"
    cp --reflink=auto "$db" "$work/headless-wine.db"
    local -a captura=(--theme escuro --screen cronograma --date 2026-11-19 --hora 20:42)
    rm -rf "$work/captura-linux" "$work/captura-wine"
    mkdir -p "$work/captura-linux" "$work/captura-wine"
    volume_proc "$escala" F.headless.linux --vezes 3 -- "$OUT/release/bin/mentoria-headless" \
        --banco "$work/headless-linux.db" --out "$work/captura-linux" "${captura[@]}"
    volume_proc "$escala" F.headless.wine --vezes 3 -- env WINEDEBUG=-all wine \
        "$OUT/windows/mentoria-headless.exe" --banco "$work/headless-wine.db" \
        --out "$work/captura-wine" "${captura[@]}"
    igual=0
    cmp -s "$work/captura-linux/cronograma-escuro.png" "$work/captura-wine/cronograma-escuro.png" \
        && igual=1
    volume_put "$escala" F.headless.captura_igual "$igual" n
    volume_limpar "$work"
}

# Mede uma escala: (A e B) o medidor numa cópia, com as capturas de cada cena; (C) a ferramenta;
# (D) a importação; (E) o app real.
volume_medir() {
    local escala="$1" db="$2" work="$OUT/volume/trabalho-$1"
    rm -rf "$work"
    mkdir -p "$work"
    log "volume ($escala): as cargas das telas e o quadro do app"
    cp --reflink=auto "$db" "$work/medir.db"
    # Um processo para cada etapa: a memória do quadro (VmRSS, VmHWM) é só a do app.
    "$VOLUME_EXE" medir "$escala" "$work/medir.db" "$VOLUME_MEDIDAS" --etapa cargas
    "$VOLUME_EXE" medir "$escala" "$work/medir.db" "$VOLUME_MEDIDAS" --etapa quadros \
        --capturas "$work/capturas"
    cp --reflink=auto "$db" "$work/agente.db"
    volume_agente "$escala" "$work/agente.db" "$work"
    volume_importacao "$escala" "$db" "$work"
    volume_app "$escala" "$db" "$work"
    volume_limpar "$work"
}

# As cópias dos bancos saem no fim de cada etapa (fora do btrfs, o cp --reflink copia de verdade:
# 1,2 GB cada uma no massivo); ficam as capturas, os arquivos da importação e as saídas.
volume_limpar() { rm -f -- "$1"/*.db "$1"/*.db-wal "$1"/*.db-shm; }

# ---- Passeio aleatório (tests/passeio.c; docs/arquitetura.md, "Passeio aleatório") -------------

# Os "hojes" de cada rodada: antes da semana de teste, no meio dela, no fim e depois do plano.
PASSEIO_DATAS=(2026-11-12 2026-11-19 2026-11-22 2026-12-06)

passeio_build() {
    build_target clang debug tests/passeio.c "$OUT/passeio/passeio"
}

# Os bancos de partida em $OUT/passeio: o das capturas (o edital real e os dados de tests/dados,
# com o progresso dos roteiros e as respostas discursivas, feito pelo headless `$1`) e o do gerador
# do volume na escala mínima. Cada rodada usa uma cópia (e o passeio dá a ela um segundo cargo).
passeio_dados() {
    local headless="$1" dir="$OUT/passeio"
    mkdir -p "$dir/captura"
    rm -f "$dir"/base-*.db*
    { cat tests/dados/roteiro-quinta.txt tests/dados/roteiro-portais.txt \
          tests/dados/roteiro-questoes.txt tests/dados/roteiro-notas.txt \
          tests/dados/roteiro-discursivas.txt
      grep -v 'simulado-exemplo-3' tests/dados/roteiro-simulados.txt; } >"$dir/roteiro.txt"
    XDG_STATE_HOME="$PWD/$dir/estado" "$headless" --gravar "$dir/base-capturas.db" \
        --out "$dir/captura" --theme escuro --screen cronograma --importar "$EDITAL" \
        --importar tests/dados/materiais-exemplo.json --importar "$QUESTOES" \
        --importar tests/dados/baterias-ligacoes.json --importar tests/dados/simulados-exemplo.json \
        --importar "$NOTAS" --importar "$QUESTOES_TREINO" \
        --importar tests/dados/discursivas-exemplo.json --importar "$OBSERVACOES" \
        --rede tests/dados/rede/manifesto.txt --roteiro "$dir/roteiro.txt" --date 2026-11-19 \
        --hora 20:42 >/dev/null
    "$dir/passeio" gerar "$dir/base-volume.db" >/dev/null
}

# Uma rodada: uma cópia do banco `base` ("capturas" ou "volume"), `passos` ações da `semente` a
# partir do dia `data`. O registro fica em $OUT/passeio/<base>-<semente>-<data>.txt.
passeio_rodada() {
    local base="$1" passos="$2" semente="$3" data="$4" dir="$OUT/passeio"
    local nome="$base-$semente-$data"
    rm -f "$dir/$nome".db*
    cp "$dir/base-$base.db" "$dir/$nome.db"
    if ! "$dir/passeio" rodar "$dir/$nome.db" "$passos" "$semente" "$dir/$nome.txt" "$data" \
        >"$dir/$nome.relatorio" 2>"$dir/$nome.erros"; then
        tail -n 30 "$dir/$nome.erros" >&2
        echo "o passeio caiu: $dir/$nome.txt (./build.sh passeio repetir $dir/$nome.txt)" >&2
        return 1
    fi
    rm -f "$dir/$nome".db*
    head -n 1 "$dir/$nome.relatorio"
}

# O trecho do check: as duas bases, duas sementes, poucos passos (um minuto e pouco).
passeio_check() {
    passeio_dados "$OUT/release/bin/mentoria-headless"
    local rc=0 base
    for base in capturas volume; do
        passeio_rodada "$base" 150 23 2026-11-19 || rc=1
        passeio_rodada "$base" 150 811 2026-12-06 || rc=1
    done
    return "$rc"
}

# ./build.sh passeio [passos] [semente]: as duas bases em cada data de PASSEIO_DATAS, em paralelo
# (padrão: 3000 passos, semente 1); ./build.sh passeio repetir REGISTRO refaz uma rodada (do banco
# de partida que o nome do registro diz) e ./build.sh passeio reduzir REGISTRO a encolhe.
cmd_passeio() {
    mkdir -p "$OUT/passeio"
    build_mode debug
    passeio_build
    case "${1:-}" in
        repetir | reduzir)
            local registro="$2" base
            base="$(basename "$registro")"
            base="${base%%-*}"
            [[ -f "$OUT/passeio/base-$base.db" ]] || passeio_dados "$OUT/debug/bin/mentoria-headless"
            if [[ "$1" == repetir ]]; then
                cp "$OUT/passeio/base-$base.db" "$OUT/passeio/repetir.db"
                "$OUT/passeio/passeio" repetir "$OUT/passeio/repetir.db" "$registro"
            else
                python3 -I scripts/reduzir_passeio.py "$OUT/passeio/passeio" \
                    "$OUT/passeio/base-$base.db" "$registro"
            fi
            ;;
        *)
            local passos="${1:-3000}" semente="${2:-1}" base data
            passeio_dados "$OUT/debug/bin/mentoria-headless"
            log "passeio: $passos passos por rodada, semente $semente ($JOBS de cada vez)"
            parallel_begin passeio
            for base in capturas volume; do
                for data in "${PASSEIO_DATAS[@]}"; do
                    parallel_run "passeio $base $data" passeio_rodada "$base" "$passos" "$semente" "$data"
                done
            done
            parallel_wait || die "o passeio caiu (acima: o registro e como refazer)"
            ;;
    esac
}

# ./build.sh volume [grande|massivo|fogo|ambos]: o banco pequeno e a escala pedida (padrão: grande),
# medidos; o Windows (Wine) com o banco grande (o massivo, se só ele foi pedido); a tabela e o
# resultado.json.
cmd_volume() {
    local -a escalas
    case "${1:-grande}" in
        grande) escalas=(grande) ;;
        massivo | massiva) escalas=(massiva) ;;
        fogo) escalas=(fogo) ;;
        ambos) escalas=(grande massiva) ;;
        minima) escalas=(minima) ;; # a do teste, para conferir o próprio comando em segundos
        *) die "escala desconhecida: $1 (grande, massivo, fogo ou ambos)" ;;
    esac
    build_mode release
    VOLUME_EXE="$OUT/volume/volume"
    VOLUME_MEDIDAS="$OUT/volume/medidas.tsv"
    log "volume: o medidor (tests/volume.c, release)"
    build_target "$CC" release tests/volume.c "$VOLUME_EXE"
    rm -f "$VOLUME_MEDIDAS"
    volume_pequena
    volume_medir pequena "$OUT/volume/pequena.db"
    local escala
    for escala in "${escalas[@]}"; do
        log "volume: a escala $escala"
        "$VOLUME_EXE" gerar "$escala" "$OUT/volume/$escala.db" "$VOLUME_MEDIDAS"
        volume_medir "$escala" "$OUT/volume/$escala.db"
    done
    escala="${escalas[0]}"
    volume_wine "$escala" "$OUT/volume/$escala.db" "$OUT/volume/trabalho-$escala"
    "$VOLUME_EXE" relatorio "$VOLUME_MEDIDAS" "$OUT/volume/resultado.json"
}

# ---- Qualificação de lançamento -----------------------------------------------------------------
# docs/arquitetura.md, "Qualificação de lançamento": a bateria longa antes de uma versão pública,
# separada do check do dia a dia (horas, não minutos). As etapas rodam todas, em ordem, cada uma
# com o log em $OUT/qualificacao/<etapa>.log, e o resumo sai no fim com a duração de cada uma; uma
# que falha não impede as outras (o resumo diz quais), e o comando sai com 1 se alguma falhou.
#   check      a verificação inteira (cmd_check)
#   volume     o volume grande, com os tetos de tests/limites.tsv conferidos (volume conferir)
#   fuzz       cada fuzzer de FUZZERS por QUAL_FUZZ segundos (padrão: 600), JOBS de cada vez
#   passeio    as oito rodadas do passeio com QUAL_PASSOS passos (padrão: 20000) e a semente
#              QUAL_SEMENTE (padrão: a data de hoje, AAAAMMDD: cada dia explora outro caminho, e o
#              registro de uma falha a refaz)
# QUAL_ETAPAS escolhe quais, na ordem dada (padrão: todas), para refazer só a que falhou.

qual_volume() {
    cmd_volume grande
    "$VOLUME_EXE" conferir "$VOLUME_MEDIDAS" tests/limites.tsv
}

qual_fuzz() {
    local module seconds="${QUAL_FUZZ:-600}"
    build_sqlite clang # antes: os fuzzers do banco (FUZZERS_DB) não o compilam ao mesmo tempo
    parallel_begin qualificacao-fuzz
    for module in "${FUZZERS[@]}"; do
        parallel_run "fuzz $module ($seconds s)" cmd_fuzz "$module" "$seconds"
    done
    parallel_wait
}

qual_passeio() {
    cmd_passeio "${QUAL_PASSOS:-20000}" "${QUAL_SEMENTE:-$(date +%Y%m%d)}"
}

cmd_qualificacao() {
    local dir="$OUT/qualificacao" etapa start status failed=0
    local -a resumo=() etapas=()
    read -ra etapas <<<"${QUAL_ETAPAS:-check volume fuzz passeio}"
    for etapa in "${etapas[@]}"; do
        [[ " check volume fuzz passeio " == *" $etapa "* ]] ||
            die "etapa desconhecida da qualificação: $etapa (há: check volume fuzz passeio)"
    done
    mkdir -p "$dir"
    for etapa in "${etapas[@]}"; do
        log "qualificação: $etapa (o log em $dir/$etapa.log)"
        start=$SECONDS
        status=0
        case "$etapa" in
            check) (set -e; cmd_check) >"$dir/$etapa.log" 2>&1 || status=$? ;;
            *) (set -e; "qual_$etapa") >"$dir/$etapa.log" 2>&1 || status=$? ;;
        esac
        if (( status == 0 )); then
            resumo+=("$(printf '   ok  %-8s %5d min' "$etapa" $(((SECONDS - start + 59) / 60)))")
        else
            resumo+=("$(printf '\033[31m   FALHOU\033[0m  %-8s %5d min  (%s)' "$etapa" \
                $(((SECONDS - start + 59) / 60)) "$dir/$etapa.log")")
            failed=1
        fi
        printf '%s\n' "${resumo[-1]}" >&2
    done
    log "qualificação: o resumo"
    printf '%s\n' "${resumo[@]}" >&2
    (( failed == 0 )) || die "a qualificação falhou (acima: as etapas e os logs)"
    log "qualificação: tudo passou"
}

fetch_sdl3_mingw() {
    if [[ -f "$SDL3_MINGW_DIR/.version" && "$(cat "$SDL3_MINGW_DIR/.version")" == "$SDL3_MINGW_VERSION" ]]; then
        return
    fi
    local name="SDL3-devel-$SDL3_MINGW_VERSION-mingw.tar.gz"
    local tarball="$THIRD_PARTY/downloads/$name"
    mkdir -p "$THIRD_PARTY/downloads"
    if [[ ! -f "$tarball" ]]; then
        log "baixando $name"
        curl -fsSL -o "$tarball.part" \
            "https://github.com/libsdl-org/SDL/releases/download/release-$SDL3_MINGW_VERSION/$name"
        mv "$tarball.part" "$tarball"
    fi
    if ! echo "$SDL3_MINGW_SHA256  $tarball" | sha256sum -c --quiet - >/dev/null 2>&1; then
        rm -f "$tarball"
        die "SHA-256 do $name não confere (arquivo removido)"
    fi
    rm -rf "$SDL3_MINGW_DIR"
    mkdir -p "$SDL3_MINGW_DIR"
    tar xzf "$tarball" -C "$SDL3_MINGW_DIR" --strip-components=2 \
        "SDL3-$SDL3_MINGW_VERSION/x86_64-w64-mingw32"
    echo "$SDL3_MINGW_VERSION" > "$SDL3_MINGW_DIR/.version"
}

# win_exports <arquivo .aux> <objetos...> -- <cabeçalhos públicos...>: as funções que uma DLL
# exporta, uma por linha. São as declaradas nos cabeçalhos públicos dela (o -aux-info do GCC diz o
# arquivo de cada declaração: quem lê o C é o compilador) que os objetos dela definem: a mesma regra
# do pragma de visibilidade das bibliotecas do Linux (o check compara as duas listas).
win_exports() {
    local aux="$1"
    shift
    local -a objects=()
    while [[ "$1" != -- ]]; do
        objects+=("$1")
        shift
    done
    shift
    local headers
    headers="$(printf '%s\n' "$@" | sed 's/[.]/\\./g' | paste -sd'|')"
    LC_ALL=C comm -12 \
        <(sed -nE "s#^/\* ($headers):[0-9]+:[A-Z]+ \*/ extern [^(]*[ *]([A-Za-z_][A-Za-z0-9_]*) \(.*#\2#p" \
            "$aux" | LC_ALL=C sort -u) \
        <(x86_64-w64-mingw32-nm -g --defined-only "${objects[@]}" |
            awk 'NF == 3 && $2 ~ /^[TDRB]$/ { print $3 }' | LC_ALL=C sort -u)
}

# win_dll <nome> <unidade> <cabeçalhos: nome do array> [objetos e bibliotecas...]: a DLL
# <nome>.dll em $OUT/windows, com o .def de win_exports e a biblioteca de importação em
# $OUT/obj/windows/lib<nome>.dll.a (para quem liga contra ela).
win_dll() {
    local name="$1" unit="$2"
    local -n headers_ref="$3"
    shift 3
    local obj="$OUT/obj/windows" dir="$OUT/windows"
    local -a win=(-D__USE_MINGW_ANSI_STDIO=1)
    local -a objects=("$obj/$name.o")
    "$MINGW_CC" "${COMMON[@]}" "${RELEASE[@]}" "${HARDEN[@]}" "${win[@]}" -c "$unit" \
        -o "$obj/$name.o" -aux-info "$obj/$name.aux"
    if [[ "$name" == mentoria-dados ]]; then
        "$MINGW_CC" "${COMMON[@]}" "${RELEASE[@]}" "${HARDEN[@]}" "${win[@]}" \
            -c src/base/base_win32.c -o "$obj/base_win32.o"
        objects+=("$obj/base_win32.o")
    fi
    { echo "LIBRARY $name.dll"; echo EXPORTS; win_exports "$obj/$name.aux" "${objects[@]}" -- \
        "${headers_ref[@]}"; } >"$obj/$name.def"
    "$MINGW_CC" "${RELEASE[@]}" -shared -o "$dir/$name.dll" "${objects[@]}" "$@" \
        "$obj/$name.def" -Wl,--out-implib,"$obj/lib$name.dll.a" -static-libgcc \
        "${HARDEN_WINDOWS_LINK[@]}" "${LIBS[@]}"
}

# win_resources <arquivo .exe> <descrição em ASCII>: os recursos do .exe (assets/icon/mentoria.rc,
# com o nome, a descrição e a versão num .rc gerado ao lado do objeto) compilados pelo windres;
# escreve o caminho do objeto. O windres (binutils 2.45) desmonta um caminho com espaço que passa de
# uns 100 bytes, mesmo com --use-temp-file: o pré-processador recebe pedaços de memória ("cc1: fatal
# error: ENTIFICATION=C"). Numa pasta com espaço no nome ("Área de trabalho"), um OUT absoluto
# quebrava os .exe: o windres roda numa pasta temporária sem espaço, com cópias do .rc e do que ele
# inclui, e o objeto volta para o lugar.
win_resources() {
    local exe="$1" description="$2" obj="$OUT/obj/windows"
    local rc="$obj/recursos-${exe%.exe}.rc" # outro nome: este inclui o mentoria.rc
    printf '#define MENTORIA_ARQUIVO "%s"\n#define MENTORIA_DESCRICAO "%s"\n' "$exe" "$description" >"$rc"
    printf '#define MENTORIA_VERSAO_TEXTO "%s"\n#define MENTORIA_VERSAO_NUMEROS %s, 0\n' \
        "$VERSAO" "${VERSAO//./, }" >>"$rc"
    printf '#include "mentoria.rc"\n' >>"$rc"
    local work status=0
    work="$(mktemp -d)"
    cp "$rc" assets/icon/mentoria.rc assets/icon/mentoria.ico assets/icon/mentoria.manifest "$work"/
    (cd "$work" && "$MINGW_WINDRES" --use-temp-file -I . "${rc##*/}" -O coff -o recursos-rc.o) \
        || status=$?
    if [[ $status -eq 0 ]]; then
        mv "$work/recursos-rc.o" "${rc%.rc}-rc.o"
    fi
    rm -rf "$work"
    [[ $status -eq 0 ]] || die "windres falhou nos recursos de $exe"
    echo "${rc%.rc}-rc.o"
}

cmd_windows() {
    command -v "$MINGW_CC" >/dev/null || die "$MINGW_CC não encontrado (Arch: pacman -S mingw-w64-gcc)"
    command -v "$MINGW_WINDRES" >/dev/null \
        || die "$MINGW_WINDRES não encontrado (Arch: pacman -S mingw-w64-binutils)"
    fetch_sdl3_mingw
    build_sqlite "$MINGW_CC"
    local dir="$OUT/windows" obj="$OUT/obj/windows"
    log "windows ($MINGW_CC, SDL3 $SDL3_MINGW_VERSION)"
    mkdir -p "$dir" "$obj"
    local -a win=(-D__USE_MINGW_ANSI_STDIO=1 -static-libgcc)
    # As bibliotecas: a de dados (com o SQLite dentro) e a da interface sobre ela.
    win_dll mentoria-dados "$DADOS_TARGET" DADOS_HEADERS "$(sqlite_object_path "$MINGW_CC")"
    local -a interface_headers=(src/app/app.h src/targets/mentoria_bibliotecas.h)
    win_dll mentoria-interface "$INTERFACE_TARGET" interface_headers -L"$obj" -lmentoria-dados
    # Os executáveis finos, cada um com os recursos (o ícone, o manifesto e a versão:
    # assets/icon/mentoria.rc). A rede no Windows (WinHTTP, do sistema, carregada na primeira busca)
    # e o começo comum de todo .exe são unidades separadas: <windows.h> não entra na principal
    # (docs/convencoes.md).
    local app_res agente_res headless_res
    app_res="$(win_resources mentoria.exe "MentorIA")"
    agente_res="$(win_resources mentoria-agente.exe "Ferramenta dos agentes do MentorIA")"
    headless_res="$(win_resources mentoria-headless.exe "Capturas do MentorIA")"
    local -a flags
    read -ra flags <<<"$(mode_flags release "$MINGW_CC")"
    "$MINGW_CC" "${COMMON[@]}" "${flags[@]}" "${win[@]}" "$APP_TARGET" \
        src/platform/sdl3/platform_net_winhttp.c src/platform/sdl3/platform_overlay_win32.c \
        src/platform/platform_win32.c "$app_res" \
        -o "$dir/mentoria.exe" -isystem "$SDL3_MINGW_DIR/include" -L"$SDL3_MINGW_DIR/lib" \
        -L"$obj" -lmentoria-interface -lmentoria-dados -lSDL3 -mwindows "${LIBS[@]}" \
        "${HARDEN_WINDOWS_LINK[@]}"
    "$MINGW_CC" "${COMMON[@]}" "${flags[@]}" "${win[@]}" "$AGENTE_TARGET" \
        src/platform/platform_win32.c "$agente_res" -o "$dir/mentoria-agente.exe" -L"$obj" \
        -lmentoria-dados "${LIBS[@]}" "${HARDEN_WINDOWS_LINK[@]}"
    build_target "$MINGW_CC" release "$HEADLESS_TARGET" "$dir/mentoria-headless.exe" "${win[@]}" \
        "$headless_res"
    # O instalador e desinstalador (docs/versoes.md, "O instalador do Windows"): à parte, sem as
    # bibliotecas (ele roda antes de elas existirem no computador e depois de saírem), com a base, o
    # png e a atualização dentro; a janela com os controles do sistema (comctl32), os atalhos (ole32,
    # shell32) e o registro. O pacote leva o desinstalar.exe; o instalador é ele com o zip do
    # release no fim (dist_instalador).
    local instalador_res
    instalador_res="$(win_resources desinstalar.exe "Instalador do MentorIA")"
    "$MINGW_CC" "${COMMON[@]}" "${flags[@]}" "${win[@]}" src/targets/mentoria_instalador.c \
        src/base/base_win32.c src/platform/platform_win32.c src/platform/instalador_win32.c \
        "$instalador_res" -o "$dir/desinstalar.exe" -mwindows -lcomctl32 -lole32 -luuid -lshell32 \
        "${LIBS[@]}" "${HARDEN_WINDOWS_LINK[@]}"
    cp "$SDL3_MINGW_DIR/bin/SDL3.dll" "$dir/"
    # As licenças vão junto do .exe: SDL3 (zlib) e as de terceiros embutidos (as fontes e os dados
    # do Markdown; docs/dependencias.md), por dist_licenses.
    cp "$SDL3_MINGW_DIR/share/licenses/SDL3/LICENSE.txt" "$dir/SDL3-LICENSE.txt"
    copy_brain "$dir/brain"
    dist_licenses "$dir"
}

# ---- Distribuição e instalação ------------------------------------------------------------------
# docs/arquitetura.md, "Bibliotecas e executáveis": o pacote leva o app com janela, a ferramenta
# dos agentes e as duas bibliotecas, despidos, com os símbolos de depuração à parte; o headless é
# ferramenta de desenvolvimento e fica de fora.

# As licenças que vão no pacote: a do MentorIA (LICENSE.md) e as de terceiros, a de cada fonte
# embutida (as licenças de assets/fonts/) e tudo de assets/licencas/ (os avisos dos dados do
# Markdown e as marcas dos agentes de IA, MARCAS.txt).
dist_licenses() {
    local dir="$1"
    local -a licenses
    mapfile -t licenses < <({
        find assets/fonts -maxdepth 1 -type f \( -name '*LICENSE*' -o -name '*OFL*' \)
        find assets/licencas -maxdepth 1 -type f
    } | sort)
    [[ ${#licenses[@]} -gt 0 ]] || die "nenhuma licença em assets/fonts/ e assets/licencas/"
    [[ -f assets/licencas/Unicode-LICENSE.txt && -f assets/licencas/WHATWG-HTML-LICENSE.txt &&
        -f assets/licencas/MARCAS.txt ]] ||
        die "faltam em assets/licencas/ os avisos dos dados do Markdown ou o das marcas"
    [[ -f LICENSE.md ]] || die "falta a licença do MentorIA (LICENSE.md)"
    mkdir -p "$dir"
    cp LICENSE.md "${licenses[@]}" "$dir/"
}

# dist_strip <objcopy> <origem> <destino> <arquivo .debug>: o binário despido em `destino` e as
# informações de depuração em `arquivo .debug`, ligadas a ele pelo .gnu_debuglink (o gdb as acha
# sozinho na pasta .debug/ ao lado do binário). Executável: tira a tabela de símbolos inteira;
# biblioteca: só o que a ligação dinâmica não usa.
dist_strip() {
    local objcopy="$1" from="$2" to="$3" debug="$4"
    local what=--strip-all
    [[ "$from" == *.so || "$from" == *.dll ]] && what=--strip-unneeded
    mkdir -p "$(dirname "$to")" "$(dirname "$debug")"
    if [[ "$objcopy" == objcopy ]]; then
        # No Linux, os símbolos à parte pelo elfutils (como os pacotes de depuração das
        # distribuições): o --only-keep-debug do objcopy deixa no arquivo um buraco do tamanho das
        # seções de dados (as fontes), e o eu-strip não; as seções comprimidas (zlib, o formato
        # padrão do ELF, que o gdb, o lldb, o perf e o elfutils leem direto). A mesma informação em
        # um quinto do tamanho (5,5 MB → 1,1 MB na interface).
        command -v eu-strip >/dev/null && command -v eu-elfcompress >/dev/null \
            || die "eu-strip e eu-elfcompress não encontrados (Arch: pacman -S elfutils)"
        eu-strip -f "$debug" -o "$to.despido.$$" "$from"
        rm -f "$to.despido.$$" # o binário despido sai do objcopy abaixo, como no Windows
        eu-elfcompress -q -t zlib "$debug"
    else
        "$objcopy" --only-keep-debug "$from" "$debug"
    fi
    chmod -x "$debug"
    "$objcopy" "$what" --remove-section=.gnu_debuglink "$from" "$to.tmp"
    # O .gnu_debuglink guarda só o nome do arquivo e o CRC dele: a pasta é a de quem procura.
    local stripped
    stripped="$(abs_path "$to.tmp")"
    (cd "$(dirname "$debug")" && "$objcopy" --add-gnu-debuglink="$(basename "$debug")" "$stripped")
    mv -f "$to.tmp" "$to"
}

# O .desktop do pacote (o menu do sistema), com o Exec pelo nome (o bin/ no PATH): o instalar.sh
# grava nele o caminho de verdade. O nome do arquivo e o StartupWMClass são o identificador que o
# app dá ao sistema (SDL_SetAppMetadata), "mentoria".
desktop_entry() {
    printf '[Desktop Entry]\nType=Application\nName=MentorIA\n'
    printf 'Comment=Estudo para concursos, com o plano dos agentes de IA\n'
    printf 'Exec=mentoria\nTryExec=mentoria\nIcon=mentoria\nTerminal=false\n'
    printf 'Categories=Education;\nStartupWMClass=mentoria\nStartupNotify=true\n'
}

# $OUT/dist/linux-x86_64: bin/{mentoria,mentoria-agente}, lib/mentoria/*.so (com o RUNPATH
# $ORIGIN/../lib/mentoria, então a árvore vai inteira para qualquer prefixo), share/ com o .desktop,
# o ícone, as licenças e o brain, o instalar.sh (scripts/instalar.sh: o que o app precisa do
# sistema e a cópia para o prefixo) e SHA256SUMS. Do release do Clang em $OUT/release. Os símbolos
# ficam fora do pacote, como no Windows (o programa nunca os lê), em
# $OUT/dist/linux-x86_64-simbolos/, na mesma árvore: bin/.debug/ e lib/mentoria/.debug/, onde o gdb
# os acha pelo .gnu_debuglink se a pasta for copiada por cima da instalação.
dist_linux() {
    local src="$OUT/release" dist="$OUT/dist/linux-x86_64" debug="$OUT/dist/linux-x86_64-simbolos"
    log "pacote do Linux em $dist"
    rm -rf "$dist" "$debug"
    local f
    for f in mentoria mentoria-agente; do
        dist_strip objcopy "$src/bin/$f" "$dist/bin/$f" "$debug/bin/.debug/$f.debug"
    done
    for f in libmentoria-dados.so libmentoria-interface.so; do
        dist_strip objcopy "$src/lib/mentoria/$f" "$dist/lib/mentoria/$f" \
            "$debug/lib/mentoria/.debug/$f.debug"
    done
    mkdir -p "$dist/share/applications" "$dist/share/icons/hicolor/256x256/apps" \
        "$dist/share/icons/hicolor/512x512/apps"
    desktop_entry >"$dist/share/applications/mentoria.desktop"
    cp assets/icon/mentoria-256.png "$dist/share/icons/hicolor/256x256/apps/mentoria.png"
    cp assets/icon/mentoria.png "$dist/share/icons/hicolor/512x512/apps/mentoria.png"
    dist_licenses "$dist/share/licenses/mentoria"
    cp LICENSE.md "$dist/LICENSE.md" # à vista de quem extrai; o instalar.sh não a instala daqui
    copy_brain "$dist/share/mentoria/brain"
    install -m 755 scripts/instalar.sh "$dist/instalar.sh"
    (cd "$dist" && find . -type f ! -name SHA256SUMS -printf '%P\n' | LC_ALL=C sort \
        | xargs -d '\n' sha256sum >SHA256SUMS)
}

# $OUT/dist/windows-x86_64: os .exe e as DLLs (as nossas e a SDL3.dll) juntos, despidos, com as
# licenças; os símbolos ficam fora do pacote, em $OUT/dist/windows-x86_64-simbolos/.
dist_windows() {
    local src="$OUT/windows" dist="$OUT/dist/windows-x86_64" debug="$OUT/dist/windows-x86_64-simbolos"
    log "pacote do Windows em $dist"
    rm -rf "$dist" "$debug"
    local f
    for f in mentoria.exe mentoria-agente.exe desinstalar.exe mentoria-dados.dll \
        mentoria-interface.dll; do
        dist_strip x86_64-w64-mingw32-objcopy "$src/$f" "$dist/$f" "$debug/$f.debug"
    done
    cp "$src/SDL3.dll" "$dist/"
    cp "$SDL3_MINGW_DIR/share/licenses/SDL3/LICENSE.txt" "$dist/SDL3-LICENSE.txt"
    dist_licenses "$dist"
    copy_brain "$dist/brain"
    (cd "$dist" && find . -type f ! -name SHA256SUMS -printf '%P\n' | LC_ALL=C sort \
        | xargs -d '\n' sha256sum >SHA256SUMS)
}

# $OUT/dist/github/: o que vai para os releases do GitHub, dos pacotes já montados:
# MentorIA-<versão>-linux-x86_64.tar.gz e MentorIA-<versão>-windows-x86_64.zip, cada um com uma
# pasta só, de mesmo nome (extrair não espalha arquivos), e o SHA256SUMS dos dois. Para a mesma
# árvore, os mesmos bytes: os nomes em ordem, o dono e a data fixos (a do último commit).
# As notas do release da VERSAO: a seção dela no CHANGELOG.md (sem o título) e como instalar.
dist_github_notes() {
    local notes
    notes="$(awk -v v="$VERSAO" '
        /^## / { inside = index($0, "## " v " ") == 1; next }
        inside' CHANGELOG.md | sed -e '/./,$!d')"
    [[ -n "${notes//[[:space:]]/}" ]] ||
        die "o CHANGELOG.md não tem a seção da versão $VERSAO (docs/versoes.md, \"Publicar uma versão\")"
    printf '%s\n\n' "$notes"
    cat <<NOTAS
**Linux** (x86-64-v2, glibc 2.34 ou mais nova): baixe \`MentorIA-$VERSAO-linux-x86_64.tar.gz\`, extraia e rode \`./instalar.sh\` dentro da pasta. Ele confere o que o app precisa do sistema, tenta instalar o que faltar pelo gerenciador de pacotes (pacman, apt, dnf ou zypper) e instala o MentorIA em \`~/.local\`, com o atalho no menu. Para atualizar, o mesmo: o banco e o estudo ficam onde estão.

**Windows** (10 versão 1903 ou mais novo): baixe \`MentorIA-$VERSAO-windows-x86_64-instalador.exe\` e abra. Ele instala o MentorIA só para o seu usuário, sem pedir administrador, com o atalho no menu Iniciar (e, se quiser, na área de trabalho), e o registra em Aplicativos instalados, de onde ele é desinstalado. O instalador ainda não tem a assinatura de código da Microsoft: na primeira vez, o Windows pode avisar que protegeu o computador; clique em "Mais informações" e em "Executar assim mesmo". Para quem prefere sem instalar, o \`MentorIA-$VERSAO-windows-x86_64.zip\`: extraia e abra o \`mentoria.exe\`. O banco e o estudo ficam na pasta de dados do usuário, e as versões novas chegam sozinhas na abertura.

Para conferir os arquivos baixados: \`sha256sum -c SHA256SUMS\`.

O agente de IA é uma CLI à parte: instale e autentique o Claude Code, o Codex ou o Gemini CLI e conecte-o ao app em Configurações › Agente de IA.
NOTAS
}

# A assinatura dos releases (docs/versoes.md, "A assinatura"): as chaves privadas Ed25519 do dono,
# fora do repositório, uma para cada nome das chaves em que o programa confia
# (src/atualizacao/atualizacao_chaves.inc). Quem assina é o openssl; o programa só verifica.
ASSINATURA_DIR="${ASSINATURA_DIR:-${XDG_CONFIG_HOME:-$HOME/.config}/mentoria/assinatura}"
CHAVES_INC="src/atualizacao/atualizacao_chaves.inc"

# Os nomes das chaves em que o programa confia, um por linha (a de teste, que só as builds do teste
# de ponta a ponta aceitam, fica de fora).
signing_key_names() {
    grep -v 'ATU_CHAVE_DE_TESTE' "$CHAVES_INC" | sed -nE 's/^ *\{"([a-z0-9-]+)",.*/\1/p'
}

# Os bytes de stdin em hexadecimal minúsculo, numa linha só (sem depender do xxd).
hex_of() { od -An -tx1 -v | tr -d ' \n'; }

# A chave pública `nome` do programa (os 32 bytes do .inc) em DER, num arquivo.
signing_public_der() {
    local name="$1" out="$2" hex
    hex="$(awk -v n="\"$name\"" 'index($0, n) { on = 1 } on { print } on && /\}\},/ { exit }' \
        "$CHAVES_INC" | grep -oE '0x[0-9a-f]{2}' | sed 's/0x//' | tr -d '\n')"
    [[ ${#hex} -eq 64 ]] || die "a chave $name do $CHAVES_INC não tem 32 bytes"
    printf '%b' "$(printf '302a300506032b6570032100%s' "$hex" | sed 's/../\\x&/g')" >"$out"
}

# O SHA256SUMS.sig da pasta `gh`: uma linha "<nome> <assinatura>" por chave do programa, cada
# assinatura conferida em seguida pela pública dele (uma privada trocada não passa daqui).
dist_github_sign() {
    local gh="$1" names name key sig tmp
    mapfile -t names < <(signing_key_names)
    if [[ "${ASSINAR:-1}" == 0 ]]; then
        log "ASSINAR=0: o release sai sem o SHA256SUMS.sig (não atualiza ninguém sozinho)"
        return 0
    fi
    ((${#names[@]} > 0)) || die "o programa não confia em nenhuma chave: crie a sua com ./build.sh chave (ou ASSINAR=0, para um teste)"
    command -v openssl >/dev/null || die "a assinatura precisa do openssl"
    tmp="$(mktemp -d)"
    : >"$gh/SHA256SUMS.sig"
    for name in "${names[@]}"; do
        key="$ASSINATURA_DIR/$name.der"
        [[ -f "$key" ]] || die "a chave privada $key não está aqui: o release precisa dela (docs/versoes.md, \"A assinatura\")"
        openssl pkeyutl -sign -rawin -keyform DER -inkey "$key" -in "$gh/SHA256SUMS" \
            -out "$tmp/sig" || die "o openssl não assinou com $key"
        signing_public_der "$name" "$tmp/pub.der"
        openssl pkeyutl -verify -rawin -pubin -keyform DER -inkey "$tmp/pub.der" \
            -in "$gh/SHA256SUMS" -sigfile "$tmp/sig" >/dev/null ||
            die "a chave privada $key não é a da chave $name do programa"
        sig="$(hex_of <"$tmp/sig")"
        printf '%s %s\n' "$name" "$sig" >>"$gh/SHA256SUMS.sig"
    done
    rm -rf "$tmp"
    log "assinado: $gh/SHA256SUMS.sig (${names[*]})"
}

# ./build.sh chave [nome]: o par de chaves da assinatura. A privada nasce só do dono (0600, numa
# pasta 0700) e nunca entra no repositório; a pública vai para o $CHAVES_INC, antes da sentinela.
cmd_chave() {
    local name="${1:-mentoria-1}" key hex line
    [[ "$name" =~ ^[a-z0-9-]+$ ]] || die "o nome da chave é de letras minúsculas, algarismos e hífen"
    command -v openssl >/dev/null || die "a chave precisa do openssl"
    signing_key_names | grep -qx "$name" && die "o programa já confia numa chave $name"
    key="$ASSINATURA_DIR/$name.der"
    [[ -e "$key" ]] && die "já existe $key: não sobrescrevo uma chave privada"
    mkdir -p "$ASSINATURA_DIR"
    chmod 700 "$ASSINATURA_DIR"
    (umask 077 && openssl genpkey -algorithm ed25519 -outform DER -out "$key") ||
        die "o openssl não criou a chave"
    hex="$(openssl pkey -inform DER -in "$key" -pubout -outform DER | tail -c 32 | hex_of)"
    [[ ${#hex} -eq 64 ]] || die "a chave pública não saiu com 32 bytes"
    line="    {\"$name\", {$(printf '%s' "$hex" | sed -E 's/(..)/0x\1, /g; s/, $//')}},"
    awk -v entry="$line" '/\/\/ sentinela/ && !done { print entry; done = 1 } { print }' \
        "$CHAVES_INC" >"$CHAVES_INC.novo" && mv "$CHAVES_INC.novo" "$CHAVES_INC"
    ! command -v clang-format >/dev/null || clang-format -i "$CHAVES_INC"
    log "chave $name: a privada em $key (guarde uma cópia fora deste computador; perdida, os apps"
    log "instalados deixam de atualizar sozinhos); a pública em $CHAVES_INC"
}

dist_github() {
    local gh stage stamp os name
    dist_github_notes >/dev/null # sem a seção da versão no CHANGELOG.md, nada é montado
    gh="$(abs_path "$OUT/dist/github")"
    stage="$(abs_path "$OUT/dist/github-montagem")"
    stamp="$(git log -1 --format=%ct 2>/dev/null)" || stamp=0
    rm -rf "$gh" "$stage"
    mkdir -p "$gh"
    for os in linux windows; do
        [[ -d "$OUT/dist/$os-x86_64" ]] || continue
        name="MentorIA-$VERSAO-$os-x86_64"
        mkdir -p "$stage"
        cp -a "$OUT/dist/$os-x86_64" "$stage/$name"
        find "$stage/$name" -exec touch -h -d "@$stamp" {} +
        if [[ "$os" == linux ]]; then
            tar -C "$stage" --sort=name --owner=0 --group=0 --numeric-owner -cf - "$name" \
                | gzip -9 -n >"$gh/$name.tar.gz"
        else
            (cd "$stage" && find "$name" -type f | LC_ALL=C sort \
                | zip -q -X -9 -@ "$gh/$name.zip")
            dist_instalador "$OUT/dist/$os-x86_64" "$gh/$name.zip" "$VERSAO" \
                "$gh/$name-instalador.exe"
        fi
        rm -rf "$stage"
    done
    (cd "$gh" && sha256sum -- MentorIA-* >SHA256SUMS)
    dist_github_sign "$gh"
    dist_github_notes >"$gh/notas.md"
    log "para os releases do GitHub: $gh (as notas em notas.md: docs/versoes.md)"
}

# dist_instalador <pacote do Windows> <zip> <versão> <saída>: o instalador do Windows, o
# desinstalar.exe do pacote com o zip do release no fim e o rodapé que o acha
# (atu_instalador_pacote, atualizacao.h): a versão em 16 bytes completados com zeros, o tamanho do
# zip em 8 bytes little-endian e a marca "MentorIA-pacote!".
dist_instalador() {
    local stub="$1/desinstalar.exe" zip="$2" versao="$3" out="$4" size k
    [[ -f "$stub" ]] || die "o pacote do Windows não tem o desinstalar.exe ($1)"
    [[ ${#versao} -le 16 ]] || die "a versão $versao não cabe no rodapé do instalador"
    size="$(stat -c %s "$zip")"
    {
        cat "$stub" "$zip"
        printf '%s' "$versao"
        head -c $((16 - ${#versao})) /dev/zero
        for k in 0 1 2 3 4 5 6 7; do
            # shellcheck disable=SC2059
            printf "\\x$(printf %02x $(((size >> (8 * k)) & 255)))"
        done
        printf 'MentorIA-pacote!'
    } >"$out"
}

cmd_dist() {
    [[ -z "${ATUALIZACAO_TESTE_VERSAO:-}${ATUALIZACAO_TESTE_CHAVE:-}" ]] ||
        die "ATUALIZACAO_TESTE_VERSAO e ATUALIZACAO_TESTE_CHAVE são só do teste: um release não os leva"
    build_mode release
    dist_linux
    if command -v "$MINGW_CC" >/dev/null; then
        cmd_windows
        dist_windows
    else
        log "$MINGW_CC não encontrado: o pacote do Windows ficou de fora"
    fi
    dist_github
}

# ./build.sh install: o pacote do Linux (dist_linux) em $PREFIX (padrão: ~/.local), pelo instalar.sh
# dele, com o .desktop apontando para o executável instalado. A pasta de dados (o banco) continua onde está e não é
# tocada; o banco é copiado pelo próprio app antes de uma migração (brain/API/banco-de-dados.md).
cmd_install() {
    local prefix="${PREFIX:-$HOME/.local}"
    [[ "$prefix" == /* ]] || die "PREFIX precisa ser um caminho absoluto (veio \"$prefix\")"
    build_mode release
    dist_linux
    install_into "$prefix"
}

# O pacote já montado (dist_linux) em `prefixo`, pelo instalar.sh dele (scripts/instalar.sh: os
# arquivos, o .desktop com o caminho instalado, a lista do que pôs), sem instalar pacotes do
# sistema: o que faltar, ele diz e para.
install_into() {
    local prefix="$1"
    log "instalação em $prefix"
    "$OUT/dist/linux-x86_64/instalar.sh" --prefixo "$prefix" --sem-pacotes
}

# A glibc mínima do pacote do Linux (docs/arquitetura.md, "Compatibilidade"): a do
# __libc_start_main e do dlopen de quem compila, desde a 2.34. Nenhum binário do pacote pode pedir
# uma versão de símbolo mais nova (uma função da glibc que ganhou versão nova, como o sqrtf na 2.43,
# subiria a mínima sem ninguém ver).
GLIBC_MINIMA=2.34
check_glibc() {
    local f newest
    while IFS= read -r -d '' f; do
        newest="$(objdump -T "$f" | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/^GLIBC_//' | sort -uV \
            | tail -n 1)"
        [[ "$(printf '%s\n%s\n' "$newest" "$GLIBC_MINIMA" | sort -V | tail -n 1)" == "$GLIBC_MINIMA" ]] \
            || die "${f#"$1"/} pede a glibc $newest (a mínima do pacote é $GLIBC_MINIMA): $(objdump -T "$f" \
                | grep "GLIBC_$newest[) ]" | awk '{ print $NF }' | tr '\n' ' ')"
    done < <(find "$1/bin" "$1/lib" -type f ! -path '*/.debug/*' ! -name '*.txt' -print0)
}

# O pacote e a instalação, num prefixo temporário do check (nunca em ~/.local): a árvore, os
# símbolos ligados pelo .gnu_debuglink, o .desktop com o caminho instalado (e válido, onde houver o
# desktop-file-validate), os programas instalados rodando pelo RUNPATH fora da pasta do repositório
# (o agente, o --importar e a janela offscreen), e a reinstalação: o que a anterior pôs e a nova
# não traz sai, o resto do prefixo fica.
check_install() {
    local prefix
    prefix="$(abs_path "$OUT/check-instalacao/prefixo com espaço")"
    rm -rf "$OUT/check-instalacao"
    dist_linux
    check_glibc "$OUT/dist/linux-x86_64"
    install_into "$prefix" >/dev/null
    local -a want=(bin/mentoria bin/mentoria-agente lib/mentoria/instalados.txt
                   lib/mentoria/libmentoria-dados.so lib/mentoria/libmentoria-interface.so
                   share/applications/mentoria.desktop share/icons/hicolor/256x256/apps/mentoria.png
                   share/icons/hicolor/512x512/apps/mentoria.png)
    local got
    got="$(cd "$prefix" && find . -type f ! -path './share/licenses/*' ! -path './share/mentoria/*' \
        -printf '%P\n' | LC_ALL=C sort)"
    [[ "$got" == "$(printf '%s\n' "${want[@]}" | LC_ALL=C sort)" ]] \
        || die "a instalação deu outra árvore: $(echo "$got" | tr '\n' ' ')"
    [[ -n "$(ls "$prefix/share/licenses/mentoria")" ]] || die "a instalação não levou as licenças"
    [[ -f "$prefix/share/mentoria/brain/README.md" ]] || die "a instalação não levou o brain"
    got="$(cd "$prefix/share/mentoria/brain/memoria" && find . -type f -printf '%P\n' | LC_ALL=C sort)"
    [[ "$got" == "$(printf '%s\n' "${BRAIN_MEMORIA[@]}" | LC_ALL=C sort)" ]] \
        || die "a memória do brain no pacote não é só a dos modelos: $(echo "$got" | tr '\n' ' ')"
    local f
    for f in bin/mentoria bin/mentoria-agente lib/mentoria/libmentoria-dados.so; do
        readelf -S "$prefix/$f" | grep -c >/dev/null '\.debug_info' && die "$f não foi despido"
        readelf -p .gnu_debuglink "$prefix/$f" | grep -c >/dev/null "${f##*/}.debug" \
            || die "$f sem o .gnu_debuglink"
        # (O readelf reclama do interpretador, que o arquivo só de símbolos não tem.)
        readelf -S "$OUT/dist/linux-x86_64-simbolos/$(dirname "$f")/.debug/${f##*/}.debug" 2>/dev/null \
            | grep -c >/dev/null '\.debug_info' || die "os símbolos de $f estão vazios"
    done
    grep -qx "Exec=\"$prefix/bin/mentoria\"" "$prefix/share/applications/mentoria.desktop" \
        || die "o .desktop instalado não aponta para $prefix/bin/mentoria"
    if command -v desktop-file-validate >/dev/null; then
        desktop-file-validate "$prefix/share/applications/mentoria.desktop"
    fi
    # De fora da pasta do repositório (de /): nada do programa instalado depende dela.
    local db edital estado janela
    db="$(abs_path "$OUT/check-instalacao/teste.db")"
    edital="$(abs_path "$EDITAL")"
    estado="$(abs_path "$OUT/check-instalacao/estado")"
    janela="$(abs_path "$OUT/check-instalacao/janela.log")"
    (cd / && expect_run 0 "mentoria-agente $VERSAO" "$prefix/bin/mentoria-agente" --versao)
    (cd / && expect_run 0 "Importado: " "$prefix/bin/mentoria" --banco "$db" --importar "$edital")
    (cd / && SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$estado" \
        "$prefix/bin/mentoria" --banco "$db" --frames 1 2>"$janela") \
        || { cat "$janela" >&2; die "o app instalado não abriu"; }
    # Uma instalação anterior que trazia um arquivo a mais e foi interrompida no meio (um
    # temporário dela ficou), e um arquivo alheio no prefixo.
    printf 'velho\n' >"$prefix/lib/mentoria/libvelha.so"
    printf 'lib/mentoria/libvelha.so\n' >>"$prefix/lib/mentoria/instalados.txt"
    printf 'pela metade\n' >"$prefix/bin/mentoria.instalando.12345"
    printf 'alheio\n' >"$prefix/bin/outro-programa"
    # A lista estragada (ou de uma versão que errou) cita o banco na pasta de dados e o programa
    # alheio: não são caminhos do MentorIA, e ficam.
    mkdir -p "$prefix/share/concurseiro"
    printf 'banco\n' >"$prefix/share/concurseiro/concurseiro.db"
    printf 'share/concurseiro/concurseiro.db\nbin/outro-programa\n' >>"$prefix/lib/mentoria/instalados.txt"
    install_into "$prefix" >/dev/null 2>"$OUT/check-instalacao/reinstalar.log"
    [[ ! -e "$prefix/lib/mentoria/libvelha.so" ]] || die "a reinstalação deixou o arquivo que saiu do pacote"
    [[ ! -e "$prefix/bin/mentoria.instalando.12345" ]] || die "a reinstalação deixou um temporário"
    [[ -f "$prefix/bin/outro-programa" ]] || die "a reinstalação apagou um arquivo que não era dela"
    [[ -f "$prefix/share/concurseiro/concurseiro.db" ]] || die "a reinstalação apagou o banco que a lista citava"
    grep -q "cita share/concurseiro/concurseiro.db, que não é do MentorIA" \
        "$OUT/check-instalacao/reinstalar.log" || die "a reinstalação não avisou da lista estragada"
    # Um pacote que levasse algo para a pasta de dados (um banco de demonstração) é recusado antes
    # de copiar qualquer coisa.
    local fake="$OUT/check-instalacao/pacote-falso"
    mkdir -p "$fake/bin" "$fake/share/concurseiro"
    cp scripts/instalar.sh "$fake/"
    printf 'novo\n' >"$fake/bin/mentoria"
    printf 'demonstração\n' >"$fake/share/concurseiro/demonstracao.db"
    if "$fake/instalar.sh" --prefixo "$prefix" --sem-pacotes >/dev/null 2>&1; then
        die "a instalação aceitou um pacote com a pasta de dados"
    fi
    [[ ! -e "$prefix/share/concurseiro/demonstracao.db" ]] || die "o pacote recusado gravou o banco"
    cmp -s "$prefix/bin/mentoria" "$OUT/dist/linux-x86_64/bin/mentoria" \
        || die "o pacote recusado trocou o programa"
    rm -rf "$prefix/share/concurseiro"
    rm -f "$prefix/bin/outro-programa"
    got="$(cd "$prefix" && find . -type f ! -path './share/licenses/*' ! -path './share/mentoria/*' \
        -printf '%P\n' | LC_ALL=C sort)"
    [[ "$got" == "$(printf '%s\n' "${want[@]}" | LC_ALL=C sort)" ]] \
        || die "a reinstalação deu outra árvore: $(echo "$got" | tr '\n' ' ')"
    # A desinstalação tira tudo o que a instalação pôs (o prefixo só tinha o MentorIA).
    "$OUT/dist/linux-x86_64/instalar.sh" --prefixo "$prefix" --desinstalar >/dev/null
    got="$(find "$prefix" -mindepth 1 -type f -printf '%P\n')"
    [[ -z "$got" ]] || die "a desinstalação deixou: $(echo "$got" | tr '\n' ' ')"
    echo "pacote, instalação e desinstalação ok"
}

# Testes de módulos que passam pelo sistema operacional rodam também no Windows (mingw-w64 +
# Wine): a base lê, grava e lista arquivos pelas APIs largas (base_win32.c, com acentos nos
# caminhos), o banco usa a camada de arquivos do SQLite para Windows (caminhos, travas, WAL), e o
# app grava nele (sessões de foco, marcações, um banco em arquivo aberto por dois processos), o que
# as capturas não exercitam. Os outros módulos são cálculo puro, e a comparação das capturas já os
# cobre no Windows.
WINE_TESTS=(base db crono app)

# Um teste compilado para Windows e rodado no Wine (um trabalho de wine_test_jobs).
wine_test_one() {
    local m="$1"
    local exe="$OUT/test/windows/test_$m.exe"
    # Os recursos dos .exe (o manifesto: a página de código UTF-8 e os caminhos longos): o teste
    # roda como o programa. Sem ele, num Windows de verdade, o caminho de mais de 260 caracteres dos
    # testes falhava (o Wine não impõe o limite).
    mkdir -p "$OUT/obj/windows"
    local res
    res="$(win_resources "test_$m.exe" "Teste $m do MentorIA")"
    # A winpthread estática: um teste que mede o tempo (clock_gettime, que no mingw vem dela) não
    # pode depender da libwinpthread-1.dll, que o Wine não tem (o teste nem começaria).
    build_target "$MINGW_CC" release "tests/test_$m.c" "$exe" -D__USE_MINGW_ANSI_STDIO=1 \
        -static-libgcc -Wl,-Bstatic -lpthread -Wl,-Bdynamic "$res"
    # O Wine escreve avisos próprios em stderr, junto com os do teste: tudo vai para o log, que
    # aparece inteiro só se o teste falhar.
    WINEDEBUG=-all wine "$exe" 2>"$exe.log" || { cat "$exe.log" >&2; die "teste $m falhou no Wine"; }
    grep "^$m:" "$exe.log" >&2
}

# Enfileira os testes do Windows; false se o Wine não está instalado.
wine_test_jobs() {
    command -v wine >/dev/null || { log "wine não encontrado: testes no Windows pulados"; return 1; }
    command -v "$MINGW_CC" >/dev/null || die "$MINGW_CC não encontrado (Arch: pacman -S mingw-w64-gcc)"
    build_sqlite "$MINGW_CC"
    local PAR_PESO=$PESO_WINE
    for m in "${WINE_TESTS[@]}"; do
        parallel_run "teste $m (Windows, Wine)" wine_test_one "$m"
    done
}

cmd_test_wine() {
    parallel_begin test-wine
    wine_test_jobs || return 0
    parallel_wait || die "há testes falhando no Wine"
}

# Todas as telas com o edital importado, a matéria aberta com itens marcados (o headless a grava
# como <matéria>-<tema>.png), Materiais com os materiais de exemplo (materiais-<tema>.png, a matéria
# em materiais-<matéria>-<tema>.png e o popup Cadastrar em materiais-cadastrar-<tema>.png), Notas
# com as notas de exemplo (a lista em notas-<tema>.png, por cima da vazia, e a leitura em
# notas-<nota>-<tema>.png) e o Cronograma com a semana de teste: hoje (cronograma-<tema>.png),
# quarta (cronograma-passado-<tema>.png) e sexta (cronograma-futuro-<tema>.png), e Questões (a aba,
# o resolver, a correção e o fim da bateria: questoes-*.png, ver QUESTOES_*). Os argumentos valem
# para todas as rodadas (nas seguintes à primeira, a tela é sempre a da rodada).
cmd_shots() {
    PGO="${PGO:-0}" build_mode release
    shots_run "$OUT/release/bin/mentoria-headless" "$OUT/shots" capturas "$@"
}

# shots_run <headless> <pasta> <capturas|treino> [args]: as capturas de todas as telas (cmd_shots);
# no treino do PGO (pgo_treino), pelo headless sobre as bibliotecas, sem o exemplo da Evolução (que
# preenche o interior do app).
shots_run() {
    local exe="$1" out="$2" mode="$3"
    shift 3
    mkdir -p "$out"
    questoes_roteiro
    log "capturas em $out"
    "$exe" --out "$out" --importar "$EDITAL" "$@"
    "$exe" --out "$out" --importar "$EDITAL" "$@" "${MATERIA_ARGS[@]}"
    "$exe" --out "$out" --importar "$EDITAL" "$@" "${MATERIAIS_ARGS[@]}"
    "$exe" --out "$out" --importar "$EDITAL" "$@" "${MATERIAIS_ARGS[@]}" \
        --abrir "$MATERIAIS_MATERIA"
    "$exe" --out "$out" --importar "$EDITAL" "$@" "${CRONO_ARGS[@]}"
    "$exe" --out "$out" "$@" --documento "$VITRINE"
    "$exe" --out "$out" "$@" --vitrine --size 1920x1400 # a vitrine dos componentes (app_vitrine.c)
    "$exe" --out "$out" --importar "$EDITAL" "$@" "${NOTAS_ARGS[@]}"
    "$exe" --out "$out" --importar "$EDITAL" "$@" "${NOTA_ARGS[@]}"
    [[ "$mode" == treino ]] ||
        "$exe" --out "$out" --importar "$EDITAL" "$@" --screen evolucao --evolucao-exemplo
    "$exe" --out "$out" --abertura 72
    local simulados
    for simulados in SIMULADOS_LISTA SIMULADOS_PROVA SIMULADOS_RESULTADO SIMULADOS_CORRECAO; do
        local -n simulados_args="$simulados"
        "$exe" --out "$out" --importar "$EDITAL" "$@" "${simulados_args[@]}"
    done
    questoes_roteiro
    local questoes
    for questoes in QUESTOES_ABA QUESTOES_MATERIA QUESTOES_TOPICO QUESTOES_HISTORICO \
        QUESTOES_RESOLVER QUESTOES_CORRECAO QUESTOES_FIM QUESTOES_REVISAO QUESTOES_MARCACOES \
        QUESTOES_MARCACOES_CORRECAO DISCURSIVAS_FOLHA \
        DISCURSIVAS_AGUARDANDO DISCURSIVAS_CURTA DISCURSIVAS_CORRIGIDA; do
        local -n questoes_args="$questoes"
        "$exe" --out "$out" --importar "$EDITAL" "$@" "${questoes_args[@]}"
    done
    local day key
    local popup="$out/.popup"
    mkdir -p "$popup"
    "$exe" --out "$popup" --importar "$EDITAL" "$@" "${MATERIAIS_ARGS[@]}" "${MATERIAIS_POPUP[@]}" \
        >/dev/null
    for key in claro escuro; do
        if [[ -f "$popup/materiais-${MATERIAIS_MATERIA##*/}-$key.png" ]]; then
            mv "$popup/materiais-${MATERIAIS_MATERIA##*/}-$key.png" \
                "$out/materiais-cadastrar-$key.png"
            echo "$out/materiais-cadastrar-$key.png"
        fi
    done
    rmdir "$popup"
    for day in passado:esquerda futuro:direita sabado:direita,direita; do
        local dir="$out/.${day%%:*}"
        local -a names keys=()
        IFS=, read -ra names <<<"${day#*:}" # sabado: duas vezes à direita (quinta → sábado)
        for key in "${names[@]}"; do keys+=(--tecla "ctrl+$key"); done
        mkdir -p "$dir"
        "$exe" --out "$dir" --importar "$EDITAL" "$@" "${CRONO_ARGS[@]}" "${keys[@]}" >/dev/null
        for key in claro escuro; do
            if [[ -f "$dir/cronograma-$key.png" ]]; then
                mv "$dir/cronograma-$key.png" "$out/cronograma-${day%%:*}-$key.png"
                echo "$out/cronograma-${day%%:*}-$key.png"
            fi
        done
        rmdir "$dir"
    done
    local escrita="$out/.escrita"
    mkdir -p "$escrita"
    "$exe" --out "$escrita" --importar "$EDITAL" "$@" "${CRONO_ESCRITA[@]}" >/dev/null
    for key in claro escuro; do
        if [[ -f "$escrita/cronograma-$key.png" ]]; then
            mv "$escrita/cronograma-$key.png" "$out/cronograma-escrita-$key.png"
            echo "$out/cronograma-escrita-$key.png"
        fi
    done
    rmdir "$escrita"
}

# Enfileira o clang-tidy do app (a plataforma SDL3), da ferramenta dos agentes, do headless (que
# inclui todos os módulos das bibliotecas), da conferência das bibliotecas, de cada teste e do
# medidor do volume.
tidy_jobs() {
    command -v clang-tidy >/dev/null || die "clang-tidy não encontrado"
    fetch_sqlite
    local -a flags=("${COMMON[@]}" -DBUILD_DEBUG=1)
    local PAR_PESO=$PESO_TIDY PAR_ENCHER=1
    # shellcheck disable=SC2046
    parallel_run "clang-tidy (app)" clang-tidy --quiet "$APP_TARGET" -- "${flags[@]}" \
        $(pkg-config --cflags sdl3 libcurl)
    parallel_run "clang-tidy (agente)" clang-tidy --quiet "$AGENTE_TARGET" -- "${flags[@]}"
    parallel_run "clang-tidy (headless)" clang-tidy --quiet "$HEADLESS_TARGET" -- "${flags[@]}"
    parallel_run "clang-tidy (treino do PGO)" clang-tidy --quiet "$TREINO_TARGET" -- "${flags[@]}"
    # Os mais longos primeiro (o do test_app, com o app inteiro, passa de 2 min), para nenhum ficar
    # sozinho no fim.
    local -a files=(tests/test_app.c tests/volume.c)
    for f in tests/test_*.c tests/check_bibliotecas.c tests/passeio.c; do
        [[ " ${files[*]} " == *" $f "* ]] || files+=("$f")
    done
    for f in "${files[@]}"; do
        parallel_run "clang-tidy ($f)" clang-tidy --quiet "$f" -- "${flags[@]}"
    done
}

cmd_tidy() {
    log "clang-tidy ($JOBS de cada vez)"
    parallel_begin tidy
    tidy_jobs
    parallel_wait || die "o clang-tidy apontou problemas"
}

# out/compile_commands.json (o .clangd aponta para ela), para o clangd (o editor): uma entrada por unidade única, com as flags do clang-tidy. Os .c incluídos por elas não
# têm entrada; o índice do clangd os vê dentro da unidade que os inclui.
compdb_entry() { # <unidade> <flags...>: a entrada dela, com as flags pelo stdin (o jq leria "-t" como opção)
    local f="$1"
    shift
    printf '%s\0' clang "$@" -c "$f" | jq -Rs --arg d "$PWD" --arg f "$f" \
        '{directory: $d, file: $f, arguments: (split("\u0000") | .[:-1])}'
}

cmd_compdb() {
    fetch_sqlite
    local -a flags=("${COMMON[@]}" -DBUILD_DEBUG=1) units=("$DADOS_TARGET" "$INTERFACE_TARGET"
        "$AGENTE_TARGET" "$HEADLESS_TARGET" "$TREINO_TARGET" tests/test_*.c
        tests/check_bibliotecas.c tests/volume.c tests/passeio.c)
    local -a app=()
    read -ra app <<<"$(pkg-config --cflags sdl3 libcurl wayland-client)"
    {
        compdb_entry "$APP_TARGET" "${flags[@]}" "${app[@]}"
        local f
        for f in "${units[@]}"; do compdb_entry "$f" "${flags[@]}"; done
    } | { mkdir -p out && jq -s . >out/compile_commands.json; }
    log "out/compile_commands.json: $(jq length out/compile_commands.json) unidades"
}

cmd_format() {
    command -v clang-format >/dev/null || die "clang-format não encontrado"
    mapfile -t files < <(find src tests -name '*.[ch]' -o -name '*.inc' | sort)
    if [[ "${1:-}" == "--check" ]]; then
        log "verificando formatação"
        clang-format --dry-run --Werror "${files[@]}"
    else
        clang-format -i "${files[@]}"
    fi
}

# expect_run <código de saída> <trecho esperado na saída> <comando...>: roda o comando e confere
# os dois; stdout e stderr juntos aparecem só se não conferir.
expect_run() {
    local want="$1" text="$2"
    shift 2
    local got=0 output
    output="$("$@" 2>&1)" || got=$?
    if [[ $got -ne $want || "$output" != *"$text"* ]]; then
        printf '%s\n' "$output" >&2
        die "esperado código $want e \"$text\" (veio $got): $*"
    fi
}

# --importar pelo executável real, em $OUT/check.db (o smoke abre esse banco depois). Nenhum
# caso pode iniciar o vídeo: com um driver que não existe, SDL_Init(VIDEO) seria erro fatal.
check_importar() {
    local exe="$OUT/debug/bin/mentoria" db="$OUT/check.db" dir="$OUT/check-importar"
    log "importação pelo app real (--importar, sem janela) em $db"
    rm -rf "$dir" "$db" "$db-wal" "$db-shm"
    mkdir -p "$dir"
    local -x SDL_VIDEO_DRIVER=nenhum
    "$exe" --banco "$db" --importar "$EDITAL" >"$dir/primeira.txt" || die "a importação falhou"
    grep -q "^Importado: " "$dir/primeira.txt" || die "a importação não mostrou o resumo"
    "$exe" --banco "$db" --importar "$EDITAL" >"$dir/segunda.txt" || die "a reimportação falhou"
    cmp -s "$dir/primeira.txt" "$dir/segunda.txt" || die "reimportar mudou o resumo"
    expect_run 1 "não foi encontrado" "$exe" --banco "$db" --importar "$dir/nao-existe.json"
    printf '{"formato": ' >"$dir/quebrado.json"
    expect_run 1 "JSON inválido" "$exe" --banco "$db" --importar "$dir/quebrado.json"
    expect_run 2 "precisa de um valor" "$exe" --banco "$db" --importar
    # O cronograma: o --importar reconhece o formato pelo arquivo.
    local resumo="Importado: cronograma check de claude"
    "$exe" --banco "$db" --importar "$CRONOGRAMA" >"$dir/cronograma.txt" \
        || die "a importação do cronograma falhou"
    grep -qx "$resumo — 3 dias novos, 0 alterados, 0 iguais, 0 apagados, 0 blocos descartados" \
        "$dir/cronograma.txt" || die "o cronograma deu outro resumo: $(head -n 1 "$dir/cronograma.txt")"
    "$exe" --banco "$db" --importar "$CRONOGRAMA" >"$dir/cronograma-igual.txt" \
        || die "a reimportação do cronograma falhou"
    grep -qx "$resumo — 0 dias novos, 0 alterados, 3 iguais, 0 apagados, 0 blocos descartados" \
        "$dir/cronograma-igual.txt" || die "reimportar o cronograma mudou algo"
    # Com o app aberto (a marca dele no banco), o --importar abre como a ferramenta dos agentes:
    # não confere o arquivo inteiro nem toca na marca. A marca entra pelo sqlite3 com os gatilhos
    # desligados (os do diário pedem funções que só o programa tem).
    if command -v sqlite3 >/dev/null; then
        local aberto="$dir/aberto.db" mark="2026-11-22 10:00:00 0badf00d"
        "$exe" --banco "$aberto" --importar "$EDITAL" >/dev/null || die "a importação falhou"
        sqlite3 "$aberto" ".dbconfig enable_trigger off" \
            "INSERT INTO configuracao VALUES ('app_aberto', '$mark')" >/dev/null
        "$exe" --banco "$aberto" --importar "$CRONOGRAMA" >/dev/null 2>"$dir/aberto.log" \
            || die "a importação com o app aberto falhou: $(cat "$dir/aberto.log")"
        ! grep -q "não foi fechado direito" "$dir/aberto.log" \
            || die "o --importar conferiu a marca do app aberto (abriu com o papel do app)"
        [[ "$(sqlite3 -readonly "$aberto" "SELECT valor FROM configuracao WHERE chave = 'app_aberto'")" \
            == "$mark" ]] || die "o --importar mexeu na marca do app aberto"
    else
        log "sqlite3 não encontrado: o --importar com o app aberto ficou sem conferir"
    fi
    printf '{"formato": "concurseiro-cronograma", "versao": 1, "plano": {"chave": "x", "autor": %s' \
        '"gpt", "escrito_em": "2026-11-01 00:00:00"}, "dias": [{"data": "2999-12-30", "blocos": []}]}' \
        >"$dir/autor.json"
    expect_run 1 'plano.autor: "gpt" não é um autor conhecido' "$exe" --banco "$db" \
        --importar "$dir/autor.json"
    # As notas: o markdown e as imagens vêm dos arquivos ao lado do JSON.
    resumo="Importado: notas notas-exemplo-2026-11-19 de claude"
    "$exe" --banco "$db" --importar "$NOTAS" >"$dir/notas.txt" || die "a importação das notas falhou"
    grep -qx "$resumo — 6 novas, 0 alteradas, 0 iguais, 0 apagadas" "$dir/notas.txt" \
        || die "as notas deram outro resumo: $(head -n 1 "$dir/notas.txt")"
    "$exe" --banco "$db" --importar "$NOTAS" >"$dir/notas-igual.txt" \
        || die "a reimportação das notas falhou"
    grep -qx "$resumo — 0 novas, 0 alteradas, 6 iguais, 0 apagadas" "$dir/notas-igual.txt" \
        || die "reimportar as notas mudou algo"
    # Um arquivo citado que falta: recusado no caminho dele, nada gravado.
    cp -r tests/dados/notas "$dir/"
    sed 's#notas/rl-regra-de-tres-setas.png#notas/nao-existe.png#' "$NOTAS" >"$dir/notas-ruim.json"
    expect_run 1 'notas[2].imagens[0].arquivo: "notas/nao-existe.png": o arquivo não foi encontrado' \
        "$exe" --banco "$db" --importar "$dir/notas-ruim.json"
    # Só arquivo comum, dentro da pasta do JSON: um FIFO (que travaria a leitura) e um link
    # simbólico para fora dela são recusados antes de abrir.
    mkfifo "$dir/notas/fifo.md"
    ln -s "$PWD/build.sh" "$dir/notas/fora.md"
    sed 's#notas/lp-crase.md#notas/fifo.md#' "$NOTAS" >"$dir/notas-fifo.json"
    expect_run 1 'notas[0].arquivo: "notas/fifo.md": não é um arquivo comum' \
        timeout 20 "$exe" --banco "$db" --importar "$dir/notas-fifo.json"
    sed 's#notas/lp-crase.md#notas/fora.md#' "$NOTAS" >"$dir/notas-fora.json"
    expect_run 1 'notas[0].arquivo: "notas/fora.md": o caminho passa por um link simbólico' \
        "$exe" --banco "$db" --importar "$dir/notas-fora.json"
    rm "$dir/notas/fifo.md" # deixado na pasta, ele travaria quem a lê (um grep -r, por exemplo)
    # Questões e observações: o resumo e a reimportação igual.
    resumo="Importado: questões questoes-exemplo-2026-11-20 de claude"
    "$exe" --banco "$db" --importar "$QUESTOES" >"$dir/questoes.txt" \
        || die "a importação das questões falhou"
    grep -qx "$resumo — 6 novas, 0 alteradas, 0 iguais, 0 apagados (1 texto-base, 1 bateria, 1 simulado)" \
        "$dir/questoes.txt" || die "as questões deram outro resumo: $(head -n 1 "$dir/questoes.txt")"
    "$exe" --banco "$db" --importar "$QUESTOES" >"$dir/questoes-igual.txt" \
        || die "a reimportação das questões falhou"
    grep -qx "$resumo — 0 novas, 0 alteradas, 6 iguais, 0 apagados (0 textos-base, 0 baterias, 0 simulados)" \
        "$dir/questoes-igual.txt" || die "reimportar as questões mudou algo"
    sed 's#"gabarito": "C"#"gabarito": "F"#' "$QUESTOES" >"$dir/questoes-ruim.json"
    expect_run 1 'questoes[0].gabarito: "F" não é um valor válido' "$exe" --banco "$db" \
        --importar "$dir/questoes-ruim.json"
    "$exe" --banco "$db" --importar "$OBSERVACOES" >"$dir/observacoes.txt" \
        || die "a importação das observações falhou"
    grep -qx "Importado: observações observacoes-exemplo-2026-11-20 de claude — 2 novas, 0 iguais" \
        "$dir/observacoes.txt" || die "as observações deram outro resumo: $(head -n 1 "$dir/observacoes.txt")"
    printf '{"formato": "concurseiro-desconhecido"}' >"$dir/formato.json"
    expect_run 1 "não é um formato que o programa importa" "$exe" --banco "$db" \
        --importar "$dir/formato.json"
    expect_run 2 "não abre a janela" "$exe" --banco "$db" --importar "$EDITAL" --frames 3
    # Pasta sem permissão de escrita (vazia, então o rm -rf acima a apaga na próxima vez). O
    # root ignora permissões: caso pulado.
    if [[ $(id -u) -ne 0 ]]; then
        mkdir -m 500 "$dir/trancada"
        expect_run 1 "erro ao abrir o banco" "$exe" --banco "$dir/trancada/x.db" \
            --importar "$EDITAL"
    fi
}

# O .exe no Wine importa o edital, o cronograma e as notas no próprio banco e precisa dar os mesmos
# resumos do Linux (o caminho do banco, na segunda linha, difere).
check_importar_wine() {
    command -v wine >/dev/null || { log "wine não encontrado: importação no Windows pulada"; return; }
    local db="$OUT/check-windows.db" dir="$OUT/check-importar"
    log "importação pelo app real no Windows (Wine) em $db"
    rm -f "$db" "$db-wal" "$db-shm"
    local file linux
    for file in "$EDITAL:primeira" "$CRONOGRAMA:cronograma" "$NOTAS:notas"; do
        linux="$dir/${file#*:}.txt"
        WINEDEBUG=-all wine "$OUT/windows/mentoria.exe" --banco "$db" --importar "${file%%:*}" \
            >"$dir/windows.txt" 2>"$dir/windows.log" \
            || { cat "$dir/windows.log" >&2; die "a importação de ${file%%:*} falhou no Wine"; }
        [[ "$(head -n 1 "$dir/windows.txt" | tr -d '\r')" == "$(head -n 1 "$linux")" ]] \
            || die "a importação no Wine deu outro resumo: $(head -n 1 "$dir/windows.txt")"
    done
}

# O exemplo de cronograma de brain/API/conteudo/plano.md é o arquivo que o test_crono importa: os
# dois não podem divergir. Nenhum `return`, `goto` ou `break` sai do corpo de um UI_NODE (um
# DEFER_LOOP, base_core.h): o fim do nó seria pulado e o app cairia no ASSERT de ui_end, como já
# aconteceu no Cronograma.
check_defer_loop() {
    log "nenhuma saída do corpo de um UI_NODE (return, goto, break)"
    local -a files
    mapfile -d '' -t files < <(find src tests \( -name '*.c' -o -name '*.h' -o -name '*.inc' \) \
        -not -path 'tests/fuzz/*' -print0)
    python3 -I scripts/conferir_defer_loop.py "${files[@]}" ||
        die "um UI_NODE sai no meio do corpo (acima): o fim do nó seria pulado"
}

check_exemplos() {
    log "exemplo de brain/API/conteudo/plano.md igual a tests/dados/ia-exemplo.json"
    awk '/^```json$/ { inside = 1; next } /^```$/ && inside { exit } inside' brain/API/conteudo/plano.md \
        | cmp -s - tests/dados/ia-exemplo.json \
        || die "o exemplo de brain/API/conteudo/plano.md e tests/dados/ia-exemplo.json diferem"
}

# Uma variante da comparação Linux × Windows (um trabalho do check): as capturas dos dois headless
# precisam ser idênticas, byte a byte. O Wine escreve avisos próprios em stderr (ex.: MESA-EGL sem
# driver Mesa para a GPU): ficam no log e só aparecem se o headless falhar.
crosscheck_one() {
    local dir="$OUT/crosscheck/$1"
    shift
    mkdir -p "$dir/linux" "$dir/windows"
    "$OUT/release/bin/mentoria-headless" --out "$dir/linux" "$@" >/dev/null
    WINEDEBUG=-all wine "$OUT/windows/mentoria-headless.exe" --out "$dir/windows" "$@" \
        >/dev/null 2>"$dir/wine.log" || { cat "$dir/wine.log" >&2; die "o headless falhou no Wine"; }
    local f count=0 diffs=0
    for f in "$dir"/linux/*.png; do
        count=$((count + 1))
        cmp -s "$f" "$dir/windows/$(basename "$f")" || { echo "difere: $(basename "$f")"; diffs=1; }
    done
    [[ $diffs -eq 0 ]] || die "capturas do Linux e do Windows diferem"
    echo "$count capturas idênticas"
}

# O log em arquivo não fica aberto no app (cada linha é um file_append, base_file.h): um programa
# que ele lança, como o xdg-open de um link (e o que este abre), não herda o arquivo. Com o app
# parado depois do primeiro quadro (sem --frames, até o SIGTERM, que o SDL vira um pedido de
# saída), nenhum descritor dele aponta para o log, ou só o de uma escrita em curso, com O_CLOEXEC.
check_log_descritores() {
    local estado pid fd flags state leaked=""
    estado="$(abs_path "$OUT/estado-descritores")"
    rm -rf "$estado"
    SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$estado" \
        "$OUT/release/bin/mentoria" --banco "$OUT/check.db" 2>"$OUT/descritores.log" &
    pid=$!
    for _ in $(seq 400); do
        grep -qs "primeiro quadro em" "$estado/mentoria/mentoria.log" && break
        sleep 0.05
    done
    for fd in "/proc/$pid/fd/"*; do
        [[ "$(readlink "$fd" 2>/dev/null)" == *mentoria.log* ]] || continue
        flags="$(awk '/^flags:/ { print $2 }' "/proc/$pid/fdinfo/${fd##*/}" 2>/dev/null)" || continue
        [[ -z "$flags" ]] || (( (8#$flags & 8#2000000) != 0 )) || leaked="${fd##*/}"
    done
    # Um app que não sai em 10 s depois do SIGTERM leva o SIGKILL (e o check falha).
    kill -TERM "$pid" 2>/dev/null || true
    for _ in $(seq 200); do
        state="$(awk '{ print $3 }' "/proc/$pid/stat" 2>/dev/null)" || break
        [[ "$state" == [RSDI] ]] || break
        sleep 0.05
    done
    kill -KILL "$pid" 2>/dev/null || true
    wait "$pid" || { cat "$OUT/descritores.log" >&2; die "o app não saiu com o SIGTERM"; }
    grep -qs "primeiro quadro em" "$estado/mentoria/mentoria.log" \
        || die "o app não chegou ao primeiro quadro (descritores do log)"
    [[ -z "$leaked" ]] || die "o log em arquivo está aberto no app sem O_CLOEXEC (descritor $leaked)"
}

# O executável de verdade: a importação (Linux e Wine, que compara com a do Linux) e o smoke, que
# abre o banco dela. O app (janela, renderizador, textura, laço de eventos, banco com o edital
# importado) roda no vídeo "offscreen" do SDL: nada aparece na tela de quem está usando o
# computador, e funciona sem sessão gráfica. O offscreen não tem cursores do sistema nem ícone de
# janela; esses avisos ficam no log, que só aparece se o smoke falhar. Janela visível só com
# ./build.sh run; o banco do dono nunca é aberto aqui.
check_app_real() {
    check_importar
    check_importar_wine
    # O log em arquivo do app (docs/arquitetura.md, "Diagnóstico") vai para uma pasta do check,
    # nunca para a do usuário (a especificação XDG pede um caminho absoluto).
    local estado
    estado="$(abs_path "$OUT/estado")"
    rm -rf "$estado"
    log "smoke: app real (debug e release) no vídeo offscreen do SDL (sem janela visível), 3 quadros"
    local mode screen
    for mode in debug release; do
        for screen in cronograma edital materiais; do
            SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$estado" \
                "$OUT/$mode/bin/mentoria" --banco "$OUT/check.db" --screen "$screen" --frames 3 \
                2>"$OUT/smoke.log" || { cat "$OUT/smoke.log" >&2; die "o smoke do app ($mode) falhou"; }
        done
    done
    grep -q "primeiro quadro em .* (vídeo offscreen, superfície da janela, sem GPU)" \
        "$estado/mentoria/mentoria.log" || die "o log em arquivo não recebeu a abertura do app"
    check_log_descritores
    # A rotação: um log que passou de 1 MiB vira o .1 na abertura e um novo começa. Sem permissão
    # na pasta de estado, o app abre do mesmo jeito e diz por que não há arquivo.
    head -c 1048576 /dev/zero | tr '\0' 'x' >"$estado/mentoria/mentoria.log"
    SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$estado" \
        "$OUT/release/bin/mentoria" --banco "$OUT/check.db" --frames 1 2>/dev/null \
        || die "o app falhou com um log grande"
    [[ "$(stat -c %s "$estado/mentoria/mentoria.log.1")" -eq 1048576 &&
       "$(stat -c %s "$estado/mentoria/mentoria.log")" -lt 4096 ]] \
        || die "o log de 1 MiB não foi trocado pelo .1 na abertura"
    if [[ $(id -u) -ne 0 ]]; then
        mkdir -m 500 "$estado/trancado"
        expect_run 0 "sem o log em arquivo em $estado/trancado/mentoria" env SDL_VIDEO_DRIVER=offscreen \
            XDG_STATE_HOME="$estado/trancado" \
            "$OUT/release/bin/mentoria" --banco "$OUT/check.db" --frames 1
        rmdir "$estado/trancado"
    fi
    # A libcurl só entra na primeira busca, e nenhum driver de vídeo entra (a apresentação sem GPU,
    # platform_present.c): a abertura não carrega nem um nem outro.
    local carregadas
    carregadas="$(SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$estado" LD_DEBUG=files \
        "$OUT/release/bin/mentoria" --banco "$OUT/check.db" --frames 1 2>&1 | grep -o 'file=[^ ]*' | sort -u)"
    if grep -q 'file=libcurl' <<<"$carregadas"; then
        die "a libcurl foi carregada na abertura do app"
    fi
    if grep -E 'file=[^ ]*(libGL|libEGL|libvulkan|libnvidia|libgallium|libLLVM|libdrm)' <<<"$carregadas"; then
        die "a abertura do app carregou um driver de vídeo (acima): a apresentação devia ser sem GPU"
    fi
    check_janela_wine
    echo "importação e smoke ok"
}

# O caminho absoluto de `caminho` (relativo à raiz do repositório, onde o build.sh roda).
abs_path() { if [[ "$1" == /* ]]; then echo "$1"; else echo "$PWD/$1"; fi; }

# O .exe com janela no Wine, no vídeo offscreen (nada aparece na tela) e no banco do
# check_importar_wine, 3 quadros: o log do primeiro quadro tem de dizer "vídeo offscreen" e
# "superfície da janela, sem GPU" sem MENTORIA_RENDERER (o padrão, o GDI no Windows de verdade). O
# Wine não repassa as variáveis SDL_* ao programa do Windows: elas são definidas dentro
# dele, num .bat que o cmd do Wine roda, com os caminhos relativos à pasta do .bat (%~dp0, com
# espaços ou não). O log em arquivo vai para a pasta do check (LOCALAPPDATA trocado só para o
# programa).
check_janela_wine() {
    command -v wine >/dev/null || { log "wine não encontrado: o .exe com janela foi pulado"; return; }
    log "app real no Windows (Wine), vídeo offscreen, 3 quadros"
    local bat="$OUT/check-janela.bat" out="$OUT/check-janela-wine.log"
    rm -rf "$OUT/estado-wine" "$out"
    {
        printf '@echo off\r\n'
        printf 'set SDL_VIDEO_DRIVER=offscreen\r\nset MENTORIA_RENDERER=\r\n'
        printf 'set "LOCALAPPDATA=%%~dp0estado-wine"\r\n'
        printf '"%%~dp0windows\\mentoria.exe" --banco "%%~dp0check-windows.db" --frames 3 2>"%%~dp0check-janela-wine.log"\r\n'
    } >"$bat"
    local windows_bat
    windows_bat="$(WINEDEBUG=-all winepath -w "$(abs_path "$bat")" 2>/dev/null)"
    WINEDEBUG=-all wine cmd /c "$windows_bat" >/dev/null 2>&1 \
        || { cat "$out" >&2 2>/dev/null; die "o .exe com janela falhou no Wine"; }
    tr -d '\r' <"$out" | grep -c >/dev/null "primeiro quadro em .* (vídeo offscreen, superfície da janela, sem GPU)" \
        || { cat "$out" >&2; die "o .exe no Wine não abriu no vídeo offscreen"; }
    tr -d '\r' <"$OUT/estado-wine/MentorIA/mentoria.log" | grep -c >/dev/null "primeiro quadro em" \
        || die "o log em arquivo do .exe (LOCALAPPDATA\\MentorIA) não recebeu a abertura"
}

# ---- A atualização automática de ponta a ponta -------------------------------------------------
# ./build.sh atualizacao (e o check): sem sair do computador (docs/versoes.md, "A atualização
# automática"). Três builds de teste, A, B e C (versões 0.0.97, 0.0.98 e 0.0.99), com uma chave de
# teste que só elas aceitam (ATUALIZACAO_TESTE_CHAVE); a A instalada num prefixo temporário (com
# espaço no nome) e a B e a C publicadas cada uma numa pasta que faz as vezes do GitHub
# (MENTORIA_ATUALIZACAO_FONTE), com o SHA256SUMS assinado pela chave de teste. Confere:
#   - a A acha a B com a rede "lenta" (MENTORIA_ATUALIZACAO_DEVAGAR, só nas builds de teste): abre
#     como sempre e baixa a B com o app aberto; a abertura seguinte, sem rede, instala a B guardada,
#     abre a B e sai; a B fica, com o banco do jeito que estava, e a abertura seguinte limpa a cópia
#     da A (o caminho direto, a A que instala na abertura, é o do Wine);
#   - a B diante da C, que mexe no banco como uma migração e cai antes de abrir
#     (MENTORIA_ATUALIZACAO_FALHAR, só nas builds de teste), desfaz tudo: a B volta, o banco volta à
#     cópia da "migração" (o mexido fica ao lado) e a C fica recusada, sem nova tentativa;
#   - uma assinatura que não é da chave (a mesma lista, assinada por outra) não instala nada;
#   - o mesmo caminho do Windows no Wine (os nomes trocados por .anterior), quando há o Wine, e o
#     instalador do Windows (check_instalador_wine).
ATUALIZACAO_VERSOES=(0.0.97 0.0.98 0.0.99)

# Publica o pacote `arquivo` numa pasta de release (a do GitHub de mentira), assinado por `chave`.
atualizacao_publicar() {
    local pasta="$1" arquivo="$2" versao="$3" chave="$4"
    mkdir -p "$pasta"
    cp "$arquivo" "$pasta/"
    (cd "$pasta" && sha256sum -- MentorIA-* >SHA256SUMS)
    openssl pkeyutl -sign -rawin -keyform DER -inkey "$chave" -in "$pasta/SHA256SUMS" \
        -out "$pasta/sig.bin" || die "o openssl não assinou o release de teste"
    printf 'teste %s\n' "$(hex_of <"$pasta/sig.bin")" >"$pasta/SHA256SUMS.sig"
    rm -f "$pasta/sig.bin"
    printf '{"tag_name": "v%s", "name": "MentorIA %s"}\n' "$versao" "$versao" >"$pasta/latest.json"
}

# O build de teste da versão `n` (A, B, C) em $OUT/atualizacao/build-<n>: o release do Linux
# (sem PGO) e o pacote; com `windows`, o do Windows também.
atualizacao_build() {
    local n="$1" versao="$2" chave="$3" windows="$4"
    local out
    out="$(abs_path "$OUT/atualizacao/build-$n")"
    ATUALIZACAO_TESTE_VERSAO="$versao" ATUALIZACAO_TESTE_CHAVE="$chave" PGO=0 OUT="$out" \
        bash -c 'source ./build.sh; build_mode release; dist_linux' >/dev/null ||
        die "o build de teste $n (Linux) falhou"
    if [[ "$windows" == 1 ]]; then
        ATUALIZACAO_TESTE_VERSAO="$versao" ATUALIZACAO_TESTE_CHAVE="$chave" OUT="$out" \
            bash -c 'source ./build.sh; cmd_windows; dist_windows' >/dev/null ||
            die "o build de teste $n (Windows) falhou"
    fi
}

# Uma abertura de teste do app instalado `exe` no Linux, com o vídeo offscreen e o estado em
# `estado`; o resto vai como argumento.
atualizacao_abrir() {
    local estado="$1" fonte="$2" falhar="$3"
    shift 3
    local -a falha=()
    [[ -z "$falhar" ]] || falha=("MENTORIA_ATUALIZACAO_FALHAR=$falhar")
    env SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$estado" MENTORIA_ATUALIZACAO_FONTE="$fonte" \
        "${falha[@]}" timeout 120 "$@" >/dev/null 2>&1
}

# A sessão mais recente do log `log`.
atualizacao_ultima_sessao() { awk '/---- MentorIA .* abriu/ { buf = "" } { buf = buf $0 "\n" } END { printf "%s", buf }' "$1" | tr -d '\r'; }

check_atualizacao_linux() {
    local dir="$1" chave="$2"
    local a="${ATUALIZACAO_VERSOES[0]}" b="${ATUALIZACAO_VERSOES[1]}" c="${ATUALIZACAO_VERSOES[2]}"
    local prefixo="$dir/prefixo com espaço" estado="$dir/estado" db="$dir/teste.db"
    local log="$estado/mentoria/mentoria.log" agente versao
    log "atualização automática (Linux): $a → $b, e $c desfeita"
    PREFIX="$prefixo" "$OUT/atualizacao/build-A/dist/linux-x86_64/instalar.sh" \
        --prefixo "$prefixo" --sem-pacotes >/dev/null || die "a A não instalou"
    agente="$prefixo/bin/mentoria-agente"
    for n in B C; do
        local v="$b"
        [[ "$n" == C ]] && v="$c"
        local nome="MentorIA-$v-linux-x86_64"
        rm -rf "$dir/monta" && mkdir -p "$dir/monta"
        cp -a "$OUT/atualizacao/build-$n/dist/linux-x86_64" "$dir/monta/$nome"
        tar -C "$dir/monta" --sort=name --owner=0 --group=0 --numeric-owner -cf - "$nome" |
            gzip -9 -n >"$dir/$nome.tar.gz"
        atualizacao_publicar "$dir/release-$n" "$dir/$nome.tar.gz" "$v" "$dir/teste.der"
    done
    "$prefixo/bin/mentoria" --banco "$db" --importar "$EDITAL" >/dev/null || die "o edital não entrou"
    # A assinatura de outra chave: nada se instala, e a A continua.
    cp -a "$dir/release-B" "$dir/release-falsa"
    openssl genpkey -algorithm ed25519 -outform DER -out "$dir/outra.der" 2>/dev/null
    atualizacao_publicar "$dir/release-falsa" "$dir/MentorIA-$b-linux-x86_64.tar.gz" "$b" "$dir/outra.der"
    atualizacao_abrir "$estado" "$dir/release-falsa" "" "$prefixo/bin/mentoria" --banco "$db" --frames 5 ||
        die "a A não abriu diante do release falso"
    versao="$("$agente" --versao)"
    [[ "$versao" == "mentoria-agente $a "* ]] || die "o release de assinatura falsa foi instalado: $versao"
    atualizacao_ultima_sessao "$log" | grep -q "a assinatura do release não confere" ||
        die "o log não diz que a assinatura não conferiu"
    rm -f "$estado/mentoria/atualizacao/estado.txt" # a falha contada não segura a B, a mesma versão
    # A → B pela rede lenta: a A abre como sempre e baixa a B com o app aberto; a abertura seguinte
    # instala a B guardada, sem rede (a fonte não existe).
    env SDL_VIDEO_DRIVER=offscreen XDG_STATE_HOME="$estado" MENTORIA_ATUALIZACAO_FONTE="$dir/release-B" \
        MENTORIA_ATUALIZACAO_DEVAGAR=1 timeout 120 "$prefixo/bin/mentoria" --banco "$db" --frames 20 \
        >/dev/null 2>&1 || die "a A não abriu com a rede lenta"
    versao="$("$agente" --versao)"
    [[ "$versao" == "mentoria-agente $a "* ]] || die "a A instalou a B na abertura com a rede lenta: $versao"
    [[ -f "$estado/mentoria/atualizacao/baixada/versao.txt" ]] ||
        die "a B baixada com o app aberto não ficou guardada"
    atualizacao_ultima_sessao "$log" | grep -q "instala na próxima abertura" ||
        die "o log não diz que a B instala na próxima abertura"
    atualizacao_abrir "$estado" "$dir/sem-rede" "" "$prefixo/bin/mentoria" --banco "$db" --frames 20 ||
        die "a A (com a B baixada) não saiu limpa"
    sleep 2 # a B termina os quadros dela
    grep -q "a $b, baixada antes, instala agora" "$log" || die "a B baixada antes não foi instalada"
    versao="$("$agente" --versao)"
    [[ "$versao" == "mentoria-agente $b "* ]] || die "a A não virou a B: $versao"
    atualizacao_ultima_sessao "$log" | grep -q "esta versão ($b) abriu e ficou" ||
        die "a B não confirmou que abriu"
    "$agente" resumo --banco "$db" | grep -q '"ok":true' || die "o banco não ficou do jeito que estava"
    [[ -d "$estado/mentoria/atualizacao/anterior" ]] || die "a cópia da A não foi guardada"
    atualizacao_abrir "$estado" "$dir/release-B" "" "$prefixo/bin/mentoria" --banco "$db" --frames 5 ||
        die "a B não abriu de novo"
    [[ ! -e "$estado/mentoria/atualizacao/anterior" && ! -e "$estado/mentoria/atualizacao/transacao.txt" ]] ||
        die "a abertura seguinte não limpou a cópia da A"
    # B → C, que cai: tudo volta.
    atualizacao_abrir "$estado" "$dir/release-C" migrar "$prefixo/bin/mentoria" --banco "$db" --frames 10 ||
        die "a B não seguiu depois de desfazer a C"
    versao="$("$agente" --versao)"
    [[ "$versao" == "mentoria-agente $b "* ]] || die "a C que caiu ficou instalada: $versao"
    [[ "$(sqlite3 -readonly "$db" "SELECT count(*) FROM configuracao WHERE chave = 'teste_migrado'")" == 0 ]] ||
        die "o banco não voltou à cópia de antes da migração"
    [[ -f "$db.atualizacao-desfeita" ]] || die "o banco migrado não ficou guardado ao lado"
    grep -qx "recusada $c" "$estado/mentoria/atualizacao/estado.txt" || die "a C não ficou recusada"
    atualizacao_ultima_sessao "$log" | grep -q "primeiro quadro" || die "a B não abriu depois de desfazer"
    atualizacao_abrir "$estado" "$dir/release-C" "" "$prefixo/bin/mentoria" --banco "$db" --frames 5 ||
        die "a B não abriu com a C recusada"
    atualizacao_ultima_sessao "$log" | grep -q "a $c fica só no aviso" || die "a C recusada foi tentada de novo"
}

check_atualizacao_wine() {
    local dir="$1"
    local a="${ATUALIZACAO_VERSOES[0]}" b="${ATUALIZACAO_VERSOES[1]}" c="${ATUALIZACAO_VERSOES[2]}"
    log "atualização automática (Windows, no Wine): $a → $b, e $c desfeita"
    local w="$dir/wine"
    mkdir -p "$w"
    cp -a "$OUT/atualizacao/build-A/dist/windows-x86_64" "$w/app"
    for n in B C; do
        local v="$b"
        [[ "$n" == C ]] && v="$c"
        local nome="MentorIA-$v-windows-x86_64"
        rm -rf "$w/monta" && mkdir -p "$w/monta"
        cp -a "$OUT/atualizacao/build-$n/dist/windows-x86_64" "$w/monta/$nome"
        (cd "$w/monta" && find "$nome" -type f | LC_ALL=C sort | zip -q -X -9 -@ "../$nome.zip")
        atualizacao_publicar "$w/release-$n" "$w/$nome.zip" "$v" "$dir/teste.der"
    done
    local raiz
    raiz="$(WINEDEBUG=-all winepath -w "$w" 2>/dev/null)"
    # Cada abertura por um .bat (o Wine não repassa as variáveis SDL_* de fora: check_janela_wine),
    # que cita só a pasta dele (%~dp0): o cmd lê o .bat na página de código antiga, e um caminho com
    # acento escrito nele não chegaria inteiro.
    atualizacao_wine() {
        local fonte="$1" falhar="$2" quadros="$3"
        {
            printf '@echo off\r\nset SDL_VIDEO_DRIVER=offscreen\r\n'
            printf 'set "LOCALAPPDATA=%%~dp0estado"\r\n'
            printf 'set "MENTORIA_ATUALIZACAO_FONTE=%%~dp0%s"\r\n' "$fonte"
            [[ -z "$falhar" ]] || printf 'set MENTORIA_ATUALIZACAO_FALHAR=%s\r\n' "$falhar"
            printf '"%%~dp0app\\mentoria.exe" --banco "%%~dp0teste.db" --frames %s\r\n' "$quadros"
        } >"$w/abrir.bat"
        WINEDEBUG=-all timeout 180 wine cmd /c "$raiz\\abrir.bat" >/dev/null 2>&1
        sleep 3 # a versão nova termina os quadros dela
    }
    local versao log="$w/estado/MentorIA/mentoria.log"
    atualizacao_wine release-B "" 20 || die "a A (Windows) não saiu limpa"
    versao="$(WINEDEBUG=-all wine "$raiz\\app\\mentoria-agente.exe" --versao 2>/dev/null | tr -d '\r')"
    [[ "$versao" == "mentoria-agente $b "* ]] || die "a A (Windows) não virou a B: $versao"
    atualizacao_wine release-B "" 5 || die "a B (Windows) não abriu de novo"
    ! ls "$w/app" | grep -q '\.anterior$' || die "a abertura seguinte (Windows) não limpou os .anterior"
    atualizacao_wine release-C cair 10 || die "a B (Windows) não seguiu depois de desfazer a C"
    versao="$(WINEDEBUG=-all wine "$raiz\\app\\mentoria-agente.exe" --versao 2>/dev/null | tr -d '\r')"
    [[ "$versao" == "mentoria-agente $b "* ]] || die "a C (Windows) que caiu ficou instalada: $versao"
    ! ls "$w/app" | grep -q '\.anterior$' || die "o desfazer (Windows) deixou .anterior"
    tr -d '\r' <"$w/estado/MentorIA/atualizacao/estado.txt" | grep -qx "recusada $c" ||
        die "a C (Windows) não ficou recusada"
    atualizacao_ultima_sessao "$log" | grep -q "primeiro quadro" || die "a B (Windows) não abriu depois de desfazer"
}

# O instalador do Windows de ponta a ponta (docs/versoes.md, "O instalador do Windows"), no Wine,
# num prefixo e numa pasta pessoal temporários (os atalhos e o registro não chegam ao Wine nem à
# área de trabalho de quem roda; sem o winemenubuilder, nada vai para o menu do sistema): a A
# instalada sem janela (a pasta, os atalhos, Aplicativos instalados); a atualização automática para
# a B pelo app instalado, com a versão registrada acompanhando; o instalador da A por cima da B (a
# troca, sem sobras); o desinstalador de uma cópia do zip, recusado; e a desinstalação: só o que é
# do pacote sai, e o arquivo de quem usa e o estudo ficam.
check_instalador_wine() {
    local dir="$1"
    local a="${ATUALIZACAO_VERSOES[0]}" b="${ATUALIZACAO_VERSOES[1]}"
    log "instalador do Windows (no Wine): a $a instalada, a $b pela atualização, a $a por cima e a desinstalação"
    local w="$dir/instalador" nome="MentorIA-$a-windows-x86_64"
    rm -rf "$w"
    mkdir -p "$w/casa" "$w/monta"
    cp -a "$OUT/atualizacao/build-A/dist/windows-x86_64" "$w/monta/$nome"
    (cd "$w/monta" && find "$nome" -type f | LC_ALL=C sort | zip -q -X -9 -@ "../$nome.zip")
    dist_instalador "$w/monta/$nome" "$w/$nome.zip" "$a" "$w/instalador.exe"
    cp -a "$dir/wine/release-B" "$w/release-B"
    local -x WINEPREFIX="$w/prefixo" HOME="$w/casa" WINEDEBUG=-all
    local -x WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
    timeout 300 wineboot -i >/dev/null 2>&1 || die "o prefixo do Wine do instalador não foi criado"
    local usuario="$WINEPREFIX/drive_c/users/$USER"
    local pasta="$usuario/AppData/Local/Programs/MentorIA"
    local menu="$usuario/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/MentorIA.lnk"
    local mesa="$usuario/Desktop/MentorIA.lnk"
    local chave='HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\MentorIA'
    instalador_registrada() {
        wine reg query "$chave" /v DisplayVersion 2>/dev/null | tr -d '\r' |
            awk '$1 == "DisplayVersion" { print $3 }'
    }
    instalador_agente() { wine "$pasta/mentoria-agente.exe" --versao 2>/dev/null | tr -d '\r'; }
    timeout 120 wine "$w/instalador.exe" --silencioso >/dev/null 2>&1 || die "o instalador da $a falhou"
    [[ -f "$pasta/mentoria.exe" && -f "$pasta/desinstalar.exe" ]] ||
        die "o instalador não pôs os arquivos em $pasta"
    [[ -f "$menu" && -f "$mesa" ]] || die "o instalador não criou os atalhos"
    [[ "$(instalador_registrada)" == "$a" ]] ||
        die "Aplicativos instalados não tem a $a: $(instalador_registrada)"
    # A atualização automática pelo app instalado (o .bat cita só a pasta dele e a do Windows:
    # check_atualizacao_wine).
    {
        printf '@echo off\r\nset SDL_VIDEO_DRIVER=offscreen\r\n'
        printf 'set "MENTORIA_ATUALIZACAO_FONTE=%%~dp0release-B"\r\n'
        printf '"%%LOCALAPPDATA%%\\Programs\\MentorIA\\mentoria.exe" --banco "%%~dp0teste.db" --frames 20\r\n'
    } >"$w/abrir.bat"
    timeout 180 wine cmd /c "$(winepath -w "$w/abrir.bat" 2>/dev/null)" >/dev/null 2>&1
    sleep 3 # a versão nova termina os quadros dela
    [[ "$(instalador_agente)" == "mentoria-agente $b "* ]] ||
        die "o app instalado não virou a $b: $(instalador_agente)"
    [[ "$(instalador_registrada)" == "$b" ]] ||
        die "Aplicativos instalados não acompanhou a $b: $(instalador_registrada)"
    # O instalador da A por cima da B.
    timeout 120 wine "$w/instalador.exe" --silencioso >/dev/null 2>&1 ||
        die "o instalador da $a por cima da $b falhou"
    [[ "$(instalador_agente)" == "mentoria-agente $a "* && "$(instalador_registrada)" == "$a" ]] ||
        die "a $a não voltou por cima da $b"
    ! find "$pasta" -name '*.anterior*' | grep -q . || die "a instalação por cima deixou .anterior"
    # O desinstalador de uma cópia do zip, fora da pasta registrada: recusa, e nada sai.
    local antes
    antes="$(find "$w/monta/$nome" | wc -l)"
    ! timeout 60 wine "$w/monta/$nome/desinstalar.exe" --silencioso >/dev/null 2>&1 ||
        die "o desinstalador de uma cópia do zip não recusou"
    [[ "$(find "$w/monta/$nome" | wc -l)" == "$antes" ]] || die "o desinstalador recusado apagou algo"
    # A desinstalação (a cópia temporária apaga o desinstalar.exe logo depois).
    printf 'meu\n' >"$pasta/meu.txt"
    timeout 60 wine "$pasta/desinstalar.exe" --silencioso >/dev/null 2>&1 || die "a desinstalação falhou"
    local k
    for k in $(seq 1 40); do
        [[ -e "$pasta/desinstalar.exe" ]] || break
        sleep 0.25
    done
    [[ ! -e "$pasta/desinstalar.exe" && ! -e "$pasta/mentoria.exe" && ! -e "$pasta/brain" &&
        ! -e "$pasta/SHA256SUMS" ]] || die "a desinstalação deixou arquivos do pacote"
    [[ -f "$pasta/meu.txt" ]] || die "a desinstalação apagou um arquivo que não era do pacote"
    [[ ! -e "$menu" && ! -e "$mesa" ]] || die "a desinstalação deixou os atalhos"
    [[ -z "$(instalador_registrada)" ]] || die "a desinstalação deixou a entrada em Aplicativos instalados"
    [[ -f "$w/teste.db" ]] || die "a desinstalação tocou no estudo"
    wineserver -k 2>/dev/null || true
}

cmd_atualizacao() {
    command -v openssl >/dev/null || { log "openssl não encontrado: a atualização de ponta a ponta foi pulada"; return; }
    local dir chave windows=0
    dir="$(abs_path "$OUT/atualizacao/teste")"
    rm -rf "$dir"
    mkdir -p "$dir"
    openssl genpkey -algorithm ed25519 -outform DER -out "$dir/teste.der" 2>/dev/null ||
        die "o openssl não criou a chave de teste"
    chave="$(openssl pkey -inform DER -in "$dir/teste.der" -pubout -outform DER | tail -c 32 |
        hex_of | sed -E 's/(..)/0x\1,/g; s/,$//')"
    command -v wine >/dev/null && command -v "$MINGW_CC" >/dev/null && windows=1
    log "atualização automática: os builds de teste A, B e C"
    local pids=() i n
    for i in 0 1 2; do
        n="$(printf '%s' ABC | cut -c$((i + 1)))"
        atualizacao_build "$n" "${ATUALIZACAO_VERSOES[$i]}" "$chave" "$windows" &
        pids+=($!)
    done
    for i in "${pids[@]}"; do
        wait "$i" || die "um build de teste da atualização falhou"
    done
    check_atualizacao_linux "$dir" "$chave"
    if ((windows)); then
        check_atualizacao_wine "$dir"
        check_instalador_wine "$dir"
    else
        log "wine ou mingw não encontrado: a atualização no Windows foi pulada"
    fi
    log "atualização automática: tudo conferiu"
}

# A rede sob demanda (docs/arquitetura.md, "Rede"), sem sair do computador: num espaço de nomes de
# rede sem conexão (unshare), o app com materiais do YouTube sem cache busca os dados na abertura;
# a primeira busca carrega a libcurl (e volta "sem conexão"). Com a libcurl escondida (um arquivo
# vazio montado por cima dela, só dentro do espaço de nomes), o app segue sem rede e diz o motivo.
# Pulado onde o unshare sem root não existe.
check_rede() {
    if ! unshare -rmn true 2>/dev/null; then
        log "unshare sem root indisponível: a rede sob demanda foi pulada"
        return
    fi
    log "rede sob demanda: a libcurl na primeira busca, e o app sem ela"
    local dir="$OUT/check-rede" curl
    rm -rf "$dir"
    mkdir -p "$dir"
    curl="$(readlink -f "$(ldconfig -p | awk '/libcurl\.so\.4 / { print $NF; exit }')")"
    [[ -f "$curl" ]] || die "a libcurl.so.4 do sistema não foi achada (ldconfig -p)"
    local exe="$OUT/release/bin/mentoria" db
    local -x SDL_VIDEO_DRIVER=offscreen
    local -x XDG_STATE_HOME
    XDG_STATE_HOME="$(abs_path "$dir/estado")"
    for db in com sem; do
        "$exe" --banco "$dir/$db.db" --importar "$EDITAL" >/dev/null
        "$exe" --banco "$dir/$db.db" --importar tests/dados/materiais-exemplo.json >/dev/null
    done
    LD_DEBUG=files unshare -rn "$exe" --banco "$dir/com.db" --frames 20 >"$dir/com.log" 2>&1 \
        || { cat "$dir/com.log" >&2; die "o app sem conexão falhou"; }
    grep -q 'file=libcurl\.so\.4' "$dir/com.log" || die "a primeira busca não carregou a libcurl"
    unshare -rmn sh -c 'mount --bind /dev/null "$1" && shift && exec "$@"' sh "$curl" "$exe" \
        --banco "$dir/sem.db" --frames 20 >"$dir/sem.log" 2>&1 \
        || { cat "$dir/sem.log" >&2; die "o app sem a libcurl falhou"; }
    grep -q "rede indisponível: a libcurl não foi encontrada" "$dir/sem.log" \
        || { cat "$dir/sem.log" >&2; die "o app sem a libcurl não disse o motivo"; }
}

# Os nomes que uma biblioteca exporta, um por linha, em ordem: no Linux, os símbolos dinâmicos
# definidos (sem os do próprio formato, que começam com "_"); no Windows, o .def da DLL.
exports_linux() {
    nm -D --defined-only "$1" | awk 'NF == 3 && $3 !~ /^_/ { print $3 }' | LC_ALL=C sort
}
exports_windows() { sed '1,2d' "$1" | LC_ALL=C sort; }

# As bibliotecas de verdade (docs/arquitetura.md, "Bibliotecas e executáveis"), no release do Clang
# ($OUT/release) e no Windows ($OUT/windows):
# - a base e o SQLite existem só na libmentoria-dados (nenhum executável nem a interface definem a
#   base: o estado dela, o log, o gancho fatal e as arenas de rascunho, é um só por processo), e o
#   SQLite não é exportado;
# - cada biblioteca exporta no Linux (o pragma de visibilidade) o mesmo que o .def do Windows lista;
# - os executáveis acham as bibliotecas pelo RUNPATH ($ORIGIN/../lib/mentoria);
# - tests/check_bibliotecas.c, ligado a elas como um executável da distribuição: as versões de ABI e
#   as arenas de rascunho de cada thread (no Wine, a TLS nativa da DLL);
# - uma biblioteca de outro build com as mesmas funções (a versão de ABI trocada por LD_PRELOAD) é
#   recusada com a mensagem; uma que falta, ou uma sem uma função que o programa usa, pelo
#   carregador do sistema, que diz o que falta (127).
check_bibliotecas() {
    local dir="$OUT/release" lib="$OUT/release/lib/mentoria" work="$OUT/check-bibliotecas"
    log "bibliotecas: base única, exportação, RUNPATH, ABI e rascunho por thread"
    rm -rf "$work"
    mkdir -p "$work/teste"
    local f name
    for f in "$dir/bin/mentoria" "$dir/bin/mentoria-agente" "$lib/libmentoria-interface.so"; do
        if nm --defined-only "$f" | grep -cE >/dev/null ' [tTdDbB] (arena_create|scratch_begin|log_message|base_fatal|sqlite3_open_v2)$'; then
            die "${f##*/} define a base ou o SQLite, que são só da libmentoria-dados"
        fi
    done
    if nm -D --defined-only "$lib/libmentoria-dados.so" | grep -c >/dev/null ' sqlite3_'; then
        die "a libmentoria-dados exporta o SQLite"
    fi
    for name in dados interface; do
        if ! cmp -s <(exports_linux "$lib/libmentoria-$name.so") \
            <(exports_windows "$OUT/obj/windows/mentoria-$name.def"); then
            diff <(exports_linux "$lib/libmentoria-$name.so") \
                <(exports_windows "$OUT/obj/windows/mentoria-$name.def") >&2 || true
            die "a libmentoria-$name exporta no Linux outra lista que a do Windows (< Linux, > Windows)"
        fi
    done
    for f in "$dir/bin/mentoria" "$dir/bin/mentoria-agente"; do
        readelf -d "$f" | grep -c >/dev/null 'RUNPATH.*\[\$ORIGIN/\.\./lib/mentoria\]' \
            || die "${f##*/} sem o RUNPATH \$ORIGIN/../lib/mentoria"
    done
    # O endurecimento de fato nos binários (HARDEN*): RELRO total com BIND_NOW, a pilha não
    # executável, o CET e as cópias conferidas pela libc (*_chk); no Windows, o ASLR e o DEP, a
    # libssp dentro (sem a libssp-0.dll) e a winhttp.dll fora das importações do app.
    for f in "$dir/bin/mentoria" "$dir/bin/mentoria-agente" "$lib/libmentoria-dados.so" \
        "$lib/libmentoria-interface.so"; do
        readelf -lW "$f" | grep -c >/dev/null GNU_RELRO || die "${f##*/} sem RELRO"
        readelf -d "$f" | grep -c >/dev/null 'BIND_NOW' || die "${f##*/} sem BIND_NOW (RELRO parcial)"
        if readelf -lW "$f" | awk '$1 == "GNU_STACK" && $7 ~ /E/ { bad = 1 } END { exit !bad }'; then
            die "${f##*/} com a pilha executável"
        fi
        readelf -n "$f" | grep -c >/dev/null 'IBT, SHSTK' || die "${f##*/} sem o CET (IBT e SHSTK)"
    done
    nm -D "$lib/libmentoria-dados.so" | grep -c >/dev/null '_chk@' || die "a libmentoria-dados sem o _FORTIFY_SOURCE"
    for f in mentoria.exe mentoria-agente.exe mentoria-dados.dll mentoria-interface.dll; do
        local pe
        pe="$(x86_64-w64-mingw32-objdump -p "$OUT/windows/$f")"
        [[ "$pe" == *DYNAMIC_BASE* && "$pe" == *NX_COMPAT* && "$pe" == *HIGH_ENTROPY_VA* ]] \
            || die "$f sem o ASLR ou o DEP"
        [[ "$pe" != *"DLL Name: libssp"* && "$pe" != *"DLL Name: WINHTTP"* ]] \
            || die "$f importa a libssp-0.dll ou a winhttp.dll"
    done
    # Na pasta teste/ ao lado de lib/: o mesmo RUNPATH dos executáveis acha as bibliotecas.
    mkdir -p "$dir/teste"
    clang "${COMMON[@]}" "${RELEASE[@]}" tests/check_bibliotecas.c -o "$dir/teste/check-bibliotecas" \
        "$RUNPATH_BIN" -L"$lib" -lmentoria-interface -lmentoria-dados -lpthread "${LIBS[@]}"
    "$dir/teste/check-bibliotecas"
    printf 'const char *mentoria_dados_abi(void);\nconst char *mentoria_dados_abi(void) { return "%s"; }\n' \
        0000000000000000 >"$work/abi-outra.c"
    clang -shared -fPIC -o "$work/libabi-outra.so" "$work/abi-outra.c"
    # Pelo nome, achado no LD_LIBRARY_PATH: o LD_PRELOAD divide os caminhos nos espaços.
    expect_run 1 "libmentoria-dados.so carregada é de outro build (ABI 0000000000000000" \
        env LD_LIBRARY_PATH="$work" LD_PRELOAD=libabi-outra.so "$dir/bin/mentoria-agente" --versao
    cp "$dir/bin/mentoria-agente" "$work/teste/"
    expect_run 127 "libmentoria-dados.so" "$work/teste/mentoria-agente" --versao
    # Uma de outro build sem uma função que o programa usa (só a da ABI) também é do carregador,
    # antes do main (o release resolve tudo na partida): o nome da função, e não a mensagem da ABI.
    mkdir -p "$work/lib/mentoria"
    clang -shared -fPIC -Wl,-soname,libmentoria-dados.so -o "$work/lib/mentoria/libmentoria-dados.so" \
        "$work/abi-outra.c"
    expect_run 127 "undefined symbol: " "$work/teste/mentoria-agente" --versao
    command -v wine >/dev/null || { log "wine não encontrado: bibliotecas no Windows puladas"; return; }
    "$MINGW_CC" "${COMMON[@]}" "${RELEASE[@]}" -D__USE_MINGW_ANSI_STDIO=1 tests/check_bibliotecas.c \
        -o "$OUT/windows/check-bibliotecas.exe" -L"$OUT/obj/windows" -lmentoria-interface \
        -lmentoria-dados -static-libgcc -Wl,-Bstatic -lpthread -Wl,-Bdynamic "${LIBS[@]}"
    WINEDEBUG=-all wine "$OUT/windows/check-bibliotecas.exe" 2>"$work/wine.log" \
        || { cat "$work/wine.log" >&2; die "a conferência das bibliotecas falhou no Wine"; }
    # A DLL plantada: uma winhttp.dll falsa (outra DLL nossa, sem as funções do WinHTTP) ao lado
    # do programa não entra; a primeira busca carrega a do System32 (tests/check_rede_windows.c).
    local plant="$work/dll-plantada"
    mkdir -p "$plant"
    "$MINGW_CC" "${COMMON[@]}" "${RELEASE[@]}" -D__USE_MINGW_ANSI_STDIO=1 tests/check_rede_windows.c \
        src/platform/sdl3/platform_net_winhttp.c src/platform/platform_win32.c \
        -o "$plant/check-rede.exe" -L"$OUT/obj/windows" -lmentoria-dados -static-libgcc "${LIBS[@]}"
    cp "$OUT/windows/mentoria-dados.dll" "$plant/"
    cp "$OUT/windows/mentoria-interface.dll" "$plant/winhttp.dll"
    WINEDEBUG=-all wine "$plant/check-rede.exe" 2>"$plant/wine.log" \
        || { cat "$plant/wine.log" >&2; die "a rede do Windows carregou a DLL plantada ou falhou"; }
}

# O roteiro da ferramenta dos agentes com o executável real (brain/API/): $1 o rótulo, $2 o banco
# (sempre um arquivo novo em $OUT, nunca o do dono), $3 "completo" (inclui o banco ocupado, que
# espera 10 s e precisa do sqlite3 do Linux para segurar a trava) e o resto, o comando que roda a
# ferramenta (o executável, ou o wine com o .exe). Tudo é conferido pelo texto do JSON e pelo código
# de saída: banco novo, validar sem gravar, importar, as três falhas de um arquivo, paginação,
# edital desconhecido, sql que escreve, escrita e leitura do diário, o servidor MCP e a manutenção.
agente_roteiro() {
    local label="$1" db="$2" full="$3"
    shift 3
    local -a ag=("$@")
    local dir="${db%.db}-arquivos" out cursor
    # A `copia` grava em <pasta do banco>/backup/<nome>-manual-<instante>.db, fora da rotação das
    # automáticas: a da rodada anterior sai aqui, ou elas se acumulam em $OUT/backup.
    rm -rf "$dir" "$db" "$db-wal" "$db-shm"
    rm -f "$(dirname "$db")/backup/$(basename "${db%.db}")-manual-"*.db
    mkdir -p "$dir"
    log "ferramenta dos agentes: $label"
    expect_run 0 "uso: mentoria-agente" "${ag[@]}" ajuda
    expect_run 0 '"operacao":"operacoes"' "${ag[@]}" operacoes
    expect_run 2 "falta o que fazer" "${ag[@]}"
    expect_run 2 'comando desconhecido: "ação"' "${ag[@]}" ação
    expect_run 2 '"codigo":"uso"' "${ag[@]}" topicos --limite zero --banco "$db"
    # Banco novo: sem edital; validar não grava.
    expect_run 0 '"edital_ativo":null' "${ag[@]}" estado --banco "$db"
    expect_run 0 '"gravado":false' "${ag[@]}" validar "$EDITAL" tests/dados/materiais-exemplo.json --banco "$db"
    expect_run 0 '"total":0' "${ag[@]}" editais --banco "$db"
    # O fuso (docs/arquitetura.md, "Compatibilidade"): o 'localtime' do SQLite é o do sistema, no
    # Windows também com um TZ do Unix no ambiente (o CRT o leria como UTC).
    expect_run 0 '"linhas":[[9]]' env TZ=Asia/Tokyo "${ag[@]}" sql \
        "SELECT CAST(round((julianday('now', 'localtime') - julianday('now')) * 24) AS INTEGER)" \
        --banco "$db"
    # Importar tudo, e de novo (tudo igual).
    expect_run 0 '"gravado":true' "${ag[@]}" importar "$EDITAL" tests/dados/materiais-exemplo.json \
        tests/dados/notas-exemplo.json "$QUESTOES" tests/dados/baterias-ligacoes.json \
        tests/dados/simulados-exemplo.json tests/dados/observacoes-exemplo.json --banco "$db"
    expect_run 0 '"novos":{"n":0,"chaves":[]}' "${ag[@]}" importar tests/dados/materiais-exemplo.json --banco "$db"
    expect_run 0 '"edital":"concordia-2026/analista-gestao-administrativa"' "${ag[@]}" resumo --banco "$db"
    # Três erros no mesmo arquivo: as três falhas voltam, e nada é gravado.
    sed -e 's/"orgao": "[^"]*"/"orgao": ""/' -e 's/"vagas": "[^"]*"/"vagas": 5/' \
        -e 's/"formato": "concurseiro-edital",/"formato": "concurseiro-edital", "extra": 1,/' \
        "$EDITAL" >"$dir/tres-erros.json"
    expect_run 1 '"codigo":"dado_invalido"' "${ag[@]}" importar "$dir/tres-erros.json" --banco "$db"
    out="$("${ag[@]}" importar "$dir/tres-erros.json" --banco "$db" 2>&1 || true)"
    [[ "$(grep -o '"caminho":' <<<"$out" | wc -l)" -eq 3 ]] \
        || die "as três falhas do arquivo não voltaram juntas: $out"
    # A mesma pasta dá o mesmo resultado nos dois sistemas: a imagem citada com outra caixa que a do
    # arquivo é recusada também no Windows, que a acharia (docs/arquitetura.md, "Compatibilidade").
    mkdir -p "$dir/caixa"
    cp -r tests/dados/notas "$dir/caixa/"
    sed 's#"notas/rl-regra-de-tres-setas.png"#"notas/RL-Regra-de-Tres-Setas.png"#' \
        tests/dados/notas-exemplo.json >"$dir/caixa/notas.json"
    expect_run 1 '"codigo":"arquivo_citado"' "${ag[@]}" validar "$dir/caixa/notas.json" --banco "$db"
    expect_run 5 '"codigo":"nao_encontrado"' "${ag[@]}" topicos --edital nao/existe --banco "$db"
    # Paginação: 164 tópicos em duas páginas de 100; a segunda não tem próxima.
    out="$("${ag[@]}" topicos --limite 100 --banco "$db")"
    [[ "$out" == *'"total":164'* && "$out" != *'"proximo":null'* ]] || die "a primeira página: $out"
    cursor="$(sed -n 's/.*"proximo":"\([0-9a-f]*\)".*/\1/p' <<<"$out")"
    [[ -n "$cursor" ]] || die "sem cursor na primeira página"
    expect_run 0 '"proximo":null' "${ag[@]}" topicos --limite 100 --depois "$cursor" --banco "$db"
    expect_run 0 '"total":164' "${ag[@]}" topicos --limite 3 --formato jsonl --banco "$db"
    # sql: lê; o que escreve é recusado e o banco continua igual.
    expect_run 0 '"linhas":[[210]]' "${ag[@]}" sql "SELECT count(*) FROM v_item" --banco "$db"
    expect_run 1 '"codigo":"dado_invalido"' "${ag[@]}" sql "DELETE FROM item" --banco "$db"
    expect_run 1 '"codigo":"dado_invalido"' "${ag[@]}" sql "ATTACH DATABASE '$dir/anexo.db' AS x" --banco "$db"
    expect_run 1 '"codigo":"dado_invalido"' "${ag[@]}" sql "PRAGMA user_version = 3" --banco "$db"
    [[ ! -e "$dir/anexo.db" ]] || die "o sql criou um arquivo"
    expect_run 0 '"linhas":[[210]]' "${ag[@]}" sql "SELECT count(*) FROM item" --banco "$db"
    # Cronograma por dia e por bloco, e o diário (o agente como ator).
    expect_run 0 '"novos":{"n":3' "${ag[@]}" dia definir "$CRONOGRAMA" --banco "$db"
    expect_run 0 '"feito":"bloco movido"' "${ag[@]}" bloco mover --data 2999-12-29 --bloco rev-regencia \
        --para 2999-12-31 --posicao 1 --banco "$db"
    expect_run 5 '"codigo":"nao_encontrado"' "${ag[@]}" dia 2030-01-01 --banco "$db"
    expect_run 0 '"bloco":"rev-regencia"' "${ag[@]}" dia 2999-12-31 --banco "$db"
    expect_run 0 '"gravado":false' "${ag[@]}" cronograma realocar tests/dados/check-realocacao.json \
        --simular --banco "$db"
    expect_run 0 '"resultado"' "${ag[@]}" avisar "Plano da semana pronto" --tipo sucesso --banco "$db"
    expect_run 0 '"dominios"' "${ag[@]}" atualizar --banco "$db"
    out="$("${ag[@]}" mudancas --desde 0 --ator agente --limite 1000 --banco "$db")"
    [[ "$out" == *'"acao":"avisar"'* && "$out" == *'"acao":"atualizar"'* && "$out" != *'"ator":"dono"'* ]] \
        || die "o diário não mostra o agente: $out"
    # MCP: o servidor por stdio responde ao initialize e lista as ferramentas.
    out="$(printf '%s\n' \
        '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26"}}' \
        '{"jsonrpc":"2.0","method":"notifications/initialized"}' \
        '{"jsonrpc":"2.0","id":2,"method":"tools/list"}' \
        '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"estado","arguments":{}}}' \
        | "${ag[@]}" mcp --banco "$db" 2>&1)" || die "o servidor MCP falhou: $out"
    [[ "$out" == *'"serverInfo"'* && "$out" == *'"name":"topicos"'* && "$out" == *'"isError":false'* ]] \
        || die "o servidor MCP respondeu errado: $out"
    # Manutenção.
    expect_run 0 '"integridade":"ok"' "${ag[@]}" verificar --banco "$db"
    expect_run 0 '/backup/' "${ag[@]}" copia --banco "$db"
    # O banco ocupado (só no Linux, com o sqlite3 segurando a trava de escrita por 14 s): a
    # ferramenta espera 10 s e sai com 3; a leitura não espera.
    if [[ "$full" == completo ]]; then
        if command -v sqlite3 >/dev/null; then
            (echo 'BEGIN IMMEDIATE;'; sleep 14; echo 'ROLLBACK;') | sqlite3 "$db" >/dev/null &
            local holder=$!
            sleep 1
            expect_run 0 '"operacao":"estado"' "${ag[@]}" estado --banco "$db"
            expect_run 3 '"codigo":"ocupado"' "${ag[@]}" atualizar --banco "$db"
            wait "$holder" || true
            expect_run 0 '"dominios"' "${ag[@]}" atualizar --banco "$db"
        else
            log "sqlite3 não encontrado: o banco ocupado ficou sem conferir"
        fi
    fi
}

# A ferramenta dos agentes com o executável real nos dois sistemas: a versão, o uso errado (2) e um
# argumento com acento, que tem de voltar inteiro na mensagem (no Windows, o argv em UTF-8 vem da
# página de código do manifesto, e a saída do console em UTF-8 de platform_win32_startup), e o
# roteiro completo (agente_roteiro) no Linux (debug com o banco ocupado, release) e no Wine.
check_agente() {
    local mode exe
    log "mentoria-agente (Linux e Wine)"
    for mode in debug release; do
        exe="$OUT/$mode/bin/mentoria-agente"
        expect_run 0 "mentoria-agente $VERSAO (MentorIA; libmentoria-dados.so com ABI $DADOS_ABI)" \
            "$exe" --versao
        agente_roteiro "$mode" "$OUT/check-agente-$mode.db" "$([[ $mode == debug ]] && echo completo)" "$exe"
    done
    command -v wine >/dev/null || { log "wine não encontrado: o agente no Windows pulado"; return; }
    exe="$OUT/windows/mentoria-agente.exe"
    expect_run 0 "mentoria-agente $VERSAO (MentorIA; mentoria-dados.dll com ABI $DADOS_ABI)" \
        env WINEDEBUG=-all wine "$exe" --versao
    agente_roteiro "Windows (Wine)" "$OUT/check-agente-wine.db" "" env WINEDEBUG=-all wine "$exe"
}

# build_with <compilador> <modo> [pasta]: build_mode com outro $CC.
build_with() {
    local CC="$1"
    build_mode "$2" "${3:-}"
}

# Tudo em trabalhos em paralelo (até $JOBS de uma vez, dentro da memória: parallel_run), num
# grupo só, em duas levas que se sobrepõem. Na primeira, o que não depende de nada: a compilação (o
# debug e o release, as bibliotecas e os executáveis; o GCC numa pasta própria: só prova que
# compila; o do Clang é o que a segunda leva usa), o Windows e os testes com GCC e Clang, mais a
# atualização de ponta a ponta (que compila os próprios builds de teste) e o clang-tidy, que enchem
# as vagas enquanto o release com o PGO compila. A segunda leva espera só a compilação: os testes
# (as suítes longas em fatias, os mais longos primeiro), o passeio, os testes no Wine e o que
# precisa dos executáveis: o app real (a importação, o smoke do debug e do release, o log em
# arquivo, o .exe com janela no Wine), as bibliotecas (base única, exportação, RUNPATH,
# endurecimento, ABI, rascunho por thread, a DLL plantada), o agente nos dois sistemas, a rede sob
# demanda, o pacote e a instalação num prefixo temporário, e as capturas do Linux × Windows. O
# SQLite de cada compilador é compilado antes, uma vez.
cmd_check() {
    cmd_format --check
    check_defer_loop
    check_exemplos
    fetch_sqlite
    build_sqlite gcc
    build_sqlite clang
    command -v "$MINGW_CC" >/dev/null || die "$MINGW_CC não encontrado (Arch: pacman -S mingw-w64-gcc)"
    fetch_sdl3_mingw
    build_sqlite "$MINGW_CC"

    log "compilação, atualização de ponta a ponta e clang-tidy ($JOBS de cada vez, $PAR_MEMORIA MB)"
    test_modules
    parallel_begin check
    # Os mais longos primeiro: o release do Clang (com o PGO) e a atualização seguram o fim da leva.
    local PAR_MARCAR=1 PAR_PESO=$PESO_BUILD
    parallel_run "release (clang)" build_with clang release
    PAR_MARCAR="" PAR_PESO=$PESO_ATUALIZACAO \
        parallel_run "atualização automática de ponta a ponta (Linux e Wine)" cmd_atualizacao
    # Os testes no Wine compilam o próprio .exe (só com o SQLite do mingw, já compilado): não
    # esperam nada, e o do app passa de 2 min.
    PAR_MARCAR="" wine_test_jobs || true
    parallel_run "windows" cmd_windows
    parallel_run "release (gcc)" build_with gcc release "$OUT/gcc/release"
    parallel_run "debug (gcc)" build_with gcc debug "$OUT/gcc/debug"
    parallel_run "debug (clang)" build_with clang debug
    test_build_jobs
    local fuzzer
    for fuzzer in "${FUZZERS[@]}"; do
        parallel_run "fuzzer $fuzzer (compilar)" fuzz_build "$fuzzer"
    done
    # O medidor do volume (./build.sh volume) não roda aqui, mas compila: nada fica para trás quando
    # uma interface muda.
    parallel_run "volume (compilar)" build_target clang release tests/volume.c "$OUT/volume/volume"
    parallel_run "passeio (compilar)" passeio_build
    PAR_MARCAR=""
    tidy_jobs
    parallel_wait_marked || { parallel_wait; die "a compilação falhou (os logs acima)"; }

    log "testes, passeio, Wine, app real e capturas Linux × Windows (precisam ser idênticas)"
    rm -rf "$OUT/crosscheck"
    questoes_roteiro
    # Os mais longos primeiro: o passeio, o agente e o app real nos dois sistemas, depois os testes.
    PAR_PESO=$PESO_PASSEIO parallel_run "passeio aleatório (trecho curto)" passeio_check
    PAR_PESO=$PESO_WINE
    parallel_run "mentoria-agente (Linux e Wine)" check_agente
    parallel_run "importação pelo app real (Linux e Wine) e smoke" check_app_real
    test_run_jobs
    parallel_run "bibliotecas (Linux e Wine)" check_bibliotecas
    parallel_run "rede sob demanda" check_rede
    parallel_run "pacote e instalação (prefixo temporário)" check_install
    if command -v wine >/dev/null; then
        # Todas com o edital importado: os padrões (a janela de referência, 0,875 px por dp), 1,2 px
        # por dp com hover (150% no piso do ajuste da janela), onde as contas são mais frágeis, a
        # matéria aberta com itens marcados, o Cronograma com a semana de teste (hoje, compacto na
        # janela mínima a 150% e um dia passado) e Materiais (a matéria com as miniaturas
        # decodificadas e as imagens padronizadas; o popup com um vídeo colado, compacto na janela
        # mínima a 150%), o renderizador das notas (a vitrine inteira, com as fórmulas, as imagens e
        # os gráficos rasterizados, em duas escalas) e a aba Notas (a lista e a leitura de uma nota
        # do banco), Evolução e Simulados (a lista, a prova em duas escalas, o resultado e a
        # correção). O Wine escreve avisos próprios em stderr (ex.: MESA-EGL sem driver Mesa para a
        # GPU): ficam no log e só aparecem se o headless falhar.
        local -a variants=("--importar $EDITAL"
                           "--importar $EDITAL --size 1280x800 --scale 1.5 --mouse 120,170"
                           "--importar $EDITAL ${MATERIA_ARGS[*]}"
                           "--importar $EDITAL ${CRONO_ARGS[*]}"
                           "--importar $EDITAL ${CRONO_ARGS[*]} --size 1140x780 --scale 1.5"
                           "--importar $EDITAL ${CRONO_ARGS[*]} --tecla ctrl+esquerda"
                           "--importar $EDITAL ${MATERIAIS_ARGS[*]} --abrir $MATERIAIS_MATERIA"
                           "--importar $EDITAL ${MATERIAIS_ARGS[*]} ${MATERIAIS_POPUP[*]} --size 1140x780 --scale 1.5"
                           "--documento $VITRINE --size 1920x8000"
                           "--documento $VITRINE --size 1280x5000 --scale 1.5"
                           "--importar $EDITAL ${NOTAS_ARGS[*]}"
                           "--importar $EDITAL ${NOTA_ARGS[*]}"
                           "--importar $EDITAL --screen evolucao --evolucao-exemplo"
                           "--importar $EDITAL --screen evolucao --evolucao-exemplo --size 1280x800 --scale 1.5"
                           "--importar $EDITAL ${SIMULADOS_LISTA[*]}"
                           "--importar $EDITAL ${SIMULADOS_PROVA[*]}"
                           "--importar $EDITAL ${SIMULADOS_PROVA[*]} --size 1140x780 --scale 1.5"
                           "--importar $EDITAL ${SIMULADOS_RESULTADO[*]}"
                           "--importar $EDITAL ${SIMULADOS_CORRECAO[*]} --size 1280x800 --scale 1.5"
                           "--importar $EDITAL ${QUESTOES_ABA[*]}"
                           "--importar $EDITAL ${QUESTOES_RESOLVER[*]}"
                           "--importar $EDITAL ${QUESTOES_CORRECAO[*]} --size 1366x768 --scale 1.25"
                           "--importar $EDITAL ${QUESTOES_FIM[*]}"
                           "--abertura 72 --icone"
                           "--abertura 100 --scale 1.5")
        local i
        for i in "${!variants[@]}"; do
            local -a args=()
            read -ra args <<< "${variants[$i]}"
            parallel_run "capturas Linux × Windows ($i)" crosscheck_one "$i" "${args[@]}"
        done
    else
        log "wine não encontrado: comparação pulada"
    fi
    parallel_wait || die "a verificação falhou (os logs acima)"
    log "check completo: tudo passou"
}

main() {
    local cmd="${1:-debug}"
    shift || true
    case "$cmd" in
        debug) build_mode debug ;;
        release) build_mode release ;;
        run) build_mode debug && "$OUT/debug/bin/mentoria" "$@" ;;
        shots) cmd_shots "$@" ;;
        test) cmd_test "$@" ;;
        windows) cmd_windows ;;
        dist) cmd_dist ;;
        install) cmd_install ;;
        chave) cmd_chave "$@" ;;
        atualizacao) cmd_atualizacao ;;
        test-wine) cmd_test_wine ;;
        fuzz) cmd_fuzz "$@" ;;
        passeio) cmd_passeio "$@" ;;
        volume) cmd_volume "$@" ;;
        qualificacao) cmd_qualificacao ;;
        tidy) cmd_tidy ;;
        format) cmd_format "$@" ;;
        compdb) cmd_compdb ;;
        check) cmd_check ;;
        rapido) cmd_rapido ;;
        clean) find "$OUT" -mindepth 1 -maxdepth 1 ! -path "$THIRD_PARTY" -exec rm -rf {} + 2>/dev/null || true ;;
        *) die "comando desconhecido: $cmd (veja o cabeçalho do build.sh)" ;;
    esac
}

# Lido com `source` (para rodar uma etapa do check à parte), só define as funções. O exit na mesma
# linha: o bash não volta a ler este arquivo depois do main (editado durante um build, ele leria
# outra coisa).
[[ "${BASH_SOURCE[0]}" != "$0" ]] || { main "$@"; exit; }
