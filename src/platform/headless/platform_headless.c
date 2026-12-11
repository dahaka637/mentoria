// platform_headless.c — plataforma sem janela: o main do mentoria-headless, que renderiza
// telas do app em arquivos PNG (agentes, conferência visual, comparação entre sistemas).
//
// Uso: mentoria-headless --out DIR [--screen <slug>|todas] [--theme claro|escuro|todos]
//                        [--size LxA] [--scale S] [--date AAAA-MM-DD] [--hora HH:MM]
//                        [--mouse X,Y] [--frames N] [--clique X,Y]...
//                        [--botao voltar|avancar|direito]... [--tecla TECLA]...
//                        [--segurar TECLA]...
//                        [--banco ARQUIVO] [--importar ARQUIVO.json]... [--roteiro ARQUIVO]
//                        [--abrir CHAVE] [--marcar CHAVE]...
//                        [--editar CHAVE] [--escolher ARQUIVO] [--digitar TEXTO]...
//                        [--colar TEXTO]...
//                        [--rede MANIFESTO] [--documento ARQUIVO.md] [--nota CHAVE]
//                        [--simulado CHAVE[/resultado|/correcao]] [--bateria CHAVE]
//                        [--abertura PORCENTAGEM] [--icone] [--gravar ARQUIVO]
//                        [--tutorial CAPITULO[:PASSO]] [--bussolas] [--semantica] [--nome NOME]
//
// --nome dá o nome da captura (DIR/<NOME>-<tema>.png) no lugar do da tela ou da etapa: duas
// capturas da mesma etapa (o resolver com as marcações ao lado do resolver de sempre).
//
// --semantica grava, ao lado de cada captura, a árvore semântica dela (<nome>-<tema>.txt: o
// papel, o nome, o valor e o estado de cada controle, um por linha; ui.h, "Semântica"): a tela
// para quem não vê os pixels.
//
// Os tutoriais: --tutorial C:P começa o tutorial C (inicio, completo, cronograma, edital, notas,
// questoes, materiais, simulados, evolucao ou configuracoes) no passo P dele (0 = o primeiro), com
// o banco de exemplo embutido, e grava DIR/tutorial-<C>-<P>-<tema>.png (docs/arquitetura.md,
// "Tutoriais"); as paradas com o cursor andando pedem --frames. --bussolas mostra a bússola de
// cada tela (como depois do da primeira abertura). --atualizacao CASO (até 4) diz ao app o que a
// atualização automática diria (feita:X.Y.Z, desfeita:X.Y.Z, nova:X.Y.Z, baixando:X.Y.Z,
// protegida-windows, protegida-linux): as notificações dela e o aviso da pasta protegida em
// Configurações.
//
// A marca: --abertura P grava a tela de abertura (docs/design-visual.md, "Abertura") com a barra em
// P% e a entrada concluída, do tamanho da janela dela (880 × 495 unidades, vezes --scale), em
// DIR/abertura.png (ou DIR/<--nome>.png), com a linha da etapa daquela porcentagem ou a de
// --abertura-linha (as da atualização automática); --icone grava a marca com transparência em
// DIR/mentoria-<lado>.png, nos lados de 16 a 512 px (os ícones da janela, do .exe e do atalho:
// scripts/gerar_icone.py). As duas dispensam as capturas das telas.
//
// Dados: cada captura abre o banco de --banco (padrão ":memory:", um banco novo e vazio por
// captura; nunca use o banco real do usuário), importa os arquivos de --importar na ordem dada
// (edital, cronograma, materiais ou notas, pelo campo "formato"; os três últimos entram com o
// "agora" de --date e --hora, e as notas leem os arquivos que citam, ao lado do JSON), marca como
// concluídos os itens de --marcar (chaves completas, com a data de --date) e aplica o --roteiro:
// uma linha por passo, campos separados por '|', na ordem do arquivo, pelas mesmas funções do banco
// que o app usa (linhas vazias e começadas por '#' são ignoradas; caminhos relativos à pasta em que
// o headless roda):
//   edital|ARQUIVO.json                          importa um edital
//   crono|ARQUIVO.json|AAAA-MM-DD HH:MM:SS       importa um cronograma (ou materiais, ou notas)
//                                                com esse "agora"
//   marcar|AAAA-MM-DD|CHAVE                      marca um item do edital nessa data
//   parte|AAAA-MM-DD|CHAVE|PARTE|TOTAL           o agente dá a parte PARTE de TOTAL do tópico por
//                                                estudada (o estudo em partes, migração 55)
//   tarefa|DATA|BLOCO|TAREFA|QUANTIDADE|INSTANTE quanto foi feito de uma tarefa
//   concluir|DATA|BLOCO|INSTANTE                 o agente conclui um bloco sem itens (os com itens
//                                                concluem sozinhos, pelos itens: migração 39)
//   foco|INICIO|FIM|SEGUNDOS|DATA|BLOCO          uma sessão de foco do histórico (sessao_foco;
//   DATA e BLOCO vazios: sem bloco)
//   revisar|NOTA|VERSAO|INSTANTE                 "Marcar como revisada" numa nota
//   favoritar|NOTA|INSTANTE                      favorita uma nota
//   estudar|MATERIAL|INSTANTE                    marca um material como estudado
//   responder|QUESTAO|RESPOSTA|SEGUNDOS|BATERIA|INSTANTE   uma resposta de treino (BATERIA vazia:
//                                                fora de bateria)
//   sim|SIMULADO|INICIO|ENTREGA|RESPOSTAS        uma sessão de simulado: começa em INICIO, grava as
//                                                RESPOSTAS (uma por questão, separadas por vírgula,
//                                                na ordem da prova: "C", "certo", vazio = em
//                                                branco,
//                                                "*" no fim marca para revisar) e entrega em
//                                                ENTREGA (vazio: a sessão fica aberta)
//   escrever|DISCURSIVA|SEGUNDOS|INSTANTE|TEXTO  a resposta do dono a uma discursiva (\n no TEXTO
//                                                é a quebra de parágrafo; a folha quebra nos
//                                                espaços, em linhas de até 72 caracteres)
//   rascunho|SIMULADO|DISCURSIVA|INSTANTE|TEXTO  o rascunho de uma discursiva na prova aberta do
//                                                simulado (a que um "sim" sem ENTREGA deixou), com
//                                                as linhas quebradas como no "escrever"
//   entregar|SIMULADO|INSTANTE                   entrega a prova aberta (os rascunhos viram as
//                                                respostas)
// O roteiro monta o progresso de um plano que começou no passado (a importação recusa dia passado
// sem plano), então só vale com o banco padrão: num arquivo, as sessões se repetiriam a cada
// captura. --gravar ARQUIVO grava num arquivo novo, ao fim de uma captura só (uma tela e um tema),
// o banco como ela o deixou (as importações, o roteiro e o que o app gravou, como o cache do
// YouTube que a rede gravada preencheu): o banco das capturas para medir e inspecionar (./build.sh
// volume). --abrir abre a aba Edital na matéria de chave completa CHAVE; a captura do Edital passa
// a se chamar DIR/<último trecho da chave>-<tema>.png. Com --screen materiais, abre a matéria na
// aba Materiais, e a captura se chama DIR/materiais-<último trecho da chave>-<tema>.png; com
// --screen notas, uma CHAVE sem '/' é a de uma nota viva, aberta na leitura (como --nota), e a
// captura se chama DIR/notas-<CHAVE>-<tema>.png; com
// --escolher, o seletor de arquivo responde com ARQUIVO (sem ela, como fechado): o "Selecionar PDF"
// de Configurações abre o popup do envio com ele, o "Escolher arquivo" de Materiais o põe no link.
// --editar, o popup Editar do material de chave CHAVE (da matéria aberta) já começa aberto (o
// Cadastrar abre com --tecla n; os estados do popup saem das ações: --colar, --digitar, --tecla
// tab, esc, ctrl+enter...).
// Arquivo que não abre, edital ou cronograma inválido, passo do roteiro recusado, chave que não é
// marcável ou matéria que não existe: a mensagem vai para stderr e a saída é 1.
//
// Simulados: --simulado CHAVE abre, na aba Simulados, a prova do simulado CHAVE (começa a sessão no
// banco da captura, com a data e a hora de --date e --hora, ou retoma a que o roteiro deixou
// aberta); CHAVE/resultado e CHAVE/correcao abrem o resultado e a correção da última sessão
// entregue dele. As capturas se chamam DIR/simulados-prova-<tema>.png,
// simulados-resultado-<tema>.png e simulados-correcao-<tema>.png; as respostas, a marcação e a
// entrega saem das ações (--tecla 1..5, m, setas, ctrl+enter).
//
// Questões: --bateria CHAVE abre a bateria CHAVE no resolver (na primeira questão sem resposta; com
// todas respondidas, no fim dela). Responder e navegar saem das ações (--tecla b, enter, 1..3,
// r, setas). A captura se chama DIR/questoes-<etapa>-<tema>.png, com a etapa em que a bateria
// ficou ao fim das ações: resolver, correcao ou fim. Sem --bateria, --screen questoes captura a
// aba (questoes-<tema>.png). --discursiva CHAVE abre a discursiva CHAVE (a última resposta, ou a
// folha se não há nenhuma; `-` abre a aba Discursivas da capa); escrever sai das ações (--digitar,
// --tecla ctrl+enter), e a captura se chama DIR/questoes-<etapa>-<tema>.png (discursivas,
// discursiva-folha, discursiva-curta, discursiva-aguardando, discursiva-conferida ou
// discursiva-corrigida).
//
// Documentos (o renderizador das notas): --documento mostra o markdown de ARQUIVO.md na aba Notas,
// numa coluna de leitura de 640 dp, com as imagens que ele cita (caminhos relativos à pasta dele,
// na regra dos arquivos de notas: db_note_path_problem; as outras ficam como "não encontrada"), e
// a captura se chama DIR/<nome do arquivo sem .md>-<tema>.png; --nota abre a leitura da nota viva
// CHAVE do banco (importe o edital e as notas com --importar; o sumário, o texto e o painel), em
// DIR/<CHAVE>-<tema>.png. As duas só capturam a aba Notas. Para ver o documento inteiro, use uma
// janela alta (--size 1920x6000: o ajuste da janela continua o da largura).
//
// A vitrine dos componentes (app_vitrine.c, a Fase E da revisão visual): --vitrine mostra cada
// peça do app sozinha, nos estados dela lado a lado (forçados: ui_force_signal), em
// DIR/componentes-<tema>.png; numa janela alta (--size 1920x1400) ela cabe inteira.
//
// Cada captura vai para DIR/<slug>-<claro|escuro>.png e nasce de um App novo, com um relógio
// próprio e determinístico: começa em HEADLESS_START_US e anda HEADLESS_FRAME_US (1/60 s) por
// quadro; a data local é a de --date, às 12:00 ou na hora de --hora, parada. O tamanho, a escala do
// sistema (--scale; o app multiplica pelo zoom e pelo ajuste da janela, como na janela de verdade)
// e o mouse vêm da linha de comando e os tempos do painel F12 são zero. Por isso a mesma linha de
// comando produz os mesmos bytes em qualquer execução e em qualquer sistema (o build.sh check
// compara as capturas do Linux e do Windows), e uma captura não depende das outras feitas na mesma
// execução.
//
// Quando a captura é tirada:
//  - Por padrão, quando a tela assenta: o relógio anda 1/60 s por quadro enquanto o app pede
//    animação e salta para o despertar pedido quando ele cai até HEADLESS_SETTLE_HORIZON_US
//    adiante (dicas e atalhos em 400 ms, polegar da rolagem em 800 ms); para quando não há nem
//    uma coisa nem outra. Chegar ao teto de HEADLESS_SETTLE_MAX_FRAMES quadros sem parar é erro
//    (uma animação sem fim), e a captura não é gravada. Despertares mais
//    distantes ficam de fora: são eventos futuros, não parte da tela (o "Desfazer" de 5 s, a
//    virada do dia e o cronômetro, que acorda a cada segundo e por isso fica além do horizonte,
//    menor que 1 s, sem fazer a captura andar sozinha).
//  - Com --frames N, no N-ésimo quadro, a 1/60 s um do outro, mesmo no meio de uma animação
//    (tiras de conferência do movimento).
// As ações (--clique, --botao, --tecla) rodam na ordem dada, depois de a tela inicial assentar:
// cada uma num quadro, seguida de assentamento; a última é seguida de N quadros com --frames N
// (contados do quadro da ação), ou do assentamento. Sem ações, --frames conta desde o primeiro
// quadro. --clique X,Y aperta e solta o botão esquerdo em (X, Y) (o mouse fica lá); --apertar X,Y
// só aperta (fica apertado), --mover X,Y leva o mouse (um arrasto, com o botão apertado) e
// --soltar solta o botão onde o mouse estiver; --botao
// aperta e solta um lateral (voltar = X1, avancar = X2) ou o direito onde o mouse estiver; --tecla
// aperta e solta uma tecla, com modificadores opcionais: "esc", "ctrl+z", "alt+esquerda",
// "shift+tab";
// --segurar só aperta (fica segurada até o fim; um modificador passa a valer nas ações
// seguintes): "--segurar ctrl" mostra os atalhos que aparecem com Ctrl segurado. --digitar entrega
// o texto como digitado (INPUT_EVENT_TEXT, num campo de texto com foco) e --colar, como colado
// (INPUT_EVENT_PASTE).
//
// Pedidos ao sistema (app.h): não há rede, janela do sistema nem programa padrão. As buscas são
// respondidas no quadro seguinte pelo manifesto de --rede (sem ele, todas como sem conexão): um
// arquivo de texto com uma linha por URL, campos separados por '|' (linhas vazias e começadas por
// '#' são ignoradas; arquivos relativos à pasta do manifesto):
//   URL|STATUS|ARQUIVO   resposta HTTP STATUS (100 a 599) com o corpo do arquivo
//   URL|sem-rede         sem conexão
//   URL|tempo            tempo esgotado
// URL fora do manifesto: sem conexão; fora da lista de destinos permitidos: recusada, como na
// plataforma de verdade (platform_links.c); corpo maior que o pedido: grande demais. Abrir um link
// ou arquivo confere o mesmo que a plataforma (programa, caminho, existência) e responde sem abrir
// nada; o seletor de arquivo responde como fechado; a área de transferência é ignorada.
//
// Saída: 0 quando todas as capturas foram gravadas; 2 para argumento inválido (inclusive pasta
// de saída que não existe); 1 para falha ao gravar (cada PNG é gravado de uma vez,
// file_write_atomic: nada fica pela metade) e para a tela que não assenta (ver headless_settle).
//
// Caminhos em UTF-8 também no Windows: os arquivos passam por base_file.h (as APIs largas), e o
// argv chega em UTF-8 pela página de código do manifesto do .exe (assets/icon/mentoria.rc).

