-- db_esquema_64.sql — o estudo em voltas, e o estudado que o plano dá.
--
-- Cada vez que um tópico é estudado por inteiro é uma volta (zerar o edital duas vezes é cada
-- tópico ter duas voltas); uma volta pode ir em partes ("parte 2 de 3"). Estudar de novo não é
-- revisão: a revisão tem a conta dela (as notas revisadas, os blocos de revisão), e a volta é
-- estudo de teoria ou de leitura.
--
-- - O estudo fica em `estudo`: uma linha por tópico, volta e parte (o tópico inteiro é a parte 1 de
--   1). As marcações de antes (`marcacao` e `estudo_parte`, migração 55) viram a 1ª volta.
-- - `marcacao` vira visão: os tópicos com alguma volta completa, a data da primeira e quantas.
--   Quem a lê continua lendo; quem escrevia nela (um banco montado à mão, os geradores de teste)
--   escreve a 1ª volta inteira, pelos gatilhos INSTEAD OF.
-- - O bloco do plano diz a volta do tópico (`volta` na ligação bloco–tópico; nula = a 1ª), ao lado
--   da parte da migração 55.
-- - O plano dá o estudado: um bloco de estudo (`teoria` ou `leitura`) concluído marca a parte da
--   volta que ele cita de cada tópico (`plano` = 1). Um assunto citado cobre os tópicos dele,
--   inteiros. A marca do plano acompanha o bloco: sai quando nenhum bloco concluído a sustenta mais
--   (o dono desmarcou o "Estudado" de um material); a do agente (`topico marcar`, `plano` = 0)
--   nunca sai sozinha. A desmarcação do agente fica em `estudo_desmarcado`: as conclusões até ela
--   não contam.
-- - A conta é mantida por gatilho, no padrão da fila dos blocos (migração 39): os gatilhos da
--   conclusão, dos tópicos do bloco e do tipo dele põem os tópicos afetados em `estudo_sujo`, e um
--   gatilho só refaz cada um pela visão `v_estudo_plano_todos`.
-- - O passado entra no fim: os tópicos dos blocos de estudo já concluídos ficam marcados (antes,
--   só o agente marcava, e muitos tópicos estudados ficavam como não estudados).

-- ---- A volta no plano ---------------------------------------------------------------------------

ALTER TABLE crono_bloco_item_todos ADD COLUMN volta INTEGER
    CHECK (volta IS NULL OR volta BETWEEN 2 AND 20);

DROP VIEW crono_bloco_item;

-- crono_bloco_item: migração 18, 55, 64
CREATE VIEW crono_bloco_item AS
SELECT data, bloco, item, ordem, cargo, parte, partes, volta
FROM crono_bloco_item_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- ---- O estudo ------------------------------------------------------------------------------------

-- estudo: migração 64. Uma linha por parte estudada de uma volta de um tópico (o tópico inteiro: a
-- parte 1 de 1), presa à chave como a marcação de sempre (sem chave estrangeira: sobrevive à
-- reimportação do edital). plano: 1 = veio de um bloco de estudo concluído; 0 = do agente.
CREATE TABLE estudo (
    item         TEXT NOT NULL,
    volta        INTEGER NOT NULL CHECK (volta BETWEEN 1 AND 20),
    parte        INTEGER NOT NULL CHECK (parte BETWEEN 1 AND 20),
    partes       INTEGER NOT NULL CHECK (partes BETWEEN 1 AND 20 AND parte <= partes),
    concluido_em TEXT NOT NULL CHECK (date(concluido_em) IS concluido_em),
    plano        INTEGER NOT NULL DEFAULT 0 CHECK (plano IN (0, 1)),
    PRIMARY KEY (item, volta, parte)
) STRICT, WITHOUT ROWID;

-- As marcações de antes viram a 1ª volta: as partes como estavam; o tópico marcado sem partes, a
-- volta inteira; o marcado com partes faltando (marcado inteiro pelo agente), as que faltavam, com
-- a data da marcação.
INSERT INTO estudo (item, volta, parte, partes, concluido_em)
SELECT item, 1, parte, partes, concluido_em FROM estudo_parte;

