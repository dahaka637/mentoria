// ui_input.c — interação, resolvida em ui_begin com os alvos do último layout: eventos em
// ordem (hover, clique, foco pelo teclado, roda, teclas de rolagem, arraste e cliques na barra
// de rolagem, camadas). O que é do nó com foco (texto, teclas de edição, cliques num campo de
// texto) e as teclas que a UI não usa entram numa fila que a construção consome (ui_field.c).

// Alvo mais acima que contém `point` (os alvos estão na ordem de desenho).
static const UI_Hit *ui_hit_test(const UI_State *ui, V2 point)
{
    for (u32 i = ui->hit_count; i > 0; i--) {
        const UI_Hit *hit = &ui->hits[i - 1];
        if (rect_contains(hit->rect, point)) {
            return hit;
        }
    }
    return nullptr;
}

// Alvo do nó clicável habilitado sob o mouse. Durante o arraste do polegar, nenhum: o mouse é
// dele.
static const UI_Hit *ui_hover_hit(const UI_State *ui)
{
    if (!ui->mouse_inside || ui->drag_id != 0) {
        return nullptr;
    }
    const UI_Hit *hit = ui_hit_test(ui, ui->mouse);
    return hit != nullptr && hit->kind == UI_HIT_NODE ? hit : nullptr;
}

static UI_Id ui_hover_resolve(const UI_State *ui)
{
    const UI_Hit *hit = ui_hover_hit(ui);
    return hit != nullptr ? hit->id : 0;
}

// Tipo de campo de texto do nó `id` no último quadro (UI_FIELD_NONE se não é campo).
static u8 ui_field_kind(const UI_State *ui, UI_Id id)
{
    const UI_CacheEntry *entry = id != 0 ? ui_cache_find(ui, id) : nullptr;
    return entry != nullptr ? entry->field : UI_FIELD_NONE;
}

static void ui_field_event_push(UI_State *ui, UI_FieldEvent event)
{
    ASSERT(ui->field_event_count < ui->field_event_capacity);
    ui->field_events[ui->field_event_count++] = event;
}

// Posição de `id` na ordem do Tab do último layout.
static bool ui_focus_find(const UI_State *ui, UI_Id id, u32 *index)
{
    for (u32 i = 0; i < ui->focus_order_count; i++) {
        if (id != 0 && ui->focus_order[i] == id) {
            if (index != nullptr) {
                *index = i;
            }
            return true;
        }
    }
    return false;
}

// Tab e Shift+Tab: o foco vem do teclado, com anel (e o nó é trazido para a área visível).
static void ui_focus_move(UI_State *ui, bool backward)
{
    u32 count = ui->focus_order_count;
    if (count == 0) {
        return;
    }
    u32 index = 0;
    u32 next = 0;
    if (ui_focus_find(ui, ui->focus_id, &index)) {
        next = backward ? (index + count - 1) % count : (index + 1) % count;
    } else {
        next = backward ? count - 1 : 0;
    }
    ui_focus_change(ui, ui->focus_order[next], true);
}

// ---- Rolagem ---------------------------------------------------------------------------------

// Rolagem máxima do contêiner no último layout.
static f32 ui_entry_max_scroll(const UI_CacheEntry *entry)
{
    return ui_scroll_limit(entry->content_height, rect_height(entry->clip));
}

// Onde a rolagem vai parar, dentro do conteúdo do último layout.
static f32 ui_entry_scroll_target(const UI_CacheEntry *entry)
{
    return f32_clamp(entry->scroll_tween.to, 0.0f, ui_entry_max_scroll(entry));
}

