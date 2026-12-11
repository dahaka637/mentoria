# O banco de dados

Tudo o que o MentorIA sabe do estudo do dono fica num arquivo SQLite: os editais, o plano dos dias, os materiais, as notas, as questões com as respostas, as discursivas, os simulados, as observações do agente, a personalização, os pedidos, as notificações, a conversa com o assistente, o diário de mudanças e as preferências. Só o módulo `db` (`src/db/`) fala SQL; o app, a `mentoria-agente` e o `mentoria --importar` passam por ele.

Este documento é o mapa e o detalhe: onde o banco fica, como o esquema evolui, como as tabelas se ligam, o que o próprio banco garante, as visões, como ler sem estragar nada, cada tabela coluna a coluna, o diário, os pedidos, os avisos e o assistente, as contas guardadas, os materiais por dentro e onde fica cada coisa no código. Os formatos de arquivo que os agentes escrevem estão em [conteudo/](conteudo/README.md); o que cada visão responde, em [analise.md](analise.md).

## 1. O arquivo

| O quê | Linux | Windows |
|---|---|---|
| o banco do dono | `~/.local/share/concurseiro/concurseiro.db` (`$XDG_DATA_HOME/concurseiro/` quando a variável existe) | `%APPDATA%\concurseiro\concurseiro.db` |
| as cópias de segurança | `<pasta do banco>/backup/` | `<pasta do banco>\backup\` |
| os PDFs dos pedidos | `<pasta do banco>/arquivos/editais/<sha256>.pdf` | idem |
| os anexos do chat do app | `<pasta do banco>/arquivos/anexos/<AAAAMMDD-HHMMSS>-<nome>` (o pedido cita o caminho da cópia) | idem |
| o brain do agente | `<pasta do banco>/brain/` | idem |
| os materiais em PDF feitos pelo agente | `<pasta do banco>/brain/materiais/<chave>.pdf` e `<chave>.escuro.pdf`, as versões clara e escura (o HTML de cada um em `brain/materiais/<chave>/`; o link do material, `materiais/<chave>.pdf`: o app abre a versão do tema dele) | idem |

O app pede a pasta ao SDL (`SDL_GetPrefPath`, que também a cria); a ferramenta a calcula das mesmas variáveis. Em todos os programas, `--banco ARQUIVO` abre outro arquivo (`:memory:` é um banco temporário). A pasta e o arquivo se chamam `concurseiro` (o nome interno dos dados e dos formatos).

**O motor.** O SQLite (versão fixada no `build.sh`, da amálgama oficial), compilado dentro da `libmentoria-dados` com `SQLITE_THREADSAFE=0` (uma conexão é usada por uma thread só) e `SQLITE_OMIT_AUTOINIT`. A importação usa JSONB, então o programa exige no mínimo a 3.45. O SQLite aloca com o `malloc` do sistema, a única exceção à regra das arenas.

**A identidade.** `PRAGMA application_id` = `0x436F6E63` ("Conc") marca o arquivo como banco do programa. `PRAGMA user_version` é a versão do esquema, o número de migrações (`DB_SCHEMA_VERSION`), que `mentoria-agente estado` mostra em `esquema`. Na versão 59 há 104 tabelas, 87 visões (69 `v_*` e 18 de escopo), 220 gatilhos e 54 índices declarados.

**Cada conexão** é configurada por `db_setup` (`src/db/db.c`). Num arquivo, ela liga `journal_mode=WAL` e `synchronous=FULL`: quem lê não espera quem escreve, e a escrita confirmada (o `"ok":true` da ferramenta, a resposta do dono) já está no disco, inclusive contra uma queda de energia. Num sistema de arquivos que recusa o WAL, o banco segue no diário tradicional, com `synchronous=EXTRA` (a mesma garantia), e o log avisa. Em toda conexão valem `foreign_keys=ON` (desligadas só enquanto as migrações rodam), `temp_store=MEMORY` e as oito funções SQL do programa (seção 6).

**Os papéis** (`Db_Role`, `src/db/db.h`):

| Papel | Quem abre | Ator no diário | Espera pela trava de escrita | Confere o fechamento sujo |
|---|---|---|---|---|
| `DB_ROLE_APP` | o app (uma conexão a vida inteira, aberta numa thread durante a abertura e depois usada só pela linha principal) e o `mentoria-headless` | `dono`; `app` no que o app faz sozinho (entregar um simulado cujo tempo venceu) | 250 ms, porque a interface espera junto; na abertura, até 5 s (o banco travado ali costuma ser o app anterior fechando) | sim |
| `DB_ROLE_TOOL` | a `mentoria-agente` (uma abertura por chamada; o servidor MCP abre o banco ao começar e fica nele) e o `mentoria --importar` | `agente` | até 10 s | nunca: com o app aberto a marca está lá, e cada chamada pagaria a conferência |

**Escrever e ler.** O SQLite tem um escritor por vez. Toda escrita é uma transação que começa com `BEGIN IMMEDIATE`: a trava vem no início, nunca no meio. Quem não consegue a trava dentro da espera do papel falha com "o banco está em uso por outro programa", e nada foi gravado: a ferramenta sai com 3 (`ocupado`); o app põe a gravação numa fila e a refaz sem esperar (`app_write`, `src/app/app_data.c`). Leituras não esperam: veem o último retrato confirmado. A ferramenta lê numa transação de leitura (`db_read_begin`), então a `revisao`, o total e a página saem do mesmo retrato. Uma importação segura a trava do começo ao fim (um arquivo comum de 200 questões, ~0,14 s). `db_last_failure` diz a causa da falha da última chamada da conexão:

| Causa | Quando | O que fazer |
|---|---|---|
| `DB_FAILURE_BUSY` | outro processo segurava a trava de escrita | nada foi gravado: a mesma chamada pode ser repetida |
| `DB_FAILURE_DATA` | o dado, o arquivo de importação ou uma regra do programa | corrigir o dado; repetir não resolve |
| `DB_FAILURE_DATABASE` | o próprio banco: disco, permissão, arquivo corrompido ou de outro programa, dados inconsistentes, esquema mexido por fora | o banco precisa de atenção (`verificar`, uma cópia) |
| `DB_FAILURE_CONFLICT` | a escrita condicional (`--revisao N`): o dono ou o app gravaram depois de N | ler de novo e refazer |

**A escrita condicional** (`db_guard_revision`, o `--revisao N` da ferramenta): a primeira transação de escrita da conexão confere, já com a trava presa, que o diário não ganhou linha de outro ator depois de N; com uma, desfaz e falha com `DB_FAILURE_CONFLICT`. Nada do dono passa entre a conferência e a gravação.

**A abertura** (`db_open_with`). São recusados sem ser tocados: um banco de versão mais nova que o programa (a ferramenta sai com 6), um banco SQLite de outro programa, um arquivo que não é banco e um arquivo que só pode ser lido (o SQLite o abriria calado só para leitura, e a primeira gravação do dono falharia longe dali). Um arquivo vazio ou inexistente vira banco novo. Com o esquema em dia, abrir não pede a trava: o app abre mesmo com outro processo gravando.

**A conferência do arquivo inteiro** (`PRAGMA quick_check`, com a das chaves estrangeiras) lê o arquivo todo, antes em sequência (`db_preload`: no btrfs comprimido e cifrado, a leitura página a página fora de ordem esperava o disco a cada página). Ela roda só:

- antes de migrar;
- quando o app abre depois de um fechamento sujo: o app grava a marca `app_aberto` em `configuracao` ao receber o banco (`db_mark_open`) e a apaga ao fechar (`db_mark_closed`); a marca que sobrou diz que ele caiu ou o computador desligou (no log: "o app não foi fechado direito da última vez"). O valor é `AAAA-MM-DD HH:MM:SS <ficha>`: cada instância apaga só a marca que gravou. A ferramenta nunca grava a marca;
- a pedido, com `db_verify` (a operação `verificar`).

Fora disso, um arquivo estragado só aparece quando uma leitura tropeça nele ("o arquivo do banco está corrompido").

**As cópias de segurança.** Antes da primeira migração pendente de um banco em arquivo que já tinha esquema, com a trava presa: o arquivo inteiro é conferido, um banco com uma linha órfã não migra ("o banco já tem uma linha que aponta para um registro que não existe (item → cargo); a migração N não foi aplicada"), e o banco é copiado. Uma segunda conexão, só de leitura, faz `VACUUM INTO` num `.tmp` gravado até o disco, que só então ganha o nome final `backup/<nome>-v<versão de antes>-<AAAAMMDD-HHMMSS>.db`. Ficam as cópias automáticas mais novas de cada banco: no máximo 10 e, somadas, no máximo 3 vezes o tamanho da mais nova, que fica sempre (`DB_BACKUP_KEEP`, `DB_BACKUP_BUDGET`); as outras e as que ficaram pela metade saem. Antes de copiar, o disco precisa ter o tamanho das páginas em uso, mais 10% e 16 MB. Sem a cópia (disco cheio, pasta sem permissão), o banco não migra nem abre, com o motivo. As cópias do `mentoria-agente copia` (`<nome>-manual-<AAAAMMDD-HHMMSS>.db`) e qualquer outro nome da pasta nunca saem na rotação.

Para voltar a uma cópia: feche o app, guarde o banco atual, troque-o pela cópia e apague o `-wal` e o `-shm` que ficaram dele (um `-wal` de outro arquivo estragaria a cópia). Na abertura seguinte, as migrações rodam de novo sobre ela, com uma cópia nova antes.

```bash
cd ~/.local/share/concurseiro    # o app fechado
sqlite3 -readonly concurseiro.db ".backup concurseiro-antes-de-voltar.db"
cp backup/concurseiro-v58-20261201-013000.db concurseiro.db
rm -f concurseiro.db-wal concurseiro.db-shm
```

**Com o app aberto.** O banco é o canal entre o app e os agentes: não há soquete nem servidor.

- A plataforma vigia o `-wal` (inotify no Linux; `ReadDirectoryChangesW` no Windows, mais uma conferência a cada 2 s, porque no NTFS a vigia perde avisos; sem vigia, o app confere a cada 2 s) e acorda o app.
- O app confere `PRAGMA data_version` e pergunta ao diário quais domínios mudaram desde o último id que viu (`db_changed_domains`).
- As telas desses domínios releem no passo de dados, e um edital mudado é relido no lugar (`app_cargo_reload`).
- `atualizar`, `avisar` e `mostrar` gravam uma linha no diário: uma força a recarga, outra mostra um aviso, e a última leva o app a uma tela e a um alvo.
- Se o dono troca o edital em estudo, a próxima chamada da ferramenta já lê o outro: confira o campo `edital` do envelope.

**A ocupação do disco**, por categoria:

| O quê | Onde | Cresce com | Política |
|---|---|---|---|
| os dados do estudo | as tabelas | o estudo (uma resposta, ~60 B em `tentativa`) | ficam: são o histórico |
| o diário de mudanças | `mudanca` | cada ação (~100 B por linha) | fica inteiro (é o cursor dos agentes) |
| o cache do YouTube | `youtube` | cada vídeo citado (~16 KB, com a miniatura) | sai com o último material que o cita |
| a conversa com o agente | `assistente_*` | cada pedido (o texto em lotes, uma linha por ferramenta) | fica: começar outra conversa guarda a de antes |
| os PDFs dos pedidos | `arquivos/editais/<sha256>.pdf` | cada PDF (o mesmo PDF, uma cópia só) | ficam com o pedido (o edital é a fonte do agente); o de um pedido recusado fica também (um pedido futuro do mesmo PDF o reaproveita) |
| os anexos do assistente | `arquivos/anexos/` | cada arquivo anexado no chat | ficam com a conversa |
| as cópias antes de migrar | `backup/` | cada versão nova do programa | no máximo 10 e 3 vezes a mais nova |
| o log | `mentoria.log` (na pasta de estado) | cada abertura e aviso | 1 MiB e um arquivo anterior |
| o brain | `<pasta do banco>/brain` | a memória do agente | do agente ([memoria/README.md](../memoria/README.md)) |

## 2. As migrações

Cada migração é um arquivo `src/db/db_esquema_<n>.sql`, embutido com `#embed` no vetor `DB_MIGRATIONS` de `db.c`, com o que ela faz no cabeçalho. A de índice i leva o banco da versão i para i + 1 e termina gravando `PRAGMA user_version`. Uma migração publicada nunca muda: mudança de esquema é um arquivo novo no fim do vetor.

As pendentes rodam em ordem, cada uma numa transação (`BEGIN IMMEDIATE`), com a versão relida dentro dela (outro processo pode ter migrado antes, e o segundo a chegar não acha mais nada a fazer). Enquanto elas rodam, as chaves estrangeiras ficam desligadas (o `PRAGMA foreign_keys` não muda dentro de uma transação: ele vem antes do `BEGIN` e volta depois, também numa falha), para que reconstruir uma tabela-pai, o jeito do SQLite de mudar uma restrição, não apague as filhas em cascata. No fim de cada migração, `PRAGMA foreign_key_check` precisa vir vazio; senão ela é desfeita inteira ("a migração N deixaria uma linha apontando para um registro que não existe (crono_bloco → crono_dia) e foi desfeita").

**Um banco novo** não passa pelas migrações uma a uma: nasce do **esquema base** (`src/db/db_esquema_base.sql`, o banco na versão 50 numa transação) e recebe só as migrações depois dele. O base é gerado da cadeia por `scripts/consolidar_esquema.py` (o texto de cada objeto como o SQLite o guardou, com a migração de origem num comentário ao lado), nunca editado à mão; `test_esquema_base` (`tests/test_db.c`) confere que um banco do base e um da cadeia inteira têm o mesmo `sqlite_schema` byte a byte, as mesmas colunas, índices, chaves estrangeiras e linhas, e que a mesma importação dá o mesmo nos dois. Um banco de versão abaixo de 50 continua pela cadeia.

## 3. O modelo

### O cargo e o escopo

Tudo o que se estuda pertence a exatamente um cargo, de chave `<edital>/<cargo>` (por exemplo, `concordia-2026/analista-gestao-administrativa`). O app mostra um cargo de cada vez: o **ativo** (`configuracao.cargo_ativo`, o "edital em estudo"); quem estuda dois troca o edital em estudo nas Configurações, e os dados de um nunca aparecem no outro. O banco separa os cargos de dois jeitos:

- **Pela chave do item.** A chave de um item começa pela do cargo (`<cargo>/<matéria>/<assunto>/<tópico>`). Um material é do cargo do seu `material.item`; uma nota e uma questão, do cargo do item principal (`nota_item`, `questao_item`). O cargo de uma chave é o começo dela até a segunda barra.
- **Pela coluna `cargo`.** O cronograma inteiro, `sessao_foco`, `bateria`, `simulado`, `observacao`, `observacao_etapa` e `etapa_plano` moram em tabelas `<nome>_todos`. No cronograma, a chave dos dias é `(cargo, data)`, e as tabelas filhas descem com ela, inclusive as de progresso.

O nome de cada uma dessas 18 tabelas (`crono_dia`, `crono_bloco`, `bateria`, `simulado`, `observacao`...) é uma **visão de escopo**: as mesmas colunas, só as linhas de `cargo = (SELECT cargo FROM v_escopo)`, e o `cargo` no fim. `v_escopo` tem uma linha e é a fonte única do cargo em uso, o ativo: toda visão de dados de estudo passa por ela, de modo que nenhuma junção cruza o plano de um cargo com o de outro. `v_mudanca` e `v_pedido` mostram o banco inteiro. Sem cargo ativo, as visões ficam vazias. Leia pelas visões de escopo; gravar é nas `_todos`, com o cargo explícito, e isso só a API faz.

