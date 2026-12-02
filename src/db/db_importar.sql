-- db_importar.sql — importação de um edital no formato de brain/API/conteudo/edital.md.
--
-- db_import_edital roda estas instruções em ordem, numa transação, com :json ligado ao texto do
-- arquivo (já conferido em C: UTF-8 válido e JSON padrão). Só a validação (2) devolve linhas: as
-- falhas (caminho, código, motivo), na ordem do arquivo, até 51 (o relatório guarda 50 e diz se há
-- mais); nesse caso nada mais roda e a transação é desfeita. Os caminhos usam a notação do JSON,
-- com índices a partir de 0: materias[3].itens[1].chave; os códigos estão em
-- brain/API/conteudo/README.md, "O que a importação devolve". No fim fica temp.importacao_objeto
-- (tipo, chave, estado, ordem): o C lê dela o resultado de cada objeto e a apaga.
--
-- Limites (repetidos em brain/API/conteudo/edital.md): 8 níveis contando a matéria, 5000 itens,
-- chaves de até 64 caracteres e textos com o máximo de cada campo na tabela `regra`.

-- 1. Os itens do arquivo, um por linha. ordem_doc junta os índices de cada nível com 5 dígitos,
--    então ordenar por ela é ler o arquivo de cima para baixo. A descida vai um nível além do
--    máximo (para acusar a profundidade) e para no primeiro item além do total máximo.
--
--    Desempenho: o arquivo vira JSONB uma vez só (MATERIALIZED), e a chave do cargo também, que
--    os passos de gravação leem daqui. Sem isso, cada linha relia (e reconvertia) o arquivo
--    inteiro, e o custo crescia com itens × tamanho do arquivo (segundos com alguns MB).
CREATE TEMP TABLE importacao_item AS
WITH RECURSIVE
    arquivo (j, cargo) AS MATERIALIZED (
        SELECT j, (j ->> '$.edital.chave') || '/' || (j ->> '$.cargo.chave')
        FROM (SELECT jsonb(:json) AS j)
    ),
    no (caminho, ordem_doc, nivel, ordem, pai_doc, pai, cargo, tipo, obj) AS (
        -- Só as 5001 primeiras matérias entram na fila: o total já passa do máximo.
        SELECT 'materias[' || e.key || ']', printf('%05d', e.key), 1, e.key, '', a.cargo, a.cargo,
               e.type, iif(e.type = 'object', e.value, NULL)
        FROM arquivo AS a, jsonb_each(a.j, '$.materias') AS e
        WHERE json_type(a.j, '$.materias') = 'array' AND e.key <= 5000
        UNION ALL
        SELECT n.caminho || '.itens[' || e.key || ']', n.ordem_doc || printf('%05d', e.key),
               n.nivel + 1, e.key, n.ordem_doc, n.pai || '/' || (n.obj ->> '$.chave'), n.cargo,
               e.type, iif(e.type = 'object', e.value, NULL)
        FROM no AS n, jsonb_each(n.obj, '$.itens') AS e
        WHERE n.nivel <= 8 AND json_type(n.obj, '$.itens') = 'array'
        LIMIT 5001
    )
SELECT caminho, ordem_doc, nivel, ordem, pai_doc, pai, cargo, tipo, obj,
       pai || '/' || (obj ->> '$.chave') AS chave
FROM no;

