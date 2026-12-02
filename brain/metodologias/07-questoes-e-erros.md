# 07 — Questões e erros

Questões são o instrumento principal de fixação e de medida. Responder questões sobre o que se estudou retém mais que reestudar: g ≈ 0,50 em 222 estudos de sala de aula (0,33 contra releitura, 0,61 contra nenhuma atividade) *(evidência forte)*. Mas questão não é a fonte do conteúdo, nem cobre o programa sozinha. Este documento cobre a origem das questões, a validação, a escrita, a montagem das baterias, a resolução, a correção, o que fazer com cada erro e como ler os resultados. O ciclo: origem (§1), validação (§2), bateria (§4), resolução e correção (§5), classificação do erro e fila de re-teste (§6), leitura dos números (§7).

**O que sustenta o desenho** ([14](14-fundamentos.md)):

- Contra outras estratégias elaborativas (mapa conceitual, resumo, anotação) a vantagem média quase some (g ≈ 0,10, não significativo), embora experimentos isolados deem vantagem à recuperação *(evidência moderada; controvérsia aberta)*.
- A correção é o que faz a questão render (g ≈ 0,54 com correção, 0,37 sem, em sala de aula; comparação entre estudos) *(evidência forte)*. A múltipla escolha sem estudo prévio e sem correção pode fixar a alternativa errada: uma semana depois, mais alternativas erradas lembradas (0,32) que respostas certas (0,18) *(evidência moderada)*.
- O ganho se concentra no que foi perguntado (§8) *(evidência forte)*.
- Espaçar importa muito (g ≈ 0,74 já corrigido pelo viés de publicação) e o formato do intervalo, crescente ou uniforme, quase nada (g ≈ 0,03) *(evidência forte)*.
- Fora do laboratório os efeitos são menores: g ≈ 0,37 em escolas reais (6 a 18 anos) e g ≈ 0,31, não significativo, em educação continuada de adultos (6 efeitos) *(evidência moderada)*.

Não há estudo com candidatos a concurso brasileiro: as faixas daqui são ponto de partida, ajustadas pelos dados do aluno.

**Quando usar:** ao preparar um bloco ([05](05-preparar-o-dia.md)); ao escrever ou adaptar questões; ao analisar os erros de uma bateria. **Para gravar:** [`../API/conteudo/questoes.md`](../API/conteudo/questoes.md).

## 1. De onde vêm as questões

**A cascata.** Para cada tópico que precisa de questões, o agente desce esta lista e só passa ao degrau seguinte quando o anterior não basta, em número, em cobertura do tópico ou em dificuldade *(regra operacional; a ordem segue a evidência de que treinar no formato e no estilo da prova acrescenta, [02](02-bancas-e-regras-da-prova.md) §4)*:

1. **Mesma banca, mesmo cargo** (o mesmo órgão, ou o cargo mais próximo: a mesma carreira e o mesmo nível). É a melhor amostra do que vai cair e de como cai. `real`.
2. **Mesma banca, mesmo tópico, outros cargos**, de nível igual ou superior e com dificuldade semelhante ou maior que a da prova-alvo. `real`.
3. **Outras bancas de peso equivalente, mesmo tópico, dificuldade igual ou maior.** Primeiro as de mesmo formato e penalidade, depois as de estilo próximo; as grandes bancas nacionais servem a uma prova regional, nunca o contrário. Diga ao aluno que o estilo é de outra banca. `real`.
4. **Oficiais adaptadas:** uma `real` cuja norma mudou ou que precisa de outro formato (múltipla escolha convertida em itens Certo/Errado), com a prova original e o que mudou em `fonte`. `adaptada`.
5. **Escritas pelo agente**, quando nada acima serve (tópico novo, lei recente, conteúdo local, pré-edital, banca pequena) ou para variantes de re-teste e pares de contraste: no formato, no comando, no tamanho e nas armadilhas legítimas da banca-alvo, no nível de dificuldade dela ou acima. Aqui o rigor é máximo, porque não há banca por trás da questão: a validação inteira do §2 (fonte primária aberta, resolução às cegas, conta refeita, cada alternativa conferida) e, na dúvida, a questão não entra. **Ensinar errado é o pior erro do método.** Nunca levam banca, ano, órgão, cargo, prova, número nem fonte (o importador recusa), para ninguém tomá-las por prova real; a base normativa vai na explicação; ficam fora da previsão de nota. `gerada`.
6. **As que o aluno trouxer:** conferidas antes de entrar nas contas, como qualquer outra. `usuario`.

As oficiais vêm do caderno oficial (o site da banca ou o arquivo que guarda o PDF original), com o gabarito **definitivo**, não o preliminar: é ele que vale na prova *(exigência)*. `real` leva banca, ano e órgão de uma prova conferida (e cargo, prova e número quando souber); a que o agente não conseguiu conferir é `candidata`.

**A dificuldade, sempre para cima.** "Semelhante ou maior" se julga pelo nível do cargo e da prova de origem, pelo acerto das questões na plataforma ou na banca quando houver, e pelo campo de dificuldade estimada. Treinar abaixo do nível da prova engana o aluno sobre o próprio preparo. A exceção é a faixa da bateria (§4): com acerto muito abaixo da faixa, desce-se por um tempo, primeiro com questões mais fáceis da própria banca, e sobe-se de novo assim que o acerto volta.

A mistura de questões da banca por fase (30% a 50% na base, 70% a 90% nas últimas 6 a 8 semanas) está em [02](02-bancas-e-regras-da-prova.md) §4.

**Recência.** Prefira os últimos 3 a 5 anos da banca pelo estilo; o corte de "só 2 anos" é tradição *(relato)*. Banca que mudou de estilo (relatos dão a FCC cobrando mais jurisprudência e caso a partir de
2022) pesa as provas dos últimos 2 a 3 anos *(relato)*. O critério é a vigência da norma e do estilo: Português, raciocínio lógico e o núcleo estável de muitas matérias envelhecem devagar; licitações e improbidade, de uma vez. Descarte questão por estar errada, desatualizada, ambígua ou fora do edital, não por ser fácil ou antiga.

**O que não entra:** questões, comentários e estatísticas copiados de plataformas pagas (os termos proíbem e o comentário é obra protegida; [02](02-bancas-e-regras-da-prova.md) §7); `real` em arquivo público ou exemplo de teste (use `gerada`); texto de terceiros (crônica, poema, notícia) além do trecho necessário, sem autor e origem no texto-base; duplicata, com outras palavras (confira `v_questao`). O aluno que assina uma plataforma resolve lá: o agente lê os números que ele mostrar, sem copiar nada.

