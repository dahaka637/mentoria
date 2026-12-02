-- db_esquema_35.sql — o assistente de IA integrado (brain/API/banco-de-dados.md, "O assistente de
-- IA").
--
-- agente_ia: o agente que se registrou com o software (uma linha só: o Claude Code, o Codex ou o
-- Gemini CLI), com o caminho do executável, a versão, os modelos e os esforços que ele aceita, o
-- padrão que o dono escolheu, o último teste de conexão e quando o uso foi lido.
-- agente_ia_janela: as janelas de limite de uso lidas da CLI (a de 5 horas, a semanal...).
-- assistente_conversa: a conversa (a sessão da CLI, retomada a cada mensagem).
-- assistente_turno: um pedido do dono e o que aconteceu com ele (fila → rodando → concluído, erro
-- ou cancelado), com o processo que o roda.
-- assistente_evento: o que o agente fez e disse num turno (o texto, as ferramentas, os erros).
--
-- O diário de mudanças anota o registro (configuracao, "agente") e os turnos (configuracao,
-- "assistente/<id>"); os eventos não (são muitos: o app acompanha pelo maior id).
--
-- Roda como as anteriores: numa transação, sobre a versão 34, e termina gravando
-- PRAGMA user_version = 35.

CREATE TABLE agente_ia (
    id             INTEGER PRIMARY KEY CHECK (id = 1),
    tipo           TEXT NOT NULL CHECK (tipo IN ('claude', 'codex', 'gemini')),
    comando        TEXT NOT NULL CHECK (length(comando) BETWEEN 1 AND 1000),
    versao         TEXT NOT NULL CHECK (length(versao) <= 100),
    modelos        TEXT NOT NULL CHECK (json_valid(modelos) AND json_type(modelos) = 'array'),
    esforcos       TEXT NOT NULL CHECK (json_valid(esforcos) AND json_type(esforcos) = 'array'),
    modelo         TEXT NOT NULL CHECK (length(modelo) <= 100),  -- '' = o padrão da CLI
    esforco        TEXT NOT NULL CHECK (length(esforco) <= 40),  -- '' = o padrão da CLI
    registrado_em  TEXT NOT NULL CHECK (datetime(registrado_em) IS registrado_em),
    teste_em       TEXT CHECK (teste_em IS NULL OR datetime(teste_em) IS teste_em),
    teste_ok       INTEGER CHECK (teste_ok IN (0, 1)),
    teste_mensagem TEXT CHECK (length(teste_mensagem) <= 2000),
    uso_em         TEXT CHECK (uso_em IS NULL OR datetime(uso_em) IS uso_em),
    uso_nota       TEXT CHECK (length(uso_nota) <= 300),
    CHECK ((teste_em IS NULL) = (teste_ok IS NULL))
) STRICT;

CREATE TABLE agente_ia_janela (
    ordem    INTEGER PRIMARY KEY CHECK (ordem BETWEEN 0 AND 7),
    nome     TEXT NOT NULL CHECK (length(nome) BETWEEN 1 AND 60),
    usado    REAL NOT NULL CHECK (usado BETWEEN 0 AND 100),
    volta_em TEXT CHECK (volta_em IS NULL OR datetime(volta_em) IS volta_em),
    minutos  INTEGER NOT NULL CHECK (minutos >= 0)
) STRICT;

CREATE TABLE assistente_conversa (
    id            INTEGER PRIMARY KEY,
    tipo          TEXT NOT NULL CHECK (tipo IN ('claude', 'codex', 'gemini')),
    sessao        TEXT CHECK (sessao IS NULL OR length(sessao) BETWEEN 1 AND 200),
    criada_em     TEXT NOT NULL CHECK (datetime(criada_em) IS criada_em),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em),
    CHECK (criada_em <= atualizada_em)
) STRICT;

