-- Migração 56 — o Gemini também escreve como ele mesmo (o agente de IA pode ser o Gemini, e as 13
-- tabelas que guardam quem escreveu cada coisa, o plano, os materiais, as notas, as questões, as
-- observações e a ficha, só aceitavam claude, codex e dono; as correções, as discursivas e a
-- personalização já aceitavam gemini).
--
-- Ampliar um CHECK não muda nenhuma linha (as que existem continuam valendo): é o procedimento da
-- documentação do SQLite para mudar uma restrição sem reconstruir a tabela ("ALTER TABLE", "Making
-- Other Kinds Of Table Schema Changes"): o texto de cada tabela muda em sqlite_schema; o RESET
-- relê o esquema nesta conexão; e o comando de esquema do fim sobe o schema_version, que faz as
-- outras conexões relerem o esquema. O PRAGMA integrity_check do teste de esquema confere o
-- resultado (test_esquema_base compara este banco com o da cadeia).

PRAGMA writable_schema = ON;

UPDATE sqlite_schema
SET sql = replace(sql, 'autor IN (''claude'', ''codex'', ''dono'')',
                  'autor IN (''claude'', ''codex'', ''gemini'', ''dono'')')
WHERE type = 'table' AND instr(sql, 'autor IN (''claude'', ''codex'', ''dono'')') > 0;

PRAGMA writable_schema = RESET;

-- O comando de esquema que sobe o schema_version (as outras conexões relêem o esquema novo).
CREATE TABLE migracao_56 (x INTEGER) STRICT;
DROP TABLE migracao_56;

PRAGMA user_version = 56;
