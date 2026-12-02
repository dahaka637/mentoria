// test_png.c — testes do módulo png: verificações (CRC, Adler-32), ida e volta, escolha dos
// filtros, PNGs gerados por outro codificador, fluxos zlib forjados, arquivos corrompidos e uma
// varredura determinística de mutações (rodada sob ASan/UBSan pelo build.sh).
//
// O módulo entra inteiro (build em unidade única), então os testes também alcançam as funções
// internas (CRC, Adler-32, inflate) para verificá-las isoladamente.

#include "base/base.h"
#include "base/base.c"
#include "png/png.c"

#include "test.h"

#include "fuzz_corpus.inc"
#include "fuzz_png.inc"

// ---- PNGs de outro codificador ---------------------------------------------------------------
//
// Gerados por um script Python 3 (python3 -I, só a biblioteca padrão: zlib 1.3.2 e struct),
// fora do repositório. Cada canal vale (x e y são as coordenadas do pixel):
//   R = (7x + 3y) & 255, G = (x·y + 50) & 255, B = ((x XOR y)·5) & 255, A = (255 − 9x − 2y) & 255
// O script aplica a cada linha o filtro indicado abaixo (implementação direta da
// especificação, com o Paeth do texto da norma), comprime com zlib.compress/compressobj e
// monta os chunks com struct.pack e zlib.crc32:
//   stored:  13x11 RGB, filtro y % 5, zlib nível 0 (blocos armazenados), um IDAT.
//   dynamic: 24x16 RGB, filtro (y + 2) % 5, zlib nível 9 (Huffman dinâmico, conferido no
//            script), IDAT dividido em três (1, 99 e o resto dos bytes), com PLTE e tEXt
//            antes e tIME depois dos IDATs.
//   rgba:    9x7 RGBA (tipo de cor 6), filtro (3y) % 5, zlib nível 6.
//   fixed:   20x10 RGB, filtro (2y + 1) % 5, zlib com Z_FIXED (Huffman fixo) em dois blocos
//            separados por um Z_SYNC_FLUSH (bloco armazenado vazio no meio do fluxo).

static const u8 test_python_stored[] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x0D, 0x00, 0x00, 0x00, 0x0B, 0x08, 0x02, 0x00, 0x00, 0x00, 0x2B, 0xD0, 0x90,
    0x36, 0x00, 0x00, 0x01, 0xC3, 0x49, 0x44, 0x41, 0x54, 0x78, 0x01, 0x01, 0xB8, 0x01, 0x47, 0xFE,
    0x00, 0x00, 0x32, 0x00, 0x07, 0x32, 0x05, 0x0E, 0x32, 0x0A, 0x15, 0x32, 0x0F, 0x1C, 0x32, 0x14,
    0x23, 0x32, 0x19, 0x2A, 0x32, 0x1E, 0x31, 0x32, 0x23, 0x38, 0x32, 0x28, 0x3F, 0x32, 0x2D, 0x46,
    0x32, 0x32, 0x4D, 0x32, 0x37, 0x54, 0x32, 0x3C, 0x01, 0x03, 0x32, 0x05, 0x07, 0x01, 0xFB, 0x07,
    0x01, 0x0F, 0x07, 0x01, 0xFB, 0x07, 0x01, 0x0F, 0x07, 0x01, 0xFB, 0x07, 0x01, 0x0F, 0x07, 0x01,
    0xFB, 0x07, 0x01, 0x0F, 0x07, 0x01, 0xFB, 0x07, 0x01, 0x0F, 0x07, 0x01, 0xFB, 0x07, 0x01, 0x0F,
    0x02, 0x03, 0x00, 0x05, 0x03, 0x01, 0x0F, 0x03, 0x02, 0xF1, 0x03, 0x03, 0xFB, 0x03, 0x04, 0x05,
    0x03, 0x05, 0x0F, 0x03, 0x06, 0xF1, 0x03, 0x07, 0xFB, 0x03, 0x08, 0x05, 0x03, 0x09, 0x0F, 0x03,
    0x0A, 0xF1, 0x03, 0x0B, 0xFB, 0x03, 0x0C, 0x05, 0x03, 0x06, 0x19, 0x0A, 0x05, 0x02, 0xFB, 0x05,
    0x03, 0x00, 0x05, 0x03, 0xFB, 0x05, 0x04, 0x14, 0x05, 0x04, 0xFB, 0x05, 0x05, 0x00, 0x05, 0x05,
    0xFB, 0x05, 0x06, 0x14, 0x05, 0x06, 0xFB, 0x05, 0x07, 0x00, 0x05, 0x07, 0xFB, 0x05, 0x08, 0x14,
    0x04, 0x03, 0x00, 0x05, 0x03, 0x01, 0x0A, 0x03, 0x02, 0x05, 0x03, 0x03, 0x05, 0x03, 0x04, 0xDD,
    0x03, 0x04, 0x05, 0x03, 0x04, 0x05, 0x03, 0x04, 0x05, 0x03, 0x04, 0x05, 0x03, 0x04, 0x0A, 0x03,
    0x04, 0x05, 0x03, 0x04, 0x05, 0x03, 0x04, 0xDD, 0x00, 0x0F, 0x32, 0x19, 0x16, 0x37, 0x14, 0x1D,
    0x3C, 0x23, 0x24, 0x41, 0x1E, 0x2B, 0x46, 0x05, 0x32, 0x4B, 0x00, 0x39, 0x50, 0x0F, 0x40, 0x55,
    0x0A, 0x47, 0x5A, 0x41, 0x4E, 0x5F, 0x3C, 0x55, 0x64, 0x4B, 0x5C, 0x69, 0x46, 0x63, 0x6E, 0x2D,
    0x01, 0x12, 0x32, 0x1E, 0x07, 0x06, 0x05, 0x07, 0x06, 0xF1, 0x07, 0x06, 0x05, 0x07, 0x06, 0xF1,
    0x07, 0x06, 0x05, 0x07, 0x06, 0xF1, 0x07, 0x06, 0x05, 0x07, 0x06, 0x41, 0x07, 0x06, 0x05, 0x07,
    0x06, 0xF1, 0x07, 0x06, 0x05, 0x07, 0x06, 0xF1, 0x02, 0x03, 0x00, 0x05, 0x03, 0x01, 0xFB, 0x03,
    0x02, 0x05, 0x03, 0x03, 0xFB, 0x03, 0x04, 0x05, 0x03, 0x05, 0xFB, 0x03, 0x06, 0x05, 0x03, 0x07,
    0xFB, 0x03, 0x08, 0x05, 0x03, 0x09, 0xFB, 0x03, 0x0A, 0x05, 0x03, 0x0B, 0xFB, 0x03, 0x0C, 0x05,
    0x03, 0x0E, 0x19, 0x17, 0x05, 0x05, 0x0A, 0x05, 0x05, 0x0F, 0x05, 0x06, 0x14, 0x05, 0x06, 0x19,
    0x05, 0x07, 0x1E, 0x05, 0x07, 0x23, 0x05, 0x08, 0x28, 0x05, 0x08, 0xB5, 0x05, 0x09, 0xE2, 0x05,
    0x09, 0xE7, 0x05, 0x0A, 0xEC, 0x05, 0x0A, 0xF1, 0x04, 0x03, 0x00, 0x05, 0x03, 0x01, 0xFB, 0x03,
    0x02, 0x0A, 0x03, 0x03, 0xFB, 0x03, 0x04, 0x0A, 0x03, 0x05, 0xFB, 0x03, 0x06, 0x0A, 0x03, 0x07,
    0xFB, 0x03, 0x08, 0x05, 0x03, 0x09, 0xFB, 0x03, 0x09, 0x0A, 0x03, 0x09, 0xFB, 0x03, 0x09, 0x0A,
    0x00, 0x1E, 0x32, 0x32, 0x25, 0x3C, 0x37, 0x2C, 0x46, 0x28, 0x33, 0x50, 0x2D, 0x3A, 0x5A, 0x46,
    0x41, 0x64, 0x4B, 0x48, 0x6E, 0x3C, 0x4F, 0x78, 0x41, 0x56, 0x82, 0x0A, 0x5D, 0x8C, 0x0F, 0x64,
    0x96, 0x00, 0x6B, 0xA0, 0x05, 0x72, 0xAA, 0x1E, 0x77, 0xDC, 0x49, 0x9B, 0xDB, 0xDE, 0x85, 0x1E,
    0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

