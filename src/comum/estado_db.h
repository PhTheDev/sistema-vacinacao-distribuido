#ifndef ESTADO_DB_H
#define ESTADO_DB_H

#include <stddef.h>
#include <stdint.h>

#include "estados_uf.h"


typedef struct {
    uint16_t codigo;
    char     nome[64];
    uint32_t estoque_vacinas;
    uint32_t vagas_consultas;
    uint32_t total_vacinacoes;
    uint32_t total_consultas;
    uint32_t total_bloqueios;
    int32_t  ajuste_intermunicipal_vacinas;
    int32_t  ajuste_intermunicipal_consultas;
} EstadoDbMunicipioRow;

int estado_db_init(const char *dir_db, const char *sigla_uf, int reset);

int estado_db_carregar_municipios(
    const char *dir_db,
    const char *sigla_uf,
    EstadoDbMunicipioRow *rows,
    size_t num_rows
);

int estado_db_salvar_municipios(
    const char *dir_db,
    const char *sigla_uf,
    const EstadoDbMunicipioRow *rows,
    size_t num_rows
);

int estado_db_registrar_ocorrencia(
    const char *dir_db,
    const char *sigla_uf,
    uint32_t seq,
    const char *data_hora,
    const char *tipo_ocorrencia,
    const char *recurso,
    uint16_t municipio_atendimento,
    uint64_t usuario_id,
    uint8_t uf_origem,
    uint16_t municipio_origem,
    const char *chave_hex,
    uint32_t quantidade,
    const char *descricao,
    uint32_t crc32,
    const char *detalhe
);

int estado_db_salvar_outros_estados(
    const char *dir_db,
    const char *sigla_uf,
    const uint32_t qtd_outros[2][UF_VETOR_POSICOES],
    const int32_t saldo_outros[2][UF_VETOR_POSICOES]
);

#endif /* ESTADO_DB_H */
