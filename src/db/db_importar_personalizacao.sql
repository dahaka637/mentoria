-- db_importar_personalizacao.sql — importação da personalização pelo agente, no formato
-- "concurseiro-personalizacao" (brain/API/conteudo/personalizacao.md, "O formato"): os ajustes (uma
-- chave do catálogo, o escopo, o alvo e o valor, com o porquê) e o que remover, na camada do
-- agente. A do dono só muda pelo app, e vence esta.
--
-- db_import_personalizacao roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com
-- :json ligado ao texto do arquivo (já conferido em C) e :agora à hora local da importação. As
-- validações (2, 3 e 6) devolvem linhas: as falhas (caminho, código, motivo), até 51; a primeira que
-- devolver para tudo, e a transação é desfeita. No fim ficam temp.importacao_objeto (tipo, chave,
-- estado, ordem) e temp.importacao_resumo (estado, n).
--
-- Limites: até 100 ajustes e 100 remoções por arquivo. Estados: novo, alterado, igual, apagado e
-- ausente (remover o que o agente não tinha ajustado).

-- 1. Os objetos do arquivo: a raiz, o lote, cada ajuste e cada remoção.
CREATE TEMP TABLE importacao_pers_objeto AS
WITH a (j) AS (SELECT jsonb(:json))
SELECT '' AS ordem_doc, '' AS prefixo, 'raiz' AS tipo, iif(json_type(j) = 'object', j, NULL) AS obj
FROM a
UNION ALL
SELECT 'a', 'lote.', 'lote', iif(json_type(j, '$.lote') = 'object', j -> '$.lote', NULL) FROM a
UNION ALL
SELECT printf('b%03d', e.key), 'ajustes[' || e.key || '].', 'ajuste',
       iif(e.type = 'object', e.value, NULL)
FROM a, jsonb_each(a.j, '$.ajustes') AS e
WHERE json_type(a.j, '$.ajustes') = 'array' AND e.key < 100
UNION ALL
SELECT printf('c%03d', e.key), 'remover[' || e.key || '].', 'remover',
       iif(e.type = 'object', e.value, NULL)
FROM a, jsonb_each(a.j, '$.remover') AS e
WHERE json_type(a.j, '$.remover') = 'array' AND e.key < 100;

