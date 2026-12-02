// fuzz_jpeg.inc — o alvo do fuzzer de JPEG (tests/fuzz_jpeg.c), também repassado pelo test_jpeg.c
// em cada arquivo do corpus mínimo versionado (tests/fuzz/jpeg/).
//
// Entrada: um byte que escolhe o tamanho pedido (a redução da IDCT: 0 = cheio; senão um lado de 1 a
// 255 px, para a largura nos pares e para a altura nos ímpares) e o arquivo. O decodificador
// termina em erro (bitmap zerado, mensagem UTF-8) ou numa imagem opaca dentro dos limites, do
// tamanho reduzido que jpeg_peek_size e a regra de jpeg.h dizem.

static void fuzz_jpeg_input(Arena *arena, const u8 *data, u64 size)
{
    if (size == 0) {
        return;
    }
    i32 side = data[0] >> 1u;
    i32 min_width = (data[0] & 1u) == 0 ? side : 0;
    i32 min_height = (data[0] & 1u) != 0 ? side : 0;
    TempArena temp = temp_begin(arena);
    Str8 file = str8(data + 1, size - 1);
    i32 width = 0;
    i32 height = 0;
    bool announced = jpeg_peek_size(file, &width, &height);
    JPEG_Decoded decoded = jpeg_decode(temp.arena, file, min_width, min_height);
    Bitmap image = decoded.bitmap;
    if (decoded.error.len > 0) {
        ASSERT(image.pixels == nullptr && image.width == 0 && image.height == 0);
        ASSERT(utf8_is_valid(decoded.error));
    } else {
        ASSERT(image.pixels != nullptr && image.width > 0 && image.height > 0);
        ASSERT(image.stride == image.width);
        ASSERT(announced && width <= JPEG_MAX_DIMENSION && height <= JPEG_MAX_DIMENSION);
        ASSERT((u64) width * (u64) height <= (u64) JPEG_MAX_PIXELS);
        // Reduzida por n ∈ {1, 2, 4, 8}: ceil(largura / n) × ceil(altura / n).
        bool sized = false;
        for (i32 n = 1; n <= 8; n *= 2) {
            sized = sized ||
                    (image.width == (width + n - 1) / n && image.height == (height + n - 1) / n);
        }
        ASSERT(sized);
        for (u64 i = 0; i < (u64) image.width * (u64) image.height; i++) {
            ASSERT((image.pixels[i] >> 24u) == 0xFFu);
        }
    }
    temp_end(temp);
}
