-- Migração 58 — o aviso do agente ao concluir um objetivo.
--
-- A nota com que o agente conclui um objetivo dele (crono_tarefa_feito.nota, migração 15) vai de
-- 300 a 1000 caracteres e aceita markdown (parágrafos e listas, com quebras de linha): a tela a
-- mostra no aviso sob o objetivo. A restrição mora na tabela, então a tabela é refeita, com o
-- mesmo nome e as mesmas linhas (a visão de escopo e as que a citam continuam valendo), e os
-- gatilhos dela voltam como estavam (os do diário, migração 19; os do bloco a refazer, 50 e 51).

CREATE TEMP TABLE migracao_tarefa_feito AS SELECT * FROM crono_tarefa_feito_todos;
DROP TABLE crono_tarefa_feito_todos;

CREATE TABLE crono_tarefa_feito_todos (
    cargo         TEXT NOT NULL,
    data          TEXT NOT NULL,
    bloco         TEXT NOT NULL,
    tarefa        TEXT NOT NULL,
    quantidade    INTEGER NOT NULL CHECK (quantidade BETWEEN 1 AND 9999),
    atualizado_em TEXT NOT NULL CHECK (datetime(atualizado_em) IS atualizado_em),
    por           TEXT NOT NULL DEFAULT 'dono' CHECK (por IN ('dono', 'agente')),
    nota          TEXT CHECK (length(nota) BETWEEN 1 AND 1000),
    PRIMARY KEY (cargo, data, bloco, tarefa)
) STRICT, WITHOUT ROWID;

INSERT INTO crono_tarefa_feito_todos (cargo, data, bloco, tarefa, quantidade, atualizado_em, por,
                                      nota)
SELECT cargo, data, bloco, tarefa, quantidade, atualizado_em, por, nota
FROM temp.migracao_tarefa_feito
ORDER BY cargo, data, bloco, tarefa;

DROP TABLE temp.migracao_tarefa_feito;

CREATE TRIGGER diario_tarefa_feito_inclui AFTER INSERT ON crono_tarefa_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco || '/' || NEW.tarefa, 'marcou',
            json_object('quantidade', NEW.quantidade, 'por', NEW.por));
END;

CREATE TRIGGER diario_tarefa_feito_altera AFTER UPDATE ON crono_tarefa_feito_todos
WHEN NOT diario_quieto() AND (NEW.quantidade IS NOT OLD.quantidade OR NEW.por IS NOT OLD.por
                              OR NEW.nota IS NOT OLD.nota)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco || '/' || NEW.tarefa, 'marcou',
            json_object('quantidade', NEW.quantidade, 'por', NEW.por));
END;

CREATE TRIGGER diario_tarefa_feito_apaga AFTER DELETE ON crono_tarefa_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), OLD.cargo,
            'cronograma', OLD.data || '/' || OLD.bloco || '/' || OLD.tarefa, 'desmarcou');
END;

CREATE TRIGGER crono_sujo_tarefa_feita AFTER INSERT ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_tarefa_desfeita AFTER DELETE ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

CREATE TRIGGER crono_sujo_tarefa_refeita AFTER UPDATE ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;

PRAGMA user_version = 58;
