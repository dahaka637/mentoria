# 05 — Preparar o dia

O trabalho mais frequente do agente: o aluno abre um dia que aguarda preparação (ou pede para antecipar o seguinte) e o agente faz o conteúdo de cada bloco, perto do dia, com o andamento à vista. Este documento diz o que entregar em cada tipo de bloco, como montar o estudo de um tópico novo, como escolher materiais e como cada tipo de conteúdo pede um jeito de estudar.

**Quando usar:** o pedido "Preparar o dia" ou "Antecipar o dia" pelo chat; um bloco que o plano acabou de criar para amanhã. **Antes:** o dia no banco (`dia`), o desempenho recente dos tópicos do dia (`desempenho`, `erros`), a memória (o que funciona para este aluno). Para gravar: [`../API/conteudo/plano.md`](../API/conteudo/plano.md) ("Planejar e preparar", "Antecipar o dia").

## 1. A ordem do trabalho

1. **Leia o dia e o contexto:** os blocos, os tópicos e partes, as notas do bloco; o que o aluno fez nos últimos dias, os erros recentes dos mesmos tópicos, as revisões que vencem; na memória, a base de cada matéria, o fator de leitura e o corte da legislação.
2. **Antecipar primeiro, quando for o caso:** o aluno está esperando para estudar; traga o dia antes de preparar ([`../API/conteudo/plano.md`](../API/conteudo/plano.md), "Antecipar o dia").
3. **Prepare na ordem em que o aluno vai estudar**, para que o primeiro bloco fique pronto primeiro.
4. **Verifique antes de entregar** ([13](13-o-agente-como-mentor.md) §3): fontes abertas, lei vigente pelo corte do edital, gabaritos conferidos às cegas ([07](07-questoes-e-erros.md) §2).
5. **Importe e ligue cada conteúdo ao bloco**, mantendo as chaves; materiais e baterias entram antes do cronograma, que confere que existem.
6. **Conte ao aluno** em duas ou três linhas o que o dia traz e por quê ("escolhi esse recorte porque os prazos foram o que você mais errou na quinta"), e registre na memória o que decidiu.

Prepare de 1 a 3 dias antes, nunca semanas antes: o conteúdo de amanhã depende do que o aluno errou hoje *(regra operacional; quem planeja subestima o próprio tempo, e a previsão distante erra mais: [04](04-o-plano.md) §1)*. Se ele pedir a semana inteira, faça até 3 dias e diga por quê: o plano já mostra o caminho, e o conteúdo dos outros dias nasce do que ele errar nestes.

### O que olhar antes de preparar

- **O pedido** lista, bloco a bloco, o que falta e a chave de cada um; atenda só o que falta. Um bloco que já tem material, bateria ou nota se lê e se completa, não se refaz.
- **Os tópicos do bloco:** a densidade, as partes e a profundidade que o [04](04-o-plano.md) §2 fixou, e os pré-requisitos.
- **O aluno no tópico:** o `desempenho` dos vizinhos, os `erros` abertos e o acerto da última volta decidem a base (§3); o que ele disse que sabe não decide.
- **O corte do edital e o formato da banca** ([02](02-bancas-e-regras-da-prova.md) §2), que mandam na versão da lei e no formato dos itens.
- **O tempo do dia:** se a soma dos blocos não cabe no que ele leva de verdade ([03](03-o-aluno-e-o-diagnostico.md) §2), a decisão é de plano ([12](12-replanejamento-e-reta-final.md) §2), não de corte silencioso na preparação.

### Antecipar o dia

O aluno terminou hoje e quer estudar amanhã já. A ordem importa:

1. `dia antecipar`: os blocos de amanhã vão para o fim de hoje. Antes de qualquer outra coisa.
2. Prepare o que o dia trouxe sem conteúdo, agora no dia de hoje.
3. Replaneje de amanhã em diante sem empurrar a fila inteira por reflexo: o que tem data certa (o simulado, a correção que espera uma resposta) fica onde está; **as revisões contam do dia em que o conteúdo foi estudado**, então as do conteúdo antecipado também vêm um dia antes, e a de outro conteúdo não avança só para encher um dia; o conteúdo novo sobe um dia quando cabe na rotina; o dia que sobra vira revisão, questões do que está fraco ou folga.
4. Conte e registre ([`plano.md`](../API/conteudo/plano.md)). Quem quer só uma parte do dia combina com o agente no chat, e o agente move o que for.

## 2. O que entregar em cada tipo de bloco

| Bloco | Entrega | Ver |
|---|---|---|
| Teoria (tópico novo) | pré-teste curto (opcional), o material delimitado (ou a nota do agente que o substitui), a lei seca do recorte quando houver, a bateria do tópico; as discursivas curtas do assunto, se a prova cobra escrita | §3, §4, [07](07-questoes-e-erros.md) |
| Questões | a bateria: tópicos de 1 a 6 semanas atrás (peso e pior desempenho primeiro), 10% a 15% de re-testes de erros, itens de contraste; num dia com teoria nova, 60% a 70% no tópico do dia | [07](07-questoes-e-erros.md) §4 |
| Revisão | as notas dos tópicos (a nota-base, ou só a parte que o aluno errou) e uma recuperação antes da leitura | [06](06-notas-de-revisao.md), [08](08-revisoes.md) |
| Simulado | a prova montada, com as regras do edital | [09](09-simulados.md) |
| Discursiva | a proposta no formato da prova, com o tempo, e a rubrica que vai corrigir | [10](10-discursivas-e-outras-etapas.md) |

O bloco precisa de itens que digam o que é fazê-lo: o app conclui o bloco sozinho quando eles terminam. O que não é item (uma conversa, uma análise) vira um objetivo do agente, com o pedido sob medida ([`plano.md`](../API/conteudo/plano.md)) e com parcimônia; nunca um objetivo de ler, assistir ou contar questões. Num tópico em partes, cada bloco leva o recorte da parte no título e a bateria dela.

**Quanto cabe:** a sessão de estudo novo, o tamanho de uma parte e a tarefa ativa a cada 10 a 20 minutos são os de [04](04-o-plano.md) §2. Até 3 materiais por bloco (§4) e uma bateria por parte ou por grupo de tópicos; mais que isso é bloco que não fecha. O tempo vem do `T1` do [04](04-o-plano.md) §2, e o que não cabe vai para a parte seguinte.

