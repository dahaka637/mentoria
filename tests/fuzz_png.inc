// fuzz_png.inc — o alvo do fuzzer de PNG (tests/fuzz_png.c), também repassado pelo test_png.c em
// cada arquivo do corpus mínimo versionado (tests/fuzz/png/).
//
// Entrada: um byte de opções e o arquivo. Com o bit 0 ligado, o CRC de cada chunk é refeito antes
// de decodificar: sem isso, quase toda mutação para no CRC e o fuzzer não chega ao inflate, aos
// filtros nem às regras dos chunks. O decodificador termina em erro (bitmap zerado, mensagem UTF-8)
// ou numa imagem dentro dos limites, com o tamanho que png_peek_size anuncia; uma imagem aceita,
// codificada de novo (RGBA), decodifica nos mesmos pixels.

// Refaz o CRC dos chunks enquanto os tamanhos continuam coerentes.
static void fuzz_png_fix_crcs(u8 *data, u64 len)
{
    u64 pos = PNG_SIGNATURE_SIZE;
    while (pos <= len && len - pos >= PNG_CHUNK_OVERHEAD) {
        u32 chunk_len = png_read_be32(data + pos);
        if (chunk_len > len - pos - PNG_CHUNK_OVERHEAD) {
            return;
        }
        png_write_be32(data + pos + 8 + chunk_len, png_crc32(data + pos + 4, (u64) chunk_len + 4));
        pos += PNG_CHUNK_OVERHEAD + chunk_len;
    }
}

static void fuzz_png_input(Arena *arena, const u8 *data, u64 size)
{
    if (size == 0) {
        return;
    }
    TempArena temp = temp_begin(arena);
    u8 *bytes = PUSH_ARRAY_NO_ZERO(temp.arena, u8, MAX(size - 1, 1u));
    memcpy(bytes, data + 1, size - 1);
    if ((data[0] & 1u) != 0) {
        fuzz_png_fix_crcs(bytes, size - 1);
    }
    Str8 file = str8(bytes, size - 1);
    i32 width = 0;
    i32 height = 0;
    bool announced = png_peek_size(file, &width, &height);
    PNG_Decoded decoded = png_decode(temp.arena, file);
    Bitmap image = decoded.bitmap;
    if (decoded.error.len > 0) {
        ASSERT(image.pixels == nullptr && image.width == 0 && image.height == 0);
        ASSERT(utf8_is_valid(decoded.error));
    } else {
        ASSERT(image.pixels != nullptr && image.width > 0 && image.height > 0);
        ASSERT(image.width <= PNG_MAX_DIMENSION && image.height <= PNG_MAX_DIMENSION);
        ASSERT((u64) image.width * (u64) image.height <= (u64) PNG_MAX_PIXELS);
        ASSERT(image.stride == image.width);
        ASSERT(announced && width == image.width && height == image.height);
        PNG_Decoded again = png_decode(temp.arena, png_encode_rgba(temp.arena, image));
        ASSERT(again.error.len == 0 && again.bitmap.width == image.width &&
               again.bitmap.height == image.height);
        ASSERT(memcmp(again.bitmap.pixels, image.pixels,
                      (u64) image.width * (u64) image.height * sizeof(u32)) == 0);
    }
    temp_end(temp);
}
