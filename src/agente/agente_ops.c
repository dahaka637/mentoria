// agente_ops.c — a tabela de operações do mentoria-agente: o nome, a classe, os parâmetros, o
// exemplo e a função de cada operação, e o SQL das operações de lista e de detalhe (sobre as
// visões v_*). É a única descrição das operações: a ajuda, a validação dos argumentos, os esquemas
// JSON de `operacoes` e as ferramentas do MCP saem daqui.
//
// Os nomes dos campos têm um significado só, em todas as operações (brain/API/glossario.md):
// questoes_feitas (questões distintas respondidas) ≠ respostas (tentativas); acerto (primeira
// tentativa de cada questão, D9) ≠ acerto_ultima; estudado_em ≠ revisoes; previsto ≠ feito.

// Um tópico (ou assunto) e tudo abaixo dele: ?1 é a chave.
#define AG_SUBTREE(col) "(" col " = ?1 OR (" col " > ?1 || '/' AND " col " < ?1 || '0'))"
// A busca: o texto pedido aparece no campo sem caixa nem acento ("licitacao" acha "Licitação"),
// como na busca do app; %, _ e \ valem por si (a função contem do banco, db_agente.c).
#define AG_BUSCA(expr) "contem(" expr ", ?1)"

#define AG_P(name_, kind_, required_, values_, desc_) \
    {.name = (name_),                                 \
     .kind = (kind_),                                 \
     .required = (required_),                         \
     .values = (values_),                             \
     .desc = (desc_)}

// ---- topicos ------------------------------------------------------------------------------------

// shortcut: cada página junta v_topico inteira (os blocos e os contatos de todos os tópicos: 0,6 s
// no volume fogo, desde a migração 30; v_material_topico soma as contas prontas), porque ela agrega
// o cargo inteiro antes de ler a página; cada coluna como uma consulta do próprio tópico (como
// v_bloco) faria a página e o `topico` baratos, mas a lista inteira (as ordens e os filtros) de 3 a
// 5 vezes mais cara: só com contas por tópico guardadas, quando a lista pesar no uso. O total sem
// filtro (ou só com --materia) conta em v_item.
#define AG_TOPICOS_FROM                                                   \
    "v_topico AS t LEFT JOIN v_questao_item AS qi ON qi.chave = t.chave " \
    "LEFT JOIN v_revisao_item AS ri ON ri.chave = t.chave "               \
    "LEFT JOIN v_material_topico AS mt ON mt.chave = t.chave "            \
    "LEFT JOIN v_topico_partes AS tp ON tp.chave = t.chave"
// O estudo em partes (migrações 55 e 64): as partes marcadas da volta mais recente, o total e a
// volta, ou null.
#define AG_TOPICOS_PARTES                                                                         \
    "json(CASE WHEN tp.chave IS NOT NULL THEN json_object('feitas', tp.feitas, 'de', tp.partes, " \
    "'volta', tp.volta) END)"
#define AG_TOPICOS_ACERTO \
    "CASE WHEN qi.feitas > 0 THEN round(qi.primeiras_certas * 1.0 / qi.feitas, 4) END"
#define AG_TOPICOS_RESUMO                                                                  \
    "json_object('chave', t.chave, 'rotulo', t.rotulo, 'materia', t.materia, "             \
    "'estudado_em', t.marcado_em, 'voltas', coalesce((SELECT m.voltas FROM marcacao AS m " \
    "WHERE m.item = t.chave), 0), 'partes', " AG_TOPICOS_PARTES ", "                       \
    "'revisoes', t.revisoes, 'ultima_revisao', t.ultima_revisao, "                         \
    "'questoes', coalesce(qi.questoes, 0), 'questoes_feitas', coalesce(qi.feitas, 0), "    \
    "'respostas', coalesce(qi.tentativas, 0), 'acerto', " AG_TOPICOS_ACERTO ", "           \
    "'notas', coalesce(ri.notas, 0), 'materiais', coalesce(mt.materiais, 0), "             \
    "'blocos', t.blocos, 'blocos_feitos', t.blocos_feitos, "                               \
    "'dias_sem_contato', t.dias_sem_contato)"
#define AG_TOPICOS_COMPLETO                                                                      \
    "json_object('chave', t.chave, 'nome', t.nome, 'rotulo', t.rotulo, 'materia', t.materia, "   \
    "'materia_nome', t.materia_nome, 'estudado_em', t.marcado_em, "                              \
    "'voltas', coalesce((SELECT m.voltas FROM marcacao AS m WHERE m.item = t.chave), 0), "       \
    "'partes', " AG_TOPICOS_PARTES ", 'estudos', t.estudos, "                                    \
    "'revisoes', t.revisoes, 'primeiro_estudo', t.primeiro_estudo, "                             \
    "'ultima_revisao', t.ultima_revisao, 'ultimo_contato', t.ultimo_contato, "                   \
    "'proximo', t.proximo, 'dias_sem_contato', t.dias_sem_contato, "                             \
    "'questoes', coalesce(qi.questoes, 0), 'questoes_feitas', coalesce(qi.feitas, 0), "          \
    "'respostas', coalesce(qi.tentativas, 0), 'acerto', " AG_TOPICOS_ACERTO ", "                 \
    "'notas', coalesce(ri.notas, 0), 'notas_revisadas', coalesce(ri.notas_revisadas, 0), "       \
    "'materiais', coalesce(mt.materiais, 0), 'materiais_estudados', coalesce(mt.estudados, 0), " \
    "'blocos', t.blocos, 'blocos_feitos', t.blocos_feitos, 'baterias', t.baterias, "             \
    "'segundos_foco', t.segundos_foco, 'atrasos', t.atrasos)"

static const Ag_Filter AG_TOPICOS_FILTERS[] = {
    {"materia", "t.materia = ?1"},
    {"estado", "CASE ?1 WHEN 'nao_estudado' THEN t.marcado_em IS NULL "
               "WHEN 'estudado' THEN t.marcado_em IS NOT NULL WHEN 'revisado' THEN t.revisoes > 0 "
               "WHEN 'em_progresso' THEN tp.feitas > 0 AND tp.feitas < tp.partes END"},
    {"sem", "CASE ?1 WHEN 'questoes' THEN coalesce(qi.questoes, 0) = 0 "
            "WHEN 'notas' THEN coalesce(ri.notas, 0) = 0 "
            "WHEN 'materiais' THEN coalesce(mt.materiais, 0) = 0 END"},
    {"acerto-abaixo", "qi.feitas > 0 AND qi.primeiras_certas * 100.0 / qi.feitas < ?1"},
};
static const Ag_Order AG_TOPICOS_ORDERS[] = {
    {"chave", "t.pos", false},
    {"acerto",
     "printf('%08.4f', coalesce(qi.primeiras_certas * 1.0 / nullif(qi.feitas, 0), 9)) "
     "|| '|' || t.pos",
     false},
    {"estudo", "coalesce(t.marcado_em, '') || '|' || t.pos", false},
    {"revisao", "coalesce(t.ultima_revisao, '') || '|' || t.pos", false},
};
static const Ag_List AG_TOPICOS_LIST = {
    .from = AG_TOPICOS_FROM,
    // As linhas de v_topico são os tópicos de v_item, uma por tópico (as junções dão só colunas).
    .count_from = "(SELECT chave, materia FROM v_item WHERE topico) AS t",
    .count_with = "materia",
    .resumo = AG_TOPICOS_RESUMO,
    .completo = AG_TOPICOS_COMPLETO,
    .filters = AG_TOPICOS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_TOPICOS_FILTERS),
    .orders = AG_TOPICOS_ORDERS,
    .order_count = ARRAY_COUNT(AG_TOPICOS_ORDERS),
};
static const Ag_Param AG_TOPICOS_PARAMS[] = {
    AG_P("materia", AG_P_STR, false, nullptr, "chave da matéria (a do edital)"),
    AG_P("estado", AG_P_ENUM, false, "nao_estudado|estudado|revisado|em_progresso",
         "estado de estudo (em_progresso: com partes estudadas e outras não)"),
    AG_P("sem", AG_P_ENUM, false, "questoes|notas|materiais",
         "tópicos sem questões, notas ou materiais"),
    AG_P("acerto-abaixo", AG_P_INT, false, nullptr,
         "acerto (primeira tentativa) abaixo de N por cento"),
    AG_P("ordenar", AG_P_ENUM, false, "chave|acerto|estudo|revisao",
         "chave (padrão), acerto (menor primeiro), estudo (o mais antigo primeiro, os nunca "
         "estudados antes), revisao"),
};

// ---- materiais ----------------------------------------------------------------------------------

#define AG_MATERIAIS_RESUMO                                                                \
    "json_object('chave', m.chave, 'item', m.item, 'materia', m.materia, 'tipo', m.tipo, " \
    "'titulo', m.titulo, 'link', m.link, 'segundos', m.segundos, 'estudado_em', m.estudado_em)"
#define AG_MATERIAIS_COMPLETO                                                                  \
    "json_object('chave', m.chave, 'item', m.item, 'materia', m.materia, "                     \
    "'materia_nome', m.materia_nome, 'grupo', m.grupo, 'assunto', m.assunto, 'tipo', m.tipo, " \
    "'titulo', m.titulo, 'link', m.link, 'origem', m.origem, 'segundos', m.segundos, "         \
    "'duracao', m.duracao, 'descricao', m.descricao, 'youtube_titulo', m.youtube_titulo, "     \
    "'youtube_canal', m.youtube_canal, 'youtube_situacao', m.youtube_situacao, "               \
    "'autor', m.autor, 'criado_em', m.criado_em, 'alterado_em', m.alterado_em, "               \
    "'estudado_em', m.estudado_em, 'proprio', json(iif(m.proprio, 'true', 'false')))"
static const Ag_Filter AG_MATERIAIS_FILTERS[] = {
    {"materia", "m.materia = ?1"},
    {"topico", AG_SUBTREE("m.item")},
    {"tipo", "m.tipo = ?1"},
    {"estudado", "(m.estudado_em IS NOT NULL) = ?1"},
    {"busca", AG_BUSCA("m.titulo || ' ' || coalesce(m.descricao, '')")},
};
static const Ag_Order AG_MATERIAIS_ORDERS[] = {{"chave", "m.chave", false}};
static const Ag_List AG_MATERIAIS_LIST = {
    .from = "v_material AS m",
    .resumo = AG_MATERIAIS_RESUMO,
    .completo = AG_MATERIAIS_COMPLETO,
    .filters = AG_MATERIAIS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_MATERIAIS_FILTERS),
    .orders = AG_MATERIAIS_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_MATERIAIS_PARAMS[] = {
    AG_P("materia", AG_P_STR, false, nullptr, "chave da matéria"),
    AG_P("topico", AG_P_STR, false, nullptr,
         "chave de um item do edital (vale para tudo abaixo dele)"),
    AG_P("tipo", AG_P_STR, false, nullptr, "tipo do material (video, pdf, livro, site, ...)"),
    AG_P("estudado", AG_P_SIMNAO, false, nullptr, "só os estudados (sim) ou os por estudar (nao)"),
    AG_P("busca", AG_P_STR, false, nullptr, "texto no título ou na descrição"),
};

// ---- notas --------------------------------------------------------------------------------------

#define AG_NOTAS_FROM "v_nota AS n LEFT JOIN v_nota_leitura AS nl ON nl.nota = n.chave"
#define AG_NOTAS_RESUMO                                                                        \
    "json_object('chave', n.chave, 'tipo', n.tipo, 'titulo', n.titulo, 'materia', n.materia, " \
    "'topicos', n.itens, 'versao', n.versao, 'caracteres', n.caracteres, "                     \
    "'revisoes', n.revisoes, 'ultima_revisao', n.ultima_revisao, "                             \
    "'versao_revisada', n.versao_revisada, 'favorita_em', n.favoritada_em, "                   \
    "'aberta_em', nl.ultima)"
#define AG_NOTAS_COMPLETO                                                                        \
    "json_object('chave', n.chave, 'tipo', n.tipo, 'titulo', n.titulo, 'materia', n.materia, "   \
    "'materia_nome', n.materia_nome, 'principal', n.principal, 'topicos', n.itens, "             \
    "'versao', n.versao, 'caracteres', n.caracteres, 'imagens', n.imagens, "                     \
    "'revisoes', n.revisoes, 'primeira_revisao', n.primeira_revisao, "                           \
    "'ultima_revisao', n.ultima_revisao, 'versao_revisada', n.versao_revisada, "                 \
    "'favorita_em', n.favoritada_em, 'aberta_em', nl.ultima, 'primeira_abertura', nl.primeira, " \
    "'autor', n.autor, 'criado_em', n.criado_em, 'alterado_em', n.alterado_em)"
