-- db_esquema_49.sql — a personalização pelo agente: um domínio declarativo e validado em que o
-- agente adapta o app ao estudo de cada um, sem código, e o dono escolhe por cima. Esta migração
-- traz a infraestrutura e as metas.
--
-- personalizacao_catalogo é o que existe para ajustar (fechado: uma chave nova entra numa migração
-- nova); personalizacao, os valores, por camadas: o cargo (vazio = global), a chave, o alvo (uma
-- matéria; vazio quando a chave não tem) e quem definiu (o dono, pelo app, ou o agente, por
-- arquivo). v_personalizacao diz o que vale no cargo em uso: o dono no edital, o dono global, o
-- agente no edital, o agente global e o padrão do programa, nessa ordem.
--
-- A meta do simulado (meta_simulado, migração 22) vira a camada do dono de meta.simulado.centesimos,
-- e a consistência (v_consistencia, migração 31) passa a ler os limiares daqui: sem ajuste, os
-- padrões são os números de antes, e o resultado é o mesmo. Na aparência e na organização, a cor de
-- cada matéria e as seções da Evolução (D4.md, "A organização e a aparência, revistas pelo código").
--
-- Roda como as anteriores: numa transação, sobre a versão 48, e termina gravando
-- PRAGMA user_version = 49.

-- ---- 1. O catálogo ------------------------------------------------------------------------------

-- tipo: inteiro (entre minimo e maximo), escolha (um dos textos de opcoes), booleano, lista (os
-- textos de opcoes, numa ordem, sem repetir, com minimo a maximo elementos). alvo: nenhum ou
-- materia (uma matéria do cargo: a chave vale só no edital). escopos: global, edital ou ambos.
-- padrao: o valor sem ajuste (JSON; NULL = sem valor: a tela não mostra nada).
CREATE TABLE personalizacao_catalogo (
    chave     TEXT PRIMARY KEY,
    parte     TEXT NOT NULL CHECK (parte IN ('meta', 'organizacao', 'aparencia', 'cartao')),
    tipo      TEXT NOT NULL CHECK (tipo IN ('inteiro', 'escolha', 'booleano', 'lista')),
    minimo    INTEGER,
    maximo    INTEGER,
    opcoes    TEXT CHECK (opcoes IS NULL OR (json_valid(opcoes) AND json_type(opcoes) = 'array')),
    padrao    TEXT CHECK (padrao IS NULL OR json_valid(padrao)),
    alvo      TEXT NOT NULL CHECK (alvo IN ('nenhum', 'materia')),
    escopos   TEXT NOT NULL CHECK (escopos IN ('global', 'edital', 'ambos')),
    unidade   TEXT NOT NULL DEFAULT '',
    descricao TEXT NOT NULL CHECK (length(descricao) BETWEEN 1 AND 400),
    CHECK (alvo <> 'materia' OR escopos = 'edital'),
    CHECK ((tipo IN ('escolha', 'lista')) = (opcoes IS NOT NULL))
) STRICT, WITHOUT ROWID;

INSERT INTO personalizacao_catalogo
    (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao)
