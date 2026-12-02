-- db_importar_conclusoes.sql — importação das conclusões do agente, no formato
-- "concurseiro-conclusoes" (brain/API/conteudo/plano.md): os objetivos do Cronograma que só o
-- agente conclui (crono_tarefa.conclui = 'agente', migração 15), concluídos ou reabertos, com a
-- nota dele.
--
-- db_import_conclusoes roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C) e :agora à hora local da importação. Só as
-- validações (2 e 3) devolvem linhas: as falhas (caminho, código, motivo), até 51
-- (brain/API/conteudo/README.md, "O que a importação devolve"). No fim ficam temp.importacao_objeto
-- (tipo, chave, estado, ordem) e temp.importacao_resumo (estado, n): o C lê delas o resultado e o
-- resumo e as apaga antes do COMMIT.
--
-- A conclusão é do agente e pode mudar (ele reabre o que concluiu cedo demais): o arquivo diz o
-- estado de cada objetivo citado, e o que ele não cita fica como está. Limites: 100 conclusões por
-- arquivo, nota até 1000 caracteres, em markdown (migração 58: o aviso sob o objetivo).

-- 1. As conclusões do arquivo, uma por linha.
CREATE TEMP TABLE importacao_conclusao AS
SELECT 'c' || printf('%03d', e.key) AS ordem_doc, 'conclusoes[' || e.key || ']' AS caminho,
       e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.conclusoes') AS e
WHERE json_type(a.j, '$.conclusoes') = 'array' AND e.key < 100;

