-- Migração 54 — o tempo de escrita das discursivas avulsas é tempo de estudo.
--
-- O tempo de estudo (`v_tempo_estudo`, uma linha por entrada, e `v_tempo_estudo_dia`, a soma do
-- dia) juntava os materiais com duração, o treino das objetivas (até 10 minutos por resposta) e os
-- simulados entregues; a discursiva respondida fora de um simulado guardava o tempo de escrita
-- (`discursiva_resposta.segundos`) e não entrava nas horas da Evolução, no calendário nem no
-- `dia` da ferramenta. Entra agora, com a origem `discursiva`, no dia de estudo da entrega, até 2
-- horas por resposta (o limite das redações longas; a folha aberta parada não vira tarde de
-- estudo). A do simulado já está na sessão: só as sem sessão. As colunas das duas visões são as
-- mesmas; `v_tempo_estudo_dia` continua igual à soma de `v_tempo_estudo` por dia.

DROP VIEW v_tempo_estudo_dia;
DROP VIEW v_tempo_estudo;

-- v_tempo_estudo: migração 13, 18, 22, 26, 54
CREATE VIEW v_tempo_estudo AS
SELECT 'material' AS origem, m.chave, NULL AS sessao, f.estudado_em AS instante,
       date(f.estudado_em, (SELECT desvio FROM v_virada)) AS dia, m.segundos, m.item,
       NULL AS bateria
FROM material_feito AS f
CROSS JOIN material AS m ON m.chave = f.material
WHERE m.segundos IS NOT NULL
  AND m.item > (SELECT cargo FROM v_escopo) || '/' AND m.item < (SELECT cargo FROM v_escopo) || '0'
UNION ALL
SELECT 'questao', t.questao, NULL, t.respondida_em,
       date(t.respondida_em, (SELECT desvio FROM v_virada)), min(t.segundos, 600), NULL, t.bateria
FROM tentativa AS t
WHERE t.contexto = 'treino'
  AND t.questao IN (SELECT p.questao FROM questao_item AS p
                    WHERE p.principal AND p.item > (SELECT cargo FROM v_escopo) || '/'
                      AND p.item < (SELECT cargo FROM v_escopo) || '0')
UNION ALL
SELECT 'discursiva', r.discursiva, NULL, r.enviada_em,
       date(r.enviada_em, (SELECT desvio FROM v_virada)), min(r.segundos, 7200), NULL, NULL
FROM discursiva_resposta AS r
CROSS JOIN discursiva_item AS p ON p.discursiva = r.discursiva AND p.principal
WHERE r.sessao IS NULL
  AND p.item > (SELECT cargo FROM v_escopo) || '/' AND p.item < (SELECT cargo FROM v_escopo) || '0'
UNION ALL
SELECT 'simulado', s.simulado, s.sessao, s.entregue_em, s.dia, s.segundos, NULL, NULL
FROM v_simulado_sessao AS s;

-- v_tempo_estudo_dia: migração 26, 31, 54
CREATE VIEW v_tempo_estudo_dia AS
SELECT dia, sum(segundos) AS segundos
FROM (SELECT dia, segundos FROM resumo_simulado_dia
      WHERE cargo = (SELECT cargo FROM v_escopo)
      UNION ALL
      SELECT dia, segundos_treino FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND treinos > 0
      UNION ALL
      SELECT dia, segundos_material FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0
      UNION ALL
      SELECT date(r.enviada_em, (SELECT desvio FROM v_virada)), min(r.segundos, 7200)
      FROM discursiva_resposta AS r
      CROSS JOIN discursiva_item AS p ON p.discursiva = r.discursiva AND p.principal
      WHERE r.sessao IS NULL
        AND p.item > (SELECT cargo FROM v_escopo) || '/'
        AND p.item < (SELECT cargo FROM v_escopo) || '0')
GROUP BY dia;

PRAGMA user_version = 54;
