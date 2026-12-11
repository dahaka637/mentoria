# Conferência: montar a etapa

- **As partes e as voltas estão explícitas?** No cronograma versão 2, cada tópico de teoria ou leitura declara parte e total (1 de 1 para inteiro); estudar de novo usa outra volta, retomar cita a origem. Confira com `mentoria-agente dia DATA` e `mentoria-agente topico CHAVE` ([plano](../API/conteudo/plano.md#voltas-e-versão-2)).

A entrega: o cronograma completo da etapa atual (ou da próxima, quando a anterior acabou), do primeiro ao último dia dela, pelo plano de etapas, pelo edital, pelo tamanho dos tópicos e pelo tempo do aluno ([02](../metodologias/02-montar-a-etapa.md)).

- **O cronograma cobre a etapa inteira, sem buraco?** `mentoria-agente conferir` não acusa `etapa_incompleta` nem `dias_sem_plano`; a folga é um dia com `"blocos": []` (02 §8).
- **Nenhum dia passa do tempo do aluno?** `mentoria-agente sql "SELECT data, sum(minutos) AS minutos FROM v_bloco WHERE NOT adicional GROUP BY data ORDER BY minutos DESC LIMIT 7"` contra a conta de `memoria/estudante.md` (02 §2).
- **O tempo de cada matéria acompanha o peso dela?** `mentoria-agente sql "SELECT * FROM v_andamento_materia"`; a de maior peso e as de habilidade desde os primeiros dias; a matéria com mínimo eliminatório nunca abaixo do peso (02 §3).
- **Os blocos têm o tamanho e o tipo certos?** Teoria e leitura de 40 a 90 minutos, sem blocos picados; um bloco, uma matéria; o estudo em `teoria` ou `leitura`, o `outro` só para o que não é estudo ([05](../metodologias/05-referencias.md) §2; 02 §5).
- **Na etapa teórica, todos os tópicos têm a primeira passada?** A `conferir` mostra os tópicos fora do plano; um tópico longo vai em partes, em dias diferentes (02 §4 e §6). Com tempo, a primeira passada é a fundo: o tamanho de cada tópico sai do material de profundidade, não da referência de prazo curto.
- **Há questões desde o primeiro dia, na proporção da etapa?** (02 §6; 05 §5.)
- **A primeira revisão de cada tópico vem de 1 a 3 dias depois do estudo?** Confira três ao acaso com `mentoria-agente topico <chave>` (02 §5; 05 §3).
- **Os fixos estão no lugar?** A triagem no começo da etapa teórica, os simulados e a correção, a análise da semana no último dia de estudo de cada semana, os prazos do edital como blocos curtos, as folgas (02 §5).
- **O conteúdo ficou para a preparação de cada dia?** O plano não cria materiais, questões nem simulados: os blocos aguardam a preparação (02 §5).
- **A etapa está declarada na Evolução, e as datas do plano de etapas continuam valendo?** Se mudaram, um relatório novo com as datas (02 §8; [04](../metodologias/04-acompanhar.md) §6).
- **Da segunda etapa em diante, o desempenho da anterior decidiu o foco?** Os tópicos fracos e o que ficou raso entram primeiro (04 §6).
- **A memória e a mensagem estão em dia?** `memoria/plano.md` com a etapa e as razões, o diário; ao dono, curto: o que vem nesta etapa e nesta semana e o que se espera dele; se o tempo não cobre, a conta e as saídas (02 §7 e §8).
