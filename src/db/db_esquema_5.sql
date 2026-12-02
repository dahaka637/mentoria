-- db_esquema_5.sql — migração 5: as questões (com textos-base, versões, baterias, tentativas e as
-- marcadas para revisão), os simulados (sessões, respostas, nota), as observações do agente na
-- Evolução, a ligação dos blocos do cronograma a materiais e a uma bateria, e as visões de análise
-- (descritas em brain/API/banco-de-dados.md e brain/API/conteudo/questoes.md).
--
-- Roda como as anteriores: numa transação, instrução por instrução, sobre a versão 4, e termina
-- gravando PRAGMA user_version = 5. Depois de publicada, não muda mais. Nada aqui depende das
-- funções que o programa registra na conexão: o esquema e as visões abrem em qualquer sqlite3.
--
-- Definição × progresso. ia_lote, texto_base, questao (com alternativa, questao_item e
-- questao_versao), bateria (com bateria_questao), simulado (com simulado_questao) e observacao são a
-- DEFINIÇÃO: só a importação escreve. tentativa, questao_marcada, simulado_sessao e
-- simulado_resposta são o PROGRESSO: só o app escreve, presos às chaves (sem chave estrangeira para
-- as definições, que podem ter lápide), como as marcações do edital.
--
-- Nada se perde. Mudar uma questão guarda uma versão nova (questao_versao tem todas, a atual
-- inclusive) e a tentativa guarda a versão que o dono viu; apagar deixa uma lápide (excluido_em),
-- como nas notas e nos materiais. Uma tentativa nunca muda nem sai (dois gatilhos); só a dificuldade
-- percebida se grava depois de responder.

-- ---- Cronograma: o que um bloco leva --------------------------------------------------------
-- Um bloco cita materiais (chaves de material, na ordem do arquivo) e uma bateria (chave). Sem
-- chave estrangeira, como as ligações ao edital: o progresso e o histórico do dia valem mesmo que o
-- material ou a bateria saiam depois. Fica antes de recriar v_crono_dia_json (um ALTER TABLE relê
-- todas as visões).
ALTER TABLE crono_bloco ADD COLUMN bateria TEXT
    CHECK (bateria IS NULL OR (length(bateria) BETWEEN 1 AND 64
                               AND bateria NOT GLOB '*[^a-z0-9-]*'));

CREATE TABLE crono_bloco_material (
    data     TEXT NOT NULL,
    bloco    TEXT NOT NULL,
    material TEXT NOT NULL CHECK (length(material) BETWEEN 1 AND 64
                                  AND material NOT GLOB '*[^a-z0-9-]*'),
    ordem    INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 5),
    PRIMARY KEY (data, bloco, material),
    FOREIGN KEY (data, bloco) REFERENCES crono_bloco (data, chave) ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

-- "Em que blocos este material (esta bateria) entra?"
CREATE INDEX crono_bloco_material_material ON crono_bloco_material (material);
CREATE INDEX crono_bloco_bateria ON crono_bloco (bateria) WHERE bateria IS NOT NULL;

