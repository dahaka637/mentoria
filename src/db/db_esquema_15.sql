-- db_esquema_15.sql — migração 15: os objetivos do bloco. As tarefas do cronograma voltam à tela
-- como os objetivos do bloco, que o agente desenha: uma descrição, um ícone e uma cor, e quem
-- conclui. Um objetivo do dono é a caixa de marcar (ou a meta) de sempre; um objetivo do agente só
-- ele conclui, com um arquivo "concurseiro-conclusoes" (uma conversa sobre a evolução, uma análise
-- que ele deve fazer), e a conclusão leva a nota dele.
--
-- crono_tarefa ganha:
--   descricao: o detalhe do objetivo, até 300 caracteres (texto corrido); NULL = nenhum;
--   icone:     o nome de um ícone do índice (brain/API/icones.txt); NULL = nenhum;
--   cor:       verde, azul, violeta, ambar, laranja, ciano, vermelho ou neutro; NULL = a do tipo
--              do bloco;
--   conclui:   'dono' (o padrão) ou 'agente'; o do agente não tem meta.
-- crono_tarefa_feito ganha:
--   por:  quem concluiu, 'dono' (o padrão: o app) ou 'agente' (a importação de conclusões);
--   nota: o que o agente disse ao concluir, até 300 caracteres; NULL = nada.
-- v_crono_dia_json volta com os campos novos das tarefas (o histórico do dia guarda o objetivo
-- inteiro).
--
-- Roda como as anteriores: numa transação, sobre a versão 14, e termina gravando
-- PRAGMA user_version = 15.

ALTER TABLE crono_tarefa ADD COLUMN descricao TEXT CHECK (length(descricao) BETWEEN 1 AND 300);
ALTER TABLE crono_tarefa ADD COLUMN icone TEXT
    CHECK (length(icone) BETWEEN 1 AND 64 AND icone NOT GLOB '*[^a-z0-9-]*');
ALTER TABLE crono_tarefa ADD COLUMN cor TEXT
    CHECK (cor IN ('verde', 'azul', 'violeta', 'ambar', 'laranja', 'ciano', 'vermelho', 'neutro'));
ALTER TABLE crono_tarefa ADD COLUMN conclui TEXT NOT NULL DEFAULT 'dono'
    CHECK (conclui IN ('dono', 'agente'));

ALTER TABLE crono_tarefa_feito ADD COLUMN por TEXT NOT NULL DEFAULT 'dono'
    CHECK (por IN ('dono', 'agente'));
ALTER TABLE crono_tarefa_feito ADD COLUMN nota TEXT CHECK (length(nota) BETWEEN 1 AND 300);

DROP VIEW v_crono_dia_json;

CREATE VIEW v_crono_dia_json AS
WITH
    item AS (
        SELECT data, bloco, json_group_array(item ORDER BY ordem) AS j
        FROM crono_bloco_item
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
    -- objetivo: as linhas viram lista trocando o "\n" escapado por '","' (as linhas não têm
    -- caractere de controle; a barra invertida escapada é protegida antes).
    bloco AS (
        SELECT b.data,
               json_group_array(json_patch('{}', json_object(
                   'chave', b.chave, 'tipo', b.tipo, 'titulo', b.titulo, 'inicio', b.inicio,
                   'minutos', b.minutos,
                   'principal', iif(b.principal, json('true'), NULL),
                   'adicional', iif(b.adicional, json('true'), NULL),
                   'nota', b.nota, 'edital', json(i.j), 'materiais', json(m.j),
                   'baterias', json(ba.j), 'simulado', b.simulado, 'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
        LEFT JOIN material AS m ON m.data = b.data AND m.bloco = b.chave
        LEFT JOIN bateria AS ba ON ba.data = b.data AND ba.bloco = b.chave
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

PRAGMA user_version = 15;
