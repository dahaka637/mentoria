// cronograma_teclado.c — o teclado do Cronograma, tratado antes da UI com a tabela de linhas do
// quadro anterior (App.crono_rows), como a árvore da matéria: Ctrl+←/→ e Esc trocam o dia; na
// faixa da semana, setas, Home, End e PgUp/PgDn; no plano, ↑ ↓ Home End ← → (a conclusão é
// automática: não há tecla de concluir)
// (docs/design-visual.md, "Cronograma › Teclado"). As linhas do plano são o cabeçalho de cada
// bloco e os links "No edital" do bloco aberto.

static void crono_focus_row(App *app, u32 index)
{
    app->crono_stop = app->crono_rows[index];
    app->crono_stop_set = true;
    ui_focus_set(app->ui, app->crono_rows[index].id, true);
}

// Teclas com o foco numa linha do plano. Devolve true se a tecla foi usada.
static bool crono_plan_key(App *app, u32 current, Key key, u32 mods)
{
    const App_CronoRow row = app->crono_rows[current];
    Db_CronoDay *day = app_crono_day(app, app->crono_day);
    if (day == nullptr || row.block >= day->block_count) {
        return false;
    }
    Db_CronoBlock *block = &day->blocks[row.block];
    if (mods != 0) {
        return false;
    }
    u32 count = app->crono_row_count;
    switch (key) {
    case KEY_UP:
        if (current > 0) {
            crono_focus_row(app, current - 1);
        }
        return true;
    case KEY_DOWN:
        if (current + 1 < count) {
            crono_focus_row(app, current + 1);
        }
        return true;
    case KEY_HOME:
        crono_focus_row(app, 0);
        return true;
    case KEY_END:
        crono_focus_row(app, count - 1);
        return true;
    case KEY_RIGHT:
        if (row.kind == APP_CRONO_ROW_HEAD) {
            if (!crono_is_open(app, app->crono_day, block)) {
                crono_toggle(app, row.block, row.id);
            } else if (current + 1 < count && app->crono_rows[current + 1].block == row.block &&
                       app->crono_rows[current + 1].kind != APP_CRONO_ROW_HEAD) {
                crono_focus_row(app, current + 1);
            }
        }
        return true;
    case KEY_LEFT:
        if (row.kind == APP_CRONO_ROW_HEAD) {
            if (crono_is_open(app, app->crono_day, block)) {
                crono_toggle(app, row.block, row.id);
            }
        } else {
            for (u32 i = current; i-- > 0;) {
                if (app->crono_rows[i].kind == APP_CRONO_ROW_HEAD &&
                    app->crono_rows[i].block == row.block) {
                    crono_focus_row(app, i);
                    break;
                }
            }
        }
        return true;
    default:
        return false;
    }
}

// Teclado do Cronograma, antes da UI. Devolve true se a tecla foi usada (e sai da entrada que a UI
// vê).
static bool cronograma_handle_key(App *app, const InputEvent *event)
{
    if (!app->crono_started) {
        return false;
    }
    u32 mods = event->mods & (MOD_CTRL | MOD_ALT | MOD_SUPER | MOD_SHIFT);
    Key key = event->key;
    if (mods == MOD_CTRL && (key == KEY_LEFT || key == KEY_RIGHT)) {
        // Com qualquer foco; não entra no histórico de voltar e avançar.
        crono_go_to(app, app->crono_day + (key == KEY_LEFT ? -1 : 1), !event->repeat);
        return true;
    }
    if (mods == 0 && key == KEY_ESCAPE && app->crono_day != app->today) {
        crono_go_to(app, app->today, true); // em hoje, Esc chega à UI e tira o foco
        return true;
    }
    UI_Id focused = ui_focus_id(app->ui);
    if (focused == 0) {
        return false;
    }
    if (focused == app->crono_strip_id && mods == 0) {
        i64 day = app->crono_day;
        i64 monday = app_week_of(day);
        switch (key) {
        case KEY_LEFT:
            day -= 1;
            break;
        case KEY_RIGHT:
            day += 1;
            break;
        case KEY_HOME:
            day = monday;
            break;
        case KEY_END:
            day = monday + 6;
            break;
        case KEY_PAGE_UP:
            day -= 7;
            break;
        case KEY_PAGE_DOWN:
            day += 7;
            break;
        default:
            return false;
        }
        // Com a tecla em repetição, o plano troca sem animar: só a primeira troca anima.
        crono_go_to(app, day, !event->repeat);
        return true;
    }
    for (u32 i = 0; i < app->crono_row_count; i++) {
        if (app->crono_rows[i].id == focused) {
            return crono_plan_key(app, i, key, mods);
        }
    }
    return false;
}