INSERT INTO estudo (item, volta, parte, partes, concluido_em)
SELECT m.item, 1, 1, 1, m.concluido_em
FROM marcacao AS m
WHERE NOT EXISTS (SELECT 1 FROM estudo_parte AS p WHERE p.item = m.item);

WITH RECURSIVE n (k) AS (SELECT 1 UNION ALL SELECT k + 1 FROM n WHERE k < 20)
INSERT INTO estudo (item, volta, parte, partes, concluido_em)
SELECT m.item, 1, n.k, t.partes, m.concluido_em
FROM marcacao AS m
JOIN (SELECT item, max(partes) AS partes FROM estudo_parte GROUP BY item) AS t ON t.item = m.item
JOIN n ON n.k <= t.partes
WHERE NOT EXISTS (SELECT 1 FROM estudo_parte AS p WHERE p.item = m.item AND p.parte = n.k);

DROP TRIGGER diario_marcacao_inclui;
DROP TRIGGER diario_marcacao_altera;
DROP TRIGGER diario_marcacao_apaga;
DROP TRIGGER diario_estudo_parte_inclui;
DROP TRIGGER diario_estudo_parte_altera;
DROP TRIGGER diario_estudo_parte_apaga;
DROP TRIGGER estudo_parte_mesmo_total;
DROP VIEW v_topico_partes;
DROP TABLE estudo_parte;
DROP TABLE marcacao;

-- estudo_mesmo_total: migração 64 (o de estudo_parte, migração 55, por volta). As partes de uma
-- volta são de uma divisão só: um plano refeito em outro número de partes muda o total das que já
-- estão marcadas antes de marcar a nova (db_set_topic_study, estudo_sujo_refaz).
CREATE TRIGGER estudo_mesmo_total BEFORE INSERT ON estudo
WHEN EXISTS (SELECT 1 FROM estudo
             WHERE item = NEW.item AND volta = NEW.volta AND partes <> NEW.partes)
BEGIN
    SELECT RAISE(ABORT, 'as partes de uma volta de um tópico têm o mesmo total');
END;

-- marcacao: migração 1, 64 (visão). Os tópicos estudados: com alguma volta completa (todas as partes
-- dela), a data da primeira volta completa e quantas voltas completas.
CREATE VIEW marcacao AS
SELECT item, min(fim) AS concluido_em, count(*) AS voltas
FROM (SELECT item, max(concluido_em) AS fim
      FROM estudo
      GROUP BY item, volta
      HAVING count(*) = max(partes))
GROUP BY item;

-- marcacao_inclui, marcacao_apaga: migração 64. Quem escrevia na tabela de antes escreve a 1ª volta
-- inteira (incluir) ou tira todo o estudo do tópico (apagar).
CREATE TRIGGER marcacao_inclui INSTEAD OF INSERT ON marcacao
BEGIN
    INSERT INTO estudo (item, volta, parte, partes, concluido_em)
    VALUES (NEW.item, 1, 1, 1, NEW.concluido_em)
    ON CONFLICT (item, volta, parte) DO UPDATE SET concluido_em = excluded.concluido_em;
END;

CREATE TRIGGER marcacao_apaga INSTEAD OF DELETE ON marcacao
BEGIN
    DELETE FROM estudo WHERE item = OLD.item;
END;

-- v_topico_partes: migração 55, 64. O andamento em partes de cada tópico do cargo em uso: a volta
-- mais recente dele, quando ela é em partes (as feitas, o total, a última e a volta).
CREATE VIEW v_topico_partes AS
SELECT e.item AS chave, count(*) AS feitas, max(e.partes) AS partes,
       max(e.concluido_em) AS ultima, e.volta
FROM estudo AS e
WHERE e.item > (SELECT cargo FROM v_escopo) || '/' AND e.item < (SELECT cargo FROM v_escopo) || '0'
  AND e.partes > 1
  AND e.volta = (SELECT max(x.volta) FROM estudo AS x WHERE x.item = e.item)
GROUP BY e.item, e.volta;

