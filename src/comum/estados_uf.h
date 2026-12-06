#ifndef ESTADOS_UF_H
#define ESTADOS_UF_H

#include <stdint.h>


#define UF_TOTAL_ESTADOS   27u
#define UF_VETOR_POSICOES  32u

#define UF_AC 1u
#define UF_RR 23u

const char *uf_sigla(uint8_t codigo);
const char *uf_nome(uint8_t codigo);

#endif /* ESTADOS_UF_H */