**Anulada, alterada, falha.** A `real` anulada entra como `anulada`, fora das contas, e a justificativa da banca é lição: mostra como ela raciocina (os critérios de anulação de cada banca estão em [02](02-bancas-e-regras-da-prova.md) §7). Questão oficial também tem defeito: em provas de uma escola médica, de 36% a 65% dos itens tinham falhas de redação, e em provas de enfermagem de Hong Kong, 47,3% *(evidência moderada; nenhum dado sobre bancas brasileiras)*. Confira a fonte também na `real` (§2). A FCC, por exemplo, não fornece cadernos e deixa as questões no site só até o fim do prazo de recurso (TRT-4, 2022) *(exigência)*: sem o caderno guardado, o que o aluno trouxer é `usuario`, e o resto, `gerada`.

### Norma que mudou

O corte da legislação é do edital *(exigência; a tabela de cláusulas está em [01](01-o-alvo.md) §8)*: copie a cláusula na ficha. Toda questão normativa é conferida no texto vigente por esse corte antes de ser validada. Se o corte é a data do edital, uma lei revogada depois dela pode continuar valendo para aquela prova: leia a cláusula antes de descartar a questão *(regra operacional)*.

Lei nova afeta questões antigas (a Lei 8.666/1993 revogada em 30/12/2023; a improbidade só com dolo desde a Lei 14.230/2021): a afetada vira `adaptada` (mantenha caso e estilo, troque o que mudou, recalcule gabarito e explicações, diga a mudança em `fonte`), fica `suspensa` enquanto não se adapta, ou dá lugar a outra, se a mudança desfaz o sentido. Quando sai lei, regimento ou protocolo relevante, `suspensa` as afetadas do acervo até revisá-las *(regra operacional)*. Vale fora do direito (protocolo clínico, norma contábil ou técnica, currículo oficial): registre a edição conferida. Conteúdo local de estados e municípios quase não está em plataformas: a questão sai `gerada`, da fonte oficial.

## 2. Validar o que entra

Uma questão errada custa caro: o aluno estuda o erro. A conferência é do agente, e um modelo de linguagem dizer que a questão está certa não é validação. Itens escritos por modelos passam na maioria dos critérios, mas uma fração não:

- GPT-4 em programação: 81,7% passaram em tudo e 4,9% tinham mais de uma resposta certa (humanas, 1,1%);
- ChatGPT-3.5 em medicina, a partir de texto dos autores: 32% corretas e com explicação, 25% com resposta errada ou enganosa, 43% precisando de modificação substancial (as categorias se sobrepõem);
- em oito estudos de 2023 sobre exames médicos, todos tinham itens impróprios *(evidência fraca a moderada: estudos pequenos, fora do direito, modelos de 2023 e 2024)*.

Em direito os modelos erram muito mais, também com busca em base ([13](13-o-agente-como-mentor.md) §1 traz as taxas; nenhum estudo com direito brasileiro). E detectam mal os defeitos: em 200 questões de estudantes, regras automáticas acharam 91% das falhas apontadas por humanos e o GPT-4, 79% (para itens gerados, inferência). Espere de 5% a 20% de defeito antes da validação, mais em direito e em matéria nova *(regra operacional; 18,3% no estudo de programação; o resto é inferência)*, e meça menos de 2% de geradas `suspensas` depois *(regra operacional)*. **Lote novo de uma matéria:** valide 10 primeiro; se mais de 2 forem `suspensas`, o problema é o processo (fonte fora do prompt, item grande demais), não só as questões.

Conferências, da mais fraca à mais forte (fonte primária e conta refeita pesam mais que a resolução às cegas, porque o mesmo modelo que escreveu pode errar igual):

1. **Checagem mecânica**, por regra: o número de alternativas da banca; uma só certa, nunca a mais longa ou mais detalhada; posições variadas no lote; sem "todas" nem "nenhuma das anteriores"; "sempre" e "nunca" só se a fonte os usa e também nos itens verdadeiros; negação do comando destacada; teste "cubra as opções" (o enunciado sozinho forma uma pergunta respondível); no lote de Certo/Errado, de 40% a 60% de itens certos.
2. **Resolução às cegas** em contexto novo, justificando cada alternativa pela fonte citada. Divergiu do gabarito, ou duas são defensáveis: reescreva ou `suspensa`. Na `real`, o modelo pode "acertar" por ter visto a prova no treino (um estudo com o ENEM achou acerto menor na prova nova que nas antigas) *(evidência fraca; inferência)*: a conferência da `real` é o gabarito definitivo e a fonte da norma.
3. **Fonte primária e vigência**, com a data (compilação do Planalto, súmula ou tese no site do tribunal, protocolo no site do órgão) e a atualidade: houve alteração depois da data da fonte? Contas refeitas por outro caminho (conta inversa, estimativa, unidade).

**O que a conferência exige, por tipo** *(regra operacional; além da mecânica e da resolução às cegas)*:

| Tipo | Confira |
|---|---|
| Lei seca | texto compilado na data, pelo corte do edital; artigo, parágrafo e inciso citados |
| Jurisprudência | tribunal, súmula ou tema, data; no Cebraspe, publicada até 30 dias antes da prova; se foi superada |
| Cálculo e lógica | refeito por dois caminhos (conta inversa, tabela-verdade, estimativa); unidade e arredondamento pedido |
| Protocolo, norma contábil ou técnica | edição vigente no site do órgão, com a data |
| Português | regra apoiada em fonte registrada; se depende de polêmica entre gramáticos, reescreva o item |
| Interpretação de texto | gabarito preso a uma passagem citada; texto-base com autor e origem |

**Revisão pelo uso.** Volta para conferência a questão que o aluno contesta, a que ele erra com certeza sem que a explicação convença na releitura e a marcada para revisão sem erro aparente. Se ele tem razão, `suspensa` na hora (ou corrija e reimporte com `motivo_versao`) e diga que o erro não era dele. Na `real`, o gabarito definitivo da banca vale na prova *(exigência)*: não o "corrija"; se há erro ou dúvida séria, `suspensa` ou `adaptada`, com o motivo.

Registre em `validacao` como conferiu e em `validada_em` quando: "<artigo> da <lei> no Planalto, compilado em <data>; resolvida às cegas"; "conta refeita por substituição, unidade conferida"; "protocolo <nome>, edição <ano>, site do órgão, <data>".

## 3. Escrever boas questões

**A especificação vem antes do texto.** Fixe, para cada questão: o item do edital (a folha); o objetivo (lembrar, compreender, aplicar); o formato da banca (Certo/Errado, múltipla escolha de 4 ou 5); a fonte (artigo, súmula, tese, norma, com a data); a confusão testada (o que o aluno troca com o quê); a dificuldade estimada com honestidade. Os distratores vêm primeiro dos erros reais do aluno (o banco os tem: a alternativa que ele marcou, em `v_tentativa`, é o distrator que funciona para ele), depois das confusões clássicas do tópico; os modelos antecipam mal os erros reais *(evidência fraca)*. Gere em quantidade só onde falta questão oficial boa; no resto, variantes e pares de contraste. Imite o formato, o comando e a armadilha legítima da banca (a palavra trocada no texto legal, a exceção omitida), nunca a ambiguidade que gera anulação.

