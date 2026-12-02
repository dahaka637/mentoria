-- db_esquema_47.sql — o rascunho da discursiva no banco.
--
-- A folha que o dono escreve e ainda não enviou vivia só na memória do app: fechar o app levava o
-- texto. Agora ela fica aqui, uma linha por discursiva, gravada pela fila do app (ao sair da folha,
-- a cada pausa da escrita e ao fechar) e apagada quando a resposta é enviada (na mesma transação) ou
-- quando a folha fica vazia. A formatação é a da resposta (discursiva_resposta.formatacao, migração
-- 38). Um rascunho não é estudo feito: não entra no diário. As discursivas de um simulado têm o
-- rascunho delas na sessão (simulado_resposta), como antes.
--
-- Roda como as anteriores: numa transação, sobre a versão 46, e termina gravando
-- PRAGMA user_version = 47.

CREATE TABLE discursiva_rascunho (
    discursiva  TEXT PRIMARY KEY REFERENCES discursiva (chave),
    texto       TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 40000),
    formatacao  TEXT CHECK (formatacao IS NULL OR (json_valid(formatacao)
                                                   AND length(formatacao) <= 400000)),
    segundos    INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em)
) STRICT, WITHOUT ROWID;

PRAGMA user_version = 47;
