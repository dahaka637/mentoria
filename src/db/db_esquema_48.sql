-- db_esquema_48.sql — o perfil de permissões do agente de IA.
--
-- restrito: a CLI escreve só no brain e muda o banco pelo MCP da ferramenta (mentoria-agente mcp),
-- sem terminal; completo: a CLI roda sem pedir aprovação (o de antes). Um registro que já existia
-- fica completo (nada muda por baixo de quem já usa); um registro novo escolhe (o padrão do
-- programa é o restrito, onde a CLI o oferece).
--
-- Roda como as anteriores: numa transação, sobre a versão 47, e termina gravando
-- PRAGMA user_version = 48.

ALTER TABLE agente_ia ADD COLUMN perfil TEXT NOT NULL DEFAULT 'completo'
    CHECK (perfil IN ('restrito', 'completo'));

PRAGMA user_version = 48;
