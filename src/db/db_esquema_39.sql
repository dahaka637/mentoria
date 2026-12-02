-- db_esquema_39.sql — a conclusão do bloco vira automática: não existe mais o "Concluído" que o
-- dono marcava. Um bloco com itens (materiais, baterias, discursivas, o simulado, as notas da
-- revisão) conclui sozinho quando todos terminam: o material estudado, a bateria com todas as
-- questões respondidas, a discursiva corrigida (a curta conferida certa pelo app conta), o simulado
-- entregue, a nota revisada desde o dia do bloco. Um bloco sem itens só o agente conclui, pela
-- ferramenta. Enviada e esperando a correção, a discursiva deixa o bloco "aguardando correção", que
-- não vira atraso.
--
-- A conta é pronta e mantida por gatilho, como as da migração 26: crono_bloco_andamento_todos
-- guarda os itens, os feitos e os que esperam a correção de cada bloco, e crono_bloco_feito_todos
-- continua sendo a conclusão (as contas do dia, a Evolução e a ferramenta leem a mesma tabela),
-- agora escrita pelo banco. Os gatilhos dos conteúdos só sujam os blocos que os citam
-- (crono_bloco_sujo); um gatilho só, o da fila, refaz o bloco sujo.

-- ---- A conclusão: quem concluiu ------------------------------------------------------------------

-- por: 'auto' (o banco, quando os itens terminaram), 'agente' (um bloco sem itens, pela
-- ferramenta, com a nota dele) ou 'dono' (o clique de antes desta migração: o registro).
ALTER TABLE crono_bloco_feito_todos ADD COLUMN por TEXT NOT NULL DEFAULT 'dono'
    CHECK (por IN ('auto', 'agente', 'dono'));
ALTER TABLE crono_bloco_feito_todos ADD COLUMN nota TEXT
    CHECK (nota IS NULL OR length(nota) BETWEEN 1 AND 300);

DROP VIEW crono_bloco_feito;
CREATE VIEW crono_bloco_feito AS
SELECT data, bloco, concluido_em, cargo, por, nota
FROM crono_bloco_feito_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- ---- Os itens de cada bloco ------------------------------------------------------------------

-- Um item por linha, de todos os cargos (os gatilhos refazem o bloco que sujou, seja qual for o
-- cargo em uso): tipo, chave, feito_em (quando terminou; NULL = por fazer) e aguardando (a
-- discursiva respondida que espera a correção). Só os vivos contam: o material, a bateria, a
-- discursiva e a nota com lápide saem; a bateria sem questão válida também.
CREATE VIEW v_bloco_item_todos AS
SELECT cm.cargo, cm.data, cm.bloco, 'material' AS tipo, cm.material AS chave,
       mf.estudado_em AS feito_em, 0 AS aguardando
FROM crono_bloco_material_todos AS cm
JOIN material AS m ON m.chave = cm.material AND m.excluido_em IS NULL
LEFT JOIN material_feito AS mf ON mf.material = cm.material
UNION ALL
SELECT cb.cargo, cb.data, cb.bloco, 'bateria', cb.bateria,
       iif(r.feitas = r.questoes, r.ultima_em, NULL), 0
FROM crono_bloco_bateria_todos AS cb
JOIN bateria_todos AS bt ON bt.chave = cb.bateria AND bt.excluido_em IS NULL
JOIN resumo_bateria AS r ON r.bateria = cb.bateria
UNION ALL
SELECT cd.cargo, cd.data, cd.bloco, 'discursiva', cd.discursiva,
       (SELECT min(coalesce(c.corrigida_em, iif(r.conferida = 'certa', r.enviada_em, NULL)))
        FROM discursiva_resposta AS r
        LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id
        WHERE r.discursiva = cd.discursiva),
       EXISTS (SELECT 1 FROM discursiva_resposta AS r WHERE r.discursiva = cd.discursiva)
FROM crono_bloco_discursiva_todos AS cd
JOIN discursiva AS x ON x.chave = cd.discursiva AND x.excluido_em IS NULL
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
      JOIN nota AS n ON n.chave = ni.nota AND n.excluido_em IS NULL) AS p;

-- ---- O andamento (a conta pronta) ----------------------------------------------------------------

