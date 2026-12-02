-- db_esquema_18.sql — vários editais (brain/API/banco-de-dados.md, "O cargo e o escopo"): todo dado
-- de domínio é de um cargo só, e o app inteiro mostra um cargo de cada vez, o ativo
-- (configuracao.cargo_ativo).
--
-- Item, material, nota e questão já se separam pela chave do item (o cargo é o começo dela:
-- "<edital>/<cargo>/..."). O que não tinha cargo ganha a coluna: o cronograma (a chave dos dias
-- passa a ser (cargo, data), e todas as tabelas dele descem com ela, as de progresso também), as
-- sessões de foco, as baterias, as observações e a etapa declarada (o simulado já tinha). Essas
-- tabelas passam a se chamar <nome>_todos, e o nome de antes vira uma visão que mostra só as linhas
-- do cargo em uso (v_escopo): as visões v_* e as leituras do app continuam escritas como antes e
-- nunca juntam o plano de um cargo com o de outro (dois cargos podem ter um bloco "manha" no mesmo
-- dia). Gravar é nas tabelas _todos, com o cargo explícito.
--
-- v_escopo é a fonte única do cargo que as visões mostram: o ativo. Uma conexão pode trocar o dela
-- sem gravar nada (db_use_cargo: as importações usam para gravar no cargo do arquivo; a ferramenta
-- dos agentes, para ler outro edital), com cópias TEMP das visões.
--
-- Os dados de antes ficam com o cargo ativo de hoje (sem cargo ativo, ou com um que não está em
-- cargo: o de menor chave; sem nenhum cargo, o que só um teste monta, "sem-edital/sem-cargo", que
-- nenhuma tela mostra). As visões
-- saem todas no começo e voltam no fim: renomear uma tabela com uma visão quebrada no esquema
-- falha, e as que citam as tabelas renomeadas seriam reescritas para o nome novo, o que pularia o
-- escopo. Voltam como estavam, menos as que citavam o cargo ativo direto (agora por v_escopo) e as
-- que viam todos os cargos (v_tentativa, v_tempo_estudo, v_simulado_resposta, v_questao_sem_item).
-- Roda com as chaves estrangeiras desligadas (o executor de db.c): reconstruir os pais não apaga as
-- filhas, e a conferência do fim acusa qualquer linha órfã.

-- ---- 1. As visões saem -------------------------------------------------------------------------

DROP VIEW v_acerto_semana;
DROP VIEW v_andamento_materia;
DROP VIEW v_andamento_semana;
DROP VIEW v_atrasado;
DROP VIEW v_bateria;
DROP VIEW v_bloco;
DROP VIEW v_bloco_materia;
DROP VIEW v_bloco_revisao;
DROP VIEW v_bloco_tempo;
DROP VIEW v_bloco_topico;
DROP VIEW v_cobertura_notas;
DROP VIEW v_contato;
DROP VIEW v_crono_dia_json;
DROP VIEW v_dia;
DROP VIEW v_etapa;
DROP VIEW v_falta_estudar;
DROP VIEW v_item;
DROP VIEW v_material;
DROP VIEW v_material_materia;
DROP VIEW v_material_por_estudar;
DROP VIEW v_material_topico;
DROP VIEW v_nota;
DROP VIEW v_nota_item;
DROP VIEW v_nunca_planejado;
DROP VIEW v_observacao;
DROP VIEW v_ponto_critico;
DROP VIEW v_questao;
DROP VIEW v_questao_item;
DROP VIEW v_questao_local;
DROP VIEW v_questao_para_rever;
DROP VIEW v_questao_sem_item;
DROP VIEW v_revisao_item;
DROP VIEW v_ritmo;
DROP VIEW v_simulado;
DROP VIEW v_simulado_materia;
DROP VIEW v_simulado_resposta;
DROP VIEW v_simulado_sessao;
DROP VIEW v_tempo;
DROP VIEW v_tempo_estudo;
DROP VIEW v_tentativa;
DROP VIEW v_topico;
DROP VIEW v_virada;

-- ---- 2. O cargo dos dados de antes -------------------------------------------------------------

CREATE TEMP TABLE migracao_cargo AS
SELECT coalesce((SELECT valor FROM configuracao
                 WHERE chave = 'cargo_ativo' AND valor IN (SELECT chave FROM cargo)),
                (SELECT min(chave) FROM cargo),
                'sem-edital/sem-cargo') AS cargo;

-- ---- 3. O cronograma por cargo -----------------------------------------------------------------
-- A chave de cada tabela ganha o cargo na frente; as filhas apontam para (cargo, data, bloco). O
-- cargo segue a regra das chaves de cargo: "<edital>/<cargo>", minúsculas, dígitos e hífen.