static const u8 test_python_dynamic[] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0x10, 0x08, 0x02, 0x00, 0x00, 0x00, 0x83, 0x46, 0x28,
    0xC2, 0x00, 0x00, 0x00, 0x06, 0x50, 0x4C, 0x54, 0x45, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xA5,
    0xD9, 0x9F, 0xDD, 0x00, 0x00, 0x00, 0x22, 0x74, 0x45, 0x58, 0x74, 0x43, 0x6F, 0x6D, 0x6D, 0x65,
    0x6E, 0x74, 0x00, 0x67, 0x65, 0x72, 0x61, 0x64, 0x6F, 0x20, 0x70, 0x65, 0x6C, 0x6F, 0x20, 0x7A,
    0x6C, 0x69, 0x62, 0x20, 0x64, 0x6F, 0x20, 0x50, 0x79, 0x74, 0x68, 0x6F, 0x6E, 0xDD, 0xA0, 0x65,
    0x08, 0x00, 0x00, 0x00, 0x01, 0x49, 0x44, 0x41, 0x54, 0x78, 0x76, 0xE6, 0x84, 0xE6, 0x00, 0x00,
    0x00, 0x63, 0x49, 0x44, 0x41, 0x54, 0xDA, 0xAD, 0x92, 0x4F, 0x48, 0xD3, 0x61, 0x18, 0xC7, 0xDF,
    0xED, 0xD9, 0x77, 0x3F, 0xF7, 0x6E, 0xEE, 0xA7, 0xF3, 0xA7, 0x36, 0x92, 0x75, 0x18, 0xD5, 0x92,
    0x16, 0xF4, 0x94, 0x4D, 0x74, 0x24, 0xD3, 0x58, 0xE5, 0x92, 0xD6, 0x1F, 0x2D, 0x2D, 0x1B, 0x88,
    0x4A, 0x66, 0x49, 0x39, 0x41, 0x33, 0x0C, 0x1B, 0x84, 0x15, 0x56, 0x5A, 0x64, 0x60, 0x7F, 0xA0,
    0x7F, 0x04, 0xD6, 0xC9, 0xBA, 0xE4, 0x25, 0xEC, 0x14, 0x1D, 0x3A, 0x74, 0x2C, 0xBC, 0x74, 0x8A,
    0xE8, 0xF2, 0x3B, 0x74, 0x7A, 0x2F, 0xB9, 0x9F, 0x0D, 0x8B, 0x14, 0x32, 0x82, 0x87, 0x2F, 0x2F,
    0xDF, 0xD3, 0xF3, 0x7C, 0xDE, 0x8F, 0x5D, 0xB0, 0xD0, 0x9C, 0xF7, 0xBC, 0xFB, 0x00, 0x00, 0x02,
    0x28, 0x49, 0x44, 0x41, 0x54, 0x18, 0x5E, 0x96, 0xC5, 0xAC, 0x97, 0xB1, 0x11, 0x64, 0x7F, 0x39,
    0x07, 0x36, 0x73, 0xB0, 0x92, 0x43, 0x35, 0x1C, 0x8E, 0x33, 0x37, 0x70, 0xE4, 0x20, 0x47, 0x8F,
    0x70, 0xAC, 0x8D, 0xE3, 0x5D, 0x9C, 0x38, 0xCD, 0xC9, 0x7E, 0x6E, 0x3C, 0xCF, 0x2D, 0x17, 0x39,
    0x35, 0xCA, 0xED, 0x37, 0xB9, 0x6B, 0x92, 0x7B, 0x1E, 0x70, 0x9A, 0xC8, 0x0F, 0xD8, 0x14, 0xEC,
    0x12, 0x76, 0x05, 0x92, 0x20, 0x05, 0x87, 0x84, 0x43, 0x01, 0x12, 0x50, 0x70, 0x4A, 0x38, 0x15,
    0x34, 0x09, 0x4D, 0x21, 0x4F, 0x22, 0x4F, 0xC1, 0x25, 0xE1, 0x52, 0x90, 0x12, 0x52, 0xC1, 0x2D,
    0xE1, 0x56, 0xF0, 0x48, 0x78, 0x94, 0x83, 0x04, 0xC8, 0x26, 0xC9, 0x6E, 0x92, 0x1D, 0xD6, 0xFC,
    0xE3, 0x5B, 0xB8, 0x58, 0x2F, 0xA8, 0x90, 0xA5, 0x95, 0x08, 0x54, 0x8B, 0xB5, 0xDB, 0x83, 0x1B,
    0x63, 0x81, 0x2D, 0x3B, 0xFC, 0x55, 0x3B, 0x8D, 0x58, 0x7D, 0x64, 0x57, 0x03, 0xEF, 0x4D, 0x86,
    0x9B, 0x0E, 0x84, 0x5A, 0x9B, 0x12, 0xED, 0xCD, 0xF1, 0xEE, 0xA3, 0xB1, 0xDE, 0x54, 0xF4, 0x6C,
    0x5B, 0x6A, 0xB8, 0xA3, 0x65, 0xE4, 0x78, 0xE3, 0xB5, 0xEE, 0xE4, 0xAD, 0x9E, 0xF4, 0xDD, 0x33,
    0x3D, 0x8F, 0xFA, 0xBA, 0xA6, 0xFA, 0xDB, 0x6D, 0x1E, 0x36, 0x34, 0x07, 0x72, 0x33, 0xF7, 0xCB,
    0x3B, 0xBC, 0xA2, 0xDE, 0x6E, 0x9D, 0xA6, 0xB2, 0x4B, 0x92, 0x22, 0x07, 0x08, 0x8A, 0x9C, 0x20,
    0x4D, 0x51, 0x1E, 0xC8, 0xA5, 0xB2, 0xD0, 0xDC, 0x8A, 0x3C, 0xA0, 0x7C, 0x45, 0x5E, 0x90, 0xAE,
    0xA8, 0x00, 0x54, 0xA8, 0xC8, 0x07, 0x2A, 0x52, 0x64, 0x80, 0x8A, 0x15, 0x95, 0x80, 0x4A, 0x15,
    0xB9, 0xFD, 0x3E, 0x8B, 0xAE, 0x09, 0x88, 0x1C, 0x5D, 0x13, 0x9A, 0x80, 0x16, 0xB4, 0xE8, 0x9A,
    0x70, 0x89, 0x1C, 0x5D, 0x13, 0x6E, 0x01, 0x77, 0xD0, 0xA2, 0x6B, 0x22, 0x5F, 0x20, 0x5F, 0xC1,
    0x2B, 0xE1, 0x35, 0xA1, 0x0B, 0xC7, 0xB2, 0x1B, 0x69, 0x2B, 0x4B, 0xB1, 0x8A, 0x43, 0x6B, 0xAA,
    0xC2, 0xEB, 0x6A, 0x39, 0x5C, 0x1F, 0xD9, 0xBA, 0x3F, 0x5A, 0xDD, 0x12, 0xAB, 0x6D, 0x8B, 0xEF,
    0x3E, 0x91, 0x48, 0xF6, 0x8A, 0x43, 0x83, 0x38, 0x96, 0x91, 0x1D, 0x57, 0xF4, 0x93, 0x37, 0x8C,
    0xF4, 0xA4, 0x7F, 0xF0, 0x61, 0xE0, 0xC2, 0x54, 0xF0, 0xD2, 0xF4, 0xC0, 0xF5, 0x99, 0xA1, 0x89,
    0x37, 0x99, 0x7B, 0xEF, 0x46, 0x1E, 0x7F, 0x18, 0x7D, 0xF6, 0x71, 0x7C, 0xFA, 0xF3, 0xC4, 0xAB,
    0xAF, 0x77, 0x6C, 0xAB, 0x39, 0xAC, 0xB9, 0x94, 0xE6, 0xD2, 0xFF, 0xC8, 0xD7, 0xCB, 0xF4, 0xA9,
    0x25, 0xFB, 0x05, 0xD8, 0x7A, 0xD6, 0x85, 0x9F, 0xA7, 0xE9, 0xE4, 0x34, 0x73, 0xB0, 0x75, 0x92,
    0x66, 0x0E, 0xB6, 0x4E, 0x5E, 0x33, 0x07, 0x5B, 0x27, 0x9F, 0x99, 0x83, 0xAD, 0x53, 0x89, 0x99,
    0x85, 0xED, 0xF3, 0x07, 0x2C, 0x77, 0x85, 0xE5, 0xAE, 0x61, 0xB9, 0xBB, 0x40, 0xF7, 0x9B, 0xE5,
    0xAE, 0xB0, 0xDC, 0x35, 0xE6, 0xDD, 0xCD, 0xD1, 0x8D, 0xC2, 0xAB, 0xE6, 0xE9, 0x42, 0x57, 0x18,
    0x33, 0x50, 0xA0, 0x50, 0x28, 0x50, 0xB8, 0x68, 0xF6, 0x3C, 0x6C, 0x90, 0x63, 0x8E, 0x00, 0x0B,
    0x36, 0xAC, 0x8D, 0xA4, 0xF5, 0xFD, 0x20, 0xCF, 0x5C, 0x76, 0xA9, 0xC5, 0x91, 0xD9, 0x2C, 0xFA,
    0xAD, 0x17, 0xEB, 0x39, 0xB6, 0xA9, 0x26, 0x5A, 0xB1, 0x27, 0x11, 0x6D, 0x8E, 0xD7, 0x75, 0x86,
    0xEB, 0xD3, 0xA1, 0x7D, 0xC3, 0x91, 0xC3, 0x57, 0x39, 0x35, 0xE9, 0xEF, 0x7C, 0x6A, 0x9C, 0x7A,
    0x19, 0xEC, 0x9B, 0x0D, 0x9C, 0x7B, 0x8F, 0xCC, 0x27, 0x71, 0xF9, 0x8B, 0x3E, 0xF6, 0x5D, 0xDE,
    0xB6, 0x8F, 0xDF, 0xD7, 0x47, 0x9F, 0x94, 0xDD, 0x79, 0xBE, 0x61, 0xE2, 0xC5, 0xB6, 0xA1, 0x99,
    0xBA, 0x81, 0xD9, 0xE4, 0xC8, 0xDB, 0xD6, 0x8C, 0xAD, 0x9C, 0xE3, 0x9A, 0x17, 0x9A, 0xD7, 0xFC,
    0xEB, 0x1C, 0x5F, 0xB2, 0xFF, 0x6F, 0x66, 0xFF, 0x00, 0xC2, 0x6D, 0xE9, 0x7F, 0x30, 0xFA, 0x8A,
    0xCC, 0x00, 0x00, 0x00, 0x07, 0x74, 0x49, 0x4D, 0x45, 0x07, 0xEA, 0x0B, 0x12, 0x0C, 0x00, 0x00,
    0xFF, 0xD1, 0xC5, 0x25, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

static const u8 test_python_rgba[] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x07, 0x08, 0x06, 0x00, 0x00, 0x00, 0xDA, 0x9B, 0x67,
    0x60, 0x00, 0x00, 0x00, 0xCF, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9C, 0x65, 0xCE, 0x31, 0x4F, 0x02,
    0x41, 0x10, 0x05, 0xE0, 0xBD, 0x9D, 0x9B, 0x5B, 0xB2, 0x26, 0x5C, 0x42, 0x90, 0x64, 0x13, 0xB9,
    0x66, 0x2D, 0x88, 0x56, 0x4C, 0x83, 0x24, 0x14, 0x5E, 0x23, 0x85, 0x8D, 0x8D, 0x0D, 0xFF, 0x84,
    0xC6, 0x7F, 0x64, 0xAB, 0xA5, 0x96, 0x5A, 0x62, 0x89, 0xA1, 0x82, 0x84, 0x06, 0x8A, 0x2B, 0xE0,
    0x8A, 0x4D, 0x16, 0x5E, 0x72, 0x9D, 0x16, 0x93, 0x2F, 0x6F, 0xF2, 0x8A, 0xA7, 0x94, 0xA8, 0x93,
    0x11, 0x3E, 0xB6, 0xC5, 0xEE, 0x2F, 0x25, 0xDF, 0x5C, 0x49, 0xF7, 0xD7, 0x8B, 0xFB, 0xB9, 0x91,
    0xE2, 0x7B, 0x28, 0xFE, 0xF3, 0x4E, 0x06, 0xEF, 0x44, 0x8E, 0x5F, 0x38, 0x09, 0x81, 0xB5, 0xC5,
    0x41, 0x82, 0x04, 0x53, 0x98, 0x42, 0xB6, 0x21, 0xC9, 0xC4, 0x06, 0xA3, 0xB9, 0x36, 0xBA, 0xAA,
    0x1B, 0x5D, 0xFD, 0x37, 0xA7, 0xA4, 0x38, 0x52, 0x12, 0x22, 0x69, 0x48, 0x90, 0xFE, 0xAB, 0x9B,
    0x52, 0x8E, 0x92, 0xC3, 0xC3, 0x47, 0x4A, 0x57, 0x91, 0x78, 0x1B, 0x29, 0xAB, 0x22, 0x19, 0x94,
    0x5A, 0x1C, 0x55, 0x2E, 0xEE, 0xD0, 0x1B, 0x75, 0x77, 0xFD, 0x89, 0x5F, 0x5F, 0x97, 0xC5, 0xF2,
    0xF6, 0x81, 0x17, 0xF2, 0xA8, 0xBE, 0xC6, 0x4F, 0xF9, 0xC7, 0xFD, 0xB3, 0x7D, 0x9B, 0xCE, 0xCA,
    0x57, 0xBA, 0x70, 0x9D, 0x79, 0x33, 0xB2, 0xC2, 0x48, 0x85, 0xC3, 0xD8, 0x0C, 0x39, 0x43, 0x36,
    0xC8, 0xC6, 0x87, 0x33, 0x7B, 0xEB, 0x55, 0xC6, 0xEA, 0x0A, 0x7A, 0x64, 0x00, 0x00, 0x00, 0x00,
    0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

