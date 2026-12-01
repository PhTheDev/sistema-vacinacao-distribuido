#ifndef FEDERACAO_PROTOCOLO_H
#define FEDERACAO_PROTOCOLO_H

#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "estados_uf.h"


#define FED_IDX_CONSULTAS      0u
#define FED_IDX_VACINAS        1u
#define FED_TIPO_BALANCO_MENSAL 1u
#define FED_TIPO_ESGOTAMENTO    2u

typedef struct {
    uint32_t magic;
    uint8_t  tipo_pacote;
    uint8_t  estado_remetente;
    uint16_t municipio_alerta;

    uint32_t qtd_usuarios_outros_estados[2][UF_VETOR_POSICOES];
    int32_t  saldo_compensacao_estados[2][UF_VETOR_POSICOES];

    uint32_t estoque_total_vacinas;
    uint32_t vagas_total_consultas;
    uint32_t necessidade_vacinas;
    uint32_t necessidade_consultas;
    uint32_t crc32;
} PacoteFederacao;

typedef struct {
    uint32_t magic;
    int32_t  status;
    uint32_t protocolo;
    char     mensagem[128];
} RespostaFederacao;

#define FED_MAGIC 0x53415544u

void federacao_pacote_assinar_crc32(PacoteFederacao *pkt);

int federacao_pacote_validar_crc32(const PacoteFederacao *pkt);

int federacao_socket_enviar_pacote(
    const SistemaConfig *cfg,
    const PacoteFederacao *pkt,
    RespostaFederacao *resp_out
);

#endif /* FEDERACAO_PROTOCOLO_H */
