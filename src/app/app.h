// app.h — o aplicativo: estado, tema, navegação e telas.
//
// Não conhece SDL nem o sistema operacional. A cada quadro recebe a entrada, o relógio, o
// tamanho e a escala da janela e um Bitmap onde desenhar; devolve pedidos para a plataforma
// (cursor, sair, quando desenhar o próximo quadro). Isso permite rodar o app inteiro sem janela
// (modo headless, testes).
//
// Ritmo de quadros (o contrato entre app_frame e a plataforma):
//
// - A plataforma desenha um quadro quando chega um evento (todos os pendentes vão juntos,
//   inclusive os que ela não traduz: um quadro sem eventos também vale), quando o quadro
//   anterior pediu animação e quando chega o despertar pedido. Fora isso, dorme: parado, o
//   app não gasta CPU.
// - App_FrameOutput.animating: desenhe o próximo quadro na próxima sincronização vertical, sem
//   dormir (há animação em curso, ou o quadro precisa ser refeito: estado mudado por um clique,
//   hover defasado pelo layout novo).
// - App_FrameOutput.wake_at_us: sem animação, desenhe um quadro neste instante mesmo sem
//   eventos (o relógio de um simulado na virada do segundo, o "Desfazer" que some em 5 s, dicas
//   e atalhos que aparecem em 400 ms, o polegar da rolagem voltando ao repouso). É o mais
//   próximo dos instantes pedidos no quadro; 0 = nenhum. Acordar antes (por um evento) é
//   normal: o app pede de novo no quadro seguinte.
// - App_FrameInput.time_us é o relógio monotônico do quadro, em µs, o mesmo de wake_at_us:
//   todas as animações do quadro usam esse instante.
// - Com App_FrameInput.canvas, um quadro que não muda nada visível (o mouse andando dentro do
//   mesmo botão, um despertar sem efeito) não pinta nem pede apresentação
//   (App_FrameOutput.drawn), e um que muda só uma parte diz qual (dirty): a plataforma entrega ao
//   sistema só o que mudou.
//
// Pedidos ao sistema (o app não fala com o sistema operacional): rede, abrir um link ou arquivo
// com o programa padrão e o seletor de arquivo nativo. O app pede no App_FrameOutput de um
// quadro, com um id (≠ 0) dele; a plataforma faz o trabalho fora do quadro (thread de trabalho,
// diálogo assíncrono), acorda o app quando há resposta e a entrega no App_FrameInput de um
// quadro seguinte, com o mesmo id. O app nunca espera. Texto: com App_FrameOutput.text_input, a
// plataforma liga a entrada de texto do sistema (IME, teclado virtual) e transforma o atalho de
// colar em INPUT_EVENT_PASTE; App_FrameOutput.clipboard vai para a área de transferência.

#ifndef APP_H
#define APP_H

#include "base/base.h"
#include "db/db.h"
#include "ui/ui.h"

// Versão mostrada em Configurações e informada ao sistema pela plataforma: a do build.sh (VERSAO),
// a mesma das bibliotecas e dos recursos do .exe (src/targets/mentoria_bibliotecas.h).
#ifndef MENTORIA_VERSAO
#    error "o build.sh define MENTORIA_VERSAO"
#endif
#define APP_VERSION MENTORIA_VERSAO

typedef enum : u8 {
    APP_SCREEN_CRONOGRAMA, // a tela em que o app abre, no dia de estudo de hoje
    APP_SCREEN_EDITAL,
    APP_SCREEN_NOTAS,
    APP_SCREEN_QUESTOES,
    APP_SCREEN_MATERIAIS,
    APP_SCREEN_SIMULADOS,
    APP_SCREEN_EVOLUCAO,
    APP_SCREEN_CONFIGURACOES,
    APP_SCREEN_COUNT
} App_Screen;

typedef enum : u8 {
    APP_THEME_SYSTEM, // segue o sistema operacional
    APP_THEME_LIGHT,
    APP_THEME_DARK,
} App_ThemeChoice;

