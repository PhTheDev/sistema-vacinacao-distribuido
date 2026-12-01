#ifndef CHAVE_USUARIO_H
#define CHAVE_USUARIO_H

#include <stddef.h>
#include <stdint.h>

/*
 * Chave unica do usuario: 82 bits uteis empacotados em 11 bytes (Big-Endian).
 *
 * Layout bit a bit (MSB -> LSB):
 *   Bits  0..63 (bytes 0..7)          : usuario_id       (64 bits - uint64_t)
 *   Bits 64..68 (bytes[8] bits 7..3)  : codigo_estado    ( 5 bits - uint8_t,  0..31)
 *   Bits 69..81 (bytes[8] bits 2..0,
 *                bytes[9] bits 7..0,
 *                bytes[10] bits 7..6) : codigo_municipio (13 bits - uint16_t, 0..8191)
 *   Bits 82..87 (bytes[10] bits 5..0) : preenchimento zero (6 bits = 0)
 */

#define CHAVE_USUARIO_BITS        82u
#define CHAVE_USUARIO_BYTES       11u
#define CHAVE_USUARIO_HEX_LEN     (CHAVE_USUARIO_BYTES * 2u)
#define CHAVE_USUARIO_HEX_BUF     (CHAVE_USUARIO_HEX_LEN + 1u)

#define CHAVE_ESTADO_BITS         5u
#define CHAVE_ESTADO_MAX_BITS     31u    /* (1u << 5) - 1 */
#define CHAVE_MUNICIPIO_BITS      13u
#define CHAVE_MUNICIPIO_MAX_BITS  8191u  /* (1u << 13) - 1 */

typedef struct {
    uint64_t usuario_id;       /* 64 bits */
    uint8_t  codigo_estado;    /* 5 bits uteis */
    uint16_t codigo_municipio; /* 13 bits uteis */
} ChaveUsuarioDados;

typedef struct {
    uint8_t bytes[CHAVE_USUARIO_BYTES];
} ChaveUsuarioEmpacotada;

/* Retorna 0 em sucesso, -1 se parametros nulos ou fora do limite de bits. */
int chave_empacotar(const ChaveUsuarioDados *dados, ChaveUsuarioEmpacotada *out);

/* Retorna 0 em sucesso, -1 se ponteiros nulos ou bits de preenchimento invalidos. */
int chave_desempacotar(const ChaveUsuarioEmpacotada *emp, ChaveUsuarioDados *out);

/* Converte os 11 bytes empacotados para string hexadecimal de 22 caracteres. */
int chave_para_hex(const ChaveUsuarioEmpacotada *emp, char *buf, size_t buf_len);

/* Converte string hexadecimal (22 chars) para ChaveUsuarioEmpacotada. */
int chave_de_hex(const char *hex, ChaveUsuarioEmpacotada *out);

/* Formata representacao legivel completa (HEX + campos desempacotados). */
int chave_formatar_legivel(const ChaveUsuarioEmpacotada *emp, char *buf, size_t buf_len);

#endif /* CHAVE_USUARIO_H */
