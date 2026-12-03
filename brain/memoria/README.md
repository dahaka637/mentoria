# Memória do agente

O que o agente precisa lembrar entre sessões e que o banco não guarda. A memória é a mesma para todos os agentes (Claude, Codex, Gemini): quem chega depois retoma o trabalho daqui, sem depender da conversa anterior. É o que o [método](../metodologias/README.md) pede que fique guardado entre uma sessão e outra.

## Arquivos

| Arquivo | O que guarda |
|---|---|
| [`estudante.md`](estudante.md) | Quem é o dono como estudante: base anterior, rotina, disponibilidade por tipo de dia, compromissos, recursos, preferências e dificuldades de execução |
| [`edital.md`](edital.md) | O alvo: o concurso, as etapas e as datas, os mínimos e os pesos, e a leitura estratégica (o que pesa mais e por quê) |
| [`plano.md`](plano.md) | A estratégia em curso: a etapa, as prioridades e as razões delas, as revisões e avaliações previstas e a próxima reavaliação |
| [`decisoes.md`](decisoes.md) | Uma entrada por decisão do mentor (o que registrar: método, 04 §5), a mais nova em cima |
| `editais/<chave do edital>/diario/` | O diário do edital: um arquivo por sessão (obrigatório), com o pedido, o que foi feito, o que se descobriu e o que ficou em aberto ([as regras](diario/README.md)) |
| `editais/<chave do edital>/boletins/` | Os boletins de desempenho do edital, um por análise profunda (a cada 4 semanas e no fim de cada etapa) e por evento (`AAAA-MM-DD-<tipo>.md`), no modelo do método ([04 — Acompanhar](../metodologias/04-acompanhar.md), §2): registro para comparar ao longo do tempo, nunca reescrito |
| [`diario/`](diario/README.md) | As regras do diário e as sessões que não são de edital nenhum (a configuração do assistente, antes do primeiro edital) |

Quando um assunto não couber num desses arquivos, crie outro e liste-o aqui. Exemplo: um arquivo `materias/<chave>.md` para uma matéria com histórico longo.

## Regras

1. **Os números vêm do banco.** Progresso, acertos, questões feitas, materiais, notas e o plano gravado se leem pelo `mentoria-agente` ([`brain/API/`](../API/README.md)). A memória guarda o que o banco não tem: o que o dono disse, as razões, as hipóteses, as decisões e o que ficou combinado. Para citar um número, diga a data e a operação de onde ele veio.
2. **Marque a origem de cada informação:**
   - *(declarado)*: o dono disse;
   - *(observado)*: visto no app ou no banco, com a data;
   - *(inferido)*: hipótese do agente, com o que a confirmaria ou derrubaria.
3. **Datas absolutas** (22/11/2026), nunca "ontem" ou "semana que vem".
4. **Curto e atual.** Atualize no lugar o que mudou e tire o que deixou de valer: a história fica no diário e no git. Não copie a conversa.
5. **Não invente para preencher.** Um campo sem informação fica vazio (método, 02 §1). Também não pergunte ao dono o que já está aqui ou no banco.
6. **Reconfira pela ficha:** a sessão que monta, prepara, escreve, corrige ou analisa reconfere o trabalho no fim pela ficha de conferência dele ([`../fichas/README.md`](../fichas/README.md)), e o diário diz o que a conferência achou. **Em toda sessão**, obrigatoriamente, grave o arquivo dela no diário do edital, `editais/<chave do edital>/diario/` ([`diario/README.md`](diario/README.md)): cada pedido do chat do app é uma sessão. Atualize o que mudou nos outros arquivos; uma decisão que muda o plano vai para `decisoes.md`.
7. **Só o que o plano usa.** Nada de senhas, números de documento ou dados pessoais que não mudem uma decisão.