#include "app/app.h"
#include "import/import.h"
#include "jpeg/jpeg.h"
#include "markdown/markdown.h"
#include "png/png.h"
#include "platform/platform_links.c"
// A variante sobre as bibliotecas (o treino do PGO, src/targets/mentoria_treino.c) só vê a API
// pública delas; o --evolucao-exemplo, que preenche o interior do app, fica na unidade única.
#ifndef HEADLESS_SOBRE_BIBLIOTECAS
#    include "../../../tests/fixture_evolucao.h"
#endif

#include <stdio.h>

#define HEADLESS_NAME "mentoria-headless"

// Limites dos argumentos. O tamanho vem dos limites do PNG; a escala, dos da plataforma SDL3.
#define HEADLESS_MIN_SCALE     0.25
#define HEADLESS_MAX_SCALE     8.0
#define HEADLESS_MAX_FRAMES    2000 // 33 s: a cena do terminal do tutorial inteira (~19 s) cabe
#define HEADLESS_MAX_MOUSE     1e6  // px: coordenadas maiores não teriam sentido
#define HEADLESS_MAX_ACTIONS   256  // um traço das marcações é uma ação por ponto
#define HEADLESS_MAX_IMPORTS   16
#define HEADLESS_MAX_MARKS     256
#define HEADLESS_MAX_JSON      (2u * DB_IMPORT_MAX_BYTES) // o banco recusa acima da metade
#define HEADLESS_SCRIPT_FIELDS 6 // campos de um passo do --roteiro, no máximo

// Relógio das capturas (µs).
#define HEADLESS_START_US           1000000u // primeiro quadro
#define HEADLESS_FRAME_US           16667u   // 1/60 s
#define HEADLESS_SETTLE_HORIZON_US  900000u  // despertares seguidos ao assentar (< 1 s)
#define HEADLESS_SETTLE_MAX_FRAMES  600u     // teto do assentamento
#define HEADLESS_ACTION_EVENT_COUNT 3        // mover, apertar e soltar
#define HEADLESS_MAX_RESPONSES      64       // linhas do manifesto de --rede
#define HEADLESS_MAX_FETCHES        64       // respostas de rede entregues num quadro

typedef enum : u8 {
    HEADLESS_THEME_LIGHT,
    HEADLESS_THEME_DARK,
    HEADLESS_THEME_COUNT,
} Headless_Theme;

// Nome no --theme e no arquivo.
static Str8 headless_theme_name(Headless_Theme theme)
{
    return theme == HEADLESS_THEME_LIGHT ? S8("claro") : S8("escuro");
}

typedef enum : u8 {
    HEADLESS_ACTION_CLICK,   // botão esquerdo em `position`
    HEADLESS_ACTION_BUTTON,  // `button` onde o mouse estiver
    HEADLESS_ACTION_KEY,     // `key` com `mods`, apertada e solta
    HEADLESS_ACTION_HOLD,    // `key` com `mods`, só apertada
    HEADLESS_ACTION_TEXT,    // `text` digitado
    HEADLESS_ACTION_PASTE,   // `text` colado
    HEADLESS_ACTION_PRESS,   // botão esquerdo apertado em `position` (fica apertado)
    HEADLESS_ACTION_MOVE,    // o mouse vai a `position` (com o botão como estiver)
    HEADLESS_ACTION_RELEASE, // o botão esquerdo solto onde o mouse estiver
} Headless_ActionKind;

typedef struct Headless_Action {
    Headless_ActionKind kind;
    V2 position;
    MouseButton button;
    Key key;
    u32 mods;
    Str8 text;
} Headless_Action;

// Uma linha do manifesto de --rede.
typedef struct Headless_Response {
    Str8 url;
    App_FetchStatus status;
    i32 http_status;
    Str8 body;
} Headless_Response;

typedef struct Headless_Options {
    Str8 out_dir;
    bool screens[APP_SCREEN_COUNT];
    bool evolucao_example; // preenchimento exclusivo de testes e capturas
    bool themes[HEADLESS_THEME_COUNT];
    i32 width;
    i32 height;
    f32 scale;
    App_DateTime date;
    bool has_mouse;
    V2 mouse;
    u32 frames; // 0 = até assentar
    Headless_Action actions[HEADLESS_MAX_ACTIONS];
    u32 action_count;
    Str8 database; // --banco
    Str8 imports[HEADLESS_MAX_IMPORTS];
    u32 import_count;
    Str8 imported[HEADLESS_MAX_IMPORTS]; // conteúdo dos arquivos de --importar
    Str8 open_materia;                   // --abrir
    Str8 edit_material;                  // --editar
    Str8 choose_path;                    // --escolher: a resposta do seletor de arquivo
    Str8 simulado;                       // --simulado: a chave
    App_SimuladoOpen simulado_what;      // e o que abrir
    Str8 bateria;                        // --bateria: a chave
    Str8 discursiva;                     // --discursiva: a chave ("-" = a aba Discursivas)
    Str8 marks[HEADLESS_MAX_MARKS];
    u32 mark_count;
    Str8 script_path;              // --roteiro
    Str8 script;                   // conteúdo do roteiro
    Str8 network_path;             // --rede
    Str8 document_path;            // --documento
    Str8 document;                 // o conteúdo dele
    Db_NoteImage *document_images; // as imagens que ele cita, lidas e decodificadas
    u32 document_image_count;
    Str8 note_key; // --nota
    Headless_Response responses[HEADLESS_MAX_RESPONSES];
    u32 response_count;
    bool icons;        // --icone
    bool has_splash;   // --abertura
    f32 splash;        // a barra, de 0 a 1
    u32 tutorial;      // --tutorial CAPITULO[:PASSO]: o tutorial + 1 (0 = sem tutorial)
    u32 tutorial_step; // e o passo dentro dele
    Str8 tutorial_name;
    bool beacons;     // --bussolas: as bússolas dos tutoriais aparecem (sem o da primeira abertura)
    bool showcase;    // --vitrine: a vitrine dos componentes, em DIR/componentes-<tema>.png
    bool semantics;   // --semantica: a árvore semântica ao lado da captura
    Str8 save_path;   // --gravar
    Str8 name;        // --nome: o nome da captura (vazio: o da tela ou da etapa)
    Str8 splash_line; // --abertura-linha: o texto da etapa na abertura (a atualização automática)
    // --atualizacao: o que a atualização automática diria ao app (feita:X.Y.Z, desfeita:X.Y.Z,
    // nova:X.Y.Z, baixando:X.Y.Z, protegida-windows, protegida-linux), na ordem.
    Str8 updates[4];
    u32 update_count;
} Headless_Options;

// ---- Linha de comando --------------------------------------------------------------------

static void headless_usage(void)
{
    fputs("uso: " HEADLESS_NAME " --out DIR [--screen ", stderr);
    for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
        Str8 slug = app_screen_slug((App_Screen) i);
        fprintf(stderr, "%.*s|", (int) slug.len, (const char *) slug.data);
    }
    fputs(
        "todas]\n"
        "       [--theme claro|escuro|todos] [--size LxA] [--scale S] [--date AAAA-MM-DD]\n"
        "       [--hora HH:MM] [--mouse X,Y] [--frames N] [--clique X,Y]...\n"
        "       [--apertar X,Y] [--mover X,Y]... [--soltar]\n"
        "       [--botao voltar|avancar|direito]... [--tecla TECLA]... [--segurar TECLA]...\n"
        "       [--banco ARQUIVO] [--importar ARQUIVO.json]... [--roteiro ARQUIVO]\n"
        "       [--abrir CHAVE] [--marcar CHAVE]...\n"
        "       [--editar CHAVE] [--escolher ARQUIVO] [--digitar TEXTO]... [--colar TEXTO]...\n"
        "       [--rede MANIFESTO]\n"
        "       [--documento ARQUIVO.md] [--nota CHAVE] [--simulado CHAVE[/resultado|/correcao]]\n"
        "       [--vitrine]\n"
        "       [--bateria CHAVE] [--discursiva CHAVE|-] [--evolucao-exemplo]\n"
        "       [--abertura PORCENTAGEM] [--icone] [--tutorial CAPITULO[:PASSO]] [--bussolas]\n"
        "       [--semantica] [--nome NOME]\n"
        "       [--gravar ARQUIVO]\n"
        "padrões: todas as telas, os dois temas, 1920x1040 (a janela de referência), escala do\n"
        "sistema 1, 2026-11-18 12:00, mouse fora da janela, captura quando a tela assenta,\n"
        "banco :memory: sem edital\n",
        stderr);
}

