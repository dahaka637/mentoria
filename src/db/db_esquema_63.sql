-- db_esquema_63.sql — os materiais feitos pelo agente (brain/API/modelos/material/README.md): o PDF
-- que ele imprime em <pasta do banco>/brain/materiais (mentoria-agente material pdf), cadastrado com
-- o link "materiais/<nome>.pdf" (db_material_own, que link_problema passa a aceitar). A tabela não
-- muda: v_material ganha `proprio` (1 = feito pelo agente) e a origem dele, "Feito pelo agente" (a
-- mesma de db_material_link_origin, que as telas usam), pela regra de db_material_own: o nome depois
-- de "materiais/" sem pasta, sem começar por ".", terminado em .pdf sem diferença de caixa.

DROP VIEW v_material;

CREATE VIEW v_material AS
SELECT m.chave, m.item, g.chave = m.item AS item_existe, g.chave AS grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, g.assunto,
       a.nome AS assunto_nome, g.materia, g.materia_nome, g.materia_ordem,
       m.tipo, t.nome AS tipo_nome, m.titulo, m.link,
       CASE WHEN m.youtube IS NOT NULL THEN coalesce(y.canal, 'YouTube')
            WHEN m.link GLOB 'materiais/?*.[pP][dD][fF]' AND substr(m.link, 11) NOT GLOB '*[/\]*'
                 AND substr(m.link, 11) NOT GLOB '.*' THEN 'Feito pelo agente'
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
                                    'descricao', m.descricao, 'ordem', m.ordem)) AS json,
       m.link GLOB 'materiais/?*.[pP][dD][fF]' AND substr(m.link, 11) NOT GLOB '*[/\]*'
           AND substr(m.link, 11) NOT GLOB '.*' AS proprio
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

PRAGMA user_version = 63;
