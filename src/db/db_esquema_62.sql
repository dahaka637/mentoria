-- db_esquema_62.sql — as marcações do dono nas questões: o marca-texto e o lápis das baterias e dos
-- simulados (src/app/app_tinta.c; docs/design-visual.md, "Marcações"). Um traço por linha, no
-- escopo em que foi feito ("bateria:<chave>", "simulado:<sessão>", "pratica:<tópico>"), com a
-- questão do primeiro ponto, a ferramenta, a cor (0xRRGGBB), a espessura em dp (a altura, no
-- marca-texto) e os pontos, no formato binário de app_tinta.c (cada ponto preso a uma letra do
-- texto em que foi feito, ou à questão). O id vem do app (o desfazer de uma borrachada devolve o
-- traço com o mesmo id). Só o app grava e lê; o "Limpar tudo" apaga o escopo inteiro. Não entra no
-- diário: não é estudo que o agente acompanhe.

CREATE TABLE tinta_traco (
    id         INTEGER PRIMARY KEY,
    escopo     TEXT NOT NULL CHECK (length(escopo) BETWEEN 1 AND 400),
    questao    TEXT NOT NULL CHECK (length(questao) BETWEEN 1 AND 400),
    ferramenta TEXT NOT NULL CHECK (ferramenta IN ('lapis', 'marca')),
    cor        INTEGER NOT NULL CHECK (cor BETWEEN 0 AND 16777215),
    espessura  REAL NOT NULL CHECK (espessura >= 0.5 AND espessura <= 200.0),
    pontos     BLOB NOT NULL CHECK (length(pontos) BETWEEN 1 AND 4000000),
    criado_em  TEXT NOT NULL CHECK (datetime(criado_em) IS criado_em)
) STRICT;
CREATE INDEX tinta_traco_escopo ON tinta_traco (escopo, id);

PRAGMA user_version = 62;
