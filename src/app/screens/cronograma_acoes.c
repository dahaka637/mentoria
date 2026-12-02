// cronograma_acoes.c — o que o dono faz num plano: trocar de dia, abrir e recolher um bloco, abrir
// um tópico no Edital (a conclusão de um bloco é automática: migração 39). Cada ação é chamada pelo
// clique (durante a construção) ou pelo teclado (antes da UI) e muda só o estado, nunca o desenho.

static f32 crono_body_height(App *app, i64 day, const Db_CronoBlock *block);

// Troca o dia escolhido. `animate`: o plano novo entra de lado (o lado de onde vem).
static void crono_go_to(App *app, i64 day, bool animate)
{
    if (day == app->crono_day) {
        return;
    }
    app->crono_slide = animate ? (day > app->crono_day ? 1 : -1) : 0;
    app->crono_day = day;
    app->crono_stop_set = false;
    app->crono_row_count = 0; // as linhas eram do dia anterior
}

// Abre ou recolhe o bloco `index` do dia escolhido, de cabeçalho `head` (clique, Enter, ← e →). Ao
// abrir, se o fim do corpo cairia abaixo da janela, a página rola junto o mínimo necessário, sem
// levar o cabeçalho acima do topo (como o grupo do Edital).
static void crono_toggle(App *app, u32 index, UI_Id head)
{
    Db_CronoDay *day = app_crono_day(app, app->crono_day);
    if (day == nullptr || index >= day->block_count) {
        return;
    }
    const Db_CronoBlock *block = &day->blocks[index];
    bool open = !crono_is_open(app, app->crono_day, block);
    crono_set_open(app, app->crono_day, block, open);
    if (!open || app->content_id == 0) {
        return;
    }
    f32 body = crono_body_height(app, app->crono_day, block);
    Rect rect = ui_rect(app->ui, head);
    UI_Scroll scroll = ui_scroll(app->ui, app->content_id);
    if (rect_is_empty(rect) || rect_is_empty(scroll.view)) {
        return;
    }
    f32 top = rect.y0 - scroll.view.y0 + scroll.offset; // no conteúdo, em px
    f32 bottom = rect.y1 - scroll.view.y0 + scroll.offset + body * app->scale;
    f32 view = rect_height(scroll.view);
    if (bottom > scroll.target + view) {
        ui_scroll_to(app->ui, app->content_id, MIN(top, bottom - view),
                     app_reveal_motion(true, body));
    }
}

// Abre o tópico no Edital (app_open_topic); o voltar diz "Cronograma" e volta a este dia.
static void crono_open_topic(App *app, const Db_CronoTopic *topic)
{
    if (app_open_topic(app, topic->key)) {
        app->next.from_crono = true;
    }
}
