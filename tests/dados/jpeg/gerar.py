# gerar.py — gera os JPEGs de teste do tests/test_jpeg.c e as saídas esperadas.
#
# Rode da raiz do repositório:  python3 -I tests/dados/jpeg/gerar.py
# Precisa do Pillow e do cjpeg (os dois com libjpeg-turbo). As saídas esperadas são as do Pillow
# (Image.open(...).convert("RGB"); as reduzidas, com draft()), gravadas em PNG RGB de 8 bits.
# Os arquivos são o registro: o teste não depende de regerar nada, e uma versão nova do Pillow
# pode mudar bytes dos JPEGs gerados (o que vale é a saída esperada gravada junto de cada um).

import os
import subprocess
import sys
import tempfile
import zlib

from PIL import Image

AQUI = os.path.dirname(os.path.abspath(__file__))
REDUCOES = (2, 4, 8)
# Do tamanho das miniaturas do YouTube: a referência é só o CRC (ver crc_esperado).
GRANDES = ("mq-320x180", "hq-480x360-prog")


def cena(w, h, detalhe):
    """Gradientes, um disco de borda dura, listras finas e ruído determinístico."""
    img = Image.new("RGB", (w, h))
    px = img.load()
    cx, cy, raio = w * 0.62, h * 0.42, min(w, h) * 0.3
    for y in range(h):
        for x in range(w):
            r = 255 * x // max(w - 1, 1)
            g = 255 * y // max(h - 1, 1)
            b = (x * 7 + y * 3) * 4 % 256
            if (x - cx) ** 2 + (y - cy) ** 2 <= raio * raio:
                r, g, b = 236, 42, 66
            elif x < w // 4 and y > h // 2:
                v = 250 if (x + y) // detalhe % 2 else 12
                r, g, b = v, v, v
            ruido = ((x * 73856093) ^ (y * 19349663)) % 41 - 20
            if y < h // 3:
                r, g, b = (min(255, max(0, c + ruido)) for c in (r, g, b))
            px[x, y] = (r, g, b)
    return img


