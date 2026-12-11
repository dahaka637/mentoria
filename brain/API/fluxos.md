# Fluxos

Chamadas reais de ponta a ponta. As saídas vêm de bancos de ensaio com o edital de Concórdia e dados de teste; `…` marca o que foi cortado. O catálogo de cada operação está em [operacoes.md](operacoes.md).

## Uma sessão de trabalho

1. **Retome.** Leia a memória ([`brain/memoria/`](../memoria/README.md)): o estudante, o plano em curso, as decisões abertas e onde a última sessão parou, com a `revisao` em que ela terminou.
2. **Veja o que mudou.** `estado` (o app está aberto? há pedidos?) e `mudancas --desde N --ator dono`: o que o dono fez desde então (respondeu, estudou, concluiu).
3. **Confira o estudado.** O bloco de teoria ou de leitura concluído já deu os tópicos dele por estudados (ou a parte, no estudo em partes): nas `mudancas`, as marcas com `"plano": true`. Complete o que o plano não cobre, pelo que ele contou no chat e pelas questões, com `topico marcar CHAVE` (ou a parte, `--parte 2 --de 5`), e desmarque o que não ficou (`topico desmarcar`). Na dúvida, pergunte a ele.
4. **Leia em camadas.** `resumo`; depois só as listas que ele apontar (`topicos --ordenar acerto`, `erros --simulado ultimo`, `cronograma --de … --ate …`) e o detalhe de um registro quando precisar.
5. **Decida pelo método.** O que fazer e por quê vem de [`brain/metodologias/`](../metodologias/README.md) (a tabela "O caminho, um pedido de cada vez" do [README do método](../metodologias/README.md)).
6. **Escreva os arquivos.** O plano, os materiais, as notas, as questões e as observações nos formatos de [conteudo/](conteudo/README.md), com `escrito_em` igual ao instante em que você leu o banco. Passe-os no `validar` até não sobrar falha; numa mudança grande, ensaie antes na cópia (`copia` e `--banco`).
7. **Grave e avise.** `importar` (ou `dia definir`, `bloco mover`, `objetivo concluir`, `topico marcar`); com o app aberto, `avisar "Plano da semana pronto"`, ou leve o dono ao que mudou: `mostrar cronograma --dia AAAA-MM-DD --texto "Plano da semana pronto"`.
8. **Reconfira.** O trabalho pela ficha de conferência dele ([../fichas/README.md](../fichas/README.md)), na fonte e não de memória; o que faltar, corrija ou diga ao dono.
9. **Registre.** Uma entrada no diário da memória, com a `revisao` final e o que a conferência achou, e as decisões que mudaram o plano em `decisoes.md`.

## Onde estou mais fraco?

Os tópicos com acerto, do pior para o melhor (sem questão, ficam no fim):

```bash
mentoria-agente topicos --ordenar acerto --limite 2 --campos chave,acerto,questoes_feitas,respostas
```
```json
{"ok":true,"operacao":"topicos","edital":"…","revisao":287,"total":164,"proximo":"313a3030312e…","dados":[
 {"chave":"…/lingua-portuguesa/concordancia-regencia-crase/crase","questoes_feitas":3,"respostas":4,"acerto":0.3333},
 {"chave":"…/conhecimentos-especificos/licitacoes-contratos/contratacao-direta","questoes_feitas":1,"respostas":1,"acerto":1.0}]}
```

O acerto agregado, sem ler as tentativas uma a uma:

```bash
mentoria-agente desempenho --por materia      # ou topico, semana, dificuldade; --de/--ate/--materia
```
```json
{"ok":true,"operacao":"desempenho","edital":"…","revisao":287,"total":2,"proximo":null,"dados":[
 {"grupo":"…/lingua-portuguesa","nome":"Língua Portuguesa","questoes_feitas":3,"respostas":4,"acerto":0.3333,"acerto_ultima":0.6667,"amostra_suficiente":false,"segundos":255}, …]}
```

`amostra_suficiente` é falso com menos de 8 questões distintas: não conclua nada de um acerto assim.

Por matéria e por tópico, a questão conta em cada um a que pertence por qualquer ligação dela (uma vez só em cada), como o Edital e a Evolução do app; por semana e por dificuldade, cada resposta conta uma vez. `resumo` e `evolucao` leem as mesmas visões do app (`v_questao_item`, `v_consistencia`, `v_sequencia`; a seção `sequencia` de `evolucao` é a de hoje).

## Os erros