-- 2. Validação da forma, campo a campo contra a tabela `regra`; as falhas saem na ordem do
--    arquivo.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    -- controle: C0, DEL, C1 e os separadores de linha e parágrafo (U+2028, U+2029); controle_md: o
    -- mesmo sem a tabulação e a quebra de linha, que o markdown da nota aceita.
    padrao (controle, controle_md, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(1) || '-' || char(8) || char(11) || '-' || char(31) || char(127)
               || char(128) || '-' || char(159) || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    regra (objeto, campo, passo, tipo, obrigatorio, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL),
               ('raiz', 'cargo', 4, 'cargo', 0, NULL),
               ('raiz', 'autor', 3, 'autor', 1, NULL),
               ('raiz', 'conclusoes', 0, 'lista', 1, 100),
               ('conclusao', 'data', 10, 'data', 1, NULL),
               ('conclusao', 'bloco', 20, 'chave', 1, 64),
               ('conclusao', 'tarefa', 30, 'chave', 1, 64),
               ('conclusao', 'concluida', 40, 'booleano', 1, NULL),
               ('conclusao', 'em', 50, 'data_hora', 0, NULL),
               ('conclusao', 'nota', 60, 'markdown', 0, 1000)
    ),
    objeto (ordem_doc, prefixo, tipo, obj) AS (
        SELECT '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'conclusao', obj FROM importacao_conclusao
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz', iif(c.key = 'conclusoes', 'c', ''), o.ordem_doc), o.tipo,
               iif(c.type = 'array', json_array_length(c.value), NULL), c.key, o.prefixo || c.key,
               c.type, c.atom
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT '', 0, '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        -- O cargo do arquivo (brain/API/banco-de-dados.md, "O cargo e o escopo"): o de "cargo" é um
        -- cargo importado; sem "cargo", o cargo em uso, que precisa existir (o do edital em estudo,
        -- ou o das chaves que o arquivo cita).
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
        SELECT ordem_doc, 0, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_conclusao
        WHERE tipo <> 'object'

        UNION ALL
        SELECT ordem_doc, 5, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz', iif(r.campo = 'conclusoes', 'c', ''), o.ordem_doc), r.passo,
               o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        -- Cada falha é o par [código, motivo].
        UNION ALL
        SELECT ordem_doc, passo, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 6) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-conclusoes' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-conclusoes"'))
                       WHEN r.tipo = 'versao' THEN
                           CASE WHEN c.tipo <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN c.valor <> 1 THEN
                                    json_array('formato',
                                               printf('a versão %s não é lida por este programa (ele lê a versão 1)',
                                                      c.valor))
                           END
                       WHEN r.tipo = 'lista' THEN
                           CASE WHEN c.tipo <> 'array' THEN
                                    json_array('tipo', 'precisa ser uma lista ([ ... ])')
                                WHEN c.elementos = 0 THEN json_array('vazio', 'a lista está vazia')
                                WHEN c.elementos > r.maximo THEN
                                    json_array('tamanho',
                                               printf('a lista tem %d elementos (máximo %d)',
                                                      c.elementos, r.maximo))
                           END
                       WHEN r.tipo = 'booleano' THEN
                           iif(c.tipo IN ('true', 'false'), NULL,
                               json_array('tipo', 'precisa ser true ou false'))
                       WHEN c.tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN r.tipo = 'cargo' THEN
                           iif(c.valor GLOB '[a-z0-9]*/[a-z0-9]*' AND c.valor NOT GLOB '*/*/*'
                               AND c.valor NOT GLOB '*[^a-z0-9/-]*' AND instr(c.valor, char(0)) = 0
                               AND length(c.valor) <= 129, NULL,
                               json_array('valor',
                                          printf('"%s%s" não é a chave de um cargo (edital/cargo, como em "concordia-2026/analista")',
                                                 substr(c.valor, 1, 60),
                                                 iif(length(c.valor) > 60, '…', ''))))
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'gemini'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um agente (use claude, codex ou gemini: o dono marca os objetivos dele na tela)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'chave' THEN
                           CASE WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor NOT GLOB '[a-z0-9]*'
                                     OR c.valor GLOB '*[^a-z0-9-]*'
                                     OR c.valor GLOB '*-'
                                     OR c.valor GLOB '*--*' THEN
                                    json_array('valor',
                                               printf('"%s%s" não é uma chave válida (use a-z, 0-9 e hífen)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', '')))
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('a chave tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                           END
                       WHEN r.tipo IN ('texto', 'markdown') THEN
                           CASE WHEN c.valor = '' THEN json_array('vazio', 'o texto está vazio')
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor GLOB (SELECT iif(r.tipo = 'markdown', controle_md,
                                                                 controle)
                                                      FROM padrao) THEN
                                    json_array('texto',
                                               iif(r.tipo = 'markdown',
                                                   'o texto tem caractere de controle (só a quebra de linha e a tabulação são aceitas)',
                                                   'o texto tem caractere de controle (quebra de linha, tabulação...)'))
                                WHEN c.valor GLOB (SELECT metade FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem um \u sem par (metade de um caractere UTF-16)')
                                WHEN c.valor <> trim(c.valor, (SELECT espaco || iif(r.tipo = 'markdown',
                                                                                    char(9, 10), '')
                                                               FROM padrao)) THEN
                                    json_array('texto',
                                               iif(r.tipo = 'markdown',
                                                   'o texto tem espaço ou quebra de linha sobrando no início ou no fim',
                                                   'o texto tem espaço sobrando no início ou no fim'))
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('o texto tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                           END
                       WHEN r.tipo = 'data' THEN
                           iif(date(c.valor) IS c.valor AND c.valor BETWEEN '1900-01-01' AND '2999-12-31',
                               NULL,
                               json_array('valor',
                                          printf('"%s%s" não é uma data válida (use AAAA-MM-DD)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'data_hora' THEN
                           CASE WHEN datetime(c.valor) IS NOT c.valor
                                     OR c.valor NOT BETWEEN '1900-01-01' AND '3000-01-01' THEN
                                    json_array('valor',
                                               printf('"%s%s" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', '')))
                                WHEN c.valor > :agora THEN
                                    json_array('regra',
                                               printf('"%s" vem depois da importação (%s): a conclusão é do que já aconteceu',
                                                      c.valor, :agora))
                           END
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE par IS NOT NULL

        -- Concluir pede o instante; reabrir não leva instante nem nota.
        UNION ALL
        SELECT ordem_doc, 51, caminho || '.em', 'ausente', 'campo obrigatório quando concluida é true'
        FROM importacao_conclusao
        WHERE json_type(obj, '$.concluida') = 'true'
          AND coalesce(json_type(obj, '$.em'), 'null') = 'null'

        UNION ALL
        SELECT ordem_doc, 52, caminho || '.' || c.key, 'regra',
               printf('reabrir (concluida false) não leva %s', c.key)
        FROM importacao_conclusao, jsonb_each(obj) AS c
        WHERE json_type(obj, '$.concluida') = 'false' AND c.key IN ('em', 'nota')
          AND c.type <> 'null'

        -- O mesmo objetivo duas vezes no arquivo.
        UNION ALL
        SELECT ordem_doc, 70, caminho, 'repetido',
               printf('repete o objetivo "%s/%s/%s" de %s', data, bloco, tarefa, primeiro)
        FROM (
            SELECT ordem_doc, caminho, obj ->> '$.data' AS data, obj ->> '$.bloco' AS bloco,
                   obj ->> '$.tarefa' AS tarefa,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM importacao_conclusao
            WHERE obj IS NOT NULL
            WINDOW mesmo AS (PARTITION BY obj ->> '$.data', obj ->> '$.bloco', obj ->> '$.tarefa'
                             ORDER BY ordem_doc)
        )
        WHERE posicao > 1
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 3. Contra o banco: o objetivo existe no plano e é do agente.
SELECT c.caminho, iif(t.chave IS NULL, 'referencia', 'protegido'),
       CASE WHEN t.chave IS NULL THEN
                printf('o objetivo "%s" do bloco "%s/%s" não está no plano (v_crono_dia_json mostra os objetivos de cada dia)',
                       c.obj ->> '$.tarefa', c.obj ->> '$.data', c.obj ->> '$.bloco')
            ELSE printf('o objetivo "%s" é do dono (ele marca na tela); o agente conclui só os objetivos com "conclui": "agente"',
                        t.chave)
       END
FROM importacao_conclusao AS c
LEFT JOIN crono_tarefa AS t
    ON t.data = c.obj ->> '$.data' AND t.bloco = c.obj ->> '$.bloco'
   AND t.chave = c.obj ->> '$.tarefa'
WHERE t.chave IS NULL OR t.conclui <> 'agente'
ORDER BY c.ordem_doc
LIMIT 51;

-- 4. O que acontece com cada objetivo: concluído (novo ou com outro instante ou nota), reaberto,
--    igual (já estava assim).
CREATE TEMP TABLE importacao_conclusao_estado AS
SELECT c.ordem_doc, c.obj ->> '$.data' AS data, c.obj ->> '$.bloco' AS bloco,
       c.obj ->> '$.tarefa' AS tarefa, json_type(c.obj, '$.concluida') = 'true' AS concluida,
       c.obj ->> '$.em' AS em, c.obj ->> '$.nota' AS nota,
       CASE WHEN json_type(c.obj, '$.concluida') = 'true' THEN
                iif(f.tarefa IS NOT NULL AND f.por = 'agente' AND f.atualizado_em = c.obj ->> '$.em'
                        AND f.nota IS c.obj ->> '$.nota',
                    'igual', 'concluido')
            ELSE iif(f.tarefa IS NULL, 'igual', 'reaberto')
       END AS estado
FROM importacao_conclusao AS c
LEFT JOIN crono_tarefa_feito AS f
    ON f.data = c.obj ->> '$.data' AND f.bloco = c.obj ->> '$.bloco'
   AND f.tarefa = c.obj ->> '$.tarefa';

-- 5. Gravação.
-- No cargo do arquivo (o cargo em uso durante a importação: db_import_scope_begin).
INSERT INTO crono_tarefa_feito_todos (cargo, data, bloco, tarefa, quantidade, atualizado_em, por,
                                      nota)
SELECT (SELECT cargo FROM v_escopo), data, bloco, tarefa, 1, em, 'agente', nota
FROM importacao_conclusao_estado
WHERE estado = 'concluido'
ON CONFLICT (cargo, data, bloco, tarefa) DO UPDATE SET
    quantidade = 1, atualizado_em = excluded.atualizado_em, por = 'agente', nota = excluded.nota;

DELETE FROM crono_tarefa_feito_todos
WHERE cargo = (SELECT cargo FROM v_escopo)
  AND (data, bloco, tarefa) IN (SELECT data, bloco, tarefa FROM importacao_conclusao_estado
                                WHERE estado = 'reaberto');

-- 6. O resultado de cada objetivo (o C lê e apaga temp.importacao_objeto) e o resumo dele.
CREATE TEMP TABLE importacao_objeto AS
SELECT 'objetivo' AS tipo, data || '/' || bloco || '/' || tarefa AS chave, estado,
       ordem_doc AS ordem
FROM importacao_conclusao_estado;

CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_objeto GROUP BY estado;

DROP TABLE temp.importacao_conclusao;
DROP TABLE temp.importacao_conclusao_estado;
