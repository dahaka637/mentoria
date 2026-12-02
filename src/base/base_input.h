// base_input.h — vocabulário de entrada (teclado e mouse) compartilhado pelas camadas.
//
// A plataforma traduz os eventos do sistema para estes tipos; app e ui só conhecem estes.
// Posições estão em pixels da área de conteúdo da janela, origem no canto superior esquerdo.

#ifndef BASE_INPUT_H
#define BASE_INPUT_H

// Teclas identificadas pelo símbolo do layout ativo (Ctrl+Q é o "Q" impresso na tecla), com uma
// exceção: '-', '=' e '+' valem pela posição (scancode), com ou sem Shift, porque a meta do
// Cronograma anda com elas de 1 em 1 e Shift + '-' daria '_' (e, no layout americano, Shift + '='
// daria '+'). Os algarismos do teclado numérico (com Num Lock) chegam como os da fileira.
typedef enum : u8 {
    KEY_NONE = 0,
    KEY_A,
    KEY_B,
    KEY_C,
    KEY_D,
    KEY_E,
    KEY_F,
    KEY_G,
    KEY_H,
    KEY_I,
    KEY_J,
    KEY_K,
    KEY_L,
    KEY_M,
    KEY_N,
    KEY_O,
    KEY_P,
    KEY_Q,
    KEY_R,
    KEY_S,
    KEY_T,
    KEY_U,
    KEY_V,
    KEY_W,
    KEY_X,
    KEY_Y,
    KEY_Z,
    KEY_DIGIT_0,
    KEY_DIGIT_1,
    KEY_DIGIT_2,
    KEY_DIGIT_3,
    KEY_DIGIT_4,
    KEY_DIGIT_5,
    KEY_DIGIT_6,
    KEY_DIGIT_7,
    KEY_DIGIT_8,
    KEY_DIGIT_9,
    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_F6,
    KEY_F7,
    KEY_F8,
    KEY_F9,
    KEY_F10,
    KEY_F11,
    KEY_F12,
    KEY_ESCAPE,
    KEY_ENTER,
    KEY_TAB,
    KEY_BACKSPACE,
    KEY_DELETE,
    KEY_INSERT,
    KEY_SPACE,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_UP,
    KEY_DOWN,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_MINUS,  // a tecla '-' da fileira (com ou sem Shift) e o '-' do teclado numérico
    KEY_EQUALS, // a tecla '=' da fileira, com ou sem Shift (no ABNT2 e no americano, '+' é Shift +
                // ela)
    KEY_PLUS,   // o '+' do teclado numérico e o '+' de layouts em que ele tem tecla própria
    // Modificadores como teclas (lados esquerdo e direito iguais): chegam como KEY_DOWN e KEY_UP
    // próprios, para quem precisa saber que um modificador foi apertado sozinho (ex.: Ctrl
    // segurado mostra os atalhos). O estado deles também vem em `mods` (no KEY_DOWN, já com o
    // próprio; no KEY_UP, já sem). Se a janela perde o foco com um deles apertado, a plataforma
    // manda o KEY_UP: nenhum fica preso. A repetição da tecla segurada pode ou não chegar
    // (depende do sistema); quem conta tempo usa o primeiro KEY_DOWN, sem `repeat`.
    KEY_SHIFT,
    KEY_CTRL,
    KEY_ALT,
    KEY_SUPER,
    KEY_COUNT
} Key;

// Modificadores (máscara de bits em u32).
enum : u32 {
    MOD_SHIFT = 1u << 0u,
    MOD_CTRL = 1u << 1u,
    MOD_ALT = 1u << 2u,
    MOD_SUPER = 1u << 3u,
};

typedef enum : u8 {
    MOUSE_BUTTON_LEFT,
    MOUSE_BUTTON_RIGHT,
    MOUSE_BUTTON_MIDDLE,
    MOUSE_BUTTON_BACK,    // lateral "voltar" (X1)
    MOUSE_BUTTON_FORWARD, // lateral "avançar" (X2)
    MOUSE_BUTTON_COUNT
} MouseButton;

typedef enum : u8 {
    INPUT_EVENT_KEY_DOWN,    // key, mods, repeat
    INPUT_EVENT_KEY_UP,      // key, mods
    INPUT_EVENT_TEXT,        // text (UTF-8 já composto: acentos, teclas mortas)
    INPUT_EVENT_MOUSE_MOVE,  // position
    INPUT_EVENT_MOUSE_DOWN,  // button, position, mods
    INPUT_EVENT_MOUSE_UP,    // button, position, mods
    INPUT_EVENT_MOUSE_WHEEL, // wheel, position, mods
    INPUT_EVENT_MOUSE_LEAVE, // o ponteiro saiu da janela
    // A janela ganhou o foco do sistema (o usuário voltou ao app, por exemplo depois de rodar um
    // agente no terminal): o app confere se outro processo gravou no banco.
    INPUT_EVENT_FOCUS_GAINED,
    // Texto em composição pelo sistema (IME, tecla morta à espera da letra): `text` é a composição
    // inteira até agora, que substitui a anterior; vazio = a composição acabou (confirmada, e
    // então chega um INPUT_EVENT_TEXT, ou cancelada). Só chega com um campo de texto ativo
    // (App_FrameOutput.text_input).
    INPUT_EVENT_TEXT_EDITING,
    // O atalho de colar do sistema (Ctrl+V, Shift+Insert) com um campo de texto ativo: a
    // plataforma lê a área de transferência e entrega o texto (UTF-8 válido, pode ter quebras de
    // linha) no lugar da tecla.
    INPUT_EVENT_PASTE,
} InputEventKind;

typedef struct InputEvent {
    InputEventKind kind;
    Key key;
    MouseButton button;
    bool repeat; // tecla repetida por estar segurada
    u32 mods;    // MOD_* ativos no momento do evento
    V2 position; // pixels
    V2 wheel;    // em "linhas"; y > 0 rola para cima (o conteúdo desce), x > 0 para a direita
    Str8 text;   // TEXT, TEXT_EDITING e PASTE
} InputEvent;

// Entrada de um quadro: os eventos em ordem e o estado ao fim deles.
typedef struct Input {
    const InputEvent *events;
    u32 event_count;
    V2 mouse_position;
    bool mouse_inside;
    u32 mouse_buttons; // bit (1u << MouseButton) para cada botão pressionado
    u32 mods;          // MOD_* ativos
} Input;

#endif // BASE_INPUT_H