static const u8 test_python_fixed[] = {
    0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x0A, 0x08, 0x02, 0x00, 0x00, 0x00, 0x3B, 0x37, 0xE9,
    0xB1, 0x00, 0x00, 0x01, 0xA3, 0x49, 0x44, 0x41, 0x54, 0x78, 0x01, 0x62, 0x64, 0x30, 0x62, 0x60,
    0x67, 0x60, 0x25, 0x0F, 0x31, 0x33, 0x4B, 0xB2, 0xB2, 0x32, 0xFE, 0x66, 0x65, 0xE2, 0x62, 0x65,
    0xFA, 0xCD, 0xCA, 0xCC, 0xC5, 0xCA, 0xFC, 0x9B, 0x95, 0x85, 0x8B, 0x95, 0xE5, 0x37, 0x2B, 0x2B,
    0x17, 0x2B, 0xEB, 0x6F, 0x56, 0x36, 0x2E, 0x56, 0xB6, 0xDF, 0xAC, 0xEC, 0x5C, 0xAC, 0xEC, 0xBF,
    0x59, 0x39, 0xB8, 0x58, 0x39, 0x7E, 0xB3, 0x72, 0x72, 0xB1, 0x72, 0xFE, 0x66, 0xE5, 0xE2, 0x62,
    0xE5, 0xFA, 0xCD, 0xC0, 0x66, 0xC4, 0xC5, 0x6B, 0xC2, 0x2F, 0x62, 0xC6, 0x20, 0x6D, 0xC1, 0xAA,
    0x64, 0x25, 0xA7, 0x69, 0xA3, 0x6C, 0x60, 0x27, 0x62, 0xEE, 0x20, 0x69, 0xE7, 0x64, 0xE4, 0xEA,
    0x62, 0xEE, 0xE3, 0xA6, 0x11, 0xEC, 0xA1, 0x1B, 0xE5, 0xE5, 0x96, 0xE8, 0xE3, 0x9D, 0xE1, 0x67,
    0x93, 0x1F, 0xE0, 0x58, 0x16, 0x14, 0x55, 0x1B, 0x12, 0xDF, 0x12, 0x16, 0xD0, 0x1D, 0x11, 0xCA,
    0xC4, 0x0C, 0xB4, 0x9D, 0xF1, 0x37, 0x33, 0x13, 0xD0, 0x0D, 0xBF, 0x99, 0x59, 0x58, 0x99, 0x59,
    0x7F, 0x33, 0xB3, 0xB1, 0x32, 0xB3, 0xFF, 0x66, 0xE6, 0x60, 0x65, 0xE6, 0xFC, 0x0D, 0x72, 0x0A,
    0xF7, 0x6F, 0x66, 0x1E, 0x56, 0x66, 0xDE, 0xDF, 0xCC, 0x7C, 0xAC, 0xCC, 0xFC, 0xBF, 0x99, 0x05,
    0x58, 0x99, 0x05, 0x7F, 0x33, 0x0B, 0xB1, 0x32, 0x0B, 0xFF, 0x66, 0x01, 0x6B, 0xE6, 0x02, 0x6B,
    0x66, 0x65, 0x66, 0xB9, 0x0B, 0xD2, 0x8F, 0x40, 0x5C, 0x30, 0x06, 0x86, 0x38, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0x03, 0x33, 0x18, 0xF9, 0x8D, 0x24, 0xD9, 0x59, 0x7F, 0xB3, 0xB3, 0xF2, 0x83, 0xC9,
    0xE7, 0x48, 0x6C, 0x73, 0x82, 0xE2, 0xCC, 0xDC, 0x92, 0x42, 0xE0, 0x10, 0xFA, 0xC8, 0xCA, 0xCA,
    0x00, 0x0B, 0xA1, 0x8F, 0xE0, 0xD0, 0x54, 0x06, 0x87, 0xD0, 0x47, 0x56, 0x4E, 0x06, 0x58, 0x08,
    0x7D, 0x64, 0xE5, 0x66, 0x60, 0xE5, 0x56, 0x66, 0xE5, 0xE1, 0x62, 0xE5, 0xF9, 0xC8, 0xCA, 0xCB,
    0xC0, 0x20, 0x6A, 0xA4, 0x2C, 0x63, 0x29, 0xA7, 0xEC, 0x20, 0xA9, 0xE5, 0x2E, 0x62, 0xE8, 0xC7,
    0x6F, 0x11, 0xCA, 0x65, 0x1F, 0xC3, 0xEA, 0x96, 0xCC, 0xE0, 0x9B, 0xE5, 0x1D, 0x52, 0xE8, 0x16,
    0x5D, 0xE1, 0x98, 0x54, 0x6F, 0x93, 0xD9, 0x66, 0x5E, 0xD0, 0x6B, 0x54, 0x3E, 0x45, 0xB7, 0x6E,
    0xB6, 0x46, 0xEB, 0xA2, 0xE2, 0x9E, 0x95, 0x79, 0x93, 0x37, 0x64, 0xCE, 0xDA, 0x9E, 0x02, 0x09,
    0x30, 0x7E, 0x66, 0x26, 0x49, 0x66, 0x66, 0x65, 0x66, 0x16, 0x5D, 0x66, 0x56, 0x73, 0x66, 0x36,
    0x47, 0x66, 0x76, 0x6F, 0x66, 0x8E, 0xAD, 0xCC, 0x9C, 0xFB, 0x99, 0xB9, 0x4E, 0x32, 0x73, 0x5F,
    0x66, 0xE6, 0xB9, 0xCB, 0xCC, 0xFB, 0x9C, 0x99, 0xEF, 0x23, 0x2C, 0xC0, 0xF8, 0x99, 0x85, 0x24,
    0x99, 0x85, 0x95, 0x59, 0x60, 0xA1, 0xCD, 0x05, 0x0E, 0x6D, 0x2E, 0x70, 0x68, 0x73, 0x21, 0x42,
    0x9B, 0x93, 0x0B, 0x83, 0x44, 0x88, 0x03, 0x00, 0x5B, 0x79, 0x66, 0xB1, 0xF7, 0x79, 0x20, 0xA1,
    0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82,
};

static u8 test_python_channel(u32 x, u32 y, u32 channel)
{
    switch (channel) {
    case 0:
        return (u8) (x * 7 + y * 3);
    case 1:
        return (u8) (x * y + 50);
    case 2:
        return (u8) ((x ^ y) * 5);
    default:
        return (u8) (255 - x * 9 - y * 2);
    }
}

// ---- Utilidades ------------------------------------------------------------------------------

// Gerador determinístico (splitmix64): os testes sempre veem os mesmos dados.
static u64 test_random(u64 *state)
{
    *state += 0x9E3779B97F4A7C15ull;
    return hash_u64(*state);
}

static Str8 test_bytes(const u8 *data, u64 len) { return str8(data, len); }

typedef enum : u8 {
    TEST_NOISE,
    TEST_GRADIENT,
    TEST_FLAT,
    TEST_INTERFACE, // fundo, cartões com borda e "texto" escuro em faixas
} TestPattern;

// Imagem de teste; o byte alto de cada pixel é aleatório (a codificação precisa ignorá-lo).
static Bitmap test_image(Arena *arena, i32 width, i32 height, i32 stride, TestPattern pattern,
                         u64 seed)
{
    Bitmap image = {.pixels = PUSH_ARRAY(arena, Color, (u64) stride * (u64) height),
                    .width = width,
                    .height = height,
                    .stride = stride};
    u64 rng = seed;
    for (i32 y = 0; y < height; y++) {
        for (i32 x = 0; x < stride; x++) {
            u64 r = test_random(&rng);
            u32 rgb = 0;
            switch (pattern) {
            case TEST_NOISE:
                rgb = (u32) r;
                break;
            case TEST_GRADIENT:
                rgb = ((u32) (x * 255 / MAX(width - 1, 1)) << 16u) |
                      ((u32) (y * 255 / MAX(height - 1, 1)) << 8u) | ((u32) (x + y) & 255u);
                break;
            case TEST_FLAT:
                rgb = 0x3A7BD5u;
                break;
            case TEST_INTERFACE: {
                bool card = x % 160 >= 12 && y % 120 >= 10;
                bool border = card && (x % 160 == 12 || y % 120 == 10);
                bool text_band = card && y % 24 >= 6 && y % 24 < 17 && x % 160 < 140;
                rgb = border ? 0xD9D6CEu : (card ? 0xFFFFFFu : 0xF7F6F2u);
                if (text_band && (r >> 32u) % 3 == 0) {
                    u32 gray = 0x20u + (u32) ((r >> 40u) % 0xC0u);
                    rgb = (gray << 16u) | (gray << 8u) | gray;
                }
                break;
            }
            }
            // Fora da largura (stride > width) fica lixo, que também precisa ser ignorado.
            image.pixels[(u64) y * (u64) stride + (u64) x] =
                x < width ? ((u32) (r >> 32u) & 0xFF000000u) | rgb : (u32) r;
        }
    }
    return image;
}

// Os canais RGB de `expected` (o byte alto é ignorado, como na codificação) conferem com
// `decoded`, que precisa ter alfa 0xFF e stride == width.
static bool test_same_rgb(Bitmap expected, Bitmap decoded)
{
    if (decoded.pixels == nullptr || decoded.width != expected.width ||
        decoded.height != expected.height || decoded.stride != decoded.width) {
        return false;
    }
    for (i32 y = 0; y < expected.height; y++) {
        for (i32 x = 0; x < expected.width; x++) {
            Color e = expected.pixels[(u64) y * (u64) expected.stride + (u64) x];
            Color d = decoded.pixels[(u64) y * (u64) decoded.stride + (u64) x];
            if (d != (0xFF000000u | (e & 0x00FFFFFFu))) {
                return false;
            }
        }
    }
    return true;
}

static bool test_bitmap_is_zero(Bitmap bitmap)
{
    return bitmap.pixels == nullptr && bitmap.width == 0 && bitmap.height == 0 &&
           bitmap.stride == 0;
}

// A decodificação falhou com uma mensagem que contém `fragment` e devolveu o bitmap zerado.
// Quando não confere, mostra a mensagem real.
static bool test_rejected(PNG_Decoded decoded, const char *fragment)
{
    Str8 needle = str8_cstr(fragment);
    bool found = decoded.error.len > 0 && str8_find(decoded.error, needle, 0) < decoded.error.len;
    bool ok = found && test_bitmap_is_zero(decoded.bitmap);
    if (!ok) {
        fprintf(stderr, "    esperado erro com \"%s\", veio \"%.*s\"\n", fragment,
                (int) decoded.error.len,
                decoded.error.len > 0 ? (const char *) decoded.error.data : "");
    }
    return ok;
}

static bool test_accepted(PNG_Decoded decoded, u32 width, u32 height)
{
    bool ok = decoded.error.len == 0 && decoded.bitmap.pixels != nullptr &&
              decoded.bitmap.width == (i32) width && decoded.bitmap.height == (i32) height &&
              decoded.bitmap.stride == (i32) width;
    if (!ok) {
        fprintf(stderr, "    esperado sucesso %ux%u, veio \"%.*s\"\n", width, height,
                (int) decoded.error.len,
                decoded.error.len > 0 ? (const char *) decoded.error.data : "");
    }
    return ok;
}

// ---- Montagem de arquivos --------------------------------------------------------------------

typedef struct TestFile {
    u8 *data;
    u64 len;
    u64 capacity;
} TestFile;

static TestFile test_file_begin(Arena *arena, u64 capacity, bool signature)
{
    TestFile file = {PUSH_ARRAY(arena, u8, capacity), 0, capacity};
    if (signature) {
        ASSERT(capacity >= PNG_SIGNATURE_SIZE);
        memcpy(file.data, png_signature, PNG_SIGNATURE_SIZE);
        file.len = PNG_SIGNATURE_SIZE;
    }
    return file;
}

static void test_file_bytes(TestFile *file, const u8 *data, u64 len)
{
    ASSERT(file->capacity - file->len >= len);
    if (len > 0) {
        memcpy(file->data + file->len, data, len);
    }
    file->len += len;
}

static void test_file_be32(TestFile *file, u32 value)
{
    u8 bytes[4];
    png_write_be32(bytes, value);
    test_file_bytes(file, bytes, 4);
}

static void test_file_chunk(TestFile *file, const char type[static 4], const u8 *data, u32 len)
{
    u64 start = file->len;
    test_file_be32(file, len);
    test_file_bytes(file, (const u8 *) type, 4);
    test_file_bytes(file, data, len);
    test_file_be32(file, png_crc32(file->data + start + 4, (u64) len + 4));
}

static void test_file_ihdr(TestFile *file, u32 width, u32 height, u8 depth, u8 color, u8 interlace)
{
    u8 ihdr[PNG_IHDR_SIZE] = {0};
    png_write_be32(ihdr, width);
    png_write_be32(ihdr + 4, height);
    ihdr[8] = depth;
    ihdr[9] = color;
    ihdr[12] = interlace;
    test_file_chunk(file, "IHDR", ihdr, PNG_IHDR_SIZE);
}

static Str8 test_file_str(TestFile file) { return str8(file.data, file.len); }

