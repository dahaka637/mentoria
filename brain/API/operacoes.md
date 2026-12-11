# Operações

O catálogo de todas as operações do `mentoria-agente`, agrupadas pelo que você quer fazer. Para cada uma: o que faz e quando usar, o uso, os parâmetros próprios, um exemplo e a saída real dele. As saídas são de um banco de ensaio com o edital de Concórdia e dados de teste, cortadas: `…` marca o que saiu (as listas mostram o primeiro registro ou os dois primeiros; dos textos longos, o começo). O contrato vivo é a ferramenta: `mentoria-agente ajuda <operação>` dá os parâmetros exatos da versão instalada. Uma operação ou um parâmetro sem a sua seção aqui faz o teste `test_catalogo` falhar, então este catálogo cobre a ferramenta inteira.

As opções globais (`--banco`, `--edital`, `--revisao`, `--formato`) valem para todas, e as listas paginadas aceitam também `--limite`, `--depois` e `--campos` ([ferramenta.md](ferramenta.md)). A classe diz o efeito: **leitura** não muda nada; **escrita** grava; **destrutiva** grava e tira algo do plano.

## Qual operação responde

| Quero saber | Operação |
|---|---|
| os editais e qual está ativo | `editais` |
| a estrutura do edital (matéria > assunto > tópico) | `edital --ate-nivel 2 --com estudo,questoes` |
| tópicos fracos, parados, sem questões | `topicos --ordenar acerto`, `--estado nao_estudado`, `--sem questoes` |
| tudo de um tópico | `topico CHAVE` |
| o plano | `cronograma --de D --ate D`, `dia D` |
| materiais, notas | `materiais`, `material K`, `notas`, `nota K [--conteudo] [--versoes]` |
| questões e como foram | `questoes`, `questao K`, `tentativas`, `erros`, `desempenho --por …` |
| baterias e simulados | `baterias`, `bateria K`, `simulados`, `simulado K --resultado` |
| as discursivas e o que corrigir | `discursivas`, `discursiva K`, `respostas --pendentes`, `resposta ID` |
| a aba Evolução | `evolucao [--secao …]`, `observacoes` |
| o que falta na entrega do edital (o edital, a ficha, o plano de etapas) ou da etapa (os dias dela), ou na preparação de um dia, para reconferir o trabalho | `conferir [--pedido ID]`, `conferir --dia DATA` |
| o que mudou desde a última vez | `mudancas --desde N` |
| análise livre | `sql "SELECT …"`; as visões em `esquema --visoes` |

Cada lista aceita os filtros que `ajuda <operação>` mostra (`--materia`, `--topico`, `--busca`…). `--topico K` vale para tudo abaixo do item `K` (um assunto inclui os tópicos dele). `--busca` ignora a caixa e os acentos, como a busca do app (`licitacao` acha `Licitação`; `É` casa com `e`), e o texto pedido casa como está (`%` e `_` não são curingas). A mesma busca está no `sql`, como a função `contem(texto, busca)` (1 ou 0).

## Custo

O que cada chamada leva, de ponta a ponta (o processo inteiro, release), num banco pequeno (um edital, dezenas de questões) e num banco de anos de uso (o volume massivo: 100 mil questões, um milhão de respostas, 30 mil materiais, 10 mil notas, 6 blocos por dia em 6 anos, 1,2 milhão de linhas no diário). Abrir o banco e ler o esquema custa uns 8 ms em toda chamada.

| Operação | Pequeno | Massivo | O que pesa |
|---|---|---|---|
| `estado` | 8 ms | 8 ms | nada |
| `resumo` | 16 ms | 0,39 s | as revisões de cada tópico (`v_contato`) e os materiais de cada matéria (`v_material_materia`) |
| `topicos` (uma página) | 16 ms | 0,79 s | `v_topico` e `v_material_topico` agregam o cargo inteiro a cada página (o total conta só os tópicos) |
| `desempenho` sem período, por matéria, tópico ou semana | 9 ms | 9 a 11 ms | as contas prontas (`resumo_item_resposta`, `resumo_resposta`) |
| `desempenho --por dificuldade` sem período | 8 ms | 0,29 s | as contas de cada questão do cargo |
| `desempenho` com `--de`/`--ate` (ou por semana e dificuldade com `--materia`) | 9 ms | segundos | as respostas da janela, uma a uma |
| `erros`, `tentativas` sem filtro | 9 ms | 0,15 s | a página percorre as respostas na ordem do id e para nela; o total vem das contas |
| `erros`, `tentativas` com filtro | 9 ms | 0,1 a 2 s | a contagem das respostas que o filtro deixa (o `--simulado` e a `--bateria` vão pelo índice) |
| `evolucao` | 18 ms | 0,46 s | o andamento de cada matéria (`v_andamento_materia`) e os dias (`v_consistencia`, duas vezes) |
| `mudancas --desde N` | 9 ms | 10 ms | a página para nela; o total é o do diário depois de N, sem contar |
| `mudancas` com `--dominio`/`--ator` | 9 ms | ~0,2 s por milhão de linhas depois de N | a contagem |
| `questoes --busca` | 11 ms | 0,31 s | uma passada pelos textos das questões e das alternativas (a página para nas dela) |
| `validar`, `importar` (200 questões por arquivo) | — | 0,17 s por arquivo | a conferência do arquivo e os gatilhos das ligações |
| `verificar` | — | 8 a 9 s | `PRAGMA quick_check` lê o arquivo inteiro (1,3 GB), lido antes em sequência, para o cache frio do sistema não pesar |
| `copia` | — | ~3 s | `VACUUM INTO` copia o arquivo inteiro |

`verificar` e `copia` leem o arquivo inteiro, de propósito: o custo cresce com o tamanho dele.

## Índice

