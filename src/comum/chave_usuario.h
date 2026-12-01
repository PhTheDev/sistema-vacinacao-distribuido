#ifndef CHAVE_USUARIO_H
#define CHAVE_USUARIO_H

#include <stddef.h>
#include <stdint.h>

/* chave de 82 bits em 11 bytes big-endian: usuario_id(64) | estado(5) | municipio(13) | 6 bits zerados */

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

int chave_empacotar(const ChaveUsuarioDados *dados, ChaveUsuarioEmpacotada *out);

int chave_desempacotar(const ChaveUsuarioEmpacotada *emp, ChaveUsuarioDados *out);

int chave_para_hex(const ChaveUsuarioEmpacotada *emp, char *buf, size_t buf_len);

int chave_de_hex(const char *hex, ChaveUsuarioEmpacotada *out);

int chave_formatar_legivel(const ChaveUsuarioEmpacotada *emp, char *buf, size_t buf_len);

#endif /* CHAVE_USUARIO_H */
