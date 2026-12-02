-- db_esquema_40.sql — a curta é do app e do dono: o app confere na hora contra as respostas aceitas
-- e o dono, quando acha que a conferência errou, marca a resposta como certa ou errada; o agente
-- não corrige a curta. A curta respondida está conferida (certa ou errada) e conta como feita no
-- bloco do Cronograma; nunca espera a correção.

-- ajustada_em: quando o dono marcou a conferência à mão (NULL: a do app).
ALTER TABLE discursiva_resposta ADD COLUMN ajustada_em TEXT
    CHECK (datetime(ajustada_em) IS ajustada_em);

-- As correções que o agente já gravou em curtas viram a conferência (o veredito dele, certa ou
-- errada, como um ajuste), e saem: a curta não tem mais correção.
UPDATE discursiva_resposta AS r
SET conferida = c.veredito, ajustada_em = c.corrigida_em
FROM discursiva_correcao AS c
JOIN discursiva AS d ON d.tipo = 'curta'
WHERE c.resposta = r.id AND d.chave = r.discursiva AND c.veredito IN ('certa', 'errada');

DELETE FROM discursiva_apontamento
WHERE resposta IN (SELECT r.id FROM discursiva_resposta AS r
                   JOIN discursiva AS d ON d.chave = r.discursiva WHERE d.tipo = 'curta');
DELETE FROM discursiva_correcao_criterio
WHERE resposta IN (SELECT r.id FROM discursiva_resposta AS r
                   JOIN discursiva AS d ON d.chave = r.discursiva WHERE d.tipo = 'curta');
DELETE FROM discursiva_correcao
WHERE resposta IN (SELECT r.id FROM discursiva_resposta AS r
                   JOIN discursiva AS d ON d.chave = r.discursiva WHERE d.tipo = 'curta');

-- O ajuste do dono entra no diário, como a resposta.
CREATE TRIGGER diario_discursiva_conferida AFTER UPDATE OF conferida ON discursiva_resposta
WHEN NOT diario_quieto() AND OLD.conferida IS NOT NEW.conferida
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva-resposta/' || NEW.id, 'alterou',
            json_object('discursiva', NEW.discursiva, 'conferida', NEW.conferida));
END;

-- ---- As visões (as de db_esquema_36.sql) ------------------------------------------------------

DROP VIEW v_discursiva_apontamento;
DROP VIEW v_discursiva_resposta;
DROP VIEW v_discursiva;

-- pendentes: as respostas que esperam o agente (a curta, conferida na hora, nunca espera).
CREATE VIEW v_discursiva AS
SELECT d.chave, d.tipo, d.titulo, d.tema, d.estado, d.dificuldade, d.origem, d.banca, d.ano,
       d.linhas_min, d.linhas_max, d.tempo_min, d.versao, d.autor, d.lote,
       loc.materia, m.nome AS materia_nome, p.item AS principal, loc.rotulo,
       (SELECT count(*) FROM discursiva_criterio AS c WHERE c.discursiva = d.chave) AS criterios,
       (SELECT count(*) FROM discursiva_resposta AS r WHERE r.discursiva = d.chave) AS respostas,
       (SELECT count(*) FROM discursiva_resposta AS r
        WHERE r.discursiva = d.chave AND r.conferida IS NULL
          AND NOT EXISTS (SELECT 1 FROM discursiva_correcao AS c WHERE c.resposta = r.id))
           AS pendentes,
       d.criado_em, d.alterado_em
FROM discursiva AS d
JOIN discursiva_item AS p ON p.discursiva = d.chave AND p.principal
JOIN item_arvore AS loc ON loc.item = p.item AND loc.cargo = (SELECT cargo FROM v_escopo)
JOIN item AS m ON m.chave = loc.materia
WHERE d.excluido_em IS NULL;

-- As respostas do dono (do cargo em uso), com o estado: conferida (a curta, certa ou errada, pelo
-- app ou pelo ajuste do dono, em ajustada_em), corrigida (pelo agente) ou pendente (espera o
-- agente). O veredito da curta é a conferência.
CREATE VIEW v_discursiva_resposta AS
SELECT r.id, r.discursiva, d.tipo, d.titulo, r.versao, r.numero, r.enviada_em, r.segundos,
       r.conferida, r.ajustada_em, length(r.texto) AS caracteres,
       json_array_length(r.linhas) AS linhas,
       CASE WHEN r.conferida IS NOT NULL THEN 'conferida'
            WHEN c.resposta IS NOT NULL THEN 'corrigida'
            ELSE 'pendente' END AS estado,
       coalesce(r.conferida, c.veredito) AS veredito, c.nota, c.nota_max, c.resumo,
       c.autor AS corrigida_por, c.corrigida_em,
       (SELECT count(*) FROM discursiva_apontamento AS a WHERE a.resposta = r.id) AS apontamentos