-- O dia no formato do arquivo, agora com "materiais" e "bateria" (a definição da migração 2, mais
-- esses dois campos). Importar o que ela devolve, sem mudar nada, dá "igual".
DROP VIEW v_crono_dia_json;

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
    origem AS (
        SELECT data, bloco, json_group_array(origem_data || '/' || origem_bloco ORDER BY ordem) AS j
        FROM crono_bloco_origem
        GROUP BY data, bloco
    ),
    tarefa AS (
        SELECT data, bloco,
               json_group_array(json_patch('{}', json_object('chave', chave, 'texto', texto,
                                                             'meta', meta, 'unidade', unidade,
                                                             'item', item))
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
                   'bateria', b.bateria, 'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
        LEFT JOIN material AS m ON m.data = b.data AND m.bloco = b.chave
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

-- ---- Vocabulário -----------------------------------------------------------------------------
-- Dado, não código, como crono_tipo: o app lê o nome, os agentes leem a descrição (especificação,
-- seção 11.4). Uma origem nova é uma migração nova.

CREATE TABLE questao_origem (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

INSERT INTO questao_origem (chave, ordem, nome, descricao) VALUES
    ('real', 1, 'Prova real',
     'Questão de uma prova oficial: banca, ano e órgão são obrigatórios; cargo, prova e número quando conhecidos.'),
    ('adaptada', 2, 'Adaptada',
     'Derivada de uma questão real ou de um texto, com a alteração identificada em fonte; sem alegar originalidade oficial.'),
    ('gerada', 3, 'Gerada por IA',
     'Escrita por um agente: nunca leva banca, ano, órgão, cargo, prova nem número, para não passar por prova real.'),
    ('usuario', 4, 'Do dono',
     'Trazida pelo dono, com a proveniência que ele definiu; não se presume correta.');

CREATE TABLE questao_dificuldade (
    chave TEXT PRIMARY KEY,
    ordem INTEGER NOT NULL UNIQUE,
    nome  TEXT NOT NULL
) STRICT, WITHOUT ROWID;

INSERT INTO questao_dificuldade (chave, ordem, nome) VALUES
    ('facil', 1, 'Fácil'), ('media', 2, 'Média'), ('dificil', 3, 'Difícil');

-- ---- Definição -------------------------------------------------------------------------------

-- Uma linha por importação que mudou algo (questões, baterias, simulados ou observações): quem
-- escreveu, quando leu o banco (escrito_em, a base da recusa de arquivo velho) e quando entrou.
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

-- Um texto-base: o texto que várias questões comentam (uma interpretação de texto, uma tabela).
-- Imutável depois que uma questão com tentativas o cita (a importação recusa).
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

-- Uma questão. gabarito: a letra (multipla) ou 'certo'/'errado' (certo_errado). estado:
-- candidata (ainda não conferida), validada (a única que entra em bateria, simulado e contas),
-- suspensa (dúvida: fora de tudo até ser revista) ou anulada (a banca anulou). validacao e
-- validada_em: como e quando foi conferida (obrigatórios na validada). versao sobe a cada mudança do
-- CONTEÚDO (enunciado, alternativas, gabarito, itens, origem...); estado e validação mudam sem
-- versão nova. Os campos de prova real só existem em questão que não é gerada.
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

-- Na versão atual. texto e explicacao: o que a alternativa diz e por que está certa ou errada
-- (obrigatórios: a correção do treino explica cada uma). letra: A a E, sem lacuna (a importação
-- confere).
CREATE TABLE alternativa (
    questao    TEXT NOT NULL REFERENCES questao (chave),
    letra      TEXT NOT NULL CHECK (letra IN ('A', 'B', 'C', 'D', 'E')),
    texto      TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 4000),
    explicacao TEXT NOT NULL CHECK (length(explicacao) BETWEEN 1 AND 4000),
    PRIMARY KEY (questao, letra)
) STRICT, WITHOUT ROWID;

-- Os itens do edital que a questão cobre (chave completa), o primeiro e principal (o lugar dela no
-- acervo). Sem chave estrangeira para item: a ligação sobrevive à reimportação do edital.
CREATE TABLE questao_item (
    questao   TEXT NOT NULL REFERENCES questao (chave),
    item      TEXT NOT NULL CHECK (item NOT GLOB '*[^a-z0-9/-]*'),
    ordem     INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 7),
    principal INTEGER NOT NULL CHECK (principal IN (0, 1)),
    PRIMARY KEY (questao, item)
) STRICT, WITHOUT ROWID;

CREATE UNIQUE INDEX questao_item_principal ON questao_item (questao) WHERE principal;
CREATE INDEX questao_item_item ON questao_item (item);

-- Todas as versões, a atual inclusive. conteudo: o conteúdo inteiro da versão (enunciado,
-- alternativas com explicações, itens, origem...) em JSON, na forma canônica que a importação
-- compara. motivo: por que o gabarito ou o formato mudou (obrigatório quando já havia tentativas).
CREATE TABLE questao_versao (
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
) STRICT, WITHOUT ROWID;

-- Uma bateria: as questões em ordem (a ordem da resolução). Só questões validadas entram; o
-- conjunto não muda depois da primeira tentativa nela. A ligação a um bloco do cronograma é do
-- bloco (crono_bloco.bateria): uma fonte só, que a reimportação do dia reescreve.
CREATE TABLE bateria (
    chave         TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                          AND chave NOT GLOB '*[^a-z0-9-]*'),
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

CREATE TABLE bateria_questao (
    bateria TEXT NOT NULL REFERENCES bateria (chave),
    questao TEXT NOT NULL REFERENCES questao (chave),
    ordem   INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 100),
    PRIMARY KEY (bateria, questao),
    UNIQUE (bateria, ordem)
) STRICT, WITHOUT ROWID;

