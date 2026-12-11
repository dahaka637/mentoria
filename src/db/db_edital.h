// db_edital.h — o edital do cargo ativo, os editais do banco, a ficha e o cargo de cada arquivo
// (db_cargo.c, db_editais.c, db_ficha.c). Parte de db.h, que o inclui: inclua só db/db.h.

#ifndef DB_EDITAL_H
#define DB_EDITAL_H

#ifndef DB_H
#    error "inclua db/db.h"
#endif

// ---- Edital do cargo ativo ------------------------------------------------------------

// O máximo de partes de uma volta de um tópico e o de voltas (os CHECK de estudo, migração 64).
#define DB_MAX_PARTS  20u
#define DB_MAX_VOLTAS 20u

typedef struct Db_Item Db_Item;
struct Db_Item {
    // Caminho de chaves curtas: "<edital>/<cargo>/lingua-portuguesa/morfologia/flexao/nominal".
    Str8 key;
    Str8 name;
    Str8 note;       // observação do edital (vazia se não houver)
    Str8 icon;       // nome do ícone (índice em brain/API/icones.txt); vazio = nenhum
    i32 questions;   // questões na prova; -1 quando o edital não as separa neste item
    i32 value_cents; // valor de cada questão em centésimos de ponto; -1 idem
    Db_Item *children;
    u32 child_count;
    // O estudo de uma folha (migração 64): cada vez que o tópico é estudado por inteiro é uma
    // volta, e uma volta pode ir em partes.
    bool done;      // vale só para item sem filhos (marcável): alguma volta completa
    Str8 done_on;   // data da primeira volta completa, "AAAA-MM-DD"; vazia se não concluído
    i8 open;        // item com filhos: 1 aberto, 0 fechado, -1 nunca definido (a tela decide)
    u8 voltas;      // folha: as voltas completas (0 a DB_MAX_VOLTAS)
    u8 volta_now;   // folha: a volta em andamento (a mais recente, em partes e incompleta); 0 =
                    // nenhuma
    u8 parts_done;  // folha: as partes feitas da volta em andamento
    u8 parts_total; // e o total delas (2 a DB_MAX_PARTS); 0 e 0 sem volta em andamento
    // As contas da subárvore (db_cargo_count), na volta que ela acompanha: `round` é a 1ª até
    // toda folha ter uma volta completa e alguma começar a seguinte, e assim por diante; `times`
    // é a menor quantidade de voltas completas entre as folhas (quantas vezes a subárvore foi
    // estudada inteira). Completa (done_count == leaf_count) com round == times.
    u8 round;
    u8 times;
    u32 leaf_count;    // folhas na subárvore (1 para uma folha)
    u32 done_count;    // folhas com a volta `round` completa
    u32 started_count; // folhas com a volta `round` em andamento (partes feitas, ainda incompleta)
    u8 lines; // da tela: as linhas do nome na árvore do Edital (1 a 3; 0 = ainda não medido)
};

typedef struct Db_Cargo {
    Str8 key;
    Str8 name;
    Str8 orgao;         // "Município de Concórdia (SC)"
    Str8 edital_numero; // "001/2026"
    Str8 banca;
    Str8 prova_em;         // data da prova, "AAAA-MM-DD" (vazia se não houver); provável até
                           // prova_confirmada
    bool prova_confirmada; // a banca confirmou a data; false = data provável
    i32 min_score_cents;   // nota mínima de aprovação em centésimos; -1 se não houver
    Db_Item *materias;     // itens do topo, na ordem do edital
    u32 materia_count;
    u32 leaf_count;
    u32 done_count; // as folhas com a volta `round` completa (db_cargo_count)
    u8 round;       // a volta que as contas do cargo inteiro acompanham, como a de Db_Item
    u8 times;       // quantas vezes o edital inteiro foi estudado
} Db_Cargo;

// Refaz as contas de cada item e do cargo (leaf_count, done_count, started_count, round, times)
// pelas voltas das folhas; db_load_cargo já as entrega feitas.
void db_cargo_count(Db_Cargo *cargo);

// ---- Editais ------------------------------------------------------------------------------------
// ---- Ficha do edital ----------------------------------------------------------------------------
// brain/API/conteudo/ficha.md. O que Configurações mostra dos dados de um edital, montado pelo
// agente para cada um (formato "concurseiro-ficha"): as colunas (o título, o ícone, a cor e as
// linhas: o rótulo e o valor, ou a contagem de dias até uma data, com o destaque) e os blocos de
// texto. Sem ficha, a tela mostra o que o cargo tem.

#define DB_SHEET_COLUMNS 4u
#define DB_SHEET_ROWS    10u
#define DB_SHEET_BLOCKS  4u

