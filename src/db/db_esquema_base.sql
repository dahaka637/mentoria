-- db_esquema_base.sql — o esquema base: o banco novo na versão 50, numa instrução por
-- objeto (D5, a etapa 7). GERADO por scripts/consolidar_esquema.py a partir da cadeia de
-- migrações (db_esquema_1.sql a db_esquema_50.sql), que continua a fonte da verdade: não
-- edite à mão; mudou a cadeia, gere de novo (o teste test_esquema_base compara os dois
-- bancos objeto a objeto). Uma migração depois da 50 roda em cima dele, como num banco
-- velho. Antes de cada objeto, as migrações de onde ele veio.

PRAGMA application_id = 1131376227;

-- ---- As tabelas (104) --------------------------------------------------------

-- edital: migração 1, 2
CREATE TABLE edital (
    chave        TEXT PRIMARY KEY,
    orgao        TEXT NOT NULL,
    numero       TEXT NOT NULL,
    banca        TEXT NOT NULL,
    publicado_em TEXT NOT NULL CHECK (date(publicado_em) IS publicado_em),
    prova_em     TEXT NOT NULL CHECK (date(prova_em) IS prova_em),
    fonte        TEXT NOT NULL,
    nota         TEXT
, prova_confirmada INTEGER NOT NULL DEFAULT 0
    CHECK (prova_confirmada IN (0, 1))) STRICT, WITHOUT ROWID;

-- cargo: migração 1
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

-- item: migração 1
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

-- marcacao: migração 1
CREATE TABLE marcacao (
    item         TEXT PRIMARY KEY,
    concluido_em TEXT NOT NULL CHECK (date(concluido_em) IS concluido_em)
) STRICT, WITHOUT ROWID;

-- abertura: migração 1
CREATE TABLE abertura (
    item   TEXT PRIMARY KEY,
    aberto INTEGER NOT NULL CHECK (aberto IN (0, 1))
) STRICT, WITHOUT ROWID;

-- configuracao: migração 1
CREATE TABLE configuracao (
    chave TEXT PRIMARY KEY,
    valor TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- crono_tipo: migração 2
CREATE TABLE crono_tipo (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    icone     TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- crono_unidade: migração 2
CREATE TABLE crono_unidade (
    chave    TEXT PRIMARY KEY,
    singular TEXT NOT NULL,
    plural   TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- crono_plano: migração 2
CREATE TABLE crono_plano (
    id           INTEGER PRIMARY KEY,
    chave        TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    escrito_em   TEXT NOT NULL CHECK (datetime(escrito_em) IS escrito_em),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    nota         TEXT,
    CHECK (escrito_em <= importado_em)
) STRICT;

-- material_tipo: migração 3
CREATE TABLE material_tipo (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    icone     TEXT NOT NULL,
    singular  TEXT NOT NULL,
    plural    TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- material_lote: migração 3
CREATE TABLE material_lote (
    id           INTEGER PRIMARY KEY,
    chave        TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    escrito_em   TEXT NOT NULL CHECK (datetime(escrito_em) IS escrito_em),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    nota         TEXT,
    CHECK (escrito_em <= importado_em)
) STRICT;

-- youtube: migração 3
CREATE TABLE youtube (
    id           TEXT PRIMARY KEY CHECK (length(id) BETWEEN 11 AND 64
                                         AND id NOT GLOB '*[^A-Za-z0-9_-]*'),
    lista        INTEGER NOT NULL CHECK (lista = (length(id) <> 11)),
    dados        TEXT NOT NULL DEFAULT 'buscar' CHECK (dados IN ('buscar', 'ok', 'ausente')),
    imagem       TEXT NOT NULL DEFAULT 'buscar' CHECK (imagem IN ('buscar', 'ok', 'ausente')),
    tentativas   INTEGER NOT NULL DEFAULT 0 CHECK (tentativas BETWEEN 0 AND 1000000),
    proxima_em   TEXT CHECK (datetime(proxima_em) IS proxima_em),
    buscado_em   TEXT CHECK (datetime(buscado_em) IS buscado_em),
    titulo       TEXT,
    canal        TEXT,
    miniatura_de TEXT CHECK (length(miniatura_de) = 11 AND miniatura_de NOT GLOB '*[^A-Za-z0-9_-]*'),
    miniatura    BLOB CHECK (length(miniatura) BETWEEN 4 AND 1048576
                             AND substr(miniatura, 1, 3) = x'FFD8FF'),
    CHECK ((dados = 'ok') = (titulo IS NOT NULL)),
    CHECK ((imagem = 'ok') = (miniatura IS NOT NULL)),
    CHECK (lista OR miniatura_de = id),
    CHECK (imagem <> 'ok' OR miniatura_de IS NOT NULL)
) STRICT;

-- material: migração 3
CREATE TABLE material (
    chave         TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                          AND chave NOT GLOB '*[^a-z0-9-]*'),
    item          TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    tipo          TEXT NOT NULL REFERENCES material_tipo (chave),
    titulo        TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    link          TEXT NOT NULL CHECK (length(link) BETWEEN 1 AND 2000),
    youtube       TEXT REFERENCES youtube (id),
    segundos      INTEGER CHECK (segundos BETWEEN 1 AND 359999),
    descricao     TEXT CHECK (length(descricao) BETWEEN 1 AND 300),
    ordem         INTEGER CHECK (ordem BETWEEN 1 AND 999),
    autor         TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote          INTEGER REFERENCES material_lote (id),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em   TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em   TEXT CHECK (datetime(excluido_em) IS excluido_em),
    excluido_lote INTEGER REFERENCES material_lote (id),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono'),
    CHECK (youtube IS NULL OR tipo = 'video'),
    CHECK (excluido_lote IS NULL OR excluido_em IS NOT NULL)
) STRICT, WITHOUT ROWID;

-- material_feito: migração 3
CREATE TABLE material_feito (
    material    TEXT PRIMARY KEY,
    estudado_em TEXT NOT NULL CHECK (datetime(estudado_em) IS estudado_em)
) STRICT, WITHOUT ROWID;

-- nota_tipo: migração 4
CREATE TABLE nota_tipo (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    icone     TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- nota_lote: migração 4
CREATE TABLE nota_lote (
    id           INTEGER PRIMARY KEY,
    chave        TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    escrito_em   TEXT NOT NULL CHECK (datetime(escrito_em) IS escrito_em),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    nota         TEXT,
    CHECK (escrito_em <= importado_em)
) STRICT;

-- nota_item: migração 4
CREATE TABLE nota_item (
    nota      TEXT NOT NULL REFERENCES nota (chave),
    item      TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    ordem     INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 29),
    principal INTEGER NOT NULL CHECK (principal IN (0, 1)),
    PRIMARY KEY (nota, item)
) STRICT, WITHOUT ROWID;

-- nota_versao: migração 4
CREATE TABLE nota_versao (
    nota        TEXT NOT NULL REFERENCES nota (chave),
    versao      INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    tipo        TEXT NOT NULL REFERENCES nota_tipo (chave),
    titulo      TEXT NOT NULL,
    markdown    TEXT NOT NULL,
    itens       TEXT NOT NULL CHECK (json_valid(itens)),
    autor       TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote        INTEGER REFERENCES nota_lote (id),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    PRIMARY KEY (nota, versao)
) STRICT;

-- nota_imagem: migração 4
CREATE TABLE nota_imagem (
    nota    TEXT NOT NULL REFERENCES nota (chave),
    nome    TEXT NOT NULL CHECK (length(nome) BETWEEN 5 AND 70
                                 AND nome NOT GLOB '*[^a-z0-9.-]*'),
    desde   INTEGER NOT NULL CHECK (desde BETWEEN 1 AND 1000000),
    ate     INTEGER CHECK (ate BETWEEN desde AND 1000000),
    tipo    TEXT NOT NULL CHECK (tipo IN ('png', 'jpeg')),
    largura INTEGER NOT NULL CHECK (largura BETWEEN 1 AND 4096),
    altura  INTEGER NOT NULL CHECK (altura BETWEEN 1 AND 4096),
    bytes   BLOB NOT NULL CHECK (length(bytes) BETWEEN 8 AND 2097152
                                 AND iif(tipo = 'png', substr(bytes, 1, 8) = x'89504E470D0A1A0A',
                                         substr(bytes, 1, 3) = x'FFD8FF')),
    PRIMARY KEY (nota, nome, desde)
) STRICT;

-- nota_revisao: migração 4
CREATE TABLE nota_revisao (
    id          INTEGER PRIMARY KEY,
    nota        TEXT NOT NULL CHECK (length(nota) BETWEEN 1 AND 64),
    versao      INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    revisada_em TEXT NOT NULL CHECK (datetime(revisada_em) IS revisada_em)
) STRICT;

-- nota_favorita: migração 4
CREATE TABLE nota_favorita (
    nota          TEXT PRIMARY KEY CHECK (length(nota) BETWEEN 1 AND 64),
    favoritada_em TEXT NOT NULL CHECK (datetime(favoritada_em) IS favoritada_em)
) STRICT, WITHOUT ROWID;

-- questao_origem: migração 5
CREATE TABLE questao_origem (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- questao_dificuldade: migração 5
CREATE TABLE questao_dificuldade (
    chave TEXT PRIMARY KEY,
    ordem INTEGER NOT NULL UNIQUE,
    nome  TEXT NOT NULL
) STRICT, WITHOUT ROWID;

-- ia_lote: migração 5
CREATE TABLE ia_lote (
    id           INTEGER PRIMARY KEY,
    formato      TEXT NOT NULL CHECK (formato IN ('questoes', 'observacoes')),
    chave        TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    escrito_em   TEXT NOT NULL CHECK (datetime(escrito_em) IS escrito_em),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    nota         TEXT,
    CHECK (escrito_em <= importado_em)
) STRICT;

-- texto_base: migração 5
CREATE TABLE texto_base (
    chave       TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                        AND chave NOT GLOB '*[^a-z0-9-]*'),
    titulo      TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    markdown    TEXT NOT NULL CHECK (length(markdown) BETWEEN 1 AND 20000),
    autor       TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote        INTEGER REFERENCES ia_lote (id),
    criado_em   TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono')
) STRICT;

-- questao: migração 5
CREATE TABLE questao (
    chave         TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                          AND chave NOT GLOB '*[^a-z0-9-]*'),
    formato       TEXT NOT NULL CHECK (formato IN ('multipla', 'certo_errado')),
    enunciado     TEXT NOT NULL CHECK (length(enunciado) BETWEEN 1 AND 20000),
    texto_base    TEXT REFERENCES texto_base (chave),
    gabarito      TEXT NOT NULL CHECK (gabarito IN ('A', 'B', 'C', 'D', 'E', 'certo', 'errado')),
    explicacao    TEXT NOT NULL CHECK (length(explicacao) BETWEEN 1 AND 20000),
    dificuldade   TEXT NOT NULL REFERENCES questao_dificuldade (chave),
    origem        TEXT NOT NULL REFERENCES questao_origem (chave),
    banca         TEXT CHECK (length(banca) BETWEEN 1 AND 80),
    ano           INTEGER CHECK (ano BETWEEN 1950 AND 2100),
    orgao         TEXT CHECK (length(orgao) BETWEEN 1 AND 120),
    cargo         TEXT CHECK (length(cargo) BETWEEN 1 AND 120),
    prova         TEXT CHECK (length(prova) BETWEEN 1 AND 120),
    numero        INTEGER CHECK (numero BETWEEN 1 AND 1000),
    fonte         TEXT CHECK (length(fonte) BETWEEN 1 AND 300),
    estado        TEXT NOT NULL CHECK (estado IN ('candidata', 'validada', 'suspensa', 'anulada')),
    validacao     TEXT CHECK (length(validacao) BETWEEN 1 AND 300),
    validada_em   TEXT CHECK (date(validada_em) IS validada_em),
    versao        INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    autor         TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote          INTEGER REFERENCES ia_lote (id),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em   TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em   TEXT CHECK (datetime(excluido_em) IS excluido_em),
    excluido_lote INTEGER REFERENCES ia_lote (id),
    CHECK (formato = 'multipla' OR gabarito IN ('certo', 'errado')),
    CHECK (formato = 'certo_errado' OR gabarito IN ('A', 'B', 'C', 'D', 'E')),
    CHECK (origem <> 'real' OR (banca IS NOT NULL AND ano IS NOT NULL AND orgao IS NOT NULL)),
    CHECK (origem <> 'gerada' OR (banca IS NULL AND ano IS NULL AND orgao IS NULL
                                  AND cargo IS NULL AND prova IS NULL AND numero IS NULL
                                  AND fonte IS NULL)),
    CHECK (origem <> 'adaptada' OR fonte IS NOT NULL),
    CHECK (estado <> 'validada' OR (validacao IS NOT NULL AND validada_em IS NOT NULL)),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono'),
    CHECK (excluido_lote IS NULL OR excluido_em IS NOT NULL)
) STRICT;

-- alternativa: migração 5
CREATE TABLE alternativa (
    questao    TEXT NOT NULL REFERENCES questao (chave),
    letra      TEXT NOT NULL CHECK (letra IN ('A', 'B', 'C', 'D', 'E')),
    texto      TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 4000),
    explicacao TEXT NOT NULL CHECK (length(explicacao) BETWEEN 1 AND 4000),
    PRIMARY KEY (questao, letra)
) STRICT, WITHOUT ROWID;

-- questao_item: migração 5
CREATE TABLE questao_item (
    questao   TEXT NOT NULL REFERENCES questao (chave),
    item      TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    ordem     INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 7),
    principal INTEGER NOT NULL CHECK (principal IN (0, 1)),
    PRIMARY KEY (questao, item)
) STRICT, WITHOUT ROWID;

-- bateria_questao: migração 5
CREATE TABLE bateria_questao (
    bateria TEXT NOT NULL REFERENCES "bateria_todos" (chave),
    questao TEXT NOT NULL REFERENCES questao (chave),
    ordem   INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 100),
    PRIMARY KEY (bateria, questao),
    UNIQUE (bateria, ordem)
) STRICT, WITHOUT ROWID;

-- simulado_todos: migração 18
CREATE TABLE "simulado_todos" (
    chave            TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                             AND chave NOT GLOB '*[^a-z0-9-]*'),
    titulo           TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    cargo            TEXT NOT NULL,
    prevista_em      TEXT CHECK (date(prevista_em) IS prevista_em),
    duracao_min      INTEGER NOT NULL CHECK (duracao_min BETWEEN 10 AND 600),
    minimo_centesimos INTEGER CHECK (minimo_centesimos BETWEEN 0 AND 1000000),
    autor            TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote             INTEGER REFERENCES ia_lote (id),
    criado_em        TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em      TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em      TEXT CHECK (datetime(excluido_em) IS excluido_em),
    excluido_lote    INTEGER REFERENCES ia_lote (id),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono'),
    CHECK (excluido_lote IS NULL OR excluido_em IS NOT NULL)
) STRICT;

-- simulado_questao: migração 5
CREATE TABLE simulado_questao (
    simulado         TEXT NOT NULL REFERENCES "simulado_todos" (chave),
    questao          TEXT NOT NULL REFERENCES questao (chave),
    ordem            INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 300),
    materia          TEXT NOT NULL,
    valor_centesimos INTEGER NOT NULL CHECK (valor_centesimos BETWEEN 1 AND 100000),
    PRIMARY KEY (simulado, questao),
    UNIQUE (simulado, ordem)
) STRICT, WITHOUT ROWID;

-- tentativa: migração 5
CREATE TABLE tentativa (
    id            INTEGER PRIMARY KEY,
    questao       TEXT NOT NULL CHECK (length(questao) BETWEEN 1 AND 64),
    versao        INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    numero        INTEGER NOT NULL CHECK (numero >= 1),
    resposta      TEXT NOT NULL CHECK (resposta IN ('A', 'B', 'C', 'D', 'E', 'certo', 'errado')),
    certa         INTEGER NOT NULL CHECK (certa IN (0, 1)),
    segundos      INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    dificuldade   TEXT CHECK (dificuldade IN ('facil', 'media', 'dificil')),
    contexto      TEXT NOT NULL CHECK (contexto IN ('treino', 'simulado')),
    bateria       TEXT CHECK (length(bateria) BETWEEN 1 AND 64),
    sessao        INTEGER,
    respondida_em TEXT NOT NULL CHECK (datetime(respondida_em) IS respondida_em),
    UNIQUE (questao, numero),
    CHECK (contexto = 'simulado' OR sessao IS NULL),
    CHECK (contexto = 'treino' OR (sessao IS NOT NULL AND bateria IS NULL))
) STRICT;

-- questao_marcada: migração 5
CREATE TABLE questao_marcada (
    questao     TEXT PRIMARY KEY CHECK (length(questao) BETWEEN 1 AND 64),
    marcada_em  TEXT NOT NULL CHECK (datetime(marcada_em) IS marcada_em)
) STRICT, WITHOUT ROWID;

-- simulado_sessao: migração 5, 10, 16
CREATE TABLE simulado_sessao (
    id               INTEGER PRIMARY KEY,
    simulado         TEXT NOT NULL CHECK (length(simulado) BETWEEN 1 AND 64),
    iniciada_em      TEXT NOT NULL CHECK (datetime(iniciada_em) IS iniciada_em),
    limite_em        TEXT NOT NULL CHECK (datetime(limite_em) IS limite_em),
    entregue_em      TEXT CHECK (datetime(entregue_em) IS entregue_em),
    entregue_por     TEXT CHECK (entregue_por IN ('tempo', 'entrega')),
    acertos          INTEGER CHECK (acertos >= 0),
    erros            INTEGER CHECK (erros >= 0),
    brancas          INTEGER CHECK (brancas >= 0),
    nota_centesimos  INTEGER CHECK (nota_centesimos >= 0),
    maximo_centesimos INTEGER CHECK (maximo_centesimos >= 0),
    minimo_centesimos INTEGER CHECK (minimo_centesimos >= 0),
    versao_calculo   INTEGER CHECK (versao_calculo >= 1),
    segundos         INTEGER CHECK (segundos >= 0), descartada_em TEXT
    CHECK (descartada_em IS NULL
           OR (entregue_em IS NOT NULL AND datetime(descartada_em) IS descartada_em)), pausada_em TEXT CHECK (datetime(pausada_em) IS pausada_em), pausa_segundos INTEGER NOT NULL DEFAULT 0
    CHECK (pausa_segundos >= 0),
    CHECK (iniciada_em < limite_em),
    CHECK ((entregue_em IS NULL) = (entregue_por IS NULL)),
    CHECK ((entregue_em IS NULL) = (nota_centesimos IS NULL)),
    CHECK ((entregue_em IS NULL) = (versao_calculo IS NULL)),
    CHECK ((entregue_em IS NULL) = (acertos IS NULL)),
    CHECK ((entregue_em IS NULL) = (maximo_centesimos IS NULL)),
    CHECK ((entregue_em IS NULL) = (segundos IS NULL))
) STRICT;

-- simulado_resposta: migração 5, 9
CREATE TABLE simulado_resposta (
    sessao        INTEGER NOT NULL REFERENCES simulado_sessao (id),
    questao       TEXT NOT NULL,
    resposta      TEXT CHECK (resposta IN ('A', 'B', 'C', 'D', 'E', 'certo', 'errado')),
    versao        INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    marcada       INTEGER NOT NULL CHECK (marcada IN (0, 1)),
    segundos      INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em), dificuldade TEXT CHECK (dificuldade IN ('facil', 'media', 'dificil')),
    PRIMARY KEY (sessao, questao)
) STRICT, WITHOUT ROWID;

-- questao_imagem: migração 17
CREATE TABLE questao_imagem (
    questao TEXT NOT NULL REFERENCES questao (chave),
    nome    TEXT NOT NULL CHECK (length(nome) BETWEEN 5 AND 70 AND nome NOT GLOB '*[^a-z0-9.-]*'),
    tipo    TEXT NOT NULL CHECK (tipo IN ('png', 'jpeg')),
    largura INTEGER NOT NULL CHECK (largura BETWEEN 1 AND 4096),
    altura  INTEGER NOT NULL CHECK (altura BETWEEN 1 AND 4096),
    bytes   BLOB NOT NULL CHECK (length(bytes) BETWEEN 8 AND 2097152
                                 AND iif(tipo = 'png', substr(bytes, 1, 8) = x'89504E470D0A1A0A',
                                         substr(bytes, 1, 3) = x'FFD8FF')),
    PRIMARY KEY (questao, nome)
) STRICT;

-- texto_base_imagem: migração 17
CREATE TABLE texto_base_imagem (
    texto_base TEXT NOT NULL REFERENCES texto_base (chave),
    nome       TEXT NOT NULL CHECK (length(nome) BETWEEN 5 AND 70
                                    AND nome NOT GLOB '*[^a-z0-9.-]*'),
    tipo       TEXT NOT NULL CHECK (tipo IN ('png', 'jpeg')),
    largura    INTEGER NOT NULL CHECK (largura BETWEEN 1 AND 4096),
    altura     INTEGER NOT NULL CHECK (altura BETWEEN 1 AND 4096),
    bytes      BLOB NOT NULL CHECK (length(bytes) BETWEEN 8 AND 2097152
                                    AND iif(tipo = 'png', substr(bytes, 1, 8) = x'89504E470D0A1A0A',
                                            substr(bytes, 1, 3) = x'FFD8FF')),
    PRIMARY KEY (texto_base, nome)
) STRICT;

-- crono_dia_todos: migração 18
CREATE TABLE crono_dia_todos (
    cargo  TEXT NOT NULL CHECK (cargo GLOB '?*/?*' AND cargo NOT GLOB '*/*/*'
                                AND cargo NOT GLOB '*[^a-z0-9/-]*'),
    data   TEXT NOT NULL CHECK (date(data) IS data),
    plano  INTEGER NOT NULL REFERENCES crono_plano (id),
    titulo TEXT,
    nota   TEXT,
    PRIMARY KEY (cargo, data)
) STRICT, WITHOUT ROWID;

-- crono_bloco_todos: migração 18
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

-- crono_bloco_item_todos: migração 18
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

-- crono_tarefa_todos: migração 18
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

-- crono_bloco_material_todos: migração 18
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

-- crono_bloco_bateria_todos: migração 18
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

-- crono_bloco_origem_todos: migração 18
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

-- crono_bloco_descarte_todos: migração 18
CREATE TABLE crono_bloco_descarte_todos (
    cargo  TEXT NOT NULL,
    data   TEXT NOT NULL CHECK (date(data) IS data),
    bloco  TEXT NOT NULL,
    plano  INTEGER NOT NULL REFERENCES crono_plano (id),
    motivo TEXT NOT NULL,
    PRIMARY KEY (cargo, data, bloco)
) STRICT, WITHOUT ROWID;

-- crono_bloco_feito_todos: migração 18, 39
CREATE TABLE crono_bloco_feito_todos (
    cargo        TEXT NOT NULL,
    data         TEXT NOT NULL,
    bloco        TEXT NOT NULL,
    concluido_em TEXT NOT NULL CHECK (datetime(concluido_em) IS concluido_em), por TEXT NOT NULL DEFAULT 'dono'
    CHECK (por IN ('auto', 'agente', 'dono')), nota TEXT
    CHECK (nota IS NULL OR length(nota) BETWEEN 1 AND 300),
    PRIMARY KEY (cargo, data, bloco)
) STRICT, WITHOUT ROWID;

-- crono_tarefa_feito_todos: migração 18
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

-- crono_bloco_item_feito_todos: migração 18
CREATE TABLE crono_bloco_item_feito_todos (
    cargo    TEXT NOT NULL,
    data     TEXT NOT NULL,
    bloco    TEXT NOT NULL,
    item     TEXT NOT NULL,
    feito_em TEXT NOT NULL CHECK (datetime(feito_em) IS feito_em),
    PRIMARY KEY (cargo, data, bloco, item)
) STRICT, WITHOUT ROWID;

-- sessao_foco_todos: migração 18
CREATE TABLE sessao_foco_todos (
    id         INTEGER PRIMARY KEY,
    cargo      TEXT NOT NULL,
    inicio     TEXT NOT NULL CHECK (datetime(inicio) IS inicio),
    fim        TEXT NOT NULL CHECK (datetime(fim) IS fim),
    segundos   INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 604800),
    bloco_data TEXT CHECK (date(bloco_data) IS bloco_data),
    bloco      TEXT CHECK ((bloco IS NULL) = (bloco_data IS NULL))
) STRICT;

-- bateria_todos: migração 18
CREATE TABLE "bateria_todos" (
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

-- observacao_todos: migração 18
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

-- observacao_etapa_todos: migração 18
CREATE TABLE observacao_etapa_todos (
    lote  INTEGER PRIMARY KEY REFERENCES ia_lote (id),
    cargo TEXT NOT NULL,
    etapa TEXT NOT NULL CHECK (etapa IN ('edital', 'planejamento', 'teoria', 'revisao',
                                         'simulados', 'reta-final'))
) STRICT;

-- mudanca: migração 19
CREATE TABLE mudanca (
    id       INTEGER PRIMARY KEY,
    instante TEXT NOT NULL CHECK (datetime(instante) IS instante),
    ator     TEXT NOT NULL CHECK (ator IN ('dono', 'agente', 'app')),
    cargo    TEXT CHECK (length(cargo) BETWEEN 3 AND 129),
    dominio  TEXT NOT NULL CHECK (dominio IN ('edital', 'cronograma', 'material', 'nota', 'questao',
                                              'bateria', 'simulado', 'observacao', 'configuracao',
                                              'pedido')),
    chave    TEXT NOT NULL CHECK (length(chave) BETWEEN 1 AND 1000),
    acao     TEXT NOT NULL CHECK (length(acao) BETWEEN 1 AND 32 AND acao NOT GLOB '*[^a-z_]*'),
    detalhe  TEXT CHECK (json_valid(detalhe) AND json_type(detalhe) = 'object')
) STRICT;

-- nota_leitura: migração 20
CREATE TABLE nota_leitura (
    nota     TEXT PRIMARY KEY CHECK (length(nota) BETWEEN 1 AND 64),
    primeira TEXT NOT NULL CHECK (datetime(primeira) IS primeira),
    ultima   TEXT NOT NULL CHECK (datetime(ultima) IS ultima),
    CHECK (primeira <= ultima)
) STRICT, WITHOUT ROWID;

-- item_arvore: migração 21
CREATE TABLE item_arvore (
    item    TEXT PRIMARY KEY,
    cargo   TEXT NOT NULL,
    materia TEXT NOT NULL,   -- o ancestral de nível 1 (a própria matéria no nível 1)
    assunto TEXT,            -- o de nível 2 (o próprio item no nível 2); NULL na matéria
    nivel   INTEGER NOT NULL CHECK (nivel BETWEEN 1 AND 9),
    pos     TEXT NOT NULL,   -- as ordens do caminho, "00000.00003.00001": a ordem do edital
    rotulo  TEXT NOT NULL,   -- os nomes do caminho sem a matéria, com " › " (a matéria: o nome)
    topico  INTEGER NOT NULL CHECK (topico IN (0, 1)) -- sem filhos: o marcável
) STRICT, WITHOUT ROWID;

-- item_ancestral: migração 21
CREATE TABLE item_ancestral (
    item      TEXT NOT NULL,
    ancestral TEXT NOT NULL,
    distancia INTEGER NOT NULL CHECK (distancia BETWEEN 0 AND 8),
    PRIMARY KEY (item, ancestral)
) STRICT, WITHOUT ROWID;

-- questao_ancestral: migração 21
CREATE TABLE questao_ancestral (
    ancestral TEXT NOT NULL,
    questao   TEXT NOT NULL,
    PRIMARY KEY (ancestral, questao)
) STRICT, WITHOUT ROWID;

-- questao_versao: migração 5, 21
CREATE TABLE "questao_versao" (
    questao     TEXT NOT NULL REFERENCES questao (chave),
    versao      INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    formato     TEXT NOT NULL CHECK (formato IN ('multipla', 'certo_errado')),
    gabarito    TEXT NOT NULL CHECK (gabarito IN ('A', 'B', 'C', 'D', 'E', 'certo', 'errado')),
    conteudo    TEXT NOT NULL CHECK (json_valid(conteudo)),
    motivo      TEXT,
    autor       TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote        INTEGER REFERENCES ia_lote (id),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    PRIMARY KEY (questao, versao)
) STRICT;

-- crono_dia_versao_todos: migração 18, 21
CREATE TABLE crono_dia_versao_todos (
    cargo           TEXT NOT NULL,
    data            TEXT NOT NULL CHECK (date(data) IS data),
    substituida_por INTEGER NOT NULL REFERENCES crono_plano (id),
    plano           INTEGER NOT NULL REFERENCES crono_plano (id),
    conteudo        TEXT NOT NULL CHECK (json_valid(conteudo)),
    PRIMARY KEY (cargo, data, substituida_por)
) STRICT;

-- resumo_questao: migração 26
CREATE TABLE resumo_questao (
    questao        TEXT PRIMARY KEY,
    tentativas     INTEGER NOT NULL CHECK (tentativas >= 1),
    acertos        INTEGER NOT NULL CHECK (acertos BETWEEN 0 AND tentativas),
    ultima_em      TEXT NOT NULL,     -- a mais recente: max(respondida_em)
    ultimo_numero  INTEGER NOT NULL,  -- o maior número
    ultima_certa   INTEGER NOT NULL CHECK (ultima_certa IN (0, 1)), -- a de maior número
    primeira_certa INTEGER CHECK (primeira_certa IN (0, 1)),        -- a de número 1 (NULL: sem ela)
    primeira_em    TEXT,
    CHECK ((primeira_certa IS NULL) = (primeira_em IS NULL))
) STRICT, WITHOUT ROWID;

-- resumo_item: migração 26
CREATE TABLE resumo_item (
    item             TEXT NOT NULL,
    origem           TEXT NOT NULL,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    feitas           INTEGER NOT NULL CHECK (feitas >= 0),     -- com alguma tentativa
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),  -- com a tentativa de número 1
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    tentativas       INTEGER NOT NULL CHECK (tentativas >= 0),
    acertos          INTEGER NOT NULL CHECK (acertos >= 0),
    ultima_em        TEXT,
    PRIMARY KEY (item, origem)
) STRICT, WITHOUT ROWID;

-- resumo_principal: migração 26
CREATE TABLE resumo_principal (
    item             TEXT NOT NULL,
    origem           TEXT NOT NULL,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    feitas           INTEGER NOT NULL CHECK (feitas >= 0),
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    erradas          INTEGER NOT NULL CHECK (erradas >= 0),    -- a de maior número errada
    PRIMARY KEY (item, origem)
) STRICT, WITHOUT ROWID;

-- resumo_cargo: migração 26
CREATE TABLE resumo_cargo (
    cargo            TEXT PRIMARY KEY,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    feitas           INTEGER NOT NULL CHECK (feitas >= 0),     -- com a tentativa de número 1
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    respostas        INTEGER NOT NULL CHECK (respostas >= 0)
) STRICT, WITHOUT ROWID;

