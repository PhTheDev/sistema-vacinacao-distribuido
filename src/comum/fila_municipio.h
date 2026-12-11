#ifndef FILA_MUNICIPIO_H
#define FILA_MUNICIPIO_H

#include <stddef.h>
#include <stdint.h>

#include "chave_usuario.h"

typedef enum {
    EV_MUN_VACINACAO            = 1,
    EV_MUN_CONSULTA_MEDICA      = 2,
    EV_MUN_ESGOTAMENTO_VACINA   = 3,
    EV_MUN_ESGOTAMENTO_CONSULTA = 4
} TipoEventoMunicipio;

typedef struct {
    uint32_t               id_local;
    TipoEventoMunicipio    tipo;
    ChaveUsuarioEmpacotada chave;
    uint32_t               quantidade;
    char                   descricao[64]; /* Nome da vacina ou sintoma/especialidade */
    uint32_t               crc32;         /* CRC32 de integridade do evento */
    int64_t                timestamp;
} EventoPendenteMunicipio;

typedef struct {
    uint16_t                 codigo_municipio;
    char                     nome_cidade[64];
    char                     sigla_uf[8];
    uint32_t                 estoque_vacinas;
    uint32_t                 vagas_consultas;
    uint32_t                 proximo_id_local;
    EventoPendenteMunicipio *itens; /* Vetor dinamico em memoria */
    size_t                   qtd;
    size_t                   capacidade;
    char                     caminho_arquivo[256];
} ArmazenamentoMunicipio;

/*
 * Inicializa o vetor em memoria do municipio e persiste em arquivo identificado
 * pelo NOME DA CIDADE: <dir_dados>/<Nome_Cidade>_<codigo>.dat
 */
int mun_store_init(
    ArmazenamentoMunicipio *st,
    const char *dir_dados,
    const char *sigla_uf,
    uint16_t codigo_municipio,
    const char *nome_cidade,
    uint32_t estoque_vacinas_ini,
    uint32_t vagas_consultas_ini
);

int mun_store_adicionar(ArmazenamentoMunicipio *st, const EventoPendenteMunicipio *ev);
int mun_store_salvar(const ArmazenamentoMunicipio *st);
int mun_store_remover_primeiro(ArmazenamentoMunicipio *st);
void mun_store_listar(const ArmazenamentoMunicipio *st);
void mun_store_liberar(ArmazenamentoMunicipio *st);
const char *mun_evento_tipo_str(TipoEventoMunicipio tipo);

#endif /* FILA_MUNICIPIO_H */
