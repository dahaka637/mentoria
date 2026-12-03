// db_evolucao.c — o que as telas Cronograma, Edital e Evolução leem de materiais, baterias,
// revisões, questões e simulados (ver as seções "Cronograma: o que cada bloco leva", "Edital:
// revisões e questões por item" e "Evolução" de db.h): db_load_crono_links, db_load_item_study e
// db_load_evolution. Tudo é leitura, sobre as visões v_* que os agentes também usam
// (brain/API/analise.md), no esqueleto de db_load.c.
//
// Limiares documentados em brain/API/banco-de-dados.md ("As visões e os indicadores"): um ponto
// semanal pede DB_EVO_MIN_WEEK_SAMPLE questões na matéria na semana
// (v_acerto_semana.amostra_suficiente); um ponto crítico (v_ponto_critico, que só os agentes leem),
// DB_EVO_MIN_CRITICAL_SAMPLE primeiras tentativas no item. Abaixo disso o número existe (com `n`),
// mas a tela não o desenha como dado.

// ---- Cronograma: materiais e bateria de cada bloco ----------------------------------------------

typedef struct Db_CronoMaterialRow {
    Str8 date;
    Str8 block;
    Db_Material material;
} Db_CronoMaterialRow;

// Os pares (dia, bloco, nota) dos dias [?1, ?1 + ?2 dias]: a nota com algum item igual a um tópico
// do bloco ou abaixo dele (item_ancestral), uma vez cada. Partem dos itens dos blocos da faixa, e
// v_nota é lida só para as notas ligadas a eles (partir de v_nota leria todas as notas para cada
// bloco).
#define DB_SQL_LIGACOES_PARES_DE_NOTA                                                             \
    "SELECT DISTINCT bi.data, bi.bloco, ni.nota FROM crono_bloco_item AS bi "                     \
    "JOIN item_ancestral AS a ON a.ancestral = bi.item JOIN nota_item AS ni ON ni.item = a.item " \
    "WHERE bi.data BETWEEN ?1 AND date(?1, '+' || ?2 || ' days')"

// Os blocos dos dias [?1, ?1 + ?2 dias] que citam material, bateria ou simulado, na ordem do dia,
// com a ordem deles. Os que só têm nota vêm das linhas de DB_SQL_LIGACOES_NOTAS (com a ordem
// também), juntados em C: v_nota é lida uma vez só na carga.
static const char DB_SQL_LIGACOES_BLOCOS[] =
    "SELECT b.data, b.chave, b.ordem, count(*) OVER () FROM crono_bloco AS b "
    "WHERE b.data BETWEEN ?1 AND date(?1, '+' || ?2 || ' days') AND (b.simulado IS NOT NULL "
    "OR EXISTS (SELECT 1 FROM crono_bloco_bateria AS cb WHERE cb.data = b.data AND cb.bloco = "
    "b.chave) "
    "OR EXISTS (SELECT 1 FROM crono_bloco_material AS m WHERE m.data = b.data AND m.bloco = "
    "b.chave) "
    "OR EXISTS (SELECT 1 FROM crono_bloco_discursiva AS cd WHERE cd.data = b.data AND cd.bloco = "
    "b.chave)) "
    "ORDER BY b.data, b.ordem, b.chave";

// As discursivas desses blocos (vivas, validadas, do cargo ativo), na ordem do arquivo, com a
// última resposta: as colunas 0 a 19 são as de db_disc_summary_row (a lista da aba: as de
// DB_SQL_DISC_RESUMO, o valor, a matéria, a marca e o tempo); depois o dia, o bloco e o total.
static const char DB_SQL_LIGACOES_DISCURSIVAS[] =
    "SELECT d.chave, d.tipo, d.titulo, d.materia_nome, d.rotulo, coalesce(d.linhas_min, 0), "
    "coalesce(d.linhas_max, 0), coalesce(d.tempo_min, 0), d.respostas, coalesce(u.estado, ''), "
    "coalesce(u.veredito, ''), coalesce(u.nota, 0), coalesce(u.nota_max, 0), o.nome, d.origem, "
    "d.principal, 0, d.materia, coalesce(d.marcada_em, ''), coalesce(u.segundos, 0), blo.data, "
    "blo.chave, "
    "count(*) OVER () FROM crono_bloco AS blo "
    "JOIN crono_bloco_discursiva AS cd ON cd.data = blo.data AND cd.bloco = blo.chave "
    "JOIN v_discursiva AS d ON d.chave = cd.discursiva AND d.estado = 'validada' "
    "JOIN questao_origem AS o ON o.chave = d.origem "
    "LEFT JOIN v_discursiva_resposta AS u ON u.discursiva = d.chave AND u.numero = "
    "(SELECT max(numero) FROM discursiva_resposta WHERE discursiva = d.chave) "
    "WHERE blo.data BETWEEN ?1 AND date(?1, '+' || ?2 || ' days') "
    "ORDER BY blo.data, blo.ordem, blo.chave, cd.ordem";

static bool db_disc_summary_row(sqlite3_stmt *stmt, Arena *arena, void *row); // db_discursiva.c

typedef struct Db_CronoDiscRow {
    Db_DiscursiveSummary discursive;
    Str8 date;
    Str8 block;
} Db_CronoDiscRow;

static bool db_crono_disc_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_CronoDiscRow *r = row;
    return db_disc_summary_row(stmt, arena, &r->discursive) &&
           db_column_utf8(stmt, 20, arena, &r->date) &&
           db_column_utf8(stmt, 21, arena, &r->block) && r->date.len > 0 && r->block.len > 0;
}

