-- db_esquema_19.sql — o diário de mudanças (brain/API/banco-de-dados.md, "O diário de mudanças"):
-- uma linha por mudança no que o dono estuda, gravada na mesma transação da escrita. Serve à
-- sincronização dos agentes (o id é o cursor: "o que mudou desde N"), ao histórico do estudo
-- (desmarcar vira um evento, não some) e ao app aberto (recarregar só o que mudou).
--
-- Quem grava:
-- - os gatilhos abaixo, nas tabelas de progresso do dono e no cadastro de materiais e nas
--   preferências: uma linha por linha mudada. O ator vem de ator_atual(), uma função que cada
--   conexão do programa registra (db.c); o sqlite3 de fora não a tem, e uma escrita crua nessas
--   tabelas falha (a escrita passa pela API, que valida);
-- - as importações, uma linha por objeto novo, alterado ou apagado do relatório (db.c,
--   db_import_objects), com os gatilhos quietos (diario_quieto(): uma importação que reescreve um
--   cargo de 200 itens não grava uma linha por linha de tabela). As migrações também os calam;
-- - db_journal_add, a linha avulsa ("atualizar", "avisar").
--
-- Só inclusão: nenhuma linha muda nem sai. O id cresce (um escritor por vez; nenhuma linha sai,
-- então o id nunca volta).
--
-- Roda como as anteriores: numa transação, sobre a versão 18, e termina gravando
-- PRAGMA user_version = 19.

CREATE TABLE mudanca (
    id       INTEGER PRIMARY KEY,
    instante TEXT NOT NULL CHECK (datetime(instante) IS instante),
    ator     TEXT NOT NULL CHECK (ator IN ('dono', 'agente', 'app')),
    cargo    TEXT CHECK (length(cargo) BETWEEN 3 AND 129),
    dominio  TEXT NOT NULL CHECK (dominio IN ('edital', 'cronograma', 'material', 'nota', 'questao',
                                              'bateria', 'simulado', 'observacao', 'configuracao',
                                              'pedido')),
    chave    TEXT NOT NULL CHECK (length(chave) BETWEEN 1 AND 1000),
    acao     TEXT NOT NULL CHECK (length(acao) BETWEEN 1 AND 32 AND acao NOT GLOB '*[^a-z_]*'),
    detalhe  TEXT CHECK (json_valid(detalhe) AND json_type(detalhe) = 'object')
) STRICT;

CREATE TRIGGER mudanca_imutavel BEFORE UPDATE ON mudanca
BEGIN
    SELECT RAISE(ABORT, 'o diário de mudanças não muda: só recebe linhas novas');
END;

CREATE TRIGGER mudanca_permanente BEFORE DELETE ON mudanca
BEGIN
    SELECT RAISE(ABORT, 'o diário de mudanças é permanente: nenhuma linha sai');
END;

-- O cargo de uma chave do edital (a de um item, mesmo de um que saiu numa reimportação): o cargo
-- cuja chave começa a dela. Repetido em cada gatilho (um gatilho não chama visão com parâmetro).
--
-- O instante é o do relógio local, como o resto do banco ("AAAA-MM-DD HH:MM:SS").

-- ---- Edital: as marcações -----------------------------------------------------------------------

CREATE TRIGGER diario_marcacao_inclui AFTER INSERT ON marcacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, 'marcou', json_object('em', NEW.concluido_em));
END;

CREATE TRIGGER diario_marcacao_altera AFTER UPDATE ON marcacao
WHEN NOT diario_quieto() AND NEW.concluido_em IS NOT OLD.concluido_em
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, 'marcou', json_object('em', NEW.concluido_em));
END;

CREATE TRIGGER diario_marcacao_apaga AFTER DELETE ON marcacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE OLD.item > c.chave || '/' AND OLD.item < c.chave || '0'),
            'edital', OLD.item, 'desmarcou');
END;

-- ---- Cronograma: blocos concluídos, objetivos e tópicos revisados ------------------------------

CREATE TRIGGER diario_bloco_feito_inclui AFTER INSERT ON crono_bloco_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco, 'concluiu',
            json_object('em', NEW.concluido_em));
END;

CREATE TRIGGER diario_bloco_feito_altera AFTER UPDATE ON crono_bloco_feito_todos
WHEN NOT diario_quieto() AND NEW.concluido_em IS NOT OLD.concluido_em
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco, 'concluiu',
            json_object('em', NEW.concluido_em));
END;

