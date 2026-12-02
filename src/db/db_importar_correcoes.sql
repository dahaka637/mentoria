-- db_importar_correcoes.sql — importação das correções do agente, no formato
-- "concurseiro-correcoes" (brain/API/conteudo/discursivas.md, "O formato das correções"): para cada
-- resposta discursiva do dono, o veredito, a nota, o resumo, a nota de cada critério, os
-- apontamentos ancorados em trechos da resposta e o documento livre.
--
-- db_import_correcoes roda estas instruções em ordem, numa transação (BEGIN IMMEDIATE), com :json
-- ligado ao texto do arquivo (já conferido em C) e :agora à hora local da importação. Só as
-- validações (2 e 3) devolvem linhas: as falhas (caminho, código, motivo), até 51 na ordem do
-- arquivo; nesse caso nada mais roda e a transação é desfeita. No fim ficam temp.importacao_objeto
-- e temp.importacao_resumo.
--
-- O apontamento cita o trecho da resposta como ele está no texto; a importação acha onde (o byte
-- do começo e do fim). Um trecho que se repete escolhe a vez pela `ocorrencia` (1 = a primeira) ou
-- pela `linha` da folha (as linhas como o dono as viu, discursiva_resposta.linhas). Reimportar a
-- correção de uma resposta a troca inteira. Limites: 50 correções por arquivo, 12 critérios e 60
-- apontamentos por correção.

-- 1. Os objetos do arquivo: as correções, os critérios e os apontamentos.
CREATE TEMP TABLE importacao_correcao AS
SELECT 'c' || printf('%03d', e.key) AS ordem_doc, 'correcoes[' || e.key || ']' AS caminho,
       e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
FROM (SELECT jsonb(:json) AS j) AS a, jsonb_each(a.j, '$.correcoes') AS e
WHERE json_type(a.j, '$.correcoes') = 'array' AND e.key < 50;

CREATE TEMP TABLE importacao_correcao_criterio AS
SELECT c.ordem_doc || printf('k%02d', e.key) AS ordem_doc,
       c.caminho || '.criterios[' || e.key || ']' AS caminho, c.ordem AS correcao,
       e.key + 1 AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
FROM importacao_correcao AS c, jsonb_each(c.obj, '$.criterios') AS e
WHERE json_type(c.obj, '$.criterios') = 'array' AND e.key < 12;

CREATE TEMP TABLE importacao_apontamento AS
SELECT c.ordem_doc || printf('p%02d', e.key) AS ordem_doc,
       c.caminho || '.apontamentos[' || e.key || ']' AS caminho, c.ordem AS correcao,
       e.key AS ordem, e.type AS tipo, iif(e.type = 'object', e.value, NULL) AS obj
FROM importacao_correcao AS c, jsonb_each(c.obj, '$.apontamentos') AS e
WHERE json_type(c.obj, '$.apontamentos') = 'array' AND e.key < 60;

