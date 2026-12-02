// Edital: sem o modo de edição das marcações (só o agente marca o estudado). Materiais: a busca
// (regras, a barra e os resultados), os tipos Vídeo, PDF e Outro e a imagem padronizada
// tipográfica. Incluído por test_app.c.

// ---- Edital: só o agente marca -----------------------------------------------------------------

// Sem o modo de edição: o cartão aberto não tem o lápis nem o "Marcar assunto", e o primeiro Esc já
// fecha a matéria.
TEST(test_edital_no_edit_mode)
{
    TestApp t;
    test_app_init(&t, 1600, 1000, 1.0f);
    t.semantics = true;
    test_open_materia(&t, 0);
    test_frame(&t);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Editar marcações") == nullptr);
    CHECK(test_semantic_find(&t, UI_ROLE_BUTTON, "Marcar assunto") == nullptr);
    CHECK(test_semantic_find(&t, UI_ROLE_CHECKBOX, "Tipologia textual") == nullptr);
    test_key_frame(&t, KEY_ESCAPE, 0);
    CHECK(!app_materia_open(t.app, 0));
    test_app_free(&t);
}

// ---- Materiais: regras da busca ----------------------------------------------------------------

// Quantas das palavras de `query` casam com o texto, como a busca decide (fora de ordem, sem caixa,
// sem acento, com um erro de 1 letra nas palavras de 5 letras ou mais).
static bool test_search_hits(const char *query, const char *title)
{
    App_SearchQuery q = app_search_parse(str8_cstr(query));
    Str8 fields[] = {str8_cstr(title)};
    const u32 weights[] = {1};
    return app_search_score(&q, fields, weights, 1) > 0;
}

TEST(test_mat_search_rules)
{
    // Caixa e acento.
    CHECK(test_search_hits("licitacao", "Nova Lei de Licitações"));
    CHECK(test_search_hits("LICITAÇÕES", "licitacoes e contratos"));
    CHECK(test_search_hits("concordancia", "Concórdia: Concordância verbal"));
    // Prefixo, e a palavra em qualquer ordem.
    CHECK(test_search_hits("contrat", "Licitações e Contratos"));
    CHECK(test_search_hits("contratos licitacoes", "Licitações e Contratos"));
    CHECK(test_search_hits("lei 14", "Lei 14.133/2021"));
    // Todas as palavras precisam casar.
    CHECK(!test_search_hits("crase verbal", "Crase: as 6 regras"));
    // Erro de 1 letra só em palavras de 5 letras ou mais: trocada, a mais, a menos, invertidas.
    CHECK(test_search_hits("licitaco", "Licitação")); // 8 letras, uma trocada ("a" por "o" no fim)
    CHECK(test_search_hits("licittação", "Licitação"));       // a mais
    CHECK(test_search_hits("licitçao", "Licitação"));         // a menos
    CHECK(test_search_hits("lictiacao", "Licitação"));        // duas vizinhas invertidas
    CHECK(test_search_hits("concoredancia", "Concordância")); // inversão no meio
    CHECK(!test_search_hits("lai", "Lei"));                   // 3 letras: sem tolerância
    CHECK(!test_search_hits("pdfs", "PDF"));                  // 4 letras: sem tolerância
    CHECK(!test_search_hits("licitacxx", "Licitação"));       // dois erros
    CHECK(!test_search_hits("", "Qualquer coisa"));           // sem palavras, sem resultado
    // A relevância: o título pesa mais que a descrição.
    App_SearchQuery q = app_search_parse(S8("crase"));
    Str8 in_title[] = {S8("Crase"), S8("outro texto")};
    Str8 in_description[] = {S8("outro texto"), S8("a crase aparece aqui")};
    const u32 weights[] = {8, 2};
    CHECK(app_search_score(&q, in_title, weights, 2) >
          app_search_score(&q, in_description, weights, 2));
    // Palavra inteira vale mais que prefixo, e prefixo mais que erro.
    Str8 whole[] = {S8("licitac")};
    Str8 prefix[] = {S8("licitacao")};
    Str8 typo[] = {S8("licitoc")};
    const u32 one[] = {1};
    App_SearchQuery word = app_search_parse(S8("licitac"));
    CHECK(app_search_score(&word, whole, one, 1) > app_search_score(&word, prefix, one, 1));
    CHECK(app_search_score(&word, prefix, one, 1) > app_search_score(&word, typo, one, 1));
    CHECK(app_search_score(&word, typo, one, 1) > 0);
    // Os trechos a realçar: o prefixo coberto (em bytes: o "ç" e o "ã" têm dois).
    App_SearchQuery full = app_search_parse(S8("licitacao"));
    App_SearchRanges ranges = app_search_ranges(&full, S8("Nova Licitação"));
    CHECK_EQ_INT(ranges.count, 1);
    CHECK_EQ_INT(ranges.range[0].begin, 5);
    CHECK_EQ_INT(ranges.range[0].end, 5 + 11); // "Licitação": 9 letras, 11 bytes
}

