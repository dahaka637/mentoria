-- db_esquema_21.sql — escala (brain/API/banco-de-dados.md, "A árvore do edital"): as leituras
-- deixam de crescer com o acervo inteiro.
--
-- 1. A árvore do edital gravada. Até a v20, v_item era uma CTE recursiva refeita a cada consulta,
--    e "o item K e os abaixo dele" era a junção x = K OR x entre 'K/' e 'K0', que impede o
--    planejador de começar pelo índice: com 5 mil questões a Evolução levava dezenas de segundos.
--    Agora cada item tem a linha dele em item_arvore (matéria, assunto, nível, posição, rótulo e se
--    é tópico) e os pares (item, ancestral) em item_ancestral, com o próprio item na distância 0.
--    Quem as mantém são gatilhos em item (o único escritor é a importação do edital, que reescreve
--    o cargo inteiro, pais antes dos filhos): incluir um item calcula a linha dele pela do pai;
--    apagar tira as dele e devolve ao pai o "tópico" se ele ficou sem filhos; renomear refaz o
--    rótulo do ramo; mover um item (chave, cargo, pai ou ordem) é recusado.
--    Os pares (item, questão) também ficam gravados, em questao_ancestral (gatilhos em
--    questao_item e em item).
-- 2. As visões que desciam a árvore ou a recalculavam passam a ler essas tabelas, com as mesmas
--    colunas (v_item e v_bateria ganham colunas no fim): v_item, v_questao_local, v_questao_item
--    (sobre a visão nova v_item_questao, os pares item × questão), v_revisao_item, v_bloco_topico,
--    v_ponto_critico, v_tentativa; v_questao lê as tentativas pelo índice de cada questão (antes
--    agregava todas) e o json ganha "imagens"; v_bateria pega a primeira tentativa de cada questão
--    na bateria pela bateria (a visão nova v_bateria_primeira), sem numerar todas as tentativas do
--    banco. Nova: v_acervo, o acervo do edital com cada questão uma vez.
--    Uma ligação a um item que não existe mais (o edital reimportado sem ele) não conta em
--    nenhum item; a principal assim aparece em v_questao_sem_item, como antes.
-- 3. questao_versao e crono_dia_versao_todos viram tabelas com rowid: o conteúdo de cada linha
--    passa de 1 KB, e numa tabela sem rowid cada linha assim ocupa uma página de transbordo
--    quase vazia (no acervo grande do diagnóstico, 52 MB sem uso em 79 MB). Ninguém as referencia
--    por chave estrangeira; a visão de escopo crono_dia_versao continua a mesma.
-- 4. nota.palavras: o número de palavras do markdown, gravado na importação (palavras() é do
--    programa e só roda em instrução direta; a lista de notas o calculava a cada leitura).

-- ---- 1. A árvore -------------------------------------------------------------------------------

CREATE TABLE item_arvore (
    item    TEXT PRIMARY KEY,
    cargo   TEXT NOT NULL,
    materia TEXT NOT NULL,   -- o ancestral de nível 1 (a própria matéria no nível 1)
    assunto TEXT,            -- o de nível 2 (o próprio item no nível 2); NULL na matéria
    nivel   INTEGER NOT NULL CHECK (nivel BETWEEN 1 AND 9),
    pos     TEXT NOT NULL,   -- as ordens do caminho, "00000.00003.00001": a ordem do edital
    rotulo  TEXT NOT NULL,   -- os nomes do caminho sem a matéria, com " › " (a matéria: o nome)
    topico  INTEGER NOT NULL CHECK (topico IN (0, 1)) -- sem filhos: o marcável
) STRICT, WITHOUT ROWID;

-- Sem índice por cargo, de propósito: sem estatísticas (o banco não roda ANALYZE), o planejador
-- acha que "cargo = ?" num índice devolve poucas linhas e passa a percorrer a árvore inteira do
-- cargo para cada questão; a árvore sempre se lê pela chave do item (e v_item, que lê a do cargo,
-- percorre poucos milhares de linhas).

