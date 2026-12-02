-- db_esquema_26.sql — as contas prontas (brain/API/banco-de-dados.md, "As contas prontas"): as
-- telas e os agentes deixam de varrer todas as respostas a cada leitura.
--
-- As tentativas só entram (tentativa_imutavel e tentativa_permanente recusam mudar e apagar), então
-- contas guardadas e mantidas por gatilho são exatas e baratas. Até a v25, cada abertura do
-- Cronograma, da Evolução, da aba Questões e do Edital refazia sobre todas as tentativas o que já
-- sabia: num banco de um milhão de respostas, a semana do Cronograma levava 7,7 s e a Evolução
-- 5,3 s.
-- As tabelas resumo_* guardam essas contas:
--
--   resumo_questao   por questão: as tentativas, as certas, a última (a mais recente e a de maior
--                    número) e a de número 1;
--   resumo_item      por item e origem: as questões contadas (validadas e vivas) ligadas a ele ou
--                    abaixo (questao_ancestral), com as feitas, as primeiras tentativas e as
--                    respostas (v_questao_item, o acervo da aba Questões);
--   resumo_principal por item principal e origem: as mesmas questões pela ligação principal, com a
--                    última resposta errada (os totais da aba Questões, o grupo Geral do acervo,
--                    v_ponto_critico); a chave é a do item, exista ele ou não;
--   resumo_cargo     por cargo: o acervo do edital, cada questão uma vez (v_acervo);
--   resumo_bateria   por bateria: a primeira tentativa de cada questão dela (v_bateria_primeira
--                    somada, v_bateria);
--   resumo_dia       por cargo e dia de estudo: as respostas e o treino (pelo cargo do item
--                    principal da questão) e os materiais estudados (pelo do item do material):
--                    v_tempo_estudo_dia, v_consistencia, v_ritmo, v_preparacao;
--   resumo_semana    por matéria e semana de estudo: o acerto de v_acerto_semana;
--   resumo_nota      por nota: as revisões que o dono marcou, somadas (v_nota, v_revisao_item).
--
-- E nota_cobertura guarda os pares (item, nota) da cobertura das notas, que v_revisao_item refazia
-- a cada leitura (o Edital e a Evolução). Quem as mantém são gatilhos: a resposta nova (tentativa),
-- o estado e a origem da questão, as ligações dela (questao_item, questao_ancestral), o conjunto
-- das baterias (bateria_questao), os materiais estudados (material_feito, material), a virada do
-- dia (configuracao), as revisões das notas (nota_revisao), as ligações das notas (nota_item) e a
-- árvore do edital (item_ancestral). O cargo de uma
-- chave é o começo dela até a segunda barra: a chave do cargo tem uma barra só ("edital/cargo", as
-- duas partes validadas como chave) e a de todo item começa por ela (o CHECK de item), então "o
-- item está no cargo C" (as faixas C || '/' e C || '0' das visões) é "o cargo da chave do item é
-- C". O dia e a semana de estudo dependem de dia_vira_as: resumo_dia e resumo_semana são refeitos
-- quando a virada que vale (v_virada) muda, e resumo_virada guarda a que valeu na conta.
--
-- As visões reescritas leem as contas e têm as mesmas colunas e o mesmo resultado de antes:
-- v_questao, v_questao_item, v_acervo, v_bateria, v_bloco, v_acerto_semana, v_consistencia,
-- v_ritmo, v_preparacao, v_ponto_critico e v_revisao_item (a cobertura e as revisões das notas).
-- Nova: v_tempo_estudo_dia (o tempo de estudo de cada dia, a soma de v_tempo_estudo nele). As
-- outras só mudam o caminho: v_tentativa junta a questão e o local em vez de nove subconsultas por
-- resposta; v_tempo_estudo e v_preparacao leem os materiais a partir dos estudados (CROSS JOIN fixa
-- a ordem: sem estatísticas, o planejador começava pelos 30 mil materiais do cargo); v_nota deixa
-- de materializar todas as notas do cargo a cada leitura (a semana do Cronograma lê as de 7 dias),
-- como v_material desde a 25, e lê as revisões de resumo_nota; v_material_topico liga os materiais
-- aos tópicos e v_bloco_materia acha a matéria de cada item pela árvore gravada; v_nota e
-- v_revisao_item conferem a lápide da nota pelo índice das excluídas (nota_excluida) em vez de ler
-- a linha inteira de cada nota.

-- ---- As tabelas ---------------------------------------------------------------------------------