CREATE INDEX bateria_questao_questao ON bateria_questao (questao);

-- Um simulado do cargo (cargo: a chave dele quando foi importado). As regras da prova vêm do
-- edital, e o que a nota usa fica gravado (minimo_centesimos aqui; materia e valor_centesimos em
-- cada simulado_questao): reimportar o edital depois não muda a nota de uma sessão.
-- duracao_min: o tempo da prova. O conjunto de questões não muda depois da primeira sessão.
CREATE TABLE simulado (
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

CREATE TABLE simulado_questao (
    simulado         TEXT NOT NULL REFERENCES simulado (chave),
    questao          TEXT NOT NULL REFERENCES questao (chave),
    ordem            INTEGER NOT NULL CHECK (ordem BETWEEN 1 AND 300),
    materia          TEXT NOT NULL,
    valor_centesimos INTEGER NOT NULL CHECK (valor_centesimos BETWEEN 1 AND 100000),
    PRIMARY KEY (simulado, questao),
    UNIQUE (simulado, ordem)
) STRICT, WITHOUT ROWID;

CREATE INDEX simulado_questao_questao ON simulado_questao (questao);

-- Uma observação do agente na Evolução (um item de um relatório; os do mesmo lote são o mesmo
-- relatório). Registro: não se muda. tipo: atencao, recomendacao ou avanco. base: o que foi
-- analisado. acao e dia: o que o plano já fez a respeito e o dia dele no cronograma.
CREATE TABLE observacao (
    chave        TEXT PRIMARY KEY CHECK (length(chave) BETWEEN 1 AND 64
                                         AND chave NOT GLOB '*[^a-z0-9-]*'),
    tipo         TEXT NOT NULL CHECK (tipo IN ('atencao', 'recomendacao', 'avanco')),
    data         TEXT NOT NULL CHECK (date(data) IS data),
    texto        TEXT NOT NULL CHECK (length(texto) BETWEEN 1 AND 2000),
    base         TEXT NOT NULL CHECK (length(base) BETWEEN 1 AND 200),
    acao         TEXT CHECK (length(acao) BETWEEN 1 AND 160),
    dia          TEXT CHECK (date(dia) IS dia),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    lote         INTEGER NOT NULL REFERENCES ia_lote (id),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em)
) STRICT;

CREATE INDEX observacao_data ON observacao (data);

-- ---- Progresso (só o app escreve) ------------------------------------------------------------

-- Cada resposta é um evento. versao: a da questão que o dono viu. numero: 1 na primeira tentativa
-- da questão (em qualquer contexto), 2 na segunda... resposta: a letra ou 'certo'/'errado'; certa:
-- calculada na hora contra o gabarito daquela versão. contexto 'treino' (bateria ou avulsa) ou
-- 'simulado' (gravada na entrega da sessão, que a liga). dificuldade: a percebida, gravada depois.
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

CREATE INDEX tentativa_bateria ON tentativa (bateria, questao) WHERE bateria IS NOT NULL;
CREATE INDEX tentativa_dia ON tentativa (respondida_em);
CREATE UNIQUE INDEX tentativa_sessao ON tentativa (sessao, questao) WHERE sessao IS NOT NULL;

