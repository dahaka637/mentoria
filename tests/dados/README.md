# Dados de teste do Cronograma, dos Materiais e das Notas

Arquivos no formato `concurseiro-cronograma` (`brain/API/conteudo/plano.md`) sobre o edital real, embutidos no `tests/test_crono.c` com `#embed`. Não são planos do dono (esses ficam em `dados/cronogramas/`).

- `semana-2026-11-16.json`: a semana de 16 a 22/11/2026, escrita "em 15/11";
- `replanejamento-2026-11-19.json`: o replanejamento de quinta à noite (origens para o que ficou
  para trás);
- `ia-exemplo.json`: o exemplo de `brain/API/conteudo/plano.md`, igual ao do guia (o `./build.sh check` confere);
- `cenarios/*.json`: os 6 cenários do agente planejador (rodízio, simulado, revisão espaçada, reta
  final, dia leve, replanejamento), importados em linha do tempo;
- `check-cronograma.json`: importado pelo executável real no `./build.sh check` (Linux e Wine),
  com dias no fim do calendário aceito, que nunca passam; `check-realocacao.json`, a realocação
  que o mesmo roteiro ensaia nele (`cronograma realocar --simular`).
- `roteiro-quinta.txt`: o roteiro do headless (`--roteiro`) com a semana de teste importada "em
  15/11" e o progresso do dono até quinta, 19/11, às 20:42 (o de `test_progress`, mais 22 min de
  foco na crase, os materiais estudados e as respostas das baterias); as capturas do Cronograma no
  `./build.sh shots` e no `check` o usam;
- `ligacoes-quinta.json`: os dias 19 e 20/11 da semana de teste citando materiais
  (`materiais-exemplo.json`) e baterias de questões; o roteiro o importa por cima da semana;
- `baterias-ligacoes.json`: quatro questões de crase e duas baterias (`questoes-exemplo.json` vem
  antes), as que os blocos de quinta citam;
- `roteiro-edital.txt`: as revisões das notas e as respostas de treino das capturas do Edital
  (colunas de revisão e questões).
- `simulados-exemplo.json`, `roteiro-simulados.txt`, `roteiro-simulados-prova.txt`: a aba Simulados
  (`tests/test_simulados.c`, capturas de `./build.sh shots` e do `check`). A prova inteira de teste
  (35 questões do edital: as 5 de `questoes-exemplo.json` e 30 de exemplo, sem conteúdo real) em
  quatro simulados de domingo (de 210 min); os roteiros usam o passo
  `sim|SIMULADO|INICIO|ENTREGA|RESPOSTAS` para três sessões entregues (01, 08 e 15/11) e, no
  segundo, o Simulado 4 aberto às 09:00 com 11 respostas. Gerados por `gerar_simulados.py` (ao lado;
  da raiz: `python3 -I tests/dados/gerar_simulados.py`); datas de captura: domingo, 22/11/2026,
  10:20.

Notas (`tests/test_notas.c`; o `./build.sh check` as importa pelo executável real, no Linux e no
Wine):

- `notas-exemplo.json`: 6 notas no formato `concurseiro-notas` sobre o edital de Concórdia (base,
  dificuldade, resumo, legislação, comparação e véspera), escritas "em 19/11 às 13:00": quatro com
  o texto em `notas/*.md` ("arquivo") e duas com o markdown no próprio JSON. Leis conferidas no
  Planalto em 19/11/2026 (Lei 14.133/2021, CF art. 37, Decreto 12.807/2025);
- `notas/`: os textos e as imagens que elas citam: `rl-regra-de-tres-setas.png` (PNG RGB, 640×300) e
  `ce-fases-licitacao.jpg` (JPEG baseline 4:2:0, 800×270), desenhadas com a Inter do projeto.

Materiais (`tests/test_material.c`):

- `materiais-exemplo.json`: 19 materiais reais no formato `concurseiro-materiais` sobre o edital
  de Concórdia (11 vídeos e 1 lista do YouTube, conferidos pelo oEmbed e com a duração da página
  do vídeo; 6 textos oficiais; o manual do TCU em PDF), escritos "em 19/11 às 13:00";
- `rede/`: respostas reais do YouTube gravadas em 19/11/2026, para os testes do cache sem rede e
  as capturas: o oEmbed de 11 vídeos e de uma lista (`oembed-<id>.json`,
  `oembed-lista-<id>.json`) e do vídeo que as capturas colam no popup (`CJCksN6jzFI`), e a
  miniatura `mqdefault.jpg` (320×180) de cada um e do primeiro vídeo da lista (`mq-<id>.jpg`);
  `manifesto.txt` é o manifesto do `--rede` do headless com todas elas (`./build.sh shots` e o
  `check` o usam).
