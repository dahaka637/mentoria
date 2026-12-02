-- db_esquema_4.sql — migração 4: as notas de revisão (markdown escrito pelos agentes) ligadas aos itens
-- do edital, com as versões, as imagens, as revisões e as favoritas do dono e as visões dos agentes
-- (descritas em brain/API/banco-de-dados.md e brain/API/conteudo/notas.md).
--
-- Roda como as anteriores: numa transação, instrução por instrução, sobre a versão 3, e termina
-- gravando PRAGMA user_version = 4. Depois de publicada, não muda mais. Nada aqui depende das
-- funções que o programa registra na conexão: o esquema e as visões abrem em qualquer sqlite3.
--
-- Definição × progresso. nota, nota_item, nota_imagem e nota_versao são a DEFINIÇÃO: só a
-- importação escreve (o dono, nesta fase, só lê). nota_revisao e nota_favorita são o PROGRESSO: só
-- o app escreve, presos à chave da nota e sem chave estrangeira, como as marcações do edital.
--
-- Nada se perde: a importação que muda uma nota guarda a versão anterior inteira em nota_versao (e
-- as imagens dela ficam em nota_imagem, com a faixa de versões em que valem), e apagar deixa uma
-- lápide (excluido_em), como nos materiais. As tabelas com o texto ou os bytes têm rowid: a linha
-- passa de uma página, e o SQLite só recomenda WITHOUT ROWID para linhas pequenas.

-- ---- Vocabulário -----------------------------------------------------------------------------
-- Dado, não código, como material_tipo: o app lê nome e ícone daqui, os agentes leem a descrição
-- (o que cada tipo é, da especificação, seção 12.3). Um tipo novo é uma migração nova.

-- icone: nome no índice brain/API/icones.txt (estilo solid).
CREATE TABLE nota_tipo (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    icone     TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

INSERT INTO nota_tipo (chave, ordem, nome, icone, descricao) VALUES
    ('base', 1, 'Nota-base', 'book-open',
     'Consolidação dos conceitos de um tópico depois do primeiro estudo.'),
    ('resumo', 2, 'Resumo de revisão', 'list-check',
     'Recuperação objetiva dos conceitos essenciais, para revisar.'),
    ('dificuldade', 3, 'Nota de dificuldade', 'triangle-exclamation',
     'Reforço de um erro ou de uma dúvida que se repete nas questões do dono.'),
    ('comparacao', 4, 'Comparação', 'right-left',
     'Diferenças entre conceitos que costumam ser confundidos.'),
    ('legislacao', 5, 'Legislação', 'gavel',
     'Regras, exceções e alterações de uma norma, com os artigos.'),
    ('simulado', 6, 'Nota de simulado', 'clipboard-check',
     'Correção comentada e síntese das dificuldades de um simulado.'),
    ('vespera', 7, 'Revisão de véspera', 'hourglass-end',
     'Síntese curta e prioritária para os últimos dias; não substitui a revisão regular.');

-- ---- Definição -------------------------------------------------------------------------------

-- Uma linha por importação que mudou alguma nota: quem escreveu, quando leu o banco (escrito_em, a
-- base da recusa de arquivo velho) e quando entrou. Como material_lote.
CREATE TABLE nota_lote (
    id           INTEGER PRIMARY KEY,
    chave        TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    escrito_em   TEXT NOT NULL CHECK (datetime(escrito_em) IS escrito_em),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    nota         TEXT,
    CHECK (escrito_em <= importado_em)
) STRICT;

-- Uma nota: o markdown inteiro (o dialeto de brain/API/conteudo/markdown.md), até 100 000
-- caracteres, sem os espaços e quebras de linha do fim. versao começa em 1 e sobe a cada mudança do
-- conteúdo (tipo, título, markdown, itens ou imagens). autor e lote: quem escreveu o conteúdo atual
-- (lote NULL só com autor 'dono', para quando o app editar notas). excluido_em e excluido_lote: a
-- lápide.
CREATE TABLE nota (
    chave         TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                          AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo          TEXT NOT NULL REFERENCES nota_tipo (chave),
    titulo        TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    markdown      TEXT NOT NULL CHECK (length(markdown) BETWEEN 1 AND 100000),
    versao        INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    autor         TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote          INTEGER REFERENCES nota_lote (id),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em   TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em   TEXT CHECK (datetime(excluido_em) IS excluido_em),
    excluido_lote INTEGER REFERENCES nota_lote (id),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono'),
    CHECK (excluido_lote IS NULL OR excluido_em IS NOT NULL)
) STRICT;

-- Os itens do edital de que a nota trata (matéria, assunto ou tópico, pela chave completa), na
-- ordem do arquivo, com exatamente um principal (o lugar da nota na lista; o "um" o índice
-- garante, o "exatamente" a importação). item sem chave estrangeira, de propósito: a ligação
-- sobrevive à reimportação do edital. Vale para a versão atual; as anteriores guardam os itens
-- delas em nota_versao.itens.
CREATE TABLE nota_item (
    nota      TEXT NOT NULL REFERENCES nota (chave),
    item      TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    ordem     INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 29),
    principal INTEGER NOT NULL CHECK (principal IN (0, 1)),
    PRIMARY KEY (nota, item)
) STRICT, WITHOUT ROWID;

