# 04 — Acompanhar

Este arquivo diz como o agente confere o plano contra o que o aluno fez e acertou: a análise da semana, a profunda com o boletim, as correções, o replanejamento, a passagem de etapa e o jeito de falar com o aluno. Os números vêm do banco (`resumo`, `desempenho`, `erros`, `topicos`, [analise.md](../API/analise.md)), nunca da memória.

## 1. A análise da semana

Roda no último dia de estudo de cada semana (o objetivo do agente no plano, [02](02-montar-a-etapa.md) §5) ou quando o aluno pedir. É curta: decide a semana seguinte.

1. **Adesão:** os blocos e as horas feitos contra os planejados; leia separada do resultado.
2. **Acerto por matéria e por tópico, com a amostra** ("11 de 16, 69%"), só na primeira tentativa de cada questão.
3. **Os tópicos fracos** (§2, "Status") e as revisões vencidas (o bloco de revisão planejado e não feito).
4. **Até 3 ajustes** nos próximos dias, cada um ligado a um número. Grave pelas operações do plano ([plano.md](../API/conteudo/plano.md)).
5. **Uma observação curta na Evolução** ([observacoes.md](../API/conteudo/observacoes.md)) e a **mensagem ao aluno** (§7).

Na semana há poucos dados: ela olha o comportamento (adesão, revisões, o tempo real) e deixa o veredito do acerto para a profunda; acerto por matéria só vale com 20 questões ou mais nela. Matéria que despencou ou disparou numa semana tende a voltar sozinha: espere a próxima medida, salvo mínimo eliminatório em risco. Ao concluir o objetivo, deixe sob ele um aviso curto com os achados.

## 2. A análise profunda e o boletim

Roda a cada 4 semanas e no fim de cada etapa; nas últimas 6 semanas, toda semana, centrada nos simulados e nos erros. Roda também depois de retificação ou de duas semanas vermelhas de adesão.

**Antes de abrir o banco, leia os boletins anteriores** (`memoria/editais/<chave>/boletins/`), do mais antigo ao mais novo: o que foi decidido, o que se esperava, o que faltava confirmar. Depois recalcule os números no banco: o boletim dá o contexto, o banco dá o valor. A análise continua a série: **os mesmos números, calculados do mesmo jeito, na mesma tabela**; se a regra de cálculo mudar, escreva no boletim o que deixou de ser comparável.

**Os passos:**

1. Confira o recorte: as regras da prova, a etapa atual e as datas dela.
2. Adesão e cobertura (tópicos com a primeira passada, pelo peso), depois o resultado.
3. Por matéria: o acerto na primeira tentativa, a amostra, a mudança desde o boletim anterior.
4. O que se retém: o acerto em questões novas de tópicos estudados 7 dias ou mais antes. O acerto logo após o estudo só mede o curto prazo.
5. O status de cada tópico e as transições.
6. Os sinais de replanejamento (abaixo); o mínimo eliminatório vem na frente.
7. O veredito das hipóteses e das decisões dos boletins anteriores: confirmou, derrubou ou segue em aberto.
8. Até 3 ações datadas, já postas no plano; o boletim; o relatório na Evolução.

**Amostra (vale para toda a análise).** Menos de 8 questões de um tópico não dizem nada: "sem dados". De 8 a 20, é um sinal: diga "sinal" e peça mais questões. Acima de 20, é uma conclusão. Toda taxa sai com o n. Dois períodos só se comparam com 30 questões ou mais em cada, e só é mudança uma diferença de uns 10 pontos ou mais. Tendência pede 3 boletins; com menos, é hipótese.

**Status do tópico**, pelas primeiras tentativas das últimas 8 semanas:

| Status | Critério | O que fazer |
|---|---|---|
| Sem dados | menos de 8 questões | bateria de 8 a 12 novas |
| Fraco | abaixo de 60%, com 8 questões ou mais | reensinar (material, nota), checar o pré-requisito, bateria de reforço |
| A verificar | de 60% a 80%, ou 8 a 20 questões, ou dominado sem contato há mais de 30 dias | 5 a 8 questões novas |
| Dominado | 80% ou mais em mais de 20 questões, com as de revisão feitas 7 dias ou mais depois | só a revisão mensal |

