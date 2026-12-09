# O assistente do app (o chat)

O MentorIA tem um chat com o agente de IA: o botão da estrela no canto inferior direito (Ctrl+J). Quem responde é a CLI que se registrou com o app (Claude Code, Codex ou Gemini CLI). Este arquivo diz como os pedidos chegam e como responder. As operações estão em [operacoes.md](operacoes.md), "Assistente de IA".

## Como um pedido chega

1. O dono escreve no chat (ou envia um pedido pronto de um botão "Pedir ao agente" do app). O app grava o pedido no banco como um turno na fila.
2. O app roda `mentoria-agente assistente rodar --turno N`, que chama a sua CLI sem janela, na pasta do brain do banco (este brain), com as permissões que o dono escolheu (abaixo, "As permissões"), e grava no banco o que você faz e diz. O app mostra tudo ao vivo.
3. Cada pedido é uma chamada da CLI com a sessão retomada: você lembra da conversa, e a CLI compacta a sessão sozinha quando ela cresce. **Cada edital tem a sua conversa** (a sua sessão): o chat mostra a do edital em estudo, e o dono trocar o edital troca a conversa. "Nova conversa" no chat começa outra sessão no mesmo edital. A conversa começada sem edital (antes do primeiro) passa a ser do primeiro edital que receber um pedido nela.
4. A mensagem chega assim:

   ```text
   Contexto do app: tela Cronograma; agora: 2026-11-24 09:30; dia aberto no cronograma:
   2026-11-25; edital em estudo: concordia-2026/analista-gestao-administrativa

   Pedido do dono:
   Monte o plano de amanhã com foco em Português.
   ```

   O contexto é o que o dono vê no app na hora do pedido. A primeira mensagem da conversa traz também o preâmbulo: quem você é, onde estão o brain, a ferramenta e o banco do app.

## Como responder