CREATE UNIQUE INDEX nota_item_principal ON nota_item (nota) WHERE principal;

-- As notas de um item (ou de uma faixa de chaves: um assunto e o que está abaixo dele).
CREATE INDEX nota_item_item ON nota_item (item);

-- O conteúdo de cada versão que uma importação substituiu, inteiro: itens é a lista no formato do
-- arquivo ([{"item": ..., "principal": true}, ...]). alterado_em: quando esta versão foi escrita
-- (ela valeu até a seguinte, que está aqui ou na própria nota). As imagens de cada versão estão em
-- nota_imagem.
CREATE TABLE nota_versao (
    nota        TEXT NOT NULL REFERENCES nota (chave),
    versao      INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    tipo        TEXT NOT NULL REFERENCES nota_tipo (chave),
    titulo      TEXT NOT NULL,
    markdown    TEXT NOT NULL,
    itens       TEXT NOT NULL CHECK (json_valid(itens)),
    autor       TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote        INTEGER REFERENCES nota_lote (id),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    PRIMARY KEY (nota, versao)
) STRICT;

-- As imagens de uma nota, referidas no markdown pelo nome (![legenda](nome.png)): PNG ou JPEG, os
-- bytes como vieram (até 2 MiB, com a assinatura do tipo), e a largura e a altura que o
-- decodificador do programa leu na importação (até 4096 px). Uma linha vale das versões desde a
-- ate da nota (ate NULL = vale na atual): a imagem que não muda entre versões é uma linha só, e a
-- que muda ou sai fica guardada com a versão em que valia.
CREATE TABLE nota_imagem (
    nota    TEXT NOT NULL REFERENCES nota (chave),
    nome    TEXT NOT NULL CHECK (length(nome) BETWEEN 5 AND 70
                                 AND nome NOT GLOB '*[^a-z0-9.-]*'),
    desde   INTEGER NOT NULL CHECK (desde BETWEEN 1 AND 1000000),
    ate     INTEGER CHECK (ate BETWEEN desde AND 1000000),
    tipo    TEXT NOT NULL CHECK (tipo IN ('png', 'jpeg')),
    largura INTEGER NOT NULL CHECK (largura BETWEEN 1 AND 4096),
    altura  INTEGER NOT NULL CHECK (altura BETWEEN 1 AND 4096),
    bytes   BLOB NOT NULL CHECK (length(bytes) BETWEEN 8 AND 2097152
                                 AND iif(tipo = 'png', substr(bytes, 1, 8) = x'89504E470D0A1A0A',
                                         substr(bytes, 1, 3) = x'FFD8FF')),
    PRIMARY KEY (nota, nome, desde)
) STRICT;

-- Na versão atual, um nome é uma imagem só.
CREATE UNIQUE INDEX nota_imagem_atual ON nota_imagem (nota, nome) WHERE ate IS NULL;

-- ---- Progresso (só o app escreve) ------------------------------------------------------------

-- Cada "Marcar como revisada" do dono: a nota, a versão que ele leu e o instante. Uma nota
-- revisada várias vezes tem várias linhas (o "Revisado N×" do edital, a revisão espaçada). Presa à
-- chave: sobrevive à reimportação e à lápide (a revisão aconteceu).
CREATE TABLE nota_revisao (
    id          INTEGER PRIMARY KEY,
    nota        TEXT NOT NULL CHECK (length(nota) BETWEEN 1 AND 64),
    versao      INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    revisada_em TEXT NOT NULL CHECK (datetime(revisada_em) IS revisada_em)
) STRICT;