// O índice das palavras (app_search_index_*) dá, registro a registro, a relevância de
// app_search_score: com acento e caixa, prefixo, erro de digitação, várias palavras, textos
// repetidos (reaproveitados pelo índice), palavra repetida no mesmo campo e campo vazio. E a
// ordem por relevância (app_search_rank) é estável.
TEST(test_search_index_matches_score)
{
    Arena *arena = arena_create(0);
    static const char *const TEXTS[] = {
        "Nova Lei de Licitações",
        "licitacoes e contratos",
        "Concórdia: Concordância verbal",
        "Licitações e Contratos",
        "Lei 14.133/2021",
        "Crase: as 6 regras",
        "Licitação",
        "Concordância",
        "",
        "crase crase CRASE",
        "Prof. Álvaro Ferreira",
        "Língua Portuguesa › Crase",
        "Vídeo",
        "PDF",
        "planalto.gov.br",
        "Regência verbal e nominal com exercícios resolvidos passo a passo"};
    enum {
        RECORDS = 40,
        FIELDS = 3
    };
    const u32 weights[FIELDS] = {8, 2, 3};
    Str8 fields[RECORDS][FIELDS];
    App_SearchIndex index = {0};
    app_search_index_begin(&index, arena, RECORDS, weights, FIELDS);
    for (u32 r = 0; r < RECORDS; r++) {
        for (u32 f = 0; f < FIELDS; f++) {
            // Uma combinação que se repete (textos iguais em registros diferentes) e muda de
            // campo para campo.
            fields[r][f] = str8_cstr(TEXTS[(r * 7u + f * 5u + r / 3u) % ARRAY_COUNT(TEXTS)]);
            app_search_index_add(&index, r, f, fields[r][f]);
        }
    }
    app_search_index_end(&index);
    static const char *const QUERIES[] = {"licitacao",
                                          "LICITAÇÕES",
                                          "contrat",
                                          "contratos licitacoes",
                                          "lei 14",
                                          "crase verbal",
                                          "licitaco",
                                          "lictiacao",
                                          "lai",
                                          "pdfs",
                                          "pdf",
                                          "",
                                          "a",
                                          "concoredancia",
                                          "álvaro ferreira",
                                          "portuguesa crase regras",
                                          "gov",
                                          "exercicios resolvidos passo"};
    u32 scores[RECORDS];
    u32 best[RECORDS];
    for (u32 q = 0; q < ARRAY_COUNT(QUERIES); q++) {
        App_SearchQuery query = app_search_parse(str8_cstr(QUERIES[q]));
        u32 count = app_search_index_score(&index, &query, scores, best);
        u32 expected = 0;
        for (u32 r = 0; r < RECORDS; r++) {
            u32 direct = app_search_score(&query, fields[r], weights, FIELDS);
            CHECK_EQ_INT(scores[r], direct);
            expected += direct > 0 ? 1u : 0u;
        }
        CHECK_EQ_INT(count, expected);
        // A ordem: relevância decrescente, e a dos registros no empate.
        u32 order[RECORDS];
        u32 counts[APP_SEARCH_SCORE_MAX + 1u];
        app_search_rank(scores, RECORDS, order, counts);
        for (u32 i = 1; i < count; i++) {
            CHECK(scores[order[i - 1u]] > scores[order[i]] ||
                  (scores[order[i - 1u]] == scores[order[i]] && order[i - 1u] < order[i]));
        }
    }
    arena_destroy(arena);
}

static f64 test_index_seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (f64) now.tv_sec + (f64) now.tv_nsec * 1e-9;
}

// O índice com 30 mil registros (a busca de Materiais no banco de volume massivo): montar e
// buscar dentro dos tetos. Os tetos são as metas do release (a busca inteira de uma tecla até
// 8 ms: a conta do índice fica bem abaixo), com folga de 3 vezes no debug (ASan).
TEST(test_search_index_volume)
{
    enum {
        RECORDS = 30000
    };
    static const char *const WORDS[] = {
        "licitação",  "contratos",      "administrativos", "crase",   "concordância", "verbal",
        "nominal",    "regência",       "porcentagem",     "regra",   "três",         "lei",
        "decreto",    "exercícios",     "resolvidos",      "aula",    "revisão",      "questões",
        "princípios", "constitucional", "orçamento",       "receita", "despesa",      "controle"};
    Arena *arena = arena_create(0);
    Str8 *texts = PUSH_ARRAY(arena, Str8, (u64) RECORDS * 3u);
    for (u32 r = 0; r < RECORDS; r++) {
        u32 a = r % ARRAY_COUNT(WORDS);
        u32 b = (r / 7u) % ARRAY_COUNT(WORDS);
        u32 c = (r / 49u) % ARRAY_COUNT(WORDS);
        texts[(u64) 3u * r] = str8_fmt(arena, "Aula %u: %s e %s", r, WORDS[a], WORDS[b]);
        texts[(u64) 3u * r + 1u] = str8_fmt(arena, "%s, %s e %s com exercícios", WORDS[c], WORDS[a],
                                            WORDS[(a + 5u) % ARRAY_COUNT(WORDS)]);
        texts[(u64) 3u * r + 2u] = str8_fmt(arena, "Assunto %u › Tópico %u", r % 60u, r % 600u);
    }
    const u32 weights[3] = {8, 2, 3};
    App_SearchIndex index = {0};
    f64 t0 = test_index_seconds();
    app_search_index_begin(&index, arena, RECORDS, weights, 3);
    for (u32 r = 0; r < RECORDS; r++) {
        for (u32 f = 0; f < 3; f++) {
            app_search_index_add(&index, r, f, texts[(u64) 3u * r + f]);
        }
    }
    app_search_index_end(&index);
    f64 build = test_index_seconds() - t0;
    u32 *scores = PUSH_ARRAY(arena, u32, RECORDS);
    u32 *best = PUSH_ARRAY(arena, u32, RECORDS);
    static const char *const QUERIES[] = {
        "a",         "lei",      "licitacao", "contratos administ",
        "exercicos", "topico 59"}; // "exercicos": uma letra a menos
    f64 worst = 0.0;
    for (u32 q = 0; q < ARRAY_COUNT(QUERIES); q++) {
        App_SearchQuery query = app_search_parse(str8_cstr(QUERIES[q]));
        f64 fastest = 1e9;
        for (u32 round = 0; round < 3; round++) {
            f64 s0 = test_index_seconds();
            u32 count = app_search_index_score(&index, &query, scores, best);
            fastest = MIN(fastest, test_index_seconds() - s0);
            CHECK(count > 0);
        }
        worst = MAX(worst, fastest);
    }
    if (getenv("TEST_TIMES") != nullptr) {
        fprintf(stderr, "    índice de 30 mil registros: montar %.1f ms, buscar até %.2f ms\n",
                build * 1e3, worst * 1e3);
    }
    const f64 slack = BUILD_DEBUG ? 3.0 : 1.0;
    CHECK(build < 0.5 * slack);
    CHECK(worst < 0.004 * slack);
    arena_destroy(arena);
}

