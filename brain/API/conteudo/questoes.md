# Questões, baterias e simulados

A aba Questões mostra as baterias do dia (as dos blocos do Cronograma), o acervo por matéria e assunto e o que rever; a aba Simulados, as provas com tempo e a nota. **Quem escreve as questões são vocês**, a partir do edital e do que o dono errou; o dono responde, marca para revisão e faz as sessões de simulado. Todos os campos, os limites e as mensagens estão em [O formato](#o-formato), abaixo. **Ordem:** edital, materiais, questões (com baterias e simulados), cronograma (que cita materiais e a bateria do bloco) e, por último, as observações.

O porquê das escolhas está no método: [07 — Questões e erros](../../metodologias/07-questoes-e-erros.md), [09 — Simulados](../../metodologias/09-simulados.md) e [02 — Bancas e regras da prova](../../metodologias/02-bancas-e-regras-da-prova.md).

## Escrever uma boa questão

Uma questão errada custa caro: o dono estuda o erro. O método é o critério ([07](../../metodologias/07-questoes-e-erros.md), §2 e §3); o importador confere a forma, e **a conferência do conteúdo é sua**.

- **Origem honesta.** `real` só com banca, ano e órgão de uma prova que você conferiu (cargo, prova e número quando souber); `adaptada` diz em `fonte` de onde veio e o que mudou; `usuario` é o que o dono trouxe; `gerada` é o que você escreveu, e **nunca leva banca, ano, órgão, cargo, prova, número nem fonte** (o importador recusa): quem a lê não pode tomá-la por prova real. Cite a base normativa na explicação, não nos campos de prova. Uma questão de prova que você não conseguiu conferir não é `real`: é `candidata`.
- **Validação** (método 07, §2). Antes de marcar `validada`, confira: aderência ao tópico do edital; o enunciado correto; **uma só resposta certa** (múltipla escolha) ou uma afirmação sem ambiguidade (certo/errado); cada alternativa errada de fato errada; o gabarito e a fundamentação; a lei vigente e a data (leis mudam); e se ela já existe no acervo (`v_questao`) com outras palavras. Escreva em `validacao` **como** conferiu ("art. 74, I da Lei 14.133/2021 no Planalto; conta refeita pela regra de três") e em `validada_em` quando. Uma questão que falhou na conferência fica `suspensa` (dúvida) ou nem entra. Um modelo de linguagem afirmar que está certa não é validação. `validacao` (até 300) e `validada_em` (nunca depois de hoje) são obrigatórios numa questão `validada`; sem `estado`, ela entra como `candidata`.
- **Formatação e imagens.** O enunciado, a explicação e o texto-base são o markdown das notas ([markdown.md](markdown.md): negrito, listas, tabelas, chamadas, fórmulas, gráficos). Uma questão que depende de uma figura (um gráfico, um mapa, uma tabela escaneada da prova) leva a imagem em `imagens` (`nome` e `arquivo`, o PNG ou JPEG ao lado do JSON) e a mostra com `![legenda](nome.png)` no enunciado ou na explicação; a do texto-base vai no texto-base. A legenda vira "Figura 1. …" na tela. As alternativas são texto corrido: a figura fica no enunciado.
- **Explique cada alternativa.** Em toda alternativa, `explicacao` diz por que está certa ou errada e, na errada, quando seria a certa (a correção do treino mostra todas). No certo/errado, a `explicacao` da questão diz o conceito, a fundamentação e "seria errado se...". Nada de "a alternativa B está correta" sem dizer por quê.
- **Sem pistas involuntárias** (método 07, §3): alternativas de tamanho parecido, a certa em posições variadas entre as questões, nada de "sempre", "nunca" só nas erradas. Uma questão por conceito, no estilo da banca do edital (`edital.banca`) e com a dificuldade estimada honesta (`facil`, `media`, `dificil`).
- **Ligue aos itens do edital.** `itens`: o primeiro é o principal e põe a questão no assunto certo do acervo; ligue ao tópico (folha) quando a questão é de um tópico só, ao assunto quando cobre vários. Uma questão ligada só à matéria cai no grupo "Geral".
- **Texto-base** (`textos_base`) quando várias questões comentam o mesmo texto; ele não muda depois de uma questão respondida. Markdown: [markdown.md](markdown.md).
- **Corrigir uma questão.** Mude o conteúdo e reimporte: ela ganha uma versão e a antiga fica no histórico. Se já tem tentativas e o gabarito (ou o formato) muda, escreva `motivo_versao`. Suspeita de erro: `"estado": "suspensa"` tira a questão das contas na hora, sem apagar nada; `anulada` quando a banca anulou. Apagar (`apagar`) é para o que não devia ter existido.
- **Reescrever** uma questão, uma bateria ou um simulado: o `escrito_em` do lote é quando você leu o banco. O que mudou (ou foi apagado) depois disso, por outro lote, não é mudado, recriado nem apagado pelo seu arquivo (`conflito`: leia de novo e refaça). Dois arquivos que mexem no mesmo objeto na mesma importação também: o segundo precisa de um `escrito_em` depois do primeiro.

## Baterias

Uma bateria é a lista ordenada de questões validadas de um bloco do Cronograma (método 07, §4): diga a quantidade, o assunto e o objetivo pedagógico no `objetivo`; equilibre os subtópicos pela cobertura e pelo que o dono errou; evite repetir questões da bateria anterior sem querer; **prepare as explicações antes** (a bateria só leva validadas). O bloco a cita em `"baterias": ["<chave>", ...]` (uma por grupo de tópicos; os materiais em `"materiais": [...]`): é essa a ligação, e `v_bateria.bloco_data` mostra o bloco. A tela do bloco mostra, por bateria, as feitas, o tempo gasto e o acerto, e a aba Questões lista as baterias do dia. A bateria é a medida das questões: não repita como meta ("20 questões") o que a bateria já conta.

**Discursivas na bateria**: a lista `discursivas` (até 10) leva discursivas que **já estão no banco** (importe o arquivo das discursivas antes do que monta a bateria mista), e o dono as resolve depois das objetivas, no mesmo resolver. Cada uma tem o **`valor`** em pontos (até duas casas), obrigatório: é o peso dela na nota geral da bateria, em que cada objetiva vale 1 ponto. A nota geral é a soma de valor × fração obtida (a curta, certa ou errada; a longa, a nota da sua correção sobre a máxima) sobre a soma dos valores. Escolha o valor pelo que a prova real faz: 10 objetivas e uma redação de 10 pontos dão metade da nota a cada parte; a curta costuma valer o mesmo que uma objetiva (1). A bateria do bloco só conclui com as longas **corrigidas** por você: corrija-as (`respostas --pendentes`) para o dia fechar.

## Simulados

Um simulado é uma prova com tempo ([09](../../metodologias/09-simulados.md), §2 e §3). As regras vêm do edital: o número de questões e o valor de cada questão por matéria (`item.questoes` e `valor_centesimos`) e a nota mínima do cargo (`cargo.nota_minima_centesimos`). O importador não deixa passar do número de questões da matéria nem usar questão não validada; um simulado completo tem todas as questões de todas as matérias (`v_simulado.completo`). Escolha questões que o dono ainda não fez (`v_questao.tentativas = 0`) e distribua pelos assuntos do edital. A nota é a soma do valor da matéria das questões certas, sem penalidade, guardada na sessão com a versão da regra; **enquanto a sessão está aberta, a correção não existe em lugar nenhum** (as visões `v_simulado_*` só mostram sessões entregues). Depois da entrega, escreva a nota de revisão do simulado (tipo `simulado` nas Notas) com todas as questões, os padrões de erro e o que reestudar (método 09, §5); dê ao dono as hipóteses, não diagnósticos (método 07, §6). Os primeiros simulados vão mal porque o edital ainda não foi percorrido: separe o que já foi estudado (método 09, §5). A meta do simulado (9,50 por padrão, por cargo: `v_meta_simulado`) e o reset de um simulado feito são do dono, pelo app; `v_simulado_sessao` e `v_simulado_materia` trazem só as sessões entregues e não descartadas.

**Discursivas na prova**: a lista `discursivas` do simulado (como a da bateria, das que já estão no banco) vem depois das objetivas, cada uma com o **`valor`** que a prova real dá a ela, na mesma escala dos valores das matérias (a redação de 20 pontos de uma prova de 100, por exemplo). O dono escreve na prova (um rascunho, nada é conferido antes da entrega); a entrega faz do texto a resposta presa à sessão (`resposta ID` traz a `sessao`), a curta é conferida ali e a em branco vale zero. A nota da sessão (`v_simulado_sessao.nota_centesimos`) soma os pontos de cada discursiva **quando você corrige** (valor × nota / máxima): até lá ela é parcial (`discursivas_aguardando`), e o dono vê "Nota parcial". Corrija as do simulado primeiro (`respostas --pendentes`): é a nota da prova que espera.

## Consultas de desempenho

Só **conta** a questão `validada` e viva; acerto é o das **primeiras tentativas** (a repetição vem à parte: a memória não é domínio); `amostra_suficiente` diz se a amostra serve. Não tire conclusão de amostra pequena: diga o `n`.

```sql
-- Acerto por matéria nas primeiras tentativas, com a amostra (nunca "0%" sem dado).
SELECT materia_nome, count(*) AS n, sum(certa) AS certas, round(100.0 * sum(certa) / count(*), 1) AS pct
FROM v_tentativa WHERE conta AND primeira AND materia IS NOT NULL GROUP BY materia ORDER BY pct;

-- Os pontos fracos: itens com mais impacto (centésimos de ponto que o erro custa na prova).
SELECT materia_nome, rotulo, n, certas, pct_acerto, impacto_centesimos
FROM v_ponto_critico WHERE amostra_suficiente ORDER BY impacto_centesimos DESC LIMIT 10;

-- As questões que o dono errou na última vez e as que marcou para revisão.
SELECT chave, materia_nome, rotulo, errada, marcada FROM v_questao_para_rever ORDER BY marcada_em, chave;

-- Acerto por semana e matéria (a amostra mínima do gráfico é 8).
SELECT semana, materia, modo, n, certas, amostra_suficiente FROM v_acerto_semana
WHERE modo = 'primeiras' ORDER BY semana, materia_ordem;

-- Percebido × real: acertos que o dono achou difíceis (revisão preventiva) e erros que achou fáceis.
SELECT t.questao, t.certa, t.dificuldade_percebida, t.dificuldade_estimada, t.rotulo
FROM v_tentativa AS t
WHERE t.conta AND t.dificuldade_percebida = 'dificil' AND t.certa = 1 ORDER BY t.respondida_em DESC;

-- Tempo por questão: quanto o dono leva em cada dificuldade estimada.
SELECT dificuldade_estimada, count(*) AS n, round(avg(segundos)) AS media_s
FROM v_tentativa WHERE conta AND contexto = 'treino' AND segundos > 0 GROUP BY dificuldade_estimada;

-- As baterias do dia e o andamento (a bateria de um bloco sem questões ainda feitas).
SELECT bloco_data, bloco, chave, questoes, feitas, certas, terminada_em FROM v_bateria
WHERE bloco_data = (SELECT hoje FROM v_virada);

-- Simulados entregues: nota contra a mínima, por matéria na última sessão.
SELECT titulo, entregue_em, nota_centesimos, maximo_centesimos, minimo_centesimos, passou_minimo
FROM v_simulado_sessao ORDER BY entregue_em DESC;
SELECT materia_nome, questoes, acertos, brancas, nota_centesimos, maximo_centesimos, pct_acerto
FROM v_simulado_materia WHERE sessao = (SELECT max(sessao) FROM v_simulado_sessao);

-- Tópicos do edital sem questão no acervo (onde escrever as próximas).
SELECT t.materia_nome, t.rotulo FROM v_topico AS t
LEFT JOIN v_questao_item AS q ON q.chave = t.chave WHERE coalesce(q.questoes, 0) = 0
ORDER BY t.materia_pontos DESC, t.pos;
```

`v_tentativa` (uma linha por resposta: `questao`, `versao`, `numero`, `primeira`, `resposta`, `certa`, `segundos`, `dificuldade_percebida`, `contexto`, `bateria`, `sessao`, `respondida_em`, `dia`, `estado`, `conta`, `origem`, `dificuldade_estimada`, `principal`, `rotulo`, `materia`, `materia_nome`, `assunto`), `v_questao` (as colunas de `questao` que o agente lê, `itens`, `tentativas`, `acertos`, `ultima_em`, `primeira_certa`, `ultima_certa`, `marcada_em` e o `json`), `v_questao_item` (por item: `questoes`, `feitas`, `primeiras_certas`, `tentativas`, `acertos`, `ultima_em`) e as demais estão em [../analise.md](../analise.md) e no [`esquema --visoes`](../operacoes.md#esquema).

## O formato

Um arquivo traz textos-base, questões, baterias e simulados (qualquer combinação) e o que apagar. As regras de todos os formatos estão no [README](README.md#regras-de-todos-os-formatos); neste, os campos em markdown aceitam LF e tabulação. **Importe o edital antes** (os itens precisam existir) e, para um simulado, com o cargo ativo (as regras da prova vêm dele).

```json
{
  "formato": "concurseiro-questoes",
  "versao": 1,
  "lote": { "chave": "questoes-lp-2026-11-20", "autor": "claude", "escrito_em": "2026-11-20 07:30:00",
            "nota": "Crase e concordância, conferidas na norma-padrão." },
  "textos_base": [
    { "chave": "tb-comunicado-recesso", "titulo": "Comunicado interno sobre o recesso",
      "markdown": "**Comunicado nº 12/2026** — ..." } ],
  "questoes": [
    { "chave": "lp-crase-01", "formato": "multipla", "enunciado": "Assinale a alternativa ...",
      "alternativas": [ { "letra": "A", "texto": "...", "explicacao": "Errada: ..." },
                        { "letra": "B", "texto": "...", "explicacao": "Certa: ..." } ],
      "gabarito": "B", "explicacao": "A crase é a fusão ...", "dificuldade": "facil",
      "origem": "gerada", "estado": "validada",
      "validacao": "Conferida pelo autor contra a norma-padrão.", "validada_em": "2026-11-19",
      "itens": [ "<edital>/<cargo>/lingua-portuguesa/concordancia-regencia-crase/crase" ] },
    { "chave": "lp-concordancia-02", "formato": "certo_errado", "texto_base": "tb-comunicado-recesso",
      "enunciado": "...", "gabarito": "certo", "explicacao": "...", "dificuldade": "facil",
      "origem": "gerada", "estado": "candidata", "itens": [ "<chave do item>" ] } ],
  "baterias": [
    { "chave": "bateria-lp-crase", "titulo": "Crase e concordância", "objetivo": "...",
      "questoes": [ "lp-crase-01", "lp-concordancia-02" ] } ],
  "simulados": [
    { "chave": "simulado-1", "titulo": "Simulado 1", "prevista_em": "2026-11-22", "duracao_min": 60,
      "questoes": [ "lp-crase-01", "rl-regra-de-tres-03" ] } ],
  "apagar": { "questoes": [ "chave" ], "baterias": [ "chave" ], "simulados": [ "chave" ] }
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato`, `versao` | sim | texto, inteiro | `"concurseiro-questoes"` e `1` |
| `lote.chave`, `.autor`, `.escrito_em`, `.nota` | | | como em `lote` dos materiais (`escrito_em`: quando o autor leu o banco) |
| `textos_base`, `questoes`, `baterias`, `simulados`, `apagar` | pelo menos um | listas (`apagar`: objeto) | até 50, 200, 50 e 20 objetos; chave única por tipo no arquivo |
| `textos_base[i].chave`, `.titulo`, `.markdown` | sim | chave, texto até 120, markdown até 20 000 | |
| `textos_base[i].imagens`, `questoes[i].imagens` | não | lista | até 10 imagens, como as das notas: `nome` (`a-z`, `0-9` e hífen e `.png`, `.jpg` ou `.jpeg`, único no texto-base ou na questão) e `arquivo` (PNG ou JPEG relativo à pasta do JSON, até 2 MiB e 4096 px de lado; somadas, até 8 MiB). O markdown do texto-base, e o enunciado e a explicação da questão, mostram só as imagens que vieram (`![legenda](nome.png)`), e cada uma aparece neles; as alternativas são texto corrido e não mostram imagem. A questão que troca uma imagem ganha versão nova |
| `questoes[i].chave` | sim | chave | kebab-case até 64, única no banco |
| `.formato` | sim | texto | `multipla` ou `certo_errado` |
| `.enunciado` | sim | markdown | até 20 000; no certo/errado é a afirmação |
| `.texto_base` | não | chave | de um texto-base do arquivo ou do banco |
| `.alternativas` | multipla: sim | lista | 2 a 5 objetos com `letra` (`A`, `B`... em ordem, sem lacuna), `texto` (até 4000) e `explicacao` (até 4000, **obrigatória em todas**: por que está certa ou errada). Certo/errado não leva |
| `.gabarito` | sim | texto | uma das letras (multipla) ou `certo`/`errado` |
| `.explicacao` | sim | markdown | até 20 000: o conceito, a fundamentação e a base normativa |
| `.dificuldade` | sim | texto | `facil`, `media` ou `dificil` (a estimada) |
| `.itens` | sim | lista | 1 a 8 chaves completas de itens do edital; **o primeiro é o principal** (o lugar da questão no acervo) |
| `.origem` | sim | texto | `real`, `adaptada`, `gerada` ou `usuario` |
| `.banca`, `.ano`, `.orgao`, `.cargo`, `.prova`, `.numero`, `.fonte` | conforme a origem | texto, inteiro (`ano` 1950 a 2100, `numero` 1 a 1000) | `real`: banca, ano e órgão obrigatórios (cargo, prova, número e fonte quando conhecidos); `adaptada`: `fonte` obrigatória (de que prova ou texto saiu); `gerada`: **nenhum deles**; `usuario`: livres |
| `.estado` | não | texto | `candidata` (padrão), `validada`, `suspensa` ou `anulada` |
| `.validacao`, `.validada_em` | com `validada` | texto até 300, data | como e quando a questão foi conferida (não depois da importação) |
| `.motivo_versao` | não | texto | até 300; **obrigatório** quando a questão tem tentativas e o gabarito ou o formato muda |
| `baterias[i].chave`, `.titulo`, `.objetivo` | | chave, texto até 120, texto até 300 | `objetivo` é opcional |
| `baterias[i].questoes` | sem `discursivas` | lista | 1 a 100 chaves, na ordem da resolução; **só questões validadas** |
| `baterias[i].discursivas` | não | lista | até 10 objetos `{ "chave": ..., "valor": 4.5 }`, depois das questões, na ordem da resolução: a chave de uma discursiva **já no banco**, viva, validada e do cargo do arquivo (importe as discursivas antes), sem repetir; o `valor` em pontos (0,01 a 1000, duas casas), o peso dela na nota geral, em que cada objetiva vale 1 ponto |
| `simulados[i].discursivas` | não | lista | a mesma forma, depois das questões da prova: o `valor` é o da discursiva na nota da prova, na mesma escala dos valores das matérias (os pontos que a banca dá a ela) |
| `simulados[i].chave`, `.titulo`, `.prevista_em` | | chave, texto até 120, data | `prevista_em` é opcional |
| `simulados[i].duracao_min` | sim | inteiro | 10 a 600 |
| `simulados[i].questoes` | sim | lista | 1 a 300 chaves, na ordem da prova; só validadas, de matérias com `questoes` e `valor_centesimos` no edital, sem passar do número de questões da matéria |
| `apagar.questoes`, `.baterias`, `.simulados` | não | listas | até 100 chaves cada; uma questão em bateria ou simulado vivo não sai |

**Regras que o arquivo não diz** (vêm do banco): a nota de um simulado é a soma do valor da matéria de cada questão certa, sem penalidade; o valor, a matéria e a nota mínima do cargo entram no simulado **na importação** e nunca mudam depois. Com sessões, uma reimportação do simulado muda só o título e a data prevista: as questões, as discursivas e a duração são recusadas se mudam, e a matéria e o valor de cada questão ficam os de antes, mesmo que o edital valha outra coisa agora. O simulado é do cargo ativo.

**Estados.** Cada objeto do arquivo recebe um estado, como nas notas:

| Estado | Quando | O que acontece |
|---|---|---|
| `novo` | a chave não existe | é criado (a questão entra na versão 1) |
| `recriado` | a chave é de um objeto excluído | a lápide sai; a questão continua a numeração das versões |
| `alterado` | existe e o **conteúdo** é diferente | a questão ganha uma versão (a anterior fica inteira em `questao_versao`); texto-base, bateria e simulado são reescritos |
| `meta` | questão com conteúdo igual e estado ou validação diferentes | muda o estado, sem versão nova (conta como alterada no resumo) |
| `igual` | nada muda | nada muda, nem o autor |
| `apagado` | em `apagar` e existe vivo | lápide; o conteúdo e as tentativas ficam |
| `ausente` | em `apagar` e não existe (ou já foi excluído) | nada |

**O que protege o progresso e o trabalho dos outros:**

- uma questão, uma bateria ou um simulado que mudou (ou foi excluído) depois de `lote.escrito_em` não é mudado, apagado nem recriado por este arquivo (o igual passa): leia o banco de novo (`v_questao`, `v_bateria`, `v_simulado`) e refaça o arquivo;
- uma questão com tentativas que muda o gabarito ou o formato exige `motivo_versao`; a tentativa antiga guarda a versão que viu e a correção que valeu;
- o texto-base citado por questão com tentativas não muda (crie outro, com outra chave);
- as questões de uma bateria com tentativas e as de um simulado com sessões (e a duração dele) não mudam; o título e a data prevista mudam;
- uma questão `suspensa` ou `anulada` continua nas baterias e nos simulados que a citam, mas não se responde e não conta (troque-a pela revisada em outra bateria).

**Mensagens.** Cada falha sai como `caminho: motivo`, na ordem do arquivo (os textos-base, as questões, as baterias, os simulados e o `apagar`); um exemplo real de cada situação:

| Situação | Mensagem (exemplo real) |
|---|---|
| raiz | `formato: precisa ser "concurseiro-questoes"` · `lote: campo obrigatório ausente` · `o arquivo não traz nada: use textos_base, questoes, baterias, simulados ou apagar` · `lote.escrito_em: "2026-11-21 08:00:00" vem depois da importação (2026-11-20 08:00:00): escrito_em é quando você leu o banco para escrever o arquivo` |
| campo | `questoes[0].xyz: campo desconhecido` · `questoes[0].enunciado: o texto está vazio` · `questoes[0].estado: "pronta" não é um valor válido (use candidata, validada, suspensa, anulada)` · `questoes[0].itens: a lista está vazia` · `simulados[0].duracao_min: 5 está fora da faixa (10 a 600)` |
| itens e chaves | `questoes[0].itens[0]: "<chave>" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)` · `questoes[0].itens[1]: "<chave>" repete questoes[0].itens[0]` · `questoes[1].chave: "lp-crase-01" repete a chave de questoes[0]` · `questoes[1].texto_base: o texto-base "tb-nao-existe" não existe (nem neste arquivo, em textos_base, nem no banco)` |
| alternativas e gabarito | `questoes[0].alternativas: uma questão "multipla" precisa de 2 a 5 alternativas (tem 1)` · `questoes[1].alternativas: uma questão "certo_errado" não leva alternativas (o enunciado é a afirmação; o gabarito é "certo" ou "errado")` · `questoes[0].alternativas[1].letra: precisa ser "B" (as alternativas vão de A a E, em ordem, sem lacuna)` · `questoes[0].alternativas[2].explicacao: campo obrigatório ausente` · `questoes[0].gabarito: o gabarito "E" não é uma das alternativas (A a D)` · `questoes[1].gabarito: o gabarito de uma questão "certo_errado" é "certo" ou "errado"` |
| origem | `questoes[0].ano: campo obrigatório ausente numa questão "real" (banca, ano e orgao identificam a prova)` · `questoes[0].banca: uma questão "gerada" não leva banca: isso é de prova real, e é proibido inventar (cite a base normativa na explicação)` · `questoes[0].fonte: campo obrigatório ausente numa questão "adaptada" (diga de que prova ou texto ela foi adaptada)` · `questoes[0].validacao: campo obrigatório ausente numa questão "validada" (como e quando ela foi conferida)` · `questoes[0].validada_em: "2026-11-21" vem depois da importação (2026-11-20)` |
| bateria e simulado | `baterias[0].questoes[1]: a questão "ce-candidata-06" está "candidata": a bateria só leva questões validadas` · `baterias[0].questoes[0]: a questão "x" não existe (nem neste arquivo nem no banco); a bateria só leva questões que existem` · `simulados[0].questoes[4]: a questão "..." está "candidata": o simulado só leva questões validadas` · `simulados[0].questoes[3]: o simulado passa do que o edital prevê em "<matéria>": 2 questões (o edital tem 1)` · `simulados[0].questoes[3]: a matéria "<matéria>" não tem questões no edital (item.questoes): o simulado só leva questões de matérias com número de questões e valor` · `simulados[0].questoes[0]: não há cargo ativo: importe o edital antes de um simulado (as regras da prova vêm dele)` |
| progresso e arquivo velho | `questoes[0].motivo_versao: a questão "lp-crase-01" tem 1 tentativa e o gabarito mudou (era "C"): explique em motivo_versao por que (a versão antiga fica no histórico e as tentativas dela mantêm a correção que valeu)` · `textos_base[0].markdown: o texto-base "tb-comunicado-recesso" é citado por questões com tentativas (lp-concordancia-02) e não muda; crie outro texto-base com outra chave` · `baterias[0].questoes: a bateria "<chave>" já tem tentativas e as questões dela não mudam; crie outra bateria com outra chave` · `simulados[0].questoes: o simulado "<chave>" já tem sessões e as questões e a duração dele não mudam; crie outro simulado com outra chave` · `questoes[2]: a questão "rl-regra-de-tres-03" mudou depois que este arquivo foi escrito (2026-11-20 09:30:00): claude importou "<lote>" em 2026-11-20 10:00:00; leia a questão de novo (v_questao) e refaça o arquivo` · `questoes[0]: a questão "lp-crase-01" foi excluída depois que este arquivo foi escrito (...): codex a apagou com "apagar-teste" em ...; tire-a do arquivo, ou leia o banco de novo (v_questao) se ela deve voltar` · `baterias[0]: a bateria "bateria-lp-crase-concordancia" mudou depois que este arquivo foi escrito (2026-11-20 12:55:00): claude importou "questoes-exemplo-2026-11-20" em 2026-11-20 13:00:00; leia a bateria de novo (v_bateria) e refaça o arquivo` · `apagar.questoes[0]: a questão "rl-regra-de-tres-03" mudou depois que este arquivo foi escrito (...)` · `baterias[0]: a bateria "bateria-lp-crase-concordancia" foi excluída depois que este arquivo foi escrito (2026-11-20 13:32:00): codex a apagou com "apagar-bateria" em 2026-11-20 13:40:00; tire-a do arquivo, ou leia o banco de novo (v_bateria) se ela deve voltar` |
| apagar | `apagar.questoes[0]: a questão "lp-crase-01" está na bateria "<chave>": tire-a de lá (ou apague a bateria no mesmo arquivo)` · `apagar.baterias[0]: "x" também está no arquivo: ou se grava, ou se apaga` |

O resumo diz quantas questões são novas, alteradas, iguais e quantos objetos foram apagados, e quantos textos-base, baterias e simulados entraram: `Importado: questões <lote> de <autor> — 6 novas, 0 alteradas, 0 iguais, 0 apagados (1 texto-base, 1 bateria, 1 simulado)`.

**O que o dono faz** no app: responde no treino (só questão validada; a correção vem na hora, da versão atual), diz a dificuldade que sentiu (e a desfaz), marca e desmarca para revisão e faz as sessões de simulado (as respostas, o "voltar aqui" e o tempo, até a entrega): **enquanto aberta, nada da correção sai do banco** (a leitura da sessão vem sem gabarito nem explicações, e as tabelas de correção só existem depois da entrega); na entrega nascem as tentativas, a nota e a correção.