-- 2. Validação. Cada objeto (a raiz, edital, cargo e cada item) é conferido campo a campo contra
--    a tabela `regra`. As falhas saem na ordem: formato e versao; o resto da raiz; edital; cargo;
--    materias e os itens na ordem do arquivo; dentro de cada objeto, na ordem dos campos da
--    tabela.
WITH
    arquivo (j) AS MATERIALIZED (SELECT jsonb(:json)),
    -- Caracteres de controle (C0, DEL e C1), quebras de linha e tabulações incluídas; e as
    -- metades de par UTF-16 (U+D800 a U+DFFF), que um "\ud800" sem par vira no texto e que não
    -- são UTF-8 válido.
    padrao (controle, metade) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*'
    ),
    -- objeto: raiz, edital, cargo ou item. passo ordena as falhas dentro do objeto. tipo: o que
    -- o valor precisa ser; minimo e maximo: faixa dos inteiros ou tamanho máximo dos textos.
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL),
               ('raiz', 'edital', 0, 'objeto', 1, NULL, NULL),
               ('raiz', 'cargo', 0, 'objeto', 1, NULL, NULL),
               ('raiz', 'materias', 0, 'lista', 1, NULL, NULL),
               ('edital', 'chave', 30, 'chave', 1, NULL, 64),
               ('edital', 'orgao', 40, 'texto', 1, NULL, 200),
               ('edital', 'numero', 50, 'texto', 1, NULL, 60),
               ('edital', 'banca', 60, 'texto', 1, NULL, 120),
               ('edital', 'publicado_em', 70, 'data', 1, NULL, NULL),
               ('edital', 'prova_em', 80, 'data', 1, NULL, NULL),
               ('edital', 'prova_confirmada', 85, 'booleano', 0, NULL, NULL),
               ('edital', 'fonte', 90, 'texto', 1, NULL, 300),
               ('edital', 'nota', 100, 'texto', 0, NULL, 1000),
               ('cargo', 'chave', 30, 'chave', 1, NULL, 64),
               ('cargo', 'nome', 40, 'texto', 1, NULL, 200),
               ('cargo', 'requisito', 50, 'texto', 0, NULL, 1000),
               ('cargo', 'vagas', 60, 'texto', 0, NULL, 120),
               ('cargo', 'carga_horaria', 70, 'texto', 0, NULL, 60),
               ('cargo', 'vencimento_centavos', 80, 'inteiro', 0, 0, 1000000000),
               ('cargo', 'nota_minima_centesimos', 90, 'inteiro', 0, 0, 1000000),
               ('item', 'chave', 30, 'chave', 1, NULL, 64),
               ('item', 'nome', 40, 'texto', 1, NULL, 300),
               ('item', 'nota', 50, 'texto', 0, NULL, 1000),
               ('item', 'icone', 60, 'icone', 0, NULL, 64),
               ('item', 'questoes', 70, 'inteiro', 0, 1, 1000),
               ('item', 'valor_centesimos', 80, 'inteiro', 0, 1, 100000),
               ('item', 'itens', 90, 'lista', 0, NULL, NULL)
    ),
    -- secao e ordem_doc posicionam o objeto no arquivo; obj é NULL quando o valor não é objeto.
    objeto (secao, ordem_doc, caminho, prefixo, tipo, obj) AS (
        SELECT 0, '', '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT 1, '', 'edital', 'edital.', 'edital',
               iif(json_type(j, '$.edital') = 'object', jsonb_extract(j, '$.edital'), NULL)
        FROM arquivo
        UNION ALL
        SELECT 2, '', 'cargo', 'cargo.', 'cargo',
               iif(json_type(j, '$.cargo') = 'object', jsonb_extract(j, '$.cargo'), NULL)
        FROM arquivo
        UNION ALL
        SELECT 3, ordem_doc, caminho, caminho || '.', 'item', obj
        FROM importacao_item
        WHERE nivel <= 8
    ),
    -- Os campos da raiz caem na seção do que guardam (edital, cargo, materias).
    campo (secao, ordem_doc, dono, objeto, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT CASE WHEN o.tipo <> 'raiz' THEN o.secao
                    WHEN c.key = 'edital' THEN 1
                    WHEN c.key = 'cargo' THEN 2
                    WHEN c.key = 'materias' THEN 3
                    ELSE 0 END,
               o.ordem_doc, o.caminho, o.tipo, c.key,
               o.prefixo || substr(c.key, 1, 40) || iif(length(c.key) > 40, '…', ''), c.type,
               c.atom
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    falha (secao, ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT 0, '', 0, '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        UNION ALL
        SELECT 3, ordem_doc, 0, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_item
        WHERE tipo <> 'object'

        UNION ALL
        SELECT 3, ordem_doc, 1, caminho, 'tamanho', 'passa do limite de 8 níveis (contando a matéria)'
        FROM importacao_item
        WHERE nivel > 8

        UNION ALL
        SELECT 3, '', 1, 'materias', 'vazio', 'a lista está vazia'
        FROM arquivo
        WHERE json_type(j, '$.materias') = 'array' AND json_array_length(j, '$.materias') = 0

        UNION ALL
        SELECT 3, '', 1, 'materias', 'tamanho', 'o edital passa do limite de 5000 itens'
        FROM (SELECT count(*) AS total FROM importacao_item)
        WHERE total > 5000

        UNION ALL
        SELECT secao, ordem_doc, 10, min(caminho), 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY secao, ordem_doc, dono, nome
        HAVING count(*) > 1

        UNION ALL
        SELECT CASE WHEN o.tipo <> 'raiz' THEN o.secao
                    WHEN r.campo = 'edital' THEN 1
                    WHEN r.campo = 'cargo' THEN 2
                    WHEN r.campo = 'materias' THEN 3
                    ELSE 0 END,
               o.ordem_doc, r.passo, o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE json_type(o.obj, '$.' || r.campo) IS NULL AND o.obj IS NOT NULL

        -- Campos desconhecidos; tipo, formato e faixa dos conhecidos (null num campo opcional é
        -- o mesmo que ausente). Cada falha é o par [código, motivo].
        UNION ALL
        SELECT secao, ordem_doc, passo, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.secao, c.ordem_doc, coalesce(r.passo, 11) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-edital' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-edital"'))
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
                           iif(c.tipo = 'array', NULL,
                               json_array('tipo', 'precisa ser uma lista ([ ... ])'))
                       WHEN r.tipo = 'inteiro' THEN
                           CASE WHEN c.tipo <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN c.valor NOT BETWEEN r.minimo AND r.maximo THEN
                                    json_array('faixa',
                                               printf('%s está fora da faixa (%d a %d)', c.valor,
                                                      r.minimo, r.maximo))
                           END
                       WHEN r.tipo = 'booleano' THEN
                           iif(c.tipo IN ('true', 'false'), NULL,
                               json_array('tipo', 'precisa ser true ou false'))
                       WHEN r.tipo IN ('chave', 'icone') THEN
                           CASE WHEN c.tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor NOT GLOB '[a-z0-9]*'
                                     OR c.valor GLOB '*[^a-z0-9-]*'
                                     OR c.valor GLOB '*-'
                                     OR c.valor GLOB '*--*' THEN
                                    json_array('valor',
                                               printf('"%s%s" não é %s (use a-z, 0-9 e hífen)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', ''),
                                                      iif(r.tipo = 'chave', 'uma chave válida',
                                                          'um nome de ícone válido')))
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('%s tem %d caracteres (máximo %d)',
                                                      iif(r.tipo = 'chave', 'a chave', 'o nome'),
                                                      length(c.valor), r.maximo))
                           END
                       WHEN r.tipo = 'texto' THEN
                           CASE WHEN c.tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                                WHEN c.valor = '' THEN json_array('vazio', 'o texto está vazio')
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor GLOB (SELECT controle FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem caractere de controle (quebra de linha, tabulação...)')
                                WHEN c.valor GLOB (SELECT metade FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem um \u sem par (metade de um caractere UTF-16)')
                                WHEN c.valor <> trim(c.valor) THEN
                                    json_array('texto',
                                               'o texto tem espaço sobrando no início ou no fim')
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('o texto tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                           END
                       WHEN r.tipo = 'data' THEN
                           CASE WHEN c.tipo <> 'text' THEN
                                    json_array('tipo', 'precisa ser um texto com a data (AAAA-MM-DD)')
                                WHEN date(c.valor) IS NOT c.valor
                                     OR c.valor NOT BETWEEN '1900-01-01' AND '2999-12-31' THEN
                                    json_array('valor',
                                               printf('"%s%s" não é uma data válida (use AAAA-MM-DD)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', '')))
                           END
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE par IS NOT NULL

        -- Chaves repetidas entre irmãos (a falha fica na segunda). Irmãos têm o mesmo pai, então
        -- repetir a chave curta é repetir a chave completa.
        UNION ALL
        SELECT 3, ordem_doc, 31, caminho || '.chave', 'repetido',
               printf('"%s" repete a chave de %s', obj ->> '$.chave', primeiro)
        FROM (
            SELECT ordem_doc, caminho, obj,
                   first_value(caminho) OVER irmaos AS primeiro,
                   row_number() OVER irmaos AS posicao
            FROM importacao_item
            WHERE json_type(obj, '$.chave') = 'text' AND chave IS NOT NULL
            WINDOW irmaos AS (PARTITION BY chave ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        -- questoes e valor_centesimos vêm juntos ou não vêm.
        UNION ALL
        SELECT 3, ordem_doc, 81, caminho || '.' || iif(tem_questoes, 'valor_centesimos', 'questoes'),
               'ausente',
               'campo obrigatório quando há ' || iif(tem_questoes, 'questoes', 'valor_centesimos')
        FROM (
            SELECT ordem_doc, caminho,
                   coalesce(json_type(obj, '$.questoes'), 'null') <> 'null' AS tem_questoes,
                   coalesce(json_type(obj, '$.valor_centesimos'), 'null') <> 'null' AS tem_valor
            FROM importacao_item
            WHERE obj IS NOT NULL AND nivel <= 8
        )
        WHERE tem_questoes <> tem_valor

        -- A prova não vem antes da publicação.
        UNION ALL
        SELECT 1, '', 81, 'edital.prova_em', 'regra',
               printf('a prova (%s) está antes da publicação do edital (%s)', prova, publicacao)
        FROM (SELECT j ->> '$.edital.prova_em' AS prova, j ->> '$.edital.publicado_em' AS publicacao
              FROM arquivo)
        WHERE typeof(prova) = 'text' AND typeof(publicacao) = 'text' AND prova < publicacao
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY secao, ordem_doc, passo, caminho
LIMIT 51;

-- 3. O que acontece com cada objeto, comparado com o que o banco tem antes de gravar (o edital e o
--    cargo pelos campos; cada item pela posição na árvore e pelos campos): novo, alterado, igual ou
--    apagado (um item do banco que o arquivo não traz mais). A gravação reescreve o cargo inteiro
--    de qualquer jeito; isto só diz o que mudou.
CREATE TEMP TABLE importacao_objeto AS
WITH
    arquivo (j, cargo) AS MATERIALIZED (
        SELECT j, (j ->> '$.edital.chave') || '/' || (j ->> '$.cargo.chave')
        FROM (SELECT jsonb(:json) AS j)
    )
SELECT 'edital' AS tipo, a.j ->> '$.edital.chave' AS chave,
       CASE WHEN e.chave IS NULL THEN 'novo'
            WHEN e.orgao = a.j ->> '$.edital.orgao' AND e.numero = a.j ->> '$.edital.numero'
                 AND e.banca = a.j ->> '$.edital.banca'
                 AND e.publicado_em = a.j ->> '$.edital.publicado_em'
                 AND e.prova_em = a.j ->> '$.edital.prova_em'
                 AND e.prova_confirmada = coalesce(a.j ->> '$.edital.prova_confirmada', 0)
                 AND e.fonte = a.j ->> '$.edital.fonte'
                 AND e.nota IS a.j ->> '$.edital.nota' THEN 'igual'
            ELSE 'alterado' END AS estado,
       '0' AS ordem
FROM arquivo AS a
LEFT JOIN edital AS e ON e.chave = a.j ->> '$.edital.chave'
UNION ALL
SELECT 'cargo', a.cargo,
       CASE WHEN c.chave IS NULL THEN 'novo'
            WHEN c.nome = a.j ->> '$.cargo.nome' AND c.requisito IS a.j ->> '$.cargo.requisito'
                 AND c.vagas IS a.j ->> '$.cargo.vagas'
                 AND c.carga_horaria IS a.j ->> '$.cargo.carga_horaria'
                 AND c.vencimento_centavos IS a.j ->> '$.cargo.vencimento_centavos'
                 AND c.nota_minima_centesimos IS a.j ->> '$.cargo.nota_minima_centesimos'
                 THEN 'igual'
            ELSE 'alterado' END,
       '1'
FROM arquivo AS a
LEFT JOIN cargo AS c ON c.chave = a.cargo
UNION ALL
SELECT 'item', n.chave,
       CASE WHEN i.chave IS NULL THEN 'novo'
            WHEN i.pai IS iif(n.nivel = 1, NULL, n.pai) AND i.ordem = n.ordem
                 AND i.nome = n.obj ->> '$.nome' AND i.nota IS n.obj ->> '$.nota'
                 AND i.icone IS n.obj ->> '$.icone' AND i.questoes IS n.obj ->> '$.questoes'
                 AND i.valor_centesimos IS n.obj ->> '$.valor_centesimos' THEN 'igual'
            ELSE 'alterado' END,
       '2' || n.ordem_doc
FROM importacao_item AS n
LEFT JOIN item AS i ON i.chave = n.chave AND i.cargo = n.cargo
UNION ALL
SELECT 'item', i.chave, 'apagado', '3' || i.chave
FROM item AS i
WHERE i.cargo = (SELECT cargo FROM arquivo)
  AND i.chave NOT IN (SELECT chave FROM importacao_item WHERE chave IS NOT NULL);

-- 4. O edital: criado ou atualizado (os outros cargos dele ficam como estão).
INSERT INTO edital (chave, orgao, numero, banca, publicado_em, prova_em, prova_confirmada, fonte,
                    nota)
SELECT j ->> '$.edital.chave', j ->> '$.edital.orgao', j ->> '$.edital.numero',
       j ->> '$.edital.banca', j ->> '$.edital.publicado_em', j ->> '$.edital.prova_em',
       coalesce(j ->> '$.edital.prova_confirmada', 0), j ->> '$.edital.fonte', j ->> '$.edital.nota'
FROM (SELECT jsonb(:json) AS j)
WHERE true
ON CONFLICT (chave) DO UPDATE
SET orgao = excluded.orgao, numero = excluded.numero, banca = excluded.banca,
    publicado_em = excluded.publicado_em, prova_em = excluded.prova_em,
    prova_confirmada = excluded.prova_confirmada, fonte = excluded.fonte,
    nota = excluded.nota;

-- 5. O cargo: apagado (os itens vão junto, em cascata) e recriado. Marcações e aberturas ficam:
--    são presas às chaves, não aos itens.
DELETE FROM cargo
WHERE chave = (SELECT (j ->> '$.edital.chave') || '/' || (j ->> '$.cargo.chave')
               FROM (SELECT jsonb(:json) AS j));

INSERT INTO cargo (chave, edital, nome, requisito, vagas, carga_horaria, vencimento_centavos,
                   nota_minima_centesimos)
SELECT (j ->> '$.edital.chave') || '/' || (j ->> '$.cargo.chave'), j ->> '$.edital.chave',
       j ->> '$.cargo.nome', j ->> '$.cargo.requisito', j ->> '$.cargo.vagas',
       j ->> '$.cargo.carga_horaria', j ->> '$.cargo.vencimento_centavos',
       j ->> '$.cargo.nota_minima_centesimos'
FROM (SELECT jsonb(:json) AS j);

-- 6. A árvore, pais antes dos filhos.
INSERT INTO item (chave, cargo, pai, ordem, nome, nota, icone, questoes, valor_centesimos)
SELECT i.chave, i.cargo, iif(i.nivel = 1, NULL, i.pai), i.ordem, i.obj ->> '$.nome',
       i.obj ->> '$.nota', i.obj ->> '$.icone', i.obj ->> '$.questoes',
       i.obj ->> '$.valor_centesimos'
FROM importacao_item AS i
ORDER BY i.ordem_doc;

-- 7. O cargo ativo: o primeiro cargo importado vira o ativo, e um cargo ativo que não aponta para
--    nenhum cargo (o banco mexido por fora) passa a ser o deste arquivo. Os outros ficam: trocar o
--    edital em estudo é db_set_active_cargo.
INSERT INTO configuracao (chave, valor)
SELECT 'cargo_ativo', (j ->> '$.edital.chave') || '/' || (j ->> '$.cargo.chave')
FROM (SELECT jsonb(:json) AS j)
WHERE true
ON CONFLICT (chave) DO UPDATE SET valor = excluded.valor
WHERE NOT EXISTS (SELECT 1 FROM cargo WHERE chave = configuracao.valor);

DROP TABLE temp.importacao_item;
