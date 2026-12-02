#!/usr/bin/env python3
"""gerar_tabelas_markdown.py — gera src/markdown/markdown_tabelas.c a partir dos dados oficiais.

O parser de Markdown (src/markdown/) precisa de quatro tabelas que vêm de fora:

1. pontuação Unicode (categorias gerais P* e S*, como o CommonMark 0.31.2 define), para as
   regras de flanco das ênfases;
2. espaço Unicode (categoria Zs), idem;
3. dobra de caixa completa (CaseFolding.txt, estados C e F), para comparar rótulos de links
   ("ẞ" e "SS" são o mesmo rótulo);
4. as entidades com nome do HTML (entities.json do WHATWG), só as terminadas em ";", que são as
   que o CommonMark reconhece.

Os arquivos de entrada têm versão e SHA-256 fixados abaixo (e em docs/dependencias.md). A saída
é determinística: os mesmos arquivos dão sempre os mesmos bytes.

Uso (da raiz do repositório):
    curl -fsSLo out/third_party/downloads/UnicodeData-17.0.0.txt \\
        https://www.unicode.org/Public/17.0.0/ucd/UnicodeData.txt
    curl -fsSLo out/third_party/downloads/CaseFolding-17.0.0.txt \\
        https://www.unicode.org/Public/17.0.0/ucd/CaseFolding.txt
    curl -fsSLo out/third_party/downloads/html-entities.json https://html.spec.whatwg.org/entities.json
    python3 -I scripts/gerar_tabelas_markdown.py out/third_party/downloads src/markdown/markdown_tabelas.c
"""

import hashlib
import json
import os
import sys

UNICODE_VERSION = "17.0.0"
FILES = {
    f"UnicodeData-{UNICODE_VERSION}.txt":
        "2e1efc1dcb59c575eedf5ccae60f95229f706ee6d031835247d843c11d96470c",
    f"CaseFolding-{UNICODE_VERSION}.txt":
        "ff8d8fefbf123574205085d6714c36149eb946d717a0c585c27f0f4ef58c4183",
    "html-entities.json":
        "d741d877ac77c4194c4ad526b5b4a19aef8dfe411ab840a466891cdbb9f362e6",
}


def read_checked(folder, name):
    path = os.path.join(folder, name)
    with open(path, "rb") as f:
        data = f.read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != FILES[name]:
        sys.exit(f"erro: SHA-256 de {name} não confere ({digest})")
    return data.decode("utf-8")


def categories(text):
    """Devolve {categoria: [pontos de código]} a partir do UnicodeData.txt (com os intervalos)."""
    result = {}
    first = None
    for line in text.splitlines():
        fields = line.split(";")
        code = int(fields[0], 16)
        name, cat = fields[1], fields[2]
        if name.endswith(", First>"):
            first = code
            continue
        if name.endswith(", Last>"):
            result.setdefault(cat, []).extend(range(first, code + 1))
            first = None
            continue
        result.setdefault(cat, []).append(code)
    return result


def ranges(codes):
    codes = sorted(set(codes))
    out = []
    for c in codes:
        if out and out[-1][1] + 1 == c:
            out[-1][1] = c
        else:
            out.append([c, c])
    return out


