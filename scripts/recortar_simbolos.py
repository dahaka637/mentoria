#!/usr/bin/env python3
"""recortar_simbolos.py — gera as fontes de reserva dos emoji e dos símbolos a partir das oficiais.

O texto que os agentes escrevem traz emoji (✅ 💡 📌 1️⃣) e símbolos (✔ ✘ ☐ ➜ ⑩) que nenhuma das
fontes do app tem. Três fontes da família Noto (google/fonts, SIL OFL 1.1, sem nome reservado)
entram no fim da cadeia de reserva de cada face de texto (src/app/app_fonts.c, docs/arquitetura.md,
"Documentos"), nesta ordem:

1. Noto Emoji 3.002, a versão em preto e branco (os contornos na cor do texto, como os ícones): a
   fonte variável na instância de peso 400, com todos os caracteres e a GSUB do recurso 'ccmp', de
   onde o motor de fontes lê as ligaduras das sequências (o keycap, o tom de pele, as figuras
   unidas por ZWJ);
2. Noto Sans Symbols 2 2.008: só o que a Inter, a de matemática e a de emoji não têm, nos blocos de
   símbolos (BLOCKS);
3. Noto Sans Symbols 2.003 (variável, na instância 400): o que ainda falta nesses blocos depois das
   outras (os alfanuméricos circulados e entre parênteses, ⑩ a ⑳, ⒜, ⓐ).

O script:

1. confere o SHA-256 de cada arquivo baixado;
2. instancia as variáveis no peso 400 (o motor lê TrueType estática);
3. recorta (a de emoji, a todos os caracteres; as de símbolos, ao que as anteriores da cadeia não
   têm), tira as instruções de hinting (o motor as ignora), as tabelas verticais e todo recurso de
   layout menos o 'ccmp' da de emoji;
4. escreve as fontes em <saída> com o nome da família (a OFL destas não reserva nome) e uma licença
   para cada (as três são o mesmo texto da OFL com o copyright do Noto Project).

O resultado é determinístico para a mesma versão do fontTools (mesmos bytes a cada execução).

Uso (da raiz do repositório; o fontTools no venv de scripts/recortar_fontes.py):
    python3 -m venv out/third_party/downloads/venv-fonttools
    out/third_party/downloads/venv-fonttools/bin/pip install fonttools==4.68.0
    mkdir -p out/third_party/downloads/fontes-emoji && cd out/third_party/downloads/fontes-emoji
    G=https://raw.githubusercontent.com/google/fonts
    curl -fsSL -o 'NotoEmoji[wght].ttf' \\
        $G/b979dba422e445492b0eb9951ac52ee0b4d648c3/ofl/notoemoji/NotoEmoji%5Bwght%5D.ttf
    curl -fsSL -o NotoEmoji-OFL.txt $G/b979dba422e445492b0eb9951ac52ee0b4d648c3/ofl/notoemoji/OFL.txt
    curl -fsSL -o NotoSansSymbols2-Regular.ttf \\
        $G/7b6724ac7ececc713e9ba93af309f7520c9a80a3/ofl/notosanssymbols2/NotoSansSymbols2-Regular.ttf
    curl -fsSL -o NotoSansSymbols2-OFL.txt \\
        $G/7b6724ac7ececc713e9ba93af309f7520c9a80a3/ofl/notosanssymbols2/OFL.txt
    curl -fsSL -o 'NotoSansSymbols[wght].ttf' \\
        $G/caa8c83707a5797d62fd02f14301391986f21d75/ofl/notosanssymbols/NotoSansSymbols%5Bwght%5D.ttf
    curl -fsSL -o NotoSansSymbols-OFL.txt \\
        $G/caa8c83707a5797d62fd02f14301391986f21d75/ofl/notosanssymbols/OFL.txt
    cd - && out/third_party/downloads/venv-fonttools/bin/python -I scripts/recortar_simbolos.py \\
        out/third_party/downloads/fontes-emoji assets/fonts
"""

import hashlib
import io
import sys

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

# (arquivo baixado, SHA-256, nome da saída, a licença baixada e o nome dela na saída).
EMOJI = ("NotoEmoji[wght].ttf",
         "de6c18832938afc99caf132b39d6a30a19bac7f2e812e28db2535b4608d27551",
         "NotoEmoji-Regular.ttf", "NotoEmoji-OFL.txt", "NotoEmoji-LICENSE.txt")
