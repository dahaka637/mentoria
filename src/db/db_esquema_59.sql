-- Migração 59 — a v_preparacao mais leve (a leveza 2, 01/12).
--
-- O primeiro dia das revisões de nota e das discursivas respondidas saía de min(date(x, desvio)):
-- o deslocamento da virada em cada linha (4480 revisões num banco de três anos de uso) antes do
-- mínimo. Mover a data para trás um tanto fixo e cortar a hora nunca inverte a ordem, e os
-- instantes são texto ISO (o CHECK datetime(x) IS x de cada coluna): date(min(x), desvio) é o mesmo
-- dia, com uma conta só, e o mínimo das discursivas sai do índice de enviada_em. No banco de volume
-- grande, 6,4 → 2,3 ms, e a Evolução lê a visão duas vezes (direto e pela v_consistencia). Nada
-- muda no resultado nem nas colunas.

DROP VIEW v_preparacao;

-- v_preparacao: migração 21, 26, 31, 53, 59
CREATE VIEW v_preparacao AS
SELECT min(x) AS primeiro_dia
FROM (
    SELECT min(data) AS x FROM crono_dia
    UNION ALL
    SELECT min(marcado_em) FROM v_item WHERE topico
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0
    UNION ALL
    SELECT min(dia) FROM resumo_simulado_dia WHERE cargo = (SELECT cargo FROM v_escopo)
    UNION ALL
    SELECT date(min(r.revisada_em), (SELECT desvio FROM v_virada))
    FROM nota_revisao AS r
    JOIN nota_item AS p ON p.nota = r.nota AND p.principal
    JOIN item_arvore AS t ON t.item = p.item AND t.cargo = (SELECT cargo FROM v_escopo)
    UNION ALL
    SELECT date(min(r.enviada_em), (SELECT desvio FROM v_virada))
    FROM discursiva_resposta AS r
    JOIN discursiva_item AS p ON p.discursiva = r.discursiva AND p.principal
    JOIN item_arvore AS t ON t.item = p.item AND t.cargo = (SELECT cargo FROM v_escopo)
);

PRAGMA user_version = 59;
