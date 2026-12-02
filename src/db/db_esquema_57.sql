-- Migração 57 — o pedido sob medida do objetivo do agente: um objetivo do cronograma pode pedir ao
-- agente qualquer coisa, genérica ou definida, e quem planeja decide como usar.
--
-- O objetivo que o agente conclui (`conclui = 'agente'`) ganha, opcionais, o `pedido` (até 2000: o
-- que o app manda ao agente quando o dono clica no botão do objetivo, escrito por quem planejou:
-- o que analisar, como conduzir, o que entregar; sem ele, o app manda o pedido genérico) e a
-- `acao` (até 32: o nome do botão, "Começar a revisão"; sem ela, "Pedir ao agente"). Os dois só
-- num objetivo do agente. Nenhuma linha muda: as que existem ficam sem os dois.

ALTER TABLE crono_tarefa_todos ADD COLUMN pedido TEXT
    CHECK (pedido IS NULL OR (length(pedido) BETWEEN 1 AND 2000 AND conclui = 'agente'));
ALTER TABLE crono_tarefa_todos ADD COLUMN acao TEXT
    CHECK (acao IS NULL OR (length(acao) BETWEEN 1 AND 32 AND conclui = 'agente'));

DROP VIEW crono_tarefa;

-- crono_tarefa: migração 18, 57
CREATE VIEW crono_tarefa AS
SELECT data, bloco, chave, ordem, texto, meta, unidade, item, descricao, icone, cor, conclui, cargo,
       pedido, acao
FROM crono_tarefa_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- O dia no formato do arquivo ganha os dois campos (mover, remover e antecipar um bloco
-- reimportam o dia por ele: sem eles, o pedido se perderia).
DROP VIEW v_crono_dia_json;

-- v_crono_dia_json: migração 2, 5, 7, 11, 15, 18, 38, 55, 57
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
                                                                            'agente', NULL),
                                                             'acao', acao, 'pedido', pedido))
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

PRAGMA user_version = 57;
