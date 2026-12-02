-- Cópia congelada de db_importar_cronograma.sql como era no esquema 4 (antes de os blocos citarem
-- materiais e bateria). Só os testes de migração a usam: eles montam bancos antigos (v1 a v4) com
-- dados de verdade, e o importador de hoje já fala de tabelas que esses bancos não têm. Não mude.
-- db_importar_cronograma.sql — importação de um cronograma no formato de
-- brain/API/conteudo/plano.md.
--
-- db_import_cronograma roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C: UTF-8 válido e JSON padrão, como o do edital) e
-- :agora à hora local da importação ("AAAA-MM-DD HH:MM:SS"). "Hoje" é o dia de estudo de :agora,
-- pela virada de v_virada (dia_vira_as): às 01:00 de 20/11, com a virada às 04:00, hoje ainda é
-- 19/11. Só as validações (2 e 4) devolvem linha: a primeira falha, "caminho: motivo"; nesse caso
-- nada mais roda e a transação é desfeita.
-- Os caminhos usam a notação do JSON, com índices a partir de 0: dias[3].blocos[1].tarefas[0].meta.
-- No fim fica só a tabela temp.importacao_resumo (estado, n): o C lê dela o resumo e a apaga antes
-- do COMMIT.
--
-- Limites (repetidos em brain/API/conteudo/plano.md): 400 dias e 100 descartes por arquivo, 12
-- blocos por dia, 10 tarefas por bloco, 12 itens do edital, 12 origens e 4 linhas de objetivo por
-- bloco, 960 minutos por dia; chaves de até 64 caracteres e textos com o máximo de cada campo na
-- tabela `regra` (o título de uma atividade adicional, 48).

-- 1. Os dias, blocos, tarefas e descartes do arquivo, um por linha. ordem_doc junta os índices de
--    cada nível, então ordenar por ela é ler o arquivo de cima para baixo ('d...' são os dias, 'e...'
--    os descartes, que vêm depois). A descida para no limite de cada lista (quem passa dele é
--    acusado pelo tamanho da lista).
CREATE TEMP TABLE importacao_no AS
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    dia AS (
        SELECT 'd' || printf('%03d', e.key) AS ordem_doc, 'dias[' || e.key || ']' AS caminho,
               e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
        FROM arquivo AS a, jsonb_each(a.j, '$.dias') AS e
        WHERE json_type(a.j, '$.dias') = 'array' AND e.key < 400
    ),
    bloco AS (
        SELECT d.ordem_doc || printf('.%02d', e.key) AS ordem_doc, d.ordem_doc AS pai_doc,
               d.caminho || '.blocos[' || e.key || ']' AS caminho, e.key AS ordem, e.type AS tipo,
               iif(e.type = 'object', e.value, NULL) AS obj, d.obj ->> '$.data' AS data
        FROM dia AS d, jsonb_each(d.obj, '$.blocos') AS e
        WHERE json_type(d.obj, '$.blocos') = 'array' AND e.key < 12
    ),
    tarefa AS (
        SELECT b.ordem_doc || printf('.%02d', e.key) AS ordem_doc, b.ordem_doc AS pai_doc,
               b.caminho || '.tarefas[' || e.key || ']' AS caminho, e.key AS ordem, e.type AS tipo,
               iif(e.type = 'object', e.value, NULL) AS obj, b.data, b.obj ->> '$.chave' AS bloco
        FROM bloco AS b, jsonb_each(b.obj, '$.tarefas') AS e
        WHERE json_type(b.obj, '$.tarefas') = 'array' AND e.key < 10
    ),
    descarte AS (
        SELECT 'e' || printf('%03d', e.key) AS ordem_doc, 'descartar[' || e.key || ']' AS caminho,
               e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
        FROM arquivo AS a, jsonb_each(a.j, '$.descartar') AS e
        WHERE json_type(a.j, '$.descartar') = 'array' AND e.key < 100
    )
SELECT 'dia' AS nivel, ordem_doc, '' AS pai_doc, caminho, ordem, tipo, obj,
       obj ->> '$.data' AS data, NULL AS bloco, NULL AS chave
FROM dia
UNION ALL
SELECT 'bloco', ordem_doc, pai_doc, caminho, ordem, tipo, obj, data, obj ->> '$.chave',
       obj ->> '$.chave'
FROM bloco
UNION ALL
SELECT 'tarefa', ordem_doc, pai_doc, caminho, ordem, tipo, obj, data, bloco, obj ->> '$.chave'
FROM tarefa
UNION ALL
SELECT 'descarte', ordem_doc, '', caminho, ordem, tipo, obj, obj ->> '$.data', obj ->> '$.bloco',
       NULL
FROM descarte;

