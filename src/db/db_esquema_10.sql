-- db_esquema_10.sql — migração 10: resetar um simulado entregue. O ícone de reset do cartão de um
-- simulado realizado descarta a sessão (descartada_em, o instante do pedido): ela sai da lista, das
-- notas e da Evolução, e o simulado volta a pendente, para ser feito de novo numa sessão nova. Nada
-- se apaga: a sessão, as respostas e as tentativas ficam no banco (uma tentativa é permanente, e as
-- do simulado descartado continuam contando no histórico das questões, como as de uma questão
-- respondida de novo no treino).
--
-- As visões que contam sessões passam a ignorar as descartadas: v_simulado (entregues e a última
-- entrega), v_simulado_sessao e v_simulado_resposta (e, por ela, v_simulado_materia). Recriadas
-- iguais às da migração 5, só com o filtro.
--
-- Roda como as anteriores: numa transação, sobre a versão 9, e termina gravando
-- PRAGMA user_version = 10.

ALTER TABLE simulado_sessao ADD COLUMN descartada_em TEXT
    CHECK (descartada_em IS NULL
           OR (entregue_em IS NOT NULL AND datetime(descartada_em) IS descartada_em));

DROP VIEW v_simulado;
DROP VIEW v_simulado_sessao;
DROP VIEW v_simulado_resposta;

-- Cada simulado vivo do cargo ativo: o tamanho, a nota máxima (a soma dos valores), o mínimo do
-- cargo, se cobre a prova inteira (cada matéria com as questões do edital) e as sessões que valem
-- (as descartadas ficam fora: um simulado resetado volta a ter 0 entregues).
CREATE VIEW v_simulado AS
WITH
    q AS (
        SELECT simulado, count(*) AS questoes, sum(valor_centesimos) AS maximo
        FROM simulado_questao
        GROUP BY simulado
    ),
    m AS (
        SELECT sq.simulado, sq.materia, count(*) AS n, i.questoes AS previstas
        FROM simulado_questao AS sq
        JOIN item AS i ON i.chave = sq.materia
        GROUP BY sq.simulado, sq.materia
    ),
    completo AS (
        SELECT s.chave AS simulado,
               (SELECT count(*) FROM item AS i
                WHERE i.cargo = s.cargo AND i.pai IS NULL AND i.questoes IS NOT NULL)
               = (SELECT count(*) FROM m WHERE m.simulado = s.chave AND m.n = m.previstas) AS cheio
        FROM simulado AS s
    ),
    sessao AS (
        SELECT simulado, count(*) FILTER (WHERE entregue_em IS NOT NULL) AS entregues,
               max(id) FILTER (WHERE entregue_em IS NULL) AS aberta,
               max(entregue_em) AS ultima_entrega
        FROM simulado_sessao
        WHERE descartada_em IS NULL
        GROUP BY simulado
    )
SELECT s.chave, s.titulo, s.prevista_em, s.duracao_min, q.questoes, q.maximo AS maximo_centesimos,
       s.minimo_centesimos, completo.cheio AS completo, coalesce(sessao.entregues, 0) AS entregues,
       sessao.aberta AS sessao_aberta, sessao.ultima_entrega, s.autor, l.chave AS lote,
       s.criado_em, s.alterado_em
FROM simulado AS s
JOIN q ON q.simulado = s.chave
JOIN completo ON completo.simulado = s.chave
LEFT JOIN sessao ON sessao.simulado = s.chave
LEFT JOIN ia_lote AS l ON l.id = s.lote
WHERE s.excluido_em IS NULL
  AND s.cargo = (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo');

-- As sessões ENTREGUES e não descartadas (a aberta não aparece: a correção é só depois da entrega),
-- com a nota guardada, o percentual e se passou do mínimo da época. dia: o dia de estudo da entrega.
CREATE VIEW v_simulado_sessao AS
SELECT ss.id AS sessao, ss.simulado, s.titulo, ss.iniciada_em, ss.entregue_em, ss.entregue_por,
       date(ss.entregue_em, (SELECT desvio FROM v_virada)) AS dia, ss.acertos, ss.erros, ss.brancas,
       ss.acertos + ss.erros + ss.brancas AS questoes, ss.nota_centesimos, ss.maximo_centesimos,
       ss.minimo_centesimos,
       round(100.0 * ss.nota_centesimos / nullif(ss.maximo_centesimos, 0), 1) AS pct_nota,
       ss.nota_centesimos >= ss.minimo_centesimos AS passou_minimo, ss.versao_calculo, ss.segundos
FROM simulado_sessao AS ss
JOIN simulado AS s ON s.chave = ss.simulado
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL;

-- Cada questão de cada sessão entregue e não descartada: o que foi marcado, se acertou (NULL = em
-- branco), o valor e o ganho. materia e valor: os gravados no simulado.
CREATE VIEW v_simulado_resposta AS
SELECT ss.id AS sessao, ss.simulado, sq.ordem, sq.questao, sq.materia, sq.valor_centesimos,
       r.resposta, coalesce(r.marcada, 0) AS marcada, coalesce(r.segundos, 0) AS segundos,
       t.certa, t.resposta IS NULL AS em_branco, coalesce(t.certa, 0) * sq.valor_centesimos AS ganho
FROM simulado_sessao AS ss
JOIN simulado_questao AS sq ON sq.simulado = ss.simulado
LEFT JOIN simulado_resposta AS r ON r.sessao = ss.id AND r.questao = sq.questao
LEFT JOIN tentativa AS t ON t.sessao = ss.id AND t.questao = sq.questao
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL;

PRAGMA user_version = 10;