-- estudo_desmarcado: migração 64. A última desmarcação do agente de cada tópico (o instante local,
-- "AAAA-MM-DD HH:MM:SS"): o plano não marca de novo pelas conclusões até ela.
CREATE TABLE estudo_desmarcado (
    item TEXT PRIMARY KEY,
    em   TEXT NOT NULL CHECK (datetime(em) IS em)
) STRICT, WITHOUT ROWID;

-- ---- O diário ------------------------------------------------------------------------------------
-- O tópico inteiro (a parte 1 de 1) é "marcou"/"desmarcou", como antes; a parte, "marcou_parte"/
-- "desmarcou_parte". O detalhe é o de antes, mais a volta (a partir da 2ª) e `"plano": true` na
-- marca que veio de um bloco concluído.

-- diario_estudo_inclui: migração 64
CREATE TRIGGER diario_estudo_inclui AFTER INSERT ON estudo WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, iif(NEW.partes = 1, 'marcou', 'marcou_parte'),
            json_patch(json_patch(
                iif(NEW.partes = 1, json_object('em', NEW.concluido_em),
                    json_object('parte', NEW.parte, 'partes', NEW.partes,
                                'em', NEW.concluido_em)),
                iif(NEW.volta > 1, json_object('volta', NEW.volta), '{}')),
                iif(NEW.plano, '{"plano":true}', '{}')));
END;

-- diario_estudo_altera: migração 64. A parte marcada de novo (outra data) ou levada a outro total.
CREATE TRIGGER diario_estudo_altera AFTER UPDATE ON estudo
WHEN NOT diario_quieto()
     AND (NEW.concluido_em IS NOT OLD.concluido_em OR NEW.partes IS NOT OLD.partes)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, iif(NEW.partes = 1, 'marcou', 'marcou_parte'),
            json_patch(json_patch(
                iif(NEW.partes = 1, json_object('em', NEW.concluido_em),
                    json_object('parte', NEW.parte, 'partes', NEW.partes,
                                'em', NEW.concluido_em)),
                iif(NEW.volta > 1, json_object('volta', NEW.volta), '{}')),
                iif(NEW.plano, '{"plano":true}', '{}')));
END;

-- diario_estudo_apaga: migração 64
CREATE TRIGGER diario_estudo_apaga AFTER DELETE ON estudo WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE OLD.item > c.chave || '/' AND OLD.item < c.chave || '0'),
            'edital', OLD.item, iif(OLD.partes = 1, 'desmarcou', 'desmarcou_parte'),
            nullif(json_patch(json_patch(
                       iif(OLD.partes = 1, '{}', json_object('parte', OLD.parte)),
                       iif(OLD.volta > 1, json_object('volta', OLD.volta), '{}')),
                       iif(OLD.plano, '{"plano":true}', '{}')), '{}'));
END;

-- ---- O estudado que o plano dá -------------------------------------------------------------------

-- v_estudo_plano_todos: migração 64 (interna). O que os blocos de estudo concluídos dizem de cada
-- tópico, de todos os cargos: uma linha por bloco e tópico, com a volta, a parte e o total (1 e 1 =
-- o tópico inteiro) e o instante da conclusão. O tópico citado direto; o assunto citado cobre os
-- tópicos dele (os itens sem filhos abaixo dele), inteiros, na volta da citação. Fora: um item que
-- saiu do edital ou que tem filhos, e a conclusão até a desmarcação do agente.
CREATE VIEW v_estudo_plano_todos AS
SELECT i.item, coalesce(i.volta, 1) AS volta, coalesce(i.parte, 1) AS parte,
       coalesce(i.partes, 1) AS partes, f.concluido_em
FROM crono_bloco_item_todos AS i
JOIN crono_bloco_feito_todos AS f ON f.cargo = i.cargo AND f.data = i.data AND f.bloco = i.bloco
JOIN crono_bloco_todos AS b ON b.cargo = i.cargo AND b.data = i.data AND b.chave = i.bloco
JOIN item AS t ON t.chave = i.item
WHERE b.tipo IN ('teoria', 'leitura')
  AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave)
  AND NOT EXISTS (SELECT 1 FROM estudo_desmarcado AS d
                  WHERE d.item = t.chave AND d.em >= f.concluido_em)
