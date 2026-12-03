# 01 — Edital e etapas

O pedido "Analisar o edital" produz quatro coisas: o **Edital** no app (matérias e tópicos), a **ficha de regras** na memória (`memoria/edital.md`), a **ficha do edital** que o dono vê em Configurações e o **plano de etapas com as datas** (Evolução e `memoria/plano.md`). O cronograma não entra aqui: é o pedido seguinte, "Montar a etapa" ([02](02-montar-a-etapa.md)).

Os números de referência estão em [05](05-referencias.md).

## 1. Ler o edital

Leia o edital inteiro, não só o anexo de conteúdo, nesta ordem:

1. **O cronograma:** as datas e os prazos que pedem algo do aluno (pagamento, envio de títulos, pedido de condição especial, local de prova, confirmação de interesse). Cada data é confirmada ou provável: anote qual.
2. **O quadro de provas:** questões e valor por matéria, formato dos itens (múltipla escolha de quantas alternativas, ou Certo/Errado), desconto por erro, duração, o que valem o branco e a marcação dupla.
3. **A eliminação:** nota mínima total, mínimo por matéria ou bloco, matéria cujo zero elimina, limite de aprovados e de corrigidos nas etapas seguintes.
4. **O desempate**, na ordem do edital.
5. **As outras etapas:** títulos, discursiva, redação, prova prática ou didática, TAF, oral, curso de formação, com datas e requisitos.
6. **O anexo de conteúdo do cargo:** as partes comuns e as específicas do cargo e da área do aluno. O conteúdo de outros cargos fica de fora.

As **retificações** contam: procure-as na página da banca e no diário oficial; a mais recente vale. Registre em `memoria/edital.md` a versão usada (número e data do último ato). Se blog, cursinho ou termo de referência divergirem, vale o edital; anote a divergência.

O cargo que o aluno digitou pode ter outro nome no edital: confirme. Sem conteúdo no edital (como a 1ª fase da OAB), a matriz oficial faz o papel do anexo.

## 2. Montar o Edital no app

O formato do arquivo e a entrega estão em [conteudo/edital.md](../API/conteudo/edital.md). As regras de conteúdo:

- **Literal e completo.** Cada frase do anexo do cargo é um item ou a nota de um item. A redação e a ordem são as do PDF. Nada é resumido, completado, corrigido ou trocado por sinônimo; um erro do edital fica como está e vai para a memória.
- **Divida só onde o edital divide:** a numeração, o ponto, o ponto e vírgula, as listas entre parênteses, os recortes de uma lei ("Capítulos II e IV"). As ressalvas ("na íntegra", "conforme a Lei...", "aspectos penais") vão na nota do item, com as palavras do edital.
- **Listas corridas longas** (uma matéria com dezenas de frases soltas) viram **assuntos de estudo**: agrupe sem cortar, juntar nem reescrever nenhum item, e ponha em cada grupo a nota "Itens agrupados para estudo; no edital, aparecem sem subdivisão." Quarenta frases de Específicos viram quatro ou cinco grupos por afinidade.
- **Itens repetidos** ficam os dois no Edital; a memória registra que são a mesma unidade de estudo.
- **Itens abertos** ("legislação pertinente", "fatos e notícias", "atualidades"): entram como o edital os escreve, com o recorte que você adotar anotado na memória. Para delimitar, consulte nesta ordem as normas do órgão e da carreira, as provas anteriores do órgão e as da mesma banca para cargos parecidos. Marque o item como de cobertura incerta. O que só se liga ao tema por associação livre fica fora e vai para a memória como "fora do edital".
- **Normas citadas:** confira número, ano e vigência na fonte oficial. A divergência não se corrige no nome: o nome fica como no edital, e a memória registra o problema e a leitura adotada.
- **Números:** as questões e o valor de cada matéria saem do quadro de provas (questões × valor, somadas, dão o total da prova); a nota mínima vai no cargo; a eliminação por matéria vai na nota da matéria, com as palavras do edital. O nome da matéria é o do quadro; se o anexo usa outro, registre.

