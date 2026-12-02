-- Notificações dos agentes: o histórico fica no banco; o diário acorda o app aberto.
CREATE TABLE notificacao (
    id INTEGER PRIMARY KEY,
    versao INTEGER NOT NULL CHECK (versao >= 1),
    chave TEXT CHECK (length(chave) BETWEEN 1 AND 64 AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo TEXT NOT NULL CHECK (tipo IN ('sucesso', 'info', 'alerta', 'erro', 'processamento')),
    titulo TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 80),
    texto TEXT NOT NULL CHECK (length(texto) <= 240),
    contexto TEXT NOT NULL CHECK (length(contexto) <= 100),
    acao_rotulo TEXT NOT NULL CHECK (length(acao_rotulo) <= 32),
    acao_tela TEXT NOT NULL CHECK (acao_tela IN ('', 'cronograma', 'edital', 'notas', 'questoes',
                                              'materiais', 'simulados', 'evolucao', 'configuracoes')),
    acao_alvo TEXT NOT NULL CHECK (length(acao_alvo) <= 1000),
    acao_etapa TEXT NOT NULL CHECK (acao_etapa IN ('', 'cartao', 'resultado', 'correcao')),
    duracao INTEGER NOT NULL CHECK (duracao BETWEEN 0 AND 3600),
    progresso INTEGER NOT NULL CHECK (progresso BETWEEN -1 AND 100),
    estimativa INTEGER NOT NULL CHECK (estimativa BETWEEN 0 AND 86400),
    estado TEXT NOT NULL CHECK (estado IN ('ativa', 'dispensada', 'expirada', 'acionada', 'fechada', 'perdida')),
    cargo TEXT CHECK (length(cargo) BETWEEN 3 AND 129),
    ator TEXT NOT NULL CHECK (ator IN ('agente', 'app', 'dono')),
    criada_em TEXT NOT NULL CHECK (datetime(criada_em) IS criada_em),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em),
    encerrada_em TEXT CHECK (datetime(encerrada_em) IS encerrada_em),
    CHECK (criada_em <= atualizada_em),
    CHECK ((estado = 'ativa') = (encerrada_em IS NULL)),
    CHECK (encerrada_em IS NULL OR (encerrada_em = atualizada_em)),
    CHECK ((acao_rotulo = '') = (acao_tela = '')),
    CHECK (acao_tela <> '' OR (acao_alvo = '' AND acao_etapa = '')),
    CHECK (acao_etapa = '' OR (acao_tela = 'simulados' AND acao_alvo <> ''))
) STRICT;
CREATE UNIQUE INDEX notificacao_chave_ativa ON notificacao (chave)
WHERE estado = 'ativa' AND chave IS NOT NULL;
CREATE INDEX notificacao_ativa ON notificacao (cargo, id) WHERE estado = 'ativa';
CREATE INDEX notificacao_historico ON notificacao (cargo, id);
CREATE VIEW v_notificacao AS SELECT * FROM notificacao
WHERE cargo IS NULL OR cargo = (SELECT cargo FROM v_escopo);

CREATE TRIGGER diario_notificacao_inclui AFTER INSERT ON notificacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (NEW.atualizada_em, ator_atual(), NEW.cargo, 'configuracao',
            'notificacao/' || NEW.id, 'criou', json_object('estado', NEW.estado, 'versao', NEW.versao));
END;
CREATE TRIGGER diario_notificacao_altera AFTER UPDATE ON notificacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (NEW.atualizada_em, ator_atual(), NEW.cargo, 'configuracao',
            'notificacao/' || NEW.id, 'alterou', json_object('estado', NEW.estado, 'versao', NEW.versao));
END;
PRAGMA user_version = 33;
