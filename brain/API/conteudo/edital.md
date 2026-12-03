# O edital

O edital de um cargo, montado a partir do PDF: a árvore do conteúdo programático (matérias, assuntos e tópicos) e os dados do concurso e do cargo. É a base de tudo no app: o plano, os materiais, as notas e as questões citam os itens dele pela chave.

Como extrair o conteúdo do PDF (a versão certa, o cargo, a transcrição literal, o agrupamento das listas corridas, a conferência dos números e das normas, a prova de cobertura e a **segunda verificação**, sempre) está no método, [01 — Edital e etapas](../../metodologias/01-edital-e-etapas.md), §1 e §2. Aqui está o arquivo: como escrever e como entregar.

## Escrever o arquivo

1. **Os nomes saem do edital, palavra por palavra**: sem resumir, reescrever, completar, trocar por sinônimo ou corrigir o que não é erro de digitação evidente; na ordem do edital, divididos só onde o edital divide. As ressalvas do edital ("conforme a Lei nº...", "na íntegra", "alterações até a publicação") vão na `nota` do item, com as palavras dele, nunca no nome.
2. **A estrutura é a do edital**: matéria → assunto → subitens. Um assunto que o edital desdobra vira um item com subitens; um que ele não desdobra é marcável direto.
3. **Lista corrida longa** (uma matéria numa lista só, com muitos itens soltos): agrupe os itens em assuntos de estudo, sem cortar, juntar, dividir ou reescrever nenhum item; a ordem do edital vale dentro de cada grupo, e os grupos vêm na ordem do primeiro item de cada um. Cada grupo leva a `nota` "Itens agrupados para estudo; no edital, aparecem sem subdivisão.", que o distingue de um assunto do próprio edital.
4. **Sem cara de IA no nome**: primeira letra maiúscula e o resto como no texto original; sem numeração ("3.2 Crase" vira "Crase"), sem ponto final, sem dois-pontos decorativos, sem emoji, sem adjetivo, sem chamada ("Domine a crase") e sem Maiúsculas Em Todas As Palavras.
5. **Chaves curtas e estáveis**: derivadas do nome sem acentos e sem palavras vazias ("Compreensão e interpretação de textos" → `compreensao-interpretacao`), únicas entre os irmãos ("Chaves", abaixo).
6. **Números**: `questoes` e `valor_centesimos` vêm do quadro de provas (a soma de questões × valor das matérias dá o total da prova: 1000 = 10,00 pontos); dinheiro em centavos; datas em `AAAA-MM-DD`.
7. **A ficha do edital** (o que Configurações mostra: as fases, as regras, os destaques) vai num arquivo à parte, depois deste: [ficha.md](ficha.md).

Guarde em `dados/editais/<edital>-<cargo>.json`, confira com `mentoria-agente validar` e importe primeiro numa cópia (`mentoria-agente copia`, depois `--banco` com o caminho dela): o resultado diz quantas matérias, itens e itens marcáveis entraram, e essas contagens precisam bater com as do PDF (os grupos de estudo entram nos itens, nunca nos marcáveis). Uma importação recusada não muda nada: corrija e importe de novo, quantas vezes precisar.

## O formato

```json
{
  "formato": "concurseiro-edital",
  "versao": 1,
  "edital": {
    "chave": "exemplo-2026",
    "orgao": "Prefeitura de Exemplo (SC)",
    "numero": "002/2026",
    "banca": "Banca Exemplo",
    "publicado_em": "2026-03-02",
    "prova_em": "2026-05-17",
    "fonte": "edital-002-2026.pdf",
    "nota": "Legislação com as alterações até a publicação do edital."
  },
  "cargo": {
    "chave": "agente-administrativo",
    "nome": "Agente Administrativo",
    "requisito": "Ensino médio completo.",
    "vagas": "2",
    "carga_horaria": "40h",
    "vencimento_centavos": 312045,
    "nota_minima_centesimos": 500
  },
  "materias": [
    {
      "chave": "lingua-portuguesa",
      "nome": "Língua Portuguesa",
      "icone": "feather-pointed",
      "questoes": 10,
      "valor_centesimos": 40,
      "itens": [
        { "chave": "interpretacao", "nome": "Interpretação de textos" },
        {
          "chave": "pontuacao",
          "nome": "Pontuação",
          "itens": [
            { "chave": "virgula", "nome": "Emprego da vírgula" },
            { "chave": "outros-sinais", "nome": "Demais sinais de pontuação" }
          ]
        }
      ]
    },
    {
      "chave": "legislacao",
      "nome": "Legislação",
      "icone": "scale-balanced",
      "questoes": 15,
      "valor_centesimos": 40,
      "itens": [
        { "chave": "estatuto", "nome": "Estatuto dos Servidores", "nota": "Lei Complementar nº 12/2010, na íntegra." }
      ]
    }
  ]
}
```

