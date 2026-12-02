-- db_importar_questoes.sql — importação no formato "concurseiro-questoes"
-- (brain/API/conteudo/questoes.md): textos-base, questões, baterias, simulados e o que apagar.
--
-- db_import_questoes roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C: UTF-8 válido e JSON padrão, como o do edital) e
-- :agora à hora local da importação ("AAAA-MM-DD HH:MM:SS"). Só as validações (2 e 4) devolvem
-- linhas: as falhas (caminho, código, motivo), até 51 na ordem do arquivo
-- (brain/API/conteudo/README.md, "O que a importação devolve"); nesse caso nada mais roda e a
-- transação é desfeita. Os caminhos usam a notação do JSON, com índices a partir de 0:
-- questoes[3].alternativas[1].texto. No fim ficam temp.importacao_objeto (tipo, chave, estado,
-- ordem) e temp.importacao_resumo (tipo, estado, n): o C lê delas o resultado e o resumo e as apaga
-- antes do COMMIT.
--
-- shortcut: 5 mil questões (25 arquivos de 200) levam 3 s para validar num banco de 150 mil respostas
-- e 4,3 s num de um milhão (importar, ~0,9 s a mais), acima da meta de 1,5 s: a conferência da forma
-- (passo 2, ~40 ms por arquivo: cada objeto campo a campo contra `regra`, ~25 ramos sobre
-- importacao_no) e os gatilhos das ligações (questao_item e questao_ancestral, de 20 a 130 ms por
-- arquivo conforme o tamanho do banco); medir cada instrução e refazer o passo 2 numa passada por
-- objeto quando a importação em lote pesar no uso (docs/arquitetura.md, "Volume massivo").
--
-- Limites (repetidos em brain/API/conteudo/questoes.md): 50 textos-base, 200 questões, 50 baterias
-- e 20 simulados por arquivo; 8 itens do edital por questão, 5 alternativas, 100 questões por
-- bateria e 300 por simulado; chaves até 64; textos com o máximo de cada campo na tabela `regra`.

-- 1. Os objetos do arquivo, um por linha. ordem_doc ordena as falhas na ordem do arquivo: '' (formato
--    e versao), 'a' (lote), 't' (textos-base), 'q' (questões, as alternativas dentro de cada uma),
--    'b' (baterias), 's' (simulados), 'z' (apagar), nessa ordem (as falhas ordenam pela posição da
--    letra em 'atqbsz' e depois por ordem_doc). A descida para no limite de cada lista (quem passa
--    dele é acusado pelo tamanho da lista).
CREATE TEMP TABLE importacao_no AS
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    texto AS (
        SELECT 't' || printf('%03d', e.key) AS ordem_doc, 'textos_base[' || e.key || ']' AS caminho,
               e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
        FROM arquivo AS a, jsonb_each(a.j, '$.textos_base') AS e
        WHERE json_type(a.j, '$.textos_base') = 'array' AND e.key < 50
    ),
    questao AS (
        SELECT 'q' || printf('%03d', e.key) AS ordem_doc, 'questoes[' || e.key || ']' AS caminho,
               e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
        FROM arquivo AS a, jsonb_each(a.j, '$.questoes') AS e
        WHERE json_type(a.j, '$.questoes') = 'array' AND e.key < 200
    ),
    alternativa AS (
        SELECT q.ordem_doc || printf('.%d', e.key) AS ordem_doc, q.ordem_doc AS pai_doc,
               q.caminho || '.alternativas[' || e.key || ']' AS caminho, e.key AS ordem,
               e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj,
               q.obj ->> '$.chave' AS questao
        FROM questao AS q, jsonb_each(q.obj, '$.alternativas') AS e
        WHERE json_type(q.obj, '$.alternativas') = 'array' AND e.key < 5
    ),
    bateria AS (
        SELECT 'b' || printf('%03d', e.key) AS ordem_doc, 'baterias[' || e.key || ']' AS caminho,
               e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
        FROM arquivo AS a, jsonb_each(a.j, '$.baterias') AS e
        WHERE json_type(a.j, '$.baterias') = 'array' AND e.key < 50
    ),
    simulado AS (
        SELECT 's' || printf('%03d', e.key) AS ordem_doc, 'simulados[' || e.key || ']' AS caminho,
               e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
        FROM arquivo AS a, jsonb_each(a.j, '$.simulados') AS e
        WHERE json_type(a.j, '$.simulados') = 'array' AND e.key < 20
    ),
    -- As imagens de cada texto-base e de cada questão (migração 17): depois das alternativas.
    imagem AS (
        SELECT p.ordem_doc || printf('.i%02d', e.key) AS ordem_doc, p.ordem_doc AS pai_doc,
               p.caminho || '.imagens[' || e.key || ']' AS caminho, e.key AS ordem,
               e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj,
               p.obj ->> '$.chave' AS dono
        FROM (SELECT ordem_doc, caminho, obj FROM texto
              UNION ALL
              SELECT ordem_doc, caminho, obj FROM questao) AS p,
             jsonb_each(p.obj, '$.imagens') AS e
        WHERE json_type(p.obj, '$.imagens') = 'array' AND e.key < 10
    ),
    apagar AS (
        SELECT 'z' AS ordem_doc, 'apagar' AS caminho, 0 AS ordem, json_type(a.j, '$.apagar') AS tipo,
               iif(json_type(a.j, '$.apagar') = 'object', jsonb_extract(a.j, '$.apagar'), NULL) AS obj
        FROM arquivo AS a
        WHERE json_type(a.j, '$.apagar') IS NOT NULL
    )
SELECT 'texto' AS nivel, ordem_doc, '' AS pai_doc, caminho, ordem, tipo, obj,
       obj ->> '$.chave' AS chave, NULL AS questao
FROM texto
UNION ALL
SELECT 'questao', ordem_doc, '', caminho, ordem, tipo, obj, obj ->> '$.chave', NULL FROM questao
UNION ALL
SELECT 'alternativa', ordem_doc, pai_doc, caminho, ordem, tipo, obj, obj ->> '$.letra', questao
FROM alternativa
UNION ALL
SELECT 'imagem', ordem_doc, pai_doc, caminho, ordem, tipo, obj, obj ->> '$.nome', dono FROM imagem
UNION ALL
SELECT 'bateria', ordem_doc, '', caminho, ordem, tipo, obj, obj ->> '$.chave', NULL FROM bateria
UNION ALL
SELECT 'simulado', ordem_doc, '', caminho, ordem, tipo, obj, obj ->> '$.chave', NULL FROM simulado
UNION ALL
SELECT 'apagar', ordem_doc, '', caminho, ordem, tipo, obj, NULL, NULL FROM apagar;