// Os materiais vivos (do cargo ativo) citados por esses blocos, na ordem do arquivo; as colunas 3 a
// 24 são as de DB_SQL_MATERIAL_DA_MATERIA (db_material_read).
static const char DB_SQL_LIGACOES_MATERIAIS[] =
    "SELECT b.data, b.chave, 0, v.grupo, iif(v.geral OR v.grupo = v.assunto, NULL, "
    "substr(v.grupo_rotulo, length(v.assunto_nome) + 4)), "
    "v.chave, v.item, v.tipo, t.nome, t.icone, v.titulo, v.link, v.origem, v.segundos, "
    "v.descricao, v.autor, v.criado_em, v.alterado_em, v.estudado_em, v.youtube, y.lista, "
    "v.youtube_titulo, y.miniatura, v.youtube_situacao IS 'buscando', count(*) OVER () "
    "FROM crono_bloco AS b JOIN crono_bloco_material AS cm ON cm.data = b.data AND cm.bloco = "
    "b.chave "
    "JOIN v_material AS v ON v.chave = cm.material "
    "JOIN material_tipo AS t ON t.chave = v.tipo LEFT JOIN youtube AS y ON y.id = v.youtube "
    "WHERE b.data BETWEEN ?1 AND date(?1, '+' || ?2 || ' days') "
    "ORDER BY b.data, b.ordem, b.chave, cm.ordem";

// As baterias desses blocos, com o andamento, na ordem do arquivo; o bloco é o que a cita, não o
// primeiro.
static const char DB_SQL_LIGACOES_BATERIAS[] =
    "SELECT " DB_SQL_BATERIA_COLUNAS ", count(*) OVER () FROM crono_bloco AS blo "
    "JOIN crono_bloco_bateria AS cb ON cb.data = blo.data AND cb.bloco = blo.chave "
    "JOIN v_bateria AS b ON b.chave = cb.bateria "
    "WHERE blo.data BETWEEN ?1 AND date(?1, '+' || ?2 || ' days') "
    "ORDER BY blo.data, blo.ordem, blo.chave, cb.ordem";

// Os simulados que esses blocos citam (vivos, do cargo ativo): as colunas 0 a 9 são as de
// db_simulado_summary_row; depois o dia e o bloco, a última sessão entregue (0 = nenhuma) e o
// total.
static const char DB_SQL_LIGACOES_SIMULADOS[] =
    "SELECT s.chave, s.titulo, s.prevista_em, s.duracao_min, s.questoes, s.maximo_centesimos, "
    "coalesce(s.minimo_centesimos, -1), s.completo, coalesce(s.sessao_aberta, 0), s.entregues, "
    "blo.data, blo.chave, coalesce((SELECT ss.sessao FROM v_simulado_sessao AS ss "
    "WHERE ss.simulado = s.chave ORDER BY ss.entregue_em DESC, ss.sessao DESC LIMIT 1), 0), "
    "count(*) OVER () FROM crono_bloco AS blo JOIN v_simulado AS s ON s.chave = blo.simulado "
    "WHERE blo.data BETWEEN ?1 AND date(?1, '+' || ?2 || ' days') "
    "ORDER BY blo.data, blo.ordem, blo.chave";

// As notas ligadas aos tópicos desses blocos: as primeiras DB_NOTE_SUMMARY_COLUMNS colunas são as
// de db_note_read_summary (DB_SQL_NOTA_RESUMO, a mesma leitura de db_load_notes); depois o dia, o
// bloco, a ordem dele e o total. Cada nota é lida de v_nota uma vez só (`lida`), e não uma vez por
// bloco que a cita.
static const char DB_SQL_LIGACOES_NOTAS[] =
    "WITH par AS MATERIALIZED (" DB_SQL_LIGACOES_PARES_DE_NOTA "), "
    "lida AS MATERIALIZED (SELECT n.chave, n.tipo, n.titulo, n.materia, n.grupo, n.grupo_nome, "
    "n.grupo_rotulo, n.itens, n.versao, n.imagens, n.autor, n.criado_em, "
    "n.alterado_em, n.revisoes, n.ultima_revisao, coalesce(n.versao_revisada, 0) AS "
    "versao_revisada, n.favoritada_em, n.palavras, n.materia_ordem, n.grupo_pos FROM v_nota AS n "
    "WHERE n.materia IS NOT NULL AND n.chave IN (SELECT par.nota FROM par)) "
    "SELECT n.chave, n.tipo, n.titulo, n.materia, n.grupo, n.grupo_nome, n.grupo_rotulo, "
    "n.itens, n.versao, n.imagens, n.autor, n.criado_em, n.alterado_em, "
    "n.revisoes, n.ultima_revisao, n.versao_revisada, n.favoritada_em, n.palavras, "
    "b.data, b.chave, b.ordem, count(*) OVER () "
    "FROM par AS p "
    "JOIN crono_bloco AS b ON b.data = p.data AND b.chave = p.bloco "
    "AND b.data BETWEEN ?1 AND date(?1, '+' || ?2 || ' days') "
    "JOIN lida AS n ON n.chave = p.nota "
    "ORDER BY b.data, b.ordem, b.chave, n.materia_ordem, n.grupo_pos, n.titulo, n.chave";

typedef struct Db_CronoSimuladoRow {
    Db_SimuladoSummary simulado;
    Str8 date;
    Str8 block;
    i64 session;
} Db_CronoSimuladoRow;

static bool db_crono_simulado_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_CronoSimuladoRow *r = row;
    return db_simulado_summary_row(stmt, arena, &r->simulado) &&
           db_column_utf8(stmt, 10, arena, &r->date) &&
           db_column_utf8(stmt, 11, arena, &r->block) && db_col_i64(stmt, 12, &r->session) &&
           r->session >= 0 && r->date.len > 0 && r->block.len > 0;
}

typedef struct Db_CronoNoteRow {
    Db_NoteSummary note;
    Str8 date;
    Str8 block;
    i64 order;
} Db_CronoNoteRow;

static bool db_crono_note_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_CronoNoteRow *r = row;
    return db_note_read_summary(stmt, arena, &r->note, nullptr) &&
           db_column_utf8(stmt, DB_NOTE_SUMMARY_COLUMNS, arena, &r->date) &&
           db_column_utf8(stmt, DB_NOTE_SUMMARY_COLUMNS + 1, arena, &r->block) &&
           db_col_i64(stmt, DB_NOTE_SUMMARY_COLUMNS + 2, &r->order) && r->date.len > 0 &&
           r->block.len > 0;
}