| Grupo | Operações |
|---|---|
| [Orientar-se](#orientar-se) | [`estado`](#estado) · [`resumo`](#resumo) · [`operacoes`](#operacoes) · [`ajuda`](#ajuda) · [`esquema`](#esquema) |
| [Editais](#editais) | [`editais`](#editais) · [`edital`](#edital) · [`edital ativar`](#edital-ativar) |
| [Tópicos](#tópicos) | [`topicos`](#topicos) · [`topico`](#topico) · [`topico marcar`](#topico-marcar) · [`topico desmarcar`](#topico-desmarcar) |
| [Cronograma](#cronograma) | [`cronograma`](#cronograma) · [`dia`](#dia) · [`dia definir`](#dia-definir) · [`dia antecipar`](#dia-antecipar) · [`cronograma deslocar`](#cronograma-deslocar) · [`cronograma realocar`](#cronograma-realocar) · [`bloco mover`](#bloco-mover) · [`bloco remover`](#bloco-remover) · [`objetivo concluir`](#objetivo-concluir) |
| [Materiais](#materiais) | [`materiais`](#materiais) · [`material`](#material) · [`material pdf`](#material-pdf) |
| [Notas](#notas) | [`notas`](#notas) · [`nota`](#nota) |
| [Questões e desempenho](#questões-e-desempenho) | [`questoes`](#questoes) · [`questao`](#questao) · [`tentativas`](#tentativas) · [`desempenho`](#desempenho) · [`erros`](#erros) |
| [Baterias e simulados](#baterias-e-simulados) | [`baterias`](#baterias) · [`bateria`](#bateria) · [`simulados`](#simulados) · [`simulado`](#simulado) |
| [Discursivas](#discursivas) | [`discursivas`](#discursivas) · [`discursiva`](#discursiva) · [`respostas`](#respostas) · [`resposta`](#resposta) |
| [Evolução](#evolução) | [`evolucao`](#evolucao) · [`observacoes`](#observacoes) |
| [Personalização](#personalização) | [`personalizacao`](#personalizacao) · [`personalizacao remover`](#personalizacao-remover) · [`personalizacao voltar`](#personalizacao-voltar) |
| [Pedidos do dono](#pedidos-do-dono) | [`pedidos`](#pedidos) · [`pedido`](#pedido) · [`pedido assumir`](#pedido-assumir) · [`pedido concluir`](#pedido-concluir) · [`pedido falhar`](#pedido-falhar) · [`conferir`](#conferir) |
| [Gravar arquivos](#gravar-arquivos) | [`validar`](#validar) · [`importar`](#importar) |
| [Falar com o app aberto](#falar-com-o-app-aberto) | [`atualizar`](#atualizar) · [`avisar`](#avisar) · [`mostrar`](#mostrar) |
| [Sincronizar e consultar](#sincronizar-e-consultar) | [`mudancas`](#mudancas) · [`sql`](#sql) |
| [Manutenção](#manutenção) | [`verificar`](#verificar) · [`copia`](#copia) |
| [MCP](#mcp) | [`mcp`](#mcp) |

## Orientar-se

Por onde começar uma sessão e como descobrir o que a ferramenta faz.

### `estado`

*Leitura.* A primeira chamada de toda sessão. `app_aberto` é o instante em que o app abriu o banco (nulo, fechado; se o app caiu sem fechar, a marca fica até ele abrir de novo); `revisao`, o cursor do diário para `mudancas --desde`; `pedidos_pendentes`, o que o dono pediu e espera; `ultima_copia`, a cópia automática mais recente (a de antes de cada migração; as do `copia` não entram).

```bash
mentoria-agente estado
```

```json
{
  "ok":true,"operacao":"estado","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "programa":"0.1.0","esquema":59,"banco":"/tmp/ensaio/conf.db",
    "edital_ativo":"concordia-2026/analista-gestao-administrativa",
    "edital_em_uso":"concordia-2026/analista-gestao-administrativa","app_aberto":null,"revisao":321,
    "pedidos_pendentes":1,"ultima_copia":null}}
```

### `resumo`

*Leitura.* O panorama numa chamada: a prova e os dias que faltam, o ritmo (tópicos por dia necessários, os dos últimos 14 dias, as horas de estudo dos últimos 7, até quando há plano), cada matéria com estudo, questões, acerto, notas e materiais, o plano de hoje, o último simulado, a etapa declarada e os pedidos abertos. Comece por aqui e desça às listas só para o que ele apontar.

```bash
mentoria-agente resumo
```

```json
{
  "ok":true,"operacao":"resumo","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "edital":{
      "cargo":"concordia-2026/analista-gestao-administrativa",
      "nome":"Analista de Gestão Administrativa","banca":"FEPESE","prova_em":"2027-01-31",
      "prova_confirmada":0,"dias_ate_prova":70,"nota_minima_centesimos":500},
    "ritmo":{
      "topicos":164,"estudados":2,"faltam":162,"topicos_por_dia_necessarios":2.31,
      "topicos_por_dia_14d":0.14,"horas_estudo_7d":2.7,"planejado_ate":"2026-11-29",
      "sem_plano_desde":"2026-11-25","dias_sem_plano":67},
    "materias":[
      {
        "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
        "nome":"Língua Portuguesa","pontos_centesimos":300,"topicos":31,"estudados":2,"revisados":0,
        "questoes_feitas":8,"respostas":11,"acerto":0.25,"notas":2,"materiais":3,"minutos_estudo":0},
      …],
    "hoje":{
      "data":"2026-11-22","titulo":"Dia leve","blocos":3,"blocos_feitos":0,"minutos_previstos":135,
      "tarefas":6,"tarefas_feitas":0,
      "lista":[
        {
          "bloco":"rev-erros","tipo":"revisao","titulo":"Erros do simulado","materia":null,
          "situacao":"planejado","minutos":45},
        …]},
    "ultimo_simulado":{
      "simulado":"simulado-exemplo-1","titulo":"Simulado 1","entregue_em":"2026-11-15 11:40:00",
      "nota_centesimos":30,"maximo_centesimos":1000,"minimo_centesimos":500,"acertos":1,"erros":3,
      "brancas":31},
    "etapa":null,"pedidos_abertos":1,"observacoes":2}}
```

### `operacoes`

*Leitura.* Tudo o que a ferramenta faz, com os parâmetros em JSON Schema e um exemplo: o contrato vivo, de que este catálogo é a explicação. Uma operação nova aparece aqui primeiro.

```bash
mentoria-agente operacoes
```

```json
{
  "ok":true,"operacao":"operacoes","edital":null,"revisao":0,"total":45,
  "dados":[
    {
      "nome":"operacoes","classe":"leitura",
      "resumo":"todas as operações, com os parâmetros em JSON Schema e um exemplo",
      "parametros":{"type":"object","properties":{},"required":[]},
      "exemplo":"mentoria-agente operacoes"},
    {
      "nome":"ajuda","classe":"leitura","resumo":"o guia curto de uso, ou a ajuda de uma operação",
      "parametros":{
        "type":"object",
        "properties":{
          "argumentos":{
            "type":"array","items":{"type":"string"},
            "description":"argumentos posicionais: [operacao]","minItems":0,"maxItems":2}},
        "required":[]},
      "exemplo":"mentoria-agente ajuda questoes"},
    …]}
```

### `ajuda`

*Leitura.* Sem argumento, o guia curto: o uso, a primeira sessão, a saída, as opções globais, os códigos de saída e a lista das operações. Com uma operação, o uso, os parâmetros, o exemplo e o esquema dela.

```
mentoria-agente ajuda [OPERAÇÃO]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `[OPERAÇÃO]` | posicional, até 2 | opcional |

```bash
mentoria-agente ajuda dia
```

```json
{
  "ok":true,"operacao":"ajuda","edital":null,"revisao":0,
  "dados":{
    "nome":"dia","classe":"leitura",
    "resumo":"o dia inteiro: blocos, tópicos, materiais, baterias, objetivos, andamento e tempo",
    "uso":"mentoria-agente dia data","parametros":[],"exemplo":"mentoria-agente dia 2026-11-23",
    "opcoes_globais":[
      {
        "opcao":"--banco CAMINHO",
        "significado":"o arquivo do banco (padrão: o do dono, na pasta de dados do usuário; nos testes, sempre um temporário)"},
      …],
    "esquema":{
      "type":"object",
      "properties":{
        "argumentos":{
          "type":"array","items":{"type":"string"},"description":"argumentos posicionais: data",
          "minItems":1,"maxItems":1}},
      "required":["argumentos"]}}}
```

### `esquema`

*Leitura.* O modelo do domínio em palavras: as entidades, as chaves, o glossário, os indicadores, os estados e o que só o dono muda ([glossario.md](glossario.md)). Com `--visoes`, as visões `v_*` com as colunas, para o `sql`.

```
mentoria-agente esquema [--visoes]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--visoes` | sem valor | as visões SQL com as colunas (para a operação sql) |

```bash
mentoria-agente esquema
```

```json
{
  "ok":true,"operacao":"esquema","edital":null,"revisao":0,
  "dados":{
    "modelo":"O MentorIA guarda o estudo de UM edital por vez em foco (o cargo ativo); os outros ficam no banco, separados. Tudo perte…",
    "entidades":{
      "cargo":"edital + cargo, chave 'edital/cargo' (ex.: concordia-2026/analista-gestao-administrativa)",
      "item":"árvore do edital: matéria (nível 1) > assunto > tópico (folha, marcável); chave '<cargo>/<materia>/<assunto>/<topico>'",
      "material":"vídeo, PDF, livro, site ligado a um item; estudado_em marca o estudo",
      "nota":"texto em markdown ligado a itens, com versões; o dono as lê, revisa e favorita",
      "questao":"múltipla escolha ou certo/errado ligada a itens; tentativas imutáveis; estado candidata|validada|suspensa|anulada",
      "bateria":"um conjunto de questões ligado a um bloco do cronograma",
      "simulado":"prova cronometrada; cada entrega (sessão) tem nota",
      "cronograma":"dias com blocos (teoria, questões, revisão...), com tópicos, materiais, baterias e objetivos",
      "observacao":"o relatório do agente na aba Evolução (e a etapa da preparação)",
      "pedido":"a fila do agente: o dono envia o PDF de um edital e o agente o analisa",
      "mudanca":"o diário: id crescente, instante, ator, cargo, dominio, chave, acao, detalhe (só inclusão)"},
    "chaves":"minúsculas, dígitos e hífen; as de item levam '/' entre os níveis; a chave de um bloco é única no dia; um objetivo é data/bloco/tarefa",
    "glossario":{
      "questoes_feitas":"questões distintas respondidas",
      "respostas":"tentativas (a mesma questão pode ter várias)",
      "acerto":"a primeira tentativa de cada questão (D9); por tópico, qualquer questão ligada a ele; por matéria e no edital, questões distintas",
      "acerto_ultima":"o acerto contando só a tentativa mais recente de cada questão",
      "voltas":"estudos completos do tópico; não são revisões",
      "estudado_em":"quando ficou estudado: bloco de estudo concluído (pelo_plano) ou topico marcar",
      "partes":"o tópico estudado em partes: as feitas e o total",
      "revisoes":"revisões do tópico registradas nos blocos do plano",
      "previsto":"o que o plano pede","feito":"o que o dono concluiu",
      "meta":"quantidade do objetivo (ex.: 20 questões)",
      "nota":"a nota de um simulado, em centésimos (nota_centesimos)",
      "revisao":"o último id do diário no retrato lido"},
    "indicadores":{
      "acerto":"primeira tentativa de cada questão; amostra_suficiente quando há 8 ou mais questões",
      "resultado_da_bateria":"a primeira tentativa feita na bateria",
      "tempo_de_estudo":"sem cronômetro: a duração dos materiais estudados, as respostas de treino e os simulados entregues",
      "dia_de_estudo":"vira à meia-noite, ou na hora da configuração dia_vira_as (com 04:00, a madrugada conta para o dia anterior); hoje = o dia de estudo",
      "meta_do_simulado":"9,50 (950 centésimos) por padrão, com a nota mínima do edital ao lado",
      "etapa":"só a declarada pelo agente nas observações; sem declaração, não declarada"},
    "estados":{
      "estudo":"nao_estudado|em_progresso|estudado|revisado","bateria":"pendente|em_andamento|concluida",
      "pedido":"recebido > em_andamento > concluido|erro (cancelado, pelo dono)"},
    "onde_o_dono_manda":"respostas, notas lidas e revisadas, simulados e pedidos cancelados são do dono: o agente lê, não escreve; o estudado dos tópicos vem do bloco de teoria ou leitura concluído e do agente (topico marcar e desmarcar)"}}
```

```bash
mentoria-agente esquema --visoes
```

```json
{
  "ok":true,"operacao":"esquema","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":[
    {"nome":"v_acerto_semana","colunas":[{"nome":"semana","tipo":""},…]},
    {"nome":"v_acervo","colunas":[{"nome":"questoes","tipo":""},…]},…]}
```

## Editais

O edital (o cargo) em estudo e a árvore dele.

### `editais`

*Leitura.* Os cargos importados, com as contagens; `ativo` marca o que o app mostra e o que a ferramenta lê sem `--edital`.

```bash
mentoria-agente editais
```

```json
{
  "ok":true,"operacao":"editais","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":1,"proximo":null,
  "dados":[
    {
      "chave":"concordia-2026/analista-gestao-administrativa",
      "nome":"Analista de Gestão Administrativa","edital":"concordia-2026",
      "orgao":"Município de Concórdia (SC)","banca":"FEPESE","prova_em":"2027-01-31","ativo":true,
      "origem":"importacao","materias":4,"itens":210,"questoes":40,"notas":6}]}
```

### `edital`

*Leitura, lista paginada.* A árvore do edital (matéria > assunto > tópico) com os números por nó. `--ate-nivel 1` dá só as matérias, 2 os assuntos; `--com` escolhe os números (estudo, questões, notas, materiais).

```
mentoria-agente edital [--materia CHAVE] [--ate-nivel N] [--com LISTA]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--materia` | texto | só esta matéria (chave) |
| `--ate-nivel` | inteiro | até este nível (1 = matérias, 2 = assuntos, ...) |
| `--com` | texto | números por nó, separados por vírgula: estudo,questoes,notas,materiais |

```bash
mentoria-agente edital --ate-nivel 2 --com estudo,questoes --limite 2
```

```json
{
  "ok":true,"operacao":"edital","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":32,"proximo":"303a30303030302e3030303030",
  "dados":[
    {
      "chave":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
      "nome":"Língua Portuguesa","rotulo":"Língua Portuguesa","nivel":1,"pai":null,"marcavel":0,
      "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa","estudado_em":null,
      "revisoes":null,"ultima_revisao":null,"dias_sem_contato":null,"blocos":null,
      "blocos_feitos":null,"questoes":14,"questoes_feitas":8,"respostas":11,"acerto":0.25},
    {
      "chave":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/leitura-interpretacao",
      "nome":"Leitura e interpretação","rotulo":"Leitura e interpretação","nivel":2,
      "pai":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa","marcavel":0,
      "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa","estudado_em":null,
      "revisoes":null,"ultima_revisao":null,"dias_sem_contato":null,"blocos":null,
      "blocos_feitos":null,"questoes":1,"questoes_feitas":1,"respostas":1,"acerto":0.0}]}
```

### `edital ativar`

*Escrita.* Troca o edital em estudo: o app aberto troca as telas no lugar. Só a pedido do dono; para ler ou escrever noutro edital sem trocar, use `--edital`.

```
mentoria-agente edital ativar CARGO
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CARGO` | posicional | obrigatório |

```bash
mentoria-agente edital ativar concordia-2026/analista-gestao-administrativa
```

```json
{
  "ok":true,"operacao":"edital ativar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"resultado":{"edital_ativo":"concordia-2026/analista-gestao-administrativa"}}
```

## Tópicos

As folhas marcáveis do edital: onde o dono estudou, revisou e treinou, e onde não. **O estudado vem do plano e do agente**: o bloco de teoria ou de leitura concluído dá os tópicos dele por estudados (inteiros, ou a parte no estudo em partes), e o agente marca o que o plano não cobre ([`topico marcar`](#topico-marcar)), pelo que o dono fez e contou. O app só mostra.

### `topicos`

*Leitura, lista paginada.* Para achar onde agir: os mais fracos (`--ordenar acerto`; sem questão, ficam no fim), os parados (`--ordenar estudo`), os que faltam (`--estado nao_estudado`), os pela metade (`--estado em_progresso`: com partes estudadas e outras não), os sem material, nota ou questão (`--sem`). `partes` é o andamento do tópico estudado em partes (`{"feitas", "de"}`, ou `null`).

```
mentoria-agente topicos [--materia CHAVE] [--estado nao_estudado|estudado|revisado|em_progresso] [--sem questoes|notas|materiais] [--acerto-abaixo N] [--ordenar chave|acerto|estudo|revisao]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--materia` | texto | chave da matéria (a do edital) |
| `--estado` | `nao_estudado` · `estudado` · `revisado` · `em_progresso` | estado de estudo (em_progresso: com partes estudadas e outras não) |
| `--sem` | `questoes` · `notas` · `materiais` | tópicos sem questões, notas ou materiais |
| `--acerto-abaixo` | inteiro | acerto (primeira tentativa) abaixo de N por cento |
| `--ordenar` | `chave` · `acerto` · `estudo` · `revisao` | chave (padrão), acerto (menor primeiro), estudo (o mais antigo primeiro, os nunca estudados antes), revisao |

```bash
mentoria-agente topicos --ordenar acerto --limite 2 --campos chave,acerto,questoes_feitas,respostas
```

```json
{
  "ok":true,"operacao":"topicos","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":164,"proximo":"313a3030302e303030307c30303030302e30303030312e3030303030",
  "dados":[
    {
      "chave":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/leitura-interpretacao/compreensao-interpretacao",
      "questoes_feitas":1,"respostas":1,"acerto":0.0},
    {
      "chave":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/semantica/denotacao-conotacao",
      "questoes_feitas":1,"respostas":1,"acerto":0.0}]}
```

O filtro `--estado em_progresso` inclui uma nova volta em partes mesmo quando a primeira já está completa; esse tópico também é `estudado`. Cada tópico informa `voltas` (quantas completas); `partes`, quando a volta mais recente é dividida em partes, inclui `volta`, `feitas` e `de`.

### `topico`

*Leitura.* Tudo de um tópico: o estudo (quando foi marcado, as partes estudadas de um tópico em partes, as revisões, o próximo contato, os dias sem contato, os atrasos), as questões e o acerto, as notas, os materiais, os blocos do plano que o citaram e as mudanças. `segundos_foco` é o tempo do cronômetro antigo, que o app não tem mais (só registros antigos). `estudo.voltas` conta as voltas completas. `estudo.historico` lista cada volta com `volta`, `partes` (total), `feitas`, `ultima` e `pelo_plano` (todas as partes vieram do plano). `estudo.partes` descreve a volta mais recente quando dividida em partes (mesmo completa), inclui `volta` e é `{"feitas", "de", "ultima"}` (a data da parte mais recente) ou `null`.

```
mentoria-agente topico CHAVE
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | obrigatório |

```bash
mentoria-agente topico concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase
```

```json
{
  "ok":true,"operacao":"topico","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "chave":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase",
    "nome":"Crase","rotulo":"Concordância, regência e crase › Crase",
    "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
    "materia_nome":"Língua Portuguesa",
    "ancestrais":[
      {
        "chave":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
        "nome":"Língua Portuguesa"},
      …],
    "estudo":{
      "estudado_em":"2026-11-19","voltas":1,"historico":[{"volta":1,"partes":1,"feitas":1,"ultima":"2026-11-19","pelo_plano":false}],"partes":null,"estudos":0,"revisoes":0,"primeiro_estudo":"2026-11-19",
      "ultima_revisao":null,"ultimo_contato":"2026-11-19","proximo":"2026-11-23",
      "dias_sem_contato":3,"segundos_foco":0,"atrasos":1},
    "questoes":{"questoes":6,"questoes_feitas":4,"respostas":6,"acerto":0.25,"ultima_em":"2026-11-21 19:20:00"},
    "notas":[{"chave":"lp-crase","titulo":"Crase","versao":1,"revisoes":0,"ultima_revisao":null}],
    "materiais":[
      {
        "chave":"lp-crase-video","tipo":"video","titulo":"Crase: as 6 regras mais cobradas",
        "estudado_em":null}],
    "blocos":[
      {
        "data":"2026-11-19","bloco":"lp-crase","tipo":"teoria","titulo":"Crase: regra e exceções",
        "situacao":"atrasado","concluido_em":null},
      …],
    "mudancas":[{"id":300,"instante":"2026-11-22 20:41:33","ator":"dono","acao":"marcou"},…]}}
```

### `topico marcar`

*Escrita.* Dá um tópico por estudado: inteiro (sem `--parte`) ou uma parte dele (`--parte 2 --de 5`, o estudo em partes: um tópico fundo demais para um bloco só, que o plano divide e cada bloco cita com a parte, `"partes"` em [conteudo/plano.md](conteudo/plano.md)). O bloco de teoria ou de leitura concluído já marca os tópicos dele (e a parte, no estudo em partes): marque aqui o que o plano não cobre. O app mostra o tópico estudado, o em progresso ("Em progresso · 2/5", com partes feitas e outras não) e o por estudar. Com todas as partes, o tópico fica estudado, com a data da última; um tópico já estudado continua com a data dele. Um plano refeito em outro número de partes leva as já marcadas para o total novo (as que passam dele saem). A data é o dia de estudo de hoje, ou `--em`. Marque pelo que o dono fez e contou (a conversa, as questões, o estudo fora do plano); na dúvida, pergunte a ele. A marca passa a ser sua: um bloco reaberto não a tira.

```
mentoria-agente topico marcar CHAVE [--volta N] [--parte N --de TOTAL] [--em AAAA-MM-DD]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | o tópico (um item sem subitens) (obrigatório) |
| `--volta` | inteiro de 1 a 20 | a volta do estudo (ao marcar: a em andamento, ou a 1ª; ao desmarcar sem parte: todas) |
| `--parte` | inteiro | a parte estudada, com --de (sem as duas, o tópico inteiro) |
| `--de` | inteiro | o total de partes da volta (2 a 20; para marcar inteira, omita --parte e --de) |
| `--em` | data | o dia de estudo (padrão: hoje) |

```bash
mentoria-agente topico marcar concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal --parte 2 --de 5 --em 2026-11-24
```

```json
{
  "ok":true,"operacao":"topico marcar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":222,
  "resultado":{
    "topico":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal",
    "estudado_em":null,"voltas":0,"partes":{"feitas":1,"de":5,"ultima":"2026-11-24","volta":1}}}
```

Um item com subitens não se marca (marque os tópicos dele):

```json
{
  "ok":false,"operacao":"topico marcar",
  "erro":{
    "codigo":"dado_invalido",
    "mensagem":"erro ao marcar como concluído: o item tem subitens e não é marcável (item \"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase\")"}}
```

O diário conta cada parte (`marcou_parte`, `desmarcou_parte`, com a parte e o total em `detalhe`) com a `volta` no detalhe; completar a volta não gera outra linha `marcou`, pelo ator `agente`. A marca que vem de um bloco concluído entra pelo ator que concluiu (o `dono`, quase sempre), com `"plano": true` no `detalhe`.

### `topico desmarcar`

*Escrita.* Tira o estudado de um tópico: uma parte (`--parte`), ou o tópico e todas as partes (sem ela). Tirar uma parte tira também o estudado do tópico (ele deixa de ter todas). Para corrigir uma marca errada, ou quando o dono diz que não estudou. A desmarcação vale contra os blocos concluídos até ela: o plano só marca o tópico de novo quando outro bloco de estudo dele for concluído depois.

```
mentoria-agente topico desmarcar CHAVE [--volta N] [--parte N]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | o tópico (obrigatório) |
| `--volta` | inteiro de 1 a 20 | a volta do estudo (ao marcar: a em andamento, ou a 1ª; ao desmarcar sem parte: todas) |
| `--parte` | inteiro | só esta parte (sem ela, o tópico e todas as partes) |

```bash
mentoria-agente topico desmarcar concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal --parte 2
```

```json
{
  "ok":true,"operacao":"topico desmarcar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":223,
  "resultado":{
    "topico":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal",
    "estudado_em":null,"voltas":0,"partes":null}}
```

## Cronograma

O plano dos dias: ler, gravar e ajustar (o formato está em [conteudo/plano.md](conteudo/plano.md)).

### `cronograma`

*Leitura, lista paginada.* Os dias com plano, com um resumo de cada bloco. `tempo_estudado_segundos` é o tempo de estudo do dia (materiais estudados, respostas de treino, simulados entregues), o mesmo do `dia`.

```
mentoria-agente cronograma [--de AAAA-MM-DD] [--ate AAAA-MM-DD]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--de` | data | a partir desta data |
| `--ate` | data | até esta data |

```bash
mentoria-agente cronograma --de 2026-11-22 --ate 2026-11-29
```

```json
{
  "ok":true,"operacao":"cronograma","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":4,"proximo":null,
  "dados":[
    {
      "data":"2026-11-22","dia_semana":"dom","titulo":"Dia leve","plano":"replanejamento-2026-11-19",
      "blocos":3,"blocos_feitos":0,"minutos_previstos":135,"tarefas":6,"tarefas_feitas":0,
      "questoes_previstas":0,"questoes_feitas":0,"tempo_estudado_segundos":0,
      "lista":[
        {
          "bloco":"rev-erros","tipo":"revisao","titulo":"Erros do simulado","materia":null,
          "minutos":45,"adicional":0,"situacao":"planejado","tarefas":2,"tarefas_feitas":0,
          "concluido_em":null},
        …]},
    {
      "data":"2026-11-23","dia_semana":"seg","titulo":null,"plano":"semana-2026-11-23","blocos":3,
      "blocos_feitos":0,"minutos_previstos":145,"tarefas":5,"tarefas_feitas":0,
      "questoes_previstas":0,"questoes_feitas":0,"tempo_estudado_segundos":0,
      "lista":[
        {
          "bloco":"ce-contratos","tipo":"teoria","titulo":"Alteração e extinção dos contratos",
          "materia":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
          "minutos":75,"adicional":0,"situacao":"planejado","tarefas":2,"tarefas_feitas":0,
          "concluido_em":null},
        …]},
    …]}
```

### `dia`

*Leitura.* Um dia inteiro: cada bloco com a `situacao` (`planejado`, `concluido`, `atrasado`, `aguardando_correcao` (o passado em que o dono fez tudo e as discursivas esperam a correção: não é atraso), `aguardando_agente` (o mesmo, com um objetivo seu por fazer: conclua-o), `replanejado`, `descartado`), quem concluiu (`concluido_por`: `auto`, quando os itens terminaram (os objetivos contam); `agente`, um bloco sem itens, por `bloco concluir`; `dono`, só em registros antigos, do clique que o app não tem mais) e o andamento (`itens`, `itens_feitos`, `itens_aguardando`, `itens_agente`), os tópicos (cada um com a parte que o bloco estuda dele, `parte` e `de`, `null` no tópico inteiro, e `parte_estudada_em`, quando você deu essa parte por estudada), os materiais, as baterias e o andamento delas, as discursivas (cada uma com as `respostas`, as `pendentes` de correção e a `ultima` resposta: o `estado` `pendente`, `conferida` ou `corrigida`, a nota em pontos; `null` sem resposta), os objetivos (cada um com quem o `conclui`, a `descricao` e, nos seus, o nome do botão, `acao`, e o `pedido` que o app manda quando o dono clica nele, `null` no pedido genérico) e o tempo de estudo. Sem plano no dia: `nao_encontrado` (5). Para reescrever um dia, leia-o como arquivo (`v_crono_dia_json`, [conteudo/plano.md](conteudo/plano.md)).

```
mentoria-agente dia DATA
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `DATA` | posicional | obrigatório |

```bash
mentoria-agente dia 2026-11-24
```

```json
{
  "ok":true,"operacao":"dia","edital":"concordia-2026/analista-gestao-administrativa","revisao":321,
  "dados":{
    "data":"2026-11-24","dia_semana":"ter","titulo":null,"plano":"ajuste-2026-11-24","blocos":2,
    "blocos_feitos":0,"minutos_previstos":55,"tarefas":1,"tarefas_feitas":0,"questoes_previstas":6,
    "questoes_feitas":5,"tempo_estudado_segundos":0,
    "lista":[
      {
        "bloco":"lp-crase","ordem":0,"tipo":"questoes","titulo":"Crase: reforço","inicio":null,
        "minutos":40,"principal":0,"adicional":0,
        "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
        "situacao":"planejado","concluido_em":null,"concluido_por":null,"destino":null,"itens":1,
        "itens_feitos":0,"itens_aguardando":0,"itens_agente":0,"tempo_estudado_segundos":0,
        "topicos":[
          {
            "chave":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase",
            "rotulo":"Concordância, regência e crase › Crase","estudado_em":"2026-11-19",
            "parte":null,"de":null,"parte_estudada_em":null}],
        "materiais":[],
        "baterias":[
          {
            "chave":"bateria-lp-crase-reforco","titulo":"Reforço de crase","questoes":6,
            "questoes_feitas":5,"certas":2,"terminada_em":null}],
        "discursivas":[],
        "objetivos":[]},
      …]}}
```

Um bloco de escrita (tipo `discursiva`), de outro dia:

```json
{
  "bloco":"escrita-administracao","ordem":2,"tipo":"discursiva","titulo":"Escrita: parecer e redação",
  …,
  "discursivas":[
    {
      "chave":"cg-bioma-sc","tipo":"curta","titulo":"O bioma de Santa Catarina","respostas":2,
      "pendentes":1,
      "ultima":{"id":2,"estado":"conferida","veredito":null,"nota":null,"nota_max":null,"enviada_em":"2026-11-20 19:05:00"}},
    {
      "chave":"red-eficiencia-servicos","tipo":"redacao","titulo":"Eficiência e serviços ao cidadão",
      "respostas":1,"pendentes":0,
      "ultima":{"id":4,"estado":"corrigida","veredito":null,"nota":7.25,"nota_max":10.0,"enviada_em":"2026-11-21 20:30:00"}},
    {
      "chave":"peca-parecer-dispensa","tipo":"peca","titulo":"Parecer sobre dispensa de licitação",
      "respostas":0,"pendentes":0,"ultima":null}],
  "objetivos":[]}
```

Nos itens do bloco, `volta` identifica a volta planejada (nula para a primeira), ao lado de parte e total. O estudado da parte é consultado naquela volta.

### `dia definir`

*Escrita.* Grava os dias de um arquivo `concurseiro-cronograma` (`-` lê do stdin). Cada dia do arquivo substitui o dia inteiro no banco; o passado e o progresso do dono são protegidos. É o `importar` restrito a cronogramas, pelo campo `formato` do arquivo (outro formato é recusado).

```
mentoria-agente dia definir ARQUIVO|- [--lote]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--lote` | sem valor | (sem efeito: um arquivo só) |
| `ARQUIVO\|-` | posicional | obrigatório |

```bash
mentoria-agente dia definir dia-25.json
```

```json
{
  "ok":true,"operacao":"dia definir","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,
  "resultado":{
    "feito":"dias definidos",
    "resumo":"Importado: cronograma ajuste-2026-11-25 de claude — 1 dia novo, 0 alterados, 0 iguais, 0 apagados, 0 blocos descartados",
    "novos":{"n":1,"chaves":[{"tipo":"dia","chave":"2026-11-25"}]},"alterados":{"n":0,"chaves":[]},
    "iguais":{"n":0,"chaves":[]},"apagados":{"n":0,"chaves":[]},"concluidos":{"n":0,"chaves":[]},
    "reabertos":{"n":0,"chaves":[]}}}
```

### `dia antecipar`

*Escrita.* Traz os blocos de um dia futuro para o fim de hoje, quando o dono terminou o dia e quer estudar o seguinte (o botão "Antecipar o dia" do Cronograma pede isto ao agente). Numa transação: os blocos vêm na ordem, sem o horário (o dono estuda agora) e sem o `principal` se hoje já tem o dele; o bloco com progresso (concluído adiantado, tarefa feita, sessão de foco) fica no dia dele, e sem nenhum o dia antecipado fica **sem plano**. O resto do plano é seu: veja [o guia do plano, "Antecipar o dia"](conteudo/plano.md#antecipar-o-dia).

```
mentoria-agente dia antecipar [--autor claude|codex|gemini] --data AAAA-MM-DD
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--data` | data | o dia que vem para hoje (um dia futuro com blocos; obrigatório) |

```bash
mentoria-agente dia antecipar --data 2026-11-27
```

```json
{
  "ok":true,"operacao":"dia antecipar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":269,
  "resultado":{
    "feito":"dia antecipado",
    "resumo":"Importado: cronograma agente-20261126-200152 de claude — 0 dias novos, 2 alterados, 0 iguais, 0 apagados, 0 blocos descartados",
    "novos":{"n":0,"chaves":[]},"alterados":{"n":2,"chaves":[{"tipo":"dia","chave":"2026-11-26"},{"tipo":"dia","chave":"2026-11-27"}]},
    "iguais":{"n":0,"chaves":[]},"apagados":{"n":0,"chaves":[]},"concluidos":{"n":0,"chaves":[]},
    "reabertos":{"n":0,"chaves":[]},"renomeados":[{"chave":"rev-ce-2","era":"rev-ce"}]}}
```

A chave que hoje já tem (a revisão de cada dia, `rev-ce`) chega com um sufixo, o primeiro livre (`rev-ce-2`), e `renomeados` lista as trocadas. Recusas: o dia sem plano (`nao_encontrado`), hoje ou um dia que passou, um dia de folga e um dia cujos blocos já têm todos progresso (`dado_invalido`).

### `cronograma deslocar`

*Escrita.* A fila do plano anda (ou volta): o conteúdo de cada dia de estudo, de `--de` em diante, vai para os dias de estudo de `--para` em diante, na mesma ordem. Serve ao dia perdido (`--de` o primeiro dia que ficou para trás, `--para` o dia em que o estudo recomeça), à folga a mais ou à viagem (`--de` o primeiro dia sem estudo, `--para` o dia da volta: os do meio viram folga) e a puxar a fila de volta depois de "Antecipar o dia" (`--para` o dia que ficou sem plano). Como anda:

- **De hoje em diante** anda todo bloco sem progresso (concluído, tarefa feita, sessão de foco). **De um dia que passou**, só o atrasado: ele fica no dia dele como registro (`replanejado`), e o destino ganha um bloco igual com a `origem` apontando ele.
- **O que fica:** `--manter` segura tipos de bloco, dias inteiros (o dia fica como está e não recebe nada: uma véspera leve) e blocos. O padrão segura `simulado`, `correcao` e `outro`, o que tem data certa (o simulado do domingo, a análise da semana). Num destino, o que fica vem antes do que chega.
- **Os destinos** são, de `--para` em diante, os dias que também levam blocos e os dias sem plano (um buraco, ou depois do fim do plano: a fila termina em dias novos). A folga, o dia segurado e o dia só com o que fica não recebem nada, e o dia de hoje em diante que fica vazio vira folga.
- **O título e a nota do dia** ficam com a data (a véspera, a volta ao trabalho); a conferência avisa do dia com texto que mudou.
- A chave que o dia de destino já tem ganha um sufixo (`rev-ce-2`); com dois principais num dia, fica o primeiro.

Uma transação, pela importação de sempre (o passado e o progresso protegidos). Rode primeiro com `--simular`: mostra tudo sem gravar. O resultado traz o `mapa` (cada dia que levou blocos e para onde), os `mantidos` (o que `--manter` segurou no caminho) e o `relatorio`, a conferência do plano como ficou ([o guia do plano, "Replanejar e realocar"](conteudo/plano.md#replanejar-e-realocar)).

```
mentoria-agente cronograma deslocar [--autor claude|codex|gemini] --de AAAA-MM-DD --para AAAA-MM-DD [--manter LISTA] [--nota "TEXTO"] [--simular]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--de` | data | o primeiro dia cujo conteúdo anda (de um dia que passou, só os blocos atrasados) (obrigatório) |
| `--para` | data | o dia (hoje ou depois) que recebe o conteúdo de `--de`; os outros vêm atrás, na ordem (obrigatório) |
| `--manter` | texto | o que fica onde está, separado por vírgulas: tipos de bloco, dias `AAAA-MM-DD` e blocos `AAAA-MM-DD/chave` (padrão: `simulado,correcao,outro`; `nada`: tudo anda) |
| `--nota` | texto | o porquê, na nota do plano (até 2000) |
| `--simular` | sem valor | ensaia: mostra o resultado e a conferência sem gravar nada |

O dono perdeu 19 e 20/11 e recomeça hoje (22/11); o simulado de 23/11 e a análise de 24/11 ficam:

```bash
mentoria-agente cronograma deslocar --de 2026-11-19 --para 2026-11-22 --simular
```

```json
{
  "ok":true,"operacao":"cronograma deslocar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":298,
  "resultado":{
    "feito":"ensaio: nada foi gravado","gravado":false,
    "resumo":"Importado: cronograma agente-20261122-100000 de claude — 2 dias novos, 3 alterados, 0 iguais, 0 apagados, 0 blocos descartados",
    "novos":{"n":2,"chaves":[{"tipo":"dia","chave":"2026-11-26"},…]},
    "alterados":{"n":3,"chaves":[{"tipo":"dia","chave":"2026-11-22"},…]},
    "iguais":{"n":0,"chaves":[]},"apagados":{"n":0,"chaves":[]},"concluidos":{"n":0,"chaves":[]},
    "reabertos":{"n":0,"chaves":[]},
    "mapa":[{"de":"2026-11-19","para":"2026-11-22"},{"de":"2026-11-20","para":"2026-11-24"},…],
    "mantidos":["2026-11-23/simulado-1","2026-11-24/analise"],
    "relatorio":{
      "dias":[
        {
          "data":"2026-11-22","minutos":105,"antes":75,
          "blocos":[{"chave":"rev-lp","de":"2026-11-19/rev-lp"},{"chave":"lp-tipologia","de":"2026-11-19/lp-tipologia"}]},
        {
          "data":"2026-11-24","minutos":110,"antes":75,
          "blocos":[{"chave":"analise","de":null},{"chave":"rev-lp","de":"2026-11-20/rev-lp"},…]},
        …],
      "vagos":[],"novos":["2026-11-26","2026-11-27"],"fim":{"antes":"2026-11-25","depois":"2026-11-27"},
      "etapa":null,"renomeados":[],"atrasados":{"blocos":0,"minutos":0,"lista":[]},
      "avisos":[
        {
          "tipo":"revisao_longe","data":"2026-11-18",
          "mensagem":"a primeira revisão do estudo 2026-11-18/lp-crase só vem em 2026-11-22, 4 dias depois"},
        {"tipo":"carga","data":"2026-11-22","mensagem":"2026-11-22 fica com 105 min; tinha 75"},
        …,
        {
          "tipo":"nota","data":"2026-11-24",
          "mensagem":"2026-11-24 mudou, e o título (\"Análise da semana\") do dia ficou com a data: confira se ainda vale"}]}}}
```

Recusas (`dado_invalido`, com todas as `falhas`): `--para` antes de hoje, `--de` igual a `--para`, nada que ande de `--de` em diante, nada que mude (sem um dia sem plano de `--para` em diante, a fila não volta: a folga não recebe nada) e um elemento de `--manter` que não é tipo, dia nem bloco. Uma recusa da importação (um dia que mudou enquanto isso, `conflito`) vem com as `falhas` e o `documento` gerado, os dias reescritos em ordem.

### `cronograma realocar`

*Escrita.* A realocação livre: você diz quais blocos vão em cada dia, pela referência `"AAAA-MM-DD/chave"` de cada bloco do plano (a mesma da `origem`), e a ferramenta monta os dias inteiros e grava numa transação, pela importação de sempre. Serve para o que o deslocamento não faz: espalhar os atrasados, aliviar um dia pesado, trocar dias, juntar blocos do mesmo assunto num só, tirar ou descartar. O arquivo (ou o stdin, com `-`):

```json
{
  "nota": "O porquê, na nota do plano",
  "dias": [
    { "data": "2026-11-22",
      "blocos": [
        "2026-11-19/lp-tipologia",
        { "de": "2026-11-24/lp-tipologia-2", "minutos": 50, "inicio": null },
        { "juntar": ["2026-11-25/rev-lp", "2026-11-20/rev-lp"], "titulo": "Revisão de Português" },
        { "chave": "conversa", "tipo": "outro", "titulo": "Combinar a semana", "minutos": 15 } ] },
    { "data": "2026-11-27", "titulo": "Viagem", "blocos": [] }
  ],
  "remover": ["2026-11-26/lp-treino"],
  "descartar": [{ "data": "2026-11-20", "bloco": "lp-figuras", "motivo": "Figuras caiu bem na triagem: 4 de 4." }]
}
```

- **Cada dia de `dias`** (de hoje em diante) é reescrito inteiro, com os blocos na ordem dada; o `titulo` e a `nota` do dia, se vierem (`null` tira), senão os que ele tinha. O bloco dele com progresso, ou descartado na mesma realocação, fica mesmo sem ser citado, na frente.
- **A referência** a um bloco de hoje em diante o **move**: o dia de onde ele sai é reescrito sem ele (sem nenhum bloco, vira folga). A um bloco **atrasado** de um dia que passou o **retoma**: ele fica no dia dele como registro (`replanejado`) e vai um bloco igual, com a `origem` apontando ele. O bloco feito, o já retomado e o descartado não se retomam.
- **`{"de": ref, ...}`** é o bloco citado com campos trocados: os do formato do bloco ([conteudo/plano.md](conteudo/plano.md#o-formato)); `null` tira o campo (`"inicio": null`).
- **`{"juntar": [ref, ref, ...], ...}`** junta blocos num só (um assunto, um bloco): o primeiro é a base (a chave, o tipo, o título e o horário), os minutos somam, a nota e o simulado são os do primeiro que tem, e as listas (`edital`, `partes`, `materiais`, `baterias`, `discursivas`, `objetivo`, `origem` e `tarefas`) se unem na ordem. Os campos ao lado trocam o resultado.
- **Um objeto sem `de` nem `juntar`** é um bloco novo, como no arquivo de cronograma.
- **`remover`** tira do plano blocos de hoje em diante (o de um dia que passou se descarta); **`descartar`**, como no arquivo de cronograma, registra a decisão de não fazer um bloco de hoje ou de um dia que passou.
- **Nada se perde:** cada bloco de um dia de `dias` precisa ir para algum lugar (um dia, uma junção ou `remover`), e cada bloco vai para um lugar só.
- A chave que o dia já tem ganha um sufixo (`rev-ce-2`); com dois principais num dia, fica o primeiro.

Rode primeiro com `--simular`. O resultado é o da importação com o `relatorio`, a mesma conferência do `cronograma deslocar`.

```
mentoria-agente cronograma realocar [--autor claude|codex|gemini] ARQUIVO|- [--simular]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--simular` | sem valor | ensaia: mostra o resultado e a conferência sem gravar nada |
| `ARQUIVO\|-` | posicional | obrigatório |

O dono perdeu 19 e 20/11: a tipologia vem hoje (22/11), e as figuras, num bloco só em 25/11, com a revisão de tipologia junto da de 25/11; a revisão de figuras de 22/11 vai para depois do estudo delas.

```json
{
  "nota": "Perdi 19 e 20/11: a tipologia vem hoje; as figuras, num bloco só em 25/11",
  "dias": [
    { "data": "2026-11-22",
      "blocos": ["2026-11-19/rev-lp", "2026-11-19/lp-tipologia", "2026-11-22/lp-crase-2"] },
    { "data": "2026-11-25",
      "blocos": [
        { "juntar": ["2026-11-25/rev-lp", "2026-11-20/rev-lp"], "minutos": 25 },
        { "juntar": ["2026-11-20/lp-figuras", "2026-11-25/lp-figuras-2"], "titulo": "Figuras de linguagem" } ] },
    { "data": "2026-11-26", "blocos": ["2026-11-22/rev-lp"] }
  ]
}
```

```bash
mentoria-agente cronograma realocar realocacao.json --simular
```

```json
{
  "ok":true,"operacao":"cronograma realocar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":298,
  "resultado":{
    "feito":"ensaio: nada foi gravado","gravado":false,
    "resumo":"Importado: cronograma agente-20261122-100000 de claude — 1 dia novo, 2 alterados, 0 iguais, 0 apagados, 0 blocos descartados",
    "novos":{"n":1,"chaves":[{"tipo":"dia","chave":"2026-11-26"}]},
    "alterados":{"n":2,"chaves":[{"tipo":"dia","chave":"2026-11-22"},…]},
    "iguais":{"n":0,"chaves":[]},"apagados":{"n":0,"chaves":[]},"concluidos":{"n":0,"chaves":[]},
    "reabertos":{"n":0,"chaves":[]},
    "relatorio":{
      "dias":[
        {
          "data":"2026-11-22","minutos":165,"antes":75,
          "blocos":[{"chave":"rev-lp","de":"2026-11-19/rev-lp"},{"chave":"lp-tipologia","de":"2026-11-19/lp-tipologia"},{"chave":"lp-crase-2","de":null}]},
        {
          "data":"2026-11-25","minutos":165,"antes":75,
          "blocos":[{"chave":"rev-lp","de":["2026-11-25/rev-lp","2026-11-20/rev-lp"]},{"chave":"lp-figuras","de":["2026-11-20/lp-figuras","2026-11-25/lp-figuras-2"]}]},
        {"data":"2026-11-26","minutos":15,"antes":null,"blocos":[{"chave":"rev-lp","de":"2026-11-22/rev-lp"}]}],
      "vagos":[],"novos":["2026-11-26"],"fim":{"antes":"2026-11-25","depois":"2026-11-26"},"etapa":null,
      "renomeados":[],"atrasados":{"blocos":0,"minutos":0,"lista":[]},
      "avisos":[
        {
          "tipo":"revisao_longe","data":"2026-11-18",
          "mensagem":"a primeira revisão do estudo 2026-11-18/lp-crase só vem em 2026-11-22, 4 dias depois"},
        {"tipo":"carga","data":"2026-11-22","mensagem":"2026-11-22 fica com 165 min; tinha 75"},
        {"tipo":"carga","data":"2026-11-25","mensagem":"2026-11-25 fica com 165 min; tinha 75"}]}}}
```

Uma recusa traz todas as falhas de uma vez, com o caminho na realocação (até 51); nada é gravado:

```json
{
  "ok":false,"operacao":"cronograma realocar",
  "erro":{
    "codigo":"dado_invalido",
    "mensagem":"realocação recusada, nada foi gravado: \"2026-11-19/lp-tipologia\" aparece mais de uma vez: cada bloco vai para um lugar só",
    "falhas":[
      {
        "caminho":"dias[0].blocos[1]","codigo":"regra",
        "mensagem":"\"2026-11-19/lp-tipologia\" aparece mais de uma vez: cada bloco vai para um lugar só"},
      {
        "caminho":"dias[0].blocos","codigo":"regra",
        "mensagem":"o bloco \"2026-11-22/lp-crase-2\" ficaria sem lugar: ponha a referência dele num dia ou em \"remover\""},
      …]}}
```

Os códigos das falhas: `formato` (a realocação, um dia ou um bloco fora da forma), `campo` (um campo desconhecido), `passado` (um dia que passou em `dias`, ou um bloco dele em `remover`), `referencia` (um bloco que não está no plano), `regra` (a referência repetida, o bloco que não se retoma, o que ficaria sem lugar) e `protegido` (um bloco com progresso fora do dia dele). Uma recusa da importação (um campo trocado fora do formato, um dia que mudou enquanto isso) vem com as `falhas` e o `documento` gerado, os dias reescritos em ordem.

### `bloco mover`

*Escrita.* Move um bloco para outro dia (e a posição nele) sem reescrever o arquivo: lê os dias, muda e reimporta os afetados numa transação. O passado não muda: um bloco **atrasado** de um dia que passou é **retomado**, ele fica no dia dele como registro (`replanejado`) e o destino ganha um bloco igual, com a `origem` apontando ele (o mesmo de [`cronograma realocar`](#cronograma-realocar), com o `relatorio` no resultado; o destino pode ser um dia sem plano). O bloco feito, o retomado e o descartado não se retomam.

```
mentoria-agente bloco mover [--autor claude|codex|gemini] --data AAAA-MM-DD --bloco CHAVE --para AAAA-MM-DD [--posicao N]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--data` | data | o dia do bloco (obrigatório) |
| `--bloco` | texto | a chave do bloco (obrigatório) |
| `--para` | data | o dia de destino (obrigatório) |
| `--posicao` | inteiro | a posição no dia de destino (1 = primeiro; padrão: no fim) |

```bash
mentoria-agente bloco mover --data 2026-11-23 --bloco rev-crase --para 2026-11-24 --posicao 1
```

```json
{
  "ok":true,"operacao":"bloco mover","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":323,
  "resultado":{
    "feito":"bloco movido",
    "resumo":"Importado: cronograma agente-20261122-210756 de claude — 0 dias novos, 2 alterados, 0 iguais, 0 apagados, 0 blocos descartados",
    "novos":{"n":0,"chaves":[]},"alterados":{"n":2,"chaves":[{"tipo":"dia","chave":"2026-11-23"},…]},
    "iguais":{"n":0,"chaves":[]},"apagados":{"n":0,"chaves":[]},"concluidos":{"n":0,"chaves":[]},
    "reabertos":{"n":0,"chaves":[]}}}
```

### `bloco remover`

*Destrutiva.* Tira um bloco do dia (destrutiva). Um bloco com progresso do dono é protegido: replaneje em vez de remover.

```
mentoria-agente bloco remover [--autor claude|codex|gemini] --data AAAA-MM-DD --bloco CHAVE
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--data` | data | o dia do bloco (obrigatório) |
| `--bloco` | texto | a chave do bloco (obrigatório) |

```bash
mentoria-agente bloco remover --data 2026-11-24 --bloco lp-crase
```

```json
{
  "ok":true,"operacao":"bloco remover","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,
  "resultado":{
    "feito":"bloco removido",
    "resumo":"Importado: cronograma agente-20261122-210756 de claude — 0 dias novos, 1 alterado, 0 iguais, 0 apagados, 0 blocos descartados",
    "novos":{"n":0,"chaves":[]},"alterados":{"n":1,"chaves":[{"tipo":"dia","chave":"2026-11-24"}]},
    "iguais":{"n":0,"chaves":[]},"apagados":{"n":0,"chaves":[]},"concluidos":{"n":0,"chaves":[]},
    "reabertos":{"n":0,"chaves":[]}}}
```

### `bloco concluir`

*Escrita.* Conclui um bloco **sem itens** (nenhum material, bateria, discursiva, simulado ou nota de revisão ligado a ele: uma correção de simulado feita no chat, uma conversa, um bloco que o dono cumpriu fora do app), com a nota que o dono vê no selo. O bloco com itens conclui sozinho quando todos terminam (o material estudado, a bateria respondida, a discursiva corrigida, o simulado entregue, a nota revisada desde o dia do bloco); para ele, a operação é recusada com o que falta. Converse com o dono antes: concluir é dizer que o bloco foi feito.

```
mentoria-agente bloco concluir --data AAAA-MM-DD --bloco CHAVE [--nota "TEXTO"]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--data` | data | o dia do bloco (obrigatório) |
| `--bloco` | texto | a chave do bloco (um bloco sem itens) (obrigatório) |
| `--nota` | texto | por que conclui (até 300; o dono vê no selo) |

```bash
mentoria-agente bloco concluir --data 2026-11-25 --bloco rev-contratos --nota "Revisamos no chat"
```

```json
{
  "ok":true,"operacao":"bloco concluir","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":110,
  "resultado":{"data":"2026-11-25","bloco":"rev-contratos","concluido":true}}
```

Um bloco com itens:

```json
{
  "ok":false,"operacao":"bloco concluir",
  "erro":{
    "codigo":"dado_invalido",
    "mensagem":"o bloco \"ce-fiscalizacao\" de 2026-11-25 tem 6 itens (4 feitos) e conclui sozinho quando todos terminam: o material estudado, a bateria respondida, a discursiva corrigida, o simulado entregue, a nota revisada, o objetivo feito"}}
```

### `bloco reabrir`

*Escrita.* Reabre um bloco sem itens que o agente concluiu (por engano, ou o dono não fez). O com itens não se reabre: ele volta sozinho quando um item deixa de estar feito (um material desmarcado).

```
mentoria-agente bloco reabrir --data AAAA-MM-DD --bloco CHAVE
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--data` | data | o dia do bloco (obrigatório) |
| `--bloco` | texto | a chave do bloco (um bloco sem itens) (obrigatório) |

```bash
mentoria-agente bloco reabrir --data 2026-11-25 --bloco rev-contratos
```

```json
{
  "ok":true,"operacao":"bloco reabrir","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":111,
  "resultado":{"data":"2026-11-25","bloco":"rev-contratos","concluido":false}}
```

### `objetivo concluir`

*Escrita.* Conclui um objetivo que só o agente conclui (`"conclui": "agente"`), com uma nota curta que aparece sob ele no app. Os objetivos do dono não.

```
mentoria-agente objetivo concluir [--autor claude|codex|gemini] --data AAAA-MM-DD --bloco CHAVE --tarefa CHAVE [--nota "TEXTO"]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--data` | data | o dia do bloco (obrigatório) |
| `--bloco` | texto | a chave do bloco (obrigatório) |
| `--tarefa` | texto | a chave do objetivo (obrigatório) |
| `--nota` | texto | o aviso ao dono sob o objetivo: o que você fez, em poucas linhas (até 1000, markdown) |

```bash
mentoria-agente objetivo concluir --data 2026-11-24 --bloco conversa --tarefa discutir --nota "Combinamos manter as revisões de 7 e 21 dias"
```

```json
{
  "ok":true,"operacao":"objetivo concluir","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,
  "resultado":{
    "feito":"objetivo concluído",
    "resumo":"Importado: conclusões de claude — 1 concluída, 0 reabertas, 0 iguais",
    "novos":{"n":0,"chaves":[]},"alterados":{"n":0,"chaves":[]},"iguais":{"n":0,"chaves":[]},
    "apagados":{"n":0,"chaves":[]},
    "concluidos":{"n":1,"chaves":[{"tipo":"objetivo","chave":"2026-11-24/conversa/discutir"}]},
    "reabertos":{"n":0,"chaves":[]}}}
```

## Materiais

Os vídeos, PDFs e textos ligados ao edital ([conteudo/materiais.md](conteudo/materiais.md)).

### `materiais`

*Leitura, lista paginada.* Os materiais ligados ao edital: por matéria, tópico (inclui o que está abaixo dele), tipo, estudado ou busca no título ou na descrição.

```
mentoria-agente materiais [--materia CHAVE] [--topico CHAVE] [--tipo CHAVE] [--estudado sim|nao] [--busca TEXTO]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--materia` | texto | chave da matéria |
| `--topico` | texto | chave de um item do edital (vale para tudo abaixo dele) |
| `--tipo` | texto | tipo do material (video, pdf, livro, site, ...) |
| `--estudado` | `sim` · `nao` | só os estudados (sim) ou os por estudar (nao) |
| `--busca` | texto | texto no título ou na descrição |

```bash
mentoria-agente materiais --materia concordia-2026/analista-gestao-administrativa/lingua-portuguesa --limite 1
```

```json
{
  "ok":true,"operacao":"materiais","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":3,"proximo":"303a6c702d636f6e636f7264616e6369612d76657262616c2d766964656f",
  "dados":[
    {
      "chave":"lp-concordancia-verbal-video",
      "item":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/concordancia/verbal",
      "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa","tipo":"video",
      "titulo":"Concordância verbal: teoria e questões","link":"https://youtu.be/jdqhnVUvqOc",
      "segundos":2975,"estudado_em":null}]}
```

### `material`

*Leitura.* Um material por inteiro: o link, a duração, a descrição, o cache do YouTube, quem cadastrou e quando o dono o estudou.

```
mentoria-agente material CHAVE
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | obrigatório |

```bash
mentoria-agente material ce-lrf-lei
```

```json
{
  "ok":true,"operacao":"material","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "chave":"ce-lrf-lei",
    "item":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-financeira/responsabilidade-fiscal",
    "materia":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
    "materia_nome":"Conhecimentos Específicos",
    "grupo":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-financeira/responsabilidade-fiscal",
    "assunto":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-financeira",
    "tipo":"outro","titulo":"Lei Complementar 101/2000, de Responsabilidade Fiscal",
    "link":"https://www.planalto.gov.br/ccivil_03/leis/lcp/lcp101.htm","origem":"planalto.gov.br",
    "segundos":null,"duracao":null,
    "descricao":"Texto oficial no Planalto. O edital cobra a responsabilidade na gestão fiscal conforme esta lei.",
    "youtube_titulo":null,"youtube_canal":null,"youtube_situacao":null,"autor":"claude",
    "criado_em":"2026-11-22 20:40:17","alterado_em":"2026-11-22 20:40:17","estudado_em":null,
    "proprio":false}}
```

`proprio` é `true` no material feito por você, o PDF em `brain/materiais` (o link `materiais/<chave>.pdf`; a origem, `Feito pelo agente`).

### `material pdf`

*Escrita (grava arquivos, não o banco).* Imprime o material que você escreveu em `<brain>/materiais/<chave>/material.html` no PDF do MentorIA, em duas versões: a **clara** em `<brain>/materiais/<chave>.pdf` e a **escura** em `<brain>/materiais/<chave>.escuro.pdf`, com as cores dos dois temas do app. O link do cadastro é sempre `materiais/<chave>.pdf`, e o app abre a versão do tema em que está (a outra, se só houver uma): o aluno que usa o app no escuro lê o material no escuro. Cada versão leva o desenho do app (o tema, `temas/claro.css` ou `temas/escuro.css`, os `css/` do modelo e os `.css` da pasta do material, o `js/material.js`, que monta a estrutura da apostila, o sumário, o cabeçalho com o capítulo, a numeração, os gráficos, o gabarito, as notas, o glossário e o índice, as fontes Literata, Inter e JetBrains Mono, os ícones do app e a marca), em A4, com os marcadores do PDF (as partes, os capítulos e as seções, na navegação do leitor). Uma apostila de centenas de páginas sai em segundos. O modelo, os blocos, os temas e como calibrar o desenho estão em [modelos/material/README.md](modelos/material/README.md).

Imprime com um navegador Chromium do sistema, sem janela (Chrome, Chromium, Edge ou Brave; outro caminho em `MENTORIA_NAVEGADOR`), uma versão de cada vez; nada de fora do HTML carrega (CSS, fonte ou imagem por caminho ou pela web) e um script seu não roda (só o do modelo): figuras são SVG no próprio HTML ou imagem `data:`. Imprimir de novo troca os PDFs (só depois de todas as versões darem certo: uma falha deixa as de antes); o material cadastrado continua o mesmo.

```
mentoria-agente material pdf CHAVE [--tema claro|escuro]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | obrigatório: a chave do material (a-z, 0-9 e hífen, até 64), o nome da pasta e dos PDFs |
| `--tema` | `claro`, `escuro` | só esta versão; a outra, de uma impressão anterior, é apagada (ficaria velha), e o app abre a que existe. Sem ele, as duas (o normal) |

```bash
mentoria-agente material pdf ce-recurso-administrativo
```

```json
{
  "ok":true,"operacao":"material pdf","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":215,
  "resultado":{
    "link":"materiais/ce-recurso-administrativo.pdf",
    "versoes":[
      {"tema":"claro",
       "pdf":"/home/dahaka/.local/share/concurseiro/brain/materiais/ce-recurso-administrativo.pdf",
       "paginas":4,"bytes":118412},
      {"tema":"escuro",
       "pdf":"/home/dahaka/.local/share/concurseiro/brain/materiais/ce-recurso-administrativo.escuro.pdf",
       "paginas":4,"bytes":118530}],
    "navegador":"/usr/bin/chromium","aviso":null}}
```

Depois, confira as páginas das versões; o `link` vai no cadastro do material ([materiais.md](conteudo/materiais.md#materiais-feitos-por-você)). Erros: a chave inválida ou um `--tema` que não existe (código 2, `uso`); o `material.html` que não existe ou o modelo que falta no brain (5, `nao_encontrado`: rode `brain preparar`); nenhum navegador achado (5, com o que fazer); o navegador que falha ou passa de 2 minutos numa versão (6, com a versão e a mensagem dele). `aviso` diz quando faltam fontes do modelo (o PDF sai com as do sistema).

## Notas

As notas de revisão ([conteudo/notas.md](conteudo/notas.md)).

### `notas`

*Leitura, lista paginada.* As notas sem o texto: tipo, título, tópicos, versão, tamanho, revisões do dono, favorita e quando foi aberta. `--mudou-desde-revisao` acha as que mudaram depois da última revisão.

```
mentoria-agente notas [--materia CHAVE] [--topico CHAVE] [--revisada sim|nao] [--favorita] [--mudou-desde-revisao] [--busca TEXTO]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--materia` | texto | chave da matéria |
| `--topico` | texto | chave de um item do edital (vale para tudo abaixo dele) |
| `--revisada` | `sim` · `nao` | a versão atual já foi revisada (sim) ou não (nao) |
| `--favorita` | sem valor | só as favoritas |
| `--mudou-desde-revisao` | sem valor | revisadas numa versão anterior à atual |
| `--busca` | texto | texto no título |

```bash
mentoria-agente notas --limite 1
```

```json
{
  "ok":true,"operacao":"notas","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":6,"proximo":"303a63652d64697370656e73612d696e657869676962696c6964616465",
  "dados":[
    {
      "chave":"ce-dispensa-inexigibilidade","tipo":"comparacao",
      "titulo":"Dispensa × inexigibilidade de licitação",
      "materia":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
      "topicos":1,"versao":1,"caracteres":2341,"revisoes":0,"ultima_revisao":null,
      "versao_revisada":null,"favorita_em":null,"aberta_em":null}]}
```

### `nota`

*Leitura.* Uma nota com os itens do edital; o markdown só com `--conteudo`, as versões com `--versoes`.

```
mentoria-agente nota CHAVE [--conteudo] [--versoes]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--conteudo` | sem valor | com o markdown da versão atual |
| `--versoes` | sem valor | com o histórico de versões |
| `CHAVE` | posicional | obrigatório |

```bash
mentoria-agente nota lp-crase --conteudo
```

```json
{
  "ok":true,"operacao":"nota","edital":"concordia-2026/analista-gestao-administrativa","revisao":321,
  "dados":{
    "chave":"lp-crase","tipo":"base","titulo":"Crase",
    "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
    "materia_nome":"Língua Portuguesa",
    "principal":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase",
    "topicos":1,"versao":1,"caracteres":3314,"imagens":0,"revisoes":0,"primeira_revisao":null,
    "ultima_revisao":null,"versao_revisada":null,"favorita_em":null,"aberta_em":null,
    "primeira_abertura":null,"autor":"claude","criado_em":"2026-11-22 20:40:17",
    "alterado_em":"2026-11-22 20:40:17",
    "itens":[
      {
        "item":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase",
        "rotulo":"Concordância, regência e crase › Crase","principal":1}],
    "markdown":"# Crase\n\n**Objetivo:** decidir em poucos segundos se um \"a\" leva acento grave, pelo teste da troca e pelos\ncasos fixos.\n…"}}
```

## Questões e desempenho

As questões, as respostas do dono e o acerto ([conteudo/questoes.md](conteudo/questoes.md)).

### `questoes`

*Leitura, lista paginada.* As questões em resumo (o enunciado cortado em 160 caracteres, as alternativas, as respostas, a primeira e a última certas). `--acertou` olha a primeira tentativa.

```
mentoria-agente questoes [--materia CHAVE] [--topico CHAVE] [--bateria CHAVE] [--respondida sim|nao] [--acertou sim|nao] [--dificuldade facil|media|dificil] [--marcada] [--busca TEXTO] [--origem gerada|real|adaptada|usuario]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--materia` | texto | chave da matéria |
| `--topico` | texto | chave de um item do edital (vale para tudo abaixo dele) |
| `--bateria` | texto | chave de uma bateria |
| `--respondida` | `sim` · `nao` | já respondida (sim) ou nunca respondida (nao) |
| `--acertou` | `sim` · `nao` | a primeira tentativa foi certa (sim) ou errada (nao) |
| `--dificuldade` | `facil` · `media` · `dificil` | dificuldade estimada |
| `--marcada` | sem valor | só as marcadas pelo dono |
| `--busca` | texto | texto da questão: enunciado, alternativas, explicações, chave, tópicos, banca, órgão, fonte, ano (não os campos de valor fixo: formato, gabarito, dificuldade, origem, estado) |
| `--origem` | `gerada` · `real` · `adaptada` · `usuario` | origem da questão |

```bash
mentoria-agente questoes --respondida sim --acertou nao --limite 1
```

```json
{
  "ok":true,"operacao":"questoes","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":7,"proximo":"303a63652d7072696e636970696f732d3035",
  "dados":[
    {
      "chave":"ce-principios-05","formato":"multipla","estado":"validada","origem":"gerada",
      "dificuldade":"facil",
      "materia":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
      "assunto":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-publica",
      "topico":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-publica/principios-constitucionais",
      "enunciado":"Qual dos princípios abaixo NÃO está expresso no caput do art. 37 da Constituição Federal para a administração pública?",
      "alternativas":[{"letra":"A","texto":"Legalidade","explicacao":"Está no caput do art. 37."},…],
      "respostas":1,"primeira_certa":0,"ultima_certa":0,"ultima_em":"2026-11-19 21:00:00",
      "marcada_em":null,"versao":1}]}
```

### `questao`

*Leitura.* Uma questão por inteiro: o enunciado, o gabarito, as explicações das alternativas, a validação, cada tentativa do dono e as versões.

```
mentoria-agente questao CHAVE
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | obrigatório |

```bash
mentoria-agente questao lp-crase-01
```

```json
{
  "ok":true,"operacao":"questao","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "questao":{
      "chave":"lp-crase-01","formato":"multipla",
      "enunciado":"Assinale a alternativa em que o sinal indicativo de crase foi empregado de acordo com a norma-padrão.",
      "gabarito":"C",
      "explicacao":"A crase é a fusão da preposição \"a\" com o artigo feminino \"a\". Só ocorre quando o termo regido exige \"a\" e a palavra seg…",
      "dificuldade":"facil","origem":"gerada","estado":"validada",
      "validacao":"Conferida pelo autor contra a norma-padrão (regência de enviar; regras gerais da crase).",
      "validada_em":"2026-11-19",
      "itens":[
        "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase"],
      "alternativas":[
        {
          "letra":"A","texto":"Entregamos o convite à todos os servidores.",
          "explicacao":"Errada: \"todos\" é masculino plural e não aceita o artigo feminino \"a\"; escreve-se \"a todos\", sem crase."},
        …]},
    "estado":"validada","origem":"gerada","versao":1,
    "topico":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase",
    "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa","respostas":3,
    "acertos":2,"primeira_certa":0,"ultima_certa":1,"marcada_em":null,
    "validacao":"Conferida pelo autor contra a norma-padrão (regência de enviar; regras gerais da crase).",
    "tentativas":[
      {
        "id":1,"numero":1,"resposta":"A","certa":0,"segundos":0,"dificuldade_percebida":null,
        "contexto":"treino","bateria":"bateria-lp-crase-reforco","sessao":null,
        "respondida_em":"2026-11-21 19:00:00"},
      …],
    "versoes":[{"versao":1,"motivo":null,"autor":"claude","alterado_em":"2026-11-22 20:40:17"}]}}
```

### `tentativas`

*Leitura, lista paginada.* Cada resposta do dono, uma por linha (são imutáveis). `primeira` marca a primeira tentativa da questão; `contexto` é `treino` ou `simulado`.

```
mentoria-agente tentativas [--de AAAA-MM-DD] [--ate AAAA-MM-DD] [--materia CHAVE] [--topico CHAVE] [--bateria CHAVE] [--simulado CHAVE] [--certa sim|nao]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--de` | data | a partir do dia de estudo |
| `--ate` | data | até o dia de estudo |
| `--materia` | texto | chave da matéria |
| `--topico` | texto | chave de um item do edital (vale para tudo abaixo dele) |
| `--bateria` | texto | chave de uma bateria |
| `--simulado` | texto | chave de um simulado |
| `--certa` | `sim` · `nao` | só as certas (sim) ou só as erradas (nao) |

```bash
mentoria-agente tentativas --certa nao --limite 1
```

```json
{
  "ok":true,"operacao":"tentativas","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":7,"proximo":"303a303030303030303030303031",
  "dados":[
    {
      "id":1,"questao":"lp-crase-01","numero":1,"primeira":1,"resposta":"A","certa":0,"segundos":0,
      "dificuldade_percebida":null,"contexto":"treino","bateria":"bateria-lp-crase-reforco",
      "sessao":null,"respondida_em":"2026-11-21 19:00:00","dia":"2026-11-21",
      "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
      "topico":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase"}]}
```

### `desempenho`

*Leitura.* O acerto agregado sem ler as tentativas uma a uma, por matéria, tópico, semana ou dificuldade. `amostra_suficiente` é falso com menos de 8 questões distintas: não conclua nada de um acerto assim. Sem `--de`/`--ate` a resposta sai das contas prontas (milissegundos com qualquer volume; por dificuldade, uma conta por questão); com um período, das respostas dele, uma a uma (o mesmo número para o mesmo período: as contas são exatas).

```
mentoria-agente desempenho --por materia|topico|semana|dificuldade [--de AAAA-MM-DD] [--ate AAAA-MM-DD] [--materia CHAVE]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--por` | `materia` · `topico` · `semana` · `dificuldade` | como agrupar (obrigatório) |
| `--de` | data | a partir do dia de estudo |
| `--ate` | data | até o dia de estudo |
| `--materia` | texto | só esta matéria (chave) |

```bash
mentoria-agente desempenho --por materia --limite 1
```

```json
{
  "ok":true,"operacao":"desempenho","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":2,"proximo":null,
  "dados":[
    {
      "grupo":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
      "nome":"Conhecimentos Específicos","questoes_feitas":2,"respostas":2,"acerto":0.5,
      "acerto_ultima":0.5,"amostra_suficiente":false,"segundos":0}]}
```

### `erros`

*Leitura, lista paginada.* As questões erradas com a resposta dada, o gabarito e o tópico: do último simulado (`--simulado ultimo`), de uma bateria, de uma matéria ou desde uma data. A matéria-prima das notas de revisão e das baterias de reforço.

```
mentoria-agente erros [--simulado CHAVE] [--bateria CHAVE] [--materia CHAVE] [--desde AAAA-MM-DD]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--simulado` | texto | "ultimo" (o último entregue) ou a chave de um simulado |
| `--bateria` | texto | chave de uma bateria |
| `--materia` | texto | chave da matéria |
| `--desde` | data | a partir do dia de estudo |

```bash
mentoria-agente erros --bateria bateria-lp-crase-reforco --limite 1
```

```json
{
  "ok":true,"operacao":"erros","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":3,"proximo":"303a303030303030303030303031",
  "dados":[
    {
      "tentativa":1,"questao":"lp-crase-01","numero":1,"resposta":"A","gabarito":"C",
      "dia":"2026-11-21","contexto":"treino","bateria":"bateria-lp-crase-reforco","sessao":null,
      "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
      "topico":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase",
      "rotulo":"Concordância, regência e crase › Crase","dificuldade":"facil",
      "enunciado":"Assinale a alternativa em que o sinal indicativo de crase foi empregado de acordo com a norma-padrão."}]}
```

## Baterias e simulados

Os conjuntos de questões do plano e as provas cronometradas.

### `baterias`

*Leitura, lista paginada.* As baterias com o andamento (`pendente`, `em_andamento`, `concluida`), as questões feitas e as certas (a primeira tentativa feita na bateria) e o bloco do plano que a cita.

```
mentoria-agente baterias [--data AAAA-MM-DD] [--estado pendente|em_andamento|concluida]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--data` | data | baterias do bloco deste dia |
| `--estado` | `pendente` · `em_andamento` · `concluida` | estado da bateria |

```bash
mentoria-agente baterias --limite 1
```

```json
{
  "ok":true,"operacao":"baterias","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":3,"proximo":"303a626174657269612d63652d636f6e747261746163616f2d646972657461",
  "dados":[
    {
      "chave":"bateria-ce-contratacao-direta","titulo":"Contratação direta",
      "objetivo":"Separar dispensa de inexigibilidade e lembrar os princípios.","questoes":2,
      "questoes_feitas":2,"certas":1,"segundos":0,"primeira_em":"2026-11-19 21:00:00",
      "terminada_em":"2026-11-19 21:00:00","data":null,"bloco":null,"estado":"concluida"}]}
```

### `bateria`

*Leitura.* Uma bateria com cada questão, na ordem, e o resultado dela; e as `discursivas` dela, depois das objetivas: a ordem, a chave, o tipo, o `valor` em pontos, o estado e o veredito da última resposta, a nota e a máxima, e `feita_em` (a curta respondida, a longa corrigida; null = por fazer).

```
mentoria-agente bateria CHAVE
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | obrigatório |

```bash
mentoria-agente bateria bateria-lp-crase-reforco
```

```json
{
  "ok":true,"operacao":"bateria","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "chave":"bateria-lp-crase-reforco","titulo":"Reforço de crase",
    "objetivo":"Fixar quando a crase é obrigatória, proibida ou facultativa.","questoes":6,
    "questoes_feitas":5,"certas":2,"segundos":0,"primeira_em":"2026-11-21 19:00:00",
    "terminada_em":null,"data":"2026-11-24","bloco":"lp-crase","estado":"em_andamento",
    "questao_lista":[{"ordem":1,"questao":"lp-crase-01","respondida":1,"certa":0},…],
    "discursivas":[]}}
```

### `simulados`

*Leitura, lista paginada.* Os simulados com a última nota (em centésimos: 950 = 9,50), a máxima, a mínima do edital e as entregas.

```
mentoria-agente simulados
```

```bash
mentoria-agente simulados --limite 1
```

```json
{
  "ok":true,"operacao":"simulados","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":4,"proximo":"303a323032362d31312d30317c73696d756c61646f2d6578656d706c6f2d31",
  "dados":[
    {
      "chave":"simulado-exemplo-1","titulo":"Simulado 1","prevista_em":"2026-11-01",
      "duracao_min":210,"questoes":35,"maximo_centesimos":1000,"minimo_centesimos":500,"entregues":1,
      "sessao_aberta":null,"ultima_entrega":"2026-11-15 11:40:00","ultima_nota_centesimos":30}]}
```

### `simulado`

*Leitura.* Um simulado com as sessões; `--resultado` traz a última entrega: a nota, o mínimo, o desempenho por matéria, o tempo e a lista dos erros. Com discursivas na prova, a nota já soma os pontos das corrigidas; as que esperam a sua correção estão em `v_simulado_sessao` (`discursivas_aguardando`) e na fila `respostas --pendentes` (a resposta traz a `sessao`).

```
mentoria-agente simulado CHAVE [--resultado]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--resultado` | sem valor | com o resultado da última entrega (nota, por matéria, erros) |
| `CHAVE` | posicional | obrigatório |

```bash
mentoria-agente simulado simulado-exemplo-1 --resultado
```

```json
{
  "ok":true,"operacao":"simulado","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "chave":"simulado-exemplo-1","titulo":"Simulado 1","prevista_em":"2026-11-01","duracao_min":210,
    "questoes":35,"maximo_centesimos":1000,"minimo_centesimos":500,"entregues":1,
    "sessao_aberta":null,"ultima_entrega":"2026-11-15 11:40:00","ultima_nota_centesimos":30,
    "sessoes":[
      {
        "sessao":1,"iniciada_em":"2026-11-15 09:00:00","entregue_em":"2026-11-15 11:40:00",
        "entregue_por":"entrega","acertos":1,"erros":3,"brancas":31,"nota_centesimos":30,
        "pct_nota":3.0,"passou_minimo":0,"segundos":9600}],
    "resultado":{
      "sessao":1,"entregue_em":"2026-11-15 11:40:00","nota_centesimos":30,"maximo_centesimos":1000,
      "minimo_centesimos":500,"passou_minimo":0,"acertos":1,"erros":3,"brancas":31,"segundos":9600,
      "por_materia":[
        {
          "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
          "nome":"Língua Portuguesa","questoes":10,"acertos":1,"erros":3,"brancas":6,
          "nota_centesimos":30,"maximo_centesimos":300,"pct_acerto":10.0},
        …],
      "erros_lista":[
        {
          "ordem":3,"questao":"lp-exemplo-01",
          "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa","resposta":"B",
          "gabarito":"C","em_branco":0,"segundos":0},
        …]}}}
```

## Discursivas

As questões abertas ([conteudo/discursivas.md](conteudo/discursivas.md)): a curta, que o app confere pelas respostas aceitas, e a discursiva, a redação e a peça, que o dono escreve numa folha de prova e você corrige. Elas entram e as correções entram por `importar` (formatos `concurseiro-discursivas` e `concurseiro-correcoes`); estas quatro operações só leem. As notas e os pontos saem em decimais, como nos arquivos (`7.25` de `10`), não em centésimos.

### `discursivas`

*Leitura.* As discursivas do edital, com quantas respostas cada uma tem e quantas esperam a sua correção.

```
mentoria-agente discursivas [--tipo T] [--materia K] [--topico K] [--estado E] [--pendentes] [--busca TEXTO]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--tipo` | `curta`, `discursiva`, `redacao`, `peca` | o tipo da discursiva |
| `--materia` | texto | chave da matéria |
| `--topico` | texto | chave de um item do edital (vale para tudo abaixo dele) |
| `--estado` | `candidata`, `validada`, `suspensa`, `anulada` | estado da questão |
| `--pendentes` | sem valor | só as que têm resposta do dono esperando a correção |
| `--busca` | texto | texto do título ou do tema |

```bash
mentoria-agente discursivas --pendentes
```

```json
{
  "ok":true,"operacao":"discursivas","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":222,"total":2,"proximo":null,
  "dados":[
    {
      "chave":"ce-eficiencia-discursiva","tipo":"discursiva","titulo":"O princípio da eficiência",
      "estado":"validada","materia":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
      "topico":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-publica/principios-constitucionais",
      "rotulo":"Administração Pública › Princípios constitucionais","linhas_min":10,"linhas_max":15,
      "tempo_min":30,"criterios":4,"respostas":1,"pendentes":1,"versao":1},
    …]}
```

### `discursiva`

*Leitura.* Uma discursiva por inteiro: o enunciado, o tema, o padrão de resposta, a grade de critérios, a validação e a lista das respostas do dono (a curta traz as `respostas_aceitas`). Leia antes de reescrever a questão: o `alterado_em` é o que a importação confere contra o `escrito_em` do seu lote.

```
mentoria-agente discursiva CHAVE
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `CHAVE` | posicional | obrigatório |

```bash
mentoria-agente discursiva ce-eficiencia-discursiva
```

```json
{
  "ok":true,"operacao":"discursiva","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":222,
  "dados":{
    "chave":"ce-eficiencia-discursiva","tipo":"discursiva","titulo":"O princípio da eficiência",
    "tema":null,
    "enunciado":"Explique o princípio da eficiência na Administração Pública. Em seu texto, aborde:\n\n1. a origem do princípio na Constituição Federal;\n2. o seu conteúdo e a relação com a legalidade;\n3. um exemplo de aplicação na gestão municipal.",
    "texto_base":null,"respostas_aceitas":null,
    "padrao":"- **Origem:** a EC 19/1998 incluiu a eficiência no caput do art. 37 da CF.\n- **Conteúdo:** fazer bem, com o melhor uso dos recursos e resultados para o cidadão; não autoriza agir fora da lei…",
    "linhas_min":10,"linhas_max":15,"tempo_min":30,
    "criterios":[
      {"nome":"Origem constitucional","pontos":2.0,"descricao":"EC 19/1998 e o art. 37 da CF."},
      …],
    "dificuldade":"media","origem":"gerada","banca":null,"ano":null,"orgao":null,"cargo":null,
    "prova":null,"numero":null,"fonte":null,"estado":"validada",
    "validacao":"Conferida contra a CF (art. 37, caput) e a EC 19/1998.","validada_em":"2026-11-19",
    "versao":1,"autor":"claude","lote":"discursivas-exemplo","criado_em":"2026-11-21 21:10:00",
    "alterado_em":"2026-11-21 21:10:00",
    "materia":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
    "topico":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-publica/principios-constitucionais",
    "rotulo":"Administração Pública › Princípios constitucionais",
    "itens":["concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-publica/principios-constitucionais"],
    "respostas":[
      {
        "id":3,"numero":1,"versao":1,"enviada_em":"2026-11-21 19:40:00","caracteres":558,
        "linhas":10,"estado":"pendente","veredito":null,"nota":null,"nota_max":null}]}}
```

### `respostas`

*Leitura.* As respostas do dono às discursivas, da mais velha para a mais nova, e o estado de cada uma: `pendente` (espera a sua correção), `conferida` (a curta, certa ou errada no `veredito`: o app confere na hora e o dono marca à mão quando a conferência erra, com o instante em `ajustada_em`; nada a fazer) ou `corrigida`. É a fila de trabalho: `respostas --pendentes`, uma `resposta ID` de cada vez. A curta nunca entra na fila: a importação recusa a correção de uma curta. Cada resposta traz a `dificuldade_percebida` (a que o dono marcou: `facil`, `media`, `dificil` ou null), e a lista das `discursivas`, a `marcada_em` (a marca para revisão do dono).

```
mentoria-agente respostas [--pendentes] [--discursiva K] [--tipo T]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--pendentes` | sem valor | só as que esperam a correção do agente (a curta nunca espera: o app confere e o dono marca) |
| `--discursiva` | texto | chave de uma discursiva |
| `--tipo` | `curta`, `discursiva`, `redacao`, `peca` | o tipo da discursiva |

```bash
mentoria-agente respostas --pendentes
```

```json
{
  "ok":true,"operacao":"respostas","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":222,"total":2,"proximo":null,
  "dados":[
    {
      "id":1,"discursiva":"cg-bioma-sc","tipo":"curta","titulo":"O bioma de Santa Catarina",
      "numero":1,"versao":1,"enviada_em":"2026-11-20 19:02:00","segundos":25,"caracteres":5,
      "linhas":1,"conferida":"errada","estado":"pendente","veredito":null,"nota":null,
      "nota_max":null,"apontamentos":0,"corrigida_em":null},
    …]}
```

### `resposta`

*Leitura.* Uma resposta para corrigir: a questão como ela estava (`versao`; se a questão mudou depois, `versao_atual` é maior), o `texto` corrido, a `folha` (cada linha numerada como o dono a viu na tela, a que a banca contaria) e, se já foi corrigida, a `correcao` com a linha de cada apontamento. `anteriores` são as respostas de antes à mesma questão (a reescrita depois de uma correção): compare. `formatacao` é a formatação que o dono usou na folha (o título, o negrito, o recuo...; `null` no texto simples; o formato em [conteudo/discursivas.md](conteudo/discursivas.md#a-formatação-da-resposta)), em bytes do `texto`.

Copie os trechos dos apontamentos do `texto`, não da `folha`: a folha corta o texto nas quebras das linhas, e um trecho que atravessa duas linhas só existe inteiro no texto corrido.

```
mentoria-agente resposta ID
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `ID` | posicional | obrigatório (o `id` de `respostas`) |

```bash
mentoria-agente resposta 4
```

```json
{
  "ok":true,"operacao":"resposta","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":222,
  "dados":{
    "id":4,"discursiva":"red-eficiencia-servicos","tipo":"redacao",
    "titulo":"Eficiência e serviços ao cidadão","numero":1,"versao":1,"versao_atual":1,
    "enviada_em":"2026-11-21 20:30:00","segundos":3240,"caracteres":1457,"conferida":null,
    "estado":"corrigida",
    "questao":{
      "tema":"A importância da eficiência na Administração Pública para a melhoria da prestação de serviços ao cidadão.",
      "enunciado":"Redija um texto dissertativo-argumentativo sobre o tema proposto…","texto_base":null,
      "padrao":"Uma boa redação defende uma tese clara…","respostas_aceitas":null,
      "linhas_min":20,"linhas_max":30,
      "criterios":[{"nome":"Tema e tese","pontos":2.0,"descricao":"Atende ao tema e defende uma tese clara."},…]},
    "texto":"A Constituição Federal de 1988, ao tratar da Administração Pública, estabeleceu princípios que orientam a atuação do Estado. Com a Emenda Constitucional nº 19, de 1998, a eficiência passou…",
    "formatacao":null,
    "folha":[
      {"linha":1,"texto":"A Constituição Federal de 1988, ao tratar da Administração Pública,"},
      {"linha":2,"texto":"estabeleceu princípios que orientam a atuação do Estado. Com a Emenda"},
      …],
    "anteriores":[],
    "correcao":{
      "veredito":null,"nota":7.25,"nota_max":10.0,
      "resumo":"Tese clara e bom repertório; a conclusão genérica e um erro de concordância custaram pontos.",
      "autor":"claude","corrigida_em":"2026-11-21 20:55:00",
      "criterios":[
        {"nome":"Tema e tese","nota":2.0,"max":2.0,"comentario":"Atende ao tema e anuncia a tese já na introdução."},
        …],
      "apontamentos":[
        {
          "numero":3,"tipo":"erro","trecho":"Os gestores que planeja","linha":10,
          "categoria":"Concordância","titulo":"Concordância verbal",
          "comentario":"O sujeito de *planejar* é o pronome relativo **que**, e ele retoma *Os gestores* (plural)…",
          "sugestao":"Os gestores que planejam"},
        …],
      "documento":"## Visão geral\n\nA redação atende ao tema e se organiza bem: a tese aparece já na introdução [1](#apontamento-1)…"}}}
```

## Evolução

Os números da aba Evolução e o relatório dos agentes ([conteudo/observacoes.md](conteudo/observacoes.md)).

### `evolucao`

*Leitura.* Os números da aba Evolução, em séries, pela mesma conta do app: `etapas` (as etapas declaradas, com quando), `plano_etapas` (o plano de etapas em vigor: cada etapa com o `inicio`, o `fim` e os `dias`, a trilha da Evolução), `consistencia` (por semana: blocos, minutos de estudo, questões, respostas, dias com estudo), `sequencia`, `acerto` (por semana e matéria), `atividade`, `simulados` e `progresso`. Sem `--secao`, todas.

```
mentoria-agente evolucao [--secao etapas|plano_etapas|consistencia|sequencia|acerto|atividade|simulados|progresso]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--secao` | `etapas` · `plano_etapas` · `consistencia` · `sequencia` · `acerto` · `atividade` · `simulados` · `progresso` | só esta seção |

```bash
mentoria-agente evolucao --secao acerto
```

```json
{
  "ok":true,"operacao":"evolucao","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "acerto":[
      {
        "semana":"2026-11-09",
        "materia":"concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
        "modo":"primeiras","respostas":3,"certas":0,"amostra_suficiente":0},
      …]}}
```

### `observacoes`

*Leitura, lista paginada.* As observações que os agentes escreveram para a Evolução. Escrevem-se por `importar` (formato `concurseiro-observacoes`).

```
mentoria-agente observacoes [--tipo CHAVE]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--tipo` | texto | tipo da observação (atencao, recomendacao, ...) |

```bash
mentoria-agente observacoes --limite 1
```

```json
{
  "ok":true,"operacao":"observacoes","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":2,"proximo":"303a303030303030303030303031",
  "dados":[
    {
      "id":1,"chave":"obs-amostra-lp","tipo":"atencao","data":"2026-11-19",
      "texto":"**Língua Portuguesa:** só há 2 questões respondidas; o acerto ainda não diz nada. A próxima bateria precisa de mais amostra.",
      "base":"2 questões respondidas e 0 simulados entregues","acao":null,"dia":null,
      "autor":"claude","lote":"observacoes-exemplo-2026-11-20","escrito_em":"2026-11-19 18:10:00",
      "importado_em":"2026-11-22 20:40:17","titulo":null}]}
```

## Personalização

O que o agente adapta no app ao estudo do dono, sem código: as metas e os limiares, a cor de cada matéria e as seções da Evolução (o guia de quando e como em [conteudo/personalizacao.md](conteudo/personalizacao.md)). Os ajustes entram por arquivo (`importar`, o formato `concurseiro-personalizacao`, [conteudo/personalizacao.md](conteudo/personalizacao.md#o-formato)); estas operações leem o catálogo e tiram ajustes. O que vale: a escolha do dono (pelo app) vence a do agente, e a do edital vence a global.

### `personalizacao`

*Leitura.* O catálogo: cada chave, o que ela muda na tela, o tipo, os limites, o padrão, o alvo (uma matéria, para as que têm) e os escopos que ela aceita, com o que vale agora no edital em estudo (`vale`; nas chaves com alvo, `null`: o de cada matéria está no ajuste dela) e cada ajuste existente (`ajustes`: o alvo, o valor, a origem `dono` ou `agente`, se é global, as duas camadas e o porquê do agente). Leia antes de ajustar: uma chave que o dono definiu mostra `origem: dono`, e o ajuste do agente fica guardado sem valer.

```
mentoria-agente personalizacao
```

```bash
mentoria-agente personalizacao
```

```json
{
  "ok":true,"operacao":"personalizacao","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":223,"total":7,"proximo":null,
  "dados":[
    {"chave":"aparencia.materia.cor","parte":"aparencia","tipo":"escolha","minimo":null,"maximo":null,
     "opcoes":["rosa","azul","ambar","violeta","coral","ciano"],"unidade":null,"alvo":"materia",
     "escopos":"edital","padrao":null,
     "descricao":"A cor de uma matéria, da paleta das matérias: o ladrilho do Edital, de Notas e de Materiais, a lombada do bloco no Cronograma e as séries dos gráficos. Sem ajuste, a cor pela ordem da matéria na prova, desviando das escolhidas (a ordem muda quando o edital é remontado; a escolha fica).",
     "vale":null,
     "ajustes":[{"alvo":"concordia-2026/analista-gestao-administrativa/conhecimentos-especificos",
                 "valor":"ambar","origem":"agente","global":false,"dono":null,"agente":"ambar",
                 "motivo":"O caderno da parte específica é amarelo."}]},
    …
    {"chave":"meta.consistencia.segundos_cheio","parte":"meta","tipo":"inteiro","minimo":1800,
     "maximo":43200,"opcoes":null,"unidade":"segundos","alvo":"nenhum","escopos":"ambos",
     "padrao":10800,
     "descricao":"O estudo do dia que, com o plano cumprido, dá o tom mais forte da consistência (a Evolução e a sequência). Padrão: 3 horas. Ajuste à rotina que o dono consegue manter.",
     "vale":7200,
     "ajustes":[{"alvo":null,"valor":7200,"origem":"agente","global":false,"dono":null,"agente":7200,
                 "motivo":"O dono estuda duas horas por dia útil: com as três do padrão, o tom mais forte nunca aparecia."}]},
    …
    {"chave":"organizacao.evolucao.secoes","parte":"organizacao","tipo":"lista","minimo":1,"maximo":8,
     "opcoes":["etapas","radares","consistencia","acerto","atividade","notas","progresso","observacoes"],
     "unidade":null,"alvo":"nenhum","escopos":"ambos",
     "padrao":["etapas","radares","consistencia","acerto","atividade","notas","progresso","observacoes"],
     "descricao":"As seções da Evolução abaixo das metas, na ordem: …",
     "vale":["consistencia","etapas","progresso","acerto","observacoes"],
     "ajustes":[{"alvo":null,"valor":["consistencia","etapas","progresso","acerto","observacoes"],
                 "origem":"agente","global":false,"dono":null,
                 "agente":["consistencia","etapas","progresso","acerto","observacoes"],
                 "motivo":"Sem simulado ainda: os radares, a atividade e a nota dos simulados não dizem nada."}]}]}
```

### `personalizacao remover`

*Escrita.* Tira um ajuste do agente: vale de novo a escolha do dono, o ajuste global ou o padrão. Monta um arquivo `concurseiro-personalizacao` com a remoção e o importa (a mesma validação, o arquivo velho e o diário).

```
mentoria-agente personalizacao remover [--autor claude|codex|gemini] --chave CHAVE [--alvo ALVO] [--escopo edital|global]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--chave` | texto | a chave do catálogo (obrigatório) |
| `--alvo` | texto | o alvo do ajuste (a chave da matéria), se a chave tem |
| `--escopo` | `edital` · `global` | o escopo do ajuste (padrão: edital) |

```bash
mentoria-agente personalizacao remover --chave meta.consistencia.segundos_meio
```

```json
{
  "ok":true,"operacao":"personalizacao remover","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":221,
  "resultado":{
    "feito":"ajuste removido",
    "resumo":"Importado: personalização agente-20261127-194836 de claude — 0 ajustes novos, 0 alterados, 0 iguais, 1 removido",
    "novos":{"n":0,"chaves":[]},"alterados":{"n":0,"chaves":[]},"iguais":{"n":0,"chaves":[]},
    "apagados":{"n":1,"chaves":[{"tipo":"personalizacao","chave":"meta.consistencia.segundos_meio"}]},
    "concluidos":{"n":0,"chaves":[]},"reabertos":{"n":0,"chaves":[]}}}
```

### `personalizacao voltar`

*Destrutiva.* Tira todos os ajustes do agente no edital em estudo (com `--escopo global`, os globais): o app volta ao que o dono escolheu e aos padrões. Sem ajuste nenhum, `"feito":"nada a voltar"`.

```
mentoria-agente personalizacao voltar [--autor claude|codex|gemini] [--escopo edital|global]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--autor` | `claude` · `codex` · `gemini` | quem escreve (padrão: claude) |
| `--escopo` | `edital` · `global` | o escopo do ajuste (padrão: edital) |

```bash
mentoria-agente personalizacao voltar
```

```json
{
  "ok":true,"operacao":"personalizacao voltar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":225,
  "resultado":{
    "feito":"personalização de volta",
    "resumo":"Importado: personalização agente-20261127-194836 de claude — 0 ajustes novos, 0 alterados, 0 iguais, 2 removidos",
    "novos":{"n":0,"chaves":[]},"alterados":{"n":0,"chaves":[]},"iguais":{"n":0,"chaves":[]},
    "apagados":{"n":2,"chaves":[{"tipo":"personalizacao","chave":"meta.acerto:concordia-2026/analista-gestao-administrativa/lingua-portuguesa"},{"tipo":"personalizacao","chave":"meta.consistencia.segundos_cheio"}]},
    "concluidos":{"n":0,"chaves":[]},"reabertos":{"n":0,"chaves":[]}}}
```

## Pedidos do dono

A fila do que o dono pede ao agente pelo app: a análise do PDF de um edital ou um plano pré-edital.

### `pedidos`

*Leitura, lista paginada.* A fila do que o dono pediu pelo app. Estados: `recebido` → `em_andamento` → `concluido` ou `erro`; `cancelado`, pelo dono.

```
mentoria-agente pedidos [--estado recebido|em_andamento|concluido|erro|cancelado]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--estado` | `recebido` · `em_andamento` · `concluido` · `erro` · `cancelado` | estado do pedido |

```bash
mentoria-agente pedidos
```

```json
{
  "ok":true,"operacao":"pedidos","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":1,"proximo":null,
  "dados":[
    {
      "id":1,"tipo":"analise_edital","estado":"recebido","nome_original":"edital-exemplo.pdf",
      "mensagem":null,"cargo":null,"criado_em":"2026-11-22 20:30:00",
      "atualizado_em":"2026-11-22 20:30:00"}]}
```

### `pedido`

*Leitura.* Um pedido: o caminho absoluto do PDF (`arquivo_absoluto`) e os parâmetros do popup (o cargo, o início dos estudos, os dias da semana, o tempo e a rotina contada pelo dono).

```
mentoria-agente pedido ID
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `ID` | posicional | obrigatório |

```bash
mentoria-agente pedido 1
```

```json
{
  "ok":true,"operacao":"pedido","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "id":1,"tipo":"analise_edital","estado":"recebido","nome_original":"edital-exemplo.pdf",
    "sha256":"5a838678058f6de375e8635b5f2fea47a4e5f07cb1a882a44b10f39abc6f34ff",
    "arquivo":"arquivos/editais/5a838678058f6de375e8635b5f2fea47a4e5f07cb1a882a44b10f39abc6f34ff.pdf",
    "arquivo_absoluto":"/tmp/ensaio/arquivos/editais/5a838678058f6de375e8635b5f2fea47a4e5f07cb1a882a44b10f39abc6f34ff.pdf",
    "parametros":{
      "cargo":"Analista de Gestão Administrativa","inicio":"2026-11-22","dias":["seg",…],
      "tempo":"auto","rotina":"Trabalho das 8h às 17h; estudo à noite, das 19h às 21h."},
    "mensagem":null,"cargo":null,"criado_em":"2026-11-22 20:30:00",
    "atualizado_em":"2026-11-22 20:30:00"}}
```

### `pedido assumir`

*Escrita.* Passa o pedido a `em_andamento`: o app mostra que você começou.

```
mentoria-agente pedido assumir ID [--mensagem "TEXTO"]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--mensagem` | texto | o andamento, em uma frase |
| `ID` | posicional | obrigatório |

```bash
mentoria-agente pedido assumir 1 --mensagem "lendo o PDF"
```

```json
{
  "ok":true,"operacao":"pedido assumir","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,"resultado":{"pedido":1,"estado":"em_andamento"}}
```

### `pedido concluir`

*Escrita.* Conclui o pedido, ligado ao edital importado (`--edital`). Nunca marque concluído sem ter importado o edital: o app só mostra o que está no banco. O resultado traz a [`conferir`](#conferir) desse edital, com o tipo do pedido, em `conferencia`: o que ainda falta para a entrega estar inteira, para uma última olhada. Concluir não depende dela; o que faltar, diga ao dono.

```
mentoria-agente pedido concluir ID --edital CARGO [--mensagem "TEXTO"]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--edital` | texto | a chave do cargo importado (obrigatório) |
| `--mensagem` | texto | o que o agente quer dizer ao dono |
| `ID` | posicional | obrigatório |

```bash
mentoria-agente pedido concluir 1 --edital concordia-2026/analista-gestao-administrativa
```

```json
{
  "ok":true,"operacao":"pedido concluir","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":323,"resultado":{"pedido":1,"estado":"concluido",
  "conferencia":{"completo":true,"pendencias":[],"avisos":[],"edital":{…},"cronograma":{…},"topicos_fora_do_plano":{…},"etapa":"planejamento"}}}
```

### `pedido falhar`

*Escrita.* Passa o pedido a `erro`, com o motivo, que o dono lê na fila.

```
mentoria-agente pedido falhar ID --mensagem "TEXTO"
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--mensagem` | texto | o motivo da falha (obrigatório) |
| `ID` | posicional | obrigatório |

```bash
mentoria-agente pedido falhar 1 --mensagem "o PDF não traz o conteúdo programático"
```

```json
{
  "ok":true,"operacao":"pedido falhar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,"resultado":{"pedido":1,"estado":"erro"}}
```

### `conferir`

*Leitura.* O que falta para o planejamento do edital em estudo estar inteiro, lido no banco e não de memória: uma ajuda para reconferir o trabalho antes de dizer ao dono que a análise do edital ou a etapa está pronta, junto da ficha de conferência dele ([../fichas/README.md](../fichas/README.md)). Só informa: nada é recusado por ela. O `pedido concluir` devolve a mesma conferência no resultado. O planejamento vem um pedido de cada vez ([fluxos.md](fluxos.md#um-pedido-de-edital)): a análise do edital entrega o Edital, a ficha e o plano de etapas; cada pedido de etapa, os dias dela. Por isso o cronograma que ainda não existe é aviso, e os dias sem plano contam só dentro do que já foi montado.

```
mentoria-agente conferir [--pedido ID] [--dia AAAA-MM-DD]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--pedido` | número | o pedido de edital que a entrega atende: o tipo e o início dos estudos dele dizem a janela da preparação |
| `--dia` | data | confere a preparação deste dia, em vez da entrega (os dois juntos: `uso`, 2) |

As pendências (`pendencias`, cada uma com `codigo` e `mensagem`):

| Código | O que falta |
|---|---|
| `sem_edital` | nenhum edital em estudo |
| `edital_vazio` | o edital sem nenhum tópico |
| `materia_sem_topicos` | uma matéria sem divisão em assuntos e tópicos (uma por matéria) |
| `sem_ficha` | a ficha do edital ([conteudo/ficha.md](conteudo/ficha.md)) |
| `sem_plano_de_etapas` | o plano de etapas na Evolução (observações com `etapas`, [conteudo/observacoes.md](conteudo/observacoes.md#o-plano-de-etapas)) |
| `plano_de_etapas_incompleto` | as etapas não cobrem a janela inteira, do início dos estudos à véspera da prova |
| `plano_de_etapas_com_buraco` | dias sem etapa entre uma etapa e a seguinte |
| `dias_sem_plano` | dias sem plano entre o início da janela e o último dia planejado (folga é um dia com `"blocos": []`) |
| `etapa_incompleta` | o cronograma acaba antes do fim da etapa atual: falta montá-la inteira (ou, se ela acabou, a próxima) |

A **janela** da preparação vai do início dos estudos que o dono pediu (o `inicio` dos parâmetros do pedido, se ainda não passou; sem pedido, do primeiro dia planejado de hoje em diante, ou de hoje) até a véspera da prova; num pedido `plano_pre_edital`, até 24 semanas depois do início ou a véspera da previsão, o que vier antes. Sem `--pedido`, o tipo é o do pedido que importou o edital, ou o do pedido em andamento, ou o pós-edital. A **etapa atual** (`etapa_atual`) é a do plano de etapas que contém o início da janela, ou a primeira depois dele. Os avisos (`avisos`) pedem uma olhada: `sem_cronograma` (nenhum dia planejado de hoje em diante: o pedido de montar a etapa, depois da análise do edital), `materia_com_poucos_topicos` (1 ou 2 tópicos: confira contra o PDF se nada foi resumido), `topicos_fora_do_plano` (tópicos não estudados fora de todos os blocos, `v_nunca_planejado`: o estudo teórico passa por todos; confira se entram na etapa montada ou nas próximas) e `sem_nota_minima` (o cargo sem nota mínima num edital publicado: confira se o edital elimina abaixo de uma nota, no total ou numa matéria). O resto da qualidade (as horas por matéria, o tamanho dos tópicos, os blocos, as questões, as revisões) se reconfere pela ficha do trabalho e pelo método, contra o que o dono combinou.

**Com `--dia`**, a conferência é a da preparação daquele dia (para reconferir com a ficha [`dia`](../fichas/dia.md)), pela mesma regra do app: as pendências são `dia_sem_plano`, `bloco_aguarda` (o bloco sem o que o tipo dele pede: teoria e leitura, os materiais e a bateria; questões, a bateria; revisão, as notas dos tópicos; simulado, o simulado; discursiva, as discursivas; o adicional, o retomado noutro dia e o descartado não esperam nada), `material_sem_duracao` e `video_indisponivel`; os avisos, `materiais_acima_do_bloco` (os materiais somam mais de 1,5 vez os minutos do bloco) e `materiais_abaixo_do_bloco` (na teoria e na leitura, menos de um quarto: uma duração que não é a do trecho inteiro, como um livro de 200 páginas com "10 minutos"); `dia` traz os blocos, os minutos, os que aguardam e os materiais.

```bash
mentoria-agente conferir --dia 2026-11-25
```

```json
{
  "ok":true,"operacao":"conferir","edital":"concordia-2026/analista-gestao-administrativa","revisao":321,
  "dados":{
    "completo":false,
    "pendencias":[{"codigo":"bloco_aguarda","mensagem":"o bloco \"Crase\" (lp-crase, teoria) aguarda: os materiais e a bateria de questões"}],
    "avisos":[],
    "dia":{"data":"2026-11-25","blocos":3,"minutos":150,"blocos_aguardando":1,"materiais":2}}}
```

```bash
mentoria-agente conferir     # a etapa teórica montada só nos dois primeiros dias
```

```json
{
  "ok":true,"operacao":"conferir","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":217,
  "dados":{
    "completo":false,
    "pendencias":[
      {"codigo":"dias_sem_plano","mensagem":"1 dia(s) sem plano entre 2026-12-03 e 2026-12-05, dentro do que já foi montado (o primeiro: 2026-12-04): planeje cada um (folga é um dia com \"blocos\": [])"},
      {"codigo":"etapa_incompleta","mensagem":"o cronograma vai até 2026-12-05, e a etapa \"teoria\" vai até 2027-01-01: monte-a inteira (ou, se ela acabou, a próxima)"}],
    "avisos":[
      {"codigo":"topicos_fora_do_plano","mensagem":"163 tópico(s) ainda não estudado(s) fora de todos os blocos do cronograma (v_nunca_planejado): o estudo teórico passa por todos eles; confira se entram na etapa montada ou nas próximas"}],
    "edital":{"chave":"concordia-2026/analista-gestao-administrativa","materias":4,"topicos":164,"ficha":true},
    "plano_etapas":[
      {"etapa":"teoria","inicio":"2026-12-03","fim":"2027-01-01","dias":30},
      {"etapa":"revisao","inicio":"2027-01-02","fim":"2027-01-15","dias":14},
      {"etapa":"simulados","inicio":"2027-01-16","fim":"2027-01-23","dias":8},
      {"etapa":"reta-final","inicio":"2027-01-24","fim":"2027-01-30","dias":7}],
    "etapa_atual":{"etapa":"teoria","inicio":"2026-12-03","fim":"2027-01-01"},
    "cronograma":{
      "tipo":"analise_edital","hoje":"2026-12-03","prova_em":"2027-01-31","inicio":"2026-12-03",
      "ate":"2027-01-30","planejado_ate":"2026-12-05","dias_sem_plano":1,
      "primeiros_sem_plano":["2026-12-04"]},
    "topicos_fora_do_plano":{
      "total":163,
      "exemplos":["concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-financeira/lei-diretrizes-orcamentarias",…]},
    "etapa":"teoria"}}
```

Logo depois da análise do edital (o Edital, a ficha e o plano de etapas importados, nenhum dia planejado), a mesma chamada dá `"completo":true`, sem pendências, e só o aviso `sem_cronograma`.

## Gravar arquivos

Toda escrita de conteúdo entra por arquivo validado ([conteudo/README.md](conteudo/README.md)).

### `validar`

*Leitura.* Confere arquivos como o `importar`, sem gravar, com todas as falhas de uma vez. Um arquivo enxerga os anteriores da mesma chamada (o edital, depois as questões que o citam). Os códigos de falha estão em [conteudo/README.md](conteudo/README.md#o-que-a-importação-devolve).

```
mentoria-agente validar ARQUIVO...|-
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `ARQUIVO...\|-` | posicional, até 64 | obrigatório |

```bash
mentoria-agente validar tres-erros.json   # sai com 1
```

```json
{
  "ok":false,"operacao":"validar",
  "erro":{
    "codigo":"dado_invalido",
    "mensagem":"1 de 1 arquivo(s) recusado(s); nada foi gravado (validação)","gravado":false,
    "arquivos":[{"arquivo":"/tmp/ensaio/tres-erros.json","ok":false,"mensagem":"extra: campo desconhecido"}],
    "falhas":[
      {
        "arquivo":"/tmp/ensaio/tres-erros.json","caminho":"extra","codigo":"desconhecido",
        "mensagem":"campo desconhecido"},
      {
        "arquivo":"/tmp/ensaio/tres-erros.json","caminho":"edital.orgao","codigo":"vazio",
        "mensagem":"o texto está vazio"},
      {
        "arquivo":"/tmp/ensaio/tres-erros.json","caminho":"cargo.vagas","codigo":"tipo",
        "mensagem":"precisa ser um texto"}]}}
```

### `importar`

*Escrita.* Grava arquivos de qualquer formato (edital, cronograma, materiais, notas, questões, observações, conclusões), reconhecido pelo campo `formato`. Sem `--lote`, cada arquivo numa transação, e a primeira recusa interrompe; com `--lote`, todos ou nenhum. O resultado diz o que aconteceu com cada objeto: novos, alterados, iguais e apagados, com as chaves (até 100).

```
mentoria-agente importar ARQUIVO...|- [--lote]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--lote` | sem valor | todos os arquivos numa transação só (ou nenhum) |
| `ARQUIVO...\|-` | posicional, até 64 | obrigatório |

```bash
mentoria-agente importar dia-26.json
```

```json
{
  "ok":true,"operacao":"importar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,
  "resultado":{
    "gravado":true,"lote":false,
    "arquivos":[
      {
        "arquivo":"/tmp/ensaio/dia-26.json","ok":true,
        "resumo":"Importado: cronograma ajuste-2026-11-26 de claude — 1 dia novo, 0 alterados, 0 iguais, 0 apagados, 0 blocos descartados",
        "novos":{"n":1,"chaves":[{"tipo":"dia","chave":"2026-11-26"}]},
        "alterados":{"n":0,"chaves":[]},"iguais":{"n":0,"chaves":[]},"apagados":{"n":0,"chaves":[]},
        "concluidos":{"n":0,"chaves":[]},"reabertos":{"n":0,"chaves":[]}}]}}
```

## Falar com o app aberto

O app recarrega sozinho depois de cada escrita; estas falam com ele de propósito: forçar a recarga, dar um aviso e mostrar algo ao dono.

### `atualizar`

*Escrita.* Grava uma linha `atualizar` no diário por domínio (sem `--dominio`, em todos): o app aberto recarrega essas telas, inclusive a que o dono está vendo (na hora); as outras que ele já visitou, assim que ele para de mexer por meio segundo. Ele já recarrega sozinho depois de cada escrita; use para forçar. Fica para depois só o que está no meio de uma ação: o popup de material aberto (relê ao fechar), a bateria sendo resolvida e a prova de um simulado.

```
mentoria-agente atualizar [--dominio tudo|edital|cronograma|material|nota|questao|bateria|simulado|observacao|configuracao|pedido]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--dominio` | `tudo` · `edital` · `cronograma` · `material` · `nota` · `questao` · `bateria` · `simulado` · `observacao` · `configuracao` · `pedido` | o domínio que o app recarrega (padrão: tudo) |

```bash
mentoria-agente atualizar --dominio cronograma
```

```json
{
  "ok":true,"operacao":"atualizar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,"resultado":{"dominios":["cronograma"]}}
```

### `avisar`

*Escrita.* Mostra um aviso curto no app aberto (até 200 caracteres, sem quebra de linha).

```
mentoria-agente avisar "TEXTO" [--tipo info|sucesso|alerta]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--tipo` | `info` · `sucesso` · `alerta` | o tom do aviso (padrão: info) |
| `TEXTO` | posicional | obrigatório |

```bash
mentoria-agente avisar "Plano da semana pronto" --tipo sucesso
```

```json
{
  "ok":true,"operacao":"avisar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":322,"resultado":{"aviso":322}}
```

### `mostrar`

*Escrita.* Leva o app aberto a uma tela e abre nela o que você quer mostrar ao dono, como se ele clicasse: uma nota na leitura, um tópico no Edital, uma bateria para resolver, o resultado de um simulado, um dia do Cronograma. A chave é conferida no edital em estudo antes de gravar. Com `--texto`, o aviso junto (o mesmo do `avisar`), que aparece na hora.

O app aplica o pedido assim que o dono não está no meio de algo: com um popup aberto, resolvendo uma bateria ou fazendo a prova de um simulado, a tela espera ele sair disso (o aviso aparece já). Só o último pedido vale. Com o app fechado, nada acontece (o pedido não fica para a próxima abertura). A prova de um simulado não é aberta por aqui: começá-la é do dono.

```
mentoria-agente mostrar TELA [--dia AAAA-MM-DD] [--item CHAVE] [--nota CHAVE] [--bateria CHAVE] [--materia CHAVE] [--simulado CHAVE] [--etapa cartao|resultado|correcao] [--texto TEXTO] [--tipo info|sucesso|alerta]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `TELA` | `cronograma` · `edital` · `notas` · `questoes` · `materiais` · `simulados` · `evolucao` · `configuracoes` | obrigatório; sem alvo, a tela na lista (a mesma tela de novo volta à lista) |
| `--dia` | AAAA-MM-DD | cronograma: o dia que aparece (padrão: o escolhido) |
| `--item` | chave de item | edital: a matéria ou o tópico, aberto e à vista |
| `--nota` | chave de nota | notas: a nota, aberta na leitura |
| `--bateria` | chave de bateria | questoes: a bateria, aberta para resolver (o voltar leva à tela de antes) |
| `--materia` | chave de matéria | materiais: a matéria, aberta |
| `--simulado` | chave de simulado | simulados: o simulado |
| `--etapa` | `cartao` · `resultado` · `correcao` | simulados: o cartão na lista, o resultado ou a correção da última entrega (padrão: cartao; a prova, só o dono começa) |
| `--texto` | até 200 caracteres | um aviso curto junto (o mesmo do avisar) |
| `--tipo` | `info` · `sucesso` · `alerta` | o tom do aviso (padrão: info) |

Cada alvo é de uma tela só (`--nota` com `questoes` é recusado, código 1); uma chave que não existe no edital em estudo sai com 5 (`nao_encontrado`). No diário, a linha `mostrar` (domínio `configuracao`, chave `tela`) leva o pedido em `detalhe`: `{"tela", "alvo", "etapa", "texto", "tipo"}`.

```bash
mentoria-agente mostrar notas --nota lp-crase --texto "Revise antes da bateria"
mentoria-agente mostrar cronograma --dia 2026-11-30
```

```json
{
  "ok":true,"operacao":"mostrar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":239,"resultado":{"mostrar":239,"pedido":{"tela":"notas","alvo":"lp-crase",
  "texto":"Revise antes da bateria","tipo":"info"}}}
```

## Sincronizar e consultar

O que mudou desde a última leitura e a consulta livre.

### `mudancas`

*Leitura, lista paginada.* O diário depois de um id: sincronizar sem reler tudo. Guarde a `revisao` da última leitura e peça só o que mudou. `ator`: `dono` (o que ele fez no app), `agente` ou `app`. Só com `--desde`, o `total` é o número de linhas do diário depois dele (`revisao` − N), sem percorrê-lo: conta também as de outros editais, que a lista não traz (com um edital só, é o tamanho da lista); com `--dominio` ou `--ator`, a contagem da lista.

```
mentoria-agente mudancas --desde N [--dominio edital|cronograma|material|nota|questao|bateria|simulado|observacao|configuracao|pedido] [--ator dono|agente|app]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--desde` | inteiro | o último id já visto (0: desde o começo) (obrigatório) |
| `--dominio` | `edital` · `cronograma` · `material` · `nota` · `questao` · `bateria` · `simulado` · `observacao` · `configuracao` · `pedido` | só este domínio |
| `--ator` | `dono` · `agente` · `app` | só este ator |

```bash
mentoria-agente mudancas --desde 318 --limite 2
```

```json
{
  "ok":true,"operacao":"mudancas","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"total":3,"proximo":"303a303030303030303030333230",
  "dados":[
    {
      "id":319,"instante":"2026-11-22 20:42:31","ator":"agente",
      "cargo":"concordia-2026/analista-gestao-administrativa","dominio":"cronograma",
      "chave":"2026-11-20/lp-pontuacao","acao":"criou","detalhe":{"tipo":"descarte"}},
    {
      "id":320,"instante":"2026-11-22 20:43:36","ator":"agente",
      "cargo":"concordia-2026/analista-gestao-administrativa","dominio":"cronograma",
      "chave":"2026-11-24","acao":"criou","detalhe":{"tipo":"dia"}}]}
```

### `sql`

*Leitura.* Uma consulta `SELECT` somente leitura sobre as visões, quando nenhuma operação serve: até 200 linhas (`--maximo` até 5000), 4 MB e cerca de um segundo. A conexão recusa escrita, `ATTACH`, `PRAGMA` que escreve e funções que tocam arquivo. As visões e as consultas prontas estão em [analise.md](analise.md).

```
mentoria-agente sql "SELECT …" [--maximo N]
```

| Parâmetro | Valores | O que faz |
|---|---|---|
| `--maximo` | inteiro | teto de linhas (padrão 200, máximo 5000) |
| `SELECT …` | posicional | obrigatório |

```bash
mentoria-agente sql "SELECT materia_nome, count(*) AS topicos FROM v_item WHERE topico GROUP BY 1"
```

```json
{
  "ok":true,"operacao":"sql","edital":"concordia-2026/analista-gestao-administrativa","revisao":321,
  "total":4,
  "dados":{
    "colunas":["materia_nome","topicos"],
    "linhas":[
      ["Conhecimentos Específicos",76],["Conhecimentos Gerais",45],["Língua Portuguesa",31],
      ["Raciocínio Lógico",12]],
    "truncado":false}}
```

## Manutenção

Conferir o banco e fazer uma cópia de segurança.

### `verificar`

*Leitura.* Confere o banco inteiro: integridade, chaves estrangeiras e notas, materiais e questões sem item do edital.

```bash
mentoria-agente verificar
```

```json
{
  "ok":true,"operacao":"verificar","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,
  "dados":{
    "integridade":"ok","chaves_estrangeiras":"ok","notas_sem_topico":0,"materiais_sem_topico":0,
    "questoes_sem_item":0}}
```

### `copia`

*Escrita.* Faz uma cópia de segurança agora (`VACUUM INTO`) em `<pasta do banco>/backup/` e devolve o caminho: a base de um ensaio com dados reais (`--banco` nela).

```bash
mentoria-agente copia
```

```json
{
  "ok":true,"operacao":"copia","edital":"concordia-2026/analista-gestao-administrativa",
  "revisao":321,"resultado":{"caminho":"/tmp/ensaio/backup/copia-manual-20261122-210756.db"}}
```

Com `--tudo`, o conjunto dos dados numa pasta `<pasta do banco>/backup/<nome>-conjunto-<instante>/`, com a mesma forma da pasta de dados: o banco (o mesmo nome), o `brain/` (a sua memória) e os `arquivos/` (os PDFs dos pedidos). `caminho` é a pasta; `banco`, o arquivo do banco nela; `arquivos_copiados`, quantos arquivos do brain e dos arquivos foram junto. Uma pasta que não existe fica de fora; uma que não se lê (um link em ciclo) ou que não é pasta derruba a cópia (saída 6): o conjunto incompleto nunca sai como restaurável. Para restaurar: com o app fechado, guarde a pasta de dados atual e ponha o conteúdo da cópia no lugar dela (sem o `-wal` e o `-shm` do banco de antes).

```bash
mentoria-agente copia --tudo
```

## MCP

As mesmas operações como ferramentas MCP ([mcp.md](mcp.md)).

### `mcp`

*Leitura.* Um servidor MCP por stdio (JSON-RPC 2.0) com as outras operações como ferramentas. Fica no banco que recebeu ao iniciar. Registro, nomes e uma sessão real em [mcp.md](mcp.md).

Com `--restrito`, é o servidor do perfil restrito do assistente (o chat do app o inicia assim): não mostra nem roda as operações só do dono (`agente registrar`, `agente padrao`, `agente perfil`, `agente testar`, `agente remover`, `assistente enviar`, `assistente rodar` e `copia`: as que mexem no agente, rodam uma CLI ou gravam fora do banco), e os arquivos que as operações leem (`importar`, `validar`, `dia definir`) ficam dentro da pasta do banco, com os links resolvidos: o agente escreve o JSON no brain e passa o caminho dele. Um arquivo de fora é recusado (`dado_invalido`, "o servidor restrito só lê arquivos da pasta do banco"). Os arquivos que o JSON cita (o `.md` de uma nota, as imagens de uma questão) vêm da pasta do caminho resolvido, não da de um link.

```
mentoria-agente mcp [--restrito]
```

```bash
mentoria-agente mcp --banco ~/.local/share/concurseiro/concurseiro.db
```

## Notificações

### `notificar`

Cria `notificar TIPO "TÍTULO"`. Tipos: sucesso, info, alerta, erro, processamento. Padrões: 6, 8, 10, 12 e 0 segundos, respectivamente (0 = fixa). A chave de uma ativa substitui seu conteúdo, mantendo id e aumentando versão. A chave é única entre todas as ativas; uma ativa de outro edital é recusada. Uma chave encerrada pode ser usada novamente.

Parâmetros: `--texto` (até 240 caracteres), `--contexto` (até 100; padrão: nenhum, o cartão limpo), `--sem-contexto` (omite; incompatível com contexto), `--duracao` (0–3600 ou `fixa`), `--progresso` (-1 = sem, 0–100), `--estimativa` (0–86400 segundos), `--acao` (rótulo até 32), `--acao-tela`, `--acao-alvo`, `--acao-etapa` (`cartao|resultado|correcao`, só com simulado), `--chave` (1–64 caracteres `[a-z0-9-]`). `--tipo` e `--titulo` pertencem à atualização; aqui o tipo e o título são posicionais. Título: 1–80 caracteres. Textos em UTF-8, sem controles nem quebras de linha. O destino é validado no edital em estudo, pela mesma tabela do `mostrar`.

```sh
mentoria-agente notificar processamento "Preparando plano" --chave plano --progresso 20 --estimativa 60
```

O resultado traz `id`, `versao`, `app_aberto` e `aviso`. Com o app fechado, grava, mas avisa que não aparecerá na próxima abertura: o app encerra as antigas como `perdida`. A marca de app aberto é a mesma de `estado` (um encerramento abrupto pode deixá-la no banco).

Saída real (`resultado` do envelope, banco temporário):

```json
{
  "id": 1,
  "versao": 1,
  "app_aberto": false,
  "aviso": "O app está fechado; a notificação foi gravada e não aparecerá na próxima abertura."
}
```

### `notificacao atualizar`

`notificacao atualizar ID|CHAVE` altera só os campos fornecidos de uma ativa; sobe a versão. Parâmetros: `--tipo`, `--titulo`, `--texto`, `--contexto`, `--sem-contexto`, `--duracao`, `--progresso`, `--estimativa`, `--acao`, `--acao-tela`, `--acao-alvo`, `--acao-etapa`, com os limites do `notificar`. `--acao ""` remove a ação. Sem duração explícita, mantém a anterior: ao terminar um processamento, indique duração finita se desejar que suma sozinho.

```sh
mentoria-agente notificacao atualizar plano --tipo sucesso --titulo "Plano pronto" --progresso 100 --duracao 6 --acao "Ver plano" --acao-tela cronograma --acao-alvo 2026-11-24
```

Retorna id, versão e app aberto. Atualização concorrente recusa uma versão antiga: leia e tente novamente. Ausente ou encerrada: código 5 (`nao_encontrado`). Dados inválidos: 1; uso: 2; ocupado: 3. Uma referência só de algarismos vale como id; sem ativa com esse id, como chave. Se ela é o id de uma ativa e a chave de outra, a operação recusa (código 2, `uso`) sem mexer em nenhuma: use o id; prefira chaves com letras.

Saída real (`resultado` do envelope, banco temporário):

```json
{
  "id": 1,
  "versao": 2,
  "app_aberto": false,
  "aviso": "O app está fechado; a notificação foi gravada e não aparecerá na próxima abertura."
}
```

### `notificacao fechar`

```sh
mentoria-agente notificacao fechar plano
```

Encerra a ativa como `fechada`, registra o instante e aumenta a versão. Aceita id ou chave. Ausente ou encerrada: código 5. O resultado traz id, versão e app aberto.

Saída real (`resultado` do envelope, banco temporário):

```json
{
  "id": 1,
  "versao": 3,
  "app_aberto": false,
  "aviso": "O app está fechado; a notificação foi gravada e não aparecerá na próxima abertura."
}
```

### `notificacoes`

```sh
mentoria-agente notificacoes --estado fechada --limite 10
```

Lista paginada do cargo em uso e das notificações sem cargo, em ordem de id. `--estado`: `ativa|dispensada|expirada|acionada|fechada|perdida`; sem filtro, todos. Aceita os globais `--limite`, `--depois` e `--campos`, como as demais listas. Inclui estado, versão, conteúdo, ação, cargo, ator, `criada_em`, `atualizada_em` e `encerrada_em` (null enquanto ativa). O histórico permite saber se o dono dispensou ou acionou. Guia: [conteudo/notificacoes.md](conteudo/notificacoes.md).

Saída real (`dados` do envelope, banco temporário):

```json
[
  {
    "id": 1,
    "versao": 3,
    "chave": "plano",
    "tipo": "sucesso",
    "titulo": "Plano pronto",
    "texto": "",
    "contexto": "",
    "acao_rotulo": "Ver plano",
    "acao_tela": "cronograma",
    "acao_alvo": "2026-11-24",
    "acao_etapa": "",
    "duracao": 6,
    "progresso": 100,
    "estimativa": 60,
    "estado": "fechada",
    "cargo": "concordia-2026/analista-gestao-administrativa",
    "ator": "agente",
    "criada_em": "2026-11-24 02:00:45",
    "atualizada_em": "2026-11-24 02:00:45",
    "encerrada_em": "2026-11-24 02:00:45"
  }
]
```

## Assistente de IA

O assistente de IA integrado ao app (o chat do canto inferior direito; [assistente.md](assistente.md)). O agente se registra com o software uma vez (o prompt de configuração que o app copia diz como); a partir daí, cada pedido do chat é um turno de uma conversa que o app roda lançando `assistente rodar`, que chama a sua CLI sem janela, retomando a mesma sessão a cada pedido. Cada edital tem a sua conversa: as operações abaixo são da conversa do edital em uso (o em estudo, ou o de `--edital`). O que a CLI faz e diz vai para o banco, e o app mostra. O brain do banco (`<pasta do banco>/brain`) é a pasta de trabalho da CLI: o do programa copiado para lá, com a sua memória e o diário.

### `agente registrar`

Registra o agente de IA (troca o de antes; o teste e o uso recomeçam). `--tipo` é `claude` (Claude Code), `codex` ou `gemini` (Gemini CLI); `--comando` é o caminho absoluto do executável da sua CLI (no Linux, `command -v claude`; fora do PATH, como o Claude Code da extensão do VS Code, `readlink -f /proc/$PPID/exe`); `--versao` a versão dela. `--modelos` e `--esforcos` são as listas que o dono escolhe em Configurações, separadas por vírgula (até 24 cada; os nomes que a sua CLI aceita em `--model` e no esforço); `--modelo` e `--esforco`, o padrão (da lista; sem eles, o de antes, se o tipo é o mesmo). `--perfil` é `restrito` ou `completo` (veja `agente perfil`); sem ele, o registro nasce restrito quando a CLI o tem neste sistema e completo quando não, com o `aviso` dizendo isso. Copia o brain para a pasta do banco. O executável precisa existir.

```sh
mentoria-agente agente registrar --tipo claude --comando /usr/bin/claude --versao 2.1.325 \
  --modelos "fable,opus,sonnet,haiku" --esforcos "low,medium,high,xhigh,max" --modelo opus
```

Saída: `{"tipo":"claude","nome":"Claude Code","comando":"/usr/bin/claude","perfil":"restrito","brain":"/home/dono/.local/share/concurseiro/brain","aviso":null,"proximo":"..."}`.

### `agente`

O agente registrado (`null` se nenhum): o tipo, o nome, o executável, a versão, o perfil (e se o restrito existe para a CLI neste sistema: `restrito.disponivel`, com o `motivo` quando não), as listas, o padrão, o último teste (`ok`, `em`, `mensagem`) e o uso (`em`, `nota` e as `janelas`: `nome`, `usado` em %, `minutos` e `volta_em` na hora local).

```json
{"tipo":"claude","nome":"Claude Code","comando":"/usr/bin/claude","versao":"2.1.325",
 "perfil":"restrito","restrito":{"disponivel":true,"motivo":null},
 "modelos":["opus","sonnet"],"esforcos":["low","high"],"modelo":"opus","esforco":"",
 "registrado_em":"2026-11-24 08:00:00","teste":{"ok":true,"em":"2026-11-24 08:00:05",
 "mensagem":"Conectado: a CLI respondeu."},"uso":{"em":"2026-11-24 08:00:05","nota":"",
 "janelas":[{"nome":"Janela de 5 horas","usado":23.0,"minutos":300,"volta_em":"2026-11-24 07:00:00"},
 {"nome":"Semanal","usado":15.0,"minutos":10080,"volta_em":"2026-11-30 13:30:00"}]}}
```

### `agente padrao`

O modelo (`--modelo`) e o esforço (`--esforco`) padrão dos pedidos do chat, da lista registrada (vazio: o da CLI). O dono escolhe pelo app; esta operação é a mesma escolha pelo terminal.

```sh
mentoria-agente agente padrao --modelo opus --esforco high
```

### `agente perfil`

As permissões da CLI nos pedidos do chat (`--perfil`, obrigatório). O dono escolhe em Configurações; esta operação é a mesma escolha pelo terminal.

- `restrito`: a CLI escreve só no brain e na pasta dos arquivos dos pedidos (`<pasta do banco>/arquivos`; o Claude Code também só lê ali), e o banco ela muda só pelas ferramentas do `mcp --restrito`. O Claude Code roda com `--restricted` (sem terminal, as ferramentas de arquivo presas a essas pastas, sem as configurações e os MCP do usuário); o Codex, no sandbox dele (os comandos escrevem só nessas pastas, sem o `/tmp` e sem rede; ele lê o disco todo), sem a configuração do usuário. Existe para o Claude Code (Linux e Windows) e para o Codex no Linux; o Gemini CLI não tem.
- `completo`: a CLI roda sem pedir aprovação (os comandos e os arquivos do computador inteiro).

Pedir o restrito para uma CLI sem ele é recusado (`dado_invalido`), e um restrito gravado numa CLI sem ele (um banco trazido de outro sistema) não roda: o pedido termina em erro, sem virar completo.

```sh
mentoria-agente agente perfil --perfil restrito
```

Saída: `{"perfil":"restrito"}`.

### `agente testar`

Roda a CLI de verdade sem gastar: o Claude Code responde o `/usage` (sem turno do modelo) com o uso das janelas; o Codex e o Gemini mostram a versão, e o uso do Codex vem do arquivo da sessão mais nova dele (`~/.codex/sessions`). Grava o teste e o uso, que o app mostra em Configurações (o Claude como "Conectado"; o Codex e o Gemini, cujo teste só comprova que o programa abre, como "Disponível"; a mensagem deles diz que a conta só é conferida no primeiro pedido do chat: "A CLI respondeu (0.56.0). A conta dela só é conferida no primeiro pedido do chat."). O resultado é do registro testado: se outro agente se registrar enquanto a CLI responde, nada é gravado para ele, e a operação sai com o erro do banco ("outro agente se registrou depois disso, e nada foi gravado para ele"). O uso lido no fim de um turno segue a mesma regra.

```sh
mentoria-agente agente testar
```

Saída: `{"ok":true,"mensagem":"Conectado: a CLI respondeu.","janelas":2}`.

### `agente remover`

Desvincula o agente: o chat do app volta a ficar bloqueado até um novo registro. A conversa fica no banco.

### `assistente enviar`

Um pedido pela conversa do chat, rodado na hora (o mesmo que o app faz, pelo terminal): o turno entra na fila e roda (a CLI, o que ela faz gravado no banco, o fim). `--origem` é `chat`, `sugestao` ou `terminal` (o padrão); `--contexto`, a linha do que o dono vê no app. Um só pedido de cada vez: com outro em andamento, é recusado.

```sh
mentoria-agente assistente enviar "Monte o plano de amanhã" --contexto "Tela: Cronograma"
```

Saída: `{"turno":3,"estado":"concluido","resposta":"...","erro":null}` (`erro` com o motivo quando a CLI falhou: a última saída de erro dela).

### `assistente rodar`

Roda o pedido `--turno` da fila: o app lança esta operação, sem janela, para cada pedido do chat. Faz do processo o líder de um grupo (o app cancela matando o grupo), roda a CLI na pasta do brain com o pedido (e, no começo de uma conversa, o que o agente precisa saber do lugar), lê a saída linha a linha e grava os eventos: o texto (aos pedaços, enquanto chega), as ferramentas que a CLI usou, os avisos e o fim. A sessão da CLI fica na conversa (o próximo pedido a retoma) e o uso das janelas, no registro.

### `assistente cancelar`

Para o pedido em andamento: marca cancelado e mata o processo que o roda (e a CLI com ele). Sem pedido em andamento, código 5.

### `assistente nova`

Começa outra conversa no edital em uso: o próximo pedido abre uma sessão nova na CLI. Recusado com um pedido em andamento.

### `assistente historico`

Os últimos pedidos da conversa (`--turnos`, de 1 a 200; 10 por padrão), cada um com o estado, a resposta, o erro e os eventos (`tipo`: `texto`, `ferramenta`, `erro`, `aviso`).

```sh
mentoria-agente assistente historico --turnos 3
```

### `brain preparar`

Copia o brain do programa para a pasta do banco (`<pasta do banco>/brain`): o README, a API, as metodologias, as fichas de conferência e as regras da memória trocam quando mudaram, e o que saiu do programa em `API/`, `metodologias/` e `fichas/` sai também da pasta do banco; a memória e o diário não são tocados (os modelos entram só quando faltam). Saída: `{"brain":"...","aviso":null}`. Uma pasta do brain que é um link para fora dele não é atravessada: o aviso diz qual (`a pasta ... do brain é um link que sai dele`), e nada é gravado fora.
