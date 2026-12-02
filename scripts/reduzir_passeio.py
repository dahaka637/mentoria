#!/usr/bin/env python3
"""reduzir_passeio.py — encolhe o registro de um passeio aleatório que caiu (tests/passeio.c).

Uso: reduzir_passeio.py PASSEIO BANCO_DE_PARTIDA REGISTRO

Tira trechos de ações enquanto a mesma falha continua (delta debugging: metades, depois quartos,
e assim por diante), cada tentativa num processo novo sobre uma cópia nova do banco de partida, e
grava o menor registro em <REGISTRO sem .txt>-minimo.txt. A falha é reconhecida pela primeira linha
que a descreve (o ASSERT, o erro do verificador de memória), sem endereços nem o número do passo.
"""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path


def signature(stderr):
    """A linha que descreve a falha, sem o que muda de uma execução para outra."""
    for line in stderr.splitlines():
        if "ASSERT falhou" in line or "ERROR: AddressSanitizer:" in line or "runtime error:" in line:
            return re.sub(r"0x[0-9a-fA-F]+|==\d+==", "?", line)
        if "[fatal]" in line:
            return line
    return None


def main():
    if len(sys.argv) != 4:
        raise SystemExit("uso: reduzir_passeio.py PASSEIO BANCO_DE_PARTIDA REGISTRO")
    executable = str(Path(sys.argv[1]).resolve())
    base = Path(sys.argv[2]).resolve()
    source = Path(sys.argv[3]).resolve()
    lines = source.read_text(encoding="utf-8").splitlines(keepends=True)
    if not lines or not lines[0].startswith("# passeio 1 "):
        raise SystemExit("o registro não começa com \"# passeio 1 AAAA-MM-DD\"")
    header, actions = lines[0], lines[1:]
    work = source.parent
    candidate = work / (source.stem + "-tentativa.txt")
    database = work / (source.stem + "-tentativa.db")
    output = work / (source.stem + "-minimo.txt")
    env = {**os.environ, "ASAN_OPTIONS": "detect_leaks=0:abort_on_error=1"}

    def run(current):
        candidate.write_text(header + "".join(current), encoding="utf-8")
        for suffix in ("", "-wal", "-shm"):
            Path(str(database) + suffix).unlink(missing_ok=True)
        shutil.copyfile(base, database)
        try:
            result = subprocess.run([executable, "repetir", str(database), str(candidate)],
                                    capture_output=True, text=True, timeout=600, env=env)
        except subprocess.TimeoutExpired:
            return None
        return signature(result.stderr) if result.returncode != 0 else None

    expected = run(actions)
    if expected is None:
        raise SystemExit("o registro não reproduz uma falha reconhecida: nada a reduzir")
    print(f"a falha: {expected}", flush=True)
    chunks = 2
    while len(actions) >= 2:
        size = (len(actions) + chunks - 1) // chunks
        reduced = False
        for start in range(0, len(actions), size):
            trial = actions[:start] + actions[start + size:]
            if trial and run(trial) == expected:
                actions = trial
                output.write_text(header + "".join(actions), encoding="utf-8")
                print(f"{len(actions)} ações", flush=True)
                chunks = max(2, chunks - 1)
                reduced = True
                break
        if not reduced:
            if chunks >= len(actions):
                break
            chunks = min(len(actions), chunks * 2)
    output.write_text(header + "".join(actions), encoding="utf-8")
    for path in (candidate, database):
        for suffix in ("", "-wal", "-shm"):
            Path(str(path) + suffix).unlink(missing_ok=True)
    print(f"o mínimo: {len(actions)} ações em {output}")


if __name__ == "__main__":
    main()