static void ui_scrollbar_press(UI_State *ui, UI_Id id, f32 y)
{
    UI_CacheEntry *entry = ui_cache_find(ui, id);
    UI_Scrollbar bar = {0};
    if (entry == nullptr || !ui_scrollbar_layout(ui, entry, &bar)) {
        return;
    }
    entry->thumb_active_us = ui->now_us;
    if (y >= bar.thumb.y0 && y < bar.thumb.y1) {
        ui->drag_id = id;
        ui->drag_origin_mouse_y = y;
        ui->drag_origin_scroll = entry->scroll;
    } else {
        // Clique no trilho: uma página na direção do clique, como PgUp/PgDn.
        f32 page = rect_height(entry->clip) * UI_PAGE_FRACTION;
        f32 target = ui_entry_scroll_target(entry) + (y < bar.thumb.y0 ? -page : page);
        ui_scroll_animate(ui, entry, f32_clamp(target, 0.0f, bar.max_scroll),
                          ui_motion(UI_DURATION_MEDIUM));
    }
}

// O polegar acompanha o mouse, na hora: deslocamento do mouse × (rolagem máxima / percurso).
static void ui_scrollbar_drag(UI_State *ui, f32 y)
{
    UI_CacheEntry *entry = ui_cache_find(ui, ui->drag_id);
    UI_Scrollbar bar = {0};
    if (entry == nullptr || !ui_scrollbar_layout(ui, entry, &bar)) {
        ui->drag_id = 0; // o contêiner sumiu ou deixou de rolar
        return;
    }
    if (bar.travel <= 0.0f || !isfinite(y)) {
        return;
    }
    f32 scroll =
        ui->drag_origin_scroll + (y - ui->drag_origin_mouse_y) * bar.max_scroll / bar.travel;
    entry->scroll = f32_clamp(scroll, 0.0f, bar.max_scroll);
    ui_tween_set(&entry->scroll_tween, entry->scroll);
    entry->thumb_active_us = ui->now_us;
}

// Rola o contêiner mais interno sob o mouse que ainda tem para onde rolar na direção pedida.
// O alvo acumula os passos; a roda de passos anima até ele a partir da posição atual, e as
// frações de linha (touchpad, roda de alta resolução) valem na hora, inclusive sobre um passo
// em curso (a animação inteira anda junto, sem salto).
static void ui_mouse_wheel(UI_State *ui, V2 position, f32 lines)
{
    if (ui->drag_id != 0 || !isfinite(lines) || lines == 0.0f) {
        return;
    }
    f32 delta = -lines * UI_WHEEL_STEP_DP * ui->scale; // > 0: o conteúdo sobe
    bool stepped = lines == truncf(lines);
    for (u32 i = ui->scroll_target_count; i > 0; i--) {
        const UI_ScrollTarget *target = &ui->scroll_targets[i - 1];
        if (!rect_contains(target->rect, position)) {
            continue;
        }
        UI_CacheEntry *entry = ui_cache_find(ui, target->id);
        if (entry == nullptr) {
            continue;
        }
        f32 max_scroll = ui_entry_max_scroll(entry);
        f32 current = ui_entry_scroll_target(entry);
        bool can_scroll = delta > 0.0f ? current < max_scroll : current > 0.0f;
        if (!can_scroll) {
            continue;
        }
        f32 next = f32_clamp(current + delta, 0.0f, max_scroll);
        if (stepped) {
            ui_scroll_animate(ui, entry, next, ui_motion(UI_DURATION_SHORT));
        } else {
            UI_Tween *tween = &entry->scroll_tween;
            tween->from += next - tween->to;
            tween->to = next;
        }
        entry->thumb_active_us = ui->now_us;
        return;
    }
}

