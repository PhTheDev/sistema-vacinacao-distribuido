#ifndef FEDERACAO_PROTOCOLO_H
#define FEDERACAO_PROTOCOLO_H

#include <stddef.h>
#include <stdint.h>

#include "config.h"
#include "estados_uf.h"

/*
 * ============================================================================
 * Protocolo Socket TCP/IP (<sys/socket.h>) Estado <-> Federacao (PC Claudio)
 * Porta padrao: 80 TCP (configurada em config/federacao.conf)
 * ============================================================================
 *
 * OBS: Caso o professor Claudio publique um .h oficial da struct recebida na
 * porta 80, basta ajustar PacoteFederacao abaixo e o empacotamento neste modulo.
 *
 * Estrutura do vetor de 32 posicoes (5 bits = 0..31; posicoes 1..27 = 27 estados):
 *   Linha 0 (FED_IDX_CONSULTAS): consultas medicas de usuarios de cada estado
 *   Linha 1 (FED_IDX_VACINAS)  : vacinas aplicadas a usuarios de cada estado
 */

#define FED_IDX_CONSULTAS      0u
#define FED_IDX_VACINAS        1u
#define FED_TIPO_BALANCO_MENSAL 1u
#define FED_TIPO_ESGOTAMENTO    2u

typedef struct {
    uint32_t magic;                                       /* 0x53415544 ("SAUD") */
    uint8_t  tipo_pacote;                                 /* 1=Balanco/Distribuicao, 2=Esgotamento */
    uint8_t  estado_remetente;                            /* ID do Estado que envia (1..27, ex: 1=AC) */
    uint16_t municipio_alerta;                            /* Codigo do municipio em caso de esgotamento */

    /*
     * Vetor de 32 posicoes para os 27 estados (indices 1..27):
     *   [0][uf] = CONSULTAS de usuarios vindos do estado 'uf'
     *   [1][uf] = VACINAS   de usuarios vindos do estado 'uf'
     *
     * qtd_usuarios_outros_estados: contagem positiva de atendimentos por estado de origem.
     * saldo_compensacao_estados  : debito negativo (-1 por usuario) no estado de origem
     *                              e credito positivo (+1) no estado que atendeu.
     */
    uint32_t qtd_usuarios_outros_estados[2][UF_VETOR_POSICOES];
    int32_t  saldo_compensacao_estados[2][UF_VETOR_POSICOES];

    uint32_t estoque_total_vacinas;
    uint32_t vagas_total_consultas;
    uint32_t necessidade_vacinas;
    uint32_t necessidade_consultas;
    uint32_t crc32;                                       /* CRC32 dos campos anteriores */
} PacoteFederacao;

typedef struct {
    uint32_t magic;                    /* 0x53415544 ("SAUD") */
    int32_t  status;                   /* 0 = OK, != 0 = erro */
    uint32_t protocolo;
    uint32_t vacinas_enviadas;         /* Lote de vacinas enviado pela Federacao ao Estado */
    uint32_t vagas_consultas_enviadas; /* Lote de vagas de consultas enviado pela Federacao */
    char     mensagem[128];
} RespostaFederacao;

#define FED_MAGIC 0x53415544u

/* Calcula e preenche o campo crc32 do PacoteFederacao. */
void federacao_pacote_assinar_crc32(PacoteFederacao *pkt);

/* Valida magic e crc32 de um PacoteFederacao recebido. Retorna 1 se valido, 0 se invalido. */
int federacao_pacote_validar_crc32(const PacoteFederacao *pkt);

/* Envia um PacoteFederacao via Socket TCP (<sys/socket.h>) e le RespostaFederacao. */
int federacao_socket_enviar_pacote(
    const SistemaConfig *cfg,
    const PacoteFederacao *pkt,
    RespostaFederacao *resp_out
);

#endif /* FEDERACAO_PROTOCOLO_H */
