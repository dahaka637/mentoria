// raster.h — rasterização de contornos em máscara de cobertura (A8) com antisserrilhado
// analítico.
//
// Recebe um caminho feito de segmentos de reta e curvas quadráticas (o formato dos glifos
// TrueType) e produz, para cada pixel, a fração exata da sua área coberta pela forma.
//
// Algoritmo: acumulação de área com sinal por célula (a técnica do font-rs). Cada segmento
// de reta deposita, em cada pixel que atravessa, a área e a "cobertura" com sinal; uma soma
// de prefixo por linha transforma isso em cobertura. O valor final é min(1, |soma|), o que
// equivale à regra de preenchimento não-zero para contornos que não se sobrepõem — o caso
// das fontes estáticas. Curvas quadráticas são achatadas em retas com erro máximo
// `tolerance` (em pixels) antes da acumulação.
//
// Coordenadas em pixels da máscara: origem no canto superior esquerdo, y para baixo.
// Segmentos fora da máscara são recortados corretamente: o que passa à esquerda da coluna 0
// continua contribuindo cobertura (a forma pode começar fora e entrar), o que está acima,
// abaixo ou à direita é descartado.

#ifndef RASTER_H
#define RASTER_H

#include "base/base.h"

typedef struct Raster_Line {
    V2 p0, p1;
} Raster_Line;

typedef struct Raster_Path {
    Arena *arena; // onde os segmentos crescem
    Raster_Line *lines;
    u32 line_count;
    u32 line_capacity;
    f32 tolerance; // erro máximo do achatamento de curvas, em pixels
    V2 start;      // início do contorno atual
    V2 cursor;     // ponto atual
    bool contour_open;
} Raster_Path;

// tolerance <= 0 usa o padrão (0.2 px).
void raster_path_begin(Raster_Path *path, Arena *arena, f32 tolerance);

void raster_move_to(Raster_Path *path, V2 point); // fecha o contorno anterior, se aberto
void raster_line_to(Raster_Path *path, V2 point);
void raster_quad_to(Raster_Path *path, V2 control, V2 point);
void raster_close(Raster_Path *path); // liga o ponto atual ao início do contorno

// Preenche `coverage` (width x height bytes, linhas a cada `stride` bytes) com a cobertura
// do caminho: 0 = vazio, 255 = pixel inteiro coberto. Fecha o contorno aberto, se houver.
// A memória temporária vem de uma arena de rascunho. width e height até 2^24.
void raster_fill(Raster_Path *path, u8 *coverage, i32 width, i32 height, i32 stride);

#endif // RASTER_H
