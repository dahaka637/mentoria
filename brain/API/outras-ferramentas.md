# Outras ferramentas e lugares

A `mentoria-agente` é o caminho para ler e escrever o estudo. Estas são as outras portas do software, com o que cada uma pode e não pode fazer, e onde ficam os dados.

## Onde ficam os dados

| O quê | Linux | Windows |
|---|---|---|
| o banco do dono | `~/.local/share/concurseiro/concurseiro.db` (`$XDG_DATA_HOME/concurseiro/`) | `%APPDATA%\concurseiro\concurseiro.db` |
| as cópias de segurança (a automática, antes de cada migração, e as do `copia`) | `<pasta do banco>/backup/` | `<pasta do banco>\backup\` |
| os PDFs dos pedidos | `<pasta do banco>/arquivos/editais/<sha256>.pdf` (o `pedido` dá o caminho absoluto) | idem |
| os anexos do chat do app | `<pasta do banco>/arquivos/anexos/<AAAAMMDD-HHMMSS>-<nome>` (o pedido cita o caminho da cópia; no Restrito, o agente lê essa pasta) | idem |
| o brain dos agentes: o método, a API e a memória | `<pasta do banco>/brain/` (o app e a ferramenta o preparam a partir do pacote; a memória, em `brain/memoria/`, é só desta pasta) | idem |
| os arquivos que os agentes escrevem (editais, planos, notas...) | `<pasta do banco>/brain/dados/<formato>/` ([conteudo/README.md](conteudo/README.md)) | idem |
| o log do app | `~/.local/state/mentoria/mentoria.log` (`$XDG_STATE_HOME/mentoria/`) | `%LOCALAPPDATA%\MentorIA\mentoria.log` |

## O app pela linha de comando

`mentoria --importar ARQUIVO.json` importa um arquivo sem abrir janela nem vídeo, com o mesmo importador da ferramenta, e sai com 0 e o resumo, 1 e o motivo ou 2 em uso errado. Sem `--banco`, grava no banco do dono. Prefira `mentoria-agente importar`, que devolve JSON e todas as falhas de uma vez; o `--importar` serve onde só o app está instalado.

**Nunca abra a janela do app** (o `mentoria` sem `--importar`): ela aparece na tela do dono. Para ver a interface, use as capturas.

## Ver o que o dono vê (capturas)

`mentoria-headless` desenha as telas sem janela, em PNG: serve para conferir como um plano, uma nota ou uma bateria vai aparecer antes de dizer ao dono que está pronto. Só existe no repositório do código (`out/debug/bin/` ou `out/release/bin/`; o pacote instalado não o leva). Ele trabalha num banco em memória (o padrão) ou num arquivo, e **nunca no banco do dono**: abrir telas grava (a leitura de uma nota, por exemplo), então use sempre uma cópia.

```bash
mentoria-agente copia            # devolve o caminho da cópia: COPIA.db abaixo
H=out/release/bin/mentoria-headless
$H --out /tmp/capturas --banco COPIA.db --screen cronograma --theme escuro \
   --date "$(date +%F)" --hora "$(date +%H:%M)"                      # o Cronograma de hoje
$H --out /tmp/capturas --banco COPIA.db --nota lp-crase --date "$(date +%F)"         # uma nota
$H --out /tmp/capturas --banco COPIA.db --bateria bateria-lp-crase-reforco           # o resolver
```

A data padrão do headless é fixa (18/11/2026, 12:00): passe `--date` e `--hora` para ver o dia de hoje. As telas são `cronograma`, `edital`, `notas`, `questoes`, `materiais`, `simulados`, `evolucao` e `configuracoes`; os temas, `claro`, `escuro` ou `todos`; o tamanho padrão, 1920×1040 (`--size`). A pasta de `--out` precisa existir; cada captura sai como `<tela>-<tema>.png` (com `--nota CHAVE`, `<chave>-<tema>.png`; com `--bateria`, `questoes-resolver-<tema>.png`). As ações (cliques, teclas, texto) e os outros modos estão no cabeçalho de `src/platform/headless/platform_headless.c` e em `docs/mapa.md`, "Capturas sem janela", no repositório.

## Ler o banco direto

```bash
sqlite3 -readonly ~/.local/share/concurseiro/concurseiro.db "SELECT * FROM v_ritmo"
```

Só com `-readonly`, com o app aberto ou não (o banco está em WAL). Todas as visões e as consultas de [analise.md](analise.md) rodam aqui; o `mentoria-agente sql` faz o mesmo com teto de linhas e de tempo. Nunca escreva pelo `sqlite3`: os gatilhos do diário usam funções que só o app e a ferramenta registram (`ator_atual`, `diario_quieto`), e uma escrita por fora pularia as validações da importação ([banco-de-dados.md](banco-de-dados.md#6-como-ler-e-por-que-não-escrever-por-fora)).

## O que só o dono faz

Concluir blocos e tarefas do plano, marcar materiais como estudados, responder questões e discursivas, revisar e favoritar notas, fazer e entregar simulados, cancelar pedidos e escolher a aparência: tudo isso é do dono, no app. Os agentes leem, e nenhuma ferramenta escreve nisso. O estudado dos tópicos é o contrário: só o agente marca (`topico marcar`), e o Edital mostra.