static const Ag_Filter AG_NOTAS_FILTERS[] = {
    {"materia", "n.materia = ?1"},
    {"topico", "EXISTS (SELECT 1 FROM v_nota_item AS ni WHERE ni.nota = n.chave AND " AG_SUBTREE(
                   "ni.item") ")"},
    {"revisada", "(coalesce(n.versao_revisada, 0) = n.versao) = ?1"},
    {"favorita", "n.favoritada_em IS NOT NULL"},
    {"mudou-desde-revisao", "n.versao_revisada IS NOT NULL AND n.versao_revisada < n.versao"},
    {"busca", AG_BUSCA("n.titulo")},
};
static const Ag_Order AG_NOTAS_ORDERS[] = {{"chave", "n.chave", false}};
static const Ag_List AG_NOTAS_LIST = {
    .from = AG_NOTAS_FROM,
    .resumo = AG_NOTAS_RESUMO,
    .completo = AG_NOTAS_COMPLETO,
    .filters = AG_NOTAS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_NOTAS_FILTERS),
    .orders = AG_NOTAS_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_NOTAS_PARAMS[] = {
    AG_P("materia", AG_P_STR, false, nullptr, "chave da matéria"),
    AG_P("topico", AG_P_STR, false, nullptr,
         "chave de um item do edital (vale para tudo abaixo dele)"),
    AG_P("revisada", AG_P_SIMNAO, false, nullptr,
         "a versão atual já foi revisada (sim) ou não (nao)"),
    AG_P("favorita", AG_P_FLAG, false, nullptr, "só as favoritas"),
    AG_P("mudou-desde-revisao", AG_P_FLAG, false, nullptr,
         "revisadas numa versão anterior à atual"),
    AG_P("busca", AG_P_STR, false, nullptr, "texto no título"),
};

// ---- questoes -----------------------------------------------------------------------------------

// --busca: o texto da questão (os textos, as chaves, a banca, o ano...), das alternativas, dos
// tópicos e das imagens, lido das tabelas, sem montar o JSON de cada questão; os campos de valor
// fixo (formato, gabarito, dificuldade, origem, estado) e os nomes dos campos não contam. Duas
// formas da mesma condição: a página confere questão a questão, na ordem da chave, e para nas da
// página; o total parte da lista das que casam (uma passada pelos textos) e só lê essas em
// v_questao.
#define AG_QUESTOES_TEXTO(b)                                                                                                                                                                     \
    AG_BUSCA(b ".chave")                                                                                                                                                                         \
    " OR " AG_BUSCA(b ".enunciado") " OR " AG_BUSCA(b ".explicacao") " OR " AG_BUSCA(                                                                                                            \
        b                                                                                                                                                                                        \
        ".texto_base") " OR " AG_BUSCA(b                                                                                                                                                         \
                                       ".banca") " OR " AG_BUSCA(b                                                                                                                               \
                                                                 ".ano") " OR " AG_BUSCA(b                                                                                                       \
                                                                                         ".orga"                                                                                                 \
                                                                                         "o") " O"                                                                                               \
                                                                                              "R"                                                                                                \
                                                                                              " " AG_BUSCA(b ".cargo") " OR " AG_BUSCA(b ".prova") " OR " AG_BUSCA(b ".numero") " OR " AG_BUSCA( \
                                                                                                  b                                                                                              \
                                                                                                  ".fonte") " OR " AG_BUSCA(b                                                                    \
                                                                                                                            ".validacao") " OR " AG_BUSCA(b                                      \
                                                                                                                                                          ".validada_em")
#define AG_QUESTOES_BUSCA                                                                  \
    "EXISTS (SELECT 1 FROM questao AS b WHERE b.chave = q.chave AND (" AG_QUESTOES_TEXTO(  \
        "b") ")) OR EXISTS (SELECT 1 FROM alternativa AS a WHERE a.questao = q.chave AND " \
             "(" AG_BUSCA("a.texto") " OR " AG_BUSCA(                                      \
                 "a.explicacao") ")) "                                                     \
                                 "OR EXISTS (SELECT 1 FROM "                               \
                                 "questao_item AS i WHERE "                                \
                                 "i.questao = q.chave "                                    \
                                 "AND " AG_BUSCA("i.item") ") "                            \
                                                           "OR EXISTS "                    \
                                                           "(SELECT 1 "                    \
                                                           "FROM "                         \
                                                           "questao_"                      \
                                                           "imagem AS g "                  \
                                                           "WHERE "                        \
                                                           "g.questao = "                  \
                                                           "q.chave "                      \
                                                           "AND"                           \
                                                           " " AG_BUSCA("g.nome") ")"
#define AG_QUESTOES_BUSCA_LISTA                                                                    \
    "q.chave IN (SELECT b.chave FROM questao AS b WHERE " AG_QUESTOES_TEXTO(                       \
        "b") " UNION ALL "                                                                         \
             "SELECT "                                                                             \
             "a.questao FROM "                                                                     \
             "alternativa AS "                                                                     \
             "a "                                                                                  \
             "WHERE"                                                                               \
             " " AG_BUSCA("a."                                                                     \
                          "te"                                                                     \
                          "xt"                                                                     \
                          "o") " OR " AG_BUSCA("a.explicacao") " UNION ALL SELECT i.questao FROM " \
                                                               "questao_item AS i "                \
                                                               "WHERE " AG_BUSCA(                  \
                                                                   "i.item") " "                   \
                                                                             "U"                   \
                                                                             "N"                   \
                                                                             "I"                   \
                                                                             "O"                   \
                                                                             "N"                   \
                                                                             " "                   \
                                                                             "A"                   \
                                                                             "L"                   \
                                                                             "L"                   \
                                                                             " "                   \
                                                                             "S"                   \
                                                                             "E"                   \
                                                                             "L"                   \
                                                                             "E"                   \
                                                                             "C"                   \
                                                                             "T"                   \
                                                                             " "                   \
                                                                             "g"                   \
                                                                             "."                   \
                                                                             "q"                   \
                                                                             "u"                   \
                                                                             "e"                   \
                                                                             "s"                   \
                                                                             "t"                   \
                                                                             "a"                   \
                                                                             "o"                   \
                                                                             " "                   \
                                                                             "F"                   \
                                                                             "R"                   \
                                                                             "O"                   \
                                                                             "M"                   \
                                                                             " "                   \
                                                                             "q"                   \
                                                                             "u"                   \
                                                                             "e"                   \
                                                                             "s"                   \
                                                                             "t"                   \
                                                                             "a"                   \
                                                                             "o"                   \
                                                                             "_"                   \
                                                                             "i"                   \
                                                                             "m"                   \
                                                                             "a"                   \
                                                                             "g"                   \
                                                                             "e"                   \
                                                                             "m"                   \
                                                                             " "                   \
                                                                             "A"                   \
                                                                             "S"                   \
                                                                             " "                   \
                                                                             "g"                   \
                                                                             " "                   \
                                                                             "W"                   \
                                                                             "H"                   \
                                                                             "E"                   \
                                                                             "R"                   \
                                                                             "E"                   \
                                                                             " " AG_BUSCA("g"      \
                                                                                          "."      \
                                                                                          "n"      \
                                                                                          "o"      \
                                                                                          "m"      \
                                                                                          "e") ")"
#define AG_QUESTOES_RESUMO                                                                         \
    "json_object('chave', q.chave, 'formato', q.formato, 'estado', q.estado, 'origem', q.origem, " \
    "'dificuldade', q.dificuldade, 'materia', q.materia, 'assunto', q.assunto, "                   \
    "'topico', q.principal, "                                                                      \
    "'enunciado', substr(json_extract(q.json, '$.enunciado'), 1, 160), "                           \
    "'alternativas', json_extract(q.json, '$.alternativas'), 'respostas', q.tentativas, "          \
    "'primeira_certa', q.primeira_certa, 'ultima_certa', q.ultima_certa, "                         \
    "'ultima_em', q.ultima_em, 'marcada_em', q.marcada_em, 'versao', q.versao)"
#define AG_QUESTOES_COMPLETO                                                                   \
    "json_patch(" AG_QUESTOES_RESUMO                                                           \
    ", json_object('enunciado', json_extract(q.json, '$.enunciado'), "                         \
    "'banca', q.banca, 'ano', q.ano, 'orgao', q.orgao, 'fonte', q.fonte, 'numero', q.numero, " \
    "'texto_base', q.texto_base, 'autor', q.autor, 'lote', q.lote, 'criado_em', q.criado_em, " \
    "'alterado_em', q.alterado_em, 'acertos', q.acertos))"
static const Ag_Filter AG_QUESTOES_FILTERS[] = {
    {"materia", "q.materia = ?1"},
    {"topico",
     "EXISTS (SELECT 1 FROM questao_item AS qi WHERE qi.questao = q.chave AND " AG_SUBTREE(
         "qi.item") ")"},
    {"bateria",
     "EXISTS (SELECT 1 FROM bateria_questao AS bq WHERE bq.questao = q.chave AND bq.bateria = ?1)"},
    {"respondida", "(q.tentativas > 0) = ?1"},
    {"acertou", "q.primeira_certa = ?1"},
    {"dificuldade", "q.dificuldade = ?1"},
    {"marcada", "q.marcada_em IS NOT NULL"},
    {"busca", AG_QUESTOES_BUSCA},
    {"origem", "q.origem = ?1"},
};
static const Ag_Order AG_QUESTOES_ORDERS[] = {{"chave", "q.chave", false}};
static const Ag_Filter AG_QUESTOES_COUNT[] = {{"busca", AG_QUESTOES_BUSCA_LISTA}};
static const Ag_List AG_QUESTOES_LIST = {
    .from = "v_questao AS q",
    .resumo = AG_QUESTOES_RESUMO,
    .completo = AG_QUESTOES_COMPLETO,
    .filters = AG_QUESTOES_FILTERS,
    .filter_count = ARRAY_COUNT(AG_QUESTOES_FILTERS),
    .orders = AG_QUESTOES_ORDERS,
    .order_count = 1,
    // Sem filtro ou com os que não escolhem por índice, a página percorre as questões na ordem da
    // chave e para nas dela (v_questao parte das ligações principais e ordenaria todas).
    .scan = "questao AS x CROSS JOIN v_questao AS q ON q.chave = x.chave",
    .scan_key = "x.chave",
    .scan_with = "busca,respondida,acertou,dificuldade,marcada,origem",
    .count_filters = AG_QUESTOES_COUNT,
    .count_filter_count = ARRAY_COUNT(AG_QUESTOES_COUNT),
};
static const Ag_Param AG_QUESTOES_PARAMS[] = {
    AG_P("materia", AG_P_STR, false, nullptr, "chave da matéria"),
    AG_P("topico", AG_P_STR, false, nullptr,
         "chave de um item do edital (vale para tudo abaixo dele)"),
    AG_P("bateria", AG_P_STR, false, nullptr, "chave de uma bateria"),
    AG_P("respondida", AG_P_SIMNAO, false, nullptr,
         "já respondida (sim) ou nunca respondida (nao)"),
    AG_P("acertou", AG_P_SIMNAO, false, nullptr,
         "a primeira tentativa foi certa (sim) ou errada (nao)"),
    AG_P("dificuldade", AG_P_ENUM, false, "facil|media|dificil", "dificuldade estimada"),
    AG_P("marcada", AG_P_FLAG, false, nullptr, "só as marcadas pelo dono"),
    AG_P(
        "busca", AG_P_STR, false, nullptr,
        "texto da questão: enunciado, alternativas, explicações, chave, tópicos, banca, órgão, "
        "fonte, ano (não os campos de valor fixo: formato, gabarito, dificuldade, origem, estado)"),
    AG_P("origem", AG_P_ENUM, false, "gerada|real|adaptada|usuario", "origem da questão"),
};

// ---- tentativas e erros -------------------------------------------------------------------------

#define AG_TENTATIVAS_RESUMO                                                                     \
    "json_object('id', t.id, 'questao', t.questao, 'numero', t.numero, 'primeira', t.primeira, " \
    "'resposta', t.resposta, 'certa', t.certa, 'segundos', t.segundos, "                         \
    "'dificuldade_percebida', t.dificuldade_percebida, 'contexto', t.contexto, "                 \
    "'bateria', t.bateria, 'sessao', t.sessao, 'respondida_em', t.respondida_em, 'dia', t.dia, " \
    "'materia', t.materia, 'topico', t.principal)"
static const Ag_Filter AG_TENTATIVAS_FILTERS[] = {
    {"de", "t.dia >= ?1"},
    {"ate", "t.dia <= ?1"},
    {"materia", "t.materia = ?1"},
    {"topico", AG_SUBTREE("t.principal")},
    {"bateria", "t.bateria = ?1"},
    {"simulado", "t.contexto = 'simulado' AND t.sessao IN (SELECT sessao FROM v_simulado_sessao "
                 "WHERE simulado = ?1)"},
    {"certa", "t.certa = ?1"},
};
static const Ag_Order AG_TENTATIVAS_ORDERS[] = {{"id", "t.id", true}};
// Sem filtro, as respostas na ordem do id (a página para nela; NOT INDEXED: a tabela, não o índice
// das datas) e o total das contas prontas (resumo_resposta, brain/API/banco-de-dados.md, "As contas
// prontas").
#define AG_TENTATIVAS_SCAN "tentativa AS x NOT INDEXED CROSS JOIN v_tentativa AS t ON t.id = x.id"
#define AG_RESPOSTAS_TOTAL(conta)                                            \
    "SELECT coalesce(sum(" conta "), 0) FROM resumo_resposta WHERE cargo = " \
    "(SELECT cargo FROM v_escopo)"
