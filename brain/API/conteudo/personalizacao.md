# A personalização

Você adapta o app ao estudo do dono sem código: as metas e os limiares que as telas usam, a cor de cada matéria e as seções da Evolução. O que existe para ajustar é um catálogo fechado; a operação `personalizacao` o lista, com o que cada chave muda na tela, os limites e o que vale agora. Os campos e as mensagens estão em [O formato](#o-formato), abaixo.

## A regra que vale para tudo

A escolha do dono vence a sua. Ele escolhe pelo app (hoje, a meta do simulado, na lista de Simulados); você escreve na sua camada, por arquivo. Quando os dois existem, vale a dele, e a sua fica guardada (o catálogo mostra `origem: dono`). Nunca tente contornar: sugira no chat, e ele decide. Entre os seus ajustes, o do edital vence o global.

## Quando

- **Na primeira sessão e quando a rotina muda.** A consistência da Evolução conta um dia cheio com o plano cumprido e 3 horas de estudo; quem estuda 2 horas por dia nunca veria o tom mais forte. Ajuste `meta.consistencia.segundos_cheio` e `segundos_meio` à rotina que o dono consegue manter de verdade (a memória do estudante diz qual é), não à ideal.
- **Quando o edital pede.** `meta.acerto` por matéria: a matéria de maior peso, ou a de nota de corte própria, ganha uma meta acima das outras. O app a mostra (o cartão da matéria na capa de Questões, "meta 80%"; a dica do gráfico do acerto na Evolução, a distância), e as cores do acerto da matéria passam a ser por ela: na meta ou acima, a cor boa; até 10 pontos abaixo, âmbar; mais, vermelho. Compare o acerto com ela na análise (`desempenho`) e diga ao dono a distância nas observações. Ajuste só as que você vai acompanhar.
- **Com o dono.** A meta do simulado é dele (9,50 por padrão). Ajuste só se ele pedir, ou proponha no chat.
- **Quando a fase muda.** `organizacao.evolucao.secoes` escolhe as seções da Evolução e a ordem delas: no começo, a consistência e as etapas na frente; na fase dos simulados, a nota dos simulados e o acerto. A que fica de fora some da página, mas o dono vê, no fim dela, quais você ocultou, e pode mostrá-las. Oculte o que ainda não diz nada (os radares sem simulado), nunca o que incomoda: a consistência ruim é a que ele mais precisa ver.
- **Quando o dono tem as cores dele.** `aparencia.materia.cor` dá a uma matéria uma das seis cores da paleta (rosa, azul, ambar, violeta, coral, ciano): as do caderno ou dos marcadores que ele já usa. Sem ajuste, a cor vem da ordem da matéria na prova, que muda quando o edital é remontado; a escolhida fica, e as outras desviam dela. Não dê a mesma cor a duas matérias: nos gráficos, elas ficariam iguais. O ícone da matéria não está aqui: é o `icone` dela no edital.

## Como

1. Leia o catálogo (`personalizacao`): o que vale, quem definiu e por quê.
2. Escreva o arquivo, com `escrito_em` igual ao instante em que você leu, e um `motivo` em cada ajuste: o dono o lê no diário, e um ajuste sem porquê parece arbitrário.
3. Valide (`validar`) e importe (`importar`). O arquivo velho (um ajuste que outro agente mudou depois que você leu) é recusado: leia de novo e refaça.
4. Registre a decisão na memória do edital (o plano ou as decisões), com o motivo.

```json
{
  "formato": "concurseiro-personalizacao", "versao": 1,
  "lote": { "chave": "rotina-2h", "autor": "claude", "escrito_em": "2026-11-27 19:00:00",
            "nota": "O dono estuda duas horas por dia útil." },
  "ajustes": [
    { "chave": "meta.consistencia.segundos_cheio", "valor": 7200,
      "motivo": "Duas horas por dia: com as três horas do padrão, o tom mais forte nunca aparecia." },
    { "chave": "meta.consistencia.segundos_meio", "valor": 3600 },
    { "chave": "meta.acerto", "alvo": "concordia-2026/analista-gestao-administrativa/lingua-portuguesa",
      "valor": 80, "motivo": "A banca cobra muito português: a meta acima da média." },
    { "chave": "organizacao.evolucao.secoes",
      "valor": ["consistencia", "etapas", "progresso", "acerto", "atividade", "observacoes"],
      "motivo": "Começo da teoria: sem simulado ainda, os radares e a nota não dizem nada." }
  ]
}
```

Para tirar um ajuste: `personalizacao remover --chave K [--alvo A]`, ou a lista `remover` no arquivo. Para voltar tudo o que você ajustou no edital: `personalizacao voltar`.

## O que não fazer

- Ajustar para o número ficar bonito: uma meta de consistência baixa demais esconde a falta de estudo. O limiar é a rotina sustentável, e a Evolução tem de continuar dizendo a verdade.
- Mexer de novo a cada sessão: uma meta que muda toda semana não mede nada. Mude quando a rotina ou a fase mudarem, e diga por quê.
- Ajustar no global o que é de um edital: o global vale para todos os editais do dono.

O catálogo cresce com o programa: o que existe é sempre o que `personalizacao` lista.

## O formato

O que o agente adapta no app ao estudo do dono: as chaves de um catálogo fechado (`personalizacao_catalogo`; a operação `personalizacao` o lista), cada uma com o tipo, os limites, o padrão, o alvo e os escopos. Os valores ficam em `personalizacao`, por camadas: o cargo (`''` = global), a chave, o alvo (a chave de uma matéria; `''` quando a chave não tem) e quem definiu (`dono`, pelo app; `agente`, por arquivo), com o autor, o lote, o motivo e o instante. O que vale (`v_personalizacao`, no cargo em uso): o dono no edital, o dono global, o agente no edital, o agente global e o padrão, nessa ordem. Um arquivo grava só a camada do agente.

```json
{
  "formato": "concurseiro-personalizacao", "versao": 1,
  "lote": { "chave": "rotina-2h", "autor": "claude", "escrito_em": "2026-11-27 19:00:00" },
  "cargo": "concordia-2026/analista-gestao-administrativa",
  "ajustes": [
    { "chave": "meta.consistencia.segundos_cheio", "valor": 7200, "motivo": "..." },
    { "chave": "meta.acerto", "alvo": "concordia-2026/analista-gestao-administrativa/lingua-portuguesa", "valor": 80 }
  ],
  "remover": [ { "chave": "meta.consistencia.segundos_meio", "escopo": "global" } ]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato`, `versao` | sim | | `"concurseiro-personalizacao"` e `1` |
| `lote.chave`, `.autor`, `.escrito_em`, `.nota` | sim (a nota, não) | | como o lote dos materiais, com a nota até 300; o autor é um agente (`claude`, `codex` ou `gemini`: o dono escolhe pelo app) |
| `cargo` | não | chave de cargo | sem ele, o das matérias citadas como alvo, ou o cargo em uso |
| `ajustes` | um dos dois | lista | até 100 |
| `.chave` | sim | nome | uma chave do catálogo |
| `.escopo` | não | `edital` (padrão) ou `global` | o que a chave aceita (`escopos` no catálogo; uma chave com alvo de matéria declara só o edital, e o catálogo garante) |
| `.alvo` | conforme a chave | texto | a chave de uma matéria do cargo, quando a chave tem alvo; proibido quando não tem |
| `.valor` | sim | o tipo da chave | `inteiro` entre o mínimo e o máximo; `escolha` uma das opções; `booleano`; `lista` das opções, sem repetir, com o mínimo ao máximo de elementos |
| `.motivo` | não | texto | até 300: o porquê, que o dono vê no diário e no catálogo |
| `remover` | um dos dois | lista | até 100: `chave`, `escopo` e `alvo`, como nos ajustes |

As chaves desta versão: `meta.simulado.centesimos` (1 a 1000, padrão 950: a meta dos simulados, que o dono também ajusta na lista de Simulados), `meta.consistencia.segundos_cheio` (1800 a 43200, padrão 10800: o estudo que, com o plano cumprido, dá o nível mais forte da consistência), `meta.consistencia.segundos_meio` (600 a 43200, padrão 5400: o estudo que conta como meio dia sem o plano; nunca acima do cheio), `meta.consistencia.plano_meio` (10 a 100, padrão 50: a porcentagem do plano que conta como meio dia), `meta.acerto` (alvo: uma matéria; 1 a 100, sem padrão: a meta de acerto dela, que o app mostra na capa de Questões e na dica do acerto da Evolução, e que dá as cores do acerto da matéria), `aparencia.materia.cor` (alvo: uma matéria; uma escolha entre `rosa`, `azul`, `ambar`, `violeta`, `coral` e `ciano`, a paleta das matérias; sem padrão: a cor pela ordem da matéria na prova, e uma já escolhida para outra passa à próxima livre) e `organizacao.evolucao.secoes` (uma lista de 1 a 8 entre `etapas`, `radares`, `consistencia`, `acerto`, `atividade`, `notas`, `progresso` e `observacoes`; padrão: as oito nessa ordem: as seções da Evolução abaixo das metas, na ordem; a que fica de fora não aparece, e a página diz ao dono quais o agente ocultou). `v_consistencia` lê os três limiares daqui; `v_meta_simulado`, a meta; o app, a cor e as seções.

Estados: `novo`, `alterado`, `igual`, `apagado` (a remoção do que o agente tinha) e `ausente` (a remoção do que não havia). O arquivo velho (um ajuste que outro lote gravou depois de `lote.escrito_em`) é recusado com `conflito`. O diário anota `configuracao`, a chave (com o alvo e `(global)`). Sai com `Importado: personalização rotina-2h de claude — 3 ajustes novos, 0 alterados, 0 iguais, 0 removidos`.

| Situação | Mensagem (exemplo real) |
|---|---|
| a chave | `ajustes[0].chave: "meta.inventada" não é uma chave da personalização (as que existem: aparencia.materia.cor, meta.acerto, ...)` |
| o valor | `ajustes[0].valor: 100 está fora da faixa (1800 a 43200 segundos)` · `ajustes[0].valor: precisa ser um número inteiro` · `ajustes[0].valor: não é um valor válido (use rosa, azul, ambar, violeta, coral, ciano)` · `ajustes[0].valor: a lista tem 0 elementos (de 1 a 8)` · `ajustes[0].valor: a lista só leva etapas, radares, consistencia, acerto, atividade, notas, progresso, observacoes` · `ajustes[0].valor: a lista repete um valor` |
| o alvo e o escopo | `ajustes[0].alvo: a chave "meta.consistencia.segundos_cheio" não tem alvo: tire o campo` · `ajustes[0].alvo: a chave "meta.acerto" pede o alvo (a chave de uma matéria do edital)` · `ajustes[0].escopo: a chave "meta.acerto" vale só no escopo edital` |
| a regra entre chaves | `ajustes: com este arquivo, o meio dia da consistência (20000 s) passaria do dia cheio (10800 s): ajuste os dois juntos` |
| o arquivo velho | `remover[0]: o ajuste "meta.consistencia.segundos_cheio" mudou depois que este arquivo foi escrito (2026-11-20 07:00:00): claude o gravou com "outro" em 2026-11-20 08:00:00; leia a personalização de novo (personalizacao) e refaça o arquivo` |
| o autor | `lote.autor: "dono" não é um agente (use claude, codex ou gemini: o dono escolhe pelo app)` |
