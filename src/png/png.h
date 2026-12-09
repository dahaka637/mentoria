// png.h — codificação e decodificação de PNG.
//
// Usado pelo modo headless (capturas de tela) e pelos testes de imagem (golden images).
//
// Codificação: PNG RGB de 8 bits, sem entrelaçamento. Compressão zlib/deflate com códigos
// de Huffman fixos e LZ77 (busca por tabela de hash); filtro escolhido por linha pela
// heurística da menor soma de valores absolutos. A saída é determinística: os mesmos
// pixels sempre geram os mesmos bytes.
//
// Decodificação: PNG de 8 bits por canal, sem entrelaçamento, tipos de cor 2 (RGB) e
// 6 (RGBA); inflate completo (blocos armazenados, Huffman fixo e dinâmico); todos os cinco
// filtros. Chunks auxiliares são ignorados (os críticos desconhecidos são recusados).
// O arquivo é entrada não confiável: assinatura, CRC de cada chunk, Adler-32, tamanhos e
// limites são todos verificados; qualquer problema vira erro, nunca ASSERT nem leitura fora
// dos limites.

#ifndef PNG_H
#define PNG_H

#include "base/base.h"

// Limites para recusar arquivos que exigiriam memória absurda.
#define PNG_MAX_DIMENSION 16384
#define PNG_MAX_PIXELS    (64u * 1024u * 1024u)

// Codifica os pixels (o byte alto de cada u32 é ignorado) como PNG RGB.
// A string devolvida (o arquivo inteiro) é alocada em `arena`.
// A imagem precisa ter largura e altura positivas, dentro de PNG_MAX_DIMENSION e
// PNG_MAX_PIXELS (os limites do decodificador); fora disso é erro de quem chama (ASSERT).
[[nodiscard]] Str8 png_encode(Arena *arena, Bitmap image);

// O mesmo como PNG RGBA: o byte alto de cada u32 é o alfa (0xAARRGGBB, não pré-multiplicado). Os
// ícones do app (o headless, --icone).
[[nodiscard]] Str8 png_encode_rgba(Arena *arena, Bitmap image);

typedef struct PNG_Decoded {
    Bitmap bitmap; // pixels 0xAARRGGBB (alfa 0xFF para RGB); stride == width
    Str8 error;    // vazio em caso de sucesso; mensagem em português caso contrário
} PNG_Decoded;

// Decodifica `file`. Em caso de erro, bitmap fica zerado e `error` explica o motivo.
[[nodiscard]] PNG_Decoded png_decode(Arena *arena, Str8 file);

// A largura e a altura que o IHDR de `file` anuncia, sem decodificar nem conferir o resto (nem o
// CRC): para recusar uma imagem grande demais antes de inflá-la. false se o começo não é o de um
// PNG (assinatura e IHDR com dimensões positivas); png_decode diz o motivo.
[[nodiscard]] bool png_peek_size(Str8 file, i32 *width, i32 *height);

// Descomprime o fluxo zlib `in` (RFC 1950, o mesmo descompressor do PNG) em exatamente `out_len`
// bytes de `out` (o banco de exemplo do tutorial, embutido comprimido). Devolve o erro, em
// português, ou vazio.
[[nodiscard]] Str8 png_zlib_inflate(Str8 in, u8 *out, u64 out_len);

// Descomprime o fluxo deflate cru `in` (RFC 1951, sem o envelope do zlib: o do gzip e o do zip) em
// exatamente `out_len` bytes de `out`, com as mesmas conferências. `consumed` recebe os bytes do
// fluxo (o que vem depois, como o rodapé do gzip, é de quem chama). Devolve o erro, ou vazio.
[[nodiscard]] Str8 png_deflate_inflate(Str8 in, u8 *out, u64 out_len, u64 *consumed);

// O CRC-32 de `data` (o do PNG, que é também o do gzip e o do zip).
[[nodiscard]] u32 png_crc32_of(Str8 data);

#endif // PNG_H