// Data e hora locais (calendário gregoriano, fuso do sistema). Uma data que não existe (31 de
// abril, ano fora de 1..9999), cujo dia da semana não confere com app_date_weekday ou com hora
// fora de 0..23:59:59 é tratada como ausente: o Cronograma espera um relógio válido para escolher o
// dia de hoje, e nada de progresso é gravado sem ele.
typedef struct App_DateTime {
    i32 year;
    i32 month;   // 1..12
    i32 day;     // 1..31
    i32 weekday; // 0 = domingo .. 6 = sábado
    i32 hour;    // 0..23
    i32 minute;  // 0..59
    i32 second;  // 0..59 (o segundo bissexto chega como 59)
} App_DateTime;

// Tempos do quadro anterior medidos pela plataforma (mostrados no painel de desempenho, F12).
typedef struct App_FrameStats {
    f64 frame_ms;   // app_frame inteiro
    f64 present_ms; // entrega do quadro ao sistema
} App_FrameStats;

// ---- Rede -------------------------------------------------------------------------------------
// GET HTTPS feito pela plataforma, numa thread de trabalho (Linux: libcurl; Windows: WinHTTP),
// com poucas conexões ao mesmo tempo, tempo-limite de APP_FETCH_TIMEOUT_MS e só para os hosts
// permitidos (docs/arquitetura.md, "Rede"); sem redirecionamento. O modo headless não tem rede:
// responde de um manifesto de arquivos (--rede) ou como sem conexão.

#define APP_FETCH_MAX_BYTES (4u << 20u) // teto de max_bytes

typedef struct App_FetchRequest {
    u64 id;
    Str8 url;      // https://<host permitido>/...; a plataforma recusa qualquer outra
    u32 max_bytes; // corpo maior que isso é falha (APP_FETCH_TOO_LARGE); até APP_FETCH_MAX_BYTES
} App_FetchRequest;

typedef enum : u8 {
    APP_FETCH_OK,        // houve resposta HTTP: http_status e o corpo (qualquer status)
    APP_FETCH_OFFLINE,   // sem rede: nome, conexão ou TLS falharam
    APP_FETCH_TIMEOUT,   // passou do tempo-limite
    APP_FETCH_TOO_LARGE, // o corpo passou de max_bytes
    APP_FETCH_REFUSED,   // a URL não é https para um host permitido (não saiu do computador)
    APP_FETCH_CANCELLED, // a plataforma está fechando (o app não recebe este; vale para o log)
} App_FetchStatus;

typedef struct App_FetchResult {
    u64 id;
    App_FetchStatus status;
    i32 http_status; // com APP_FETCH_OK
    Str8 body;       // com APP_FETCH_OK; vale durante o app_frame que o recebe
} App_FetchResult;

// ---- Abrir com o programa padrão -------------------------------------------------------------

typedef struct App_OpenRequest {
    u64 id;      // 0 = nenhum pedido
    Str8 target; // http(s)://... (o navegador) ou o caminho completo de um arquivo local
} App_OpenRequest;

typedef enum : u8 {
    APP_OPEN_OK,        // o sistema aceitou abrir
    APP_OPEN_NOT_FOUND, // arquivo local que não existe (nada abriu)
    APP_OPEN_PROGRAM,   // arquivo local que é um programa (.exe, .sh...): recusado, nada abriu
    APP_OPEN_INVALID,   // nem http(s), nem caminho completo
    APP_OPEN_FAILED,    // o sistema recusou (sem navegador, sem programa para o tipo...)
} App_OpenStatus;

typedef struct App_OpenResult {
    u64 id; // 0 = nenhum resultado
    App_OpenStatus status;
} App_OpenResult;

// ---- Seletor de arquivo nativo ----------------------------------------------------------------

typedef struct App_FileRequest {
    u64 id; // 0 = nenhum pedido
    // Um filtro opcional, além de "Todos os arquivos": nome ("PDF") e extensões separadas por
    // ';' ("pdf"); vazio = só "Todos os arquivos".
    Str8 filter_name;
    Str8 filter_pattern;
} App_FileRequest;

