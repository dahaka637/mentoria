#!/usr/bin/env python3
# conferir_defer_loop.py — acha `return`, `goto` e `break` que saem do corpo de um UI_NODE.
#
# UI_NODE é um DEFER_LOOP (base_core.h): o fim do nó (ui_node_end) roda no incremento do laço, que
# `return`, `goto` e `break` pulam. O nó fica aberto, e cada nó em volta fecha o errado: no fim do
# quadro, o ASSERT de ui_end derruba o app (no Cronograma, já aconteceu ao abrir o bloco de um dia
# futuro com uma meta). Um `break` dentro de um laço ou `switch` do próprio corpo é dele, e
# `continue` vai ao incremento (fecha o nó). Uso: conferir_defer_loop.py ARQUIVO.c... (sai com 1 e a
# lista se achar algum).
import re
import sys


def blank(text):
    """O texto sem comentários, strings e caracteres (trocados por espaços, as quebras mantidas)."""
    out = list(text)
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
        elif c in "\"'":
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            j = min(j + 1, n)
        else:
            i += 1
            continue
        for k in range(i, j):
            if out[k] != "\n":
                out[k] = " "
        i = j
    return "".join(out)


def match(text, i, open_c, close_c):
    """O índice do fechamento que casa com a abertura em `i`."""
    depth = 0
    for j in range(i, len(text)):
        if text[j] == open_c:
            depth += 1
        elif text[j] == close_c:
            depth -= 1
            if depth == 0:
                return j
    return len(text) - 1


def statement_end(text, i):
    """O fim do comando que começa em `i`: o bloco `{...}` ou até o `;` no mesmo nível."""
    while i < len(text) and text[i].isspace():
        i += 1
    if i < len(text) and text[i] == "{":
        return match(text, i, "{", "}")
    depth = 0
    for j in range(i, len(text)):
        if text[j] in "([{":
            depth += 1
        elif text[j] in ")]}":
            depth -= 1
        elif text[j] == ";" and depth == 0:
            return j
    return len(text) - 1


def own_loops(body, start):
    """As faixas dos laços e `switch` dentro do corpo (um `break` neles é deles)."""
    ranges = []
    for m in re.finditer(r"\b(for|while|switch|do)\b", body):
        k = start + m.end()
        if m.group(1) != "do":
            while k < len(TEXT) and TEXT[k].isspace():
                k += 1
            if k >= len(TEXT) or TEXT[k] != "(":
                continue
            k = match(TEXT, k, "(", ")") + 1
        ranges.append((start + m.start(), statement_end(TEXT, k)))
    return ranges


problems = []
for path in sys.argv[1:]:
    with open(path, encoding="utf-8") as f:
        TEXT = blank(f.read())
    seen = set()
    for m in re.finditer(r"\bUI_NODE\s*\(", TEXT):
        close = match(TEXT, m.end() - 1, "(", ")")
        begin = close + 1
        end = statement_end(TEXT, begin)
        body = TEXT[begin : end + 1]
        loops = own_loops(body, begin)
        for k in re.finditer(r"\b(return|goto|break)\b", body):
            at = begin + k.start()
            if k.group(1) == "break" and any(a < at <= b for a, b in loops):
                continue
            if at in seen:
                continue
            seen.add(at)
            line = TEXT.count("\n", 0, at) + 1
            problems.append(f"{path}:{line}: `{k.group(1)}` sai do corpo de um UI_NODE")
for p in problems:
    print(p)
sys.exit(1 if problems else 0)
