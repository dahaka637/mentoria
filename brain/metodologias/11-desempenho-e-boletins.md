# 11 — Desempenho e boletins

Medir serve para decidir. Este documento define o que medir, como ler números com pouca amostra, o status de cada tópico, a cadência das análises, o relatório que o aluno vê na Evolução e o boletim que o agente guarda por edital para comparar ao longo dos meses.

**Quando usar:** um objetivo de análise no plano ("Analisar a semana", "Análise do mês"); depois de um simulado; numa mudança de fase; quando o aluno pergunta "como estou?". **Dados:** `desempenho`, `erros`, `topicos`, as visões de [`../API/analise.md`](../API/analise.md) e [`../API/banco-de-dados.md`](../API/banco-de-dados.md).

Intervalos, ruído e acaso são aritmética e valem para qualquer prova. Limiares de status, de retenção e faixas de sinal são *(regra operacional)*: a pesquisa (de salas de aula, saúde e exames de outros países) dá a forma, não o número, e nenhum estudo liga métricas de treino à aprovação em concurso brasileiro. O agente ajusta os limiares e registra o ajuste em `memoria/decisoes.md`.

## 1. O que medir

- **Acerto na primeira tentativa** de questão validada e viva, sem consulta (`v_tentativa`: `primeira` e `conta`), a unidade de todas as contas. Separe por formato (Certo/Errado, múltipla escolha de 4 ou de 5, discursiva) e por origem (real, adaptada, gerada pelo agente): a gerada acompanha o tópico, mas fica fora da previsão de nota, porque a dificuldade dela diante da banca é desconhecida. Repetições são outra medida ("memória do item") e nunca se somam.
- **Chute rápido:** resposta abaixo de 10% da mediana do aluno no formato, com teto de 10 s *(regra operacional, adaptada do NT10 dos testes padronizados, que usa o tempo médio do item entre todos os candidatos)*. Mostre o acerto com e sem elas; acima de 5% das tentativas da semana, pergunte o motivo. `segundos` zero fica fora da mediana.
- **Janela do status:** as últimas 8 semanas (12, em matéria com pouca prática); o histórico serve à tendência.
- **Retenção:** o acerto em itens novos de um tópico 7 dias ou mais depois do último contato ([08](08-revisoes.md)), contra o *imediato* (bateria até 48 horas depois da teoria). O imediato mede desempenho, não aprendizagem: só o atrasado e misturado entra no status e na previsão *(evidência forte)*. Cair ao passar de baterias por tópico para questões misturadas é esperado.
- **Calibração:** o acerto por `dificuldade_percebida`, aproximação da confiança (o app não diz se a marca veio antes ou depois do resultado). O erro em "fácil" é o erro confiante, o mais útil de corrigir *(evidência moderada)*. Com 20 itens ou mais no nível *(regra operacional)*: acerto em "fácil" a partir de 90%, verde; 80% a 89%, amarelo; abaixo, vermelho (menos releitura, mais autoteste atrasado); acerto em "difícil" de 80% ou mais indica subconfiança.
- **Tempo:** a mediana por item e por formato contra o orçamento ([02](02-bancas-e-regras-da-prova.md) §5): (duração − discursiva ou redação − folha de respostas) ÷ itens, suposições escritas (a 1ª fase do Exame de Ordem, 300 min para 80 questões, com 15 min de folha, dá cerca de 214 s; a reserva de 10% do [09](09-simulados.md) §3 fica no plano de tempo, não no orçamento). Meça a fração acima de 1,5 vez o orçamento; só cobre velocidade na fase de simulados.
- **Simulados:** a nota pela regra do edital (com o desconto), os mínimos de cada parte, a distância ao corte, a média móvel dos completos ([09](09-simulados.md) §6).
- **Adesão:** minutos, blocos e revisões feitos contra o plano que valia no dia; é comportamento e se lê separada do resultado. **Cobertura:** a fração do edital ponderada pelo peso, com a primeira passada ("estudado", do agente) e, à parte, a *verificada* (8 tentativas ou mais).