-- Um bloco que nunca teve item não tem linha (itens = 0). aguardando: as discursivas respondidas
-- que esperam a correção; ultimo_em: quando o último item terminou (a conclusão automática).
CREATE TABLE crono_bloco_andamento_todos (
    cargo      TEXT NOT NULL,
    data       TEXT NOT NULL,
    bloco      TEXT NOT NULL,
    itens      INTEGER NOT NULL CHECK (itens >= 0),
    feitos     INTEGER NOT NULL CHECK (feitos BETWEEN 0 AND itens),
    aguardando INTEGER NOT NULL CHECK (aguardando BETWEEN 0 AND itens - feitos),
    ultimo_em  TEXT CHECK (ultimo_em IS NULL OR datetime(ultimo_em) IS ultimo_em),
    PRIMARY KEY (cargo, data, bloco),
    FOREIGN KEY (cargo, data, bloco) REFERENCES crono_bloco_todos (cargo, data, chave)
        ON DELETE CASCADE ON UPDATE CASCADE
) STRICT, WITHOUT ROWID;

CREATE VIEW crono_bloco_andamento AS
SELECT data, bloco, itens, feitos, aguardando, ultimo_em, cargo
FROM crono_bloco_andamento_todos WHERE cargo = (SELECT cargo FROM v_escopo);

-- A fila dos blocos sujos: um gatilho de conteúdo põe aqui os blocos que o citam, e o gatilho da
-- fila refaz cada um e tira a linha. Fica sempre vazia fora de uma escrita.
CREATE TABLE crono_bloco_sujo (
    cargo TEXT NOT NULL,
    data  TEXT NOT NULL,
    bloco TEXT NOT NULL
) STRICT;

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
                                             ultimo_em)
    SELECT NEW.cargo, NEW.data, NEW.bloco, c.itens, c.feitos, c.aguardando, c.ultimo_em
    FROM (SELECT count(*) AS itens, count(i.feito_em) AS feitos,
                 count(*) FILTER (WHERE i.feito_em IS NULL AND i.aguardando) AS aguardando,
                 max(i.feito_em) AS ultimo_em
          FROM v_bloco_item_todos AS i
          WHERE i.cargo = NEW.cargo AND i.data = NEW.data AND i.bloco = NEW.bloco) AS c
    WHERE c.itens > 0
      AND EXISTS (SELECT 1 FROM crono_bloco_todos AS b
                  WHERE b.cargo = NEW.cargo AND b.data = NEW.data AND b.chave = NEW.bloco)
    ON CONFLICT (cargo, data, bloco) DO UPDATE
        SET itens = excluded.itens, feitos = excluded.feitos, aguardando = excluded.aguardando,
            ultimo_em = excluded.ultimo_em;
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

-- ---- Quem suja os blocos ---------------------------------------------------------------------

-- Toda tabela que entra na conta dos itens (v_bloco_item_todos) suja os blocos que ela toca, na
-- inclusão, na exclusão e na mudança (a mudança suja os dois lados: o de antes e o de depois). As
-- contas prontas são conferidas contra a conta refeita por todos os caminhos de escrita, inclusive
-- os de fora do app (tests/test_questoes.c, test_contas_prontas).

CREATE TRIGGER crono_sujo_material_liga AFTER INSERT ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_material_desliga AFTER DELETE ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

CREATE TRIGGER crono_sujo_material_religa AFTER UPDATE ON crono_bloco_material_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_bateria_liga AFTER INSERT ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_bateria_desliga AFTER DELETE ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

CREATE TRIGGER crono_sujo_bateria_religa AFTER UPDATE ON crono_bloco_bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_discursiva_liga AFTER INSERT ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_discursiva_desliga AFTER DELETE ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

CREATE TRIGGER crono_sujo_discursiva_religa AFTER UPDATE ON crono_bloco_discursiva_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_item_liga AFTER INSERT ON crono_bloco_item_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_item_desliga AFTER DELETE ON crono_bloco_item_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco);
END;

CREATE TRIGGER crono_sujo_item_religa AFTER UPDATE ON crono_bloco_item_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.bloco), (NEW.cargo, NEW.data, NEW.bloco);
END;

CREATE TRIGGER crono_sujo_bloco_novo AFTER INSERT ON crono_bloco_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (NEW.cargo, NEW.data, NEW.chave);
END;