typedef struct Db_CronoLinkKey {
    Str8 date;
    Str8 block;
    i64 order;
} Db_CronoLinkKey;

static bool db_crono_link_key_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_CronoLinkKey *k = row;
    return db_column_utf8(stmt, 0, arena, &k->date) && db_column_utf8(stmt, 1, arena, &k->block) &&
           db_col_i64(stmt, 2, &k->order) && k->date.len > 0 && k->block.len > 0;
}

// A ordem dos blocos na carga: o dia, a ordem no dia, a chave (a de DB_SQL_LIGACOES_*).
static int db_crono_key_compare(const Db_CronoLinkKey *a, const Db_CronoLinkKey *b)
{
    int c = db_text_compare(a->date, b->date);
    if (c == 0) {
        c = a->order < b->order ? -1 : (a->order > b->order ? 1 : 0);
    }
    return c != 0 ? c : db_text_compare(a->block, b->block);
}

// Os blocos da carga: os que citam material, bateria ou simulado (`keys`) e os que têm nota (os
// das linhas de `notes`, agrupadas por bloco), juntados na ordem, cada um uma vez, em `temp`.
static Db_CronoLinkKey *db_crono_merge_keys(Arena *temp, const Db_CronoLinkKey *keys, u32 key_count,
                                            const Db_CronoNoteRow *notes, u32 note_count,
                                            u32 *count)
{
    Db_CronoLinkKey *out = PUSH_ARRAY(temp, Db_CronoLinkKey, key_count + note_count + 1u);
    u32 n = 0;
    u32 k = 0;
    u32 t = 0;
    while (k < key_count || t < note_count) {
        Db_CronoLinkKey note = {};
        if (t < note_count) {
            note = (Db_CronoLinkKey) {notes[t].date, notes[t].block, notes[t].order};
        }
        int c = k == key_count ? 1 : (t == note_count ? -1 : db_crono_key_compare(&keys[k], &note));
        out[n++] = c <= 0 ? keys[k] : note;
        k += c <= 0 ? 1u : 0u;
        while (c >= 0 && t < note_count && str8_equal(notes[t].date, note.date) &&
               str8_equal(notes[t].block, note.block)) {
            t++;
        }
    }
    *count = n;
    return out;
}

static bool db_crono_material_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_CronoMaterialRow *r = row;
    return db_column_utf8(stmt, 0, arena, &r->date) && db_column_utf8(stmt, 1, arena, &r->block) &&
           db_material_read(stmt, arena, &r->material);
}

bool db_load_crono_links(Db *db, Arena *arena, Str8 first, u32 count, Db_CronoLinks *out,
                         Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    ASSERT(count >= 1 && count <= 62);
    *out = (Db_CronoLinks) {};
    Db_Load ld;
    bool ok =
        db_load_begin(&ld, db, arena, "erro ao ler os materiais e as baterias dos blocos", error);
    bool valid = false;
    ok = ok && db_is_valid_time(db->conn, ld.temp, first, false, ld.context, &valid, &ld.message);
    if (ok && !valid) {
        ok = db_fail(ld.temp, &ld.message, "%s: \"%.*s\" não é um dia (AAAA-MM-DD)", ld.context,
                     (int) db_excerpt(first).len, (const char *) db_excerpt(first).data);
    }
    Str8 args[2] = {first, str8_fmt(ld.temp, "%u", count - 1u)};
    Db_CronoLinkKey *keys = nullptr;
    u32 key_count = 0;
    Db_CronoMaterialRow *materials = nullptr;
    u32 material_count = 0;
    Db_BatterySummary *batteries = nullptr;
    u32 battery_count = 0;
    Db_CronoSimuladoRow *simulados = nullptr;
    u32 simulado_count = 0;
    Db_CronoNoteRow *notes = nullptr;
    u32 note_count = 0;
    Db_CronoDiscRow *discursives = nullptr;
    u32 discursive_count = 0;
    ok = ok &&
         db_load_rows(&ld, DB_SQL_LIGACOES_BLOCOS, args, 2, 3, sizeof(Db_CronoLinkKey),
                      db_crono_link_key_row, "blocos", (void **) &keys, &key_count) &&
         db_load_rows(&ld, DB_SQL_LIGACOES_MATERIAIS, args, 2, 24, sizeof(Db_CronoMaterialRow),
                      db_crono_material_row, "materiais dos blocos", (void **) &materials,
                      &material_count) &&
         db_load_rows(&ld, DB_SQL_LIGACOES_BATERIAS, args, 2, DB_BATTERY_COLUMNS,
                      sizeof(Db_BatterySummary), db_battery_row, "baterias dos blocos",
                      (void **) &batteries, &battery_count) &&
         db_load_rows(&ld, DB_SQL_LIGACOES_SIMULADOS, args, 2, 13, sizeof(Db_CronoSimuladoRow),
                      db_crono_simulado_row, "simulados dos blocos", (void **) &simulados,
                      &simulado_count) &&
         db_load_rows(&ld, DB_SQL_LIGACOES_NOTAS, args, 2, DB_NOTE_SUMMARY_COLUMNS + 3,
                      sizeof(Db_CronoNoteRow), db_crono_note_row, "notas dos blocos",
                      (void **) &notes, &note_count) &&
         db_load_rows(&ld, DB_SQL_LIGACOES_DISCURSIVAS, args, 2, 22, sizeof(Db_CronoDiscRow),
                      db_crono_disc_row, "discursivas dos blocos", (void **) &discursives,
                      &discursive_count);
    if (ok) {
        keys = db_crono_merge_keys(ld.temp, keys, key_count, notes, note_count, &key_count);
    }
    if (ok && key_count > 0) {
        out->blocks = PUSH_ARRAY(arena, Db_CronoBlockLinks, key_count);
        out->count = key_count;
        u32 m = 0;
        u32 b = 0;
        u32 sm = 0;
        u32 nt = 0;
        u32 dc = 0;
        for (u32 i = 0; i < key_count; i++) {
            Db_CronoBlockLinks *links = &out->blocks[i];
            links->date = keys[i].date;
            links->block = keys[i].block;
            u32 start = m;
            while (m < material_count && str8_equal(materials[m].date, keys[i].date) &&
                   str8_equal(materials[m].block, keys[i].block)) {
                m++;
            }
            links->material_count = m - start;
            if (links->material_count > 0) {
                links->materials = PUSH_ARRAY(arena, Db_Material, links->material_count);
            }
            for (u32 k = 0; k < links->material_count; k++) {
                const Db_Material *material = &materials[start + k].material;
                links->materials[k] = *material;
                links->seconds += material->seconds;
                if (material->studied_at.len > 0) {
                    links->studied_count++;
                    links->studied_seconds += material->seconds;
                }
            }
            u32 battery_start = b;
            while (b < battery_count && str8_equal(batteries[b].block_date, keys[i].date) &&
                   str8_equal(batteries[b].block_key, keys[i].block)) {
                b++;
            }
            links->battery_count = b - battery_start;
            if (links->battery_count > 0) {
                links->batteries = batteries + battery_start; // já na arena de saída
            }
            if (sm < simulado_count && str8_equal(simulados[sm].date, keys[i].date) &&
                str8_equal(simulados[sm].block, keys[i].block)) {
                links->has_simulado = true;
                links->simulado = simulados[sm].simulado;
                links->simulado_session = simulados[sm].session;
                sm++;
            }
            u32 note_start = nt;
            while (nt < note_count && str8_equal(notes[nt].date, keys[i].date) &&
                   str8_equal(notes[nt].block, keys[i].block)) {
                nt++;
            }
            links->note_count = nt - note_start;
            if (links->note_count > 0) {
                links->notes = PUSH_ARRAY(arena, Db_NoteSummary, links->note_count);
                for (u32 k = 0; k < links->note_count; k++) {
                    links->notes[k] = notes[note_start + k].note;
                }
            }
            u32 disc_start = dc;
            while (dc < discursive_count && str8_equal(discursives[dc].date, keys[i].date) &&
                   str8_equal(discursives[dc].block, keys[i].block)) {
                dc++;
            }
            links->discursive_count = dc - disc_start;
            if (links->discursive_count > 0) {
                links->discursives =
                    PUSH_ARRAY(arena, Db_DiscursiveSummary, links->discursive_count);
                for (u32 k = 0; k < links->discursive_count; k++) {
                    links->discursives[k] = discursives[disc_start + k].discursive;
                }
            }
        }
        // Linha de material ou de bateria que nenhum bloco da lista reclamou: o banco não bate.
        if (m != material_count || b != battery_count || sm != simulado_count || nt != note_count ||
            dc != discursive_count) {
            ok = db_load_inconsistent(&ld, "ligações dos blocos");
        }
    }
    if (!ok) {
        *out = (Db_CronoLinks) {};
    }
    return db_load_end(&ld, ok);
}