<!-- campos: edital -->
| Objeto | Campo | Obrigatório | Tipo e limite |
|---|---|---|---|
| raiz | `formato` | sim | `"concurseiro-edital"` |
| raiz | `versao` | sim | inteiro `1` |
| raiz | `edital`, `cargo` | sim | objeto |
| raiz | `materias` | sim | lista de itens, não vazia |
| `edital` | `chave` | sim | chave, até 64 caracteres |
| `edital` | `orgao` / `numero` / `banca` / `fonte` | sim | texto, até 200 / 60 / 120 / 300 |
| `edital` | `publicado_em`, `prova_em` | sim | data `AAAA-MM-DD` (1900 a 2999); a prova não vem antes da publicação |
| `edital` | `prova_confirmada` | não | `true` ou `false`: a banca confirmou a data; sem o campo, `prova_em` é a data provável |
| `edital` | `nota` | não | texto, até 1000 |
| `cargo` | `chave` | sim | chave, até 64 caracteres |
| `cargo` | `nome` | sim | texto, até 200 |
| `cargo` | `requisito` / `vagas` / `carga_horaria` | não | texto, até 1000 / 120 / 60 |
| `cargo` | `vencimento_centavos` | não | inteiro, 0 a 1.000.000.000 |
| `cargo` | `nota_minima_centesimos` | não | inteiro, 0 a 1.000.000 |
| item | `chave` | sim | chave, até 64 caracteres, única entre os irmãos |
| item | `nome` | sim | texto, até 300 |
| item | `nota` | não | texto, até 1000 |
| item | `icone` | não | nome do índice de ícones (a-z, 0-9 e hífen), até 64 |
| item | `questoes` | não | inteiro, 1 a 1000 |
| item | `valor_centesimos` | não | inteiro, 1 a 100.000; vem junto com `questoes` (os dois ou nenhum) |
| item | `itens` | não | lista de itens; sem ela (ou vazia), o item é marcável |
<!-- /campos -->

As regras de todos os formatos (o texto, os opcionais, os acentos, o tamanho do arquivo) estão no [README](README.md#regras-de-todos-os-formatos). Deste: a árvore tem até 8 níveis contando a matéria e até 5000 itens no total; `questoes` e `valor_centesimos` costumam vir nas matérias (o quadro de provas). Os ícones possíveis estão no [índice dos ícones](../icones.txt) (o nome, o código, os estilos e os termos de busca de cada um).

### Chaves

Uma chave curta é `[a-z0-9]+(-[a-z0-9]+)*`, até 64 caracteres (`lingua-portuguesa`, `lei-8112`, `crase`). A chave completa de um item é o caminho desde o edital (`concordia-2026/analista-gestao-administrativa/lingua-portuguesa/morfologia/flexao/nominal`), e é por ela que os outros arquivos citam o item.

A chave é a identidade do item: o estudado e os grupos abertos ficam presos a ela. Mudar a chave de um item é, para o programa, apagar o item e criar outro (o estudado antigo fica guardado, sem aparecer); mover o item para outro pai também muda a chave completa. Por isso as chaves são **estáveis**: derivadas do nome na primeira versão do arquivo e nunca renumeradas ou "corrigidas" depois. Um item novo ganha chave nova; um item que só mudou de redação mantém a dele; num edital retificado, os itens que continuam mantêm as chaves da versão anterior. Agrupar uma lista corrida num edital já importado muda as chaves completas dos itens movidos: os planos, os materiais, as notas e as questões que apontam para elas precisam ser reescritos com as chaves novas.

### A importação

Uma transação: o arquivo entra inteiro, ou nada muda.

- O **edital** é criado ou atualizado (todos os campos passam a ser os do arquivo; os outros cargos dele ficam como estão).
- O **cargo** é recriado com a árvore do arquivo.
- **O estudado e os grupos abertos ficam**, presos às chaves. O de um item que sumiu fica guardado e é ignorado (volta se o item voltar com a mesma chave); o estudado de um item que ganhou subitens é ignorado (ele deixou de ser marcável).
- O primeiro cargo importado vira o **edital em estudo**; importar outro cargo depois não o troca (`edital ativar` troca).

As falhas saem na ordem do arquivo, com o caminho JSON (índices a partir de 0) e o motivo; o relatório de importação traz todas, com o código de cada uma:

```
materias[3].itens[1].chave: "Sintaxe" não é uma chave válida (use a-z, 0-9 e hífen)
edital.prova_em: a prova (2025-12-01) está antes da publicação do edital (2026-01-10)
materias[0].valor_centesimos: campo obrigatório quando há questoes
JSON inválido na linha 41, coluna 7
```

O resultado diz a chave e o nome do cargo e quantas matérias, itens e itens marcáveis entraram; o relatório diz, além disso, o que aconteceu com o edital, o cargo e cada item (novo, alterado, igual ou, o que o arquivo não traz mais, apagado).
