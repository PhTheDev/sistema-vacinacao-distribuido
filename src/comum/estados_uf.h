#ifndef ESTADOS_UF_H
#define ESTADOS_UF_H

#include <stdint.h>

/*
 * Tabela dos 27 Estados brasileiros (cabem em 5 bits: 1..27; 32 posicoes = 0..31).
 * Ordem alfabetica padrao:
 *   1 = AC (Acre) ... 23 = RR (Roraima) ... 27 = TO (Tocantins).
 * Caso o professor defina outra numeracao oficial, basta alterar a tabela em estados_uf.c.
 */

#define UF_TOTAL_ESTADOS   27u
#define UF_VETOR_POSICOES  32u /* 2^5 = 32 posicoes (indices 1..27 ativos) */

#define UF_AC 1u
#define UF_RR 23u

const char *uf_sigla(uint8_t codigo);
const char *uf_nome(uint8_t codigo);

#endif /* ESTADOS_UF_H */