-- 2. Validação da forma. Cada objeto (a raiz, plano, cada dia, bloco, tarefa e descarte) é
--    conferido campo a campo contra a tabela `regra`; depois vêm as regras entre campos. A primeira
--    falha sai na ordem do arquivo; dentro de cada objeto, na ordem dos campos da tabela.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    -- controle: C0, DEL, C1 e os separadores de linha e parágrafo (U+2028, U+2029); metade: as
    -- metades de par UTF-16 (um "\ud800" sem par); espaco: os espaços do Unicode e o BOM, que não
    -- podem sobrar nas pontas de um texto.
    padrao (controle, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    -- objeto: raiz, plano, dia, bloco, tarefa ou descarte. passo ordena as falhas dentro do objeto.
    -- tipo: o que o valor precisa ser; minimo e maximo: faixa dos inteiros, tamanho máximo dos
    -- textos ou número de elementos das listas (uma lista opcional vazia é o mesmo que ausente). Nos
    -- dias, "blocos" é obrigatório sem "apagar" (regra à parte).
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL),
               ('raiz', 'plano', 0, 'objeto', 1, NULL, NULL),
               ('raiz', 'dias', 0, 'lista', 1, 1, 400),
               ('raiz', 'descartar', 0, 'lista', 0, 0, 100),
               ('plano', 'chave', 10, 'chave', 1, NULL, 64),
               ('plano', 'autor', 20, 'autor', 1, NULL, NULL),
               ('plano', 'escrito_em', 30, 'data_hora', 1, NULL, NULL),
               ('plano', 'nota', 40, 'texto', 0, NULL, 2000),
               ('dia', 'data', 10, 'data', 1, NULL, NULL),
               ('dia', 'apagar', 20, 'verdadeiro', 0, NULL, NULL),
               ('dia', 'titulo', 30, 'texto', 0, NULL, 48),
               ('dia', 'nota', 40, 'texto', 0, NULL, 160),
               ('dia', 'blocos', 50, 'lista', 0, 0, 12),
               ('bloco', 'chave', 10, 'chave', 1, NULL, 64),
               ('bloco', 'tipo', 20, 'tipo', 1, NULL, NULL),
               ('bloco', 'titulo', 30, 'texto', 1, NULL, 60),
               ('bloco', 'inicio', 40, 'hora', 0, NULL, NULL),
               ('bloco', 'minutos', 50, 'inteiro', 1, 5, 600),
               ('bloco', 'principal', 60, 'booleano', 0, NULL, NULL),
               ('bloco', 'adicional', 70, 'booleano', 0, NULL, NULL),
               ('bloco', 'nota', 80, 'texto', 0, NULL, 160),
               ('bloco', 'edital', 90, 'lista', 0, 0, 12),
               ('bloco', 'origem', 95, 'lista', 0, 0, 12),
               ('bloco', 'objetivo', 100, 'lista', 0, 0, 4),
               ('bloco', 'tarefas', 110, 'lista', 0, 0, 10),
               ('tarefa', 'chave', 10, 'chave', 1, NULL, 64),
               ('tarefa', 'texto', 20, 'texto', 1, NULL, 60),
               ('tarefa', 'meta', 30, 'inteiro', 0, 1, 1000),
               ('tarefa', 'unidade', 40, 'unidade', 0, NULL, NULL),
               ('tarefa', 'item', 50, 'item', 0, NULL, NULL),
               ('descarte', 'data', 10, 'data', 1, NULL, NULL),
               ('descarte', 'bloco', 20, 'chave', 1, NULL, 64),
               ('descarte', 'motivo', 30, 'texto', 1, NULL, 160)
    ),
    -- obj é NULL quando o valor não é objeto. Os campos da raiz caem na seção do que guardam:
    -- formato e versao primeiro (''), depois plano ('a'), dias ('d', antes de 'd000') e descartar
    -- ('e', antes de 'e000').
    objeto (ordem_doc, caminho, prefixo, tipo, obj) AS (
        SELECT '', '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT 'a', 'plano', 'plano.', 'plano',
               iif(json_type(j, '$.plano') = 'object', jsonb_extract(j, '$.plano'), NULL)
        FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho, caminho || '.', nivel, obj FROM importacao_no
    ),
    campo (ordem_doc, objeto, dono, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz',
                   CASE c.key WHEN 'plano' THEN 'a' WHEN 'dias' THEN 'd' WHEN 'descartar' THEN 'e'
                              ELSE '' END,
                   o.ordem_doc),
               o.tipo, o.obj, c.key, o.prefixo || c.key, c.type, c.atom
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    -- Elementos das listas de texto de um bloco: edital (chaves de item), origem (blocos que ele
    -- retoma, "AAAA-MM-DD/chave") e objetivo (linhas).
    elemento (ordem_doc, passo, sub, caminho, lista, tipo, valor) AS (
        SELECT n.ordem_doc, l.passo, e.key, n.caminho || '.' || l.nome || '[' || e.key || ']',
               l.nome, e.type, e.atom
        FROM importacao_no AS n
        JOIN (SELECT 'edital' AS nome, 90 AS passo
              UNION ALL SELECT 'origem', 95
              UNION ALL SELECT 'objetivo', 100) AS l
        JOIN jsonb_each(n.obj, '$.' || l.nome) AS e
        WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.' || l.nome) = 'array' AND e.key < 12
    ),
    falha (ordem_doc, passo, sub, caminho, motivo) AS (
        SELECT '', 0, 0, '', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        UNION ALL
        SELECT ordem_doc, 0, 0, caminho, 'precisa ser um objeto ({ ... })'
        FROM importacao_no
        WHERE tipo <> 'object'

        UNION ALL
        SELECT ordem_doc, 5, 0, caminho, 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz', CASE r.campo WHEN 'plano' THEN 'a' WHEN 'dias' THEN 'd' ELSE '' END,
                   o.ordem_doc),
               r.passo, 0, o.prefixo || r.campo, 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        -- Campos desconhecidos; tipo, formato e faixa dos conhecidos (null num campo opcional é o
        -- mesmo que ausente).
        UNION ALL
        SELECT ordem_doc, passo, 0, caminho, motivo
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 6) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN 'campo desconhecido'
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-cronograma' AND c.tipo = 'text', NULL,
                               'precisa ser "concurseiro-cronograma"')
                       WHEN r.tipo = 'versao' THEN
                           CASE WHEN c.tipo <> 'integer' THEN 'precisa ser um número inteiro'
                                WHEN c.valor <> 1 THEN
                                    printf('a versão %s não é lida por este programa (ele lê a versão 1)',
                                           c.valor)
                           END
                       WHEN r.tipo = 'objeto' THEN
                           iif(c.tipo = 'object', NULL, 'precisa ser um objeto ({ ... })')
                       WHEN r.tipo = 'lista' THEN
                           CASE WHEN c.tipo <> 'array' THEN 'precisa ser uma lista ([ ... ])'
                                WHEN r.minimo = 1 AND json_array_length(c.dono, '$.' || c.nome) = 0 THEN
                                    'a lista está vazia'
                                WHEN json_array_length(c.dono, '$.' || c.nome) > r.maximo THEN
                                    printf('a lista tem %d elementos (máximo %d)',
                                           json_array_length(c.dono, '$.' || c.nome), r.maximo)
                           END
                       WHEN r.tipo = 'inteiro' THEN
                           CASE WHEN c.tipo <> 'integer' THEN 'precisa ser um número inteiro'
                                WHEN c.valor NOT BETWEEN r.minimo AND r.maximo THEN
                                    printf('%s está fora da faixa (%d a %d)', c.valor, r.minimo,
                                           r.maximo)
                           END
                       WHEN r.tipo = 'booleano' THEN
                           iif(c.tipo IN ('true', 'false'), NULL, 'precisa ser true ou false')
                       WHEN r.tipo = 'verdadeiro' THEN
                           iif(c.tipo = 'true', NULL, 'só aceita true (para manter o dia, tire o campo)')
                       WHEN c.tipo <> 'text' THEN 'precisa ser um texto'
                       WHEN r.tipo = 'item' THEN NULL -- conferido contra a lista edital do bloco
                       WHEN r.tipo = 'chave' THEN
                           CASE WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor NOT GLOB '[a-z0-9]*'
                                     OR c.valor GLOB '*[^a-z0-9-]*'
                                     OR c.valor GLOB '*-'
                                     OR c.valor GLOB '*--*' THEN
                                    printf('"%s%s" não é uma chave válida (use a-z, 0-9 e hífen)',
                                           substr(c.valor, 1, 40), iif(length(c.valor) > 40, '…', ''))
                                WHEN length(c.valor) > r.maximo THEN
                                    printf('a chave tem %d caracteres (máximo %d)', length(c.valor),
                                           r.maximo)
                           END
                       WHEN r.tipo = 'texto' THEN
                           CASE WHEN c.valor = '' THEN 'o texto está vazio'
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor GLOB (SELECT controle FROM padrao) THEN
                                    'o texto tem caractere de controle (quebra de linha, tabulação...)'
                                WHEN c.valor GLOB (SELECT metade FROM padrao) THEN
                                    'o texto tem um \u sem par (metade de um caractere UTF-16)'
                                WHEN c.valor <> trim(c.valor, (SELECT espaco FROM padrao)) THEN
                                    'o texto tem espaço sobrando no início ou no fim'
                                WHEN c.objeto = 'bloco' AND c.nome = 'titulo'
                                     AND json_type(c.dono, '$.adicional') = 'true'
                                     AND length(c.valor) > 48 THEN
                                    printf('o texto tem %d caracteres (máximo 48 numa atividade adicional)',
                                           length(c.valor))
                                WHEN length(c.valor) > r.maximo THEN
                                    printf('o texto tem %d caracteres (máximo %d)', length(c.valor),
                                           r.maximo)
                           END
                       WHEN r.tipo = 'data' THEN
                           iif(date(c.valor) IS c.valor AND c.valor BETWEEN '1900-01-01' AND '2999-12-31',
                               NULL,
                               printf('"%s%s" não é uma data válida (use AAAA-MM-DD)',
                                      substr(c.valor, 1, 40), iif(length(c.valor) > 40, '…', '')))
                       WHEN r.tipo = 'data_hora' THEN
                           CASE WHEN datetime(c.valor) IS NOT c.valor
                                     OR c.valor NOT BETWEEN '1900-01-01' AND '3000-01-01' THEN
                                    printf('"%s%s" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)',
                                           substr(c.valor, 1, 40), iif(length(c.valor) > 40, '…', ''))
                                WHEN c.valor > :agora THEN
                                    printf('"%s" vem depois da importação (%s): escrito_em é quando você leu o banco para escrever o arquivo',
                                           c.valor, :agora)
                           END
                       WHEN r.tipo = 'hora' THEN
                           iif(c.valor GLOB '[0-2][0-9]:[0-5][0-9]' AND c.valor < '24:00', NULL,
                               printf('"%s%s" não é um horário válido (use HH:MM, de 00:00 a 23:59)',
                                      substr(c.valor, 1, 40), iif(length(c.valor) > 40, '…', '')))
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'dono'), NULL,
                               printf('"%s%s" não é um autor conhecido (use claude, codex ou dono)',
                                      substr(c.valor, 1, 40), iif(length(c.valor) > 40, '…', '')))
                       WHEN r.tipo = 'tipo' THEN
                           iif(c.valor IN (SELECT chave FROM crono_tipo), NULL,
                               printf('"%s%s" não é um tipo de bloco (use %s)',
                                      substr(c.valor, 1, 40), iif(length(c.valor) > 40, '…', ''),
                                      (SELECT group_concat(chave, ', ' ORDER BY ordem) FROM crono_tipo)))
                       WHEN r.tipo = 'unidade' THEN
                           iif(c.valor IN (SELECT chave FROM crono_unidade), NULL,
                               printf('"%s%s" não é uma unidade de meta (use %s)',
                                      substr(c.valor, 1, 40), iif(length(c.valor) > 40, '…', ''),
                                      (SELECT group_concat(chave, ', ' ORDER BY chave) FROM crono_unidade)))
                   END AS motivo
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE motivo IS NOT NULL

        -- Os elementos de edital, origem e objetivo.
        UNION ALL
        SELECT ordem_doc, passo, sub, caminho, motivo
        FROM (
            SELECT ordem_doc, passo, sub, caminho,
                   CASE
                       WHEN tipo <> 'text' THEN 'precisa ser um texto'
                       WHEN lista = 'edital' THEN
                           iif(EXISTS (SELECT 1 FROM item WHERE chave = valor), NULL,
                               printf('"%s%s" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)',
                                      substr(valor, 1, 80), iif(length(valor) > 80, '…', '')))
                       WHEN lista = 'origem' THEN
                           iif(valor GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]/[a-z0-9]*'
                               AND date(substr(valor, 1, 10)) IS substr(valor, 1, 10)
                               AND substr(valor, 12) NOT GLOB '*[^a-z0-9-]*'
                               AND substr(valor, 12) NOT GLOB '*-'
                               AND substr(valor, 12) NOT GLOB '*--*'
                               AND length(valor) <= 75, NULL,
                               printf('"%s%s" não é uma origem válida (use AAAA-MM-DD/chave-do-bloco)',
                                      substr(valor, 1, 80), iif(length(valor) > 80, '…', '')))
                       WHEN valor = '' THEN 'o texto está vazio'
                       WHEN instr(valor, char(0)) > 0 OR valor GLOB (SELECT controle FROM padrao) THEN
                           'o texto tem caractere de controle (quebra de linha, tabulação...)'
                       WHEN valor GLOB (SELECT metade FROM padrao) THEN
                           'o texto tem um \u sem par (metade de um caractere UTF-16)'
                       WHEN valor <> trim(valor, (SELECT espaco FROM padrao)) THEN
                           'o texto tem espaço sobrando no início ou no fim'
                       WHEN length(valor) > 160 THEN
                           printf('o texto tem %d caracteres (máximo 160)', length(valor))
                   END AS motivo
            FROM elemento
        )
        WHERE motivo IS NOT NULL

        -- Um item do edital ou uma origem repetida no mesmo bloco (a falha fica na segunda).
        UNION ALL
        SELECT ordem_doc, passo + 1, sub, caminho, printf('"%s" repete %s', valor, primeiro)
        FROM (
            SELECT ordem_doc, passo, sub, caminho, valor,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM elemento
            WHERE lista IN ('edital', 'origem') AND tipo = 'text'
            WINDOW mesmo AS (PARTITION BY ordem_doc, lista, valor ORDER BY sub)
        )
        WHERE posicao > 1

        -- Datas repetidas no arquivo, chaves repetidas no dia (blocos) ou no bloco (tarefas), o
        -- mesmo bloco descartado duas vezes.
        UNION ALL
        SELECT ordem_doc, 11, 0, caminho || CASE nivel WHEN 'dia' THEN '.data' WHEN 'descarte' THEN ''
                                                       ELSE '.chave' END,
               printf('"%s" repete %s%s', valor,
                      CASE nivel WHEN 'dia' THEN 'a data de ' WHEN 'descarte' THEN ''
                                 ELSE 'a chave de ' END,
                      primeiro)
        FROM (
            SELECT nivel, ordem_doc, caminho, valor,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM (
                SELECT nivel, ordem_doc, pai_doc, caminho,
                       CASE nivel WHEN 'dia' THEN data WHEN 'descarte' THEN data || '/' || bloco
                                  ELSE chave END AS valor
                FROM importacao_no
            )
            WHERE typeof(valor) = 'text'
            WINDOW mesmo AS (PARTITION BY nivel, pai_doc, valor ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        -- Um dia com "apagar" leva só a data; sem "apagar", a lista de blocos é obrigatória.
        UNION ALL
        SELECT ordem_doc, 21, 0, caminho || '.apagar', 'um dia com "apagar" leva só a data'
        FROM importacao_no
        WHERE nivel = 'dia' AND json_type(obj, '$.apagar') = 'true'
          AND (SELECT count(*) FROM jsonb_each(obj) WHERE type <> 'null') > 2

        UNION ALL
        SELECT ordem_doc, 50, 0, caminho || '.blocos',
               'campo obrigatório ausente ([] num dia de folga; "apagar": true tira o dia do plano)'
        FROM importacao_no
        WHERE nivel = 'dia' AND obj IS NOT NULL AND json_type(obj, '$.apagar') IS NOT 'true'
          AND coalesce(json_type(obj, '$.blocos'), 'null') = 'null'

        -- O dia não passa de 16 horas.
        UNION ALL
        SELECT d.ordem_doc, 51, 0, d.caminho || '.blocos',
               printf('os blocos somam %d minutos (máximo 960, 16 horas)', m.total)
        FROM (
            SELECT pai_doc, sum(obj ->> '$.minutos') AS total
            FROM importacao_no
            WHERE nivel = 'bloco' AND json_type(obj, '$.minutos') = 'integer'
            GROUP BY pai_doc
        ) AS m
        JOIN importacao_no AS d ON d.nivel = 'dia' AND d.ordem_doc = m.pai_doc
        WHERE m.total > 960

        -- Um principal por dia, e nunca numa atividade adicional.
        UNION ALL
        SELECT ordem_doc, 61, 0, caminho || '.principal',
               iif(json_type(obj, '$.adicional') = 'true',
                   'uma atividade adicional não pode ser principal',
                   printf('o dia já tem um bloco principal (%s)', primeiro))
        FROM (
            SELECT ordem_doc, caminho, obj,
                   first_value(caminho) OVER dia AS primeiro, row_number() OVER dia AS posicao
            FROM importacao_no
            WHERE nivel = 'bloco' AND json_type(obj, '$.principal') = 'true'
            WINDOW dia AS (PARTITION BY pai_doc ORDER BY ordem_doc)
        )
        WHERE posicao > 1 OR json_type(obj, '$.adicional') = 'true'

        -- Uma atividade adicional é um cartão pequeno: título, tópico e no máximo uma meta. Horário,
        -- nota e objetivo não aparecem nele, então não entram.
        UNION ALL
        SELECT n.ordem_doc, CASE c.key WHEN 'inicio' THEN 39 WHEN 'nota' THEN 79 ELSE 99 END, 0,
               n.caminho || '.' || c.key,
               printf('uma atividade adicional não leva %s (o cartão dela mostra só título, tópico e meta)',
                      iif(c.key = 'inicio', 'horário', c.key))
        FROM importacao_no AS n, jsonb_each(n.obj) AS c
        WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.adicional') = 'true'
          AND c.key IN ('inicio', 'nota', 'objetivo') AND c.type <> 'null'
          AND NOT (c.type = 'array' AND json_array_length(c.value) = 0)

        UNION ALL
        SELECT ordem_doc, 111, 0, caminho || '.tarefas',
               'uma atividade adicional tem no máximo uma tarefa (a meta que o cartão mostra)'
        FROM importacao_no
        WHERE nivel = 'bloco' AND json_type(obj, '$.adicional') = 'true'
          AND json_type(obj, '$.tarefas') = 'array' AND json_array_length(obj, '$.tarefas') > 1

        UNION ALL
        SELECT t.ordem_doc, 29, 0, t.caminho,
               'a tarefa de uma atividade adicional precisa de meta e unidade (o cartão já é a caixa de marcar)'
        FROM importacao_no AS t
        JOIN importacao_no AS b ON b.nivel = 'bloco' AND b.ordem_doc = t.pai_doc
        WHERE t.nivel = 'tarefa' AND t.obj IS NOT NULL AND json_type(b.obj, '$.adicional') = 'true'
          AND coalesce(json_type(t.obj, '$.meta'), 'null') = 'null'

        -- Horários: um bloco começa depois que o anterior com horário termina, e termina até a
        -- meia-noite.
        UNION ALL
        SELECT ordem_doc, 41, 0, caminho || '.inicio', motivo
        FROM (
            SELECT ordem_doc, caminho,
                   CASE
                       WHEN anterior IS NOT NULL AND hm < anterior_hm + coalesce(anterior_min, 0) THEN
                           printf('"%s" começa antes de %s terminar (%s + %d min = %02d:%02d)', inicio,
                                  anterior_caminho, anterior, coalesce(anterior_min, 0),
                                  (anterior_hm + coalesce(anterior_min, 0)) / 60,
                                  (anterior_hm + coalesce(anterior_min, 0)) % 60)
                       WHEN hm + coalesce(minutos, 0) > 1440 THEN
                           printf('o bloco começa às %s e passa da meia-noite (%d min)', inicio, minutos)
                   END AS motivo
            FROM (
                SELECT ordem_doc, caminho, inicio, hm, minutos,
                       lag(inicio) OVER dia AS anterior, lag(hm) OVER dia AS anterior_hm,
                       lag(minutos) OVER dia AS anterior_min, lag(caminho) OVER dia AS anterior_caminho
                FROM (
                    SELECT ordem_doc, pai_doc, caminho, obj ->> '$.inicio' AS inicio,
                           substr(obj ->> '$.inicio', 1, 2) * 60 + substr(obj ->> '$.inicio', 4, 2) AS hm,
                           iif(json_type(obj, '$.minutos') = 'integer', obj ->> '$.minutos', NULL)
                               AS minutos
                    FROM importacao_no
                    WHERE nivel = 'bloco' AND json_type(obj, '$.inicio') = 'text'
                      AND (obj ->> '$.inicio') GLOB '[0-2][0-9]:[0-5][0-9]'
                      AND (obj ->> '$.inicio') < '24:00'
                )
                WINDOW dia AS (PARTITION BY pai_doc ORDER BY ordem_doc)
            )
        )
        WHERE motivo IS NOT NULL

        -- meta e unidade vêm juntas ou não vêm.
        UNION ALL
        SELECT ordem_doc, 31, 0, caminho || '.' || iif(tem_meta, 'unidade', 'meta'),
               'campo obrigatório quando há ' || iif(tem_meta, 'meta', 'unidade')
        FROM (
            SELECT ordem_doc, caminho,
                   coalesce(json_type(obj, '$.meta'), 'null') <> 'null' AS tem_meta,
                   coalesce(json_type(obj, '$.unidade'), 'null') <> 'null' AS tem_unidade
            FROM importacao_no
            WHERE nivel = 'tarefa' AND obj IS NOT NULL
        )
        WHERE tem_meta <> tem_unidade

        -- O item de uma tarefa é um dos itens do bloco.
        UNION ALL
        SELECT t.ordem_doc, 51, 0, t.caminho || '.item',
               printf('"%s%s" não está na lista edital do bloco', substr(t.obj ->> '$.item', 1, 80),
                      iif(length(t.obj ->> '$.item') > 80, '…', ''))
        FROM importacao_no AS t
        JOIN importacao_no AS b ON b.nivel = 'bloco' AND b.ordem_doc = t.pai_doc
        WHERE t.nivel = 'tarefa' AND json_type(t.obj, '$.item') = 'text'
          AND NOT EXISTS (SELECT 1 FROM jsonb_each(b.obj, '$.edital') AS e
                          WHERE json_type(b.obj, '$.edital') = 'array' AND e.atom = t.obj ->> '$.item')

        -- As caixas de marcar vêm antes das metas: a ordem do arquivo é a da tela.
        UNION ALL
        SELECT ordem_doc, 61, 0, caminho,
               'as caixas de marcar vêm antes das metas (a tela mostra nessa ordem)'
        FROM (
            SELECT ordem_doc, caminho, obj,
                   max(coalesce(json_type(obj, '$.meta'), 'null') <> 'null') OVER (
                       PARTITION BY pai_doc ORDER BY ordem_doc
                       ROWS BETWEEN UNBOUNDED PRECEDING AND 1 PRECEDING) AS meta_antes
            FROM importacao_no
            WHERE nivel = 'tarefa' AND obj IS NOT NULL
        )
        WHERE meta_antes AND coalesce(json_type(obj, '$.meta'), 'null') = 'null'
    )
SELECT iif(caminho = '', motivo, caminho || ': ' || motivo)
FROM falha
ORDER BY ordem_doc, passo, sub, caminho
LIMIT 1;

-- 3. O arquivo já em linhas das tabelas (o arquivo é válido daqui em diante), e o que acontece
--    com cada dia: novo, alterado, igual (nada muda, nem o autor), apagado ou ausente ("apagar"
--    num dia que não tinha plano). null e [] num campo opcional são o mesmo que ausente.
CREATE TEMP TABLE importacao_bloco AS
SELECT data, chave, ordem, ordem_doc, caminho, obj ->> '$.tipo' AS tipo, obj ->> '$.titulo' AS titulo,
       obj ->> '$.inicio' AS inicio, obj ->> '$.minutos' AS minutos,
       coalesce(obj ->> '$.principal', 0) AS principal,
       coalesce(obj ->> '$.adicional', 0) AS adicional, obj ->> '$.nota' AS nota,
       (SELECT group_concat(o.value, char(10) ORDER BY o.key)
        FROM jsonb_each(obj, '$.objetivo') AS o
        WHERE json_type(obj, '$.objetivo') = 'array') AS objetivo
FROM importacao_no
WHERE nivel = 'bloco';

CREATE TEMP TABLE importacao_tarefa AS
SELECT data, bloco, chave, ordem, ordem_doc, caminho, obj ->> '$.texto' AS texto,
       obj ->> '$.meta' AS meta, obj ->> '$.unidade' AS unidade, obj ->> '$.item' AS item
FROM importacao_no
WHERE nivel = 'tarefa';

CREATE TEMP TABLE importacao_item AS
SELECT n.data, n.chave AS bloco, e.value AS item, e.key AS ordem
FROM importacao_no AS n, jsonb_each(n.obj, '$.edital') AS e
WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.edital') = 'array';

CREATE TEMP TABLE importacao_origem AS
SELECT n.data, n.chave AS bloco, substr(e.value, 1, 10) AS origem_data,
       substr(e.value, 12) AS origem_bloco, e.key AS ordem, n.ordem_doc,
       n.caminho || '.origem[' || e.key || ']' AS caminho
FROM importacao_no AS n, jsonb_each(n.obj, '$.origem') AS e
WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.origem') = 'array';

-- A comparação com o banco é por dia.
CREATE INDEX temp.importacao_bloco_data ON importacao_bloco (data);
CREATE INDEX temp.importacao_tarefa_data ON importacao_tarefa (data);
CREATE INDEX temp.importacao_item_data ON importacao_item (data);
CREATE INDEX temp.importacao_origem_data ON importacao_origem (data);

CREATE TEMP TABLE importacao_dia AS
SELECT data, caminho, ordem_doc, apagar, titulo, nota,
       CASE WHEN NOT existe THEN iif(apagar, 'ausente', 'novo')
            WHEN apagar THEN 'apagado'
            WHEN EXISTS (SELECT 1 FROM crono_dia AS c
                         WHERE c.data = n.data AND c.titulo IS n.titulo AND c.nota IS n.nota)
                 AND NOT EXISTS (SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal,
                                        adicional, nota, objetivo
                                 FROM importacao_bloco WHERE data = n.data
                                 EXCEPT
                                 SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal,
                                        adicional, nota, objetivo
                                 FROM crono_bloco WHERE data = n.data)
                 AND NOT EXISTS (SELECT chave FROM crono_bloco WHERE data = n.data
                                 EXCEPT
                                 SELECT chave FROM importacao_bloco WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, chave, ordem, texto, meta, unidade, item
                                 FROM importacao_tarefa WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, chave, ordem, texto, meta, unidade, item
                                 FROM crono_tarefa WHERE data = n.data)
                 AND NOT EXISTS (SELECT bloco, chave FROM crono_tarefa WHERE data = n.data
                                 EXCEPT
                                 SELECT bloco, chave FROM importacao_tarefa WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, item, ordem FROM importacao_item WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, item, ordem FROM crono_bloco_item WHERE data = n.data)
                 AND NOT EXISTS (SELECT bloco, item FROM crono_bloco_item WHERE data = n.data
                                 EXCEPT
                                 SELECT bloco, item FROM importacao_item WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, origem_data, origem_bloco, ordem
                                 FROM importacao_origem WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, origem_data, origem_bloco, ordem
                                 FROM crono_bloco_origem WHERE data = n.data)
                 AND NOT EXISTS (SELECT bloco, origem_data, origem_bloco
                                 FROM crono_bloco_origem WHERE data = n.data
                                 EXCEPT
                                 SELECT bloco, origem_data, origem_bloco
                                 FROM importacao_origem WHERE data = n.data)
                THEN 'igual'
            ELSE 'alterado'
       END AS estado
FROM (
    SELECT data, caminho, ordem_doc, json_type(obj, '$.apagar') IS 'true' AS apagar,
           obj ->> '$.titulo' AS titulo, obj ->> '$.nota' AS nota,
           EXISTS (SELECT 1 FROM crono_dia AS c WHERE c.data = importacao_no.data) AS existe
    FROM importacao_no
    WHERE nivel = 'dia'
) AS n;

-- Os descartes: novo, alterado (outro motivo) ou igual.
CREATE TEMP TABLE importacao_descarte AS
SELECT n.data, n.bloco, n.obj ->> '$.motivo' AS motivo, n.ordem_doc, n.caminho,
       CASE WHEN d.data IS NULL THEN 'novo' WHEN d.motivo IS n.obj ->> '$.motivo' THEN 'igual'
            ELSE 'alterado' END AS estado
FROM importacao_no AS n
LEFT JOIN crono_bloco_descarte AS d ON d.data = n.data AND d.bloco = n.bloco
WHERE n.nivel = 'descarte';

-- 4. Validação contra o que está no banco:
--    - o passado é registro: um dia anterior a hoje que já tem plano não muda nem sai (um arquivo
--      pode repeti-lo igual), e um dia passado sem plano não ganha um;
--    - um arquivo velho não desfaz o trabalho de outro: o dia que mudou depois que o arquivo foi
--      escrito (plano.escrito_em) não é reescrito por ele;
--    - o progresso nunca fica sem dono nem muda de sentido: um dia que muda continua com todo bloco
--      que tem progresso (concluído, tarefa feita ou sessão de foco ligada), com o mesmo tipo e os
--      mesmos itens do edital, e o bloco continua com toda tarefa feita, medindo o mesmo (unidade
--      e item);
--    - origens e descartes apontam para blocos que existem depois da importação, de hoje ou de um
--      dia que passou.
WITH
    muda AS (SELECT * FROM importacao_dia WHERE estado IN ('alterado', 'apagado')),
    progresso (data, bloco) AS (
        SELECT data, bloco FROM crono_bloco_feito
        UNION SELECT data, bloco FROM crono_tarefa_feito
        UNION SELECT bloco_data, bloco FROM sessao_foco WHERE bloco IS NOT NULL
    ),
    final_bloco (data, chave) AS (
        SELECT data, chave FROM crono_bloco WHERE data NOT IN (SELECT data FROM importacao_dia)
        UNION ALL
        SELECT data, chave FROM importacao_bloco
        WHERE data IN (SELECT data FROM importacao_dia WHERE NOT apagar)
    ),
    falha (ordem_doc, passo, caminho, motivo) AS (
        SELECT ordem_doc, 0, caminho,
               printf('o dia %s já passou e o plano dele fica como registro; replaneje o que ficou para hoje ou depois',
                      data)
        FROM muda
        WHERE data < date(:agora, (SELECT desvio FROM v_virada))

        UNION ALL
        SELECT ordem_doc, 0, caminho,
               printf('o dia %s já passou e não tinha plano; um plano novo vale de hoje em diante',
                      data)
        FROM importacao_dia
        WHERE estado = 'novo' AND data < date(:agora, (SELECT desvio FROM v_virada))

        UNION ALL
        SELECT m.ordem_doc, 1, m.caminho,
               printf('o dia %s mudou depois que este arquivo foi escrito (%s): %s importou "%s" em %s; leia o dia de novo (v_crono_dia_json) e refaça o arquivo',
                      m.data, jsonb(:json) ->> '$.plano.escrito_em', p.autor, p.chave, p.importado_em)
        FROM muda AS m
        JOIN crono_dia AS d ON d.data = m.data
        JOIN crono_plano AS p ON p.id = d.plano
        WHERE p.importado_em > jsonb(:json) ->> '$.plano.escrito_em'

        UNION ALL
        SELECT m.ordem_doc, 2, m.caminho || iif(m.apagar, '.apagar', '.blocos'),
               printf('o bloco "%s" tem progresso (concluído, tarefa feita ou sessão de foco) e precisa continuar no dia, com a mesma chave',
                      p.bloco)
        FROM (
            SELECT data, bloco FROM progresso
            EXCEPT SELECT data, chave FROM importacao_bloco
        ) AS p
        JOIN muda AS m ON m.data = p.data

        UNION ALL
        SELECT b.ordem_doc, 3, b.caminho || '.tipo',
               printf('o bloco "%s" tem progresso e o tipo dele não muda (é %s); para outro tipo de trabalho, use outra chave',
                      b.chave, c.tipo)
        FROM importacao_bloco AS b
        JOIN crono_bloco AS c ON c.data = b.data AND c.chave = b.chave
        JOIN progresso AS p ON p.data = b.data AND p.bloco = b.chave
        WHERE b.data IN (SELECT data FROM muda) AND b.tipo IS NOT c.tipo

        UNION ALL
        SELECT b.ordem_doc, 4, b.caminho || '.edital',
               printf('o bloco "%s" tem progresso e os itens do edital dele não mudam; para outro assunto, use outra chave',
                      b.chave)
        FROM importacao_bloco AS b
        JOIN crono_bloco AS c ON c.data = b.data AND c.chave = b.chave
        JOIN progresso AS p ON p.data = b.data AND p.bloco = b.chave
        WHERE b.data IN (SELECT data FROM muda)
          AND (EXISTS (SELECT item FROM crono_bloco_item WHERE data = b.data AND bloco = b.chave
                       EXCEPT
                       SELECT item FROM importacao_item WHERE data = b.data AND bloco = b.chave)
               OR EXISTS (SELECT item FROM importacao_item WHERE data = b.data AND bloco = b.chave
                          EXCEPT
                          SELECT item FROM crono_bloco_item WHERE data = b.data AND bloco = b.chave))

        UNION ALL
        SELECT b.ordem_doc, 5, b.caminho || '.tarefas',
               printf('a tarefa "%s" tem progresso e precisa continuar no bloco, com a mesma chave',
                      p.tarefa)
        FROM (
            SELECT data, bloco, tarefa FROM crono_tarefa_feito
            WHERE data IN (SELECT data FROM muda)
            EXCEPT SELECT data, bloco, chave FROM importacao_tarefa
        ) AS p
        JOIN importacao_bloco AS b ON b.data = p.data AND b.chave = p.bloco

        UNION ALL
        SELECT t.ordem_doc, 6, t.caminho,
               printf('a tarefa "%s" tem progresso e continua medindo o mesmo (%s%s); para medir outra coisa, use outra chave',
                      t.chave, coalesce('meta em ' || c.unidade, 'caixa de marcar'),
                      coalesce(', item ' || c.item, ''))
        FROM importacao_tarefa AS t
        JOIN crono_tarefa AS c ON c.data = t.data AND c.bloco = t.bloco AND c.chave = t.chave
        JOIN crono_tarefa_feito AS f ON f.data = t.data AND f.bloco = t.bloco AND f.tarefa = t.chave
        WHERE t.data IN (SELECT data FROM muda)
          AND (t.unidade IS NOT c.unidade OR t.item IS NOT c.item)

        UNION ALL
        SELECT o.ordem_doc, 7, o.caminho,
               CASE
                   WHEN o.origem_data >= o.data THEN
                       printf('"%s/%s" não é de um dia anterior ao deste bloco (%s)', o.origem_data,
                              o.origem_bloco, o.data)
                   WHEN o.origem_data > date(:agora, (SELECT desvio FROM v_virada)) THEN
                       printf('"%s/%s" ainda não chegou: a origem é um bloco de hoje ou de um dia que passou',
                              o.origem_data, o.origem_bloco)
                   ELSE printf('"%s/%s" não é um bloco do plano', o.origem_data, o.origem_bloco)
               END
        FROM importacao_origem AS o
        WHERE o.origem_data >= o.data OR o.origem_data > date(:agora, (SELECT desvio FROM v_virada))
           OR NOT EXISTS (SELECT 1 FROM final_bloco AS f
                          WHERE f.data = o.origem_data AND f.chave = o.origem_bloco)

        UNION ALL
        SELECT d.ordem_doc, 0, d.caminho,
               iif(d.data > date(:agora, (SELECT desvio FROM v_virada)),
                   printf('o bloco é de %s, que ainda não chegou: só se descarta um bloco de hoje ou de um dia que passou',
                          d.data),
                   printf('"%s/%s" não é um bloco do plano', d.data, d.bloco))
        FROM importacao_descarte AS d
        WHERE d.data > date(:agora, (SELECT desvio FROM v_virada))
           OR NOT EXISTS (SELECT 1 FROM final_bloco AS f WHERE f.data = d.data AND f.chave = d.bloco)
    )
SELECT caminho || ': ' || motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 1;

-- 5. Gravação. A importação entra no histórico se mudou algum dia ou descarte.
INSERT INTO crono_plano (chave, autor, escrito_em, importado_em, nota)
SELECT j ->> '$.plano.chave', j ->> '$.plano.autor', j ->> '$.plano.escrito_em', :agora,
       j ->> '$.plano.nota'
FROM (SELECT jsonb(:json) AS j)
WHERE EXISTS (SELECT 1 FROM importacao_dia WHERE estado IN ('novo', 'alterado', 'apagado'))
   OR EXISTS (SELECT 1 FROM importacao_descarte WHERE estado <> 'igual');

-- O conteúdo que sai fica guardado, no formato do arquivo.
INSERT INTO crono_dia_versao (data, substituida_por, plano, conteudo)
SELECT v.data, (SELECT max(id) FROM crono_plano), d.plano, v.json
FROM v_crono_dia_json AS v
JOIN crono_dia AS d ON d.data = v.data
WHERE v.data IN (SELECT data FROM importacao_dia WHERE estado IN ('alterado', 'apagado'));

-- Os dias que mudam saem inteiros (blocos, tarefas, ligações e origens vão junto, em cascata). O
-- progresso fica: é preso às chaves, não às linhas.
DELETE FROM crono_dia
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('alterado', 'apagado'));