O volume de questões não mede preparo: monitorar comportamento muda comportamento, não resultado (0,79 contra 0,14, sem confiança, em 138 experimentos quase todos de saúde; *evidência forte, com transferência incerta*).

## 2. Ler números com pouca amostra

**Toda taxa sai com o n:** "70% (14 de 20)", nunca "70%". Questões do mesmo texto-base, quase idênticas ou escolhidas a dedo não são amostra aleatória, e nenhuma conta corrige isso.

**O acaso.** Chutar dá 50% no Certo/Errado, 25% com 4 alternativas, 20% com 5. O conhecimento corrigido é k = (acerto − acaso) ÷ (1 − acaso); compare formatos e fixe limiares por k:

| k | Certo/Errado | 4 alternativas | 5 alternativas |
|---|---|---|---|
| 0,40 | 70% | 55% | 52% |
| 0,70 | 85% | 77,5% | 76% |
| 0,80 | 90% | 85% | 84% |

70% no Certo/Errado é k = 0,40; 70% em 5 alternativas, k = 0,63. O modelo ignora o conhecimento parcial: compara formatos, não é medida exata. O "80% é estar pronto" dos cursinhos não distingue formato, banca nem origem: ordem de grandeza, não critério *(relato)*.

**O intervalo.** Wilson de 95% (z = 1,96, p = x/n): (x + z²/2 ± z·√(n·p·(1−p) + z²/4)) ÷ (n + z²) *(cálculo)*. 4 de 5: 38% a 96%; 7 de 10: 40% a 89%; 14 de 20: 48% a 85%; 70 de 100: 60% a 78%. Com menos de 8 tentativas, evidência insuficiente. As amostras mínimas das visões (8 por matéria, 5 por ponto crítico) põem um ponto no gráfico, não decidem: com 5 a 8 itens o intervalo tem ±30 pontos.

**Priorizar com amostras diferentes:** estimativa encolhida, (acertos + m × 10) ÷ (n + 10), com m o acerto do aluno na matéria nas mesmas 8 semanas *(regra operacional; 5 em vez de 10 se a matéria tem menos de 30 itens)*. Com m = 65%, "2 de 2" vale 0,71 e "18 de 20", 0,82. Ela ordena; declarar domínio exige também o limite de Wilson (§3).

**Comparar períodos e ler tendência:**

- Só com 30 itens ou mais em cada período, e só é mudança a diferença maior que 2·√(p₁(1−p₁)/n₁ + p₂(1−p₂)/n₂) *(cálculo)*: com 100 itens por período, uns 13 pontos a 70% de acerto (de 9 a 14 conforme o acerto).
- **Regressão à média:** a matéria que despencou ou disparou numa semana tende a voltar sozinha; espere a próxima medida, salvo risco eliminatório, e não credite a volta ao plano.
- **Tendência:** a inclinação de uma reta sobre 6 semanas ou mais (ou 3 boletins mensais), com as tentativas agrupadas até cada ponto ter 20 itens. A regra "três medidas seguidas abaixo da meta" acertou menos que o acaso na maioria das simulações de monitoramento semanal, e no estudo análogo a decisão só firmou com 12 a 14 semanas: trate tendência curta como hipótese e, com os pontos em torno da meta, mantenha o plano *(evidência moderada, por analogia)*.

**Nota líquida e ruído.** No Certo/Errado com desconto igual ao acerto, cada item respondido rende em média 2a − 1 (65% de acerto, +0,30; 75%, +0,50; 85%, +0,70), o mesmo que o k. Traga três números: taxa de resposta, acerto nos respondidos e líquida por item ((certos − errados) ÷ total); o alvo se escreve em líquida. O branco está em [02](02-bancas-e-regras-da-prova.md) §3. Só pela amostra de itens, 80 questões a 70% têm ±10 pontos (95%), 120 a 75%, uns ±8, e 30 a 40 itens, ±14 a ±17; soma-se a diferença de dificuldade e o dia do candidato. Modelos de aprendiz (BKT, Elo, IRT, redes profundas) não valem o esforço com um aluno só *(evidência moderada)*.

