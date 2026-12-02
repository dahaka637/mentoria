-- db_importar_notas.sql — importação de notas no formato "concurseiro-notas"
-- (brain/API/conteudo/notas.md).
--
-- db_import_notas roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C: UTF-8 válido e JSON padrão) e :agora à hora local
-- da importação ("AAAA-MM-DD HH:MM:SS"). Antes delas, o C grava em temp.importacao_arquivo os
-- arquivos que o JSON cita, como a plataforma os leu (db_note_files e Db_NoteFile em db.h):
--   caminho   como está no JSON (relativo à pasta dele);
--   imagem    0 = o markdown de uma nota ("arquivo"), 1 = uma imagem;
--   texto     o markdown (UTF-8 já conferido em C, sem a marca de ordem de bytes);
--   bytes     a imagem, como veio;
--   problema  por que o arquivo não serve (não abre, grande demais, não decodifica...), já em
--             português; NULL = serve;
--   tipo, largura, altura  a imagem como o decodificador do programa a leu ('png' ou 'jpeg', px).
-- Só as validações (2 e 4) devolvem linhas: as falhas (caminho, código, motivo), até 51 na ordem do
-- arquivo (brain/API/conteudo/README.md, "O que a importação devolve"); nesse caso nada mais roda e
-- a transação é desfeita. Os caminhos usam a notação do JSON, com índices a partir de 0:
-- notas[3].imagens[0].arquivo. No fim ficam temp.importacao_objeto (tipo, chave, estado, ordem) e
-- temp.importacao_resumo (estado, n): o C lê delas o resultado e o resumo e as apaga antes do
-- COMMIT.
--
-- Usa duas funções que db_open registra na conexão (SQLITE_DIRECTONLY: só em instrução direta,
-- nunca no esquema, que abre em qualquer sqlite3):
--   arquivo_problema(caminho, imagem)  por que o caminho não serve (db_note_path_problem); NULL se
--                                      serve;
--   markdown_imagens(markdown)         as imagens que o markdown mostra, [{"alvo", "linha"}], na
--                                      ordem do texto (db_nota.c).
--
-- Limites (repetidos em brain/API/conteudo/notas.md e em db.h): 100 notas e 100 chaves em apagar
-- por arquivo; chaves até 64; título 120; markdown até 500 000 caracteres; 1 a 30 itens e até 20
-- imagens por nota; caminho até 200; imagem até 2 MiB e 4096 px de lado; as imagens de uma nota
-- somam até 8 MiB.
--
-- A ordem das falhas é a do arquivo. Cada falha leva uma chave de ordem: a seção da raiz ('' para
-- formato e versao, 'a' para o lote, 'n' para as notas, 'p' para apagar), a nota ('n007'), o
-- passo do campo dentro dela ('.40' = itens) e, num elemento de itens ou imagens, o índice e o
-- passo dentro dele ('n007.40.03.10'). As regras entre campos vêm logo depois do que comparam.

-- 1. O arquivo em linhas: as notas, os elementos de itens e de imagens de cada uma e as chaves de
--    apagar. A descida para no limite de cada lista (quem passa dele é acusado pelo tamanho).
CREATE TEMP TABLE importacao_nota AS
SELECT printf('n%03d', e.key) AS ordem_doc, 'notas[' || e.key || ']' AS caminho, e.key AS ordem,
       e.type AS tipo_json, iif(e.type = 'object', e.value, NULL) AS obj,
       iif(e.type = 'object', e.value ->> '$.chave', NULL) AS chave
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.notas') AS e
WHERE json_type(a.j, '$.notas') = 'array' AND e.key < 100;

CREATE TEMP TABLE importacao_elemento AS
SELECT n.ordem_doc || '.' || l.passo || printf('.%02d', e.key) AS ordem_doc,
       n.caminho || '.' || l.campo || '[' || e.key || ']' AS caminho, n.ordem_doc AS nota_doc,
       n.ordem AS nota_ordem, l.campo, e.key AS ordem, e.type AS tipo_json,
       iif(e.type = 'object', e.value, NULL) AS obj
FROM importacao_nota AS n
JOIN (SELECT 'itens' AS campo, '40' AS passo, 30 AS maximo
      UNION ALL SELECT 'imagens', '70', 20) AS l
JOIN jsonb_each(n.obj, '$.' || l.campo) AS e
WHERE json_type(n.obj, '$.' || l.campo) = 'array' AND e.key < l.maximo;

CREATE TEMP TABLE importacao_apagar AS
SELECT printf('p%03d', e.key) AS ordem_doc, 'apagar[' || e.key || ']' AS caminho, e.key AS ordem,
       e.type AS tipo_json, iif(e.type = 'text', e.value, NULL) AS chave
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.apagar') AS e
WHERE json_type(a.j, '$.apagar') = 'array' AND e.key < 100;

