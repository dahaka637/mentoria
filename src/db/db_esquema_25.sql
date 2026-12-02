-- db_esquema_25.sql — as visões dos materiais sem calcular o cargo inteiro a cada consulta
-- (brain/API/banco-de-dados.md, "Materiais").
--
-- v_material guardava cada material vivo do cargo numa tabela temporária (a CTE `vivo`,
-- MATERIALIZED) antes de qualquer filtro: abrir uma matéria, ler um material pela chave (o bloco do
-- Cronograma) ou contar as matérias calculava os 30 mil materiais do banco de volume massivo, com o
-- domínio de cada link numa segunda tabela temporária. Agora a visão é uma consulta só, que o SQLite
-- abre dentro de quem a lê: o filtro de quem lê (a chave do material, a faixa de chaves de uma
-- matéria) chega à tabela pelo índice. O grupo sai uma vez por material, na junção com v_item (as
-- outras colunas usam a linha dela), e o domínio e o nome do arquivo são contas da própria linha.
-- As colunas, a ordem delas e as linhas são as mesmas da migração 18 (conferido com EXCEPT nos
-- bancos de volume); o domínio usa o trecho de letras, algarismos, '.' e '-' depois de "://" (o
-- mesmo que antes cortava na primeira ':', a porta).
--
-- v_material_materia soma v_material uma vez, por matéria, e junta as matérias do cargo (sem
-- material, zeros), em vez de juntar cada matéria com a visão inteira.

DROP VIEW v_material;
CREATE VIEW v_material AS
SELECT m.chave, m.item, g.chave = m.item AS item_existe, g.chave AS grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, g.assunto,
       a.nome AS assunto_nome, g.materia, g.materia_nome, g.materia_ordem,
       m.tipo, t.nome AS tipo_nome, m.titulo, m.link,
       CASE WHEN m.youtube IS NOT NULL THEN coalesce(y.canal, 'YouTube')
            WHEN m.link GLOB '[hH][tT][tT][pP]://*' OR m.link GLOB '[hH][tT][tT][pP][sS]://*' THEN
                (SELECT substr(d, 1 + 4 * (d GLOB 'www.*'))
                 FROM (SELECT lower(substr(r, 1, length(r) - length(ltrim(r,
                           'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-'))))
                           AS d
                       FROM (SELECT substr(m.link, instr(m.link, '://') + 3) AS r)))
            ELSE (SELECT substr(b, length(rtrim(b, replace(b, '/', ''))) + 1)
                  FROM (SELECT replace(m.link, '\', '/') AS b))
       END AS origem,
       m.youtube, y.titulo AS youtube_titulo, y.canal AS youtube_canal,
       CASE WHEN m.youtube IS NULL THEN NULL
            WHEN y.dados = 'buscar' OR y.imagem = 'buscar' THEN 'buscando'
            WHEN y.dados = 'ausente' AND y.imagem = 'ausente' THEN 'indisponivel'
            WHEN y.dados = 'ausente' OR y.imagem = 'ausente' THEN 'parcial'
            ELSE 'pronto'
       END AS youtube_situacao,
       m.segundos,
       CASE WHEN m.segundos IS NULL THEN NULL
            WHEN m.segundos < 3600 THEN printf('%d:%02d', m.segundos / 60, m.segundos % 60)
            ELSE printf('%d:%02d:%02d', m.segundos / 3600, m.segundos / 60 % 60, m.segundos % 60)
       END AS duracao,
       m.descricao, m.ordem, m.autor, l.chave AS lote, m.criado_em, m.alterado_em, f.estudado_em,
       json_patch('{}', json_object('chave', m.chave, 'item', m.item, 'tipo', m.tipo,
                                    'titulo', m.titulo, 'link', m.link, 'duracao',
                                    CASE WHEN m.segundos IS NULL THEN NULL
                                         WHEN m.segundos < 3600
                                             THEN printf('%d:%02d', m.segundos / 60,
                                                         m.segundos % 60)
                                         ELSE printf('%d:%02d:%02d', m.segundos / 3600,
                                                     m.segundos / 60 % 60, m.segundos % 60)
                                    END,
                                    'descricao', m.descricao, 'ordem', m.ordem)) AS json
FROM material AS m
-- O grupo: o próprio item ou, se ele saiu do edital, o item mais próximo acima dele que existe.
LEFT JOIN v_item AS g
       ON g.chave = CASE WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = m.item) THEN m.item
                         ELSE (SELECT i.chave FROM item AS i
                               WHERE i.cargo = (SELECT cargo FROM v_escopo)
                                 AND m.item > i.chave || '/' AND m.item < i.chave || '0'
                               ORDER BY length(i.chave) DESC
                               LIMIT 1)
                    END
LEFT JOIN item AS a ON a.chave = g.assunto
JOIN material_tipo AS t ON t.chave = m.tipo
LEFT JOIN youtube AS y ON y.id = m.youtube
LEFT JOIN material_lote AS l ON l.id = m.lote
LEFT JOIN material_feito AS f ON f.material = m.chave
WHERE m.excluido_em IS NULL
  AND m.item > (SELECT cargo FROM v_escopo) || '/'
  AND m.item < (SELECT cargo FROM v_escopo) || '0';

DROP VIEW v_material_materia;
CREATE VIEW v_material_materia AS
SELECT mt.chave AS materia, mt.nome, mt.ordem,
       coalesce(s.materiais, 0) AS materiais, coalesce(s.estudados, 0) AS estudados,
       coalesce(s.itens, 0) AS itens, coalesce(s.segundos, 0) AS segundos,
       coalesce(s.segundos_estudados, 0) AS segundos_estudados,
       coalesce(s.sem_duracao, 0) AS sem_duracao
FROM item AS mt
LEFT JOIN (SELECT v.materia, count(*) AS materiais, count(v.estudado_em) AS estudados,
                  count(DISTINCT v.grupo) FILTER (WHERE NOT v.geral) AS itens,
                  sum(v.segundos) AS segundos,
                  sum(v.segundos) FILTER (WHERE v.estudado_em IS NOT NULL) AS segundos_estudados,
                  count(*) FILTER (WHERE v.segundos IS NULL) AS sem_duracao
           FROM v_material AS v
           GROUP BY v.materia) AS s
       ON s.materia = mt.chave
WHERE mt.pai IS NULL AND mt.cargo = (SELECT cargo FROM v_escopo);

PRAGMA user_version = 25;