CREATE TABLE item_ancestral (
    item      TEXT NOT NULL,
    ancestral TEXT NOT NULL,
    distancia INTEGER NOT NULL CHECK (distancia BETWEEN 0 AND 8),
    PRIMARY KEY (item, ancestral)
) STRICT, WITHOUT ROWID;

-- "Os itens abaixo de K": WHERE ancestral = K.
CREATE INDEX item_ancestral_ancestral ON item_ancestral (ancestral, item);

INSERT INTO item_arvore (item, cargo, materia, assunto, nivel, pos, rotulo, topico)
WITH RECURSIVE
    a (chave, cargo, materia, assunto, nivel, pos, rotulo) AS (
        SELECT chave, cargo, chave, NULL, 1, printf('%05d', ordem), nome
        FROM item
        WHERE pai IS NULL
        UNION ALL
        SELECT i.chave, i.cargo, a.materia, iif(a.nivel = 1, i.chave, a.assunto), a.nivel + 1,
               a.pos || printf('.%05d', i.ordem),
               iif(a.nivel = 1, i.nome, a.rotulo || ' › ' || i.nome)
        FROM item AS i
        JOIN a ON i.pai = a.chave
    )
SELECT chave, cargo, materia, assunto, nivel, pos, rotulo,
       NOT EXISTS (SELECT 1 FROM item AS f WHERE f.pai = a.chave)
FROM a;

INSERT INTO item_ancestral (item, ancestral, distancia)
WITH RECURSIVE
    s (item, ancestral, distancia) AS (
        SELECT item, item, 0 FROM item_arvore
        UNION ALL
        SELECT s.item, i.pai, s.distancia + 1
        FROM s
        JOIN item AS i ON i.chave = s.ancestral
        WHERE i.pai IS NOT NULL
    )
SELECT item, ancestral, distancia FROM s;

-- Os pares (item, questão): cada questão com cada item a que ela pertence, os ligados a ela e os
-- acima deles, uma vez cada (a questão ligada a dois tópicos de um assunto é um par só com ele).
-- Mantidos pelos gatilhos de questao_item e pelos de item (um gatilho por evento, porque a ordem
-- entre gatilhos do mesmo evento não é garantida): uma ligação nova soma os
-- ancestrais do item; uma que sai tira os que nenhuma outra ligação da questão alcança; um item
-- novo soma os pares das questões ligadas a ele; um que sai tira os que dependiam dele.
CREATE TABLE questao_ancestral (
    ancestral TEXT NOT NULL,
    questao   TEXT NOT NULL,
    PRIMARY KEY (ancestral, questao)
) STRICT, WITHOUT ROWID;

CREATE INDEX questao_ancestral_questao ON questao_ancestral (questao);

INSERT INTO questao_ancestral (ancestral, questao)
SELECT DISTINCT a.ancestral, qi.questao
FROM questao_item AS qi
JOIN item_ancestral AS a ON a.item = qi.item;

