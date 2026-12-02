-- db_importar_discursivas.sql — importação das questões discursivas, no formato
-- "concurseiro-discursivas" (brain/API/conteudo/discursivas.md, "O formato das discursivas"): a
-- curta (o app confere contra as respostas aceitas), a discursiva, a redação e a peça (a folha com
-- os limites de linhas, o padrão de resposta e a grade de critérios), e o que apagar.
--
-- db_import_discursivas roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C) e :agora à hora local da importação. Só as
-- validações (2 e 3) devolvem linhas: as falhas (caminho, código, motivo), até 51 na ordem do
-- arquivo; nesse caso nada mais roda e a transação é desfeita. No fim ficam temp.importacao_objeto
-- (tipo, chave, estado, ordem) e temp.importacao_resumo (estado, n).
--
-- Estados: novo (a chave não existe viva), alterado (o conteúdo mudou: versão nova; ou só o estado
-- e a validação, sem versão nova), igual, apagado e ausente (apagar o que não existe). As respostas
-- do dono guardam a versão que viram. Limites: 100 discursivas e 100 chaves em apagar por arquivo,
-- 8 itens, 10 respostas aceitas e 12 critérios por discursiva.

-- 1. Os objetos do arquivo, um por linha (as discursivas e os critérios de cada uma).
CREATE TEMP TABLE importacao_discursiva AS
SELECT 'd' || printf('%03d', e.key) AS ordem_doc, 'discursivas[' || e.key || ']' AS caminho,
       e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.discursivas') AS e
WHERE json_type(a.j, '$.discursivas') = 'array' AND e.key < 100;

CREATE TEMP TABLE importacao_criterio AS
SELECT d.ordem_doc || printf('c%02d', e.key) AS ordem_doc,
       d.caminho || '.criterios[' || e.key || ']' AS caminho, d.ordem AS discursiva,
       e.key + 1 AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
FROM importacao_discursiva AS d, jsonb_each(d.obj, '$.criterios') AS e
WHERE json_type(d.obj, '$.criterios') = 'array' AND e.key < 12;