Regras de redação *(consenso de especialistas, com dados parciais: Haladyna, Downing e Rodriguez, com 31 diretrizes; INEP; NBME)*: um conceito por questão, no estilo da banca; enunciado com o problema inteiro; alternativas paralelas e de tamanho parecido, sem pista gramatical nem palavra do enunciado repetida no certo; nada de "todas as anteriores", dupla negação ou pegadinha de redação; "exceto" e "incorreta" só se a banca os usa com frequência, destacados; gabarito inquestionável e justificativa para cada alternativa.

**Poucos distratores funcionam:** em 514 questões de 4 alternativas de provas de enfermagem de um curso em Hong Kong, só 52,2% dos distratores foram escolhidos por 5% ou mais e só 13,8% das questões tinham três que funcionaram *(evidência moderada)*; uma meta-análise de 80 anos conclui que três opções são o ótimo *(só o resumo foi visto)*; que a qualidade do distrator pesa mais que o número é inferência. Siga o número de alternativas da banca, mas, sem quatro distratores plausíveis, prefira alternativas homogêneas e próximas a absurdos *(regra operacional)*. Alternativas plausíveis ensinam também o conteúdo das erradas, o que a pergunta aberta não faz *(evidência moderada; um laboratório)*.

**Formatos de banca que não são o item simples** *(regra operacional)*:

- **Afirmativas I, II e III e sequências de V e F** (IBFC, IDECAN, Fundatec): escreva e valide cada afirmativa como um item Certo/Errado; só depois monte as combinações e confira que uma única é a certa.
- **"Incorreta" e "exceto"**: três verdadeiras e uma falsa, com a falsa trocando um elemento que importa; confira que o aluno que sabe a regra não acerta por eliminação de pista.
- **Caso longo** (FGV): o enunciado carrega os dados; as alternativas ficam curtas e próximas; mede-se leitura com cronômetro.
- **Texto-base**: itens do mesmo texto ficam juntos; cada um se responde pelo texto, sem conhecimento de fora, salvo se a banca faz assim.

**Certo/Errado gerado.** Uma proposição, verdadeira ou falsa sem gradação; o item falso troca um único elemento que importa (prazo, competência, exceção, requisito, sujeito) por um concorrente plausível, não uma palavra irrelevante; sem "geralmente" ou "pode" fora da fonte; absolutos também nos verdadeiros; jurisprudência com tribunal e data; divergência doutrinária só se a banca adota uma posição conhecida, citada; a explicação diz "seria certo se...". O item com cláusula competitiva ("o instituto X, e não o Y, exige...") fixa o testado e o vizinho *(evidência moderada; passagens curtas)*. A NBME recomenda evitar itens verdadeiro/falso (revisores os reescrevem ou descartam mais e eles cobram fatos isolados), mas o "verdadeiro/falso" dela é o de marcar todas as verdadeiras, não o item único do Cebraspe: a transferência é por analogia. Onde a banca é Certo/Errado o formato é obrigatório, e a validação do §2 deve ser mais rígida. Para compreensão de texto, um estudo achou a múltipla escolha melhor que o Certo/Errado *(evidência fraca a moderada; quatro experimentos, passagens curtas)*: onde o formato é livre (sem edital), prefira a múltipla escolha nesse caso. Converter múltipla escolha em Certo/Errado: cada alternativa vira um item com justificativa, menos as comparativas ("a mais adequada") *(regra operacional)*. **Cálculo:** dados suficientes e unidade; resolva por dois caminhos; as variantes trocam os números, não o método.

## 4. A bateria

**Tempo, não número.** O custo varia muito com o formato *(regra operacional; resolver mais corrigir, a partir do ritmo dos editais)*:

| Formato | Resolver | Corrigir | Itens por hora |
|---|---|---|---|
| Certo/Errado | 1,5 a 2 min | 1 a 1,5 min | 17 a 24 |
| Múltipla escolha curta | 1,5 a 2,5 min | 1 a 2 min | 13 a 24 |
| Múltipla escolha longa (casos, textos) | 3 a 3,5 min | 1,5 a 3 min | 9 a 13 |

"30 a 50 questões por dia" circula sem fonte primária encontrada: vai de 1h15 de Certo/Errado a 5h30 de múltipla escolha longa, plausível para 5 horas de estudo numa banca de Certo/Errado e inviável para 2 a 3 horas numa de enunciados longos. O número diário nunca é meta; depois de 2 a 3 semanas, recalibre com `v_tentativa.segundos`. **Fração do estudo em questões com correção** *(regra operacional; os aprovados relatam de 10 mil a 60 mil questões, com viés de sobrevivência)*: de 30% a 45% na base, de 45% a 65% na consolidação, de 60% a 80% nas últimas 4 a 8 semanas, simulados incluídos. As baterias de revisão e de re-teste contam aqui e no orçamento de [08](08-revisoes.md) §5: não some os dois. Esta fração soma tudo o que é questão com correção; as fatias por fase de [04](04-o-plano.md) §5 separam "Questões" de "Revisão" (blocos de nota e de recuperação) e de "Simulados".

**Montar a bateria do dia:**

1. Parta do tempo do bloco ([04](04-o-plano.md) §2) e converta em itens pela tabela.
2. Distribua *(regra operacional)*: de 60% a 70% no tópico do dia, com itens de contraste com os vizinhos; de 20% a 30% de tópicos de 1 a 6 semanas atrás (peso e pior desempenho primeiro); de 10% a 15% de re-testes, com variante. Dia sem teoria nova: tudo espaçado e misto.
3. Tópico novo, na mesma sessão: de 10 a 20 itens de Certo/Errado ou de 6 a 12 de múltipla escolha ([05](05-preparar-o-dia.md) §3); o grosso volta de 1 a 3 dias depois, com variantes ([08](08-revisoes.md) §3). Abaixo de 8 itens o acerto não informa (§7). Não repita questão dos últimos 7 dias, salvo re-teste.
4. Ordem: o simulado segue a ordem da prova. Nas outras baterias, embaralhe os tópicos (reproduz a prova), com os itens do mesmo texto-base juntos, e ponha em sequência imediata os pares que se confundem (prescrição e decadência; anulação e revogação; taxa e contribuição de melhoria; depreciação e exaustão; sensibilidade e especificidade; avaliação diagnóstica e formativa). O ganho medido de misturar vem desse contraste: g ≈ 0,42 em categorias parecidas já estudadas, 0,73 com os itens em sucessão imediata e 0,22 com espaço entre eles; não ajuda com texto expositivo novo e atrapalha com vocabulário *(evidência moderada)*. Alternar matérias ao longo do dia (o ciclo) espaça o estudo, o que é bom, mas não é isso.
5. Prepare as explicações antes e diga no `objetivo` o que a bateria é (fixação, pré-teste, consulta permitida, treino de ritmo, re-teste).

