-- db_esquema_43.sql — as discursivas na prova do simulado. Elas vêm depois das objetivas
-- (simulado_discursiva, migração 42), cada uma com o valor dela em pontos. Durante a prova, o que o
-- dono escreve é um rascunho da sessão (simulado_rascunho): nada é conferido nem corrigido antes da
-- entrega. A entrega faz de cada rascunho com texto uma resposta presa à sessão
-- (discursiva_resposta.sessao; a curta é conferida ali), e o máximo da sessão passa a somar os
-- valores das discursivas (o denominador completo desde a entrega). A nota da sessão
-- (v_simulado_sessao) é a das objetivas, gravada na entrega, mais os pontos das discursivas (a
-- curta conferida; a longa, quando o agente corrige: valor × nota / máxima); enquanto alguma longa
-- espera a correção, a nota é parcial e não diz se passou do mínimo.

-- O rascunho de uma discursiva na prova aberta: o texto como está, a formatação (o JSON de
-- discursiva_resposta.formatacao), as linhas da folha da última vez que ela foi desenhada e o tempo
-- gasto nela.
CREATE TABLE simulado_rascunho (
    sessao        INTEGER NOT NULL REFERENCES simulado_sessao (id),
    discursiva    TEXT NOT NULL REFERENCES discursiva (chave),
    texto         TEXT NOT NULL CHECK (length(texto) <= 40000),
    formatacao    TEXT CHECK (formatacao IS NULL OR json_valid(formatacao)),
    linhas        TEXT NOT NULL CHECK (json_valid(linhas) AND json_type(linhas) = 'array'),
    segundos      INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em),
    PRIMARY KEY (sessao, discursiva)
) STRICT, WITHOUT ROWID;

-- Cada discursiva de cada sessão entregue: a resposta presa à sessão (nenhuma: em branco, vale 0),
-- o estado (branco, conferida, corrigida, pendente) e os pontos em centésimos (NULL: a longa
-- espera a correção).
CREATE VIEW v_simulado_sessao_discursiva AS
SELECT ss.id AS sessao, sd.discursiva, sd.ordem, sd.valor_centesimos, r.id AS resposta,
       CASE WHEN r.id IS NULL THEN 'branco'
            WHEN r.conferida IS NOT NULL THEN 'conferida'
            WHEN c.resposta IS NOT NULL THEN 'corrigida'
            ELSE 'pendente' END AS estado,
       CASE WHEN r.id IS NULL THEN 0
            WHEN r.conferida IS NOT NULL THEN iif(r.conferida = 'certa', sd.valor_centesimos, 0)
            WHEN c.resposta IS NULL THEN NULL
            WHEN c.nota_max > 0 THEN sd.valor_centesimos * c.nota / c.nota_max
            WHEN c.veredito = 'certa' THEN sd.valor_centesimos
            WHEN c.veredito = 'parcial' THEN sd.valor_centesimos / 2
            ELSE 0 END AS pontos
FROM simulado_sessao AS ss
JOIN simulado_discursiva AS sd ON sd.simulado = ss.simulado
LEFT JOIN discursiva_resposta AS r ON r.sessao = ss.id AND r.discursiva = sd.discursiva
LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id
WHERE ss.entregue_em IS NOT NULL;

-- A de db_esquema_31.sql, com a nota das discursivas somada e, no fim, a das objetivas e as
-- discursivas que esperam a correção.
DROP VIEW v_simulado_sessao;
CREATE VIEW v_simulado_sessao AS
SELECT ss.id AS sessao, ss.simulado, s.titulo, ss.iniciada_em, ss.entregue_em, ss.entregue_por,
       date(ss.entregue_em, (SELECT desvio FROM v_virada)) AS dia, ss.acertos, ss.erros, ss.brancas,
       ss.acertos + ss.erros + ss.brancas AS questoes,
       ss.nota_centesimos + coalesce(d.pontos, 0) AS nota_centesimos, ss.maximo_centesimos,
       ss.minimo_centesimos,
       round(100.0 * (ss.nota_centesimos + coalesce(d.pontos, 0))
             / nullif(ss.maximo_centesimos, 0), 1) AS pct_nota,
       iif(coalesce(d.aguardando, 0) > 0, NULL,
           ss.nota_centesimos + coalesce(d.pontos, 0) >= ss.minimo_centesimos) AS passou_minimo,
       ss.versao_calculo, ss.segundos, ss.nota_centesimos AS objetivas_centesimos,
       coalesce(d.aguardando, 0) AS discursivas_aguardando
FROM simulado_sessao AS ss
CROSS JOIN simulado AS s ON s.chave = ss.simulado
LEFT JOIN (SELECT sessao, coalesce(sum(pontos), 0) AS pontos,
                  count(*) FILTER (WHERE estado = 'pendente') AS aguardando
           FROM v_simulado_sessao_discursiva GROUP BY sessao) AS d ON d.sessao = ss.id
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL;

-- A de db_esquema_30.sql, com as discursivas: o máximo soma os valores delas, e a contagem delas
-- no fim.
DROP VIEW v_simulado;
CREATE VIEW v_simulado AS
SELECT s.chave, s.titulo, s.prevista_em, s.duracao_min,
       (SELECT count(*) FROM simulado_questao AS q WHERE q.simulado = s.chave) AS questoes,
       coalesce((SELECT sum(q.valor_centesimos) FROM simulado_questao AS q
                 WHERE q.simulado = s.chave), 0)
       + coalesce((SELECT sum(d.valor_centesimos) FROM simulado_discursiva AS d
                   WHERE d.simulado = s.chave), 0) AS maximo_centesimos,
       s.minimo_centesimos,
       -- Completo: cada matéria do cargo com questões previstas tem exatamente esse número nele.
       (SELECT count(*) FROM item AS i
        WHERE i.cargo = s.cargo AND i.pai IS NULL AND i.questoes IS NOT NULL)
       = (SELECT count(*)
          FROM (SELECT q.materia, count(*) AS n FROM simulado_questao AS q
                WHERE q.simulado = s.chave GROUP BY q.materia) AS m
          JOIN item AS i ON i.chave = m.materia
          WHERE m.n = i.questoes) AS completo,
       (SELECT count(*) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL AND x.entregue_em IS NOT NULL)
           AS entregues,
       (SELECT max(x.id) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL AND x.entregue_em IS NULL)
           AS sessao_aberta,
       (SELECT max(x.entregue_em) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL) AS ultima_entrega,
       s.autor, l.chave AS lote, s.criado_em, s.alterado_em,
       (SELECT count(*) FROM simulado_discursiva AS d WHERE d.simulado = s.chave) AS discursivas
FROM simulado AS s
LEFT JOIN ia_lote AS l ON l.id = s.lote
WHERE s.excluido_em IS NULL
  AND EXISTS (SELECT 1 FROM simulado_questao AS q WHERE q.simulado = s.chave);

PRAGMA user_version = 43;