-- 2. Validação da forma. Cada objeto (a raiz, o lote, cada texto-base, questão, alternativa, bateria,
--    simulado e o apagar) é conferido campo a campo contra a tabela `regra`; depois vêm as regras
--    entre campos. As falhas saem na ordem do arquivo; dentro de cada objeto, na ordem dos campos
--    da tabela, e as regras entre campos (passo 300 em diante) depois dos campos.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    -- controle: C0, DEL, C1 e os separadores de linha e parágrafo; controle_md: o mesmo sem a quebra
    -- de linha (LF) e a tabulação, que o markdown aceita. metade: metade de par UTF-16. espaco: os
    -- espaços do Unicode e o BOM, que não podem sobrar nas pontas (no markdown, a quebra e a
    -- tabulação também).
    padrao (controle, controle_md, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(1) || '-' || char(8) || char(11) || '-' || char(31) || char(127)
               || char(128) || '-' || char(159) || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    -- tipo: o que o valor precisa ser; minimo e maximo: faixa dos inteiros, tamanho máximo dos
    -- textos ou elementos das listas; valores: os aceitos de um enum, entre '|'.
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo, valores) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL, NULL),
               ('raiz', 'cargo', 3, 'cargo', 0, NULL, NULL, NULL),
               ('raiz', 'lote', 0, 'objeto', 1, NULL, NULL, NULL),
               ('raiz', 'textos_base', 0, 'lista', 0, 1, 50, NULL),
               ('raiz', 'questoes', 0, 'lista', 0, 1, 200, NULL),
               ('raiz', 'baterias', 0, 'lista', 0, 1, 50, NULL),
               ('raiz', 'simulados', 0, 'lista', 0, 1, 20, NULL),
               ('raiz', 'apagar', 0, 'objeto', 0, NULL, NULL, NULL),
               ('lote', 'chave', 10, 'chave', 1, NULL, 64, NULL),
               ('lote', 'autor', 20, 'autor', 1, NULL, NULL, NULL),
               ('lote', 'escrito_em', 30, 'data_hora', 1, NULL, NULL, NULL),
               ('lote', 'nota', 40, 'texto', 0, NULL, 2000, NULL),
               ('texto', 'chave', 10, 'chave', 1, NULL, 64, NULL),
               ('texto', 'titulo', 20, 'texto', 1, NULL, 120, NULL),
               ('texto', 'markdown', 30, 'markdown', 1, NULL, 20000, NULL),
               ('texto', 'imagens', 40, 'lista', 0, 0, 10, NULL),
               ('questao', 'chave', 10, 'chave', 1, NULL, 64, NULL),
               ('questao', 'formato', 20, 'enum', 1, NULL, NULL, '|multipla|certo_errado|'),
               ('questao', 'enunciado', 30, 'markdown', 1, NULL, 20000, NULL),
               ('questao', 'texto_base', 40, 'chave', 0, NULL, 64, NULL),
               ('questao', 'alternativas', 50, 'lista', 0, 0, 5, NULL),
               ('questao', 'gabarito', 60, 'enum', 1, NULL, NULL, '|A|B|C|D|E|certo|errado|'),
               ('questao', 'explicacao', 70, 'markdown', 1, NULL, 20000, NULL),
               ('questao', 'dificuldade', 80, 'enum', 1, NULL, NULL, '|facil|media|dificil|'),
               ('questao', 'itens', 90, 'lista', 1, 1, 8, NULL),
               ('questao', 'origem', 100, 'enum', 1, NULL, NULL, '|real|adaptada|gerada|usuario|'),
               ('questao', 'banca', 110, 'texto', 0, NULL, 80, NULL),
               ('questao', 'ano', 120, 'inteiro', 0, 1950, 2100, NULL),
               ('questao', 'orgao', 130, 'texto', 0, NULL, 120, NULL),
               ('questao', 'cargo', 140, 'texto', 0, NULL, 120, NULL),
               ('questao', 'prova', 150, 'texto', 0, NULL, 120, NULL),
               ('questao', 'numero', 160, 'inteiro', 0, 1, 1000, NULL),
               ('questao', 'fonte', 170, 'texto', 0, NULL, 300, NULL),
               ('questao', 'estado', 180, 'enum', 0, NULL, NULL,
                '|candidata|validada|suspensa|anulada|'),
               ('questao', 'validacao', 190, 'texto', 0, NULL, 300, NULL),
               ('questao', 'validada_em', 200, 'data', 0, NULL, NULL, NULL),
               ('questao', 'motivo_versao', 210, 'texto', 0, NULL, 300, NULL),
               ('questao', 'imagens', 215, 'lista', 0, 0, 10, NULL),
               ('imagem', 'nome', 10, 'nome_imagem', 1, NULL, NULL, NULL),
               ('imagem', 'arquivo', 20, 'caminho_imagem', 1, NULL, 200, NULL),
               ('alternativa', 'letra', 10, 'enum', 1, NULL, NULL, '|A|B|C|D|E|'),
               ('alternativa', 'texto', 20, 'markdown', 1, NULL, 4000, NULL),
               ('alternativa', 'explicacao', 30, 'markdown', 1, NULL, 4000, NULL),
               ('bateria', 'chave', 10, 'chave', 1, NULL, 64, NULL),
               ('bateria', 'titulo', 20, 'texto', 1, NULL, 120, NULL),
               ('bateria', 'objetivo', 30, 'texto', 0, NULL, 300, NULL),
               ('bateria', 'questoes', 40, 'lista', 0, 1, 100, NULL),
               ('bateria', 'discursivas', 45, 'lista', 0, 1, 10, NULL),
               ('simulado', 'chave', 10, 'chave', 1, NULL, 64, NULL),
               ('simulado', 'titulo', 20, 'texto', 1, NULL, 120, NULL),
               ('simulado', 'prevista_em', 30, 'data', 0, NULL, NULL, NULL),
               ('simulado', 'duracao_min', 40, 'inteiro', 1, 10, 600, NULL),
               ('simulado', 'questoes', 50, 'lista', 1, 1, 300, NULL),
               ('simulado', 'discursivas', 55, 'lista', 0, 1, 10, NULL),
               ('apagar', 'questoes', 10, 'lista', 0, 1, 100, NULL),
               ('apagar', 'baterias', 20, 'lista', 0, 1, 100, NULL),
               ('apagar', 'simulados', 30, 'lista', 0, 1, 100, NULL)
    ),
    -- Listas de textos dentro dos objetos: o nível do objeto, o nome, a falha de tamanho já é da
    -- regra; aqui o que cada elemento precisa ser (item do edital, chave) e o passo.
    lista (nivel, nome, passo, maximo, tipo_el) AS (
        VALUES ('questao', 'itens', 90, 8, 'item'),
               ('bateria', 'questoes', 40, 100, 'chave'),
               ('simulado', 'questoes', 50, 300, 'chave'),
               ('apagar', 'questoes', 10, 100, 'chave'),
               ('apagar', 'baterias', 20, 100, 'chave'),
               ('apagar', 'simulados', 30, 100, 'chave')
    ),
    -- obj é NULL quando o valor não é objeto. Os campos da raiz caem na seção do que guardam.
    objeto (ordem_doc, prefixo, tipo, obj) AS (
        SELECT '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT 'a', 'lote.', 'lote',
               iif(json_type(j, '$.lote') = 'object', jsonb_extract(j, '$.lote'), NULL)
        FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho || '.', nivel, obj FROM importacao_no
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz',
                   CASE c.key WHEN 'lote' THEN 'a' WHEN 'textos_base' THEN 't'
                              WHEN 'questoes' THEN 'q' WHEN 'baterias' THEN 'b'
                              WHEN 'simulados' THEN 's' WHEN 'apagar' THEN 'z' ELSE '' END,
                   o.ordem_doc),
               o.tipo, iif(c.type = 'array', json_array_length(c.value), NULL), c.key,
               o.prefixo || c.key, c.type, c.atom
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    elemento (ordem_doc, passo, sub, caminho, nivel, lista, tipo, valor, tipo_el) AS (
        SELECT n.ordem_doc, l.passo, e.key, n.caminho || '.' || l.nome || '[' || e.key || ']',
               n.nivel, l.nome, e.type, e.atom, l.tipo_el
        FROM importacao_no AS n
        JOIN lista AS l ON l.nivel = n.nivel
        JOIN jsonb_each(n.obj, '$.' || l.nome) AS e
        WHERE json_type(n.obj, '$.' || l.nome) = 'array' AND e.key < l.maximo
    ),
    -- As imagens, com o arquivo como a plataforma o leu (lido = 0: não está entre os lidos).
    figura AS (
        SELECT n.ordem_doc, n.caminho, n.pai_doc, n.ordem,
               iif(json_type(n.obj, '$.nome') = 'text', n.obj ->> '$.nome', NULL) AS nome,
               iif(json_type(n.obj, '$.arquivo') = 'text', n.obj ->> '$.arquivo', NULL) AS arquivo,
               a.caminho IS NOT NULL AS lido, a.problema, a.tipo, a.largura, a.altura,
               length(a.bytes) AS tamanho
        FROM importacao_no AS n
        LEFT JOIN importacao_arquivo AS a ON a.caminho = n.obj ->> '$.arquivo' AND a.imagem = 1
        WHERE n.nivel = 'imagem' AND n.obj IS NOT NULL
    ),
    -- As imagens que o markdown mostra: o do texto-base; o enunciado e a explicação da questão (as
    -- alternativas são texto corrido: imagem nelas não aparece, e é recusada).
    referencia (dono_doc, caminho, campo, alvo, linha) AS MATERIALIZED (
        SELECT n.ordem_doc, n.caminho || '.' || m.campo, m.campo, r.value ->> '$.alvo',
               r.value ->> '$.linha'
        FROM importacao_no AS n
        JOIN (SELECT 'texto' AS nivel, 'markdown' AS campo
              UNION ALL SELECT 'questao', 'enunciado'
              UNION ALL SELECT 'questao', 'explicacao'
              UNION ALL SELECT 'alternativa', 'texto'
              UNION ALL SELECT 'alternativa', 'explicacao') AS m ON m.nivel = n.nivel
        JOIN json_each(markdown_imagens(n.obj ->> ('$.' || m.campo))) AS r
        WHERE n.obj IS NOT NULL AND json_type(n.obj, '$.' || m.campo) = 'text'
    ),
    falha (ordem_doc, passo, sub, caminho, codigo, motivo) AS (
        SELECT '', 0, 0, '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        -- O cargo do arquivo (brain/API/banco-de-dados.md, "O cargo e o escopo"): o de "cargo" é um
        -- cargo importado; sem "cargo", o cargo em uso, que precisa existir (o do edital em estudo,
        -- ou o das chaves que o arquivo cita).
        UNION ALL
        SELECT '', 3, 0, 'cargo', 'referencia',
               printf('"%s" não é um cargo de edital importado (importe o edital antes)',
                      j ->> '$.cargo')
        FROM arquivo
        WHERE json_type(j, '$.cargo') = 'text'
          AND NOT EXISTS (SELECT 1 FROM cargo WHERE chave = j ->> '$.cargo')
          AND (j ->> '$.cargo') GLOB '[a-z0-9]*/[a-z0-9]*' AND (j ->> '$.cargo') NOT GLOB '*/*/*'
          AND (j ->> '$.cargo') NOT GLOB '*[^a-z0-9/-]*' AND instr((j ->> '$.cargo'), char(0)) = 0
          AND length((j ->> '$.cargo')) <= 129

        UNION ALL
        SELECT '', 3, 0, '', 'referencia',
               'não há edital em estudo: importe um edital antes, ou diga em "cargo" de qual cargo é este arquivo'
        FROM arquivo
        WHERE json_type(j) = 'object' AND coalesce(json_type(j, '$.cargo'), 'null') = 'null'
          AND NOT EXISTS (SELECT 1 FROM v_escopo AS e JOIN cargo AS c ON c.chave = e.cargo)

        UNION ALL
        SELECT ordem_doc, 0, 0, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM importacao_no
        WHERE tipo <> 'object'

        -- Imagens: nome sem repetir no dono; o arquivo lido, sem problema, do tipo que o nome diz,
        -- até 4096 px de lado; somadas, até 8 MiB por texto-base ou questão.
        UNION ALL
        SELECT ordem_doc, 11, 0, caminho || '.nome', 'repetido',
               printf('"%s" repete o nome de %s', nome, primeiro)
        FROM (
            SELECT ordem_doc, caminho, nome, first_value(caminho) OVER mesmo AS primeiro,
                   row_number() OVER mesmo AS posicao
            FROM figura
            WHERE nome IS NOT NULL
            WINDOW mesmo AS (PARTITION BY pai_doc, nome ORDER BY ordem)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT ordem_doc, 21, 0, caminho || '.arquivo', 'arquivo_citado',
               printf('"%s": %s', arquivo,
                      coalesce(problema,
                               'o arquivo não foi lido (quem importa lê os arquivos que o JSON cita)'))
        FROM figura
        WHERE arquivo IS NOT NULL AND arquivo_problema(arquivo, 1) IS NULL
          AND (NOT lido OR problema IS NOT NULL)

        UNION ALL
        SELECT ordem_doc, 22, 0, caminho || '.arquivo', 'arquivo_citado',
               printf('"%s" é uma imagem %s, e o nome "%s" diz outro tipo (use %s)', arquivo,
                      upper(tipo), nome, iif(tipo = 'png', '.png', '.jpg ou .jpeg'))
        FROM figura
        WHERE lido AND problema IS NULL AND nome IS NOT NULL
          AND (tipo = 'png') <> (nome GLOB '*.png')

        UNION ALL
        SELECT ordem_doc, 23, 0, caminho || '.arquivo', 'arquivo_citado',
               printf('"%s": a imagem tem %d × %d px (máximo 4096 em cada lado)', arquivo, largura,
                      altura)
        FROM figura
        WHERE lido AND problema IS NULL AND (largura > 4096 OR altura > 4096)

        UNION ALL
        SELECT pai_doc, 216, 0,
               substr(min(caminho), 1, instr(min(caminho), '.imagens[') - 1) || '.imagens',
               'arquivo_citado',
               printf('as imagens somam %s MiB (máximo 8 MiB)',
                      replace(printf('%.1f', sum(tamanho) / 1048576.0), '.', ','))
        FROM figura
        WHERE lido AND problema IS NULL
        GROUP BY pai_doc
        HAVING sum(tamanho) > 8388608

        -- O markdown mostra só as imagens que vieram, e cada imagem que veio aparece nele.
        UNION ALL
        SELECT r.dono_doc || '.r', 217, r.linha, r.caminho,
               iif(r.dono_doc GLOB '*.[0-9]', 'regra', 'referencia'),
               iif(r.dono_doc GLOB '*.[0-9]',
                   printf('a imagem "%s" (linha %d) está numa alternativa: as alternativas não mostram imagens (ponha-a no enunciado)',
                          substr(r.alvo, 1, 80), r.linha),
                   printf('a imagem "%s" (linha %d) não veio em "imagens": %s',
                          substr(r.alvo, 1, 80), r.linha,
                          iif(r.dono_doc GLOB 't*',
                              'o texto-base mostra só as imagens que vêm com ele',
                              'a questão mostra só as imagens que vêm com ela')))
        FROM referencia AS r
        WHERE r.dono_doc GLOB '*.[0-9]'
           OR NOT EXISTS (SELECT 1 FROM figura AS f WHERE f.pai_doc = r.dono_doc AND f.nome = r.alvo)

        UNION ALL
        SELECT f.ordem_doc, 12, 0, f.caminho || '.nome', 'regra',
               printf('"%s" não aparece %s (mostre-a com ![legenda](%s))', f.nome,
                      iif(f.pai_doc GLOB 't*', 'no markdown', 'no enunciado nem na explicação'),
                      f.nome)
        FROM figura AS f
        WHERE f.nome IS NOT NULL
          AND NOT EXISTS (SELECT 1 FROM referencia AS r
                          WHERE r.dono_doc = f.pai_doc AND r.alvo = f.nome)

        UNION ALL
        SELECT ordem_doc, 5, 0, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz',
                   CASE r.campo WHEN 'lote' THEN 'a' ELSE '' END, o.ordem_doc),
               r.passo, 0, o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        -- Um arquivo que não traz nada.
        UNION ALL
        SELECT '', 9, 0, '', 'vazio',
               'o arquivo não traz nada: use textos_base, questoes, baterias, simulados ou apagar'
        FROM arquivo
        WHERE json_type(j) = 'object'
          AND NOT EXISTS (SELECT 1 FROM jsonb_each(j) AS e
                          WHERE e.key IN ('textos_base', 'questoes', 'baterias', 'simulados', 'apagar')
                            AND e.type <> 'null')

        -- Campos desconhecidos; tipo, formato e faixa dos conhecidos (null num campo opcional é o
        -- mesmo que ausente). Cada falha é o par [código, motivo].
        UNION ALL
        SELECT ordem_doc, passo, 0, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 6) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-questoes' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-questoes"'))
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
                                WHEN c.elementos = 0 AND r.minimo >= 1 THEN
                                    json_array('vazio', 'a lista está vazia')
                                WHEN c.elementos < r.minimo THEN
                                    json_array('tamanho',
                                               printf('a lista tem %d elementos (mínimo %d)',
                                                      c.elementos, r.minimo))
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
                       WHEN r.tipo = 'caminho_imagem' THEN
                           CASE WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('o caminho tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                                WHEN arquivo_problema(c.valor, 1) IS NOT NULL THEN
                                    json_array('valor', arquivo_problema(c.valor, 1))
                           END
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
                                          printf('"%s%s" não é um nome de imagem válido (use a-z, 0-9 e hífen, até 64, e .png, .jpg ou .jpeg no fim: "grafico-1.png")',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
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
                                               'o texto tem espaço ou quebra de linha sobrando no início ou no fim')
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
                                               printf('"%s" vem depois da importação (%s): escrito_em é quando você leu o banco para escrever o arquivo',
                                                      c.valor, :agora))
                           END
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

        -- Os elementos das listas de texto: item do edital (existe), chave (forma), sem repetir.
        UNION ALL
        SELECT ordem_doc, passo, sub, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT ordem_doc, passo, sub, caminho,
                   CASE
                       WHEN tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN tipo_el = 'item' THEN
                           CASE WHEN NOT EXISTS (SELECT 1 FROM item WHERE chave = valor) THEN
                                    json_array('referencia',
                                               printf('"%s%s" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)',
                                                      substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', '')))
                                WHEN NOT (valor > (SELECT cargo FROM v_escopo) || '/'
                                          AND valor < (SELECT cargo FROM v_escopo) || '0') THEN
                                    json_array('edital',
                                               printf('o item "%s%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                                                      substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', ''),
                                                      (SELECT cargo FROM v_escopo)))
                           END
                       WHEN instr(valor, char(0)) > 0 OR valor NOT GLOB '[a-z0-9]*'
                            OR valor GLOB '*[^a-z0-9-]*' OR valor GLOB '*-' OR valor GLOB '*--*'
                            OR length(valor) > 64 THEN
                           json_array('valor',
                                      printf('"%s%s" não é uma chave válida (use a-z, 0-9 e hífen, até 64)',
                                             substr(valor, 1, 40), iif(length(valor) > 40, '…', '')))
                   END AS par
            FROM elemento
        )
        WHERE par IS NOT NULL

        UNION ALL
        SELECT ordem_doc, passo + 1, sub, caminho, 'repetido',
               printf('"%s" repete %s', valor, primeiro)
        FROM (
            SELECT ordem_doc, passo, sub, caminho, valor,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM elemento
            WHERE tipo = 'text'
            WINDOW mesmo AS (PARTITION BY ordem_doc, lista, valor ORDER BY sub)
        )
        WHERE posicao > 1

        -- Chave repetida no arquivo, por tipo de objeto (a falha fica na segunda).
        UNION ALL
        SELECT ordem_doc, 11, 0, caminho || '.chave', 'repetido',
               printf('"%s" repete a chave de %s', chave, primeiro)
        FROM (
            SELECT nivel, ordem_doc, caminho, chave,
                   first_value(caminho) OVER mesma AS primeiro, row_number() OVER mesma AS posicao
            FROM importacao_no
            WHERE nivel IN ('texto', 'questao', 'bateria', 'simulado') AND typeof(chave) = 'text'
            WINDOW mesma AS (PARTITION BY nivel, chave ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        -- As discursivas de uma bateria ou de um simulado (migração 42): objetos com a chave de uma
        -- discursiva e o valor em pontos (até 1000, duas casas), sem repetir; a bateria leva
        -- questões, discursivas ou as duas.
        UNION ALL
        SELECT n.ordem_doc, 360, 0, n.caminho, 'ausente',
               'a bateria precisa de questoes, de discursivas ou das duas'
        FROM importacao_no AS n
        WHERE n.nivel = 'bateria' AND n.obj IS NOT NULL
          AND coalesce(json_type(n.obj, '$.questoes'), 'null') = 'null'
          AND coalesce(json_type(n.obj, '$.discursivas'), 'null') = 'null'

        UNION ALL
        SELECT n.ordem_doc, 361, e.key,
               n.caminho || '.discursivas[' || e.key || ']' || coalesce(f.campo, ''), f.codigo,
               f.motivo
        FROM importacao_no AS n
        JOIN jsonb_each(n.obj, '$.discursivas') AS e
        JOIN (SELECT 1 AS ordem, '' AS campo, 'tipo' AS codigo,
                     'precisa ser um objeto ({ "chave": ..., "valor": ... })' AS motivo
              UNION ALL SELECT 2, '.chave', 'ausente', 'campo obrigatório ausente'
              UNION ALL SELECT 3, '.chave', 'tipo', 'precisa ser a chave de uma discursiva (texto)'
              UNION ALL SELECT 4, '.valor', 'ausente',
                               'campo obrigatório ausente (quanto a discursiva vale na nota, em pontos)'
              UNION ALL SELECT 5, '.valor', 'tipo', 'precisa ser um número de 0.01 a 1000'
              UNION ALL SELECT 6, '.valor', 'regra', 'tem mais de duas casas decimais') AS f
          ON CASE f.ordem
                 WHEN 1 THEN e.type <> 'object'
                 WHEN 2 THEN e.type = 'object'
                             AND coalesce(json_type(iif(e.type = 'object', e.value, NULL), '$.chave'), 'null') = 'null'
                 WHEN 3 THEN e.type = 'object' AND json_type(iif(e.type = 'object', e.value, NULL), '$.chave') IS NOT NULL
                             AND json_type(iif(e.type = 'object', e.value, NULL), '$.chave') NOT IN ('text', 'null')
                 WHEN 4 THEN e.type = 'object'
                             AND coalesce(json_type(iif(e.type = 'object', e.value, NULL), '$.valor'), 'null') = 'null'
                 WHEN 5 THEN e.type = 'object' AND json_type(iif(e.type = 'object', e.value, NULL), '$.valor') IS NOT NULL
                             AND json_type(iif(e.type = 'object', e.value, NULL), '$.valor') <> 'null'
                             AND (json_type(iif(e.type = 'object', e.value, NULL), '$.valor') NOT IN ('integer', 'real')
                                  OR (iif(e.type = 'object', e.value, NULL) ->> '$.valor') <= 0
                                  OR (iif(e.type = 'object', e.value, NULL) ->> '$.valor') > 1000)
                 ELSE e.type = 'object' AND json_type(iif(e.type = 'object', e.value, NULL), '$.valor') IN ('integer', 'real')
                      AND (iif(e.type = 'object', e.value, NULL) ->> '$.valor') > 0 AND (iif(e.type = 'object', e.value, NULL) ->> '$.valor') <= 1000
                      AND abs((iif(e.type = 'object', e.value, NULL) ->> '$.valor') * 100
                              - round((iif(e.type = 'object', e.value, NULL) ->> '$.valor') * 100)) > 1e-6
             END
        WHERE n.nivel IN ('bateria', 'simulado') AND json_type(n.obj, '$.discursivas') = 'array'
          AND e.key < 10

        UNION ALL
        SELECT ordem_doc, 362, sub, caminho || '.chave', 'repetido',
               printf('"%s" repete %s', chave, primeiro)
        FROM (
            SELECT n.ordem_doc, e.key AS sub,
                   n.caminho || '.discursivas[' || e.key || ']' AS caminho,
                   e.value ->> '$.chave' AS chave,
                   first_value(n.caminho || '.discursivas[' || e.key || ']') OVER mesma AS primeiro,
                   row_number() OVER mesma AS posicao
            FROM importacao_no AS n
            JOIN jsonb_each(n.obj, '$.discursivas') AS e
            WHERE n.nivel IN ('bateria', 'simulado') AND json_type(n.obj, '$.discursivas') = 'array'
              AND e.key < 10 AND e.type = 'object' AND json_type(e.value, '$.chave') = 'text'
            WINDOW mesma AS (PARTITION BY n.ordem_doc, e.value ->> '$.chave' ORDER BY e.key)
        )
        WHERE posicao > 1

        -- Questão: as alternativas combinam com o formato. Múltipla escolha, 2 a 5 alternativas;
        -- certo/errado, nenhuma (o enunciado é a afirmação).
        UNION ALL
        SELECT n.ordem_doc, 300, 0, n.caminho || '.alternativas', 'regra',
               printf('uma questão "multipla" precisa de 2 a 5 alternativas (tem %d)',
                      coalesce(json_array_length(n.obj, '$.alternativas'), 0))
        FROM importacao_no AS n
        WHERE n.nivel = 'questao' AND n.obj ->> '$.formato' = 'multipla'
          AND coalesce(json_array_length(n.obj, '$.alternativas'), 0) NOT BETWEEN 2 AND 5

        UNION ALL
        SELECT n.ordem_doc, 300, 0, n.caminho || '.alternativas', 'regra',
               'uma questão "certo_errado" não leva alternativas (o enunciado é a afirmação; o gabarito é "certo" ou "errado")'
        FROM importacao_no AS n
        WHERE n.nivel = 'questao' AND n.obj ->> '$.formato' = 'certo_errado'
          AND coalesce(json_array_length(n.obj, '$.alternativas'), 0) > 0

        -- As letras vão de A a E, na ordem, sem lacuna.
        UNION ALL
        SELECT a.ordem_doc, 300, 0, a.caminho || '.letra', 'regra',
               printf('precisa ser "%s" (as alternativas vão de A a E, em ordem, sem lacuna)',
                      char(65 + a.ordem))
        FROM importacao_no AS a
        WHERE a.nivel = 'alternativa' AND a.obj ->> '$.letra' IN ('A', 'B', 'C', 'D', 'E')
          AND a.obj ->> '$.letra' <> char(65 + a.ordem)

        -- O gabarito é uma das alternativas (ou certo/errado).
        UNION ALL
        SELECT n.ordem_doc, 310, 0, n.caminho || '.gabarito', 'regra',
               CASE WHEN n.obj ->> '$.formato' = 'multipla' THEN
                        printf('o gabarito "%s" não é uma das alternativas (A a %s)',
                               n.obj ->> '$.gabarito',
                               char(64 + json_array_length(n.obj, '$.alternativas')))
                    ELSE 'o gabarito de uma questão "certo_errado" é "certo" ou "errado"'
               END
        FROM importacao_no AS n
        WHERE n.nivel = 'questao' AND n.obj ->> '$.gabarito' IN ('A', 'B', 'C', 'D', 'E', 'certo', 'errado')
          AND ((n.obj ->> '$.formato' = 'multipla'
                AND (n.obj ->> '$.gabarito' IN ('certo', 'errado')
                     OR unicode(n.obj ->> '$.gabarito') - 64
                        > coalesce(json_array_length(n.obj, '$.alternativas'), 0)))
               OR (n.obj ->> '$.formato' = 'certo_errado'
                   AND n.obj ->> '$.gabarito' NOT IN ('certo', 'errado')))

        -- Origem honesta (especificação, 11.4 e 11.13): a real identifica a prova; a gerada nunca
        -- leva banca, ano, órgão, cargo, prova, número nem fonte; a adaptada diz de onde veio.
        UNION ALL
        SELECT n.ordem_doc, 320, f.ordem, n.caminho || '.' || f.campo, 'ausente',
               'campo obrigatório ausente numa questão "real" (banca, ano e orgao identificam a prova)'
        FROM importacao_no AS n
        JOIN (SELECT 'banca' AS campo, 1 AS ordem UNION ALL SELECT 'ano', 2 UNION ALL SELECT 'orgao', 3) AS f
        WHERE n.nivel = 'questao' AND n.obj ->> '$.origem' = 'real'
          AND coalesce(json_type(n.obj, '$.' || f.campo), 'null') = 'null'

        UNION ALL
        SELECT n.ordem_doc, 330, f.ordem, n.caminho || '.' || f.campo, 'regra',
               printf('uma questão "gerada" não leva %s: isso é de prova real, e é proibido inventar (cite a base normativa na explicação)',
                      f.campo)
        FROM importacao_no AS n
        JOIN (SELECT 'banca' AS campo, 1 AS ordem UNION ALL SELECT 'ano', 2 UNION ALL SELECT 'orgao', 3
              UNION ALL SELECT 'cargo', 4 UNION ALL SELECT 'prova', 5 UNION ALL SELECT 'numero', 6
              UNION ALL SELECT 'fonte', 7) AS f
        WHERE n.nivel = 'questao' AND n.obj ->> '$.origem' = 'gerada'
          AND coalesce(json_type(n.obj, '$.' || f.campo), 'null') <> 'null'

        UNION ALL
        SELECT n.ordem_doc, 340, 0, n.caminho || '.fonte', 'ausente',
               'campo obrigatório ausente numa questão "adaptada" (diga de que prova ou texto ela foi adaptada)'
        FROM importacao_no AS n
        WHERE n.nivel = 'questao' AND n.obj ->> '$.origem' = 'adaptada'
          AND coalesce(json_type(n.obj, '$.fonte'), 'null') = 'null'

        -- Uma questão validada diz como e quando foi conferida (especificação, 11.5 e 11.6).
        UNION ALL
        SELECT n.ordem_doc, 350, f.ordem, n.caminho || '.' || f.campo, 'ausente',
               'campo obrigatório ausente numa questão "validada" (como e quando ela foi conferida)'
        FROM importacao_no AS n
        JOIN (SELECT 'validacao' AS campo, 1 AS ordem UNION ALL SELECT 'validada_em', 2) AS f
        WHERE n.nivel = 'questao' AND n.obj ->> '$.estado' = 'validada'
          AND coalesce(json_type(n.obj, '$.' || f.campo), 'null') = 'null'

        UNION ALL
        SELECT n.ordem_doc, 351, 0, n.caminho || '.validada_em', 'regra',
               printf('"%s" vem depois da importação (%s)', n.obj ->> '$.validada_em',
                      date(:agora))
        FROM importacao_no AS n
        WHERE n.nivel = 'questao' AND json_type(n.obj, '$.validada_em') = 'text'
          AND date(n.obj ->> '$.validada_em') IS n.obj ->> '$.validada_em'
          AND n.obj ->> '$.validada_em' > date(:agora)
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY instr('atqbsz', substr(ordem_doc, 1, 1)), ordem_doc, passo, sub, caminho
LIMIT 51;

-- 3. O arquivo já em linhas (válido daqui em diante) e o que acontece com cada objeto:
--      novo      a chave não existe;
--      recriado  a chave é de um objeto excluído (a lápide sai, o conteúdo é o do arquivo);
--      alterado  existe e o conteúdo é diferente (a questão ganha uma versão);
--      meta      (só questão) o conteúdo é igual e o estado ou a validação mudou (sem versão nova);
--      igual     nada muda, nem o autor;
--      apagado   está em "apagar" e existe vivo;
--      ausente   está em "apagar" e não existe (ou já foi excluído): nada muda.
-- As imagens do arquivo (migração 17): dono 't' (texto-base) ou 'q' (questão), com os bytes lidos.
CREATE TEMP TABLE importacao_imagem AS
SELECT substr(n.pai_doc, 1, 1) AS dono_tipo, n.questao AS dono, n.ordem, n.obj ->> '$.nome' AS nome,
       a.tipo, a.largura, a.altura, a.bytes
FROM importacao_no AS n
JOIN importacao_arquivo AS a ON a.caminho = n.obj ->> '$.arquivo' AND a.imagem = 1
WHERE n.nivel = 'imagem';

CREATE TEMP TABLE importacao_texto AS
SELECT n.chave, n.caminho, n.ordem_doc, n.obj ->> '$.titulo' AS titulo,
       n.obj ->> '$.markdown' AS markdown,
       CASE WHEN t.chave IS NULL THEN 'novo'
            WHEN t.titulo = n.obj ->> '$.titulo' AND t.markdown = n.obj ->> '$.markdown'
                 AND NOT EXISTS (SELECT nome, tipo, bytes FROM importacao_imagem
                                 WHERE dono_tipo = 't' AND dono = n.chave
                                 EXCEPT
                                 SELECT nome, tipo, bytes FROM texto_base_imagem
                                 WHERE texto_base = n.chave)
                 AND NOT EXISTS (SELECT nome FROM texto_base_imagem WHERE texto_base = n.chave
                                 EXCEPT
                                 SELECT nome FROM importacao_imagem
                                 WHERE dono_tipo = 't' AND dono = n.chave) THEN 'igual'
            ELSE 'alterado' END AS estado
FROM importacao_no AS n
LEFT JOIN texto_base AS t ON t.chave = n.chave
WHERE n.nivel = 'texto';

CREATE TEMP TABLE importacao_alt AS
SELECT a.questao, a.obj ->> '$.letra' AS letra, a.obj ->> '$.texto' AS texto,
       a.obj ->> '$.explicacao' AS explicacao, a.ordem
FROM importacao_no AS a
WHERE a.nivel = 'alternativa';

CREATE TEMP TABLE importacao_qitem AS
SELECT n.chave AS questao, e.value AS item, e.key AS ordem, e.key = 0 AS principal
FROM importacao_no AS n, jsonb_each(n.obj, '$.itens') AS e
WHERE n.nivel = 'questao';

-- O conteúdo de cada questão lê as alternativas e os itens dela: pelo índice, sem varrer o arquivo
-- inteiro a cada questão.
CREATE INDEX temp.importacao_alt_questao ON importacao_alt (questao);
CREATE INDEX temp.importacao_qitem_questao ON importacao_qitem (questao);

-- conteudo: o conteúdo da questão na forma canônica (a que questao_versao.conteudo guarda): o que a
-- importação compara, e o que vale para a versão. estado, validacao e validada_em ficam fora (mudam
-- sem versão nova).
CREATE TEMP TABLE importacao_questao AS
SELECT n.chave, n.caminho, n.ordem_doc, n.obj ->> '$.formato' AS formato,
       n.obj ->> '$.enunciado' AS enunciado, n.obj ->> '$.texto_base' AS texto_base,
       n.obj ->> '$.gabarito' AS gabarito, n.obj ->> '$.explicacao' AS explicacao,
       n.obj ->> '$.dificuldade' AS dificuldade, n.obj ->> '$.origem' AS origem,
       n.obj ->> '$.banca' AS banca, n.obj ->> '$.ano' AS ano, n.obj ->> '$.orgao' AS orgao,
       n.obj ->> '$.cargo' AS cargo, n.obj ->> '$.prova' AS prova, n.obj ->> '$.numero' AS numero,
       n.obj ->> '$.fonte' AS fonte, coalesce(n.obj ->> '$.estado', 'candidata') AS estado,
       n.obj ->> '$.validacao' AS validacao, n.obj ->> '$.validada_em' AS validada_em,
       n.obj ->> '$.motivo_versao' AS motivo,
       (SELECT i.item FROM importacao_qitem AS i WHERE i.questao = n.chave AND i.principal)
           AS principal,
       json_object('formato', n.obj ->> '$.formato', 'enunciado', n.obj ->> '$.enunciado',
                   'texto_base', n.obj ->> '$.texto_base', 'gabarito', n.obj ->> '$.gabarito',
                   'explicacao', n.obj ->> '$.explicacao', 'dificuldade', n.obj ->> '$.dificuldade',
                   'origem', n.obj ->> '$.origem', 'banca', n.obj ->> '$.banca',
                   'ano', n.obj ->> '$.ano', 'orgao', n.obj ->> '$.orgao',
                   'cargo', n.obj ->> '$.cargo', 'prova', n.obj ->> '$.prova',
                   'numero', n.obj ->> '$.numero', 'fonte', n.obj ->> '$.fonte',
                   'alternativas',
                   json((SELECT json_group_array(json_object('letra', a.letra, 'texto', a.texto,
                                                             'explicacao', a.explicacao)
                                                 ORDER BY a.ordem)
                         FROM importacao_alt AS a WHERE a.questao = n.chave)),
                   'itens',
                   json((SELECT json_group_array(i.item ORDER BY i.ordem)
                         FROM importacao_qitem AS i WHERE i.questao = n.chave))) AS conteudo
FROM importacao_no AS n
WHERE n.nivel = 'questao';

-- Os nomes das imagens entram no conteúdo só quando há (a questão sem imagem fica como antes).
UPDATE importacao_questao
SET conteudo = json_set(conteudo, '$.imagens',
                        json((SELECT json_group_array(nome ORDER BY ordem) FROM importacao_imagem
                              WHERE dono_tipo = 'q' AND dono = importacao_questao.chave)))
WHERE EXISTS (SELECT 1 FROM importacao_imagem
              WHERE dono_tipo = 'q' AND dono = importacao_questao.chave);

CREATE TEMP TABLE importacao_questao_estado AS
SELECT n.chave, n.caminho, n.ordem_doc,
       CASE WHEN q.chave IS NULL THEN 'novo'
            WHEN q.excluido_em IS NOT NULL THEN 'recriado'
            WHEN v.conteudo IS NOT n.conteudo
                 OR EXISTS (SELECT nome, tipo, bytes FROM importacao_imagem
                            WHERE dono_tipo = 'q' AND dono = n.chave
                            EXCEPT
                            SELECT nome, tipo, bytes FROM questao_imagem WHERE questao = n.chave)
                 THEN 'alterado'
            WHEN q.estado IS n.estado AND q.validacao IS n.validacao
                 AND q.validada_em IS n.validada_em THEN 'igual'
            ELSE 'meta'
       END AS estado
FROM importacao_questao AS n
LEFT JOIN questao AS q ON q.chave = n.chave
LEFT JOIN questao_versao AS v ON v.questao = q.chave AND v.versao = q.versao;

CREATE TEMP TABLE importacao_bq AS
SELECT n.chave AS bateria, e.value AS questao, e.key + 1 AS ordem,
       n.caminho || '.questoes[' || e.key || ']' AS caminho, n.ordem_doc
FROM importacao_no AS n, jsonb_each(n.obj, '$.questoes') AS e
WHERE n.nivel = 'bateria';

-- As discursivas das baterias e dos simulados do arquivo (migração 42): a ordem e o valor em
-- centésimos. lista: "chave:valor" na ordem, para comparar com o banco.
CREATE TEMP TABLE importacao_bd AS
SELECT n.nivel, n.chave AS dono, e.value ->> '$.chave' AS discursiva, e.key + 1 AS ordem,
       CAST(round((e.value ->> '$.valor') * 100) AS INTEGER) AS valor,
       n.caminho || '.discursivas[' || e.key || ']' AS caminho, n.ordem_doc
FROM importacao_no AS n, jsonb_each(n.obj, '$.discursivas') AS e
WHERE n.nivel IN ('bateria', 'simulado');

CREATE TEMP TABLE importacao_bateria AS
SELECT n.chave, n.caminho, n.ordem_doc, n.obj ->> '$.titulo' AS titulo,
       n.obj ->> '$.objetivo' AS objetivo,
       coalesce((SELECT group_concat(q.questao, ',' ORDER BY q.ordem) FROM importacao_bq AS q
                 WHERE q.bateria = n.chave), '')
       || '|' || coalesce((SELECT group_concat(d.discursiva || ':' || d.valor, ',' ORDER BY d.ordem)
                           FROM importacao_bd AS d
                           WHERE d.nivel = 'bateria' AND d.dono = n.chave), '') AS lista,
       CASE WHEN b.chave IS NULL THEN 'novo'
            WHEN b.excluido_em IS NOT NULL THEN 'recriado'
            WHEN b.titulo = n.obj ->> '$.titulo' AND b.objetivo IS n.obj ->> '$.objetivo'
                 AND coalesce((SELECT group_concat(x.questao, ',' ORDER BY x.ordem)
                               FROM bateria_questao AS x WHERE x.bateria = b.chave), '')
                     || '|' || coalesce((SELECT group_concat(x.discursiva || ':' || x.valor_centesimos,
                                                             ',' ORDER BY x.ordem)
                                         FROM bateria_discursiva AS x WHERE x.bateria = b.chave), '')
                     IS coalesce((SELECT group_concat(q.questao, ',' ORDER BY q.ordem)
                                  FROM importacao_bq AS q WHERE q.bateria = n.chave), '')
                        || '|' || coalesce((SELECT group_concat(d.discursiva || ':' || d.valor,
                                                                ',' ORDER BY d.ordem)
                                            FROM importacao_bd AS d
                                            WHERE d.nivel = 'bateria' AND d.dono = n.chave), '')
                 THEN 'igual'
            ELSE 'alterado' END AS estado
FROM importacao_no AS n
LEFT JOIN bateria AS b ON b.chave = n.chave
WHERE n.nivel = 'bateria';

-- A matéria (do cargo do arquivo) do item principal de cada questão citada por um simulado, e o valor da
-- questão dela. A questão do arquivo vale pelo arquivo; as outras, pelo banco.
CREATE TEMP TABLE importacao_sq AS
SELECT s.chave AS simulado, e.value AS questao, e.key + 1 AS ordem,
       s.caminho || '.questoes[' || e.key || ']' AS caminho, s.ordem_doc,
       m.chave AS materia, m.valor_centesimos AS valor, m.questoes AS previstas
FROM importacao_no AS s
JOIN jsonb_each(s.obj, '$.questoes') AS e
LEFT JOIN (
    SELECT chave AS questao, principal AS item FROM importacao_questao
    UNION ALL
    SELECT p.questao, p.item FROM questao_item AS p
    WHERE p.principal AND p.questao NOT IN (SELECT chave FROM importacao_questao)
) AS p ON p.questao = e.value
LEFT JOIN item AS m
       ON m.pai IS NULL AND m.cargo = (SELECT cargo FROM v_escopo)
      AND (p.item = m.chave OR (p.item > m.chave || '/' AND p.item < m.chave || '0'))
WHERE s.nivel = 'simulado';

CREATE TEMP TABLE importacao_simulado AS
SELECT n.chave, n.caminho, n.ordem_doc, n.obj ->> '$.titulo' AS titulo,
       n.obj ->> '$.prevista_em' AS prevista_em, n.obj ->> '$.duracao_min' AS duracao_min,
       CASE WHEN s.chave IS NULL THEN 'novo'
            WHEN s.excluido_em IS NOT NULL THEN 'recriado'
            WHEN s.titulo = n.obj ->> '$.titulo' AND s.prevista_em IS n.obj ->> '$.prevista_em'
                 AND s.duracao_min = n.obj ->> '$.duracao_min'
                 AND (SELECT group_concat(x.questao, ',' ORDER BY x.ordem) FROM simulado_questao AS x
                      WHERE x.simulado = s.chave)
                     = (SELECT group_concat(q.questao, ',' ORDER BY q.ordem) FROM importacao_sq AS q
                        WHERE q.simulado = n.chave)
                 AND coalesce((SELECT group_concat(x.discursiva || ':' || x.valor_centesimos,
                                                   ',' ORDER BY x.ordem)
                               FROM simulado_discursiva AS x WHERE x.simulado = s.chave), '')
                     = coalesce((SELECT group_concat(d.discursiva || ':' || d.valor, ',' ORDER BY d.ordem)
                                 FROM importacao_bd AS d
                                 WHERE d.nivel = 'simulado' AND d.dono = n.chave), '')
                 THEN 'igual'
            ELSE 'alterado' END AS estado
FROM importacao_no AS n
LEFT JOIN simulado AS s ON s.chave = n.chave
WHERE n.nivel = 'simulado';

-- O que apagar: tipo ('questao', 'bateria' ou 'simulado'), a chave e se existe vivo.
CREATE TEMP TABLE importacao_apagar AS
SELECT t.tipo, e.value AS chave, n.caminho || '.' || t.lista || '[' || e.key || ']' AS caminho,
       printf('z%d.%03d', t.ordem, e.key) AS ordem_doc,
       CASE t.tipo
           WHEN 'questao' THEN EXISTS (SELECT 1 FROM questao WHERE chave = e.value AND excluido_em IS NULL)
           WHEN 'bateria' THEN EXISTS (SELECT 1 FROM bateria WHERE chave = e.value AND excluido_em IS NULL)
           ELSE EXISTS (SELECT 1 FROM simulado WHERE chave = e.value AND excluido_em IS NULL)
       END AS vivo
FROM importacao_no AS n
JOIN (SELECT 'questao' AS tipo, 'questoes' AS lista, 1 AS ordem
      UNION ALL SELECT 'bateria', 'baterias', 2 UNION ALL SELECT 'simulado', 'simulados', 3) AS t
JOIN jsonb_each(n.obj, '$.' || t.lista) AS e
WHERE n.nivel = 'apagar' AND json_type(n.obj, '$.' || t.lista) = 'array';

-- 4. Validação contra o banco e entre as partes do arquivo:
--    - o texto-base citado existe (no arquivo ou no banco);
--    - bateria e simulado só levam questões validadas (as do arquivo valem pelo estado do arquivo; as
--      outras, pelo banco), vivas e que o arquivo não apaga;
--    - o simulado é do cargo ativo, as questões dele são de matérias com questões no edital, e não
--      passam do que o edital prevê por matéria;
--    - um arquivo velho não desfaz o trabalho de outro: a questão, a bateria ou o simulado que mudou
--      depois que o arquivo foi escrito (lote.escrito_em) não é mudado, apagado nem recriado por ele;
--    - o progresso nunca fica sem sentido: uma questão com tentativas que muda o gabarito ou o
--      formato diz por quê (motivo_versao); o texto-base de uma questão respondida, o conjunto de
--      uma bateria com tentativas e o de um simulado com sessões não mudam; uma questão que está
--      numa bateria ou num simulado vivo não é apagada.
WITH
    lote (escrito_em) AS (SELECT jsonb(:json) ->> '$.lote.escrito_em'),
    -- A questão como o arquivo a deixa: estado, existência. Vale a do arquivo, senão a do banco; do
    -- banco, só as que as baterias e os simulados do arquivo citam, os únicos usos (pela chave): sem
    -- o filtro, cada arquivo percorria todas as questões do banco (1,6 s em 25 arquivos de 200
    -- questões no volume massivo, de 100 mil).
    final_questao (chave, estado, viva) AS (
        SELECT chave, estado, 1 FROM importacao_questao
        UNION ALL
        SELECT q.chave, q.estado, q.excluido_em IS NULL FROM questao AS q
        WHERE q.chave IN (SELECT questao FROM importacao_bq UNION SELECT questao FROM importacao_sq)
          AND q.chave NOT IN (SELECT chave FROM importacao_questao)
    ),
    apagada (chave) AS (SELECT chave FROM importacao_apagar WHERE tipo = 'questao'),
    muda AS (
        SELECT e.*, q.alterado_em, q.excluido_em, q.lote AS q_lote, q.excluido_lote
        FROM importacao_questao_estado AS e
        JOIN questao AS q ON q.chave = e.chave
        WHERE e.estado IN ('alterado', 'meta', 'recriado')
    ),
    -- A bateria e o simulado que o arquivo muda, recria ou apaga, como estão no banco (com as
    -- palavras de cada um para as mensagens).
    muda_conjunto (ordem_doc, caminho, chave, estado, nome, excluido, art, pron, visao, alterado_em,
                   excluido_em, lote, excluido_lote) AS (
        SELECT t.ordem_doc, t.caminho, t.chave, t.estado, 'a bateria', 'excluída', 'a', 'ela',
               'v_bateria', x.alterado_em, x.excluido_em, x.lote, x.excluido_lote
        FROM (SELECT ordem_doc, caminho, chave, estado FROM importacao_bateria
              WHERE estado IN ('alterado', 'recriado')
              UNION ALL
              SELECT ordem_doc, caminho, chave, 'apagado' FROM importacao_apagar
              WHERE tipo = 'bateria' AND vivo) AS t
        JOIN bateria_todos AS x ON x.chave = t.chave
        UNION ALL
        SELECT t.ordem_doc, t.caminho, t.chave, t.estado, 'o simulado', 'excluído', 'o', 'ele',
               'v_simulado', x.alterado_em, x.excluido_em, x.lote, x.excluido_lote
        FROM (SELECT ordem_doc, caminho, chave, estado FROM importacao_simulado
              WHERE estado IN ('alterado', 'recriado')
              UNION ALL
              SELECT ordem_doc, caminho, chave, 'apagado' FROM importacao_apagar
              WHERE tipo = 'simulado' AND vivo) AS t
        JOIN simulado_todos AS x ON x.chave = t.chave
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        -- Uma chave vale no banco inteiro, e o dono dela é um cargo: o arquivo não traz para o cargo
        -- dele a questão (pelo item principal), a bateria ou o simulado de outro, nem os apaga.
        SELECT n.ordem_doc, 0, n.caminho || '.chave', 'edital',
               printf('%s "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                      CASE n.nivel WHEN 'questao' THEN 'a questão' WHEN 'bateria' THEN 'a bateria'
                                   ELSE 'o simulado' END,
                      n.chave, (SELECT cargo FROM v_escopo))
        FROM importacao_no AS n
        WHERE (n.nivel = 'questao'
               AND EXISTS (SELECT 1 FROM questao_item AS p
                           WHERE p.questao = n.chave AND p.principal
                             AND NOT (p.item > (SELECT cargo FROM v_escopo) || '/'
                                      AND p.item < (SELECT cargo FROM v_escopo) || '0')))
           OR (n.nivel = 'bateria'
               AND EXISTS (SELECT 1 FROM bateria_todos
                           WHERE chave = n.chave AND cargo IS NOT (SELECT cargo FROM v_escopo)))
           OR (n.nivel = 'simulado'
               AND EXISTS (SELECT 1 FROM simulado_todos
                           WHERE chave = n.chave AND cargo IS NOT (SELECT cargo FROM v_escopo)))

        UNION ALL
        SELECT a.ordem_doc, 0, a.caminho, 'edital',
               printf('%s "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                      CASE a.tipo WHEN 'questao' THEN 'a questão' WHEN 'bateria' THEN 'a bateria'
                                  ELSE 'o simulado' END,
                      a.chave, (SELECT cargo FROM v_escopo))
        FROM importacao_apagar AS a
        WHERE (a.tipo = 'questao'
               AND EXISTS (SELECT 1 FROM questao_item AS p
                           WHERE p.questao = a.chave AND p.principal
                             AND NOT (p.item > (SELECT cargo FROM v_escopo) || '/'
                                      AND p.item < (SELECT cargo FROM v_escopo) || '0')))
           OR (a.tipo = 'bateria'
               AND EXISTS (SELECT 1 FROM bateria_todos
                           WHERE chave = a.chave AND excluido_em IS NULL
                             AND cargo IS NOT (SELECT cargo FROM v_escopo)))
           OR (a.tipo = 'simulado'
               AND EXISTS (SELECT 1 FROM simulado_todos
                           WHERE chave = a.chave AND excluido_em IS NULL
                             AND cargo IS NOT (SELECT cargo FROM v_escopo)))

        UNION ALL
        SELECT q.ordem_doc, 0, q.caminho || '.texto_base', 'referencia',
               printf('o texto-base "%s" não existe (nem neste arquivo, em textos_base, nem no banco)',
                      q.texto_base)
        FROM importacao_questao AS q
        WHERE q.texto_base IS NOT NULL
          AND q.texto_base NOT IN (SELECT chave FROM importacao_texto)
          AND q.texto_base NOT IN (SELECT chave FROM texto_base)

        UNION ALL
        SELECT b.ordem_doc, 1, b.caminho,
               iif(f.chave IS NULL OR NOT f.viva, 'referencia', 'regra'),
               CASE WHEN f.chave IS NULL OR NOT f.viva THEN
                        printf('a questão "%s" não existe (nem neste arquivo nem no banco); a bateria só leva questões que existem',
                               b.questao)
                    WHEN b.questao IN (SELECT chave FROM apagada) THEN
                        printf('a questão "%s" é apagada neste mesmo arquivo; tire-a da bateria',
                               b.questao)
                    ELSE printf('a questão "%s" está "%s": a bateria só leva questões validadas',
                                b.questao, f.estado)
               END
        FROM importacao_bq AS b
        LEFT JOIN final_questao AS f ON f.chave = b.questao
        WHERE f.chave IS NULL OR NOT f.viva OR f.estado <> 'validada'
           OR b.questao IN (SELECT chave FROM apagada)

        UNION ALL
        SELECT s.ordem_doc, 1, s.caminho,
               iif(f.chave IS NULL OR NOT f.viva, 'referencia', 'regra'),
               CASE WHEN f.chave IS NULL OR NOT f.viva THEN
                        printf('a questão "%s" não existe (nem neste arquivo nem no banco); o simulado só leva questões que existem',
                               s.questao)
                    WHEN s.questao IN (SELECT chave FROM apagada) THEN
                        printf('a questão "%s" é apagada neste mesmo arquivo; tire-a do simulado',
                               s.questao)
                    ELSE printf('a questão "%s" está "%s": o simulado só leva questões validadas',
                                s.questao, f.estado)
               END
        FROM importacao_sq AS s
        LEFT JOIN final_questao AS f ON f.chave = s.questao
        WHERE f.chave IS NULL OR NOT f.viva OR f.estado <> 'validada'
           OR s.questao IN (SELECT chave FROM apagada)

        -- A discursiva de uma bateria ou de um simulado já está no banco (as discursivas vêm por
        -- outro arquivo: importe-as antes), viva, validada e do cargo em uso.
        UNION ALL
        SELECT d.ordem_doc, 1, d.caminho || '.chave',
               iif(x.chave IS NULL, 'referencia', 'regra'),
               CASE WHEN x.chave IS NULL THEN
                        printf('a discursiva "%s" não existe no banco (importe as discursivas antes: %s só leva discursivas que já estão no banco, do edital deste arquivo)',
                               d.discursiva, iif(d.nivel = 'bateria', 'a bateria', 'o simulado'))
                    ELSE printf('a discursiva "%s" está "%s": %s só leva discursivas validadas',
                                d.discursiva, x.estado,
                                iif(d.nivel = 'bateria', 'a bateria', 'o simulado'))
               END
        FROM importacao_bd AS d
        LEFT JOIN v_discursiva AS x ON x.chave = d.discursiva
        WHERE x.chave IS NULL OR x.estado <> 'validada'

        UNION ALL
        SELECT s.ordem_doc, 2, s.caminho, 'referencia',
               iif((SELECT cargo FROM v_escopo) IS NULL,
                   'não há cargo ativo: importe o edital antes de um simulado (as regras da prova vêm dele)',
                   printf('a questão "%s" não é de nenhuma matéria do cargo deste arquivo (o item principal dela não está no edital dele)',
                          s.questao))
        FROM importacao_sq AS s
        WHERE s.materia IS NULL
          AND EXISTS (SELECT 1 FROM final_questao AS f
                      WHERE f.chave = s.questao AND f.viva AND f.estado = 'validada')

        UNION ALL
        SELECT s.ordem_doc, 3, s.caminho, 'regra',
               printf('a matéria "%s" não tem questões no edital (item.questoes): o simulado só leva questões de matérias com número de questões e valor',
                      s.materia)
        FROM importacao_sq AS s
        WHERE s.materia IS NOT NULL AND s.previstas IS NULL

        UNION ALL
        SELECT s.ordem_doc, 4, s.caminho, 'regra',
               printf('o simulado passa do que o edital prevê em "%s": %d questões (o edital tem %d)',
                      s.materia, c.n, s.previstas)
        FROM importacao_sq AS s
        JOIN (SELECT simulado, materia, count(*) AS n, min(ordem) AS primeira
              FROM importacao_sq WHERE materia IS NOT NULL GROUP BY simulado, materia) AS c
          ON c.simulado = s.simulado AND c.materia = s.materia AND c.primeira = s.ordem
        WHERE s.previstas IS NOT NULL AND c.n > s.previstas

        -- Arquivo velho: a questão mudou ou foi excluída depois que o arquivo foi escrito.
        UNION ALL
        SELECT m.ordem_doc, 10, m.caminho, 'conflito',
               printf('a questão "%s" foi excluída depois que este arquivo foi escrito (%s): %s em %s; '
                      || 'tire-a do arquivo, ou leia o banco de novo (v_questao) se ela deve voltar',
                      m.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT printf('%s a apagou com "%s"', l.autor, l.chave)
                                FROM ia_lote AS l WHERE l.id = m.excluido_lote),
                               'ela foi excluída'),
                      m.excluido_em)
        FROM muda AS m
        WHERE m.excluido_em IS NOT NULL AND m.excluido_em > (SELECT escrito_em FROM lote)

        UNION ALL
        SELECT m.ordem_doc, 10, m.caminho, 'conflito',
               printf('a questão "%s" mudou depois que este arquivo foi escrito (%s): %s importou "%s" em %s; '
                      || 'leia a questão de novo (v_questao) e refaça o arquivo',
                      m.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT l.autor FROM ia_lote AS l WHERE l.id = m.q_lote), 'o dono'),
                      coalesce((SELECT l.chave FROM ia_lote AS l WHERE l.id = m.q_lote), '?'),
                      m.alterado_em)
        FROM muda AS m
        WHERE m.alterado_em > (SELECT escrito_em FROM lote)
          AND (m.excluido_em IS NULL OR m.excluido_em <= (SELECT escrito_em FROM lote))

        UNION ALL
        SELECT a.ordem_doc, 10, a.caminho, 'conflito',
               printf('a questão "%s" mudou depois que este arquivo foi escrito (%s): %s importou "%s" em %s; '
                      || 'leia a questão de novo (v_questao) e refaça o arquivo',
                      a.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT l.autor FROM ia_lote AS l WHERE l.id = q.lote), 'o dono'),
                      coalesce((SELECT l.chave FROM ia_lote AS l WHERE l.id = q.lote), '?'),
                      q.alterado_em)
        FROM importacao_apagar AS a
        JOIN questao AS q ON q.chave = a.chave
        WHERE a.tipo = 'questao' AND a.vivo AND q.alterado_em > (SELECT escrito_em FROM lote)

        -- O mesmo para a bateria e o simulado.
        UNION ALL
        SELECT m.ordem_doc, 10, m.caminho, 'conflito',
               printf('%s "%s" foi %s depois que este arquivo foi escrito (%s): %s em %s; '
                      || 'tire-%s do arquivo, ou leia o banco de novo (%s) se %s deve voltar',
                      m.nome, m.chave, m.excluido, (SELECT escrito_em FROM lote),
                      coalesce((SELECT printf('%s %s apagou com "%s"', l.autor, m.art, l.chave)
                                FROM ia_lote AS l WHERE l.id = m.excluido_lote),
                               printf('%s foi %s', m.pron, m.excluido)),
                      m.excluido_em, m.art, m.visao, m.pron)
        FROM muda_conjunto AS m
        WHERE m.excluido_em IS NOT NULL AND m.excluido_em > (SELECT escrito_em FROM lote)

        UNION ALL
        SELECT m.ordem_doc, 10, m.caminho, 'conflito',
               printf('%s "%s" mudou depois que este arquivo foi escrito (%s): %s importou "%s" em %s; '
                      || 'leia %s de novo (%s) e refaça o arquivo',
                      m.nome, m.chave, (SELECT escrito_em FROM lote),
                      coalesce((SELECT l.autor FROM ia_lote AS l WHERE l.id = m.lote), 'o dono'),
                      coalesce((SELECT l.chave FROM ia_lote AS l WHERE l.id = m.lote), '?'),
                      m.alterado_em, m.nome, m.visao)
        FROM muda_conjunto AS m
        WHERE m.alterado_em > (SELECT escrito_em FROM lote)
          AND (m.excluido_em IS NULL OR m.excluido_em <= (SELECT escrito_em FROM lote))

        -- Gabarito ou formato de questão respondida: explique a versão nova.
        UNION ALL
        SELECT q.ordem_doc, 20, q.caminho || '.motivo_versao', 'ausente',
               printf('a questão "%s" tem %d %s e o %s mudou (era "%s"): explique em motivo_versao '
                      || 'por que (a versão antiga fica no histórico e as tentativas dela mantêm a correção que valeu)',
                      q.chave, t.n, iif(t.n = 1, 'tentativa', 'tentativas'),
                      iif(o.formato <> q.formato, 'formato', 'gabarito'),
                      iif(o.formato <> q.formato, o.formato, o.gabarito))
        FROM importacao_questao AS q
        JOIN questao AS o ON o.chave = q.chave AND o.excluido_em IS NULL
        -- As tentativas contadas de cada questão (resumo_questao, migração 26): sem agrupar todas
        -- as respostas do banco a cada arquivo.
        JOIN (SELECT questao, tentativas AS n FROM resumo_questao) AS t ON t.questao = q.chave
        WHERE (o.gabarito <> q.gabarito OR o.formato <> q.formato) AND q.motivo IS NULL

        -- O texto-base de uma questão respondida não muda.
        UNION ALL
        SELECT x.ordem_doc, 21, x.caminho || '.markdown', 'protegido',
               printf('o texto-base "%s" é citado por questões com tentativas (%s) e não muda; crie outro texto-base com outra chave',
                      x.chave,
                      (SELECT group_concat(chave, ', ') FROM (
                           SELECT DISTINCT q.chave FROM questao AS q
                           JOIN tentativa AS t ON t.questao = q.chave
                           WHERE q.texto_base = x.chave ORDER BY q.chave LIMIT 3)))
        FROM importacao_texto AS x
        WHERE x.estado = 'alterado'
          AND EXISTS (SELECT 1 FROM questao AS q JOIN tentativa AS t ON t.questao = q.chave
                      WHERE q.texto_base = x.chave)

        -- O conjunto de uma bateria com tentativas e o de um simulado com sessões não mudam, nem
        -- recriados (apagados e importados de novo com a mesma chave): a história é da chave.
        UNION ALL
        SELECT b.ordem_doc, 22, b.caminho || '.questoes', 'protegido',
               printf('a bateria "%s" já tem tentativas e as questões dela não mudam; crie outra bateria com outra chave',
                      b.chave)
        FROM importacao_bateria AS b
        JOIN bateria AS o ON o.chave = b.chave
        WHERE b.estado IN ('alterado', 'recriado')
          AND coalesce((SELECT group_concat(x.questao, ',' ORDER BY x.ordem)
                        FROM bateria_questao AS x WHERE x.bateria = b.chave), '')
              || '|' || coalesce((SELECT group_concat(x.discursiva || ':' || x.valor_centesimos,
                                                      ',' ORDER BY x.ordem)
                                  FROM bateria_discursiva AS x WHERE x.bateria = b.chave), '')
              IS NOT b.lista
          AND EXISTS (SELECT 1 FROM tentativa WHERE bateria = b.chave)

        UNION ALL
        SELECT s.ordem_doc, 22, s.caminho || '.questoes', 'protegido',
               printf('o simulado "%s" já tem sessões e as questões e a duração dele não mudam; crie outro simulado com outra chave',
                      s.chave)
        FROM importacao_simulado AS s
        JOIN simulado AS o ON o.chave = s.chave
        WHERE s.estado IN ('alterado', 'recriado')
          AND EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = s.chave)
          AND ((SELECT group_concat(x.questao, ',' ORDER BY x.ordem) FROM simulado_questao AS x
                WHERE x.simulado = s.chave)
               IS NOT (SELECT group_concat(q.questao, ',' ORDER BY q.ordem) FROM importacao_sq AS q
                       WHERE q.simulado = s.chave)
               OR coalesce((SELECT group_concat(x.discursiva || ':' || x.valor_centesimos,
                                                ',' ORDER BY x.ordem)
                            FROM simulado_discursiva AS x WHERE x.simulado = s.chave), '')
                  <> coalesce((SELECT group_concat(d.discursiva || ':' || d.valor, ',' ORDER BY d.ordem)
                               FROM importacao_bd AS d
                               WHERE d.nivel = 'simulado' AND d.dono = s.chave), '')
               OR o.duracao_min <> s.duracao_min)

        -- Uma questão que está numa bateria ou num simulado vivo não é apagada.
        UNION ALL
        SELECT 'z', 30, a.caminho, 'protegido',
               printf('a questão "%s" está %s "%s": tire-a de lá (ou apague %s no mesmo arquivo)',
                      a.chave, u.onde, u.chave, u.quem)
        FROM importacao_apagar AS a
        JOIN (SELECT 'na bateria' AS onde, 'a bateria' AS quem, bq.questao, b.chave
              FROM bateria_questao AS bq JOIN bateria AS b ON b.chave = bq.bateria
              WHERE b.excluido_em IS NULL
                AND b.chave NOT IN (SELECT chave FROM importacao_apagar WHERE tipo = 'bateria')
              UNION ALL
              SELECT 'no simulado', 'o simulado', sq.questao, s.chave
              FROM simulado_questao AS sq JOIN simulado AS s ON s.chave = sq.simulado
              WHERE s.excluido_em IS NULL
                AND s.chave NOT IN (SELECT chave FROM importacao_apagar WHERE tipo = 'simulado')) AS u
          ON u.questao = a.chave
        WHERE a.tipo = 'questao' AND a.vivo

        -- Uma chave não está ao mesmo tempo no arquivo e em apagar.
        UNION ALL
        SELECT 'z', 31, a.caminho, 'regra', printf('"%s" também está no arquivo: ou se grava, ou se apaga', a.chave)
        FROM importacao_apagar AS a
        WHERE (a.tipo = 'questao' AND a.chave IN (SELECT chave FROM importacao_questao))
           OR (a.tipo = 'bateria' AND a.chave IN (SELECT chave FROM importacao_bateria))
           OR (a.tipo = 'simulado' AND a.chave IN (SELECT chave FROM importacao_simulado))
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY instr('atqbsz', substr(ordem_doc, 1, 1)), ordem_doc, passo, caminho, motivo
LIMIT 51;