**Dificuldade na faixa certa** *(regra operacional; a "regra dos 85%" vem de modelos de aprendizado de máquina e não foi testada em pessoas)*. A faixa corrige o chute: conhecimento ≈ (acerto − 1/n) ÷ (1 − 1/n). Ela não é limite de dano: com correção, acerto baixo ensina (num conjunto de estudos, o efeito foi até maior com acerto inicial baixo, com ressalva do autor) *(evidência moderada)*. A faixa existe porque a transferência para itens novos cresce com o acerto no treino *(evidência moderada)*, porque o tempo se perde em itens longe do aluno e porque a bateria muito difícil desanima.

| Formato | Acerto bruto na 1ª tentativa | Domínio real | Descer | Subir |
|---|---|---|---|---|
| Certo/Errado | 75% a 90% | 50% a 80% | abaixo de 65%, com 10 itens ou mais | acima de 90%, em duas baterias de dias diferentes |
| Múltipla escolha de 5 | 60% a 80% | 50% a 75% | abaixo de 50%, com 10 ou mais | acima de 85%, idem |
| Múltipla escolha de 4 | 65% a 82% | 53% a 76% | abaixo de 50% | acima de 85% |

Descer: parar as questões do tópico, voltar à nota ou à teoria com itens mais diretos e re-testar em 1 a 3 dias. Descer é ação barata e reversível, por isso vale com 10 itens, ao contrário de rotular o tópico (§7). Subir: exceções, jurisprudência, casos e itens de cargos mais altos da mesma banca, ou manutenção. Nas voltas de revisão valem as faixas de [08](08-revisoes.md) §3; simulado e pré-teste não têm faixa. Geradas saem mais fáceis que as oficiais (num estudo de programação, avaliadores acertaram 71,5% contra 62,6% nas humanas): não suba de nível pelo acerto nelas sem conferir com itens oficiais.

## 5. Resolver e corrigir

**Resolver:**

- **Sem consulta**, salvo prova que a permite (a 2ª fase da OAB, treinada do jeito da prova, com a legislação sem anotação) e o primeiro contato com texto ou caso muito difícil, numa bateria rotulada e fora das estatísticas.
- **Com o tempo registrado.** Na base, sem limite; da consolidação em diante o ritmo do edital é meta ([02](02-bancas-e-regras-da-prova.md) §5), e mediana acima de 1,5 vez o ritmo vira treino de ritmo ([09](09-simulados.md) §9). Nas baterias finais, de 10% a 15% menos tempo que o da prova *(regra operacional)*; no simulado valem os limiares de [02](02-bancas-e-regras-da-prova.md) §5.
- **Responder tudo no treino**, também sob desconto: mede a calibração para a decisão dos brancos ([02](02-bancas-e-regras-da-prova.md) §3). Mudar a resposta só com motivo concreto ([02](02-bancas-e-regras-da-prova.md) §6): a maior parte das mudanças vai de errado para certo (numa prova de citologia, 48% de 98 mudanças subiram a nota e 34,7% baixaram) *(evidência moderada; amostras de graduação e medicina)*; trocar por ansiedade é outra coisa.

**A confiança, pela dificuldade sentida.** Em cada resposta o app pede ao aluno se achou a questão fácil, média ou difícil. Essa é a medida de confiança do método *(regra operacional)*: **fácil = sei** (ele entendeu a resolução; houve conhecimento que sustentou a resposta), **média = dúvida** (tinha pista, não certeza), **difícil = não sei** (chute, ou quase). No começo, diga ao aluno que a marcação é sobre a segurança dele na resposta, não sobre a questão. Com o resultado, a leitura fica:

| Sentiu | Acertou | Errou |
|---|---|---|
| Fácil (sei) | sabe; conta para o domínio | **ponto de atenção:** crença errada, conhecimento equivocado; prioridade de correção e re-teste (§6) |
| Média (dúvida) | acerto inseguro; vai para a fila de re-teste | lacuna parcial ou confusão entre vizinhos |
| Difícil (não sei) | acerto de chute; não conta como domínio | esperado; lacuna |

A leitura é do agente, pelo contexto, não uma tabela cega: uma questão longa ou com conta que o aluno acertou e marcou "difícil" pode ser acerto com esforço, não chute (o tempo e o histórico do tópico separam: resposta muito rápida é chute; resposta demorada e certa num tópico que ele vem acertando é esforço). No simulado, "voltar aqui" também marca dúvida. Se o aluno é ansioso, a marcação é opcional: pedir a confiança a cada item mexeu com o desempenho, para melhor em quem tem alta autoconfiança e para pior em quem tem baixa em um experimento, mas a própria revisão chama os achados de contraditórios *(evidência fraca; laboratório, tarefas de raciocínio)*.

**Quando corrigir.** Ao fim da bateria, na mesma sessão: 0,56 de acertos uma semana depois contra 0,45 item a item, com as mesmas intrusões *(evidência moderada; conhecimentos gerais)*. Numa meta-análise de 51 estudos de aprendizagem por computador o momento não fez diferença média (g ≈ 0,03; no ensino superior, 0,01); faltam estudos com atraso de dias *(evidência moderada)*. Item a item serve ao pré-teste. Bateria interrompida tem as respondidas corrigidas no mesmo dia; sem correção, não conta como feita.

**A explicação** é o feedback, e o conteúdo pesa: em 435 estudos de feedback, muita informação, d ≈ 0,99; só corretivo, 0,46; reforço ou punição, 0,24 (heterogêneo; 17% dos efeitos foram negativos). Em 40 estudos por computador, explicação 0,49, só a resposta certa 0,32, só "certo/errado" 0,05 *(evidência forte; heterogênea)*. Escrita antes de a questão entrar na bateria, traz: a regra, com fonte e data; por que a certa está certa e cada errada está errada, e quando estaria certa; no Certo/Errado, a versão correta do item falso ("seria certo se...") e o que tornaria falso o verdadeiro; a armadilha e, na `real`, o padrão de cobrança da banca; a ligação com a nota do tópico. Mais completa para iniciante e nível médio, mais enxuta para o avançado, mas sempre com a justificativa.

**O aluno escreve uma linha** em cada erro e em cada acerto inseguro ("o que pensei / o que é") e reescreve o item falso na forma certa. Analisar o raciocínio do erro é o que a pesquisa apoia: engajar o aluno nas razões do erro rendeu mais que mostrar a solução, de modo inconsistente entre professores *(evidência moderada)*. O formato de uma linha é regra operacional.