typedef enum : u8 {
    APP_FILE_CHOSEN,    // `path` é o arquivo escolhido (caminho completo, UTF-8)
    APP_FILE_CANCELLED, // a pessoa fechou o seletor
    APP_FILE_FAILED,    // o sistema não mostrou o seletor
} App_FileStatus;

typedef struct App_FileResult {
    u64 id; // 0 = nenhum resultado
    App_FileStatus status;
    Str8 path; // vale durante o app_frame que o recebe
} App_FileResult;

// ---- O assistente de IA ----------------------------------------------------------------------
// docs/arquitetura.md, "Assistente de IA". O app pede à plataforma que rode a ferramenta dos
// agentes (mentoria-agente, ao lado do programa) sem janela e sem esperar, com "--banco <o banco
// aberto>" antes de `args`: o runner de um pedido do chat ("assistente", "rodar", "--turno", "12")
// ou o teste do agente. O resultado volta pelo banco (o vigia acorda o app); só a falha de
// começar volta pela plataforma (App_FrameInput.agent_failed).

#define APP_AGENT_ARGS_MAX 6u

typedef struct App_AgentRun {
    u64 id; // 0 = nenhum pedido
    Str8 args[APP_AGENT_ARGS_MAX];
    u32 count;
} App_AgentRun;

typedef struct App_FrameInput {
    const Input *input;
    // Pixels por unidade do sistema (a escala do monitor: 1 a 100%, 2 a 200%). O app tira dela os
    // pixels por dp, multiplicando pelo zoom e pelo ajuste da janela (docs/design-visual.md,
    // "Janela, coluna e pontos de quebra"). Inválida (≤ 0, NaN, infinita), vale 1.
    f32 display_scale;
    bool system_dark; // o sistema prefere tema escuro
    // Relógio monotônico, em µs, no instante do quadro: não volta nem pula com o relógio do
    // sistema; só diferenças têm sentido (durações, animações, wake_at_us). Um valor menor que
    // o do quadro anterior vale como o anterior.
    u64 time_us;
    App_DateTime local; // data e hora locais no instante do quadro (calendário, virada do dia)
    App_FrameStats stats;
    // O que o alvo já mostra (render.h, "Quadro igual"), de quem é dono dos pixels: com ele, o
    // quadro que pintaria os mesmos pixels não é pintado (App_FrameOutput.drawn). nullptr: o alvo
    // é pintado inteiro a cada quadro.
    R_Canvas *canvas;
    // As threads da plataforma para o desenho (render.h, "Trabalho em paralelo"): o alvo e o fundo
    // da janela pintados em faixas paralelas, com os mesmos pixels. nullptr: numa thread só.
    const R_Executor *executor;
    // Respostas aos pedidos de quadros anteriores (ver "Pedidos ao sistema"), válidas durante a
    // chamada.
    const App_FetchResult *fetched;
    u32 fetched_count;
    App_OpenResult opened;
    App_FileResult chosen;
    // O pedido de rodar a ferramenta dos agentes (App_AgentRun.id) que não começou: o sistema
    // recusou o processo ou não há banco em arquivo (o motivo vai para o log); 0 = nenhum.
    u64 agent_failed;
    // A cópia do quadro anterior (App_FrameOutput.clipboard) que o sistema recusou (o motivo vai
    // para o log): o app avisa, em vez de deixar valer o "copiado" que já disse.
    bool clipboard_failed;
    // O banco aberto (docs/arquitetura.md, "App aberto"): `db_watched`, a plataforma vigia o
    // arquivo -wal dele e acorda o app quando outro processo grava (sem vigia, o app confere
    // sozinho a cada 2 s com a janela visível, pedindo o despertar); `db_changed`, o vigia viu uma
    // gravação desde o quadro anterior (o app confere o diário neste quadro).
    bool db_watched;
    bool db_changed;
    // As notificações (docs/arquitetura.md, "Notificações"): `away`, a janela está sem foco,
    // minimizada ou oculta (as notificações vão para a pilha de fora, se a plataforma sabe
    // mostrá-la: `overlay`, com app_overlay_frame; sem ela, ficam dentro, esperando o foco).
    bool away;
    bool overlay;
    // A árvore semântica do quadro (ui.h, "Semântica"): quem lê os controles sem os pixels (os
    // testes; a ponte com os leitores de tela) pede, e ela fica na ui do app (ui_access) até o
    // quadro seguinte. Desligada, o quadro custa o mesmo.
    bool semantics;
} App_FrameInput;

