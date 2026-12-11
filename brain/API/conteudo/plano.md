# O plano (cronograma)

O plano de cada dia, que a aba Cronograma mostra: blocos de estudo, de questões, de revisão ou de simulado, com os tópicos do edital, os materiais e as baterias. Quem planeja são vocês; o dono estuda e responde, e cada bloco conclui sozinho quando os itens dele terminam. Grave um arquivo `concurseiro-cronograma` com `importar` ou `dia definir`, ajuste blocos com `bloco mover` e `bloco remover`, traga o dia seguinte para hoje com `dia antecipar` e replaneje com `cronograma deslocar` (a fila anda) e `cronograma realocar` (o arranjo livre, pela referência de cada bloco) ([../operacoes.md](../operacoes.md#cronograma); [Replanejar e realocar](#replanejar-e-realocar)). Os planos reais ficam em `dados/cronogramas/<chave-do-plano>.json`.

O porquê está no método: [02 — Montar a etapa](../../metodologias/02-montar-a-etapa.md), [03 — Preparar o dia](../../metodologias/03-preparar-o-dia.md) e [04 — Acompanhar](../../metodologias/04-acompanhar.md) (replanejar, passar de etapa). O cronograma é montado uma etapa por vez, pelo plano de etapas da Evolução ([01 — Edital e etapas](../../metodologias/01-edital-e-etapas.md) §4; [observacoes.md](observacoes.md#o-plano-de-etapas)).

## Planejar e preparar

O trabalho tem duas etapas:

1. **O plano:** os dias, os blocos e os tópicos de uma etapa inteira, montado com antecedência a partir do edital e do plano de etapas. O estudo vai em blocos de `teoria` ou `leitura` (de uma matéria só), a prática em blocos de `questoes`, a recuperação em `revisao`, a prova inteira em `simulado`; o `outro` é para o que não é estudo (um objetivo do agente, uma conversa). O plano não cria o conteúdo dos blocos: eles ficam aguardando a preparação.
2. **A preparação:** o conteúdo de cada bloco, feito perto do dia, com o andamento do dono à vista: os materiais, as baterias, as notas e o simulado nascem aqui, do conteúdo do edital e no formato da banca.

A preparação depende do tipo do bloco:

- **Teoria e leitura:** os materiais (`"materiais"`) e a bateria de questões (`"baterias"`).
- **Questões:** a bateria.
- **Revisão:** as notas dos tópicos (importadas como notas; o bloco as acha pelos tópicos).
- **Simulado:** o simulado (`"simulado"`).
- **Discursiva** (o bloco de escrita): as discursivas (`"discursivas"`): curtas, discursivas, redação ou peça, que o dono escreve na folha do app e você corrige depois.

Qualquer bloco pode levar discursivas além disso: as curtas da teoria do dia, por exemplo, numa lista `"discursivas"` ao lado da bateria.

Nada se marca no plano. Enquanto o tipo espera um conteúdo e ele não chegou, o app mostra o bloco (de hoje em diante) **em cinza**, com uma caixa tracejada para cada seção que falta ("Aguardando a preparação dos materiais de estudo"). Com tudo ligado, o bloco ganha a cor, e o dia passa a ser "preparado pelo agente". O passado é registro: nada nele aguarda.

O pedido de preparar chega pelo chat, com a origem `sugestao`. O app o oferece quando o dono abre um dia que falta preparar (o botão do assistente chama atenção, e o pedido espera o clique nele) e pelo botão "Preparar o dia". O pedido lista bloco a bloco o que falta, com a chave do bloco. Para atender:

- faça o conteúdo pelo método ([conteudo/materiais.md](materiais.md), [conteudo/questoes.md](questoes.md), [conteudo/notas.md](notas.md), [conteudo/discursivas.md](discursivas.md));
- importe-o;
- ligue cada conteúdo ao bloco: `dia definir` com o dia inteiro, ou o arquivo do cronograma com o dia, mantendo os blocos e as chaves.

## Antecipar o dia

O dono terminou o plano de hoje e quer estudar o dia seguinte já hoje. Na página de amanhã, com hoje sem nada pendente, o app oferece o botão "Antecipar o dia"; o pedido chega pelo chat (origem `sugestao`) com o dia e os blocos. O botão traz o dia inteiro: se o dono quiser só uma parte, ele combina com você no chat, e você move o que for com `bloco mover`.

Para atender:

1. **Traga o dia:** `mentoria-agente dia antecipar --data <amanhã>` ([../operacoes.md](../operacoes.md#dia-antecipar)). Os blocos vão para o fim de hoje, sem horário; o que o dono já concluiu adiantado fica no dia dele; amanhã fica sem plano (ou só com os concluídos). A chave que hoje já tem (a revisão de cada dia) chega com um sufixo (`rev-ce-2`). Faça isto primeiro: o dono está esperando para estudar.
2. **Prepare o que faltar:** se o pedido diz que amanhã aguardava preparação, faça o conteúdo e ligue-o aos blocos, agora no dia de hoje (como em [Planejar e preparar](#planejar-e-preparar)).
3. **Replaneje de amanhã em diante**, sem deslocar a fila inteira por reflexo ([04 — Acompanhar](../../metodologias/04-acompanhar.md) §5):
   - **o que tem data certa fica no dia dele:** o simulado no dia escolhido para a prova (o domingo, por exemplo), a correção que espera uma resposta, um compromisso combinado com o dono;
   - **as revisões espaçadas contam do estudo:** o conteúdo antecipado foi estudado um dia antes, então as revisões dele também vêm um dia antes; uma revisão de outro conteúdo não avança só para encher um dia;
   - **o resto avança, quando cabe:** o conteúdo novo dos dias seguintes sobe um dia, respeitando o tempo que o dono tem em cada dia da semana (a adesão por dia, os dias marcados);
   - **o dia que sobra** (no fim, ou um que abriu no meio) vira o que o andamento pede: revisão, questões do que está fraco ou folga. Adiantar não é aumentar a carga da semana para sempre.

   A fila volta com `cronograma deslocar --de <depois de amanhã> --para <amanhã>` (amanhã ficou sem plano e recebe o dia seguinte, e assim por diante: as revisões andam junto, e o que tem data certa fica); o arranjo fino, com `cronograma realocar` ([Replanejar e realocar](#replanejar-e-realocar)). Ensaie com `--simular` antes de gravar. Para escrever um dia inteiro à mão, `dia definir` a partir dos dias lidos agora (`v_crono_dia_json`), nunca de memória.
4. **Conte ao dono** no chat, em poucas linhas, o que veio para hoje e o que mudou nos próximos dias, e registre a decisão na memória ([brain/memoria/](../../memoria/README.md)).

## Replanejar e realocar

Quando o plano sai do lugar (dias perdidos, um atraso grande, uma folga a mais, uma viagem, um dia pesado demais), a ferramenta faz a parte mecânica numa transação, e você decide. O método manda ([04 — Acompanhar](../../metodologias/04-acompanhar.md) §5): a fila continua de onde parou, sem empilhar o atraso num dia; o que tem data certa fica; atraso se corta em profundidade, nunca em tópico; e, se as horas que faltam passam uns 30% da capacidade, a conversa com o dono vem antes.

1. **Leia o que ficou para trás e o que vem.** Os atrasados sem decisão (`sql "SELECT data, bloco, titulo, minutos FROM v_atrasado WHERE situacao = 'atrasado'"`), os dias seguintes (`cronograma --de <o primeiro atrasado> --ate <o fim da etapa>`) e o plano de etapas (`evolucao --secao plano_etapas`).
2. **Escolha a operação** ([../operacoes.md](../operacoes.md#cronograma-deslocar)):
   - **a fila inteira anda** (o dia perdido, a folga a mais, a viagem): `cronograma deslocar --de <o primeiro dia que ficou para trás> --para <o dia em que o estudo recomeça>`. Os atrasados do passado são retomados, os dias de hoje em diante andam, e a fila termina mais tarde, em dias novos;
   - **a fila volta** (depois de "Antecipar o dia", ou de tirar um dia): `cronograma deslocar --de <o dia seguinte ao livre> --para <o dia sem plano>`;
   - **qualquer outro arranjo** (espalhar os atrasados, aliviar um dia, trocar dias, juntar o mesmo assunto num bloco só, tirar, descartar): `cronograma realocar`, com os blocos de cada dia pela referência `"AAAA-MM-DD/chave"`;
   - **um bloco só:** `bloco mover` (o atrasado de um dia que passou é retomado no destino).

   Combine as duas: desloque a fila e depois acerte com `cronograma realocar` os dias que o relatório apontou (a véspera que ficou pesada, o dia de trabalho, a revisão longe do estudo).
3. **Ensaie com `--simular`** e leia o `relatorio`. Cada aviso pede uma decisão antes de gravar: arrumar (outra realocação), aceitar (o dono tem o tempo naquele dia) ou levar ao dono.
4. **Grave** (a mesma chamada, sem `--simular`) e **confira**: `conferir` (a etapa sem buraco e os tópicos no plano), `conferir --dia` nos próximos dias (cada bloco leva o conteúdo junto; o que ainda não foi preparado continua aguardando, agora no dia novo) e nenhum atrasado sem decisão (`relatorio.atrasados`).
5. **Reescreva o que tem data no texto:** o título e a nota do dia ficam com a data (a véspera, a volta ao trabalho) e o aviso `nota` aponta os dias que mudaram; as notas dos blocos que citam datas ("estudado em 05/12") andam com o bloco e não mudam sozinhas.
6. **Se o fim da etapa mudou**, regrave o plano de etapas ([observacoes.md](observacoes.md#o-plano-de-etapas)). **Conte ao dono** em duas ou três linhas (o que mudou, o que ficou de fora, o que se espera dele) e registre a decisão na memória ([brain/memoria/](../../memoria/README.md)).

**O que a ferramenta garante:** o passado continua registro (o atrasado retomado fica no dia dele, com a situação `replanejado` e o destino), o bloco com progresso não sai do dia dele, nenhum bloco de um dia reescrito fica sem lugar, e tudo entra numa transação ou nada entra. Os blocos vão inteiros, com os materiais, as baterias, as discursivas e os objetivos; o objetivo com contador de um atrasado retomado recomeça do zero no bloco novo.

**O que o dono vê:** o plano refeito não deixa rastro nos dias de antes. Na tela, o bloco retomado noutro dia ou descartado, sem estudo registrado nele, sai do dia dele (não aparece nem conta no andamento do dia), e o dia que fica sem nenhum vira o dia sem plano. A nota de um dia que passou e teve blocos superados também sai da tela (ela falava do plano antigo); a de hoje fica: se o plano de hoje mudou, reescreva a nota do dia. O registro continua no banco para você: a `situacao` e o `destino` em `dia` e `v_atrasado`. O bloco decidido com estudo registrado no dia dele continua na tela, com o selo "Retomado …" ou "Descartado".

**O relatório** (no resultado das duas operações e do `bloco mover` de um atrasado):

| Campo | O que diz |
|---|---|
| `dias` | cada dia reescrito: os minutos de agora, os de antes (`null`: o dia não tinha plano) e os blocos, cada um com de onde veio (`de`: a referência do bloco que mudou de dia, a lista dos juntados, `"novo"`, ou `null` no que ficou) |
| `vagos` | os dias que ficaram vazios e viraram folga |
| `novos` | os dias que não tinham plano |
| `fim` | o último dia com blocos, antes e depois |
| `etapa` | a etapa do primeiro dia reescrito e o fim dela, pelo plano de etapas (`null` sem ele) |
| `renomeados` | os blocos que chegaram com a chave trocada (`chave`, `era`, `de`) |
| `atrasados` | os atrasados de dias que passaram que ainda esperam uma decisão: quantos, os minutos e a lista |
| `avisos` | o que conferir, cada um com o `tipo`, a `data` e a `mensagem`: `carga` (um dia passou mais de 10% dos minutos que tinha, ou uma folga ganhou blocos: confira o tempo do dono naquela data), `etapa` (dias novos depois do fim da etapa), `revisao_antes` (uma revisão sem o estudo do tópico antes dela), `revisao_longe` (a primeira revisão mais de 3 dias depois do estudo, pelo dia em que ele foi feito: [05](../../metodologias/05-referencias.md) §3), `nota` (um dia que mudou e tem título ou nota), `chave`, `principal` e `atrasados` |

Os avisos informam, não travam: a decisão é sua, com o dono.

## Como montar um bom plano

- Divida o tempo pelo peso na prova (`v_andamento_materia.pct_peso`) e corrija pelo que falta e pelo que está atrasado, não por igual entre as matérias.
- Ligue cada bloco ao **item mais estreito** que ele cobre. Ligar uma matéria inteira só faz sentido em bateria de questões misturadas (reta final); essa ligação conta para a matéria, não para os tópicos (`v_nunca_planejado` continua vendo os tópicos que nenhum bloco cobriu). Simulado e correção não se ligam ao edital: cobrem a prova toda.
- Durações: calibre pelo que o dono leva de verdade (a consulta "Calibração" de [../analise.md](../analise.md#consultas-de-exemplo)) e pela adesão por dia da semana (quanto ele estuda de fato em cada dia).
- Revisão espaçada: o intervalo de cada tópico sai do último contato, do resultado da última recuperação e do tempo até a prova ([05 — Referências](../../metodologias/05-referencias.md) §3); as datas estão em `v_topico` (`primeiro_estudo`, `ultima_revisao`, `revisoes`). A consulta "Fila de revisão espaçada" de [../analise.md](../analise.md#consultas-de-exemplo) conta 1, 7 e 30 dias do primeiro estudo: serve só de lembrete.
- Densidade: cada tópico é medido antes de entrar no plano, e o que não cabe num bloco vai em partes ([02 — Montar a etapa](../../metodologias/02-montar-a-etapa.md) §4).
- Dias perdidos: leia `v_atrasado`, replaneje com `origem` o que importa e descarte o resto com o motivo; não empilhe tudo no dia seguinte ([Replanejar e realocar](#replanejar-e-realocar)).

## Voltas e versão 2

Escreva os novos cronogramas com `"versao": 2`. Cada estudo inteiro de um tópico é uma **volta**; estudar de novo é outra volta, não revisão. Cada volta pode ser dividida em partes.

Em todo bloco de `teoria` ou `leitura`, cada tópico sem subitens citado em `edital` precisa de uma entrada em `partes`: `{"item": "<chave>", "parte": 1, "de": 1}` para o tópico inteiro, ou a parte e o total. `volta` é opcional, de 1 a 20 (padrão: 1). Um assunto citado cobre seus tópicos inteiros; para dividi-los em partes, cite cada tópico.

A mesma volta e parte de um tópico em dois blocos de estudo é recusada. Há três saídas, conforme o trabalho: dividir em partes diferentes, citar a `origem` para retomar o estudo anterior, ou usar `"volta": 2` para estudar de novo. Retomadas, inclusive em cadeia, e blocos descartados ficam fora dessa recusa. Questões, revisão e simulado não dão voltas de estudo.

A versão 1 continua aceita: nela, `partes` é opcional e o estudo repetido não tem essa recusa. As operações internas de movimentação e antecipação continuam escrevendo a versão 1, preservando as partes e voltas existentes.

## O arquivo

O cronograma, em resumo (todos os campos, os limites e as mensagens estão em [O formato](#o-formato), abaixo):

```json
{
  "formato": "concurseiro-cronograma",
  "versao": 2,
  "plano": { "chave": "semana-2026-11-23", "autor": "claude", "escrito_em": "2026-11-22 21:00:00",
             "nota": "Crase teve 6 erros em 20 questões na quinta: volta como adicional na segunda." },
  "dias": [
    { "data": "2026-11-23",
      "blocos": [
        { "chave": "ce-contratos", "tipo": "teoria", "titulo": "Alteração e extinção dos contratos",
          "minutos": 75, "principal": true,
          "edital": ["concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/contratos/alteracao",
                     "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/contratos/extincao"],
          "partes": [
            {"item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/contratos/alteracao", "parte": 1, "de": 1},
            {"item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/contratos/extincao", "parte": 1, "de": 1}],
          "objetivo": ["Saber os limites de acréscimo e supressão"],
          "tarefas": [
            { "chave": "duvidas", "texto": "Tirar as dúvidas de alteração e extinção", "conclui": "agente" } ] },
        { "chave": "rl-regra-de-tres", "tipo": "questoes", "titulo": "Regra de três composta", "minutos": 40,
          "edital": ["concordia-2026/analista-gestao-administrativa/raciocinio-logico/aritmetica/regra-de-tres"],
          "origem": ["2026-11-20/rl-regra-de-tres"] },
        { "chave": "rev-7", "tipo": "revisao", "titulo": "Revisão de uma semana", "minutos": 30,
          "edital": ["concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/licitacao/modalidades",
                     "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/concordancia/nominal"],
          "tarefas": [
            { "chave": "modalidades", "texto": "Quadro das modalidades de memória",
              "item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/licitacao/modalidades" },
            { "chave": "concordancia", "texto": "Reescrever de memória as regras de concordância nominal",
              "item": "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/concordancia/nominal" } ] },
        { "chave": "rev-crase", "tipo": "revisao", "titulo": "Erros de crase", "minutos": 15, "adicional": true,
          "edital": ["concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase"] } ] },
    { "data": "2026-11-29", "blocos": [] },
    { "data": "2026-11-30", "apagar": true }
  ],
  "descartar": [
    { "data": "2026-11-20", "bloco": "lp-pontuacao", "motivo": "Vírgula caiu no simulado de sábado: 4 de 4 certas." }
  ]
}
```

- **Cada dia do arquivo substitui o dia inteiro** no banco (blocos, tarefas, ligações ao edital, origens). Dias fora do arquivo não mudam. Um dia igual ao que já está não muda (nem o autor). O conteúdo que sai fica guardado em `crono_dia_versao`.
- **Acrescentar a um dia que já tem plano** (uma revisão num dia do rodízio, o simulado num sábado que já tem revisões): leia o dia como arquivo, acrescente e importe o dia inteiro.

  ```sql
  SELECT json FROM v_crono_dia_json WHERE data = '2026-11-21';
  ```

  Importar o que ela devolve, sem mudar nada, dá "igual". Nunca reescreva um dia de memória: o `escrito_em` do plano é o instante em que você leu o dia, e um dia importado depois dele é recusado (`conflito`: leia o dia de novo e refaça o arquivo); com um `escrito_em` posterior e sem ler o dia, o que outro arquivo pôs nele some.
- `"blocos": []` é folga planejada. `"apagar": true` tira o dia do plano (volta a "sem plano").
- **Mover um dia:** no mesmo arquivo, apague o dia antigo e escreva o novo. Só funciona se o dia antigo ainda não passou e não tem progresso.
- **Replanejar hoje com algo já feito:** mantenha os blocos e tarefas com progresso, com as mesmas chaves, o mesmo tipo e os mesmos itens do edital (pode mudar o texto, a meta, os minutos); uma tarefa com progresso continua com a mesma unidade, o mesmo `item` e o mesmo `conclui`. Mude o resto à vontade. Um dia que já passou não se reescreve nem se apaga (o plano dele é registro): replaneje o que ficou para hoje ou depois.
- **O que ficou para trás** (`v_atrasado`, situação `atrasado`) recebe uma decisão:
  - **replanejar:** um bloco novo, hoje ou depois, com `"origem": ["AAAA-MM-DD/chave"]` apontando o bloco que ele retoma (um bloco pode retomar vários). `bloco mover`, `cronograma deslocar` e `cronograma realocar` fazem isso pela referência do atrasado ([Replanejar e realocar](#replanejar-e-realocar)). Começado e não terminado (a leitura parou em 14 de 20 páginas)? O bloco antigo fica no dia dele, como registro; o novo leva só o que falta (meta 6 páginas). A situação do antigo passa a `replanejado`, com o destino;
  - **descartar:** `"descartar": [{ "data", "bloco", "motivo" }]` no arquivo, para o bloco de hoje ou de um dia passado que não vai ser feito. O passado não muda; a decisão fica registrada e o bloco sai da conta de atrasos.
- **Atividade adicional** (`"adicional": true`): **a tela do Cronograma não a mostra** (o plano são os blocos); o formato aceita o campo e as visões a contam à parte, fora do progresso do dia e nunca como atraso. Leva leva `tipo`, `titulo` (até 48), `minutos`, `edital`, `origem` e no máximo uma tarefa, que é uma meta com unidade (sem tarefa, o próprio cartão é a caixa de marcar). Horário, nota e objetivo não aparecem nele e são recusados.
- **Materiais e baterias no bloco.** `"materiais": ["<chave de material>", ...]` (até 6, na ordem em que o bloco os mostra) e `"baterias": ["<chave de bateria>", ...]` (até 6) ligam o bloco ao que o dono estuda e às questões que resolve: a tela mostra os materiais (com o "Estudado" da aba Materiais) e cada bateria num cartão (feitas, tempo gasto, acertos; o selo "Bateria concluída" quando todas terminam). **Quando o bloco junta vários tópicos, faça uma bateria por grupo** (uma de concordância, outra de regência), na ordem em que o dono deve resolvê-las: a primeira por fazer ganha o botão cheio. `"bateria": "<chave>"` (uma só) continua valendo, mas não junto com `"baterias"`. Importe os materiais e as baterias **antes** do cronograma (a importação confere que existem). Os materiais e as baterias medem o estudo; os **objetivos** (`"tarefas"`, abaixo) dizem o que mais o bloco pede.
- **Discursivas no bloco.** `"discursivas": ["<chave de discursiva>", ...]` (até 6, validadas e vivas; importe as discursivas antes) põe a seção "Discursivas" no bloco: cada uma num cartão com o tipo, o estado da última resposta (sem resposta, aguardando correção, certa, a nota) e o botão que abre a folha (Escrever, ou Responder na curta; o primeiro por fazer fica cheio). O dono escreve, envia, e a página volta ao Cronograma. Use o tipo de bloco `discursiva` para a escrita longa (uma redação ou uma peça com os minutos da prova, 60 a 90) e ponha as curtas na teoria do mesmo assunto. As respostas esperando você aparecem em `respostas --pendentes`; o `dia` lista as discursivas de cada bloco com a última resposta.
- **Simulado e revisão.** Um dia de simulado leva um bloco de tipo `simulado` com `"simulado": "<chave>"` (um simulado vivo; importe as questões antes): a tela mostra o simulado ("Acessar simulado") e, depois da entrega, a revisão dele (a correção da última sessão). Um bloco de tipo `revisao` lista em `edital` os tópicos a revisar (com progresso, o bloco não troca de tópicos: a importação recusa) e as **notas desses tópicos aparecem sozinhas** como "Notas de revisão" (as vivas ligadas ao tópico ou a um assunto acima dele; escreva as notas antes, `v_revisao_item.notas` mostra o que há). Um bloco de **estudo** agrupa os tópicos de **uma só matéria**, com o título igual ao nome da matéria ou ao assunto: a tela nova mostra "N tópicos" e a cor da matéria.
- **O estudo em partes**. Um tópico fundo demais para um bloco vai em partes, uma por bloco, em dias diferentes: o bloco cita o tópico em `edital`, como sempre, e diz a parte em `"partes": [{"item": "<chave do tópico>", "parte": 2, "de": 5}]` (uma por tópico do bloco; `parte` de 1 a `de`, `de` de 1 a 20; só tópicos, itens sem subitens: um assunto inteiro se divide pelos tópicos dele). Na versão 1, o tópico sem entrada em `partes` é estudado inteiro. Na versão 2, todo tópico de estudo exige a entrada, inclusive `parte: 1, de: 1`. A tela mostra "Parte 2 de 5" ao lado do tópico no bloco (e "1 tópico, parte 2 de 5" no cabeçalho do bloco de um tópico só). O título do bloco diz o recorte ("Lei 14.133: arts. 1 a 30"), e a nota, o que fica para a parte seguinte. **O bloco concluído dá a parte por estudada** (o de teoria ou de leitura, como todo bloco de estudo marca os tópicos dele); com todas, o tópico fica estudado, e no Edital o meio do caminho aparece como "Em progresso · 2/5". A parte estudada fora do plano, você marca com `topico marcar CHAVE --parte 2 --de 5` ([../operacoes.md](../operacoes.md#topico-marcar)). Divida em 2 a 5 partes, com recortes que fechem um sentido (um capítulo da lei, um grupo de regras), e mantenha o mesmo total em todos os blocos do tópico: refazer em outro número de partes leva as já marcadas para o total novo (vale o total do bloco de teoria ou leitura mais recente do tópico).
- **A conclusão do bloco é automática** (não há marcador manual). Os **itens** do bloco são os materiais, as baterias, as discursivas, o simulado, as notas de revisão e os objetivos dele, e o bloco conclui sozinho, na hora em que o último termina: o objetivo feito (abaixo), o material marcado como estudado, a bateria com todas as questões respondidas (e as discursivas dela feitas: a curta respondida, a longa corrigida), a discursiva **corrigida** por você (a curta respondida já conta, certa ou errada: o app a confere), o simulado entregue, a nota de revisão revisada no dia do bloco ou depois. Um item que volta (um material desmarcado) reabre o bloco. Por isso:
  - **todo bloco leva itens** que digam o que é fazê-lo (os materiais e a bateria da teoria; a bateria das questões; as notas da revisão; o simulado). O `dia` mostra o andamento (`itens`, `itens_feitos`, `itens_aguardando`, `itens_agente`) e quem concluiu (`concluido_por`).
  - **as discursivas só concluem com a sua correção.** Com tudo feito e as discursivas esperando, o bloco fica "Aguardando correção" (`situacao` `aguardando_correcao`: não é atraso); corrija em `respostas --pendentes` e o bloco conclui com a correção.
  - **o objetivo do agente só conclui por você.** Com tudo o mais feito (ou esperando a correção) e um objetivo seu por fazer, o bloco fica "Aguardando o agente" (`situacao` `aguardando_agente`, `itens_agente` > 0: não é atraso); faça a sua parte e conclua o objetivo.
  - **o bloco sem itens** (uma conversa no chat, a correção de um simulado feita juntos) só conclui por você, depois de o dono contar que fez: `bloco concluir --nota "o que foi feito"` ([../operacoes.md](../operacoes.md#bloco-concluir)), e `bloco reabrir` desfaz. A operação recusa o bloco com itens.

### Objetivos

Os objetivos (`"tarefas"`) são o que o bloco pede além dos itens do plano, do jeito que o estudo pede, e **contam na conclusão do bloco** como os outros itens. A seção Objetivos fecha o bloco aberto, uma linha por objetivo: o `texto` (até 120) e a `descricao` (até 300) inteiros. O `icone` e a `cor` do formato não aparecem nesta seção (o símbolo diz quem conclui; a cor, o estado): não gaste tempo com eles.

**Use pouco**. O bloco já se mede pelos itens, e quase sempre o que você pensou em pôr como objetivo é um item:
- **nunca um contador de questões** (`"unidade": "questoes"`, "Questões da FEPESE 0 de 15"): questão se resolve no app, na bateria ligada ao bloco (`"baterias"`), que confere as respostas e alimenta o desempenho, os erros e as revisões. Um número que o dono soma à mão não diz nada ao próximo agente. Faltam questões do assunto? Escreva-as ([questoes.md](questoes.md)) e ligue a bateria;
- **nunca um objetivo de ler ou assistir** ("Ler os arts. 89 a 123 da Lei 14.133", "Assistir à aula"): é o material do bloco (`"materiais"`; a lei é um material de legislação, e o trecho vai na descrição dele ou na nota do bloco);
- **nunca a repetição do que o bloco já diz**: o `objetivo` (o que saber ao fim) é texto, não caixa.

Sobra pouco, e é para isso que os objetivos existem. Três jeitos, do mais útil ao mais raro:
- **o objetivo do agente** (`"conclui": "agente"`, sem meta): **só você** o conclui, depois de fazer a parte que é sua — uma conversa com o dono sobre os erros dele, a análise da evolução, um ajuste do plano. A tela mostra "Aguardando o agente" e o botão do pedido, que abre o chat com o pedido pronto; o dono confere e envia. O pedido é **genérico ou sob medida, a seu critério**:
  - **genérico** (só o `texto` e, se quiser, a `descricao`): o app manda o bloco, o dia, o objetivo com a descrição e como concluir, e quem atender decide como fazer, pelo método do brain. Basta quando o texto já diz o que fazer ("Conversar sobre o ritmo das revisões").
  - **sob medida** (`"pedido"`, até 2000, com quebras de linha): você escreve agora o que o agente vai receber quando o dono pedir. Escreva para quem atende, que pode ser outra sessão, sem a sua memória: o porquê, com o dado que motivou ("6 erros em 20 de crase na quinta"), o que olhar (as operações e os recortes), como conduzir com o dono, o que entregar e onde registrar (uma observação da Evolução, uma nota, o plano, a memória do brain). O app põe antes o contexto (o bloco, o dia, o objetivo) e depois o lembrete de concluir: não os repita.
  - **o botão** (`"acao"`, até 32): o nome dele no lugar de "Pedir ao agente", um verbo no infinitivo que diz o que acontece no clique ("Começar a revisão", "Pedir a análise da semana", "Tirar as dúvidas"). Vale nos dois jeitos.

  Usos que costumam valer um objetivo do agente (num bloco do assunto, ou num bloco `outro` só dele): a **revisão com o dono** (você pergunta, ele responde, você corrige; o que ele errou vai para a memória), a **análise de desempenho** de uma matéria (`desempenho`, `erros`; um ou dois ajustes no plano), a **análise da semana** no fim dela (as horas, os blocos atrasados, o ritmo até a prova; as observações da Evolução e o plano da semana seguinte), **tirar as dúvidas** de um assunto (o dono traz, você explica; uma nota, se valer) e a **correção de um simulado** junto com ele. Um pedido sob medida da análise da semana:

  ```json
  { "chave": "analise-semana", "texto": "Analisar a semana com você", "conclui": "agente",
    "acao": "Pedir a análise da semana",
    "pedido": "Analise a semana que termina hoje: desempenho --por materia --de (a segunda) e --por semana, e os dias da semana no cronograma (os blocos atrasados e os que ficaram pela metade).\nDiga ao dono, em poucas linhas, o que melhorou e o que preocupa, com os números.\nCombine com ele um ou dois ajustes para a semana que vem; aplique-os no plano e registre a análise numa observação da Evolução." }
  ```

  Para concluir, use `objetivo concluir` ([../operacoes.md](../operacoes.md#objetivo-concluir)) ou importe um arquivo `concurseiro-conclusoes` ([o formato](#o-formato-das-conclusões): `formato`, `versao` 1, `autor` e a lista `conclusoes`), com, em cada item, a `data`, o `bloco`, a `tarefa` (a chave do objetivo), `"concluida": true`, o instante (`"em"`) e a `nota`: **o aviso ao dono**, que aparece sob o objetivo como uma anotação sua. Até 1000, em markdown: uma frase do que vocês fizeram, os achados em lista curta, com os números em negrito, e onde ficou registrado ("Analisamos a semana: **7,1 h** e 3 blocos atrasados.\n\n- Crase segue fraca: 56%\n- ...\n\nO plano desta semana já tem os ajustes."). Curto a médio: o detalhe vai para a observação da Evolução, a nota ou a memória, não para o aviso; `"concluida": false` reabre e não leva `em` nem `nota`. O dono não o marca, e você não marca os dele.

- **a caixa do dono**, raramente: um produto do estudo que nenhum item mede, e que ele marca na tela ("Montar o quadro dos casos facultativos de crase", "Escrever um resumo de cinco linhas sobre senhas fortes"); um por bloco, no máximo;
- **a meta do dono** (`"meta"` e `"unidade"`), mais raro ainda: ele conta com − e + o que o app não conta ("12 cartões de crase", "10 páginas da apostila de Concórdia" quando a apostila não é um material); o objetivo está feito quando chega à meta. Nunca questões (acima).

Um bloco só de objetivos (tipo `outro`) serve para o que não é estudo: "Conversa sobre a evolução", "Montar o caderno de erros". As caixas de marcar (as do dono e as do agente) vêm antes das metas (a importação recusa o contrário). `"item"` liga a tarefa a um dos itens do bloco: numa revisão de três tópicos com uma caixa por tópico, cada caixa marcada conta como revisão daquele tópico, mesmo que o bloco não seja concluído. Um objetivo concluído continua no bloco, com a mesma chave e do mesmo jeito (a importação recusa trocar quem conclui).

## Textos

O dono lê cada texto na tela, todo dia. Escreva pouco e com informação.

| Campo | Limite | O que escrever |
|---|---|---|
| título do dia | 48, opcional | só quando o dia tem um tema ou intenção: "Simulado", "Dia leve", "Reta final da licitação". Nunca a lista dos blocos nem o título do bloco principal; sem tema, sem título |
| nota do dia | 1500, markdown | por que o dia é assim, quando não é óbvio. É markdown (o dialeto das notas: negrito, listas, uma tabela, um gráfico pequeno), acima dos blocos; até 6 linhas aparece inteira, mais que isso o dono vê 3 linhas e "Ler tudo". Prefira 1 a 2 linhas |
| título do bloco | 60, obrigatório (48 na adicional) | o recorte de hoje: "Dispensa e inexigibilidade", "Simulado no formato da prova". Se o bloco é um tópico inteiro, o nome do tópico serve. Nada de "Estudo de...", "Revisão importante" |
| nota do bloco | 1500, markdown | por que este bloco hoje, de preferência com o dado que motivou: "6 erros em 20 questões de crase na quinta". Markdown, no começo do bloco aberto, antes das seções, como a nota do dia (6 linhas inteiras; mais, a prévia de 3 e "Ler tudo"; a tabela e o gráfico só aparecem no "Ler tudo"). Uma lista de tarefas (`- [ ]`) aqui não vira caixa: o que o dono marca são os **Objetivos** |
| objetivo | linhas de 160 | quando o bloco está pronto: "Saber os limites de valor da dispensa" |
| tarefa | 120; prefira uma linha | o que nenhum item mede, raramente (veja **Objetivos**): "Montar o quadro dos casos facultativos de crase" |
| nota do plano | 2000 | o raciocínio, para o próximo agente (o dono não vê na tela) |

`principal` marca o bloco que não pode cair se o dia apertar (um por dia, nunca adicional). É informação para o próximo agente replanejar: **o app não a mostra ao dono** (não vira selo na tela). Use só quando for verdade: um principal em todo dia deixa de dizer alguma coisa.

## O formato

As regras de todos os formatos estão no [README](README.md#regras-de-todos-os-formatos); neste, `[]` num campo opcional também é o mesmo que ausente, e os textos de uma linha não aceitam U+2028 nem U+2029. O esqueleto com todos os campos:

```json
{
  "formato": "concurseiro-cronograma",
  "versao": 2,
  "plano": { "chave": "...", "autor": "claude", "escrito_em": "AAAA-MM-DD HH:MM:SS", "nota": "..." },
  "dias": [
    { "data": "AAAA-MM-DD", "titulo": "...", "nota": "...",
      "blocos": [
        { "chave": "...", "tipo": "teoria", "titulo": "...", "inicio": "HH:MM", "minutos": 75,
          "principal": true, "adicional": false, "nota": "...",
          "edital": ["<edital>/<cargo>/<matéria>/.../<item>"],
          "partes": [ { "item": "<um tópico da lista edital>", "parte": 2, "de": 5 } ],
          "origem": ["AAAA-MM-DD/chave-do-bloco"],
          "objetivo": ["..."],
          "tarefas": [ { "chave": "...", "texto": "...", "descricao": "...", "icone": "chart-line", "cor": "azul" },
                       { "chave": "...", "texto": "...", "conclui": "agente" },
                       { "chave": "...", "texto": "...", "conclui": "agente", "acao": "Começar a análise",
                         "pedido": "O que o agente faz quando o dono pedir..." },
                       { "chave": "...", "texto": "...", "meta": 12, "unidade": "cartoes", "item": "<chave do edital>" } ] } ] },
    { "data": "AAAA-MM-DD", "blocos": [] },
    { "data": "AAAA-MM-DD", "apagar": true }
  ],
  "descartar": [ { "data": "AAAA-MM-DD", "bloco": "chave", "motivo": "..." } ]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato` | sim | texto | `"concurseiro-cronograma"` |
| `versao` | sim | inteiro | `2` para novos planos; `1` continua aceita |
| `plano.chave` | sim | chave | diz o que o arquivo é; pode repetir entre importações |
| `plano.autor` | sim | texto | `claude`, `codex`, `gemini` ou `dono` |
| `plano.escrito_em` | sim | data e hora | `AAAA-MM-DD HH:MM:SS`, hora local; quando o autor leu o banco; não depois da importação |
| `plano.nota` | não | texto | até 2000: o raciocínio do planejador |
| `dias` | sim | lista | 1 a 400; data única no arquivo |
| `dias[i].data` | sim | data | existe no calendário, de 1900 a 2999 |
| `dias[i].apagar` | não | `true` | o dia volta a "sem plano"; o objeto leva só `data` e `apagar` |
| `dias[i].titulo` | não | texto | até 48: o tema do dia, quando há |
| `dias[i].nota` | não | markdown | até 1500 (o dialeto das notas; a quebra de linha e a tabulação valem): acima dos blocos, 6 linhas inteiras, mais que isso (ou com tabela, gráfico, imagem, código, título) a prévia de 3 e o "Ler tudo" |
| `dias[i].blocos` | sim, sem `apagar` | lista | `[]` = folga; quantos blocos o dia pede (o teto técnico é 100); chave de bloco única no dia; soma de `minutos` até 960 |
| `...blocos[j].chave` | sim | chave | |
| `...blocos[j].tipo` | sim | texto | uma chave de `crono_tipo` |
| `...blocos[j].titulo` | sim | texto | até 60 (48 numa adicional) |
| `...blocos[j].inicio` | não | texto | `HH:MM`, de 00:00 a 23:59; começa depois que o bloco anterior com horário termina; o bloco termina até a meia-noite; nunca numa adicional |
| `...blocos[j].minutos` | sim | inteiro | 5 a 600 |
| `...blocos[j].principal` | não | booleano | no máximo um por dia; nunca numa adicional |
| `...blocos[j].adicional` | não | booleano | atividade adicional |
| `...blocos[j].nota` | não | markdown | até 1500, como a do dia, no começo do bloco aberto; nunca numa adicional |
| `...blocos[j].edital` | não | lista de textos | chaves completas de itens importados, sem repetir |
| `...blocos[j].partes` | não | lista | o estudo em partes: uma por tópico da lista `edital`; o tópico sem entrada é estudado inteiro. A tela mostra "Parte 2 de 5" ao lado dele; o bloco de estudo concluído marca a parte; na versão 2, obrigatória para cada tópico de estudo |
| `...partes[k].item` | sim | texto | um tópico (item sem subitens) da lista `edital` do bloco, uma vez só |
| `...partes[k].parte` | sim | inteiro | 1 a 20, até `de` |
| `...partes[k].de` | sim | inteiro | 1 a 20: o total de partes da volta; 1 é o tópico inteiro |
| `...partes[k].volta` | não | inteiro | 1 a 20; padrão: 1 |
| `...blocos[j].materiais` | não | lista de textos | chaves de materiais **vivos** (importe os materiais antes), sem repetir, na ordem em que o bloco os mostra (`crono_bloco_material`) |
| `...blocos[j].baterias` | não | lista de chaves | sem repetir: as baterias **vivas** do bloco (importe as baterias antes), na ordem em que a tela as mostra. Um bloco com vários tópicos pode ter uma bateria por grupo. A tela do bloco mostra o andamento de cada uma (feitas, tempo, acertos); `v_bateria.bloco_data` e `.bloco` dizem o bloco |
| `...blocos[j].bateria` | não | chave | a forma curta de `baterias` com uma só; não vale junto com `baterias` |
| `...blocos[j].discursivas` | não | lista de chaves | sem repetir: as discursivas **vivas** e **validadas** do cargo (importe as discursivas antes), na ordem em que o bloco as mostra (`crono_bloco_discursiva`). A seção "Discursivas" do bloco mostra cada uma com o estado da última resposta e o botão que abre a página dela (o voltar traz ao Cronograma). O bloco de tipo `discursiva` espera pelo menos uma (sem ela, "aguardando preparação"); nos outros tipos, a seção só aparece quando o plano liga alguma |
| `...blocos[j].simulado` | não | chave | a chave de um simulado **vivo** do cargo ativo (importe as questões, que trazem os simulados, antes): uma por bloco, para o bloco de tipo `simulado`. A tela do bloco mostra o simulado ("Acessar simulado") e a revisão dele (a correção da última sessão entregue). Falha: `dias[0].blocos[1].simulado: "x" não é a chave de um simulado vivo (importe os simulados antes do cronograma; v_simulado mostra as chaves)` |
| `...blocos[j].origem` | não | lista de textos | `AAAA-MM-DD/chave`, sem repetir: blocos de hoje ou de dias passados, anteriores a este, que existem depois da importação |
| `...blocos[j].objetivo` | não | lista de textos | linhas de até 160; nunca numa adicional |
| `...blocos[j].tarefas` | não | lista | os **objetivos** do bloco (a seção Objetivos, no fim do bloco aberto): quantos o bloco pede (até 1 numa adicional, e é meta); chave única no bloco; caixas antes das metas |
| `...tarefas[k].chave` | sim | chave | |
| `...tarefas[k].texto` | sim | texto | até 120: o objetivo |
| `...tarefas[k].descricao` | não | texto | até 300: o detalhe, embaixo do objetivo |
| `...tarefas[k].icone` | não | texto | o nome de um ícone do índice (o [índice dos ícones](../icones.txt), os sólidos); fora do índice, a tela usa o de sempre |
| `...tarefas[k].cor` | não | texto | `verde`, `azul`, `violeta`, `ambar`, `laranja`, `ciano`, `vermelho` ou `neutro` (sem ela, a do tipo do bloco) |
| `...tarefas[k].conclui` | não | texto | `dono` (o padrão: ele marca a caixa ou conta a meta na tela) ou `agente` (só o agente conclui, com `concurseiro-conclusoes`; sem meta). Um objetivo com progresso não troca de quem conclui |
| `...tarefas[k].acao` | não | texto | só com `"conclui": "agente"`: até 32, o nome do botão do objetivo ("Começar a revisão", "Pedir a análise da semana"); sem ele, "Pedir ao agente" |
| `...tarefas[k].pedido` | não | texto | só com `"conclui": "agente"`: até 2000, pode ter quebra de linha (LF) e tabulação, não nas pontas. O que o app manda ao agente quando o dono clica no botão (o que fazer, como conduzir, o que entregar), entre o contexto do bloco e o lembrete de concluir; sem ele, o app manda o pedido genérico (o objetivo e a descrição). Mudar o pedido de um objetivo com progresso é aceito |
| `...tarefas[k].meta` | não | inteiro | 1 a 1000; vem com `unidade` |
| `...tarefas[k].unidade` | não | texto | uma chave de `crono_unidade`; vem com `meta` |
| `...tarefas[k].item` | não | texto | uma das chaves da lista `edital` do bloco |
| `descartar` | não | lista | até 100 |
| `descartar[i].data`, `.bloco` | sim | data, chave | um bloco de hoje ou de um dia passado que existe depois da importação; par único na lista |
| `descartar[i].motivo` | sim | texto | até 160 |

As listas de um dia e de um bloco não têm limite de planejamento: quantos blocos, tópicos, materiais, baterias, discursivas e objetivos cabem é decisão sua com o dono. Só um teto técnico de 100 por lista segura um arquivo quebrado (a mensagem é `a lista tem 101 elementos (máximo 100)`).

**Mensagens.** Cada falha sai como `caminho: motivo`, na ordem do arquivo (dentro de um objeto, na ordem dos campos), com índices a partir de 0; um exemplo real de cada situação:

| Situação | Mensagem (exemplo real) |
|---|---|
| raiz, formato, versão | `o arquivo precisa ser um objeto JSON ({ ... })` · `formato: precisa ser "concurseiro-cronograma"` · `versao: a versão 3 não é lida por este programa (ele lê as versões 1 e 2)` |
| campo | `plano.autor: campo obrigatório ausente` · `dias[0].blocos[1].titulo: campo obrigatório ausente` · `dias[0].blocos[0].duracao: campo desconhecido` · `dias[0].blocos[0].tipo: o campo aparece mais de uma vez` |
| objeto, lista | `dias[0]: precisa ser um objeto ({ ... })` · `descartar: precisa ser uma lista ([ ... ])` · `dias: a lista está vazia` · `dias: a lista tem 401 elementos (máximo 400)` |
| valor | `dias[0].blocos[0].minutos: precisa ser um número inteiro` · `3 está fora da faixa (5 a 600)` · `...principal: precisa ser true ou false` |
| chave | `"LP_Crase" não é uma chave válida (use a-z, 0-9 e hífen)` · `a chave tem 70 caracteres (máximo 64)` |
| texto | `o texto está vazio` · `o texto tem caractere de controle (quebra de linha, tabulação...)` · `o texto tem espaço sobrando no início ou no fim` · `dias[0].blocos[0].titulo: o texto tem 61 caracteres (máximo 60)` · `dias[0].blocos[3].titulo: o texto tem 49 caracteres (máximo 48 numa atividade adicional)` |
| datas | `"2026-11-31" não é uma data válida (use AAAA-MM-DD)` · `plano.escrito_em: "2026-11-15" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)` · `plano.escrito_em: "2031-01-01 10:00:00" vem depois da importação (2026-11-15 20:41:00): escrito_em é quando você leu o banco para escrever o arquivo` |
| horários | `"25:00" não é um horário válido (use HH:MM, de 00:00 a 23:59)` · `dias[0].blocos[1].inicio: "19:30" começa antes de dias[0].blocos[0] terminar (19:00 + 90 min = 20:30)` · `dias[0].blocos[0].inicio: o bloco começa às 23:00 e passa da meia-noite (90 min)` |
| vocabulário | `"gpt" não é um autor conhecido (use claude, codex, gemini ou dono)` · `"estudo" não é um tipo de bloco (use teoria, leitura, questoes, revisao, simulado, correcao, discursiva, outro)` · `"minutos" não é uma unidade de meta (use artigos, aulas, cartoes, paginas, questoes)` |
| edital e origem | `dias[0].blocos[1].edital[0]: "lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)` · `...edital[2]: "<chave>" repete dias[0].blocos[0].edital[0]` · `...origem[0]: "18/11/rl-regra-de-tres" não é uma origem válida (use AAAA-MM-DD/chave-do-bloco)` · `dias[0].blocos[0].materiais[0]: "nao-existe" não é a chave de um material vivo (importe os materiais antes do cronograma; v_material mostra as chaves)` · `dias[0].blocos[1].bateria: "bateria-x" não é a chave de uma bateria viva (importe as baterias antes do cronograma; v_bateria mostra as chaves)` · `dias[0].blocos[0].baterias[0]: "bateria-x" não é a chave de uma bateria viva (...)` · `dias[0].blocos[1].baterias: use "bateria" (uma) ou "baterias" (a lista), não os dois` · `dias[0].blocos[1].simulado: "x" não é a chave de um simulado vivo (importe os simulados antes do cronograma; v_simulado mostra as chaves)` · `dias[1].blocos[0].edital: o tópico "<chave>" do bloco "rev-crase" foi marcado como revisado e precisa continuar no bloco` · `dias[0].blocos[1].materiais[1]: "<chave>" repete dias[0].blocos[1].materiais[0]` · `dias[0].blocos[0].materiais: a lista tem 7 elementos (máximo 6)` · `dias[0].blocos[1].discursivas[0]: "nao-existe" não é a chave de uma discursiva viva (importe as discursivas antes do cronograma; a ferramenta lista as chaves: discursivas)` · `dias[0].blocos[1].discursivas[0]: a discursiva "cg-bioma-sc" está "candidata": o bloco só leva discursivas validadas` |
| repetidos | `dias[1].data: "2026-11-16" repete a data de dias[0]` · `dias[0].blocos[2].chave: "lp-concordancia" repete a chave de dias[0].blocos[1]` · `descartar[1]: "2026-11-10/x" repete descartar[0]` |
| tarefas | `...tarefas[2].unidade: campo obrigatório quando há meta` · `dias[0].blocos[0].tarefas[1]: as caixas de marcar vêm antes das metas (a tela mostra nessa ordem)` · `...tarefas[0].item: "<chave>" não está na lista edital do bloco` · `...tarefas[1].pedido: só um objetivo que o agente conclui ("conclui": "agente") leva pedido` |
| partes | `dias[0].blocos[1].partes[0].item: "<chave>" não está na lista edital do bloco` · `...partes[0].item: "<chave>" tem subitens: as partes são de um tópico (divida os tópicos dele)` · `...partes[0].parte: a parte 3 passa do total (de 2)` · `...partes[0].de: 21 está fora da faixa (1 a 20)` · `...partes[1].item: "<chave>" repete dias[0].blocos[1].partes[0]` |
| principal | `o dia já tem um bloco principal (dias[0].blocos[0])` · `uma atividade adicional não pode ser principal` |
| adicional | `dias[0].blocos[3].nota: uma atividade adicional não leva nota (o cartão dela mostra só título, tópico e meta)` (o mesmo para horário e objetivo) · `...tarefas: uma atividade adicional tem no máximo uma tarefa (a meta que o cartão mostra)` · `...tarefas[0]: a tarefa de uma atividade adicional precisa de meta e unidade (o cartão já é a caixa de marcar)` |
| dia | `dias[0].blocos: os blocos somam 1200 minutos (máximo 960, 16 horas)` · `dias[0].apagar: um dia com "apagar" leva só a data` · `dias[0].apagar: só aceita true (para manter o dia, tire o campo)` · `dias[0].blocos: campo obrigatório ausente ([] num dia de folga; "apagar": true tira o dia do plano)` |
| passado | `dias[0]: o dia 2026-11-17 já passou e o plano dele fica como registro; replaneje o que ficou para hoje ou depois` · `dias[0]: o dia 2026-11-05 já passou e não tinha plano; um plano novo vale de hoje em diante` |
| arquivo velho | `dias[4]: o dia 2026-11-20 mudou depois que este arquivo foi escrito (2026-11-15 20:40:00): codex importou "replanejamento-2026-11-19" em 2026-11-19 22:15:00; leia o dia de novo (v_crono_dia_json) e refaça o arquivo` |
| progresso | `dias[0].blocos: o bloco "ce-contratacao-direta" tem progresso (concluído, tarefa feita ou sessão de foco) e precisa continuar no dia, com a mesma chave` (num dia com `apagar`, o caminho é `dias[i].apagar`) · `dias[0].blocos[1].tipo: o bloco "lp-crase" tem progresso e o tipo dele não muda (é teoria); para outro tipo de trabalho, use outra chave` · `dias[0].blocos[0].edital: o bloco "ce-contratacao-direta" tem progresso e os itens do edital dele não mudam; para outro assunto, use outra chave` · `dias[0].blocos[0].tarefas: a tarefa "tabela" tem progresso e precisa continuar no bloco, com a mesma chave` · `dias[0].blocos[1].tarefas[1]: a tarefa "questoes" tem progresso e continua medindo o mesmo (meta em questoes); para medir outra coisa, use outra chave` |
| origem e descarte | `...origem[0]: "2026-11-20/ce-contratos" ainda não chegou: a origem é um bloco de hoje ou de um dia que passou` · `"2026-11-18/ce-lc-91" não é um bloco do plano` · `"2026-11-19/lp-crase" não é de um dia anterior ao deste bloco (2026-11-19)` · `descartar[0]: o bloco é de 2026-11-20, que ainda não chegou: só se descarta um bloco de hoje ou de um dia que passou` |

**Semântica da importação** (uma transação: ou tudo entra, ou nada). Cada dia do arquivo recebe um estado:

| Estado | Quando | O que acontece |
|---|---|---|
| `novo` | o dia não tinha plano | é criado (só de hoje em diante) |
| `alterado` | tinha plano e o arquivo é diferente | o conteúdo atual vai para `crono_dia_versao`; o dia sai inteiro (blocos, tarefas, ligações e origens em cascata) e entra o do arquivo |
| `igual` | dia, blocos, tarefas, ligações e origens idênticos, na mesma ordem | nada muda, nem o autor |
| `apagado` | `"apagar": true` num dia com plano | o conteúdo vai para `crono_dia_versao` e o dia sai |
| `ausente` | `"apagar": true` num dia sem plano | nada |

- Dias fora do arquivo não mudam. Reimportar o mesmo arquivo não muda nada.
- **Passado:** um dia anterior ao dia de estudo da importação (o "hoje" com a virada de `dia_vira_as`, à meia-noite por padrão) com estado `alterado`, `apagado` ou `novo` é recusado; `igual` passa (um arquivo da semana pode ser reimportado no meio da semana).
- **Arquivo velho:** um dia `alterado` ou `apagado` cujo conteúdo atual foi importado depois de `plano.escrito_em` é recusado. O agente que já importou e quer mudar de novo escreve um `escrito_em` novo.
- **Progresso:** num dia `alterado` ou `apagado`, todo bloco com progresso (concluído, tarefa feita ou sessão de foco ligada) continua, com a mesma chave, o mesmo tipo e os mesmos itens do edital; toda tarefa feita continua, com a mesma chave, a mesma unidade e o mesmo `item`. Texto, minutos e meta podem mudar: 15 feitas numa meta que caiu para 10 é tarefa cumprida.
- **Origem:** aponta um bloco que existe depois da importação, de hoje ou de um dia passado, anterior ao bloco novo. A situação do bloco de origem passa a `replanejado`; o primeiro bloco que o retoma é o `destino`.
- **Descarte:** um bloco de hoje ou de um dia passado; não muda o plano daquele dia. Repetir o mesmo descarte não muda nada; outro motivo substitui o anterior. Uma origem posterior vale mais: o bloco fica `replanejado`.
- **Mover um dia:** no mesmo arquivo, `{"data": D, "apagar": true}` e o dia novo em `D'`. Só funciona se `D` não passou e não tem progresso.
- **Mover um bloco começado:** ele fica no dia dele; o que falta vira um bloco novo, com chave nova e `origem`.
- **Histórico:** a importação com algum dia `novo`, `alterado` ou `apagado`, ou algum descarte novo ou alterado, vira uma linha de `crono_plano` com `importado_em = now`; os dias que ela escreveu apontam para ela, e as versões que ela tirou também. Uma importação sem mudança não deixa rastro.
- **Edital reimportado:** a ligação a uma chave que sumiu fica guardada; a tela recebe o tópico sem nome, as visões o ignoram, e `brain/API/analise.md` traz a consulta que lista esses blocos.

A resposta diz quantos dias são novos, alterados, iguais e apagados e quantos blocos foram descartados.

## O formato das conclusões

Os objetivos do Cronograma que só o agente conclui (`"conclui": "agente"` nas tarefas do bloco): uma conversa com o dono, uma análise, um ajuste do plano. O arquivo diz o estado de cada objetivo citado, concluído ou reaberto; o que ele não cita fica como está. Um arquivo por vez, em `dados/conclusoes/<data>-<assunto>.json`.

```json
{
  "formato": "concurseiro-conclusoes",
  "versao": 1,
  "autor": "claude",
  "conclusoes": [
    { "data": "2026-11-21", "bloco": "conversa-evolucao", "tarefa": "discutir",
      "concluida": true, "em": "2026-11-21 20:30:00",
      "nota": "Combinamos manter as revisões de 7 e 21 dias e dobrar as baterias de Raciocínio Lógico." },
    { "data": "2026-11-21", "bloco": "conversa-evolucao", "tarefa": "ajustar", "concluida": false }
  ]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato`, `versao` | sim | | `"concurseiro-conclusoes"` e `1` |
| `autor` | sim | texto | `claude`, `codex` ou `gemini` (o dono marca os objetivos dele na tela) |
| `conclusoes` | sim | lista | 1 a 100; o mesmo objetivo uma vez só |
| `.data`, `.bloco`, `.tarefa` | sim | data, chave, chave | o objetivo no plano, com `"conclui": "agente"` |
| `.concluida` | sim | booleano | `true` conclui; `false` reabre |
| `.em` | com `true` | data e hora | quando o agente concluiu; não depois da importação |
| `.nota` | não | texto | o aviso ao dono, embaixo do objetivo na tela (só com `true`): até 1000, em markdown (parágrafos, listas, negrito), com a quebra de linha (LF) e a tabulação, não nas pontas |

Grava em `crono_tarefa_feito` (`por` = `agente`). Sai com `Importado: conclusões de claude — 1 concluída, 1 reaberta, 0 iguais`. Mensagens: `conclusoes[0]: o objetivo "ler" é do dono (ele marca na tela); o agente conclui só os objetivos com "conclui": "agente"`, `conclusoes[0]: o objetivo "discutir" do bloco "2026-11-21/conversa" não está no plano (v_crono_dia_json mostra os objetivos de cada dia)`, `conclusoes[0].em: campo obrigatório quando concluida é true`, `conclusoes[0].em: reabrir (concluida false) não leva em`.