// ---- Edital: revisões e questões por item -------------------------------------------------------

static const char DB_SQL_ESTUDO_ITENS[] =
    "SELECT vi.chave, coalesce(r.notas, 0), coalesce(r.revisoes, 0), coalesce(r.notas_revisadas, "
    "0), "
    "r.primeira_revisao, r.ultima_revisao, coalesce(q.questoes, 0), coalesce(q.feitas, 0), "
    "coalesce(q.primeiras_certas, 0), coalesce(q.tentativas, 0), q.ultima_em, "
    "coalesce(r.proprias, 0), coalesce(m.materiais, 0), count(*) OVER () "
    "FROM v_item AS vi LEFT JOIN v_revisao_item AS r ON r.chave = vi.chave "
    "LEFT JOIN v_questao_item AS q ON q.chave = vi.chave "
    "LEFT JOIN (SELECT item, count(*) AS materiais FROM material WHERE excluido_em IS NULL "
    "GROUP BY item) AS m ON m.item = vi.chave "
    "WHERE coalesce(r.notas, 0) > 0 OR coalesce(r.revisoes, 0) > 0 OR coalesce(q.questoes, 0) > 0 "
    "OR coalesce(m.materiais, 0) > 0 "
    "ORDER BY vi.chave";

static bool db_item_study_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_ItemStudy *s = row;
    return db_column_utf8(stmt, 0, arena, &s->item) && db_col_u32(stmt, 1, &s->notes) &&
           db_col_u32(stmt, 2, &s->reviews) && db_col_u32(stmt, 3, &s->notes_reviewed) &&
           db_column_utf8(stmt, 4, arena, &s->first_review) &&
           db_column_utf8(stmt, 5, arena, &s->last_review) && db_col_u32(stmt, 6, &s->questions) &&
           db_col_u32(stmt, 7, &s->done) && db_col_u32(stmt, 8, &s->correct_first) &&
           db_col_u32(stmt, 9, &s->attempts) && db_column_utf8(stmt, 10, arena, &s->last_attempt) &&
           db_col_u32(stmt, 11, &s->own_notes) && db_col_u32(stmt, 12, &s->materials) &&
           s->item.len > 0 && s->done <= s->questions && s->correct_first <= s->done &&
           s->own_notes <= s->notes;
}

bool db_load_item_study(Db *db, Arena *arena, Db_ItemStudyList *out, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    *out = (Db_ItemStudyList) {};
    Db_Load ld;
    bool ok =
        db_load_begin(&ld, db, arena, "erro ao ler as revisões e as questões do edital", error);
    bool has = false;
    ok = ok && db_load_has_cargo(&ld, &has);
    if (ok && !has) {
        ld.silent = true;
        return db_load_end(&ld, false);
    }
    ok = ok &&
         db_load_rows(&ld, DB_SQL_ESTUDO_ITENS, nullptr, 0, 13, sizeof(Db_ItemStudy),
                      db_item_study_row, "itens do edital", (void **) &out->items, &out->count);
    if (!ok) {
        *out = (Db_ItemStudyList) {};
    }
    return db_load_end(&ld, ok);
}

// As notas vivas ligadas ao próprio item ?1 (nota_cobertura.propria).
static const char DB_SQL_NOTAS_DO_ITEM[] =
    "SELECT c.nota, count(*) OVER () FROM nota_cobertura AS c "
    "JOIN nota AS n ON n.chave = c.nota AND n.excluido_em IS NULL "
    "WHERE c.item = ?1 AND c.propria = 1 ORDER BY c.nota";