- **Ler outro cargo sem trocar o ativo:** `db_use_cargo` muda só a conexão: copia as visões como TEMP (uma visão TEMP com o mesmo nome esconde a do banco) e põe um `v_escopo` TEMP com o cargo escolhido; as outras conexões não veem nada. É o que faz o `--edital CARGO` da ferramenta.
- **Trocar o ativo:** `db_set_active_cargo` (a operação `edital ativar`), numa transação, que entra no diário; um cargo que não foi importado é recusado. Escrever `cargo_ativo` por `db_set_setting` é recusado. A importação do edital faz do primeiro cargo importado o ativo.
- **O cargo de um arquivo.** Todo formato (menos o edital, que traz o dele) aceita na raiz `"cargo": "<edital>/<cargo>"`. Sem ele, vale o cargo da primeira chave citada que diz o cargo; sem nenhuma, o ativo; sem ativo, o arquivo é recusado. A importação grava no cargo do arquivo e recusa, com o código `edital`, o que ele cita de outro cargo.

Algumas tabelas são do banco inteiro, de propósito: `edital`, `cargo`, `configuracao`, `pedido`, `mudanca`, `youtube`, `notificacao`, as do assistente, os registros de importação (`crono_plano`, `material_lote`, `nota_lote`, `ia_lote`) e os vocabulários. As chaves de material, nota, questão, discursiva, bateria, simulado e observação também valem no banco inteiro: reusar a de outro cargo é recusado com o código `edital`.

### As famílias de tabelas

| Família | Tabelas | Chaves e ligações |
|---|---|---|
| Edital | `edital`, `cargo`, `item` | `cargo.chave` = `<edital>/<cargo>`, → `edital` em cascata; `item.chave` é o caminho, → `cargo` e → `pai` em cascata, `ordem` entre irmãos; `questoes` e `valor_centesimos` na matéria. A importação do edital recria o cargo, com os itens |
| Árvore gravada | `item_arvore`, `item_ancestral`, `questao_ancestral` | mantidas por gatilhos em `item` e `questao_item` (seção 9) |
| Edital: o estudado e a tela | `estudo`, `marcacao` (visão), `estudo_desmarcado`, `abertura` | presas à chave do item, sem chave estrangeira; o estudado (`estudo`) vem do plano (`plano` = 1) e do agente |
| Cronograma: o plano | `crono_plano`, `crono_dia_todos`, `crono_bloco_todos`, `crono_bloco_item_todos`, `crono_tarefa_todos` (os objetivos), `crono_bloco_material_todos`, `crono_bloco_bateria_todos`, `crono_bloco_discursiva_todos`, `crono_bloco_origem_todos`, `crono_bloco_descarte_todos`, `crono_dia_versao_todos` | `crono_plano` tem uma linha por importação que mudou algo; as filhas descem do bloco em cascata; itens, materiais, baterias e discursivas são citados pela chave, sem chave estrangeira; `crono_dia_versao` guarda o conteúdo que cada importação tirou de um dia |
| Cronograma: o andamento | `crono_bloco_feito_todos`, `crono_tarefa_feito_todos`, `crono_bloco_andamento_todos` (conta pronta), `crono_bloco_sujo` (a fila) | presas a `(cargo, data, bloco)` mais a tarefa, sem chave estrangeira |
| Vocabulários | `crono_tipo`, `crono_unidade`, `material_tipo`, `nota_tipo`, `questao_origem`, `questao_dificuldade` | são dado, não código: o app lê nome e ícone daqui; um valor novo é uma migração |
| Materiais | `material_lote`, `material`, `material_feito`, `youtube` | `youtube` é o cache (título, canal, miniatura), que dois materiais do mesmo vídeo dividem |
| Notas | `nota_lote`, `nota`, `nota_item`, `nota_versao`, `nota_imagem`, `nota_revisao`, `nota_favorita`, `nota_leitura` | até 30 itens por nota, um principal; revisão, favorita e leitura presas à chave da nota |
| Questões | `ia_lote`, `texto_base` (+ `texto_base_imagem`), `questao`, `alternativa`, `questao_item`, `questao_versao`, `questao_imagem`, `questao_marcada`, `tentativa` | até 8 itens por questão, um principal (o lugar dela no acervo) |
| Baterias e simulados | `bateria_todos` + `bateria_questao` + `bateria_discursiva`, `simulado_todos` + `simulado_questao` + `simulado_discursiva`, `simulado_sessao`, `simulado_resposta`, `simulado_rascunho` | `simulado_questao` congela a matéria e o valor da questão na importação; uma sessão aberta por simulado |
| Marcações | `tinta_traco` | os traços do marca-texto e do lápis do dono nas questões, por escopo (`bateria:<chave>`, `simulado:<sessão>`, `pratica:<questão>`), com os pontos em binário (do app: cada ponto preso a uma letra do texto em que foi feito); só o app lê e grava, e não entram no diário |
| Discursivas | `discursiva`, `discursiva_criterio`, `discursiva_item`, `discursiva_resposta`, `discursiva_rascunho`, `discursiva_marcada`, `discursiva_correcao`, `discursiva_correcao_criterio`, `discursiva_apontamento` | a resposta do dono nunca muda; a correção é do agente |
| Observações | `observacao_todos`, `observacao_etapa_todos`, `etapa_plano_todos` | o lote → `ia_lote`; uma etapa declarada por lote; o plano de etapas (de 1 a 4, com o início e o fim) também vai com o lote, e o do lote mais recente vale (`v_etapa_plano`) |
| Personalização | `personalizacao_catalogo`, `personalizacao` | o catálogo fechado e os valores por camadas (o dono e o agente, no edital e no global) |
| Ficha do edital | `cargo_ficha` | presa à chave do cargo |
| Pedidos | `pedido` | a fila dos pedidos ao agente (seção 8) |
| Notificações | `notificacao` | os avisos dos agentes, com o histórico (seção 8) |
| Assistente de IA | `agente_ia`, `agente_ia_janela`, `assistente_conversa`, `assistente_turno`, `assistente_evento` | o agente registrado e a conversa do chat (seção 8) |
| Diário | `mudanca` | `id` (o cursor), `instante`, `ator`, `cargo`, `dominio`, `chave`, `acao`, `detalhe` (seção 8) |
| Preferências | `configuracao` | as do app e as do banco (`cargo_ativo`, `app_aberto`) |
| Histórico | `sessao_foco_todos` | o cronômetro antigo, que o app não tem mais: alimenta as colunas `*_foco` das visões |
| Contas prontas | `resumo_*`, `nota_cobertura` | derivadas, mantidas por gatilho (seção 9); nunca se escrevem à mão |

As entidades centrais. A linha cheia é uma chave estrangeira; a tracejada é uma ligação só pela chave, sem chave estrangeira, de propósito.

```mermaid
erDiagram
    edital ||--|{ cargo : "cargos"
    cargo ||--|{ item : "árvore"
    item ||..o| marcacao : "chave"
    item ||..o{ estudo : "chave"
    cargo ||..o{ crono_dia_todos : "cargo"
    crono_plano ||--o{ crono_dia_todos : "escreveu"
    crono_dia_todos ||--o{ crono_bloco_todos : "blocos"
    crono_bloco_todos ||--o{ crono_tarefa_todos : "objetivos"
    crono_bloco_todos ||--o{ crono_bloco_item_todos : "cobre"
    item ||..o{ crono_bloco_item_todos : "chave"
    crono_bloco_todos ||..o| crono_bloco_feito_todos : "concluído"
    crono_bloco_todos ||--o{ crono_bloco_bateria_todos : "cita"
    bateria_todos ||..o{ crono_bloco_bateria_todos : "chave"
    item ||..o{ material : "chave"
    material ||..o| material_feito : "estudado"
    nota ||--|{ nota_item : "itens"
    item ||..o{ nota_item : "chave"
    nota ||--o{ nota_versao : "versões"
    nota ||..o{ nota_revisao : "revisões"
    texto_base |o--o{ questao : "comenta"
    questao ||--|{ questao_item : "itens"
    item ||..o{ questao_item : "chave"
    questao ||--o{ alternativa : "letras"
    bateria_todos ||--|{ bateria_questao : "questões"
    questao ||--o{ bateria_questao : "em"
    simulado_todos ||--|{ simulado_questao : "questões"
    questao ||--o{ simulado_questao : "em"
    simulado_todos ||..o{ simulado_sessao : "sessões"
    simulado_sessao ||--o{ simulado_resposta : "rascunho"
    questao ||..o{ tentativa : "respostas"
```

**Definição e progresso.** Cada família tem duas partes:

- A **definição** é o que os agentes escrevem: o edital, o plano, os materiais, as notas, as questões, as discursivas, as baterias, os simulados e as observações (nos materiais, também o cadastro do dono pelo app). Só a importação a grava: ela valida o arquivo inteiro e grava numa transação.
- O **progresso** é o que o dono faz. Só o app o grava, preso às chaves e sem chave estrangeira, para que a cascata de uma reimportação não o leve. A exceção é o estudado dos tópicos, que vem do plano (pelo banco) e do agente.

O estudado de um item que saiu do edital fica guardado e é ignorado. Uma ligação de questão a um item que não existe mais não conta em nenhum item, e a questão cujo item principal saiu aparece em `v_questao_sem_item`. O material fica no item mais próximo acima que ainda existe. `verificar` conta as notas, os materiais e as questões que perderam o item.

**Escala.** A árvore do edital e as contas das respostas são gravadas, mantidas por gatilho (seção 9), para que as leituras não refaçam a árvore nem varram todas as respostas a cada vez: num banco de um milhão de respostas, a semana do Cronograma, a Evolução e a aba Questões leem em dezenas de milissegundos. O banco não roda `ANALYZE`; onde o planejador sem estatísticas começaria pela tabela grande, um `CROSS JOIN` fixa a ordem.

## 4. O que o próprio banco garante

O esquema recusa o que não cabe: tipos, datas, faixas, chaves. As regras do plano são da importação (`src/db/db_importar*.sql`): o passado, o `conflito` com o `escrito_em` e o progresso do dono. As regras de quem faz o quê são do C, como quem avança um pedido.

- **Tipos e formatos.** As 104 tabelas são `STRICT`, então o tipo de cada coluna é conferido; 69 são `WITHOUT ROWID`. As 35 com rowid são as de id inteiro (as respostas, os lotes, os pedidos, o diário, os turnos do assistente), as de linha grande (texto, imagem, JSON: `nota`, `questao`, `youtube`, as versões), `bateria_todos`, `simulado_todos` e `resumo_virada`. Datas são texto `AAAA-MM-DD`, e instantes, `AAAA-MM-DD HH:MM:SS`, em hora local; os `CHECK` só aceitam datas que existem (`date(x) IS x`) e chaves de minúsculas, dígitos e hífen (as de item com `/`). Pontos e dinheiro são inteiros: centésimos de ponto e centavos.
- **Regras entre colunas** (`CHECK`): a questão `real` tem banca, ano e órgão; a `gerada` não tem dado de prova; a `adaptada` tem fonte; a `validada` tem `validacao` e `validada_em`. Um bloco adicional não tem horário, nota nem objetivo. Meta e unidade vêm juntas. O pedido `concluido` tem cargo, o `erro` tem mensagem, e o PDF mora em `arquivos/editais/<sha256>.pdf`.
- **Unicidade parcial** (índices únicos com `WHERE`): um bloco principal por dia, um item principal por nota e por questão, uma sessão aberta por simulado, um pedido aberto por PDF e uma tentativa por questão numa sessão.
- **Gatilhos (220).** 50 `diario_*` gravam o diário; 7 mantêm a árvore gravada (`item_arvore_*`, `questao_ancestral_*`) e recusam mover um item; 85 mantêm as contas prontas (`resumo_*`, `nota_cobertura_*`); 70 mantêm o andamento e a conclusão dos blocos (a fila `crono_bloco_sujo`); e os de guarda recusam mudar ou apagar uma linha do diário (`mudanca_imutavel`, `mudanca_permanente`) ou uma resposta (`tentativa_imutavel`, `tentativa_permanente`) e apagar um pedido (`pedido_permanente`).
- **O diário.** Cada mudança no que o dono estuda grava uma linha na mesma transação da escrita. O `id` só cresce e serve de cursor (`mudancas --desde N`, a `revisao` do envelope). Numa importação os gatilhos calam (`diario_quieto()`), e a importação grava uma linha por objeto do resultado: reimportar 200 itens iguais não grava nada (seção 8).
- **Tentativas imutáveis.** Cada resposta é um evento novo: repetir não sobrescreve, e só a dificuldade percebida se grava depois. `certa` é calculada contra o gabarito da versão que o dono viu (`versao`). O treino recusa a resposta a uma versão que já mudou, e o simulado grava as tentativas na entrega. Uma sessão resetada (`descartada_em`) sai das visões, mas as tentativas dela ficam.
- **Lápides.** Material, nota, questão, discursiva, bateria e simulado nunca são apagados de verdade. Excluir grava `excluido_em` e `excluido_lote`, o arquivo que apagou (num material, nulo quando foi o dono pelo app). Um arquivo escrito antes da exclusão não traz o registro de volta, e o progresso fica.
- **Versões.** `nota_versao` guarda cada versão substituída de uma nota, inteira (as imagens ficam em `nota_imagem`, pela faixa de versões); `questao_versao`, todas as versões, a atual inclusive, com o `motivo` quando o gabarito ou o formato mudam depois de haver tentativas (o estado e a validação mudam sem versão nova); `crono_dia_versao`, o que cada importação tirou de um dia. `crono_plano`, `material_lote`, `nota_lote` e `ia_lote` dizem quem importou o quê e quando.
- **Congelados**, recusados pela importação (`protegido`): o conjunto de uma bateria depois da primeira tentativa nela; o conjunto e a duração de um simulado depois da primeira sessão; um texto-base depois que uma questão com tentativas o cita; uma observação, que não se reescreve.
- **O estudado vem do plano e do agente** (migração 64): o bloco de estudo (`teoria`, `leitura`) concluído marca os tópicos dele em `estudo` com `plano` = 1, por gatilho, e a marca sai quando nenhum bloco concluído a sustenta mais; o agente marca e desmarca pela ferramenta (`topico marcar`, `topico desmarcar`), com `plano` = 0, e a desmarcação dele fica em `estudo_desmarcado`. O app só mostra.
- **O progresso é do dono.** Só o app grava o andamento do cronograma, `material_feito` e o cadastro de materiais do dono, `nota_revisao`, `nota_favorita`, `nota_leitura`, `tentativa`, `questao_marcada`, `tinta_traco` (as marcações nas questões), as respostas e os rascunhos das discursivas, as sessões e as respostas de simulado, a camada do dono na personalização e as preferências; o cancelamento de um pedido também é do dono. O agente conclui apenas os objetivos com `"conclui": "agente"` e o bloco sem itens. A importação que tiraria do plano um bloco ou uma tarefa com progresso é recusada.

## 5. As visões e os indicadores

As `v_*` são o contrato estável, para os agentes e para as telas. O app lê as mesmas visões (ou a mesma função da biblioteca de dados), então o que o agente conta é o que o dono vê. Colunas só são acrescentadas, no fim. "Hoje" é `(SELECT hoje FROM v_virada)`, nunca `date('now')`. Nenhuma visão depende das funções do programa, então um `sqlite3` de fora abre todas. As colunas estão em `mentoria-agente esquema --visoes`, e o que cada uma responde, em [analise.md](analise.md). As marcadas *interna* servem ao app e não são contrato: podem mudar sem aviso.