CREATE TRIGGER tentativa_imutavel BEFORE UPDATE ON tentativa
WHEN NEW.id IS NOT OLD.id OR NEW.questao IS NOT OLD.questao OR NEW.versao IS NOT OLD.versao
     OR NEW.numero IS NOT OLD.numero OR NEW.resposta IS NOT OLD.resposta
     OR NEW.certa IS NOT OLD.certa OR NEW.segundos IS NOT OLD.segundos
     OR NEW.contexto IS NOT OLD.contexto OR NEW.bateria IS NOT OLD.bateria
     OR NEW.sessao IS NOT OLD.sessao OR NEW.respondida_em IS NOT OLD.respondida_em
BEGIN
    SELECT RAISE(ABORT, 'uma tentativa não muda: só a dificuldade percebida se grava depois');
END;

CREATE TRIGGER tentativa_permanente BEFORE DELETE ON tentativa
BEGIN
    SELECT RAISE(ABORT, 'uma tentativa não se apaga: o histórico é permanente');
END;

-- Existe = a questão está marcada para revisão, desde marcada_em. Um sinal sobre o conteúdo
-- cobrado (especificação, 11.10), preso à chave da questão.
CREATE TABLE questao_marcada (
    questao     TEXT PRIMARY KEY CHECK (length(questao) BETWEEN 1 AND 64),
    marcada_em  TEXT NOT NULL CHECK (datetime(marcada_em) IS marcada_em)
) STRICT, WITHOUT ROWID;

-- Uma sessão de simulado. limite_em: iniciada_em + duração. Aberta (entregue_em NULL) guarda só as
-- respostas, sem correção; entregue, congela: a nota (centésimos de ponto) e a versão da regra que a
-- calculou, o máximo e o mínimo da época, as contagens e o tempo gasto. Uma sessão aberta por
-- simulado.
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
    segundos         INTEGER CHECK (segundos >= 0),
    CHECK (iniciada_em < limite_em),
    CHECK ((entregue_em IS NULL) = (entregue_por IS NULL)),
    CHECK ((entregue_em IS NULL) = (nota_centesimos IS NULL)),
    CHECK ((entregue_em IS NULL) = (versao_calculo IS NULL)),
    CHECK ((entregue_em IS NULL) = (acertos IS NULL)),
    CHECK ((entregue_em IS NULL) = (maximo_centesimos IS NULL)),
    CHECK ((entregue_em IS NULL) = (segundos IS NULL))
) STRICT;

CREATE UNIQUE INDEX simulado_sessao_aberta ON simulado_sessao (simulado) WHERE entregue_em IS NULL;
CREATE INDEX simulado_sessao_simulado ON simulado_sessao (simulado, iniciada_em);

-- O que está marcado numa sessão: a resposta (NULL = em branco), a versão da questão que o dono viu,
-- "voltar aqui" e o tempo gasto na questão. Sem correção: a nota nasce na entrega.
CREATE TABLE simulado_resposta (
    sessao        INTEGER NOT NULL REFERENCES simulado_sessao (id),
    questao       TEXT NOT NULL,
    resposta      TEXT CHECK (resposta IN ('A', 'B', 'C', 'D', 'E', 'certo', 'errado')),
    versao        INTEGER NOT NULL CHECK (versao BETWEEN 1 AND 1000000),
    marcada       INTEGER NOT NULL CHECK (marcada IN (0, 1)),
    segundos      INTEGER NOT NULL CHECK (segundos BETWEEN 0 AND 86400),
    atualizada_em TEXT NOT NULL CHECK (datetime(atualizada_em) IS atualizada_em),
    PRIMARY KEY (sessao, questao)
) STRICT, WITHOUT ROWID;