typedef struct App_FrameOutput {
    UI_Cursor cursor;
    // O cursor desenhado pelo app (a ponta da ferramenta das marcações) no lugar de `cursor`: ARGB
    // não pré-multiplicado, com o ponto quente em px; vazio = o do sistema. `cursor_key` muda com a
    // imagem (a plataforma guarda o cursor feito). A imagem vale até o próximo app_frame.
    Bitmap cursor_image;
    i32 cursor_hot_x, cursor_hot_y;
    u64 cursor_key;
    // O quadro mudou pixels do alvo, só em `dirty` (px): apresente-o. false com o alvo vazio ou
    // quando ele já mostrava este quadro (App_FrameInput.canvas): os pixels ficaram como estavam.
    bool drawn;
    RectI dirty;
    bool quit;      // o usuário pediu para sair (Ctrl+Q)
    bool animating; // desenhe o próximo quadro na próxima sincronização vertical
    u64 wake_at_us; // sem animação: desenhe um quadro neste instante (relógio de time_us); 0 =
                    // nenhum
    // Um campo de texto tem o foco: ligue a entrada de texto do sistema, com a janela de
    // candidatos do IME junto de text_input_rect (px do alvo); desligue quando isto apagar.
    bool text_input;
    Rect text_input_rect;
    Str8 clipboard; // para a área de transferência (vazio = nada); vale até o próximo app_frame
    // Pedidos novos deste quadro (ver "Pedidos ao sistema"); valem até o próximo app_frame.
    const App_FetchRequest *fetches;
    u32 fetch_count;
    App_OpenRequest open;
    App_FileRequest choose_file;
    // Uma notificação chegou com a janela sem foco e sem pilha de fora: peça atenção na barra de
    // tarefas (o piscar do sistema).
    bool attention;
    // O assistente de IA: rodar a ferramenta dos agentes (um pedido por quadro) e matar o processo
    // (e o grupo dele) de um pedido cancelado (0 = nenhum).
    App_AgentRun agent_run;
    i64 agent_kill;
} App_FrameOutput;

typedef struct App App;

// O que a plataforma entrega ao app na criação.
typedef struct App_Config {
    // Banco já aberto pela plataforma (o app não o fecha; ele precisa continuar aberto até
    // app_destroy). nullptr quando não há banco — sem tentativa (testes) ou porque a abertura
    // falhou; nesse caso `db_error` diz o motivo, que o app mostra na aba Edital.
    Db *db;
    Str8 db_error; // copiado pelo app; pode ser vazio
    // A plataforma tem rede de verdade: o app consulta o GitHub pela versão mais nova (a busca de
    // atualizações, docs/versoes.md). As capturas e os testes não ligam.
    bool updates;
} App_Config;

