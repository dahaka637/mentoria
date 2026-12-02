-- db_esquema_14.sql — migração 14: o relatório livre do agente na Evolução. Cada observação vira
-- uma caixa que o agente desenha: o título, o ícone, a cor e a largura passam a ser dele, a ordem é
-- a do arquivo e o texto (markdown: tabelas, chamadas, gráficos, fórmulas) vai até 8000 caracteres.
-- O tipo continua: classifica a observação para as consultas e dá o título, o ícone e a cor quando
-- o arquivo não diz.
--
-- observacao ganha:
--   titulo:  o título da seção que a caixa abre (1 a 120); NULL = o do tipo;
--   icone:   o nome de um ícone do índice (brain/API/icones.txt); NULL = o do tipo
--            (nome desconhecido no índice vira o de reserva na tela, nunca um erro);
--   cor:     verde, azul, violeta, ambar, laranja, ciano, vermelho ou neutro (os tons do tema, no
--            claro e no escuro); NULL = a do tipo;
--   largura: inteira (o padrão), metade, terco ou dois-tercos: as caixas seguidas que cabem numa
--            linha ficam lado a lado.
-- texto passa de 2000 para 8000 caracteres. Um CHECK não muda no lugar: a tabela é refeita com as
-- mesmas linhas (o rowid de cada observação fica, e com ele a ordem do arquivo). v_observacao volta
-- com as colunas novas no fim.
--
-- Roda como as anteriores: numa transação, sobre a versão 13, e termina gravando
-- PRAGMA user_version = 14.

DROP VIEW v_observacao;

CREATE TABLE observacao_nova (
    chave        TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                         AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo         TEXT NOT NULL CHECK (tipo IN ('situacao', 'atencao', 'avanco', 'recomendacao',
                                               'conclusao', 'outro')),
    data         TEXT NOT NULL CHECK (date(data) IS data),
    texto        TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 8000),
    base         TEXT NOT NULL CHECK (length(base) BETWEEN 1 AND 200),
    acao         TEXT CHECK (length(acao) BETWEEN 1 AND 160),
    dia          TEXT CHECK (date(dia) IS dia),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote         INTEGER NOT NULL REFERENCES ia_lote (id),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    titulo       TEXT CHECK (length(titulo) BETWEEN 1 AND 120),
    icone        TEXT CHECK (length(icone) BETWEEN 1 AND 64 AND icone NOT GLOB '*[^a-z0-9-]*'),
    cor          TEXT CHECK (cor IN ('verde', 'azul', 'violeta', 'ambar', 'laranja', 'ciano',
                                     'vermelho', 'neutro')),
    largura      TEXT NOT NULL DEFAULT 'inteira'
                      CHECK (largura IN ('inteira', 'metade', 'terco', 'dois-tercos'))
) STRICT;

INSERT INTO observacao_nova (rowid, chave, tipo, data, texto, base, acao, dia, autor, lote,
                             importado_em)
SELECT rowid, chave, tipo, data, texto, base, acao, dia, autor, lote, importado_em
FROM observacao;

DROP TABLE observacao;
ALTER TABLE observacao_nova RENAME TO observacao;
CREATE INDEX observacao_data ON observacao (data);

-- As observações com o lote: a chave e quando o agente leu o banco para escrevê-las; a ordem do
-- arquivo é a do id.
CREATE VIEW v_observacao AS
SELECT o.rowid AS id, o.chave, o.tipo, o.data, o.texto, o.base, o.acao, o.dia, o.autor,
       l.chave AS lote, o.lote AS lote_id, l.escrito_em, o.importado_em, o.titulo, o.icone, o.cor,
       o.largura
FROM observacao AS o
JOIN ia_lote AS l ON l.id = o.lote;

PRAGMA user_version = 14;
