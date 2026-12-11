#include "estados_uf.h"

typedef struct {
    const char *sigla;
    const char *nome;
} InfoUf;

static const InfoUf TABELA_UFS[UF_TOTAL_ESTADOS + 1u] = {
    { "??", "Desconhecido"        }, /* 0  (nao utilizado) */
    { "AC", "Acre"                }, /* 1  */
    { "AL", "Alagoas"             }, /* 2  */
    { "AP", "Amapa"               }, /* 3  */
    { "AM", "Amazonas"            }, /* 4  */
    { "BA", "Bahia"               }, /* 5  */
    { "CE", "Ceara"               }, /* 6  */
    { "DF", "Distrito_Federal"    }, /* 7  */
    { "ES", "Espirito_Santo"      }, /* 8  */
    { "GO", "Goias"               }, /* 9  */
    { "MA", "Maranhao"            }, /* 10 */
    { "MT", "Mato_Grosso"         }, /* 11 */
    { "MS", "Mato_Grosso_do_Sul"  }, /* 12 */
    { "MG", "Minas_Gerais"        }, /* 13 */
    { "PA", "Para"                }, /* 14 */
    { "PB", "Paraiba"             }, /* 15 */
    { "PR", "Parana"              }, /* 16 */
    { "PE", "Pernambuco"          }, /* 17 */
    { "PI", "Piaui"               }, /* 18 */
    { "RJ", "Rio_de_Janeiro"      }, /* 19 */
    { "RN", "Rio_Grande_do_Norte" }, /* 20 */
    { "RS", "Rio_Grande_do_Sul"   }, /* 21 */
    { "RO", "Rondonia"            }, /* 22 */
    { "RR", "Roraima"             }, /* 23 */
    { "SC", "Santa_Catarina"      }, /* 24 */
    { "SP", "Sao_Paulo"           }, /* 25 */
    { "SE", "Sergipe"             }, /* 26 */
    { "TO", "Tocantins"           }  /* 27 */
};

const char *uf_sigla(uint8_t codigo) {
    if (codigo >= 1u && codigo <= UF_TOTAL_ESTADOS) {
        return TABELA_UFS[codigo].sigla;
    }
    return "??";
}

const char *uf_nome(uint8_t codigo) {
    if (codigo >= 1u && codigo <= UF_TOTAL_ESTADOS) {
        return TABELA_UFS[codigo].nome;
    }
    return "Desconhecido";
}