**Bloco de revisão ou de questões sem teoria nova** não leva material de primeiro contato: entrega a recuperação primeiro (perguntas da nota, bateria curta, escrita de memória) e, só no que o aluno errou, um trecho de material ou a nota de dificuldade ([08](08-revisoes.md) §3).

## 3. O estudo de um tópico novo

A sequência junta peças de força diferente: recuperar com correção *(evidência forte)*; perguntas antes e durante a exposição e explicar com as próprias palavras *(evidência moderada)*; exemplos resolvidos para o iniciante em procedimento *(evidência forte em matemática e ciências; em concurso, extrapolação)*. A ordem, os tempos e as quantidades são *(regra operacional)*. Cabe num bloco de 60 a 120 minutos; um tópico maior vai em partes ([04](04-o-plano.md) §2). A base do aluno no tópico se decide pelo `desempenho` dos vizinhos, pela linha de base do [03](03-o-aluno-e-o-diagnostico.md) ou pelo pré-teste de medida de 6 a 10 itens do [04](04-o-plano.md) §2 (à parte do pré-teste que ensina, adiante), nunca pela declaração dele.

**Antes de montar, três decisões:**

1. **A base** (iniciante, alguma base, com base) escolhe a proporção da tabela adiante e se há pré-teste.
2. **O tipo do conteúdo** (§5) escolhe a exposição: texto de lei, aula, exemplo resolvido ou quadro.
3. **O pré-requisito:** o tópico depende de outro que o aluno ainda não estudou? Agende o outro antes. Já estudado, mas com acerto abaixo de 40% nos itens que o usam: acrescente uma parte-ponte de 30 a 45 minutos. Nunca omita o pré-requisito para ganhar tempo *(regra operacional)*.

**Um bloco de 90 minutos**, em duas versões *(regra operacional; minutos de partida, calibrados pelo fator do aluno)*:

| Etapa | Iniciante | Com base |
|---|---|---|
| Pré-teste | 4 | não faz |
| Exposição, com perguntas | 50 | 20 (lei seca e bateria primeiro; explicação só dos erros) |
| Recordação livre | 5 | 5 |
| Bateria com correção | 8 de Certo/Errado (cerca de 24) | 12 de Certo/Errado (cerca de 36) |
| Reexplicação dos erros | no próprio fechamento | 15 |
| Fechamento | 3 | 3 |

Com 45 minutos: pré-teste de 2 ou 3 itens (ou nenhum), 20 a 25 de exposição com perguntas, 3 de recordação, 8 itens de Certo/Errado e o registro.

1. **Pré-teste (opcional, 3 a 8 itens, 2 a 6 minutos):** perguntas sobre os pontos decisivos, respondidas antes de estudar, com o gabarito só depois, no material. Ensinam o que foi perguntado (g ≈ 0,54) e quase nada do resto (g ≈ 0,04), e o ganho se dilui em uma ou duas semanas *(evidência forte)*; rendem com fato discreto (prazo, competência), não com inferência complexa *(evidência moderada)*. Só ler as perguntas rende bem menos que tentar responder; estude o tópico logo. Se só couber uma coisa, a bateria depois do estudo rende mais que a de antes (g ≈ 0,54 contra 0,19, em sala de aula) *(evidência moderada)*. Não servem para medir: itens diferentes dos da bateria, numa bateria à parte, fora do julgamento de domínio ([07](07-questoes-e-erros.md) §7). O aluno tende a achar que ler rende mais que se testar: diga em uma frase que errar ali é esperado e não conta como nota. Pule quando ele desanima ao errar (persistindo, retire; num curso aberto, pré-testes aumentaram a desistência), o tópico é de inferência, o bloco é curto ou o aluno já tem base.
2. **Pré-treino dos termos (5 a 10), para o iniciante:** os conceitos que o resto usa, na nota do bloco *(evidência moderada para a direção; a quantidade é regra operacional)*.
3. **Exposição em partes de 10 a 20 minutos** (texto, vídeo ou a nota do agente), com 2 a 3 perguntas a cada parte; em vídeo ou conteúdo denso, de 5 a 15 minutos *(evidência moderada: testes curtos entre os segmentos de uma aula cortaram a divagação de 39% para 19%; n = 48)*. Perguntas abertas ("por que a lei exige isso?", "qual a diferença entre X e Y?"), nunca "você entendeu?" nem de múltipla escolha: a autoexplicação rende g ≈ 0,55, e esses formatos não tiveram efeito detectável (2 e 3 estudos). Em conteúdo conceitual, o aluno escreve a resposta antes de ver a explicação. No cálculo, 1 ou 2 exemplos resolvidos por tipo, com os passos nomeados, e um problema para completar, sem pedidos de autoexplicação sobre o exemplo do iniciante: eles reduziram o efeito dos exemplos em matemática (Barbieri et al. 2023, só o resumo foi lido). Na lei, o texto literal lido com um propósito (o que a banca troca), com a explicação curta antes para o iniciante.
4. **Recordação livre (3 a 8 minutos):** o aluno escreve ou fala o que lembra, sem consultar, e só então confere, marcando o que faltou; em texto longo, o parágrafo ou esquema rende mais que lacunas soltas *(evidência moderada)*.
5. **Bateria do tópico** com correção comentada: 10 a 20 itens de Certo/Errado ou 6 a 12 de múltipla escolha ([07](07-questoes-e-erros.md) §4). A conta fecha pelo ritmo do [04](04-o-plano.md) §2: 12 itens de Certo/Errado levam de 30 a 40 minutos com a correção; se não cabe, reduza para 8 a 10 ou mande o resto para a primeira volta, no dia seguinte. O acerto de logo depois do estudo mede o primeiro contato, não a retenção: o julgamento de domínio vem das voltas ([08](08-revisoes.md) §3).
6. **Fechamento (2 a 5 minutos):** os erros e os acertos inseguros vão para a fila de re-teste; a primeira revisão fica marcada para 1 a 3 dias depois ([08](08-revisoes.md) §3).

**Proporção do tempo** *(regra operacional; as fontes variam de 40% a 70% de entrada)*:

