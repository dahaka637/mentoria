-- agente_conferir.sql — o que falta para o planejamento do edital em estudo estar inteiro (a
-- operação conferir e o resultado do pedido concluir, agente_consultas.c; brain/API/operacoes.md,
-- "conferir"): um objeto com as pendências, os avisos e os números. Só informa: o agente usa para se
-- reconferir, e nada é recusado por ela.
-- O planejamento vem em pedidos separados (brain/metodologias/README.md): a análise do edital
-- entrega o Edital, a ficha e o plano de etapas com as datas, do início dos estudos à véspera da
-- prova; cada pedido de montar a etapa entrega o cronograma da etapa atual, inteiro. Por isso o
-- cronograma ausente é aviso, não pendência, e os dias sem plano contam só dentro do que já foi
-- montado.
-- ?1: o pedido (ou NULL), que diz o tipo e o início dos estudos (o "inicio" dos parâmetros, se ainda
-- não passou). Sem ele, o pedido que importou o edital, ou o em andamento, ou o pós-edital.
WITH RECURSIVE
r AS (
    SELECT coalesce((SELECT id FROM pedido WHERE id = ?1),
                    (SELECT id FROM pedido WHERE cargo = (SELECT cargo FROM v_escopo)
                     ORDER BY id DESC LIMIT 1),
                    (SELECT id FROM pedido WHERE estado = 'em_andamento' ORDER BY id DESC LIMIT 1))
               AS id
),
b AS (
    SELECT (SELECT cargo FROM v_escopo) AS cargo, (SELECT hoje FROM v_virada) AS hoje,
           (SELECT e.prova_em FROM cargo AS c JOIN edital AS e ON e.chave = c.edital
            WHERE c.chave = (SELECT cargo FROM v_escopo)) AS prova,
           coalesce((SELECT p.tipo FROM pedido AS p, r WHERE p.id = r.id), 'analise_edital') AS tipo,
           (SELECT json_extract(p.parametros, '$.inicio') FROM pedido AS p, r WHERE p.id = r.id)
               AS pedido_inicio
),
i AS (
    SELECT b.*, (SELECT min(data) FROM crono_dia WHERE data >= b.hoje) AS primeiro,
           (SELECT max(data) FROM crono_dia) AS planejado_ate
    FROM b
),
-- A janela que o plano precisa cobrir sem buraco: do primeiro dia planejado de hoje em diante até a
-- véspera da prova (no pré-edital, 24 semanas no máximo); sem plano nenhum, a partir de hoje.
k AS (
    SELECT i.*,
           CASE WHEN pedido_inicio IS NOT NULL AND date(pedido_inicio) IS pedido_inicio
                THEN max(hoje, pedido_inicio)
                ELSE coalesce(primeiro, hoje) END AS inicio
    FROM i
),
j AS (
    SELECT k.*,
           CASE WHEN tipo = 'plano_pre_edital'
                THEN min(date(prova, '-1 day'), date(inicio, '+167 days'))
                ELSE min(date(prova, '-1 day'), date(hoje, '+3660 days')) END AS ate
    FROM k
),
dias (d) AS (
    SELECT inicio FROM j WHERE inicio <= ate
    UNION ALL
    SELECT date(d, '+1 day') FROM dias, j WHERE d < j.ate
),
mat AS (
    SELECT m.chave, m.nome,
           (SELECT count(*) FROM v_item AS t
            WHERE t.materia = m.chave AND t.topico AND t.chave <> m.chave) AS topicos
    FROM v_item AS m
    WHERE m.chave = m.materia
),
fora AS (SELECT chave FROM v_topico WHERE blocos = 0 AND marcado_em IS NULL),
-- O plano de etapas: a primeira e a última data, os buracos entre uma etapa e a seguinte, e a etapa
-- de agora (a que contém o início da janela, ou a primeira que vem depois).
pe AS (SELECT * FROM v_etapa_plano),
pe_limites AS (SELECT min(inicio) AS de, max(fim) AS ate, count(*) AS etapas FROM pe),
pe_buraco AS (
    SELECT a.etapa AS antes, a.fim, b.etapa AS depois, b.inicio
    FROM pe AS a JOIN pe AS b ON b.ordem = (SELECT min(ordem) FROM pe WHERE ordem > a.ordem)
    WHERE b.inicio > date(a.fim, '+1 day')
),
pe_atual AS (
    SELECT pe.* FROM pe, k
    WHERE pe.fim >= k.inicio
    ORDER BY pe.inicio LIMIT 1
),
-- O cronograma montado: os dias sem plano contam do início da janela até o último dia planejado
-- (não até a prova: as etapas seguintes vêm em pedidos próprios).
montado AS (
    SELECT d FROM dias, i WHERE i.planejado_ate IS NOT NULL AND d <= i.planejado_ate
),
falta_montado AS (SELECT d FROM montado WHERE d NOT IN (SELECT data FROM crono_dia)),
p (codigo, mensagem) AS (
    SELECT 'sem_edital',
           'nenhum edital em estudo: importe o edital (brain/API/conteudo/edital.md)'
    FROM j WHERE cargo IS NULL
    UNION ALL
    SELECT 'edital_vazio', 'o edital não tem nenhum tópico: importe o conteúdo programático '
                           || 'inteiro do PDF'
    FROM j WHERE cargo IS NOT NULL AND NOT EXISTS (SELECT 1 FROM v_item WHERE topico)
    UNION ALL
    SELECT 'materia_sem_topicos',
           printf('a matéria "%s" não tem tópicos: divida-a pelos assuntos e tópicos do conteúdo '
                  || 'programático', nome)
    FROM mat WHERE topicos = 0
    UNION ALL
    SELECT 'sem_ficha', 'o edital não tem a ficha: monte-a e importe-a (brain/API/conteudo/ficha.md)'
    FROM j WHERE cargo IS NOT NULL AND NOT EXISTS (SELECT 1 FROM cargo_ficha WHERE cargo = j.cargo)
    UNION ALL
    SELECT 'sem_plano_de_etapas',
           'o plano de etapas não está na Evolução: cada etapa com as datas, do início dos estudos '
           || 'à véspera da prova ("etapas" nas observações: brain/API/conteudo/observacoes.md)'
    FROM j WHERE cargo IS NOT NULL AND NOT EXISTS (SELECT 1 FROM pe)
    UNION ALL
    SELECT 'plano_de_etapas_incompleto',
           printf('o plano de etapas vai de %s a %s, e a preparação vai de %s a %s: as etapas '
                  || 'cobrem todos os dias, do início dos estudos à véspera da prova',
                  l.de, l.ate, j.inicio, j.ate)
    FROM j, pe_limites AS l
    WHERE l.etapas > 0 AND j.ate IS NOT NULL AND (l.de > j.inicio OR l.ate < j.ate)
    UNION ALL
    SELECT 'plano_de_etapas_com_buraco',
           printf('entre a etapa "%s" (até %s) e a "%s" (de %s) há dias sem etapa: uma começa no '
                  || 'dia seguinte ao fim da outra', antes, fim, depois, inicio)
    FROM pe_buraco
    UNION ALL
    SELECT 'dias_sem_plano',
           printf('%d dia(s) sem plano entre %s e %s, dentro do que já foi montado (o primeiro: '
                  || '%s): planeje cada um (folga é um dia com "blocos": [])',
                  (SELECT count(*) FROM falta_montado), inicio, planejado_ate,
                  (SELECT min(d) FROM falta_montado))
    FROM j WHERE primeiro IS NOT NULL AND EXISTS (SELECT 1 FROM falta_montado)
    UNION ALL
    SELECT 'etapa_incompleta',
           printf('o cronograma vai até %s, e a etapa "%s" vai até %s: monte-a inteira (ou, se ela '
                  || 'acabou, a próxima)', j.planejado_ate, a.etapa, a.fim)
    FROM j, pe_atual AS a
    WHERE j.primeiro IS NOT NULL AND j.planejado_ate < min(a.fim, j.ate)
),
a (codigo, mensagem) AS (
    SELECT 'sem_cronograma',
           'o cronograma ainda não foi montado: é o pedido de montar a etapa, depois da análise do '
           || 'edital'
    FROM j WHERE cargo IS NOT NULL AND primeiro IS NULL AND inicio <= ate
    UNION ALL
    SELECT 'materia_com_poucos_topicos',
           printf('a matéria "%s" tem só %d tópico(s): confira contra o PDF se o conteúdo dela '
                  || 'está inteiro', nome, topicos)
    FROM mat WHERE topicos BETWEEN 1 AND 2
    UNION ALL
    SELECT 'topicos_fora_do_plano',
           printf('%d tópico(s) ainda não estudado(s) fora de todos os blocos do cronograma '
                  || '(v_nunca_planejado): o estudo teórico passa por todos eles; confira se entram '
                  || 'na etapa montada ou nas próximas', (SELECT count(*) FROM fora))
    FROM j WHERE primeiro IS NOT NULL AND EXISTS (SELECT 1 FROM fora)
    UNION ALL
    SELECT 'sem_nota_minima',
           'o cargo está sem nota mínima: se o edital elimina abaixo de uma nota (no total ou numa '
           || 'matéria), grave-a no edital (nota_minima_centesimos) e os mínimos por matéria na '
           || 'ficha de regras e na nota da matéria'
    FROM j
    WHERE cargo IS NOT NULL AND tipo <> 'plano_pre_edital'
      AND coalesce((SELECT nota_minima_centesimos FROM cargo WHERE chave = j.cargo), 0) = 0
)
SELECT json_object(
    'completo', json(iif((SELECT count(*) FROM p) = 0, 'true', 'false')),
    'pendencias', json((SELECT json_group_array(json_object('codigo', codigo, 'mensagem', mensagem))
                        FROM p)),
    'avisos', json((SELECT json_group_array(json_object('codigo', codigo, 'mensagem', mensagem))
                    FROM a)),
    'edital', json_object(
        'chave', cargo, 'materias', (SELECT count(*) FROM mat),
        'topicos', (SELECT count(*) FROM v_item WHERE topico),
        'ficha', json(iif(EXISTS (SELECT 1 FROM cargo_ficha WHERE cargo = j.cargo), 'true',
                          'false'))),
    'plano_etapas', json((SELECT json_group_array(json_object('etapa', etapa, 'inicio', inicio,
                                                              'fim', fim, 'dias', dias))
                          FROM (SELECT * FROM pe ORDER BY ordem))),
    'etapa_atual', json((SELECT json_object('etapa', etapa, 'inicio', inicio, 'fim', fim)
                         FROM pe_atual)),
    'cronograma', json_object(
        'tipo', tipo, 'hoje', hoje, 'prova_em', prova, 'inicio', inicio, 'ate', ate,
        'planejado_ate', planejado_ate, 'dias_sem_plano', (SELECT count(*) FROM falta_montado),
        'primeiros_sem_plano', json((SELECT json_group_array(d)
                                     FROM (SELECT d FROM falta_montado ORDER BY d LIMIT 10)))),
    'topicos_fora_do_plano', json_object(
        'total', (SELECT count(*) FROM fora),
        'exemplos', json((SELECT json_group_array(chave)
                          FROM (SELECT chave FROM fora ORDER BY chave LIMIT 10)))),
    'etapa', (SELECT etapa FROM v_etapa))
FROM j
