-- Migração 53 — a Evolução reconhece o que o dono fez.
--
-- Dois furos na leitura do estudo:
-- 1) v_consistencia: o dia em que o dono só revisou uma nota ficava como dia sem estudo no
--    calendário e quebrava a sequência (o nível 0 olhava os blocos, o tempo, as baterias e as
--    respostas). Revisar uma nota é estudar: o dia passa a ter nível 1 ou mais. Marcar um tópico
--    no edital continua não sendo (é anotação do que já foi estudado, às vezes de muitos de uma
--    vez). As colunas são as mesmas.
-- 2) v_preparacao: só revisar notas ou responder discursivas não começava a preparação (o
--    calendário e a atividade partem dela). A primeira revisão de nota e a primeira discursiva
--    respondida do cargo em uso também contam, no dia de estudo (v_virada).

DROP VIEW v_consistencia;
DROP VIEW v_preparacao;

-- v_preparacao: migração 21, 26, 31, 53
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
    SELECT min(dia) FROM resumo_simulado_dia WHERE cargo = (SELECT cargo FROM v_escopo)
    UNION ALL
    SELECT min(date(r.revisada_em, (SELECT desvio FROM v_virada)))
    FROM nota_revisao AS r
    JOIN nota_item AS p ON p.nota = r.nota AND p.principal
    JOIN item_arvore AS t ON t.item = p.item AND t.cargo = (SELECT cargo FROM v_escopo)
    UNION ALL
    SELECT min(date(r.enviada_em, (SELECT desvio FROM v_virada)))
    FROM discursiva_resposta AS r
    JOIN discursiva_item AS p ON p.discursiva = r.discursiva AND p.principal
    JOIN item_arvore AS t ON t.item = p.item AND t.cargo = (SELECT cargo FROM v_escopo)
);

-- v_consistencia: migração 22, 26, 31, 49, 53
CREATE VIEW v_consistencia AS
WITH RECURSIVE
    -- Os limiares do cargo em uso (meta.consistencia.*: os padrões são os de antes, 3 h, 1 h 30 e
    -- a metade do plano).
    limiar (cheio, meio, plano) AS MATERIALIZED (
        SELECT (SELECT CAST(valor AS INTEGER) FROM v_personalizacao
                WHERE chave = 'meta.consistencia.segundos_cheio' AND alvo = ''),
               (SELECT CAST(valor AS INTEGER) FROM v_personalizacao
                WHERE chave = 'meta.consistencia.segundos_meio' AND alvo = ''),
               (SELECT CAST(valor AS INTEGER) FROM v_personalizacao
                WHERE chave = 'meta.consistencia.plano_meio' AND alvo = '')
    ),
    estudo AS MATERIALIZED (SELECT dia, segundos FROM v_tempo_estudo_dia),
    resposta AS (SELECT dia, respostas AS n FROM resumo_dia
                 WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0),
    marca AS (
        SELECT marcado_em AS dia, count(*) AS n
        FROM v_item
        WHERE topico AND marcado_em IS NOT NULL
        GROUP BY marcado_em
    ),
    revisa AS MATERIALIZED (
        SELECT DISTINCT date(r.revisada_em, (SELECT desvio FROM v_virada)) AS dia
        FROM nota_revisao AS r
        JOIN nota_item AS p ON p.nota = r.nota AND p.principal
        JOIN item_arvore AS t ON t.item = p.item AND t.cargo = (SELECT cargo FROM v_escopo)
    ),
    plano AS (
        SELECT dia, blocos, feitos, minutos FROM resumo_plano_dia
        WHERE cargo = (SELECT cargo FROM v_escopo)
    ),
    bat AS (
        SELECT dia, questoes, feitas, certas FROM resumo_plano_bateria_dia
        WHERE cargo = (SELECT cargo FROM v_escopo)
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
    nivel AS MATERIALIZED (
        SELECT *,
               CASE WHEN blocos_feitos = 0 AND segundos_estudo = 0 AND questoes_bateria_feitas = 0
                         AND respostas = 0
                         AND NOT EXISTS (SELECT 1 FROM revisa WHERE revisa.dia = base.data) THEN 0
                    WHEN blocos > 0 AND blocos_feitos >= blocos
                        THEN iif(segundos_estudo >= (SELECT cheio FROM limiar), 4, 3)
                    WHEN (blocos > 0 AND 100 * blocos_feitos >= (SELECT plano FROM limiar) * blocos)
                         OR segundos_estudo >= (SELECT meio FROM limiar) THEN 2
                    ELSE 1
               END AS nivel,
               blocos > 0 AND blocos_feitos >= blocos AS cumprido
        FROM base
    ),
    -- Os dias são contíguos: cada passo carrega as sequências e os totais do anterior.
    seq AS (
        SELECT n.*, n.nivel > 0 AS sequencia, n.nivel > 0 AS sequencia_atual,
               n.nivel > 0 AS melhor_sequencia, n.cumprido AS dias_cumpridos,
               n.blocos > 0 AS dias_planejados
        FROM nivel AS n WHERE n.data = (SELECT a FROM lim)
        UNION ALL
        SELECT n.*, iif(n.nivel > 0, s.sequencia + 1, 0),
               iif(n.nivel > 0, s.sequencia + 1, s.sequencia),
               max(s.melhor_sequencia, iif(n.nivel > 0, s.sequencia + 1, 0)),
               s.dias_cumpridos + n.cumprido, s.dias_planejados + (n.blocos > 0)
        FROM seq AS s JOIN nivel AS n ON n.data = date(s.data, '+1 day')
    )
SELECT * FROM seq;

PRAGMA user_version = 53;