## 6. O que fazer com cada erro

Classifique o erro para escolher a ação *(regra operacional; não há classificação validada, e com uma ocorrência só ela é hipótese)*:

| Tipo | Sinal | Ação |
|---|---|---|
| Lacuna | não sabia; erra as variantes do mesmo ponto | teoria ou nota curta, variante em 1 a 3 dias |
| Crença errada | respondeu com certeza e errou | contraste na nota (o que pensava, por que parece certo, o que distingue); re-teste em cerca de 7 dias e em 3 a 4 semanas; se errar de novo com certeza, nota própria |
| Confusão entre institutos | escolhe de forma recorrente o vizinho | nota de comparação, pares lado a lado, itens com o concorrente |
| Leitura | acerta as variantes; errou por "exceto", "não", "somente", sujeito ou prazo trocado | treino de comandos e qualificadores; não reestudar |
| Interpretação | erra itens com texto ou caso e acerta os diretos | itens de aplicação, resolução comentada |
| Literalidade | cobra detalhe literal (prazo, quórum, competência) | se a banca cobra isso com frequência, vira conteúdo (cartão "detalhes que a banca troca"); se não, registrar |
| Cálculo | método certo, conta errada | estimativa, unidade, sinal; problemas curtos; erro de método é lacuna (exemplos resolvidos antes, para o iniciante) |
| Tempo | erros e brancos no fim do simulado | estratégia de ordem e de pular, treino de ritmo; não é conteúdo |
| Chute sem base | tópico ainda não estudado | estudar o tópico; não é "ponto fraco" |
| Questão defeituosa | duas defensáveis, gabarito contestável, norma mudou | `suspensa` na hora, corrigir ou anular, e avisar que o erro não é do aluno |

**A ordem de decisão** *(regra operacional)*: (1) a questão está certa? Se não, defeituosa. (2) O aluno estudou o tópico? Se não, chute sem base. (3) Acerta as variantes? Então leitura, tempo ou cálculo (o tempo e o padrão decidem). (4) Respondeu com certeza? Crença errada. (5) Erra com texto ou caso e acerta os diretos? Interpretação. (6) Escolheu o vizinho? Confusão; cobrava um detalhe literal? Literalidade. (7) O resto é lacuna. Os dados: `segundos`, dificuldade percebida, marcação, resultado das variantes, a linha do aluno. O tipo não é campo do app: vai na nota do tópico e na memória. O mesmo tipo em 3 ou mais questões de tópicos diferentes vira treino no plano (de leitura de comandos, por exemplo), não mais revisão de conteúdo. No Certo/Errado com desconto, a crença errada em massa é a "desinformação" de [02](02-bancas-e-regras-da-prova.md) §3: acerto abaixo de 50% nas dúvidas pede nota de contraste, não mais itens.

**Ao fechar uma bateria**, nesta ordem *(regra operacional)*:

1. Confira que está corrigida por inteiro (as não respondidas não contam).
2. Leia os dados de cada tentativa: resposta, `segundos`, dificuldade percebida, marcação.
3. Separe o que não é do aluno: defeituosas viram `suspensa` e saem das contas.
4. Classifique cada erro e cada acerto inseguro pela ordem acima, em hipótese.
5. Monte a fila: item, tipo, data da variante, data do re-teste; o app não guarda isso, a memória sim.
6. Comente com o aluno os padrões como hipótese, com o n, e diga a ação seguinte (§9).
7. Ajuste a próxima bateria pela faixa do §4.

**O que o agente diz**, sem moralizar: na crença errada, "você tinha certeza e a regra é outra; veja o que a faz parecer certa e o que a separa, e testamos em uma semana"; na leitura, "você sabia: o 'exceto' virou a questão"; na lacuna, "esse ponto ainda não entrou; uma nota curta e outra tentativa em dois dias"; no tempo, "você sabe, e o relógio é o problema: vamos treinar o ritmo"; na questão defeituosa, "estava errada ou ambígua; o erro não foi seu e eu a tirei das contas".

**Acertos que contam como erro na fila** (não nas estatísticas): o acerto com chute, com dúvida num tópico de peso e o lento (mais de 2 vezes o ritmo da prova). A correção dobrou a retenção de acertos de baixa confiança *(evidência moderada)*; sem ela, o aluno superestima o que sabe.

**Erros com certeza alta** são os mais corrigidos pelo feedback, mas voltam se a correção for esquecida: em uma semana ela caiu e esses erros reapareceram mais que os de baixa confiança *(evidência moderada; conhecimentos gerais, pouco estudado em raciocínio jurídico, contábil ou de cálculo)*. Por isso o re-teste reformulado em cerca de 7 dias e de novo em 3 a 4 semanas; erro confiante corrigido não está resolvido.

**O caderno de erros é uma fila de re-teste com data**, não uma lista para reler. Seus ingredientes têm evidência (correção com explicação, análise do raciocínio, re-teste espaçado); o caderno copiado à mão não foi estudado, e copiar enunciados custa tempo sem ganho demonstrado. Entram erros e acertos inseguros. Cada item volta com variante em 1 a 3 dias, por volta de 1 semana e em 3 a 4 semanas; sai depois de 3 acertos firmes separados por pelo menos uma semana *(regra operacional; a reaprendizagem sucessiva recomenda cerca de 3 acertos e 3 reaprendizagens, bem espaçadas; tirar o item da prática depois do primeiro acerto prejudicou a retenção atrasada, e itens testados 1, 2 e 3 ou mais vezes renderam g ≈ 0,44, 0,60 e 0,64: evidência moderada, conceitos curtos)*. Com menos de 6 semanas para a prova, o intervalo do item é de 10% a 20% do tempo que falta, com mínimo de 1 dia *(regra operacional; o intervalo ótimo medido vai de 20% a 40% do prazo para prova em 1 semana a 5% a 10% para prova em 1 ano, e errar para mais custa menos que errar para menos; para o tópico, os pisos de [08](08-revisoes.md) §3 são mais longos)*. Errou de novo: volta ao começo e o agente revê o tipo. A saída da fila é do **item**; o domínio do **tópico** é de [08](08-revisoes.md) §4.

**A variante** é outra questão do mesmo ponto, com a mesma resposta certa e outras palavras ou outro caso (no cálculo, outros números; no Certo/Errado, outro elemento trocado). Rende tanto quanto a repetição (g ≈ 0,56 contra 0,51 na idêntica) e não mede a memória do gabarito *(evidência moderada; comparação entre estudos)*; a transferência é maior quando a resposta certa é a mesma e a recuperação é elaborada (d ≈ 0,78 contra 0,21 sem as duas) *(evidência forte, com viés de publicação)*. O item de contraste, que testa o vizinho, é outra coisa: não conta como variante. A mesma questão oficial, só como último re-teste. Os re-testes ocupam de 10% a 15% de cada bateria e no máximo 20%: se a fila passa disso por mais de uma semana, o problema está antes (dificuldade alta, teoria curta); aplique a faixa do §4.