// Carrega as fontes embutidas, as preferências (tema, escala, reduzir movimento) e o edital do
// cargo ativo, e prepara o estado. nullptr em falha das fontes embutidas (motivo no log); falha
// do banco não impede o app de abrir: a aba Edital mostra o motivo.
[[nodiscard]] App *app_create(const App_Config *config);
// A abertura (docs/arquitetura.md, "Abertura"): a plataforma cria o app sem banco (só as fontes e o
// estado, o bastante para app_splash_frame), abre o banco fora da linha principal e o entrega
// aqui, antes do primeiro app_frame: as preferências e o edital são lidos agora, e o banco recebe
// a marca de fechamento sujo (db_mark_open; app_destroy a apaga). No primeiro quadro com relógio,
// os simulados cujo tempo acabou com o app fechado são entregues (db_simulado_deliver_overdue).
// Uma vez só, com o app ainda sem banco; `db` nulo com `db_error` = o banco não abriu (o app
// mostra o motivo).
void app_attach_db(App *app, Db *db, Str8 db_error);

// O que a atualização automática da abertura fez (docs/versoes.md, "A atualização automática"),
// dito uma vez, numa notificação sucinta, depois do primeiro quadro: esta versão acabou de ser
// instalada por cima da `previous` ("X.Y.Z"; vazio = não), com o botão para a página do que mudou;
// ou a versão `failed` foi instalada, não abriu e foi desfeita (vazio = não).
void app_update_report(App *app, Str8 previous, Str8 failed);

// A versão `version` ("X.Y.Z") saiu, mas a rede é lenta: o download dela segue com o app aberto, e
// ela é instalada na próxima abertura. O aviso da versão nova diz isso, em vez de mandar à página.
void app_update_pending(App *app, Str8 version);

// A instalação está em `folder`, uma pasta que só o administrador altera, e por isso as versões
// novas não vêm sozinhas: o aviso da versão nova e Configurações dizem isso e sugerem `hint` (a
// pasta do usuário). `installer`: instalar pelo instalador do release, que usa a pasta do usuário
// (o Windows); senão, instalar de novo só para o usuário (o Linux, instalado como root).
void app_update_protected(App *app, Str8 folder, Str8 hint, bool installer);

// O que a busca de atualizações faz ao achar a versão `version` ("X.Y.Z"; outra coisa é ignorada),
// sem a rede: as capturas do headless (o aviso da versão nova).
void app_update_announce(App *app, Str8 version);

// Os tutoriais (docs/arquitetura.md, "Tutoriais"): passeios pelas telas de verdade com um concurso
// de exemplo (um banco embutido, só em memória: o banco de quem usa não recebe nada dele). O da
// primeira abertura (as boas-vindas, os módulos e as Configurações, com a conexão do agente)
// aparece sozinho; o tour completo (todos os módulos, na ordem do menu), sob demanda, pela bússola
// no canto da tela (até ser visto ou ignorado); o de cada módulo, mais detalhado, pelo painel
// Tutoriais em Configurações.
typedef enum : u8 {
    APP_TOUR_INICIO,   // o da primeira abertura
    APP_TOUR_COMPLETO, // o tour completo: todos os módulos, menos Configurações (o da bússola)
    APP_TOUR_CRONOGRAMA,
    APP_TOUR_EDITAL,
    APP_TOUR_NOTAS,
    APP_TOUR_QUESTOES,
    APP_TOUR_MATERIAIS,
    APP_TOUR_SIMULADOS,
    APP_TOUR_EVOLUCAO,
    APP_TOUR_CONFIGURACOES,
    APP_TOUR_CHAPTER_COUNT,
} App_TourChapter;

// A plataforma decide quando mostrar o da primeira abertura, depois de app_attach_db:
// - app_tutorial_seen: o banco já registra o da primeira abertura (configuracao.tutorial_visto).
//   Sem banco, true (não há o que mostrar).
// - app_tutorial_start: começa o tutorial `chapter` no passo `step` dele (0 = o primeiro; o
//   headless captura os outros). false sem banco ou com um já em curso.
// - app_tutorial_beacons: as bússolas aparecem mesmo sem o da primeira abertura visto (o headless,
//   para capturá-las).
[[nodiscard]] bool app_tutorial_seen(App *app);
bool app_tutorial_start(App *app, App_TourChapter chapter, u32 step);
void app_tutorial_beacons(App *app);

