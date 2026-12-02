-- Migração 52 — sai a revisão de tópico de antes das notas (uma dívida da consolidação do esquema).
--
-- A migração 7 deu ao bloco de revisão uma caixa por tópico (crono_bloco_item_feito: "o dono marcou
-- este tópico como revisado neste bloco"). Desde a 39 o bloco de revisão conclui pelas notas
-- revisadas, e a tela não tem mais a caixa: ninguém escreve a tabela (só os testes chamavam a
-- função), e ela ainda aparecia no `dia` da ferramenta (`revisado_em`, sempre nulo, pela
-- v_bloco_revisao) e travava a importação de um dia que tirasse um tópico marcado. Sai antes do
-- fecho dos contratos, para não entrar neles. As linhas que houver vão junto; o diário guarda os
-- "revisou" de antes.

DROP TRIGGER diario_topico_feito_inclui;
DROP TRIGGER diario_topico_feito_apaga;

-- Sem o `revisado_em`, a v_bloco_revisao era a própria crono_bloco_item: sai também.
DROP VIEW v_bloco_revisao;

DROP VIEW crono_bloco_item_feito;
DROP TABLE crono_bloco_item_feito_todos;

PRAGMA user_version = 52;
