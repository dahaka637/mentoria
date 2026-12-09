# Conferência: a análise de desempenho

A entrega: o que os números do período dizem, com a amostra, e o que muda no plano. A da semana é curta; a profunda (a cada 4 semanas e no fim de cada etapa) tem o boletim ([04](../metodologias/04-acompanhar.md) §1 e §2).

- **Os números saíram do banco, cada um com a amostra?** `mentoria-agente desempenho`, `mentoria-agente evolucao`, `mentoria-agente topicos --ordenar acerto`; menos de 8 questões não dizem nada ([05](../metodologias/05-referencias.md) §6).
- **A adesão está medida?** Os blocos e as horas feitos contra os planejados no período (04 §1).
- **Os tópicos fracos estão nomeados?** Acerto abaixo de 60% com amostra, e as revisões vencidas (04 §1).
- **Na análise profunda, os boletins anteriores foram lidos, e este continua a série?** Os mesmos números, comparáveis, e o veredito das hipóteses e das decisões antigas (`memoria/editais/<chave>/boletins/`; 04 §2).
- **Os ajustes estão no plano, com data?** Até 3 na análise da semana; os da profunda nos dias certos do cronograma (04 §1 e §2).
- **Se o plano saiu do lugar, o replanejamento foi ensaiado e conferido?** `mentoria-agente cronograma deslocar` ou `cronograma realocar` com `--simular` antes de gravar; cada aviso do relatório com uma decisão; nenhum atrasado sem decisão no fim (`relatorio.atrasados`); o plano de etapas regravado se o fim da etapa mudou (04 §5; [conteudo/plano.md](../API/conteudo/plano.md), "Replanejar e realocar").
- **A etapa acabou?** Se sim, a análise aponta o foco da próxima e o dono é chamado a pedir "Montar a próxima etapa" (04 §6).
- **O relatório está na Evolução, e o boletim na memória?** ([conteudo/observacoes.md](../API/conteudo/observacoes.md); 04 §2.)
- **A mensagem é para o dono?** De 2 a 4 números com a amostra, o que melhorou, o que preocupa e o que muda, falando da tarefa e não da pessoa (04 §7).