CREATE TRIGGER crono_sujo_bloco_muda AFTER UPDATE OF cargo, data, chave, tipo, simulado ON crono_bloco_todos
BEGIN
    INSERT INTO crono_bloco_sujo VALUES (OLD.cargo, OLD.data, OLD.chave), (NEW.cargo, NEW.data, NEW.chave);
END;

-- Os materiais: estudado (e desmarcado), a lápide e a chave.
CREATE TRIGGER crono_sujo_material_feito AFTER INSERT ON material_feito
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = NEW.material;
END;

CREATE TRIGGER crono_sujo_material_desfeito AFTER DELETE ON material_feito
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = OLD.material;
END;

CREATE TRIGGER crono_sujo_material_refeito AFTER UPDATE ON material_feito
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos
    WHERE material IN (OLD.material, NEW.material);
END;

CREATE TRIGGER crono_sujo_material_muda AFTER UPDATE OF chave, excluido_em ON material
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material IN (OLD.chave, NEW.chave);
END;

CREATE TRIGGER crono_sujo_material_sai AFTER DELETE ON material
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = OLD.chave;
END;

CREATE TRIGGER crono_sujo_material_entra AFTER INSERT ON material
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_material_todos WHERE material = NEW.chave;
END;

-- As baterias: o andamento delas é a conta pronta resumo_bateria (as tentativas e a composição).
CREATE TRIGGER crono_sujo_bateria_conta AFTER INSERT ON resumo_bateria
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = NEW.bateria;
END;

CREATE TRIGGER crono_sujo_bateria_reconta AFTER UPDATE ON resumo_bateria
WHEN OLD.bateria IS NOT NEW.bateria OR OLD.questoes IS NOT NEW.questoes OR OLD.feitas IS NOT NEW.feitas
  OR OLD.ultima_em IS NOT NEW.ultima_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.bateria, NEW.bateria);
END;

CREATE TRIGGER crono_sujo_bateria_sem_conta AFTER DELETE ON resumo_bateria
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = OLD.bateria;
END;

CREATE TRIGGER crono_sujo_bateria_muda AFTER UPDATE OF chave, excluido_em ON bateria_todos
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria IN (OLD.chave, NEW.chave);
END;

CREATE TRIGGER crono_sujo_bateria_entra AFTER INSERT ON bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = NEW.chave;
END;

CREATE TRIGGER crono_sujo_bateria_sai AFTER DELETE ON bateria_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_bateria_todos WHERE bateria = OLD.chave;
END;

-- As discursivas: a resposta (a curta conferida certa conclui na hora), a correção do agente (que
-- troca inteira: sai e entra), a lápide e a chave.
CREATE TRIGGER crono_sujo_discursiva_resposta AFTER INSERT ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = NEW.discursiva;
END;

CREATE TRIGGER crono_sujo_discursiva_sem_resposta AFTER DELETE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = OLD.discursiva;
END;

CREATE TRIGGER crono_sujo_discursiva_resposta_muda AFTER UPDATE ON discursiva_resposta
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos
    WHERE discursiva IN (OLD.discursiva, NEW.discursiva);
END;

CREATE TRIGGER crono_sujo_discursiva_corrigida AFTER INSERT ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cd.cargo, cd.data, cd.bloco
    FROM discursiva_resposta AS r
    JOIN crono_bloco_discursiva_todos AS cd ON cd.discursiva = r.discursiva
    WHERE r.id IN (NEW.resposta);
END;

CREATE TRIGGER crono_sujo_discursiva_descorrigida AFTER DELETE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cd.cargo, cd.data, cd.bloco
    FROM discursiva_resposta AS r
    JOIN crono_bloco_discursiva_todos AS cd ON cd.discursiva = r.discursiva
    WHERE r.id IN (OLD.resposta);
END;

CREATE TRIGGER crono_sujo_discursiva_recorrigida AFTER UPDATE ON discursiva_correcao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cd.cargo, cd.data, cd.bloco
    FROM discursiva_resposta AS r
    JOIN crono_bloco_discursiva_todos AS cd ON cd.discursiva = r.discursiva
    WHERE r.id IN (OLD.resposta, NEW.resposta);
END;

