# Diário das sessões

Um arquivo por sessão de trabalho com o estudo, **obrigatório**: cada pedido atendido pelo chat do app (o assistente de IA integrado) e cada sessão no terminal deixam o seu. É daqui que o próximo agente (ou você mesmo, numa conversa nova) retoma o trabalho e faz as análises mais fundas: o que foi pedido, o que foi feito, o que foi gravado no banco, o que se descobriu e o que ficou em aberto.

## Onde

Cada edital tem o seu diário, para não misturar: `memoria/editais/<chave do edital>/diario/`, com a chave do cargo (`concordia-2026/analista-gestao-administrativa`: o contexto de cada pedido do chat diz a do edital em estudo; `mentoria-agente editais` lista todas). Crie a pasta se ela ainda não existir. O chat também é de um edital: cada edital tem a sua conversa. Uma sessão que não é de edital nenhum (a configuração do assistente, antes do primeiro edital) fica aqui, em `memoria/diario/`; uma que mexe em dois editais deixa um arquivo no diário de cada um, com a parte dele.

## O nome

`AAAA-MM-DD-HHMM-<assunto>.md`, na hora local do começo da sessão, com o assunto em kebab-case ASCII (`2026-11-24-0930-plano-da-semana.md`). Uma sessão longa fica num arquivo só; uma sessão que retoma a anterior no mesmo assunto pode continuar o arquivo dela, com um subtítulo novo.

## O que escrever

```markdown
# 24/11/2026 09:30 — o plano da semana (Claude, pelo chat do app)

**Pedido.** O que o dono pediu, nas palavras dele (curto).

**Feito.** O que foi feito, com as operações e os arquivos (`mentoria-agente importar
dados/cronogramas/semana-2026-11-24.json`: 6 dias novos).

**Descobertas.** O que se aprendeu do estudo do dono, com a origem (*(observado)* no banco,
*(declarado)* por ele, *(inferido)*). O que muda a memória vai também para o arquivo dela.

**Em aberto.** O que ficou para a próxima sessão.
```

Curto, com datas absolutas e sem copiar a conversa. Os números vêm do banco: cite a operação.