-- 5. Gravação. A importação entra no histórico se mudou algo.
INSERT INTO ia_lote (formato, chave, autor, escrito_em, importado_em, nota)
SELECT 'questoes', j ->> '$.lote.chave', j ->> '$.lote.autor', j ->> '$.lote.escrito_em', :agora,
       j ->> '$.lote.nota'
FROM (SELECT jsonb(:json) AS j)
WHERE EXISTS (SELECT 1 FROM importacao_texto WHERE estado <> 'igual')
   OR EXISTS (SELECT 1 FROM importacao_questao_estado WHERE estado <> 'igual')
   OR EXISTS (SELECT 1 FROM importacao_bateria WHERE estado <> 'igual')
   OR EXISTS (SELECT 1 FROM importacao_simulado WHERE estado <> 'igual')
   OR EXISTS (SELECT 1 FROM importacao_apagar WHERE vivo);

-- Textos-base: o conteúdo do arquivo. criado_em fica o da primeira criação.
INSERT INTO texto_base (chave, titulo, markdown, autor, lote, criado_em, alterado_em)
SELECT x.chave, x.titulo, x.markdown, jsonb(:json) ->> '$.lote.autor',
       (SELECT max(id) FROM ia_lote), :agora, :agora
FROM importacao_texto AS x
WHERE x.estado <> 'igual'
ON CONFLICT (chave) DO UPDATE SET
    titulo = excluded.titulo, markdown = excluded.markdown, autor = excluded.autor,
    lote = excluded.lote, alterado_em = excluded.alterado_em;