// PNG mínimo: assinatura, IHDR de 8 bits sem entrelaçamento, um IDAT e IEND.
static Str8 test_png(Arena *arena, u32 width, u32 height, u8 color, Str8 zlib)
{
    TestFile file = test_file_begin(arena, zlib.len + 64, true);
    test_file_ihdr(&file, width, height, 8, color, 0);
    test_file_chunk(&file, "IDAT", zlib.data, (u32) zlib.len);
    test_file_chunk(&file, "IEND", nullptr, 0);
    return test_file_str(file);
}

// Fluxo zlib com os dados em blocos armazenados: o caminho mais direto até as linhas.
static Str8 test_zlib_stored(Arena *arena, const u8 *data, u64 len)
{
    TestFile out = test_file_begin(arena, len + (len / 65535 + 1) * 5 + 6, false);
    test_file_bytes(&out, (const u8[]) {0x78, 0x01}, 2);
    u64 done = 0;
    do {
        u64 block = MIN(len - done, 65535u);
        u8 header[5] = {done + block == len ? 1 : 0, (u8) block, (u8) (block >> 8u), (u8) ~block,
                        (u8) (~block >> 8u)};
        test_file_bytes(&out, header, 5);
        test_file_bytes(&out, data + done, block);
        done += block;
    } while (done < len);
    test_file_be32(&out, png_adler32(data, len));
    return test_file_str(out);
}

// Recalcula o CRC de cada chunk enquanto os tamanhos continuarem coerentes.
static void test_fix_crcs(u8 *data, u64 len)
{
    u64 pos = PNG_SIGNATURE_SIZE;
    while (pos <= len && len - pos >= PNG_CHUNK_OVERHEAD) {
        u32 chunk_len = png_read_be32(data + pos);
        if (chunk_len > len - pos - PNG_CHUNK_OVERHEAD) {
            break;
        }
        png_write_be32(data + pos + 8 + chunk_len, png_crc32(data + pos + 4, (u64) chunk_len + 4));
        pos += PNG_CHUNK_OVERHEAD + chunk_len;
    }
}

// Conteúdo dos IDATs de um arquivo válido, concatenado.
static Str8 test_idat_payload(Arena *arena, Str8 file)
{
    TestFile out = test_file_begin(arena, file.len, false);
    u64 pos = PNG_SIGNATURE_SIZE;
    while (file.len - pos >= PNG_CHUNK_OVERHEAD) {
        u32 len = png_read_be32(file.data + pos);
        if (memcmp(file.data + pos + 4, "IDAT", 4) == 0) {
            test_file_bytes(&out, file.data + pos + 8, len);
        }
        pos += PNG_CHUNK_OVERHEAD + len;
    }
    return test_file_str(out);
}

// ---- Fluxos deflate forjados -----------------------------------------------------------------

typedef struct TestBits {
    u8 data[8192];
    u32 len;
    u64 pending;
    u32 count;
} TestBits;

static void test_bits(TestBits *bits, u32 value, u32 count)
{
    bits->pending |= (u64) value << bits->count;
    bits->count += count;
    while (bits->count >= 8) {
        ASSERT(bits->len < sizeof(bits->data));
        bits->data[bits->len++] = (u8) bits->pending;
        bits->pending >>= 8u;
        bits->count -= 8;
    }
}

// Um código de Huffman vai do bit mais significativo para o menos.
static void test_bits_code(TestBits *bits, u32 code, u32 length)
{
    for (u32 i = 0; i < length; i++) {
        test_bits(bits, (code >> (length - 1 - i)) & 1u, 1);
    }
}

// Fecha o fluxo: completa o byte, põe o cabeçalho zlib na frente e, no fim, o Adler-32 de
// `expected` (a saída que o fluxo deveria produzir).
static Str8 test_bits_zlib(Arena *arena, TestBits *bits, const u8 *expected, u64 expected_len)
{
    if (bits->count > 0) {
        test_bits(bits, 0, 8 - bits->count);
    }
    TestFile out = test_file_begin(arena, bits->len + 6, false);
    test_file_bytes(&out, (const u8[]) {0x78, 0x01}, 2);
    test_file_bytes(&out, bits->data, bits->len);
    test_file_be32(&out, png_adler32(expected, expected_len));
    return test_file_str(out);
}

// Código de literais/comprimentos fixo, direto da tabela da RFC 1951 (3.2.6).
static void test_fixed_symbol(TestBits *bits, u32 symbol)
{
    if (symbol < 144) {
        test_bits_code(bits, 0x30 + symbol, 8);
    } else if (symbol < 256) {
        test_bits_code(bits, 0x190 + symbol - 144, 9);
    } else if (symbol < 280) {
        test_bits_code(bits, symbol - 256, 7);
    } else {
        test_bits_code(bits, 0xC0 + symbol - 280, 8);
    }
}

static void test_fixed_match(TestBits *bits, u32 length, u32 distance)
{
    u32 ls = 0;
    while (ls + 1 < PNG_DEFLATE_LENGTH_SYMBOLS && png_length_base[ls + 1] <= length) {
        ls++;
    }
    u32 ds = 0;
    while (ds + 1 < PNG_DEFLATE_DIST_SYMBOLS && png_dist_base[ds + 1] <= distance) {
        ds++;
    }
    test_fixed_symbol(bits, 257 + ls);
    test_bits(bits, length - png_length_base[ls], png_length_extra[ls]);
    test_bits_code(bits, ds, 5);
    test_bits(bits, distance - png_dist_base[ds], png_dist_extra[ds]);
}

// Códigos canônicos (RFC 1951, 3.2.2), com o bit mais significativo primeiro.
static void test_canonical_codes(const u8 *lengths, u32 count, u32 *codes)
{
    u32 length_count[16] = {0};
    for (u32 i = 0; i < count; i++) {
        length_count[lengths[i]]++;
    }
    length_count[0] = 0;
    u32 next[16] = {0};
    u32 code = 0;
    for (u32 bits = 1; bits < 16; bits++) {
        code = (code + length_count[bits - 1]) << 1u;
        next[bits] = code;
    }
    for (u32 i = 0; i < count; i++) {
        codes[i] = lengths[i] != 0 ? next[lengths[i]]++ : 0;
    }
}

// Cabeçalho de bloco dinâmico. O código dos comprimentos é sempre o mesmo, completo: os
// símbolos 0..12 com 4 bits e 13..18 com 5 bits (13/16 + 6/32 = 1).
static void test_dynamic_header(TestBits *bits, bool final, u32 hlit, u32 hdist,
                                u32 code_length_codes[static 19])
{
    static const u8 order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    u8 lengths[19];
    for (u32 symbol = 0; symbol < 19; symbol++) {
        lengths[symbol] = symbol <= 12 ? 4 : 5;
    }
    test_canonical_codes(lengths, 19, code_length_codes);
    test_bits(bits, final ? 1u : 0u, 1);
    test_bits(bits, 2, 2);
    test_bits(bits, hlit - 257, 5);
    test_bits(bits, hdist - 1, 5);
    test_bits(bits, 19 - 4, 4);
    for (u32 i = 0; i < 19; i++) {
        test_bits(bits, lengths[order[i]], 3);
    }
}

// Um símbolo do código dos comprimentos; 16, 17 e 18 levam `extra` (2, 3 e 7 bits).
static void test_code_length(TestBits *bits, const u32 code_length_codes[static 19], u32 symbol,
                             u32 extra)
{
    test_bits_code(bits, code_length_codes[symbol], symbol <= 12 ? 4 : 5);
    if (symbol == 16) {
        test_bits(bits, extra, 2);
    } else if (symbol == 17) {
        test_bits(bits, extra, 3);
    } else if (symbol == 18) {
        test_bits(bits, extra, 7);
    }
}

// Cabeçalho dinâmico completo, com cada comprimento escrito como símbolo próprio.
static void test_dynamic_tables(TestBits *bits, const u8 *litlen, u32 hlit, const u8 *dist,
                                u32 hdist)
{
    u32 codes[19];
    test_dynamic_header(bits, true, hlit, hdist, codes);
    for (u32 i = 0; i < hlit; i++) {
        test_code_length(bits, codes, litlen[i], 0);
    }
    for (u32 i = 0; i < hdist; i++) {
        test_code_length(bits, codes, dist[i], 0);
    }
}

static bool test_inflate_gives(Arena *arena, Str8 zlib, const u8 *expected, u64 expected_len)
{
    u8 *out = PUSH_ARRAY(arena, u8, expected_len);
    Str8 error = png_zlib_decompress(zlib.data, zlib.len, out, expected_len);
    if (error.len > 0) {
        fprintf(stderr, "    inflate falhou: %.*s\n", (int) error.len, (const char *) error.data);
        return false;
    }
    return memcmp(out, expected, expected_len) == 0;
}

static bool test_inflate_fails(Arena *arena, Str8 zlib, u64 out_len, const char *fragment)
{
    u8 *out = PUSH_ARRAY(arena, u8, out_len);
    Str8 error = png_zlib_decompress(zlib.data, zlib.len, out, out_len);
    bool ok = error.len > 0 && str8_find(error, str8_cstr(fragment), 0) < error.len;
    if (!ok) {
        fprintf(stderr, "    esperado erro com \"%s\", veio \"%.*s\"\n", fragment, (int) error.len,
                error.len > 0 ? (const char *) error.data : "");
    }
    return ok;
}

// ---- Verificações ----------------------------------------------------------------------------

TEST(test_checksums)
{
    CHECK_EQ_INT(png_crc32((const u8 *) "123456789", 9), 0xCBF43926u);
    CHECK_EQ_INT(png_crc32((const u8 *) "IEND", 4), 0xAE426082u);
    CHECK_EQ_INT(png_crc32(nullptr, 0), 0);

    // A tabela feita em tempo de compilação confere com o cálculo bit a bit.
    bool table_ok = true;
    for (u32 n = 0; n < 256; n++) {
        u32 c = n;
        for (u32 k = 0; k < 8; k++) {
            c = (c & 1u) != 0 ? 0xEDB88320u ^ (c >> 1u) : c >> 1u;
        }
        table_ok = table_ok && png_crc_table[n] == c;
    }
    CHECK(table_ok);

    CHECK_EQ_INT(png_adler32((const u8 *) "Wikipedia", 9), 0x11E60398u);
    CHECK_EQ_INT(png_adler32(nullptr, 0), 1);
    // Muitos bytes 0xFF: a redução adiada (blocos de 5552) dá o mesmo que reduzir a cada byte.
    Arena *arena = arena_create(0);
    u64 len = 100003;
    u8 *data = PUSH_ARRAY(arena, u8, len);
    memset(data, 0xFF, len);
    u32 a = 1;
    u32 b = 0;
    for (u64 i = 0; i < len; i++) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    CHECK_EQ_INT(png_adler32(data, len), (b << 16u) | a);
    arena_destroy(arena);
}

// ---- Codificação: ida e volta ------------------------------------------------------------------

// Codifica, confere a assinatura e o IHDR e decodifica de volta.
static bool test_roundtrip_one(Arena *arena, Bitmap image)
{
    Str8 file = png_encode(arena, image);
    bool ok = file.len > PNG_SIGNATURE_SIZE + 3 * PNG_CHUNK_OVERHEAD + PNG_IHDR_SIZE &&
              memcmp(file.data, png_signature, PNG_SIGNATURE_SIZE) == 0 &&
              memcmp(file.data + 12, "IHDR", 4) == 0 &&
              png_read_be32(file.data + 16) == (u32) image.width &&
              png_read_be32(file.data + 20) == (u32) image.height && file.data[24] == 8 &&
              file.data[25] == PNG_COLOR_RGB && file.data[26] == 0 && file.data[27] == 0 &&
              file.data[28] == 0;
    PNG_Decoded decoded = png_decode(arena, file);
    return ok && decoded.error.len == 0 && test_same_rgb(image, decoded.bitmap);
}

