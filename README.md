<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/marca-escuro.png">
    <img src="docs/readme/marca-claro.png" width="880" alt="MentorIA">
  </picture>
</p>

O MentorIA é um app de estudo para concursos integrado ao Claude Code, ao Codex ou ao Gemini CLI. Você envia o edital; o agente monta o cronograma até a prova e prepara o conteúdo de cada dia. Você estuda no app, e o agente acompanha os resultados e ajusta o plano.

Para Linux e Windows. A versão mais recente está em [Releases](https://github.com/dahaka637/mentoria/releases/latest).

<p align="center">
  <a href="https://youtu.be/AsvlfsV4cDM">
    <img src="docs/readme/video-capa.jpg" width="880" alt="Vídeo de apresentação do MentorIA, 1 minuto e 47 segundos: clique para assistir no YouTube">
  </a>
</p>
<p align="center"><a href="https://youtu.be/AsvlfsV4cDM">Assista à apresentação no YouTube (1:47)</a></p>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/cronograma-escuro.png">
  <img src="docs/readme/telas/cronograma-claro.png" alt="O Cronograma com um dia aberto: o simulado, a correção e o bloco de escrita com as discursivas">
</picture>

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-proposta-escuro.png">
    <img src="docs/readme/titulo-proposta-claro.png" width="160" height="48" alt="O que é">
  </picture>
</h2>

O app reúne num lugar só o cronograma, os materiais, as notas, as questões e o registro do desempenho, e o agente trabalha sobre isso: lê o edital, planeja, escreve o conteúdo, corrige o que você escreve e revisa o plano pelos resultados. O app mostra o plano e o conteúdo e registra o progresso, as respostas e uma estimativa do tempo estudado.

Com o app vem o `brain/`, uma base escrita para o agente: o método de preparação, com as fontes de cada recomendação, o manual de operação do app e a memória das sessões. Ela orienta o agente a montar e revisar o plano conforme o edital, a sua rotina e os resultados registrados.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-arquitetura-escuro.png">
    <img src="docs/readme/titulo-arquitetura-claro.png" width="196" height="48" alt="Por dentro">
  </picture>
</h2>

O app é nativo e escrito em C23, sem framework, e Linux e Windows saem do mesmo código. São dois programas sobre duas bibliotecas próprias: o app e a `mentoria-agente`, a ferramenta de linha de comando pela qual o agente consulta e atualiza o banco local. Os detalhes estão em [`docs/arquitetura.md`](docs/arquitetura.md).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/camadas-escuro.png">
  <img src="docs/readme/camadas-claro.png" width="880" alt="As camadas: o app (mentoria) usa a biblioteca da interface (app, ui, render, font, raster, math), e as duas usam a biblioteca de dados (db, import, markdown, png, jpeg, base e o SQLite embutido); a ferramenta dos agentes (mentoria-agente) usa só a de dados. Do sistema vêm o SDL3, a libcurl ou o WinHTTP e a libc">
</picture>

- **Interface**: desenhada pelo programa num rasterizador em CPU, com UI imediata e layout no estilo flexbox. Em cada linha de ladrilhos, a repintura vai do primeiro ao último que mudou; o quadro igual nem chega à janela, e parado o app não desenha nada.
- **Apresentação**: sem GPU por padrão: `wl_shm` no Wayland e a superfície de janela no X11 e no Windows.
- **Texto**: motor TrueType próprio, com o kerning da GPOS e cache de glifos; Inter, Literata, JetBrains Mono e STIX Two Math vão embutidas.
- **Notas**: leitor de Markdown próprio, com o CommonMark 0.31.2 (os 652 exemplos da especificação saem idênticos) e as extensões do GFM; as fórmulas em LaTeX são compostas pelas regras do TeXbook, com a tabela MATH da fonte.
- **Imagens**: decodificadores de PNG e JPEG próprios; o JPEG dá os mesmos pixels da libjpeg-turbo.
- **Dados**: SQLite embutido, com o esquema versionado por migrações e indicadores pré-calculados mantidos por gatilhos, para reduzir as consultas ao histórico de respostas.
- **Código**: as alocações do código do projeto são por arenas; dado de fora vira erro com mensagem, nunca um `assert`.
- **Verificação**: compila sem avisos no GCC, no Clang e no mingw-w64; os testes rodam com o AddressSanitizer e o UndefinedBehaviorSanitizer; os leitores de dados de fora têm fuzzers; as capturas do Linux e do Windows são comparadas pixel a pixel.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-telas-escuro.png">
    <img src="docs/readme/titulo-telas-claro.png" width="269" height="48" alt="O que o app tem">
  </picture>
</h2>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/modulos-escuro.png">
  <img src="docs/readme/modulos-claro.png" width="880" alt="Os módulos. Cronograma: os dias até a prova em blocos, com tópicos, materiais, questões, discursivas e simulados. Edital: matérias, assuntos e tópicos, com o que já foi estudado, as questões respondidas e o acerto. Notas: notas de revisão escritas pelo agente, com fórmulas, tabelas e gráficos. Questões: baterias com a explicação de cada alternativa e discursivas corrigidas com apontamentos no texto. Materiais: vídeos, PDFs e textos de lei ligados aos tópicos. Simulados: a prova inteira com relógio, o gabarito e o resultado por matéria. Evolução: o tempo de estudo estimado, o acerto, a constância e o relatório do agente. Assistente: o chat com o agente no canto do app">
</picture>

<details>
  <summary>Os módulos em texto</summary>

- **Cronograma**: os dias até a prova, em blocos com os tópicos, os materiais, as baterias de questões, as discursivas e os simulados de cada um. Um bloco conclui sozinho quando tudo o que ele pede foi feito.
- **Edital**: matérias, assuntos e tópicos, com o que já foi estudado, as questões respondidas e o acerto de cada um.
- **Notas**: notas de revisão escritas pelo agente, com fórmulas, tabelas, gráficos e chamadas; cada revisão sua fica registrada.
- **Questões**: baterias de treino com a explicação de cada alternativa, e discursivas numa folha pautada, corrigidas pelo agente com apontamentos no próprio texto.
- **Materiais**: vídeos, PDFs e textos de lei ligados aos tópicos, com a duração e o que você já estudou.
- **Simulados**: a prova inteira com relógio, o gabarito e o resultado por matéria.
- **Evolução**: o tempo de estudo estimado, o acerto por matéria e por semana, a constância e o relatório que o agente escreve sobre o período.
- **Assistente**: o chat com o agente no canto do app, para pedidos, dúvidas e a preparação do dia sem sair da tela.

</details>

As capturas abaixo usam dados de exemplo.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/nota-escuro.png">
  <img src="docs/readme/telas/nota-claro.png" alt="Uma nota de revisão sobre regra de três, com fórmulas e o sumário">
</picture>
<p align="center">Uma nota de revisão escrita pelo agente</p>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/questao-escuro.png">
  <img src="docs/readme/telas/questao-claro.png" alt="A correção de uma questão, com a explicação de cada alternativa">
</picture>
<p align="center">A correção de uma questão, com o porquê de cada alternativa</p>

<details>
  <summary>Mais telas: Edital, Simulados, Evolução, discursiva corrigida e Materiais</summary>
  <br>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/edital-escuro.png">
    <img src="docs/readme/telas/edital-claro.png" alt="O Edital, com Língua Portuguesa aberta e o andamento de cada tópico">
  </picture>
  <p align="center">O Edital, com o andamento de cada tópico</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/simulado-escuro.png">
    <img src="docs/readme/telas/simulado-claro.png" alt="O resultado de um simulado, com o gabarito e o desempenho por área">
  </picture>
  <p align="center">O resultado de um simulado</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/evolucao-escuro.png">
    <img src="docs/readme/telas/evolucao-claro.png" alt="A Evolução: horas, questões, etapas da preparação e o desempenho por disciplina">
  </picture>
  <p align="center">A Evolução da preparação</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/evolucao-graficos-escuro.png">
    <img src="docs/readme/telas/evolucao-graficos-claro.png" alt="A Evolução mais abaixo: o mapa de consistência, a taxa de acerto de cada matéria por semana e a atividade de estudo">
  </picture>
  <p align="center">Mais abaixo na Evolução: a consistência, o acerto por semana e a atividade de estudo</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/discursiva-escuro.png">
    <img src="docs/readme/telas/discursiva-claro.png" alt="Uma redação corrigida pelo agente: a nota, os critérios, o texto com os grifos e os apontamentos ao lado">
  </picture>
  <p align="center">Uma redação corrigida pelo agente, com a nota por critério e os apontamentos no texto</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/materiais-escuro.png">
    <img src="docs/readme/telas/materiais-claro.png" alt="Materiais com Conhecimentos Específicos aberta: os materiais de cada assunto do edital, com o tipo, a duração e a caixa Estudado">
  </picture>
  <p align="center">Os materiais de uma matéria, ligados aos assuntos do edital</p>
</details>

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-fluxo-escuro.png">
    <img src="docs/readme/titulo-fluxo-claro.png" width="256" height="48" alt="Como funciona">
  </picture>
</h2>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/fluxo-escuro.png">
  <img src="docs/readme/fluxo-claro.png" width="880" alt="O fluxo. Configuração inicial: você conecta o agente. Para cada edital: você envia o edital, o agente o organiza e monta o cronograma. A cada dia de estudo: você pede o dia, o agente o prepara, você estuda e o agente corrige e ajusta o plano para o dia seguinte">
</picture>

O agente e o app não se comunicam pela rede: tudo passa pelo banco de dados local. O agente lê e grava pela `mentoria-agente` (que também funciona como servidor MCP), e cada importação é conferida e gravada numa transação. Com o app aberto, a tela se atualiza quando o agente grava. Você chama o agente pelo terminal ou pelo chat que fica no canto do app.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-instalar-escuro.png">
    <img src="docs/readme/titulo-instalar-claro.png" width="158" height="48" alt="Instalar">
  </picture>
</h2>

Baixe o arquivo do seu sistema em [Releases](https://github.com/dahaka637/mentoria/releases/latest).

**Linux** (x86-64-v2): extraia o `.tar.gz` e rode `./instalar.sh` dentro da pasta. Ele confere a glibc mínima (2.34) e tenta instalar as dependências que faltarem (SDL3 3.2, libcurl 8, `xdg-open` e um seletor de arquivos) pelo gerenciador de pacotes da distribuição: pacman, apt, dnf ou zypper, pedindo a senha pelo `sudo`. Depois instala o MentorIA em `~/.local`, com o atalho no menu. `./instalar.sh --desinstalar` remove o app e mantém os seus dados.

**Windows** (10 versão 1903 ou mais novo, x86-64): extraia o `.zip` e abra o `mentoria.exe`. A pasta já traz tudo o que ele precisa.

Para o agente, instale e autentique uma das CLIs (Claude Code, Codex ou Gemini CLI). Depois, copie as instruções em Configurações › Agente de IA para conectá-la ao MentorIA.

O app consulta o último release ao abrir e uma vez por dia e avisa quando sai uma versão nova, no rodapé do menu e numa notificação. Atualizar é instalar a nova do mesmo jeito: os dados ficam onde estão. A consulta desliga em Configurações › Procurar atualizações. O que mudou em cada versão está em [`CHANGELOG.md`](CHANGELOG.md).

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-compilar-escuro.png">
    <img src="docs/readme/titulo-compilar-claro.png" width="178" height="48" alt="Compilar">
  </picture>
</h2>

No Linux, com o GCC 15+ e o Clang 19+ (C23 com `#embed`), a SDL3, a libcurl, os cabeçalhos da libwayland-client e o pkg-config. No Arch: `clang gcc sdl3 curl wayland pkgconf`; para gerar a versão do Windows, também `mingw-w64-gcc` e `mingw-w64-binutils`. O que o `check` usa além disso está em [`docs/dependencias.md`](docs/dependencias.md).

```bash
./build.sh            # debug, com os sanitizers, em out/debug/
./build.sh release    # otimizado, em out/release/
./build.sh windows    # os .exe e as DLLs em out/windows/
./build.sh test       # todos os testes, com o GCC e o Clang
./build.sh check      # a verificação completa
./build.sh dist       # os pacotes dos dois sistemas e os arquivos dos releases
```

O `build.sh` baixa o SQLite e o SDL3 do Windows na primeira vez, com a versão e o SHA-256 fixados.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-documentacao-escuro.png">
    <img src="docs/readme/titulo-documentacao-claro.png" width="255" height="48" alt="Documentação">
  </picture>
</h2>

- [`docs/arquitetura.md`](docs/arquitetura.md): como o programa é feito e por quê.
- [`docs/design-visual.md`](docs/design-visual.md): a identidade visual e o comportamento de cada tela.
- [`docs/convencoes.md`](docs/convencoes.md), [`docs/mapa.md`](docs/mapa.md) e [`docs/dependencias.md`](docs/dependencias.md): as regras do código, onde fica cada coisa e o que vem de fora.
- [`docs/versoes.md`](docs/versoes.md) e [`CHANGELOG.md`](CHANGELOG.md): o que o número da versão promete, como uma versão é publicada e o que mudou em cada uma.
- [`brain/`](brain/README.md): o que o agente lê para conduzir o estudo, com o método, a operação do app e o banco de dados por dentro.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-licenca-escuro.png">
    <img src="docs/readme/titulo-licenca-claro.png" width="163" height="48" alt="Licença">
  </picture>
</h2>

O MentorIA tem o código-fonte disponível, sob a [Licença MentorIA 1.0](LICENSE.md). Usar o app para estudar, ler e compilar o código, modificá-lo para uso próprio e contribuir com o projeto é livre e gratuito. O uso comercial (vender, usar em curso, mentoria ou outro serviço pago), a distribuição de versões modificadas e a oferta do programa como serviço dependem de autorização por escrito do autor. As fontes, os ícones e as bibliotecas de terceiros seguem as licenças deles ([`docs/dependencias.md`](docs/dependencias.md)).
