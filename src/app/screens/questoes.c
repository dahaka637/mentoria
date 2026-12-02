// questoes.c — a aba Questões: o despacho entre a aba (questoes_home.c), o resolver
// (questoes_resolver.c, que serve também à revisão) e o fim da bateria (questoes_fim.c), os pedidos
// que os cliques deixam para o quadro seguinte e o teclado. O contrato com o resto do app é
// app_open_battery (app.h); a ligação com o banco, em app_questoes.c.
//
// Teclado do resolver (docs/design-visual.md, "Questões"): A–E ou 1–5 escolhem (no Certo/Errado,
// C e E, ou 1 e 2); ↑ e ↓ trocam a escolha; X risca a alternativa em foco (o clique direito faz o
// mesmo); Enter responde e, corrigida, vai à próxima; S pula; R marca para revisão; depois de
// responder, 1, 2 e 3 dão a dificuldade (Fácil, Média, Difícil); ← e → andam entre as questões;
// Esc volta. Na capa, Esc sobe um nível do acervo; no fim, R abre a revisão (o resolver, só nas
// erradas e nas marcadas); na revisão, Esc volta ao fim.

// Sai: da revisão, volta ao fim; do resolver e do fim, à aba (ou à tela de origem), que recarrega
// o andamento; na capa, sobe um nível do acervo.
static void quest_leave(App *app)
{
    App_Quest *q = &app->quest;
    if (q->view == APP_QUEST_HOME) {
        q->act = APP_QUEST_ACT_HOME_UP;
        return;
    }
    if (q->view == APP_QUEST_SOLVE && q->reviewing) {
        q->reviewing = false;
        quest_enter(app, APP_QUEST_END);
        return;
    }
    bool other = q->from_other;
    quest_go_home(app);
    if (other) {
        app_navigate(app, q->origin, app_screen_materia(&app->state, q->origin), APP_ENTER_BACK);
    }
}

// Os cliques do quadro anterior e o pedido de app_open_battery, tratados antes da construção.
static void quest_apply_request(App *app)
{
    App_Quest *q = &app->quest;
    App_QuestAct act = q->act;
    q->act = APP_QUEST_ACT_NONE;
    switch (act) {
    case APP_QUEST_ACT_NONE:
        break;
    case APP_QUEST_ACT_ANSWER:
        quest_answer(app);
        break;
    case APP_QUEST_ACT_SKIP:
        quest_next(app);
        break;
    case APP_QUEST_ACT_MARK:
        quest_toggle_marked(app);
        break;
    case APP_QUEST_ACT_NEXT:
        quest_advance(app);
        break;
    case APP_QUEST_ACT_GOTO:
        if (q->view != APP_QUEST_SOLVE) {
            quest_enter(app, APP_QUEST_SOLVE);
        }
        quest_goto(app, (u32) q->act_arg);
        break;
    case APP_QUEST_ACT_DIFFICULTY:
        quest_set_difficulty(app, q->act_arg);
        break;
    case APP_QUEST_ACT_BACK:
        quest_leave(app);
        break;
    case APP_QUEST_ACT_REVIEW:
        quest_open_review(app);
        break;
    case APP_QUEST_ACT_HOME_TAB:
        q->home_tab = (u8) CLAMP(q->act_arg, 0, (i32) APP_QUEST_TAB_COUNT - 1);
        q->nav_materia = -1;
        q->nav_topic = -1;
        q->stale = true;
        q->scroll_top = true;
        break;
    case APP_QUEST_ACT_HOME_MATERIA:
        q->nav_materia = q->act_arg;
        q->nav_topic = -1;
        q->stale = true;
        q->scroll_top = true;
        break;
    case APP_QUEST_ACT_HOME_TOPIC:
        q->nav_topic = q->act_arg;
        q->stale = true;
        q->scroll_top = true;
        break;
    case APP_QUEST_ACT_HOME_UP:
        if (q->nav_topic >= 0) {
            q->nav_topic = -1;
        } else {
            q->nav_materia = -1;
        }
        q->stale = true;
        q->scroll_top = true;
        break;
    case APP_QUEST_ACT_PRACTICE:
        quest_open_practice(app, (u32) MAX(q->act_arg, 0));
        break;
    case APP_QUEST_ACT_RESET:
        quest_reset(app);
        break;
    case APP_QUEST_ACT_RETRY: // o "Tentar de novo" de uma leitura que falhou
        if (q->view == APP_QUEST_END) {
            quest_load_result(app);
        } else {
            u8 key[APP_QUEST_KEY_MAX];
            u8 len = q->key_len;
            memcpy(key, q->key, len); // quest_open reescreve q->key
            quest_open(app, str8(key, len));
        }
        break;
    case APP_QUEST_ACT_OPEN_TOPIC: {
        app->next = app->state;
        if (app_open_topic(app, str8(q->topic, q->topic_len))) {
            app_view_leave(app);
            app->state = app->next;
            app->enter = APP_ENTER_OPEN;
        }
        break;
    }
    }
    disc_apply_request(app);
    disc_draft_tick(app);
    if (q->request_len > 0) {
        u8 key[APP_QUEST_KEY_MAX];
        u8 len = q->request_len;
        memcpy(key, q->request, len);
        q->request_len = 0;
        if (app->state.screen != APP_SCREEN_QUESTOES) {
            app_navigate(app, APP_SCREEN_QUESTOES, -1, APP_ENTER_OPEN);
        }
        quest_open(app, str8(key, len));
        if (q->request_review) {
            if (q->view == APP_QUEST_END) {
                quest_open_review(app);
            }
            q->request_review = false;
        }
    }
}