## 3. O status de cada tópico

É a classificação interna do agente e vai para o boletim; o "estudado" do Edital é cobertura, outra coisa. Limiares em k (tabela do §2), sobre as primeiras tentativas da janela *(regra operacional)*.

| Status | Critério | O que o agente faz |
|---|---|---|
| Não iniciado · Em estudo | sem estudo nem tentativa · primeira passada em curso (partes) | o plano; bateria curta no fim |
| Evidência insuficiente | estudado, menos de 8 tentativas | diagnóstica de 8 a 12 itens novos |
| Frágil | estimativa encolhida com k abaixo de 0,40, 8 tentativas ou mais | reensinar (material, nota); checar pré-requisito |
| Em consolidação | k entre 0,40 e o limiar de domínio | prática dirigida aos erros, revisão espaçada |
| Dominado | o critério do [08](08-revisoes.md) §4 (três sessões boas em dias diferentes, 15 a 30 itens novos, Wilson inferior acima de k = 0,40), com a estimativa encolhida no limiar abaixo | manutenção |
| A verificar | dominado, sem contato além do intervalo de manutenção ([08](08-revisoes.md) §4) | 5 a 8 itens novos |
| Em risco | verificação com resultado fraco (k abaixo de 0,40) | intervalo pela metade e nova amostra; reensinar se de novo fraco |
| Travado | 15 tentativas ou mais em 3 semanas ou mais sem chegar a k = 0,40, ou dois ciclos de intervenção sem melhora, com adesão boa | trocar a intervenção; conversar |

**O limiar de domínio** começa em k = 0,70, de 0,65 a 0,80: 0,75 a 0,80 em peso alto, banca que desconta erro ou concurso muito disputado; 0,65 em peso baixo ou exame de corte baixo (a 1ª fase do Exame de Ordem pede 50%, *exigência*). Exigir 95% num tópico amplo gera excesso de prática, e as baterias do próprio app superestimam o ganho na prova da banca (ensino para o domínio, números em [14](14-fundamentos.md) §6; *evidência moderada*). Com k = 0,70, 30 itens e média da matéria de 65%, o domínio pede 24 acertos em 5 alternativas, 25 em 4 e 28 no Certo/Errado (com média de 80%, 23, 23 e 26) *(cálculo)*: o critério é duro no Certo/Errado de propósito, porque 75% ali é metade de conhecimento. Com poucas tentativas por tópico (município pequeno, banco novo), junte os do mesmo assunto e diga o nível do status. O ganho é gradual (uns 2,5 pontos por oportunidade; *evidência moderada*): "Travado" exige muitas oportunidades antes, e então muda-se a intervenção, não a quantidade.

**Exemplos** (hipotéticos). *Licitações*, 5 alternativas, 16 de 21, média da matéria 65%: (16 + 6,5) ÷ 31 = 0,73, k = 0,66, Wilson de 55% a 89%: consolidação; classifique os 5 erros ([07](07-questoes-e-erros.md) §6) e verifique em 7 dias ou mais. *Direito Penal*, Certo/Errado, 12 de 15, média 70%: (12 + 7) ÷ 25 = 0,76, k = 0,52: também consolidação.

## 4. A cadência das análises

| Análise | Quando | O que olha | Entrega |
|---|---|---|---|
| Semanal | toda semana, no último dia de estudo dela | adesão, revisões vencidas, erros com certeza alta, o tempo, o acerto da semana por matéria com n, as dificuldades novas | conversa curta, até 3 ajustes no plano, a nota no objetivo, o boletim semanal |
| Profunda | a cada 4 semanas, ou a cada 300 a 600 tentativas | tudo do §1, os status, os sinais do §7 | o relatório na Evolução, o boletim, o plano das próximas semanas |
| Por evento | depois de cada simulado, edital ou retificação, mudança de fase, duas semanas vermelhas de adesão | o evento e o que ele muda | a análise do simulado ([09](09-simulados.md) §5), o replanejamento |

