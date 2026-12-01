#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>
#include <stdint.h>

#define CONFIG_PATH_PADRAO  "config/federacao.conf"
#define MAX_MUNICIPIOS      64
#define MAX_IP_LEN          64
#define MAX_NOME_LEN        64
#define MAX_SIGLA_LEN       8
#define MAX_PATH_LEN        128

typedef struct {
    uint16_t codigo;
    char     nome[MAX_NOME_LEN];
    uint32_t estoque_inicial;         /* Doses iniciais de vacina */
    uint32_t vagas_consultas_inicial; /* Vagas iniciais de consultas medicas */
} MunicipioConfig;

typedef struct {
    /* Nivel 1: Federacao (PC do Professor Claudio - Socket TCP porta 80) */
    char     federacao_ip[MAX_IP_LEN];
    uint16_t federacao_porta;
    int      federacao_timeout_seg;

    /* Nivel 2: Estado (Servidor RPC para Municipios + Cliente Socket TCP da Federacao) */
    uint8_t  estado_codigo;
    char     estado_sigla[MAX_SIGLA_LEN];
    char     estado_nome[MAX_NOME_LEN];
    char     estado_ip[MAX_IP_LEN];
    uint16_t estado_porta_rpc;
    int      estado_usar_rpcbind;
    uint32_t estado_estoque_reserva;
    uint32_t estado_vagas_reserva;

    /* Arquivos de cadastro e diretorios de persistencia */
    char     usuarios_arquivo[MAX_PATH_LEN];

    /* Nivel 3: Municipios (>= 10 municipios do Estado) */
    MunicipioConfig municipios[MAX_MUNICIPIOS];
    size_t          num_municipios;
} SistemaConfig;

/* Carrega e valida arquivo .conf. Retorna 0 em sucesso, -1 em erro. */
int config_carregar(const char *caminho, SistemaConfig *cfg);

/* Busca configuracao de um municipio pelo codigo. Retorna ponteiro ou NULL. */
const MunicipioConfig *config_buscar_municipio(const SistemaConfig *cfg, uint16_t codigo);

/* Exibe resumo da configuracao carregada. */
void config_imprimir_resumo(const SistemaConfig *cfg);

#endif /* CONFIG_H */
