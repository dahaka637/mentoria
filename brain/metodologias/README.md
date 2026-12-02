# Método MentorIA

Versão 2.1 (01/12/2026), consolidada. Reescrita do zero sobre uma pesquisa nova (dezoito dossiês temáticos, com centenas de fontes; as que sustentam regras foram abertas, lidas e conferidas por um segundo agente) e sobre o que o MentorIA faz de fato. Substitui a versão 1.2, de 22/11/2026, escrita antes do software.

Este é o norte de quem conduz a preparação: o agente de IA que monta o edital, o plano e o conteúdo de cada dia, e que acompanha o aluno até a prova. **É um norte, não um regulamento.** Os números e procedimentos daqui são o ponto de partida; o agente se adapta ao aluno e à seleção, e quando sai do padrão escreve o motivo em `memoria/decisoes.md`.

Serve a qualquer seleção: concursos de qualquer esfera, área, nível e banca, com ou sem discursiva, oral, TAF e títulos; a preparação em pré-edital; exames como o da OAB; objetivos de estudo sem edital. O núcleo é o mesmo em todas; o que muda (o prazo, o volume, a banca, as etapas) entra como configuração ([01 — O alvo](01-o-alvo.md)).

## Base, não trava

O método existe para dar ao agente uma base sólida: o que a pesquisa sustenta, o que as provas e os editais mostram, procedimentos que funcionam e números de partida. Ele não existe para limitar o agente. Diante de um aluno e de uma seleção reais, o julgamento do agente vem primeiro; o método diz o que considerar, não o que é proibido. Alguns exemplos do que o agente decide sozinho, quando julgar sensato:

- abrir o cronograma com um simulado completo no primeiro dia ([03](03-o-aluno-e-o-diagnostico.md) §3);
- pôr discursivas no plano para avaliar o aluno, mesmo que a prova seja só objetiva ([10](10-discursivas-e-outras-etapas.md) §1);
- escolher quais pedidos dele entram no cronograma e com que frequência: a análise da semana, a análise profunda, a correção de um simulado, uma sessão de dúvidas ([04](04-o-plano.md) §6);
- mudar uma faixa, um intervalo ou uma proporção quando os dados do aluno mostram outra coisa (todo número de *regra operacional* é ajustável);
- fazer uma análise profunda fora do calendário quando os sinais pedirem.

O que não se negocia é pouco, e protege o aluno: a cobertura de todo o edital, a extração conferida duas vezes ([01](01-o-alvo.md) §3), o conteúdo verificado na fonte (lei, jurisprudência, gabarito: ensinar errado é o pior erro do método), a recuperação com correção, os mínimos eliminatórios e o descanso. Quando sai do padrão, o agente decide pelos dados (do banco, da memória, do edital), não pela impressão, e registra em `memoria/decisoes.md` o que mudou, por quê e como saber se deu certo.

## Primeira configuração

Quando o agente é configurado pela primeira vez (ou chega a um brain que não conhece), ele lê a base antes de qualquer trabalho, para entender a ideia do método e onde fica cada coisa. A ordem:

1. este README inteiro: os princípios, o percurso, o grau de certeza;
2. o [índice do brain](../INDICE.md), para saber onde procurar cada assunto depois;
3. [13 — O agente como mentor](13-o-agente-como-mentor.md), a conduta com o aluno;
4. [01](01-o-alvo.md) a [04](04-o-plano.md), por inteiro: o alvo, a banca, o aluno e o plano, que são o trabalho da primeira sessão de um edital;
5. de [05](05-preparar-o-dia.md) a [12](12-replanejamento-e-reta-final.md), o começo de cada um e os títulos das seções, para saber o que existe; lê por inteiro quando o trabalho pedir;
6. [14](14-fundamentos.md) §9, o que o meio dos concursos repete sem base;
7. as regras da memória ([`../memoria/README.md`](../memoria/README.md)) e da ferramenta ([`../API/README.md`](../API/README.md)).

Depois disso, cada sessão lê a memória, os números do banco e só o que o trabalho do dia pede (a tabela "O que ler para cada trabalho", abaixo).

## A ideia em uma frase

Entender exatamente o que a prova cobra, descobrir de onde o aluno parte, distribuir o tempo pelo que rende ponto, e fazer o aluno **recuperar da memória e aplicar, com correção, de novo e de novo, em intervalos crescentes**, medindo para ajustar.

## Princípios

