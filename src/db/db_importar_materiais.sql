-- db_importar_materiais.sql — importação de materiais no formato "concurseiro-materiais"
-- (brain/API/conteudo/materiais.md).
--
-- db_import_materiais roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C: UTF-8 válido e JSON padrão, como o do edital) e
-- :agora à hora local da importação ("AAAA-MM-DD HH:MM:SS"). Só as validações (2 e 4) devolvem
-- linhas: as falhas (caminho, código, motivo), até 51 na ordem do arquivo
-- (brain/API/conteudo/README.md, "O que a importação devolve"); nesse caso nada mais roda e a
-- transação é desfeita. Os caminhos usam a notação do JSON, com índices a partir de 0:
-- materiais[3].link. No fim ficam temp.importacao_objeto (tipo, chave, estado, ordem) e
-- temp.importacao_resumo (estado, n): o C lê delas o resultado e o resumo e as apaga antes do
-- COMMIT.
--
-- Usa duas funções que db_open registra na conexão (SQLITE_DIRECTONLY: só em instrução direta,
-- nunca no esquema, que abre em qualquer sqlite3), as mesmas que o app usa no cadastro:
--   youtube_id(link)    o id do vídeo (11 caracteres) ou da lista que o link aponta; NULL se não
--                       for do YouTube (db_youtube_id em db.h);
--   link_problema(link) por que o link não serve (http, https ou caminho completo de arquivo, sem
--                       programa); NULL se serve (db_material_link_problem em db.h).
--
-- Limites (repetidos em brain/API/conteudo/materiais.md): 500 materiais por arquivo; chaves até 64;
-- título 120; link 2000; descrição 300 (pode ter quebra de linha); ordem 1 a 999; duração de 0:01 a
-- 99:59:59.

-- 1. Os materiais do arquivo, um por linha. ordem_doc ordena as falhas na ordem do arquivo ('m...'
--    vem depois de '' (formato, versao) e de 'a' (lote)). A descida para no limite da lista (quem
--    passa dele é acusado pelo tamanho).
CREATE TEMP TABLE importacao_material AS
SELECT 'm' || printf('%03d', e.key) AS ordem_doc, 'materiais[' || e.key || ']' AS caminho,
       e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj,
       iif(e.type = 'object', e.value ->> '$.chave', NULL) AS chave
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.materiais') AS e
WHERE json_type(a.j, '$.materiais') = 'array' AND e.key < 500;