// Contêiner que as teclas de rolagem movem: o mais interno com excesso que contém o centro do
// nó com foco; sem foco (ou com o foco fora deles), o de maior área visível com excesso.
static UI_CacheEntry *ui_keyboard_scroll_target(const UI_State *ui)
{
    const UI_CacheEntry *focused = ui->focus_id != 0 ? ui_cache_find(ui, ui->focus_id) : nullptr;
    if (focused != nullptr) {
        V2 center = v2((focused->rect.x0 + focused->rect.x1) * 0.5f,
                       (focused->rect.y0 + focused->rect.y1) * 0.5f);
        for (u32 i = ui->scroll_target_count; i > 0; i--) {
            const UI_ScrollTarget *target = &ui->scroll_targets[i - 1];
            UI_CacheEntry *entry = ui_cache_find(ui, target->id);
            if (entry != nullptr && rect_contains(target->rect, center) &&
                ui_entry_max_scroll(entry) > 0.0f) {
                return entry;
            }
        }
    }
    UI_CacheEntry *largest = nullptr;
    f32 largest_area = 0.0f;
    for (u32 i = 0; i < ui->scroll_target_count; i++) {
        const UI_ScrollTarget *target = &ui->scroll_targets[i];
        UI_CacheEntry *entry = ui_cache_find(ui, target->id);
        f32 area = rect_width(target->rect) * rect_height(target->rect);
        if (entry != nullptr && ui_entry_max_scroll(entry) > 0.0f && area > largest_area) {
            largest = entry;
            largest_area = area;
        }
    }
    return largest;
}

static void ui_keyboard_scroll(UI_State *ui, Key key)
{
    UI_CacheEntry *entry = ui_keyboard_scroll_target(ui);
    if (entry == nullptr) {
        return;
    }
    f32 max_scroll = ui_entry_max_scroll(entry);
    f32 page = rect_height(entry->clip) * UI_PAGE_FRACTION;
    f32 target = ui_entry_scroll_target(entry);
    switch (key) {
    case KEY_PAGE_UP:
        target -= page;
        break;
    case KEY_PAGE_DOWN:
        target += page;
        break;
    case KEY_HOME:
        target = 0.0f;
        break;
    case KEY_END:
        target = max_scroll;
        break;
    default:
        UNREACHABLE();
    }
    ui_scroll_animate(ui, entry, f32_clamp(target, 0.0f, max_scroll),
                      ui_motion(UI_DURATION_MEDIUM));
    entry->thumb_active_us = ui->now_us;
}

// ---- Botão esquerdo -----------------------------------------------------------------------

static void ui_mouse_down(UI_State *ui, const InputEvent *event)
{
    V2 position = event->position;
    // Popover aberto: um clique fora dele fecha só ele, e o clique não passa adiante.
    if (ui->popover_id != 0 && !rect_contains(ui->popover_rect, position)) {
        ui->popover_dismissed_id = ui->popover_id;
        ui->popover_id = 0;
        ui->active_id = 0;
        return;
    }
    const UI_Hit *hit = ui_hit_test(ui, position);
    if (hit != nullptr && hit->kind == UI_HIT_SCROLLBAR) {
        ui->active_id = 0;
        ui_scrollbar_press(ui, hit->id, position.y); // a barra não mexe no foco
        return;
    }
    if (hit != nullptr && hit->kind == UI_HIT_SCRIM) {
        ui->active_id = hit->id; // o véu não mexe no foco (que fica dentro do modal)
        return;
    }
    bool on_node = hit != nullptr && hit->kind == UI_HIT_NODE;
    ui->active_id = on_node ? hit->id : 0;
    // Clicar num focável dá foco a ele sem o anel; clicar em qualquer outro lugar tira o foco,
    // menos dentro do popover aberto (a lista de um combobox: o foco fica no campo dele).
    bool in_popover = ui->popover_id != 0;
    bool keep = on_node && hit->keep_focus && !hit->focusable;
    if (!keep && (!in_popover || (on_node && hit->focusable))) {
        ui_focus_change(ui, on_node && hit->focusable ? hit->id : 0, false);
    }
    if (on_node && ui_field_kind(ui, hit->id) != UI_FIELD_NONE) {
        // Duplo clique: no mesmo campo, perto e logo depois do anterior.
        f32 near = UI_DOUBLE_CLICK_DP * ui->scale;
        V2 delta = v2_sub(position, ui->press_position);
        bool again = hit->id == ui->press_id && ui->now_us - ui->press_us <= UI_DOUBLE_CLICK_US &&
                     delta.x * delta.x + delta.y * delta.y <= near * near;
        ui->press_clicks = again ? ui->press_clicks + 1 : 1;
        ui->press_id = hit->id;
        ui->press_us = ui->now_us;
        ui->press_position = position;
        ui_field_event_push(ui, (UI_FieldEvent) {.kind = UI_FIELD_EVENT_PRESS,
                                                 .id = hit->id,
                                                 .mods = event->mods,
                                                 .clicks = ui->press_clicks,
                                                 .position = position});
    }
}