INSERT INTO crono_dia (data, plano, titulo, nota)
SELECT data, (SELECT max(id) FROM crono_plano), titulo, nota
FROM importacao_dia
WHERE estado IN ('novo', 'alterado')
ORDER BY data;

INSERT INTO crono_bloco (data, chave, ordem, tipo, titulo, inicio, minutos, principal, adicional,
                         nota, objetivo)
SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal, adicional, nota, objetivo
FROM importacao_bloco
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_item (data, bloco, item, ordem)
SELECT data, bloco, item, ordem
FROM importacao_item
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_tarefa (data, bloco, chave, ordem, texto, meta, unidade, item)
SELECT data, bloco, chave, ordem, texto, meta, unidade, item
FROM importacao_tarefa
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_origem (data, bloco, origem_data, origem_bloco, ordem)
SELECT data, bloco, origem_data, origem_bloco, ordem
FROM importacao_origem
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_descarte (data, bloco, plano, motivo)
SELECT data, bloco, (SELECT max(id) FROM crono_plano), motivo
FROM importacao_descarte
WHERE estado <> 'igual'
ON CONFLICT (data, bloco) DO UPDATE SET plano = excluded.plano, motivo = excluded.motivo;

-- O resumo para o C: dias por estado e blocos descartados (novos ou com outro motivo).
CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_dia GROUP BY estado
UNION ALL
SELECT 'descartado', count(*) FROM importacao_descarte WHERE estado <> 'igual' HAVING count(*) > 0;

DROP TABLE temp.importacao_no;
DROP TABLE temp.importacao_bloco;
DROP TABLE temp.importacao_tarefa;
DROP TABLE temp.importacao_item;
DROP TABLE temp.importacao_origem;
DROP TABLE temp.importacao_dia;
DROP TABLE temp.importacao_descarte;