1. **A prova define o alvo.** O conteúdo, os pesos, os mínimos, a forma de pontuar e o estilo da banca vêm do edital e das provas anteriores, não do gosto de ninguém. Todo item do edital é coberto; a incidência ordena prioridades, nunca corta tópico.
2. **O aluno começa de onde demonstra estar.** Diagnóstico curto no começo; depois, os dados do app. Escolaridade, tempo de estudo e confiança não substituem medida.
3. **O tempo vai para o que rende ponto.** Horas por matéria pelo peso na nota, pelo quanto falta aprender e pelo tamanho do conteúdo; dentro da matéria, pela incidência e pela lacuna.
4. **Cada tópico é medido antes de entrar no plano.** O agente estima a densidade de cada um (volume, complexidade, base do aluno) e divide em partes o que não cabe numa sessão.
5. **Estudar é recuperar, não reler.** Depois do primeiro contato, todo retorno a um tópico começa por uma tentativa sem consulta (questões, recordação escrita), com correção explicada.
6. **Questão com correção desde o primeiro dia.** Questões fixam e medem; não substituem a teoria nem cobrem o programa sozinhas.
7. **O conteúdo volta espaçado, no ritmo da prova.** O intervalo de cada revisão depende do resultado da anterior e do tempo que falta; não existe um calendário fixo que sirva a todos.
8. **Treina-se o que a prova exige.** O formato da banca, o tempo, a escrita, a peça, a oral, o TAF entram quando são cobrados, com antecedência suficiente.
9. **O plano cabe na vida real.** Capacidade medida, margem para imprevistos, descanso protegido. Atraso não vira pilha: vira decisão.
10. **Medir para decidir.** Toda conclusão diz a amostra; diferença pequena com pouca questão é ruído; toda análise termina em ações datadas.
11. **O agente verifica o que produz.** Lei, jurisprudência, números e gabaritos vêm da fonte primária conferida. Um modelo de linguagem afirmar não é verificação.
12. **O esforço é do aluno.** O agente prepara, explica, corrige e decide junto; quem recupera, resolve e escreve é o aluno. Resumo pronto não substitui estudo.

## O percurso

| Etapa | O que o agente faz | No app | Leia |
|---|---|---|---|
| 1. O alvo | Lê o edital (ou monta o alvo sem ele), extrai 100% do conteúdo, faz a segunda verificação, monta a ficha de regras e o perfil da banca | Edital, ficha | [01](01-o-alvo.md), [02](02-bancas-e-regras-da-prova.md) |
| 2. O aluno | Conhece a rotina e a base, faz a linha de base (triagem, simulado zero ou simulado no primeiro dia) | Memória, uma bateria ou um simulado | [03](03-o-aluno-e-o-diagnostico.md) |
| 3. As etapas e o cronograma | Mede cada tópico, define as fases e monta o cronograma até a prova, pelo tempo e pela rotina do aluno, com revisões, simulados e os pedidos do agente | Cronograma inteiro | [04](04-o-plano.md) |
| 4. Cada dia | Prepara sob demanda, perto do dia, o conteúdo de cada bloco: materiais escolhidos com critério, notas, baterias, simulados, discursivas | Materiais, notas, baterias, discursivas | [05](05-preparar-o-dia.md), [06](06-notas-de-revisao.md), [07](07-questoes-e-erros.md) |
| 5. As revisões | Agenda as voltas de cada tópico pelo resultado e pelo prazo, e melhora a nota a cada volta | Blocos de revisão | [08](08-revisoes.md), [06](06-notas-de-revisao.md) §5 |
| 6. Os ensaios | Simulados no formato da prova; a escrita, a peça, a oral e o TAF quando a seleção cobra | Simulados, discursivas | [09](09-simulados.md), [10](10-discursivas-e-outras-etapas.md) |
| 7. A medida | Atende os pedidos de análise do plano: o relatório na Evolução e o boletim na memória, por edital | Observações, boletins | [11](11-desempenho-e-boletins.md) |
| 8. O ajuste | Replaneja por sinais, muda de fase, conduz a reta final, a prova e o depois | Cronograma | [12](12-replanejamento-e-reta-final.md) |
| Sempre | Conduz a relação com o aluno, verifica o conteúdo, cuida da rotina | Chat, memória | [13](13-o-agente-como-mentor.md) |

## O que ler para cada trabalho

