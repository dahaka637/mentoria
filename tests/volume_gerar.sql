-- volume_gerar.sql — o preenchimento do teste de volume (tests/volume_gerar.h, ./build.sh volume): anos
-- de uso do cargo ativo, montados por SQL sobre um banco que já tem o edital sintético importado.
--
-- Roda numa transação, instrução por instrução, com os gatilhos do diário calados (db->quiet, como
-- numa importação): o diário de mudanças é escrito no fim, na ordem do tempo, com as linhas que a
-- importação e os gatilhos teriam escrito (as mesmas colunas e os mesmos detalhes). Os gatilhos que
-- mantêm tabelas derivadas (questao_ancestral) e as restrições (STRICT, CHECK, chaves estrangeiras,
-- imutabilidade das tentativas) valem como sempre.
--
-- Parâmetros (todos ligados por nome): :cargo (o cargo ativo), :hoje (o dia de estudo de "agora",
-- AAAA-MM-DD), :dias (o passado coberto), :futuro (dias de plano depois de hoje), :questoes,
-- :tentativas, :baterias (de 20 questões; :questoes = 20 × :baterias), :simulados, :sessoes,
-- :notas, :materiais, :blocos (por dia) e :observacoes.
--
-- Cada `SELECT 'fase', nome` marca o começo de uma fase: o gerador mede o tempo de cada uma.
--
-- O modelo do tempo: o estudo começa em `inicio` (hoje − :dias) e para em hoje, 12:00. As questões
-- entram em lotes de 200 na véspera da primeira bateria delas; cada bateria é feita uma vez à noite
-- (a primeira passada) e as questões voltam depois, espaçadas até hoje (as repetições, ora pela
-- bateria, ora no treino livre). Cada simulado traz as próprias 35 questões (as últimas do acervo,
-- que também entram nas baterias do fim) e é feito, resetado e refeito ao longo do período. As notas,
-- os materiais e as observações entram em lotes espalhados; o plano cobre todos os dias, do início
-- até :futuro dias depois de hoje, e o progresso do dono vai até ontem.

SELECT 'fase', 'preparacao';

CREATE TEMP TABLE vol_p (
    cargo TEXT, hoje TEXT, inicio TEXT, fim TEXT, dias INTEGER, futuro INTEGER, q INTEGER,
    t INTEGER, tt INTEGER, b INTEGER, s INTEGER, ss INTEGER, notas INTEGER, m INTEGER, bl INTEGER,
    o INTEGER, nt INTEGER, na INTEGER, nm INTEGER, sq INTEGER, qsim0 INTEGER, minimo INTEGER
);

INSERT INTO vol_p (cargo, hoje, inicio, fim, dias, futuro, q, t, b, s, ss, notas, m, bl, o)
SELECT :cargo, :hoje, date(:hoje, printf('-%d days', :dias)), datetime(:hoje, '+12 hours'), :dias,
       :futuro, :questoes, :tentativas, :baterias, :simulados, :sessoes, :notas, :materiais,
       :blocos, :observacoes;

-- As matérias, os assuntos e os tópicos do cargo, na ordem do edital (índices a partir de 0).
CREATE TEMP TABLE vol_materia (
    i INTEGER PRIMARY KEY, chave TEXT, nome TEXT, questoes INTEGER, valor INTEGER, t0 INTEGER,
    tn INTEGER
);
INSERT INTO vol_materia (i, chave, nome, questoes, valor)
SELECT row_number() OVER (ORDER BY a.pos) - 1, a.item, it.nome, it.questoes, it.valor_centesimos
FROM item_arvore AS a JOIN item AS it ON it.chave = a.item
WHERE a.cargo = (SELECT cargo FROM vol_p) AND a.nivel = 1;

CREATE TEMP TABLE vol_assunto (i INTEGER PRIMARY KEY, chave TEXT, nome TEXT, materia TEXT);
INSERT INTO vol_assunto
SELECT row_number() OVER (ORDER BY a.pos) - 1, a.item, it.nome, a.materia
FROM item_arvore AS a JOIN item AS it ON it.chave = a.item
WHERE a.cargo = (SELECT cargo FROM vol_p) AND a.nivel = 2;

CREATE TEMP TABLE vol_topico (
    i INTEGER PRIMARY KEY, chave TEXT, nome TEXT, materia TEXT, assunto TEXT, mi INTEGER
);
INSERT INTO vol_topico
SELECT row_number() OVER (ORDER BY a.pos) - 1, a.item, it.nome, a.materia, a.assunto,
       (SELECT m.i FROM vol_materia AS m WHERE m.chave = a.materia)
FROM item_arvore AS a JOIN item AS it ON it.chave = a.item
WHERE a.cargo = (SELECT cargo FROM vol_p) AND a.topico;

UPDATE vol_materia
SET t0 = (SELECT min(t.i) FROM vol_topico AS t WHERE t.mi = vol_materia.i),
    tn = (SELECT count(*) FROM vol_topico AS t WHERE t.mi = vol_materia.i);

-- As vagas de um simulado: as questões de cada matéria na prova (a tabela do edital), em ordem.
CREATE TEMP TABLE vol_vaga (j INTEGER PRIMARY KEY, mi INTEGER);
WITH RECURSIVE s (j) AS (SELECT 1 UNION ALL SELECT j + 1 FROM s
                         WHERE j < (SELECT sum(questoes) FROM vol_materia))
INSERT INTO vol_vaga
SELECT s.j, (SELECT m.i FROM vol_materia AS m
             WHERE (SELECT coalesce(sum(x.questoes), 0) FROM vol_materia AS x WHERE x.i < m.i) < s.j
             ORDER BY m.i DESC LIMIT 1)
FROM s;

UPDATE vol_p
SET nt = (SELECT count(*) FROM vol_topico), na = (SELECT count(*) FROM vol_assunto),
    nm = (SELECT count(*) FROM vol_materia), sq = (SELECT count(*) FROM vol_vaga),
    minimo = (SELECT nota_minima_centesimos FROM cargo WHERE chave = vol_p.cargo);
UPDATE vol_p SET qsim0 = iif(:fogo, q, q - s * sq);

-- Os números de 1 ao maior que alguma fase pede.
CREATE TEMP TABLE vol_n (n INTEGER PRIMARY KEY);
WITH RECURSIVE s (n) AS (
    SELECT 1 UNION ALL SELECT n + 1 FROM s
    WHERE n < (SELECT max(t, q, m, notas * 4, o, (dias + futuro + 1) * bl * 3, 1000) FROM vol_p))
INSERT INTO vol_n SELECT n FROM s;

-- Frases que variam o texto (o índice é n % 10): cada uma tem uma palavra própria, que a busca acha
-- em um décimo do acervo.
CREATE TEMP TABLE vol_frase (i INTEGER PRIMARY KEY, frase TEXT, alternativa TEXT);
INSERT INTO vol_frase VALUES
(0, 'O caso envolve o emprego da crase antes de palavra feminina regida por preposição.',
 'O sinal indicativo de crase é obrigatório antes de palavra feminina determinada'),
(1, 'A situação trata de uma licitação na modalidade pregão, com critério de menor preço.',
 'A licitação deve seguir a modalidade definida pelo objeto e pelo critério de julgamento'),
(2, 'O enunciado descreve a execução do orçamento e o empenho prévio da despesa.',
 'Nenhuma despesa é realizada sem prévio empenho, salvo as exceções legais'),
(3, 'Discute-se a concordância do verbo com o sujeito posposto e composto.',
 'O verbo concorda com o núcleo do sujeito, mesmo quando ele vem depois'),
(4, 'O problema pede uma proporção entre grandezas diretamente proporcionais.',
 'Grandezas diretamente proporcionais mantêm a razão constante entre si'),
(5, 'Um servidor estável responde a processo administrativo disciplinar.',
 'O servidor estável só perde o cargo nas hipóteses que a Constituição prevê'),
(6, 'A questão trata da gestão de documentos de arquivo corrente e intermediário.',
 'O arquivo intermediário guarda documentos de uso eventual pela administração'),
(7, 'Uma planilha eletrônica calcula médias e somas condicionais de uma tabela.',
 'A função de soma condicional considera apenas as células que atendem ao critério'),
(8, 'O município editou lei sobre o interesse local e a organização dos seus serviços.',
 'Compete ao município legislar sobre assuntos de interesse local'),
(9, 'O texto examina um direito fundamental previsto na Constituição Federal.',
 'Os direitos fundamentais têm aplicação imediata, salvo exceções expressas');