VALUES
    ('meta.simulado.centesimos', 'meta', 'inteiro', 1, 1000, NULL, '950', 'nenhum', 'ambos',
     'centesimos',
     'A nota que o dono quer nos simulados, em centésimos de uma prova de 0 a 10 (950 = 9,50): a '
     || 'lista de Simulados, o resultado e a Evolução a comparam.'),
    ('meta.consistencia.segundos_cheio', 'meta', 'inteiro', 1800, 43200, NULL, '10800', 'nenhum',
     'ambos', 'segundos',
     'O estudo do dia que, com o plano cumprido, dá o tom mais forte da consistência (a Evolução e '
     || 'a sequência). Padrão: 3 horas. Ajuste à rotina que o dono consegue manter.'),
    ('meta.consistencia.segundos_meio', 'meta', 'inteiro', 600, 43200, NULL, '5400', 'nenhum',
     'ambos', 'segundos',
     'O estudo do dia que conta como meio dia na consistência, mesmo sem o plano cumprido. Padrão: '
     || '1 hora e 30 minutos; não passa do dia cheio.'),
    ('meta.consistencia.plano_meio', 'meta', 'inteiro', 10, 100, NULL, '50', 'nenhum', 'ambos',
     'porcentagem',
     'A parte dos blocos do plano do dia que, feita, conta como meio dia na consistência. Padrão: '
     || '50 (a metade).'),
    ('meta.acerto', 'meta', 'inteiro', 1, 100, NULL, NULL, 'materia', 'edital', 'porcentagem',
     'A meta de acerto de uma matéria nas questões, que o agente acompanha na análise do desempenho '
     || '(o catálogo a mostra ao dono). Sem ajuste, nenhuma meta.'),
    ('aparencia.materia.cor', 'aparencia', 'escolha', NULL, NULL,
     '["rosa", "azul", "ambar", "violeta", "coral", "ciano"]', NULL, 'materia', 'edital', '',
     'A cor de uma matéria, da paleta das matérias: o ladrilho do Edital, de Notas e de Materiais, a '
     || 'lombada do bloco no Cronograma e as séries dos gráficos. Sem ajuste, a cor pela ordem da '
     || 'matéria na prova, desviando das escolhidas (a ordem muda quando o edital é remontado; a '
     || 'escolha fica).'),
    ('organizacao.evolucao.secoes', 'organizacao', 'lista', 1, 8,
     '["etapas", "radares", "consistencia", "acerto", "atividade", "notas", "progresso", '
     || '"observacoes"]',
     '["etapas", "radares", "consistencia", "acerto", "atividade", "notas", "progresso", '
     || '"observacoes"]',
     'nenhum', 'ambos', '',
     'As seções da Evolução abaixo das metas, na ordem: as etapas da preparação, os radares, a '
     || 'consistência, o acerto nas questões, a atividade de estudo, as notas dos simulados, o '
     || 'progresso por disciplina e as observações do agente. A que fica de fora não aparece (a '
     || 'página diz ao dono quais o agente ocultou, e ele pode vê-las).');

-- ---- 2. Os valores ------------------------------------------------------------------------------

-- Sem chave estrangeira para o cargo, como a meta do simulado: reimportar o edital apaga e recria o
-- cargo, e a escolha fica. O alvo é a chave da matéria (ou vazio); o motivo é o porquê do
-- agente (o dono o vê no diário e no catálogo).
CREATE TABLE personalizacao (
    cargo       TEXT NOT NULL DEFAULT '',
    chave       TEXT NOT NULL REFERENCES personalizacao_catalogo (chave),
    alvo        TEXT NOT NULL DEFAULT '',
    por         TEXT NOT NULL CHECK (por IN ('dono', 'agente')),
    valor       TEXT NOT NULL CHECK (json_valid(valor)),
    autor       TEXT NOT NULL CHECK (autor IN ('dono', 'claude', 'codex', 'gemini')),
    lote        TEXT,
    motivo      TEXT CHECK (motivo IS NULL OR length(motivo) BETWEEN 1 AND 300),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    PRIMARY KEY (cargo, chave, alvo, por),
    CHECK ((por = 'dono') = (autor = 'dono')),
    CHECK ((por = 'dono') = (lote IS NULL))
) STRICT, WITHOUT ROWID;

-- O diário (domínio configuracao, ação personalizou): o que mudou, quem, e o porquê.
CREATE TRIGGER diario_personalizacao_inclui AFTER INSERT ON personalizacao
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), nullif(NEW.cargo, ''),
            'configuracao', NEW.chave, 'personalizou',
            json_object('alvo', nullif(NEW.alvo, ''), 'por', NEW.por, 'valor', json(NEW.valor),
                        'motivo', NEW.motivo));
END;

CREATE TRIGGER diario_personalizacao_altera AFTER UPDATE ON personalizacao
WHEN NEW.valor IS NOT OLD.valor OR NEW.motivo IS NOT OLD.motivo
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), nullif(NEW.cargo, ''),
            'configuracao', NEW.chave, 'personalizou',
            json_object('alvo', nullif(NEW.alvo, ''), 'por', NEW.por, 'valor', json(NEW.valor),
                        'motivo', NEW.motivo));
END;

CREATE TRIGGER diario_personalizacao_apaga AFTER DELETE ON personalizacao
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), nullif(OLD.cargo, ''),
            'configuracao', OLD.chave, 'personalizou',
            json_object('alvo', nullif(OLD.alvo, ''), 'por', OLD.por, 'padrao', json('true')));
END;

-- ---- 3. O que vale no cargo em uso --------------------------------------------------------------

