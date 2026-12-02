-- db_esquema_37.sql — o dia de estudo vira à meia-noite por padrão (às 02h21 de quarta o app ainda
-- mostrava terça). A preferência "dia_vira_as" continua valendo para quem quiser que a madrugada
-- conte para o dia anterior; sem ela (ou fora do formato), a virada passa de "04:00" para "00:00".
-- Avisar resumo_virada da virada nova refaz o dia e a semana de estudo das contas prontas (o
-- gatilho resumo_virada_refaz, migração 26), como numa troca da preferência.

DROP VIEW v_virada;

CREATE VIEW v_virada AS
SELECT vira_as, '-' || vira_as AS desvio, date('now', 'localtime', '-' || vira_as) AS hoje
FROM (
    SELECT coalesce((SELECT valor FROM configuracao
                     WHERE chave = 'dia_vira_as' AND valor GLOB '[01][0-9]:[0-5][0-9]'
                       AND valor < '12:00'),
                    '00:00') AS vira_as
);

UPDATE resumo_virada SET vira_as = (SELECT vira_as FROM v_virada)
WHERE vira_as IS NOT (SELECT vira_as FROM v_virada);

PRAGMA user_version = 37;
