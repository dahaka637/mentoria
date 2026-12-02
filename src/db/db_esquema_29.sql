-- db_esquema_29.sql — o markdown das notas até 500 000 caracteres (era 100 000).
--
-- A prova de fogo do volume (./build.sh volume fogo) quis notas de mais de 100 páginas (80 mil
-- palavras, ~380 KB) e o limite recusava qualquer coisa acima de ~20 páginas. O SQLite não muda o
-- CHECK de uma coluna: a tabela é refeita (copiada, apagada, criada com o limite novo e preenchida
-- com os mesmos rowids). Conferido antes de refazer: `nota` não tem gatilhos próprios (o diário das
-- notas é gravado pelo código; os gatilhos da cobertura moram em nota_item e item_ancestral), e os
-- dois índices dela voltam iguais (a chave e nota_excluida); as visões a citam pelo nome. As tabelas
-- filhas (nota_item, nota_versao, nota_imagem, nota_revisao...) continuam apontando para as mesmas
-- chaves: o migrador desliga as chaves estrangeiras durante a migração e as confere no fim. O
-- limite das versões antigas (nota_versao) já não existia; o de um arquivo citado (2 MiB) cobre os
-- 500 000 caracteres.
--
-- O markdown passa a ser a última coluna. O SQLite grava as colunas na ordem em que são declaradas,
-- e um texto maior que a página continua numa cadeia de páginas de transbordo: para ler uma coluna
-- depois dele (versao, autor, as datas, palavras), percorre a cadeia inteira. Com o markdown no
-- meio, a lista das notas lia todos os textos (10 mil notas, 66 MB) para mostrar só os títulos e
-- as datas; no fim, a linha da nota é lida até o markdown, e o texto só quando é pedido.
CREATE TEMP TABLE migracao_nota AS SELECT rowid AS id, * FROM nota;
DROP TABLE nota;

CREATE TABLE nota (
    chave         TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                          AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo          TEXT NOT NULL REFERENCES nota_tipo (chave),
    titulo        TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    versao        INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    autor         TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote          INTEGER REFERENCES nota_lote (id),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em   TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em   TEXT CHECK (datetime(excluido_em) IS excluido_em),
    excluido_lote INTEGER REFERENCES nota_lote (id),
    palavras      INTEGER NOT NULL DEFAULT 0 CHECK (palavras >= 0),
    markdown      TEXT NOT NULL CHECK (length(markdown) BETWEEN 1 AND 500000),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono'),
    CHECK (excluido_lote IS NULL OR excluido_em IS NOT NULL)
) STRICT;

INSERT INTO nota (rowid, chave, tipo, titulo, versao, autor, lote, criado_em, alterado_em,
                  excluido_em, excluido_lote, palavras, markdown)
SELECT id, chave, tipo, titulo, versao, autor, lote, criado_em, alterado_em, excluido_em,
       excluido_lote, palavras, markdown
FROM migracao_nota ORDER BY id;
DROP TABLE temp.migracao_nota;
CREATE INDEX nota_excluida ON nota (chave) WHERE excluido_em IS NOT NULL;

PRAGMA user_version = 29;
