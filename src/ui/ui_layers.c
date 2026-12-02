// ui_layers.c — camadas sobre a interface (ver ui.h, "Camadas"): o modal (véu na janela inteira,
// caixa, foco preso, Esc e clique no véu sinalizados) e o popover (ancorado num retângulo,
// embaixo ou em cima dele, fechado por clique fora ou Esc).
//
// As duas são montadas como filhas flutuantes da raiz, de onde quer que o app as declare (um
// "portal"): cobrem a janela inteira sem herdar o fade, o deslocamento nem os recortes da tela
// que as abriu, e ficam por cima de tudo o que foi construído antes delas. Os nós de dentro
// ficam marcados (UI_Node.in_modal): com um modal aberto, só eles entram na ordem do Tab e nos
// roláveis da roda; o véu cobre o resto para o mouse.

static void ui_portal_begin(UI_State *ui)
{
    ASSERT(ui != nullptr && ui->in_frame && "camada fora de ui_begin/ui_end");
    ASSERT(ui->portal_count < UI_PORTAL_MAX && "camadas aninhadas demais");
    ui->portal_parent[ui->portal_count] = ui->current;
    ui->portal_depth[ui->portal_count] = ui->depth;
    ui->portal_count++;
    ui->current = ui->root;
    ui->depth = 0;
}

static void ui_portal_end(UI_State *ui)
{
    ASSERT(ui->portal_count > 0 && ui->current == ui->root &&
           "camada fechada com nós abertos dentro dela");
    ui->portal_count--;
    ui->current = ui->portal_parent[ui->portal_count];
    ui->depth = ui->portal_depth[ui->portal_count];
}

bool ui_modal_active(const UI_State *ui)
{
    ASSERT(ui != nullptr);
    return ui->modal_open;
}

bool ui_layer_modal_active(const UI_State *ui)
{
    ASSERT(ui != nullptr);
    return ui->layer_open;
}

UI_ModalSignal ui_modal_begin(UI_State *ui, UI_Id id, const UI_ModalStyle *style)
{
    ASSERT(ui != nullptr && style != nullptr && id != 0);
    bool closing = style->closing;
    UI_ModalSignal signal = {
        .scrim_clicked = !closing && ui->clicked_id == id,
        .escape = !closing && ui->modal_escape,
    };
    ui_portal_begin(ui);
    f32 opacity = style->opacity > 0.0f ? MIN(style->opacity, 1.0f) : 0.0f;
    UI_Style scrim = {
        .width = ui_grow(1.0f),
        .height = ui_grow(1.0f),
        .direction = UI_DIRECTION_COLUMN,
        .align_x = UI_ALIGN_CENTER,
        .align_y = style->top >= 0.0f ? UI_ALIGN_START : UI_ALIGN_CENTER,
        .padding = {.top = MAX(style->top, 0.0f)},
        .background = style->scrim,
        .fade = 1.0f - opacity,
    };
    // Saindo, a camada só aparece: nada nela recebe o mouse nem o Tab.
    ui_node_begin(ui, id, UI_NODE_FLOATING | (closing ? UI_NODE_PASSTHROUGH : 0u), &scrim);
    UI_Node *veil = ui->current;
    veil->in_modal = true;
    veil->inert = closing;
    veil->scrim = !closing;
    ui->modal_built = ui->modal_built || !closing;
    ui->layer_built = ui->layer_built || !closing;

    UI_Style box = style->box;
    box.translate.y += style->offset_y;
    ui_node_begin(ui, 0, 0, &box);
    // A caixa cobre o véu para o mouse: um clique nela não é um clique no véu.
    ui->current->blocker = !closing;
    ui->blocker_count += closing ? 0u : 1u;
    return signal;
}

void ui_modal_end(UI_State *ui)
{
    ui_node_end(ui); // caixa
    ui_node_end(ui); // véu
    ui_portal_end(ui);
}

UI_PopoverSignal ui_popover_begin(UI_State *ui, UI_Id id, const UI_PopoverStyle *style)
{
    ASSERT(ui != nullptr && style != nullptr && id != 0);
    ASSERT(style->box.width.kind == UI_SIZE_FIXED && style->box.height.kind == UI_SIZE_FIXED &&
           "o popover precisa de tamanho fixo para escolher o lado");
    UI_PopoverSignal signal = {
        .dismissed = ui->popover_dismissed_id == id,
        .escape = ui->popover_escape_id == id,
    };
    ui_portal_begin(ui);
    f32 width = ui_px(ui, style->box.width.value);
    f32 height = ui_px(ui, style->box.height.value);
    f32 gap = ui_px(ui, style->gap);
    f32 margin = ui_px(ui, style->margin);
    f32 window_width = (f32) ui->width;
    f32 window_height = (f32) ui->height;
    // Embaixo do dono se couber; senão em cima, se lá couber; senão embaixo mesmo.
    f32 below = style->anchor.y1 + gap;
    f32 above = style->anchor.y0 - gap - height;
    signal.above = below + height > window_height - margin && above >= margin;
    f32 y = signal.above ? above : below;
    f32 x = f32_clamp(style->anchor.x0, margin, MAX(margin, window_width - margin - width));
    UI_Style box = style->box;
    box.float_offset = v2(x / ui->scale, y / ui->scale + style->offset_y);
    box.fade = 1.0f - f32_clamp(style->opacity, 0.0f, 1.0f);
    // Saindo (ou dispensado neste quadro: clique fora, Esc), só aparece: o mouse passa e o
    // próximo clique fora ou Esc já não é dele.
    bool closing = style->closing || signal.dismissed || signal.escape;
    ui_node_begin(ui, id, UI_NODE_FLOATING | (closing ? UI_NODE_PASSTHROUGH : 0u), &box);
    ui->current->in_modal = true; // por cima do modal que o abriu, se houver
    ui->current->inert = closing;
    if (!closing) {
        ui->popover_built_id = id;
    }
    return signal;
}

void ui_popover_end(UI_State *ui)
{
    ui_node_end(ui);
    ui_portal_end(ui);
}