**Conferir.** Valide o arquivo, importe primeiro numa cópia do banco e compare as contagens (matérias, itens, marcáveis) com as do PDF. Os grupos de estudo entram nos itens, nunca nos marcáveis.

**A segunda verificação, do zero.** Depois de importar, leia de novo partindo do PDF, não da árvore que você acabou de montar, como se outro conferisse o trabalho:

1. **Do PDF para o app:** percorra o anexo frase a frase e ache cada uma no Edital. Frase sem lugar é falta.
2. **Do app para o PDF:** percorra o Edital item a item e ache cada um no anexo. Item sem origem é invenção ou divisão indevida.
3. **As contagens e os números:** itens e marcáveis contra o PDF; questões × valor contra o total da prova e contra a ficha.
4. **As normas:** número, ano e vigência.
5. **O cargo:** o conteúdo é o do cargo e da área certos, com as partes comuns.

Corrija o que achar e confira outra vez. Anote em `memoria/edital.md` numa linha: "segunda verificação em AAAA-MM-DD: N faltas, N divisões corrigidas, contagens batendo". O Edital só está pronto com a segunda verificação limpa. Um erro achado depois entra na memória (o que foi, onde, como se corrigiu).

**Quando sai uma retificação** que muda conteúdo, formato, pesos ou datas: reimporte o Edital (as marcações ficam, presas às chaves), repita a segunda verificação no que mudou, atualize a ficha e o plano de etapas e diga ao dono o que mudou.

## 3. A ficha de regras e a ficha do edital

**A ficha de regras** (`memoria/edital.md`) é para o agente. Preencha antes de planejar:

- **Identificação:** órgão, banca, número do edital, cargo, área, nível, vagas e reservas, atribuições do cargo.
- **Datas:** publicação, inscrições, cada prova e etapa, e se cada uma é confirmada ou provável.
- **A prova:** formato do item, questões por matéria, valor de cada questão, duração, desconto por erro, o que valem o branco e a marcação dupla.
- **A eliminação:** nota mínima total, mínimo por matéria, zero que elimina, funil (limite de aprovados e de corrigidos por etapa).
- **O desempate**, na ordem.
- **As outras etapas:** formato, peso, datas, requisitos; a fórmula da nota final, se o edital traz.
- **A cláusula de corte da legislação**, copiada literalmente (a data até a qual as normas valem).
- **A validade** do concurso.
- **A participação de cada matéria nos pontos:** questões × valor ÷ total da prova, somando discursiva e títulos se pontuam. A parte "da profissão" pode valer menos que Português, e a discursiva pode valer quase metade: calcule, não suponha.
- **O que o edital não diz** fica "não consta". Valor sem fonte é "não verificado", nunca suposição.

**A ficha do edital** (o que o dono vê em Configurações) mostra só o que o edital diz. O formato está em [conteudo/ficha.md](../API/conteudo/ficha.md). De 2 a 4 colunas, com o que o aluno precisa ver primeiro:

- **A prova:** a data (com a contagem de dias), a duração, o formato, o desconto por erro.
- **A eliminação:** a nota mínima e os mínimos por matéria.
- **As próximas datas que pedem algo dele.** As que já passaram ficam de fora.

Um destaque por coluna, no máximo, e um ou dois blocos de texto para o que não cabe em linhas (o conteúdo do edital, uma observação sobre a legislação).

## 4. O plano de etapas

Este é o coração do pedido. O plano de etapas diz **como o tempo até a prova se divide** e **quando cada parte começa e termina**. Ele não monta dias: isso é do [02](02-montar-a-etapa.md).

### As quatro etapas

