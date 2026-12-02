-- db_esquema_27.sql — as contas da ferramenta dos agentes (brain/API/banco-de-dados.md, "As contas
-- prontas"): o desempenho, os erros e as tentativas do mentoria-agente deixam de percorrer todas as
-- respostas.
--
-- A migração 26 guardou as contas das telas; o desempenho da ferramenta
-- (brain/API/banco-de-dados.md, "As visões e os indicadores") precisava ainda, por item, da última
-- resposta de cada questão e do tempo, e, por semana, das respostas contadas uma vez cada (não por
-- matéria, como resumo_semana): com um milhão de respostas, `desempenho --por topico` levava 12 s e
-- `--por semana` 6,5 s. As três tabelas:
--
--   resumo_questao_tempo  por questão: os segundos de todas as tentativas, somados;
--   resumo_item_resposta  por item (as questões contadas ligadas a ele ou abaixo, questao_ancestral,
--                         como resumo_item): as que têm resposta (feitas), as que têm a tentativa de
--                         maior número certa (ultimas_certas) e os segundos de todas as tentativas;
--   resumo_resposta       por cargo (o do item principal da questão, como v_tentativa) e semana de
--                         estudo: as respostas das questões contadas, cada uma uma vez (as questões
--                         distintas, as respostas, as certas, as primeiras, as primeiras certas, as
--                         questões cuja tentativa de maior número caiu na semana e é certa, os
--                         segundos).
--
-- Os gatilhos leem só as tabelas de base (tentativa, questao, questao_item, questao_ancestral) na
-- resposta nova: a ordem entre eles e os da 26 não importa. Os outros (a questão que passa a contar
-- ou deixa de contar, a ligação principal, o par item × questão) leem resumo_questao e
-- resumo_questao_tempo, que só a resposta nova muda. Somar vai por INSERT ... ON CONFLICT; tirar,
-- por UPDATE (o CHECK confere a linha proposta do INSERT antes do conflito, e uma conta negativa
-- seria recusada; pela mesma razão, cada CHECK olha uma coluna só); a linha que zera sai na hora. A
-- virada do dia que muda refaz resumo_resposta.

-- ---- As tabelas ---------------------------------------------------------------------------------

CREATE TABLE resumo_questao_tempo (
    questao  TEXT PRIMARY KEY,
    segundos INTEGER NOT NULL CHECK (segundos >= 0)
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_item_resposta (
    item           TEXT PRIMARY KEY,
    feitas         INTEGER NOT NULL CHECK (feitas >= 0),
    ultimas_certas INTEGER NOT NULL CHECK (ultimas_certas >= 0),
    segundos       INTEGER NOT NULL CHECK (segundos >= 0)
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_resposta (
    cargo            TEXT NOT NULL,
    semana           TEXT NOT NULL,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    respostas        INTEGER NOT NULL CHECK (respostas >= 0),
    certas           INTEGER NOT NULL CHECK (certas >= 0),
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    ultimas_certas   INTEGER NOT NULL CHECK (ultimas_certas >= 0),
    segundos         INTEGER NOT NULL CHECK (segundos >= 0),
    PRIMARY KEY (cargo, semana)
) STRICT, WITHOUT ROWID;

-- ---- O preenchimento ----------------------------------------------------------------------------

INSERT INTO resumo_questao_tempo (questao, segundos)
SELECT questao, sum(segundos) FROM tentativa GROUP BY questao;

INSERT INTO resumo_item_resposta (item, feitas, ultimas_certas, segundos)
SELECT qa.ancestral, count(*), sum(r.ultima_certa), sum(s.segundos)
FROM questao_ancestral AS qa
JOIN questao AS q ON q.chave = qa.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
JOIN resumo_questao AS r ON r.questao = qa.questao
JOIN resumo_questao_tempo AS s ON s.questao = qa.questao
GROUP BY qa.ancestral;

-- O cargo de uma chave: o começo dela até a segunda barra (brain/API/banco-de-dados.md, "As contas
-- prontas").
INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                             primeiras_certas, ultimas_certas, segundos)
SELECT p.cargo, date(t.respondida_em, v.desvio, '-6 days', 'weekday 1'), count(DISTINCT t.questao),
       count(*), sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
       coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
       coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0), sum(t.segundos)
FROM (SELECT p.questao,
             substr(p.item, 1, instr(p.item, '/')
                               + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1) AS cargo
      FROM questao_item AS p
      JOIN questao AS q ON q.chave = p.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
      WHERE p.principal AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
        AND length(p.item) > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/'))
     AS p
CROSS JOIN tentativa AS t ON t.questao = p.questao
JOIN resumo_questao AS r ON r.questao = t.questao
CROSS JOIN v_virada AS v
GROUP BY 1, 2;

-- ---- Os gatilhos --------------------------------------------------------------------------------

-- A resposta nova: o tempo da questão (de toda questão, conte ela ou não).
CREATE TRIGGER resumo_questao_tempo_inclui AFTER INSERT ON tentativa
BEGIN
    INSERT INTO resumo_questao_tempo (questao, segundos) VALUES (NEW.questao, NEW.segundos)
    ON CONFLICT (questao) DO UPDATE
    SET segundos = resumo_questao_tempo.segundos + excluded.segundos;
END;

-- A resposta nova de uma questão contada. "A última" é a de maior número: a nova passa a ser a
-- última quando não há outra de número maior, e a anterior (a de maior número abaixo da nova) deixa
-- de ser.
CREATE TRIGGER resumo_resposta_inclui AFTER INSERT ON tentativa
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item_resposta (item, feitas, ultimas_certas, segundos)
    SELECT qa.ancestral,
           NOT EXISTS (SELECT 1 FROM tentativa AS x
                       WHERE x.questao = NEW.questao AND x.id <> NEW.id),
           NEW.certa * NOT EXISTS (SELECT 1 FROM tentativa AS x
                                   WHERE x.questao = NEW.questao AND x.numero > NEW.numero),
           NEW.segundos
    FROM questao_ancestral AS qa
    WHERE qa.questao = NEW.questao
    ON CONFLICT (item) DO UPDATE
    SET feitas = resumo_item_resposta.feitas + excluded.feitas,
        ultimas_certas = resumo_item_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_item_resposta.segundos + excluded.segundos;
    UPDATE resumo_item_resposta
    SET ultimas_certas = ultimas_certas - 1
    WHERE item IN (SELECT ancestral FROM questao_ancestral WHERE questao = NEW.questao)
      AND NOT EXISTS (SELECT 1 FROM tentativa AS x
                      WHERE x.questao = NEW.questao AND x.numero > NEW.numero)
      AND (SELECT x.certa FROM tentativa AS x
           WHERE x.questao = NEW.questao AND x.numero < NEW.numero
           ORDER BY x.numero DESC LIMIT 1) = 1;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(p.item, 1, instr(p.item, '/')
                             + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
           w.semana,
           NOT EXISTS (SELECT 1 FROM tentativa AS x
                       WHERE x.questao = NEW.questao AND x.id <> NEW.id
                         AND date(x.respondida_em, w.desvio, '-6 days', 'weekday 1') = w.semana),
           1, NEW.certa, NEW.numero = 1, (NEW.numero = 1) * NEW.certa,
           NEW.certa * NOT EXISTS (SELECT 1 FROM tentativa AS x
                                   WHERE x.questao = NEW.questao AND x.numero > NEW.numero),
           NEW.segundos
    FROM questao_item AS p
    CROSS JOIN (SELECT desvio, date(NEW.respondida_em, desvio, '-6 days', 'weekday 1') AS semana
                FROM v_virada) AS w
    WHERE p.questao = NEW.questao AND p.principal
      AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
      AND length(p.item) > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + excluded.questoes,
        respostas = resumo_resposta.respostas + 1,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
    UPDATE resumo_resposta
    SET ultimas_certas = ultimas_certas - 1
    WHERE (cargo, semana) IN (
            SELECT substr(p.item, 1, instr(p.item, '/')
                                     + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
                   date(a.respondida_em, (SELECT desvio FROM v_virada), '-6 days', 'weekday 1')
            FROM questao_item AS p,
                 (SELECT x.respondida_em, x.certa FROM tentativa AS x
                  WHERE x.questao = NEW.questao AND x.numero < NEW.numero
                  ORDER BY x.numero DESC LIMIT 1) AS a
            WHERE p.questao = NEW.questao AND p.principal AND a.certa = 1
              AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
              AND length(p.item)
                  > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/'))
      AND NOT EXISTS (SELECT 1 FROM tentativa AS x
                      WHERE x.questao = NEW.questao AND x.numero > NEW.numero);
END;

-- A questão que passa a contar (validada e viva): as tentativas dela entram nos itens e nas semanas.
CREATE TRIGGER resumo_resposta_conta AFTER UPDATE OF estado, excluido_em ON questao
WHEN NEW.estado = 'validada' AND NEW.excluido_em IS NULL
 AND NOT (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item_resposta (item, feitas, ultimas_certas, segundos)
    SELECT qa.ancestral, 1, r.ultima_certa, s.segundos
    FROM questao_ancestral AS qa
    JOIN resumo_questao AS r ON r.questao = qa.questao
    JOIN resumo_questao_tempo AS s ON s.questao = qa.questao
    WHERE qa.questao = NEW.chave
    ON CONFLICT (item) DO UPDATE
    SET feitas = resumo_item_resposta.feitas + 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_item_resposta.segundos + excluded.segundos;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(p.item, 1, instr(p.item, '/')
                             + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
           w.semana, 1, w.respostas, w.certas, w.primeiras, w.primeiras_certas, w.ultimas_certas,
           w.segundos
    FROM questao_item AS p
    CROSS JOIN (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                       count(*) AS respostas, sum(t.certa) AS certas,
                       count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                       coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                       coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                           AS ultimas_certas,
                       sum(t.segundos) AS segundos
                FROM tentativa AS t
                JOIN resumo_questao AS r ON r.questao = t.questao
                CROSS JOIN v_virada AS v
                WHERE t.questao = NEW.chave
                GROUP BY 1) AS w
    WHERE p.questao = NEW.chave AND p.principal
      AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
      AND length(p.item) > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + 1,
        respostas = resumo_resposta.respostas + excluded.respostas,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
END;

-- A questão que deixa de contar: as tentativas dela saem.
CREATE TRIGGER resumo_resposta_desconta AFTER UPDATE OF estado, excluido_em ON questao
WHEN OLD.estado = 'validada' AND OLD.excluido_em IS NULL
 AND NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL)
BEGIN
    UPDATE resumo_item_resposta
    SET feitas = resumo_item_resposta.feitas - 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas - r.ultima_certa,
        segundos = resumo_item_resposta.segundos - s.segundos
    FROM questao_ancestral AS qa
    JOIN resumo_questao AS r ON r.questao = qa.questao
    JOIN resumo_questao_tempo AS s ON s.questao = qa.questao
    WHERE qa.questao = OLD.chave AND resumo_item_resposta.item = qa.ancestral;
    DELETE FROM resumo_item_resposta
    WHERE feitas = 0 AND item IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
    UPDATE resumo_resposta
    SET questoes = resumo_resposta.questoes - 1,
        respostas = resumo_resposta.respostas - w.respostas,
        certas = resumo_resposta.certas - w.certas,
        primeiras = resumo_resposta.primeiras - w.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas - w.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas - w.ultimas_certas,
        segundos = resumo_resposta.segundos - w.segundos
    FROM (SELECT substr(p.item, 1, instr(p.item, '/')
                                   + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1)
                     AS cargo,
                 date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM questao_item AS p
          JOIN tentativa AS t ON t.questao = p.questao
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE p.questao = OLD.chave AND p.principal
            AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
            AND length(p.item)
                > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
          GROUP BY 1, 2) AS w
    WHERE resumo_resposta.cargo = w.cargo AND resumo_resposta.semana = w.semana;
    DELETE FROM resumo_resposta WHERE respostas = 0;
END;

-- O par (item, questão) novo ou desfeito (questao_ancestral, mantida pelos gatilhos da 21): a
-- questão contada com resposta entra no item ou sai dele.
CREATE TRIGGER resumo_item_resposta_inclui AFTER INSERT ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item_resposta (item, feitas, ultimas_certas, segundos)
    SELECT NEW.ancestral, 1, r.ultima_certa, s.segundos
    FROM resumo_questao AS r
    JOIN resumo_questao_tempo AS s ON s.questao = r.questao
    WHERE r.questao = NEW.questao
    ON CONFLICT (item) DO UPDATE
    SET feitas = resumo_item_resposta.feitas + 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_item_resposta.segundos + excluded.segundos;
END;

CREATE TRIGGER resumo_item_resposta_apaga AFTER DELETE ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    UPDATE resumo_item_resposta
    SET feitas = resumo_item_resposta.feitas - 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas - r.ultima_certa,
        segundos = resumo_item_resposta.segundos - s.segundos
    FROM resumo_questao AS r
    JOIN resumo_questao_tempo AS s ON s.questao = r.questao
    WHERE r.questao = OLD.questao AND resumo_item_resposta.item = OLD.ancestral;
    DELETE FROM resumo_item_resposta WHERE item = OLD.ancestral AND feitas = 0;
END;

-- A ligação principal nova, desfeita ou mudada: as tentativas da questão contada mudam de cargo.
CREATE TRIGGER resumo_resposta_principal_inclui AFTER INSERT ON questao_item
WHEN NEW.principal
 AND EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           w.semana, 1, w.respostas, w.certas, w.primeiras, w.primeiras_certas, w.ultimas_certas,
           w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = NEW.questao
          GROUP BY 1) AS w
    WHERE instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item)
          > instr(NEW.item, '/') + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + 1,
        respostas = resumo_resposta.respostas + excluded.respostas,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
END;

CREATE TRIGGER resumo_resposta_principal_apaga AFTER DELETE ON questao_item
WHEN OLD.principal
 AND EXISTS (SELECT 1 FROM questao
             WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    UPDATE resumo_resposta
    SET questoes = resumo_resposta.questoes - 1,
        respostas = resumo_resposta.respostas - w.respostas,
        certas = resumo_resposta.certas - w.certas,
        primeiras = resumo_resposta.primeiras - w.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas - w.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas - w.ultimas_certas,
        segundos = resumo_resposta.segundos - w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = OLD.questao
          GROUP BY 1) AS w
    WHERE resumo_resposta.cargo
          = substr(OLD.item, 1, instr(OLD.item, '/')
                                + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_resposta.semana = w.semana
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item)
          > instr(OLD.item, '/') + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_resposta WHERE respostas = 0;
END;

-- A mudança de uma ligação (questão, item ou principal): sai como a velha, entra como a nova.
CREATE TRIGGER resumo_resposta_principal_muda AFTER UPDATE OF questao, item, principal
ON questao_item
WHEN OLD.principal OR NEW.principal
BEGIN
    UPDATE resumo_resposta
    SET questoes = resumo_resposta.questoes - 1,
        respostas = resumo_resposta.respostas - w.respostas,
        certas = resumo_resposta.certas - w.certas,
        primeiras = resumo_resposta.primeiras - w.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas - w.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas - w.ultimas_certas,
        segundos = resumo_resposta.segundos - w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = OLD.questao
          GROUP BY 1) AS w
    WHERE OLD.principal
      AND EXISTS (SELECT 1 FROM questao
                  WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
      AND resumo_resposta.cargo
          = substr(OLD.item, 1, instr(OLD.item, '/')
                                + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_resposta.semana = w.semana
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item)
          > instr(OLD.item, '/') + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_resposta WHERE respostas = 0;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           w.semana, 1, w.respostas, w.certas, w.primeiras, w.primeiras_certas, w.ultimas_certas,
           w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = NEW.questao
          GROUP BY 1) AS w
    WHERE NEW.principal
      AND EXISTS (SELECT 1 FROM questao
                  WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
      AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item)
          > instr(NEW.item, '/') + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + 1,
        respostas = resumo_resposta.respostas + excluded.respostas,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
END;

-- A virada do dia que mudou (resumo_virada, gatilhos da 26): as semanas refeitas de todas as
-- respostas, como resumo_semana.
CREATE TRIGGER resumo_resposta_virada AFTER UPDATE OF vira_as ON resumo_virada
BEGIN
    DELETE FROM resumo_resposta;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT p.cargo, date(t.respondida_em, v.desvio, '-6 days', 'weekday 1'),
           count(DISTINCT t.questao), count(*), sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0), sum(t.segundos)
    FROM (SELECT p.questao,
                 substr(p.item, 1, instr(p.item, '/')
                                   + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1)
                     AS cargo
          FROM questao_item AS p
          JOIN questao AS q
               ON q.chave = p.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
          WHERE p.principal AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
            AND length(p.item)
                > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')) AS p
    CROSS JOIN tentativa AS t ON t.questao = p.questao
    JOIN resumo_questao AS r ON r.questao = t.questao
    CROSS JOIN v_virada AS v
    GROUP BY 1, 2;
END;

-- ---- v_bloco: cada bloco conta só o que é dele -------------------------------------------------
-- As mesmas colunas e linhas (conferidas por test_contas_oraculo, em tests/test_questoes.c). A v26
-- juntava cada bloco a agregados de todos os blocos do plano (a matéria, as tarefas, as baterias, o
-- foco, o destino), então um dia lia o plano inteiro: o dia de hoje do `resumo` levava 130 ms no
-- volume massivo. Agora cada coluna é uma consulta do próprio bloco pelos índices (cargo, data,
-- bloco), sem junção (assim a visão se desdobra também à direita de um LEFT JOIN, como em v_dia):
-- um dia lê os blocos dele (0,3 ms) e o plano inteiro sai mais barato que antes (216 → 72 ms). A
-- matéria do bloco é a de v_bloco_materia: a de cada item pela árvore gravada (ou, do item que saiu
-- do edital, pela faixa de chaves das matérias), uma só entre as do bloco.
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
       (SELECT f.concluido_em FROM crono_bloco_feito AS f WHERE f.data = b.data AND f.bloco = b.chave) AS concluido_em,
       CASE WHEN (SELECT f.concluido_em FROM crono_bloco_feito AS f WHERE f.data = b.data AND f.bloco = b.chave) IS NOT NULL THEN 'concluido'
            WHEN b.data >= (SELECT hoje FROM v_virada) THEN 'planejado'
            WHEN (SELECT min(o.data || '/' || o.bloco) FROM crono_bloco_origem AS o WHERE o.origem_data = b.data AND o.origem_bloco = b.chave) IS NOT NULL THEN 'replanejado'
            WHEN EXISTS (SELECT 1 FROM crono_bloco_descarte AS dc WHERE dc.data = b.data AND dc.bloco = b.chave) THEN 'descartado'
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
        WHERE sf.bloco_data = b.data AND sf.bloco = b.chave) AS segundos_foco
FROM crono_bloco AS b;

-- ---- v_dia: o dia lê os blocos dele -------------------------------------------------------------
-- As mesmas colunas e linhas. A v26 juntava cada dia ao foco de todos os dias e ao conteúdo de
-- início de todos os dias, que montava o JSON do plano inteiro (v_crono_dia_json) para contar os
-- blocos: o dia de hoje do `resumo` levava 680 ms no volume massivo. Agora:
--   minutos_foco_dia  as sessões de foco que começaram no dia de estudo, pela faixa de `inicio`
--                     (o dia vira em vira_as: de D vira_as até D+1 vira_as; inicio é canônico, o
--                     CHECK de sessao_foco), pelo índice;
--   blocos_inicio,    o conteúdo em vigor no começo do dia (a versão guardada, ou o plano de hoje
--   minutos_inicio    se nenhuma versão o substituiu antes), escolhido como antes (a em vigor, e
--                     entre as que vieram depois, a mais antiga); o plano de hoje conta direto dos
--                     blocos (o que v_crono_dia_json escreveria: os que não são adicionais e os
--                     minutos deles), a versão guardada, do JSON dela.
DROP VIEW v_dia;

CREATE VIEW v_dia AS
SELECT g.data, g.dia_semana, g.titulo, g.plano, g.autor, g.blocos, g.blocos_feitos,
       g.minutos_previstos, g.tarefas, g.tarefas_feitas, g.questoes_previstas, g.questoes_feitas,
       g.minutos_foco_blocos,
       coalesce((SELECT sum(f.segundos) FROM sessao_foco AS f
                 WHERE f.inicio >= datetime(g.data, '+' || (SELECT vira_as FROM v_virada))
                   AND f.inicio < datetime(g.data, '+1 day', '+' || (SELECT vira_as FROM v_virada))),
                0) / 60 AS minutos_foco_dia,
       g.adicionais, g.adicionais_feitos, g.minutos_adicionais,
       CASE WHEN g.inicio IS NULL THEN NULL
            WHEN g.inicio = '' THEN (SELECT count(*) FROM crono_bloco AS x
                                     WHERE x.data = g.data AND NOT x.adicional)
            ELSE (SELECT count(e.value) FROM json_each(g.inicio, '$.blocos') AS e
                  WHERE (e.value ->> '$.adicional') IS NOT 1)
       END AS blocos_inicio,
       CASE WHEN g.inicio IS NULL THEN NULL
            WHEN g.inicio = '' THEN (SELECT coalesce(sum(x.minutos), 0) FROM crono_bloco AS x
                                     WHERE x.data = g.data AND NOT x.adicional)
            ELSE (SELECT coalesce(sum(e.value ->> '$.minutos'), 0)
                  FROM json_each(g.inicio, '$.blocos') AS e
                  WHERE (e.value ->> '$.adicional') IS NOT 1)
       END AS minutos_inicio
FROM (
    -- inicio: o conteúdo em vigor no começo do dia ('' é o plano de hoje; NULL, nenhum).
    SELECT a.*,
           (SELECT coalesce(c.conteudo, '')
            FROM (SELECT 0 AS atual, x.conteudo, x.desde,
                         x.desde < x.comeco AND (x.ate IS NULL OR x.ate >= x.comeco) AS em_vigor,
                         x.comeco
                  FROM (SELECT v.conteudo, po.importado_em AS desde, ps.importado_em AS ate,
                               datetime(v.data, '+' || (SELECT vira_as FROM v_virada)) AS comeco
                        FROM crono_dia_versao AS v
                        JOIN crono_plano AS po ON po.id = v.plano
                        JOIN crono_plano AS ps ON ps.id = v.substituida_por
                        WHERE v.data = a.data) AS x
                  UNION ALL
                  SELECT 1, NULL, a.importado_em,
                         a.importado_em < datetime(a.data, '+' || (SELECT vira_as FROM v_virada)),
                         datetime(a.data, '+' || (SELECT vira_as FROM v_virada))) AS c
            WHERE c.em_vigor OR c.desde >= c.comeco
            ORDER BY c.em_vigor DESC, c.desde, c.atual
            LIMIT 1) AS inicio
    FROM (SELECT d.data,
                 substr('domsegterquaquisexsáb', 1 + 3 * strftime('%w', d.data), 3) AS dia_semana,
                 d.titulo, p.chave AS plano, p.autor, p.importado_em,
                 count(b.bloco) FILTER (WHERE NOT b.adicional) AS blocos,
                 count(b.concluido_em) FILTER (WHERE NOT b.adicional) AS blocos_feitos,
                 coalesce(sum(b.minutos) FILTER (WHERE NOT b.adicional), 0) AS minutos_previstos,
                 coalesce(sum(b.tarefas) FILTER (WHERE NOT b.adicional), 0) AS tarefas,
                 coalesce(sum(b.tarefas_feitas) FILTER (WHERE NOT b.adicional), 0)
                     AS tarefas_feitas,
                 coalesce(sum(b.questoes_previstas) FILTER (WHERE NOT b.adicional), 0)
                     AS questoes_previstas,
                 coalesce(sum(b.questoes_feitas) FILTER (WHERE NOT b.adicional), 0)
                     AS questoes_feitas,
                 coalesce(sum(b.segundos_foco), 0) / 60 AS minutos_foco_blocos,
                 count(b.bloco) FILTER (WHERE b.adicional) AS adicionais,
                 count(b.concluido_em) FILTER (WHERE b.adicional) AS adicionais_feitos,
                 coalesce(sum(b.minutos) FILTER (WHERE b.adicional), 0) AS minutos_adicionais
          FROM crono_dia AS d
          JOIN crono_plano AS p ON p.id = d.plano
          LEFT JOIN v_bloco AS b ON b.data = d.data
          GROUP BY d.data) AS a) AS g;

PRAGMA user_version = 27;
