-- db_importar_observacoes.sql — importação das observações do agente na Evolução, no formato
-- "concurseiro-observacoes" (brain/API/conteudo/observacoes.md).
--
-- db_import_observacoes roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C) e :agora à hora local da importação. Só as
-- validações (2 e 4) devolvem linhas: as falhas (caminho, código, motivo), até 51
-- (brain/API/conteudo/README.md, "O que a importação devolve"). No fim ficam temp.importacao_objeto
-- (tipo, chave, estado, ordem) e temp.importacao_resumo (estado, n): o C lê delas o resultado e o
-- resumo e as apaga antes do COMMIT.
--
-- Uma observação é registro (o que o agente disse sobre os dados daquele dia): a chave que já existe
-- com outro conteúdo é recusada; igual, passa sem mudar nada. Limites: 30 observações por arquivo,
-- texto até 8000 caracteres (markdown, sem controle além de LF e tabulação), base até 200, ação 160,
-- título 120. "etapa" (opcional, na raiz): a etapa do estudo que o relatório declara
-- (observacao_etapa). "etapas" (opcional, na raiz): o plano de etapas, de 1 a 4 objetos
-- {etapa, inicio, fim}, as etapas reais do estudo na ordem (teoria, revisao, simulados, reta-final),
-- cada uma começando depois do fim da anterior (etapa_plano_todos, migração 60; um relatório novo
-- com "etapas" troca o plano). O desenho de cada caixa (migração 14) é opcional: titulo, icone (um
-- nome do índice de ícones: a tela troca o desconhecido pelo de reserva), cor e largura.