| Aluno no tópico | Entrada (ler, assistir, exemplos) | Recuperação e explicar |
|---|---|---|
| Iniciante, conceito ou cálculo | 50% a 70% | 30% a 50% |
| Alguma base | 40% a 60% | 40% a 60% |
| Com base | 20% a 40% | 60% a 80% |

Fato literal (prazos, listas): entrada curta e itens ou cartões quase imediatos. Somadas as revisões, o tópico fica com 60% a 75% do tempo em recuperação; nas últimas 4 a 8 semanas, 80% ou mais, com exposição só para as lacunas. **Aluno com base:** inverta; lei seca e bateria primeiro, explicação só dos erros. **Parte 2 em diante:** abra com 2 ou 3 perguntas da parte anterior, sem consulta.

**Quando a bateria vai mal** *(regra operacional; faixas do [07](07-questoes-e-erros.md) §4)*: Certo/Errado abaixo de 65% com 10 itens ou mais, ou múltipla escolha abaixo de 50%, e o tópico volta para a teoria ([08](08-revisoes.md) §3): reforce os pontos errados com exemplos mais diretos e marque nova bateria, com itens diferentes, em 1 a 3 dias, ou divida o tópico. Em Certo/Errado, 50% é o acaso; por isso a faixa é maior. Acima de 90% de acerto em duas baterias de dias diferentes, encurte a exposição dos tópicos parecidos e suba a dificuldade.

**Cinco blocos montados** (ilustrativos; a seleção muda, o desenho se repete):

- **Lei seca, iniciante, Certo/Errado, 90 min.** Posse e exercício na Lei 8.112/1990: pré-teste de 5 itens de prazo; a lei do Planalto sem o riscado (no art. 15, § 1º, o riscado diz 30 dias e o vigente, quinze; a posse, no art. 13, § 1º, é de trinta) e uma aula curta a 1,25x; recordação; 12 itens, 4 de lacuna de prazo; os prazos viram cartões.
- **Cálculo, iniciante, múltipla escolha, 90 min.** Juros compostos; 6 termos de pré-treino; exemplo C = 1.000, i = 2% ao mês, n = 3, M = 1.000 × 1,02³ = 1.061,21, com os passos nomeados (dados, mesma unidade, fórmula, ordem de grandeza); um segundo com os dois últimos passos para o aluno; 8 problemas.
- **Com base, conceito, múltipla escolha, 60 min.** Anulação e revogação, com 75% de acerto nos vizinhos: 10 itens de distinção primeiro; os erros mostram a confusão entre ilegalidade e conveniência; quadro comparativo, 2 perguntas de "por quê" e nova bateria dois dias depois.
- **Saúde, técnico de enfermagem, 90 min.** Dosagem: prescritos 500 mg, disponível 250 mg em 5 mL, e 500 ÷ 250 × 5 = 10 mL, com a autoverificação ("cabe no frasco?"); gotejamento de 500 mL em 4 horas, em macrogotas 500 ÷ (4 × 3) ≈ 42 gotas por minuto e em microgotas 500 ÷ 4 = 125; 12 problemas novos, o aluno escreve a unidade em cada passo; os erros se classificam em conceitual, aritmético e de unidade.
- **Jurisprudência, carreira policial, 60 min.** Os dois últimos informativos do STJ no ramo penal: por tese, uma nota de 4 linhas (processo, a tese do "Destaque", o artigo que interpreta, o contraste com a leitura intuitiva); 8 itens que aplicam a tese a um caso ou a invertem; súmula ou tema só entra depois de conferido na fonte.

## 4. Materiais

### Começar pelo edital e pelo aluno

O ponto de partida é o texto do item, a banca, o peso, as normas citadas pelo nome, o corte da legislação e o acervo que o aluno já tem, não uma busca genérica; o que ele já possui vem antes de qualquer recomendação. Antes de procurar:

1. Anote o texto exato do item, a banca, o cargo, o nível, o peso da matéria e as normas citadas (as leis que o edital nomeia viram materiais de legislação).
2. Leia a cláusula de corte e as regras de consulta, se a prova tiver consulta.
3. Pergunte, na primeira sessão, que cursos, livros e assinaturas ele já tem, e releia na memória o que ele já estudou.
4. Defina o recorte (artigos, subtemas) e a **função** do material: primeiro contato, aprofundamento ou correção de erro.

A cláusula de corte é do edital, não da banca (a tabela com exemplos está em [01](01-o-alvo.md) §8, e a mesma banca muda de um edital para outro). Não generalize "o padrão da banca": leia o edital que o aluno vai fazer e registre a cláusula na memória. Sem edital, vale o texto vigente, com a ressalva.

### A hierarquia das fontes

| Afirmação | Fonte |
|---|---|
| Lei, decreto, norma | o texto oficial (Planalto, LexML, Normas.leg.br, diário oficial, portal do órgão), na redação do corte do edital; estadual e municipal: assembleia, câmara, diário oficial; infralegal: o site do órgão (agência reguladora, Conselho Monetário e Banco Central, CFC e CPC) |
| Jurisprudência, súmula, tese | o site do tribunal, com o identificador completo |
| Explicação, doutrina | o material-base escolhido (livro, curso do aluno, manual oficial, curso aberto) |
| Estilo da cobrança | as provas anteriores da banca, com gabaritos e padrões de resposta |

Legislação estadual, municipal e infralegal e jurisprudência nunca se citam de memória: é onde o modelo de linguagem mais erra. O texto compilado do Planalto mantém as redações antigas riscadas (`<strike>`, `line-through`): descarte o riscado, leia as marcas "Redação dada pela...", "Revogado" e "Vigência encerrada" e cite a vigente. Na página da Lei 14.133, o art. 193, II traz em sequência a redação original, a da medida provisória ("vigência encerrada") e a vigente, dada pela LC 198/2023. Valores da lei podem ter sido atualizados por ato do Executivo (Lei 14.133, art. 182, IPCA-E): diga os dois números. O Planalto derruba a conexão de um cliente que não se apresenta como navegador ([`materiais.md`](../API/conteudo/materiais.md)). O intervalo entre a publicação no DOU e a atualização do texto compilado não foi medido: para alteração recente, confira o DOU.