SYMBOLS = (
    ("NotoSansSymbols2-Regular.ttf",
     "7d5fb73b7ca67a6798101741f5d280a3d016a56a197afcd4199dbb57b4b82a21",
     "NotoSansSymbols2-Regular.ttf", "NotoSansSymbols2-OFL.txt", "NotoSansSymbols2-LICENSE.txt"),
    ("NotoSansSymbols[wght].ttf",
     "f7e7e04b4a24b6c78893d50cbfd2b2f6cae49617ab047bfef668d252adb128f7",
     "NotoSansSymbols-Regular.ttf", "NotoSansSymbols-OFL.txt", "NotoSansSymbols-LICENSE.txt"),
)
LICENSE_SHA256 = {
    "NotoEmoji-OFL.txt": "500bb1ccf43df7bbb522112f9133a52b16e1c35e809632f5d8609b179152de5b",
    "NotoSansSymbols2-OFL.txt": "b118dd41337806a5d4797052c77caf3bd096aed783e5eb21b4d11154351e1ac0",
    "NotoSansSymbols-OFL.txt": "b118dd41337806a5d4797052c77caf3bd096aed783e5eb21b4d11154351e1ac0",
}

# As fontes do app que vêm antes na cadeia (em <saída>): o que elas têm não entra nas de símbolos.
BEFORE = ("Inter-Regular.ttf", "ConcurseiroMatematica.ttf")

# Os blocos de símbolos (inclusivos) de onde as fontes de símbolos completam a cadeia.
BLOCKS = (
    (0x2190, 0x21FF),    # setas
    (0x2300, 0x23FF),    # técnicos
    (0x2460, 0x24FF),    # alfanuméricos circulados
    (0x25A0, 0x25FF),    # formas geométricas
    (0x2600, 0x26FF),    # símbolos diversos
    (0x2700, 0x27BF),    # dingbats
    (0x27F0, 0x27FF),    # setas suplementares A
    (0x2900, 0x297F),    # setas suplementares B
    (0x2B00, 0x2BFF),    # símbolos e setas diversos
    (0x1F100, 0x1F1FF),  # alfanuméricos circulados, suplemento
    (0x1F300, 0x1F5FF),  # pictogramas
    (0x1F650, 0x1F67F),  # dingbats ornamentais
    (0x1F680, 0x1F6FF),  # transporte e mapas
    (0x1F780, 0x1F7FF),  # formas geométricas estendidas
    (0x1F800, 0x1F8FF),  # setas suplementares C
    (0x1F900, 0x1F9FF),  # pictogramas suplementares
    (0x1FA70, 0x1FAFF),  # pictogramas estendidos A
)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_checked(path, digest):
    data = open(path, "rb").read()
    if sha256(data) != digest:
        sys.exit(f"SHA-256 de {path} não confere: {sha256(data)}")
    return data


def static_font(data):
    # recalcTimestamp=False: mantém head.modified do original (saída determinística).
    font = TTFont(io.BytesIO(data), recalcTimestamp=False)
    if "fvar" in font:
        font = instancer.instantiateVariableFont(font, {"wght": 400}, updateFontNames=False)
    assert "glyf" in font and "fvar" not in font, "o app só lê TrueType estática"
    return font


def write_subset(font, unicodes, features, out_path):
    options = subset.Options()
    options.layout_features = features
    options.hinting = False
    options.notdef_outline = True
    options.glyph_names = False
    options.name_IDs = ["*"]
    options.name_languages = ["*"]
    options.drop_tables += ["DSIG", "STAT", "vhea", "vmtx", "VVAR", "HVAR", "MVAR"]
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=unicodes)
    subsetter.subset(font)
    font.save(out_path)
    return font


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: recortar_simbolos.py <pasta com os baixados> <pasta de saída>")
    source, out_dir = sys.argv[1], sys.argv[2]

    covered = set()
    for name in BEFORE:
        covered |= set(TTFont(f"{out_dir}/{name}", lazy=True).getBestCmap())

    name, digest, out_name, license_in, license_out = EMOJI
    font = static_font(read_checked(f"{source}/{name}", digest))
    unicodes = sorted(font.getBestCmap())
    font = write_subset(font, unicodes, ["ccmp"], f"{out_dir}/{out_name}")
    covered |= set(unicodes)
    report = [(out_name, font)]

    wanted = {c for first, last in BLOCKS for c in range(first, last + 1)}
    for name, digest, out_name, license_in, license_out in SYMBOLS:
        font = static_font(read_checked(f"{source}/{name}", digest))
        unicodes = sorted(c for c in font.getBestCmap() if c in wanted and c not in covered)
        font = write_subset(font, unicodes, [], f"{out_dir}/{out_name}")
        covered |= set(unicodes)
        report.append((out_name, font))

    for out_name, font in report:
        size = len(open(f"{out_dir}/{out_name}", "rb").read())
        print(f"ok: {out_name}: {len(font.getGlyphOrder())} glifos, "
              f"{len(font.getBestCmap())} caracteres, {size} bytes, "
              f"SHA-256 {sha256(open(f'{out_dir}/{out_name}', 'rb').read())}")

    for _, _, _, license_in, license_out in (EMOJI,) + SYMBOLS:
        data = read_checked(f"{source}/{license_in}", LICENSE_SHA256[license_in])
        with open(f"{out_dir}/{license_out}", "wb") as f:
            f.write(data)


if __name__ == "__main__":
    main()
