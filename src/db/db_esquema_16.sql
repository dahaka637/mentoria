-- db_esquema_16.sql — migração 16: a pausa do simulado. O dono pausa a prova (o botão do rodapé): o
-- relógio para, as questões somem até ele continuar, e o tempo pausado não conta.
--
-- simulado_sessao ganha:
--   pausada_em:     quando a sessão aberta foi pausada; NULL = correndo. A pausa vale com o app
--                   fechado: o relógio da prova é o do calendário;
--   pausa_segundos: quanto a sessão já ficou pausada. Ao continuar, limite_em avança o tempo da
--                   pausa (o que faltava continua faltando) e ele se soma aqui; a entrega tira as
--                   pausas de segundos (o tempo de prova de v_simulado_sessao).
--
-- Roda como as anteriores: numa transação, sobre a versão 15, e termina gravando
-- PRAGMA user_version = 16.

ALTER TABLE simulado_sessao ADD COLUMN pausada_em TEXT CHECK (datetime(pausada_em) IS pausada_em);
ALTER TABLE simulado_sessao ADD COLUMN pausa_segundos INTEGER NOT NULL DEFAULT 0
    CHECK (pausa_segundos >= 0);

PRAGMA user_version = 16;
