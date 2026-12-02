-- db_esquema_50.sql — os objetivos do bloco voltam e contam na conclusão dele: objetivos
-- customizados, alguns que só o agente conclui, e o bloco que conclui pela conclusão dos objetivos
-- dentro dele. Os objetivos (crono_tarefa, migrações 2 e 15) estavam fora da tela e fora da conta
-- da migração 39.
--
-- Um objetivo do dono (a caixa ou o contador) conta como os outros itens: feito quando a
-- quantidade chega à meta (1 na caixa). Um objetivo do agente (conclui = 'agente') também, mas o
-- que falta dele é do agente: o andamento conta à parte os que esperam por ele (agente), e o bloco
-- com tudo o mais feito fica 'aguardando_agente', que não é atraso (como 'aguardando_correcao').
--
-- A migração refaz a conta de todos os blocos. Um bloco concluído com um objetivo por fazer volta a
-- não estar concluído (a regra é a mesma dos outros itens); a importação não muda dias passados, e
-- os agentes não escreviam objetivos, então isso só alcança um plano antigo.
--
-- E a meta de acerto (personalização, migração 49) aparece na tela: a descrição dela no catálogo.
--
-- Roda como as anteriores: numa transação, sobre a versão 49, e termina gravando
-- PRAGMA user_version = 50.

-- ---- Os itens do bloco (os de db_esquema_42.sql, com os objetivos) -------------------------------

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
      JOIN nota AS n ON n.chave = ni.nota AND n.excluido_em IS NULL) AS p
UNION ALL
-- Os objetivos: o do dono ('objetivo') e o do agente ('objetivo_agente'), feitos quando a quantidade
-- chega à meta (a caixa é a meta 1), no instante da última mudança.
SELECT t.cargo, t.data, t.bloco, iif(t.conclui = 'agente', 'objetivo_agente', 'objetivo'), t.chave,
       iif(coalesce(f.quantidade, 0) >= coalesce(t.meta, 1), f.atualizado_em, NULL), 0
FROM crono_tarefa_todos AS t
LEFT JOIN crono_tarefa_feito_todos AS f
       ON f.cargo = t.cargo AND f.data = t.data AND f.bloco = t.bloco AND f.tarefa = t.chave;

-- ---- O andamento: os que esperam o agente --------------------------------------------------------

-- agente: os objetivos do agente por fazer (fora dos aguardando, que são as discursivas enviadas).
ALTER TABLE crono_bloco_andamento_todos ADD COLUMN agente INTEGER NOT NULL DEFAULT 0
    CHECK (agente BETWEEN 0 AND itens - feitos - aguardando);