TEST(test_roundtrip)
{
    Arena *arena = arena_create(0);
    struct {
        i32 width;
        i32 height;
        TestPattern pattern;
    } cases[] = {
        {1, 1, TEST_NOISE},       {1, 1, TEST_FLAT},       {2, 2, TEST_NOISE},
        {3, 5, TEST_NOISE},       {17, 9, TEST_GRADIENT},  {333, 7, TEST_NOISE},
        {1, 40, TEST_GRADIENT},   {257, 1, TEST_NOISE},    {64, 48, TEST_GRADIENT},
        {61, 37, TEST_NOISE},     {200, 150, TEST_FLAT},   {321, 243, TEST_INTERFACE},
        {999, 3, TEST_INTERFACE}, {7, 301, TEST_GRADIENT},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        u64 mark = arena_pos(arena);
        Bitmap image = test_image(arena, cases[i].width, cases[i].height, cases[i].width,
                                  cases[i].pattern, 100 + i);
        bool ok = test_roundtrip_one(arena, image);
        if (!ok) {
            fprintf(stderr, "    falhou: %dx%d, padrão %u\n", cases[i].width, cases[i].height,
                    cases[i].pattern);
        }
        CHECK(ok);
        arena_pop_to(arena, mark);
    }

    // Linhas que se repetem a cada 30 (46 110 bytes filtrados): a repetição exata fica além
    // da janela de 32 KiB, e um casamento com ela seria inválido.
    Bitmap far = test_image(arena, 512, 128, 512, TEST_NOISE, 7);
    for (i32 y = 30; y < far.height; y++) {
        memcpy(far.pixels + (u64) y * 512, far.pixels + (u64) (y % 30) * 512, 512 * sizeof(Color));
    }
    CHECK(test_roundtrip_one(arena, far));
    arena_destroy(arena);
}

// RGBA: o alfa de cada pixel volta igual (com 0, meio e cheio), e as cores também.
TEST(test_roundtrip_rgba)
{
    Arena *arena = arena_create(0);
    Bitmap image = test_image(arena, 61, 37, 64, TEST_NOISE, 9);
    for (i32 y = 0; y < image.height; y++) {
        for (i32 x = 0; x < image.width; x++) {
            Color *pixel = image.pixels + (u64) y * (u64) image.stride + (u64) x;
            u32 alpha = (u32) ((x * 7 + y * 13) % 256);
            *pixel = (*pixel & 0x00FFFFFFu) | alpha << 24u;
        }
    }
    PNG_Decoded back = png_decode(arena, png_encode_rgba(arena, image));
    CHECK_EQ_INT(back.error.len, 0);
    CHECK_EQ_INT(back.bitmap.width, image.width);
    CHECK_EQ_INT(back.bitmap.height, image.height);
    bool same = back.error.len == 0;
    for (i32 y = 0; same && y < image.height; y++) {
        for (i32 x = 0; x < image.width; x++) {
            same = same && back.bitmap.pixels[(u64) y * (u64) back.bitmap.stride + (u64) x] ==
                               image.pixels[(u64) y * (u64) image.stride + (u64) x];
        }
    }
    CHECK(same);
    arena_destroy(arena);
}

TEST(test_roundtrip_stride)
{
    Arena *arena = arena_create(0);
    // A mesma imagem com stride > width (lixo na sobra) e compacta gera os mesmos bytes.
    Bitmap wide = test_image(arena, 45, 31, 52, TEST_INTERFACE, 3);
    Bitmap compact = test_image(arena, 45, 31, 45, TEST_FLAT, 0);
    for (i32 y = 0; y < wide.height; y++) {
        memcpy(compact.pixels + (u64) y * 45, wide.pixels + (u64) y * 52, 45 * sizeof(Color));
    }
    Str8 a = png_encode(arena, wide);
    Str8 b = png_encode(arena, compact);
    CHECK(str8_equal(a, b));
    PNG_Decoded decoded = png_decode(arena, a);
    CHECK(decoded.error.len == 0 && test_same_rgb(wide, decoded.bitmap));
    arena_destroy(arena);
}

TEST(test_encode_deterministic)
{
    Arena *arena = arena_create(0);
    Bitmap image = test_image(arena, 130, 90, 130, TEST_INTERFACE, 11);
    Str8 first = png_encode(arena, image);

    // Suja a arena de rascunho que o codificador usa: nada pode depender de memória velha.
    TempArena dirty = scratch_begin(nullptr, 0);
    memset(arena_push_no_zero(dirty.arena, MB(3), 1), 0xA5, MB(3));
    scratch_end(dirty);

    Str8 second = png_encode(arena, image);
    CHECK(str8_equal(first, second));
    arena_destroy(arena);
}

TEST(test_encode_reference_bytes)
{
    // Os mesmos bytes em todo compilador e sistema (o build.sh check compara as capturas do
    // Linux e do Windows byte a byte): tamanho e CRC-32 da codificação de uma imagem fixa. Se
    // o codificador mudar de propósito, atualize os dois valores.
    Arena *arena = arena_create(0);
    Str8 file = png_encode(arena, test_image(arena, 200, 150, 200, TEST_INTERFACE, 77));
    u32 crc = png_crc32(file.data, file.len);
    if (file.len != 11063 || crc != 0xEFC049B0u) {
        fprintf(stderr, "    referência: %llu bytes, CRC %08X\n", (unsigned long long) file.len,
                crc);
    }
    CHECK_EQ_INT(file.len, 11063);
    CHECK_EQ_INT(crc, 0xEFC049B0u);
    arena_destroy(arena);
}

// Paeth como no texto da especificação, independente do usado pelo módulo.
static i32 test_paeth(i32 a, i32 b, i32 c)
{
    i32 p = a + b - c;
    i32 pa = abs(p - a);
    i32 pb = abs(p - b);
    i32 pc = abs(p - c);
    if (pa <= pb && pa <= pc) {
        return a;
    }
    if (pb <= pc) {
        return b;
    }
    return c;
}

TEST(test_paeth_exhaustive)
{
    // A forma simplificada e sem desvios do módulo é idêntica à da norma nas 2^24 combinações
    // (os empates entre b e c, por exemplo, só aparecem quando 2a + b = 3c).
    u32 mismatches = 0;
    for (i32 a = 0; a < 256; a++) {
        for (i32 b = 0; b < 256; b++) {
            for (i32 c = 0; c < 256; c++) {
                if (png_paeth((u8) a, (u8) b, (u8) c) != test_paeth(a, b, c)) {
                    mismatches++;
                }
            }
        }
    }
    CHECK_EQ_INT(mismatches, 0);
}

static i32 test_predict(u32 filter, i32 a, i32 b, i32 c)
{
    switch (filter) {
    case 1:
        return a;
    case 2:
        return b;
    case 3:
        return (a + b) / 2;
    case 4:
        return test_paeth(a, b, c);
    default:
        return 0;
    }
}

TEST(test_encode_filter_choice)
{
    Arena *arena = arena_create(0);
    // Cada linha é montada para que um filtro (y % 5) deixe só resíduos pequenos; o
    // codificador precisa escolher, linha a linha, o filtro de menor soma de |byte como i8|
    // (no empate, o de menor número), conferido aqui com uma implementação independente.
    const u32 width = 40;
    const u32 height = 60;
    const u32 row_len = width * 3;
    Bitmap image = test_image(arena, (i32) width, (i32) height, (i32) width, TEST_FLAT, 0);
    u8 *rows = PUSH_ARRAY(arena, u8, (u64) (height + 1) * row_len); // linha 0: zeros acima
    u64 rng = 5;
    for (u32 y = 0; y < height; y++) {
        const u8 *prior = rows + (u64) y * row_len;
        u8 *row = rows + (u64) (y + 1) * row_len;
        for (u32 i = 0; i < row_len; i++) {
            i32 a = i >= 3 ? row[i - 3] : 0;
            i32 c = i >= 3 ? prior[i - 3] : 0;
            i32 residual = (i32) (test_random(&rng) % 5) - 2;
            row[i] = (u8) (test_predict(y % 5, a, prior[i], c) + residual);
        }
        for (u32 x = 0; x < width; x++) {
            const u8 *rgb = row + 3 * (u64) x;
            image.pixels[(u64) y * width + x] = color_rgba(rgb[0], rgb[1], rgb[2], 0xFF);
        }
    }

    Str8 file = png_encode(arena, image);
    Str8 zlib = test_idat_payload(arena, file);
    u64 raw_len = (u64) height * (1 + row_len);
    u8 *raw = PUSH_ARRAY(arena, u8, raw_len);
    CHECK(png_zlib_decompress(zlib.data, zlib.len, raw, raw_len).len == 0);

    bool choices_ok = true;
    u32 used = 0;
    for (u32 y = 0; y < height; y++) {
        const u8 *prior = rows + (u64) y * row_len;
        const u8 *row = rows + (u64) (y + 1) * row_len;
        u32 best = 0;
        i64 best_cost = INT64_MAX;
        for (u32 filter = 0; filter < 5; filter++) {
            i64 cost = 0;
            for (u32 i = 0; i < row_len; i++) {
                i32 a = i >= 3 ? row[i - 3] : 0;
                i32 c = i >= 3 ? prior[i - 3] : 0;
                u8 filtered = (u8) (row[i] - test_predict(filter, a, prior[i], c));
                cost += filtered < 128 ? filtered : 256 - filtered; // |byte lido como i8|
            }
            if (cost < best_cost) {
                best_cost = cost;
                best = filter;
            }
        }
        u8 chosen = raw[(u64) y * (1 + row_len)];
        choices_ok = choices_ok && chosen == best;
        used |= 1u << chosen;
    }
    CHECK(choices_ok);
    CHECK_EQ_INT(used, 0x1F); // os cinco filtros aparecem

    PNG_Decoded decoded = png_decode(arena, file);
    CHECK(decoded.error.len == 0 && test_same_rgb(image, decoded.bitmap));
    arena_destroy(arena);
}

TEST(test_encode_short_match_cost)
{
    Arena *arena = arena_create(0);
    PNG_Deflate *deflate = PUSH_STRUCT(arena, PNG_Deflate);
    png_deflate_init_tables(deflate);
    // Um casamento de 3 bytes custa 7 + 5 + os bits extras da distância; três literais custam
    // 24 (bytes < 144) a 27 bits (bytes ≥ 144). Só vale quando custa estritamente menos.
    const u8 low[3] = {0x10, 0x20, 0x30};
    const u8 high[3] = {0xF0, 0xF1, 0xF2};
    CHECK(png_deflate_match_pays(deflate, low, 0, (PNG_Match) {3, 1}));      // 12 < 24
    CHECK(png_deflate_match_pays(deflate, low, 0, (PNG_Match) {3, 8192}));   // 23 < 24
    CHECK(!png_deflate_match_pays(deflate, low, 0, (PNG_Match) {3, 8193}));  // 24 = 24
    CHECK(!png_deflate_match_pays(deflate, low, 0, (PNG_Match) {3, 32768})); // 25 > 24
    CHECK(png_deflate_match_pays(deflate, high, 0, (PNG_Match) {3, 32768})); // 25 < 27
    CHECK(png_deflate_match_pays(deflate, low, 0, (PNG_Match) {4, 32768}));  // 4+: sempre
    arena_destroy(arena);
}

TEST(test_encode_compresses)
{
    Arena *arena = arena_create(0);
    // Uma tela lisa vira quase nada: cada 258 bytes de zeros filtrados custam ~13 bits.
    Bitmap flat = test_image(arena, 800, 600, 800, TEST_FLAT, 0);
    Str8 file = png_encode(arena, flat);
    u64 raw = (u64) 800 * 600 * 3;
    CHECK(file.len * 100 < raw);
    PNG_Decoded decoded = png_decode(arena, file);
    CHECK(decoded.error.len == 0 && test_same_rgb(flat, decoded.bitmap));

    // Algo parecido com uma interface também comprime bem.
    Bitmap ui = test_image(arena, 640, 480, 640, TEST_INTERFACE, 21);
    file = png_encode(arena, ui);
    CHECK(file.len * 5 < (u64) 640 * 480 * 3);
    decoded = png_decode(arena, file);
    CHECK(decoded.error.len == 0 && test_same_rgb(ui, decoded.bitmap));
    arena_destroy(arena);
}

