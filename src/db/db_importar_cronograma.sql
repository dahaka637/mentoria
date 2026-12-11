-- db_importar_cronograma.sql — importação de um cronograma no formato de
-- brain/API/conteudo/plano.md.
--
-- O plano é de um cargo (brain/API/banco-de-dados.md, "O cargo e o escopo"): o do campo "cargo", ou
-- o das chaves que o arquivo cita, ou o ativo. db_import_cronograma faz dele o cargo em uso da
-- conexão antes de rodar o script (db_import_scope_begin): as tabelas do cronograma lidas aqui pelo
-- nome de sempre são as visões desse cargo, e a gravação vai para as tabelas _todos com ele.
--
-- db_import_cronograma roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C: UTF-8 válido e JSON padrão, como o do edital) e
-- :agora à hora local da importação ("AAAA-MM-DD HH:MM:SS"). "Hoje" é o dia de estudo de :agora,
-- pela virada de v_virada (dia_vira_as): às 01:00 de 20/11, com a virada às 04:00, hoje ainda é
-- 19/11. Só as validações (2 e 4) devolvem linhas: as falhas (caminho, código, motivo), até 51 na
-- ordem do arquivo (brain/API/conteudo/README.md, "O que a importação devolve"); nesse caso nada
-- mais roda e a transação é desfeita. Os caminhos usam a notação do JSON, com índices a partir de
-- 0: dias[3].blocos[1].tarefas[0].meta. No fim ficam temp.importacao_objeto (tipo, chave, estado,
-- ordem) e temp.importacao_resumo (estado, n): o C lê delas o resultado e o resumo e as apaga antes
-- do COMMIT.
--
-- Limites (repetidos em brain/API/conteudo/plano.md): 400 dias e 100 descartes por arquivo, 960
-- minutos por dia; chaves de até 64 caracteres e textos com o máximo de cada campo na tabela
-- `regra` (o título de uma atividade adicional, 48). As listas de um dia e de um bloco (os blocos,
-- as tarefas, os itens do edital e as partes, os materiais, as baterias, as discursivas, as origens
-- e as linhas de objetivo) não têm limite de planejamento: quantos cabem é decisão do agente com o
-- dono. Só o teto técnico de 100 por lista (a posição guardada vai de 0 a 99) segura um arquivo
-- quebrado.

