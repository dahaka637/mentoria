-- agente_deslocar.sql — a fila do plano anda (cronograma deslocar; agente_realocar.c,
-- brain/API/operacoes.md): a realocação que leva o conteúdo de cada dia de estudo a partir de --de
-- para os dias de estudo a partir de --para, na mesma ordem, e que agente_realocar.sql transforma
-- nos dias inteiros. Nada grava aqui. Devolve uma linha com um objeto:
--   erros: as falhas (caminho, codigo, mensagem); com alguma, nada se grava;
--   realocacao: a entrada de agente_realocar.sql;
--   mapa: cada dia que levou blocos e para onde (de, para);
--   mantidos: os blocos que --manter segurou entre o primeiro dia reescrito e o último destino.
-- ?1: --de; ?2: --para; ?3: --manter (a lista separada por vírgulas; "nada" não segura nada); ?4: o
-- instante (de que sai "hoje", pela virada); ?5: a nota do plano (ou nulo).
--
-- O que anda: de hoje em diante, todo bloco sem progresso (concluído, tarefa feita ou sessão de foco)
-- que --manter não segura; de um dia que passou, só o bloco atrasado (sem as atividades adicionais),
-- que agente_realocar.sql retoma num bloco novo com a origem. --manter segura tipos de bloco (o padrão,
-- na operação: simulado, correcao e outro, o que tem data certa), dias inteiros (AAAA-MM-DD: o dia
-- fica como está e não recebe nada) e blocos (AAAA-MM-DD/chave).
-- Os dias que levam blocos (as fontes, de --de em diante) vão, em ordem, para os destinos, que são,
-- de --para em diante, os dias que também são fonte e os dias sem plano (um buraco, ou depois do fim
-- do plano). A folga, o dia sem nada que ande e o dia segurado não entram na conta: ficam como estão.
-- Num destino, os blocos que ficam vêm antes dos que chegam, e o dia de hoje em diante que perde tudo
-- e não recebe nada vira folga. O título e a nota de cada dia ficam com a data (a véspera, a volta ao
-- trabalho): a conferência avisa do dia com nota que mudou.
WITH
ag AS MATERIALIZED (
    SELECT date(?4, (SELECT desvio FROM v_virada)) AS hoje, ?1 AS de, ?2 AS para,
           '["' || replace(replace(coalesce(?3, ''), ' ', ''), ',', '","') || '"]' AS lista
),
mt AS MATERIALIZED (
    SELECT m.value AS v
    FROM ag, json_each(iif(json_valid(ag.lista), ag.lista, '[]')) AS m
    WHERE m.value NOT IN ('', 'nada')
),
mtipo AS MATERIALIZED (SELECT v FROM mt WHERE v IN (SELECT chave FROM crono_tipo)),
mdata AS MATERIALIZED (
    SELECT v FROM mt
    WHERE v GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]' AND date(v) IS v
),
mref AS MATERIALIZED (
    SELECT v FROM mt
    WHERE v GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]/?*'
      AND date(substr(v, 1, 10)) IS substr(v, 1, 10)
),
-- Os blocos de --de em diante, com o que decide se andam.
b AS MATERIALIZED (
    SELECT cb.data, cb.chave, cb.ordem, cb.adicional, cb.data < ag.hoje AS passado,
           (cb.tipo IN (SELECT v FROM mtipo) OR cb.data IN (SELECT v FROM mdata)
            OR cb.data || '/' || cb.chave IN (SELECT v FROM mref)) AS mantido,
           (EXISTS (SELECT 1 FROM crono_bloco_feito AS f
                    WHERE f.data = cb.data AND f.bloco = cb.chave)
            OR EXISTS (SELECT 1 FROM crono_tarefa_feito AS f
                       WHERE f.data = cb.data AND f.bloco = cb.chave)
            OR EXISTS (SELECT 1 FROM sessao_foco AS f
                       WHERE f.bloco_data = cb.data AND f.bloco = cb.chave)) AS progresso
    FROM crono_bloco AS cb, ag
    WHERE cb.data >= ag.de
),
anda AS MATERIALIZED (
    SELECT b.* FROM b
    WHERE NOT b.mantido
      AND iif(b.passado,
              NOT b.adicional AND EXISTS (SELECT 1 FROM v_bloco AS v
                                          WHERE v.data = b.data AND v.bloco = b.chave
                                            AND v.situacao = 'atrasado'),
              NOT b.progresso)
),
fonte AS MATERIALIZED (
    SELECT data, row_number() OVER (ORDER BY data) AS k FROM (SELECT DISTINCT data FROM anda)
),
cal (d) AS (
    SELECT para FROM ag
    UNION ALL
    SELECT date(cal.d, '+1 day') FROM cal, ag WHERE cal.d < date(ag.para, '+1000 days')
),
alvo AS MATERIALIZED (
    SELECT d AS data, row_number() OVER (ORDER BY d) AS k
    FROM cal
    WHERE d NOT IN (SELECT v FROM mdata)
      AND (d IN (SELECT data FROM fonte)
           OR NOT EXISTS (SELECT 1 FROM crono_dia AS c WHERE c.data = cal.d))
),
mapa AS MATERIALIZED (
    SELECT f.data AS de, a.data AS para FROM fonte AS f JOIN alvo AS a ON a.k = f.k
),
-- Os dias reescritos: as fontes de hoje em diante e os destinos.
dias AS MATERIALIZED (
    SELECT f.data FROM fonte AS f, ag WHERE f.data >= ag.hoje
    UNION
    SELECT para FROM mapa
),
-- Os blocos de cada dia reescrito: os que ficam nele, na ordem dele, e os que chegam da fonte, na
-- ordem dela.
dbl AS (
    SELECT x.data, 0 AS grupo, cb.ordem, x.data || '/' || cb.chave AS ref
    FROM dias AS x JOIN crono_bloco AS cb ON cb.data = x.data
    WHERE NOT EXISTS (SELECT 1 FROM anda AS a WHERE a.data = cb.data AND a.chave = cb.chave)
    UNION ALL
    SELECT m.para, 1, a.ordem, a.data || '/' || a.chave
    FROM mapa AS m JOIN anda AS a ON a.data = m.de
),
sdias AS (
    SELECT x.data,
           json_object(
               'data', x.data,
               'blocos', json((SELECT json_group_array(d.ref ORDER BY d.grupo, d.ordem)
                               FROM dbl AS d WHERE d.data = x.data))) AS j
    FROM dias AS x
),
erro (caminho, codigo, mensagem) AS (
    SELECT 'para', 'regra', printf('o destino é hoje (%s) ou um dia depois', ag.hoje)
    FROM ag WHERE ag.para < ag.hoje

    UNION ALL
    SELECT 'para', 'regra', 'nada a deslocar: --de e --para são o mesmo dia'
    FROM ag WHERE ag.de = ag.para

    UNION ALL
    SELECT 'manter', 'formato', '--manter é uma lista separada por vírgulas'
    FROM ag WHERE NOT json_valid(ag.lista)

    UNION ALL
    SELECT 'manter', 'formato',
           printf('--manter: "%s" não é um tipo de bloco (%s), um dia AAAA-MM-DD nem um bloco '
                  || 'AAAA-MM-DD/chave', mt.v,
                  (SELECT group_concat(chave, ', ' ORDER BY ordem) FROM crono_tipo))
    FROM mt
    WHERE mt.v NOT IN (SELECT v FROM mtipo) AND mt.v NOT IN (SELECT v FROM mdata)
      AND mt.v NOT IN (SELECT v FROM mref)

    UNION ALL
    SELECT 'de', 'regra',
           printf('nada a deslocar de %s em diante: o concluído, o que tem progresso e o que '
                  || '--manter segura ficam, e de um dia que passou só anda o atrasado', ag.de)
    FROM ag
    WHERE ag.para >= ag.hoje AND ag.de <> ag.para AND NOT EXISTS (SELECT 1 FROM fonte)

    UNION ALL
    SELECT 'para', 'regra',
           printf('nada muda: de %s em diante não há dia sem plano para receber a fila (a folga não '
                  || 'recebe nada; para puxar a fila, o dia que fica livre precisa estar sem plano)',
                  ag.para)
    FROM ag
    WHERE EXISTS (SELECT 1 FROM mapa) AND NOT EXISTS (SELECT 1 FROM mapa WHERE de <> para)

    UNION ALL
    SELECT 'para', 'regra', 'o deslocamento passaria de 1000 dias depois de --para'
    FROM ag WHERE (SELECT count(*) FROM alvo) < (SELECT count(*) FROM fonte)
)
SELECT json_object(
    'erros', json((SELECT json_group_array(json_object('caminho', caminho, 'codigo', codigo,
                                                       'mensagem', mensagem))
                   FROM erro)),
    'realocacao', iif(?5 IS NULL, json_object('dias', json(s.dias)),
                      json_object('nota', ?5, 'dias', json(s.dias))),
    'mapa', json((SELECT json_group_array(json_object('de', de, 'para', para) ORDER BY de)
                  FROM mapa)),
    'mantidos', json((SELECT json_group_array(b.data || '/' || b.chave ORDER BY b.data, b.ordem)
                      FROM b
                      WHERE b.mantido AND b.data >= ag.hoje
                        AND b.data <= coalesce((SELECT max(para) FROM mapa), ag.hoje))))
FROM ag, (SELECT json_group_array(json(j) ORDER BY data) AS dias FROM sdias) AS s