-- Os modelos dos textos longos (a nota, o texto-base, a observação): {N}, {TITULO}, {ITEM},
-- {MATERIA} e {FIGURA} são trocados por linha.
CREATE TEMP TABLE vol_modelo (nome TEXT PRIMARY KEY, texto TEXT);
INSERT INTO vol_modelo VALUES ('nota', '# {TITULO}

**Objetivo:** dominar {ITEM} ({MATERIA}) a ponto de resolver as questões da banca sem consultar o
material. Esta é a nota {N}, revista a partir das questões erradas das últimas baterias.{FIGURA}

## Conceito central

O tópico costuma aparecer em questões que misturam a regra geral com as exceções. A leitura atenta
do enunciado resolve metade do problema: identifique o sujeito, o prazo e a consequência antes de
olhar as alternativas, e só então compare cada uma com a regra.

- **Regra geral:** vale para todos os casos em que a norma não dispõe de modo diverso.
- **Exceções:** só as previstas expressamente; nunca se presumem nem se ampliam por analogia.
- **Prazos:** contam-se excluindo o dia do começo e incluindo o do vencimento.
- **Competência:** quem pratica o ato responde por ele, salvo delegação expressa e publicada.
- **Forma:** a escrita é a regra; a verbal vale só nas hipóteses de urgência que a lei admite.

## Quadro comparativo

| Aspecto | Regra geral | Exceção | Pegadinha comum |
|---|---|---|---|
| Prazo | 30 dias corridos | 15 dias, se houver urgência | trocar dias úteis por corridos |
| Forma | escrita | verbal, em caso de urgência | achar que a forma verbal sempre vale |
| Competência | do titular | do delegado, por ato expresso | admitir delegação tácita |
| Recurso | 10 dias | sem efeito suspensivo | confundir recurso com reconsideração |
| Publicidade | obrigatória | sigilo previsto em lei | presumir sigilo pelo assunto |

## Fórmulas que caem

A taxa de acerto de uma bateria é $p = \frac{a}{n}$, e a margem aproximada de erro dela é
$\pm 1{,}96 \sqrt{\frac{p(1-p)}{n}}$: com 20 questões, a margem passa de dez pontos percentuais.

$$\text{nota} = \sum_{i=1}^{k} q_i \cdot v_i$$

Com $q_i$ questões certas na matéria $i$ e o valor $v_i$ de cada uma, a nota máxima do edital é
$\sum_{i=1}^{k} Q_i \cdot v_i = 10{,}00$, e a mínima de aprovação é metade dela.

> [!atencao] A exceção não se presume
> Se o enunciado não menciona a exceção, aplique a regra geral. A banca costuma inverter a ordem
> das orações para induzir ao erro, e a palavra "salvo" muda a resposta inteira.

> [!dica] Memorize pelo contraste
> Associe cada exceção a um exemplo concreto: o prazo menor vem sempre acompanhado da urgência
> demonstrada, e a forma verbal, da impossibilidade de esperar o documento escrito.

## Passo a passo para resolver

1. Leia o comando da questão e marque o que se pede: a correta, a incorreta ou a exceção.
2. Identifique o instituto envolvido e a regra geral aplicável ao caso.
3. Procure, nas alternativas, a palavra que restringe ou amplia a regra.
4. Desconfie das alternativas absolutas ("sempre", "nunca") quando houver exceção conhecida.
5. Confira o prazo e a competência antes de marcar, e releia o comando no fim.

## Exemplo resolvido

*Um servidor recebeu a intimação numa sexta-feira. Qual é o último dia do prazo de 10 dias para o
recurso?*

Exclui-se o dia do começo e inclui-se o do vencimento: o prazo começa a correr no primeiro dia útil
seguinte e termina dez dias depois, prorrogado para o primeiro dia útil se cair num dia sem
expediente. A resposta depende do calendário do órgão, e a banca costuma dar o calendário no texto.

```grafico
tipo: barras
titulo: Acerto por tentativa nesta nota
subtitulo: as questões ligadas ao tópico
rotulos: 1ª | 2ª | 3ª | 4ª
serie: Acerto (%) | 58 | 66 | 74 | 81
sufixo: %
destaque: 4
```

## Jurisprudência e entendimentos

- O silêncio da administração não equivale à concordância, salvo previsão legal expressa.
- A delegação não transfere a titularidade da competência, só o exercício dela.
- O ato discricionário também se submete ao controle de legalidade e de proporcionalidade.
- A motivação posterior não convalida o ato que exigia motivação no momento da prática.

## Erros frequentes

- Confundir **revogação** (conveniência e oportunidade) com **anulação** (ilegalidade).
- Esquecer que a **delegação** não transfere a titularidade da competência.
- Aplicar o prazo em dobro fora das hipóteses que a lei prevê.
- Ler "poderá" como "deverá" no enunciado, e o contrário.
- Tratar como regra o que a norma apresenta como exceção.

## Recuperação ativa

> [!pergunta]- Qual é a diferença entre revogação e anulação?
> A revogação retira o ato válido por conveniência, com efeitos para o futuro; a anulação retira o
> ato ilegal, com efeitos retroativos, e pode vir da própria administração ou do Judiciário.

> [!pergunta]- Como se conta um prazo de 15 dias iniciado numa quinta-feira?
> Exclui-se a quinta-feira e inclui-se o último dia; se ele cair num dia sem expediente,
> prorroga-se para o primeiro dia útil seguinte.

> [!pergunta]- A exceção pode ser presumida?
> Não. Só vale a exceção prevista expressamente na norma, interpretada de forma restritiva.

## Resumo para a véspera

| Ponto | O que lembrar | Onde cai |
|---|---|---|
| Regra geral | vale sempre que a norma não ressalva | quase todas as questões |
| Exceção | expressa e interpretada de forma restrita | alternativas com "salvo" |
| Prazo | exclui o começo, inclui o fim | casos com calendário |
| Competência | delegável, mas não renunciável | atos de chefia |
| Forma | escrita, salvo urgência demonstrada | atos verbais |

1. Releia o quadro comparativo e as fórmulas uma vez, sem pressa.
2. Refaça as três perguntas de recuperação ativa sem olhar as respostas.
3. Resolva cinco questões da última bateria e confira a explicação de cada erro.
4. Termine pelos erros frequentes: eles valem mais que uma regra nova na véspera.

## Referências

Itens do edital ligados a esta nota: {ITEM}. Nota {N} do lote de revisão, conferida pelo agente
contra a legislação e as questões da banca.'),
('texto', '**Texto {N}.** {TITULO}

A Secretaria de Administração publicou, nesta semana, o comunicado sobre a reorganização dos
serviços de atendimento ao público. Segundo o documento, as unidades passam a funcionar em horário
estendido, das sete às dezenove horas, e o agendamento eletrônico torna-se obrigatório para os
serviços que exigem a conferência de documentos.

O comunicado esclarece que a mudança decorre do aumento da procura nos últimos meses e da
necessidade de reduzir o tempo de espera. Os servidores serão distribuídos em turnos, sem prejuízo
da jornada prevista em lei, e o regime de compensação de horas seguirá as regras do estatuto.

Por fim, o texto lembra que os prazos dos processos em andamento não se alteram, e que os pedidos
protocolados antes da mudança serão analisados na ordem de chegada. Dúvidas podem ser enviadas pelo
canal oficial de atendimento, que responde em até cinco dias úteis.'),
('observacao', '{TITULO}

| Indicador | Últimas 4 semanas | Antes | Leitura |
|---|---|---|---|
| Acerto na 1ª tentativa | 71% | 64% | subiu, com amostra suficiente |
| Questões por dia | 38 | 31 | ritmo dentro do plano |
| Blocos concluídos | 86% | 79% | a teoria ficou em dia |
| Revisões de notas | 24 | 17 | as dificuldades estão sendo revistas |

O acerto subiu em {MATERIA}, mas os tópicos de prazo e competência continuam abaixo da média. A
recomendação é manter as baterias curtas de revisão no início do dia e deixar o simulado da semana
para o domingo, com a correção comentada logo depois.

> [!importante] O que muda no plano
> Os blocos de revisão passam a citar as questões erradas da semana anterior, e a nota de
> dificuldade do tópico entra no bloco de teoria seguinte.

Observação {N}, escrita a partir das respostas, do cronograma e das revisões do período.');

-- ---- O acervo de questões -----------------------------------------------------------------------

SELECT 'fase', 'questoes';

-- As baterias: o dia e a hora da primeira passada (à noite), espalhadas pelo período.
CREATE TEMP TABLE vol_bateria (b INTEGER PRIMARY KEY, chave TEXT, dia TEXT, inicio TEXT);
INSERT INTO vol_bateria
SELECT n, 'bateria-' || n, date(p.inicio, printf('+%d days', (n - 1) * p.dias / p.b)),
       datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / p.b)), '+18 hours',
                printf('+%d minutes', (n * 37) % 150))
FROM vol_n, vol_p AS p WHERE n <= p.b;

-- Os lotes: um arquivo de 200 questões na véspera da primeira bateria dele; um por simulado (as 35
-- questões da prova e o simulado), três dias antes da primeira sessão.
INSERT INTO ia_lote (formato, chave, autor, escrito_em, importado_em, nota)
SELECT 'questoes', printf('questoes-volume-%05d', n), iif(n % 4 = 0, 'codex', 'claude'),
       datetime(b.dia, '-1 day', '+07:30:00'), datetime(b.dia, '-1 day', '+07:40:00'),
       printf('Lote %d de questões do teste de volume.', n)
FROM vol_n JOIN vol_bateria AS b ON b.b = (n - 1) * 10 + 1, vol_p AS p
WHERE n <= (p.qsim0 + 199) / 200;

INSERT INTO ia_lote (formato, chave, autor, escrito_em, importado_em, nota)
SELECT 'questoes', printf('simulado-volume-%04d', n), 'claude',
       datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / p.ss)), '-3 days', '+07:00:00'),
       datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / p.ss)), '-3 days', '+07:10:00'),
       printf('Simulado %d: a prova inteira, com as regras do edital.', n)
FROM vol_n, vol_p AS p WHERE n <= p.s;

CREATE TEMP TABLE vol_lote (l INTEGER PRIMARY KEY, id INTEGER, autor TEXT, em TEXT);
INSERT INTO vol_lote
SELECT CAST(substr(chave, 17) AS INTEGER), id, autor, importado_em FROM ia_lote
WHERE chave GLOB 'questoes-volume-*';

CREATE TEMP TABLE vol_slote (k INTEGER PRIMARY KEY, id INTEGER, em TEXT);
INSERT INTO vol_slote
SELECT CAST(substr(chave, 17) AS INTEGER), id, importado_em FROM ia_lote
WHERE chave GLOB 'simulado-volume-*';

-- Cada questão: o tópico principal (as do acervo, um tópico após o outro; as de simulado, na matéria
-- da vaga), o lote, a bateria e a versão (uma em cada dez mudou uma vez, uma hora depois).
CREATE TEMP TABLE vol_q (
    q INTEGER PRIMARY KEY, chave TEXT, t INTEGER, lote INTEGER, autor TEXT, criado TEXT,
    versao INTEGER, b INTEGER, ordem INTEGER, k INTEGER, j INTEGER
);
INSERT INTO vol_q
SELECT x.n, 'q' || x.n,
       CASE WHEN x.k = 0 THEN (x.n - 1) % p.nt
            ELSE (SELECT m.t0 + (x.k * 7 + x.j * 3) % m.tn FROM vol_vaga AS v
                  JOIN vol_materia AS m ON m.i = v.mi WHERE v.j = x.j) END,
       coalesce(l.id, sl.id), coalesce(l.autor, 'claude'), coalesce(l.em, sl.em),
       iif(x.n % 10 = 7, 2, 1), (x.n - 1) / 20 + 1, (x.n - 1) % 20 + 1, x.k, x.j
