-- db_esquema_20.sql — os pedidos de análise de edital (brain/API/banco-de-dados.md, "Os pedidos") e
-- o registro de nota aberta (brain/API/banco-de-dados.md, "A leitura das notas").
--
-- Pedido: o dono envia o PDF de um edital em Configurações; quem cria o pedido (o app, a ferramenta
-- dos agentes) copia o arquivo para <pasta do banco>/arquivos/editais/<sha256>.pdf e grava aqui o
-- caminho (relativo à pasta do banco: "arquivos/editais/<sha256>.pdf"), o resumo SHA-256 em
-- hexadecimal, o nome original e os parâmetros do popup (um objeto JSON). O
-- agente avança os estados (recebido → em_andamento → concluido | erro); o dono pode cancelar. O
-- app mostra o que está aqui e nunca finge processar. O cargo é o que a análise importou (o selo
-- "Analisado" vem dele): uma chave, sem chave estrangeira, porque reimportar o edital recria o
-- cargo.
--
-- Leitura: a primeira e a última vez que o dono abriu cada nota (aberta não é revisada: a revisão
-- é a caixa, nota_revisao).
--
-- Roda como as anteriores: numa transação, sobre a versão 19, e termina gravando
-- PRAGMA user_version = 20.

CREATE TABLE pedido (
    id            INTEGER PRIMARY KEY,
    tipo          TEXT NOT NULL CHECK (tipo IN ('analise_edital')),
    estado        TEXT NOT NULL CHECK (estado IN ('recebido', 'em_andamento', 'concluido', 'erro',
                                                  'cancelado')),
    arquivo       TEXT NOT NULL,
    sha256        TEXT NOT NULL CHECK (length(sha256) = 64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
    nome_original TEXT NOT NULL CHECK (length(nome_original) BETWEEN 1 AND 255),
    parametros    TEXT NOT NULL CHECK (json_valid(parametros) AND json_type(parametros) = 'object'),
    mensagem      TEXT CHECK (length(mensagem) BETWEEN 1 AND 2000),
    cargo         TEXT CHECK (length(cargo) BETWEEN 3 AND 129),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    atualizado_em TEXT NOT NULL CHECK (datetime(atualizado_em) IS atualizado_em),
    CHECK (criado_em <= atualizado_em),
    -- O PDF de uma análise fica sempre no mesmo lugar, pelo conteúdo (nada de caminho de fora).
    CHECK (tipo <> 'analise_edital' OR arquivo = 'arquivos/editais/' || sha256 || '.pdf'),
    CHECK ((estado = 'concluido') = (cargo IS NOT NULL)),
    CHECK (estado <> 'erro' OR mensagem IS NOT NULL)
) STRICT;

-- Um arquivo só tem um pedido aberto de cada vez.
CREATE UNIQUE INDEX pedido_aberto ON pedido (sha256) WHERE estado IN ('recebido', 'em_andamento');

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

CREATE TABLE nota_leitura (
    nota     TEXT PRIMARY KEY CHECK (length(nota) BETWEEN 1 AND 64),
    primeira TEXT NOT NULL CHECK (datetime(primeira) IS primeira),
    ultima   TEXT NOT NULL CHECK (datetime(ultima) IS ultima),
    CHECK (primeira <= ultima)
) STRICT, WITHOUT ROWID;

-- ---- Visões ------------------------------------------------------------------------------------

-- Os pedidos, do mais novo ao mais velho (do banco inteiro: um pedido é anterior ao cargo).
CREATE VIEW v_pedido AS
SELECT id, tipo, estado, arquivo, sha256, nome_original, parametros, mensagem, cargo, criado_em,
       atualizado_em
FROM pedido;

-- As notas vivas do cargo em uso que o dono já abriu (v_nota é do escopo).
CREATE VIEW v_nota_leitura AS
SELECT l.nota, l.primeira, l.ultima
FROM nota_leitura AS l
JOIN v_nota AS n ON n.chave = l.nota;

PRAGMA user_version = 20;
