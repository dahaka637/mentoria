// math_symbols.c — o vocabulário: a tabela dos comandos do LaTeX que o módulo entende, a classe
// dos caracteres digitados direto (ASCII e Unicode) e os alfabetos matemáticos do Unicode
// (\mathbf, \mathbb, \mathcal...: as letras viram os "Mathematical Alphanumeric Symbols",
// U+1D400 em diante, que a fonte de matemática tem).

typedef enum : u8 {
    MATH_CMD_SYMBOL,       // um caractere da classe dada
    MATH_CMD_BIGOP,        // operador grande (\sum, \int)
    MATH_CMD_OPNAME,       // operador escrito em texto reto (\sin, \lim)
    MATH_CMD_FONT,         // \mathbf{...}: o alfabeto do argumento
    MATH_CMD_TEXT,         // \text{...}
    MATH_CMD_FRAC,         // \frac, \dfrac, \binom...
    MATH_CMD_SQRT,         // \sqrt[n]{...}
    MATH_CMD_ACCENT,       // \hat, \vec, \widehat, \overrightarrow...
    MATH_CMD_LINE,         // \overline, \underline, \overbrace, \underbrace
    MATH_CMD_CLASS,        // \mathop{...}, \mathrel{...}...
    MATH_CMD_OPERATORNAME, // \operatorname{...} e \operatorname*{...}
    MATH_CMD_SPACE,        // \, \quad...
    MATH_CMD_STYLE,        // \displaystyle...
    MATH_CMD_BIG,          // \big( \Bigl[ ...
    MATH_CMD_LEFT,
    MATH_CMD_RIGHT,
    MATH_CMD_MIDDLE,
    MATH_CMD_BEGIN,
    MATH_CMD_END,
    MATH_CMD_LIMITS,
    MATH_CMD_NOLIMITS,
    MATH_CMD_OVERSET, // \overset{acima}{base}, \stackrel
    MATH_CMD_UNDERSET,
    MATH_CMD_NOT,  // \not=, \not\in
    MATH_CMD_PMOD, // \pmod{n}
    MATH_CMD_NEWLINE,
} Math_CommandKind;

// Bandeiras dos comandos.
enum : u8 {
    MATH_FLAG_NOLIMITS = 1,  // BIGOP: índices ao lado também no estilo de exibição (integrais)
    MATH_FLAG_LIMITS = 2,    // OPNAME: limites acima e abaixo no estilo de exibição (\lim, \max)
    MATH_FLAG_WIDE = 4,      // ACCENT: a maior variante que cabe na base (\widehat)
    MATH_FLAG_ARROW = 8,     // ACCENT: esticado para cobrir a base (\overrightarrow)
    MATH_FLAG_BINOM = 16,    // FRAC: sem barra, entre parênteses
    MATH_FLAG_NEGATIVE = 32, // SPACE: negativo (\!)
};

typedef struct Math_Command {
    const char *name; // sem a barra
    u32 value;        // SYMBOL, BIGOP, ACCENT: codepoint; FONT: alfabeto; FRAC: estilo + 1;
                      // SPACE: mu (1/18 em); STYLE: estilo; BIG: 1..4; LINE: Math_AccentKind
    Math_CommandKind kind;
    Math_Class cls;
    u8 flags;
    const char *text; // OPNAME: o texto do operador
} Math_Command;

typedef enum : u8 {
    MATH_ALPHA_DEFAULT, // letras latinas e gregas minúsculas em itálico, o resto reto
    MATH_ALPHA_RM,
    MATH_ALPHA_IT,
    MATH_ALPHA_BF,
    MATH_ALPHA_BI, // \boldsymbol: negrito itálico
    MATH_ALPHA_SF,
    MATH_ALPHA_TT,
    MATH_ALPHA_CAL,
    MATH_ALPHA_BB,
    MATH_ALPHA_FRAK,
} Math_Alphabet;

#define MATH_SYM(n, cp, c) {.name = (n), .value = (cp), .kind = MATH_CMD_SYMBOL, .cls = (c)}
#define MATH_LARGE(n, cp, f) \
    {.name = (n), .value = (cp), .kind = MATH_CMD_BIGOP, .cls = MATH_OP, .flags = (f)}
#define MATH_NAME(n, t, f) \
    {.name = (n), .kind = MATH_CMD_OPNAME, .cls = MATH_OP, .flags = (f), .text = (t)}
#define MATH_ENTRY(n, k, v) {.name = (n), .value = (v), .kind = (k)}