FROM discursiva_resposta AS r
JOIN v_discursiva AS d ON d.chave = r.discursiva
LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id;

CREATE VIEW v_discursiva_apontamento AS
SELECT a.resposta, a.numero, a.tipo, a.categoria, a.titulo, a.trecho, a.inicio, a.fim,
       a.comentario, a.sugestao
FROM discursiva_apontamento AS a
JOIN v_discursiva_resposta AS r ON r.id = a.resposta;

-- ---- Os itens do bloco (os de db_esquema_39.sql) ------------------------------------------------

-- A discursiva termina na correção do agente; a curta, na primeira resposta (conferida, certa ou
-- errada).
DROP VIEW v_bloco_item_todos;
CREATE VIEW v_bloco_item_todos AS
SELECT cm.cargo, cm.data, cm.bloco, 'material' AS tipo, cm.material AS chave,
       mf.estudado_em AS feito_em, 0 AS aguardando
FROM crono_bloco_material_todos AS cm
JOIN material AS m ON m.chave = cm.material AND m.excluido_em IS NULL
LEFT JOIN material_feito AS mf ON mf.material = cm.material
UNION ALL
SELECT cb.cargo, cb.data, cb.bloco, 'bateria', cb.bateria,
       iif(r.feitas = r.questoes, r.ultima_em, NULL), 0
FROM crono_bloco_bateria_todos AS cb
JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
JOIN resumo_bateria AS r ON r.bateria = cb.bateria
UNION ALL
SELECT cd.cargo, cd.data, cd.bloco, 'discursiva', cd.discursiva,
       (SELECT min(coalesce(c.corrigida_em, iif(r.conferida IS NOT NULL, r.enviada_em, NULL)))
        FROM discursiva_resposta AS r
        LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id
        WHERE r.discursiva = cd.discursiva),
       EXISTS (SELECT 1 FROM discursiva_resposta AS r WHERE r.discursiva = cd.discursiva)
FROM crono_bloco_discursiva_todos AS cd
JOIN discursiva AS x ON x.chave = cd.discursiva AND x.excluido_em IS NULL
UNION ALL
SELECT b.cargo, b.data, b.chave, 'simulado', b.simulado,
       (SELECT min(s.entregue_em) FROM simulado_sessao AS s
        WHERE s.simulado = b.simulado AND s.entregue_em IS NOT NULL
          AND s.descartada_em IS NULL), 0
FROM crono_bloco_todos AS b
JOIN simulado_todos AS st ON st.chave = b.simulado AND st.excluido_em IS NULL
WHERE b.simulado IS NOT NULL
UNION ALL
-- As notas da revisão: as ligadas a um tópico do bloco ou abaixo dele (as que a tela mostra),
-- revisadas no dia de estudo do bloco ou depois.
SELECT p.cargo, p.data, p.bloco, 'nota', p.nota,
       (SELECT min(r.revisada_em) FROM nota_revisao AS r
        WHERE r.nota = p.nota AND date(r.revisada_em, (SELECT desvio FROM v_virada)) >= p.data),
       0
FROM (SELECT DISTINCT bi.cargo, bi.data, bi.bloco, ni.nota
      FROM crono_bloco_item_todos AS bi
      JOIN crono_bloco_todos AS b
        ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
      JOIN item_ancestral AS a ON a.ancestral = bi.item
      JOIN nota_item AS ni ON ni.item = a.item
      JOIN nota AS n ON n.chave = ni.nota AND n.excluido_em IS NULL) AS p;

-- Os blocos que citam uma curta refazem a conta (a errada, que esperava o agente, conclui).
INSERT INTO crono_bloco_sujo
SELECT DISTINCT cd.cargo, cd.data, cd.bloco
FROM crono_bloco_discursiva_todos AS cd
JOIN discursiva AS d ON d.chave = cd.discursiva AND d.tipo = 'curta';

PRAGMA user_version = 40;
