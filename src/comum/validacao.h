#ifndef VALIDACAO_H
#define VALIDACAO_H

#include <stdint.h>

#define UF_CODIGO_MIN        1u
#define UF_CODIGO_MAX        27u
#define MUNICIPIO_CODIGO_MIN 1u
#define MUNICIPIO_CODIGO_MAX 8191u
#define QUANTIDADE_MAX       10000u
#define NOME_VACINA_MAX_LEN  63u

/* Valida ID do usuario (deve ser >= 1). */
int validar_usuario_id(uint64_t usuario_id);

/* Valida codigo de Estado (1..27, cabendo em 5 bits). */
int validar_codigo_estado(uint32_t codigo_estado);

/* Valida codigo de Municipio (1..8191, cabendo em 13 bits). */
int validar_codigo_municipio(uint32_t codigo_municipio);

/* Valida quantidade de doses (1..QUANTIDADE_MAX). */
int validar_quantidade(uint32_t quantidade);

/* Valida nome de vacina (obrigatorio, sem separadores de protocolo '|' ou quebra de linha). */
int validar_nome_vacina(const char *nome_vacina);

/* Valida string hexadecimal de SHA-256 (64 caracteres hex). */
int validar_formato_sha256(const char *hash_hex);

/* Conversao segura de string para uint64_t / uint32_t (rejeita negativos e lixo). */
int parse_uint64_estrito(const char *texto, uint64_t *out);
int parse_uint32_estrito(const char *texto, uint32_t *out);

#endif /* VALIDACAO_H */