// ---- Materiais: a barra e os resultados --------------------------------------------------------

// Escreve `text` na barra de busca (com Ctrl+F para o foco) e deixa o quadro assentar.
static void test_mat_search_type(TestApp *t, const char *text)
{
    test_key_frame(t, KEY_F, MOD_CTRL);
    test_frame(t);
    test_type(t, text);
    test_frame(t); // os resultados vêm no quadro seguinte ao da tecla (mat_search_step)
}

// Os resultados de `text` (mat_search_run, sobre a cópia da busca), na ordem da tela.
typedef struct Test_MatHits {
    App *app;
    u32 count;
} Test_MatHits;

static Test_MatHits test_mat_hits(App *app, const char *text)
{
    mat_search_run(app, str8_cstr(text));
    return (Test_MatHits) {.app = app, .count = app->mat.search_hit_count};
}

static const Mat_Hit *test_mat_hit(const Test_MatHits *hits, u32 rank)
{
    const Mat_Hit *hit = mat_search_hit(hits->app, rank);
    mat_search_fetch(hits->app, hit->order); // a linha completa, como o passo de dados a lê
    CHECK(mat_hit_material(hits->app, hit) != nullptr);
    return hit;
}

// A leitura leve preserva os campos indexados e a ordem; o oráculo pontua a leitura completa.
TEST(test_mat_search_oracle)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    mat_search_load_all(t.app);
    Arena *arena = arena_create(0);
    Db_MaterialMateria *all = nullptr;
    u32 count = 0;
    Str8 error = {};
    CHECK(db_load_material_all(t.app->db, arena, &all, &count, &error));
    static const char *const queries[] = {
        "a",       "licitacoes", "lei licitacoes",    "lictiacoes", "crase",
        "herbert", "planalto",   "raciocinio logico", "pdf",        "video",
        "zzzz",    "",           "verbal crase"};
    u32 records = t.app->mat.search_record_count;
    u32 *scores = PUSH_ARRAY(arena, u32, records + 1u);
    u32 *order = PUSH_ARRAY(arena, u32, records + 1u);
    u32 *counts = PUSH_ARRAY(arena, u32, APP_SEARCH_SCORE_MAX + 1u);
    for (u32 q = 0; q < ARRAY_COUNT(queries); q++) {
        App_SearchQuery query = app_search_parse(str8_cstr(queries[q]));
        u32 r = 0;
        for (u32 i = 0; i < count; i++) {
            i32 m = app_materia_of(t.app, all[i].materia);
            CHECK(m >= 0);
            if (m < 0) {
                continue;
            }
            for (u32 g = 0; g < all[i].group_count; g++) {
                const Db_MaterialGroup *group = &all[i].groups[g];
                for (u32 k = 0; k < group->material_count; k++, r++) {
                    const Db_Material *material = &group->materials[k];
                    CHECK(r < records);
                    if (r >= records) {
                        continue;
                    }
                    const Mat_Hit *hit = &t.app->mat.search_records[r];
                    CHECK_STR8(hit->entry->key, material->key);
                    Str8 path = str8_fmt(
                        arena, "%.*s › %.*s › %.*s", (int) t.app->materias[m].item->name.len,
                        (const char *) t.app->materias[m].item->name.data,
                        (int) (group->general ? 0 : group->name.len),
                        (const char *) group->name.data, (int) material->topic_label.len,
                        (const char *) material->topic_label.data);
                    Str8 fields[] = {material->title, material->description, material->origin,
                                     material->type_name, path};
                    scores[r] =
                        app_search_score(&query, fields, MAT_FIELD_WEIGHTS, MAT_FIELD_COUNT);
                    mat_search_fetch(t.app, r);
                    const Db_Material *full = mat_hit_material(t.app, hit);
                    CHECK(full != nullptr);
                    if (full != nullptr) {
                        CHECK_STR8(full->title, material->title);
                        CHECK_STR8(full->origin, material->origin);
                        CHECK_STR8(full->studied_at, material->studied_at);
                        CHECK_EQ_INT(full->seconds, material->seconds);
                        CHECK_EQ_INT(full->thumbnail_size, material->thumbnail_size);
                    }
                }
            }
        }
        CHECK_EQ_INT(r, records);
        app_search_rank(scores, records, order, counts);
        mat_search_run(t.app, str8_cstr(queries[q]));
        u32 hits = 0;
        for (u32 i = 0; i < records; i++) {
            hits += scores[i] > 0 ? 1u : 0u;
        }
        CHECK_EQ_INT(t.app->mat.search_hit_count, hits);
        for (u32 i = 0; i < hits; i++) {
            CHECK_EQ_INT(t.app->mat.search_order[i], order[i]);
            CHECK_EQ_INT(mat_search_hit(t.app, i)->score, scores[order[i]]);
        }
    }
    arena_destroy(arena);
    test_app_free(&t);
}