-- 2. Validação: cada objeto (a raiz, o lote, cada nota, cada elemento de itens e de imagens) campo
--    a campo contra a tabela `regra`; depois as regras entre campos, o markdown, as imagens e as
--    referências entre os dois. null num campo é o mesmo que ausente.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    -- controle: C0, DEL, C1 e os separadores de linha e parágrafo; controle_md: o mesmo sem a
    -- tabulação e a quebra de linha (LF), que o markdown usa. metade: metade de par UTF-16.
    -- espaco: os espaços do Unicode e o BOM, que não podem sobrar nas pontas de um texto.
    padrao (controle, controle_md, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(1) || '-' || char(8) || char(11) || '-' || char(31) || char(127)
               || char(128) || '-' || char(159) || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    -- objeto: raiz, lote, nota, itens (um elemento) ou imagens (um elemento). passo ordena as
    -- falhas dentro do objeto; minimo e maximo: elementos das listas e tamanho dos textos.
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL),
               ('raiz', 'cargo', 3, 'cargo', 0, NULL, NULL),
               ('raiz', 'lote', 0, 'objeto', 1, NULL, NULL),
               ('raiz', 'notas', 0, 'lista', 0, 0, 100),
               ('raiz', 'apagar', 0, 'lista', 0, 0, 100),
               ('lote', 'chave', 10, 'chave', 1, NULL, 64),
               ('lote', 'autor', 20, 'autor', 1, NULL, NULL),
               ('lote', 'escrito_em', 30, 'data_hora', 1, NULL, NULL),
               ('lote', 'nota', 40, 'texto', 0, NULL, 2000),
               ('nota', 'chave', 10, 'chave', 1, NULL, 64),
               ('nota', 'tipo', 20, 'tipo', 1, NULL, NULL),
               ('nota', 'titulo', 30, 'texto', 1, NULL, 120),
               ('nota', 'itens', 40, 'lista', 1, 1, 30),
               ('nota', 'markdown', 50, 'markdown', 0, NULL, NULL),
               ('nota', 'arquivo', 60, 'caminho_md', 0, NULL, 200),
               ('nota', 'imagens', 70, 'lista', 0, 0, 20),
               ('itens', 'item', 10, 'item', 1, NULL, NULL),
               ('itens', 'principal', 20, 'booleano', 0, NULL, NULL),
               ('imagens', 'nome', 10, 'nome_imagem', 1, NULL, NULL),
               ('imagens', 'arquivo', 20, 'caminho_imagem', 1, NULL, 200)
    ),
    -- secao: onde os campos de cada objeto caem na ordem; os da raiz, na seção do que guardam.
    objeto (secao, prefixo, tipo, obj) AS (
        SELECT '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT 'a', 'lote.', 'lote',
               iif(json_type(j, '$.lote') = 'object', jsonb_extract(j, '$.lote'), NULL)
        FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'nota', obj FROM importacao_nota
        UNION ALL
        SELECT ordem_doc, caminho || '.', campo, obj FROM importacao_elemento
    ),
    campo (secao, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz',
                   CASE c.key WHEN 'lote' THEN 'a' WHEN 'notas' THEN 'n' WHEN 'apagar' THEN 'p'
                              ELSE '' END,
                   o.secao),
               o.tipo, iif(c.type = 'array', json_array_length(c.value), NULL), c.key,
               o.prefixo || c.key, c.type, c.atom
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    -- Os itens de cada nota: principal é true no arquivo ou, numa lista de um item só, ausente.
    ligacao AS (
        SELECT e.ordem_doc, e.caminho, e.nota_doc, e.nota_ordem, e.ordem,
               iif(json_type(e.obj, '$.item') = 'text', e.obj ->> '$.item', NULL) AS item,
               json_type(e.obj, '$.principal') IS 'true'
               OR (coalesce(json_type(e.obj, '$.principal'), 'null') = 'null'
                   AND (SELECT count(*) FROM importacao_elemento AS x
                        WHERE x.nota_ordem = e.nota_ordem AND x.campo = 'itens') = 1) AS principal
        FROM importacao_elemento AS e
        WHERE e.campo = 'itens' AND e.obj IS NOT NULL
    ),
    -- As imagens de cada nota, com o arquivo como a plataforma o leu (lido = 0: não está entre os
    -- arquivos lidos).
    figura AS (
        SELECT e.ordem_doc, e.caminho, e.nota_doc, e.nota_ordem, e.ordem,
               iif(json_type(e.obj, '$.nome') = 'text', e.obj ->> '$.nome', NULL) AS nome,
               iif(json_type(e.obj, '$.arquivo') = 'text', e.obj ->> '$.arquivo', NULL) AS arquivo,
               a.caminho IS NOT NULL AS lido, a.problema, a.tipo, a.largura, a.altura,
               length(a.bytes) AS tamanho
        FROM importacao_elemento AS e
        LEFT JOIN importacao_arquivo AS a ON a.caminho = e.obj ->> '$.arquivo' AND a.imagem = 1
        WHERE e.campo = 'imagens' AND e.obj IS NOT NULL
    ),
    -- O markdown de cada nota, do próprio JSON ou do arquivo .md (lido e sem problema): passo
    -- '.50' ou '.63', e o caminho e o prefixo das falhas dele.
    texto (nota_doc, nota_ordem, passo, caminho, prefixo, valor) AS MATERIALIZED (
        SELECT n.ordem_doc, n.ordem, '.50', n.caminho || '.markdown', '', n.obj ->> '$.markdown'
        FROM importacao_nota AS n
        WHERE json_type(n.obj, '$.markdown') = 'text'
          AND coalesce(json_type(n.obj, '$.arquivo'), 'null') = 'null'
        UNION ALL
        SELECT n.ordem_doc, n.ordem, '.63', n.caminho || '.arquivo', printf('"%s": ', a.caminho),
               a.texto
        FROM importacao_nota AS n
        JOIN importacao_arquivo AS a ON a.caminho = n.obj ->> '$.arquivo' AND a.imagem = 0
        WHERE json_type(n.obj, '$.arquivo') = 'text'
          AND coalesce(json_type(n.obj, '$.markdown'), 'null') = 'null'
          AND a.problema IS NULL
    ),
    referencia (nota_doc, nota_ordem, caminho, prefixo, alvo, linha) AS MATERIALIZED (
        SELECT t.nota_doc, t.nota_ordem, t.caminho, t.prefixo, r.value ->> '$.alvo',
               r.value ->> '$.linha'
        FROM texto AS t, json_each(markdown_imagens(t.valor)) AS r
    ),
    falha (ordem, caminho, codigo, motivo) AS (
        SELECT '', '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        -- O cargo do arquivo (brain/API/banco-de-dados.md, "O cargo e o escopo"): o de "cargo" é um
        -- cargo importado; sem "cargo", o cargo em uso, que precisa existir (o do edital em estudo,
        -- ou o das chaves que o arquivo cita).
        UNION ALL
        SELECT '', 'cargo', 'referencia',
               printf('"%s" não é um cargo de edital importado (importe o edital antes)',
                      j ->> '$.cargo')
        FROM arquivo
        WHERE json_type(j, '$.cargo') = 'text'
          AND NOT EXISTS (SELECT 1 FROM cargo WHERE chave = j ->> '$.cargo')
          AND (j ->> '$.cargo') GLOB '[a-z0-9]*/[a-z0-9]*' AND (j ->> '$.cargo') NOT GLOB '*/*/*'
          AND (j ->> '$.cargo') NOT GLOB '*[^a-z0-9/-]*' AND instr((j ->> '$.cargo'), char(0)) = 0
          AND length((j ->> '$.cargo')) <= 129

        UNION ALL
        SELECT '', '', 'referencia',
               'não há edital em estudo: importe um edital antes, ou diga em "cargo" de qual cargo é este arquivo'
        FROM arquivo
        WHERE json_type(j) = 'object' AND coalesce(json_type(j, '$.cargo'), 'null') = 'null'
          AND NOT EXISTS (SELECT 1 FROM v_escopo AS e JOIN cargo AS c ON c.chave = e.cargo)

        UNION ALL
        SELECT ordem_doc, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_nota
        WHERE tipo_json <> 'object'

        UNION ALL
        SELECT ordem_doc, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_elemento
        WHERE tipo_json <> 'object'

        UNION ALL
        SELECT c.secao || printf('.%02d', coalesce(r.passo, 5)), c.caminho, 'repetido',
               'o campo aparece mais de uma vez'
        FROM campo AS c
        LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
        GROUP BY c.secao, c.caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz', CASE r.campo WHEN 'lote' THEN 'a' WHEN 'notas' THEN 'n'
                                                 WHEN 'apagar' THEN 'p' ELSE '' END,
                   o.secao) || printf('.%02d', r.passo),
               o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND coalesce(json_type(o.obj, '$.' || r.campo), 'null') = 'null'

        -- Campos desconhecidos; tipo, formato e faixa dos conhecidos. Cada falha é o par
        -- [código, motivo].
        UNION ALL
        SELECT ordem, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.secao || printf('.%02d', coalesce(r.passo, 6)) AS ordem, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-notas' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-notas"'))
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
                       WHEN r.tipo IN ('texto', 'caminho_md', 'caminho_imagem') THEN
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
                                WHEN r.tipo <> 'texto'
                                     AND arquivo_problema(c.valor, r.tipo = 'caminho_imagem')
                                         IS NOT NULL THEN
                                    json_array('valor',
                                               arquivo_problema(c.valor, r.tipo = 'caminho_imagem'))
                           END
                       WHEN r.tipo = 'markdown' THEN NULL -- o conteúdo é conferido em "texto"
                       WHEN r.tipo = 'data_hora' THEN
                           CASE WHEN datetime(c.valor) IS NOT c.valor
                                     OR c.valor NOT BETWEEN '1900-01-01' AND '3000-01-01' THEN
                                    json_array('valor',
                                               printf('"%s%s" não é uma data e hora válida (use AAAA-MM-DD HH:MM:SS)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', '')))
                                WHEN c.valor > :agora THEN
                                    json_array('regra',
                                               printf('"%s" vem depois da importação (%s): escrito_em é quando você leu o banco para escrever o arquivo',
                                                      c.valor, :agora))
                           END
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'gemini', 'dono'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um autor conhecido (use claude, codex, gemini ou dono)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'item' THEN
                           CASE WHEN NOT EXISTS (SELECT 1 FROM item WHERE chave = c.valor) THEN
                                    json_array('referencia',
                                               printf('"%s%s" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)',
                                                      substr(c.valor, 1, 80),
                                                      iif(length(c.valor) > 80, '…', '')))
                                WHEN NOT (c.valor > (SELECT cargo FROM v_escopo) || '/'
                                          AND c.valor < (SELECT cargo FROM v_escopo) || '0') THEN
                                    json_array('edital',
                                               printf('o item "%s%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                                                      substr(c.valor, 1, 80),
                                                      iif(length(c.valor) > 80, '…', ''),
                                                      (SELECT cargo FROM v_escopo)))
                           END
                       WHEN r.tipo = 'tipo' THEN
                           iif(c.valor IN (SELECT chave FROM nota_tipo), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um tipo de nota (use %s)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''),
                                                 (SELECT group_concat(chave, ', ' ORDER BY ordem)
                                                  FROM nota_tipo))))
                       WHEN r.tipo = 'nome_imagem' THEN
                           iif(instr(c.valor, '.') > 1
                               AND substr(c.valor, instr(c.valor, '.') + 1) IN ('png', 'jpg', 'jpeg')
                               AND instr(c.valor, '.') <= 65
                               AND substr(c.valor, 1, instr(c.valor, '.') - 1) GLOB '[a-z0-9]*'
                               AND substr(c.valor, 1, instr(c.valor, '.') - 1)
                                   NOT GLOB '*[^a-z0-9-]*'
                               AND substr(c.valor, 1, instr(c.valor, '.') - 1) NOT GLOB '*-'
                               AND substr(c.valor, 1, instr(c.valor, '.') - 1) NOT GLOB '*--*',
                               NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um nome de imagem válido (use a-z, 0-9 e hífen, até 64, e .png, .jpg ou .jpeg no fim: "regra-de-tres.png")',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null'
        )
        WHERE par IS NOT NULL

        -- O arquivo precisa de notas ou de apagar (o que for).
        UNION ALL
        SELECT 'n.00', 'notas', iif(json_type(j, '$.notas') = 'array', 'vazio', 'ausente'),
               iif(json_type(j, '$.notas') = 'array', 'a lista está vazia',
                   'campo obrigatório ausente (ou "apagar", para só apagar notas)')
        FROM arquivo
        WHERE json_type(j) = 'object'
          AND coalesce(json_type(j, '$.notas'), 'null') IN ('null', 'array')
          AND coalesce(json_type(j, '$.apagar'), 'null') IN ('null', 'array')
          AND coalesce(json_array_length(j, '$.notas'), 0) = 0
          AND coalesce(json_array_length(j, '$.apagar'), 0) = 0

        -- Chave de nota repetida no arquivo (a falha fica na segunda).
        UNION ALL
        SELECT ordem_doc || '.11', caminho || '.chave', 'repetido',
               printf('"%s" repete a chave de %s', chave, primeiro)
        FROM (
            SELECT ordem_doc, caminho, chave,
                   first_value(caminho) OVER mesma AS primeiro, row_number() OVER mesma AS posicao
            FROM importacao_nota
            WHERE typeof(chave) = 'text'
            WINDOW mesma AS (PARTITION BY chave ORDER BY ordem)
        )
        WHERE posicao > 1

        -- Itens: sem repetir, e exatamente um principal.
        UNION ALL
        SELECT ordem_doc || '.11', caminho || '.item', 'repetido',
               printf('"%s" repete %s', item, primeiro)
        FROM (
            SELECT ordem_doc, caminho, item, first_value(caminho) OVER mesmo AS primeiro,
                   row_number() OVER mesmo AS posicao
            FROM ligacao
            WHERE item IS NOT NULL
            WINDOW mesmo AS (PARTITION BY nota_ordem, item ORDER BY ordem)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT ordem_doc || '.21', caminho || '.principal', 'regra',
               printf('a nota já tem um item principal (%s)', primeiro)
        FROM (
            SELECT ordem_doc, caminho, first_value(caminho) OVER outro AS primeiro,
                   row_number() OVER outro AS posicao
            FROM ligacao
            WHERE principal
            WINDOW outro AS (PARTITION BY nota_ordem ORDER BY ordem)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT n.ordem_doc || '.41', n.caminho || '.itens', 'regra',
               'nenhum item é principal: marque um com "principal": true (o lugar da nota na lista)'
        FROM importacao_nota AS n
        WHERE json_type(n.obj, '$.itens') = 'array' AND json_array_length(n.obj, '$.itens') > 0
          AND NOT EXISTS (SELECT 1 FROM ligacao AS l WHERE l.nota_ordem = n.ordem AND l.principal)

        -- O texto: markdown ou arquivo, um dos dois.
        UNION ALL
        SELECT ordem_doc || '.50', caminho || '.markdown', 'ausente',
               'campo obrigatório ausente (ou "arquivo", com o caminho do .md)'
        FROM importacao_nota
        WHERE obj IS NOT NULL AND coalesce(json_type(obj, '$.markdown'), 'null') = 'null'
          AND coalesce(json_type(obj, '$.arquivo'), 'null') = 'null'

        UNION ALL
        SELECT ordem_doc || '.61', caminho || '.arquivo', 'regra',
               'a nota tem markdown e arquivo; o texto vem de um dos dois'
        FROM importacao_nota
        WHERE coalesce(json_type(obj, '$.markdown'), 'null') <> 'null'
          AND coalesce(json_type(obj, '$.arquivo'), 'null') <> 'null'

        -- O arquivo .md: lido, sem problema.
        UNION ALL
        SELECT n.ordem_doc || '.62', n.caminho || '.arquivo', 'arquivo_citado',
               printf('"%s": %s', n.obj ->> '$.arquivo',
                      coalesce(a.problema,
                               'o arquivo não foi lido (quem importa lê os arquivos que o JSON cita)'))
        FROM importacao_nota AS n
        LEFT JOIN importacao_arquivo AS a ON a.caminho = n.obj ->> '$.arquivo' AND a.imagem = 0
        WHERE json_type(n.obj, '$.arquivo') = 'text'
          AND coalesce(json_type(n.obj, '$.markdown'), 'null') = 'null'
          AND arquivo_problema(n.obj ->> '$.arquivo', 0) IS NULL
          AND (a.caminho IS NULL OR a.problema IS NOT NULL)

        -- O markdown, do JSON ou do arquivo: não vazio, só LF e tabulação, até 500 000 caracteres
        -- (sem os espaços e quebras de linha do fim, que não são gravados).
        UNION ALL
        SELECT nota_doc || passo, caminho, par ->> 0, prefixo || (par ->> 1)
        FROM (
            SELECT t.nota_doc, t.passo, t.caminho, t.prefixo,
                   CASE WHEN rtrim(t.valor, char(9, 10, 32)) = '' THEN
                            json_array('vazio', 'o texto está vazio')
                        WHEN instr(t.valor, char(13)) > 0 THEN
                            json_array('texto',
                                       'o texto tem CR (o fim de linha do Windows); use só LF')
                        WHEN instr(t.valor, char(0)) > 0
                             OR t.valor GLOB (SELECT controle_md FROM padrao) THEN
                            json_array('texto',
                                       'o texto tem caractere de controle (só a quebra de linha e a tabulação são aceitas)')
                        WHEN t.valor GLOB (SELECT metade FROM padrao) THEN
                            json_array('texto',
                                       'o texto tem um \u sem par (metade de um caractere UTF-16)')
                        WHEN length(rtrim(t.valor, char(9, 10, 32))) > 500000 THEN
                            json_array('tamanho',
                                       printf('o texto tem %d caracteres (máximo 500000)',
                                              length(rtrim(t.valor, char(9, 10, 32)))))
                   END AS par
            FROM texto AS t
        )
        WHERE par IS NOT NULL

        -- Imagens: nome sem repetir; o arquivo lido, sem problema, do tipo que o nome diz, até 4096
        -- px de lado; somadas, até 8 MiB por nota.
        UNION ALL
        SELECT ordem_doc || '.11', caminho || '.nome', 'repetido',
               printf('"%s" repete o nome de %s', nome, primeiro)
        FROM (
            SELECT ordem_doc, caminho, nome, first_value(caminho) OVER mesmo AS primeiro,
                   row_number() OVER mesmo AS posicao
            FROM figura
            WHERE nome IS NOT NULL
            WINDOW mesmo AS (PARTITION BY nota_ordem, nome ORDER BY ordem)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT ordem_doc || '.21', caminho || '.arquivo', 'arquivo_citado',
               printf('"%s": %s', arquivo,
                      coalesce(problema,
                               'o arquivo não foi lido (quem importa lê os arquivos que o JSON cita)'))
        FROM figura
        WHERE arquivo IS NOT NULL AND arquivo_problema(arquivo, 1) IS NULL
          AND (NOT lido OR problema IS NOT NULL)

        UNION ALL
        SELECT ordem_doc || '.22', caminho || '.arquivo', 'arquivo_citado',
               printf('"%s" é uma imagem %s, e o nome "%s" diz outro tipo (use %s)', arquivo,
                      upper(tipo), nome, iif(tipo = 'png', '.png', '.jpg ou .jpeg'))
        FROM figura
        WHERE lido AND problema IS NULL AND nome IS NOT NULL
          AND (tipo = 'png') <> (nome GLOB '*.png')

        UNION ALL
        SELECT ordem_doc || '.23', caminho || '.arquivo', 'arquivo_citado',
               printf('"%s": a imagem tem %d × %d px (máximo 4096 em cada lado)', arquivo, largura,
                      altura)
        FROM figura
        WHERE lido AND problema IS NULL AND (largura > 4096 OR altura > 4096)

        UNION ALL
        SELECT nota_doc || '.71', substr(caminho, 1, instr(caminho, '.imagens[') - 1) || '.imagens',
               'arquivo_citado',
               printf('as imagens somam %s MiB (máximo 8 MiB por nota)',
                      replace(printf('%.1f', sum(tamanho) / 1048576.0), '.', ','))
        FROM figura
        WHERE lido AND problema IS NULL
        GROUP BY nota_ordem
        HAVING sum(tamanho) > 8388608

        -- O markdown mostra só as imagens que vieram, e cada imagem que veio aparece nele.
        UNION ALL
        SELECT nota_doc || '.75.' || printf('%07d', linha), caminho, 'referencia',
               prefixo || printf('a imagem "%s" (linha %d) não veio em "imagens": a nota mostra só as imagens que vêm com ela',
                                 substr(alvo, 1, 80), linha)
        FROM referencia AS r
        WHERE NOT EXISTS (SELECT 1 FROM figura AS f
                          WHERE f.nota_ordem = r.nota_ordem AND f.nome = r.alvo)

        UNION ALL
        SELECT f.nota_doc || '.76.' || printf('%02d', f.ordem), f.caminho || '.nome', 'regra',
               printf('"%s" não aparece no markdown (mostre-a com ![legenda](%s))', f.nome, f.nome)
        FROM figura AS f
        WHERE f.nome IS NOT NULL
          AND EXISTS (SELECT 1 FROM texto AS t WHERE t.nota_ordem = f.nota_ordem)
          AND NOT EXISTS (SELECT 1 FROM referencia AS r
                          WHERE r.nota_ordem = f.nota_ordem AND r.alvo = f.nome)

        -- apagar: chaves de nota, sem repetir, que não estão também em notas.
        UNION ALL
        SELECT ordem_doc, caminho, 'tipo', 'precisa ser um texto (a chave de uma nota)'
        FROM importacao_apagar
        WHERE tipo_json <> 'text'

        UNION ALL
        SELECT ordem_doc || '.10', caminho,
               iif(length(chave) > 64 AND instr(chave, char(0)) = 0 AND chave GLOB '[a-z0-9]*'
                   AND chave NOT GLOB '*[^a-z0-9-]*' AND chave NOT GLOB '*-'
                   AND chave NOT GLOB '*--*', 'tamanho', 'valor'),
               CASE WHEN instr(chave, char(0)) > 0 OR chave NOT GLOB '[a-z0-9]*'
                         OR chave GLOB '*[^a-z0-9-]*' OR chave GLOB '*-' OR chave GLOB '*--*' THEN
                        printf('"%s%s" não é uma chave válida (use a-z, 0-9 e hífen)',
                               substr(chave, 1, 40), iif(length(chave) > 40, '…', ''))
                    ELSE printf('a chave tem %d caracteres (máximo 64)', length(chave))
               END
        FROM importacao_apagar
        WHERE chave IS NOT NULL
          AND (instr(chave, char(0)) > 0 OR chave NOT GLOB '[a-z0-9]*'
               OR chave GLOB '*[^a-z0-9-]*' OR chave GLOB '*-' OR chave GLOB '*--*'
               OR length(chave) > 64)

        UNION ALL
        SELECT ordem_doc || '.11', caminho, 'repetido', printf('"%s" repete %s', chave, primeiro)
        FROM (
            SELECT ordem_doc, caminho, chave, first_value(caminho) OVER mesma AS primeiro,
                   row_number() OVER mesma AS posicao
            FROM importacao_apagar
            WHERE chave IS NOT NULL
            WINDOW mesma AS (PARTITION BY chave ORDER BY ordem)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT p.ordem_doc || '.12', p.caminho, 'regra',
               printf('"%s" também está em %s: uma nota do arquivo é escrita ou apagada', p.chave,
                      n.caminho)
        FROM importacao_apagar AS p
        JOIN importacao_nota AS n ON n.chave = p.chave
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem, caminho
LIMIT 51;

-- 3. O arquivo já em linhas (válido daqui em diante): os itens e as imagens de cada nota, o
--    conteúdo e o que acontece com cada nota:
--      novo      a chave não existe;
--      recriado  a chave é de uma nota excluída (a lápide sai, o conteúdo é o do arquivo);
--      alterado  a nota existe e o arquivo é diferente;
--      igual     tipo, título, markdown, itens e imagens idênticos (nada muda, nem o autor);
--      apagado   a chave está em apagar e a nota está viva;
--      ausente   a chave está em apagar e a nota não existe ou já foi excluída (nada muda).
--    O conteúdo igual é o critério da versão: uma nota recriada igual volta sem versão nova.
CREATE TEMP TABLE importacao_ligacao AS
SELECT n.chave AS nota, e.obj ->> '$.item' AS item, e.ordem,
       json_type(e.obj, '$.principal') IS 'true'
       OR (coalesce(json_type(e.obj, '$.principal'), 'null') = 'null'
           AND json_array_length(n.obj, '$.itens') = 1) AS principal
FROM importacao_elemento AS e
JOIN importacao_nota AS n ON n.ordem = e.nota_ordem
WHERE e.campo = 'itens';

CREATE TEMP TABLE importacao_figura AS
SELECT n.chave AS nota, e.obj ->> '$.nome' AS nome, a.tipo, a.largura, a.altura, a.bytes
FROM importacao_elemento AS e
JOIN importacao_nota AS n ON n.ordem = e.nota_ordem
JOIN importacao_arquivo AS a ON a.caminho = e.obj ->> '$.arquivo' AND a.imagem = 1
WHERE e.campo = 'imagens';

-- itens: a lista no formato do arquivo, como nota_versao.itens e v_nota.json a escrevem.
CREATE TEMP TABLE importacao_estado AS
WITH
    conteudo AS (
        SELECT n.chave, n.caminho, n.ordem_doc, n.obj ->> '$.tipo' AS tipo,
               n.obj ->> '$.titulo' AS titulo,
               rtrim(coalesce(n.obj ->> '$.markdown',
                              (SELECT a.texto FROM importacao_arquivo AS a
                               WHERE a.caminho = n.obj ->> '$.arquivo' AND a.imagem = 0)),
                     char(9, 10, 32)) AS markdown,
               (SELECT json_group_array(json(iif(l.principal,
                                                 json_object('item', l.item, 'principal', json('true')),
                                                 json_object('item', l.item)))
                                        ORDER BY l.ordem)
                FROM importacao_ligacao AS l WHERE l.nota = n.chave) AS itens
        FROM importacao_nota AS n
    ),
    comparado AS (
        SELECT c.*, m.chave IS NOT NULL AS existe, m.excluido_em IS NOT NULL AS lapide,
               m.tipo IS c.tipo AND m.titulo IS c.titulo AND m.markdown IS c.markdown
               AND c.itens IS (SELECT json_group_array(json(iif(i.principal,
                                                                json_object('item', i.item,
                                                                            'principal', json('true')),
                                                                json_object('item', i.item)))
                                                       ORDER BY i.ordem)
                               FROM nota_item AS i WHERE i.nota = m.chave)
               AND (SELECT count(*) FROM importacao_figura AS f WHERE f.nota = c.chave)
                   = (SELECT count(*) FROM nota_imagem AS i WHERE i.nota = m.chave AND i.ate IS NULL)
               AND NOT EXISTS (SELECT 1 FROM importacao_figura AS f
                               WHERE f.nota = c.chave
                                 AND NOT EXISTS (SELECT 1 FROM nota_imagem AS i
                                                 WHERE i.nota = f.nota AND i.nome = f.nome
                                                   AND i.ate IS NULL AND i.tipo = f.tipo
                                                   AND i.bytes = f.bytes)) AS igual
        FROM conteudo AS c
        LEFT JOIN nota AS m ON m.chave = c.chave
    )
SELECT chave, caminho, ordem_doc, tipo, titulo, markdown, itens, igual,
       CASE WHEN NOT existe THEN 'novo' WHEN lapide THEN 'recriado' WHEN igual THEN 'igual'
            ELSE 'alterado' END AS estado
FROM comparado
UNION ALL
SELECT p.chave, p.caminho, p.ordem_doc, NULL, NULL, NULL, NULL, NULL,
       iif(m.chave IS NOT NULL AND m.excluido_em IS NULL, 'apagado', 'ausente')
FROM importacao_apagar AS p
LEFT JOIN nota AS m ON m.chave = p.chave;

-- 4. Validação contra o banco:
--    - um arquivo velho não desfaz o trabalho de outro: a nota que mudou ou foi excluída depois
--      que o arquivo foi escrito (lote.escrito_em) não é mudada, apagada nem recriada por ele
--      (igual passa: não muda nada);
--    - o que o dono marca é dele: uma nota favorita não é apagada por arquivo.
WITH
    lote (escrito_em) AS (SELECT jsonb(:json) ->> '$.lote.escrito_em'),
    muda AS (
        SELECT e.*, m.alterado_em, m.excluido_em, m.lote AS m_lote, m.excluido_lote
        FROM importacao_estado AS e
        JOIN nota AS m ON m.chave = e.chave
        WHERE e.estado IN ('alterado', 'apagado', 'recriado')
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        -- A chave vale no banco inteiro, e o dono da nota é o cargo do item principal dela: o
        -- arquivo não muda, recria nem apaga a nota de outro cargo.
        SELECT e.ordem_doc, 0, e.caminho || iif(e.estado IN ('apagado', 'ausente'), '', '.chave'),
               'edital',
               printf('a nota "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                      e.chave, (SELECT cargo FROM v_escopo))
        FROM importacao_estado AS e
        JOIN nota_item AS p ON p.nota = e.chave AND p.principal
        WHERE NOT (p.item > (SELECT cargo FROM v_escopo) || '/' AND p.item < (SELECT cargo FROM v_escopo) || '0')

        UNION ALL
        SELECT m.ordem_doc, 1, m.caminho, 'conflito',
               printf('a nota "%s" foi excluída depois que este arquivo foi escrito (%s): %s em %s; '
                      || 'tire-a do arquivo, ou leia o banco de novo (v_nota) se ela deve voltar',
                      m.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT printf('%s a apagou com "%s"', l.autor, l.chave)
                                FROM nota_lote AS l WHERE l.id = m.excluido_lote),
                               'o dono a excluiu no app'),
                      m.excluido_em)
        FROM muda AS m
        WHERE m.excluido_em IS NOT NULL AND m.excluido_em > (SELECT escrito_em FROM lote)

        UNION ALL
        SELECT m.ordem_doc, 1, m.caminho, 'conflito',
               printf('a nota "%s" mudou depois que este arquivo foi escrito (%s): %s em %s; '
                      || 'leia a nota de novo (v_nota) e refaça o arquivo',
                      m.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT printf('%s importou "%s"', l.autor, l.chave)
                                FROM nota_lote AS l WHERE l.id = m.m_lote),
                               'o dono a editou no app'),
                      m.alterado_em)
        FROM muda AS m
        WHERE m.alterado_em > (SELECT escrito_em FROM lote)
          AND (m.excluido_em IS NULL OR m.excluido_em <= (SELECT escrito_em FROM lote))

        UNION ALL
        SELECT e.ordem_doc, 2, e.caminho, 'protegido',
               printf('a nota "%s" é favorita do dono (desde %s) e não sai: o que o dono marca é dele',
                      e.chave, f.favoritada_em)
        FROM importacao_estado AS e
        JOIN nota_favorita AS f ON f.nota = e.chave
        WHERE e.estado = 'apagado'
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 5. Gravação. A importação entra no histórico se mudou alguma nota.
INSERT INTO nota_lote (chave, autor, escrito_em, importado_em, nota)
SELECT j ->> '$.lote.chave', j ->> '$.lote.autor', j ->> '$.lote.escrito_em', :agora,
       j ->> '$.lote.nota'
FROM (SELECT jsonb(:json) AS j)
WHERE EXISTS (SELECT 1 FROM importacao_estado
              WHERE estado IN ('novo', 'recriado', 'alterado', 'apagado'));

-- O conteúdo que muda vai inteiro para o histórico (a versão atual de cada nota alterada, ou
-- recriada com outro conteúdo), antes de ser substituído.
INSERT INTO nota_versao (nota, versao, tipo, titulo, markdown, itens, autor, lote, alterado_em)
SELECT m.chave, m.versao, m.tipo, m.titulo, m.markdown,
       (SELECT json_group_array(json(iif(i.principal,
                                         json_object('item', i.item, 'principal', json('true')),
                                         json_object('item', i.item)))
                                ORDER BY i.ordem)
        FROM nota_item AS i WHERE i.nota = m.chave),
       m.autor, m.lote, m.alterado_em
FROM importacao_estado AS e
JOIN nota AS m ON m.chave = e.chave
WHERE e.estado IN ('alterado', 'recriado') AND NOT e.igual;

-- Nessas notas, as imagens que saem ou mudam passam a valer só até a versão atual; as que ficam
-- iguais (nome, tipo e bytes) seguem valendo na versão nova.
UPDATE nota_imagem
SET ate = (SELECT m.versao FROM nota AS m WHERE m.chave = nota_imagem.nota)
WHERE ate IS NULL
  AND nota IN (SELECT chave FROM importacao_estado
               WHERE estado IN ('alterado', 'recriado') AND NOT igual)
  AND NOT EXISTS (SELECT 1 FROM importacao_figura AS f
                  WHERE f.nota = nota_imagem.nota AND f.nome = nota_imagem.nome
                    AND f.tipo = nota_imagem.tipo AND f.bytes = nota_imagem.bytes);

-- Novas: a versão 1, com o autor e o lote do arquivo.
INSERT INTO nota (chave, tipo, titulo, markdown, versao, autor, lote, criado_em, alterado_em,
                  palavras)
SELECT e.chave, e.tipo, e.titulo, e.markdown, 1, jsonb(:json) ->> '$.lote.autor',
       (SELECT max(id) FROM nota_lote), :agora, :agora, palavras(e.markdown)
FROM importacao_estado AS e
WHERE e.estado = 'novo';

-- Alteradas e recriadas: o conteúdo do arquivo, a versão seguinte se ele mudou, o autor e o lote
-- do arquivo, sem a lápide. criado_em fica o da primeira criação.
UPDATE nota
SET tipo = e.tipo, titulo = e.titulo, markdown = e.markdown, palavras = palavras(e.markdown),
    versao = nota.versao + NOT e.igual,
    autor = jsonb(:json) ->> '$.lote.autor', lote = (SELECT max(id) FROM nota_lote),
    alterado_em = :agora, excluido_em = NULL, excluido_lote = NULL
FROM importacao_estado AS e
WHERE nota.chave = e.chave AND e.estado IN ('alterado', 'recriado');

-- As imagens novas ou que mudaram entram desde a versão atual da nota (as iguais já estão).
INSERT INTO nota_imagem (nota, nome, desde, tipo, largura, altura, bytes)
SELECT f.nota, f.nome, m.versao, f.tipo, f.largura, f.altura, f.bytes
FROM importacao_figura AS f
JOIN importacao_estado AS e ON e.chave = f.nota AND e.estado IN ('novo', 'alterado', 'recriado')
JOIN nota AS m ON m.chave = f.nota
WHERE NOT EXISTS (SELECT 1 FROM nota_imagem AS i
                  WHERE i.nota = f.nota AND i.nome = f.nome AND i.ate IS NULL);

-- Os itens do arquivo no lugar dos que havia.
DELETE FROM nota_item
WHERE nota IN (SELECT chave FROM importacao_estado WHERE estado IN ('alterado', 'recriado'));

INSERT INTO nota_item (nota, item, ordem, principal)
SELECT l.nota, l.item, l.ordem, l.principal
FROM importacao_ligacao AS l
JOIN importacao_estado AS e ON e.chave = l.nota AND e.estado IN ('novo', 'alterado', 'recriado');

-- Apagadas: a lápide, com o lote que apagou. O conteúdo, as versões e as revisões ficam.
UPDATE nota
SET excluido_em = :agora, excluido_lote = (SELECT max(id) FROM nota_lote)
WHERE chave IN (SELECT chave FROM importacao_estado WHERE estado = 'apagado');

-- O resultado de cada nota, para o relatório (recriada conta como nova), e o resumo para o C
-- (ausente não conta).
CREATE TEMP TABLE importacao_objeto AS
SELECT 'nota' AS tipo, chave, iif(estado = 'recriado', 'novo', estado) AS estado,
       ordem_doc AS ordem
FROM importacao_estado;

CREATE TEMP TABLE importacao_resumo AS
SELECT iif(estado = 'recriado', 'novo', estado) AS estado, count(*) AS n
FROM importacao_estado
WHERE estado <> 'ausente'
GROUP BY 1;

DROP TABLE temp.importacao_nota;
DROP TABLE temp.importacao_elemento;
DROP TABLE temp.importacao_apagar;
DROP TABLE temp.importacao_ligacao;
DROP TABLE temp.importacao_figura;
DROP TABLE temp.importacao_estado;
DROP TABLE temp.importacao_arquivo;
