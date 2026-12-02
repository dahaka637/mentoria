-- db_esquema_1.sql — migração 1: o esquema inicial do banco (descrito em
-- brain/API/banco-de-dados.md).
--
-- db_open roda este arquivo numa transação, instrução por instrução, quando o banco está na
-- versão 0 (recém-criado). Depois de publicada, uma migração nunca muda: mudanças no esquema
-- entram como um arquivo novo (db_esquema_2.sql...) no vetor DB_MIGRATIONS de db.c.
--
-- Todas as tabelas são STRICT (o tipo de cada coluna é verificado). Chaves de texto são as
-- chaves estáveis do arquivo do edital; as tabelas com chave de texto são WITHOUT ROWID (uma
-- árvore B só, já ordenada pela chave).

-- Identifica o arquivo como banco do Concurseiro ("Conc" em ASCII): db_open recusa um banco de
-- outro programa em vez de mexer nele.
PRAGMA application_id = 1131376227;

CREATE TABLE edital (
    chave        TEXT PRIMARY KEY,
    orgao        TEXT NOT NULL,
    numero       TEXT NOT NULL,
    banca        TEXT NOT NULL,
    publicado_em TEXT NOT NULL CHECK (date(publicado_em) IS publicado_em),
    prova_em     TEXT NOT NULL CHECK (date(prova_em) IS prova_em),
    fonte        TEXT NOT NULL,
    nota         TEXT
) STRICT, WITHOUT ROWID;

-- chave = "<edital>/<cargo>". A importação apaga e recria o cargo (os itens vão junto).
CREATE TABLE cargo (
    chave                  TEXT PRIMARY KEY,
    edital                 TEXT NOT NULL REFERENCES edital (chave) ON DELETE CASCADE,
    nome                   TEXT NOT NULL,
    requisito              TEXT,
    vagas                  TEXT,
    carga_horaria          TEXT,
    vencimento_centavos    INTEGER CHECK (vencimento_centavos BETWEEN 0 AND 1000000000),
    nota_minima_centesimos INTEGER CHECK (nota_minima_centesimos BETWEEN 0 AND 1000000),
    CHECK (chave = edital || '/' || substr(chave, length(edital) + 2))
) STRICT, WITHOUT ROWID;

CREATE INDEX cargo_edital ON cargo (edital);

-- O conteúdo programático: uma árvore por cargo. chave = "<cargo>/<matéria>/.../<item>", então
-- a chave de um item começa pela do pai (ou pela do cargo, nas matérias, que têm pai NULL).
-- ordem é a posição entre os irmãos, como no arquivo. Um item sem filhos é marcável.
CREATE TABLE item (
    chave            TEXT PRIMARY KEY CHECK (chave NOT GLOB '*[^a-z0-9/-]*'),
    cargo            TEXT NOT NULL REFERENCES cargo (chave) ON DELETE CASCADE,
    pai              TEXT REFERENCES item (chave) ON DELETE CASCADE,
    ordem            INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99999),
    nome             TEXT NOT NULL,
    nota             TEXT,
    icone            TEXT,
    questoes         INTEGER CHECK (questoes BETWEEN 1 AND 1000),
    valor_centesimos INTEGER CHECK (valor_centesimos BETWEEN 1 AND 100000),
    CHECK (substr(chave, 1, length(coalesce(pai, cargo)) + 1) = coalesce(pai, cargo) || '/'),
    CHECK ((questoes IS NULL) = (valor_centesimos IS NULL))
) STRICT, WITHOUT ROWID;

-- Matérias de um cargo (pai NULL) e a cascata quando o cargo é apagado.
CREATE INDEX item_cargo ON item (cargo, pai, ordem);
-- Filhos de um item, na ordem do edital, e a cascata quando um item é apagado.
CREATE INDEX item_pai ON item (pai, ordem);

-- Conclusão dos itens marcáveis. Sem chave estrangeira de propósito: a marcação é presa à chave
-- e sobrevive à reimportação do cargo (a de um item que sumiu fica guardada e é ignorada).
CREATE TABLE marcacao (
    item         TEXT PRIMARY KEY,
    concluido_em TEXT NOT NULL CHECK (date(concluido_em) IS concluido_em)
) STRICT, WITHOUT ROWID;

-- Grupos (itens com filhos) abertos ou fechados na tela da matéria; mesma regra da marcação.
CREATE TABLE abertura (
    item   TEXT PRIMARY KEY,
    aberto INTEGER NOT NULL CHECK (aberto IN (0, 1))
) STRICT, WITHOUT ROWID;

-- Cada intervalo contínuo de foco, em hora local "AAAA-MM-DD HH:MM:SS". segundos é o tempo
-- medido (não a diferença entre fim e início, que um ajuste do relógio pode distorcer).
CREATE TABLE sessao_foco (
    id       INTEGER PRIMARY KEY,
    inicio   TEXT NOT NULL CHECK (datetime(inicio) IS inicio),
    fim      TEXT NOT NULL CHECK (datetime(fim) IS fim),
    segundos INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 604800)
) STRICT;

CREATE INDEX sessao_foco_inicio ON sessao_foco (inicio);

-- Preferências do app (chave → valor). "cargo_ativo" é do banco: a importação a define.
CREATE TABLE configuracao (
    chave TEXT PRIMARY KEY,
    valor TEXT NOT NULL
) STRICT, WITHOUT ROWID;

PRAGMA user_version = 1;