CREATE TRIGGER diario_bloco_feito_apaga AFTER DELETE ON crono_bloco_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), OLD.cargo,
            'cronograma', OLD.data || '/' || OLD.bloco, 'reabriu');
END;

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

CREATE TRIGGER diario_topico_feito_inclui AFTER INSERT ON crono_bloco_item_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco || '/' || NEW.item, 'revisou',
            json_object('em', NEW.feito_em));
END;

CREATE TRIGGER diario_topico_feito_apaga AFTER DELETE ON crono_bloco_item_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), OLD.cargo,
            'cronograma', OLD.data || '/' || OLD.bloco || '/' || OLD.item, 'desmarcou');
END;

-- ---- Materiais: o estudado e o cadastro do dono ------------------------------------------------

CREATE TRIGGER diario_material_feito_inclui AFTER INSERT ON material_feito WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM material AS m JOIN cargo AS c
                 ON m.item > c.chave || '/' AND m.item < c.chave || '0'
             WHERE m.chave = NEW.material),
            'material', NEW.material, 'estudou', json_object('em', NEW.estudado_em));
END;

CREATE TRIGGER diario_material_feito_altera AFTER UPDATE ON material_feito
WHEN NOT diario_quieto() AND NEW.estudado_em IS NOT OLD.estudado_em
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM material AS m JOIN cargo AS c
                 ON m.item > c.chave || '/' AND m.item < c.chave || '0'
             WHERE m.chave = NEW.material),
            'material', NEW.material, 'estudou', json_object('em', NEW.estudado_em));
END;

CREATE TRIGGER diario_material_feito_apaga AFTER DELETE ON material_feito WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM material AS m JOIN cargo AS c
                 ON m.item > c.chave || '/' AND m.item < c.chave || '0'
             WHERE m.chave = OLD.material),
            'material', OLD.material, 'desmarcou');
END;

-- O cadastro (Cadastrar, Editar, excluir e desfazer, na aba Materiais); a importação grava pelo
-- relatório.
CREATE TRIGGER diario_material_inclui AFTER INSERT ON material WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'material', NEW.chave, 'criou');
END;

CREATE TRIGGER diario_material_altera AFTER UPDATE ON material WHEN NOT diario_quieto()
    AND (NEW.excluido_em IS NULL) = (OLD.excluido_em IS NULL)
    AND (NEW.item IS NOT OLD.item OR NEW.tipo IS NOT OLD.tipo OR NEW.titulo IS NOT OLD.titulo
         OR NEW.link IS NOT OLD.link OR NEW.youtube IS NOT OLD.youtube
         OR NEW.segundos IS NOT OLD.segundos OR NEW.descricao IS NOT OLD.descricao
         OR NEW.ordem IS NOT OLD.ordem)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'material', NEW.chave, 'alterou');
END;

CREATE TRIGGER diario_material_lapide AFTER UPDATE ON material
WHEN NOT diario_quieto() AND (NEW.excluido_em IS NULL) <> (OLD.excluido_em IS NULL)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'material', NEW.chave, iif(NEW.excluido_em IS NULL, 'restaurou', 'apagou'));
END;

CREATE TRIGGER diario_material_apaga AFTER DELETE ON material WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE OLD.item > c.chave || '/' AND OLD.item < c.chave || '0'),
            'material', OLD.chave, 'apagou');
END;

-- ---- Notas: revisões e favoritas ---------------------------------------------------------------

CREATE TRIGGER diario_nota_revisao_inclui AFTER INSERT ON nota_revisao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = NEW.nota AND p.principal),
            'nota', NEW.nota, 'revisou',
            json_object('revisao', NEW.id, 'versao', NEW.versao, 'em', NEW.revisada_em));
END;

CREATE TRIGGER diario_nota_revisao_apaga AFTER DELETE ON nota_revisao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = OLD.nota AND p.principal),
            'nota', OLD.nota, 'desmarcou', json_object('revisao', OLD.id));
END;

CREATE TRIGGER diario_nota_favorita_inclui AFTER INSERT ON nota_favorita WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = NEW.nota AND p.principal),
            'nota', NEW.nota, 'favoritou');
END;

CREATE TRIGGER diario_nota_favorita_apaga AFTER DELETE ON nota_favorita WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = OLD.nota AND p.principal),
            'nota', OLD.nota, 'desfavoritou');
END;

