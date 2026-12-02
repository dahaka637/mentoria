-- db_esquema_31.sql — contas da Evolução e das revisões do Edital.
-- O plano e as revisões refazem só os dias ou itens afetados; as entregas somam por dia.
-- Medido no volume fogo: plano ~27 ms, baterias ~14 ms, revisões ~39 ms e contagem de notas
-- ~34 ms por leitura. As provas em tests/test_questoes.c comparam contas e visões com a v24.
-- Nenhuma tabela de origem muda. A virada do dia refaz também as contas das entregas.

CREATE TABLE resumo_plano_dia (
    cargo TEXT NOT NULL,
    dia TEXT NOT NULL,
    blocos INTEGER NOT NULL CHECK (blocos > 0),
    feitos INTEGER NOT NULL CHECK (feitos BETWEEN 0 AND blocos),
    minutos INTEGER NOT NULL CHECK (minutos >= 0),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

INSERT INTO resumo_plano_dia
SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
FROM crono_bloco_todos AS b
LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
WHERE NOT b.adicional
GROUP BY b.cargo, b.data;

CREATE TRIGGER resumo_plano_crono_bloco_todos_insert AFTER INSERT ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_crono_bloco_todos_delete AFTER DELETE ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_crono_bloco_todos_update AFTER UPDATE OF cargo, data, chave, minutos, adicional ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_crono_bloco_feito_todos_insert AFTER INSERT ON crono_bloco_feito_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_crono_bloco_feito_todos_delete AFTER DELETE ON crono_bloco_feito_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_crono_bloco_feito_todos_update AFTER UPDATE OF cargo, data, bloco ON crono_bloco_feito_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TABLE resumo_revisao_item (
    item TEXT PRIMARY KEY,
    notas INTEGER NOT NULL CHECK (notas >= 0),
    proprias INTEGER NOT NULL CHECK (proprias BETWEEN 0 AND notas),
    revisoes INTEGER NOT NULL CHECK (revisoes >= 0),
    notas_revisadas INTEGER NOT NULL CHECK (notas_revisadas >= 0),
    primeira_revisao TEXT,
    ultima_revisao TEXT
) STRICT, WITHOUT ROWID;

INSERT INTO resumo_revisao_item
SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
FROM nota_cobertura AS c
LEFT JOIN resumo_nota AS r ON r.nota = c.nota
GROUP BY c.item;

CREATE TRIGGER resumo_revisao_nota_cobertura_insert AFTER INSERT ON nota_cobertura
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (NEW.item);
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (NEW.item)
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_nota_cobertura_delete AFTER DELETE ON nota_cobertura
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (OLD.item);
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (OLD.item)
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_nota_cobertura_update AFTER UPDATE ON nota_cobertura
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (OLD.item, NEW.item);
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (OLD.item, NEW.item)
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_resumo_nota_insert AFTER INSERT ON resumo_nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.nota));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.nota))
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_resumo_nota_delete AFTER DELETE ON resumo_nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota))
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_resumo_nota_update AFTER UPDATE ON resumo_nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota, NEW.nota));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota, NEW.nota))
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_nota_insert AFTER INSERT ON nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.chave));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.chave))
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_nota_delete AFTER DELETE ON nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave))
    GROUP BY c.item;
END;

CREATE TRIGGER resumo_revisao_nota_update AFTER UPDATE ON nota
WHEN NEW.excluido_em IS NOT OLD.excluido_em OR NEW.chave IS NOT OLD.chave
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave, NEW.chave));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave, NEW.chave))
    GROUP BY c.item;
END;

DROP VIEW v_revisao_item;
CREATE VIEW v_revisao_item AS
SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.nivel, vi.materia, vi.materia_nome,
       vi.materia_pontos, vi.topico, vi.marcado_em,
       coalesce(p.notas, 0) AS notas, coalesce(p.proprias, 0) AS proprias,
       coalesce(p.revisoes, 0) AS revisoes, coalesce(p.notas_revisadas, 0) AS notas_revisadas,
       p.primeira_revisao, p.ultima_revisao