| Família | Visões |
|---|---|
| Escopo e calendário | `v_escopo`, `v_virada` (a virada do dia e o `hoje`), `v_preparacao` (o primeiro dia) |
| Edital e tópicos | `v_item`, `v_topico`, `v_topico_partes` (o andamento do tópico estudado em partes), `v_contato`, `v_falta_estudar`, `v_nunca_planejado` |
| Cronograma | `v_crono_dia_json` (o dia no formato do arquivo, para ler, mudar e importar de volta), `v_bloco`, `v_bloco_item_todos` (*interna*), `v_bloco_materia`, `v_bloco_topico`, `v_dia`, `v_atrasado`, `v_andamento_materia`, `v_andamento_semana`, `v_ritmo` |
| Tempo | `v_tempo_estudo`, `v_tempo_estudo_dia` (o de cada dia), `v_bloco_tempo`; `v_tempo` e as colunas `*_foco` são o histórico do cronômetro antigo |
| Materiais | `v_material` (com o `json` do registro), `v_material_grupo` (*interna*: as contas da aba por grupo e tipo), `v_material_materia`, `v_material_topico`, `v_material_por_estudar` |
| Notas | `v_nota` (com o `json`), `v_nota_item`, `v_revisao_item`, `v_cobertura_notas`, `v_nota_leitura` |
| Questões e acerto | `v_questao` (com o `json`), `v_questao_local`, `v_questao_sem_item`, `v_tentativa`, `v_questao_para_rever`, `v_questao_item`, `v_item_questao`, `v_acervo`, `v_acerto_semana`, `v_ponto_critico` |
| Baterias e simulados | `v_bateria`, `v_bateria_primeira`, `v_simulado`, `v_simulado_sessao`, `v_simulado_resposta`, `v_simulado_materia`, `v_meta_simulado` |
| Discursivas | `v_discursiva`, `v_discursiva_resposta`, `v_discursiva_apontamento`, `v_discursiva_feita`, `v_bateria_discursiva`, `v_simulado_discursiva`, `v_simulado_sessao_discursiva` |
| Evolução | `v_consistencia`, `v_sequencia`, `v_observacao`, `v_etapa`, `v_etapa_plano` |
| Banco inteiro | `v_mudanca`, `v_pedido`, `v_ficha`, `v_notificacao`, `v_personalizacao` |
| Assistente de IA | `v_agente_ia`, `v_assistente_turno`, `v_assistente_evento` (as três *internas*: o contrato são as operações) |

**Indicadores.** Cada número tem uma definição só, e a tela e a ferramenta leem a mesma fonte. Só contam as questões validadas e vivas; as suspensas, anuladas e excluídas ficam fora dos números, com as tentativas guardadas.

| Número | Como se conta | Onde |
|---|---|---|
| acerto | a primeira tentativa de cada questão, em treino ou simulado. Por item, a questão conta em todo item a que pertence (os ligados a ela e os acima deles); por matéria e no edital, questões distintas (a ligada a dois tópicos de uma matéria conta uma vez nela) | `v_questao_item`, `v_item_questao`, `v_acervo`, `v_acerto_semana` |
| repetições | à parte, nunca no acerto | `v_tentativa` (`NOT primeira`) |
| questões feitas e respostas | questões distintas com alguma tentativa; e as tentativas. Os nomes não se trocam em lugar nenhum | `feitas` e `tentativas` (ou `respostas`) em `v_questao_item`, `v_acervo`, `v_consistencia` |
| resultado da bateria | a primeira tentativa de cada questão feita **nela**: responder de novo dentro de uma bateria não muda o resultado dela | `v_bateria_primeira`, somada em `v_bateria` |
| questões do dia e do bloco | as das baterias dos blocos que não são adicionais, e as que já têm resposta (a meta manual de um objetivo não entra) | `v_consistencia.questoes_bateria*`, `v_dia`, `v_bloco` |
| tempo de estudo | a duração do material marcado como estudado (no dia da marcação; sem duração, nada), cada resposta de treino até 10 min, cada simulado entregue e não resetado e o tempo de escrita de cada discursiva respondida fora de simulado, até 2 horas | `v_tempo_estudo`; o dia em `v_tempo_estudo_dia` (e `v_consistencia.segundos_estudo`), o bloco em `v_bloco_tempo` (cada entrada num bloco só), os 7 dias de estudo antes de hoje em `v_ritmo.horas_estudo_7d` |
| nível e sequência | o nível do dia, de 0 a 4 (o calendário da Evolução): 0 sem estudo (nem bloco concluído, nem tempo de estudo, nem questão de bateria feita, nem resposta, nem nota revisada: marcar um tópico não é estudo); com o plano cumprido inteiro, 3, ou 4 com três horas de estudo ou mais; com algum estudo, 2 (metade dos blocos do dia ou hora e meia de estudo) ou 1. Os três números são os limiares padrão da personalização (`meta.consistencia.*`). A sequência: os dias seguidos com nível acima de 0; a atual é a do dia ou, com o dia ainda em 0, a da véspera | `v_consistencia`; `v_sequencia` é a linha de hoje |
| meta do simulado | `meta.simulado.centesimos` da personalização, por edital; sem nenhuma camada, 9,50 de 10 | `v_meta_simulado` |
| etapa | só a que o agente declarou nas observações; sem declaração, "não declarada" | `v_etapa` |
| dia de estudo | vira em `dia_vira_as` (à meia-noite sem a preferência) | `v_virada` |
| amostra mínima | 30 primeiras tentativas no acerto de um período; 8 questões da matéria na semana; 5 primeiras tentativas num ponto crítico | `amostra_suficiente` de `v_acerto_semana` e de `v_ponto_critico` |

O **impacto** de um ponto crítico, em centésimos de ponto, é (1 − acerto) × o valor da questão da matéria × as questões esperadas do item (as da matéria repartidas pelos tópicos, vezes os tópicos do item); as faixas alto (50 ou mais), médio (20 ou mais) e baixo são provisórias, a calibrar com o uso.

## 6. Como ler, e por que não escrever por fora

Para ler, nesta ordem de preferência:

1. **As operações da ferramenta**, em camadas: o `resumo`, as listas e o detalhe por chave ([ferramenta.md](ferramenta.md)). O JSON delas sai do SQLite, sobre as visões.
2. **`mentoria-agente sql "SELECT …"`.** Uma instrução só, até 200 linhas (`--maximo` vai a 5000), 4 MB e cerca de 1 s de trabalho. Três travas a protegem: `PRAGMA query_only`, o autorizador (só `SELECT` e leitura, os `PRAGMA` que só leem, nada de `ATTACH`, `readfile`, `writefile` nem `load_extension`) e um teto de trabalho (`db_select_sandbox`).
3. **`sqlite3 -readonly`**, de preferência numa cópia: `mentoria-agente copia` devolve o caminho de uma. Com o WAL, ler com o app aberto é seguro.

`estado` mostra a versão do esquema, o app aberto (a marca `app_aberto`) e a última cópia automática. Ensaios levam sempre `--banco` com um arquivo temporário ou com a cópia; sem ele, toda operação age no banco do dono.

**As funções do programa.** Cada conexão registra oito funções:

- `youtube_id(link)` e `link_problema(link)` (as regras de link dos materiais), `arquivo_problema(caminho, imagem)` (a regra dos arquivos citados por uma nota), `markdown_imagens(markdown)` (as imagens que um markdown mostra, pelo parser do app), `palavras(texto)` e `contem(texto, busca)` (a busca sem caixa nem acento das leituras da ferramenta) são `SQLITE_DIRECTONLY`: valem só em instrução direta, nunca numa visão, num `CHECK` ou num gatilho. Por isso o esquema não depende delas.
- `ator_atual()` (o ator das escritas da conexão: `dono`, `agente` ou `app`) e `diario_quieto()` (1 enquanto uma importação ou uma migração roda) são `SQLITE_INNOCUOUS`: os gatilhos do diário as chamam.

**Nunca escreva por fora da API.**

- Um `sqlite3` de fora não tem `ator_atual` nem `diario_quieto`: toda escrita numa tabela com gatilho do diário falha com `no such function`.
- As tabelas de definição sem gatilho do diário aceitam a escrita, mas ela pula o que só a importação confere (o passado, o `conflito`, o progresso do dono) e não entra no diário: o app aberto nem fica sabendo.
- O `sqlite3` deixa as chaves estrangeiras desligadas por padrão: uma linha órfã deixada por fora impede a migração seguinte.
- Uma transação de escrita aberta segura a trava: o app enfileira as gravações do dono e, passado 1 s, avisa que o banco está em uso.

Os caminhos de escrita são os da ferramenta:

- `importar` grava o arquivo inteiro numa transação; com `--lote`, vários arquivos numa transação só, com um ponto de salvamento por arquivo. `validar` percorre o mesmo caminho e desfaz tudo no fim.
- `dia definir` é o `importar` restrito a cronogramas. `bloco mover` e `bloco remover` montam o dia a partir de `v_crono_dia_json` e o importam; `cronograma deslocar` e `cronograma realocar` montam todos os dias que mudam (também de `v_crono_dia_json`) e os importam num lote, com a conferência lida antes do fim dele (e o lote desfeito com `--simular`); `objetivo concluir` monta um arquivo `concurseiro-conclusoes` e o importa.
- Os pedidos (`pedido assumir`, `concluir`, `falhar`), `edital ativar`, `topico marcar`, `bloco concluir`, `atualizar`, `avisar` e as notificações chamam funções `db_*` transacionais.