// ---- Teclado ------------------------------------------------------------------------------------

static bool quest_alt_focused(const App *app, u32 *index)
{
    UI_Id focus = ui_focus_id(app->ui);
    for (u32 i = 0; focus != 0 && i < app->quest.alt_count; i++) {
        if (app->quest.alt_ids[i] == focus) {
            *index = i;
            return true;
        }
    }
    return false;
}

static void quest_choose(App *app, i32 index)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr || question->answered || index < 0 ||
        (u32) index >= quest_choice_count(question)) {
        return;
    }
    q->slots[q->current].chosen = index;
}

static void quest_strike(App *app, u32 index)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr || question->answered ||
        str8_equal(question->format, S8("certo_errado")) || index >= question->alternative_count) {
        return;
    }
    App_QuestSlot *slot = &q->slots[q->current];
    slot->struck ^= (u8) (1u << index);
    if ((slot->struck & (1u << index)) != 0 && slot->chosen == (i32) index) {
        slot->chosen = -1;
    }
}

static bool quest_handle_solve_key(App *app, const InputEvent *event)
{
    App_Quest *q = &app->quest;
    const Db_Question *question = quest_current(q);
    if (question == nullptr) {
        return false;
    }
    bool judge = str8_equal(question->format, S8("certo_errado"));
    Key key = event->key;
    if (key == KEY_P && !q->practice) {
        quest_toggle_pause(app);
        return true;
    }
    if (key == KEY_LEFT || key == KEY_RIGHT) {
        i32 target = (i32) q->current + (key == KEY_RIGHT ? 1 : -1);
        if (target >= 0 && (u32) target < quest_slot_count(q)) {
            quest_goto(app, (u32) target);
        }
        return true;
    }
    if (!question->answered) {
        i32 pick = -1;
        if (key >= KEY_A && key <= KEY_E) {
            i32 letter = (i32) key - (i32) KEY_A;
            if (judge) {
                pick = key == KEY_C ? 0 : (key == KEY_E ? 1 : -1);
            } else {
                pick = letter;
            }
        } else if (key >= KEY_DIGIT_1 && key <= KEY_DIGIT_5) {
            pick = (i32) key - (i32) KEY_DIGIT_1;
        }
        if (pick >= 0) {
            quest_choose(app, pick);
            return true;
        }
        u32 count = quest_choice_count(question);
        if (key == KEY_DOWN || key == KEY_UP) {
            i32 chosen = q->slots[q->current].chosen;
            i32 next = chosen < 0 ? (key == KEY_DOWN ? 0 : (i32) count - 1)
                                  : chosen + (key == KEY_DOWN ? 1 : -1);
            quest_choose(app, CLAMP(next, 0, (i32) count - 1));
            return true;
        }
        u32 focused = 0;
        if (key == KEY_X && quest_alt_focused(app, &focused)) {
            quest_strike(app, focused);
            return true;
        }
        if (key == KEY_S) {
            quest_next(app);
            return true;
        }
        if (key == KEY_ENTER) {
            u32 dummy = 0;
            if (ui_focus_id(app->ui) != 0 && !quest_alt_focused(app, &dummy)) {
                return false; // o foco está num botão: Enter é dele
            }
            quest_answer(app);
            return true;
        }
    } else {
        if (key >= KEY_DIGIT_1 && key <= KEY_DIGIT_3) {
            quest_set_difficulty(app, (i32) key - (i32) KEY_DIGIT_1 + 1);
            return true;
        }
        if (key == KEY_ENTER) {
            u32 dummy = 0;
            if (ui_focus_id(app->ui) != 0 && !quest_alt_focused(app, &dummy)) {
                return false;
            }
            quest_advance(app);
            return true;
        }
    }
    if (key == KEY_R) {
        quest_toggle_marked(app);
        return true;
    }
    return false;
}