static bool db_note_key_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Str8 *key = row;
    return db_column_utf8(stmt, 0, arena, key) && key->len > 0;
}

bool db_load_item_notes(Db *db, Arena *arena, Str8 item, Str8 **out, u32 *count, Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && count != nullptr);
    ASSERT(error != nullptr);
    *out = nullptr;
    *count = 0;
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler as notas do item", error);
    ok = ok && db_load_rows(&ld, DB_SQL_NOTAS_DO_ITEM, &item, 1, 1, sizeof(Str8), db_note_key_row,
                            "notas do item", (void **) out, count);
    if (!ok) {
        *out = nullptr;
        *count = 0;
    }
    return db_load_end(&ld, ok);
}

// ---- Evolução -----------------------------------------------------------------------------------

#define DB_EVO_DAYS_MAX 3661 // v_consistencia: no máximo dez anos de preparação

// Lê a primeira linha de `sql` em `values[0..count)` (inteiros; NULL vale 0).
static bool db_evo_scalars(Db_Load *ld, const char *sql, const Str8 *args, u32 arg_count,
                           i64 *values, int count)
{
    sqlite3_stmt *stmt = db_prepare(ld->conn, ld->temp, sql, ld->context, &ld->message);
    if (stmt == nullptr) {
        return false;
    }
    for (u32 i = 0; i < arg_count; i++) {
        db_bind_text(stmt, (int) i + 1, args[i]);
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW;
    if (!ok) {
        db_load_fail_sqlite(ld, rc == SQLITE_DONE ? SQLITE_ERROR : rc);
    }
    for (int i = 0; ok && i < count; i++) {
        values[i] = sqlite3_column_int64(stmt, i);
        ok = values[i] >= INT32_MIN && values[i] <= 1000000000000;
    }
    if (!ok && ld->message.len == 0) {
        db_load_inconsistent(ld, "números da evolução");
    }
    sqlite3_finalize(stmt);
    return ok;
}

// Os eixos dos radares: as matérias do cargo em uso (ordem do edital), com a cobertura, o último
// simulado entregue (?1), as revisões e o acervo (v_questao_item da matéria: as questões ligadas a
// ela por qualquer item dela, uma vez cada, e as que já têm resposta). Uma agregação por fonte,
// juntadas pela matéria. O acervo de cada matéria conta também as discursivas, como a aba Questões
// (DB_SQL_DISC_ACERVO, em db_questao.c: a Evolução contava só as objetivas).
static const char DB_SQL_EVO_MATERIAS[] = DB_SQL_DISC_ACERVO
    ", cob AS (SELECT materia, count(*) AS topicos, count(marcado_em) AS feitos "
    "FROM v_item WHERE topico GROUP BY materia), "
    "dq AS (SELECT dli.item, count(*) AS n, coalesce(sum(dl.feita), 0) AS feitas FROM dl "
    "JOIN dli ON dli.discursiva = dl.chave GROUP BY dli.item), "
    "rev AS (SELECT materia, count(*) AS n FROM v_revisao_item "
    "WHERE topico AND revisoes > 0 GROUP BY materia) "
    "SELECT m.chave, m.nome, coalesce(cob.topicos, 0), coalesce(cob.feitos, 0), "
    "coalesce(s.questoes, 0), coalesce(s.acertos, 0), coalesce(rev.n, 0), "
    "coalesce(q.questoes, 0) + coalesce(dq.n, 0), coalesce(q.feitas, 0) + coalesce(dq.feitas, 0), "
    "count(*) OVER () "
    "FROM item AS m LEFT JOIN cob ON cob.materia = m.chave LEFT JOIN dq ON dq.item = m.chave "
    "LEFT JOIN v_simulado_materia AS s ON s.sessao = ?1 AND s.materia = m.chave "
    "LEFT JOIN rev ON rev.materia = m.chave LEFT JOIN v_questao_item AS q ON q.chave = m.chave "
    "WHERE m.pai IS NULL AND m.cargo = (SELECT cargo FROM v_escopo) ORDER BY m.ordem";

static bool db_evo_materia_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_EvoMateria *m = row;
    return db_col_line(stmt, 0, arena, &m->key) && db_col_line(stmt, 1, arena, &m->name) &&
           db_col_u32(stmt, 2, &m->topics) && db_col_u32(stmt, 3, &m->done) &&
           db_col_u32(stmt, 4, &m->sim_total) && db_col_u32(stmt, 5, &m->sim_correct) &&
           db_col_u32(stmt, 6, &m->reviewed) && db_col_u32(stmt, 7, &m->bank) &&
           db_col_u32(stmt, 8, &m->bank_done) && m->key.len > 0 && m->done <= m->topics &&
           m->sim_correct <= m->sim_total && m->reviewed <= m->topics && m->bank_done <= m->bank;
}

typedef struct Db_EvoWeekRow {
    Str8 materia;
    Db_EvoWeekPoint point;
} Db_EvoWeekRow;

// As semanas da evolução do acerto (o modo "primeiras" de v_acerto_semana), de ?1 a ?2.
static const char DB_SQL_EVO_SEMANAS[] =
    "SELECT materia, semana, n, certas, amostra_suficiente, count(*) OVER () FROM v_acerto_semana "
    "WHERE modo = 'primeiras' AND semana >= date(?1, '-6 days', 'weekday 1') AND semana <= ?2 "
    "AND materia IS NOT NULL ORDER BY semana, materia_ordem";

static bool db_evo_week_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_EvoWeekRow *r = row;
    bool ok = db_col_line(stmt, 0, arena, &r->materia) &&
              db_column_utf8(stmt, 1, arena, &r->point.week) && db_col_u32(stmt, 2, &r->point.n) &&
              db_col_u32(stmt, 3, &r->point.correct) && r->point.correct <= r->point.n &&
              r->point.n > 0;
    r->point.enough = sqlite3_column_int(stmt, 4) != 0;
    return ok;
}

