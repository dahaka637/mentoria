# Regra de três e porcentagem

**Objetivo:** montar uma regra de três, simples ou composta, sem errar o sentido das grandezas, e
calcular aumentos e descontos sucessivos pelo fator multiplicador.

## Grandezas proporcionais

- **Diretamente proporcionais:** uma dobra, a outra dobra; a razão é constante:

  $$\frac{a_1}{b_1} = \frac{a_2}{b_2}$$

- **Inversamente proporcionais:** uma dobra, a outra cai pela metade; o produto é constante:

  $$a_1 \cdot b_1 = a_2 \cdot b_2$$

## Regra de três simples

*Seis pedreiros fazem um muro em 10 dias. Em quantos dias quatro pedreiros fazem o mesmo muro?*
Menos pedreiros, mais dias: a relação é inversa. $6 \cdot 10 = 4 \cdot x$, então $x = 15$ dias.

## Regra de três composta

*Cinco máquinas produzem 400 peças em 8 dias. Quantas peças seis máquinas produzem em 10 dias?*

![Máquinas, dias e peças: as três setas no mesmo sentido](rl-regra-de-tres-setas.png)

Compare cada grandeza com a da incógnita, uma de cada vez, com as outras fixas: mais máquinas,
mais peças (direta); mais dias, mais peças (direta). Com tudo direto, a incógnita é o valor
conhecido multiplicado pelas razões novas:

$$x = 400 \cdot \frac{6}{5} \cdot \frac{10}{8} = 400 \cdot 1{,}2 \cdot 1{,}25 = 600$$

> [!atencao] A grandeza inversa entra invertida
> Se uma grandeza é inversa à incógnita (mais operários, menos dias), a razão dela entra de cabeça
> para baixo.

## Porcentagem

- $p\%$ é $\frac{p}{100}$: 15% de 240 é $0{,}15 \cdot 240 = 36$.
- **Aumento** de taxa $i$: multiplique por $(1 + i)$. **Desconto**: por $(1 - i)$.
- **Sucessivos:** multiplique os fatores; nunca some as taxas.

$$V_{\text{final}} = V_{\text{inicial}} \cdot (1 + i_1) \cdot (1 + i_2) \cdots (1 + i_n)$$

Dois aumentos de 10% dão $1{,}1 \cdot 1{,}1 = 1{,}21$: aumento de 21%, não de 20%. Um aumento de 20%
seguido de um desconto de 20% dá $1{,}2 \cdot 0{,}8 = 0{,}96$: o preço cai 4%.

```grafico
tipo: barras
titulo: R$ 100,00 depois de cada passo
subtitulo: dois aumentos de 10% contra um de 20%
rotulos: Início | +10% | +10% de novo | +20% de uma vez
serie: Preço | 100 | 110 | 121 | 120
prefixo: R$
casas: 2
destaque: 3
```

## Recuperação ativa

> [!pergunta]- Oito torneiras enchem um tanque em 6 horas. Em quanto tempo 12 torneiras iguais o enchem?
> Mais torneiras, menos tempo: inversa. $8 \cdot 6 = 12 \cdot x$, então $x = 4$ horas.

> [!pergunta]- Um produto subiu 25% e depois caiu 20%. Qual a variação total?
> $1{,}25 \cdot 0{,}8 = 1$: o preço volta ao inicial, variação zero.

> [!pergunta]- Dez operários fazem 300 m de cerca em 6 dias. Quantos metros 12 operários fazem em 5 dias?
> Os metros são diretos aos operários e aos dias: $x = 300 \cdot \frac{12}{10} \cdot \frac{5}{6} = 300$ m.

## Referências

Itens do edital de Raciocínio Lógico: "Regra de três simples e composta", "Porcentagem e noções de
proporcionalidade" e "Razões e proporções". Revisado em 19/11/2026.