## 7. Ler os resultados sem se enganar

- O acerto que conta é o da **primeira tentativa**; repetição mede memória da questão. O indicador de domínio de um tópico é o acerto em recuperação feita pelo menos 1 dia depois do estudo, de preferência uma semana ou mais; o acerto logo depois da leitura superestima *(regra operacional)*. A primeira tentativa de uma variante conta como primeira tentativa dela, mas mede o mesmo ponto: some às do ponto, não as trate como independentes.
- Com 8 a 10 primeiras tentativas, só sinalize; com 20 ou mais, em pelo menos 2 dias, conclua. Comparar tópicos pede 30 ou mais itens em cada e diferença de 20 pontos percentuais ou mais. Diga sempre o n; o `amostra_suficiente` do app é o mínimo para mostrar, não prova. O que um acerto observado de 70% permite dizer *(intervalo de Wilson de 95%, aritmética)*:

  | Primeiras tentativas | 8 | 10 | 12 | 20 | 30 | 60 | 100 |
  |---|---|---|---|---|---|---|---|
  | Acerto real plausível | 37% a 90% | 40% a 89% | 42% a 88% | 48% a 85% | 52% a 83% | 57% a 80% | 60% a 78% |

  Itens do mesmo texto-base ou da mesma nota não são independentes: conte-os como menos itens *(regra operacional)*. Exceção: um erro que revela uma regra ignorada basta para agir sobre ela, não para rotular o tópico.
- Separe por formato e por origem: geradas não entram na previsão de nota. Pré-teste, triagem, bateria com consulta e bateria interrompida ficam fora do julgamento de domínio. Questão reimportada com gabarito novo tem outra `versao`: confira antes de contar tentativas antigas.
- O acerto bruto é inflado pelo chute (no Certo/Errado, quem sabe 60% e chuta o resto acerta 80%), pela repetição e pela proximidade da teoria; com a confiança marcada, mostre o acerto firme ao lado.
- Bateria logo depois da teoria e simulado a frio medem coisas diferentes: não os compare.
- Mostre ao aluno a diferença entre o desempenho na hora e o de depois (tópicos revisados de forma espaçada contra os que não foram): explicar o efeito e mostrar o resultado dele reduz a ilusão de domínio *(evidência fraca; descrito em revisão)*.

## 8. Questões não substituem a passagem pelo programa

O ganho de responder questões se concentra no que foi perguntado: g ≈ 0,51 no testado contra 0,32 no não testado em sala de aula, e 0,16, não significativo, no que foi lido e não perguntado na meta-análise de transferência *(evidência forte)*. Estudar só por questões deixa buracos. Todo tópico de peso recebe exposição mínima e questões que cubram os seus pontos, não só os que a banca já cobrou; questões de outras bancas cobrem o que a banca-alvo cobra pouco, com atenção ao estilo. A incidência prioriza, não define o que existe: as curvas ABC das plataformas contam anuladas e desatualizadas de propósito e dizem de si que não são previsão. O que nunca caiu fica com prioridade baixa, não zero; o assunto novo no edital (lei recente) tem prioridade própria. A consulta "tópicos do edital sem questão no acervo" ([`../API/conteudo/questoes.md`](../API/conteudo/questoes.md)) lista onde escrever; ao fim da base, nenhum tópico de peso fica sem questão *(regra operacional)*. O "estudo reverso" (questões primeiro, sempre) e o "teoria primeiro, questões no fim da matéria" falham nos dois extremos: questão antes da teoria só ajuda curta e com resposta logo depois (pré-teste de 3 a 8 itens, [05](05-preparar-o-dia.md) §3; g ≈ 0,54 no perguntado e 0,04 no resto), e adiar as questões desperdiça o efeito de testar depois de estudar (questionário depois da aula g ≈ 0,54, antes da aula 0,19). O método é base mínima, questões com correção desde a primeira sessão e retorno espaçado.

## 9. Falar com o aluno sobre erros

- Avise no começo que errar com correção faz parte do método e que baterias de tópico novo na parte baixa da faixa (60% a 70% na múltipla escolha, 65% a 75% no Certo/Errado) são esperadas: o aluno tende a achar que aprender sem errar é melhor (81% concordaram numa pesquisa), e os dados dizem o contrário *(evidência moderada)*.
- Não compare o acerto da bateria (tópico recém-estudado) com o do simulado (edital inteiro, a frio).
- Acerto de chute não é acerto, sem moralizar: "Dos 12 que você acertou, 4 foram chute; contam como a revisar, não como domínio." Com número pequeno, diga o intervalo: "Em 12 itens, 8 certos; o acerto real pode estar entre 39% e 86%. Ainda não dá para dizer que é ponto fraco."
- Quem quer repetir a mesma questão até acertar: o acerto passa a medir o gabarito decorado; ofereça a variante. Quem pede "só questões" ou "só teoria": base mínima, bateria com correção, retorno espaçado.
- A linha do erro é curta; se virar fardo, só nos erros com certeza alta e nos tópicos de peso. Quem discorda do gabarito é ouvido: confira na fonte (§2) antes de defender a questão.
- Quem acerta tudo em bateria fácil: "Está no teto desta faixa; vamos para casos e exceções, que é onde a banca separa." Quem erra tudo num tópico novo: "Não é falta de esforço, o tópico ainda não entrou; volta à nota e testamos de novo em dois dias."

## 10. Exemplos trabalhados

**A. Da especificação à questão (Certo/Errado, controle, federal).** Item do edital: improbidade, elemento subjetivo. Objetivo: compreender. Fonte: Lei 8.429/1992, art. 1º, §§ 1º e 2º, na redação da Lei 14.230/2021, compilada no Planalto em <data>. Confusão: dolo e culpa. Verdadeiro: "Na redação da Lei 14.230/2021, o ato de improbidade exige conduta dolosa; a modalidade culposa deixou de existir." Falso (troca o requisito, não uma palavra solta): "...mantém a modalidade culposa para os atos que causam dano ao erário." Explicação: o item falso seria certo antes da lei, que admitia a culpa em alguns atos; uma questão antiga com esse gabarito inverte hoje e vira `adaptada` ou `suspensa`.

**B. Múltipla escolha de 4, nível médio, município (cálculo).** "Um produto de R$ 80,00 recebe desconto de 15%. Quanto se paga?" Certa: R$ 68,00 (80 × 0,85, e 80 − 12, pelo outro caminho). Os distratores vêm dos erros que a conta gera: R$ 12,00 (o desconto, não o preço pago: leitura); R$ 65,00 (subtraiu 15 reais, não 15%: método); R$ 92,00 (somou em vez de descontar). As variantes trocam os números.