CREATE TABLE assistente_turno (
    id           INTEGER PRIMARY KEY,
    conversa     INTEGER NOT NULL REFERENCES assistente_conversa (id),
    origem       TEXT NOT NULL CHECK (origem IN ('chat', 'sugestao', 'terminal')),
    pedido       TEXT NOT NULL CHECK (length(pedido) BETWEEN 1 AND 20000),
    contexto     TEXT NOT NULL CHECK (length(contexto) <= 2000),
    estado       TEXT NOT NULL CHECK (estado IN ('fila', 'rodando', 'concluido', 'erro', 'cancelado')),
    pid          INTEGER CHECK (pid IS NULL OR pid > 0),
    modelo       TEXT NOT NULL CHECK (length(modelo) <= 100),
    esforco      TEXT NOT NULL CHECK (length(esforco) <= 40),
    resposta     TEXT CHECK (length(resposta) <= 200000),
    erro         TEXT CHECK (length(erro) BETWEEN 1 AND 4000),
    criado_em    TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    iniciado_em  TEXT CHECK (iniciado_em IS NULL OR datetime(iniciado_em) IS iniciado_em),
    terminado_em TEXT CHECK (terminado_em IS NULL OR datetime(terminado_em) IS terminado_em),
    CHECK ((estado = 'erro') = (erro IS NOT NULL)),
    CHECK ((estado IN ('concluido', 'erro', 'cancelado')) = (terminado_em IS NOT NULL))
) STRICT;

CREATE INDEX assistente_turno_conversa ON assistente_turno (conversa, id);
CREATE INDEX assistente_turno_aberto ON assistente_turno (id) WHERE estado IN ('fila', 'rodando');

CREATE TABLE assistente_evento (
    id        INTEGER PRIMARY KEY,
    turno     INTEGER NOT NULL REFERENCES assistente_turno (id),
    tipo      TEXT NOT NULL CHECK (tipo IN ('texto', 'ferramenta', 'erro', 'aviso')),
    texto     TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 100000),
    criado_em TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em)
) STRICT;

CREATE INDEX assistente_evento_turno ON assistente_evento (turno, id);

-- ---- O diário de mudanças ----------------------------------------------------------------------

CREATE TRIGGER diario_agente_inclui AFTER INSERT ON agente_ia WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'agente', 'criou', json_object('tipo', NEW.tipo));
END;

CREATE TRIGGER diario_agente_altera AFTER UPDATE ON agente_ia WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'agente', 'alterou', json_object('tipo', NEW.tipo));
END;

CREATE TRIGGER diario_agente_apaga AFTER DELETE ON agente_ia WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'agente', 'apagou', json_object('tipo', OLD.tipo));
END;

CREATE TRIGGER diario_turno_inclui AFTER INSERT ON assistente_turno WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'assistente/' || NEW.id, 'criou', json_object('estado', NEW.estado));
END;

CREATE TRIGGER diario_turno_altera AFTER UPDATE ON assistente_turno
WHEN NOT diario_quieto() AND NEW.estado IS NOT OLD.estado
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'assistente/' || NEW.id, 'alterou', json_object('estado', NEW.estado, 'de', OLD.estado));
END;

-- ---- Visões (a ferramenta) ---------------------------------------------------------------------

CREATE VIEW v_agente_ia AS
SELECT tipo, comando, versao, modelos, esforcos, modelo, esforco, registrado_em, teste_em,
       teste_ok, teste_mensagem, uso_em, uso_nota
FROM agente_ia;

CREATE VIEW v_assistente_turno AS
SELECT t.id, t.conversa, c.tipo, c.sessao, t.origem, t.pedido, t.contexto, t.estado, t.pid,
       t.modelo, t.esforco, t.resposta, t.erro, t.criado_em, t.iniciado_em, t.terminado_em
FROM assistente_turno AS t
JOIN assistente_conversa AS c ON c.id = t.conversa;

CREATE VIEW v_assistente_evento AS
SELECT e.id, e.turno, e.tipo, e.texto, e.criado_em
FROM assistente_evento AS e;

PRAGMA user_version = 35;