CREATE TRIGGER crono_sujo_discursiva_muda AFTER UPDATE OF chave, excluido_em ON discursiva
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos
    WHERE discursiva IN (OLD.chave, NEW.chave);
END;

CREATE TRIGGER crono_sujo_discursiva_entra AFTER INSERT ON discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = NEW.chave;
END;

CREATE TRIGGER crono_sujo_discursiva_sai AFTER DELETE ON discursiva
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, bloco FROM crono_bloco_discursiva_todos WHERE discursiva = OLD.chave;
END;

-- O simulado: a sessão (a entrega e o reset) e o simulado (a lápide e a chave).
CREATE TRIGGER crono_sujo_simulado_sessao_nova AFTER INSERT ON simulado_sessao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (NEW.simulado);
END;

CREATE TRIGGER crono_sujo_simulado_sessao AFTER UPDATE ON simulado_sessao
WHEN OLD.simulado IS NOT NEW.simulado OR OLD.entregue_em IS NOT NEW.entregue_em
  OR OLD.descartada_em IS NOT NEW.descartada_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.simulado, NEW.simulado);
END;

CREATE TRIGGER crono_sujo_simulado_sessao_sai AFTER DELETE ON simulado_sessao
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.simulado);
END;

CREATE TRIGGER crono_sujo_simulado_muda AFTER UPDATE OF chave, excluido_em ON simulado_todos
WHEN OLD.chave IS NOT NEW.chave OR OLD.excluido_em IS NOT NEW.excluido_em
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.chave, NEW.chave);
END;

CREATE TRIGGER crono_sujo_simulado_entra AFTER INSERT ON simulado_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (NEW.chave);
END;

CREATE TRIGGER crono_sujo_simulado_sai AFTER DELETE ON simulado_todos
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE simulado IN (OLD.chave);
END;

-- As notas da revisão: a revisão do dono, os itens da nota, a lápide, e a árvore do edital (qual
-- tópico fica acima de qual). Só os blocos de revisão que cobrem a nota.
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

CREATE TRIGGER crono_sujo_arvore_entra AFTER INSERT ON item_ancestral
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM crono_bloco_item_todos AS bi
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE bi.item IN (NEW.ancestral);
END;

CREATE TRIGGER crono_sujo_arvore_sai AFTER DELETE ON item_ancestral
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM crono_bloco_item_todos AS bi
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE bi.item IN (OLD.ancestral);
END;

CREATE TRIGGER crono_sujo_arvore_muda AFTER UPDATE ON item_ancestral
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT DISTINCT bi.cargo, bi.data, bi.bloco
    FROM crono_bloco_item_todos AS bi
    JOIN crono_bloco_todos AS b
      ON b.cargo = bi.cargo AND b.data = bi.data AND b.chave = bi.bloco AND b.tipo = 'revisao'
    WHERE bi.item IN (OLD.ancestral, NEW.ancestral);
END;

-- A virada do dia de estudo muda que revisão conta para o dia do bloco: os de revisão sujam todos.
CREATE TRIGGER crono_sujo_virada AFTER UPDATE ON resumo_virada
BEGIN
    INSERT INTO crono_bloco_sujo
    SELECT cargo, data, chave FROM crono_bloco_todos WHERE tipo = 'revisao';
END;

-- ---- A situação do bloco ---------------------------------------------------------------------

-- A de db_esquema_27.sql, com a situação 'aguardando_correcao' (do passado, sem conclusão, com
-- todos os itens feitos ou esperando a correção, e algum esperando: não é atraso) e, no fim, o
-- andamento e quem concluiu.
DROP VIEW v_bloco;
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
       coalesce(an.aguardando, 0) AS itens_aguardando, f.por AS concluido_por
FROM crono_bloco AS b
LEFT JOIN crono_bloco_feito AS f ON f.data = b.data AND f.bloco = b.chave
LEFT JOIN crono_bloco_andamento AS an ON an.data = b.data AND an.bloco = b.chave;

-- ---- O que já existe -------------------------------------------------------------------------

-- Todo bloco suja uma vez: o andamento nasce e a conclusão de quem tem itens passa a ser a deles
-- (a marcada à mão sai se falta algum; a dos blocos sem itens fica, como 'dono').
INSERT INTO crono_bloco_sujo SELECT cargo, data, chave FROM crono_bloco_todos;

PRAGMA user_version = 39;