DELETE FROM texto_base_imagem
WHERE texto_base IN (SELECT chave FROM importacao_texto WHERE estado <> 'igual');
INSERT INTO texto_base_imagem (texto_base, nome, tipo, largura, altura, bytes)
SELECT i.dono, i.nome, i.tipo, i.largura, i.altura, i.bytes
FROM importacao_imagem AS i
JOIN importacao_texto AS x ON x.chave = i.dono AND x.estado <> 'igual'
WHERE i.dono_tipo = 't';

-- Questões novas e recriadas (a recriada continua a numeração das versões), alteradas (versão
-- nova) e as que só mudaram de estado.
INSERT INTO questao (chave, formato, enunciado, texto_base, gabarito, explicacao, dificuldade, origem,
                     banca, ano, orgao, cargo, prova, numero, fonte, estado, validacao, validada_em,
                     versao, autor, lote, criado_em, alterado_em)
SELECT q.chave, q.formato, q.enunciado, q.texto_base, q.gabarito, q.explicacao, q.dificuldade,
       q.origem, q.banca, q.ano, q.orgao, q.cargo, q.prova, q.numero, q.fonte, q.estado,
       q.validacao, q.validada_em, 1, jsonb(:json) ->> '$.lote.autor', (SELECT max(id) FROM ia_lote),
       :agora, :agora
