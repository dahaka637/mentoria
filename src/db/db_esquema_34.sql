-- db_esquema_34.sql — o pedido de plano pré-edital e a ficha do edital
-- (brain/API/banco-de-dados.md, "Os pedidos" e "Ficha do edital").
--
-- Pedido: além da análise de um edital publicado (tipo analise_edital, sempre com o PDF), o dono
-- pede um plano pré-edital (tipo plano_pre_edital): o objetivo, a previsão da prova e a rotina nos
-- parâmetros, com o PDF de um edital anterior opcional. O arquivo, o resumo e o nome original
-- ficam nulos quando não há PDF (os três juntos). A tabela é refeita (as regras de uma tabela não
-- mudam no lugar), com os mesmos ids, gatilhos e visão: copiada para uma temporária e recriada com
-- o mesmo nome (o ALTER TABLE RENAME confere de novo todas as visões, e a conferência dele recusa a
-- CTE de v_material_topico, que as consultas aceitam).
--
-- Ficha: o que Configurações mostra dos dados de um edital (as colunas, com título, ícone, cor e
-- linhas; os blocos de texto), escrita pelo agente no formato "concurseiro-ficha" e guardada por
-- cargo (uma chave, sem chave estrangeira: reimportar o edital recria o cargo e a ficha fica). A
-- importação anota cada gravação no diário (domínio configuracao, chave "ficha/<cargo>").
--
-- Roda como as anteriores: numa transação, sobre a versão 33, e termina gravando
-- PRAGMA user_version = 34.

DROP VIEW v_pedido;
DROP TRIGGER diario_pedido_inclui;
DROP TRIGGER diario_pedido_altera;
DROP TRIGGER pedido_permanente;
DROP INDEX pedido_aberto;

CREATE TEMP TABLE pedido_copia AS SELECT * FROM pedido;
DROP TABLE pedido;

CREATE TABLE pedido (
    id            INTEGER PRIMARY KEY,
    tipo          TEXT NOT NULL CHECK (tipo IN ('analise_edital', 'plano_pre_edital')),
    estado        TEXT NOT NULL CHECK (estado IN ('recebido', 'em_andamento', 'concluido', 'erro',
                                                  'cancelado')),
    arquivo       TEXT,
    sha256        TEXT CHECK (length(sha256) = 64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
    nome_original TEXT CHECK (length(nome_original) BETWEEN 1 AND 255),
    parametros    TEXT NOT NULL CHECK (json_valid(parametros) AND json_type(parametros) = 'object'),
    mensagem      TEXT CHECK (length(mensagem) BETWEEN 1 AND 2000),
    cargo         TEXT CHECK (length(cargo) BETWEEN 3 AND 129),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    atualizado_em TEXT NOT NULL CHECK (datetime(atualizado_em) IS atualizado_em),
    CHECK (criado_em <= atualizado_em),
    -- O PDF fica sempre no mesmo lugar, pelo conteúdo (nada de caminho de fora); sem PDF, os três
    -- nulos (só no pré-edital).
    CHECK ((arquivo IS NULL) = (sha256 IS NULL) AND (arquivo IS NULL) = (nome_original IS NULL)),
    CHECK (arquivo IS NULL OR arquivo = 'arquivos/editais/' || sha256 || '.pdf'),
    CHECK (tipo <> 'analise_edital' OR arquivo IS NOT NULL),
    CHECK ((estado = 'concluido') = (cargo IS NOT NULL)),
    CHECK (estado <> 'erro' OR mensagem IS NOT NULL)
) STRICT;

INSERT INTO pedido (id, tipo, estado, arquivo, sha256, nome_original, parametros, mensagem, cargo,
                    criado_em, atualizado_em)
SELECT id, tipo, estado, arquivo, sha256, nome_original, parametros, mensagem, cargo, criado_em,
       atualizado_em
FROM temp.pedido_copia;
DROP TABLE temp.pedido_copia;

-- Um arquivo só tem um pedido aberto de cada vez (sem arquivo, nenhum limite).
CREATE UNIQUE INDEX pedido_aberto ON pedido (sha256)
WHERE estado IN ('recebido', 'em_andamento') AND sha256 IS NOT NULL;

-- As linhas do diário (db_esquema_19.sql): o pedido é do banco inteiro (sem cargo).
CREATE TRIGGER diario_pedido_inclui AFTER INSERT ON pedido WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'pedido',
            CAST(NEW.id AS TEXT), 'criou', json_object('estado', NEW.estado));
END;

CREATE TRIGGER diario_pedido_altera AFTER UPDATE ON pedido
WHEN NOT diario_quieto() AND (NEW.estado IS NOT OLD.estado OR NEW.mensagem IS NOT OLD.mensagem
                              OR NEW.cargo IS NOT OLD.cargo)
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'pedido',
            CAST(NEW.id AS TEXT), 'alterou',
            json_object('estado', NEW.estado, 'de', OLD.estado, 'cargo', NEW.cargo));
END;

CREATE TRIGGER pedido_permanente BEFORE DELETE ON pedido
BEGIN
    SELECT RAISE(ABORT, 'um pedido não se apaga: o dono cancela, e o registro fica');
END;

-- Os pedidos, do mais novo ao mais velho (do banco inteiro: um pedido é anterior ao cargo).
CREATE VIEW v_pedido AS
SELECT id, tipo, estado, arquivo, sha256, nome_original, parametros, mensagem, cargo, criado_em,
       atualizado_em
FROM pedido;

-- ---- Ficha do edital -----------------------------------------------------------------------------

CREATE TABLE cargo_ficha (
    cargo         TEXT PRIMARY KEY CHECK (length(cargo) BETWEEN 3 AND 129),
    ficha         TEXT NOT NULL CHECK (json_valid(ficha) AND json_type(ficha) = 'object'),
    autor         TEXT NOT NULL CHECK (length(autor) BETWEEN 1 AND 64),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em)
) STRICT, WITHOUT ROWID;

-- A ficha de cada cargo (do banco inteiro), para a ferramenta.
CREATE VIEW v_ficha AS
SELECT cargo, ficha, autor, atualizada_em
FROM cargo_ficha;

PRAGMA user_version = 34;