-- resumo_bateria: migração 26
CREATE TABLE resumo_bateria (
    bateria     TEXT PRIMARY KEY,
    questoes    INTEGER NOT NULL CHECK (questoes >= 1),
    feitas      INTEGER NOT NULL CHECK (feitas BETWEEN 0 AND questoes),
    certas      INTEGER NOT NULL CHECK (certas BETWEEN 0 AND feitas),
    segundos    INTEGER NOT NULL CHECK (segundos >= 0),
    primeira_em TEXT,
    ultima_em   TEXT
) STRICT, WITHOUT ROWID;

-- resumo_dia: migração 26
CREATE TABLE resumo_dia (
    cargo             TEXT NOT NULL,
    dia               TEXT NOT NULL,
    respostas         INTEGER NOT NULL CHECK (respostas >= 0),          -- todas as tentativas
    treinos           INTEGER NOT NULL CHECK (treinos BETWEEN 0 AND respostas),
    segundos_treino   INTEGER NOT NULL CHECK (segundos_treino >= 0),    -- até 10 min cada
    materiais         INTEGER NOT NULL CHECK (materiais >= 0),          -- com duração
    segundos_material INTEGER NOT NULL CHECK (segundos_material >= 0),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

-- resumo_semana: migração 26
CREATE TABLE resumo_semana (
    materia          TEXT NOT NULL,
    semana           TEXT NOT NULL,
    todas            INTEGER NOT NULL CHECK (todas >= 0),
    todas_certas     INTEGER NOT NULL CHECK (todas_certas >= 0),
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    simulados        INTEGER NOT NULL CHECK (simulados >= 0),
    simulados_certas INTEGER NOT NULL CHECK (simulados_certas >= 0),
    PRIMARY KEY (materia, semana)
) STRICT, WITHOUT ROWID;

-- resumo_virada: migração 26
CREATE TABLE resumo_virada (
    vira_as TEXT NOT NULL
) STRICT;

-- nota_cobertura: migração 26
CREATE TABLE nota_cobertura (
    item    TEXT NOT NULL,
    nota    TEXT NOT NULL,
    propria INTEGER NOT NULL CHECK (propria IN (0, 1)),
    PRIMARY KEY (item, nota)
) STRICT, WITHOUT ROWID;

-- resumo_nota: migração 26
CREATE TABLE resumo_nota (
    nota        TEXT PRIMARY KEY,
    revisoes    INTEGER NOT NULL CHECK (revisoes >= 1),
    primeira_em TEXT NOT NULL,
    ultima_em   TEXT NOT NULL,
    versao      INTEGER NOT NULL
) STRICT, WITHOUT ROWID;

-- resumo_questao_tempo: migração 27
CREATE TABLE resumo_questao_tempo (
    questao  TEXT PRIMARY KEY,
    segundos INTEGER NOT NULL CHECK (segundos >= 0)
) STRICT, WITHOUT ROWID;

-- resumo_item_resposta: migração 27
CREATE TABLE resumo_item_resposta (
    item           TEXT PRIMARY KEY,
    feitas         INTEGER NOT NULL CHECK (feitas >= 0),
    ultimas_certas INTEGER NOT NULL CHECK (ultimas_certas >= 0),
    segundos       INTEGER NOT NULL CHECK (segundos >= 0)
) STRICT, WITHOUT ROWID;

-- resumo_resposta: migração 27
CREATE TABLE resumo_resposta (
    cargo            TEXT NOT NULL,
    semana           TEXT NOT NULL,
    questoes         INTEGER NOT NULL CHECK (questoes >= 0),
    respostas        INTEGER NOT NULL CHECK (respostas >= 0),
    certas           INTEGER NOT NULL CHECK (certas >= 0),
    primeiras        INTEGER NOT NULL CHECK (primeiras >= 0),
    primeiras_certas INTEGER NOT NULL CHECK (primeiras_certas >= 0),
    ultimas_certas   INTEGER NOT NULL CHECK (ultimas_certas >= 0),
    segundos         INTEGER NOT NULL CHECK (segundos >= 0),
    PRIMARY KEY (cargo, semana)
) STRICT, WITHOUT ROWID;

-- nota: migração 4, 21, 29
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

-- resumo_material_item: migração 30
CREATE TABLE resumo_material_item (
    item               TEXT NOT NULL,
    tipo               TEXT NOT NULL,
    materiais          INTEGER NOT NULL CHECK (materiais >= 0),
    estudados          INTEGER NOT NULL CHECK (estudados BETWEEN 0 AND materiais),
    segundos           INTEGER NOT NULL CHECK (segundos >= 0),
    segundos_estudados INTEGER NOT NULL CHECK (segundos_estudados BETWEEN 0 AND segundos),
    sem_duracao        INTEGER NOT NULL CHECK (sem_duracao BETWEEN 0 AND materiais),
    PRIMARY KEY (item, tipo)
) STRICT, WITHOUT ROWID;

-- resumo_plano_dia: migração 31
CREATE TABLE resumo_plano_dia (
    cargo TEXT NOT NULL,
    dia TEXT NOT NULL,
    blocos INTEGER NOT NULL CHECK (blocos > 0),
    feitos INTEGER NOT NULL CHECK (feitos BETWEEN 0 AND blocos),
    minutos INTEGER NOT NULL CHECK (minutos >= 0),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

-- resumo_revisao_item: migração 31
CREATE TABLE resumo_revisao_item (
    item TEXT PRIMARY KEY,
    notas INTEGER NOT NULL CHECK (notas >= 0),
    proprias INTEGER NOT NULL CHECK (proprias BETWEEN 0 AND notas),
    revisoes INTEGER NOT NULL CHECK (revisoes >= 0),
    notas_revisadas INTEGER NOT NULL CHECK (notas_revisadas >= 0),
    primeira_revisao TEXT,
    ultima_revisao TEXT
) STRICT, WITHOUT ROWID;

-- resumo_plano_bateria_dia: migração 31
CREATE TABLE resumo_plano_bateria_dia (
    cargo TEXT NOT NULL,
    dia TEXT NOT NULL,
    questoes INTEGER NOT NULL CHECK (questoes >= 0),
    feitas INTEGER NOT NULL CHECK (feitas BETWEEN 0 AND questoes),
    certas INTEGER NOT NULL CHECK (certas BETWEEN 0 AND feitas),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

-- resumo_simulado_dia: migração 31
CREATE TABLE resumo_simulado_dia (
    cargo TEXT NOT NULL,
    dia TEXT NOT NULL,
    sessoes INTEGER NOT NULL CHECK (sessoes >= 0),
    segundos INTEGER NOT NULL CHECK (segundos >= 0),
    PRIMARY KEY (cargo, dia)
) STRICT, WITHOUT ROWID;

-- resumo_nota_lista: migração 32
CREATE TABLE resumo_nota_lista (
    nota TEXT PRIMARY KEY REFERENCES nota(chave) ON DELETE CASCADE ON UPDATE CASCADE,
    principal TEXT,
    itens INTEGER NOT NULL CHECK (itens >= 0),
    imagens INTEGER NOT NULL CHECK (imagens >= 0)
) STRICT, WITHOUT ROWID;

-- notificacao: migração 33
CREATE TABLE notificacao (
    id INTEGER PRIMARY KEY,
    versao INTEGER NOT NULL CHECK (versao >= 1),
    chave TEXT CHECK (length(chave) BETWEEN 1 AND 64 AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo TEXT NOT NULL CHECK (tipo IN ('sucesso', 'info', 'alerta', 'erro', 'processamento')),
    titulo TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 80),
    texto TEXT NOT NULL CHECK (length(texto) <= 240),
    contexto TEXT NOT NULL CHECK (length(contexto) <= 100),
    acao_rotulo TEXT NOT NULL CHECK (length(acao_rotulo) <= 32),
    acao_tela TEXT NOT NULL CHECK (acao_tela IN ('', 'cronograma', 'edital', 'notas', 'questoes',
                                              'materiais', 'simulados', 'evolucao', 'configuracoes')),
    acao_alvo TEXT NOT NULL CHECK (length(acao_alvo) <= 1000),
    acao_etapa TEXT NOT NULL CHECK (acao_etapa IN ('', 'cartao', 'resultado', 'correcao')),
    duracao INTEGER NOT NULL CHECK (duracao BETWEEN 0 AND 3600),
    progresso INTEGER NOT NULL CHECK (progresso BETWEEN -1 AND 100),
    estimativa INTEGER NOT NULL CHECK (estimativa BETWEEN 0 AND 86400),
    estado TEXT NOT NULL CHECK (estado IN ('ativa', 'dispensada', 'expirada', 'acionada', 'fechada', 'perdida')),
    cargo TEXT CHECK (length(cargo) BETWEEN 3 AND 129),
    ator TEXT NOT NULL CHECK (ator IN ('agente', 'app', 'dono')),
    criada_em TEXT NOT NULL CHECK (datetime(criada_em) IS criada_em),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em),
    encerrada_em TEXT CHECK (datetime(encerrada_em) IS encerrada_em),
    CHECK (criada_em <= atualizada_em),
    CHECK ((estado = 'ativa') = (encerrada_em IS NULL)),
    CHECK (encerrada_em IS NULL OR (encerrada_em = atualizada_em)),
    CHECK ((acao_rotulo = '') = (acao_tela = '')),
    CHECK (acao_tela <> '' OR (acao_alvo = '' AND acao_etapa = '')),
    CHECK (acao_etapa = '' OR (acao_tela = 'simulados' AND acao_alvo <> ''))
) STRICT;

-- pedido: migração 20, 34
CREATE TABLE pedido (
    id            INTEGER PRIMARY KEY,
    tipo          TEXT NOT NULL CHECK (tipo IN ('analise_edital', 'plano_pre_edital')),
    estado        TEXT NOT NULL CHECK (estado IN ('recebido', 'em_andamento', 'concluido', 'erro',
                                                  'cancelado')),
    arquivo       TEXT,
    sha256        TEXT CHECK (length(sha256) = 64 AND sha256 NOT GLOB '*[^0-9a-f]*'),
    nome_original TEXT CHECK (length(nome_original) BETWEEN 1 AND 255),
    parametros    TEXT NOT NULL CHECK (json_valid(parametros) AND json_type(parametros) = 'object'),
    mensagem      TEXT CHECK (length(mensagem) BETWEEN 1 AND 2000),
    cargo         TEXT CHECK (length(cargo) BETWEEN 3 AND 129),
    criado_em     TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    atualizado_em TEXT NOT NULL CHECK (datetime(atualizado_em) IS atualizado_em),
    CHECK (criado_em <= atualizado_em),
    -- O PDF fica sempre no mesmo lugar, pelo conteúdo (nada de caminho de fora); sem PDF, os três
    -- nulos (só no pré-edital).
    CHECK ((arquivo IS NULL) = (sha256 IS NULL) AND (arquivo IS NULL) = (nome_original IS NULL)),
    CHECK (arquivo IS NULL OR arquivo = 'arquivos/editais/' || sha256 || '.pdf'),
    CHECK (tipo <> 'analise_edital' OR arquivo IS NOT NULL),
    CHECK ((estado = 'concluido') = (cargo IS NOT NULL)),
    CHECK (estado <> 'erro' OR mensagem IS NOT NULL)
) STRICT;

-- cargo_ficha: migração 34
CREATE TABLE cargo_ficha (
    cargo         TEXT PRIMARY KEY CHECK (length(cargo) BETWEEN 3 AND 129),
    ficha         TEXT NOT NULL CHECK (json_valid(ficha) AND json_type(ficha) = 'object'),
    autor         TEXT NOT NULL CHECK (length(autor) BETWEEN 1 AND 64),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em)
) STRICT, WITHOUT ROWID;

-- agente_ia: migração 35, 48
CREATE TABLE agente_ia (
    id             INTEGER PRIMARY KEY CHECK (id = 1),
    tipo           TEXT NOT NULL CHECK (tipo IN ('claude', 'codex', 'gemini')),
    comando        TEXT NOT NULL CHECK (length(comando) BETWEEN 1 AND 1000),
    versao         TEXT NOT NULL CHECK (length(versao) <= 100),
    modelos        TEXT NOT NULL CHECK (json_valid(modelos) AND json_type(modelos) = 'array'),
    esforcos       TEXT NOT NULL CHECK (json_valid(esforcos) AND json_type(esforcos) = 'array'),
    modelo         TEXT NOT NULL CHECK (length(modelo) <= 100),  -- '' = o padrão da CLI
    esforco        TEXT NOT NULL CHECK (length(esforco) <= 40),  -- '' = o padrão da CLI
    registrado_em  TEXT NOT NULL CHECK (datetime(registrado_em) IS registrado_em),
    teste_em       TEXT CHECK (teste_em IS NULL OR datetime(teste_em) IS teste_em),
    teste_ok       INTEGER CHECK (teste_ok IN (0, 1)),
    teste_mensagem TEXT CHECK (length(teste_mensagem) <= 2000),
    uso_em         TEXT CHECK (uso_em IS NULL OR datetime(uso_em) IS uso_em),
    uso_nota       TEXT CHECK (length(uso_nota) <= 300), perfil TEXT NOT NULL DEFAULT 'completo'
    CHECK (perfil IN ('restrito', 'completo')),
    CHECK ((teste_em IS NULL) = (teste_ok IS NULL))
) STRICT;

-- agente_ia_janela: migração 35
CREATE TABLE agente_ia_janela (
    ordem    INTEGER PRIMARY KEY CHECK (ordem BETWEEN 0 AND 7),
    nome     TEXT NOT NULL CHECK (length(nome) BETWEEN 1 AND 60),
    usado    REAL NOT NULL CHECK (usado BETWEEN 0 AND 100),
    volta_em TEXT CHECK (volta_em IS NULL OR datetime(volta_em) IS volta_em),
    minutos  INTEGER NOT NULL CHECK (minutos >= 0)
) STRICT;

-- assistente_conversa: migração 35, 44
CREATE TABLE assistente_conversa (
    id            INTEGER PRIMARY KEY,
    tipo          TEXT NOT NULL CHECK (tipo IN ('claude', 'codex', 'gemini')),
    sessao        TEXT CHECK (sessao IS NULL OR length(sessao) BETWEEN 1 AND 200),
    criada_em     TEXT NOT NULL CHECK (datetime(criada_em) IS criada_em),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em), cargo TEXT
    CHECK (cargo IS NULL OR (cargo GLOB '?*/?*' AND cargo NOT GLOB '*/*/*'
                             AND cargo NOT GLOB '*[^a-z0-9/-]*')),
    CHECK (criada_em <= atualizada_em)
) STRICT;

-- assistente_turno: migração 35
CREATE TABLE assistente_turno (
    id           INTEGER PRIMARY KEY,
    conversa     INTEGER NOT NULL REFERENCES assistente_conversa (id),
    origem       TEXT NOT NULL CHECK (origem IN ('chat', 'sugestao', 'terminal')),
    pedido       TEXT NOT NULL CHECK (length(pedido) BETWEEN 1 AND 20000),
    contexto     TEXT NOT NULL CHECK (length(contexto) <= 2000),
    estado       TEXT NOT NULL CHECK (estado IN ('fila', 'rodando', 'concluido', 'erro', 'cancelado')),
    pid          INTEGER CHECK (pid IS NULL OR pid > 0),
    modelo       TEXT NOT NULL CHECK (length(modelo) <= 100),
    esforco      TEXT NOT NULL CHECK (length(esforco) <= 40),
    resposta     TEXT CHECK (length(resposta) <= 200000),
    erro         TEXT CHECK (length(erro) BETWEEN 1 AND 4000),
    criado_em    TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    iniciado_em  TEXT CHECK (iniciado_em IS NULL OR datetime(iniciado_em) IS iniciado_em),
    terminado_em TEXT CHECK (terminado_em IS NULL OR datetime(terminado_em) IS terminado_em),
    CHECK ((estado = 'erro') = (erro IS NOT NULL)),
    CHECK ((estado IN ('concluido', 'erro', 'cancelado')) = (terminado_em IS NOT NULL))
) STRICT;

-- assistente_evento: migração 35
CREATE TABLE assistente_evento (
    id        INTEGER PRIMARY KEY,
    turno     INTEGER NOT NULL REFERENCES assistente_turno (id),
    tipo      TEXT NOT NULL CHECK (tipo IN ('texto', 'ferramenta', 'erro', 'aviso')),
    texto     TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 100000),
    criado_em TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em)
) STRICT;

-- discursiva: migração 36
CREATE TABLE discursiva (
    chave        TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                         AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo         TEXT NOT NULL CHECK (tipo IN ('curta', 'discursiva', 'redacao', 'peca')),
    titulo       TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 120),
    tema         TEXT CHECK (length(tema) BETWEEN 1 AND 300),
    enunciado    TEXT NOT NULL CHECK (length(enunciado) BETWEEN 1 AND 20000),
    texto_base   TEXT REFERENCES texto_base (chave),
    -- A curta: as respostas aceitas (lista JSON de textos), que o app confere na hora.
    respostas    TEXT CHECK (respostas IS NULL
                             OR (json_valid(respostas) AND json_type(respostas) = 'array')),
    padrao       TEXT CHECK (length(padrao) BETWEEN 1 AND 20000),
    linhas_min   INTEGER CHECK (linhas_min BETWEEN 1 AND 300),
    linhas_max   INTEGER CHECK (linhas_max BETWEEN 1 AND 300),
    tempo_min    INTEGER CHECK (tempo_min BETWEEN 1 AND 600),
    dificuldade  TEXT NOT NULL REFERENCES questao_dificuldade (chave),
    origem       TEXT NOT NULL REFERENCES questao_origem (chave),
    banca        TEXT CHECK (length(banca) BETWEEN 1 AND 80),
    ano          INTEGER CHECK (ano BETWEEN 1950 AND 2100),
    orgao        TEXT CHECK (length(orgao) BETWEEN 1 AND 120),
    cargo        TEXT CHECK (length(cargo) BETWEEN 1 AND 120),
    prova        TEXT CHECK (length(prova) BETWEEN 1 AND 120),
    numero       INTEGER CHECK (numero BETWEEN 1 AND 1000),
    fonte        TEXT CHECK (length(fonte) BETWEEN 1 AND 300),
    estado       TEXT NOT NULL CHECK (estado IN ('candidata', 'validada', 'suspensa', 'anulada')),
    validacao    TEXT CHECK (length(validacao) BETWEEN 1 AND 300),
    validada_em  TEXT CHECK (date(validada_em) IS validada_em),
    versao       INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'gemini', 'dono')),
    lote         TEXT CHECK (length(lote) BETWEEN 1 AND 64 AND lote NOT GLOB '*[^a-z0-9-]*'),
    criado_em    TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em),
    alterado_em  TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em),
    excluido_em  TEXT CHECK (datetime(excluido_em) IS excluido_em),
    CHECK ((tipo = 'curta') = (respostas IS NOT NULL)),
    CHECK (tipo = 'curta' OR linhas_max IS NOT NULL),
    CHECK (tipo <> 'curta' OR (linhas_min IS NULL AND linhas_max IS NULL)),
    CHECK (linhas_min IS NULL OR linhas_max IS NULL OR linhas_min <= linhas_max),
    CHECK (origem <> 'real' OR (banca IS NOT NULL AND ano IS NOT NULL AND orgao IS NOT NULL)),
    CHECK (origem <> 'gerada' OR (banca IS NULL AND ano IS NULL AND orgao IS NULL
                                  AND cargo IS NULL AND prova IS NULL AND numero IS NULL
                                  AND fonte IS NULL)),
    CHECK (origem <> 'adaptada' OR fonte IS NOT NULL),
    CHECK (estado <> 'validada' OR (validacao IS NOT NULL AND validada_em IS NOT NULL)),
    CHECK (criado_em <= alterado_em),
    CHECK (lote IS NOT NULL OR autor = 'dono')
) STRICT;

-- discursiva_criterio: migração 36
CREATE TABLE discursiva_criterio (
    discursiva TEXT NOT NULL REFERENCES discursiva (chave),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 12),
    nome       TEXT NOT NULL CHECK (length(nome) BETWEEN 1 AND 80),
    pontos     INTEGER NOT NULL CHECK (pontos BETWEEN 1 AND 100000),
    descricao  TEXT CHECK (length(descricao) BETWEEN 1 AND 600),
    PRIMARY KEY (discursiva, ordem)
) STRICT, WITHOUT ROWID;

-- discursiva_item: migração 36
CREATE TABLE discursiva_item (
    discursiva TEXT NOT NULL REFERENCES discursiva (chave),
    item       TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 7),
    principal  INTEGER NOT NULL CHECK (principal IN (0, 1)),
    PRIMARY KEY (discursiva, item)
) STRICT, WITHOUT ROWID;

-- discursiva_resposta: migração 36, 38, 40, 41, 42
CREATE TABLE discursiva_resposta (
    id         INTEGER PRIMARY KEY,
    discursiva TEXT NOT NULL REFERENCES discursiva (chave),
    versao     INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    numero     INTEGER NOT NULL CHECK (numero >= 1),
    texto      TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 40000),
    linhas     TEXT NOT NULL CHECK (json_valid(linhas) AND json_type(linhas) = 'array'),
    segundos   INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    conferida  TEXT CHECK (conferida IN ('certa', 'errada')),
    enviada_em TEXT NOT NULL CHECK (datetime(enviada_em) IS enviada_em), formatacao TEXT
    CHECK (formatacao IS NULL OR (json_valid(formatacao) AND length(formatacao) <= 400000)), ajustada_em TEXT
    CHECK (datetime(ajustada_em) IS ajustada_em), percebida TEXT
    CHECK (percebida IN ('facil', 'media', 'dificil')), sessao INTEGER REFERENCES simulado_sessao (id),
    UNIQUE (discursiva, numero)
) STRICT;

-- discursiva_correcao: migração 36
CREATE TABLE discursiva_correcao (
    resposta     INTEGER PRIMARY KEY REFERENCES discursiva_resposta (id),
    veredito     TEXT CHECK (veredito IN ('certa', 'parcial', 'errada')),
    nota         INTEGER CHECK (nota BETWEEN 0 AND 100000),
    nota_max     INTEGER CHECK (nota_max BETWEEN 1 AND 100000),
    resumo       TEXT CHECK (length(resumo) BETWEEN 1 AND 300),
    documento    TEXT NOT NULL CHECK (length(documento) BETWEEN 1 AND 60000),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'gemini')),
    corrigida_em TEXT NOT NULL CHECK (datetime(corrigida_em) IS corrigida_em),
    CHECK ((nota IS NULL) = (nota_max IS NULL)),
    CHECK (nota IS NULL OR nota <= nota_max)
) STRICT;

-- discursiva_correcao_criterio: migração 36
CREATE TABLE discursiva_correcao_criterio (
    resposta   INTEGER NOT NULL REFERENCES discursiva_correcao (resposta),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 12),
    nome       TEXT NOT NULL CHECK (length(nome) BETWEEN 1 AND 80),
    nota       INTEGER NOT NULL CHECK (nota BETWEEN 0 AND 100000),
    nota_max   INTEGER NOT NULL CHECK (nota_max BETWEEN 1 AND 100000),
    comentario TEXT CHECK (length(comentario) BETWEEN 1 AND 1000),
    PRIMARY KEY (resposta, ordem),
    CHECK (nota <= nota_max)
) STRICT, WITHOUT ROWID;

-- discursiva_apontamento: migração 36
CREATE TABLE discursiva_apontamento (
    resposta   INTEGER NOT NULL REFERENCES discursiva_correcao (resposta),
    numero     INTEGER NOT NULL CHECK (numero BETWEEN 1 AND 60),
    tipo       TEXT NOT NULL CHECK (tipo IN ('erro', 'atencao', 'acerto', 'sugestao')),
    trecho     TEXT NOT NULL CHECK (length(trecho) BETWEEN 1 AND 1000),
    inicio     INTEGER NOT NULL CHECK (inicio >= 0),
    fim        INTEGER NOT NULL CHECK (fim > inicio),
    categoria  TEXT CHECK (length(categoria) BETWEEN 1 AND 40),
    titulo     TEXT NOT NULL CHECK (length(titulo) BETWEEN 1 AND 100),
    comentario TEXT CHECK (length(comentario) BETWEEN 1 AND 4000),
    sugestao   TEXT CHECK (length(sugestao) BETWEEN 1 AND 1000),
    PRIMARY KEY (resposta, numero)
) STRICT, WITHOUT ROWID;

-- crono_bloco_discursiva_todos: migração 38
CREATE TABLE crono_bloco_discursiva_todos (
    cargo      TEXT NOT NULL,
    data       TEXT NOT NULL,
    bloco      TEXT NOT NULL,
    discursiva TEXT NOT NULL CHECK (length(discursiva) BETWEEN 1 AND 64
                                    AND discursiva NOT GLOB '*[^a-z0-9-]*'),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 5),
    PRIMARY KEY (cargo, data, bloco, discursiva),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

-- crono_bloco_andamento_todos: migração 39, 50
CREATE TABLE crono_bloco_andamento_todos (
    cargo      TEXT NOT NULL,
    data       TEXT NOT NULL,
    bloco      TEXT NOT NULL,
    itens      INTEGER NOT NULL CHECK (itens >= 0),
    feitos     INTEGER NOT NULL CHECK (feitos BETWEEN 0 AND itens),
    aguardando INTEGER NOT NULL CHECK (aguardando BETWEEN 0 AND itens - feitos),
    ultimo_em  TEXT CHECK (ultimo_em IS NULL OR datetime(ultimo_em) IS ultimo_em), agente INTEGER NOT NULL DEFAULT 0
    CHECK (agente BETWEEN 0 AND itens - feitos - aguardando),
    PRIMARY KEY (cargo, data, bloco),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE ON UPDATE CASCADE
) STRICT, WITHOUT ROWID;

-- crono_bloco_sujo: migração 39
CREATE TABLE crono_bloco_sujo (
    cargo TEXT NOT NULL,
    data  TEXT NOT NULL,
    bloco TEXT NOT NULL
) STRICT;

-- discursiva_marcada: migração 41
CREATE TABLE discursiva_marcada (
    discursiva TEXT PRIMARY KEY REFERENCES discursiva (chave),
    marcada_em TEXT NOT NULL CHECK (datetime(marcada_em) IS marcada_em)
) STRICT, WITHOUT ROWID;

-- bateria_discursiva: migração 42
CREATE TABLE bateria_discursiva (
    bateria          TEXT NOT NULL REFERENCES bateria_todos (chave),
    discursiva       TEXT NOT NULL REFERENCES discursiva (chave),
    ordem            INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 10),
    valor_centesimos INTEGER NOT NULL CHECK (valor_centesimos BETWEEN 1 AND 100000),
    PRIMARY KEY (bateria, discursiva),
    UNIQUE (bateria, ordem)
) STRICT, WITHOUT ROWID;

-- simulado_discursiva: migração 42
CREATE TABLE simulado_discursiva (
    simulado         TEXT NOT NULL REFERENCES simulado_todos (chave),
    discursiva       TEXT NOT NULL REFERENCES discursiva (chave),
    ordem            INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 10),
    valor_centesimos INTEGER NOT NULL CHECK (valor_centesimos BETWEEN 1 AND 100000),
    PRIMARY KEY (simulado, discursiva),
    UNIQUE (simulado, ordem)
) STRICT, WITHOUT ROWID;

-- simulado_rascunho: migração 43
CREATE TABLE simulado_rascunho (
    sessao        INTEGER NOT NULL REFERENCES simulado_sessao (id),
    discursiva    TEXT NOT NULL REFERENCES discursiva (chave),
    texto         TEXT NOT NULL CHECK (length(texto) <= 40000),
    formatacao    TEXT CHECK (formatacao IS NULL OR json_valid(formatacao)),
    linhas        TEXT NOT NULL CHECK (json_valid(linhas) AND json_type(linhas) = 'array'),
    segundos      INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em),
    PRIMARY KEY (sessao, discursiva)
) STRICT, WITHOUT ROWID;

-- discursiva_rascunho: migração 47
CREATE TABLE discursiva_rascunho (
    discursiva  TEXT PRIMARY KEY REFERENCES discursiva (chave),
    texto       TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 40000),
    formatacao  TEXT CHECK (formatacao IS NULL OR (json_valid(formatacao)
                                                   AND length(formatacao) <= 400000)),
    segundos    INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    alterado_em TEXT NOT NULL CHECK (datetime(alterado_em) IS alterado_em)
) STRICT, WITHOUT ROWID;

-- personalizacao_catalogo: migração 49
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

-- personalizacao: migração 49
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

-- ---- As linhas de partida (os catálogos) --------------------------------------

-- crono_tipo: 8 linhas
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('correcao', 6, 'Correção', 'clipboard-check', 'Correção e análise dos erros de um simulado ou de uma bateria.');
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('discursiva', 7, 'Discursiva', 'pen-nib', 'Escrita: respostas discursivas, redação ou peça, que o agente corrige depois.');
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('leitura', 2, 'Leitura', 'scroll', 'Texto de referência lido na íntegra: lei seca, edital, material oficial, notícias.');
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('outro', 8, 'Outro', 'thumbtack', 'O que não cabe nos outros: organizar material, planejar, conferir o edital.');
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('questoes', 3, 'Questões', 'list-check', 'Bateria de questões de um ou mais assuntos, fora de simulado.');
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('revisao', 4, 'Revisão', 'arrows-rotate', 'Volta a conteúdo já visto: revisão espaçada, resumo, refazer erros.');
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('simulado', 5, 'Simulado', 'clipboard-list', 'Prova inteira ou parcial, com tempo e sem consulta.');
INSERT INTO "crono_tipo" (chave, ordem, nome, icone, descricao) VALUES ('teoria', 1, 'Teoria', 'book-bookmark', 'Conteúdo novo: aula, livro, resumo. O primeiro contato com o assunto.');

-- crono_unidade: 5 linhas
INSERT INTO "crono_unidade" (chave, singular, plural) VALUES ('artigos', 'artigo', 'artigos');
INSERT INTO "crono_unidade" (chave, singular, plural) VALUES ('aulas', 'aula', 'aulas');
INSERT INTO "crono_unidade" (chave, singular, plural) VALUES ('cartoes', 'cartão', 'cartões');
INSERT INTO "crono_unidade" (chave, singular, plural) VALUES ('paginas', 'página', 'páginas');
INSERT INTO "crono_unidade" (chave, singular, plural) VALUES ('questoes', 'questão', 'questões');

-- material_tipo: 4 linhas
INSERT INTO "material_tipo" (chave, ordem, nome, icone, singular, plural, descricao) VALUES ('legislacao', 3, 'Legislação', 'scale-balanced', 'lei', 'leis', 'Texto de norma: lei, decreto, resolução, súmula, regimento, no site oficial ou em PDF.');
INSERT INTO "material_tipo" (chave, ordem, nome, icone, singular, plural, descricao) VALUES ('outro', 4, 'Outro', 'paperclip', 'outro', 'outros', 'O que não cabe nos outros: página na web, planilha, mapa mental, áudio, site interativo.');
INSERT INTO "material_tipo" (chave, ordem, nome, icone, singular, plural, descricao) VALUES ('pdf', 2, 'PDF', 'file-pdf', 'PDF', 'PDFs', 'Documento em PDF: apostila, manual, lei, prova anterior.');
INSERT INTO "material_tipo" (chave, ordem, nome, icone, singular, plural, descricao) VALUES ('video', 1, 'Vídeo', 'circle-play', 'vídeo', 'vídeos', 'Aula ou explicação em vídeo: um vídeo ou uma lista do YouTube, ou um arquivo de vídeo.');