FROM importacao_questao AS q
JOIN importacao_questao_estado AS e ON e.chave = q.chave
WHERE e.estado = 'novo';

UPDATE questao
SET formato = q.formato, enunciado = q.enunciado, texto_base = q.texto_base, gabarito = q.gabarito,
    explicacao = q.explicacao, dificuldade = q.dificuldade, origem = q.origem, banca = q.banca,
    ano = q.ano, orgao = q.orgao, cargo = q.cargo, prova = q.prova, numero = q.numero,
    fonte = q.fonte, estado = q.estado, validacao = q.validacao, validada_em = q.validada_em,
    versao = questao.versao + 1, autor = jsonb(:json) ->> '$.lote.autor',
    lote = (SELECT max(id) FROM ia_lote), alterado_em = :agora, excluido_em = NULL,
    excluido_lote = NULL
FROM importacao_questao AS q
JOIN importacao_questao_estado AS e ON e.chave = q.chave
WHERE questao.chave = q.chave AND e.estado IN ('alterado', 'recriado');

UPDATE questao
SET estado = q.estado, validacao = q.validacao, validada_em = q.validada_em,
    autor = jsonb(:json) ->> '$.lote.autor', lote = (SELECT max(id) FROM ia_lote),
    alterado_em = :agora
FROM importacao_questao AS q
JOIN importacao_questao_estado AS e ON e.chave = q.chave
WHERE questao.chave = q.chave AND e.estado = 'meta';

