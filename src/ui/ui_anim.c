// ui_anim.c — movimento: o relógio do quadro, interpolações (UI_Tween), os valores animados do
// app (ui_anim_*), a rolagem animada (ui_scroll_to e o que a roda, as teclas e o foco pedem) e
// o foco (troca, anel que entra, nó trazido para a área visível).
//
// Uma interpolação não guarda o valor corrente: ele é calculado a cada consulta a partir do
// instante do quadro, então todo valor do quadro sai do mesmo relógio e a mesma entrada dá o
// mesmo quadro. Quem consulta com ui_tween_value também registra o que a interpolação pede à
// plataforma (UI_FrameResult): quadro na próxima sincronização enquanto ela corre, despertar no
// fim da espera.

#define UI_ANIM_PROP_SEED 0x9E3779B97F4A7C15ULL // separa as chaves de (id, propriedade)

static u64 ui_ms_to_us(u32 ms) { return (u64) ms * 1000u; }

// ---- Pedidos à plataforma -------------------------------------------------------------------

// Algo muda sozinho em `time_us`: vale o pedido mais próximo do quadro. Um instante que já
// passou pede o próximo quadro.
static void ui_wake_at(UI_State *ui, u64 time_us)
{
    if (time_us <= ui->now_us) {
        ui->animating = true;
    } else if (ui->wake_at_us == 0 || time_us < ui->wake_at_us) {
        ui->wake_at_us = time_us;
    }
}

// ---- Interpolação -----------------------------------------------------------------------------

// Parada em `value`.
static void ui_tween_set(UI_Tween *tween, f32 value)
{
    *tween = (UI_Tween) {.from = value, .to = value};
}

// De `from` a `to`, a partir do instante do quadro.
static void ui_tween_start(const UI_State *ui, UI_Tween *tween, f32 from, f32 to, UI_Motion motion)
{
    ASSERT(motion.curve <= UI_CURVE_LINEAR);
    *tween = (UI_Tween) {
        .from = from,
        .to = to,
        .start_us = ui->now_us,
        .delay_us = ui_ms_to_us(motion.delay_ms),
        .duration_us = ui_ms_to_us(motion.duration_ms),
        .curve = motion.curve,
    };
}

// Reduzir movimento zera as durações na hora da consulta: até as animações em curso assentam.
static u64 ui_tween_duration(const UI_State *ui, const UI_Tween *tween)
{
    return ui->reduce_motion ? 0 : tween->duration_us;
}

// Terminou (ou nunca correu): o valor é `to` e não há nada a pedir.
static bool ui_tween_done(const UI_State *ui, const UI_Tween *tween)
{
    u64 end = tween->start_us + tween->delay_us + ui_tween_duration(ui, tween);
    return ui->now_us >= end;
}

// Valor no instante do quadro, sem registrar pedidos. 1 em f(t) = 1 dá exatamente `to`.
static f32 ui_tween_sample(const UI_State *ui, const UI_Tween *tween)
{
    u64 begin = tween->start_us + tween->delay_us;
    if (ui->now_us < begin) {
        return tween->from;
    }
    u64 duration = ui_tween_duration(ui, tween);
    u64 elapsed = ui->now_us - begin;
    if (elapsed >= duration) {
        return tween->to;
    }
    f32 t = (f32) elapsed / (f32) duration;
    f32 progress = tween->curve == UI_CURVE_LINEAR ? t : f32_ease_out_cubic(t);
    return tween->from + (tween->to - tween->from) * progress;
}

// Registra o que a interpolação pede: o próximo quadro enquanto corre, o fim da espera antes.
static void ui_tween_request(UI_State *ui, const UI_Tween *tween)
{
    u64 begin = tween->start_us + tween->delay_us;
    if (ui->now_us < begin) {
        ui_wake_at(ui, begin);
    } else if (!ui_tween_done(ui, tween)) {
        ui->animating = true;
    }
}

static f32 ui_tween_value(UI_State *ui, const UI_Tween *tween)
{
    ui_tween_request(ui, tween);
    return ui_tween_sample(ui, tween);
}

// ---- Valores animados do app ------------------------------------------------------------------

