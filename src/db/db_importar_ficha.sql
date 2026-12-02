-- db_importar_ficha.sql — importação da ficha do edital, no formato "concurseiro-ficha"
-- (brain/API/conteudo/ficha.md): o que Configurações mostra dos dados de um edital, montado
-- pelo agente para cada edital (as colunas, com título, ícone, cor e linhas; os blocos de texto).
--
-- db_import_ficha roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C) e :agora à hora local da importação. Só a
-- validação (2) devolve linhas: as falhas (caminho, código, motivo), até 51
-- (brain/API/conteudo/README.md, "O que a importação devolve"). No fim ficam temp.importacao_objeto
-- (tipo, chave, estado, ordem) e temp.importacao_resumo (estado, n): o C lê delas o resultado e o
-- resumo e as apaga antes do COMMIT.
--
-- Limites: 1 a 4 colunas, de 1 a 10 linhas cada; até 4 blocos. Uma linha traz o valor (um texto)
-- ou a contagem (uma data: o app mostra quantos dias faltam, contados no dia em que o dono olha).
-- A ficha do cargo é trocada inteira; a mesma ficha de novo passa sem mudar nada.

-- 1. Os objetos do arquivo: a raiz, as colunas, as linhas de cada coluna e os blocos (a descida
--    para no limite de cada lista).
CREATE TEMP TABLE importacao_ficha_objeto AS
WITH a (j) AS (SELECT jsonb(:json))
SELECT '' AS ordem_doc, '' AS prefixo, 'raiz' AS tipo, iif(json_type(j) = 'object', j, NULL) AS obj,
       json_type(j) AS forma
FROM a
UNION ALL
SELECT printf('c%02d', c.key), 'colunas[' || c.key || '].', 'coluna',
       iif(c.type = 'object', c.value, NULL), c.type
FROM a, jsonb_each(a.j, '$.colunas') AS c
WHERE json_type(a.j, '$.colunas') = 'array' AND c.key < 4
UNION ALL
SELECT printf('c%02d-l%02d', c.key, l.key), 'colunas[' || c.key || '].linhas[' || l.key || '].',
       'linha', iif(l.type = 'object', l.value, NULL), l.type
FROM a, jsonb_each(a.j, '$.colunas') AS c, jsonb_each(c.value, '$.linhas') AS l
WHERE json_type(a.j, '$.colunas') = 'array' AND c.key < 4 AND c.type = 'object'
  AND json_type(c.value, '$.linhas') = 'array' AND l.key < 10
UNION ALL
SELECT printf('d%02d', b.key), 'blocos[' || b.key || '].', 'bloco',
       iif(b.type = 'object', b.value, NULL), b.type