DROP VIEW crono_bloco_andamento;
CREATE VIEW crono_bloco_andamento AS
SELECT data, bloco, itens, feitos, aguardando, ultimo_em, cargo, agente
FROM crono_bloco_andamento_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- O gatilho da fila (o de db_esquema_39.sql), com a conta do agente.
DROP TRIGGER crono_bloco_sujo_refaz;
CREATE TRIGGER crono_bloco_sujo_refaz AFTER INSERT ON crono_bloco_sujo
BEGIN
    DELETE FROM crono_bloco_sujo WHERE rowid = NEW.rowid;
    -- Sem itens, sem linha.
    DELETE FROM crono_bloco_andamento_todos
    WHERE cargo = NEW.cargo AND data = NEW.data AND bloco = NEW.bloco
      AND NOT EXISTS (SELECT 1 FROM v_bloco_item_todos AS i
                      WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.bloco);
    -- O andamento, só de um bloco que existe e tem itens (no meio da cascata que apaga um dia, ele
    -- já saiu, e a linha dele foi junto).
    INSERT INTO crono_bloco_andamento_todos (cargo, data, bloco, itens, feitos, aguardando,
                                             ultimo_em, agente)
    SELECT NEW.cargo, NEW.data, NEW.bloco, c.itens, c.feitos, c.aguardando, c.ultimo_em, c.agente
    FROM (SELECT count(*) AS itens, count(i.feito_em) AS feitos,
                 count(*) FILTER (WHERE i.feito_em IS NULL AND i.aguardando) AS aguardando,
                 max(i.feito_em) AS ultimo_em,
                 count(*) FILTER (WHERE i.feito_em IS NULL AND i.tipo = 'objetivo_agente')
                     AS agente
          FROM v_bloco_item_todos AS i
          WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.bloco) AS c
    WHERE c.itens > 0
      AND EXISTS (SELECT 1 FROM crono_bloco_todos AS b
                  WHERE b.cargo = NEW.cargo AND b.data = NEW.data AND b.chave = NEW.bloco)
    ON CONFLICT (cargo, data, bloco) DO UPDATE
        SET itens = excluded.itens, feitos = excluded.feitos, aguardando = excluded.aguardando,
            ultimo_em = excluded.ultimo_em, agente = excluded.agente;
    -- Com itens, a conclusão é a deles: sai qualquer outra enquanto falta um. Sem itens (ou sem o
    -- bloco, no meio da reescrita de um dia), sai só a automática: a do agente fica, presa à
    -- chave, como o resto do progresso.
    DELETE FROM crono_bloco_feito_todos
    WHERE cargo = NEW.cargo AND data = NEW.data AND bloco = NEW.bloco
      AND CASE WHEN EXISTS (SELECT 1 FROM crono_bloco_andamento_todos AS a
                            WHERE a.cargo = NEW.cargo AND a.data = NEW.data
                              AND a.bloco = NEW.bloco AND a.itens > 0)
               THEN NOT EXISTS (SELECT 1 FROM crono_bloco_andamento_todos AS a
                                WHERE a.cargo = NEW.cargo AND a.data = NEW.data
                                  AND a.bloco = NEW.bloco AND a.feitos = a.itens)
               ELSE por = 'auto' END;
    INSERT INTO crono_bloco_feito_todos (cargo, data, bloco, concluido_em, por)
    SELECT a.cargo, a.data, a.bloco, a.ultimo_em, 'auto'
    FROM crono_bloco_andamento_todos AS a
    WHERE a.cargo = NEW.cargo AND a.data = NEW.data AND a.bloco = NEW.bloco
      AND a.itens > 0 AND a.feitos = a.itens
    ON CONFLICT (cargo, data, bloco) DO UPDATE
        SET concluido_em = excluded.concluido_em, por = 'auto', nota = NULL
        WHERE crono_bloco_feito_todos.concluido_em IS NOT excluded.concluido_em
           OR crono_bloco_feito_todos.por IS NOT 'auto';
END;

-- ---- Quem suja os blocos: os objetivos e o feito deles ---------------------------------------------

CREATE TRIGGER crono_sujo_tarefa_entra AFTER INSERT ON crono_tarefa_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_tarefa_sai AFTER DELETE ON crono_tarefa_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

CREATE TRIGGER crono_sujo_tarefa_muda AFTER UPDATE ON crono_tarefa_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_tarefa_feita AFTER INSERT ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_tarefa_desfeita AFTER DELETE ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

CREATE TRIGGER crono_sujo_tarefa_refeita AFTER UPDATE ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

-- ---- A situação do bloco ---------------------------------------------------------------------