UNION ALL
-- Os tópicos de um assunto citado: do tópico aos ancestrais dele, pela cadeia de pais (a árvore tem
-- até 8 níveis, então até 7 ancestrais, cada um uma busca pela chave), e deles aos blocos que os
-- citam, pelo índice do item. A ordem é forçada (CROSS JOIN): a livre percorria os blocos do cargo
-- inteiro para cada tópico, e a busca dos ancestrais pela faixa de chaves, os itens do cargo.
SELECT t.chave, coalesce(i.volta, 1), 1, 1, f.concluido_em
FROM item AS t
LEFT JOIN item AS p1 ON p1.chave = t.pai
LEFT JOIN item AS p2 ON p2.chave = p1.pai
LEFT JOIN item AS p3 ON p3.chave = p2.pai
LEFT JOIN item AS p4 ON p4.chave = p3.pai
LEFT JOIN item AS p5 ON p5.chave = p4.pai
LEFT JOIN item AS p6 ON p6.chave = p5.pai
CROSS JOIN crono_bloco_item_todos AS i
CROSS JOIN crono_bloco_todos AS b
CROSS JOIN crono_bloco_feito_todos AS f
WHERE i.item IN (t.pai, p1.pai, p2.pai, p3.pai, p4.pai, p5.pai, p6.pai)
  AND b.cargo = i.cargo AND b.data = i.data AND b.chave = i.bloco
  AND f.cargo = i.cargo AND f.data = i.data AND f.bloco = i.bloco
  AND b.tipo IN ('teoria', 'leitura')
  AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave)
  AND NOT EXISTS (SELECT 1 FROM estudo_desmarcado AS d
                  WHERE d.item = t.chave AND d.em >= f.concluido_em);

-- estudo_sujo: migração 64. Os tópicos a refazer: um gatilho põe, o da fila refaz e tira a linha.
-- Fica sempre vazia fora de uma escrita.
CREATE TABLE estudo_sujo (
    item TEXT NOT NULL
) STRICT;

-- estudo_plano_agora: migração 64. O que o plano diz do tópico que a fila refaz, lido uma vez da
-- visão (cada instrução do refazimento a lia de novo, linha a linha): a volta, a parte, a conclusão
-- e o total da volta. Fica sempre vazia fora do refazimento (que não se aninha: ele só escreve em
-- estudo, cujos gatilhos não sujam a fila).
CREATE TABLE estudo_plano_agora (
    volta        INTEGER NOT NULL,
    parte        INTEGER NOT NULL,
    concluido_em TEXT NOT NULL,
    total        INTEGER NOT NULL
) STRICT;

-- estudo_sujo_refaz: migração 64. Refaz o estudo que o plano dá ao tópico, volta a volta: as marcas
-- do plano que nada sustenta mais saem; o total de cada volta que o plano estuda segue o do bloco
-- de estudo mais recente dela (as partes acima dele saem, como no db_set_topic_study); e as que
-- faltam entram, com a data da primeira conclusão. As marcas do agente ficam.
CREATE TRIGGER estudo_sujo_refaz AFTER INSERT ON estudo_sujo
BEGIN
    DELETE FROM estudo_sujo WHERE rowid = NEW.rowid;
    DELETE FROM estudo_plano_agora;
    INSERT INTO estudo_plano_agora (volta, parte, concluido_em, total)
    SELECT v.volta, v.parte, v.concluido_em,
           coalesce((SELECT coalesce(i.partes, 1) FROM crono_bloco_item_todos AS i
                     JOIN crono_bloco_todos AS b
                       ON b.cargo = i.cargo AND b.data = i.data AND b.chave = i.bloco
                     WHERE b.tipo IN ('teoria', 'leitura')
                       AND i.item = NEW.item AND coalesce(i.volta, 1) = v.volta
                     ORDER BY i.data DESC LIMIT 1), 1)
    FROM v_estudo_plano_todos AS v
    WHERE v.item = NEW.item;
    DELETE FROM estudo
    WHERE item = NEW.item AND plano = 1
      AND NOT EXISTS (SELECT 1 FROM estudo_plano_agora AS a
                      WHERE a.volta = estudo.volta AND a.parte = estudo.parte);
    DELETE FROM estudo
    WHERE item = NEW.item
      AND parte > (SELECT max(a.total) FROM estudo_plano_agora AS a WHERE a.volta = estudo.volta);
    UPDATE estudo
    SET partes = (SELECT max(a.total) FROM estudo_plano_agora AS a WHERE a.volta = estudo.volta)
    WHERE item = NEW.item
      AND partes <> (SELECT max(a.total) FROM estudo_plano_agora AS a
                     WHERE a.volta = estudo.volta);
    INSERT INTO estudo (item, volta, parte, partes, concluido_em, plano)
    SELECT NEW.item, a.volta, a.parte, a.total, date(min(a.concluido_em)), 1
    FROM estudo_plano_agora AS a
    WHERE a.parte <= a.total
    GROUP BY a.volta, a.parte
    ON CONFLICT (item, volta, parte) DO UPDATE SET concluido_em = excluded.concluido_em
        WHERE estudo.plano = 1 AND estudo.concluido_em IS NOT excluded.concluido_em;
    DELETE FROM estudo_plano_agora;