-- ---- Visões ----------------------------------------------------------------------------------
-- Contrato estável para os agentes (brain/API/analise.md): colunas só são acrescentadas, por migração nova.
-- A tela lê as mesmas. "Conta" = questão validada e viva (as outras ficam fora dos números). Os
-- itens do edital só têm a-z, 0-9, '-' e '/': os descendentes de K são as chaves entre 'K/' e 'K0'.

-- Cada questão viva (de qualquer estado) cujo item principal é do cargo ativo, com a matéria e o
-- assunto dele (o filho da matéria que o contém; o próprio item na matéria inteira). A questão cujo
-- item principal saiu do edital fica fora até o agente a corrigir (v_questao_sem_item).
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

-- As questões vivas cujo item principal não está no cargo ativo (saiu do edital, ou é de outro
-- cargo): o agente corrige a ligação.
CREATE VIEW v_questao_sem_item AS
SELECT q.chave, q.estado, p.item AS principal
FROM questao AS q
JOIN questao_item AS p ON p.questao = q.chave AND p.principal
WHERE q.excluido_em IS NULL
  AND NOT EXISTS (SELECT 1 FROM v_item AS vi WHERE vi.chave = p.item);

-- Cada questão viva do cargo ativo, com a origem, o local no edital, o resumo das tentativas e a
-- marcação. json: a questão no formato do arquivo de importação (para ler, mudar e importar de
-- volta). primeira_certa: a primeira tentativa foi certa (NULL = nunca respondida); ultima_certa:
-- a última.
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

-- Cada tentativa, com a questão e a matéria dela. primeira: a primeira tentativa da questão (em
-- qualquer contexto); as demais são repetições. conta: a questão está validada e viva (só as que
-- contam entram nos acertos). dia: o dia de estudo (a virada de v_virada).
CREATE VIEW v_tentativa AS
SELECT t.id, t.questao, t.versao, t.numero, t.numero = 1 AS primeira, t.resposta, t.certa,
       t.segundos, t.dificuldade AS dificuldade_percebida, t.contexto, t.bateria, t.sessao,
       t.respondida_em, date(t.respondida_em, (SELECT desvio FROM v_virada)) AS dia,
       q.estado, q.excluido_em IS NULL AND q.estado = 'validada' AS conta, q.origem,
       q.dificuldade AS dificuldade_estimada, loc.principal, loc.rotulo, loc.materia,
       loc.materia_nome, loc.assunto
FROM tentativa AS t
LEFT JOIN questao AS q ON q.chave = t.questao
LEFT JOIN v_questao_local AS loc ON loc.chave = t.questao;

-- As questões do cargo ativo que o dono errou na última tentativa (a lista de "Para rever"), mais
-- as marcadas para revisão (a marcação pode vir com acerto).
CREATE VIEW v_questao_para_rever AS
SELECT q.chave, q.materia, q.materia_nome, q.principal, q.rotulo,
       q.ultima_certa = 0 AS errada, q.marcada_em IS NOT NULL AS marcada, q.marcada_em, q.ultima_em
FROM v_questao AS q
WHERE q.conta AND (q.ultima_certa = 0 OR q.marcada_em IS NOT NULL);

-- Por item do cargo ativo (todos os níveis): as questões validadas no item e abaixo dele (uma
-- questão ligada a dois itens do mesmo ramo conta uma vez) e o acerto nas primeiras tentativas.
-- feitas: com tentativa; primeiras_certas: dessas, certas na primeira.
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

-- Cada bateria viva com o andamento. feitas: questões com tentativa nela; certas: a primeira
-- tentativa de cada uma foi certa; terminada_em: quando a última questão foi respondida (NULL =
-- falta alguma). bloco_data e bloco: o primeiro bloco do cronograma que a cita.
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
       (SELECT blo.data FROM crono_bloco AS blo WHERE blo.bateria = b.chave
        ORDER BY blo.data LIMIT 1) AS bloco_data,
       (SELECT blo.chave FROM crono_bloco AS blo WHERE blo.bateria = b.chave
        ORDER BY blo.data LIMIT 1) AS bloco,
       b.autor, l.chave AS lote, b.criado_em, b.alterado_em