**Sinais de material desatualizado**, sempre pelo corte do edital: a Lei 8.666/1993 como vigente com corte depois de 30/12/2023; sistema tributário sem a EC 132/2023 e a LC 214/2025 com corte posterior a elas. Com corte anterior à norma nova, o material "antigo" é o certo, e a norma nova entra como aviso. Desatualizado num ponto, o material pode ficar, com a correção na descrição; no núcleo, sai.

### Reconhecer um material bom

Material não se escolhe pelo primeiro resultado da busca nem pela fama: o agente examina. Um material bom passa nos cinco critérios que eliminam e ganha dos outros candidatos nos que ordenam *(regra operacional; os critérios de exatidão e de atualização são exigência do edital, os de didática vêm da pesquisa sobre aprender com texto e vídeo, [14](14-fundamentos.md) §4)*:

| Critério | Elimina quando | Como conferir |
|---|---|---|
| Legítimo | é PDF de curso pago em drive, rateio, cópia não autorizada | a origem: site do autor, da editora, do curso, do órgão |
| Certo | erra em uma das 2 ou 3 afirmações conferidas | escolha os pontos que a banca mais cobra no recorte e confira cada um na fonte primária |
| Atualizado | contradiz a norma vigente pelo corte do edital no núcleo do recorte | as datas, as leis citadas, os sinais de material desatualizado (acima) |
| Aderente | não cobre o recorte do edital, ou cobre com profundidade muito abaixo da banca | compare com o item do edital e com 5 a 10 questões da banca sobre o tópico: o material permite resolvê-las? |
| Acessível | o link não abre, exige o que o aluno não tem, ou o formato não funciona no aparelho dele | abra; confira o formato |

| Critério que ordena | Prefira |
|---|---|
| Foco | direto ao ponto, sem enrolação, com o recorte delimitável (minutos, páginas, artigos) |
| Estrutura | partes curtas com títulos, a regra separada das exceções, quadros de comparação |
| Exemplos e prática | exemplos resolvidos, casos, questões comentadas da banca no fim |
| Quem fez | professor ou autor que resolve questões da banca do edital, órgão público, universidade |
| Densidade certa para o aluno | mais explicado para o iniciante, mais enxuto para quem tem base |

Uma aula agradável não prova que se aprendeu (adiante, "Formato e velocidade"); o teste final de um material é o acerto do aluno na bateria e na primeira revisão ("Medir o material").

### A curadoria, por tópico

1. **Buscar** na ordem: a fonte primária; o material que o aluno já tem; o melhor material gratuito e legítimo (professor, universidade, escola de governo, órgão público); por último, a nota do agente.
2. **Examinar** 3 a 5 candidatos em 10 a 20 minutos *(regra operacional)* pelos critérios acima, parando no primeiro que passa nos que eliminam e vai bem nos que ordenam. Passou o tempo sem candidato aceitável: vale a nota do agente (adiante).
3. **Escolher um**, **delimitar o trecho** (os minutos, as páginas, os artigos; um vídeo de 3 horas sobre a lei inteira só entra com o recorte escrito) e **registrar**: o recorte no título; na descrição, o autor, o trecho, a função, a velocidade sugerida e a data da conferência. Até 3 materiais por bloco: a fonte primária, a explicação e, havendo motivo, uma alternativa.

Fontes abertas existem (Planalto, LexML, Normas.leg.br, os informativos comentados do Dizer o Direito, o eduCAPES, a Escola Virtual.Gov), mas existir não é ter qualidade: nenhum foi auditado quanto à aderência a edital, e a carga horária da Escola Virtual.Gov não foi encontrada (confira o curso antes de indicar). Páginas de pesquisa de jurisprudência do STF e do STJ recusaram o acesso do agente (HTTP 403, em 30/11/2026), embora o Informativo do STJ tenha aberto: o que não abriu não se cadastra; cite o julgado pelo identificador e diga que não abriu a página.

### Legal e responsável

- Só links legítimos. Lei e decisão judicial podem ser reproduzidas na íntegra *(exigência: Lei 9.610/1998, art. 8º, IV)*; a seleção e as notas de um vade mecum comercial são protegidas (art. 7º, XIII e § 2º). De obra protegida, a citação para estudo, com autor e origem, vale na medida justificada (art. 46, III); a lei não diz quanto é, e o limite do MentorIA é de 2 ou 3 frases por nota, só quando a redação importa *(regra operacional)*.
- O agente **pode** dar o link de fontes legítimas, explicar com as próprias palavras, indicar o material pago que o aluno já tem pelo título, aula e página e recomendar uma compra. **Não pode** reproduzir ou hospedar PDF, apostila ou vídeo de terceiros, transcrever conteúdo de curso para as notas nem copiar questões comentadas, esquemas, tabelas ou mapas mentais de cursinho.
- Nunca reproduzir, hospedar nem indicar PDF de curso pirateado, rateio ou pasta compartilhada (reproduzir e distribuir com lucro: reclusão de 2 a 4 anos, Código Penal, art. 184, § 1º). O risco de eliminação em investigação social, que um preparatório afirma, é relato de parte interessada, não conferido em edital. Material assim trazido pelo aluno: recuse em uma ou duas frases, sem sermão, e ofereça o caminho legal (a aula e as páginas do curso original, ou a lei no Planalto e uma aula aberta). Comprar é recomendação com motivo, custo estimado e alternativa gratuita; o agente não empurra pacote nem assinatura. Questões de provas antigas: [02](02-bancas-e-regras-da-prova.md) §7.

### Um material-base por matéria

Trocar de material custa tempo e, em boa parte, vira releitura *(relato e inferência; não há estudo controlado, e os aprovados divergem entre "um livro só" e "usei tudo")*. Uma fonte de explicação por matéria, de preferência o curso que o aluno já tem; sem curso, a melhor gratuita, depois de 15 a 30 minutos de teste (a "aula 0"). Troque só por gatilho: bateria ainda abaixo da faixa de descer de [07](07-questoes-e-erros.md) §4 (Certo/Errado abaixo de 65%, múltipla escolha abaixo de 50%) depois do material e do reforço dos erros *(regra operacional; ajuste ao formato e ao nível da seleção)*, aluno que não entendeu depois de tentar explicar, material desatualizado no núcleo, profundidade errada para a banca (material muito mais fundo que o cobrado, numa matéria periférica, custa tempo). Troque primeiro no tópico; a base da matéria só depois de 3 ou mais tópicos com o mesmo problema. Duas bases (introdutório e aprofundamento) se declaram na memória, com a função.