-- As alternativas e os itens das questões que mudaram de conteúdo, e a versão.
DELETE FROM alternativa
WHERE questao IN (SELECT chave FROM importacao_questao_estado
                  WHERE estado IN ('novo', 'recriado', 'alterado'));
DELETE FROM questao_item
WHERE questao IN (SELECT chave FROM importacao_questao_estado
                  WHERE estado IN ('novo', 'recriado', 'alterado'));

INSERT INTO alternativa (questao, letra, texto, explicacao)
SELECT a.questao, a.letra, a.texto, a.explicacao
FROM importacao_alt AS a
JOIN importacao_questao_estado AS e ON e.chave = a.questao
WHERE e.estado IN ('novo', 'recriado', 'alterado');

DELETE FROM questao_imagem
WHERE questao IN (SELECT chave FROM importacao_questao_estado
                  WHERE estado IN ('novo', 'recriado', 'alterado'));
INSERT INTO questao_imagem (questao, nome, tipo, largura, altura, bytes)
SELECT i.dono, i.nome, i.tipo, i.largura, i.altura, i.bytes
FROM importacao_imagem AS i
JOIN importacao_questao_estado AS e ON e.chave = i.dono
WHERE i.dono_tipo = 'q' AND e.estado IN ('novo', 'recriado', 'alterado');

