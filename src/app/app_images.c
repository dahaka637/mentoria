// app_images.c — imagens decodificadas no tamanho em que são desenhadas (as miniaturas dos
// vídeos, guardadas no banco como os bytes JPEG que vieram, e as imagens das notas, PNG ou JPEG),
// com limite de memória e saída da menos usada (LRU).
//
// Uma imagem é decodificada uma vez por tamanho em pixels (a escala do quadro): o JPEG já reduzido
// pelo jpeg_decode (1/2, 1/4, 1/8) até o menor tamanho que ainda cobre o pedido, o PNG inteiro;
// recortada ao centro na proporção pedida (a hqdefault 4:3 do YouTube perde as tarjas e vira 16:9;
// uma imagem de nota é pedida na própria proporção e não perde nada) e reduzida por área
// (r_image_resample) para o tamanho exato. Cada imagem tem a própria arena: sai inteira do cache.
// Uma imagem pedida no quadro nunca sai nele (os pixels são desenhados em r_end); acima do
// orçamento, as mais antigas saem no próximo pedido.

static void app_images_begin_frame(App *app) { app->images.frame++; }

static void app_images_destroy(App *app)
{
    App_Images *images = &app->images;
    for (u32 i = 0; i < images->count; i++) {
        arena_destroy(images->slots[i].arena);
    }
    *images = (App_Images) {0};
}

// Tira do cache a imagem menos usada que não foi pedida neste quadro. false se não há nenhuma.
static bool app_images_evict(App_Images *images)
{
    u32 oldest = UINT32_MAX;
    for (u32 i = 0; i < images->count; i++) {
        const App_Image *slot = &images->slots[i];
        if (slot->used_frame != images->frame &&
            (oldest == UINT32_MAX || slot->used_frame < images->slots[oldest].used_frame)) {
            oldest = i;
        }
    }
    if (oldest == UINT32_MAX) {
        return false;
    }
    App_Image *slot = &images->slots[oldest];
    images->bytes -= slot->bytes;
    arena_destroy(slot->arena);
    *slot = images->slots[--images->count];
    return true;
}

// Os bytes começam pela assinatura do PNG.
static bool app_image_is_png(Str8 bytes)
{
    return bytes.len >= 8 && memcmp(bytes.data, "\x89PNG\r\n\x1A\n", 8) == 0;
}

// Decodifica `bytes` (PNG ou JPEG) para width × height px (recorte central na proporção pedida),
// na arena da entrada. Bitmap vazio se os bytes não são uma imagem que os decodificadores aceitam.
static Bitmap app_image_decode(Arena *arena, Str8 bytes, i32 width, i32 height)
{
    TempArena scratch = scratch_begin(&arena, 1);
    Bitmap result = {0};
    Bitmap source = {0};
    Str8 error = {0};
    if (app_image_is_png(bytes)) {
        PNG_Decoded decoded = png_decode(scratch.arena, bytes);
        source = decoded.bitmap;
        error = decoded.error;
    } else {
        // A redução da IDCT pede o lado que cobre o pedido depois do recorte: na proporção da
        // imagem, a largura (16:9 de uma 4:3) ou a altura (o contrário) pode mandar.
        JPEG_Decoded decoded = jpeg_decode(scratch.arena, bytes, width, height);
        source = decoded.bitmap;
        error = decoded.error;
    }
    if (error.len == 0) {
        f32 sw = (f32) source.width;
        f32 sh = (f32) source.height;
        f32 want = (f32) width / (f32) height;
        Rect crop = {0.0f, 0.0f, sw, sh};
        if (sw / sh > want) {
            f32 cut = (sw - sh * want) * 0.5f; // mais larga: corta os lados
            crop.x0 = cut;
            crop.x1 = sw - cut;
        } else {
            f32 cut =
                (sh - sw / want) * 0.5f; // mais alta (as tarjas da 4:3): corta em cima e embaixo
            crop.y0 = cut;
            crop.y1 = sh - cut;
        }
        result = r_image_resample(arena, source, crop, width, height);
    } else {
        LOG_DEBUG("imagem recusada pelo decodificador: %.*s", (int) error.len,
                  (const char *) error.data);
    }
    scratch_end(scratch);
    return result;
}

static u64 app_image_hash(Str8 key, i32 width, i32 height)
{
    return hash_u64(hash_str8(key, 0x696D6167ULL) ^ ((u64) (u32) width << 32u | (u32) height));
}

// A imagem `key` em width × height px se o cache já a tem, sem decodificar nada: true com `*out`
// (vazio se os bytes dela não decodificaram); false se ela não está no cache. Conta como pedida
// neste quadro.
static bool app_image_cached(App *app, Str8 key, i32 width, i32 height, Bitmap *out)
{
    ASSERT(width > 0 && height > 0 && out != nullptr);
    App_Images *images = &app->images;
    u64 hash = app_image_hash(key, width, height);
    for (u32 i = 0; i < images->count; i++) {
        App_Image *slot = &images->slots[i];
        if (slot->key == hash) {
            slot->used_frame = images->frame;
            *out = slot->bitmap;
            return true;
        }
    }
    *out = (Bitmap) {0};
    return false;
}

// A imagem `key` (a identidade dos bytes, como o id do vídeo) em width × height px. Na primeira
// vez em cada tamanho, decodifica `file` (PNG ou JPEG); depois vem do cache. false (e `out`
// vazio) quando os bytes não decodificam: quem chama mostra a imagem padronizada e, se quiser,
// descarta os bytes.
static bool app_image(App *app, Str8 key, Str8 file, i32 width, i32 height, Bitmap *out)
{
    ASSERT(width > 0 && height > 0 && out != nullptr);
    App_Images *images = &app->images;
    if (app_image_cached(app, key, width, height, out)) {
        return out->pixels != nullptr;
    }
    u64 hash = app_image_hash(key, width, height);
    u64 bytes = (u64) width * (u64) height * sizeof(u32);
    while ((images->count == APP_IMAGE_SLOTS || images->bytes + bytes > APP_IMAGE_BUDGET) &&
           app_images_evict(images)) {
    }
    if (images->count == APP_IMAGE_SLOTS) {
        // shortcut: mais de APP_IMAGE_SLOTS imagens diferentes num quadro só ficam fora do cache
        // (decodificadas a cada quadro, na arena dele); aumentar as vagas se uma tela passar disso.
        *out = app_image_decode(app->frame_arena, file, width, height);
        return out->pixels != nullptr;
    }
    App_Image *slot = &images->slots[images->count++];
    *slot = (App_Image) {
        .key = hash,
        .arena = arena_create(bytes + KB(4)),
        .used_frame = images->frame,
    };
    slot->bitmap = app_image_decode(slot->arena, file, width, height);
    slot->bitmap.id = bitmap_id_new(); // guardada: o resumo do quadro usa o id (render.h)
    slot->bytes = slot->bitmap.pixels != nullptr ? bytes : 0;
    images->bytes += slot->bytes;
    images->decoded++;
    *out = slot->bitmap;
    return slot->bitmap.pixels != nullptr;
}
