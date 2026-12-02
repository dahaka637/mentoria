-- db_esquema_8.sql — migração 8: o tipo de material "legislacao" (Legislação) e os ícones novos de
-- dois tipos de bloco. Lei, decreto, resolução, súmula ou norma, no site oficial ou em PDF, ganha
-- um tipo próprio (com a imagem padronizada do livro da lei na tela); "outro" fica para o resto.
--
-- Roda como as anteriores: numa transação, sobre a versão 7, e termina gravando PRAGMA user_version = 8.
-- Nenhum material muda de tipo sozinho: o agente reclassifica as leis numa importação.

-- A ordem é UNIQUE: "outro" vai para o fim antes de "legislacao" entrar no lugar dele.
UPDATE material_tipo SET ordem = 4,
    descricao = 'O que não cabe nos outros: página na web, planilha, mapa mental, áudio, site interativo.'
WHERE chave = 'outro';

INSERT INTO material_tipo (chave, ordem, nome, icone, singular, plural, descricao) VALUES
    ('legislacao', 3, 'Legislação', 'scale-balanced', 'lei', 'leis',
     'Texto de norma: lei, decreto, resolução, súmula, regimento, no site oficial ou em PDF.');

-- Os ícones dos tipos de bloco que o Cronograma mostra no ladrilho do bloco (no lugar do número): a
-- teoria é o livro com marcador e o simulado, a prancheta com a lista.
UPDATE crono_tipo SET icone = 'book-bookmark' WHERE chave = 'teoria';
UPDATE crono_tipo SET icone = 'clipboard-list' WHERE chave = 'simulado';

-- Os textos de um tópico (v_material_topico.textos) são os PDFs e a legislação ("artigo" saiu na 6).
DROP VIEW v_material_topico;

CREATE VIEW v_material_topico AS
SELECT t.chave, t.nome, t.rotulo, t.pos, t.materia, t.materia_nome, t.materia_pontos, t.marcado_em,
       count(v.chave) AS materiais,
       count(v.chave) FILTER (WHERE v.grupo = t.chave) AS proprios,
       count(v.estudado_em) AS estudados,
       count(v.chave) FILTER (WHERE v.tipo = 'video') AS videos,
       count(v.chave) FILTER (WHERE v.tipo IN ('pdf', 'legislacao')) AS textos,
       coalesce(sum(v.segundos), 0) AS segundos
FROM v_item AS t
LEFT JOIN v_material AS v
       ON NOT v.geral
      AND (v.grupo = t.chave OR (t.chave > v.grupo || '/' AND t.chave < v.grupo || '0'))
WHERE t.topico
GROUP BY t.chave;

PRAGMA user_version = 8;