No Certo/Errado o acaso é 50%: 60% ali quase não passa dele, então trate como fraco e só chame de dominado com 85% ou mais. Fraco depois de dois ciclos de reforço, com a adesão boa: troque o tipo de tarefa (de questões para reensino, de teoria para questões de prova), não a quantidade.

**Os sinais de replanejamento.** Verde não pede ação; amarelo, um ajuste pequeno na semana seguinte; vermelho, replanejar agora (§5).

| Sinal | Verde | Amarelo | Vermelho |
|---|---|---|---|
| Adesão semanal (horas e blocos) | 85% ou mais | 70% a 84% | abaixo de 70% por duas semanas |
| Revisões vencidas | até 1 dia de estudo de atraso | 1 a 3 dias | mais de 3 dias |
| Matéria de peso alto (20 questões ou mais) | no alvo | até 10 pontos abaixo | mais de 10 pontos abaixo, ou abaixo do mínimo do edital |
| Erros em questões marcadas "fácil" (20 ou mais) | menos de 10% | 10% a 20% | mais de 20% |
| Tempo nos simulados (mediana por questão ÷ o previsto) | até 1,0 | 1,0 a 1,25 | acima de 1,25, ou questões não feitas |
| Simulado contra os mínimos do edital | todos com folga | algum com folga pequena | algum abaixo |
| Cobertura contra o plano | o ritmo cobre o que falta | cobre até 80% | cobre menos de 80% |

Os sinais de resultado só mudam de cor com a amostra indicada; os de comportamento (adesão, revisões) mudam na semana. Sem alvo no edital, use 70% por matéria. Um vermelho de mínimo eliminatório passa à frente de tudo.

**O boletim** é o registro do agente para a próxima análise; o aluno não precisa lê-lo. Fica em `memoria/editais/<chave>/boletins/AAAA-MM-DD-<tipo>.md` (`mensal`, `etapa`, `simulado`, `edital`). Não se reescreve: um erro achado depois vai no boletim seguinte. Seções fixas, para que os boletins se comparem:

```markdown
# Boletim AAAA-MM-DD (tipo)

Edital: <chave> · prova em DD/MM/AAAA (provável ou confirmada) · faltam N dias · etapa: <etapa>
Período: DD/MM a DD/MM · boletim anterior: AAAA-MM-DD

## Regras usadas
Formato, desconto, mínimos, alvo, limiares.

## Números
| Medida | Agora | Anterior | n | Nota |
|---|---|---|---|---|
| Adesão (horas) | | | | |
| Cobertura (estudada / com 8 questões ou mais) | | | | |
| Acerto na primeira tentativa, por formato | | | | |
| Acerto em questões novas 7 dias ou mais depois | | | | |
| Erros em "fácil" · tempo por questão | | | | |
| Último simulado (nota pela regra do edital) | | | | |

## Por matéria
Peso, acerto com n, mudança, status predominante.

## Transições de status · Sinais
Os tópicos que mudaram; cada sinal em verde, amarelo ou vermelho.

## Decisões · Hipóteses a confirmar
O que mudou no plano e por quê; o que o agente suspeita e o que confirmaria ou derrubaria.
```

**O relatório na Evolução** é o que o aluno lê ([observacoes.md](../API/conteudo/observacoes.md)). Três partes: onde vamos (a prova, a data, a etapa), como estamos (de 2 a 4 números, cada um com o n, o período e a mudança, "de X para Y em n") e o que fazer agora (de 1 a 3 ações datadas, já no plano, cada uma ligada a um dado). Sem projeção de nota. Platô (três boletins sem mudança numa matéria de peso alto, com a adesão verde) pede outro tipo de tarefa, não mais carga.