// A discursiva mostrada no resolver: com o foco na folha (ou na caixa da curta), as teclas são
// dela; fora, Esc sai da bateria, ← e → andam, S pula, P pausa, e R e 1 a 3 são os da página
// (a bandeira e a dificuldade).
static bool quest_handle_disc_key(App *app, const InputEvent *event)
{
    App_Quest *q = &app->quest;
    if (ui_text_focused(app->ui)) {
        return false;
    }
    Key key = event->key;
    if (key == KEY_ESCAPE) {
        quest_leave(app);
        return true;
    }
    if (key == KEY_P && !q->practice) {
        quest_toggle_pause(app);
        return true;
    }
    if (key == KEY_LEFT || key == KEY_RIGHT) {
        i32 target = (i32) q->current + (key == KEY_RIGHT ? 1 : -1);
        if (target >= 0 && (u32) target < quest_slot_count(q)) {
            quest_goto(app, (u32) target);
        }
        return true;
    }
    if (key == KEY_S && !quest_slot_answered(q, q->current)) {
        quest_next(app);
        return true;
    }
    return disc_handle_key(app, event);
}

static bool questoes_handle_key(App *app, const InputEvent *event)
{
    App_Quest *q = &app->quest;
    if ((event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT)) != 0) {
        return false;
    }
    if (q->view == APP_QUEST_SOLVE && q->battery_ok && quest_disc_slot(q, q->current) != nullptr) {
        return quest_handle_disc_key(app, event);
    }
    if (q->view == APP_QUEST_DISC) {
        return !ui_text_focused(app->ui) && disc_handle_key(app, event);
    }
    if (q->view == APP_QUEST_HOME) {
        if (event->key == KEY_ESCAPE && q->nav_topic >= 0) { // da página do tópico às matérias
            quest_leave(app);
            return true;
        }
        return false;
    }
    if (event->key == KEY_ESCAPE) {
        quest_leave(app);
        return true;
    }
    if (q->view == APP_QUEST_END) {
        if (event->key == KEY_R && q->result_ok && quest_review_total(q) > 0) {
            quest_open_review(app);
            return true;
        }
        return false;
    }
    return q->battery_ok && quest_handle_solve_key(app, event);
}

