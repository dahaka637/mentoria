-- db_esquema_17.sql — migração 17: imagens nas questões. O enunciado e a explicação de uma questão,
-- e o markdown de um texto-base, já são o markdown das notas; agora mostram imagens, como as notas:
-- `![legenda](nome.png)`, com a imagem em "imagens" no arquivo (brain/API/conteudo/notas.md). A
-- plataforma lê o arquivo e confere que ele decodifica; o banco guarda os bytes.
--
-- As imagens são as da versão atual: a questão que troca uma imagem ganha versão nova (os nomes
-- vão no conteúdo da versão, questao_versao.conteudo), e o texto-base troca as dele junto com o
-- texto. Uma imagem PNG ou JPEG, até 2 MiB e 4096 px de lado, como nota_imagem.
--
-- Roda como as anteriores: numa transação, sobre a versão 16, e termina gravando
-- PRAGMA user_version = 17.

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

PRAGMA user_version = 17;
