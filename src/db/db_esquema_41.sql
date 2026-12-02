-- db_esquema_41.sql — a discursiva com o que a objetiva tem: a marca para revisão
-- (discursiva_marcada, como questao_marcada) e a dificuldade que o dono sentiu em cada resposta
-- (discursiva_resposta.percebida, como tentativa.dificuldade, a única coisa da resposta que ele
-- muda depois, além da conferência da curta).

-- Existe = a discursiva está marcada para revisão, desde marcada_em.
CREATE TABLE discursiva_marcada (
    discursiva TEXT PRIMARY KEY REFERENCES discursiva (chave),
    marcada_em TEXT NOT NULL CHECK (datetime(marcada_em) IS marcada_em)
) STRICT, WITHOUT ROWID;

ALTER TABLE discursiva_resposta ADD COLUMN percebida TEXT
    CHECK (percebida IN ('facil', 'media', 'dificil'));

-- ---- O diário de mudanças ----------------------------------------------------------------------

CREATE TRIGGER diario_discursiva_marcada_inclui AFTER INSERT ON discursiva_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva/' || NEW.discursiva, 'marcou');
END;

CREATE TRIGGER diario_discursiva_marcada_apaga AFTER DELETE ON discursiva_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva/' || OLD.discursiva, 'desmarcou');
END;

CREATE TRIGGER diario_discursiva_percebida AFTER UPDATE OF percebida ON discursiva_resposta
WHEN NOT diario_quieto() AND OLD.percebida IS NOT NEW.percebida
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva-resposta/' || NEW.id, 'alterou',
            json_object('discursiva', NEW.discursiva, 'dificuldade', NEW.percebida));
END;

-- ---- As visões (as de db_esquema_40.sql, com a marca e a dificuldade) --------------------------

DROP VIEW v_discursiva_apontamento;
DROP VIEW v_discursiva_resposta;
DROP VIEW v_discursiva;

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
       mk.marcada_em, d.criado_em, d.alterado_em
FROM discursiva AS d
JOIN discursiva_item AS p ON p.discursiva = d.chave AND p.principal
JOIN item_arvore AS loc ON loc.item = p.item AND loc.cargo = (SELECT cargo FROM v_escopo)
JOIN item AS m ON m.chave = loc.materia
LEFT JOIN discursiva_marcada AS mk ON mk.discursiva = d.chave
WHERE d.excluido_em IS NULL;

CREATE VIEW v_discursiva_resposta AS
SELECT r.id, r.discursiva, d.tipo, d.titulo, r.versao, r.numero, r.enviada_em, r.segundos,
       r.conferida, r.ajustada_em, r.percebida, length(r.texto) AS caracteres,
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

PRAGMA user_version = 41;