FROM v_item AS vi
LEFT JOIN resumo_revisao_item AS p ON p.item = vi.chave;

-- As baterias dos blocos não adicionais, com o andamento das primeiras tentativas.
CREATE TABLE resumo_plano_bateria_dia (
    cargo TEXT NOT NULL,
    dia TEXT NOT NULL,
    questoes INTEGER NOT NULL CHECK (questoes >= 0),
    feitas INTEGER NOT NULL CHECK (feitas BETWEEN 0 AND questoes),
    certas INTEGER NOT NULL CHECK (certas BETWEEN 0 AND feitas),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

INSERT INTO resumo_plano_bateria_dia
SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
FROM crono_bloco_todos AS b
JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
WHERE NOT b.adicional
GROUP BY b.cargo, b.data;

CREATE TRIGGER resumo_plano_bateria_crono_bloco_todos_insert AFTER INSERT ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_crono_bloco_todos_delete AFTER DELETE ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_crono_bloco_todos_update AFTER UPDATE OF cargo, data, chave, adicional ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_crono_bloco_bateria_todos_insert AFTER INSERT ON crono_bloco_bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_crono_bloco_bateria_todos_delete AFTER DELETE ON crono_bloco_bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_crono_bloco_bateria_todos_update AFTER UPDATE OF cargo, data, bloco, bateria ON crono_bloco_bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_bateria_todos_insert AFTER INSERT ON bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.chave));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.chave)))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_bateria_todos_delete AFTER DELETE ON bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave)))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_bateria_todos_update AFTER UPDATE OF chave, cargo, excluido_em ON bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave, NEW.chave));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave, NEW.chave)))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_resumo_bateria_insert AFTER INSERT ON resumo_bateria
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.bateria));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.bateria)))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_resumo_bateria_delete AFTER DELETE ON resumo_bateria
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria)))
    GROUP BY b.cargo, b.data;
END;

CREATE TRIGGER resumo_plano_bateria_resumo_bateria_update AFTER UPDATE OF bateria, questoes, feitas, certas ON resumo_bateria
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria, NEW.bateria));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria, NEW.bateria)))
    GROUP BY b.cargo, b.data;
END;

-- As entregas dos simulados por dia de estudo (a outra parcela do tempo diário).
CREATE TABLE resumo_simulado_dia (
    cargo TEXT NOT NULL,
    dia TEXT NOT NULL,
    sessoes INTEGER NOT NULL CHECK (sessoes >= 0),
    segundos INTEGER NOT NULL CHECK (segundos >= 0),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

INSERT INTO resumo_simulado_dia
SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
FROM simulado_sessao AS ss
JOIN simulado_todos AS s ON s.chave = ss.simulado
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
GROUP BY 1, 2;

CREATE TRIGGER resumo_simulado_dia_insert AFTER INSERT ON simulado_sessao
BEGIN
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(NEW.entregue_em, (SELECT desvio FROM v_virada)), 1, NEW.segundos
    FROM simulado_todos AS s
    WHERE s.chave = NEW.simulado AND NEW.entregue_em IS NOT NULL AND NEW.descartada_em IS NULL
    ON CONFLICT (cargo, dia) DO UPDATE
    SET sessoes = sessoes + 1, segundos = segundos + excluded.segundos;
END;

CREATE TRIGGER resumo_simulado_dia_delete AFTER DELETE ON simulado_sessao
BEGIN
    UPDATE resumo_simulado_dia SET sessoes = sessoes - 1, segundos = segundos - OLD.segundos
    WHERE cargo = (SELECT cargo FROM simulado_todos WHERE chave = OLD.simulado)
      AND dia = date(OLD.entregue_em, (SELECT desvio FROM v_virada))
      AND OLD.entregue_em IS NOT NULL AND OLD.descartada_em IS NULL;
    DELETE FROM resumo_simulado_dia WHERE sessoes = 0;
END;

CREATE TRIGGER resumo_simulado_dia_update AFTER UPDATE OF simulado, entregue_em, descartada_em, segundos ON simulado_sessao
BEGIN
    UPDATE resumo_simulado_dia SET sessoes = sessoes - 1, segundos = segundos - OLD.segundos
    WHERE cargo = (SELECT cargo FROM simulado_todos WHERE chave = OLD.simulado)
      AND dia = date(OLD.entregue_em, (SELECT desvio FROM v_virada))
      AND OLD.entregue_em IS NOT NULL AND OLD.descartada_em IS NULL;
    DELETE FROM resumo_simulado_dia WHERE sessoes = 0;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(NEW.entregue_em, (SELECT desvio FROM v_virada)), 1, NEW.segundos
    FROM simulado_todos AS s
    WHERE s.chave = NEW.simulado AND NEW.entregue_em IS NOT NULL AND NEW.descartada_em IS NULL
    ON CONFLICT (cargo, dia) DO UPDATE
    SET sessoes = sessoes + 1, segundos = segundos + excluded.segundos;
END;

CREATE TRIGGER resumo_simulado_dia_simulado_todos_insert AFTER INSERT ON simulado_todos
WHEN EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = NEW.chave)
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

