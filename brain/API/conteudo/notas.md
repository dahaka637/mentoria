# Notas

A aba Notas mostra as notas de revisão que vocês escrevem: texto em markdown ligado aos itens do edital, para o dono reler, tentar as perguntas de recuperação antes de abrir a resposta e marcar "Revisada". O dono lê, marca revisada e favorita; quem escreve e corrige é o agente. Todos os campos, os limites e as mensagens estão em [O formato](#o-formato), abaixo; o dialeto do markdown (chamadas, perguntas recolhíveis, cartões, testes, lacunas, fórmulas, gráficos, desenhos, imagens com legenda), em [markdown.md](markdown.md). Na leitura, o título da nota (o `# Título` do começo, se houver, não é desenhado de novo) vem com a linha fina do front matter (`subtitulo: …`, opcional), o caminho no edital e a linha com o tipo, o tempo de leitura (as palavras a 200 por minuto), a data e o autor (a versão e o porquê dela, a `nota` do lote, ficam no painel); o sumário lateral sai dos títulos `##` e `###`.

O porquê das escolhas está no método: [03 — Preparar o dia](../../metodologias/03-preparar-o-dia.md), §4, e, para as revisões, [02 — Montar a etapa](../../metodologias/02-montar-a-etapa.md), §5, e [05 — Referências](../../metodologias/05-referencias.md), §3.

```json
{
  "formato": "concurseiro-notas",
  "versao": 1,
  "lote": { "chave": "notas-crase", "autor": "claude", "escrito_em": "2026-11-22 21:00:00",
            "nota": "Crase depois da bateria de quinta; regras conferidas na gramática." },
  "notas": [
    { "chave": "lp-crase", "tipo": "base", "titulo": "Crase",
      "itens": [ { "item": "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase" } ],
      "arquivo": "lp-crase.md" }
  ],
  "apagar": [ "lp-crase-rascunho" ]
}
```

Guarde o arquivo em `dados/notas/<chave-do-lote>.json` e o texto de cada nota num `.md` ao lado, com o nome da chave (`dados/notas/lp-crase.md`): uma nota longa se escreve e se revisa melhor num arquivo próprio do que numa string JSON (o `markdown` direto no JSON serve para notas curtas). As imagens também ficam ao lado (`dados/notas/img/<nome>`), e o markdown as mostra pelo nome que o arquivo dá em `imagens`: `![Fases do art. 17](ce-fases-licitacao.jpg)`.

**Tipos** (`nota_tipo`; a descrição de cada um está na tabela):

| Tipo | Quando |
|---|---|
| `base` | depois do primeiro estudo de um tópico: os conceitos consolidados, só do que foi coberto no dia |
| `resumo` | para revisar: o essencial para recuperar, sem a explicação longa |
| `dificuldade` | um erro ou uma dúvida que se repete nas questões do dono |
| `comparacao` | conceitos que se confundem (dispensa × inexigibilidade, regência × crase) |
| `legislacao` | uma norma: regras, exceções e alterações, com os artigos |
| `simulado` | a correção comentada e as dificuldades de um simulado |
| `vespera` | síntese curta e prioritária para os últimos dias |

**Como escrever uma boa nota** (a anatomia de uma nota no método, [03](../../metodologias/03-preparar-o-dia.md), §4; use as partes que o tema pede):

1. **Título e itens.** O título é o assunto como um nome ("Modalidades de licitação na Lei 14.133/2021"); o item principal é o mais estreito de que a nota trata (o lugar dela na lista) e leva `"principal": true` (com um item só, ele já é o principal; com vários, exatamente um leva a marca, ou a nota é recusada); os outros são os que ela também cobre. Ligue um assunto só se a nota cobre o assunto inteiro.
2. **Objetivo:** uma linha com o que o dono deve conseguir recuperar no fim ("dizer, para cada objeto, qual modalidade a lei manda usar e com que critério").
3. **Introdução** curta, só quando o tema precisa de contexto.
4. **Conceitos essenciais:** definições e relações; a regra de uma lei, com o texto dela em citação (`> **Art. 28.** São modalidades de licitação: ...`).
5. **Exemplos** diretos, aplicando a regra a um caso.
6. **Distinções:** o que se confunde, as exceções e as armadilhas; tabela quando a comparação é por atributos; a armadilha principal numa chamada `> [!atencao]`.
7. **Na prova:** como o assunto aparece nas questões, só com base em questões reais da banca que você viu (cite-as); sem isso, o método de resolver ("faça o teste da troca antes de olhar as alternativas"), nunca "a FEPESE sempre cobra". Antes de escrever, leia as últimas questões do tópico (até umas 100: `questoes --topico CHAVE --respondida sim` e as reais da banca) e confira se a nota dá o conhecimento para responder a cada uma; o que falta vira explicação no corpo da nota (o conceito, a regra, a distinção), nunca o gabarito da questão.
8. **Dificuldades do dono:** os erros dele, com a data e a frase errada, das baterias e simulados corrigidos. Sem registro, diga que ainda não há; nunca invente um erro.
9. **Recuperação ativa:** 2 a 5 perguntas curtas, cada uma recolhível, com a resposta e a explicação dentro (`> [!pergunta]- A pergunta` e, nas linhas seguintes, `> a resposta`): o dono tenta antes de abrir. A mesma prática tem outras formas ([Estudo ativo](markdown.md#estudo-ativo-dialeto)): um baralho de **cartões** (`> [!cartao]`, um fato por cartão: prazo, número, autor, conceito), um **teste** no formato da banca (`> [!teste]`, Certo/Errado no CEBRASPE, A–E nas outras, com o comentário do porquê) e **lacunas** (`{{…}}`) na frase da lei ou da regra que o dono precisa saber de cor. Use a que o conteúdo pede, sem repetir o mesmo fato em três formas.
10. **Referências e data:** a norma com os artigos e o link oficial, a gramática de referência e a data em que você conferiu ("conferido em 19/11/2026").

**Qualidade** (método 03, §4): regra, exceção e exemplo separados; conteúdo jurídico com a base normativa e a data; valor atualizado por decreto com o decreto (os da dispensa mudam todo 1º de janeiro); nada que você não conferiu (abra a lei no Planalto, como nos materiais, e refaça as contas). **A nota cresce a cada atualização e nunca encolhe:** antes de reescrever, leia as questões que o dono fez no tópico desde a última versão (`tentativas --topico CHAVE --de <data>`, a data em `nota CHAVE --versoes`) e complete o que a nota não cobre, acrescente as dificuldades dele e troque as perguntas que ele já acerta; reescreva a seção em vez de empilhar parágrafos (a versão anterior fica no histórico, `nota_versao`). O tamanho segue o tópico: a nota-base é a base completa dele, organizada com o resumo no topo, seções e tabelas; só a de véspera é curta.

**Figuras, fórmulas e ênfase** (a leitura é no tema escuro ou no claro, na largura da tela, com o texto justificado):
- **Figura:** fundo transparente ou neutro, sem grandes áreas de branco puro (no escuro, a figura branca vira a coisa mais clara da página e o assunto fica atrás dela); traços e textos com contraste nos dois temas. Dentro dela, só as grandezas, os valores e as setas; o título e a explicação vão na legenda (`![Máquinas, dias e peças: as três setas no mesmo sentido](setas.png)`), sem repetir a mesma frase em três lugares. O texto de dentro precisa continuar legível quando a figura encolhe (letra de 14 px ou mais na largura em que ela aparece).
- **Desenho** (bloco ```` ```svg ````, [Desenhos](markdown.md#desenhos-dialeto)): para a estrutura que o texto não mostra de uma vez (as fases de um procedimento, uma linha do tempo, uma hierarquia, o mapa de um instituto). Poucas caixas, pouco texto (14 unidades ou mais), as cores do tema (`var(--info)`, `var(--suave)`...) e o título no `<title>` (a legenda); confira nos dois temas.
- **Fórmula:** a relação com fração e índices (`\frac{a_1}{b_1} = \frac{a_2}{b_2}`) fica pequena dentro da frase; dê a ela uma linha própria (`$$ … $$`) ou escreva-a linear na frase (`a₁/b₁ = a₂/b₂`).
- **Negrito:** o rótulo de abertura ("**Objetivo:**") orienta; depois dele, só o conceito indispensável de cada item, não a expressão inteira.
- **Cores e etiquetas** ([Marcações](markdown.md#inline)): um sentido fixo por tom na nota inteira (`.erro` o vedado, `.certo` o permitido, `.alerta` prazos e exceções, `.info` o conceito), o marca-texto colorido no que o dono precisa ver de relance (a palavra da lei que muda o sentido) e as etiquetas para a origem ou o peso ("STF", "Súmula 473", "Cai muito"). Pouca cor: o que tudo destaca não destaca nada.

**Regras.**
- **Leia antes de escrever.** `lote.escrito_em` é quando você leu o banco. Uma nota que mudou (outro agente importou) ou foi excluída depois disso é recusada: leia de novo e refaça. "Igual" sempre passa.
- **Cada nota do arquivo substitui a nota inteira**: tipo, título, texto, itens e imagens. A versão anterior vai inteira para `nota_versao`, com as imagens dela: nada se perde. Para mudar uma nota, leia o `json` dela e grave as imagens ao lado (o `writefile` do `sqlite3` grava na pasta em que ele roda), mude e importe:

  ```bash
  sqlite3 -readonly "$BANCO" "SELECT json_object('formato', 'concurseiro-notas', 'versao', 1,
    'lote', json_object('chave', 'ajuste-crase', 'autor', 'claude',
                        'escrito_em', datetime('now', 'localtime')),
    'notas', json_array(json(json))) FROM v_nota WHERE chave = 'lp-crase'" > ajuste-crase.json
  sqlite3 -readonly "$BANCO" "SELECT writefile(nome, bytes) FROM nota_imagem
    WHERE nota = 'lp-crase' AND ate IS NULL"
  ```

  Importar o que sai, sem mudar nada, dá "igual".
- **Apagar** (`"apagar": ["chave"]`) deixa uma lápide: a nota some da tela e das visões, e o texto, as versões, as imagens e as revisões ficam. Uma nota que o dono favoritou não sai. Uma excluída volta se um arquivo lido depois da exclusão a trouxer com a mesma chave.
- **A chave é a identidade:** as revisões e a favorita do dono são presas a ela. Reescrever a mesma nota, a mesma chave; outra nota, outra chave.
- **O que o dono marca é dele:** revisões e favoritas só mudam pelo app.

**As visões das notas** (só as notas vivas do cargo ativo; a tela lê as mesmas):

| Visão | Colunas |
|---|---|
| `v_nota` | `chave`, `tipo`, `tipo_nome`, `titulo`, `versao`, `principal` (a chave gravada do item principal), `principal_existe` (0 se saiu do edital), `grupo` (o principal, ou o item acima dele que existe), `grupo_nome`, `grupo_rotulo`, `grupo_pos`, `geral` (1 = ligada à matéria), `materia`, `materia_nome`, `materia_ordem`, `materia_pontos`, `itens`, `caracteres`, `imagens`, `autor`, `lote` (chave), `criado_em`, `alterado_em`, `revisoes`, `primeira_revisao`, `ultima_revisao`, `versao_revisada` (a lida na última revisão), `favoritada_em`, `json` (a nota no formato do arquivo, com cada imagem num arquivo de mesmo nome), `palavras` (as do markdown, contadas na importação) |
| `v_nota_item` | `nota`, `item`, `ordem`, `principal`, `item_existe`, `item_nome`, `item_rotulo`, `item_pos`, `nivel` (1 = matéria), `topico`, `materia`, `materia_nome`, `tipo`, `titulo` |
| `v_revisao_item` | uma por item do cargo ativo (todos os níveis): `chave`, `nome`, `rotulo`, `pos`, `nivel`, `materia`, `materia_nome`, `materia_pontos`, `topico`, `marcado_em`, `notas` (as vivas que tratam dele: ligadas a ele ou a um assunto acima dele; a ligada à matéria conta só para a matéria), `proprias` (ligadas ao próprio item), `revisoes`, `notas_revisadas`, `primeira_revisao`, `ultima_revisao` (estas contam também as notas apagadas depois: a revisão aconteceu) |
| `v_cobertura_notas` | uma linha por lacuna: `lacuna` (`estudado_sem_nota`: tópico marcado no edital ou estudado no cronograma que nenhuma nota cobre; `sem_nota`: tópico ainda não estudado sem nota; `nunca_revisada`: nota que o dono nunca marcou), `chave` e `nome` (o tópico, ou a nota), `materia`, `materia_nome`, `pontos` (o peso da matéria), `pos`, `desde` (o primeiro estudo do tópico, ou a criação da nota) |

```sql
-- O que escrever primeiro: tópicos já estudados que nenhuma nota cobre, dos de mais peso.
SELECT materia_nome, nome, desde FROM v_cobertura_notas
WHERE lacuna = 'estudado_sem_nota' ORDER BY pontos DESC, pos;

-- Notas que o dono nunca revisou, das mais antigas.
SELECT chave, titulo, criado_em FROM v_nota WHERE revisoes = 0 ORDER BY criado_em;

-- Notas que mudaram depois da última revisão (o dono revisou uma versão antiga).
SELECT chave, titulo, versao_revisada, versao FROM v_nota WHERE versao_revisada < versao;

-- Revisão espaçada pelas notas: tópicos cuja última revisão foi há 7 dias ou mais.
SELECT rotulo, revisoes, ultima_revisao FROM v_revisao_item
WHERE topico AND revisoes > 0
  AND date(ultima_revisao, (SELECT desvio FROM v_virada)) <= date((SELECT hoje FROM v_virada), '-7 days')
ORDER BY materia_pontos DESC, ultima_revisao;

-- Ligações a itens que saíram do edital numa reimportação (corrija a nota).
SELECT nota, item FROM v_nota_item WHERE NOT item_existe;

-- O histórico de uma nota: as versões anteriores, quem as escreveu e quando.
SELECT v.versao, v.autor, l.chave AS lote, v.alterado_em, length(v.markdown) AS caracteres
FROM nota_versao AS v LEFT JOIN nota_lote AS l ON l.id = v.lote
WHERE v.nota = 'lp-crase' ORDER BY v.versao;
```

## O formato

Os textos e as imagens ficam ao lado do JSON. Cada nota do arquivo substitui a nota inteira no banco; as de fora do arquivo não mudam. As regras de todos os formatos estão no [README](README.md#regras-de-todos-os-formatos); o markdown tem as regras próprias, abaixo.

```json
{
  "formato": "concurseiro-notas",
  "versao": 1,
  "lote": { "chave": "notas-licitacoes", "autor": "claude", "escrito_em": "2026-11-19 21:00:00",
            "nota": "Modalidades e contratação direta, conferidas no Planalto em 19/11." },
  "notas": [
    { "chave": "ce-modalidades-licitacao", "tipo": "legislacao",
      "titulo": "Modalidades de licitação na Lei 14.133/2021",
      "itens": [
        { "item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/licitacao/modalidades",
          "principal": true },
        { "item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/licitacao/fases-procedimentos" } ],
      "arquivo": "notas/ce-modalidades-licitacao.md",
      "imagens": [ { "nome": "ce-fases-licitacao.jpg", "arquivo": "notas/ce-fases-licitacao.jpg" } ] },
    { "chave": "ce-dispensa-inexigibilidade", "tipo": "comparacao",
      "titulo": "Dispensa × inexigibilidade de licitação",
      "itens": [ { "item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/contratacao-direta" } ],
      "markdown": "# Dispensa × inexigibilidade de licitação\n\n**Objetivo:** ..." }
  ],
  "apagar": [ "ce-licitacao-antiga" ]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato` | sim | texto | `"concurseiro-notas"` |
| `versao` | sim | inteiro | `1` |
| `lote.chave`, `.autor`, `.escrito_em`, `.nota` | | | como em `lote` dos materiais (`escrito_em`: quando o autor leu o banco) |
| `notas` | sim, sem `apagar` | lista | até 100; chave única no arquivo. O arquivo traz notas, `apagar`, ou os dois |
| `notas[i].chave` | sim | chave | kebab-case até 64, única no banco inteiro |
| `notas[i].tipo` | sim | texto | chave de `nota_tipo` |
| `notas[i].titulo` | sim | texto | até 120, uma linha |
| `notas[i].itens` | sim | lista | 1 a 30 objetos, sem repetir o item |
| `notas[i].itens[k].item` | sim | texto | chave completa de item de edital importado (matéria, assunto ou tópico) |
| `notas[i].itens[k].principal` | não | booleano | exatamente um item é principal: o lugar da nota na lista. Numa lista de um item só, ele é o principal sem precisar dizer |
| `notas[i].markdown` | um dos dois | texto | o texto da nota (em "O markdown") |
| `notas[i].arquivo` | um dos dois | texto | o `.md` com o texto, relativo à pasta do JSON (em "Os arquivos") |
| `notas[i].imagens` | não | lista | até 20; as imagens de uma nota somam até 8 MiB |
| `notas[i].imagens[k].nome` | sim | texto | o nome que o markdown usa: `a-z`, `0-9` e hífen (até 64) e `.png`, `.jpg` ou `.jpeg`; único na nota; a extensão diz o tipo da imagem |
| `notas[i].imagens[k].arquivo` | sim | texto | a imagem, relativa à pasta do JSON: PNG ou JPEG, até 2 MiB e 4096 px de lado, que o programa decodifica |
| `apagar` | não | lista | até 100 chaves de nota, sem repetir, que não estão em `notas` |

**O markdown.** Do JSON ou do arquivo, as mesmas regras: UTF-8; só a quebra de linha (LF) e a tabulação como controle (o CR é recusado; no `.md`, o fim de linha do Windows, CRLF, vira LF na leitura, e os acentos decompostos, a letra pronta); não vazio; até 500 000 caracteres. Os espaços e quebras de linha do fim não contam nem são gravados (o `.md` termina com uma quebra de linha, e o mesmo texto sem ela no JSON dá "igual"). O dialeto (títulos, listas, tabelas, citações, chamadas, perguntas recolhíveis, fórmulas, gráficos, notas de rodapé) está em [markdown.md](markdown.md); a importação não confere a sintaxe, só as imagens:

- cada imagem que o markdown mostra, `![legenda](nome.png)` ou `<img src="nome.png">`, vem em `imagens` com esse nome. Imagem da internet não é mostrada: baixe-a (de fonte que permita) e mande-a em `imagens`;
- cada imagem de `imagens` aparece no markdown.

Quem decide o que o markdown mostra é o mesmo parser da tela: a forma em linha (`![legenda](alvo "título")`, também com `<alvo>` e com atributos depois), a por referência (`![legenda][r]` com `[r]: alvo`) e a tag `<img src>`, em qualquer lugar em que a nota as mostre (citações, chamadas, listas, tabelas, notas de rodapé usadas). Não contam as que estão em código (cercado, por recuo ou em linha), em fórmulas, em comentários HTML (`<!-- -->`) nem na descrição de outra imagem. O alvo é comparado como a tela o procura, com escapes e entidades resolvidos (`a\_b.png` é `a_b.png`).

**Os arquivos.** `arquivo` (o `.md` de uma nota ou uma imagem) é um caminho relativo à pasta do arquivo JSON: pastas separadas por `/`, só letras sem acento, algarismos, `.`, `_` e `-`, nenhuma parte começando por `.` (nem `..`) nem com um nome de dispositivo do Windows (`CON`, `PRN`, `AUX`, `NUL`, `COM0` a `COM9`, `LPT0` a `LPT9`, em qualquer caixa, sozinho ou antes do primeiro ponto, como `con.md`), até 200 caracteres, terminado em `.md` (o texto) ou em `.png`, `.jpg` ou `.jpeg` (a imagem): `notas/ce-modalidades-licitacao.md`. Cada arquivo tem até 2 MiB, e os de uma importação somam até 64 MiB. A importação confere cada arquivo antes de lê-lo e decodifica cada imagem com os decodificadores do próprio programa, os mesmos que vão mostrá-la (PNG: 8 bits por canal, RGB ou RGBA, sem entrelaçamento, o que o Pillow e a maioria dos programas gravam; JPEG: baseline ou progressivo, 8 bits, cinza ou cor). Antes de ler: o arquivo é comum (não pasta, FIFO nem dispositivo), fica dentro da pasta do JSON também depois de seguir os links simbólicos (e, no Windows, as junções), o nome citado é o gravado letra por letra (o Windows acharia `Foto.png` pelo nome `foto.png`, o Linux não: `notas[0].imagens[0].arquivo: "img/foto.png": no disco o nome é "img/Foto.png": as maiúsculas e as minúsculas contam (...)`, e no Linux, `o arquivo não foi encontrado`), e o tamanho que o sistema dá cabe no limite dele e no que falta dos 64 MiB (o que não cabe nem é lido). Antes de decodificar: as dimensões do cabeçalho (IHDR, SOF); acima de 4096 px de lado, a imagem é recusada pelo tamanho sem ser decodificada. Um arquivo que não abre, não é arquivo comum, sai da pasta por um link, tem o nome com outra caixa, passa do limite, muda enquanto é lido ou não decodifica é recusado no caminho dele, na ordem do arquivo, como qualquer outra falha.

**A importação** (uma transação: ou tudo entra, ou nada). Cada nota do arquivo e cada chave de `apagar` recebe um estado:

| Estado | Quando | O que acontece |
|---|---|---|
| `novo` | a chave não existe | é criada na versão 1, com o autor e o lote do arquivo (`criado_em = alterado_em =` agora) |
| `recriado` | a chave é de uma lápide | a lápide sai e o conteúdo é o do arquivo; a versão sobe se ele é outro; conta como nova |
| `alterado` | existe, viva, e o arquivo é diferente | a versão atual vai inteira para `nota_versao`; a versão sobe, e o conteúdo, o autor e o lote passam a ser os do arquivo |
| `igual` | tipo, título, markdown, itens (com a ordem e o principal) e imagens (nome, tipo e bytes) idênticos | nada muda, nem o autor |
| `apagado` | a chave está em `apagar` e a nota está viva | lápide (`excluido_em =` agora, `excluido_lote`); o conteúdo, as versões, as imagens e as revisões ficam |
| `ausente` | a chave está em `apagar` e a nota não existe ou já é lápide | nada |

- Notas fora do arquivo não mudam. Reimportar o mesmo arquivo não muda nada.
- **Imagens entre versões:** a imagem igual (nome, tipo e bytes) segue valendo na versão nova, na mesma linha; a que muda ou sai passa a valer até a versão anterior, e a nova vale desde a nova. As imagens de todas as versões ficam no banco.
- **Arquivo velho:** uma nota `alterada`, `apagada` ou `recriada` que mudou ou foi excluída depois de `lote.escrito_em` é recusada; a mensagem diz quem mudou e quando. "Igual" sempre passa.
- **Favorita:** a nota que o dono favoritou não é apagada por arquivo (alterada, pode).
- **Revisões:** apagar não apaga as revisões; elas seguem contando nos itens da nota (`v_revisao_item`), e uma nota recriada volta com elas.
- **Histórico:** a importação que mudou algo vira uma linha de `nota_lote`; uma sem mudança não deixa rastro.

**Mensagens.** Cada falha sai como `caminho: motivo`, na ordem do arquivo (dentro de uma nota, na ordem dos campos; as regras entre campos logo depois do que comparam), com índices a partir de 0; um exemplo real de cada situação:

| Situação | Mensagem (exemplo real) |
|---|---|
| raiz | `formato: precisa ser "concurseiro-notas"` · `versao: a versão 2 não é lida por este programa (ele lê a versão 1)` · `notas: campo obrigatório ausente (ou "apagar", para só apagar notas)` · `notas: a lista está vazia` · `notas: a lista tem 101 elementos (máximo 100)` |
| lote | `lote.autor: "gpt" não é um autor conhecido (use claude, codex, gemini ou dono)` · `lote.escrito_em: "2027-01-01 00:00:00" vem depois da importação (2026-11-19 14:00:00): escrito_em é quando você leu o banco para escrever o arquivo` |
| nota | `notas[0]: precisa ser um objeto ({ ... })` · `notas[0].chave: "LP_Crase" não é uma chave válida (use a-z, 0-9 e hífen)` · `notas[1].chave: "teste" repete a chave de notas[0]` · `notas[0].tipo: "aula" não é um tipo de nota (use base, resumo, dificuldade, comparacao, legislacao, simulado, vespera)` · `notas[0].titulo: campo obrigatório ausente` (também com `null`) · `notas[0].titulo: o texto tem 121 caracteres (máximo 120)` · `notas[0].titulo: o campo aparece mais de uma vez` · `notas[0].url: campo desconhecido` |
| itens | `notas[0].itens: a lista tem 31 elementos (máximo 30)` · `notas[0].itens[0].item: "lingua-portuguesa/crase" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)` · `notas[0].itens[1].item: "<chave>" repete notas[0].itens[0]` · `notas[0].itens[0].principal: precisa ser true ou false` · `notas[0].itens: nenhum item é principal: marque um com "principal": true (o lugar da nota na lista)` · `notas[0].itens[1].principal: a nota já tem um item principal (notas[0].itens[0])` |
| texto | `notas[0].markdown: campo obrigatório ausente (ou "arquivo", com o caminho do .md)` · `notas[0].arquivo: a nota tem markdown e arquivo; o texto vem de um dos dois` · `notas[0].markdown: o texto está vazio` · `notas[0].markdown: o texto tem CR (o fim de linha do Windows); use só LF` · `notas[0].markdown: o texto tem caractere de controle (só a quebra de linha e a tabulação são aceitas)` · `notas[0].markdown: o texto tem um \u sem par (metade de um caractere UTF-16)` · `notas[0].markdown: o texto tem 500001 caracteres (máximo 500000)` |
| arquivo do texto | `notas[0].arquivo: use um caminho relativo à pasta do arquivo JSON, com as pastas separadas por / e só letras sem acento, algarismos, ponto, _ e - (como notas/lp-crase.md)` · `notas[0].arquivo: o texto de uma nota vem num arquivo .md` · `notas[0].arquivo: "nao.md": o arquivo não foi encontrado (...)` · `notas[0].arquivo: "notas/utf.md": o arquivo não está em UTF-8 (linha 2)` · `notas[0].arquivo: "notas/nulo.md": o arquivo tem um byte nulo na linha 1` · `notas[0].arquivo: "notas/cr.md": o texto tem CR (o fim de linha do Windows); use só LF` |
| imagens | `notas[0].imagens: a lista tem 21 elementos (máximo 20)` · `notas[0].imagens[0].nome: "Ponto.PNG" não é um nome de imagem válido (use a-z, 0-9 e hífen, até 64, e .png, .jpg ou .jpeg no fim: "regra-de-tres.png")` · `notas[0].imagens[1].nome: "ponto.png" repete o nome de notas[0].imagens[0]` · `notas[0].imagens[0].arquivo: a imagem é um arquivo .png, .jpg ou .jpeg` · `notas[0].imagens[0].arquivo: "img/nao.png": o arquivo não foi encontrado (...)` · `notas[0].imagens[0].arquivo: "img/texto.png": a imagem não decodifica: o arquivo não é uma imagem PNG nem JPEG` (ou o motivo do decodificador) · `notas[0].imagens[0].arquivo: "img/foto.png" é uma imagem JPEG, e o nome "ponto.png" diz outro tipo (use .jpg ou .jpeg)` · `notas[0].imagens[0].arquivo: "img/largo.png": a imagem tem 4097 × 1 px (máximo 4096 em cada lado)` · `notas[0].imagens[0].arquivo: "img/grande.png": o arquivo passa de 2 MiB, o limite de um arquivo citado` · `notas[0].imagens: as imagens somam 9,2 MiB (máximo 8 MiB por nota)` |
| imagens no texto | `notas[0].markdown: a imagem "outra.png" (linha 4) não veio em "imagens": a nota mostra só as imagens que vêm com ela` (com `arquivo`, o caminho do `.md` vem antes do motivo) · `notas[0].markdown: a imagem "https://exemplo.com/a.png" (linha 1) não veio em "imagens": ...` · `notas[0].imagens[0].nome: "ponto.png" não aparece no markdown (mostre-a com ![legenda](ponto.png))` |
| apagar | `apagar[0]: precisa ser um texto (a chave de uma nota)` · `apagar[0]: "X" não é uma chave válida (use a-z, 0-9 e hífen)` · `apagar[1]: "a" repete apagar[0]` · `apagar[0]: "teste" também está em notas[0]: uma nota do arquivo é escrita ou apagada` |
| arquivo velho | `notas[0]: a nota "teste" mudou depois que este arquivo foi escrito (2026-11-19 16:30:00): claude importou "teste" em 2026-11-19 17:00:00; leia a nota de novo (v_nota) e refaça o arquivo` · `notas[0]: a nota "teste" foi excluída depois que este arquivo foi escrito (2026-11-19 17:50:00): codex a apagou com "limpeza" em 2026-11-19 18:00:00; tire-a do arquivo, ou leia o banco de novo (v_nota) se ela deve voltar` |
| favorita | `apagar[1]: a nota "ce-dispensa-inexigibilidade" é favorita do dono (desde 2026-11-19 21:00:00) e não sai: o que o dono marca é dele` |

**O que o dono faz** no app: "Marcar como revisada" grava uma revisão com a versão que a tela mostrou (se a nota mudou depois, a revisão é da versão lida, e `v_nota.versao_revisada` menor que `versao` mostra isso); ele também desfaz a revisão e favorita ou desfavorita. Só numa nota viva.
