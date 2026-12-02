-- db_esquema_2.sql — migração 2: o cronograma (o plano de estudo de cada dia), a data da prova
-- confirmada e as visões de análise para os agentes (descritos em brain/API/banco-de-dados.md e
-- brain/API/analise.md).
--
-- Roda como a migração 1: numa transação, instrução por instrução, sobre a versão 1, e termina
-- gravando PRAGMA user_version = 2. Depois de publicada, não muda mais.
--
-- Definição × progresso. crono_dia, crono_bloco, crono_tarefa, crono_bloco_item e
-- crono_bloco_origem são a DEFINIÇÃO: só a importação escreve nelas, e cada dia importado é apagado
-- e recriado inteiro (o conteúdo anterior vai para crono_dia_versao). crono_bloco_feito,
-- crono_tarefa_feito e sessao_foco.bloco_data/bloco são o PROGRESSO: só o app escreve, preso às
-- chaves (data, bloco, tarefa) e sem chave estrangeira, como as marcações do edital, para sobreviver
-- à reimportação. A importação recusa o arquivo que tiraria do plano algo com progresso.

-- ---- Edital ----------------------------------------------------------------------------------
-- prova_em é a data provável até a banca confirmar; o arquivo do edital diz quando confirmou.
ALTER TABLE edital ADD COLUMN prova_confirmada INTEGER NOT NULL DEFAULT 0
    CHECK (prova_confirmada IN (0, 1));

-- ---- Vocabulário ---------------------------------------------------------------------------
-- Dado, não código: o app lê nome e ícone daqui, e os agentes leem a descrição. Uma entrada nova
-- é uma migração nova (as visões dão sentido a cada tipo; um tipo inventado num arquivo não teria).

-- Tipos de bloco. icone: nome no índice brain/API/icones.txt (estilo solid).
CREATE TABLE crono_tipo (
    chave     TEXT PRIMARY KEY,
    ordem     INTEGER NOT NULL UNIQUE,
    nome      TEXT NOT NULL,
    icone     TEXT NOT NULL,
    descricao TEXT NOT NULL
) STRICT, WITHOUT ROWID;

INSERT INTO crono_tipo (chave, ordem, nome, icone, descricao) VALUES
    ('teoria', 1, 'Teoria', 'book-open-reader',
     'Conteúdo novo: aula, livro, resumo. O primeiro contato com o assunto.'),
    ('leitura', 2, 'Leitura', 'scroll',
     'Texto de referência lido na íntegra: lei seca, edital, material oficial, notícias.'),
    ('questoes', 3, 'Questões', 'list-check',
     'Bateria de questões de um ou mais assuntos, fora de simulado.'),
    ('revisao', 4, 'Revisão', 'arrows-rotate',
     'Volta a conteúdo já visto: revisão espaçada, resumo, refazer erros.'),
    ('simulado', 5, 'Simulado', 'stopwatch',
     'Prova inteira ou parcial, com tempo e sem consulta.'),
    ('correcao', 6, 'Correção', 'clipboard-check',
     'Correção e análise dos erros de um simulado ou de uma bateria.'),
    ('outro', 7, 'Outro', 'thumbtack',
     'O que não cabe nos outros: organizar material, planejar, conferir o edital.');

-- Unidades das metas de tarefa ("15 de 20 questões"). Só "questoes" entra em contas (questões
-- previstas e feitas); as outras são de exibição.
CREATE TABLE crono_unidade (
    chave    TEXT PRIMARY KEY,
    singular TEXT NOT NULL,
    plural   TEXT NOT NULL
) STRICT, WITHOUT ROWID;

INSERT INTO crono_unidade (chave, singular, plural) VALUES
    ('questoes', 'questão', 'questões'),
    ('paginas', 'página', 'páginas'),
    ('artigos', 'artigo', 'artigos'),
    ('aulas', 'aula', 'aulas'),
    ('cartoes', 'cartão', 'cartões');

-- ---- Definição (só a importação escreve) -----------------------------------------------------