-- nota_tipo: 7 linhas
INSERT INTO "nota_tipo" (chave, ordem, nome, icone, descricao) VALUES ('base', 1, 'Nota-base', 'book-open', 'Consolidação dos conceitos de um tópico depois do primeiro estudo.');
INSERT INTO "nota_tipo" (chave, ordem, nome, icone, descricao) VALUES ('comparacao', 4, 'Comparação', 'right-left', 'Diferenças entre conceitos que costumam ser confundidos.');
INSERT INTO "nota_tipo" (chave, ordem, nome, icone, descricao) VALUES ('dificuldade', 3, 'Nota de dificuldade', 'triangle-exclamation', 'Reforço de um erro ou de uma dúvida que se repete nas questões do dono.');
INSERT INTO "nota_tipo" (chave, ordem, nome, icone, descricao) VALUES ('legislacao', 5, 'Legislação', 'gavel', 'Regras, exceções e alterações de uma norma, com os artigos.');
INSERT INTO "nota_tipo" (chave, ordem, nome, icone, descricao) VALUES ('resumo', 2, 'Resumo de revisão', 'list-check', 'Recuperação objetiva dos conceitos essenciais, para revisar.');
INSERT INTO "nota_tipo" (chave, ordem, nome, icone, descricao) VALUES ('simulado', 6, 'Nota de simulado', 'clipboard-check', 'Correção comentada e síntese das dificuldades de um simulado.');
INSERT INTO "nota_tipo" (chave, ordem, nome, icone, descricao) VALUES ('vespera', 7, 'Revisão de véspera', 'hourglass-end', 'Síntese curta e prioritária para os últimos dias; não substitui a revisão regular.');

-- questao_origem: 4 linhas
INSERT INTO "questao_origem" (chave, ordem, nome, descricao) VALUES ('adaptada', 2, 'Adaptada', 'Derivada de uma questão real ou de um texto, com a alteração identificada em fonte; sem alegar originalidade oficial.');
INSERT INTO "questao_origem" (chave, ordem, nome, descricao) VALUES ('gerada', 3, 'Gerada por IA', 'Escrita por um agente: nunca leva banca, ano, órgão, cargo, prova nem número, para não passar por prova real.');
INSERT INTO "questao_origem" (chave, ordem, nome, descricao) VALUES ('real', 1, 'Prova real', 'Questão de uma prova oficial: banca, ano e órgão são obrigatórios; cargo, prova e número quando conhecidos.');
INSERT INTO "questao_origem" (chave, ordem, nome, descricao) VALUES ('usuario', 4, 'Do dono', 'Trazida pelo dono, com a proveniência que ele definiu; não se presume correta.');

-- questao_dificuldade: 3 linhas
INSERT INTO "questao_dificuldade" (chave, ordem, nome) VALUES ('dificil', 3, 'Difícil');
INSERT INTO "questao_dificuldade" (chave, ordem, nome) VALUES ('facil', 1, 'Fácil');
INSERT INTO "questao_dificuldade" (chave, ordem, nome) VALUES ('media', 2, 'Média');

-- resumo_virada: 1 linha
INSERT INTO "resumo_virada" (rowid, vira_as) VALUES (1, '00:00');

-- personalizacao_catalogo: 7 linhas
INSERT INTO "personalizacao_catalogo" (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao) VALUES ('aparencia.materia.cor', 'aparencia', 'escolha', NULL, NULL, '["rosa", "azul", "ambar", "violeta", "coral", "ciano"]', NULL, 'materia', 'edital', '', 'A cor de uma matéria, da paleta das matérias: o ladrilho do Edital, de Notas e de Materiais, a lombada do bloco no Cronograma e as séries dos gráficos. Sem ajuste, a cor pela ordem da matéria na prova, desviando das escolhidas (a ordem muda quando o edital é remontado; a escolha fica).');
INSERT INTO "personalizacao_catalogo" (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao) VALUES ('meta.acerto', 'meta', 'inteiro', 1, 100, NULL, NULL, 'materia', 'edital', 'porcentagem', 'A meta de acerto de uma matéria nas questões: o cartão dela na capa de Questões a mostra ("meta 80%"), as cores do acerto da matéria (Questões e Edital) passam a ser pela meta, e a dica do gráfico do acerto da Evolução diz a distância. Sem ajuste, nenhuma meta (os limites de 70% e 50%).');
INSERT INTO "personalizacao_catalogo" (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao) VALUES ('meta.consistencia.plano_meio', 'meta', 'inteiro', 10, 100, NULL, '50', 'nenhum', 'ambos', 'porcentagem', 'A parte dos blocos do plano do dia que, feita, conta como meio dia na consistência. Padrão: 50 (a metade).');
INSERT INTO "personalizacao_catalogo" (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao) VALUES ('meta.consistencia.segundos_cheio', 'meta', 'inteiro', 1800, 43200, NULL, '10800', 'nenhum', 'ambos', 'segundos', 'O estudo do dia que, com o plano cumprido, dá o tom mais forte da consistência (a Evolução e a sequência). Padrão: 3 horas. Ajuste à rotina que o dono consegue manter.');
INSERT INTO "personalizacao_catalogo" (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao) VALUES ('meta.consistencia.segundos_meio', 'meta', 'inteiro', 600, 43200, NULL, '5400', 'nenhum', 'ambos', 'segundos', 'O estudo do dia que conta como meio dia na consistência, mesmo sem o plano cumprido. Padrão: 1 hora e 30 minutos; não passa do dia cheio.');
INSERT INTO "personalizacao_catalogo" (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao) VALUES ('meta.simulado.centesimos', 'meta', 'inteiro', 1, 1000, NULL, '950', 'nenhum', 'ambos', 'centesimos', 'A nota que o dono quer nos simulados, em centésimos de uma prova de 0 a 10 (950 = 9,50): a lista de Simulados, o resultado e a Evolução a comparam.');
INSERT INTO "personalizacao_catalogo" (chave, parte, tipo, minimo, maximo, opcoes, padrao, alvo, escopos, unidade, descricao) VALUES ('organizacao.evolucao.secoes', 'organizacao', 'lista', 1, 8, '["etapas", "radares", "consistencia", "acerto", "atividade", "notas", "progresso", "observacoes"]', '["etapas", "radares", "consistencia", "acerto", "atividade", "notas", "progresso", "observacoes"]', 'nenhum', 'ambos', '', 'As seções da Evolução abaixo das metas, na ordem: as etapas da preparação, os radares, a consistência, o acerto nas questões, a atividade de estudo, as notas dos simulados, o progresso por disciplina e as observações do agente. A que fica de fora não aparece (a página diz ao dono quais o agente ocultou, e ele pode vê-las).');

-- ---- Os índices (54) --------------------------------------------------------

-- cargo_edital: migração 1
CREATE INDEX cargo_edital ON cargo (edital);

-- item_cargo: migração 1
CREATE INDEX item_cargo ON item (cargo, pai, ordem);

-- item_pai: migração 1
CREATE INDEX item_pai ON item (pai, ordem);

-- material_item: migração 3
CREATE INDEX material_item ON material (item);

-- nota_item_principal: migração 4
CREATE UNIQUE INDEX nota_item_principal ON nota_item (nota) WHERE principal;

-- nota_item_item: migração 4
CREATE INDEX nota_item_item ON nota_item (item);

-- nota_imagem_atual: migração 4
CREATE UNIQUE INDEX nota_imagem_atual ON nota_imagem (nota, nome) WHERE ate IS NULL;

-- nota_revisao_nota: migração 4
CREATE INDEX nota_revisao_nota ON nota_revisao (nota, revisada_em);

-- questao_item_principal: migração 5
CREATE UNIQUE INDEX questao_item_principal ON questao_item (questao) WHERE principal;

-- questao_item_item: migração 5
CREATE INDEX questao_item_item ON questao_item (item);

-- bateria_questao_questao: migração 5
CREATE INDEX bateria_questao_questao ON bateria_questao (questao);

-- simulado_questao_questao: migração 5
CREATE INDEX simulado_questao_questao ON simulado_questao (questao);

-- tentativa_bateria: migração 5
CREATE INDEX tentativa_bateria ON tentativa (bateria, questao) WHERE bateria IS NOT NULL;

-- tentativa_dia: migração 5
CREATE INDEX tentativa_dia ON tentativa (respondida_em);

-- tentativa_sessao: migração 5
CREATE UNIQUE INDEX tentativa_sessao ON tentativa (sessao, questao) WHERE sessao IS NOT NULL;

-- simulado_sessao_aberta: migração 5
CREATE UNIQUE INDEX simulado_sessao_aberta ON simulado_sessao (simulado) WHERE entregue_em IS NULL;

-- simulado_sessao_simulado: migração 5
CREATE INDEX simulado_sessao_simulado ON simulado_sessao (simulado, iniciada_em);

-- crono_bloco_principal: migração 2, 18
CREATE UNIQUE INDEX crono_bloco_principal ON crono_bloco_todos (cargo, data) WHERE principal;

-- crono_bloco_simulado: migração 7, 18
CREATE INDEX crono_bloco_simulado ON crono_bloco_todos (simulado) WHERE simulado IS NOT NULL;

-- crono_bloco_item_item: migração 2, 18
CREATE INDEX crono_bloco_item_item ON crono_bloco_item_todos (item);

-- crono_bloco_material_material: migração 5, 18
CREATE INDEX crono_bloco_material_material ON crono_bloco_material_todos (material);

-- crono_bloco_bateria_bateria: migração 11, 18
CREATE INDEX crono_bloco_bateria_bateria ON crono_bloco_bateria_todos (bateria);

-- crono_bloco_origem_origem: migração 2, 18
CREATE INDEX crono_bloco_origem_origem
    ON crono_bloco_origem_todos (cargo, origem_data, origem_bloco);

-- sessao_foco_inicio: migração 1, 18
CREATE INDEX sessao_foco_inicio ON sessao_foco_todos (cargo, inicio);

-- sessao_foco_bloco: migração 2, 18
CREATE INDEX sessao_foco_bloco ON sessao_foco_todos (cargo, bloco_data, bloco)
    WHERE bloco IS NOT NULL;

-- bateria_cargo: migração 18
CREATE INDEX bateria_cargo ON bateria_todos (cargo);

-- simulado_cargo: migração 18
CREATE INDEX simulado_cargo ON simulado_todos (cargo);

-- observacao_data: migração 5, 12, 14, 18
CREATE INDEX observacao_data ON observacao_todos (cargo, data);

-- item_ancestral_ancestral: migração 21
CREATE INDEX item_ancestral_ancestral ON item_ancestral (ancestral, item);

-- questao_ancestral_questao: migração 21
CREATE INDEX questao_ancestral_questao ON questao_ancestral (questao);

-- questao_item_principal_item: migração 26
CREATE INDEX questao_item_principal_item ON questao_item (item) WHERE principal;

-- nota_cobertura_nota: migração 26
CREATE INDEX nota_cobertura_nota ON nota_cobertura (nota);

-- nota_excluida: migração 26, 29
CREATE INDEX nota_excluida ON nota (chave) WHERE excluido_em IS NOT NULL;

-- youtube_a_buscar: migração 30
CREATE INDEX youtube_a_buscar ON youtube (proxima_em)
WHERE dados = 'buscar' OR (imagem = 'buscar' AND miniatura_de IS NOT NULL);

-- material_youtube: migração 30
CREATE INDEX material_youtube ON material (youtube) WHERE youtube IS NOT NULL;

-- nota_item_principal_cargo: migração 31
CREATE INDEX nota_item_principal_cargo ON nota_item (item, nota, principal) WHERE principal;

-- simulado_sessao_entrega: migração 31
CREATE INDEX simulado_sessao_entrega ON simulado_sessao (entregue_em DESC, id DESC, simulado)
WHERE entregue_em IS NOT NULL AND descartada_em IS NULL;

-- material_busca: migração 32
CREATE INDEX material_busca ON material (
    item, (ordem IS NULL), ordem, criado_em, chave, tipo, titulo, descricao, link, youtube,
    excluido_em
) WHERE excluido_em IS NULL;

-- youtube_canal: migração 32
CREATE INDEX youtube_canal ON youtube (id, canal);

-- nota_lista: migração 32
CREATE INDEX nota_lista ON nota (
    chave, tipo, titulo, versao, autor, criado_em, alterado_em, palavras, excluido_em
) WHERE excluido_em IS NULL;

-- notificacao_chave_ativa: migração 33
CREATE UNIQUE INDEX notificacao_chave_ativa ON notificacao (chave)
WHERE estado = 'ativa' AND chave IS NOT NULL;

-- notificacao_ativa: migração 33
CREATE INDEX notificacao_ativa ON notificacao (cargo, id) WHERE estado = 'ativa';

-- notificacao_historico: migração 33
CREATE INDEX notificacao_historico ON notificacao (cargo, id);

-- pedido_aberto: migração 20, 34
CREATE UNIQUE INDEX pedido_aberto ON pedido (sha256)
WHERE estado IN ('recebido', 'em_andamento') AND sha256 IS NOT NULL;

-- assistente_turno_conversa: migração 35
CREATE INDEX assistente_turno_conversa ON assistente_turno (conversa, id);

-- assistente_turno_aberto: migração 35
CREATE INDEX assistente_turno_aberto ON assistente_turno (id) WHERE estado IN ('fila', 'rodando');

-- assistente_evento_turno: migração 35
CREATE INDEX assistente_evento_turno ON assistente_evento (turno, id);

-- discursiva_item_principal: migração 36
CREATE UNIQUE INDEX discursiva_item_principal ON discursiva_item (discursiva) WHERE principal;

-- discursiva_item_item: migração 36
CREATE INDEX discursiva_item_item ON discursiva_item (item);

-- discursiva_resposta_dia: migração 36
CREATE INDEX discursiva_resposta_dia ON discursiva_resposta (enviada_em);

-- crono_bloco_discursiva_discursiva: migração 38
CREATE INDEX crono_bloco_discursiva_discursiva ON crono_bloco_discursiva_todos (discursiva);

-- bateria_discursiva_discursiva: migração 42
CREATE INDEX bateria_discursiva_discursiva ON bateria_discursiva (discursiva);

-- simulado_discursiva_discursiva: migração 42
CREATE INDEX simulado_discursiva_discursiva ON simulado_discursiva (discursiva);

-- assistente_conversa_cargo: migração 44
CREATE INDEX assistente_conversa_cargo ON assistente_conversa (cargo, id);

-- ---- As visões (88) ---------------------------------------------------------

-- v_escopo: migração 18
CREATE VIEW v_escopo AS
SELECT valor AS cargo FROM configuracao WHERE chave = 'cargo_ativo';

-- crono_dia: migração 18
CREATE VIEW crono_dia AS
SELECT data, plano, titulo, nota, cargo
FROM crono_dia_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_bloco: migração 18
CREATE VIEW crono_bloco AS
SELECT data, chave, ordem, tipo, titulo, inicio, minutos, principal, adicional, nota, objetivo,
       simulado, cargo
FROM crono_bloco_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_bloco_item: migração 18
CREATE VIEW crono_bloco_item AS
SELECT data, bloco, item, ordem, cargo
FROM crono_bloco_item_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_tarefa: migração 18
CREATE VIEW crono_tarefa AS
SELECT data, bloco, chave, ordem, texto, meta, unidade, item, descricao, icone, cor, conclui, cargo
FROM crono_tarefa_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_bloco_material: migração 18
CREATE VIEW crono_bloco_material AS
SELECT data, bloco, material, ordem, cargo
FROM crono_bloco_material_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_bloco_bateria: migração 18
CREATE VIEW crono_bloco_bateria AS
SELECT data, bloco, bateria, ordem, cargo
FROM crono_bloco_bateria_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_bloco_origem: migração 18
CREATE VIEW crono_bloco_origem AS
SELECT data, bloco, origem_data, origem_bloco, ordem, cargo
FROM crono_bloco_origem_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_bloco_descarte: migração 18
CREATE VIEW crono_bloco_descarte AS
SELECT data, bloco, plano, motivo, cargo
FROM crono_bloco_descarte_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_tarefa_feito: migração 18
CREATE VIEW crono_tarefa_feito AS
SELECT data, bloco, tarefa, quantidade, atualizado_em, por, nota, cargo
FROM crono_tarefa_feito_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_bloco_item_feito: migração 18
CREATE VIEW crono_bloco_item_feito AS
SELECT data, bloco, item, feito_em, cargo
FROM crono_bloco_item_feito_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- crono_dia_versao: migração 18
CREATE VIEW crono_dia_versao AS
SELECT data, substituida_por, plano, conteudo, cargo
FROM crono_dia_versao_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- sessao_foco: migração 18
CREATE VIEW sessao_foco AS
SELECT id, inicio, fim, segundos, bloco_data, bloco, cargo
FROM sessao_foco_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- bateria: migração 18
CREATE VIEW bateria AS
SELECT chave, titulo, objetivo, autor, lote, criado_em, alterado_em, excluido_em, excluido_lote,
       cargo
FROM bateria_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- simulado: migração 18
CREATE VIEW simulado AS
SELECT chave, titulo, cargo, prevista_em, duracao_min, minimo_centesimos, autor, lote, criado_em,
       alterado_em, excluido_em, excluido_lote
FROM simulado_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- observacao: migração 18
CREATE VIEW observacao AS
SELECT id, chave, tipo, data, texto, base, acao, dia, autor, lote, importado_em, titulo, icone, cor,
       largura, cargo
FROM observacao_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- observacao_etapa: migração 18
CREATE VIEW observacao_etapa AS
SELECT lote, etapa, cargo
FROM observacao_etapa_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- v_andamento_materia: migração 2, 18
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

-- v_andamento_semana: migração 2, 18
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

-- v_atrasado: migração 2, 18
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

-- v_bloco_revisao: migração 7, 18
CREATE VIEW v_bloco_revisao AS
SELECT bi.data, bi.bloco, bi.item, bi.ordem, f.feito_em AS revisado_em
FROM crono_bloco_item AS bi
LEFT JOIN crono_bloco_item_feito AS f
       ON f.data = bi.data AND f.bloco = bi.bloco AND f.item = bi.item;

-- v_cobertura_notas: migração 4, 18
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

-- v_etapa: migração 12, 18
CREATE VIEW v_etapa AS
SELECT e.etapa, l.chave AS lote, l.escrito_em
FROM observacao_etapa AS e
JOIN ia_lote AS l ON l.id = e.lote
ORDER BY l.escrito_em DESC, l.id DESC
LIMIT 1;

-- v_falta_estudar: migração 2, 18
CREATE VIEW v_falta_estudar AS
SELECT * FROM v_topico WHERE marcado_em IS NULL;

-- v_material_por_estudar: migração 3, 18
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

-- v_nota_item: migração 4, 18
CREATE VIEW v_nota_item AS
SELECT ni.nota, ni.item, ni.ordem, ni.principal, vi.chave IS NOT NULL AS item_existe,
       vi.nome AS item_nome, vi.rotulo AS item_rotulo, vi.pos AS item_pos, vi.nivel,
       vi.topico, vi.materia, vi.materia_nome, n.tipo, n.titulo
FROM nota_item AS ni
JOIN v_nota AS n ON n.chave = ni.nota
LEFT JOIN v_item AS vi ON vi.chave = ni.item;

-- v_nunca_planejado: migração 2, 18
CREATE VIEW v_nunca_planejado AS
SELECT chave, nome, rotulo, pos, materia, materia_nome, materia_pontos, marcado_em
FROM v_topico
WHERE blocos = 0;

-- v_observacao: migração 5, 12, 14, 18
CREATE VIEW v_observacao AS
SELECT o.id, o.chave, o.tipo, o.data, o.texto, o.base, o.acao, o.dia, o.autor,
       l.chave AS lote, o.lote AS lote_id, l.escrito_em, o.importado_em, o.titulo, o.icone, o.cor,
       o.largura
FROM observacao AS o
JOIN ia_lote AS l ON l.id = o.lote;

-- v_questao_para_rever: migração 5, 18
CREATE VIEW v_questao_para_rever AS
SELECT q.chave, q.materia, q.materia_nome, q.principal, q.rotulo,
       q.ultima_certa = 0 AS errada, q.marcada_em IS NOT NULL AS marcada, q.marcada_em, q.ultima_em
FROM v_questao AS q
WHERE q.conta AND (q.ultima_certa = 0 OR q.marcada_em IS NOT NULL);

-- v_questao_sem_item: migração 5, 18
CREATE VIEW v_questao_sem_item AS
SELECT q.chave, q.estado, p.item AS principal
FROM questao AS q
JOIN questao_item AS p ON p.questao = q.chave AND p.principal
WHERE q.excluido_em IS NULL
  AND p.item > (SELECT cargo FROM v_escopo) || '/' AND p.item < (SELECT cargo FROM v_escopo) || '0'
  AND NOT EXISTS (SELECT 1 FROM v_item AS vi WHERE vi.chave = p.item);

-- v_simulado_materia: migração 5, 18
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

-- v_simulado_resposta: migração 5, 10, 18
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

-- v_tempo: migração 2, 18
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

-- v_nota_leitura: migração 20
CREATE VIEW v_nota_leitura AS
SELECT l.nota, l.primeira, l.ultima
FROM nota_leitura AS l
JOIN v_nota AS n ON n.chave = l.nota;

-- v_item: migração 2, 18, 21
CREATE VIEW v_item AS
SELECT t.item AS chave, i.nome, t.rotulo, i.pai, t.nivel, t.pos, t.materia, m.nome AS materia_nome,
       m.ordem AS materia_ordem, m.questoes * m.valor_centesimos AS materia_pontos, t.topico,
       mc.concluido_em AS marcado_em, t.assunto, t.cargo
FROM item_arvore AS t
JOIN item AS i ON i.chave = t.item
JOIN item AS m ON m.chave = t.materia
LEFT JOIN marcacao AS mc ON mc.item = t.item
WHERE t.cargo = (SELECT cargo FROM v_escopo);

-- v_questao_local: migração 5, 18, 21
CREATE VIEW v_questao_local AS
SELECT q.chave, p.item AS principal, i.nome AS principal_nome, t.rotulo, t.pos, t.nivel,
       t.materia, m.nome AS materia_nome, m.ordem AS materia_ordem,
       m.questoes * m.valor_centesimos AS materia_pontos, t.assunto, a.nome AS assunto_nome
FROM questao AS q
JOIN questao_item AS p ON p.questao = q.chave AND p.principal
JOIN item_arvore AS t ON t.item = p.item AND t.cargo = (SELECT cargo FROM v_escopo)
JOIN item AS i ON i.chave = t.item
JOIN item AS m ON m.chave = t.materia
LEFT JOIN item AS a ON a.chave = t.assunto
WHERE q.excluido_em IS NULL;

-- v_item_questao: migração 21
CREATE VIEW v_item_questao AS
SELECT qa.ancestral AS item, qa.questao
FROM questao_ancestral AS qa
JOIN item_arvore AS t ON t.item = qa.ancestral AND t.cargo = (SELECT cargo FROM v_escopo)
JOIN questao AS q ON q.chave = qa.questao
WHERE q.estado = 'validada' AND q.excluido_em IS NULL;

-- v_bloco_topico: migração 2, 18, 21
CREATE VIEW v_bloco_topico AS
SELECT bi.data, bi.bloco, a.item AS topico
FROM crono_bloco_item AS bi
JOIN item_arvore AS l ON l.item = bi.item AND l.nivel >= 2
JOIN item_ancestral AS a ON a.ancestral = bi.item
JOIN item_arvore AS f ON f.item = a.item AND f.topico;

-- v_bateria_primeira: migração 21
CREATE VIEW v_bateria_primeira AS
SELECT bq.bateria, bq.questao, t.certa, t.segundos, t.respondida_em
FROM bateria_questao AS bq
JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                               WHERE x.bateria = bq.bateria AND x.questao = bq.questao);

-- v_bloco_tempo: migração 13, 18, 22
CREATE VIEW v_bloco_tempo AS
SELECT b.data, b.chave AS bloco,
       coalesce((SELECT sum(m.segundos)
                 FROM crono_bloco_material AS bm
                 JOIN material AS m ON m.chave = bm.material
                 JOIN material_feito AS f ON f.material = m.chave
                 WHERE bm.data = b.data AND bm.bloco = b.chave
                   AND m.item > b.cargo || '/' AND m.item < b.cargo || '0'
                   AND date(f.estudado_em, (SELECT desvio FROM v_virada)) = b.data
                   AND NOT EXISTS (SELECT 1 FROM crono_bloco_material AS o
                                   JOIN crono_bloco AS ob ON ob.data = o.data AND ob.chave = o.bloco
                                   WHERE o.data = b.data AND o.material = bm.material
                                     AND ob.ordem < b.ordem)), 0)
       + coalesce((SELECT sum(min(t.segundos, 600))
                   FROM crono_bloco_bateria AS bb
                   JOIN tentativa AS t ON t.bateria = bb.bateria AND t.contexto = 'treino'
                   WHERE bb.data = b.data AND bb.bloco = b.chave
                     AND date(t.respondida_em, (SELECT desvio FROM v_virada)) = b.data
                     AND NOT EXISTS (SELECT 1 FROM crono_bloco_bateria AS o
                                     JOIN crono_bloco AS ob ON ob.data = o.data AND ob.chave = o.bloco
                                     WHERE o.data = b.data AND o.bateria = bb.bateria
                                       AND ob.ordem < b.ordem)), 0)
       + coalesce((SELECT sum(s.segundos)
                   FROM v_simulado_sessao AS s
                   WHERE s.simulado = b.simulado AND s.dia = b.data
                     AND NOT EXISTS (SELECT 1 FROM crono_bloco AS ob
                                     WHERE ob.data = b.data AND ob.simulado = b.simulado
                                       AND ob.ordem < b.ordem)), 0) AS segundos
FROM crono_bloco AS b;

-- v_sequencia: migração 22
CREATE VIEW v_sequencia AS
SELECT data AS hoje, sequencia_atual AS atual, melhor_sequencia AS melhor, dias_cumpridos,
       dias_planejados
FROM v_consistencia
WHERE data = (SELECT hoje FROM v_virada);

-- v_material: migração 3, 18, 25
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

-- v_tempo_estudo: migração 13, 18, 22, 26
CREATE VIEW v_tempo_estudo AS
SELECT 'material' AS origem, m.chave, NULL AS sessao, f.estudado_em AS instante,
       date(f.estudado_em, (SELECT desvio FROM v_virada)) AS dia, m.segundos, m.item,
       NULL AS bateria
FROM material_feito AS f
CROSS JOIN material AS m ON m.chave = f.material
WHERE m.segundos IS NOT NULL
  AND m.item > (SELECT cargo FROM v_escopo) || '/' AND m.item < (SELECT cargo FROM v_escopo) || '0'
UNION ALL
SELECT 'questao', t.questao, NULL, t.respondida_em,
       date(t.respondida_em, (SELECT desvio FROM v_virada)), min(t.segundos, 600), NULL, t.bateria
FROM tentativa AS t
WHERE t.contexto = 'treino'
  AND t.questao IN (SELECT p.questao FROM questao_item AS p
                    WHERE p.principal AND p.item > (SELECT cargo FROM v_escopo) || '/'
                      AND p.item < (SELECT cargo FROM v_escopo) || '0')
UNION ALL
SELECT 'simulado', s.simulado, s.sessao, s.entregue_em, s.dia, s.segundos, NULL, NULL
FROM v_simulado_sessao AS s;

-- v_questao: migração 5, 18, 21, 26
CREATE VIEW v_questao AS
SELECT q.chave, q.formato, q.estado, q.origem, o.nome AS origem_nome, q.versao, q.dificuldade,
       q.banca, q.ano, q.orgao, q.cargo, q.prova, q.numero, q.fonte, q.texto_base, q.validacao,
       q.validada_em, q.autor, l.chave AS lote, q.criado_em, q.alterado_em,
       loc.principal, loc.rotulo, loc.pos, loc.materia, loc.materia_nome, loc.materia_ordem,
       loc.assunto, loc.assunto_nome,
       (SELECT count(*) FROM questao_item AS i WHERE i.questao = q.chave) AS itens,
       q.estado = 'validada' AS conta,
       coalesce(r.tentativas, 0) AS tentativas, coalesce(r.acertos, 0) AS acertos,
       r.ultima_em, r.primeira_certa, r.ultima_certa,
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
                                 FROM alternativa AS a WHERE a.questao = q.chave)),
           'imagens', json((SELECT iif(count(*) = 0, NULL,
                                       json_group_array(json_object('nome', g.nome,
                                                                    'arquivo', g.nome)
                                                        ORDER BY g.nome))
                            FROM questao_imagem AS g WHERE g.questao = q.chave)))) AS json
FROM questao AS q
JOIN v_questao_local AS loc ON loc.chave = q.chave
JOIN questao_origem AS o ON o.chave = q.origem
LEFT JOIN ia_lote AS l ON l.id = q.lote
LEFT JOIN questao_marcada AS m ON m.questao = q.chave
LEFT JOIN resumo_questao AS r ON r.questao = q.chave;

-- v_questao_item: migração 5, 18, 21, 26
CREATE VIEW v_questao_item AS
SELECT r.item AS chave, sum(r.questoes) AS questoes, sum(r.feitas) AS feitas,
       sum(r.primeiras_certas) AS primeiras_certas, sum(r.tentativas) AS tentativas,
       sum(r.acertos) AS acertos, max(r.ultima_em) AS ultima_em
FROM resumo_item AS r
JOIN item_arvore AS t ON t.item = r.item AND t.cargo = (SELECT cargo FROM v_escopo)
GROUP BY r.item;

-- v_acervo: migração 21, 26
CREATE VIEW v_acervo AS
SELECT coalesce(c.questoes, 0) AS questoes, coalesce(c.feitas, 0) AS feitas,
       coalesce(c.primeiras_certas, 0) AS primeiras_certas, coalesce(c.respostas, 0) AS respostas
FROM (SELECT 1) LEFT JOIN resumo_cargo AS c ON c.cargo = (SELECT cargo FROM v_escopo);

