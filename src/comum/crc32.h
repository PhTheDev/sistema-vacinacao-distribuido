#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

#include "chave_usuario.h"

#define CRC32_HEX_LEN 8u
#define CRC32_HEX_BUF 9u

/* Calcula CRC32 (padrao IEEE 802.3, polinomio 0xEDB88320) sobre um buffer de bytes. */
uint32_t crc32_calcular(const uint8_t *data, size_t len);

/* Formata um uint32_t CRC32 em 8 caracteres hexadecimais minusculos. */
void crc32_para_hex(uint32_t crc, char hex_out[CRC32_HEX_BUF]);

/*
 * Calcula o CRC32 canonico de um evento enviado do Municipio para o Estado
 * (inclui chave empacotada de 82 bits, estado/municipio de atendimento, quantidade,
 * vacina/sintoma e tipo do evento).
 */
int crc32_calcular_evento(
    const ChaveUsuarioEmpacotada *chave,
    uint8_t estado_atendimento,
    uint16_t municipio_atendimento,
    uint32_t quantidade,
    const char *descricao,
    const char *tipo_evento,
    uint32_t *crc_out
);

/* Valida CRC32 de um evento. Retorna 1 se valido, 0 se invalido. */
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