-- Uma linha por chave do catálogo sem alvo e por chave e alvo com algum valor: o valor que vale
-- (JSON; NULL = nenhum), de onde ele vem (dono, agente ou padrao) e se é do edital ou global, e as
-- duas camadas ao lado (o do dono e o do agente, cada um o do edital ou, sem ele, o global).
CREATE VIEW v_personalizacao AS
WITH
    escopo (cargo) AS MATERIALIZED (SELECT cargo FROM v_escopo),
    camada AS (
        SELECT p.*, (p.por = 'agente') * 2 + (p.cargo = '') AS ordem
        FROM personalizacao AS p
        WHERE p.cargo = '' OR p.cargo = (SELECT cargo FROM escopo)
    ),
    alvos (chave, alvo) AS (
        SELECT chave, '' FROM personalizacao_catalogo WHERE alvo = 'nenhum'
        UNION
        SELECT chave, alvo FROM camada
    )
SELECT c.chave, c.parte, a.alvo,
       coalesce((SELECT k.valor FROM camada AS k WHERE k.chave = a.chave AND k.alvo = a.alvo
                 ORDER BY k.ordem LIMIT 1), c.padrao) AS valor,
       coalesce((SELECT k.por FROM camada AS k WHERE k.chave = a.chave AND k.alvo = a.alvo
                 ORDER BY k.ordem LIMIT 1), 'padrao') AS origem,
       (SELECT k.cargo = '' FROM camada AS k WHERE k.chave = a.chave AND k.alvo = a.alvo
        ORDER BY k.ordem LIMIT 1) AS global,
       (SELECT k.valor FROM camada AS k WHERE k.chave = a.chave AND k.alvo = a.alvo
          AND k.por = 'dono' ORDER BY k.ordem LIMIT 1) AS dono,
       (SELECT k.valor FROM camada AS k WHERE k.chave = a.chave AND k.alvo = a.alvo
          AND k.por = 'agente' ORDER BY k.ordem LIMIT 1) AS agente,
       (SELECT k.motivo FROM camada AS k WHERE k.chave = a.chave AND k.alvo = a.alvo
          AND k.por = 'agente' ORDER BY k.ordem LIMIT 1) AS motivo,
       c.padrao
FROM alvos AS a
JOIN personalizacao_catalogo AS c ON c.chave = a.chave;

-- ---- 4. A meta do simulado ----------------------------------------------------------------------

-- As escolhas do dono passam para a camada dele, e a tabela sai (os gatilhos do diário saem com ela;
-- a passagem não é mudança de ninguém: a migração cala o diário).
INSERT INTO personalizacao (cargo, chave, alvo, por, valor, autor, lote, motivo, alterado_em)
SELECT cargo, 'meta.simulado.centesimos', '', 'dono', CAST(centesimos AS TEXT), 'dono', NULL, NULL,
       strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime')
FROM meta_simulado;

DROP VIEW v_meta_simulado;
DROP TABLE meta_simulado;

-- O cargo em uso: a meta que vale e a nota mínima do edital (NULL se ele não diz), as duas em
-- centésimos de 0 a 10; padrao diz que ninguém a ajustou.
CREATE VIEW v_meta_simulado AS
SELECT c.chave AS cargo, CAST(p.valor AS INTEGER) AS meta_centesimos, p.origem = 'padrao' AS padrao,
       c.nota_minima_centesimos AS minimo_centesimos
FROM cargo AS c, v_personalizacao AS p
WHERE c.chave = (SELECT cargo FROM v_escopo) AND p.chave = 'meta.simulado.centesimos'
  AND p.alvo = '';

-- ---- 5. A consistência com os limiares ----------------------------------------------------------

DROP VIEW v_consistencia;

