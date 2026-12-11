#include "validacao.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

int validar_usuario_id(uint64_t usuario_id) {
    return usuario_id >= 1u;
}

int validar_codigo_estado(uint32_t codigo_estado) {
    return (codigo_estado >= UF_CODIGO_MIN && codigo_estado <= UF_CODIGO_MAX);
}

int validar_codigo_municipio(uint32_t codigo_municipio) {
    return (codigo_municipio >= MUNICIPIO_CODIGO_MIN && codigo_municipio <= MUNICIPIO_CODIGO_MAX);
}

int validar_quantidade(uint32_t quantidade) {
    return (quantidade >= 1u && quantidade <= QUANTIDADE_MAX);
}

int validar_nome_vacina(const char *nome_vacina) {
    if (!nome_vacina) {
        return 0;
    }
    size_t len = strlen(nome_vacina);
    if (len == 0 || len > NOME_VACINA_MAX_LEN) {
        return 0;
    }
    int tem_visivel = 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)nome_vacina[i];
        if (c == '|' || c == '\r' || c == '\n' || c < 0x20u || c == 0x7Fu) {
            return 0;
        }
        if (!isspace(c)) {
            tem_visivel = 1;
        }
    }
    return tem_visivel;
}

int validar_formato_sha256(const char *hash_hex) {
    if (!hash_hex || strlen(hash_hex) != 64u) {
        return 0;
    }
    for (size_t i = 0; i < 64u; ++i) {
        if (!isxdigit((unsigned char)hash_hex[i])) {
            return 0;
        }
    }
    return 1;
}

int parse_uint64_estrito(const char *texto, uint64_t *out) {
    if (!texto || !out || *texto == '\0') {
        return -1;
    }
    /* Rejeita espacos iniciais ou sinal negativo */
    if (!isdigit((unsigned char)texto[0])) {
        return -1;
    }
    errno = 0;
    char *end = NULL;
    unsigned long long val = strtoull(texto, &end, 10);
    if (errno != 0 || end == texto || *end != '\0') {
        return -1;
    }
    *out = (uint64_t)val;
    return 0;
}

int parse_uint32_estrito(const char *texto, uint32_t *out) {
    uint64_t val = 0;
    if (parse_uint64_estrito(texto, &val) != 0 || val > UINT32_MAX) {
        return -1;
    }
    *out = (uint32_t)val;
    return 0;
}