CREATE TABLE resumo_questao (
    questao        TEXT PRIMARY KEY,
    tentativas     INTEGER NOT NULL CHECK (tentativas >= 1),
    acertos        INTEGER NOT NULL CHECK (acertos BETWEEN 0 AND tentativas),
    ultima_em      TEXT NOT NULL,     -- a mais recente: max(respondida_em)
    ultimo_numero  INTEGER NOT NULL,  -- o maior número
    ultima_certa   INTEGER NOT NULL CHECK (ultima_certa IN (0, 1)), -- a de maior número
    primeira_certa INTEGER CHECK (primeira_certa IN (0, 1)),        -- a de número 1 (NULL: sem ela)
    primeira_em    TEXT,
    CHECK ((primeira_certa IS NULL) = (primeira_em IS NULL))
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_item (
    item             TEXT NOT NULL,
    origem           TEXT NOT NULL,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    feitas           INTEGER NOT NULL CHECK (feitas >= 0),     -- com alguma tentativa
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),  -- com a tentativa de número 1
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    tentativas       INTEGER NOT NULL CHECK (tentativas >= 0),
    acertos          INTEGER NOT NULL CHECK (acertos >= 0),
    ultima_em        TEXT,
    PRIMARY KEY (item, origem)
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_principal (
    item             TEXT NOT NULL,
    origem           TEXT NOT NULL,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    feitas           INTEGER NOT NULL CHECK (feitas >= 0),
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    erradas          INTEGER NOT NULL CHECK (erradas >= 0),    -- a de maior número errada
    PRIMARY KEY (item, origem)
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_cargo (
    cargo            TEXT PRIMARY KEY,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    feitas           INTEGER NOT NULL CHECK (feitas >= 0),     -- com a tentativa de número 1
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    respostas        INTEGER NOT NULL CHECK (respostas >= 0)
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_bateria (
    bateria     TEXT PRIMARY KEY,
    questoes    INTEGER NOT NULL CHECK (questoes >= 1),
    feitas      INTEGER NOT NULL CHECK (feitas BETWEEN 0 AND questoes),
    certas      INTEGER NOT NULL CHECK (certas BETWEEN 0 AND feitas),
    segundos    INTEGER NOT NULL CHECK (segundos >= 0),
    primeira_em TEXT,
    ultima_em   TEXT
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_dia (
    cargo             TEXT NOT NULL,
    dia               TEXT NOT NULL,
    respostas         INTEGER NOT NULL CHECK (respostas >= 0),          -- todas as tentativas
    treinos           INTEGER NOT NULL CHECK (treinos BETWEEN 0 AND respostas),
    segundos_treino   INTEGER NOT NULL CHECK (segundos_treino >= 0),    -- até 10 min cada
    materiais         INTEGER NOT NULL CHECK (materiais >= 0),          -- com duração
    segundos_material INTEGER NOT NULL CHECK (segundos_material >= 0),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

CREATE TABLE resumo_semana (
    materia          TEXT NOT NULL,
    semana           TEXT NOT NULL,
    todas            INTEGER NOT NULL CHECK (todas >= 0),
    todas_certas     INTEGER NOT NULL CHECK (todas_certas >= 0),
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    simulados        INTEGER NOT NULL CHECK (simulados >= 0),
    simulados_certas INTEGER NOT NULL CHECK (simulados_certas >= 0),
    PRIMARY KEY (materia, semana)
) STRICT, WITHOUT ROWID;

-- A virada (v_virada.vira_as) com que resumo_dia e resumo_semana foram contadas: uma linha.
CREATE TABLE resumo_virada (
    vira_as TEXT NOT NULL
) STRICT;

-- As notas excluídas: a lápide se confere pelo índice, sem ler a linha da nota (o markdown).
CREATE INDEX nota_excluida ON nota (chave) WHERE excluido_em IS NOT NULL;

-- As questões de um item pela ligação principal (as do tópico, na bateria; o cargo das respostas,
-- em v_tentativa): o índice basta, sem ler a ligação na tabela.
CREATE INDEX questao_item_principal_item ON questao_item (item) WHERE principal;

-- ---- O preenchimento ----------------------------------------------------------------------------
-- As mesmas contas que as visões faziam (conferidas por test_contas_prontas e test_contas_oraculo,
-- em tests/test_questoes.c).

INSERT INTO resumo_questao (questao, tentativas, acertos, ultima_em, ultimo_numero, ultima_certa,
                            primeira_certa, primeira_em)
SELECT g.questao, g.n, g.c, g.ultima_em, g.ultimo, u.certa, f.certa, f.respondida_em
FROM (SELECT questao, count(*) AS n, sum(certa) AS c, max(respondida_em) AS ultima_em,
             max(numero) AS ultimo
      FROM tentativa
      GROUP BY questao) AS g
JOIN tentativa AS u ON u.questao = g.questao AND u.numero = g.ultimo
LEFT JOIN tentativa AS f ON f.questao = g.questao AND f.numero = 1;

INSERT INTO resumo_item (item, origem, questoes, feitas, primeiras, primeiras_certas, tentativas,
                         acertos, ultima_em)
SELECT qa.ancestral, q.origem, count(*), count(r.questao), count(r.primeira_certa),
       coalesce(sum(r.primeira_certa), 0), coalesce(sum(r.tentativas), 0),
       coalesce(sum(r.acertos), 0), max(r.ultima_em)
FROM questao_ancestral AS qa
JOIN questao AS q ON q.chave = qa.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
LEFT JOIN resumo_questao AS r ON r.questao = qa.questao
GROUP BY qa.ancestral, q.origem;

INSERT INTO resumo_principal (item, origem, questoes, feitas, primeiras, primeiras_certas, erradas)
SELECT p.item, q.origem, count(*), count(r.questao), count(r.primeira_certa),
       coalesce(sum(r.primeira_certa), 0), count(*) FILTER (WHERE r.ultima_certa = 0)
FROM questao_item AS p
JOIN questao AS q ON q.chave = p.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
LEFT JOIN resumo_questao AS r ON r.questao = p.questao
WHERE p.principal
GROUP BY p.item, q.origem;

INSERT INTO resumo_cargo (cargo, questoes, feitas, primeiras_certas, respostas)
SELECT c.cargo, count(*), count(r.primeira_certa), coalesce(sum(r.primeira_certa), 0),
       coalesce(sum(r.tentativas), 0)
FROM (SELECT DISTINCT t.cargo, qa.questao
      FROM questao_ancestral AS qa
      JOIN item_arvore AS t ON t.item = qa.ancestral) AS c
JOIN questao AS q ON q.chave = c.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
LEFT JOIN resumo_questao AS r ON r.questao = c.questao
GROUP BY c.cargo;

INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em, ultima_em)
SELECT bq.bateria, count(*), count(p.questao), coalesce(sum(p.certa), 0),
       coalesce(sum(p.segundos), 0), min(p.respondida_em), max(p.respondida_em)
FROM bateria_questao AS bq
LEFT JOIN v_bateria_primeira AS p ON p.bateria = bq.bateria AND p.questao = bq.questao
GROUP BY bq.bateria;

INSERT INTO resumo_virada (vira_as) SELECT vira_as FROM v_virada;

-- O dia: as respostas pelo cargo do item principal da questão, os materiais (com duração) pelo do
-- item do material, como v_tentativa e v_tempo_estudo os filtram.
INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                        segundos_material)
SELECT cargo, dia, sum(respostas), sum(treinos), sum(segundos_treino), sum(materiais),
       sum(segundos_material)
FROM (SELECT p.cargo, date(t.respondida_em, v.desvio) AS dia, count(*) AS respostas,
             count(*) FILTER (WHERE t.contexto = 'treino') AS treinos,
             coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0)
                 AS segundos_treino,
             0 AS materiais, 0 AS segundos_material
      FROM (SELECT questao,
                   substr(item, 1, instr(item, '/') + instr(substr(item, instr(item, '/') + 1), '/')
                                   - 1) AS cargo
            FROM questao_item
            WHERE principal AND instr(substr(item, instr(item, '/') + 1), '/') > 0
              AND length(item) > instr(item, '/') + instr(substr(item, instr(item, '/') + 1), '/'))
           AS p
      CROSS JOIN tentativa AS t ON t.questao = p.questao
      CROSS JOIN v_virada AS v
      GROUP BY 1, 2
      UNION ALL
      SELECT substr(m.item, 1, instr(m.item, '/')
                               + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1),
             date(f.estudado_em, v.desvio), 0, 0, 0, count(*), sum(m.segundos)
      FROM material_feito AS f
      CROSS JOIN material AS m ON m.chave = f.material
      CROSS JOIN v_virada AS v
      WHERE m.segundos IS NOT NULL AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
        AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/')
      GROUP BY 1, 2)
GROUP BY cargo, dia;

-- A semana: as respostas das questões contadas, em cada matéria a que a questão pertence (por
-- qualquer ligação), como v_acerto_semana as conta.
INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                           simulados, simulados_certas)
SELECT qa.ancestral, date(t.respondida_em, v.desvio, '-6 days', 'weekday 1'), count(*),
       sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
       coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
       count(*) FILTER (WHERE t.contexto = 'simulado'),
       coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
FROM item_arvore AS a
JOIN questao_ancestral AS qa ON qa.ancestral = a.item
JOIN questao AS q ON q.chave = qa.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
JOIN tentativa AS t ON t.questao = qa.questao
CROSS JOIN v_virada AS v
WHERE a.nivel = 1
GROUP BY 1, 2;

-- ---- Os gatilhos --------------------------------------------------------------------------------
-- "Contada": validada e viva. As contas de uma questão (as que ela soma em cada tabela) vêm de
-- resumo_questao, que só a resposta nova muda. Cada linha com contagem zero sai na hora.

-- A resposta nova. Um gatilho só, na ordem: as contas que perguntam "a questão já tinha resposta?"
-- leem resumo_questao antes de ela mudar, no fim.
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
    SELECT bq.bateria, count(*), count(p.questao), coalesce(sum(p.certa), 0),
           coalesce(sum(p.segundos), 0), min(p.respondida_em), max(p.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN v_bateria_primeira AS p ON p.bateria = bq.bateria AND p.questao = bq.questao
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

-- A questão que passa a contar ou deixa de contar (validada e viva), ou que muda de origem: as
-- contas dela saem de onde estavam e entram onde ficam. resumo_semana e resumo_cargo não dependem
-- da origem.
CREATE TRIGGER resumo_questao_muda AFTER UPDATE OF estado, excluido_em, origem ON questao
WHEN ((OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
      IS NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL))
     OR (NEW.estado = 'validada' AND NEW.excluido_em IS NULL AND NEW.origem IS NOT OLD.origem)
BEGIN
    -- Sai: de cada item acima dele, do principal, dos cargos e das semanas das matérias.
    UPDATE resumo_item
    SET questoes = resumo_item.questoes - 1, feitas = resumo_item.feitas - (r.questao IS NOT NULL),
        primeiras = resumo_item.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_item.primeiras_certas - coalesce(r.primeira_certa, 0),
        tentativas = resumo_item.tentativas - coalesce(r.tentativas, 0),
        acertos = resumo_item.acertos - coalesce(r.acertos, 0),
        ultima_em = iif(r.ultima_em IS NOT NULL AND resumo_item.ultima_em = r.ultima_em,
                        (SELECT max(x.ultima_em)
                         FROM questao_ancestral AS qa
                         JOIN questao AS o ON o.chave = qa.questao AND o.estado = 'validada'
                                          AND o.excluido_em IS NULL AND o.origem = OLD.origem
                         JOIN resumo_questao AS x ON x.questao = qa.questao
                         WHERE qa.ancestral = resumo_item.item AND qa.questao <> OLD.chave),
                        resumo_item.ultima_em)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = OLD.chave
    WHERE OLD.estado = 'validada' AND OLD.excluido_em IS NULL AND resumo_item.origem = OLD.origem
      AND resumo_item.item IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
    UPDATE resumo_principal
    SET questoes = resumo_principal.questoes - 1, feitas = resumo_principal.feitas
        - (r.questao IS NOT NULL),
        primeiras = resumo_principal.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_principal.primeiras_certas - coalesce(r.primeira_certa, 0),
        erradas = resumo_principal.erradas - coalesce(r.ultima_certa = 0, 0)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = OLD.chave
    WHERE OLD.estado = 'validada' AND OLD.excluido_em IS NULL
      AND resumo_principal.origem = OLD.origem
      AND resumo_principal.item IN (SELECT item FROM questao_item
                                    WHERE questao = OLD.chave AND principal);
    -- Entra.
    INSERT INTO resumo_item (item, origem, questoes, feitas, primeiras, primeiras_certas,
                             tentativas, acertos, ultima_em)
    SELECT qa.ancestral, NEW.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.tentativas, 0), coalesce(r.acertos, 0),
           r.ultima_em
    FROM questao_ancestral AS qa
    LEFT JOIN resumo_questao AS r ON r.questao = qa.questao
    WHERE qa.questao = NEW.chave AND NEW.estado = 'validada' AND NEW.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_item.questoes + 1, feitas = resumo_item.feitas + excluded.feitas,
        primeiras = resumo_item.primeiras + excluded.primeiras,
        primeiras_certas = resumo_item.primeiras_certas + excluded.primeiras_certas,
        tentativas = resumo_item.tentativas + excluded.tentativas, acertos = resumo_item.acertos
            + excluded.acertos,
        ultima_em = iif(resumo_item.ultima_em IS NULL
            OR excluded.ultima_em > resumo_item.ultima_em, excluded.ultima_em,
                        resumo_item.ultima_em);
    INSERT INTO resumo_principal (item, origem, questoes, feitas, primeiras, primeiras_certas,
                                  erradas)
    SELECT p.item, NEW.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.ultima_certa = 0, 0)
    FROM questao_item AS p
    LEFT JOIN resumo_questao AS r ON r.questao = p.questao
    WHERE p.questao = NEW.chave AND p.principal AND NEW.estado = 'validada'
      AND NEW.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_principal.questoes + 1, feitas = resumo_principal.feitas
        + excluded.feitas,
        primeiras = resumo_principal.primeiras + excluded.primeiras,
        primeiras_certas = resumo_principal.primeiras_certas + excluded.primeiras_certas,
        erradas = resumo_principal.erradas + excluded.erradas;
    -- O cargo e a semana: só quando a questão passa a contar ou deixa de contar.
    UPDATE resumo_cargo
    SET questoes = resumo_cargo.questoes + iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL,
        1, -1),
        feitas = resumo_cargo.feitas + iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL, 1,
            -1)
                          * (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_cargo.primeiras_certas
                           + iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL, 1, -1)
                             * coalesce(r.primeira_certa, 0),
        respostas = resumo_cargo.respostas + iif(NEW.estado = 'validada'
            AND NEW.excluido_em IS NULL, 1, -1)
                                * coalesce(r.tentativas, 0)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = NEW.chave
    WHERE (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
          IS NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL)
      AND resumo_cargo.cargo IN (
          SELECT substr(ancestral, 1, instr(ancestral, '/')
                                      + instr(substr(ancestral, instr(ancestral, '/') + 1), '/')
                                      - 1)
          FROM questao_ancestral WHERE questao = NEW.chave);
    INSERT INTO resumo_cargo (cargo, questoes, feitas, primeiras_certas, respostas)
    SELECT DISTINCT substr(qa.ancestral, 1, instr(qa.ancestral, '/')
                           + instr(substr(qa.ancestral, instr(qa.ancestral, '/') + 1), '/') - 1),
           1, r.primeira_certa IS NOT NULL, coalesce(r.primeira_certa, 0),
           coalesce(r.tentativas, 0)
    FROM questao_ancestral AS qa
    LEFT JOIN resumo_questao AS r ON r.questao = qa.questao
    WHERE qa.questao = NEW.chave AND NEW.estado = 'validada' AND NEW.excluido_em IS NULL
      AND NOT (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
    ON CONFLICT (cargo) DO NOTHING;
    UPDATE resumo_semana
    SET todas = resumo_semana.todas + s.sinal * s.todas,
        todas_certas = resumo_semana.todas_certas + s.sinal * s.todas_certas,
        primeiras = resumo_semana.primeiras + s.sinal * s.primeiras,
        primeiras_certas = resumo_semana.primeiras_certas + s.sinal * s.primeiras_certas,
        simulados = resumo_semana.simulados + s.sinal * s.simulados,
        simulados_certas = resumo_semana.simulados_certas + s.sinal * s.simulados_certas
    FROM (SELECT qa.ancestral AS materia, w.semana, w.todas, w.todas_certas, w.primeiras,
                 w.primeiras_certas, w.simulados, w.simulados_certas,
                 iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL, 1, -1) AS sinal
          FROM questao_ancestral AS qa
          JOIN item_arvore AS a ON a.item = qa.ancestral AND a.nivel = 1
          CROSS JOIN (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                                  'weekday 1') AS semana,
                             count(*) AS todas, sum(t.certa) AS todas_certas,
                             count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                             coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0)
                                 AS primeiras_certas,
                             count(*) FILTER (WHERE t.contexto = 'simulado') AS simulados,
                             coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
                                 AS simulados_certas
                      FROM tentativa AS t WHERE t.questao = NEW.chave GROUP BY 1) AS w
          WHERE qa.questao = NEW.chave) AS s
    WHERE (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
          IS NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL)
      AND resumo_semana.materia = s.materia AND resumo_semana.semana = s.semana;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT qa.ancestral, w.semana, w.todas, w.todas_certas, w.primeiras, w.primeiras_certas,
           w.simulados, w.simulados_certas
    FROM questao_ancestral AS qa
    JOIN item_arvore AS a ON a.item = qa.ancestral AND a.nivel = 1
    CROSS JOIN (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                            'weekday 1') AS semana,
                       count(*) AS todas, sum(t.certa) AS todas_certas,
                       count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                       coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                       count(*) FILTER (WHERE t.contexto = 'simulado') AS simulados,
                       coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
                           AS simulados_certas
                FROM tentativa AS t WHERE t.questao = NEW.chave GROUP BY 1) AS w
    WHERE qa.questao = NEW.chave AND NEW.estado = 'validada' AND NEW.excluido_em IS NULL
      AND NOT (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
    ON CONFLICT (materia, semana) DO NOTHING;
    DELETE FROM resumo_item
    WHERE questoes = 0
        AND item IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
    DELETE FROM resumo_principal
    WHERE questoes = 0 AND item IN (SELECT item FROM questao_item WHERE questao = OLD.chave);
    DELETE FROM resumo_cargo WHERE questoes = 0;
    DELETE FROM resumo_semana
    WHERE todas = 0
      AND materia IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
END;

-- O par (item, questão) novo (a ligação nova, o item que a reimportação do edital recriou): a
-- questão contada entra no item, nas semanas da matéria e no cargo (se ainda não estava nele).
CREATE TRIGGER resumo_ancestral_inclui AFTER INSERT ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item (item, origem, questoes, feitas, primeiras, primeiras_certas,
                             tentativas, acertos, ultima_em)
    SELECT NEW.ancestral, q.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.tentativas, 0), coalesce(r.acertos, 0),
           r.ultima_em
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = NEW.questao
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_item.questoes + 1, feitas = resumo_item.feitas + excluded.feitas,
        primeiras = resumo_item.primeiras + excluded.primeiras,
        primeiras_certas = resumo_item.primeiras_certas + excluded.primeiras_certas,
        tentativas = resumo_item.tentativas + excluded.tentativas, acertos = resumo_item.acertos
            + excluded.acertos,
        ultima_em = iif(resumo_item.ultima_em IS NULL
            OR excluded.ultima_em > resumo_item.ultima_em, excluded.ultima_em,
                        resumo_item.ultima_em);
    INSERT INTO resumo_cargo (cargo, questoes, feitas, primeiras_certas, respostas)
    SELECT c.cargo, 1, r.primeira_certa IS NOT NULL, coalesce(r.primeira_certa, 0),
           coalesce(r.tentativas, 0)
    FROM (SELECT substr(NEW.ancestral, 1, instr(NEW.ancestral, '/')
                        + instr(substr(NEW.ancestral, instr(NEW.ancestral, '/') + 1), '/') - 1)
                     AS cargo) AS c
    LEFT JOIN resumo_questao AS r ON r.questao = NEW.questao
    WHERE NOT EXISTS (SELECT 1 FROM questao_ancestral AS x
                      WHERE x.questao = NEW.questao AND x.ancestral <> NEW.ancestral
                        AND x.ancestral > c.cargo || '/' AND x.ancestral < c.cargo || '0')
    ON CONFLICT (cargo) DO UPDATE
    SET questoes = resumo_cargo.questoes + 1, feitas = resumo_cargo.feitas + excluded.feitas,
        primeiras_certas = resumo_cargo.primeiras_certas + excluded.primeiras_certas,
        respostas = resumo_cargo.respostas + excluded.respostas;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT NEW.ancestral, date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                               'weekday 1'),
           count(*), sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
           count(*) FILTER (WHERE t.contexto = 'simulado'),
           coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
    FROM tentativa AS t
    WHERE t.questao = NEW.questao
      AND EXISTS (SELECT 1 FROM item_arvore WHERE item = NEW.ancestral AND nivel = 1)
    GROUP BY 2
    ON CONFLICT (materia, semana) DO UPDATE
    SET todas = resumo_semana.todas + excluded.todas, todas_certas = resumo_semana.todas_certas
        + excluded.todas_certas,
        primeiras = resumo_semana.primeiras + excluded.primeiras,
        primeiras_certas = resumo_semana.primeiras_certas + excluded.primeiras_certas,
        simulados = resumo_semana.simulados + excluded.simulados,
        simulados_certas = resumo_semana.simulados_certas + excluded.simulados_certas;