FROM (SELECT n, iif(n <= p.qsim0, 0, (n - p.qsim0 - 1) / p.sq + 1) AS k,
             iif(n <= p.qsim0, 0, (n - p.qsim0 - 1) % p.sq + 1) AS j
      FROM vol_n, vol_p AS p WHERE n <= p.q) AS x
LEFT JOIN vol_lote AS l ON x.k = 0 AND l.l = (x.n - 1) / 200 + 1
LEFT JOIN vol_slote AS sl ON sl.k = x.k, vol_p AS p;

CREATE INDEX vol_q_b ON vol_q (b);
CREATE INDEX vol_q_kj ON vol_q (k, j);

-- Os textos-base: um a cada 40 questões do acervo, citado pelas três primeiras.
INSERT INTO texto_base (chave, titulo, markdown, autor, lote, criado_em, alterado_em)
SELECT 'tb-' || ((q.q - 1) / 40 + 1), printf('Comunicado interno nº %d', (q.q - 1) / 40 + 1),
       replace(replace((SELECT texto FROM vol_modelo WHERE nome = 'texto'), '{N}',
                       (q.q - 1) / 40 + 1), '{TITULO}', 'Reorganização do atendimento ao público'),
       q.autor, q.lote, q.criado, q.criado
FROM vol_q AS q WHERE q.k = 0 AND q.q % 40 = 1;

INSERT INTO questao (chave, formato, enunciado, texto_base, gabarito, explicacao, dificuldade,
                     origem, banca, ano, orgao, cargo, prova, numero, fonte, estado, validacao,
                     validada_em, versao, autor, lote, criado_em, alterado_em)
SELECT q.chave, 'multipla',
       printf('**Questão %d.** Sobre %s, considere a situação a seguir. %s Assinale a alternativa '
              || 'correta.', q.q, lower(t.nome), f.frase),
       iif(q.k = 0 AND q.q % 40 BETWEEN 1 AND 3, 'tb-' || ((q.q - 1) / 40 + 1), NULL),
       char(65 + q.q % 5),
       printf('A alternativa %s está correta. %s O enunciado não traz exceção; as demais trocam o '
              || 'prazo, a competência ou a consequência do ato (tópico %s).',
              char(65 + q.q % 5), f.alternativa || '.', t.nome),
       CASE q.q % 3 WHEN 0 THEN 'facil' WHEN 1 THEN 'media' ELSE 'dificil' END,
       iif(q.q % 10 < 3, 'real', 'gerada'),
       iif(q.q % 10 < 3, 'FEPESE', NULL), iif(q.q % 10 < 3, 2015 + q.q % 11, NULL),
       iif(q.q % 10 < 3, printf('Prefeitura Municipal %d', q.q % 37 + 1), NULL),
       iif(q.q % 10 < 3, 'Analista Administrativo', NULL), NULL,
       iif(q.q % 10 < 3, q.q % 60 + 1, NULL), NULL,
       'validada', 'Conferida pelo autor contra a norma e o gabarito oficial.', date(q.criado),
       q.versao, q.autor, q.lote, q.criado, iif(q.versao = 2, datetime(q.criado, '+1 hour'), q.criado)
FROM vol_q AS q JOIN vol_topico AS t ON t.i = q.t JOIN vol_frase AS f ON f.i = q.q % 10;

INSERT INTO alternativa (questao, letra, texto, explicacao)
SELECT q.chave, char(64 + l.n),
       printf('%s (item %d.%d).',
              CASE l.n WHEN 1 THEN f.alternativa
                       WHEN 2 THEN 'A exceção se aplica a todos os casos semelhantes'
                       WHEN 3 THEN 'O prazo é contado em dias úteis, incluindo o do começo'
                       WHEN 4 THEN 'A competência pode ser delegada de forma tácita'
                       ELSE 'O ato é válido mesmo sem a forma que a lei exige' END,
              q.t + 1, l.n),
       iif(char(64 + l.n) = char(65 + q.q % 5), 'Certa: é a regra geral, sem exceção no caso.',
           'Errada: troca a regra pela exceção.')
FROM vol_q AS q JOIN vol_frase AS f ON f.i = q.q % 10, vol_n AS l
WHERE l.n <= 5;

-- O tópico principal e, numa em cada quatro, também o tópico seguinte (o gatilho
-- questao_ancestral_inclui grava os ancestrais).
INSERT INTO questao_item (questao, item, ordem, principal)
SELECT q.chave, t.chave, 0, 1 FROM vol_q AS q JOIN vol_topico AS t ON t.i = q.t;
INSERT INTO questao_item (questao, item, ordem, principal)
SELECT q.chave, t.chave, 1, 0
FROM vol_q AS q, vol_p AS p JOIN vol_topico AS t ON t.i = (q.t + 1) % p.nt
WHERE q.q % 4 = 0 AND p.nt > 1;

-- Todas as versões, a atual inclusive, no conteúdo canônico da importação.
INSERT INTO questao_versao (questao, versao, formato, gabarito, conteudo, motivo, autor, lote,
                            alterado_em)
SELECT qu.chave, v.n, qu.formato, qu.gabarito,
       json_object('formato', qu.formato,
                   'enunciado', iif(v.n < qu.versao, qu.enunciado || ' (redação anterior)',
                                    qu.enunciado),
                   'texto_base', qu.texto_base, 'gabarito', qu.gabarito,
                   'explicacao', qu.explicacao, 'dificuldade', qu.dificuldade,
                   'origem', qu.origem, 'banca', qu.banca, 'ano', qu.ano, 'orgao', qu.orgao,
                   'cargo', qu.cargo, 'prova', qu.prova, 'numero', qu.numero, 'fonte', qu.fonte,
                   'alternativas',
                   json((SELECT json_group_array(json_object('letra', a.letra, 'texto', a.texto,
                                                             'explicacao', a.explicacao)
                                                 ORDER BY a.letra)
                         FROM alternativa AS a WHERE a.questao = qu.chave)),
                   'itens',
                   json((SELECT json_group_array(i.item ORDER BY i.ordem)
                         FROM questao_item AS i WHERE i.questao = qu.chave))),
       NULL, qu.autor, qu.lote, iif(v.n < qu.versao, qu.criado_em, qu.alterado_em)
FROM vol_q AS q JOIN questao AS qu ON qu.chave = q.chave JOIN vol_n AS v ON v.n <= q.versao;

INSERT INTO bateria_todos (chave, cargo, titulo, objetivo, autor, lote, criado_em, alterado_em)
SELECT b.chave, p.cargo, printf('Bateria %d: %s', b.b, t.nome),
       iif(b.b % 3 = 0, 'Fixar a regra geral e as exceções antes da revisão do assunto.', NULL),
       'claude', q.lote, (SELECT max(x.criado) FROM vol_q AS x WHERE x.b = b.b),
       (SELECT max(x.criado) FROM vol_q AS x WHERE x.b = b.b)
FROM vol_bateria AS b JOIN vol_q AS q ON q.q = (b.b - 1) * 20 + 1
JOIN vol_topico AS t ON t.i = q.t, vol_p AS p;

INSERT INTO bateria_questao (bateria, questao, ordem)
SELECT 'bateria-' || q.b, q.chave, q.ordem FROM vol_q AS q, vol_p AS p WHERE q.b <= p.b;

-- ---- Os simulados -------------------------------------------------------------------------------

SELECT 'fase', 'simulados';

INSERT INTO simulado_todos (chave, titulo, cargo, prevista_em, duracao_min, minimo_centesimos,
                            autor, lote, criado_em, alterado_em)
SELECT 'simulado-' || l.k, 'Simulado ' || l.k, p.cargo,
       date(p.inicio, printf('+%d days', (l.k - 1) * p.dias / p.ss)), 210, p.minimo, 'claude',
       l.id, l.em, l.em
FROM vol_slote AS l, vol_p AS p;

INSERT INTO simulado_questao (simulado, questao, ordem, materia, valor_centesimos)
SELECT 'simulado-' || q.k, q.chave, q.j, m.chave, m.valor
FROM vol_q AS q JOIN vol_vaga AS v ON v.j = q.j JOIN vol_materia AS m ON m.i = v.mi
WHERE q.k > 0;

-- Na prova de fogo, as vagas escolhem questões validadas da matéria, sem repetição na prova.
CREATE TEMP TABLE vol_acervo AS
SELECT q.chave, t.mi, row_number() OVER (PARTITION BY t.mi ORDER BY q.q) - 1 AS i,
       count(*) OVER (PARTITION BY t.mi) AS total
FROM vol_q AS q JOIN vol_topico AS t ON t.i = q.t WHERE :fogo;
CREATE UNIQUE INDEX vol_acervo_mi ON vol_acervo(mi, i);
INSERT INTO simulado_questao (simulado, questao, ordem, materia, valor_centesimos)
-- CROSS JOIN fixa as vagas antes do acervo: busca pelo par (matéria, índice), sem varrê-lo.
SELECT 'simulado-' || l.k, a.chave, v.j, m.chave, m.valor
FROM vol_slote AS l CROSS JOIN vol_vaga AS v
CROSS JOIN vol_materia AS m CROSS JOIN vol_acervo AS base CROSS JOIN vol_acervo AS a
WHERE :fogo AND m.i = v.mi AND base.mi = v.mi AND base.i = 0
  AND a.mi = v.mi AND a.i = (l.k * 37 + v.j) % base.total;

