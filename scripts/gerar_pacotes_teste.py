#!/usr/bin/env python3
"""Gera os pacotes de teste da atualização automática em tests/dados/atualizacao/.

Os dois bons saem das mesmas ferramentas do ./build.sh dist (o GNU tar com o gzip e o zip da
Info-ZIP), para o leitor ser testado no que ele vai encontrar de verdade; os ruins são montados à
mão (o tarfile e o zipfile do Python, e bytes trocados depois), um defeito em cada. Os testes estão
em tests/test_atualizacao.c, que diz o que cada um tem de provocar.

Uso: python3 scripts/gerar_pacotes_teste.py (refeito só quando os testes pedirem um caso novo).
"""

import gzip
import hashlib
import io
import os
import shutil
import subprocess
import tarfile
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "tests", "dados", "atualizacao")
LINUX = "MentorIA-9.9.9-linux-x86_64"
WINDOWS = "MentorIA-9.9.9-windows-x86_64"
# Um caminho com mais de 100 bytes, que o tar guarda num cabeçalho à parte ('L' do GNU, "path" do pax
# ou o prefixo do ustar).
LONGO = "share/mentoria/brain/API/conteudo/uma-pasta-com-um-nome-bem-comprido/e-outra-ainda/arquivo.md"


def somas(files):
    """O SHA256SUMS de `files` (caminho → bytes), como o dist o faz (nomes em ordem de bytes)."""
    lines = [f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in sorted(files.items())]
    return "".join(lines).encode()


def linux_files():
    files = {
        "bin/mentoria": b"o programa\n",
        "bin/mentoria-agente": b"o agente\n",
        "lib/mentoria/libmentoria-dados.so": b"\x7fELF uma biblioteca\n" * 50,
        "LICENSE.md": "Licença MentorIA 1.0 (teste)\n".encode(),
        "instalar.sh": b"#!/usr/bin/env bash\necho instalar\n",
        LONGO: "# Um arquivo fundo\n\nCom acento: ação.\n".encode(),
    }
    files["SHA256SUMS"] = somas(files)
    return files


def windows_files():
    files = {
        "mentoria.exe": b"MZ o programa\n" * 40,
        "mentoria-dados.dll": b"MZ a biblioteca\n" * 40,
        "brain/README.md": b"# brain\n",
    }
    files["SHA256SUMS"] = somas(files)
    return files