Nas últimas 8 semanas, a profunda passa a ser semanal, centrada em simulados, retenção e tempo *(regra operacional)*. A semana serve ao comportamento: a semanal só compara acerto por matéria com 100 itens ou mais nela. Registrar e relatar a análise aumenta o efeito (relatar a outra pessoa, 0,47, contra monitorar em privado, 0,19; *evidência forte em saúde, transferência incerta*).

**A profunda, em passos:** (1) confira o recorte, as regras da prova e a versão do método do boletim anterior; (2) leia adesão e cobertura, depois o resultado, com n; (3) por matéria, n, intervalo, k e estimativa encolhida, comparados ao anterior pelo limite do §2; (4) retenção, calibração, tempo; (5) status e transições; (6) os sinais do §7, o mínimo eliminatório na frente; (7) até 3 ações datadas no Cronograma, o boletim (§6) e o relatório (§5); (8) a decisão em `memoria/decisoes.md`.

**No plano**, as análises entram como objetivos do agente em dias fixos, com o botão que o aluno aperta para pedir, sob medida se quiser ([`../API/conteudo/plano.md`](../API/conteudo/plano.md), "Objetivos"). Ao concluir, o agente deixa sob o objetivo um aviso curto: o que fez, os achados com os números, onde ficou registrado.

**Casos de borda.** A primeira análise ([03](03-o-aluno-e-o-diagnostico.md)) não tem retenção nem k confiável: olha adesão, tempo real e as primeiras respostas, e o primeiro boletim é a linha de base, com "Anterior" vazio. Quem quase não responde questões recebe adesão, cobertura e "evidência insuficiente", com a bateria diagnóstica ([07](07-questoes-e-erros.md)). Folga ou plano reduzido não é vermelho de adesão. Edital publicado, retificação ou troca de cargo é análise por evento. Questão anulada sai das contas; prova refeita nunca conta como medida.

## 5. O relatório na Evolução

O que o aluno lê. Três partes, nesta ordem *(evidência: feedback que diz aonde ir, onde se está e o próximo passo funciona; o dirigido à pessoa, e não à tarefa, pode piorar o desempenho)*:

1. **Aonde vamos:** a prova, a data, o alvo, a fase.
2. **Como estamos:** de 2 a 4 números que importam, cada um com o n, o período e a mudança desde a análise anterior ("de X para Y em n"); o que melhorou e o que preocupa.
3. **O que fazer agora:** de 1 a 3 ações datadas, já postas no plano, cada uma ligada a um dado.

O feedback rico em informação (o que errou, por quê, como melhorar) rende muito mais que reforço ou punição, e em mais de um terço dos casos o feedback piora o desempenho *(evidência forte; números em [14](14-fundamentos.md) §5 e §6)*; elogio e mensagem desanimadora reduzem o efeito, e painéis de números sozinhos não mostraram melhorar o desempenho *(evidência moderada)*.

Fala da tarefa e do processo, nunca da pessoa; sem elogio solto, sem comparação com outros candidatos, sem chance de aprovação, sem projeção de nota fora de simulados completos de provas reais (e então em faixa, [09](09-simulados.md) §6). Falta de base se diz "o próximo passo é estudar", não "treinar mais". Em vez de "Você está fraco em Constitucional": "9 de 14 certas nas primeiras tentativas; é pouco para concluir, 12 questões novas na quinta mostram melhor".

**No app**, o relatório é o último lote de observações ([`../API/conteudo/observacoes.md`](../API/conteudo/observacoes.md)): `situacao`, `atencao`, `avanco`, `recomendacao`, `conclusao` e a `etapa`; cada frase com número e origem, o recorte dito quando difere do da página, e a recomendação já cumprida com `acao` e `dia`.