// Os dias da preparação, de v_consistencia. A carga copia a visão uma vez numa tabela temporária
// (evolucao_dia, que some no ROLLBACK do retrato): os dias, a atividade por semana, o tempo do
// período e a sequência de hoje saem da mesma cópia, sem refazer os dias para cada consulta.
static const char DB_SQL_EVO_COPIA[] =
    "CREATE TEMP TABLE evolucao_dia AS SELECT * FROM v_consistencia";

static const char DB_SQL_EVO_DIAS[] =
    "SELECT data, blocos, blocos_feitos, minutos_previstos, segundos_estudo, questoes_bateria, "
    "questoes_bateria_feitas, respostas, nivel, topicos_marcados, count(*) OVER () FROM "
    "temp.evolucao_dia ORDER BY data";

static bool db_evo_day_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_EvoDay *d = row;
    i32 minutes = 0;
    u32 level = 0;
    bool ok = db_column_utf8(stmt, 0, arena, &d->date) && db_col_u32(stmt, 1, &d->blocks) &&
              db_col_u32(stmt, 2, &d->blocks_done) && db_col_i32(stmt, 3, &minutes) &&
              db_col_i64(stmt, 4, &d->study_seconds) &&
              db_col_u32(stmt, 5, &d->questions_planned) &&
              db_col_u32(stmt, 6, &d->questions_done) && db_col_u32(stmt, 7, &d->answers) &&
              db_col_u32(stmt, 8, &level) && level <= 4 && db_col_u32(stmt, 9, &d->topics) &&
              d->date.len == 10 && d->blocks_done <= d->blocks &&
              d->questions_done <= d->questions_planned;
    d->planned_minutes = minutes;
    d->level = (u8) level;
    return ok;
}

// A consistência no dia ?1 e o tempo de estudo de ?2 a ?1.
static const char DB_SQL_EVO_SEQUENCIA[] =
    "SELECT coalesce((SELECT sequencia_atual FROM temp.evolucao_dia WHERE data = ?1), 0), "
    "coalesce((SELECT melhor_sequencia FROM temp.evolucao_dia WHERE data = ?1), 0), "
    "coalesce((SELECT dias_cumpridos FROM temp.evolucao_dia WHERE data = ?1), 0), "
    "coalesce((SELECT dias_planejados FROM temp.evolucao_dia WHERE data = ?1), 0), "
    "(SELECT coalesce(sum(segundos_estudo), 0) FROM temp.evolucao_dia WHERE data BETWEEN ?2 AND "
    "?1)";

// O relatório mais recente: as observações do último lote, na ordem do arquivo.
static const char DB_SQL_EVO_OBSERVACOES[] =
    "SELECT chave, tipo, data, autor, lote, texto, base, coalesce(acao, ''), coalesce(dia, ''), "
    "escrito_em, coalesce(titulo, ''), coalesce(icone, ''), coalesce(cor, ''), largura, "
    "count(*) OVER () FROM v_observacao WHERE lote_id = (SELECT lote_id FROM "
    "v_observacao ORDER BY escrito_em DESC, importado_em DESC, id DESC LIMIT 1) ORDER BY id "
    "LIMIT 30";

static bool db_evo_observation_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_Observation *o = row;
    return db_col_line(stmt, 0, arena, &o->key) && db_column_utf8(stmt, 1, arena, &o->kind) &&
           db_column_utf8(stmt, 2, arena, &o->date) && db_column_utf8(stmt, 3, arena, &o->author) &&
           db_col_line(stmt, 4, arena, &o->batch) && db_column_utf8(stmt, 5, arena, &o->text) &&
           db_col_line(stmt, 6, arena, &o->base) && db_col_line(stmt, 7, arena, &o->action) &&
           db_column_utf8(stmt, 8, arena, &o->action_day) &&
           db_column_utf8(stmt, 9, arena, &o->written_at) &&
           db_col_line(stmt, 10, arena, &o->title) && db_column_utf8(stmt, 11, arena, &o->icon) &&
           db_column_utf8(stmt, 12, arena, &o->color) &&
           db_column_utf8(stmt, 13, arena, &o->width) && o->key.len > 0 && o->text.len > 0 &&
           o->width.len > 0;
}

// As notas dos simulados entregues do cargo em uso (os 64 últimos), do mais antigo ao mais novo,
// com as discursivas ainda sem correção (a nota parcial).
static const char DB_SQL_EVO_NOTAS[] =
    "SELECT titulo, substr(entregue_em, 1, 10), nota_centesimos, maximo_centesimos, "
    "discursivas_aguardando, count(*) OVER () FROM (SELECT * FROM v_simulado_sessao "
    "ORDER BY entregue_em DESC, sessao DESC LIMIT 64) ORDER BY entregue_em, sessao";

// As notas definitivas de todas as sessões entregues (Db_EvoScoreSummary), na escala de 0 a 10 em
// milésimos, como evo_score_norm (a melhor e a variação vinham só das 64 do gráfico, e a nota
// parcial entrava como definitiva).
static const char DB_SQL_EVO_NOTAS_RESUMO[] =
    "WITH d AS (SELECT entregue_em, sessao, CASE WHEN maximo_centesimos > 0 THEN "
    "(nota_centesimos * 1000 + maximo_centesimos / 2) / maximo_centesimos ELSE nota_centesimos "
    "END AS n FROM v_simulado_sessao WHERE discursivas_aguardando = 0) "
    "SELECT count(*), coalesce(max(n), -1), "
    "coalesce((SELECT n FROM d ORDER BY entregue_em, sessao LIMIT 1), -1), "
    "coalesce((SELECT n FROM d ORDER BY entregue_em DESC, sessao DESC LIMIT 1), -1) FROM d";

static bool db_evo_score_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_EvoScore *s = row;
    return db_col_line(stmt, 0, arena, &s->title) && db_column_utf8(stmt, 1, arena, &s->date) &&
           db_col_i32(stmt, 2, &s->score_cents) && db_col_i32(stmt, 3, &s->max_cents) &&
           db_col_u32(stmt, 4, &s->waiting) && s->date.len == 10 && s->score_cents >= 0 &&
           s->score_cents <= s->max_cents;
}