-- Uma linha por importação que mudou algo (um dia ou um descarte): o histórico de quem planejou o
-- quê e quando. chave é dada pelo autor ("semana-2026-11-16") e pode se repetir. escrito_em é
-- quando o autor leu o banco para escrever o arquivo (a importação recusa um dia que mudou depois
-- disso). Horas locais, "AAAA-MM-DD HH:MM:SS".
CREATE TABLE crono_plano (
    id           INTEGER PRIMARY KEY,
    chave        TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    autor        TEXT NOT NULL CHECK (autor IN ('claude', 'codex', 'dono')),
    escrito_em   TEXT NOT NULL CHECK (datetime(escrito_em) IS escrito_em),
    importado_em TEXT NOT NULL CHECK (datetime(importado_em) IS importado_em),
    nota         TEXT,
    CHECK (escrito_em <= importado_em)
) STRICT;

-- Existe = há plano para o dia (sem blocos = folga planejada). plano: a importação que escreveu o
-- conteúdo atual do dia.
CREATE TABLE crono_dia (
    data   TEXT PRIMARY KEY CHECK (date(data) IS data),
    plano  INTEGER NOT NULL REFERENCES crono_plano (id),
    titulo TEXT,
    nota   TEXT
) STRICT, WITHOUT ROWID;

-- chave é única no dia; ordem é a posição no arquivo. inicio: "HH:MM", opcional. adicional:
-- atividade opcional, fora do progresso do dia. objetivo: linhas separadas por "\n".
CREATE TABLE crono_bloco (
    data      TEXT NOT NULL REFERENCES crono_dia (data) ON DELETE CASCADE,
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
    PRIMARY KEY (data, chave),
    CHECK (NOT (principal AND adicional)),
    CHECK (NOT adicional OR (inicio IS NULL AND nota IS NULL AND objetivo IS NULL))
) STRICT, WITHOUT ROWID;

-- Um principal por dia, no máximo.
CREATE UNIQUE INDEX crono_bloco_principal ON crono_bloco (data) WHERE principal;

-- O que o bloco cobre do edital: chaves completas de matéria, assunto ou tópico. Sem chave
-- estrangeira para item, de propósito: a ligação sobrevive à reimportação do edital (a de uma
-- chave que sumiu fica guardada e aparece sem nome).
CREATE TABLE crono_bloco_item (
    data  TEXT NOT NULL,
    bloco TEXT NOT NULL,
    item  TEXT NOT NULL,
    ordem INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    PRIMARY KEY (data, bloco, item),
    FOREIGN KEY (data, bloco) REFERENCES crono_bloco (data, chave) ON DELETE CASCADE
) STRICT, WITHOUT ROWID;

-- Análises por tópico ("quando este assunto foi planejado?").
CREATE INDEX crono_bloco_item_item ON crono_bloco_item (item);

-- meta NULL: caixa de marcar; com meta, a unidade vem junto. item: o item do edital que a tarefa
-- cobre, um dos itens do bloco (a revisão de três tópicos com uma caixa por tópico).
CREATE TABLE crono_tarefa (
    data    TEXT NOT NULL,
    bloco   TEXT NOT NULL,
    chave   TEXT NOT NULL CHECK (chave NOT GLOB '*[^a-z0-9-]*'),
    ordem   INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    texto   TEXT NOT NULL,
    meta    INTEGER CHECK (meta BETWEEN 1 AND 1000),
    unidade TEXT REFERENCES crono_unidade (chave),
    item    TEXT,
    PRIMARY KEY (data, bloco, chave),
    FOREIGN KEY (data, bloco) REFERENCES crono_bloco (data, chave) ON DELETE CASCADE,
    FOREIGN KEY (data, bloco, item) REFERENCES crono_bloco_item (data, bloco, item),
    CHECK ((meta IS NULL) = (unidade IS NULL))
) STRICT, WITHOUT ROWID;

