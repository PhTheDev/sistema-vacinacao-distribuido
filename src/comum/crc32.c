#include "crc32.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static uint32_t g_crc32_table[256];
static int g_crc32_init = 0;

static void crc32_init_table(void) {
    if (g_crc32_init) return;
    for (uint32_t i = 0; i < 256u; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) {
            if (c & 1u) {
                c = 0xEDB88320u ^ (c >> 1);
            } else {
                c >>= 1;
            }
        }
        g_crc32_table[i] = c;
    }
    g_crc32_init = 1;
}

uint32_t crc32_calcular(const uint8_t *data, size_t len) {
    crc32_init_table();
    uint32_t crc = 0xFFFFFFFFu;
    if (data) {
        for (size_t i = 0; i < len; ++i) {
            uint8_t idx = (uint8_t)((crc ^ data[i]) & 0xFFu);
            crc = g_crc32_table[idx] ^ (crc >> 8);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

void crc32_para_hex(uint32_t crc, char hex_out[CRC32_HEX_BUF]) {
    if (!hex_out) return;
    snprintf(hex_out, CRC32_HEX_BUF, "%08" PRIx32, crc);
}

int crc32_calcular_evento(
    const ChaveUsuarioEmpacotada *chave,
    uint8_t estado_atendimento,
    uint16_t municipio_atendimento,
    uint32_t quantidade,
    const char *descricao,
    const char *tipo_evento,
    uint32_t *crc_out
) {
    ChaveUsuarioDados dados;
    char chave_hex[CHAVE_USUARIO_HEX_BUF];
    char payload[512];

    if (!chave || !descricao || !tipo_evento || !crc_out) {
        return -1;
    }
    if (chave_desempacotar(chave, &dados) != 0) {
        return -1;
    }
    if (chave_para_hex(chave, chave_hex, sizeof(chave_hex)) != 0) {
        return -1;
    }

    int n = snprintf(
        payload, sizeof(payload),
        "TIPO=%s|CHAVE=%s|UID=%" PRIu64 "|UF_ORIG=%u|MUN_ORIG=%u|UF_ATEND=%u|MUN_ATEND=%u|QTD=%" PRIu32 "|DESC=%s",
        tipo_evento,
        chave_hex,
        dados.usuario_id,
        (unsigned int)dados.codigo_estado,
        (unsigned int)dados.codigo_municipio,
        (unsigned int)estado_atendimento,
        (unsigned int)municipio_atendimento,
        quantidade,
        descricao
    );
    if (n <= 0 || (size_t)n >= sizeof(payload)) {
        return -1;
    }

    *crc_out = crc32_calcular((const uint8_t *)payload, (size_t)n);
    return 0;
}

int crc32_validar_evento(
    const ChaveUsuarioEmpacotada *chave,
    uint8_t estado_atendimento,
    uint16_t municipio_atendimento,
    uint32_t quantidade,
    const char *descricao,
    const char *tipo_evento,
    uint32_t crc_recebido
) {
    uint32_t crc_esperado = 0;
    if (crc32_calcular_evento(
            chave, estado_atendimento, municipio_atendimento,
            quantidade, descricao, tipo_evento, &crc_esperado) != 0) {
        return 0;
    }
    return (crc_esperado == crc_recebido) ? 1 : 0;
}