INSERT INTO questao_item (questao, item, ordem, principal)
SELECT i.questao, i.item, i.ordem, i.principal
FROM importacao_qitem AS i
JOIN importacao_questao_estado AS e ON e.chave = i.questao
WHERE e.estado IN ('novo', 'recriado', 'alterado');

INSERT INTO questao_versao (questao, versao, formato, gabarito, conteudo, motivo, autor, lote,
                            alterado_em)
SELECT q.chave, q.versao, q.formato, q.gabarito, n.conteudo, n.motivo, q.autor, q.lote, q.alterado_em
FROM importacao_questao AS n
JOIN importacao_questao_estado AS e ON e.chave = n.chave
JOIN questao AS q ON q.chave = n.chave
WHERE e.estado IN ('novo', 'recriado', 'alterado');

-- Baterias e simulados: o conteúdo do arquivo.
-- No cargo do arquivo (o cargo em uso durante a importação: db_import_scope_begin).
INSERT INTO bateria_todos (chave, cargo, titulo, objetivo, autor, lote, criado_em, alterado_em)
SELECT b.chave, (SELECT cargo FROM v_escopo), b.titulo, b.objetivo, jsonb(:json) ->> '$.lote.autor',
       (SELECT max(id) FROM ia_lote), :agora, :agora