END;

-- ---- Quem suja os tópicos -------------------------------------------------------------------------
-- Os tópicos de um bloco: o citado sem filhos, e os sem filhos abaixo de um assunto citado.

-- estudo_sujo_conclusao_*: migração 64. O bloco concluído, desfeito ou com outro instante.
CREATE TRIGGER estudo_sujo_conclusao_entra AFTER INSERT ON crono_bloco_feito_todos
BEGIN
    INSERT INTO estudo_sujo (item)
    SELECT DISTINCT t.chave
    FROM crono_bloco_item_todos AS i
    JOIN item AS t ON t.chave = i.item OR (t.chave > i.item || '/' AND t.chave < i.item || '0')
    WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.bloco
      AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave);
END;

CREATE TRIGGER estudo_sujo_conclusao_sai AFTER DELETE ON crono_bloco_feito_todos
BEGIN
    INSERT INTO estudo_sujo (item)
    SELECT DISTINCT t.chave
    FROM crono_bloco_item_todos AS i
    JOIN item AS t ON t.chave = i.item OR (t.chave > i.item || '/' AND t.chave < i.item || '0')
    WHERE i.cargo = OLD.cargo AND i.data = OLD.data AND i.bloco = OLD.bloco
      AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave);
END;

CREATE TRIGGER estudo_sujo_conclusao_muda AFTER UPDATE OF concluido_em ON crono_bloco_feito_todos
WHEN NEW.concluido_em IS NOT OLD.concluido_em
BEGIN
    INSERT INTO estudo_sujo (item)
    SELECT DISTINCT t.chave
    FROM crono_bloco_item_todos AS i
    JOIN item AS t ON t.chave = i.item OR (t.chave > i.item || '/' AND t.chave < i.item || '0')
    WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.bloco
      AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave);
END;

-- estudo_sujo_tipo: migração 64. O bloco concluído que vira (ou deixa de ser) de estudo.
CREATE TRIGGER estudo_sujo_tipo AFTER UPDATE OF tipo ON crono_bloco_todos
WHEN NEW.tipo IS NOT OLD.tipo
     AND EXISTS (SELECT 1 FROM crono_bloco_feito_todos AS f
                 WHERE f.cargo = NEW.cargo AND f.data = NEW.data AND f.bloco = NEW.chave)
BEGIN
    INSERT INTO estudo_sujo (item)
    SELECT DISTINCT t.chave
    FROM crono_bloco_item_todos AS i
    JOIN item AS t ON t.chave = i.item OR (t.chave > i.item || '/' AND t.chave < i.item || '0')
    WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.chave
      AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave);
END;

