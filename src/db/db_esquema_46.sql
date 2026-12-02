-- db_esquema_46.sql — o diário de mudanças mais leve.
--
-- Cada resposta do dono grava uma linha no diário, e o detalhe dela repetia o que a tentativa já
-- guarda (certa, contexto, bateria, sessão): ~85 bytes de JSON por resposta, a maior parte do
-- diário (no teste de volume massivo, 196 MB de diário para 60 MB de respostas). As tentativas são
-- permanentes e imutáveis (tentativa_imutavel e tentativa_permanente), então o diário guarda só o
-- número da tentativa, e a visão dos agentes (v_mudanca) monta o mesmo detalhe de antes juntando a
-- tentativa: a saída da operação mudancas não muda. As linhas que já estavam são reescritas assim
-- (a única vez em que o diário muda: a trava mudanca_imutavel sai e volta nesta transação).
--
-- Roda como as anteriores: numa transação, sobre a versão 45, e termina gravando
-- PRAGMA user_version = 46.

DROP TRIGGER mudanca_imutavel;

UPDATE mudanca SET detalhe = json_object('tentativa', detalhe ->> '$.tentativa')
WHERE dominio = 'questao' AND acao = 'respondeu' AND detalhe ->> '$.tentativa' IS NOT NULL;

CREATE TRIGGER mudanca_imutavel BEFORE UPDATE ON mudanca
BEGIN
    SELECT RAISE(ABORT, 'o diário de mudanças não muda: só recebe linhas novas');
END;

DROP TRIGGER diario_tentativa_inclui;

CREATE TRIGGER diario_tentativa_inclui AFTER INSERT ON tentativa WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            coalesce((SELECT cargo FROM bateria_todos WHERE chave = NEW.bateria),
                     (SELECT s.cargo FROM simulado_sessao AS x
                      JOIN simulado_todos AS s ON s.chave = x.simulado WHERE x.id = NEW.sessao),
                     (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                          ON p.item > c.chave || '/' AND p.item < c.chave || '0'
                      WHERE p.questao = NEW.questao AND p.principal)),
            'questao', NEW.questao, 'respondeu', json_object('tentativa', NEW.id));
END;

-- O detalhe de uma resposta, montado da tentativa (o mesmo objeto, na mesma ordem, de antes da
-- migração); as outras linhas, como foram gravadas.
DROP VIEW v_mudanca;

CREATE VIEW v_mudanca AS
SELECT m.id, m.instante, m.ator, m.cargo, m.dominio, m.chave, m.acao,
       iif(t.id IS NOT NULL,
           json_object('tentativa', t.id, 'certa', t.certa, 'contexto', t.contexto,
                       'bateria', t.bateria, 'sessao', t.sessao),
           m.detalhe) AS detalhe
FROM mudanca AS m
LEFT JOIN tentativa AS t
    ON m.dominio = 'questao' AND m.acao = 'respondeu' AND t.id = m.detalhe ->> '$.tentativa';

PRAGMA user_version = 46;