-- A de db_esquema_39.sql, com a situação 'aguardando_agente' (do passado, sem conclusão, com todos
-- os itens feitos ou esperando o agente (os objetivos dele e as discursivas enviadas), e algum
-- objetivo do agente esperando: não é atraso) e, no fim, os itens que esperam o agente.
DROP VIEW v_bloco;
CREATE VIEW v_bloco AS
SELECT b.data, b.chave AS bloco, b.ordem, b.tipo, b.titulo, b.inicio, b.minutos, b.principal,
       b.adicional,
       (SELECT iif(count(*) = 1, min(x.materia), NULL)
        FROM (SELECT DISTINCT m.chave AS materia
              FROM crono_bloco_item AS bi
              JOIN item AS m
                ON m.chave = coalesce((SELECT a.materia FROM item_arvore AS a
                                       WHERE a.item = bi.item),
                                      (SELECT x.chave FROM item AS x
                                       WHERE x.pai IS NULL AND bi.item > x.chave || '/'
                                         AND bi.item < x.chave || '0'))
              WHERE bi.data = b.data AND bi.bloco = b.chave) AS x) AS materia,
       f.concluido_em,
       CASE WHEN f.concluido_em IS NOT NULL THEN 'concluido'
            WHEN b.data >= (SELECT hoje FROM v_virada) THEN 'planejado'
            WHEN (SELECT min(o.data || '/' || o.bloco) FROM crono_bloco_origem AS o WHERE o.origem_data = b.data AND o.origem_bloco = b.chave) IS NOT NULL THEN 'replanejado'
            WHEN EXISTS (SELECT 1 FROM crono_bloco_descarte AS dc WHERE dc.data = b.data AND dc.bloco = b.chave) THEN 'descartado'
            WHEN an.agente > 0 AND an.feitos + an.aguardando + an.agente = an.itens THEN 'aguardando_agente'
            WHEN an.aguardando > 0 AND an.feitos + an.aguardando = an.itens THEN 'aguardando_correcao'
            WHEN b.adicional THEN 'nao_feito'
            ELSE 'atrasado'
       END AS situacao,
       (SELECT min(o.data || '/' || o.bloco) FROM crono_bloco_origem AS o WHERE o.origem_data = b.data AND o.origem_bloco = b.chave) AS destino,
       (SELECT count(*) FROM crono_tarefa AS t WHERE t.data = b.data AND t.bloco = b.chave)
           AS tarefas,
       (SELECT coalesce(sum(coalesce(tf.quantidade, 0) >= coalesce(t.meta, 1)), 0)
        FROM crono_tarefa AS t
        LEFT JOIN crono_tarefa_feito AS tf
               ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave
        WHERE t.data = b.data AND t.bloco = b.chave) AS tarefas_feitas,
       (SELECT coalesce(sum(s.questoes), 0)
        FROM crono_bloco_bateria AS cb
        JOIN bateria AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
        JOIN resumo_bateria AS s ON s.bateria = cb.bateria
        WHERE cb.data = b.data AND cb.bloco = b.chave) AS questoes_previstas,
       (SELECT coalesce(sum(s.feitas), 0)
        FROM crono_bloco_bateria AS cb
        JOIN bateria AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
        JOIN resumo_bateria AS s ON s.bateria = cb.bateria
        WHERE cb.data = b.data AND cb.bloco = b.chave) AS questoes_feitas,
       (SELECT count(*) FROM sessao_foco AS sf WHERE sf.bloco_data = b.data AND sf.bloco = b.chave)
           AS sessoes,
       (SELECT coalesce(sum(sf.segundos), 0) FROM sessao_foco AS sf
        WHERE sf.bloco_data = b.data AND sf.bloco = b.chave) AS segundos_foco,
       coalesce(an.itens, 0) AS itens, coalesce(an.feitos, 0) AS itens_feitos,
       coalesce(an.aguardando, 0) AS itens_aguardando, f.por AS concluido_por,
       coalesce(an.agente, 0) AS itens_agente
FROM crono_bloco AS b
LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave
LEFT JOIN crono_bloco_andamento AS an ON an.data = b.data AND an.bloco = b.chave;

-- ---- A meta de acerto na tela --------------------------------------------------------------------

-- O app passou a mostrar a meta de acerto: a descrição do catálogo diz onde.
UPDATE personalizacao_catalogo
SET descricao = 'A meta de acerto de uma matéria nas questões: o cartão dela na capa de Questões '
                || 'a mostra ("meta 80%"), as cores do acerto da matéria (Questões e Edital) passam a '
                || 'ser pela meta, e a dica do gráfico do acerto da Evolução diz a distância. Sem '
                || 'ajuste, nenhuma meta (os limites de 70% e 50%).'
WHERE chave = 'meta.acerto';

-- ---- O que já existe -------------------------------------------------------------------------

INSERT INTO crono_bloco_sujo SELECT cargo, data, chave FROM crono_bloco_todos;

PRAGMA user_version = 50;