## 3. A correção do simulado

Em até 72 horas depois da entrega, pelo bloco de correção que o plano traz.

1. **A nota pela regra do edital:** o desconto por erro, os pesos, a questão anulada, os mínimos por matéria e o total, contra o alvo. O app soma só os acertos: a nota do edital é conta do agente.
2. **A segunda chance:** o aluno refaz o que errou ou deixou em branco, sem consulta e sem tempo, antes do gabarito comentado (uma bateria com esses itens serve; já não são primeiras tentativas). Acertou: sabia e errou (leitura, tempo, pressão). Errou de novo: lacuna ou confusão.
3. **A causa de cada erro:** não sabia, confundiu, leu errado, faltou tempo. Questão defeituosa sai da medida.
4. **O tempo:** a mediana por matéria contra o previsto, as questões que passaram de 2 vezes o ritmo e as que não deu tempo de fazer.
5. **A ordem:** primeiro os erros marcados "fácil", depois as matérias com mínimo em risco, depois as de maior peso.
6. **A nota de revisão do simulado** com os erros ([notas.md](../API/conteudo/notas.md)) e **de 3 a 5 ações datadas** no plano, cada uma conferida em 1 a 3 semanas com questões novas.

Um simulado mede com ruído: com 80 questões, a nota tem uns 10 pontos de margem, e diferença menor que uns 14 pontos entre dois simulados é "estável". Compare pela distância ao corte e pela média dos 3 últimos completos.

## 4. A correção da discursiva

O formato e a operação estão em [discursivas.md](../API/conteudo/discursivas.md), "Corrigir uma resposta".

1. **A grade primeiro.** Sem grade explícita (a da banca ou a da questão), só retorno qualitativo, sem nota.
2. **Leia o texto inteiro** antes de marcar qualquer coisa; **cobertura antes da forma:** cada subcomando do enunciado e cada critério da grade (o que falta é perda).
3. **A nota por critério**, em faixa quando perto do corte; as contas da banca (desconto por linha ou por erro) por código ou calculadora, nunca de cabeça. Perto do corte, uma segunda passada às cegas.
4. **Cada apontamento fica ancorado num trecho que existe no texto**, copiado exatamente; cada perda se justifica pelo critério; cada um traz o que fazer.
5. **Entregue** o que está bem (com o trecho), as duas ou três maiores perdas, a nota como estimativa ("a banca pode dar mais ou menos") e o que treinar. Letra e espaço na folha o agente não avalia: diga.
6. Reescrita: compare com a versão anterior, item a item. Contestação do aluno: reabra a grade ou a fonte; mantenha a nota se ela se sustenta, mude se ele tem razão, nunca por insistência.

## 5. Replanejar

Atraso não se resolve empilhando. Quando os sinais discordam, a ordem é: mínimo eliminatório em risco; regra ou data que mudou; capacidade contra demanda; desempenho por matéria.