static const Ag_List AG_TENTATIVAS_LIST = {
    .from = "v_tentativa AS t",
    .base = "t.conta",
    .resumo = AG_TENTATIVAS_RESUMO,
    .filters = AG_TENTATIVAS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_TENTATIVAS_FILTERS),
    .orders = AG_TENTATIVAS_ORDERS,
    .order_count = 1,
    .scan = AG_TENTATIVAS_SCAN,
    .scan_key = "x.id",
    .total = AG_RESPOSTAS_TOTAL("respostas"),
};
static const Ag_Param AG_TENTATIVAS_PARAMS[] = {
    AG_P("de", AG_P_DATE, false, nullptr, "a partir do dia de estudo"),
    AG_P("ate", AG_P_DATE, false, nullptr, "até o dia de estudo"),
    AG_P("materia", AG_P_STR, false, nullptr, "chave da matéria"),
    AG_P("topico", AG_P_STR, false, nullptr,
         "chave de um item do edital (vale para tudo abaixo dele)"),
    AG_P("bateria", AG_P_STR, false, nullptr, "chave de uma bateria"),
    AG_P("simulado", AG_P_STR, false, nullptr, "chave de um simulado"),
    AG_P("certa", AG_P_SIMNAO, false, nullptr, "só as certas (sim) ou só as erradas (nao)"),
};

#define AG_ERROS_FROM "v_tentativa AS t JOIN questao AS q ON q.chave = t.questao"
#define AG_ERROS_RESUMO                                                                       \
    "json_object('tentativa', t.id, 'questao', t.questao, 'numero', t.numero, "               \
    "'resposta', t.resposta, 'gabarito', q.gabarito, 'dia', t.dia, 'contexto', t.contexto, "  \
    "'bateria', t.bateria, 'sessao', t.sessao, 'materia', t.materia, 'topico', t.principal, " \
    "'rotulo', t.rotulo, 'dificuldade', q.dificuldade, "                                      \
    "'enunciado', substr((SELECT enunciado FROM questao WHERE chave = t.questao), 1, 160))"
static const Ag_Filter AG_ERROS_FILTERS[] = {
    {"simulado", "t.contexto = 'simulado' AND t.sessao IN (SELECT sessao FROM v_simulado_sessao "
                 "WHERE entregue_em IS NOT NULL AND (simulado = ?1 OR (?1 = 'ultimo' AND sessao = "
                 "(SELECT sessao FROM v_simulado_sessao WHERE entregue_em IS NOT NULL "
                 "ORDER BY entregue_em DESC, sessao DESC LIMIT 1))))"},
    {"bateria", "t.bateria = ?1"},
    {"materia", "t.materia = ?1"},
    {"desde", "t.dia >= ?1"},
};
static const Ag_List AG_ERROS_LIST = {
    .from = AG_ERROS_FROM,
    .base = "t.conta AND t.certa = 0",
    .resumo = AG_ERROS_RESUMO,
    .filters = AG_ERROS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_ERROS_FILTERS),
    .orders = AG_TENTATIVAS_ORDERS,
    .order_count = 1,
    .scan = AG_TENTATIVAS_SCAN " JOIN questao AS q ON q.chave = t.questao",
    .scan_key = "x.id",
    .total = AG_RESPOSTAS_TOTAL("respostas - certas"),
};
static const Ag_Param AG_ERROS_PARAMS[] = {
    AG_P("simulado", AG_P_STR, false, nullptr,
         "\"ultimo\" (o último entregue) ou a chave de um simulado"),
    AG_P("bateria", AG_P_STR, false, nullptr, "chave de uma bateria"),
    AG_P("materia", AG_P_STR, false, nullptr, "chave da matéria"),
    AG_P("desde", AG_P_DATE, false, nullptr, "a partir do dia de estudo"),
};

// ---- baterias e simulados -----------------------------------------------------------------------

#define AG_BATERIAS_RESUMO                                                                   \
    "json_object('chave', b.chave, 'titulo', b.titulo, 'objetivo', b.objetivo, "             \
    "'questoes', b.questoes, 'questoes_feitas', b.feitas, 'certas', b.certas, "              \
    "'segundos', b.segundos, 'primeira_em', b.primeira_em, 'terminada_em', b.terminada_em, " \
    "'data', b.bloco_data, 'bloco', b.bloco, "                                               \
    "'estado', CASE WHEN b.terminada_em IS NOT NULL THEN 'concluida' "                       \
    "WHEN b.primeira_em IS NOT NULL THEN 'em_andamento' ELSE 'pendente' END)"
static const Ag_Filter AG_BATERIAS_FILTERS[] = {
    {"data", "b.bloco_data = ?1"},
    {"estado", "CASE ?1 WHEN 'pendente' THEN b.primeira_em IS NULL "
               "WHEN 'em_andamento' THEN b.primeira_em IS NOT NULL AND b.terminada_em IS NULL "
               "WHEN 'concluida' THEN b.terminada_em IS NOT NULL END"},
};
static const Ag_Order AG_BATERIAS_ORDERS[] = {{"chave", "b.chave", false}};
static const Ag_List AG_BATERIAS_LIST = {
    .from = "v_bateria AS b",
    .resumo = AG_BATERIAS_RESUMO,
    .filters = AG_BATERIAS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_BATERIAS_FILTERS),
    .orders = AG_BATERIAS_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_BATERIAS_PARAMS[] = {
    AG_P("data", AG_P_DATE, false, nullptr, "baterias do bloco deste dia"),
    AG_P("estado", AG_P_ENUM, false, "pendente|em_andamento|concluida", "estado da bateria"),
};

#define AG_SIMULADOS_RESUMO                                                                \
    "json_object('chave', s.chave, 'titulo', s.titulo, 'prevista_em', s.prevista_em, "     \
    "'duracao_min', s.duracao_min, 'questoes', s.questoes, "                               \
    "'maximo_centesimos', s.maximo_centesimos, 'minimo_centesimos', s.minimo_centesimos, " \
    "'entregues', s.entregues, 'sessao_aberta', s.sessao_aberta, "                         \
    "'ultima_entrega', s.ultima_entrega, 'ultima_nota_centesimos', "                       \
    "(SELECT x.nota_centesimos FROM v_simulado_sessao AS x WHERE x.simulado = s.chave "    \
    "AND x.entregue_em IS NOT NULL ORDER BY x.entregue_em DESC, x.sessao DESC LIMIT 1))"
// A data prevista é opcional: sem o coalesce a chave seria nula, e o cursor de uma página que acaba
// num simulado sem data voltaria ao começo.
static const Ag_Order AG_SIMULADOS_ORDERS[] = {
    {"chave", "coalesce(s.prevista_em, '') || '|' || s.chave", false}};
static const Ag_List AG_SIMULADOS_LIST = {
    .from = "v_simulado AS s",
    .resumo = AG_SIMULADOS_RESUMO,
    .orders = AG_SIMULADOS_ORDERS,
    .order_count = 1,
};

// ---- discursivas e as respostas do dono ---------------------------------------------------------
// As notas e os pontos saem como os arquivos os escrevem (decimais: 6.5 de 10), não em centésimos.

#define AG_DISCURSIVAS_RESUMO                                                                \
    "json_object('chave', d.chave, 'tipo', d.tipo, 'titulo', d.titulo, 'estado', d.estado, " \
    "'materia', d.materia, 'topico', d.principal, 'rotulo', d.rotulo, "                      \
    "'linhas_min', d.linhas_min, 'linhas_max', d.linhas_max, 'tempo_min', d.tempo_min, "     \
    "'criterios', d.criterios, 'respostas', d.respostas, 'pendentes', d.pendentes, "         \
    "'marcada_em', d.marcada_em, 'versao', d.versao)"
static const Ag_Filter AG_DISCURSIVAS_FILTERS[] = {
    {"tipo", "d.tipo = ?1"},
    {"materia", "d.materia = ?1"},
    {"topico",
     "EXISTS (SELECT 1 FROM discursiva_item AS di WHERE di.discursiva = d.chave AND " AG_SUBTREE(
         "di.item") ")"},
    {"estado", "d.estado = ?1"},
    {"pendentes", "d.pendentes > 0"},
    {"busca", AG_BUSCA("d.titulo || ' ' || coalesce(d.tema, '')")},
};
static const Ag_Order AG_DISCURSIVAS_ORDERS[] = {{"chave", "d.chave", false}};
static const Ag_List AG_DISCURSIVAS_LIST = {
    .from = "v_discursiva AS d",
    .resumo = AG_DISCURSIVAS_RESUMO,
    .filters = AG_DISCURSIVAS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_DISCURSIVAS_FILTERS),
    .orders = AG_DISCURSIVAS_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_DISCURSIVAS_PARAMS[] = {
    AG_P("tipo", AG_P_ENUM, false, "curta|discursiva|redacao|peca", "o tipo da discursiva"),
    AG_P("materia", AG_P_STR, false, nullptr, "chave da matéria"),
    AG_P("topico", AG_P_STR, false, nullptr,
         "chave de um item do edital (vale para tudo abaixo dele)"),
    AG_P("estado", AG_P_ENUM, false, "candidata|validada|suspensa|anulada", "estado da questão"),
    AG_P("pendentes", AG_P_FLAG, false, nullptr,
         "só as que têm resposta do dono esperando a correção"),
    AG_P("busca", AG_P_STR, false, nullptr, "texto do título ou do tema"),
};

// A grade de critérios de `x` (a discursiva).
#define AG_DISCURSIVA_CRITERIOS                                                              \
    "json((SELECT json_group_array(json_object('nome', c.nome, 'pontos', c.pontos / 100.0, " \
    "'descricao', c.descricao) ORDER BY c.ordem) FROM discursiva_criterio AS c "             \
    "WHERE c.discursiva = x.chave))"
#define AG_DISCURSIVA_DETAIL                                                                       \
    "SELECT json_object('chave', x.chave, 'tipo', x.tipo, 'titulo', x.titulo, 'tema', x.tema, "    \
    "'enunciado', x.enunciado, 'texto_base', x.texto_base, "                                       \
    "'respostas_aceitas', json(x.respostas), 'padrao', x.padrao, "                                 \
    "'linhas_min', x.linhas_min, 'linhas_max', x.linhas_max, 'tempo_min', x.tempo_min, "           \
    "'criterios', " AG_DISCURSIVA_CRITERIOS ", "                                                   \
    "'dificuldade', x.dificuldade, 'origem', x.origem, 'banca', x.banca, 'ano', x.ano, "           \
    "'orgao', x.orgao, 'cargo', x.cargo, 'prova', x.prova, 'numero', x.numero, 'fonte', x.fonte, " \
    "'estado', x.estado, 'validacao', x.validacao, 'validada_em', x.validada_em, "                 \
    "'versao', x.versao, 'autor', x.autor, 'lote', x.lote, 'criado_em', x.criado_em, "             \
    "'alterado_em', x.alterado_em, 'materia', d.materia, 'topico', d.principal, "                  \
    "'rotulo', d.rotulo, "                                                                         \
    "'itens', json((SELECT json_group_array(i.item ORDER BY i.ordem) FROM discursiva_item AS i "   \
    "WHERE i.discursiva = x.chave)), "                                                             \
    "'respostas', json((SELECT json_group_array(json_object('id', r.id, 'numero', r.numero, "      \
    "'versao', r.versao, 'enviada_em', r.enviada_em, 'caracteres', r.caracteres, "                 \
    "'linhas', r.linhas, 'estado', r.estado, 'veredito', r.veredito, 'nota', r.nota / 100.0, "     \
    "'nota_max', r.nota_max / 100.0) ORDER BY r.numero) FROM v_discursiva_resposta AS r "          \
    "WHERE r.discursiva = x.chave))) "                                                             \
    "FROM v_discursiva AS d JOIN discursiva AS x ON x.chave = d.chave WHERE d.chave = ?1"

#define AG_RESPOSTAS_RESUMO                                                                    \
    "json_object('id', r.id, 'discursiva', r.discursiva, 'tipo', r.tipo, 'titulo', r.titulo, " \
    "'numero', r.numero, 'versao', r.versao, 'enviada_em', r.enviada_em, "                     \
    "'segundos', r.segundos, 'caracteres', r.caracteres, 'linhas', r.linhas, "                 \
    "'conferida', r.conferida, 'ajustada_em', r.ajustada_em, "                                 \
    "'dificuldade_percebida', r.percebida, 'estado', r.estado, "                               \
    "'veredito', r.veredito, "                                                                 \
    "'nota', r.nota / 100.0, 'nota_max', r.nota_max / 100.0, 'apontamentos', r.apontamentos, " \
    "'corrigida_em', r.corrigida_em, "                                                         \
    "'sessao', (SELECT x.sessao FROM discursiva_resposta AS x WHERE x.id = r.id))"