-- As sessões: a de cada simulado é entregue, resetada (a que não é a última dele) e refeita depois.
CREATE TEMP TABLE vol_sessao (
    s INTEGER PRIMARY KEY, k INTEGER, iniciada TEXT, limite TEXT, entregue TEXT, por TEXT,
    descartada TEXT
);
INSERT INTO vol_sessao (s, k, iniciada, limite, entregue, por)
SELECT x.n, (x.n - 1) % p.s + 1, x.ini, datetime(x.ini, '+210 minutes'),
       iif(x.n % 10 = 0, datetime(x.ini, '+210 minutes'),
           datetime(x.ini, printf('+%d minutes', 150 + x.n % 55))),
       iif(x.n % 10 = 0, 'tempo', 'entrega')
FROM (SELECT n, datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / p.ss)),
                         '+09:00:00') AS ini
      FROM vol_n, vol_p AS p WHERE n <= p.ss) AS x, vol_p AS p;
UPDATE vol_sessao SET descartada = datetime(entregue, '+2 days')
WHERE s + (SELECT s FROM vol_p) <= (SELECT ss FROM vol_p);

-- As respostas: uma em 25 em branco, 70% certas.
CREATE TEMP TABLE vol_resp (
    s INTEGER, j INTEGER, chave TEXT, versao INTEGER, resposta TEXT, certa INTEGER,
    segundos INTEGER, marcada INTEGER, dificuldade TEXT, atualizada TEXT, valor INTEGER,
    PRIMARY KEY (s, j)
);
INSERT INTO vol_resp
SELECT x.s, x.j, x.chave, x.versao, x.resposta, iif(x.resposta IS NULL, NULL, x.resposta = x.gabarito),
       120 + (x.s * 7 + x.j * 13) % 300, (x.s + x.j) % 9 = 0,
       CASE (x.s + x.j) % 5 WHEN 0 THEN 'facil' WHEN 1 THEN 'media' WHEN 2 THEN 'dificil' END,
       datetime(x.iniciada, printf('+%d minutes', x.j * 4)), x.valor
FROM (SELECT ss.s, v.j, q.chave, q.versao, q.gabarito, ss.iniciada, sq.valor_centesimos AS valor,
             CASE WHEN (ss.s * 31 + v.j * 17) % 25 = 0 THEN NULL
                  WHEN (ss.s * 131 + v.j * 71) % 100 < 70 THEN q.gabarito
                  ELSE char(65 + (unicode(q.gabarito) - 65 + 1 + (ss.s + v.j) % 4) % 5) END AS resposta
      FROM vol_sessao AS ss CROSS JOIN vol_vaga AS v
      JOIN simulado_questao AS sq ON sq.simulado = 'simulado-' || ss.k AND sq.ordem = v.j
      JOIN questao AS q ON q.chave = sq.questao) AS x;

INSERT INTO simulado_sessao (id, simulado, iniciada_em, limite_em, entregue_em, entregue_por,
                             acertos, erros, brancas, nota_centesimos, maximo_centesimos,
                             minimo_centesimos, versao_calculo, segundos, descartada_em)
SELECT ss.s, 'simulado-' || ss.k, ss.iniciada, ss.limite, ss.entregue, ss.por,
       (SELECT count(*) FROM vol_resp AS r WHERE r.s = ss.s AND r.certa = 1),
       (SELECT count(*) FROM vol_resp AS r WHERE r.s = ss.s AND r.certa = 0),
       (SELECT count(*) FROM vol_resp AS r WHERE r.s = ss.s AND r.resposta IS NULL),
       (SELECT coalesce(sum(r.valor), 0) FROM vol_resp AS r WHERE r.s = ss.s AND r.certa = 1),
       (SELECT sum(r.valor) FROM vol_resp AS r WHERE r.s = ss.s), p.minimo, 1,
       CAST(round((julianday(min(ss.entregue, ss.limite)) - julianday(ss.iniciada)) * 86400)
            AS INTEGER),
       ss.descartada
FROM vol_sessao AS ss, vol_p AS p;

INSERT INTO simulado_resposta (sessao, questao, resposta, versao, marcada, segundos,
                               atualizada_em, dificuldade)
SELECT s, chave, resposta, versao, marcada, segundos, atualizada, dificuldade FROM vol_resp;

-- ---- As tentativas ------------------------------------------------------------------------------

SELECT 'fase', 'tentativas';

-- O treino: o que falta das tentativas depois das de simulado, uma volta pelo acervo de cada vez. A
-- primeira volta é a bateria (a primeira passada); as seguintes, espaçadas até hoje, ora pela
-- bateria (as voltas ímpares), ora no treino livre. O acerto: 55% na primeira volta, 10 pontos a
-- mais a cada uma (até 95%), pelo espalhamento `h` da questão e da volta: o quadrado de um passo do
-- gerador MINSTD, para que errar numa volta não decida a seguinte (uma soma ou um produto só gira os
-- restos; e o número da tentativa não serve: com o acervo múltiplo de 100, n * 7919 + qi * 31 só dá
-- 0 ou 50 módulo 100, e o treino saía todo certo).
UPDATE vol_p SET tt = max(0, t - (SELECT count(*) FROM vol_resp WHERE resposta IS NOT NULL));

CREATE TEMP TABLE vol_tent (
    instante TEXT, ord INTEGER, chave TEXT, versao INTEGER, resposta TEXT, certa INTEGER,
    segundos INTEGER, dificuldade TEXT, contexto TEXT, bateria TEXT, sessao INTEGER
);
INSERT INTO vol_tent
SELECT iif(x.j = 0,
           datetime(b.inicio, printf('+%d seconds', (vq.ordem - 1) * 90 + x.n % 60)),
           datetime(b.inicio,
                    printf('+%d seconds',
                           CAST(x.j * ((julianday(p.fim) - julianday(b.inicio)) * 86400.0
                                       / (x.jmax + 1)) AS INTEGER)))),
       x.n, vq.chave, vq.versao,
       iif(x.h < min(95, 55 + 10 * x.j), qu.gabarito,
           char(65 + (unicode(qu.gabarito) - 65 + 1 + x.n % 4) % 5)),
       x.h < min(95, 55 + 10 * x.j), 25 + (x.n * 13) % 280,
       CASE x.n % 7 WHEN 0 THEN 'facil' WHEN 1 THEN 'dificil' END, 'treino',
       iif(x.j = 0 OR x.j % 2 = 1, b.chave, NULL), NULL
FROM (SELECT y.*, y.v * y.v % 2147483647 % 100 AS h
      FROM (SELECT n, (n - 1) % p.q + 1 AS qi, (n - 1) / p.q AS j,
                   (p.tt + p.q - 1) / p.q AS jmax,
                   (((n - 1) % p.q + 1) * 7919 + (n - 1) / p.q * 104729) * 48271 % 2147483647 AS v
            FROM vol_n, vol_p AS p WHERE n <= p.tt) AS y) AS x
JOIN vol_q AS vq ON vq.q = x.qi JOIN questao AS qu ON qu.chave = vq.chave
JOIN vol_bateria AS b ON b.b = vq.b, vol_p AS p;

INSERT INTO vol_tent
SELECT atualizada, 1000000000 + s * 1000 + j, chave, versao, resposta, certa, segundos,
       dificuldade, 'simulado', NULL, s
FROM vol_resp WHERE resposta IS NOT NULL;

-- O número de cada tentativa conta todas as da questão, na ordem do tempo; o id também.
INSERT INTO tentativa (questao, versao, numero, resposta, certa, segundos, dificuldade, contexto,
                       bateria, sessao, respondida_em)
SELECT chave, versao, row_number() OVER (PARTITION BY chave ORDER BY instante, ord), resposta, certa,
       segundos, dificuldade, contexto, bateria, sessao, instante
FROM vol_tent ORDER BY instante, ord;
DROP TABLE vol_tent;

-- Uma questão em cada 50 marcada para revisão, logo depois da primeira resposta.
INSERT INTO questao_marcada (questao, marcada_em)
SELECT q.chave, datetime(t.respondida_em, '+2 minutes')
FROM vol_q AS q JOIN tentativa AS t ON t.questao = q.chave AND t.numero = 1
WHERE q.q % 50 = 7;

-- ---- As notas -----------------------------------------------------------------------------------

SELECT 'fase', 'notas';

INSERT INTO nota_lote (chave, autor, escrito_em, importado_em, nota)
SELECT printf('notas-volume-%04d', n), iif(n % 3 = 0, 'codex', 'claude'),
       datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / ((p.notas + 99) / 100))),
                '+21:00:00'),
       datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / ((p.notas + 99) / 100))),
                '+21:05:00'),
       printf('Lote %d de notas de revisão.', n)
FROM vol_n, vol_p AS p WHERE n <= (p.notas + 99) / 100;

-- Cada nota: o item principal (seis em dez num tópico, três num assunto, uma na matéria), a versão
-- (sete em dez na primeira; as outras mudaram a cada 20 dias, até ontem) e uma imagem em cada 20.
CREATE TEMP TABLE vol_nota (
    n INTEGER PRIMARY KEY, chave TEXT, lote INTEGER, autor TEXT, criado TEXT, versao INTEGER,
    item TEXT, item_nome TEXT, materia TEXT, extra1 TEXT, extra2 TEXT
);
INSERT INTO vol_nota
SELECT x.n, 'nota-' || x.n, l.id, l.autor, l.importado_em, x.versao,
       CASE WHEN x.n % 10 < 6 THEN t.chave WHEN x.n % 10 < 9 THEN a.chave ELSE m.chave END,
       CASE WHEN x.n % 10 < 6 THEN t.nome WHEN x.n % 10 < 9 THEN a.nome ELSE m.nome END,
       m.nome,
       iif(x.n % 3 = 0, t2.chave, NULL), iif(x.n % 5 = 0, t3.chave, NULL)
FROM (SELECT n, CASE WHEN n % 10 < 7 THEN 1 WHEN n % 10 < 9 THEN 2 ELSE 3 END AS versao
      FROM vol_n, vol_p AS p WHERE n <= p.notas) AS x