static void ui_mouse_up(UI_State *ui, V2 position)
{
    if (ui->drag_id != 0) {
        ui->drag_id = 0;
        return;
    }
    if (ui->active_id == 0) {
        return;
    }
    // Clique: soltar sobre o mesmo nó (ou o mesmo véu) em que o botão foi pressionado.
    const UI_Hit *hit = ui_hit_test(ui, position);
    if (hit != nullptr && (hit->kind == UI_HIT_NODE || hit->kind == UI_HIT_SCRIM) &&
        hit->id == ui->active_id) {
        ui->clicked_id = hit->id;
    }
    ui->active_id = 0;
}

// ---- Teclado ------------------------------------------------------------------------------

// Esc: fecha o popover aberto; senão, com um modal aberto, é dele; senão, tira o foco.
static void ui_escape(UI_State *ui)
{
    if (ui->popover_id != 0) {
        ui->popover_escape_id = ui->popover_id;
        ui->popover_id = 0;
    } else if (ui->modal_open) {
        ui->modal_escape = true;
    } else {
        ui_focus_change(ui, 0, false);
    }
}

// As teclas da UI (ui.h, "Teclado e precedência"). O app que quer outra função para alguma
// delas tira o evento da entrada antes de ui_begin. As que a UI não usa, e todas as de um campo
// de texto com foco (menos Tab e Esc), vão para a fila do nó com foco.
static void ui_key_down(UI_State *ui, const InputEvent *event)
{
    constexpr u32 shortcut_mods = MOD_CTRL | MOD_ALT | MOD_SUPER;
    u32 mods = event->mods & (shortcut_mods | MOD_SHIFT);
    bool plain = (mods & shortcut_mods) == 0;
    UI_FieldEvent pending = {
        .kind = UI_FIELD_EVENT_KEY, .key = event->key, .mods = mods, .id = ui->focus_id};
    if (plain && event->key == KEY_TAB) {
        ui_focus_move(ui, (event->mods & MOD_SHIFT) != 0);
        return;
    }
    if (plain && event->key == KEY_ESCAPE) {
        ui_escape(ui);
        return;
    }
    // Num campo de texto, as teclas são de edição (Enter, Espaço, Home, End inclusive).
    // Com Ctrl, Alt ou Super, fora de um campo, a tecla é atalho do app, não navegação: a UI só
    // a guarda para ui_key_take.
    const UI_CacheEntry *focused = ui->focus_id != 0 ? ui_cache_find(ui, ui->focus_id) : nullptr;
    bool home_end = focused != nullptr && focused->home_end &&
                    (event->key == KEY_HOME || event->key == KEY_END);
    if (!plain || ui_field_kind(ui, ui->focus_id) != UI_FIELD_NONE || home_end) {
        if (ui->focus_id != 0) {
            ui_field_event_push(ui, pending);
        }
        return;
    }
    switch (event->key) {
    case KEY_TAB:
    case KEY_ESCAPE:
        UNREACHABLE();
    case KEY_ENTER:
    case KEY_SPACE:
        // Equivale a um clique; a repetição da tecla segurada não clica de novo.
        if (!event->repeat && ui_focus_find(ui, ui->focus_id, nullptr)) {
            ui->clicked_id = ui->focus_id;
        }
        break;
    case KEY_PAGE_UP:
    case KEY_PAGE_DOWN:
    case KEY_HOME:
    case KEY_END:
        ui_keyboard_scroll(ui, event->key);
        break;
    default:
        if (ui->focus_id != 0) {
            ui_field_event_push(ui, pending); // setas, letras: para ui_key_take
        }
        break;
    }
}