static const Ag_Filter AG_RESPOSTAS_FILTERS[] = {
    {"pendentes", "r.estado = 'pendente'"},
    {"discursiva", "r.discursiva = ?1"},
    {"tipo", "r.tipo = ?1"},
};
static const Ag_Order AG_RESPOSTAS_ORDERS[] = {{"id", "r.id", true}};
static const Ag_List AG_RESPOSTAS_LIST = {
    .from = "v_discursiva_resposta AS r",
    .resumo = AG_RESPOSTAS_RESUMO,
    .filters = AG_RESPOSTAS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_RESPOSTAS_FILTERS),
    .orders = AG_RESPOSTAS_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_RESPOSTAS_PARAMS[] = {
    AG_P("pendentes", AG_P_FLAG, false, nullptr,
         "só as que esperam a correção do agente (a curta nunca espera: o app confere e o dono "
         "marca)"),
    AG_P("discursiva", AG_P_STR, false, nullptr, "chave de uma discursiva"),
    AG_P("tipo", AG_P_ENUM, false, "curta|discursiva|redacao|peca", "o tipo da discursiva"),
};

// A folha como o dono a viu: cada linha (o recorte em bytes do texto entre o começo dela e o da
// seguinte), sem a quebra nem o espaço do fim.
#define AG_RESPOSTA_FOLHA                                                                      \
    "json((SELECT json_group_array(json_object('linha', l.n, 'texto', "                        \
    "rtrim(CAST(substr(CAST(r.texto AS BLOB), l.ini + 1, coalesce(l.fim, "                     \
    "length(CAST(r.texto AS BLOB))) - l.ini) AS TEXT), char(10, 32))) ORDER BY l.n) "          \
    "FROM (SELECT e.key + 1 AS n, e.value AS ini, lead(e.value) OVER (ORDER BY e.key) AS fim " \
    "FROM json_each(r.linhas) AS e) AS l))"
#define AG_RESPOSTA_CORRECAO                                                                       \
    "json(CASE WHEN c.resposta IS NOT NULL THEN json_object('veredito', c.veredito, "              \
    "'nota', c.nota / 100.0, 'nota_max', c.nota_max / 100.0, 'resumo', c.resumo, "                 \
    "'autor', c.autor, 'corrigida_em', c.corrigida_em, "                                           \
    "'criterios', json((SELECT json_group_array(json_object('nome', k.nome, "                      \
    "'nota', k.nota / 100.0, 'max', k.nota_max / 100.0, 'comentario', k.comentario) "              \
    "ORDER BY k.ordem) FROM discursiva_correcao_criterio AS k WHERE k.resposta = r.id)), "         \
    "'apontamentos', json((SELECT json_group_array(json_object('numero', a.numero, "               \
    "'tipo', a.tipo, 'trecho', a.trecho, 'linha', (SELECT count(*) FROM json_each(r.linhas) AS l " \
    "WHERE l.value <= a.inicio), 'categoria', a.categoria, 'titulo', a.titulo, "                   \
    "'comentario', a.comentario, 'sugestao', a.sugestao) ORDER BY a.numero) "                      \
    "FROM discursiva_apontamento AS a WHERE a.resposta = r.id)), "                                 \
    "'documento', c.documento) END)"
#define AG_RESPOSTA_DETAIL                                                                        \
    "SELECT json_object('id', r.id, 'discursiva', r.discursiva, 'tipo', x.tipo, "                 \
    "'titulo', x.titulo, 'numero', r.numero, 'versao', r.versao, 'versao_atual', x.versao, "      \
    "'enviada_em', r.enviada_em, 'segundos', r.segundos, 'caracteres', v.caracteres, "            \
    "'conferida', r.conferida, 'ajustada_em', r.ajustada_em, "                                    \
    "'dificuldade_percebida', r.percebida, 'estado', v.estado, 'sessao', r.sessao, "              \
    "'questao', json_object('tema', x.tema, 'enunciado', x.enunciado, "                           \
    "'texto_base', x.texto_base, 'padrao', x.padrao, 'respostas_aceitas', json(x.respostas), "    \
    "'linhas_min', x.linhas_min, 'linhas_max', x.linhas_max, "                                    \
    "'criterios', " AG_DISCURSIVA_CRITERIOS "), "                                                 \
    "'texto', r.texto, 'formatacao', json(r.formatacao), 'folha', " AG_RESPOSTA_FOLHA ", "        \
    "'anteriores', json((SELECT json_group_array(p.id ORDER BY p.numero) "                        \
    "FROM discursiva_resposta AS p WHERE p.discursiva = r.discursiva AND p.numero < r.numero)), " \
    "'correcao', " AG_RESPOSTA_CORRECAO ") "                                                      \
    "FROM discursiva_resposta AS r JOIN v_discursiva_resposta AS v ON v.id = r.id "               \
    "JOIN discursiva AS x ON x.chave = r.discursiva "                                             \
    "LEFT JOIN discursiva_correcao AS c ON c.resposta = r.id "                                    \
    "WHERE r.id = CAST(?1 AS INTEGER) AND ?1 GLOB '[0-9]*' AND NOT ?1 GLOB '*[^0-9]*'"

// ---- cronograma e observações -------------------------------------------------------------------

#define AG_CRONOGRAMA_RESUMO                                                               \
    "json_object('data', d.data, 'dia_semana', d.dia_semana, 'titulo', d.titulo, "         \
    "'plano', d.plano, 'blocos', d.blocos, 'blocos_feitos', d.blocos_feitos, "             \
    "'minutos_previstos', d.minutos_previstos, 'tarefas', d.tarefas, "                     \
    "'tarefas_feitas', d.tarefas_feitas, 'questoes_previstas', d.questoes_previstas, "     \
    "'questoes_feitas', d.questoes_feitas, "                                               \
    "'tempo_estudado_segundos', coalesce(te.segundos, 0), "                                \
    "'lista', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('bloco', " \
    "b.bloco, "                                                                            \
    "'tipo', b.tipo, 'titulo', b.titulo, 'materia', b.materia, 'minutos', b.minutos, "     \
    "'adicional', b.adicional, 'situacao', b.situacao, 'tarefas', b.tarefas, "             \
    "'tarefas_feitas', b.tarefas_feitas, 'concluido_em', b.concluido_em) AS j "            \
    "FROM v_bloco AS b WHERE b.data = d.data ORDER BY b.ordem) AS x)))"
