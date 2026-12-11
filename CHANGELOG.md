# Mudanças

Cada versão do MentorIA, da mais nova para a mais velha. A numeração e o que cada parte dela significa estão em [`docs/versoes.md`](docs/versoes.md).

## 0.6.0 — 2026-12-11

- O Edital marca sozinho o que você estudou: concluir um bloco de teoria ou leitura no Cronograma marca os tópicos dele. No estudo em partes, cada bloco soma sua parte; com todas, o tópico fica estudado. Antes, isso dependia de o agente lembrar de marcar.
- Ao atualizar, os blocos de estudo que você já concluiu marcam seus tópicos. O progresso anterior aparece no Edital.
- O estudo conta voltas: estudar um tópico inteiro de novo é outra volta, que também pode ser dividida em partes. O Edital mostra “Estudado ×2”, a próxima volta em andamento (“2ª volta · 1/3”) e quantos tópicos faltam na volta atual. Assuntos e matérias também contam quantas vezes foram concluídos. Revisão continua com sua própria conta.
- Os novos planos declaram cada parte e volta do estudo, e o app avisa quando o mesmo estudo aparece repetido por engano. Planos antigos continuam funcionando.
- Se você reabre um bloco, por exemplo desmarcando um material, sai a marca de estudo que dependia dele. O agente continua marcando o que você estudou fora do plano e corrigindo marcas erradas; suas marcações permanecem quando um bloco é reaberto.
- A confirmação de abertura após uma atualização tenta novamente quando a gravação do aviso é recusada temporariamente, evitando uma reversão indevida observada no Wine.

## 0.5.0 — 2026-12-11

- O agente faz apostilas em PDF para você: o conteúdo inteiro de um tópico ou de uma matéria do edital, de dezenas a centenas de páginas, como um livro de estudo, com partes e capítulos, o sumário, o cabeçalho com o capítulo em que você está, os marcadores para navegar, a letra da lei, tabelas, esquemas, gráficos, as questões de cada capítulo com o gabarito comentado, o glossário e o índice remissivo. Também faz materiais curtos, como resumos de lei e cadernos de questões. Eles aparecem em Materiais e no Cronograma como os outros, com uma estrela dourada no canto da prévia e "Feito pelo agente", e abrem no seu leitor de PDF no tema em que o MentorIA está: claro ou escuro. Para imprimir o PDF, o MentorIA usa o Chrome, o Chromium, o Edge ou o Brave do computador, sem abrir janela.
- Os emoji aparecem coloridos em todo o app (nas notas, nas questões, nas mensagens do agente, nos títulos): o ✅, o 💡, o 📌, os números como 1️⃣, os tons de pele, as figuras unidas e as bandeiras, como a 🇧🇷 (que saía como as duas letras). Os símbolos que são texto, como ✔, ➜ e ™, continuam na cor do texto.
- Nenhum caractere vira mais um quadrado vazio: setas, desenhos de caixa (├──), Braille, xadrez e os demais saem desenhados, e o de uma escrita que o app não tem (hebraico, árabe, chinês) sai como o símbolo do bloco dele.
- As notas ganharam desenhos feitos pelo agente: esquemas, fluxos, linhas do tempo e mapas, desenhados pelo próprio app nas cores da leitura, no tema claro e no escuro, com a legenda numerada como as figuras.
- Cartões de memória nas notas: a frente e, em "Mostrar verso", o verso. Os cartões seguidos formam um baralho, um de cada vez, com as setas para o anterior e o próximo (← e → pelo teclado).
- Testes nas notas, no formato da banca (Certo/Errado ou A a E): clique na alternativa e veja a certa, a sua e o comentário; "Refazer" volta ao começo.
- Lacunas no texto das notas: a palavra ou a expressão escondida numa caixa, com uma dica se o agente quiser, que aparece no clique.
- Mais marcações no texto das notas: palavras em cores com sentido (o vedado em vermelho, o permitido em verde, os prazos em âmbar), o marca-texto em cinco cores além do amarelo e etiquetas como "STF", "Súmula 473" e "Cai muito".
- O cartão que você deixou à vista, as respostas dos testes e as lacunas abertas ficam como estavam enquanto o app está aberto.
- Quando o agente refaz o cronograma (um atraso, um recomeço), os dias que já passaram não guardam mais os restos do plano antigo. O bloco que ele levou para outro dia ou descartou sai do dia de antes, junto do tempo previsto e da marca na faixa da semana, e o dia que fica sem nenhum aparece como um dia sem plano. A nota do agente nesse dia, que falava do plano antigo, também sai. Continua no dia o que tem estudo registrado nele, e o histórico completo fica guardado para as análises do agente.
- O "Próximo plano" de um dia vazio pula os dias que ficaram sem nada depois de um replanejamento.
- A ferramenta dos agentes ganhou a operação `material pdf`, que imprime o material do agente nas versões clara e escura, e o modelo das apostilas, com o guia de como escrevê-las; o markdown das notas aceita os desenhos (o bloco `svg`), os cartões (`[!cartao]`), os testes (`[!teste]`), as lacunas (`{{resposta::dica}}`) e as marcações (`[texto]{.tom}`).