CREATE VIEW v_consistencia AS
WITH RECURSIVE
    -- Os limiares do cargo em uso (meta.consistencia.*: os padrões são os de antes, 3 h, 1 h 30 e
    -- a metade do plano).
    limiar (cheio, meio, plano) AS MATERIALIZED (
        SELECT (SELECT CAST(valor AS INTEGER) FROM v_personalizacao
                WHERE chave = 'meta.consistencia.segundos_cheio' AND alvo = ''),
               (SELECT CAST(valor AS INTEGER) FROM v_personalizacao
                WHERE chave = 'meta.consistencia.segundos_meio' AND alvo = ''),
               (SELECT CAST(valor AS INTEGER) FROM v_personalizacao
                WHERE chave = 'meta.consistencia.plano_meio' AND alvo = '')
    ),
    estudo AS MATERIALIZED (SELECT dia, segundos FROM v_tempo_estudo_dia),
    resposta AS (SELECT dia, respostas AS n FROM resumo_dia
                 WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0),
    marca AS (
        SELECT marcado_em AS dia, count(*) AS n
        FROM v_item
        WHERE topico AND marcado_em IS NOT NULL
        GROUP BY marcado_em
    ),
    plano AS (
        SELECT dia, blocos, feitos, minutos FROM resumo_plano_dia
        WHERE cargo = (SELECT cargo FROM v_escopo)
    ),
    bat AS (
        SELECT dia, questoes, feitas, certas FROM resumo_plano_bateria_dia
        WHERE cargo = (SELECT cargo FROM v_escopo)
    ),
    lim (a, z, fim) AS MATERIALIZED (
        SELECT p.primeiro_dia,
               max(coalesce((SELECT max(data) FROM crono_dia), ''),
                   coalesce((SELECT e.prova_em FROM cargo AS c JOIN edital AS e ON e.chave = c.edital
                             WHERE c.chave = (SELECT cargo FROM v_escopo)), ''),
                   (SELECT hoje FROM v_virada), coalesce((SELECT max(dia) FROM estudo), ''),
                   coalesce((SELECT max(dia) FROM resposta), '')),
               date(p.primeiro_dia, '+3660 days')
        FROM v_preparacao AS p
    ),
    dias (d) AS (
        SELECT a FROM lim WHERE a IS NOT NULL
        UNION ALL
        SELECT date(d, '+1 day') FROM dias, lim WHERE d < lim.z AND d < lim.fim
    ),
    base AS (
        SELECT dias.d AS data, coalesce(p.blocos, 0) AS blocos, coalesce(p.feitos, 0) AS blocos_feitos,
               coalesce(p.minutos, 0) AS minutos_previstos, coalesce(e.segundos, 0) AS segundos_estudo,
               coalesce(r.n, 0) AS respostas, coalesce(mk.n, 0) AS topicos_marcados,
               coalesce(bt.questoes, 0) AS questoes_bateria,
               coalesce(bt.feitas, 0) AS questoes_bateria_feitas,
               coalesce(bt.certas, 0) AS questoes_bateria_certas
        FROM dias
        LEFT JOIN plano AS p ON p.dia = dias.d
        LEFT JOIN estudo AS e ON e.dia = dias.d
        LEFT JOIN resposta AS r ON r.dia = dias.d
        LEFT JOIN marca AS mk ON mk.dia = dias.d
        LEFT JOIN bat AS bt ON bt.dia = dias.d
    ),
    nivel AS MATERIALIZED (
        SELECT *,
               CASE WHEN blocos_feitos = 0 AND segundos_estudo = 0 AND questoes_bateria_feitas = 0
                         AND respostas = 0 THEN 0
                    WHEN blocos > 0 AND blocos_feitos >= blocos
                        THEN iif(segundos_estudo >= (SELECT cheio FROM limiar), 4, 3)
                    WHEN (blocos > 0 AND 100 * blocos_feitos >= (SELECT plano FROM limiar) * blocos)
                         OR segundos_estudo >= (SELECT meio FROM limiar) THEN 2
                    ELSE 1
               END AS nivel,
               blocos > 0 AND blocos_feitos >= blocos AS cumprido
        FROM base
    ),
    -- Os dias são contíguos: cada passo carrega as sequências e os totais do anterior.
    seq AS (
        SELECT n.*, n.nivel > 0 AS sequencia, n.nivel > 0 AS sequencia_atual,
               n.nivel > 0 AS melhor_sequencia, n.cumprido AS dias_cumpridos,
               n.blocos > 0 AS dias_planejados
        FROM nivel AS n WHERE n.data = (SELECT a FROM lim)
        UNION ALL
        SELECT n.*, iif(n.nivel > 0, s.sequencia + 1, 0),
               iif(n.nivel > 0, s.sequencia + 1, s.sequencia),
               max(s.melhor_sequencia, iif(n.nivel > 0, s.sequencia + 1, 0)),
               s.dias_cumpridos + n.cumprido, s.dias_planejados + (n.blocos > 0)
        FROM seq AS s JOIN nivel AS n ON n.data = date(s.data, '+1 day')
    )
SELECT * FROM seq;

PRAGMA user_version = 49;