// Explica o erro e o uso em stderr e devolve false; o chamador sai com código 2.
BASE_PRINTF_FORMAT(1, 2) static bool headless_args_error(const char *fmt, ...)
{
    fputs(HEADLESS_NAME ": ", stderr);
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    headless_usage();
    return false;
}

// Número decimal finito em [min, max] (a string inteira, sem espaços).
static bool headless_parse_number(Str8 text, f64 min, f64 max, f64 *out)
{
    f64 value = 0.0;
    if (!str8_to_f64(text, &value) || !isfinite(value) || value < min || value > max) {
        return false;
    }
    *out = value;
    return true;
}

static bool headless_parse_integer(Str8 text, i64 min, i64 max, i64 *out)
{
    i64 value = 0;
    if (!str8_to_i64(text, &value) || value < min || value > max) {
        return false;
    }
    *out = value;
    return true;
}

// Divide `text` no primeiro `separator`; false se ele não aparece.
static bool headless_split(Str8 text, u8 separator, Str8 *left, Str8 *right)
{
    for (u64 i = 0; i < text.len; i++) {
        if (text.data[i] == separator) {
            *left = str8_prefix(text, i);
            *right = str8_skip(text, i + 1);
            return true;
        }
    }
    return false;
}

// "LxA" em pixels, dentro dos limites do PNG.
static bool headless_parse_size(Str8 text, Headless_Options *options)
{
    Str8 width_text = {0};
    Str8 height_text = {0};
    i64 width = 0;
    i64 height = 0;
    if (!headless_split(text, 'x', &width_text, &height_text) ||
        !headless_parse_integer(width_text, 1, PNG_MAX_DIMENSION, &width) ||
        !headless_parse_integer(height_text, 1, PNG_MAX_DIMENSION, &height) ||
        (u64) width * (u64) height > (u64) PNG_MAX_PIXELS) {
        return false;
    }
    options->width = (i32) width;
    options->height = (i32) height;
    return true;
}

// "AAAA-MM-DD", uma data que existe; a hora é meio-dia.
static bool headless_parse_date(Str8 text, App_DateTime *date)
{
    if (text.len != 10 || text.data[4] != '-' || text.data[7] != '-') {
        return false;
    }
    i64 parts[3] = {0};
    const u64 begins[3] = {0, 5, 8};
    const u64 lengths[3] = {4, 2, 2};
    for (u32 i = 0; i < 3; i++) {
        Str8 digits = str8_substr(text, begins[i], begins[i] + lengths[i]);
        for (u64 d = 0; d < digits.len; d++) {
            if (digits.data[d] < '0' || digits.data[d] > '9') {
                return false; // str8_to_i64 aceitaria o sinal
            }
        }
        if (!str8_to_i64(digits, &parts[i])) {
            return false;
        }
    }
    i32 weekday = app_date_weekday((i32) parts[0], (i32) parts[1], (i32) parts[2]);
    if (weekday < 0) {
        return false;
    }
    *date = (App_DateTime) {
        .year = (i32) parts[0],
        .month = (i32) parts[1],
        .day = (i32) parts[2],
        .weekday = weekday,
        .hour = 12,
    };
    return true;
}

// "HH:MM" de 00:00 a 23:59 em `date` (os segundos ficam em 0).
static bool headless_parse_time(Str8 text, App_DateTime *date)
{
    Str8 hour_text = {0};
    Str8 minute_text = {0};
    i64 hour = 0;
    i64 minute = 0;
    if (text.len != 5 || !headless_split(text, ':', &hour_text, &minute_text) ||
        hour_text.len != 2 || hour_text.data[0] == '+' || hour_text.data[0] == '-' ||
        minute_text.data[0] == '+' || minute_text.data[0] == '-' ||
        !headless_parse_integer(hour_text, 0, 23, &hour) ||
        !headless_parse_integer(minute_text, 0, 59, &minute)) {
        return false;
    }
    date->hour = (i32) hour;
    date->minute = (i32) minute;
    date->second = 0;
    return true;
}

// "X,Y" em pixels.
static bool headless_parse_mouse(Str8 text, V2 *mouse)
{
    Str8 x_text = {0};
    Str8 y_text = {0};
    f64 x = 0.0;
    f64 y = 0.0;
    if (!headless_split(text, ',', &x_text, &y_text) ||
        !headless_parse_number(x_text, -HEADLESS_MAX_MOUSE, HEADLESS_MAX_MOUSE, &x) ||
        !headless_parse_number(y_text, -HEADLESS_MAX_MOUSE, HEADLESS_MAX_MOUSE, &y)) {
        return false;
    }
    *mouse = v2((f32) x, (f32) y);
    return true;
}

// Nome de tecla de --tecla: letra, dígito, f1..f12 ou um dos nomes da tabela.
static bool headless_parse_key_name(Str8 name, Key *key)
{
    static const struct {
        const char *name;
        Key key;
    } named[] = {
        {"esc", KEY_ESCAPE},    {"enter", KEY_ENTER},         {"tab", KEY_TAB},
        {"espaco", KEY_SPACE},  {"backspace", KEY_BACKSPACE}, {"delete", KEY_DELETE},
        {"insert", KEY_INSERT}, {"esquerda", KEY_LEFT},       {"direita", KEY_RIGHT},
        {"cima", KEY_UP},       {"baixo", KEY_DOWN},          {"home", KEY_HOME},
        {"end", KEY_END},       {"pgup", KEY_PAGE_UP},        {"pgdn", KEY_PAGE_DOWN},
        {"menos", KEY_MINUS},   {"igual", KEY_EQUALS},        {"mais", KEY_PLUS},
        {"ctrl", KEY_CTRL},     {"shift", KEY_SHIFT},         {"alt", KEY_ALT},
    };
    for (u32 i = 0; i < ARRAY_COUNT(named); i++) {
        if (str8_equal(name, str8_cstr(named[i].name))) {
            *key = named[i].key;
            return true;
        }
    }
    if (name.len == 1 && name.data[0] >= 'a' && name.data[0] <= 'z') {
        *key = (Key) (KEY_A + (name.data[0] - 'a'));
        return true;
    }
    if (name.len == 1 && name.data[0] >= '0' && name.data[0] <= '9') {
        *key = (Key) (KEY_DIGIT_0 + (name.data[0] - '0'));
        return true;
    }
    i64 number = 0;
    if (name.len >= 2 && name.data[0] == 'f' &&
        headless_parse_integer(str8_skip(name, 1), 1, 12, &number)) {
        *key = (Key) (KEY_F1 + (number - 1));
        return true;
    }
    return false;
}

// "[ctrl+][alt+][shift+]nome".
static bool headless_parse_key(Str8 text, Headless_Action *action)
{
    static const struct {
        const char *prefix;
        u32 mod;
    } modifiers[] = {{"ctrl+", MOD_CTRL}, {"alt+", MOD_ALT}, {"shift+", MOD_SHIFT}};
    u32 mods = 0;
    for (bool found = true; found;) {
        found = false;
        for (u32 i = 0; i < ARRAY_COUNT(modifiers); i++) {
            Str8 prefix = str8_cstr(modifiers[i].prefix);
            if (str8_starts_with(text, prefix) && text.len > prefix.len) {
                mods |= modifiers[i].mod;
                text = str8_skip(text, prefix.len);
                found = true;
            }
        }
    }
    *action = (Headless_Action) {.kind = HEADLESS_ACTION_KEY, .mods = mods};
    return headless_parse_key_name(text, &action->key);
}

static bool headless_push_action(Headless_Options *options, Headless_Action action)
{
    if (options->action_count == HEADLESS_MAX_ACTIONS) {
        return false;
    }
    options->actions[options->action_count++] = action;
    return true;
}

