#!/usr/bin/env python3
"""recortar_fontes.py — gera as fontes de texto do app a partir dos pacotes oficiais.

Dois perfis. A leitura das notas (o renderizador de documento do app, docs/arquitetura.md,
"Documentos") usa a Literata de texto (12pt) em quatro estilos, os itálicos da Inter (tabelas,
legendas, rodapés) e a JetBrains Mono (código): os arquivos originais trazem cirílico, vietnamita,
centenas de símbolos e as instruções de hinting, que o app não usa (inteiros, somariam 2,4 MB ao
executável), e o recorte escolhe os caracteres (RANGES). A interface usa a Inter em três pesos e a
Literata de títulos (36pt): delas fica todo caractere que o original tem (a Inter é a fonte de
reserva das notas para o que falta nas outras), e sai só o que o app nunca alcança: as instruções
de hinting (o rasterizador não as executa), os nomes dos glifos, os recursos de layout menos o
kerning (o app só lê o 'kern' da GPOS) e os glifos que só esses recursos alcançam (as alternativas
estilísticas da GSUB, que o app não aplica); os caracteres, as métricas e os contornos são os
mesmos, e as telas, pixel a pixel. Este script, rodado uma vez por atualização de uma das fontes:

1. confere o SHA-256 de cada pacote (.zip) e de cada arquivo tirado dele;
2. recorta cada fonte da leitura para o que o português e os textos de estudo usam (latim básico, Latin-1
   e Latin Extended-A, acentos soltos e combinantes, grego, pontuação geral, sobrescritos e
   subscritos, moedas, símbolos de letras, frações e algarismos romanos, setas, operadores,
   técnicos, formas geométricas, símbolos e dingbats, as ligaduras prontas e o U+FFFD que o
   markdown põe no lugar de UTF-8 inválido); o que faltar numa fonte o app busca na Inter e
   depois na de matemática, na de emoji e nas de símbolos (a cadeia de reserva de app_fonts.c); as
   da interface ficam com todos os caracteres;
3. tira as instruções de hinting (o app as ignora) e todo recurso de layout menos o kerning;
4. escreve as fontes em <saída> com o mesmo nome do arquivo original (a OFL destas três não
   reserva nome: a versão recortada pode manter o da família) e a licença da JetBrains Mono (as
   da Inter e da Literata já estão lá e são as mesmas dos pacotes, o que o script confere).

O resultado é determinístico para a mesma versão do fontTools (mesmos bytes a cada execução).

Uso (da raiz do repositório; o fontTools num venv, porque o -I do python também ignora o
site-packages do usuário):
    python3 -m venv out/third_party/downloads/venv-fonttools
    out/third_party/downloads/venv-fonttools/bin/pip install fonttools==4.68.0
    mkdir -p out/third_party/downloads/fontes-leitura
    curl -fsSL -o out/third_party/downloads/fontes-leitura/literata-3.103.zip \\
        https://github.com/googlefonts/literata/releases/download/3.103/3.103.zip
    curl -fsSL -o out/third_party/downloads/fontes-leitura/Inter-4.1.zip \\
        https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip
    curl -fsSL -o out/third_party/downloads/fontes-leitura/JetBrainsMono-2.304.zip \\
        https://github.com/JetBrains/JetBrainsMono/releases/download/v2.304/JetBrainsMono-2.304.zip
    out/third_party/downloads/venv-fonttools/bin/python -I scripts/recortar_fontes.py \
        out/third_party/downloads/fontes-leitura assets/fonts
"""

import hashlib
import io
import sys
import zipfile

from fontTools import subset
from fontTools.ttLib import TTFont

PACKAGES = {
    "literata-3.103.zip": "f7fb973cafb26cf785cbebaeaf51c18f87c15a3bcf4d82a7d4857564db5b056d",
    "Inter-4.1.zip": "9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e",
    "JetBrainsMono-2.304.zip": "6f6376c6ed2960ea8a963cd7387ec9d76e3f629125bc33d1fdcd7eb7012f7bbf",
}

