-- db_esquema_24.sql — o tempo de estudo da semana em v_ritmo (brain/API/banco-de-dados.md, "As
-- visões e os indicadores").
--
-- `horas_foco_7d` somava `sessao_foco`, o cronômetro que o app não tem mais: com dado novo, dava
-- sempre zero, e o agente planejava como se o dono não estudasse. A coluna vira `horas_estudo_7d`,
-- o tempo de estudo (v_tempo_estudo: materiais estudados, respostas de treino, simulados entregues)
-- dos 7 dias de estudo antes de hoje. O resto da visão é o da migração 18.

DROP VIEW v_ritmo;
CREATE VIEW v_ritmo AS
WITH RECURSIVE
    hoje (d) AS (SELECT hoje FROM v_virada),
    c AS (
        SELECT c.chave, e.prova_em, e.prova_confirmada
        FROM cargo AS c
        JOIN edital AS e ON e.chave = c.edital
        WHERE c.chave = (SELECT cargo FROM v_escopo)
    ),
    t AS (
        SELECT count(*) AS topicos, count(marcado_em) AS marcados,
               count(*) FILTER (WHERE marcado_em > date((SELECT d FROM hoje), '-14 days'))
                   AS marcados_14d
        FROM v_item
        WHERE topico
    ),
    s AS (
        SELECT coalesce(sum(segundos), 0) AS segundos_7d
        FROM v_tempo_estudo
        WHERE dia >= date((SELECT d FROM hoje), '-7 days') AND dia < (SELECT d FROM hoje)
    ),
    a AS (
        SELECT count(*) AS blocos_14d, count(concluido_em) AS feitos_14d
        FROM v_bloco
        WHERE NOT adicional AND data < (SELECT d FROM hoje)
          AND data >= date((SELECT d FROM hoje), '-14 days')
    ),
    p AS (SELECT max(data) AS planejado_ate FROM crono_dia),
    dias (d) AS (
        SELECT d FROM hoje
        UNION ALL
        SELECT date(dias.d, '+1 day') FROM dias, c
        WHERE dias.d < c.prova_em AND dias.d < date((SELECT d FROM hoje), '+3660 days')
    ),
    vazio AS (
        SELECT min(d) AS desde, count(*) AS dias
        FROM dias
        WHERE d NOT IN (SELECT data FROM crono_dia)
    )
SELECT c.chave AS cargo, c.prova_em, c.prova_confirmada, hoje.d AS hoje,
       CAST(julianday(c.prova_em) - julianday(hoje.d) AS INTEGER) AS dias_ate_prova,
       t.topicos, t.marcados, t.topicos - t.marcados AS faltam,
       round((t.topicos - t.marcados) * 1.0
             / max(1, julianday(c.prova_em) - julianday(hoje.d)), 2) AS topicos_por_dia_necessarios,
       round(t.marcados_14d / 14.0, 2) AS topicos_por_dia_14d,
       round(s.segundos_7d / 3600.0, 1) AS horas_estudo_7d,
       a.blocos_14d, a.feitos_14d, p.planejado_ate,
       vazio.desde AS sem_plano_desde, vazio.dias AS dias_sem_plano
FROM c, t, s, a, p, hoje, vazio;

PRAGMA user_version = 24;
