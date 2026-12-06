#include "estados_uf.h"

typedef struct {
    const char *sigla;
    const char *nome;
} InfoUf;

static const InfoUf TABELA_UFS[UF_TOTAL_ESTADOS + 1u] = {
    { "??", "Desconhecido"        },
    { "AC", "Acre"                },
    { "AL", "Alagoas"             },
    { "AP", "Amapa"               },
    { "AM", "Amazonas"            },
    { "BA", "Bahia"               },
    { "CE", "Ceara"               },
    { "DF", "Distrito_Federal"    },
    { "ES", "Espirito_Santo"      },
    { "GO", "Goias"               },
    { "MA", "Maranhao"            },
    { "MT", "Mato_Grosso"         },
    { "MS", "Mato_Grosso_do_Sul"  },
    { "MG", "Minas_Gerais"        },
    { "PA", "Para"                },
    { "PB", "Paraiba"             },
    { "PR", "Parana"              },
    { "PE", "Pernambuco"          },
    { "PI", "Piaui"               },
    { "RJ", "Rio_de_Janeiro"      },
    { "RN", "Rio_Grande_do_Norte" },
    { "RS", "Rio_Grande_do_Sul"   },
    { "RO", "Rondonia"            },
    { "RR", "Roraima"             },
    { "SC", "Santa_Catarina"      },
    { "SP", "Sao_Paulo"           },
    { "SE", "Sergipe"             },
    { "TO", "Tocantins"           }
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