-- v_bateria: migração 5, 11, 18, 21, 26
CREATE VIEW v_bateria AS
SELECT b.chave, b.titulo, b.objetivo, coalesce(s.questoes, 0) AS questoes,
       coalesce(s.feitas, 0) AS feitas, coalesce(s.certas, 0) AS certas,
       coalesce(s.segundos, 0) AS segundos, s.primeira_em, s.ultima_em,
       iif(s.feitas = s.questoes AND s.questoes > 0, s.ultima_em, NULL) AS terminada_em,
       (SELECT cb.data FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco_data,
       (SELECT cb.bloco FROM crono_bloco_bateria AS cb WHERE cb.bateria = b.chave
        ORDER BY cb.data, cb.bloco LIMIT 1) AS bloco,
       b.autor, l.chave AS lote, b.criado_em, b.alterado_em, b.cargo
FROM bateria AS b
LEFT JOIN resumo_bateria AS s ON s.bateria = b.chave
LEFT JOIN ia_lote AS l ON l.id = b.lote
WHERE b.excluido_em IS NULL;

-- v_acerto_semana: migração 5, 18, 22, 26
CREATE VIEW v_acerto_semana AS
WITH
    base AS NOT MATERIALIZED (
        SELECT r.*, m.ordem AS materia_ordem
        FROM resumo_semana AS r
        JOIN item_arvore AS a ON a.item = r.materia AND a.nivel = 1
                             AND a.cargo = (SELECT cargo FROM v_escopo)
        JOIN item AS m ON m.chave = r.materia
    )
SELECT semana, materia, 'primeiras' AS modo, primeiras AS n, primeiras_certas AS certas,
       primeiras >= 8 AS amostra_suficiente, materia_ordem
FROM base WHERE primeiras > 0
UNION ALL
SELECT semana, materia, 'todas', todas, todas_certas, todas >= 8, materia_ordem
FROM base WHERE todas > 0
UNION ALL
SELECT semana, materia, 'simulados', simulados, simulados_certas, simulados >= 8, materia_ordem
FROM base WHERE simulados > 0;

-- v_tentativa: migração 5, 18, 21, 26
CREATE VIEW v_tentativa AS
SELECT t.id, t.questao, t.versao, t.numero, t.numero = 1 AS primeira, t.resposta, t.certa,
       t.segundos, t.dificuldade AS dificuldade_percebida, t.contexto, t.bateria, t.sessao,
       t.respondida_em, date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
       q.estado, q.excluido_em IS NULL AND q.estado = 'validada' AS conta, q.origem,
       q.dificuldade AS dificuldade_estimada, a.item AS principal, a.rotulo, a.materia,
       m.nome AS materia_nome, a.assunto
FROM tentativa AS t
LEFT JOIN questao AS q ON q.chave = t.questao
LEFT JOIN questao_item AS p ON p.questao = t.questao AND p.principal AND q.excluido_em IS NULL
LEFT JOIN item_arvore AS a ON a.item = p.item AND a.cargo = (SELECT cargo FROM v_escopo)
LEFT JOIN item AS m ON m.chave = a.materia
WHERE t.questao IN (SELECT e.questao FROM questao_item AS e
                    WHERE e.principal AND e.item > (SELECT cargo FROM v_escopo) || '/'
                      AND e.item < (SELECT cargo FROM v_escopo) || '0');

-- v_ritmo: migração 2, 18, 24, 26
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
        FROM v_tempo_estudo_dia
        WHERE dia >= date((SELECT d FROM hoje), '-7 days') AND dia < (SELECT d FROM hoje)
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
       round(s.segundos_7d / 3600.0, 1) AS horas_estudo_7d,
       a.blocos_14d, a.feitos_14d, p.planejado_ate,
       vazio.desde AS sem_plano_desde, vazio.dias AS dias_sem_plano
FROM c, t, s, a, p, hoje, vazio;

-- v_ponto_critico: migração 5, 18, 21, 26
CREATE VIEW v_ponto_critico AS
WITH
    base AS (
        SELECT r.item, sum(r.primeiras) AS n, sum(r.primeiras_certas) AS certas
        FROM resumo_principal AS r
        JOIN item_arvore AS t ON t.item = r.item AND t.cargo = (SELECT cargo FROM v_escopo)
        GROUP BY r.item
        HAVING sum(r.primeiras) > 0
    ),
    folhas AS (
        SELECT a.ancestral AS item, count(*) AS n
        FROM item_ancestral AS a
        JOIN item_arvore AS f ON f.item = a.item AND f.topico
        GROUP BY a.ancestral
    )
SELECT b.item AS chave, vi.nome, vi.rotulo, vi.pos, vi.materia, vi.materia_nome, b.n, b.certas,
       round(100.0 * b.certas / b.n, 1) AS pct_acerto, b.n >= 5 AS amostra_suficiente,
       CAST(round((1.0 - 1.0 * b.certas / b.n) * m.valor_centesimos * m.questoes
                  * coalesce(fi.n, 0) / nullif(fm.n, 0)) AS INTEGER) AS impacto_centesimos
FROM base AS b
JOIN v_item AS vi ON vi.chave = b.item
JOIN item AS m ON m.chave = vi.materia
LEFT JOIN folhas AS fi ON fi.item = b.item
LEFT JOIN folhas AS fm ON fm.item = vi.materia;

-- v_bloco_materia: migração 2, 18, 26
CREATE VIEW v_bloco_materia AS
SELECT bi.data, bi.bloco, m.chave AS materia,
       count(*) * 1.0 / sum(count(*)) OVER (PARTITION BY bi.data, bi.bloco) AS fracao
FROM crono_bloco_item AS bi
JOIN item AS m
  ON m.chave = coalesce((SELECT a.materia FROM item_arvore AS a WHERE a.item = bi.item),
                        (SELECT x.chave FROM item AS x
                         WHERE x.pai IS NULL AND bi.item > x.chave || '/'
                           AND bi.item < x.chave || '0'))
GROUP BY bi.data, bi.bloco, m.chave;

-- v_dia: migração 2, 18, 23, 27
CREATE VIEW v_dia AS
SELECT g.data, g.dia_semana, g.titulo, g.plano, g.autor, g.blocos, g.blocos_feitos,
       g.minutos_previstos, g.tarefas, g.tarefas_feitas, g.questoes_previstas, g.questoes_feitas,
       g.minutos_foco_blocos,
       coalesce((SELECT sum(f.segundos) FROM sessao_foco AS f
                 WHERE f.inicio >= datetime(g.data, '+' || (SELECT vira_as FROM v_virada))
                   AND f.inicio < datetime(g.data, '+1 day', '+' || (SELECT vira_as FROM v_virada))),
                0) / 60 AS minutos_foco_dia,
       g.adicionais, g.adicionais_feitos, g.minutos_adicionais,
       CASE WHEN g.inicio IS NULL THEN NULL
            WHEN g.inicio = '' THEN (SELECT count(*) FROM crono_bloco AS x
                                     WHERE x.data = g.data AND NOT x.adicional)
            ELSE (SELECT count(e.value) FROM json_each(g.inicio, '$.blocos') AS e
                  WHERE (e.value ->> '$.adicional') IS NOT 1)
       END AS blocos_inicio,
       CASE WHEN g.inicio IS NULL THEN NULL
            WHEN g.inicio = '' THEN (SELECT coalesce(sum(x.minutos), 0) FROM crono_bloco AS x
                                     WHERE x.data = g.data AND NOT x.adicional)
            ELSE (SELECT coalesce(sum(e.value ->> '$.minutos'), 0)
                  FROM json_each(g.inicio, '$.blocos') AS e
                  WHERE (e.value ->> '$.adicional') IS NOT 1)
       END AS minutos_inicio
FROM (
    -- inicio: o conteúdo em vigor no começo do dia ('' é o plano de hoje; NULL, nenhum).
    SELECT a.*,
           (SELECT coalesce(c.conteudo, '')
            FROM (SELECT 0 AS atual, x.conteudo, x.desde,
                         x.desde < x.comeco AND (x.ate IS NULL OR x.ate >= x.comeco) AS em_vigor,
                         x.comeco
                  FROM (SELECT v.conteudo, po.importado_em AS desde, ps.importado_em AS ate,
                               datetime(v.data, '+' || (SELECT vira_as FROM v_virada)) AS comeco
                        FROM crono_dia_versao AS v
                        JOIN crono_plano AS po ON po.id = v.plano
                        JOIN crono_plano AS ps ON ps.id = v.substituida_por
                        WHERE v.data = a.data) AS x
                  UNION ALL
                  SELECT 1, NULL, a.importado_em,
                         a.importado_em < datetime(a.data, '+' || (SELECT vira_as FROM v_virada)),
                         datetime(a.data, '+' || (SELECT vira_as FROM v_virada))) AS c
            WHERE c.em_vigor OR c.desde >= c.comeco
            ORDER BY c.em_vigor DESC, c.desde, c.atual
            LIMIT 1) AS inicio
    FROM (SELECT d.data,
                 substr('domsegterquaquisexsáb', 1 + 3 * strftime('%w', d.data), 3) AS dia_semana,
                 d.titulo, p.chave AS plano, p.autor, p.importado_em,
                 count(b.bloco) FILTER (WHERE NOT b.adicional) AS blocos,
                 count(b.concluido_em) FILTER (WHERE NOT b.adicional) AS blocos_feitos,
                 coalesce(sum(b.minutos) FILTER (WHERE NOT b.adicional), 0) AS minutos_previstos,
                 coalesce(sum(b.tarefas) FILTER (WHERE NOT b.adicional), 0) AS tarefas,
                 coalesce(sum(b.tarefas_feitas) FILTER (WHERE NOT b.adicional), 0)
                     AS tarefas_feitas,
                 coalesce(sum(b.questoes_previstas) FILTER (WHERE NOT b.adicional), 0)
                     AS questoes_previstas,
                 coalesce(sum(b.questoes_feitas) FILTER (WHERE NOT b.adicional), 0)
                     AS questoes_feitas,
                 coalesce(sum(b.segundos_foco), 0) / 60 AS minutos_foco_blocos,
                 count(b.bloco) FILTER (WHERE b.adicional) AS adicionais,
                 count(b.concluido_em) FILTER (WHERE b.adicional) AS adicionais_feitos,
                 coalesce(sum(b.minutos) FILTER (WHERE b.adicional), 0) AS minutos_adicionais
          FROM crono_dia AS d
          JOIN crono_plano AS p ON p.id = d.plano
          LEFT JOIN v_bloco AS b ON b.data = d.data
          GROUP BY d.data) AS a) AS g;

-- v_nota: migração 4, 18, 26, 30
CREATE VIEW v_nota AS
WITH
    viva AS NOT MATERIALIZED (
        SELECT p.nota AS chave, p.item AS principal,
               coalesce(e.chave,
                        (SELECT i.chave FROM item AS i
                         WHERE i.cargo = (SELECT cargo FROM v_escopo)
                           AND p.item > i.chave || '/' AND p.item < i.chave || '0'
                         ORDER BY length(i.chave) DESC
                         LIMIT 1)) AS grupo
        FROM nota_item AS p
        LEFT JOIN item AS e ON e.chave = p.item
        WHERE p.principal
          AND p.nota NOT IN (SELECT x.chave FROM nota AS x WHERE x.excluido_em IS NOT NULL)
          AND p.item > (SELECT cargo FROM v_escopo) || '/'
          AND p.item < (SELECT cargo FROM v_escopo) || '0'
    )
SELECT n.chave, n.tipo, (SELECT t.nome FROM nota_tipo AS t WHERE t.chave = n.tipo) AS tipo_nome,
       n.titulo, n.versao,
       v.principal, v.principal = v.grupo AS principal_existe, v.grupo, g.nome AS grupo_nome,
       g.rotulo AS grupo_rotulo, g.pos AS grupo_pos, g.nivel = 1 AS geral, g.materia,
       g.materia_nome, g.materia_ordem, g.materia_pontos,
       (SELECT count(*) FROM nota_item AS i WHERE i.nota = n.chave) AS itens,
       length(n.markdown) AS caracteres,
       (SELECT count(*) FROM nota_imagem AS m WHERE m.nota = n.chave AND m.ate IS NULL) AS imagens,
       n.autor, (SELECT l.chave FROM nota_lote AS l WHERE l.id = n.lote) AS lote, n.criado_em,
       n.alterado_em,
       coalesce(r.revisoes, 0) AS revisoes, r.primeira_em AS primeira_revisao,
       r.ultima_em AS ultima_revisao,
       r.versao AS versao_revisada,
       (SELECT f.favoritada_em FROM nota_favorita AS f WHERE f.nota = n.chave) AS favoritada_em,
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
           AS json,
       n.palavras
FROM viva AS v
JOIN nota AS n ON n.chave = v.chave
LEFT JOIN v_item AS g ON g.chave = v.grupo
LEFT JOIN resumo_nota AS r ON r.nota = n.chave;

-- v_material_grupo: migração 30
CREATE VIEW v_material_grupo AS
SELECT g.chave AS grupo, g.materia, g.nivel = 1 AS geral, r.tipo,
       sum(r.materiais) AS materiais, sum(r.estudados) AS estudados, sum(r.segundos) AS segundos,
       sum(r.segundos_estudados) AS segundos_estudados, sum(r.sem_duracao) AS sem_duracao
FROM resumo_material_item AS r
LEFT JOIN v_item AS g
       ON g.chave = CASE WHEN EXISTS (SELECT 1 FROM item AS i WHERE i.chave = r.item) THEN r.item
                         ELSE (SELECT i.chave FROM item AS i
                               WHERE i.cargo = (SELECT cargo FROM v_escopo)
                                 AND r.item > i.chave || '/' AND r.item < i.chave || '0'
                               ORDER BY length(i.chave) DESC
                               LIMIT 1)
                    END
WHERE r.item > (SELECT cargo FROM v_escopo) || '/'
  AND r.item < (SELECT cargo FROM v_escopo) || '0'
GROUP BY g.chave, r.tipo;

-- v_material_materia: migração 3, 18, 25, 30
CREATE VIEW v_material_materia AS
SELECT mt.chave AS materia, mt.nome, mt.ordem,
       coalesce(s.materiais, 0) AS materiais, coalesce(s.estudados, 0) AS estudados,
       coalesce(s.itens, 0) AS itens, coalesce(s.segundos, 0) AS segundos,
       coalesce(s.segundos_estudados, 0) AS segundos_estudados,
       coalesce(s.sem_duracao, 0) AS sem_duracao
FROM item AS mt
LEFT JOIN (SELECT g.materia, sum(g.materiais) AS materiais, sum(g.estudados) AS estudados,
                  count(DISTINCT g.grupo) FILTER (WHERE NOT g.geral) AS itens,
                  sum(g.segundos) AS segundos, sum(g.segundos_estudados) AS segundos_estudados,
                  sum(g.sem_duracao) AS sem_duracao
           FROM v_material_grupo AS g
           GROUP BY g.materia) AS s
       ON s.materia = mt.chave
WHERE mt.pai IS NULL AND mt.cargo = (SELECT cargo FROM v_escopo);

-- v_material_topico: migração 3, 8, 18, 26, 30
CREATE VIEW v_material_topico AS
WITH
    g AS MATERIALIZED (
        SELECT grupo, tipo, materiais, estudados, segundos FROM v_material_grupo WHERE NOT geral
    )
SELECT t.chave, t.nome, t.rotulo, t.pos, t.materia, t.materia_nome, t.materia_pontos, t.marcado_em,
       coalesce(sum(g.materiais), 0) AS materiais,
       coalesce(sum(g.materiais) FILTER (WHERE g.grupo = t.chave), 0) AS proprios,
       coalesce(sum(g.estudados), 0) AS estudados,
       coalesce(sum(g.materiais) FILTER (WHERE g.tipo = 'video'), 0) AS videos,
       coalesce(sum(g.materiais) FILTER (WHERE g.tipo IN ('pdf', 'legislacao')), 0) AS textos,
       coalesce(sum(g.segundos), 0) AS segundos
FROM v_item AS t
LEFT JOIN (item_ancestral AS a JOIN g ON g.grupo = a.ancestral) ON a.item = t.chave
WHERE t.topico
GROUP BY t.chave;

-- v_topico: migração 2, 18, 30
CREATE VIEW v_topico AS
WITH
    hoje (d) AS (SELECT hoje FROM v_virada),
    -- As colunas de cada bloco, uma vez por bloco (não por par bloco × tópico).
    blo AS MATERIALIZED (SELECT data, bloco, concluido_em, segundos_foco, situacao FROM v_bloco),
    cob AS (
        SELECT bt.topico, count(*) AS blocos, count(b.concluido_em) AS blocos_feitos,
               sum(b.segundos_foco) AS segundos_foco,
               count(*) FILTER (WHERE b.situacao = 'atrasado') AS atrasos,
               min(b.data) FILTER (WHERE b.situacao = 'planejado') AS proximo
        FROM v_bloco_topico AS bt
        JOIN blo AS b ON b.data = bt.data AND b.bloco = bt.bloco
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

-- v_contato: migração 2, 18, 30
CREATE VIEW v_contato AS
SELECT topico, data, bloco, tipo, min(dia) AS dia
FROM (
    SELECT bt.topico, bt.data, bt.bloco, b.tipo,
           date(f.concluido_em, (SELECT desvio FROM v_virada)) AS dia
    FROM crono_bloco_feito AS f
    CROSS JOIN crono_bloco AS b ON b.data = f.data AND b.chave = f.bloco
    CROSS JOIN v_bloco_topico AS bt ON bt.data = f.data AND bt.bloco = f.bloco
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

-- v_revisao_item: migração 4, 18, 21, 26, 31
CREATE VIEW v_revisao_item AS
SELECT vi.chave, vi.nome, vi.rotulo, vi.pos, vi.nivel, vi.materia, vi.materia_nome,
       vi.materia_pontos, vi.topico, vi.marcado_em,
       coalesce(p.notas, 0) AS notas, coalesce(p.proprias, 0) AS proprias,
       coalesce(p.revisoes, 0) AS revisoes, coalesce(p.notas_revisadas, 0) AS notas_revisadas,
       p.primeira_revisao, p.ultima_revisao
FROM v_item AS vi
LEFT JOIN resumo_revisao_item AS p ON p.item = vi.chave;

-- v_tempo_estudo_dia: migração 26, 31
CREATE VIEW v_tempo_estudo_dia AS
SELECT dia, sum(segundos) AS segundos
FROM (SELECT dia, segundos FROM resumo_simulado_dia
      WHERE cargo = (SELECT cargo FROM v_escopo)
      UNION ALL
      SELECT dia, segundos_treino FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND treinos > 0
      UNION ALL
      SELECT dia, segundos_material FROM resumo_dia
      WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0)
GROUP BY dia;

-- v_preparacao: migração 21, 26, 31
CREATE VIEW v_preparacao AS
SELECT min(x) AS primeiro_dia
FROM (
    SELECT min(data) AS x FROM crono_dia
    UNION ALL
    SELECT min(marcado_em) FROM v_item WHERE topico
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND respostas > 0
    UNION ALL
    SELECT min(dia) FROM resumo_dia WHERE cargo = (SELECT cargo FROM v_escopo) AND materiais > 0
    UNION ALL
    SELECT min(dia) FROM resumo_simulado_dia WHERE cargo = (SELECT cargo FROM v_escopo)
);

-- v_notificacao: migração 33
CREATE VIEW v_notificacao AS SELECT * FROM notificacao
WHERE cargo IS NULL OR cargo = (SELECT cargo FROM v_escopo);

-- v_pedido: migração 20, 34
CREATE VIEW v_pedido AS
SELECT id, tipo, estado, arquivo, sha256, nome_original, parametros, mensagem, cargo, criado_em,
       atualizado_em
FROM pedido;

-- v_ficha: migração 34
CREATE VIEW v_ficha AS
SELECT cargo, ficha, autor, atualizada_em
FROM cargo_ficha;

-- v_agente_ia: migração 35
CREATE VIEW v_agente_ia AS
SELECT tipo, comando, versao, modelos, esforcos, modelo, esforco, registrado_em, teste_em,
       teste_ok, teste_mensagem, uso_em, uso_nota
FROM agente_ia;

-- v_assistente_turno: migração 35
CREATE VIEW v_assistente_turno AS
SELECT t.id, t.conversa, c.tipo, c.sessao, t.origem, t.pedido, t.contexto, t.estado, t.pid,
       t.modelo, t.esforco, t.resposta, t.erro, t.criado_em, t.iniciado_em, t.terminado_em
FROM assistente_turno AS t
JOIN assistente_conversa AS c ON c.id = t.conversa;

-- v_assistente_evento: migração 35
CREATE VIEW v_assistente_evento AS
SELECT e.id, e.turno, e.tipo, e.texto, e.criado_em
FROM assistente_evento AS e;

-- v_virada: migração 2, 18, 37
CREATE VIEW v_virada AS
SELECT vira_as, '-' || vira_as AS desvio, date('now', 'localtime', '-' || vira_as) AS hoje
FROM (
    SELECT coalesce((SELECT valor FROM configuracao
                     WHERE chave = 'dia_vira_as' AND valor GLOB '[01][0-9]:[0-5][0-9]'
                       AND valor < '12:00'),
                    '00:00') AS vira_as
);

-- crono_bloco_discursiva: migração 38
CREATE VIEW crono_bloco_discursiva AS
SELECT data, bloco, discursiva, ordem, cargo
FROM crono_bloco_discursiva_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- v_crono_dia_json: migração 2, 5, 7, 11, 15, 18, 38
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
    discursiva AS (
        SELECT data, bloco, json_group_array(discursiva ORDER BY ordem) AS j
        FROM crono_bloco_discursiva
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
    bloco AS (
        SELECT b.data,
               json_group_array(json_patch('{}', json_object(
                   'chave', b.chave, 'tipo', b.tipo, 'titulo', b.titulo, 'inicio', b.inicio,
                   'minutos', b.minutos,
                   'principal', iif(b.principal, json('true'), NULL),
                   'adicional', iif(b.adicional, json('true'), NULL),
                   'nota', b.nota, 'edital', json(i.j), 'materiais', json(m.j),
                   'baterias', json(ba.j), 'discursivas', json(di.j), 'simulado', b.simulado,
                   'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
        LEFT JOIN material AS m ON m.data = b.data AND m.bloco = b.chave
        LEFT JOIN bateria AS ba ON ba.data = b.data AND ba.bloco = b.chave
        LEFT JOIN discursiva AS di ON di.data = b.data AND di.bloco = b.chave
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

-- crono_bloco_feito: migração 18, 39
CREATE VIEW crono_bloco_feito AS
SELECT data, bloco, concluido_em, cargo, por, nota
FROM crono_bloco_feito_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- v_discursiva: migração 36, 40, 41
CREATE VIEW v_discursiva AS
SELECT d.chave, d.tipo, d.titulo, d.tema, d.estado, d.dificuldade, d.origem, d.banca, d.ano,
       d.linhas_min, d.linhas_max, d.tempo_min, d.versao, d.autor, d.lote,
       loc.materia, m.nome AS materia_nome, p.item AS principal, loc.rotulo,
       (SELECT count(*) FROM discursiva_criterio AS c WHERE c.discursiva = d.chave) AS criterios,
       (SELECT count(*) FROM discursiva_resposta AS r WHERE r.discursiva = d.chave) AS respostas,
       (SELECT count(*) FROM discursiva_resposta AS r
        WHERE r.discursiva = d.chave AND r.conferida IS NULL
          AND NOT EXISTS (SELECT 1 FROM discursiva_correcao AS c WHERE c.resposta = r.id))
           AS pendentes,
       mk.marcada_em, d.criado_em, d.alterado_em
FROM discursiva AS d
JOIN discursiva_item AS p ON p.discursiva = d.chave AND p.principal
JOIN item_arvore AS loc ON loc.item = p.item AND loc.cargo = (SELECT cargo FROM v_escopo)
JOIN item AS m ON m.chave = loc.materia
LEFT JOIN discursiva_marcada AS mk ON mk.discursiva = d.chave
WHERE d.excluido_em IS NULL;

-- v_discursiva_resposta: migração 36, 40, 41
CREATE VIEW v_discursiva_resposta AS
SELECT r.id, r.discursiva, d.tipo, d.titulo, r.versao, r.numero, r.enviada_em, r.segundos,
       r.conferida, r.ajustada_em, r.percebida, length(r.texto) AS caracteres,
       json_array_length(r.linhas) AS linhas,
       CASE WHEN r.conferida IS NOT NULL THEN 'conferida'
            WHEN c.resposta IS NOT NULL THEN 'corrigida'
            ELSE 'pendente' END AS estado,
       coalesce(r.conferida, c.veredito) AS veredito, c.nota, c.nota_max, c.resumo,
       c.autor AS corrigida_por, c.corrigida_em,
       (SELECT count(*) FROM discursiva_apontamento AS a WHERE a.resposta = r.id) AS apontamentos
FROM discursiva_resposta AS r
JOIN v_discursiva AS d ON d.chave = r.discursiva
LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id;

-- v_discursiva_apontamento: migração 36, 40, 41
CREATE VIEW v_discursiva_apontamento AS
SELECT a.resposta, a.numero, a.tipo, a.categoria, a.titulo, a.trecho, a.inicio, a.fim,
       a.comentario, a.sugestao
FROM discursiva_apontamento AS a
JOIN v_discursiva_resposta AS r ON r.id = a.resposta;

-- v_discursiva_feita: migração 42
CREATE VIEW v_discursiva_feita AS
SELECT d.chave AS discursiva,
       (SELECT min(coalesce(c.corrigida_em, iif(r.conferida IS NOT NULL, r.enviada_em, NULL)))
        FROM discursiva_resposta AS r
        LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id
        WHERE r.discursiva = d.chave) AS feito_em,
       EXISTS (SELECT 1 FROM discursiva_resposta AS r WHERE r.discursiva = d.chave) AS respondida
FROM discursiva AS d;

-- v_bateria_discursiva: migração 42
CREATE VIEW v_bateria_discursiva AS
SELECT bd.bateria, bd.ordem, bd.discursiva, d.tipo, d.titulo, bd.valor_centesimos / 100.0 AS valor,
       u.estado, u.veredito, u.nota, u.nota_max, f.feito_em
FROM bateria_discursiva AS bd
JOIN bateria AS b ON b.chave = bd.bateria AND b.excluido_em IS NULL
JOIN v_discursiva AS d ON d.chave = bd.discursiva
JOIN v_discursiva_feita AS f ON f.discursiva = bd.discursiva
LEFT JOIN v_discursiva_resposta AS u ON u.discursiva = bd.discursiva AND u.numero =
    (SELECT max(numero) FROM discursiva_resposta WHERE discursiva = bd.discursiva);

-- v_simulado_discursiva: migração 42
CREATE VIEW v_simulado_discursiva AS
SELECT sd.simulado, sd.ordem, sd.discursiva, d.tipo, d.titulo, sd.valor_centesimos / 100.0 AS valor
FROM simulado_discursiva AS sd
JOIN simulado AS s ON s.chave = sd.simulado AND s.excluido_em IS NULL
JOIN v_discursiva AS d ON d.chave = sd.discursiva;

-- v_simulado_sessao_discursiva: migração 43
CREATE VIEW v_simulado_sessao_discursiva AS
SELECT ss.id AS sessao, sd.discursiva, sd.ordem, sd.valor_centesimos, r.id AS resposta,
       CASE WHEN r.id IS NULL THEN 'branco'
            WHEN r.conferida IS NOT NULL THEN 'conferida'
            WHEN c.resposta IS NOT NULL THEN 'corrigida'
            ELSE 'pendente' END AS estado,
       CASE WHEN r.id IS NULL THEN 0
            WHEN r.conferida IS NOT NULL THEN iif(r.conferida = 'certa', sd.valor_centesimos, 0)
            WHEN c.resposta IS NULL THEN NULL
            WHEN c.nota_max > 0 THEN sd.valor_centesimos * c.nota / c.nota_max
            WHEN c.veredito = 'certa' THEN sd.valor_centesimos
            WHEN c.veredito = 'parcial' THEN sd.valor_centesimos / 2
            ELSE 0 END AS pontos
FROM simulado_sessao AS ss
JOIN simulado_discursiva AS sd ON sd.simulado = ss.simulado
LEFT JOIN discursiva_resposta AS r ON r.sessao = ss.id AND r.discursiva = sd.discursiva
LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id
WHERE ss.entregue_em IS NOT NULL;

-- v_simulado_sessao: migração 5, 10, 18, 31, 43
CREATE VIEW v_simulado_sessao AS
SELECT ss.id AS sessao, ss.simulado, s.titulo, ss.iniciada_em, ss.entregue_em, ss.entregue_por,
       date(ss.entregue_em, (SELECT desvio FROM v_virada)) AS dia, ss.acertos, ss.erros, ss.brancas,
       ss.acertos + ss.erros + ss.brancas AS questoes,
       ss.nota_centesimos + coalesce(d.pontos, 0) AS nota_centesimos, ss.maximo_centesimos,
       ss.minimo_centesimos,
       round(100.0 * (ss.nota_centesimos + coalesce(d.pontos, 0))
             / nullif(ss.maximo_centesimos, 0), 1) AS pct_nota,
       iif(coalesce(d.aguardando, 0) > 0, NULL,
           ss.nota_centesimos + coalesce(d.pontos, 0) >= ss.minimo_centesimos) AS passou_minimo,
       ss.versao_calculo, ss.segundos, ss.nota_centesimos AS objetivas_centesimos,
       coalesce(d.aguardando, 0) AS discursivas_aguardando
FROM simulado_sessao AS ss
CROSS JOIN simulado AS s ON s.chave = ss.simulado
LEFT JOIN (SELECT sessao, coalesce(sum(pontos), 0) AS pontos,
                  count(*) FILTER (WHERE estado = 'pendente') AS aguardando
           FROM v_simulado_sessao_discursiva GROUP BY sessao) AS d ON d.sessao = ss.id
WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL;

-- v_simulado: migração 5, 10, 18, 30, 43
CREATE VIEW v_simulado AS
SELECT s.chave, s.titulo, s.prevista_em, s.duracao_min,
       (SELECT count(*) FROM simulado_questao AS q WHERE q.simulado = s.chave) AS questoes,
       coalesce((SELECT sum(q.valor_centesimos) FROM simulado_questao AS q
                 WHERE q.simulado = s.chave), 0)
       + coalesce((SELECT sum(d.valor_centesimos) FROM simulado_discursiva AS d
                   WHERE d.simulado = s.chave), 0) AS maximo_centesimos,
       s.minimo_centesimos,
       -- Completo: cada matéria do cargo com questões previstas tem exatamente esse número nele.
       (SELECT count(*) FROM item AS i
        WHERE i.cargo = s.cargo AND i.pai IS NULL AND i.questoes IS NOT NULL)
       = (SELECT count(*)
          FROM (SELECT q.materia, count(*) AS n FROM simulado_questao AS q
                WHERE q.simulado = s.chave GROUP BY q.materia) AS m
          JOIN item AS i ON i.chave = m.materia
          WHERE m.n = i.questoes) AS completo,
       (SELECT count(*) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL AND x.entregue_em IS NOT NULL)
           AS entregues,
       (SELECT max(x.id) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL AND x.entregue_em IS NULL)
           AS sessao_aberta,
       (SELECT max(x.entregue_em) FROM simulado_sessao AS x
        WHERE x.simulado = s.chave AND x.descartada_em IS NULL) AS ultima_entrega,
       s.autor, l.chave AS lote, s.criado_em, s.alterado_em,
       (SELECT count(*) FROM simulado_discursiva AS d WHERE d.simulado = s.chave) AS discursivas
FROM simulado AS s
LEFT JOIN ia_lote AS l ON l.id = s.lote
WHERE s.excluido_em IS NULL
  AND EXISTS (SELECT 1 FROM simulado_questao AS q WHERE q.simulado = s.chave);

-- v_mudanca: migração 19, 46
CREATE VIEW v_mudanca AS
SELECT m.id, m.instante, m.ator, m.cargo, m.dominio, m.chave, m.acao,
       iif(t.id IS NOT NULL,
           json_object('tentativa', t.id, 'certa', t.certa, 'contexto', t.contexto,
                       'bateria', t.bateria, 'sessao', t.sessao),
           m.detalhe) AS detalhe
FROM mudanca AS m
LEFT JOIN tentativa AS t
    ON m.dominio = 'questao' AND m.acao = 'respondeu' AND t.id = m.detalhe ->> '$.tentativa';

-- v_personalizacao: migração 49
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

-- v_meta_simulado: migração 22, 49
CREATE VIEW v_meta_simulado AS
SELECT c.chave AS cargo, CAST(p.valor AS INTEGER) AS meta_centesimos, p.origem = 'padrao' AS padrao,
       c.nota_minima_centesimos AS minimo_centesimos
FROM cargo AS c, v_personalizacao AS p
WHERE c.chave = (SELECT cargo FROM v_escopo) AND p.chave = 'meta.simulado.centesimos'
  AND p.alvo = '';

-- v_consistencia: migração 22, 26, 31, 49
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

-- v_bloco_item_todos: migração 39, 40, 42, 50
CREATE VIEW v_bloco_item_todos AS
SELECT cm.cargo, cm.data, cm.bloco, 'material' AS tipo, cm.material AS chave,
       mf.estudado_em AS feito_em, 0 AS aguardando
FROM crono_bloco_material_todos AS cm
JOIN material AS m ON m.chave = cm.material AND m.excluido_em IS NULL
LEFT JOIN material_feito AS mf ON mf.material = cm.material
UNION ALL
SELECT cb.cargo, cb.data, cb.bloco, 'bateria', cb.bateria,
       CASE WHEN coalesce(r.feitas, 0) < coalesce(r.questoes, 0) OR d.faltam > 0 THEN NULL
            WHEN r.ultima_em IS NULL THEN d.ultima_em
            WHEN d.ultima_em IS NULL THEN r.ultima_em
            ELSE max(r.ultima_em, d.ultima_em) END,
       coalesce(d.aguardando, 0) > 0
FROM crono_bloco_bateria_todos AS cb
JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
LEFT JOIN (SELECT bd.bateria, count(*) FILTER (WHERE f.feito_em IS NULL) AS faltam,
                  count(*) FILTER (WHERE f.feito_em IS NULL AND f.respondida) AS aguardando,
                  max(f.feito_em) AS ultima_em
           FROM bateria_discursiva AS bd
           JOIN discursiva AS x ON x.chave = bd.discursiva AND x.excluido_em IS NULL
           JOIN v_discursiva_feita AS f ON f.discursiva = bd.discursiva
           GROUP BY bd.bateria) AS d ON d.bateria = cb.bateria
WHERE r.bateria IS NOT NULL OR d.bateria IS NOT NULL
UNION ALL
SELECT cd.cargo, cd.data, cd.bloco, 'discursiva', cd.discursiva, f.feito_em, f.respondida
FROM crono_bloco_discursiva_todos AS cd
JOIN discursiva AS x ON x.chave = cd.discursiva AND x.excluido_em IS NULL
JOIN v_discursiva_feita AS f ON f.discursiva = cd.discursiva
UNION ALL
SELECT b.cargo, b.data, b.chave, 'simulado', b.simulado,
       (SELECT min(s.entregue_em) FROM simulado_sessao AS s
        WHERE s.simulado = b.simulado AND s.entregue_em IS NOT NULL
          AND s.descartada_em IS NULL), 0
FROM crono_bloco_todos AS b
JOIN simulado_todos AS st ON st.chave = b.simulado AND st.excluido_em IS NULL
WHERE b.simulado IS NOT NULL
UNION ALL
-- As notas da revisão: as ligadas a um tópico do bloco ou abaixo dele (as que a tela mostra),
-- revisadas no dia de estudo do bloco ou depois.
SELECT p.cargo, p.data, p.bloco, 'nota', p.nota,
       (SELECT min(r.revisada_em) FROM nota_revisao AS r
        WHERE r.nota = p.nota AND date(r.revisada_em, (SELECT desvio FROM v_virada)) >= p.data),
       0
FROM (SELECT DISTINCT bi.cargo, bi.data, bi.bloco, ni.nota
      FROM crono_bloco_item_todos AS bi
      JOIN crono_bloco_todos AS b
        ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
      JOIN item_ancestral AS a ON a.ancestral = bi.item
      JOIN nota_item AS ni ON ni.item = a.item
      JOIN nota AS n ON n.chave = ni.nota AND n.excluido_em IS NULL) AS p
UNION ALL
-- Os objetivos: o do dono ('objetivo') e o do agente ('objetivo_agente'), feitos quando a quantidade
-- chega à meta (a caixa é a meta 1), no instante da última mudança.
SELECT t.cargo, t.data, t.bloco, iif(t.conclui = 'agente', 'objetivo_agente', 'objetivo'), t.chave,
       iif(coalesce(f.quantidade, 0) >= coalesce(t.meta, 1), f.atualizado_em, NULL), 0
FROM crono_tarefa_todos AS t
LEFT JOIN crono_tarefa_feito_todos AS f
       ON f.cargo = t.cargo AND f.data = t.data AND f.bloco = t.bloco AND f.tarefa = t.chave;

-- crono_bloco_andamento: migração 39, 50
CREATE VIEW crono_bloco_andamento AS
SELECT data, bloco, itens, feitos, aguardando, ultimo_em, cargo, agente
FROM crono_bloco_andamento_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- v_bloco: migração 2, 18, 23, 26, 27, 39, 50
CREATE VIEW v_bloco AS
SELECT b.data, b.chave AS bloco, b.ordem, b.tipo, b.titulo, b.inicio, b.minutos, b.principal,
       b.adicional,
       (SELECT iif(count(*) = 1, min(x.materia), NULL)
        FROM (SELECT DISTINCT m.chave AS materia
              FROM crono_bloco_item AS bi
              JOIN item AS m
                ON m.chave = coalesce((SELECT a.materia FROM item_arvore AS a
                                       WHERE a.item = bi.item),
                                      (SELECT x.chave FROM item AS x
                                       WHERE x.pai IS NULL AND bi.item > x.chave || '/'
                                         AND bi.item < x.chave || '0'))
              WHERE bi.data = b.data AND bi.bloco = b.chave) AS x) AS materia,
       f.concluido_em,
       CASE WHEN f.concluido_em IS NOT NULL THEN 'concluido'
            WHEN b.data >= (SELECT hoje FROM v_virada) THEN 'planejado'
            WHEN (SELECT min(o.data || '/' || o.bloco) FROM crono_bloco_origem AS o WHERE o.origem_data = b.data AND o.origem_bloco = b.chave) IS NOT NULL THEN 'replanejado'
            WHEN EXISTS (SELECT 1 FROM crono_bloco_descarte AS dc WHERE dc.data = b.data AND dc.bloco = b.chave) THEN 'descartado'
            WHEN an.agente > 0 AND an.feitos + an.aguardando + an.agente = an.itens THEN 'aguardando_agente'
            WHEN an.aguardando > 0 AND an.feitos + an.aguardando = an.itens THEN 'aguardando_correcao'
            WHEN b.adicional THEN 'nao_feito'
            ELSE 'atrasado'
       END AS situacao,
       (SELECT min(o.data || '/' || o.bloco) FROM crono_bloco_origem AS o WHERE o.origem_data = b.data AND o.origem_bloco = b.chave) AS destino,
       (SELECT count(*) FROM crono_tarefa AS t WHERE t.data = b.data AND t.bloco = b.chave)
           AS tarefas,
       (SELECT coalesce(sum(coalesce(tf.quantidade, 0) >= coalesce(t.meta, 1)), 0)
        FROM crono_tarefa AS t
        LEFT JOIN crono_tarefa_feito AS tf
               ON tf.data = t.data AND tf.bloco = t.bloco AND tf.tarefa = t.chave
        WHERE t.data = b.data AND t.bloco = b.chave) AS tarefas_feitas,
       (SELECT coalesce(sum(s.questoes), 0)
        FROM crono_bloco_bateria AS cb
        JOIN bateria AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
        JOIN resumo_bateria AS s ON s.bateria = cb.bateria
        WHERE cb.data = b.data AND cb.bloco = b.chave) AS questoes_previstas,
       (SELECT coalesce(sum(s.feitas), 0)
        FROM crono_bloco_bateria AS cb
        JOIN bateria AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
        JOIN resumo_bateria AS s ON s.bateria = cb.bateria
        WHERE cb.data = b.data AND cb.bloco = b.chave) AS questoes_feitas,
       (SELECT count(*) FROM sessao_foco AS sf WHERE sf.bloco_data = b.data AND sf.bloco = b.chave)
           AS sessoes,
       (SELECT coalesce(sum(sf.segundos), 0) FROM sessao_foco AS sf
        WHERE sf.bloco_data = b.data AND sf.bloco = b.chave) AS segundos_foco,
       coalesce(an.itens, 0) AS itens, coalesce(an.feitos, 0) AS itens_feitos,
       coalesce(an.aguardando, 0) AS itens_aguardando, f.por AS concluido_por,
       coalesce(an.agente, 0) AS itens_agente
FROM crono_bloco AS b
LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave
LEFT JOIN crono_bloco_andamento AS an ON an.data = b.data AND an.bloco = b.chave;

-- ---- Os gatilhos (218) -------------------------------------------------------

-- tentativa_imutavel: migração 5
CREATE TRIGGER tentativa_imutavel BEFORE UPDATE ON tentativa
WHEN NEW.id IS NOT OLD.id OR NEW.questao IS NOT OLD.questao OR NEW.versao IS NOT OLD.versao
     OR NEW.numero IS NOT OLD.numero OR NEW.resposta IS NOT OLD.resposta
     OR NEW.certa IS NOT OLD.certa OR NEW.segundos IS NOT OLD.segundos
     OR NEW.contexto IS NOT OLD.contexto OR NEW.bateria IS NOT OLD.bateria
     OR NEW.sessao IS NOT OLD.sessao OR NEW.respondida_em IS NOT OLD.respondida_em
BEGIN
    SELECT RAISE(ABORT, 'uma tentativa não muda: só a dificuldade percebida se grava depois');
END;

-- tentativa_permanente: migração 5
CREATE TRIGGER tentativa_permanente BEFORE DELETE ON tentativa
BEGIN
    SELECT RAISE(ABORT, 'uma tentativa não se apaga: o histórico é permanente');
END;

-- mudanca_permanente: migração 19
CREATE TRIGGER mudanca_permanente BEFORE DELETE ON mudanca
BEGIN
    SELECT RAISE(ABORT, 'o diário de mudanças é permanente: nenhuma linha sai');
END;

-- diario_marcacao_inclui: migração 19
CREATE TRIGGER diario_marcacao_inclui AFTER INSERT ON marcacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, 'marcou', json_object('em', NEW.concluido_em));
END;

-- diario_marcacao_altera: migração 19
CREATE TRIGGER diario_marcacao_altera AFTER UPDATE ON marcacao
WHEN NOT diario_quieto() AND NEW.concluido_em IS NOT OLD.concluido_em
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'edital', NEW.item, 'marcou', json_object('em', NEW.concluido_em));
END;

-- diario_marcacao_apaga: migração 19
CREATE TRIGGER diario_marcacao_apaga AFTER DELETE ON marcacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE OLD.item > c.chave || '/' AND OLD.item < c.chave || '0'),
            'edital', OLD.item, 'desmarcou');
END;

-- diario_bloco_feito_inclui: migração 19
CREATE TRIGGER diario_bloco_feito_inclui AFTER INSERT ON crono_bloco_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco, 'concluiu',
            json_object('em', NEW.concluido_em));
END;

-- diario_bloco_feito_altera: migração 19
CREATE TRIGGER diario_bloco_feito_altera AFTER UPDATE ON crono_bloco_feito_todos
WHEN NOT diario_quieto() AND NEW.concluido_em IS NOT OLD.concluido_em
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco, 'concluiu',
            json_object('em', NEW.concluido_em));
END;

-- diario_bloco_feito_apaga: migração 19
CREATE TRIGGER diario_bloco_feito_apaga AFTER DELETE ON crono_bloco_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), OLD.cargo,
            'cronograma', OLD.data || '/' || OLD.bloco, 'reabriu');