// A preparação das telas na abertura (docs/arquitetura.md, "Abertura"): depois do primeiro quadro
// (o hoje, a geometria e o tema já conhecidos), uma etapa por tela, em qualquer ordem, deixa na
// memória o que a primeira visita a ela leria do banco (o passo de dados e a cópia da busca de
// Materiais): a primeira visita a cada aba só desenha. Quantas etapas há, o que a abertura diz
// enquanto faz cada uma ("Preparando as notas…") e a etapa em si (sem banco, nada).
u32 app_prepare_steps(void);
Str8 app_prepare_label(u32 step);
void app_prepare(App *app, u32 step);

// O quadro da abertura (docs/design-visual.md, "Abertura"): a marca, o nome, a frase, a barra do
// carregamento com a porcentagem e a etapa, sempre no tema escuro, numa janela sem moldura.
typedef struct App_SplashInput {
    f32 display_scale; // pixels por unidade do sistema (a janela da abertura tem tamanho fixo)
    u64 time_us;       // o relógio de App_FrameInput
    u64 start_us;      // quando a abertura apareceu: a entrada (o fade e o "M" crescendo) conta daí
    f32 progress;      // 0 a 1: o que a barra mostra
    Str8 status;       // a etapa ("Abrindo o banco de dados…")
} App_SplashInput;
#define APP_SPLASH_WIDTH  880.0f // o tamanho da janela da abertura, em unidades do sistema
#define APP_SPLASH_HEIGHT 495.0f
void app_splash_frame(App *app, const App_SplashInput *input, Bitmap target);
// O texto da etapa `stage` da abertura (docs/arquitetura.md, "Abertura"): 0, o banco; 1, as
// preferências e o edital; 2, a janela do app; 3, a tela `step` (app_prepare_label); 4 em diante, o
// fim ("Pronto", ou, sem banco, "Abrindo sem o banco de dados").
Str8 app_splash_label(u32 stage, u32 step, bool has_db);
// A abertura acabou (a janela dela fechou): devolve o que só ela usava (o fundo dela e os desenhos
// da marca e do anel). Um app_splash_frame depois desenha tudo de novo.
void app_splash_end(App *app);

// A marca do app em `size` × `size` px com transparência (0xAARRGGBB, não pré-multiplicado), na
// arena: os ícones da janela e do .exe (o headless grava com --icone).
[[nodiscard]] Bitmap app_logo_bitmap(App *app, Arena *arena, i32 size);
// Tenta mais algumas vezes as gravações que o banco ocupado segurou (a fila; o que ele ainda
// recusar fica no log), apaga a marca de fechamento sujo de app_attach_db (db_mark_closed) e libera
// tudo. A plataforma para o vigia do banco antes. Sem app_destroy (processo morto, queda de
// energia), a marca fica: a abertura seguinte confere o banco inteiro.
void app_destroy(App *app);

// Desenha um quadro inteiro em `target` (o tamanho do alvo é o tamanho da janela). Com o alvo
// vazio (largura ou altura 0: janela minimizada), não desenha, mas trata a entrada e os
// temporizadores (o relógio de um simulado, a fila do YouTube, a virada do dia) e devolve
// wake_at_us: a plataforma continua chamando app_frame nesses despertares.
void app_frame(App *app, const App_FrameInput *input, Bitmap target, App_FrameOutput *output);

// ---- A pilha de fora das notificações (docs/arquitetura.md, "Notificações") ---------------------
//
// Com a janela sem foco ou minimizada (App_FrameInput.away) e a plataforma sabendo pôr uma folha
// transparente sobre a área de trabalho (App_FrameInput.overlay: a camada do Wayland, a janela em
// camadas do Windows), as notificações aparecem nela, no canto superior direito da tela. Depois de
// cada app_frame, a plataforma pergunta app_overlay_wanted: true = a folha deve existir agora (com
// os cartões, ou a saída animada deles), com APP_OVERLAY_WIDTH dp de largura e a altura da tela,
// até APP_OVERLAY_HEIGHT dp, ancorada no canto. Então chama app_overlay_frame com o alvo da folha.
#define APP_OVERLAY_WIDTH   420.0f
#define APP_OVERLAY_HEIGHT  880.0f
#define APP_OVERLAY_REGIONS 4u // os cartões à vista: onde a folha recebe o mouse

