-- db_esquema_6.sql — migração 6: o tipo de material "artigo" deixa de existir. Os materiais de estudo
-- são Vídeo, PDF ou Outro (apontamento 15 do redesenho): o que era artigo (texto na web) vira "outro".
--
-- Roda como as anteriores: numa transação, sobre a versão 5, e termina gravando PRAGMA user_version = 6.
-- As marcações de estudo (material_feito) estão presas à chave do material, que não muda.

UPDATE material SET tipo = 'outro' WHERE tipo = 'artigo';

DELETE FROM material_tipo WHERE chave = 'artigo';

UPDATE material_tipo SET ordem = 3,
    descricao = 'O que não cabe nos outros: texto na web (lei no site oficial, página de órgão público), planilha, mapa mental, áudio, site interativo.'
WHERE chave = 'outro';

PRAGMA user_version = 6;