static const Math_Command math_commands[] = {
    // Letras gregas (as minúsculas viram itálico pelo alfabeto padrão).
    MATH_SYM("alpha", 0x3B1, MATH_ORD),
    MATH_SYM("beta", 0x3B2, MATH_ORD),
    MATH_SYM("gamma", 0x3B3, MATH_ORD),
    MATH_SYM("delta", 0x3B4, MATH_ORD),
    MATH_SYM("epsilon", 0x3F5, MATH_ORD),
    MATH_SYM("varepsilon", 0x3B5, MATH_ORD),
    MATH_SYM("zeta", 0x3B6, MATH_ORD),
    MATH_SYM("eta", 0x3B7, MATH_ORD),
    MATH_SYM("theta", 0x3B8, MATH_ORD),
    MATH_SYM("vartheta", 0x3D1, MATH_ORD),
    MATH_SYM("iota", 0x3B9, MATH_ORD),
    MATH_SYM("kappa", 0x3BA, MATH_ORD),
    MATH_SYM("varkappa", 0x3F0, MATH_ORD),
    MATH_SYM("lambda", 0x3BB, MATH_ORD),
    MATH_SYM("mu", 0x3BC, MATH_ORD),
    MATH_SYM("nu", 0x3BD, MATH_ORD),
    MATH_SYM("xi", 0x3BE, MATH_ORD),
    MATH_SYM("omicron", 0x3BF, MATH_ORD),
    MATH_SYM("pi", 0x3C0, MATH_ORD),
    MATH_SYM("varpi", 0x3D6, MATH_ORD),
    MATH_SYM("rho", 0x3C1, MATH_ORD),
    MATH_SYM("varrho", 0x3F1, MATH_ORD),
    MATH_SYM("sigma", 0x3C3, MATH_ORD),
    MATH_SYM("varsigma", 0x3C2, MATH_ORD),
    MATH_SYM("tau", 0x3C4, MATH_ORD),
    MATH_SYM("upsilon", 0x3C5, MATH_ORD),
    MATH_SYM("phi", 0x3D5, MATH_ORD),
    MATH_SYM("varphi", 0x3C6, MATH_ORD),
    MATH_SYM("chi", 0x3C7, MATH_ORD),
    MATH_SYM("psi", 0x3C8, MATH_ORD),
    MATH_SYM("omega", 0x3C9, MATH_ORD),
    MATH_SYM("Gamma", 0x393, MATH_ORD),
    MATH_SYM("Delta", 0x394, MATH_ORD),
    MATH_SYM("Theta", 0x398, MATH_ORD),
    MATH_SYM("Lambda", 0x39B, MATH_ORD),
    MATH_SYM("Xi", 0x39E, MATH_ORD),
    MATH_SYM("Pi", 0x3A0, MATH_ORD),
    MATH_SYM("Sigma", 0x3A3, MATH_ORD),
    MATH_SYM("Upsilon", 0x3A5, MATH_ORD),
    MATH_SYM("Phi", 0x3A6, MATH_ORD),
    MATH_SYM("Psi", 0x3A8, MATH_ORD),
    MATH_SYM("Omega", 0x3A9, MATH_ORD),

    // Símbolos comuns (Ord).
    MATH_SYM("infty", 0x221E, MATH_ORD),
    MATH_SYM("emptyset", 0x2205, MATH_ORD),
    MATH_SYM("varnothing", 0x2205, MATH_ORD),
    MATH_SYM("forall", 0x2200, MATH_ORD),
    MATH_SYM("exists", 0x2203, MATH_ORD),
    MATH_SYM("nexists", 0x2204, MATH_ORD),
    MATH_SYM("partial", 0x2202, MATH_ORD),
    MATH_SYM("nabla", 0x2207, MATH_ORD),
    MATH_SYM("prime", 0x2032, MATH_ORD),
    MATH_SYM("angle", 0x2220, MATH_ORD),
    MATH_SYM("measuredangle", 0x2221, MATH_ORD),
    MATH_SYM("triangle", 0x25B3, MATH_ORD),
    MATH_SYM("square", 0x25A1, MATH_ORD),
    MATH_SYM("Box", 0x25A1, MATH_ORD),
    MATH_SYM("blacksquare", 0x25A0, MATH_ORD),
    MATH_SYM("ell", 0x2113, MATH_ORD),
    MATH_SYM("hbar", 0x210F, MATH_ORD),
    MATH_SYM("aleph", 0x2135, MATH_ORD),
    MATH_SYM("Re", 0x211C, MATH_ORD),
    MATH_SYM("Im", 0x2111, MATH_ORD),
    MATH_SYM("wp", 0x2118, MATH_ORD),
    MATH_SYM("top", 0x22A4, MATH_ORD),
    MATH_SYM("bot", 0x22A5, MATH_ORD),
    MATH_SYM("neg", 0xAC, MATH_ORD),
    MATH_SYM("lnot", 0xAC, MATH_ORD),
    MATH_SYM("imath", 0x1D6A4, MATH_ORD),
    MATH_SYM("jmath", 0x1D6A5, MATH_ORD),
    MATH_SYM("vdots", 0x22EE, MATH_ORD),
    MATH_SYM("ldots", 0x2026, MATH_INNER),
    MATH_SYM("dots", 0x2026, MATH_INNER),
    MATH_SYM("cdots", 0x22EF, MATH_INNER),
    MATH_SYM("ddots", 0x22F1, MATH_INNER),
    MATH_SYM("backslash", 0x5C, MATH_ORD),
    MATH_SYM("%", 0x25, MATH_ORD),
    MATH_SYM("#", 0x23, MATH_ORD),
    MATH_SYM("&", 0x26, MATH_ORD),
    MATH_SYM("$", 0x24, MATH_ORD),
    MATH_SYM("_", 0x5F, MATH_ORD),
    MATH_SYM("vert", 0x7C, MATH_ORD),
    MATH_SYM("Vert", 0x2016, MATH_ORD),
    MATH_SYM("|", 0x2016, MATH_ORD),
    MATH_SYM("dagger", 0x2020, MATH_BIN),
    MATH_SYM("ddagger", 0x2021, MATH_BIN),
    MATH_SYM("checkmark", 0x2713, MATH_ORD),
    MATH_SYM("degree", 0xB0, MATH_ORD),

    // Delimitadores.
    MATH_SYM("{", 0x7B, MATH_OPEN),
    MATH_SYM("}", 0x7D, MATH_CLOSE),
    MATH_SYM("lbrace", 0x7B, MATH_OPEN),
    MATH_SYM("rbrace", 0x7D, MATH_CLOSE),
    MATH_SYM("lbrack", 0x5B, MATH_OPEN),
    MATH_SYM("rbrack", 0x5D, MATH_CLOSE),
    MATH_SYM("langle", 0x27E8, MATH_OPEN),
    MATH_SYM("rangle", 0x27E9, MATH_CLOSE),
    MATH_SYM("lfloor", 0x230A, MATH_OPEN),
    MATH_SYM("rfloor", 0x230B, MATH_CLOSE),
    MATH_SYM("lceil", 0x2308, MATH_OPEN),
    MATH_SYM("rceil", 0x2309, MATH_CLOSE),
    MATH_SYM("lvert", 0x7C, MATH_OPEN),
    MATH_SYM("rvert", 0x7C, MATH_CLOSE),
    MATH_SYM("lVert", 0x2016, MATH_OPEN),
    MATH_SYM("rVert", 0x2016, MATH_CLOSE),
    MATH_SYM("lgroup", 0x27EE, MATH_OPEN),
    MATH_SYM("rgroup", 0x27EF, MATH_CLOSE),

    // Binários.
    MATH_SYM("pm", 0xB1, MATH_BIN),
    MATH_SYM("mp", 0x2213, MATH_BIN),
    MATH_SYM("times", 0xD7, MATH_BIN),
    MATH_SYM("div", 0xF7, MATH_BIN),
    MATH_SYM("cdot", 0x22C5, MATH_BIN),
    MATH_SYM("ast", 0x2217, MATH_BIN),
    MATH_SYM("star", 0x22C6, MATH_BIN),
    MATH_SYM("circ", 0x2218, MATH_BIN),
    MATH_SYM("bullet", 0x2219, MATH_BIN),
    MATH_SYM("setminus", 0x2216, MATH_BIN),
    MATH_SYM("cup", 0x222A, MATH_BIN),
    MATH_SYM("cap", 0x2229, MATH_BIN),
    MATH_SYM("sqcup", 0x2294, MATH_BIN),
    MATH_SYM("sqcap", 0x2293, MATH_BIN),
    MATH_SYM("uplus", 0x228E, MATH_BIN),
    MATH_SYM("oplus", 0x2295, MATH_BIN),
    MATH_SYM("ominus", 0x2296, MATH_BIN),
    MATH_SYM("otimes", 0x2297, MATH_BIN),
    MATH_SYM("oslash", 0x2298, MATH_BIN),
    MATH_SYM("odot", 0x2299, MATH_BIN),
    MATH_SYM("wedge", 0x2227, MATH_BIN),
    MATH_SYM("land", 0x2227, MATH_BIN),
    MATH_SYM("vee", 0x2228, MATH_BIN),
    MATH_SYM("lor", 0x2228, MATH_BIN),
    MATH_SYM("diamond", 0x22C4, MATH_BIN),
    MATH_SYM("amalg", 0x2A3F, MATH_BIN),
    MATH_SYM("triangleleft", 0x25C1, MATH_BIN),
    MATH_SYM("triangleright", 0x25B7, MATH_BIN),

    // Relações.
    MATH_SYM("leq", 0x2264, MATH_REL),
    MATH_SYM("le", 0x2264, MATH_REL),
    MATH_SYM("geq", 0x2265, MATH_REL),
    MATH_SYM("ge", 0x2265, MATH_REL),
    MATH_SYM("leqslant", 0x2A7D, MATH_REL),
    MATH_SYM("geqslant", 0x2A7E, MATH_REL),
    MATH_SYM("leqq", 0x2266, MATH_REL),
    MATH_SYM("geqq", 0x2267, MATH_REL),
    MATH_SYM("nleq", 0x2270, MATH_REL),
    MATH_SYM("ngeq", 0x2271, MATH_REL),
    MATH_SYM("nless", 0x226E, MATH_REL),
    MATH_SYM("ngtr", 0x226F, MATH_REL),
    MATH_SYM("lesssim", 0x2272, MATH_REL),
    MATH_SYM("gtrsim", 0x2273, MATH_REL),
    MATH_SYM("ll", 0x226A, MATH_REL),
    MATH_SYM("gg", 0x226B, MATH_REL),
    MATH_SYM("neq", 0x2260, MATH_REL),
    MATH_SYM("ne", 0x2260, MATH_REL),
    MATH_SYM("equiv", 0x2261, MATH_REL),
    MATH_SYM("approx", 0x2248, MATH_REL),
    MATH_SYM("approxeq", 0x224A, MATH_REL),
    MATH_SYM("cong", 0x2245, MATH_REL),
    MATH_SYM("sim", 0x223C, MATH_REL),
    MATH_SYM("simeq", 0x2243, MATH_REL),
    MATH_SYM("asymp", 0x224D, MATH_REL),
    MATH_SYM("propto", 0x221D, MATH_REL),
    MATH_SYM("doteq", 0x2250, MATH_REL),
    MATH_SYM("triangleq", 0x225C, MATH_REL),
    MATH_SYM("coloneqq", 0x2254, MATH_REL),
    MATH_SYM("eqqcolon", 0x2255, MATH_REL),
    MATH_SYM("in", 0x2208, MATH_REL),
    MATH_SYM("notin", 0x2209, MATH_REL),
    MATH_SYM("ni", 0x220B, MATH_REL),
    MATH_SYM("owns", 0x220B, MATH_REL),
    MATH_SYM("subset", 0x2282, MATH_REL),
    MATH_SYM("supset", 0x2283, MATH_REL),
    MATH_SYM("subseteq", 0x2286, MATH_REL),
    MATH_SYM("supseteq", 0x2287, MATH_REL),
    MATH_SYM("subsetneq", 0x228A, MATH_REL),
    MATH_SYM("supsetneq", 0x228B, MATH_REL),
    MATH_SYM("nsubseteq", 0x2288, MATH_REL),
    MATH_SYM("nsupseteq", 0x2289, MATH_REL),
    MATH_SYM("sqsubseteq", 0x2291, MATH_REL),
    MATH_SYM("sqsupseteq", 0x2292, MATH_REL),
    MATH_SYM("prec", 0x227A, MATH_REL),
    MATH_SYM("succ", 0x227B, MATH_REL),
    MATH_SYM("preceq", 0x2AAF, MATH_REL),
    MATH_SYM("succeq", 0x2AB0, MATH_REL),
    MATH_SYM("mid", 0x2223, MATH_REL),
    MATH_SYM("nmid", 0x2224, MATH_REL),
    MATH_SYM("parallel", 0x2225, MATH_REL),
    MATH_SYM("nparallel", 0x2226, MATH_REL),
    MATH_SYM("perp", 0x27C2, MATH_REL),
    MATH_SYM("models", 0x22A8, MATH_REL),
    MATH_SYM("vdash", 0x22A2, MATH_REL),
    MATH_SYM("dashv", 0x22A3, MATH_REL),
    MATH_SYM("therefore", 0x2234, MATH_REL),
    MATH_SYM("because", 0x2235, MATH_REL),
    MATH_SYM("smile", 0x2323, MATH_REL),
    MATH_SYM("frown", 0x2322, MATH_REL),
    MATH_SYM("bowtie", 0x22C8, MATH_REL),

    // Setas (relações).
    MATH_SYM("to", 0x2192, MATH_REL),
    MATH_SYM("rightarrow", 0x2192, MATH_REL),
    MATH_SYM("leftarrow", 0x2190, MATH_REL),
    MATH_SYM("gets", 0x2190, MATH_REL),
    MATH_SYM("leftrightarrow", 0x2194, MATH_REL),
    MATH_SYM("Rightarrow", 0x21D2, MATH_REL),
    MATH_SYM("Leftarrow", 0x21D0, MATH_REL),
    MATH_SYM("Leftrightarrow", 0x21D4, MATH_REL),
    MATH_SYM("longrightarrow", 0x27F6, MATH_REL),
    MATH_SYM("longleftarrow", 0x27F5, MATH_REL),
    MATH_SYM("longleftrightarrow", 0x27F7, MATH_REL),
    MATH_SYM("Longrightarrow", 0x27F9, MATH_REL),
    MATH_SYM("Longleftarrow", 0x27F8, MATH_REL),
    MATH_SYM("Longleftrightarrow", 0x27FA, MATH_REL),
    MATH_SYM("implies", 0x27F9, MATH_REL),
    MATH_SYM("impliedby", 0x27F8, MATH_REL),
    MATH_SYM("iff", 0x27FA, MATH_REL),
    MATH_SYM("mapsto", 0x21A6, MATH_REL),
    MATH_SYM("longmapsto", 0x27FC, MATH_REL),
    MATH_SYM("uparrow", 0x2191, MATH_REL),
    MATH_SYM("downarrow", 0x2193, MATH_REL),
    MATH_SYM("updownarrow", 0x2195, MATH_REL),
    MATH_SYM("Uparrow", 0x21D1, MATH_REL),
    MATH_SYM("Downarrow", 0x21D3, MATH_REL),
    MATH_SYM("Updownarrow", 0x21D5, MATH_REL),
    MATH_SYM("nearrow", 0x2197, MATH_REL),
    MATH_SYM("searrow", 0x2198, MATH_REL),
    MATH_SYM("swarrow", 0x2199, MATH_REL),
    MATH_SYM("nwarrow", 0x2196, MATH_REL),
    MATH_SYM("hookrightarrow", 0x21AA, MATH_REL),
    MATH_SYM("hookleftarrow", 0x21A9, MATH_REL),
    MATH_SYM("rightleftharpoons", 0x21CC, MATH_REL),

    // Pontuação.
    MATH_SYM("colon", 0x3A, MATH_PUNCT),
    MATH_SYM("cdotp", 0x22C5, MATH_PUNCT),

    // Operadores grandes.
    MATH_LARGE("sum", 0x2211, 0),
    MATH_LARGE("prod", 0x220F, 0),
    MATH_LARGE("coprod", 0x2210, 0),
    MATH_LARGE("bigcup", 0x22C3, 0),
    MATH_LARGE("bigcap", 0x22C2, 0),
    MATH_LARGE("bigvee", 0x22C1, 0),
    MATH_LARGE("bigwedge", 0x22C0, 0),
    MATH_LARGE("bigoplus", 0x2A01, 0),
    MATH_LARGE("bigotimes", 0x2A02, 0),
    MATH_LARGE("bigodot", 0x2A00, 0),
    MATH_LARGE("biguplus", 0x2A04, 0),
    MATH_LARGE("bigsqcup", 0x2A06, 0),
    MATH_LARGE("int", 0x222B, MATH_FLAG_NOLIMITS),
    MATH_LARGE("iint", 0x222C, MATH_FLAG_NOLIMITS),
    MATH_LARGE("iiint", 0x222D, MATH_FLAG_NOLIMITS),
    MATH_LARGE("oint", 0x222E, MATH_FLAG_NOLIMITS),
    MATH_LARGE("oiint", 0x222F, MATH_FLAG_NOLIMITS),

    // Operadores com nome (também os da notação brasileira: \sen, \tg...).
    MATH_NAME("sin", "sin", 0),
    MATH_NAME("cos", "cos", 0),
    MATH_NAME("tan", "tan", 0),
    MATH_NAME("cot", "cot", 0),
    MATH_NAME("sec", "sec", 0),
    MATH_NAME("csc", "csc", 0),
    MATH_NAME("arcsin", "arcsin", 0),
    MATH_NAME("arccos", "arccos", 0),
    MATH_NAME("arctan", "arctan", 0),
    MATH_NAME("sinh", "sinh", 0),
    MATH_NAME("cosh", "cosh", 0),
    MATH_NAME("tanh", "tanh", 0),
    MATH_NAME("coth", "coth", 0),
    MATH_NAME("sen", "sen", 0),
    MATH_NAME("tg", "tg", 0),
    MATH_NAME("cotg", "cotg", 0),
    MATH_NAME("cossec", "cossec", 0),
    MATH_NAME("arcsen", "arcsen", 0),
    MATH_NAME("arctg", "arctg", 0),
    MATH_NAME("senh", "senh", 0),
    MATH_NAME("log", "log", 0),
    MATH_NAME("ln", "ln", 0),
    MATH_NAME("lg", "lg", 0),
    MATH_NAME("exp", "exp", 0),
    MATH_NAME("arg", "arg", 0),
    MATH_NAME("deg", "deg", 0),
    MATH_NAME("dim", "dim", 0),
    MATH_NAME("ker", "ker", 0),
    MATH_NAME("hom", "hom", 0),
    MATH_NAME("det", "det", MATH_FLAG_LIMITS),
    MATH_NAME("gcd", "gcd", MATH_FLAG_LIMITS),
    MATH_NAME("mdc", "mdc", 0),
    MATH_NAME("mmc", "mmc", 0),
    MATH_NAME("max", "max", MATH_FLAG_LIMITS),
    MATH_NAME("min", "min", MATH_FLAG_LIMITS),
    MATH_NAME("sup", "sup", MATH_FLAG_LIMITS),
    MATH_NAME("inf", "inf", MATH_FLAG_LIMITS),
    MATH_NAME("lim", "lim", MATH_FLAG_LIMITS),
    MATH_NAME("liminf", "lim inf", MATH_FLAG_LIMITS),
    MATH_NAME("limsup", "lim sup", MATH_FLAG_LIMITS),
    MATH_NAME("Pr", "Pr", MATH_FLAG_LIMITS),
    MATH_NAME("bmod", "mod", 0),

    // Fontes.
    MATH_ENTRY("mathrm", MATH_CMD_FONT, MATH_ALPHA_RM),
    MATH_ENTRY("mathit", MATH_CMD_FONT, MATH_ALPHA_IT),
    MATH_ENTRY("mathbf", MATH_CMD_FONT, MATH_ALPHA_BF),
    MATH_ENTRY("boldsymbol", MATH_CMD_FONT, MATH_ALPHA_BI),
    MATH_ENTRY("bm", MATH_CMD_FONT, MATH_ALPHA_BI),
    MATH_ENTRY("mathsf", MATH_CMD_FONT, MATH_ALPHA_SF),
    MATH_ENTRY("mathtt", MATH_CMD_FONT, MATH_ALPHA_TT),
    MATH_ENTRY("mathcal", MATH_CMD_FONT, MATH_ALPHA_CAL),
    MATH_ENTRY("mathscr", MATH_CMD_FONT, MATH_ALPHA_CAL),
    MATH_ENTRY("mathbb", MATH_CMD_FONT, MATH_ALPHA_BB),
    MATH_ENTRY("mathfrak", MATH_CMD_FONT, MATH_ALPHA_FRAK),
    MATH_ENTRY("mathnormal", MATH_CMD_FONT, MATH_ALPHA_DEFAULT),
    MATH_ENTRY("text", MATH_CMD_TEXT, 0),
    MATH_ENTRY("textrm", MATH_CMD_TEXT, 0),
    MATH_ENTRY("textnormal", MATH_CMD_TEXT, 0),
    MATH_ENTRY("mbox", MATH_CMD_TEXT, 0),

    // Frações (valor: estilo forçado + 1).
    MATH_ENTRY("frac", MATH_CMD_FRAC, 0),
    MATH_ENTRY("dfrac", MATH_CMD_FRAC, MATH_STYLE_D + 1),
    MATH_ENTRY("tfrac", MATH_CMD_FRAC, MATH_STYLE_T + 1),
    MATH_ENTRY("cfrac", MATH_CMD_FRAC, MATH_STYLE_D + 1),
    {.name = "binom", .kind = MATH_CMD_FRAC, .flags = MATH_FLAG_BINOM},
    {.name = "dbinom", .value = MATH_STYLE_D + 1, .kind = MATH_CMD_FRAC, .flags = MATH_FLAG_BINOM},
    {.name = "tbinom", .value = MATH_STYLE_T + 1, .kind = MATH_CMD_FRAC, .flags = MATH_FLAG_BINOM},
    MATH_ENTRY("sqrt", MATH_CMD_SQRT, 0),

    // Acentos (os combinantes do Unicode, encaixados pela tabela MATH).
    MATH_ENTRY("hat", MATH_CMD_ACCENT, 0x302),
    MATH_ENTRY("check", MATH_CMD_ACCENT, 0x30C),
    MATH_ENTRY("tilde", MATH_CMD_ACCENT, 0x303),
    MATH_ENTRY("acute", MATH_CMD_ACCENT, 0x301),
    MATH_ENTRY("grave", MATH_CMD_ACCENT, 0x300),
    MATH_ENTRY("dot", MATH_CMD_ACCENT, 0x307),
    MATH_ENTRY("ddot", MATH_CMD_ACCENT, 0x308),
    MATH_ENTRY("breve", MATH_CMD_ACCENT, 0x306),
    MATH_ENTRY("bar", MATH_CMD_ACCENT, 0x304),
    MATH_ENTRY("vec", MATH_CMD_ACCENT, 0x20D7),
    MATH_ENTRY("mathring", MATH_CMD_ACCENT, 0x30A),
    {.name = "widehat", .value = 0x302, .kind = MATH_CMD_ACCENT, .flags = MATH_FLAG_WIDE},
    {.name = "widetilde", .value = 0x303, .kind = MATH_CMD_ACCENT, .flags = MATH_FLAG_WIDE},
    {.name = "widecheck", .value = 0x30C, .kind = MATH_CMD_ACCENT, .flags = MATH_FLAG_WIDE},
    {.name = "overrightarrow", .value = 0x20D7, .kind = MATH_CMD_ACCENT, .flags = MATH_FLAG_ARROW},
    {.name = "overleftarrow", .value = 0x20D6, .kind = MATH_CMD_ACCENT, .flags = MATH_FLAG_ARROW},
    {.name = "overleftrightarrow",
     .value = 0x20E1,
     .kind = MATH_CMD_ACCENT,
     .flags = MATH_FLAG_ARROW},
    MATH_ENTRY("overline", MATH_CMD_LINE, MATH_ACCENT_OVERLINE),
    MATH_ENTRY("underline", MATH_CMD_LINE, MATH_ACCENT_UNDERLINE),
    MATH_ENTRY("overbrace", MATH_CMD_LINE, MATH_ACCENT_OVERBRACE),
    MATH_ENTRY("underbrace", MATH_CMD_LINE, MATH_ACCENT_UNDERBRACE),

    // Classes.
    {.name = "mathord", .kind = MATH_CMD_CLASS, .cls = MATH_ORD},
    {.name = "mathop", .kind = MATH_CMD_CLASS, .cls = MATH_OP},
    {.name = "mathbin", .kind = MATH_CMD_CLASS, .cls = MATH_BIN},
    {.name = "mathrel", .kind = MATH_CMD_CLASS, .cls = MATH_REL},
    {.name = "mathopen", .kind = MATH_CMD_CLASS, .cls = MATH_OPEN},
    {.name = "mathclose", .kind = MATH_CMD_CLASS, .cls = MATH_CLOSE},
    {.name = "mathpunct", .kind = MATH_CMD_CLASS, .cls = MATH_PUNCT},
    {.name = "mathinner", .kind = MATH_CMD_CLASS, .cls = MATH_INNER},
    MATH_ENTRY("operatorname", MATH_CMD_OPERATORNAME, 0),

    // Espaços, em mu (1/18 em).
    MATH_ENTRY(",", MATH_CMD_SPACE, 3),
    MATH_ENTRY("thinspace", MATH_CMD_SPACE, 3),
    MATH_ENTRY(":", MATH_CMD_SPACE, 4),
    MATH_ENTRY(">", MATH_CMD_SPACE, 4),
    MATH_ENTRY("medspace", MATH_CMD_SPACE, 4),
    MATH_ENTRY(";", MATH_CMD_SPACE, 5),
    MATH_ENTRY("thickspace", MATH_CMD_SPACE, 5),
    MATH_ENTRY(" ", MATH_CMD_SPACE, 6),
    MATH_ENTRY("enspace", MATH_CMD_SPACE, 9),
    MATH_ENTRY("quad", MATH_CMD_SPACE, 18),
    MATH_ENTRY("qquad", MATH_CMD_SPACE, 36),
    {.name = "!", .value = 3, .kind = MATH_CMD_SPACE, .flags = MATH_FLAG_NEGATIVE},
    {.name = "negthinspace", .value = 3, .kind = MATH_CMD_SPACE, .flags = MATH_FLAG_NEGATIVE},

    // Estilos.
    MATH_ENTRY("displaystyle", MATH_CMD_STYLE, MATH_STYLE_D),
    MATH_ENTRY("textstyle", MATH_CMD_STYLE, MATH_STYLE_T),
    MATH_ENTRY("scriptstyle", MATH_CMD_STYLE, MATH_STYLE_S),
    MATH_ENTRY("scriptscriptstyle", MATH_CMD_STYLE, MATH_STYLE_SS),

    // Delimitadores de tamanho fixo.
    {.name = "big", .value = 1, .kind = MATH_CMD_BIG, .cls = MATH_ORD},
    {.name = "Big", .value = 2, .kind = MATH_CMD_BIG, .cls = MATH_ORD},
    {.name = "bigg", .value = 3, .kind = MATH_CMD_BIG, .cls = MATH_ORD},
    {.name = "Bigg", .value = 4, .kind = MATH_CMD_BIG, .cls = MATH_ORD},
    {.name = "bigl", .value = 1, .kind = MATH_CMD_BIG, .cls = MATH_OPEN},
    {.name = "Bigl", .value = 2, .kind = MATH_CMD_BIG, .cls = MATH_OPEN},
    {.name = "biggl", .value = 3, .kind = MATH_CMD_BIG, .cls = MATH_OPEN},
    {.name = "Biggl", .value = 4, .kind = MATH_CMD_BIG, .cls = MATH_OPEN},
    {.name = "bigr", .value = 1, .kind = MATH_CMD_BIG, .cls = MATH_CLOSE},
    {.name = "Bigr", .value = 2, .kind = MATH_CMD_BIG, .cls = MATH_CLOSE},
    {.name = "biggr", .value = 3, .kind = MATH_CMD_BIG, .cls = MATH_CLOSE},
    {.name = "Biggr", .value = 4, .kind = MATH_CMD_BIG, .cls = MATH_CLOSE},
    {.name = "bigm", .value = 1, .kind = MATH_CMD_BIG, .cls = MATH_REL},
    {.name = "Bigm", .value = 2, .kind = MATH_CMD_BIG, .cls = MATH_REL},
    {.name = "biggm", .value = 3, .kind = MATH_CMD_BIG, .cls = MATH_REL},
    {.name = "Biggm", .value = 4, .kind = MATH_CMD_BIG, .cls = MATH_REL},

    // Estrutura.
    MATH_ENTRY("left", MATH_CMD_LEFT, 0),
    MATH_ENTRY("right", MATH_CMD_RIGHT, 0),
    MATH_ENTRY("middle", MATH_CMD_MIDDLE, 0),
    MATH_ENTRY("begin", MATH_CMD_BEGIN, 0),
    MATH_ENTRY("end", MATH_CMD_END, 0),
    MATH_ENTRY("limits", MATH_CMD_LIMITS, 0),
    MATH_ENTRY("nolimits", MATH_CMD_NOLIMITS, 0),
    MATH_ENTRY("overset", MATH_CMD_OVERSET, 0),
    {.name = "stackrel", .kind = MATH_CMD_OVERSET, .cls = MATH_REL, .flags = 1},
    MATH_ENTRY("underset", MATH_CMD_UNDERSET, 0),
    MATH_ENTRY("not", MATH_CMD_NOT, 0),
    MATH_ENTRY("pmod", MATH_CMD_PMOD, 0),
    MATH_ENTRY("\\", MATH_CMD_NEWLINE, 0),
};