-- ---- Questões: respostas, dificuldade e marcadas -----------------------------------------------
-- O cargo de uma tentativa: o da bateria, o do simulado da sessão ou o do item principal.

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
            'questao', NEW.questao, 'respondeu',
            json_object('tentativa', NEW.id, 'certa', NEW.certa, 'contexto', NEW.contexto,
                        'bateria', NEW.bateria, 'sessao', NEW.sessao));
END;

CREATE TRIGGER diario_tentativa_dificuldade AFTER UPDATE ON tentativa
WHEN NOT diario_quieto() AND NEW.dificuldade IS NOT OLD.dificuldade
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            coalesce((SELECT cargo FROM bateria_todos WHERE chave = NEW.bateria),
                     (SELECT s.cargo FROM simulado_sessao AS x
                      JOIN simulado_todos AS s ON s.chave = x.simulado WHERE x.id = NEW.sessao),
                     (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                          ON p.item > c.chave || '/' AND p.item < c.chave || '0'
                      WHERE p.questao = NEW.questao AND p.principal)),
            'questao', NEW.questao, 'alterou',
            json_object('tentativa', NEW.id, 'dificuldade', NEW.dificuldade));
END;

CREATE TRIGGER diario_questao_marcada_inclui AFTER INSERT ON questao_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.questao = NEW.questao AND p.principal),
            'questao', NEW.questao, 'marcou');
END;

CREATE TRIGGER diario_questao_marcada_apaga AFTER DELETE ON questao_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.questao = OLD.questao AND p.principal),
            'questao', OLD.questao, 'desmarcou');
END;

-- ---- Simulados: a sessão começa, é entregue ou descartada (o reset) ----------------------------
-- As respostas durante a prova (simulado_resposta) são o rascunho da sessão e não entram: a
-- entrega grava as tentativas, cada uma com a sua linha. A pausa também não (é estado da sessão).

CREATE TRIGGER diario_simulado_inicia AFTER INSERT ON simulado_sessao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM simulado_todos WHERE chave = NEW.simulado),
            'simulado', NEW.simulado, 'iniciou', json_object('sessao', NEW.id));
END;

CREATE TRIGGER diario_simulado_entrega AFTER UPDATE ON simulado_sessao
WHEN NOT diario_quieto() AND OLD.entregue_em IS NULL AND NEW.entregue_em IS NOT NULL
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM simulado_todos WHERE chave = NEW.simulado),
            'simulado', NEW.simulado, 'concluiu',
            json_object('sessao', NEW.id, 'por', NEW.entregue_por,
                        'nota_centesimos', NEW.nota_centesimos));
END;

CREATE TRIGGER diario_simulado_descarta AFTER UPDATE ON simulado_sessao
WHEN NOT diario_quieto() AND OLD.descartada_em IS NULL AND NEW.descartada_em IS NOT NULL
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM simulado_todos WHERE chave = NEW.simulado),
            'simulado', NEW.simulado, 'reabriu', json_object('sessao', NEW.id));
END;

-- ---- Preferências ------------------------------------------------------------------------------
-- A troca do edital em estudo (cargo_ativo) entra sempre, até numa importação (a primeira importa
-- e ativa); a marca de aberto do app (app_aberto) nunca: é dele, não do dono. Sem cargo: valem para
-- o banco inteiro.

CREATE TRIGGER diario_configuracao_inclui AFTER INSERT ON configuracao
WHEN NEW.chave <> 'app_aberto' AND (NEW.chave = 'cargo_ativo' OR NOT diario_quieto())
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            NEW.chave, iif(NEW.chave = 'cargo_ativo', 'ativou', 'alterou'),
            json_object('valor', NEW.valor));
END;

CREATE TRIGGER diario_configuracao_altera AFTER UPDATE ON configuracao
WHEN NEW.chave <> 'app_aberto' AND NEW.valor IS NOT OLD.valor
     AND (NEW.chave = 'cargo_ativo' OR NOT diario_quieto())
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            NEW.chave, iif(NEW.chave = 'cargo_ativo', 'ativou', 'alterou'),
            json_object('valor', NEW.valor));
END;

CREATE TRIGGER diario_configuracao_apaga AFTER DELETE ON configuracao
WHEN OLD.chave <> 'app_aberto' AND NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            OLD.chave, 'apagou');
END;

-- ---- A visão dos agentes -----------------------------------------------------------------------
-- Todas as linhas, de todos os cargos (o cursor é do banco inteiro): o agente filtra por cargo.

CREATE VIEW v_mudanca AS
SELECT id, instante, ator, cargo, dominio, chave, acao, detalhe
FROM mudanca;

PRAGMA user_version = 19;
