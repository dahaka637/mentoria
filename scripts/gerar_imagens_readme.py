#!/usr/bin/env python3
"""gerar_imagens_readme.py — as imagens do README: a marca, os títulos das seções e o fluxo de
trabalho, nos dois temas do app (escuro e claro; o README escolhe pelo tema de quem lê).

Usa o que o app usa: as fontes de assets/fonts (Inter, Literata e os ícones), o logo de
assets/icon e a paleta de src/app/app_theme.c (docs/design-visual.md, "Os papéis das cores"). Tudo
é desenhado em 2x e publicado com a largura pela metade no README, para ficar nítido em telas de
alta densidade. Os mesmos bytes a cada execução.

As capturas das telas vêm do ./build.sh shots (os dados de teste de tests/dados, com o edital real
de Concórdia): rode-o antes; as que faltarem ficam como estão.

Uso (da raiz do repositório; precisa do Pillow):
    ./build.sh shots && python3 scripts/gerar_imagens_readme.py
"""
import shutil
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

RAIZ = Path(__file__).resolve().parent.parent
FONTES = RAIZ / "assets" / "fonts"
SAIDA = RAIZ / "docs" / "readme"
E = 2  # a escala: pixels por ponto do desenho

TEMAS = {
    "escuro": {
        "bg": "#0B1216", "card": "#172025", "border": "#222D33", "divider": "#202B31",
        "text": "#F2F6F7", "muted": "#A7B1B6", "faint": "#859299", "info": "#A2C8B9",
        "accent": "#6DE58C", "band": (255, 255, 255, 8),
    },
    "claro": {
        "bg": "#F4F6F8", "card": "#FFFFFF", "border": "#E0E3E8", "divider": "#E5E8EC",
        "text": "#171B22", "muted": "#4A505A", "faint": "#61676E", "info": "#43665A",
        "accent": "#027634", "band": (23, 27, 34, 9),
    },
}


def fonte(nome, tamanho):
    return ImageFont.truetype(str(FONTES / nome), round(tamanho * E))


def inter(tamanho, peso="Regular"):
    return fonte(f"Inter-{peso}.ttf", tamanho)


def literata(tamanho):
    return fonte("Literata36pt-SemiBold.ttf", tamanho)


ICONES = {}
for linha in (FONTES / "ConcurseiroIcones-codigos.txt").read_text(encoding="utf-8").splitlines():
    if linha and not linha.startswith("#"):
        nome, codigo = linha.split("\t")
        ICONES[nome] = chr(int(codigo[2:], 16))


def icone(nome):
    return ICONES[nome]


def rgba(cor, alfa=255):
    if isinstance(cor, tuple):
        return cor
    cor = cor.lstrip("#")
    return (int(cor[0:2], 16), int(cor[2:4], 16), int(cor[4:6], 16), alfa)


def misturar(cor, fundo, t):
    """`cor` a `t` (0 a 1) sobre `fundo`, opaca."""
    a, b = rgba(cor), rgba(fundo)
    return tuple(round(a[i] * t + b[i] * (1 - t)) for i in range(3)) + (255,)


def quebrar(texto, f, largura):
    """As linhas de `texto` que cabem em `largura` (em pontos), quebrando entre as palavras."""
    linhas, atual = [], ""
    for palavra in texto.split():
        tentativa = f"{atual} {palavra}".strip()
        if atual and f.getlength(tentativa) > largura * E:
            linhas.append(atual)
            atual = palavra
        else:
            atual = tentativa
    if atual:
        linhas.append(atual)
    return linhas


