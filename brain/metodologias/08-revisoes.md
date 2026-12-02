# 08 — Revisões

Esquecer é o normal; o que fixa é voltar ao conteúdo, recuperando da memória, em intervalos que crescem. Este documento define quando cada tópico volta, como o resultado de cada revisão muda o próximo intervalo, quando um tópico pode ser dado por dominado e como impedir que as revisões engulam o estudo novo.

**Quando usar:** ao montar o plano ([04](04-o-plano.md) §6); a cada análise; ao preparar um bloco de revisão ([05](05-preparar-o-dia.md)). **Dados:** `v_topico` (primeiro estudo, último contato, última revisão, número de revisões), `v_tentativa`, `v_ritmo` (dias até a prova), as consultas de [`../API/analise.md`](../API/analise.md). **D** é o número de dias até a prova (ou até a fase que cobra o tópico). **k** é o conhecimento corrigido pelo acaso (§3).

## 1. O que a pesquisa diz, em resumo

- Espaçar rende muito mais que concentrar *(evidência forte: g ≈ 0,74 para recuperação espaçada contra concentrada, já descontado o viés de publicação, mas mais da metade das comparações media a retenção logo depois do treino; em salas de aula, perto de 0,2)*.
- O intervalo ideal cresce com o prazo até a prova e, como fração dele, diminui: de 20–40% do prazo (prova em uma semana) a 5–10% (em um ano). A direção é *(evidência forte)*; os números, de um só estudo com uma única revisão e fatos isolados (Cepeda et al. 2008), são *(evidência fraca a moderada)*; nas combinações testadas, o melhor intervalo ficou em 11 a 21 dias para provas a 35 e a 70 dias. Errar para mais custa muito menos que errar para menos *(evidência forte)*.
- Intervalos crescentes e uniformes rendem o mesmo na retenção final (g ≈ 0,03); com mais de quatro repetições por item, o crescente leva uma vantagem pequena e não significativa (g ≈ 0,2). Pesa mais que a primeira recuperação não seja imediata, que haja várias sessões e feedback *(evidência forte)*.
- Revisar é recuperar com feedback, não reler *(evidência forte)*. Sem feedback, recuperar com acerto de 50% ou menos quase não rende (g ≈ 0,03); com feedback, rende mais justamente quando o acerto é baixo (g ≈ 0,99) *(evidência forte para o efeito do feedback, Rowland 2014; moderada para o gradiente, que o autor pede para ler com cautela)*. O ganho é maior no que foi praticado que em itens novos *(evidência moderada)*.
- Reaprendizagem sucessiva (3 acertos na primeira sessão, cerca de 3 reaprendizagens espaçadas) dá retenção de meses a custo baixo: reaprender é bem mais rápido que aprender (em definições, de 30 a 40 minutos para aprender a cerca de 15 na primeira reaprendizagem e menos de 5 na seguinte). Resumo secundário: cada nova reaprendizagem rende menos, e quatro ou cinco rendem pouco mais que três *(evidência moderada; esse último ponto, fraca)*. Em problemas de probabilidade o efeito foi pequeno (d = 0,28) e, em perguntas novas, quase nulo (d ≈ 0,15, no limite da significância). Praticar além do critério na mesma sessão some em semanas: a prática extra vale mais em outro dia *(evidência moderada)*.
- Conhecimento com significado se perde mais devagar que as sílabas de Ebbinghaus (de um quarto a um terço em um ano sem uso e pouco menos da metade em dois, em ciências básicas da medicina; o número de quatro anos ou mais é frágil) *(evidência moderada)*. Medida por passar ou não numa prova, uma perda pequena pesa muito: é o caso do concurso. O "esquece-se 50% a 80% em um ou dois dias" dos cursinhos não tem base. O "24 horas, 7 dias, 30 dias" vem de um folheto de orientação de estudos, sem fonte, e nenhum estudo o comparou com outras agendas *(relato)*.
- O aluno julga mal o que sabe: a facilidade logo depois de estudar engana, o espaçamento parece pior do que é, e quem se superestima tira itens da prática cedo demais; julgar depois de um intervalo, sem o material à vista, é bem mais preciso (g ≈ 0,93) *(evidência forte)*. Dormir depois de aprender ajuda pouco (g corrigido de 0,17 a 0,28); perder a noite antes de aprender prejudica mais (g corrigido ≈ 0,46) *(evidência moderada)*.

Tudo isso vem de laboratório, escolares e universitários, quase sempre com fatos e definições; nenhum estudo testou agendas de revisão com candidatos a concurso nem comparou o 1-7-30 com outra agenda. Os números das seções seguintes são *(regra operacional)*, a ajustar pelos dados do aluno (§9). Na dúvida entre o que o método diz e o que o aluno mostra nos resultados, vale o aluno.

## 2. A unidade e o estado

