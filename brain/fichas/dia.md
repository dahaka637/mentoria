# Conferência: preparar o dia

A entrega: cada bloco do dia com o conteúdo do tipo dele, para o aluno estudar sem procurar nada ([03](../metodologias/03-preparar-o-dia.md)). No "Antecipar o dia", o dia de amanhã vem para hoje primeiro (`mentoria-agente dia antecipar`) e os dias seguintes se ajustam (`mentoria-agente cronograma deslocar`, com `--simular` antes; [conteudo/plano.md](../API/conteudo/plano.md), "Antecipar o dia").

- **Nenhum bloco ficou aguardando?** `mentoria-agente conferir --dia AAAA-MM-DD` sem `bloco_aguarda`, `material_sem_duracao` nem `video_indisponivel` (03 §7).
- **Cada material está em português do Brasil e no nível do cargo e do aluno?** Lido do banco (`mentoria-agente material CHAVE`), contra `memoria/estudante.md`; outro idioma só se o edital cobra a língua ou o aluno pediu (03 §2).
- **Cada link abre e leva ao que o título diz?** (03 §2.)
- **A profundidade dos materiais é a que o tempo até a prova permite?** Num prazo longo, cursos completos e playlists inteiras, aula por aula; num curto, o essencial (03 §2).
- **A duração de cada material é a do trecho que o aluno vai usar, e a soma bate com os minutos do bloco?** Um livro de 200 páginas não leva 10 minutos; a `conferir --dia` avisa quando a soma foge do bloco (03 §2).
- **O estudado dos dias anteriores bate com o que o aluno fez?** O bloco de teoria ou de leitura concluído já marcou os tópicos dele (as `mudancas` com `"plano": true`); o que ele estudou fora do plano e contou, marque com `topico marcar`, e o que não ficou, desmarque.
- **A apostila que você fez, se o dia tem uma, está impressa e cadastrada por capítulo?** `mentoria-agente material pdf CHAVE` sem erro, as duas versões conferidas página a página; cada capítulo é um material com o título, o item e a duração dele, no bloco que o estuda ([conteudo/materiais.md](../API/conteudo/materiais.md), "Materiais feitos por você").
- **As questões são do conteúdo do tópico, no formato da banca, com o gabarito e a explicação conferidos?** Nada sobre "como estudar"; a origem na ordem do 03 §3; uma amostra resolvida de novo às cegas.
- **Cada bateria é do tamanho do bloco e só deste bloco?** Uma bateria não se repete em vários blocos ([05](../metodologias/05-referencias.md) §5; 03 §3).
- **A nota é a base completa do tópico, conferida na fonte, com perguntas de recuperação?** Ela dá o conhecimento para responder às últimas questões do tópico (até umas 100), e, numa revisão, cresceu com as que o aluno fez desde a última versão (03 §4).
- **O simulado, se o dia tem, está no formato do edital e com questões inéditas?** As questões por matéria, o tempo, a pontuação; dois simulados nunca repetem questões (03 §5).
- **O dia cabe no tempo do aluno e faz sentido lido na ordem?** `mentoria-agente dia AAAA-MM-DD`, como o aluno vai ver (03 §7).
- **A mensagem é para o dono?** O que o dia traz, em duas ou três linhas, e o que ficou de fora e por quê.
