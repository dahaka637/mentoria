#!/usr/bin/env python3
"""gerar_icone.py — os ícones do MentorIA a partir da marca desenhada pelo app.

A marca (src/app/app_logo.c) é desenhada pelo próprio app; o headless a grava com transparência
nos lados dos ícones:

    out/release/bin/mentoria-headless --out /tmp/marca --icone
    python3 -I scripts/gerar_icone.py /tmp/marca assets/icon

Este script, rodado quando a marca muda:

1. confere que há um PNG RGBA para cada lado (mentoria-<lado>.png);
2. copia o de 256 px (o ícone da janela, embutido em platform_sdl3.c) e o de 512 (o do atalho do
   sistema, que o instalador copia para a pasta de dados) para a pasta de destino;
3. monta mentoria.ico (o do .exe, por mentoria.rc) com uma entrada PNG por lado, de 16 a 256: o
   formato que o Windows lê desde o Vista.

Só a biblioteca padrão: nada a instalar.
"""

import os
import shutil
import struct
import sys

ICO_SIDES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


def png_size(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise ValueError("não é um PNG")
    width, height, depth, color = struct.unpack(">IIBB", data[16:26])
    if depth != 8 or color != 6:
        raise ValueError("o PNG precisa ser RGBA de 8 bits")
    return width, height


def read_side(folder, side):
    path = os.path.join(folder, f"mentoria-{side}.png")
    with open(path, "rb") as file:
        data = file.read()
    if png_size(data) != (side, side):
        raise ValueError(f"{path}: o lado não é {side}")
    return path, data


def build_ico(images):
    header = struct.pack("<HHH", 0, 1, len(images))
    entries = b""
    offset = 6 + 16 * len(images)
    for side, data in images:
        byte = 0 if side >= 256 else side  # 0 = 256 no ICONDIRENTRY
        entries += struct.pack("<BBBBHHII", byte, byte, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    return header + entries + b"".join(data for _, data in images)


def main():
    if len(sys.argv) != 3:
        sys.exit("uso: gerar_icone.py <pasta com mentoria-<lado>.png> <pasta de destino>")
    source, target = sys.argv[1], sys.argv[2]
    images = [(side, read_side(source, side)[1]) for side in ICO_SIDES]
    os.makedirs(target, exist_ok=True)
    shutil.copyfile(read_side(source, 256)[0], os.path.join(target, "mentoria-256.png"))
    shutil.copyfile(read_side(source, 512)[0], os.path.join(target, "mentoria.png"))
    with open(os.path.join(target, "mentoria.ico"), "wb") as file:
        file.write(build_ico(images))
    for name in ("mentoria-256.png", "mentoria.png", "mentoria.ico"):
        print(os.path.join(target, name))


if __name__ == "__main__":
    main()