-- De onde veio o bloco: o bloco de hoje ou de um dia passado que ele retoma (replanejamento).
-- Sem chave estrangeira para a origem: ela é um registro (um dia passado não muda).
CREATE TABLE crono_bloco_origem (
    data         TEXT NOT NULL,
    bloco        TEXT NOT NULL,
    origem_data  TEXT NOT NULL CHECK (date(origem_data) IS origem_data),
    origem_bloco TEXT NOT NULL,
    ordem        INTEGER NOT NULL CHECK (ordem BETWEEN 0 AND 99),
    PRIMARY KEY (data, bloco, origem_data, origem_bloco),
    FOREIGN KEY (data, bloco) REFERENCES crono_bloco (data, chave) ON DELETE CASCADE,
    CHECK (origem_data < data)
) STRICT, WITHOUT ROWID;

-- "Para onde foi este bloco?" (v_bloco.destino).
CREATE INDEX crono_bloco_origem_origem ON crono_bloco_origem (origem_data, origem_bloco);

-- O conteúdo que cada importação substituiu ou apagou, no formato do arquivo (o mesmo JSON de
-- v_crono_dia_json): nada do que um plano disse se perde. plano escreveu o conteúdo;
-- substituida_por é a importação que o tirou.
CREATE TABLE crono_dia_versao (
    data            TEXT NOT NULL CHECK (date(data) IS data),
    substituida_por INTEGER NOT NULL REFERENCES crono_plano (id),
    plano           INTEGER NOT NULL REFERENCES crono_plano (id),
    conteudo        TEXT NOT NULL CHECK (json_valid(conteudo)),
    PRIMARY KEY (data, substituida_por)
) STRICT, WITHOUT ROWID;

-- Um bloco de hoje ou de um dia passado que não vai ser feito nem replanejado: a decisão fica
-- registrada (sai da lista de atrasados) sem mudar o passado.
CREATE TABLE crono_bloco_descarte (
    data   TEXT NOT NULL CHECK (date(data) IS data),
    bloco  TEXT NOT NULL,
    plano  INTEGER NOT NULL REFERENCES crono_plano (id),
    motivo TEXT NOT NULL,
    PRIMARY KEY (data, bloco)
) STRICT, WITHOUT ROWID;

-- ---- Progresso (só o app escreve) ------------------------------------------------------------

-- Existe = bloco concluído.
CREATE TABLE crono_bloco_feito (
    data         TEXT NOT NULL,
    bloco        TEXT NOT NULL,
    concluido_em TEXT NOT NULL CHECK (datetime(concluido_em) IS concluido_em),
    PRIMARY KEY (data, bloco)
) STRICT, WITHOUT ROWID;

-- Sem linha = nada feito. Caixa de marcar: 1. Meta: quanto foi feito (pode passar da meta).
-- atualizado_em: quando a quantidade mudou pela última vez.
CREATE TABLE crono_tarefa_feito (
    data          TEXT NOT NULL,
    bloco         TEXT NOT NULL,
    tarefa        TEXT NOT NULL,
    quantidade    INTEGER NOT NULL CHECK (quantidade BETWEEN 1 AND 9999),
    atualizado_em TEXT NOT NULL CHECK (datetime(atualizado_em) IS atualizado_em),
    PRIMARY KEY (data, bloco, tarefa)
) STRICT, WITHOUT ROWID;

-- O bloco ligado quando o intervalo de foco começou (o tempo real do bloco); os dois NULL = sessão
-- sem bloco. bloco_data pode ser outro dia que o da sessão (um bloco atrasado feito depois, ou um
-- bloco adiantado).
ALTER TABLE sessao_foco ADD COLUMN bloco_data TEXT CHECK (date(bloco_data) IS bloco_data);
ALTER TABLE sessao_foco ADD COLUMN bloco TEXT CHECK ((bloco IS NULL) = (bloco_data IS NULL));

CREATE INDEX sessao_foco_bloco ON sessao_foco (bloco_data, bloco) WHERE bloco IS NOT NULL;