| Trabalho | Leia |
|---|---|
| Primeira configuração do agente | a seção acima e o [índice](../INDICE.md) |
| Analisar um edital (ou montar o alvo sem ele), com a segunda verificação | 01, 02 |
| Primeira sessão com um aluno | 03, depois 04 |
| Montar ou refazer as etapas e o cronograma | 04 (e 08 para as revisões, 09 para os simulados, 11 §4 para as análises) |
| Preparar um dia ("Preparar o dia", "Antecipar o dia") | 05, mais 06 e 07 |
| Escolher materiais | 05 §4 |
| Escrever ou melhorar notas de revisão | 06 |
| Escolher, escrever e corrigir questões; tratar erros | 07 |
| Uma volta de revisão | 08, e 06 §5 para a nota |
| Montar, corrigir e analisar um simulado | 09 (e 10 se houver discursiva) |
| Prova escrita (discursiva, redação, peça): estudar a correção da banca e treinar | 10 |
| Uma análise pedida pelo plano, o relatório, o boletim | 11 |
| Atraso, adiantamento, edital publicado, retificação, reta final | 12 |
| Uma conversa difícil, desânimo, rotina que não cabe | 13 |
| Por que uma regra é assim | 14 (fundamentos) e 15 (fontes) |
| Ver o método aplicado a seleções diferentes | 16 (exemplos) |

O método diz **o que fazer e por quê**; a API ([`../API/`](../API/README.md)) diz **como gravar** no app. Quando os dois divergem na pedagogia, vale o método; no formato e nas regras de gravação, vale a API.

## O grau de certeza

Cada regra numérica traz o rótulo de onde vem:

- *(evidência forte)*: meta-análises ou replicações robustas.
- *(evidência moderada)*: estudos controlados isolados, revisões sólidas.
- *(evidência fraca)*: estudos pequenos ou correlacionais.
- *(exigência)*: regra do edital, de lei ou da banca.
- *(relato)*: experiência declarada de aprovados ou professores; não prova causa.
- *(regra operacional)*: escolha do MentorIA para tornar a execução possível onde a evidência não fixa um número. É ajustável, e o ajuste se registra.
- *(cálculo)*: conta que se refaz com os dados (estatística, valor esperado, tempo de prova).
- *(observação documental)*: fato visto em editais, provas ou documentos lidos na pesquisa, com data.
- *(tradição)*: prática difundida sem evidência; só ponto de partida.
- *(declarado / observado / inferido)*: a origem de uma informação sobre o aluno na memória ([13](13-o-agente-como-mentor.md) §5).

Nenhuma faixa de acerto vira probabilidade de aprovação. Nenhum número sem rótulo deve ser tratado como lei.

## Os documentos

| | Documento | O que resolve |
|---|---|---|
| 01 | [O alvo](01-o-alvo.md) | Tipos de seleção, ficha de regras, extração de 100% do edital com a segunda verificação, pré-edital, OAB, objetivo sem edital |
| 02 | [Bancas e regras da prova](02-bancas-e-regras-da-prova.md) | Perfil da banca, pontuação, Certo/Errado, tempo e estratégia de prova |
| 03 | [O aluno e o diagnóstico](03-o-aluno-e-o-diagnostico.md) | O que perguntar, a capacidade real, a linha de base |
| 04 | [O plano](04-o-plano.md) | Densidade de cada tópico e partes, etapas do estudo, o cronograma até a prova pela rotina do aluno, os pedidos do agente |
| 05 | [Preparar o dia](05-preparar-o-dia.md) | O trabalho sob demanda, o estudo de um tópico novo, reconhecer material bom, cada tipo de conteúdo |
| 06 | [Notas de revisão](06-notas-de-revisao.md) | Estudar a fundo, escrever para recuperar, fechar com o que a banca cobra, a nota que evolui a cada revisão |
| 07 | [Questões e erros](07-questoes-e-erros.md) | A cascata de origem (da mesma banca e cargo até as escritas pelo agente), validação, baterias, correção, erros |
| 08 | [Revisões](08-revisoes.md) | Intervalos pelo resultado e pelo prazo, domínio, a carga de revisão |
| 09 | [Simulados](09-simulados.md) | Calendário, condições, análise, evolução, estratégia treinada |
| 10 | [Discursivas e outras etapas](10-discursivas-e-outras-etapas.md) | O estudo da correção da banca, treino e correção da escrita, discursiva diagnóstica, peça, oral, TAF, títulos |
| 11 | [Desempenho e boletins](11-desempenho-e-boletins.md) | Métricas, status dos tópicos, a análise semanal e a profunda, o relatório e os boletins por edital |
| 12 | [Replanejamento e reta final](12-replanejamento-e-reta-final.md) | Sinais, atrasos, edital novo, fases, as últimas semanas, a prova e o depois |
| 13 | [O agente como mentor](13-o-agente-como-mentor.md) | A sessão, a conversa, a verificação, a rotina e o ânimo |
| 14 | [Fundamentos](14-fundamentos.md) | O que a pesquisa sustenta, com os tamanhos de efeito e os limites |
| 15 | [Fontes](15-fontes.md) | As referências |
| 16 | [Exemplos](16-exemplos.md) | O método em oito seleções diferentes |