#undef MATH_SYM
#undef MATH_LARGE
#undef MATH_NAME
#undef MATH_ENTRY

static const Math_Command *math_command_find(Str8 name)
{
    for (u32 i = 0; i < ARRAY_COUNT(math_commands); i++) {
        const char *candidate = math_commands[i].name;
        if (strlen(candidate) == name.len && memcmp(candidate, name.data, name.len) == 0) {
            return &math_commands[i];
        }
    }
    return nullptr;
}

// Classe de um caractere digitado direto na fórmula. Os ASCII seguem o plain TeX ('-' vira o
// sinal de menos U+2212, '*' o asterisco centrado); os outros vêm da tabela dos comandos (≤ é
// relação como \leq); o resto é Ord.
static Math_Class math_char_class(u32 *codepoint)
{
    switch (*codepoint) {
    case '+':
        return MATH_BIN;
    case '-':
        *codepoint = 0x2212;
        return MATH_BIN;
    case '*':
        *codepoint = 0x2217;
        return MATH_BIN;
    case '=':
    case '<':
    case '>':
    case ':':
        return MATH_REL;
    case ',':
    case ';':
        return MATH_PUNCT;
    case '!':
    case '?':
    case ')':
    case ']':
        return MATH_CLOSE;
    case '(':
    case '[':
        return MATH_OPEN;
    default:
        break;
    }
    if (*codepoint >= 0x80) {
        for (u32 i = 0; i < ARRAY_COUNT(math_commands); i++) {
            const Math_Command *command = &math_commands[i];
            if ((command->kind == MATH_CMD_SYMBOL || command->kind == MATH_CMD_BIGOP) &&
                command->value == *codepoint) {
                return command->cls;
            }
        }
    }
    return MATH_ORD;
}