END;

-- diario_tarefa_feito_inclui: migração 19
CREATE TRIGGER diario_tarefa_feito_inclui AFTER INSERT ON crono_tarefa_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco || '/' || NEW.tarefa, 'marcou',
            json_object('quantidade', NEW.quantidade, 'por', NEW.por));
END;

-- diario_tarefa_feito_altera: migração 19
CREATE TRIGGER diario_tarefa_feito_altera AFTER UPDATE ON crono_tarefa_feito_todos
WHEN NOT diario_quieto() AND (NEW.quantidade IS NOT OLD.quantidade OR NEW.por IS NOT OLD.por
                              OR NEW.nota IS NOT OLD.nota)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco || '/' || NEW.tarefa, 'marcou',
            json_object('quantidade', NEW.quantidade, 'por', NEW.por));
END;

-- diario_tarefa_feito_apaga: migração 19
CREATE TRIGGER diario_tarefa_feito_apaga AFTER DELETE ON crono_tarefa_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), OLD.cargo,
            'cronograma', OLD.data || '/' || OLD.bloco || '/' || OLD.tarefa, 'desmarcou');
END;

-- diario_topico_feito_inclui: migração 19
CREATE TRIGGER diario_topico_feito_inclui AFTER INSERT ON crono_bloco_item_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), NEW.cargo,
            'cronograma', NEW.data || '/' || NEW.bloco || '/' || NEW.item, 'revisou',
            json_object('em', NEW.feito_em));
END;

-- diario_topico_feito_apaga: migração 19
CREATE TRIGGER diario_topico_feito_apaga AFTER DELETE ON crono_bloco_item_feito_todos
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), OLD.cargo,
            'cronograma', OLD.data || '/' || OLD.bloco || '/' || OLD.item, 'desmarcou');
END;

-- diario_material_feito_inclui: migração 19
CREATE TRIGGER diario_material_feito_inclui AFTER INSERT ON material_feito WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM material AS m JOIN cargo AS c
                 ON m.item > c.chave || '/' AND m.item < c.chave || '0'
             WHERE m.chave = NEW.material),
            'material', NEW.material, 'estudou', json_object('em', NEW.estudado_em));
END;

-- diario_material_feito_altera: migração 19
CREATE TRIGGER diario_material_feito_altera AFTER UPDATE ON material_feito
WHEN NOT diario_quieto() AND NEW.estudado_em IS NOT OLD.estudado_em
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM material AS m JOIN cargo AS c
                 ON m.item > c.chave || '/' AND m.item < c.chave || '0'
             WHERE m.chave = NEW.material),
            'material', NEW.material, 'estudou', json_object('em', NEW.estudado_em));
END;

-- diario_material_feito_apaga: migração 19
CREATE TRIGGER diario_material_feito_apaga AFTER DELETE ON material_feito WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM material AS m JOIN cargo AS c
                 ON m.item > c.chave || '/' AND m.item < c.chave || '0'
             WHERE m.chave = OLD.material),
            'material', OLD.material, 'desmarcou');
END;

-- diario_material_inclui: migração 19
CREATE TRIGGER diario_material_inclui AFTER INSERT ON material WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'material', NEW.chave, 'criou');
END;

-- diario_material_altera: migração 19
CREATE TRIGGER diario_material_altera AFTER UPDATE ON material WHEN NOT diario_quieto()
    AND (NEW.excluido_em IS NULL) = (OLD.excluido_em IS NULL)
    AND (NEW.item IS NOT OLD.item OR NEW.tipo IS NOT OLD.tipo OR NEW.titulo IS NOT OLD.titulo
         OR NEW.link IS NOT OLD.link OR NEW.youtube IS NOT OLD.youtube
         OR NEW.segundos IS NOT OLD.segundos OR NEW.descricao IS NOT OLD.descricao
         OR NEW.ordem IS NOT OLD.ordem)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'material', NEW.chave, 'alterou');
END;

-- diario_material_lapide: migração 19
CREATE TRIGGER diario_material_lapide AFTER UPDATE ON material
WHEN NOT diario_quieto() AND (NEW.excluido_em IS NULL) <> (OLD.excluido_em IS NULL)
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE NEW.item > c.chave || '/' AND NEW.item < c.chave || '0'),
            'material', NEW.chave, iif(NEW.excluido_em IS NULL, 'restaurou', 'apagou'));
END;

-- diario_material_apaga: migração 19
CREATE TRIGGER diario_material_apaga AFTER DELETE ON material WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM cargo AS c
             WHERE OLD.item > c.chave || '/' AND OLD.item < c.chave || '0'),
            'material', OLD.chave, 'apagou');
END;

-- diario_nota_revisao_inclui: migração 19
CREATE TRIGGER diario_nota_revisao_inclui AFTER INSERT ON nota_revisao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = NEW.nota AND p.principal),
            'nota', NEW.nota, 'revisou',
            json_object('revisao', NEW.id, 'versao', NEW.versao, 'em', NEW.revisada_em));
END;

-- diario_nota_revisao_apaga: migração 19
CREATE TRIGGER diario_nota_revisao_apaga AFTER DELETE ON nota_revisao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = OLD.nota AND p.principal),
            'nota', OLD.nota, 'desmarcou', json_object('revisao', OLD.id));
END;

-- diario_nota_favorita_inclui: migração 19
CREATE TRIGGER diario_nota_favorita_inclui AFTER INSERT ON nota_favorita WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = NEW.nota AND p.principal),
            'nota', NEW.nota, 'favoritou');
END;

-- diario_nota_favorita_apaga: migração 19
CREATE TRIGGER diario_nota_favorita_apaga AFTER DELETE ON nota_favorita WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM nota_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.nota = OLD.nota AND p.principal),
            'nota', OLD.nota, 'desfavoritou');
END;

-- diario_tentativa_dificuldade: migração 19
CREATE TRIGGER diario_tentativa_dificuldade AFTER UPDATE ON tentativa
WHEN NOT diario_quieto() AND NEW.dificuldade IS NOT OLD.dificuldade
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            coalesce((SELECT cargo FROM bateria_todos WHERE chave = NEW.bateria),
                     (SELECT s.cargo FROM simulado_sessao AS x
                      JOIN simulado_todos AS s ON s.chave = x.simulado WHERE x.id = NEW.sessao),
                     (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                          ON p.item > c.chave || '/' AND p.item < c.chave || '0'
                      WHERE p.questao = NEW.questao AND p.principal)),
            'questao', NEW.questao, 'alterou',
            json_object('tentativa', NEW.id, 'dificuldade', NEW.dificuldade));
END;

-- diario_questao_marcada_inclui: migração 19
CREATE TRIGGER diario_questao_marcada_inclui AFTER INSERT ON questao_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.questao = NEW.questao AND p.principal),
            'questao', NEW.questao, 'marcou');
END;

-- diario_questao_marcada_apaga: migração 19
CREATE TRIGGER diario_questao_marcada_apaga AFTER DELETE ON questao_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                 ON p.item > c.chave || '/' AND p.item < c.chave || '0'
             WHERE p.questao = OLD.questao AND p.principal),
            'questao', OLD.questao, 'desmarcou');
END;

-- diario_simulado_inicia: migração 19
CREATE TRIGGER diario_simulado_inicia AFTER INSERT ON simulado_sessao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM simulado_todos WHERE chave = NEW.simulado),
            'simulado', NEW.simulado, 'iniciou', json_object('sessao', NEW.id));
END;

-- diario_simulado_entrega: migração 19
CREATE TRIGGER diario_simulado_entrega AFTER UPDATE ON simulado_sessao
WHEN NOT diario_quieto() AND OLD.entregue_em IS NULL AND NEW.entregue_em IS NOT NULL
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM simulado_todos WHERE chave = NEW.simulado),
            'simulado', NEW.simulado, 'concluiu',
            json_object('sessao', NEW.id, 'por', NEW.entregue_por,
                        'nota_centesimos', NEW.nota_centesimos));
END;

-- diario_simulado_descarta: migração 19
CREATE TRIGGER diario_simulado_descarta AFTER UPDATE ON simulado_sessao
WHEN NOT diario_quieto() AND OLD.descartada_em IS NULL AND NEW.descartada_em IS NOT NULL
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM simulado_todos WHERE chave = NEW.simulado),
            'simulado', NEW.simulado, 'reabriu', json_object('sessao', NEW.id));
END;

-- diario_configuracao_inclui: migração 19
CREATE TRIGGER diario_configuracao_inclui AFTER INSERT ON configuracao
WHEN NEW.chave <> 'app_aberto' AND (NEW.chave = 'cargo_ativo' OR NOT diario_quieto())
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            NEW.chave, iif(NEW.chave = 'cargo_ativo', 'ativou', 'alterou'),
            json_object('valor', NEW.valor));
END;

-- diario_configuracao_altera: migração 19
CREATE TRIGGER diario_configuracao_altera AFTER UPDATE ON configuracao
WHEN NEW.chave <> 'app_aberto' AND NEW.valor IS NOT OLD.valor
     AND (NEW.chave = 'cargo_ativo' OR NOT diario_quieto())
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            NEW.chave, iif(NEW.chave = 'cargo_ativo', 'ativou', 'alterou'),
            json_object('valor', NEW.valor));
END;

-- diario_configuracao_apaga: migração 19
CREATE TRIGGER diario_configuracao_apaga AFTER DELETE ON configuracao
WHEN OLD.chave <> 'app_aberto' AND NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            OLD.chave, 'apagou');
END;

-- item_arvore_inclui: migração 21
CREATE TRIGGER item_arvore_inclui AFTER INSERT ON item
BEGIN
    SELECT RAISE(ABORT, 'item sem o pai na árvore do edital')
    WHERE NEW.pai IS NOT NULL AND NOT EXISTS (SELECT 1 FROM item_arvore WHERE item = NEW.pai);
    INSERT INTO item_arvore (item, cargo, materia, assunto, nivel, pos, rotulo, topico)
    SELECT NEW.chave, NEW.cargo, coalesce(p.materia, NEW.chave),
           iif(p.item IS NULL, NULL, iif(p.nivel = 1, NEW.chave, p.assunto)),
           coalesce(p.nivel, 0) + 1,
           iif(p.item IS NULL, '', p.pos || '.') || printf('%05d', NEW.ordem),
           iif(p.item IS NULL OR p.nivel = 1, NEW.nome, p.rotulo || ' › ' || NEW.nome),
           NOT EXISTS (SELECT 1 FROM item WHERE pai = NEW.chave)
    FROM (SELECT 1) LEFT JOIN item_arvore AS p ON p.item = NEW.pai;
    UPDATE item_arvore SET topico = 0 WHERE item = NEW.pai AND topico;
    INSERT INTO item_ancestral (item, ancestral, distancia)
    SELECT NEW.chave, NEW.chave, 0
    UNION ALL
    SELECT NEW.chave, ancestral, distancia + 1 FROM item_ancestral WHERE item = NEW.pai;
    -- As questões já ligadas a ele (a reimportação do edital recria os itens): os pares dos
    -- ancestrais dele (questao_ancestral, abaixo).
    INSERT OR IGNORE INTO questao_ancestral (ancestral, questao)
    SELECT a.ancestral, qi.questao
    FROM questao_item AS qi
    JOIN item_ancestral AS a ON a.item = NEW.chave
    WHERE qi.item = NEW.chave;
END;

-- item_arvore_apaga: migração 21
CREATE TRIGGER item_arvore_apaga AFTER DELETE ON item
BEGIN
    DELETE FROM item_arvore WHERE item = OLD.chave;
    DELETE FROM item_ancestral WHERE item = OLD.chave;
    UPDATE item_arvore SET topico = 1
    WHERE item = OLD.pai AND NOT topico AND NOT EXISTS (SELECT 1 FROM item WHERE pai = OLD.pai);
    -- Os pares que dependiam dele: os do próprio item e, das questões ligadas a ele, os que
    -- nenhuma outra ligação alcança (depois de tirar os ancestrais dele, acima).
    DELETE FROM questao_ancestral WHERE ancestral = OLD.chave;
    DELETE FROM questao_ancestral
    WHERE questao IN (SELECT questao FROM questao_item WHERE item = OLD.chave)
      AND NOT EXISTS (SELECT 1 FROM questao_item AS qi
                      JOIN item_ancestral AS a ON a.item = qi.item
                      WHERE qi.questao = questao_ancestral.questao
                        AND a.ancestral = questao_ancestral.ancestral);
END;

-- item_arvore_move: migração 21
CREATE TRIGGER item_arvore_move BEFORE UPDATE OF chave, cargo, pai, ordem ON item
WHEN NEW.chave IS NOT OLD.chave OR NEW.cargo IS NOT OLD.cargo OR NEW.pai IS NOT OLD.pai
  OR NEW.ordem IS NOT OLD.ordem
BEGIN
    SELECT RAISE(ABORT, 'a árvore do edital só muda pela importação, que reescreve o cargo');
END;

-- item_arvore_nome: migração 21
CREATE TRIGGER item_arvore_nome AFTER UPDATE OF nome ON item WHEN NEW.nome IS NOT OLD.nome
BEGIN
    UPDATE item_arvore
    SET rotulo = (SELECT group_concat(i.nome, ' › ' ORDER BY x.nivel)
                  FROM item_ancestral AS a
                  JOIN item_arvore AS x ON x.item = a.ancestral
                  JOIN item AS i ON i.chave = a.ancestral
                  WHERE a.item = item_arvore.item AND (x.nivel >= 2 OR item_arvore.nivel = 1))
    WHERE item IN (SELECT item FROM item_ancestral WHERE ancestral = NEW.chave);
END;

-- questao_ancestral_inclui: migração 21
CREATE TRIGGER questao_ancestral_inclui AFTER INSERT ON questao_item
BEGIN
    INSERT OR IGNORE INTO questao_ancestral (ancestral, questao)
    SELECT ancestral, NEW.questao FROM item_ancestral WHERE item = NEW.item;
END;

-- questao_ancestral_apaga: migração 21
CREATE TRIGGER questao_ancestral_apaga AFTER DELETE ON questao_item
BEGIN
    DELETE FROM questao_ancestral
    WHERE questao = OLD.questao
      AND ancestral IN (SELECT ancestral FROM item_ancestral WHERE item = OLD.item)
      AND NOT EXISTS (SELECT 1 FROM questao_item AS qi
                      JOIN item_ancestral AS a ON a.item = qi.item
                      WHERE qi.questao = OLD.questao AND a.ancestral = questao_ancestral.ancestral);
END;

-- questao_ancestral_muda: migração 21
CREATE TRIGGER questao_ancestral_muda AFTER UPDATE OF questao, item ON questao_item
WHEN NEW.questao IS NOT OLD.questao OR NEW.item IS NOT OLD.item
BEGIN
    DELETE FROM questao_ancestral
    WHERE questao = OLD.questao
      AND ancestral IN (SELECT ancestral FROM item_ancestral WHERE item = OLD.item)
      AND NOT EXISTS (SELECT 1 FROM questao_item AS qi
                      JOIN item_ancestral AS a ON a.item = qi.item
                      WHERE qi.questao = OLD.questao AND a.ancestral = questao_ancestral.ancestral);
    INSERT OR IGNORE INTO questao_ancestral (ancestral, questao)
    SELECT ancestral, NEW.questao FROM item_ancestral WHERE item = NEW.item;
END;

-- resumo_questao_muda: migração 26
CREATE TRIGGER resumo_questao_muda AFTER UPDATE OF estado, excluido_em, origem ON questao
WHEN ((OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
      IS NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL))
     OR (NEW.estado = 'validada' AND NEW.excluido_em IS NULL AND NEW.origem IS NOT OLD.origem)