// false quando o valor não serve para a opção `name` (que já se sabe ser conhecida).
static bool headless_parse_option(Str8 name, Str8 value, Headless_Options *options)
{
    if (str8_equal(name, S8("--out"))) {
        options->out_dir = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--screen"))) {
        bool all = str8_equal(value, S8("todas"));
        bool found = all;
        for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
            options->screens[i] = all || str8_equal(value, app_screen_slug((App_Screen) i));
            found = found || options->screens[i];
        }
        return found;
    }
    if (str8_equal(name, S8("--theme"))) {
        bool all = str8_equal(value, S8("todos"));
        bool found = all;
        for (u32 i = 0; i < HEADLESS_THEME_COUNT; i++) {
            options->themes[i] = all || str8_equal(value, headless_theme_name((Headless_Theme) i));
            found = found || options->themes[i];
        }
        return found;
    }
    if (str8_equal(name, S8("--size"))) {
        return headless_parse_size(value, options);
    }
    if (str8_equal(name, S8("--tutorial"))) {
        // CAPITULO[:PASSO]: inicio, completo, cronograma, edital, notas, questoes, materiais,
        // simulados, evolucao ou configuracoes, e o passo dentro dele (0 = o primeiro).
        static const char *const chapters[APP_TOUR_CHAPTER_COUNT] = {
            "inicio",   "completo",  "cronograma", "edital",   "notas",
            "questoes", "materiais", "simulados",  "evolucao", "configuracoes"};
        u64 colon = str8_find(value, S8(":"), 0);
        Str8 chapter = str8_prefix(value, colon);
        f64 step = 0.0;
        bool ok = colon >= value.len ||
                  headless_parse_number(str8_skip(value, colon + 1u), 0.0, 99.0, &step);
        for (u32 c = 0; ok && c < APP_TOUR_CHAPTER_COUNT; c++) {
            if (str8_equal(chapter, str8_cstr(chapters[c]))) {
                options->tutorial = c + 1u;
                options->tutorial_step = (u32) step;
                options->tutorial_name = chapter;
                return true;
            }
        }
        return false;
    }
    if (str8_equal(name, S8("--abertura"))) {
        f64 percent = 0.0;
        options->has_splash = headless_parse_number(value, 0.0, 100.0, &percent);
        options->splash = (f32) (percent / 100.0);
        return options->has_splash;
    }
    if (str8_equal(name, S8("--scale"))) {
        f64 scale = 0.0;
        if (!headless_parse_number(value, HEADLESS_MIN_SCALE, HEADLESS_MAX_SCALE, &scale)) {
            return false;
        }
        options->scale = (f32) scale;
        return true;
    }
    if (str8_equal(name, S8("--date"))) {
        // A hora fica (--hora pode vir antes ou depois).
        App_DateTime date = options->date;
        if (!headless_parse_date(value, &date)) {
            return false;
        }
        date.hour = options->date.hour;
        date.minute = options->date.minute;
        options->date = date;
        return true;
    }
    if (str8_equal(name, S8("--hora"))) {
        return headless_parse_time(value, &options->date);
    }
    if (str8_equal(name, S8("--roteiro"))) {
        options->script_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--mouse"))) {
        options->has_mouse = headless_parse_mouse(value, &options->mouse);
        return options->has_mouse;
    }
    if (str8_equal(name, S8("--clique")) || str8_equal(name, S8("--apertar")) ||
        str8_equal(name, S8("--mover"))) {
        Headless_Action action = {.kind = str8_equal(name, S8("--clique")) ? HEADLESS_ACTION_CLICK
                                          : str8_equal(name, S8("--apertar"))
                                              ? HEADLESS_ACTION_PRESS
                                              : HEADLESS_ACTION_MOVE};
        return headless_parse_mouse(value, &action.position) &&
               headless_push_action(options, action);
    }
    if (str8_equal(name, S8("--botao"))) {
        Headless_Action action = {.kind = HEADLESS_ACTION_BUTTON};
        if (str8_equal(value, S8("voltar"))) {
            action.button = MOUSE_BUTTON_BACK;
        } else if (str8_equal(value, S8("avancar"))) {
            action.button = MOUSE_BUTTON_FORWARD;
        } else if (str8_equal(value, S8("direito"))) {
            action.button = MOUSE_BUTTON_RIGHT;
        } else {
            return false;
        }
        return headless_push_action(options, action);
    }
    if (str8_equal(name, S8("--tecla")) || str8_equal(name, S8("--segurar"))) {
        Headless_Action action = {0};
        if (!headless_parse_key(value, &action)) {
            return false;
        }
        if (str8_equal(name, S8("--segurar"))) {
            action.kind = HEADLESS_ACTION_HOLD;
        }
        return headless_push_action(options, action);
    }
    if (str8_equal(name, S8("--digitar")) || str8_equal(name, S8("--colar"))) {
        bool paste = str8_equal(name, S8("--colar"));
        Headless_Action action = {
            .kind = paste ? HEADLESS_ACTION_PASTE : HEADLESS_ACTION_TEXT,
            .text = value,
        };
        return value.len > 0 && utf8_is_valid(value) && headless_push_action(options, action);
    }
    if (str8_equal(name, S8("--rede"))) {
        options->network_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--banco"))) {
        options->database = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--gravar"))) {
        options->save_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--abertura-linha"))) {
        options->splash_line = value;
        return value.len > 0 && utf8_is_valid(value);
    }
    if (str8_equal(name, S8("--atualizacao"))) {
        if (options->update_count == ARRAY_COUNT(options->updates)) {
            return false;
        }
        options->updates[options->update_count++] = value;
        return str8_starts_with(value, S8("feita:")) || str8_starts_with(value, S8("desfeita:")) ||
               str8_starts_with(value, S8("baixando:")) || str8_starts_with(value, S8("nova:")) ||
               str8_equal(value, S8("protegida-windows")) ||
               str8_equal(value, S8("protegida-linux"));
    }
    if (str8_equal(name, S8("--nome"))) {
        bool ok = value.len > 0 && value.len <= 80;
        for (u64 i = 0; ok && i < value.len; i++) {
            u8 c = value.data[i];
            ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        }
        options->name = value;
        return ok;
    }
    if (str8_equal(name, S8("--importar"))) {
        if (value.len == 0 || options->import_count == HEADLESS_MAX_IMPORTS) {
            return false;
        }
        options->imports[options->import_count++] = value;
        return true;
    }
    if (str8_equal(name, S8("--abrir"))) {
        options->open_materia = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--documento"))) {
        options->document_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--nota"))) {
        options->note_key = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--simulado"))) {
        options->simulado_what = APP_SIMULADO_PROVA;
        if (str8_ends_with(value, S8("/resultado"))) {
            options->simulado_what = APP_SIMULADO_RESULTADO;
            value = str8_chop(value, S8("/resultado").len);
        } else if (str8_ends_with(value, S8("/correcao"))) {
            options->simulado_what = APP_SIMULADO_CORRECAO;
            value = str8_chop(value, S8("/correcao").len);
        }
        options->simulado = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--bateria"))) {
        options->bateria = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--discursiva"))) {
        options->discursiva = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--editar"))) {
        options->edit_material = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--escolher"))) {
        options->choose_path = value;
        return value.len > 0;
    }
    if (str8_equal(name, S8("--marcar"))) {
        if (value.len == 0 || options->mark_count == HEADLESS_MAX_MARKS) {
            return false;
        }
        options->marks[options->mark_count++] = value;
        return true;
    }
    ASSERT(str8_equal(name, S8("--frames")));
    i64 frames = 0;
    if (!headless_parse_integer(value, 1, HEADLESS_MAX_FRAMES, &frames)) {
        return false;
    }
    options->frames = (u32) frames;
    return true;
}

// false (com a explicação já impressa) quando algum argumento é desconhecido ou inválido.
static bool headless_parse_args(int argc, char *const argv[], Headless_Options *options)
{
    static const char *const known[] = {
        "--out",        "--screen",   "--theme",      "--size",     "--scale",
        "--date",       "--hora",     "--mouse",      "--frames",   "--clique",
        "--botao",      "--tecla",    "--segurar",    "--banco",    "--importar",
        "--roteiro",    "--abrir",    "--marcar",     "--digitar",  "--colar",
        "--rede",       "--editar",   "--documento",  "--nota",     "--simulado",
        "--bateria",    "--escolher", "--abertura",   "--gravar",   "--apertar",
        "--nome",       "--mover",    "--discursiva", "--tutorial", "--abertura-linha",
        "--atualizacao"};
    *options = (Headless_Options) {
        .width = 1920, // a janela de referência (app_window_fit)
        .height = 1040,
        .scale = 1.0f,
        .date = {.year = 2026, .month = 11, .day = 18, .weekday = 3, .hour = 12}, // quarta-feira
        .database = S8(":memory:"),
    };
    for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
        options->screens[i] = true;
    }
    for (u32 i = 0; i < HEADLESS_THEME_COUNT; i++) {
        options->themes[i] = true;
    }

    for (int i = 1; i < argc; i++) {
        Str8 name = str8_cstr(argv[i]);
        if (str8_equal(name, S8("--icone"))) {
            options->icons = true;
            continue;
        }
        if (str8_equal(name, S8("--bussolas"))) {
            options->beacons = true;
            continue;
        }
        if (str8_equal(name, S8("--vitrine"))) {
            options->showcase = true;
            continue;
        }
        if (str8_equal(name, S8("--semantica"))) {
            options->semantics = true;
            continue;
        }
        if (str8_equal(name, S8("--soltar"))) {
            if (!headless_push_action(options,
                                      (Headless_Action) {.kind = HEADLESS_ACTION_RELEASE})) {
                return headless_args_error("ações demais (até %d)", HEADLESS_MAX_ACTIONS);
            }
            continue;
        }
        if (str8_equal(name, S8("--evolucao-exemplo"))) {
#ifdef HEADLESS_SOBRE_BIBLIOTECAS
            fprintf(stderr, HEADLESS_NAME ": --evolucao-exemplo só existe na unidade única\n");
            return false;
#endif
            options->evolucao_example = true;
            options->date =
                (App_DateTime) {.year = 2027, .month = 1, .day = 11, .weekday = 1, .hour = 12};
            continue;
        }
        bool is_known = false;
        for (u32 k = 0; k < ARRAY_COUNT(known); k++) {
            is_known = is_known || str8_equal(name, str8_cstr(known[k]));
        }
        if (!is_known) {
            return headless_args_error("argumento desconhecido: %s", argv[i]);
        }
        if (i + 1 >= argc) {
            return headless_args_error("%s precisa de um valor", argv[i]);
        }
        if (!headless_parse_option(name, str8_cstr(argv[i + 1]), options)) {
            return headless_args_error("valor inválido para %s: %s", argv[i], argv[i + 1]);
        }
        i += 1;
    }
    if (options->out_dir.len == 0) {
        return headless_args_error("falta --out DIR (a pasta onde gravar as capturas)");
    }
    if (options->script_path.len > 0 && !str8_equal(options->database, S8(":memory:"))) {
        return headless_args_error("--roteiro só vale com o banco padrão (:memory:): num arquivo, "
                                   "as tentativas e as sessões se repetiriam a cada captura");
    }
    if (options->document_path.len > 0 && options->note_key.len > 0) {
        return headless_args_error("--documento e --nota não vão juntos");
    }
    u32 captures = 0;
    for (u32 t = 0; t < HEADLESS_THEME_COUNT; t++) {
        for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
            captures += options->themes[t] && options->screens[i] ? 1u : 0u;
        }
    }
    if (options->save_path.len > 0 && captures != 1) {
        return headless_args_error("--gravar pede uma captura só (uma --screen e um --theme)");
    }
    if (options->showcase) {
        for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
            options->screens[i] = i == APP_SCREEN_CRONOGRAMA; // uma captura; o conteúdo é a vitrine
        }
    }
    if (options->document_path.len > 0 || options->note_key.len > 0) {
        for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
            options->screens[i] = i == APP_SCREEN_NOTAS; // o documento fica na aba Notas
        }
    }
    if (options->simulado.len > 0) {
        for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
            options->screens[i] = i == APP_SCREEN_SIMULADOS;
        }
    }
    if (options->bateria.len > 0 || options->discursiva.len > 0) {
        for (u32 i = 0; i < APP_SCREEN_COUNT; i++) {
            options->screens[i] = i == APP_SCREEN_QUESTOES;
        }
    }
    return true;
}

// ---- Arquivos ----------------------------------------------------------------------------

static bool headless_check_out_dir(Arena *arena, Str8 dir)
{
    FileInfo info = {0};
    Str8 error = {0};
    if (!file_info(arena, dir, &info, &error)) {
        fprintf(stderr, HEADLESS_NAME ": não foi possível acessar a pasta de saída %.*s (%.*s)\n",
                (int) dir.len, (const char *) dir.data, (int) error.len, (const char *) error.data);
        return false;
    }
    if (info.kind == FILE_KIND_MISSING) {
        fprintf(stderr, HEADLESS_NAME ": a pasta de saída não existe: %.*s\n", (int) dir.len,
                (const char *) dir.data);
        return false;
    }
    if (info.kind != FILE_KIND_DIRECTORY) {
        fprintf(stderr, HEADLESS_NAME ": a saída não é uma pasta: %.*s\n", (int) dir.len,
                (const char *) dir.data);
        return false;
    }
    return true;
}

// Grava `data` em `path` de uma vez (file_write_atomic: nunca fica um PNG pela metade). Em falha,
// explica e devolve false.
static bool headless_write_file(Arena *arena, Str8 path, Str8 data)
{
    Str8 error = {0};
    if (!file_write_atomic(arena, path, data, &error)) {
        fprintf(stderr, HEADLESS_NAME ": falha ao gravar %.*s: %.*s\n", (int) path.len,
                (const char *) path.data, (int) error.len, (const char *) error.data);
        return false;
    }
    return true;
}

// Lê o arquivo inteiro em `arena` (até HEADLESS_MAX_JSON). Em falha, explica e devolve false.
static bool headless_read_file(Arena *arena, Str8 path, Str8 *out)
{
    Str8 error = {0};
    if (!file_read_all(arena, path, HEADLESS_MAX_JSON, out, &error)) {
        fprintf(stderr, HEADLESS_NAME ": não foi possível ler %.*s: %.*s\n", (int) path.len,
                (const char *) path.data, (int) error.len, (const char *) error.data);
        return false;
    }
    return true;
}