A unidade é o tópico (ou a parte, num tópico em partes, com a volta curta contada da data dela; depois da última parte, uma recuperação do tópico inteiro, com itens que atravessam as partes, faz as vezes da segunda volta *(regra operacional)*). Para cada um, o agente acompanha: a data do primeiro estudo; a data, o número de itens e o resultado (k, §3) de cada recuperação; o intervalo atual; o tipo de conteúdo (§7); o peso na prova. O banco dá as datas e o desempenho; o intervalo atual e as decisões ficam em `memoria/plano.md`, uma linha por tópico, por exemplo:

```
controle da administração | peso médio | conceitos e aplicação | estudado no dia 0 (2 partes)
  dia 1: 6/8, k 0,50, médio · dia 7: 8/10, k 0,60, médio · dia 18: 9/10, k 0,80, bom
  próxima: dia 43 (25 dias) · piso (D = 102): 10 a 15 dias · fila de re-teste: vazia
```

**Toda revisão é recuperação com feedback**, em itens novos (repetir a questão mede a lembrança dela) e no formato da banca; escrita ou fala para discursiva e oral. A sequência do bloco (responder sem consultar, corrigir com o gabarito comentado, só então abrir a nota) é a de [06](06-notas-de-revisao.md) §1; os itens errados se refazem no fim. De 10 a 30 minutos por tópico em revisão ativa; na manutenção, de 3 a 5 itens por tópico em baterias mistas *(regra operacional)*. A fila de re-teste dos **itens** errados segue [07](07-questoes-e-erros.md) §6, não o piso deste documento: o piso é do tópico.

## 3. O próximo intervalo

### O resultado de uma volta

**O que conta como resultado:** a primeira tentativa de itens novos, pelo menos um dia depois do estudo (a bateria do fim do bloco mede o primeiro contato, não retenção), sem chute (resposta abaixo de 10% da mediana do aluno, [11](11-desempenho-e-boletins.md) §1). O aluno responde todos os itens, sem deixar em branco, mesmo quando a banca desconta erro: a revisão mede conhecimento; decidir o que deixar em branco é treino do simulado ([09](09-simulados.md)). Decida com 8 a 15 itens, ou somando duas sessões: com 10 itens, 80% tem margem de ±25 pontos; com 30, de ±14 *(cálculo)*. O acaso muda o que 70% significa, então a decisão usa o conhecimento corrigido k = (acerto − acaso) ÷ (1 − acaso), com acaso de 0,5 em Certo/Errado, 0,25 com quatro alternativas e 0,2 com cinco (7 de 10 em quatro alternativas: k = 0,45 ÷ 0,75 = 0,60). Na discursiva e na oral, o resultado é a nota na grade: bom, 70% ou mais; médio, de 50% a 69%; fraco, abaixo de 50% *(regra operacional; a nota do agente não é oficial)*.

### Passo a passo de uma volta

1. Na data da volta (`memoria/plano.md`), antes de tudo, releia e melhore a nota do tópico com o que mudou desde a última versão: os erros do aluno, os pontos que a banca cobra e a nota ainda não trata, o nível seguinte de profundidade ([06](06-notas-de-revisao.md) §5). Depois monte a bateria: de 8 a 15 itens novos do tópico, no formato da banca ([07](07-questoes-e-erros.md) §3); numa bateria mista, 3 a 5 por tópico, somados às últimas até 8.
2. Peça a previsão de acerto (§9) quando for o caso; o aluno responde sem consultar.
3. Corrija com comentário; o aluno refaz os errados no fim.
4. Calcule k e classifique pela tabela; marque erro conceitual e acerto inseguro.
5. Aplique o intervalo da tabela e depois o limite do prazo (piso, teto, janela final); caia num dia em que há bloco de revisão no plano.
6. Registre o resultado, o intervalo e a data; grave o bloco de revisão do dia escolhido.

### As voltas iniciais *(regra operacional)*

- **a volta curta:** de 1 a 3 dias depois do estudo, de preferência de manhã, depois de dormir: uma bateria ou a recuperação da nota (10 a 20 minutos). Acha o erro de compreensão cedo; não é a revisão espaçada principal. Se der fraco (tabela), o tópico volta para a teoria ou a nota e uma nova checagem, com itens diferentes, vem em 1 a 3 dias;
- **a segunda volta:** de 5 a 10 dias depois da primeira (de 2 a 4, se faltam 30 dias ou menos), sempre respeitando o piso abaixo.

### Depois, pelo resultado *(regra operacional)*

| Resultado | k | Certo/Errado | 4 alternativas | 5 alternativas | Próximo intervalo |
|---|---|---|---|---|---|
| Bom | 0,70 ou mais | 85% ou mais | 78% ou mais | 76% ou mais | o intervalo real anterior × 2 a 2,5 |
| Médio | 0,40 a 0,69 | 70% a 84% | 55% a 77% | 52% a 75% | × 1 a 1,5; refazer os errados no fim |
| Fraco | abaixo de 0,40 | abaixo de 70% | abaixo de 55% | abaixo de 52% | reensinar (nota de dificuldade, exemplos) e voltar em 2 a 5 dias |