**C. Classificar o erro.** (1) Marcou "sei" e errou um prazo, e erra as variantes: crença errada; nota de contraste e re-testes em 7 dias e 3 a 4 semanas. (2) Acertou as variantes e errou o original por um "exceto": leitura. (3) Errou os cinco itens de um tópico ainda não estudado num simulado de edital inteiro: chute sem base; vai para "estudados e não estudados" ([09](09-simulados.md) §5). (4) Errou texto-base em Português, Direito e Informática e acertou os diretos: interpretação em 3 tópicos; vira treino de leitura.

**D. Número pequeno.** 8 certos em 12 itens de Certo/Errado de um tópico recém-estudado (67%): plausível de 39% a 86%, e o domínio equivalente é de cerca de 33%. Sinalize, desça um degrau, re-teste com variante em 1 a 3 dias e conclua só com 20 itens em 2 dias.

**E. A bateria do dia (hipotético; Certo/Errado, polícia civil estadual, Cebraspe).** O bloco tem 45 minutos de questões. A 3,5 minutos por item com a correção (2 + 1,5), cabem cerca de 13 itens. Distribuição: 8 do tópico do dia (62%, com 2 de contraste com o vizinho), 3 de tópicos de 2 a 5 semanas atrás (23%), escolhidos pelo peso e pelo pior desempenho, e 2 re-testes com variante (15%). Se a fila de re-testes tem 5 itens vencidos, entram 2 (no máximo 20%) e os outros 3 vão para o bloco seguinte; a fila acima de 20% por uma semana pede olhar o §4, não encher a bateria. Com múltipla escolha longa (FGV) em 60 minutos, a conta dá cerca de 10 itens: 6, 3 e 1.

**F. Crença errada com re-teste (hipotético; educação, concurso municipal de professor, múltipla escolha de 5).** O aluno marca "sei" e responde que a avaliação formativa atribui a nota final do período; é a somativa. Classificação: crença errada. A explicação separa as três (diagnóstica, no começo, levanta o que o aluno sabe; formativa, durante o processo, regula o ensino; somativa, ao fim, classifica) e diz o que fez a formativa parecer certa. Fila: variante em 2 dias (acertou), re-teste reformulado em 7 dias (acertou), em 3 semanas (errou, com certeza de novo). Volta ao começo, nota própria de contraste e o agente revê o tipo: já não é lacuna, é uma confusão entre institutos mal resolvida. Sai da fila só com 3 acertos firmes separados por uma semana.

**G. Sem edital (hipotético; certificação de TI, resposta curta e múltipla escolha).** Sem banca nem corte; o teste de referência é o simulado oficial do certificador, combinado com o aluno. Baterias de 8 a 12 itens por tópico, metade múltipla escolha de 4 e metade resposta curta ("explique por que..."), todas com explicação por alternativa e a linha do aluno. Não há desconto: responder sempre. A faixa do §4 vale como ponto de partida; a régua de ritmo vem do simulado do certificador, quando o tem.

**H. Ritmo contra domínio (hipotético; Certo/Errado, consolidação).** Num bloco de treino, a mediana de Português é 1,6 vez o ritmo do edital, com 85% de acerto: sabe, lê devagar; passa de 1,5 vez, então vira treino de ritmo (§5). Em Direito Administrativo a mediana é 1,0 e o acerto, 50%: domínio; conteúdo, não velocidade. Em Matemática a mediana é 0,5 e o acerto, 40%: pressa; a bateria seguinte pede conta por escrito, e a variante diz se foi leitura ou conta.

## 11. Casos de borda

- **Tópico sem questão validável** (lei recente, conteúdo local, norma sem comentário): `gerada` da fonte oficial com a validação completa; se a fonte é ambígua, nota de revisão no lugar das questões e o aviso ao aluno de que ali não há treino de banca.
- **Aluno acerta tudo por três baterias:** confira se é variante repetida ou item fácil demais (geradas), suba pela faixa do §4 e use itens oficiais antes de concluir que domina.
- **Aluno erra um tópico inteiro:** pré-requisito ou chute sem base antes de lacuna (§6); a parte-ponte de [05](05-preparar-o-dia.md) §3 entra antes da nova bateria.
- **Gabarito da banca contestável na `real`:** o definitivo vale na prova; ensine-o com a ressalva e a justificativa; não o altere. Se a dúvida é séria, `suspensa` ou `adaptada` (§2).
- **Edital retificado** (formato, desconto, peso, mínimo): refaça a ficha de [02](02-bancas-e-regras-da-prova.md) §2 na mesma sessão, converta o formato das baterias seguintes e diga ao aluno o que muda no treino.
- **Banca nova para o órgão ou com menos de 3 provas:** perfil provisório ([02](02-bancas-e-regras-da-prova.md) §1); complete com banca parecida, adaptadas e geradas.
- **Questão descoberta defeituosa depois de respondida:** `suspensa` tira das contas na hora; as tentativas saem do acerto, a explicação certa vai ao aluno e a fila perde o item. Reimportada com gabarito novo, ganha `versao`.
- **Questão que o aluno já fez em outra plataforma:** conta como re-teste, não como primeira tentativa; diga ao aluno que o acerto dela não mede domínio.
- **Sem `segundos` ou com tempo absurdo** (bateria deixada aberta): ignore o tempo daquela tentativa.
- **Bateria que mistura discursivas** (`discursivas` com `valor`): a nota geral soma objetivas e discursivas pela regra de [`../API/conteudo/questoes.md`](../API/conteudo/questoes.md); a bateria só fecha com as longas corrigidas, e o desempenho objetivo se lê à parte.

## Adaptar