# (pacote, caminho dentro dele, SHA-256 do arquivo, nome da saída): as da leitura, recortadas aos
# caracteres de RANGES.
FONTS = (
    ("literata-3.103.zip", "fonts/ttf/Literata-Regular.ttf",
     "0390890de9bb9d5862a6ba4125b82c61792ccc3d66b63e73eee75c1a16fcd208", "Literata-Regular.ttf"),
    ("literata-3.103.zip", "fonts/ttf/Literata-Italic.ttf",
     "198f70cc9a17bab578553fa274b81984d58c440efe26bc06f1d841c194b6691a", "Literata-Italic.ttf"),
    ("literata-3.103.zip", "fonts/ttf/Literata-SemiBold.ttf",
     "ee8f9413ebc974e1c1cfc76f6bdb9d08ddaadc66eeddd7320a65f8c581284d6d", "Literata-SemiBold.ttf"),
    ("literata-3.103.zip", "fonts/ttf/Literata-SemiBoldItalic.ttf",
     "bf22f3e03804210abc5ee62362eb80fdd20829f69ef73fe1213347022b26963d",
     "Literata-SemiBoldItalic.ttf"),
    ("Inter-4.1.zip", "extras/ttf/Inter-Italic.ttf",
     "bbc051dd204b5019a1aa0bc0ae2aa8a05ab13e7a3f979fa357631dc7feb6833a", "Inter-Italic.ttf"),
    ("Inter-4.1.zip", "extras/ttf/Inter-SemiBoldItalic.ttf",
     "eff2930c3d3b35d3fcf5f76252b6baef4c3e907d9d2fde1d16cf5d417f8deef4",
     "Inter-SemiBoldItalic.ttf"),
    ("JetBrainsMono-2.304.zip", "fonts/ttf/JetBrainsMono-Regular.ttf",
     "a0bf60ef0f83c5ed4d7a75d45838548b1f6873372dfac88f71804491898d138f",
     "JetBrainsMono-Regular.ttf"),
)

# As da interface: todos os caracteres do original (só sai o que o app nunca alcança).
INTERFACE = (
    ("Inter-4.1.zip", "extras/ttf/Inter-Regular.ttf",
     "40d692fce188e4471e2b3cba937be967878f631ad3ebbbdcd587687c7ebe0c82", "Inter-Regular.ttf"),
    ("Inter-4.1.zip", "extras/ttf/Inter-Medium.ttf",
     "97ad806f526e41546d46365bb3a393145f75b7b1568913db74549ad8b8dba872", "Inter-Medium.ttf"),
    ("Inter-4.1.zip", "extras/ttf/Inter-SemiBold.ttf",
     "78a843fade9d4612a5567302fb595b56976eb5fcebf4fea5a5912d638bafcde3", "Inter-SemiBold.ttf"),
    ("literata-3.103.zip", "fonts/ttf/Literata36pt-SemiBold.ttf",
     "34a1012a61111f3c73885db8e87121687364a338fe4982c925de76740f94c78b",
     "Literata36pt-SemiBold.ttf"),
)

# (pacote, caminho, nome em <saída>): as licenças. As que já existem precisam ser iguais.
LICENSES = (
    ("literata-3.103.zip", "OFL.txt", "Literata-LICENSE.txt"),
    ("Inter-4.1.zip", "LICENSE.txt", "Inter-LICENSE.txt"),
    ("JetBrainsMono-2.304.zip", "OFL.txt", "JetBrainsMono-LICENSE.txt"),
)

