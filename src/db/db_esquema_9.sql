-- db_esquema_9.sql — migração 9: a dificuldade percebida nas respostas de um simulado aberto. A
-- prova do simulado passou a ser uma página só, com todas as questões, e o dono marca em cada uma a
-- dificuldade que sentiu (Fácil, Média ou Difícil) junto com a resposta e a marcação de revisão. A
-- sessão guarda a escolha até a entrega, que a copia para a tentativa (tentativa.dificuldade, a
-- mesma do treino).
--
-- Roda como as anteriores: numa transação, sobre a versão 8, e termina gravando
-- PRAGMA user_version = 9.

ALTER TABLE simulado_resposta
    ADD COLUMN dificuldade TEXT CHECK (dificuldade IN ('facil', 'media', 'dificil'));

PRAGMA user_version = 9;