### Formato e velocidade

- O formato segue a tarefa, nunca um "estilo de aprendizagem" *(evidência forte contra: casar o ensino com o estilo rendeu g = 0,31, e só 26% das medidas mostraram a interação exigida)*: vídeo para cálculo, procedimento e o iniciante num tópico complexo; texto para lei, conteúdo denso e revisão; áudio só como complemento (o de lei seca não foi testado). Vídeo rende mais em habilidades que em conhecimento (g ≈ 0,44 contra 0,18) *(evidência moderada)*: como o concurso cobra sobretudo conhecimento declarativo, o ganho de trocar texto por vídeo é pequeno, salvo em cálculo, contabilidade e informática. Ler e ouvir empatam no geral, e a leitura ganha na compreensão inferencial *(evidência moderada; textos curtos)*. Quando a evidência não distingue, vale o formato que o aluno usa com mais constância.
- Velocidade do vídeo, ponto de partida **1,25x a 1,5x**; **1x a 1,25x** com conteúdo denso e termos novos, o iniciante, o professor que já fala rápido e a língua estrangeira; **até 2x** só na revisão ou com assunto conhecido; **nunca acima de 2x** *(evidência moderada)*. Até 1,5x o custo foi pequeno e em geral não significativo; a 2x a meta-análise estima cerca de 0,36 desvio-padrão (número não reconfirmado), e um estudo isolado descreve o custo até 2x como mínimo e a queda clara só acima disso. Duas vezes seguidas a 2x rendem o mesmo que uma a 1x; rever a 2x logo antes da prova ajudou. O tempo economizado vai para questões. Os estudos são de aulas curtas em inglês, sem pausar: ponto de partida, não limite.
- Trechos de vídeo de 5 a 25 minutos, com pergunta a cada 5 a 15 minutos de conteúdo denso *(regra operacional)*. A "atenção de 10 minutos" tem apoio fraco ou nenhum nas revisões que a examinaram; o que existe é a queda de engajamento em vídeo on-line (tempo mediano assistido de no máximo 6 minutos, qualquer que fosse a duração, num estudo de cursos abertos; engajamento não é aprendizagem) e o ganho de segmentar a aula (g ≈ 0,34) e de intercalar perguntas *(evidência moderada)*.
- **Aula agradável não prova aprendizado:** a aula fluente fez os alunos preverem que lembrariam mais (d = 1,03), sem diferença no que lembraram *(evidência moderada; vídeos de cerca de um minuto)*. O critério é o acerto, adiante.
- **A duração que o material declara ao app:** a do vídeo, a do YouTube (com recorte, os minutos vão na descrição); a do texto, o tempo de estudo do recorte pelas velocidades do [04](04-o-plano.md) §2 (lei seca densa de 40 a 70 palavras por minuto, partida 55), sem o fator de complexidade nem a bateria, que entram na conta do bloco: 2.400 palavras de lei, cerca de 44 minutos (de 34 a 60). Corrija pelo fator do aluno.

### Quando a nota do agente substitui o material

**Substitui** quando o tópico é estreito, a base é o texto oficial mais raciocínio, falta fonte gratuita boa no tempo de curadoria, o material do aluno está confuso ou desatualizado ali, ou o aluno precisa só do que mudou. **Complementa** quando a matéria é extensa e estruturada (contabilidade avançada, direito civil inteiro) ou a habilidade pede demonstração. Como escrever ([06](06-notas-de-revisao.md)): o objetivo em uma linha; os termos-chave; a explicação em passos curtos, no tom de conversa; 1 ou 2 exemplos resolvidos com os passos conferidos antes; o dispositivo literal com o link; 3 a 5 perguntas abertas de autoexplicação; as armadilhas da banca que o agente viu em provas; as fontes.

**Como tutor no chat:** dica antes da resposta, sem resolver a questão que o aluno tenta; soluções conferidas antes da sessão (a pesquisa sobre tutores de IA, com as taxas de erro em direito, está em [13](13-o-agente-como-mentor.md) §1). Quando o aluno pede "me explica X" sobre o que já estudou, peça 1 ou 2 frases do que lembra e complete: gerar rende mais que receber pronto (g ≈ 0,35) *(evidência moderada)*; no primeiro contato, a explicação vem antes. A nota do agente nunca é a fonte do artigo, do julgado ou do número.

### Medir o material

Pelo acerto da bateria e da primeira revisão, nunca pela sensação; uma conclusão sobre o formato que funciona para o aluno só depois de 3 ou mais blocos de cada *(regra operacional)*. Sem bateria (leitura curta), 2 ou 3 perguntas de recuperação no chat antes de dar o tópico por estudado. Guarde na memória a base de cada matéria, os materiais recusados e o porquê, os formatos que funcionaram, o fator de leitura e o acervo pago do aluno.

## 5. Cada tipo de conteúdo

Classifique o tópico pelo que a prova exige (reconhecer o literal, distinguir categorias, aplicar a um caso, calcular, interpretar texto, operar um programa, produzir texto ou fala); um tópico pode ter dois tipos: escolha o dominante e acrescente o secundário. O que muda no estudo, nas notas e nas questões *(evidência moderada nas linhas de cálculo e de discriminação; regra operacional e relato no resto)*:

| Conteúdo | Primeiro contato | Notas | Questões e revisão |
|---|---|---|---|
| Lei seca | ler o recorte literal com um propósito (o que a banca troca: prazos, competências, exceções, números) | o literal só do trecho que decide, as palavras decisivas, as trocas plausíveis em lacunas | Certo/Errado e alternativas com a palavra trocada; prazos e números em cartões, 3 acertos espaçados por item *(regra operacional)* |
| Jurisprudência, súmulas, teses | o enunciado da tese e o caso que a gerou | tribunal, número, data, a tese em uma linha, o artigo que interpreta, o status | itens que aplicam a tese a um caso ou a invertem; bloco de jurisprudência recente nos 30 a 45 dias antes da prova |
| Doutrina, administração, arquivologia | explicação com exemplos e contraexemplos; terminologia | conceito, requisitos, exceções, quadro comparativo entre institutos, modelos ou escolas | itens de aplicação e de distinção; intercalar institutos que se confundem |
| Português: gramática | a regra, 3 a 5 exemplos certos e errados, o teste prático | regra, exceções, as armadilhas da banca | 15 a 25 itens curtos por sessão, intercalados entre temas já vistos (crase com regência) |
| Português: interpretação | estratégia de leitura (comando primeiro, ideia central, relações entre partes) em textos da banca | poucas notas; os tipos de comando e os erros recorrentes do aluno | textos novos da banca com tempo, toda semana, a preparação inteira |
| Lógica, matemática, estatística, contabilidade, AFO | exemplos resolvidos (1 ou 2 por tipo), depois problemas para completar, depois inteiros | método, exemplo resolvido, armadilhas, fórmula com quando usar; esquemas de lançamento | problemas novos à mão e com tempo, intercalando tipos parecidos; retirar os exemplos quando o acerto sem ajuda chegar a 70–80% |
| Informática | conceito e uso; a versão de programa que o edital cita | quadros de atalhos e funções, só o que a banca cobra | questões da banca (o estilo varia muito) |
| Conhecimentos gerais, atualidades, conteúdo local | resumos dos últimos 6 a 12 meses; o município e o estado pelas fontes oficiais (prefeitura, governo, IBGE) | notas curtas, datadas, com a fonte | tempo limitado pelo teto do [01](01-o-alvo.md) §3 |
| Saúde e educação | a legislação do sistema (SUS, LDB e afins) como lei seca; a técnica como conceito e procedimento | protocolos em sequência, quadros, com a data da versão | casos clínicos ou pedagógicos curtos no estilo da banca |
| Língua estrangeira; ensino médio, vestibular e escola militar | textos da área com vocabulário recorrente; o ensino médio como cálculo, pelo programa do edital | vocabulário e falsos cognatos; caderno de erros por tipo | leitura com questões da banca e vocabulário em cartões; 20 a 40 problemas por tópico até o domínio *(regra operacional)* |
| Discursiva, peça, oral | ver [10](10-discursivas-e-outras-etapas.md) | esqueleto, termos, estrutura | escrita ou fala corrigida |

Faixas de tempo de domínio por tipo (semanas por matéria) não têm fonte: não prometa prazo; calibre pelo fator do aluno ([04](04-o-plano.md) §2, "Calibrar"). Para um tipo fora da tabela (direito eleitoral técnico, biblioteconomia, topografia), classifique pelo que a prova exige, aplique recuperação com correção e espaçamento (e, se for cálculo, exemplo resolvido e intercalação), busque a fonte oficial, registre a versão, faça 3 blocos, meça e guarde na memória o formato que funcionou.

### Lei e jurisprudência

1. **Versão e corte antes de ler** (§4): sem o riscado, pela cláusula do edital, com data e versão registradas no material. Nunca de memória.
2. **Leitura do recorte com propósito:** uma parte de 75 a 105 minutos comporta cerca de 1.800 a 3.100 palavras de lei (8 a 14 artigos de lei moderna) *(regra operacional; [04](04-o-plano.md) §2)*. Conte as palavras: artigos não medem tamanho.
3. **Recuperação logo depois**, com lacunas em vez de releitura ("o prazo é de ___ dias"); depois, a bateria no formato da banca (Certo/Errado com a palavra trocada, alternativas competitivas), com o artigo no comentário de cada item.
4. **Prazos, números e listas ordenadas viram cartões**; sigla ou mnemônico só para lista curta e ordenada (requisitos, fases), não para conteúdo conceitual.
5. **Meça a proporção de letra da lei antes de calibrar:** os "60% a 80% das questões são letra da lei" e os "10 artigos valem metade da prova" dos cursinhos não têm fonte. Conte, no banco de questões da banca-alvo, quantas questões do tópico são de letra e quantas de hipótese; a frequência de artigos orienta prioridade e não prevê a prova. Aluno que só relê e deixa as questões para a véspera repete o padrão dos estudantes de direito que se saíram pior *(evidência fraca: correlacional, nos Estados Unidos)*: antecipe a primeira bateria para o mesmo dia ou o seguinte.
6. **Certo/Errado com desconto** (PF 2025, −1,00 por erro): ensine a regra de decisão, marcar quando a confiança passa de 50% ([02](02-bancas-e-regras-da-prova.md) §3).

**Códigos e leis extensas** (CF, CPC, CC, CLT) vão em três camadas *(regra operacional)*: o mapa (uma sessão de índice); o núcleo (os artigos do edital e os que a banca cobrou em provas recentes do cargo); o resto, por questão (errou, vai ao artigo). A Constituição tem uns 65 mil palavras no corpo permanente: a 55 por minuto, só a primeira passada leva uns 20 horas, razão de não "ler tudo e decorar" (conta do [04](04-o-plano.md) §2). Reserve cerca de 60% do tempo de lei para o mapa e o núcleo.

**Jurisprudência:** bloco próprio, depois da lei que a tese interpreta; escolha os informativos do ramo do edital em vez de resumir todos; se o edital fixa o corte, ele manda. A nota de cada tese traz tribunal, tipo e número, data, a tese em uma linha, o artigo, o caso e o contraste com a leitura intuitiva, se é de recurso repetitivo ou repercussão geral e o status (cancelada ou superada, quando for). A unidade de tempo é o julgado: ementa e tese, não o inteiro teor. O Informativo do STJ já traz Processo, Ramo, Tema, "Destaque" em teses e "Informações do Inteiro Teor": serve de molde. O método é relato e tradição.

### Cálculo, saúde e raciocínio

Monte a lista de tipos de problema do edital e das provas da banca e meça por tipo (reconhecer o tipo é o que a prova mede, *evidência fraca para concurso*). Antes das fórmulas, o aluno diz o que cada símbolo é. Classifique o erro em conceitual, aritmético ou de unidade; num estudo com 52 estudantes de enfermagem, os erros de dosagem foram 36% por não saber montar a equação, 39% por não saber operá-la e 25% por conta simples (a categoria "unidade" é acréscimo do método), e 63,5% negaram dificuldade *(evidência fraca)*: meça, não aceite "eu sei". Em dosagem, ensine a autoverificação (cabe no frasco?). Não há método de dosagem validado (uma revisão de 20 estudos, 3 aleatorizados): trate o desenho como hipótese e, se o erro conceitual não cai em 3 semanas, troque a explicação, não só o volume. Em lógica, negação tomada por contrária, "e" trocado por "ou" na negação e condicional invertido entram na fila de re-teste.