-- ---- Visões de análise -----------------------------------------------------------------------
-- Contrato estável para os agentes (brain/API/analise.md): colunas só são acrescentadas, por migração nova.
-- "Tópico" é um item marcável (sem filhos) do cargo ativo. "Hoje" é o dia de estudo de agora
-- (v_virada). Pesos em centésimos de ponto (questões × valor de cada questão). Regras que valem
-- em todas, iguais às da tela: o progresso do dia conta só os blocos que não são adicionais;
-- questões feitas = soma de min(quantidade, meta) das metas em questões desses blocos; o foco do
-- dia é o das sessões que começaram nele (no dia de estudo), com ou sem bloco.

-- O dia de estudo vira na hora da preferência "dia_vira_as" ("HH:MM", de 00:00 a 11:59; ausente
-- ou fora do formato, "04:00"): um instante antes dela é do dia anterior (a sessão das 23h50 e a
-- das 00h30 são do mesmo dia). desvio é o modificador que leva um instante ao dia de estudo
-- (date(inicio, desvio)); hoje é o dia de estudo de agora, pelo relógio local. Uma linha.
CREATE VIEW v_virada AS
SELECT vira_as, '-' || vira_as AS desvio, date('now', 'localtime', '-' || vira_as) AS hoje
FROM (
    SELECT coalesce((SELECT valor FROM configuracao
                     WHERE chave = 'dia_vira_as' AND valor GLOB '[01][0-9]:[0-5][0-9]'
                       AND valor < '12:00'),
                    '04:00') AS vira_as
);

-- O dia no formato do arquivo (o objeto de "dias[i]"): o agente lê, muda e importa de volta.
-- Importar o que ela devolve, sem mudar nada, dá "igual". Campos vazios não aparecem.
CREATE VIEW v_crono_dia_json AS
WITH
    item AS (
        SELECT data, bloco, json_group_array(item ORDER BY ordem) AS j
        FROM crono_bloco_item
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
                   'nota', b.nota, 'edital', json(i.j), 'origem', json(o.j),
                   'objetivo', iif(b.objetivo IS NULL, NULL,
                                   json('[' || replace(replace(replace(json_quote(b.objetivo), '\\', char(1)),
                                                               '\n', '","'), char(1), '\\') || ']')),
                   'tarefas', json(t.j)))
                                ORDER BY b.ordem) AS j
        FROM crono_bloco AS b
        LEFT JOIN item AS i ON i.data = b.data AND i.bloco = b.chave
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

