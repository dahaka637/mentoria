#!/usr/bin/env python3
"""converter_icones.py — gera as fontes de ícones do app a partir do Font Awesome Free.

O pacote npm @fortawesome/fontawesome-free (versão e SHA-256 fixados abaixo) traz as fontes só
em WOFF2, com contornos CFF (curvas cúbicas). O módulo font do app lê TrueType com contornos
glyf (curvas quadráticas). Este script, rodado uma vez por atualização do Font Awesome:

1. confere o SHA-256 do pacote;
2. descomprime fa-solid-900.woff2 e fa-regular-400.woff2;
3. converte as cúbicas em quadráticas (cu2qu, erro máximo de 0,5 unidade num em de 512, ou
   seja, menos de 0,02 px num ícone de 16 px), sem mexer em métricas nem no cmap;
4. renomeia a família para "Concurseiro Icones": a licença SIL OFL 1.1 reserva o nome
   "Font Awesome", e mudar de formato já é uma versão modificada pela OFL. O copyright, a
   versão e a licença ficam na tabela name;
5. escreve ConcurseiroIcones-Solid.ttf, ConcurseiroIcones-Regular.ttf (sem os nomes dos glifos:
   o app acha o ícone pelo código), a licença, brain/API/icones.txt (o índice com os estilos e
   os termos de busca, para quem escolhe ícones) e ConcurseiroIcones-codigos.txt (só o nome e o
   código: o que o app embute e consulta).

O resultado é determinístico para as mesmas versões de fontTools e brotli.

Uso (da raiz do repositório):
    pip install --user fonttools==4.68.0 brotli==1.2.1
    curl -fsSLo out/third_party/downloads/fontawesome-free-7.3.1.tgz \\
        https://registry.npmjs.org/@fortawesome/fontawesome-free/-/fontawesome-free-7.3.1.tgz
    python3 scripts/converter_icones.py out/third_party/downloads/fontawesome-free-7.3.1.tgz assets/fonts
"""

import hashlib
import io
import json
import os
import sys
import tarfile

from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont, newTable

VERSION = "7.3.1"
PACKAGE_SHA256 = "ca4e32843bd81711894385c2466fb19c55cfd32ef3c58830b2d1df7bd42e6571"
MAX_ERR = 0.5  # unidades da fonte (em de 512)
FAMILY = "Concurseiro Icones"
STYLES = (("solid", "900", "Solid"), ("regular", "400", "Regular"))


def to_truetype(font):
    """Troca a tabela CFF por glyf/loca com as mesmas formas em curvas quadráticas."""
    order = font.getGlyphOrder()
    glyphset = font.getGlyphSet()
    glyf = newTable("glyf")
    glyf.glyphOrder = order
    glyf.glyphs = {}
    for name in order:
        pen = TTGlyphPen(glyphset)
        # reverse_direction: CFF usa sentido anti-horário para o contorno externo; TrueType,
        # horário.
        glyphset[name].draw(Cu2QuPen(pen, MAX_ERR, reverse_direction=True))
        glyf.glyphs[name] = pen.glyph()
    font["loca"] = newTable("loca")
    font["glyf"] = glyf
    del font["CFF "]

    maxp = newTable("maxp")
    maxp.tableVersion = 0x00010000
    maxp.numGlyphs = len(order)
    maxp.maxZones = 1
    for field in ("maxTwilightPoints", "maxStorage", "maxFunctionDefs", "maxInstructionDefs",
                  "maxStackElements", "maxSizeOfInstructions", "maxComponentElements",
                  "maxComponentDepth"):
        setattr(maxp, field, 0)
    font["maxp"] = maxp  # pontos e contornos máximos são recalculados ao salvar

    post = font["post"]
    post.formatType = 3.0  # sem os nomes dos glifos: o app acha o ícone pelo código (cmap)
    font["head"].glyphDataFormat = 0
    font.sfntVersion = "\x00\x01\x00\x00"

    glyf.compile(font)  # calcula a caixa de cada glifo
    hmtx = font["hmtx"]
    for name, glyph in glyf.glyphs.items():
        if hasattr(glyph, "xMin"):
            hmtx[name] = (hmtx[name][0], glyph.xMin)