- **Federal, estadual, municipal:** o federal tem mais provas oficiais da banca (`real`); estados e municípios têm banca regional, menos histórico e conteúdo local (lei orgânica, estatuto dos servidores, legislação estadual, história e geografia locais, quando o edital lista): mais `gerada`, da fonte oficial, e perfil provisório. **Nível médio e técnico:** conteúdo factual e procedimento simples, mais recuperação direta e variantes de cálculo; **superior, jurídicas, fiscais e controle:** mais aplicação e distinção entre institutos *(regra operacional)*. **Saúde, educação, tecnologia, exatas e áreas sem lei seca dominante:** a origem muda (protocolo, currículo, norma técnica com edição conferida), e a árvore e a validação do §2 valem do mesmo jeito; para banca sem estudo de perfil (residência, militar, magistratura, vestibular), monte o perfil de [02](02-bancas-e-regras-da-prova.md) §1 em vez de supor.
- **Certo/Errado com desconto:** responder tudo no treino, marcar a confiança e decidir os brancos pelos dados do aluno; **múltipla escolha sem desconto:** nunca em branco. **Múltipla escolha com desconto** (como o antigo SAT, de 0,25): o chute vale zero e a eliminação de alternativas decide; trate pela tabela de [02](02-bancas-e-regras-da-prova.md) §3. **Pesos diferentes por bloco** (±1 e ±2): o tempo de treino segue o ganho marginal ponderado ([02](02-bancas-e-regras-da-prova.md) §2), não a quantidade de questões.
- **Pouco tempo (menos de 2 horas por dia):** baterias menores e mais frequentes, com Certo/Errado e múltipla escolha curta. **Base muito fraca ou erra muito no começo:** teoria e exemplos resolvidos antes, baterias curtas e fáceis, pré-teste raro; nunca menos correção. **Avançado:** mais questões, mais difíceis e misturadas; os re-testes viram a maior parte do que se erra. **Ansiedade:** marcação opcional, sem cronômetro nas primeiras semanas, foco no próximo passo; testes de prática reduziram a ansiedade de prova em média (g ≈ −0,52 em 24 estudos, mais com testes fáceis), mas uma minoria sensível pode piorar *(evidência moderada)*.
- **Cálculo (contabilidade, estatística, raciocínio lógico):** mais itens de procedimento, resolução comentada, exemplos resolvidos para o iniciante, erro de conta separado do de método *(evidência forte para iniciantes em matemática; em concurso, extrapolação)*; para quem já tem experiência, comece pelos problemas e dê exemplo só quando errar. **Texto normativo:** lei seca, variantes frequentes, vigência conferida a cada lote.
- **Banca que repete questões:** só com histórico que mostre a repetição, as provas anteriores do cargo ganham peso na reta final *(relato)*; os núcleos temáticos se repetem, a questão literal não é medida.
- **Pré-edital:** banca, formato e penalidade do último edital do órgão, tudo "provável"; o termo de referência vale como regra provável até o edital (a CGU previu 50 itens Certo/Errado ou 34 de múltipla escolha); formatos mistos se a banca for incerta; o último concurso do órgão é o melhor material; saído o edital, faça o perfil em até uma semana e passe ao formato da banca. Prefira `gerada` sobre conteúdo estável.
- **OAB:** 1ª fase de 80 questões de 4 alternativas, sem desconto, corte de 40 (meta e margem em [02](02-bancas-e-regras-da-prova.md) §2); o gabarito oficial é divulgado pela FGV e pela OAB, e a lei posterior ao edital não é cobrada; muito volume com comentário e re-teste dos erros, lembrando que a associação entre volume e nota em exames de licenciamento é correlacional (72 estudantes de medicina) *(evidência fraca)* e que volume não substitui cobertura. 2ª fase treinada com a legislação permitida ([10](10-discursivas-e-outras-etapas.md)). **Com discursiva, oral ou títulos:** as objetivas cuidam do conteúdo; a escrita e a fala se treinam no seu formato, e o perfil da objetiva não vale para elas.
- **Sem edital:** sem banca nem corte; múltipla escolha e perguntas de resposta curta, que rendem pelo menos tanto *(evidência moderada)*; combine o teste de referência (certificação, proficiência).

## No MentorIA

A origem honesta (`real`, `adaptada`, `gerada`, `usuario`), os estados (`candidata`, `validada`, `suspensa`, `anulada`), a validação, as baterias e as consultas de desempenho: [`../API/conteudo/questoes.md`](../API/conteudo/questoes.md). O app mede a primeira tentativa, o tempo, a dificuldade percebida, a marcação para revisão e o contexto. O que o método pede e o app não tem:

| O método pede | No app | Contorno |
|---|---|---|
| Confiança: sei, dúvida, não sei | a dificuldade sentida (fácil, média, difícil) e, no simulado, "voltar aqui" | é a própria medida (§5); o agente lê pelo contexto |
| Tipo do erro e linha do aluno | nada | a nota do tópico e a memória |
| Fila de re-teste com data | `v_questao_para_rever` (erradas e marcadas) | monte com ela e com as certas "difíceis" de `v_tentativa`; os re-testes vão nas baterias dos blocos e as datas, na memória |
| Variante ligada à original | nada | ligue as duas ao mesmo item do edital (`itens`) e registre o par na memória |
| Acerto firme e nota líquida | só o bruto e a soma sem penalidade | à mão, pela convenção; a líquida em [02](02-bancas-e-regras-da-prova.md) §3 e [09](09-simulados.md) |
| Taxa de geradas suspensas | `estado` e `origem` | contar o histórico de `suspensa` |
| Perfil da banca e incidência | nada | a memória do edital, com data, amostra e rótulo ([02](02-bancas-e-regras-da-prova.md) §1) |
| Questões feitas fora do app | nada | o aluno resume (n, acertos, tópicos); entram na memória como dado externo, fora de `v_tentativa` |

Úteis em `questoes.md`: "Percebido × real", "Tempo por questão", os pontos críticos e os "tópicos sem questão". Diga sempre o n. Corrigir uma questão é reimportar: ela ganha versão, e `motivo_versao` é obrigatório se já tem tentativas e o gabarito muda.

## Erros comuns

- Bateria de geradas sem conferência na fonte, ou "validar" pedindo ao mesmo modelo que as confirme.
- Validar a `real` pela resolução do modelo e não pelo gabarito definitivo e pela fonte da norma.
- Meta de "N questões por dia" sem olhar o formato e o tempo.
- Repetir a mesma questão e chamar o acerto de domínio; corrigir só com "gabarito: C".
- Tirar conclusão de 6 questões, ou tratar itens do mesmo texto-base como independentes.
- Estudar só por questões, ou só de uma banca, e deixar buracos no edital.
- Usar `real` antiga sem conferir a lei de hoje, ou descartar a de lei revogada sem ler o corte do edital.
- Tratar erro de leitura ou de tempo como falta de conteúdo e mandar reestudar; contar o chute como acerto ou o chute num tópico não estudado como ponto fraco.
- Subir de nível pelo acerto em geradas, que saem mais fáceis; inflar a bateria com re-testes além de 20%.
- Tratar a faixa de acerto como limite de dano: com correção, acerto baixo ensina; a faixa só diz onde o tempo rende.
- Tirar o item da fila no primeiro acerto, ou dar por resolvido o erro com certeza corrigido uma vez.
- Pedir a confiança a todo custo a quem se desorganiza com ela.
- Copiar questões e comentários de plataformas pagas para o banco do app.

## Base

Efeito de testar, feedback, hipercorreção, transferência, reaprendizagem sucessiva, momento da correção, itens gerados por IA e diretrizes de redação de itens: [14](14-fundamentos.md). Fontes em [15](15-fontes.md#questões-e-erros).