CREATE TABLE crono_dia_todos (
    cargo  TEXT NOT NULL CHECK (cargo GLOB '?*/?*' AND cargo NOT GLOB '*/*/*'
                                AND cargo NOT GLOB '*[^a-z0-9/-]*'),
    data   TEXT NOT NULL CHECK (date(data) IS data),
    plano  INTEGER NOT NULL REFERENCES crono_plano (id),
    titulo TEXT,
    nota   TEXT,
    PRIMARY KEY (cargo, data)
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_todos (
    cargo     TEXT NOT NULL,
    data      TEXT NOT NULL,
    chave     TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    ordem     INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    tipo      TEXT NOT NULL REFERENCES crono_tipo (chave),
    titulo    TEXT NOT NULL,
    inicio    TEXT CHECK (inicio GLOB '[0-2][0-9]:[0-5][0-9]' AND inicio < '24:00'),
    minutos   INTEGER NOT NULL CHECK (minutos BETWEEN 5 AND 600),
    principal INTEGER NOT NULL CHECK (principal IN (0, 1)),
    adicional INTEGER NOT NULL CHECK (adicional IN (0, 1)),
    nota      TEXT,
    objetivo  TEXT,
    simulado  TEXT CHECK (simulado IS NULL OR (length(simulado) BETWEEN 1 AND 64
                                               AND simulado NOT GLOB '*[^a-z0-9-]*')),
    PRIMARY KEY (cargo, data, chave),
    FOREIGN KEY (cargo, data) REFERENCES crono_dia_todos (cargo, data) ON DELETE CASCADE,
    CHECK (NOT (principal AND adicional)),
    CHECK (NOT adicional OR (inicio IS NULL AND nota IS NULL AND objetivo IS NULL))
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_item_todos (
    cargo TEXT NOT NULL,
    data  TEXT NOT NULL,
    bloco TEXT NOT NULL,
    item  TEXT NOT NULL,
    ordem INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    PRIMARY KEY (cargo, data, bloco, item),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_tarefa_todos (
    cargo     TEXT NOT NULL,
    data      TEXT NOT NULL,
    bloco     TEXT NOT NULL,
    chave     TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    ordem     INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    texto     TEXT NOT NULL,
    meta      INTEGER CHECK (meta BETWEEN 1 AND 1000),
    unidade   TEXT REFERENCES crono_unidade (chave),
    item      TEXT,
    descricao TEXT CHECK (length(descricao) BETWEEN 1 AND 300),
    icone     TEXT CHECK (length(icone) BETWEEN 1 AND 64 AND icone NOT GLOB '*[^a-z0-9-]*'),
    cor       TEXT CHECK (cor IN ('verde', 'azul', 'violeta', 'ambar', 'laranja', 'ciano',
                                  'vermelho', 'neutro')),
    conclui   TEXT NOT NULL DEFAULT 'dono' CHECK (conclui IN ('dono', 'agente')),
    PRIMARY KEY (cargo, data, bloco, chave),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE,
    FOREIGN KEY (cargo, data, bloco, item)
        REFERENCES crono_bloco_item_todos (cargo, data, bloco, item),
    CHECK ((meta IS NULL) = (unidade IS NULL))
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_material_todos (
    cargo    TEXT NOT NULL,
    data     TEXT NOT NULL,
    bloco    TEXT NOT NULL,
    material TEXT NOT NULL CHECK (length(material) BETWEEN 1 AND 64
                                  AND material NOT GLOB '*[^a-z0-9-]*'),
    ordem    INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 5),
    PRIMARY KEY (cargo, data, bloco, material),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_bateria_todos (
    cargo   TEXT NOT NULL,
    data    TEXT NOT NULL,
    bloco   TEXT NOT NULL,
    bateria TEXT NOT NULL CHECK (length(bateria) BETWEEN 1 AND 64
                                 AND bateria NOT GLOB '*[^a-z0-9-]*'),
    ordem   INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 5),
    PRIMARY KEY (cargo, data, bloco, bateria),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_origem_todos (
    cargo        TEXT NOT NULL,
    data         TEXT NOT NULL,
    bloco        TEXT NOT NULL,
    origem_data  TEXT NOT NULL CHECK (date(origem_data) IS origem_data),
    origem_bloco TEXT NOT NULL,
    ordem        INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    PRIMARY KEY (cargo, data, bloco, origem_data, origem_bloco),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE,
    CHECK (origem_data < data)
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_descarte_todos (
    cargo  TEXT NOT NULL,
    data   TEXT NOT NULL CHECK (date(data) IS data),
    bloco  TEXT NOT NULL,
    plano  INTEGER NOT NULL REFERENCES crono_plano (id),
    motivo TEXT NOT NULL,
    PRIMARY KEY (cargo, data, bloco)
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_feito_todos (
    cargo        TEXT NOT NULL,
    data         TEXT NOT NULL,
    bloco        TEXT NOT NULL,
    concluido_em TEXT NOT NULL CHECK (datetime(concluido_em) IS concluido_em),
    PRIMARY KEY (cargo, data, bloco)
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_tarefa_feito_todos (
    cargo         TEXT NOT NULL,
    data          TEXT NOT NULL,
    bloco         TEXT NOT NULL,
    tarefa        TEXT NOT NULL,
    quantidade    INTEGER NOT NULL CHECK (quantidade BETWEEN 1 AND 9999),
    atualizado_em TEXT NOT NULL CHECK (datetime(atualizado_em) IS atualizado_em),
    por           TEXT NOT NULL DEFAULT 'dono' CHECK (por IN ('dono', 'agente')),
    nota          TEXT CHECK (length(nota) BETWEEN 1 AND 300),
    PRIMARY KEY (cargo, data, bloco, tarefa)
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_bloco_item_feito_todos (
    cargo    TEXT NOT NULL,
    data     TEXT NOT NULL,
    bloco    TEXT NOT NULL,
    item     TEXT NOT NULL,
    feito_em TEXT NOT NULL CHECK (datetime(feito_em) IS feito_em),
    PRIMARY KEY (cargo, data, bloco, item)
) STRICT, WITHOUT ROWID;

CREATE TABLE crono_dia_versao_todos (
    cargo           TEXT NOT NULL,
    data            TEXT NOT NULL CHECK (date(data) IS data),
    substituida_por INTEGER NOT NULL REFERENCES crono_plano (id),
    plano           INTEGER NOT NULL REFERENCES crono_plano (id),
    conteudo        TEXT NOT NULL CHECK (json_valid(conteudo)),
    PRIMARY KEY (cargo, data, substituida_por)
) STRICT, WITHOUT ROWID;

INSERT INTO crono_dia_todos (cargo, data, plano, titulo, nota)
SELECT (SELECT cargo FROM migracao_cargo), data, plano, titulo, nota FROM crono_dia;

INSERT INTO crono_bloco_todos (cargo, data, chave, ordem, tipo, titulo, inicio, minutos, principal,
                               adicional, nota, objetivo, simulado)
SELECT (SELECT cargo FROM migracao_cargo), data, chave, ordem, tipo, titulo, inicio, minutos,
       principal, adicional, nota, objetivo, simulado
FROM crono_bloco;

INSERT INTO crono_bloco_item_todos (cargo, data, bloco, item, ordem)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, item, ordem FROM crono_bloco_item;

INSERT INTO crono_tarefa_todos (cargo, data, bloco, chave, ordem, texto, meta, unidade, item,
                                descricao, icone, cor, conclui)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, chave, ordem, texto, meta, unidade, item,
       descricao, icone, cor, conclui
FROM crono_tarefa;

INSERT INTO crono_bloco_material_todos (cargo, data, bloco, material, ordem)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, material, ordem FROM crono_bloco_material;

INSERT INTO crono_bloco_bateria_todos (cargo, data, bloco, bateria, ordem)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, bateria, ordem FROM crono_bloco_bateria;

INSERT INTO crono_bloco_origem_todos (cargo, data, bloco, origem_data, origem_bloco, ordem)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, origem_data, origem_bloco, ordem
FROM crono_bloco_origem;

INSERT INTO crono_bloco_descarte_todos (cargo, data, bloco, plano, motivo)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, plano, motivo FROM crono_bloco_descarte;

INSERT INTO crono_bloco_feito_todos (cargo, data, bloco, concluido_em)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, concluido_em FROM crono_bloco_feito;

INSERT INTO crono_tarefa_feito_todos (cargo, data, bloco, tarefa, quantidade, atualizado_em, por,
                                      nota)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, tarefa, quantidade, atualizado_em, por,
       nota
FROM crono_tarefa_feito;

INSERT INTO crono_bloco_item_feito_todos (cargo, data, bloco, item, feito_em)
SELECT (SELECT cargo FROM migracao_cargo), data, bloco, item, feito_em FROM crono_bloco_item_feito;

INSERT INTO crono_dia_versao_todos (cargo, data, substituida_por, plano, conteudo)
SELECT (SELECT cargo FROM migracao_cargo), data, substituida_por, plano, conteudo
FROM crono_dia_versao;

DROP TABLE crono_tarefa;
DROP TABLE crono_bloco_item;
DROP TABLE crono_bloco_material;
DROP TABLE crono_bloco_bateria;
DROP TABLE crono_bloco_origem;
DROP TABLE crono_bloco;
DROP TABLE crono_dia;
DROP TABLE crono_bloco_descarte;
DROP TABLE crono_bloco_feito;
DROP TABLE crono_tarefa_feito;
DROP TABLE crono_bloco_item_feito;
DROP TABLE crono_dia_versao;

CREATE UNIQUE INDEX crono_bloco_principal ON crono_bloco_todos (cargo, data) WHERE principal;
CREATE INDEX crono_bloco_simulado ON crono_bloco_todos (simulado) WHERE simulado IS NOT NULL;
CREATE INDEX crono_bloco_item_item ON crono_bloco_item_todos (item);
CREATE INDEX crono_bloco_material_material ON crono_bloco_material_todos (material);
CREATE INDEX crono_bloco_bateria_bateria ON crono_bloco_bateria_todos (bateria);
CREATE INDEX crono_bloco_origem_origem
    ON crono_bloco_origem_todos (cargo, origem_data, origem_bloco);

-- ---- 4. As sessões de foco (o histórico do cronômetro) -----------------------------------------

CREATE TABLE sessao_foco_todos (
    id         INTEGER PRIMARY KEY,
    cargo      TEXT NOT NULL,
    inicio     TEXT NOT NULL CHECK (datetime(inicio) IS inicio),
    fim        TEXT NOT NULL CHECK (datetime(fim) IS fim),
    segundos   INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 604800),
    bloco_data TEXT CHECK (date(bloco_data) IS bloco_data),
    bloco      TEXT CHECK ((bloco IS NULL) = (bloco_data IS NULL))
) STRICT;

INSERT INTO sessao_foco_todos (id, cargo, inicio, fim, segundos, bloco_data, bloco)
SELECT id, (SELECT cargo FROM migracao_cargo), inicio, fim, segundos, bloco_data, bloco
FROM sessao_foco;

DROP TABLE sessao_foco;

CREATE INDEX sessao_foco_inicio ON sessao_foco_todos (cargo, inicio);
CREATE INDEX sessao_foco_bloco ON sessao_foco_todos (cargo, bloco_data, bloco)
    WHERE bloco IS NOT NULL;

-- ---- 5. Baterias, simulados, observações e etapa -----------------------------------------------
-- As chaves continuam valendo no banco inteiro (o cargo é o dono): bateria_questao e
-- simulado_questao continuam apontando para elas. Renomear primeiro leva as chaves estrangeiras
-- das filhas para o nome novo; a bateria é reconstruída depois para ganhar a coluna (sem pular a
-- regra: o cargo é obrigatório).

ALTER TABLE bateria RENAME TO bateria_todos;

CREATE TABLE bateria_nova (
    chave         TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                          AND chave NOT GLOB '*[^a-z0-9-]*'),
    cargo         TEXT NOT NULL,
    titulo        TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    objetivo      TEXT CHECK (length(objetivo) BETWEEN 1 AND 300),
    autor         TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote          INTEGER REFERENCES ia_lote (id),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em   TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em   TEXT CHECK (datetime(excluido_em) IS excluido_em),
    excluido_lote INTEGER REFERENCES ia_lote (id),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono'),
    CHECK (excluido_lote IS NULL OR excluido_em IS NOT NULL)
) STRICT;

INSERT INTO bateria_nova (chave, cargo, titulo, objetivo, autor, lote, criado_em, alterado_em,
                          excluido_em, excluido_lote)
SELECT chave, (SELECT cargo FROM migracao_cargo), titulo, objetivo, autor, lote, criado_em,
       alterado_em, excluido_em, excluido_lote
FROM bateria_todos;

DROP TABLE bateria_todos;
ALTER TABLE bateria_nova RENAME TO bateria_todos;
CREATE INDEX bateria_cargo ON bateria_todos (cargo);

ALTER TABLE simulado RENAME TO simulado_todos;
CREATE INDEX simulado_cargo ON simulado_todos (cargo);

-- A observação ganha o id explícito (era o rowid, que v_observacao mostra como id): o mesmo valor.
CREATE TABLE observacao_todos (
    id           INTEGER PRIMARY KEY,
    chave        TEXT NOT NULL UNIQUE CHECK (length(chave) BETWEEN 1 AND 64
                                             AND chave NOT GLOB '*[^a-z0-9-]*'),
    cargo        TEXT NOT NULL,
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

INSERT INTO observacao_todos (id, chave, cargo, tipo, data, texto, base, acao, dia, autor, lote,
                              importado_em, titulo, icone, cor, largura)
SELECT rowid, chave, (SELECT cargo FROM migracao_cargo), tipo, data, texto, base, acao, dia,
       autor, lote, importado_em, titulo, icone, cor, largura
FROM observacao;

DROP TABLE observacao;
CREATE INDEX observacao_data ON observacao_todos (cargo, data);

CREATE TABLE observacao_etapa_todos (
    lote  INTEGER PRIMARY KEY REFERENCES ia_lote (id),
    cargo TEXT NOT NULL,
    etapa TEXT NOT NULL CHECK (etapa IN ('edital', 'planejamento', 'teoria', 'revisao',
                                         'simulados', 'reta-final'))
) STRICT;

INSERT INTO observacao_etapa_todos (lote, cargo, etapa)
SELECT lote, (SELECT cargo FROM migracao_cargo), etapa FROM observacao_etapa;

DROP TABLE observacao_etapa;

DROP TABLE temp.migracao_cargo;

-- ---- 6. O escopo -------------------------------------------------------------------------------
-- v_escopo: o cargo que as visões mostram e em que o app grava, o ativo (uma linha; nenhuma sem
-- cargo ativo, e então as visões ficam vazias). As visões com o nome das tabelas de antes mostram
-- as linhas dele, com a coluna cargo no fim (no simulado, onde já estava).

CREATE VIEW v_escopo AS
SELECT valor AS cargo FROM configuracao WHERE chave = 'cargo_ativo';

CREATE VIEW crono_dia AS
SELECT data, plano, titulo, nota, cargo
FROM crono_dia_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco AS
SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal, adicional, nota, objetivo,
       simulado, cargo
FROM crono_bloco_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco_item AS
SELECT data, bloco, item, ordem, cargo
FROM crono_bloco_item_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_tarefa AS
SELECT data, bloco, chave, ordem, texto, meta, unidade, item, descricao, icone, cor, conclui, cargo
FROM crono_tarefa_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco_material AS
SELECT data, bloco, material, ordem, cargo
FROM crono_bloco_material_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco_bateria AS
SELECT data, bloco, bateria, ordem, cargo
FROM crono_bloco_bateria_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco_origem AS
SELECT data, bloco, origem_data, origem_bloco, ordem, cargo
FROM crono_bloco_origem_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco_descarte AS
SELECT data, bloco, plano, motivo, cargo
FROM crono_bloco_descarte_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco_feito AS
SELECT data, bloco, concluido_em, cargo
FROM crono_bloco_feito_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_tarefa_feito AS
SELECT data, bloco, tarefa, quantidade, atualizado_em, por, nota, cargo
FROM crono_tarefa_feito_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_bloco_item_feito AS
SELECT data, bloco, item, feito_em, cargo
FROM crono_bloco_item_feito_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW crono_dia_versao AS
SELECT data, substituida_por, plano, conteudo, cargo
FROM crono_dia_versao_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW sessao_foco AS
SELECT id, inicio, fim, segundos, bloco_data, bloco, cargo
FROM sessao_foco_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW bateria AS
SELECT chave, titulo, objetivo, autor, lote, criado_em, alterado_em, excluido_em, excluido_lote,
       cargo
FROM bateria_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW simulado AS
SELECT chave, titulo, cargo, prevista_em, duracao_min, minimo_centesimos, autor, lote, criado_em,
       alterado_em, excluido_em, excluido_lote
FROM simulado_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW observacao AS
SELECT id, chave, tipo, data, texto, base, acao, dia, autor, lote, importado_em, titulo, icone, cor,
       largura, cargo
FROM observacao_todos WHERE cargo = (SELECT cargo FROM v_escopo);

CREATE VIEW observacao_etapa AS
SELECT lote, etapa, cargo
FROM observacao_etapa_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- ---- 7. As visões de análise voltam ------------------------------------------------------------
-- Como estavam na migração em que cada uma apareceu pela última vez, menos as marcadas: as que
-- liam configuracao.cargo_ativo leem v_escopo, e as que viam todos os cargos ficam no do escopo.

CREATE VIEW v_acerto_semana AS
WITH
    base AS (
        SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days', 'weekday 1') AS semana,
               loc.materia, loc.materia_ordem, t.certa, t.numero = 1 AS primeira, t.contexto
        FROM tentativa AS t
        JOIN questao AS q ON q.chave = t.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
        JOIN v_questao_local AS loc ON loc.chave = t.questao
    )
SELECT semana, materia, 'primeiras' AS modo, count(*) AS n, sum(certa) AS certas,
       count(*) >= 8 AS amostra_suficiente, materia_ordem
FROM base WHERE primeira GROUP BY semana, materia
UNION ALL
SELECT semana, materia, 'todas', count(*), sum(certa), count(*) >= 8, materia_ordem
FROM base GROUP BY semana, materia
UNION ALL
SELECT semana, materia, 'simulados', count(*), sum(certa), count(*) >= 8, materia_ordem
FROM base WHERE contexto = 'simulado' GROUP BY semana, materia;
CREATE VIEW v_andamento_materia AS
WITH
    hoje (d) AS (SELECT hoje FROM v_virada),
    t AS (
        SELECT materia, count(*) AS topicos, count(marcado_em) AS marcados,
               max(marcado_em) AS ultimo_marcado
        FROM v_item
        WHERE topico
        GROUP BY materia
    ),
    b AS (
        SELECT bm.materia,
               count(*) FILTER (WHERE NOT b.adicional AND b.data < (SELECT d FROM hoje))
                   AS blocos_ate_ontem,
               count(b.concluido_em) FILTER (WHERE NOT b.adicional) AS blocos_feitos,
               count(*) FILTER (WHERE b.situacao = 'atrasado') AS blocos_atrasados,
               count(*) FILTER (WHERE NOT b.adicional AND b.situacao = 'planejado')
                   AS blocos_planejados,
               sum(b.minutos * bm.fracao) FILTER (WHERE NOT b.adicional
                                                  AND b.data < (SELECT d FROM hoje))
                   AS minutos_previstos_ate_ontem,
               sum(b.segundos_foco * bm.fracao) AS segundos_foco,
               sum(b.questoes_feitas * bm.fracao) FILTER (WHERE NOT b.adicional) AS questoes_feitas,
               max(date(b.concluido_em, (SELECT desvio FROM v_virada))) AS ultimo_concluido,
               min(b.data) FILTER (WHERE b.situacao = 'planejado') AS proximo
        FROM v_bloco AS b
        JOIN v_bloco_materia AS bm ON bm.data = b.data AND bm.bloco = b.bloco
        GROUP BY bm.materia
    )
SELECT m.chave AS materia, m.nome, m.ordem, m.questoes, m.valor_centesimos,
       m.questoes * m.valor_centesimos AS pontos,
       round(100.0 * m.questoes * m.valor_centesimos
             / sum(m.questoes * m.valor_centesimos) OVER (), 1) AS pct_peso,
       t.topicos, t.marcados, t.topicos - t.marcados AS faltam, t.ultimo_marcado,
       coalesce(b.blocos_ate_ontem, 0) AS blocos_ate_ontem,
       coalesce(b.blocos_feitos, 0) AS blocos_feitos,
       coalesce(b.blocos_atrasados, 0) AS blocos_atrasados,
       coalesce(b.blocos_planejados, 0) AS blocos_planejados,
       CAST(round(coalesce(b.minutos_previstos_ate_ontem, 0)) AS INTEGER)
           AS minutos_previstos_ate_ontem,
       CAST(round(coalesce(b.segundos_foco, 0) / 60) AS INTEGER) AS minutos_foco,
       round(100.0 * coalesce(b.segundos_foco, 0)
             / nullif(sum(coalesce(b.segundos_foco, 0)) OVER (), 0), 1) AS pct_tempo,
       CAST(round(coalesce(b.questoes_feitas, 0)) AS INTEGER) AS questoes_feitas,
       b.ultimo_concluido, b.proximo
FROM item AS m
JOIN t ON t.materia = m.chave
LEFT JOIN b ON b.materia = m.chave;
CREATE VIEW v_andamento_semana AS
WITH
    b AS (
        SELECT date(data, '-6 days', 'weekday 1') AS semana,
               count(*) FILTER (WHERE NOT adicional) AS blocos,
               count(concluido_em) FILTER (WHERE NOT adicional) AS blocos_feitos,
               coalesce(sum(minutos) FILTER (WHERE NOT adicional), 0) AS minutos_previstos,
               coalesce(sum(questoes_previstas) FILTER (WHERE NOT adicional), 0) AS questoes_previstas,
               coalesce(sum(questoes_feitas) FILTER (WHERE NOT adicional), 0) AS questoes_feitas
        FROM v_bloco
        GROUP BY 1
    ),
    s AS (
        SELECT date(inicio, (SELECT desvio FROM v_virada), '-6 days', 'weekday 1') AS semana,
               sum(segundos) AS segundos
        FROM sessao_foco
        GROUP BY 1
    ),
    m AS (
        SELECT date(marcado_em, '-6 days', 'weekday 1') AS semana, count(*) AS topicos_marcados
        FROM v_item
        WHERE topico AND marcado_em IS NOT NULL
        GROUP BY 1
    ),
    sem (semana) AS (SELECT semana FROM b UNION SELECT semana FROM s UNION SELECT semana FROM m)
SELECT sem.semana AS inicio, date(sem.semana, '+6 days') AS fim,
       coalesce(b.blocos, 0) AS blocos, coalesce(b.blocos_feitos, 0) AS blocos_feitos,
       coalesce(b.minutos_previstos, 0) AS minutos_previstos,
       coalesce(s.segundos, 0) / 60 AS minutos_foco,
       coalesce(b.questoes_previstas, 0) AS questoes_previstas,
       coalesce(b.questoes_feitas, 0) AS questoes_feitas,
       coalesce(m.topicos_marcados, 0) AS topicos_marcados
FROM sem
LEFT JOIN b ON b.semana = sem.semana
LEFT JOIN s ON s.semana = sem.semana
LEFT JOIN m ON m.semana = sem.semana;
CREATE VIEW v_atrasado AS
SELECT b.data, b.bloco, b.tipo, b.titulo, b.materia, m.nome AS materia_nome, b.minutos, b.tarefas,
       b.tarefas_feitas, b.situacao, b.destino, dc.motivo,
       CAST(julianday((SELECT hoje FROM v_virada)) - julianday(b.data) AS INTEGER) AS dias,
       (SELECT group_concat(bi.item, ' ' ORDER BY bi.ordem)
        FROM crono_bloco_item AS bi
        WHERE bi.data = b.data AND bi.bloco = b.bloco) AS itens,
       (SELECT group_concat(iif(t.meta IS NULL, t.texto,
                                printf('%s (%d de %d)', t.texto, coalesce(tf.quantidade, 0), t.meta)),
                            ' | ' ORDER BY t.ordem)
        FROM crono_tarefa AS t
        LEFT JOIN crono_tarefa_feito AS tf
               ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave
        WHERE t.data = b.data AND t.bloco = b.bloco
          AND coalesce(tf.quantidade, 0) < coalesce(t.meta, 1)) AS pendentes
FROM v_bloco AS b
LEFT JOIN item AS m ON m.chave = b.materia
LEFT JOIN crono_bloco_descarte AS dc ON dc.data = b.data AND dc.bloco = b.bloco
WHERE NOT b.adicional AND b.situacao IN ('atrasado', 'replanejado', 'descartado');
CREATE VIEW v_bateria AS
WITH
    primeira AS (
        SELECT t.bateria, t.questao, t.certa, t.segundos, t.respondida_em,
               row_number() OVER (PARTITION BY t.bateria, t.questao ORDER BY t.id) AS n
        FROM tentativa AS t
        JOIN bateria_questao AS bq ON bq.bateria = t.bateria AND bq.questao = t.questao
        WHERE t.bateria IS NOT NULL
    ),
    agg AS (
        SELECT bateria, count(*) AS feitas, sum(certa) AS certas, sum(segundos) AS segundos,
               min(respondida_em) AS primeira_em, max(respondida_em) AS ultima_em
        FROM primeira
        WHERE n = 1
        GROUP BY bateria
    ),
    tot AS (
        SELECT bateria, count(*) AS questoes FROM bateria_questao GROUP BY bateria
    )
SELECT b.chave, b.titulo, b.objetivo, coalesce(tot.questoes, 0) AS questoes,
       coalesce(agg.feitas, 0) AS feitas, coalesce(agg.certas, 0) AS certas,
       coalesce(agg.segundos, 0) AS segundos, agg.primeira_em, agg.ultima_em,
       iif(agg.feitas = tot.questoes, agg.ultima_em, NULL) AS terminada_em,
       (SELECT cb.data FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco_data,
       (SELECT cb.bloco FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco,
       b.autor, l.chave AS lote, b.criado_em, b.alterado_em
FROM bateria AS b
LEFT JOIN tot ON tot.bateria = b.chave
LEFT JOIN agg ON agg.bateria = b.chave
LEFT JOIN ia_lote AS l ON l.id = b.lote
WHERE b.excluido_em IS NULL;
CREATE VIEW v_bloco AS
WITH
    hoje (d) AS (SELECT hoje FROM v_virada),
    mat AS (
        SELECT data, bloco, iif(count(*) = 1, min(materia), NULL) AS materia
        FROM v_bloco_materia
        GROUP BY data, bloco
    ),
    tar AS (
        SELECT t.data, t.bloco, count(*) AS tarefas,
               sum(coalesce(tf.quantidade, 0) >= coalesce(t.meta, 1)) AS tarefas_feitas,
               sum(iif(t.unidade = 'questoes', t.meta, 0)) AS questoes_previstas,
               sum(iif(t.unidade = 'questoes', min(coalesce(tf.quantidade, 0), t.meta), 0))
                   AS questoes_feitas
        FROM crono_tarefa AS t
        LEFT JOIN crono_tarefa_feito AS tf
               ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave
        GROUP BY t.data, t.bloco
    ),
    foco AS (
        SELECT bloco_data AS data, bloco, count(*) AS sessoes, sum(segundos) AS segundos
        FROM sessao_foco
        WHERE bloco IS NOT NULL
        GROUP BY bloco_data, bloco
    ),
    destino AS (
        SELECT origem_data AS data, origem_bloco AS bloco, min(data || '/' || bloco) AS destino
        FROM crono_bloco_origem
        GROUP BY origem_data, origem_bloco
    )
SELECT b.data, b.chave AS bloco, b.ordem, b.tipo, b.titulo, b.inicio, b.minutos, b.principal,
       b.adicional, mat.materia, f.concluido_em,
       CASE WHEN f.concluido_em IS NOT NULL THEN 'concluido'
            WHEN b.data >= (SELECT d FROM hoje) THEN 'planejado'
            WHEN de.destino IS NOT NULL THEN 'replanejado'
            WHEN dc.bloco IS NOT NULL THEN 'descartado'
            WHEN b.adicional THEN 'nao_feito'
            ELSE 'atrasado'
       END AS situacao,
       de.destino,
       coalesce(tar.tarefas, 0) AS tarefas, coalesce(tar.tarefas_feitas, 0) AS tarefas_feitas,
       coalesce(tar.questoes_previstas, 0) AS questoes_previstas,
       coalesce(tar.questoes_feitas, 0) AS questoes_feitas,
       coalesce(foco.sessoes, 0) AS sessoes, coalesce(foco.segundos, 0) AS segundos_foco
FROM crono_bloco AS b
LEFT JOIN mat ON mat.data = b.data AND mat.bloco = b.chave
LEFT JOIN tar ON tar.data = b.data AND tar.bloco = b.chave
LEFT JOIN foco ON foco.data = b.data AND foco.bloco = b.chave
LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave
LEFT JOIN destino AS de ON de.data = b.data AND de.bloco = b.chave
LEFT JOIN crono_bloco_descarte AS dc ON dc.data = b.data AND dc.bloco = b.chave;
CREATE VIEW v_bloco_materia AS
SELECT bi.data, bi.bloco, m.chave AS materia,
       count(*) * 1.0 / sum(count(*)) OVER (PARTITION BY bi.data, bi.bloco) AS fracao
FROM crono_bloco_item AS bi
JOIN item AS m ON m.pai IS NULL
              AND (bi.item = m.chave OR (bi.item > m.chave || '/' AND bi.item < m.chave || '0'))
GROUP BY bi.data, bi.bloco, m.chave;
CREATE VIEW v_bloco_revisao AS
SELECT bi.data, bi.bloco, bi.item, bi.ordem, f.feito_em AS revisado_em
FROM crono_bloco_item AS bi
LEFT JOIN crono_bloco_item_feito AS f
       ON f.data = bi.data AND f.bloco = bi.bloco AND f.item = bi.item;
CREATE VIEW v_bloco_tempo AS
SELECT b.data, b.chave AS bloco,
       coalesce((SELECT sum(m.segundos)
                 FROM crono_bloco_material AS bm
                 JOIN material AS m ON m.chave = bm.material
                 JOIN material_feito AS f ON f.material = m.chave
                 WHERE bm.data = b.data AND bm.bloco = b.chave), 0)
       + coalesce((SELECT sum(min(t.segundos, 600))
                   FROM crono_bloco_bateria AS bb
                   JOIN tentativa AS t ON t.bateria = bb.bateria AND t.contexto = 'treino'
                   WHERE bb.data = b.data AND bb.bloco = b.chave), 0)
       + coalesce((SELECT sum(s.segundos)
                   FROM v_simulado_sessao AS s
                   WHERE s.simulado = b.simulado), 0) AS segundos
FROM crono_bloco AS b;
CREATE VIEW v_bloco_topico AS
SELECT bi.data, bi.bloco, f.chave AS topico
FROM crono_bloco_item AS bi
JOIN item AS l ON l.chave = bi.item AND l.pai IS NOT NULL
JOIN item AS f ON f.chave = bi.item OR (f.chave > bi.item || '/' AND f.chave < bi.item || '0')
WHERE NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = f.chave);
CREATE VIEW v_cobertura_notas AS
SELECT iif(t.primeiro_estudo IS NULL, 'sem_nota', 'estudado_sem_nota') AS lacuna,
       t.chave, t.rotulo AS nome, t.materia, t.materia_nome, t.materia_pontos AS pontos, t.pos,
       t.primeiro_estudo AS desde
FROM v_topico AS t
JOIN v_revisao_item AS r ON r.chave = t.chave
WHERE r.notas = 0
UNION ALL
SELECT 'nunca_revisada', n.chave, n.titulo, n.materia, n.materia_nome, n.materia_pontos,
       n.grupo_pos, n.criado_em
FROM v_nota AS n
WHERE n.revisoes = 0;
CREATE VIEW v_contato AS
SELECT topico, data, bloco, tipo, min(dia) AS dia
FROM (
    SELECT bt.topico, bt.data, bt.bloco, b.tipo,
           date(f.concluido_em, (SELECT desvio FROM v_virada)) AS dia
    FROM v_bloco_topico AS bt
    JOIN crono_bloco AS b ON b.data = bt.data AND b.chave = bt.bloco
    JOIN crono_bloco_feito AS f ON f.data = bt.data AND f.bloco = bt.bloco
    UNION ALL
    SELECT bt.topico, bt.data, bt.bloco, b.tipo, date(tf.atualizado_em, (SELECT desvio FROM v_virada))
    FROM crono_tarefa AS t
    JOIN crono_tarefa_feito AS tf
         ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave
        AND tf.quantidade >= coalesce(t.meta, 1)
    JOIN crono_bloco AS b ON b.data = t.data AND b.chave = t.bloco
    JOIN v_bloco_topico AS bt
         ON bt.data = t.data AND bt.bloco = t.bloco
        AND (bt.topico = t.item OR (bt.topico > t.item || '/' AND bt.topico < t.item || '0'))
    WHERE t.item IS NOT NULL
      AND NOT EXISTS (SELECT 1 FROM crono_bloco_feito AS f WHERE f.data = t.data AND f.bloco = t.bloco)
)
GROUP BY topico, data, bloco;
CREATE VIEW v_crono_dia_json AS
WITH
    item AS (
        SELECT data, bloco, json_group_array(item ORDER BY ordem) AS j
        FROM crono_bloco_item
        GROUP BY data, bloco
    ),
    material AS (
        SELECT data, bloco, json_group_array(material ORDER BY ordem) AS j
        FROM crono_bloco_material
        GROUP BY data, bloco
    ),
    bateria AS (
        SELECT data, bloco, json_group_array(bateria ORDER BY ordem) AS j
        FROM crono_bloco_bateria
        GROUP BY data, bloco
    ),
    origem AS (
        SELECT data, bloco, json_group_array(origem_data || '/' || origem_bloco ORDER BY ordem) AS j
        FROM crono_bloco_origem
        GROUP BY data, bloco
    ),
    tarefa AS (
        SELECT data, bloco,
               json_group_array(json_patch('{}', json_object('chave', chave, 'texto', texto,
                                                             'meta', meta, 'unidade', unidade,
                                                             'item', item, 'descricao', descricao,
                                                             'icone', icone, 'cor', cor,
                                                             'conclui', iif(conclui = 'agente',
                                                                            'agente', NULL)))
                                ORDER BY ordem) AS j
        FROM crono_tarefa
        GROUP BY data, bloco
    ),
    -- objetivo: as linhas viram lista trocando o "\n" escapado por '","' (as linhas não têm
    -- caractere de controle; a barra invertida escapada é protegida antes).
    bloco AS (
        SELECT b.data,
               json_group_array(json_patch('{}', json_object(
                   'chave', b.chave, 'tipo', b.tipo, 'titulo', b.titulo, 'inicio', b.inicio,
                   'minutos', b.minutos,
                   'principal', iif(b.principal, json('true'), NULL),
                   'adicional', iif(b.adicional, json('true'), NULL),
                   'nota', b.nota, 'edital', json(i.j), 'materiais', json(m.j),
                   'baterias', json(ba.j), 'simulado', b.simulado, 'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
        LEFT JOIN material AS m ON m.data = b.data AND m.bloco = b.chave
        LEFT JOIN bateria AS ba ON ba.data = b.data AND ba.bloco = b.chave
        LEFT JOIN origem AS o ON o.data = b.data AND o.bloco = b.chave
        LEFT JOIN tarefa AS t ON t.data = b.data AND t.bloco = b.chave
        GROUP BY b.data
    )
SELECT d.data, p.chave AS plano, p.autor, p.importado_em,
       json_patch('{}', json_object('data', d.data, 'titulo', d.titulo, 'nota', d.nota,
                                    'blocos', json(coalesce(bl.j, '[]')))) AS json
FROM crono_dia AS d
JOIN crono_plano AS p ON p.id = d.plano
LEFT JOIN bloco AS bl ON bl.data = d.data;
CREATE VIEW v_dia AS
WITH
    foco_dia AS (
        SELECT date(inicio, (SELECT desvio FROM v_virada)) AS data, sum(segundos) AS segundos
        FROM sessao_foco
        GROUP BY 1
    ),
    versao AS (
        SELECT v.data, p.importado_em AS desde, s.importado_em AS ate, v.conteudo
        FROM crono_dia_versao AS v
        JOIN crono_plano AS p ON p.id = v.plano
        JOIN crono_plano AS s ON s.id = v.substituida_por
        UNION ALL
        SELECT data, importado_em, NULL, json
        FROM v_crono_dia_json
    ),
    inicio AS (
        SELECT data, conteudo
        FROM (
            SELECT data, conteudo,
                   row_number() OVER (PARTITION BY data ORDER BY em_vigor DESC, desde) AS n
            FROM (
                SELECT data, desde, conteudo, comeco,
                       desde < comeco AND (ate IS NULL OR ate >= comeco) AS em_vigor
                FROM (
                    SELECT *, datetime(data, '+' || (SELECT vira_as FROM v_virada)) AS comeco
                    FROM versao
                )
            )
            WHERE em_vigor OR desde >= comeco
        )
        WHERE n = 1
    ),
    ini AS (
        SELECT i.data, count(e.value) AS blocos, coalesce(sum(e.value ->> '$.minutos'), 0) AS minutos
        FROM inicio AS i
        LEFT JOIN json_each(i.conteudo, '$.blocos') AS e ON (e.value ->> '$.adicional') IS NOT 1
        GROUP BY i.data
    )
SELECT d.data, substr('domsegterquaquisexsáb', 1 + 3 * strftime('%w', d.data), 3) AS dia_semana,
       d.titulo, p.chave AS plano, p.autor,
       count(b.bloco) FILTER (WHERE NOT b.adicional) AS blocos,
       count(b.concluido_em) FILTER (WHERE NOT b.adicional) AS blocos_feitos,
       coalesce(sum(b.minutos) FILTER (WHERE NOT b.adicional), 0) AS minutos_previstos,
       coalesce(sum(b.tarefas) FILTER (WHERE NOT b.adicional), 0) AS tarefas,
       coalesce(sum(b.tarefas_feitas) FILTER (WHERE NOT b.adicional), 0) AS tarefas_feitas,
       coalesce(sum(b.questoes_previstas) FILTER (WHERE NOT b.adicional), 0) AS questoes_previstas,
       coalesce(sum(b.questoes_feitas) FILTER (WHERE NOT b.adicional), 0) AS questoes_feitas,
       coalesce(sum(b.segundos_foco), 0) / 60 AS minutos_foco_blocos,
       coalesce(fd.segundos, 0) / 60 AS minutos_foco_dia,
       count(b.bloco) FILTER (WHERE b.adicional) AS adicionais,
       count(b.concluido_em) FILTER (WHERE b.adicional) AS adicionais_feitos,
       coalesce(sum(b.minutos) FILTER (WHERE b.adicional), 0) AS minutos_adicionais,
       ini.blocos AS blocos_inicio, ini.minutos AS minutos_inicio
FROM crono_dia AS d
JOIN crono_plano AS p ON p.id = d.plano
LEFT JOIN v_bloco AS b ON b.data = d.data
LEFT JOIN foco_dia AS fd ON fd.data = d.data
LEFT JOIN ini ON ini.data = d.data
GROUP BY d.data;
CREATE VIEW v_etapa AS
SELECT e.etapa, l.chave AS lote, l.escrito_em
FROM observacao_etapa AS e
JOIN ia_lote AS l ON l.id = e.lote
ORDER BY l.escrito_em DESC, l.id DESC
LIMIT 1;
CREATE VIEW v_falta_estudar AS
SELECT * FROM v_topico WHERE marcado_em IS NULL;
CREATE VIEW v_item AS
WITH RECURSIVE arvore (chave, materia, nivel, pos, rotulo) AS (
    SELECT chave, chave, 1, printf('%05d', ordem), nome
    FROM item
    WHERE pai IS NULL AND cargo = (SELECT cargo FROM v_escopo)
    UNION ALL
    SELECT i.chave, a.materia, a.nivel + 1, a.pos || printf('.%05d', i.ordem),
           iif(a.nivel = 1, i.nome, a.rotulo || ' › ' || i.nome)
    FROM item AS i
    JOIN arvore AS a ON i.pai = a.chave
)
SELECT a.chave, i.nome, a.rotulo, i.pai, a.nivel, a.pos, a.materia, m.nome AS materia_nome,
       m.ordem AS materia_ordem, m.questoes * m.valor_centesimos AS materia_pontos,
       NOT EXISTS (SELECT 1 FROM item AS f WHERE f.pai = a.chave) AS topico,
       mc.concluido_em AS marcado_em
FROM arvore AS a
JOIN item AS i ON i.chave = a.chave
JOIN item AS m ON m.chave = a.materia
LEFT JOIN marcacao AS mc ON mc.item = a.chave;
CREATE VIEW v_material AS
WITH
    vivo AS MATERIALIZED (
        SELECT m.*,
               CASE WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = m.item) THEN m.item
                    ELSE (SELECT i.chave FROM item AS i
                          WHERE i.cargo = (SELECT cargo FROM v_escopo)
                            AND m.item > i.chave || '/' AND m.item < i.chave || '0'
                          ORDER BY length(i.chave) DESC
                          LIMIT 1)
               END AS grupo,
               iif(m.link GLOB '[hH][tT][tT][pP]://*' OR m.link GLOB '[hH][tT][tT][pP][sS]://*',
                   substr(m.link, instr(m.link, '://') + 3), NULL) AS resto,
               replace(m.link, '\', '/') AS barra,
               CASE WHEN m.segundos IS NULL THEN NULL
                    WHEN m.segundos < 3600 THEN printf('%d:%02d', m.segundos / 60, m.segundos % 60)
                    ELSE printf('%d:%02d:%02d', m.segundos / 3600, m.segundos / 60 % 60,
                                m.segundos % 60)
               END AS duracao
        FROM material AS m
        WHERE m.excluido_em IS NULL
          AND m.item > (SELECT cargo FROM v_escopo) || '/'
          AND m.item < (SELECT cargo FROM v_escopo) || '0'
    ),
    -- O domínio: do fim de "://" até o primeiro caractere que não é de domínio nem porta.
    host AS (
        SELECT chave,
               lower(substr(resto, 1, length(resto) - length(ltrim(resto,
                   'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-:')))) AS h
        FROM vivo
        WHERE resto IS NOT NULL
    )
SELECT m.chave, m.item, m.item = m.grupo AS item_existe, m.grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, a.chave AS assunto,
       a.nome AS assunto_nome, g.materia, g.materia_nome, g.materia_ordem,
       m.tipo, t.nome AS tipo_nome, m.titulo, m.link,
       CASE WHEN m.youtube IS NOT NULL THEN coalesce(y.canal, 'YouTube')
            WHEN m.resto IS NOT NULL THEN
                iif(hs.d GLOB 'www.*', substr(hs.d, 5), hs.d)
            ELSE substr(m.barra, length(rtrim(m.barra, replace(m.barra, '/', ''))) + 1)
       END AS origem,
       m.youtube, y.titulo AS youtube_titulo, y.canal AS youtube_canal,
       CASE WHEN m.youtube IS NULL THEN NULL
            WHEN y.dados = 'buscar' OR y.imagem = 'buscar' THEN 'buscando'
            WHEN y.dados = 'ausente' AND y.imagem = 'ausente' THEN 'indisponivel'
            WHEN y.dados = 'ausente' OR y.imagem = 'ausente' THEN 'parcial'
            ELSE 'pronto'
       END AS youtube_situacao,
       m.segundos, m.duracao, m.descricao, m.ordem, m.autor, l.chave AS lote, m.criado_em,
       m.alterado_em, f.estudado_em,
       json_patch('{}', json_object('chave', m.chave, 'item', m.item, 'tipo', m.tipo,
                                    'titulo', m.titulo, 'link', m.link, 'duracao', m.duracao,
                                    'descricao', m.descricao, 'ordem', m.ordem)) AS json
FROM vivo AS m
LEFT JOIN (SELECT chave, substr(h, 1, instr(h || ':', ':') - 1) AS d FROM host) AS hs
       ON hs.chave = m.chave
LEFT JOIN v_item AS g ON g.chave = m.grupo
-- O assunto: entre os filhos da matéria (índice item_pai), o que é o grupo ou está acima dele.
LEFT JOIN item AS a
       ON a.pai = g.materia
      AND (a.chave = m.grupo OR (m.grupo > a.chave || '/' AND m.grupo < a.chave || '0'))
JOIN material_tipo AS t ON t.chave = m.tipo
LEFT JOIN youtube AS y ON y.id = m.youtube
LEFT JOIN material_lote AS l ON l.id = m.lote
LEFT JOIN material_feito AS f ON f.material = m.chave;
CREATE VIEW v_material_materia AS
SELECT mt.chave AS materia, mt.nome, mt.ordem,
       count(v.chave) AS materiais, count(v.estudado_em) AS estudados,
       count(DISTINCT v.grupo) FILTER (WHERE NOT v.geral) AS itens,
       coalesce(sum(v.segundos), 0) AS segundos,
       coalesce(sum(v.segundos) FILTER (WHERE v.estudado_em IS NOT NULL), 0) AS segundos_estudados,
       count(v.chave) FILTER (WHERE v.segundos IS NULL) AS sem_duracao
FROM item AS mt
LEFT JOIN v_material AS v ON v.materia = mt.chave
WHERE mt.pai IS NULL AND mt.cargo = (SELECT cargo FROM v_escopo)
GROUP BY mt.chave;
CREATE VIEW v_material_por_estudar AS
SELECT v.chave, v.materia, v.materia_nome, v.grupo, v.grupo_rotulo, v.grupo_pos, v.tipo, v.titulo,
       v.duracao, v.segundos, v.link, v.youtube_situacao,
       count(t.chave) AS topicos, count(mc.item) AS topicos_marcados
FROM v_material AS v
-- item e marcacao direto (não v_item, que é recursiva): a faixa de chaves usa a chave primária.
LEFT JOIN item AS t
       ON NOT v.geral
      AND (t.chave = v.grupo OR (t.chave > v.grupo || '/' AND t.chave < v.grupo || '0'))
      AND NOT EXISTS (SELECT 1 FROM item AS f WHERE f.pai = t.chave)
LEFT JOIN marcacao AS mc ON mc.item = t.chave
WHERE v.estudado_em IS NULL
GROUP BY v.chave;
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
CREATE VIEW v_nota AS
WITH
    viva AS MATERIALIZED (
        SELECT n.chave, p.item AS principal,
               CASE WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = p.item) THEN p.item
                    ELSE (SELECT i.chave FROM item AS i
                          WHERE i.cargo = (SELECT cargo FROM v_escopo)
                            AND p.item > i.chave || '/' AND p.item < i.chave || '0'
                          ORDER BY length(i.chave) DESC
                          LIMIT 1)
               END AS grupo
        FROM nota AS n
        JOIN nota_item AS p ON p.nota = n.chave AND p.principal
        WHERE n.excluido_em IS NULL
          AND p.item > (SELECT cargo FROM v_escopo) || '/'
          AND p.item < (SELECT cargo FROM v_escopo) || '0'
    ),
    revisao AS (
        SELECT r.nota, count(*) AS revisoes, min(r.revisada_em) AS primeira_revisao,
               max(r.revisada_em) AS ultima_revisao,
               (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = r.nota
                ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1) AS versao_revisada
        FROM nota_revisao AS r
        GROUP BY r.nota
    )
SELECT n.chave, n.tipo, t.nome AS tipo_nome, n.titulo, n.versao,
       v.principal, v.principal = v.grupo AS principal_existe, v.grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, g.materia,
       g.materia_nome, g.materia_ordem, g.materia_pontos,
       (SELECT count(*) FROM nota_item AS i WHERE i.nota = n.chave) AS itens,
       length(n.markdown) AS caracteres,
       (SELECT count(*) FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL) AS imagens,
       n.autor, l.chave AS lote, n.criado_em, n.alterado_em,
       coalesce(r.revisoes, 0) AS revisoes, r.primeira_revisao, r.ultima_revisao,
       r.versao_revisada, f.favoritada_em,
       json_patch('{}', json_object(
           'chave', n.chave, 'tipo', n.tipo, 'titulo', n.titulo,
           'itens', json((SELECT json_group_array(iif(i.principal,
                                                      json_object('item', i.item,
                                                                  'principal', json('true')),
                                                      json_object('item', i.item))
                                                  ORDER BY i.ordem)
                          FROM nota_item AS i WHERE i.nota = n.chave)),
           'markdown', n.markdown,
           'imagens', json((SELECT iif(count(*) = 0, NULL,
                                       json_group_array(json_object('nome', m.nome,
                                                                    'arquivo', m.nome)
                                                        ORDER BY m.nome))
                            FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL))))
           AS json
FROM viva AS v
JOIN nota AS n ON n.chave = v.chave
JOIN nota_tipo AS t ON t.chave = n.tipo
LEFT JOIN v_item AS g ON g.chave = v.grupo
LEFT JOIN nota_lote AS l ON l.id = n.lote
LEFT JOIN revisao AS r ON r.nota = n.chave
LEFT JOIN nota_favorita AS f ON f.nota = n.chave;
CREATE VIEW v_nota_item AS
SELECT ni.nota, ni.item, ni.ordem, ni.principal, vi.chave IS NOT NULL AS item_existe,
       vi.nome AS item_nome, vi.rotulo AS item_rotulo, vi.pos AS item_pos, vi.nivel,
       vi.topico, vi.materia, vi.materia_nome, n.tipo, n.titulo
FROM nota_item AS ni
JOIN v_nota AS n ON n.chave = ni.nota
LEFT JOIN v_item AS vi ON vi.chave = ni.item;
CREATE VIEW v_nunca_planejado AS
SELECT chave, nome, rotulo, pos, materia, materia_nome, materia_pontos, marcado_em
FROM v_topico
WHERE blocos = 0;
CREATE VIEW v_observacao AS
SELECT o.id, o.chave, o.tipo, o.data, o.texto, o.base, o.acao, o.dia, o.autor,
       l.chave AS lote, o.lote AS lote_id, l.escrito_em, o.importado_em, o.titulo, o.icone, o.cor,
       o.largura
FROM observacao AS o
JOIN ia_lote AS l ON l.id = o.lote;
CREATE VIEW v_ponto_critico AS
WITH
    base AS (
        SELECT loc.principal AS item, count(*) AS n, sum(t.certa) AS certas
        FROM tentativa AS t
        JOIN questao AS q ON q.chave = t.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
        JOIN v_questao_local AS loc ON loc.chave = t.questao
        WHERE t.numero = 1
        GROUP BY loc.principal
    )
SELECT b.item AS chave, vi.nome, vi.rotulo, vi.pos, vi.materia, vi.materia_nome, b.n, b.certas,
       round(100.0 * b.certas / b.n, 1) AS pct_acerto, b.n >= 5 AS amostra_suficiente,
       CAST(round((1.0 - 1.0 * b.certas / b.n) * m.valor_centesimos * m.questoes
                  * (SELECT count(*) FROM v_item AS f
                     WHERE f.topico AND (f.chave = b.item
                                         OR (f.chave > b.item || '/' AND f.chave < b.item || '0')))
                  / nullif((SELECT count(*) FROM v_item AS f
                            WHERE f.topico AND f.materia = vi.materia), 0)) AS INTEGER)
           AS impacto_centesimos
FROM base AS b
JOIN v_item AS vi ON vi.chave = b.item
JOIN item AS m ON m.chave = vi.materia;
CREATE VIEW v_questao AS
WITH
    t AS (
        SELECT questao, count(*) AS tentativas, sum(certa) AS acertos,
               max(respondida_em) AS ultima_em
        FROM tentativa
        GROUP BY questao
    )
SELECT q.chave, q.formato, q.estado, q.origem, o.nome AS origem_nome, q.versao, q.dificuldade,
       q.banca, q.ano, q.orgao, q.cargo, q.prova, q.numero, q.fonte, q.texto_base, q.validacao,
       q.validada_em, q.autor, l.chave AS lote, q.criado_em, q.alterado_em,
       loc.principal, loc.rotulo, loc.pos, loc.materia, loc.materia_nome, loc.materia_ordem,
       loc.assunto, loc.assunto_nome,
       (SELECT count(*) FROM questao_item AS i WHERE i.questao = q.chave) AS itens,
       q.estado = 'validada' AS conta,
       coalesce(t.tentativas, 0) AS tentativas, coalesce(t.acertos, 0) AS acertos, t.ultima_em,
       (SELECT x.certa FROM tentativa AS x WHERE x.questao = q.chave AND x.numero = 1)
           AS primeira_certa,
       (SELECT x.certa FROM tentativa AS x WHERE x.questao = q.chave
        ORDER BY x.numero DESC LIMIT 1) AS ultima_certa,
       m.marcada_em,
       json_patch('{}', json_object(
           'chave', q.chave, 'formato', q.formato, 'enunciado', q.enunciado,
           'texto_base', q.texto_base, 'gabarito', q.gabarito, 'explicacao', q.explicacao,
           'dificuldade', q.dificuldade, 'origem', q.origem, 'banca', q.banca, 'ano', q.ano,
           'orgao', q.orgao, 'cargo', q.cargo, 'prova', q.prova, 'numero', q.numero,
           'fonte', q.fonte, 'estado', q.estado, 'validacao', q.validacao,
           'validada_em', q.validada_em,
           'itens', json((SELECT json_group_array(i.item ORDER BY i.ordem)
                          FROM questao_item AS i WHERE i.questao = q.chave)),
           'alternativas', json((SELECT iif(count(*) = 0, NULL,
                                            json_group_array(json_object('letra', a.letra,
                                                                         'texto', a.texto,
                                                                         'explicacao', a.explicacao)
                                                             ORDER BY a.letra))
                                 FROM alternativa AS a WHERE a.questao = q.chave)))) AS json
FROM questao AS q
JOIN v_questao_local AS loc ON loc.chave = q.chave
JOIN questao_origem AS o ON o.chave = q.origem
LEFT JOIN ia_lote AS l ON l.id = q.lote
LEFT JOIN t ON t.questao = q.chave
LEFT JOIN questao_marcada AS m ON m.questao = q.chave;
CREATE VIEW v_questao_item AS
WITH
    par AS (
        SELECT DISTINCT vi.chave AS item, q.chave AS questao
        FROM v_item AS vi
        JOIN questao_item AS qi
          ON qi.item = vi.chave OR (qi.item > vi.chave || '/' AND qi.item < vi.chave || '0')
        JOIN questao AS q ON q.chave = qi.questao
        WHERE q.estado = 'validada' AND q.excluido_em IS NULL
    ),
    qs AS (
        SELECT t.questao, count(*) AS tentativas, sum(t.certa) AS acertos,
               max(t.respondida_em) AS ultima_em,
               sum(t.certa) FILTER (WHERE t.numero = 1) AS primeira_certa
        FROM tentativa AS t
        GROUP BY t.questao
    )
SELECT par.item AS chave, count(*) AS questoes, count(qs.questao) AS feitas,
       coalesce(sum(qs.primeira_certa), 0) AS primeiras_certas,
       coalesce(sum(qs.tentativas), 0) AS tentativas, coalesce(sum(qs.acertos), 0) AS acertos,
       max(qs.ultima_em) AS ultima_em
FROM par
LEFT JOIN qs ON qs.questao = par.questao
GROUP BY par.item;
CREATE VIEW v_questao_local AS
SELECT q.chave, p.item AS principal, vi.nome AS principal_nome, vi.rotulo, vi.pos, vi.nivel,
       vi.materia, vi.materia_nome, vi.materia_ordem, vi.materia_pontos,
       a.chave AS assunto, a.nome AS assunto_nome
FROM questao AS q
JOIN questao_item AS p ON p.questao = q.chave AND p.principal
JOIN v_item AS vi ON vi.chave = p.item
LEFT JOIN item AS a
       ON a.pai = vi.materia
      AND (a.chave = vi.chave OR (vi.chave > a.chave || '/' AND vi.chave < a.chave || '0'))
WHERE q.excluido_em IS NULL;
CREATE VIEW v_questao_para_rever AS
SELECT q.chave, q.materia, q.materia_nome, q.principal, q.rotulo,
       q.ultima_certa = 0 AS errada, q.marcada_em IS NOT NULL AS marcada, q.marcada_em, q.ultima_em
FROM v_questao AS q
WHERE q.conta AND (q.ultima_certa = 0 OR q.marcada_em IS NOT NULL);
CREATE VIEW v_questao_sem_item AS
SELECT q.chave, q.estado, p.item AS principal
FROM questao AS q
JOIN questao_item AS p ON p.questao = q.chave AND p.principal
WHERE q.excluido_em IS NULL
  AND p.item > (SELECT cargo FROM v_escopo) || '/' AND p.item < (SELECT cargo FROM v_escopo) || '0'
  AND NOT EXISTS (SELECT 1 FROM v_item AS vi WHERE vi.chave = p.item);
CREATE VIEW v_revisao_item AS
WITH
    cobre AS (
        SELECT vi.chave AS item, ni.nota, ni.item = vi.chave AS propria
        FROM v_item AS vi
        JOIN nota_item AS ni
          ON ni.item = vi.chave
          OR (vi.chave > ni.item || '/' AND vi.chave < ni.item || '0'
              AND length(ni.item) - length(replace(ni.item, '/', '')) > 2)
    )
SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.nivel, vi.materia, vi.materia_nome,
       vi.materia_pontos, vi.topico, vi.marcado_em,
       count(DISTINCT c.nota) FILTER (WHERE n.excluido_em IS NULL) AS notas,
       count(DISTINCT c.nota) FILTER (WHERE n.excluido_em IS NULL AND c.propria) AS proprias,
       count(DISTINCT r.id) AS revisoes, count(DISTINCT r.nota) AS notas_revisadas,
       min(r.revisada_em) AS primeira_revisao, max(r.revisada_em) AS ultima_revisao
FROM v_item AS vi
LEFT JOIN cobre AS c ON c.item = vi.chave
LEFT JOIN nota AS n ON n.chave = c.nota
LEFT JOIN nota_revisao AS r ON r.nota = c.nota
GROUP BY vi.chave;
CREATE VIEW v_ritmo AS
WITH RECURSIVE
    hoje (d) AS (SELECT hoje FROM v_virada),
    c AS (
        SELECT c.chave, e.prova_em, e.prova_confirmada
        FROM cargo AS c
        JOIN edital AS e ON e.chave = c.edital
        WHERE c.chave = (SELECT cargo FROM v_escopo)
    ),
    t AS (
        SELECT count(*) AS topicos, count(marcado_em) AS marcados,
               count(*) FILTER (WHERE marcado_em > date((SELECT d FROM hoje), '-14 days'))
                   AS marcados_14d
        FROM v_item
        WHERE topico
    ),
    s AS (
        SELECT coalesce(sum(segundos), 0) AS segundos_7d
        FROM sessao_foco
        WHERE inicio >= datetime((SELECT d FROM hoje), '-7 days', '+' || (SELECT vira_as FROM v_virada))
          AND inicio < datetime((SELECT d FROM hoje), '+' || (SELECT vira_as FROM v_virada))
    ),
    a AS (
        SELECT count(*) AS blocos_14d, count(concluido_em) AS feitos_14d
        FROM v_bloco
        WHERE NOT adicional AND data < (SELECT d FROM hoje)
          AND data >= date((SELECT d FROM hoje), '-14 days')
    ),
    p AS (SELECT max(data) AS planejado_ate FROM crono_dia),
    dias (d) AS (
        SELECT d FROM hoje
        UNION ALL
        SELECT date(dias.d, '+1 day') FROM dias, c
        WHERE dias.d < c.prova_em AND dias.d < date((SELECT d FROM hoje), '+3660 days')
    ),
    vazio AS (
        SELECT min(d) AS desde, count(*) AS dias
        FROM dias
        WHERE d NOT IN (SELECT data FROM crono_dia)
    )
SELECT c.chave AS cargo, c.prova_em, c.prova_confirmada, hoje.d AS hoje,
       CAST(julianday(c.prova_em) - julianday(hoje.d) AS INTEGER) AS dias_ate_prova,
       t.topicos, t.marcados, t.topicos - t.marcados AS faltam,
       round((t.topicos - t.marcados) * 1.0
             / max(1, julianday(c.prova_em) - julianday(hoje.d)), 2) AS topicos_por_dia_necessarios,
       round(t.marcados_14d / 14.0, 2) AS topicos_por_dia_14d,
       round(s.segundos_7d / 3600.0, 1) AS horas_foco_7d,
       a.blocos_14d, a.feitos_14d, p.planejado_ate,
       vazio.desde AS sem_plano_desde, vazio.dias AS dias_sem_plano
FROM c, t, s, a, p, hoje, vazio;
CREATE VIEW v_simulado AS
WITH
    q AS (
        SELECT simulado, count(*) AS questoes, sum(valor_centesimos) AS maximo
        FROM simulado_questao
        GROUP BY simulado
    ),
    m AS (
        SELECT sq.simulado, sq.materia, count(*) AS n, i.questoes AS previstas
        FROM simulado_questao AS sq
        JOIN item AS i ON i.chave = sq.materia
        GROUP BY sq.simulado, sq.materia
    ),
    completo AS (
        SELECT s.chave AS simulado,
               (SELECT count(*) FROM item AS i
                WHERE i.cargo = s.cargo AND i.pai IS NULL AND i.questoes IS NOT NULL)
               = (SELECT count(*) FROM m WHERE m.simulado = s.chave AND m.n = m.previstas) AS cheio
        FROM simulado AS s
    ),
    sessao AS (
        SELECT simulado, count(*) FILTER (WHERE entregue_em IS NOT NULL) AS entregues,
               max(id) FILTER (WHERE entregue_em IS NULL) AS aberta,
               max(entregue_em) AS ultima_entrega
        FROM simulado_sessao
        WHERE descartada_em IS NULL
        GROUP BY simulado
    )
SELECT s.chave, s.titulo, s.prevista_em, s.duracao_min, q.questoes, q.maximo AS maximo_centesimos,
       s.minimo_centesimos, completo.cheio AS completo, coalesce(sessao.entregues, 0) AS entregues,
       sessao.aberta AS sessao_aberta, sessao.ultima_entrega, s.autor, l.chave AS lote,
       s.criado_em, s.alterado_em
FROM simulado AS s
JOIN q ON q.simulado = s.chave
JOIN completo ON completo.simulado = s.chave
LEFT JOIN sessao ON sessao.simulado = s.chave
LEFT JOIN ia_lote AS l ON l.id = s.lote
WHERE s.excluido_em IS NULL;
CREATE VIEW v_simulado_materia AS
SELECT r.sessao, r.simulado, r.materia, m.nome AS materia_nome, m.ordem AS materia_ordem,
       count(*) AS questoes, count(*) FILTER (WHERE r.certa = 1) AS acertos,
       count(*) FILTER (WHERE r.certa = 0) AS erros, count(*) FILTER (WHERE r.em_branco) AS brancas,
       sum(r.ganho) AS nota_centesimos, sum(r.valor_centesimos) AS maximo_centesimos,
       round(100.0 * count(*) FILTER (WHERE r.certa = 1) / count(*), 1) AS pct_acerto,
       sum(r.segundos) AS segundos
FROM v_simulado_resposta AS r
LEFT JOIN item AS m ON m.chave = r.materia
GROUP BY r.sessao, r.materia;
CREATE VIEW v_simulado_resposta AS
SELECT ss.id AS sessao, ss.simulado, sq.ordem, sq.questao, sq.materia, sq.valor_centesimos,
       r.resposta, coalesce(r.marcada, 0) AS marcada, coalesce(r.segundos, 0) AS segundos,
       t.certa, t.resposta IS NULL AS em_branco, coalesce(t.certa, 0) * sq.valor_centesimos AS ganho
FROM simulado_sessao AS ss
JOIN simulado AS s ON s.chave = ss.simulado
JOIN simulado_questao AS sq ON sq.simulado = ss.simulado
LEFT JOIN simulado_resposta AS r ON r.sessao = ss.id AND r.questao = sq.questao
LEFT JOIN tentativa AS t ON t.sessao = ss.id AND t.questao = sq.questao
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL;
CREATE VIEW v_simulado_sessao AS
SELECT ss.id AS sessao, ss.simulado, s.titulo, ss.iniciada_em, ss.entregue_em, ss.entregue_por,
       date(ss.entregue_em, (SELECT desvio FROM v_virada)) AS dia, ss.acertos, ss.erros, ss.brancas,
       ss.acertos + ss.erros + ss.brancas AS questoes, ss.nota_centesimos, ss.maximo_centesimos,
       ss.minimo_centesimos,
       round(100.0 * ss.nota_centesimos / nullif(ss.maximo_centesimos, 0), 1) AS pct_nota,
       ss.nota_centesimos >= ss.minimo_centesimos AS passou_minimo, ss.versao_calculo, ss.segundos
FROM simulado_sessao AS ss
JOIN simulado AS s ON s.chave = ss.simulado
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL;
CREATE VIEW v_tempo AS
WITH por_bloco AS (
    SELECT bloco_data AS data, bloco, count(*) AS sessoes, sum(segundos) AS segundos
    FROM sessao_foco
    GROUP BY bloco_data, bloco
)
SELECT pb.bloco IS NOT NULL AS ligado, bm.materia, m.nome AS materia_nome, b.tipo,
       count(b.bloco) AS blocos, sum(pb.sessoes) AS sessoes,
       CAST(round(sum(pb.segundos * coalesce(bm.fracao, 1)) / 60) AS INTEGER) AS minutos_foco,
       CAST(round(sum(b.minutos * coalesce(bm.fracao, 1))
                  FILTER (WHERE b.concluido_em IS NOT NULL)) AS INTEGER) AS previsto_concluidos,
       CAST(round(sum(pb.segundos * coalesce(bm.fracao, 1))
                  FILTER (WHERE b.concluido_em IS NOT NULL) / 60) AS INTEGER) AS real_concluidos
FROM por_bloco AS pb
LEFT JOIN v_bloco AS b ON b.data = pb.data AND b.bloco = pb.bloco
LEFT JOIN v_bloco_materia AS bm ON bm.data = pb.data AND bm.bloco = pb.bloco
LEFT JOIN item AS m ON m.chave = bm.materia
GROUP BY 1, 2, 4;
CREATE VIEW v_tempo_estudo AS
SELECT 'material' AS origem, m.chave, NULL AS sessao, f.estudado_em AS instante,
       date(f.estudado_em, (SELECT desvio FROM v_virada)) AS dia, m.segundos, m.item,
       NULL AS bateria
FROM material_feito AS f
JOIN material AS m ON m.chave = f.material
WHERE m.segundos IS NOT NULL
  AND m.item > (SELECT cargo FROM v_escopo) || '/' AND m.item < (SELECT cargo FROM v_escopo) || '0'
UNION ALL
SELECT 'questao', t.questao, NULL, t.respondida_em,
       date(t.respondida_em, (SELECT desvio FROM v_virada)), min(t.segundos, 600), NULL, t.bateria
FROM tentativa AS t
WHERE t.contexto = 'treino'
  AND EXISTS (SELECT 1 FROM questao_item AS p
              WHERE p.questao = t.questao AND p.principal
                AND p.item > (SELECT cargo FROM v_escopo) || '/' AND p.item < (SELECT cargo FROM v_escopo) || '0')
UNION ALL
SELECT 'simulado', s.simulado, s.sessao, s.entregue_em, s.dia, s.segundos, NULL, NULL
FROM v_simulado_sessao AS s;
CREATE VIEW v_tentativa AS
SELECT t.id, t.questao, t.versao, t.numero, t.numero = 1 AS primeira, t.resposta, t.certa,
       t.segundos, t.dificuldade AS dificuldade_percebida, t.contexto, t.bateria, t.sessao,
       t.respondida_em, date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
       q.estado, q.excluido_em IS NULL AND q.estado = 'validada' AS conta, q.origem,
       q.dificuldade AS dificuldade_estimada, loc.principal, loc.rotulo, loc.materia,
       loc.materia_nome, loc.assunto
FROM tentativa AS t
LEFT JOIN questao AS q ON q.chave = t.questao
LEFT JOIN v_questao_local AS loc ON loc.chave = t.questao
WHERE EXISTS (SELECT 1 FROM questao_item AS p
              WHERE p.questao = t.questao AND p.principal
                AND p.item > (SELECT cargo FROM v_escopo) || '/' AND p.item < (SELECT cargo FROM v_escopo) || '0');
CREATE VIEW v_topico AS
WITH
    hoje (d) AS (SELECT hoje FROM v_virada),
    cob AS (
        SELECT bt.topico, count(*) AS blocos, count(b.concluido_em) AS blocos_feitos,
               sum(b.segundos_foco) AS segundos_foco,
               count(*) FILTER (WHERE b.situacao = 'atrasado') AS atrasos,
               min(b.data) FILTER (WHERE b.situacao = 'planejado') AS proximo
        FROM v_bloco_topico AS bt
        JOIN v_bloco AS b ON b.data = bt.data AND b.bloco = bt.bloco
        GROUP BY bt.topico
    ),
    con AS (
        SELECT topico,
               count(*) FILTER (WHERE tipo IN ('teoria', 'leitura')) AS estudos,
               count(*) FILTER (WHERE tipo = 'revisao') AS revisoes,
               count(*) FILTER (WHERE tipo = 'questoes') AS baterias,
               min(dia) FILTER (WHERE tipo IN ('teoria', 'leitura', 'questoes')) AS primeiro,
               max(dia) FILTER (WHERE tipo = 'revisao') AS ultima_revisao,
               max(dia) AS ultimo
        FROM v_contato
        GROUP BY topico
    ),
    t AS (
        SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.materia, vi.materia_nome,
               vi.materia_pontos, vi.marcado_em,
               coalesce(cob.blocos, 0) AS blocos, coalesce(cob.blocos_feitos, 0) AS blocos_feitos,
               coalesce(con.estudos, 0) AS estudos, coalesce(con.revisoes, 0) AS revisoes,
               coalesce(con.baterias, 0) AS baterias,
               coalesce(cob.segundos_foco, 0) AS segundos_foco,
               coalesce(cob.atrasos, 0) AS atrasos,
               iif(con.primeiro IS NULL OR vi.marcado_em < con.primeiro, vi.marcado_em, con.primeiro)
                   AS primeiro_estudo,
               con.ultima_revisao,
               iif(con.ultimo IS NULL OR vi.marcado_em > con.ultimo, vi.marcado_em, con.ultimo)
                   AS ultimo_contato,
               cob.proximo
        FROM v_item AS vi
        LEFT JOIN cob ON cob.topico = vi.chave
        LEFT JOIN con ON con.topico = vi.chave
        WHERE vi.topico
    )
SELECT t.*,
       CAST(julianday((SELECT d FROM hoje)) - julianday(ultimo_contato) AS INTEGER)
           AS dias_sem_contato
FROM t;
CREATE VIEW v_virada AS
SELECT vira_as, '-' || vira_as AS desvio, date('now', 'localtime', '-' || vira_as) AS hoje
FROM (
    SELECT coalesce((SELECT valor FROM configuracao
                     WHERE chave = 'dia_vira_as' AND valor GLOB '[01][0-9]:[0-5][0-9]'
                       AND valor < '12:00'),
                    '04:00') AS vira_as
);

PRAGMA user_version = 18;
