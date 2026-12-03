#!/usr/bin/env python3
"""gerar_imagens_material.py — as imagens dos tipos de material (PDF, Legislação e Outro), que o
app mostra na prévia de um material sem miniatura (src/app/app_mat_row.c): desenhos próprios do
MentorIA, feitos só com formas geométricas, na paleta do app (docs/design-visual.md, "Os papéis
das cores"; sem o verde, que é só do feito). Uma imagem serve aos dois temas.

Desenha em 4x e reduz para 512 × 512 (LANCZOS); os mesmos bytes a cada execução. Grava em
assets/images/material-{pdf,legislacao,outro}.png e, para conferir nos dois temas e a 64 px, a
folha out/imagens-material/folha.png.

Uso (da raiz do repositório; precisa do Pillow):
    python3 scripts/gerar_imagens_material.py
"""

from math import dist
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


ESCALA = 4
TAMANHO = 512
RAIZ = Path(__file__).resolve().parent.parent
SAIDA = RAIZ / "assets" / "images"
FOLHA = RAIZ / "out" / "imagens-material" / "folha.png"
TINTA = "#0B1216"
BORDA = "#62707A"
PAPEL = "#DBDEE3"
CORAL = "#F2876B"
AMBAR = "#F5C04A"


def tela():
    return Image.new("RGBA", (TAMANHO * ESCALA,) * 2)


def caixa(d, xy, cor, raio=0, borda=None, largura=0):
    d.rounded_rectangle(
        tuple(round(v * ESCALA) for v in xy),
        radius=round(raio * ESCALA), fill=cor, outline=borda,
        width=round(largura * ESCALA),
    )


def linha(d, pontos, cor, largura):
    xy = [(round(x * ESCALA), round(y * ESCALA)) for x, y in pontos]
    espessura = round(largura * ESCALA)
    d.line(xy, fill=cor, width=espessura, joint="curve")
    r = espessura / 2
    for x, y in (xy[0], xy[-1]):
        d.ellipse((round(x-r), round(y-r), round(x+r), round(y+r)), fill=cor)


def poligono(d, pontos, cor, raio=0, borda=None, largura=0):
    # Curvas quadráticas arredondam também os cantos das dobras e do marcador.
    curva = []
    for i, p in enumerate(pontos):
        anterior, proximo = pontos[i-1], pontos[(i+1) % len(pontos)]
        a, b = dist(p, anterior), dist(p, proximo)
        recuo = min(raio, a / 2, b / 2)
        inicio = tuple(p[j] + (anterior[j]-p[j]) * recuo/a for j in (0, 1))
        fim = tuple(p[j] + (proximo[j]-p[j]) * recuo/b for j in (0, 1))
        for passo in range(13):
            t = passo / 12
            curva.append(tuple(round(((1-t)**2 * inicio[j] +
                                      2*(1-t)*t*p[j] + t*t*fim[j]) * ESCALA)
                               for j in (0, 1)))
    d.polygon(curva, fill=cor)
    if borda:
        d.line(curva + [curva[0]], fill=borda,
               width=round(largura * ESCALA), joint="curve")


def pdf():
    im = tela()
    d = ImageDraw.Draw(im)
    poligono(d, [(92, 30), (310, 30), (426, 146), (426, 478), (92, 478)],
             PAPEL, 26, BORDA, 5)
    poligono(d, [(310, 34), (422, 146), (310, 146)], "#A7B1B6", 14)
    linha(d, [(312, 55), (312, 143), (400, 143)], BORDA, 5)
    caixa(d, (126, 90, 204, 103), "#43665A", 6)
    linha(d, [(126, 186), (298, 186)], BORDA, 10)
    linha(d, [(126, 219), (352, 219)], "#859299", 10)
    caixa(d, (28, 254, 452, 394), CORAL, 26, "#A8452E", 4)

    # PDF é geometria preenchida; os vazios das letras usam a cor da etiqueta.
    caixa(d, (83, 280, 165, 337), TINTA, 25)
    caixa(d, (83, 280, 100, 367), TINTA, 8)
    caixa(d, (100, 296, 148, 321), CORAL, 10)
    caixa(d, (193, 280, 278, 367), TINTA, 30)
    caixa(d, (193, 280, 224, 367), TINTA, 7)
    caixa(d, (210, 297, 261, 350), CORAL, 15)
    caixa(d, (210, 297, 231, 350), CORAL)
    caixa(d, (306, 280, 323, 367), TINTA, 8)
    caixa(d, (306, 280, 383, 297), TINTA, 8)
    caixa(d, (306, 316, 369, 333), TINTA, 8)

    linha(d, [(126, 433), (244, 433)], "#859299", 9)
    return im