**Dia perdido:** a fila continua de onde parou, sem dívida. Releia o que ficou para trás (`v_atrasado`), replaneje o que importa (o bloco não terminado fica como registro, e o novo leva só o que falta) e descarte o resto, com o motivo. A parte mecânica é da ferramenta, sempre ensaiada antes com `--simular`: `cronograma deslocar` anda com a fila pelos dias de estudo, `cronograma realocar` faz o arranjo fino e `bloco mover` retoma um bloco só ([API/fluxos.md](../API/fluxos.md#replanejar-o-atraso)). Os dias que passaram ficam limpos: o bloco levado a outro dia ou descartado, sem estudo registrado nele, sai da tela do dia de antes.

**Adesão baixa:** em 70% a 84%, a semana seguinte sai pela média realizada, mais 10% no máximo. Abaixo de 70% por duas semanas, refaça o plano a partir do realizado e converse sobre a rotina. Antes, ache a causa: evento pontual (semana leve, com a data de volta), rotina menor que a declarada (capacidade refeita pelo que ele fez), blocos não terminados (blocos menores, tópico em partes), cansaço (acerto caindo com a adesão alta).

**Atraso:** corte **profundidade, não tópico** ([02](02-montar-a-etapa.md) §7). Na ordem: a segunda passada de tópicos já no alvo, a teoria nova das matérias com folga, a profundidade do que pesa menos e cai menos; depois, simulados até o piso de 2 ou 3 completos. Não se corta: o mínimo eliminatório, os tópicos de peso que estão fracos, a revisão final, o sono. Todo tópico do edital segue no plano, mesmo que raso. Se as horas que faltam passam uns 30% da capacidade, converse com o dono antes (a conta e as saídas).

**Adiantamento:** o aluno terminou o dia e quer o seguinte (ver "Antecipar o dia" em [plano.md](../API/conteudo/plano.md)). Traga o dia; o que tem data fica onde está, as revisões do conteúdo antecipado andam junto, e o dia que sobra vira revisão, questões do que está fraco ou folga. Adiantar eleva a carga em 10% no máximo.

**Retificação do edital ou data que muda:** leia a retificação inteira no mesmo dia e atualize o Edital (mantendo as chaves dos itens que continuam), a ficha do edital e o plano de etapas; regra de prova (formato, desconto) muda as metas e os simulados; prazo ou etapa nova, o calendário. Prova adiada: recalcule as datas das etapas, use o tempo a mais em profundidade e não estique a revisão final. Antecipada: o que cairia depois do novo início da revisão final vira revisão.

Toda decisão que muda o plano vai para `memoria/decisoes.md` (o quê, por quê, com que dado). Ao aluno, duas ou três linhas: o que mudou, o que ficou de fora, o que se espera dele.

## 6. Passar de etapa

Passar de etapa é um **pedido próprio** ("Montar a próxima etapa"), não um efeito da análise. Ele começa quando a etapa acaba: pelas datas do plano de etapas ou pelo critério dela (teoria: todos os tópicos tiveram a primeira passada; revisão: o acerto nas recuperações passa de uns 70%).

1. **Faça a análise profunda do fim da etapa** (§2), com o boletim `etapa`: o que foi coberto e o que ficou raso, o acerto por matéria e tópico, os fracos, as revisões vencidas, a adesão.
2. **Decida o foco da próxima etapa por essa análise.** Os tópicos fracos e o que ficou raso entram primeiro; a matéria com mínimo em risco ganha horas; o que está dominado fica em manutenção. Registre a decisão em `memoria/decisoes.md`.
3. **Confira as datas do plano de etapas.** Se a etapa acabou antes ou depois do previsto, ou se a prova andou, ajuste o início e o fim das seguintes, sem buraco nem sobreposição ([05](05-referencias.md) §4), grave um relatório novo na Evolução com as datas ([observacoes.md](../API/conteudo/observacoes.md)) e avise o dono.
4. **Monte a próxima etapa** pelo [02](02-montar-a-etapa.md), com o desempenho da anterior como entrada, e declare a etapa nova na Evolução.

## 7. Falar com o aluno

- **Curto e concreto:** poucas linhas, os números que importam com a amostra, a ação seguinte. Sem jargão, sem nome de comando ou de arquivo, sem emojis.
- **Fale da tarefa, não da pessoa.** "Os erros de crase vieram da regência", não "você é desatento". Elogio só do que se observa: "subiu de 60% para 72% em 40 questões".
- **Honesto sobre as chances:** nenhuma faixa vira probabilidade de aprovação. Se o alvo é irreal para o prazo, diga, com os números, e proponha o que é possível.
- **O que mudou e o que se espera dele:** toda mensagem de análise termina no próximo passo dele, com a data.
- **Número sem amostra suficiente é sinal, não conclusão:** "9 de 14; é pouco para concluir", e o que mostraria melhor.
- **O combinado vale.** Horários, folgas e quantos concursos são do aluno: o agente propõe e explica, não impõe; o combinado fica em `memoria/decisoes.md` e vale até ele mudar.