def esperado(caminho_jpeg):
    """A saída do Pillow em RGB: {redução: imagem}, no tamanho cheio (1) e em 1/2, 1/4 e 1/8."""
    with Image.open(caminho_jpeg) as im:
        saidas = {1: im.convert("RGB")}
        w, h = im.size
    for s in REDUCOES:
        if w < s or h < s:
            continue  # o draft do Pillow não reduz abaixo de um pixel por bloco
        with Image.open(caminho_jpeg) as im:
            im.draft(None, (w // s, h // s))
            assert im.size == ((w + s - 1) // s, (h + s - 1) // s), (im.size, s)
            saidas[s] = im.convert("RGB")
    return saidas


def grava_esperado(caminho_jpeg, nome):
    """Em PNG: <nome>.png e <nome>-<n>.png."""
    for s, img in esperado(caminho_jpeg).items():
        img.save(os.path.join(AQUI, nome + ("" if s == 1 else f"-{s}") + ".png"))


def crc_esperado(caminho_jpeg, nome):
    """Só o CRC-32 dos bytes RGB (as imagens grandes não vão em PNG para o repositório): a
    linha para a tabela test_crc_references do test_jpeg.c."""
    crcs = [f"0x{zlib.crc32(img.tobytes()):08X}" for img in esperado(caminho_jpeg).values()]
    print(f'    {{"{nome}", {{{", ".join(crcs)}}}}},')


def pil(nome, img, **opcoes):
    caminho = os.path.join(AQUI, nome + ".jpg")
    img.save(caminho, "JPEG", **opcoes)
    return caminho


def cjpeg(nome, img, *args, tmp):
    entrada = os.path.join(tmp, nome + (".pgm" if img.mode == "L" else ".ppm"))
    img.save(entrada)
    caminho = os.path.join(AQUI, nome + ".jpg")
    subprocess.run(["cjpeg", *args, "-outfile", caminho, entrada], check=True)
    return caminho


def segmentos(dados):
    """Os segmentos até o SOS: [(marcador, bytes do segmento inteiro)] e o resto do arquivo."""
    assert dados[:2] == b"\xff\xd8"
    pos, lista = 2, []
    while True:
        assert dados[pos] == 0xFF
        marcador = dados[pos + 1]
        tamanho = int.from_bytes(dados[pos + 2 : pos + 4], "big")
        if marcador == 0xDA:
            return lista, dados[pos:]
        lista.append((marcador, dados[pos : pos + 2 + tamanho]))
        pos += 2 + tamanho


def remonta(lista, resto):
    return b"\xff\xd8" + b"".join(s for _, s in lista) + resto


def adobe(transformacao):
    corpo = b"Adobe" + bytes([0, 100, 0, 0, 0, 0, transformacao])
    return (0xEE, b"\xff\xee" + (len(corpo) + 2).to_bytes(2, "big") + corpo)


def deriva(origem, nome, transforma):
    with open(origem, "rb") as f:
        dados = transforma(f.read())
    caminho = os.path.join(AQUI, nome + ".jpg")
    with open(caminho, "wb") as f:
        f.write(dados)
    return caminho


def sem_jfif_com_adobe(dados):
    """Troca o APP0 JFIF por um APP14 Adobe com transformação 1 (YCbCr)."""
    lista, resto = segmentos(dados)
    lista = [s for s in lista if s[0] != 0xE0]
    return remonta([adobe(1)] + lista, resto)


def sem_adobe(dados):
    """Tira o APP14: sobram os identificadores 'R', 'G', 'B' para dizer que é RGB."""
    lista, resto = segmentos(dados)
    return remonta([s for s in lista if s[0] != 0xEE], resto)


def com_preenchimento(dados):
    """Dois bytes 0xFF de preenchimento antes de todo marcador depois do SOI (RSTn inclusive)."""
    saida = bytearray(dados[:2])
    i = 2
    while i < len(dados):
        b = dados[i]
        if b == 0xFF and i + 1 < len(dados) and dados[i + 1] not in (0x00, 0xFF):
            saida += b"\xff\xff"
        saida.append(b)
        i += 1
    return bytes(saida)


def main():
    if not os.path.exists("build.sh"):
        sys.exit("rode da raiz do repositório")
    for f in os.listdir(AQUI):
        if f.endswith((".jpg", ".png")):
            os.remove(os.path.join(AQUI, f))
    pequena = cena(37, 29, 1)
    cinza = pequena.convert("L")
    with tempfile.TemporaryDirectory() as tmp:
        # Casos com referência (tamanho cheio e reduções).
        casos = {
            "base-444": pil("base-444", pequena, quality=92, subsampling=0),
            "base-422": pil("base-422", pequena, quality=85, subsampling=1),
            "base-420": pil("base-420", pequena, quality=75, subsampling=2),
            "base-440": cjpeg("base-440", pequena, "-quality", "80", "-sample", "1x2,1x1,1x1", tmp=tmp),
            "mista": cjpeg("mista", pequena, "-quality", "88", "-sample", "2x1,1x2,1x1", tmp=tmp),
            "croma-maior": cjpeg("croma-maior", pequena, "-sample", "1x1,2x2,1x2", tmp=tmp),
            "cinza": pil("cinza", cinza, quality=90),
            "cinza-2x2": cjpeg("cinza-2x2", cinza, "-sample", "2x2", tmp=tmp),
            "prog-420": pil("prog-420", pequena, quality=80, subsampling=2, progressive=True),
            "prog-444": pil("prog-444", pequena, quality=95, subsampling=0, progressive=True,
                            optimize=True),
            "prog-cinza": pil("prog-cinza", cinza, quality=70, progressive=True),
            "reinicio-420": pil("reinicio-420", pequena, quality=75, subsampling=2,
                                restart_marker_blocks=1),
            "prog-reinicio": pil("prog-reinicio", pequena, quality=85, subsampling=2,
                                 progressive=True, restart_marker_blocks=3),
            "rgb": pil("rgb", pequena, quality=90, keep_rgb=True),
            "dqt16": cjpeg("dqt16", pequena, "-qtables", os.path.join(tmp, "q.txt"), "-sample",
                           "2x2,1x1,1x1", tmp=tmp) if escreve_qtables(tmp) else None,
            "sequencial-3-scans": cjpeg("sequencial-3-scans", pequena, "-sample", "2x1,1x1,1x1",
                                        "-scans", escreve(tmp, "seq.txt", "0;\n1 2;\n"), tmp=tmp),
            "prog-script": cjpeg("prog-script", pequena, "-sample", "2x2,1x1,1x1", "-scans",
                                 escreve(tmp, "prog.txt", SCRIPT_PROGRESSIVO), tmp=tmp),
            "minusculo-420": pil("minusculo-420", cena(3, 5, 1), quality=90, subsampling=2),
            "estreito-422": pil("estreito-422", cena(4, 7, 1), quality=90, subsampling=1),
            "pixel": pil("pixel", cena(1, 1, 1), quality=90, subsampling=2),
            # Como as miniaturas do YouTube (mqdefault e hqdefault).
            "mq-320x180": pil("mq-320x180", cena(320, 180, 3), quality=85, subsampling=2),
            "hq-480x360-prog": pil("hq-480x360-prog", cena(480, 360, 3), quality=85,
                                   subsampling=2, progressive=True),
        }
        casos["adobe-ycc"] = deriva(casos["base-420"], "adobe-ycc", sem_jfif_com_adobe)
        casos["ids-rgb"] = deriva(casos["rgb"], "ids-rgb", sem_adobe)
        casos["preenchimento"] = deriva(casos["reinicio-420"], "preenchimento", com_preenchimento)
        for nome, caminho in casos.items():
            if nome in GRANDES:
                crc_esperado(caminho, nome)
            else:
                grava_esperado(caminho, nome)
        # Formatos fora do escopo: o teste confere que viram erro.
        cjpeg("aritmetico", pequena, "-arithmetic", tmp=tmp)
        cjpeg("sem-perdas", pequena, "-lossless", "1", tmp=tmp)
        cjpeg("12-bits", pequena, "-precision", "12", tmp=tmp)
        cjpeg("411", pequena, "-sample", "4x1,1x1,1x1", tmp=tmp)
        pil("cmyk", pequena.convert("CMYK"), quality=90)
    for f in sorted(os.listdir(AQUI)):
        if f.endswith(".jpg"):
            with open(os.path.join(AQUI, f), "rb") as arq:
                dados = arq.read()
            print(f"{f:28} {len(dados):6} bytes  crc32 {zlib.crc32(dados):08x}")


# DC sem entrelaçar e entrelaçado, aproximações sucessivas em vários níveis e faixas de AC.
SCRIPT_PROGRESSIVO = """\
0: 0 0 0 2;
1 2: 0 0 0 1;
0: 1 9 0 3;
0: 10 63 0 2;
1: 1 63 0 1;
2: 1 63 0 0;
0: 0 0 2 1;
0: 1 9 3 2;
0: 1 63 2 1;
0: 0 0 1 0;
1 2: 0 0 1 0;
0: 1 63 1 0;
1: 1 63 1 0;
"""


def escreve(tmp, nome, texto):
    caminho = os.path.join(tmp, nome)
    with open(caminho, "w") as f:
        f.write(texto)
    return caminho


def escreve_qtables(tmp):
    """Tabelas com valores acima de 255: o cjpeg grava a DQT com 16 bits e o quadro como SOF1."""
    luma = [16 * (1 + (i % 8) + (i // 8)) + (300 if i == 63 else 0) for i in range(64)]
    croma = [min(1000, 20 * (1 + i // 4)) for i in range(64)]
    linhas = []
    for tabela in (luma, croma):
        for r in range(8):
            linhas.append(" ".join(str(v) for v in tabela[r * 8 : r * 8 + 8]))
        linhas.append("")
    escreve(tmp, "q.txt", "\n".join(linhas))
    return True


if __name__ == "__main__":
    main()
