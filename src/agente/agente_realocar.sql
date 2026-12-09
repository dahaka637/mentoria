-- agente_realocar.sql — a realocação do cronograma (cronograma realocar, cronograma deslocar e o
-- bloco mover de um bloco atrasado; agente_realocar.c, brain/API/operacoes.md): da realocação, que
-- diz quais blocos do plano vão em cada dia pela referência "AAAA-MM-DD/chave", o documento de
-- cronograma com os dias reescritos inteiros, que a importação de sempre confere e grava. Nada grava
-- aqui. Devolve uma linha com um objeto:
--   erros: as falhas da realocação (caminho, codigo, mensagem), até 51, na ordem dela; com alguma,
--          nada se grava;
--   documento: o arquivo "concurseiro-cronograma" com os dias reescritos e os descartes;
--   relatorio: o que a conferência depois da gravação usa (agente_realocar_relatorio.sql).
-- ?1: a realocação (texto JSON); ?2: o instante (AAAA-MM-DD HH:MM:SS), de que sai "hoje" pela
-- virada (v_virada), como na importação; ?3: o autor.
--
-- As regras (as mesmas de brain/API/conteudo/plano.md, "Replanejar e realocar"):
--   - um dia citado em "dias" é reescrito inteiro, com os blocos na ordem dada; os blocos dele que
--     não podem sair (com progresso, ou descartados na mesma realocação) ficam, na frente, mesmo sem
--     ser citados;
--   - a referência a um bloco de hoje em diante o move: o dia de onde ele sai é reescrito sem ele
--     (sem nenhum bloco, vira folga). A referência a um bloco atrasado de um dia que passou o retoma:
--     o passado é registro, e vai um bloco igual com a origem apontando o atrasado;
--   - {"de": ref, campos...} troca campos do bloco citado (json_patch: null tira o campo);
--     {"juntar": [ref, ref...], campos...} junta blocos num só: o primeiro é a base, os minutos
--     somam e as listas (edital, partes, materiais, baterias, discursivas, objetivo, origem e
--     tarefas) se unem na ordem; um objeto sem "de" nem "juntar" é um bloco novo, como no arquivo;
--   - "remover" tira do plano blocos de hoje em diante; "descartar" (como no arquivo de cronograma)
--     registra a decisão de não fazer um bloco de hoje ou de um dia que passou;
--   - nenhum bloco de um dia citado fica sem lugar, e cada bloco vai para um lugar só;
--   - a chave que chega a um dia que já tem outra igual ganha "-2" (ou "-3"...); dois blocos
--     principais num dia: fica o primeiro. O relatório conta os dois casos.
WITH
ag AS MATERIALIZED (
    SELECT date(?2, (SELECT desvio FROM v_virada)) AS hoje,
           CASE WHEN json_valid(?1) THEN CASE WHEN json_type(?1) = 'object' THEN json(?1) END END
               AS j
),
-- Os dias da realocação; `v` é nulo no elemento que não é objeto.
sdia AS MATERIALIZED (
    SELECT d.key AS di, 'dias[' || d.key || ']' AS caminho, printf('d%05d', d.key) AS ordem,
           CASE WHEN d.type = 'object' THEN d.value END AS v,
           CASE WHEN d.type = 'object' THEN d.value ->> '$.data' END AS data
    FROM ag, json_each(ag.j, '$.dias') AS d
    WHERE json_type(ag.j, '$.dias') = 'array'
),
-- Os blocos de cada dia: a referência (texto), o bloco citado com campos trocados ("de"), a junção
-- ("juntar") ou o bloco novo (o resto dos objetos).
sent AS MATERIALIZED (
    SELECT sd.data, sd.di, e.key AS ei, sd.caminho || '.blocos[' || e.key || ']' AS caminho,
           printf('%s.%05d', sd.ordem, e.key) AS ordem,
           CASE WHEN e.type IN ('text', 'object') THEN e.value END AS v,
           CASE WHEN e.type = 'text' THEN 'ref'
                WHEN e.type <> 'object' THEN NULL
                WHEN json_type(e.value, '$.de') IS NOT NULL THEN 'de'
                WHEN json_type(e.value, '$.juntar') IS NOT NULL THEN 'juntar'
                ELSE 'novo'
           END AS kind
    FROM sdia AS sd, json_each(sd.v, '$.blocos') AS e
    WHERE json_type(sd.v, '$.blocos') = 'array'
),
-- Cada referência da realocação: onde ela está, o que faz e para onde leva o bloco (`destino`, nulo
-- em "remover"). ji é a posição dentro de "juntar" (-1 fora dele).
uso AS (
    SELECT data AS destino, di, ei, -1 AS ji, kind, v AS ref, caminho, ordem
    FROM sent WHERE kind = 'ref'
    UNION ALL
    SELECT data, di, ei, -1, kind, v ->> '$.de', caminho || '.de', ordem
    FROM sent WHERE kind = 'de'
    UNION ALL
    SELECT s.data, s.di, s.ei, j.key, 'juntar', CASE WHEN j.type = 'text' THEN j.value END,
           s.caminho || '.juntar[' || j.key || ']', printf('%s.%05d', s.ordem, j.key)
    FROM sent AS s, json_each(s.v, '$.juntar') AS j
    WHERE s.kind = 'juntar' AND json_type(s.v, '$.juntar') = 'array'
    UNION ALL
    SELECT NULL, 1000000, r.key, -1, 'remover', CASE WHEN r.type = 'text' THEN r.value END,
           'remover[' || r.key || ']', printf('r%05d', r.key)
    FROM ag, json_each(ag.j, '$.remover') AS r
    WHERE json_type(ag.j, '$.remover') = 'array'
),
ref AS MATERIALIZED (
    SELECT u.*,
           coalesce(typeof(u.ref) = 'text'
                        AND u.ref GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]/?*'
                        AND date(substr(u.ref, 1, 10)) IS substr(u.ref, 1, 10),
                    0) AS forma,
           substr(u.ref, 1, 10) AS rdata, substr(u.ref, 12) AS rchave,
           row_number() OVER (PARTITION BY u.ref ORDER BY u.di, u.ei, u.ji) AS n
    FROM uso AS u
),
-- Os descartes da realocação (a importação confere o resto deles).
dsc AS (
    SELECT d.value ->> '$.data' AS data, d.value ->> '$.bloco' AS bloco
    FROM ag, json_each(ag.j, '$.descartar') AS d
    WHERE json_type(ag.j, '$.descartar') = 'array' AND d.type = 'object'
),
-- As datas que a realocação toca: os dias citados e os dias dos blocos citados.
datas AS MATERIALIZED (
    SELECT data FROM sdia WHERE data IS NOT NULL
    UNION
    SELECT rdata FROM ref WHERE forma
),
-- Esses dias como estão no banco, no formato do arquivo, e os blocos deles, cada um com o progresso
-- que a importação protege (concluído, tarefa feita ou sessão de foco).
odia AS MATERIALIZED (
    SELECT dj.data, dj.json FROM v_crono_dia_json AS dj WHERE dj.data IN (SELECT data FROM datas)
),
blk AS MATERIALIZED (
    SELECT o.data, j.value ->> '$.chave' AS chave, j.key AS pos, j.value AS json,
           coalesce(j.value ->> '$.adicional', 0) AS adicional,
           (EXISTS (SELECT 1 FROM crono_bloco_feito AS f
                    WHERE f.data = o.data AND f.bloco = j.value ->> '$.chave')
            OR EXISTS (SELECT 1 FROM crono_tarefa_feito AS f
                       WHERE f.data = o.data AND f.bloco = j.value ->> '$.chave')
            OR EXISTS (SELECT 1 FROM sessao_foco AS f
                       WHERE f.bloco_data = o.data AND f.bloco = j.value ->> '$.chave'))
               AS progresso
    FROM odia AS o, json_each(o.json, '$.blocos') AS j
),
-- A situação dos blocos citados de dias que passaram (só o atrasado se retoma).
sit AS MATERIALIZED (
    SELECT v.data, v.bloco AS chave, v.situacao, v.destino
    FROM v_bloco AS v
    WHERE (v.data, v.bloco) IN (SELECT r.rdata, r.rchave FROM ref AS r, ag
                                WHERE r.forma AND r.rdata < ag.hoje)
),
erro (ordem, caminho, codigo, mensagem) AS (
    SELECT '0', '', 'formato',
           'a realocação é um objeto JSON com "dias", "remover" ou "descartar" (e a "nota")'
    FROM ag WHERE ag.j IS NULL

    UNION ALL
    SELECT '0', 'formato', 'formato',
           printf('isto é um arquivo "%s": grave-o com importar (ou dia definir); a realocação não '
                  || 'tem "formato"', ag.j ->> '$.formato')
    FROM ag WHERE json_type(ag.j, '$.formato') IS NOT NULL

    UNION ALL
    SELECT '1', k.key, 'campo',
           printf('campo desconhecido "%s": a realocação tem "dias", "remover", "descartar" e '
                  || '"nota"', k.key)
    FROM ag, json_each(ag.j) AS k
    WHERE k.key NOT IN ('dias', 'remover', 'descartar', 'nota', 'formato')

    UNION ALL
    SELECT '1', k.key, 'formato', printf('"%s" é uma lista', k.key)
    FROM ag, json_each(ag.j) AS k
    WHERE k.key IN ('dias', 'remover', 'descartar') AND k.type <> 'array'

    UNION ALL
    SELECT '1', 'nota', 'formato', '"nota" é um texto (o porquê da realocação, até 2000 caracteres)'
    FROM ag WHERE json_type(ag.j, '$.nota') NOT IN ('text', 'null')

    UNION ALL
    SELECT '2', '', 'formato', 'nada a realocar: dê "dias", "remover" ou "descartar"'
    FROM ag
    WHERE ag.j IS NOT NULL
      AND coalesce(json_array_length(ag.j, '$.dias'), 0)
              + coalesce(json_array_length(ag.j, '$.remover'), 0)
              + coalesce(json_array_length(ag.j, '$.descartar'), 0) = 0

    UNION ALL
    SELECT ordem, caminho, 'formato', 'cada dia é um objeto com "data" e "blocos"'
    FROM sdia WHERE v IS NULL

    UNION ALL
    SELECT ordem, caminho || '.data', 'formato', 'a data do dia é AAAA-MM-DD'
    FROM sdia WHERE v IS NOT NULL AND (typeof(data) <> 'text' OR date(data) IS NOT data)

    UNION ALL
    SELECT sd.ordem, sd.caminho || '.data', 'passado',
           printf('o dia %s já passou e o plano dele fica como registro: um bloco atrasado dele vai '
                  || 'para hoje ou depois pela referência', sd.data)
    FROM sdia AS sd, ag WHERE sd.data < ag.hoje

    UNION ALL
    SELECT a.ordem, a.caminho || '.data', 'regra', printf('o dia %s aparece duas vezes', a.data)
    FROM sdia AS a WHERE EXISTS (SELECT 1 FROM sdia AS b WHERE b.data = a.data AND b.di < a.di)

    UNION ALL
    SELECT ordem, caminho || '.blocos', 'formato',
           '"blocos" é a lista dos blocos do dia, na ordem (vazia: folga)'
    FROM sdia WHERE v IS NOT NULL AND json_type(v, '$.blocos') IS NOT 'array'

    UNION ALL
    SELECT sd.ordem, sd.caminho || '.' || k.key, 'campo',
           printf('campo desconhecido "%s": o dia tem "data", "titulo", "nota" e "blocos"', k.key)
    FROM sdia AS sd, json_each(sd.v) AS k
    WHERE k.key NOT IN ('data', 'titulo', 'nota', 'blocos')

    UNION ALL
    SELECT ordem, caminho, 'formato',
           'um bloco é a referência "AAAA-MM-DD/chave" de um bloco do plano ou um objeto: com "de" '
               || '(o bloco citado, com campos trocados), com "juntar" ou um bloco novo'
    FROM sent WHERE kind IS NULL

    UNION ALL
    SELECT ordem, caminho || '.juntar', 'formato',
           '"juntar" é a lista das referências dos blocos que viram um só (duas ou mais)'
    FROM sent
    WHERE kind = 'juntar'
      AND (json_type(v, '$.juntar') IS NOT 'array' OR json_array_length(v, '$.juntar') < 2)

    UNION ALL
    SELECT ordem, caminho, 'formato', 'use "de" ou "juntar", não os dois'
    FROM sent WHERE kind = 'de' AND json_type(v, '$.juntar') IS NOT NULL

    UNION ALL
    SELECT ordem, caminho, 'formato',
           iif(typeof(ref) = 'text',
               printf('"%s" não é uma referência "AAAA-MM-DD/chave"', ref),
               'a referência é um texto "AAAA-MM-DD/chave"')
    FROM ref WHERE NOT forma

    UNION ALL
    SELECT r.ordem, r.caminho, 'referencia',
           printf('"%s" não é um bloco do plano (veja: dia %s)', r.ref, r.rdata)
    FROM ref AS r
    WHERE r.forma AND NOT EXISTS (SELECT 1 FROM blk AS b WHERE b.data = r.rdata
                                                         AND b.chave = r.rchave)

    UNION ALL
    SELECT ordem, caminho, 'regra',
           printf('"%s" aparece mais de uma vez: cada bloco vai para um lugar só', ref)
    FROM ref WHERE forma AND n > 1

    UNION ALL
    SELECT r.ordem, r.caminho, 'regra',
           CASE s.situacao
               WHEN 'concluido' THEN printf('"%s" já foi feito', r.ref)
               WHEN 'replanejado' THEN printf('"%s" já foi retomado em %s', r.ref, s.destino)
               WHEN 'descartado' THEN printf('"%s" foi descartado', r.ref)
               WHEN 'nao_feito' THEN
                   printf('"%s" é uma atividade adicional que passou: não se retoma', r.ref)
               ELSE printf('"%s" não está atrasado (%s): só um bloco atrasado se retoma', r.ref,
                           replace(s.situacao, '_', ' '))
           END
    FROM ref AS r JOIN sit AS s ON s.data = r.rdata AND s.chave = r.rchave
    WHERE r.kind <> 'remover' AND s.situacao <> 'atrasado'

    UNION ALL
    SELECT r.ordem, r.caminho, 'passado',
           printf('"%s" é de um dia que passou: para não fazê-lo, use "descartar", com o motivo',
                  r.ref)
    FROM ref AS r, ag WHERE r.kind = 'remover' AND r.forma AND r.rdata < ag.hoje

    UNION ALL
    SELECT r.ordem, r.caminho, 'protegido',
           printf('"%s" tem progresso (concluído, tarefa feita ou sessão de foco) e fica no dia dele',
                  r.ref)
    FROM ref AS r JOIN blk AS b ON b.data = r.rdata AND b.chave = r.rchave, ag
    WHERE r.rdata >= ag.hoje AND b.progresso
      AND NOT (r.kind IN ('ref', 'de') AND r.destino IS r.rdata)

    UNION ALL
    SELECT sd.ordem || '~', sd.caminho || '.blocos', 'regra',
           printf('o bloco "%s/%s" ficaria sem lugar: ponha a referência dele num dia ou em '
                  || '"remover"', b.data, b.chave)
    FROM sdia AS sd JOIN blk AS b ON b.data = sd.data, ag
    WHERE sd.data >= ag.hoje AND NOT b.progresso
      AND NOT EXISTS (SELECT 1 FROM ref AS r WHERE r.forma AND r.rdata = b.data
                                               AND r.rchave = b.chave)
      AND NOT EXISTS (SELECT 1 FROM dsc AS d WHERE d.data = b.data AND d.bloco = b.chave)
),
-- O bloco de cada referência, como vai: o atrasado do passado volta como bloco novo que o retoma
-- (só ele na origem: a cadeia de retomadas continua por ele); o de hoje em diante vai como está.
rb AS MATERIALIZED (
    SELECT r.di, r.ei, r.ji, r.kind, r.ref, r.rdata, r.destino, b.progresso,
           iif(r.rdata < ag.hoje, json_set(b.json, '$.origem', json_array(r.ref)), b.json) AS json
    FROM ref AS r JOIN blk AS b ON b.data = r.rdata AND b.chave = r.rchave, ag
    WHERE r.forma AND r.n = 1 AND r.kind <> 'remover'
),
-- As junções: o primeiro bloco é a base (chave, tipo, título, horário), os minutos somam, a nota e
-- o simulado são os do primeiro que tem, principal se algum é, e as listas se unem na ordem.
jm AS MATERIALIZED (SELECT di, ei, ji, json FROM rb WHERE kind = 'juntar'),
jn AS MATERIALIZED (
    SELECT g.di, g.ei,
           json_patch(
               (SELECT f.json FROM jm AS f WHERE f.di = g.di AND f.ei = g.ei ORDER BY f.ji LIMIT 1),
               json_object(
                   'minutos', (SELECT sum(f.json ->> '$.minutos') FROM jm AS f
                               WHERE f.di = g.di AND f.ei = g.ei),
                   'principal', iif(EXISTS (SELECT 1 FROM jm AS f
                                            WHERE f.di = g.di AND f.ei = g.ei
                                              AND f.json ->> '$.principal'),
                                    json('true'), NULL),
                   'nota', (SELECT f.json ->> '$.nota' FROM jm AS f
                            WHERE f.di = g.di AND f.ei = g.ei AND f.json ->> '$.nota' IS NOT NULL
                            ORDER BY f.ji LIMIT 1),
                   'simulado', (SELECT f.json ->> '$.simulado' FROM jm AS f
                                WHERE f.di = g.di AND f.ei = g.ei
                                  AND f.json ->> '$.simulado' IS NOT NULL
                                ORDER BY f.ji LIMIT 1),
                   'edital', json((SELECT json_group_array(u.value ORDER BY u.o)
                                   FROM (SELECT e.value, min(f.ji * 1000 + e.key) AS o
                                         FROM jm AS f, json_each(f.json, '$.edital') AS e
                                         WHERE f.di = g.di AND f.ei = g.ei
                                         GROUP BY e.value) AS u)),
                   'partes', json((SELECT json_group_array(json(u.value) ORDER BY u.o)
                                   FROM (SELECT e.value, min(f.ji * 1000 + e.key) AS o
                                         FROM jm AS f, json_each(f.json, '$.partes') AS e
                                         WHERE f.di = g.di AND f.ei = g.ei
                                         GROUP BY e.value ->> '$.item') AS u)),
                   'materiais', json((SELECT json_group_array(u.value ORDER BY u.o)
                                      FROM (SELECT e.value, min(f.ji * 1000 + e.key) AS o
                                            FROM jm AS f, json_each(f.json, '$.materiais') AS e
                                            WHERE f.di = g.di AND f.ei = g.ei
                                            GROUP BY e.value) AS u)),
                   'baterias', json((SELECT json_group_array(u.value ORDER BY u.o)
                                     FROM (SELECT e.value, min(f.ji * 1000 + e.key) AS o
                                           FROM jm AS f, json_each(f.json, '$.baterias') AS e
                                           WHERE f.di = g.di AND f.ei = g.ei
                                           GROUP BY e.value) AS u)),
                   'discursivas', json((SELECT json_group_array(u.value ORDER BY u.o)
                                        FROM (SELECT e.value, min(f.ji * 1000 + e.key) AS o
                                              FROM jm AS f, json_each(f.json, '$.discursivas') AS e
                                              WHERE f.di = g.di AND f.ei = g.ei
                                              GROUP BY e.value) AS u)),
                   'objetivo', json((SELECT json_group_array(u.value ORDER BY u.o)
                                     FROM (SELECT e.value, min(f.ji * 1000 + e.key) AS o
                                           FROM jm AS f, json_each(f.json, '$.objetivo') AS e
                                           WHERE f.di = g.di AND f.ei = g.ei
                                           GROUP BY e.value) AS u)),
                   'origem', json((SELECT json_group_array(u.value ORDER BY u.o)
                                   FROM (SELECT e.value, min(f.ji * 1000 + e.key) AS o
                                         FROM jm AS f, json_each(f.json, '$.origem') AS e
                                         WHERE f.di = g.di AND f.ei = g.ei
                                         GROUP BY e.value) AS u)),
                   'tarefas', json((SELECT json_group_array(json(e.value) ORDER BY f.ji, e.key)
                                    FROM jm AS f, json_each(f.json, '$.tarefas') AS e
                                    WHERE f.di = g.di AND f.ei = g.ei)))) AS json
    FROM (SELECT DISTINCT di, ei FROM jm) AS g
),
-- Cada bloco dos dias citados, resolvido, e de onde veio (`de`, um valor JSON: a referência do bloco
-- que mudou de dia, a lista dos juntados, "novo", ou null no que ficou no próprio dia).
ent AS MATERIALIZED (
    SELECT s.data, s.di, s.ei,
           CASE s.kind
               WHEN 'ref' THEN (SELECT rb.json FROM rb
                                WHERE rb.di = s.di AND rb.ei = s.ei AND rb.ji = -1)
               WHEN 'de' THEN json_patch((SELECT rb.json FROM rb
                                          WHERE rb.di = s.di AND rb.ei = s.ei AND rb.ji = -1),
                                         json_remove(s.v, '$.de'))
               WHEN 'juntar' THEN json_patch((SELECT jn.json FROM jn
                                              WHERE jn.di = s.di AND jn.ei = s.ei),
                                             json_remove(s.v, '$.juntar'))
               ELSE json(s.v)
           END AS json,
           CASE s.kind
               WHEN 'novo' THEN '"novo"'
               WHEN 'juntar' THEN (SELECT json_group_array(r.ref ORDER BY r.ji) FROM ref AS r
                                   WHERE r.di = s.di AND r.ei = s.ei AND r.kind = 'juntar')
               ELSE (SELECT iif(r.rdata IS r.destino, 'null', json_quote(r.ref)) FROM ref AS r
                     WHERE r.di = s.di AND r.ei = s.ei AND r.ji = -1)
           END AS de,
           coalesce((SELECT rb.progresso FROM rb
                     WHERE rb.di = s.di AND rb.ei = s.ei AND rb.ji = -1), 0) AS progresso
    FROM sent AS s
    WHERE s.kind IS NOT NULL
),
-- Os dias reescritos: os citados e os de hoje em diante de onde algum bloco sai.
reesc AS MATERIALIZED (
    SELECT data FROM sdia WHERE data IS NOT NULL
    UNION
    SELECT r.rdata FROM ref AS r, ag
    WHERE r.forma AND r.rdata >= ag.hoje
      AND (r.kind IN ('juntar', 'remover') OR r.destino IS NOT r.rdata)
),
-- Os blocos de cada dia reescrito, na ordem: primeiro os que ficam sem ser citados (num dia citado,
-- os com progresso e os descartados; num dia que só perde blocos, todos os que não saem), depois os
-- citados, na ordem da realocação.
fim0 AS (
    SELECT b.data, 0 AS grupo, b.pos, b.json, b.progresso, 'null' AS de
    FROM blk AS b JOIN reesc AS x ON x.data = b.data
    WHERE NOT EXISTS (SELECT 1 FROM ref AS r WHERE r.forma AND r.rdata = b.data
                                               AND r.rchave = b.chave)
      AND (b.data NOT IN (SELECT data FROM sdia WHERE data IS NOT NULL) OR b.progresso
           OR EXISTS (SELECT 1 FROM dsc AS d WHERE d.data = b.data AND d.bloco = b.chave))
    UNION ALL
    SELECT data, 1, ei, json, progresso, de FROM ent
),
-- A chave repetida num dia: fica a do bloco com progresso, depois a do que já era do dia; as outras
-- (as que chegam) ganham "-2", "-3"... O principal repetido: fica o primeiro, na ordem do dia.
fim1 AS (
    SELECT f.*, f.json ->> '$.chave' AS chave0,
           row_number() OVER (PARTITION BY f.data, f.json ->> '$.chave'
                              ORDER BY f.progresso DESC, f.de = 'null' DESC, f.grupo, f.pos) AS k,
           coalesce(f.json ->> '$.principal', 0) AS principal,
           row_number() OVER (PARTITION BY f.data, coalesce(f.json ->> '$.principal', 0)
                              ORDER BY f.grupo, f.pos) AS kp
    FROM fim0 AS f
),
-- O sufixo pula os que o dia já tem ("rev-ce-2" de uma antecipação: o novo é "rev-ce-3").
fim2 AS (
    SELECT f.*,
           iif(f.k > 1 AND f.chave0 IS NOT NULL,
               f.chave0 || '-' || (f.k + (SELECT count(*) FROM fim1 AS g
                                          WHERE g.data = f.data AND g.k = 1
                                            AND g.chave0 GLOB f.chave0 || '-[0-9]*')),
               f.chave0) AS chave
    FROM fim1 AS f
),
fim AS MATERIALIZED (
    SELECT data, grupo, pos, de, chave0, k, chave, principal AND kp > 1 AS sem_principal,
           iif(principal AND kp > 1,
               json_remove(iif(k > 1 AND chave0 IS NOT NULL, json_set(json, '$.chave', chave),
                               json),
                           '$.principal'),
               iif(k > 1 AND chave0 IS NOT NULL, json_set(json, '$.chave', chave), json)) AS json
    FROM fim2
),
-- Os dias inteiros: o título e a nota dados na realocação (null tira), ou os que o dia já tinha.
dfin AS (
    SELECT x.data,
           json_patch('{}', json_object(
               'data', x.data,
               'titulo', iif(json_type(sd.v, '$.titulo') IS NOT NULL, sd.v ->> '$.titulo',
                             od.json ->> '$.titulo'),
               'nota', iif(json_type(sd.v, '$.nota') IS NOT NULL, sd.v ->> '$.nota',
                           od.json ->> '$.nota'),
               'blocos', json(coalesce((SELECT json_group_array(json(f.json)
                                                                ORDER BY f.grupo, f.pos)
                                        FROM fim AS f WHERE f.data = x.data), '[]')))) AS json
    FROM reesc AS x
    LEFT JOIN sdia AS sd ON sd.data = x.data
    LEFT JOIN odia AS od ON od.data = x.data
)
SELECT json_object(
    'erros', json(coalesce((SELECT json_group_array(json_object('caminho', e.caminho,
                                                                'codigo', e.codigo,
                                                                'mensagem', e.mensagem))
                            FROM (SELECT * FROM erro ORDER BY ordem, caminho LIMIT 51) AS e),
                           '[]')),
    -- Um documento de cronograma precisa de um dia: só com descartes, vai um dia igual ao que está
    -- (a importação não muda um dia igual).
    'documento', json_object(
        'formato', 'concurseiro-cronograma', 'versao', 1,
        'plano', json_patch('{}', json_object(
            'chave', 'agente-' || replace(replace(replace(substr(?2, 1, 19), '-', ''), ':', ''),
                                          ' ', '-'),
            'autor', ?3, 'escrito_em', substr(?2, 1, 19), 'nota', ag.j ->> '$.nota')),
        'dias', json(coalesce(nullif((SELECT json_group_array(json(d.json) ORDER BY d.data)
                                      FROM dfin AS d), '[]'),
                              (SELECT json_array(json(v.json)) FROM v_crono_dia_json AS v
                               ORDER BY v.data DESC LIMIT 1),
                              '[]')),
        'descartar', json(coalesce(ag.j -> '$.descartar', '[]'))),
    'relatorio', json_object(
        'fim_antes', (SELECT max(data) FROM crono_bloco),
        'dias', json((SELECT json_group_array(json_object(
                                  'data', x.data,
                                  'antes', coalesce((SELECT sum(iif(b.adicional, 0,
                                                                    b.json ->> '$.minutos'))
                                                     FROM blk AS b WHERE b.data = x.data),
                                                    iif(x.data IN (SELECT data FROM odia), 0,
                                                        NULL)),
                                  'blocos', json((SELECT json_group_array(json_object(
                                                             'chave', f.chave, 'de', json(f.de))
                                                             ORDER BY f.grupo, f.pos)
                                                  FROM fim AS f WHERE f.data = x.data)),
                                  'mudou', (SELECT d.json FROM dfin AS d WHERE d.data = x.data)
                                               IS NOT (SELECT o.json FROM odia AS o
                                                       WHERE o.data = x.data))
                                  ORDER BY x.data)
                      FROM reesc AS x)),
        'renomeados', json((SELECT json_group_array(json_object('data', f.data, 'chave', f.chave,
                                                                'era', f.chave0, 'de', json(f.de)))
                            FROM fim AS f WHERE f.k > 1 AND f.chave0 IS NOT NULL)),
        'sem_principal', json((SELECT json_group_array(json_object('data', f.data,
                                                                   'chave', f.chave))
                               FROM fim AS f WHERE f.sem_principal)))
)
FROM ag