TEST(test_mat_search_results)
{
    test_mat_search_oracle();
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    CHECK(t.app->mat.search.focus == false);
    // Ctrl+F foca a barra; a busca de toda a lista vem ordenada por relevância.
    test_mat_search_type(&t, "licitacoes");
    CHECK(ui_focus_id(t.app->ui) == t.app->mat.search.id);
    Test_MatHits hits = test_mat_hits(t.app, "licitacoes");
    CHECK(hits.count >= 3);
    CHECK(str8_find(test_mat_hit(&hits, 0)->material->title, S8("Licita"), 0) <
          test_mat_hit(&hits, 0)->material->title.len);
    for (u32 i = 1; i < hits.count; i++) {
        CHECK(test_mat_hit(&hits, i - 1u)->score >= test_mat_hit(&hits, i)->score);
    }
    // O pesquisado inclui matérias de outras (a lista pesquisa tudo); a matéria só a dela.
    hits = test_mat_hits(t.app, "lei");
    u32 all = hits.count;
    CHECK(all >= 5);
    // Fora de ordem, sem acento, com erro de 1 letra: o mesmo material.
    hits = test_mat_hits(t.app, "licitacoes lei");
    u32 ordered = hits.count;
    hits = test_mat_hits(t.app, "lei licitacoes");
    CHECK_EQ_INT(hits.count, ordered);
    CHECK(ordered >= 1);
    hits = test_mat_hits(t.app, "licitaçoes");
    CHECK(hits.count >= 3);
    hits = test_mat_hits(t.app, "lictiacoes"); // duas letras invertidas
    CHECK(hits.count >= 3);
    // Canal (origem) e matéria também contam.
    hits = test_mat_hits(t.app, "herbert");
    CHECK(hits.count >= 2);
    hits = test_mat_hits(t.app, "planalto");
    CHECK(hits.count >= 4);
    hits = test_mat_hits(t.app, "raciocinio logico");
    CHECK(hits.count >= 2);
    hits = test_mat_hits(t.app, "zzzz");
    CHECK_EQ_INT(hits.count, 0);
    // Os resultados saem na tela (a lista de cartões some) sem estourar nada.
    test_frame(&t);
    CHECK(t.app->mat.search.ready);
    // Esc com a barra focada limpa o texto.
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK_EQ_INT(str8_trim(ui_text_edit_text(&t.app->mat.search.edit)).len, 0);
    // Estudado, Excluir e Desfazer chegam na busca (a cópia dos materiais é relida): nada de
    // resultado velho.
    test_mat_open(&t, S8(TEST_LP));
    test_mat_search_type(&t, "crase");
    hits = test_mat_hits(t.app, "crase");
    CHECK(hits.count >= 1);
    char hit_key[96] = {0};
    memcpy(hit_key, test_mat_hit(&hits, 0)->material->key.data,
           test_mat_hit(&hits, 0)->material->key.len);
    Str8 key = str8_cstr(hit_key);
    bool studied = test_mat_hit(&hits, 0)->material->studied_at.len > 0;
    mat_hit_set_studied(t.app, test_mat_hit(&hits, 0)->material);
    test_frame(&t);
    hits = test_mat_hits(t.app, "crase");
    bool seen = false;
    for (u32 i = 0; i < hits.count; i++) {
        if (str8_equal(test_mat_hit(&hits, i)->material->key, key)) {
            seen = true;
            CHECK((test_mat_hit(&hits, i)->material->studied_at.len > 0) != studied);
        }
    }
    CHECK(seen);
    CHECK(app_mat_delete(t.app, key, (Str8) {0}));
    test_frame(&t);
    hits = test_mat_hits(t.app, "crase");
    for (u32 i = 0; i < hits.count; i++) {
        CHECK(!str8_equal(test_mat_hit(&hits, i)->material->key, key));
    }
    app_mat_restore(t.app); // (Ctrl+Z, com o campo da busca em foco, desfaz o texto)
    test_frame(&t);
    hits = test_mat_hits(t.app, "crase");
    seen = false;
    for (u32 i = 0; i < hits.count; i++) {
        seen = seen || str8_equal(test_mat_hit(&hits, i)->material->key, key);
    }
    CHECK(seen);
    test_frame(&t);
    // Esc limpa a busca e a matéria continua aberta (ela fecha pelo cartão, como no Edital).
    test_key_frame(&t, KEY_ESCAPE, 0);
    test_frame(&t);
    CHECK(t.app->materias[test_materia_index(&t, S8(TEST_LP))].mat_open);
    // O mesmo texto nos quadros seguintes reaproveita a conta; a tela que sai guarda a cópia de
    // todas as matérias e o índice (a volta busca sem ler o banco: App_ScreenInfo.warm), e a
    // entrada começa sem busca.
    test_mat_search_type(&t, "crase");
    CHECK(t.app->mat.search_results_valid && t.app->mat.search_hit_count >= 1);
    const u32 *order = t.app->mat.search_order;
    test_frame(&t);
    CHECK(t.app->mat.search_order == order); // sem conta nova
    CHECK(t.app->mat.search_arena != nullptr);
    const App_SearchIndex *index = t.app->mat.search_index;
    app_set_screen(t.app, APP_SCREEN_CRONOGRAMA);
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->mat.search_index == index);
    app_set_screen(t.app, APP_SCREEN_MATERIAIS);
    test_frame(&t);
    CHECK_EQ_INT((i64) app_search_text(&t.app->mat.search).len, 0);
    test_mat_search_type(&t, "crase");
    CHECK(t.app->mat.search_index == index && t.app->mat.search_hit_count >= 1);
    test_app_free(&t);
}