// O plano de etapas em vigor (Db_EvoStage), na ordem.
static const char DB_SQL_EVO_ETAPAS[] =
    "SELECT etapa, inicio, fim, dias, count(*) OVER () FROM v_etapa_plano ORDER BY ordem";

static bool db_evo_stage_row(sqlite3_stmt *stmt, Arena *arena, void *row)
{
    Db_EvoStage *s = row;
    return db_col_line(stmt, 0, arena, &s->key) && db_column_utf8(stmt, 1, arena, &s->start) &&
           db_column_utf8(stmt, 2, arena, &s->end) && db_col_u32(stmt, 3, &s->days) &&
           s->start.len == 10 && s->end.len == 10 && s->days > 0;
}

// O primeiro valor de texto de `sql` (sem argumentos) em `out`; NULL ou nenhuma linha dão vazio.
static bool db_evo_text(Db_Load *ld, const char *sql, const Str8 *args, u32 arg_count, Str8 *out)
{
    sqlite3_stmt *stmt = db_prepare(ld->conn, ld->temp, sql, ld->context, &ld->message);
    if (stmt == nullptr) {
        return false;
    }
    for (u32 i = 0; i < arg_count; i++) {
        db_bind_text(stmt, (int) i + 1, args[i]);
    }
    int rc = sqlite3_step(stmt);
    bool ok = rc == SQLITE_ROW || rc == SQLITE_DONE || db_load_fail_sqlite(ld, rc);
    if (ok && rc == SQLITE_ROW) {
        ok = db_column_utf8(stmt, 0, ld->arena, out) || db_load_inconsistent(ld, "texto");
    }
    sqlite3_finalize(stmt);
    return ok;
}

// Os números do cabeçalho (brain/API/banco-de-dados.md, "As visões e os indicadores"): a cobertura
// do edital, o acervo do edital inteiro (v_acervo: cada questão uma vez, mesmo ligada a duas
// matérias; com as discursivas, como a aba Questões), as notas revisadas e os simulados entregues.
// As notas usam só a ligação principal e a revisão, pelo índice que as cobre; o tempo do período
// vem de DB_SQL_EVO_SEQUENCIA.
static const char DB_SQL_EVO_NUMEROS[] = DB_SQL_DISC_ACERVO
    "SELECT (SELECT count(*) FROM v_item WHERE topico), "
    "(SELECT count(marcado_em) FROM v_item WHERE topico), "
    "a.questoes + (SELECT count(*) FROM dl), "
    "a.feitas + (SELECT coalesce(sum(feita), 0) FROM dl), (SELECT count(*) FROM nota_item AS p "
    "WHERE p.principal AND p.item > (SELECT cargo FROM v_escopo) || '/' "
    "AND p.item < (SELECT cargo FROM v_escopo) || '0' "
    "AND EXISTS (SELECT 1 FROM resumo_nota AS r WHERE r.nota = p.nota) "
    "AND p.nota NOT IN (SELECT chave FROM nota WHERE excluido_em IS NOT NULL)), "
    "(SELECT coalesce(sum(sessoes), 0) FROM resumo_simulado_dia "
    "WHERE cargo = (SELECT cargo FROM v_escopo)), "
    "(SELECT CAST(valor AS INTEGER) FROM v_personalizacao "
    "WHERE chave = 'meta.consistencia.segundos_cheio' AND alvo = '') FROM v_acervo AS a";

// A última sessão entregue: v_simulado_sessao já filtra o cargo. Repetir o filtro por simulado
// faria buscar a lista inteira de simulados em vez de parar na primeira entrega pelo índice.
static const char DB_SQL_EVO_SIMULADOS[] =
    "SELECT " DB_SQL_SIMULADO_RUN_COLUNAS
    ", count(*) OVER () FROM (SELECT * FROM v_simulado_sessao "
    "ORDER BY entregue_em DESC, sessao DESC LIMIT 1)";

static bool db_evo_load_simulado(Db_Load *ld, Db_Evolution *out, i64 *last)
{
    Db_SimuladoRun *runs = nullptr;
    u32 count = 0;
    if (!db_load_rows(ld, DB_SQL_EVO_SIMULADOS, nullptr, 0, 16, sizeof(Db_SimuladoRun),
                      db_simulado_run_row, "sessões de simulado", (void **) &runs, &count)) {
        return false;
    }
    *last = 0;
    if (count > 0) {
        out->simulado.has = true;
        out->simulado.simulado = runs[0].simulado;
        out->simulado.title = runs[0].title;
        out->simulado.date = str8_prefix(runs[0].delivered_at, 10);
        out->simulado.score_cents = runs[0].score_cents;
        out->simulado.max_cents = runs[0].max_cents;
        out->simulado.min_cents = runs[0].min_cents;
        out->simulado.correct = runs[0].correct;
        out->simulado.total = runs[0].total;
        *last = runs[0].session;
    }
    return true;
}

// As semanas do acerto, com a matéria trocada pelo índice do eixo.
static bool db_evo_load_weeks(Db_Load *ld, Db_Evolution *out, Str8 from)
{
    Str8 args[2] = {from, out->today};
    Db_EvoWeekRow *rows = nullptr;
    u32 count = 0;
    if (!db_load_rows(ld, DB_SQL_EVO_SEMANAS, args, 2, 5, sizeof(Db_EvoWeekRow), db_evo_week_row,
                      "semanas", (void **) &rows, &count)) {
        return false;
    }
    if (count > 0) {
        out->weeks = PUSH_ARRAY(ld->arena, Db_EvoWeekPoint, count);
    }
    for (u32 i = 0; i < count; i++) {
        u32 axis = 0;
        while (axis < out->materia_count && !str8_equal(out->materias[axis].key, rows[i].materia)) {
            axis++;
        }
        if (axis == out->materia_count) {
            continue; // matéria que saiu do cargo: fora do gráfico
        }
        Db_EvoWeekPoint *p = &out->weeks[out->week_count++];
        *p = rows[i].point;
        p->materia = axis;
    }
    return true;
}