// Texto digitado, colado ou em composição: só vale para um campo de texto com foco.
static void ui_text_event(UI_State *ui, const InputEvent *event)
{
    if (ui_field_kind(ui, ui->focus_id) == UI_FIELD_NONE) {
        return;
    }
    UI_FieldEventKind kind = UI_FIELD_EVENT_TEXT;
    if (event->kind == INPUT_EVENT_PASTE) {
        kind = UI_FIELD_EVENT_PASTE;
    } else if (event->kind == INPUT_EVENT_TEXT_EDITING) {
        kind = UI_FIELD_EVENT_COMPOSE;
    }
    ui_field_event_push(ui,
                        (UI_FieldEvent) {.kind = kind, .id = ui->focus_id, .text = event->text});
}

// ---- Quadro ---------------------------------------------------------------------------------

// Um clique por quadro: dois cliques completos no mesmo quadro (só com quadros muito lentos)
// contam como o último, já que UI_Signal.clicked é um bool.
static void ui_input_process(UI_State *ui, const Input *input)
{
    ui->clicked_id = 0;
    ui->field_events = PUSH_ARRAY_NO_ZERO(ui->frame_arena, UI_FieldEvent, input->event_count);
    ui->field_event_count = 0;
    ui->field_event_capacity = input->event_count;
    for (u32 i = 0; i < input->event_count; i++) {
        const InputEvent *event = &input->events[i];
        switch (event->kind) {
        case INPUT_EVENT_MOUSE_MOVE:
            if (ui->drag_id != 0) {
                ui_scrollbar_drag(ui, event->position.y);
            } else if (ui->active_id != 0 && ui_field_kind(ui, ui->active_id) != UI_FIELD_NONE) {
                ui_field_event_push(ui, (UI_FieldEvent) {.kind = UI_FIELD_EVENT_DRAG,
                                                         .id = ui->active_id,
                                                         .position = event->position});
            }
            break;
        case INPUT_EVENT_MOUSE_DOWN:
            if (event->button == MOUSE_BUTTON_LEFT) {
                ui_mouse_down(ui, event);
            }
            break;
        case INPUT_EVENT_MOUSE_UP:
            if (event->button == MOUSE_BUTTON_LEFT) {
                ui_mouse_up(ui, event->position);
            }
            break;
        case INPUT_EVENT_MOUSE_WHEEL:
            ui_mouse_wheel(ui, event->position, event->wheel.y);
            break;
        case INPUT_EVENT_KEY_DOWN:
            ui_key_down(ui, event);
            break;
        case INPUT_EVENT_TEXT:
        case INPUT_EVENT_TEXT_EDITING:
        case INPUT_EVENT_PASTE:
            ui_text_event(ui, event);
            break;
        case INPUT_EVENT_KEY_UP:
        case INPUT_EVENT_MOUSE_LEAVE:
        case INPUT_EVENT_FOCUS_GAINED:
            break;
        }
    }
    // O estado final manda: um botão solto sem evento (fora da janela, janela sem foco) não
    // deixa nada pressionado nem arrastando.
    if ((input->mouse_buttons & (1u << MOUSE_BUTTON_LEFT)) == 0) {
        ui->active_id = 0;
        ui->drag_id = 0;
    }
    ui->mouse = input->mouse_position;
    ui->mouse_inside = input->mouse_inside;
    ui->hover_id = ui_hover_resolve(ui);
}
