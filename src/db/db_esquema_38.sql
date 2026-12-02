-- db_esquema_38.sql — as discursivas no Cronograma e a formatação da resposta: o bloco cita
-- discursivas (a lista "discursivas" do formato do cronograma, como as baterias), um tipo de bloco
-- para a escrita ("discursiva") e a formatação do texto que o dono escreve (negrito, itálico,
-- sublinhado; o alinhamento e o recuo de cada parágrafo).

-- ---- A formatação da resposta -----------------------------------------------------------------

-- O estilo da resposta, em JSON (db.h, "Questões discursivas"): as marcas por trecho (bytes do
-- texto) e o estilo de cada parágrafo que não é o simples. NULL: o texto simples.
ALTER TABLE discursiva_resposta ADD COLUMN formatacao TEXT
    CHECK (formatacao IS NULL OR (json_valid(formatacao) AND length(formatacao) <= 400000));

-- ---- O tipo de bloco da escrita ---------------------------------------------------------------

-- Antes de "outro", que fica por último (a ordem é única: "outro" anda primeiro).
UPDATE crono_tipo SET ordem = 8 WHERE chave = 'outro';
INSERT INTO crono_tipo (chave, ordem, nome, icone, descricao) VALUES
    ('discursiva', 7, 'Discursiva', 'pen-nib',
     'Escrita: respostas discursivas, redação ou peça, que o agente corrige depois.');

-- ---- As discursivas do bloco -----------------------------------------------------------------

-- Definição, como crono_bloco_bateria_todos: só a importação do cronograma escreve; o bloco cita
-- as discursivas na ordem do arquivo (até 6).
CREATE TABLE crono_bloco_discursiva_todos (
    cargo      TEXT NOT NULL,
    data       TEXT NOT NULL,
    bloco      TEXT NOT NULL,
    discursiva TEXT NOT NULL CHECK (length(discursiva) BETWEEN 1 AND 64
                                    AND discursiva NOT GLOB '*[^a-z0-9-]*'),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 5),
    PRIMARY KEY (cargo, data, bloco, discursiva),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

CREATE INDEX crono_bloco_discursiva_discursiva ON crono_bloco_discursiva_todos (discursiva);

CREATE VIEW crono_bloco_discursiva AS
SELECT data, bloco, discursiva, ordem, cargo
FROM crono_bloco_discursiva_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- O dia no formato do arquivo, agora com as discursivas do bloco: o agente lê, muda e importa de
-- volta (a mesma de db_esquema_18.sql com "discursivas").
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
                   'nota', b.nota, 'edital', json(i.j), 'materiais', json(m.j),
                   'baterias', json(ba.j), 'discursivas', json(di.j), 'simulado', b.simulado,
                   'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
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

PRAGMA user_version = 38;
