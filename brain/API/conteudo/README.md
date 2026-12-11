# Conteúdo: o que o agente escreve

O cronograma (`concurseiro-cronograma`) aceita as versões 1 e 2; use 2 nos novos planos. Os demais formatos continuam na versão 1. Na versão 2, todo tópico de teoria ou leitura declara parte e total (1 de 1 para inteiro), com `volta` opcional; repetir a mesma parte da mesma volta exige uma retomada com `origem`. Veja [plano.md](plano.md#voltas-e-versão-2).

Como escrever bem cada coisa que vai para o app, com o formato completo de cada arquivo (os campos, os limites e as mensagens). **Como entregar** (a ferramenta, as regras de gravação, os erros) está em [../README.md](../README.md) e [../ferramenta.md](../ferramenta.md); o porquê de cada escolha, no método ([`brain/metodologias/`](../../metodologias/README.md)).

Todo arquivo passa por `mentoria-agente validar` (confere tudo, sem gravar) e entra por `mentoria-agente importar` (cada arquivo numa transação: tudo ou nada). O formato é reconhecido pelo campo `formato`.

## Arquivos que você escreve

| Formato | Para quê | Onde guardar |
|---|---|---|
| `concurseiro-edital` | o edital de um cargo, montado do PDF ([edital.md](edital.md)) | `dados/editais/<edital>-<cargo>.json` |
| `concurseiro-ficha` | o que Configurações mostra do edital: as fases, as regras e os destaques ([ficha.md](ficha.md)) | `dados/fichas/<edital>-<cargo>.json` |
| `concurseiro-cronograma` | os dias de estudo ([plano.md](plano.md)) | `dados/cronogramas/<chave-do-plano>.json` |
| `concurseiro-conclusoes` | os objetivos do Cronograma que só você conclui, concluídos ou reabertos, com a sua nota ([plano.md](plano.md#objetivos)) | `dados/conclusoes/<data>-<assunto>.json` |
| `concurseiro-materiais` | vídeos, PDFs e textos ligados aos itens do edital ([materiais.md](materiais.md)) | `dados/materiais/<chave-do-lote>.json` |
| `concurseiro-notas` | notas de revisão em markdown, com imagens, ligadas aos itens do edital ([notas.md](notas.md)) | `dados/notas/<chave-do-lote>.json`, com cada texto em `dados/notas/<chave-da-nota>.md` |
| `concurseiro-questoes` | questões, textos-base, baterias e simulados ([questoes.md](questoes.md)) | `dados/questoes/<chave-do-lote>.json` |
| `concurseiro-discursivas` | questões abertas: a curta, a discursiva, a redação e a peça ([discursivas.md](discursivas.md)) | `dados/discursivas/<chave-do-lote>.json` |
| `concurseiro-correcoes` | a correção de uma resposta discursiva do dono ([discursivas.md](discursivas.md#corrigir-uma-resposta)) | `dados/correcoes/<data>-<discursiva>.json` |
| `concurseiro-observacoes` | o que você leu nos números da Evolução ([observacoes.md](observacoes.md)) | `dados/observacoes/<chave-do-lote>.json` |
| `concurseiro-personalizacao` | as metas e os limiares do app, a cor de cada matéria e as seções da Evolução ([personalizacao.md](personalizacao.md)) | `dados/personalizacao/<chave-do-lote>.json` |

`dados/` é relativa à sua pasta de trabalho: no chat do app, o brain da pasta de dados (`<pasta do banco>/brain/`), onde você pode escrever em qualquer perfil. Os arquivos ficam como registro do que foi importado.

**A ordem**, quando um arquivo cita outro: o edital (e a ficha dele), os materiais, as questões (com as baterias e os simulados), as discursivas, o cronograma (que cita materiais, baterias e discursivas), as observações; uma correção, depois da resposta que ela corrige.

O markdown das notas, das questões, das discursivas e das observações (com as chamadas, os gráficos e as fórmulas) está em [markdown.md](markdown.md); os ícones possíveis, no [índice dos ícones](../icones.txt).

## Regras de todos os formatos

- **O arquivo**: JSON padrão (RFC 8259: sem comentários, sem vírgula sobrando, sem aspas simples), em UTF-8 (a marca de ordem de bytes do Windows é aceita), até 8 MiB, com um objeto na raiz.
- **Os acentos** decompostos (a letra e o acento combinante, como o macOS e a cópia de um PDF gravam), crus ou em escape (`"a\u0303"`, o padrão do `json.dumps` do Python), viram a letra pronta na leitura, antes das regras.
- **Os textos** não são vazios, não têm espaço sobrando no início ou no fim (os espaços do Unicode contam) e não têm caractere de controle (a quebra de linha só onde o campo diz que aceita; nunca CR) nem metade de par UTF-16 (`\u` sem par). Os limites contam caracteres.
- **Os opcionais**: `null` é o mesmo que ausente. Um campo desconhecido ou repetido no mesmo objeto é erro (um erro de digitação não some calado).
- **O lote** (`lote.chave`, `lote.autor`, `lote.escrito_em`, `lote.nota`, nos formatos que o têm): `autor` é `claude`, `codex`, `gemini` ou `dono`; `escrito_em` é `AAAA-MM-DD HH:MM:SS` na hora local, o instante em que você **leu** o banco para escrever o arquivo (não depois da importação): o que outra importação ou o dono mudou depois dele é recusado (`conflito`).
- **Datas** em `AAAA-MM-DD`, horas em `HH:MM`, dinheiro em centavos e pontos em centésimos, sempre inteiros.

## Chaves

- kebab-case ASCII: minúsculas sem acento, algarismos e hífens (`lp-crase`), até 64 caracteres.
- **Item do edital:** sempre a chave completa, `<edital>/<cargo>/<matéria>/.../<item>`. Liste as válidas com `mentoria-agente topicos` (ou `SELECT chave, rotulo FROM v_item ORDER BY pos`).
- **Bloco:** única no dia. **Tarefa:** única no bloco. Ao reescrever um dia, mantenha a chave do que continua: é ela que leva o progresso junto. Para outro assunto ou outro tipo de trabalho, use outra chave.
- **Origem:** `AAAA-MM-DD/chave-do-bloco` (`2026-11-18/ce-lc-90`). **Descarte:** um objeto com `data`, `bloco` (a chave do bloco) e `motivo`.
- **Plano** e **lote:** dizem o que o arquivo é (`semana-2026-11-23`, `materiais-licitacoes`); podem repetir entre importações.

## O que a importação devolve

**Recusado**, o arquivo não muda nada, e a resposta traz **todas** as falhas, até 50, na ordem do arquivo, cada uma com o `caminho` JSON (índices a partir de 0, `questoes[3].gabarito`; vazio quando a falha é do arquivo inteiro), o `codigo` e a `mensagem`. As falhas de forma (campos, tipos, valores, regras entre campos) saem todas de uma vez; as que dependem do banco (referências, arquivo velho, o passado, o progresso do dono) aparecem quando a forma está certa.

| Código | Quando | O que fazer |
|---|---|---|
| `arquivo` | o arquivo inteiro não serve: vazio, grande demais, byte nulo, fora do UTF-8, JSON inválido ou sem um objeto na raiz | refazer o arquivo |
| `formato` | `formato` não é o desta importação, ou a `versao` não é lida por este programa | usar o formato e a versão certos |
| `ausente` | falta um campo obrigatório (ou um que vem junto de outro: `campo obrigatório quando há meta`) | acrescentar o campo |
| `desconhecido` | um campo que o formato não tem | tirar ou corrigir o nome |
| `repetido` | campo repetido no mesmo objeto; chave, data ou valor repetido onde precisa ser único | tirar a repetição |
| `tipo` | o valor é do tipo JSON errado (texto, número inteiro, objeto, lista, `true`/`false`) | trocar o tipo |
| `valor` | o valor não é aceito: chave, data, horário, link, ícone, caminho ou palavra fora das permitidas | corrigir o valor |
| `faixa` | número fora da faixa (também a soma dos minutos de um dia) | trazer para a faixa |
| `tamanho` | texto, chave ou lista além do limite; o arquivo além dos limites de contagem (níveis, itens) | encurtar ou dividir o arquivo |
| `vazio` | texto ou lista vazios | preencher ou tirar |
| `texto` | caractere de controle, `\u` sem par, espaço sobrando nas pontas, CR | limpar o texto |
| `regra` | uma regra entre campos do formato: a prova antes da publicação, horários que se cruzam, caixas antes das metas, uma questão "gerada" com banca, o que vem depois da importação | ajustar o arquivo à regra |
| `referencia` | aponta para o que não existe no banco ou no arquivo: item do edital, material, bateria, simulado, questão, texto-base, imagem, bloco | importar antes o que falta, ou corrigir a chave |
| `arquivo_citado` | um arquivo que o JSON cita (o `.md` de uma nota, uma imagem) não foi lido ou não serve: não existe, passa do limite, não decodifica, é de outro tipo | corrigir o arquivo citado |
| `passado` | mudaria um dia que já passou (ou daria plano a um dia passado sem plano): o passado é registro | replanejar de hoje em diante |
| `conflito` | o registro mudou no banco depois que o arquivo foi escrito (`escrito_em`) | ler de novo e refazer o arquivo |
| `protegido` | tiraria ou mudaria o que tem progresso do dono, ou reescreveria um registro que não se reescreve (uma observação, o conjunto de uma bateria com tentativas) | não mexer nisso; usar outra chave |
| `edital` | cita o que é de outro cargo (um item, um material, uma bateria, um simulado ou uma observação de um cargo que não é o do arquivo) | um arquivo por cargo; dizer qual em `cargo` |

**Aceito**, a resposta diz o que aconteceu com cada objeto do arquivo, na ordem dele:

| Formato | Objetos | Resultados |
|---|---|---|
| edital | o edital, o cargo e cada item | `novo`, `alterado`, `igual`; um item que o arquivo não traz mais, `apagado` |
| cronograma | cada dia, cada descarte | `novo`, `alterado`, `igual`, `apagado`; `ausente`: `"apagar"` num dia sem plano |
| materiais, notas | cada material ou nota | `novo`, `alterado`, `igual`, `apagado`, `ausente` |
| questões | cada texto-base, questão, bateria e simulado | `novo`, `alterado` (numa questão, também só o estado ou a validação), `igual`, `apagado`, `ausente` |
| discursivas | cada discursiva | `novo`, `alterado`, `igual`, `apagado`, `ausente` |
| correções | cada correção | `novo`, `alterado` |
| observações | cada observação | `novo`, `igual` (uma observação não se reescreve) |
| ficha | a ficha | `novo`, `alterado`, `igual` |
| personalização | cada ajuste | `novo`, `alterado`, `igual`, `apagado` |
| conclusões | cada objetivo | `concluido`, `reaberto`, `igual` |

`novo` inclui o que volta de uma lápide (recriado); `ausente` é o `apagar` de algo que não existia: nada muda.

## Avisos ao dono

[Notificações](notificacoes.md): quando avisar, como acompanhar um processamento e como levar o dono ao que mudou, sem encher a tela.