FROM bateria AS b
LEFT JOIN tot ON tot.bateria = b.chave
LEFT JOIN agg ON agg.bateria = b.chave
LEFT JOIN ia_lote AS l ON l.id = b.lote
WHERE b.excluido_em IS NULL;

-- Cada simulado vivo do cargo ativo: o tamanho, a nota máxima (a soma dos valores), o mínimo do
-- cargo, se cobre a prova inteira (cada matéria com as questões do edital) e as sessões.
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
WHERE s.excluido_em IS NULL
  AND s.cargo = (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo');

-- As sessões ENTREGUES (a aberta não aparece: a correção é só depois da entrega), com a nota
-- guardada, o percentual e se passou do mínimo da época. dia: o dia de estudo da entrega.
CREATE VIEW v_simulado_sessao AS
SELECT ss.id AS sessao, ss.simulado, s.titulo, ss.iniciada_em, ss.entregue_em, ss.entregue_por,
       date(ss.entregue_em, (SELECT desvio FROM v_virada)) AS dia, ss.acertos, ss.erros, ss.brancas,
       ss.acertos + ss.erros + ss.brancas AS questoes, ss.nota_centesimos, ss.maximo_centesimos,
       ss.minimo_centesimos,
       round(100.0 * ss.nota_centesimos / nullif(ss.maximo_centesimos, 0), 1) AS pct_nota,
       ss.nota_centesimos >= ss.minimo_centesimos AS passou_minimo, ss.versao_calculo, ss.segundos
FROM simulado_sessao AS ss
JOIN simulado AS s ON s.chave = ss.simulado
WHERE ss.entregue_em IS NOT NULL;

-- Cada questão de cada sessão entregue: o que foi marcado, se acertou (NULL = em branco), o valor e
-- o ganho. materia e valor: os gravados no simulado.
CREATE VIEW v_simulado_resposta AS
SELECT ss.id AS sessao, ss.simulado, sq.ordem, sq.questao, sq.materia, sq.valor_centesimos,
       r.resposta, coalesce(r.marcada, 0) AS marcada, coalesce(r.segundos, 0) AS segundos,
       t.certa, t.resposta IS NULL AS em_branco, coalesce(t.certa, 0) * sq.valor_centesimos AS ganho
FROM simulado_sessao AS ss
JOIN simulado_questao AS sq ON sq.simulado = ss.simulado
LEFT JOIN simulado_resposta AS r ON r.sessao = ss.id AND r.questao = sq.questao
LEFT JOIN tentativa AS t ON t.sessao = ss.id AND t.questao = sq.questao
WHERE ss.entregue_em IS NOT NULL;

-- Por matéria numa sessão entregue: o acerto e a nota (centésimos) com o máximo da matéria.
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

-- Acerto por matéria por semana (segunda a domingo), em três modos: 'primeiras' (só a primeira
-- tentativa de cada questão), 'todas' e 'simulados'. amostra_suficiente: n >= 8, o mínimo para
-- desenhar o ponto (brain/API/banco-de-dados.md). Só questões que contam.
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

-- Os itens com o menor acerto nas primeiras tentativas e o impacto: o que a nota perde se o dono
-- continuar errando ali, em centésimos de ponto = (1 − acerto) × valor da questão da matéria ×
-- questões esperadas do item (as da matéria repartidas pelos tópicos dela, vezes os tópicos do
-- item). Só o item principal das questões que contam, com n >= 5 primeiras tentativas
-- (amostra_suficiente); faixas de impacto em brain/API/banco-de-dados.md.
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

-- As observações do agente; as do mesmo lote são o mesmo relatório (id: a ordem do arquivo).
CREATE VIEW v_observacao AS
SELECT o.rowid AS id, o.chave, o.tipo, o.data, o.texto, o.base, o.acao, o.dia, o.autor,
       l.chave AS lote, o.importado_em
FROM observacao AS o
JOIN ia_lote AS l ON l.id = o.lote;

PRAGMA user_version = 5;
