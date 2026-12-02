-- db_esquema_32.sql — índices de cobertura das listas da abertura.
-- excluido_em também entra na chave: só o predicado parcial não evita ler a tabela.
-- As listas não precisam visitar páginas de markdown ou miniaturas.
CREATE INDEX material_busca ON material (
    item, (ordem IS NULL), ordem, criado_em, chave, tipo, titulo, descricao, link, youtube,
    excluido_em
) WHERE excluido_em IS NULL;
CREATE INDEX youtube_canal ON youtube (id, canal);
CREATE INDEX nota_lista ON nota (
    chave, tipo, titulo, versao, autor, criado_em, alterado_em, palavras, excluido_em
) WHERE excluido_em IS NULL;
-- O item principal e as duas contagens da lista: nada de percorrer nota_item/nota_imagem
-- a cada abertura. A nota pode ficar sem principal enquanto uma importação troca seus itens.
CREATE TABLE resumo_nota_lista (
    nota TEXT PRIMARY KEY REFERENCES nota(chave) ON DELETE CASCADE ON UPDATE CASCADE,
    principal TEXT,
    itens INTEGER NOT NULL CHECK (itens >= 0),
    imagens INTEGER NOT NULL CHECK (imagens >= 0)
) STRICT, WITHOUT ROWID;

INSERT INTO resumo_nota_lista
SELECT n.chave,
       (SELECT i.item FROM nota_item AS i WHERE i.nota = n.chave AND i.principal),
       (SELECT count(*) FROM nota_item AS i WHERE i.nota = n.chave),
       (SELECT count(*) FROM nota_imagem AS i WHERE i.nota = n.chave AND i.ate IS NULL)
FROM nota AS n;

CREATE TRIGGER resumo_nota_lista_nota_insert AFTER INSERT ON nota
BEGIN
    INSERT INTO resumo_nota_lista VALUES (NEW.chave, NULL, 0, 0);
END;
CREATE TRIGGER resumo_nota_lista_item_insert AFTER INSERT ON nota_item
BEGIN
    UPDATE resumo_nota_lista SET itens = itens + 1,
        principal = iif(NEW.principal, NEW.item, principal) WHERE nota = NEW.nota;
END;
CREATE TRIGGER resumo_nota_lista_item_delete AFTER DELETE ON nota_item
BEGIN
    UPDATE resumo_nota_lista SET itens = itens - 1,
        principal = iif(OLD.principal, NULL, principal) WHERE nota = OLD.nota;
END;
CREATE TRIGGER resumo_nota_lista_item_update AFTER UPDATE OF nota, item, principal ON nota_item
BEGIN
    UPDATE resumo_nota_lista SET
        itens = (SELECT count(*) FROM nota_item AS i WHERE i.nota = resumo_nota_lista.nota),
        principal = (SELECT i.item FROM nota_item AS i
                     WHERE i.nota = resumo_nota_lista.nota AND i.principal)
    WHERE nota IN (OLD.nota, NEW.nota);
END;
CREATE TRIGGER resumo_nota_lista_imagem_insert AFTER INSERT ON nota_imagem
BEGIN
    UPDATE resumo_nota_lista SET imagens = imagens + (NEW.ate IS NULL) WHERE nota = NEW.nota;
END;
CREATE TRIGGER resumo_nota_lista_imagem_delete AFTER DELETE ON nota_imagem
BEGIN
    UPDATE resumo_nota_lista SET imagens = imagens - (OLD.ate IS NULL) WHERE nota = OLD.nota;
END;
CREATE TRIGGER resumo_nota_lista_imagem_update AFTER UPDATE OF nota, ate ON nota_imagem
BEGIN
    UPDATE resumo_nota_lista SET imagens = imagens - (OLD.ate IS NULL) WHERE nota = OLD.nota;
    UPDATE resumo_nota_lista SET imagens = imagens + (NEW.ate IS NULL) WHERE nota = NEW.nota;
END;

PRAGMA user_version = 32;