FROM a, jsonb_each(a.j, '$.blocos') AS b
WHERE json_type(a.j, '$.blocos') = 'array' AND b.key < 4;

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
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo, valores) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL, NULL),
               ('raiz', 'cargo', 3, 'cargo', 0, NULL, NULL, NULL),
               ('raiz', 'autor', 4, 'autor', 1, NULL, NULL, NULL),
               ('raiz', 'colunas', 5, 'lista', 1, 1, 4, NULL),
               ('raiz', 'blocos', 6, 'lista', 0, 0, 4, NULL),
               ('coluna', 'titulo', 10, 'texto', 1, NULL, 60, NULL),
               ('coluna', 'icone', 20, 'icone', 0, NULL, 64, NULL),
               ('coluna', 'cor', 30, 'enum', 0, NULL, NULL,
                '|verde|azul|violeta|ambar|laranja|ciano|vermelho|neutro|'),
               ('coluna', 'linhas', 40, 'lista', 1, 1, 10, NULL),
               ('linha', 'rotulo', 10, 'texto', 1, NULL, 40, NULL),
               ('linha', 'valor', 20, 'texto', 0, NULL, 200, NULL),
               ('linha', 'contagem', 30, 'data', 0, NULL, NULL, NULL),
               ('linha', 'destaque', 40, 'booleano', 0, NULL, NULL, NULL),
               ('bloco', 'titulo', 10, 'texto', 1, NULL, 80, NULL),
               ('bloco', 'icone', 20, 'icone', 0, NULL, 64, NULL),
               ('bloco', 'cor', 30, 'enum', 0, NULL, NULL,
                '|verde|azul|violeta|ambar|laranja|ciano|vermelho|neutro|'),
               ('bloco', 'texto', 40, 'texto', 1, NULL, 400, NULL)
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT o.ordem_doc, o.tipo, iif(c.type = 'array', json_array_length(c.value), NULL), c.key,
               o.prefixo || c.key, c.type, c.atom
        FROM importacao_ficha_objeto AS o, jsonb_each(o.obj) AS c
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT '', 0, '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        -- O cargo do arquivo (brain/API/banco-de-dados.md, "O cargo e o escopo"): o de "cargo" é um
        -- cargo importado; sem "cargo", o cargo em uso, que precisa existir.
        UNION ALL
        SELECT '', 3, 'cargo', 'referencia',
               printf('"%s" não é um cargo de edital importado (importe o edital antes)',
                      j ->> '$.cargo')
        FROM arquivo
        WHERE json_type(j, '$.cargo') = 'text'
          AND NOT EXISTS (SELECT 1 FROM cargo WHERE chave = j ->> '$.cargo')
          AND (j ->> '$.cargo') GLOB '[a-z0-9]*/[a-z0-9]*' AND (j ->> '$.cargo') NOT GLOB '*/*/*'
          AND (j ->> '$.cargo') NOT GLOB '*[^a-z0-9/-]*' AND instr((j ->> '$.cargo'), char(0)) = 0
          AND length((j ->> '$.cargo')) <= 129

        UNION ALL
        SELECT '', 3, '', 'referencia',
               'não há edital em estudo: importe um edital antes, ou diga em "cargo" de qual cargo é esta ficha'
        FROM arquivo
        WHERE json_type(j) = 'object' AND coalesce(json_type(j, '$.cargo'), 'null') = 'null'
          AND NOT EXISTS (SELECT 1 FROM v_escopo AS e JOIN cargo AS c ON c.chave = e.cargo)

        UNION ALL
        SELECT ordem_doc, 0, rtrim(prefixo, '.'), 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_ficha_objeto
        WHERE tipo <> 'raiz' AND obj IS NULL

        UNION ALL
        SELECT ordem_doc, 5, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT o.ordem_doc, r.passo, o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM importacao_ficha_objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        -- Uma linha traz o valor ou a contagem: um dos dois, nunca os dois.
        UNION ALL
        SELECT ordem_doc, 50, rtrim(prefixo, '.'), 'regra',
               iif(json_type(obj, '$.valor') IS NULL,
                   'a linha precisa do "valor" (um texto) ou da "contagem" (uma data)',
                   'a linha traz "valor" e "contagem": use um dos dois')
        FROM importacao_ficha_objeto
        WHERE tipo = 'linha' AND obj IS NOT NULL
          AND (json_type(obj, '$.valor') IS NULL) = (json_type(obj, '$.contagem') IS NULL)

        -- Cada falha é o par [código, motivo].
        UNION ALL
        SELECT ordem_doc, passo, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 6) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-ficha' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-ficha"'))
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
                                WHEN c.elementos < r.minimo THEN
                                    json_array('vazio', 'a lista está vazia')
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
                       WHEN r.tipo = 'icone' THEN
                           CASE WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor NOT GLOB '[a-z0-9]*'
                                     OR c.valor GLOB '*[^a-z0-9-]*'
                                     OR c.valor GLOB '*-'
                                     OR c.valor GLOB '*--*'
                                     OR length(c.valor) > r.maximo THEN
                                    json_array('valor',
                                               printf('"%s%s" não é um nome de ícone (use o nome do índice: a-z, 0-9 e hífen, até %d caracteres)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', ''), r.maximo))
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
                       WHEN r.tipo = 'data' THEN
                           iif(date(c.valor) IS c.valor
                               AND c.valor BETWEEN '1900-01-01' AND '2999-12-31', NULL,
                               json_array('valor',
                                          printf('"%s%s" não é uma data válida (use AAAA-MM-DD)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'gemini', 'dono'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um autor conhecido (use claude, codex, gemini ou dono)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'enum' THEN
                           iif(instr(r.valores, '|' || c.valor || '|') > 0, NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um valor válido (use %s)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''),
                                                 replace(trim(r.valores, '|'), '|', ', '))))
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

-- 3. A ficha do cargo do arquivo (as colunas e os blocos, sem o resto da raiz) e o que acontece
--    com ela: nova, igual ou alterada.
CREATE TEMP TABLE importacao_ficha AS
SELECT (SELECT cargo FROM v_escopo) AS cargo,
       json_object('colunas', json(j -> '$.colunas'),
                   'blocos', iif(json_type(j, '$.blocos') = 'array', json(j -> '$.blocos'),
                                 json('[]'))) AS ficha,
       j ->> '$.autor' AS autor
FROM (SELECT jsonb(:json) AS j);

CREATE TEMP TABLE importacao_objeto AS
SELECT 'ficha' AS tipo, 'ficha/' || n.cargo AS chave,
       CASE WHEN f.cargo IS NULL THEN 'novo' WHEN f.ficha = n.ficha THEN 'igual'
            ELSE 'alterado' END AS estado,
       '' AS ordem
FROM importacao_ficha AS n
LEFT JOIN cargo_ficha AS f ON f.cargo = n.cargo;

-- 4. Gravação.
INSERT INTO cargo_ficha (cargo, ficha, autor, atualizada_em)
SELECT cargo, ficha, autor, :agora FROM importacao_ficha WHERE true
ON CONFLICT (cargo) DO UPDATE SET ficha = excluded.ficha, autor = excluded.autor,
                                  atualizada_em = excluded.atualizada_em
WHERE cargo_ficha.ficha IS NOT excluded.ficha;

-- 5. O resumo (o C lê e apaga).
CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_objeto GROUP BY estado;

DROP TABLE temp.importacao_ficha_objeto;
DROP TABLE temp.importacao_ficha;