// ---- Decodificação: arquivos de outro codificador ----------------------------------------------

static bool test_python_matches(Arena *arena, Str8 file, u32 width, u32 height, u32 channels)
{
    PNG_Decoded decoded = png_decode(arena, file);
    if (!test_accepted(decoded, width, height)) {
        return false;
    }
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            u8 alpha = channels == 4 ? test_python_channel(x, y, 3) : 0xFF;
            Color expected = color_rgba(test_python_channel(x, y, 0), test_python_channel(x, y, 1),
                                        test_python_channel(x, y, 2), alpha);
            if (decoded.bitmap.pixels[y * width + x] != expected) {
                return false;
            }
        }
    }
    return true;
}

TEST(test_decode_python)
{
    Arena *arena = arena_create(0);
    CHECK(test_python_matches(arena, test_bytes(test_python_stored, sizeof(test_python_stored)), 13,
                              11, 3));
    CHECK(test_python_matches(arena, test_bytes(test_python_dynamic, sizeof(test_python_dynamic)),
                              24, 16, 3));
    CHECK(test_python_matches(arena, test_bytes(test_python_rgba, sizeof(test_python_rgba)), 9, 7,
                              4));
    CHECK(test_python_matches(arena, test_bytes(test_python_fixed, sizeof(test_python_fixed)), 20,
                              10, 3));
    arena_destroy(arena);
}

// ---- Decodificação: arquivos corrompidos -------------------------------------------------------

// Cópia modificável de um arquivo.
static u8 *test_copy(Arena *arena, Str8 file)
{
    u8 *copy = PUSH_ARRAY(arena, u8, file.len);
    memcpy(copy, file.data, file.len);
    return copy;
}

TEST(test_decode_rejects_structure)
{
    Arena *arena = arena_create(0);
    Str8 rgba = test_bytes(test_python_rgba, sizeof(test_python_rgba));

    CHECK(test_rejected(png_decode(arena, (Str8) {0}), "assinatura"));
    for (u32 i = 0; i < PNG_SIGNATURE_SIZE; i++) {
        u8 *data = test_copy(arena, rgba);
        data[i] ^= 0x20u;
        CHECK(test_rejected(png_decode(arena, str8(data, rgba.len)), "assinatura"));
    }

    // CRC: um byte trocado no IHDR e outro no próprio CRC do IDAT.
    u8 *data = test_copy(arena, rgba);
    data[17] ^= 1u;
    CHECK(test_rejected(png_decode(arena, str8(data, rgba.len)), "CRC incorreto no chunk IHDR"));
    data = test_copy(arena, rgba);
    data[rgba.len - 13] ^= 0x80u; // último byte do CRC do IDAT
    CHECK(test_rejected(png_decode(arena, str8(data, rgba.len)), "CRC incorreto no chunk IDAT"));

    // Truncado em cada posição possível.
    bool all_rejected = true;
    for (u64 cut = 0; cut < rgba.len; cut++) {
        PNG_Decoded decoded = png_decode(arena, str8(rgba.data, cut));
        all_rejected = all_rejected && decoded.error.len > 0 && test_bitmap_is_zero(decoded.bitmap);
    }
    CHECK(all_rejected);

    // Tipo de chunk que não é letra e tamanho acima de 2^31 − 1.
    data = test_copy(arena, rgba);
    data[15] = '4';
    test_fix_crcs(data, rgba.len);
    CHECK(test_rejected(png_decode(arena, str8(data, rgba.len)), "tipo de chunk inválido"));
    data = test_copy(arena, rgba);
    png_write_be32(data + 8, 0x80000000u);
    CHECK(test_rejected(png_decode(arena, str8(data, rgba.len)), "tamanho de chunk"));

    // Ordem e presença dos chunks.
    u8 pixel_row[4] = {0, 10, 20, 30}; // filtro None + um pixel RGB
    Str8 zlib = test_zlib_stored(arena, pixel_row, sizeof(pixel_row));
    u8 text[] = {'a', 0, 'b'};
    u8 ihdr_short[12] = {0};
    struct {
        const char *expected; // nullptr: o arquivo precisa ser aceito
        const char *chunks;   // sequência depois da assinatura: H=IHDR D=IDAT E=IEND ...
    } orders[] = {
        {nullptr, "HDE"},
        {nullptr, "HtDtE"}, // auxiliares conhecidos e desconhecidos são ignorados
        {nullptr, "HPDE"},  // PLTE é só sugestão em RGB
        {nullptr, "HDEx"},  // bytes depois do IEND são ignorados
        {"primeiro chunk", "tHDE"},
        {"primeiro chunk", "DHDE"},
        {"IHDR repetido", "HHDE"},
        {"IHDR com tamanho", "sDE"},
        {"IDAT ausente", "HE"},
        {"IEND ausente", "HD"},
        {"IEND com dados", "HDe"},
        {"IDATs não consecutivos", "HDtDE"},
        {"chunk crítico desconhecido (ABCD)", "HCDE"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(orders); i++) {
        TestFile file = test_file_begin(arena, 512, true);
        for (const char *c = orders[i].chunks; *c != 0; c++) {
            switch (*c) {
            case 'H':
                test_file_ihdr(&file, 1, 1, 8, PNG_COLOR_RGB, 0);
                break;
            case 's':
                test_file_chunk(&file, "IHDR", ihdr_short, sizeof(ihdr_short));
                break;
            case 'D':
                test_file_chunk(&file, "IDAT", zlib.data, (u32) zlib.len);
                break;
            case 'E':
                test_file_chunk(&file, "IEND", nullptr, 0);
                break;
            case 'e':
                test_file_chunk(&file, "IEND", text, sizeof(text));
                break;
            case 't':
                test_file_chunk(&file, "tEXt", text, sizeof(text));
                test_file_chunk(&file, "prVt", text, sizeof(text));
                break;
            case 'P':
                test_file_chunk(&file, "PLTE", (const u8[]) {1, 2, 3}, 3);
                break;
            case 'C':
                test_file_chunk(&file, "ABCD", text, sizeof(text));
                break;
            case 'x':
                test_file_bytes(&file, text, sizeof(text));
                break;
            default:
                UNREACHABLE();
            }
        }
        PNG_Decoded decoded = png_decode(arena, test_file_str(file));
        bool ok = orders[i].expected == nullptr
                      ? test_accepted(decoded, 1, 1) && decoded.bitmap.pixels[0] == 0xFF0A141Eu
                      : test_rejected(decoded, orders[i].expected);
        if (!ok) {
            fprintf(stderr, "    sequência %s\n", orders[i].chunks);
        }
        CHECK(ok);
    }
    arena_destroy(arena);
}

// As dimensões pelo IHDR, sem decodificar (nem conferir o CRC): as do arquivo; sem o IHDR
// inteiro, false; e uma bomba anunciada é lida sem custar memória, para quem chama recusar.
TEST(test_peek_size)
{
    Arena *arena = arena_create(0);
    Str8 file = png_encode(arena, test_image(arena, 7, 3, 7, TEST_NOISE, 1));
    i32 width = 0;
    i32 height = 0;
    CHECK(png_peek_size(file, &width, &height) && width == 7 && height == 3);
    u64 header = PNG_SIGNATURE_SIZE + 8 + PNG_IHDR_SIZE;
    for (u64 len = 0; len < header; len++) {
        CHECK(!png_peek_size(str8_prefix(file, len), &width, &height));
    }
    CHECK(png_peek_size(str8_prefix(file, header), &width, &height));
    u8 *bomb = PUSH_ARRAY(arena, u8, file.len);
    memcpy(bomb, file.data, file.len);
    png_write_be32(bomb + PNG_SIGNATURE_SIZE + 8, 16384);
    png_write_be32(bomb + PNG_SIGNATURE_SIZE + 12, 4096);
    CHECK(png_peek_size(str8(bomb, file.len), &width, &height) && width == 16384 && height == 4096);
    png_write_be32(bomb + PNG_SIGNATURE_SIZE + 8, 0);
    CHECK(!png_peek_size(str8(bomb, file.len), &width, &height));
    png_write_be32(bomb + PNG_SIGNATURE_SIZE + 8, 0x80000000u);
    CHECK(!png_peek_size(str8(bomb, file.len), &width, &height));
    bomb[0] = 0;
    CHECK(!png_peek_size(str8(bomb, file.len), &width, &height));
    CHECK(!png_peek_size(S8("\xFF\xD8\xFF\xE0"), &width, &height));
    arena_destroy(arena);
}

TEST(test_decode_rejects_header)
{
    Arena *arena = arena_create(0);
    u8 pixel_row[4] = {0, 1, 2, 3};
    Str8 zlib = test_zlib_stored(arena, pixel_row, sizeof(pixel_row));
    struct {
        u32 width;
        u32 height;
        u8 depth;
        u8 color;
        u8 compression;
        u8 filter;
        u8 interlace;
        const char *expected; // nullptr: aceito
    } cases[] = {
        {1, 1, 8, 2, 0, 0, 0, nullptr},
        {0, 1, 8, 2, 0, 0, 0, "dimensões inválidas"},
        {1, 0, 8, 2, 0, 0, 0, "dimensões inválidas"},
        {16385, 1, 8, 2, 0, 0, 0, "grande demais"},
        {1, 16385, 8, 2, 0, 0, 0, "grande demais"},
        {16384, 4097, 8, 2, 0, 0, 0, "grande demais"}, // passa de PNG_MAX_PIXELS
        {0x80000000u, 1, 8, 2, 0, 0, 0, "grande demais"},
        {0xFFFFFFFFu, 0xFFFFFFFFu, 8, 2, 0, 0, 0, "grande demais"},
        {1, 1, 8, 3, 0, 0, 0, "tipo de cor não suportado (3)"}, // paleta
        {1, 1, 8, 0, 0, 0, 0, "tipo de cor não suportado (0)"},
        {1, 1, 8, 4, 0, 0, 0, "tipo de cor não suportado (4)"},
        {1, 1, 8, 7, 0, 0, 0, "tipo de cor não suportado (7)"},
        {1, 1, 16, 2, 0, 0, 0, "profundidade de bits não suportada (16)"},
        {1, 1, 4, 2, 0, 0, 0, "profundidade de bits não suportada (4)"},
        {1, 1, 8, 2, 1, 0, 0, "método de compressão"},
        {1, 1, 8, 2, 0, 1, 0, "método de filtro"},
        {1, 1, 8, 2, 0, 0, 1, "entrelaçada"},
        {1, 1, 8, 2, 0, 0, 2, "método de entrelaçamento"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        TestFile file = test_file_begin(arena, 256, true);
        u8 ihdr[PNG_IHDR_SIZE];
        png_write_be32(ihdr, cases[i].width);
        png_write_be32(ihdr + 4, cases[i].height);
        ihdr[8] = cases[i].depth;
        ihdr[9] = cases[i].color;
        ihdr[10] = cases[i].compression;
        ihdr[11] = cases[i].filter;
        ihdr[12] = cases[i].interlace;
        test_file_chunk(&file, "IHDR", ihdr, PNG_IHDR_SIZE);
        test_file_chunk(&file, "IDAT", zlib.data, (u32) zlib.len);
        test_file_chunk(&file, "IEND", nullptr, 0);
        PNG_Decoded decoded = png_decode(arena, test_file_str(file));
        bool ok = cases[i].expected == nullptr ? test_accepted(decoded, 1, 1)
                                               : test_rejected(decoded, cases[i].expected);
        CHECK(ok);
    }
    arena_destroy(arena);
}

TEST(test_decode_rejects_data)
{
    Arena *arena = arena_create(0);
    const u32 width = 3;
    const u32 height = 2;
    u8 raw[2 * (1 + 3 * 3)] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 1, 9, 9, 9, 9, 9, 9, 9, 9, 9};
    Str8 good =
        test_png(arena, width, height, PNG_COLOR_RGB, test_zlib_stored(arena, raw, sizeof(raw)));
    PNG_Decoded decoded = png_decode(arena, good);
    CHECK(test_accepted(decoded, width, height));
    // Segunda linha com Sub sobre bytes 9: os pixels acumulam 9, 18, 27.
    CHECK(decoded.error.len == 0 && decoded.bitmap.pixels[5] == 0xFF1B1B1Bu);

    // Adler-32 errado (CRC do chunk recalculado: só o zlib percebe).
    u8 *data = test_copy(arena, good);
    data[good.len - 12 - 4 - 1] ^= 0x01u; // último byte do Adler-32, antes do CRC do IDAT
    test_fix_crcs(data, good.len);
    CHECK(test_rejected(png_decode(arena, str8(data, good.len)), "Adler-32"));

    // Tipo de filtro inválido.
    u8 bad_filter[sizeof(raw)];
    memcpy(bad_filter, raw, sizeof(raw));
    bad_filter[10] = 5;
    Str8 file = test_png(arena, width, height, PNG_COLOR_RGB,
                         test_zlib_stored(arena, bad_filter, sizeof(bad_filter)));
    CHECK(test_rejected(png_decode(arena, file), "tipo de filtro inválido (5)"));

    // Distância antes do início: o primeiro símbolo já é um casamento.
    TestBits bits = {0};
    test_bits(&bits, 1, 1);
    test_bits(&bits, 1, 2); // Huffman fixo
    test_fixed_symbol(&bits, 0);
    test_fixed_match(&bits, 3, 2);
    test_fixed_symbol(&bits, 256);
    file = test_png(arena, 1, 1, PNG_COLOR_RGB, test_bits_zlib(arena, &bits, raw, 4));
    CHECK(test_rejected(png_decode(arena, file), "distância"));

    // Dados a mais e a menos que o IHDR exige.
    file = test_png(arena, width, 1, PNG_COLOR_RGB, test_zlib_stored(arena, raw, sizeof(raw)));
    CHECK(test_rejected(png_decode(arena, file), "maiores que o esperado"));
    file = test_png(arena, width, 3, PNG_COLOR_RGB, test_zlib_stored(arena, raw, sizeof(raw)));
    CHECK(test_rejected(png_decode(arena, file), "menores que o esperado"));

    // Fluxo zlib cortado em cada posição (CRC sempre válido).
    Str8 zlib =
        test_idat_payload(arena, test_bytes(test_python_dynamic, sizeof(test_python_dynamic)));
    bool all_rejected = true;
    for (u64 cut = 0; cut < zlib.len; cut++) {
        decoded = png_decode(arena, test_png(arena, 24, 16, PNG_COLOR_RGB, str8(zlib.data, cut)));
        all_rejected = all_rejected && decoded.error.len > 0 && test_bitmap_is_zero(decoded.bitmap);
    }
    CHECK(all_rejected);
    decoded = png_decode(arena, test_png(arena, 24, 16, PNG_COLOR_RGB, zlib));
    CHECK(test_accepted(decoded, 24, 16));
    arena_destroy(arena);
}

// ---- Inflate: fluxos forjados ------------------------------------------------------------------

TEST(test_inflate_header)
{
    Arena *arena = arena_create(0);
    u8 one = 7;
    Str8 good = test_zlib_stored(arena, &one, 1);
    CHECK(test_inflate_gives(arena, good, &one, 1));

    struct {
        u8 cmf;
        u8 flg;
        const char *expected;
    } cases[] = {
        {0x77, 0x00, "método de compressão zlib"}, // CM = 7
        {0x88, 0x00, "janela zlib"},               // CINFO = 8
        {0x78, 0x02, "cabeçalho zlib corrompido"}, // FCHECK errado
        {0x78, 0x20, "dicionário"},                // FDICT
    };
    for (u32 i = 0; i < ARRAY_COUNT(cases); i++) {
        u8 *data = test_copy(arena, good);
        data[0] = cases[i].cmf;
        u32 flg = cases[i].flg;
        if (i != 2) {
            flg |= (31u - ((u32) cases[i].cmf * 256u + flg) % 31u) % 31u; // FCHECK válido
        }
        data[1] = (u8) flg;
        CHECK(test_inflate_fails(arena, str8(data, good.len), 1, cases[i].expected));
    }
    CHECK(test_inflate_fails(arena, str8(good.data, 1), 1, "truncado"));

    // Depois do fluxo: Adler-32 errado, bytes a mais e Adler-32 ausente.
    u8 *data = test_copy(arena, good);
    data[good.len - 1] ^= 0x40u;
    CHECK(test_inflate_fails(arena, str8(data, good.len), 1, "Adler-32"));
    TestFile longer = test_file_begin(arena, good.len + 1, false);
    test_file_bytes(&longer, good.data, good.len);
    test_file_bytes(&longer, &one, 1);
    CHECK(test_inflate_fails(arena, test_file_str(longer), 1, "dados extras"));
    CHECK(test_inflate_fails(arena, str8(good.data, good.len - 4), 1, "truncado"));
    arena_destroy(arena);
}

TEST(test_inflate_stored_and_fixed)
{
    Arena *arena = arena_create(0);
    u8 out[4] = {1, 2, 3, 4};

    // Tipo de bloco 3 (reservado).
    TestBits bits = {0};
    test_bits(&bits, 1, 1);
    test_bits(&bits, 3, 2);
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, out, 4), 4, "tipo de bloco"));

    // Bloco armazenado com NLEN que não é o complemento de LEN.
    Str8 stored = test_zlib_stored(arena, out, 4);
    u8 *data = test_copy(arena, stored);
    data[5] ^= 0x01u;
    CHECK(test_inflate_fails(arena, str8(data, stored.len), 4, "LEN e NLEN"));
    // Bloco armazenado que promete mais bytes do que há.
    CHECK(test_inflate_fails(arena, str8(stored.data, 9), 4, "truncado"));

    // Símbolos de comprimento 286/287 e distâncias 30/31 existem no código fixo, mas são
    // inválidos.
    for (u32 symbol = 286; symbol <= 287; symbol++) {
        bits = (TestBits) {0};
        test_bits(&bits, 1, 1);
        test_bits(&bits, 1, 2);
        test_fixed_symbol(&bits, 1);
        test_fixed_symbol(&bits, symbol);
        CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, out, 4), 4,
                                 "símbolo de comprimento inválido"));
    }
    for (u32 symbol = 30; symbol <= 31; symbol++) {
        bits = (TestBits) {0};
        test_bits(&bits, 1, 1);
        test_bits(&bits, 1, 2);
        test_fixed_symbol(&bits, 1);
        test_fixed_symbol(&bits, 257);
        test_bits_code(&bits, symbol, 5);
        CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, out, 4), 4,
                                 "código de distância inválido"));
    }

    // Vários blocos (o primeiro não final) e saída maior que a esperada.
    bits = (TestBits) {0};
    test_bits(&bits, 0, 1);
    test_bits(&bits, 1, 2);
    test_fixed_symbol(&bits, 1);
    test_fixed_symbol(&bits, 2);
    test_fixed_symbol(&bits, 256);
    test_bits(&bits, 1, 1);
    test_bits(&bits, 1, 2);
    test_fixed_symbol(&bits, 3);
    test_fixed_symbol(&bits, 4);
    test_fixed_symbol(&bits, 256);
    Str8 two_blocks = test_bits_zlib(arena, &bits, out, 4);
    CHECK(test_inflate_gives(arena, two_blocks, out, 4));
    CHECK(test_inflate_fails(arena, two_blocks, 3, "maiores que o esperado"));
    CHECK(test_inflate_fails(arena, two_blocks, 5, "menores que o esperado"));
    arena_destroy(arena);
}

