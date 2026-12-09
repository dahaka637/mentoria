-- agente_realocar_relatorio.sql — a conferência de uma realocação do cronograma
-- (agente_realocar.c), rodada depois da importação e ainda na transação dela (gravada no fim, ou
-- desfeita com --simular): o plano como ficou. Só informa, como o conferir. Devolve uma linha com um
-- objeto: os dias reescritos (os minutos de agora e os de antes, e os blocos com a origem de cada um),
-- os que ficaram vagos (viraram folga), os que nasceram (não tinham plano), o fim do plano antes e
-- depois, a etapa do primeiro dia reescrito, as chaves trocadas, os atrasados sem decisão e os avisos:
--   carga: um dia que passou mais de 10% dos minutos que tinha, ou uma folga que ganhou blocos;
--   etapa: dias novos depois do fim da etapa (o plano de etapas da Evolução);
--   revisao_antes: uma revisão de um dia reescrito sem o estudo do tópico antes dela, e com ele
--     depois (ou no mesmo dia);
--   revisao_longe: a primeira revisão de um estudo mais de 3 dias depois dele (o método pede de 1 a
--     3: brain/metodologias/05-referencias.md §3), com o estudo ou ela num dia reescrito;
--   nota: um dia que mudou e tem título ou nota, que ficam com a data (a véspera, a volta ao
--     trabalho): o agente confere se ainda valem;
--   chave, principal: o bloco que chegou com a chave trocada; o que deixou de ser o principal;
--   atrasados: os blocos atrasados de dias que passaram que ainda esperam uma decisão.
-- ?1: o relatório parcial (agente_realocar.sql, "relatorio"); ?2: o instante.
WITH
ag AS MATERIALIZED (SELECT date(?2, (SELECT desvio FROM v_virada)) AS hoje, json(?1) AS r),
rd AS MATERIALIZED (
    SELECT d.value ->> '$.data' AS data, d.value ->> '$.antes' AS antes,
           d.value -> '$.blocos' AS blocos, d.value ->> '$.mudou' AS mudou
    FROM ag, json_each(ag.r, '$.dias') AS d
),
dep AS MATERIALIZED (
    SELECT rd.data, rd.antes, rd.blocos,
           coalesce((SELECT sum(b.minutos) FROM crono_bloco AS b
                     WHERE b.data = rd.data AND NOT b.adicional), 0) AS minutos,
           (SELECT count(*) FROM crono_bloco AS b WHERE b.data = rd.data) AS n
    FROM rd
),
et AS MATERIALIZED (
    SELECT e.etapa, e.fim FROM v_etapa_plano AS e
    WHERE (SELECT min(data) FROM rd) BETWEEN e.inicio AND e.fim
    ORDER BY e.ordem LIMIT 1
),
-- O estudo (teoria, leitura) e a revisão que contam, com os itens do edital, de 90 dias antes do
-- primeiro dia reescrito a 90 depois do último: de hoje em diante, os do plano; de um dia que passou,
-- os concluídos. `data` é o dia em que contam (o da conclusão, no concluído; o do plano, no resto),
-- `plano` o dia do bloco. O bloco retomado noutro dia conta pelo novo; o descartado não conta.
bt AS MATERIALIZED (
    SELECT iif(f.concluido_em IS NULL, b.data,
               date(f.concluido_em, (SELECT desvio FROM v_virada))) AS data,
           b.data AS plano, b.chave, b.tipo, i.item
    FROM crono_bloco AS b
    JOIN crono_bloco_item AS i ON i.data = b.data AND i.bloco = b.chave
    LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave, ag
    WHERE b.data BETWEEN (SELECT date(min(data), '-90 days') FROM rd)
                     AND (SELECT date(max(data), '+90 days') FROM rd)
      AND NOT b.adicional AND b.tipo IN ('teoria', 'leitura', 'revisao')
      AND NOT EXISTS (SELECT 1 FROM crono_bloco_origem AS o
                      WHERE o.origem_data = b.data AND o.origem_bloco = b.chave)
      AND NOT EXISTS (SELECT 1 FROM crono_bloco_descarte AS x
                      WHERE x.data = b.data AND x.bloco = b.chave)
      AND (b.data >= ag.hoje OR f.concluido_em IS NOT NULL)
),
est AS MATERIALIZED (SELECT * FROM bt WHERE tipo <> 'revisao'),
rev AS MATERIALIZED (SELECT * FROM bt WHERE tipo = 'revisao'),
-- Cada estudo com cada revisão do mesmo item, ou de um item acima ou abaixo dele (o assunto revisado
-- cobre os tópicos dele), pela árvore do edital.
par AS MATERIALIZED (
    SELECT e.data AS edata, e.plano AS eplano, e.chave AS echave,
           r.data AS rdata, r.plano AS rplano, r.chave AS rchave, r.item AS ritem
    FROM est AS e
    JOIN item_ancestral AS a ON a.item = e.item
    JOIN rev AS r ON r.item = a.ancestral
    UNION
    SELECT e.data, e.plano, e.chave, r.data, r.plano, r.chave, r.item
    FROM rev AS r
    JOIN item_ancestral AS a ON a.item = r.item
    JOIN est AS e ON e.item = a.ancestral
),
-- A revisão de um dia reescrito com um item sem estudo antes dela, mas com estudo depois (ou no
-- mesmo dia): o primeiro desses estudos.
rvi AS (
    SELECT rplano, rchave, ritem, max(edata < rdata) AS antes,
           min(iif(edata >= rdata, edata || ' ' || eplano || '/' || echave, NULL)) AS depois
    FROM par
    WHERE rplano IN (SELECT data FROM rd)
    GROUP BY rplano, rchave, ritem
),
rva AS (
    SELECT rplano AS plano, rchave AS chave, substr(min(depois), 12) AS estudo FROM rvi
    WHERE NOT antes AND depois IS NOT NULL
    GROUP BY rplano, rchave
),
-- A primeira revisão depois de cada estudo, e quantos dias depois dele.
ev AS (
    SELECT edata AS data, eplano AS plano, echave AS chave, min(rdata) AS primeira, rplano
    FROM par
    WHERE rdata > edata
    GROUP BY eplano, echave
),
eva AS (
    SELECT data, plano, chave, primeira, rplano,
           CAST(julianday(primeira) - julianday(data) AS INTEGER) AS dias
    FROM ev
    WHERE julianday(primeira) - julianday(data) > 3
      AND (plano IN (SELECT data FROM rd) OR rplano IN (SELECT data FROM rd))
),
-- Os atrasados sem decisão: os candidatos pelas tabelas (de um dia que passou, sem conclusão, sem
-- retomada e sem descarte), e a situação de v_bloco só para eles (o que espera a correção ou o
-- agente não é atraso).
atr AS MATERIALIZED (
    SELECT v.data, v.bloco, v.minutos FROM v_bloco AS v
    WHERE (v.data, v.bloco) IN (
              SELECT b.data, b.chave FROM crono_bloco AS b, ag
              WHERE b.data < ag.hoje AND NOT b.adicional
                AND NOT EXISTS (SELECT 1 FROM crono_bloco_feito AS f
                                WHERE f.data = b.data AND f.bloco = b.chave)
                AND NOT EXISTS (SELECT 1 FROM crono_bloco_origem AS o
                                WHERE o.origem_data = b.data AND o.origem_bloco = b.chave)
                AND NOT EXISTS (SELECT 1 FROM crono_bloco_descarte AS x
                                WHERE x.data = b.data AND x.bloco = b.chave))
      AND v.situacao = 'atrasado'
),
aviso (ordem, tipo, data, mensagem) AS (
    SELECT d.data, 'carga', d.data, printf('%s fica com %d min; tinha %d', d.data, d.minutos,
                                           d.antes)
    FROM dep AS d WHERE d.antes > 0 AND d.minutos * 10 > d.antes * 11

    UNION ALL
    SELECT d.data, 'carga', d.data, printf('%s era folga e ficou com %d min', d.data, d.minutos)
    FROM dep AS d WHERE d.antes = 0 AND d.minutos > 0

    UNION ALL
    SELECT min(d.data), 'etapa', NULL,
           printf('o plano passa do fim da etapa "%s" (%s): %d dia(s) que não tinham plano, até %s',
                  et.etapa, et.fim, count(*), max(d.data))
    FROM dep AS d, et WHERE d.antes IS NULL AND d.n > 0 AND d.data > et.fim
    HAVING count(*) > 0

    UNION ALL
    SELECT d.data, 'nota', d.data,
           printf('%s mudou, e %s do dia ficou com a data: confira se ainda vale', d.data,
                  CASE WHEN c.titulo IS NOT NULL AND c.nota IS NOT NULL
                           THEN printf('o texto ("%s" e a nota)', c.titulo)
                       WHEN c.titulo IS NOT NULL THEN printf('o título ("%s")', c.titulo)
                       ELSE 'a nota' END)
    FROM rd AS d JOIN crono_dia AS c ON c.data = d.data
    WHERE d.mudou AND (c.titulo IS NOT NULL OR c.nota IS NOT NULL)

    UNION ALL
    SELECT plano, 'revisao_antes', plano,
           printf('a revisão %s/%s vem sem o estudo do tópico antes dela (ele está em %s)', plano,
                  chave, estudo)
    FROM rva

    UNION ALL
    SELECT plano, 'revisao_longe', plano,
           iif(data = plano,
               printf('a primeira revisão do estudo %s/%s só vem em %s, %d dias depois', plano,
                      chave, rplano, dias),
               printf('a primeira revisão do estudo %s/%s, feito em %s, só vem em %s, %d dias '
                      || 'depois', plano, chave, data, rplano, dias))
    FROM eva

    UNION ALL
    SELECT r.value ->> '$.data', 'chave', r.value ->> '$.data',
           printf('%s chegou a %s como "%s": o dia já tinha um bloco "%s"',
                  iif(json_type(r.value, '$.de') = 'array',
                      'a junção de ' || (SELECT group_concat(j.value, ' e ')
                                         FROM json_each(r.value, '$.de') AS j),
                      r.value ->> '$.de'),
                  r.value ->> '$.data', r.value ->> '$.chave', r.value ->> '$.era')
    FROM ag, json_each(ag.r, '$.renomeados') AS r

    UNION ALL
    SELECT p.value ->> '$.data', 'principal', p.value ->> '$.data',
           printf('%s/%s deixou de ser o principal: o dia já tinha um', p.value ->> '$.data',
                  p.value ->> '$.chave')
    FROM ag, json_each(ag.r, '$.sem_principal') AS p

    UNION ALL
    SELECT '9999', 'atrasados', NULL,
           printf('%d bloco(s) atrasado(s) ainda sem decisão, de %s a %s: retome-os (a referência '
                  || 'num dia de hoje em diante) ou descarte-os, com o motivo', count(*),
                  min(data), max(data))
    FROM atr HAVING count(*) > 0
)
SELECT json_object(
    'dias', json((SELECT json_group_array(json_object('data', d.data, 'minutos', d.minutos,
                                                      'antes', d.antes, 'blocos', json(d.blocos))
                                          ORDER BY d.data)
                  FROM dep AS d)),
    'vagos', json((SELECT json_group_array(d.data ORDER BY d.data) FROM dep AS d
                   WHERE d.n = 0 AND d.antes > 0)),
    'novos', json((SELECT json_group_array(d.data ORDER BY d.data) FROM dep AS d
                   WHERE d.antes IS NULL AND d.n > 0)),
    'fim', json_object('antes', ag.r ->> '$.fim_antes',
                       'depois', (SELECT max(data) FROM crono_bloco)),
    'etapa', json((SELECT json_object('etapa', et.etapa, 'fim', et.fim) FROM et)),
    'renomeados', json(coalesce(ag.r -> '$.renomeados', '[]')),
    'atrasados', json_object(
        'blocos', (SELECT count(*) FROM atr),
        'minutos', (SELECT coalesce(sum(minutos), 0) FROM atr),
        'lista', json((SELECT json_group_array(a.data || '/' || a.bloco ORDER BY a.data, a.bloco)
                       FROM (SELECT * FROM atr ORDER BY data, bloco LIMIT 30) AS a))),
    'avisos', json((SELECT json_group_array(json_patch('{}', json_object(
                                                'tipo', a.tipo, 'data', a.data,
                                                'mensagem', a.mensagem))
                                            ORDER BY a.ordem, a.tipo)
                    FROM aviso AS a)))
FROM ag