FROM importacao_bateria AS b
WHERE b.estado <> 'igual'
ON CONFLICT (chave) DO UPDATE SET
    titulo = excluded.titulo, objetivo = excluded.objetivo, autor = excluded.autor,
    lote = excluded.lote, alterado_em = excluded.alterado_em, excluido_em = NULL,
    excluido_lote = NULL;

DELETE FROM bateria_questao
WHERE bateria IN (SELECT chave FROM importacao_bateria WHERE estado <> 'igual');

INSERT INTO bateria_questao (bateria, questao, ordem)
SELECT q.bateria, q.questao, q.ordem
FROM importacao_bq AS q
JOIN importacao_bateria AS b ON b.chave = q.bateria
WHERE b.estado <> 'igual';

DELETE FROM bateria_discursiva
WHERE bateria IN (SELECT chave FROM importacao_bateria WHERE estado <> 'igual');

INSERT INTO bateria_discursiva (bateria, discursiva, ordem, valor_centesimos)
SELECT d.dono, d.discursiva, d.ordem, d.valor
FROM importacao_bd AS d
JOIN importacao_bateria AS b ON b.chave = d.dono
WHERE d.nivel = 'bateria' AND b.estado <> 'igual';

INSERT INTO simulado_todos (chave, titulo, cargo, prevista_em, duracao_min, minimo_centesimos,
                            autor, lote, criado_em, alterado_em)
SELECT s.chave, s.titulo, (SELECT cargo FROM v_escopo), s.prevista_em, s.duracao_min,
       (SELECT nota_minima_centesimos FROM cargo WHERE chave = (SELECT cargo FROM v_escopo)),
       jsonb(:json) ->> '$.lote.autor', (SELECT max(id) FROM ia_lote), :agora, :agora
FROM importacao_simulado AS s
WHERE s.estado <> 'igual'
ON CONFLICT (chave) DO UPDATE SET
    titulo = excluded.titulo, cargo = excluded.cargo, prevista_em = excluded.prevista_em,
    duracao_min = excluded.duracao_min, minimo_centesimos = excluded.minimo_centesimos,
    autor = excluded.autor, lote = excluded.lote, alterado_em = excluded.alterado_em,
    excluido_em = NULL, excluido_lote = NULL;

-- As questões de um simulado com sessões não se refazem: a proteção já garante que são as mesmas,
-- e refazer tomaria a matéria e o valor do edital de agora, mudando os pesos da prova já feita.
DELETE FROM simulado_questao
WHERE simulado IN (SELECT chave FROM importacao_simulado AS s
                   WHERE s.estado <> 'igual'
                     AND NOT EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = s.chave));

INSERT INTO simulado_questao (simulado, questao, ordem, materia, valor_centesimos)
SELECT q.simulado, q.questao, q.ordem, q.materia, q.valor
FROM importacao_sq AS q
JOIN importacao_simulado AS s ON s.chave = q.simulado
WHERE s.estado <> 'igual'
  AND NOT EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = s.chave);

DELETE FROM simulado_discursiva
WHERE simulado IN (SELECT chave FROM importacao_simulado AS s
                   WHERE s.estado <> 'igual'
                     AND NOT EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = s.chave));

INSERT INTO simulado_discursiva (simulado, discursiva, ordem, valor_centesimos)
SELECT d.dono, d.discursiva, d.ordem, d.valor
FROM importacao_bd AS d
JOIN importacao_simulado AS s ON s.chave = d.dono
WHERE d.nivel = 'simulado' AND s.estado <> 'igual'
  AND NOT EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = s.chave);

-- Apagados: a lápide, com o lote que apagou. O conteúdo e as tentativas ficam guardados.
UPDATE questao SET excluido_em = :agora, excluido_lote = (SELECT max(id) FROM ia_lote)
WHERE chave IN (SELECT chave FROM importacao_apagar WHERE tipo = 'questao' AND vivo);
UPDATE bateria_todos SET excluido_em = :agora, excluido_lote = (SELECT max(id) FROM ia_lote)
WHERE chave IN (SELECT chave FROM importacao_apagar WHERE tipo = 'bateria' AND vivo);
UPDATE simulado_todos SET excluido_em = :agora, excluido_lote = (SELECT max(id) FROM ia_lote)
WHERE chave IN (SELECT chave FROM importacao_apagar WHERE tipo = 'simulado' AND vivo);

-- O resultado de cada objeto, para o relatório (recriado conta como novo; meta, como alterado; o
-- apagar de algo que não existe vivo é ausente), na ordem do arquivo.
CREATE TEMP TABLE importacao_objeto AS
SELECT 'texto_base' AS tipo, chave, iif(estado = 'recriado', 'novo', estado) AS estado,
       '1' || ordem_doc AS ordem
FROM importacao_texto
UNION ALL
SELECT 'questao', chave,
       CASE estado WHEN 'recriado' THEN 'novo' WHEN 'meta' THEN 'alterado' ELSE estado END,
       '2' || ordem_doc
FROM importacao_questao_estado
UNION ALL
SELECT 'bateria', chave, iif(estado = 'recriado', 'novo', estado), '3' || ordem_doc
FROM importacao_bateria
UNION ALL
SELECT 'simulado', chave, iif(estado = 'recriado', 'novo', estado), '4' || ordem_doc
FROM importacao_simulado
UNION ALL
SELECT tipo, chave, iif(vivo, 'apagado', 'ausente'), '5' || ordem_doc FROM importacao_apagar;

-- O resumo para o C: por tipo e estado (recriado conta como novo; meta, como alterado; ausente não
-- conta).
CREATE TEMP TABLE importacao_resumo AS
SELECT 'texto' AS tipo, iif(estado = 'recriado', 'novo', estado) AS estado, count(*) AS n
FROM importacao_texto GROUP BY 2
UNION ALL
SELECT 'questao', CASE estado WHEN 'recriado' THEN 'novo' WHEN 'meta' THEN 'alterado' ELSE estado END,
       count(*)
FROM importacao_questao_estado GROUP BY 2
UNION ALL
SELECT 'bateria', iif(estado = 'recriado', 'novo', estado), count(*) FROM importacao_bateria GROUP BY 2
UNION ALL
SELECT 'simulado', iif(estado = 'recriado', 'novo', estado), count(*) FROM importacao_simulado GROUP BY 2
UNION ALL
SELECT tipo, 'apagado', count(*) FROM importacao_apagar WHERE vivo GROUP BY tipo;

DROP TABLE temp.importacao_no;
DROP TABLE temp.importacao_imagem;
DROP TABLE temp.importacao_arquivo;
DROP TABLE temp.importacao_texto;
DROP TABLE temp.importacao_alt;
DROP TABLE temp.importacao_qitem;
DROP TABLE temp.importacao_questao;
DROP TABLE temp.importacao_questao_estado;
DROP TABLE temp.importacao_bq;
DROP TABLE temp.importacao_bd;
DROP TABLE temp.importacao_bateria;
DROP TABLE temp.importacao_sq;
DROP TABLE temp.importacao_simulado;
DROP TABLE temp.importacao_apagar;