class Tela:
    """Uma imagem em pontos (o desenho multiplica por E)."""

    def __init__(self, largura, altura, fundo=(0, 0, 0, 0)):
        self.img = Image.new("RGBA", (round(largura * E), round(altura * E)), fundo)
        self.d = ImageDraw.Draw(self.img)

    def ret(self, x, y, w, h, raio, cor=None, borda=None, espessura=1):
        """Um retângulo arredondado, composto por cima do que já está desenhado (as cores
        translúcidas somam, não substituem)."""
        camada = Image.new("RGBA", self.img.size, (0, 0, 0, 0))
        ImageDraw.Draw(camada).rounded_rectangle(
            [x * E, y * E, (x + w) * E - 1, (y + h) * E - 1], radius=raio * E,
            fill=rgba(cor) if cor else None, outline=rgba(borda) if borda else None,
            width=round(espessura * E))
        self.img.alpha_composite(camada)

    def linha(self, pontos, cor, espessura=1.5):
        self.d.line([(px * E, py * E) for px, py in pontos], fill=rgba(cor),
                    width=round(espessura * E), joint="curve")

    def seta(self, x, y, direcao, cor, tam=5):
        """A ponta de uma seta em (x, y), apontando para `direcao` ("baixo", "direita"...)."""
        dx, dy = {"baixo": (0, 1), "cima": (0, -1), "direita": (1, 0), "esquerda": (-1, 0)}[direcao]
        px, py = -dy, dx
        pontos = [(x, y), (x - dx * tam * 1.6 + px * tam, y - dy * tam * 1.6 + py * tam),
                  (x - dx * tam * 1.6 - px * tam, y - dy * tam * 1.6 - py * tam)]
        self.d.polygon([(a * E, b * E) for a, b in pontos], fill=rgba(cor))

    def texto(self, x, y, s, f, cor, ancora="ls"):
        self.d.text((x * E, y * E), s, font=f, fill=rgba(cor), anchor=ancora)

    def largura(self, s, f):
        return f.getlength(s) / E

    def colar(self, img, x, y):
        self.img.alpha_composite(img, (round(x * E), round(y * E)))

    def salvar(self, nome):
        SAIDA.mkdir(parents=True, exist_ok=True)
        self.img.save(SAIDA / nome, optimize=True)


def ladrilho(t, tela, x, y, tam, nome_icone, estilo="Solid"):
    """O ladrilho do cabeçalho das páginas do app: o muted a 14% com a borda a 32%, e o ícone."""
    tela.ret(x, y, tam, tam, tam * 0.25, cor=rgba(t["muted"], 36), borda=rgba(t["muted"], 82))
    f = fonte(f"ConcurseiroIcones-{estilo}.ttf", tam * 0.40)
    tela.texto(x + tam / 2, y + tam / 2, icone(nome_icone), f, t["text"], ancora="mm")


def logo(tamanho):
    img = Image.open(RAIZ / "assets" / "icon" / "mentoria.png").convert("RGBA")
    return img.resize((round(tamanho * E), round(tamanho * E)), Image.LANCZOS)


# ---- A marca ----------------------------------------------------------------------------------
def marca(tema):
    t = TEMAS[tema]
    w, h = 880, 132
    tela = Tela(w, h)
    f_nome = inter(54, "SemiBold")
    f_sub = inter(17)
    sub = "Estudo para concursos dirigido por agentes de IA"
    nome_l = tela.largura("Mentor", f_nome)
    ia_l = tela.largura("IA", f_nome)
    tam = 104
    bloco = tam + 26 + max(nome_l + ia_l, tela.largura(sub, f_sub))
    x = (w - bloco) / 2
    tela.colar(logo(tam), x, 14)
    base = 14 + tam / 2 + 54 * 0.7275 / 2 - 8
    tela.texto(x + tam + 26, base, "Mentor", f_nome, t["text"])
    tela.texto(x + tam + 26 + nome_l, base, "IA", f_nome, t["accent"])
    tela.texto(x + tam + 26, base + 30, sub, f_sub, t["muted"])
    tela.salvar(f"marca-{tema}.png")


# ---- Os títulos das seções ---------------------------------------------------------------------
TITULOS = [
    ("proposta", "graduation-cap", "O que é"),
    ("arquitetura", "cubes", "Por dentro"),
    ("fluxo", "route", "Como funciona"),
    ("telas", "layer-group", "O que o app tem"),
    ("instalar", "download", "Instalar"),
    ("compilar", "screwdriver-wrench", "Compilar"),
    ("documentacao", "book-open", "Documentação"),
    ("licenca", "scale-balanced", "Licença"),
]


def titulo(tema, slug, nome_icone, texto):
    """O título de uma seção: o ladrilho e o texto, recortados no conteúdo (vai dentro de um <h2>,
    que desenha a divisória embaixo)."""
    t = TEMAS[tema]
    f = inter(26, "SemiBold")
    h = 48
    w = 60 + f.getlength(texto) / E + 4
    tela = Tela(w, h)
    ladrilho(t, tela, 0, 2, 44, nome_icone)
    tela.texto(60, 2 + 22 + 26 * 0.7275 / 2, texto, f, t["text"])
    tela.salvar(f"titulo-{slug}-{tema}.png")


