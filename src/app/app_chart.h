// Gráficos do app: dados já validados, sem dependência de Markdown.
// app_chart_plot compõe nas operações de desenho compartilhadas com documentos.
// app_chart_view(App*, UI_Id, const App_Chart*, largura, altura) declara um gráfico em dp,
// com cache por id/conteúdo/tema/escala/tamanho; o vetor recebido só vive durante a chamada.
// dashboard liga o cartão, a grade, os marcadores distintos e os rótulos no fim das linhas.
// Categorias/séries vazias mostram dados insuficientes. missing omite pontos sem amostra.
// Sem moldura (PRINCIPIOS §10): linhas começam no início do eixo X, o eixo Y tem a faixa rotulada
// (mínimo, meio, máximo), a grade é só de três fios cinza, só o último ponto leva marcador, o
// nome da série fica no fim da linha. HBARS (barras horizontais, base em zero, valor escrito) é a
// forma padrão de comparar matérias; `mini` é a célula enxuta (eixos curtos, sem rótulo no fim).
// O radar existe só para o bloco ```grafico das notas: as telas não o usam.
// Cores 0 usam a paleta das notas; nunca use zero como substituto de uma amostra ausente.
#ifndef APP_CHART_H
#define APP_CHART_H

#define APP_CHART_MAX_LABELS 64u
#define APP_CHART_MAX_SERIES 8u

typedef enum : u8 {
    APP_CHART_BARS,
    APP_CHART_LINES,
    APP_CHART_PIE,
    APP_CHART_DONUT,
    APP_CHART_RADAR,
    APP_CHART_HBARS, // barras horizontais: o nome à esquerda, a barra a partir do zero, o valor
} App_ChartKind;

typedef struct App_ChartSeries {
    Str8 name;
    f64 values[APP_CHART_MAX_LABELS];
    Str8 details[APP_CHART_MAX_LABELS]; // denominador e amostra para a dica
    u32 count;   // valores escritos (conferidos com os rótulos no fim da leitura)
    u32 line;    // linha do bloco, para a mensagem
    Color color; // 0 = paleta das notas
    u64 missing; // bit por categoria sem amostra; nunca desenhar como zero
    u32 marker;  // 0 = ordem automática; 1..4 = círculo, quadrado, losango, triângulo
    bool dashed; // comparação anterior
} App_ChartSeries;

typedef struct App_Chart {
    App_ChartKind kind;
    Str8 title;
    Str8 subtitle;
    Str8 note;
    Str8 prefix;
    Str8 suffix;
    Str8 labels[APP_CHART_MAX_LABELS];
    Color label_colors[APP_CHART_MAX_LABELS]; // identidade de matière, facultative
    Str8 labels_detail[APP_CHART_MAX_LABELS]; // denominador por eixo
    u32 label_count;
    App_ChartSeries series[APP_CHART_MAX_SERIES];
    u32 series_count;
    i32 decimals;  // casas mostradas; -1 = as dos valores escritos
    u32 highlight; // 1 + o rótulo destacado (barras de uma série); 0 = nenhum
    bool has_max;
    f64 max;
    bool dashboard; // grade, marcadores distintos, valores diretos e vértices
    bool embedded;  // o chamador fornece cartão e cabeçalho; mantém a geometria dashboard
    bool has_min;
    f64 min;
    bool mini; // célula de small multiple: eixos enxutos, sem rótulo no fim da linha
    bool sort; // HBARS: da maior para a menor (sem amostra por último)
} App_Chart;

#endif
