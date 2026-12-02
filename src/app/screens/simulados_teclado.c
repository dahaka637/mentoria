// simulados_teclado.c — Simulados: o teclado. Na prova (uma página com todas as questões), as
// teclas valem para a questão do teclado, a última em que o dono mexeu: 1–5 e A–E marcam a opção
// (no certo/errado, 1 e 2, C e E), ← e → vão à anterior e à seguinte (Home e End à primeira e à
// última), rolando a página até ela, M marca para revisar, Delete limpa a resposta, Ctrl+Enter
// desce ao gabarito e pede a confirmação (de novo, confirma) e Esc a desfaz. No resultado, Esc
// volta à lista; na revisão, ao topo do resultado.

// O índice da opção que a tecla de letra ou de algarismo escolhe na questão do teclado; -1 =
// nenhum.
static i32 sim_key_option(const App_Sim *s, Key key)
{
    const Db_SimuladoItem *item = sim_item(s);
    if (item == nullptr) {
        return -1;
    }
    bool certo_errado = sim_option_count(&item->question) == 2 &&
                        str8_equal(item->question.format, S8("certo_errado"));
    i32 index = -1;
    if (key >= KEY_DIGIT_1 && key <= KEY_DIGIT_5) {
        index = (i32) key - (i32) KEY_DIGIT_1;
    } else if (certo_errado && key == KEY_C) {
        index = 0;
    } else if (certo_errado && key == KEY_E) {
        index = 1;
    } else if (!certo_errado && key >= KEY_A && key <= KEY_E) {
        index = (i32) key - (i32) KEY_A;
    }
    return index >= 0 && (u32) index < sim_option_count(&item->question) ? index : -1;
}

// Trata a tecla na aba Simulados; devolve true se a usou.
static bool simulados_handle_key(App *app, const InputEvent *event)
{
    App_Sim *s = &app->sim;
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    Key key = event->key;
    switch (s->view) {
    case APP_SIM_PROVA:
        // A discursiva aberta: com o foco na folha, as teclas são dela; fora, Esc volta à prova, P
        // pausa, e R e 1 a 3 são os da página (a bandeira e a dificuldade).
        if (s->essay_slot > 0 && app->disc.exam) {
            if (ui_text_focused(app->ui)) {
                return false;
            }
            if (mods == 0 && key == KEY_ESCAPE) {
                s->pending_essay = -1;
                return true;
            }
            if (mods == 0 && key == KEY_P) {
                simulados_toggle_pause(app);
                return true;
            }
            return mods == 0 && key != KEY_ESCAPE && disc_handle_key(app, event);
        }
        // P pausa e continua; pausada, a prova não recebe outras teclas (as questões sumiram).
        if (mods == 0 && key == KEY_P) {
            simulados_toggle_pause(app);
            return true;
        }
        if (s->paused_s > 0) {
            return mods == 0 && key != KEY_ESCAPE && key != KEY_TAB;
        }
        if (mods == MOD_CTRL && key == KEY_ENTER) {
            if (event->repeat) {
                return true;
            }
            if (s->confirm) {
                simulados_deliver(app, false);
            } else {
                s->confirm = true;
                s->focus_keep = true;
                s->scroll_gabarito = true;
            }
            return true;
        }
        if (mods != 0) {
            return false;
        }
        if (key == KEY_ESCAPE && s->confirm) {
            s->confirm = false;
            return true;
        }
        if (key == KEY_LEFT || key == KEY_RIGHT) {
            simulados_step(app, key == KEY_LEFT ? -1 : +1);
            return true;
        }
        if (key == KEY_HOME || key == KEY_END) {
            simulados_goto(app, key == KEY_HOME ? 0u : sim_session(s)->item_count - 1u);
            return true;
        }
        if (key == KEY_M) {
            if (!event->repeat) {
                simulados_flag(app);
            }
            return true;
        }
        if (key == KEY_DELETE || key == KEY_BACKSPACE) {
            simulados_clear_answer(app);
            return true;
        }
        if (sim_key_option(s, key) >= 0) {
            if (!event->repeat) {
                simulados_answer(app, (u32) sim_key_option(s, key));
            }
            return true;
        }
        return false;
    case APP_SIM_REVIEW:
        if (mods == 0 && key == KEY_ESCAPE) {
            sim_set_view(app, APP_SIM_RESULT);
            return true;
        }
        return false;
    case APP_SIM_RESULT:
        if (mods == 0 && key == KEY_ESCAPE) {
            if (app->state.from_crono) {
                app_go_back(app, app_focus_visible(app), true);
            } else {
                sim_set_view(app, APP_SIM_LIST);
            }
            return true;
        }
        return false;
    case APP_SIM_LIST:
        // Aberta pelo Cronograma (o cartão de um simulado), Esc volta para lá; com a busca em uso,
        // o Esc é dela (app_search_field).
        if (mods == 0 && key == KEY_ESCAPE && app->state.from_crono && !s->search.was_focused &&
            app_search_text(&s->search).len == 0) {
            app_go_back(app, app_focus_visible(app), true);
            return true;
        }
        return false;
    }
    return false;
}