// Operadores grandes digitados direto (∑, ∫): a bandeira de limites deles.
static bool math_char_is_integral(u32 codepoint)
{
    return codepoint >= 0x222B && codepoint <= 0x2233;
}

// Negação de uma relação (\not=, \not\in): o caractere composto, ou 0 se não há.
static u32 math_negated(u32 codepoint)
{
    static const u32 pairs[][2] = {
        {'=', 0x2260},    {'<', 0x226E},    {'>', 0x226F},    {0x2261, 0x2262}, {0x2208, 0x2209},
        {0x220B, 0x220C}, {0x2282, 0x2284}, {0x2283, 0x2285}, {0x2286, 0x2288}, {0x2287, 0x2289},
        {0x223C, 0x2241}, {0x2248, 0x2249}, {0x2245, 0x2247}, {0x2243, 0x2244}, {0x2264, 0x2270},
        {0x2265, 0x2271}, {0x2223, 0x2224}, {0x2225, 0x2226}, {0x2203, 0x2204}, {0x227A, 0x2280},
        {0x227B, 0x2281},
    };
    for (u32 i = 0; i < ARRAY_COUNT(pairs); i++) {
        if (pairs[i][0] == codepoint) {
            return pairs[i][1];
        }
    }
    return 0;
}

// ---- Alfabetos matemáticos -----------------------------------------------------------------

