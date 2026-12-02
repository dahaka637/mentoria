-- db_esquema_13.sql — migração 13: o tempo de estudo. A sessão de foco (o cronômetro do menu) saiu
-- do app; o tempo estudado passa a ser estimado pelo que foi feito. sessao_foco fica como
-- histórico: o app não grava mais nela, e as visões que a leem (v_bloco, v_dia, v_topico,
-- v_andamento_materia, v_andamento_semana, v_tempo) seguem valendo para o passado.
--
-- v_tempo_estudo: uma linha por coisa feita, no dia de estudo dela (a virada de v_virada):
--   material: a duração (material.segundos) de cada material marcado como estudado, no dia da
--             marcação (a caixa "Estudado"); sem duração conhecida (um PDF, um artigo), não entra;
--   questao:  os segundos de cada resposta de treino (as baterias e o treino livre de Questões),
--             até 10 minutos por resposta: mais que isso é o app aberto sem uso (uma questão
--             esquecida na tela grava até um dia inteiro), não estudo;
--   simulado: o tempo de cada sessão de simulado entregue e não resetada (as respostas dela, com
--             contexto 'simulado', não entram de novo).
-- chave: o material, a questão ou o simulado; sessao: a sessão do simulado; item: o item do edital
-- do material (as questões e os simulados ficam sem: v_tentativa e v_simulado_resposta dizem a
-- matéria deles); bateria: a bateria da resposta, quando há.

CREATE VIEW v_tempo_estudo AS
SELECT 'material' AS origem, m.chave, NULL AS sessao, f.estudado_em AS instante,
       date(f.estudado_em, (SELECT desvio FROM v_virada)) AS dia, m.segundos, m.item,
       NULL AS bateria
FROM material_feito AS f
JOIN material AS m ON m.chave = f.material
WHERE m.segundos IS NOT NULL
UNION ALL
SELECT 'questao', t.questao, NULL, t.respondida_em,
       date(t.respondida_em, (SELECT desvio FROM v_virada)), min(t.segundos, 600), NULL, t.bateria
FROM tentativa AS t
WHERE t.contexto = 'treino'
UNION ALL
SELECT 'simulado', s.simulado, s.sessao, s.entregue_em, s.dia, s.segundos, NULL, NULL
FROM v_simulado_sessao AS s;

-- O tempo de estudo de cada bloco do plano: o dos materiais dele já estudados (em qualquer dia),
-- o das respostas de treino das baterias dele (até 10 minutos cada, como acima) e o das sessões
-- entregues do simulado dele. Um material ou uma bateria em dois blocos conta nos dois (é o tempo
-- de cada um).
CREATE VIEW v_bloco_tempo AS
SELECT b.data, b.chave AS bloco,
       coalesce((SELECT sum(m.segundos)
                 FROM crono_bloco_material AS bm
                 JOIN material AS m ON m.chave = bm.material
                 JOIN material_feito AS f ON f.material = m.chave
                 WHERE bm.data = b.data AND bm.bloco = b.chave), 0)
       + coalesce((SELECT sum(min(t.segundos, 600))
                   FROM crono_bloco_bateria AS bb
                   JOIN tentativa AS t ON t.bateria = bb.bateria AND t.contexto = 'treino'
                   WHERE bb.data = b.data AND bb.bloco = b.chave), 0)
       + coalesce((SELECT sum(s.segundos)
                   FROM v_simulado_sessao AS s
                   WHERE s.simulado = b.simulado), 0) AS segundos
FROM crono_bloco AS b;

PRAGMA user_version = 13;
