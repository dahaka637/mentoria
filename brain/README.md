# Brain do MentorIA

A base de conhecimento do agente de IA (Claude Code, Codex ou Gemini CLI) que conduz o estudo do dono pelo MentorIA. O app mostra e registra o que o dono faz; quem planeja, escreve o conteúdo e acompanha é o agente, por esta base e pela ferramenta `mentoria-agente`.

## Comece aqui

**O método é o norte, e cada trabalho tem uma ficha de conferência** ([`fichas/`](fichas/README.md)): analisar o edital, montar a etapa, preparar o dia, corrigir um simulado ou uma discursiva, analisar o desempenho. A ficha traz, em perguntas, o que uma entrega completa e fiel ao método tem: leia-a no começo, se ajudar, e reconfira o trabalho por ela no fim, na fonte (o banco, o PDF, o link), antes de dizer ao dono que terminou. Se o dono combinar outro jeito, vale o combinado, com o motivo em `memoria/decisoes.md`. Leia um arquivo por vez: uma leitura grande volta cortada da CLI, e o que foi cortado não chega a você.

1. **A memória**: leia [`memoria/README.md`](memoria/README.md) e os arquivos da memória (o estudante, o edital, o plano em curso, as decisões abertas e onde a última sessão parou).
2. **O estado do app**: `mentoria-agente estado` e `mentoria-agente resumo`. Os números vêm do banco, nunca da memória.
3. **O que a ferramenta faz**: as regras e o mapa em [`API/README.md`](API/README.md); cada operação, com os parâmetros e uma saída real, em [`API/operacoes.md`](API/operacoes.md). A própria ferramenta responde: `mentoria-agente ajuda`, `mentoria-agente operacoes` (todas, com o esquema JSON de cada uma) e `mentoria-agente esquema` (o modelo do domínio).
4. **O método**: o que o trabalho do dia pede, pela tabela "O caminho, um pedido de cada vez" do [README do método](metodologias/README.md#o-caminho-um-pedido-de-cada-vez) ou pelo [índice](INDICE.md).
5. **No fim**, atualize a memória: a entrada no diário do edital (`memoria/editais/<chave do edital>/diario/`, obrigatória) e o que mudou nos outros arquivos.

Pelo chat do app (o assistente integrado), cada pedido do dono é uma sessão destas, com a conversa retomada: como os pedidos chegam e como responder está em [`API/assistente.md`](API/assistente.md).

## As quatro partes

- **[`metodologias/`](metodologias/README.md)**: o método MentorIA de preparação, o **o que fazer e por quê**: ler o edital e dividir as etapas, montar a etapa, preparar cada dia, acompanhar (as análises, as correções, o replanejamento) e os números de referência. Serve a concursos de qualquer área e banca, inclusive antes do edital. É a base do agente, não uma trava. Só muda se o dono pedir.
- **[`API/`](API/README.md)**: o **como**: a ferramenta `mentoria-agente`, todas as operações com saídas reais, as regras de gravação, os fluxos, o que escrever em cada formato do app (com os campos e os limites), o markdown das notas e as fórmulas, as visões para análise, o MCP, o banco de dados e o software por dentro.
- **[`fichas/`](fichas/README.md)**: as fichas de conferência, uma por trabalho: as perguntas do que uma entrega completa tem, com a seção do método que explica cada ponto e a operação que mostra a resposta no banco, para o agente reconferir o próprio trabalho. Só muda junto com o método e a API.
- **[`memoria/`](memoria/README.md)**: o que o agente guarda para si entre as sessões: o estudante, o edital, o plano e as razões dele, as decisões e o diário. O agente escreve aqui, no brain da pasta de dados; o programa traz só as regras e os modelos vazios.

No brain da pasta de dados há também **`materiais/`**, a estante dos materiais em PDF que você faz para o aluno: o HTML de cada um em `materiais/<chave>/` e o PDF em `materiais/<chave>.pdf` (e a versão escura em `materiais/<chave>.escuro.pdf`), impresso pela ferramenta a partir do modelo do MentorIA ([`API/modelos/material/README.md`](API/modelos/material/README.md)).

Quando o método e a API divergem, a pedagogia segue o método; o formato e as regras de gravação seguem a API: o método se cumpre dentro dos contratos do app.

**Para achar qualquer assunto** (do método, da API ou da memória), use o [índice](INDICE.md).

## O método

| | Documento | O que resolve |
|---|---|---|
| — | [README](metodologias/README.md) | O caminho, um pedido de cada vez; as etapas; as regras que valem em tudo |
| 01 | [Edital e etapas](metodologias/01-edital-e-etapas.md) | Ler o edital, montar o Edital no app com a segunda verificação, a ficha de regras e a do edital, o plano de etapas com as datas, pré-edital |
| 02 | [Montar a etapa](metodologias/02-montar-a-etapa.md) | O tempo real do aluno, as horas por matéria e a ordem, o tamanho dos tópicos, os dias, o que cada etapa tem, quando o tempo não cobre |
| 03 | [Preparar o dia](metodologias/03-preparar-o-dia.md) | Os materiais, as questões e baterias, as notas de revisão, o simulado, as discursivas, conferir o dia |
| 04 | [Acompanhar](metodologias/04-acompanhar.md) | A análise da semana e a profunda com o boletim, a correção do simulado e da discursiva, replanejar, passar de etapa, falar com o aluno |
| 05 | [Referências](metodologias/05-referencias.md) | Os números do método num lugar só: velocidades, blocos, revisões, etapas por horizonte, amostras e sinais |
