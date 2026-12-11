# Índice do brain

Onde está cada assunto: o método (`metodologias/`), a API do app (`API/`), as fichas de conferência (`fichas/`) e a memória (`memoria/`). Procure pela palavra (Ctrl+F) e vá direto à seção. As remissões "§N" são as seções numeradas de cada documento. A visão geral está no [README](README.md); a do método, em [metodologias/README.md](metodologias/README.md).

## Começar

- O caminho, um pedido de cada vez; as etapas; as regras que valem em tudo → [README do método](metodologias/README.md)
- Os números de referência (velocidades, blocos, revisões, etapas por horizonte, amostras e sinais) → [05](metodologias/05-referencias.md)
- Reconferir um trabalho pela ficha de conferência → [fichas/README.md](fichas/README.md); o que falta na entrega, no banco → [API/operacoes.md](API/operacoes.md#conferir)
- A ficha de cada pedido: analisar o edital → [fichas/edital.md](fichas/edital.md); montar a etapa → [fichas/etapa.md](fichas/etapa.md); preparar o dia → [fichas/dia.md](fichas/dia.md); corrigir um simulado ou uma discursiva → [fichas/correcao.md](fichas/correcao.md); a análise da semana e a profunda → [fichas/analise.md](fichas/analise.md)
- A ferramenta `mentoria-agente`: regras, o que é estável, a primeira sessão → [API/README.md](API/README.md)
- Os pedidos que chegam pelo chat do app → [API/assistente.md](API/assistente.md)

## Analisar o edital

- Ler o edital: cronograma, quadro de provas, eliminação, desempate, outras etapas, anexo, retificações → [01](metodologias/01-edital-e-etapas.md) §1
- Montar o Edital no app: literal e completo, listas corridas, itens abertos, normas, números, a segunda verificação → [01](metodologias/01-edital-e-etapas.md) §2; [API/conteudo/edital.md](API/conteudo/edital.md)
- A ficha de regras (`memoria/edital.md`), a participação de cada matéria nos pontos e a ficha do edital → [01](metodologias/01-edital-e-etapas.md) §3; [API/conteudo/ficha.md](API/conteudo/ficha.md)
- O plano de etapas: as quatro etapas, a divisão dos dias, as datas, a capacidade do aluno, se o edital cabe → [01](metodologias/01-edital-e-etapas.md) §4; os percentuais por horizonte → [05](metodologias/05-referencias.md) §4
- Pré-edital e a chegada do edital → [01](metodologias/01-edital-e-etapas.md) §5
- O que dizer ao dono → [01](metodologias/01-edital-e-etapas.md) §6
- Gravar o edital, a ficha e as datas das etapas → [API/fluxos.md](API/fluxos.md) ("Um pedido de edital"); [API/conteudo/observacoes.md](API/conteudo/observacoes.md)

## Montar a etapa (o cronograma)

- O que ler antes de montar → [02](metodologias/02-montar-a-etapa.md) §1
- O tempo real do aluno, a capacidade por dia, a folga → [02](metodologias/02-montar-a-etapa.md) §2
- Horas por matéria, ordem, pré-requisitos → [02](metodologias/02-montar-a-etapa.md) §3
- **O tamanho de cada tópico e as partes** → [02](metodologias/02-montar-a-etapa.md) §4; as velocidades de leitura → [05](metodologias/05-referencias.md) §1
- Montar os dias: os fixos, o estudo, as questões, as revisões, conferir cada dia → [02](metodologias/02-montar-a-etapa.md) §5; as durações dos blocos → [05](metodologias/05-referencias.md) §2
- O intervalo das revisões → [02](metodologias/02-montar-a-etapa.md) §5; [05](metodologias/05-referencias.md) §3
- O que cada etapa tem (estudo teórico, revisão e questões, simulados, revisão final) → [02](metodologias/02-montar-a-etapa.md) §6
- **Quando o tempo não cobre** (demanda contra capacidade, o que cortar e o que não) → [02](metodologias/02-montar-a-etapa.md) §7
- Gravar e conferir o cronograma → [02](metodologias/02-montar-a-etapa.md) §8; [API/conteudo/plano.md](API/conteudo/plano.md)

## Preparar o dia

- A ordem do trabalho; preparar de 1 a 3 dias antes → [03](metodologias/03-preparar-o-dia.md) §1
- Materiais: idioma, nível, fonte, link aberto, duração real → [03](metodologias/03-preparar-o-dia.md) §2; gravar → [API/conteudo/materiais.md](API/conteudo/materiais.md); fazer o material em PDF → [API/modelos/material/README.md](API/modelos/material/README.md)
- Questões e baterias: de onde vêm, como validar, o tamanho, a composição → [03](metodologias/03-preparar-o-dia.md) §3; gravar → [API/conteudo/questoes.md](API/conteudo/questoes.md)
- Notas de revisão → [03](metodologias/03-preparar-o-dia.md) §4; gravar → [API/conteudo/notas.md](API/conteudo/notas.md)
- Simulado e linha de base → [03](metodologias/03-preparar-o-dia.md) §5; [API/conteudo/questoes.md](API/conteudo/questoes.md) ("Simulados")
- Discursivas → [03](metodologias/03-preparar-o-dia.md) §6; [API/conteudo/discursivas.md](API/conteudo/discursivas.md)
- Conferir o dia como o aluno vê → [03](metodologias/03-preparar-o-dia.md) §7

## Acompanhar

- A análise da semana → [04](metodologias/04-acompanhar.md) §1
- A análise profunda, a amostra, o status dos tópicos, os sinais de replanejamento, o boletim e o relatório na Evolução → [04](metodologias/04-acompanhar.md) §2; [API/conteudo/observacoes.md](API/conteudo/observacoes.md)
- Amostras e sinais, em números → [05](metodologias/05-referencias.md) §6
- Corrigir o simulado → [04](metodologias/04-acompanhar.md) §3
- Corrigir a discursiva → [04](metodologias/04-acompanhar.md) §4; [API/conteudo/discursivas.md](API/conteudo/discursivas.md)
- Dia perdido, adesão baixa, atraso, adiantamento, retificação → [04](metodologias/04-acompanhar.md) §5
- Passar de etapa → [04](metodologias/04-acompanhar.md) §6
- Falar com o aluno → [04](metodologias/04-acompanhar.md) §7
- Consultas SQL e visões → [API/analise.md](API/analise.md); [API/banco-de-dados.md](API/banco-de-dados.md)

## Memória

- As regras e os arquivos da memória → [memoria/README.md](memoria/README.md)
- O diário de cada sessão → [memoria/diario/README.md](memoria/diario/README.md)
- Decisões (o modelo de registro) → [memoria/decisoes.md](memoria/decisoes.md)
- Onde fica cada coisa: a ficha de regras e a tabela de tamanho dos tópicos em `memoria/edital.md`; o plano de etapas, a conta da capacidade e as razões em `memoria/plano.md`; o aluno em `memoria/estudante.md`; os boletins em `memoria/editais/<chave>/boletins/`

## O app por dentro

- A ferramenta: a chamada, as opções, a saída, os códigos de saída, o app aberto → [API/ferramenta.md](API/ferramenta.md)
- Operações da ferramenta, com saídas reais → [API/operacoes.md](API/operacoes.md)
- Fluxos de ponta a ponta → [API/fluxos.md](API/fluxos.md)
- Glossário dos nomes e números → [API/glossario.md](API/glossario.md)
- Formatos de arquivo, ordem de importação e o que ela devolve → [API/conteudo/README.md](API/conteudo/README.md)
- O markdown das notas, as fórmulas e os gráficos → [API/conteudo/markdown.md](API/conteudo/markdown.md)
- Os ícones que um arquivo pode citar → [API/icones.txt](API/icones.txt)
- O app pela linha de comando, as capturas, onde ficam os dados → [API/outras-ferramentas.md](API/outras-ferramentas.md)
- Notificações ao dono; personalização → [API/conteudo/notificacoes.md](API/conteudo/notificacoes.md); [API/conteudo/personalizacao.md](API/conteudo/personalizacao.md)
- MCP; o software e o banco por dentro → [API/mcp.md](API/mcp.md); [API/arquitetura.md](API/arquitetura.md); [API/banco-de-dados.md](API/banco-de-dados.md)