// Lê o manifesto de --rede (ver o cabeçalho) e os corpos que ele cita. false com a mensagem em
// stderr se o manifesto, uma linha ou um arquivo não servem.
static bool headless_load_network(Arena *arena, Headless_Options *options)
{
    Str8 manifest = {0};
    if (!headless_read_file(arena, options->network_path, &manifest)) {
        return false;
    }
    Str8 path = options->network_path;
    u64 dir = path.len;
    while (dir > 0 && path.data[dir - 1] != '/' && path.data[dir - 1] != '\\') {
        dir--;
    }
    Str8 base = str8_prefix(path, dir);
    u32 line_number = 0;
    for (u64 start = 0; start < manifest.len;) {
        u64 end = str8_find(manifest, S8("\n"), start);
        Str8 line = str8_trim(str8_substr(manifest, start, end));
        start = end + 1;
        line_number++;
        if (line.len == 0 || line.data[0] == '#') {
            continue;
        }
        Str8 url = {0};
        Str8 rest = {0};
        Str8 status = {0};
        Str8 file = {0};
        bool ok = headless_split(line, '|', &url, &rest) && url.len > 0 &&
                  options->response_count < HEADLESS_MAX_RESPONSES;
        Headless_Response response = {.url = url};
        if (ok && str8_equal(rest, S8("sem-rede"))) {
            response.status = APP_FETCH_OFFLINE;
        } else if (ok && str8_equal(rest, S8("tempo"))) {
            response.status = APP_FETCH_TIMEOUT;
        } else if (ok && headless_split(rest, '|', &status, &file) && file.len > 0) {
            i64 code = 0;
            ok = headless_parse_integer(status, 100, 599, &code);
            Str8 full = str8_fmt(arena, "%.*s%.*s", (int) base.len, (const char *) base.data,
                                 (int) file.len, (const char *) file.data);
            ok = ok && headless_read_file(arena, full, &response.body);
            response.status = APP_FETCH_OK;
            response.http_status = (i32) code;
        } else {
            ok = false;
        }
        if (!ok) {
            fprintf(stderr,
                    HEADLESS_NAME ": %.*s:%u: linha inválida (URL|STATUS|ARQUIVO, "
                                  "URL|sem-rede ou URL|tempo; até %u linhas)\n",
                    (int) path.len, (const char *) path.data, line_number, HEADLESS_MAX_RESPONSES);
            return false;
        }
        options->responses[options->response_count++] = response;
    }
    return true;
}

// As imagens que o documento de --documento cita (![...](arquivo.png)), lidas da pasta dele e
// decodificadas (largura, altura e tipo, como na importação de notas). Um caminho que a regra dos
// arquivos de notas recusa, que não existe ou que não decodifica fica de fora (o documento mostra
// "não encontrada"), com o motivo em stderr.
static void headless_load_document_images(Arena *arena, Headless_Options *options)
{
    Md_Document md = md_parse(arena, options->document, MD_CONCURSEIRO);
    if (md.root == nullptr) {
        return;
    }
    Str8 path = options->document_path;
    u64 dir = path.len;
    while (dir > 0 && path.data[dir - 1] != '/' && path.data[dir - 1] != '\\') {
        dir--;
    }
    u32 capacity = 0;
    Md_Walk walk = md_walk_begin(md.root);
    while (md_walk_next(&walk)) {
        capacity += walk.entering && walk.node->type == MD_IMAGE ? 1u : 0u;
    }
    options->document_images = PUSH_ARRAY(arena, Db_NoteImage, capacity);
    walk = md_walk_begin(md.root);
    while (md_walk_next(&walk)) {
        if (!walk.entering || walk.node->type != MD_IMAGE) {
            continue;
        }
        Str8 name = walk.node->link.url;
        bool seen = false;
        for (u32 i = 0; i < options->document_image_count; i++) {
            seen = seen || str8_equal(options->document_images[i].name, name);
        }
        if (seen || db_note_path_problem(name, true).len > 0) {
            continue;
        }
        const char *file =
            str8_to_cstr(arena, str8_fmt(arena, "%.*s%.*s", (int) dir, (const char *) path.data,
                                         (int) name.len, (const char *) name.data));
        Str8 bytes = {0};
        Str8 error = {0};
        if (!file_read_upto(arena, str8_cstr(file), DB_NOTE_FILE_MAX, &bytes, &error) ||
            bytes.len > DB_NOTE_FILE_MAX) {
            fprintf(stderr, HEADLESS_NAME ": --documento: %s: %.*s\n", file, (int) error.len,
                    (const char *) error.data);
            continue;
        }
        bool png = bytes.len >= 8 && memcmp(bytes.data, "\x89PNG\r\n\x1A\n", 8) == 0;
        Bitmap bitmap = {0};
        TempArena temp = temp_begin(arena);
        if (png) {
            PNG_Decoded decoded = png_decode(temp.arena, bytes);
            bitmap = decoded.bitmap;
            error = decoded.error;
        } else {
            JPEG_Decoded decoded = jpeg_decode(temp.arena, bytes, 0, 0);
            bitmap = decoded.bitmap;
            error = decoded.error;
        }
        i32 width = bitmap.width;
        i32 height = bitmap.height;
        temp_end(temp);
        if (error.len > 0) {
            fprintf(stderr, HEADLESS_NAME ": --documento: %s: %.*s\n", file, (int) error.len,
                    (const char *) error.data);
            continue;
        }
        options->document_images[options->document_image_count++] = (Db_NoteImage) {
            .name = name,
            .type = png ? S8("png") : S8("jpeg"),
            .width = width,
            .height = height,
            .bytes = bytes,
        };
    }
}

// ---- Dados -------------------------------------------------------------------------------

// O passo "sim" do roteiro: uma sessão de simulado (ver o cabeçalho).
static bool headless_script_simulado(Db *db, Arena *arena, const Str8 *fields, Str8 *error)
{
    Db_SimuladoSession session = {0};
    if (!db_simulado_start(db, arena, fields[1], fields[2], &session, error)) {
        return false;
    }
    Str8 rest = fields[4];
    for (u32 i = 0; i < session.item_count && rest.len > 0; i++) {
        Str8 answer = rest;
        if (!headless_split(rest, ',', &answer, &rest)) {
            rest = (Str8) {0};
        }
        bool flagged = answer.len > 0 && answer.data[answer.len - 1] == '*';
        answer = flagged ? str8_chop(answer, 1) : answer;
        if (answer.len == 0 && !flagged) {
            continue;
        }
        if (!db_simulado_answer(db, arena, session.id, session.items[i].question.key, answer,
                                flagged, (Str8) {0}, (i32) (50 + 7 * i), fields[2], error)) {
            return false;
        }
    }
    return fields[3].len == 0 ||
           db_simulado_deliver(db, arena, session.id, false, fields[3], nullptr, error);
}

// O texto de um passo do roteiro (o "\n" é a quebra de parágrafo) e as linhas da folha, quebradas
// nos espaços até HEADLESS_SHEET_COLUMNS caracteres cada (o app as mede na folha da tela).
#define HEADLESS_SHEET_COLUMNS 72
static Str8 headless_sheet_text(Arena *arena, Str8 source, u32 **lines_out, u32 *count_out)
{
    u8 *text = PUSH_ARRAY(arena, u8, source.len + 1);
    u64 len = 0;
    for (u64 i = 0; i < source.len; i++) {
        bool newline = source.data[i] == '\\' && i + 1 < source.len && source.data[i + 1] == 'n';
        text[len++] = newline ? (u8) '\n' : source.data[i];
        i += newline;
    }
    u32 capacity = (u32) MIN(len + 1, 4096u);
    u32 *lines = PUSH_ARRAY(arena, u32, capacity);
    u32 count = 1; // lines[0] = 0
    u64 start = 0;
    u64 space = 0; // o começo da linha seguinte se ela quebrar no último espaço
    u32 columns = 0;
    for (u64 i = 0; i < len && count < capacity; i++) {
        if (text[i] == '\n') {
            if (i + 1 < len) {
                lines[count++] = (u32) (i + 1);
            }
            start = i + 1;
            space = 0;
            columns = 0;
            continue;
        }
        columns += (text[i] & 0xC0u) != 0x80u;
        if (text[i] == ' ') {
            space = i + 1;
        }
        if (columns > HEADLESS_SHEET_COLUMNS && space > start) {
            lines[count++] = (u32) space;
            start = space;
            columns = 0;
            for (u64 k = start; k <= i; k++) {
                columns += (text[k] & 0xC0u) != 0x80u;
            }
        }
    }
    *lines_out = lines;
    *count_out = count;
    return str8(text, len);
}

// O passo "rascunho" do roteiro: o texto de uma discursiva na prova aberta do simulado (a sessão
// que um "sim" sem entrega deixou aberta), como rascunho da sessão, com as linhas da folha. O passo
// "entregar" entrega essa prova (os rascunhos com texto viram as respostas).
static bool headless_script_draft(Db *db, Arena *arena, const Str8 *fields, Str8 *error)
{
    Db_SimuladoSession session = {0};
    if (!db_simulado_start(db, arena, fields[1], fields[3], &session, error)) {
        return false;
    }
    u32 *lines = nullptr;
    u32 count = 0;
    Str8 text = headless_sheet_text(arena, fields[4], &lines, &count);
    return db_simulado_save_draft(db, arena, session.id, fields[2], text, nullptr, 0, lines, count,
                                  600, fields[3], error);
}

static bool headless_script_deliver(Db *db, Arena *arena, const Str8 *fields, Str8 *error)
{
    Db_SimuladoSession session = {0};
    return db_simulado_start(db, arena, fields[1], fields[2], &session, error) &&
           db_simulado_deliver(db, arena, session.id, false, fields[2], nullptr, error);
}

// O passo "escrever" do roteiro: a resposta do dono a uma discursiva (ver o cabeçalho), com as
// linhas da folha.
static bool headless_script_discursive(Db *db, Arena *arena, const Str8 *fields, Str8 *error)
{
    i64 seconds = 0;
    if (!headless_parse_integer(fields[2], 0, 86400, &seconds)) {
        *error = S8("segundos inválidos");
        return false;
    }
    u32 *lines = nullptr;
    u32 count = 0;
    Str8 text = headless_sheet_text(arena, fields[4], &lines, &count);
    i64 id = 0;
    Db_Verdict checked = DB_VERDICT_NONE;
    return db_discursive_answer_add(db, arena, fields[1], 0, text, nullptr, 0, lines, count,
                                    (i32) seconds, fields[3], &id, &checked, error);
}

