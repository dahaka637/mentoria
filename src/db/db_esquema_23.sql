-- db_esquema_23.sql — as questões do dia e do bloco em v_dia e v_bloco
-- (brain/API/banco-de-dados.md, "As visões e os indicadores").
--
-- `questoes_previstas` e `questoes_feitas` somavam a meta e o feito dos objetivos do bloco na
-- unidade `questoes`; a tela do Cronograma conta as questões das baterias do bloco (as primeiras
-- tentativas de cada uma, `v_bateria_primeira`). As duas visões passam a ter a definição da tela:
-- questões das baterias vivas do bloco e quantas já têm resposta. A meta manual de questões
-- continua em `crono_tarefa` (`unidade = 'questoes'`), à parte.

DROP VIEW v_dia;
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
        SELECT cb.data, cb.bloco, count(*) AS questoes, count(p.questao) AS feitas
        FROM crono_bloco_bateria AS cb
        JOIN bateria AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
        JOIN bateria_questao AS bq ON bq.bateria = cb.bateria
        LEFT JOIN v_bateria_primeira AS p ON p.bateria = bq.bateria AND p.questao = bq.questao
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
CREATE VIEW v_dia AS
WITH
    foco_dia AS (
        SELECT date(inicio, (SELECT desvio FROM v_virada)) AS data, sum(segundos) AS segundos
        FROM sessao_foco
        GROUP BY 1
    ),
    versao AS (
        SELECT v.data, p.importado_em AS desde, s.importado_em AS ate, v.conteudo
        FROM crono_dia_versao AS v
        JOIN crono_plano AS p ON p.id = v.plano
        JOIN crono_plano AS s ON s.id = v.substituida_por
        UNION ALL
        SELECT data, importado_em, NULL, json
        FROM v_crono_dia_json
    ),
    inicio AS (
        SELECT data, conteudo
        FROM (
            SELECT data, conteudo,
                   row_number() OVER (PARTITION BY data ORDER BY em_vigor DESC, desde) AS n
            FROM (
                SELECT data, desde, conteudo, comeco,
                       desde < comeco AND (ate IS NULL OR ate >= comeco) AS em_vigor
                FROM (
                    SELECT *, datetime(data, '+' || (SELECT vira_as FROM v_virada)) AS comeco
                    FROM versao
                )
            )
            WHERE em_vigor OR desde >= comeco
        )
        WHERE n = 1
    ),
    ini AS (
        SELECT i.data, count(e.value) AS blocos, coalesce(sum(e.value ->> '$.minutos'), 0) AS minutos
        FROM inicio AS i
        LEFT JOIN json_each(i.conteudo, '$.blocos') AS e ON (e.value ->> '$.adicional') IS NOT 1
        GROUP BY i.data
    )
SELECT d.data, substr('domsegterquaquisexsáb', 1 + 3 * strftime('%w', d.data), 3) AS dia_semana,
       d.titulo, p.chave AS plano, p.autor,
       count(b.bloco) FILTER (WHERE NOT b.adicional) AS blocos,
       count(b.concluido_em) FILTER (WHERE NOT b.adicional) AS blocos_feitos,
       coalesce(sum(b.minutos) FILTER (WHERE NOT b.adicional), 0) AS minutos_previstos,
       coalesce(sum(b.tarefas) FILTER (WHERE NOT b.adicional), 0) AS tarefas,
       coalesce(sum(b.tarefas_feitas) FILTER (WHERE NOT b.adicional), 0) AS tarefas_feitas,
       coalesce(sum(b.questoes_previstas) FILTER (WHERE NOT b.adicional), 0) AS questoes_previstas,
       coalesce(sum(b.questoes_feitas) FILTER (WHERE NOT b.adicional), 0) AS questoes_feitas,
       coalesce(sum(b.segundos_foco), 0) / 60 AS minutos_foco_blocos,
       coalesce(fd.segundos, 0) / 60 AS minutos_foco_dia,
       count(b.bloco) FILTER (WHERE b.adicional) AS adicionais,
       count(b.concluido_em) FILTER (WHERE b.adicional) AS adicionais_feitos,
       coalesce(sum(b.minutos) FILTER (WHERE b.adicional), 0) AS minutos_adicionais,
       ini.blocos AS blocos_inicio, ini.minutos AS minutos_inicio
FROM crono_dia AS d
JOIN crono_plano AS p ON p.id = d.plano
LEFT JOIN v_bloco AS b ON b.data = d.data
LEFT JOIN foco_dia AS fd ON fd.data = d.data
LEFT JOIN ini ON ini.data = d.data
GROUP BY d.data;

PRAGMA user_version = 23;
