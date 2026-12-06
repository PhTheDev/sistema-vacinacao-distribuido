#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

#include "chave_usuario.h"

#define CRC32_HEX_LEN 8u
#define CRC32_HEX_BUF 9u

uint32_t crc32_calcular(const uint8_t *data, size_t len);

void crc32_para_hex(uint32_t crc, char hex_out[CRC32_HEX_BUF]);

int crc32_calcular_evento(
    const ChaveUsuarioEmpacotada *chave,
    uint8_t estado_atendimento,
    uint16_t municipio_atendimento,
    uint32_t quantidade,
    const char *descricao,
    const char *tipo_evento,
    uint32_t *crc_out
);

int crc32_validar_evento(
    const ChaveUsuarioEmpacotada *chave,
    uint8_t estado_atendimento,
    uint16_t municipio_atendimento,
    uint32_t quantidade,
    const char *descricao,
    const char *tipo_evento,
    uint32_t crc_recebido
);

#endif /* CRC32_H */
