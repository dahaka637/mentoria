-- db_esquema_11.sql — migração 11: um bloco do cronograma cita várias baterias (quando o bloco
-- junta vários tópicos, uma bateria para cada grupo). crono_bloco.bateria (uma chave) vira a lista
-- crono_bloco_bateria, no padrão de crono_bloco_material: a ordem é a do arquivo ("baterias":
-- [...]; "bateria": "..." continua valendo como a lista de uma).
--
-- Definição × progresso: crono_bloco_bateria é DEFINIÇÃO (só a importação escreve), sem chave
-- estrangeira para a bateria, como antes: o plano vale mesmo que a bateria saia depois. O progresso
-- (as tentativas) não muda: é preso às chaves das questões e da bateria.
--
-- A coluna sai com ALTER TABLE ... DROP COLUMN, no fim, que só anda sem nada que a cite: o índice
-- dela (o nome crono_bloco_bateria passa para a tabela nova) e as duas visões que a leem
-- (v_bateria, o bloco que cita a bateria, e v_crono_dia_json, o dia no formato do arquivo, agora
-- com "baterias"), recriadas antes iguais às de antes, só lendo a lista.
--
-- Roda como as anteriores: numa transação, sobre a versão 10, e termina gravando
-- PRAGMA user_version = 11.

DROP INDEX crono_bloco_bateria;

CREATE TABLE crono_bloco_bateria (
    data    TEXT NOT NULL,
    bloco   TEXT NOT NULL,
    bateria TEXT NOT NULL CHECK (length(bateria) BETWEEN 1 AND 64
                                 AND bateria NOT GLOB '*[^a-z0-9-]*'),
    ordem   INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 5),
    PRIMARY KEY (data, bloco, bateria),
    FOREIGN KEY (data, bloco) REFERENCES crono_bloco (data, chave) ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

-- "Em que blocos esta bateria entra?"
CREATE INDEX crono_bloco_bateria_bateria ON crono_bloco_bateria (bateria);

INSERT INTO crono_bloco_bateria (data, bloco, bateria, ordem)
SELECT data, chave, bateria, 0 FROM crono_bloco WHERE bateria IS NOT NULL;

-- As visões voltam lendo a lista antes de a coluna sair: o DROP COLUMN relê o esquema inteiro, e
-- v_dia (migração 2) lê v_crono_dia_json.
DROP VIEW v_bateria;
DROP VIEW v_crono_dia_json;

-- Cada bateria viva com o andamento. feitas: questões com tentativa nela; certas: a primeira
-- tentativa de cada uma foi certa; terminada_em: quando a última questão foi respondida (NULL =
-- falta alguma). bloco_data e bloco: o primeiro bloco do cronograma que a cita.
CREATE VIEW v_bateria AS
WITH
    primeira AS (
        SELECT t.bateria, t.questao, t.certa, t.segundos, t.respondida_em,
               row_number() OVER (PARTITION BY t.bateria, t.questao ORDER BY t.id) AS n
        FROM tentativa AS t
        JOIN bateria_questao AS bq ON bq.bateria = t.bateria AND bq.questao = t.questao
        WHERE t.bateria IS NOT NULL
    ),
    agg AS (
        SELECT bateria, count(*) AS feitas, sum(certa) AS certas, sum(segundos) AS segundos,
               min(respondida_em) AS primeira_em, max(respondida_em) AS ultima_em
        FROM primeira
        WHERE n = 1
        GROUP BY bateria
    ),
    tot AS (
        SELECT bateria, count(*) AS questoes FROM bateria_questao GROUP BY bateria
    )
SELECT b.chave, b.titulo, b.objetivo, coalesce(tot.questoes, 0) AS questoes,
       coalesce(agg.feitas, 0) AS feitas, coalesce(agg.certas, 0) AS certas,
       coalesce(agg.segundos, 0) AS segundos, agg.primeira_em, agg.ultima_em,
       iif(agg.feitas = tot.questoes, agg.ultima_em, NULL) AS terminada_em,
       (SELECT cb.data FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco_data,
       (SELECT cb.bloco FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco,
       b.autor, l.chave AS lote, b.criado_em, b.alterado_em
FROM bateria AS b
LEFT JOIN tot ON tot.bateria = b.chave
LEFT JOIN agg ON agg.bateria = b.chave
LEFT JOIN ia_lote AS l ON l.id = b.lote
WHERE b.excluido_em IS NULL;

-- O dia no formato do arquivo, com "baterias" (a lista) no lugar de "bateria" (a definição da
-- migração 7, mais essa troca).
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

ALTER TABLE crono_bloco DROP COLUMN bateria;

PRAGMA user_version = 11;