bool app_overlay_wanted(const App *app);

typedef struct App_OverlayInput {
    const Input *input; // o mouse na folha (px dela) e os cliques; vale durante a chamada
    f32 scale;          // px por dp da folha (a escala do monitor dela); inválida vale 1
    u64 time_us;        // o relógio de App_FrameInput.time_us
} App_OverlayInput;

typedef struct App_OverlayOutput {
    bool animating; // pinte a folha de novo no próximo quadro
    u64 wake_at_us; // sem animação: pinte neste instante (0 = nenhum)
    UI_Cursor cursor;
    // Onde a folha recebe o mouse (px): os cartões. No resto, o clique passa para o que está atrás.
    RectI regions[APP_OVERLAY_REGIONS];
    u32 region_count;
    bool activate; // um clique pediu o app: traga a janela para a frente (restaurada, com foco)
} App_OverlayOutput;

// Pinta a pilha de fora em `target` (ARGB pré-multiplicado, transparente fora dos cartões e do
// brilho deles: render.h, r_end_transparent), com `scratch` do mesmo tamanho emprestado pela
// plataforma. Chame depois do app_frame do mesmo instante (ele anda o tempo e as fases).
void app_overlay_frame(App *app, const App_OverlayInput *input, Bitmap target, Bitmap scratch,
                       App_OverlayOutput *output);

// Onde o alvo de width × height descrito por `a` pode diferir do descrito por `b` (dois alvos desse
// tamanho, com os canvas que app_frame mantém): a plataforma que alterna buffers manda à tela só
// isso ao trocar de um para o outro (r_canvas_difference, render.h). O alvo inteiro se `a` não
// descreve um quadro desse tamanho (zerado: quem pintou por fora dele, como a abertura) ou se `b`
// não conhece nada; vazio se têm o mesmo quadro.
RectI app_canvas_difference(const R_Canvas *a, const R_Canvas *b, i32 width, i32 height);

// Controle direto do estado (modo headless e testes): vale como se fosse o estado inicial (sem
// animação de entrada) e não é gravado no banco. As escolhas do usuário (cliques, atalhos) são
// gravadas como preferências.
void app_set_screen(App *app, App_Screen screen);
App_Screen app_screen(const App *app);
void app_set_theme(App *app, App_ThemeChoice theme);
void app_set_zoom(App *app, f32 zoom); // multiplica a escala do sistema e o ajuste; em [0.5, 3]
// "Reduzir movimento": as animações assentam na hora (UI_FrameParams.reduce_motion).
void app_set_reduce_motion(App *app, bool reduce);
// Abre a matéria de chave completa `key` (Db_Item.key de uma matéria do cargo ativo,
// "<edital>/<cargo>/<materia>"): na aba Materiais, se ela é a tela atual; senão, na aba Edital,
// onde ela abre no lugar junto das que já estavam abertas (e fica lembrada no banco). false se não
// há edital ou a chave não é de uma matéria.
[[nodiscard]] bool app_open_materia(App *app, Str8 key);
// Abre o popup Editar do material de chave `key` no primeiro quadro em que a matéria dele é
// construída na aba Materiais (abra a matéria com app_open_materia). Chave que não é de um
// material vivo dessa matéria: nada acontece. Para capturas e testes.
void app_edit_material(App *app, Str8 key);
// Mostra na aba Notas o documento `markdown` (o dialeto de brain/API/conteudo/markdown.md) com as
// imagens dele (Db_NoteImage: nome, tipo, largura, altura e bytes; tudo é copiado), pelo
// renderizador de documento, na coluna inteira, no lugar da lista. `key` identifica
// o documento na sessão (o aberto dos recolhíveis). Para capturas e testes do renderizador (um
// markdown solto, fora do banco). A vitrine dos componentes (app_vitrine.c): cada peça do app
// sozinha, nos estados dela, no lugar do conteúdo da tela. Só para as capturas (o headless,
// --vitrine).
void app_show_showcase(App *app);