-- 2. Validação da forma, campo a campo contra a tabela `regra`; as falhas saem na ordem do
--    arquivo.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    padrao (controle, controle_md, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(1) || '-' || char(8) || char(11) || '-' || char(31) || char(127)
               || char(128) || '-' || char(159) || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL),
               ('raiz', 'lote', 3, 'objeto', 1, NULL, NULL),
               ('raiz', 'cargo', 4, 'cargo', 0, NULL, NULL),
               ('raiz', 'discursivas', 0, 'lista', 0, NULL, 100),
               ('raiz', 'apagar', 0, 'lista_chaves', 0, NULL, 100),
               ('lote', 'chave', 1, 'chave', 1, NULL, 64),
               ('lote', 'autor', 2, 'autor', 1, NULL, NULL),
               ('lote', 'escrito_em', 3, 'data_hora', 1, NULL, NULL),
               ('lote', 'nota', 4, 'texto', 0, NULL, 300),
               ('discursiva', 'chave', 1, 'chave', 1, NULL, 64),
               ('discursiva', 'tipo', 2, 'tipo', 1, NULL, NULL),
               ('discursiva', 'titulo', 3, 'texto', 1, NULL, 120),
               ('discursiva', 'tema', 4, 'texto', 0, NULL, 300),
               ('discursiva', 'enunciado', 5, 'markdown', 1, NULL, 20000),
               ('discursiva', 'texto_base', 6, 'chave', 0, NULL, 64),
               ('discursiva', 'respostas', 7, 'lista_textos', 0, NULL, 10),
               ('discursiva', 'padrao', 8, 'markdown', 0, NULL, 20000),
               ('discursiva', 'linhas_min', 9, 'inteiro', 0, 1, 300),
               ('discursiva', 'linhas_max', 10, 'inteiro', 0, 1, 300),
               ('discursiva', 'tempo_min', 11, 'inteiro', 0, 1, 600),
               ('discursiva', 'criterios', 12, 'lista', 0, NULL, 12),
               ('discursiva', 'dificuldade', 13, 'dificuldade', 1, NULL, NULL),
               ('discursiva', 'itens', 14, 'lista_itens', 1, NULL, 8),
               ('discursiva', 'origem', 15, 'origem', 1, NULL, NULL),
               ('discursiva', 'banca', 16, 'texto', 0, NULL, 80),
               ('discursiva', 'ano', 17, 'inteiro', 0, 1950, 2100),
               ('discursiva', 'orgao', 18, 'texto', 0, NULL, 120),
               ('discursiva', 'cargo', 19, 'texto', 0, NULL, 120),
               ('discursiva', 'prova', 20, 'texto', 0, NULL, 120),
               ('discursiva', 'numero', 21, 'inteiro', 0, 1, 1000),
               ('discursiva', 'fonte', 22, 'texto', 0, NULL, 300),
               ('discursiva', 'estado', 23, 'estado', 0, NULL, NULL),
               ('discursiva', 'validacao', 24, 'texto', 0, NULL, 300),
               ('discursiva', 'validada_em', 25, 'data', 0, NULL, NULL),
               ('criterio', 'nome', 1, 'texto', 1, NULL, 80),
               ('criterio', 'pontos', 2, 'pontos', 1, NULL, NULL),
               ('criterio', 'descricao', 3, 'texto', 0, NULL, 600)
    ),
    objeto (ordem_doc, prefixo, tipo, obj) AS (
        SELECT '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT 'a', 'lote.', 'lote', iif(json_type(j, '$.lote') = 'object', j -> '$.lote', NULL)
        FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'discursiva', obj FROM importacao_discursiva
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'criterio', obj FROM importacao_criterio
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor, valor_json) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz',
                   CASE c.key WHEN 'lote' THEN 'a' WHEN 'discursivas' THEN 'd' WHEN 'apagar' THEN 'z'
                              ELSE '' END,
                   o.ordem_doc),
               o.tipo, iif(c.type = 'array', json_array_length(c.value), NULL), c.key,
               o.prefixo || c.key, c.type, c.atom, iif(c.type = 'array', c.value, NULL)
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT '', 0, '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        UNION ALL
        SELECT '', 0, '', 'vazio',
               'o arquivo não traz nada: use discursivas ou apagar'
        FROM arquivo
        WHERE json_type(j) = 'object' AND coalesce(json_type(j, '$.discursivas'), 'null') = 'null'
          AND coalesce(json_type(j, '$.apagar'), 'null') = 'null'

        UNION ALL
        SELECT '', 4, 'cargo', 'referencia',
               printf('"%s" não é um cargo de edital importado (importe o edital antes)',
                      j ->> '$.cargo')
        FROM arquivo
        WHERE json_type(j, '$.cargo') = 'text'
          AND NOT EXISTS (SELECT 1 FROM cargo WHERE chave = j ->> '$.cargo')

        UNION ALL
        SELECT ordem_doc, 0, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_discursiva
        WHERE tipo <> 'object'

        UNION ALL
        SELECT ordem_doc, 0, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_criterio
        WHERE tipo <> 'object'

        UNION ALL
        SELECT ordem_doc, 5, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz', iif(r.campo = 'lote', 'a', ''), o.ordem_doc), r.passo,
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
                           iif(c.valor IS 'concurseiro-discursivas' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-discursivas"'))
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
                       WHEN r.tipo IN ('lista', 'lista_textos', 'lista_itens', 'lista_chaves') THEN
                           CASE WHEN c.tipo <> 'array' THEN
                                    json_array('tipo', 'precisa ser uma lista ([ ... ])')
                                WHEN c.elementos = 0 THEN json_array('vazio', 'a lista está vazia')
                                WHEN c.elementos > r.maximo THEN
                                    json_array('tamanho',
                                               printf('a lista tem %d elementos (máximo %d)',
                                                      c.elementos, r.maximo))
                           END
                       WHEN r.tipo = 'inteiro' THEN
                           CASE WHEN c.tipo <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN c.valor NOT BETWEEN r.minimo AND r.maximo THEN
                                    json_array('valor',
                                               printf('%s está fora da faixa (%d a %d)', c.valor,
                                                      r.minimo, r.maximo))
                           END
                       WHEN r.tipo = 'pontos' THEN
                           CASE WHEN c.tipo NOT IN ('integer', 'real') THEN
                                    json_array('tipo', 'precisa ser um número (2 ou 1.5)')
                                WHEN c.valor <= 0 OR c.valor > 1000 THEN
                                    json_array('valor',
                                               printf('%s está fora da faixa (mais que 0, até 1000)',
                                                      c.valor))
                                WHEN abs(c.valor * 100 - round(c.valor * 100)) > 0.000001 THEN
                                    json_array('valor',
                                               printf('%s tem mais de duas casas decimais',
                                                      c.valor))
                           END
                       WHEN c.tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN r.tipo = 'cargo' THEN
                           iif(c.valor GLOB '[a-z0-9]*/[a-z0-9]*' AND c.valor NOT GLOB '*/*/*'
                               AND c.valor NOT GLOB '*[^a-z0-9/-]*' AND length(c.valor) <= 129,
                               NULL,
                               json_array('valor',
                                          printf('"%s" não é a chave de um cargo (edital/cargo)',
                                                 substr(c.valor, 1, 60))))
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'gemini'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um agente (use claude, codex ou gemini)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo = 'tipo' THEN
                           iif(c.valor IN ('curta', 'discursiva', 'redacao', 'peca'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um valor válido (use curta, discursiva, redacao ou peca)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo = 'dificuldade' THEN
                           iif(c.valor IN ('facil', 'media', 'dificil'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um valor válido (use facil, media ou dificil)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo = 'origem' THEN
                           iif(c.valor IN ('real', 'adaptada', 'gerada', 'usuario'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um valor válido (use real, adaptada, gerada ou usuario)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo = 'estado' THEN
                           iif(c.valor IN ('candidata', 'validada', 'suspensa', 'anulada'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um valor válido (use candidata, validada, suspensa, anulada)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo = 'chave' THEN
                           CASE WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor NOT GLOB '[a-z0-9]*'
                                     OR c.valor GLOB '*[^a-z0-9-]*'
                                     OR c.valor GLOB '*-'
                                     OR c.valor GLOB '*--*' THEN
                                    json_array('valor',
                                               printf('"%s" não é uma chave válida (use a-z, 0-9 e hífen)',
                                                      substr(c.valor, 1, 40)))
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('a chave tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                           END
                       WHEN r.tipo IN ('texto', 'markdown') THEN
                           CASE WHEN c.valor = '' THEN json_array('vazio', 'o texto está vazio')
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor GLOB (SELECT iif(r.tipo = 'markdown', controle_md,
                                                                 controle) FROM padrao) THEN
                                    json_array('texto',
                                               iif(r.tipo = 'markdown',
                                                   'o texto tem caractere de controle (só a quebra de linha e a tabulação valem)',
                                                   'o texto tem caractere de controle (quebra de linha, tabulação...)'))
                                WHEN c.valor GLOB (SELECT metade FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem um \u sem par (metade de um caractere UTF-16)')
                                WHEN c.valor <> trim(c.valor, (SELECT espaco FROM padrao)
                                                              || iif(r.tipo = 'markdown',
                                                                     char(9, 10), '')) THEN
                                    json_array('texto',
                                               'o texto tem espaço sobrando no início ou no fim')
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('o texto tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                           END
                       WHEN r.tipo = 'data' THEN
                           CASE WHEN date(c.valor) IS NOT c.valor THEN
                                    json_array('valor',
                                               printf('"%s" não é uma data válida (use AAAA-MM-DD)',
                                                      substr(c.valor, 1, 40)))
                                WHEN c.valor > substr(:agora, 1, 10) THEN
                                    json_array('regra',
                                               printf('"%s" vem depois da importação (%s)', c.valor,
                                                      substr(:agora, 1, 10)))
                           END
                       WHEN r.tipo = 'data_hora' THEN
                           CASE WHEN datetime(c.valor) IS NOT c.valor THEN
                                    json_array('valor',
                                               printf('"%s" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)',
                                                      substr(c.valor, 1, 40)))
                                WHEN c.valor > :agora THEN
                                    json_array('regra',
                                               printf('"%s" vem depois da importação (%s): escrito_em é quando você leu o banco para escrever o arquivo',
                                                      c.valor, :agora))
                           END
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE par IS NOT NULL

        -- Os elementos das listas: as respostas aceitas (textos), os itens e as chaves do apagar.
        UNION ALL
        SELECT ordem_doc, passo, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, r.passo, c.caminho || '[' || e.key || ']' AS caminho,
                   CASE
                       WHEN e.type <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN r.tipo = 'lista_textos' AND (e.value = '' OR length(e.value) > 200) THEN
                           json_array('tamanho', 'a resposta aceita tem de 1 a 200 caracteres')
                       WHEN r.tipo = 'lista_itens'
                            AND NOT EXISTS (SELECT 1 FROM item WHERE chave = e.value) THEN
                           json_array('referencia',
                                      printf('"%s" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)',
                                             substr(e.value, 1, 120)))
                       WHEN r.tipo = 'lista_itens'
                            AND NOT (e.value > (SELECT cargo FROM v_escopo) || '/'
                                     AND e.value < (SELECT cargo FROM v_escopo) || '0') THEN
                           json_array('edital',
                                      printf('o item "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                                             substr(e.value, 1, 120), (SELECT cargo FROM v_escopo)))
                       WHEN r.tipo = 'lista_chaves'
                            AND (e.value NOT GLOB '[a-z0-9]*' OR e.value GLOB '*[^a-z0-9-]*'
                                 OR length(e.value) > 64) THEN
                           json_array('valor',
                                      printf('"%s" não é uma chave válida', substr(e.value, 1, 40)))
                   END AS par
            FROM campo AS c
            JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            JOIN jsonb_each(c.valor_json) AS e
            WHERE c.tipo = 'array' AND r.tipo IN ('lista_textos', 'lista_itens', 'lista_chaves')
        )
        WHERE par IS NOT NULL

        -- As regras de cada tipo: a curta leva as respostas aceitas e não leva folha nem grade; as
        -- outras levam o máximo de linhas e não levam respostas aceitas.
        UNION ALL
        SELECT ordem_doc, 30, caminho || '.respostas', 'ausente',
               'campo obrigatório numa questão "curta" (as respostas aceitas, que o app confere na hora)'
        FROM importacao_discursiva
        WHERE obj ->> '$.tipo' = 'curta' AND coalesce(json_type(obj, '$.respostas'), 'null') = 'null'

        UNION ALL
        SELECT d.ordem_doc, 31, d.caminho || '.' || c.key, 'regra',
               printf('uma questão "curta" não leva %s (a curta é uma resposta de uma linha)', c.key)
        FROM importacao_discursiva AS d, jsonb_each(d.obj) AS c
        WHERE d.obj ->> '$.tipo' = 'curta'
          AND c.key IN ('linhas_min', 'linhas_max', 'criterios') AND c.type <> 'null'

        UNION ALL
        SELECT ordem_doc, 32, caminho || '.linhas_max', 'ausente',
               printf('campo obrigatório numa questão "%s" (as linhas da folha da prova)',
                      obj ->> '$.tipo')
        FROM importacao_discursiva
        WHERE obj ->> '$.tipo' IN ('discursiva', 'redacao', 'peca')
          AND coalesce(json_type(obj, '$.linhas_max'), 'null') = 'null'

        UNION ALL
        SELECT ordem_doc, 33, caminho || '.respostas', 'regra',
               printf('uma questão "%s" não leva respostas aceitas (o agente corrige; o padrão de resposta vai em padrao)',
                      obj ->> '$.tipo')
        FROM importacao_discursiva
        WHERE obj ->> '$.tipo' IN ('discursiva', 'redacao', 'peca')
          AND coalesce(json_type(obj, '$.respostas'), 'null') <> 'null'

        UNION ALL
        SELECT ordem_doc, 34, caminho || '.linhas_min', 'regra',
               printf('o mínimo (%d linhas) passa do máximo (%d)', obj ->> '$.linhas_min',
                      obj ->> '$.linhas_max')
        FROM importacao_discursiva
        WHERE json_type(obj, '$.linhas_min') = 'integer' AND json_type(obj, '$.linhas_max') = 'integer'
          AND (obj ->> '$.linhas_min') > (obj ->> '$.linhas_max')

        -- A origem e a validação, como nas objetivas.
        UNION ALL
        SELECT d.ordem_doc, 40, d.caminho || '.' || f.campo, 'ausente',
               'campo obrigatório ausente numa questão "real" (banca, ano e orgao identificam a prova)'
        FROM importacao_discursiva AS d, (SELECT 'banca' AS campo UNION ALL SELECT 'ano'
                                          UNION ALL SELECT 'orgao') AS f
        WHERE d.obj ->> '$.origem' = 'real'
          AND coalesce(json_type(d.obj, '$.' || f.campo), 'null') = 'null'

        UNION ALL
        SELECT d.ordem_doc, 41, d.caminho || '.' || c.key, 'regra',
               printf('uma questão "gerada" não leva %s: isso é de prova real, e é proibido inventar',
                      c.key)
        FROM importacao_discursiva AS d, jsonb_each(d.obj) AS c
        WHERE d.obj ->> '$.origem' = 'gerada'
          AND c.key IN ('banca', 'ano', 'orgao', 'cargo', 'prova', 'numero', 'fonte')
          AND c.type <> 'null'

        UNION ALL
        SELECT ordem_doc, 42, caminho || '.fonte', 'ausente',
               'campo obrigatório ausente numa questão "adaptada" (diga de que prova ou texto ela foi adaptada)'
        FROM importacao_discursiva
        WHERE obj ->> '$.origem' = 'adaptada' AND coalesce(json_type(obj, '$.fonte'), 'null') = 'null'

        UNION ALL
        SELECT d.ordem_doc, 43, d.caminho || '.' || f.campo, 'ausente',
               'campo obrigatório ausente numa questão "validada" (como e quando ela foi conferida)'
        FROM importacao_discursiva AS d, (SELECT 'validacao' AS campo
                                          UNION ALL SELECT 'validada_em') AS f
        WHERE d.obj ->> '$.estado' = 'validada'
          AND coalesce(json_type(d.obj, '$.' || f.campo), 'null') = 'null'

        -- A mesma chave duas vezes no arquivo; um item repetido numa discursiva.
        UNION ALL
        SELECT ordem_doc, 50, caminho || '.chave', 'repetido',
               printf('"%s" repete a chave de %s', chave, primeiro)
        FROM (
            SELECT ordem_doc, caminho, obj ->> '$.chave' AS chave,
                   first_value(caminho) OVER mesma AS primeiro, row_number() OVER mesma AS posicao
            FROM importacao_discursiva
            WHERE json_type(obj, '$.chave') = 'text'
            WINDOW mesma AS (PARTITION BY obj ->> '$.chave' ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT ordem_doc, 51, caminho || '.itens[' || k || ']', 'repetido',
               printf('"%s" repete %s.itens[%d]', item, caminho, primeiro)
        FROM (
            SELECT d.ordem_doc, d.caminho, e.key AS k, e.value AS item,
                   first_value(e.key) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM importacao_discursiva AS d, jsonb_each(d.obj, '$.itens') AS e
            WHERE json_type(d.obj, '$.itens') = 'array' AND e.type = 'text'
            WINDOW mesmo AS (PARTITION BY d.ordem_doc, e.value ORDER BY e.key)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT 'z', 52, 'apagar', 'regra',
               printf('"%s" também está em discursivas: ou se grava, ou se apaga', a.value)
        FROM arquivo, jsonb_each(j, '$.apagar') AS a
        WHERE json_type(j, '$.apagar') = 'array'
          AND EXISTS (SELECT 1 FROM importacao_discursiva AS d WHERE d.obj ->> '$.chave' = a.value)
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 3. Contra o banco, com as falhas na ordem do arquivo:
--    - uma chave vale no banco inteiro, e o dono de uma discursiva é o cargo do item principal
--      dela: o arquivo não traz para o cargo dele a discursiva de outro (nem a apagada, que voltaria
--      com as respostas), nem a apaga;
--    - o texto-base existe;
--    - um arquivo velho não desfaz o trabalho de outro: a discursiva que mudou depois que o arquivo
--      foi escrito (lote.escrito_em) não é mudada, recriada nem apagada por ele.
WITH
    apagar (ordem_doc, caminho, chave) AS (
        SELECT 'z' || printf('%03d', a.key), 'apagar[' || a.key || ']', a.value
        FROM (SELECT jsonb(:json) AS j) AS f, jsonb_each(f.j, '$.apagar') AS a
        WHERE json_type(f.j, '$.apagar') = 'array' AND a.key < 100 AND a.type = 'text'
    ),
    -- As chaves que o arquivo grava (com o caminho do campo) e as que ele apaga.
    alvo (ordem_doc, caminho, campo, chave, grava) AS (
        SELECT ordem_doc, caminho, '.chave', obj ->> '$.chave', 1 FROM importacao_discursiva
        UNION ALL
        SELECT ordem_doc, caminho, '', chave, 0 FROM apagar
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT t.ordem_doc, 0, t.caminho || t.campo, 'edital',
               printf('a questão "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                      t.chave, (SELECT cargo FROM v_escopo))
        FROM alvo AS t
        JOIN discursiva_item AS p ON p.discursiva = t.chave AND p.principal
        WHERE NOT (p.item > (SELECT cargo FROM v_escopo) || '/'
                   AND p.item < (SELECT cargo FROM v_escopo) || '0')

        UNION ALL
        SELECT d.ordem_doc, 1, d.caminho || '.texto_base', 'referencia',
               printf('o texto-base "%s" não existe (importe-o num arquivo de questões antes)',
                      d.obj ->> '$.texto_base')
        FROM importacao_discursiva AS d
        WHERE json_type(d.obj, '$.texto_base') = 'text'
          AND NOT EXISTS (SELECT 1 FROM texto_base WHERE chave = d.obj ->> '$.texto_base')

        UNION ALL
        -- (apagar a que já foi apagada não muda nada: passa)
        SELECT t.ordem_doc, 2, t.caminho, 'conflito',
               printf('a questão "%s" mudou depois que este arquivo foi escrito (%s): %s a gravou em %s; leia a questão de novo (discursiva %s) e refaça o arquivo',
                      x.chave, :json ->> '$.lote.escrito_em', x.autor, x.alterado_em, x.chave)
        FROM alvo AS t
        JOIN discursiva AS x ON x.chave = t.chave
        WHERE x.alterado_em > (:json ->> '$.lote.escrito_em')
          AND x.lote IS NOT (:json ->> '$.lote.chave')
          AND (t.grava OR x.excluido_em IS NULL)
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 4. O que acontece com cada discursiva. O conteúdo (o que muda a versão) e a validação (o estado,
--    sem versão nova) comparados com os do banco.
CREATE TEMP TABLE importacao_discursiva_estado AS
WITH
    novo AS (
        SELECT d.ordem_doc, d.ordem, d.obj ->> '$.chave' AS chave, d.obj,
               json_object(
                   'tipo', d.obj ->> '$.tipo', 'titulo', d.obj ->> '$.titulo',
                   'tema', d.obj ->> '$.tema', 'enunciado', d.obj ->> '$.enunciado',
                   'texto_base', d.obj ->> '$.texto_base',
                   'respostas', iif(json_type(d.obj, '$.respostas') = 'array',
                                    json(d.obj -> '$.respostas'), NULL),
                   'padrao', d.obj ->> '$.padrao', 'linhas_min', d.obj ->> '$.linhas_min',
                   'linhas_max', d.obj ->> '$.linhas_max', 'tempo_min', d.obj ->> '$.tempo_min',
                   'dificuldade', d.obj ->> '$.dificuldade', 'origem', d.obj ->> '$.origem',
                   'banca', d.obj ->> '$.banca', 'ano', d.obj ->> '$.ano',
                   'orgao', d.obj ->> '$.orgao', 'cargo', d.obj ->> '$.cargo',
                   'prova', d.obj ->> '$.prova', 'numero', d.obj ->> '$.numero',
                   'fonte', d.obj ->> '$.fonte',
                   'criterios', json((SELECT json_group_array(json_array(c.obj ->> '$.nome',
                                                                         CAST(round((c.obj ->> '$.pontos') * 100) AS INTEGER),
                                                                         c.obj ->> '$.descricao'))
                                      FROM (SELECT obj FROM importacao_criterio
                                            WHERE discursiva = d.ordem ORDER BY ordem) AS c)),
                   'itens', json(d.obj -> '$.itens')) AS conteudo,
               json_array(coalesce(d.obj ->> '$.estado', 'candidata'), d.obj ->> '$.validacao',
                          d.obj ->> '$.validada_em') AS validacao
        FROM importacao_discursiva AS d
    ),
    velho AS (
        SELECT x.chave, x.versao, x.excluido_em,
               json_object(
                   'tipo', x.tipo, 'titulo', x.titulo, 'tema', x.tema, 'enunciado', x.enunciado,
                   'texto_base', x.texto_base, 'respostas', json(x.respostas), 'padrao', x.padrao,
                   'linhas_min', x.linhas_min, 'linhas_max', x.linhas_max, 'tempo_min', x.tempo_min,
                   'dificuldade', x.dificuldade, 'origem', x.origem, 'banca', x.banca, 'ano', x.ano,
                   'orgao', x.orgao, 'cargo', x.cargo, 'prova', x.prova, 'numero', x.numero,
                   'fonte', x.fonte,
                   -- json(): o subtipo JSON não atravessa a subconsulta, e sem ele a lista entraria
                   -- no objeto como um texto (nunca igual à do arquivo).
                   'criterios', json((SELECT json_group_array(json_array(c.nome, c.pontos, c.descricao))
                                      FROM (SELECT nome, pontos, descricao FROM discursiva_criterio
                                            WHERE discursiva = x.chave ORDER BY ordem) AS c)),
                   'itens', json((SELECT json_group_array(i.item)
                                  FROM (SELECT item FROM discursiva_item
                                        WHERE discursiva = x.chave ORDER BY ordem) AS i))) AS conteudo,
               json_array(x.estado, x.validacao, x.validada_em) AS validacao
        FROM discursiva AS x
        WHERE x.chave IN (SELECT chave FROM novo)
    )
SELECT n.ordem_doc, n.ordem, n.chave, n.obj,
       CASE WHEN v.chave IS NULL OR v.excluido_em IS NOT NULL THEN 'novo'
            WHEN v.conteudo IS NOT n.conteudo THEN 'alterado'
            WHEN v.validacao IS NOT n.validacao THEN 'meta'
            ELSE 'igual' END AS estado,
       CASE WHEN v.chave IS NULL THEN 1
            WHEN v.excluido_em IS NOT NULL OR v.conteudo IS NOT n.conteudo THEN v.versao + 1
            ELSE v.versao END AS versao
FROM novo AS n
LEFT JOIN velho AS v ON v.chave = n.chave;

-- 5. Gravação: as discursivas (com os critérios e os itens, que se reescrevem inteiros) e o
--    apagar (lápide: as respostas e as correções ficam).
INSERT INTO discursiva (chave, tipo, titulo, tema, enunciado, texto_base, respostas, padrao,
                        linhas_min, linhas_max, tempo_min, dificuldade, origem, banca, ano, orgao,
                        cargo, prova, numero, fonte, estado, validacao, validada_em, versao, autor,
                        lote, criado_em, alterado_em, excluido_em)
SELECT chave, obj ->> '$.tipo', obj ->> '$.titulo', obj ->> '$.tema', obj ->> '$.enunciado',
       obj ->> '$.texto_base',
       iif(json_type(obj, '$.respostas') = 'array', json(obj -> '$.respostas'), NULL),
       obj ->> '$.padrao', obj ->> '$.linhas_min', obj ->> '$.linhas_max', obj ->> '$.tempo_min',
       obj ->> '$.dificuldade', obj ->> '$.origem', obj ->> '$.banca', obj ->> '$.ano',
       obj ->> '$.orgao', obj ->> '$.cargo', obj ->> '$.prova', obj ->> '$.numero',
       obj ->> '$.fonte', coalesce(obj ->> '$.estado', 'candidata'), obj ->> '$.validacao',
       obj ->> '$.validada_em', versao, :json ->> '$.lote.autor', :json ->> '$.lote.chave',
       :agora, :agora, NULL
FROM importacao_discursiva_estado
WHERE estado IN ('novo', 'alterado', 'meta')
ON CONFLICT (chave) DO UPDATE SET
    tipo = excluded.tipo, titulo = excluded.titulo, tema = excluded.tema,
    enunciado = excluded.enunciado, texto_base = excluded.texto_base,
    respostas = excluded.respostas, padrao = excluded.padrao, linhas_min = excluded.linhas_min,
    linhas_max = excluded.linhas_max, tempo_min = excluded.tempo_min,
    dificuldade = excluded.dificuldade, origem = excluded.origem, banca = excluded.banca,
    ano = excluded.ano, orgao = excluded.orgao, cargo = excluded.cargo, prova = excluded.prova,
    numero = excluded.numero, fonte = excluded.fonte, estado = excluded.estado,
    validacao = excluded.validacao, validada_em = excluded.validada_em, versao = excluded.versao,
    autor = excluded.autor, lote = excluded.lote, alterado_em = excluded.alterado_em,
    excluido_em = NULL;

DELETE FROM discursiva_criterio
WHERE discursiva IN (SELECT chave FROM importacao_discursiva_estado
                     WHERE estado IN ('novo', 'alterado'));

INSERT INTO discursiva_criterio (discursiva, ordem, nome, pontos, descricao)
SELECT e.chave, c.ordem, c.obj ->> '$.nome', CAST(round((c.obj ->> '$.pontos') * 100) AS INTEGER),
       c.obj ->> '$.descricao'
FROM importacao_discursiva_estado AS e
JOIN importacao_criterio AS c ON c.discursiva = e.ordem
WHERE e.estado IN ('novo', 'alterado');

DELETE FROM discursiva_item
WHERE discursiva IN (SELECT chave FROM importacao_discursiva_estado
                     WHERE estado IN ('novo', 'alterado'));

INSERT INTO discursiva_item (discursiva, item, ordem, principal)
SELECT e.chave, i.value, i.key, i.key = 0
FROM importacao_discursiva_estado AS e, jsonb_each(e.obj, '$.itens') AS i
WHERE e.estado IN ('novo', 'alterado');

CREATE TEMP TABLE importacao_discursiva_apagar AS
SELECT 'z' || printf('%03d', a.key) AS ordem_doc, a.value AS chave,
       iif(EXISTS (SELECT 1 FROM discursiva WHERE chave = a.value AND excluido_em IS NULL),
           'apagado', 'ausente') AS estado
FROM (SELECT jsonb(:json) AS j) AS f, jsonb_each(f.j, '$.apagar') AS a
WHERE json_type(f.j, '$.apagar') = 'array' AND a.key < 100;

UPDATE discursiva SET excluido_em = :agora, alterado_em = :agora,
                      autor = :json ->> '$.lote.autor', lote = :json ->> '$.lote.chave'
WHERE chave IN (SELECT chave FROM importacao_discursiva_apagar WHERE estado = 'apagado');

-- 6. O resultado de cada objeto (o C lê e apaga temp.importacao_objeto) e o resumo.
CREATE TEMP TABLE importacao_objeto AS
SELECT 'discursiva' AS tipo, chave, iif(estado = 'meta', 'alterado', estado) AS estado,
       ordem_doc AS ordem
FROM importacao_discursiva_estado
UNION ALL
SELECT 'discursiva', chave, estado, ordem_doc FROM importacao_discursiva_apagar;

CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_objeto GROUP BY estado;

DROP TABLE temp.importacao_discursiva;
DROP TABLE temp.importacao_criterio;
DROP TABLE temp.importacao_discursiva_estado;
DROP TABLE temp.importacao_discursiva_apagar;
