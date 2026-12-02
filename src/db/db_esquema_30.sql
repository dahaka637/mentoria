-- db_esquema_30.sql — a prova de fogo (brain/API/banco-de-dados.md, "As contas prontas"): as telas
-- sem varrer o banco inteiro para mostrar uma parte dele.
--
-- Medido no volume fogo (./build.sh volume fogo: 100 mil questões, um milhão de respostas, 5 mil
-- simulados, 10 mil notas, 30 mil materiais), com o perfil do SQLite (VOLUME_SQL_LENTO):
--
-- 1. v_simulado agregava todos os simulados (as questões e as sessões de cada um, e as questões de
--    cada matéria de todos eles, para dizer se o simulado é completo) antes de filtrar. O SQLite
--    não leva o filtro de uma junção para dentro de uma CTE agrupada: as ligações da semana do
--    Cronograma (dois ou três simulados) levavam 210 ms. Agora cada coluna é uma subconsulta do
--    próprio simulado pelos índices (simulado_questao pela chave, simulado_sessao_simulado): a
--    visão se desdobra em quem a lê, e só as linhas pedidas são calculadas (210 → 7 ms).
-- 2. v_nota ganha a coluna palavras (nota.palavras, migração 21): a lista das notas a buscava numa
--    subconsulta, a segunda leitura de cada nota.
-- 3. resumo_material_item: as contas dos materiais vivos por item e tipo, mantidas por gatilho
--    como as da migração 26. A visão geral de Materiais (v_material_materia e os tipos de cada
--    matéria) somava v_material inteira duas vezes (290 ms); agora soma as contas, uma linha por
--    item e tipo. Nova: v_material_grupo, as contas por grupo e tipo (o grupo de v_material).
-- 4. v_material_topico soma as mesmas contas, sem materializar v_material inteira (0,42 s → ms).
-- 5. v_topico calcula cada bloco uma vez, e v_contato começa pelos blocos concluídos.
-- 6. Dois índices parciais para a fila do cache do YouTube, que lia todos os vídeos a cada abertura
--    do app (60 ms → 0,03 ms quando não há o que buscar).
--
-- As visões têm as mesmas colunas (v_nota, uma a mais, no fim) e o mesmo resultado de antes: o
-- oráculo de tests/test_questoes.c (test_contas_oraculo) as compara com as definições da v24 depois
-- de cada caminho de escrita.

-- ---- 1. v_simulado ------------------------------------------------------------------------------

DROP VIEW v_simulado;
CREATE VIEW v_simulado AS
SELECT s.chave, s.titulo, s.prevista_em, s.duracao_min,
       (SELECT count(*) FROM simulado_questao AS q WHERE q.simulado = s.chave) AS questoes,
       (SELECT sum(q.valor_centesimos) FROM simulado_questao AS q WHERE q.simulado = s.chave)
           AS maximo_centesimos,
       s.minimo_centesimos,
       -- Completo: cada matéria do cargo com questões previstas tem exatamente esse número nele.
       (SELECT count(*) FROM item AS i
        WHERE i.cargo = s.cargo AND i.pai IS NULL AND i.questoes IS NOT NULL)
       = (SELECT count(*)
          FROM (SELECT q.materia, count(*) AS n FROM simulado_questao AS q
                WHERE q.simulado = s.chave GROUP BY q.materia) AS m
          JOIN item AS i ON i.chave = m.materia
          WHERE m.n = i.questoes) AS completo,
       (SELECT count(*) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL AND x.entregue_em IS NOT NULL)
           AS entregues,
       (SELECT max(x.id) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL AND x.entregue_em IS NULL)
           AS sessao_aberta,
       (SELECT max(x.entregue_em) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL) AS ultima_entrega,
       s.autor, l.chave AS lote, s.criado_em, s.alterado_em
FROM simulado AS s
LEFT JOIN ia_lote AS l ON l.id = s.lote
WHERE s.excluido_em IS NULL
  AND EXISTS (SELECT 1 FROM simulado_questao AS q WHERE q.simulado = s.chave);

-- ---- 2. v_nota ----------------------------------------------------------------------------------