// Entrada da chave (id, prop), criada se ainda não existe (`created`). Marca o uso no quadro.
static UI_Anim *ui_anim_get(UI_State *ui, UI_Id id, u32 prop, UI_AnimKind kind, bool *created)
{
    ASSERT(ui != nullptr && ui->in_frame && "animação consultada fora de ui_begin/ui_end");
    ASSERT(id != 0 && "animação precisa de id");
    UI_Id key = hash_u64(id ^ hash_u64((u64) prop ^ UI_ANIM_PROP_SEED));
    UI_CacheEntry *entry = ui_table_find(&ui->anims, key);
    *created = entry == nullptr;
    if (entry == nullptr) {
        entry = ui_table_insert(ui->arena, &ui->anims, key);
        entry->anim.kind = kind;
    }
    ASSERT(entry->anim.kind == kind && "a mesma animação consultada como número e como cor");
    entry->last_frame = ui->frame_index;
    return &entry->anim;
}

bool ui_anim_f32_keep(UI_State *ui, UI_Id id, u32 prop, f32 *value)
{
    ASSERT(ui != nullptr && ui->in_frame && "animação consultada fora de ui_begin/ui_end");
    ASSERT(id != 0 && value != nullptr);
    UI_Id key = hash_u64(id ^ hash_u64((u64) prop ^ UI_ANIM_PROP_SEED));
    UI_CacheEntry *entry = ui_table_find(&ui->anims, key);
    if (entry == nullptr) {
        return false;
    }
    ASSERT(entry->anim.kind == UI_ANIM_F32 && "a mesma animação consultada como número e como cor");
    entry->last_frame = ui->frame_index;
    *value = ui_tween_value(ui, &entry->anim.tween);
    return true;
}

f32 ui_anim_f32_from(UI_State *ui, UI_Id id, u32 prop, f32 initial, f32 target, UI_Motion motion)
{
    ASSERT(isfinite(initial) && isfinite(target) && "valor animado precisa ser finito");
    bool created = false;
    UI_Anim *anim = ui_anim_get(ui, id, prop, UI_ANIM_F32, &created);
    if (created) {
        ui_tween_set(&anim->tween, initial);
    }
    if (target != anim->tween.to) {
        // Parte de onde está agora, no meio de outra animação ou não: nada salta. Voltar ao
        // valor em que ainda está (a dica que nem começou a aparecer) não anima nada.
        f32 current = ui_tween_sample(ui, &anim->tween);
        if (current == target) {
            ui_tween_set(&anim->tween, target);
        } else {
            ui_tween_start(ui, &anim->tween, current, target, motion);
        }
    }
    return ui_tween_value(ui, &anim->tween);
}

f32 ui_anim_f32(UI_State *ui, UI_Id id, u32 prop, f32 target, UI_Motion motion)
{
    return ui_anim_f32_from(ui, id, prop, target, target, motion);
}

// Cor da animação no instante do quadro (o tween anda de 0 a 1 entre as duas cores).
static Color ui_anim_color_sample(const UI_State *ui, const UI_Anim *anim)
{
    f32 progress = ui_tween_sample(ui, &anim->tween);
    return progress >= 1.0f ? anim->color_to
                            : color_mix(anim->color_from, anim->color_to, progress);
}

Color ui_anim_color(UI_State *ui, UI_Id id, u32 prop, Color target, UI_Motion motion)
{
    bool created = false;
    UI_Anim *anim = ui_anim_get(ui, id, prop, UI_ANIM_COLOR, &created);
    if (created) {
        anim->color_from = target;
        anim->color_to = target;
        ui_tween_set(&anim->tween, 1.0f);
    }
    if (target != anim->color_to) {
        anim->color_from = ui_anim_color_sample(ui, anim);
        anim->color_to = target;
        if (anim->color_from == target) {
            ui_tween_set(&anim->tween, 1.0f);
        } else {
            ui_tween_start(ui, &anim->tween, 0.0f, 1.0f, motion);
        }
    }
    ui_tween_request(ui, &anim->tween);
    return ui_anim_color_sample(ui, anim);
}

// ---- Rolagem ----------------------------------------------------------------------------------

// Rolagem no instante do quadro, limitada ao conteúdo do último layout.
static f32 ui_scroll_current(const UI_State *ui, const UI_CacheEntry *entry)
{
    f32 max_scroll = ui_scroll_limit(entry->content_height, rect_height(entry->clip));
    return f32_clamp(ui_tween_sample(ui, &entry->scroll_tween), 0.0f, max_scroll);
}

// Anima a rolagem até `target` (px; negativo vale 0) a partir de onde ela está agora.
static void ui_scroll_animate(UI_State *ui, UI_CacheEntry *entry, f32 target, UI_Motion motion)
{
    ui_tween_start(ui, &entry->scroll_tween, ui_scroll_current(ui, entry), MAX(target, 0.0f),
                   motion);
}