// Aplica um passo do --roteiro (ver o cabeçalho). Em falha, `error` diz o motivo.
static bool headless_script_step(Db *db, Arena *arena, const Str8 *fields, u32 count, Str8 *error)
{
    Str8 verb = fields[0];
    i64 number = 0;
    if (str8_equal(verb, S8("edital")) && count == 2) {
        Str8 json = {0};
        if (!headless_read_file(arena, fields[1], &json)) {
            *error = S8("o arquivo não abre (o motivo está acima)");
            return false;
        }
        db_set_actor(db, DB_ACTOR_AGENTE); // uma importação é dos agentes
        bool ok = db_import_edital(db, arena, json, nullptr, error);
        db_set_actor(db, DB_ACTOR_DONO);
        return ok;
    }
    if (str8_equal(verb, S8("crono")) && count == 3) {
        Str8 json = {0};
        if (!headless_read_file(arena, fields[1], &json)) {
            *error = S8("o arquivo não abre (o motivo está acima)");
            return false;
        }
        db_set_actor(db, DB_ACTOR_AGENTE);
        bool ok = import_json(db, arena, json, fields[1], fields[2], nullptr, error);
        db_set_actor(db, DB_ACTOR_DONO);
        return ok;
    }
    if (str8_equal(verb, S8("marcar")) && count == 3) {
        return db_set_done(db, arena, &fields[2], 1, true, fields[1], error);
    }
    if (str8_equal(verb, S8("parte")) && count == 5) {
        i64 total = 0;
        if (!headless_parse_integer(fields[3], 1, DB_MAX_PARTS, &number) ||
            !headless_parse_integer(fields[4], 2, DB_MAX_PARTS, &total)) {
            *error = S8("parte ou total inválido");
            return false;
        }
        return db_set_topic_study(db, arena, fields[2], 0, (i32) number, (i32) total, true,
                                  fields[1], error);
    }
    if (str8_equal(verb, S8("tarefa")) && count == 6) {
        if (!headless_parse_integer(fields[4], 0, INT32_MAX, &number)) {
            *error = S8("quantidade inválida");
            return false;
        }
        return db_set_crono_task(db, arena, fields[1], fields[2], fields[3], (i32) number,
                                 fields[5], error);
    }
    if (str8_equal(verb, S8("concluir")) && count == 4) {
        return db_set_crono_block_done(db, arena, fields[1], fields[2], true, fields[3], (Str8) {0},
                                       error);
    }
    if (str8_equal(verb, S8("foco")) && count == 6) {
        if (!headless_parse_integer(fields[3], 0, DB_MAX_FOCUS_SECONDS, &number)) {
            *error = S8("segundos inválidos");
            return false;
        }
        return db_add_focus_session(db, arena, fields[1], fields[2], number, fields[4], fields[5],
                                    nullptr, error);
    }
    if (str8_equal(verb, S8("revisar")) && count == 4) {
        if (!headless_parse_integer(fields[2], 1, 1000000, &number)) {
            *error = S8("versão inválida");
            return false;
        }
        return db_mark_note_reviewed(db, arena, fields[1], (i32) number, fields[3], nullptr, error);
    }
    if (str8_equal(verb, S8("estudar")) && count == 3) {
        return db_set_material_studied(db, arena, fields[1], true, fields[2], error);
    }
    if (str8_equal(verb, S8("responder")) && count == 6) {
        if (!headless_parse_integer(fields[3], 0, DB_ATTEMPT_MAX_SECONDS, &number)) {
            *error = S8("segundos inválidos");
            return false;
        }
        Db_AttemptNew in = {.question = fields[1],
                            .answer = fields[2],
                            .seconds = (i32) number,
                            .battery = fields[4],
                            .now = fields[5]};
        return db_add_attempt(db, arena, &in, nullptr, error);
    }
    if (str8_equal(verb, S8("favoritar")) && count == 3) {
        return db_set_note_favorite(db, arena, fields[1], true, fields[2], error);
    }
    if (str8_equal(verb, S8("sim")) && count == 5) {
        return headless_script_simulado(db, arena, fields, error);
    }
    if (str8_equal(verb, S8("escrever")) && count == 5) {
        return headless_script_discursive(db, arena, fields, error);
    }
    if (str8_equal(verb, S8("rascunho")) && count == 5) {
        return headless_script_draft(db, arena, fields, error);
    }
    if (str8_equal(verb, S8("entregar")) && count == 3) {
        return headless_script_deliver(db, arena, fields, error);
    }
    *error = S8("passo desconhecido ou com o número errado de campos");
    return false;
}

// Aplica o --roteiro inteiro, na ordem. Em falha, explica (linha e motivo) e devolve false.
static bool headless_run_script(Db *db, Arena *arena, const Headless_Options *options)
{
    Str8 script = options->script;
    u32 line_number = 0;
    for (u64 begin = 0; begin < script.len;) {
        u64 end = str8_find(script, S8("\n"), begin);
        Str8 line = str8_substr(script, begin, end);
        begin = end + 1;
        line_number++;
        if (line.len > 0 && line.data[line.len - 1] == '\r') {
            line = str8_prefix(line, line.len - 1); // arquivo escrito no Windows
        }
        if (line.len == 0 || line.data[0] == '#') {
            continue;
        }
        Str8 fields[HEADLESS_SCRIPT_FIELDS] = {0};
        u32 count = 0;
        Str8 rest = line;
        bool more = true;
        while (more && count < HEADLESS_SCRIPT_FIELDS) {
            Str8 field = rest;
            more = headless_split(rest, '|', &field, &rest);
            fields[count++] = field;
        }
        Str8 error = {0};
        if (more || !headless_script_step(db, arena, fields, count, &error)) {
            if (more) {
                error = S8("campos demais");
            }
            fprintf(stderr, HEADLESS_NAME ": %.*s:%u: %.*s\n", (int) options->script_path.len,
                    (const char *) options->script_path.data, line_number, (int) error.len,
                    (const char *) error.data);
            return false;
        }
    }
    return true;
}

// Abre o banco da captura, importa os arquivos, faz as marcações e aplica o roteiro. Em falha,
// explica e devolve nullptr.
static Db *headless_open_database(Arena *arena, const Headless_Options *options)
{
    Str8 error = {0};
    Db *db = db_open(arena, options->database, &error);
    if (db == nullptr) {
        fprintf(stderr, HEADLESS_NAME ": banco %.*s: %.*s\n", (int) options->database.len,
                (const char *) options->database.data, (int) error.len, (const char *) error.data);
        return nullptr;
    }
    const App_DateTime d = options->date;
    Str8 now = str8_fmt(arena, "%04d-%02d-%02d %02d:%02d:%02d", d.year, d.month, d.day, d.hour,
                        d.minute, d.second);
    // As importações são dos agentes, como no --importar do app; as marcações, o roteiro e a
    // captura, do dono (o diário de mudanças diz quem mudou).
    db_set_actor(db, DB_ACTOR_AGENTE);
    for (u32 i = 0; i < options->import_count; i++) {
        if (!import_json(db, arena, options->imported[i], options->imports[i], now, nullptr,
                         &error)) {
            fprintf(stderr, HEADLESS_NAME ": %.*s: %.*s\n", (int) options->imports[i].len,
                    (const char *) options->imports[i].data, (int) error.len,
                    (const char *) error.data);
            db_close(db);
            return nullptr;
        }
    }
    db_set_actor(db, DB_ACTOR_DONO);
    if (options->mark_count > 0) {
        Str8 date = str8_fmt(arena, "%04d-%02d-%02d", d.year, d.month, d.day);
        if (!db_set_done(db, arena, options->marks, options->mark_count, true, date, &error)) {
            fprintf(stderr, HEADLESS_NAME ": --marcar: %.*s\n", (int) error.len,
                    (const char *) error.data);
            db_close(db);
            return nullptr;
        }
    }
    if (options->script.len > 0 && !headless_run_script(db, arena, options)) {
        db_close(db);
        return nullptr;
    }
    return db;
}

// ---- Capturas ----------------------------------------------------------------------------

// Uma captura em andamento: o app, o alvo, o estado da entrada e o relógio.
// O executor do render (render.h, "Trabalho em paralelo") sem threads: as faixas de 4 threads,
// rodadas em ordem na thread do quadro. As capturas passam pelo mesmo caminho da janela (as faixas
// e o fundo dispensado por faixa) e saem com os mesmos pixels de uma thread só, sem depender do
// sistema para criar threads.
static void headless_run_tasks(void *user, R_TaskFn *task, void *data, u32 count)
{
    (void) user;
    for (u32 i = 0; i < count; i++) {
        task(data, i);
    }
}

static const R_Executor HEADLESS_EXECUTOR = {.run = headless_run_tasks, .threads = 4};

typedef struct Headless_Run {
    App *app;
    const Headless_Options *options;
    Arena *arena; // respostas aos pedidos (vivem até o fim da captura)
    Bitmap target;
    R_Canvas canvas; // o que está pintado no alvo (render.h, "Quadro igual")
    Input input;     // posição do mouse e botões entre quadros
    App_FrameInput frame;
    App_FrameOutput output; // pedidos do último quadro
    // Respostas para o próximo quadro.
    App_FetchResult fetched[HEADLESS_MAX_FETCHES];
    u32 fetched_count;
    App_OpenResult opened;
    App_FileResult chosen;
} Headless_Run;

// A resposta do manifesto para uma busca (ver o cabeçalho).
static App_FetchResult headless_fetch(const Headless_Options *options,
                                      const App_FetchRequest *request)
{
    App_FetchResult result = {.id = request->id, .status = APP_FETCH_OFFLINE};
    Str8 host = {0};
    Str8 path = {0};
    if (!platform_fetch_allowed(request->url, &host, &path)) {
        result.status = APP_FETCH_REFUSED;
        return result;
    }
    for (u32 i = 0; i < options->response_count; i++) {
        const Headless_Response *response = &options->responses[i];
        if (str8_equal(response->url, request->url)) {
            result.status = response->status;
            if (response->status == APP_FETCH_OK && response->body.len > request->max_bytes) {
                result.status = APP_FETCH_TOO_LARGE;
            } else if (response->status == APP_FETCH_OK) {
                result.http_status = response->http_status;
                result.body = response->body;
            }
            break;
        }
    }
    return result;
}

// Os pedidos do quadro viram as respostas do seguinte (nada sai do processo).
static void headless_answer(Headless_Run *run, Arena *arena)
{
    const App_FrameOutput *out = &run->output;
    for (u32 i = 0; i < out->fetch_count && run->fetched_count < HEADLESS_MAX_FETCHES; i++) {
        run->fetched[run->fetched_count++] = headless_fetch(run->options, &out->fetches[i]);
    }
    if (out->open.id != 0) {
        Str8 uri = {0};
        App_OpenStatus status = platform_open_target(arena, out->open.target, &uri);
        if (status == APP_OPEN_OK && !platform_is_web_link(out->open.target)) {
            FileInfo info = {0};
            Str8 error = {0};
            bool exists =
                file_info(arena, out->open.target, &info, &error) && info.kind != FILE_KIND_MISSING;
            status = exists ? APP_OPEN_OK : APP_OPEN_NOT_FOUND;
        }
        run->opened = (App_OpenResult) {.id = out->open.id, .status = status};
    }
    if (out->choose_file.id != 0) {
        Str8 path = run->options->choose_path;
        run->chosen =
            (App_FileResult) {.id = out->choose_file.id,
                              .status = path.len > 0 ? APP_FILE_CHOSEN : APP_FILE_CANCELLED,
                              .path = path};
    }
}

static bool headless_has_answers(const Headless_Run *run)
{
    return run->fetched_count > 0 || run->opened.id != 0 || run->chosen.id != 0;
}

