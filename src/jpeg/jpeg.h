// jpeg.h — decodificação de JPEG.
//
// Feito para as miniaturas dos vídeos que o app guarda no banco (YouTube: mqdefault 320×180,
// hqdefault 480×360, baseline ou progressivas, 4:2:0) e desenha menores; serve a qualquer JPEG
// dentro do escopo abaixo.
//
// Escopo: amostras de 8 bits com codificação de Huffman, sequencial (SOF0 baseline e SOF1
// estendido, uma ou várias varreduras) ou progressivo (SOF2: DC e AC, primeira passada e
// refinamento, séries de EOB); tabelas de quantização de 8 e 16 bits; intervalos de reinício
// (DRI e RSTn, com bytes 0xFF de preenchimento); 1 componente (cinza) ou 3 (YCbCr; RGB quando
// o APP14 da Adobe diz transformação 0, ou, sem JFIF nem Adobe, os identificadores são 'R',
// 'G', 'B'); fatores de amostragem 1 e 2 em cada direção, em qualquer combinação (4:4:4, 4:2:2,
// 4:2:0, 4:4:0...). APPn e COM são ignorados. Fora do escopo, com erro claro: codificação
// aritmética, 12 bits, sem perdas, hierárquico, CMYK (4 componentes), fatores 3 e 4 e a altura
// definida depois pelo DNL.
//
// Qualidade: IDCT inteira precisa (a "islow" do jpeg-6b) e croma ampliado por interpolação
// triangular (o "fancy upsampling" da libjpeg), sem serrilhado; a saída é igual, byte a byte,
// à da libjpeg-turbo com as opções padrão (a do Pillow), e é isso que os testes conferem.
//
// Redução: a imagem pode sair já reduzida a 1/2, 1/4 ou 1/8 pela IDCT reduzida (só os
// coeficientes de baixa frequência de cada bloco, então o filtro passa-baixa vem de graça e o
// trabalho cai junto). O croma 4:2:0 reduzido sai da IDCT no tamanho da luma, sem ampliação.
//
// O arquivo é entrada não confiável: marcadores, tamanhos, tabelas e códigos de Huffman são
// conferidos, nenhuma leitura passa do fim do buffer, e arquivo truncado (inclusive sem o EOI)
// ou corrompido vira erro, nunca ASSERT. Limites: JPEG_MAX_DIMENSION por lado, JPEG_MAX_PIXELS
// no total e 256 varreduras. A memória de trabalho (os coeficientes de todos os blocos, que o
// progressivo exige, e os planos dos componentes) fica numa arena de rascunho devolvida no fim:
// no pior caso (4:4:4) uns 9 bytes por pixel, além do resultado. Tempos e decisões em
// docs/arquitetura.md ("Miniaturas (JPEG)").

#ifndef JPEG_H
#define JPEG_H

#include "base/base.h"

// Limites para recusar arquivos que exigiriam memória absurda (o cabeçalho de um JPEG de
// poucos bytes pode anunciar 65535 × 65535).
#define JPEG_MAX_DIMENSION 8192
#define JPEG_MAX_PIXELS    (16u * 1024u * 1024u)

typedef struct JPEG_Decoded {
    Bitmap bitmap; // pixels 0xFFRRGGBB; stride == width
    Str8 error;    // vazio em caso de sucesso; mensagem em português caso contrário
} JPEG_Decoded;

// Decodifica `file`, com o resultado alocado em `arena`. Sem mínimo (min_width e min_height
// zero), no tamanho cheio; senão, na maior redução (1/2, 1/4 ou 1/8) cujo resultado ainda tem
// pelo menos min_width × min_height (um lado zero não restringe), ou no tamanho cheio se nem a
// redução 1/2 alcança. Reduzida por n, a imagem tem ceil(largura / n) × ceil(altura / n).
// Peça o tamanho em que ela será desenhada: o que sobrar, o desenho reduz. Os mínimos não podem
// ser negativos (ASSERT). Em caso de erro, bitmap fica zerado e `error` explica o motivo.
[[nodiscard]] JPEG_Decoded jpeg_decode(Arena *arena, Str8 file, i32 min_width, i32 min_height);

// A largura e a altura que o quadro (SOF0, SOF1 ou SOF2) de `file` anuncia, sem decodificar: os
// segmentos são percorridos até ele, sem conferir o resto. Para recusar uma imagem grande demais
// antes de decodificá-la. false se não há um quadro com dimensões positivas antes da primeira
// varredura (ou o arquivo não é JPEG); jpeg_decode diz o motivo.
[[nodiscard]] bool jpeg_peek_size(Str8 file, i32 *width, i32 *height);

#endif // JPEG_H