Do último simulado, de uma bateria, de uma matéria ou desde uma data:

```bash
mentoria-agente erros --simulado ultimo
mentoria-agente erros --bateria bateria-lp-crase-reforco --limite 1
```
```json
{"ok":true,"operacao":"erros","edital":"…","revisao":287,"total":2,"proximo":"303a3030…","dados":[
 {"tentativa":1,"questao":"lp-crase-01","numero":1,"resposta":"A","gabarito":"C","dia":"2026-11-19",
  "contexto":"treino","bateria":"bateria-lp-crase-reforco","materia":"…/lingua-portuguesa",
  "topico":"…/crase","rotulo":"Concordância, regência e crase › Crase","dificuldade":"facil","enunciado":"Assinale a alternativa …"}]}
```

## Importar (e as três falhas de uma vez)

`validar` confere sem gravar e deixa um arquivo enxergar o anterior (o edital, depois as questões que o citam); `importar` grava. Vários arquivos, em ordem: edital, materiais, questões, cronograma, observações. `--lote` grava todos numa transação só (ou nenhum); sem ele, cada arquivo tem a sua e a primeira recusa interrompe.

```bash
mentoria-agente validar dados/editais/x.json dados/questoes/q.json
mentoria-agente importar dados/editais/x.json dados/questoes/q.json
```
```json
{"ok":false,"operacao":"importar","erro":{"codigo":"dado_invalido","mensagem":"1 de 1 arquivo(s) recusado(s); nada foi gravado",
 "gravado":false,"arquivos":[{"arquivo":"x.json","ok":false,"mensagem":"extra: campo desconhecido"}],
 "falhas":[{"arquivo":"x.json","caminho":"extra","codigo":"desconhecido","mensagem":"campo desconhecido"},
           {"arquivo":"x.json","caminho":"edital.orgao","codigo":"vazio","mensagem":"o texto está vazio"},
           {"arquivo":"x.json","caminho":"cargo.vagas","codigo":"tipo","mensagem":"precisa ser um texto"}]}}
```

