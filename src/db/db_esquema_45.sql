-- db_esquema_45.sql — o cache do YouTube sem órfãs.
--
-- Uma linha de youtube (o oEmbed e a miniatura, ~16 KB em média) vive enquanto algum material a
-- cita. O material excluído continua citando (a lápide: restaurado, ele volta com a miniatura), então
-- só duas coisas deixam uma linha sem ninguém: o link do material que muda para outro vídeo (ou para
-- fora do YouTube) e a linha do material que sai de verdade (um cargo apagado). Os dois gatilhos
-- apagam, nessa hora, a linha que ficou sem material; a primeira instrução limpa as que já estavam
-- assim. Nada na lista do material muda: só o cache.
--
-- Roda como as anteriores: numa transação, sobre a versão 44, e termina gravando
-- PRAGMA user_version = 45.

DELETE FROM youtube
WHERE NOT EXISTS (SELECT 1 FROM material WHERE material.youtube = youtube.id);

CREATE TRIGGER youtube_sem_material_troca
AFTER UPDATE OF youtube ON material
WHEN OLD.youtube IS NOT NULL AND OLD.youtube IS NOT NEW.youtube
BEGIN
    DELETE FROM youtube
    WHERE id = OLD.youtube AND NOT EXISTS (SELECT 1 FROM material WHERE youtube = OLD.youtube);
END;

CREATE TRIGGER youtube_sem_material_saida
AFTER DELETE ON material
WHEN OLD.youtube IS NOT NULL
BEGIN
    DELETE FROM youtube
    WHERE id = OLD.youtube AND NOT EXISTS (SELECT 1 FROM material WHERE youtube = OLD.youtube);
END;

PRAGMA user_version = 45;
