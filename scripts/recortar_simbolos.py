#!/usr/bin/env python3
"""recortar_simbolos.py — gera as fontes de reserva dos emoji, dos símbolos e do último recurso.

O texto que os agentes escrevem traz emoji (✅ 💡 📌 1️⃣ 🇧🇷) e símbolos (✔ ✘ ☐ ➜ ⑩ ♞ ⠿) que as
fontes de texto do app não têm. No fim da cadeia de reserva de cada face de texto
(src/app/app_fonts.c, docs/arquitetura.md, "Documentos") entram, nesta ordem:

1. Noto Sans Symbols 2 2.008 e Noto Sans Symbols 2.003 (variável, na instância de peso 400), da
   família Noto (google/fonts, SIL OFL 1.1, sem nome reservado): todos os caracteres delas que a
   Inter e a de matemática não têm, menos os que o Unicode apresenta como emoji por padrão
   (Emoji_Presentation, emoji-data.txt): esses saem da fonte colorida. Os que são texto por padrão
   (✔ ❤ ☺ ♻ sem o seletor U+FE0F) ficam aqui, na cor do texto;
2. Noto Color Emoji 2.051 em COLRv1 (googlefonts/noto-emoji, 2D/fonts/Noto-COLRv1.ttf, SIL OFL 1.1,
   sem nome reservado): todos os emoji do Unicode, coloridos (camadas, degradês e composição, que
   o motor de fontes desenha: src/font/font_colr.c), com as ligaduras das sequências (o keycap, o
   tom de pele, o ZWJ, as bandeiras e as das regiões). Só saem as tabelas verticais (vhea e vmtx),
   que o app não lê; o resto fica como veio;
3. Last Resort High-Efficiency 18.000 (unicode-org/last-resort-font, SIL OFL 1.1): o último
   recurso, copiado como veio. Para todo caractere que nenhuma outra fonte tem, um glifo que
   identifica o bloco dele (a escrita hebraica, os hieróglifos, a área de uso privado), em vez da
   caixa vazia. Ela mapeia o Unicode inteiro por intervalos (cmap formato 13).

A JetBrains Mono (scripts/recortar_fontes.py) entra na cadeia entre as de símbolos e a de emoji: é
de onde vêm os desenhos de caixa (├──), os blocos (█) e o U+FFFD.

O script:

1. confere o SHA-256 de cada arquivo baixado;
2. instancia a Symbols variável no peso 400 (o motor lê TrueType estática);
3. recorta as de símbolos (os caracteres acima; sem hinting, tabelas verticais nem recursos de
   layout) e tira as tabelas verticais da de emoji;
4. escreve as fontes em <saída> com o nome da família (a OFL destas não reserva nome) e uma
   licença para cada.

O resultado é determinístico para a mesma versão do fontTools (mesmos bytes a cada execução).

Uso (da raiz do repositório; o fontTools no venv de scripts/recortar_fontes.py; depois de
scripts/recortar_matematica.py, que gera a de matemática lida aqui):
    python3 -m venv out/third_party/downloads/venv-fonttools
    out/third_party/downloads/venv-fonttools/bin/pip install fonttools==4.68.0
    mkdir -p out/third_party/downloads/fontes-emoji && cd out/third_party/downloads/fontes-emoji
    G=https://raw.githubusercontent.com/google/fonts
    curl -fsSL -o NotoSansSymbols2-Regular.ttf \\
        $G/7b6724ac7ececc713e9ba93af309f7520c9a80a3/ofl/notosanssymbols2/NotoSansSymbols2-Regular.ttf
    curl -fsSL -o NotoSansSymbols2-OFL.txt \\
        $G/7b6724ac7ececc713e9ba93af309f7520c9a80a3/ofl/notosanssymbols2/OFL.txt
    curl -fsSL -o 'NotoSansSymbols[wght].ttf' \\
        $G/caa8c83707a5797d62fd02f14301391986f21d75/ofl/notosanssymbols/NotoSansSymbols%5Bwght%5D.ttf
    curl -fsSL -o NotoSansSymbols-OFL.txt \\
        $G/caa8c83707a5797d62fd02f14301391986f21d75/ofl/notosanssymbols/OFL.txt
    E=https://raw.githubusercontent.com/googlefonts/noto-emoji/1ffdd21391dd1f25c081fa93a9dea0c7c029442b
    curl -fsSL -o Noto-COLRv1.ttf $E/2D/fonts/Noto-COLRv1.ttf
    curl -fsSL -o NotoColorEmoji-OFL.txt $E/2D/fonts/LICENSE
    L=https://github.com/unicode-org/last-resort-font
    curl -fsSL -o LastResortHE-Regular.ttf $L/releases/download/18.000/LastResortHE-Regular.ttf
    curl -fsSL -o LastResort-OFL.txt \\
        https://raw.githubusercontent.com/unicode-org/last-resort-font/18.000/LICENSE
    curl -fsSL -o emoji-data.txt https://www.unicode.org/Public/17.0.0/ucd/emoji/emoji-data.txt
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
SYMBOLS = (
    ("NotoSansSymbols2-Regular.ttf",
     "7d5fb73b7ca67a6798101741f5d280a3d016a56a197afcd4199dbb57b4b82a21",
     "NotoSansSymbols2-Regular.ttf", "NotoSansSymbols2-OFL.txt", "NotoSansSymbols2-LICENSE.txt"),
    ("NotoSansSymbols[wght].ttf",
     "f7e7e04b4a24b6c78893d50cbfd2b2f6cae49617ab047bfef668d252adb128f7",
     "NotoSansSymbols-Regular.ttf", "NotoSansSymbols-OFL.txt", "NotoSansSymbols-LICENSE.txt"),
)
EMOJI = ("Noto-COLRv1.ttf", "b8e25ea68db82f9e4d0aee921f4420be2be39887bd5c893a2ad98710531f9d0c",
         "NotoColorEmoji-Regular.ttf", "NotoColorEmoji-OFL.txt", "NotoColorEmoji-LICENSE.txt")
LAST_RESORT = ("LastResortHE-Regular.ttf",
               "cb7c2262cb86a33e7bdfabd0a51746e738b0dd10924126c4530c414c5fc7e4b6",
               "LastResortHE-Regular.ttf", "LastResort-OFL.txt", "LastResort-LICENSE.txt")
LICENSE_SHA256 = {
    "NotoSansSymbols2-OFL.txt": "b118dd41337806a5d4797052c77caf3bd096aed783e5eb21b4d11154351e1ac0",
    "NotoSansSymbols-OFL.txt": "b118dd41337806a5d4797052c77caf3bd096aed783e5eb21b4d11154351e1ac0",
    "NotoColorEmoji-OFL.txt": "6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2",
    "LastResort-OFL.txt": "fc8fc512b27846bdb0d6645bed8069ac87ea599548b58a8d04bc3b0ea705a9c4",
}
EMOJI_DATA = ("emoji-data.txt", "2cb2bb9455cda83e8481541ecf5b6dfda66a3bb89efa3fa7c5297eccf607b72b")

# As fontes do app que vêm antes na cadeia (em <saída>): o que elas têm não entra nas de símbolos.
BEFORE = ("Inter-Regular.ttf", "ConcurseiroMatematica.ttf")


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_checked(path, digest):
    data = open(path, "rb").read()
    if sha256(data) != digest:
        sys.exit(f"SHA-256 de {path} não confere: {sha256(data)}")
    return data


def emoji_presentation(text):
    """Os caracteres com Emoji_Presentation=Yes (os que são emoji por padrão)."""
    result = set()
    for line in text.splitlines():
        line = line.split("#")[0].strip()
        if not line:
            continue
        points, prop = (part.strip() for part in line.split(";"))
        if prop != "Emoji_Presentation":
            continue
        first, _, last = points.partition("..")
        result.update(range(int(first, 16), int(last or first, 16) + 1))
    return result


def static_font(data):
    # recalcTimestamp=False: mantém head.modified do original (saída determinística).
    font = TTFont(io.BytesIO(data), recalcTimestamp=False)
    if "fvar" in font:
        font = instancer.instantiateVariableFont(font, {"wght": 400}, updateFontNames=False)
    assert "glyf" in font and "fvar" not in font, "o app só lê TrueType estática"
    return font


def write_subset(font, unicodes, out_path):
    options = subset.Options()
    options.layout_features = []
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
    presentation = emoji_presentation(
        read_checked(f"{source}/{EMOJI_DATA[0]}", EMOJI_DATA[1]).decode("utf-8"))

    report = []
    for name, digest, out_name, _, _ in SYMBOLS:
        font = static_font(read_checked(f"{source}/{name}", digest))
        unicodes = sorted(c for c in font.getBestCmap()
                          if c not in covered and c not in presentation)
        font = write_subset(font, unicodes, f"{out_dir}/{out_name}")
        covered |= set(unicodes)
        report.append(out_name)

    # A de emoji: só sem as tabelas verticais. Sem recalcular as caixas, as tabelas que não são
    # tocadas (glyf, COLR, GSUB) são copiadas como estão.
    name, digest, out_name, _, _ = EMOJI
    read_checked(f"{source}/{name}", digest)
    font = TTFont(f"{source}/{name}", lazy=True, recalcBBoxes=False, recalcTimestamp=False)
    assert "COLR" in font and font["COLR"].version == 1, "a fonte de emoji precisa da COLRv1"
    del font["vhea"]
    del font["vmtx"]
    font.save(f"{out_dir}/{out_name}")
    report.append(out_name)

    # O último recurso: como veio.
    name, digest, out_name, _, _ = LAST_RESORT
    with open(f"{out_dir}/{out_name}", "wb") as f:
        f.write(read_checked(f"{source}/{name}", digest))
    report.append(out_name)

    for out_name in report:
        data = open(f"{out_dir}/{out_name}", "rb").read()
        font = TTFont(io.BytesIO(data), lazy=True)
        print(f"ok: {out_name}: {font['maxp'].numGlyphs} glifos, "
              f"{len(font.getBestCmap())} caracteres, {len(data)} bytes, SHA-256 {sha256(data)}")

    for _, _, _, license_in, license_out in SYMBOLS + (EMOJI, LAST_RESORT):
        data = read_checked(f"{source}/{license_in}", LICENSE_SHA256[license_in])
        with open(f"{out_dir}/{license_out}", "wb") as f:
            f.write(data)


if __name__ == "__main__":
    main()
