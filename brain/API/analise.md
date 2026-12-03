# Análise: visões e consultas

Quando nenhuma operação de [operacoes.md](operacoes.md) responde, uma consulta somente leitura: `mentoria-agente sql "SELECT …"` (uma instrução por chamada, até 200 linhas; `--maximo` até 5000). As visões `v_*` são o contrato estável e contam como a tela; `mentoria-agente esquema --visoes` lista todas com as colunas. Para o dia de estudo, use `(SELECT hoje FROM v_virada)`, nunca `date('now')`. As consultas daqui também rodam no `sqlite3 -readonly`, de preferência numa cópia ([outras-ferramentas.md](outras-ferramentas.md#ler-o-banco-direto)).

## Visões

As da tabela abaixo são estáveis: colunas só são acrescentadas, no fim, por migração (as internas, depois da tabela, não têm essa garantia). "Tópico" é item marcável (sem filhos) do cargo ativo; "hoje" é o dia de estudo de agora (`v_virada`); pesos em centésimos de ponto. Em todas, como na tela: o progresso do dia conta só os blocos que não são adicionais; as questões do dia e do bloco são as das baterias ligadas a eles, contadas pela primeira tentativa de cada uma (`v_bateria_primeira`; a meta manual dos objetivos não entra); o tempo de estudo é o de `v_tempo_estudo`, sem cronômetro, e as colunas de foco são o histórico do cronômetro antigo.

| Visão | Responde |
|---|---|
| `v_virada` | uma linha: a hora em que o dia de estudo vira (`vira_as`, "00:00" sem a preferência `dia_vira_as`), o modificador que leva um instante ao dia de estudo (`desvio`, "-00:00": `date(inicio, desvio)`) e o dia de estudo de agora (`hoje`) |
| `v_crono_dia_json` | cada dia no formato do arquivo, com o plano e o autor que o escreveram (com as `partes` de cada bloco): para ler, mudar e importar de volta |
| `v_item` | a árvore do cargo ativo: matéria, posição (`pos`), rótulo com o caminho, marcação |
| `v_bloco` | cada bloco: matéria, situação (`concluido`, `planejado`, `atrasado`, `aguardando_correcao` (feito, as discursivas esperam a correção), `aguardando_agente` (feito, um objetivo do agente espera por você), `replanejado` com `destino`, `descartado`, `nao_feito` numa adicional), tarefas, questões, foco; os itens (`itens`, `itens_feitos`, `itens_aguardando`, `itens_agente`) e quem concluiu (`concluido_por`: `auto`, `agente`, `dono`) |
| `v_bloco_materia` | as matérias de cada bloco e a fração dele que cabe a cada uma |
| `v_bloco_topico` | que tópicos cada bloco cobre (ligar um assunto cobre os tópicos dele; ligar a matéria não conta) |
| `v_contato` | cada contato com um tópico: bloco concluído, ou tarefa ligada ao tópico cumprida |
| `v_topico` | o histórico de cada tópico: blocos, estudos, revisões, baterias, foco, atrasos, primeiro estudo, última revisão, último contato, próximo, dias sem contato |
| `v_falta_estudar` | tópicos não marcados no edital (os em progresso, com partes estudadas, entram) |
| `v_topico_partes` | o estudo em partes: cada tópico do cargo ativo com alguma parte estudada, com `feitas`, `partes` (o total) e `ultima` (a data da parte mais recente); `feitas < partes` = em progresso |
| `v_nunca_planejado` | tópicos que nenhum bloco cobriu |
| `v_dia` | planejado × feito por dia: blocos, minutos, tarefas, questões, foco; adicionais à parte; o plano que valia quando o dia começou |
| `v_andamento_materia` | por matéria: peso, tópicos feitos e que faltam, blocos até ontem, feitos, atrasados e planejados, foco e % do tempo |
| `v_andamento_semana` | por semana (segunda a domingo): blocos, minutos, questões, foco, tópicos marcados |
| `v_tempo` | foco por matéria e tipo de bloco; previsto × real dos blocos concluídos (o histórico: ver abaixo) |
| `v_tempo_estudo` | **o tempo de estudo**: uma linha por coisa feita, no dia de estudo dela: a duração de cada material marcado como estudado (`origem = 'material'`), os segundos de cada resposta de treino (`questao`, com a `bateria`), o tempo de cada simulado entregue (`simulado`) e o tempo de escrita de cada discursiva respondida fora de simulado (`discursiva`, até 2 horas cada) |
| `v_tempo_estudo_dia` | o tempo de estudo de cada dia de estudo (`dia`, `segundos`): a soma de `v_tempo_estudo` no dia, lida das contas prontas; um dia sem estudo não tem linha. Para o tempo de um dia ou de uma faixa de dias, prefira esta à soma de `v_tempo_estudo`, que percorre cada resposta |
| `v_bloco_tempo` | o tempo de estudo de cada bloco do plano: as entradas de `v_tempo_estudo` do mesmo dia de estudo que ele cita (material, respostas das baterias dele, simulado dele), cada uma num bloco só ([os indicadores](banco-de-dados.md#5-as-visões-e-os-indicadores)) |
| `v_atrasado` | blocos de dias passados não concluídos (sem as adicionais), o que faltou e a decisão: atrasado, replanejado ou descartado |
| `v_ritmo` | uma linha: dias até a prova (e se a data é confirmada), tópicos que faltam, ritmo necessário × das 2 últimas semanas, as horas de estudo dos últimos 7 dias (`horas_estudo_7d`), dias sem plano até a prova |
| `v_material` | cada material vivo do cargo ativo: grupo, assunto, tipo, origem, cache do YouTube, duração, progresso e o `json` para ler, mudar e importar de volta (colunas em [conteudo/materiais.md](conteudo/materiais.md)) |
| `v_material_materia` | por matéria: materiais, estudados, itens com material, duração total e estudada, sem duração |
| `v_material_topico` | cobertura por tópico: materiais (do tópico ou de um assunto acima), próprios, estudados, vídeos, textos, duração |
| `v_material_por_estudar` | materiais não estudados, com os tópicos que o grupo cobre e quantos o dono já marcou |
| `v_nota` | cada nota viva do cargo ativo: o lugar no edital, o tipo, a versão, o tamanho, as revisões, a favorita e o `json` para ler, mudar e importar de volta (colunas em [conteudo/notas.md](conteudo/notas.md)) |
| `v_nota_item` | as ligações das notas aos itens do edital |
| `v_revisao_item` | por item do edital: as notas que tratam dele e as revisões do dono nelas (o "Revisado N×") |
| `v_cobertura_notas` | o que falta nas notas: tópicos estudados sem nota, tópicos sem nota, notas nunca revisadas |
| `v_questao` | cada questão viva do cargo ativo: origem, estado, versão, o local no edital, o resumo das tentativas (`tentativas`, `acertos`, `primeira_certa`, `ultima_certa`), `marcada_em` e o `json` para ler, mudar e importar de volta ([conteudo/questoes.md](conteudo/questoes.md)) |
| `v_questao_local`, `v_questao_sem_item` | o item principal de cada questão e a matéria dele; as questões cujo item principal saiu do edital |
| `v_tentativa` | cada resposta: `primeira` (a primeira da questão) ou repetição, `conta` (a questão está validada e viva), o dia de estudo, a matéria, a dificuldade percebida e a estimada |
| `v_questao_para_rever` | as questões cuja última tentativa foi errada ou que o dono marcou para revisão |
| `v_questao_item` | por item do edital (qualquer nível): as questões no item e abaixo dele, as feitas e as certas na primeira tentativa |
| `v_bateria` | cada bateria viva: questões, feitas, certas (da primeira tentativa de cada), tempo, quando terminou e o bloco do Cronograma que a cita |
| `v_simulado` | cada simulado do cargo ativo: questões, nota máxima, mínima do cargo, se é completo (`completo`), as sessões entregues (`entregues`), a sessão aberta (`sessao_aberta`) e a última entrega |
| `v_simulado_sessao`, `v_simulado_resposta`, `v_simulado_materia` | **só sessões entregues e não descartadas** (o dono resetou o simulado: `simulado_sessao.descartada_em`; as tentativas dele continuam em `v_tentativa`): nota e se passou do mínimo; cada questão (resposta, acerto, valor); a nota por matéria |
| `v_discursiva` | cada discursiva viva do cargo ativo: `tipo` (a curta, a discursiva, a redação ou a peça), `titulo`, `tema`, `estado`, as linhas e o tempo pedidos, a versão, o lugar no edital (`materia`, `principal`, `rotulo`), os `criterios`, quantas `respostas` e quantas `pendentes` (esperando a correção) e `marcada_em` |
| `v_discursiva_resposta` | cada resposta discursiva do dono: a questão (`tipo`, `titulo`), a versão que ele viu, o `numero` (1 = a primeira), o envio, os segundos, o tamanho (`caracteres`, `linhas`), o `estado` (`pendente`, `corrigida` ou `conferida`, a curta), o `veredito`, a `nota` sobre a `nota_max`, o `resumo` e quem corrigiu, e quantos `apontamentos` |
| `v_discursiva_apontamento` | os apontamentos de cada correção (`resposta`, `numero`, `tipo`, `categoria`, `titulo`, o `trecho` com `inicio` e `fim` no texto, `comentario`, `sugestao`) |
| `v_discursiva_feita` | por discursiva: quando ficou feita (`feito_em`: a primeira resposta corrigida, ou a curta conferida) e se já tem resposta (`respondida`) |
| `v_bateria_discursiva`, `v_simulado_discursiva` | as discursivas de cada bateria e de cada simulado, na ordem, com o valor; na bateria, o estado, o veredito e a nota da última resposta e o `feito_em` |
| `v_simulado_sessao_discursiva` | por sessão entregue e discursiva: a resposta, o `estado` (`branco`, `pendente`, `corrigida`, `conferida`) e os `pontos` em centésimos (nulo enquanto espera a correção) |
| `v_acerto_semana` | acerto por matéria por semana (a questão conta em cada matéria a que pertence, por qualquer ligação), nos modos `primeiras`, `todas` e `simulados`, com `amostra_suficiente` (8 questões) |
| `v_consistencia`, `v_sequencia` | um dia por linha da preparação: plano, estudo, respostas, questões das baterias, o nível do calendário e as sequências; `v_sequencia` é a linha de hoje (definições nos [indicadores](banco-de-dados.md#5-as-visões-e-os-indicadores)) |
| `v_acervo`, `v_item_questao`, `v_meta_simulado` | o acervo do edital com cada questão uma vez; os pares item × questão; a meta do simulado do cargo e a nota mínima do edital |
| `v_ponto_critico` | os itens de menor acerto nas primeiras tentativas e o impacto na nota (`amostra_suficiente`: 5 tentativas) |
| `v_observacao` | as observações dos agentes, por lote |
| `v_escopo` | uma linha: o cargo em uso nesta leitura (`cargo`): o ativo, ou o do `--edital` |
| `v_preparacao` | uma linha: o primeiro dia da preparação (`primeiro_dia`): o primeiro plano, marcação no edital, resposta, material estudado com duração, entrega de simulado, revisão de nota ou discursiva respondida |
| `v_etapa` | as etapas da preparação declaradas pelos agentes nas observações (`etapa`, `lote`, `escrito_em`); a Evolução mostra a mais recente |
| `v_etapa_plano` | o plano de etapas em vigor (o do relatório mais recente que trouxe `etapas`): `ordem`, `etapa`, `inicio`, `fim`, `dias`, `lote`, `escrito_em`; a trilha da Evolução e a `conferir` o leem |
| `v_bateria_primeira` | a primeira tentativa de cada questão em cada bateria (`bateria`, `questao`, `certa`, `segundos`, `respondida_em`): o resultado da bateria |
| `v_nota_leitura` | quando o dono abriu cada nota pela primeira e pela última vez (`nota`, `primeira`, `ultima`) |
| `v_mudanca` | o diário de mudanças (`id`, `instante`, `ator`, `cargo`, `dominio`, `chave`, `acao`, `detalhe`), o mesmo da operação `mudancas` |
| `v_pedido` | os pedidos do dono (`id`, `tipo` (`analise_edital` ou `plano_pre_edital`), `estado`, `arquivo`, `sha256`, `nome_original` (os três nulos num pré-edital sem PDF), `parametros`, `mensagem`, `cargo`, `criado_em`, `atualizado_em`), os mesmos da operação `pedidos` |
| `v_notificacao` | os avisos dos agentes no cargo em uso (e os sem cargo), com o histórico: o `estado`, o texto, a ação, o progresso e quando cada um foi criado, atualizado e encerrado; os mesmos da operação `notificacoes` |
| `v_personalizacao` | o que vale no cargo em uso para cada chave do catálogo (`chave`, `parte`, `alvo`): o `valor` e a camada de onde veio (`origem`), o valor de cada camada (`global`, `dono`, `agente`, com o `motivo` do agente) e o `padrao`; os mesmos da operação `personalizacao` |
| `v_ficha` | a ficha de cada edital (`cargo`, `ficha` (as colunas e os blocos, em JSON), `autor`, `atualizada_em`): o que Configurações mostra |

**Internas, sem garantia.** Estas servem ao app e podem mudar ou sair numa migração sem aviso; para o mesmo assunto, use a visão estável ao lado: `v_bloco_item_todos` (os itens de cada bloco, de todos os cargos, a peça de que `v_bloco` tira `itens` e `itens_feitos`: use `v_bloco`), `v_material_grupo` (as contas da aba Materiais por grupo: use `v_material_materia` e `v_material_topico`), `v_agente_ia`, `v_assistente_turno` e `v_assistente_evento` (o registro e a conversa do assistente de IA: use as operações de [operacoes.md](operacoes.md#assistente-de-ia)).

As tabelas também não são contrato: uma migração pode mudá-las, e uma consulta que dure lê as visões. Tabelas, se precisar ir além (as de um cargo, como `crono_dia`, `bateria` e `simulado`, são visões sobre as tabelas `<nome>_todos`, filtradas pelo cargo em uso): `edital`, `cargo`, `item`, `marcacao`, `sessao_foco`, `crono_plano`, `crono_dia`, `crono_bloco`, `crono_tarefa`, `crono_bloco_item`, `crono_bloco_origem`, `crono_bloco_descarte`, `crono_dia_versao`, `crono_bloco_feito`, `crono_tarefa_feito`, `crono_tipo`, `crono_unidade`, `material`, `material_lote`, `material_feito`, `material_tipo`, `youtube`, `nota`, `nota_tipo`, `nota_lote`, `nota_item`, `nota_versao`, `nota_imagem`, `nota_revisao`, `nota_favorita`, `ia_lote`, `texto_base`, `questao`, `alternativa`, `questao_item`, `questao_versao`, `questao_origem`, `questao_dificuldade`, `bateria`, `bateria_questao`, `simulado`, `simulado_questao`, `simulado_sessao`, `simulado_resposta`, `tentativa`, `questao_marcada`, `observacao`, `crono_bloco_material` (descritas, coluna a coluna, em [banco-de-dados.md](banco-de-dados.md#7-as-tabelas-coluna-a-coluna)).

## Consultas de exemplo

```sql
-- Onde estamos.
SELECT * FROM v_ritmo;
SELECT nome, pct_peso, faltam, blocos_atrasados, minutos_foco, pct_tempo FROM v_andamento_materia ORDER BY ordem;

-- Fila de revisão espaçada: o próximo passo (1, 7 ou 30 dias depois do primeiro estudo) já venceu.
SELECT materia_nome, rotulo, primeiro_estudo, revisoes, ultima_revisao
FROM v_topico
WHERE primeiro_estudo IS NOT NULL
  AND date(primeiro_estudo, CASE revisoes WHEN 0 THEN '+1 day' WHEN 1 THEN '+7 days' ELSE '+30 days' END)
      <= (SELECT hoje FROM v_virada)
  AND (proximo IS NULL)
ORDER BY materia_pontos DESC, primeiro_estudo;

-- O que ficou para trás e ainda não teve decisão (replanejar com origem ou descartar).
SELECT data, bloco, materia_nome, pendentes FROM v_atrasado WHERE situacao = 'atrasado' ORDER BY data;

-- Tópicos de mais peso que nunca entraram no plano.
SELECT materia_nome, rotulo FROM v_nunca_planejado ORDER BY materia_pontos DESC, pos;

-- Adesão por dia da semana (quais dias o plano não cabe).
SELECT dia_semana, count(*) AS dias, sum(blocos) AS blocos, sum(blocos_feitos) AS feitos,
       sum(minutos_inicio) AS previsto,
       sum((SELECT coalesce(sum(t.segundos), 0) FROM v_tempo_estudo_dia AS t WHERE t.dia = v_dia.data))
           / 60 AS estudo
FROM v_dia WHERE data < (SELECT hoje FROM v_virada)
GROUP BY strftime('%w', data) ORDER BY strftime('%w', data);

-- Calibração: quanto o dono leva de verdade, por tipo de bloco (o tempo de estudo do bloco).
SELECT b.tipo, count(*) AS blocos, sum(b.minutos) AS previsto, sum(t.segundos) / 60 AS real
FROM v_bloco AS b JOIN v_bloco_tempo AS t ON t.data = b.data AND t.bloco = b.bloco
WHERE b.concluido_em IS NOT NULL AND t.segundos > 0 GROUP BY b.tipo;

-- O que um replanejamento mudou num dia: as versões anteriores, da mais nova para a mais velha.
SELECT v.data, p.autor, p.chave, s.importado_em AS substituida_em, v.conteudo
FROM crono_dia_versao AS v
JOIN crono_plano AS p ON p.id = v.plano
JOIN crono_plano AS s ON s.id = v.substituida_por
WHERE v.data = '2026-11-20' ORDER BY s.importado_em DESC;

-- Ligações a chaves que saíram do edital numa reimportação (replaneje esses blocos).
SELECT bi.data, bi.bloco, bi.item FROM crono_bloco_item AS bi
LEFT JOIN item AS i ON i.chave = bi.item WHERE i.chave IS NULL AND bi.data >= (SELECT hoje FROM v_virada);

-- Minutos de estudo por dia de estudo, por origem (a resposta das 00h30 conta no dia anterior).
SELECT dia, origem, sum(segundos) / 60 AS minutos FROM v_tempo_estudo GROUP BY dia, origem ORDER BY dia;
```

**O tempo de estudo** é `v_tempo_estudo` e `v_bloco_tempo`: o app não tem mais cronômetro, e o tempo é estimado pelo que foi feito. Por isso, ligue os materiais com a duração certa (o vídeo traz a dele; num PDF ou artigo, sem duração, o estudo não soma tempo) e as baterias aos blocos. As colunas de foco das visões antigas (`v_bloco.segundos_foco`, `v_dia.minutos_foco_dia`, `v_andamento_materia.minutos_foco`, `v_andamento_semana.minutos_foco`, `v_tempo`, `v_topico.segundos_foco`) leem `sessao_foco`: são o histórico do cronômetro antigo.

As visões contam "hoje" pelo relógio (o dia de estudo de agora). Para ver como algo estava numa data, use as colunas de data de `v_bloco` com um parâmetro (sem o `date()`, o `sqlite3` faz a conta 2026 − 11 − 12). Os instantes (`concluido_em`, `atualizado_em`, `inicio`) vão ao dia de estudo com `date(instante, desvio)`:

```bash
sqlite3 -readonly -cmd ".parameter set :hoje date('2026-11-12')" "$BANCO"
```

```sql
-- Blocos que estavam atrasados em :hoje (dias antes dele, não concluídos até ele).
SELECT data, bloco, titulo FROM v_bloco
WHERE NOT adicional AND data < :hoje
  AND (concluido_em IS NULL OR date(concluido_em, (SELECT desvio FROM v_virada)) >= :hoje)
ORDER BY data;
```

## O que ainda não dá para saber

Agora o banco tem os **acertos** (`v_tentativa`, `v_questao_item`, `v_acerto_semana`), a nota dos simulados contra a mínima e o tempo por questão. O que ainda não tem: a **causa** do erro (teoria, atenção, leitura: trate como hipótese, método [04](../metodologias/04-acompanhar.md), §3), a revisão espaçada com data prevista (a consulta de "Fila de revisão" acima é só um lembrete; o intervalo segue o método, [05](../metodologias/05-referencias.md), §3), as etapas do plano e a diferença entre descanso planejado e dia indisponível (um dia sem blocos é "sem meta"), e o esforço estimado por tópico (a cobertura é por tópicos). Com amostra pequena, diga o `n` e não conclua.