**Exemplo** (técnico de tribunal, 5 alternativas). *Aonde vamos:* prova em 14 semanas; meta de 70% em Direito Administrativo nas questões da banca. *Como estamos:* 71% (85 de 120 itens novos em 4 semanas; antes 62% em 98); a subida de 9 pontos ainda cabe no acaso (o limite é uns 13), e o próximo boletim confirma ou não. Retenção depois de 7 dias: 61% em 41 itens (k = 0,51). Dos 35 erros, 11 são de licitações, 6 marcados "fácil". *Agora:* nota de revisão de licitações na terça; 15 itens novos do tema na sexta; os 6 erros confiantes voltam em itens novos no domingo. Num exame de corte fixo (Exame de Ordem), 52 certas de 80 num simulado dão, pelo erro de amostra, de 43 a 60 contra o corte de 40: a folga de 3 é pouca para uma prova que tende a ficar abaixo do treino *(relato)*.

## 6. O boletim

O boletim é o registro do agente, por edital, para comparar análises ao longo do tempo. O aluno não precisa lê-lo; o próximo agente precisa. O app não o lê: fica na memória.

**Onde:** `memoria/editais/<chave do edital>/boletins/AAAA-MM-DD-<tipo>.md`, com o tipo `semanal`, `mensal`, `simulado`, `edital` ou `fase`. **Toda análise pedida pelo plano gera o seu boletim**, a semanal inclusive (mais curta), além de um por análise profunda e por evento. É assim que a série fica completa e separada por data e por tipo, pronta para análises mais amplas: a evolução de um trimestre, a comparação entre fases, a revisão do método com o aluno. É registro: não se reescreve (um erro achado depois vai numa nota no boletim seguinte). O banco guarda os eventos; o boletim guarda o que ele não guarda: as estimativas do dia, os limiares, os status, as decisões e as hipóteses.

**Usar a série.** A análise profunda começa lendo os boletins desde a anterior (os semanais do período e o último mensal) antes de abrir o banco: eles dizem o que foi decidido, o que se esperava e o que precisa ser confirmado. Uma análise ampla, de meses, lê os mensais e os de simulado em ordem. Os boletins não substituem o banco: os números se recalculam dele; os boletins dão o contexto e as hipóteses de cada momento.

**O modelo**, com as seções fixas para que boletins diferentes se comparem:

```markdown
# Boletim AAAA-MM-DD (mensal)

Edital: <chave> · prova em DD/MM/AAAA (provável/confirmada) · faltam N dias · fase: <fase>
Período: DD/MM a DD/MM · boletim anterior: AAAA-MM-DD

## Regras usadas
Formato e desconto, mínimos, alvo (e de onde veio), orçamento por item com as suposições, janela,
limiares de status e versão do método (o que deixou de ser comparável).

## Números
| Medida | Agora | Anterior | n | Nota |
|---|---|---|---|---|
| Adesão (minutos) | 82% | 74% | 4 semanas | |
| Cobertura ponderada (estudada / verificada) | 46% / 31% | 31% / 18% | | |
| Acerto 1ª tentativa, Certo/Errado | 78% (k 0,56) | 74% | 412 | |
| Taxa de resposta · líquida por item | 0,96 · 0,52 | | | |
| Acerto 1ª tentativa, múltipla escolha; retenção atrasada · imediata (k) | ... | ... | ... | |
| Erros em "fácil" · respostas rápidas · tempo por item / orçamento | ... | ... | ... | |
| Último simulado (oficial · líquida do agente) | ... | ... | | |

## Por matéria
Matéria, peso, acerto com n e intervalo, k, a mudança, o status predominante dos tópicos.

## Transições de status
Os tópicos que mudaram de status desde o boletim anterior.

## Sinais
Os sinais do §7 em verde, amarelo e vermelho.

## Decisões
O que mudou no plano e por quê (e o registro em decisoes.md).

## Hipóteses a confirmar
O que o agente suspeita e o que confirmaria ou derrubaria.
```

