# A ficha do edital

A ficha é o que o dono vê do edital em Configurações, embaixo do seletor do edital em estudo: as colunas de dados e os blocos de texto. Cada edital é diferente (um tem fases e títulos, outro tem prova discursiva, outro nem tem data), então quem decide o que entra é você. Os campos e os limites estão em [O formato](#o-formato), abaixo.

## Quando

Logo depois de importar o edital (um pedido concluído, um edital novo ou reimportado), e de novo quando algo da ficha muda (a banca confirma a data, sai uma retificação). Sem ficha, a tela mostra o que o cargo tem: funciona, mas é genérico.

## O que escrever

- **De 2 a 4 colunas**, cada uma sobre uma coisa: o cargo (vagas, carga horária, vencimento, requisito), as datas (publicação, inscrições, prova), a prova (banca, número de questões, peso, nota mínima, fases). Só o que o edital diz; o que ele não diz fica de fora (nada de "—").
- **Rótulos curtos** ("Vagas", "Prova") e valores diretos ("1 + cadastro de reserva", "31/01/2027").
- **Destaque** em uma linha por coluna, no máximo: a que o dono precisa ver primeiro (a data da prova, a matéria de maior peso).
- **Contagem** (`"contagem": "AAAA-MM-DD"`) para o que tem dia marcado e importa contar: os dias até a prova, até o fim das inscrições. O app conta no dia em que o dono olha; não escreva "faltam 74 dias" num valor, porque amanhã estaria errado.
- **Cor** pelo sentido, não para enfeitar: o padrão (sem `cor`, ou `azul`, que o app pinta no tom da informação dele, um verde opaco acinzentado) para a informação principal, como a prova; o neutro para o resto; o âmbar para um prazo que preocupa; o vermelho só para um risco real (uma inscrição que termina amanhã). O verde é do que está feito ou certo no app inteiro (a inscrição confirmada, por exemplo): numa data ou num dado comum, ele parece conclusão.
- **Ícone** pelo nome do índice ([`icones.txt`](../icones.txt)): `briefcase` (cargo), `calendar-days` (datas), `clipboard-list` (prova), `scale-balanced` (pesos), `file-lines` (conteúdo).
- **Blocos** para o que não cabe em linhas: o conteúdo do edital (as matérias e os pesos, numa frase), uma observação sobre a legislação cobrada, uma mudança da retificação. Um ou dois bastam.

## Como entregar

```bash
mentoria-agente validar dados/fichas/concordia-2026-analista-gestao-administrativa.json
mentoria-agente importar dados/fichas/concordia-2026-analista-gestao-administrativa.json
```

Importar de novo troca a ficha inteira; a mesma ficha passa sem mudar nada. O app aberto mostra a nova na hora.

## O formato

O que Configurações mostra dos dados de um edital, embaixo do seletor do edital em estudo: as colunas (cada uma com título, ícone, cor e linhas) e os blocos de texto. Muda de edital para edital, então quem monta é o agente, depois de importar o edital (uma ficha por cargo, em `dados/fichas/<edital>-<cargo>.json`; exemplo real: `dados/fichas/concordia-2026-analista-gestao-administrativa.json`). Sem ficha, a tela mostra o que o cargo tem (o cargo, as datas, a banca). Importar de novo troca a ficha inteira; a mesma passa sem mudar nada. Reimportar o edital não apaga a ficha (ela é presa à chave do cargo, `cargo_ficha`).

```json
{
  "formato": "concurseiro-ficha",
  "versao": 1,
  "cargo": "concordia-2026/analista-gestao-administrativa",
  "autor": "claude",
  "colunas": [
    { "titulo": "Datas principais", "icone": "calendar-days", "cor": "azul",
      "linhas": [
        { "rotulo": "Publicação", "valor": "27/10/2026" },
        { "rotulo": "Prova", "valor": "31/01/2027", "destaque": true },
        { "rotulo": "Faltam", "contagem": "2027-01-31" }
      ] }
  ],
  "blocos": [
    { "titulo": "Conteúdo do edital", "icone": "file-lines", "texto": "4 matérias e 164 tópicos." }
  ]
}
```

| Caminho | Obrig. | Tipo | Regras |
|---|---|---|---|
| `formato`, `versao` | sim | | `"concurseiro-ficha"` e `1` |
| `cargo` | não | chave de cargo | o cargo da ficha; sem ele, o cargo em uso |
| `autor` | sim | texto | `claude`, `codex`, `gemini` ou `dono` |
| `colunas` | sim | lista | 1 a 4, lado a lado quando cabem (uma embaixo da outra numa janela estreita) |
| `.titulo` | sim | texto | até 60 |
| `.icone` | não | nome | um nome do índice de ícones ([../icones.txt](../icones.txt)); sem ele, o círculo de informação; o desconhecido vira o de reserva |
| `.cor` | não | nome | `azul` (padrão: o tom da informação do app, o sálvia, um verde opaco acinzentado; o nome `azul` fica pelo contrato), `neutro`, `violeta`, `ambar`, `laranja`, `ciano`, `vermelho` ou `verde`: o ícone e o destaque da coluna (o verde só no que está feito ou certo, como no app inteiro) |
| `.linhas` | sim | lista | 1 a 10 |
| `.linhas[].rotulo` | sim | texto | até 40 |
| `.linhas[].valor` | um dos dois | texto | até 200 (quebra em linhas na tela, inteiro) |
| `.linhas[].contagem` | um dos dois | data | `AAAA-MM-DD`: o app mostra os dias que faltam até ela, contados no dia em que o dono olha ("74 dias", "1 dia", "é hoje", "a data já passou") |
| `.linhas[].destaque` | não | booleano | a linha num fundo da cor da coluna |
| `blocos` | não | lista | 0 a 4, embaixo das colunas |
| `.titulo`, `.texto` | sim | texto | até 80 e até 400 (o texto quebra em linhas na tela) |
| `.icone`, `.cor` | não | | como nas colunas |

Grava em `cargo_ficha` (`ficha` com as colunas e os blocos, `autor`, `atualizada_em`); o diário anota `configuracao`, `ficha/<cargo>` (o app aberto relê). Sai com `Importado: a ficha do edital concordia-2026/analista-gestao-administrativa — novo` (ou `alterado`, `igual`). Mensagens: `colunas[0].linhas[2]: a linha traz "valor" e "contagem": use um dos dois`, `colunas: a lista tem 5 elementos (máximo 4)`, `colunas[0].cor: "roxo" não é um valor válido (use verde, azul, ...)`. Leitura: `v_ficha`.