-- 2. Validação da forma, campo a campo contra a tabela `regra`.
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
               ('raiz', 'autor', 3, 'autor', 1, NULL, NULL),
               ('raiz', 'cargo', 4, 'cargo', 0, NULL, NULL),
               ('raiz', 'correcoes', 0, 'lista', 1, NULL, 50),
               ('correcao', 'resposta', 1, 'inteiro', 1, 1, 9007199254740991),
               ('correcao', 'veredito', 2, 'veredito', 0, NULL, NULL),
               ('correcao', 'nota', 3, 'decimal', 0, 0, 1000),
               ('correcao', 'nota_max', 4, 'decimal', 0, 0.01, 1000),
               ('correcao', 'resumo', 5, 'texto', 0, NULL, 300),
               ('correcao', 'criterios', 6, 'lista', 0, NULL, 12),
               ('correcao', 'apontamentos', 7, 'lista', 0, NULL, 60),
               ('correcao', 'documento', 8, 'markdown', 1, NULL, 60000),
               ('criterio', 'nome', 1, 'texto', 1, NULL, 80),
               ('criterio', 'nota', 2, 'decimal', 1, 0, 1000),
               ('criterio', 'max', 3, 'decimal', 1, 0.01, 1000),
               ('criterio', 'comentario', 4, 'texto', 0, NULL, 1000),
               ('apontamento', 'numero', 1, 'inteiro', 1, 1, 60),
               ('apontamento', 'tipo', 2, 'tipo', 1, NULL, NULL),
               ('apontamento', 'trecho', 3, 'trecho', 1, NULL, 1000),
               ('apontamento', 'ocorrencia', 4, 'inteiro', 0, 1, 200),
               ('apontamento', 'linha', 5, 'inteiro', 0, 1, 300),
               ('apontamento', 'categoria', 6, 'texto', 0, NULL, 40),
               ('apontamento', 'titulo', 7, 'texto', 1, NULL, 100),
               ('apontamento', 'comentario', 8, 'markdown', 0, NULL, 4000),
               ('apontamento', 'sugestao', 9, 'texto', 0, NULL, 1000)
    ),
    objeto (ordem_doc, prefixo, tipo, obj) AS (
        SELECT '', '', 'raiz', iif(json_type(j) = 'object', j, NULL) FROM arquivo
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'correcao', obj FROM importacao_correcao
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'criterio', obj FROM importacao_correcao_criterio
        UNION ALL
        SELECT ordem_doc, caminho || '.', 'apontamento', obj FROM importacao_apontamento
    ),
    campo (ordem_doc, objeto, elementos, nome, caminho, tipo, valor) AS MATERIALIZED (
        SELECT iif(o.tipo = 'raiz', iif(c.key = 'correcoes', 'c', ''), o.ordem_doc), o.tipo,
               iif(c.type = 'array', json_array_length(c.value), NULL), c.key, o.prefixo || c.key,
               c.type, c.atom
        FROM objeto AS o, jsonb_each(o.obj) AS c
    ),
    falha (ordem_doc, passo, caminho, codigo, motivo) AS (
        SELECT '', 0, '', 'arquivo', 'o arquivo precisa ser um objeto JSON ({ ... })'
        FROM arquivo
        WHERE json_type(j) <> 'object'

        UNION ALL
        SELECT ordem_doc, 0, caminho, 'tipo', 'precisa ser um objeto ({ ... })'
        FROM (SELECT ordem_doc, caminho, tipo FROM importacao_correcao
              UNION ALL SELECT ordem_doc, caminho, tipo FROM importacao_correcao_criterio
              UNION ALL SELECT ordem_doc, caminho, tipo FROM importacao_apontamento)
        WHERE tipo <> 'object'

        UNION ALL
        SELECT ordem_doc, 5, caminho, 'repetido', 'o campo aparece mais de uma vez'
        FROM campo
        GROUP BY ordem_doc, caminho
        HAVING count(*) > 1

        UNION ALL
        SELECT iif(o.tipo = 'raiz', iif(r.campo = 'correcoes', 'c', ''), o.ordem_doc), r.passo,
               o.prefixo || r.campo, 'ausente', 'campo obrigatório ausente'
        FROM objeto AS o
        JOIN regra AS r ON r.objeto = o.tipo AND r.obrigatorio
        WHERE o.obj IS NOT NULL AND json_type(o.obj, '$.' || r.campo) IS NULL

        UNION ALL
        SELECT ordem_doc, passo, caminho, par ->> 0, par ->> 1
        FROM (
            SELECT c.ordem_doc, coalesce(r.passo, 6) AS passo, c.caminho,
                   CASE
                       WHEN r.tipo IS NULL THEN json_array('desconhecido', 'campo desconhecido')
                       WHEN r.tipo = 'formato' THEN
                           iif(c.valor IS 'concurseiro-correcoes' AND c.tipo = 'text', NULL,
                               json_array('formato', 'precisa ser "concurseiro-correcoes"'))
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
                       WHEN r.tipo = 'inteiro' THEN
                           CASE WHEN c.tipo <> 'integer' THEN
                                    json_array('tipo', 'precisa ser um número inteiro')
                                WHEN c.valor NOT BETWEEN r.minimo AND r.maximo THEN
                                    json_array('valor',
                                               printf('%s está fora da faixa (%d a %d)', c.valor,
                                                      r.minimo, r.maximo))
                           END
                       WHEN r.tipo = 'decimal' THEN
                           CASE WHEN c.tipo NOT IN ('integer', 'real') THEN
                                    json_array('tipo', 'precisa ser um número (8 ou 8.5)')
                                WHEN c.valor < r.minimo OR c.valor > r.maximo THEN
                                    json_array('valor',
                                               printf('%s está fora da faixa (%g a %g)', c.valor,
                                                      r.minimo, r.maximo))
                                WHEN abs(c.valor * 100 - round(c.valor * 100)) > 0.000001 THEN
                                    json_array('valor',
                                               printf('%s tem mais de duas casas decimais',
                                                      c.valor))
                           END
                       WHEN c.tipo <> 'text' THEN json_array('tipo', 'precisa ser um texto')
                       WHEN r.tipo = 'cargo' THEN
                           iif(EXISTS (SELECT 1 FROM cargo WHERE chave = c.valor), NULL,
                               json_array('referencia',
                                          printf('"%s" não é um cargo de edital importado',
                                                 substr(c.valor, 1, 60))))
                       WHEN r.tipo = 'autor' THEN
                           iif(c.valor IN ('claude', 'codex', 'gemini'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um agente (use claude, codex ou gemini)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo = 'veredito' THEN
                           iif(c.valor IN ('certa', 'parcial', 'errada'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um valor válido (use certa, parcial ou errada)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo = 'tipo' THEN
                           iif(c.valor IN ('erro', 'atencao', 'acerto', 'sugestao'), NULL,
                               json_array('valor',
                                          printf('"%s" não é um valor válido (use erro, atencao, acerto ou sugestao)',
                                                 substr(c.valor, 1, 40))))
                       WHEN r.tipo IN ('texto', 'markdown', 'trecho') THEN
                           CASE WHEN c.valor = '' THEN json_array('vazio', 'o texto está vazio')
                                WHEN instr(c.valor, char(0)) > 0
                                     OR c.valor GLOB (SELECT iif(r.tipo = 'texto', controle,
                                                                 controle_md) FROM padrao) THEN
                                    json_array('texto',
                                               iif(r.tipo = 'texto',
                                                   'o texto tem caractere de controle (quebra de linha, tabulação...)',
                                                   'o texto tem caractere de controle (só a quebra de linha e a tabulação valem)'))
                                WHEN c.valor GLOB (SELECT metade FROM padrao) THEN
                                    json_array('texto',
                                               'o texto tem um \u sem par (metade de um caractere UTF-16)')
                                WHEN r.tipo <> 'trecho'
                                     AND c.valor <> trim(c.valor, (SELECT espaco FROM padrao)
                                                                  || iif(r.tipo = 'markdown',
                                                                         char(9, 10), '')) THEN
                                    json_array('texto',
                                               'o texto tem espaço sobrando no início ou no fim')
                                WHEN length(c.valor) > r.maximo THEN
                                    json_array('tamanho',
                                               printf('o texto tem %d caracteres (máximo %d)',
                                                      length(c.valor), r.maximo))
                           END
                   END AS par
            FROM campo AS c
            LEFT JOIN regra AS r ON r.objeto = c.objeto AND r.campo = c.nome
            WHERE c.tipo <> 'null' OR r.obrigatorio IS NOT 0
        )
        WHERE par IS NOT NULL

        -- A nota e a máxima andam juntas; nenhuma nota passa da máxima.
        UNION ALL
        SELECT ordem_doc, 20, caminho || iif(json_type(obj, '$.nota') IS NULL, '.nota', '.nota_max'),
               'ausente', 'nota e nota_max andam juntas (a nota sobre a máxima: 8.5 de 10)'
        FROM importacao_correcao
        WHERE (coalesce(json_type(obj, '$.nota'), 'null') = 'null')
              <> (coalesce(json_type(obj, '$.nota_max'), 'null') = 'null')

        UNION ALL
        SELECT ordem_doc, 21, caminho || '.nota', 'regra',
               printf('a nota %s passa da máxima %s', obj ->> '$.nota', obj ->> '$.nota_max')
        FROM importacao_correcao
        WHERE json_type(obj, '$.nota') IN ('integer', 'real')
          AND json_type(obj, '$.nota_max') IN ('integer', 'real')
          AND (obj ->> '$.nota') > (obj ->> '$.nota_max')

        UNION ALL
        SELECT ordem_doc, 22, caminho || '.nota', 'regra',
               printf('a nota %s passa da máxima %s', obj ->> '$.nota', obj ->> '$.max')
        FROM importacao_correcao_criterio
        WHERE json_type(obj, '$.nota') IN ('integer', 'real')
          AND json_type(obj, '$.max') IN ('integer', 'real')
          AND (obj ->> '$.nota') > (obj ->> '$.max')

        -- A vez do trecho: pela ocorrência ou pela linha, não pelas duas.
        UNION ALL
        SELECT ordem_doc, 23, caminho || '.linha', 'regra',
               'diga a vez do trecho pela ocorrencia ou pela linha, não pelas duas'
        FROM importacao_apontamento
        WHERE coalesce(json_type(obj, '$.ocorrencia'), 'null') <> 'null'
          AND coalesce(json_type(obj, '$.linha'), 'null') <> 'null'

        -- Repetições: a mesma resposta duas vezes no arquivo; o mesmo número de apontamento.
        UNION ALL
        SELECT ordem_doc, 30, caminho || '.resposta', 'repetido',
               printf('a resposta %s já está em %s', resposta, primeiro)
        FROM (
            SELECT ordem_doc, caminho, obj ->> '$.resposta' AS resposta,
                   first_value(caminho) OVER mesma AS primeiro, row_number() OVER mesma AS posicao
            FROM importacao_correcao
            WHERE json_type(obj, '$.resposta') = 'integer'
            WINDOW mesma AS (PARTITION BY obj ->> '$.resposta' ORDER BY ordem_doc)
        )
        WHERE posicao > 1

        UNION ALL
        SELECT ordem_doc, 31, caminho || '.numero', 'repetido',
               printf('o apontamento %s já existe em %s', numero, primeiro)
        FROM (
            SELECT ordem_doc, caminho, obj ->> '$.numero' AS numero,
                   first_value(caminho) OVER mesmo AS primeiro, row_number() OVER mesmo AS posicao
            FROM importacao_apontamento
            WHERE json_type(obj, '$.numero') = 'integer'
            WINDOW mesmo AS (PARTITION BY correcao, obj ->> '$.numero' ORDER BY ordem_doc)
        )
        WHERE posicao > 1
    )
SELECT caminho, codigo, motivo
FROM falha
ORDER BY ordem_doc, passo, caminho
LIMIT 51;

-- 3. Contra o banco: a resposta existe (e não é de uma curta); cada trecho está nela, na vez
--    pedida.
CREATE TEMP TABLE importacao_ancora AS
WITH RECURSIVE
    ponto (correcao, ordem, resposta, trecho) AS (
        SELECT a.correcao, a.ordem, c.obj ->> '$.resposta', a.obj ->> '$.trecho'
        FROM importacao_apontamento AS a
        JOIN importacao_correcao AS c ON c.ordem = a.correcao
        WHERE json_type(a.obj, '$.trecho') = 'text'
    ),
    vez (correcao, ordem, texto, trecho, pos, n) AS (
        SELECT p.correcao, p.ordem, r.texto, p.trecho, instr(r.texto, p.trecho), 1
        FROM ponto AS p
        JOIN discursiva_resposta AS r ON r.id = p.resposta
        WHERE instr(r.texto, p.trecho) > 0
        UNION ALL
        SELECT correcao, ordem, texto, trecho, pos + instr(substr(texto, pos + 1), trecho), n + 1
        FROM vez
        WHERE instr(substr(texto, pos + 1), trecho) > 0 AND n < 200
    )
SELECT v.correcao, v.ordem, v.n,
       length(CAST(substr(v.texto, 1, v.pos - 1) AS BLOB)) AS inicio,
       length(CAST(substr(v.texto, 1, v.pos - 1) AS BLOB))
           + length(CAST(v.trecho AS BLOB)) AS fim
FROM vez AS v;

CREATE TEMP TABLE importacao_ancora_linha AS
SELECT a.correcao, a.ordem, a.n, a.inicio, a.fim,
       (SELECT count(*) FROM json_each(r.linhas) AS l WHERE l.value <= a.inicio) AS linha
FROM importacao_ancora AS a
JOIN importacao_correcao AS c ON c.ordem = a.correcao
JOIN discursiva_resposta AS r ON r.id = c.obj ->> '$.resposta';

SELECT c.caminho || '.resposta', 'referencia',
       printf('a resposta %s não existe (a ferramenta lista as respostas: respostas --pendentes)',
              c.obj ->> '$.resposta')
FROM importacao_correcao AS c
WHERE NOT EXISTS (SELECT 1 FROM discursiva_resposta WHERE id = c.obj ->> '$.resposta')

UNION ALL
SELECT c.caminho || '.resposta', 'regra',
       printf('a resposta %s é de uma questão "curta": o app a confere e o dono marca certa ou errada (a curta não tem correção do agente)',
              c.obj ->> '$.resposta')
FROM importacao_correcao AS c
JOIN discursiva_resposta AS r ON r.id = c.obj ->> '$.resposta'
JOIN discursiva AS d ON d.chave = r.discursiva
WHERE d.tipo = 'curta'

UNION ALL
SELECT a.caminho || '.trecho', 'referencia',
       CASE WHEN NOT EXISTS (SELECT 1 FROM importacao_ancora AS x
                             WHERE x.correcao = a.correcao AND x.ordem = a.ordem) THEN
                printf('o trecho "%s%s" não está na resposta %s (copie do texto corrido que a ferramenta mostra, exatamente, sem as quebras das linhas da folha)',
                       substr(a.obj ->> '$.trecho', 1, 60),
                       iif(length(a.obj ->> '$.trecho') > 60, '…', ''), c.obj ->> '$.resposta')
            WHEN json_type(a.obj, '$.linha') = 'integer' THEN
                printf('o trecho "%s%s" não começa na linha %s (ele está na linha %s)',
                       substr(a.obj ->> '$.trecho', 1, 60),
                       iif(length(a.obj ->> '$.trecho') > 60, '…', ''), a.obj ->> '$.linha',
                       (SELECT group_concat(linha, ', ') FROM importacao_ancora_linha AS x
                        WHERE x.correcao = a.correcao AND x.ordem = a.ordem))
            ELSE printf('o trecho "%s%s" aparece %d vez(es) na resposta (ocorrencia %s)',
                        substr(a.obj ->> '$.trecho', 1, 60),
                        iif(length(a.obj ->> '$.trecho') > 60, '…', ''),
                        (SELECT count(*) FROM importacao_ancora AS x
                         WHERE x.correcao = a.correcao AND x.ordem = a.ordem),
                        a.obj ->> '$.ocorrencia')
       END
FROM importacao_apontamento AS a
JOIN importacao_correcao AS c ON c.ordem = a.correcao
WHERE json_type(a.obj, '$.trecho') = 'text'
  AND EXISTS (SELECT 1 FROM discursiva_resposta WHERE id = c.obj ->> '$.resposta')
  AND NOT EXISTS (
      SELECT 1 FROM importacao_ancora_linha AS x
      WHERE x.correcao = a.correcao AND x.ordem = a.ordem
        AND CASE WHEN json_type(a.obj, '$.linha') = 'integer' THEN x.linha = a.obj ->> '$.linha'
                 ELSE x.n = coalesce(a.obj ->> '$.ocorrencia', 1) END)
ORDER BY 1
LIMIT 51;

-- 4. O que acontece com cada correção: nova ou trocada.
CREATE TEMP TABLE importacao_correcao_estado AS
SELECT c.ordem_doc, c.ordem, CAST(c.obj ->> '$.resposta' AS INTEGER) AS resposta, c.obj,
       iif(EXISTS (SELECT 1 FROM discursiva_correcao WHERE resposta = c.obj ->> '$.resposta'),
           'alterado', 'novo') AS estado
FROM importacao_correcao AS c;

-- 5. Gravação: a correção inteira de cada resposta (a anterior sai).
DELETE FROM discursiva_apontamento WHERE resposta IN (SELECT resposta FROM importacao_correcao_estado);
DELETE FROM discursiva_correcao_criterio
WHERE resposta IN (SELECT resposta FROM importacao_correcao_estado);
DELETE FROM discursiva_correcao WHERE resposta IN (SELECT resposta FROM importacao_correcao_estado);

INSERT INTO discursiva_correcao (resposta, veredito, nota, nota_max, resumo, documento, autor,
                                 corrigida_em)
SELECT resposta, obj ->> '$.veredito',
       iif(json_type(obj, '$.nota') IS NULL, NULL,
           CAST(round((obj ->> '$.nota') * 100) AS INTEGER)),
       iif(json_type(obj, '$.nota_max') IS NULL, NULL,
           CAST(round((obj ->> '$.nota_max') * 100) AS INTEGER)),
       obj ->> '$.resumo', obj ->> '$.documento', :json ->> '$.autor', :agora
FROM importacao_correcao_estado;

INSERT INTO discursiva_correcao_criterio (resposta, ordem, nome, nota, nota_max, comentario)
SELECT e.resposta, k.ordem, k.obj ->> '$.nome', CAST(round((k.obj ->> '$.nota') * 100) AS INTEGER),
       CAST(round((k.obj ->> '$.max') * 100) AS INTEGER), k.obj ->> '$.comentario'
FROM importacao_correcao_estado AS e
JOIN importacao_correcao_criterio AS k ON k.correcao = e.ordem;

INSERT INTO discursiva_apontamento (resposta, numero, tipo, trecho, inicio, fim, categoria, titulo,
                                    comentario, sugestao)
SELECT e.resposta, a.obj ->> '$.numero', a.obj ->> '$.tipo', a.obj ->> '$.trecho', x.inicio, x.fim,
       a.obj ->> '$.categoria', a.obj ->> '$.titulo', a.obj ->> '$.comentario',
       a.obj ->> '$.sugestao'
FROM importacao_correcao_estado AS e
JOIN importacao_apontamento AS a ON a.correcao = e.ordem
JOIN importacao_ancora_linha AS x
    ON x.correcao = a.correcao AND x.ordem = a.ordem
   AND x.n = (SELECT min(y.n) FROM importacao_ancora_linha AS y
              WHERE y.correcao = a.correcao AND y.ordem = a.ordem
                AND CASE WHEN json_type(a.obj, '$.linha') = 'integer'
                              THEN y.linha = a.obj ->> '$.linha'
                         ELSE y.n = coalesce(a.obj ->> '$.ocorrencia', 1) END);

-- 6. O resultado de cada objeto (o C lê e apaga temp.importacao_objeto) e o resumo.
CREATE TEMP TABLE importacao_objeto AS
SELECT 'correcao' AS tipo, 'discursiva-resposta/' || resposta AS chave, estado, ordem_doc AS ordem
FROM importacao_correcao_estado;

CREATE TEMP TABLE importacao_resumo AS
SELECT estado, count(*) AS n FROM importacao_objeto GROUP BY estado;

DROP TABLE temp.importacao_correcao;
DROP TABLE temp.importacao_correcao_criterio;
DROP TABLE temp.importacao_apontamento;
DROP TABLE temp.importacao_ancora;
DROP TABLE temp.importacao_ancora_linha;
DROP TABLE temp.importacao_correcao_estado;
