-- db_esquema_44.sql — a conversa com o assistente é de um edital (cada edital é uma sessão do
-- agente, bem separada; "Nova conversa" começa outra no mesmo edital).
--
-- assistente_conversa.cargo: o cargo em que a conversa começou (null: sem edital, antes do
-- primeiro). O chat mostra a mais nova do cargo em uso; sem nenhuma, a mais nova de todas se ela é
-- sem edital, que o primeiro pedido nele adota (a conversa que montou o primeiro edital continua
-- nele). As conversas de antes ficam com o cargo ativo. A coluna não aponta para cargo: a conversa
-- é histórico, e um cargo que sai não a apaga.
--
-- Roda como as anteriores: numa transação, sobre a versão 43, e termina gravando
-- PRAGMA user_version = 44.

ALTER TABLE assistente_conversa ADD COLUMN cargo TEXT
    CHECK (cargo IS NULL OR (cargo GLOB '?*/?*' AND cargo NOT GLOB '*/*/*'
                             AND cargo NOT GLOB '*[^a-z0-9/-]*'));

UPDATE assistente_conversa
SET cargo = (SELECT valor FROM configuracao
             WHERE chave = 'cargo_ativo' AND valor IN (SELECT chave FROM cargo));

CREATE INDEX assistente_conversa_cargo ON assistente_conversa (cargo, id);

PRAGMA user_version = 44;