END;

-- O par que sai (a ligação desfeita, o item apagado): a questão contada sai do item, das semanas da
-- matéria (se ele é uma; sem linha, nada muda) e do cargo (se não ficou outro par dela nele). A
-- última resposta do item é refeita só quando era a desta questão.
CREATE TRIGGER resumo_ancestral_apaga AFTER DELETE ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    UPDATE resumo_item
    SET questoes = resumo_item.questoes - 1, feitas = resumo_item.feitas - (r.questao IS NOT NULL),
        primeiras = resumo_item.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_item.primeiras_certas - coalesce(r.primeira_certa, 0),
        tentativas = resumo_item.tentativas - coalesce(r.tentativas, 0),
        acertos = resumo_item.acertos - coalesce(r.acertos, 0),
        ultima_em = iif(r.ultima_em IS NOT NULL AND resumo_item.ultima_em = r.ultima_em,
                        (SELECT max(x.ultima_em)
                         FROM questao_ancestral AS qa
                         JOIN questao AS o ON o.chave = qa.questao AND o.estado = 'validada'
                                          AND o.excluido_em IS NULL AND o.origem = q.origem
                         JOIN resumo_questao AS x ON x.questao = qa.questao
                         WHERE qa.ancestral = OLD.ancestral AND qa.questao <> OLD.questao),
                        resumo_item.ultima_em)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = OLD.questao AND resumo_item.item = OLD.ancestral
      AND resumo_item.origem = q.origem;
    DELETE FROM resumo_item WHERE item = OLD.ancestral AND questoes = 0;
    UPDATE resumo_cargo
    SET questoes = resumo_cargo.questoes - 1, feitas = resumo_cargo.feitas
        - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_cargo.primeiras_certas - coalesce(r.primeira_certa, 0),
        respostas = resumo_cargo.respostas - coalesce(r.tentativas, 0)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = OLD.questao
    WHERE resumo_cargo.cargo = substr(OLD.ancestral, 1, instr(OLD.ancestral, '/')
                               + instr(substr(OLD.ancestral, instr(OLD.ancestral, '/') + 1), '/')
                               - 1)
      AND NOT EXISTS (SELECT 1 FROM questao_ancestral AS x
                      WHERE x.questao = OLD.questao
                        AND x.ancestral > resumo_cargo.cargo || '/'
                        AND x.ancestral < resumo_cargo.cargo || '0');
    DELETE FROM resumo_cargo WHERE questoes = 0;
    UPDATE resumo_semana
    SET todas = resumo_semana.todas - w.todas, todas_certas = resumo_semana.todas_certas
        - w.todas_certas,
        primeiras = resumo_semana.primeiras - w.primeiras,
            primeiras_certas = resumo_semana.primeiras_certas - w.primeiras_certas,
        simulados = resumo_semana.simulados - w.simulados,
            simulados_certas = resumo_semana.simulados_certas - w.simulados_certas
    FROM (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days', 'weekday 1')
                     AS semana,
                 count(*) AS todas, sum(t.certa) AS todas_certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 count(*) FILTER (WHERE t.contexto = 'simulado') AS simulados,
                 coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
                     AS simulados_certas
          FROM tentativa AS t WHERE t.questao = OLD.questao GROUP BY 1) AS w
    WHERE resumo_semana.materia = OLD.ancestral AND resumo_semana.semana = w.semana;
    DELETE FROM resumo_semana WHERE materia = OLD.ancestral AND todas = 0;
END;