JOIN nota_lote AS l ON l.chave = printf('notas-volume-%04d', (x.n - 1) / 100 + 1), vol_p AS p
JOIN vol_topico AS t ON t.i = ((x.n - 1) * 7) % p.nt
JOIN vol_assunto AS a ON a.i = (x.n - 1) % p.na
JOIN vol_materia AS m ON m.chave = iif(x.n % 10 < 6, t.materia,
                                       iif(x.n % 10 < 9, a.materia,
                                           (SELECT chave FROM vol_materia WHERE i = x.n % p.nm)))
JOIN vol_topico AS t2 ON t2.i = ((x.n - 1) * 7 + 1) % p.nt
JOIN vol_topico AS t3 ON t3.i = ((x.n - 1) * 7 + 2) % p.nt;

-- O instante de cada versão da nota (a 1ª na importação do lote; as outras, 20 dias depois de cada
-- anterior, até ontem).
CREATE TEMP TABLE vol_nota_versao (n INTEGER, versao INTEGER, em TEXT, PRIMARY KEY (n, versao));
INSERT INTO vol_nota_versao
SELECT x.n, v.n,
       datetime(max(julianday(x.criado) + (v.n - 1) / 1440.0,
                    min(julianday(x.criado) + (v.n - 1) * 20.0,
                        julianday(p.hoje) - 0.5 + v.n / 1440.0)))
FROM vol_nota AS x JOIN vol_n AS v ON v.n <= x.versao, vol_p AS p;

