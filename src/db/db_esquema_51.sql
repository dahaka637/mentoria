-- Migração 51 — a fila do andamento dos blocos sem o vaivém (achado na revisão dos gatilhos).
--
-- 1. O resumo de uma bateria é refeito apagando a linha e inserindo a nova (os gatilhos das contas
--    prontas, migração 26). O apagar disparava crono_sujo_bateria_sem_conta, que refazia o
--    andamento do bloco sem a bateria: num bloco com os materiais estudados, a primeira resposta da
--    bateria o concluía e, logo depois, o reabria (o diário ganhava "concluiu" e "reabriu", e quem
--    lê o diário via conclusões falsas). Agora o apagar só conta quando a bateria ficou sem
--    questões (a linha não volta); com questões, a inserção logo em seguida refaz o andamento uma
--    vez, pelo crono_sujo_bateria_conta.
-- 2. Os gatilhos de UPDATE que põem o bloco de antes e o de depois na fila (crono_bloco_sujo, que
--    refaz cada entrada na hora) punham o mesmo bloco duas vezes quando ele não mudava, o caso de
--    quase toda escrita (o contador de um objetivo, uma ligação regravada pela importação): o
--    andamento era refeito duas vezes. O UNION junta as duas linhas quando são iguais.

DROP TRIGGER crono_sujo_bateria_sem_conta;
CREATE TRIGGER crono_sujo_bateria_sem_conta AFTER DELETE ON resumo_bateria
WHEN NOT EXISTS (SELECT 1 FROM bateria_questao WHERE bateria = OLD.bateria)
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = OLD.bateria;
END;

DROP TRIGGER crono_sujo_material_religa;
CREATE TRIGGER crono_sujo_material_religa AFTER UPDATE ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;

DROP TRIGGER crono_sujo_bateria_religa;
CREATE TRIGGER crono_sujo_bateria_religa AFTER UPDATE ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;

DROP TRIGGER crono_sujo_discursiva_religa;
CREATE TRIGGER crono_sujo_discursiva_religa AFTER UPDATE ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;

DROP TRIGGER crono_sujo_item_religa;
CREATE TRIGGER crono_sujo_item_religa AFTER UPDATE ON crono_bloco_item_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;

DROP TRIGGER crono_sujo_bloco_muda;
CREATE TRIGGER crono_sujo_bloco_muda AFTER UPDATE OF cargo, data, chave, tipo, simulado ON crono_bloco_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.chave UNION SELECT NEW.cargo, NEW.data, NEW.chave;
END;

DROP TRIGGER crono_sujo_tarefa_muda;
CREATE TRIGGER crono_sujo_tarefa_muda AFTER UPDATE ON crono_tarefa_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;

DROP TRIGGER crono_sujo_tarefa_refeita;
CREATE TRIGGER crono_sujo_tarefa_refeita AFTER UPDATE ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT OLD.cargo, OLD.data, OLD.bloco UNION SELECT NEW.cargo, NEW.data, NEW.bloco;
END;

PRAGMA user_version = 51;