| Etapa | Chave | O que é | Termina quando |
|---|---|---|---|
| Estudo teórico | `teoria` | a primeira passada de todos os tópicos, na ordem do peso, com as questões do tópico logo depois e a primeira revisão em 1 a 3 dias; a linha de base (uma triagem curta de questões) nos primeiros dias | todos os tópicos tiveram a primeira passada |
| Revisão e bateria de questões | `revisao` | questões em volume (metade do tempo ou mais), as revisões espaçadas, o reforço dos tópicos fracos e do que ficou raso na teoria | as datas acabam, ou o acerto nas recuperações passa de uns 70% |
| Simulados | `simulados` | simulados no formato, no tempo e na pontuação da prova, a correção em até 72 h, a revisão dos erros e questões nos dias entre eles | as datas acabam |
| Revisão final | `reta-final` | só revisão leve dos erros e dos pontos centrais e questões curtas; nada de conteúdo novo; a véspera leve | a prova |

O plano tem de 1 a 4 etapas, nesta ordem, cada uma com a data de início e a de fim. Num prazo curto, junte etapas: "revisão e simulados" numa só, ou um simulado dentro da revisão.

### A divisão dos dias

Do início dos estudos (a data do pedido) até a **véspera** da prova, divida os dias pelo horizonte. É o ponto de partida; ajuste pelo aluno e pelo edital.

| Horizonte | Estudo teórico | Revisão e questões | Simulados | Revisão final |
|---|---|---|---|---|
| até 3 semanas | 50% a 60% | 25% a 30%, com 1 simulado dentro | junto da revisão | 3 a 4 dias |
| 3 a 8 semanas | uns 50% | uns 25% | uns 15% (1 por semana) | 5 a 7 dias |
| 2 a 6 meses | 55% a 60% | uns 20% | 10% a 15% (1 a cada 1 ou 2 semanas) | 10 a 14 dias |
| mais de 6 meses | uns 60%, em ondas: cada onda cobre um bloco de matérias e fecha com uma revisão e um simulado | uns 15% | uns 10% | 3 a 4 semanas |

As ondas ficam dentro do estudo teórico: no app, a etapa continua uma só, e as ondas vão em `memoria/plano.md`.

Ajustes que valem:

- Quem já domina parte do edital encurta a teoria e alonga a revisão; um edital muito denso alonga a teoria, dentro da capacidade.
- Um prazo longo é a chance da teoria a fundo: cursos completos, doutrina, a lei comentada ([02](02-montar-a-etapa.md) §4). Não encurte a profundidade só porque o método de prazo curto pede o essencial.
- Outras etapas da seleção (discursiva, prova prática) entram desde a teoria, em blocos próprios ([02](02-montar-a-etapa.md)).

### As datas

Escreva, para cada etapa, o início e o fim. As regras:

- A primeira começa no dia do pedido (o início dos estudos); a última termina na véspera da prova.
- Sem buraco e sem sobreposição: o fim de uma é o dia anterior ao início da seguinte.
- A prova com data provável (§1): planeje pela data provável e anote que as datas movem se ela mover.

### O objetivo e o critério de passagem

Para cada etapa, uma frase de objetivo e o critério de passagem (a coluna "termina quando" da tabela). O critério por acerto vale como meta de acompanhamento; a data é o limite. Se as datas chegaram e o critério não, o [04](04-acompanhar.md) §5 decide (corta profundidade, não tópico).

### A capacidade do aluno

Uma conta, guardada em `memoria/plano.md`:

- as horas por tipo de dia que ele declarou (dia útil, sábado, domingo), nos dias que ele marcou;
- planeje com uns **80%** do declarado (a vida acontece);
- sem número (tempo "automático"), tire da rotina que ele escreveu e anote a conta.

**O edital cabe?** Compare, grosso modo, os tópicos × o tamanho médio de um tópico ([05](05-referencias.md) §1) mais as revisões e as questões contra as horas da etapa de teoria e as do plano inteiro. Se a demanda passa de uns 30% da capacidade, **não decida sozinho**: diga ao dono a conta e as saídas, e deixe ele escolher:

1. mais tempo por dia;
2. mais dias por semana;
3. aprofundar menos o que pesa menos (nunca cortar um tópico, nem a matéria com mínimo eliminatório);
4. mudar o alvo (a data, o cargo).

### Gravar

- **As datas no app:** o relatório de observações da Evolução, com a lista `"etapas"` (de 1 a 4 objetos, nesta ordem): `{"etapa": "teoria", "inicio": "AAAA-MM-DD", "fim": "AAAA-MM-DD"}`, com a etapa entre `teoria`, `revisao`, `simulados` e `reta-final`. O formato está em [conteudo/observacoes.md](../API/conteudo/observacoes.md).
- **A etapa atual** vai no mesmo relatório (`"etapa"`): ao fim deste pedido, ela é a primeira do plano (em geral `teoria`).
- **`memoria/plano.md`:** o plano de etapas com as razões (por que esse horizonte, essa divisão, essas datas), a conta da capacidade e a próxima reavaliação. Decisão tomada com o dono vai também para `memoria/decisoes.md`.

### Um exemplo curto

Professor de Artes; a prova em 17 dias; 25 questões; Específicos valem 40% e "zero elimina". Horizonte "até 3 semanas": teoria nos 9 primeiros dias, revisão e questões nos 4 seguintes, com 1 simulado dentro, e os 4 últimos de revisão final. Três etapas (`teoria`, `revisao`, `reta-final`): "revisão e simulados" junta numa só. Os Específicos, de maior peso e com zero eliminatório, entram desde o primeiro dia do [02](02-montar-a-etapa.md).

## 5. Pré-edital

Sem edital publicado, o trabalho muda de fonte, não de forma:

- **O Edital por temas:** monte-o a partir do último edital do mesmo cargo e órgão (ou, sem ele, de cargos irmãos da mesma banca e das atribuições do cargo), fiel ao edital de origem, marcado como **provável** e importado com a data da prova estimada. Os itens ficam em três grupos: núcleo (presentes nas duas últimas edições), provável (norma nova que afeta o órgão, matéria que entrou em cargo irmão) e incerto (itens que podem sair).
- **O tempo:** uns 70% a 80% no núcleo, 15% a 25% no provável e até 10% no incerto.
- **A profundidade:** o tempo é o maior trunfo do pré-edital. A teoria vai a fundo desde o começo (cursos completos, playlists inteiras de aulas, doutrina), e o essencial fica para a revisão da reta final.
- **O plano de etapas:** até a previsão da prova, se há; sem previsão, estime uma pelo histórico do cargo (em geral uns 6 meses) e anote que é estimativa. O estudo teórico vai em ondas: cada onda cobre o núcleo e uma parte do provável, com revisão ao fim. A data é estimativa: não prometa prazo ao dono.
- **Quando o edital sair:** em até 48 horas, compare item a item com o provisório (mantido, novo, saiu, movido, norma trocada, banca ou formato mudou), reimporte o Edital com as chaves dos itens que continuam, refaça a ficha de regras e a ficha do edital, e em até 7 dias revise o plano de etapas e peça "Montar a etapa" de novo. Primeiro os itens novos das matérias de peso alto; o que saiu deixa o plano e as marcações ficam guardadas. Se a estrutura mudou, vale o edital final.

## 6. O que dizer ao dono

Curto, sem termos da ferramenta (sem comando, sem importação, sem nome de arquivo). Diga:

- **O que o edital pede:** a prova (quantas questões, o formato, o desconto), as matérias de maior peso em pontos.
- **A eliminação:** a nota mínima e o que elimina.
- **As datas que pedem algo dele**, com o dia.
- **As etapas com as datas:** "Do dia X ao dia Y, o estudo teórico; do Y ao Z, revisão e questões; ...". Se o edital não cabe no tempo, a conta e as saídas, para ele escolher.
- **O próximo passo:** montar a primeira etapa no Cronograma.