### Outros tipos

- **Doutrina e conceitos:** o quadro comparativo vem depois de o aluno estudar cada instituto, e ele aponta as semelhanças antes de ler as diferenças *(evidência moderada em laboratório; em direito e administração, extrapolação)*; duas perguntas de "por quê" por bloco; se o edital cita autor ou obra (gramáticos, por exemplo), o nome entra na nota e na bateria.
- **Interpretação:** não há técnica bem estabelecida para adultos *(evidência fraca)*; ensine a rotina (comando, ideia central, relações, voltar ao trecho), 1 a 2 textos por dia ou 3 a 5 por semana, sempre novos e com o tempo da banca, e classifique o erro (comando, vocabulário, inferência além ou abaixo do texto, coesão, generalização). Ensinar gramática não melhora a redação (g ≈ −0,32 em escolares), mas a regra recuperada ajuda no item.
- **Informática:** a versão exata do edital (Windows 10 ou 11, Office 365 ou LibreOffice, navegador); "versão atualizada" pede a data da conferência; se ele cita versão antiga, estude a que cita e avise que a tela de hoje pode diferir. Programa se estuda usando-o, com tarefas curtas e novas a cada volta.
- **Contabilidade, AFO e finanças públicas:** lançamentos e demonstrações à mão com exemplo resolvido; as normas e pronunciamentos como lei seca de conceitos; o ciclo orçamentário em quadro. O relato de um aprovado que estudou Contabilidade "só com exercícios" é de banca que repetia questões, em 2005–2006: confira se a banca do aluno repete.
- **Língua estrangeira:** cartões de 10 a 15 minutos por dia *(regra operacional)*, sem retirar a palavra depois do primeiro acerto (cerca de 80% lembrados contra 33% a 36%, em pares suaíli-inglês, uma semana depois) *(evidência moderada)*; leitura de 2 a 3 textos curtos por semana, e as palavras desconhecidas viram cartões. O edital diz o idioma e o tipo de prova.
- **Atualidades e conteúdo local:** ficha de 1 a 2 páginas, cada fato com fonte (IBGE, prefeitura, Lei Orgânica, governo do estado); sem fonte verificável, o agente diz que não achou e não inventa. Data o dado: população e PIB mudam.
- **Saúde, legislação e protocolos:** a legislação do SUS como lei seca, com o corte; protocolo em sequência numerada, com fonte e data da versão; portarias mudam, confira a vigente. **Educação:** a BNCC é longa; a nota traz o recorte que o edital cita, e o PDF oficial é a fonte (a página não abriu para o agente).

**Intercalar ou não.** (1) Tipos de problema ou categorias que se confundem (negação e contrária; porcentagem, regra de três e juros; anulação e revogação), já estudados em bloco com 70% ou mais de acerto no tipo isolado: intercale na bateria e na revisão (g ≈ 0,42; 61% contra 38% em 54 turmas, um mês depois) *(evidência moderada; dados de escolares, com um estudo de física em graduação em que o intercalado rendeu mais no teste surpresa e não diferiu nas provas oficiais)*. (2) Palavras, vocabulário, artigos de uma mesma lei, texto expositivo: não intercale no começo (para palavras o bloco foi melhor, g ≈ −0,39). (3) Abaixo de 50% no tipo isolado: volte ao exemplo resolvido; o aluno mais fraco precisa de mais prática em bloco antes. (4) Avise que o acerto da bateria intercalada cai e meça pelo teste atrasado. O ciclo de matérias do dia não substitui a intercalação dentro da matéria.

## 6. Depois do bloco

- Marque o tópico ou a parte como estudado quando o aluno terminar o bloco (só o agente marca: `topico marcar CHAVE --parte 2 --de 5`); estudado diz que o aluno passou pelo conteúdo, e o domínio se mede à parte ([08](08-revisoes.md) §4). Bloco deixado pela metade: marque só o que foi feito.
- Os erros da bateria entram na fila de re-teste ([07](07-questoes-e-erros.md) §6) e, se for o caso, na seção de dificuldades da nota ([06](06-notas-de-revisao.md) §5); ajuste a próxima revisão pelo resultado ([08](08-revisoes.md) §3) e registre na memória o material, o formato e o fator de leitura.
- Compare o tempo real do bloco com o estimado e atualize a velocidade por tipo de material ([04](04-o-plano.md) §2, "Calibrar"), descartando o bloco interrompido ou saltado.
- Material que não serviu vai para a memória com o motivo; o gatilho de troca (§4) é avaliado, não decidido pela sensação.

## 7. Casos de borda e o que dizer ao aluno

- **Nenhum material bom no tempo de curadoria:** nota do agente com fonte primária conferida e exemplos resolvidos (§4). Diga: "não achei uma aula gratuita boa deste recorte; escrevi uma nota curta, com o artigo ao lado".
- **O aluno só tem o PDF do curso dele:** use-o como base, indicado por título, aula e página, e complemente com a fonte primária; não o recorte nem o reproduza na nota.
- **O link da fonte oficial não abre para o agente:** cite o identificador, diga que não abriu a página e peça ao aluno que confira na pesquisa do próprio tribunal; não cadastre.
- **Bateria abaixo da faixa:** o tópico volta à teoria (§3); diga o que errou e o plano do dia seguinte, sem tom de reprovação.

## Adaptar