static void headless_frame(Headless_Run *run, const InputEvent *events, u32 event_count)
{
    run->input.events = events;
    run->input.event_count = event_count;
    // As respostas aos pedidos do quadro anterior (copiadas: os do próximo vão para `run`).
    App_FetchResult fetched[HEADLESS_MAX_FETCHES];
    u32 fetched_count = run->fetched_count;
    memcpy(fetched, run->fetched, sizeof(App_FetchResult) * fetched_count);
    run->frame.fetched = fetched;
    run->frame.fetched_count = fetched_count;
    run->frame.opened = run->opened;
    run->frame.chosen = run->chosen;
    run->fetched_count = 0;
    run->opened = (App_OpenResult) {0};
    run->chosen = (App_FileResult) {0};
    app_frame(run->app, &run->frame, run->target, &run->output);
    headless_answer(run, run->arena);
}

// Mais `count` quadros, 1/60 s um depois do outro.
static void headless_frames(Headless_Run *run, u32 count)
{
    for (u32 i = 0; i < count; i++) {
        run->frame.time_us += HEADLESS_FRAME_US;
        headless_frame(run, nullptr, 0);
    }
}

// Quadros até a tela assentar (ver o cabeçalho). false (com o motivo em stderr) se ela não assenta
// em HEADLESS_SETTLE_MAX_FRAMES quadros: uma animação ou um despertar que não para é um defeito
// (parada, a tela não pode gastar CPU; docs/convencoes.md, "Animação"), e a captura falha em vez
// de gravar um quadro qualquer dele.
static bool headless_settle(Headless_Run *run)
{
    for (u32 i = 0; i < HEADLESS_SETTLE_MAX_FRAMES; i++) {
        u64 now = run->frame.time_us;
        u64 wake = run->output.wake_at_us;
        if (run->output.animating || headless_has_answers(run)) {
            run->frame.time_us = now + HEADLESS_FRAME_US;
        } else if (wake != 0 && wake <= now + HEADLESS_SETTLE_HORIZON_US) {
            run->frame.time_us = MAX(wake, now + 1);
        } else {
            return true;
        }
        headless_frame(run, nullptr, 0);
    }
    fprintf(stderr,
            HEADLESS_NAME
            ": a tela não assentou em %u quadros (o app pediu animação ou um despertar "
            "próximo em todos): há uma animação ou um temporizador sem fim\n",
            HEADLESS_SETTLE_MAX_FRAMES);
    return false;
}

// Bit de modificador de uma tecla (0 se ela não é modificador).
static u32 headless_key_mod(Key key)
{
    switch (key) {
    case KEY_SHIFT:
        return MOD_SHIFT;
    case KEY_CTRL:
        return MOD_CTRL;
    case KEY_ALT:
        return MOD_ALT;
    case KEY_SUPER:
        return MOD_SUPER;
    default:
        return 0;
    }
}

// O cursor desenhado pelo app (a ponta de uma ferramenta das marcações) por cima da captura, onde
// o mouse está, como a tela o mostraria (o sistema desenha os outros: a captura não os tem).
static void headless_compose_cursor(Headless_Run *run)
{
    const Bitmap *cursor = &run->output.cursor_image;
    if (cursor->pixels == nullptr || !run->input.mouse_inside) {
        return;
    }
    i32 ox = (i32) run->input.mouse_position.x - run->output.cursor_hot_x;
    i32 oy = (i32) run->input.mouse_position.y - run->output.cursor_hot_y;
    for (i32 y = 0; y < cursor->height; y++) {
        i32 ty = oy + y;
        if (ty < 0 || ty >= run->target.height) {
            continue;
        }
        for (i32 x = 0; x < cursor->width; x++) {
            i32 tx = ox + x;
            if (tx < 0 || tx >= run->target.width) {
                continue;
            }
            u32 src = cursor->pixels[(i64) y * cursor->stride + x];
            u32 a = src >> 24u;
            u32 *dst = &run->target.pixels[(i64) ty * run->target.stride + tx];
            u32 out = 0;
            for (u32 shift = 0; shift < 24u; shift += 8u) {
                u32 s = (src >> shift) & 0xFFu;
                u32 d = (*dst >> shift) & 0xFFu;
                out |= ((s * a + d * (255u - a) + 127u) / 255u) << shift;
            }
            *dst = out;
        }
    }
}

// Entrega uma ação num quadro (1/60 s depois do anterior).
static void headless_act(Headless_Run *run, const Headless_Action *action)
{
    InputEvent events[HEADLESS_ACTION_EVENT_COUNT] = {0};
    u32 count = 0;
    Input *input = &run->input;
    switch (action->kind) {
    case HEADLESS_ACTION_CLICK: {
        V2 point = action->position;
        input->mouse_position = point;
        input->mouse_inside = point.x >= 0.0f && point.y >= 0.0f &&
                              point.x < (f32) run->target.width &&
                              point.y < (f32) run->target.height;
        events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = point};
        events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                                        .button = MOUSE_BUTTON_LEFT,
                                        .position = point,
                                        .mods = input->mods};
        events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP,
                                        .button = MOUSE_BUTTON_LEFT,
                                        .position = point,
                                        .mods = input->mods};
        break;
    }
    case HEADLESS_ACTION_PRESS:
    case HEADLESS_ACTION_MOVE: {
        V2 point = action->position;
        input->mouse_position = point;
        input->mouse_inside = point.x >= 0.0f && point.y >= 0.0f &&
                              point.x < (f32) run->target.width &&
                              point.y < (f32) run->target.height;
        events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_MOVE, .position = point};
        if (action->kind == HEADLESS_ACTION_PRESS) {
            input->mouse_buttons |= 1u << MOUSE_BUTTON_LEFT;
            events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                                            .button = MOUSE_BUTTON_LEFT,
                                            .position = point,
                                            .mods = input->mods};
        }
        break;
    }
    case HEADLESS_ACTION_RELEASE:
        input->mouse_buttons &= ~(1u << MOUSE_BUTTON_LEFT);
        events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP,
                                        .button = MOUSE_BUTTON_LEFT,
                                        .position = input->mouse_position,
                                        .mods = input->mods};
        break;
    case HEADLESS_ACTION_BUTTON:
        events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_DOWN,
                                        .button = action->button,
                                        .position = input->mouse_position,
                                        .mods = input->mods};
        events[count++] = (InputEvent) {.kind = INPUT_EVENT_MOUSE_UP,
                                        .button = action->button,
                                        .position = input->mouse_position,
                                        .mods = input->mods};
        break;
    case HEADLESS_ACTION_KEY:
        events[count++] = (InputEvent) {
            .kind = INPUT_EVENT_KEY_DOWN, .key = action->key, .mods = input->mods | action->mods};
        events[count++] = (InputEvent) {
            .kind = INPUT_EVENT_KEY_UP, .key = action->key, .mods = input->mods | action->mods};
        break;
    case HEADLESS_ACTION_HOLD:
        // Como na plataforma SDL3: o KEY_DOWN de um modificador já traz o próprio bit.
        input->mods |= action->mods | headless_key_mod(action->key);
        events[count++] =
            (InputEvent) {.kind = INPUT_EVENT_KEY_DOWN, .key = action->key, .mods = input->mods};
        break;
    case HEADLESS_ACTION_TEXT:
    case HEADLESS_ACTION_PASTE:
        events[count++] = (InputEvent) {
            .kind = action->kind == HEADLESS_ACTION_TEXT ? INPUT_EVENT_TEXT : INPUT_EVENT_PASTE,
            .text = action->text,
        };
        break;
    }
    run->frame.time_us += HEADLESS_FRAME_US;
    headless_frame(run, events, count);
}