## 0.4.0 — 2026-12-09

- O MentorIA se atualiza sozinho. Ao abrir, ele baixa a versão nova, confere que ela é mesmo do MentorIA (os arquivos do release vêm assinados) e a instala; se a versão nova não abrir, ele volta à de antes, com o estudo como estava. Numa conexão lenta, a abertura não espera: o download continua com o app aberto, e a versão entra na abertura seguinte. Depois, uma notificação curta avisa que ele foi atualizado. Desliga em Configurações, em "Procurar atualizações". Esta versão ainda se instala à mão, uma vez; dela em diante, as novas chegam sozinhas.
- O Windows ganhou um instalador: ele põe o MentorIA só para o seu usuário, sem pedir administrador, com o atalho no menu Iniciar (e, se quiser, na área de trabalho), e o registra em Aplicativos instalados, de onde ele é desinstalado. Desinstalar não apaga o estudo, que fica na pasta de dados.
- Marcações nas questões e nos simulados: o marca-texto, o lápis e a borracha, no rodapé das baterias (ao resolver, na correção, na revisão e na prática) e dos simulados (na prova e no resultado), com as cores e os tamanhos no painel de cada ferramenta. Cada marcação fica presa ao texto e o acompanha quando ele muda de lugar (depois de responder, numa janela de outra largura). Os traços da mesma ferramenta e cor que se tocam viram uma marcação só, sem tinta dobrada onde se cruzam, e a borracha a apaga inteira. O Ctrl+Z desfaz, e "Limpar tudo" tira todas de uma vez.
- Emoji e símbolos aparecem em todo o app: nas notas, nas questões, nas mensagens do agente e nos títulos, o ✔, o ✅, o 💡, o 1️⃣, o ☐, o ➜ e os demais, que viravam um quadrado vazio, saem desenhados em preto e branco, na cor do texto, como o resto da tela. A bandeira sai como as duas letras dela.
- Numa nota longa, com cem notas de rodapé ou mais, o número de cada uma não encosta mais no texto.
- O agente replaneja o cronograma quando o estudo atrasa ou adianta: anda com a fila de blocos pelos dias de estudo (segurando no lugar os simulados e as correções, se for o caso), retoma os blocos atrasados e rearranja os dias, ensaiando antes e conferindo a carga de cada dia, as etapas e as revisões. A ferramenta dos agentes ganhou as operações `cronograma deslocar` e `cronograma realocar` (com `--simular` e o relatório); o `bloco mover` retoma um bloco atrasado, e o `dia antecipar` aceita a chave repetida, com um nome novo para ela.

## 0.3.3 — 2026-12-05

- No Cronograma, o bloco de simulado aberto mostra cada ícone uma vez só: a prova e a revisão do simulado tinham o ícone repetido, na linha do tempo e no cartão, lado a lado. Os dois cartões também ganharam o recuo dos outros, e o botão não encosta mais na borda.

## 0.3.2 — 2026-12-04

- O texto acompanha a largura da janela em todo o app, sem a coluna estreita de antes: as observações do agente na Evolução, a leitura das notas, as questões e os simulados, a correção das discursivas, o assistente expandido e os textos de Configurações ocupam o espaço que a tela tem, e as tabelas esticam junto.
- O texto corrido sai justificado: as notas, as observações, os enunciados e as explicações das questões, as mensagens do agente e os blocos da ficha do edital. Títulos, tabelas e legendas continuam alinhados à esquerda.
- Numa janela larga, as observações do agente na Evolução ficam em duas colunas, cada caixa logo abaixo da anterior, sem espaço vazio.