# Blocos Unicode pedidos (inclusivos); o recorte só leva o que a fonte tem.
RANGES = (
    (0x0020, 0x007E),  # latim básico
    (0x00A0, 0x00FF),  # Latin-1 (acentos do português, º ª § « » · × ÷ ¹ ² ³ ½)
    (0x0100, 0x017F),  # Latin Extended-A (nomes estrangeiros, œ)
    (0x0192, 0x0192),  # ƒ
    (0x0218, 0x021B),  # Ș ș Ț ț
    (0x02BB, 0x02BC),  # ʻ ʼ
    (0x02C6, 0x02DD),  # acentos soltos (ˆ ˇ ˘ ˙ ˚ ˛ ˜ ˝)
    (0x0300, 0x036F),  # acentos combinantes
    (0x0370, 0x03FF),  # grego (α, Δ, π, Σ nos textos de estudo)
    (0x1E9E, 0x1E9E),  # ẞ
    (0x2000, 0x206F),  # pontuação geral (travessões, aspas, reticências, ‰, ′)
    (0x2070, 0x209F),  # sobrescritos e subscritos
    (0x20A0, 0x20CF),  # moedas (€)
    (0x2100, 0x214F),  # símbolos de letras (№, ℓ, ™)
    (0x2150, 0x218F),  # frações e algarismos romanos
    (0x2190, 0x21FF),  # setas
    (0x2200, 0x22FF),  # operadores (≤ ≥ ≠ ≈ − ∞)
    (0x2300, 0x23FF),  # técnicos (⌘ ⌥ ⏎, para as teclas)
    (0x2460, 0x24FF),  # alfanuméricos circulados (①)
    (0x2500, 0x259F),  # desenhos de caixa e blocos (as árvores ├── e os diagramas em texto)
    (0x25A0, 0x25FF),  # formas geométricas (■ ▲ ●)
    (0x2600, 0x27BF),  # símbolos e dingbats (★ ✓ ✗)
    (0xFB00, 0xFB06),  # ligaduras prontas (ﬁ ﬂ)
    (0xFFFD, 0xFFFD),  # o caractere de substituição
)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: recortar_fontes.py <pasta com os .zip> <pasta de saída>")
    source, out_dir = sys.argv[1], sys.argv[2]
    packages = {}
    for name, digest in PACKAGES.items():
        data = open(f"{source}/{name}", "rb").read()
        if sha256(data) != digest:
            sys.exit(f"SHA-256 de {name} não confere: {sha256(data)}")
        packages[name] = zipfile.ZipFile(io.BytesIO(data))

    reading = [c for first, last in RANGES for c in range(first, last + 1)]
    for package, member, digest, out_name in FONTS + INTERFACE:
        data = packages[package].read(member)
        if sha256(data) != digest:
            sys.exit(f"SHA-256 de {package}:{member} não confere: {sha256(data)}")
        # recalcTimestamp=False: mantém head.modified do original (saída determinística).
        font = TTFont(io.BytesIO(data), recalcTimestamp=False)
        assert "glyf" in font and "fvar" not in font, f"{member}: o app só lê TrueType estática"
        # A leitura: os caracteres de RANGES; a interface: todos os do original.
        unicodes = reading if (package, member, digest, out_name) in FONTS else \
            sorted(font.getBestCmap())
        options = subset.Options()
        options.layout_features = ["kern"]
        options.hinting = False
        options.notdef_outline = True
        options.name_IDs = ["*"]
        options.name_languages = ["*"]
        options.drop_tables += ["DSIG"]
        subsetter = subset.Subsetter(options)
        subsetter.populate(unicodes=unicodes)
        subsetter.subset(font)
        font.save(f"{out_dir}/{out_name}")
        size = len(open(f"{out_dir}/{out_name}", "rb").read())
        print(f"ok: {out_name}: {len(font.getGlyphOrder())} glifos, {len(data)} → {size} bytes")

    for package, member, out_name in LICENSES:
        data = packages[package].read(member)
        path = f"{out_dir}/{out_name}"
        try:
            existing = open(path, "rb").read()
        except FileNotFoundError:
            existing = None
        if existing is None:
            with open(path, "wb") as f:
                f.write(data)
        elif existing != data:
            sys.exit(f"{path} difere da licença de {package}:{member}")


if __name__ == "__main__":
    main()