def legislacao():
    im = tela()
    d = ImageDraw.Draw(im)
    caixa(d, (60, 378, 454, 482), "#2B363C", 28, BORDA, 5)
    caixa(d, (91, 385, 444, 466), PAPEL, 20, BORDA, 4)
    linha(d, [(119, 436), (427, 436)], "#A7B1B6", 4)
    linha(d, [(119, 450), (427, 450)], "#A7B1B6", 4)
    caixa(d, (60, 30, 129, 482), "#2B363C", 27, BORDA, 5)
    caixa(d, (87, 30, 454, 416), "#3B474E", 26, "#859299", 5)
    linha(d, [(120, 58), (120, 386)], "#B48CF2", 9)
    linha(d, [(277, 118), (277, 307)], AMBAR, 13)
    linha(d, [(176, 174), (277, 143), (378, 174)], AMBAR, 12)

    for centro in (190, 364):
        linha(d, [(centro-31, 239), (centro, 171), (centro+31, 239)], AMBAR, 8)
        d.chord(tuple(v * ESCALA for v in
                      (centro-42, 207, centro+42, 269)), 0, 180, fill=AMBAR)
        linha(d, [(centro-39, 239), (centro+39, 239)], AMBAR, 7)

    caixa(d, (263, 132, 291, 160), AMBAR, 14)
    poligono(d, [(256, 299), (298, 299), (315, 322), (239, 322)], AMBAR, 5)
    caixa(d, (231, 316, 323, 330), AMBAR, 7)
    linha(d, [(225, 365), (330, 365)], "#A7B1B6", 9)
    poligono(d, [(343, 414), (385, 414), (385, 487), (364, 473), (343, 487)],
             CORAL, 4)
    return im


def outro():
    im = tela()
    for xy, angulo, papel, borda in (
        ((92, 68, 358, 430), 14, "#859299", "#3B474E"),
        ((130, 52, 400, 452), 6, "#C3C8CE", BORDA),
        ((168, 56, 450, 468), -5, PAPEL, BORDA),
    ):
        folha = tela()
        d = ImageDraw.Draw(folha)
        caixa(d, xy, papel, 22, borda, 5)
        if angulo == -5:
            caixa(d, (198, 92, 271, 109), "#43665A", 8)
            linha(d, [(199, 139), (353, 139)], BORDA, 10)
            caixa(d, (197, 189, 207, 367), "#A2C8B9", 5)
            for y, fim in ((199, 416), (240, 416), (281, 416), (322, 416),
                           (363, 344)):
                linha(d, [(232, y), (fim, y)], BORDA, 11)
        folha = folha.rotate(angulo, resample=Image.Resampling.BICUBIC)
        im.alpha_composite(folha)
    return im


def folha_comparativa(icones):
    faixa = 704
    im = Image.new("RGBA", (1664, faixa * 2))
    d = ImageDraw.Draw(im)
    # A fonte incorporada ao Pillow só identifica as amostras, nunca os ícones.
    fonte = ImageFont.load_default(size=20)
    for indice, (fundo, tinta, titulo) in enumerate((
        ("#172025", "#DBDEE3", "ESCURO  #172025"),
        ("#FFFFFF", "#3B474E", "CLARO  #FFFFFF"),
    )):
        topo = indice * faixa
        d.rectangle((0, topo, im.width, topo + faixa - 1), fill=fundo)
        d.text((32, topo+16), titulo + "  |  512 px / 64 px", font=fonte, fill=tinta)
        for coluna, (nome, icone) in enumerate(icones.items()):
            x = 32 + coluna * 544
            im.alpha_composite(icone, (x, topo+48))
            d.text((x+148, topo+572), nome, font=fonte, fill=tinta)
            miniatura = icone.resize((64, 64), Image.Resampling.LANCZOS)
            im.alpha_composite(miniatura, (x+224, topo+608))
    return im


def main():
    icones = {}
    for nome, desenhar in (("material-pdf", pdf),
                           ("material-legislacao", legislacao),
                           ("material-outro", outro)):
        im = desenhar().resize((TAMANHO, TAMANHO), Image.Resampling.LANCZOS)
        assert im.mode == "RGBA" and im.size == (512, 512)
        assert im.getchannel("A").getextrema() == (0, 255)
        x0, y0, x1, y1 = im.getbbox()
        assert 0 < x0 < 100 and 0 < y0 < 100 and 412 < x1 < 512 and 412 < y1 < 512
        im.save(SAIDA / f"{nome}.png", compress_level=9)
        icones[nome] = im
    FOLHA.parent.mkdir(parents=True, exist_ok=True)
    folha_comparativa(icones).save(FOLHA, compress_level=9)
    print(f"imagens em {SAIDA.relative_to(RAIZ)}; a folha em {FOLHA.relative_to(RAIZ)}")


if __name__ == "__main__":
    main()
