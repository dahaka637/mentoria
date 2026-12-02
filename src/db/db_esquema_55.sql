-- Migração 55 — o tópico estudado em partes (um tópico profundo demais para uma sessão só; quantas
-- partes, o agente define), e o estudado que o agente marca.
--
-- Um bloco do plano pode estudar uma parte de um tópico ("parte 2 de 5"): a ligação bloco–tópico
-- ganha `parte` e `partes` (nulas = o tópico inteiro, como sempre foi). As partes que o agente dá
-- como estudadas ficam em `estudo_parte`, uma linha por parte; com todas, o tópico fica marcado
-- (`marcacao`, a mesma de sempre). O diário conta as duas ("marcou_parte", "desmarcou_parte").

ALTER TABLE crono_bloco_item_todos ADD COLUMN parte INTEGER
    CHECK (parte IS NULL OR parte BETWEEN 1 AND 20);
ALTER TABLE crono_bloco_item_todos ADD COLUMN partes INTEGER
    CHECK ((partes IS NULL) = (parte IS NULL)
           AND (partes IS NULL OR (partes BETWEEN 2 AND 20 AND parte <= partes)));

DROP VIEW crono_bloco_item;

-- crono_bloco_item: migração 18, 55
CREATE VIEW crono_bloco_item AS
SELECT data, bloco, item, ordem, cargo, parte, partes
FROM crono_bloco_item_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- estudo_parte: migração 55
CREATE TABLE estudo_parte (
    item         TEXT NOT NULL,
    parte        INTEGER NOT NULL CHECK (parte BETWEEN 1 AND 20),
    partes       INTEGER NOT NULL CHECK (partes BETWEEN 2 AND 20 AND parte <= partes),
    concluido_em TEXT NOT NULL CHECK (date(concluido_em) IS concluido_em),
    PRIMARY KEY (item, parte)
) STRICT, WITHOUT ROWID;

-- diario_estudo_parte_inclui: migração 55
CREATE TRIGGER diario_estudo_parte_inclui AFTER INSERT ON estudo_parte WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, 'marcou_parte',
            json_object('parte', NEW.parte, 'partes', NEW.partes, 'em', NEW.concluido_em));
END;

-- diario_estudo_parte_altera: migração 55. A parte marcada de novo (outra data) ou levada a outro
-- total (o plano refeito em outro número de partes).
CREATE TRIGGER diario_estudo_parte_altera AFTER UPDATE ON estudo_parte
WHEN NOT diario_quieto()
     AND (NEW.concluido_em IS NOT OLD.concluido_em OR NEW.partes IS NOT OLD.partes)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, 'marcou_parte',
            json_object('parte', NEW.parte, 'partes', NEW.partes, 'em', NEW.concluido_em));
END;

-- diario_estudo_parte_apaga: migração 55
CREATE TRIGGER diario_estudo_parte_apaga AFTER DELETE ON estudo_parte WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE OLD.item > c.chave || '/' AND OLD.item < c.chave || '0'),
            'edital', OLD.item, 'desmarcou_parte', json_object('parte', OLD.parte));
END;

-- estudo_parte_mesmo_total: migração 55. As partes de um tópico são de uma divisão só: um plano
-- refeito em outro número de partes muda o total das que já estão marcadas antes de marcar a nova
-- (db_set_topic_part).
CREATE TRIGGER estudo_parte_mesmo_total BEFORE INSERT ON estudo_parte
WHEN EXISTS (SELECT 1 FROM estudo_parte WHERE item = NEW.item AND partes <> NEW.partes)
BEGIN
    SELECT RAISE(ABORT, 'as partes de um tópico têm o mesmo total');
END;

-- v_topico_partes: migração 55. O andamento em partes de cada tópico do cargo em uso que tem
-- alguma parte estudada.
CREATE VIEW v_topico_partes AS
SELECT p.item AS chave, count(*) AS feitas, max(p.partes) AS partes,
       max(p.concluido_em) AS ultima