// Renderiza uma tela num tema e grava o PNG. Usa `arena` só durante a chamada.
static bool headless_capture(Arena *arena, const Headless_Options *options, App_Screen screen,
                             Headless_Theme theme)
{
    TempArena temp = temp_begin(arena);
    Db *db = headless_open_database(arena, options);
    if (db == nullptr) {
        temp_end(temp);
        return false;
    }
    App *app = app_create(&(App_Config) {.db = db});
    if (app == nullptr) {
        fputs(HEADLESS_NAME ": falha ao iniciar o aplicativo (o motivo está acima)\n", stderr);
        db_close(db);
        temp_end(temp);
        return false;
    }
    app_set_screen(app, screen);
    app_set_theme(app, theme == HEADLESS_THEME_LIGHT ? APP_THEME_LIGHT : APP_THEME_DARK);
    if (options->edit_material.len > 0) {
        app_edit_material(app, options->edit_material);
    }
    if (options->simulado.len > 0) {
        app_open_simulado(app, options->simulado, options->simulado_what);
    }
    if (options->bateria.len > 0) {
        app_open_battery(app, options->bateria);
    }
    if (options->discursiva.len > 0) {
        app_open_discursive(app, str8_equal(options->discursiva, S8("-")) ? (Str8) {0}
                                                                          : options->discursiva);
    }
    Str8 slug = app_screen_slug(screen);
    if (options->evolucao_example && screen == APP_SCREEN_EVOLUCAO) {
        slug = S8("evolucao-exemplo");
    }
    if (options->simulado.len > 0) {
        slug = options->simulado_what == APP_SIMULADO_PROVA       ? S8("simulados-prova")
               : options->simulado_what == APP_SIMULADO_RESULTADO ? S8("simulados-resultado")
                                                                  : S8("simulados-correcao");
    }
    if (options->showcase) {
        app_show_showcase(app);
        slug = S8("componentes"); // "vitrine" é a do markdown (--documento vitrine.md)
    }
    if (options->document_path.len > 0) {
        app_show_document(app, options->document_path, options->document, options->document_images,
                          options->document_image_count);
        Str8 path = options->document_path;
        u64 start = path.len;
        while (start > 0 && path.data[start - 1] != '/' && path.data[start - 1] != '\\') {
            start--;
        }
        slug = str8_skip(path, start);
        if (str8_ends_with(slug, S8(".md"))) {
            slug = str8_chop(slug, 3);
        }
    }
    if (options->note_key.len > 0) {
        if (!app_show_note(app, options->note_key)) {
            fprintf(stderr, HEADLESS_NAME ": --nota: %.*s não é uma nota viva do edital ativo\n",
                    (int) options->note_key.len, (const char *) options->note_key.data);
            app_destroy(app);
            db_close(db);
            temp_end(temp);
            return false;
        }
        slug = options->note_key;
    }
    // Uma chave de nota não tem '/' (a de uma matéria tem: ela vale para o Edital e Materiais).
    Str8 open_key = options->open_materia;
    if (screen == APP_SCREEN_NOTAS && open_key.len > 0 &&
        str8_find(open_key, S8("/"), 0) >= open_key.len && options->note_key.len == 0 &&
        options->document_path.len == 0) {
        if (!app_show_note(app, options->open_materia)) {
            fprintf(stderr, HEADLESS_NAME ": --abrir: %.*s não é uma nota viva do edital ativo\n",
                    (int) options->open_materia.len, (const char *) options->open_materia.data);
            app_destroy(app);
            db_close(db);
            temp_end(temp);
            return false;
        }
        slug = str8_fmt(temp.arena, "notas-%.*s", (int) options->open_materia.len,
                        (const char *) options->open_materia.data);
    }
    bool materiais = screen == APP_SCREEN_MATERIAIS;
    if ((screen == APP_SCREEN_EDITAL || materiais) && options->open_materia.len > 0) {
        if (!app_open_materia(app, options->open_materia)) {
            fprintf(stderr, HEADLESS_NAME ": --abrir: a matéria %.*s não existe no edital ativo\n",
                    (int) options->open_materia.len, (const char *) options->open_materia.data);
            app_destroy(app);
            db_close(db);
            temp_end(temp);
            return false;
        }
        Str8 key = options->open_materia;
        u64 slash = key.len;
        while (slash > 0 && key.data[slash - 1] != '/') {
            slash--;
        }
        slug = str8_skip(key, slash);
        if (materiais) {
            slug = str8_fmt(temp.arena, "materiais-%.*s", (int) slug.len, (const char *) slug.data);
        }
    }

    if (options->beacons) {
        app_tutorial_beacons(app);
    }
    // O que a atualização automática diria ao app (as capturas dela: a notificação do que mudou, a
    // da desfeita, a da versão nova com a instalação numa pasta protegida, e Configurações).
    for (u32 i = 0; i < options->update_count; i++) {
        Str8 update = options->updates[i];
        if (str8_equal(update, S8("protegida-windows"))) {
            app_update_protected(app, S8("C:\\Program Files\\MentorIA"),
                                 S8("C:\\Users\\voce\\AppData\\Local\\Programs\\MentorIA"), true);
        } else if (str8_equal(update, S8("protegida-linux"))) {
            app_update_protected(app, S8("/usr/local"), S8("/home/voce/.local"), false);
        } else if (str8_starts_with(update, S8("feita:"))) {
            app_update_report(app, str8_skip(update, 6), (Str8) {0});
        } else if (str8_starts_with(update, S8("desfeita:"))) {
            app_update_report(app, (Str8) {0}, str8_skip(update, 9));
        } else if (str8_starts_with(update, S8("baixando:"))) {
            app_update_pending(app, str8_skip(update, 9));
            app_update_announce(app, str8_skip(update, 9));
        } else {
            app_update_announce(app, str8_skip(update, 5));
        }
    }
    if (options->tutorial > 0) {
        // O tutorial no passo pedido (o banco de exemplo embutido, como nos de verdade).
        slug = str8_fmt(temp.arena, "tutorial-%.*s-%u", (int) options->tutorial_name.len,
                        (const char *) options->tutorial_name.data, options->tutorial_step);
        (void) app_tutorial_start(app, (App_TourChapter) (options->tutorial - 1u),
                                  options->tutorial_step);
    }
    u64 pixel_count = (u64) options->width * (u64) options->height;
    Headless_Run run = {
        .app = app,
        .options = options,
        .arena = arena,
        .target =
            {
                .pixels = PUSH_ARRAY_NO_ZERO(arena, u32, pixel_count),
                .width = options->width,
                .height = options->height,
                .stride = options->width,
            },
    };
    // Mouse parado desde o começo: o primeiro quadro monta o layout e os seguintes mostram o
    // hover do que estiver sob ele.
    V2 mouse = options->mouse;
    run.input = (Input) {
        .mouse_position = mouse,
        .mouse_inside = options->has_mouse && mouse.x >= 0.0f && mouse.y >= 0.0f &&
                        mouse.x < (f32) options->width && mouse.y < (f32) options->height,
    };
    run.frame = (App_FrameInput) {
        .input = &run.input,
        .canvas = &run.canvas, // o quadro igual não é pintado, como na janela
        .executor = &HEADLESS_EXECUTOR,
        .display_scale = options->scale,
        .system_dark = false,
        .time_us = HEADLESS_START_US,
        .local = options->date,
        .semantics = options->semantics,
    };
    headless_frame(&run, nullptr, 0);
#ifndef HEADLESS_SOBRE_BIBLIOTECAS
    if (options->evolucao_example && screen == APP_SCREEN_EVOLUCAO) {
        app_test_evolucao_example(app);
        headless_frame(&run, nullptr, 0);
    }
#endif
    bool settled = true;
    if (options->action_count == 0) {
        if (options->frames > 0) {
            headless_frames(&run, options->frames - 1);
        } else {
            settled = headless_settle(&run);
        }
    } else {
        settled = headless_settle(&run);
        for (u32 i = 0; i < options->action_count && settled; i++) {
            headless_act(&run, &options->actions[i]);
            bool last = i + 1 == options->action_count;
            if (last && options->frames > 0) {
                headless_frames(&run, options->frames - 1);
            } else {
                settled = headless_settle(&run);
            }
        }
    }
    if (options->tutorial == 0 && (options->bateria.len > 0 || app_questoes_stage(app).len > 0)) {
        slug = str8_fmt(temp.arena, "questoes-%.*s", (int) app_questoes_stage(app).len,
                        (const char *) app_questoes_stage(app).data);
    }
    if (options->name.len > 0) {
        slug = options->name;
    }
    Str8 semantic_tree = {0};
#ifndef HEADLESS_SOBRE_BIBLIOTECAS
    if (options->semantics) {
        semantic_tree = ui_access_dump(app->ui, temp.arena);
    }
#endif
    headless_compose_cursor(&run);
    app_destroy(app);
    Str8 save_error = {0};
    if (settled && options->save_path.len > 0 &&
        !db_copy_to(db, temp.arena, options->save_path, &save_error)) {
        fprintf(stderr, HEADLESS_NAME ": --gravar %.*s: %.*s\n", (int) options->save_path.len,
                (const char *) options->save_path.data, (int) save_error.len,
                (const char *) save_error.data);
        settled = false;
    }
    db_close(db);
    if (!settled) {
        fprintf(stderr, HEADLESS_NAME ": %.*s: captura não gravada\n", (int) slug.len,
                (const char *) slug.data);
        temp_end(temp);
        return false;
    }

    Str8 png = png_encode(arena, run.target);
    Str8 theme_name = headless_theme_name(theme);
    Str8 path =
        str8_fmt(arena, "%.*s/%.*s-%.*s.png", (int) options->out_dir.len,
                 (const char *) options->out_dir.data, (int) slug.len, (const char *) slug.data,
                 (int) theme_name.len, (const char *) theme_name.data);
    bool ok = headless_write_file(arena, path, png);
    if (ok) {
        printf("%.*s\n", (int) path.len, (const char *) path.data);
    }
    if (ok && options->semantics) {
        Str8 txt = str8_fmt(arena, "%.*s.txt", (int) (path.len - 4u), (const char *) path.data);
        ok = headless_write_file(
            arena, txt,
            str8_fmt(arena, "%.*s\n", (int) semantic_tree.len, (const char *) semantic_tree.data));
        if (ok) {
            printf("%.*s\n", (int) txt.len, (const char *) txt.data);
        }
    }
    temp_end(temp);
    return ok;
}

// --icone: a marca com transparência nos lados dos ícones (DIR/mentoria-<lado>.png).
static bool headless_icons(Arena *arena, const Headless_Options *options)
{
    App *app = app_create(&(App_Config) {0});
    if (app == nullptr) {
        fputs(HEADLESS_NAME ": falha ao iniciar o aplicativo\n", stderr);
        return false;
    }
    static const i32 sides[] = {16, 20, 24, 32, 40, 48, 64, 128, 256, 512};
    bool ok = true;
    for (u32 i = 0; i < ARRAY_COUNT(sides) && ok; i++) {
        TempArena temp = temp_begin(arena);
        Bitmap logo = app_logo_bitmap(app, temp.arena, sides[i]);
        Str8 path = str8_fmt(temp.arena, "%.*s/mentoria-%d.png", (int) options->out_dir.len,
                             (const char *) options->out_dir.data, sides[i]);
        ok = headless_write_file(temp.arena, path, png_encode_rgba(temp.arena, logo));
        if (ok) {
            printf("%.*s\n", (int) path.len, (const char *) path.data);
        }
        temp_end(temp);
    }
    app_destroy(app);
    return ok;
}

// --abertura: a tela de abertura com a barra na porcentagem pedida, já toda aparecida.
static bool headless_splash(Arena *arena, const Headless_Options *options)
{
    App *app = app_create(&(App_Config) {0});
    if (app == nullptr) {
        fputs(HEADLESS_NAME ": falha ao iniciar o aplicativo\n", stderr);
        return false;
    }
    i32 width = (i32) floorf(APP_SPLASH_WIDTH * options->scale + 0.5f);
    i32 height = (i32) floorf(APP_SPLASH_HEIGHT * options->scale + 0.5f);
    Bitmap target = {.pixels = PUSH_ARRAY(arena, u32, (u64) width * (u64) height),
                     .width = width,
                     .height = height,
                     .stride = width};
    // A etapa que a abertura de verdade diria nessa porcentagem (os pesos de platform_startup: o
    // banco 40%, as preferências e o edital 10%, a janela 20%, as telas 30%).
    f32 p = options->splash;
    u32 steps = app_prepare_steps();
    u32 stage = p < 0.40f ? 0u : p < 0.50f ? 1u : p < 0.70f ? 2u : p < 1.0f ? 3u : 4u;
    u32 step = stage == 3 ? (u32) ((p - 0.70f) / 0.30f * (f32) steps) : 0u;
    App_SplashInput input = {
        .display_scale = options->scale,
        .time_us = 2000000u, // a entrada (700 ms) já terminou
        .start_us = 0,
        .progress = p,
        .status = options->splash_line.len > 0 ? options->splash_line
                                               : app_splash_label(stage, step, true),
    };
    app_splash_frame(app, &input, target);
    app_destroy(app);
    Str8 file = options->name.len > 0 ? options->name : S8("abertura");
    Str8 path =
        str8_fmt(arena, "%.*s/%.*s.png", (int) options->out_dir.len,
                 (const char *) options->out_dir.data, (int) file.len, (const char *) file.data);
    bool ok = headless_write_file(arena, path, png_encode(arena, target));
    if (ok) {
        printf("%.*s\n", (int) path.len, (const char *) path.data);
    }
    return ok;
}

int main(int argc, char *argv[])
{
    Headless_Options options = {0};
    if (!headless_parse_args(argc, argv, &options)) {
        return 2;
    }
    Arena *arena = arena_create(0);
    int status = 0;
    if (!headless_check_out_dir(arena, options.out_dir)) {
        status = 2;
    }
    if (status == 0 && (options.icons || options.has_splash)) {
        if (options.icons && !headless_icons(arena, &options)) {
            status = 1;
        }
        if (status == 0 && options.has_splash && !headless_splash(arena, &options)) {
            status = 1;
        }
        arena_destroy(arena);
        scratch_release_thread();
        return status;
    }
    for (u32 i = 0; i < options.import_count && status == 0; i++) {
        if (!headless_read_file(arena, options.imports[i], &options.imported[i])) {
            status = 1;
        }
    }
    if (status == 0 && options.script_path.len > 0 &&
        !headless_read_file(arena, options.script_path, &options.script)) {
        status = 1;
    }
    if (status == 0 && options.network_path.len > 0 && !headless_load_network(arena, &options)) {
        status = 1;
    }
    if (status == 0 && options.document_path.len > 0) {
        if (headless_read_file(arena, options.document_path, &options.document)) {
            headless_load_document_images(arena, &options);
        } else {
            status = 1;
        }
    }
    for (u32 t = 0; t < HEADLESS_THEME_COUNT && status == 0; t++) {
        for (u32 s = 0; s < APP_SCREEN_COUNT && status == 0; s++) {
            if (options.themes[t] && options.screens[s] &&
                !headless_capture(arena, &options, (App_Screen) s, (Headless_Theme) t)) {
                status = 1;
            }
        }
    }
    arena_destroy(arena);
    scratch_release_thread();
    return status;
}
