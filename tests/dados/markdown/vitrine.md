---
titulo: vitrine do renderizador
uso: mentoria-headless --documento tests/dados/markdown/vitrine.md
---

# Vitrine: todos os elementos

Documento de teste do renderizador das notas: cada elemento do dialeto (`brain/API/conteudo/markdown.md`)
aparece pelo menos uma vez. Texto com **negrito**, *itálico*, ***os dois***, `código em linha`,
==destaque==, ~~tachado~~, <u>sublinhado</u>, x^2^ + H~2~O, <sup>sobre com espaço</sup>,
<sub>sub com espaço</sub>, a tecla <kbd>Ctrl</kbd>+<kbd>F</kbd>, um [link externo](https://www.planalto.gov.br/ccivil_03/_ato2019-2022/2021/lei/l14133.htm "Lei 14.133"),
um [link interno](#tabelas), <https://www.gov.br>, www.tcu.gov.br e uma nota de rodapé[^lei]. A
fórmula em linha $P(A) = \frac{n(A)}{n(\Omega)}$ faz a linha crescer o que precisar, e
$\sum_{i=1}^{n} i = \frac{n(n+1)}{2}$ também; $x^2 + a_1$ cabe na altura normal.\
Quebra forçada com barra invertida, e outra<br>com `<br>`. Pré-qualificação, credenciamento e
procedimento de manifestação de interesse quebram no hífen; uma URL longa como
https://www.planalto.gov.br/ccivil_03/_ato2019-2022/2021/lei/l14133.htm#art75 quebra na barra.
Símbolos fora da Literata caem na Inter e na fonte de matemática: → ≤ ≥ ≠ ∞ ✓ ① ⇒ ∴ ∅.

## Títulos

### Terceiro nível

#### Quarto nível

##### Quinto nível

###### Sexto nível

Parágrafo depois dos títulos. Entidades: &sect; 5º, &copy;, &#8594; e escapes: \*sem ênfase\*,
R$ 10,00 e R$ 20,00 (dinheiro não vira fórmula).

## Listas

- primeiro nível, com texto longo o bastante para quebrar a linha e mostrar o recuo do item
  embaixo do marcador
- com filhos:
  - segundo nível, marcador vazado
    - terceiro nível
  - outro do segundo
- de volta ao primeiro

3. numerada começando em 3
4. alinhada à direita da coluna de 30
5. com `código` e $\sqrt{2}$

- [x] Ler o art. 74 inteiro
- [ ] Refazer as 5 questões erradas
- [ ] Revisar o ~~art. 24~~ art. 75

Lista solta:

1. Primeiro passo.

   Continuação do primeiro passo, num parágrafo próprio.

2. Segundo passo.

## Citação e chamadas

> **Art. 74.** É inexigível a licitação quando inviável a competição, em especial nos casos de:
>
> I - aquisição de materiais, de equipamentos ou de gêneros que só possam ser fornecidos por
> produtor, empresa ou representante comercial exclusivos.

> [!nota]
> Neutra: informação de apoio, sem título escrito.

> [!dica] Atalho de memória
> **LIMPE**: legalidade, impessoalidade, moralidade, publicidade, eficiência.

> [!importante] O que cai na prova
> A lista do art. 74 é **exemplificativa**.

> [!atencao] Pegadinha
> Dispensa não é inexigibilidade: na dispensa, a competição é *possível*.

> [!cuidado] Confusão comum
> Tomada de preços e convite não existem mais na Lei 14.133.

> [!exemplo] Caso concreto
> A prefeitura contrata o show de uma cantora consagrada pela crítica.
>
> - inexigibilidade (art. 74, II)
> - por meio do empresário exclusivo

> [!resposta]
> Uma resposta sem recolher.

> [!pergunta] Pergunta sem recolher
> Qual o prazo?

> [!nota]+ Seção recolhível, aberta
> O corpo entra com recuo de 22.
>
> > [!dica] Chamada dentro de chamada
> > Funciona.

> [!atencao]- Seção recolhida (âmbar)
> Só aparece quando abre.

> [!pergunta]- Dispensada ou dispensável: qual depende do gestor?
> **Dispensável** (art. 75): a lei permite e o gestor decide.

> [!pergunta]+ O que torna o rol do art. 74 exemplificativo?
> A expressão "em especial", no *caput*.

<details>
<summary>Detalhes com summary</summary>

O conteúdo aceita **qualquer** Markdown.

</details>

## Código

```json
{
  "tipo": "barras",
  "titulo": "Limite do art. 75, II",
  "dados": [["2021", 50.0], ["2025", 62.73]]
}
```

```python
def fator(taxas):
    total = 1.0
    for t in taxas:  # uma linha bem comprida para mostrar a rolagem horizontal do bloco de código, que não quebra
        total *= 1 + t
    return total
```

## Matemática

$$
C(n, k) = \frac{n!}{k!\,(n-k)!}
$$

```math
\begin{aligned} f(x) &= (x+1)^2 \\ &= x^2 + 2x + 1 \end{aligned}
```

Uma fórmula larga rola na horizontal:

$$a_1 + a_2 + a_3 + a_4 + a_5 + a_6 + a_7 + a_8 + a_9 + a_{10} + a_{11} + a_{12} + a_{13} + a_{14} + a_{15} + a_{16} + a_{17} + a_{18} + a_{19} + a_{20} = \sum_{i=1}^{20} a_i$$

Inválida em linha: $\frac{1}{$, e em bloco:

$$
\foo{x}
$$

## Tabelas

| | Dispensa (art. 75) | Inexigibilidade (art. 74) |
|---|:---:|---:|
| Competição | possível | inviável |
| Lista na lei | taxativa | **exemplificativa** |
| Valor | até R$ 65.492,11 (II), com $1{,}2 \cdot x$ | sem limite |
| Texto longo | a célula quebra o texto quando a coluna é estreita, sem passar da medida | — |

| A | B | C | D | E | F | G | H | I | J | K | L |
|---|---|---|---|---|---|---|---|---|---|---|---|
| uma tabela | larga | demais | para | a | medida | de | leitura | rola | na | horizontal | sempre |

## Imagens

![Máquinas, dias e peças: as três setas no mesmo sentido](vitrine-setas.png)

![As fases do art. 17](vitrine-fases.jpg "Figura com título: o título vira a legenda"){largura=60%}

![Alinhada à esquerda](vitrine-setas.png){largura=320 alinhar=esquerda}

![Alinhada à direita](vitrine-setas.png){largura=40% alinhar=direita}

![Imagem remota: o app não busca na rede](https://exemplo.gov.br/figura.png)

## Gráficos

```grafico
tipo: barras
titulo: Questões por assunto (FEPESE, 2018 a 2025)
subtitulo: a modalidade é o que mais cai
rotulos: Modalidades | Fases | Contratação direta | Contratos
serie: Questões | 9 | 6 | 7 | 4
destaque: 1
nota: Fonte: provas da banca no período, contadas à mão.
```

```grafico
tipo: barras
titulo: Acertos por matéria
rotulos: Português | Gerais | Raciocínio | Específicos
serie: Semana 1 | 62 | 55 | 40 | 71
serie: Semana 2 | 70 | 58 | 52 | 75
sufixo: %
max: 100
```

```grafico
tipo: linhas
titulo: Limite da dispensa (art. 75, II)
rotulos: 2021 | 2022 | 2023 | 2024 | 2025 | 2026
serie: Limite | 50000 | 54020,41 | 57208,33 | 59906,02 | 62725,59 | 65492,11
prefixo: R$
casas: 0
```

```grafico
tipo: pizza
titulo: Questões da prova
rotulos: Português | Conhecimentos gerais | Raciocínio lógico | Específicos
serie: Questões | 10 | 5 | 5 | 20
```

```grafico
tipo: rosca
titulo: Tempo de estudo da semana
rotulos: Leitura | Questões | Revisão
serie: Horas | 6,5 | 4 | 2,5
sufixo: h
```

```grafico
tipo: radar
titulo: Domínio por tópico
rotulos: Princípios | Modalidades | Fases | Dispensa | Contratos | Sanções
serie: Hoje | 8 | 6 | 7 | 9 | 4 | 5
serie: Mês passado | 6 | 5 | 4 | 7 | 3 | 2
max: 10
```

```grafico
tipo: colunas
titulo: Inválido: o tipo não existe
```

## Marcações e estudo ativo

Marcações: o [vedado]{.erro}, o [permitido]{.certo}, o [prazo de 10 dias]{.alerta}, o
[conceito]{.info} e o [detalhe]{.suave}; o marca-texto [verde]{.marca .certo},
[vermelho]{.marca .erro}, [âmbar]{.marca .alerta}, [sálvia]{.marca .info}, [cinza]{.marca .suave}
e [amarelo]{.marca}; as etiquetas [STF]{.etiqueta .info} [Súmula 473]{.etiqueta}
[Cai muito]{.etiqueta .alerta}; um span inválido fica texto: [x]{.azul}. As lacunas: o recurso
cabe em {{10 dias::quantos?}}, contados da {{ciência}} ou da divulgação oficial.

> [!cartao] Quem julga o recurso se a autoridade não reconsidera?
> A autoridade **superior**, em até 30 dias (art. 59, § 1º).

> [!cartao] Prazo para interpor o recurso administrativo?
> 10 dias, contados da ciência ou da divulgação oficial (art. 59).

> [!teste] (CEBRASPE) A revogação produz efeitos retroativos.
> - [ ] Certo
> - [x] Errado
>
> A revogação tem efeitos *ex nunc*; quem retroage é a anulação.

> [!teste] Sem alternativa marcada, o teste vira uma chamada comum.
> - [ ] uma
> - [ ] outra

```svg
<svg viewBox="0 0 520 110" xmlns="http://www.w3.org/2000/svg">
  <title>Um desenho em SVG, nas cores do tema</title>
  <defs>
    <marker id="seta" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto">
      <path d="M0 0 L10 5 L0 10 z" fill="var(--suave)"/>
    </marker>
  </defs>
  <style>
    rect { fill: var(--cartao); stroke: var(--borda); }
    text { font-size: 14px; text-anchor: middle; dominant-baseline: middle; }
    line { stroke: var(--suave); stroke-width: 1.5; marker-end: url(#seta); }
  </style>
  <rect x="10" y="30" width="140" height="50" rx="10"/>
  <text x="80" y="55">Preparatória</text>
  <line x1="150" y1="55" x2="188" y2="55"/>
  <rect x="190" y="30" width="140" height="50" rx="10"/>
  <text x="260" y="55">Divulgação 📣</text>
  <line x1="330" y1="55" x2="368" y2="55"/>
  <rect x="370" y="30" width="140" height="50" rx="10" style="fill: var(--info); stroke: none"/>
  <text x="440" y="55" fill="var(--fundo)">Julgamento</text>
</svg>
```

```svg
<svg viewBox="0 0 10 10"><g></svg>
```

---

Texto depois da linha horizontal, com mais uma nota de rodapé[^2] e a primeira de novo[^lei].

[^lei]: Lei nº 14.133/2021, arts. 72 a 75.

[^2]: Uma nota com dois parágrafos.

    O segundo parágrafo da nota, indentado com quatro espaços.