-- A ligação principal de uma questão (a importação reescreve as ligações das questões alteradas):
-- a questão contada sai do item principal velho e entra no novo, e as respostas dela mudam de
-- cargo no dia (resumo_dia, pelo cargo do item principal, como v_tentativa).
CREATE TRIGGER resumo_principal_inclui AFTER INSERT ON questao_item WHEN NEW.principal
BEGIN
    INSERT INTO resumo_principal (item, origem, questoes, feitas, primeiras, primeiras_certas,
                                  erradas)
    SELECT NEW.item, q.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = NEW.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_principal.questoes + 1, feitas = resumo_principal.feitas
        + excluded.feitas,
        primeiras = resumo_principal.primeiras + excluded.primeiras,
        primeiras_certas = resumo_principal.primeiras_certas + excluded.primeiras_certas,
        erradas = resumo_principal.erradas + excluded.erradas;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(t.respondida_em, (SELECT desvio FROM v_virada)), count(*),
           count(*) FILTER (WHERE t.contexto = 'treino'),
           coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0), 0, 0
    FROM tentativa AS t
    WHERE t.questao = NEW.questao AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    GROUP BY 2
    ON CONFLICT (cargo, dia) DO UPDATE
    SET respostas = resumo_dia.respostas + excluded.respostas, treinos = resumo_dia.treinos
        + excluded.treinos,
        segundos_treino = resumo_dia.segundos_treino + excluded.segundos_treino;
END;

CREATE TRIGGER resumo_principal_apaga AFTER DELETE ON questao_item WHEN OLD.principal
BEGIN
    UPDATE resumo_principal
    SET questoes = resumo_principal.questoes - 1, feitas = resumo_principal.feitas
        - (r.questao IS NOT NULL),
        primeiras = resumo_principal.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_principal.primeiras_certas - coalesce(r.primeira_certa, 0),
        erradas = resumo_principal.erradas - coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = OLD.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
      AND resumo_principal.item = OLD.item AND resumo_principal.origem = q.origem;
    DELETE FROM resumo_principal WHERE item = OLD.item AND questoes = 0;
    UPDATE resumo_dia
    SET respostas = resumo_dia.respostas - d.respostas, treinos = resumo_dia.treinos - d.treinos,
        segundos_treino = resumo_dia.segundos_treino - d.segundos_treino
    FROM (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
                 count(*) AS respostas, count(*) FILTER (WHERE t.contexto = 'treino') AS treinos,
                 coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0)
                     AS segundos_treino
          FROM tentativa AS t WHERE t.questao = OLD.questao GROUP BY 1) AS d
    WHERE resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = d.dia
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
END;

-- A importação apaga e recria as ligações; mudar uma no lugar faz o mesmo: sai a velha, entra a
-- nova.
CREATE TRIGGER resumo_principal_muda AFTER UPDATE OF questao, item, principal ON questao_item
WHEN OLD.principal OR NEW.principal
BEGIN
    UPDATE resumo_principal
    SET questoes = resumo_principal.questoes - 1, feitas = resumo_principal.feitas
        - (r.questao IS NOT NULL),
        primeiras = resumo_principal.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_principal.primeiras_certas - coalesce(r.primeira_certa, 0),
        erradas = resumo_principal.erradas - coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE OLD.principal AND q.chave = OLD.questao AND q.estado = 'validada'
      AND q.excluido_em IS NULL AND resumo_principal.item = OLD.item
      AND resumo_principal.origem = q.origem;
    DELETE FROM resumo_principal WHERE item = OLD.item AND questoes = 0;
    INSERT INTO resumo_principal (item, origem, questoes, feitas, primeiras, primeiras_certas,
                                  erradas)
    SELECT NEW.item, q.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE NEW.principal AND q.chave = NEW.questao AND q.estado = 'validada'
      AND q.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_principal.questoes + 1, feitas = resumo_principal.feitas
        + excluded.feitas,
        primeiras = resumo_principal.primeiras + excluded.primeiras,
        primeiras_certas = resumo_principal.primeiras_certas + excluded.primeiras_certas,
        erradas = resumo_principal.erradas + excluded.erradas;
    UPDATE resumo_dia
    SET respostas = resumo_dia.respostas - d.respostas, treinos = resumo_dia.treinos - d.treinos,
        segundos_treino = resumo_dia.segundos_treino - d.segundos_treino
    FROM (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
                 count(*) AS respostas, count(*) FILTER (WHERE t.contexto = 'treino') AS treinos,
                 coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0)
                     AS segundos_treino
          FROM tentativa AS t WHERE t.questao = OLD.questao GROUP BY 1) AS d
    WHERE OLD.principal
      AND resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = d.dia
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(t.respondida_em, (SELECT desvio FROM v_virada)), count(*),
           count(*) FILTER (WHERE t.contexto = 'treino'),
           coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0), 0, 0
    FROM tentativa AS t
    WHERE NEW.principal AND t.questao = NEW.questao
      AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    GROUP BY 2
    ON CONFLICT (cargo, dia) DO UPDATE
    SET respostas = resumo_dia.respostas + excluded.respostas, treinos = resumo_dia.treinos
        + excluded.treinos,
        segundos_treino = resumo_dia.segundos_treino + excluded.segundos_treino;
END;