FROM estudo_parte AS p
WHERE p.item > (SELECT cargo FROM v_escopo) || '/' AND p.item < (SELECT cargo FROM v_escopo) || '0'
GROUP BY p.item;

-- O dia no formato do arquivo ganha as partes ("partes": [{"item", "parte", "de"}], na ordem dos
-- itens do bloco).
DROP VIEW v_crono_dia_json;

-- v_crono_dia_json: migração 2, 5, 7, 11, 15, 18, 38, 55
CREATE VIEW v_crono_dia_json AS
WITH
    item AS (
        SELECT data, bloco, json_group_array(item ORDER BY ordem) AS j
        FROM crono_bloco_item
        GROUP BY data, bloco
    ),
    parte AS (
        SELECT data, bloco,
               json_group_array(json_object('item', item, 'parte', parte, 'de', partes)
                                ORDER BY ordem) AS j
        FROM crono_bloco_item
        WHERE parte IS NOT NULL
        GROUP BY data, bloco
    ),
    material AS (
        SELECT data, bloco, json_group_array(material ORDER BY ordem) AS j
        FROM crono_bloco_material
        GROUP BY data, bloco
    ),
    bateria AS (
        SELECT data, bloco, json_group_array(bateria ORDER BY ordem) AS j
        FROM crono_bloco_bateria
        GROUP BY data, bloco
    ),
    discursiva AS (
        SELECT data, bloco, json_group_array(discursiva ORDER BY ordem) AS j
        FROM crono_bloco_discursiva
        GROUP BY data, bloco
    ),
    origem AS (
        SELECT data, bloco, json_group_array(origem_data || '/' || origem_bloco ORDER BY ordem) AS j
        FROM crono_bloco_origem
        GROUP BY data, bloco
    ),
    tarefa AS (
        SELECT data, bloco,
               json_group_array(json_patch('{}', json_object('chave', chave, 'texto', texto,
                                                             'meta', meta, 'unidade', unidade,
                                                             'item', item, 'descricao', descricao,
                                                             'icone', icone, 'cor', cor,
                                                             'conclui', iif(conclui = 'agente',
                                                                            'agente', NULL)))
                                ORDER BY ordem) AS j
        FROM crono_tarefa
        GROUP BY data, bloco
    ),
    bloco AS (
        SELECT b.data,
               json_group_array(json_patch('{}', json_object(
                   'chave', b.chave, 'tipo', b.tipo, 'titulo', b.titulo, 'inicio', b.inicio,
                   'minutos', b.minutos,
                   'principal', iif(b.principal, json('true'), NULL),
                   'adicional', iif(b.adicional, json('true'), NULL),
                   'nota', b.nota, 'edital', json(i.j), 'partes', json(pa.j),
                   'materiais', json(m.j),
                   'baterias', json(ba.j), 'discursivas', json(di.j), 'simulado', b.simulado,
                   'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
        LEFT JOIN parte AS pa ON pa.data = b.data AND pa.bloco = b.chave
        LEFT JOIN material AS m ON m.data = b.data AND m.bloco = b.chave
        LEFT JOIN bateria AS ba ON ba.data = b.data AND ba.bloco = b.chave
        LEFT JOIN discursiva AS di ON di.data = b.data AND di.bloco = b.chave
        LEFT JOIN origem AS o ON o.data = b.data AND o.bloco = b.chave
        LEFT JOIN tarefa AS t ON t.data = b.data AND t.bloco = b.chave
        GROUP BY b.data
    )
SELECT d.data, p.chave AS plano, p.autor, p.importado_em,
       json_patch('{}', json_object('data', d.data, 'titulo', d.titulo, 'nota', d.nota,
                                    'blocos', json(coalesce(bl.j, '[]')))) AS json
FROM crono_dia AS d
JOIN crono_plano AS p ON p.id = d.plano
LEFT JOIN bloco AS bl ON bl.data = d.data;

PRAGMA user_version = 55;