BEGIN
    -- Sai: de cada item acima dele, do principal, dos cargos e das semanas das matérias.
    UPDATE resumo_item
    SET questoes = resumo_item.questoes - 1, feitas = resumo_item.feitas - (r.questao IS NOT NULL),
        primeiras = resumo_item.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_item.primeiras_certas - coalesce(r.primeira_certa, 0),
        tentativas = resumo_item.tentativas - coalesce(r.tentativas, 0),
        acertos = resumo_item.acertos - coalesce(r.acertos, 0),
        ultima_em = iif(r.ultima_em IS NOT NULL AND resumo_item.ultima_em = r.ultima_em,
                        (SELECT max(x.ultima_em)
                         FROM questao_ancestral AS qa
                         JOIN questao AS o ON o.chave = qa.questao AND o.estado = 'validada'
                                          AND o.excluido_em IS NULL AND o.origem = OLD.origem
                         JOIN resumo_questao AS x ON x.questao = qa.questao
                         WHERE qa.ancestral = resumo_item.item AND qa.questao <> OLD.chave),
                        resumo_item.ultima_em)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = OLD.chave
    WHERE OLD.estado = 'validada' AND OLD.excluido_em IS NULL AND resumo_item.origem = OLD.origem
      AND resumo_item.item IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
    UPDATE resumo_principal
    SET questoes = resumo_principal.questoes - 1, feitas = resumo_principal.feitas
        - (r.questao IS NOT NULL),
        primeiras = resumo_principal.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_principal.primeiras_certas - coalesce(r.primeira_certa, 0),
        erradas = resumo_principal.erradas - coalesce(r.ultima_certa = 0, 0)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = OLD.chave
    WHERE OLD.estado = 'validada' AND OLD.excluido_em IS NULL
      AND resumo_principal.origem = OLD.origem
      AND resumo_principal.item IN (SELECT item FROM questao_item
                                    WHERE questao = OLD.chave AND principal);
    -- Entra.
    INSERT INTO resumo_item (item, origem, questoes, feitas, primeiras, primeiras_certas,
                             tentativas, acertos, ultima_em)
    SELECT qa.ancestral, NEW.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.tentativas, 0), coalesce(r.acertos, 0),
           r.ultima_em
    FROM questao_ancestral AS qa
    LEFT JOIN resumo_questao AS r ON r.questao = qa.questao
    WHERE qa.questao = NEW.chave AND NEW.estado = 'validada' AND NEW.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_item.questoes + 1, feitas = resumo_item.feitas + excluded.feitas,
        primeiras = resumo_item.primeiras + excluded.primeiras,
        primeiras_certas = resumo_item.primeiras_certas + excluded.primeiras_certas,
        tentativas = resumo_item.tentativas + excluded.tentativas, acertos = resumo_item.acertos
            + excluded.acertos,
        ultima_em = iif(resumo_item.ultima_em IS NULL
            OR excluded.ultima_em > resumo_item.ultima_em, excluded.ultima_em,
                        resumo_item.ultima_em);
    INSERT INTO resumo_principal (item, origem, questoes, feitas, primeiras, primeiras_certas,
                                  erradas)
    SELECT p.item, NEW.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.ultima_certa = 0, 0)
    FROM questao_item AS p
    LEFT JOIN resumo_questao AS r ON r.questao = p.questao
    WHERE p.questao = NEW.chave AND p.principal AND NEW.estado = 'validada'
      AND NEW.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_principal.questoes + 1, feitas = resumo_principal.feitas
        + excluded.feitas,
        primeiras = resumo_principal.primeiras + excluded.primeiras,
        primeiras_certas = resumo_principal.primeiras_certas + excluded.primeiras_certas,
        erradas = resumo_principal.erradas + excluded.erradas;
    -- O cargo e a semana: só quando a questão passa a contar ou deixa de contar.
    UPDATE resumo_cargo
    SET questoes = resumo_cargo.questoes + iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL,
        1, -1),
        feitas = resumo_cargo.feitas + iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL, 1,
            -1)
                          * (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_cargo.primeiras_certas
                           + iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL, 1, -1)
                             * coalesce(r.primeira_certa, 0),
        respostas = resumo_cargo.respostas + iif(NEW.estado = 'validada'
            AND NEW.excluido_em IS NULL, 1, -1)
                                * coalesce(r.tentativas, 0)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = NEW.chave
    WHERE (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
          IS NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL)
      AND resumo_cargo.cargo IN (
          SELECT substr(ancestral, 1, instr(ancestral, '/')
                                      + instr(substr(ancestral, instr(ancestral, '/') + 1), '/')
                                      - 1)
          FROM questao_ancestral WHERE questao = NEW.chave);
    INSERT INTO resumo_cargo (cargo, questoes, feitas, primeiras_certas, respostas)
    SELECT DISTINCT substr(qa.ancestral, 1, instr(qa.ancestral, '/')
                           + instr(substr(qa.ancestral, instr(qa.ancestral, '/') + 1), '/') - 1),
           1, r.primeira_certa IS NOT NULL, coalesce(r.primeira_certa, 0),
           coalesce(r.tentativas, 0)
    FROM questao_ancestral AS qa
    LEFT JOIN resumo_questao AS r ON r.questao = qa.questao
    WHERE qa.questao = NEW.chave AND NEW.estado = 'validada' AND NEW.excluido_em IS NULL
      AND NOT (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
    ON CONFLICT (cargo) DO NOTHING;
    UPDATE resumo_semana
    SET todas = resumo_semana.todas + s.sinal * s.todas,
        todas_certas = resumo_semana.todas_certas + s.sinal * s.todas_certas,
        primeiras = resumo_semana.primeiras + s.sinal * s.primeiras,
        primeiras_certas = resumo_semana.primeiras_certas + s.sinal * s.primeiras_certas,
        simulados = resumo_semana.simulados + s.sinal * s.simulados,
        simulados_certas = resumo_semana.simulados_certas + s.sinal * s.simulados_certas
    FROM (SELECT qa.ancestral AS materia, w.semana, w.todas, w.todas_certas, w.primeiras,
                 w.primeiras_certas, w.simulados, w.simulados_certas,
                 iif(NEW.estado = 'validada' AND NEW.excluido_em IS NULL, 1, -1) AS sinal
          FROM questao_ancestral AS qa
          JOIN item_arvore AS a ON a.item = qa.ancestral AND a.nivel = 1
          CROSS JOIN (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                                  'weekday 1') AS semana,
                             count(*) AS todas, sum(t.certa) AS todas_certas,
                             count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                             coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0)
                                 AS primeiras_certas,
                             count(*) FILTER (WHERE t.contexto = 'simulado') AS simulados,
                             coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
                                 AS simulados_certas
                      FROM tentativa AS t WHERE t.questao = NEW.chave GROUP BY 1) AS w
          WHERE qa.questao = NEW.chave) AS s
    WHERE (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
          IS NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL)
      AND resumo_semana.materia = s.materia AND resumo_semana.semana = s.semana;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT qa.ancestral, w.semana, w.todas, w.todas_certas, w.primeiras, w.primeiras_certas,
           w.simulados, w.simulados_certas
    FROM questao_ancestral AS qa
    JOIN item_arvore AS a ON a.item = qa.ancestral AND a.nivel = 1
    CROSS JOIN (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                            'weekday 1') AS semana,
                       count(*) AS todas, sum(t.certa) AS todas_certas,
                       count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                       coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                       count(*) FILTER (WHERE t.contexto = 'simulado') AS simulados,
                       coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
                           AS simulados_certas
                FROM tentativa AS t WHERE t.questao = NEW.chave GROUP BY 1) AS w
    WHERE qa.questao = NEW.chave AND NEW.estado = 'validada' AND NEW.excluido_em IS NULL
      AND NOT (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
    ON CONFLICT (materia, semana) DO NOTHING;
    DELETE FROM resumo_item
    WHERE questoes = 0
        AND item IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
    DELETE FROM resumo_principal
    WHERE questoes = 0 AND item IN (SELECT item FROM questao_item WHERE questao = OLD.chave);
    DELETE FROM resumo_cargo WHERE questoes = 0;
    DELETE FROM resumo_semana
    WHERE todas = 0
      AND materia IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
END;

-- resumo_ancestral_inclui: migração 26
CREATE TRIGGER resumo_ancestral_inclui AFTER INSERT ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item (item, origem, questoes, feitas, primeiras, primeiras_certas,
                             tentativas, acertos, ultima_em)
    SELECT NEW.ancestral, q.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.tentativas, 0), coalesce(r.acertos, 0),
           r.ultima_em
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = NEW.questao
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_item.questoes + 1, feitas = resumo_item.feitas + excluded.feitas,
        primeiras = resumo_item.primeiras + excluded.primeiras,
        primeiras_certas = resumo_item.primeiras_certas + excluded.primeiras_certas,
        tentativas = resumo_item.tentativas + excluded.tentativas, acertos = resumo_item.acertos
            + excluded.acertos,
        ultima_em = iif(resumo_item.ultima_em IS NULL
            OR excluded.ultima_em > resumo_item.ultima_em, excluded.ultima_em,
                        resumo_item.ultima_em);
    INSERT INTO resumo_cargo (cargo, questoes, feitas, primeiras_certas, respostas)
    SELECT c.cargo, 1, r.primeira_certa IS NOT NULL, coalesce(r.primeira_certa, 0),
           coalesce(r.tentativas, 0)
    FROM (SELECT substr(NEW.ancestral, 1, instr(NEW.ancestral, '/')
                        + instr(substr(NEW.ancestral, instr(NEW.ancestral, '/') + 1), '/') - 1)
                     AS cargo) AS c
    LEFT JOIN resumo_questao AS r ON r.questao = NEW.questao
    WHERE NOT EXISTS (SELECT 1 FROM questao_ancestral AS x
                      WHERE x.questao = NEW.questao AND x.ancestral <> NEW.ancestral
                        AND x.ancestral > c.cargo || '/' AND x.ancestral < c.cargo || '0')
    ON CONFLICT (cargo) DO UPDATE
    SET questoes = resumo_cargo.questoes + 1, feitas = resumo_cargo.feitas + excluded.feitas,
        primeiras_certas = resumo_cargo.primeiras_certas + excluded.primeiras_certas,
        respostas = resumo_cargo.respostas + excluded.respostas;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT NEW.ancestral, date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                               'weekday 1'),
           count(*), sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
           count(*) FILTER (WHERE t.contexto = 'simulado'),
           coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
    FROM tentativa AS t
    WHERE t.questao = NEW.questao
      AND EXISTS (SELECT 1 FROM item_arvore WHERE item = NEW.ancestral AND nivel = 1)
    GROUP BY 2
    ON CONFLICT (materia, semana) DO UPDATE
    SET todas = resumo_semana.todas + excluded.todas, todas_certas = resumo_semana.todas_certas
        + excluded.todas_certas,
        primeiras = resumo_semana.primeiras + excluded.primeiras,
        primeiras_certas = resumo_semana.primeiras_certas + excluded.primeiras_certas,
        simulados = resumo_semana.simulados + excluded.simulados,
        simulados_certas = resumo_semana.simulados_certas + excluded.simulados_certas;
END;

-- resumo_ancestral_apaga: migração 26
CREATE TRIGGER resumo_ancestral_apaga AFTER DELETE ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    UPDATE resumo_item
    SET questoes = resumo_item.questoes - 1, feitas = resumo_item.feitas - (r.questao IS NOT NULL),
        primeiras = resumo_item.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_item.primeiras_certas - coalesce(r.primeira_certa, 0),
        tentativas = resumo_item.tentativas - coalesce(r.tentativas, 0),
        acertos = resumo_item.acertos - coalesce(r.acertos, 0),
        ultima_em = iif(r.ultima_em IS NOT NULL AND resumo_item.ultima_em = r.ultima_em,
                        (SELECT max(x.ultima_em)
                         FROM questao_ancestral AS qa
                         JOIN questao AS o ON o.chave = qa.questao AND o.estado = 'validada'
                                          AND o.excluido_em IS NULL AND o.origem = q.origem
                         JOIN resumo_questao AS x ON x.questao = qa.questao
                         WHERE qa.ancestral = OLD.ancestral AND qa.questao <> OLD.questao),
                        resumo_item.ultima_em)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = OLD.questao AND resumo_item.item = OLD.ancestral
      AND resumo_item.origem = q.origem;
    DELETE FROM resumo_item WHERE item = OLD.ancestral AND questoes = 0;
    UPDATE resumo_cargo
    SET questoes = resumo_cargo.questoes - 1, feitas = resumo_cargo.feitas
        - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_cargo.primeiras_certas - coalesce(r.primeira_certa, 0),
        respostas = resumo_cargo.respostas - coalesce(r.tentativas, 0)
    FROM (SELECT 1) LEFT JOIN resumo_questao AS r ON r.questao = OLD.questao
    WHERE resumo_cargo.cargo = substr(OLD.ancestral, 1, instr(OLD.ancestral, '/')
                               + instr(substr(OLD.ancestral, instr(OLD.ancestral, '/') + 1), '/')
                               - 1)
      AND NOT EXISTS (SELECT 1 FROM questao_ancestral AS x
                      WHERE x.questao = OLD.questao
                        AND x.ancestral > resumo_cargo.cargo || '/'
                        AND x.ancestral < resumo_cargo.cargo || '0');
    DELETE FROM resumo_cargo WHERE questoes = 0;
    UPDATE resumo_semana
    SET todas = resumo_semana.todas - w.todas, todas_certas = resumo_semana.todas_certas
        - w.todas_certas,
        primeiras = resumo_semana.primeiras - w.primeiras,
            primeiras_certas = resumo_semana.primeiras_certas - w.primeiras_certas,
        simulados = resumo_semana.simulados - w.simulados,
            simulados_certas = resumo_semana.simulados_certas - w.simulados_certas
    FROM (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada), '-6 days', 'weekday 1')
                     AS semana,
                 count(*) AS todas, sum(t.certa) AS todas_certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 count(*) FILTER (WHERE t.contexto = 'simulado') AS simulados,
                 coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
                     AS simulados_certas
          FROM tentativa AS t WHERE t.questao = OLD.questao GROUP BY 1) AS w
    WHERE resumo_semana.materia = OLD.ancestral AND resumo_semana.semana = w.semana;
    DELETE FROM resumo_semana WHERE materia = OLD.ancestral AND todas = 0;
END;

-- resumo_principal_inclui: migração 26
CREATE TRIGGER resumo_principal_inclui AFTER INSERT ON questao_item WHEN NEW.principal
BEGIN
    INSERT INTO resumo_principal (item, origem, questoes, feitas, primeiras, primeiras_certas,
                                  erradas)
    SELECT NEW.item, q.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = NEW.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_principal.questoes + 1, feitas = resumo_principal.feitas
        + excluded.feitas,
        primeiras = resumo_principal.primeiras + excluded.primeiras,
        primeiras_certas = resumo_principal.primeiras_certas + excluded.primeiras_certas,
        erradas = resumo_principal.erradas + excluded.erradas;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(t.respondida_em, (SELECT desvio FROM v_virada)), count(*),
           count(*) FILTER (WHERE t.contexto = 'treino'),
           coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0), 0, 0
    FROM tentativa AS t
    WHERE t.questao = NEW.questao AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    GROUP BY 2
    ON CONFLICT (cargo, dia) DO UPDATE
    SET respostas = resumo_dia.respostas + excluded.respostas, treinos = resumo_dia.treinos
        + excluded.treinos,
        segundos_treino = resumo_dia.segundos_treino + excluded.segundos_treino;
END;

-- resumo_principal_apaga: migração 26
CREATE TRIGGER resumo_principal_apaga AFTER DELETE ON questao_item WHEN OLD.principal
BEGIN
    UPDATE resumo_principal
    SET questoes = resumo_principal.questoes - 1, feitas = resumo_principal.feitas
        - (r.questao IS NOT NULL),
        primeiras = resumo_principal.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_principal.primeiras_certas - coalesce(r.primeira_certa, 0),
        erradas = resumo_principal.erradas - coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE q.chave = OLD.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
      AND resumo_principal.item = OLD.item AND resumo_principal.origem = q.origem;
    DELETE FROM resumo_principal WHERE item = OLD.item AND questoes = 0;
    UPDATE resumo_dia
    SET respostas = resumo_dia.respostas - d.respostas, treinos = resumo_dia.treinos - d.treinos,
        segundos_treino = resumo_dia.segundos_treino - d.segundos_treino
    FROM (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
                 count(*) AS respostas, count(*) FILTER (WHERE t.contexto = 'treino') AS treinos,
                 coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0)
                     AS segundos_treino
          FROM tentativa AS t WHERE t.questao = OLD.questao GROUP BY 1) AS d
    WHERE resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = d.dia
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
END;

-- resumo_principal_muda: migração 26
CREATE TRIGGER resumo_principal_muda AFTER UPDATE OF questao, item, principal ON questao_item
WHEN OLD.principal OR NEW.principal
BEGIN
    UPDATE resumo_principal
    SET questoes = resumo_principal.questoes - 1, feitas = resumo_principal.feitas
        - (r.questao IS NOT NULL),
        primeiras = resumo_principal.primeiras - (r.primeira_certa IS NOT NULL),
        primeiras_certas = resumo_principal.primeiras_certas - coalesce(r.primeira_certa, 0),
        erradas = resumo_principal.erradas - coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE OLD.principal AND q.chave = OLD.questao AND q.estado = 'validada'
      AND q.excluido_em IS NULL AND resumo_principal.item = OLD.item
      AND resumo_principal.origem = q.origem;
    DELETE FROM resumo_principal WHERE item = OLD.item AND questoes = 0;
    INSERT INTO resumo_principal (item, origem, questoes, feitas, primeiras, primeiras_certas,
                                  erradas)
    SELECT NEW.item, q.origem, 1, r.questao IS NOT NULL, r.primeira_certa IS NOT NULL,
           coalesce(r.primeira_certa, 0), coalesce(r.ultima_certa = 0, 0)
    FROM questao AS q
    LEFT JOIN resumo_questao AS r ON r.questao = q.chave
    WHERE NEW.principal AND q.chave = NEW.questao AND q.estado = 'validada'
      AND q.excluido_em IS NULL
    ON CONFLICT (item, origem) DO UPDATE
    SET questoes = resumo_principal.questoes + 1, feitas = resumo_principal.feitas
        + excluded.feitas,
        primeiras = resumo_principal.primeiras + excluded.primeiras,
        primeiras_certas = resumo_principal.primeiras_certas + excluded.primeiras_certas,
        erradas = resumo_principal.erradas + excluded.erradas;
    UPDATE resumo_dia
    SET respostas = resumo_dia.respostas - d.respostas, treinos = resumo_dia.treinos - d.treinos,
        segundos_treino = resumo_dia.segundos_treino - d.segundos_treino
    FROM (SELECT date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
                 count(*) AS respostas, count(*) FILTER (WHERE t.contexto = 'treino') AS treinos,
                 coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0)
                     AS segundos_treino
          FROM tentativa AS t WHERE t.questao = OLD.questao GROUP BY 1) AS d
    WHERE OLD.principal
      AND resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = d.dia
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(t.respondida_em, (SELECT desvio FROM v_virada)), count(*),
           count(*) FILTER (WHERE t.contexto = 'treino'),
           coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0), 0, 0
    FROM tentativa AS t
    WHERE NEW.principal AND t.questao = NEW.questao
      AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    GROUP BY 2
    ON CONFLICT (cargo, dia) DO UPDATE
    SET respostas = resumo_dia.respostas + excluded.respostas, treinos = resumo_dia.treinos
        + excluded.treinos,
        segundos_treino = resumo_dia.segundos_treino + excluded.segundos_treino;
END;