## 0.3.1 — 2026-12-03

- As notas de revisão passam a ser a base completa de cada tópico, sem limite de tamanho: o agente confere se a nota dá o conhecimento para responder às últimas questões do tópico (as que você fez e as da banca) e, a cada atualização ou revisão, a completa com as questões feitas desde a versão anterior. A nota cresce e nunca encolhe.
- Com tempo até a prova (o pré-edital, meses de estudo), o agente aprofunda a teoria: cursos completos e playlists inteiras de aulas, cadastrados aula por aula e espalhados pelos blocos do tópico, sem limite de materiais por tópico.

## 0.3.0 — 2026-12-03

- O planejamento vem em etapas, um pedido de cada vez. A análise do edital monta o Edital, a ficha do edital e o plano de etapas com as datas (estudo teórico, revisão e questões, simulados, revisão final), sem o cronograma. O cronograma é montado pelo Cronograma, uma etapa por vez: "Montar a primeira etapa", "Montar a próxima etapa" (quando a anterior acaba, com o desempenho dela) e "Completar a etapa".
- Na Evolução, a trilha mostra só as etapas do estudo, com os dias de cada uma; entre a atual e as próximas, quantos dias faltam, com a linha enchendo conforme o tempo passa.
- O pedido de análise do edital aparece logo depois do envio e no botão de cada pedido em aberto em Configurações.
- O método que guia o agente foi reescrito, mais curto e objetivo, e ganhou fichas de conferência: as perguntas com que o agente reconfere a própria entrega. São guia, não trava: o que o dono combina com o agente vale.
- Os blocos do cronograma não têm mais limite de quantidade (blocos por dia, tópicos, materiais, baterias, discursivas e objetivos de um bloco): quantos cabem é decisão do agente com o dono.
- A ferramenta dos agentes ganhou a operação `conferir` (o que ainda falta na entrega, ou, com `--dia`, na preparação de um dia), a seção `plano_etapas` da `evolucao` e o campo `etapas` nas observações; o `pedido concluir` devolve a conferência no resultado.
- O app relê o que o agente gravou também no fim de cada pedido do chat.
- O tutorial acompanha o fluxo novo e aconselha usar um modelo forte, no esforço alto; Configurações também traz a dica.
- O nome do órgão não corta mais no menu lateral.
- O menu de um tópico no Edital abre com o botão direito ou o Enter e fica legível no tema claro; o radar do simulado sem dados aparece vazio, do tamanho do outro.
- As imagens dos tipos de material (PDF, Legislação e Outro) são desenhos próprios do MentorIA, na paleta do app.

## 0.2.1 — 2026-12-02

- O MentorIA tem licença: a Licença MentorIA 1.0 (`LICENSE.md`), de código-fonte disponível. O uso pessoal e não comercial é livre; o uso comercial e a distribuição de versões modificadas dependem de autorização do autor. Ela vale também para as versões anteriores.
- Os pacotes levam a licença do MentorIA (no do Linux, também na raiz) e o aviso das marcas dos agentes de IA (`MARCAS.txt`), que faltava; os `.exe` mostram o aviso de direitos autorais nas propriedades do arquivo.

## 0.2.0 — 2026-12-02

- O app avisa quando sai uma versão nova: consulta o GitHub ao abrir e uma vez por dia e, havendo uma mais nova, mostra no rodapé do menu e numa notificação, com o link da página dela. A consulta desliga em Configurações, em "Procurar atualizações".
- A versão instalada aparece no rodapé do menu.
- As instruções de configuração do agente de IA foram reescritas: os passos mais claros, o que fazer no Gemini CLI (que não tem nível de esforço) e no PowerShell, e o que fazer quando um passo falha. Coladas por engano num chat da web (ChatGPT, Claude.ai, Gemini...), elas pedem a esse chat que explique o engano e guie a instalação de um agente no computador.

## 0.1.0 — 2026-12-02

- Primeira versão pública.
