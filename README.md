<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/marca-escuro.png">
    <img src="docs/readme/marca-claro.png" width="880" alt="MentorIA">
  </picture>
</p>

O MentorIA é um app de estudo para concursos que trabalha com um agente de IA no seu computador: o Claude Code, o Codex ou o Gemini CLI. Você envia o edital; o agente monta o plano até a prova, em etapas, e prepara o conteúdo de cada dia. Você estuda no app; o agente acompanha os resultados e ajusta o plano.

Para Linux e Windows. A versão mais recente está em [Releases](https://github.com/dahaka637/mentoria/releases/latest).


https://github.com/user-attachments/assets/36ab23d5-a00c-43dd-8cb2-683a22874044

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-proposta-escuro.png">
    <img src="docs/readme/titulo-proposta-claro.png" width="160" height="48" alt="O que é">
  </picture>
</h2>

O app junta num lugar só o que a preparação usa: o cronograma, os materiais, as notas de revisão, as questões, os simulados e o registro do desempenho. Quem planeja, escreve o conteúdo e corrige é o agente; o app mostra o plano e registra o que você faz: o progresso, as respostas e uma estimativa do tempo estudado.

O agente trabalha a partir do `brain/`, que vem com o app: o método de preparação, as fichas com que ele confere cada entrega, o manual de operação do app e a memória entre as sessões. É por ele que o plano segue o edital, a sua rotina e os seus resultados.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-arquitetura-escuro.png">
    <img src="docs/readme/titulo-arquitetura-claro.png" width="196" height="48" alt="Por dentro">
  </picture>
</h2>

O app é nativo, escrito em C23 sem framework, e Linux e Windows saem do mesmo código. São dois programas sobre duas bibliotecas próprias: o app e a `mentoria-agente`, a ferramenta de linha de comando com que o agente lê e atualiza o banco local. Os detalhes estão em [`docs/arquitetura.md`](docs/arquitetura.md).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/camadas-escuro.png">
  <img src="docs/readme/camadas-claro.png" width="880" alt="As camadas: o app (mentoria) usa a biblioteca da interface (app, ui, render, font, raster, math), e as duas usam a biblioteca de dados (db, import, markdown, png, jpeg, base e o SQLite embutido); a ferramenta dos agentes (mentoria-agente) usa só a de dados. Do sistema vêm o SDL3, a libcurl ou o WinHTTP e a libc">
</picture>

- **Interface**: desenhada pelo próprio programa, num rasterizador em CPU, com UI imediata e layout no estilo flexbox. A repintura cobre só o trecho que mudou, um quadro igual ao anterior nem chega à janela, e com a tela parada o app não desenha nada.
- **Apresentação**: sem GPU por padrão: `wl_shm` no Wayland e a superfície da janela no X11 e no Windows.
- **Texto**: motor TrueType próprio, com o kerning da GPOS e cache de glifos; Inter, Literata, JetBrains Mono e STIX Two Math vão embutidas.
- **Notas**: leitor de Markdown próprio, com o CommonMark 0.31.2 (os 652 exemplos da especificação saem idênticos) e as extensões do GFM; as fórmulas em LaTeX são compostas pelas regras do TeXbook, com a tabela MATH da fonte.
- **Imagens**: decodificadores de PNG e JPEG próprios; o JPEG dá os mesmos pixels da libjpeg-turbo.
- **Dados**: SQLite embutido, com o esquema versionado por migrações; os indicadores ficam pré-calculados em tabelas mantidas por gatilhos, sem varrer o histórico de respostas a cada consulta.
- **Código**: a memória do código próprio vem de arenas; um dado de fora inválido vira erro com mensagem, nunca um `assert`.
- **Verificação**: compila sem avisos no GCC, no Clang e no mingw-w64; os testes rodam com o AddressSanitizer e o UndefinedBehaviorSanitizer; os leitores de dados de fora têm fuzzers; as capturas do Linux e do Windows são comparadas pixel a pixel.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-telas-escuro.png">
    <img src="docs/readme/titulo-telas-claro.png" width="269" height="48" alt="O que o app tem">
  </picture>
</h2>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/readme/modulos-escuro.png">
  <img src="docs/readme/modulos-claro.png" width="880" alt="Os módulos. Cronograma: os dias de cada etapa em blocos, com tópicos, materiais, questões, discursivas e simulados. Edital: matérias, assuntos e tópicos, com o que já foi estudado, as questões respondidas e o acerto. Notas: notas de revisão escritas pelo agente, com fórmulas, tabelas, gráficos, desenhos e cartões de memória. Questões: baterias com a explicação de cada alternativa, com marca-texto e lápis, e discursivas corrigidas com apontamentos no texto. Materiais: vídeos, PDFs, textos de lei e as apostilas que o agente escreve, ligados aos tópicos. Simulados: a prova inteira com relógio, o gabarito e o resultado por matéria. Evolução: as etapas com os dias de cada uma, o tempo de estudo, o acerto e o relatório do agente. Assistente: o chat com o agente no canto do app">
</picture>

<details>
  <summary>Mais telas: Cronograma, nota de revisão, questão, Edital, Simulados, Evolução, discursiva corrigida e Materiais</summary>
  <br>
  <p align="center">As capturas usam dados de exemplo.</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/cronograma-escuro.png">
    <img src="docs/readme/telas/cronograma-claro.png" alt="O Cronograma com um dia aberto: o simulado, a correção e o bloco de escrita com as discursivas">
  </picture>
  <p align="center">Um dia do Cronograma, com o simulado, a correção e o bloco de escrita</p>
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
  <p align="center">A Evolução, com as etapas da preparação</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/telas/evolucao-graficos-escuro.png">
    <img src="docs/readme/telas/evolucao-graficos-claro.png" alt="A Evolução mais abaixo: o mapa de consistência, a taxa de acerto de cada matéria por semana e a atividade de estudo">
  </picture>
  <p align="center">Mais abaixo na Evolução: a constância, o acerto por semana e a atividade de estudo</p>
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
  <img src="docs/readme/fluxo-claro.png" width="880" alt="O fluxo. Configuração inicial: você conecta o agente. Para cada edital: você envia o edital, o agente o analisa e define as etapas com as datas, e monta o cronograma de uma etapa de cada vez. A cada dia de estudo: você pede o dia, o agente o prepara, você estuda e o agente corrige e ajusta o plano para o dia seguinte">
</picture>

O agente e o app não conversam pela rede: tudo passa pelo banco de dados local. O agente lê e grava pela `mentoria-agente`, que também funciona como servidor MCP, e cada importação é validada e gravada numa transação. Com o app aberto, a tela se atualiza quando o agente grava. Você chama o agente pelo chat no canto do app ou pelo terminal.

<h2>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/readme/titulo-instalar-escuro.png">
    <img src="docs/readme/titulo-instalar-claro.png" width="158" height="48" alt="Instalar">
  </picture>
</h2>

Baixe o arquivo do seu sistema em [Releases](https://github.com/dahaka637/mentoria/releases/latest).

**Linux** (x86-64-v2): extraia o `.tar.gz` e rode `./instalar.sh` dentro da pasta. Ele confere a glibc mínima (2.34) e tenta instalar as dependências que faltarem (SDL3 3.2, libcurl 8, `xdg-open` e um seletor de arquivos) pelo gerenciador de pacotes da distribuição: pacman, apt, dnf ou zypper, pedindo a senha pelo `sudo`. Depois instala o MentorIA em `~/.local`, com o atalho no menu. `./instalar.sh --desinstalar` remove o app e mantém os seus dados.

**Windows** (10 versão 1903 ou mais novo, x86-64): baixe e abra o `instalador.exe`. Ele instala o MentorIA só para o seu usuário, sem pedir administrador, com o atalho no menu Iniciar, e o registra em Aplicativos instalados, de onde ele é desinstalado. O instalador ainda não tem a assinatura de código da Microsoft: na primeira vez, o Windows pode avisar que protegeu o computador; clique em "Mais informações" e em "Executar assim mesmo". Sem instalar: extraia o `.zip` e abra o `mentoria.exe`.

Para o agente, instale e entre na sua conta numa das CLIs (Claude Code, Codex ou Gemini CLI) e cole nela as instruções de Configurações › Agente de IA. Use o modelo mais forte da sua conta, no esforço alto: montar o plano e preparar os dias é trabalho pesado, e um modelo fraco faz pior. As apostilas em PDF que o agente escreve são impressas pelo Chrome, Chromium, Edge ou Brave do computador, sem abrir janela: com um deles instalado, não há nada a configurar.

O app se atualiza sozinho: ao abrir, ele procura a versão nova, baixa, confere a assinatura dos arquivos e a instala; se ela não abrir, ele volta à anterior, com os dados como estavam. Aberto, ele procura uma vez por dia e avisa no rodapé do menu. A busca e a instalação sozinha desligam em Configurações. O que mudou em cada versão está em [`CHANGELOG.md`](CHANGELOG.md).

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