# ---- Os módulos ---------------------------------------------------------------------------------
# Na ordem do menu do app, com o ícone e o estilo dele; o assistente, que não é uma tela, por último.
MODULOS = [
    ("calendar-days", "Regular", "Cronograma",
     "Os dias de cada etapa em blocos, com tópicos, materiais, questões, discursivas e simulados. "
     "O bloco conclui sozinho quando tudo foi feito."),
    ("file-lines", "Regular", "Edital",
     "Matérias, assuntos e tópicos, com o que já foi estudado, as questões respondidas e o acerto "
     "de cada um."),
    ("pen-to-square", "Regular", "Notas",
     "Notas de revisão escritas pelo agente, com fórmulas, tabelas, gráficos, desenhos e "
     "cartões de memória; cada revisão sua fica registrada."),
    ("rectangle-list", "Regular", "Questões",
     "Baterias com a explicação de cada alternativa, com marca-texto e lápis; discursivas numa "
     "folha pautada, corrigidas com apontamentos no texto."),
    ("folder-open", "Regular", "Materiais",
     "Vídeos, PDFs, textos de lei e as apostilas que o agente escreve, ligados aos tópicos, com a "
     "duração e o que você já estudou."),
    ("clipboard", "Regular", "Simulados",
     "A prova inteira com relógio, o gabarito e o resultado por matéria."),
    ("chart-line", "Solid", "Evolução",
     "As etapas com os dias de cada uma, o tempo de estudo, o acerto por matéria e por semana e "
     "o relatório do agente."),
    ("wand-magic-sparkles", "Solid", "Assistente",
     "O chat com o agente no canto do app: pedidos, dúvidas e a preparação do dia sem sair da tela."),
]