CREATE TRIGGER item_arvore_inclui AFTER INSERT ON item
BEGIN
    SELECT RAISE(ABORT, 'item sem o pai na árvore do edital')
    WHERE NEW.pai IS NOT NULL AND NOT EXISTS (SELECT 1 FROM item_arvore WHERE item = NEW.pai);
    INSERT INTO item_arvore (item, cargo, materia, assunto, nivel, pos, rotulo, topico)
    SELECT NEW.chave, NEW.cargo, coalesce(p.materia, NEW.chave),
           iif(p.item IS NULL, NULL, iif(p.nivel = 1, NEW.chave, p.assunto)),
           coalesce(p.nivel, 0) + 1,
           iif(p.item IS NULL, '', p.pos || '.') || printf('%05d', NEW.ordem),
           iif(p.item IS NULL OR p.nivel = 1, NEW.nome, p.rotulo || ' › ' || NEW.nome),
           NOT EXISTS (SELECT 1 FROM item WHERE pai = NEW.chave)
    FROM (SELECT 1) LEFT JOIN item_arvore AS p ON p.item = NEW.pai;
    UPDATE item_arvore SET topico = 0 WHERE item = NEW.pai AND topico;
    INSERT INTO item_ancestral (item, ancestral, distancia)
    SELECT NEW.chave, NEW.chave, 0
    UNION ALL
    SELECT NEW.chave, ancestral, distancia + 1 FROM item_ancestral WHERE item = NEW.pai;
    -- As questões já ligadas a ele (a reimportação do edital recria os itens): os pares dos
    -- ancestrais dele (questao_ancestral, abaixo).
    INSERT OR IGNORE INTO questao_ancestral (ancestral, questao)
    SELECT a.ancestral, qi.questao
    FROM questao_item AS qi
    JOIN item_ancestral AS a ON a.item = NEW.chave
    WHERE qi.item = NEW.chave;
END;

CREATE TRIGGER item_arvore_apaga AFTER DELETE ON item
BEGIN
    DELETE FROM item_arvore WHERE item = OLD.chave;
    DELETE FROM item_ancestral WHERE item = OLD.chave;
    UPDATE item_arvore SET topico = 1
    WHERE item = OLD.pai AND NOT topico AND NOT EXISTS (SELECT 1 FROM item WHERE pai = OLD.pai);
    -- Os pares que dependiam dele: os do próprio item e, das questões ligadas a ele, os que
    -- nenhuma outra ligação alcança (depois de tirar os ancestrais dele, acima).
    DELETE FROM questao_ancestral WHERE ancestral = OLD.chave;
    DELETE FROM questao_ancestral
    WHERE questao IN (SELECT questao FROM questao_item WHERE item = OLD.chave)
      AND NOT EXISTS (SELECT 1 FROM questao_item AS qi
                      JOIN item_ancestral AS a ON a.item = qi.item
                      WHERE qi.questao = questao_ancestral.questao
                        AND a.ancestral = questao_ancestral.ancestral);
END;

CREATE TRIGGER item_arvore_move BEFORE UPDATE OF chave, cargo, pai, ordem ON item
WHEN NEW.chave IS NOT OLD.chave OR NEW.cargo IS NOT OLD.cargo OR NEW.pai IS NOT OLD.pai
  OR NEW.ordem IS NOT OLD.ordem
BEGIN
    SELECT RAISE(ABORT, 'a árvore do edital só muda pela importação, que reescreve o cargo');
END;

CREATE TRIGGER item_arvore_nome AFTER UPDATE OF nome ON item WHEN NEW.nome IS NOT OLD.nome
BEGIN
    UPDATE item_arvore
    SET rotulo = (SELECT group_concat(i.nome, ' › ' ORDER BY x.nivel)
                  FROM item_ancestral AS a
                  JOIN item_arvore AS x ON x.item = a.ancestral
                  JOIN item AS i ON i.chave = a.ancestral
                  WHERE a.item = item_arvore.item AND (x.nivel >= 2 OR item_arvore.nivel = 1))
    WHERE item IN (SELECT item FROM item_ancestral WHERE ancestral = NEW.chave);
END;

CREATE TRIGGER questao_ancestral_inclui AFTER INSERT ON questao_item
BEGIN
    INSERT OR IGNORE INTO questao_ancestral (ancestral, questao)
    SELECT ancestral, NEW.questao FROM item_ancestral WHERE item = NEW.item;
END;

CREATE TRIGGER questao_ancestral_apaga AFTER DELETE ON questao_item
BEGIN
    DELETE FROM questao_ancestral
    WHERE questao = OLD.questao
      AND ancestral IN (SELECT ancestral FROM item_ancestral WHERE item = OLD.item)
      AND NOT EXISTS (SELECT 1 FROM questao_item AS qi
                      JOIN item_ancestral AS a ON a.item = qi.item
                      WHERE qi.questao = OLD.questao AND a.ancestral = questao_ancestral.ancestral);
