-- db_esquema_22.sql — uma fonte só para cada número (brain/API/banco-de-dados.md, "As visões e os
-- indicadores"): o que o dono vê e o que o agente lê saem das mesmas visões.
--
-- 1. O tempo de estudo do bloco (v_bloco_tempo) passa a ser o das entradas de v_tempo_estudo do
--    mesmo dia de estudo, cada uma num bloco só: o material conta no bloco do dia em que foi
--    marcado que o cita (o primeiro na ordem do dia, se dois citam), a resposta de treino no da
--    bateria dela, a entrega do simulado no do simulado. Até a v21, um material citado por dois
--    blocos contava nos dois, e uma bateria feita noutro dia contava no bloco dela: a soma dos
--    blocos de um dia podia passar do tempo do dia.
-- 2. v_consistencia: um dia por linha, do primeiro da preparação (v_preparacao) até o último com
--    plano, a prova, hoje ou o último estudo, com o plano, o estudo, as respostas, os tópicos
--    marcados, as questões das baterias do dia, o nível do calendário (0 a 4), se o plano foi
--    cumprido e as sequências; v_sequencia é a linha de hoje. A Evolução lê esta visão (o nível e
--    a sequência saíram do C da tela).
-- 3. v_tempo_estudo (a mesma definição, mais barata) e v_acerto_semana por qualquer ligação.
-- 4. A meta do simulado: preferência por cargo (meta_simulado; sem linha, 9,50 de 10), com a nota
--    mínima do edital ao lado, em v_meta_simulado.

-- ---- 1. O tempo de estudo do bloco -------------------------------------------------------------

DROP VIEW v_bloco_tempo;
CREATE VIEW v_bloco_tempo AS
SELECT b.data, b.chave AS bloco,
       coalesce((SELECT sum(m.segundos)
                 FROM crono_bloco_material AS bm
                 JOIN material AS m ON m.chave = bm.material
                 JOIN material_feito AS f ON f.material = m.chave
                 WHERE bm.data = b.data AND bm.bloco = b.chave
                   AND m.item > b.cargo || '/' AND m.item < b.cargo || '0'
                   AND date(f.estudado_em, (SELECT desvio FROM v_virada)) = b.data
                   AND NOT EXISTS (SELECT 1 FROM crono_bloco_material AS o
                                   JOIN crono_bloco AS ob ON ob.data = o.data AND ob.chave = o.bloco
                                   WHERE o.data = b.data AND o.material = bm.material
                                     AND ob.ordem < b.ordem)), 0)
       + coalesce((SELECT sum(min(t.segundos, 600))
                   FROM crono_bloco_bateria AS bb
                   JOIN tentativa AS t ON t.bateria = bb.bateria AND t.contexto = 'treino'
                   WHERE bb.data = b.data AND bb.bloco = b.chave
                     AND date(t.respondida_em, (SELECT desvio FROM v_virada)) = b.data
                     AND NOT EXISTS (SELECT 1 FROM crono_bloco_bateria AS o
                                     JOIN crono_bloco AS ob ON ob.data = o.data AND ob.chave = o.bloco
                                     WHERE o.data = b.data AND o.bateria = bb.bateria
                                       AND ob.ordem < b.ordem)), 0)
       + coalesce((SELECT sum(s.segundos)
                   FROM v_simulado_sessao AS s
                   WHERE s.simulado = b.simulado AND s.dia = b.data
                     AND NOT EXISTS (SELECT 1 FROM crono_bloco AS ob
                                     WHERE ob.data = b.data AND ob.simulado = b.simulado
                                       AND ob.ordem < b.ordem)), 0) AS segundos
FROM crono_bloco AS b;

-- A mesma definição de antes (v18), com o cargo das respostas conferido pelo conjunto das questões
-- do cargo (montado uma vez) em vez de uma busca por resposta: a metade do custo.
DROP VIEW v_tempo_estudo;
CREATE VIEW v_tempo_estudo AS
SELECT 'material' AS origem, m.chave, NULL AS sessao, f.estudado_em AS instante,
       date(f.estudado_em, (SELECT desvio FROM v_virada)) AS dia, m.segundos, m.item,
       NULL AS bateria
FROM material_feito AS f
JOIN material AS m ON m.chave = f.material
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

-- O acerto por semana e matéria: a questão conta em cada matéria a que pertence (v_item_questao:
-- qualquer ligação, uma vez por matéria), como no Edital e nos radares. Até a v21 contava só na
-- matéria da ligação principal. A base não é materializada: o filtro de um modo (a Evolução lê só
-- "primeiras") chega à leitura das tentativas.
DROP VIEW v_acerto_semana;
CREATE VIEW v_acerto_semana AS
WITH
    base AS NOT MATERIALIZED (
        SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days', 'weekday 1') AS semana,
               p.item AS materia, m.ordem AS materia_ordem, t.certa, t.numero = 1 AS primeira,
               t.contexto
        FROM tentativa AS t
        JOIN v_item_questao AS p ON p.questao = t.questao
        JOIN item_arvore AS a ON a.item = p.item AND a.nivel = 1
        JOIN item AS m ON m.chave = p.item
    )
SELECT semana, materia, 'primeiras' AS modo, count(*) AS n, sum(certa) AS certas,
       count(*) >= 8 AS amostra_suficiente, materia_ordem
FROM base WHERE primeira GROUP BY semana, materia
UNION ALL
SELECT semana, materia, 'todas', count(*), sum(certa), count(*) >= 8, materia_ordem
FROM base GROUP BY semana, materia
UNION ALL
SELECT semana, materia, 'simulados', count(*), sum(certa), count(*) >= 8, materia_ordem
FROM base WHERE contexto = 'simulado' GROUP BY semana, materia;

-- ---- 2. A consistência -------------------------------------------------------------------------

-- O nível de um dia no calendário: 0 sem nada; plano cumprido inteiro, 3 (4 com três horas de
-- estudo ou mais); com algum estudo, 2 (metade do plano ou hora e meia de estudo) ou 1.
-- Sequência: dias seguidos com nível acima de 0 até o dia; a atual, a do dia (ou a da véspera, se
-- o dia ainda está em 0: hoje sem estudo não quebra a de ontem); a melhor, a maior até o dia.
CREATE VIEW v_consistencia AS
WITH RECURSIVE
    estudo AS (SELECT dia, sum(segundos) AS segundos FROM v_tempo_estudo GROUP BY dia),
    resposta AS (SELECT dia, count(*) AS n FROM v_tentativa GROUP BY dia),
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
    lim (a, z) AS MATERIALIZED (
        SELECT p.primeiro_dia,
               max(coalesce((SELECT max(data) FROM crono_dia), ''),
                   coalesce((SELECT e.prova_em FROM cargo AS c JOIN edital AS e ON e.chave = c.edital
                             WHERE c.chave = (SELECT cargo FROM v_escopo)), ''),
                   (SELECT hoje FROM v_virada), coalesce((SELECT max(dia) FROM estudo), ''),
                   coalesce((SELECT max(dia) FROM resposta), ''))
        FROM v_preparacao AS p
    ),
    dias (d) AS (
        SELECT a FROM lim WHERE a IS NOT NULL
        UNION ALL
        SELECT date(d, '+1 day') FROM dias, lim WHERE d < lim.z AND d < date(lim.a, '+3660 days')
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

CREATE VIEW v_sequencia AS
SELECT data AS hoje, sequencia_atual AS atual, melhor_sequencia AS melhor, dias_cumpridos,
       dias_planejados
FROM v_consistencia
WHERE data = (SELECT hoje FROM v_virada);

-- ---- 3. A meta do simulado ---------------------------------------------------------------------

-- A nota que o dono quer nos simulados de um cargo, em centésimos de uma prova de 0 a 10 (950 =
-- 9,50: 95% da nota máxima de cada simulado). Sem linha, 950. Sem chave estrangeira, como a
-- marcação: reimportar o edital apaga e recria o cargo, e a preferência do dono fica.
CREATE TABLE meta_simulado (
    cargo      TEXT PRIMARY KEY,
    centesimos INTEGER NOT NULL CHECK (centesimos BETWEEN 1 AND 1000)
) STRICT, WITHOUT ROWID;

CREATE TRIGGER diario_meta_simulado_inclui AFTER INSERT ON meta_simulado
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'configuracao', 'meta_simulado', 'alterou', json_object('centesimos', NEW.centesimos));
END;

CREATE TRIGGER diario_meta_simulado_altera AFTER UPDATE ON meta_simulado
WHEN NEW.centesimos IS NOT OLD.centesimos
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'configuracao', 'meta_simulado', 'alterou', json_object('centesimos', NEW.centesimos));
END;

CREATE TRIGGER diario_meta_simulado_apaga AFTER DELETE ON meta_simulado
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), OLD.cargo,
            'configuracao', 'meta_simulado', 'alterou', json_object('padrao', json('true')));
END;

-- O cargo em uso: a meta (a do dono ou a padrão) e a nota mínima do edital (NULL se ele não diz),
-- as duas em centésimos de 0 a 10.
CREATE VIEW v_meta_simulado AS
SELECT c.chave AS cargo, coalesce(m.centesimos, 950) AS meta_centesimos, m.centesimos IS NULL AS padrao,
       c.nota_minima_centesimos AS minimo_centesimos
FROM cargo AS c
LEFT JOIN meta_simulado AS m ON m.cargo = c.chave
WHERE c.chave = (SELECT cargo FROM v_escopo);

PRAGMA user_version = 22;
