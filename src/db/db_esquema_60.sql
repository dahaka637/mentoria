-- Migração 60 — o plano de etapas: as datas de cada etapa da preparação, que o agente define ao
-- analisar o edital (a lista "etapas" do relatório de observações, brain/API/conteudo/observacoes.md)
-- e a Evolução mostra na trilha das etapas, com os dias de cada uma e o quanto falta para a
-- seguinte.
--
-- etapa_plano_todos: uma linha por etapa do plano, no lote do relatório que o trouxe (um relatório
-- novo com "etapas" troca o plano inteiro: vale o do lote mais recente que tem plano). As etapas são
-- as reais do estudo, de 1 a 4, nesta ordem (ordem 0 a 3): o estudo teórico, a revisão e bateria
-- de questões, os simulados e a revisão final; a montagem do edital e o planejamento ficam de fora.
-- A importação confere as datas (início até o fim, uma etapa depois da outra, sem sobrepor).
--
-- Roda como as anteriores: numa transação, sobre a versão 59, e termina gravando
-- PRAGMA user_version = 60.

CREATE TABLE etapa_plano_todos (
    lote   INTEGER NOT NULL REFERENCES ia_lote (id),
    cargo  TEXT NOT NULL,
    ordem  INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 3),
    etapa  TEXT NOT NULL CHECK (etapa IN ('teoria', 'revisao', 'simulados', 'reta-final')),
    inicio TEXT NOT NULL CHECK (date(inicio) IS inicio),
    fim    TEXT NOT NULL CHECK (date(fim) IS fim AND fim >= inicio),
    PRIMARY KEY (lote, etapa)
) STRICT;

CREATE INDEX etapa_plano_cargo ON etapa_plano_todos (cargo, lote);

-- etapa_plano: migração 60 (a visão de escopo, como as das outras tabelas por cargo)
CREATE VIEW etapa_plano AS
SELECT lote, ordem, etapa, inicio, fim, cargo
FROM etapa_plano_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- v_etapa_plano: migração 60 — o plano de etapas em vigor do cargo em uso (o do lote mais recente
-- com plano), uma linha por etapa, na ordem, com os dias de cada uma.
CREATE VIEW v_etapa_plano AS
SELECT p.ordem, p.etapa, p.inicio, p.fim,
       CAST(julianday(p.fim) - julianday(p.inicio) AS INTEGER) + 1 AS dias, l.chave AS lote,
       l.escrito_em
FROM etapa_plano AS p
JOIN ia_lote AS l ON l.id = p.lote
WHERE p.lote = (SELECT e.lote FROM etapa_plano AS e JOIN ia_lote AS x ON x.id = e.lote
                ORDER BY x.escrito_em DESC, x.id DESC LIMIT 1)
ORDER BY p.ordem;

PRAGMA user_version = 60;
