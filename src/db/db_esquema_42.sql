-- db_esquema_42.sql — as discursivas nas baterias e nos simulados: depois das objetivas, cada uma
-- com o valor que o agente dá (em centésimos de ponto). A nota geral é a soma de valor × fração
-- obtida sobre a soma dos valores: na bateria, cada objetiva vale 1 ponto; no simulado, o valor da
-- matéria no edital (simulado_questao.valor_centesimos). A discursiva é feita na bateria quando é
-- feita no acervo (a última resposta: a curta respondida, a longa corrigida); a bateria do bloco do
-- Cronograma só conclui com as objetivas respondidas e as discursivas feitas, e espera a correção
-- ("aguardando") como a discursiva do bloco.

CREATE TABLE bateria_discursiva (
    bateria          TEXT NOT NULL REFERENCES bateria_todos (chave),
    discursiva       TEXT NOT NULL REFERENCES discursiva (chave),
    ordem            INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 10),
    valor_centesimos INTEGER NOT NULL CHECK (valor_centesimos BETWEEN 1 AND 100000),
    PRIMARY KEY (bateria, discursiva),
    UNIQUE (bateria, ordem)
) STRICT, WITHOUT ROWID;

CREATE INDEX bateria_discursiva_discursiva ON bateria_discursiva (discursiva);

CREATE TABLE simulado_discursiva (
    simulado         TEXT NOT NULL REFERENCES simulado_todos (chave),
    discursiva       TEXT NOT NULL REFERENCES discursiva (chave),
    ordem            INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 10),
    valor_centesimos INTEGER NOT NULL CHECK (valor_centesimos BETWEEN 1 AND 100000),
    PRIMARY KEY (simulado, discursiva),
    UNIQUE (simulado, ordem)
) STRICT, WITHOUT ROWID;

CREATE INDEX simulado_discursiva_discursiva ON simulado_discursiva (discursiva);

-- A resposta escrita numa prova de simulado fica presa à sessão dela (a nota da prova é a daquela
-- resposta e daquela correção): vai na entrega, e a curta só é conferida ali. NULL: fora de prova.
ALTER TABLE discursiva_resposta ADD COLUMN sessao INTEGER REFERENCES simulado_sessao (id);

-- Quando cada discursiva ficou feita (feito_em; NULL = por fazer) e se ela tem resposta esperando
-- a correção (aguardando): a curta conta na resposta (conferida), a longa na correção do agente. A
-- mesma regra do item discursiva do bloco (db_esquema_40.sql).
CREATE VIEW v_discursiva_feita AS
SELECT d.chave AS discursiva,
       (SELECT min(coalesce(c.corrigida_em, iif(r.conferida IS NOT NULL, r.enviada_em, NULL)))
        FROM discursiva_resposta AS r
        LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id
        WHERE r.discursiva = d.chave) AS feito_em,
       EXISTS (SELECT 1 FROM discursiva_resposta AS r WHERE r.discursiva = d.chave) AS respondida
FROM discursiva AS d;

-- ---- Os itens do bloco (os de db_esquema_40.sql) ------------------------------------------------

-- A bateria termina quando as objetivas foram respondidas e as discursivas, feitas (a última das
-- duas partes); espera a correção quando uma discursiva dela foi respondida e não está feita. A
-- bateria só de discursivas não tem resumo_bateria (as contas prontas são das objetivas).
DROP VIEW v_bloco_item_todos;
CREATE VIEW v_bloco_item_todos AS
SELECT cm.cargo, cm.data, cm.bloco, 'material' AS tipo, cm.material AS chave,
       mf.estudado_em AS feito_em, 0 AS aguardando
FROM crono_bloco_material_todos AS cm
JOIN material AS m ON m.chave = cm.material AND m.excluido_em IS NULL
LEFT JOIN material_feito AS mf ON mf.material = cm.material
UNION ALL
SELECT cb.cargo, cb.data, cb.bloco, 'bateria', cb.bateria,
       CASE WHEN coalesce(r.feitas, 0) < coalesce(r.questoes, 0) OR d.faltam > 0 THEN NULL
            WHEN r.ultima_em IS NULL THEN d.ultima_em
            WHEN d.ultima_em IS NULL THEN r.ultima_em
            ELSE max(r.ultima_em, d.ultima_em) END,
       coalesce(d.aguardando, 0) > 0
FROM crono_bloco_bateria_todos AS cb
JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
LEFT JOIN (SELECT bd.bateria, count(*) FILTER (WHERE f.feito_em IS NULL) AS faltam,
                  count(*) FILTER (WHERE f.feito_em IS NULL AND f.respondida) AS aguardando,
                  max(f.feito_em) AS ultima_em
           FROM bateria_discursiva AS bd
           JOIN discursiva AS x ON x.chave = bd.discursiva AND x.excluido_em IS NULL
           JOIN v_discursiva_feita AS f ON f.discursiva = bd.discursiva
           GROUP BY bd.bateria) AS d ON d.bateria = cb.bateria
