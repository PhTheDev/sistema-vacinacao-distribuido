#include "chave_usuario.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int chave_empacotar(const ChaveUsuarioDados *dados, ChaveUsuarioEmpacotada *out) {
    if (!dados || !out) {
        return -1;
    }
    if (dados->codigo_estado > CHAVE_ESTADO_MAX_BITS) {
        return -1;
    }
    if (dados->codigo_municipio > CHAVE_MUNICIPIO_MAX_BITS) {
        return -1;
    }

    memset(out->bytes, 0, sizeof(out->bytes));

    /* 64 bits de usuario_id em Big-Endian (bytes 0..7) */
    for (int i = 0; i < 8; ++i) {
        int shift = (7 - i) * 8;
        out->bytes[i] = (uint8_t)((dados->usuario_id >> shift) & 0xFFu);
    }

    /* 5 bits de codigo_estado + 3 bits mais significativos de codigo_municipio */
    out->bytes[8] = (uint8_t)(
        ((uint8_t)(dados->codigo_estado & 0x1Fu) << 3) |
        (uint8_t)((dados->codigo_municipio >> 10) & 0x07u)
    );

    /* Proximos 8 bits de codigo_municipio (bits 9..2) */
    out->bytes[9] = (uint8_t)((dados->codigo_municipio >> 2) & 0xFFu);

    /* Ultimos 2 bits de codigo_municipio (bits 1..0) nos 2 bits mais altos de bytes[10] */
    out->bytes[10] = (uint8_t)((dados->codigo_municipio & 0x03u) << 6);

    return 0;
}

int chave_desempacotar(const ChaveUsuarioEmpacotada *emp, ChaveUsuarioDados *out) {
    if (!emp || !out) {
        return -1;
    }

    /* Os 6 bits menos significativos de bytes[10] devem ser 0 */
    if ((emp->bytes[10] & 0x3Fu) != 0u) {
        return -1;
    }

    uint64_t id = 0;
    for (int i = 0; i < 8; ++i) {
        id = (id << 8) | (uint64_t)emp->bytes[i];
    }

    uint8_t estado = (uint8_t)((emp->bytes[8] >> 3) & 0x1Fu);
    uint16_t municipio = (uint16_t)(
        (((uint16_t)(emp->bytes[8] & 0x07u)) << 10) |
        (((uint16_t)emp->bytes[9]) << 2) |
        (((uint16_t)(emp->bytes[10] >> 6)) & 0x03u)
    );

    out->usuario_id = id;
    out->codigo_estado = estado;
    out->codigo_municipio = municipio;
    return 0;
}

int chave_para_hex(const ChaveUsuarioEmpacotada *emp, char *buf, size_t buf_len) {
    static const char HEX[] = "0123456789abcdef";

    if (!emp || !buf || buf_len < CHAVE_USUARIO_HEX_BUF) {
        return -1;
    }

    for (size_t i = 0; i < CHAVE_USUARIO_BYTES; ++i) {
        buf[i * 2]     = HEX[(emp->bytes[i] >> 4) & 0x0Fu];
        buf[i * 2 + 1] = HEX[emp->bytes[i] & 0x0Fu];
    }
    buf[CHAVE_USUARIO_HEX_LEN] = '\0';
    return 0;
}

int chave_de_hex(const char *hex, ChaveUsuarioEmpacotada *out) {
    if (!hex || !out || strlen(hex) != CHAVE_USUARIO_HEX_LEN) {
        return -1;
    }

    for (size_t i = 0; i < CHAVE_USUARIO_BYTES; ++i) {
        int hi = hex_nibble(hex[i * 2]);
        int lo = hex_nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        out->bytes[i] = (uint8_t)((hi << 4) | lo);
    }

    /* Valida bits de padding */
    if ((out->bytes[10] & 0x3Fu) != 0u) {
        return -1;
    }
    return 0;
}

int chave_formatar_legivel(const ChaveUsuarioEmpacotada *emp, char *buf, size_t buf_len) {
    ChaveUsuarioDados dados;
    char hex[CHAVE_USUARIO_HEX_BUF];

    if (!emp || !buf || buf_len == 0) {
        return -1;
    }
    if (chave_desempacotar(emp, &dados) != 0) {
        return -1;
    }
    if (chave_para_hex(emp, hex, sizeof(hex)) != 0) {
        return -1;
    }

    int n = snprintf(
        buf, buf_len,
        "CHAVE[82b=%s | ID=%" PRIu64 " | UF=%u | MUN=%u]",
        hex,
        dados.usuario_id,
        (unsigned int)dados.codigo_estado,
        (unsigned int)dados.codigo_municipio
    );
    return (n > 0 && (size_t)n < buf_len) ? 0 : -1;
}