-- 2. Validação da forma, campo a campo contra a tabela `regra`; as falhas saem na ordem do
--    arquivo.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    padrao (controle, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL),
               ('raiz', 'lote', 3, 'objeto', 1, NULL, NULL),
               ('raiz', 'cargo', 4, 'cargo', 0, NULL, NULL),
               ('raiz', 'ajustes', 5, 'lista', 0, 0, 100),
               ('raiz', 'remover', 6, 'lista', 0, 0, 100),
               ('lote', 'chave', 1, 'chave', 1, NULL, 64),
               ('lote', 'autor', 2, 'autor', 1, NULL, NULL),
               ('lote', 'escrito_em', 3, 'data_hora', 1, NULL, NULL),
               ('lote', 'nota', 4, 'texto', 0, NULL, 300),
               ('ajuste', 'chave', 1, 'nome', 1, NULL, 80),
               ('ajuste', 'escopo', 2, 'escopo', 0, NULL, NULL),
               ('ajuste', 'alvo', 3, 'texto', 0, NULL, 200),
               ('ajuste', 'valor', 4, 'qualquer', 1, NULL, NULL),
               ('ajuste', 'motivo', 5, 'texto', 0, NULL, 300),
               ('remover', 'chave', 1, 'nome', 1, NULL, 80),
               ('remover', 'escopo', 2, 'escopo', 0, NULL, NULL),
               ('remover', 'alvo', 3, 'texto', 0, NULL, 200)
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT o.ordem_doc, o.tipo, iif(c.type = 'array', json_array_length(c.value), NULL), c.key,
               o.prefixo || c.key, c.type, c.atom
        FROM importacao_pers_objeto AS o, jsonb_each(o.obj) AS c
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT '', 0, '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        UNION ALL
        SELECT '', 0, '', 'vazio', 'o arquivo não traz nada: use ajustes ou remover'
        FROM arquivo
        WHERE json_type(j) = 'object'
          AND coalesce(json_array_length(j, '$.ajustes'), 0) = 0
          AND coalesce(json_array_length(j, '$.remover'), 0) = 0
          AND coalesce(json_type(j, '$.ajustes'), 'array') = 'array'
          AND coalesce(json_type(j, '$.remover'), 'array') = 'array'

        -- O cargo do arquivo (brain/API/banco-de-dados.md, "O cargo e o escopo"): o de "cargo" é um
        -- cargo importado; sem "cargo", o cargo em uso, que precisa existir.
        UNION ALL
        SELECT '', 4, 'cargo', 'referencia',
               printf('"%s" não é um cargo de edital importado (importe o edital antes)',
                      j ->> '$.cargo')
        FROM arquivo
        WHERE json_type(j, '$.cargo') = 'text'
          AND NOT EXISTS (SELECT 1 FROM cargo WHERE chave = j ->> '$.cargo')
          AND (j ->> '$.cargo') GLOB '[a-z0-9]*/[a-z0-9]*' AND (j ->> '$.cargo') NOT GLOB '*/*/*'
          AND (j ->> '$.cargo') NOT GLOB '*[^a-z0-9/-]*' AND instr((j ->> '$.cargo'), char(0)) = 0
          AND length((j ->> '$.cargo')) <= 129

        UNION ALL
        SELECT '', 4, '', 'referencia',
               'não há edital em estudo: importe um edital antes, ou diga em "cargo" de qual cargo é este arquivo'
        FROM arquivo
        WHERE json_type(j) = 'object' AND coalesce(json_type(j, '$.cargo'), 'null') = 'null'
          AND NOT EXISTS (SELECT 1 FROM v_escopo AS e JOIN cargo AS c ON c.chave = e.cargo)

        UNION ALL
        SELECT ordem_doc, 0, rtrim(prefixo, '.'), 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_pers_objeto
        WHERE tipo NOT IN ('raiz', 'lote') AND obj IS NULL

        UNION ALL
        SELECT o.ordem_doc, r.passo, o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM importacao_pers_objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        -- Cada falha é o par [código, motivo].
        UNION ALL
        SELECT ordem_doc, passo, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 9) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'qualquer' THEN NULL
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-personalizacao' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-personalizacao"'))
                       WHEN r.tipo = 'versao' THEN
                           CASE WHEN c.tipo <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN c.valor <> 1 THEN
                                    json_array('formato',
                                               printf('a versão %s não é lida por este programa (ele lê a versão 1)',
                                                      c.valor))
                           END
                       WHEN r.tipo = 'objeto' THEN
                           iif(c.tipo = 'object', NULL,
                               json_array('tipo', 'precisa ser um objeto ({ ... })'))
                       WHEN r.tipo = 'lista' THEN
                           CASE WHEN c.tipo <> 'array' THEN
                                    json_array('tipo', 'precisa ser uma lista ([ ... ])')
                                WHEN c.elementos > r.maximo THEN
                                    json_array('tamanho',
                                               printf('a lista tem %d elementos (máximo %d)',
                                                      c.elementos, r.maximo))
                           END
                       WHEN c.tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN r.tipo = 'cargo' THEN
                           iif(c.valor GLOB '[a-z0-9]*/[a-z0-9]*' AND c.valor NOT GLOB '*/*/*'
                               AND c.valor NOT GLOB '*[^a-z0-9/-]*' AND instr(c.valor, char(0)) = 0
                               AND length(c.valor) <= 129, NULL,
                               json_array('valor',
                                          printf('"%s%s" não é a chave de um cargo (edital/cargo, como em "concordia-2026/analista")',
                                                 substr(c.valor, 1, 60),
                                                 iif(length(c.valor) > 60, '…', ''))))
                       WHEN r.tipo = 'chave' THEN
                           iif(instr(c.valor, char(0)) = 0 AND c.valor GLOB '[a-z0-9]*'
                               AND c.valor NOT GLOB '*[^a-z0-9-]*' AND c.valor NOT GLOB '*-'
                               AND c.valor NOT GLOB '*--*' AND length(c.valor) <= r.maximo, NULL,
                               json_array('valor',
                                          printf('"%s%s" não é uma chave válida (a-z, 0-9 e hífen, até %d caracteres)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''), r.maximo)))
                       WHEN r.tipo = 'nome' THEN
                           iif(instr(c.valor, char(0)) = 0 AND c.valor GLOB '[a-z]*'
                               AND c.valor NOT GLOB '*[^a-z0-9._]*' AND length(c.valor) <= r.maximo,
                               NULL,
                               json_array('valor',
                                          printf('"%s%s" não é o nome de uma chave da personalização (como meta.consistencia.segundos_cheio)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'escopo' THEN
                           iif(c.valor IN ('edital', 'global'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um escopo (use edital ou global)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'gemini'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um agente (use claude, codex ou gemini: o dono escolhe pelo app)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'data_hora' THEN
                           CASE WHEN datetime(c.valor) IS NOT c.valor THEN
                                    json_array('valor',
                                               printf('"%s%s" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', '')))
                                WHEN c.valor > :agora THEN
                                    json_array('regra',
                                               printf('"%s" vem depois da importação (%s): escrito_em é quando você leu o banco para escrever o arquivo',
                                                      c.valor, :agora))
                           END
                       WHEN r.tipo = 'texto' THEN
                           CASE WHEN c.valor = '' THEN json_array('vazio', 'o texto está vazio')
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor GLOB (SELECT controle FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem caractere de controle (quebra de linha, tabulação...)')
                                WHEN c.valor GLOB (SELECT metade FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem um \u sem par (metade de um caractere UTF-16)')
                                WHEN c.valor <> trim(c.valor, (SELECT espaco FROM padrao)) THEN
                                    json_array('texto',
                                               'o texto tem espaço sobrando no início ou no fim')
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('o texto tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                           END
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE par IS NOT NULL
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 3. Contra o catálogo e o banco: a chave existe; o escopo é um que ela aceita; o alvo é o dela (uma
--    matéria do cargo do arquivo, só no escopo do edital); o valor tem o tipo e os limites dela; um
--    alvo aparece uma vez só no arquivo; e um arquivo velho não desfaz o trabalho de outro (o ajuste
--    que outro lote gravou depois de escrito_em não é mudado nem removido por ele).
CREATE TEMP TABLE importacao_pers_alvo AS
SELECT o.ordem_doc, rtrim(o.prefixo, '.') AS caminho, o.tipo AS operacao, o.obj ->> '$.chave' AS chave,
       coalesce(o.obj ->> '$.escopo', 'edital') AS escopo, coalesce(o.obj ->> '$.alvo', '') AS alvo,
       iif(o.tipo = 'ajuste', json(o.obj -> '$.valor'), NULL) AS valor,
       o.obj ->> '$.motivo' AS motivo,
       iif(coalesce(o.obj ->> '$.escopo', 'edital') = 'global', '', (SELECT cargo FROM v_escopo))
           AS cargo
FROM importacao_pers_objeto AS o
WHERE o.tipo IN ('ajuste', 'remover');

WITH
    lote (chave, escrito_em) AS (
        SELECT jsonb(:json) ->> '$.lote.chave', jsonb(:json) ->> '$.lote.escrito_em'
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT t.ordem_doc, 0, t.caminho || '.chave', 'referencia',
               printf('"%s" não é uma chave da personalização (as que existem: %s)', t.chave,
                      (SELECT group_concat(chave, ', ') FROM
                       (SELECT chave FROM personalizacao_catalogo ORDER BY chave)))
        FROM importacao_pers_alvo AS t
        WHERE NOT EXISTS (SELECT 1 FROM personalizacao_catalogo WHERE chave = t.chave)

        UNION ALL
        SELECT t.ordem_doc, 1, t.caminho || '.escopo', 'regra',
               printf('a chave "%s" vale só no escopo %s', t.chave, c.escopos)
        FROM importacao_pers_alvo AS t
        JOIN personalizacao_catalogo AS c ON c.chave = t.chave
        WHERE c.escopos <> 'ambos' AND c.escopos <> t.escopo

        UNION ALL
        SELECT t.ordem_doc, 2, t.caminho || '.alvo', 'regra',
               printf('a chave "%s" não tem alvo: tire o campo', t.chave)
        FROM importacao_pers_alvo AS t
        JOIN personalizacao_catalogo AS c ON c.chave = t.chave
        WHERE c.alvo = 'nenhum' AND t.alvo <> ''

        UNION ALL
        SELECT t.ordem_doc, 2, t.caminho || '.alvo', 'ausente',
               printf('a chave "%s" pede o alvo (a chave de uma matéria do edital)', t.chave)
        FROM importacao_pers_alvo AS t
        JOIN personalizacao_catalogo AS c ON c.chave = t.chave
        WHERE c.alvo = 'materia' AND t.alvo = ''

        UNION ALL
        SELECT t.ordem_doc, 2, t.caminho || '.alvo', 'referencia',
               printf('"%s" não é uma matéria do edital "%s" (use a chave completa: edital/cargo/matéria)',
                      substr(t.alvo, 1, 120), (SELECT cargo FROM v_escopo))
        FROM importacao_pers_alvo AS t
        JOIN personalizacao_catalogo AS c ON c.chave = t.chave
        -- Só no ajuste: o que o agente remove pode ser de uma matéria que saiu do edital.
        WHERE c.alvo = 'materia' AND t.alvo <> '' AND t.escopo = 'edital' AND t.operacao = 'ajuste'
          AND NOT EXISTS (SELECT 1 FROM item WHERE chave = t.alvo AND pai IS NULL
                          AND cargo = (SELECT cargo FROM v_escopo))

        -- O valor pelo tipo da chave.
        UNION ALL
        SELECT t.ordem_doc, 3, t.caminho || '.valor', par ->> 0, par ->> 1
        FROM (
            SELECT t.*, CASE
                       WHEN c.tipo = 'inteiro' THEN
                           CASE WHEN json_type(t.valor) <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN CAST(t.valor AS INTEGER) NOT BETWEEN c.minimo AND c.maximo THEN
                                    json_array('valor',
                                               printf('%s está fora da faixa (%d a %d%s)', t.valor,
                                                      c.minimo, c.maximo,
                                                      iif(c.unidade = '', '', ' ' || c.unidade)))
                           END
                       WHEN c.tipo = 'booleano' THEN
                           iif(json_type(t.valor) IN ('true', 'false'), NULL,
                               json_array('tipo', 'precisa ser true ou false'))
                       WHEN c.tipo = 'escolha' THEN
                           iif(json_type(t.valor) = 'text'
                               AND EXISTS (SELECT 1 FROM json_each(c.opcoes) WHERE value = t.valor ->> '$'),
                               NULL,
                               json_array('valor',
                                          printf('não é um valor válido (use %s)',
                                                 (SELECT group_concat(value, ', ') FROM json_each(c.opcoes)))))
                       WHEN c.tipo = 'lista' THEN
                           CASE WHEN json_type(t.valor) <> 'array' THEN
                                    json_array('tipo', 'precisa ser uma lista ([ ... ])')
                                WHEN EXISTS (SELECT 1 FROM json_each(t.valor) AS v
                                             WHERE v.type <> 'text'
                                                OR NOT EXISTS (SELECT 1 FROM json_each(c.opcoes)
                                                               WHERE value = v.value)) THEN
                                    json_array('valor',
                                               printf('a lista só leva %s',
                                                      (SELECT group_concat(value, ', ') FROM json_each(c.opcoes))))
                                WHEN (SELECT count(*) FROM json_each(t.valor))
                                     <> (SELECT count(DISTINCT value) FROM json_each(t.valor)) THEN
                                    json_array('repetido', 'a lista repete um valor')
                                WHEN json_array_length(t.valor) NOT BETWEEN c.minimo AND c.maximo THEN
                                    json_array('valor',
                                               printf('a lista tem %d elementos (de %d a %d)',
                                                      json_array_length(t.valor), c.minimo, c.maximo))
                           END
                   END AS par
            FROM importacao_pers_alvo AS t
            JOIN personalizacao_catalogo AS c ON c.chave = t.chave
            WHERE t.operacao = 'ajuste'
        ) AS t
        WHERE par IS NOT NULL

        -- O mesmo alvo duas vezes no arquivo (num ajuste e numa remoção, ou em dois de um).
        UNION ALL
        SELECT ordem_doc, 4, caminho, 'repetido',
               printf('"%s"%s%s aparece também em %s: um alvo vai uma vez só no arquivo', chave,
                      iif(alvo = '', '', ' (' || alvo || ')'),
                      iif(escopo = 'global', ' no global', ''), primeiro)
        FROM (
            SELECT ordem_doc, caminho, chave, alvo, escopo,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM importacao_pers_alvo
            WINDOW mesmo AS (PARTITION BY chave, alvo, cargo ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        -- Arquivo velho.
        UNION ALL
        SELECT t.ordem_doc, 5, t.caminho, 'conflito',
               printf('o ajuste "%s"%s mudou depois que este arquivo foi escrito (%s): %s o gravou com "%s" em %s; leia a personalização de novo (personalizacao) e refaça o arquivo',
                      t.chave, iif(t.alvo = '', '', ' (' || t.alvo || ')'),
                      (SELECT escrito_em FROM lote), p.autor, p.lote, p.alterado_em)
        FROM importacao_pers_alvo AS t
        JOIN personalizacao AS p ON p.cargo = t.cargo AND p.chave = t.chave AND p.alvo = t.alvo
                                AND p.por = 'agente'
        WHERE p.alterado_em > (SELECT escrito_em FROM lote)
          AND p.lote IS NOT (SELECT chave FROM lote)
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 4. O que acontece com cada alvo.
CREATE TEMP TABLE importacao_pers_estado AS
SELECT t.*,
       CASE WHEN t.operacao = 'remover' THEN iif(p.chave IS NULL, 'ausente', 'apagado')
            WHEN p.chave IS NULL THEN 'novo'
            WHEN p.valor = t.valor AND p.motivo IS t.motivo THEN 'igual'
            ELSE 'alterado' END AS estado
FROM importacao_pers_alvo AS t
LEFT JOIN personalizacao AS p ON p.cargo = t.cargo AND p.chave = t.chave AND p.alvo = t.alvo
                             AND p.por = 'agente';

-- 5. Gravação, na camada do agente.
INSERT INTO personalizacao (cargo, chave, alvo, por, valor, autor, lote, motivo, alterado_em)
SELECT cargo, chave, alvo, 'agente', valor, jsonb(:json) ->> '$.lote.autor',
       jsonb(:json) ->> '$.lote.chave', motivo, :agora
FROM importacao_pers_estado
WHERE estado IN ('novo', 'alterado')
ON CONFLICT (cargo, chave, alvo, por) DO UPDATE SET
    valor = excluded.valor, autor = excluded.autor, lote = excluded.lote, motivo = excluded.motivo,
    alterado_em = excluded.alterado_em;

DELETE FROM personalizacao
WHERE por = 'agente'
  AND (cargo, chave, alvo) IN (SELECT cargo, chave, alvo FROM importacao_pers_estado
                               WHERE estado = 'apagado');

-- 6. As regras entre chaves, sobre o que vale depois do arquivo: o meio dia da consistência não
--    passa do dia cheio. Em todo edital, não só no do arquivo (um ajuste global vale nos outros),
--    e no global sozinho (o que valerá num edital novo); a precedência é a de v_personalizacao (o
--    dono no edital, o dono global, o agente no edital, o agente global, o padrão). O edital do
--    arquivo primeiro.
WITH
    edital (cargo) AS (SELECT chave FROM cargo UNION SELECT cargo FROM personalizacao UNION SELECT ''),
    vale (cargo, meio, cheio) AS (
        SELECT e.cargo,
               CAST(coalesce((SELECT p.valor FROM personalizacao AS p
                              WHERE p.chave = 'meta.consistencia.segundos_meio' AND p.alvo = ''
                                AND p.cargo IN (e.cargo, '')
                              ORDER BY (p.por = 'agente') * 2 + (p.cargo = '') LIMIT 1),
                             (SELECT padrao FROM personalizacao_catalogo
                              WHERE chave = 'meta.consistencia.segundos_meio')) AS INTEGER),
               CAST(coalesce((SELECT p.valor FROM personalizacao AS p
                              WHERE p.chave = 'meta.consistencia.segundos_cheio' AND p.alvo = ''
                                AND p.cargo IN (e.cargo, '')
                              ORDER BY (p.por = 'agente') * 2 + (p.cargo = '') LIMIT 1),
                             (SELECT padrao FROM personalizacao_catalogo
                              WHERE chave = 'meta.consistencia.segundos_cheio')) AS INTEGER)
        FROM edital AS e
    )
SELECT 'ajustes', 'regra',
       printf('com este arquivo, o meio dia da consistência (%d s) passaria do dia cheio (%d s)%s: ajuste os dois juntos',
              meio, cheio,
              CASE WHEN cargo = (SELECT cargo FROM v_escopo) THEN ''
                   WHEN cargo = '' THEN ' no global (o que vale num edital sem ajuste próprio)'
                   ELSE printf(' no edital "%s"', cargo) END)
FROM vale
WHERE meio > cheio
ORDER BY cargo <> (SELECT cargo FROM v_escopo), cargo
LIMIT 1;

-- 7. O resultado de cada objeto (o C lê e apaga temp.importacao_objeto) e o resumo.
CREATE TEMP TABLE importacao_objeto AS
SELECT 'personalizacao' AS tipo,
       chave || iif(alvo = '', '', ':' || alvo) || iif(escopo = 'global', ' (global)', '') AS chave,
       estado, ordem_doc AS ordem
FROM importacao_pers_estado;

CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_objeto GROUP BY estado;

DROP TABLE temp.importacao_pers_objeto;
DROP TABLE temp.importacao_pers_alvo;
DROP TABLE temp.importacao_pers_estado;