-- O conjunto de uma bateria (a importação o reescreve até a primeira tentativa nela): a conta da
-- bateria é refeita pela visão, sobre as questões dela.
CREATE TRIGGER resumo_bateria_inclui AFTER INSERT ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria = NEW.bateria;
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(p.questao), coalesce(sum(p.certa), 0),
           coalesce(sum(p.segundos), 0), min(p.respondida_em), max(p.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN v_bateria_primeira AS p ON p.bateria = bq.bateria AND p.questao = bq.questao
    WHERE bq.bateria = NEW.bateria
    GROUP BY bq.bateria;
END;

CREATE TRIGGER resumo_bateria_apaga AFTER DELETE ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria = OLD.bateria;
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(p.questao), coalesce(sum(p.certa), 0),
           coalesce(sum(p.segundos), 0), min(p.respondida_em), max(p.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN v_bateria_primeira AS p ON p.bateria = bq.bateria AND p.questao = bq.questao
    WHERE bq.bateria = OLD.bateria
    GROUP BY bq.bateria;
END;

CREATE TRIGGER resumo_bateria_muda AFTER UPDATE OF bateria, questao ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria IN (OLD.bateria, NEW.bateria);
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(p.questao), coalesce(sum(p.certa), 0),
           coalesce(sum(p.segundos), 0), min(p.respondida_em), max(p.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN v_bateria_primeira AS p ON p.bateria = bq.bateria AND p.questao = bq.questao
    WHERE bq.bateria IN (OLD.bateria, NEW.bateria)
    GROUP BY bq.bateria;
END;

-- O material estudado (a caixa "Estudado" do dono): a duração entra no dia da marcação, no cargo
-- do item do material, como em v_tempo_estudo (sem duração, nada).
CREATE TRIGGER resumo_estudado_inclui AFTER INSERT ON material_feito
BEGIN
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(m.item, 1, instr(m.item, '/')
                             + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1),
           date(NEW.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, m.segundos
    FROM material AS m
    WHERE m.chave = NEW.material AND m.segundos IS NOT NULL
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

CREATE TRIGGER resumo_estudado_apaga AFTER DELETE ON material_feito
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - m.segundos
    FROM material AS m
    WHERE m.chave = OLD.material AND m.segundos IS NOT NULL
      AND resumo_dia.cargo = substr(m.item, 1, instr(m.item, '/')
                                    + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(OLD.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
END;

CREATE TRIGGER resumo_estudado_muda AFTER UPDATE ON material_feito
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - m.segundos
    FROM material AS m
    WHERE m.chave = OLD.material AND m.segundos IS NOT NULL
      AND resumo_dia.cargo = substr(m.item, 1, instr(m.item, '/')
                                    + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(OLD.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(m.item, 1, instr(m.item, '/')
                             + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1),
           date(NEW.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, m.segundos
    FROM material AS m
    WHERE m.chave = NEW.material AND m.segundos IS NOT NULL
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

-- O material estudado que muda de duração ou de item (o cadastro do dono, a importação, a duração
-- que o YouTube trouxe): sai com os valores velhos, entra com os novos. Material não se apaga
-- (lápide) e o que nasce não tem marcação; os dois casos ficam cobertos mesmo assim.
CREATE TRIGGER resumo_material_muda AFTER UPDATE OF chave, item, segundos ON material
WHEN NEW.chave IS NOT OLD.chave OR NEW.item IS NOT OLD.item OR NEW.segundos IS NOT OLD.segundos
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - OLD.segundos
    FROM material_feito AS f
    WHERE f.material = OLD.chave AND OLD.segundos IS NOT NULL
      AND resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(f.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(f.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, NEW.segundos
    FROM material_feito AS f
    WHERE f.material = NEW.chave AND NEW.segundos IS NOT NULL
      AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

CREATE TRIGGER resumo_material_inclui AFTER INSERT ON material
WHEN NEW.segundos IS NOT NULL AND EXISTS (SELECT 1 FROM material_feito WHERE material = NEW.chave)
BEGIN
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(f.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, NEW.segundos
    FROM material_feito AS f
    WHERE f.material = NEW.chave AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

CREATE TRIGGER resumo_material_apaga AFTER DELETE ON material
WHEN OLD.segundos IS NOT NULL AND EXISTS (SELECT 1 FROM material_feito WHERE material = OLD.chave)
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - OLD.segundos
    FROM material_feito AS f
    WHERE f.material = OLD.chave
      AND resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(f.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
END;

-- A virada do dia (dia_vira_as): quando a que vale (v_virada) muda, resumo_virada recebe a nova, e
-- o gatilho dela refaz o dia e a semana de estudo de todas as respostas e materiais estudados (as
-- mesmas contas do preenchimento acima). Custa uma passada pelas respostas, uma vez por troca: no
-- banco do dono, milissegundos; no do volume grande (150 mil respostas) 0,8 s, no massivo (um
-- milhão) 5 s.
CREATE TRIGGER resumo_virada_inclui AFTER INSERT ON configuracao WHEN NEW.chave = 'dia_vira_as'
BEGIN
    UPDATE resumo_virada SET vira_as = (SELECT vira_as FROM v_virada)
    WHERE vira_as IS NOT (SELECT vira_as FROM v_virada);
END;

CREATE TRIGGER resumo_virada_altera AFTER UPDATE ON configuracao
WHEN NEW.chave = 'dia_vira_as' OR OLD.chave = 'dia_vira_as'
BEGIN
    UPDATE resumo_virada SET vira_as = (SELECT vira_as FROM v_virada)
    WHERE vira_as IS NOT (SELECT vira_as FROM v_virada);
END;

CREATE TRIGGER resumo_virada_apaga AFTER DELETE ON configuracao WHEN OLD.chave = 'dia_vira_as'
BEGIN
    UPDATE resumo_virada SET vira_as = (SELECT vira_as FROM v_virada)
    WHERE vira_as IS NOT (SELECT vira_as FROM v_virada);
END;

CREATE TRIGGER resumo_virada_refaz AFTER UPDATE OF vira_as ON resumo_virada
BEGIN
    DELETE FROM resumo_dia;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT cargo, dia, sum(respostas), sum(treinos), sum(segundos_treino), sum(materiais),
           sum(segundos_material)
    FROM (SELECT p.cargo, date(t.respondida_em, v.desvio) AS dia, count(*) AS respostas,
                 count(*) FILTER (WHERE t.contexto = 'treino') AS treinos,
                 coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0)
                     AS segundos_treino,
                 0 AS materiais, 0 AS segundos_material
          FROM (SELECT questao,
                       substr(item, 1, instr(item, '/')
                                       + instr(substr(item, instr(item, '/') + 1), '/') - 1)
                           AS cargo
                FROM questao_item
                WHERE principal AND instr(substr(item, instr(item, '/') + 1), '/') > 0
                  AND length(item) > instr(item, '/')
                                     + instr(substr(item, instr(item, '/') + 1), '/')) AS p
          CROSS JOIN tentativa AS t ON t.questao = p.questao
          CROSS JOIN v_virada AS v
          GROUP BY 1, 2
          UNION ALL
          SELECT substr(m.item, 1, instr(m.item, '/')
                                   + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1),
                 date(f.estudado_em, v.desvio), 0, 0, 0, count(*), sum(m.segundos)
          FROM material_feito AS f
          CROSS JOIN material AS m ON m.chave = f.material
          CROSS JOIN v_virada AS v
          WHERE m.segundos IS NOT NULL AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
            AND length(m.item) > instr(m.item, '/')
                                 + instr(substr(m.item, instr(m.item, '/') + 1), '/')
          GROUP BY 1, 2)
    GROUP BY cargo, dia;
    DELETE FROM resumo_semana;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT qa.ancestral, date(t.respondida_em, v.desvio, '-6 days', 'weekday 1'), count(*),
           sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
           count(*) FILTER (WHERE t.contexto = 'simulado'),
           coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
    FROM item_arvore AS a
    JOIN questao_ancestral AS qa ON qa.ancestral = a.item
    JOIN questao AS q ON q.chave = qa.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
    JOIN tentativa AS t ON t.questao = qa.questao
    CROSS JOIN v_virada AS v
    WHERE a.nivel = 1
    GROUP BY 1, 2;
END;


-- ---- A cobertura das notas ---------------------------------------------------------------------
-- Os pares (item, nota) da cobertura das notas: cada item ligado à nota e, abaixo de uma ligação a
-- um assunto ou tópico (nível 2 ou mais), cada item dele, uma vez cada; propria diz que a nota é
-- ligada ao próprio item. Era a CTE de v_revisao_item, refeita a cada leitura (45 mil pares no
-- banco massivo, dois terços do tempo do Edital). Mantidos como questao_ancestral (migração 21):
-- pelas ligações da nota (nota_item: refaz os pares dela) e pela árvore, que só muda pela
-- importação do edital (item_ancestral: um item novo soma os pares das notas ligadas aos
-- ancestrais dele; um que sai refaz os dele, que somem com ele). Os pares de uma ligação a um item
-- que não existe não entram (não há árvore abaixo dele), como antes.

CREATE TABLE nota_cobertura (
    item    TEXT NOT NULL,
    nota    TEXT NOT NULL,
    propria INTEGER NOT NULL CHECK (propria IN (0, 1)),
    PRIMARY KEY (item, nota)
) STRICT, WITHOUT ROWID;

CREATE INDEX nota_cobertura_nota ON nota_cobertura (nota);

INSERT INTO nota_cobertura (item, nota, propria)
SELECT a.item, ni.nota, max(a.distancia = 0)
FROM nota_item AS ni
JOIN item_arvore AS t ON t.item = ni.item
JOIN item_ancestral AS a ON a.ancestral = ni.item
WHERE a.distancia = 0 OR t.nivel >= 2
GROUP BY a.item, ni.nota;

CREATE TRIGGER nota_cobertura_inclui AFTER INSERT ON nota_item
BEGIN
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, NEW.nota, a.distancia = 0
    FROM item_arvore AS t
    JOIN item_ancestral AS a ON a.ancestral = t.item
    WHERE t.item = NEW.item AND (a.distancia = 0 OR t.nivel >= 2)
    ON CONFLICT (item, nota) DO UPDATE SET propria = max(propria, excluded.propria);
END;

CREATE TRIGGER nota_cobertura_apaga AFTER DELETE ON nota_item
BEGIN
    DELETE FROM nota_cobertura WHERE nota = OLD.nota;
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, ni.nota, max(a.distancia = 0)
    FROM nota_item AS ni
    JOIN item_arvore AS t ON t.item = ni.item
    JOIN item_ancestral AS a ON a.ancestral = ni.item
    WHERE ni.nota = OLD.nota AND (a.distancia = 0 OR t.nivel >= 2)
    GROUP BY a.item, ni.nota;
END;

CREATE TRIGGER nota_cobertura_muda AFTER UPDATE OF nota, item ON nota_item
WHEN NEW.nota IS NOT OLD.nota OR NEW.item IS NOT OLD.item
BEGIN
    DELETE FROM nota_cobertura WHERE nota IN (OLD.nota, NEW.nota);
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, ni.nota, max(a.distancia = 0)
    FROM nota_item AS ni
    JOIN item_arvore AS t ON t.item = ni.item
    JOIN item_ancestral AS a ON a.ancestral = ni.item
    WHERE ni.nota IN (OLD.nota, NEW.nota) AND (a.distancia = 0 OR t.nivel >= 2)
    GROUP BY a.item, ni.nota;
END;

CREATE TRIGGER nota_cobertura_item_inclui AFTER INSERT ON item_ancestral
BEGIN
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT NEW.item, ni.nota, NEW.distancia = 0
    FROM item_arvore AS t
    JOIN nota_item AS ni ON ni.item = t.item
    WHERE t.item = NEW.ancestral AND (NEW.distancia = 0 OR t.nivel >= 2)
    ON CONFLICT (item, nota) DO UPDATE SET propria = max(propria, excluded.propria);
END;

CREATE TRIGGER nota_cobertura_item_apaga AFTER DELETE ON item_ancestral
BEGIN
    DELETE FROM nota_cobertura WHERE item = OLD.item;
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, ni.nota, max(a.distancia = 0)
    FROM item_ancestral AS a
    JOIN item_arvore AS t ON t.item = a.ancestral
    JOIN nota_item AS ni ON ni.item = a.ancestral
    WHERE a.item = OLD.item AND (a.distancia = 0 OR t.nivel >= 2)
    GROUP BY a.item, ni.nota;
END;


-- As revisões de cada nota que o dono marcou (nota_revisao), somadas: quantas, a primeira, a
-- última e a versão da mais recente (a de maior revisada_em e, no mesmo instante, a de maior id).
-- Eram uma CTE agrupada de v_nota e de v_revisao_item, refeita a cada leitura. Mantidas pelos
-- gatilhos de nota_revisao, que refazem a linha da nota (uma marcação ou um desfazer do dono).
CREATE TABLE resumo_nota (
    nota        TEXT PRIMARY KEY,
    revisoes    INTEGER NOT NULL CHECK (revisoes >= 1),
    primeira_em TEXT NOT NULL,
    ultima_em   TEXT NOT NULL,
    versao      INTEGER NOT NULL
) STRICT, WITHOUT ROWID;

INSERT INTO resumo_nota (nota, revisoes, primeira_em, ultima_em, versao)
SELECT r.nota, count(*), min(r.revisada_em), max(r.revisada_em),
       (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = r.nota
        ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)
FROM nota_revisao AS r
GROUP BY r.nota;

CREATE TRIGGER resumo_nota_inclui AFTER INSERT ON nota_revisao
BEGIN
    INSERT OR REPLACE INTO resumo_nota (nota, revisoes, primeira_em, ultima_em, versao)
    SELECT NEW.nota, count(*), min(r.revisada_em), max(r.revisada_em),
           (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = NEW.nota
            ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)
    FROM nota_revisao AS r
    WHERE r.nota = NEW.nota;
END;

CREATE TRIGGER resumo_nota_apaga AFTER DELETE ON nota_revisao
BEGIN
    DELETE FROM resumo_nota WHERE nota = OLD.nota;
    INSERT INTO resumo_nota (nota, revisoes, primeira_em, ultima_em, versao)
    SELECT OLD.nota, count(*), min(r.revisada_em), max(r.revisada_em),
           (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = OLD.nota
            ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)
    FROM nota_revisao AS r
    WHERE r.nota = OLD.nota
    HAVING count(*) > 0;
END;

CREATE TRIGGER resumo_nota_muda AFTER UPDATE ON nota_revisao
BEGIN
    DELETE FROM resumo_nota WHERE nota IN (OLD.nota, NEW.nota);
    INSERT INTO resumo_nota (nota, revisoes, primeira_em, ultima_em, versao)
    SELECT r.nota, count(*), min(r.revisada_em), max(r.revisada_em),
           (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = r.nota
            ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)
    FROM nota_revisao AS r
    WHERE r.nota IN (OLD.nota, NEW.nota)
    GROUP BY r.nota;
END;


-- ---- As visões ----------------------------------------------------------------------------------
-- Mesmas colunas e mesmo resultado; só a fonte das contas muda.

-- v_tempo_estudo: a mesma, com os materiais lidos a partir dos estudados (CROSS JOIN fixa a ordem:
-- sem estatísticas, o planejador começava pelos materiais do cargo, todos, e buscava a marcação de
-- cada um).

DROP VIEW v_tempo_estudo;

CREATE VIEW v_tempo_estudo AS
SELECT 'material' AS origem, m.chave, NULL AS sessao, f.estudado_em AS instante,
       date(f.estudado_em, (SELECT desvio FROM v_virada)) AS dia, m.segundos, m.item,
       NULL AS bateria
FROM material_feito AS f
CROSS JOIN material AS m ON m.chave = f.material
WHERE m.segundos IS NOT NULL
  AND m.item > (SELECT cargo FROM v_escopo) || '/' AND m.item < (SELECT cargo FROM v_escopo) || '0'
UNION ALL
SELECT 'questao', t.questao, NULL, t.respondida_em,
       date(t.respondida_em, (SELECT desvio FROM v_virada)), min(t.segundos, 600), NULL, t.bateria
FROM tentativa AS t
WHERE t.contexto = 'treino'
  AND t.questao IN (SELECT p.questao FROM questao_item AS p
                    WHERE p.principal AND p.item > (SELECT cargo FROM v_escopo) || '/'
                      AND p.item < (SELECT cargo FROM v_escopo) || '0')
UNION ALL
SELECT 'simulado', s.simulado, s.sessao, s.entregue_em, s.dia, s.segundos, NULL, NULL
FROM v_simulado_sessao AS s;

-- v_tempo_estudo_dia (nova): o tempo de estudo de cada dia de estudo, a soma de v_tempo_estudo
-- nele. Os materiais e as respostas de treino vêm das contas de resumo_dia; os simulados
-- entregues, da própria v_tempo_estudo (poucas linhas). Um dia sem nenhuma entrada não tem linha.
CREATE VIEW v_tempo_estudo_dia AS
SELECT dia, sum(segundos) AS segundos
FROM (SELECT dia, segundos FROM v_tempo_estudo WHERE origem = 'simulado'
      UNION ALL
      SELECT dia, segundos_treino FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND treinos > 0
      UNION ALL
      SELECT dia, segundos_material FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0)
GROUP BY dia;

-- v_questao: as contas das tentativas vêm de resumo_questao (eram cinco subconsultas por questão).

DROP VIEW v_questao;

CREATE VIEW v_questao AS
SELECT q.chave, q.formato, q.estado, q.origem, o.nome AS origem_nome, q.versao, q.dificuldade,
       q.banca, q.ano, q.orgao, q.cargo, q.prova, q.numero, q.fonte, q.texto_base, q.validacao,
       q.validada_em, q.autor, l.chave AS lote, q.criado_em, q.alterado_em,
       loc.principal, loc.rotulo, loc.pos, loc.materia, loc.materia_nome, loc.materia_ordem,
       loc.assunto, loc.assunto_nome,
       (SELECT count(*) FROM questao_item AS i WHERE i.questao = q.chave) AS itens,
       q.estado = 'validada' AS conta,
       coalesce(r.tentativas, 0) AS tentativas, coalesce(r.acertos, 0) AS acertos,
       r.ultima_em, r.primeira_certa, r.ultima_certa,
       m.marcada_em,
       json_patch('{}', json_object(
           'chave', q.chave, 'formato', q.formato, 'enunciado', q.enunciado,
           'texto_base', q.texto_base, 'gabarito', q.gabarito, 'explicacao', q.explicacao,
           'dificuldade', q.dificuldade, 'origem', q.origem, 'banca', q.banca, 'ano', q.ano,
           'orgao', q.orgao, 'cargo', q.cargo, 'prova', q.prova, 'numero', q.numero,
           'fonte', q.fonte, 'estado', q.estado, 'validacao', q.validacao,
           'validada_em', q.validada_em,
           'itens', json((SELECT json_group_array(i.item ORDER BY i.ordem)
                          FROM questao_item AS i WHERE i.questao = q.chave)),
           'alternativas', json((SELECT iif(count(*) = 0, NULL,
                                            json_group_array(json_object('letra', a.letra,
                                                                         'texto', a.texto,
                                                                         'explicacao', a.explicacao)
                                                             ORDER BY a.letra))
                                 FROM alternativa AS a WHERE a.questao = q.chave)),
           'imagens', json((SELECT iif(count(*) = 0, NULL,
                                       json_group_array(json_object('nome', g.nome,
                                                                    'arquivo', g.nome)
                                                        ORDER BY g.nome))
                            FROM questao_imagem AS g WHERE g.questao = q.chave)))) AS json
FROM questao AS q
JOIN v_questao_local AS loc ON loc.chave = q.chave
JOIN questao_origem AS o ON o.chave = q.origem
LEFT JOIN ia_lote AS l ON l.id = q.lote
LEFT JOIN questao_marcada AS m ON m.questao = q.chave
LEFT JOIN resumo_questao AS r ON r.questao = q.chave;

-- v_questao_item: as somas por item vêm de resumo_item (as mesmas contas sobre v_item_questao).
DROP VIEW v_questao_item;
CREATE VIEW v_questao_item AS
SELECT r.item AS chave, sum(r.questoes) AS questoes, sum(r.feitas) AS feitas,
       sum(r.primeiras_certas) AS primeiras_certas, sum(r.tentativas) AS tentativas,
       sum(r.acertos) AS acertos, max(r.ultima_em) AS ultima_em
FROM resumo_item AS r
JOIN item_arvore AS t ON t.item = r.item AND t.cargo = (SELECT cargo FROM v_escopo)
GROUP BY r.item;

-- v_acervo: a linha do cargo em uso em resumo_cargo (sem linha, zeros).
DROP VIEW v_acervo;
CREATE VIEW v_acervo AS
SELECT coalesce(c.questoes, 0) AS questoes, coalesce(c.feitas, 0) AS feitas,
       coalesce(c.primeiras_certas, 0) AS primeiras_certas, coalesce(c.respostas, 0) AS respostas
FROM (SELECT 1) LEFT JOIN resumo_cargo AS c ON c.cargo = (SELECT cargo FROM v_escopo);

-- v_bateria: o andamento vem de resumo_bateria (a primeira tentativa de cada questão, somada).
DROP VIEW v_bateria;
CREATE VIEW v_bateria AS
SELECT b.chave, b.titulo, b.objetivo, coalesce(s.questoes, 0) AS questoes,
       coalesce(s.feitas, 0) AS feitas, coalesce(s.certas, 0) AS certas,
       coalesce(s.segundos, 0) AS segundos, s.primeira_em, s.ultima_em,
       iif(s.feitas = s.questoes AND s.questoes > 0, s.ultima_em, NULL) AS terminada_em,
       (SELECT cb.data FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco_data,
       (SELECT cb.bloco FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco,
       b.autor, l.chave AS lote, b.criado_em, b.alterado_em, b.cargo
FROM bateria AS b
LEFT JOIN resumo_bateria AS s ON s.bateria = b.chave
LEFT JOIN ia_lote AS l ON l.id = b.lote
WHERE b.excluido_em IS NULL;

-- v_bloco: as questões das baterias de cada bloco vêm de resumo_bateria.

DROP VIEW v_bloco;

CREATE VIEW v_bloco AS
WITH
    hoje (d) AS (SELECT hoje FROM v_virada),
    mat AS (
        SELECT data, bloco, iif(count(*) = 1, min(materia), NULL) AS materia
        FROM v_bloco_materia
        GROUP BY data, bloco
    ),
    tar AS (
        SELECT t.data, t.bloco, count(*) AS tarefas,
               sum(coalesce(tf.quantidade, 0) >= coalesce(t.meta, 1)) AS tarefas_feitas
        FROM crono_tarefa AS t
        LEFT JOIN crono_tarefa_feito AS tf
               ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave
        GROUP BY t.data, t.bloco
    ),
    bat AS (
        SELECT cb.data, cb.bloco, sum(s.questoes) AS questoes, sum(s.feitas) AS feitas
        FROM crono_bloco_bateria AS cb
        JOIN bateria AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
        JOIN resumo_bateria AS s ON s.bateria = cb.bateria
        GROUP BY cb.data, cb.bloco
    ),
    foco AS (
        SELECT bloco_data AS data, bloco, count(*) AS sessoes, sum(segundos) AS segundos
        FROM sessao_foco
        WHERE bloco IS NOT NULL
        GROUP BY bloco_data, bloco
    ),
    destino AS (
        SELECT origem_data AS data, origem_bloco AS bloco, min(data || '/' || bloco) AS destino
        FROM crono_bloco_origem
        GROUP BY origem_data, origem_bloco
    )
SELECT b.data, b.chave AS bloco, b.ordem, b.tipo, b.titulo, b.inicio, b.minutos, b.principal,
       b.adicional, mat.materia, f.concluido_em,
       CASE WHEN f.concluido_em IS NOT NULL THEN 'concluido'
            WHEN b.data >= (SELECT d FROM hoje) THEN 'planejado'
            WHEN de.destino IS NOT NULL THEN 'replanejado'
            WHEN dc.bloco IS NOT NULL THEN 'descartado'
            WHEN b.adicional THEN 'nao_feito'
            ELSE 'atrasado'
       END AS situacao,
       de.destino,
       coalesce(tar.tarefas, 0) AS tarefas, coalesce(tar.tarefas_feitas, 0) AS tarefas_feitas,
       coalesce(bat.questoes, 0) AS questoes_previstas,
       coalesce(bat.feitas, 0) AS questoes_feitas,
       coalesce(foco.sessoes, 0) AS sessoes, coalesce(foco.segundos, 0) AS segundos_foco
FROM crono_bloco AS b
LEFT JOIN mat ON mat.data = b.data AND mat.bloco = b.chave
LEFT JOIN tar ON tar.data = b.data AND tar.bloco = b.chave
LEFT JOIN bat ON bat.data = b.data AND bat.bloco = b.chave
LEFT JOIN foco ON foco.data = b.data AND foco.bloco = b.chave
LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave
LEFT JOIN destino AS de ON de.data = b.data AND de.bloco = b.chave
LEFT JOIN crono_bloco_descarte AS dc ON dc.data = b.data AND dc.bloco = b.chave;

-- v_acerto_semana: as contas de resumo_semana, nas matérias do cargo em uso.
DROP VIEW v_acerto_semana;
CREATE VIEW v_acerto_semana AS
WITH
    base AS NOT MATERIALIZED (
        SELECT r.*, m.ordem AS materia_ordem
        FROM resumo_semana AS r
        JOIN item_arvore AS a ON a.item = r.materia AND a.nivel = 1
                             AND a.cargo = (SELECT cargo FROM v_escopo)
        JOIN item AS m ON m.chave = r.materia
    )
SELECT semana, materia, 'primeiras' AS modo, primeiras AS n, primeiras_certas AS certas,
       primeiras >= 8 AS amostra_suficiente, materia_ordem
FROM base WHERE primeiras > 0
UNION ALL
SELECT semana, materia, 'todas', todas, todas_certas, todas >= 8, materia_ordem
FROM base WHERE todas > 0
UNION ALL
SELECT semana, materia, 'simulados', simulados, simulados_certas, simulados >= 8, materia_ordem
FROM base WHERE simulados > 0;

-- v_tentativa: a questão e o local juntados uma vez por resposta (eram nove subconsultas por
-- resposta). Sem a questão (a tentativa não tem chave estrangeira), as colunas dela vêm nulas, como
-- antes. O local é o de v_questao_local (o item principal, se a questão está viva e o item existe
-- no cargo em uso), lido das tabelas e não da visão: uma visão que é junção, à direita de um LEFT
-- JOIN, seria calculada inteira (todas as questões) a cada leitura, mesmo por quem só conta.
DROP VIEW v_tentativa;
CREATE VIEW v_tentativa AS
SELECT t.id, t.questao, t.versao, t.numero, t.numero = 1 AS primeira, t.resposta, t.certa,
       t.segundos, t.dificuldade AS dificuldade_percebida, t.contexto, t.bateria, t.sessao,
       t.respondida_em, date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
       q.estado, q.excluido_em IS NULL AND q.estado = 'validada' AS conta, q.origem,
       q.dificuldade AS dificuldade_estimada, a.item AS principal, a.rotulo, a.materia,
       m.nome AS materia_nome, a.assunto
FROM tentativa AS t
LEFT JOIN questao AS q ON q.chave = t.questao
LEFT JOIN questao_item AS p ON p.questao = t.questao AND p.principal AND q.excluido_em IS NULL
LEFT JOIN item_arvore AS a ON a.item = p.item AND a.cargo = (SELECT cargo FROM v_escopo)
LEFT JOIN item AS m ON m.chave = a.materia
WHERE t.questao IN (SELECT e.questao FROM questao_item AS e
                    WHERE e.principal AND e.item > (SELECT cargo FROM v_escopo) || '/'
                      AND e.item < (SELECT cargo FROM v_escopo) || '0');

-- v_consistencia: o estudo de cada dia vem de v_tempo_estudo_dia e as respostas, de resumo_dia (as
-- duas varriam todas as respostas). O estudo é lido uma vez (o limite dos dias e a junção) e o
-- último dia possível (dez anos depois do primeiro) é contado uma vez, não a cada dia.

DROP VIEW v_consistencia;

CREATE VIEW v_consistencia AS
WITH RECURSIVE
    estudo AS MATERIALIZED (SELECT dia, segundos FROM v_tempo_estudo_dia),
    resposta AS (SELECT dia, respostas AS n FROM resumo_dia
                 WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0),
    marca AS (
        SELECT marcado_em AS dia, count(*) AS n
        FROM v_item
        WHERE topico AND marcado_em IS NOT NULL
        GROUP BY marcado_em
    ),
    plano AS (
        SELECT b.data AS dia, count(*) AS blocos, count(f.bloco) AS feitos, sum(b.minutos) AS minutos
        FROM crono_bloco AS b
        LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave
        WHERE NOT b.adicional
        GROUP BY b.data
    ),
    bat AS (
        SELECT cb.data AS dia, sum(vb.questoes) AS questoes, sum(vb.feitas) AS feitas,
               sum(vb.certas) AS certas
        FROM crono_bloco AS b
        JOIN crono_bloco_bateria AS cb ON cb.data = b.data AND cb.bloco = b.chave
        JOIN v_bateria AS vb ON vb.chave = cb.bateria
        WHERE NOT b.adicional
        GROUP BY cb.data
    ),
    lim (a, z, fim) AS MATERIALIZED (
        SELECT p.primeiro_dia,
               max(coalesce((SELECT max(data) FROM crono_dia), ''),
                   coalesce((SELECT e.prova_em FROM cargo AS c JOIN edital AS e ON e.chave = c.edital
                             WHERE c.chave = (SELECT cargo FROM v_escopo)), ''),
                   (SELECT hoje FROM v_virada), coalesce((SELECT max(dia) FROM estudo), ''),
                   coalesce((SELECT max(dia) FROM resposta), '')),
               date(p.primeiro_dia, '+3660 days')
        FROM v_preparacao AS p
    ),
    dias (d) AS (
        SELECT a FROM lim WHERE a IS NOT NULL
        UNION ALL
        SELECT date(d, '+1 day') FROM dias, lim WHERE d < lim.z AND d < lim.fim
    ),
    base AS (
        SELECT dias.d AS data, coalesce(p.blocos, 0) AS blocos, coalesce(p.feitos, 0) AS blocos_feitos,
               coalesce(p.minutos, 0) AS minutos_previstos, coalesce(e.segundos, 0) AS segundos_estudo,
               coalesce(r.n, 0) AS respostas, coalesce(mk.n, 0) AS topicos_marcados,
               coalesce(bt.questoes, 0) AS questoes_bateria,
               coalesce(bt.feitas, 0) AS questoes_bateria_feitas,
               coalesce(bt.certas, 0) AS questoes_bateria_certas
        FROM dias
        LEFT JOIN plano AS p ON p.dia = dias.d
        LEFT JOIN estudo AS e ON e.dia = dias.d
        LEFT JOIN resposta AS r ON r.dia = dias.d
        LEFT JOIN marca AS mk ON mk.dia = dias.d
        LEFT JOIN bat AS bt ON bt.dia = dias.d
    ),
    nivel AS (
        SELECT *,
               CASE WHEN blocos_feitos = 0 AND segundos_estudo = 0 AND questoes_bateria_feitas = 0
                         AND respostas = 0 THEN 0
                    WHEN blocos > 0 AND blocos_feitos >= blocos THEN iif(segundos_estudo >= 10800, 4, 3)
                    WHEN (blocos > 0 AND 2 * blocos_feitos >= blocos) OR segundos_estudo >= 5400 THEN 2
                    ELSE 1
               END AS nivel,
               blocos > 0 AND blocos_feitos >= blocos AS cumprido
        FROM base
    ),
    grupo AS (
        SELECT *, count(*) FILTER (WHERE nivel = 0) OVER (ORDER BY data ROWS UNBOUNDED PRECEDING) AS g
        FROM nivel
    ),
    seq AS (
        SELECT *,
               iif(nivel = 0, 0,
                   count(*) FILTER (WHERE nivel > 0)
                       OVER (PARTITION BY g ORDER BY data ROWS UNBOUNDED PRECEDING)) AS sequencia
        FROM grupo
    )
SELECT data, blocos, blocos_feitos, minutos_previstos, segundos_estudo, respostas,
       topicos_marcados, questoes_bateria, questoes_bateria_feitas, questoes_bateria_certas, nivel,
       cumprido, sequencia,
       iif(nivel > 0, sequencia, coalesce(lag(sequencia) OVER (ORDER BY data), 0)) AS sequencia_atual,
       max(sequencia) OVER (ORDER BY data ROWS UNBOUNDED PRECEDING) AS melhor_sequencia,
       sum(cumprido) OVER (ORDER BY data ROWS UNBOUNDED PRECEDING) AS dias_cumpridos,
       sum(blocos > 0) OVER (ORDER BY data ROWS UNBOUNDED PRECEDING) AS dias_planejados
FROM seq;

-- v_ritmo: o tempo de estudo dos 7 dias vem de v_tempo_estudo_dia.

DROP VIEW v_ritmo;

CREATE VIEW v_ritmo AS
WITH RECURSIVE
    hoje (d) AS (SELECT hoje FROM v_virada),
    c AS (
        SELECT c.chave, e.prova_em, e.prova_confirmada
        FROM cargo AS c
        JOIN edital AS e ON e.chave = c.edital
        WHERE c.chave = (SELECT cargo FROM v_escopo)
    ),
    t AS (
        SELECT count(*) AS topicos, count(marcado_em) AS marcados,
               count(*) FILTER (WHERE marcado_em > date((SELECT d FROM hoje), '-14 days'))
                   AS marcados_14d
        FROM v_item
        WHERE topico
    ),
    s AS (
        SELECT coalesce(sum(segundos), 0) AS segundos_7d
        FROM v_tempo_estudo_dia
        WHERE dia >= date((SELECT d FROM hoje), '-7 days') AND dia < (SELECT d FROM hoje)
    ),
    a AS (
        SELECT count(*) AS blocos_14d, count(concluido_em) AS feitos_14d
        FROM v_bloco
        WHERE NOT adicional AND data < (SELECT d FROM hoje)
          AND data >= date((SELECT d FROM hoje), '-14 days')
    ),
    p AS (SELECT max(data) AS planejado_ate FROM crono_dia),
    dias (d) AS (
        SELECT d FROM hoje
        UNION ALL
        SELECT date(dias.d, '+1 day') FROM dias, c
        WHERE dias.d < c.prova_em AND dias.d < date((SELECT d FROM hoje), '+3660 days')
    ),
    vazio AS (
        SELECT min(d) AS desde, count(*) AS dias
        FROM dias
        WHERE d NOT IN (SELECT data FROM crono_dia)
    )
SELECT c.chave AS cargo, c.prova_em, c.prova_confirmada, hoje.d AS hoje,
       CAST(julianday(c.prova_em) - julianday(hoje.d) AS INTEGER) AS dias_ate_prova,
       t.topicos, t.marcados, t.topicos - t.marcados AS faltam,
       round((t.topicos - t.marcados) * 1.0
             / max(1, julianday(c.prova_em) - julianday(hoje.d)), 2) AS topicos_por_dia_necessarios,
       round(t.marcados_14d / 14.0, 2) AS topicos_por_dia_14d,
       round(s.segundos_7d / 3600.0, 1) AS horas_estudo_7d,
       a.blocos_14d, a.feitos_14d, p.planejado_ate,
       vazio.desde AS sem_plano_desde, vazio.dias AS dias_sem_plano
FROM c, t, s, a, p, hoje, vazio;

-- v_preparacao: o primeiro dia com resposta e com material estudado vem de resumo_dia (o dia de
-- estudo cresce com o instante, então o menor dia é o do menor instante).
DROP VIEW v_preparacao;
CREATE VIEW v_preparacao AS
SELECT min(x) AS primeiro_dia
FROM (
    SELECT min(data) AS x FROM crono_dia
    UNION ALL
    SELECT min(marcado_em) FROM v_item WHERE topico
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0
    UNION ALL
    SELECT min(dia) FROM v_simulado_sessao
);

-- v_ponto_critico: as primeiras tentativas por item principal vêm de resumo_principal.

DROP VIEW v_ponto_critico;

CREATE VIEW v_ponto_critico AS
WITH
    base AS (
        SELECT r.item, sum(r.primeiras) AS n, sum(r.primeiras_certas) AS certas
        FROM resumo_principal AS r
        JOIN item_arvore AS t ON t.item = r.item AND t.cargo = (SELECT cargo FROM v_escopo)
        GROUP BY r.item
        HAVING sum(r.primeiras) > 0
    ),
    folhas AS (
        SELECT a.ancestral AS item, count(*) AS n
        FROM item_ancestral AS a
        JOIN item_arvore AS f ON f.item = a.item AND f.topico
        GROUP BY a.ancestral
    )
SELECT b.item AS chave, vi.nome, vi.rotulo, vi.pos, vi.materia, vi.materia_nome, b.n, b.certas,
       round(100.0 * b.certas / b.n, 1) AS pct_acerto, b.n >= 5 AS amostra_suficiente,
       CAST(round((1.0 - 1.0 * b.certas / b.n) * m.valor_centesimos * m.questoes
                  * coalesce(fi.n, 0) / nullif(fm.n, 0)) AS INTEGER) AS impacto_centesimos
FROM base AS b
JOIN v_item AS vi ON vi.chave = b.item
JOIN item AS m ON m.chave = vi.materia
LEFT JOIN folhas AS fi ON fi.item = b.item
LEFT JOIN folhas AS fm ON fm.item = vi.materia;

-- v_nota: a nota viva sai sem materializar todas: o grupo pela junção com item (só a principal
-- que saiu do edital procura o ancestral) e a lápide pelo índice das excluídas (nota_excluida), sem
-- ler a linha da nota (o markdown vem antes de excluido_em). Ler poucas notas (as dos blocos da
-- semana) deixa de calcular o grupo de todas. O nome do tipo, o lote e a favorita saem de
-- subconsultas da própria linha (chaves únicas: o mesmo resultado das junções): quem não as lê,
-- como a contagem das revisadas da Evolução, não lê a linha da nota (o lote vem depois do
-- markdown, que ocupa páginas de transbordo).

DROP VIEW v_nota;

CREATE VIEW v_nota AS
WITH
    viva AS NOT MATERIALIZED (
        SELECT p.nota AS chave, p.item AS principal,
               coalesce(e.chave,
                        (SELECT i.chave FROM item AS i
                         WHERE i.cargo = (SELECT cargo FROM v_escopo)
                           AND p.item > i.chave || '/' AND p.item < i.chave || '0'
                         ORDER BY length(i.chave) DESC
                         LIMIT 1)) AS grupo
        FROM nota_item AS p
        LEFT JOIN item AS e ON e.chave = p.item
        WHERE p.principal
          AND p.nota NOT IN (SELECT x.chave FROM nota AS x WHERE x.excluido_em IS NOT NULL)
          AND p.item > (SELECT cargo FROM v_escopo) || '/'
          AND p.item < (SELECT cargo FROM v_escopo) || '0'
    )
SELECT n.chave, n.tipo, (SELECT t.nome FROM nota_tipo AS t WHERE t.chave = n.tipo) AS tipo_nome,
       n.titulo, n.versao,
       v.principal, v.principal = v.grupo AS principal_existe, v.grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, g.materia,
       g.materia_nome, g.materia_ordem, g.materia_pontos,
       (SELECT count(*) FROM nota_item AS i WHERE i.nota = n.chave) AS itens,
       length(n.markdown) AS caracteres,
       (SELECT count(*) FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL) AS imagens,
       n.autor, (SELECT l.chave FROM nota_lote AS l WHERE l.id = n.lote) AS lote, n.criado_em,
       n.alterado_em,
       coalesce(r.revisoes, 0) AS revisoes, r.primeira_em AS primeira_revisao,
       r.ultima_em AS ultima_revisao,
       r.versao AS versao_revisada,
       (SELECT f.favoritada_em FROM nota_favorita AS f WHERE f.nota = n.chave) AS favoritada_em,
       json_patch('{}', json_object(
           'chave', n.chave, 'tipo', n.tipo, 'titulo', n.titulo,
           'itens', json((SELECT json_group_array(iif(i.principal,
                                                      json_object('item', i.item,
                                                                  'principal', json('true')),
                                                      json_object('item', i.item))
                                                  ORDER BY i.ordem)
                          FROM nota_item AS i WHERE i.nota = n.chave)),
           'markdown', n.markdown,
           'imagens', json((SELECT iif(count(*) = 0, NULL,
                                       json_group_array(json_object('nome', m.nome,
                                                                    'arquivo', m.nome)
                                                        ORDER BY m.nome))
                            FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL))))
           AS json
FROM viva AS v
JOIN nota AS n ON n.chave = v.chave
LEFT JOIN v_item AS g ON g.chave = v.grupo
LEFT JOIN resumo_nota AS r ON r.nota = n.chave;

-- v_bloco_materia: a matéria de cada item do bloco pela árvore gravada (item_arvore.materia); só o
-- item que saiu do edital procura a matéria pela faixa de chaves, como antes todos procuravam
-- (cada item comparado com todas as matérias do banco). v_bloco, v_topico e as visões do andamento
-- a leem para todos os blocos.
DROP VIEW v_bloco_materia;
CREATE VIEW v_bloco_materia AS
SELECT bi.data, bi.bloco, m.chave AS materia,
       count(*) * 1.0 / sum(count(*)) OVER (PARTITION BY bi.data, bi.bloco) AS fracao
FROM crono_bloco_item AS bi
JOIN item AS m
  ON m.chave = coalesce((SELECT a.materia FROM item_arvore AS a WHERE a.item = bi.item),
                        (SELECT x.chave FROM item AS x
                         WHERE x.pai IS NULL AND bi.item > x.chave || '/'
                           AND bi.item < x.chave || '0'))
GROUP BY bi.data, bi.bloco, m.chave;

-- v_material_topico: os materiais de cada tópico pela árvore gravada (item_ancestral: o grupo do
-- material é o tópico ou um item acima dele), com os materiais lidos uma vez (antes, a faixa de
-- chaves comparava cada tópico com todos os materiais).
DROP VIEW v_material_topico;
CREATE VIEW v_material_topico AS
WITH
    v AS MATERIALIZED (
        SELECT chave, grupo, estudado_em, tipo, segundos FROM v_material WHERE NOT geral
    )
SELECT t.chave, t.nome, t.rotulo, t.pos, t.materia, t.materia_nome, t.materia_pontos, t.marcado_em,
       count(v.chave) AS materiais,
       count(v.chave) FILTER (WHERE v.grupo = t.chave) AS proprios,
       count(v.estudado_em) AS estudados,
       count(v.chave) FILTER (WHERE v.tipo = 'video') AS videos,
       count(v.chave) FILTER (WHERE v.tipo IN ('pdf', 'legislacao')) AS textos,
       coalesce(sum(v.segundos), 0) AS segundos
FROM v_item AS t
LEFT JOIN (item_ancestral AS a JOIN v ON v.grupo = a.ancestral) ON a.item = t.chave
WHERE t.topico
GROUP BY t.chave;

-- v_revisao_item: as notas que cobrem cada item pela cobertura gravada (nota_cobertura), contadas
-- por item antes de juntar à árvore, e as revisões já somadas por nota (resumo_nota; antes, cada
-- revisão de cada nota de cada item entrava em quatro contagens distintas); a nota viva pelo índice
-- das excluídas.
DROP VIEW v_revisao_item;
CREATE VIEW v_revisao_item AS
WITH
    por_item AS (
        SELECT c.item,
               count(*) FILTER (WHERE c.nota NOT IN (SELECT x.chave FROM nota AS x
                                                     WHERE x.excluido_em IS NOT NULL)) AS notas,
               count(*) FILTER (WHERE c.propria AND c.nota NOT IN (SELECT x.chave FROM nota AS x
                                                                   WHERE x.excluido_em IS NOT NULL))
                   AS proprias,
               sum(r.revisoes) AS revisoes, count(r.nota) AS notas_revisadas,
               min(r.primeira_em) AS primeira_revisao,
               max(r.ultima_em) AS ultima_revisao
        FROM nota_cobertura AS c
        LEFT JOIN resumo_nota AS r ON r.nota = c.nota
        WHERE c.item > (SELECT cargo FROM v_escopo) || '/'
          AND c.item < (SELECT cargo FROM v_escopo) || '0'
        GROUP BY c.item
    )
SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.nivel, vi.materia, vi.materia_nome,
       vi.materia_pontos, vi.topico, vi.marcado_em,
       coalesce(p.notas, 0) AS notas, coalesce(p.proprias, 0) AS proprias,
       coalesce(p.revisoes, 0) AS revisoes, coalesce(p.notas_revisadas, 0) AS notas_revisadas,
       p.primeira_revisao, p.ultima_revisao
FROM v_item AS vi
LEFT JOIN por_item AS p ON p.item = vi.chave;

PRAGMA user_version = 26;