// O teclado nos resultados (uma lista virtual): o Tab do campo chega à linha do primeiro resultado,
// e a linha com o foco fica construída quando a rolagem a leva para longe da área visível.
TEST(test_mat_search_keyboard)
{
    TestApp t;
    test_mat_init(&t, 1600, 600);
    test_mat_search_type(&t, "a");
    test_frame(&t);
    CHECK(t.app->mat.search_hit_count >= 12);
    CHECK(ui_focus_id(t.app->ui) == t.app->mat.search.id);
    // O Tab passa pelo que vem depois do campo no cabeçalho e chega à linha do primeiro resultado.
    for (u32 i = 0; i < 6 && t.app->mat.search_focus_key == 0; i++) {
        test_key_frame(&t, KEY_TAB, 0);
        test_frame(&t);
    }
    CHECK(t.app->mat.search_focus_key != 0); // uma linha de resultado tem o foco
    CHECK_EQ_INT(t.app->mat.search_focus_hit, 0);
    UI_Id focus = ui_focus_id(t.app->ui);
    for (u32 i = 0; i < 4; i++) {
        test_push(&t, (InputEvent) {.kind = INPUT_EVENT_MOUSE_WHEEL,
                                    .position = {800, 400},
                                    .wheel = {0, -20}});
        test_frame(&t);
    }
    test_frame(&t);
    CHECK(ui_scroll(t.app->ui, t.app->content_id).offset > 1000.0f);
    CHECK(ui_focus_id(t.app->ui) == focus);
    CHECK(!rect_is_empty(ui_rect(t.app->ui, focus)));
    test_app_free(&t);
}

// Excluir o último material de um assunto tira o assunto da contagem do cartão, e o Desfazer o
// devolve (o cartão seguia contando o assunto vazio). A contagem é de assuntos (os grupos com
// material, fora o Geral: v_material_materia).
TEST(test_mat_delete_last_of_group)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    Str8 lp = S8(TEST_LP);
    test_mat_open(&t, lp);
    const Db_MaterialSummary *summary = app_mat_summary(t.app, (i32) test_materia_index(&t, lp));
    ASSERT(summary != nullptr);
    u32 before = summary->items;
    // O grupo da crase: um material só?
    const App_MatRow *row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    ASSERT(row != nullptr);
    App_MatLoad *load = app_mat_load_of(t.app, row->materia);
    u32 live = app_mat_group_live(load, (u32) row->group_index);
    bool general = load->data.groups[row->group_index].general;
    CHECK(app_mat_delete(t.app, S8(TEST_CRASE_KEY), (Str8) {0}));
    test_frame(&t);
    summary = app_mat_summary(t.app, (i32) test_materia_index(&t, lp));
    CHECK_EQ_INT(summary->items, live == 1 && !general ? before - 1u : before);
    app_mat_restore(t.app);
    test_frame(&t);
    summary = app_mat_summary(t.app, (i32) test_materia_index(&t, lp));
    CHECK_EQ_INT(summary->items, before);
    CHECK(str8_find(mat_card_meta(t.app, summary, true), S8("assunto"), 0) <
          mat_card_meta(t.app, summary, true).len);
    test_app_free(&t);
}

// O primeiro N com o foco numa linha cadastra no tópico dela, como os seguintes (a lista dos
// tópicos do popup só existia depois do primeiro, e o N caía na matéria).
TEST(test_mat_first_new_key_topic)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    test_mat_open(&t, S8(TEST_LP));
    const App_MatRow *row = test_mat_row(&t, S8(TEST_CRASE_KEY));
    ASSERT(row != nullptr && t.app->mat.topics == nullptr); // nenhum popup aberto ainda
    const Db_Material *m = mat_row_material(t.app, row);
    Str8 topic = m->topic;
    mat_focus(t.app, row->materia, (u32) mat_row_find(t.app, row->ids[APP_MAT_PART_ROW], nullptr),
              APP_MAT_PART_ROW, true);
    test_frame(&t);
    test_key_frame(&t, KEY_N, 0);
    test_frame(&t);
    CHECK(t.app->mat.popup.modal.open);
    i32 chosen = mat_popup_topic_index(t.app);
    CHECK(chosen >= 0 && str8_equal(t.app->mat.topic_items[chosen]->key, topic));
    test_app_free(&t);
}

// A carga da página que falha diz e relê pelo "Tentar de novo" (app_state_load_error, que marca a
// tela como velha).
TEST(test_mat_page_error_retry)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW v_material_materia AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    t.app->mat.stale = true;
    test_frame(&t);
    test_frame(&t);
    CHECK(t.app->mat.error.len > 0);
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.v_material_materia", nullptr, nullptr,
                       nullptr) == SQLITE_OK);
    app_screen_invalidate(t.app); // o que o "Tentar de novo" faz
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(t.app->mat.error.len, 0);
    CHECK(t.app->mat.overview.materia_count > 0);
    test_app_free(&t);
}