-- resumo_estudado_inclui: migração 26
CREATE TRIGGER resumo_estudado_inclui AFTER INSERT ON material_feito
BEGIN
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(m.item, 1, instr(m.item, '/')
                             + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1),
           date(NEW.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, m.segundos
    FROM material AS m
    WHERE m.chave = NEW.material AND m.segundos IS NOT NULL
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

-- resumo_estudado_apaga: migração 26
CREATE TRIGGER resumo_estudado_apaga AFTER DELETE ON material_feito
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - m.segundos
    FROM material AS m
    WHERE m.chave = OLD.material AND m.segundos IS NOT NULL
      AND resumo_dia.cargo = substr(m.item, 1, instr(m.item, '/')
                                    + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(OLD.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
END;

-- resumo_estudado_muda: migração 26
CREATE TRIGGER resumo_estudado_muda AFTER UPDATE ON material_feito
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - m.segundos
    FROM material AS m
    WHERE m.chave = OLD.material AND m.segundos IS NOT NULL
      AND resumo_dia.cargo = substr(m.item, 1, instr(m.item, '/')
                                    + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(OLD.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(m.item, 1, instr(m.item, '/')
                             + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1),
           date(NEW.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, m.segundos
    FROM material AS m
    WHERE m.chave = NEW.material AND m.segundos IS NOT NULL
      AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
      AND length(m.item) > instr(m.item, '/') + instr(substr(m.item, instr(m.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

-- resumo_material_muda: migração 26
CREATE TRIGGER resumo_material_muda AFTER UPDATE OF chave, item, segundos ON material
WHEN NEW.chave IS NOT OLD.chave OR NEW.item IS NOT OLD.item OR NEW.segundos IS NOT OLD.segundos
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - OLD.segundos
    FROM material_feito AS f
    WHERE f.material = OLD.chave AND OLD.segundos IS NOT NULL
      AND resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(f.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(f.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, NEW.segundos
    FROM material_feito AS f
    WHERE f.material = NEW.chave AND NEW.segundos IS NOT NULL
      AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

-- resumo_material_inclui: migração 26
CREATE TRIGGER resumo_material_inclui AFTER INSERT ON material
WHEN NEW.segundos IS NOT NULL AND EXISTS (SELECT 1 FROM material_feito WHERE material = NEW.chave)
BEGIN
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           date(f.estudado_em, (SELECT desvio FROM v_virada)), 0, 0, 0, 1, NEW.segundos
    FROM material_feito AS f
    WHERE f.material = NEW.chave AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item) > instr(NEW.item, '/')
                             + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET materiais = resumo_dia.materiais + 1,
        segundos_material = resumo_dia.segundos_material + excluded.segundos_material;
END;

-- resumo_material_apaga: migração 26
CREATE TRIGGER resumo_material_apaga AFTER DELETE ON material
WHEN OLD.segundos IS NOT NULL AND EXISTS (SELECT 1 FROM material_feito WHERE material = OLD.chave)
BEGIN
    UPDATE resumo_dia
    SET materiais = resumo_dia.materiais - 1, segundos_material = resumo_dia.segundos_material
        - OLD.segundos
    FROM material_feito AS f
    WHERE f.material = OLD.chave
      AND resumo_dia.cargo = substr(OLD.item, 1, instr(OLD.item, '/')
                                    + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_dia.dia = date(f.estudado_em, (SELECT desvio FROM v_virada))
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item) > instr(OLD.item, '/')
                             + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_dia WHERE respostas = 0 AND materiais = 0;
END;

-- resumo_virada_inclui: migração 26
CREATE TRIGGER resumo_virada_inclui AFTER INSERT ON configuracao WHEN NEW.chave = 'dia_vira_as'
BEGIN
    UPDATE resumo_virada SET vira_as = (SELECT vira_as FROM v_virada)
    WHERE vira_as IS NOT (SELECT vira_as FROM v_virada);
END;

-- resumo_virada_altera: migração 26
CREATE TRIGGER resumo_virada_altera AFTER UPDATE ON configuracao
WHEN NEW.chave = 'dia_vira_as' OR OLD.chave = 'dia_vira_as'
BEGIN
    UPDATE resumo_virada SET vira_as = (SELECT vira_as FROM v_virada)
    WHERE vira_as IS NOT (SELECT vira_as FROM v_virada);
END;

-- resumo_virada_apaga: migração 26
CREATE TRIGGER resumo_virada_apaga AFTER DELETE ON configuracao WHEN OLD.chave = 'dia_vira_as'
BEGIN
    UPDATE resumo_virada SET vira_as = (SELECT vira_as FROM v_virada)
    WHERE vira_as IS NOT (SELECT vira_as FROM v_virada);
END;

-- resumo_virada_refaz: migração 26
CREATE TRIGGER resumo_virada_refaz AFTER UPDATE OF vira_as ON resumo_virada
BEGIN
    DELETE FROM resumo_dia;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT cargo, dia, sum(respostas), sum(treinos), sum(segundos_treino), sum(materiais),
           sum(segundos_material)
    FROM (SELECT p.cargo, date(t.respondida_em, v.desvio) AS dia, count(*) AS respostas,
                 count(*) FILTER (WHERE t.contexto = 'treino') AS treinos,
                 coalesce(sum(min(t.segundos, 600)) FILTER (WHERE t.contexto = 'treino'), 0)
                     AS segundos_treino,
                 0 AS materiais, 0 AS segundos_material
          FROM (SELECT questao,
                       substr(item, 1, instr(item, '/')
                                       + instr(substr(item, instr(item, '/') + 1), '/') - 1)
                           AS cargo
                FROM questao_item
                WHERE principal AND instr(substr(item, instr(item, '/') + 1), '/') > 0
                  AND length(item) > instr(item, '/')
                                     + instr(substr(item, instr(item, '/') + 1), '/')) AS p
          CROSS JOIN tentativa AS t ON t.questao = p.questao
          CROSS JOIN v_virada AS v
          GROUP BY 1, 2
          UNION ALL
          SELECT substr(m.item, 1, instr(m.item, '/')
                                   + instr(substr(m.item, instr(m.item, '/') + 1), '/') - 1),
                 date(f.estudado_em, v.desvio), 0, 0, 0, count(*), sum(m.segundos)
          FROM material_feito AS f
          CROSS JOIN material AS m ON m.chave = f.material
          CROSS JOIN v_virada AS v
          WHERE m.segundos IS NOT NULL AND instr(substr(m.item, instr(m.item, '/') + 1), '/') > 0
            AND length(m.item) > instr(m.item, '/')
                                 + instr(substr(m.item, instr(m.item, '/') + 1), '/')
          GROUP BY 1, 2)
    GROUP BY cargo, dia;
    DELETE FROM resumo_semana;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT qa.ancestral, date(t.respondida_em, v.desvio, '-6 days', 'weekday 1'), count(*),
           sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
           count(*) FILTER (WHERE t.contexto = 'simulado'),
           coalesce(sum(t.certa) FILTER (WHERE t.contexto = 'simulado'), 0)
    FROM item_arvore AS a
    JOIN questao_ancestral AS qa ON qa.ancestral = a.item
    JOIN questao AS q ON q.chave = qa.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
    JOIN tentativa AS t ON t.questao = qa.questao
    CROSS JOIN v_virada AS v
    WHERE a.nivel = 1
    GROUP BY 1, 2;
END;

-- nota_cobertura_inclui: migração 26
CREATE TRIGGER nota_cobertura_inclui AFTER INSERT ON nota_item
BEGIN
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, NEW.nota, a.distancia = 0
    FROM item_arvore AS t
    JOIN item_ancestral AS a ON a.ancestral = t.item
    WHERE t.item = NEW.item AND (a.distancia = 0 OR t.nivel >= 2)
    ON CONFLICT (item, nota) DO UPDATE SET propria = max(propria, excluded.propria);
END;

-- nota_cobertura_apaga: migração 26
CREATE TRIGGER nota_cobertura_apaga AFTER DELETE ON nota_item
BEGIN
    DELETE FROM nota_cobertura WHERE nota = OLD.nota;
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, ni.nota, max(a.distancia = 0)
    FROM nota_item AS ni
    JOIN item_arvore AS t ON t.item = ni.item
    JOIN item_ancestral AS a ON a.ancestral = ni.item
    WHERE ni.nota = OLD.nota AND (a.distancia = 0 OR t.nivel >= 2)
    GROUP BY a.item, ni.nota;
END;

-- nota_cobertura_muda: migração 26
CREATE TRIGGER nota_cobertura_muda AFTER UPDATE OF nota, item ON nota_item
WHEN NEW.nota IS NOT OLD.nota OR NEW.item IS NOT OLD.item
BEGIN
    DELETE FROM nota_cobertura WHERE nota IN (OLD.nota, NEW.nota);
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, ni.nota, max(a.distancia = 0)
    FROM nota_item AS ni
    JOIN item_arvore AS t ON t.item = ni.item
    JOIN item_ancestral AS a ON a.ancestral = ni.item
    WHERE ni.nota IN (OLD.nota, NEW.nota) AND (a.distancia = 0 OR t.nivel >= 2)
    GROUP BY a.item, ni.nota;
END;

-- nota_cobertura_item_inclui: migração 26
CREATE TRIGGER nota_cobertura_item_inclui AFTER INSERT ON item_ancestral
BEGIN
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT NEW.item, ni.nota, NEW.distancia = 0
    FROM item_arvore AS t
    JOIN nota_item AS ni ON ni.item = t.item
    WHERE t.item = NEW.ancestral AND (NEW.distancia = 0 OR t.nivel >= 2)
    ON CONFLICT (item, nota) DO UPDATE SET propria = max(propria, excluded.propria);
END;

-- nota_cobertura_item_apaga: migração 26
CREATE TRIGGER nota_cobertura_item_apaga AFTER DELETE ON item_ancestral
BEGIN
    DELETE FROM nota_cobertura WHERE item = OLD.item;
    INSERT INTO nota_cobertura (item, nota, propria)
    SELECT a.item, ni.nota, max(a.distancia = 0)
    FROM item_ancestral AS a
    JOIN item_arvore AS t ON t.item = a.ancestral
    JOIN nota_item AS ni ON ni.item = a.ancestral
    WHERE a.item = OLD.item AND (a.distancia = 0 OR t.nivel >= 2)
    GROUP BY a.item, ni.nota;
END;

-- resumo_nota_inclui: migração 26
CREATE TRIGGER resumo_nota_inclui AFTER INSERT ON nota_revisao
BEGIN
    INSERT OR REPLACE INTO resumo_nota (nota, revisoes, primeira_em, ultima_em, versao)
    SELECT NEW.nota, count(*), min(r.revisada_em), max(r.revisada_em),
           (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = NEW.nota
            ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)
    FROM nota_revisao AS r
    WHERE r.nota = NEW.nota;
END;

-- resumo_nota_apaga: migração 26
CREATE TRIGGER resumo_nota_apaga AFTER DELETE ON nota_revisao
BEGIN
    DELETE FROM resumo_nota WHERE nota = OLD.nota;
    INSERT INTO resumo_nota (nota, revisoes, primeira_em, ultima_em, versao)
    SELECT OLD.nota, count(*), min(r.revisada_em), max(r.revisada_em),
           (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = OLD.nota
            ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)
    FROM nota_revisao AS r
    WHERE r.nota = OLD.nota
    HAVING count(*) > 0;
END;

-- resumo_nota_muda: migração 26
CREATE TRIGGER resumo_nota_muda AFTER UPDATE ON nota_revisao
BEGIN
    DELETE FROM resumo_nota WHERE nota IN (OLD.nota, NEW.nota);
    INSERT INTO resumo_nota (nota, revisoes, primeira_em, ultima_em, versao)
    SELECT r.nota, count(*), min(r.revisada_em), max(r.revisada_em),
           (SELECT u.versao FROM nota_revisao AS u WHERE u.nota = r.nota
            ORDER BY u.revisada_em DESC, u.id DESC LIMIT 1)
    FROM nota_revisao AS r
    WHERE r.nota IN (OLD.nota, NEW.nota)
    GROUP BY r.nota;
END;

-- resumo_questao_tempo_inclui: migração 27
CREATE TRIGGER resumo_questao_tempo_inclui AFTER INSERT ON tentativa
BEGIN
    INSERT INTO resumo_questao_tempo (questao, segundos) VALUES (NEW.questao, NEW.segundos)
    ON CONFLICT (questao) DO UPDATE
    SET segundos = resumo_questao_tempo.segundos + excluded.segundos;
END;

-- resumo_resposta_inclui: migração 27
CREATE TRIGGER resumo_resposta_inclui AFTER INSERT ON tentativa
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item_resposta (item, feitas, ultimas_certas, segundos)
    SELECT qa.ancestral,
           NOT EXISTS (SELECT 1 FROM tentativa AS x
                       WHERE x.questao = NEW.questao AND x.id <> NEW.id),
           NEW.certa * NOT EXISTS (SELECT 1 FROM tentativa AS x
                                   WHERE x.questao = NEW.questao AND x.numero > NEW.numero),
           NEW.segundos
    FROM questao_ancestral AS qa
    WHERE qa.questao = NEW.questao
    ON CONFLICT (item) DO UPDATE
    SET feitas = resumo_item_resposta.feitas + excluded.feitas,
        ultimas_certas = resumo_item_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_item_resposta.segundos + excluded.segundos;
    UPDATE resumo_item_resposta
    SET ultimas_certas = ultimas_certas - 1
    WHERE item IN (SELECT ancestral FROM questao_ancestral WHERE questao = NEW.questao)
      AND NOT EXISTS (SELECT 1 FROM tentativa AS x
                      WHERE x.questao = NEW.questao AND x.numero > NEW.numero)
      AND (SELECT x.certa FROM tentativa AS x
           WHERE x.questao = NEW.questao AND x.numero < NEW.numero
           ORDER BY x.numero DESC LIMIT 1) = 1;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(p.item, 1, instr(p.item, '/')
                             + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
           w.semana,
           NOT EXISTS (SELECT 1 FROM tentativa AS x
                       WHERE x.questao = NEW.questao AND x.id <> NEW.id
                         AND date(x.respondida_em, w.desvio, '-6 days', 'weekday 1') = w.semana),
           1, NEW.certa, NEW.numero = 1, (NEW.numero = 1) * NEW.certa,
           NEW.certa * NOT EXISTS (SELECT 1 FROM tentativa AS x
                                   WHERE x.questao = NEW.questao AND x.numero > NEW.numero),
           NEW.segundos
    FROM questao_item AS p
    CROSS JOIN (SELECT desvio, date(NEW.respondida_em, desvio, '-6 days', 'weekday 1') AS semana
                FROM v_virada) AS w
    WHERE p.questao = NEW.questao AND p.principal
      AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
      AND length(p.item) > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + excluded.questoes,
        respostas = resumo_resposta.respostas + 1,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
    UPDATE resumo_resposta
    SET ultimas_certas = ultimas_certas - 1
    WHERE (cargo, semana) IN (
            SELECT substr(p.item, 1, instr(p.item, '/')
                                     + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
                   date(a.respondida_em, (SELECT desvio FROM v_virada), '-6 days', 'weekday 1')
            FROM questao_item AS p,
                 (SELECT x.respondida_em, x.certa FROM tentativa AS x
                  WHERE x.questao = NEW.questao AND x.numero < NEW.numero
                  ORDER BY x.numero DESC LIMIT 1) AS a
            WHERE p.questao = NEW.questao AND p.principal AND a.certa = 1
              AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
              AND length(p.item)
                  > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/'))
      AND NOT EXISTS (SELECT 1 FROM tentativa AS x
                      WHERE x.questao = NEW.questao AND x.numero > NEW.numero);
END;

-- resumo_resposta_conta: migração 27
CREATE TRIGGER resumo_resposta_conta AFTER UPDATE OF estado, excluido_em ON questao
WHEN NEW.estado = 'validada' AND NEW.excluido_em IS NULL
 AND NOT (OLD.estado = 'validada' AND OLD.excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item_resposta (item, feitas, ultimas_certas, segundos)
    SELECT qa.ancestral, 1, r.ultima_certa, s.segundos
    FROM questao_ancestral AS qa
    JOIN resumo_questao AS r ON r.questao = qa.questao
    JOIN resumo_questao_tempo AS s ON s.questao = qa.questao
    WHERE qa.questao = NEW.chave
    ON CONFLICT (item) DO UPDATE
    SET feitas = resumo_item_resposta.feitas + 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_item_resposta.segundos + excluded.segundos;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(p.item, 1, instr(p.item, '/')
                             + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
           w.semana, 1, w.respostas, w.certas, w.primeiras, w.primeiras_certas, w.ultimas_certas,
           w.segundos
    FROM questao_item AS p
    CROSS JOIN (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                       count(*) AS respostas, sum(t.certa) AS certas,
                       count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                       coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                       coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                           AS ultimas_certas,
                       sum(t.segundos) AS segundos
                FROM tentativa AS t
                JOIN resumo_questao AS r ON r.questao = t.questao
                CROSS JOIN v_virada AS v
                WHERE t.questao = NEW.chave
                GROUP BY 1) AS w
    WHERE p.questao = NEW.chave AND p.principal
      AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
      AND length(p.item) > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + 1,
        respostas = resumo_resposta.respostas + excluded.respostas,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
END;

-- resumo_resposta_desconta: migração 27
CREATE TRIGGER resumo_resposta_desconta AFTER UPDATE OF estado, excluido_em ON questao
WHEN OLD.estado = 'validada' AND OLD.excluido_em IS NULL
 AND NOT (NEW.estado = 'validada' AND NEW.excluido_em IS NULL)
BEGIN
    UPDATE resumo_item_resposta
    SET feitas = resumo_item_resposta.feitas - 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas - r.ultima_certa,
        segundos = resumo_item_resposta.segundos - s.segundos
    FROM questao_ancestral AS qa
    JOIN resumo_questao AS r ON r.questao = qa.questao
    JOIN resumo_questao_tempo AS s ON s.questao = qa.questao
    WHERE qa.questao = OLD.chave AND resumo_item_resposta.item = qa.ancestral;
    DELETE FROM resumo_item_resposta
    WHERE feitas = 0 AND item IN (SELECT ancestral FROM questao_ancestral WHERE questao = OLD.chave);
    UPDATE resumo_resposta
    SET questoes = resumo_resposta.questoes - 1,
        respostas = resumo_resposta.respostas - w.respostas,
        certas = resumo_resposta.certas - w.certas,
        primeiras = resumo_resposta.primeiras - w.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas - w.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas - w.ultimas_certas,
        segundos = resumo_resposta.segundos - w.segundos
    FROM (SELECT substr(p.item, 1, instr(p.item, '/')
                                   + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1)
                     AS cargo,
                 date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM questao_item AS p
          JOIN tentativa AS t ON t.questao = p.questao
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE p.questao = OLD.chave AND p.principal
            AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
            AND length(p.item)
                > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
          GROUP BY 1, 2) AS w
    WHERE resumo_resposta.cargo = w.cargo AND resumo_resposta.semana = w.semana;
    DELETE FROM resumo_resposta WHERE respostas = 0;
END;

-- resumo_item_resposta_inclui: migração 27
CREATE TRIGGER resumo_item_resposta_inclui AFTER INSERT ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_item_resposta (item, feitas, ultimas_certas, segundos)
    SELECT NEW.ancestral, 1, r.ultima_certa, s.segundos
    FROM resumo_questao AS r
    JOIN resumo_questao_tempo AS s ON s.questao = r.questao
    WHERE r.questao = NEW.questao
    ON CONFLICT (item) DO UPDATE
    SET feitas = resumo_item_resposta.feitas + 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_item_resposta.segundos + excluded.segundos;
END;

-- resumo_item_resposta_apaga: migração 27
CREATE TRIGGER resumo_item_resposta_apaga AFTER DELETE ON questao_ancestral
WHEN EXISTS (SELECT 1 FROM questao
             WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    UPDATE resumo_item_resposta
    SET feitas = resumo_item_resposta.feitas - 1,
        ultimas_certas = resumo_item_resposta.ultimas_certas - r.ultima_certa,
        segundos = resumo_item_resposta.segundos - s.segundos
    FROM resumo_questao AS r
    JOIN resumo_questao_tempo AS s ON s.questao = r.questao
    WHERE r.questao = OLD.questao AND resumo_item_resposta.item = OLD.ancestral;
    DELETE FROM resumo_item_resposta WHERE item = OLD.ancestral AND feitas = 0;
END;

-- resumo_resposta_principal_inclui: migração 27
CREATE TRIGGER resumo_resposta_principal_inclui AFTER INSERT ON questao_item
WHEN NEW.principal
 AND EXISTS (SELECT 1 FROM questao
             WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           w.semana, 1, w.respostas, w.certas, w.primeiras, w.primeiras_certas, w.ultimas_certas,
           w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = NEW.questao
          GROUP BY 1) AS w
    WHERE instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item)
          > instr(NEW.item, '/') + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + 1,
        respostas = resumo_resposta.respostas + excluded.respostas,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
END;

-- resumo_resposta_principal_apaga: migração 27
CREATE TRIGGER resumo_resposta_principal_apaga AFTER DELETE ON questao_item
WHEN OLD.principal
 AND EXISTS (SELECT 1 FROM questao
             WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
BEGIN
    UPDATE resumo_resposta
    SET questoes = resumo_resposta.questoes - 1,
        respostas = resumo_resposta.respostas - w.respostas,
        certas = resumo_resposta.certas - w.certas,
        primeiras = resumo_resposta.primeiras - w.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas - w.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas - w.ultimas_certas,
        segundos = resumo_resposta.segundos - w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = OLD.questao
          GROUP BY 1) AS w
    WHERE resumo_resposta.cargo
          = substr(OLD.item, 1, instr(OLD.item, '/')
                                + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_resposta.semana = w.semana
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item)
          > instr(OLD.item, '/') + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_resposta WHERE respostas = 0;
END;

-- resumo_resposta_principal_muda: migração 27
CREATE TRIGGER resumo_resposta_principal_muda AFTER UPDATE OF questao, item, principal
ON questao_item
WHEN OLD.principal OR NEW.principal
BEGIN
    UPDATE resumo_resposta
    SET questoes = resumo_resposta.questoes - 1,
        respostas = resumo_resposta.respostas - w.respostas,
        certas = resumo_resposta.certas - w.certas,
        primeiras = resumo_resposta.primeiras - w.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas - w.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas - w.ultimas_certas,
        segundos = resumo_resposta.segundos - w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = OLD.questao
          GROUP BY 1) AS w
    WHERE OLD.principal
      AND EXISTS (SELECT 1 FROM questao
                  WHERE chave = OLD.questao AND estado = 'validada' AND excluido_em IS NULL)
      AND resumo_resposta.cargo
          = substr(OLD.item, 1, instr(OLD.item, '/')
                                + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') - 1)
      AND resumo_resposta.semana = w.semana
      AND instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/') > 0
      AND length(OLD.item)
          > instr(OLD.item, '/') + instr(substr(OLD.item, instr(OLD.item, '/') + 1), '/');
    DELETE FROM resumo_resposta WHERE respostas = 0;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT substr(NEW.item, 1, instr(NEW.item, '/')
                               + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') - 1),
           w.semana, 1, w.respostas, w.certas, w.primeiras, w.primeiras_certas, w.ultimas_certas,
           w.segundos
    FROM (SELECT date(t.respondida_em, v.desvio, '-6 days', 'weekday 1') AS semana,
                 count(*) AS respostas, sum(t.certa) AS certas,
                 count(*) FILTER (WHERE t.numero = 1) AS primeiras,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0) AS primeiras_certas,
                 coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0)
                     AS ultimas_certas,
                 sum(t.segundos) AS segundos
          FROM tentativa AS t
          JOIN resumo_questao AS r ON r.questao = t.questao
          CROSS JOIN v_virada AS v
          WHERE t.questao = NEW.questao
          GROUP BY 1) AS w
    WHERE NEW.principal
      AND EXISTS (SELECT 1 FROM questao
                  WHERE chave = NEW.questao AND estado = 'validada' AND excluido_em IS NULL)
      AND instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/') > 0
      AND length(NEW.item)
          > instr(NEW.item, '/') + instr(substr(NEW.item, instr(NEW.item, '/') + 1), '/')
    ON CONFLICT (cargo, semana) DO UPDATE
    SET questoes = resumo_resposta.questoes + 1,
        respostas = resumo_resposta.respostas + excluded.respostas,
        certas = resumo_resposta.certas + excluded.certas,
        primeiras = resumo_resposta.primeiras + excluded.primeiras,
        primeiras_certas = resumo_resposta.primeiras_certas + excluded.primeiras_certas,
        ultimas_certas = resumo_resposta.ultimas_certas + excluded.ultimas_certas,
        segundos = resumo_resposta.segundos + excluded.segundos;
END;

-- resumo_resposta_virada: migração 27
CREATE TRIGGER resumo_resposta_virada AFTER UPDATE OF vira_as ON resumo_virada
BEGIN
    DELETE FROM resumo_resposta;
    INSERT INTO resumo_resposta (cargo, semana, questoes, respostas, certas, primeiras,
                                 primeiras_certas, ultimas_certas, segundos)
    SELECT p.cargo, date(t.respondida_em, v.desvio, '-6 days', 'weekday 1'),
           count(DISTINCT t.questao), count(*), sum(t.certa), count(*) FILTER (WHERE t.numero = 1),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = 1), 0),
           coalesce(sum(t.certa) FILTER (WHERE t.numero = r.ultimo_numero), 0), sum(t.segundos)
    FROM (SELECT p.questao,
                 substr(p.item, 1, instr(p.item, '/')
                                   + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1)
                     AS cargo
          FROM questao_item AS p
          JOIN questao AS q
               ON q.chave = p.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
          WHERE p.principal AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
            AND length(p.item)
                > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')) AS p
    CROSS JOIN tentativa AS t ON t.questao = p.questao
    JOIN resumo_questao AS r ON r.questao = t.questao
    CROSS JOIN v_virada AS v
    GROUP BY 1, 2;
END;

-- resumo_tentativa_inclui: migração 26, 28
CREATE TRIGGER resumo_tentativa_inclui AFTER INSERT ON tentativa
BEGIN
    UPDATE resumo_item
    SET tentativas = resumo_item.tentativas + 1, acertos = resumo_item.acertos + NEW.certa,
        feitas = resumo_item.feitas
            + NOT EXISTS (SELECT 1 FROM resumo_questao WHERE questao = NEW.questao),
        primeiras = resumo_item.primeiras + (NEW.numero = 1),
        primeiras_certas = resumo_item.primeiras_certas + (NEW.numero = 1) * NEW.certa,
        ultima_em = iif(resumo_item.ultima_em IS NULL
                        OR NEW.respondida_em > resumo_item.ultima_em,
                        NEW.respondida_em, resumo_item.ultima_em)
    WHERE (item, origem) IN (SELECT qa.ancestral, q.origem
                             FROM questao AS q
                             JOIN questao_ancestral AS qa ON qa.questao = q.chave
                             WHERE q.chave = NEW.questao AND q.estado = 'validada'
                               AND q.excluido_em IS NULL);
    UPDATE resumo_principal
    SET feitas = resumo_principal.feitas
        + NOT EXISTS (SELECT 1 FROM resumo_questao WHERE questao = NEW.questao),
        primeiras = resumo_principal.primeiras + (NEW.numero = 1),
        primeiras_certas = resumo_principal.primeiras_certas + (NEW.numero = 1) * NEW.certa,
        erradas = resumo_principal.erradas
                  + coalesce((SELECT iif(NEW.numero > r.ultimo_numero,
                                         (NEW.certa = 0) - (r.ultima_certa = 0), 0)
                              FROM resumo_questao AS r WHERE r.questao = NEW.questao),
                             NEW.certa = 0)
    WHERE (item, origem) IN (SELECT p.item, q.origem
                             FROM questao AS q
                             JOIN questao_item AS p ON p.questao = q.chave AND p.principal
                             WHERE q.chave = NEW.questao AND q.estado = 'validada'
                               AND q.excluido_em IS NULL);
    UPDATE resumo_cargo
    SET respostas = resumo_cargo.respostas + 1, feitas = resumo_cargo.feitas + (NEW.numero = 1),
        primeiras_certas = resumo_cargo.primeiras_certas + (NEW.numero = 1) * NEW.certa
    WHERE cargo IN (SELECT substr(qa.ancestral, 1, instr(qa.ancestral, '/')
                                  + instr(substr(qa.ancestral, instr(qa.ancestral, '/') + 1), '/')
                                  - 1)
                    FROM questao AS q
                    JOIN questao_ancestral AS qa ON qa.questao = q.chave
                    WHERE q.chave = NEW.questao AND q.estado = 'validada'
                      AND q.excluido_em IS NULL);
    -- A bateria: só a primeira tentativa da questão nela muda as contas; refeitas pela visão.
    DELETE FROM resumo_bateria
    WHERE bateria = NEW.bateria
      AND NOT EXISTS (SELECT 1 FROM tentativa AS x
                      WHERE x.bateria = NEW.bateria AND x.questao = NEW.questao AND x.id < NEW.id);
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria = NEW.bateria
      AND NOT EXISTS (SELECT 1 FROM resumo_bateria WHERE bateria = NEW.bateria)
    GROUP BY bq.bateria;
    INSERT INTO resumo_dia (cargo, dia, respostas, treinos, segundos_treino, materiais,
                            segundos_material)
    SELECT substr(p.item, 1, instr(p.item, '/')
                             + instr(substr(p.item, instr(p.item, '/') + 1), '/') - 1),
           date(NEW.respondida_em, (SELECT desvio FROM v_virada)), 1, NEW.contexto = 'treino',
           iif(NEW.contexto = 'treino', min(NEW.segundos, 600), 0), 0, 0
    FROM questao_item AS p
    WHERE p.questao = NEW.questao AND p.principal
      AND instr(substr(p.item, instr(p.item, '/') + 1), '/') > 0
      AND length(p.item) > instr(p.item, '/') + instr(substr(p.item, instr(p.item, '/') + 1), '/')
    ON CONFLICT (cargo, dia) DO UPDATE
    SET respostas = resumo_dia.respostas + 1, treinos = resumo_dia.treinos + excluded.treinos,
        segundos_treino = resumo_dia.segundos_treino + excluded.segundos_treino;
    INSERT INTO resumo_semana (materia, semana, todas, todas_certas, primeiras, primeiras_certas,
                               simulados, simulados_certas)
    SELECT qa.ancestral, date(NEW.respondida_em, (SELECT desvio FROM v_virada), '-6 days',
                              'weekday 1'),
           1, NEW.certa, NEW.numero = 1, (NEW.numero = 1) * NEW.certa, NEW.contexto = 'simulado',
           (NEW.contexto = 'simulado') * NEW.certa
    FROM questao AS q
    JOIN questao_ancestral AS qa ON qa.questao = q.chave
    JOIN item_arvore AS a ON a.item = qa.ancestral AND a.nivel = 1
    WHERE q.chave = NEW.questao AND q.estado = 'validada' AND q.excluido_em IS NULL
    ON CONFLICT (materia, semana) DO UPDATE
    SET todas = resumo_semana.todas + 1, todas_certas = resumo_semana.todas_certas
        + excluded.todas_certas,
        primeiras = resumo_semana.primeiras + excluded.primeiras,
        primeiras_certas = resumo_semana.primeiras_certas + excluded.primeiras_certas,
        simulados = resumo_semana.simulados + excluded.simulados,
        simulados_certas = resumo_semana.simulados_certas + excluded.simulados_certas;
    INSERT INTO resumo_questao (questao, tentativas, acertos, ultima_em, ultimo_numero,
                                ultima_certa, primeira_certa, primeira_em)
    VALUES (NEW.questao, 1, NEW.certa, NEW.respondida_em, NEW.numero, NEW.certa,
            iif(NEW.numero = 1, NEW.certa, NULL), iif(NEW.numero = 1, NEW.respondida_em, NULL))
    ON CONFLICT (questao) DO UPDATE
    SET tentativas = resumo_questao.tentativas + 1, acertos = resumo_questao.acertos
        + excluded.acertos,
        ultima_em = max(resumo_questao.ultima_em, excluded.ultima_em),
        ultimo_numero = max(resumo_questao.ultimo_numero, excluded.ultimo_numero),
        ultima_certa = iif(excluded.ultimo_numero > resumo_questao.ultimo_numero,
            excluded.ultima_certa,
                           resumo_questao.ultima_certa),
        primeira_certa = coalesce(excluded.primeira_certa, resumo_questao.primeira_certa),
        primeira_em = coalesce(excluded.primeira_em, resumo_questao.primeira_em);
END;

-- resumo_bateria_inclui: migração 26, 28
CREATE TRIGGER resumo_bateria_inclui AFTER INSERT ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria = NEW.bateria;
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria = NEW.bateria
    GROUP BY bq.bateria;
END;

-- resumo_bateria_apaga: migração 26, 28
CREATE TRIGGER resumo_bateria_apaga AFTER DELETE ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria = OLD.bateria;
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria = OLD.bateria
    GROUP BY bq.bateria;
END;

-- resumo_bateria_muda: migração 26, 28
CREATE TRIGGER resumo_bateria_muda AFTER UPDATE OF bateria, questao ON bateria_questao
BEGIN
    DELETE FROM resumo_bateria WHERE bateria IN (OLD.bateria, NEW.bateria);
    INSERT INTO resumo_bateria (bateria, questoes, feitas, certas, segundos, primeira_em,
                                ultima_em)
    SELECT bq.bateria, count(*), count(t.id), coalesce(sum(t.certa), 0),
           coalesce(sum(t.segundos), 0), min(t.respondida_em), max(t.respondida_em)
    FROM bateria_questao AS bq
    LEFT JOIN tentativa AS t ON t.id = (SELECT min(x.id) FROM tentativa AS x
                                        WHERE x.bateria = bq.bateria AND x.questao = bq.questao)
    WHERE bq.bateria IN (OLD.bateria, NEW.bateria)
    GROUP BY bq.bateria;
END;

-- resumo_material_item_inclui: migração 30
CREATE TRIGGER resumo_material_item_inclui AFTER INSERT ON material
WHEN NEW.excluido_em IS NULL
BEGIN
    INSERT INTO resumo_material_item (item, tipo, materiais, estudados, segundos,
                                      segundos_estudados, sem_duracao)
    SELECT NEW.item, NEW.tipo, 1, f.n, coalesce(NEW.segundos, 0), f.n * coalesce(NEW.segundos, 0),
           NEW.segundos IS NULL
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = NEW.chave) AS f
    WHERE true
    ON CONFLICT (item, tipo) DO UPDATE
    SET materiais = materiais + 1, estudados = estudados + excluded.estudados,
        segundos = segundos + excluded.segundos,
        segundos_estudados = segundos_estudados + excluded.segundos_estudados,
        sem_duracao = sem_duracao + excluded.sem_duracao;
END;

-- resumo_material_item_apaga: migração 30
CREATE TRIGGER resumo_material_item_apaga AFTER DELETE ON material
WHEN OLD.excluido_em IS NULL
BEGIN
    UPDATE resumo_material_item
    SET materiais = materiais - 1, estudados = estudados - f.n,
        segundos = segundos - coalesce(OLD.segundos, 0),
        segundos_estudados = segundos_estudados - f.n * coalesce(OLD.segundos, 0),
        sem_duracao = sem_duracao - (OLD.segundos IS NULL)
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = OLD.chave) AS f
    WHERE item = OLD.item AND tipo = OLD.tipo;
    DELETE FROM resumo_material_item WHERE item = OLD.item AND tipo = OLD.tipo AND materiais = 0;
END;

-- resumo_material_item_muda: migração 30
CREATE TRIGGER resumo_material_item_muda
AFTER UPDATE OF chave, item, tipo, segundos, excluido_em ON material
WHEN NEW.chave IS NOT OLD.chave OR NEW.item IS NOT OLD.item OR NEW.tipo IS NOT OLD.tipo
     OR NEW.segundos IS NOT OLD.segundos OR (NEW.excluido_em IS NULL) <> (OLD.excluido_em IS NULL)
BEGIN
    UPDATE resumo_material_item
    SET materiais = materiais - 1, estudados = estudados - f.n,
        segundos = segundos - coalesce(OLD.segundos, 0),
        segundos_estudados = segundos_estudados - f.n * coalesce(OLD.segundos, 0),
        sem_duracao = sem_duracao - (OLD.segundos IS NULL)
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = OLD.chave) AS f
    WHERE OLD.excluido_em IS NULL AND item = OLD.item AND tipo = OLD.tipo;
    DELETE FROM resumo_material_item WHERE item = OLD.item AND tipo = OLD.tipo AND materiais = 0;
    INSERT INTO resumo_material_item (item, tipo, materiais, estudados, segundos,
                                      segundos_estudados, sem_duracao)
    SELECT NEW.item, NEW.tipo, 1, f.n, coalesce(NEW.segundos, 0), f.n * coalesce(NEW.segundos, 0),
           NEW.segundos IS NULL
    FROM (SELECT count(*) AS n FROM material_feito WHERE material = NEW.chave) AS f
    WHERE NEW.excluido_em IS NULL
    ON CONFLICT (item, tipo) DO UPDATE
    SET materiais = materiais + 1, estudados = estudados + excluded.estudados,
        segundos = segundos + excluded.segundos,
        segundos_estudados = segundos_estudados + excluded.segundos_estudados,
        sem_duracao = sem_duracao + excluded.sem_duracao;
END;

-- resumo_material_item_estudado: migração 30
CREATE TRIGGER resumo_material_item_estudado AFTER INSERT ON material_feito
BEGIN
    UPDATE resumo_material_item
    SET estudados = estudados + 1, segundos_estudados = segundos_estudados + coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = NEW.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
END;

-- resumo_material_item_desestudado: migração 30
CREATE TRIGGER resumo_material_item_desestudado AFTER DELETE ON material_feito
BEGIN
    UPDATE resumo_material_item
    SET estudados = estudados - 1, segundos_estudados = segundos_estudados - coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = OLD.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
END;

-- resumo_material_item_estudado_muda: migração 30
CREATE TRIGGER resumo_material_item_estudado_muda AFTER UPDATE OF material ON material_feito
WHEN NEW.material IS NOT OLD.material
BEGIN
    UPDATE resumo_material_item
    SET estudados = estudados - 1, segundos_estudados = segundos_estudados - coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = OLD.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
    UPDATE resumo_material_item
    SET estudados = estudados + 1, segundos_estudados = segundos_estudados + coalesce(m.segundos, 0)
    FROM material AS m
    WHERE m.chave = NEW.material AND m.excluido_em IS NULL
      AND resumo_material_item.item = m.item AND resumo_material_item.tipo = m.tipo;
END;

-- resumo_plano_crono_bloco_todos_insert: migração 31
CREATE TRIGGER resumo_plano_crono_bloco_todos_insert AFTER INSERT ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_crono_bloco_todos_delete: migração 31
CREATE TRIGGER resumo_plano_crono_bloco_todos_delete AFTER DELETE ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_crono_bloco_todos_update: migração 31
CREATE TRIGGER resumo_plano_crono_bloco_todos_update AFTER UPDATE OF cargo, data, chave, minutos, adicional ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_crono_bloco_feito_todos_insert: migração 31
CREATE TRIGGER resumo_plano_crono_bloco_feito_todos_insert AFTER INSERT ON crono_bloco_feito_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_crono_bloco_feito_todos_delete: migração 31
CREATE TRIGGER resumo_plano_crono_bloco_feito_todos_delete AFTER DELETE ON crono_bloco_feito_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_crono_bloco_feito_todos_update: migração 31
CREATE TRIGGER resumo_plano_crono_bloco_feito_todos_update AFTER UPDATE OF cargo, data, bloco ON crono_bloco_feito_todos
BEGIN
    DELETE FROM resumo_plano_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_dia
    SELECT b.cargo, b.data, count(*), count(f.bloco), sum(b.minutos)
    FROM crono_bloco_todos AS b
    LEFT JOIN crono_bloco_feito_todos AS f
     ON f.cargo = b.cargo AND f.data = b.data AND f.bloco = b.chave
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_revisao_nota_cobertura_insert: migração 31
CREATE TRIGGER resumo_revisao_nota_cobertura_insert AFTER INSERT ON nota_cobertura
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (NEW.item);
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (NEW.item)
    GROUP BY c.item;
END;

-- resumo_revisao_nota_cobertura_delete: migração 31
CREATE TRIGGER resumo_revisao_nota_cobertura_delete AFTER DELETE ON nota_cobertura
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (OLD.item);
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (OLD.item)
    GROUP BY c.item;
END;

-- resumo_revisao_nota_cobertura_update: migração 31
CREATE TRIGGER resumo_revisao_nota_cobertura_update AFTER UPDATE ON nota_cobertura
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (OLD.item, NEW.item);
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (OLD.item, NEW.item)
    GROUP BY c.item;
END;

-- resumo_revisao_resumo_nota_insert: migração 31
CREATE TRIGGER resumo_revisao_resumo_nota_insert AFTER INSERT ON resumo_nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.nota));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.nota))
    GROUP BY c.item;
END;

-- resumo_revisao_resumo_nota_delete: migração 31
CREATE TRIGGER resumo_revisao_resumo_nota_delete AFTER DELETE ON resumo_nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota))
    GROUP BY c.item;
END;

-- resumo_revisao_resumo_nota_update: migração 31
CREATE TRIGGER resumo_revisao_resumo_nota_update AFTER UPDATE ON resumo_nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota, NEW.nota));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.nota, NEW.nota))
    GROUP BY c.item;
END;

-- resumo_revisao_nota_insert: migração 31
CREATE TRIGGER resumo_revisao_nota_insert AFTER INSERT ON nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.chave));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (NEW.chave))
    GROUP BY c.item;
END;

-- resumo_revisao_nota_delete: migração 31
CREATE TRIGGER resumo_revisao_nota_delete AFTER DELETE ON nota
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave))
    GROUP BY c.item;
END;

-- resumo_revisao_nota_update: migração 31
CREATE TRIGGER resumo_revisao_nota_update AFTER UPDATE ON nota
WHEN NEW.excluido_em IS NOT OLD.excluido_em OR NEW.chave IS NOT OLD.chave
BEGIN
    DELETE FROM resumo_revisao_item WHERE item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave, NEW.chave));
    INSERT INTO resumo_revisao_item
    SELECT c.item,
       count(*) FILTER (WHERE c.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       count(*) FILTER (WHERE c.propria AND c.nota NOT IN
                       (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)),
       coalesce(sum(r.revisoes), 0), count(r.nota), min(r.primeira_em), max(r.ultima_em)
    FROM nota_cobertura AS c
    LEFT JOIN resumo_nota AS r ON r.nota = c.nota
    WHERE c.item IN (SELECT item FROM nota_cobertura WHERE nota IN (OLD.chave, NEW.chave))
    GROUP BY c.item;
END;

-- resumo_plano_bateria_crono_bloco_todos_insert: migração 31
CREATE TRIGGER resumo_plano_bateria_crono_bloco_todos_insert AFTER INSERT ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_crono_bloco_todos_delete: migração 31
CREATE TRIGGER resumo_plano_bateria_crono_bloco_todos_delete AFTER DELETE ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_crono_bloco_todos_update: migração 31
CREATE TRIGGER resumo_plano_bateria_crono_bloco_todos_update AFTER UPDATE OF cargo, data, chave, adicional ON crono_bloco_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_crono_bloco_bateria_todos_insert: migração 31
CREATE TRIGGER resumo_plano_bateria_crono_bloco_bateria_todos_insert AFTER INSERT ON crono_bloco_bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_crono_bloco_bateria_todos_delete: migração 31
CREATE TRIGGER resumo_plano_bateria_crono_bloco_bateria_todos_delete AFTER DELETE ON crono_bloco_bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_crono_bloco_bateria_todos_update: migração 31
CREATE TRIGGER resumo_plano_bateria_crono_bloco_bateria_todos_update AFTER UPDATE OF cargo, data, bloco, bateria ON crono_bloco_bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo = OLD.cargo AND dia = OLD.data) OR (cargo = NEW.cargo AND dia = NEW.data);
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo = OLD.cargo AND b.data = OLD.data) OR (b.cargo = NEW.cargo AND b.data = NEW.data))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_bateria_todos_insert: migração 31
CREATE TRIGGER resumo_plano_bateria_bateria_todos_insert AFTER INSERT ON bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.chave));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.chave)))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_bateria_todos_delete: migração 31
CREATE TRIGGER resumo_plano_bateria_bateria_todos_delete AFTER DELETE ON bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave)))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_bateria_todos_update: migração 31
CREATE TRIGGER resumo_plano_bateria_bateria_todos_update AFTER UPDATE OF chave, cargo, excluido_em ON bateria_todos
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave, NEW.chave));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave, NEW.chave)))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_resumo_bateria_insert: migração 31
CREATE TRIGGER resumo_plano_bateria_resumo_bateria_insert AFTER INSERT ON resumo_bateria
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.bateria));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (NEW.bateria)))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_resumo_bateria_delete: migração 31
CREATE TRIGGER resumo_plano_bateria_resumo_bateria_delete AFTER DELETE ON resumo_bateria
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria)))
    GROUP BY b.cargo, b.data;
END;

-- resumo_plano_bateria_resumo_bateria_update: migração 31
CREATE TRIGGER resumo_plano_bateria_resumo_bateria_update AFTER UPDATE OF bateria, questoes, feitas, certas ON resumo_bateria
BEGIN
    DELETE FROM resumo_plano_bateria_dia WHERE (cargo, dia) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria, NEW.bateria));
    INSERT INTO resumo_plano_bateria_dia
    SELECT b.cargo, b.data, sum(coalesce(r.questoes, 0)),
       sum(coalesce(r.feitas, 0)), sum(coalesce(r.certas, 0))
    FROM crono_bloco_todos AS b
    JOIN crono_bloco_bateria_todos AS cb
     ON cb.cargo = b.cargo AND cb.data = b.data AND cb.bloco = b.chave
    JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.cargo = b.cargo AND bt.excluido_em IS NULL
    LEFT JOIN resumo_bateria AS r ON r.bateria = cb.bateria
    WHERE NOT b.adicional AND ((b.cargo, b.data) IN (SELECT cargo, data FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria, NEW.bateria)))
    GROUP BY b.cargo, b.data;
END;

-- resumo_simulado_dia_insert: migração 31
CREATE TRIGGER resumo_simulado_dia_insert AFTER INSERT ON simulado_sessao
BEGIN
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(NEW.entregue_em, (SELECT desvio FROM v_virada)), 1, NEW.segundos
    FROM simulado_todos AS s
    WHERE s.chave = NEW.simulado AND NEW.entregue_em IS NOT NULL AND NEW.descartada_em IS NULL
    ON CONFLICT (cargo, dia) DO UPDATE
    SET sessoes = sessoes + 1, segundos = segundos + excluded.segundos;
END;