WHERE r.bateria IS NOT NULL OR d.bateria IS NOT NULL
UNION ALL
SELECT cd.cargo, cd.data, cd.bloco, 'discursiva', cd.discursiva, f.feito_em, f.respondida
FROM crono_bloco_discursiva_todos AS cd
JOIN discursiva AS x ON x.chave = cd.discursiva AND x.excluido_em IS NULL
JOIN v_discursiva_feita AS f ON f.discursiva = cd.discursiva
UNION ALL
SELECT b.cargo, b.data, b.chave, 'simulado', b.simulado,
       (SELECT min(s.entregue_em) FROM simulado_sessao AS s
        WHERE s.simulado = b.simulado AND s.entregue_em IS NOT NULL
          AND s.descartada_em IS NULL), 0
FROM crono_bloco_todos AS b
JOIN simulado_todos AS st ON st.chave = b.simulado AND st.excluido_em IS NULL
WHERE b.simulado IS NOT NULL
UNION ALL
-- As notas da revisão: as ligadas a um tópico do bloco ou abaixo dele (as que a tela mostra),
-- revisadas no dia de estudo do bloco ou depois.
SELECT p.cargo, p.data, p.bloco, 'nota', p.nota,
       (SELECT min(r.revisada_em) FROM nota_revisao AS r
        WHERE r.nota = p.nota AND date(r.revisada_em, (SELECT desvio FROM v_virada)) >= p.data),
       0
FROM (SELECT DISTINCT bi.cargo, bi.data, bi.bloco, ni.nota
      FROM crono_bloco_item_todos AS bi
      JOIN crono_bloco_todos AS b
        ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
      JOIN item_ancestral AS a ON a.ancestral = bi.item
      JOIN nota_item AS ni ON ni.item = a.item
      JOIN nota AS n ON n.chave = ni.nota AND n.excluido_em IS NULL) AS p;

-- ---- Quem suja os blocos ---------------------------------------------------------------------

-- A composição da bateria (a importação reescreve as discursivas dela) e o andamento de cada
-- discursiva de uma bateria citada por um bloco (a resposta, a conferência e a correção).
CREATE TRIGGER crono_sujo_bateria_discursiva_entra AFTER INSERT ON bateria_discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = NEW.bateria;
END;

CREATE TRIGGER crono_sujo_bateria_discursiva_sai AFTER DELETE ON bateria_discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = OLD.bateria;
END;

CREATE TRIGGER crono_sujo_bateria_discursiva_muda AFTER UPDATE ON bateria_discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos
    WHERE bateria IN (OLD.bateria, NEW.bateria);
END;

CREATE TRIGGER crono_sujo_bateria_resposta AFTER INSERT ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva = NEW.discursiva;
END;

CREATE TRIGGER crono_sujo_bateria_resposta_sai AFTER DELETE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva = OLD.discursiva;
END;

CREATE TRIGGER crono_sujo_bateria_resposta_muda AFTER UPDATE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva IN (OLD.discursiva, NEW.discursiva);
END;

CREATE TRIGGER crono_sujo_bateria_corrigida AFTER INSERT ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM discursiva_resposta AS r
    JOIN bateria_discursiva AS bd ON bd.discursiva = r.discursiva
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE r.id = NEW.resposta;
END;

CREATE TRIGGER crono_sujo_bateria_descorrigida AFTER DELETE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM discursiva_resposta AS r
    JOIN bateria_discursiva AS bd ON bd.discursiva = r.discursiva
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE r.id = OLD.resposta;
END;

CREATE TRIGGER crono_sujo_bateria_recorrigida AFTER UPDATE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM discursiva_resposta AS r
    JOIN bateria_discursiva AS bd ON bd.discursiva = r.discursiva
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE r.id IN (OLD.resposta, NEW.resposta);
END;

-- A lápide e a chave de uma discursiva também mudam a bateria que a cita.
CREATE TRIGGER crono_sujo_bateria_discursiva_viva AFTER UPDATE OF chave, excluido_em ON discursiva
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva IN (OLD.chave, NEW.chave);
END;

-- ---- As visões dos agentes ---------------------------------------------------------------------

-- As discursivas de cada bateria e de cada simulado vivos do cargo em uso, na ordem, com o valor
-- (em pontos) e o estado da última resposta.
CREATE VIEW v_bateria_discursiva AS
SELECT bd.bateria, bd.ordem, bd.discursiva, d.tipo, d.titulo, bd.valor_centesimos / 100.0 AS valor,
       u.estado, u.veredito, u.nota, u.nota_max, f.feito_em
FROM bateria_discursiva AS bd
JOIN bateria AS b ON b.chave = bd.bateria AND b.excluido_em IS NULL
JOIN v_discursiva AS d ON d.chave = bd.discursiva
JOIN v_discursiva_feita AS f ON f.discursiva = bd.discursiva
LEFT JOIN v_discursiva_resposta AS u ON u.discursiva = bd.discursiva AND u.numero =
    (SELECT max(numero) FROM discursiva_resposta WHERE discursiva = bd.discursiva);

CREATE VIEW v_simulado_discursiva AS
SELECT sd.simulado, sd.ordem, sd.discursiva, d.tipo, d.titulo, sd.valor_centesimos / 100.0 AS valor
FROM simulado_discursiva AS sd
JOIN simulado AS s ON s.chave = sd.simulado AND s.excluido_em IS NULL
JOIN v_discursiva AS d ON d.chave = sd.discursiva;

PRAGMA user_version = 42;