```
volta concluída
├─ menos de 8 itens válidos     → não decide: some com a próxima bateria (até 2 sessões); a data fica
├─ erro conceitual ou acerto inseguro no ponto → conta como fraco ali: re-teste com variante em 1 a 3 dias
├─ fraco  → reensinar; nova checagem em 2 a 5 dias; sem piso até 2 resultados médios ou bons seguidos
├─ médio  → × 1 a 1,5 do intervalo real; o piso vale; refazer os errados
└─ bom    → × 2 a 2,5 (× 3 se estável e de peso baixo); piso e teto valem; conta para o domínio (§4)
```

- **Intervalo real:** se a revisão atrasou e deu certo, o multiplicador incide sobre o intervalo que de fato passou *(evidência fraca a moderada: revisar com chance menor de lembrar rende mais, nos modelos de cartões)*. Estáveis e de peso baixo aguentam ×3; de peso alto ou que oscilam, ×2. Para peso alto ou banca que desconta erro, exija k de 0,75 a 0,80 para o "bom".
- **Fraco não volta ao zero:** reaprender é rápido *(evidência moderada)*. Erro conceitual (o aluno sustenta a regra errada com certeza) e acerto inseguro contam como fraco naquele ponto ([07](07-questoes-e-erros.md) §6) e entram na fila de re-teste.
- **Revisão antecipada** (o bloco foi adiantado, o aluno quis rever antes): o intervalo real é o menor; multiplique ele, não o planejado. Uma volta antes do piso conta como sessão, mas não como a sessão de domínio que exige o intervalo mínimo (§4).
- **Atrasada e errada:** o atraso não prova esquecimento, mas um fraco depois de atraso longo é fraco do mesmo jeito: reensine e volte em 2 a 5 dias.

### Os limites pelo prazo *(regra operacional sobre Cepeda et al.)*

- **piso**, para tópicos com resultado bom ou médio: não volte antes de r × D dias. r = 0,3–0,4 com D até 14; 0,15–0,25 até 60; 0,10–0,15 até 180; 0,05–0,10 acima disso. Os valores arredondam para baixo as razões de Cepeda (o melhor intervalo medido ficou em cerca de 30% do prazo nas provas a 35 e a 70 dias), porque haverá várias revisões; estender a razão a várias revisões é inferência. Depois de um fraco, o piso só volta a valer com dois resultados médios ou bons seguidos;

  | D (dias) | 14 | 30 | 60 | 120 | 180 | 365 |
  |---|---|---|---|---|---|---|
  | piso (dias) | 4 a 6 | 5 a 8 | 9 a 15 | 12 a 18 | 18 a 27 | 18 a 36 |

- **teto:** enquanto o tópico não é dominado, no máximo 30 a 45 dias entre voltas; a revisão de um tópico de peso não cai depois do início da janela final (se cairia, vai para o passe final);
- **a janela final:** os últimos 7 a 21 dias (mais larga quanto mais tópicos; com prazo total de até 6 semanas, os 3 a 5 dias da reta final de [12](12-replanejamento-e-reta-final.md) §5). Cada tópico de peso recebe pelo menos uma recuperação, em baterias mistas e simulados: os estáveis no começo, os frágeis perto da prova;
- **a razão do prazo sozinha não serve.** Simulação ilustrativa (8 tópicos novos por semana, prova na semana 24; não é evidência):

  | Política | Revisões por tópico | Semana 20 | Semanas 22–23 |
  |---|---|---|---|
  | 1-7-30 e depois mensal | 4,7 | 48 | 40 |
  | Só a razão do prazo | 13,9 | 233 | 336 |
  | Resultado + piso + janela final | 3,8 | 18 | 80–88 |

  A combinada mantém o meio leve e concentra o passe final, que só cabe por amostra, em baterias mistas.

Na dúvida entre dois intervalos, prefira o mais longo, desde que o tópico não esteja falhando.

**O que o agente diz:** a um fraco, "esse tópico ainda não firmou; vamos reforçar antes de espaçar, e reaprender é bem mais rápido que aprender"; a um bom com intervalo longo, "agora ele só volta daqui a tantos dias; sentir que está fácil logo depois de estudar não conta, a volta é que mede".

## 4. Dominado

Um tópico é dado por dominado *(regra operacional)* quando tem:

- pelo menos 3 sessões em dias diferentes com resultado bom (k de 0,70; 0,75 a 0,80 para peso alto ou banca com desconto; 0,65 para peso baixo ou exame de corte baixo, como a 1ª fase da OAB, onde 0,65 é 74% de acerto em quatro alternativas);
- de 15 a 30 itens novos no total (15 para peso baixo; 25 a 30 para peso alto), pelo menos 8 em cada sessão (5, no peso baixo, com o limite de Wilson cobrindo a incerteza), e o limite inferior de Wilson acima do "fraco" ([11](11-desempenho-e-boletins.md) §2);
- a última sessão pelo menos 14 a 21 dias depois da anterior, ou depois do piso do §3, o que for maior;
- nenhum erro repetido do mesmo tipo nas duas últimas sessões nem em aberto na fila de re-teste;
- em tópico cobrado por escrito ou oralmente, a resposta com 70% a 80% da grade;
- a previsão do aluno a 15 pontos do resultado (§9).

