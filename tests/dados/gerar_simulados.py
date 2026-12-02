#!/usr/bin/env python3
"""Gera tests/dados/simulados-exemplo.json (a prova inteira: 35 questões do edital de Concórdia,
quatro simulados) e os roteiros do headless. Dados de teste: as 5 questões de exemplo são as de
questoes-exemplo.json; as outras 30 são marcadas como exemplo (gerada por IA, sem pretensão de
conteúdo). Uso, da raiz: python3 -I tests/dados/gerar_simulados.py"""
import json

base = json.load(open("tests/dados/questoes-exemplo.json"))
edital = json.load(open("dados/editais/concordia-2026-analista-gestao-administrativa.json"))
CARGO = "concordia-2026/analista-gestao-administrativa"

def folhas(itens, caminho):
    for it in itens:
        c = caminho + "/" + it["chave"]
        if it.get("itens"):
            yield from folhas(it["itens"], c)
        else:
            yield c, it["nome"]

per_materia = {}
for m in edital["materias"]:
    per_materia[m["chave"]] = (m["nome"], m["questoes"], list(folhas(m["itens"], CARGO + "/" + m["chave"])))

existentes = [q for q in base["questoes"] if q["estado"] == "validada"]
usadas = {}
for q in existentes:
    mat = q["itens"][0].split("/")[2]
    usadas[mat] = usadas.get(mat, 0) + 1

questoes = list(existentes)
ordem = [q["chave"] for q in existentes]
prefixo = {"lingua-portuguesa": "lp", "conhecimentos-gerais": "cg", "raciocinio-logico": "rl", "conhecimentos-especificos": "ce"}
n = 0
for mat, (nome, total, folha) in per_materia.items():
    for k in range(total - usadas.get(mat, 0)):
        n += 1
        chave, nome_item = folha[(k * 3) % len(folha)]
        letra = "ABCDE"[(n * 2) % 5]
        ce = (n % 4 == 0)
        qid = f"{prefixo[mat]}-exemplo-{n:02d}"
        enun = f"Questão de exemplo {n:02d} de {nome}, sobre «{nome_item}». Assinale a alternativa correta." if not ce else \
               f"Questão de exemplo {n:02d} de {nome}: a afirmação sobre «{nome_item}» está de acordo com o edital."
        q = {"chave": qid, "formato": "certo_errado" if ce else "multipla", "enunciado": enun,
             "dificuldade": ["facil", "media", "dificil"][n % 3], "origem": "gerada", "estado": "validada",
             "validacao": "Questão de exemplo para teste de tela; sem conteúdo real.", "validada_em": "2026-11-19",
             "itens": [chave]}
        if ce:
            q["gabarito"] = "certo" if n % 8 else "errado"
            q["explicacao"] = f"Exemplo {n:02d}: o gabarito é {q['gabarito']}; texto de teste."
        else:
            q["gabarito"] = letra
            q["alternativas"] = [{"letra": l, "texto": f"Alternativa {l} da questão de exemplo {n:02d}.",
                                  "explicacao": ("Certa: é a que o gabarito indica." if l == letra else "Errada: não é a que o gabarito indica.")}
                                 for l in "ABCDE"]
            q["explicacao"] = f"Exemplo {n:02d}: a alternativa {letra} é a correta; texto de teste."
        questoes.append(q)
        ordem.append(qid)

# a ordem da prova: pela matéria, na ordem do edital
def mat_of(qid):
    q = next(x for x in questoes if x["chave"] == qid)
    return list(per_materia).index(q["itens"][0].split("/")[2])
ordem.sort(key=mat_of)
assert len(ordem) == 35, len(ordem)

titulos = [("simulado-exemplo-1", "Simulado 1", "2026-11-01"), ("simulado-exemplo-2", "Simulado 2", "2026-11-08"),
           ("simulado-exemplo-3", "Simulado 3", "2026-11-15"), ("simulado-exemplo-4", "Simulado 4", "2026-11-22")]
