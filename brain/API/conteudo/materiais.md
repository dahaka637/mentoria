# Materiais

A aba Materiais mostra, por matéria e por assunto do edital, os vídeos, PDFs e textos para estudar, com a caixa "Estudado". Quem acha e cadastra material são vocês; o dono também cadastra pelo app. Um material liga-se a **um** item do edital e tem tipo (`video`, `pdf`, `legislacao`, `outro`: a tabela `material_tipo`; **lei, decreto, resolução, súmula ou norma é `legislacao`**, no site oficial ou em PDF, e ganha a imagem do livro da lei na tela; o resto do texto na web é `outro`). **Ponha `duracao` em todo material**: no vídeo, a do YouTube; no PDF, na legislação e no outro, o tempo estimado de leitura ou estudo **do trecho que o bloco pede** (não do documento inteiro: o art. 37 da CF, não a Constituição), no mesmo formato `M:SS` ou `H:MM:SS`. A tela mostra "~45 min de leitura" e soma os tempos no resumo do bloco. Um material também pode ser um PDF que você mesmo faz, com o desenho do MentorIA ([Materiais feitos por você](#materiais-feitos-por-você)). Todos os campos, as mensagens e as regras de link e de duração estão em [O formato](#o-formato), abaixo.

O porquê das escolhas está no método: [03 — Preparar o dia](../../metodologias/03-preparar-o-dia.md), §2.

```json
{
  "formato": "concurseiro-materiais",
  "versao": 1,
  "lote": { "chave": "materiais-crase", "autor": "claude", "escrito_em": "2026-11-22 21:00:00",
            "nota": "Crase: a aula do Álvaro e a lista de exercícios da banca." },
  "materiais": [
    { "chave": "lp-crase-video",
      "item": "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/concordancia-regencia-crase/crase",
      "tipo": "video", "titulo": "Crase: as 6 regras mais cobradas",
      "link": "https://www.youtube.com/watch?v=5uMooAjtVis", "duracao": "35:59",
      "descricao": "Prof. Álvaro Ferreira. Teoria das seis regras de crase que mais caem e questões de concurso." },
    { "chave": "lp-crase-antigo", "apagar": true }
  ]
}
```

**Para quem é.** Antes de procurar, leia o nível do cargo (a ficha e o edital: fundamental, médio, técnico, superior) e quem é o aluno (`memoria/estudante.md`: os idiomas que ele lê, a base que ele tem). **Material em português do Brasil**, sempre: outro idioma só quando o edital cobra a língua ou o aluno disse que lê e pediu; um aluno de um cargo de nível médio, ou que não lê inglês, não recebe vídeo, artigo nem livro em inglês, por melhor que seja. **No nível que a banca cobra:** nada de manual universitário ou artigo acadêmico para um item que a prova cobra no básico, nem resumo raso para o que ela cobra a fundo. Sem material bom em português para um item, faça você o material, em PDF ([Materiais feitos por você](#materiais-feitos-por-você)), ou escreva uma nota de revisão ([notas.md](notas.md)), em vez de cadastrar um material que o aluno não consegue usar.

**O que procurar.** Primeiro a fonte oficial do que o edital cita: a lei no Planalto (com a âncora do artigo, `...constituicao.htm#art37`), o manual oficial, a página do órgão ou do município. Depois aulas de professores e canais de concurso conhecidos; para a banca do edital, prefira quem resolve questões dela. A profundidade segue o tempo até a prova ([método 03](../../metodologias/03-preparar-o-dia.md) §2): num prazo curto, aulas curtas e de um assunto só (uma aula de 20 minutos sobre modalidades serve mais que um aulão de 4 horas sobre a lei inteira); num prazo longo, a teoria a fundo, com cursos completos e playlists inteiras de aulas. Um curso entra aula por aula: cada vídeo é um material, com a duração dele e a `ordem` do curso, ligado ao item mais estreito que cobre, e o plano espalha as aulas pelos blocos do tópico. Conteúdo atualizado: nada de Lei 8.666 num edital da 14.133.

**Conferir antes de cadastrar** (o dono clica e precisa abrir):
- o link abre: `curl -sL -A "$NAVEGADOR" -o /dev/null -w '%{http_code}' '<link>'` dá 200, com `NAVEGADOR='Mozilla/5.0 (X11; Linux x86_64; rv:140.0) Gecko/20100101 Firefox/140.0'` (o Planalto derruba a conexão de um `curl` que não se apresenta como navegador). Há sites que só abrem num navegador de verdade (`www4.planalto.gov.br`, a Câmara de Concórdia): não cadastre o que você não conseguiu abrir;
- no YouTube, o oEmbed responde 200 e o título bate com o que você vai escrever: `curl -s 'https://www.youtube.com/oembed?format=json&url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3D<id>'` (400, 401 ou 404: removido, privado ou que não deixa incorporar; procure outro);
- a duração do vídeo é a do YouTube, nunca estimada: `"lengthSeconds"` na página do vídeo (`curl -sL -A "$NAVEGADOR" 'https://www.youtube.com/watch?v=<id>' | grep -o '"lengthSeconds":"[0-9]*"' | head -1`), escrita como o YouTube mostra (`"42:18"`, `"1:05:30"`). Numa lista, a soma dos vídeos. Em PDF, legislação e outro, o tempo estimado de leitura do trecho que o bloco pede (não do documento inteiro); sem como estimar, deixe sem duração (o material fica fora da soma do tempo);
- não está cadastrado ainda: `SELECT chave, titulo FROM v_material WHERE link = '<link>' OR youtube = '<id>'`.

**Escrever.**

| Campo | Limite | O que escrever |
|---|---|---|
| `titulo` | 120 | o assunto do material, como um nome: "Modalidades de licitação na Lei 14.133", "Constituição Federal, art. 37". Não copie o título do YouTube (caixa alta, emoji, "MACETE INFALÍVEL") |
| `descricao` | 300 (a tela mostra 2 linhas, ~140) | o que tem e, quando ajuda, para que usar: quem dá a aula, o recorte, os artigos. "Prof. Herbert Almeida. As modalidades do art. 28: pregão, concorrência, concurso, leilão e diálogo competitivo." Nada que você não conferiu |
| `item` | | o **item mais estreito** que o material cobre: o tópico; o assunto, se ele cobre o assunto inteiro (a lei de licitações); a matéria só para o que é dela toda (provas anteriores de português) |
| `ordem` | 1 a 999 | quando a ordem importa no grupo: a lei antes da aula, a aula 1 antes da 2. Sem ordem, entra por último, pela data |
| `chave` | 64 | estável e legível, única no banco: `<matéria>-<assunto>-<forma>` (`ce-lei-14133`, `lp-crase-video`). `dono-...` é do app |

Na tela, o grupo de um material é o assunto (o filho da matéria) que contém o item dele; um item mais fundo aparece como o caminho dentro do grupo ("Licitação › Modalidades"), e o material ligado à matéria inteira fica no grupo "Geral".

**Regras.**
- **Leia antes de escrever.** `lote.escrito_em` é quando você leu o banco. Um material que mudou (o dono editou, outro agente importou) ou foi excluído depois disso é recusado: leia de novo (`SELECT json FROM v_material WHERE chave = '...'`) e refaça. "Igual" sempre passa.
- **Cada material do arquivo substitui o material inteiro**; os de fora do arquivo não mudam. Para mudar um campo, leia o `json` dele em `v_material`, mude e importe.
- **Apagar** (`{"chave": "...", "apagar": true}`) deixa uma lápide; um material estudado não sai (o progresso é do dono). Um excluído volta se um arquivo lido depois da exclusão o trouxer com a mesma chave (com o "Estudado" de antes).
- **A chave é a identidade:** o "Estudado" é preso a ela. Outro material, outra chave; o mesmo material com o link corrigido, a mesma chave.
- **O dono manda no que é dele:** um material que ele editou no app tem `autor = 'dono'`. Mudar um material do dono só se ele pediu.
- **Caminhos locais são da máquina:** um material com `/home/...` não abre no Windows (o app avisa "Arquivo não encontrado"). Cadastre arquivo local só a pedido do dono.

## Materiais feitos por você

Quando o aluno precisa aprender um conteúdo inteiro e falta material bom, você escreve a apostila: o tópico, ou a matéria do edital, do começo ao fim, em dezenas ou centenas de páginas, com partes, capítulos, questões e gabarito (um material curto, como um caderno de questões de um assunto, também serve). Você a escreve em HTML a partir do modelo do MentorIA, e a ferramenta imprime o PDF com o desenho do app, nas versões clara e escura: o passo a passo, a estrutura da apostila, os blocos, os temas, como calibrar o desenho e o que um bom material tem estão em [modelos/material/README.md](../modelos/material/README.md). Os PDFs ficam em `<brain>/materiais/<chave>.pdf` (o claro) e `<chave>.escuro.pdf` (o escuro), e o cadastro é o de um material comum, com o link `materiais/<chave>.pdf`; o app abre a versão do tema em que está.

**Uma apostila longa se cadastra por capítulo** (ou por parte): um material para cada um, todos com o mesmo link, cada um com o título do capítulo, o item do edital que ele cobre e a duração dele. Assim o bloco do Cronograma cita o capítulo que pede, a soma do tempo do bloco fica certa, e o aluno marca cada capítulo como estudado. O PDF abre no começo; os marcadores dele levam ao capítulo. Um material curto tem um cadastro só.

```json
{ "chave": "da-processo-administrativo-cap-3",
  "item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/administracao-publica/atos-administrativos",
  "tipo": "pdf", "titulo": "Processo administrativo federal, cap. 3: o recurso administrativo",
  "link": "materiais/da-processo-administrativo.pdf", "duracao": "1:10:00",
  "descricao": "Capítulo 3 da apostila: cabimento, prazos, efeitos e limites do recurso (Lei 9.784/1999, arts. 56 a 65), com as questões no estilo da banca e o gabarito comentado." }
```

- O link é o caminho a partir do brain da pasta do banco, e vale em qualquer máquina: o app o abre de lá. Só o nome do arquivo, sem pasta, terminado em `.pdf`.
- Na tela, a prévia ganha a estrela dourada no canto e a linha de apoio diz "Feito pelo agente" (`v_material.proprio` = 1, `origem` = `Feito pelo agente`).
- A duração é a do estudo do que o cadastro cobre: o capítulo, numa apostila; o material inteiro, num curto (você sabe o tamanho: umas 3 a 4 páginas por 10 minutos de estudo atento).
- Para atualizar, edite o HTML, imprima de novo (`material pdf`) e, se o título ou a descrição mudaram, reimporte o cadastro; o "Estudado" do aluno fica.

**As visões dos materiais** (só os materiais vivos do cargo ativo; a tela lê as mesmas):

| Visão | Colunas |
|---|---|
| `v_material` | `chave`, `item` (a chave gravada), `item_existe` (0 se saiu do edital), `grupo` (o item onde aparece: o próprio ou o acima que existe), `grupo_nome`, `grupo_rotulo` (caminho abaixo da matéria), `grupo_pos` (posição no edital), `geral` (1 = ligado à matéria), `assunto` e `assunto_nome` (o filho da matéria que contém o grupo, o grupo da tela; NULL no Geral), `materia`, `materia_nome`, `materia_ordem`, `tipo`, `tipo_nome`, `titulo`, `link`, `origem` (canal do YouTube, domínio sem www., nome do arquivo, ou `Feito pelo agente`), `youtube`, `youtube_titulo`, `youtube_canal`, `youtube_situacao` (`buscando`, `pronto`, `parcial`, `indisponivel`; NULL fora do YouTube), `segundos`, `duracao` (`M:SS`/`H:MM:SS`), `descricao`, `ordem`, `autor`, `lote` (chave), `criado_em`, `alterado_em`, `estudado_em`, `json` (o material no formato do arquivo: importar o que ela devolve dá "igual"), `proprio` (1 = o PDF feito por você, em `brain/materiais`) |
| `v_material_materia` | uma por matéria do cargo ativo, com ou sem material: `materia`, `nome`, `ordem`, `materiais`, `estudados`, `itens` (itens com material, sem o Geral), `segundos`, `segundos_estudados`, `sem_duracao` |
| `v_material_topico` | cobertura, uma por tópico: `chave`, `nome`, `rotulo`, `pos`, `materia`, `materia_nome`, `materia_pontos`, `marcado_em`, `materiais` (ligados ao tópico ou a um assunto acima dele; a matéria inteira não conta, como em `v_bloco_topico`), `proprios` (ligados ao próprio tópico), `estudados`, `videos`, `textos` (pdf e legislação), `segundos` |
| `v_material_por_estudar` | os não estudados: `chave`, `materia`, `materia_nome`, `grupo`, `grupo_rotulo`, `grupo_pos`, `tipo`, `titulo`, `duracao`, `segundos`, `link`, `youtube_situacao`, `topicos` (tópicos que o grupo cobre; 0 no Geral), `topicos_marcados` (quantos deles já estão estudados) |

```sql
-- Tópicos sem nenhum material, dos de mais peso.
SELECT materia_nome, rotulo FROM v_material_topico WHERE materiais = 0 ORDER BY materia_pontos DESC, pos;

-- Material ainda não estudado do que o plano de amanhã cobre: ligado ao item do bloco, abaixo dele
-- ou a um assunto acima dele (a matéria inteira não conta).
SELECT DISTINCT p.titulo, p.duracao, p.link
FROM crono_bloco_item AS bi
JOIN v_material_por_estudar AS p
  ON p.grupo = bi.item
  OR (p.grupo > bi.item || '/' AND p.grupo < bi.item || '0')
  OR (p.topicos > 0 AND bi.item > p.grupo || '/' AND bi.item < p.grupo || '0')
WHERE bi.data = date((SELECT hoje FROM v_virada), '+1 day');

-- Vídeos que o YouTube não tem mais (link a trocar) e materiais cujo item saiu do edital.
SELECT chave, titulo, link FROM v_material WHERE youtube_situacao = 'indisponivel';
SELECT chave, item, grupo FROM v_material WHERE NOT item_existe;

-- Quanto falta por matéria (horas de material não estudado, e quantos sem duração).
SELECT nome, materiais - estudados AS faltam, (segundos - segundos_estudados) / 3600.0 AS horas, sem_duracao
FROM v_material_materia ORDER BY ordem;

-- Ler um material para mudá-lo e importar de volta.
SELECT json FROM v_material WHERE chave = 'ce-lei-14133';

-- O histórico: quem cadastrou o quê.
SELECT l.importado_em, l.autor, l.chave, count(m.chave) AS materiais
FROM material_lote AS l LEFT JOIN material AS m ON m.lote = l.id GROUP BY l.id ORDER BY l.importado_em;
```

## O formato

Cada material do arquivo substitui o material inteiro no banco; os de fora do arquivo não mudam. As regras de todos os formatos estão no [README](README.md#regras-de-todos-os-formatos); neste, a descrição aceita a quebra de linha.

```json
{
  "formato": "concurseiro-materiais",
  "versao": 1,
  "lote": { "chave": "materiais-licitacoes", "autor": "claude", "escrito_em": "2026-11-19 21:00:00",
            "nota": "Licitações: lei, manual do TCU e uma aula por modalidade." },
  "materiais": [
    { "chave": "ce-lei-14133",
      "item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos",
      "tipo": "legislacao", "titulo": "Lei 14.133/2021, de Licitações e Contratos",
      "link": "https://www.planalto.gov.br/ccivil_03/_ato2019-2022/2021/lei/l14133.htm",
      "descricao": "Texto oficial no Planalto, com as alterações posteriores anotadas.", "ordem": 1 },
    { "chave": "ce-modalidades-video",
      "item": "concordia-2026/analista-gestao-administrativa/conhecimentos-especificos/licitacoes-contratos/licitacao/modalidades",
      "tipo": "video", "titulo": "Modalidades de licitação na Lei 14.133",
      "link": "https://www.youtube.com/watch?v=6V80zKVejHU", "duracao": "23:06",
      "descricao": "Prof. Herbert Almeida. As modalidades do art. 28." },
    { "chave": "ce-lei-8666", "apagar": true }
  ]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato` | sim | texto | `"concurseiro-materiais"` |
| `versao` | sim | inteiro | `1` |
| `lote.chave` | sim | chave | diz o que o arquivo é; pode repetir entre importações |
| `lote.autor` | sim | texto | `claude`, `codex`, `gemini` ou `dono` |
| `lote.escrito_em` | sim | data e hora | `AAAA-MM-DD HH:MM:SS`, hora local: quando o autor leu o banco; não depois da importação |
| `lote.nota` | não | texto | até 2000: o raciocínio, para o próximo agente |
| `materiais` | sim | lista | 1 a 500; chave única no arquivo |
| `materiais[i].chave` | sim | chave | kebab-case até 64, única no banco inteiro; não começa por `dono-` num material novo |
| `materiais[i].apagar` | não | `true` | exclui o material (lápide); o objeto leva só `chave` e `apagar` |
| `materiais[i].item` | sim, sem `apagar` | texto | chave completa de item de edital importado (matéria, assunto ou tópico) |
| `materiais[i].tipo` | sim, sem `apagar` | texto | chave de `material_tipo`; `video` quando o link é do YouTube |
| `materiais[i].titulo` | sim, sem `apagar` | texto | até 120, uma linha |
| `materiais[i].link` | sim, sem `apagar` | texto | até 2000; regras em "Links" (o PDF feito por você: `materiais/<chave>.pdf`) |
| `materiais[i].duracao` | não | texto | `M:SS` ou `H:MM:SS`, de 0:01 a 99:59:59 (em "Duração"); no vídeo, a do YouTube; nos outros tipos, o tempo estimado de leitura ou estudo (a tela mostra "~45 min") |
| `materiais[i].descricao` | não | texto | até 300; pode ter quebra de linha (só LF), não nas pontas |
| `materiais[i].ordem` | não | inteiro | 1 a 999: posição no grupo |

**A importação** (uma transação: ou tudo entra, ou nada). Cada material do arquivo recebe um estado:

| Estado | Quando | O que acontece |
|---|---|---|
| `novo` | a chave não existe | é criado (autor e lote do arquivo; `criado_em = alterado_em =` agora) |
| `recriado` | a chave é de uma lápide | a lápide sai e o conteúdo é o do arquivo (`criado_em` fica o primeiro; o progresso antigo volta); conta como novo |
| `alterado` | existe, vivo, e o arquivo é diferente | o conteúdo, o autor e o lote passam a ser os do arquivo |
| `igual` | item, tipo, título, link, duração, descrição e ordem idênticos | nada muda, nem o autor |
| `apagado` | `"apagar": true` num material vivo | lápide (`excluido_em =` agora, `excluido_lote`) |
| `ausente` | `"apagar": true` num material que não existe ou já é lápide | nada |

- Materiais fora do arquivo não mudam. Reimportar o mesmo arquivo não muda nada.
- **Arquivo velho:** um material `alterado`, `apagado` ou `recriado` que mudou ou foi excluído depois de `lote.escrito_em` é recusado (a mensagem diz quem mudou e quando). "Igual" sempre passa. O dono, no app, sempre ganha: a edição dele vira `autor = 'dono'`.
- **Progresso:** um material estudado não é apagado por arquivo.
- **Chave do app:** um material novo com chave `dono-...` é recusado (o arquivo muda ou apaga um material do dono, mas não cria um).
- **Histórico:** a importação que mudou algo vira uma linha de `material_lote`; uma sem mudança não deixa rastro.
- **Cache:** cada vídeo ou lista novo ganha a sua linha em `youtube`, tudo a buscar; o app busca (seção "Cache do YouTube").

**Mensagens.** Cada falha sai como `caminho: motivo`, na ordem do arquivo (dentro de um material, na ordem dos campos), com índices a partir de 0; um exemplo real de cada situação:

| Situação | Mensagem (exemplo real) |
|---|---|
| raiz, formato, versão | `o arquivo precisa ser um objeto JSON ({ ... })` · `formato: precisa ser "concurseiro-materiais"` · `versao: a versão 2 não é lida por este programa (ele lê a versão 1)` |
| campo | `lote: campo obrigatório ausente` · `materiais[0].item: campo obrigatório ausente` (também com `"item": null`) · `materiais[0].url: campo desconhecido` · `materiais[0].titulo: o campo aparece mais de uma vez` |
| lista | `materiais: a lista está vazia` · `materiais: a lista tem 501 elementos (máximo 500)` · `materiais[0]: precisa ser um objeto ({ ... })` |
| lote | `lote.autor: "gpt" não é um autor conhecido (use claude, codex, gemini ou dono)` · `lote.escrito_em: "2026-11-19" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)` · `lote.escrito_em: "2027-01-01 00:00:00" vem depois da importação (2026-11-19 14:00:00): escrito_em é quando você leu o banco para escrever o arquivo` |
| chave | `materiais[0].chave: "LP_Crase" não é uma chave válida (use a-z, 0-9 e hífen)` · `a chave tem 65 caracteres (máximo 64)` · `materiais[1].chave: "teste" repete a chave de materiais[0]` · `materiais[0].chave: "dono-teste" é uma chave do app (os materiais que o dono cadastra começam com dono-); use outra chave` |
| item | `materiais[0].item: "lingua-portuguesa/concordancia-regencia-crase/crase" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)` · `materiais[0].item: precisa ser um texto` |
| tipo | `materiais[0].tipo: "aula" não é um tipo de material (use video, pdf, legislacao, outro)` · `materiais[0].tipo: tipo 'artigo' não existe mais: use 'outro'` · `materiais[0].tipo: o link é do YouTube; o tipo é "video", não "outro"` |
| texto | `o texto está vazio` · `o texto tem caractere de controle (quebra de linha, tabulação...)` · `o texto tem espaço sobrando no início ou no fim` · `o texto tem um \u sem par (metade de um caractere UTF-16)` · `materiais[0].titulo: o texto tem 121 caracteres (máximo 120)` · na descrição: `o texto tem caractere de controle (só a quebra de linha é aceita)` |
| link | `o material feito pelo agente é o PDF em brain/materiais: materiais/<nome>.pdf (o nome sem pasta, terminado em .pdf)` · `o link precisa começar com http:// ou https://, ou ser o caminho completo de um arquivo (/home/... ou C:\...)` · `use o caminho do arquivo (/home/... ou C:\...), não um endereço file://` · `o endereço do site está incompleto ou inválido (depois de https:// vem o domínio, como www.planalto.gov.br)` · `o link tem espaço; num endereço da web, o espaço vira %20` · `o arquivo é um programa (.exe, .bat, .sh...): um material é para ler ou assistir` · `o texto tem 2001 caracteres (máximo 2000)` |
| duração | `materiais[0].duracao: "1h20" não é uma duração válida (use M:SS ou H:MM:SS, como o YouTube mostra: "42:18", "1:05:30")` · `precisa ser um texto (M:SS ou H:MM:SS, como o YouTube mostra)` · `a duração é zero` |
| ordem | `materiais[0].ordem: 0 está fora da faixa (1 a 999)` · `precisa ser um número inteiro` |
| apagar | `materiais[0].apagar: só aceita true (para manter o material, tire o campo)` · `materiais[0].apagar: um material com "apagar" leva só a chave` |
| arquivo velho | `materiais[15]: o material "ce-lrf-video" mudou depois que este arquivo foi escrito (2026-11-19 13:00:00): o dono o editou no app em 2026-11-19 15:00:00; leia o material de novo (v_material) e refaça o arquivo` · `...: codex importou "revisao-lrf" em 2026-11-19 15:45:00; ...` |
| excluído depois | `materiais[16]: o material "rl-probabilidade-aula-1" foi excluído depois que este arquivo foi escrito (2026-11-19 15:20:00): claude o apagou com "limpeza" em 2026-11-19 16:15:00; tire-o do arquivo, ou leia o banco de novo (v_material) se ele deve voltar` (ou `o dono o excluiu no app em ...`) |
| progresso | `materiais[0].apagar: o material "lp-crase-video" foi estudado (2026-11-19 16:00:00) e não sai: o progresso é do dono` |

O resumo diz quantos materiais são novos, alterados, iguais e apagados (linha de comando, acima).

#### Links

**Vídeo ou lista do YouTube**: o banco reconhece o id ao gravar o material, por estas regras:

1. Esquema `http://` ou `https://` (sem diferença de maiúsculas). Outro esquema: não é do YouTube.
2. Autoridade: do fim de `://` até o primeiro `/`, `?` ou `#`. Com `@` (usuário) ou `:` (porta): não é. O host compara em minúsculas (ASCII).
3. O caminho vai até `?` ou `#`; a consulta, de `?` até `#`; o fragmento é ignorado. Os parâmetros são `nome=valor` separados por `&`, sem decodificar `%` (um id nunca tem `%`); vale a primeira ocorrência do nome.
4. Por host:
   - `youtu.be`: o primeiro segmento do caminho é o vídeo;
   - `youtube.com`, `www.`, `m.`, `music.`: `/watch` (ou `/watch/`) com `v` é o vídeo `v` (só ele decide, mesmo com `list`), sem `v` é a lista `list`; `/shorts/<id>`, `/embed/<id>`, `/live/<id>`, `/v/<id>` são o vídeo; `/playlist` (ou `/playlist/`) é a lista `list`; outro caminho (canal, busca) não é;
   - `youtube-nocookie.com` e `www.`: só `/embed/<id>`;
   - outro host não é (nem `youtube.com.evil.com`, nem `evilyoutube.com`).
5. Vídeo: exatamente 11 de `[A-Za-z0-9_-]`. Lista: 12 a 64 de `[A-Za-z0-9_-]`, sem começar por `RD` (as "mix" do YouTube mudam a cada visita). Inválido: não é do YouTube (o link ainda pode ser um material do tipo `outro`, se servir).

| Entrada | Resultado |
|---|---|
| `https://www.youtube.com/watch?v=5uMooAjtVis`, `HTTPS://WWW.YOUTUBE.COM/watch?v=5uMooAjtVis`, `https://m.youtube.com/watch?v=5uMooAjtVis&feature=share`, `https://www.youtube.com/watch?feature=youtu.be&v=5uMooAjtVis`, `.../watch?v=5uMooAjtVis#t=2m`, `.../watch/?v=5uMooAjtVis` | vídeo `5uMooAjtVis` |
| `https://youtu.be/jdqhnVUvqOc?si=XyZ&t=42` | vídeo `jdqhnVUvqOc` |
| `https://www.youtube.com/shorts/aS-ZDEQTK5M/`, `.../embed/5uMooAjtVis?start=30`, `https://www.youtube-nocookie.com/embed/5uMooAjtVis`, `.../live/5uMooAjtVis`, `.../v/5uMooAjtVis` | vídeo |
| `https://www.youtube.com/watch?v=6V80zKVejHU&list=PLjy4a2nOjAEbCt3ta2oWgTMYuySt1Y--B` | vídeo `6V80zKVejHU` (o vídeo dentro da lista) |
| `https://www.youtube.com/playlist?list=PLjy4a2nOjAEbCt3ta2oWgTMYuySt1Y--B`, `.../watch?list=PLjy...--B` | lista `PLjy4a2nOjAEbCt3ta2oWgTMYuySt1Y--B` |
| `.../playlist?list=RDdQw4w9WgXcQ` (mix), `.../playlist?list=WL` (curta) | não |
| `.../watch?v=5uMooAjtVi` (10), `...Vis1` (12), `.../watch?v=5uMoo%41jtVis`, `.../watch?vv=5uMooAjtVis`, `.../watch?v=bad&list=PLjy...--B` | não |
| `https://www.youtube.com/@ProfAlvaroFerreira`, `.../results?search_query=crase`, `.../Watch?v=...` (caminho com maiúscula) | não |
| `https://www.youtube.com.evil.com/watch?v=...`, `https://evilyoutube.com/watch?v=...`, `https://user@www.youtube.com/...`, `https://www.youtube.com:443/...` | não |
| `youtube.com/watch?v=5uMooAjtVis`, `ftp://youtube.com/watch?v=...`, `https://youtu.be/`, `https://www.youtube.com/shorts/`, `https://www.youtube-nocookie.com/watch?v=...` | não |

**O link serve?** Depois das regras de texto (vazio, controle, espaço nas pontas, até 2000), na ordem:

0. Começa por `materiais/`: é o PDF feito por você; o resto precisa ser só o nome do arquivo (sem `/` nem `\`, sem começar por `.`), terminado em `.pdf` sem diferença de maiúsculas, senão → **próprio**. Serve.
1. Começa por `http://` ou `https://` (sem diferença de maiúsculas): com espaço (ou U+00A0) em qualquer lugar → **espaço**; a autoridade (até `/`, `?`, `#`) precisa casar `[A-Za-z0-9]([A-Za-z0-9.-]*[A-Za-z0-9])?(:[0-9]{1,5})?`, senão → **endereço**. Serve.
2. Começa por `file:` → **file**.
3. Caminho completo: começa por `/`, por letra + `:\` ou `:/` (Windows), ou por `\\` (rede do Windows). O nome do arquivo (depois da última `/` ou `\`) é lido como o Windows o resolve: partido nos `:` (um fluxo do NTFS, como `a.exe::$DATA`, abre o programa) e cada parte sem os `.` e espaços do fim (`a.exe.` abre `a.exe`). Se alguma parte tem extensão de programa, sem diferença de maiúsculas (`exe msi bat cmd com scr pif cpl ps1 vbs vbe js jse wsf wsh hta lnk reg jar sh desktop appimage run`) → **programa**. Serve. O arquivo não precisa existir (o link pode ser de outra máquina; o app avisa "Arquivo não encontrado" ao acessar).
4. Qualquer outra coisa (outro esquema, caminho relativo, `~/`) → **esquema**.

As mensagens são as da tabela acima (**próprio**, **esquema**, **file**, **endereço**, **espaço**, **programa**): o popup mostra no campo, a importação depois do caminho.

| Entrada | Resultado |
|---|---|
| `https://www.planalto.gov.br/ccivil_03/constituicao/constituicao.htm#art37`, `HTTPS://exemplo.com/a`, `https://exemplo.com:8080/x?y=1`, `https://servidor/arquivo.pdf`, `https://exemplo.com.br/caminho/ação.pdf` | serve |
| `https://exemplo.com/baixar.exe` | serve (na web, o navegador baixa; não executa) |
| `https://exemplo.com/a b.pdf`, `https://exem plo.com` | espaço |
| `https://`, `https:///caminho`, `https://usuario:senha@exemplo.com/`, `https://-exemplo.com`, `https://[::1]/x` | endereço |
| `https:/exemplo.com`, `ftp://exemplo.com/a.pdf`, `javascript:alert(1)`, `mailto:alguem@exemplo.com`, `www.planalto.gov.br`, `Documentos/apostila.pdf`, `~/apostila.pdf`, `C:` | esquema |
| `file:///home/dahaka/apostila.pdf`, `FILE:///C:/apostila.pdf` | file |
| `/home/dahaka/Documentos/Lei 90 compilada.pdf`, `C:\Users\dahaka\Documents\apostila.pdf`, `C:/Users/dahaka/apostila.pdf`, `\\servidor\pasta\apostila.pdf`, `/home/dahaka/sem-extensao`, `/home/dahaka/pasta.exe/apostila.pdf`, `/home/dahaka/Aula 1: Crase.pdf`, `C:\x\a.pdf.` | serve |
| `materiais/ce-recurso-administrativo.pdf`, `materiais/Resumo LRF.PDF` | serve (o PDF feito por você) |
| `materiais/a/b.pdf`, `materiais/../x.pdf`, `materiais/.oculto.pdf`, `materiais/x.html`, `materiais/` | próprio |
| `/home/dahaka/instalar.exe`, `C:\x\atalho.LNK`, `/home/dahaka/script.sh`, `/home/dahaka/app.AppImage`, `C:\x\a.exe.`, `C:\x\a.exe . .`, `C:\x\a.exe::$DATA`, `C:\x\a.pdf:b.exe:$DATA` | programa |

#### Duração

**No arquivo:** `M:SS` (M com 1 a 3 algarismos) ou `H:MM:SS` (H com 1 ou 2), minutos e segundos do relógio com dois algarismos de 00 a 59; zeros à esquerda valem; zero é recusado. É o que o agente lê na página do YouTube, sem conta de cabeça. O banco guarda segundos; `v_material.duracao` devolve a forma do YouTube (`M:SS` abaixo de uma hora, `H:MM:SS` acima, sem zero à esquerda), que reimporta igual.

| Arquivo | Segundos | `v_material.duracao` |
|---|---|---|
| `"35:59"` | 2159 | `35:59` |
| `"0:42"` | 42 | `0:42` |
| `"75:00"` | 4500 | `1:15:00` |
| `"01:05:30"` | 3930 | `1:05:30` |
| `"100:00"` | 6000 | `1:40:00` |
| `"4:35:48"` | 16548 | `4:35:48` |
| `"1h20"`, `"35"`, `"1:5"`, `"1:60"`, `"100:00:00"` | recusa: não é uma duração válida | |
| `2538` (número) | recusa: precisa ser um texto | |
| `"0:00"` | recusa: a duração é zero | |