TEST(test_inflate_matches)
{
    Arena *arena = arena_create(0);
    // Casamentos de todos os tipos (sobrepostos ou não, distância 1, comprimentos e distâncias
    // nas fronteiras dos códigos), conferidos com a cópia byte a byte da definição.
    static const u32 pairs[][2] = {
        {3, 1},   {258, 1},  {4, 2},    {10, 3},   {258, 3},   {12, 5},     {7, 7},
        {100, 8}, {257, 16}, {31, 30},  {11, 100}, {227, 300}, {258, 1000}, {18, 4096},
        {3, 1},   {9, 2},    {130, 65}, {200, 9},  {258, 258}, {13, 4097},  {5, 6000},
    };
    TestBits bits = {0};
    test_bits(&bits, 1, 1);
    test_bits(&bits, 1, 2);
    u8 *expected = PUSH_ARRAY(arena, u8, 8192);
    u64 len = 0;
    u64 rng = 99;
    for (u32 i = 0; i < 4200; i++) {
        expected[len] = (u8) test_random(&rng);
        test_fixed_symbol(&bits, expected[len]);
        len++;
    }
    for (u32 i = 0; i < ARRAY_COUNT(pairs); i++) {
        u32 length = pairs[i][0];
        u32 distance = pairs[i][1];
        ASSERT(distance <= len && len + length <= 8192);
        for (u32 k = 0; k < length; k++, len++) {
            expected[len] = expected[len - distance];
        }
        test_fixed_match(&bits, length, distance);
    }
    test_fixed_symbol(&bits, 256);
    CHECK(test_inflate_gives(arena, test_bits_zlib(arena, &bits, expected, len), expected, len));
    arena_destroy(arena);
}