-- resumo_simulado_dia_delete: migração 31
CREATE TRIGGER resumo_simulado_dia_delete AFTER DELETE ON simulado_sessao
BEGIN
    UPDATE resumo_simulado_dia SET sessoes = sessoes - 1, segundos = segundos - OLD.segundos
    WHERE cargo = (SELECT cargo FROM simulado_todos WHERE chave = OLD.simulado)
      AND dia = date(OLD.entregue_em, (SELECT desvio FROM v_virada))
      AND OLD.entregue_em IS NOT NULL AND OLD.descartada_em IS NULL;
    DELETE FROM resumo_simulado_dia WHERE sessoes = 0;
END;

-- resumo_simulado_dia_update: migração 31
CREATE TRIGGER resumo_simulado_dia_update AFTER UPDATE OF simulado, entregue_em, descartada_em, segundos ON simulado_sessao
BEGIN
    UPDATE resumo_simulado_dia SET sessoes = sessoes - 1, segundos = segundos - OLD.segundos
    WHERE cargo = (SELECT cargo FROM simulado_todos WHERE chave = OLD.simulado)
      AND dia = date(OLD.entregue_em, (SELECT desvio FROM v_virada))
      AND OLD.entregue_em IS NOT NULL AND OLD.descartada_em IS NULL;
    DELETE FROM resumo_simulado_dia WHERE sessoes = 0;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(NEW.entregue_em, (SELECT desvio FROM v_virada)), 1, NEW.segundos
    FROM simulado_todos AS s
    WHERE s.chave = NEW.simulado AND NEW.entregue_em IS NOT NULL AND NEW.descartada_em IS NULL
    ON CONFLICT (cargo, dia) DO UPDATE
    SET sessoes = sessoes + 1, segundos = segundos + excluded.segundos;
END;

-- resumo_simulado_dia_simulado_todos_insert: migração 31
CREATE TRIGGER resumo_simulado_dia_simulado_todos_insert AFTER INSERT ON simulado_todos
WHEN EXISTS (SELECT 1 FROM simulado_sessao WHERE simulado = NEW.chave)
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

-- resumo_simulado_dia_simulado_todos_delete: migração 31
CREATE TRIGGER resumo_simulado_dia_simulado_todos_delete AFTER DELETE ON simulado_todos
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

-- resumo_simulado_dia_simulado_todos_update: migração 31
CREATE TRIGGER resumo_simulado_dia_simulado_todos_update AFTER UPDATE OF cargo, chave ON simulado_todos
WHEN NEW.cargo IS NOT OLD.cargo OR NEW.chave IS NOT OLD.chave
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

-- resumo_simulado_dia_resumo_virada_update: migração 31
CREATE TRIGGER resumo_simulado_dia_resumo_virada_update AFTER UPDATE OF vira_as ON resumo_virada
BEGIN
    DELETE FROM resumo_simulado_dia;
    INSERT INTO resumo_simulado_dia
    SELECT s.cargo, date(ss.entregue_em, (SELECT desvio FROM v_virada)), count(*), sum(ss.segundos)
    FROM simulado_sessao AS ss
    JOIN simulado_todos AS s ON s.chave = ss.simulado
    WHERE ss.entregue_em IS NOT NULL AND ss.descartada_em IS NULL
    GROUP BY 1, 2;
END;

-- resumo_nota_lista_nota_insert: migração 32
CREATE TRIGGER resumo_nota_lista_nota_insert AFTER INSERT ON nota
BEGIN
    INSERT INTO resumo_nota_lista VALUES (NEW.chave, NULL, 0, 0);
END;

-- resumo_nota_lista_item_insert: migração 32
CREATE TRIGGER resumo_nota_lista_item_insert AFTER INSERT ON nota_item
BEGIN
    UPDATE resumo_nota_lista SET itens = itens + 1,
        principal = iif(NEW.principal, NEW.item, principal) WHERE nota = NEW.nota;
END;

-- resumo_nota_lista_item_delete: migração 32
CREATE TRIGGER resumo_nota_lista_item_delete AFTER DELETE ON nota_item
BEGIN
    UPDATE resumo_nota_lista SET itens = itens - 1,
        principal = iif(OLD.principal, NULL, principal) WHERE nota = OLD.nota;
END;

-- resumo_nota_lista_item_update: migração 32
CREATE TRIGGER resumo_nota_lista_item_update AFTER UPDATE OF nota, item, principal ON nota_item
BEGIN
    UPDATE resumo_nota_lista SET
        itens = (SELECT count(*) FROM nota_item AS i WHERE i.nota = resumo_nota_lista.nota),
        principal = (SELECT i.item FROM nota_item AS i
                     WHERE i.nota = resumo_nota_lista.nota AND i.principal)
    WHERE nota IN (OLD.nota, NEW.nota);
END;

-- resumo_nota_lista_imagem_insert: migração 32
CREATE TRIGGER resumo_nota_lista_imagem_insert AFTER INSERT ON nota_imagem
BEGIN
    UPDATE resumo_nota_lista SET imagens = imagens + (NEW.ate IS NULL) WHERE nota = NEW.nota;
END;

-- resumo_nota_lista_imagem_delete: migração 32
CREATE TRIGGER resumo_nota_lista_imagem_delete AFTER DELETE ON nota_imagem
BEGIN
    UPDATE resumo_nota_lista SET imagens = imagens - (OLD.ate IS NULL) WHERE nota = OLD.nota;
END;

-- resumo_nota_lista_imagem_update: migração 32
CREATE TRIGGER resumo_nota_lista_imagem_update AFTER UPDATE OF nota, ate ON nota_imagem
BEGIN
    UPDATE resumo_nota_lista SET imagens = imagens - (OLD.ate IS NULL) WHERE nota = OLD.nota;
    UPDATE resumo_nota_lista SET imagens = imagens + (NEW.ate IS NULL) WHERE nota = NEW.nota;
END;

-- diario_notificacao_inclui: migração 33
CREATE TRIGGER diario_notificacao_inclui AFTER INSERT ON notificacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (NEW.atualizada_em, ator_atual(), NEW.cargo, 'configuracao',
            'notificacao/' || NEW.id, 'criou', json_object('estado', NEW.estado, 'versao', NEW.versao));
END;

-- diario_notificacao_altera: migração 33
CREATE TRIGGER diario_notificacao_altera AFTER UPDATE ON notificacao WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (NEW.atualizada_em, ator_atual(), NEW.cargo, 'configuracao',
            'notificacao/' || NEW.id, 'alterou', json_object('estado', NEW.estado, 'versao', NEW.versao));
END;

-- diario_pedido_inclui: migração 20, 34
CREATE TRIGGER diario_pedido_inclui AFTER INSERT ON pedido WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'pedido',
            CAST(NEW.id AS TEXT), 'criou', json_object('estado', NEW.estado));
END;

-- diario_pedido_altera: migração 20, 34
CREATE TRIGGER diario_pedido_altera AFTER UPDATE ON pedido
WHEN NOT diario_quieto() AND (NEW.estado IS NOT OLD.estado OR NEW.mensagem IS NOT OLD.mensagem
                              OR NEW.cargo IS NOT OLD.cargo)
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'pedido',
            CAST(NEW.id AS TEXT), 'alterou',
            json_object('estado', NEW.estado, 'de', OLD.estado, 'cargo', NEW.cargo));
END;

-- pedido_permanente: migração 20, 34
CREATE TRIGGER pedido_permanente BEFORE DELETE ON pedido
BEGIN
    SELECT RAISE(ABORT, 'um pedido não se apaga: o dono cancela, e o registro fica');
END;

-- diario_agente_inclui: migração 35
CREATE TRIGGER diario_agente_inclui AFTER INSERT ON agente_ia WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'agente', 'criou', json_object('tipo', NEW.tipo));
END;

-- diario_agente_altera: migração 35
CREATE TRIGGER diario_agente_altera AFTER UPDATE ON agente_ia WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'agente', 'alterou', json_object('tipo', NEW.tipo));
END;

-- diario_agente_apaga: migração 35
CREATE TRIGGER diario_agente_apaga AFTER DELETE ON agente_ia WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'agente', 'apagou', json_object('tipo', OLD.tipo));
END;

-- diario_turno_inclui: migração 35
CREATE TRIGGER diario_turno_inclui AFTER INSERT ON assistente_turno WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'assistente/' || NEW.id, 'criou', json_object('estado', NEW.estado));
END;

-- diario_turno_altera: migração 35
CREATE TRIGGER diario_turno_altera AFTER UPDATE ON assistente_turno
WHEN NOT diario_quieto() AND NEW.estado IS NOT OLD.estado
BEGIN
    INSERT INTO mudanca (instante, ator, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), 'configuracao',
            'assistente/' || NEW.id, 'alterou', json_object('estado', NEW.estado, 'de', OLD.estado));
END;

-- diario_discursiva_resposta: migração 36
CREATE TRIGGER diario_discursiva_resposta AFTER INSERT ON discursiva_resposta
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva-resposta/' || NEW.id, 'criou',
            json_object('discursiva', NEW.discursiva));
END;

-- crono_sujo_material_liga: migração 39
CREATE TRIGGER crono_sujo_material_liga AFTER INSERT ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_material_desliga: migração 39
CREATE TRIGGER crono_sujo_material_desliga AFTER DELETE ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

-- crono_sujo_material_religa: migração 39
CREATE TRIGGER crono_sujo_material_religa AFTER UPDATE ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_bateria_liga: migração 39
CREATE TRIGGER crono_sujo_bateria_liga AFTER INSERT ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_bateria_desliga: migração 39
CREATE TRIGGER crono_sujo_bateria_desliga AFTER DELETE ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

-- crono_sujo_bateria_religa: migração 39
CREATE TRIGGER crono_sujo_bateria_religa AFTER UPDATE ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_discursiva_liga: migração 39
CREATE TRIGGER crono_sujo_discursiva_liga AFTER INSERT ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_discursiva_desliga: migração 39
CREATE TRIGGER crono_sujo_discursiva_desliga AFTER DELETE ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

-- crono_sujo_discursiva_religa: migração 39
CREATE TRIGGER crono_sujo_discursiva_religa AFTER UPDATE ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_item_liga: migração 39
CREATE TRIGGER crono_sujo_item_liga AFTER INSERT ON crono_bloco_item_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_item_desliga: migração 39
CREATE TRIGGER crono_sujo_item_desliga AFTER DELETE ON crono_bloco_item_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

-- crono_sujo_item_religa: migração 39
CREATE TRIGGER crono_sujo_item_religa AFTER UPDATE ON crono_bloco_item_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_bloco_novo: migração 39
CREATE TRIGGER crono_sujo_bloco_novo AFTER INSERT ON crono_bloco_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.chave);
END;

-- crono_sujo_bloco_muda: migração 39
CREATE TRIGGER crono_sujo_bloco_muda AFTER UPDATE OF cargo, data, chave, tipo, simulado ON crono_bloco_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.chave), (NEW.cargo, NEW.data, NEW.chave);
END;

-- crono_sujo_material_feito: migração 39
CREATE TRIGGER crono_sujo_material_feito AFTER INSERT ON material_feito
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = NEW.material;
END;

-- crono_sujo_material_desfeito: migração 39
CREATE TRIGGER crono_sujo_material_desfeito AFTER DELETE ON material_feito
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = OLD.material;
END;

-- crono_sujo_material_refeito: migração 39
CREATE TRIGGER crono_sujo_material_refeito AFTER UPDATE ON material_feito
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos
    WHERE material IN (OLD.material, NEW.material);
END;

-- crono_sujo_material_muda: migração 39
CREATE TRIGGER crono_sujo_material_muda AFTER UPDATE OF chave, excluido_em ON material
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material IN (OLD.chave, NEW.chave);
END;

-- crono_sujo_material_sai: migração 39
CREATE TRIGGER crono_sujo_material_sai AFTER DELETE ON material
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = OLD.chave;
END;

-- crono_sujo_material_entra: migração 39
CREATE TRIGGER crono_sujo_material_entra AFTER INSERT ON material
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = NEW.chave;
END;

-- crono_sujo_bateria_conta: migração 39
CREATE TRIGGER crono_sujo_bateria_conta AFTER INSERT ON resumo_bateria
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = NEW.bateria;
END;

-- crono_sujo_bateria_reconta: migração 39
CREATE TRIGGER crono_sujo_bateria_reconta AFTER UPDATE ON resumo_bateria
WHEN OLD.bateria IS NOT NEW.bateria OR OLD.questoes IS NOT NEW.questoes OR OLD.feitas IS NOT NEW.feitas
  OR OLD.ultima_em IS NOT NEW.ultima_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria, NEW.bateria);
END;

-- crono_sujo_bateria_sem_conta: migração 39
CREATE TRIGGER crono_sujo_bateria_sem_conta AFTER DELETE ON resumo_bateria
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = OLD.bateria;
END;

-- crono_sujo_bateria_muda: migração 39
CREATE TRIGGER crono_sujo_bateria_muda AFTER UPDATE OF chave, excluido_em ON bateria_todos
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave, NEW.chave);
END;

-- crono_sujo_bateria_entra: migração 39
CREATE TRIGGER crono_sujo_bateria_entra AFTER INSERT ON bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = NEW.chave;
END;

-- crono_sujo_bateria_sai: migração 39
CREATE TRIGGER crono_sujo_bateria_sai AFTER DELETE ON bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = OLD.chave;
END;

-- crono_sujo_discursiva_resposta: migração 39
CREATE TRIGGER crono_sujo_discursiva_resposta AFTER INSERT ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = NEW.discursiva;
END;

-- crono_sujo_discursiva_sem_resposta: migração 39
CREATE TRIGGER crono_sujo_discursiva_sem_resposta AFTER DELETE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = OLD.discursiva;
END;

-- crono_sujo_discursiva_resposta_muda: migração 39
CREATE TRIGGER crono_sujo_discursiva_resposta_muda AFTER UPDATE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos
    WHERE discursiva IN (OLD.discursiva, NEW.discursiva);
END;

-- crono_sujo_discursiva_corrigida: migração 39
CREATE TRIGGER crono_sujo_discursiva_corrigida AFTER INSERT ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cd.cargo, cd.data, cd.bloco
    FROM discursiva_resposta AS r
    JOIN crono_bloco_discursiva_todos AS cd ON cd.discursiva = r.discursiva
    WHERE r.id IN (NEW.resposta);
END;

-- crono_sujo_discursiva_descorrigida: migração 39
CREATE TRIGGER crono_sujo_discursiva_descorrigida AFTER DELETE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cd.cargo, cd.data, cd.bloco
    FROM discursiva_resposta AS r
    JOIN crono_bloco_discursiva_todos AS cd ON cd.discursiva = r.discursiva
    WHERE r.id IN (OLD.resposta);
END;

-- crono_sujo_discursiva_recorrigida: migração 39
CREATE TRIGGER crono_sujo_discursiva_recorrigida AFTER UPDATE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cd.cargo, cd.data, cd.bloco
    FROM discursiva_resposta AS r
    JOIN crono_bloco_discursiva_todos AS cd ON cd.discursiva = r.discursiva
    WHERE r.id IN (OLD.resposta, NEW.resposta);
END;

-- crono_sujo_discursiva_muda: migração 39
CREATE TRIGGER crono_sujo_discursiva_muda AFTER UPDATE OF chave, excluido_em ON discursiva
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos
    WHERE discursiva IN (OLD.chave, NEW.chave);
END;

-- crono_sujo_discursiva_entra: migração 39
CREATE TRIGGER crono_sujo_discursiva_entra AFTER INSERT ON discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = NEW.chave;
END;

-- crono_sujo_discursiva_sai: migração 39
CREATE TRIGGER crono_sujo_discursiva_sai AFTER DELETE ON discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = OLD.chave;
END;

-- crono_sujo_simulado_sessao_nova: migração 39
CREATE TRIGGER crono_sujo_simulado_sessao_nova AFTER INSERT ON simulado_sessao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (NEW.simulado);
END;

-- crono_sujo_simulado_sessao: migração 39
CREATE TRIGGER crono_sujo_simulado_sessao AFTER UPDATE ON simulado_sessao
WHEN OLD.simulado IS NOT NEW.simulado OR OLD.entregue_em IS NOT NEW.entregue_em
  OR OLD.descartada_em IS NOT NEW.descartada_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.simulado, NEW.simulado);
END;

-- crono_sujo_simulado_sessao_sai: migração 39
CREATE TRIGGER crono_sujo_simulado_sessao_sai AFTER DELETE ON simulado_sessao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.simulado);
END;

-- crono_sujo_simulado_muda: migração 39
CREATE TRIGGER crono_sujo_simulado_muda AFTER UPDATE OF chave, excluido_em ON simulado_todos
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.chave, NEW.chave);
END;

-- crono_sujo_simulado_entra: migração 39
CREATE TRIGGER crono_sujo_simulado_entra AFTER INSERT ON simulado_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (NEW.chave);
END;

-- crono_sujo_simulado_sai: migração 39
CREATE TRIGGER crono_sujo_simulado_sai AFTER DELETE ON simulado_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.chave);
END;

-- crono_sujo_nota_revisada: migração 39
CREATE TRIGGER crono_sujo_nota_revisada AFTER INSERT ON nota_revisao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM nota_item AS ni
    JOIN item_ancestral AS a ON a.item = ni.item
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE ni.nota IN (NEW.nota);
END;

-- crono_sujo_nota_desrevisada: migração 39
CREATE TRIGGER crono_sujo_nota_desrevisada AFTER DELETE ON nota_revisao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM nota_item AS ni
    JOIN item_ancestral AS a ON a.item = ni.item
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE ni.nota IN (OLD.nota);
END;

-- crono_sujo_nota_rerevisada: migração 39
CREATE TRIGGER crono_sujo_nota_rerevisada AFTER UPDATE ON nota_revisao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM nota_item AS ni
    JOIN item_ancestral AS a ON a.item = ni.item
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE ni.nota IN (OLD.nota, NEW.nota);
END;

-- crono_sujo_nota_liga: migração 39
CREATE TRIGGER crono_sujo_nota_liga AFTER INSERT ON nota_item
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM item_ancestral AS a
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE a.item IN (NEW.item);
END;

-- crono_sujo_nota_desliga: migração 39
CREATE TRIGGER crono_sujo_nota_desliga AFTER DELETE ON nota_item
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM item_ancestral AS a
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE a.item IN (OLD.item);
END;

-- crono_sujo_nota_religa: migração 39
CREATE TRIGGER crono_sujo_nota_religa AFTER UPDATE ON nota_item
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM item_ancestral AS a
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE a.item IN (OLD.item, NEW.item);
END;

-- crono_sujo_nota_muda: migração 39
CREATE TRIGGER crono_sujo_nota_muda AFTER UPDATE OF chave, excluido_em ON nota
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM nota_item AS ni
    JOIN item_ancestral AS a ON a.item = ni.item
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE ni.nota IN (OLD.chave, NEW.chave);
END;

-- crono_sujo_nota_sai: migração 39
CREATE TRIGGER crono_sujo_nota_sai AFTER DELETE ON nota
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM nota_item AS ni
    JOIN item_ancestral AS a ON a.item = ni.item
    JOIN crono_bloco_item_todos AS bi ON bi.item = a.ancestral
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE ni.nota IN (OLD.chave);
END;

-- crono_sujo_arvore_entra: migração 39
CREATE TRIGGER crono_sujo_arvore_entra AFTER INSERT ON item_ancestral
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM crono_bloco_item_todos AS bi
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE bi.item IN (NEW.ancestral);
END;

-- crono_sujo_arvore_sai: migração 39
CREATE TRIGGER crono_sujo_arvore_sai AFTER DELETE ON item_ancestral
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM crono_bloco_item_todos AS bi
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE bi.item IN (OLD.ancestral);
END;

-- crono_sujo_arvore_muda: migração 39
CREATE TRIGGER crono_sujo_arvore_muda AFTER UPDATE ON item_ancestral
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM crono_bloco_item_todos AS bi
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE bi.item IN (OLD.ancestral, NEW.ancestral);
END;

-- crono_sujo_virada: migração 39
CREATE TRIGGER crono_sujo_virada AFTER UPDATE ON resumo_virada
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE tipo = 'revisao';
END;

-- diario_discursiva_conferida: migração 40
CREATE TRIGGER diario_discursiva_conferida AFTER UPDATE OF conferida ON discursiva_resposta
WHEN NOT diario_quieto() AND OLD.conferida IS NOT NEW.conferida
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva-resposta/' || NEW.id, 'alterou',
            json_object('discursiva', NEW.discursiva, 'conferida', NEW.conferida));
END;

-- diario_discursiva_marcada_inclui: migração 41
CREATE TRIGGER diario_discursiva_marcada_inclui AFTER INSERT ON discursiva_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva/' || NEW.discursiva, 'marcou');
END;

-- diario_discursiva_marcada_apaga: migração 41
CREATE TRIGGER diario_discursiva_marcada_apaga AFTER DELETE ON discursiva_marcada
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva/' || OLD.discursiva, 'desmarcou');
END;

-- diario_discursiva_percebida: migração 41
CREATE TRIGGER diario_discursiva_percebida AFTER UPDATE OF percebida ON discursiva_resposta
WHEN NOT diario_quieto() AND OLD.percebida IS NOT NEW.percebida
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva-resposta/' || NEW.id, 'alterou',
            json_object('discursiva', NEW.discursiva, 'dificuldade', NEW.percebida));
END;

-- crono_sujo_bateria_discursiva_entra: migração 42
CREATE TRIGGER crono_sujo_bateria_discursiva_entra AFTER INSERT ON bateria_discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = NEW.bateria;
END;

-- crono_sujo_bateria_discursiva_sai: migração 42
CREATE TRIGGER crono_sujo_bateria_discursiva_sai AFTER DELETE ON bateria_discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = OLD.bateria;
END;

-- crono_sujo_bateria_discursiva_muda: migração 42
CREATE TRIGGER crono_sujo_bateria_discursiva_muda AFTER UPDATE ON bateria_discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos
    WHERE bateria IN (OLD.bateria, NEW.bateria);
END;

-- crono_sujo_bateria_resposta: migração 42
CREATE TRIGGER crono_sujo_bateria_resposta AFTER INSERT ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva = NEW.discursiva;
END;

-- crono_sujo_bateria_resposta_sai: migração 42
CREATE TRIGGER crono_sujo_bateria_resposta_sai AFTER DELETE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva = OLD.discursiva;
END;

-- crono_sujo_bateria_resposta_muda: migração 42
CREATE TRIGGER crono_sujo_bateria_resposta_muda AFTER UPDATE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva IN (OLD.discursiva, NEW.discursiva);
END;

-- crono_sujo_bateria_corrigida: migração 42
CREATE TRIGGER crono_sujo_bateria_corrigida AFTER INSERT ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM discursiva_resposta AS r
    JOIN bateria_discursiva AS bd ON bd.discursiva = r.discursiva
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE r.id = NEW.resposta;
END;

-- crono_sujo_bateria_descorrigida: migração 42
CREATE TRIGGER crono_sujo_bateria_descorrigida AFTER DELETE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM discursiva_resposta AS r
    JOIN bateria_discursiva AS bd ON bd.discursiva = r.discursiva
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE r.id = OLD.resposta;
END;

-- crono_sujo_bateria_recorrigida: migração 42
CREATE TRIGGER crono_sujo_bateria_recorrigida AFTER UPDATE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM discursiva_resposta AS r
    JOIN bateria_discursiva AS bd ON bd.discursiva = r.discursiva
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE r.id IN (OLD.resposta, NEW.resposta);
END;

-- crono_sujo_bateria_discursiva_viva: migração 42
CREATE TRIGGER crono_sujo_bateria_discursiva_viva AFTER UPDATE OF chave, excluido_em ON discursiva
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT cb.cargo, cb.data, cb.bloco
    FROM bateria_discursiva AS bd
    JOIN crono_bloco_bateria_todos AS cb ON cb.bateria = bd.bateria
    WHERE bd.discursiva IN (OLD.chave, NEW.chave);
END;

-- youtube_sem_material_troca: migração 45
CREATE TRIGGER youtube_sem_material_troca
AFTER UPDATE OF youtube ON material
WHEN OLD.youtube IS NOT NULL AND OLD.youtube IS NOT NEW.youtube
BEGIN
    DELETE FROM youtube
    WHERE id = OLD.youtube AND NOT EXISTS (SELECT 1 FROM material WHERE youtube = OLD.youtube);
END;

-- youtube_sem_material_saida: migração 45
CREATE TRIGGER youtube_sem_material_saida
AFTER DELETE ON material
WHEN OLD.youtube IS NOT NULL
BEGIN
    DELETE FROM youtube
    WHERE id = OLD.youtube AND NOT EXISTS (SELECT 1 FROM material WHERE youtube = OLD.youtube);
END;

-- mudanca_imutavel: migração 19, 46
CREATE TRIGGER mudanca_imutavel BEFORE UPDATE ON mudanca
BEGIN
    SELECT RAISE(ABORT, 'o diário de mudanças não muda: só recebe linhas novas');
END;

-- diario_tentativa_inclui: migração 19, 46
CREATE TRIGGER diario_tentativa_inclui AFTER INSERT ON tentativa WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            coalesce((SELECT cargo FROM bateria_todos WHERE chave = NEW.bateria),
                     (SELECT s.cargo FROM simulado_sessao AS x
                      JOIN simulado_todos AS s ON s.chave = x.simulado WHERE x.id = NEW.sessao),
                     (SELECT c.chave FROM questao_item AS p JOIN cargo AS c
                          ON p.item > c.chave || '/' AND p.item < c.chave || '0'
                      WHERE p.questao = NEW.questao AND p.principal)),
            'questao', NEW.questao, 'respondeu', json_object('tentativa', NEW.id));
END;

-- diario_personalizacao_inclui: migração 49
CREATE TRIGGER diario_personalizacao_inclui AFTER INSERT ON personalizacao
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), nullif(NEW.cargo, ''),
            'configuracao', NEW.chave, 'personalizou',
            json_object('alvo', nullif(NEW.alvo, ''), 'por', NEW.por, 'valor', json(NEW.valor),
                        'motivo', NEW.motivo));
END;

-- diario_personalizacao_altera: migração 49
CREATE TRIGGER diario_personalizacao_altera AFTER UPDATE ON personalizacao
WHEN NEW.valor IS NOT OLD.valor OR NEW.motivo IS NOT OLD.motivo
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), nullif(NEW.cargo, ''),
            'configuracao', NEW.chave, 'personalizou',
            json_object('alvo', nullif(NEW.alvo, ''), 'por', NEW.por, 'valor', json(NEW.valor),
                        'motivo', NEW.motivo));
END;

-- diario_personalizacao_apaga: migração 49
CREATE TRIGGER diario_personalizacao_apaga AFTER DELETE ON personalizacao
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(), nullif(OLD.cargo, ''),
            'configuracao', OLD.chave, 'personalizou',
            json_object('alvo', nullif(OLD.alvo, ''), 'por', OLD.por, 'padrao', json('true')));
END;

-- crono_bloco_sujo_refaz: migração 39, 50
CREATE TRIGGER crono_bloco_sujo_refaz AFTER INSERT ON crono_bloco_sujo
BEGIN
    DELETE FROM crono_bloco_sujo WHERE rowid = NEW.rowid;
    -- Sem itens, sem linha.
    DELETE FROM crono_bloco_andamento_todos
    WHERE cargo = NEW.cargo AND data = NEW.data AND bloco = NEW.bloco
      AND NOT EXISTS (SELECT 1 FROM v_bloco_item_todos AS i
                      WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.bloco);
    -- O andamento, só de um bloco que existe e tem itens (no meio da cascata que apaga um dia, ele
    -- já saiu, e a linha dele foi junto).
    INSERT INTO crono_bloco_andamento_todos (cargo, data, bloco, itens, feitos, aguardando,
                                             ultimo_em, agente)
    SELECT NEW.cargo, NEW.data, NEW.bloco, c.itens, c.feitos, c.aguardando, c.ultimo_em, c.agente
    FROM (SELECT count(*) AS itens, count(i.feito_em) AS feitos,
                 count(*) FILTER (WHERE i.feito_em IS NULL AND i.aguardando) AS aguardando,
                 max(i.feito_em) AS ultimo_em,
                 count(*) FILTER (WHERE i.feito_em IS NULL AND i.tipo = 'objetivo_agente')
                     AS agente
          FROM v_bloco_item_todos AS i
          WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.bloco) AS c
    WHERE c.itens > 0
      AND EXISTS (SELECT 1 FROM crono_bloco_todos AS b
                  WHERE b.cargo = NEW.cargo AND b.data = NEW.data AND b.chave = NEW.bloco)
    ON CONFLICT (cargo, data, bloco) DO UPDATE
        SET itens = excluded.itens, feitos = excluded.feitos, aguardando = excluded.aguardando,
            ultimo_em = excluded.ultimo_em, agente = excluded.agente;
    -- Com itens, a conclusão é a deles: sai qualquer outra enquanto falta um. Sem itens (ou sem o
    -- bloco, no meio da reescrita de um dia), sai só a automática: a do agente fica, presa à
    -- chave, como o resto do progresso.
    DELETE FROM crono_bloco_feito_todos
    WHERE cargo = NEW.cargo AND data = NEW.data AND bloco = NEW.bloco
      AND CASE WHEN EXISTS (SELECT 1 FROM crono_bloco_andamento_todos AS a
                            WHERE a.cargo = NEW.cargo AND a.data = NEW.data
                              AND a.bloco = NEW.bloco AND a.itens > 0)
               THEN NOT EXISTS (SELECT 1 FROM crono_bloco_andamento_todos AS a
                                WHERE a.cargo = NEW.cargo AND a.data = NEW.data
                                  AND a.bloco = NEW.bloco AND a.feitos = a.itens)
               ELSE por = 'auto' END;
    INSERT INTO crono_bloco_feito_todos (cargo, data, bloco, concluido_em, por)
    SELECT a.cargo, a.data, a.bloco, a.ultimo_em, 'auto'
    FROM crono_bloco_andamento_todos AS a
    WHERE a.cargo = NEW.cargo AND a.data = NEW.data AND a.bloco = NEW.bloco
      AND a.itens > 0 AND a.feitos = a.itens
    ON CONFLICT (cargo, data, bloco) DO UPDATE
        SET concluido_em = excluded.concluido_em, por = 'auto', nota = NULL
        WHERE crono_bloco_feito_todos.concluido_em IS NOT excluded.concluido_em
           OR crono_bloco_feito_todos.por IS NOT 'auto';
END;

-- crono_sujo_tarefa_entra: migração 50
CREATE TRIGGER crono_sujo_tarefa_entra AFTER INSERT ON crono_tarefa_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_tarefa_sai: migração 50
CREATE TRIGGER crono_sujo_tarefa_sai AFTER DELETE ON crono_tarefa_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

-- crono_sujo_tarefa_muda: migração 50
CREATE TRIGGER crono_sujo_tarefa_muda AFTER UPDATE ON crono_tarefa_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_tarefa_feita: migração 50
CREATE TRIGGER crono_sujo_tarefa_feita AFTER INSERT ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

-- crono_sujo_tarefa_desfeita: migração 50
CREATE TRIGGER crono_sujo_tarefa_desfeita AFTER DELETE ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

-- crono_sujo_tarefa_refeita: migração 50
CREATE TRIGGER crono_sujo_tarefa_refeita AFTER UPDATE ON crono_tarefa_feito_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

PRAGMA user_version = 50;