// Salvar um material numa matéria fechada a abre e mostra a linha dele com o foco (nada aparecia).
TEST(test_mat_save_reveals_closed)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    u32 lp = test_materia_index(&t, S8(TEST_LP));
    CHECK(!t.app->materias[lp].mat_open);
    material_popup_open_new(t.app, 0, t.app->materias[lp].item);
    test_frame(&t);
    App_MatPopup *popup = &t.app->mat.popup;
    ASSERT(popup->modal.open);
    ui_text_edit_set(&popup->link, S8("https://www.planalto.gov.br/novo.pdf"));
    ui_text_edit_set(&popup->name, S8("Material novo da matéria fechada"));
    popup->type = app_mat_type_index(t.app, S8("pdf"));
    CHECK_EQ_INT(mat_popup_save(t.app), APP_MAT_FIELD_COUNT);
    for (u32 i = 0; i < 6; i++) {
        test_frame(&t);
    }
    CHECK(t.app->materias[lp].mat_open);
    const App_MatRow *row = nullptr;
    for (u32 r = 0; r < t.app->mat.row_count && row == nullptr; r++) {
        const Db_Material *m = mat_row_material(t.app, &t.app->mat.rows[r]);
        if (m != nullptr && str8_equal(m->title, S8("Material novo da matéria fechada"))) {
            row = &t.app->mat.rows[r];
        }
    }
    CHECK(row != nullptr && row->navigable);
    CHECK(row != nullptr && ui_focus_id(t.app->ui) == row->ids[APP_MAT_PART_ROW]);
    test_app_free(&t);
}

// O material muda no banco com o popup aberto (uma importação): o Salvar não troca nada, deixa no
// formulário o que houve (o preenchimento continua) e, salvo de novo, grava por cima da versão
// nova.
TEST(test_mat_popup_conflict)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    test_mat_open(&t, S8(TEST_LP));
    app_edit_material(t.app, S8(TEST_CRASE_KEY));
    test_frame(&t);
    test_frame(&t);
    App_MatPopup *popup = &t.app->mat.popup;
    ASSERT(popup->modal.open && popup->editing);
    ui_text_edit_set(&popup->name, S8("Crase: o que o dono escreveu"));
    CHECK(sqlite3_exec(t.db->conn,
                       "UPDATE material SET titulo = 'Crase: importado', alterado_em = "
                       "'2026-11-20 10:00:00' WHERE chave = '" TEST_CRASE_KEY "'",
                       nullptr, nullptr, nullptr) == SQLITE_OK);
    CHECK_EQ_INT(mat_popup_save(t.app), APP_MAT_FIELD_COUNT);
    test_frame(&t);
    CHECK(popup->modal.open);
    CHECK(str8_find(popup->save_error, S8("salve de novo"), 0) < popup->save_error.len);
    CHECK_STR8(ui_text_edit_text(&popup->name), S8("Crase: o que o dono escreveu"));
    CHECK_EQ_INT(mat_popup_save(t.app), APP_MAT_FIELD_COUNT);
    for (u32 i = 0; i < 3; i++) {
        test_frame(&t);
    }
    CHECK(!popup->modal.open);
    bool found = false;
    CHECK_STR8(test_mat_in_db(&t, S8(TEST_LP), S8(TEST_CRASE_KEY), &found).title,
               S8("Crase: o que o dono escreveu"));
    test_app_free(&t);
}

// A leitura de todas as matérias para a busca falha (o banco recusa a consulta): a falha não vira
// "nenhum resultado": o motivo fica guardado para os resultados dizerem, com "Tentar de novo", sem
// pedir quadros sem parar; reler (o que o botão pede) traz os resultados.
TEST(test_mat_search_load_failure)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    // A busca lê as tabelas e v_item (db_material.c, DB_SQL_MATERIAL_GRUPOS), não v_material: uma
    // v_item temporária (a do esquema temp encobre a do banco) quebra a leitura. A cópia que o app
    // parado já preparou fica velha (como depois de uma gravação) e é lida de novo.
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW v_item AS SELECT 1 AS x", nullptr, nullptr,
                       nullptr) == SQLITE_OK);
    t.app->mat.search_stale = true;
    test_mat_search_type(&t, "crase");
    test_frame(&t);
    CHECK(t.app->mat.search_data != nullptr && t.app->mat.search_index == nullptr);
    CHECK_EQ_INT(t.app->mat.search_hit_count, 0);
    CHECK(t.app->mat.search_error.len > 0);
    for (u32 i = 0; i < 10 && t.output.animating; i++) {
        test_frame(&t);
    }
    CHECK(!t.output.animating);
    // O banco volta e o dono pede de novo: os resultados aparecem e o erro sai.
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.v_item", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    t.app->mat.search_stale = true;
    for (u32 i = 0; i < 4; i++) {
        test_frame(&t);
    }
    CHECK(t.app->mat.search_index != nullptr && t.app->mat.search_error.len == 0);
    CHECK(t.app->mat.search_hit_count > 0);
    test_app_free(&t);
}

// A linha completa de um resultado que não pôde ser lida não vira um buraco: a linha guarda a falha
// (o título do índice, o aviso e "Tentar de novo") e, pedida de novo com o banco de volta, lê o
// material.
TEST(test_mat_search_row_failure)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    // Só a leitura da linha completa usa material_feito (a da busca não): uma temporária sem as
    // colunas dela (o esquema temp encobre o do banco) quebra só essa leitura.
    CHECK(sqlite3_exec(t.db->conn, "CREATE TEMP VIEW material_feito AS SELECT 1 AS x", nullptr,
                       nullptr, nullptr) == SQLITE_OK);
    test_mat_search_type(&t, "crase");
    for (u32 i = 0; i < 3; i++) {
        test_frame(&t);
    }
    App_Mat *mat = &t.app->mat;
    ASSERT(mat->search_hit_count > 0);
    Mat_Hit *hit = &mat->search_records[mat->search_order[0]];
    CHECK(hit->failed);
    CHECK(!t.output.animating); // a falha não pede a linha a cada quadro
    CHECK(sqlite3_exec(t.db->conn, "DROP VIEW temp.material_feito", nullptr, nullptr, nullptr) ==
          SQLITE_OK);
    hit->failed = false; // o que o "Tentar de novo" faz
    hit->material = nullptr;
    for (u32 i = 0; i < 3; i++) {
        test_frame(&t);
    }
    CHECK(!hit->failed && hit->material != nullptr && hit->material->key.len > 0);
    test_app_free(&t);
}