END;

CREATE TRIGGER questao_ancestral_muda AFTER UPDATE OF questao, item ON questao_item
WHEN NEW.questao IS NOT OLD.questao OR NEW.item IS NOT OLD.item
BEGIN
    DELETE FROM questao_ancestral
    WHERE questao = OLD.questao
      AND ancestral IN (SELECT ancestral FROM item_ancestral WHERE item = OLD.item)
      AND NOT EXISTS (SELECT 1 FROM questao_item AS qi
                      JOIN item_ancestral AS a ON a.item = qi.item
                      WHERE qi.questao = OLD.questao AND a.ancestral = questao_ancestral.ancestral);
    INSERT OR IGNORE INTO questao_ancestral (ancestral, questao)
    SELECT ancestral, NEW.questao FROM item_ancestral WHERE item = NEW.item;
END;

-- ---- 2. As visões ------------------------------------------------------------------------------

DROP VIEW v_item;
CREATE VIEW v_item AS
SELECT t.item AS chave, i.nome, t.rotulo, i.pai, t.nivel, t.pos, t.materia, m.nome AS materia_nome,
       m.ordem AS materia_ordem, m.questoes * m.valor_centesimos AS materia_pontos, t.topico,
       mc.concluido_em AS marcado_em, t.assunto, t.cargo
FROM item_arvore AS t
JOIN item AS i ON i.chave = t.item
JOIN item AS m ON m.chave = t.materia
LEFT JOIN marcacao AS mc ON mc.item = t.item
WHERE t.cargo = (SELECT cargo FROM v_escopo);

DROP VIEW v_questao_local;
CREATE VIEW v_questao_local AS
SELECT q.chave, p.item AS principal, i.nome AS principal_nome, t.rotulo, t.pos, t.nivel,
       t.materia, m.nome AS materia_nome, m.ordem AS materia_ordem,
       m.questoes * m.valor_centesimos AS materia_pontos, t.assunto, a.nome AS assunto_nome
FROM questao AS q
JOIN questao_item AS p ON p.questao = q.chave AND p.principal
JOIN item_arvore AS t ON t.item = p.item AND t.cargo = (SELECT cargo FROM v_escopo)
JOIN item AS i ON i.chave = t.item
JOIN item AS m ON m.chave = t.materia
LEFT JOIN item AS a ON a.chave = t.assunto
WHERE q.excluido_em IS NULL;

-- Cada questão validada e viva com cada item do cargo em uso a que ela pertence: os itens ligados
-- a ela e todos os acima deles, uma vez cada (a questão ligada a dois tópicos de um assunto conta
-- uma vez no assunto e na matéria).
CREATE VIEW v_item_questao AS
SELECT qa.ancestral AS item, qa.questao
FROM questao_ancestral AS qa
JOIN item_arvore AS t ON t.item = qa.ancestral AND t.cargo = (SELECT cargo FROM v_escopo)
JOIN questao AS q ON q.chave = qa.questao
WHERE q.estado = 'validada' AND q.excluido_em IS NULL;

-- O acervo do edital em uso, cada questão uma vez (brain/API/banco-de-dados.md, "As visões e os
-- indicadores"): as validadas e vivas ligadas a algum item dele, as feitas (com ao menos uma
-- resposta), as certas na primeira tentativa e as respostas (todas as tentativas).
CREATE VIEW v_acervo AS
SELECT count(*) AS questoes, count(f.questao) AS feitas, coalesce(sum(f.certa), 0) AS primeiras_certas,
       coalesce(sum((SELECT count(*) FROM tentativa AS x WHERE x.questao = q.chave)), 0) AS respostas