-- estudo_sujo_topico_*: migração 64. O tópico que entra num bloco concluído ou sai dele (a
-- reescrita de um dia), e o que muda de volta ou de parte nele. Um bloco ainda não concluído não
-- refaz nada: o total de uma volta segue o bloco de estudo mais recente dela, conferido quando um
-- bloco dela conclui ou reabre (refazer a cada bloco futuro de um plano longo custava a validação
-- inteira de novo, sem mudar o estudado).
CREATE TRIGGER estudo_sujo_topico_entra AFTER INSERT ON crono_bloco_item_todos
WHEN EXISTS (SELECT 1 FROM crono_bloco_feito_todos AS f
             WHERE f.cargo = NEW.cargo AND f.data = NEW.data AND f.bloco = NEW.bloco)
BEGIN
    INSERT INTO estudo_sujo (item)
    SELECT DISTINCT t.chave
    FROM item AS t
    WHERE (t.chave = NEW.item OR (t.chave > NEW.item || '/' AND t.chave < NEW.item || '0'))
      AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave);
END;

CREATE TRIGGER estudo_sujo_topico_sai AFTER DELETE ON crono_bloco_item_todos
WHEN EXISTS (SELECT 1 FROM crono_bloco_feito_todos AS f
             WHERE f.cargo = OLD.cargo AND f.data = OLD.data AND f.bloco = OLD.bloco)
BEGIN
    INSERT INTO estudo_sujo (item)
    SELECT DISTINCT t.chave
    FROM item AS t
    WHERE (t.chave = OLD.item OR (t.chave > OLD.item || '/' AND t.chave < OLD.item || '0'))
      AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave);
END;

CREATE TRIGGER estudo_sujo_topico_muda AFTER UPDATE ON crono_bloco_item_todos
WHEN (NEW.item IS NOT OLD.item OR NEW.parte IS NOT OLD.parte OR NEW.partes IS NOT OLD.partes
      OR NEW.volta IS NOT OLD.volta)
     AND EXISTS (SELECT 1 FROM crono_bloco_feito_todos AS f
                 WHERE f.cargo = NEW.cargo AND f.data = NEW.data AND f.bloco = NEW.bloco)
BEGIN
    INSERT INTO estudo_sujo (item)
    SELECT DISTINCT t.chave
    FROM item AS t
    WHERE (t.chave IN (OLD.item, NEW.item)
           OR (t.chave > OLD.item || '/' AND t.chave < OLD.item || '0')
           OR (t.chave > NEW.item || '/' AND t.chave < NEW.item || '0'))
      AND NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = t.chave);
END;

-- ---- O dia no formato do arquivo -----------------------------------------------------------------
-- O bloco de estudo diz a parte e a volta de cada tópico (a versão 2 do formato pede): o tópico
-- inteiro é a parte 1 de 1, e a volta só aparece a partir da 2ª. Nos outros blocos, como antes, só
-- o tópico em partes ou numa volta depois da 1ª.

DROP VIEW v_crono_dia_json;

-- v_crono_dia_json: migração 2, 5, 7, 11, 15, 18, 38, 55, 57, 64
CREATE VIEW v_crono_dia_json AS
WITH
    item AS (
        SELECT data, bloco, json_group_array(item ORDER BY ordem) AS j
        FROM crono_bloco_item
        GROUP BY data, bloco
    ),
    parte AS (
        SELECT bi.data, bi.bloco,
               json_group_array(json_patch(json_object('item', bi.item,
                                                       'parte', coalesce(bi.parte, 1),
                                                       'de', coalesce(bi.partes, 1)),
                                           iif(bi.volta IS NULL, '{}',
                                               json_object('volta', bi.volta)))
                                ORDER BY bi.ordem) AS j
        FROM crono_bloco_item AS bi
        JOIN crono_bloco AS b ON b.data = bi.data AND b.chave = bi.bloco
        WHERE b.tipo IN ('teoria', 'leitura') OR bi.parte IS NOT NULL OR bi.volta IS NOT NULL
        GROUP BY bi.data, bi.bloco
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

-- ---- O passado ------------------------------------------------------------------------------------
-- Os tópicos dos blocos de estudo já concluídos (a migração roda com o diário quieto).

INSERT INTO estudo_sujo (item) SELECT DISTINCT item FROM v_estudo_plano_todos;

PRAGMA user_version = 64;