typedef struct Db_SheetRow {
    Str8 label;
    Str8 value;     // o texto; vazio quando a linha é uma contagem
    Str8 countdown; // "AAAA-MM-DD": a tela conta os dias até ela; vazio: a linha traz o valor
    bool highlight;
} Db_SheetRow;

typedef struct Db_SheetColumn {
    Str8 title;
    Str8 icon;  // o nome no índice de ícones; vazio: o padrão da tela
    Str8 color; // um nome da paleta (verde, azul...); vazio: o verde
    Db_SheetRow rows[DB_SHEET_ROWS];
    u32 row_count;
} Db_SheetColumn;

typedef struct Db_SheetBlock {
    Str8 title;
    Str8 icon;
    Str8 color;
    Str8 text;
} Db_SheetBlock;

typedef struct Db_Sheet {
    bool present; // o agente montou a ficha deste cargo
    Db_SheetColumn columns[DB_SHEET_COLUMNS];
    u32 column_count;
    Db_SheetBlock blocks[DB_SHEET_BLOCKS];
    u32 block_count;
} Db_Sheet;

typedef struct Db_SheetImportStats {
    Str8 cargo;
    Str8 outcome; // "novo", "alterado" ou "igual"
} Db_SheetImportStats;

// Importa um arquivo "concurseiro-ficha" (a ficha do cargo do arquivo, trocada inteira), numa
// transação.
[[nodiscard]] bool db_import_ficha(Db *db, Arena *arena, Str8 json, Str8 now,
                                   Db_SheetImportStats *stats, Str8 *error);

// Os cargos de todos os editais importados (Configurações, "Edital em estudo"), com os dados do
// edital, o que a análise estruturou e a ficha: os do edital mais novo primeiro.
typedef struct Db_CargoSummary {
    Str8 key; // "<edital>/<cargo>"
    Str8 name;
    Str8 orgao;
    Str8 edital_numero;
    Str8 banca;
    Str8 fonte;        // de onde veio o edital (o link ou o arquivo)
    Str8 publicado_em; // "AAAA-MM-DD"
    Str8 prova_em;     // "AAAA-MM-DD"; provável até prova_confirmada
    bool prova_confirmada;
    Str8 requisito; // vazios: o edital não diz
    Str8 vagas;
    Str8 carga_horaria;
    i64 salary_cents;    // o vencimento; -1 = não diz
    i32 min_score_cents; // a nota mínima; -1 = não diz
    u32 materia_count;
    u32 leaf_count; // itens marcáveis
    bool active;    // o cargo ativo (configuracao.cargo_ativo)
    Db_Sheet sheet; // a ficha do agente (sheet.present falso: nenhuma)
} Db_CargoSummary;

[[nodiscard]] bool db_list_cargos(Db *db, Arena *arena, Db_CargoSummary **out, u32 *count,
                                  Str8 *error);

// ---- Vários editais -----------------------------------------------------------------------------
// brain/API/banco-de-dados.md, "O cargo e o escopo". Todo dado de domínio é de um cargo só, e o app
// inteiro mostra um cargo de cada vez: o ativo (configuracao.cargo_ativo, o "edital em estudo"). As
// visões (v_*) e as leituras do app mostram o cargo em uso da conexão (a visão v_escopo), que
// começa no ativo; as gravações do app caem nele. Os arquivos de importação dizem o cargo deles (o
// campo "cargo", ou as chaves que citam; sem nenhum dos dois, o cargo em uso), e misturar cargos
// num arquivo é recusado.

// Troca o cargo ativo do banco numa transação: o cargo precisa ter sido importado (senão, false com
// o motivo, causa DB_FAILURE_DATA). O mesmo cargo de agora não grava nada. As conexões que não
// escolheram outro cargo (db_use_cargo) passam a mostrar o novo na próxima leitura; quem tem a
// árvore do edital em memória (o app) recarrega.
[[nodiscard]] bool db_set_active_cargo(Db *db, Arena *arena, Str8 cargo, Str8 *error);

// O cargo em uso só desta conexão, sem gravar nada no banco e sem trocar o ativo: as visões e as
// leituras passam a mostrar `cargo`, e as gravações e importações sem cargo caem nele (a ferramenta
// dos agentes lê e escreve outro edital assim). `cargo` vazio volta ao ativo. Cargo que não foi
// importado é recusado. Vale até a conexão fechar; custa a cópia das visões na primeira troca
// (uma por visão do esquema: 17,6 ms com 63 visões no build de depuração com sanitizers,
// test_two_cargos_isolated; o esquema 26 tem 71).
[[nodiscard]] bool db_use_cargo(Db *db, Arena *arena, Str8 cargo, Str8 *error);

#endif // DB_EDITAL_H