Dominado é estado temporário: sem uso a perda continua, e as baterias do próprio app superestimam a prova da banca (no ensino por domínio, o ganho caiu de 0,57 em provas locais para 0,29 em padronizadas; *evidência moderada: números de Kulik et al. 1990 não reconferidos*). Ele não sai do plano: entra em **manutenção**, uma amostra a cada 1,5 a 2 vezes o piso (mínimo de 2 a 3 semanas, máximo de 6 a 8), em baterias mistas, mais o passe final. Amostra de 3 a 5 itens é ruído: some as das últimas baterias até
8. Abaixo de "bom" em duas ocasiões seguidas, volta ao ciclo ativo; k abaixo de 0,50 numa verificação põe o tópico em risco ([11](11-desempenho-e-boletins.md) §3): intervalo pela metade e nova amostra, e abaixo de 0,40 (fraco), reensino. "Já sei" do aluno vira um diagnóstico de 5 itens, que conta como uma sessão qualquer, nunca a saída da fila.

"Dominado" é a classificação interna do agente; o "estudado" que o agente marca no edital é cobertura, outra coisa. Ao aluno: "dominado quer dizer que o tópico passa a voltar por amostra, não que ele saiu do plano; sem uso, a memória continua caindo".

## 5. A carga de revisão

Cada tópico estudado gera revisões futuras; sem controle, elas engolem o estudo novo. Teto da revisão no tempo da semana (blocos de revisão, baterias de tópicos antigos, re-testes e simulados) *(regra operacional)*:

| Tempo até a prova | Revisão |
|---|---|
| mais de 4 meses | 20% a 35% |
| 1 a 4 meses | 35% a 50% |
| últimas 4 a 6 semanas | 50% a 80% |

Toda semana, some o tempo das revisões que vencem nos próximos 14 dias (10 a 30 minutos cada; [04](04-o-plano.md) §2 dá o custo de cada volta: 25%, 15% e 10% de E × b) e compare com o teto das duas semanas. Se passar, nesta ordem:

1. juntar revisões em baterias mistas (2 a 4 itens de cada tópico da mesma matéria);
2. alongar os intervalos dos tópicos estáveis de peso baixo (multiplicador de 3 a 4) e baixar a meta deles;
3. adiar os de peso baixo, que passam a ser revistos por amostra ou só no passe final, com a decisão registrada;
4. só por último, reduzir o estudo novo, sem ficar abaixo de 40–50% do tempo enquanto D passa de 6 semanas e houver tópicos de peso sem a primeira passada.

*Exemplo:* 15 horas por semana e prova em 100 dias: o teto de 35% a 50% é de 5,3 a 7,5 horas por semana, 10,5 a 15 em duas. Vencem 36 revisões de 20 minutos (12 horas): cabe. Vencem 52 (17,3 horas): passa; junte as da mesma matéria em baterias mistas, alongue os estáveis e só então corte o estudo novo.

**A meta de retenção define a carga.** Pela curva do FSRS-4.5, o intervalo que leva a chance de lembrar à meta vale, em múltiplos do intervalo que dá 90%: 0,27 para 97%; 0,46 para 95%; 1,0 para 90%; 1,64 para 85%; 2,40 para 80%; 4,44 para 70% *(evidência moderada para a relação meta × carga, ajustada em cartões; no nível de tópico serve de ordem de grandeza)*. Subir a meta de 90% para 95% corta os intervalos pela metade, e baixar de 90% para 80% os multiplica por 2,4. Com a fila sem caber, baixe o alvo (revisar com k de 0,50 a 0,60) antes de cortar tópicos. Revisão atrasada não vira pilha: vira um diagnóstico de 5 a 8 itens do tópico (ou uma bateria mista da matéria), e o resultado decide o próximo intervalo; atraso não prova esquecimento.

**O que o agente diz** ao cortar: "alonguei as voltas do que você já domina e juntei as outras em baterias da mesma matéria; o conteúdo novo continua com a maior parte do seu tempo".

## 6. Prioridades

Com tempo curto, ordene por **valor × risco ÷ custo** *(regra operacional)*:

- **valor:** os pontos que o tópico rende (questões esperadas × valor da questão; o peso no edital); sem edital, vem do objetivo declarado do aluno ([01](01-o-alvo.md)); sem objetivo nem pesos, trate todos como de peso igual e ordene só por risco e custo;
- **risco:** a chance de errar, só para ordenar: P(t) ≈ 1 ÷ (1 + t ÷ 9S), com t os dias desde o último contato e S próximo do último intervalo bem-sucedido (0,90 em t = S; 0,82 em 2S; 0,75 em 3S; 0,69 em 4S) *(evidência fraca: curva do FSRS, validada em cartões, não em tópicos)*. Em simulações com tempo fixo, revisar o que está perto de esquecer, ponderado pelo valor, chega perto do ótimo *(evidência fraca a moderada: simulações)*;
- **custo:** os minutos; revisar é barato, reensinar é caro.

Na prática: (1) tópicos de peso com chance prevista entre 0,5 e 0,8; (2) os de peso que estão falhando, com reensino; (3) a manutenção dos dominados de peso; (4) os de peso baixo, só por amostra. Acima de 0,9, esperam. Metas por peso: núcleo, chance de 0,85 a 0,90 (resultado bom com folga); meio, 0,80 (bom); periferia, 0,70 ou só amostra (médio).

*Exemplo* (controle externo, prova em 60 dias, 90 minutos de revisão na semana, P pela fórmula acima):

| Tópico | Peso | S | t | P | Custo | Ordem |
|---|---|---|---|---|---|---|
| Licitações | alto | 14 | 42 | 0,75 | 20 min | 1 |
| Contratos | alto, k 0,30 | | | falhando | 60 min, com reensino | 2 |
| Convênios | baixo | 21 | 63 | 0,75 | 10 min | 3, por amostra |
| Princípios | alto, dominado | 30 | 20 | 0,93 | | espera (acima de 0,9) |

## 7. Por tipo de conteúdo

| Tipo | Como revisar | Multiplicador | Cuidado |
|---|---|---|---|
| **Memória literal** (prazos, números, listas, lei seca) | itens curtos e cartões, com o critério e as reaprendizagens de [06](06-notas-de-revisao.md) §7 | 2 | nada sai da prática no primeiro acerto *(evidência moderada)* |
| **Conceitos e aplicação** | questões e casos novos a cada volta, em níveis diferentes (definição, caso, distinção do conceito vizinho) | 2 a 3 | acertar definições não prova acertar aplicação *(evidência moderada)* |
| **Categorias que se confundem** (institutos parecidos, depreciação e amortização, orações subordinadas) | baterias mistas que alternam os itens, depois de vistas em bloco; comentário no fim | 2 | g ≈ 0,42 em geral, 0,34 em matemática, negativo em vocabulário (−0,39) e sem efeito claro em texto expositivo novo *(evidência moderada)* |
| **Cálculo e procedimentos** (contabilidade, estatística, dosagem) | problemas novos, com tempo de prova; uma bateria mista por semana | 1,5 a 2 | o espaçamento rende menos em tarefas complexas e a transferência é fraca *(evidência moderada)*; mais sessões, intervalos que crescem mais devagar *(regra operacional)* |
| **Discursiva e oral** | recuperação escrita ou falada, corrigida, uma vez por ciclo do tópico | pela grade | a correção do agente é o feedback; não conta como nota oficial |

**TAF e títulos:** fora desta lógica ([10](10-discursivas-e-outras-etapas.md)).

Um agendador do tipo Anki ou FSRS funciona bem só na memória literal, por item *(evidência moderada: previsão de lembrança de cartões, não nota de prova)*; ele não conhece a data da prova nem divide o tempo com o conteúdo novo. O resultado dele não chega ao banco: se o aluno o usa, peça o resumo da semana e registre-o à mão. Com cartões, o teto é de 15 a 20 minutos por dia ([06](06-notas-de-revisao.md) §7).

## 8. Sem data e com várias fases

### Pré-edital

D presumido de 180 a 365 dias, ou a previsão do aluno; pisos longos; meta de 0,80 a 0,85. O núcleo (o que se repete nos editais anteriores do cargo) é aprendido bem, com duas ou três reaprendizagens espaçadas, o que mais protege a retenção de meses; o provável recebe uma passada e uma volta; o incerto (só num edital antigo) não consome revisões ([01](01-o-alvo.md) §6).

### Quando o edital sai

A ficha, a comparação e o replanejamento são de [01](01-o-alvo.md) §6 e de [12](12-replanejamento-e-reta-final.md) §4 (em até 48 horas e em até 7 dias); nas revisões:

1. calcule D e a janela final;
2. compare conteúdo e pesos: tópicos mantidos seguem a agenda; os novos entram por valor e custo (§6), com a primeira passada e a volta curta; os retirados saem da fila ativa, com o motivo em `memoria/decisoes.md`;
3. garanta pelo menos 2 recuperações por tópico de peso antes da janela final e 1 dentro dela;
4. com D de 60 ou menos e o tópico ainda não estudado, vale a lógica de edital curto (Adaptar): núcleo por valor, periferia com uma passada só.

Os prazos entre edital e prova (federal, estadual, municipal) estão em [01](01-o-alvo.md) §1 e §6; o prazo pode ser curto, e o aluno que estuda em pré-edital já ganhou o tempo.

