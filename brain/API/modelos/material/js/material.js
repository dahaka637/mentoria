// material.js — o que o modelo faz sozinho no material, na hora de imprimir (README.md, ao lado):
// a estrutura da apostila (as partes, os capítulos e a numeração dos títulos), o cabeçalho corrido
// com o capítulo, o sumário e o roteiro de cada capítulo, a numeração das figuras, das tabelas e
// das questões, o gabarito comentado, as notas, o glossário, o índice remissivo, os gráficos a
// partir de uma tabela e o tempo de leitura. Roda antes da paginação (não sabe em que página algo
// cai) e só mexe no próprio documento: nada de rede, nada de navegar. A ferramenta o põe no
// material com a permissão só para ele: um script escrito no material não roda.
"use strict";

(function () {
    const SVG = "http://www.w3.org/2000/svg";
    // As cores dos gráficos vêm do tema (temas/claro.css ou temas/escuro.css), lidas na figura de
    // cada um (um style="--grafico-1: ..." nela vale só para ela): as séries (--grafico-1 a 8: o
    // sálvia, um cinza neutro e as cores das matérias; o verde só para o certo), o texto, as linhas
    // e o papel. Os valores daqui são os do claro, para uma variável que falte.
    const CLARO = {
        paleta: ["#43665A", "#7A838C", "#2468B8", "#96477C", "#00808A", "#6D4BC2", "#B4502F",
            "#9A6500"],
        linha: "#E5E8EC", borda: "#CACED4", texto: "#171B22", suave: "#4A505A", fraco: "#61676E",
        papel: "#FFFFFF",
    };
    let PALETA = CLARO.paleta;
    let LINHA = CLARO.linha;
    let BORDA = CLARO.borda;
    let TEXTO = CLARO.texto;
    let SUAVE = CLARO.suave;
    let FRACO = CLARO.fraco;
    let PAPEL = CLARO.papel;

    function usarCores(figura) {
        const css = getComputedStyle(figura);
        const ler = function (nome, padrao) { return css.getPropertyValue(nome).trim() || padrao; };
        PALETA = CLARO.paleta.map(function (padrao, i) { return ler("--grafico-" + (i + 1), padrao); });
        LINHA = ler("--linha", CLARO.linha);
        BORDA = ler("--borda", CLARO.borda);
        TEXTO = ler("--texto", CLARO.texto);
        SUAVE = ler("--suave", CLARO.suave);
        FRACO = ler("--fraco", CLARO.fraco);
        PAPEL = ler("--papel", CLARO.papel);
    }

    function cada(seletor, fazer) {
        document.querySelectorAll(seletor).forEach(function (no, i) {
            try {
                fazer(no, i);
            } catch (erro) {
                // Um bloco com problema não derruba os outros: ele fica como foi escrito.
                no.setAttribute("data-erro", String(erro && erro.message || erro));
            }
        });
    }

    function svg(nome, atributos, texto) {
        const no = document.createElementNS(SVG, nome);
        for (const chave in atributos || {}) {
            no.setAttribute(chave, String(atributos[chave]));
        }
        if (texto !== undefined) {
            no.textContent = texto;
        }
        return no;
    }

    function html(nome, classe, texto) {
        const no = document.createElement(nome);
        if (classe) {
            no.className = classe;
        }
        if (texto !== undefined) {
            no.textContent = texto;
        }
        return no;
    }

    function titulo(bloco, padrao) {
        if (!bloco.querySelector(":scope > .titulo")) {
            bloco.insertBefore(html("p", "titulo", bloco.getAttribute("data-titulo") || padrao),
                bloco.firstChild);
        }
    }

    // ---- A estrutura: as partes, os capítulos e a numeração dos títulos ---------------------
    //
    // Uma apostila tem capítulos, <section class="capitulo"> com o título num <h2> e as seções em
    // <h3>, e pode ter partes: <section class="parte"> com o título num <h1> abre uma parte (os
    // capítulos seguintes são dela, até a próxima). Sem capítulos, os <h2> do texto são as seções
    // e os <h3>, as partes delas. Cada título ganha o número em data-numero ("Parte II", "3",
    // "3.1") e um id; com <body class="numerado">, o número entra também no texto dele (<span
    // class="num-titulo">), e daí no sumário, no cabeçalho e nos marcadores do PDF. Os títulos de
    // dentro de um bloco (uma coluna, uma chamada) e o da capa ficam de fora.

    const BLOCOS = ".capa, nav, aside, figure, table, .colunas, .tres-colunas, .texto-em-colunas, " +
        ".versus, .cartoes-info, .chamada, .questao, .gabarito, .cartoes-recortaveis, .definicao, " +
        ".mnemonico, .exemplo-resolvido, .resumo, .objetivos";

    function ancora(texto, usadas) {
        let base = texto.normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase()
            .replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "") || "secao";
        let nome = base;
        for (let n = 2; usadas.has(nome); n++) {
            nome = base + "-" + n;
        }
        usadas.add(nome);
        return nome;
    }

    function romano(n) {
        const valores = [[10, "X"], [9, "IX"], [5, "V"], [4, "IV"], [1, "I"]];
        let texto = "";
        for (const [valor, letra] of valores) {
            for (; n >= valor; n -= valor) {
                texto += letra;
            }
        }
        return texto;
    }

    const numerado = function () { return document.body.classList.contains("numerado"); };

    // O texto de um título sem o número que a estrutura pôs nele.
    function textoSemNumero(h) {
        return Array.from(h.childNodes).filter(function (no) {
            return !(no.classList && no.classList.contains("num-titulo"));
        }).map(function (no) { return no.textContent; }).join("").trim();
    }

    // O número do capítulo em que `no` está ("3"), ou vazio fora de um capítulo.
    function capituloDe(no) {
        const capitulo = no.closest("section.capitulo");
        const h = capitulo ? capitulo.querySelector("h2[data-numero]") : null;
        return h ? h.getAttribute("data-numero") : "";
    }

    function estrutura() {
        const usadas = new Set();
        document.querySelectorAll("[id]").forEach(function (no) { usadas.add(no.id); });
        let parte = 0;
        let capitulo = 0;
        let secao = 0;
        cada("h1, h2, h3", function (h) {
            if (h.closest(BLOCOS) !== null || (h.tagName === "H1" && !h.closest("section.parte"))) {
                return;
            }
            let numero;
            if (h.tagName === "H1") {
                parte++;
                numero = "Parte " + romano(parte);
            } else if (h.tagName === "H2") {
                capitulo++;
                secao = 0;
                numero = String(capitulo);
            } else {
                secao++;
                numero = capitulo > 0 ? capitulo + "." + secao : String(secao);
            }
            h.setAttribute("data-numero", numero);
            if (!h.id) {
                h.id = ancora(textoSemNumero(h), usadas);
            }
            // O número entra no texto, na linha do título (ele vai assim para os marcadores do
            // PDF); o "Parte II" da parte é um rótulo em cima, que o CSS tira de data-numero.
            if (numerado() && h.tagName !== "H1") {
                h.insertBefore(html("span", "num-titulo", numero + " "), h.firstChild);
            }
        });
    }

    // Um item de sumário ou de roteiro: o link para o título, com o número (se o material é
    // numerado) e o texto.
    function itemDe(h, classe) {
        const item = html("li", classe);
        const link = html("a");
        link.setAttribute("href", "#" + h.id);
        if (numerado()) {
            link.appendChild(html("span", "num", h.getAttribute("data-numero")));
        }
        link.appendChild(html("span", "texto", textoSemNumero(h)));
        item.appendChild(link);
        return item;
    }

    // ---- O sumário: <nav class="sumario"></nav> ---------------------------------------------
    // As partes, os capítulos (ou as seções, sem capítulos) e, com data-niveis="3", as seções de
    // cada capítulo. Ele pode ocupar várias páginas; numa apostila, cada capítulo tem também o
    // roteiro dele (<nav class="roteiro"></nav>, logo depois do título).

    function sumario() {
        cada("nav.sumario", function (nav) {
            const comSecoes = nav.getAttribute("data-niveis") === "3";
            titulo(nav, "Sumário");
            const raiz = html("ol");
            let grupo = raiz;
            let capitulo = null;
            document.querySelectorAll("h1[data-numero], h2[data-numero], h3[data-numero]")
                .forEach(function (h) {
                    if (h.tagName === "H1") {
                        const item = itemDe(h, "parte");
                        raiz.appendChild(item);
                        grupo = html("ol");
                        item.appendChild(grupo);
                        capitulo = null;
                    } else if (h.tagName === "H2") {
                        capitulo = itemDe(h, "capitulo");
                        grupo.appendChild(capitulo);
                    } else if (comSecoes || capitulo === null) {
                        const item = itemDe(h, "secao");
                        let lista = grupo;
                        if (capitulo !== null) {
                            lista = capitulo.querySelector(":scope > ol");
                            if (!lista) {
                                lista = html("ol");
                                capitulo.appendChild(lista);
                            }
                        }
                        lista.appendChild(item);
                    }
                });
            nav.appendChild(raiz);
        });
    }

    // O roteiro: num capítulo, as seções dele; na abertura de uma parte, os capítulos dela (os
    // que vêm depois, até a parte seguinte).
    function roteiros() {
        cada("nav.roteiro", function (nav) {
            const parte = nav.closest("section.parte");
            const capitulo = nav.closest("section.capitulo");
            const lista = html("ol");
            if (parte !== null) {
                titulo(nav, "Nesta parte");
                for (let s = parte.nextElementSibling; s !== null && !s.matches("section.parte");
                    s = s.nextElementSibling) {
                    const h = s.matches("section.capitulo") ? s.querySelector("h2[data-numero]") : null;
                    if (h !== null) {
                        lista.appendChild(itemDe(h, "capitulo"));
                    }
                }
            } else if (capitulo !== null) {
                titulo(nav, "Neste capítulo");
                capitulo.querySelectorAll("h3[data-numero]").forEach(function (h) {
                    lista.appendChild(itemDe(h, "secao"));
                });
            }
            nav.appendChild(lista);
        });
    }

    // ---- O cabeçalho corrido: a matéria (e a parte) à esquerda, o capítulo à direita --------
    // Cada capítulo vira uma página nomeada (page: capitulo-3), com as caixas de margem dele: as
    // páginas do capítulo inteiro levam o título dele, sem saber quais são. O título curto pode
    // vir em data-cabecalho na <section>. A parte ganha uma página só dela, sem cabeçalho; a página
    // deitada (.paisagem) dentro de um capítulo leva o cabeçalho dele.

    function textoCss(texto) {
        return "\"" + texto.replace(/\\/g, "\\\\").replace(/"/g, "\\\"").replace(/[\n\r\f]+/g, " ") +
            "\"";
    }

    function cabecalhos() {
        const materia = document.querySelector(".capa .materia");
        const nomeMateria = materia ? materia.textContent.trim() : "";
        const regras = [];
        if (nomeMateria) {
            // Depois da regra geral, a primeira página e a da parte de novo sem cabeçalho: nas
            // caixas de margem, o Chromium dá a vez à regra que vem por último, mesmo sobre a de
            // uma página nomeada ou da primeira.
            regras.push("@page { @top-left { content: " + textoCss(nomeMateria) + "; } }");
            regras.push("@page :first { @top-left { content: none; } }");
            regras.push("@page parte { @top-left { content: none; } }");
        }
        let parte = "";
        document.querySelectorAll("section.parte, section.capitulo").forEach(function (secao, i) {
            const h = secao.querySelector(secao.classList.contains("parte") ? "h1" : "h2");
            if (secao.classList.contains("parte")) {
                parte = h && h.getAttribute("data-numero") ? h.getAttribute("data-numero") : "";
                secao.style.page = "parte";
                return;
            }
            const nome = "capitulo-" + (i + 1);
            const numero = h && numerado() ? h.getAttribute("data-numero") + " · " : "";
            const titulo = secao.getAttribute("data-cabecalho") || (h ? textoSemNumero(h) : "");
            const esquerda = [nomeMateria || "MentorIA", parte].filter(Boolean).join(" · ");
            const caixas = "@top-left { content: " + textoCss(esquerda) + "; } " +
                "@top-right { content: " + textoCss(numero + titulo) + "; }";
            secao.style.page = nome;
            regras.push("@page " + nome + " { " + caixas + " }");
            secao.querySelectorAll(".paisagem").forEach(function (deitada) {
                deitada.style.page = nome + "-paisagem";
            });
            regras.push("@page " + nome + "-paisagem { size: A4 landscape; margin: 16mm 18mm; " +
                caixas + " }");
        });
        if (regras.length > 0) {
            const estilo = html("style");
            estilo.textContent = regras.join("\n");
            document.head.appendChild(estilo);
        }
    }

    // ---- As legendas: "Figura 3.2." e "Tabela 3.1." -------------------------------------------
    // Num capítulo, o número dele e a ordem no capítulo; fora, a ordem no material. A tabela de um
    // gráfico e as com .sem-numero ficam sem número.

    function legendas() {
        const contagem = new Map();
        cada("figcaption, caption", function (legenda) {
            const bloco = legenda.closest(legenda.tagName === "CAPTION" ? "table" : "figure");
            if (bloco === null || bloco.classList.contains("sem-numero") ||
                (legenda.tagName === "CAPTION" && bloco.closest("figure.grafico") !== null)) {
                return;
            }
            const tipo = legenda.tagName === "CAPTION" ? "Tabela" : "Figura";
            const capitulo = capituloDe(bloco);
            const chave = tipo + "|" + capitulo;
            const n = (contagem.get(chave) || 0) + 1;
            contagem.set(chave, n);
            legenda.insertBefore(html("span", "rotulo-legenda",
                tipo + " " + (capitulo ? capitulo + "." : "") + n + ". "), legenda.firstChild);
        });
    }

    // ---- Os gráficos: <figure class="grafico" data-tipo="colunas"> com uma <table> ----------
    //
    // A tabela: a primeira linha tem os nomes das séries (a primeira célula é o rótulo das
    // categorias); cada linha de baixo, a categoria e um valor por série. Opções: data-tipo
    // (colunas, barras, linhas, pizza, rosca), data-unidade ("%", " dias"), data-prefixo ("R$ "),
    // data-casas, data-max, data-destaque (a categoria em destaque, 1 = a primeira; numa série só),
    // data-altura, data-tabela="mostrar" (a tabela fica embaixo do gráfico).

    function numero(texto) {
        let t = String(texto).trim().replace(/[^\d,.\-]/g, "");
        if (t.indexOf(",") >= 0 || /^-?\d{1,3}(\.\d{3})+$/.test(t)) {
            t = t.replace(/\./g, "").replace(",", ".");
        }
        const v = parseFloat(t);
        return isFinite(v) ? v : 0;
    }

    function lerTabela(tabela) {
        const linhas = Array.from(tabela.querySelectorAll("tr"));
        if (linhas.length < 2) {
            throw new Error("a tabela do gráfico precisa do cabeçalho e de uma linha de dados");
        }
        const cabecalho = Array.from(linhas[0].children).map(function (c) {
            return c.textContent.trim();
        });
        const series = cabecalho.slice(1).map(function (nome) { return {nome: nome, valores: []}; });
        const categorias = [];
        linhas.slice(1).forEach(function (tr) {
            const celulas = Array.from(tr.children);
            if (celulas.length < 2) {
                return;
            }
            categorias.push(celulas[0].textContent.trim());
            series.forEach(function (serie, i) {
                serie.valores.push(numero(celulas[i + 1] ? celulas[i + 1].textContent : "0"));
            });
        });
        if (series.length === 0 || categorias.length === 0) {
            throw new Error("a tabela do gráfico não tem séries ou categorias");
        }
        return {categorias: categorias, series: series};
    }

    function formatador(figura) {
        const prefixo = figura.getAttribute("data-prefixo") || "";
        const unidade = figura.getAttribute("data-unidade") || "";
        const casas = figura.hasAttribute("data-casas")
            ? Math.max(0, Math.min(4, parseInt(figura.getAttribute("data-casas"), 10) || 0))
            : null;
        return function (v) {
            const opcoes = casas === null ? {maximumFractionDigits: 2}
                : {minimumFractionDigits: casas, maximumFractionDigits: casas};
            return prefixo + v.toLocaleString("pt-BR", opcoes) + unidade;
        };
    }

    // O topo do eixo: o máximo arredondado para cima em 1, 2, 2,5 ou 5 vezes uma potência de 10.
    function topo(maximo) {
        if (maximo <= 0) {
            return 1;
        }
        const potencia = Math.pow(10, Math.floor(Math.log10(maximo)));
        const passos = [1, 2, 2.5, 5, 10];
        for (const p of passos) {
            if (p * potencia >= maximo) {
                return p * potencia;
            }
        }
        return 10 * potencia;
    }

    // A largura do desenho, em px do papel: 640 na largura toda da página e proporcional numa
    // coluna (o script roda no leiaute da tela, que tem as proporções do papel), para o texto do
    // gráfico sair no mesmo tamanho em qualquer largura.
    function larguraDe(figura) {
        const pagina = document.body.clientWidth;
        const propria = figura.clientWidth;
        if (!pagina || !propria) {
            return 640;
        }
        return Math.max(220, Math.min(640, Math.round(640 * propria / pagina)));
    }

    function cortar(texto, largura, tamanho) {
        const caberia = Math.max(3, Math.floor(largura / (tamanho * 0.56)));
        return texto.length <= caberia ? texto : texto.slice(0, caberia - 1) + "…";
    }

    function legenda(grafico, series, x, y) {
        let px = x;
        series.forEach(function (serie, i) {
            grafico.appendChild(svg("rect", {x: px, y: y - 8, width: 9, height: 9, rx: 2,
                fill: PALETA[i % PALETA.length]}));
            const t = svg("text", {x: px + 13, y: y, "font-size": 10.5, fill: SUAVE}, serie.nome);
            grafico.appendChild(t);
            px += 13 + serie.nome.length * 5.9 + 16;
        });
    }

    function colunas(figura, dados, f) {
        const W = larguraDe(figura);
        const H = parseInt(figura.getAttribute("data-altura"), 10) || 280;
        const multi = dados.series.length > 1;
        const m = {esquerda: 46, direita: 8, cima: multi ? 30 : 14, baixo: 34};
        const largura = W - m.esquerda - m.direita;
        const altura = H - m.cima - m.baixo;
        const maior = Math.max.apply(null, dados.series.flatMap(function (s) { return s.valores; }));
        const max = numero(figura.getAttribute("data-max") || "") || topo(maior);
        const g = svg("svg", {viewBox: "0 0 " + W + " " + H, width: "100%", role: "img"});
        g.style.fontFamily = "Inter, sans-serif";
        if (multi) {
            legenda(g, dados.series, m.esquerda, 14);
        }
        for (let i = 0; i <= 4; i++) {
            const v = max * i / 4;
            const y = m.cima + altura - altura * i / 4;
            g.appendChild(svg("line", {x1: m.esquerda, x2: W - m.direita, y1: y, y2: y,
                stroke: i === 0 ? BORDA : LINHA, "stroke-width": i === 0 ? 1.2 : 0.8}));
            g.appendChild(svg("text", {x: m.esquerda - 6, y: y + 3.5, "font-size": 9.5,
                "text-anchor": "end", fill: FRACO}, f(v)));
        }
        const n = dados.categorias.length;
        const grupo = largura / n;
        const barra = Math.min(56, grupo * 0.68 / dados.series.length);
        const destaque = parseInt(figura.getAttribute("data-destaque"), 10) || 0;
        dados.categorias.forEach(function (categoria, c) {
            const x0 = m.esquerda + grupo * c + (grupo - barra * dados.series.length) / 2;
            dados.series.forEach(function (serie, s) {
                const v = serie.valores[c];
                const h = Math.max(0, Math.min(1, v / max)) * altura;
                const x = x0 + barra * s;
                const y = m.cima + altura - h;
                const apagada = !multi && destaque > 0 && destaque !== c + 1;
                g.appendChild(svg("path", {
                    d: "M" + x + " " + (m.cima + altura) + "V" + (y + 3) + "Q" + x + " " + y + " " +
                        (x + 3) + " " + y + "H" + (x + barra - 3) + "Q" + (x + barra) + " " + y +
                        " " + (x + barra) + " " + (y + 3) + "V" + (m.cima + altura) + "Z",
                    fill: PALETA[s % PALETA.length],
                    "fill-opacity": apagada ? 0.4 : 1,
                }));
                g.appendChild(svg("text", {x: x + barra / 2, y: y - 4, "font-size": 9.5,
                    "text-anchor": "middle", fill: apagada ? FRACO : TEXTO,
                    "font-weight": apagada ? 400 : 600}, f(v)));
            });
            g.appendChild(svg("text", {x: m.esquerda + grupo * c + grupo / 2, y: H - 14,
                "font-size": 10, "text-anchor": "middle", fill: SUAVE},
            cortar(categoria, grupo - 4, 10)));
        });
        return g;
    }

    function barras(figura, dados, f) {
        const W = larguraDe(figura);
        const multi = dados.series.length > 1;
        const linhaH = multi ? 16 * dados.series.length + 14 : 28;
        const cima = multi ? 26 : 6;
        const H = cima + linhaH * dados.categorias.length + 6;
        // A coluna dos rótulos cresce com o maior deles (até 45% da largura), para não cortá-lo.
        const maiorRotulo = Math.max.apply(null, dados.categorias.map(function (c) { return c.length; }));
        const rotulo = Math.round(Math.max(80, Math.min(W * 0.45, maiorRotulo * 10.5 * 0.56 + 20)));
        const maior = Math.max.apply(null, dados.series.flatMap(function (s) { return s.valores; }));
        const max = numero(figura.getAttribute("data-max") || "") || topo(maior);
        const largura = W - rotulo - 70;
        const g = svg("svg", {viewBox: "0 0 " + W + " " + H, width: "100%", role: "img"});
        g.style.fontFamily = "Inter, sans-serif";
        if (multi) {
            legenda(g, dados.series, rotulo, 14);
        }
        const destaque = parseInt(figura.getAttribute("data-destaque"), 10) || 0;
        dados.categorias.forEach(function (categoria, c) {
            const y0 = cima + linhaH * c;
            g.appendChild(svg("text", {x: rotulo - 10, y: y0 + linhaH / 2 + 3.5, "font-size": 10.5,
                "text-anchor": "end", fill: TEXTO}, cortar(categoria, rotulo - 14, 10.5)));
            dados.series.forEach(function (serie, s) {
                const v = serie.valores[c];
                const w = Math.max(0, Math.min(1, v / max)) * largura;
                const altura = multi ? 12 : 14;
                const y = multi ? y0 + 7 + s * 16 : y0 + (linhaH - altura) / 2;
                const apagada = !multi && destaque > 0 && destaque !== c + 1;
                g.appendChild(svg("rect", {x: rotulo, y: y, width: Math.max(w, 1.5), height: altura,
                    rx: 3, fill: PALETA[s % PALETA.length], "fill-opacity": apagada ? 0.4 : 1}));
                g.appendChild(svg("text", {x: rotulo + w + 6, y: y + altura / 2 + 3.5,
                    "font-size": 9.5, fill: apagada ? FRACO : TEXTO,
                    "font-weight": apagada ? 400 : 600}, f(v)));
            });
            g.appendChild(svg("line", {x1: rotulo, x2: rotulo, y1: y0 + 2, y2: y0 + linhaH - 2,
                stroke: BORDA, "stroke-width": 1}));
        });
        return g;
    }

    function linhas(figura, dados, f) {
        const W = larguraDe(figura);
        const H = parseInt(figura.getAttribute("data-altura"), 10) || 260;
        const multi = dados.series.length > 1;
        const m = {esquerda: 46, direita: 22, cima: multi ? 32 : 18, baixo: 34};
        const largura = W - m.esquerda - m.direita;
        const altura = H - m.cima - m.baixo;
        const maior = Math.max.apply(null, dados.series.flatMap(function (s) { return s.valores; }));
        const max = numero(figura.getAttribute("data-max") || "") || topo(maior);
        const g = svg("svg", {viewBox: "0 0 " + W + " " + H, width: "100%", role: "img"});
        g.style.fontFamily = "Inter, sans-serif";
        if (multi) {
            legenda(g, dados.series, m.esquerda, 14);
        }
        for (let i = 0; i <= 4; i++) {
            const y = m.cima + altura - altura * i / 4;
            g.appendChild(svg("line", {x1: m.esquerda, x2: W - m.direita, y1: y, y2: y,
                stroke: i === 0 ? BORDA : LINHA, "stroke-width": i === 0 ? 1.2 : 0.8}));
            g.appendChild(svg("text", {x: m.esquerda - 6, y: y + 3.5, "font-size": 9.5,
                "text-anchor": "end", fill: FRACO}, f(max * i / 4)));
        }
        // Os pontos ficam a meio passo dos eixos, como as colunas: o rótulo do primeiro não bate
        // no eixo, e o do último não sai da figura.
        const n = dados.categorias.length;
        const passo = largura / n;
        const xDe = function (c) { return m.esquerda + passo * (c + 0.5); };
        dados.categorias.forEach(function (categoria, c) {
            g.appendChild(svg("text", {x: xDe(c), y: H - 14, "font-size": 10,
                "text-anchor": "middle", fill: SUAVE}, cortar(categoria, passo - 6, 10)));
        });
        dados.series.forEach(function (serie, s) {
            const cor = PALETA[s % PALETA.length];
            const pontos = serie.valores.map(function (v, c) {
                return [xDe(c), m.cima + altura - Math.max(0, Math.min(1, v / max)) * altura];
            });
            g.appendChild(svg("polyline", {points: pontos.map(function (p) { return p.join(","); })
                .join(" "), fill: "none", stroke: cor, "stroke-width": 2.4,
            "stroke-linejoin": "round", "stroke-linecap": "round"}));
            pontos.forEach(function (p, c) {
                g.appendChild(svg("circle", {cx: p[0], cy: p[1], r: 3.6, fill: PAPEL,
                    stroke: cor, "stroke-width": 2}));
                if (!multi || dados.series.length <= 2) {
                    g.appendChild(svg("text", {x: p[0], y: p[1] - 8, "font-size": 9.5,
                        "text-anchor": "middle", fill: TEXTO, "font-weight": 600},
                    f(serie.valores[c])));
                }
            });
        });
        return g;
    }

    function pizza(figura, dados, f, rosca) {
        const W = larguraDe(figura);
        const alto = parseInt(figura.getAttribute("data-altura"), 10) || 230;
        const serie = dados.series[0];
        const total = serie.valores.reduce(function (a, b) { return a + Math.max(0, b); }, 0) || 1;
        const n = serie.valores.length;
        const LINHA_LEGENDA = 22;
        // A legenda ao lado do círculo (centrados juntos) se sobram 170 px; senão, embaixo dele.
        let r = Math.max(40, Math.min(alto / 2 - 12, 104, W / 2 - 12));
        const lado = W - (2 * r + 36) >= 170;
        const legendaL = lado ? Math.min(300, W - 2 * r - 36) : Math.min(300, W - 16);
        const H = lado ? Math.max(2 * r + 24, n * LINHA_LEGENDA + 16) : 2 * r + 30 + n * LINHA_LEGENDA;
        const x0 = lado ? (W - (2 * r + 36 + legendaL)) / 2 : (W - legendaL) / 2;
        const cx = lado ? x0 + r : W / 2;
        const cy = lado ? H / 2 : r + 12;
        const lx = lado ? x0 + 2 * r + 36 : x0;
        const ly = lado ? cy - (n * LINHA_LEGENDA) / 2 + 15 : 2 * r + 24 + 15;
        const g = svg("svg", {viewBox: "0 0 " + W + " " + H, width: "100%", role: "img"});
        g.style.fontFamily = "Inter, sans-serif";
        let angulo = -Math.PI / 2;
        serie.valores.forEach(function (v, i) {
            const fatia = Math.max(0, v) / total * Math.PI * 2;
            const cor = PALETA[i % PALETA.length];
            if (fatia >= Math.PI * 2 - 1e-6) {
                g.appendChild(svg("circle", {cx: cx, cy: cy, r: r, fill: cor}));
            } else if (fatia > 0) {
                const a1 = angulo + fatia;
                const grande = fatia > Math.PI ? 1 : 0;
                const p0 = [cx + r * Math.cos(angulo), cy + r * Math.sin(angulo)];
                const p1 = [cx + r * Math.cos(a1), cy + r * Math.sin(a1)];
                g.appendChild(svg("path", {d: "M" + cx + " " + cy + "L" + p0.join(" ") + "A" + r +
                    " " + r + " 0 " + grande + " 1 " + p1.join(" ") + "Z", fill: cor,
                stroke: PAPEL, "stroke-width": 2}));
            }
            angulo += fatia;
            const y = ly + i * LINHA_LEGENDA;
            const valor = f(v) + " · " + Math.round(Math.max(0, v) / total * 100) + "%";
            g.appendChild(svg("rect", {x: lx, y: y - 9, width: 10, height: 10, rx: 2, fill: cor}));
            g.appendChild(svg("text", {x: lx + 17, y: y, "font-size": 11, fill: TEXTO},
                cortar(dados.categorias[i], legendaL - 17 - valor.length * 6.2 - 10, 11)));
            g.appendChild(svg("text", {x: lx + legendaL, y: y, "font-size": 11, "text-anchor": "end",
                fill: SUAVE}, valor));
        });
        if (rosca) {
            g.appendChild(svg("circle", {cx: cx, cy: cy, r: r * 0.58, fill: PAPEL}));
            const rotulo = figura.getAttribute("data-centro");
            if (rotulo !== null) {
                g.appendChild(svg("text", {x: cx, y: cy + 2, "font-size": Math.max(14, r * 0.24),
                    "font-weight": 600, "text-anchor": "middle", fill: TEXTO}, rotulo || f(total)));
                g.appendChild(svg("text", {x: cx, y: cy + 18, "font-size": 9.5,
                    "text-anchor": "middle", fill: FRACO}, figura.getAttribute("data-centro-rotulo")
                    || "total"));
            }
        }
        return g;
    }

    function graficos() {
        cada("figure.grafico", function (figura) {
            const tabela = figura.querySelector("table");
            if (!tabela) {
                throw new Error("o gráfico precisa de uma <table> com os dados");
            }
            const dados = lerTabela(tabela);
            const f = formatador(figura);
            usarCores(figura);
            const tipo = figura.getAttribute("data-tipo") || "colunas";
            const desenho = tipo === "barras" ? barras(figura, dados, f)
                : tipo === "linhas" ? linhas(figura, dados, f)
                    : tipo === "pizza" ? pizza(figura, dados, f, false)
                        : tipo === "rosca" ? pizza(figura, dados, f, true)
                            : colunas(figura, dados, f);
            desenho.setAttribute("aria-label", tabela.querySelector("caption")
                ? tabela.querySelector("caption").textContent : "Gráfico");
            figura.insertBefore(desenho, figura.firstChild);
            if (figura.getAttribute("data-tabela") !== "mostrar") {
                tabela.style.display = "none";
            } else {
                tabela.classList.add("compacta");
                tabela.style.marginTop = "3mm";
                tabela.querySelectorAll("tr").forEach(function (tr) {
                    Array.from(tr.children).slice(1).forEach(function (c) { c.classList.add("num"); });
                });
            }
        });
    }

    // ---- As questões: "Questão 3.01" e a banca numa linha acima do enunciado ---------------
    // Num capítulo, o número dele e a ordem no capítulo; fora, a ordem no material. A <span
    // class="banca"> do enunciado sobe para essa linha, e a questão ganha um id (o gabarito liga a
    // ela).

    function questoes() {
        const contagem = new Map();
        cada(".questao", function (q) {
            const capitulo = capituloDe(q);
            const n = (contagem.get(capitulo) || 0) + 1;
            contagem.set(capitulo, n);
            const numero = capitulo ? capitulo + "." + String(n).padStart(2, "0") : String(n);
            q.setAttribute("data-numero", numero);
            if (!q.id) {
                q.id = "questao-" + numero.replace(/\./g, "-");
            }
            const linha = html("p", "questao-meta");
            linha.appendChild(html("b", "", "Questão " + numero));
            const banca = q.querySelector(".banca");
            if (banca !== null) {
                linha.appendChild(document.createTextNode(" · "));
                linha.appendChild(banca);
            }
            q.insertBefore(linha, q.firstChild);
        });
    }

    // ---- O gabarito comentado: <section class="gabarito" data-automatico></section> --------
    //
    // Cada .questao com data-gabarito ("C", "Certo") e, se quiser, um <div class="comentario">.
    // Num capítulo, o gabarito tem as questões dele; fora, as do material. Cada resposta liga de
    // volta à questão. data-formato="grade": as respostas numa grade, e embaixo só as comentadas.

    function gabarito() {
        cada("section.gabarito[data-automatico]", function (secao) {
            titulo(secao, "Gabarito comentado");
            const capitulo = secao.closest("section.capitulo");
            const todas = Array.from((capitulo || document).querySelectorAll(".questao"));
            const grade = secao.getAttribute("data-formato") === "grade";
            const ligacao = function (q) {
                const link = html("a", "questao-link", "Questão " + q.getAttribute("data-numero"));
                link.setAttribute("href", "#" + q.id);
                return link;
            };
            if (grade) {
                const letras = html("ol", "grade");
                todas.forEach(function (q) {
                    const item = html("li");
                    const link = html("a", "", q.getAttribute("data-numero"));
                    link.setAttribute("href", "#" + q.id);
                    item.appendChild(link);
                    item.appendChild(html("b", "", q.getAttribute("data-gabarito") || "—"));
                    letras.appendChild(item);
                });
                secao.appendChild(letras);
            }
            const lista = html("ol", "respostas");
            todas.forEach(function (q) {
                const comentario = q.querySelector(":scope > .comentario");
                if (grade && !comentario) {
                    return;
                }
                const item = html("li");
                item.appendChild(ligacao(q));
                item.appendChild(html("span", "resposta", q.getAttribute("data-gabarito") || "—"));
                if (comentario) {
                    while (comentario.firstChild) {
                        item.appendChild(comentario.firstChild);
                    }
                    comentario.remove();
                }
                lista.appendChild(item);
            });
            if (lista.children.length > 0) {
                secao.appendChild(lista);
            }
        });
    }

    // ---- O glossário: <section class="glossario" data-automatico></section> -----------------
    // Os termos são os <dfn title="o que é"> do texto, em ordem alfabética.

    function glossario() {
        cada("section.glossario[data-automatico]", function (secao) {
            titulo(secao, "Glossário");
            const termos = new Map();
            document.querySelectorAll("dfn[title]").forEach(function (d) {
                const termo = d.textContent.trim();
                if (termo && !termos.has(termo.toLowerCase())) {
                    termos.set(termo.toLowerCase(), {termo: termo, definicao: d.getAttribute("title")});
                }
            });
            const lista = html("dl");
            Array.from(termos.values()).sort(function (a, b) {
                return a.termo.localeCompare(b.termo, "pt-BR");
            }).forEach(function (t) {
                lista.appendChild(html("dt", "", t.termo));
                lista.appendChild(html("dd", "", t.definicao));
            });
            secao.appendChild(lista);
        });
    }

    // ---- As notas: <span class="nota">o texto da nota</span> vira o número ------------------
    // As notas de um capítulo vão para o fim dele (ou para a <section class="notas"> que estiver
    // nele), numeradas a partir de 1; as de fora dos capítulos, para a <section class="notas"> de
    // fora (ou para o fim do material). O número no texto liga à nota.

    function notas() {
        const grupos = new Map();
        document.querySelectorAll("span.nota").forEach(function (nota) {
            const dono = nota.closest("section.capitulo") || document.body;
            if (!grupos.has(dono)) {
                grupos.set(dono, []);
            }
            grupos.get(dono).push(nota);
        });
        grupos.forEach(function (lista, dono) {
            const fora = dono === document.body;
            let secao = fora ? document.querySelector("section.notas:not(section.capitulo *)")
                : dono.querySelector("section.notas");
            if (secao === null) {
                secao = html("section", "notas");
                dono.appendChild(secao);
            }
            titulo(secao, "Notas");
            const prefixo = fora ? "nota-" : "nota-" + (capituloDe(lista[0]) || "c") + "-";
            const ol = html("ol");
            lista.forEach(function (nota, i) {
                const item = html("li");
                item.id = prefixo + (i + 1);
                while (nota.firstChild) {
                    item.appendChild(nota.firstChild);
                }
                ol.appendChild(item);
                const numero = html("sup", "nota-numero");
                const link = html("a", "", String(i + 1));
                link.setAttribute("href", "#" + item.id);
                numero.appendChild(link);
                nota.replaceWith(numero);
            });
            secao.appendChild(ol);
        });
    }

    // ---- O índice remissivo: <section class="indice" data-automatico></section> -------------
    // Os termos marcados no texto com data-indice (<span data-indice>efeito suspensivo</span>, ou
    // data-indice="o termo como entra no índice"), em ordem alfabética, cada um com as seções em
    // que aparece, com links (o número da seção num material numerado; o título, se não).

    function indice() {
        cada("section.indice[data-automatico]", function (secao) {
            titulo(secao, "Índice remissivo");
            const termos = new Map();
            let atual = null;
            document.querySelectorAll("h2[data-numero], h3[data-numero], [data-indice]")
                .forEach(function (no) {
                    if (no.matches("h2[data-numero], h3[data-numero]")) {
                        atual = no;
                    }
                    if (!no.hasAttribute("data-indice") || atual === null) {
                        return;
                    }
                    const termo = (no.getAttribute("data-indice") || no.textContent).trim();
                    const chave = termo.toLocaleLowerCase("pt-BR");
                    if (!termos.has(chave)) {
                        termos.set(chave, {termo: termo, lugares: new Map()});
                    }
                    termos.get(chave).lugares.set(atual.id, atual);
                });
            const lista = html("ul");
            Array.from(termos.values()).sort(function (a, b) {
                return a.termo.localeCompare(b.termo, "pt-BR");
            }).forEach(function (t) {
                const item = html("li");
                item.appendChild(html("span", "termo", t.termo));
                Array.from(t.lugares.values()).forEach(function (h, i) {
                    item.appendChild(document.createTextNode(i > 0 ? "; " : " "));
                    const link = html("a", "", numerado() ? h.getAttribute("data-numero")
                        : textoSemNumero(h));
                    link.setAttribute("href", "#" + h.id);
                    item.appendChild(link);
                });
                lista.appendChild(item);
            });
            secao.appendChild(lista);
        });
    }

    // ---- O tempo de leitura: <span data-tempo-de-leitura></span> ("~12 min de leitura") ------

    function tempoDeLeitura() {
        const palavras = (document.body.innerText || "").split(/\s+/).filter(function (p) {
            return /[\p{L}\p{N}]/u.test(p);
        }).length;
        const minutos = Math.max(1, Math.round(palavras / 200));
        cada("[data-tempo-de-leitura]", function (no) {
            no.textContent = "~" + minutos + " min de leitura";
        });
    }

    // ---- A pontuação depois de uma etiqueta, um ícone ou uma tecla fica com ela -------------
    // O navegador deixa quebrar a linha logo depois de um inline-block: "STF" no fim de uma linha
    // e o "." sozinho no começo da outra.

    function pontuacao() {
        cada(".etiqueta, .icone, kbd", function (no) {
            const depois = no.nextSibling;
            const sinal = depois && depois.nodeType === Node.TEXT_NODE
                ? /^[.,;:!?…)\]»”]+/.exec(depois.data) : null;
            if (!sinal) {
                return;
            }
            const junto = html("span");
            junto.style.whiteSpace = "nowrap";
            no.parentNode.insertBefore(junto, no);
            junto.appendChild(no);
            junto.appendChild(document.createTextNode(sinal[0]));
            depois.data = depois.data.slice(sinal[0].length);
        });
    }

    // ---- Os marcadores do PDF: as partes, os capítulos e as seções ---------------------------
    // O navegador faz os marcadores (a navegação ao lado, no leitor de PDF) com os títulos da
    // página. Ficam fora os pequenos (h4 a h6), os de dentro de um bloco (uma coluna, um
    // "versus", uma chamada) e o da capa (ele já é o título do arquivo).

    function marcadores() {
        cada("h1, h2, h3, h4, h5, h6", function (h) {
            if (/^H[456]$/.test(h.tagName) || h.closest(BLOCOS) !== null) {
                h.setAttribute("role", "presentation");
            }
        });
    }

    function tudo() {
        marcadores();
        estrutura();
        legendas();
        questoes();
        pontuacao();
        notas();
        gabarito();
        glossario();
        indice();
        graficos();
        sumario();
        roteiros();
        cabecalhos();
        tempoDeLeitura();
    }

    if (document.readyState === "loading") {
        document.addEventListener("DOMContentLoaded", tudo);
    } else {
        tudo();
    }
})();