def stage(base, root, files, executables=()):
    for name, data in files.items():
        path = os.path.join(base, root, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        os.chmod(path, 0o755 if name in executables else 0o644)


def real_tools():
    """O tar.gz e o zip bons, pelas ferramentas do dist, com a data fixa."""
    with tempfile.TemporaryDirectory() as tmp:
        stage(tmp, LINUX, linux_files(), ("bin/mentoria", "bin/mentoria-agente", "instalar.sh"))
        stage(tmp, WINDOWS, windows_files())
        subprocess.run(["find", tmp, "-exec", "touch", "-h", "-d", "@1700000000", "{}", "+"],
                       check=True)
        tar = subprocess.run(["tar", "-C", tmp, "--sort=name", "--owner=0", "--group=0",
                              "--numeric-owner", "-cf", "-", LINUX], check=True,
                             capture_output=True).stdout
        with open(os.path.join(OUT, "linux.tar.gz"), "wb") as f:
            f.write(gzip.compress(tar, compresslevel=9, mtime=0))
        out = os.path.join(OUT, "windows.zip")
        if os.path.exists(out):
            os.remove(out)
        names = subprocess.run(["find", WINDOWS, "-type", "f"], cwd=tmp, check=True,
                               capture_output=True, text=True).stdout
        names = "\n".join(sorted(names.split())) + "\n"
        subprocess.run(["zip", "-q", "-X", "-9", "-@", out], cwd=tmp, input=names.encode(),
                       check=True)


def tar_gz(name, members, fmt=tarfile.GNU_FORMAT):
    """Um tar.gz de `members` (TarInfo, bytes ou None)."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=fmt) as t:
        for info, data in members:
            info.mtime = 0
            t.addfile(info, io.BytesIO(data) if data is not None else None)
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(gzip.compress(buf.getvalue(), compresslevel=9, mtime=0))


def file_info(path, data, mode=0o644):
    info = tarfile.TarInfo(path)
    info.size = len(data)
    info.mode = mode
    return info, data


def bad_tars():
    files = linux_files()
    ok = [file_info(f"{LINUX}/{n}", d) for n, d in sorted(files.items())]
    # O mesmo pacote em pax e em ustar (o caminho longo no "path" e no prefixo).
    tar_gz("pax.tar.gz", ok, tarfile.PAX_FORMAT)
    tar_gz("ustar.tar.gz", ok, tarfile.USTAR_FORMAT)
    tar_gz("fora.tar.gz", ok + [file_info("outra-pasta/x", b"x")])
    tar_gz("subida.tar.gz", ok + [file_info(f"{LINUX}/../x", b"x")])
    tar_gz("absoluto.tar.gz", ok + [file_info(f"/{LINUX}/x", b"x")])
    link = tarfile.TarInfo(f"{LINUX}/bin/atalho")
    link.type = tarfile.SYMTYPE
    link.linkname = "/etc/passwd"
    tar_gz("link.tar.gz", ok + [(link, None)])
    tar_gz("repetido.tar.gz", ok + [file_info(f"{LINUX}/LICENSE.md", b"outra")])
    tar_gz("reservado.tar.gz", ok + [file_info(f"{LINUX}/share/aux.txt", b"x")])
    changed = dict(files)
    changed["bin/mentoria"] = b"o programa trocado\n"
    tar_gz("soma.tar.gz",
           [file_info(f"{LINUX}/{n}", d) for n, d in sorted(changed.items())])
    extra = [file_info(f"{LINUX}/{n}", d) for n, d in sorted(files.items())]
    extra.append(file_info(f"{LINUX}/bin/sobrando", b"fora da lista"))
    tar_gz("sobrando.tar.gz", extra)
    # O tar inteiro, cortado ao meio; o gzip com o tamanho do rodapé mentindo; o CRC trocado.
    with open(os.path.join(OUT, "linux.tar.gz"), "rb") as f:
        good = f.read()
    raw = gzip.decompress(good)
    with open(os.path.join(OUT, "cortado.tar.gz"), "wb") as f:
        f.write(gzip.compress(raw[: len(raw) // 2], compresslevel=9, mtime=0))
    lying = bytearray(good)
    lying[-4:] = (1000).to_bytes(4, "little")
    with open(os.path.join(OUT, "tamanho.tar.gz"), "wb") as f:
        f.write(lying)
    crc = bytearray(good)
    crc[-8] ^= 0xFF
    with open(os.path.join(OUT, "crc.tar.gz"), "wb") as f:
        f.write(crc)
    # A soma de um cabeçalho do tar errada (o gzip, refeito, confere).
    header = bytearray(raw)
    header[0] ^= 0x01
    with open(os.path.join(OUT, "cabecalho.tar.gz"), "wb") as f:
        f.write(gzip.compress(bytes(header), compresslevel=9, mtime=0))


def bad_zips():
    files = windows_files()

    def zip_of(name, entries):
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
            for path, data in entries:
                z.writestr(zipfile.ZipInfo(path, (2024, 1, 1, 0, 0, 0)), data,
                           compress_type=zipfile.ZIP_DEFLATED)
        with open(os.path.join(OUT, name), "wb") as f:
            f.write(buf.getvalue())
        return buf.getvalue()

    ok = [(f"{WINDOWS}/{n}", d) for n, d in sorted(files.items())]
    good = zip_of("guardado.zip", ok)
    zip_of("reservado.zip", ok + [(f"{WINDOWS}/CON.txt", b"x")])
    zip_of("barra.zip", ok + [(f"{WINDOWS}\\..\\x", b"x")])
    zip_of("fora.zip", ok + [("outra/x", b"x")])
    # O CRC de um arquivo trocado no diretório central (o local não é lido para isso).
    data = bytearray(good)
    cd = data.rfind(b"PK\x01\x02")
    data[cd + 16] ^= 0xFF
    with open(os.path.join(OUT, "crc.zip"), "wb") as f:
        f.write(data)
    # O bit de cifrado ligado.
    data = bytearray(good)
    cd = data.find(b"PK\x01\x02")
    data[cd + 8] |= 1
    with open(os.path.join(OUT, "cifrado.zip"), "wb") as f:
        f.write(data)
    # Cortado antes do fim.
    with open(os.path.join(OUT, "cortado.zip"), "wb") as f:
        f.write(good[: len(good) - 40])


def main():
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT)
    real_tools()
    bad_tars()
    bad_zips()
    for name in sorted(os.listdir(OUT)):
        print(name, os.path.getsize(os.path.join(OUT, name)))


if __name__ == "__main__":
    main()
