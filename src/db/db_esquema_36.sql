-- db_esquema_36.sql — as questões discursivas (brain/API/conteudo/discursivas.md).
--
-- Um domínio ao lado das objetivas, de propósito: a resposta é um texto, a correção é um documento
-- do agente e não há certo ou errado na hora. As contas de acerto (tentativa, as contas prontas, a
-- Evolução) continuam só das objetivas.
--
-- discursiva: a questão (curta, discursiva, redação ou peça), do cargo pelo item principal, com o
-- que a ajuda a corrigir (as respostas aceitas da curta, o padrão de resposta, a grade de
-- critérios) e os limites da folha (linhas e tempo). Entra pelo arquivo "concurseiro-discursivas".
-- discursiva_resposta: o que o dono escreveu, imutável (reescrever é outra resposta), com as linhas
-- da folha como ele as viu (o byte em que cada linha visual começa) e a conferência rápida do app
-- na curta.
-- discursiva_correcao (com os critérios e os apontamentos): a correção do agente, pelo arquivo
-- "concurseiro-correcoes" (reimportar troca a correção da resposta).
--
-- O diário anota a resposta do dono (questao, "discursiva-resposta/<id>"); a importação anota as
-- questões e as correções.
--
-- Roda como as anteriores: numa transação, sobre a versão 35, e termina gravando
-- PRAGMA user_version = 36.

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

-- A grade de correção da questão (opcional): os critérios, na ordem, com os pontos de cada um
-- (centésimos; a soma é a nota máxima) e o que cada um cobra.
CREATE TABLE discursiva_criterio (
    discursiva TEXT NOT NULL REFERENCES discursiva (chave),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 12),
    nome       TEXT NOT NULL CHECK (length(nome) BETWEEN 1 AND 80),
    pontos     INTEGER NOT NULL CHECK (pontos BETWEEN 1 AND 100000),
    descricao  TEXT CHECK (length(descricao) BETWEEN 1 AND 600),
    PRIMARY KEY (discursiva, ordem)
) STRICT, WITHOUT ROWID;

-- Os itens do edital que a questão cobre (como questao_item): o primeiro é o principal (o cargo e o
-- lugar dela).
CREATE TABLE discursiva_item (
    discursiva TEXT NOT NULL REFERENCES discursiva (chave),
    item       TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    ordem      INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 7),
    principal  INTEGER NOT NULL CHECK (principal IN (0, 1)),
    PRIMARY KEY (discursiva, item)
) STRICT, WITHOUT ROWID;

CREATE UNIQUE INDEX discursiva_item_principal ON discursiva_item (discursiva) WHERE principal;
CREATE INDEX discursiva_item_item ON discursiva_item (item);

-- A resposta do dono, imutável. linhas: as linhas da folha como ele as viu ao enviar (lista JSON do
-- byte em que cada linha visual começa; a curta, [0]); conferida: a conferência do app na curta
-- (contra as respostas aceitas, sem acento, maiúsculas nem pontuação final).
CREATE TABLE discursiva_resposta (
    id         INTEGER PRIMARY KEY,
    discursiva TEXT NOT NULL REFERENCES discursiva (chave),
    versao     INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    numero     INTEGER NOT NULL CHECK (numero >= 1),
    texto      TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 40000),
    linhas     TEXT NOT NULL CHECK (json_valid(linhas) AND json_type(linhas) = 'array'),
    segundos   INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    conferida  TEXT CHECK (conferida IN ('certa', 'errada')),
    enviada_em TEXT NOT NULL CHECK (datetime(enviada_em) IS enviada_em),
    UNIQUE (discursiva, numero)
) STRICT;

CREATE INDEX discursiva_resposta_dia ON discursiva_resposta (enviada_em);

-- A correção do agente: o veredito, a nota (centésimos, sobre a máxima), o resumo de uma linha e o
-- documento livre (markdown, como as notas, que cita os apontamentos por link).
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

-- A nota de cada critério na correção (a grade da questão ou a que o agente quiser).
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

-- Um apontamento: o trecho da resposta (inicio e fim em bytes do texto, achados na importação a
-- partir do trecho citado), o tipo (a cor), a categoria livre, o título, o comentário em markdown e
-- a sugestão de reescrita.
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

-- ---- O diário de mudanças ----------------------------------------------------------------------

CREATE TRIGGER diario_discursiva_resposta AFTER INSERT ON discursiva_resposta
WHEN NOT diario_quieto()
BEGIN
    INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
    VALUES (strftime('%Y-%m-%d %H:%M:%S', 'now', 'localtime'), ator_atual(),
            (SELECT cargo FROM v_escopo), 'questao', 'discursiva-resposta/' || NEW.id, 'criou',
            json_object('discursiva', NEW.discursiva));
END;

-- ---- Visões (a ferramenta) ---------------------------------------------------------------------

-- As discursivas vivas do cargo em uso, com o lugar no edital, as respostas e a última correção.
CREATE VIEW v_discursiva AS
SELECT d.chave, d.tipo, d.titulo, d.tema, d.estado, d.dificuldade, d.origem, d.banca, d.ano,
       d.linhas_min, d.linhas_max, d.tempo_min, d.versao, d.autor, d.lote,
       loc.materia, m.nome AS materia_nome, p.item AS principal, loc.rotulo,
       (SELECT count(*) FROM discursiva_criterio AS c WHERE c.discursiva = d.chave) AS criterios,
       (SELECT count(*) FROM discursiva_resposta AS r WHERE r.discursiva = d.chave) AS respostas,
       (SELECT count(*) FROM discursiva_resposta AS r
        WHERE r.discursiva = d.chave
          AND NOT EXISTS (SELECT 1 FROM discursiva_correcao AS c WHERE c.resposta = r.id)
          AND coalesce(r.conferida, '') <> 'certa') AS pendentes,
       d.criado_em, d.alterado_em
FROM discursiva AS d
JOIN discursiva_item AS p ON p.discursiva = d.chave AND p.principal
JOIN item_arvore AS loc ON loc.item = p.item AND loc.cargo = (SELECT cargo FROM v_escopo)
JOIN item AS m ON m.chave = loc.materia
WHERE d.excluido_em IS NULL;

-- As respostas do dono (do cargo em uso), com o estado da correção: pendente (espera o agente),
-- conferida (a curta que o app conferiu certa) ou corrigida.
CREATE VIEW v_discursiva_resposta AS
SELECT r.id, r.discursiva, d.tipo, d.titulo, r.versao, r.numero, r.enviada_em, r.segundos,
       r.conferida, length(r.texto) AS caracteres, json_array_length(r.linhas) AS linhas,
       CASE WHEN c.resposta IS NOT NULL THEN 'corrigida'
            WHEN r.conferida = 'certa' THEN 'conferida'
            ELSE 'pendente' END AS estado,
       c.veredito, c.nota, c.nota_max, c.resumo, c.autor AS corrigida_por, c.corrigida_em,
       (SELECT count(*) FROM discursiva_apontamento AS a WHERE a.resposta = r.id) AS apontamentos
FROM discursiva_resposta AS r
JOIN v_discursiva AS d ON d.chave = r.discursiva
LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id;

CREATE VIEW v_discursiva_apontamento AS
SELECT a.resposta, a.numero, a.tipo, a.categoria, a.titulo, a.trecho, a.inicio, a.fim,
       a.comentario, a.sugestao
FROM discursiva_apontamento AS a
JOIN v_discursiva_resposta AS r ON r.id = a.resposta;

PRAGMA user_version = 36;