def folds(text):
    table = {}
    for line in text.splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        code, status, mapping = [f.strip() for f in line.split(";")[:3]]
        if status not in ("C", "F"):
            continue
        table[int(code, 16)] = [int(m, 16) for m in mapping.split()]
    return sorted(table.items())


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: gerar_tabelas_markdown.py <pasta dos downloads> <saída .c>")
    folder, output = sys.argv[1], sys.argv[2]
    cats = categories(read_checked(folder, f"UnicodeData-{UNICODE_VERSION}.txt"))
    fold = folds(read_checked(folder, f"CaseFolding-{UNICODE_VERSION}.txt"))
    entities = json.loads(read_checked(folder, "html-entities.json"))

    punct = []
    punct_p = []
    for cat, codes in cats.items():
        if cat[0] in "PS":
            punct.extend(codes)
        if cat[0] == "P":
            punct_p.extend(codes)
    punct_ranges = ranges(punct)
    punct_p_ranges = ranges(punct_p)
    space_ranges = ranges(cats["Zs"])
    ents = sorted((name[1:-1], e["codepoints"]) for name, e in entities.items()
                  if name.endswith(";"))
    assert all(1 <= len(cp) <= 2 for _, cp in ents)
    assert max(len(m) for _, m in fold) <= 3

    lines = [
        "// markdown_tabelas.c — tabelas geradas por scripts/gerar_tabelas_markdown.py; não edite à mão.",
        "//",
        f"// Fontes: Unicode {UNICODE_VERSION} (UnicodeData.txt e CaseFolding.txt) e as entidades do",
        "// HTML do WHATWG (entities.json), com SHA-256 conferido pelo script (docs/dependencias.md).",
        "// Uma entrada por linha (o clang-format juntaria várias).",
        "",
        "// clang-format off",
        "",
        "typedef struct Md_Range {",
        "    u32 lo;",
        "    u32 hi;",
        "} Md_Range;",
        "",
        "typedef struct Md_Case_Fold {",
        "    u32 code;",
        "    u32 to[3]; // 0 nas posições que sobram",
        "} Md_Case_Fold;",
        "",
        "// O nome de cada entidade (sem o '&' e o ';') fica num dos blocos de md_entity_names, pelo",
        "// deslocamento e o tamanho: sem um ponteiro por entrada, a tabela é só leitura e a biblioteca",
        "// não leva uma relocação por entidade ao carregar (os blocos ficam abaixo dos 4095 caracteres",
        "// que o C garante num literal).",
        "typedef struct Md_Entity {",
        "    u8 block;   // o bloco em md_entity_names",
        "    u8 len;     // bytes do nome",
        "    u16 start;  // início do nome no bloco",
        "    u32 cp[2];  // 0 na segunda posição se a entidade é um ponto de código só",
        "} Md_Entity;",
        "",
        "// Pontuação Unicode do CommonMark: categorias gerais P* e S*.",
        "static const Md_Range md_punctuation_table[] = {",
    ]
    for lo, hi in punct_ranges:
        lines.append(f"    {{0x{lo:04X}, 0x{hi:04X}}},")
    lines += ["};", "", "// Só as categorias P* (os autolinks do GFM, como o cmark-gfm 0.29).",
              "static const Md_Range md_punctuation_p_table[] = {"]
    for lo, hi in punct_p_ranges:
        lines.append(f"    {{0x{lo:04X}, 0x{hi:04X}}},")
    lines += ["};", "", "// Espaço Unicode: categoria geral Zs.", "static const Md_Range md_space_table[] = {"]
    for lo, hi in space_ranges:
        lines.append(f"    {{0x{lo:04X}, 0x{hi:04X}}},")
    lines += ["};", "", "// Dobra de caixa completa (estados C e F).", "static const Md_Case_Fold md_fold_table[] = {"]
    for code, to in fold:
        to = to + [0] * (3 - len(to))
        lines.append(f"    {{0x{code:04X}, {{0x{to[0]:04X}, 0x{to[1]:04X}, 0x{to[2]:04X}}}}},")
    # Os nomes em blocos de até BLOCK bytes, na ordem da tabela.
    BLOCK = 4000
    blocks, places = [[]], []
    for name, _ in ents:
        assert name.isascii() and name.isalnum() and len(name) < 256
        if sum(map(len, blocks[-1])) + len(name) > BLOCK:
            blocks.append([])
        places.append((len(blocks) - 1, sum(map(len, blocks[-1]))))
        blocks[-1].append(name)
    assert len(blocks) < 256
    lines += ["};", "", "// Os nomes das entidades, em ordem de bytes, sem separador (Md_Entity).",
              "static const char *const md_entity_names[] = {"]
    for block in blocks:
        lines.append("    \"\"")
        for i in range(0, len(block), 12):
            lines.append('        "' + "".join(block[i:i + 12]) + '"')
        lines[-1] += ","
    lines += ["};", "", "// Entidades com nome do HTML, em ordem de bytes do nome.",
              "static const Md_Entity md_entity_table[] = {"]
    for (name, cp), (block, start) in zip(ents, places):
        cp = cp + [0] * (2 - len(cp))
        lines.append(f"    {{{block}, {len(name)}, {start}, {{0x{cp[0]:04X}, 0x{cp[1]:04X}}}}}, // {name}")
    lines += ["};", "", "// clang-format on", ""]
    with open(output, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))


if __name__ == "__main__":
    main()