static const Ag_Filter AG_CRONOGRAMA_FILTERS[] = {
    {"de", "d.data >= ?1"},
    {"ate", "d.data <= ?1"},
};
static const Ag_Order AG_CRONOGRAMA_ORDERS[] = {{"data", "d.data", false}};
// O tempo de estudo de cada dia (v_tempo_estudo, o mesmo do `dia`), somado numa leitura só de todos
// os registros de estudo, e não um por dia da página.
static const Ag_List AG_CRONOGRAMA_LIST = {
    .from = "v_dia AS d LEFT JOIN (SELECT dia, sum(segundos) AS segundos FROM v_tempo_estudo "
            "GROUP BY dia) AS te ON te.dia = d.data",
    .resumo = AG_CRONOGRAMA_RESUMO,
    .filters = AG_CRONOGRAMA_FILTERS,
    .filter_count = ARRAY_COUNT(AG_CRONOGRAMA_FILTERS),
    .orders = AG_CRONOGRAMA_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_CRONOGRAMA_PARAMS[] = {
    AG_P("de", AG_P_DATE, false, nullptr, "a partir desta data"),
    AG_P("ate", AG_P_DATE, false, nullptr, "até esta data"),
};

#define AG_OBSERVACOES_RESUMO                                                                      \
    "json_object('id', o.id, 'chave', o.chave, 'tipo', o.tipo, 'data', o.data, 'texto', o.texto, " \
    "'base', o.base, 'acao', o.acao, 'dia', o.dia, 'autor', o.autor, 'lote', o.lote, "             \
    "'escrito_em', o.escrito_em, 'importado_em', o.importado_em, 'titulo', o.titulo)"
static const Ag_Filter AG_OBSERVACOES_FILTERS[] = {{"tipo", "o.tipo = ?1"}};
static const Ag_Order AG_OBSERVACOES_ORDERS[] = {{"id", "o.id", true}};
static const Ag_List AG_OBSERVACOES_LIST = {
    .from = "v_observacao AS o",
    .resumo = AG_OBSERVACOES_RESUMO,
    .filters = AG_OBSERVACOES_FILTERS,
    .filter_count = 1,
    .orders = AG_OBSERVACOES_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_OBSERVACOES_PARAMS[] = {
    AG_P("tipo", AG_P_STR, false, nullptr, "tipo da observação (atencao, recomendacao, ...)"),
};

// ---- mudanças -----------------------------------------------------------------------------------

#define AG_MUDANCAS_RESUMO                                                               \
    "json_object('id', m.id, 'instante', m.instante, 'ator', m.ator, 'cargo', m.cargo, " \
    "'dominio', m.dominio, 'chave', m.chave, 'acao', m.acao, 'detalhe', json(m.detalhe))"
static const Ag_Filter AG_MUDANCAS_FILTERS[] = {
    {"desde", "m.id > ?1"},
    {"dominio", "m.dominio = ?1"},
    {"ator", "m.ator = ?1"},
};
static const Ag_Order AG_MUDANCAS_ORDERS[] = {{"id", "m.id", true}};
static const Ag_List AG_MUDANCAS_LIST = {
    .from = "v_mudanca AS m",
    .base = "m.cargo IS NULL OR m.cargo = (SELECT cargo FROM v_escopo)",
    .resumo = AG_MUDANCAS_RESUMO,
    .filters = AG_MUDANCAS_FILTERS,
    .filter_count = ARRAY_COUNT(AG_MUDANCAS_FILTERS),
    .orders = AG_MUDANCAS_ORDERS,
    .order_count = 1,
    // Só com --desde, o total é o do diário inteiro depois dele (de todos os editais; a lista traz
    // as do edital em uso e as gerais): os ids são seguidos (o diário só recebe linhas, numeradas
    // pelo SQLite) e a conta não percorre o diário. Com --dominio ou --ator, a contagem.
    .total = "SELECT max(0, coalesce((SELECT max(id) FROM mudanca), 0) - max(?1, 0))",
    .total_with = "desde",
};

// ---- pedidos ------------------------------------------------------------------------------------

#define AG_PEDIDOS_RESUMO                                                           \
    "json_object('id', p.id, 'tipo', p.tipo, 'estado', p.estado, 'nome_original', " \
    "p.nome_original, "                                                             \
    "'mensagem', p.mensagem, 'cargo', p.cargo, 'criado_em', p.criado_em, "          \
    "'atualizado_em', p.atualizado_em)"
static const Ag_Filter AG_PEDIDOS_FILTERS[] = {{"estado", "p.estado = ?1"}};
static const Ag_Order AG_PEDIDOS_ORDERS[] = {{"id", "p.id", true}};
static const Ag_List AG_PEDIDOS_LIST = {
    .from = "v_pedido AS p",
    .resumo = AG_PEDIDOS_RESUMO,
    .filters = AG_PEDIDOS_FILTERS,
    .filter_count = 1,
    .orders = AG_PEDIDOS_ORDERS,
    .order_count = 1,
};
static const Ag_Param AG_PEDIDOS_PARAMS[] = {
    AG_P("estado", AG_P_ENUM, false, "recebido|em_andamento|concluido|erro|cancelado",
         "estado do pedido"),
};

// ---- detalhes de um registro --------------------------------------------------------------------

#define AG_MATERIAL_DETAIL \
    "SELECT " AG_MATERIAIS_COMPLETO " FROM v_material AS m WHERE m.chave = ?1"

#define AG_BATERIA_DETAIL                                                                      \
    "SELECT json_patch(" AG_BATERIAS_RESUMO ", json_object('questao_lista', "                  \
    "json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('ordem', bq.ordem, "    \
    "'questao', bq.questao, 'respondida', EXISTS (SELECT 1 FROM tentativa AS t "               \
    "WHERE t.questao = bq.questao AND t.bateria = b.chave), 'certa', (SELECT t.certa FROM "    \
    "tentativa AS t WHERE t.questao = bq.questao AND t.bateria = b.chave "                     \
    "ORDER BY t.id LIMIT 1)) AS j FROM bateria_questao AS bq WHERE bq.bateria = b.chave "      \
    "ORDER BY bq.ordem) AS x)), 'discursivas', "                                               \
    "json((SELECT json_group_array(json_object('ordem', d.ordem, 'discursiva', d.discursiva, " \
    "'tipo', d.tipo, 'valor', d.valor, 'estado', d.estado, 'veredito', d.veredito, "           \
    "'nota', d.nota / 100.0, 'nota_max', d.nota_max / 100.0, 'feita_em', d.feito_em) "         \
    "ORDER BY d.ordem) FROM v_bateria_discursiva AS d WHERE d.bateria = b.chave)))) "          \
    "FROM v_bateria AS b WHERE b.chave = ?1"

#define AG_QUESTAO_DETAIL                                                                          \
    "SELECT json_object('questao', json(q.json), 'estado', q.estado, 'origem', q.origem, "         \
    "'versao', q.versao, 'topico', q.principal, 'materia', q.materia, "                            \
    "'respostas', q.tentativas, 'acertos', q.acertos, 'primeira_certa', q.primeira_certa, "        \
    "'ultima_certa', q.ultima_certa, 'marcada_em', q.marcada_em, 'validacao', q.validacao, "       \
    "'tentativas', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('id', t.id, " \
    "'numero', t.numero, 'resposta', t.resposta, 'certa', t.certa, 'segundos', t.segundos, "       \
    "'dificuldade_percebida', t.dificuldade_percebida, 'contexto', t.contexto, "                   \
    "'bateria', t.bateria, 'sessao', t.sessao, 'respondida_em', t.respondida_em) AS j "            \
    "FROM v_tentativa AS t WHERE t.questao = q.chave ORDER BY t.numero) AS x)), "                  \
    "'versoes', json((SELECT json_group_array(json(x.j)) FROM (SELECT json_object('versao', "      \
    "v.versao, "                                                                                   \
    "'motivo', v.motivo, 'autor', v.autor, 'alterado_em', v.alterado_em) AS j "                    \
    "FROM questao_versao AS v WHERE v.questao = q.chave ORDER BY v.versao) AS x))) "               \
    "FROM v_questao AS q WHERE q.chave = ?1"

// ---- as funções (nas outras partes da unidade) -------------------------------------------------

static int ag_op_estado(Ag_Ctx *ctx);
static int ag_op_resumo(Ag_Ctx *ctx);
static int ag_op_editais(Ag_Ctx *ctx);
static int ag_op_personalizacao(Ag_Ctx *ctx);
static int ag_op_personalizacao_remover(Ag_Ctx *ctx);
static int ag_op_personalizacao_voltar(Ag_Ctx *ctx);
static int ag_op_edital(Ag_Ctx *ctx);
static int ag_op_topico(Ag_Ctx *ctx);
static int ag_op_topico_marcar(Ag_Ctx *ctx);
static int ag_op_topico_desmarcar(Ag_Ctx *ctx);
static int ag_op_dia(Ag_Ctx *ctx);
static int ag_op_nota(Ag_Ctx *ctx);
static int ag_op_simulado(Ag_Ctx *ctx);
static int ag_op_desempenho(Ag_Ctx *ctx);
static int ag_op_evolucao(Ag_Ctx *ctx);
static int ag_op_sql(Ag_Ctx *ctx);
static int ag_op_pedido(Ag_Ctx *ctx);
static int ag_op_importar(Ag_Ctx *ctx);
static int ag_op_validar(Ag_Ctx *ctx);
static int ag_op_edital_ativar(Ag_Ctx *ctx);
static int ag_op_dia_definir(Ag_Ctx *ctx);
static int ag_op_dia_antecipar(Ag_Ctx *ctx);
static int ag_op_bloco_mover(Ag_Ctx *ctx);
static int ag_op_cronograma_deslocar(Ag_Ctx *ctx);
static int ag_op_cronograma_realocar(Ag_Ctx *ctx);
static int ag_op_bloco_concluir(Ag_Ctx *ctx);
static int ag_op_bloco_reabrir(Ag_Ctx *ctx);
static int ag_op_bloco_remover(Ag_Ctx *ctx);
static int ag_op_objetivo_concluir(Ag_Ctx *ctx);
static int ag_op_pedido_assumir(Ag_Ctx *ctx);
static int ag_op_pedido_concluir(Ag_Ctx *ctx);
static int ag_op_pedido_falhar(Ag_Ctx *ctx);
static int ag_op_atualizar(Ag_Ctx *ctx);
static int ag_op_avisar(Ag_Ctx *ctx);
static int ag_op_mostrar(Ag_Ctx *ctx);
static int ag_op_operacoes(Ag_Ctx *ctx);
static int ag_op_ajuda(Ag_Ctx *ctx);
static int ag_op_esquema(Ag_Ctx *ctx);
static int ag_op_verificar(Ag_Ctx *ctx);
static int ag_op_conferir(Ag_Ctx *ctx);
static int ag_op_copia(Ag_Ctx *ctx);

static int ag_run_list_op(Ag_Ctx *ctx) { return ag_run_list(ctx); }

// ---- a tabela -----------------------------------------------------------------------------------

#define AG_NO_PARAMS     .params = nullptr, .param_count = 0
#define AG_PARAMS(array) .params = (array), .param_count = ARRAY_COUNT(array)

static const Ag_Param AG_P_MATERIAL_PDF[] = {
    AG_P("tema", AG_P_ENUM, false, "claro|escuro",
         "só esta versão (a outra, de antes, sai); padrão: as duas, e o app abre a do tema dele"),
};
static const Ag_Param AG_P_ESQUEMA[] = {
    AG_P("visoes", AG_P_FLAG, false, nullptr, "as visões SQL com as colunas (para a operação sql)"),
};
static const Ag_Param AG_P_EDITAL[] = {
    AG_P("materia", AG_P_STR, false, nullptr, "só esta matéria (chave)"),
    AG_P("ate-nivel", AG_P_INT, false, nullptr, "até este nível (1 = matérias, 2 = assuntos, ...)"),
    AG_P("com", AG_P_STR, false, nullptr,
         "números por nó, separados por vírgula: estudo,questoes,notas,materiais"),
};
static const Ag_Param AG_P_DIA_DEFINIR[] = {
    AG_P("lote", AG_P_FLAG, false, nullptr, "(sem efeito: um arquivo só)"),
};
#define AG_P_AUTOR \
    AG_P("autor", AG_P_ENUM, false, "claude|codex|gemini", "quem escreve (padrão: claude)")
static const Ag_Param AG_P_DIA_ANTECIPAR[] = {
    AG_P_AUTOR,
    AG_P("data", AG_P_DATE, true, nullptr, "o dia que vem para hoje (um dia futuro com blocos)"),
};
#define AG_P_SIMULAR                           \
    AG_P("simular", AG_P_FLAG, false, nullptr, \
         "ensaia: mostra o resultado e a conferência sem gravar nada")
static const Ag_Param AG_P_DESLOCAR[] = {
    AG_P_AUTOR,
    AG_P("de", AG_P_DATE, true, nullptr,
         "o primeiro dia cujo conteúdo anda (de um dia que passou, só os blocos atrasados)"),
    AG_P("para", AG_P_DATE, true, nullptr,
         "o dia (hoje ou depois) que recebe o conteúdo de --de; os outros vêm atrás, na ordem"),
    AG_P("manter", AG_P_STR, false, nullptr,
         "o que fica onde está, separado por vírgulas: tipos de bloco, dias AAAA-MM-DD e blocos "
         "AAAA-MM-DD/chave (padrão: simulado,correcao,outro; nada: tudo anda)"),
    AG_P("nota", AG_P_STR, false, nullptr, "o porquê, na nota do plano (até 2000)"),
    AG_P_SIMULAR,
};
static const Ag_Param AG_P_REALOCAR[] = {AG_P_AUTOR, AG_P_SIMULAR};
static const Ag_Param AG_P_BLOCO[] = {
    AG_P_AUTOR,
    AG_P("data", AG_P_DATE, true, nullptr, "o dia do bloco"),
    AG_P("bloco", AG_P_STR, true, nullptr, "a chave do bloco"),
    AG_P("para", AG_P_DATE, true, nullptr, "o dia de destino"),
    AG_P("posicao", AG_P_INT, false, nullptr,
         "a posição no dia de destino (1 = primeiro; padrão: no fim)"),
};
#define AG_P_PERS_ESCOPO \
    AG_P("escopo", AG_P_ENUM, false, "edital|global", "o escopo do ajuste (padrão: edital)")
static const Ag_Param AG_P_PERS_REMOVER[] = {
    AG_P_AUTOR,
    AG_P("chave", AG_P_STR, true, nullptr, "a chave do catálogo (personalizacao)"),
    AG_P("alvo", AG_P_STR, false, nullptr, "o alvo do ajuste (a chave da matéria), se a chave tem"),
    AG_P_PERS_ESCOPO,
};
static const Ag_Param AG_P_PERS_VOLTAR[] = {AG_P_AUTOR, AG_P_PERS_ESCOPO};
static const Ag_Param AG_P_BLOCO_REMOVER[] = {
    AG_P_AUTOR,
    AG_P("data", AG_P_DATE, true, nullptr, "o dia do bloco"),
    AG_P("bloco", AG_P_STR, true, nullptr, "a chave do bloco"),
};
static const Ag_Param AG_P_TOPICO_MARCAR[] = {
    AG_P("volta", AG_P_INT, false, nullptr,
         "a volta: cada estudo inteiro do tópico (padrão: a em andamento, ou a 1ª)"),
    AG_P("parte", AG_P_INT, false, nullptr,
         "a parte estudada, com --de (sem as duas, a volta inteira)"),
    AG_P("de", AG_P_INT, false, nullptr, "o total de partes da volta (2 a 20)"),
    AG_P("em", AG_P_DATE, false, nullptr, "o dia de estudo (padrão: hoje)"),
};
static const Ag_Param AG_P_TOPICO_DESMARCAR[] = {
    AG_P("volta", AG_P_INT, false, nullptr, "só esta volta (sem ela, todas)"),
    AG_P("parte", AG_P_INT, false, nullptr,
         "só esta parte (da volta dita, ou da mais recente que a tem)"),
};
static const Ag_Param AG_P_BLOCO_CONCLUIR[] = {
    AG_P("data", AG_P_DATE, true, nullptr, "o dia do bloco"),
    AG_P("bloco", AG_P_STR, true, nullptr, "a chave do bloco (um bloco sem itens)"),
    AG_P("nota", AG_P_STR, false, nullptr, "por que conclui (até 300; o dono vê no selo)"),
};
static const Ag_Param AG_P_BLOCO_REABRIR[] = {
    AG_P("data", AG_P_DATE, true, nullptr, "o dia do bloco"),
    AG_P("bloco", AG_P_STR, true, nullptr, "a chave do bloco (um bloco sem itens)"),
};
static const Ag_Param AG_P_OBJETIVO[] = {
    AG_P_AUTOR,
    AG_P("data", AG_P_DATE, true, nullptr, "o dia do bloco"),
    AG_P("bloco", AG_P_STR, true, nullptr, "a chave do bloco"),
    AG_P("tarefa", AG_P_STR, true, nullptr, "a chave do objetivo"),
    AG_P("nota", AG_P_STR, false, nullptr,
         "o aviso ao dono sob o objetivo: o que você fez, em poucas linhas (até 1000, markdown)"),
};
static const Ag_Param AG_P_DESEMPENHO[] = {
    AG_P("por", AG_P_ENUM, true, "materia|topico|semana|dificuldade", "como agrupar"),
    AG_P("de", AG_P_DATE, false, nullptr, "a partir do dia de estudo"),
    AG_P("ate", AG_P_DATE, false, nullptr, "até o dia de estudo"),
    AG_P("materia", AG_P_STR, false, nullptr, "só esta matéria (chave)"),
};
static const Ag_Param AG_P_EVOLUCAO[] = {
    AG_P("secao", AG_P_ENUM, false,
         "etapas|plano_etapas|consistencia|sequencia|acerto|atividade|simulados|progresso",
         "só esta seção"),
};
static const Ag_Param AG_P_MUDANCAS[] = {
    AG_P("desde", AG_P_INT, true, nullptr, "o último id já visto (0: desde o começo)"),
    AG_P("dominio", AG_P_ENUM, false,
         "edital|cronograma|material|nota|questao|bateria|simulado|observacao|configuracao|pedido",
         "só este domínio"),
    AG_P("ator", AG_P_ENUM, false, "dono|agente|app", "só este ator"),
};
static const Ag_Param AG_P_NOTA[] = {
    AG_P("conteudo", AG_P_FLAG, false, nullptr, "com o markdown da versão atual"),
    AG_P("versoes", AG_P_FLAG, false, nullptr, "com o histórico de versões"),
};
static const Ag_Param AG_P_COPIA[] = {
    AG_P(
        "tudo", AG_P_FLAG, false, nullptr,
        "o conjunto: o banco, o brain (a memória) e os arquivos (os PDFs dos pedidos), numa pasta"),
};
static const Ag_Param AG_P_SIMULADO[] = {
    AG_P("resultado", AG_P_FLAG, false, nullptr,
         "com o resultado da última entrega (nota, por matéria, erros)"),
};
static const Ag_Param AG_P_SQL[] = {
    AG_P("maximo", AG_P_INT, false, nullptr, "teto de linhas (padrão 200, máximo 5000)"),
};
static const Ag_Param AG_P_PEDIDO_CONCLUIR[] = {
    AG_P("edital", AG_P_STR, true, nullptr, "a chave do cargo importado"),
    AG_P("mensagem", AG_P_STR, false, nullptr, "o que o agente quer dizer ao dono"),
};
static const Ag_Param AG_P_PEDIDO_FALHAR[] = {
    AG_P("mensagem", AG_P_STR, true, nullptr, "o motivo da falha"),
};
static const Ag_Param AG_P_CONFERIR[] = {
    AG_P("pedido", AG_P_INT, false, nullptr,
         "o pedido de edital que a entrega atende (o tipo dele diz até onde vai o plano)"),
    AG_P("dia", AG_P_DATE, false, nullptr,
         "confere a preparação deste dia (cada bloco com o conteúdo do tipo dele, os materiais "
         "com duração) em vez da entrega do edital"),
};
static const Ag_Param AG_P_PEDIDO_ASSUMIR[] = {
    AG_P("mensagem", AG_P_STR, false, nullptr, "o andamento, em uma frase"),
};
static const Ag_Param AG_P_ATUALIZAR[] = {
    AG_P("dominio", AG_P_ENUM, false,
         "tudo|edital|cronograma|material|nota|questao|bateria|simulado|observacao|configuracao|"
         "pedido",
         "o domínio que o app recarrega (padrão: tudo)"),
};
static const Ag_Param AG_P_AVISAR[] = {
    AG_P("tipo", AG_P_ENUM, false, "info|sucesso|alerta", "o tom do aviso (padrão: info)"),
};
static const Ag_Param AG_P_MOSTRAR[] = {
    AG_P("dia", AG_P_DATE, false, nullptr, "cronograma: o dia que aparece (padrão: o escolhido)"),
    AG_P("item", AG_P_STR, false, nullptr, "edital: a matéria ou o tópico, aberto e à vista"),
    AG_P("nota", AG_P_STR, false, nullptr, "notas: a nota, aberta na leitura"),
    AG_P("bateria", AG_P_STR, false, nullptr, "questoes: a bateria, aberta para resolver"),
    AG_P("materia", AG_P_STR, false, nullptr, "materiais: a matéria, aberta"),
    AG_P("simulado", AG_P_STR, false, nullptr, "simulados: o simulado"),
    AG_P("etapa", AG_P_ENUM, false, "cartao|resultado|correcao",
         "simulados: o cartão na lista, o resultado ou a correção da última entrega (padrão: "
         "cartao; a prova, só o dono começa)"),
    AG_P("texto", AG_P_STR, false, nullptr, "um aviso curto junto (o mesmo do avisar)"),
    AG_P("tipo", AG_P_ENUM, false, "info|sucesso|alerta", "o tom do aviso (padrão: info)"),
};
static const Ag_Param AG_P_IMPORTAR[] = {
    AG_P("lote", AG_P_FLAG, false, nullptr, "todos os arquivos numa transação só (ou nenhum)"),
};

#define AG_NOTIF_KINDS  "sucesso|info|alerta|erro|processamento"
#define AG_NOTIF_STATES "ativa|dispensada|expirada|acionada|fechada|perdida"
#define AG_NOTIF_FIELDS                                                                            \
    AG_P("texto", AG_P_STR, false, nullptr, "até 240 caracteres em uma linha"),                    \
        AG_P("contexto", AG_P_STR, false, nullptr,                                                 \
             "até 100 caracteres; padrão: edital em estudo"),                                      \
        AG_P("sem-contexto", AG_P_FLAG, false, nullptr, "omite o contexto"),                       \
        AG_P("duracao", AG_P_STR, false, nullptr, "segundos de 0 a 3600 ou fixa"),                 \
        AG_P("progresso", AG_P_INT, false, nullptr, "-1 (sem) ou 0 a 100"),                        \
        AG_P("estimativa", AG_P_INT, false, nullptr, "segundos de 0 a 86400"),                     \
        AG_P("acao", AG_P_STR, false, nullptr, "rótulo da ação, até 32 caracteres; vazio remove"), \
        AG_P("acao-tela", AG_P_STR, false, nullptr, "destino, como no mostrar"),                   \
        AG_P("acao-alvo", AG_P_STR, false, nullptr, "alvo no edital em estudo"),                   \
        AG_P("acao-etapa", AG_P_ENUM, false, "cartao|resultado|correcao", "etapa do simulado")
static const Ag_Param AG_P_NOTIFICAR[] = {
    AG_NOTIF_FIELDS,
    AG_P("chave", AG_P_STR, false, nullptr, "chave de 1 a 64 caracteres a-z, 0-9 e hífen"),
};
static const Ag_Param AG_P_NOTIF_UPDATE[] = {
    AG_P("tipo", AG_P_ENUM, false, AG_NOTIF_KINDS, "o tipo da notificação"),
    AG_P("titulo", AG_P_STR, false, nullptr, "título de 1 a 80 caracteres"),
    AG_NOTIF_FIELDS,
};
static const Ag_Param AG_P_NOTIFICACOES[] = {
    AG_P("estado", AG_P_ENUM, false, AG_NOTIF_STATES, "filtra o estado"),
};
static const Ag_Filter AG_NOTIF_FILTERS[] = {{"estado", "n.estado = ?1"}};
static const Ag_Order AG_NOTIF_ORDERS[] = {{"id", "printf('%020lld', n.id)", false}};
static const Ag_List AG_NOTIF_LIST = {
    .from = "v_notificacao AS n",
    .resumo = "json_object('id', n.id, 'versao', n.versao, 'chave', n.chave, 'tipo', n.tipo, "
              "'titulo', n.titulo, 'texto', n.texto, 'contexto', n.contexto, 'acao_rotulo', "
              "n.acao_rotulo, "
              "'acao_tela', n.acao_tela, 'acao_alvo', n.acao_alvo, 'acao_etapa', n.acao_etapa, "
              "'duracao', n.duracao, 'progresso', n.progresso, 'estimativa', n.estimativa, "
              "'estado', n.estado, "
              "'cargo', n.cargo, 'ator', n.ator, 'criada_em', n.criada_em, 'atualizada_em', "
              "n.atualizada_em, 'encerrada_em', n.encerrada_em)",
    .filters = AG_NOTIF_FILTERS,
    .filter_count = ARRAY_COUNT(AG_NOTIF_FILTERS),
    .orders = AG_NOTIF_ORDERS,
    .order_count = ARRAY_COUNT(AG_NOTIF_ORDERS),
};
// ---- assistente de IA ---------------------------------------------------------------------------

static const Ag_Param AG_P_AGENTE_REGISTRAR[] = {
    AG_P("tipo", AG_P_ENUM, true, "claude|codex|gemini", "a CLI: Claude Code, Codex ou Gemini CLI"),
    AG_P("comando", AG_P_STR, true, nullptr, "o caminho absoluto do executável da CLI"),
    AG_P("versao", AG_P_STR, false, nullptr, "a versão da CLI (até 100 caracteres)"),
    AG_P("modelos", AG_P_STR, false, nullptr, "os modelos que a CLI aceita, separados por vírgula"),
    AG_P("esforcos", AG_P_STR, false, nullptr, "os níveis de esforço, separados por vírgula"),
    AG_P("modelo", AG_P_STR, false, nullptr, "o modelo padrão (da lista); vazio: o da CLI"),
    AG_P("esforco", AG_P_STR, false, nullptr, "o esforço padrão (da lista); vazio: o da CLI"),
    AG_P("perfil", AG_P_ENUM, false, "restrito|completo",
         "as permissões da CLI no chat; sem ele, o restrito quando a CLI o tem neste sistema"),
};
static const Ag_Param AG_P_AGENTE_PERFIL[] = {
    AG_P("perfil", AG_P_ENUM, true, "restrito|completo",
         "restrito: só o brain e o banco pela ferramenta, sem terminal; completo: a CLI roda sem "
         "pedir aprovação"),
};
static const Ag_Param AG_P_MCP[] = {
    AG_P("restrito", AG_P_FLAG, false, nullptr,
         "sem as operações só do dono (o registro do agente, rodar um pedido, a cópia) e com os "
         "arquivos lidos só da pasta do banco: o servidor do perfil restrito do assistente"),
};
static const Ag_Param AG_P_AGENTE_PADRAO[] = {
    AG_P("modelo", AG_P_STR, false, nullptr, "o modelo padrão (da lista); vazio: o da CLI"),
    AG_P("esforco", AG_P_STR, false, nullptr, "o esforço padrão (da lista); vazio: o da CLI"),
};
static const Ag_Param AG_P_ASSISTENTE_ENVIAR[] = {
    AG_P("origem", AG_P_ENUM, false, "chat|sugestao|terminal", "de onde veio o pedido"),
    AG_P("contexto", AG_P_STR, false, nullptr, "o que o dono vê no app (até 2000 caracteres)"),
};
static const Ag_Param AG_P_ASSISTENTE_RODAR[] = {
    AG_P("turno", AG_P_INT, true, nullptr, "o pedido na fila (o app lança o runner com ele)"),
};
static const Ag_Param AG_P_ASSISTENTE_HISTORICO[] = {
    AG_P("turnos", AG_P_INT, false, nullptr, "quantos pedidos, os mais novos (1 a 200; padrão 10)"),
};
static int ag_op_agente_registrar(Ag_Ctx *ctx);
static int ag_op_agente(Ag_Ctx *ctx);
static int ag_op_agente_padrao(Ag_Ctx *ctx);
static int ag_op_agente_testar(Ag_Ctx *ctx);
static int ag_op_agente_perfil(Ag_Ctx *ctx);
static int ag_op_agente_remover(Ag_Ctx *ctx);
static int ag_op_assistente_enviar(Ag_Ctx *ctx);
static int ag_op_assistente_rodar(Ag_Ctx *ctx);
static int ag_op_assistente_cancelar(Ag_Ctx *ctx);
static int ag_op_assistente_nova(Ag_Ctx *ctx);
static int ag_op_assistente_historico(Ag_Ctx *ctx);
static int ag_op_brain_preparar(Ag_Ctx *ctx);
static int ag_op_material_pdf(Ag_Ctx *ctx);

static int ag_op_notificar(Ag_Ctx *ctx);
static int ag_op_notificacao_atualizar(Ag_Ctx *ctx);
static int ag_op_notificacao_fechar(Ag_Ctx *ctx);

static const Ag_Op AG_OPS[] = {
    // Descoberta e estado
    {.name = "operacoes",
     .class = AG_LEITURA,
     .summary = "todas as operações, com os parâmetros em JSON Schema e um exemplo",
     AG_NO_PARAMS,
     .example = "mentoria-agente operacoes",
     .run = ag_op_operacoes},
    {.name = "ajuda",
     .class = AG_LEITURA,
     .summary = "o guia curto de uso, ou a ajuda de uma operação",
     AG_NO_PARAMS,
     .positional = "[operacao]",
     .positional_min = 0,
     .positional_max = 2,
     .example = "mentoria-agente ajuda questoes",
     .run = ag_op_ajuda},
    {.name = "esquema",
     .class = AG_LEITURA,
     .summary = "o modelo do domínio, o glossário e os indicadores; --visoes: as visões SQL",
     AG_PARAMS(AG_P_ESQUEMA),
     .example = "mentoria-agente esquema --visoes",
     .run = ag_op_esquema},
    {.name = "estado",
     .class = AG_LEITURA,
     .summary =
         "versões, banco, edital ativo, app aberto, revisão, pedidos pendentes e a última cópia",
     AG_NO_PARAMS,
     .example = "mentoria-agente estado",
     .run = ag_op_estado},
    {.name = "resumo",
     .class = AG_LEITURA,
     .summary =
         "o panorama do edital: prova, matérias, plano de hoje, último simulado, etapa e pedidos",
     AG_NO_PARAMS,
     .example = "mentoria-agente resumo",
     .run = ag_op_resumo},
    // Editais e estrutura
    {.name = "editais",
     .class = AG_LEITURA,
     .summary = "os cargos importados (chave, nome, banca, prova, ativo, origem, contagens)",
     AG_NO_PARAMS,
     .example = "mentoria-agente editais",
     .run = ag_op_editais},
    {.name = "personalizacao",
     .class = AG_LEITURA,
     .summary = "o catálogo da personalização: cada chave, o que ela muda, os limites e o que vale",
     AG_NO_PARAMS,
     .example = "mentoria-agente personalizacao",
     .run = ag_op_personalizacao},
    {.name = "personalizacao remover",
     .class = AG_ESCRITA,
     .summary = "tira um ajuste do agente (vale de novo a escolha do dono ou o padrão)",
     AG_PARAMS(AG_P_PERS_REMOVER),
     .example = "mentoria-agente personalizacao remover --chave meta.consistencia.segundos_cheio",
     .run = ag_op_personalizacao_remover},
    {.name = "personalizacao voltar",
     .class = AG_DESTRUTIVA,
     .summary = "tira todos os ajustes do agente no edital em estudo (ou no global)",
     AG_PARAMS(AG_P_PERS_VOLTAR),
     .example = "mentoria-agente personalizacao voltar",
     .run = ag_op_personalizacao_voltar},
    {.name = "edital ativar",
     .class = AG_ESCRITA,
     .summary = "troca o edital em estudo (o app aberto recarrega)",
     AG_NO_PARAMS,
     .positional = "cargo",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente edital ativar concordia-2026/analista-gestao-administrativa",
     .run = ag_op_edital_ativar},
    {.name = "edital",
     .class = AG_LEITURA,
     .summary = "a árvore do edital (matéria, assunto, tópico) com os números por nó sob demanda",
     AG_PARAMS(AG_P_EDITAL),
     .example = "mentoria-agente edital --ate-nivel 2 --com estudo,questoes",
     .run = ag_op_edital},
    {.name = "topicos",
     .class = AG_LEITURA,
     .summary =
         "os tópicos com estado de estudo, revisões, questões e acerto, filtrados e ordenados",
     AG_PARAMS(AG_TOPICOS_PARAMS),
     .example = "mentoria-agente topicos --ordenar acerto --estado estudado --limite 10",
     .run = ag_run_list_op,
     .list = &AG_TOPICOS_LIST},
    {.name = "topico",
     .class = AG_LEITURA,
     .summary = "tudo de um tópico: estudo, questões, notas, materiais, blocos e mudanças",
     AG_NO_PARAMS,
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente topico "
                "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/morfologia/"
                "classes-palavras",
     .run = ag_op_topico},
    {.name = "topico marcar",
     .class = AG_ESCRITA,
     .summary = "dá uma volta de um tópico como estudada, inteira ou uma parte (--parte 2 --de 5): "
                "o que o plano não deu (o bloco de estudo concluído já marca os tópicos dele)",
     AG_PARAMS(AG_P_TOPICO_MARCAR),
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente topico marcar "
                "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/morfologia/"
                "classes-palavras --parte 1 --de 3",
     .run = ag_op_topico_marcar},
    {.name = "topico desmarcar",
     .class = AG_ESCRITA,
     .summary = "tira o estudado de um tópico, ou de uma parte dele (--parte)",
     AG_PARAMS(AG_P_TOPICO_DESMARCAR),
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente topico desmarcar "
                "concordia-2026/analista-gestao-administrativa/lingua-portuguesa/morfologia/"
                "classes-palavras --parte 3",
     .run = ag_op_topico_desmarcar},
    // Cronograma
    {.name = "cronograma",
     .class = AG_LEITURA,
     .summary = "os dias do plano com os blocos em resumo",
     AG_PARAMS(AG_CRONOGRAMA_PARAMS),
     .example = "mentoria-agente cronograma --de 2026-11-23 --ate 2026-11-29",
     .run = ag_run_list_op,
     .list = &AG_CRONOGRAMA_LIST},
    {.name = "dia",
     .class = AG_LEITURA,
     .summary = "o dia inteiro: blocos, tópicos, materiais, baterias, discursivas, objetivos, "
                "andamento e tempo",
     AG_NO_PARAMS,
     .positional = "data",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente dia 2026-11-23",
     .run = ag_op_dia},
    {.name = "dia definir",
     .class = AG_ESCRITA,
     .summary = "grava um ou mais dias (arquivo no formato de cronograma; - lê do stdin)",
     AG_PARAMS(AG_P_DIA_DEFINIR),
     .positional = "arquivo|-",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente dia definir plano.json",
     .run = ag_op_dia_definir},
    {.name = "dia antecipar",
     .class = AG_ESCRITA,
     .summary = "traz os blocos de um dia futuro para o fim de hoje (sem horário); o dia fica "
                "sem plano",
     AG_PARAMS(AG_P_DIA_ANTECIPAR),
     .example = "mentoria-agente dia antecipar --data 2026-11-27",
     .run = ag_op_dia_antecipar},
    {.name = "cronograma deslocar",
     .class = AG_ESCRITA,
     .summary = "a fila do plano anda: o conteúdo de cada dia de estudo, de --de em diante, vai "
                "para os dias de estudo de --para em diante (dia perdido, folga a mais, "
                "antecipação); as folgas e o que tem data certa ficam",
     AG_PARAMS(AG_P_DESLOCAR),
     .example = "mentoria-agente cronograma deslocar --de 2026-11-24 --para 2026-11-26 --simular",
     .run = ag_op_cronograma_deslocar},
    {.name = "cronograma realocar",
     .class = AG_ESCRITA,
     .summary = "realoca blocos entre os dias pela referência AAAA-MM-DD/chave (move, retoma "
                "atrasados, junta, troca campos, remove, descarta) numa transação (arquivo; - lê "
                "do stdin)",
     AG_PARAMS(AG_P_REALOCAR),
     .positional = "arquivo|-",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente cronograma realocar realocacao.json --simular",
     .run = ag_op_cronograma_realocar},
    {.name = "bloco mover",
     .class = AG_ESCRITA,
     .summary = "move um bloco para outro dia (reimporta os dias afetados); o atrasado de um dia "
                "que passou é retomado no destino",
     AG_PARAMS(AG_P_BLOCO),
     .example =
         "mentoria-agente bloco mover --data 2026-11-24 --bloco b3 --para 2026-11-25 --posicao 1",
     .run = ag_op_bloco_mover},
    {.name = "bloco remover",
     .class = AG_DESTRUTIVA,
     .summary = "remove um bloco do dia (reimporta o dia)",
     AG_PARAMS(AG_P_BLOCO_REMOVER),
     .example = "mentoria-agente bloco remover --data 2026-11-24 --bloco b3",
     .run = ag_op_bloco_remover},
    {.name = "bloco concluir",
     .class = AG_ESCRITA,
     .summary = "conclui um bloco sem itens (o com itens conclui sozinho quando eles terminam)",
     AG_PARAMS(AG_P_BLOCO_CONCLUIR),
     .example = "mentoria-agente bloco concluir --data 2026-11-21 --bloco correcao --nota "
                "\"Corrigimos o simulado juntos no chat\"",
     .run = ag_op_bloco_concluir},
    {.name = "bloco reabrir",
     .class = AG_ESCRITA,
     .summary = "reabre um bloco sem itens que o agente concluiu",
     AG_PARAMS(AG_P_BLOCO_REABRIR),
     .example = "mentoria-agente bloco reabrir --data 2026-11-21 --bloco correcao",
     .run = ag_op_bloco_reabrir},
    {.name = "objetivo concluir",
     .class = AG_ESCRITA,
     .summary = "conclui um objetivo do bloco que só o agente conclui",
     AG_PARAMS(AG_P_OBJETIVO),
     .example = "mentoria-agente objetivo concluir --data 2026-11-23 --bloco b1 --tarefa t1 --nota "
                "\"feito\"",
     .run = ag_op_objetivo_concluir},
    // Materiais e notas
    {.name = "materiais",
     .class = AG_LEITURA,
     .summary = "os materiais de estudo, filtrados",
     AG_PARAMS(AG_MATERIAIS_PARAMS),
     .example = "mentoria-agente materiais --materia "
                "concordia-2026/analista-gestao-administrativa/lingua-portuguesa --estudado nao",
     .run = ag_run_list_op,
     .list = &AG_MATERIAIS_LIST},
    {.name = "material",
     .class = AG_LEITURA,
     .summary = "um material por inteiro",
     AG_NO_PARAMS,
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente material ce-lrf-lei",
     .run = ag_run_detail,
     .detail = AG_MATERIAL_DETAIL},
    {.name = "material pdf",
     .class = AG_ESCRITA,
     .summary = "imprime o material que você escreveu em brain/materiais/<chave>/material.html no "
                "PDF do MentorIA, nas versões clara e escura (brain/materiais/<chave>.pdf e "
                "<chave>.escuro.pdf; o link materiais/<chave>.pdf, e o app abre a do tema dele)",
     AG_PARAMS(AG_P_MATERIAL_PDF),
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente material pdf ce-recurso-administrativo",
     .run = ag_op_material_pdf,
     .own_txn = true},
    {.name = "notas",
     .class = AG_LEITURA,
     .summary =
         "as notas sem o texto (chave, título, tópicos, versão, revisões, favorita, aberta em)",
     AG_PARAMS(AG_NOTAS_PARAMS),
     .example = "mentoria-agente notas --revisada nao",
     .run = ag_run_list_op,
     .list = &AG_NOTAS_LIST},
    {.name = "nota",
     .class = AG_LEITURA,
     .summary = "uma nota; o markdown só com --conteudo",
     AG_PARAMS(AG_P_NOTA),
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente nota ce-principios-vespera --conteudo",
     .run = ag_op_nota},
    // Questões, baterias e simulados
    {.name = "questoes",
     .class = AG_LEITURA,
     .summary = "as questões em resumo (enunciado cortado em 160, alternativas, respostas, "
                "primeira e última certas)",
     AG_PARAMS(AG_QUESTOES_PARAMS),
     .example = "mentoria-agente questoes --respondida sim --acertou nao",
     .run = ag_run_list_op,
     .list = &AG_QUESTOES_LIST},
    {.name = "questao",
     .class = AG_LEITURA,
     .summary = "uma questão por inteiro, com as tentativas e as versões",
     AG_NO_PARAMS,
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente questao lp-crase-01",
     .run = ag_run_detail,
     .detail = AG_QUESTAO_DETAIL},
    {.name = "tentativas",
     .class = AG_LEITURA,
     .summary = "as tentativas de resposta (uma por linha), filtradas",
     AG_PARAMS(AG_TENTATIVAS_PARAMS),
     .example = "mentoria-agente tentativas --de 2026-11-16 --certa nao",
     .run = ag_run_list_op,
     .list = &AG_TENTATIVAS_LIST},
    {.name = "desempenho",
     .class = AG_LEITURA,
     .summary = "o acerto agregado por matéria, tópico, semana ou dificuldade",
     AG_PARAMS(AG_P_DESEMPENHO),
     .example = "mentoria-agente desempenho --por materia",
     .run = ag_op_desempenho},
    {.name = "erros",
     .class = AG_LEITURA,
     .summary = "as questões erradas, com a resposta dada, o gabarito e o tópico",
     AG_PARAMS(AG_ERROS_PARAMS),
     .example = "mentoria-agente erros --simulado ultimo",
     .run = ag_run_list_op,
     .list = &AG_ERROS_LIST},
    {.name = "baterias",
     .class = AG_LEITURA,
     .summary = "as baterias de questões e o andamento delas",
     AG_PARAMS(AG_BATERIAS_PARAMS),
     .example = "mentoria-agente baterias --estado pendente",
     .run = ag_run_list_op,
     .list = &AG_BATERIAS_LIST},
    {.name = "bateria",
     .class = AG_LEITURA,
     .summary = "uma bateria com as questões e o andamento de cada uma",
     AG_NO_PARAMS,
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente bateria bateria-lp-crase-reforco",
     .run = ag_run_detail,
     .detail = AG_BATERIA_DETAIL},
    {.name = "simulados",
     .class = AG_LEITURA,
     .summary = "os simulados com a última nota",
     AG_NO_PARAMS,
     .example = "mentoria-agente simulados",
     .run = ag_run_list_op,
     .list = &AG_SIMULADOS_LIST},
    {.name = "simulado",
     .class = AG_LEITURA,
     .summary = "um simulado; --resultado traz nota, matérias, tempo e erros",
     AG_PARAMS(AG_P_SIMULADO),
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente simulado simulado-exemplo-1 --resultado",
     .run = ag_op_simulado},
    // Discursivas
    {.name = "discursivas",
     .class = AG_LEITURA,
     .summary = "as discursivas (curta, discursiva, redação, peça) com as respostas e as "
                "pendentes de correção",
     AG_PARAMS(AG_DISCURSIVAS_PARAMS),
     .example = "mentoria-agente discursivas --pendentes",
     .run = ag_run_list_op,
     .list = &AG_DISCURSIVAS_LIST},
    {.name = "discursiva",
     .class = AG_LEITURA,
     .summary = "uma discursiva por inteiro: o enunciado, o padrão, a grade e as respostas",
     AG_NO_PARAMS,
     .positional = "chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente discursiva red-eficiencia-servicos",
     .run = ag_run_detail,
     .detail = AG_DISCURSIVA_DETAIL},
    {.name = "respostas",
     .class = AG_LEITURA,
     .summary = "as respostas do dono às discursivas e o estado da correção de cada uma",
     AG_PARAMS(AG_RESPOSTAS_PARAMS),
     .example = "mentoria-agente respostas --pendentes",
     .run = ag_run_list_op,
     .list = &AG_RESPOSTAS_LIST},
    {.name = "resposta",
     .class = AG_LEITURA,
     .summary = "uma resposta discursiva para corrigir: a questão, o texto corrido, a folha "
                "numerada e a correção",
     AG_NO_PARAMS,
     .positional = "id",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente resposta 12",
     .run = ag_run_detail,
     .detail = AG_RESPOSTA_DETAIL},
    // Evolução e observações
    {.name = "evolucao",
     .class = AG_LEITURA,
     .summary = "os números da aba Evolução, em séries",
     AG_PARAMS(AG_P_EVOLUCAO),
     .example = "mentoria-agente evolucao --secao acerto",
     .run = ag_op_evolucao},
    {.name = "observacoes",
     .class = AG_LEITURA,
     .summary = "as observações do agente na Evolução (escreve-se por importar)",
     AG_PARAMS(AG_OBSERVACOES_PARAMS),
     .example = "mentoria-agente observacoes",
     .run = ag_run_list_op,
     .list = &AG_OBSERVACOES_LIST},
    // Pedidos
    {.name = "pedidos",
     .class = AG_LEITURA,
     .summary = "a fila de pedidos do dono (análise de edital)",
     AG_PARAMS(AG_PEDIDOS_PARAMS),
     .example = "mentoria-agente pedidos --estado recebido",
     .run = ag_run_list_op,
     .list = &AG_PEDIDOS_LIST},
    {.name = "pedido",
     .class = AG_LEITURA,
     .summary = "um pedido, com o caminho absoluto do PDF e os parâmetros do popup",
     AG_NO_PARAMS,
     .positional = "id",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente pedido 3",
     .run = ag_op_pedido},
    {.name = "pedido assumir",
     .class = AG_ESCRITA,
     .summary = "passa o pedido a em_andamento",
     AG_PARAMS(AG_P_PEDIDO_ASSUMIR),
     .positional = "id",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente pedido assumir 3",
     .run = ag_op_pedido_assumir},
    {.name = "pedido concluir",
     .class = AG_ESCRITA,
     .summary = "conclui o pedido, ligando-o ao edital importado (com a conferência da entrega, "
                "para ver o que ficou faltando)",
     AG_PARAMS(AG_P_PEDIDO_CONCLUIR),
     .positional = "id",
     .positional_min = 1,
     .positional_max = 1,
     .example =
         "mentoria-agente pedido concluir 3 --edital concordia-2026/analista-gestao-administrativa",
     .run = ag_op_pedido_concluir},
    {.name = "pedido falhar",
     .class = AG_ESCRITA,
     .summary = "passa o pedido a erro, com o motivo",
     AG_PARAMS(AG_P_PEDIDO_FALHAR),
     .positional = "id",
     .positional_min = 1,
     .positional_max = 1,
     .example =
         "mentoria-agente pedido falhar 3 --mensagem \"o PDF não tem o conteúdo programático\"",
     .run = ag_op_pedido_falhar},
    {.name = "conferir",
     .class = AG_LEITURA,
     .summary =
         "mostra o que falta para a entrega do edital em estudo estar inteira (o edital com "
         "tópicos, a ficha, o cronograma sem buraco até a prova, os tópicos no plano, a etapa "
         "declarada) ou, com --dia, para a preparação de um dia; só informa",
     AG_PARAMS(AG_P_CONFERIR),
     .example = "mentoria-agente conferir --pedido 3",
     .run = ag_op_conferir},
    // Sincronização, escrita genérica e o app aberto
    {.name = "mudancas",
     .class = AG_LEITURA,
     .summary = "o diário de mudanças depois de um id (sincronização incremental)",
     AG_PARAMS(AG_P_MUDANCAS),
     .example = "mentoria-agente mudancas --desde 1520 --dominio questao",
     .run = ag_run_list_op,
     .list = &AG_MUDANCAS_LIST},
    {.name = "importar",
     .class = AG_ESCRITA,
     .summary = "importa um ou mais arquivos de qualquer formato (edital, cronograma, materiais, "
                "notas, questões, observações, conclusões)",
     AG_PARAMS(AG_P_IMPORTAR),
     .positional = "arquivo...|-",
     .positional_min = 1,
     .positional_max = AG_MAX_POS,
     .example = "mentoria-agente importar questoes.json notas.json",
     .run = ag_op_importar},
    {.name = "validar",
     .class = AG_LEITURA,
     .summary = "confere arquivos como o importar, sem gravar nada",
     AG_NO_PARAMS,
     .positional = "arquivo...|-",
     .positional_min = 1,
     .positional_max = AG_MAX_POS,
     .example = "mentoria-agente validar questoes.json",
     .run = ag_op_validar,
     .own_txn = true},
    {.name = "atualizar",
     .class = AG_ESCRITA,
     .summary = "avisa o app aberto para recarregar (uma linha no diário)",
     AG_PARAMS(AG_P_ATUALIZAR),
     .example = "mentoria-agente atualizar",
     .run = ag_op_atualizar},
    {.name = "avisar",
     .class = AG_ESCRITA,
     .summary = "mostra um aviso curto no app aberto",
     AG_PARAMS(AG_P_AVISAR),
     .positional = "texto",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente avisar \"Plano da semana pronto\" --tipo sucesso",
     .run = ag_op_avisar},
    {.name = "mostrar",
     .class = AG_ESCRITA,
     .summary = "leva o app aberto a uma tela e abre nela o que o agente quer mostrar",
     AG_PARAMS(AG_P_MOSTRAR),
     .positional = "tela",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente mostrar notas --nota lp-crase --texto \"Revise antes da bateria\"",
     .run = ag_op_mostrar},
    {.name = "notificar",
     .class = AG_ESCRITA,
     .summary = "cria ou substitui por chave uma notificação no app aberto",
     AG_PARAMS(AG_P_NOTIFICAR),
     .positional = "tipo titulo",
     .positional_min = 2,
     .positional_max = 2,
     .example = "mentoria-agente notificar sucesso \"Plano pronto\" --chave plano",
     .run = ag_op_notificar},
    {.name = "notificacao atualizar",
     .class = AG_ESCRITA,
     .summary = "atualiza uma notificação ativa por id ou chave",
     AG_PARAMS(AG_P_NOTIF_UPDATE),
     .positional = "id|chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente notificacao atualizar plano --tipo sucesso",
     .run = ag_op_notificacao_atualizar},
    {.name = "notificacao fechar",
     .class = AG_ESCRITA,
     .summary = "fecha uma notificação ativa por id ou chave",
     AG_NO_PARAMS,
     .positional = "id|chave",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente notificacao fechar plano",
     .run = ag_op_notificacao_fechar},
    {.name = "notificacoes",
     .class = AG_LEITURA,
     .summary = "lista notificações e o que o dono fez com elas",
     AG_PARAMS(AG_P_NOTIFICACOES),
     .example = "mentoria-agente notificacoes --estado ativa",
     .run = ag_run_list_op,
     .list = &AG_NOTIF_LIST},
    // O assistente de IA integrado
    {.name = "agente registrar",
     .class = AG_ESCRITA,
     .summary = "registra o agente de IA com o software (o app desbloqueia o chat)",
     AG_PARAMS(AG_P_AGENTE_REGISTRAR),
     .example = "mentoria-agente agente registrar --tipo claude --comando /usr/bin/claude "
                "--versao 2.1.325 --modelos \"opus,sonnet,haiku\" --esforcos \"low,medium,high\"",
     .run = ag_op_agente_registrar,
     .owner_only = true},
    {.name = "agente",
     .class = AG_LEITURA,
     .summary = "o agente registrado: o tipo, o executável, o perfil, o padrão, o teste e o uso",
     AG_NO_PARAMS,
     .example = "mentoria-agente agente",
     .run = ag_op_agente},
    {.name = "agente padrao",
     .class = AG_ESCRITA,
     .summary = "o modelo e o esforço padrão dos pedidos do chat",
     AG_PARAMS(AG_P_AGENTE_PADRAO),
     .example = "mentoria-agente agente padrao --modelo opus --esforco high",
     .run = ag_op_agente_padrao,
     .owner_only = true},
    {.name = "agente perfil",
     .class = AG_ESCRITA,
     .summary = "as permissões da CLI nos pedidos do chat (restrito ou completo)",
     AG_PARAMS(AG_P_AGENTE_PERFIL),
     .example = "mentoria-agente agente perfil --perfil restrito",
     .run = ag_op_agente_perfil,
     .owner_only = true},
    {.name = "agente testar",
     .class = AG_ESCRITA,
     .summary = "testa a CLI sem gastar (o Claude responde o /usage) e lê o uso das janelas",
     AG_NO_PARAMS,
     .example = "mentoria-agente agente testar",
     .run = ag_op_agente_testar,
     .owner_only = true},
    {.name = "agente remover",
     .class = AG_ESCRITA,
     .summary = "desvincula o agente (o chat do app volta a ficar bloqueado)",
     AG_NO_PARAMS,
     .example = "mentoria-agente agente remover",
     .run = ag_op_agente_remover,
     .owner_only = true},
    {.name = "assistente enviar",
     .class = AG_ESCRITA,
     .summary = "um pedido ao agente pela conversa do chat, rodado na hora (pelo terminal)",
     AG_PARAMS(AG_P_ASSISTENTE_ENVIAR),
     .positional = "pedido",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente assistente enviar \"Monte o plano de amanhã\"",
     .run = ag_op_assistente_enviar,
     .owner_only = true},
    {.name = "assistente rodar",
     .class = AG_ESCRITA,
     .summary = "roda um pedido da fila: a CLI do agente, com o que ela faz gravado no banco",
     AG_PARAMS(AG_P_ASSISTENTE_RODAR),
     .example = "mentoria-agente assistente rodar --turno 12",
     .run = ag_op_assistente_rodar,
     .owner_only = true},
    {.name = "assistente cancelar",
     .class = AG_ESCRITA,
     .summary = "para o pedido em andamento (o processo do agente e os filhos)",
     AG_NO_PARAMS,
     .example = "mentoria-agente assistente cancelar",
     .run = ag_op_assistente_cancelar},
    {.name = "assistente nova",
     .class = AG_ESCRITA,
     .summary = "começa outra conversa no edital em uso (a CLI começa uma sessão nova)",
     AG_NO_PARAMS,
     .example = "mentoria-agente assistente nova",
     .run = ag_op_assistente_nova},
    {.name = "assistente historico",
     .class = AG_LEITURA,
     .summary = "os últimos pedidos da conversa, com o que o agente fez e disse",
     AG_PARAMS(AG_P_ASSISTENTE_HISTORICO),
     .example = "mentoria-agente assistente historico --turnos 5",
     .run = ag_op_assistente_historico,
     .own_txn = true},
    {.name = "brain preparar",
     .class = AG_ESCRITA,
     .summary = "copia o brain do programa para a pasta do banco (sem tocar na memória)",
     AG_NO_PARAMS,
     .example = "mentoria-agente brain preparar",
     .run = ag_op_brain_preparar},
    // Análise livre e manutenção
    {.name = "sql",
     .class = AG_LEITURA,
     .summary = "uma consulta SELECT somente leitura sobre as visões (veja: esquema --visoes)",
     AG_PARAMS(AG_P_SQL),
     .positional = "SELECT ...",
     .positional_min = 1,
     .positional_max = 1,
     .example = "mentoria-agente sql \"SELECT materia_nome, count(*) FROM v_item GROUP BY 1\"",
     .run = ag_op_sql},
    {.name = "verificar",
     .class = AG_LEITURA,
     .summary = "confere o banco inteiro: integridade, chaves estrangeiras e órfãos",
     AG_NO_PARAMS,
     .example = "mentoria-agente verificar",
     .run = ag_op_verificar,
     .own_txn = true},
    {.name = "copia",
     .class = AG_ESCRITA,
     .summary = "faz uma cópia do banco agora (VACUUM INTO) e devolve o caminho; com --tudo, "
                "o conjunto dos dados numa pasta",
     AG_PARAMS(AG_P_COPIA),
     .example = "mentoria-agente copia --tudo",
     .run = ag_op_copia,
     .owner_only = true},
    {.name = "mcp",
     .class = AG_LEITURA,
     .summary = "servidor MCP por stdio (JSON-RPC 2.0) com as operações como ferramentas",
     AG_PARAMS(AG_P_MCP),
     .example = "mentoria-agente mcp --banco ~/.local/share/concurseiro/concurseiro.db",
     .run = ag_run_mcp,
     .own_txn = true},
};

const Ag_Op *ag_ops(u32 *count)
{
    *count = ARRAY_COUNT(AG_OPS);
    return AG_OPS;
}
