# Conferência: analisar o edital

A entrega: o Edital no app, a ficha de regras na memória, a ficha do edital em Configurações e o plano de etapas com as datas. O cronograma não entra: é o pedido seguinte ([01](../metodologias/01-edital-e-etapas.md)).

- **O Edital tem cada frase do anexo do cargo, na redação e na ordem do PDF, e nada de outro cargo?** Do PDF para o app e do app para o PDF, em `mentoria-agente edital --ate-nivel 4`: frase sem lugar é falta; item sem origem é invenção (01 §2).
- **As matérias têm as questões e o valor do quadro de provas, e a soma dá o total da prova?** E a nota mínima está no cargo, e o "zero elimina" ou o mínimo por matéria, na nota da matéria (01 §2).
- **Os itens abertos ("fatos e notícias", "legislação pertinente") têm o recorte anotado na memória?** (01 §2.)
- **A ficha de regras em `memoria/edital.md` tem a prova, a eliminação, o desempate, as datas e a participação de cada matéria nos pontos?** O que o edital não diz fica "não consta" (01 §3).
- **A ficha do edital mostra primeiro o que o dono precisa ver?** A prova com a contagem, a duração, a eliminação e as próximas datas que pedem algo dele, não as que já passaram (01 §3). `mentoria-agente editais` mostra o edital com a ficha.
- **O plano de etapas cobre todos os dias, do início dos estudos à véspera da prova, sem buraco?** `mentoria-agente evolucao --secao plano_etapas` mostra cada etapa com o início, o fim e os dias; `mentoria-agente conferir --pedido N` não acusa `sem_plano_de_etapas`, `plano_de_etapas_incompleto` nem `plano_de_etapas_com_buraco` (01 §4).
- **A divisão das etapas faz sentido para este horizonte e este aluno?** A tabela de [05](../metodologias/05-referencias.md) §4 como ponto de partida, juntando etapas num prazo curto (01 §4).
- **A conta do tempo cabe?** O tempo do aluno (uns 80% do declarado, nos dias que ele marcou) contra o tamanho do edital; se não cabe, a conta e as saídas vão para o dono (01 §4).
- **A memória está em dia?** `memoria/plano.md` com as etapas, as datas e as razões; `memoria/estudante.md` com o tempo, os dias, a rotina e o idioma; o diário da sessão.
- **A mensagem é para o dono?** Curta, sem termos da ferramenta: o que o edital pede, a eliminação, as datas que pedem algo dele, as etapas com as datas, e que o próximo passo é montar a primeira etapa no Cronograma (01 §6).