-- A da migração 26, com palavras no fim.
DROP VIEW v_nota;
CREATE VIEW v_nota AS
WITH
    viva AS NOT MATERIALIZED (
        SELECT p.nota AS chave, p.item AS principal,
               coalesce(e.chave,
                        (SELECT i.chave FROM item AS i
                         WHERE i.cargo = (SELECT cargo FROM v_escopo)
                           AND p.item > i.chave || '/' AND p.item < i.chave || '0'
                         ORDER BY length(i.chave) DESC
                         LIMIT 1)) AS grupo
        FROM nota_item AS p
        LEFT JOIN item AS e ON e.chave = p.item
        WHERE p.principal
          AND p.nota NOT IN (SELECT x.chave FROM nota AS x WHERE x.excluido_em IS NOT NULL)
          AND p.item > (SELECT cargo FROM v_escopo) || '/'
          AND p.item < (SELECT cargo FROM v_escopo) || '0'
    )
SELECT n.chave, n.tipo, (SELECT t.nome FROM nota_tipo AS t WHERE t.chave = n.tipo) AS tipo_nome,
       n.titulo, n.versao,
       v.principal, v.principal = v.grupo AS principal_existe, v.grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, g.materia,
       g.materia_nome, g.materia_ordem, g.materia_pontos,
       (SELECT count(*) FROM nota_item AS i WHERE i.nota = n.chave) AS itens,
       length(n.markdown) AS caracteres,
       (SELECT count(*) FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL) AS imagens,
       n.autor, (SELECT l.chave FROM nota_lote AS l WHERE l.id = n.lote) AS lote, n.criado_em,
       n.alterado_em,
       coalesce(r.revisoes, 0) AS revisoes, r.primeira_em AS primeira_revisao,
       r.ultima_em AS ultima_revisao,
       r.versao AS versao_revisada,
       (SELECT f.favoritada_em FROM nota_favorita AS f WHERE f.nota = n.chave) AS favoritada_em,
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
           AS json,
       n.palavras
FROM viva AS v
JOIN nota AS n ON n.chave = v.chave
LEFT JOIN v_item AS g ON g.chave = v.grupo
LEFT JOIN resumo_nota AS r ON r.nota = n.chave;

-- ---- 3. As contas dos materiais -----------------------------------------------------------------

-- Os materiais vivos (sem excluido_em) de cada item e tipo: quantos, os estudados (com linha em
-- material_feito), os segundos dos que têm duração e dos estudados entre eles, e os sem duração.
-- A chave é a do item do material, exista ele no edital ou não (v_material_grupo acha o grupo).
CREATE TABLE resumo_material_item (
    item               TEXT NOT NULL,
    tipo               TEXT NOT NULL,
    materiais          INTEGER NOT NULL CHECK (materiais >= 0),
    estudados          INTEGER NOT NULL CHECK (estudados BETWEEN 0 AND materiais),
    segundos           INTEGER NOT NULL CHECK (segundos >= 0),
    segundos_estudados INTEGER NOT NULL CHECK (segundos_estudados BETWEEN 0 AND segundos),
    sem_duracao        INTEGER NOT NULL CHECK (sem_duracao BETWEEN 0 AND materiais),
    PRIMARY KEY (item, tipo)
) STRICT, WITHOUT ROWID;

INSERT INTO resumo_material_item (item, tipo, materiais, estudados, segundos, segundos_estudados,
                                  sem_duracao)
SELECT m.item, m.tipo, count(*), count(f.material), coalesce(sum(m.segundos), 0),
       coalesce(sum(m.segundos) FILTER (WHERE f.material IS NOT NULL), 0),
       count(*) FILTER (WHERE m.segundos IS NULL)
FROM material AS m
LEFT JOIN material_feito AS f ON f.material = m.chave
WHERE m.excluido_em IS NULL
GROUP BY m.item, m.tipo;

-- Os gatilhos. Somar vai por INSERT ... ON CONFLICT; tirar, por UPDATE (o CHECK confere a linha
-- proposta do INSERT antes do conflito), e a linha que zera sai na hora. O material entra, sai e
-- muda de chave, item, tipo, duração ou exclusão; o estudado entra, sai e muda de material.
CREATE TRIGGER resumo_material_item_inclui AFTER INSERT ON material
WHEN NEW.excluido_em IS NULL
BEGIN
    INSERT INTO resumo_material_item (item, tipo, materiais, estudados, segundos,
                                      segundos_estudados, sem_duracao)
    SELECT NEW.item, NEW.tipo, 1, f.n, coalesce(NEW.segundos, 0), f.n * coalesce(NEW.segundos, 0),
           NEW.segundos IS NULL
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = NEW.chave) AS f
    WHERE true
    ON CONFLICT (item, tipo) DO UPDATE
    SET materiais = materiais + 1, estudados = estudados + excluded.estudados,
        segundos = segundos + excluded.segundos,
        segundos_estudados = segundos_estudados + excluded.segundos_estudados,
        sem_duracao = sem_duracao + excluded.sem_duracao;
