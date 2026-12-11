# Glossário

**Volta:** cada estudo completo de um tópico, por teoria ou leitura. Pode ser dividida em partes. Uma segunda passagem de teoria é a segunda volta; revisão e questões têm suas próprias contas. O Edital acompanha a volta em curso e mostra quantas já foram completas.

Um nome, um significado: os campos têm o mesmo sentido em todas as operações, nas visões e na tela. A ferramenta dá a mesma descrição em `mentoria-agente esquema`.

## Os nomes

| Nome | Quer dizer |
|---|---|
| `questoes_feitas` | questões distintas respondidas |
| `respostas` | tentativas (a mesma questão pode ter várias) |
| `acerto` | a primeira tentativa de cada questão; por tópico, qualquer questão ligada a ele; por matéria e no edital, questões distintas |
| `acerto_ultima` | o acerto contando só a tentativa mais recente de cada questão |
| `primeira_certa`, `ultima_certa` | a primeira e a última tentativa da questão acertaram (1) ou não (0) |
| `estudado_em` | quando o tópico ficou estudado: o bloco de teoria ou de leitura concluído (`pelo_plano`) ou o agente (`topico marcar`) |
| `partes` | o tópico estudado em partes: as feitas e o total (`{"feitas", "de"}`); `null` sem partes |
| `revisoes` | revisões do tópico registradas nos blocos do plano |
| `previsto`, `feito` | o que o plano pede; o que o dono concluiu |
| `nota_centesimos`, `maximo_centesimos`, `minimo_centesimos` | a nota do simulado, a máxima e a mínima do edital, em centésimos (950 = 9,50) |
| `revisao` | o último id do diário no retrato lido |

Tempo de estudo é a duração dos materiais estudados, das respostas de treino e dos simulados entregues (sem cronômetro). A etapa da preparação é só a que você declarou nas observações; sem declaração, "não declarada".

## O modelo do domínio

O MentorIA guarda o estudo de UM edital por vez em foco (o cargo ativo); os outros ficam no banco, separados. Tudo pertence a um cargo. Todo registro tem uma chave estável (a mesma dos arquivos de importação).

| Entidade | O que é |
|---|---|
| `cargo` | edital + cargo, chave 'edital/cargo' (ex.: concordia-2026/analista-gestao-administrativa) |
| `item` | árvore do edital: matéria (nível 1) > assunto > tópico (folha, marcável); chave '<cargo>/<materia>/<assunto>/<topico>' |
| `material` | vídeo, PDF, livro, site ligado a um item; estudado_em marca o estudo |
| `nota` | texto em markdown ligado a itens, com versões; o dono as lê, revisa e favorita |
| `questao` | múltipla escolha ou certo/errado ligada a itens; tentativas imutáveis; estado candidata\|validada\|suspensa\|anulada |
| `bateria` | um conjunto de questões ligado a um bloco do cronograma |
| `simulado` | prova cronometrada; cada entrega (sessão) tem nota |
| `cronograma` | dias com blocos (teoria, questões, revisão...), com tópicos, materiais, baterias e objetivos |
| `observacao` | o relatório do agente na aba Evolução (e a etapa da preparação) |
| `pedido` | a fila do agente: o dono envia o PDF de um edital e o agente o analisa |
| `mudanca` | o diário: id crescente, instante, ator, cargo, dominio, chave, acao, detalhe (só inclusão) |

**Chaves:** minúsculas, dígitos e hífen; as de item levam '/' entre os níveis; a chave de um bloco é única no dia; um objetivo é data/bloco/tarefa.

## Indicadores

| Indicador | Como se conta |
|---|---|
| acerto | primeira tentativa de cada questão; `amostra_suficiente` com 8 ou mais questões (no `desempenho` e em `v_acerto_semana`); em `v_ponto_critico`, por item, com 5 ou mais tentativas |
| resultado da bateria | a primeira tentativa feita na bateria |
| tempo de estudo | sem cronômetro: a duração dos materiais estudados, as respostas de treino e os simulados entregues |
| dia de estudo | vira à meia-noite, ou na hora da configuração dia_vira_as (com 04:00, a madrugada conta para o dia anterior); hoje = o dia de estudo |
| meta do simulado | 9,50 (950 centésimos) por padrão, com a nota mínima do edital ao lado |
| etapa | só a declarada pelo agente nas observações; sem declaração, não declarada |

## Estados

| Estados de | Valores |
|---|---|
| estudo | nao_estudado\|estudado\|revisado |
| bateria | pendente\|em_andamento\|concluida |
| pedido | recebido > em_andamento > concluido\|erro (cancelado, pelo dono) |

**Onde o dono manda:** respostas, notas lidas e revisadas, simulados e pedidos cancelados são do dono: o agente lê, não escreve.

**O estudado dos tópicos:** vem do plano, quando o bloco de teoria ou de leitura que o cita é concluído (inteiro, ou a parte), e do agente, que marca o que o plano não cobre e desmarca o que não ficou (`topico marcar`, `topico desmarcar`); o app só mostra.