// O teclado percorre os resultados como a matéria (só chegava ao primeiro): ↓ e End trocam de linha
// na mesma parte, → e ← andam pelas partes (até o Acessar), Espaço na linha marca Estudado.
TEST(test_mat_search_keyboard_moves)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    test_mat_search_type(&t, "lei");
    for (u32 i = 0; i < 3; i++) {
        test_frame(&t);
    }
    App_Mat *mat = &t.app->mat;
    ASSERT(mat->search_hit_count >= 3);
    // O foco no primeiro resultado (o que o Tab a partir do campo faz).
    mat->search_nav = true;
    mat->search_nav_hit = 0;
    mat->search_nav_part = APP_MAT_PART_ROW;
    test_frame(&t);
    test_frame(&t);
    CHECK_EQ_INT(mat->search_focus_hit, 0);
    CHECK_EQ_INT(mat->search_focus_part, APP_MAT_PART_ROW);
    test_key_frame(&t, KEY_DOWN, 0);
    test_frame(&t);
    CHECK_EQ_INT(mat->search_focus_hit, 1);
    for (u32 i = 0; i < 4; i++) { // além do Acessar, fica nele
        test_key_frame(&t, KEY_RIGHT, 0);
        test_frame(&t);
    }
    CHECK_EQ_INT(mat->search_focus_part, APP_MAT_PART_ACCESS);
    test_key_frame(&t, KEY_LEFT, 0);
    test_frame(&t);
    CHECK_EQ_INT(mat->search_focus_part, APP_MAT_PART_STUDIED);
    test_key_frame(&t, KEY_LEFT, 0);
    test_key_frame(&t, KEY_LEFT, 0);
    test_frame(&t);
    CHECK_EQ_INT(mat->search_focus_part, APP_MAT_PART_ROW);
    const Db_Material *m = mat_search_hit(t.app, 1)->material;
    char key[96] = {0};
    memcpy(key, m->key.data, MIN(m->key.len, sizeof(key) - 1u));
    bool studied = m->studied_at.len > 0;
    test_key_frame(&t, KEY_SPACE, 0);
    test_frame(&t);
    test_frame(&t);
    bool found = false;
    for (u32 i = 0; i < mat->search_hit_count; i++) {
        const Db_Material *h = mat_search_hit(t.app, i)->material;
        if (h != nullptr && str8_equal(h->key, str8_cstr(key))) {
            found = true;
            CHECK((h->studied_at.len > 0) != studied);
        }
    }
    CHECK(found);
    test_key_frame(&t, KEY_END, 0);
    test_frame(&t);
    CHECK_EQ_INT(mat->search_focus_hit, mat->search_hit_count - 1u);
    test_app_free(&t);
}

// Uma busca longa e acentuada (até os 120 caracteres do campo, mais de 128 bytes) e com mais de
// oito palavras: o texto guardado é o inteiro (os resultados aparecem) e a nona palavra também
// conta (o texto não cabia em 128 bytes, e só as oito primeiras palavras valiam).
TEST(test_mat_search_long_query)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    // Nove "crase" e "ção" repetido até o limite do campo: 120 caracteres, mais de 150 bytes.
    test_mat_search_type(&t,
                         "crase crase crase crase crase crase crase crase crase ção ção ção ção "
                         "ção ção ção ção ção ção ção ção ção ção ção ção ção ção");
    for (u32 i = 0; i < 3; i++) {
        test_frame(&t);
    }
    CHECK(t.app->mat.search_results_valid);
    CHECK(!t.output.animating);
    // Oito palavras que casam e uma nona que não casa com nada: nenhum resultado.
    app_search_clear(&t.app->mat.search);
    test_frame(&t);
    test_mat_search_type(&t, "crase crase crase crase crase crase crase crase zzzzzz");
    for (u32 i = 0; i < 3; i++) {
        test_frame(&t);
    }
    CHECK(t.app->mat.search_results_valid);
    CHECK_EQ_INT(t.app->mat.search_hit_count, 0);
    test_app_free(&t);
}

// ---- Materiais: tipos e a imagem padronizada ---------------------------------------------------

TEST(test_mat_types_and_preview)
{
    TestApp t;
    test_mat_init(&t, 1600, 1000);
    // Vídeo, PDF, Legislação e Outro (sem o Artigo).
    const Db_MaterialOverview *overview = &t.app->mat.overview;
    CHECK_EQ_INT(overview->type_count, 4);
    CHECK_STR8(overview->types[0].key, S8("video"));
    CHECK_STR8(overview->types[1].key, S8("pdf"));
    CHECK_STR8(overview->types[2].key, S8("legislacao"));
    CHECK_STR8(overview->types[3].key, S8("outro"));
    // Um link da web sem extensão vira Outro.
    CHECK_STR8(app_mat_deduce_type(S8("https://www.planalto.gov.br/lei.htm")), S8("outro"));
    // O rótulo da imagem padronizada: o tipo, ou o domínio de um Outro da web.
    Mat_Preview video = {.type = S8("video")};
    Mat_Preview pdf = {.type = S8("pdf"), .label = S8("ignorado.com")};
    Mat_Preview other = {.type = S8("outro"), .label = S8("planalto.gov.br")};
    Mat_Preview bare = {.type = S8("outro")};
    CHECK_STR8(mat_preview_label(&video), S8("Vídeo"));
    CHECK_STR8(mat_preview_label(&pdf), S8("PDF"));
    CHECK_STR8(mat_preview_label(&other), S8("planalto.gov.br"));
    CHECK_STR8(mat_preview_label(&bare), S8("Outro"));
    test_app_free(&t);
}