def modulos(tema):
    t = TEMAS[tema]
    w, gap = 880, 16
    card_w = (w - gap) / 2
    f_nome = inter(17, "SemiBold")
    f_txt = inter(14)
    linhas = [quebrar(txt, f_txt, card_w - 72 - 20) for *_x, txt in MODULOS]
    alt_linha = max(24 + 20 + 20 * len(ln) + 18 for ln in linhas)
    h = alt_linha * (len(MODULOS) // 2) + gap * (len(MODULOS) // 2 - 1)
    tela = Tela(w, h)
    for i, (nome_icone, estilo, nome, _txt) in enumerate(MODULOS):
        x = (i % 2) * (card_w + gap)
        y = (i // 2) * (alt_linha + gap)
        tela.ret(x, y, card_w, alt_linha, 12, cor=t["card"], borda=t["border"])
        ladrilho(t, tela, x + 18, y + 18, 40, nome_icone, estilo)
        tela.texto(x + 72, y + 24 + 17 * 0.7275, nome, f_nome, t["text"])
        for k, ln in enumerate(linhas[i]):
            tela.texto(x + 72, y + 24 + 17 * 0.7275 + 26 + 20 * k, ln, f_txt, t["muted"])
    tela.salvar(f"modulos-{tema}.png")


# ---- As camadas --------------------------------------------------------------------------------
def camadas(tema):
    """Os dois programas sobre as duas bibliotecas, e o que vem do sistema embaixo."""
    t = TEMAS[tema]
    w, gap = 880, 12
    mono = fonte("JetBrainsMono-Regular.ttf", 15)
    f_txt = inter(13.5)
    f_chip = inter(12.5, "Medium")
    col_a = (w - gap) * 0.58  # o app e a biblioteca da interface
    col_b = w - gap - col_a  # a ferramenta dos agentes
    alto_prog, alto_lib, alto_sis = 64, 80, 40
    y1 = 0
    y2 = y1 + alto_prog + gap
    y3 = y2 + alto_lib + gap
    y4 = y3 + alto_lib + gap
    h = y4 + alto_sis
    tela = Tela(w, h)

    def caixa(x, y, cw, ch, nome, txt, cor):
        tela.ret(x, y, cw, ch, 12, cor=cor, borda=t["border"])
        tela.texto(x + 18, y + 26, nome, mono, t["text"])
        tela.texto(x + 18, y + 48, txt, f_txt, t["muted"])

    def chips(x, y, itens):
        for item in itens:
            cw = tela.largura(item, f_chip) + 20
            tela.ret(x, y, cw, 24, 12, cor=t["bg"], borda=t["border"])
            tela.texto(x + cw / 2, y + 12, item, f_chip, t["muted"], ancora="mm")
            x += cw + 8

    caixa(0, y1, col_a, alto_prog, "mentoria", "o app: a janela, as telas, o chat com o agente",
          t["card"])
    # A ferramenta dos agentes desce até a biblioteca de dados: não usa a da interface.
    agente_h = alto_prog + gap + alto_lib
    tela.ret(col_a + gap, y1, col_b, agente_h, 12, cor=t["card"], borda=t["border"])
    tela.texto(col_a + gap + 18, y1 + 26, "mentoria-agente", mono, t["text"])
    for k, ln in enumerate(quebrar("a ferramenta pela qual o agente lê e grava, na linha de comando "
                                   "ou como servidor MCP; sem janela nem fontes", f_txt, col_b - 36)):
        tela.texto(col_a + gap + 18, y1 + 48 + 20 * k, ln, f_txt, t["muted"])
    lib = misturar(t["muted"], t["card"], 0.07)
    tela.ret(0, y2, col_a, alto_lib, 12, cor=lib, borda=t["border"])
    tela.texto(18, y2 + 26, "libmentoria-interface", mono, t["text"])
    chips(18, y2 + 42, ["app", "ui", "render", "font", "raster", "math"])
    tela.ret(0, y3, w, alto_lib, 12, cor=lib, borda=t["border"])
    tela.texto(18, y3 + 26, "libmentoria-dados", mono, t["text"])
    chips(18, y3 + 42, ["db", "import", "markdown", "png", "jpeg", "base", "SQLite embutido"])
    tela.ret(0, y4, w, alto_sis, 12, cor=rgba(t["muted"], 0), borda=t["border"])
    tela.texto(w / 2, y4 + alto_sis / 2,
               "do sistema: SDL3 (janela e eventos), libcurl ou WinHTTP (rede, só quando usada) e libc",
               f_txt, t["faint"], ancora="mm")
    tela.salvar(f"camadas-{tema}.png")


# ---- O fluxo -----------------------------------------------------------------------------------
# Quem faz cada passo (o lado: "voce" à esquerda, "agente" à direita), o título e o texto; e o que
# passa pelo app até o passo seguinte, quando muda de lado.
PASSOS = [
    ("voce", "Conecta o agente",
     "Copia as instruções em Configurações e cola no Claude Code, no Codex ou no Gemini CLI.", None),
    ("voce", "Envia o edital",
     "O PDF oficial, os dias em que estuda e o tempo que tem.", "PDF e rotina"),
    ("agente", "Analisa o edital",
     "Extrai matérias, assuntos e tópicos com os pesos da prova e divide o tempo em etapas.",
     None),
    ("agente", "Monta cada etapa",
     "Distribui os tópicos da etapa pela sua rotina e pelo método; a seguinte, quando ela acabar.",
     "Etapas e cronograma"),
    ("voce", "Pede o dia",
     "Abre no Cronograma o pedido de preparação, confere e envia ao agente.", "Pedido do dia"),
    ("agente", "Prepara o dia",
     "Busca materiais e escreve notas, questões, discursivas e simulados para os blocos.",
     "Conteúdo do dia"),
    ("voce", "Estuda",
     "Assiste, lê, responde, escreve as discursivas e faz os simulados no app.",
     "Respostas e progresso"),
    ("agente", "Corrige e ajusta",
     "Corrige as discursivas, analisa os resultados e ajusta as revisões e o cronograma.", None),
]
FASES = {0: "Configuração inicial", 1: "Para cada edital", 4: "A cada dia de estudo"}


def fluxo(tema):
    t = TEMAS[tema]
    w = 880
    m = 28  # a margem do painel
    banda = 140  # a faixa do app no meio
    col = (w - 2 * m - banda) / 2  # a largura de cada coluna
    x_voce, x_agente = m, w - m - col
    card_w = col - 18
    f_tit = inter(17, "SemiBold")
    f_txt = inter(15)
    f_num = inter(13, "SemiBold")
    f_lado = inter(16, "SemiBold")
    f_fase = literata(19)
    f_rot = inter(12.5, "Medium")

    linhas = [quebrar(txt, f_txt, card_w - 52 - 18) for _, _, txt, _ in PASSOS]
    alturas = [62 + 21 * (len(ln) - 1) + 24 for ln in linhas]
    # As posições. No mesmo lado, o passo seguinte desce o cartão inteiro. Do outro lado, a linha
    # sai do meio do cartão (o mais alto possível) e desce no cartão seguinte: ela passa abaixo do
    # último cartão daquele lado, e os cartões de lados diferentes se sobrepõem na altura.
    fundo = {"voce": 0.0, "agente": 0.0}
    ys, meios, fases_y = [], {}, {}
    minimo = 112.0
    for i, (lado, *_resto) in enumerate(PASSOS):
        if i in FASES:
            fases_y[i] = max(minimo, max(fundo.values()) + 40) if i > 0 else minimo
            minimo = fases_y[i] + 30
        if i == 0:
            y = minimo
        elif PASSOS[i - 1][0] == lado:
            y = max(minimo, fundo[lado] + 34)
        else:
            anterior = ys[i - 1]
            meio = max(anterior + 34, fundo[lado] + 18)
            meio = min(meio, anterior + alturas[i - 1] - 18)
            meios[i - 1] = meio
            y = max(minimo, meio + 30)
        ys.append(y)
        fundo[lado] = y + alturas[i]
        minimo = y
    h = max(fundo.values()) + 78

    tela = Tela(w, h)
    tela.ret(0, 0, w, h, 18, cor=t["bg"], borda=t["border"])
    # A faixa do app, por onde tudo passa.
    bx = m + col
    tela.ret(bx + 10, 20, banda - 20, h - 40, 14, cor=t["band"])
    tela.colar(logo(30), bx + banda / 2 - 15, 34)
    f_marca = inter(14, "SemiBold")
    nome_l, ia_l = tela.largura("Mentor", f_marca), tela.largura("IA", f_marca)
    nx = bx + banda / 2 - (nome_l + ia_l) / 2
    tela.texto(nx, 84, "Mentor", f_marca, t["text"])
    tela.texto(nx + nome_l, 84, "IA", f_marca, t["accent"])
    # Os lados.
    for x0, nome_icone, nome in ((x_voce, "user", "Você"), (x_agente, "robot", "Agente de IA")):
        ladrilho(t, tela, x0, 40, 34, nome_icone)
        tela.texto(x0 + 46, 40 + 17 + 14 * 0.7275 / 2, nome, f_lado, t["text"])
    for i, fy in fases_y.items():
        tela.texto(x_voce, fy + 6, FASES[i], f_fase, t["text"])
        tela.ret(x_voce, fy + 16, w - 2 * m, 1, 0, cor=t["divider"])

    def x_de(lado):
        return x_voce if lado == "voce" else x_agente + 18

    # As setas antes dos cartões (os cartões cobrem as pontas que entram neles).
    seta_cor = t["faint"]
    for i in range(len(PASSOS) - 1):
        lado, _, _, rotulo = PASSOS[i]
        prox = PASSOS[i + 1][0]
        x0, y0 = x_de(lado), ys[i]
        x1, y1 = x_de(prox), ys[i + 1]
        card_h = alturas[i]
        if lado == prox:
            cx = x0 + card_w / 2
            tela.linha([(cx, y0 + card_h), (cx, y1 - 2)], seta_cor)
            tela.seta(cx, y1 - 1, "baixo", seta_cor)
            continue
        # Do lado de dentro do cartão, atravessa a faixa e desce no próximo, perto da faixa.
        meio = meios[i]
        if lado == "voce":
            sx, ex = x0 + card_w, x1 + 36
        else:
            sx, ex = x0, x1 + card_w - 36
        tela.linha([(sx, meio), (ex, meio), (ex, y1 - 2)], seta_cor)
        tela.seta(ex, y1 - 1, "baixo", seta_cor)
        if rotulo:
            rl = tela.largura(rotulo, f_rot)
            rx = bx + banda / 2 - rl / 2
            tela.ret(rx - 8, meio - 11, rl + 16, 22, 11, cor=t["bg"], borda=t["border"])
            tela.texto(bx + banda / 2, meio, rotulo, f_rot, t["info"], ancora="mm")
    # O ciclo: do último passo de volta ao "Pede o dia", por baixo e pela margem da esquerda.
    i_volta = 4
    ultimo = len(PASSOS) - 1
    x0, y0 = x_de(PASSOS[ultimo][0]), ys[ultimo]
    fundo_y = y0 + alturas[ultimo] + 30
    alvo_y = ys[i_volta] + alturas[i_volta] / 2
    margem_x = m - 14
    tela.linha([(x0 + card_w / 2, y0 + alturas[ultimo]), (x0 + card_w / 2, fundo_y), (margem_x, fundo_y),
                (margem_x, alvo_y), (x_voce - 2, alvo_y)], t["info"])
    tela.seta(x_voce - 1, alvo_y, "direita", t["info"])
    rotulo = "Plano ajustado para o próximo dia"
    rl = tela.largura(rotulo, f_rot)
    rx = bx + banda / 2 - rl / 2
    tela.ret(rx - 8, fundo_y - 11, rl + 16, 22, 11, cor=t["bg"], borda=t["border"])
    tela.texto(bx + banda / 2, fundo_y, rotulo, f_rot, t["info"], ancora="mm")

    # Os cartões.
    for i, (lado, tit, txt, _) in enumerate(PASSOS):
        x0, y0 = x_de(lado), ys[i]
        tela.ret(x0, y0, card_w, alturas[i], 12, cor=t["card"], borda=t["border"])
        # O número no círculo, e o título na mesma linha.
        cx, cy = x0 + 28, y0 + 28
        tela.d.ellipse([(cx - 13) * E, (cy - 13) * E, (cx + 13) * E, (cy + 13) * E],
                       fill=rgba(misturar(t["muted"], t["card"], 0.16)))
        tela.texto(cx, cy, str(i + 1), f_num, t["text"], ancora="mm")
        tela.texto(x0 + 52, cy + 17 * 0.7275 / 2, tit, f_tit, t["text"])
        for k, ln in enumerate(linhas[i]):
            tela.texto(x0 + 52, y0 + 62 + k * 21, ln, f_txt, t["muted"])
    tela.salvar(f"fluxo-{tema}.png")


# As capturas do README: o nome em docs/readme/telas e o da captura em out/shots (com o recorte,
# quando a captura é a página inteira).
TELAS = {
    "cronograma": "cronograma-escrita",
    "edital": "lingua-portuguesa",
    "nota": "notas-rl-regra-de-tres-porcentagem",
    "questao": "questoes-correcao",
    "evolucao": "evolucao-exemplo",
    "simulado": "simulados-resultado",
    "discursiva": ("questoes-discursiva-corrigida", (0, 0, 1920, 1700)),
}
# Duas capturas do README não saem do ./build.sh shots e são feitas à mão com o mentoria-headless
# (EDITAL=dados/editais/concordia-2026-analista-gestao-administrativa.json, --theme escuro e claro):
#  - evolucao-graficos: a Evolução rolada uma página, com os gráficos de baixo:
#    --importar "$EDITAL" --screen evolucao --evolucao-exemplo --tecla pgdn
#  - materiais: Conhecimentos Específicos aberta, sem --rede (sem as miniaturas e os canais do
#    YouTube) e com as descrições de tests/dados/materiais-exemplo.json sem nomes de canais e de
#    professores, dois materiais estudados por um --roteiro com "estudar|ce-cf-art-37|…" e
#    "estudar|ce-principios-video|…": --importar "$EDITAL" --screen materiais --importar
#    MATERIAIS.json --roteiro ROTEIRO.txt --date 2026-11-19 --hora 15:00
#    --abrir concordia-2026/analista-gestao-administrativa/conhecimentos-especificos


def capturas():
    shots = RAIZ / "out" / "shots"
    destino = SAIDA / "telas"
    destino.mkdir(parents=True, exist_ok=True)
    for nome, captura in TELAS.items():
        captura, recorte = captura if isinstance(captura, tuple) else (captura, None)
        for tema in TEMAS:
            origem = shots / f"{captura}-{tema}.png"
            if not origem.is_file():
                continue
            if recorte:
                Image.open(origem).crop(recorte).save(destino / f"{nome}-{tema}.png", optimize=True)
            else:
                shutil.copyfile(origem, destino / f"{nome}-{tema}.png")


def main():
    capturas()
    for tema in TEMAS:
        marca(tema)
        for slug, nome_icone, texto in TITULOS:
            titulo(tema, slug, nome_icone, texto)
        fluxo(tema)
        modulos(tema)
        camadas(tema)
    print(f"imagens em {SAIDA.relative_to(RAIZ)}")


if __name__ == "__main__":
    main()