### Várias fases

Objetiva, depois discursiva, oral, prova prática; 1ª e 2ª fase da OAB. Cada fase tem o seu D e a sua janela final. O que as duas cobram tem como prazo a última; o que só a segunda cobra fica em manutenção leve até a primeira e entra em ciclo ativo logo depois; o que só a primeira cobra sai da fila ativa quando ela passa. Com várias edições por ano (a OAB tem cerca de três), D é o da edição-alvo; se o aluno passa para a seguinte, recalcule D, pisos e janela: o que estava no passe final volta ao ciclo (Exemplo 5).

### Sem prova e data que muda

- **Sem prova** (objetivo livre): sem janela final; a meta é a retenção (0,85 a 0,90 no que se quer manter) e o intervalo cresce pelo resultado até o teto da manutenção (§4).
- **Data provável:** use-a e recalcule quando a confirmada sair ([12](12-replanejamento-e-reta-final.md) §4).
- **Prova adiada:** D cresce; os pisos sobem, mas não desmanche o que está agendado: use o tempo a mais em aprofundamento, não em mais voltas. **Prova antecipada:** D cai; o que cairia depois do início da janela vai ao passe final, e o piso passa para a faixa do novo D.

## 9. Calibrar pelo aluno

Toda semana, olhe o acerto corrigido nas revisões agendadas por faixa de intervalo (até 7 dias, 8 a 30, mais de 30), com pelo menos 20 itens por célula; com menos, não ajuste. Faixa-alvo: k de 0,60 a 0,80 *(regra operacional)*. Acima de 0,80 em duas semanas seguidas, os intervalos estão curtos: some 0,5 ao multiplicador (de 2 para 2,5). Abaixo de 0,60, estão longos ou o primeiro contato foi fraco: tire 0,5 e reveja o §3. Depois de 4 a 6 semanas, os multiplicadores do aluno por tipo de conteúdo valem mais que as faixas deste documento; registre-os em `memoria/plano.md`.

Peça ao aluno a previsão do próprio acerto (0 a 100%), sem o material à vista, antes de algumas revisões, e mostre o resultado depois. Se ele superestima em mais de 15 pontos em 3 revisões seguidas, endureça o critério de domínio (limiar 0,05 acima, mais itens) e mostre os dados; se subestima, alongue os intervalos e tranquilize *(evidência moderada: os alunos julgam mal o que sabem)*. Ao aluno, com os dados dele à mão: "Revisar depois de uma pausa maior parece mais difícil e dá nota pior hoje; é isso que faz o conteúdo durar até a prova"; "Você achou que ia acertar 90% e acertou 70%: sentir-se pronto logo depois de estudar é normal e engana".

*Exemplo:* faixa de 8 a 30 dias, 34 itens em duas semanas seguidas, k de 0,84 e 0,82: os intervalos de conceitos estão curtos; o multiplicador passa de 2 para 2,5. Faixa de mais de 30 dias, 12 itens: não ajusta.

## 10. Exemplos trabalhados

**1. Um tópico que vai bem.** Técnico judiciário estadual, Certo/Errado com desconto, prova em 120 dias, tópico "controle da administração" (peso médio) estudado no dia 0.

| Dia (D) | Itens | k | Decisão |
|---|---|---|---|
| 1 (119) | 6 de 8 (75%) | 0,50, médio | checagem; os 2 erros refeitos no fim; segunda volta em 5 a 10 dias |
| 7 (113) | 8 de 10 | 0,60, médio | 6 dias × 1 a 1,5 = 6 a 9, mas o piso (0,10 a 0,15 × 113) é 11 a 17: dia 18 |
| 18 (102) | 9 de 10 | 0,80, bom | 11 × 2 a 2,5 = 22 a 27 (piso 10 a 15): dia 43 |
| 43 (77) | 9 de 10 | 0,80, bom | 25 × 2 a 2,5 = 50 a 62; o teto de 45 manda: dia 88 |
| 88 (32) | 9 de 10 | 0,80, bom | 3ª sessão boa, 30 itens, 45 dias depois da anterior: dominado; manutenção e passe final na janela (dia 99 em diante) |

**2. Um tópico que falha.** Técnico de enfermagem de um município, quatro alternativas, "cálculo de gotejamento", prova em 70 dias. Volta curta: 5 de 12 (42%), k = (0,42 − 0,25) ÷ 0,75 = 0,22, fraco. Não se espaça: dois exemplos resolvidos por tipo de problema, problemas para completar e 12 itens novos em 2 a 3 dias. Saiu 9 de 12 (75%), k = 0,67, médio: × 1 a 1,5 do intervalo anterior, 3 a 4 dias; o piso (0,15 a 0,25 × 67, de 10 a 17 dias) só volta depois de mais um resultado médio ou bom.

