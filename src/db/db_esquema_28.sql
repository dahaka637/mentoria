-- db_esquema_28.sql — a conta da bateria sem a visão (brain/API/banco-de-dados.md, "As contas
-- prontas").
--
-- Os gatilhos da migração 26 refaziam a conta de uma bateria (resumo_bateria) juntando
-- v_bateria_primeira, e o SQLite materializa essa visão inteira antes de filtrar pela bateria: cada
-- resposta numa bateria e cada mudança no conjunto dela liam a primeira tentativa de todas as
-- questões de todas as baterias. A gravação de uma resposta ficava proporcional ao banco (no
-- volume grande, 7 ms cada; gerar as 150 mil respostas passou de 1,3 s para 18 min). A conta agora
-- lê só as questões da bateria, com a primeira tentativa de cada uma pelo índice tentativa_bateria:
-- é a mesma definição da visão (a chave de bateria_questao é (bateria, questao), então cada questão
-- aparece uma vez), sem a visão. Os quatro gatilhos são recriados iguais, menos essa conta.

DROP TRIGGER resumo_tentativa_inclui;
CREATE TRIGGER resumo_tentativa_inclui AFTER INSERT ON tentativa
BEGIN
    UPDATE resumo_item
    SET tentativas = resumo_item.tentativas + 1, acertos = resumo_item.acertos + NEW.certa,
        feitas = resumo_item.feitas
            + NOT EXISTS (SELECT 1 FROM resumo_questao WHERE questao = NEW.questao),
        primeiras = resumo_item.primeiras + (NEW.numero = 1),
        primeiras_certas = resumo_item.primeiras_certas + (NEW.numero = 1) * NEW.certa,
        ultima_em = iif(resumo_item.ultima_em IS NULL
                        OR NEW.respondida_em > resumo_item.ultima_em,
                        NEW.respondida_em, resumo_item.ultima_em)
    WHERE (item, origem) IN (SELECT qa.ancestral, q.origem
                             FROM questao AS q
                             JOIN questao_ancestral AS qa ON qa.questao = q.chave
                             WHERE q.chave = NEW.questao AND q.estado = 'validada'
                               AND q.excluido_em IS NULL);
    UPDATE resumo_principal
    SET feitas = resumo_principal.feitas
        + NOT EXISTS (SELECT 1 FROM resumo_questao WHERE questao = NEW.questao),
        primeiras = resumo_principal.primeiras + (NEW.numero = 1),
        primeiras_certas = resumo_principal.primeiras_certas + (NEW.numero = 1) * NEW.certa,
        erradas = resumo_principal.erradas
                  + coalesce((SELECT iif(NEW.numero > r.ultimo_numero,
                                         (NEW.certa = 0) - (r.ultima_certa = 0), 0)
                              FROM resumo_questao AS r WHERE r.questao = NEW.questao),
                             NEW.certa = 0)
    WHERE (item, origem) IN (SELECT p.item, q.origem
                             FROM questao AS q
                             JOIN questao_item AS p ON p.questao = q.chave AND p.principal
                             WHERE q.chave = NEW.questao AND q.estado = 'validada'
                               AND q.excluido_em IS NULL);
    UPDATE resumo_cargo
    SET respostas = resumo_cargo.respostas + 1, feitas = resumo_cargo.feitas + (NEW.numero = 1),
        primeiras_certas = resumo_cargo.primeiras_certas + (NEW.numero = 1) * NEW.certa
    WHERE cargo IN (SELECT substr(qa.ancestral, 1, instr(qa.ancestral, '/')
                                  + instr(substr(qa.ancestral, instr(qa.ancestral, '/') + 1), '/')
                                  - 1)
                    FROM questao AS q
                    JOIN questao_ancestral AS qa ON qa.questao = q.chave
                    WHERE q.chave = NEW.questao AND q.estado = 'validada'
                      AND q.excluido_em IS NULL);
    -- A bateria: só a primeira tentativa da questão nela muda as contas; refeitas pela visão.
    DELETE FROM resumo_bateria
    WHERE bateria = NEW.bateria
      AND NOT EXISTS (SELECT 1 FROM tentativa AS x
                      WHERE x.bateria = NEW.bateria AND x.questao = NEW.questao AND x.id < NEW.id);
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria = NEW.bateria
      AND NOT EXISTS (SELECT 1 FROM resumo_bateria WHERE bateria = NEW.bateria)
    GROUP BY bq.bateria;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(p.item, 1, instr(p.item, '/')
                             + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
           date(NEW.respondida_em, (SELECT desvio FROM v_virada)), 1, NEW.contexto = 'treino',
           iif(NEW.contexto = 'treino', min(NEW.segundos, 600), 0), 0, 0
    FROM questao_item AS p
    WHERE p.questao = NEW.questao AND p.principal
      AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
      AND length(p.item) > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET respostas = resumo_dia.respostas + 1, treinos = resumo_dia.treinos + excluded.treinos,
        segundos_treino = resumo_dia.segundos_treino + excluded.segundos_treino;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT qa.ancestral, date(NEW.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                              'weekday 1'),
           1, NEW.certa, NEW.numero = 1, (NEW.numero = 1) * NEW.certa, NEW.contexto = 'simulado',
           (NEW.contexto = 'simulado') * NEW.certa
    FROM questao AS q
    JOIN questao_ancestral AS qa ON qa.questao = q.chave
    JOIN item_arvore AS a ON a.item = qa.ancestral AND a.nivel = 1
    WHERE q.chave = NEW.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
    ON CONFLICT (materia, semana) DO UPDATE
    SET todas = resumo_semana.todas + 1, todas_certas = resumo_semana.todas_certas
        + excluded.todas_certas,
        primeiras = resumo_semana.primeiras + excluded.primeiras,
        primeiras_certas = resumo_semana.primeiras_certas + excluded.primeiras_certas,
        simulados = resumo_semana.simulados + excluded.simulados,
        simulados_certas = resumo_semana.simulados_certas + excluded.simulados_certas;
    INSERT INTO resumo_questao (questao, tentativas, acertos, ultima_em, ultimo_numero,
                                ultima_certa, primeira_certa, primeira_em)
    VALUES (NEW.questao, 1, NEW.certa, NEW.respondida_em, NEW.numero, NEW.certa,
            iif(NEW.numero = 1, NEW.certa, NULL), iif(NEW.numero = 1, NEW.respondida_em, NULL))
    ON CONFLICT (questao) DO UPDATE
    SET tentativas = resumo_questao.tentativas + 1, acertos = resumo_questao.acertos
        + excluded.acertos,
        ultima_em = max(resumo_questao.ultima_em, excluded.ultima_em),
        ultimo_numero = max(resumo_questao.ultimo_numero, excluded.ultimo_numero),
        ultima_certa = iif(excluded.ultimo_numero > resumo_questao.ultimo_numero,
            excluded.ultima_certa,
                           resumo_questao.ultima_certa),
        primeira_certa = coalesce(excluded.primeira_certa, resumo_questao.primeira_certa),
        primeira_em = coalesce(excluded.primeira_em, resumo_questao.primeira_em);
END;

DROP TRIGGER resumo_bateria_inclui;
CREATE TRIGGER resumo_bateria_inclui AFTER INSERT ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria = NEW.bateria;
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria = NEW.bateria
    GROUP BY bq.bateria;
END;

DROP TRIGGER resumo_bateria_apaga;
CREATE TRIGGER resumo_bateria_apaga AFTER DELETE ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria = OLD.bateria;
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria = OLD.bateria
    GROUP BY bq.bateria;
END;

DROP TRIGGER resumo_bateria_muda;
CREATE TRIGGER resumo_bateria_muda AFTER UPDATE OF bateria, questao ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria IN (OLD.bateria, NEW.bateria);
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria IN (OLD.bateria, NEW.bateria)
    GROUP BY bq.bateria;
END;

PRAGMA user_version = 28;
