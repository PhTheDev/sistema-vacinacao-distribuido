#ifndef VALIDACAO_H
#define VALIDACAO_H

#include <stdint.h>

#define UF_CODIGO_MIN        1u
#define UF_CODIGO_MAX        27u
#define MUNICIPIO_CODIGO_MIN 1u
#define MUNICIPIO_CODIGO_MAX 8191u
#define QUANTIDADE_MAX       10000u
#define NOME_VACINA_MAX_LEN  63u

int validar_usuario_id(uint64_t usuario_id);

int validar_codigo_estado(uint32_t codigo_estado);

int validar_codigo_municipio(uint32_t codigo_municipio);

int validar_quantidade(uint32_t quantidade);

int validar_nome_vacina(const char *nome_vacina);

int validar_formato_sha256(const char *hash_hex);

int parse_uint64_estrito(const char *texto, uint64_t *out);
int parse_uint32_estrito(const char *texto, uint32_t *out);

#endif /* VALIDACAO_H */