out = dict(base)
out["lote"] = dict(base["lote"], chave="simulados-exemplo-2026-11-20",
                   nota="Fixture de tela: a prova inteira (35 questões), quatro simulados. As 5 primeiras questões são as de questoes-exemplo.json; as outras são de exemplo.")
out["questoes"] = questoes
del out["baterias"]
out["simulados"] = [{"chave": c, "titulo": t, "prevista_em": d, "duracao_min": 210, "questoes": ordem} for c, t, d in titulos]
json.dump(out, open("tests/dados/simulados-exemplo.json", "w"), ensure_ascii=False, indent=1)

gab = {q["chave"]: q["gabarito"] for q in questoes}
erra = {"A": "B", "B": "C", "C": "D", "D": "E", "E": "A", "certo": "errado", "errado": "certo"}
def respostas(acertos, marcadas=(), brancas=()):
    r = []
    for i, qid in enumerate(ordem):
        g = gab[qid]
        a = g if i < acertos or (i >= acertos and False) else erra[g]
        if i in brancas:
            a = ""
        if i in marcadas and a:
            a += "*"
        r.append(a)
    return ",".join(r)

def espalha(acertos, brancas):
    # acertos por matéria, com taxas diferentes (as matérias ficam distintas no resultado);
    # `acertos` é o total desejado, distribuído do mais forte ao mais fraco
    pesos = {"lingua-portuguesa": 1.0, "conhecimentos-gerais": 0.6, "raciocinio-logico": 0.8, "conhecimentos-especificos": 0.9}
    por = {}
    for qid in ordem:
        mat = next(x for x in questoes if x["chave"] == qid)["itens"][0].split("/")[2]
        por.setdefault(mat, []).append(qid)
    ganhos = {}
    restante = acertos
    mats = list(por)
    soma = sum(pesos[m] * len(por[m]) for m in mats)
    for m in mats:
        ganhos[m] = min(len(por[m]), round(acertos * pesos[m] * len(por[m]) / soma))
    ganhos[mats[-1]] = min(len(por[mats[-1]]), max(0, acertos - sum(ganhos[m] for m in mats[:-1])))
    r = []
    visto = {m: 0 for m in mats}
    for i, qid in enumerate(ordem):
        mat = next(x for x in questoes if x["chave"] == qid)["itens"][0].split("/")[2]
        g = gab[qid]
        a = g if visto[mat] * 7 % len(por[mat]) < ganhos[mat] and (visto[mat] * 7 % len(por[mat])) is not None else erra[g]
        visto[mat] += 1
        if i in brancas:
            a = ""
        r.append(a)
    return ",".join(r)

linhas = ["# Roteiro do headless para as capturas de Simulados (gerado por",
          "# tests/dados/gerar_simulados.py): três sessões entregues de domingo em",
          "# 01, 08 e 15/11; use com --importar do edital e de tests/dados/simulados-exemplo.json e",
          "# --date 2026-11-22 --hora 10:20."]
hist = [("simulado-exemplo-1", "2026-11-01 09:00:00", "2026-11-01 11:48:00", espalha(16, {30, 33})),
        ("simulado-exemplo-2", "2026-11-08 09:00:00", "2026-11-08 12:10:00", espalha(21, {34})),
        ("simulado-exemplo-3", "2026-11-15 09:00:00", "2026-11-15 12:28:00", espalha(26, set()))]
for c, i, e, r in hist:
    linhas.append(f"sim|{c}|{i}|{e}|{r}")
open("tests/dados/roteiro-simulados.txt", "w").write("\n".join(linhas) + "\n")
parcial = ",".join([(gab[q] if k % 3 else erra[gab[q]]) + ("*" if k in (4, 8) else "") for k, q in enumerate(ordem[:11])])
open("tests/dados/roteiro-simulados-prova.txt", "w").write(
    "\n".join(linhas[:4]) .replace("três sessões entregues", "três sessões entregues e o Simulado 4 aberto às 09:00") + "\n"
    + "\n".join(f"sim|{c}|{i}|{e}|{r}" for c, i, e, r in hist) + "\n"
    + f"sim|simulado-exemplo-4|2026-11-22 09:00:00||{parcial}\n")
print("ok", len(questoes), "questões")