- **Aluno com pouco tempo no dia:** mantenha a recuperação e encurte a exposição; nunca o contrário. Com a prova a menos de 3 semanas, o pacote mínimo ([04](04-o-plano.md) §3). **Aluno que não fez o dia anterior:** não empilhe; prepare o dia como planejado e trate o atraso pelo [12](12-replanejamento-e-reta-final.md) §2.
- **Pré-edital:** o material segue o último edital; nas notas e nos materiais de lei, a ressalva de conferir quando o edital sair; ao sair, reaudite em até 2 semanas as normas citadas *(regra operacional)*. **Sem edital:** o programa de referência declarado (a ementa de uma disciplina, o de uma certificação) faz as vezes do edital, com os mesmos critérios de qualidade e de legalidade.
- **Nível médio e técnico:** mais fato e procedimento simples, exposição curta, cartões. **Superior:** mais aplicação e distinção. **Seleção sem direito (exatas, saúde, TI):** vídeo e exemplos resolvidos pesam mais; a unidade é o tipo de problema ou o item; normas técnicas pagas, indicar e não reproduzir.
- **Esfera e área:** *estadual, municipal, legislativo*: a fonte primária muda (constituição estadual, lei orgânica, estatuto dos servidores, regimento interno), os portais locais são instáveis e o diário oficial é melhor. *Fiscal e controle*: contabilidade, auditoria e finanças públicas com exemplos resolvidos e normas contábeis oficiais; atenção à EC 132/2023 e à LC 214/2025 conforme o corte. *Tribunais, MP e procuradorias*: lei seca do recorte, jurisprudência dentro do corte e uma base doutrinária. *Policial e militar*: legislação penal e especial e questões da banca (o TAF segue as tabelas do edital e a preparação física é com profissional; a bibliografia que o edital de escola militar fixa não foi verificada). *Bancária e agências reguladoras*: normas do regulador, que mudam muito; date o material. *Saúde e educação*: as leis do sistema, os protocolos oficiais e a bibliografia do edital (livro pago: indicar, não reproduzir).
- **Com discursiva, oral, TAF ou títulos:** as curtas na teoria do dia; recordação escrita ou falada desde o começo; na oral, a produção bibliográfica dos examinadores *(relato de cursinho)*.
- **OAB, 1ª fase:** 80 questões de quatro alternativas, sem consulta, aprovação com 50% (40 pontos); ao menos 15% de Estatuto, Código de Ética, Direitos Humanos e Filosofia do Direito; jurisprudência pacificada cobrada; a legislação posterior ao edital não é cobrada. **2ª fase:** o material inclui o manuseio da legislação permitida (só legislação, súmulas, enunciados, orientações e precedentes normativos, sem anotação ou comentário, em publicação de editora, sem atualizar à mão; código comentado, informativo, doutrina, acórdão e marcação que estruture roteiro de peça anulam a prova e eliminam; marca-texto e traço simples, clipes, separadores com simples remissão impressa e índices remissivos que não estruturem peça são permitidos): treine com o mesmo vade mecum *(exigência do 47º Exame; confira cada edição)*.

## No MentorIA

- **Itens:** materiais (o app aceita até 6 por bloco, na ordem em que o bloco os mostra; o método usa até 3, §4), baterias (até 6; a primeira por fazer ganha o botão cheio) e discursivas são itens; o bloco conclui sozinho quando todos terminam. A nota do bloco (1.500 caracteres) diz por que este bloco hoje, 2 a 4 pontos de atenção e o que fazer depois. Ligue cada conteúdo ao **item mais estreito** que ele cobre; o bloco sem conteúdo aparece "Aguardando preparação", e o pedido de preparar vem pelo chat com a origem `sugestao`.
- **Pré-teste e recordação livre:** o pré-teste é uma bateria curta, a primeira da lista `baterias`, com "Pré-teste" no título (o app não tem bateria diagnóstica fora da conta: separe-a nas análises pelo título). A recordação livre não é item: peça na nota do bloco; para medir, uma caixa do dono, no máximo uma por bloco e raramente.
- **Nota do agente como material:** as notas de revisão só aparecem sozinhas nos blocos de revisão, e o tipo `base` é escrito depois do primeiro estudo. No primeiro contato, ponha o essencial na nota do bloco e deixe a nota completa ligada ao tópico, para a revisão (ligar uma nota a um bloco de teoria é decisão de produto).
- **Materiais:** descrição de até 300 caracteres (a tela mostra cerca de 140: autor e recorte primeiro); antes do dia do bloco, reconfira os vídeos (`v_material` marca `indisponivel`; `v_material_topico` lista os tópicos sem material). A duração do vídeo é a inteira, não a do recorte, e a soma do bloco mostra o vídeo inteiro (um campo de trecho resolveria); o recorte vai na descrição. Em PDF, legislação e texto, a duração é o tempo estimado do trecho que o bloco pede. Link que o agente não abriu não se cadastra; arquivo local, só a pedido do dono (um caminho `/home/...` não abre no Windows). As conferências estão em [`materiais.md`](../API/conteudo/materiais.md).
- **Estudado:** quem marca o tópico (ou a parte) estudado é o agente (`topico marcar`); o Edital do app só mostra.

## Erros comuns

- Entregar o tópico inteiro como uma leitura longa sem nenhuma pergunta.
- Três materiais diferentes sobre a mesma coisa "para garantir".
- Bateria sem correção comentada.
- Citar lei de memória, ou uma versão posterior ao corte do edital, ou copiar o Planalto sem tirar o texto riscado; citar jurisprudência sem identificador.
- Generalizar a cláusula de corte de um edital para a banca inteira.
- Escolher vídeo ou texto pelo "estilo" do aluno; trocar de material sem olhar o acerto.
- Pré-teste com as questões da bateria, contado no desempenho do tópico.
- Explicação sempre pronta no chat; marcar o tópico estudado antes de o bloco terminar.
- Aula a 2x ou mais sem pausa para recuperar, ou duas vezes seguidas a 2x como se fosse estudo.

## Base

Pré-teste, recuperação, autoexplicação, exemplos resolvidos, intercalação e multimídia: [14](14-fundamentos.md). Pré-teste: St. Hilaire et al. 2024; Pan e Carpenter 2023. Perguntas durante a aula: Szpunar et al. 2013. Estilos de aprendizagem: Pashler et al. 2008; Clinton-Lisell e Litzinger 2024. Vídeo: Noetel et al. 2021. Velocidade de vídeo: Tharumalingam et al. 2025 (o número de 2x não foi reconfirmado) e Murphy et al. 2022. Engajamento: Guo et al. 2014. Exemplos resolvidos: Barbieri et al. 2023 (só o resumo foi lido). Intercalação: Brunmair e Richter 2019; Rohrer et al. 2020; Samani e Pan 2021. Tutor de IA: Kestin et al. 2025; Bastani et al. 2025; Dahl et al. 2024; Magesh et al. 2025. Direito autoral: Lei 9.610/1998; Código Penal, art. 184. Estudantes de direito: Cooper e Gurung 2018 (correlacional). Fontes em [15](15-fontes.md#preparar-o-dia).