// Posição de uma letra grega (ou ∇, ∂ e as variantes ϵ ϑ ϰ ϕ ϱ ϖ) num bloco grego dos
// alfanuméricos matemáticos, que seguem a ordem: maiúsculas, ∇, minúsculas, ∂ϵϑϰϕϱϖ. -1 se não é.
static i32 math_greek_slot(u32 codepoint)
{
    if (codepoint >= 0x391 && codepoint <= 0x3A9) {
        return (i32) (codepoint - 0x391);
    }
    if (codepoint >= 0x3B1 && codepoint <= 0x3C9) {
        return 26 + (i32) (codepoint - 0x3B1);
    }
    static const u32 extras[] = {0x2207, 0x2202, 0x3F5, 0x3D1, 0x3F0, 0x3D5, 0x3F1, 0x3D6};
    static const i32 slots[] = {25, 51, 52, 53, 54, 55, 56, 57};
    for (u32 i = 0; i < ARRAY_COUNT(extras); i++) {
        if (extras[i] == codepoint) {
            return slots[i];
        }
    }
    return -1;
}

// Letras que o Unicode pôs no bloco "Letterlike Symbols" antes dos alfanuméricos matemáticos:
// as lacunas destes (ℎ itálico, ℬ caligráfico, ℂ duplo...).
static u32 math_letterlike_hole(u32 codepoint)
{
    static const u32 holes[][2] = {
        {0x1D455, 0x210E}, {0x1D49D, 0x212C}, {0x1D4A0, 0x2130}, {0x1D4A1, 0x2131},
        {0x1D4A3, 0x210B}, {0x1D4A4, 0x2110}, {0x1D4A7, 0x2112}, {0x1D4A8, 0x2133},
        {0x1D4AD, 0x211B}, {0x1D4BA, 0x212F}, {0x1D4BC, 0x210A}, {0x1D4C4, 0x2134},
        {0x1D506, 0x212D}, {0x1D50B, 0x210C}, {0x1D50C, 0x2111}, {0x1D515, 0x211C},
        {0x1D51D, 0x2128}, {0x1D53A, 0x2102}, {0x1D53F, 0x210D}, {0x1D545, 0x2115},
        {0x1D547, 0x2119}, {0x1D548, 0x211A}, {0x1D549, 0x211D}, {0x1D551, 0x2124},
    };
    for (u32 i = 0; i < ARRAY_COUNT(holes); i++) {
        if (holes[i][0] == codepoint) {
            return holes[i][1];
        }
    }
    return codepoint;
}