CREATE TRIGGER resumo_simulado_dia_simulado_todos_delete AFTER DELETE ON simulado_todos
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

CREATE TRIGGER resumo_simulado_dia_simulado_todos_update AFTER UPDATE OF cargo, chave ON simulado_todos
WHEN NEW.cargo IS NOT OLD.cargo OR NEW.chave IS NOT OLD.chave
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

CREATE TRIGGER resumo_simulado_dia_resumo_virada_update AFTER UPDATE OF vira_as ON resumo_virada
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

DROP VIEW v_tempo_estudo_dia;
CREATE VIEW v_tempo_estudo_dia AS
SELECT dia, sum(segundos) AS segundos
FROM (SELECT dia, segundos FROM resumo_simulado_dia
      WHERE cargo = (SELECT cargo FROM v_escopo)
      UNION ALL
      SELECT dia, segundos_treino FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND treinos > 0
      UNION ALL
      SELECT dia, segundos_material FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0)
GROUP BY dia;

DROP VIEW v_preparacao;
CREATE VIEW v_preparacao AS
SELECT min(x) AS primeiro_dia
FROM (
    SELECT min(data) AS x FROM crono_dia
    UNION ALL
    SELECT min(marcado_em) FROM v_item WHERE topico
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0
    UNION ALL
    SELECT min(dia) FROM resumo_simulado_dia WHERE cargo = (SELECT cargo FROM v_escopo)
);

