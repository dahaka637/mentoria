#!/usr/bin/env python3
"""recortar_matematica.py — gera a fonte de matemática do app a partir do STIX Two Math.

O STIX Two Math 2.13 b171 (SIL OFL 1.1) já vem em TrueType (contornos glyf, que o módulo font
lê) com a tabela MATH, mas tem 6760 glifos e 1,5 MB, quase tudo fora do que as fórmulas usam.
Este script, rodado uma vez por atualização da fonte:

1. confere o SHA-256 do arquivo baixado;
2. recorta para os blocos Unicode que a composição usa (latim básico e Latin-1, para \\text;
   acentos combinantes; grego; pontuação geral; símbolos de letras; setas; operadores;
   técnicos, com as peças de delimitadores; formas geométricas; símbolos matemáticos
   variados A e B; operadores suplementares; alfanuméricos matemáticos). O recorte do fontTools
   leva junto o que a tabela MATH alcança a partir desses glifos: as variantes de tamanho e as
   peças das montagens de delimitadores, radicais, integrais, acentos largos e chaves;
3. tira as instruções de hinting (o app as ignora) e todo recurso de layout menos o kerning;
4. renomeia a família para "Concurseiro Matematica": a versão recortada é uma versão
   modificada pela OFL, e "STIX Fonts" e "STIX Two" são marcas registradas do IEEE (tabela
   name). O copyright e a licença ficam na tabela name;
5. escreve ConcurseiroMatematica.ttf e a licença (STIXTwo-LICENSE.txt, o OFL.txt do projeto).

O resultado é determinístico para a mesma versão do fontTools (mesmos bytes a cada execução).

Uso (da raiz do repositório), com o fontTools num ambiente virtual (o -I, que isola o script da
pasta atual, também tira do caminho os pacotes de `pip install --user`; os do venv ficam):
    python3 -m venv out/third_party/downloads/venv-fonttools
    out/third_party/downloads/venv-fonttools/bin/pip install fonttools==4.68.0
    mkdir -p out/third_party/downloads/stix-2.13b171
    curl -fsSL --output-dir out/third_party/downloads/stix-2.13b171 -O \\
        https://raw.githubusercontent.com/stipub/stixfonts/v2.13b171/fonts/static_ttf/STIXTwoMath-Regular.ttf
    curl -fsSL --output-dir out/third_party/downloads/stix-2.13b171 -O \\
        https://raw.githubusercontent.com/stipub/stixfonts/v2.13b171/OFL.txt
    out/third_party/downloads/venv-fonttools/bin/python -I scripts/recortar_matematica.py \\
        out/third_party/downloads/stix-2.13b171 assets/fonts
"""

import hashlib
import sys

from fontTools import subset
from fontTools.ttLib import TTFont

VERSION = "2.13 b171"
FONT_SHA256 = "49b22767985171bce579307b21d98f4d35012fa39e316acc4ffcab8644dfb69b"
FAMILY = "Concurseiro Matematica"
POSTSCRIPT = "ConcurseiroMatematica-Regular"

# Blocos Unicode mantidos (inclusivos).
RANGES = (
    (0x0020, 0x007E),    # latim básico
    (0x00A0, 0x00FF),    # Latin-1 (acentos do português em \text)
    (0x0300, 0x036F),    # acentos combinantes (\hat, \bar, \tilde, \dot...)
    (0x0370, 0x03FF),    # grego
    (0x2000, 0x206F),    # pontuação geral (linhas, primos, ‖, …)
    (0x20D0, 0x20FF),    # combinantes para símbolos (\vec)
    (0x2100, 0x214F),    # símbolos de letras (ℓ, ℏ, ℝ e as lacunas dos alfabetos matemáticos)
    (0x2190, 0x21FF),    # setas
    (0x2200, 0x22FF),    # operadores matemáticos
    (0x2300, 0x23FF),    # técnicos: ⌊⌋⌈⌉, peças de delimitadores, chaves horizontais
    (0x25A0, 0x25FF),    # formas geométricas (△, □)
    (0x27C0, 0x27FF),    # símbolos matemáticos variados A (⟨⟩) e setas longas
    (0x2900, 0x297F),    # setas suplementares B (⤷, ⥅: as do texto também vêm daqui)
    (0x2980, 0x29FF),    # símbolos matemáticos variados B
    (0x2A00, 0x2AFF),    # operadores suplementares (⨁, ⩽, ⩾)
    (0x1D400, 0x1D7FF),  # alfanuméricos matemáticos (\mathbf, \mathbb, \mathcal...)
)


def rename(font):
    for record in font["name"].names:
        if record.nameID in (1, 16, 21):
            record.string = FAMILY
        elif record.nameID in (4, 18):
            record.string = FAMILY + " Regular"
        elif record.nameID == 6:
            record.string = POSTSCRIPT
        elif record.nameID == 3:
            record.string = f"{POSTSCRIPT};recorte de STIX Two Math {VERSION}"
    for record in font["name"].names:
        if record.nameID in (1, 4, 6, 16, 18, 21):
            assert "STIX" not in record.toUnicode(), record


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: recortar_matematica.py <pasta com STIXTwoMath-Regular.ttf e OFL.txt> "
                 "<pasta de saída>")
    source, out_dir = sys.argv[1], sys.argv[2]
    data = open(f"{source}/STIXTwoMath-Regular.ttf", "rb").read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != FONT_SHA256:
        sys.exit(f"SHA-256 do STIXTwoMath-Regular.ttf não confere: {digest}")

    # recalcTimestamp=False: mantém head.modified do original (saída determinística).
    font = TTFont(f"{source}/STIXTwoMath-Regular.ttf", recalcTimestamp=False)
    options = subset.Options()
    options.layout_features = ["kern"]
    options.hinting = False
    options.notdef_outline = True
    options.name_IDs = ["*"]
    options.name_languages = ["*"]
    options.drop_tables += ["DSIG"]
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=[c for first, last in RANGES for c in range(first, last + 1)])
    subsetter.subset(font)
    assert "MATH" in font, "o recorte perdeu a tabela MATH"
    rename(font)
    font.save(f"{out_dir}/ConcurseiroMatematica.ttf")
    with open(f"{source}/OFL.txt", "rb") as f:
        license_text = f.read()
    with open(f"{out_dir}/STIXTwo-LICENSE.txt", "wb") as f:
        f.write(license_text)
    print(f"ok: {len(font.getGlyphOrder())} glifos em {out_dir}/ConcurseiroMatematica.ttf")


if __name__ == "__main__":
    main()
