#!/usr/bin/env python3
"""consolidar_esquema.py — gera src/db/db_esquema_base.sql, o esquema base (D5, a etapa 7).

O base é o banco novo na última versão da cadeia de migrações, numa instrução por objeto: quem
cria um banco novo roda só ele, numa transação, em vez das migrações uma a uma. Ele sai de um
banco novo feito pelo próprio programa (as migrações chamam as funções SQL dele, que o sqlite3 de
fora não tem):

    out/debug/bin/mentoria-agente estado --banco /tmp/novo.db
    python3 -I scripts/consolidar_esquema.py /tmp/novo.db src/db

O texto de cada objeto é o que o SQLite guardou no sqlite_schema (o que as migrações escreveram,
com os ALTER já aplicados), sem mudar um byte: o teste test_esquema_base (tests/test_db.c) compara o
banco do base com o da cadeia, objeto a objeto, coluna a coluna e linha a linha. A ordem é a que
não depende do que vem depois: as tabelas, as linhas de partida (antes dos gatilhos, que não podem
disparar nelas), os índices, as visões (o SQLite não as confere ao criar) e os gatilhos (ele só
confere a tabela de cada um). Antes de cada objeto, num comentário (que não vai para o
sqlite_schema), as migrações de onde ele veio: as razões estão nelas e em
brain/API/banco-de-dados.md.
"""

import pathlib
import re
import sqlite3
import sys

KINDS = (("table", "As tabelas"), ("index", "Os índices"), ("view", "As visões"),
         ("trigger", "Os gatilhos"))


def literal(value):
    if value is None:
        return "NULL"
    if isinstance(value, bool):
        return str(int(value))
    if isinstance(value, int):
        return str(value)
    if isinstance(value, float):
        text = repr(value)
        return text if ("." in text or "e" in text or "inf" in text) else text + ".0"
    if isinstance(value, bytes):
        return "X'" + value.hex().upper() + "'"
    return "'" + value.replace("'", "''") + "'"


def origins(migrations, kind, name):
    """As migrações cujo texto cria (ou, numa tabela, altera ou dá o nome) o objeto `name`."""
    word = {"table": "TABLE", "index": "INDEX", "view": "VIEW", "trigger": "TRIGGER"}[kind]
    create = re.compile(r"\bCREATE\s+(?:UNIQUE\s+)?" + word + r"\s+(?:IF\s+NOT\s+EXISTS\s+)?\"?"
                        + re.escape(name) + r"\"?(?![A-Za-z0-9_])", re.IGNORECASE)
    alter = re.compile(r"\b(?:ALTER\s+TABLE|RENAME\s+TO)\s+\"?" + re.escape(name)
                       + r"\"?(?![A-Za-z0-9_])", re.IGNORECASE)
    found = []
    for number, text in migrations:
        if create.search(text) or (kind == "table" and alter.search(text)):
            found.append(number)
    return found


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: consolidar_esquema.py BANCO_NOVO PASTA_DO_DB")
    db = sqlite3.connect(f"file:{sys.argv[1]}?mode=ro", uri=True)
    folder = pathlib.Path(sys.argv[2])
    migrations = []
    for path in folder.glob("db_esquema_*.sql"):
        match = re.fullmatch(r"db_esquema_(\d+)\.sql", path.name)
        if match:
            migrations.append((int(match.group(1)), path.read_text(encoding="utf-8")))
    migrations.sort()
    version = db.execute("PRAGMA user_version").fetchone()[0]
    application = db.execute("PRAGMA application_id").fetchone()[0]
    if version != len(migrations) or [n for n, _ in migrations] != list(range(1, version + 1)):
        sys.exit(f"o banco está na versão {version}, mas a pasta tem {len(migrations)} migrações")
    objects = db.execute("SELECT type, name, tbl_name, sql FROM sqlite_schema "
                         "WHERE sql IS NOT NULL ORDER BY rowid").fetchall()

    out = []
    out.append("-- db_esquema_base.sql — o esquema base: o banco novo na versão %d, numa instrução por\n"
               "-- objeto (D5, a etapa 7). GERADO por scripts/consolidar_esquema.py a partir da cadeia de\n"
               "-- migrações (db_esquema_1.sql a db_esquema_%d.sql), que continua a fonte da verdade: não\n"
               "-- edite à mão; mudou a cadeia, gere de novo (o teste test_esquema_base compara os dois\n"
               "-- bancos objeto a objeto). Uma migração depois da %d roda em cima dele, como num banco\n"
               "-- velho. Antes de cada objeto, as migrações de onde ele veio.\n\n"
               % (version, version, version))
    out.append(f"PRAGMA application_id = {application};\n\n")

    def block(kind, title):
        items = [o for o in objects if o[0] == kind]
        out.append(f"-- ---- {title} ({len(items)}) " + "-" * max(0, 80 - len(title) - 14) + "\n\n")
        for _, name, _, sql in items:
            numbers = origins(migrations, kind, name)
            where = ", ".join(str(n) for n in numbers) if numbers else "?"
            out.append(f"-- {name}: migração {where}\n{sql};\n\n")

    block("table", KINDS[0][1])
    tables = [o for o in objects if o[0] == "table"]
    rows_out = []
    for _, name, _, sql in tables:
        rowid = "WITHOUT ROWID" not in sql.upper()
        columns = [r[1] for r in db.execute(f'PRAGMA table_xinfo("{name}")') if r[6] == 0]
        select = ("rowid, " if rowid else "") + ", ".join(f'"{c}"' for c in columns)
        order = "rowid" if rowid else ", ".join(f'"{c}"' for c in columns)
        rows = db.execute(f'SELECT {select} FROM "{name}" ORDER BY {order}').fetchall()
        if not rows:
            continue
        names = (["rowid"] if rowid else []) + columns
        rows_out.append(f"-- {name}: {len(rows)} linha{'s' if len(rows) != 1 else ''}\n")
        for row in rows:
            rows_out.append(f'INSERT INTO "{name}" ({", ".join(names)}) VALUES ('
                            + ", ".join(literal(v) for v in row) + ");\n")
        rows_out.append("\n")
    out.append("-- ---- As linhas de partida (os catálogos) " + "-" * 38 + "\n\n")
    out.extend(rows_out)
    for kind, title in KINDS[1:]:
        block(kind, title)
    out.append(f"PRAGMA user_version = {version};\n")
    target = folder / "db_esquema_base.sql"
    target.write_text("".join(out), encoding="utf-8")
    print(f"{target}: versão {version}, {len(objects)} objetos, "
          f"{sum(1 for line in rows_out if line.startswith('INSERT'))} linhas")


if __name__ == "__main__":
    main()