-- 2. Validação da forma: cada objeto (a raiz, o lote, cada material) campo a campo contra a tabela
--    `regra`; depois as regras entre campos. As falhas saem na ordem do arquivo; dentro de cada
--    objeto, na ordem dos campos da tabela.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    -- controle: C0, DEL, C1 e os separadores de linha e parágrafo; controle_linhas: o mesmo sem a
    -- quebra de linha (LF), que a descrição aceita. metade: metade de par UTF-16. espaco: os
    -- espaços do Unicode e o BOM, que não podem sobrar nas pontas (na descrição, a quebra também).
    padrao (controle, controle_linhas, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(1) || '-' || char(9) || char(11) || '-' || char(31) || char(127)
               || char(128) || '-' || char(159) || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    -- objeto: raiz, lote ou material. passo ordena as falhas dentro do objeto. tipo: o que o valor
    -- precisa ser; minimo e maximo: faixa dos inteiros, tamanho máximo dos textos ou elementos das
    -- listas. item, tipo, titulo e link são obrigatórios num material sem "apagar" (regra à parte).
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL),
               ('raiz', 'cargo', 3, 'cargo', 0, NULL, NULL),
               ('raiz', 'lote', 0, 'objeto', 1, NULL, NULL),
               ('raiz', 'materiais', 0, 'lista', 1, 1, 500),
               ('lote', 'chave', 10, 'chave', 1, NULL, 64),
               ('lote', 'autor', 20, 'autor', 1, NULL, NULL),
               ('lote', 'escrito_em', 30, 'data_hora', 1, NULL, NULL),
               ('lote', 'nota', 40, 'texto', 0, NULL, 2000),
               ('material', 'chave', 10, 'chave', 1, NULL, 64),
               ('material', 'apagar', 20, 'verdadeiro', 0, NULL, NULL),
               ('material', 'item', 30, 'item', 0, NULL, NULL),
               ('material', 'tipo', 40, 'tipo', 0, NULL, NULL),
               ('material', 'titulo', 50, 'texto', 0, NULL, 120),
               ('material', 'link', 60, 'link', 0, NULL, 2000),
               ('material', 'duracao', 70, 'duracao', 0, NULL, NULL),
               ('material', 'descricao', 80, 'texto_linhas', 0, NULL, 300),
               ('material', 'ordem', 90, 'inteiro', 0, 1, 999)
    ),
    -- obj é NULL quando o valor não é objeto. Os campos da raiz caem na seção do que guardam:
    -- formato e versao primeiro (''), depois lote ('a') e materiais ('m', antes de 'm000').
    objeto (ordem_doc, prefixo, tipo, obj) AS (
        SELECT '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT 'a', 'lote.', 'lote',
               iif(json_type(j, '$.lote') = 'object', jsonb_extract(j, '$.lote'), NULL)
        FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'material', obj FROM importacao_material
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz',
                   CASE c.key WHEN 'lote' THEN 'a' WHEN 'materiais' THEN 'm' ELSE '' END,
                   o.ordem_doc),
               o.tipo, iif(c.type = 'array', json_array_length(c.value), NULL), c.key,
               o.prefixo || c.key, c.type, c.atom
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
               'não há edital em estudo: importe um edital antes, ou diga em "cargo" de qual cargo é este arquivo'
        FROM arquivo
        WHERE json_type(j) = 'object' AND coalesce(json_type(j, '$.cargo'), 'null') = 'null'
          AND NOT EXISTS (SELECT 1 FROM v_escopo AS e JOIN cargo AS c ON c.chave = e.cargo)

        UNION ALL
        SELECT ordem_doc, 0, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_material
        WHERE tipo <> 'object'

        UNION ALL
        SELECT ordem_doc, 5, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz', CASE r.campo WHEN 'lote' THEN 'a' WHEN 'materiais' THEN 'm'
                                                 ELSE '' END,
                   o.ordem_doc),
               r.passo, o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        -- Num material sem "apagar", item, tipo, titulo e link são obrigatórios.
        UNION ALL
        SELECT n.ordem_doc, r.passo, n.caminho || '.' || r.campo, 'ausente',
               'campo obrigatório ausente'
        FROM importacao_material AS n
        JOIN regra AS r ON r.objeto = 'material' AND r.campo IN ('item', 'tipo', 'titulo', 'link')
        WHERE n.obj IS NOT NULL AND json_type(n.obj, '$.apagar') IS NOT 'true'
          AND coalesce(json_type(n.obj, '$.' || r.campo), 'null') = 'null'

        -- Campos desconhecidos; tipo, formato e faixa dos conhecidos (null num campo opcional é o
        -- mesmo que ausente). Cada falha é o par [código, motivo].
        UNION ALL
        SELECT ordem_doc, passo, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 6) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-materiais' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-materiais"'))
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
                       WHEN r.tipo = 'inteiro' THEN
                           CASE WHEN c.tipo <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN c.valor NOT BETWEEN r.minimo AND r.maximo THEN
                                    json_array('faixa',
                                               printf('%s está fora da faixa (%d a %d)', c.valor,
                                                      r.minimo, r.maximo))
                           END
                       WHEN r.tipo = 'verdadeiro' THEN
                           iif(c.tipo = 'true', NULL,
                               json_array('valor',
                                          'só aceita true (para manter o material, tire o campo)'))
                       WHEN r.tipo = 'duracao' AND c.tipo <> 'text' THEN
                           json_array('tipo',
                                      'precisa ser um texto (M:SS ou H:MM:SS, como o YouTube mostra)')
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
                       WHEN r.tipo IN ('texto', 'texto_linhas', 'link') THEN
                           CASE WHEN c.valor = '' THEN json_array('vazio', 'o texto está vazio')
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor GLOB (SELECT iif(r.tipo = 'texto_linhas',
                                                                 controle_linhas, controle)
                                                      FROM padrao) THEN
                                    json_array('texto',
                                               iif(r.tipo = 'texto_linhas',
                                                   'o texto tem caractere de controle (só a quebra de linha é aceita)',
                                                   'o texto tem caractere de controle (quebra de linha, tabulação...)'))
                                WHEN c.valor GLOB (SELECT metade FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem um \u sem par (metade de um caractere UTF-16)')
                                WHEN c.valor <> trim(c.valor, (SELECT espaco || iif(r.tipo = 'texto_linhas',
                                                                                    char(10), '')
                                                                FROM padrao)) THEN
                                    json_array('texto',
                                               'o texto tem espaço sobrando no início ou no fim')
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('o texto tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                                WHEN r.tipo = 'link' AND link_problema(c.valor) IS NOT NULL THEN
                                    json_array('valor', link_problema(c.valor))
                           END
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
                           iif(c.valor = 'artigo',
                               json_array('valor', 'tipo ''artigo'' não existe mais: use ''outro'''),
                           iif(c.valor IN (SELECT chave FROM material_tipo), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um tipo de material (use %s)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''),
                                                 (SELECT group_concat(chave, ', ' ORDER BY ordem)
                                                  FROM material_tipo)))))
                       WHEN r.tipo = 'duracao' THEN
                           CASE WHEN NOT (c.valor GLOB '[0-9]:[0-5][0-9]'
                                          OR c.valor GLOB '[0-9][0-9]:[0-5][0-9]'
                                          OR c.valor GLOB '[0-9][0-9][0-9]:[0-5][0-9]'
                                          OR c.valor GLOB '[0-9]:[0-5][0-9]:[0-5][0-9]'
                                          OR c.valor GLOB '[0-9][0-9]:[0-5][0-9]:[0-5][0-9]') THEN
                                    json_array('valor',
                                               printf('"%s%s" não é uma duração válida (use M:SS ou H:MM:SS, como o YouTube mostra: "42:18", "1:05:30")',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', '')))
                                WHEN c.valor GLOB '*[1-9]*' IS 0 THEN
                                    json_array('faixa', 'a duração é zero')
                           END
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE par IS NOT NULL

        -- Chave repetida no arquivo (a falha fica na segunda).
        UNION ALL
        SELECT ordem_doc, 11, caminho || '.chave', 'repetido',
               printf('"%s" repete a chave de %s', chave, primeiro)
        FROM (
            SELECT ordem_doc, caminho, chave,
                   first_value(caminho) OVER mesma AS primeiro, row_number() OVER mesma AS posicao
            FROM importacao_material
            WHERE typeof(chave) = 'text'
            WINDOW mesma AS (PARTITION BY chave ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        -- Um material com "apagar" leva só a chave.
        UNION ALL
        SELECT ordem_doc, 21, caminho || '.apagar', 'regra',
               'um material com "apagar" leva só a chave'
        FROM importacao_material
        WHERE json_type(obj, '$.apagar') = 'true'
          AND (SELECT count(*) FROM jsonb_each(obj) WHERE type <> 'null') > 2

        -- Um link do YouTube é um vídeo (a tela mostra a miniatura dele).
        UNION ALL
        SELECT ordem_doc, 61, caminho || '.tipo', 'regra',
               printf('o link é do YouTube; o tipo é "video", não "%s"', obj ->> '$.tipo')
        FROM importacao_material
        WHERE json_type(obj, '$.tipo') = 'text' AND (obj ->> '$.tipo') <> 'video'
          AND (obj ->> '$.tipo') IN (SELECT chave FROM material_tipo)
          AND json_type(obj, '$.link') = 'text'
          AND youtube_id(obj ->> '$.link') IS NOT NULL
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 3. O arquivo já em linhas (válido daqui em diante) e o que acontece com cada material:
--      novo      a chave não existe;
--      recriado  a chave é de um material excluído (a lápide sai, o conteúdo é o do arquivo);
--      alterado  o material existe e o arquivo é diferente;
--      igual     material, tipo, título, link, duração, descrição e ordem idênticos (nada muda,
--                nem o autor);
--      apagado   "apagar" num material vivo;
--      ausente   "apagar" num material que não existe ou já foi excluído (nada muda).
CREATE TEMP TABLE importacao_estado AS
SELECT n.chave, n.caminho, n.ordem_doc, n.apagar, n.item, n.tipo, n.titulo, n.link, n.youtube,
       n.segundos, n.descricao, n.ordem,
       m.chave IS NOT NULL AND m.excluido_em IS NULL AS vivo,
       CASE WHEN n.apagar THEN iif(m.chave IS NOT NULL AND m.excluido_em IS NULL, 'apagado', 'ausente')
            WHEN m.chave IS NULL THEN 'novo'
            WHEN m.excluido_em IS NOT NULL THEN 'recriado'
            WHEN m.item = n.item AND m.tipo = n.tipo AND m.titulo = n.titulo AND m.link = n.link
                 AND m.segundos IS n.segundos AND m.descricao IS n.descricao
                 AND m.ordem IS n.ordem THEN 'igual'
            ELSE 'alterado'
       END AS estado
FROM (
    SELECT chave, caminho, ordem_doc, json_type(obj, '$.apagar') IS 'true' AS apagar,
           obj ->> '$.item' AS item, obj ->> '$.tipo' AS tipo, obj ->> '$.titulo' AS titulo,
           obj ->> '$.link' AS link, youtube_id(obj ->> '$.link') AS youtube,
           CASE WHEN length(obj ->> '$.duracao') - length(replace(obj ->> '$.duracao', ':', '')) = 2
                THEN substr(obj ->> '$.duracao', 1, instr(obj ->> '$.duracao', ':') - 1) * 3600
                     + substr(obj ->> '$.duracao', instr(obj ->> '$.duracao', ':') + 1, 2) * 60
                     + substr(obj ->> '$.duracao', -2)
                ELSE substr(obj ->> '$.duracao', 1, instr(obj ->> '$.duracao', ':') - 1) * 60
                     + substr(obj ->> '$.duracao', -2)
           END AS segundos,
           obj ->> '$.descricao' AS descricao, obj ->> '$.ordem' AS ordem
    FROM importacao_material
) AS n
LEFT JOIN material AS m ON m.chave = n.chave;

-- 4. Validação contra o banco:
--    - chaves "dono-..." são do app: um arquivo não cria material com elas (muda ou apaga, sim);
--    - um arquivo velho não desfaz o trabalho de outro: o material que mudou ou foi excluído depois
--      que o arquivo foi escrito (lote.escrito_em) não é mudado, apagado nem recriado por ele (igual
--      passa: não muda nada);
--    - o progresso é do dono: um material estudado não sai.
WITH
    lote (escrito_em) AS (SELECT jsonb(:json) ->> '$.lote.escrito_em'),
    muda AS (
        SELECT e.*, m.alterado_em, m.excluido_em, m.lote AS m_lote, m.excluido_lote, m.autor
        FROM importacao_estado AS e
        JOIN material AS m ON m.chave = e.chave
        WHERE e.estado IN ('alterado', 'apagado', 'recriado')
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        -- A chave vale no banco inteiro, e o dono do material é o cargo do item dele: o arquivo não
        -- muda, recria nem apaga o material de outro cargo.
        SELECT e.ordem_doc, 0, e.caminho || '.chave', 'edital',
               printf('o material "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                      e.chave, (SELECT cargo FROM v_escopo))
        FROM importacao_estado AS e
        JOIN material AS m ON m.chave = e.chave
        WHERE NOT (m.item > (SELECT cargo FROM v_escopo) || '/' AND m.item < (SELECT cargo FROM v_escopo) || '0')

        UNION ALL
        SELECT ordem_doc, 0, caminho || '.chave', 'valor',
               printf('"%s" é uma chave do app (os materiais que o dono cadastra começam com dono-); use outra chave',
                      chave)
        FROM importacao_estado
        WHERE estado = 'novo' AND chave GLOB 'dono-*'

        UNION ALL
        SELECT m.ordem_doc, 1, m.caminho, 'conflito',
               printf('o material "%s" foi excluído depois que este arquivo foi escrito (%s): %s em %s; '
                      || 'tire-o do arquivo, ou leia o banco de novo (v_material) se ele deve voltar',
                      m.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT printf('%s o apagou com "%s"', l.autor, l.chave)
                                FROM material_lote AS l WHERE l.id = m.excluido_lote),
                               'o dono o excluiu no app'),
                      m.excluido_em)
        FROM muda AS m
        WHERE m.excluido_em IS NOT NULL AND m.excluido_em > (SELECT escrito_em FROM lote)

        UNION ALL
        SELECT m.ordem_doc, 1, m.caminho, 'conflito',
               printf('o material "%s" mudou depois que este arquivo foi escrito (%s): %s em %s; '
                      || 'leia o material de novo (v_material) e refaça o arquivo',
                      m.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT printf('%s importou "%s"', l.autor, l.chave)
                                FROM material_lote AS l WHERE l.id = m.m_lote),
                               'o dono o editou no app'),
                      m.alterado_em)
        FROM muda AS m
        WHERE m.alterado_em > (SELECT escrito_em FROM lote)
          AND (m.excluido_em IS NULL OR m.excluido_em <= (SELECT escrito_em FROM lote))

        UNION ALL
        SELECT e.ordem_doc, 2, e.caminho || '.apagar', 'protegido',
               printf('o material "%s" foi estudado (%s) e não sai: o progresso é do dono',
                      e.chave, f.estudado_em)
        FROM importacao_estado AS e
        JOIN material_feito AS f ON f.material = e.chave
        WHERE e.estado = 'apagado'
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 5. Gravação. A importação entra no histórico se mudou algum material.
INSERT INTO material_lote (chave, autor, escrito_em, importado_em, nota)
SELECT j ->> '$.lote.chave', j ->> '$.lote.autor', j ->> '$.lote.escrito_em', :agora,
       j ->> '$.lote.nota'
FROM (SELECT jsonb(:json) AS j)
WHERE EXISTS (SELECT 1 FROM importacao_estado
              WHERE estado IN ('novo', 'recriado', 'alterado', 'apagado'));

-- O cache de cada vídeo ou lista novo nasce vazio (tudo a buscar); o que já existe fica.
INSERT INTO youtube (id, lista, miniatura_de)
SELECT DISTINCT youtube, length(youtube) <> 11, iif(length(youtube) = 11, youtube, NULL)
FROM importacao_estado
WHERE youtube IS NOT NULL AND estado IN ('novo', 'recriado', 'alterado')
ON CONFLICT (id) DO NOTHING;

-- Novos, recriados e alterados: o conteúdo do arquivo, o autor e o lote; a lápide sai. criado_em
-- fica o da primeira criação.
INSERT INTO material (chave, item, tipo, titulo, link, youtube, segundos, descricao, ordem, autor,
                      lote, criado_em, alterado_em)
SELECT e.chave, e.item, e.tipo, e.titulo, e.link, e.youtube, e.segundos, e.descricao, e.ordem,
       jsonb(:json) ->> '$.lote.autor', (SELECT max(id) FROM material_lote), :agora, :agora
FROM importacao_estado AS e
WHERE e.estado IN ('novo', 'recriado', 'alterado')
ON CONFLICT (chave) DO UPDATE SET
    item = excluded.item, tipo = excluded.tipo, titulo = excluded.titulo, link = excluded.link,
    youtube = excluded.youtube, segundos = excluded.segundos, descricao = excluded.descricao,
    ordem = excluded.ordem, autor = excluded.autor, lote = excluded.lote,
    alterado_em = excluded.alterado_em, excluido_em = NULL, excluido_lote = NULL;

-- Apagados: a lápide, com o lote que apagou. O conteúdo e o progresso ficam guardados.
UPDATE material
SET excluido_em = :agora, excluido_lote = (SELECT max(id) FROM material_lote)
WHERE chave IN (SELECT chave FROM importacao_estado WHERE estado = 'apagado');

-- O resultado de cada material, para o relatório (recriado conta como novo), e o resumo para o C
-- (ausente não conta).
CREATE TEMP TABLE importacao_objeto AS
SELECT 'material' AS tipo, chave, iif(estado = 'recriado', 'novo', estado) AS estado,
       ordem_doc AS ordem
FROM importacao_estado;

CREATE TEMP TABLE importacao_resumo AS
SELECT iif(estado = 'recriado', 'novo', estado) AS estado, count(*) AS n
FROM importacao_estado
WHERE estado <> 'ausente'
GROUP BY 1;

DROP TABLE temp.importacao_material;
DROP TABLE temp.importacao_estado;
