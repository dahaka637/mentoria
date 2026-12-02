// app_evolucao.h — o estado da aba Evolução (screens/evolucao*.c): o retrato do banco
// (db_load_evolution, a preparação inteira), os documentos das observações do agente e o estado
// dos gráficos de linha; tudo o que a tela mostra sai do retrato a cada quadro (evolucao_data.c).
#ifndef APP_EVOLUCAO_H
#define APP_EVOLUCAO_H

#define APP_EVO_DOCS 30u // as observações de um relatório (o limite da importação)

// Os gráficos de linha da página.
enum : u32 {
    APP_EVO_CHART_ACCURACY, // a evolução da taxa de acerto
    APP_EVO_CHART_ACTIVITY, // a atividade de estudo
    APP_EVO_CHART_SCORES,   // a nota nos simulados
    APP_EVO_CHARTS,
};

// Um gráfico de linhas: as séries que a legenda desligou, a entrada animada e a dica do ponteiro
// (guardada para sumir no lugar onde estava).
typedef struct App_EvoChart {
    u32 hidden;       // bit por série desligada na legenda (vale enquanto o app está aberto)
    bool seen;        // apareceu na janela desde que a aba abriu: a linha já se desenhou
    bool tip_shown;   // a dica estava à vista no quadro anterior (a seguinte desliza até o lugar)
    u32 tip_index;    // o ponto da dica
    f32 tip_x, tip_y; // o ponteiro da dica (dp, no gráfico)
} App_EvoChart;

typedef struct App_Evolucao {
    Arena *arena; // o retrato e o que ele cita (zerada a cada carga)
    Db_Evolution source;
    bool loaded;
    bool example; // o cenário do headless e dos testes (tests/fixture_evolucao.h): não relê o banco
    i64 loaded_today;
    Str8 error;                  // a falha da última carga (na arena); vazio se não houve
    App_Doc *docs[APP_EVO_DOCS]; // o texto de cada observação de source.observations, na ordem
    u32 doc_count;
    App_EvoChart charts[APP_EVO_CHARTS];
    // O dono pediu para ver as seções que o agente ocultou (organizacao.evolucao.secoes): vale
    // enquanto o app está aberto e não grava nada.
    bool show_hidden;
    // O dia do calendário da consistência escolhido pelo teclado: 1 + semana * 7 + dia da semana;
    // 0 = ainda nenhum (o foco começa em hoje).
    u32 heat_pick;
} App_Evolucao;

#endif