// O caractere no alfabeto pedido. Letras latinas, algarismos e gregas mudam; o resto fica.
static u32 math_alphabet_map(Math_Alphabet alphabet, u32 codepoint)
{
    // Início das maiúsculas latinas e dos algarismos em cada alfabeto (0: não tem).
    static const struct {
        u32 latin;
        u32 digits;
        u32 greek;
    } blocks[] = {
        [MATH_ALPHA_DEFAULT] = {0x1D434, 0, 0x1D6E2}, // itálico (gregas: só minúsculas)
        [MATH_ALPHA_RM] = {0, 0, 0},
        [MATH_ALPHA_IT] = {0x1D434, 0, 0x1D6E2},
        [MATH_ALPHA_BF] = {0x1D400, 0x1D7CE, 0x1D6A8},
        [MATH_ALPHA_BI] = {0x1D468, 0x1D7CE, 0x1D71C},
        [MATH_ALPHA_SF] = {0x1D5A0, 0x1D7E2, 0},
        [MATH_ALPHA_TT] = {0x1D670, 0x1D7F6, 0},
        [MATH_ALPHA_CAL] = {0x1D49C, 0, 0},
        [MATH_ALPHA_BB] = {0x1D538, 0x1D7D8, 0},
        [MATH_ALPHA_FRAK] = {0x1D504, 0, 0},
    };
    u32 latin = blocks[alphabet].latin;
    if (latin != 0 && codepoint >= 'A' && codepoint <= 'Z') {
        return math_letterlike_hole(latin + (codepoint - 'A'));
    }
    if (latin != 0 && codepoint >= 'a' && codepoint <= 'z') {
        return math_letterlike_hole(latin + 26 + (codepoint - 'a'));
    }
    u32 digits = blocks[alphabet].digits;
    if (digits != 0 && codepoint >= '0' && codepoint <= '9') {
        return digits + (codepoint - '0');
    }
    i32 slot = blocks[alphabet].greek != 0 ? math_greek_slot(codepoint) : -1;
    // No alfabeto padrão as maiúsculas gregas ficam retas, e ∇ e ∂ também (como no TeX).
    if (slot < 0 || (alphabet == MATH_ALPHA_DEFAULT && (slot <= 25 || slot == 51))) {
        return codepoint;
    }
    return blocks[alphabet].greek + (u32) slot;
}
