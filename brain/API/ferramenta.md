# A ferramenta `mentoria-agente`

O programa de console com que os agentes leem e escrevem o estudo do dono. Usa a mesma biblioteca de dados do app, sem janela, com o app aberto ou fechado, e responde sempre **uma linha de JSON**. Aqui estão a chamada, as opções, a saída, os códigos de saída, a leitura em camadas e o convívio com o app aberto; o que cada operação faz está em [operacoes.md](operacoes.md).

## Onde ela está

| Onde | Caminho |
|---|---|
| Instalada no Linux (`./build.sh install`) | `~/.local/bin/mentoria-agente`, no `PATH`, com as bibliotecas em `~/.local/lib/mentoria/` |
| Compilada no repositório | `out/debug/bin/mentoria-agente` (`./build.sh`) ou `out/release/bin/mentoria-agente` (`./build.sh release`) |
| Windows (`./build.sh windows`, `./build.sh dist`) | `mentoria-agente.exe`, ao lado das DLLs |

As bibliotecas são achadas pelo RUNPATH (`../lib/mentoria`, a partir do executável): copie a árvore inteira, nunca o binário sozinho. `mentoria-agente estado` diz a versão do programa e a do banco. Uma ferramenta mais nova que o banco o migra ao abrir, com uma cópia antes em `<pasta do banco>/backup/`; uma mais velha recusa abri-lo (sai com 6, "banco de versão mais nova"): atualize o app e a ferramenta juntos.

## A chamada

```
mentoria-agente <operação> [subcomando] [--opção valor]... [argumentos]
```