def rename(font, subfamily):
    postscript = "ConcurseiroIcones-" + subfamily
    for record in font["name"].names:
        if record.nameID in (1, 16, 21):
            record.string = FAMILY
        elif record.nameID in (2, 17, 22):
            record.string = subfamily
        elif record.nameID in (4, 18):
            record.string = f"{FAMILY} {subfamily}"
        elif record.nameID == 6:
            record.string = postscript
        elif record.nameID == 3:
            record.string = f"{postscript};derivado de Font Awesome Free {VERSION}"
    for record in font["name"].names:
        if record.nameID in (1, 3, 4, 6, 16, 17, 18, 21, 22):
            assert "Font Awesome" not in record.toUnicode().replace(
                "derivado de Font Awesome", ""), record


def write_index(families, styles_present, out_dir):
    """brain/API/icones.txt (o índice que os agentes consultam: vai no pacote, com o brain): nome,
    código, estilos disponíveis e termos de busca."""
    lines = [
        "# Índice dos ícones (Font Awesome Free " + VERSION + ", só os estilos embutidos).",
        "# nome<TAB>código<TAB>estilos<TAB>termos de busca. Gerado por scripts/converter_icones.py.",
    ]
    for name in sorted(families):
        info = families[name]
        styles = sorted({entry["style"] for entry in info.get("familyStylesByLicense", {})
                         .get("free", []) if entry.get("family") == "classic"
                         and entry.get("style") in styles_present})
        if not styles:
            continue
        code = int(info["unicode"], 16)
        terms = [t for t in info.get("search", {}).get("terms", []) if isinstance(t, str)][:8]
        lines.append(f"{name}\tU+{code:04X}\t{','.join(styles)}\t{', '.join(terms)}")
    raiz = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    index = os.path.join(raiz, "brain", "API", "icones.txt")
    with open(index, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    # O que o app consulta (app_icons.c): o nome e o código, sem os estilos e os termos.
    codes = ["# Os ícones pelo nome (gerado por scripts/converter_icones.py com "
             "brain/API/icones.txt).",
             "# nome<TAB>código"]
    codes += ["\t".join(line.split("\t")[:2]) for line in lines[2:]]
    with open(f"{out_dir}/ConcurseiroIcones-codigos.txt", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(codes) + "\n")
    return len(lines) - 2


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: converter_icones.py <fontawesome-free-X.tgz> <pasta de saída>")
    package_path, out_dir = sys.argv[1], sys.argv[2]
    data = open(package_path, "rb").read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != PACKAGE_SHA256:
        sys.exit(f"SHA-256 do pacote não confere: {digest}")
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tar:
        def member(path):
            return tar.extractfile("package/" + path).read()

        for style, weight, subfamily in STYLES:
            # recalcTimestamp=False: mantém head.modified do original; sem isso cada execução
            # gravaria a hora atual e a saída mudaria a cada conversão.
            font = TTFont(io.BytesIO(member(f"webfonts/fa-{style}-{weight}.woff2")),
                          recalcTimestamp=False)
            font.flavor = None
            to_truetype(font)
            rename(font, subfamily)
            font.save(f"{out_dir}/ConcurseiroIcones-{subfamily}.ttf")
        with open(f"{out_dir}/FontAwesome-LICENSE.txt", "wb") as f:
            f.write(member("LICENSE.txt"))
        families = json.loads(member("metadata/icon-families.json"))
    count = write_index(families, {style for style, _, _ in STYLES}, out_dir)
    print(f"ok: 2 fontes, licença e índice com {count} ícones em {out_dir}")


if __name__ == "__main__":
    main()
