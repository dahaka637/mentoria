-- db_esquema_7.sql — migração 7: um bloco do cronograma cita um simulado (campo "simulado" do bloco,
-- como "bateria") e o dono marca, num bloco de revisão, os tópicos que já revisou.
--
-- Roda como as anteriores: numa transação, instrução por instrução, sobre a versão 6, e termina
-- gravando PRAGMA user_version = 7. Depois de publicada, não muda mais.
--
-- Definição × progresso. crono_bloco.simulado é DEFINIÇÃO (só a importação escreve), sem chave
-- estrangeira, como a bateria: o plano vale mesmo que o simulado saia depois.
-- crono_bloco_item_feito é PROGRESSO (só o app escreve), preso às chaves (data, bloco, item), no
-- padrão de crono_bloco_feito: sobrevive à reimportação do dia.

-- Antes de recriar v_crono_dia_json (um ALTER TABLE relê todas as visões; ver a migração 5).
ALTER TABLE crono_bloco ADD COLUMN simulado TEXT
    CHECK (simulado IS NULL OR (length(simulado) BETWEEN 1 AND 64
                                AND simulado NOT GLOB '*[^a-z0-9-]*'));

CREATE INDEX crono_bloco_simulado ON crono_bloco (simulado) WHERE simulado IS NOT NULL;

-- Existe = o tópico do bloco de revisão foi marcado como revisado naquele bloco.
CREATE TABLE crono_bloco_item_feito (
    data    TEXT NOT NULL,
    bloco   TEXT NOT NULL,
    item    TEXT NOT NULL,
    feito_em TEXT NOT NULL CHECK (datetime(feito_em) IS feito_em),
    PRIMARY KEY (data, bloco, item)
) STRICT, WITHOUT ROWID;

-- Os tópicos de cada bloco com o instante em que o dono os marcou como revisados (NULL = não).
CREATE VIEW v_bloco_revisao AS
SELECT bi.data, bi.bloco, bi.item, bi.ordem, f.feito_em AS revisado_em
FROM crono_bloco_item AS bi
LEFT JOIN crono_bloco_item_feito AS f
       ON f.data = bi.data AND f.bloco = bi.bloco AND f.item = bi.item;

-- O dia no formato do arquivo, agora com "simulado" (a definição da migração 5, mais esse campo).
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
    origem AS (
        SELECT data, bloco, json_group_array(origem_data || '/' || origem_bloco ORDER BY ordem) AS j
        FROM crono_bloco_origem
        GROUP BY data, bloco
    ),
    tarefa AS (
        SELECT data, bloco,
               json_group_array(json_patch('{}', json_object('chave', chave, 'texto', texto,
                                                             'meta', meta, 'unidade', unidade,
                                                             'item', item))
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
                   'bateria', b.bateria, 'simulado', b.simulado, 'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
        LEFT JOIN material AS m ON m.data = b.data AND m.bloco = b.chave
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

PRAGMA user_version = 7;