FROM questao AS q
LEFT JOIN tentativa AS f ON f.questao = q.chave AND f.numero = 1
WHERE q.estado = 'validada' AND q.excluido_em IS NULL
  AND EXISTS (SELECT 1 FROM questao_ancestral AS qa
              JOIN item_arvore AS t ON t.item = qa.ancestral AND t.cargo = (SELECT cargo FROM v_escopo)
              WHERE qa.questao = q.chave);

DROP VIEW v_questao_item;
CREATE VIEW v_questao_item AS
WITH
    qs AS (
        SELECT t.questao, count(*) AS tentativas, sum(t.certa) AS acertos,
               max(t.respondida_em) AS ultima_em,
               sum(t.certa) FILTER (WHERE t.numero = 1) AS primeira_certa
        FROM tentativa AS t
        GROUP BY t.questao
    )
SELECT par.item AS chave, count(*) AS questoes, count(qs.questao) AS feitas,
       coalesce(sum(qs.primeira_certa), 0) AS primeiras_certas,
       coalesce(sum(qs.tentativas), 0) AS tentativas, coalesce(sum(qs.acertos), 0) AS acertos,
       max(qs.ultima_em) AS ultima_em
FROM v_item_questao AS par
LEFT JOIN qs ON qs.questao = par.questao
GROUP BY par.item;

DROP VIEW v_revisao_item;
CREATE VIEW v_revisao_item AS
WITH
    cobre AS (
        SELECT a.item, ni.nota, a.distancia = 0 AS propria
        FROM nota_item AS ni
        JOIN item_arvore AS t ON t.item = ni.item
        JOIN item_ancestral AS a ON a.ancestral = ni.item
        WHERE a.distancia = 0 OR t.nivel >= 2
    )
SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.nivel, vi.materia, vi.materia_nome,
       vi.materia_pontos, vi.topico, vi.marcado_em,
       count(DISTINCT c.nota) FILTER (WHERE n.excluido_em IS NULL) AS notas,
       count(DISTINCT c.nota) FILTER (WHERE n.excluido_em IS NULL AND c.propria) AS proprias,
       count(DISTINCT r.id) AS revisoes, count(DISTINCT r.nota) AS notas_revisadas,
       min(r.revisada_em) AS primeira_revisao, max(r.revisada_em) AS ultima_revisao
FROM v_item AS vi
LEFT JOIN cobre AS c ON c.item = vi.chave
LEFT JOIN nota AS n ON n.chave = c.nota
LEFT JOIN nota_revisao AS r ON r.nota = c.nota
GROUP BY vi.chave;

DROP VIEW v_bloco_topico;
CREATE VIEW v_bloco_topico AS
SELECT bi.data, bi.bloco, a.item AS topico
FROM crono_bloco_item AS bi
JOIN item_arvore AS l ON l.item = bi.item AND l.nivel >= 2
JOIN item_ancestral AS a ON a.ancestral = bi.item
JOIN item_arvore AS f ON f.item = a.item AND f.topico;

DROP VIEW v_ponto_critico;
CREATE VIEW v_ponto_critico AS
WITH
    base AS (
        SELECT loc.principal AS item, count(*) AS n, sum(t.certa) AS certas
        FROM tentativa AS t
        JOIN questao AS q ON q.chave = t.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
        JOIN v_questao_local AS loc ON loc.chave = t.questao
        WHERE t.numero = 1
        GROUP BY loc.principal
    ),
    folhas AS (
        SELECT a.ancestral AS item, count(*) AS n
        FROM item_ancestral AS a
        JOIN item_arvore AS f ON f.item = a.item AND f.topico
        GROUP BY a.ancestral
    )
SELECT b.item AS chave, vi.nome, vi.rotulo, vi.pos, vi.materia, vi.materia_nome, b.n, b.certas,
       round(100.0 * b.certas / b.n, 1) AS pct_acerto, b.n >= 5 AS amostra_suficiente,
       CAST(round((1.0 - 1.0 * b.certas / b.n) * m.valor_centesimos * m.questoes
                  * coalesce(fi.n, 0) / nullif(fm.n, 0)) AS INTEGER) AS impacto_centesimos
