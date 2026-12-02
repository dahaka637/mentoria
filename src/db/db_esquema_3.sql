-- db_esquema_3.sql — migração 3: os materiais de estudo (vídeos, PDFs, artigos) ligados aos itens do
-- edital, o progresso do dono neles, o cache do YouTube e as visões dos agentes (descritos em
-- brain/API/banco-de-dados.md e brain/API/conteudo/materiais.md).
--
-- Roda como as migrações 1 e 2: numa transação, instrução por instrução, sobre a versão 2, e termina
-- gravando PRAGMA user_version = 3. Depois de publicada, não muda mais. Nada aqui depende das funções
-- que o programa registra na conexão (youtube_id, link_problema): o esquema e as visões abrem em
-- qualquer sqlite3, inclusive o dos agentes.
--
-- Definição × progresso × cache. material é a DEFINIÇÃO: escrita pela importação (agentes) e pelo
-- cadastro do app (dono). material_feito é o PROGRESSO: só o app escreve, preso à chave e sem chave
-- estrangeira, como as marcações do edital. youtube é CACHE: o que o YouTube disse de um vídeo ou
-- lista (título, canal, miniatura), buscado uma vez pela plataforma e guardado para sempre.
--
-- Um material nunca é apagado de verdade: excluir marca excluido_em (a lápide). Assim um arquivo
-- escrito antes da exclusão não traz o material de volta (a importação compara escrito_em com a
-- exclusão), e o "Desfazer" do app só limpa a marca.