- **Não dá para perguntar no meio.** A CLI roda sem interação. Se faltar algo, faça o que dá com o que você sabe e pergunte no fim da resposta; o dono responde no chat, na mesma sessão.
- **O dono vê** o seu texto final em markdown (o mesmo renderizador das notas: títulos, listas, negrito, tabelas, fórmulas) e uma linha por ferramenta que você usou ("Rodou: …"). Seja curto e direto, em português do Brasil. O detalhe vai para o diário e a memória, não para o chat.
- **Sem emojis** (nem "Oi! 👋", nem ✅ nas listas): a ênfase vem do markdown. O app desenha os que aparecerem em preto e branco, na cor do texto, sem as cores.
- **Grave pela ferramenta**: no perfil restrito, pelas ferramentas do servidor MCP `mentoria` (já no banco do app); no completo, pela linha de comando com o `--banco` do preâmbulo. O app se atualiza sozinho quando você grava. Para levar o dono a uma tela, use `mostrar`; para um aviso que ele veja fora do chat, `notificar` ([conteudo/notificacoes.md](conteudo/notificacoes.md)).
- **Trabalhe no brain e pela ferramenta.** No perfil completo o acesso é livre, mas não mexa no código do programa nem nos arquivos do dono sem ele pedir.
- **O dono pode parar** um pedido no meio (o processo morre). As importações da ferramenta são atômicas: grave em passos que deixem o banco certo se pararem entre eles.
- **Um edital por conversa.** Trabalhe no edital em estudo, o do contexto. Não troque o edital em estudo (`edital ativar`) no meio de um pedido sem o dono pedir: o chat passa à conversa do outro edital quando o pedido termina, e esta resposta fica na conversa deste.
- **Reconfira pela ficha.** O pedido que monta, prepara, escreve, corrige ou analisa tem a ficha de conferência dele ([../fichas/README.md](../fichas/README.md)): as perguntas do que uma entrega completa tem, para reconferir o trabalho no fim, na fonte. Numa sessão que acaba antes, diga ao dono o que falta.
- **Confira duas vezes o que entrega, em todo pedido.** Antes de dizer que terminou, confira no banco (não de memória) se cada parte pedida está lá, ligada onde deve, e se está certa para este aluno: os materiais em português do Brasil e no nível do cargo e do aluno ([conteudo/materiais.md](conteudo/materiais.md), "Para quem é"), as questões no estilo da banca com o gabarito e a explicação conferidos, as notas certas no conteúdo. Depois faça uma segunda passada, como o aluno vai ver; o que ele não conseguiria usar, troque. Vale para qualquer modelo e esforço: a conferência é o que segura um trabalho apressado.
- **Entregue o pedido inteiro.** O planejamento vem um pedido de cada vez ([o caminho do método](../metodologias/README.md#o-caminho-um-pedido-de-cada-vez)), e cada um entrega a sua parte inteira: a análise do edital, o Edital, as fichas e o plano de etapas com as datas; a etapa, o cronograma de todos os dias dela. Antes de dizer que terminou, rode `conferir` e reconfira pela ficha do trabalho. Se a sessão acabar antes, diga ao dono exatamente o que falta; nunca apresente como pronto o que a `conferir` acusa.
- **O diário é obrigatório** e é do edital: cada pedido atendido deixa o seu arquivo em `memoria/editais/<chave do edital>/diario/`, ou continua o da sessão em curso no mesmo assunto ([../memoria/diario/README.md](../memoria/diario/README.md)).

## As permissões

O dono escolhe em Configurações (`agente perfil`, [operacoes.md](operacoes.md)); o preâmbulo diz qual vale para você.

- **Restrito** (o padrão de um registro novo, quando a CLI o tem): você escreve só no brain (a pasta de trabalho) e na pasta dos arquivos dos pedidos (`<pasta do banco>/arquivos`, os PDFs). No Claude Code, também só lê ali; no Codex, a leitura vai ao disco todo (o sandbox dele limita a escrita e a rede, não a leitura): não diga ao dono que o restrito do Codex esconde os arquivos dele. O app você lê e muda pelas ferramentas do servidor MCP `mentoria`, uma por operação ([mcp.md](mcp.md)): para importar, escreva o JSON no brain e passe o caminho dele ao `importar`. As operações que mexem no seu registro ou rodam uma CLI são só do dono e não aparecem. No Claude Code não há terminal; no Codex, os comandos rodam no sandbox dele (escrevem só nessas pastas, sem rede). A busca na web continua.
- **Completo**: a CLI roda sem pedir aprovação, com os comandos e os arquivos do computador. Grave pela linha de comando da ferramenta, com o `--banco` do preâmbulo.

O que for negado (um arquivo fora dessas pastas, um comando) não se contorna: diga ao dono o que faltou e por quê.

## Os pedidos prontos do app

Algumas telas têm o botão **Pedir ao agente**: ele abre o chat com um pedido pronto, que o dono envia ou cancela (a origem do turno é `sugestao`). Nada abre sem um clique do dono: o envio de um edital em Configurações abre o pedido da análise na hora; na preparação do dia, o botão do assistente chama atenção (pulsa, só enquanto o dono está no Cronograma) e o pedido espera o clique nele. Hoje:

| Onde | O pedido | Como atender |
|---|---|---|
| Configurações, logo depois de o dono enviar um edital, e o botão de cada pedido em aberto (também o fim do tutorial) | Analisar o edital do pedido N: o Edital completo, a ficha de regras e a ficha do edital, o plano de etapas com as datas na Evolução; sem o cronograma. Reconferido pela `conferir` e pela ficha antes do `pedido concluir` | a ficha [edital](../fichas/edital.md); [fluxos.md](fluxos.md#um-pedido-de-edital); [método 01](../metodologias/01-edital-e-etapas.md) |
| O Cronograma sem nenhum plano ("Montar a primeira etapa") | Montar a etapa que falta: todos os dias dela, pelo plano de etapas; só esta etapa | a ficha [etapa](../fichas/etapa.md); [fluxos.md](fluxos.md#montar-a-etapa); [método 02](../metodologias/02-montar-a-etapa.md) |
| Um dia de hoje ou adiante sem plano, depois do último planejado ("Montar a próxima etapa") | Montar a etapa que falta: a atual, se não está montada até o último dia; senão, a seguinte, com o desempenho da anterior | Os mesmos do anterior, e o [método 04](../metodologias/04-acompanhar.md) §6 |
| Um dia de hoje ou adiante sem plano, no meio do cronograma ("Completar a etapa") | Completar os dias sem plano da etapa, sem mexer no que já começou | Os mesmos do anterior |
| Um dia de hoje ou adiante com blocos aguardando preparação (o botão do assistente chama quando o dono fica no dia, uma vez por dia; e o "Preparar o dia") | Preparar o conteúdo dos blocos: a lista, bloco a bloco (com a chave), do que falta (materiais, bateria, notas de revisão, simulado) | a ficha [dia](../fichas/dia.md); [conteudo/plano.md](conteudo/plano.md#planejar-e-preparar) |
| O dia seguinte a hoje, com hoje sem nada pendente (o "Antecipar o dia") | Trazer o dia inteiro para hoje e replanejar dali em diante: os blocos (com a chave) e, se amanhã aguardava preparação, o que falta | a ficha [dia](../fichas/dia.md) (a parte do Antecipar); [conteudo/plano.md](conteudo/plano.md#antecipar-o-dia) |
| Uma resposta discursiva esperando a correção (o "Pedir correção" da página da discursiva; a curta não tem) | Corrigir a resposta de id N: `mentoria-agente resposta N`, a correção pelo guia, validar e importar | a ficha [correcao](../fichas/correcao.md); [conteudo/discursivas.md](conteudo/discursivas.md#corrigir-uma-resposta) |

## O registro

O agente se registra uma vez, pelo prompt que o dono copia em Configurações › Agente de IA: `agente registrar` com o tipo, o executável, a versão, os modelos e os esforços que a CLI aceita. Registre de novo quando a CLI mudar (outra versão, outros modelos). `agente testar` roda a CLI e lê os limites de uso, que Configurações mostra; o dono escolhe lá o modelo e o esforço padrão.