-- A árvore do cargo ativo: cada item com a matéria, a posição no edital e a marcação. rotulo é o
-- caminho de nomes abaixo da matéria ("Administrador público › Poderes"); na matéria, o nome dela.
CREATE VIEW v_item AS
WITH RECURSIVE arvore (chave, materia, nivel, pos, rotulo) AS (
    SELECT chave, chave, 1, printf('%05d', ordem), nome
    FROM item
    WHERE pai IS NULL AND cargo = (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo')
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

-- As matérias de cada bloco e a fração dele que cabe a cada uma (pelo número de itens ligados):
-- o tempo de um bloco de várias matérias é dividido, não perdido. As chaves só têm a-z, 0-9, '-'
-- e '/', então os descendentes de K são as chaves entre 'K/' e 'K0' ('0' vem logo depois de '/').
CREATE VIEW v_bloco_materia AS
SELECT bi.data, bi.bloco, m.chave AS materia,
       count(*) * 1.0 / sum(count(*)) OVER (PARTITION BY bi.data, bi.bloco) AS fracao
FROM crono_bloco_item AS bi
JOIN item AS m ON m.pai IS NULL
              AND (bi.item = m.chave OR (bi.item > m.chave || '/' AND bi.item < m.chave || '0'))
GROUP BY bi.data, bi.bloco, m.chave;

-- Cada bloco com a matéria (quando é uma só), o progresso, o foco e a situação:
--   concluido; planejado (hoje ou depois, não concluído); e, nos dias passados não concluídos,
--   replanejado (um bloco posterior o tem como origem; destino diz o primeiro), descartado
--   (crono_bloco_descarte), nao_feito (atividade adicional: opcional, não é atraso) ou atrasado.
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

-- Bloco × tópico coberto: ligar um assunto cobre todos os tópicos dele. A ligação a uma matéria
-- inteira não entra (diria que todos os tópicos dela estão planejados): ela conta só por matéria,
-- em v_andamento_materia.
CREATE VIEW v_bloco_topico AS
SELECT bi.data, bi.bloco, f.chave AS topico
FROM crono_bloco_item AS bi
JOIN item AS l ON l.chave = bi.item AND l.pai IS NOT NULL
JOIN item AS f ON f.chave = bi.item OR (f.chave > bi.item || '/' AND f.chave < bi.item || '0')
WHERE NOT EXISTS (SELECT 1 FROM item AS c WHERE c.pai = f.chave);

-- Cada contato com um tópico: o bloco que o cobre foi concluído (dia = a conclusão) ou, sem o
-- bloco concluído, uma tarefa ligada ao tópico (crono_tarefa.item) foi cumprida (dia = quando).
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

-- O histórico de cada tópico do cargo ativo: a base da revisão espaçada e dos pontos fracos.
-- primeiro_estudo: o primeiro contato de teoria, leitura ou questões, ou a marcação no edital, o
-- que vier antes. ultimo_contato: o último contato de qualquer tipo, ou a marcação.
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

-- O que falta estudar: tópicos do edital ainda não marcados.
CREATE VIEW v_falta_estudar AS
SELECT * FROM v_topico WHERE marcado_em IS NULL;

-- Tópicos que nenhum bloco cobriu (pelo próprio tópico ou por um assunto acima dele; a ligação a
-- uma matéria inteira não conta).
CREATE VIEW v_nunca_planejado AS
SELECT chave, nome, rotulo, pos, materia, materia_nome, materia_pontos, marcado_em
FROM v_topico
WHERE blocos = 0;

-- Planejado × feito por dia, só com os blocos que não são adicionais; os adicionais têm colunas
-- próprias (um dia leve só de adicionais não se confunde com folga). blocos_inicio e
-- minutos_inicio são do plano que valia quando o dia começou, na virada do dia de estudo (ou do
-- primeiro, se o dia ganhou plano depois): um replanejamento à noite não apaga o que estava
-- previsto.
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

-- Edital, plano e tempo por matéria, com o peso na prova. Um bloco de várias matérias conta em
-- cada uma; o tempo e as questões dele, pela fração de v_bloco_materia.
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

-- Semanas de segunda a domingo: plano (sem os adicionais), foco e marcações no edital.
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

-- Tempo de foco por matéria e tipo de bloco, e o previsto × real dos blocos concluídos (para
-- calibrar as durações). O bloco de várias matérias se divide pela fração. ligado = 0 é o foco
-- sem bloco; materia NULL com ligado = 1 é foco em bloco sem ligação ao edital (simulado...).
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

-- Blocos de dias passados não concluídos (sem as atividades adicionais), o que faltou e o que foi
-- decidido: atrasado (nada ainda), replanejado (destino: o primeiro bloco que o retoma) ou
-- descartado (motivo).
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

-- Uma linha: quanto falta e em que ritmo. sem_plano_desde: o primeiro dia de hoje até a prova sem
-- plano nenhum; dias_sem_plano: quantos dias assim até a prova (o dia da prova incluído).
CREATE VIEW v_ritmo AS
WITH RECURSIVE
    hoje (d) AS (SELECT hoje FROM v_virada),
    c AS (
        SELECT c.chave, e.prova_em, e.prova_confirmada
        FROM cargo AS c
        JOIN edital AS e ON e.chave = c.edital
        WHERE c.chave = (SELECT valor FROM configuracao WHERE chave = 'cargo_ativo')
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

PRAGMA user_version = 2;