bool db_load_evolution(Db *db, Arena *arena, Str8 today, i32 period_days, Db_Evolution *out,
                       Str8 *error)
{
    ASSERT(db != nullptr && arena != nullptr && out != nullptr && error != nullptr);
    ASSERT(period_days >= 0 && period_days <= 3660);
    *out = (Db_Evolution) {};
    Db_Load ld;
    bool ok = db_load_begin(&ld, db, arena, "erro ao ler a evolução", error);
    bool has = false;
    ok = ok && db_load_has_cargo(&ld, &has);
    if (ok && !has) {
        ld.silent = true;
        return db_load_end(&ld, false);
    }
    bool valid = false;
    ok = ok && db_is_valid_time(db->conn, ld.temp, today, false, ld.context, &valid, &ld.message);
    if (ok && !valid) {
        ok = db_fail(ld.temp, &ld.message, "%s: \"%.*s\" não é um dia (AAAA-MM-DD)", ld.context,
                     (int) db_excerpt(today).len, (const char *) db_excerpt(today).data);
    }
    // O período: os `period_days` dias até hoje; em "tudo", desde o começo.
    Str8 from = S8("1900-01-01");
    if (ok && period_days > 0) {
        Str8 args[2] = {today, str8_fmt(ld.temp, "-%d days", period_days - 1)};
        ok = db_evo_text(&ld, "SELECT date(?1, ?2)", args, 2, &from);
    }
    out->today = str8_copy(arena, today);
    out->period_days = period_days;
    out->from = period_days > 0 ? str8_copy(arena, from) : (Str8) {};

    i64 last_session = 0;
    i64 v[7] = {};
    ok = ok && db_evo_scalars(&ld, DB_SQL_EVO_NUMEROS, nullptr, 0, v, 7);
    if (ok) {
        out->coverage.topics = (u32) v[0];
        out->coverage.done = (u32) v[1];
        out->bank = (u32) v[2];
        out->bank_done = (u32) v[3];
        out->totals.notes_reviewed = (u32) v[4];
        out->totals.simulados = (u32) v[5];
        out->full_seconds = v[6];
        ok = (out->coverage.done <= out->coverage.topics && out->bank_done <= out->bank &&
              v[6] >= 1800 && v[6] <= 43200) ||
             db_load_inconsistent(&ld, "números da evolução");
    }
    ok = ok && db_exec(ld.conn, ld.temp, DB_SQL_EVO_COPIA, ld.context, &ld.message);
    Str8 span[2] = {today, from};
    i64 c[5] = {};
    ok = ok && db_evo_scalars(&ld, DB_SQL_EVO_SEQUENCIA, span, 2, c, 5);
    if (ok) {
        out->streak = (u32) c[0];
        out->best_streak = (u32) c[1];
        out->done_days = (u32) c[2];
        out->planned_days = (u32) c[3];
        out->time.seconds = c[4];
        ok = (c[0] >= 0 && c[1] >= c[0] && c[2] >= 0 && c[3] >= c[2] && c[4] >= 0) ||
             db_load_inconsistent(&ld, "consistência");
    }
    ok = ok && db_evo_load_simulado(&ld, out, &last_session);
    Str8 session = str8_fmt(ld.temp, "%lld", (long long) last_session);
    ok = ok &&
         db_load_rows(&ld, DB_SQL_EVO_MATERIAS, &session, 1, 9, sizeof(Db_EvoMateria),
                      db_evo_materia_row, "matérias", (void **) &out->materias,
                      &out->materia_count) &&
         db_evo_load_weeks(&ld, out, from) &&
         db_load_rows(&ld, DB_SQL_EVO_DIAS, nullptr, 0, 10, sizeof(Db_EvoDay), db_evo_day_row,
                      "dias", (void **) &out->days, &out->day_count) &&
         db_load_rows(&ld, DB_SQL_EVO_OBSERVACOES, nullptr, 0, 14, sizeof(Db_Observation),
                      db_evo_observation_row, "observações", (void **) &out->observations,
                      &out->observation_count) &&
         db_load_rows(&ld, DB_SQL_EVO_NOTAS, nullptr, 0, 5, sizeof(Db_EvoScore), db_evo_score_row,
                      "notas dos simulados", (void **) &out->scores, &out->score_count) &&
         db_evo_text(&ld, "SELECT etapa FROM v_etapa", nullptr, 0, &out->stage) &&
         db_load_rows(&ld, DB_SQL_EVO_ETAPAS, nullptr, 0, 4, sizeof(Db_EvoStage), db_evo_stage_row,
                      "plano de etapas", (void **) &out->plan, &out->plan_count);
    i64 sums[4] = {};
    ok = ok && db_evo_scalars(&ld, DB_SQL_EVO_NOTAS_RESUMO, nullptr, 0, sums, 4);
    if (ok) {
        out->score_summary = (Db_EvoScoreSummary) {.count = (u32) sums[0],
                                                   .best = (i32) sums[1],
                                                   .first = (i32) sums[2],
                                                   .last = (i32) sums[3]};
    }
    if (ok && out->day_count > DB_EVO_DAYS_MAX) {
        ok = db_load_inconsistent(&ld, "dias");
    }
    ok = ok && db_evo_text(&ld, "SELECT primeiro_dia FROM v_preparacao", nullptr, 0,
                           &out->preparation_first);
    ok = ok && db_evo_text(&ld,
                           "SELECT e.prova_em FROM cargo AS c JOIN edital AS e ON e.chave = "
                           "c.edital WHERE c.chave = (SELECT cargo FROM v_escopo)",
                           nullptr, 0, &out->exam_date);
    ok = ok && db_evo_text(&ld,
                           "SELECT group_concat(s.value, ',' ORDER BY s.key) FROM v_personalizacao "
                           "AS p, json_each(p.valor) AS s "
                           "WHERE p.chave = 'organizacao.evolucao.secoes' AND p.alvo = ''",
                           nullptr, 0, &out->sections);
    if (!ok) {
        *out = (Db_Evolution) {};
    }
    return db_load_end(&ld, ok);
}
