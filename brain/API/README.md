# API do MentorIA

Como um agente (Claude Code, Codex, Gemini CLI) opera o software de fora: lê o estudo do dono, grava o plano, as notas, as questões, os materiais e as observações, conversa com o app aberto e acompanha o que mudou. O app mostra e registra o que o dono faz; **o que ele estuda é escrito pelos agentes**, pela ferramenta de console `mentoria-agente`, com o app aberto ou fechado e sem conhecer as tabelas. A ferramenta descreve a si mesma (`ajuda`, `operacoes`, `esquema`) e é o contrato vivo; estes arquivos explicam como usá-la bem, com chamadas e saídas reais.

O que estudar e por quê está no método ([`metodologias/`](../metodologias/README.md)); o que já se sabe do dono, na memória ([`memoria/`](../memoria/README.md)). Aqui é o **como**.

## Mapa

| Quero... | Leia |
|---|---|
| as regras, o que é estável e o começo de uma sessão | este arquivo |
| a chamada, as opções, a saída, os códigos de saída e o app aberto | [ferramenta.md](ferramenta.md) |
| a operação que responde a uma pergunta, com os parâmetros e uma saída real | [operacoes.md](operacoes.md) |
| responder ao dono pelo chat do app (o assistente integrado): como o pedido chega, o contexto, a sessão, as sugestões | [assistente.md](assistente.md) |
| chamadas de ponta a ponta: uma sessão, a análise, importar, planejar, sincronizar, um pedido | [fluxos.md](fluxos.md) |
| reconferir um trabalho no fim (o edital, o plano, o dia, a nota, as questões, o simulado, a correção, a análise) | [../fichas/README.md](../fichas/README.md) |
| o que cada nome e cada número quer dizer | [glossario.md](glossario.md) |
| os formatos de arquivo, as chaves, a ordem de importação e o que ela devolve | [conteudo/README.md](conteudo/README.md) |
| montar o edital a partir do PDF | [conteudo/edital.md](conteudo/edital.md) |
| montar o plano dos dias (o Cronograma) | [conteudo/plano.md](conteudo/plano.md) |
| cadastrar materiais | [conteudo/materiais.md](conteudo/materiais.md) |
| fazer um material em PDF (uma apostila de um tópico ou de uma matéria, um caderno de questões): o modelo, os blocos, os temas, a impressão | [modelos/material/README.md](modelos/material/README.md) |
| replanejar: a fila que anda, o arranjo fino, um bloco só | [fluxos.md](fluxos.md#replanejar-o-atraso), [conteudo/plano.md](conteudo/plano.md#replanejar-e-realocar) |
| escrever notas de revisão | [conteudo/notas.md](conteudo/notas.md) |
| o markdown das notas, das questões e das observações, com as fórmulas e os gráficos | [conteudo/markdown.md](conteudo/markdown.md) |
| escrever questões, baterias e simulados | [conteudo/questoes.md](conteudo/questoes.md) |
| escrever discursivas e corrigir as respostas do dono | [conteudo/discursivas.md](conteudo/discursivas.md) |
| escrever as observações da Evolução | [conteudo/observacoes.md](conteudo/observacoes.md) |
| a ficha do edital e a personalização | [conteudo/ficha.md](conteudo/ficha.md), [conteudo/personalizacao.md](conteudo/personalizacao.md) |
| avisar o dono por notificação | [conteudo/notificacoes.md](conteudo/notificacoes.md) |
| os ícones que um arquivo pode citar | [icones.txt](icones.txt) |
| analisar com SQL: as visões e as consultas prontas | [analise.md](analise.md) |
| o banco por dentro: o arquivo, as migrações, as tabelas e como se ligam, o que o banco garante | [banco-de-dados.md](banco-de-dados.md) |
| o software por dentro: a linguagem, as camadas, o build, como um quadro acontece, os testes | [arquitetura.md](arquitetura.md) |
| usar as operações como ferramentas MCP | [mcp.md](mcp.md) |
| o app pela linha de comando, as capturas de tela, onde ficam os dados | [outras-ferramentas.md](outras-ferramentas.md) |

## Regras

1. **Leia antes de escrever.** `resumo` e as listas primeiro; um arquivo carrega `escrito_em` (o instante em que você leu), e o que outra importação mudou depois dele é recusado (`conflito`): leia de novo e refaça; o que tem progresso do dono é protegido (`protegido`). Para escrever só se o dono e o app não mexeram em nada desde a sua leitura, passe `--revisao N` (a `revisao` dela): se mexeram, sai com 4 (as escritas dos agentes não contam).
2. **O progresso é do dono; o estudado vem do plano e de você.** Blocos concluídos, tarefas feitas, materiais estudados, revisões e favoritas das notas, respostas e simulados só mudam pelo app; você conclui os **objetivos do agente** (`"conclui": "agente"`) e o bloco sem itens (`bloco concluir`). O **estudado dos tópicos** vem do plano: o bloco de teoria ou de leitura concluído marca os tópicos dele (o tópico inteiro, ou a parte, no estudo em partes), sem você fazer nada. Você marca o que o plano não cobre (o que o dono estudou fora dele e contou) e desmarca o que não ficou (`topico marcar`, `topico desmarcar`); o Edital só mostra. A importação que tiraria do plano um bloco com progresso é recusada.
3. **O passado é registro.** Um dia anterior a hoje que já tem plano não muda nem sai; um dia passado sem plano não ganha um. "Hoje" é o **dia de estudo**, que vira à meia-noite por padrão (a preferência `dia_vira_as` muda a hora).
4. **Um cargo por vez.** Tudo pertence a um edital/cargo. Leia e escreva em outro sem trocar o ativo com `--edital CARGO`; `edital ativar` troca o que o app mostra.
5. **Escreva só pela ferramenta.** `importar`, `dia definir`, `bloco mover`... validam o arquivo inteiro e gravam numa transação: tudo entra ou nada entra. O `sql` é só leitura (recusa escrita, `ATTACH`, `PRAGMA` que escreve e funções que tocam arquivo). Nunca abra o banco do dono em modo de escrita, nem com o `sqlite3`.
6. **Ensaie num banco temporário.** `--banco /tmp/ensaio.db` abre outro arquivo; para ter dados reais, `mentoria-agente copia` e trabalhe na cópia (`<pasta do banco>/backup/…-manual-….db`).
7. **Reconfira pela ficha.** Cada trabalho tem a ficha de conferência dele ([../fichas/README.md](../fichas/README.md)): as perguntas do que uma entrega completa tem, para reconferir no fim, na fonte. Ela é guia, não trava: nada se preenche nem se marca. A `conferir` mostra o que falta na entrega do edital e na preparação de um dia, só como informação. Leia um arquivo por vez: a CLI corta a saída grande, e o cortado não chega a você.
8. **Textos de gente.** Curtos e com informação (o que fazer, qual lei, quantas questões); sem slogan, incentivo nem emoji. **Evite emoji em tudo que o app mostra** (o chat, as notas, as questões, os planos, as notificações, as observações): para dar ênfase, use o markdown (negrito, listas, chamadas). Se um aparecer, o app o desenha colorido (todos os emoji do Unicode, as bandeiras inclusive), e ele puxa o olho mais que o texto em volta; os símbolos de texto (✔ ✘ ➜ ①, sem o seletor U+FE0F) saem na cor do texto.

**Sem `--banco`, toda operação age no banco do dono.** Ensaios, testes e exemplos levam sempre `--banco` com um arquivo temporário ou com a cópia que o `copia` devolve.

## O que é estável

O cronograma versão 2 exige partes nos tópicos de estudo e recusa estudo repetido da mesma parte e volta, salvo retomadas e descartados. A versão 1 continua aceita sem essas novas exigências; `volta` é opcional nas duas versões.

O contrato com os agentes (o que você escreve e lê não quebra sem aviso):

- **Os formatos de arquivo** (`concurseiro-*`, cronograma nas versões 1 e 2; demais na `versao: 1`) só **aceitam mais**: um campo novo opcional, um limite maior. O que passaria a recusar um arquivo que hoje entra (um campo obrigatório novo, um limite menor, um valor que sai) vem numa `versao: 2`, e a importação continua lendo a 1.
- **As operações** ganham opções opcionais; tirar uma opção, renomear ou mudar a forma do `dados` vem com aviso aqui e um período em que as duas formas valem. Os `erro.codigo` e os códigos de saída ficam.
- **As visões** da tabela de [analise.md](analise.md) só ganham colunas, no fim. As marcadas *internas* lá e as tabelas não são contrato: uma consulta que dure lê as visões estáveis.
- **O banco** só anda para a frente: um programa novo migra o arquivo (com a cópia antes), e uma migração publicada nunca muda.

## Primeira sessão

Comece pela memória ([`memoria/`](../memoria/README.md)): quem é o estudante, o plano em curso, as decisões abertas e onde a última sessão parou. Atualize-a no fim, com uma entrada no diário. Depois, o estado e o panorama pela ferramenta:

```bash
mentoria-agente estado     # versão, banco, edital ativo, app aberto, revisão, pedidos pendentes
mentoria-agente resumo     # o panorama do edital
mentoria-agente operacoes  # tudo o que a ferramenta faz (ou: ajuda <operação>)
```

```json
{"ok":true,"operacao":"estado","edital":"concordia-2026/analista-gestao-administrativa","revisao":233,
 "dados":{"programa":"0.1.0","esquema":59,"banco":"/home/…/concurseiro.db",
 "edital_ativo":"concordia-2026/analista-gestao-administrativa",
 "edital_em_uso":"concordia-2026/analista-gestao-administrativa","app_aberto":null,"revisao":233,
 "pedidos_pendentes":0,"ultima_copia":null}}
```

`app_aberto` traz o instante em que o app abriu o banco (ou nulo; se o app caiu sem fechar, a marca fica até ele abrir de novo); `edital_em_uso`, o edital que esta chamada lê (o ativo, ou o do `--edital`); `ultima_copia`, a cópia automática mais recente (a de antes de cada migração; as do `copia` não entram). O `resumo` traz a prova (os dias que faltam), o ritmo (os tópicos por dia necessários, os dos últimos 14 dias e as horas de estudo dos últimos 7), cada matéria, o plano de hoje, o último simulado, a etapa declarada e os pedidos abertos:

```json
{"ok":true,"operacao":"resumo","edital":"…","revisao":233,"dados":{
 "edital":{"nome":"Analista de Gestão Administrativa","banca":"FEPESE","prova_em":"2027-01-31","dias_ate_prova":61,…},
 "ritmo":{"topicos":164,"estudados":0,"faltam":164,"topicos_por_dia_necessarios":2.69,"horas_estudo_7d":0.0,"dias_sem_plano":62,…},
 "materias":[{"nome":"Língua Portuguesa","topicos":31,"estudados":0,"questoes_feitas":0,"respostas":0,"acerto":null,"notas":2,"materiais":0,…}, …],
 "hoje":null,"ultimo_simulado":null,"etapa":null,"pedidos_abertos":0,"observacoes":2}}
```

Daí em diante, leia **em camadas** ([ferramenta.md](ferramenta.md#ler-em-camadas)): o panorama (`resumo`), as listas com um resumo por linha (`topicos`, `questoes`, `notas`…), o detalhe de um registro (`topico K`, `questao K`, `nota K`) e, só quando pedido, o conteúdo inteiro (`--campos completo`, `nota K --conteudo`). Você nunca precisa receber megabytes para responder "quais tópicos estão fracos".