FROM base AS b
JOIN v_item AS vi ON vi.chave = b.item
JOIN item AS m ON m.chave = vi.materia
LEFT JOIN folhas AS fi ON fi.item = b.item
LEFT JOIN folhas AS fm ON fm.item = vi.materia;

DROP VIEW v_questao;
CREATE VIEW v_questao AS
SELECT q.chave, q.formato, q.estado, q.origem, o.nome AS origem_nome, q.versao, q.dificuldade,
       q.banca, q.ano, q.orgao, q.cargo, q.prova, q.numero, q.fonte, q.texto_base, q.validacao,
       q.validada_em, q.autor, l.chave AS lote, q.criado_em, q.alterado_em,
       loc.principal, loc.rotulo, loc.pos, loc.materia, loc.materia_nome, loc.materia_ordem,
       loc.assunto, loc.assunto_nome,
       (SELECT count(*) FROM questao_item AS i WHERE i.questao = q.chave) AS itens,
       q.estado = 'validada' AS conta,
       (SELECT count(*) FROM tentativa AS x WHERE x.questao = q.chave) AS tentativas,
       (SELECT coalesce(sum(x.certa), 0) FROM tentativa AS x WHERE x.questao = q.chave) AS acertos,
       (SELECT max(x.respondida_em) FROM tentativa AS x WHERE x.questao = q.chave) AS ultima_em,
       (SELECT x.certa FROM tentativa AS x WHERE x.questao = q.chave AND x.numero = 1)
           AS primeira_certa,
       (SELECT x.certa FROM tentativa AS x WHERE x.questao = q.chave
        ORDER BY x.numero DESC LIMIT 1) AS ultima_certa,
       m.marcada_em,
       json_patch('{}', json_object(
           'chave', q.chave, 'formato', q.formato, 'enunciado', q.enunciado,
           'texto_base', q.texto_base, 'gabarito', q.gabarito, 'explicacao', q.explicacao,
           'dificuldade', q.dificuldade, 'origem', q.origem, 'banca', q.banca, 'ano', q.ano,
           'orgao', q.orgao, 'cargo', q.cargo, 'prova', q.prova, 'numero', q.numero,
           'fonte', q.fonte, 'estado', q.estado, 'validacao', q.validacao,
           'validada_em', q.validada_em,
           'itens', json((SELECT json_group_array(i.item ORDER BY i.ordem)
                          FROM questao_item AS i WHERE i.questao = q.chave)),
           'alternativas', json((SELECT iif(count(*) = 0, NULL,
                                            json_group_array(json_object('letra', a.letra,
                                                                         'texto', a.texto,
                                                                         'explicacao', a.explicacao)
                                                             ORDER BY a.letra))
                                 FROM alternativa AS a WHERE a.questao = q.chave)),
           'imagens', json((SELECT iif(count(*) = 0, NULL,
                                       json_group_array(json_object('nome', g.nome,
                                                                    'arquivo', g.nome)
                                                        ORDER BY g.nome))
                            FROM questao_imagem AS g WHERE g.questao = q.chave)))) AS json
FROM questao AS q
JOIN v_questao_local AS loc ON loc.chave = q.chave
JOIN questao_origem AS o ON o.chave = q.origem
LEFT JOIN ia_lote AS l ON l.id = q.lote
LEFT JOIN questao_marcada AS m ON m.questao = q.chave;

-- A primeira tentativa de cada questão na bateria (o resultado dela; brain/API/banco-de-dados.md,
-- "As visões e os indicadores"), lida pela bateria (o índice tentativa_bateria): abrir uma bateria
-- não percorre as tentativas das outras.
DROP VIEW v_bateria;
CREATE VIEW v_bateria_primeira AS
SELECT bq.bateria, bq.questao, t.certa, t.segundos, t.respondida_em
FROM bateria_questao AS bq
JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                               WHERE x.bateria = bq.bateria AND x.questao = bq.questao);