-- 1. As observações do arquivo, uma por linha (a descida para no limite da lista).
CREATE TEMP TABLE importacao_obs AS
SELECT 'o' || printf('%03d', e.key) AS ordem_doc, 'observacoes[' || e.key || ']' AS caminho,
       e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj,
       iif(e.type = 'object', e.value ->> '$.chave', NULL) AS chave
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.observacoes') AS e
WHERE json_type(a.j, '$.observacoes') = 'array' AND e.key < 30;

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
    regra (objeto, campo, passo, tipo, obrigatorio, minimo, maximo, valores) AS (
        VALUES ('raiz', 'formato', 1, 'formato', 1, NULL, NULL, NULL),
               ('raiz', 'versao', 2, 'versao', 1, NULL, NULL, NULL),
               ('raiz', 'cargo', 4, 'cargo', 0, NULL, NULL, NULL),
               ('raiz', 'etapa', 3, 'enum', 0, NULL, NULL,
                '|edital|planejamento|teoria|revisao|simulados|reta-final|'),
               ('raiz', 'lote', 0, 'objeto', 1, NULL, NULL, NULL),
               ('raiz', 'observacoes', 0, 'lista', 1, 1, 30, NULL),
               ('raiz', 'etapas', 0, 'lista', 0, 1, 4, NULL),
               ('etapa', 'etapa', 10, 'enum', 1, NULL, NULL, '|teoria|revisao|simulados|reta-final|'),
               ('etapa', 'inicio', 20, 'data', 1, NULL, NULL, NULL),
               ('etapa', 'fim', 30, 'data', 1, NULL, NULL, NULL),
               ('lote', 'chave', 10, 'chave', 1, NULL, 64, NULL),
               ('lote', 'autor', 20, 'autor', 1, NULL, NULL, NULL),
               ('lote', 'escrito_em', 30, 'data_hora', 1, NULL, NULL, NULL),
               ('lote', 'nota', 40, 'texto', 0, NULL, 2000, NULL),
               ('observacao', 'chave', 10, 'chave', 1, NULL, 64, NULL),
               ('observacao', 'tipo', 20, 'enum', 1, NULL, NULL,
                '|situacao|atencao|avanco|recomendacao|conclusao|outro|'),
               ('observacao', 'data', 30, 'data', 1, NULL, NULL, NULL),
               ('observacao', 'titulo', 21, 'texto', 0, NULL, 120, NULL),
               ('observacao', 'icone', 22, 'icone', 0, NULL, 64, NULL),
               ('observacao', 'cor', 23, 'enum', 0, NULL, NULL,
                '|verde|azul|violeta|ambar|laranja|ciano|vermelho|neutro|'),
               ('observacao', 'largura', 24, 'enum', 0, NULL, NULL,
                '|inteira|metade|terco|dois-tercos|'),
               ('observacao', 'texto', 40, 'markdown', 1, NULL, 8000, NULL),
               ('observacao', 'base', 50, 'texto', 1, NULL, 200, NULL),
               ('observacao', 'acao', 60, 'texto', 0, NULL, 160, NULL),
               ('observacao', 'dia', 70, 'data', 0, NULL, NULL, NULL)
    ),
    objeto (ordem_doc, prefixo, tipo, obj) AS (
        SELECT '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT 'a', 'lote.', 'lote',
               iif(json_type(j, '$.lote') = 'object', jsonb_extract(j, '$.lote'), NULL)
        FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'observacao', obj FROM importacao_obs
        UNION ALL
        SELECT 'e' || printf('%03d', e.key), 'etapas[' || e.key || '].', 'etapa',
               iif(e.type = 'object', e.value, NULL)
        FROM arquivo, jsonb_each(arquivo.j, '$.etapas') AS e
        WHERE json_type(arquivo.j, '$.etapas') = 'array' AND e.key < 4
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz',
                   CASE c.key WHEN 'lote' THEN 'a' WHEN 'observacoes' THEN 'o' WHEN 'etapas' THEN 'e'
                              ELSE '' END,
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
        FROM importacao_obs
        WHERE tipo <> 'object'

        UNION ALL
        SELECT 'e' || printf('%03d', e.key), 0, 'etapas[' || e.key || ']', 'tipo',
               'precisa ser um objeto ({ ... })'
        FROM arquivo, jsonb_each(arquivo.j, '$.etapas') AS e
        WHERE json_type(arquivo.j, '$.etapas') = 'array' AND e.key < 4 AND e.type <> 'object'

        -- O plano de etapas: cada uma termina depois de começar, vem depois da anterior na ordem do
        -- estudo (sem repetir) e começa depois que a anterior termina.
        UNION ALL
        SELECT 'e' || printf('%03d', e.key), 91, 'etapas[' || e.key || '].fim', 'regra',
               printf('"%s" vem antes do início da etapa (%s)', e.value ->> '$.fim',
                      e.value ->> '$.inicio')
        FROM arquivo, jsonb_each(arquivo.j, '$.etapas') AS e
        WHERE json_type(arquivo.j, '$.etapas') = 'array' AND e.key < 4 AND e.type = 'object'
          AND date(e.value ->> '$.inicio') IS e.value ->> '$.inicio'
          AND date(e.value ->> '$.fim') IS e.value ->> '$.fim'
          AND e.value ->> '$.fim' < e.value ->> '$.inicio'

        UNION ALL
        SELECT 'e' || printf('%03d', b.key), 92, 'etapas[' || b.key || ']', 'regra',
               iif(instr('|teoria|revisao|simulados|reta-final|', '|' || (b.value ->> '$.etapa') || '|')
                       <= instr('|teoria|revisao|simulados|reta-final|',
                                '|' || (a.value ->> '$.etapa') || '|'),
                   printf('"%s" vem depois de "%s": as etapas vão nesta ordem, sem repetir: teoria, revisao, simulados, reta-final',
                          b.value ->> '$.etapa', a.value ->> '$.etapa'),
                   printf('a etapa "%s" começa em %s, antes do fim da anterior (%s): cada etapa começa depois que a outra termina',
                          b.value ->> '$.etapa', b.value ->> '$.inicio', a.value ->> '$.fim'))
        FROM arquivo, jsonb_each(arquivo.j, '$.etapas') AS a, jsonb_each(arquivo.j, '$.etapas') AS b
        WHERE json_type(arquivo.j, '$.etapas') = 'array' AND b.key = a.key + 1 AND b.key < 4
          AND a.type = 'object' AND b.type = 'object'
          AND instr('|teoria|revisao|simulados|reta-final|', '|' || (a.value ->> '$.etapa') || '|') > 0
          AND instr('|teoria|revisao|simulados|reta-final|', '|' || (b.value ->> '$.etapa') || '|') > 0
          AND (instr('|teoria|revisao|simulados|reta-final|', '|' || (b.value ->> '$.etapa') || '|')
                   <= instr('|teoria|revisao|simulados|reta-final|',
                            '|' || (a.value ->> '$.etapa') || '|')
               OR (date(a.value ->> '$.fim') IS a.value ->> '$.fim'
                   AND date(b.value ->> '$.inicio') IS b.value ->> '$.inicio'
                   AND b.value ->> '$.inicio' <= a.value ->> '$.fim'))

        UNION ALL
        SELECT ordem_doc, 5, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz',
                   CASE r.campo WHEN 'lote' THEN 'a' WHEN 'observacoes' THEN 'o' WHEN 'etapas' THEN 'e'
                                ELSE '' END,
                   o.ordem_doc),
               r.passo, o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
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
                           iif(c.valor IS 'concurseiro-observacoes' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-observacoes"'))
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
                                WHEN c.elementos = 0 THEN json_array('vazio', 'a lista está vazia')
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
                           CASE WHEN date(c.valor) IS NOT c.valor
                                     OR c.valor NOT BETWEEN '1900-01-01' AND '2999-12-31' THEN
                                    json_array('valor',
                                               printf('"%s%s" não é uma data válida (use AAAA-MM-DD)',
                                                      substr(c.valor, 1, 40),
                                                      iif(length(c.valor) > 40, '…', '')))
                                WHEN c.nome = 'data' AND c.valor > date(:agora) THEN
                                    json_array('regra',
                                               printf('"%s" vem depois da importação (%s): a observação é sobre o que já aconteceu',
                                                      c.valor, date(:agora)))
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

        UNION ALL
        SELECT ordem_doc, 11, caminho || '.chave', 'repetido',
               printf('"%s" repete a chave de %s', chave, primeiro)
        FROM (
            SELECT ordem_doc, caminho, chave,
                   first_value(caminho) OVER mesma AS primeiro, row_number() OVER mesma AS posicao
            FROM importacao_obs
            WHERE typeof(chave) = 'text'
            WINDOW mesma AS (PARTITION BY chave ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        -- "dia" é um dia de que o plano pode falar: o dia da observação ou depois dele.
        UNION ALL
        SELECT ordem_doc, 80, caminho || '.dia', 'regra',
               printf('"%s" vem antes da data da observação (%s)', obj ->> '$.dia', obj ->> '$.data')
        FROM importacao_obs
        WHERE json_type(obj, '$.dia') = 'text' AND json_type(obj, '$.data') = 'text'
          AND date(obj ->> '$.dia') IS obj ->> '$.dia' AND date(obj ->> '$.data') IS obj ->> '$.data'
          AND obj ->> '$.dia' < obj ->> '$.data'
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 3. O que acontece com cada observação: nova, igual (mesmo conteúdo) ou diferente (recusada).
CREATE TEMP TABLE importacao_obs_estado AS
SELECT n.chave, n.caminho, n.ordem_doc, n.obj ->> '$.tipo' AS tipo, n.obj ->> '$.data' AS data,
       n.obj ->> '$.texto' AS texto, n.obj ->> '$.base' AS base, n.obj ->> '$.acao' AS acao,
       n.obj ->> '$.dia' AS dia, n.obj ->> '$.titulo' AS titulo, n.obj ->> '$.icone' AS icone,
       n.obj ->> '$.cor' AS cor, coalesce(n.obj ->> '$.largura', 'inteira') AS largura,
       CASE WHEN o.chave IS NULL THEN 'nova'
            WHEN o.cargo IS NOT (SELECT cargo FROM v_escopo) THEN 'outro_cargo'
            WHEN o.tipo = n.obj ->> '$.tipo' AND o.data = n.obj ->> '$.data'
                 AND o.texto = n.obj ->> '$.texto' AND o.base = n.obj ->> '$.base'
                 AND o.acao IS n.obj ->> '$.acao' AND o.dia IS n.obj ->> '$.dia'
                 AND o.titulo IS n.obj ->> '$.titulo' AND o.icone IS n.obj ->> '$.icone'
                 AND o.cor IS n.obj ->> '$.cor'
                 AND o.largura = coalesce(n.obj ->> '$.largura', 'inteira') THEN 'igual'
            ELSE 'diferente' END AS estado
FROM importacao_obs AS n
LEFT JOIN observacao_todos AS o ON o.chave = n.chave;

-- 4. Uma observação é registro: não se reescreve, nem passa para outro cargo (a chave vale no
--    banco inteiro).
SELECT caminho || '.chave', iif(estado = 'diferente', 'protegido', 'edital'),
       iif(estado = 'diferente',
           'a observação "' || chave || '" já existe com outro conteúdo; observação é registro do '
           || 'que o agente disse naquele dia: use outra chave para dizer outra coisa',
           printf('a observação "%s" é de outro cargo: este arquivo é do cargo "%s" (um arquivo trata de um cargo só; diga qual em "cargo")',
                  chave, (SELECT cargo FROM v_escopo)))
FROM importacao_obs_estado
WHERE estado IN ('diferente', 'outro_cargo')
ORDER BY ordem_doc
LIMIT 51;

-- 5. Gravação.
INSERT INTO ia_lote (formato, chave, autor, escrito_em, importado_em, nota)
SELECT 'observacoes', j ->> '$.lote.chave', j ->> '$.lote.autor', j ->> '$.lote.escrito_em', :agora,
       j ->> '$.lote.nota'
FROM (SELECT jsonb(:json) AS j)
WHERE EXISTS (SELECT 1 FROM importacao_obs_estado WHERE estado = 'nova');

-- A etapa que o relatório declara vai com o lote novo (sem observação nova, não há lote: o mesmo
-- relatório reimportado não muda nada).
INSERT INTO observacao_etapa_todos (lote, cargo, etapa)
SELECT (SELECT max(id) FROM ia_lote), (SELECT cargo FROM v_escopo), j ->> '$.etapa'
FROM (SELECT jsonb(:json) AS j)
WHERE json_type(j, '$.etapa') = 'text'
  AND EXISTS (SELECT 1 FROM importacao_obs_estado WHERE estado = 'nova');

-- O plano de etapas também vai com o lote novo, e troca o plano em vigor (v_etapa_plano lê o do lote
-- mais recente).
INSERT INTO etapa_plano_todos (lote, cargo, ordem, etapa, inicio, fim)
SELECT (SELECT max(id) FROM ia_lote), (SELECT cargo FROM v_escopo), e.key, e.value ->> '$.etapa',
       e.value ->> '$.inicio', e.value ->> '$.fim'
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.etapas') AS e
WHERE json_type(a.j, '$.etapas') = 'array'
  AND EXISTS (SELECT 1 FROM importacao_obs_estado WHERE estado = 'nova');

INSERT INTO observacao_todos (chave, cargo, tipo, data, texto, base, acao, dia, autor, lote,
                              importado_em, titulo, icone, cor, largura)
SELECT chave, (SELECT cargo FROM v_escopo), tipo, data, texto, base, acao, dia, jsonb(:json) ->> '$.lote.autor',
       (SELECT max(id) FROM ia_lote), :agora, titulo, icone, cor, largura
FROM importacao_obs_estado
WHERE estado = 'nova'
ORDER BY ordem_doc;

-- 6. O resultado de cada observação (o C lê e apaga temp.importacao_objeto) e o resumo dele.
CREATE TEMP TABLE importacao_objeto AS
SELECT 'observacao' AS tipo, chave, iif(estado = 'nova', 'novo', estado) AS estado,
       ordem_doc AS ordem
FROM importacao_obs_estado;

CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_objeto GROUP BY estado;

DROP TABLE temp.importacao_obs;
DROP TABLE temp.importacao_obs_estado;