DROP VIEW v_consistencia;
CREATE VIEW v_consistencia AS
WITH RECURSIVE
    estudo AS MATERIALIZED (SELECT dia, segundos FROM v_tempo_estudo_dia),
    resposta AS (SELECT dia, respostas AS n FROM resumo_dia
                 WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0),
    marca AS (
        SELECT marcado_em AS dia, count(*) AS n
        FROM v_item
        WHERE topico AND marcado_em IS NOT NULL
        GROUP BY marcado_em
    ),
    plano AS (
        SELECT dia, blocos, feitos, minutos FROM resumo_plano_dia
        WHERE cargo = (SELECT cargo FROM v_escopo)
    ),
    bat AS (
        SELECT dia, questoes, feitas, certas FROM resumo_plano_bateria_dia
        WHERE cargo = (SELECT cargo FROM v_escopo)
    ),
    lim (a, z, fim) AS MATERIALIZED (
        SELECT p.primeiro_dia,
               max(coalesce((SELECT max(data) FROM crono_dia), ''),
                   coalesce((SELECT e.prova_em FROM cargo AS c JOIN edital AS e ON e.chave = c.edital
                             WHERE c.chave = (SELECT cargo FROM v_escopo)), ''),
                   (SELECT hoje FROM v_virada), coalesce((SELECT max(dia) FROM estudo), ''),
                   coalesce((SELECT max(dia) FROM resposta), '')),
               date(p.primeiro_dia, '+3660 days')
        FROM v_preparacao AS p
    ),
    dias (d) AS (
        SELECT a FROM lim WHERE a IS NOT NULL
        UNION ALL
        SELECT date(d, '+1 day') FROM dias, lim WHERE d < lim.z AND d < lim.fim
    ),
    base AS (
        SELECT dias.d AS data, coalesce(p.blocos, 0) AS blocos, coalesce(p.feitos, 0) AS blocos_feitos,
               coalesce(p.minutos, 0) AS minutos_previstos, coalesce(e.segundos, 0) AS segundos_estudo,
               coalesce(r.n, 0) AS respostas, coalesce(mk.n, 0) AS topicos_marcados,
               coalesce(bt.questoes, 0) AS questoes_bateria,
               coalesce(bt.feitas, 0) AS questoes_bateria_feitas,
               coalesce(bt.certas, 0) AS questoes_bateria_certas
        FROM dias
        LEFT JOIN plano AS p ON p.dia = dias.d
        LEFT JOIN estudo AS e ON e.dia = dias.d
        LEFT JOIN resposta AS r ON r.dia = dias.d
        LEFT JOIN marca AS mk ON mk.dia = dias.d
        LEFT JOIN bat AS bt ON bt.dia = dias.d
    ),
    nivel AS MATERIALIZED (
        SELECT *,
               CASE WHEN blocos_feitos = 0 AND segundos_estudo = 0 AND questoes_bateria_feitas = 0
                         AND respostas = 0 THEN 0
                    WHEN blocos > 0 AND blocos_feitos >= blocos THEN iif(segundos_estudo >= 10800, 4, 3)
                    WHEN (blocos > 0 AND 2 * blocos_feitos >= blocos) OR segundos_estudo >= 5400 THEN 2
                    ELSE 1
               END AS nivel,
               blocos > 0 AND blocos_feitos >= blocos AS cumprido
        FROM base
    ),
    -- Os dias são contíguos: cada passo carrega as sequências e os totais do anterior.
    seq AS (
        SELECT n.*, n.nivel > 0 AS sequencia, n.nivel > 0 AS sequencia_atual,
               n.nivel > 0 AS melhor_sequencia, n.cumprido AS dias_cumpridos,
               n.blocos > 0 AS dias_planejados
        FROM nivel AS n WHERE n.data = (SELECT a FROM lim)
        UNION ALL
        SELECT n.*, iif(n.nivel > 0, s.sequencia + 1, 0),
               iif(n.nivel > 0, s.sequencia + 1, s.sequencia),
               max(s.melhor_sequencia, iif(n.nivel > 0, s.sequencia + 1, 0)),
               s.dias_cumpridos + n.cumprido, s.dias_planejados + (n.blocos > 0)
        FROM seq AS s JOIN nivel AS n ON n.data = date(s.data, '+1 day')
    )
SELECT * FROM seq;

-- A contagem das notas revisadas lê só a ligação principal e resumo_nota, sem compor v_nota.
CREATE INDEX nota_item_principal_cargo ON nota_item (item, nota, principal) WHERE principal;

-- O índice ordena as entregas vivas; começar pela sessão permite parar nas últimas 1/64.
CREATE INDEX simulado_sessao_entrega ON simulado_sessao (entregue_em DESC, id DESC, simulado)
WHERE entregue_em IS NOT NULL AND descartada_em IS NULL;

DROP VIEW v_simulado_sessao;
CREATE VIEW v_simulado_sessao AS
SELECT ss.id AS sessao, ss.simulado, s.titulo, ss.iniciada_em, ss.entregue_em, ss.entregue_por,
       date(ss.entregue_em, (SELECT desvio FROM v_virada)) AS dia, ss.acertos, ss.erros, ss.brancas,
       ss.acertos + ss.erros + ss.brancas AS questoes, ss.nota_centesimos, ss.maximo_centesimos,
       ss.minimo_centesimos,
       round(100.0 * ss.nota_centesimos / nullif(ss.maximo_centesimos, 0), 1) AS pct_nota,
       ss.nota_centesimos >= ss.minimo_centesimos AS passou_minimo, ss.versao_calculo, ss.segundos
FROM simulado_sessao AS ss
CROSS JOIN simulado AS s ON s.chave = ss.simulado
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL;

PRAGMA user_version = 31;