Com `--revisao N`, a escrita sai com 4 se o dono ou o app gravaram depois de N. Os códigos de falha de uma importação estão em [conteudo/README.md](conteudo/README.md#o-que-a-importação-devolve).

## 7. As tabelas, coluna a coluna

Todas são `STRICT` (o tipo de cada coluna é verificado). As de chave de texto são `WITHOUT ROWID`. Datas são texto `AAAA-MM-DD` e datas com hora são `AAAA-MM-DD HH:MM:SS`, em hora local; os `CHECK` só aceitam datas que existem no calendário.

**`edital`** — um edital publicado.

| Coluna | Tipo | |
|---|---|---|
| `chave` | texto, PK | chave do edital (`concordia-2026`) |
| `orgao`, `numero`, `banca` | texto | `Município de Concórdia (SC)`, `001/2026`, `FEPESE` |
| `publicado_em`, `prova_em` | data | publicação e data da prova |
| `prova_confirmada` | 0 ou 1 | 1 quando a banca confirmou a data; 0 (padrão) = `prova_em` é a data provável |
| `fonte` | texto | de onde o edital veio (nome do PDF, endereço) |
| `nota` | texto ou NULL | observação geral do edital |

**`cargo`** — um cargo de um edital, com a árvore dele em `item`.

| Coluna | Tipo | |
|---|---|---|
| `chave` | texto, PK | `<edital>/<cargo>`: `concordia-2026/analista-gestao-administrativa` |
| `edital` | texto | → `edital.chave` (apagar o edital apaga os cargos) |
| `nome` | texto | `Analista de Gestão Administrativa` |
| `requisito`, `vagas`, `carga_horaria` | texto ou NULL | como no edital |
| `vencimento_centavos` | inteiro ou NULL | 0 a 1.000.000.000 |
| `nota_minima_centesimos` | inteiro ou NULL | nota mínima de aprovação em centésimos de ponto (500 = 5,00) |

**`item`** — o conteúdo programático: uma árvore por cargo. No topo ficam as matérias da prova; abaixo delas, os assuntos e subitens. Um item sem filhos é marcável.

| Coluna | Tipo | |
|---|---|---|
| `chave` | texto, PK | `<cargo>/<matéria>/.../<item>`: começa pela chave do pai (ou do cargo, nas matérias) |
| `cargo` | texto | → `cargo.chave` (apagar o cargo apaga os itens) |
| `pai` | texto ou NULL | → `item.chave`; NULL nas matérias |
| `ordem` | inteiro | posição entre os irmãos, como no arquivo (0, 1, 2...) |
| `nome` | texto | como no edital |
| `nota`, `icone` | texto ou NULL | observação do edital (num assunto de estudo, a marca do agrupamento: roteiro, regra 3); nome do ícone ([icones.txt](icones.txt)) |
| `questoes`, `valor_centesimos` | inteiro ou NULL | questões na prova e valor de cada uma; os dois juntos ou nenhum |

Índices: `item_cargo (cargo, pai, ordem)` (matérias e filhos de um cargo, em ordem) e `item_pai (pai, ordem)`.

**`estudo`** — uma linha por parte de cada volta: `item`, `volta` (1 a 20), `parte` (1 a 20), `partes` (1 a 20, mesmo total na volta), `concluido_em` e `plano` (1 = bloco concluído, 0 = agente). PK `(item, volta, parte)`, sem chave estrangeira, presa à chave do tópico para sobreviver à reimportação. O tópico inteiro é a parte 1 de 1. Estudar de novo é outra volta, não revisão. O total refeito segue o bloco de teoria ou leitura mais recente da volta (as partes acima dele saem).

**`marcacao`** — visão dos tópicos com alguma volta completa: `item`, `concluido_em` (a data da primeira volta completa) e `voltas` (quantas completas). Cada volta termina na data de sua última parte. Gatilhos INSTEAD OF mantêm a escrita antiga: inserir marca a primeira volta inteira; apagar tira todo o estudo do tópico. A migração 64 converte `marcacao` e `estudo_parte` antigos na primeira volta e marca o estudo dos blocos já concluídos.

**`v_topico_partes`** — a volta mais recente quando dividida em partes, com `volta`, partes feitas, total e última data. Pode estar completa; a interface só a mostra em andamento quando faltam partes. `crono_bloco_item_todos.volta` é nula para a primeira volta; `v_crono_dia_json` explicita a parte 1 de 1 nos blocos de estudo, inclusive ao exportar o dia.

**`estudo_desmarcado`** — a última desmarcação do agente de cada tópico: `item` (PK) e `em` (o instante local). O plano não marca o tópico de novo pelos blocos concluídos até ela; `topico marcar` tira a linha.

**O estudado que o plano dá** (migração 64): `v_estudo_plano_todos` (interna) diz, de todos os cargos, o que cada bloco de estudo (`teoria`, `leitura`) concluído dá a cada tópico (o citado direto, com a parte; os tópicos de um assunto citado, inteiros), sem as conclusões até a desmarcação. A fila `estudo_sujo` recebe os tópicos de um bloco que conclui, reabre, muda de instante ou de tipo e o tópico que entra, sai ou muda de parte ou de volta num bloco concluído (um bloco ainda não concluído não refaz nada); o gatilho dela lê uma vez o que o plano diz do tópico (`estudo_plano_agora`, a tabela de trabalho, vazia fora dele) e o refaz: as marcas `plano` = 1 que nada sustenta saem, as que faltam entram e o total de cada volta segue o bloco de estudo mais recente dela, sem tocar nas marcas do agente.

**`abertura`** — itens com filhos abertos ou fechados no Edital (as matérias, na lista, e os assuntos e tópicos dentro delas): `item` (texto, PK) e `aberto` (0 ou 1). Mesma regra da marcação. Item sem registro é um que a pessoa ainda não abriu nem fechou: a tela decide (a matéria começa fechada).

**Tempo de estudo** (sem cronômetro: o tempo sai do que foi feito): `v_tempo_estudo` tem uma linha por coisa feita, no dia de estudo dela (`origem`, `chave`, `sessao`, `instante`, `dia`, `segundos`, `item`, `bateria`): `material` (a duração de um material marcado como estudado, no dia da marcação; sem duração conhecida não entra), `questao` (os segundos de cada resposta de treino: baterias e treino livre, até 10 minutos por resposta: mais que isso é o app aberto sem uso) e `simulado` (o tempo de cada sessão entregue e não resetada; as respostas dela não entram de novo). `v_bloco_tempo` (`data`, `bloco`, `segundos`) dá o de cada bloco do plano, com as mesmas entradas, cada uma num bloco só: o material estudado conta no bloco do dia de estudo em que foi marcado que o cita, a resposta de treino no bloco do dia dela que cita a bateria, a entrega do simulado no bloco do dia dela que cita o simulado; se dois blocos do dia citam a mesma coisa, conta no primeiro (na ordem do dia). O que foi feito noutro dia conta no dia, não no bloco, e a soma dos blocos de um dia nunca passa do tempo do dia. A tela (o bloco e o dia no Cronograma, a Evolução) e os agentes leem estas.

**`sessao_foco`** — o histórico das sessões de foco do cronômetro antigo (o app não grava mais nela, e as visões que a leem, como `v_dia.minutos_foco_dia` e `v_bloco.segundos_foco`, seguem valendo para o passado). Cada intervalo contínuo de foco (de iniciar ou retomar até pausar, encerrar ou fechar o app, e também até ligar a sessão a outro bloco ou concluir o bloco em foco): `id`, `inicio`, `fim` (data e hora), `segundos` (0 a 604800, o tempo medido, que não é necessariamente `fim − inicio`: o relógio pode ter sido ajustado) e `bloco_data`, `bloco` (o bloco do cronograma ligado ao intervalo, que pode ser de outro dia; os dois NULL = sessão sem bloco; uma atividade adicional nunca recebe foco). Uma sessão conta no dia de estudo em que começou (com `dia_vira_as` em 04:00, a das 23h50 e a das 00h30 são do mesmo dia). Índices em `inicio` e em `(bloco_data, bloco)`.

**`configuracao`** — pares `chave` → `valor` (texto). O app guarda ali as preferências: `tema` (`sistema`, `claro` ou `escuro`), `escala` (porcentagem inteira, de 50 a 300), `reduzir_movimento` (`0` ou `1`), `edital_questoes_feitas` (`0` esconde as colunas das questões feitas e do acerto no Edital; sem ela, aparecem), `menu_recolhido` (`1`: o menu em trilho, como o dono deixou), `procurar_atualizacoes` (`0` desliga a busca e a instalação automática das versões novas, `docs/versoes.md`; sem ela, ligada) e `dia_vira_as` (a hora em que o dia de estudo vira, `HH:MM` de `00:00` a `11:59`; sem ela, `00:00`: um instante antes dela conta para o dia anterior, no "hoje" do app, na importação de cronogramas, no dia de uma sessão e nas visões); valor estranho é ignorado (`db_set_setting` recusa um `dia_vira_as` fora do formato). `cargo_ativo` é do banco, definido pela importação, e `app_aberto` também (a marca de fechamento sujo, em "Abertura, migrações e cópias de segurança"). `tutorial_visto` é o instante em que o tutorial da primeira abertura foi concluído (sem ela, ele aparece), `tutorial_visto.completo` o do tour completo (o instante, ou `ignorado`: sem ela, a bússola o oferece) e `tutorial_visto.<módulo>` (`cronograma`, `edital`, `notas`, `questoes`, `materiais`, `simulados`, `evolucao`, `configuracoes`) o do tutorial de cada módulo, e `tutorial_hoje` só existe no banco de exemplo embutido (o dia que ele trata como hoje).

### Cronograma

O plano de estudo de cada dia, escrito pelos agentes ([conteudo/plano.md](conteudo/plano.md)). A **definição** (`crono_plano`, `crono_dia`, `crono_bloco`, `crono_bloco_item`, `crono_tarefa`, `crono_bloco_origem`, `crono_bloco_material`, `crono_bloco_descarte`, `crono_dia_versao`) só é escrita pela importação; o **progresso** (`crono_tarefa_feito` e, no histórico, o bloco de `sessao_foco`) pelo app, e o objetivo que só o agente conclui pela importação de conclusões (que também o reabre), e `crono_bloco_feito` pelo banco, quando os itens do bloco terminam, ou pelo agente, no bloco sem itens (abaixo), preso às chaves `(data, bloco, tarefa)` e sem chave estrangeira, como as marcações do edital: sobrevive à reimportação. As chaves são estáveis (`data` + a chave do arquivo), nunca ids gerados; a exceção é `crono_plano.id`, que é só histórico.

| Tabela | Colunas | |
|---|---|---|
| `crono_tipo` | `chave` (PK), `ordem`, `nome`, `icone`, `descricao` | os tipos de bloco: `teoria`, `leitura`, `questoes`, `revisao`, `simulado`, `correcao`, `discursiva` (a escrita), `outro` (nome e ícone que o app mostra; um tipo novo é uma migração) |
| `crono_unidade` | `chave` (PK), `singular`, `plural` | as unidades de meta: `questoes`, `paginas`, `artigos`, `aulas`, `cartoes`; só `questoes` entra em contas |
| `crono_plano` | `id` (PK), `chave`, `autor` (`claude`, `codex`, `gemini` ou `dono`), `escrito_em`, `importado_em`, `nota` | uma linha por importação que mudou algo: o histórico de quem planejou o quê e quando |
| `crono_dia` | `data` (PK), `plano` (→ `crono_plano`), `titulo`, `nota` | existe = o dia tem plano (sem blocos = folga planejada); `plano` é a importação que escreveu o conteúdo atual |
| `crono_bloco` | `data` (→ `crono_dia`, em cascata), `chave`, `ordem`, `tipo` (→ `crono_tipo`), `titulo`, `inicio` (`HH:MM` ou NULL), `minutos` (5 a 600), `principal`, `adicional` (0 ou 1), `nota`, `objetivo` (linhas separadas por `\n`), `simulado` (a chave do simulado que o bloco cita, ou NULL) | PK `(data, chave)`; um principal por dia no máximo (índice único parcial); uma adicional não tem horário, nota nem objetivo |
| `crono_bloco_item` | `data`, `bloco` (→ `crono_bloco`, em cascata), `item`, `ordem`, `parte` e `partes` (a parte do tópico que o bloco estuda, 1 a `partes`, e o total, 2 a 20; as duas NULL = o tópico inteiro) | PK `(data, bloco, item)`: o que o bloco cobre do edital (chave completa de matéria, assunto ou tópico), sem chave estrangeira para `item`; índice em `item` |
| `crono_bloco_material` | `data`, `bloco` (→ `crono_bloco`, em cascata), `material`, `ordem` (0 a 99) | PK `(data, bloco, material)`: os materiais que o bloco cita (chave de material, sem chave estrangeira); índice em `material` |
| `crono_tarefa` | `data`, `bloco` (→ `crono_bloco`, em cascata), `chave`, `ordem`, `texto`, `meta` (1 a 1000 ou NULL = caixa de marcar), `unidade` (→ `crono_unidade`, junto com `meta`), `item` (um dos itens do bloco), `descricao`, `icone`, `cor`, `conclui` (`dono` ou `agente`), `pedido` (1 a 2000, pode ter quebra de linha, ou NULL) e `acao` (1 a 32, ou NULL), os dois só com `conclui = 'agente'` (o pedido que o app manda ao agente quando o dono clica no objetivo e o nome do botão) | PK `(data, bloco, chave)`: os objetivos do bloco |
| `crono_bloco_origem` | `data`, `bloco` (→ `crono_bloco`, em cascata), `origem_data`, `origem_bloco`, `ordem` | o bloco de hoje ou de um dia passado que este retoma (replanejamento); índice em `(origem_data, origem_bloco)` |
| `crono_bloco_descarte` | `data`, `bloco` (PK), `plano`, `motivo` | a decisão de não fazer um bloco de hoje ou de um dia passado |
| `crono_dia_versao` | `data`, `substituida_por` (PK), `plano`, `conteudo` (JSON) | o conteúdo que cada importação tirou de um dia, no formato do arquivo: nada do que um plano disse se perde |
| `crono_bloco_feito` | `data`, `bloco` (PK), `concluido_em`, `por` (`auto`, `agente` ou `dono`), `nota` (até 300: o que o agente disse ao concluir) | bloco concluído: `auto` pelos itens, `agente` o bloco sem itens (`bloco concluir`), `dono` a conclusão manual de bancos antigos |
| `crono_bloco_andamento` | `data`, `bloco` (PK), `itens`, `feitos`, `aguardando`, `agente`, `ultimo_em` | o andamento dos itens de cada bloco que tem itens (conta pronta): `aguardando` são as discursivas enviadas sem correção; `agente`, os objetivos do agente por fazer; `ultimo_em`, quando o último item feito terminou |
| `crono_tarefa_feito` | `data`, `bloco`, `tarefa` (PK), `quantidade` (1 a 9999; caixa = 1), `atualizado_em`, `por` (`dono` ou `agente`), `nota` (o aviso do agente ao concluir: até 1000, markdown) | quanto foi feito de cada tarefa (sem linha = nada) |

**Visões de análise** (contrato estável para os agentes: colunas só são acrescentadas, por migração; descritas em [analise.md](analise.md)): `v_virada` (o dia de estudo de agora), `v_crono_dia_json` (cada dia no formato do arquivo, para ler, mudar e importar de volta), `v_item`, `v_bloco`, `v_bloco_materia`, `v_bloco_topico`, `v_contato`, `v_topico`, `v_falta_estudar`, `v_nunca_planejado`, `v_dia`, `v_andamento_materia`, `v_andamento_semana`, `v_tempo`, `v_atrasado`, `v_ritmo` e `v_topico_partes` (o andamento de cada tópico com alguma parte estudada, `chave`, `feitas`, `partes`, `ultima`). Elas seguem as regras da tela: o progresso do dia conta só os blocos que não são adicionais, e as questões do dia e do bloco são as das baterias ligadas a eles (os indicadores, na seção 5).

**A conclusão do bloco**. Os **itens** de um bloco (`v_bloco_item_todos`: `tipo`, `chave`, `feito_em`, `aguardando`) e quando cada um conta como feito:

| Item | Vem de | Feito quando |
|---|---|---|
| `material` | `crono_bloco_material` | o material está estudado (`material_feito`) |
| `bateria` | `crono_bloco_bateria` | todas as questões da bateria têm resposta (`resumo_bateria`) e as discursivas dela estão feitas (as enviadas sem correção deixam o item em `aguardando`); `feito_em`, a última |
| `discursiva` | `crono_bloco_discursiva` | uma resposta dela tem correção do agente, ou é a curta respondida (conferida, certa ou errada); enviada sem correção, `aguardando` |
| `simulado` | `crono_bloco.simulado` | uma sessão entregue e não descartada |
| `nota` | as notas de revisão do bloco de tipo `revisao` (as vivas dos tópicos dele, como a tela) | revisada no dia do bloco ou depois (o dia pela virada, `v_virada`) |
| `objetivo`, `objetivo_agente` | `crono_tarefa` (o do dono; o que só o agente conclui, `conclui` `agente`) | a quantidade feita (`crono_tarefa_feito`) chega à meta (1 na caixa); `feito_em`, a última mudança |

`crono_bloco_andamento_todos` guarda a conta de cada bloco com itens; os gatilhos das tabelas de onde os itens vêm (o plano, os materiais e o estudado, as baterias e o resumo delas, as respostas e correções das discursivas, as sessões de simulado, as revisões e as notas, a árvore e a virada, os objetivos e o feito deles) põem o bloco na fila `crono_bloco_sujo`, e um gatilho só, nela, refaz o andamento e a conclusão: com todos os itens feitos, grava `crono_bloco_feito` (`por` `auto`, `concluido_em` = o último `feito_em`); com um item que deixa de estar feito, apaga. O bloco sem itens só conclui pelo agente (`db_set_crono_block_done`, a operação `bloco concluir`, com `por` `agente` e a `nota`), que recusa o bloco com itens. `v_bloco` ganha no fim `itens`, `itens_feitos`, `itens_aguardando`, `concluido_por` e `itens_agente` (os objetivos do agente por fazer; a coluna `agente` do andamento), e as situações `aguardando_correcao` (o passado com todos os itens feitos ou à espera da correção) e `aguardando_agente` (o mesmo, com algum objetivo do agente por fazer), que não são atraso.

### Materiais

Os materiais de estudo ligados aos itens do edital ([conteudo/materiais.md](conteudo/materiais.md)). A **definição** (`material`, `material_lote`) é escrita pela importação (agentes) e pelo cadastro do app (dono); o **progresso** (`material_feito`) só pelo app, preso à chave do material e sem chave estrangeira; `youtube` é **cache** (o que o YouTube disse de um vídeo ou lista, buscado uma vez e guardado enquanto algum material o citar). Um material nunca é apagado de verdade: excluir (pelo app ou por `"apagar": true` num arquivo) marca `excluido_em`, a lápide. Assim um arquivo escrito antes da exclusão não traz o material de volta, e o "Desfazer" do app só limpa a marca, com o progresso.

| Tabela | Colunas | |
|---|---|---|
| `material_tipo` | `chave` (PK), `ordem` (única), `nome`, `icone`, `singular`, `plural`, `descricao` | os tipos: `video` (Vídeo, `circle-play`), `pdf` (PDF, `file-pdf`), `legislacao` (Legislação, `scale-balanced`: lei, decreto, resolução, súmula, no site oficial ou em PDF), `outro` (Outro, `paperclip`: página na web, planilha, áudio); `singular` e `plural` são os rótulos de contagem ("1 vídeo", "2 PDFs"). Um tipo novo é uma migração |
| `material_lote` | `id` (PK), `chave`, `autor` (`claude`, `codex`, `dono`), `escrito_em`, `importado_em` (`escrito_em <= importado_em`), `nota` | uma linha por importação que mudou algum material: o histórico, como `crono_plano` |
| `material` | `chave` (PK, kebab-case até 64), `item`, `tipo` (→ `material_tipo`), `titulo` (1 a 120), `link` (1 a 2000), `youtube` (→ `youtube`, só com `tipo = 'video'`), `segundos` (1 a 359999 ou NULL = sem duração), `descricao` (1 a 300, pode ter `\n`, ou NULL), `ordem` (1 a 999 ou NULL), `autor`, `lote` (→ `material_lote`; NULL = o dono, pelo app, e então `autor = 'dono'`), `criado_em`, `alterado_em` (`criado_em <= alterado_em`), `excluido_em` (a lápide), `excluido_lote` (→ `material_lote`: o arquivo que apagou; NULL = o dono, pelo app) | `item` é a chave completa de um item do edital (matéria, assunto ou tópico), sem chave estrangeira: a ligação sobrevive à reimportação. Índice em `item` |
| `material_feito` | `material` (PK), `estudado_em` | existe = estudado. Sobrevive à reimportação e à lápide |
| `youtube` | `id` (PK: vídeo de 11 caracteres ou lista de 12 a 64, `[A-Za-z0-9_-]`), `lista` (= o id não tem 11), `dados` e `imagem` (`buscar`, `ok`, `ausente`), `tentativas`, `proxima_em`, `buscado_em`, `titulo` e `canal` (do oEmbed), `miniatura_de` (o vídeo da miniatura: o próprio, num vídeo; o primeiro da lista), `miniatura` (BLOB: bytes JPEG como vieram, 4 B a 1 MiB, começando por `FF D8 FF`) | o cache, uma linha por vídeo ou lista (dois materiais do mesmo vídeo usam a mesma). `dados = 'ok'` ⇔ há título; `imagem = 'ok'` ⇔ há miniatura. Tabela com rowid: a miniatura fica no fim da linha |

Ordem dentro de um grupo (na tela e nas visões): a posição do item no edital, depois `ordem` (as sem ordem por último), `criado_em` e `chave`.

**Visões** (o mesmo contrato das do cronograma; só os materiais vivos do cargo ativo; a tela lê as mesmas, então o que o agente conta é o que o dono vê; colunas em [conteudo/materiais.md](conteudo/materiais.md)): `v_material` (um por material, com o grupo, o assunto, a origem, o cache do YouTube, a duração, o material no formato do arquivo e `proprio`, o PDF feito pelo agente, desde a migração 63), `v_material_materia` (por matéria), `v_material_topico` (cobertura por tópico) e `v_material_por_estudar`. O grupo de um material é o próprio item ou, se ele saiu do edital numa reimportação, o item mais próximo acima dele que ainda existe.

`v_material` é uma consulta só, que o SQLite abre dentro de quem a lê: o filtro de quem lê chega à tabela pelo índice. Um material pela chave custa uma busca, e uma matéria inteira, a faixa das chaves dela: as telas dizem a faixa junto com a matéria (`v.materia = M AND v.item >= M AND v.item < M || '0'`, as chaves dos itens começam pela da matéria), e a visão não percorre o cargo. Quem lê a visão não precisa de `count(*) OVER ()`: a janela obriga o SQLite a montar a visão inteira antes da primeira linha.

### Notas

As notas de revisão: texto em markdown ([conteudo/markdown.md](conteudo/markdown.md)) escrito pelos agentes e ligado aos itens do edital, com imagens ([conteudo/notas.md](conteudo/notas.md)). A **definição** (`nota`, `nota_item`, `nota_imagem`, `nota_versao`, `nota_lote`) só é escrita pela importação; o dono lê. O **progresso** (`nota_revisao`, `nota_favorita`) só pelo app, preso à chave da nota e sem chave estrangeira. Nada se perde: mudar uma nota guarda a versão anterior inteira (texto, itens e imagens), e apagar deixa a lápide (`excluido_em`), como nos materiais.

| Tabela | Colunas | |
|---|---|---|
| `nota_tipo` | `chave` (PK), `ordem` (única), `nome`, `icone`, `descricao` | os tipos: `base` (Nota-base, `book-open`), `resumo` (Resumo de revisão, `list-check`), `dificuldade` (Nota de dificuldade, `triangle-exclamation`), `comparacao` (Comparação, `right-left`), `legislacao` (Legislação, `gavel`), `simulado` (Nota de simulado, `clipboard-check`), `vespera` (Revisão de véspera, `hourglass-end`); `descricao` diz para que cada um serve. Um tipo novo é uma migração |
| `nota_lote` | `id` (PK), `chave`, `autor` (`claude`, `codex`, `dono`), `escrito_em`, `importado_em`, `nota` | uma linha por importação que mudou alguma nota, como `material_lote` |
| `nota` | `chave` (PK, kebab-case até 64), `tipo` (→ `nota_tipo`), `titulo` (1 a 120), `markdown` (1 a 500 000 caracteres), `versao` (1, 2...), `autor`, `lote` (→ `nota_lote`; NULL só com `autor = 'dono'`, para quando o app editar notas), `criado_em`, `alterado_em`, `excluido_em` (a lápide), `excluido_lote` (→ `nota_lote`) | `versao` sobe a cada mudança do conteúdo: tipo, título, markdown, itens ou imagens. Tabela com rowid: a linha passa de uma página |
| `nota_item` | `nota` (→ `nota`), `item`, `ordem` (0 a 29), `principal` (0 ou 1) | PK `(nota, item)`: os itens do edital da versão atual (matéria, assunto ou tópico, pela chave completa, sem chave estrangeira: a ligação sobrevive à reimportação); um principal por nota (índice único parcial; a importação exige exatamente um); índice em `item` |
| `nota_versao` | `nota`, `versao` (PK `(nota, versao)`), `tipo`, `titulo`, `markdown`, `itens` (a lista no formato do arquivo, em JSON), `autor`, `lote`, `alterado_em` | cada versão que uma importação substituiu, inteira; `alterado_em` é quando a nota ganhou aquele conteúdo (ou voltou da lápide com ele) |
| `nota_imagem` | `nota`, `nome`, `desde` (PK `(nota, nome, desde)`), `ate`, `tipo` (`png` ou `jpeg`), `largura`, `altura` (1 a 4096 px, como o decodificador do programa leu), `bytes` (BLOB, 8 B a 2 MiB, com a assinatura do tipo) | as imagens pelo nome que o markdown usa (`![legenda](nome.png)`); a linha vale das versões `desde` a `ate` da nota (`ate` NULL = vale na atual; um nome é uma imagem só na versão atual): a imagem que não muda entre versões é uma linha só, e a que muda ou sai fica guardada |
| `nota_revisao` | `id` (PK), `nota`, `versao` (a que o dono leu), `revisada_em` | cada "Marcar como revisada" do dono; índice em `(nota, revisada_em)`. Sobrevive à reimportação e à lápide |
| `nota_favorita` | `nota` (PK), `favoritada_em` | existe = favorita |

**Visões** (o mesmo contrato das outras; a tela lê as mesmas; colunas em [conteudo/notas.md](conteudo/notas.md)): `v_nota` (cada nota viva cujo item principal é do cargo ativo, com o lugar dela no edital, o tamanho, as revisões, a favorita e o `json` para ler, mudar e importar de volta), `v_nota_item` (as ligações das notas de `v_nota`), `v_revisao_item` (por item do cargo ativo: as notas que tratam dele e as revisões do dono nelas, o "Revisado N×" do edital) e `v_cobertura_notas` (o que falta: tópicos sem nota, estudados ou não, e notas nunca revisadas). Uma nota cobre o próprio item e, se ele é um assunto, os itens abaixo dele; ligada à matéria inteira, cobre só a matéria (como os blocos e os materiais). As revisões de uma nota apagada depois continuam contando para os itens dela: a revisão aconteceu. As revisões contam pelos itens atuais da nota.

### Questões, baterias e simulados

O banco de questões (múltipla escolha ou certo/errado, ligadas aos itens do edital), as baterias (conjuntos ordenados de questões, ligados a um bloco do cronograma), os simulados (prova com tempo, nota pela regra do edital) e as observações do agente na Evolução (formatos abaixo, guia em [conteudo/questoes.md](conteudo/questoes.md)). A **definição** (`ia_lote`, `texto_base`, `questao`, `alternativa`, `questao_item`, `questao_versao`, `bateria`, `bateria_questao`, `simulado`, `simulado_questao`, `observacao`) só é escrita pela importação; o **progresso** (`tentativa`, `questao_marcada`, `simulado_sessao`, `simulado_resposta`) só pelo app, preso às chaves e sem chave estrangeira para as definições. Nada se perde: mudar uma questão guarda uma versão nova (`questao_versao` tem todas, a atual inclusive) e a tentativa guarda a versão que o dono viu; apagar deixa a lápide (`excluido_em`), como nas notas e nos materiais; e uma tentativa **nunca muda nem sai** (dois gatilhos recusam; só a dificuldade percebida se grava depois).

| Tabela | Colunas | |
|---|---|---|
| `questao_origem` | `chave` (PK), `ordem` (única), `nome`, `descricao` | as origens: `real` (Prova real), `adaptada` (Adaptada), `gerada` (Gerada por IA), `usuario` (Do dono); a `descricao` diz o que cada uma exige. Uma origem nova é uma migração |
| `questao_dificuldade` | `chave` (PK), `ordem`, `nome` | `facil`, `media`, `dificil` (Fácil, Média, Difícil): a estimada da questão e a percebida da tentativa |
| `ia_lote` | `id` (PK), `formato` (`questoes` ou `observacoes`), `chave`, `autor`, `escrito_em`, `importado_em`, `nota` | uma linha por importação que mudou algo, como `nota_lote` |
| `texto_base` | `chave` (PK), `titulo` (1 a 120), `markdown` (1 a 20 000), `autor`, `lote`, `criado_em`, `alterado_em` | o texto que várias questões comentam; não muda depois que uma questão com tentativas o cita |
| `questao` | `chave` (PK), `formato` (`multipla` ou `certo_errado`), `enunciado` (markdown, até 20 000), `texto_base` (→ `texto_base`), `gabarito` (`A` a `E`, ou `certo`/`errado`), `explicacao` (markdown), `dificuldade`, `origem`, `banca`, `ano`, `orgao`, `cargo`, `prova`, `numero`, `fonte`, `estado` (`candidata`, `validada`, `suspensa`, `anulada`), `validacao`, `validada_em`, `versao`, `autor`, `lote`, `criado_em`, `alterado_em`, `excluido_em`, `excluido_lote` | `CHECK`s do esquema: a `real` tem banca, ano e órgão; a `gerada` nunca tem banca, ano, órgão, cargo, prova, número nem fonte; a `adaptada` tem fonte; a `validada` tem `validacao` e `validada_em`. `versao` sobe a cada mudança do **conteúdo**; estado e validação mudam sem versão nova |
| `alternativa` | `questao`, `letra` (PK `(questao, letra)`, `A` a `E`), `texto`, `explicacao` | as da versão atual; a explicação diz por que está certa ou errada (a correção do treino mostra cada uma) |
| `questao_item` | `questao`, `item` (PK `(questao, item)`), `ordem` (0 a 7), `principal` | os itens do edital que a questão cobre (chave completa, sem chave estrangeira: sobrevive à reimportação do edital); o principal é o lugar dela no acervo (índice único parcial; é o primeiro da lista no arquivo) |
| `questao_imagem`, `texto_base_imagem` | `questao` (ou `texto_base`), `nome` (PK com ele), `tipo` (`png` ou `jpeg`), `largura`, `altura`, `bytes` (até 2 MiB, com a assinatura do tipo) | as imagens da versão atual; os nomes vão no `conteudo` da versão |
| `questao_versao` | `questao`, `versao` (PK), `formato`, `gabarito`, `conteudo` (JSON canônico), `motivo`, `autor`, `lote`, `alterado_em` | todas as versões; `motivo` diz por que o gabarito ou o formato mudou (obrigatório quando já havia tentativas). Tabela com rowid (o conteúdo passa de 1 KB, e sem rowid cada linha ocuparia uma página de transbordo quase vazia); `crono_dia_versao_todos` também |
| `bateria` | `chave` (PK), `titulo`, `objetivo`, `autor`, `lote`, `criado_em`, `alterado_em`, `excluido_em`, `excluido_lote` | uma bateria; o conjunto de questões não muda depois da primeira tentativa nela |
| `bateria_questao` | `bateria`, `questao` (PK), `ordem` (1 a 100, única na bateria) | as questões em ordem |
| `simulado` | `chave` (PK), `titulo`, `cargo` (o ativo na importação), `prevista_em`, `duracao_min` (10 a 600), `minimo_centesimos` (a nota mínima do cargo na importação), `autor`, `lote`, `criado_em`, `alterado_em`, `excluido_em`, `excluido_lote` | o conjunto e a duração não mudam depois da primeira sessão |
| `simulado_questao` | `simulado`, `questao` (PK), `ordem` (1 a 300, única), `materia`, `valor_centesimos` | a matéria (chave completa) e o valor da questão do edital **na importação**: a nota de uma sessão nunca muda por uma reimportação do edital |
| `observacao` | `chave` (PK), `tipo` (`situacao`, `atencao`, `avanco`, `recomendacao`, `conclusao`, `outro`), `data`, `texto` (markdown, até 8000), `base` (o que foi analisado), `acao`, `dia`, `autor`, `lote`, `importado_em`, `titulo`, `icone`, `cor`, `largura` (o desenho da caixa) | registro: não se reescreve |
| `tentativa` | `id` (PK), `questao`, `versao` (a que o dono viu), `numero` (1 = a primeira da questão, em qualquer contexto; único com a questão), `resposta` (`A` a `E`, `certo`, `errado`), `certa` (calculada na hora contra o gabarito **daquela versão**), `segundos` (0 a 86 400), `dificuldade` (a percebida: a escolhida antes de responder vem na mesma transação, `db_add_attempt`; a de depois, `db_set_attempt_difficulty`), `contexto` (`treino` ou `simulado`), `bateria`, `sessao`, `respondida_em` | cada resposta é um evento; repetir não sobrescreve. Um simulado grava as tentativas na entrega (`sessao`); o treino, na hora, e recusa a resposta a uma versão que já mudou (um agente mexeu na questão com a tela aberta) |
| `questao_marcada` | `questao` (PK), `marcada_em` | existe = marcada para revisão |
| `personalizacao` | a meta do simulado é a chave `meta.simulado.centesimos` ([conteudo/personalizacao.md](conteudo/personalizacao.md)) | a nota que o dono quer nos simulados do cargo, de 0 a 10 (sem ajuste, 9,50); `db_load_simulado_goal` e `db_set_simulado_goal` (a camada do dono) |
| `simulado_sessao` | `id` (PK), `simulado`, `iniciada_em`, `limite_em`, `entregue_em`, `entregue_por` (`tempo` ou `entrega`), `acertos`, `erros`, `brancas`, `nota_centesimos`, `maximo_centesimos`, `minimo_centesimos`, `versao_calculo`, `segundos`, `descartada_em`, `pausada_em` e `pausa_segundos` (a pausa do dono: ao continuar, `limite_em` avança o tempo pausado; `segundos` não conta as pausas) | uma sessão aberta por simulado (índice único parcial); entregue, congela a nota, o máximo e o mínimo da época e a versão da regra que a calculou (1: acertos × valor da matéria, sem penalidade); **descartada** (o dono resetou o simulado, `db_simulado_discard`), sai das visões e o simulado volta a pendente, mas nada se apaga: as respostas e as tentativas ficam. Simulado entregue e não resetado não abre sessão nova (`db_simulado_start` recusa); a sessão que venceu com o app fechado é entregue na abertura, no próprio limite e pelo ator `app` (`db_simulado_deliver_overdue`; a pausada não vence) |
| `simulado_resposta` | `sessao`, `questao` (PK), `resposta` (NULL = em branco), `versao`, `marcada` ("voltar aqui"), `segundos`, `atualizada_em`, `dificuldade` (a sentida: `facil`, `media`, `dificil` ou NULL) | o que está marcado numa sessão, **sem correção**; a entrega copia a dificuldade para a tentativa |

**Cronograma:** um bloco cita materiais e baterias (campos opcionais do formato do cronograma): `crono_bloco_material` (`data`, `bloco`, `material`, `ordem`: PK `(data, bloco, material)`, em cascata com o bloco; sem chave estrangeira para `material`) e `crono_bloco_bateria` (`data`, `bloco`, `bateria`, `ordem` 0 a 99: PK `(data, bloco, bateria)`, em cascata com o bloco; sem chave estrangeira para `bateria`). A ligação bateria → bloco é só essa: uma fonte, que a reimportação do dia reescreve (`v_bateria.bloco_data` e `.bloco` mostram o primeiro bloco que a cita).

**Visões** (o mesmo contrato das outras: colunas só são acrescentadas; a tela lê as mesmas, então o que o agente conta é o que o dono vê; colunas em [conteudo/questoes.md](conteudo/questoes.md)): `v_questao` (cada questão viva do cargo ativo, com o local no edital, o resumo das tentativas, a marcação e o `json` no formato do arquivo), `v_questao_local`, `v_questao_sem_item` (as que perderam o item principal na reimportação do edital: o agente as corrige), `v_tentativa` (cada tentativa, com `primeira`, `conta`, o dia de estudo e a matéria), `v_questao_para_rever`, `v_questao_item` (por item do edital: as questões no item e abaixo dele e o acerto nas primeiras tentativas), `v_bateria` (o andamento), `v_simulado`, `v_simulado_sessao` (**só as entregues e não descartadas**), `v_simulado_resposta` e `v_simulado_materia` (idem), `v_acerto_semana`, `v_ponto_critico`, `v_observacao`, `v_item_questao` (os pares item × questão), `v_acervo` (o edital inteiro, cada questão uma vez), `v_bateria_primeira` (a primeira tentativa de cada questão em cada bateria), `v_preparacao`, `v_consistencia`, `v_sequencia` e `v_meta_simulado` (os indicadores, na seção 5). O `json` de `v_questao` traz `"imagens"` (nome e arquivo de cada imagem da questão, como em `v_nota`): a ida e volta de uma questão com imagem passa (os bytes continuam em `questao_imagem`).

Regras das contas, iguais nas visões e na tela (o resumo de cada número está nos indicadores, na seção 5): só **conta** a questão `validada` e viva (suspensa, anulada e excluída ficam fora dos números, com as tentativas guardadas); "acerto" é o das **primeiras tentativas**, e as repetições vêm à parte (a memorização não infla o domínio); dentro de uma bateria, a tentativa de uma questão é a primeira feita naquela bateria; uma bateria "feita" é a que tem tentativa em todas as questões. **Amostras mínimas** (abaixo disto o número existe, mas a tela não o desenha como dado): 30 primeiras tentativas no acerto de um período (a Evolução não mostra mais esse cartão; o número fica em `v_tentativa`), 8 questões na matéria na semana por ponto do gráfico (`v_acerto_semana.amostra_suficiente`), 5 primeiras tentativas num ponto crítico (`v_ponto_critico.amostra_suficiente`). O **impacto** de um ponto crítico, em centésimos de ponto, é (1 − acerto) × valor da questão da matéria × questões esperadas do item (as da matéria repartidas pelos tópicos, vezes os tópicos do item); as faixas alto (50 ou mais), médio (20 ou mais) e baixo são provisórias, a calibrar com o uso.

### Discursivas

As questões abertas ([conteudo/discursivas.md](conteudo/discursivas.md)), um domínio ao lado das objetivas, fora do acerto delas. A **definição** (`discursiva`, com a grade em `discursiva_criterio` e os itens em `discursiva_item`, o primeiro o principal) só é escrita pela importação, com versão (o conteúdo muda a versão; o estado e a validação, não) e lápide (`excluido_em`). A **resposta** do dono (`discursiva_resposta`) só pelo app (`db_discursive_answer_add`), e nunca muda: o `texto` (1 a 40 000 caracteres), as `linhas` (a lista JSON do byte em que cada linha da folha começa, como o dono a viu na tela: o agente e a correção contam por elas), os `segundos`, a `versao` da questão que ele viu, o `numero` (a 1ª, a 2ª... resposta à mesma questão) e, na curta, a `conferida` (`certa` ou `errada`, a conferência do app pelas respostas aceitas), a única coisa que muda: o dono a marca à mão quando a conferência errou (`db_discursive_set_checked`, com o instante em `ajustada_em`). A **correção** (`discursiva_correcao`, `discursiva_correcao_criterio`, `discursiva_apontamento`) só pela importação das correções, e troca inteira a cada importação: o veredito, a nota e a máxima em centésimos, o resumo, o documento em markdown, a nota por critério e os apontamentos com o trecho, o `inicio` e o `fim` em bytes do texto (achados na importação a partir do trecho citado).

As visões: `v_discursiva` (as vivas do cargo em uso, com o lugar no edital, as `respostas` e as `pendentes`), `v_discursiva_resposta` (cada resposta com o `estado`: `pendente`, esperando o agente; `conferida`, a curta, certa ou errada no `veredito`, com `ajustada_em` quando o dono a marcou; `corrigida`) e `v_discursiva_apontamento`. Uma resposta grava no diário (domínio `questao`, chave `discursiva-resposta/<id>`, ação `criou`; a marca do dono, `alterou`); uma importação, por objeto (tipo `discursiva` ou `correcao`, no detalhe). O acervo da aba Questões (`db_load_questions_home`) conta as discursivas como questões, somadas às objetivas no mesmo grupo (`DB_SQL_DISC_ACERVO`, `src/db/db_questao.c`): no total, nas origens e nas feitas (com resposta); a curta também no acerto (`graded`/`correct`, pela última resposta); as longas na nota média (`Db_EssayStats`: a nota da última correção em milésimos da máxima; sem nota, o veredito vale 1000, 500 ou 0), fora do acerto. As listas do tópico vêm de `db_load_discursives` com o item (o assunto: as ligadas a ele ou abaixo; o Geral: as presas à matéria).

## 8. O diário, os pedidos, os avisos e o assistente

### O diário de mudanças

A tabela `mudanca` guarda uma linha por mudança no que o dono estuda, gravada na mesma transação da escrita. Serve a três coisas: a sincronização dos agentes (o `id` é o cursor: "o que mudou desde N"), o histórico de estudo (desmarcar vira um evento, não some) e o app aberto (recarregar só o que mudou). Só inclusão: os gatilhos `mudanca_imutavel` e `mudanca_permanente` recusam mudar ou apagar uma linha, e o `id` só cresce (um escritor por vez; nenhuma linha sai).

| Coluna | Tipo | |
|---|---|---|
| `id` | inteiro, PK | o cursor |
| `instante` | data e hora | o relógio local na gravação |
| `ator` | `dono`, `agente`, `app` | o de `ator_atual()`: o ator da conexão (`db_set_actor`; na abertura, `dono` no app e `agente` na ferramenta dos agentes) |
| `cargo` | texto ou NULL | o cargo da mudança; NULL = vale para o banco inteiro (preferências, pedidos) |
| `dominio` | texto | `edital`, `cronograma`, `material`, `nota`, `questao`, `bateria`, `simulado`, `observacao`, `configuracao`, `pedido` |
| `chave` | texto | a chave estável do registro (tabela abaixo) |
| `acao` | texto | um verbo (tabela abaixo) |
| `detalhe` | objeto JSON ou NULL | o que ajuda a entender a linha |

Quem grava e o quê:

| Escrita | Domínio, chave | Ação (detalhe) |
|---|---|---|
| volta inteira (`estudo`, partes = 1) | `edital`, a chave do item | `marcou` (`em`, `volta` a partir da 2ª), `desmarcou`; a do plano, com `"plano": true` |
| parte estudada (`estudo`, partes > 1) | `edital`, a chave do tópico | `marcou_parte` (`volta`, `parte`, `partes`, `em`; também a parte marcada de novo ou levada a outro total), `desmarcou_parte` (`volta`, `parte`); a do plano, com `"plano": true` |
| bloco concluído (`crono_bloco_feito_todos`) | `cronograma`, `data/bloco` | `concluiu` (`em`), `reabriu` |
| objetivo do bloco (`crono_tarefa_feito_todos`) | `cronograma`, `data/bloco/tarefa` | `marcou` (`quantidade`, `por`), `desmarcou` |
| material estudado (`material_feito`) | `material`, a chave | `estudou` (`em`), `desmarcou` |
| cadastro do dono (`material`) | `material`, a chave | `criou`, `alterou`, `apagou` (a lápide), `restaurou` |
| revisão de nota (`nota_revisao`) | `nota`, a chave | `revisou` (`revisao`, `versao`, `em`), `desmarcou` (`revisao`) |
| favorita (`nota_favorita`) | `nota`, a chave | `favoritou`, `desfavoritou` |
| resposta (`tentativa`) | `questao`, a chave | `respondeu` (o diário guarda só `tentativa`; `v_mudanca` monta o resto da tentativa, que é imutável: `certa`, `contexto`, `bateria`, `sessao`); a dificuldade sentida, `alterou` (`tentativa`, `dificuldade`) |
| questão marcada (`questao_marcada`) | `questao`, a chave | `marcou`, `desmarcou` |
| resposta discursiva (`discursiva_resposta`) | `questao`, `discursiva-resposta/<id>` | `criou` (`discursiva`); a conferência e a dificuldade sentida, `alterou` (`discursiva` e `conferida` ou `dificuldade`) |
| discursiva marcada (`discursiva_marcada`) | `questao`, `discursiva/<chave>` | `marcou`, `desmarcou` |
| sessão de simulado (`simulado_sessao`) | `simulado`, a chave | `iniciou` (`sessao`), `concluiu` na entrega (`sessao`, `por`, `nota_centesimos`), `reabriu` no reset (`sessao`) |
| preferência (`configuracao`) | `configuracao`, a chave | `alterou` (`valor`), `apagou`; `cargo_ativo`: `ativou` (`valor`) |
| personalização (`personalizacao`) | `configuracao`, a chave do ajuste | `personalizou` (`alvo`, `por`, `valor`, `motivo`; a volta ao padrão, `padrao: true`) |
| notificação (`notificacao`) | `configuracao`, `notificacao/<id>` | `criou`, `alterou` (`estado`, `versao`) |
| agente registrado (`agente_ia`) | `configuracao`, `agente` | `criou`, `alterou`, `apagou` (`tipo`) |
| turno do assistente (`assistente_turno`) | `configuracao`, `assistente/<id>` | `criou` (`estado`), `alterou` (`estado`, `de`) |
| pedido (`pedido`) | `pedido`, o id | `criou` (`estado`), `alterou` (`estado`, `de`, `cargo`) |
| importação (qualquer formato) | o domínio do tipo do objeto (`edital`, `cargo` e `item` → `edital`; `dia`, `descarte` e `objetivo` → `cronograma`; `texto_base`, `questao`, `discursiva` e `correcao` → `questao`; `ficha` e `personalizacao` → `configuracao`; os outros, o próprio), a chave do relatório | `criou` (novo), `alterou`, `apagou`, `concluiu`, `reabriu` (`tipo`); `igual` e `ausente` não entram |
| `db_journal_add` | o que quem chama disser | `atualizar` (o app aberto recarrega o domínio), `avisar` (o app mostra o texto do detalhe: `db_load_notice` lê o último) ou outro verbo. A ferramenta dos agentes grava `atualizar` com o domínio a recarregar e a chave `tudo` (uma linha por domínio quando é tudo) e `avisar` em `configuracao`, chave `aviso`, com o detalhe `{"texto": "...", "tipo": "info\|sucesso\|alerta"}` (até 200 caracteres); `mostrar` em `configuracao`, chave `tela`, com `{"tela", "alvo", "etapa", "texto", "tipo"}` (`db_load_show` lê o último) |

Os gatilhos ficam quietos durante uma importação (`diario_quieto()`: a importação grava uma linha por objeto do relatório, e não uma por linha de tabela; reimportar um cargo de 200 itens iguais não grava nada) e durante as migrações; a troca do `cargo_ativo` entra sempre. Ficam de fora, de propósito: o rascunho de uma discursiva (`discursiva_rascunho`: a folha que o dono escreve e ainda não enviou; a resposta enviada o apaga), o rascunho das respostas de um simulado aberto (`simulado_resposta`: a entrega grava as tentativas) e a pausa dele, o estado de tela (`abertura`, a marca de aberto do app `app_aberto`), os eventos do assistente (são muitos: o app acompanha pelo maior id) e a leitura das notas (que tem registro próprio, `nota_leitura`). O cargo de cada linha vem do próprio registro (a chave do item, o material, a nota ou a questão pelo item principal, a bateria, o simulado), não da conexão; as discursivas e as notificações levam o cargo em uso.

Leitura: `v_mudanca` (todas as linhas, de todos os cargos), `db_last_change_id`, `db_load_changes` (uma página de até 1000 linhas depois de um id, de todos os cargos, com "há mais") e `db_changed_domains` (sem carregar as linhas: a máscara dos domínios que mudaram depois de um id no cargo em uso ou no banco inteiro, e o último id; um id maior que o último, de outro banco ou de uma cópia restaurada, marca todos os domínios). Para os agentes, a operação `mudancas --desde N`.

```sql
-- O que mudou desde o cursor 1520, em ordem.
SELECT id, instante, ator, cargo, dominio, chave, acao, detalhe FROM v_mudanca WHERE id > 1520
ORDER BY id LIMIT 500;
-- O histórico de uma marcação (marcar e desmarcar são eventos).
SELECT instante, acao, detalhe ->> '$.em' FROM v_mudanca
WHERE dominio = 'edital' AND chave = 'concordia-2026/analista-gestao-administrativa/lingua-portuguesa/morfologia/classes-palavras'
ORDER BY id;
```

### Os pedidos

A tabela `pedido` é a fila dos pedidos ao agente. Em Configurações › Adicionar edital, o dono escolhe o tipo: a **análise de um edital** publicado (`analise_edital`, sempre com o PDF dele) ou um **plano pré-edital** (`plano_pre_edital`: o objetivo e a previsão da prova, com o PDF de um edital anterior opcional). O app mostra o que está no banco e nunca finge processar: só o agente avança os estados ([os fluxos](fluxos.md)).

| Coluna | Tipo | |
|---|---|---|
| `id` | inteiro, PK | o número do pedido (a chave no diário) |
| `tipo` | `analise_edital` ou `plano_pre_edital` | |
| `estado` | `recebido`, `em_andamento`, `concluido`, `erro`, `cancelado` | |
| `arquivo` | texto ou NULL | `arquivos/editais/<sha256>.pdf`, relativo à pasta do banco (CHECK); NULL só num pré-edital sem o edital anterior (os três do arquivo juntos) |
| `sha256` | texto ou NULL | o resumo em hexadecimal minúsculo (64 caracteres) |
| `nome_original` | texto ou NULL | o nome do arquivo que o dono escolheu (até 255 bytes) |
| `parametros` | objeto JSON | os parâmetros do popup, gravados compactos (abaixo) |
| `mensagem` | texto ou NULL | a última coisa que o agente disse: o motivo de um erro (obrigatório), o andamento; uma passagem sem mensagem mantém a de antes, menos a de tentar de novo (`erro` → `em_andamento`), que tira o motivo do erro |
| `cargo` | texto ou NULL | o cargo que a análise importou: só num `concluido`, e obrigatório nele (a proveniência; o selo "Analisado" vem daqui) |
| `criado_em`, `atualizado_em` | data e hora | |

Passagens (`db_request_update`, pelo ator da conexão): o agente leva `recebido` → `em_andamento` → `concluido` (com o cargo, que precisa existir) e `recebido` ou `em_andamento` → `erro` (com o motivo); `em_andamento` de novo dá notícia do andamento, e de `erro` volta a `em_andamento` (tentar de novo; recusado, com o número dele, se o dono já reenviou o mesmo PDF e o outro pedido está aberto). O dono cancela (`recebido`, `em_andamento` ou `erro` → `cancelado`). `concluido` e `cancelado` são finais; um instante antes da última mudança é recusado. Um arquivo só tem um pedido aberto (`recebido` ou `em_andamento`) de cada vez (índice `pedido_aberto`); depois, pode pedir de novo (um pedido sem arquivo não entra nessa regra). Um pedido não se apaga (gatilho `pedido_permanente`). Leitura: `db_load_requests` (do mais novo ao mais velho), `v_pedido` e a operação `pedidos`.

Os parâmetros que o app grava (Configurações, "Configurar análise do edital"):

```json
{"cargo": "Analista de Gestão", "inicio": "2026-11-24", "dias": ["seg", "ter", "qua", "qui", "sex"],
 "tempo": "auto", "rotina": "Trabalho das 8 às 17; estudo à noite."}
```

`cargo` é o que o dono digitou (o cargo que ele vai estudar no edital), `inicio` o primeiro dia de estudo, `dias` os dias da semana em que ele estuda (`seg`, `ter`, `qua`, `qui`, `sex`, `sab`, `dom`), `tempo` é `"auto"` (o agente decide pela rotina) ou `{"semana_minutos": 180, "fim_de_semana_minutos": 300}` (o tempo por dia de semana e por dia do fim de semana) e `rotina` o texto livre dele. O plano pré-edital ("Configurar plano pré-edital") troca o cargo pelo objetivo e traz a previsão da prova (o mês, ou `null` quando o dono não sabe):

```json
{"objetivo": "Polícia Federal", "previsao_prova": "2027-08", "inicio": "2026-11-24",
 "dias": ["seg", "ter", "qua", "qui", "sex"], "tempo": "auto", "rotina": "Trabalho de dia."}
```

O app cria o pedido por `import_request` (`src/import/import.h`, na biblioteca de dados): com um PDF, lê o arquivo (até 64 MB, que começa com `%PDF-`), calcula o SHA-256, grava a cópia atômica (um temporário renomeado) em `<pasta do banco>/arquivos/editais/<sha256>.pdf` (`db_folder`; um banco em memória não tem pasta, e o pedido é recusado) e chama `db_request_create`; sem PDF (só no pré-edital), cria só o pedido. O primeiro passo é público (`import_request_pdf`): o app guarda o PDF, cria o pedido e, com o banco ocupado, põe na fila a cópia guardada (o arquivo, o SHA-256 e o nome original), não o arquivo de origem, que o dono pode mover antes de a fila gravar. O selo "Analisado pelo agente" do edital em Configurações aparece quando há um pedido `concluido` com o `cargo` dele.

### A leitura das notas

`nota_leitura`: a primeira e a última vez que o dono abriu cada nota (`nota`, PK; `primeira`, `ultima`), gravadas por `db_mark_note_opened`. A primeira fica; a última só anda para a frente. Aberta não é revisada: a revisão é a caixa (`nota_revisao`). Não entra no diário de mudanças. `v_nota_leitura` mostra as das notas vivas do cargo em uso.

### As notificações

`notificacao` guarda os avisos dos agentes e o histórico deles: uma linha não sai quando o aviso termina. Os agentes escrevem pelas operações `notificar`, `notificacao atualizar`, `notificacao fechar` e leem por `notificacoes` ([catálogo](operacoes.md#notificações)); nunca por SQL.

- **Identidade.** `id` identifica e `versao` sobe em toda atualização e encerramento. A `chave` opcional (`[a-z0-9-]`, 1 a 64) é única entre todas as ativas, de qualquer cargo (índice parcial): uma chave ativa de outro cargo é recusada.
- **Conteúdo.** `tipo`: `sucesso`, `info`, `alerta`, `erro` ou `processamento`. `titulo` tem 1 a 80 caracteres, `texto` até 240 e `contexto` até 100, em UTF-8 de uma linha (validados pela biblioteca; o SQL também limita os comprimentos). A ação: `acao_rotulo` (até 32) e o destino, `acao_tela`, `acao_alvo` e `acao_etapa`, os mesmos do `mostrar`. `duracao` é de 0 a 3600 segundos (0 fixa o aviso), `progresso` -1 (sem) ou de 0 a 100 e `estimativa` de 0 a 86400 segundos (0, sem).
- **Proveniência.** `cargo` é o escopo em uso na criação, sem chave estrangeira, como no diário; `ator`, quem criou (`agente`, `app` ou `dono`). `criada_em`, `atualizada_em` e `encerrada_em` em hora local; `encerrada_em` só é nulo enquanto a notificação está ativa.
- **Estados.** `ativa`, `dispensada` (o dono fechou), `expirada` (o tempo acabou ou a fila encheu), `acionada` (o dono clicou na ação), `fechada` (o agente encerrou) e `perdida` (anterior à abertura do app). Uma encerrada não reabre. Na abertura, `db_notifications_lose_old` marca como perdidas as ativas de antes, de todos os cargos: nada criado com o app fechado aparece depois. `notificacoes --estado acionada` confere o clique do dono.

`db_notification_save` cria ou substitui pela chave numa transação; a atualização por id confere a versão lida, para não sobrescrever outra mudança. `db_notification_finish` também recebe a versão vista (0: qualquer): o app passa a dele só no fim por tempo, então uma atualização do agente que chega enquanto o aviso sai o deixa ativo, e a releitura o mostra de novo; o que o dono faz (fechar, a ação) vale para qualquer versão. São no máximo 20 ativas por cargo: a criação que passaria do teto expira a mais antiga que não é de processamento; se todas são de processamento, ela é recusada sem mudar o banco. `db_load_notifications` lê as ativas do cargo em uso e as sem cargo, pelo índice parcial; `v_notificacao` mostra o mesmo escopo com todo o histórico.

Cada inclusão e atualização grava no diário (domínio `configuracao`, chave `notificacao/<id>`, ação `criou` ou `alterou`, com o estado e a versão no detalhe), e o vigia do app acorda para reler as ativas. O ator da mudança pode ser outro que o criador. A marca `configuracao.app_aberto`, a mesma do `estado`, diz que o app está aberto; não confirma a entrega.

### O assistente de IA

O assistente de IA integrado ([assistente.md](assistente.md)): o agente registrado é do app e vale para todos os editais; a conversa é de um edital.

- **`agente_ia`**, uma linha só (`id = 1`): o agente que se registrou (`agente registrar`). `tipo` é `claude`, `codex` ou `gemini`; `comando`, o caminho absoluto do executável (1 a 1000); `versao` (até 100); `modelos` e `esforcos`, listas JSON do que a CLI aceita (até 24 cada); `modelo` e `esforco`, o padrão do dono (vazio é o da própria CLI; um valor fora das listas é recusado); `registrado_em`. O último teste de conexão: `teste_em`, `teste_ok` e `teste_mensagem`, os três juntos ou nenhum. O uso: `uso_em` (quando foi lido) e `uso_nota` (o que se sabe quando não há janelas, como no Gemini). `perfil` é `restrito` ou `completo`: as permissões da CLI nos pedidos do chat ([assistente.md](assistente.md#as-permissões)). Um registro novo nasce `restrito` quando a CLI o tem neste sistema (`db_agent_restricted_available`: o Claude Code; o Codex fora do Windows), e o restrito numa CLI sem ele é recusado no registro e na troca. Registrar de novo troca a linha e recomeça o teste e o uso.
- **`agente_ia_janela`**: as janelas de limite lidas da CLI, na ordem (`ordem` de 0 a 7): `nome` ("Janela de 5 horas", "Semanal", "Semanal (Fable)"), `usado` (de 0 a 100 %), `volta_em` (hora local; nulo, não se sabe) e `minutos` (o tamanho; 0, não se sabe). Um turno troca as janelas que a CLI mandou e mantém as outras.
- **`assistente_conversa`**: a sessão da CLI (`sessao`, o id que ela retoma; nulo antes da primeira mensagem), o `tipo` do agente dela e o `cargo` em que ela começou (nulo: sem edital). Cada edital tem a sua: a conversa atual é a do turno aberto; sem ele, a mais nova do cargo em uso, ou, se ele ainda não tem nenhuma, a mais nova de todas quando ela é sem edital, que o primeiro pedido nele adota. Trocar de agente começa outra, e `assistente nova` também (no cargo em uso).
- **`assistente_turno`**: um pedido. `origem` é `chat`, `sugestao` (o cartão de uma sugestão) ou `terminal` (a ferramenta); `pedido` (1 a 20000) e `contexto` (a linha do que o dono via no app, até 2000); `estado` anda de `fila` a `rodando` (com o `pid` do executor e `iniciado_em`) e termina em `concluido`, `erro` (com o `erro`, obrigatório) ou `cancelado`, com `terminado_em`; `modelo` e `esforco` são os do envio; `resposta` (até 200000) é o texto final. Só um turno aberto por vez (`db_assistant_send` recusa outro).
- **`assistente_evento`**: o que o agente fez e disse num turno, na ordem: `texto` (markdown), `ferramenta` (o que ele rodou ou leu, numa linha), `aviso` (uma ferramenta que falhou) e `erro`; até 100000 caracteres por evento (um texto maior segue, inteiro, nos eventos seguintes). O texto que chega aos pedaços continua o último evento do mesmo tipo, até o limite dele.

O diário anota o registro (`configuracao`, chave `agente`: `criou`, `alterou`, `apagou`) e cada mudança de estado de um turno (`configuracao`, `assistente/<id>`, com o estado de antes e o novo); os eventos não entram. As visões `v_agente_ia`, `v_assistente_turno` (com o tipo e a sessão da conversa) e `v_assistente_evento` mostram o mesmo ao `sql`, mas são internas (sem garantia de colunas; [analise.md](analise.md)): o contrato com os agentes são as operações do assistente ([catálogo](operacoes.md#assistente-de-ia)).

## 9. As contas guardadas

A árvore do edital e as contas das respostas, das notas, dos materiais e do plano ficam gravadas, mantidas por gatilho na mesma transação de cada escrita, para que nenhuma leitura refaça a árvore nem varra todas as respostas. São exatas (cada uma é conferida nos testes contra a conta refeita do zero, depois de cada caminho de escrita) e nunca se escrevem à mão.

### A árvore do edital

A árvore muda só na importação do edital, que reescreve o cargo inteiro, pais antes dos filhos. Três tabelas guardam o que as leituras desceriam a cada vez:

| Tabela | Colunas | |
|---|---|---|
| `item_arvore` | `item` (PK), `cargo`, `materia` (o ancestral de nível 1), `assunto` (o de nível 2; NULL na matéria), `nivel` (1 a 9), `pos` (as ordens do caminho, `00000.00003.00001`: a ordem do edital), `rotulo` (os nomes sem a matéria, com ` › `; a matéria: o nome dela), `topico` (sem filhos: o marcável) | uma linha por item |
| `item_ancestral` | `item`, `ancestral` (PK `(item, ancestral)`; índice por `ancestral`), `distancia` (0 = o próprio item) | os itens acima de cada item, e ele mesmo |
| `questao_ancestral` | `ancestral`, `questao` (PK; índice por `questao`) | cada questão com cada item a que ela pertence (os ligados a ela e os acima deles), uma vez cada |

Os gatilhos `item_arvore_*` e `questao_ancestral_*` as mantêm: incluir um item calcula a linha dele pela do pai e soma os pares das questões já ligadas a ele; apagar tira as dele e devolve ao pai o `topico`; renomear refaz o `rotulo` do ramo; uma ligação nova de questão soma os ancestrais do item, e a que sai tira os que nenhuma outra ligação da questão alcança. Mudar a chave, o cargo, o pai ou a ordem de um item é recusado (`a árvore do edital só muda pela importação, que reescreve o cargo`). Não há índice por cargo em `item_arvore`, de propósito: sem estatísticas (o banco não roda `ANALYZE`), o planejador percorreria a árvore inteira do cargo para cada questão.

"O item K e os abaixo dele" é sempre `item_ancestral` (ou `questao_ancestral`), nunca a faixa de chaves: `v_item`, `v_questao_local`, `v_questao_item`, `v_revisao_item`, `v_bloco_topico`, `v_ponto_critico`, `v_tentativa` e `v_bateria` leem a árvore gravada, e as consultas do app também (o acervo de um item, `db_load_questions_of_item`; as notas de um bloco, `db_load_crono_links`). Uma ligação de questão a um item que não existe mais não conta em nenhum item; a questão cujo item principal saiu aparece em `v_questao_sem_item`, que o agente corrige.

`nota.palavras` é o número de palavras do markdown, gravado pela importação das notas, e `v_nota` o mostra sem ler o texto.

### As contas prontas

As tentativas só entram (`tentativa_imutavel` e `tentativa_permanente` recusam mudar e apagar), então as contas sobre elas podem ficar guardadas e ser somadas a cada resposta nova. O mesmo vale para a cobertura e as revisões das notas, os materiais por item e o andamento do plano.

| Tabela | Chave | O que guarda |
|---|---|---|
| `resumo_questao` | `questao` | as tentativas, as certas, a mais recente (`ultima_em`), a de maior número (`ultimo_numero`, `ultima_certa`) e a de número 1 (`primeira_certa`, `primeira_em`; NULL sem ela) |
| `resumo_questao_tempo` | `questao` | os segundos de todas as tentativas da questão, somados (de toda questão, conte ela ou não) |
| `resumo_item` | `item`, `origem` | as questões contadas (validadas e vivas) ligadas ao item ou abaixo dele (`questao_ancestral`), por origem, com as `feitas` (alguma tentativa), as `primeiras` (com a de número 1), as `primeiras_certas`, as `tentativas`, os `acertos` e a `ultima_em` |
| `resumo_item_resposta` | `item` | as questões contadas ligadas ao item ou abaixo dele que têm resposta (`feitas`), as que têm a tentativa de maior número certa (`ultimas_certas`) e os segundos de todas as tentativas delas |
| `resumo_principal` | `item`, `origem` | as questões contadas pelo item da ligação principal (exista ele ou não), com as `feitas`, as `primeiras`, as `primeiras_certas` e as `erradas` (a de maior número errada) |
| `resumo_cargo` | `cargo` | o acervo do edital: cada questão contada com algum item no cargo uma vez, as feitas (com a de número 1), as primeiras certas e as respostas |
| `resumo_bateria` | `bateria` | as questões dela (`bateria_questao`) e a primeira tentativa de cada uma nela (`v_bateria_primeira`) somada: feitas, certas, segundos, a primeira e a última |
| `resumo_resposta` | `cargo`, `semana` | por cargo do item principal da questão e semana de estudo, as respostas das questões contadas: as questões distintas (`questoes`), as `respostas`, as `certas`, as `primeiras`, as `primeiras_certas`, as `ultimas_certas` (as questões cuja tentativa de maior número caiu na semana e é certa) e os `segundos` |
| `resumo_dia` | `cargo`, `dia` | por dia de estudo: as `respostas` (todas) e o treino (`treinos`, `segundos_treino`, até 10 minutos cada), pelo cargo do item principal da questão, e os materiais estudados com duração (`materiais`, `segundos_material`), pelo do item do material |
| `resumo_semana` | `materia`, `semana` | por semana de estudo e matéria (qualquer ligação): as respostas das questões contadas, todas, as primeiras e as de simulado, com as certas |
| `resumo_virada` | (uma linha) | a virada do dia (`v_virada.vira_as`) com que as contas por dia e por semana foram feitas |
| `resumo_simulado_dia` | `cargo`, `dia` | `sessoes` e `segundos` das sessões entregues e não descartadas, pelo cargo do simulado e pela virada do dia; a exclusão do simulado não apaga as entregas |
| `resumo_nota` | `nota` | as revisões que o dono marcou na nota: quantas (`revisoes`), a primeira e a última (`primeira_em`, `ultima_em`) e a versão da mais recente (`versao`; no mesmo instante, a de maior `id`) |
| `nota_cobertura` | `item`, `nota` | a cobertura das notas: cada item ligado à nota e, abaixo de uma ligação a um assunto ou tópico (nível 2 ou mais), cada item dele, uma vez cada; `propria` diz que a nota é ligada ao próprio item. Uma ligação a um item que saiu do edital não cobre nada |
| `resumo_revisao_item` | `item` | as `notas` vivas, as `proprias`, as `revisoes`, as `notas_revisadas`, a `primeira_revisao` e a `ultima_revisao`, pela cobertura; as revisões guardadas contam mesmo com a nota excluída |
| `resumo_nota_lista` | `nota` | o item principal (`principal`; nulo enquanto uma importação troca os itens) e as contagens de `itens` e de `imagens` atuais, que a lista de Notas mostra |
| `resumo_material_item` | `item`, `tipo` | os materiais vivos do item, exista ele no edital ou não: `materiais`, `estudados` (com linha em `material_feito`), `segundos` (dos que têm duração), `segundos_estudados` e `sem_duracao` |
| `resumo_plano_dia` | `cargo`, `dia` | `blocos`, `feitos` e `minutos` dos blocos não adicionais; a conclusão só conta se o bloco existe |
| `resumo_plano_bateria_dia` | `cargo`, `dia` | `questoes`, `feitas` e `certas` das baterias vivas dos blocos não adicionais; uma bateria conta em cada ligação |

O andamento de cada bloco (`crono_bloco_andamento_todos`, com a fila `crono_bloco_sujo`) é a conta pronta do Cronograma, descrita com as tabelas dele. O estudado que o plano dá aos tópicos (`estudo` com `plano` = 1, pela fila `estudo_sujo`) é a do Edital, descrita com `estudo`.

**O cargo de uma chave** é o começo dela até a segunda barra: a chave do cargo tem uma barra só (`edital/cargo`, as duas partes validadas como chave) e a de todo item começa por ela (o `CHECK` de `item`), então "o item está no cargo C" (a faixa `C || '/'` a `C || '0'` das visões) é "o cargo da chave do item é C". Uma chave sem a segunda barra, ou terminada nela, não é de cargo nenhum.

**Quem as mantém** são os gatilhos `resumo_*` e `nota_cobertura_*`: a resposta nova (que lê as contas da questão antes de atualizá-las: a nova passa a ser a última quando não há outra de número maior), a questão que passa a contar ou deixa de contar ou muda de origem, os pares item × questão que entram e saem (uma ligação nova ou desfeita, o item apagado ou recriado pela reimportação do edital), a ligação principal (as respostas mudam de cargo), o conjunto de uma bateria (que refaz a conta dela pela visão), os materiais que entram, saem ou mudam de chave, item, tipo, duração ou exclusão, os estudados, as revisões das notas, a cobertura (uma ligação nova da nota soma os pares dela, uma que sai ou muda refaz os da nota; um item novo, na reimportação do edital, soma os pares das notas ligadas aos ancestrais dele), os itens e as imagens de cada nota, os blocos do plano, a conclusão deles e as ligações a baterias (refazem só os dias afetados; o progresso de um bloco que saiu fica guardado e volta a contar se ele voltar), as entregas de simulado e a virada do dia. Somar vai por `INSERT ... ON CONFLICT`; tirar, por `UPDATE` (o `CHECK` confere a linha proposta do `INSERT` antes do conflito: uma conta negativa seria recusada); a linha que zera sai na hora, e os `CHECK` recusam contagem negativa.

**A virada do dia.** Quando a virada que vale muda (a preferência `dia_vira_as` gravada, trocada ou apagada), `resumo_virada` recebe a nova e o gatilho dela refaz as contas por dia e por semana de todas as respostas, materiais e entregas, na mesma transação: uma passada pelas respostas, uma vez por troca.

**As visões que leem as contas:** `v_questao` (as contas das tentativas), `v_questao_item`, `v_acervo`, `v_bateria`, `v_bloco` (as questões das baterias), `v_acerto_semana`, `v_consistencia` (o estudo e as respostas do dia, pelas contas do plano, das respostas e dos simulados), `v_ritmo` (o tempo de 7 dias), `v_preparacao`, `v_ponto_critico`, `v_revisao_item` (a cobertura e as revisões), `v_tempo_estudo_dia` (`dia`, `segundos`: o tempo de estudo de cada dia, os materiais, o treino e os simulados entregues; `db_study_seconds_on` lê a semana inteira numa consulta), `v_material_grupo` (*interna*: as contas por grupo, o item ou, se ele saiu do edital, o mais próximo acima que existe, e tipo) com `v_material_materia` e `v_material_topico` sobre ela, e as operações `desempenho`, `erros` e `tentativas` da ferramenta (sem período, leem as contas; com `--de`/`--ate`, e por semana ou dificuldade com `--materia`, que as contas não separam, as respostas da janela).

**Como as visões se desdobram.** O SQLite não leva o filtro de quem lê para dentro de uma CTE agrupada, então as visões que se leem por uma linha fazem cada coluna numa subconsulta da própria linha, pelos índices: `v_bloco` e `v_dia` (o foco do dia sai da faixa de `inicio` das sessões, de D `vira_as` a D+1 `vira_as`), `v_simulado` (as questões, as sessões e as matérias do próprio simulado), `v_nota` e `v_material` (o grupo, o tipo, o lote e a favorita da própria linha; quem só conta não lê as páginas do markdown). `v_topico` calcula as colunas de `v_bloco` uma vez por bloco, numa CTE materializada, e `v_contato` começa pelos blocos concluídos. `v_tentativa` junta a questão e o local uma vez, e contar respostas não lê a árvore.

**Os índices que acompanham:** `nota_excluida` (as notas com lápide, para conferir a viva sem ler a linha), `questao_item_principal_item` (as questões de um item pela ligação principal), `nota_cobertura_nota` (os pares de uma nota), `nota_item_principal_cargo` (as notas revisadas por item principal, sem compor o grupo de todas), `simulado_sessao_entrega` (parcial: as últimas entregas), `crono_bloco_bateria_bateria` (os dias ligados a uma bateria) e os de cobertura das listas: `material_busca` (os campos da lista e da busca de Materiais, sem as miniaturas), `youtube_canal` e `nota_lista` (os campos da lista de Notas, sem o markdown).

**As listas da abertura.** A busca de Materiais lê só os campos indexados (`db_load_material_search`), e as linhas que a lista mostra buscam os campos completos (`db_load_material_key`, seção 10). A lista de Notas lê as tabelas direto, pelo índice `nota_lista` e por `resumo_nota_lista`, com os mesmos campos e a mesma ordem de `v_nota` (o caminho do edital dividido entre as notas do mesmo item principal, e o ancestral quando o item principal saiu do edital).

## 10. Materiais por dentro

### No app e na plataforma

As regras que não são do banco, para quem implementa a tela e a plataforma (o banco recebe o resultado delas):

- **Normalizar o link colado** (popup): tira os espaços das pontas (os do Unicode e o BOM); `file://` (ou `file://localhost`) seguido de `/` vira o caminho, com `%XX` decodificado (UTF-8) e, em `/C:/...`, sem a primeira barra; um texto que começa por `www.` (sem espaço) ganha `https://`. Exemplos: `file:///home/ana/%C3%81rea%20de%20trabalho/Lei%2090.pdf` → `/home/ana/Área de trabalho/Lei 90.pdf`; `file:///C:/Users/ana/apostila.pdf` → `C:/Users/ana/apostila.pdf`; `file://servidor/pasta/a.pdf` fica igual (a conferência recusa).
- **Tipo sugerido** pelo link: YouTube → `video` (sempre, sem troca); extensão `pdf` (no caminho do arquivo ou da URL, antes de `?`/`#`) → `pdf`; `mp4 mkv webm mov avi m4v` → `video`; outro `http(s)` ou outro arquivo → `outro`. O dono troca.
- **Acessar** (plataforma): http(s) abre com o link como está. Caminho: confere que o arquivo existe (senão "Arquivo não encontrado: <nome>" e nada abre), recusa programa (a regra da conferência, de novo) e entrega ao sistema: caminho do Windows (letra + `:` ou `\\`) vai como caminho, com as `/` trocadas por `\` e nada codificado (o `ShellExecuteW` abre caminhos, mas não acha o arquivo pela URI `file://` com o UTF-8 em `%XX`: `Ação.pdf` daria "não encontrado"); POSIX vira a URI `file://` + caminho, com cada byte UTF-8 fora de `A-Z a-z 0-9 - . _ ~ /` em `%XX` (maiúsculas; a `\` é caractere do nome, `%5C`). Exemplos: `/home/ana/Área de trabalho/Lei 90.pdf` → `file:///home/ana/%C3%81rea%20de%20trabalho/Lei%2090.pdf`; `C:/Users/ana/Documentos/Ação.pdf` → `C:\Users\ana\Documentos\Ação.pdf`; `\\servidor\pasta\a.pdf` fica igual.

**A busca** lê só chave, título, descrição, origem, tipo e o caminho do edital (`db_load_material_search`), na ordem da lista: os campos de caminho são divididos por item, e uma consulta preparada percorre os materiais de cada item na ordem do índice, sem ordenar todos os textos de todas as matérias. Duração, estudado, dados de edição e miniatura vêm por `db_load_material_key`, com o contrato da linha da matéria (só o tamanho da miniatura; os bytes, sob demanda), sempre no passo de dados do app (`mat_search_step`, nunca na construção do quadro): os resultados de cada texto que cabem na altura da janela, mais dois, e os que a lista virtual construiu sem eles (a folga dela os pede antes de aparecerem). As linhas lidas ficam na arena da busca até a próxima geração. As regras de busca e relevância estão em `src/app/app_mat_search.c`.

### O cache do YouTube

Título, canal e miniatura de cada vídeo ou lista, buscados uma vez e guardados enquanto algum material os cita (`db_youtube_queue`, `db_youtube_store`, `db_youtube_get`). O material excluído continua citando (a lápide: restaurado, volta com a miniatura); o link que muda para outro vídeo e a linha de material que sai de verdade levam junto a linha do cache que ficou sem ninguém (os gatilhos `youtube_sem_material_*`). Uma miniatura tem cerca de 16 KB. A plataforma só faz o GET HTTPS; o app monta as URLs pelo id (nunca pelo link do material, que pode ser `shorts/`, `live/` ou ter parâmetros), traduz o HTTP e grava.

- oEmbed do vídeo: `https://www.youtube.com/oembed?format=json&url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3D<id>`; da lista: `...url=https%3A%2F%2Fwww.youtube.com%2Fplaylist%3Flist%3D<id>`.
- Miniatura: `https://i.ytimg.com/vi/<miniatura_de>/mqdefault.jpg` (320×180); se 404, `hqdefault.jpg` (480×360 com tarja: o app recorta o centro 16:9 ao decodificar).
- Do HTTP ao resultado: 200 com corpo → `DB_FETCH_OK`; 400, 401, 403, 404, 410 → `DB_FETCH_MISSING` (removido, privado, não deixa incorporar, id que não existe); sem rede, tempo esgotado, 429, 5xx, corpo acima do teto (JSON 64 KB, imagem 1 MiB), miniatura que o decodificador recusa → `DB_FETCH_FAILED`. A miniatura 404 vem com uma imagem cinza: o status manda, não o conteúdo.
- O oEmbed é lido pelo SQLite (`json_extract`): título até 300 caracteres e canal até 200, sem caractere de controle; numa lista, o vídeo da miniatura sai de `thumbnail_url`. JSON inválido (um portal de rede que responde HTML com 200) ou que não é UTF-8 conta como falha passageira; JSON sem título aceitável, como "o YouTube não tem". Bytes que não começam por `FF D8 FF` contam como falha passageira (e o `CHECK` da tabela recusa de qualquer jeito).

**Fluxo.** Ao abrir o banco e sempre que outro processo gravou (`db_changed_elsewhere`), o app pede a fila (`db_youtube_queue`, até N itens, dos vídeos e listas de materiais vivos; primeiro o que nunca falhou; pelo índice parcial dos que faltam buscar, `youtube_a_buscar`, e o dos materiais com vídeo, `material_youtube`) e manda os pedidos à plataforma, sem repetir um que já está em andamento. Cada resposta vai a `db_youtube_store`. Quando a fila esvazia com algo adiado, `next_at` diz quando acordar (0% de CPU parado, sem laço). No popup, ao reconhecer um link do YouTube, o app lê o cache (`db_youtube_get`): com as duas partes `ok`, mostra na hora; senão busca o que falta já, ignorando `proxima_em` (é ação do dono), e grava (`db_youtube_store` cria a linha se ela não existe). Uma parte `ausente` é buscada de novo aqui: se o vídeo voltou, a resposta boa vale; a fila nunca refaz `ausente` sozinha, e `ausente` não desfaz o que já está guardado.

**Falhas passageiras:** cada uma soma uma tentativa e adia a próxima em 1, 4, 16, 64, 256, 1024 minutos e depois 1 dia (1440), sempre (`min(1440, 4^tentativas)`); um sucesso zera as tentativas. `DB_FETCH_FAILED` na miniatura já guardada (o decodificador a recusou) descarta os bytes e a busca de novo. Numa lista, a miniatura só é pedida depois do oEmbed, que diz qual é o primeiro vídeo; uma lista sem oEmbed fica sem miniatura.

**Estados** (`v_material.youtube_situacao`): `buscando` (falta alguma parte), `pronto`, `parcial` (uma parte o YouTube não tem: vídeo que não deixa incorporar tem miniatura e não tem oEmbed), `indisponivel` (nenhuma: removido ou privado; link a trocar). Sem miniatura, a prévia é a imagem padronizada do tipo; sem canal, a origem é "YouTube".

### O cadastro do dono

Pelo popup do app (`db_save_material`, `db_delete_material`, `db_restore_material`), com as mesmas regras da importação, conferidas de novo no banco (o que falhar volta como `campo: motivo`, `titulo: o texto está vazio`). A chave é gerada, `dono-AAAAMMDD-HHMMSS` (`-2`, `-3`... no mesmo segundo), e o conteúdo editado passa a ser do dono (`autor = 'dono'`, sem lote); salvar sem mudar nada não muda nada. A edição confere o `alterado_em` de quando o popup abriu: se uma importação mudou ou excluiu o material nesse meio-tempo, nada é gravado e a tela avisa. Excluir deixa a lápide; "Desfazer" devolve o material exatamente como era, com o progresso (só a exclusão feita pelo app; a de um arquivo, não).

## 11. Onde fica cada coisa no código

| O quê | Onde |
|---|---|
| o contrato do módulo: o núcleo (abertura, falhas, relatório de importação, preferências) em `src/db/db.h`, e um cabeçalho por domínio que ele inclui (`db_edital.h`, `db_diario.h`, `db_pedido.h`, `db_crono.h`, `db_material.h`, `db_nota.h`, `db_questao.h`, `db_simulado.h`, `db_evolucao.h`, `db_agente.h`, `db_notificacao.h`, `db_discursiva.h`, `db_assistente.h`) | `src/db/` |
| abertura, papéis, PRAGMAs, migrações, cópia antes de migrar, marca de fechamento sujo, escopo, transações | `src/db/db.c` (que inclui as partes abaixo no fim; tudo vai para a `libmentoria-dados` por `src/targets/mentoria_dados.c`) |
| as migrações e o esquema base | `src/db/db_esquema_<n>.sql`, no vetor `DB_MIGRATIONS`; `src/db/db_esquema_base.sql`, gerado por `scripts/consolidar_esquema.py` |
| a validação e a gravação de cada formato | `src/db/db_importar.sql` (edital), `db_importar_ficha.sql`, `db_importar_cronograma.sql`, `db_importar_materiais.sql`, `db_importar_notas.sql`, `db_importar_questoes.sql`, `db_importar_discursivas.sql`, `db_importar_correcoes.sql`, `db_importar_observacoes.sql`, `db_importar_personalizacao.sql`, `db_importar_conclusoes.sql`; a conferência do JSON e o edital em `db_import.c` |
| o cargo ativo em memória, as marcações, as aberturas | `src/db/db_cargo.c` |
| cronograma; materiais e o cache do YouTube; notas | `src/db/db_crono.c`; `db_material.c`; `db_nota.c` |
| questões, baterias e tentativas; simulados; discursivas | `src/db/db_questao.c`; `db_simulado.c`; `db_discursiva.c` |
| as leituras do Cronograma, do Edital e da Evolução | `src/db/db_evolucao.c`, sobre o esqueleto de `db_load.c` |
| os editais, o cargo ativo e `db_use_cargo` | `src/db/db_editais.c` |
| o diário (ator, funções, leitura, linha avulsa); os pedidos; as notificações; o assistente | `src/db/db_diario.c`; `db_pedido.c`; `db_notificacao.c`; `db_assistente.c` |
| a leitura genérica da ferramenta, o `sql`, os lotes e a cópia | `src/db/db_agente.c` |
| a leitura dos arquivos citados e o despacho por formato | `src/import/import.c` (`import_json`) |
| o SQL das operações da ferramenta | `src/agente/agente_ops.c`, `agente_consultas.c` |
| o banco padrão de cada programa | `src/platform/sdl3/platform_sdl3.c`, `src/platform/agente/platform_agente.c` |
| o app aberto: gerações, a fila das gravações, o edital relido | `src/app/app_data.c` (`app_db_poll`, `app_write`, `app_cargo_reload`); o vigia em `src/base/base_file.h` |
| o SQLite e as opções de compilação | `out/third_party/sqlite/`, `build.sh`, `docs/dependencias.md` |
| os testes | `tests/test_db.c` (abertura, migrações, esquema base, cópias, banco ocupado, diário, pedidos), `test_crono.c` (inclui dois cargos isolados), `test_material.c`, `test_notas.c`, `test_questoes.c` (a árvore, o volume e as contas prontas, contra a conta refeita do zero), `test_simulados.c`, `test_discursivas.c`, `test_agente.c` |