O semanal pode omitir matéria, retenção e calibração. O de simulado traz a nota oficial e a líquida calculada, a faixa, os mínimos, o tempo e as ações ([09](09-simulados.md) §5); o de edital ou fase diz o que mudou nas regras e nas metas.

**Entre boletins**, compare só o que é comparável: confira antes se a mistura de questões mudou (formato, origem, dificuldade, tópicos); escreva "de X para Y em n"; só chame de mudança o que passa do limite do §2; tendência pede 3 boletins ou mais.

- **Platô:** três boletins mensais sem mudança real numa matéria de peso alto, com adesão verde, pedem trocar o tipo de tarefa (de questões para reensino, de teoria para questões de prova, de bateria por tópico para simulado misto), não mais carga: adesão alta com resultado parado é sinal de método, não de esforço. Platôs de meses não são fracasso (uma aprovada em vários concursos ficou meses em 82% e em 86% antes de chegar a 90%; *relato*).
- **Queda depois de uma troca** de tarefa: espere dois boletins antes de reverter; quedas podem preceder saltos *(evidência fraca)*.

## 7. Os sinais de replanejamento

*(Regra operacional.)* Verde não pede ação; amarelo, um ajuste pequeno na semana seguinte; vermelho, replanejar agora ([12](12-replanejamento-e-reta-final.md)).

| Sinal | Verde | Amarelo | Vermelho |
|---|---|---|---|
| Adesão semanal (minutos e blocos) | 85% ou mais | 70% a 84% | abaixo de 70% por duas semanas |
| Revisões vencidas | até 1 dia de trabalho de atraso | 1 a 3 dias | mais de 3 dias, ou mais de 20% dos estudados vencidos há mais de 7 dias |
| Retenção atrasada (k) | 0,60 ou mais | 0,40 a 0,59 | abaixo de 0,40 |
| Matéria de peso alto (k encolhido, n ≥ 30) | na meta | até 0,10 abaixo | mais de 0,10 abaixo, ou abaixo do mínimo do edital |
| Erros em "fácil" (≥ 20 itens) | menos de 10% | 10% a 20% | mais de 20%, ou em vários tópicos |
| Tempo nos simulados (mediana ÷ orçamento) | até 1,0 | 1,0 a 1,25 | acima de 1,25 ou itens não feitos |
| Simulado contra os mínimos oficiais | todos com margem | algum a menos de 1 desvio-padrão | algum abaixo |
| Tópicos travados | nenhum de peso alto | 1 de peso alto | 2 ou mais de peso alto |
| Cobertura contra o plano | o ritmo das 2 últimas semanas cobre o que falta | cobre até 80% | cobre menos de 80% |

Os sinais de **resultado** só mudam de cor com a amostra indicada ou pela tendência do §2, nunca por uma semana; os de **comportamento** (adesão, revisões vencidas) mudam na semana, porque medem o que o aluno fez. "Revisão vencida" é o bloco ou re-teste de revisão planejado e não feito (`v_atrasado`), em minutos ÷ os de um dia médio de estudo. Sem base no edital, a meta de uma matéria começa em k de 0,60 a 0,70. **Um vermelho de mínimo eliminatório passa à frente de tudo.** Os sinais de mínimo e de peso ficam inativos no pré-edital e no objetivo sem edital. A faixa de adesão se ancora num dado correlacional (86% de aprovação entre quem fez 80% ou mais do trabalho semanal do curso, contra 62%, num exame de ordem americano; *evidência fraca*).

## Adaptar

