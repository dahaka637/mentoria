-- db_esquema_12.sql — migração 12: a Evolução nova. O relatório do agente passa a ter as seções da
-- tela, e o agente diz em que etapa do estudo o dono está.
--
-- observacao.tipo ganha 'situacao' (Situação atual), 'conclusao' (Conclusão do agente) e 'outro'
-- (Outras observações), ao lado de 'atencao' (Pontos críticos identificados), 'avanco' (Evolução e
-- pontos positivos) e 'recomendacao' (Planejamento e próximos passos). Um CHECK não muda no lugar:
-- a tabela é refeita com as mesmas colunas e linhas (o rowid de cada observação fica). v_observacao
-- volta com o escrito_em do lote ("Atualizado em" na tela).
--
-- observacao_etapa: a etapa que o relatório declara ("etapa" na raiz do arquivo), uma por lote. A
-- tela usa a do lote mais recente; as duas primeiras (montagem do edital e planejamento) ela também
-- deduz dos dados.
--
-- Roda como as anteriores: numa transação, sobre a versão 11, e termina gravando
-- PRAGMA user_version = 12.

DROP VIEW v_observacao;

CREATE TABLE observacao_nova (
    chave        TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                         AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo         TEXT NOT NULL CHECK (tipo IN ('situacao', 'atencao', 'avanco', 'recomendacao',
                                               'conclusao', 'outro')),
    data         TEXT NOT NULL CHECK (date(data) IS data),
    texto        TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 2000),
    base         TEXT NOT NULL CHECK (length(base) BETWEEN 1 AND 200),
    acao         TEXT CHECK (length(acao) BETWEEN 1 AND 160),
    dia          TEXT CHECK (date(dia) IS dia),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote         INTEGER NOT NULL REFERENCES ia_lote (id),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em)
) STRICT;

INSERT INTO observacao_nova (rowid, chave, tipo, data, texto, base, acao, dia, autor, lote,
                             importado_em)
SELECT rowid, chave, tipo, data, texto, base, acao, dia, autor, lote, importado_em
FROM observacao;

DROP TABLE observacao;
ALTER TABLE observacao_nova RENAME TO observacao;
CREATE INDEX observacao_data ON observacao (data);

CREATE TABLE observacao_etapa (
    lote  INTEGER PRIMARY KEY REFERENCES ia_lote (id),
    etapa TEXT NOT NULL CHECK (etapa IN ('edital', 'planejamento', 'teoria', 'revisao',
                                         'simulados', 'reta-final'))
) STRICT;

-- As observações com o lote: a chave e quando o agente leu o banco para escrevê-las.
CREATE VIEW v_observacao AS
SELECT o.rowid AS id, o.chave, o.tipo, o.data, o.texto, o.base, o.acao, o.dia, o.autor,
       l.chave AS lote, o.lote AS lote_id, l.escrito_em, o.importado_em
FROM observacao AS o
JOIN ia_lote AS l ON l.id = o.lote;

-- A etapa do estudo declarada no relatório mais recente que declarou uma (vazia = nenhum).
CREATE VIEW v_etapa AS
SELECT e.etapa, l.chave AS lote, l.escrito_em
FROM observacao_etapa AS e
JOIN ia_lote AS l ON l.id = e.lote
ORDER BY l.escrito_em DESC, l.id DESC
LIMIT 1;

PRAGMA user_version = 12;