**3. Memória literal.** Soldado de polícia militar estadual, cinco alternativas, prazos e sanções do regulamento disciplinar, D = 90; peso médio. Dia 0: cartões até 3 acertos por item. Dia 2 (D = 88): 8 de 10, k = 0,75, bom; 2 × 2 = 4, mas o piso (0,10 a 0,15 × 88) é 9 a 13: dia 11. Dia 11: 9 de 10, k = 0,88, bom; 9 × 2 = 18 (piso 8 a 12): dia 29. Dia 29 (D = 61): 8 de 10, k = 0,75, bom; 18 × 2 = 36: dia
65. Dia 65 (D = 25): 9 de 10, bom. Quatro sessões boas, 40 itens, 36 dias desde a anterior: dominado. A manutenção cairia depois do início da janela (dia 69), então o tópico vai ao passe final, no começo dela, por ser estável. O TAF fica fora disto.

**4. Com discursiva.** Auditor fiscal estadual, objetiva e discursiva, "imunidades tributárias", D =
150. Itens, no dia 3: 8 de 10 em cinco alternativas, k = 0,75, bom; 3 × 2 = 6, mas o piso (0,10 a 0,15 × 147) é 15 a 22: próxima volta de itens no dia 21. A trilha escrita é à parte: no dia 10, resposta de 15 linhas sem consulta, corrigida pela grade: 50%, faltou o fundamento constitucional e a exceção. O aluno reescreve o que faltou com a nota aberta e, no dia 21, junto com os itens, faz outra pergunta do tópico; só 70% a 80% da grade fecha esse critério do domínio.

**5. Quem volta de uma pausa.** Professor municipal, objetiva (cinco alternativas) e títulos, cinco semanas parado, D = 80. Os intervalos reais passaram dos planejados; nada de pilha. Diagnóstico de 8 itens por tópico de peso. "Avaliação formativa e somativa": 7 de 8, k = 0,84, bom; 40 dias reais × 2 = 80, além do prazo: vai ao passe final. "Legislação educacional": 3 de 8, k = 0,22, fraco: reensino e nova bateria em 2 a 5 dias, sem piso. O mesmo vale para o aluno da OAB que passa à edição seguinte: recalcula D (de 25 para 130, por exemplo), e os pisos, que eram de 4 a 6 dias, passam a 13 a 20.

## Adaptar

- **Esfera e nível:** o método é o mesmo; muda o D e a segurança dele. Edital curto (D até 60), para quem começa o tópico agora: os pisos de r = 0,3 a 0,4 × D (até 14 dias) e de 0,15 a 0,25 × D (até 60) do §3, núcleo por valor, periferia com uma passada só. Nível médio e técnico: mais memória literal e cartões. Nível superior e carreiras jurídicas, fiscais e de controle: mais aplicação e categorias que se confundem; normas parecidas (federal e estadual) interferem entre si, então baterias mistas de contraste *(regra operacional; a interferência não foi estudada aqui)*.
- **Federal, estadual e municipal:** a esfera muda o prazo entre edital e prova (§8), o tamanho do programa e o estilo da banca, não a lógica das voltas. Em municipal com edital curto, comece no §3 com as voltas comprimidas; em federal com edital longo e pré-edital, os pisos longos.
- **Áreas:** saúde e fiscal pedem mais cálculo e procedimentos (§7); policial e legislativo, mais lei seca e regimentos (memória literal); educação, mais conceitos e legislação; bancária, cálculo e conhecimentos específicos. A classificação é o §7: decida o tipo por tópico, não por carreira.
- **Com discursiva, oral ou prova prática:** a recuperação escrita ou falada entra no ciclo do tópico desde cedo, com a correção do agente como feedback ([10](10-discursivas-e-outras-etapas.md)).
- **Banca que desconta erro:** critério de domínio mais alto (k de 0,75 a 0,80); o aluno responde tudo nas revisões e o treino de deixar em branco fica nos simulados. **Múltipla escolha de cinco alternativas:** sempre corrija o acerto pelo acaso antes de decidir.
- **OAB e exames de licença:** a 1ª fase tem corte baixo (limiar 0,65): muito volume de questões com comentário e re-teste dos erros, sem trocar a cobertura do programa por volume; a 2ª pede peça escrita. Cada edição tem o seu D.
- **Pré-edital e sem edital:** §8; os pesos vêm do edital anterior ou do objetivo do aluno.
- **Pouco tempo ou adesão irregular:** menos sessões, mais longas e mistas; na dúvida, intervalos maiores. **Dedicação integral:** mais tópicos novos, o mesmo teto proporcional de revisão.
- **Quem volta depois de uma pausa:** os intervalos reais passaram dos planejados; diagnóstico de 5 a 8 itens por tópico de peso e recomece pelo resultado, sem pilha de atrasadas.
- **Sono:** não corte sono para caber estudo; se o aluno chega sem ter dormido, troque a teoria nova do dia por revisão e questões. Teoria nova na primeira parte do dia e a volta curta na manhã seguinte *(regra operacional)*. Um cochilo de 20 a 60 minutos no começo da tarde é uma opção, nunca no lugar do sono da noite *(evidência moderada: d ≈ 0,38 na memória declarativa, de estudos de laboratório)*. O agente não prescreve horas de sono; com sono ruim persistente, sugere orientação de saúde. **Aluno ansioso com a previsão de acerto:** peça só nas revisões de peso e trate como calibração, nunca como nota.