-- ---- Vocabulário -----------------------------------------------------------------------------
-- Dado, não código, como crono_tipo: o app lê nome, ícone e os rótulos de contagem daqui ("8
-- vídeos · 1 PDF"), os agentes leem a descrição. Um tipo novo é uma migração nova.

-- icone: nome no índice brain/API/icones.txt (estilo solid). singular e plural: a
-- contagem por tipo ("1 vídeo", "2 PDFs").
CREATE TABLE material_tipo (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    icone     TEXT NOT NULL,
    singular  TEXT NOT NULL,
    plural    TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

INSERT INTO material_tipo (chave, ordem, nome, icone, singular, plural, descricao) VALUES
    ('video', 1, 'Vídeo', 'circle-play', 'vídeo', 'vídeos',
     'Aula ou explicação em vídeo: um vídeo ou uma lista do YouTube, ou um arquivo de vídeo.'),
    ('pdf', 2, 'PDF', 'file-pdf', 'PDF', 'PDFs',
     'Documento em PDF: apostila, manual, lei, prova anterior.'),
    ('artigo', 3, 'Artigo', 'file-lines', 'artigo', 'artigos',
     'Texto na web: lei no site oficial, artigo, página de órgão público.'),
    ('outro', 4, 'Outro', 'paperclip', 'outro', 'outros',
     'O que não cabe nos outros: planilha, mapa mental, áudio, site interativo.');

-- ---- Definição -------------------------------------------------------------------------------

-- Uma linha por importação que mudou algum material: quem escreveu, quando leu o banco
-- (escrito_em, a base da recusa de arquivo velho) e quando entrou. Como crono_plano.
CREATE TABLE material_lote (
    id           INTEGER PRIMARY KEY,
    chave        TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    escrito_em   TEXT NOT NULL CHECK (datetime(escrito_em) IS escrito_em),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    nota         TEXT,
    CHECK (escrito_em <= importado_em)
) STRICT;

-- O cache do YouTube, um registro por vídeo (id de 11 caracteres) ou lista (id de 12 a 64,
-- lista = 1). dados: o oEmbed (título e canal); imagem: a miniatura (os bytes JPEG como vieram,
-- 320×180, ou 480×360 com tarja quando a menor não existe). Cada parte é 'buscar' (falta),
-- 'ok' ou 'ausente' (o YouTube respondeu que não tem: não se busca de novo). miniatura_de é o
-- vídeo cuja miniatura serve: o próprio, num vídeo; o primeiro da lista, que o oEmbed diz, numa
-- lista. Uma falha passageira (sem rede, HTTP 5xx) soma uma tentativa e adia a próxima
-- (proxima_em, intervalo crescente); um sucesso zera as tentativas. Tabela com rowid: a miniatura
-- (10 a 30 KB) fica no fim da linha, fora do caminho das consultas da fila.
CREATE TABLE youtube (
    id           TEXT PRIMARY KEY CHECK (length(id) BETWEEN 11 AND 64
                                         AND id NOT GLOB '*[^A-Za-z0-9_-]*'),
    lista        INTEGER NOT NULL CHECK (lista = (length(id) <> 11)),
    dados        TEXT NOT NULL DEFAULT 'buscar' CHECK (dados IN ('buscar', 'ok', 'ausente')),
    imagem       TEXT NOT NULL DEFAULT 'buscar' CHECK (imagem IN ('buscar', 'ok', 'ausente')),
    tentativas   INTEGER NOT NULL DEFAULT 0 CHECK (tentativas BETWEEN 0 AND 1000000),
    proxima_em   TEXT CHECK (datetime(proxima_em) IS proxima_em),
    buscado_em   TEXT CHECK (datetime(buscado_em) IS buscado_em),
    titulo       TEXT,
    canal        TEXT,
    miniatura_de TEXT CHECK (length(miniatura_de) = 11 AND miniatura_de NOT GLOB '*[^A-Za-z0-9_-]*'),
    miniatura    BLOB CHECK (length(miniatura) BETWEEN 4 AND 1048576
                             AND substr(miniatura, 1, 3) = x'FFD8FF'),
    CHECK ((dados = 'ok') = (titulo IS NOT NULL)),
    CHECK ((imagem = 'ok') = (miniatura IS NOT NULL)),
    CHECK (lista OR miniatura_de = id),
    CHECK (imagem <> 'ok' OR miniatura_de IS NOT NULL)
) STRICT;

-- Um material: um link (http ou https) ou o caminho completo de um arquivo, ligado a um item do
-- edital (matéria, assunto ou tópico, pela chave completa). chave: dada pelo agente no arquivo, ou
-- "dono-AAAAMMDD-HHMMSS" quando o dono cadastra pelo app. item sem chave estrangeira, de propósito:
-- a ligação sobrevive à reimportação do edital (a de um item que sumiu aparece no item acima dele).
-- youtube: o vídeo ou a lista que o link aponta (reconhecido pelo programa ao gravar). segundos: a
-- duração (NULL = sem duração). descricao pode ter quebras de linha ("\n"). ordem: posição pedida
-- pelo agente dentro do grupo (NULL = depois, pela criação). autor e lote: quem escreveu o
-- conteúdo atual (lote NULL = o dono, pelo app). excluido_em e excluido_lote: a lápide (lote NULL =
-- excluído pelo dono, pelo app).
CREATE TABLE material (
    chave         TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                          AND chave NOT GLOB '*[^a-z0-9-]*'),
    item          TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    tipo          TEXT NOT NULL REFERENCES material_tipo (chave),
    titulo        TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    link          TEXT NOT NULL CHECK (length(link) BETWEEN 1 AND 2000),
    youtube       TEXT REFERENCES youtube (id),
    segundos      INTEGER CHECK (segundos BETWEEN 1 AND 359999),
    descricao     TEXT CHECK (length(descricao) BETWEEN 1 AND 300),
    ordem         INTEGER CHECK (ordem BETWEEN 1 AND 999),
    autor         TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote          INTEGER REFERENCES material_lote (id),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em   TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em   TEXT CHECK (datetime(excluido_em) IS excluido_em),
    excluido_lote INTEGER REFERENCES material_lote (id),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono'),
    CHECK (youtube IS NULL OR tipo = 'video'),
    CHECK (excluido_lote IS NULL OR excluido_em IS NOT NULL)
) STRICT, WITHOUT ROWID;

-- Os materiais de um cargo, de uma matéria ou de um item (faixa de chaves) e a cobertura por tópico.
CREATE INDEX material_item ON material (item);

-- ---- Progresso (só o app escreve) ------------------------------------------------------------

-- Existe = material estudado (a caixa "Estudado"), com o instante. Presa à chave: sobrevive à
-- reimportação e à lápide (um material restaurado volta com ela).
CREATE TABLE material_feito (
    material    TEXT PRIMARY KEY,
    estudado_em TEXT NOT NULL CHECK (datetime(estudado_em) IS estudado_em)
) STRICT, WITHOUT ROWID;

-- ---- Visões ----------------------------------------------------------------------------------
-- Contrato estável para os agentes (brain/API/analise.md), como as da migração 2: colunas só são
-- acrescentadas, por migração nova. Valem só os materiais vivos (sem lápide) do cargo ativo. A tela
-- lê as mesmas visões (v_material_materia e v_material): o que o agente conta é o que o dono vê.
--
-- grupo: o item em que o material aparece, o próprio item ou, se ele saiu do edital numa
-- reimportação, o item mais próximo acima dele que ainda existe (NULL se nem a matéria existe).
-- geral = 1 quando o grupo é a matéria (o grupo "Geral" da tela). assunto: o filho da matéria que
-- contém o grupo (o grupo da tela, que mostra o caminho do grupo abaixo dele); NULL no Geral. As
-- chaves só têm a-z, 0-9, '-' e '/', então os descendentes de K são as chaves entre 'K/' e 'K0'
-- ('0' vem logo depois de '/').

-- Cada material vivo do cargo ativo, com o grupo, o tipo, a origem (o canal do YouTube, o domínio
-- do link ou o nome do arquivo), o cache do YouTube, a duração como o YouTube mostra (M:SS ou
-- H:MM:SS), o progresso e, em json, o material no formato do arquivo de importação (para ler,
-- mudar e importar de volta: importar o que ela devolve, sem mudar nada, dá "igual").
-- youtube_situacao: buscando (falta o oEmbed ou a miniatura), pronto, parcial (uma das partes o
-- YouTube não tem: vídeo que não deixa incorporar, lista sem miniatura) ou indisponivel (nenhuma
-- das duas: vídeo removido ou privado, link a trocar).
--
-- vivo é MATERIALIZED: o grupo de cada material sai uma vez só (as junções abaixo o usam várias
-- vezes; sem isso, o SQLite refaz a subconsulta a cada uso, quadrático no número de materiais). O
-- item gravado existe quase sempre (busca pela chave); só o que saiu do edital procura o ancestral
-- entre os itens do cargo ativo.
CREATE VIEW v_material AS
WITH
    vivo AS MATERIALIZED (
        SELECT m.*,
               CASE WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = m.item) THEN m.item
                    ELSE (SELECT i.chave FROM item AS i
                          WHERE i.cargo = (SELECT valor FROM configuracao
                                           WHERE chave = 'cargo_ativo')
                            AND m.item > i.chave || '/' AND m.item < i.chave || '0'
                          ORDER BY length(i.chave) DESC
                          LIMIT 1)
               END AS grupo,
               iif(m.link GLOB '[hH][tT][tT][pP]://*' OR m.link GLOB '[hH][tT][tT][pP][sS]://*',
                   substr(m.link, instr(m.link, '://') + 3), NULL) AS resto,
               replace(m.link, '\', '/') AS barra,
               CASE WHEN m.segundos IS NULL THEN NULL
                    WHEN m.segundos < 3600 THEN printf('%d:%02d', m.segundos / 60, m.segundos % 60)
                    ELSE printf('%d:%02d:%02d', m.segundos / 3600, m.segundos / 60 % 60,
                                m.segundos % 60)
               END AS duracao
        FROM material AS m
        WHERE m.excluido_em IS NULL
          AND m.item > (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo') || '/'
          AND m.item < (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo') || '0'
    ),
    -- O domínio: do fim de "://" até o primeiro caractere que não é de domínio nem porta.
    host AS (
        SELECT chave,
               lower(substr(resto, 1, length(resto) - length(ltrim(resto,
                   'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-:')))) AS h
        FROM vivo
        WHERE resto IS NOT NULL
    )
SELECT m.chave, m.item, m.item = m.grupo AS item_existe, m.grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, a.chave AS assunto,
       a.nome AS assunto_nome, g.materia, g.materia_nome, g.materia_ordem,
       m.tipo, t.nome AS tipo_nome, m.titulo, m.link,
       CASE WHEN m.youtube IS NOT NULL THEN coalesce(y.canal, 'YouTube')
            WHEN m.resto IS NOT NULL THEN
                iif(hs.d GLOB 'www.*', substr(hs.d, 5), hs.d)
            ELSE substr(m.barra, length(rtrim(m.barra, replace(m.barra, '/', ''))) + 1)
       END AS origem,
       m.youtube, y.titulo AS youtube_titulo, y.canal AS youtube_canal,
       CASE WHEN m.youtube IS NULL THEN NULL
            WHEN y.dados = 'buscar' OR y.imagem = 'buscar' THEN 'buscando'
            WHEN y.dados = 'ausente' AND y.imagem = 'ausente' THEN 'indisponivel'
            WHEN y.dados = 'ausente' OR y.imagem = 'ausente' THEN 'parcial'
            ELSE 'pronto'
       END AS youtube_situacao,
       m.segundos, m.duracao, m.descricao, m.ordem, m.autor, l.chave AS lote, m.criado_em,
       m.alterado_em, f.estudado_em,
       json_patch('{}', json_object('chave', m.chave, 'item', m.item, 'tipo', m.tipo,
                                    'titulo', m.titulo, 'link', m.link, 'duracao', m.duracao,
                                    'descricao', m.descricao, 'ordem', m.ordem)) AS json
FROM vivo AS m
LEFT JOIN (SELECT chave, substr(h, 1, instr(h || ':', ':') - 1) AS d FROM host) AS hs
       ON hs.chave = m.chave
LEFT JOIN v_item AS g ON g.chave = m.grupo
-- O assunto: entre os filhos da matéria (índice item_pai), o que é o grupo ou está acima dele.
LEFT JOIN item AS a
       ON a.pai = g.materia
      AND (a.chave = m.grupo OR (m.grupo > a.chave || '/' AND m.grupo < a.chave || '0'))
JOIN material_tipo AS t ON t.chave = m.tipo
LEFT JOIN youtube AS y ON y.id = m.youtube
LEFT JOIN material_lote AS l ON l.id = m.lote
LEFT JOIN material_feito AS f ON f.material = m.chave;

-- Por matéria do cargo ativo (todas, com material ou não): a primeira tela de Materiais. itens:
-- quantos itens do edital têm material, sem contar o grupo Geral. segundos: soma das durações
-- conhecidas; sem_duracao: quantos materiais não têm duração.
CREATE VIEW v_material_materia AS
SELECT mt.chave AS materia, mt.nome, mt.ordem,
       count(v.chave) AS materiais, count(v.estudado_em) AS estudados,
       count(DISTINCT v.grupo) FILTER (WHERE NOT v.geral) AS itens,
       coalesce(sum(v.segundos), 0) AS segundos,
       coalesce(sum(v.segundos) FILTER (WHERE v.estudado_em IS NOT NULL), 0) AS segundos_estudados,
       count(v.chave) FILTER (WHERE v.segundos IS NULL) AS sem_duracao
FROM item AS mt
LEFT JOIN v_material AS v ON v.materia = mt.chave
WHERE mt.pai IS NULL AND mt.cargo = (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo')
GROUP BY mt.chave;

-- Cobertura por tópico (item marcável do cargo ativo): o material ligado a um assunto cobre os
-- tópicos dele; o ligado à matéria inteira (Geral) não conta, como em v_bloco_topico. proprios:
-- ligados ao próprio tópico. Tópicos sem material: WHERE materiais = 0.
CREATE VIEW v_material_topico AS
SELECT t.chave, t.nome, t.rotulo, t.pos, t.materia, t.materia_nome, t.materia_pontos, t.marcado_em,
       count(v.chave) AS materiais,
       count(v.chave) FILTER (WHERE v.grupo = t.chave) AS proprios,
       count(v.estudado_em) AS estudados,
       count(v.chave) FILTER (WHERE v.tipo = 'video') AS videos,
       count(v.chave) FILTER (WHERE v.tipo IN ('pdf', 'artigo')) AS textos,
       coalesce(sum(v.segundos), 0) AS segundos
FROM v_item AS t
LEFT JOIN v_material AS v
       ON NOT v.geral
      AND (v.grupo = t.chave OR (t.chave > v.grupo || '/' AND t.chave < v.grupo || '0'))
WHERE t.topico
GROUP BY t.chave;

-- O que falta estudar: materiais vivos não marcados como estudados, com quantos tópicos o grupo
-- cobre e quantos deles já estão marcados no edital (0 e 0 no grupo Geral).
CREATE VIEW v_material_por_estudar AS
SELECT v.chave, v.materia, v.materia_nome, v.grupo, v.grupo_rotulo, v.grupo_pos, v.tipo, v.titulo,
       v.duracao, v.segundos, v.link, v.youtube_situacao,
       count(t.chave) AS topicos, count(mc.item) AS topicos_marcados
FROM v_material AS v
-- item e marcacao direto (não v_item, que é recursiva): a faixa de chaves usa a chave primária.
LEFT JOIN item AS t
       ON NOT v.geral
      AND (t.chave = v.grupo OR (t.chave > v.grupo || '/' AND t.chave < v.grupo || '0'))
      AND NOT EXISTS (SELECT 1 FROM item AS f WHERE f.pai = t.chave)
LEFT JOIN marcacao AS mc ON mc.item = t.chave
WHERE v.estudado_em IS NULL
GROUP BY v.chave;

PRAGMA user_version = 3;