END;

CREATE TRIGGER resumo_material_item_apaga AFTER DELETE ON material
WHEN OLD.excluido_em IS NULL
BEGIN
    UPDATE resumo_material_item
    SET materiais = materiais - 1, estudados = estudados - f.n,
        segundos = segundos - coalesce(OLD.segundos, 0),
        segundos_estudados = segundos_estudados - f.n * coalesce(OLD.segundos, 0),
        sem_duracao = sem_duracao - (OLD.segundos IS NULL)
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = OLD.chave) AS f
    WHERE item = OLD.item AND tipo = OLD.tipo;
    DELETE FROM resumo_material_item WHERE item = OLD.item AND tipo = OLD.tipo AND materiais = 0;
END;

CREATE TRIGGER resumo_material_item_muda
AFTER UPDATE OF chave, item, tipo, segundos, excluido_em ON material
WHEN NEW.chave IS NOT OLD.chave OR NEW.item IS NOT OLD.item OR NEW.tipo IS NOT OLD.tipo
     OR NEW.segundos IS NOT OLD.segundos OR (NEW.excluido_em IS NULL) <> (OLD.excluido_em IS NULL)
BEGIN
    UPDATE resumo_material_item
    SET materiais = materiais - 1, estudados = estudados - f.n,
        segundos = segundos - coalesce(OLD.segundos, 0),
        segundos_estudados = segundos_estudados - f.n * coalesce(OLD.segundos, 0),
        sem_duracao = sem_duracao - (OLD.segundos IS NULL)
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = OLD.chave) AS f
    WHERE OLD.excluido_em IS NULL AND item = OLD.item AND tipo = OLD.tipo;
    DELETE FROM resumo_material_item WHERE item = OLD.item AND tipo = OLD.tipo AND materiais = 0;
    INSERT INTO resumo_material_item (item, tipo, materiais, estudados, segundos,
                                      segundos_estudados, sem_duracao)
    SELECT NEW.item, NEW.tipo, 1, f.n, coalesce(NEW.segundos, 0), f.n * coalesce(NEW.segundos, 0),
           NEW.segundos IS NULL
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = NEW.chave) AS f
    WHERE NEW.excluido_em IS NULL
    ON CONFLICT (item, tipo) DO UPDATE
    SET materiais = materiais + 1, estudados = estudados + excluded.estudados,
        segundos = segundos + excluded.segundos,
        segundos_estudados = segundos_estudados + excluded.segundos_estudados,
        sem_duracao = sem_duracao + excluded.sem_duracao;
END;

CREATE TRIGGER resumo_material_item_estudado AFTER INSERT ON material_feito
BEGIN
    UPDATE resumo_material_item
    SET estudados = estudados + 1, segundos_estudados = segundos_estudados + coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = NEW.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
END;

CREATE TRIGGER resumo_material_item_desestudado AFTER DELETE ON material_feito
BEGIN
    UPDATE resumo_material_item
    SET estudados = estudados - 1, segundos_estudados = segundos_estudados - coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = OLD.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
END;

CREATE TRIGGER resumo_material_item_estudado_muda AFTER UPDATE OF material ON material_feito
WHEN NEW.material IS NOT OLD.material
BEGIN
    UPDATE resumo_material_item
    SET estudados = estudados - 1, segundos_estudados = segundos_estudados - coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = OLD.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
    UPDATE resumo_material_item
    SET estudados = estudados + 1, segundos_estudados = segundos_estudados + coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = NEW.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
END;

-- Os materiais vivos do cargo em uso por grupo e tipo, das contas: o grupo é o de v_material (o
-- item do material ou, se ele saiu do edital, o item mais próximo acima dele que existe), achado
-- uma vez por item com material, não por material. Sem grupo (a matéria inteira saiu do edital),
-- grupo e materia são NULL. segundos e segundos_estudados somam só os que têm duração.
CREATE VIEW v_material_grupo AS
SELECT g.chave AS grupo, g.materia, g.nivel = 1 AS geral, r.tipo,
       sum(r.materiais) AS materiais, sum(r.estudados) AS estudados, sum(r.segundos) AS segundos,
       sum(r.segundos_estudados) AS segundos_estudados, sum(r.sem_duracao) AS sem_duracao