// Clique direito: risca (ou desfaz o risco) da alternativa sob o ponteiro, antes de responder.
static bool questoes_handle_right_click(App *app, V2 position)
{
    App_Quest *q = &app->quest;
    if (q->view != APP_QUEST_SOLVE || !q->battery_ok) {
        return false;
    }
    for (u32 i = 0; i < q->alt_count; i++) {
        Rect rect = ui_rect(app->ui, q->alt_ids[i]);
        if (!rect_is_empty(rect) && rect_contains(rect, position)) {
            quest_strike(app, i);
            return true;
        }
    }
    return false;
}

// ---- Tela --------------------------------------------------------------------------------------

static void screen_questoes(App *app)
{
    App_Quest *q = &app->quest;
    // Fora do resolver as alternativas do quadro anterior não valem.
    if (q->view != APP_QUEST_SOLVE) {
        q->alt_count = 0;
    }
    switch (q->view) {
    case APP_QUEST_HOME:
        quest_home(app);
        break;
    case APP_QUEST_SOLVE:
        quest_solve(app);
        break;
    case APP_QUEST_END:
        quest_end(app);
        break;
    case APP_QUEST_DISC:
        disc_page(app);
        break;
    }
}

// ---- Ganchos da tela (App_ScreenInfo) ----------------------------------------------------------

// O passo de dados: a capa relê quando uma questão ou bateria mudou, depois das ações da aba que
// mudam o andamento (q->stale) e, ao entrar, se a leitura de antes falhou; a bateria aberta fica
// como está.
static void questoes_load(App *app, bool entering, bool stale)
{
    App_Quest *q = &app->quest;
    App_Disc *d = &app->disc;
    bool retry = entering && q->home_error.len > 0;
    if (q->view == APP_QUEST_HOME && (!q->home_loaded || q->stale || stale || retry)) {
        quest_load_home(app);
    }
    // A discursiva aberta (a página dela, ou dentro do resolver): a correção que o agente
    // importou aparece sozinha (a mostrada fica a mesma; a escrita em curso não muda).
    if ((q->view == APP_QUEST_DISC || d->embedded) && disc_is_open(d) && (stale || d->stale)) {
        disc_reload(app, d->answer_id);
        q->stale = true;
    }
    // A bateria aberta, com as questões que outro processo mudou (o agente reescreveu uma).
    if (q->view == APP_QUEST_SOLVE && q->battery_ok && stale) {
        quest_reload_battery(app);
    }
    // As discursivas da bateria aberta (a tira e as contas do rodapé e do fim).
    if (q->view != APP_QUEST_HOME && q->battery_ok && (stale || q->discs_stale)) {
        quest_load_discs(app);
        if (q->view == APP_QUEST_END) {
            quest_load_result(app);
        }
    }
}

static bool questoes_input(App *app, const InputEvent *event)
{
    if (event->kind == INPUT_EVENT_MOUSE_DOWN) {
        return questoes_handle_right_click(app, event->position); // riscar uma alternativa
    }
    return event->kind == INPUT_EVENT_KEY_DOWN && questoes_handle_key(app, event);
}

// O edital relido: a capa relê (o acervo segue as matérias novas); outro edital fecha a bateria,
// que era dele, e volta à capa.
static void questoes_invalidate(App *app, const i32 *map, u32 old_count, bool switched)
{
    (void) map;
    (void) old_count;
    App_Quest *q = &app->quest;
    q->stale = true;
    app->disc.stale = true;
    if (switched) {
        disc_close(app);
        quest_close_battery(app);
        q->view = APP_QUEST_HOME;
        q->reviewing = false;
        q->from_other = false;
        q->nav_materia = -1;
        q->nav_topic = -1;
        q->scroll_top = true;
    }
}

static void questoes_destroy(App *app)
{
    disc_destroy(app);
    quest_destroy(app);
}