CREATE VIEW v_bateria AS
SELECT b.chave, b.titulo, b.objetivo, s.questoes, s.feitas, s.certas, s.segundos, s.primeira_em,
       s.ultima_em, iif(s.feitas = s.questoes AND s.questoes > 0, s.ultima_em, NULL) AS terminada_em,
       (SELECT cb.data FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco_data,
       (SELECT cb.bloco FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco,
       b.autor, l.chave AS lote, b.criado_em, b.alterado_em, b.cargo
FROM bateria AS b
JOIN (SELECT b2.chave,
             (SELECT count(*) FROM bateria_questao AS bq WHERE bq.bateria = b2.chave) AS questoes,
             (SELECT count(*) FROM v_bateria_primeira AS p WHERE p.bateria = b2.chave) AS feitas,
             (SELECT coalesce(sum(p.certa), 0) FROM v_bateria_primeira AS p
              WHERE p.bateria = b2.chave) AS certas,
             (SELECT coalesce(sum(p.segundos), 0) FROM v_bateria_primeira AS p
              WHERE p.bateria = b2.chave) AS segundos,
             (SELECT min(p.respondida_em) FROM v_bateria_primeira AS p
              WHERE p.bateria = b2.chave) AS primeira_em,
             (SELECT max(p.respondida_em) FROM v_bateria_primeira AS p
              WHERE p.bateria = b2.chave) AS ultima_em
      FROM bateria AS b2) AS s ON s.chave = b.chave
LEFT JOIN ia_lote AS l ON l.id = b.lote
WHERE b.excluido_em IS NULL;

-- As tentativas do cargo em uso (as das questões cuja ligação principal é de um item dele: o
-- conjunto dessas questões se monta uma vez, e cada tentativa é uma busca nele). A questão e a
-- localização dela vêm em subconsultas pela chave
-- (v_questao_local filtrada pela questão vira uma busca no índice): uma coluna que a consulta não
-- usa não custa nada (contar as respostas da semana não lê a árvore), o que uma junção externa
-- não garante numa agregação.
DROP VIEW v_tentativa;
CREATE VIEW v_tentativa AS
SELECT t.id, t.questao, t.versao, t.numero, t.numero = 1 AS primeira, t.resposta, t.certa,
       t.segundos, t.dificuldade AS dificuldade_percebida, t.contexto, t.bateria, t.sessao,
       t.respondida_em, date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
       (SELECT q.estado FROM questao AS q WHERE q.chave = t.questao) AS estado,
       (SELECT q.excluido_em IS NULL AND q.estado = 'validada' FROM questao AS q
        WHERE q.chave = t.questao) AS conta,
       (SELECT q.origem FROM questao AS q WHERE q.chave = t.questao) AS origem,
       (SELECT q.dificuldade FROM questao AS q WHERE q.chave = t.questao) AS dificuldade_estimada,
       (SELECT l.principal FROM v_questao_local AS l WHERE l.chave = t.questao) AS principal,
       (SELECT l.rotulo FROM v_questao_local AS l WHERE l.chave = t.questao) AS rotulo,
       (SELECT l.materia FROM v_questao_local AS l WHERE l.chave = t.questao) AS materia,
       (SELECT l.materia_nome FROM v_questao_local AS l WHERE l.chave = t.questao) AS materia_nome,
       (SELECT l.assunto FROM v_questao_local AS l WHERE l.chave = t.questao) AS assunto
FROM tentativa AS t
WHERE t.questao IN (SELECT e.questao FROM questao_item AS e
                    WHERE e.principal AND e.item > (SELECT cargo FROM v_escopo) || '/'
                      AND e.item < (SELECT cargo FROM v_escopo) || '0');

-- O primeiro dia da preparação no cargo em uso: o do primeiro plano, marcação no edital, resposta
-- ou material estudado (com duração, como em v_tempo_estudo), ou da primeira entrega de simulado.
-- Cada mínimo pelo índice da sua tabela (a resposta mais antiga é a primeira do índice
-- tentativa_dia que é do cargo), sem percorrer as respostas.
CREATE VIEW v_preparacao AS
SELECT min(x) AS primeiro_dia
FROM (
    SELECT min(data) AS x FROM crono_dia
    UNION ALL
    SELECT min(marcado_em) FROM v_item WHERE topico
    UNION ALL
    SELECT date((SELECT min(t.respondida_em) FROM tentativa AS t
                 WHERE t.questao IN (SELECT e.questao FROM questao_item AS e
                                     WHERE e.principal
                                       AND e.item > (SELECT cargo FROM v_escopo) || '/'
                                       AND e.item < (SELECT cargo FROM v_escopo) || '0')),
                (SELECT desvio FROM v_virada))
    UNION ALL
    SELECT date(min(f.estudado_em), (SELECT desvio FROM v_virada))
    FROM material_feito AS f
    JOIN material AS m ON m.chave = f.material
    WHERE m.segundos IS NOT NULL
      AND m.item > (SELECT cargo FROM v_escopo) || '/' AND m.item < (SELECT cargo FROM v_escopo) || '0'
    UNION ALL
    SELECT min(dia) FROM v_simulado_sessao
);

-- ---- 3. Versões com rowid ----------------------------------------------------------------------

CREATE TABLE questao_versao_nova (
    questao     TEXT NOT NULL REFERENCES questao (chave),
    versao      INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    formato     TEXT NOT NULL CHECK (formato IN ('multipla', 'certo_errado')),
    gabarito    TEXT NOT NULL CHECK (gabarito IN ('A', 'B', 'C', 'D', 'E', 'certo', 'errado')),
    conteudo    TEXT NOT NULL CHECK (json_valid(conteudo)),
    motivo      TEXT,
    autor       TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote        INTEGER REFERENCES ia_lote (id),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    PRIMARY KEY (questao, versao)
) STRICT;

INSERT INTO questao_versao_nova (questao, versao, formato, gabarito, conteudo, motivo, autor, lote,
                                 alterado_em)
SELECT questao, versao, formato, gabarito, conteudo, motivo, autor, lote, alterado_em
FROM questao_versao
ORDER BY questao, versao;

DROP TABLE questao_versao;
ALTER TABLE questao_versao_nova RENAME TO questao_versao;

-- A tabela dos dias é pequena e citada pela visão de escopo, que v_dia cita: trocar de nome com
-- uma visão quebrada falha, então ela passa por uma cópia temporária e volta com o mesmo nome.
CREATE TEMP TABLE migracao_dia_versao AS SELECT * FROM crono_dia_versao_todos;
DROP TABLE crono_dia_versao_todos;

CREATE TABLE crono_dia_versao_todos (
    cargo           TEXT NOT NULL,
    data            TEXT NOT NULL CHECK (date(data) IS data),
    substituida_por INTEGER NOT NULL REFERENCES crono_plano (id),
    plano           INTEGER NOT NULL REFERENCES crono_plano (id),
    conteudo        TEXT NOT NULL CHECK (json_valid(conteudo)),
    PRIMARY KEY (cargo, data, substituida_por)
) STRICT;

INSERT INTO crono_dia_versao_todos (cargo, data, substituida_por, plano, conteudo)
SELECT cargo, data, substituida_por, plano, conteudo
FROM temp.migracao_dia_versao
ORDER BY cargo, data, substituida_por;

DROP TABLE temp.migracao_dia_versao;

-- ---- 4. As palavras de cada nota ---------------------------------------------------------------

ALTER TABLE nota ADD COLUMN palavras INTEGER NOT NULL DEFAULT 0 CHECK (palavras >= 0);
UPDATE nota SET palavras = palavras(markdown);

PRAGMA user_version = 21;
