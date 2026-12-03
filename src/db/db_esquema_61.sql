-- db_esquema_61.sql — as listas de um bloco sem o limite de 6: materiais, baterias e discursivas
-- passam a aceitar a posição de 0 a 99, como os tópicos, os objetivos e as origens. O limite de cada
-- lista do arquivo é o teto técnico do importador (100), não uma regra de planejamento: quantos
-- materiais, baterias e discursivas um bloco tem é decisão do agente com o dono.
-- O SQLite não muda um CHECK no lugar: cada tabela é copiada, recriada com o mesmo nome (as visões e
-- os gatilhos de outras tabelas que a citam continuam valendo) e recebe de volta o índice e os
-- gatilhos dela, que caem com ela.

CREATE TEMP TABLE migracao_copia AS SELECT * FROM crono_bloco_material_todos;
DROP TABLE crono_bloco_material_todos;
CREATE TABLE crono_bloco_material_todos (
    cargo    TEXT NOT NULL,
    data     TEXT NOT NULL,
    bloco    TEXT NOT NULL,
    material TEXT NOT NULL CHECK (length(material) BETWEEN 1 AND 64
                                  AND material NOT GLOB '*[^a-z0-9-]*'),
    ordem    INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    PRIMARY KEY (cargo, data, bloco, material),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;
INSERT INTO crono_bloco_material_todos SELECT * FROM migracao_copia;
DROP TABLE migracao_copia;
CREATE TRIGGER crono_sujo_material_liga AFTER INSERT ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;
CREATE TRIGGER crono_sujo_material_desliga AFTER DELETE ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;
CREATE TRIGGER crono_sujo_material_religa AFTER UPDATE ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;
CREATE INDEX crono_bloco_material_material ON crono_bloco_material_todos (material);

CREATE TEMP TABLE migracao_copia AS SELECT * FROM crono_bloco_bateria_todos;
DROP TABLE crono_bloco_bateria_todos;
CREATE TABLE crono_bloco_bateria_todos (
    cargo   TEXT NOT NULL,
    data    TEXT NOT NULL,
    bloco   TEXT NOT NULL,
    bateria TEXT NOT NULL CHECK (length(bateria) BETWEEN 1 AND 64
                                 AND bateria NOT GLOB '*[^a-z0-9-]*'),
    ordem   INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    PRIMARY KEY (cargo, data, bloco, bateria),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;
INSERT INTO crono_bloco_bateria_todos SELECT * FROM migracao_copia;
DROP TABLE migracao_copia;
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
CREATE TRIGGER crono_sujo_bateria_liga AFTER INSERT ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;
CREATE TRIGGER crono_sujo_bateria_desliga AFTER DELETE ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;
CREATE TRIGGER crono_sujo_bateria_religa AFTER UPDATE ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;
CREATE INDEX crono_bloco_bateria_bateria ON crono_bloco_bateria_todos (bateria);

CREATE TEMP TABLE migracao_copia AS SELECT * FROM crono_bloco_discursiva_todos;
DROP TABLE crono_bloco_discursiva_todos;
CREATE TABLE crono_bloco_discursiva_todos (
    cargo      TEXT NOT NULL,
    data       TEXT NOT NULL,
    bloco      TEXT NOT NULL,
    discursiva TEXT NOT NULL CHECK (length(discursiva) BETWEEN 1 AND 64
                                    AND discursiva NOT GLOB '*[^a-z0-9-]*'),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    PRIMARY KEY (cargo, data, bloco, discursiva),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;
INSERT INTO crono_bloco_discursiva_todos SELECT * FROM migracao_copia;
DROP TABLE migracao_copia;
CREATE TRIGGER crono_sujo_discursiva_liga AFTER INSERT ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;
CREATE TRIGGER crono_sujo_discursiva_desliga AFTER DELETE ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;
CREATE TRIGGER crono_sujo_discursiva_religa AFTER UPDATE ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;
CREATE INDEX crono_bloco_discursiva_discursiva ON crono_bloco_discursiva_todos (discursiva);

PRAGMA user_version = 61;