## No MentorIA

- Blocos de tipo `revisao` listam os tópicos a revisar; as notas deles aparecem sozinhas; a bateria de recuperação vai junto ([`../API/conteudo/plano.md`](../API/conteudo/plano.md)). O app não agenda as voltas: o agente calcula a data (§3) e grava o bloco no dia certo (`dia definir`, `bloco mover`).
- O app não guarda o intervalo atual nem a data prevista: ficam em `memoria/plano.md`. Se o arquivo se perder, reconstrua pelo banco: a data do último contato e as primeiras tentativas por tópico dão o resultado e o intervalo real, e as voltas recomeçam daí. O contato que o banco conhece (`ultimo_contato`, `revisoes`) é o bloco concluído ou a tarefa ligada ao tópico (`v_contato`): uma bateria avulsa, sem bloco que cite o tópico, não o atualiza; ponha a bateria mista de manutenção num bloco com os tópicos que ela cobre.
- A consulta "Fila de revisão espaçada" de [`../API/analise.md`](../API/analise.md) conta 1, 7 e 30 dias a partir do primeiro estudo, não vê o resultado nem a prova, e de duas revisões em diante prende o vencimento em "primeiro estudo + 30 dias": todo tópico sem bloco planejado aparece vencido para sempre. Use-a só como lembrete do que está sem plano; para ordenar, os dias desde o último contato:

  ```sql
  SELECT materia_nome, rotulo, ultimo_contato, dias_sem_contato, revisoes
  FROM v_topico WHERE primeiro_estudo IS NOT NULL AND proximo IS NULL
  ORDER BY materia_pontos DESC, dias_sem_contato DESC;
  ```

- A confiança é a dificuldade sentida (`v_tentativa`; [07](07-questoes-e-erros.md) §5): erro em item marcado "fácil" é o melhor sinal de crença errada. O acerto por faixa de intervalo (§9) não é visão pronta: junte `v_tentativa` (`primeira`) ao `ultimo_contato` (colunas em `esquema --visoes`) e guarde o resultado no boletim ([11](11-desempenho-e-boletins.md)). Em tópico em partes, `v_topico_partes`.
- O app não agenda cartões um a um: eles são perguntas recolhíveis das notas ou itens curtos de bateria ([06](06-notas-de-revisao.md) §7); a previsão do aluno e o k por volta vão para `memoria/plano.md`.
- Ao antecipar um dia, as revisões do conteúdo antecipado também andam; revisão de outro conteúdo não avança só para encher o dia ([12](12-replanejamento-e-reta-final.md) §3).

## Erros comuns

- Revisar relendo a nota.
- Repetir as mesmas questões e medir memória da questão.
- Calendário 1-7-30 igual para todos os tópicos, sem olhar o resultado nem o prazo; ou a razão do prazo sozinha, que explode a carga na reta final.
- Comparar 70% em Certo/Errado com 70% em múltipla escolha sem passar pelo k.
- Decidir o intervalo com 5 itens, ou com o acerto da bateria feita logo depois da teoria.
- Deixar o aluno em branco nas revisões de uma banca com desconto e tomar o acerto dos respondidos pelo k.
- Aplicar o piso a um tópico que está falhando.
- Deixar a dívida de revisão crescer e empilhar tudo num dia.
- Dar o tópico por dominado depois de um acerto no dia seguinte, ou tratar o domínio como definitivo.
- Confundir a fila de re-teste dos itens ([07](07-questoes-e-erros.md) §6) com o intervalo do tópico.
- Usar a previsão do aluno como nota, ou pedi-la com o material à vista.
- Dizer ao aluno que ele esquece "70% em uma semana": não há dado que sustente.

## Base

Espaçamento e prazo (Cepeda et al. 2006, 2008), expansivo contra uniforme (Latimier et al. 2021), reaprendizagem sucessiva (Rawson & Dunlosky; Higham et al. 2022 para perguntas novas), sobreaprendizagem (Rohrer et al. 2005), testes e feedback (Rowland 2014), sono e consolidação (Berres & Erdfelder 2021; Newbury et al. 2021), julgamentos de aprendizagem (Rhodes & Tauber 2011), retenção (Custers 2010), domínio (Kulik et al. 1990) e agendadores (SM-2, Anki, FSRS; Lindsey et al. 2014 para a revisão personalizada): [14](14-fundamentos.md) §2. Fontes em [15](15-fontes.md#aprendizagem-e-memória-fundamentos).