-- 1. Os dias, blocos, tarefas, partes e descartes do arquivo, um por linha. ordem_doc junta os
--    índices de cada nível, então ordenar por ela é ler o arquivo de cima para baixo ('d...' são os
--    dias, 'e...' os descartes, que vêm depois). A descida para no limite de cada lista (quem passa
--    dele é acusado pelo tamanho da lista).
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
        WHERE json_type(d.obj, '$.blocos') = 'array' AND e.key < 100
    ),
    tarefa AS (
        SELECT b.ordem_doc || printf('.%02d', e.key) AS ordem_doc, b.ordem_doc AS pai_doc,
               b.caminho || '.tarefas[' || e.key || ']' AS caminho, e.key AS ordem, e.type AS tipo,
               iif(e.type = 'object', e.value, NULL) AS obj, b.data, b.obj ->> '$.chave' AS bloco
        FROM bloco AS b, jsonb_each(b.obj, '$.tarefas') AS e
        WHERE json_type(b.obj, '$.tarefas') = 'array' AND e.key < 100
    ),
    -- As partes ("parte 2 de 5" de um tópico do bloco): 'p' ordena depois das tarefas do bloco.
    parte AS (
        SELECT b.ordem_doc || printf('.p%02d', e.key) AS ordem_doc, b.ordem_doc AS pai_doc,
               b.caminho || '.partes[' || e.key || ']' AS caminho, e.key AS ordem, e.type AS tipo,
               iif(e.type = 'object', e.value, NULL) AS obj, b.data, b.obj ->> '$.chave' AS bloco
        FROM bloco AS b, jsonb_each(b.obj, '$.partes') AS e
        WHERE json_type(b.obj, '$.partes') = 'array' AND e.key < 100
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
SELECT 'parte', ordem_doc, pai_doc, caminho, ordem, tipo, obj, data, bloco, NULL
FROM parte
UNION ALL
SELECT 'descarte', ordem_doc, '', caminho, ordem, tipo, obj, obj ->> '$.data', obj ->> '$.bloco',
       NULL
FROM descarte;

-- 2. Validação da forma. Cada objeto (a raiz, plano, cada dia, bloco, tarefa, parte e descarte) é
--    conferido campo a campo contra a tabela `regra`; depois vêm as regras entre campos. As falhas
--    saem na ordem do arquivo; dentro de cada objeto, na ordem dos campos da tabela.
WITH
    arquivo (j) AS (SELECT jsonb(:json)),
    -- controle: C0, DEL, C1 e os separadores de linha e parágrafo (U+2028, U+2029); controle_md: o
    -- mesmo sem a quebra de linha e a tabulação (as notas em markdown); metade: as metades de par
    -- UTF-16 (um "\ud800" sem par); espaco: os espaços do Unicode e o BOM, que não podem sobrar nas
    -- pontas de um texto.
    padrao (controle, controle_md, metade, espaco) AS (
        SELECT '*[' || char(1) || '-' || char(31) || char(127) || char(128) || '-' || char(159)
               || char(8232) || char(8233) || ']*',
               '*[' || char(1) || '-' || char(8) || char(11) || '-' || char(31) || char(127)
               || char(128) || '-' || char(159) || char(8232) || char(8233) || ']*',
               '*[' || char(55296) || '-' || char(57343) || ']*',
               char(32, 160, 5760, 8192, 8193, 8194, 8195, 8196, 8197, 8198, 8199, 8200, 8201, 8202,
                    8239, 8287, 12288, 65279)
    ),
    -- objeto: raiz, plano, dia, bloco, tarefa, parte ou descarte. passo ordena as falhas dentro do objeto.
    -- tipo: o que o valor precisa ser; minimo e maximo: faixa dos inteiros, tamanho máximo dos
    -- textos ou número de elementos das listas (uma lista opcional vazia é o mesmo que ausente). Nos
    -- dias, "blocos" é obrigatório sem "apagar" (regra à parte).
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL),
               ('raiz', 'cargo', 3, 'cargo', 0, NULL, NULL),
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
               ('dia', 'nota', 40, 'markdown', 0, NULL, 1500),
               ('dia', 'blocos', 50, 'lista', 0, 0, 100),
               ('bloco', 'chave', 10, 'chave', 1, NULL, 64),
               ('bloco', 'tipo', 20, 'tipo', 1, NULL, NULL),
               ('bloco', 'titulo', 30, 'texto', 1, NULL, 60),
               ('bloco', 'inicio', 40, 'hora', 0, NULL, NULL),
               ('bloco', 'minutos', 50, 'inteiro', 1, 5, 600),
               ('bloco', 'principal', 60, 'booleano', 0, NULL, NULL),
               ('bloco', 'adicional', 70, 'booleano', 0, NULL, NULL),
               ('bloco', 'nota', 80, 'markdown', 0, NULL, 1500),
               ('bloco', 'edital', 90, 'lista', 0, 0, 100),
               ('bloco', 'partes', 91, 'lista', 0, 0, 100),
               ('bloco', 'materiais', 92, 'lista', 0, 0, 100),
               ('bloco', 'bateria', 93, 'chave', 0, NULL, 64),
               ('bloco', 'baterias', 93, 'lista', 0, 0, 100),
               ('bloco', 'discursivas', 98, 'lista', 0, 0, 100),
               ('bloco', 'simulado', 94, 'chave', 0, NULL, 64),
               ('bloco', 'origem', 95, 'lista', 0, 0, 100),
               ('bloco', 'objetivo', 100, 'lista', 0, 0, 100),
               ('bloco', 'tarefas', 110, 'lista', 0, 0, 100),
               ('tarefa', 'chave', 10, 'chave', 1, NULL, 64),
               ('tarefa', 'texto', 20, 'texto', 1, NULL, 120),
               ('tarefa', 'descricao', 22, 'texto', 0, NULL, 300),
               ('tarefa', 'icone', 24, 'icone', 0, NULL, 64),
               ('tarefa', 'cor', 26, 'cor', 0, NULL, NULL),
               ('tarefa', 'conclui', 28, 'conclui', 0, NULL, NULL),
               ('tarefa', 'acao', 29, 'texto', 0, NULL, 32),
               ('tarefa', 'pedido', 29, 'markdown', 0, NULL, 2000),
               ('tarefa', 'meta', 30, 'inteiro', 0, 1, 1000),
               ('tarefa', 'unidade', 40, 'unidade', 0, NULL, NULL),
               ('tarefa', 'item', 50, 'item', 0, NULL, NULL),
               ('parte', 'item', 10, 'item', 1, NULL, NULL),
               ('parte', 'parte', 20, 'inteiro', 1, 1, 20),
               ('parte', 'de', 30, 'inteiro', 1, 1, 20),
               ('parte', 'volta', 40, 'inteiro', 0, 1, 20),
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
    campo (ordem_doc, objeto, elementos, adicional, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz',
                   CASE c.key WHEN 'plano' THEN 'a' WHEN 'dias' THEN 'd' WHEN 'descartar' THEN 'e'
                              ELSE '' END,
                   o.ordem_doc),
               o.tipo, iif(c.type = 'array', json_array_length(c.value), NULL),
               o.tipo = 'bloco' AND json_type(o.obj, '$.adicional') IS 'true', c.key,
               o.prefixo || c.key, c.type, c.atom
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    -- Elementos das listas de texto de um bloco: edital (chaves de item), origem (blocos que ele
    -- retoma, "AAAA-MM-DD/chave") e objetivo (linhas).
    elemento (ordem_doc, passo, sub, caminho, lista, tipo, valor) AS (
        SELECT n.ordem_doc, l.passo, e.key, n.caminho || '.' || l.nome || '[' || e.key || ']',
               l.nome, e.type, e.atom
        FROM importacao_no AS n
        JOIN (SELECT 'edital' AS nome, 90 AS passo
              UNION ALL SELECT 'materiais', 92
              UNION ALL SELECT 'baterias', 93
              UNION ALL SELECT 'discursivas', 98
              UNION ALL SELECT 'origem', 95
              UNION ALL SELECT 'objetivo', 100) AS l
        JOIN jsonb_each(n.obj, '$.' || l.nome) AS e
        WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.' || l.nome) = 'array' AND e.key < 100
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

        UNION ALL
        SELECT ordem_doc, 5, 0, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz', CASE r.campo WHEN 'plano' THEN 'a' WHEN 'dias' THEN 'd' ELSE '' END,
                   o.ordem_doc),
               r.passo, 0, o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        -- Campos desconhecidos; tipo, formato e faixa dos conhecidos (null num campo opcional é o
        -- mesmo que ausente). Cada falha é o par [código, motivo].
        UNION ALL
        SELECT ordem_doc, passo, 0, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 6) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-cronograma' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-cronograma"'))
                       WHEN r.tipo = 'versao' THEN
                           CASE WHEN c.tipo <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN c.valor NOT IN (1, 2) THEN
                                    json_array('formato',
                                               printf('a versão %s não é lida por este programa (ele lê as versões 1 e 2)',
                                                      c.valor))
                           END
                       WHEN r.tipo = 'objeto' THEN
                           iif(c.tipo = 'object', NULL,
                               json_array('tipo', 'precisa ser um objeto ({ ... })'))
                       WHEN r.tipo = 'lista' THEN
                           CASE WHEN c.tipo <> 'array' THEN
                                    json_array('tipo', 'precisa ser uma lista ([ ... ])')
                                WHEN r.minimo = 1 AND c.elementos = 0 THEN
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
                       WHEN r.tipo = 'booleano' THEN
                           iif(c.tipo IN ('true', 'false'), NULL,
                               json_array('tipo', 'precisa ser true ou false'))
                       WHEN r.tipo = 'verdadeiro' THEN
                           iif(c.tipo = 'true', NULL,
                               json_array('valor', 'só aceita true (para manter o dia, tire o campo)'))
                       WHEN c.tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN r.tipo = 'cargo' THEN
                           iif(c.valor GLOB '[a-z0-9]*/[a-z0-9]*' AND c.valor NOT GLOB '*/*/*'
                               AND c.valor NOT GLOB '*[^a-z0-9/-]*' AND instr(c.valor, char(0)) = 0
                               AND length(c.valor) <= 129, NULL,
                               json_array('valor',
                                          printf('"%s%s" não é a chave de um cargo (edital/cargo, como em "concordia-2026/analista")',
                                                 substr(c.valor, 1, 60),
                                                 iif(length(c.valor) > 60, '…', ''))))
                       WHEN r.tipo = 'item' THEN NULL -- conferido contra a lista edital do bloco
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
                                WHEN c.objeto = 'bloco' AND c.nome = 'titulo' AND c.adicional
                                     AND length(c.valor) > 48 THEN
                                    json_array('tamanho',
                                               printf('o texto tem %d caracteres (máximo 48 numa atividade adicional)',
                                                      length(c.valor)))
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
                       WHEN r.tipo = 'hora' THEN
                           iif(c.valor GLOB '[0-2][0-9]:[0-5][0-9]' AND c.valor < '24:00', NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um horário válido (use HH:MM, de 00:00 a 23:59)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'gemini', 'dono'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um autor conhecido (use claude, codex, gemini ou dono)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'tipo' THEN
                           iif(c.valor IN (SELECT chave FROM crono_tipo), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é um tipo de bloco (use %s)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''),
                                                 (SELECT group_concat(chave, ', ' ORDER BY ordem)
                                                  FROM crono_tipo))))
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
                       WHEN r.tipo = 'cor' THEN
                           iif(c.valor IN ('verde', 'azul', 'violeta', 'ambar', 'laranja', 'ciano',
                                           'vermelho', 'neutro'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é uma cor (use verde, azul, violeta, ambar, laranja, ciano, vermelho ou neutro)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'conclui' THEN
                           iif(c.valor IN ('dono', 'agente'), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é quem conclui (use dono ou agente)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''))))
                       WHEN r.tipo = 'unidade' THEN
                           iif(c.valor IN (SELECT chave FROM crono_unidade), NULL,
                               json_array('valor',
                                          printf('"%s%s" não é uma unidade de meta (use %s)',
                                                 substr(c.valor, 1, 40),
                                                 iif(length(c.valor) > 40, '…', ''),
                                                 (SELECT group_concat(chave, ', ' ORDER BY chave)
                                                  FROM crono_unidade))))
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE par IS NOT NULL

        -- Os elementos de edital, origem e objetivo.
        UNION ALL
        SELECT ordem_doc, passo, sub, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT ordem_doc, passo, sub, caminho,
                   CASE
                       WHEN tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN lista = 'edital' THEN
                           CASE WHEN NOT EXISTS (SELECT 1 FROM item WHERE chave = valor) THEN
                                    json_array('referencia',
                                               printf('"%s%s" não é chave de item de edital importado (use a chave completa: edital/cargo/matéria/...)',
                                                      substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', '')))
                                WHEN NOT (valor > (SELECT cargo FROM v_escopo) || '/'
                                          AND valor < (SELECT cargo FROM v_escopo) || '0') THEN
                                    json_array('edital',
                                               printf('%s "%s%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                                                      'o item', substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', ''),
                                                      (SELECT cargo FROM v_escopo)))
                           END
                       WHEN lista = 'materiais' THEN
                           CASE WHEN NOT EXISTS (SELECT 1 FROM material
                                                 WHERE chave = valor AND excluido_em IS NULL) THEN
                                    json_array('referencia',
                                               printf('"%s%s" não é a chave de um material vivo (importe os materiais antes do cronograma; v_material mostra as chaves)',
                                                      substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', '')))
                                WHEN NOT EXISTS (SELECT 1 FROM material
                                                 WHERE chave = valor
                                                   AND item > (SELECT cargo FROM v_escopo) || '/'
                                                   AND item < (SELECT cargo FROM v_escopo) || '0') THEN
                                    json_array('edital',
                                               printf('%s "%s%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                                                      'o material', substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', ''),
                                                      (SELECT cargo FROM v_escopo)))
                           END
                       WHEN lista = 'baterias' THEN
                           CASE WHEN NOT EXISTS (SELECT 1 FROM bateria_todos
                                                 WHERE chave = valor AND excluido_em IS NULL) THEN
                                    json_array('referencia',
                                               printf('"%s%s" não é a chave de uma bateria viva (importe as baterias antes do cronograma; v_bateria mostra as chaves)',
                                                      substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', '')))
                                WHEN NOT EXISTS (SELECT 1 FROM bateria WHERE chave = valor) THEN
                                    json_array('edital',
                                               printf('%s "%s%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                                                      'a bateria', substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', ''),
                                                      (SELECT cargo FROM v_escopo)))
                           END
                       WHEN lista = 'discursivas' THEN
                           CASE WHEN NOT EXISTS (SELECT 1 FROM discursiva
                                                 WHERE chave = valor AND excluido_em IS NULL) THEN
                                    json_array('referencia',
                                               printf('"%s%s" não é a chave de uma discursiva viva (importe as discursivas antes do cronograma; a ferramenta lista as chaves: discursivas)',
                                                      substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', '')))
                                WHEN NOT EXISTS (SELECT 1 FROM v_discursiva WHERE chave = valor) THEN
                                    json_array('edital',
                                               printf('%s "%s%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                                                      'a discursiva', substr(valor, 1, 80),
                                                      iif(length(valor) > 80, '…', ''),
                                                      (SELECT cargo FROM v_escopo)))
                                WHEN NOT EXISTS (SELECT 1 FROM discursiva
                                                 WHERE chave = valor AND estado = 'validada') THEN
                                    json_array('regra',
                                               printf('a discursiva "%s" está "%s": o bloco só leva discursivas validadas',
                                                      substr(valor, 1, 80),
                                                      (SELECT estado FROM discursiva WHERE chave = valor)))
                           END
                       WHEN lista = 'origem' THEN
                           iif(valor GLOB '[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]/[a-z0-9]*'
                               AND date(substr(valor, 1, 10)) IS substr(valor, 1, 10)
                               AND substr(valor, 12) NOT GLOB '*[^a-z0-9-]*'
                               AND substr(valor, 12) NOT GLOB '*-'
                               AND substr(valor, 12) NOT GLOB '*--*'
                               AND length(valor) <= 75, NULL,
                               json_array('valor',
                                          printf('"%s%s" não é uma origem válida (use AAAA-MM-DD/chave-do-bloco)',
                                                 substr(valor, 1, 80),
                                                 iif(length(valor) > 80, '…', ''))))
                       WHEN valor = '' THEN json_array('vazio', 'o texto está vazio')
                       WHEN instr(valor, char(0)) > 0 OR valor GLOB (SELECT controle FROM padrao) THEN
                           json_array('texto',
                                      'o texto tem caractere de controle (quebra de linha, tabulação...)')
                       WHEN valor GLOB (SELECT metade FROM padrao) THEN
                           json_array('texto',
                                      'o texto tem um \u sem par (metade de um caractere UTF-16)')
                       WHEN valor <> trim(valor, (SELECT espaco FROM padrao)) THEN
                           json_array('texto', 'o texto tem espaço sobrando no início ou no fim')
                       WHEN length(valor) > 160 THEN
                           json_array('tamanho',
                                      printf('o texto tem %d caracteres (máximo 160)', length(valor)))
                   END AS par
            FROM elemento
        )
        WHERE par IS NOT NULL

        -- Um item do edital ou uma origem repetida no mesmo bloco (a falha fica na segunda).
        UNION ALL
        SELECT ordem_doc, passo + 1, sub, caminho, 'repetido',
               printf('"%s" repete %s', valor, primeiro)
        FROM (
            SELECT ordem_doc, passo, sub, caminho, valor,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM elemento
            WHERE lista IN ('edital', 'materiais', 'baterias', 'discursivas', 'origem')
              AND tipo = 'text'
            WINDOW mesmo AS (PARTITION BY ordem_doc, lista, valor ORDER BY sub)
        )
        WHERE posicao > 1

        -- A bateria que o bloco cita existe (viva) e é do cargo do arquivo.
        UNION ALL
        SELECT ordem_doc, 96, 0, caminho || '.bateria',
               iif(EXISTS (SELECT 1 FROM bateria_todos
                           WHERE chave = obj ->> '$.bateria' AND excluido_em IS NULL),
                   'edital', 'referencia'),
               iif(EXISTS (SELECT 1 FROM bateria_todos
                           WHERE chave = obj ->> '$.bateria' AND excluido_em IS NULL),
                   printf('a bateria "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                          obj ->> '$.bateria', (SELECT cargo FROM v_escopo)),
                   printf('"%s" não é a chave de uma bateria viva (importe as baterias antes do cronograma; v_bateria mostra as chaves)',
                          obj ->> '$.bateria'))
        FROM importacao_no
        WHERE nivel = 'bloco' AND json_type(obj, '$.bateria') = 'text'
          AND NOT EXISTS (SELECT 1 FROM bateria WHERE chave = obj ->> '$.bateria' AND excluido_em IS NULL)

        -- "bateria" (uma) e "baterias" (a lista) dizem a mesma coisa: um ou outro.
        UNION ALL
        SELECT ordem_doc, 96, 1, caminho || '.baterias', 'regra',
               'use "bateria" (uma) ou "baterias" (a lista), não os dois'
        FROM importacao_no
        WHERE nivel = 'bloco' AND json_type(obj, '$.bateria') = 'text'
          AND json_type(obj, '$.baterias') = 'array' AND json_array_length(obj, '$.baterias') > 0

        -- O simulado que o bloco cita existe (vivo) e é do cargo do arquivo (v_simulado é do escopo).
        UNION ALL
        SELECT ordem_doc, 97, 0, caminho || '.simulado',
               iif(EXISTS (SELECT 1 FROM simulado_todos
                           WHERE chave = obj ->> '$.simulado' AND excluido_em IS NULL
                             AND cargo IS NOT (SELECT cargo FROM v_escopo)),
                   'edital', 'referencia'),
               iif(EXISTS (SELECT 1 FROM simulado_todos
                           WHERE chave = obj ->> '$.simulado' AND excluido_em IS NULL
                             AND cargo IS NOT (SELECT cargo FROM v_escopo)),
                   printf('o simulado "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                          obj ->> '$.simulado', (SELECT cargo FROM v_escopo)),
                   printf('"%s" não é a chave de um simulado vivo (importe os simulados antes do cronograma; v_simulado mostra as chaves)',
                          obj ->> '$.simulado'))
        FROM importacao_no
        WHERE nivel = 'bloco' AND json_type(obj, '$.simulado') = 'text'
          AND NOT EXISTS (SELECT 1 FROM v_simulado WHERE chave = obj ->> '$.simulado')

        -- Datas repetidas no arquivo, chaves repetidas no dia (blocos) ou no bloco (tarefas), o
        -- mesmo bloco descartado duas vezes.
        UNION ALL
        SELECT ordem_doc, 11, 0, caminho || CASE nivel WHEN 'dia' THEN '.data' WHEN 'descarte' THEN ''
                                                       ELSE '.chave' END,
               'repetido',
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
        SELECT ordem_doc, 21, 0, caminho || '.apagar', 'regra',
               'um dia com "apagar" leva só a data'
        FROM importacao_no
        WHERE nivel = 'dia' AND json_type(obj, '$.apagar') = 'true'
          AND (SELECT count(*) FROM jsonb_each(obj) WHERE type <> 'null') > 2

        UNION ALL
        SELECT ordem_doc, 50, 0, caminho || '.blocos', 'ausente',
               'campo obrigatório ausente ([] num dia de folga; "apagar": true tira o dia do plano)'
        FROM importacao_no
        WHERE nivel = 'dia' AND obj IS NOT NULL AND json_type(obj, '$.apagar') IS NOT 'true'
          AND coalesce(json_type(obj, '$.blocos'), 'null') = 'null'

        -- O dia não passa de 16 horas.
        UNION ALL
        SELECT d.ordem_doc, 51, 0, d.caminho || '.blocos', 'faixa',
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
        SELECT ordem_doc, 61, 0, caminho || '.principal', 'regra',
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
               n.caminho || '.' || c.key, 'regra',
               printf('uma atividade adicional não leva %s (o cartão dela mostra só título, tópico e meta)',
                      iif(c.key = 'inicio', 'horário', c.key))
        FROM importacao_no AS n, jsonb_each(n.obj) AS c
        WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.adicional') = 'true'
          AND c.key IN ('inicio', 'nota', 'objetivo') AND c.type <> 'null'
          AND NOT (c.type = 'array' AND json_array_length(c.value) = 0)

        UNION ALL
        SELECT ordem_doc, 111, 0, caminho || '.tarefas', 'regra',
               'uma atividade adicional tem no máximo uma tarefa (a meta que o cartão mostra)'
        FROM importacao_no
        WHERE nivel = 'bloco' AND json_type(obj, '$.adicional') = 'true'
          AND json_type(obj, '$.tarefas') = 'array' AND json_array_length(obj, '$.tarefas') > 1

        UNION ALL
        SELECT t.ordem_doc, 29, 0, t.caminho, 'regra',
               'a tarefa de uma atividade adicional precisa de meta e unidade (o cartão já é a caixa de marcar)'
        FROM importacao_no AS t
        JOIN importacao_no AS b ON b.nivel = 'bloco' AND b.ordem_doc = t.pai_doc
        WHERE t.nivel = 'tarefa' AND t.obj IS NOT NULL AND json_type(b.obj, '$.adicional') = 'true'
          AND coalesce(json_type(t.obj, '$.meta'), 'null') = 'null'

        -- Horários: um bloco começa depois que o anterior com horário termina, e termina até a
        -- meia-noite.
        UNION ALL
        SELECT ordem_doc, 41, 0, caminho || '.inicio', 'regra', motivo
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
        SELECT ordem_doc, 31, 0, caminho || '.' || iif(tem_meta, 'unidade', 'meta'), 'ausente',
               'campo obrigatório quando há ' || iif(tem_meta, 'meta', 'unidade')
        FROM (
            SELECT ordem_doc, caminho,
                   coalesce(json_type(obj, '$.meta'), 'null') <> 'null' AS tem_meta,
                   coalesce(json_type(obj, '$.unidade'), 'null') <> 'null' AS tem_unidade
            FROM importacao_no
            WHERE nivel = 'tarefa' AND obj IS NOT NULL
        )
        WHERE tem_meta <> tem_unidade

        -- O objetivo que o agente conclui é de marcar: sem meta.
        UNION ALL
        SELECT ordem_doc, 32, 0, caminho || '.meta', 'regra',
               'um objetivo que o agente conclui não leva meta (ele só marca concluído)'
        FROM importacao_no
        WHERE nivel = 'tarefa' AND obj IS NOT NULL AND obj ->> '$.conclui' IS 'agente'
          AND coalesce(json_type(obj, '$.meta'), 'null') <> 'null'

        -- O pedido e o nome do botão são do objetivo que o agente conclui (migração 57): é o que o
        -- app manda a ele quando o dono pede.
        UNION ALL
        SELECT ordem_doc, 33, 0, caminho || '.' || campo, 'regra',
               printf('só um objetivo que o agente conclui ("conclui": "agente") leva %s',
                      iif(campo = 'pedido', 'pedido', 'acao'))
        FROM importacao_no, (SELECT 'acao' AS campo UNION ALL SELECT 'pedido')
        WHERE nivel = 'tarefa' AND obj IS NOT NULL AND obj ->> '$.conclui' IS NOT 'agente'
          AND coalesce(json_type(obj, '$.' || campo), 'null') <> 'null'

        -- O item de uma tarefa é um dos itens do bloco.
        UNION ALL
        SELECT t.ordem_doc, 51, 0, t.caminho || '.item', 'referencia',
               printf('"%s%s" não está na lista edital do bloco', substr(t.obj ->> '$.item', 1, 80),
                      iif(length(t.obj ->> '$.item') > 80, '…', ''))
        FROM importacao_no AS t
        JOIN importacao_no AS b ON b.nivel = 'bloco' AND b.ordem_doc = t.pai_doc
        WHERE t.nivel = 'tarefa' AND json_type(t.obj, '$.item') = 'text'
          AND NOT EXISTS (SELECT 1 FROM jsonb_each(b.obj, '$.edital') AS e
                          WHERE json_type(b.obj, '$.edital') = 'array' AND e.atom = t.obj ->> '$.item')

        -- A parte é de um item da lista edital do bloco, uma vez só, e não passa do total; um item
        -- com subitens (um assunto) só vai inteiro (parte 1 de 1), na volta que o bloco disser.
        UNION ALL
        SELECT ordem_doc, 11, 0, caminho || '.item', iif(na_lista, 'regra', 'referencia'),
               iif(na_lista,
                   printf('"%s%s" tem subitens: as partes são de um tópico (divida os tópicos dele; o assunto inteiro é a parte 1 de 1)',
                          substr(alvo, 1, 80), iif(length(alvo) > 80, '…', '')),
                   printf('"%s%s" não está na lista edital do bloco', substr(alvo, 1, 80),
                          iif(length(alvo) > 80, '…', '')))
        FROM (
            SELECT p.ordem_doc, p.caminho, p.obj ->> '$.item' AS alvo,
                   EXISTS (SELECT 1 FROM jsonb_each(b.obj, '$.edital') AS e
                           WHERE json_type(b.obj, '$.edital') = 'array'
                             AND e.atom = p.obj ->> '$.item') AS na_lista,
                   json_type(p.obj, '$.de') = 'integer' AND (p.obj ->> '$.de') > 1 AS dividido
            FROM importacao_no AS p
            JOIN importacao_no AS b ON b.nivel = 'bloco' AND b.ordem_doc = p.pai_doc
            WHERE p.nivel = 'parte' AND json_type(p.obj, '$.item') = 'text'
        )
        WHERE NOT na_lista OR (dividido AND EXISTS (SELECT 1 FROM item AS f WHERE f.pai = alvo))

        UNION ALL
        SELECT ordem_doc, 12, 0, caminho || '.item', 'repetido',
               printf('"%s" repete %s', item, primeiro)
        FROM (
            SELECT ordem_doc, caminho, obj ->> '$.item' AS item,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM importacao_no
            WHERE nivel = 'parte' AND json_type(obj, '$.item') = 'text'
            WINDOW mesmo AS (PARTITION BY pai_doc, obj ->> '$.item' ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT ordem_doc, 21, 0, caminho || '.parte', 'regra',
               printf('a parte %d passa do total (de %d)', obj ->> '$.parte', obj ->> '$.de')
        FROM importacao_no
        WHERE nivel = 'parte' AND json_type(obj, '$.parte') = 'integer'
          AND json_type(obj, '$.de') = 'integer' AND (obj ->> '$.parte') BETWEEN 1 AND 20
          AND (obj ->> '$.de') BETWEEN 1 AND 20 AND (obj ->> '$.parte') > (obj ->> '$.de')

        -- Na versão 2, todo item de um bloco de estudo (teoria ou leitura) diz em "partes" a parte
        -- e a volta: o agente decide, ao escrever o plano, se o tópico vai inteiro ("parte": 1,
        -- "de": 1), em partes ou numa volta nova. A versão 1 continua lendo o item sem a parte como
        -- o tópico inteiro na 1ª volta.
        UNION ALL
        SELECT b.ordem_doc, 13, 0, b.caminho || '.edital[' || e.key || ']', 'ausente',
               printf('o item "%s%s" de um bloco de estudo precisa dizer a parte em "partes" (inteiro: {"item": ..., "parte": 1, "de": 1}; em partes: "parte" e "de"; um novo estudo dele: "volta": 2)',
                      substr(e.value, 1, 80), iif(length(e.value) > 80, '…', ''))
        FROM importacao_no AS b, jsonb_each(b.obj, '$.edital') AS e
        WHERE b.nivel = 'bloco' AND json_type(b.obj, '$.edital') = 'array'
          AND b.obj ->> '$.tipo' IN ('teoria', 'leitura')
          AND (jsonb(:json) ->> '$.versao') IS 2
          AND e.type = 'text'
          AND NOT EXISTS (SELECT 1 FROM importacao_no AS p
                          WHERE p.nivel = 'parte' AND p.pai_doc = b.ordem_doc
                            AND p.obj ->> '$.item' = e.value)

        -- As caixas de marcar vêm antes das metas: a ordem do arquivo é a da tela.
        UNION ALL
        SELECT ordem_doc, 61, 0, caminho, 'regra',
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
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, sub, caminho
LIMIT 51;

-- 3. O arquivo já em linhas das tabelas (o arquivo é válido daqui em diante), e o que acontece
--    com cada dia: novo, alterado, igual (nada muda, nem o autor), apagado ou ausente ("apagar"
--    num dia que não tinha plano). null e [] num campo opcional são o mesmo que ausente.
CREATE TEMP TABLE importacao_bloco AS
SELECT data, chave, ordem, ordem_doc, caminho, obj ->> '$.tipo' AS tipo, obj ->> '$.titulo' AS titulo,
       obj ->> '$.inicio' AS inicio, obj ->> '$.minutos' AS minutos,
       coalesce(obj ->> '$.principal', 0) AS principal,
       coalesce(obj ->> '$.adicional', 0) AS adicional, obj ->> '$.nota' AS nota,
       obj ->> '$.simulado' AS simulado,
       (SELECT group_concat(o.value, char(10) ORDER BY o.key)
        FROM jsonb_each(obj, '$.objetivo') AS o
        WHERE json_type(obj, '$.objetivo') = 'array') AS objetivo
FROM importacao_no
WHERE nivel = 'bloco';

CREATE TEMP TABLE importacao_tarefa AS
SELECT data, bloco, chave, ordem, ordem_doc, caminho, obj ->> '$.texto' AS texto,
       obj ->> '$.meta' AS meta, obj ->> '$.unidade' AS unidade, obj ->> '$.item' AS item,
       obj ->> '$.descricao' AS descricao, obj ->> '$.icone' AS icone, obj ->> '$.cor' AS cor,
       coalesce(obj ->> '$.conclui', 'dono') AS conclui, obj ->> '$.pedido' AS pedido,
       obj ->> '$.acao' AS acao
FROM importacao_no
WHERE nivel = 'tarefa';

-- Os itens do bloco, cada um com a parte que o bloco estuda dele e a volta (nulas: o tópico
-- inteiro, 1 de 1, e a 1ª volta).
CREATE TEMP TABLE importacao_item AS
SELECT n.data, n.chave AS bloco, e.value AS item, e.key AS ordem,
       iif((p.obj ->> '$.de') > 1, p.obj ->> '$.parte', NULL) AS parte,
       iif((p.obj ->> '$.de') > 1, p.obj ->> '$.de', NULL) AS partes,
       iif((p.obj ->> '$.volta') > 1, p.obj ->> '$.volta', NULL) AS volta
FROM importacao_no AS n
CROSS JOIN jsonb_each(n.obj, '$.edital') AS e
LEFT JOIN importacao_no AS p
       ON p.nivel = 'parte' AND p.pai_doc = n.ordem_doc AND p.obj ->> '$.item' = e.value
WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.edital') = 'array';

CREATE TEMP TABLE importacao_bloco_material AS
SELECT n.data, n.chave AS bloco, e.value AS material, e.key AS ordem
FROM importacao_no AS n, jsonb_each(n.obj, '$.materiais') AS e
WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.materiais') = 'array';

-- As baterias do bloco: a lista "baterias" ou a de uma, "bateria".
CREATE TEMP TABLE importacao_bloco_bateria AS
SELECT n.data, n.chave AS bloco, e.value AS bateria, e.key AS ordem
FROM importacao_no AS n, jsonb_each(n.obj, '$.baterias') AS e
WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.baterias') = 'array'
UNION ALL
SELECT data, chave, obj ->> '$.bateria', 0
FROM importacao_no
WHERE nivel = 'bloco' AND json_type(obj, '$.bateria') = 'text';

CREATE TEMP TABLE importacao_bloco_discursiva AS
SELECT n.data, n.chave AS bloco, e.value AS discursiva, e.key AS ordem
FROM importacao_no AS n, jsonb_each(n.obj, '$.discursivas') AS e
WHERE n.nivel = 'bloco' AND json_type(n.obj, '$.discursivas') = 'array';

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
CREATE INDEX temp.importacao_bloco_material_data ON importacao_bloco_material (data);
CREATE INDEX temp.importacao_bloco_bateria_data ON importacao_bloco_bateria (data);
CREATE INDEX temp.importacao_bloco_discursiva_data ON importacao_bloco_discursiva (data);
CREATE INDEX temp.importacao_origem_data ON importacao_origem (data);

CREATE TEMP TABLE importacao_dia AS
SELECT data, caminho, ordem_doc, apagar, titulo, nota,
       CASE WHEN NOT existe THEN iif(apagar, 'ausente', 'novo')
            WHEN apagar THEN 'apagado'
            WHEN EXISTS (SELECT 1 FROM crono_dia AS c
                         WHERE c.data = n.data AND c.titulo IS n.titulo AND c.nota IS n.nota)
                 AND NOT EXISTS (SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal,
                                        adicional, nota, objetivo, simulado
                                 FROM importacao_bloco WHERE data = n.data
                                 EXCEPT
                                 SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal,
                                        adicional, nota, objetivo, simulado
                                 FROM crono_bloco WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, material, ordem FROM importacao_bloco_material
                                 WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, material, ordem FROM crono_bloco_material
                                 WHERE data = n.data)
                 AND NOT EXISTS (SELECT bloco, material FROM crono_bloco_material WHERE data = n.data
                                 EXCEPT
                                 SELECT bloco, material FROM importacao_bloco_material
                                 WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, bateria, ordem FROM importacao_bloco_bateria
                                 WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, bateria, ordem FROM crono_bloco_bateria
                                 WHERE data = n.data)
                 AND NOT EXISTS (SELECT bloco, bateria FROM crono_bloco_bateria WHERE data = n.data
                                 EXCEPT
                                 SELECT bloco, bateria FROM importacao_bloco_bateria
                                 WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, discursiva, ordem
                                 FROM importacao_bloco_discursiva WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, discursiva, ordem FROM crono_bloco_discursiva
                                 WHERE data = n.data)
                 AND NOT EXISTS (SELECT bloco, discursiva FROM crono_bloco_discursiva
                                 WHERE data = n.data
                                 EXCEPT
                                 SELECT bloco, discursiva FROM importacao_bloco_discursiva
                                 WHERE data = n.data)
                 AND NOT EXISTS (SELECT chave FROM crono_bloco WHERE data = n.data
                                 EXCEPT
                                 SELECT chave FROM importacao_bloco WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, chave, ordem, texto, meta, unidade, item,
                                        descricao, icone, cor, conclui, pedido, acao
                                 FROM importacao_tarefa WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, chave, ordem, texto, meta, unidade, item,
                                        descricao, icone, cor, conclui, pedido, acao
                                 FROM crono_tarefa WHERE data = n.data)
                 AND NOT EXISTS (SELECT bloco, chave FROM crono_tarefa WHERE data = n.data
                                 EXCEPT
                                 SELECT bloco, chave FROM importacao_tarefa WHERE data = n.data)
                 AND NOT EXISTS (SELECT data, bloco, item, ordem, parte, partes, volta
                                 FROM importacao_item WHERE data = n.data
                                 EXCEPT
                                 SELECT data, bloco, item, ordem, parte, partes, volta
                                 FROM crono_bloco_item WHERE data = n.data)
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
--      dia que passou;
--    - na versão 2, um estudo não se repete: a mesma volta e parte de um tópico em dois blocos de
--      estudo (teoria ou leitura) do plano é recusada, fora as retomadas (um bloco que retoma o
--      outro, direto ou por uma cadeia de origens) e os blocos descartados. O agente escolhe: o
--      mesmo estudo em sessões vai em partes; um novo estudo do tópico é outra volta.
WITH RECURSIVE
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
    -- O estudo de cada bloco de estudo depois da importação (o que fica do banco e o do arquivo),
    -- fora os blocos descartados; só a versão 2 o confere (vazio na 1).
    v2 (sim) AS (SELECT (jsonb(:json) ->> '$.versao') IS 2),
    final_estudo (data, bloco, item, volta, parte, partes, arquivo, ordem_doc, caminho) AS (
        SELECT i.data, i.bloco, i.item, coalesce(i.volta, 1), coalesce(i.parte, 1),
               coalesce(i.partes, 1), 0, NULL, NULL
        FROM crono_bloco_item AS i
        JOIN crono_bloco AS b ON b.data = i.data AND b.chave = i.bloco
        WHERE (SELECT sim FROM v2)
          AND b.tipo IN ('teoria', 'leitura') AND i.data NOT IN (SELECT data FROM importacao_dia)
          AND NOT EXISTS (SELECT 1 FROM crono_bloco_descarte AS d
                          WHERE d.data = i.data AND d.bloco = i.bloco)
          AND NOT EXISTS (SELECT 1 FROM importacao_descarte AS d
                          WHERE d.data = i.data AND d.bloco = i.bloco)
        UNION ALL
        SELECT i.data, i.bloco, i.item, coalesce(i.volta, 1), coalesce(i.parte, 1),
               coalesce(i.partes, 1), 1, b.ordem_doc, b.caminho
        FROM importacao_item AS i
        JOIN importacao_bloco AS b ON b.data = i.data AND b.chave = i.bloco
        WHERE (SELECT sim FROM v2)
          AND b.tipo IN ('teoria', 'leitura')
          AND i.data IN (SELECT data FROM importacao_dia WHERE NOT apagar)
          AND NOT EXISTS (SELECT 1 FROM crono_bloco_descarte AS d
                          WHERE d.data = i.data AND d.bloco = i.bloco)
          AND NOT EXISTS (SELECT 1 FROM importacao_descarte AS d
                          WHERE d.data = i.data AND d.bloco = i.bloco)
    ),
    final_origem (data, bloco, origem_data, origem_bloco) AS (
        SELECT data, bloco, origem_data, origem_bloco FROM crono_bloco_origem
        WHERE data NOT IN (SELECT data FROM importacao_dia)
        UNION ALL
        SELECT data, bloco, origem_data, origem_bloco FROM importacao_origem
        WHERE data IN (SELECT data FROM importacao_dia WHERE NOT apagar)
    ),
    -- Os blocos que cada bloco retoma, direto ou pela cadeia (a origem é sempre de um dia antes).
    retoma (data, bloco, origem_data, origem_bloco) AS (
        SELECT data, bloco, origem_data, origem_bloco FROM final_origem
        UNION
        SELECT r.data, r.bloco, o.origem_data, o.origem_bloco
        FROM retoma AS r
        JOIN final_origem AS o ON o.data = r.origem_data AND o.bloco = r.origem_bloco
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT ordem_doc, 0, caminho, 'passado',
               printf('o dia %s já passou e o plano dele fica como registro; replaneje o que ficou para hoje ou depois',
                      data)
        FROM muda
        WHERE data < date(:agora, (SELECT desvio FROM v_virada))

        UNION ALL
        SELECT ordem_doc, 0, caminho, 'passado',
               printf('o dia %s já passou e não tinha plano; um plano novo vale de hoje em diante',
                      data)
        FROM importacao_dia
        WHERE estado = 'novo' AND data < date(:agora, (SELECT desvio FROM v_virada))

        UNION ALL
        SELECT m.ordem_doc, 1, m.caminho, 'conflito',
               printf('o dia %s mudou depois que este arquivo foi escrito (%s): %s importou "%s" em %s; leia o dia de novo (v_crono_dia_json) e refaça o arquivo',
                      m.data, jsonb(:json) ->> '$.plano.escrito_em', p.autor, p.chave, p.importado_em)
        FROM muda AS m
        JOIN crono_dia AS d ON d.data = m.data
        JOIN crono_plano AS p ON p.id = d.plano
        WHERE p.importado_em > jsonb(:json) ->> '$.plano.escrito_em'

        UNION ALL
        SELECT m.ordem_doc, 2, m.caminho || iif(m.apagar, '.apagar', '.blocos'), 'protegido',
               printf('o bloco "%s" tem progresso (concluído, tarefa feita ou sessão de foco) e precisa continuar no dia, com a mesma chave',
                      p.bloco)
        FROM (
            SELECT data, bloco FROM progresso
            EXCEPT SELECT data, chave FROM importacao_bloco
        ) AS p
        JOIN muda AS m ON m.data = p.data

        UNION ALL
        SELECT b.ordem_doc, 3, b.caminho || '.tipo', 'protegido',
               printf('o bloco "%s" tem progresso e o tipo dele não muda (é %s); para outro tipo de trabalho, use outra chave',
                      b.chave, c.tipo)
        FROM importacao_bloco AS b
        JOIN crono_bloco AS c ON c.data = b.data AND c.chave = b.chave
        JOIN progresso AS p ON p.data = b.data AND p.bloco = b.chave
        WHERE b.data IN (SELECT data FROM muda) AND b.tipo IS NOT c.tipo

        UNION ALL
        SELECT b.ordem_doc, 4, b.caminho || '.edital', 'protegido',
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
        SELECT b.ordem_doc, 5, b.caminho || '.tarefas', 'protegido',
               printf('a tarefa "%s" tem progresso e precisa continuar no bloco, com a mesma chave',
                      p.tarefa)
        FROM (
            SELECT data, bloco, tarefa FROM crono_tarefa_feito
            WHERE data IN (SELECT data FROM muda)
            EXCEPT SELECT data, bloco, chave FROM importacao_tarefa
        ) AS p
        JOIN importacao_bloco AS b ON b.data = p.data AND b.chave = p.bloco

        UNION ALL
        SELECT t.ordem_doc, 6, t.caminho, 'protegido',
               printf('a tarefa "%s" tem progresso e continua medindo o mesmo (%s%s); para medir outra coisa, use outra chave',
                      t.chave,
                      iif(c.conclui = 'agente', 'concluída pelo agente',
                          coalesce('meta em ' || c.unidade, 'caixa de marcar')),
                      coalesce(', item ' || c.item, ''))
        FROM importacao_tarefa AS t
        JOIN crono_tarefa AS c ON c.data = t.data AND c.bloco = t.bloco AND c.chave = t.chave
        JOIN crono_tarefa_feito AS f ON f.data = t.data AND f.bloco = t.bloco AND f.tarefa = t.chave
        WHERE t.data IN (SELECT data FROM muda)
          AND (t.unidade IS NOT c.unidade OR t.item IS NOT c.item OR t.conclui IS NOT c.conclui)

        UNION ALL
        SELECT o.ordem_doc, 7, o.caminho,
               CASE WHEN o.origem_data >= o.data THEN 'regra'
                    WHEN o.origem_data > date(:agora, (SELECT desvio FROM v_virada)) THEN 'regra'
                    ELSE 'referencia' END,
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
               iif(d.data > date(:agora, (SELECT desvio FROM v_virada)), 'regra', 'referencia'),
               iif(d.data > date(:agora, (SELECT desvio FROM v_virada)),
                   printf('o bloco é de %s, que ainda não chegou: só se descarta um bloco de hoje ou de um dia que passou',
                          d.data),
                   printf('"%s/%s" não é um bloco do plano', d.data, d.bloco))
        FROM importacao_descarte AS d
        WHERE d.data > date(:agora, (SELECT desvio FROM v_virada))
           OR NOT EXISTS (SELECT 1 FROM final_bloco AS f WHERE f.data = d.data AND f.chave = d.bloco)

        -- O mesmo estudo duas vezes (versão 2): a falha vai no bloco do arquivo; entre dois blocos
        -- do arquivo, no segundo.
        UNION ALL
        SELECT a.ordem_doc, 8, a.caminho || '.partes', 'repetido',
               printf('"%s" já tem %s no bloco %s/%s: se é o mesmo estudo em sessões, divida em partes; se este bloco retoma aquele, cite-o em "origem"; se é um novo estudo do tópico, use "volta": %d',
                      a.item,
                      iif(a.partes = 1, printf('a %dª volta inteira', a.volta),
                          printf('a parte %d de %d da %dª volta', a.parte, a.partes, a.volta)),
                      o.data, o.bloco,
                      1 + max((SELECT max(x.volta) FROM final_estudo AS x WHERE x.item = a.item),
                              coalesce((SELECT max(e.volta) FROM estudo AS e
                                        WHERE e.item = a.item), 0)))
        FROM final_estudo AS a
        JOIN final_estudo AS o
          ON o.item = a.item AND o.volta = a.volta AND o.parte = a.parte
         AND (o.data <> a.data OR o.bloco <> a.bloco)
        WHERE a.arquivo AND (jsonb(:json) ->> '$.versao') IS 2
          AND (NOT o.arquivo OR (o.data, o.bloco) < (a.data, a.bloco))
          AND NOT EXISTS (SELECT 1 FROM retoma AS r
                          WHERE (r.data = a.data AND r.bloco = a.bloco
                                 AND r.origem_data = o.data AND r.origem_bloco = o.bloco)
                             OR (r.data = o.data AND r.bloco = o.bloco
                                 AND r.origem_data = a.data AND r.origem_bloco = a.bloco))
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 5. Gravação. A importação entra no histórico se mudou algum dia ou descarte.
INSERT INTO crono_plano (chave, autor, escrito_em, importado_em, nota)
SELECT j ->> '$.plano.chave', j ->> '$.plano.autor', j ->> '$.plano.escrito_em', :agora,
       j ->> '$.plano.nota'
FROM (SELECT jsonb(:json) AS j)
WHERE EXISTS (SELECT 1 FROM importacao_dia WHERE estado IN ('novo', 'alterado', 'apagado'))
   OR EXISTS (SELECT 1 FROM importacao_descarte WHERE estado <> 'igual');

-- O conteúdo que sai fica guardado, no formato do arquivo.
INSERT INTO crono_dia_versao_todos (cargo, data, substituida_por, plano, conteudo)
SELECT (SELECT cargo FROM v_escopo), v.data, (SELECT max(id) FROM crono_plano), d.plano, v.json
FROM v_crono_dia_json AS v
JOIN crono_dia AS d ON d.data = v.data
WHERE v.data IN (SELECT data FROM importacao_dia WHERE estado IN ('alterado', 'apagado'));

-- Os dias que mudam saem inteiros (blocos, tarefas, ligações e origens vão junto, em cascata). O
-- progresso fica: é preso às chaves, não às linhas.
DELETE FROM crono_dia_todos
WHERE cargo = (SELECT cargo FROM v_escopo)
  AND data IN (SELECT data FROM importacao_dia WHERE estado IN ('alterado', 'apagado'));

INSERT INTO crono_dia_todos (cargo, data, plano, titulo, nota)
SELECT (SELECT cargo FROM v_escopo), data, (SELECT max(id) FROM crono_plano), titulo, nota
FROM importacao_dia
WHERE estado IN ('novo', 'alterado')
ORDER BY data;

INSERT INTO crono_bloco_todos (cargo, data, chave, ordem, tipo, titulo, inicio, minutos, principal,
                               adicional, nota, objetivo, simulado)
SELECT (SELECT cargo FROM v_escopo), data, chave, ordem, tipo, titulo, inicio, minutos, principal, adicional, nota, objetivo,
       simulado
FROM importacao_bloco
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_item_todos (cargo, data, bloco, item, ordem, parte, partes, volta)
SELECT (SELECT cargo FROM v_escopo), data, bloco, item, ordem, parte, partes, volta
FROM importacao_item
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_material_todos (cargo, data, bloco, material, ordem)
SELECT (SELECT cargo FROM v_escopo), data, bloco, material, ordem
FROM importacao_bloco_material
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_bateria_todos (cargo, data, bloco, bateria, ordem)
SELECT (SELECT cargo FROM v_escopo), data, bloco, bateria, ordem
FROM importacao_bloco_bateria
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_discursiva_todos (cargo, data, bloco, discursiva, ordem)
SELECT (SELECT cargo FROM v_escopo), data, bloco, discursiva, ordem
FROM importacao_bloco_discursiva
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_tarefa_todos (cargo, data, bloco, chave, ordem, texto, meta, unidade, item,
                                descricao, icone, cor, conclui, pedido, acao)
SELECT (SELECT cargo FROM v_escopo), data, bloco, chave, ordem, texto, meta, unidade, item, descricao, icone, cor, conclui,
       pedido, acao
FROM importacao_tarefa
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_origem_todos (cargo, data, bloco, origem_data, origem_bloco, ordem)
SELECT (SELECT cargo FROM v_escopo), data, bloco, origem_data, origem_bloco, ordem
FROM importacao_origem
WHERE data IN (SELECT data FROM importacao_dia WHERE estado IN ('novo', 'alterado'));

INSERT INTO crono_bloco_descarte_todos (cargo, data, bloco, plano, motivo)
SELECT (SELECT cargo FROM v_escopo), data, bloco, (SELECT max(id) FROM crono_plano), motivo
FROM importacao_descarte
WHERE estado <> 'igual'
ON CONFLICT (cargo, data, bloco) DO UPDATE SET plano = excluded.plano, motivo = excluded.motivo;

-- O resultado de cada dia e de cada descarte, para o relatório, e o resumo para o C: dias por
-- estado e blocos descartados (novos ou com outro motivo).
CREATE TEMP TABLE importacao_objeto AS
SELECT 'dia' AS tipo, data AS chave, estado, ordem_doc AS ordem FROM importacao_dia
UNION ALL
SELECT 'descarte', data || '/' || bloco, estado, ordem_doc FROM importacao_descarte;

CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_dia GROUP BY estado
UNION ALL
SELECT 'descartado', count(*) FROM importacao_descarte WHERE estado <> 'igual' HAVING count(*) > 0;

DROP TABLE temp.importacao_no;
DROP TABLE temp.importacao_bloco;
DROP TABLE temp.importacao_tarefa;
DROP TABLE temp.importacao_item;
DROP TABLE temp.importacao_bloco_material;
DROP TABLE temp.importacao_bloco_bateria;
DROP TABLE temp.importacao_bloco_discursiva;
DROP TABLE temp.importacao_origem;
DROP TABLE temp.importacao_dia;
DROP TABLE temp.importacao_descarte;