void app_show_document(App *app, Str8 key, Str8 markdown, const Db_NoteImage *images,
                       u32 image_count);
// Abre a leitura da nota viva `key` do banco na aba Notas, como o clique na lista (sem animação de
// entrada). false se não há banco ou a nota não é viva no cargo ativo (o motivo vai para o log).
// Para capturas e testes.
[[nodiscard]] bool app_show_note(App *app, Str8 key);
// Abre a bateria de chave `battery_key` na aba Questões, na tela de resolver (no fim dela, se todas
// as questões já foram respondidas), a partir da tela atual: o "voltar" da bateria leva de volta
// para ela. Vale no quadro seguinte (pode ser chamada durante a construção de uma tela). Chave
// que não é de uma bateria viva do cargo ativo: a aba mostra o motivo no lugar da bateria.
void app_open_battery(App *app, Str8 battery_key);
// Abre a discursiva de chave `key` na aba Questões (a última resposta, ou a folha se ainda não há
// nenhuma), a partir da tela atual; `key` vazia abre o acervo da capa. Vale no quadro
// seguinte. Chave que não é de uma discursiva viva do cargo ativo: a página mostra o motivo.
void app_open_discursive(App *app, Str8 key);
// Abre a nota de chave `key` na aba Notas, na leitura, a partir da tela atual (o "voltar" da
// leitura leva à lista de Notas). Vale no quadro seguinte. Chave que não é de nota viva: a aba
// mostra a lista.
void app_open_note(App *app, Str8 key);
// A etapa da aba Questões: "" (a capa, as matérias fechadas), "materia" (um cartão aberto) e
// "topico" (a página do tópico), "aba-historico" e "discursivas" (as outras abas da capa),
// "resolver" (a questão sem resposta), "correcao" (a questão já respondida, com a correção), "fim"
// (o resumo da bateria), "revisao" (a lista de correções dos erros) ou, numa discursiva aberta,
// "discursiva-folha" e "discursiva-curta" (escrevendo), "discursiva-aguardando",
// "discursiva-conferida" e "discursiva-corrigida". Para as capturas e os testes.
Str8 app_questoes_stage(const App *app);

// O que app_open_simulado abre.
typedef enum : u8 {
    APP_SIMULADO_PROVA,     // a prova (começa o simulado, ou retoma a sessão aberta)
    APP_SIMULADO_RESULTADO, // o resultado da última sessão entregue do simulado
    APP_SIMULADO_CORRECAO,  // a correção dela, questão a questão
    APP_SIMULADO_CARTAO,    // o cartão dele na lista, aberto e à vista (de onde o dono começa)
} App_SimuladoOpen;
// Abre na aba Simulados o simulado de chave `key`, no primeiro quadro em que o relógio é válido
// (começar a prova grava a sessão no banco, com a data e a hora desse quadro). Chave que não é de
// um simulado do cargo, ou sem sessão entregue para o resultado e a correção: avisa e fica na
// lista. Para capturas e testes.
void app_open_simulado(App *app, Str8 key, App_SimuladoOpen what);

Str8 app_screen_slug(App_Screen screen);  // "cronograma", "edital", ... (nomes de arquivo, CLI)
Str8 app_screen_title(App_Screen screen); // "Cronograma", "Edital", "Questões", ...

// Dia da semana (0 = domingo .. 6 = sábado) da data, ou -1 se ela não existe (ano fora de
// 1..9999, mês fora de 1..12, dia fora do mês). Para quem monta um App_DateTime sem relógio
// (modo headless, testes); o app usa a mesma regra para validar o App_DateTime que recebe.
i32 app_date_weekday(i32 year, i32 month, i32 day);

#endif // APP_H