Sem `--banco`, abre o banco do dono (Linux: `$XDG_DATA_HOME/concurseiro/` ou `~/.local/share/concurseiro/concurseiro.db`; Windows: `%APPDATA%\concurseiro\`). A saída é sempre **uma linha de JSON** no stdout; o stderr só traz mensagens para gente.

| Opção | Padrão | Significado |
|---|---|---|
| `--banco CAMINHO` | o banco do dono | arquivo do banco |
| `--edital CARGO` | o cargo ativo | ler/escrever outro edital sem trocar o ativo |
| `--limite N` | 50 (máx. 1000) | tamanho da página das listas |
| `--depois CURSOR` | | a página seguinte: o `proximo` da resposta anterior |
| `--campos LISTA` | `resumo` | `resumo`, `completo` ou nomes separados por vírgula |
| `--formato json\|jsonl` | `json` | `jsonl`: um registro por linha e, na última, o envelope sem `dados` |
| `--revisao N` | | escrita condicional (a regra 1 do [README.md](README.md#regras)) |

`-` no lugar de um arquivo lê o stdin (`importar -`, `dia definir -`).

**No Windows**, a ferramenta é um programa de console. No console, o JSON sai em UTF-8. Num pipe ou num arquivo (um agente, um script, `$r = mentoria-agente.exe ...` no PowerShell), sai só em ASCII: cada caractere fora dele vira o escape `\uXXXX` (`"interpretação"`), o mesmo JSON, que qualquer leitor decodifica certo. Em UTF-8 cru, o Windows PowerShell 5.1 o leria na página de código do console (a 850 no português) e entregaria "interpreta├º├úo". Quem lê o texto cru (sem um leitor de JSON) vê os escapes.

**Envelope.** Uma leitura:

```json
{"ok":true,"operacao":"topicos","edital":"concordia-2026/analista-gestao-administrativa",
 "revisao":287,"total":164,"proximo":"313a3030312e…","dados":[ … ]}
```

`revisao` é o último `id` do diário de mudanças no retrato lido (o cursor de `mudancas --desde`); `total`, a página e a `revisao` saem do mesmo retrato do banco. `total` é o número de registros da lista com os filtros (fora `mudancas` só com `--desde`: o diário inteiro depois dele, de todos os editais; [operacoes.md](operacoes.md#mudancas)). `proximo` é opaco e nulo na última página; a ordem é estável, então a página seguinte não repete nem pula registro (enquanto nada mudar). Uma escrita responde `{"ok":true,"operacao":…,"revisao":…,"resultado":{…}}`. Um erro:

```json
{"ok":false,"operacao":"importar","erro":{"codigo":"dado_invalido","mensagem":"…","falhas":[
  {"caminho":"edital.orgao","codigo":"vazio","mensagem":"o texto está vazio"}]}}
```

**Códigos de saída.**

| Código | `codigo` | Quando | O que fazer |
|---|---|---|---|
| 0 | | deu certo | |
| 1 | `dado_invalido` | o arquivo, o dado ou uma regra recusou | corrija o que `falhas` aponta e repita |
| 2 | `uso` | opção, valor ou argumento errado | `ajuda <operação>` |
| 3 | `ocupado` | outro processo segurava a trava de escrita por mais de 10 s | repita; nada foi gravado |
| 4 | `conflito` | o dono ou o app mudaram o banco depois da `--revisao` informada (as escritas dos agentes, inclusive de outro agente em paralelo, não contam) | leia de novo e refaça |
| 5 | `nao_encontrado` | chave, dia, pedido ou edital que não existe | confira com a lista da operação |
| 6 | `banco` | falha do banco ou do arquivo (disco, permissão, banco de outro programa) | leia a `mensagem` |

## Ler em camadas

Nunca peça tudo de uma vez. O panorama (`resumo`) diz onde olhar; as listas trazem um resumo por linha (`topicos`, `questoes`, `notas`...); o detalhe de um registro vem por chave (`topico K`, `questao K`, `nota K`); o conteúdo inteiro, só quando pedido (`--campos completo`, `nota K --conteudo`). Você nunca precisa receber megabytes para responder "quais tópicos estão fracos".

- **Páginas:** 50 registros por padrão (`--limite`, até 1000). O `proximo` da resposta, passado em `--depois` com os mesmos filtros, traz a página seguinte; nulo, era a última. A ordem é estável: a página seguinte não repete nem pula registro enquanto nada mudar.
- **Campos:** `--campos resumo` (o padrão), `completo` ou os nomes que interessam (`--campos chave,acerto,respostas`): a resposta encolhe.
- **Uma linha por registro:** `--formato jsonl` escreve cada registro numa linha e, na última, o envelope sem `dados`: bom para filtrar com `grep` ou ler aos poucos.
- **Outro edital:** `--edital CARGO` lê (e escreve) noutro cargo sem trocar o que o app mostra.

## O app aberto

O banco é o canal: o app vigia o arquivo e recarrega o que mudou depois de cada escrita sua, sem você fazer nada. Três operações falam com ele de propósito:

- `atualizar [--dominio D]` grava uma linha `atualizar` no diário por domínio (sem `--dominio`, em todos): o app recarrega as telas desses domínios (útil depois de uma escrita que o diário já cobre, ou para forçar a recarga).
- `avisar "texto" [--tipo info|sucesso|alerta]` mostra um aviso curto no app (até 200 caracteres, sem quebra de linha): "Plano da semana pronto".
- `mostrar TELA [--nota|--item|--bateria|--materia|--simulado|--dia ...] [--texto "..."]` leva o app a uma tela e abre nela o que você quer mostrar, como um clique do dono (espera ele sair de um popup, de uma bateria ou da prova de um simulado): `mostrar notas --nota lp-crase --texto "Revise antes da bateria"`.

Ler com o app aberto é seguro (WAL). Escrever também: a ferramenta espera até 10 s pela trava; se o app estiver gravando e passar disso, sai com 3 (`ocupado`) e nada é gravado. `estado` mostra se o app está aberto. Sem `--edital`, a ferramenta lê o cargo **em estudo agora**: se o dono trocar de edital no app no meio da sua conversa, a próxima chamada já enxerga o outro (confira o campo `edital` do envelope). O que a ferramenta grava entra no diário como `agente`.

## Quando algo estranho acontece

- `ocupado` (3): o app (ou outra ferramenta) está gravando; repita em instantes.
- `conflito` (4) ou o `conflito` de uma importação (`o dia … mudou depois que este arquivo foi escrito`): leia de novo (`dia D`, `cronograma`) e refaça o arquivo com um `escrito_em` novo.
- `protegido`: a importação tiraria algo com progresso do dono; replaneje sem remover.
- `passado`: o dia já passou; replaneje de hoje em diante.
- `banco` (6) com "banco de versão mais nova": a ferramenta é mais velha que o app; atualize os dois juntos.
- Dúvida sobre um campo: `ajuda <operação>`; sobre um número: `esquema` (glossário e indicadores).
- `verificar` confere o banco inteiro (integridade, chaves estrangeiras, órfãos); `copia` faz uma cópia de segurança agora. Antes de migrar, o próprio banco já copia (as 10 mais recentes ficam).