Aceito, o resultado diz o que aconteceu com cada objeto (`novos`, `alterados`, `iguais`, `apagados`, cada um com a contagem e as chaves, até 100). Os códigos de falha (`arquivo`, `formato`, `ausente`, `desconhecido`, `repetido`, `tipo`, `valor`, `faixa`, `tamanho`, `vazio`, `texto`, `regra`, `referencia`, `arquivo_citado`, `passado`, `conflito`, `protegido`, `edital`) estão explicados em [conteudo/README.md](conteudo/README.md#o-que-a-importação-devolve).

## Planejar a semana

Leia o que há (`resumo`, `cronograma --de … --ate …`, `topicos --estado nao_estudado`, `erros`), escreva o JSON de cronograma ([conteudo/plano.md](conteudo/plano.md)), `validar`, `importar` (ou `dia definir plano.json`) e avise o app. Ajustes pequenos não pedem arquivo:

```bash
mentoria-agente bloco mover --data 2026-11-24 --bloco ce-contratos --para 2026-11-26 --posicao 1
mentoria-agente bloco remover --data 2026-11-24 --bloco rev-regencia
mentoria-agente objetivo concluir --data 2026-11-23 --bloco conversa --tarefa discutir --nota "Combinamos revisar 7 e 21 dias"
mentoria-agente topico marcar concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/contratacao-direta --parte 2 --de 3
```

O `bloco mover` e o `remover` leem o dia (o mesmo JSON de `v_crono_dia_json`), mudam e reimportam os dias afetados numa transação; o passado continua registro (o atrasado de um dia que passou, o `bloco mover` retoma no destino). Escrevem como `--autor claude` (ou `codex`). Para mexer em muitos blocos ou dias de uma vez, veja [Replanejar o atraso](#replanejar-o-atraso).

## Replanejar o atraso

O dono perdeu dias, ou o plano ficou para trás. Leia o que ficou e o que vem, decida pelo método ([04 — Acompanhar](../metodologias/04-acompanhar.md) §5) e deixe a parte mecânica com a ferramenta ([conteudo/plano.md](conteudo/plano.md#replanejar-e-realocar)):

```bash
mentoria-agente sql "SELECT data, bloco, titulo, minutos FROM v_atrasado WHERE situacao = 'atrasado'"
mentoria-agente cronograma --de 2026-11-19 --ate 2026-12-20
# a fila anda: o que ficou de 19/11 em diante recomeça hoje (22/11); ensaie primeiro
mentoria-agente cronograma deslocar --de 2026-11-19 --para 2026-11-22 --nota "Dias perdidos em 19 e 20/11" --simular
mentoria-agente cronograma deslocar --de 2026-11-19 --para 2026-11-22 --nota "Dias perdidos em 19 e 20/11"
# o relatório apontou a véspera pesada: o arranjo fino pela referência de cada bloco
mentoria-agente cronograma realocar ajuste.json --simular
mentoria-agente cronograma realocar ajuste.json
mentoria-agente conferir
```

Cada aviso do `relatorio` recebe uma decisão antes de gravar (arrumar, aceitar ou levar ao dono), e no fim nenhum atrasado fica sem decisão. Um bloco só: `bloco mover` (o atrasado de um dia que passou é retomado no destino).

## Sincronizar sem reler tudo

Guarde a `revisao` da última leitura e peça só o que mudou:

```bash
mentoria-agente mudancas --desde 300 --limite 2
```
```json
{"ok":true,"operacao":"mudancas","edital":"…","revisao":315,"total":15,"proximo":"303a3030…","dados":[
 {"id":301,"instante":"2026-11-22 12:34:22","ator":"agente","cargo":"…","dominio":"bateria","chave":"tudo","acao":"atualizar","detalhe":null},
 {"id":302,"instante":"2026-11-22 12:34:22","ator":"agente","cargo":"…","dominio":"simulado","chave":"tudo","acao":"atualizar","detalhe":null}]}
```

O `ator` é `dono` (o que ele fez no app: `marcou`, `respondeu`, `estudou`, `concluiu`…), `agente` (você) ou `app`; o `dominio` diz onde (`edital`, `cronograma`, `material`, `nota`, `questao`, `bateria`, `simulado`, `observacao`, `configuracao`, `pedido`); `--dominio` e `--ator` filtram. Desmarcar um tópico vira um evento, não some: serve de histórico de estudo.

## Análise livre

Quando nenhuma operação serve, uma consulta somente leitura sobre as visões (`esquema --visoes` lista as colunas; as visões e as consultas prontas estão em [analise.md](analise.md)):

```bash
mentoria-agente sql "SELECT materia_nome, count(*) AS topicos FROM v_item WHERE topico GROUP BY 1"
```
```json
{"ok":true,"operacao":"sql","edital":"…","revisao":287,"total":4,"dados":{"colunas":["materia_nome","topicos"],
 "linhas":[["Conhecimentos Específicos",76],["Conhecimentos Gerais",45],["Língua Portuguesa",31],["Raciocínio Lógico",12]],"truncado":false}}
```

Uma instrução `SELECT` por chamada; no máximo 200 linhas (`--maximo`, até 5000), 4 MB de texto e cerca de um segundo de trabalho (passou, é interrompida). Use `(SELECT hoje FROM v_virada)`, nunca `date('now')`, para o dia de estudo.

## Um pedido de edital

O dono adicionou um edital em Configurações e pede a análise pelo botão do pedido (o pedido chega pelo chat, com o número dele). O `tipo` diz qual: `analise_edital` (o edital publicado: o PDF dele e o cargo nos parâmetros) ou `plano_pre_edital` (o objetivo e a previsão da prova nos parâmetros, `objetivo` e `previsao_prova`; o PDF, quando há, é o de um edital anterior, e `arquivo` vem nulo quando não há). No pré-edital, monte um edital por temas a partir do objetivo ([método 01](../metodologias/01-edital-e-etapas.md) §5).

**A entrega é a base do estudo, sem o cronograma** ([método 01](../metodologias/01-edital-e-etapas.md)):

1. **O Edital completo** no módulo Edital: todas as matérias, assuntos e tópicos do conteúdo programático do cargo, na redação e na ordem do PDF, sem resumir nem pular, com a segunda leitura contra ele (01 §1 e §2); o formato e o roteiro em [conteudo/edital.md](conteudo/edital.md).
2. **A ficha de regras** em `memoria/edital.md` e a **ficha do edital** no app ([conteudo/ficha.md](conteudo/ficha.md); 01 §3).
3. **O plano de etapas**: as etapas do estudo com o início e o fim de cada uma, do início dos estudos (o `inicio` dos parâmetros) à véspera da prova, sem buraco, pela capacidade do aluno e pelo tamanho do edital (01 §4). Vai para a Evolução num relatório de observações com a lista `etapas` e a etapa atual em `etapa` ([conteudo/observacoes.md](conteudo/observacoes.md)), e para `memoria/plano.md`, com a conta do tempo e as razões.

O cronograma é o pedido seguinte ("Montar a etapa", abaixo), feito pelo dono no Cronograma. Na mensagem final, diga ao dono o que o edital pede, as etapas com as datas e que o próximo passo é montar a primeira etapa (01 §6).

```bash
mentoria-agente pedidos --estado recebido     # a fila
mentoria-agente pedido 3                      # o tipo, o PDF (arquivo_absoluto) e os parâmetros
mentoria-agente pedido assumir 3 --mensagem "lendo o PDF"
# … o edital (conteudo/edital.md) e a ficha (dados/fichas/<edital>-<cargo>.json), importados;
#   as observações com as etapas e a etapa atual, importadas …
mentoria-agente evolucao --secao plano_etapas # as etapas com as datas, como o app mostra
mentoria-agente conferir --pedido 3           # o que ainda falta na entrega
mentoria-agente pedido concluir 3 --edital concordia-2026/analista-gestao-administrativa
mentoria-agente pedido falhar 3 --mensagem "o PDF não traz o conteúdo programático"
```

Estados: `recebido` > `em_andamento` > `concluido` ou `erro`; o dono pode cancelar (`cancelado`). Depois de `concluido`, o agente não muda mais o pedido. O app só mostra o que está no banco: o `pedido concluir` devolve a [`conferir`](operacoes.md#conferir) da entrega no resultado (o edital sem tópicos, sem a ficha, sem o plano de etapas ou com buraco nele), para uma última olhada; o que faltar, diga ao dono. Se o pedido parar no meio (o limite da sessão, um erro), ele continua `em_andamento`, e o dono pede para continuar pelo mesmo botão: retome pela memória, pelo diário e pela `conferir`, que dizem o que falta.

**Reconfira pela ficha** [edital.md](../fichas/edital.md) antes de concluir: o Edital contra o PDF, nos dois sentidos; o plano de etapas inteiro, com a divisão do método para o horizonte; a conta do tempo do aluno.

## Montar a etapa

O dono pede no Cronograma: "Montar a primeira etapa" (o cronograma vazio), "Montar a próxima etapa" (um dia sem plano depois do último planejado) ou "Completar a etapa" (um dia sem plano no meio). A entrega é o cronograma **só da etapa**: todos os dias dela, do primeiro ao último, pelo plano de etapas ([método 02](../metodologias/02-montar-a-etapa.md)). A etapa seguinte é outro pedido, quando esta acabar: ela usa o desempenho desta ([método 04](../metodologias/04-acompanhar.md) §6).

1. **Leia** o plano de etapas (`evolucao --secao plano_etapas` e `memoria/plano.md`), o Edital, a ficha de regras, o aluno (`memoria/estudante.md` e os parâmetros do pedido de edital) e, da segunda etapa em diante, o desempenho da anterior (02 §1). Sem plano de etapas, defina-o primeiro (01 §4).
2. **Monte os dias** da etapa ([conteudo/plano.md](conteudo/plano.md)): a capacidade real do aluno, as horas de cada matéria pelo peso, o tamanho de cada tópico e as partes, as questões, as revisões e os fixos da etapa (02 §2 a §6). Folga é um dia com `"blocos": []`. O conteúdo dos blocos fica para a preparação de cada dia.
3. **Grave e confira** (02 §8): `validar` e `importar`; a etapa declarada na Evolução, com as datas do plano de etapas atualizadas se mudaram; `conferir` sem `etapa_incompleta` nem `dias_sem_plano`; a memória.

```bash
mentoria-agente evolucao --secao plano_etapas     # a etapa a montar: o início e o fim
mentoria-agente validar dados/cronogramas/concordia-2026-teoria.json
mentoria-agente importar dados/cronogramas/concordia-2026-teoria.json
mentoria-agente conferir                          # etapa_incompleta, dias_sem_plano, tópicos fora do plano
```

**Reconfira pela ficha** [etapa.md](../fichas/etapa.md) antes de dizer que terminou: a etapa inteira, sem buraco; na teórica, todos os tópicos com a primeira passada; nenhum dia acima do tempo do aluno; os blocos do tamanho do método; as questões e as revisões na proporção da etapa. Qualquer "não" volta ao trabalho daquela parte. Depois, conte ao dono, em poucas linhas, o que vem nesta etapa e nesta semana (02 §8).