UI_Scroll ui_scroll(const UI_State *ui, UI_Id id)
{
    ASSERT(ui != nullptr);
    const UI_CacheEntry *entry = id != 0 ? ui_cache_find(ui, id) : nullptr;
    if (entry == nullptr) {
        return (UI_Scroll) {0};
    }
    return (UI_Scroll) {
        .view = entry->clip,
        .offset = entry->scroll,
        .target = entry->scroll_tween.to,
        .max = ui_scroll_limit(entry->content_height, rect_height(entry->clip)),
        .now = ui_scroll_current(ui, entry),
    };
}

void ui_scroll_to(UI_State *ui, UI_Id id, f32 offset, UI_Motion motion)
{
    ASSERT(ui != nullptr && isfinite(offset));
    UI_CacheEntry *entry = id != 0 ? ui_cache_find(ui, id) : nullptr;
    // Pedir de novo o mesmo alvo não recomeça a animação (seguro chamar a cada quadro).
    if (entry != nullptr && MAX(offset, 0.0f) != entry->scroll_tween.to) {
        ui_scroll_animate(ui, entry, offset, motion);
    }
}

// ---- Foco ---------------------------------------------------------------------------------

// Toda troca de foco passa por aqui. O anel entra por opacidade quando o foco visível chega a
// um nó (não desliza do anterior), e o nó é trazido para a área visível no fim do quadro.
static void ui_focus_change(UI_State *ui, UI_Id id, bool visible)
{
    visible = visible && id != 0;
    if (visible && (id != ui->focus_id || !ui->focus_visible)) {
        ui_tween_start(ui, &ui->focus_fade, 0.0f, 1.0f, ui_motion(UI_DURATION_FAST));
        ui->focus_reveal = true;
    }
    ui->focus_id = id;
    ui->focus_visible = visible;
}

void ui_focus_set(UI_State *ui, UI_Id id, bool visible)
{
    ASSERT(ui != nullptr);
    ui_focus_change(ui, id, visible);
}

// Traz `node` para a área visível de cada contêiner rolável em volta dele, do mais interno ao
// mais externo, com a menor rolagem possível (o anel de fora incluído). Um nó mais alto que a
// área fica com o topo à vista. Chamado no fim do layout: os retângulos são os deste quadro.
static void ui_focus_reveal(UI_State *ui, const UI_Node *node)
{
    f32 margin = 0.0f;
    if (!node->ring_inside) {
        margin = ui_px_crisp(ui, UI_FOCUS_RING_GAP_DP) + ui_px_crisp(ui, UI_FOCUS_RING_DP);
    }
    Rect wanted = {node->rect.x0, node->rect.y0 - margin, node->rect.x1, node->rect.y1 + margin};
    for (const UI_Node *child = node, *a = node->parent; a != nullptr; child = a, a = a->parent) {
        if ((child->flags & UI_NODE_FLOATING) != 0) {
            return; // flutuantes não andam com a rolagem dos ancestrais
        }
        if ((a->flags & UI_NODE_SCROLL_Y) == 0 || a->entry == nullptr) {
            continue;
        }
        UI_CacheEntry *entry = a->entry;
        Rect view = a->viewport;
        f32 delta = 0.0f;
        if (wanted.y0 < view.y0) {
            delta = wanted.y0 - view.y0;
        } else if (wanted.y1 > view.y1) {
            delta = MIN(wanted.y1 - view.y1, wanted.y0 - view.y0);
        }
        if (delta != 0.0f) {
            f32 max_scroll = ui_scroll_limit(entry->content_height, rect_height(view));
            f32 next = f32_clamp(entry->scroll + delta, 0.0f, max_scroll);
            ui_scroll_animate(ui, entry, next, ui_motion(UI_DURATION_MEDIUM));
            delta = next - entry->scroll;
            // O layout deste quadro já passou: a rolagem nova aparece no próximo, que precisa vir
            // mesmo sem animação (reduzir movimento: a rolagem salta, e nada mais pediria o
            // quadro).
            ui->animating = true;
        }
        // Para os de fora: o trecho deste contêiner que vai mostrar o nó.
        wanted.y0 = MAX(wanted.y0 - delta, view.y0);
        wanted.y1 = MIN(wanted.y1 - delta, view.y1);
        if (wanted.y1 <= wanted.y0) {
            return;
        }
    }
}
