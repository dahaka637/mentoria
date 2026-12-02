// simulados.c — a aba Simulados: o simulado de domingo, completo, no formato e no tempo da prova.
// Três páginas (a lista, a prova e o resultado com a revisão de todas), cada uma no seu arquivo; o
// estado está em App.sim (app_simulados.h). docs/design-visual.md, "Simulados".
#include "simulados_dados.c"
#include "simulados_pecas.c"
#include "simulados_lista.c"
#include "simulados_prova.c"
#include "simulados_discursivas.c"
#include "simulados_resultado.c"
#include "simulados_teclado.c"

static void screen_simulados(App *app)
{
    switch (app->sim.view) {
    case APP_SIM_PROVA:
        if (app->sim.has_prova) {
            simulados_prova(app);
        } else {
            simulados_list(app);
        }
        break;
    case APP_SIM_RESULT:
    case APP_SIM_REVIEW: // a mesma página, rolada até a revisão de todas
        simulados_resultado(app);
        break;
    case APP_SIM_LIST:
        simulados_list(app);
        break;
    }
}

// O edital em estudo trocou: a prova, o resultado e a lista eram do outro (a sessão aberta dele
// continua no banco e volta quando ele for o edital em estudo de novo).
static void simulados_invalidate(App *app, const i32 *map, u32 old_count, bool switched)
{
    (void) map;
    (void) old_count;
    App_Sim *s = &app->sim;
    s->dirty = true;
    if (switched && s->arena != nullptr) {
        sim_docs_close(app);
        arena_clear(s->run_arena);
        s->prova = (Db_SimuladoSession) {0};
        s->has_prova = false;
        s->view = APP_SIM_LIST;
        s->confirm = false;
        s->pending = APP_SIM_PENDING_NONE;
    }
}