FROM resumo_material_item AS r
LEFT JOIN v_item AS g
       ON g.chave = CASE WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = r.item) THEN r.item
                         ELSE (SELECT i.chave FROM item AS i
                               WHERE i.cargo = (SELECT cargo FROM v_escopo)
                                 AND r.item > i.chave || '/' AND r.item < i.chave || '0'
                               ORDER BY length(i.chave) DESC
                               LIMIT 1)
                    END
WHERE r.item > (SELECT cargo FROM v_escopo) || '/'
  AND r.item < (SELECT cargo FROM v_escopo) || '0'
GROUP BY g.chave, r.tipo;

DROP VIEW v_material_materia;
CREATE VIEW v_material_materia AS
SELECT mt.chave AS materia, mt.nome, mt.ordem,
       coalesce(s.materiais, 0) AS materiais, coalesce(s.estudados, 0) AS estudados,
       coalesce(s.itens, 0) AS itens, coalesce(s.segundos, 0) AS segundos,
       coalesce(s.segundos_estudados, 0) AS segundos_estudados,
       coalesce(s.sem_duracao, 0) AS sem_duracao
FROM item AS mt
LEFT JOIN (SELECT g.materia, sum(g.materiais) AS materiais, sum(g.estudados) AS estudados,
                  count(DISTINCT g.grupo) FILTER (WHERE NOT g.geral) AS itens,
                  sum(g.segundos) AS segundos, sum(g.segundos_estudados) AS segundos_estudados,
                  sum(g.sem_duracao) AS sem_duracao
           FROM v_material_grupo AS g
           GROUP BY g.materia) AS s
       ON s.materia = mt.chave
WHERE mt.pai IS NULL AND mt.cargo = (SELECT cargo FROM v_escopo);

-- ---- 4. v_material_topico ----------------------------------------------------------------------

-- v_material_topico (a cobertura de materiais de cada tópico) materializava v_material inteira (os
-- 30 mil materiais do volume fogo, 0,42 s a cada leitura) para somar por tópico o que as contas por
-- grupo já somam: cada material conta no tópico do grupo dele e nos de baixo (item_ancestral),
-- como antes.
DROP VIEW v_material_topico;
CREATE VIEW v_material_topico AS
WITH
    g AS MATERIALIZED (
        SELECT grupo, tipo, materiais, estudados, segundos FROM v_material_grupo WHERE NOT geral
    )
SELECT t.chave, t.nome, t.rotulo, t.pos, t.materia, t.materia_nome, t.materia_pontos, t.marcado_em,
       coalesce(sum(g.materiais), 0) AS materiais,
       coalesce(sum(g.materiais) FILTER (WHERE g.grupo = t.chave), 0) AS proprios,
       coalesce(sum(g.estudados), 0) AS estudados,
       coalesce(sum(g.materiais) FILTER (WHERE g.tipo = 'video'), 0) AS videos,
       coalesce(sum(g.materiais) FILTER (WHERE g.tipo IN ('pdf', 'legislacao')), 0) AS textos,
       coalesce(sum(g.segundos), 0) AS segundos
FROM v_item AS t
LEFT JOIN (item_ancestral AS a JOIN g ON g.grupo = a.ancestral) ON a.item = t.chave
WHERE t.topico
GROUP BY t.chave;

-- ---- 5. Os tópicos e os contatos ---------------------------------------------------------------