INSERT INTO vol_modelo VALUES ('fogo', '

## Revisão integrada

- Norma geral
  - Hipótese de incidência
    - Efeito no caso concreto

> O prazo e a competência devem ser lidos em conjunto.

<details>
<summary>Confira a solução comentada</summary>

A solução começa pela identificação da norma aplicável.[^fogo]

</details>

```c
int prazo = 30;
```

Consulte o [texto de referência](https://www.planalto.gov.br/).

| Etapa | Regra | Aplicação |
|---|---|---|
| 1 | Verificar competência e prazo | Fundamentar a decisão no caso 1 |
| 2 | Verificar competência e prazo | Fundamentar a decisão no caso 2 |
| 3 | Verificar competência e prazo | Fundamentar a decisão no caso 3 |
| 4 | Verificar competência e prazo | Fundamentar a decisão no caso 4 |
| 5 | Verificar competência e prazo | Fundamentar a decisão no caso 5 |
| 6 | Verificar competência e prazo | Fundamentar a decisão no caso 6 |
| 7 | Verificar competência e prazo | Fundamentar a decisão no caso 7 |
| 8 | Verificar competência e prazo | Fundamentar a decisão no caso 8 |
| 9 | Verificar competência e prazo | Fundamentar a decisão no caso 9 |
| 10 | Verificar competência e prazo | Fundamentar a decisão no caso 10 |
| 11 | Verificar competência e prazo | Fundamentar a decisão no caso 11 |
| 12 | Verificar competência e prazo | Fundamentar a decisão no caso 12 |
| 13 | Verificar competência e prazo | Fundamentar a decisão no caso 13 |
| 14 | Verificar competência e prazo | Fundamentar a decisão no caso 14 |
| 15 | Verificar competência e prazo | Fundamentar a decisão no caso 15 |
| 16 | Verificar competência e prazo | Fundamentar a decisão no caso 16 |
| 17 | Verificar competência e prazo | Fundamentar a decisão no caso 17 |
| 18 | Verificar competência e prazo | Fundamentar a decisão no caso 18 |
| 19 | Verificar competência e prazo | Fundamentar a decisão no caso 19 |
| 20 | Verificar competência e prazo | Fundamentar a decisão no caso 20 |
| 21 | Verificar competência e prazo | Fundamentar a decisão no caso 21 |
| 22 | Verificar competência e prazo | Fundamentar a decisão no caso 22 |
| 23 | Verificar competência e prazo | Fundamentar a decisão no caso 23 |
| 24 | Verificar competência e prazo | Fundamentar a decisão no caso 24 |
| 25 | Verificar competência e prazo | Fundamentar a decisão no caso 25 |
| 26 | Verificar competência e prazo | Fundamentar a decisão no caso 26 |
| 27 | Verificar competência e prazo | Fundamentar a decisão no caso 27 |
| 28 | Verificar competência e prazo | Fundamentar a decisão no caso 28 |
| 29 | Verificar competência e prazo | Fundamentar a decisão no caso 29 |
| 30 | Verificar competência e prazo | Fundamentar a decisão no caso 30 |
| 31 | Verificar competência e prazo | Fundamentar a decisão no caso 31 |
| 32 | Verificar competência e prazo | Fundamentar a decisão no caso 32 |
| 33 | Verificar competência e prazo | Fundamentar a decisão no caso 33 |
| 34 | Verificar competência e prazo | Fundamentar a decisão no caso 34 |
| 35 | Verificar competência e prazo | Fundamentar a decisão no caso 35 |
| 36 | Verificar competência e prazo | Fundamentar a decisão no caso 36 |
| 37 | Verificar competência e prazo | Fundamentar a decisão no caso 37 |
| 38 | Verificar competência e prazo | Fundamentar a decisão no caso 38 |
| 39 | Verificar competência e prazo | Fundamentar a decisão no caso 39 |
| 40 | Verificar competência e prazo | Fundamentar a decisão no caso 40 |

[^fogo]: Revise o fundamento antes de comparar as alternativas.
');

-- Capítulos longos: texto de estudo corrido, não enchimento de bytes. Só a escala fogo.
CREATE TEMP TABLE vol_gigante (markdown TEXT);
INSERT INTO vol_gigante
SELECT group_concat(texto, '') FROM (
    SELECT printf('

## Capítulo %d: análise e revisão

### Aplicação ao caso

#### Critérios de decisão

', c.n)
           || (SELECT group_concat(frase, '

') FROM (
               SELECT 'Na prova de fogo, a leitura do caso exige atenção ao ato e ao prazo. '
                   || 'O estudo da norma parte de uma regra geral e chega ao caso real por etapas. '
                   || 'Leia o texto com calma e veja quem pode agir, qual é o fim do ato e como se faz '
                   || 'o controle. Uma resposta boa liga o fato à norma e mostra a razão de cada passo. '
                   || 'Ao rever o erro, escreva a regra em suas palavras e crie um novo caso para '
                   || 'testar o que sabe. Esse método ajuda a separar a falta de base da falha de '
                   || 'leitura e torna a revisão mais útil para a próxima prova.' AS frase
               FROM vol_n WHERE n <= 29)) AS texto
    FROM vol_n AS c WHERE c.n <= 24 AND :fogo ORDER BY c.n
);

INSERT INTO nota (chave, tipo, titulo, markdown, versao, autor, lote, criado_em, alterado_em,
                  palavras)
SELECT x.chave,
       CASE x.n % 7 WHEN 0 THEN 'base' WHEN 1 THEN 'resumo' WHEN 2 THEN 'dificuldade'
                    WHEN 3 THEN 'comparacao' WHEN 4 THEN 'legislacao' WHEN 5 THEN 'simulado'
                    ELSE 'vespera' END,
       substr(printf('%s (nota %d)', x.item_nome, x.n), 1, 120), x.md, x.versao, x.autor, x.lote,
       x.criado, v.em, palavras(x.md)
FROM (SELECT y.*,
             replace(replace(replace(replace(replace(
                 (SELECT texto FROM vol_modelo WHERE nome = 'nota'), '{TITULO}', y.item_nome),
                 '{ITEM}', lower(y.item_nome)), '{MATERIA}', y.materia), '{N}', y.n),
                 '{FIGURA}', iif(y.n % 20 = 0,
                                 printf('

![Esquema do tópico: a regra geral e as exceções](figura-%d.png)', y.n),
                                 '')) || iif(:fogo AND y.n <= 480 AND y.n % 20 = 0,
                     (SELECT markdown FROM vol_gigante) || (SELECT texto FROM vol_modelo WHERE nome = 'fogo') || printf('

Fim da prova de fogo: nota %d. Retome os erros antes da próxima revisão.', y.n), '') AS md
      FROM vol_nota AS y) AS x
JOIN vol_nota_versao AS v ON v.n = x.n AND v.versao = x.versao;

INSERT INTO nota_item (nota, item, ordem, principal)
SELECT x.chave, iif(:fogo AND x.n <= 480 AND x.n % 20 = 0,
                         (SELECT chave FROM vol_topico WHERE i = ((x.n / 20 - 1) % 12) * 50),
                         x.item), 0, 1 FROM vol_nota AS x;
INSERT INTO nota_item (nota, item, ordem, principal)
SELECT chave, extra1, 1, 0 FROM vol_nota WHERE extra1 IS NOT NULL AND extra1 <> item;
INSERT INTO nota_item (nota, item, ordem, principal)
SELECT chave, extra2, 2, 0 FROM vol_nota
WHERE extra2 IS NOT NULL AND extra2 <> item AND extra2 IS NOT extra1;

-- As versões substituídas, inteiras (o markdown de antes, com a marca da versão).
INSERT INTO nota_versao (nota, versao, tipo, titulo, markdown, itens, autor, lote, alterado_em)
SELECT nt.chave, v.versao, nt.tipo, nt.titulo,
       replace(nt.markdown, '## Conceito central',
               printf('> [!nota] Versão %d desta nota

## Conceito central', v.versao)),
       (SELECT json_group_array(json(iif(i.principal,
                                         json_object('item', i.item, 'principal', json('true')),
                                         json_object('item', i.item))) ORDER BY i.ordem)
        FROM nota_item AS i WHERE i.nota = nt.chave),
       nt.autor, nt.lote, v.em
FROM vol_nota AS x JOIN nota AS nt ON nt.chave = x.chave
JOIN vol_nota_versao AS v ON v.n = x.n AND v.versao < x.versao;

-- Uma imagem (PNG de verdade, a do exemplo das notas) em cada 20 notas, desde a 1ª versão.
INSERT INTO nota_imagem (nota, nome, desde, ate, tipo, largura, altura, bytes)
SELECT x.chave, printf('figura-%d.png', x.n), 1, NULL, 'png', i.largura, i.altura, i.bytes
FROM vol_nota AS x, vol_imagem AS i WHERE x.n % 20 = 0 AND i.tipo = 'png';

-- As revisões do dono (de 0 a 3 por nota, espalhadas entre a versão atual e ontem), as favoritas
-- (uma em dez) e as leituras (seis em dez).
CREATE TEMP TABLE vol_revisao (nota TEXT, versao INTEGER, em TEXT);
INSERT INTO vol_revisao
SELECT x.chave, x.versao,
       datetime(julianday(v.em) + r.n * (julianday(p.fim) - 1 - julianday(v.em)) / (x.n % 4 + 1))
FROM vol_nota AS x JOIN vol_nota_versao AS v ON v.n = x.n AND v.versao = x.versao
JOIN vol_n AS r ON r.n <= x.n % 4, vol_p AS p
WHERE julianday(p.fim) - 1 > julianday(v.em);
INSERT INTO nota_revisao (nota, versao, revisada_em)
SELECT nota, versao, em FROM vol_revisao ORDER BY em, nota;
DROP TABLE vol_revisao;

INSERT INTO nota_favorita (nota, favoritada_em)
SELECT x.chave, datetime(min(julianday(v.em) + 1, julianday(p.fim) - 0.25))
FROM vol_nota AS x JOIN vol_nota_versao AS v ON v.n = x.n AND v.versao = x.versao, vol_p AS p
WHERE x.n % 10 = 3;

INSERT INTO nota_leitura (nota, primeira, ultima)
SELECT x.chave, datetime(x.criado, '+1 hour'),
       max(datetime(x.criado, '+1 hour'),
           coalesce((SELECT max(r.revisada_em) FROM nota_revisao AS r WHERE r.nota = x.chave),
                    datetime(x.criado, '+1 hour')))
FROM vol_nota AS x WHERE x.n % 10 < 6;

-- ---- Os materiais -------------------------------------------------------------------------------

SELECT 'fase', 'materiais';

INSERT INTO material_lote (chave, autor, escrito_em, importado_em, nota)
SELECT printf('materiais-volume-%04d', n), 'claude',
       datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / ((p.m + 499) / 500))),
                '+20:00:00'),
       datetime(date(p.inicio, printf('+%d days', (n - 1) * p.dias / ((p.m + 499) / 500))),
                '+20:10:00'),
       printf('Lote %d de materiais: vídeos, apostilas e a legislação de cada tópico.', n)
FROM vol_n, vol_p AS p WHERE n <= (p.m + 499) / 500;

-- Cada material: a matéria (a 1ª com três vezes mais materiais que as outras), o item (sete em dez
-- num tópico, um quarto num assunto, o resto na matéria), o tipo (60% vídeos, 25% PDFs, 15%
-- legislação), um em vinte cadastrado pelo dono e um em cinquenta excluído.
CREATE TEMP TABLE vol_mat (
    n INTEGER PRIMARY KEY, chave TEXT, item TEXT, item_nome TEXT, tipo TEXT, lote INTEGER,
    criado TEXT, dono INTEGER
);
INSERT INTO vol_mat
SELECT x.n, iif(x.n % 20 = 11, 'dono-', 'mat-') || x.n,
       CASE WHEN x.n % 20 < 14 THEN t.chave WHEN x.n % 20 < 19 THEN a.chave ELSE m.chave END,
       CASE WHEN x.n % 20 < 14 THEN t.nome WHEN x.n % 20 < 19 THEN a.nome ELSE m.nome END,
       CASE WHEN x.n % 20 < 12 THEN 'video' WHEN x.n % 20 < 17 THEN 'pdf' ELSE 'legislacao' END,
       iif(x.n % 20 = 11, NULL, l.id), l.importado_em, x.n % 20 = 11
FROM (SELECT n, iif(n % 14 < 3, 0, n % 14 - 2) % p.nm AS mi FROM vol_n, vol_p AS p
      WHERE n <= p.m) AS x, vol_p AS p
JOIN vol_materia AS m ON m.i = x.mi
JOIN vol_topico AS t ON t.i = m.t0 + (x.n * 7) % m.tn
JOIN material_lote AS l ON l.chave = printf('materiais-volume-%04d', (x.n - 1) / 500 + 1)
JOIN vol_assunto AS a ON a.chave = t.assunto;

-- O cache do YouTube de cada vídeo, já buscado (o título, o canal e a miniatura de verdade, das
-- respostas gravadas): o app aberto sobre o banco não busca nada na rede.
INSERT INTO youtube (id, lista, dados, imagem, tentativas, buscado_em, titulo, canal, miniatura_de,
                     miniatura)
SELECT printf('v%010d', x.n), 0, 'ok', 'ok', 1, datetime(x.criado, '+1 minute'),
       printf('Aula %d: %s', x.n, x.item_nome), printf('Canal de Estudos %d', x.n % 40 + 1),
       printf('v%010d', x.n), i.bytes
FROM vol_mat AS x JOIN vol_imagem AS i ON i.tipo = 'jpeg' AND i.i = x.n % (SELECT count(*)
                                                                           FROM vol_imagem
                                                                           WHERE tipo = 'jpeg')
WHERE x.tipo = 'video';

INSERT INTO material (chave, item, tipo, titulo, link, youtube, segundos, descricao, ordem, autor,
                      lote, criado_em, alterado_em, excluido_em)
SELECT x.chave, x.item, x.tipo,
       substr(printf('%s %d: %s',
                     CASE x.tipo WHEN 'video' THEN 'Aula' WHEN 'pdf' THEN 'Apostila' ELSE 'Lei' END,
                     x.n, x.item_nome), 1, 120),
       CASE x.tipo WHEN 'video' THEN printf('https://www.youtube.com/watch?v=v%010d', x.n)
                   WHEN 'pdf' THEN printf('https://www.exemplo.gov.br/apostilas/material-%d.pdf', x.n)
                   ELSE printf('https://www.planalto.gov.br/ccivil_03/leis/l%d.htm', 8000 + x.n % 6000)
       END,
       iif(x.tipo = 'video', printf('v%010d', x.n), NULL),
       CASE WHEN x.tipo = 'video' THEN 300 + (x.n * 97) % 5100
            WHEN x.tipo = 'pdf' AND x.n % 5 <> 0 THEN 1800 + (x.n * 53) % 7200
            WHEN x.tipo = 'legislacao' AND x.n % 2 = 0 THEN 1200 + (x.n * 31) % 3600 END,
       iif(x.n % 2 = 0, printf('Material %d do tópico: a regra geral, as exceções e os exemplos que '
                               || 'a banca usa.', x.n), NULL),
       iif(x.n % 4 = 0, 1 + (x.n / 4) % 999, NULL),
       iif(x.dono, 'dono', 'claude'), x.lote, x.criado, x.criado,
       iif(x.n % 50 = 0, datetime(x.criado, '+10 days'), NULL)
FROM vol_mat AS x;

-- O estudado: seis materiais em dez, entre a importação e ontem.
INSERT INTO material_feito (material, estudado_em)
SELECT x.chave,
       datetime(min(julianday(x.criado) + 1 + x.n % 30 + (x.n % 24) / 24.0, julianday(p.fim) - 0.5))
FROM vol_mat AS x, vol_p AS p WHERE x.n % 10 < 6;

-- ---- O plano ------------------------------------------------------------------------------------

SELECT 'fase', 'cronograma';

-- Um plano por semana, escrito na véspera (o do futuro, até ontem: os agentes planejam adiante).
INSERT INTO crono_plano (chave, autor, escrito_em, importado_em, nota)
SELECT printf('plano-volume-%04d', n - 1), iif(n % 5 = 0, 'codex', 'claude'),
       datetime(min(julianday(date(p.inicio, printf('+%d days', (n - 1) * 7))) - 1,
                    julianday(p.hoje) - 1), '+20 hours'),
       datetime(min(julianday(date(p.inicio, printf('+%d days', (n - 1) * 7))) - 1,
                    julianday(p.hoje) - 1), '+20 hours', '+5 minutes'),
       printf('Semana %d do plano.', n)
FROM vol_n, vol_p AS p WHERE n <= (p.dias + p.futuro) / 7 + 1;

CREATE TEMP TABLE vol_plano (w INTEGER PRIMARY KEY, id INTEGER, em TEXT);
INSERT INTO vol_plano
SELECT CAST(substr(chave, 14) AS INTEGER), id, importado_em FROM crono_plano
WHERE chave GLOB 'plano-volume-*';

CREATE TEMP TABLE vol_dia (d INTEGER PRIMARY KEY, data TEXT, plano INTEGER, passado INTEGER);
INSERT INTO vol_dia
SELECT n - 1, date(p.inicio, printf('+%d days', n - 1)), pl.id, n - 1 < p.dias
FROM vol_n, vol_p AS p JOIN vol_plano AS pl ON pl.w = (n - 1) / 7
WHERE n <= p.dias + p.futuro + iif(:fogo, 0, 1);

INSERT INTO crono_dia_todos (cargo, data, plano, titulo, nota)
SELECT p.cargo, d.data, d.plano, printf('Dia %d do plano', d.d + 1),
       iif(d.d % 6 = 0, 'Dia mais leve: só a revisão da semana e as questões erradas.', NULL)
FROM vol_dia AS d, vol_p AS p;

-- Os blocos de cada dia: teoria (o principal), leitura, questões, revisão e mais questões ou a
-- correção; no dia de uma sessão de simulado, o último bloco é o simulado.
CREATE TEMP TABLE vol_bloco (
    d INTEGER, k INTEGER, data TEXT, chave TEXT, tipo TEXT, inicio TEXT, minutos INTEGER,
    simulado TEXT, passado INTEGER, feito INTEGER, PRIMARY KEY (d, k)
);
INSERT INTO vol_bloco
SELECT d.d, k.n - 1, d.data, 'bloco-' || k.n,
       CASE WHEN k.n = p.bl AND s.k IS NOT NULL THEN 'simulado'
            ELSE CASE k.n WHEN 1 THEN 'teoria' WHEN 2 THEN 'leitura' WHEN 3 THEN 'questoes'
                          WHEN 4 THEN 'revisao' WHEN 5 THEN 'questoes' ELSE 'correcao' END END,
       printf('%02d:00', 7 + 2 * (k.n - 1)), 60 + (d.d * 7 + k.n * 13) % 61,
       iif(k.n = p.bl, 'simulado-' || s.k, NULL), d.passado,
       d.passado AND (d.d * p.bl + k.n) % 7 <> 3
FROM vol_p AS p, vol_dia AS d JOIN vol_n AS k ON k.n <= p.bl
LEFT JOIN (SELECT date(iniciada) AS dia, min(k) AS k FROM vol_sessao GROUP BY 1) AS s
    ON s.dia = d.data;

INSERT INTO crono_bloco_todos (cargo, data, chave, ordem, tipo, titulo, inicio, minutos, principal,
                               adicional, nota, objetivo, simulado)
SELECT p.cargo, b.data, b.chave, b.k, b.tipo,
       CASE b.tipo WHEN 'teoria' THEN 'Teoria do tópico do dia'
                   WHEN 'leitura' THEN 'Leitura da legislação e do material'
                   WHEN 'questoes' THEN 'Baterias de questões'
                   WHEN 'revisao' THEN 'Revisão espaçada'
                   WHEN 'simulado' THEN 'Simulado completo, com tempo de prova'
                   ELSE 'Correção comentada dos erros' END,
       b.inicio, iif(b.tipo = 'simulado', 210, b.minutos), b.k = 0, 0,
       iif((b.d + b.k) % 4 = 0, 'Comece pelas questões erradas da última bateria.', NULL),
       iif(b.k = 0, 'Entender a regra geral e as exceções
Resolver as questões do tópico sem consulta', NULL),
       b.simulado
FROM vol_bloco AS b, vol_p AS p;

INSERT INTO crono_bloco_item_todos (cargo, data, bloco, item, ordem)
SELECT p.cargo, b.data, b.chave, t.chave, i.n - 1
FROM vol_bloco AS b JOIN vol_n AS i ON i.n <= 2 + b.k % 2, vol_p AS p
JOIN vol_topico AS t ON t.i = (b.d * 3 + b.k * 2 + i.n - 1) % p.nt
WHERE b.tipo <> 'simulado';

INSERT INTO crono_tarefa_todos (cargo, data, bloco, chave, ordem, texto, meta, unidade, item,
                                descricao, icone, cor, conclui)
SELECT p.cargo, b.data, b.chave, 'tarefa-1', 0,
       iif((b.d + b.k) % 15 = 0, 'Conversar com o agente sobre as dúvidas do bloco',
           'Ler o resumo e marcar as dúvidas'), NULL, NULL,
       (SELECT i.item FROM crono_bloco_item_todos AS i
        WHERE i.cargo = p.cargo AND i.data = b.data AND i.bloco = b.chave AND i.ordem = 0),
       NULL, 'book-open', 'azul', iif((b.d + b.k) % 15 = 0, 'agente', 'dono')
FROM vol_bloco AS b, vol_p AS p WHERE b.tipo <> 'simulado';

INSERT INTO crono_tarefa_todos (cargo, data, bloco, chave, ordem, texto, meta, unidade, item,
                                descricao, icone, cor, conclui)
SELECT p.cargo, b.data, b.chave, 'tarefa-2', 1,
       CASE b.tipo WHEN 'teoria' THEN 'Assistir às aulas do tópico'
                   WHEN 'leitura' THEN 'Ler as páginas indicadas'
                   ELSE 'Resolver as questões do bloco' END,
       CASE b.tipo WHEN 'teoria' THEN 2 WHEN 'leitura' THEN 20 ELSE 10 + (b.d % 4) * 5 END,
       CASE b.tipo WHEN 'teoria' THEN 'aulas' WHEN 'leitura' THEN 'paginas' ELSE 'questoes' END,
       NULL, iif(b.k = 2, 'Anote a regra que explica cada erro.', NULL), NULL, NULL, 'dono'
FROM vol_bloco AS b, vol_p AS p WHERE b.tipo <> 'simulado';

INSERT INTO crono_bloco_material_todos (cargo, data, bloco, material, ordem)
SELECT p.cargo, b.data, b.chave, x.chave, i.n - 1
FROM vol_bloco AS b JOIN vol_n AS i ON i.n <= 2, vol_p AS p
JOIN vol_mat AS x ON x.n = ((b.d * p.bl + b.k) * 7 + i.n * 3) % p.m + 1
WHERE b.tipo IN ('teoria', 'leitura') AND NOT x.dono;

-- As baterias de cada dia, no primeiro bloco de questões dele (até seis).
INSERT INTO crono_bloco_bateria_todos (cargo, data, bloco, bateria, ordem)
SELECT p.cargo, x.dia, 'bloco-3', x.chave, x.ordem
FROM (SELECT dia, chave, row_number() OVER (PARTITION BY dia ORDER BY b) - 1 AS ordem
      FROM vol_bateria) AS x, vol_p AS p
WHERE x.ordem <= 5 AND p.bl >= 3;

-- Os blocos que retomam um bloco de ontem e os descartados (só no passado).
INSERT INTO crono_bloco_origem_todos (cargo, data, bloco, origem_data, origem_bloco, ordem)
SELECT p.cargo, b.data, b.chave, date(b.data, '-1 day'), 'bloco-2', 0
FROM vol_bloco AS b, vol_p AS p WHERE b.d % 13 = 1 AND b.k = 3 AND b.tipo <> 'simulado';

INSERT INTO crono_bloco_descarte_todos (cargo, data, bloco, plano, motivo)
SELECT p.cargo, b.data, b.chave, d.plano, 'O dono não conseguiu estudar no fim do dia.'
FROM vol_bloco AS b JOIN vol_dia AS d ON d.d = b.d, vol_p AS p
WHERE b.passado AND NOT b.feito AND b.d % 3 = 0 AND b.tipo <> 'simulado';

-- O que o dia tinha antes de uma replanejada (um dia em dez, no passado): no formato do arquivo.
INSERT INTO crono_dia_versao_todos (cargo, data, substituida_por, plano, conteudo)
SELECT p.cargo, d.data, d.plano, coalesce(pa.id, d.plano),
       json_object('data', d.data, 'titulo', 'Dia de teoria',
                   'blocos', json_array(json_object('chave', 'bloco-1', 'tipo', 'teoria',
                                                    'titulo', 'Teoria do tópico do dia',
                                                    'inicio', '07:00', 'minutos', 90)))
FROM vol_dia AS d LEFT JOIN vol_plano AS pa ON pa.w = d.d / 7 - 1, vol_p AS p
WHERE d.passado AND d.d % 10 = 5;

-- O progresso do dono: os blocos concluídos, os objetivos, os tópicos revisados e as sessões de
-- foco do cronômetro antigo (até 20/11/2026, quando ele saiu do app).
-- A conclusão automática (migração 39) pode já ter concluído o bloco pelos itens: fica a dela.
INSERT INTO crono_bloco_feito_todos (cargo, data, bloco, concluido_em)
SELECT p.cargo, b.data, b.chave, datetime(b.data, '+' || b.inicio,
                                          printf('+%d minutes', iif(b.tipo = 'simulado', 210, b.minutos)))
FROM vol_bloco AS b, vol_p AS p WHERE b.feito
ON CONFLICT (cargo, data, bloco) DO NOTHING;

INSERT INTO crono_tarefa_feito_todos (cargo, data, bloco, tarefa, quantidade, atualizado_em, por,
                                      nota)
SELECT t.cargo, t.data, t.bloco, t.chave, coalesce(t.meta, 1), f.concluido_em, t.conclui,
       iif(t.conclui = 'agente', 'Conversa feita: o dono explicou a regra com as próprias palavras.',
           NULL)
FROM crono_tarefa_todos AS t
JOIN crono_bloco_feito_todos AS f ON f.cargo = t.cargo AND f.data = t.data AND f.bloco = t.bloco
WHERE t.cargo = (SELECT cargo FROM vol_p);

INSERT INTO sessao_foco_todos (cargo, inicio, fim, segundos, bloco_data, bloco)
SELECT p.cargo, datetime(b.data, '+' || b.inicio),
       datetime(b.data, '+' || b.inicio, printf('+%d minutes', b.minutos)), b.minutos * 60,
       b.data, b.chave
FROM vol_bloco AS b, vol_p AS p
WHERE b.feito AND b.data < '2026-11-21' AND b.tipo <> 'simulado'
ORDER BY b.data, b.k;

-- As matérias: todos os tópicos estudados, um após o outro, ao longo do período, pelo agente: a
-- marca dele substitui a que o bloco de leitura concluído já deu (migração 64; a linha nova fica
-- com o padrão, a do agente), e a mesma instrução serve a um banco de antes da coluna `plano`.
INSERT OR REPLACE INTO marcacao (item, concluido_em)
SELECT t.chave, date(p.inicio, printf('+%d days', t.i * p.dias / p.nt))
FROM vol_topico AS t, vol_p AS p;

-- ---- As observações, os pedidos e a meta -------------------------------------------------------

SELECT 'fase', 'observacoes';

INSERT INTO ia_lote (formato, chave, autor, escrito_em, importado_em, nota)
SELECT 'observacoes', printf('observacoes-volume-%04d', n), 'claude',
       datetime(date(p.inicio, printf('+%d days', n * (p.dias - 1) / ((p.o + 29) / 30))),
                '+22:00:00'),
       datetime(date(p.inicio, printf('+%d days', n * (p.dias - 1) / ((p.o + 29) / 30))),
                '+22:05:00'),
       printf('Relatório %d da Evolução.', n)
FROM vol_n, vol_p AS p WHERE n <= (p.o + 29) / 30;

INSERT INTO observacao_todos (chave, cargo, tipo, data, texto, base, acao, dia, autor, lote,
                              importado_em, titulo, icone, cor, largura)
SELECT 'obs-' || x.n, p.cargo,
       CASE x.n % 6 WHEN 0 THEN 'situacao' WHEN 1 THEN 'atencao' WHEN 2 THEN 'avanco'
                    WHEN 3 THEN 'recomendacao' WHEN 4 THEN 'conclusao' ELSE 'outro' END,
       date(l.importado_em),
       replace(replace(replace((SELECT texto FROM vol_modelo WHERE nome = 'observacao'),
                               '{TITULO}', printf('**Leitura %d do período.**', x.n)),
                       '{MATERIA}', m.nome), '{N}', x.n),
       'Respostas, cronograma e revisões das últimas quatro semanas.',
       iif(x.n % 3 = 0, 'Manter as baterias de revisão no início do dia.', NULL),
       iif(x.n % 4 = 0, date(l.importado_em, '+1 day'), NULL), 'claude', l.id, l.importado_em,
       printf('Observação %d', x.n), 'chart-line',
       CASE x.n % 4 WHEN 0 THEN 'azul' WHEN 1 THEN 'verde' WHEN 2 THEN 'ambar' ELSE 'violeta' END,
       CASE x.n % 30 % 6 WHEN 0 THEN 'inteira' WHEN 1 THEN 'metade' WHEN 2 THEN 'metade'
                         WHEN 3 THEN 'terco' WHEN 4 THEN 'terco' ELSE 'terco' END
FROM vol_n AS x, vol_p AS p
JOIN ia_lote AS l ON l.chave = printf('observacoes-volume-%04d', (x.n - 1) / 30 + 1)
JOIN vol_materia AS m ON m.i = x.n % p.nm
WHERE x.n <= p.o;

INSERT INTO observacao_etapa_todos (lote, cargo, etapa)
SELECT l.id, p.cargo,
       CASE WHEN CAST(substr(l.chave, 20) AS INTEGER) * 10 < 4 * ((p.o + 29) / 30) THEN 'teoria'
            WHEN CAST(substr(l.chave, 20) AS INTEGER) * 10 < 7 * ((p.o + 29) / 30) THEN 'revisao'
            WHEN CAST(substr(l.chave, 20) AS INTEGER) * 10 < 9 * ((p.o + 29) / 30) THEN 'simulados'
            ELSE 'reta-final' END
FROM ia_lote AS l, vol_p AS p WHERE l.chave GLOB 'observacoes-volume-*';

-- Pedidos de análise de edital em todos os estados (o PDF não precisa existir para a lista).
INSERT INTO pedido (tipo, estado, arquivo, sha256, nome_original, parametros, mensagem, cargo,
                    criado_em, atualizado_em)
SELECT 'analise_edital',
       CASE n % 5 WHEN 0 THEN 'concluido' WHEN 1 THEN 'erro' WHEN 2 THEN 'cancelado'
                  WHEN 3 THEN 'em_andamento' ELSE 'recebido' END,
       printf('arquivos/editais/%064x.pdf', n * 2654435761), printf('%064x', n * 2654435761),
       printf('edital-%d.pdf', n), json_object('dias', json_array('seg', 'qua', 'sex')),
       iif(n % 5 = 1, 'O PDF não tem texto: é uma imagem digitalizada.', NULL),
       iif(n % 5 = 0, p.cargo, NULL),
       datetime(date(p.hoje, printf('-%d days', 60 - n * 5)), '+10:00:00'),
       datetime(date(p.hoje, printf('-%d days', 60 - n * 5)), '+11:00:00')
FROM vol_n, vol_p AS p WHERE n <= 10;

-- ---- O diário de mudanças -----------------------------------------------------------------------

SELECT 'fase', 'diario';

-- Tudo o que aconteceu, na ordem do tempo: as importações dos agentes (uma linha por objeto novo
-- ou alterado, com o tipo, como db_journal_import) e o que o dono fez (as linhas dos gatilhos).
CREATE TEMP TABLE vol_evento (
    instante TEXT, ator TEXT, dominio TEXT, chave TEXT, acao TEXT, detalhe TEXT, ord INTEGER
);
INSERT INTO vol_evento
SELECT criado, 'agente', 'questao', chave, 'criou', json_object('tipo', 'questao'), q
FROM vol_q;
INSERT INTO vol_evento
SELECT datetime(criado, '+1 hour'), 'agente', 'questao', chave, 'alterou',
       json_object('tipo', 'questao'), q
FROM vol_q WHERE versao = 2;
INSERT INTO vol_evento
SELECT criado_em, 'agente', 'questao', chave, 'criou', json_object('tipo', 'texto_base'), 0
FROM texto_base;
INSERT INTO vol_evento
SELECT criado_em, 'agente', 'bateria', chave, 'criou', json_object('tipo', 'bateria'), 0
FROM bateria_todos WHERE cargo = (SELECT cargo FROM vol_p);
INSERT INTO vol_evento
SELECT criado_em, 'agente', 'simulado', chave, 'criou', json_object('tipo', 'simulado'), 1
FROM simulado_todos WHERE cargo = (SELECT cargo FROM vol_p);
INSERT INTO vol_evento
SELECT v.em, 'agente', 'nota', x.chave, iif(v.versao = 1, 'criou', 'alterou'),
       json_object('tipo', 'nota'), x.n
FROM vol_nota AS x JOIN vol_nota_versao AS v ON v.n = x.n;
INSERT INTO vol_evento
SELECT criado, iif(dono, 'dono', 'agente'), 'material', chave, 'criou',
       iif(dono, NULL, json_object('tipo', 'material')), n
FROM vol_mat;
INSERT INTO vol_evento
SELECT excluido_em, 'dono', 'material', chave, 'apagou', NULL, 0
FROM material WHERE excluido_em IS NOT NULL;
INSERT INTO vol_evento
SELECT pl.em, 'agente', 'cronograma', d.data,
       iif(v.data IS NULL, 'criou', 'alterou'), json_object('tipo', 'dia'), d.d
FROM vol_dia AS d JOIN vol_plano AS pl ON pl.id = d.plano
LEFT JOIN crono_dia_versao_todos AS v ON v.cargo = (SELECT cargo FROM vol_p) AND v.data = d.data;
INSERT INTO vol_evento
SELECT pl.em, 'agente', 'cronograma', d.data || '/' || d.bloco, 'criou',
       json_object('tipo', 'descarte'), 0
FROM crono_bloco_descarte_todos AS d JOIN vol_plano AS pl ON pl.id = d.plano
WHERE d.cargo = (SELECT cargo FROM vol_p);
INSERT INTO vol_evento
SELECT importado_em, 'agente', 'observacao', chave, 'criou', json_object('tipo', 'observacao'), id
FROM observacao_todos WHERE cargo = (SELECT cargo FROM vol_p);
INSERT INTO vol_evento
SELECT datetime(concluido_em, '+21 hours'), 'dono', 'edital', item, 'marcou',
       json_object('em', concluido_em), 0
FROM marcacao WHERE item IN (SELECT chave FROM vol_topico);
INSERT INTO vol_evento
SELECT f.estudado_em, 'dono', 'material', f.material, 'estudou', json_object('em', f.estudado_em), 0
FROM material_feito AS f;
INSERT INTO vol_evento
SELECT revisada_em, 'dono', 'nota', nota, 'revisou',
       json_object('revisao', id, 'versao', versao, 'em', revisada_em), id
FROM nota_revisao;
INSERT INTO vol_evento
SELECT favoritada_em, 'dono', 'nota', nota, 'favoritou', NULL, 0 FROM nota_favorita;
INSERT INTO vol_evento
SELECT respondida_em, 'dono', 'questao', questao, 'respondeu',
       json_object('tentativa', id, 'certa', certa, 'contexto', contexto, 'bateria', bateria,
                   'sessao', sessao), id
FROM tentativa;
INSERT INTO vol_evento
SELECT marcada_em, 'dono', 'questao', questao, 'marcou', NULL, 0 FROM questao_marcada;
INSERT INTO vol_evento
SELECT iniciada_em, 'dono', 'simulado', simulado, 'iniciou', json_object('sessao', id), id
FROM simulado_sessao;
INSERT INTO vol_evento
SELECT entregue_em, 'dono', 'simulado', simulado, 'concluiu',
       json_object('sessao', id, 'por', entregue_por, 'nota_centesimos', nota_centesimos), id
FROM simulado_sessao;
INSERT INTO vol_evento
SELECT descartada_em, 'dono', 'simulado', simulado, 'reabriu', json_object('sessao', id), id
FROM simulado_sessao WHERE descartada_em IS NOT NULL;
INSERT INTO vol_evento
SELECT concluido_em, 'dono', 'cronograma', data || '/' || bloco, 'concluiu',
       json_object('em', concluido_em), 0
FROM crono_bloco_feito_todos WHERE cargo = (SELECT cargo FROM vol_p);
INSERT INTO vol_evento
SELECT atualizado_em, por, 'cronograma', data || '/' || bloco || '/' || tarefa, 'marcou',
       json_object('quantidade', quantidade, 'por', por), 0
FROM crono_tarefa_feito_todos WHERE cargo = (SELECT cargo FROM vol_p);
INSERT INTO vol_evento
SELECT criado_em, 'dono', 'pedido', CAST(id AS TEXT), 'criou', json_object('estado', estado), id
FROM pedido;

-- Os pedidos valem para o banco inteiro (sem cargo), como no gatilho.
INSERT INTO mudanca (instante, ator, cargo, dominio, chave, acao, detalhe)
SELECT e.instante, e.ator, iif(e.dominio = 'pedido', NULL, p.cargo), e.dominio, e.chave, e.acao,
       e.detalhe
FROM vol_evento AS e, vol_p AS p ORDER BY e.instante, e.dominio, e.ord, e.chave;

DROP TABLE vol_evento;