CREATE INDEX nota_revisao_nota ON nota_revisao (nota, revisada_em);

-- Existe = a nota é favorita do dono, desde favoritada_em. Uma importação não apaga uma favorita.
CREATE TABLE nota_favorita (
    nota          TEXT PRIMARY KEY CHECK (length(nota) BETWEEN 1 AND 64),
    favoritada_em TEXT NOT NULL CHECK (datetime(favoritada_em) IS favoritada_em)
) STRICT, WITHOUT ROWID;

-- ---- Visões ----------------------------------------------------------------------------------
-- Contrato estável para os agentes (brain/API/analise.md), como as anteriores: colunas só são acrescentadas,
-- por migração nova. A tela lê as mesmas (v_nota, v_nota_item): o que o agente conta é o que o
-- dono vê. Um assunto cobre os tópicos abaixo dele; a matéria inteira não cobre (como em
-- v_bloco_topico e v_material_topico). As chaves só têm a-z, 0-9, '-' e '/', então os
-- descendentes de K são as chaves entre 'K/' e 'K0'.

-- Cada nota viva cujo item principal é do cargo ativo. grupo: o item principal ou, se ele saiu do
-- edital numa reimportação, o item mais próximo acima dele que ainda existe (o lugar da nota na
-- lista). revisoes e ultima_revisao: as do dono; versao_revisada: a versão lida na última revisão
-- (menor que versao = a nota mudou depois da revisão). json: a nota no formato do arquivo de
-- importação, com cada imagem num arquivo de mesmo nome (para ler, mudar e importar de volta:
-- brain/API/conteudo/notas.md mostra como gravar as imagens com o sqlite3).
--
-- viva é MATERIALIZED: o grupo sai uma vez por nota (sem isso, o SQLite refaz a subconsulta a cada
-- uso). A matéria do grupo vem de v_item.
CREATE VIEW v_nota AS
WITH
    viva AS MATERIALIZED (
        SELECT n.chave, p.item AS principal,
               CASE WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = p.item) THEN p.item
                    ELSE (SELECT i.chave FROM item AS i
                          WHERE i.cargo = (SELECT valor FROM configuracao
                                           WHERE chave = 'cargo_ativo')
                            AND p.item > i.chave || '/' AND p.item < i.chave || '0'
                          ORDER BY length(i.chave) DESC
                          LIMIT 1)
               END AS grupo
        FROM nota AS n
        JOIN nota_item AS p ON p.nota = n.chave AND p.principal
        WHERE n.excluido_em IS NULL
          AND p.item > (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo') || '/'
          AND p.item < (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo') || '0'
    ),
    revisao AS (
        SELECT r.nota, count(*) AS revisoes, min(r.revisada_em) AS primeira_revisao,
               max(r.revisada_em) AS ultima_revisao,
               (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = r.nota
                ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1) AS versao_revisada
        FROM nota_revisao AS r
        GROUP BY r.nota
    )
SELECT n.chave, n.tipo, t.nome AS tipo_nome, n.titulo, n.versao,
       v.principal, v.principal = v.grupo AS principal_existe, v.grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, g.materia,
       g.materia_nome, g.materia_ordem, g.materia_pontos,
       (SELECT count(*) FROM nota_item AS i WHERE i.nota = n.chave) AS itens,
       length(n.markdown) AS caracteres,
       (SELECT count(*) FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL) AS imagens,
       n.autor, l.chave AS lote, n.criado_em, n.alterado_em,
       coalesce(r.revisoes, 0) AS revisoes, r.primeira_revisao, r.ultima_revisao,
       r.versao_revisada, f.favoritada_em,
       json_patch('{}', json_object(
           'chave', n.chave, 'tipo', n.tipo, 'titulo', n.titulo,
           'itens', json((SELECT json_group_array(iif(i.principal,
                                                      json_object('item', i.item,
                                                                  'principal', json('true')),
                                                      json_object('item', i.item))
                                                  ORDER BY i.ordem)
                          FROM nota_item AS i WHERE i.nota = n.chave)),
           'markdown', n.markdown,
           'imagens', json((SELECT iif(count(*) = 0, NULL,
                                       json_group_array(json_object('nome', m.nome,
                                                                    'arquivo', m.nome)
                                                        ORDER BY m.nome))
                            FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL))))
           AS json
FROM viva AS v
JOIN nota AS n ON n.chave = v.chave
JOIN nota_tipo AS t ON t.chave = n.tipo
LEFT JOIN v_item AS g ON g.chave = v.grupo
LEFT JOIN nota_lote AS l ON l.id = n.lote
LEFT JOIN revisao AS r ON r.nota = n.chave
LEFT JOIN nota_favorita AS f ON f.nota = n.chave;

-- Cada ligação de uma nota viva (de v_nota) a um item, na ordem do arquivo: o item como está no
-- edital (item_existe 0 se ele saiu numa reimportação: a ligação fica guardada, e o agente a
-- corrige), com o nível (1 = a matéria) e se é tópico.
CREATE VIEW v_nota_item AS
SELECT ni.nota, ni.item, ni.ordem, ni.principal, vi.chave IS NOT NULL AS item_existe,
       vi.nome AS item_nome, vi.rotulo AS item_rotulo, vi.pos AS item_pos, vi.nivel,
       vi.topico, vi.materia, vi.materia_nome, n.tipo, n.titulo
FROM nota_item AS ni
JOIN v_nota AS n ON n.chave = ni.nota
LEFT JOIN v_item AS vi ON vi.chave = ni.item;

-- As revisões por item do cargo ativo (todos os níveis): as notas que tratam do item (ligadas a ele
-- ou a um assunto acima dele; a ligada à matéria inteira conta só para a matéria) e as revisões do
-- dono nelas. notas: só as vivas; proprias: ligadas ao próprio item. revisoes, notas_revisadas,
-- primeira_revisao e ultima_revisao contam também as notas excluídas depois (a revisão
-- aconteceu). É o "Revisado N×" do edital.
CREATE VIEW v_revisao_item AS
WITH
    cobre AS (
        SELECT vi.chave AS item, ni.nota, ni.item = vi.chave AS propria
        FROM v_item AS vi
        JOIN nota_item AS ni
          ON ni.item = vi.chave
          OR (vi.chave > ni.item || '/' AND vi.chave < ni.item || '0'
              AND length(ni.item) - length(replace(ni.item, '/', '')) > 2)
    )
SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.nivel, vi.materia, vi.materia_nome,
       vi.materia_pontos, vi.topico, vi.marcado_em,
       count(DISTINCT c.nota) FILTER (WHERE n.excluido_em IS NULL) AS notas,
       count(DISTINCT c.nota) FILTER (WHERE n.excluido_em IS NULL AND c.propria) AS proprias,
       count(DISTINCT r.id) AS revisoes, count(DISTINCT r.nota) AS notas_revisadas,
       min(r.revisada_em) AS primeira_revisao, max(r.revisada_em) AS ultima_revisao
FROM v_item AS vi
LEFT JOIN cobre AS c ON c.item = vi.chave
LEFT JOIN nota AS n ON n.chave = c.nota
LEFT JOIN nota_revisao AS r ON r.nota = c.nota
GROUP BY vi.chave;

-- O que falta nas notas, uma linha por lacuna:
--   estudado_sem_nota  tópico já estudado (marcado no edital ou com estudo no cronograma: v_topico)
--                      que nenhuma nota viva cobre;
--   sem_nota           tópico ainda não estudado que nenhuma nota viva cobre;
--   nunca_revisada     nota viva que o dono nunca marcou como revisada.
-- chave e nome: o tópico (chave completa, rótulo com o caminho) ou a nota (chave, título). desde: o
-- primeiro estudo do tópico ou a criação da nota. pontos e pos: o peso da matéria na prova e a
-- posição no edital, para ordenar.
CREATE VIEW v_cobertura_notas AS
SELECT iif(t.primeiro_estudo IS NULL, 'sem_nota', 'estudado_sem_nota') AS lacuna,
       t.chave, t.rotulo AS nome, t.materia, t.materia_nome, t.materia_pontos AS pontos, t.pos,
       t.primeiro_estudo AS desde
FROM v_topico AS t
JOIN v_revisao_item AS r ON r.chave = t.chave
WHERE r.notas = 0
UNION ALL
SELECT 'nunca_revisada', n.chave, n.titulo, n.materia, n.materia_nome, n.materia_pontos,
       n.grupo_pos, n.criado_em
FROM v_nota AS n
WHERE n.revisoes = 0;

PRAGMA user_version = 4;
