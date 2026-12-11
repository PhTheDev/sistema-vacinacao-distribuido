#ifndef PROTOCOLO_FEDERACAO_H
#define PROTOCOLO_FEDERACAO_H

#include <stddef.h>
#include <stdint.h>

#include "config.h"

/*
 * Comunicacao Estado <-> Federacao (PC do Professor Claudio) via Sockets TCP/IP.
 *
 * Formato textual delimitado por '\n' e separado por '|':
 *   1) DISTRIBUICAO_ESTADO|estado=<uf>|sigla=<sig>|reserva=<n>|total_municipios=<m>|estoque_total=<t>|necessidade_total=<nec>|detalhes=<cod:est;...>
 *   2) ESGOTAMENTO_MUNICIPIO|estado=<uf>|municipio=<cod>|nome=<nome>|usuario_chave=<hex>|doses_solicitadas=<q>|vacina=<v>|hash=<sha256>
 *   3) REMANEJAMENTO_INTERESTADUAL|estado_origem=<uf_orig>|estado_destino=<uf_dest>|municipio_vacinacao=<cod>|usuario_chave=<hex>|doses=<q>|vacina=<v>|hash=<sha256>
 *
 * Resposta esperada do servidor da Federacao:
 *   OK|<detalhes>\n  ou  ERRO|<detalhes>\n
 */

/* Envia uma mensagem generica via TCP para a Federacao e le a resposta em resp_buf. */
int federacao_enviar_mensagem(
    const SistemaConfig *cfg,
    const char *mensagem,
    char *resp_buf,
    size_t resp_len
);

/* Notifica esgotamento de estoque em um municipio e solicita novas doses a Federacao. */
int federacao_notificar_esgotamento(
    const SistemaConfig *cfg,
    uint16_t codigo_municipio,
    const char *nome_municipio,
    const char *chave_usuario_hex,
    uint32_t doses_solicitadas,
    const char *nome_vacina,
    const char *hash_sha256,
    char *resp_buf,
    size_t resp_len
);

/* Solicita remanejamento interestadual (Cenario 4: usuario de outro estado vacina aqui). */
int federacao_solicitar_remanejamento(
    const SistemaConfig *cfg,
    uint8_t estado_origem,
    uint8_t estado_destino,
    uint16_t municipio_vacinacao,
    const char *chave_usuario_hex,
    uint32_t doses,
    const char *nome_vacina,
    const char *hash_sha256,
    char *resp_buf,
    size_t resp_len
);

/* Envia relatorio de distribuicao e necessidade de vacinas do Estado a Federacao. */
int federacao_enviar_distribuicao(
    const SistemaConfig *cfg,
    uint32_t estoque_reserva_atual,
    uint32_t estoque_total_municipios,
    uint32_t necessidade_total,
    const char *detalhes_municipios,
    char *resp_buf,
    size_t resp_len
);

#endif /* PROTOCOLO_FEDERACAO_H */