TEST(test_inflate_dynamic)
{
    Arena *arena = arena_create(0);
    const u8 abab[] = {'A', 'B', 'A', 'B', 'A'};

    // Válido: A, B, EOB e o comprimento 3 com 2 bits cada (completo); um único código de
    // distância, o símbolo 0 (distância 1), com 1 bit: incompleto, mas é o caso que a RFC prevê.
    u8 litlen[258] = {0};
    litlen['A'] = 2;
    litlen['B'] = 2;
    litlen[256] = 2;
    litlen[257] = 2;
    u8 dist_one[1] = {1};
    u32 codes[258];
    test_canonical_codes(litlen, 258, codes);
    TestBits bits = {0};
    test_dynamic_tables(&bits, litlen, 258, dist_one, 1);
    test_bits_code(&bits, codes['A'], 2);
    test_bits_code(&bits, codes['B'], 2);
    test_bits_code(&bits, codes[257], 2); // comprimento 3
    test_bits_code(&bits, 0, 1);          // distância 1
    test_bits_code(&bits, codes[256], 2);
    const u8 abbbb[] = {'A', 'B', 'B', 'B', 'B'};
    CHECK(test_inflate_gives(arena, test_bits_zlib(arena, &bits, abbbb, 5), abbbb, 5));

    // Sem nenhum código de distância (um comprimento zero): só literais.
    u8 dist_none[1] = {0};
    bits = (TestBits) {0};
    test_dynamic_tables(&bits, litlen, 258, dist_none, 1);
    for (u32 i = 0; i < 5; i++) {
        test_bits_code(&bits, codes[abab[i]], 2);
    }
    test_bits_code(&bits, codes[256], 2);
    CHECK(test_inflate_gives(arena, test_bits_zlib(arena, &bits, abab, 5), abab, 5));
    // ...e um casamento nesse bloco não tem distância para decodificar.
    bits = (TestBits) {0};
    test_dynamic_tables(&bits, litlen, 258, dist_none, 1);
    test_bits_code(&bits, codes['A'], 2);
    test_bits_code(&bits, codes[257], 2);
    test_bits_code(&bits, 0, 1);
    test_bits_code(&bits, codes[256], 2);
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5,
                             "código de Huffman inválido"));

    // Árvores de literais super-inscrita, incompleta e sem fim de bloco.
    struct {
        u8 a, b, end;
        const char *expected;
    } trees[] = {
        {1, 1, 1, "super-inscrita"},
        {2, 0, 2, "incompleta"},
        {1, 1, 0, "fim"},
    };
    for (u32 i = 0; i < ARRAY_COUNT(trees); i++) {
        u8 lengths[258] = {0};
        lengths['A'] = trees[i].a;
        lengths['B'] = trees[i].b;
        lengths[256] = trees[i].end;
        bits = (TestBits) {0};
        test_dynamic_tables(&bits, lengths, 258, dist_one, 1);
        CHECK(
            test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5, trees[i].expected));
    }

    // Distâncias: super-inscrita (três códigos de 1 bit) e incompleta com mais de um código.
    u8 dist_over[3] = {1, 1, 1};
    u8 dist_partial[3] = {1, 2, 0};
    bits = (TestBits) {0};
    test_dynamic_tables(&bits, litlen, 258, dist_over, 3);
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5, "super-inscrita"));
    bits = (TestBits) {0};
    test_dynamic_tables(&bits, litlen, 258, dist_partial, 3);
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5, "incompleta"));

    // Códigos de 1 a 15 bits (EOB com 1, literais 1..13 com 2..14, literais 14 e 15 com 15):
    // os longos passam pelo caminho lento, que precisa decodificar certo e perceber o fim da
    // entrada no meio de um código.
    u8 deep[257] = {0};
    deep[256] = 1;
    for (u32 symbol = 1; symbol <= 13; symbol++) {
        deep[symbol] = (u8) (symbol + 1);
    }
    deep[14] = 15;
    deep[15] = 15;
    test_canonical_codes(deep, 257, codes);
    bits = (TestBits) {0};
    test_dynamic_tables(&bits, deep, 257, dist_one, 1);
    u32 code_start = bits.len * 8 + bits.count; // em bits, depois dos 2 bytes do zlib
    test_bits_code(&bits, codes[15], 15);
    test_bits_code(&bits, codes[13], 14);
    test_bits_code(&bits, codes[256], 1);
    const u8 deep_out[] = {15, 13};
    Str8 deep_zlib = test_bits_zlib(arena, &bits, deep_out, sizeof(deep_out));
    CHECK(test_inflate_gives(arena, deep_zlib, deep_out, sizeof(deep_out)));
    for (u64 cut = 2 + code_start / 8; cut <= 2 + (code_start + 14) / 8; cut++) {
        CHECK(test_inflate_fails(arena, str8(deep_zlib.data, cut), sizeof(deep_out), "truncado"));
    }

    // HLIT e HDIST acima do máximo.
    bits = (TestBits) {0};
    test_bits(&bits, 1, 1);
    test_bits(&bits, 2, 2);
    test_bits(&bits, 30, 5); // HLIT = 287
    test_bits(&bits, 0, 5);
    test_bits(&bits, 15, 4);
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5, "códigos demais"));
    bits = (TestBits) {0};
    test_bits(&bits, 1, 1);
    test_bits(&bits, 2, 2);
    test_bits(&bits, 0, 5);
    test_bits(&bits, 30, 5); // HDIST = 31
    test_bits(&bits, 15, 4);
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5, "códigos demais"));

    // Código dos comprimentos incompleto (só um símbolo, de 1 bit) e super-inscrito.
    for (u32 variant = 0; variant < 2; variant++) {
        bits = (TestBits) {0};
        test_bits(&bits, 1, 1);
        test_bits(&bits, 2, 2);
        test_bits(&bits, 1, 5);
        test_bits(&bits, 0, 5);
        test_bits(&bits, 19 - 4, 4);
        for (u32 i = 0; i < 19; i++) {
            test_bits(&bits, variant == 0 ? (i == 3 ? 1u : 0u) : 1u, 3);
        }
        CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5,
                                 "árvore de Huffman dos comprimentos"));
    }

    // Repetições: 16 sem comprimento anterior e 18 passando do fim (257 + 1 comprimentos).
    bits = (TestBits) {0};
    test_dynamic_header(&bits, true, 257, 1, codes);
    test_code_length(&bits, codes, 16, 0);
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5,
                             "repetição sem comprimento anterior"));
    bits = (TestBits) {0};
    test_dynamic_header(&bits, true, 257, 1, codes);
    test_code_length(&bits, codes, 18, 127); // 138 zeros
    test_code_length(&bits, codes, 18, 127); // mais 138: passa de 258
    CHECK(test_inflate_fails(arena, test_bits_zlib(arena, &bits, abab, 5), 5,
                             "repetição além do fim"));
    arena_destroy(arena);
}

// ---- Varredura de mutações ---------------------------------------------------------------------

static volatile u32 test_sink;

// Todo arquivo mutado termina em erro (com o bitmap zerado) ou numa imagem válida com as
// dimensões do IHDR do próprio arquivo. Cada pixel é lido: o ASan acusa um bitmap menor que o
// anunciado.
static bool test_mutation_outcome_ok(PNG_Decoded decoded, const u8 *data, u64 len)
{
    if (decoded.error.len > 0) {
        return test_bitmap_is_zero(decoded.bitmap);
    }
    if (len < 24) {
        return false;
    }
    u32 width = png_read_be32(data + 16);
    u32 height = png_read_be32(data + 20);
    Bitmap b = decoded.bitmap;
    if (b.pixels == nullptr || (u32) b.width != width || (u32) b.height != height ||
        b.stride != b.width) {
        return false;
    }
    u32 mix = 0;
    for (u64 i = 0; i < (u64) width * height; i++) {
        mix ^= b.pixels[i];
    }
    test_sink ^= mix;
    return true;
}

// Uma base da varredura e suas linhas filtradas, já descomprimidas.
typedef struct TestMutationBase {
    Str8 file;
    const u8 *raw;
    u64 raw_len;
} TestMutationBase;

// Uma mutação aleatória da base, alocada em `arena`.
static Str8 test_mutate(Arena *arena, TestMutationBase base, u64 *rng)
{
    Str8 file = base.file;
    u8 *data = test_copy(arena, file);
    u64 kind = test_random(rng) % 5;
    u32 count = 1 + (u32) (test_random(rng) % 4);
    switch (kind) {
    case 0: // bytes trocados em qualquer lugar (o CRC costuma pegar)
    case 1: // idem, com os CRCs corrigidos: chega ao IHDR, à ordem dos chunks e ao zlib
        for (u32 k = 0; k < count; k++) {
            data[test_random(rng) % file.len] = (u8) test_random(rng);
        }
        if (kind == 1) {
            test_fix_crcs(data, file.len);
        }
        return str8(data, file.len);
    case 2: // bits invertidos depois do IHDR, CRCs corrigidos
        for (u32 k = 0; k < count; k++) {
            u64 at = 33 + test_random(rng) % (file.len - 33);
            data[at] ^= (u8) (1u << (test_random(rng) % 8));
        }
        test_fix_crcs(data, file.len);
        return str8(data, file.len);
    case 3: { // truncado numa posição qualquer
        u64 len = test_random(rng) % file.len;
        test_fix_crcs(data, len);
        return str8(data, len);
    }
    default: { // linhas mutadas e comprimidas de novo (zlib e CRCs válidos): exercita os
               // filtros com tipos e bytes arbitrários
        u8 *lines = test_copy(arena, str8(base.raw, base.raw_len));
        for (u32 k = 0; k < count; k++) {
            lines[test_random(rng) % base.raw_len] = (u8) test_random(rng);
        }
        u64 capacity = png_zlib_bound(base.raw_len);
        u8 *compressed = PUSH_ARRAY(arena, u8, capacity);
        u64 compressed_len = png_zlib_compress(arena, lines, base.raw_len, compressed, capacity);
        return test_png(arena, png_read_be32(file.data + 16), png_read_be32(file.data + 20),
                        file.data[25], str8(compressed, compressed_len));
    }
    }
}

TEST(test_decode_mutations)
{
    Arena *arena = arena_create(0);
    // Bases de origens diferentes: o zlib do Python (armazenado, dinâmico, RGBA, fixo) e o
    // próprio codificador.
    Str8 bases[] = {
        test_bytes(test_python_stored, sizeof(test_python_stored)),
        test_bytes(test_python_dynamic, sizeof(test_python_dynamic)),
        test_bytes(test_python_rgba, sizeof(test_python_rgba)),
        test_bytes(test_python_fixed, sizeof(test_python_fixed)),
        png_encode(arena, test_image(arena, 23, 19, 23, TEST_INTERFACE, 41)),
        png_encode(arena, test_image(arena, 12, 10, 12, TEST_NOISE, 42)),
    };
    enum {
        ITERATIONS_PER_BASE = 2500
    };
    u64 rng = 0xC0FFEEull;
    u32 failures = 0;
    u32 accepted = 0;
    u32 decodes = 0;
    for (u32 b = 0; b < ARRAY_COUNT(bases); b++) {
        Str8 base = bases[b];
        // Linhas descomprimidas da base, para mutar os dados antes da compressão.
        u32 channels = base.data[25] == PNG_COLOR_RGBA ? 4 : 3;
        u64 raw_len =
            (u64) png_read_be32(base.data + 20) * (1 + png_read_be32(base.data + 16) * channels);
        Str8 zlib = test_idat_payload(arena, base);
        u8 *raw = PUSH_ARRAY(arena, u8, raw_len);
        CHECK(png_zlib_decompress(zlib.data, zlib.len, raw, raw_len).len == 0);

        TestMutationBase mutation_base = {base, raw, raw_len};
        for (u32 iteration = 0; iteration < ITERATIONS_PER_BASE; iteration++) {
            TempArena temp = temp_begin(arena);
            Str8 input = test_mutate(arena, mutation_base, &rng);
            PNG_Decoded decoded = png_decode(arena, input);
            decodes++;
            if (decoded.error.len == 0) {
                accepted++;
            }
            if (!test_mutation_outcome_ok(decoded, input.data, input.len)) {
                failures++;
                if (failures <= 3) {
                    fprintf(stderr, "    mutação %u da base %u: resultado inconsistente\n",
                            iteration, b);
                }
            }
            temp_end(temp);
        }
    }
    CHECK_EQ_INT(failures, 0);
    CHECK_EQ_INT(decodes, ARRAY_COUNT(bases) * ITERATIONS_PER_BASE);
    // Os dois desfechos aparecem: muitos erros, mas também mutações aceitas (chunks
    // auxiliares, bytes de pixel recomprimidos).
    CHECK(accepted > 0 && accepted < decodes);
    arena_destroy(arena);
}

// O corpus mínimo do fuzzer (tests/fuzz/png/, ./build.sh fuzz png) pelo mesmo alvo dele.
static void test_fuzz_png_one(void *user, const u8 *data, u64 size)
{
    fuzz_png_input(user, data, size);
}

TEST(test_fuzz_corpus)
{
    Arena *arena = arena_create(0);
    CHECK(fuzz_corpus_replay(arena, "tests/fuzz/png", test_fuzz_png_one, arena) >= 5);
    arena_destroy(arena);
}

int main(void)
{
    RUN_TEST(test_checksums);
    RUN_TEST(test_roundtrip);
    RUN_TEST(test_roundtrip_stride);
    RUN_TEST(test_roundtrip_rgba);
    RUN_TEST(test_encode_deterministic);
    RUN_TEST(test_encode_reference_bytes);
    RUN_TEST(test_paeth_exhaustive);
    RUN_TEST(test_encode_filter_choice);
    RUN_TEST(test_encode_short_match_cost);
    RUN_TEST(test_encode_compresses);
    RUN_TEST(test_decode_python);
    RUN_TEST(test_decode_rejects_structure);
    RUN_TEST(test_decode_rejects_header);
    RUN_TEST(test_decode_rejects_data);
    RUN_TEST(test_inflate_header);
    RUN_TEST(test_inflate_stored_and_fixed);
    RUN_TEST(test_inflate_matches);
    RUN_TEST(test_inflate_dynamic);
    RUN_TEST(test_decode_mutations);
    RUN_TEST(test_peek_size);
    RUN_TEST(test_fuzz_corpus);
    scratch_release_thread();
    return test_finish("png");
}