-- v_topico calculava as colunas de v_bloco (a situação, o concluído, o tempo) uma vez por par
-- bloco × tópico (61 mil no volume fogo); agora uma vez por bloco (30 mil): a página de topicos da
-- ferramenta, 0,37 → 0,24 s nessa parte. v_contato começa pelos blocos concluídos (os únicos que
-- dão contato pelo primeiro ramo): 0,13 → 0,09 s nele. Os dois, o mesmo resultado.
DROP VIEW v_topico;
CREATE VIEW v_topico AS
WITH
    hoje (d) AS (SELECT hoje FROM v_virada),
    -- As colunas de cada bloco, uma vez por bloco (não por par bloco × tópico).
    blo AS MATERIALIZED (SELECT data, bloco, concluido_em, segundos_foco, situacao FROM v_bloco),
    cob AS (
        SELECT bt.topico, count(*) AS blocos, count(b.concluido_em) AS blocos_feitos,
               sum(b.segundos_foco) AS segundos_foco,
               count(*) FILTER (WHERE b.situacao = 'atrasado') AS atrasos,
               min(b.data) FILTER (WHERE b.situacao = 'planejado') AS proximo
        FROM v_bloco_topico AS bt
        JOIN blo AS b ON b.data = bt.data AND b.bloco = bt.bloco
        GROUP BY bt.topico
    ),
    con AS (
        SELECT topico,
               count(*) FILTER (WHERE tipo IN ('teoria', 'leitura')) AS estudos,
               count(*) FILTER (WHERE tipo = 'revisao') AS revisoes,
               count(*) FILTER (WHERE tipo = 'questoes') AS baterias,
               min(dia) FILTER (WHERE tipo IN ('teoria', 'leitura', 'questoes')) AS primeiro,
               max(dia) FILTER (WHERE tipo = 'revisao') AS ultima_revisao,
               max(dia) AS ultimo
        FROM v_contato
        GROUP BY topico
    ),
    t AS (
        SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.materia, vi.materia_nome,
               vi.materia_pontos, vi.marcado_em,
               coalesce(cob.blocos, 0) AS blocos, coalesce(cob.blocos_feitos, 0) AS blocos_feitos,
               coalesce(con.estudos, 0) AS estudos, coalesce(con.revisoes, 0) AS revisoes,
               coalesce(con.baterias, 0) AS baterias,
               coalesce(cob.segundos_foco, 0) AS segundos_foco,
               coalesce(cob.atrasos, 0) AS atrasos,
               iif(con.primeiro IS NULL OR vi.marcado_em < con.primeiro, vi.marcado_em, con.primeiro)
                   AS primeiro_estudo,
               con.ultima_revisao,
               iif(con.ultimo IS NULL OR vi.marcado_em > con.ultimo, vi.marcado_em, con.ultimo)
                   AS ultimo_contato,
               cob.proximo
        FROM v_item AS vi
        LEFT JOIN cob ON cob.topico = vi.chave
        LEFT JOIN con ON con.topico = vi.chave
        WHERE vi.topico
    )
SELECT t.*,
       CAST(julianday((SELECT d FROM hoje)) - julianday(ultimo_contato) AS INTEGER)
           AS dias_sem_contato
FROM t;

DROP VIEW v_contato;
CREATE VIEW v_contato AS
SELECT topico, data, bloco, tipo, min(dia) AS dia
FROM (
    SELECT bt.topico, bt.data, bt.bloco, b.tipo,
           date(f.concluido_em, (SELECT desvio FROM v_virada)) AS dia
    FROM crono_bloco_feito AS f
    CROSS JOIN crono_bloco AS b ON b.data = f.data AND b.chave = f.bloco
    CROSS JOIN v_bloco_topico AS bt ON bt.data = f.data AND bt.bloco = f.bloco
    UNION ALL
    SELECT bt.topico, bt.data, bt.bloco, b.tipo, date(tf.atualizado_em, (SELECT desvio FROM v_virada))
    FROM crono_tarefa AS t
    JOIN crono_tarefa_feito AS tf
         ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave
        AND tf.quantidade >= coalesce(t.meta, 1)
    JOIN crono_bloco AS b ON b.data = t.data AND b.chave = t.bloco
    JOIN v_bloco_topico AS bt
         ON bt.data = t.data AND bt.bloco = t.bloco
        AND (bt.topico = t.item OR (bt.topico > t.item || '/' AND bt.topico < t.item || '0'))
    WHERE t.item IS NOT NULL
      AND NOT EXISTS (SELECT 1 FROM crono_bloco_feito AS f WHERE f.data = t.data AND f.bloco = t.bloco)
)
GROUP BY topico, data, bloco;

-- ---- 6. A fila do cache do YouTube --------------------------------------------------------------

-- A fila (db_material.c, DB_SQL_YOUTUBE_A_BUSCAR) roda a cada abertura do app e lia todos os vídeos
-- (18 mil no volume fogo, cada linha com a miniatura): 60 ms para achar, quase sempre, nada. O
-- índice parcial guarda só os que faltam buscar, e o dos materiais com vídeo responde se algum
-- material vivo ainda cita o vídeo.
CREATE INDEX youtube_a_buscar ON youtube (proxima_em)
WHERE dados = 'buscar' OR (imagem = 'buscar' AND miniatura_de IS NOT NULL);
CREATE INDEX material_youtube ON material (youtube) WHERE youtube IS NOT NULL;

PRAGMA user_version = 30;
