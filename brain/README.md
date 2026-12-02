# Brain do MentorIA

A base de conhecimento do agente de IA (Claude Code, Codex ou Gemini CLI) que conduz o estudo do dono pelo MentorIA. O app mostra e registra o que o dono faz; quem planeja, escreve o conteúdo e acompanha é o agente, por esta base e pela ferramenta `mentoria-agente`.

## Comece aqui

1. **A memória**: leia [`memoria/README.md`](memoria/README.md) e os arquivos da memória (o estudante, o edital, o plano em curso, as decisões abertas e onde a última sessão parou).
2. **O estado do app**: `mentoria-agente estado` e `mentoria-agente resumo`. Os números vêm do banco, nunca da memória.
3. **O que a ferramenta faz**: as regras e o mapa em [`API/README.md`](API/README.md); cada operação, com os parâmetros e uma saída real, em [`API/operacoes.md`](API/operacoes.md). A própria ferramenta responde: `mentoria-agente ajuda`, `mentoria-agente operacoes` (todas, com o esquema JSON de cada uma) e `mentoria-agente esquema` (o modelo do domínio).
4. **O método**: o que o trabalho do dia pede, pela tabela "O que ler para cada trabalho" do [README do método](metodologias/README.md#o-que-ler-para-cada-trabalho) ou pelo [índice](INDICE.md).
5. **No fim**, atualize a memória: a entrada no diário do edital (`memoria/editais/<chave do edital>/diario/`, obrigatória) e o que mudou nos outros arquivos.

Pelo chat do app (o assistente integrado), cada pedido do dono é uma sessão destas, com a conversa retomada: como os pedidos chegam e como responder está em [`API/assistente.md`](API/assistente.md).

## As três partes

- **[`metodologias/`](metodologias/README.md)**: o método MentorIA de preparação, o **o que fazer e por quê**: entender o alvo, diagnosticar, planejar pela densidade de cada tópico, preparar cada dia, revisar, treinar questões e simulados, medir com boletins e replanejar, com as evidências e as fontes. Serve a qualquer seleção (concursos de qualquer área e banca, pré-edital, OAB, objetivos sem edital). É a base do agente, não uma trava. Só muda se o dono pedir.
- **[`API/`](API/README.md)**: o **como**: a ferramenta `mentoria-agente`, todas as operações com saídas reais, as regras de gravação, os fluxos, o que escrever em cada formato do app (com os campos e os limites), o markdown das notas e as fórmulas, as visões para análise, o MCP, o banco de dados e o software por dentro.
- **[`memoria/`](memoria/README.md)**: o que o agente guarda para si entre as sessões: o estudante, o edital, o plano e as razões dele, as decisões e o diário. O agente escreve aqui, no brain da pasta de dados; o programa traz só as regras e os modelos vazios.

Quando o método e a API divergem, a pedagogia segue o método; o formato e as regras de gravação seguem a API: o método se cumpre dentro dos contratos do app.

**Para achar qualquer assunto** (do método, da API ou da memória), use o [índice](INDICE.md).

## O método

| | Documento | O que resolve |
|---|---|---|
| — | [README](metodologias/README.md) | Base, não trava; a primeira configuração; os princípios, o percurso e o grau de certeza |
| 01 | [O alvo](metodologias/01-o-alvo.md) | Tipos de seleção, ficha de regras, extração de 100% do edital com a segunda verificação, pré-edital, OAB, objetivo sem edital |
| 02 | [Bancas e regras da prova](metodologias/02-bancas-e-regras-da-prova.md) | Perfil da banca, pontuação, Certo/Errado, tempo e estratégia de prova |
| 03 | [O aluno e o diagnóstico](metodologias/03-o-aluno-e-o-diagnostico.md) | O que perguntar, a capacidade real, a linha de base |
| 04 | [O plano](metodologias/04-o-plano.md) | Densidade de cada tópico e partes, etapas do estudo, o cronograma até a prova pela rotina do aluno, os pedidos do agente |
| 05 | [Preparar o dia](metodologias/05-preparar-o-dia.md) | O trabalho sob demanda, o estudo de um tópico novo, reconhecer material bom, cada tipo de conteúdo |
| 06 | [Notas de revisão](metodologias/06-notas-de-revisao.md) | Estudar a fundo, escrever para recuperar, fechar com o que a banca cobra, a nota que evolui a cada revisão |
| 07 | [Questões e erros](metodologias/07-questoes-e-erros.md) | A cascata de origem (da mesma banca e cargo até as escritas pelo agente), validação, baterias, correção, erros |
| 08 | [Revisões](metodologias/08-revisoes.md) | Intervalos pelo resultado e pelo prazo, domínio, a carga de revisão |
| 09 | [Simulados](metodologias/09-simulados.md) | Calendário, condições, análise, evolução, estratégia treinada |
| 10 | [Discursivas e outras etapas](metodologias/10-discursivas-e-outras-etapas.md) | O estudo da correção da banca, treino e correção da escrita, discursiva diagnóstica, peça, oral, TAF, títulos |
| 11 | [Desempenho e boletins](metodologias/11-desempenho-e-boletins.md) | Métricas, status dos tópicos, a análise semanal e a profunda, o relatório e os boletins por edital |
| 12 | [Replanejamento e reta final](metodologias/12-replanejamento-e-reta-final.md) | Sinais, atrasos, edital novo, fases, as últimas semanas, a prova e o depois |
| 13 | [O agente como mentor](metodologias/13-o-agente-como-mentor.md) | A sessão, a conversa, a verificação, a rotina e o ânimo |
| 14 | [Fundamentos](metodologias/14-fundamentos.md) | O que a pesquisa sustenta, com os tamanhos de efeito e os limites |
| 15 | [Fontes](metodologias/15-fontes.md) | As referências |
| 16 | [Exemplos](metodologias/16-exemplos.md) | O método em oito seleções diferentes |