- **Concurso por classificação com mínimos** (qualquer esfera): os mínimos são o piso vermelho; o corte histórico do cargo e banca é contexto (vagas, concorrência, dificuldade), não meta. Com desconto, a líquida; com mínimos por bloco, uma linha para cada.
- **Exame de habilitação** (corte fixo: Exame de Ordem, conselhos): a meta é a margem sobre o corte, e a previsão em faixa é mais útil, com o aviso do §5.
- **Discursiva, redação, peça:** acompanhe os critérios da grade que mais falham ([10](10-discursivas-e-outras-etapas.md)); a nota do agente não é oficial e não entra na previsão objetiva. **Oral, TAF, títulos:** linha própria no boletim.
- **Pré-edital:** sem previsão de nota; cobertura, retenção e o formato provável. **Objetivo sem edital:** status, retenção e calibração por tópico, sem nota nem corte. **Banca nova:** sem previsão nem corte histórico.
- **Prova curta, nível médio, município pequeno** (30 a 40 itens): o simulado tem ±14 a ±17 pontos de ruído; trabalhe por matéria e assunto e prefira tendência a número isolado.

## No MentorIA

- **O que o app dá:** `v_tentativa` (`primeira`, `conta`, `contexto`, `segundos`, `dificuldade_percebida`, `origem`, `dia`), `v_acerto_semana`, `v_ponto_critico`, `v_simulado_resposta`, `v_dia`, `v_andamento_semana`, `v_andamento_materia`, `v_ritmo`, `v_topico`, `v_atrasado`.
- **A nota do simulado é a soma das certas, sem desconto** (regra da versão 1): o agente calcula a líquida a partir de `v_simulado_resposta` (em branco = resposta nula) e escreve as duas no boletim, dizendo qual é a oficial. A Evolução não projeta nota; a faixa vai ao boletim e à conversa.
- **O status dos tópicos não é campo do banco:** fica no boletim e na memória. "Estudado" no Edital é do agente (`topico marcar`) e é só cobertura.
- **Retenção e imediato:** junte `v_tentativa` (`primeira`) ao `ultimo_contato` de `v_topico` e separe as tentativas até 48 horas depois do estudo das de 7 dias ou mais. O contato do banco é o bloco concluído ou a tarefa ligada ao tópico; bateria avulsa, sem bloco que cite o tópico, não o atualiza ([08](08-revisoes.md), "No MentorIA"). Confira as colunas com `esquema --visoes`.
- **Confiança** é a dificuldade sentida: fácil, sei; média, dúvida; difícil, não sei ([07](07-questoes-e-erros.md) §5); **chute** se confirma também pelo tempo.

## Erros comuns

- "Você está com 85% em Constitucional" com 7 questões; concluir de uma semana, de três pontos seguidos ou de 8 pontos de diferença com 60 itens.
- Comparar Certo/Errado com múltipla escolha sem corrigir o acaso; usar a regra dos 80% ou 85% sem formato, banca nem origem das questões.
- Tratar a bateria logo depois da teoria como retenção, ou a repetição da mesma questão como acerto novo; creditar ao plano a volta de uma matéria que despencou numa semana.
- Previsão de nota com um simulado só ou com baterias por tópico; prever aprovação.
- Relatório que descreve sem dizer o que fazer, que fala da pessoa ou que elogia sem dado.
- Aumentar a carga quando a adesão já é alta e o resultado parou; reverter uma troca de tarefa depois de uma só queda; reescrever um boletim antigo; comparar boletins com regras diferentes.
- Analisar toda semana a fundo e não mudar nada.

## Base

Feedback (Kluger & DeNisi 1996; Hattie & Timperley 2007; Wisniewski, Zierer & Hattie 2020), monitorar o progresso (Harkin et al. 2016), ensino para o domínio e os seus limites (Kulik et al. 1990; Slavin 1987), intervalos de proporção (Wilson), regras de decisão em séries (Van Norman & Christ 2016), desempenho contra aprendizagem (Soderstrom & Bjork 2015), domínio e modelos do aprendiz (Pelánek e Řihák 2017), painéis de learning analytics: [14](14-fundamentos.md) §6. Fontes em [15](15-fontes.md#desempenho-e-boletins).