// ---- Volume: o Edital com milhares de linhas abertas --------------------------------------------

// Um edital de teste: uma matéria com `groups` assuntos de `leaves` tópicos cada (e uma pequena).
static Str8 test_volume_edital(Arena *arena, u32 groups, u32 leaves)
{
    Str8List list = {0};
    str8_list_push(arena, &list,
                   S8("{\"formato\":\"concurseiro-edital\",\"versao\":1,\"edital\":{\"chave\":"
                      "\"volume-2026\",\"orgao\":\"Prefeitura de Teste\",\"numero\":\"1/2026\","
                      "\"banca\":\"Banca\",\"publicado_em\":\"2026-01-10\",\"prova_em\":"
                      "\"2027-03-01\",\"fonte\":\"edital.pdf\"},\"cargo\":{\"chave\":\"c1\","
                      "\"nome\":\"Cargo Um\"},\"materias\":[{\"chave\":\"grande\",\"nome\":"
                      "\"Matéria grande\",\"itens\":["));
    for (u32 g = 0; g < groups; g++) {
        str8_list_push(arena, &list,
                       str8_fmt(arena, "%s{\"chave\":\"a%03u\",\"nome\":\"Assunto %u\",\"itens\":[",
                                g > 0 ? "," : "", g, g));
        for (u32 l = 0; l < leaves; l++) {
            str8_list_push(arena, &list,
                           str8_fmt(arena, "%s{\"chave\":\"t%02u\",\"nome\":\"Tópico %u\"}",
                                    l > 0 ? "," : "", l, l));
        }
        str8_list_push(arena, &list, S8("]}"));
    }
    str8_list_push(arena, &list, S8("]},{\"chave\":\"pequena\",\"nome\":\"Matéria pequena\"}]}"));
    return str8_list_join(arena, &list, (Str8) {0});
}

// 120 assuntos abertos com 40 tópicos cada (4800 linhas): só os da tela e a folga são construídos,
// e a tabela de linhas tem todas (o teclado percorre a árvore inteira); o foco numa linha de um
// assunto fora da tela constrói esse assunto, e a altura da lista é a da matéria inteira.
TEST(test_edital_volume)
{
    enum {
        GROUPS = 120,
        LEAVES = 40
    };
    TestApp t;
    test_app_init_ex(&t, 1920, 1040, 1.0f, false);
    Str8 error = {0};
    t.db = db_open(t.arena, S8(":memory:"), &error);
    ASSERT(t.db != nullptr);
    test_ok(db_import_edital(t.db, t.arena, test_volume_edital(t.arena, GROUPS, LEAVES), nullptr,
                             &error),
            error);
    app_attach_db(t.app, t.db, (Str8) {0});
    App *app = t.app;
    CHECK(app->has_cargo);
    for (u32 g = 0; g < GROUPS; g++) {
        app_set_open(app, &app->cargo.materias[0].children[g], true);
    }
    test_open_materia(&t, 0);
    (void) test_settle(&t, 200);
    CHECK_EQ_INT(app->row_count, GROUPS + GROUPS * LEAVES);
    u32 built = 0;
    for (u32 g = 0; g < GROUPS; g++) {
        Db_Item *group = &app->cargo.materias[0].children[g];
        built +=
            rect_is_empty(ui_rect(app->ui, ui_id_in(app->materia_scope, group->key))) ? 0u : 1u;
    }
    CHECK(built > 0 && built < 20);
    // A lista tem a altura da matéria inteira, construída ou não (o corpo soma o cabeçalho das
    // colunas, que fica antes dela).
    Rect list = ui_rect(app->ui, app->materia_scope);
    f32 full = materia_groups_full(&app->cargo.materias[0]) - MATERIA_COLS_HEAD;
    CHECK_NEAR((f32) rect_height(list) / app->scale, full, 4.0f);
    // O foco na última linha: o assunto dela passa a ser construído, e o primeiro sai da tela.
    Db_Item *end = &app->cargo.materias[0].children[GROUPS - 1];
    i32 last = materia_row_find(app, &end->children[LEAVES - 1]);
    ASSERT(last >= 0);
    materia_focus_row(app, (u32) last);
    test_frame(&t);
    (void) test_settle(&t, 200);
    CHECK(!rect_is_empty(ui_rect(app->ui, ui_id_in(app->materia_scope, end->key))));
    built = 0;
    for (u32 g = 0; g < GROUPS; g++) {
        Db_Item *group = &app->cargo.materias[0].children[g];
        built +=
            rect_is_empty(ui_rect(app->ui, ui_id_in(app->materia_scope, group->key))) ? 0u : 1u;
    }
    CHECK(built < 30); // o foco fixa o assunto dele; os do meio continuam sem nó
    CHECK_EQ_INT(app->row_count, GROUPS + GROUPS * LEAVES);
    test_app_free(&t);
}
