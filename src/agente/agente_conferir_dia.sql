-- agente_conferir_dia.sql — o que falta para um dia do edital em estudo estar preparado (a
-- operação conferir --dia, agente_consultas.c; brain/API/operacoes.md, "conferir"): um objeto com
-- as pendências, os avisos e os números. Só informa, como a outra conferência.
-- ?1: o dia (AAAA-MM-DD). O que cada tipo de bloco espera é a regra do app (crono_block_missing,
-- cronograma_ligacoes.c): teoria e leitura, os materiais e a bateria; questões, a bateria; revisão,
-- as notas dos tópicos; simulado, o simulado; discursiva, as discursivas. O bloco adicional, o
-- retomado noutro dia e o descartado não esperam nada.
WITH
d AS (SELECT ?1 AS data),
b AS (
    SELECT cb.chave, cb.tipo, cb.titulo, cb.minutos
    FROM crono_bloco AS cb, d
    WHERE cb.data = d.data AND NOT cb.adicional
      AND NOT EXISTS (SELECT 1 FROM crono_bloco_origem AS o
                      WHERE o.origem_data = cb.data AND o.origem_bloco = cb.chave)
      AND NOT EXISTS (SELECT 1 FROM crono_bloco_descarte AS x
                      WHERE x.data = cb.data AND x.bloco = cb.chave)
),
it AS (
    SELECT i.bloco, i.tipo
    FROM v_bloco_item_todos AS i, d
    WHERE i.cargo = (SELECT cargo FROM v_escopo) AND i.data = d.data
),
falta (bloco, ordem, oque) AS (
    SELECT chave, 1, 'os materiais' FROM b
    WHERE tipo IN ('teoria', 'leitura')
      AND NOT EXISTS (SELECT 1 FROM it WHERE it.bloco = b.chave AND it.tipo = 'material')
    UNION ALL
    SELECT chave, 2, 'a bateria de questões' FROM b
    WHERE tipo IN ('teoria', 'leitura', 'questoes')
      AND NOT EXISTS (SELECT 1 FROM it WHERE it.bloco = b.chave AND it.tipo = 'bateria')
    UNION ALL
    SELECT chave, 3, 'as notas de revisão dos tópicos' FROM b
    WHERE tipo = 'revisao'
      AND NOT EXISTS (SELECT 1 FROM it WHERE it.bloco = b.chave AND it.tipo = 'nota')
    UNION ALL
    SELECT chave, 4, 'o simulado' FROM b
    WHERE tipo = 'simulado'
      AND NOT EXISTS (SELECT 1 FROM it WHERE it.bloco = b.chave AND it.tipo = 'simulado')
    UNION ALL
    SELECT chave, 5, 'as discursivas' FROM b
    WHERE tipo = 'discursiva'
      AND NOT EXISTS (SELECT 1 FROM it WHERE it.bloco = b.chave AND it.tipo = 'discursiva')
),
mat AS (
    SELECT bm.bloco, m.chave, m.titulo, m.tipo, m.segundos, m.youtube_situacao
    FROM crono_bloco_material AS bm
    JOIN v_material AS m ON m.chave = bm.material, d
    WHERE bm.data = d.data AND bm.bloco IN (SELECT chave FROM b)
),
soma AS (
    SELECT b.chave, b.titulo, b.tipo, b.minutos, sum(mat.segundos) / 60 AS materiais_min,
           count(mat.chave) AS materiais
    FROM b JOIN mat ON mat.bloco = b.chave
    GROUP BY b.chave
),
p (codigo, mensagem) AS (
    SELECT 'dia_sem_plano',
           printf('o dia %s não tem plano: ele precisa estar no cronograma antes de ser preparado',
                  data)
    FROM d WHERE NOT EXISTS (SELECT 1 FROM crono_dia WHERE crono_dia.data = d.data)
    UNION ALL
    SELECT 'bloco_aguarda',
           printf('o bloco "%s" (%s, %s) aguarda: %s', b.titulo, b.chave, b.tipo,
                  (SELECT group_concat(f.oque, ' e ') FROM
                      (SELECT oque FROM falta WHERE falta.bloco = b.chave ORDER BY ordem) AS f))
    FROM b WHERE EXISTS (SELECT 1 FROM falta WHERE falta.bloco = b.chave)
    UNION ALL
    SELECT 'material_sem_duracao',
           printf('o material "%s" (%s) não tem duração: o vídeo leva a do YouTube; o texto, a '
                  || 'conta do trecho que o bloco pede (método 03 §2)', titulo, chave)
    FROM (SELECT DISTINCT chave, titulo, segundos FROM mat) WHERE segundos IS NULL
    UNION ALL
    SELECT 'video_indisponivel',
           printf('o vídeo "%s" (%s) está indisponível no YouTube: troque por outro', titulo,
                  chave)
    FROM (SELECT DISTINCT chave, titulo, youtube_situacao FROM mat)
    WHERE youtube_situacao = 'indisponivel'
),
a (codigo, mensagem) AS (
    SELECT 'materiais_acima_do_bloco',
           printf('os materiais do bloco "%s" somam %d min para um bloco de %d min: confira as '
                  || 'durações e o recorte', titulo, materiais_min, minutos)
    FROM soma WHERE materiais_min > minutos * 3 / 2
    UNION ALL
    SELECT 'materiais_abaixo_do_bloco',
           printf('os materiais do bloco "%s" somam só %d min para um bloco de %d min: confira se '
                  || 'cada duração é a do trecho inteiro, pela conta do 04 §2 (páginas ou palavras '
                  || '÷ velocidade × c)', titulo, materiais_min, minutos)
    FROM soma WHERE tipo IN ('teoria', 'leitura') AND materiais_min * 4 < minutos
)
SELECT json_object(
    'completo', json(iif((SELECT count(*) FROM p) = 0, 'true', 'false')),
    'pendencias', json((SELECT json_group_array(json_object('codigo', codigo, 'mensagem', mensagem))
                        FROM p)),
    'avisos', json((SELECT json_group_array(json_object('codigo', codigo, 'mensagem', mensagem))
                    FROM a)),
    'dia', json_object(
        'data', (SELECT data FROM d),
        'blocos', (SELECT count(*) FROM b),
        'minutos', (SELECT coalesce(sum(minutos), 0) FROM b),
        'blocos_aguardando', (SELECT count(DISTINCT bloco) FROM falta),
        'materiais', (SELECT count(DISTINCT chave) FROM mat)))
