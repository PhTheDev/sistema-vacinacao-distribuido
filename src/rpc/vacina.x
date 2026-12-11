/*
 * Definicao da interface ONC RPC (rpcgen / libtirpc)
 * Comunicacao Municipio (cliente RPC) <-> Estado (servidor RPC)
 * Suporta Vacinacao e Consultas Medicas com integridade CRC32.
 */

const VACINA_CHAVE_LEN = 11;
const VACINA_NOME_MAX  = 64;
const VACINA_MSG_MAX   = 256;

enum TipoRecurso {
    RECURSO_VACINA          = 1,
    RECURSO_CONSULTA_MEDICA = 2
};

enum StatusOperacao {
    STATUS_OK                       = 0,
    STATUS_OK_REPOSICAO_MUNICIPAL   = 1,
    STATUS_OK_REMANEJAMENTO_FEDERAL = 2,
    STATUS_SEM_ESTOQUE              = 3,
    STATUS_CRC_INVALIDO             = 4,
    STATUS_DADOS_INVALIDOS          = 5,
    STATUS_MUNICIPIO_DESCONHECIDO   = 6,
    STATUS_ERRO_INTERNO             = 7
};

struct ReqVacinacao {
    opaque chave_empacotada[11];
    unsigned int estado_vacinacao;
    unsigned int municipio_vacinacao;
    unsigned int quantidade;
    string nome_vacina<64>;
    unsigned int crc32;
};

struct ReqConsultaMedica {
    opaque chave_empacotada[11];
    unsigned int estado_atendimento;
    unsigned int municipio_atendimento;
    unsigned int quantidade;
    string especialidade<64>;
    unsigned int crc32;
};

struct ReqEsgotamento {
    opaque chave_empacotada[11];
    unsigned int tipo_recurso;
    unsigned int estado_atendimento;
    unsigned int municipio_atendimento;
    unsigned int quantidade_solicitada;
    string descricao<64>;
    unsigned int crc32;
};

struct ReqConsultaEstoque {
    unsigned int codigo_municipio;
};

struct ReqReposicao {
    opaque chave_empacotada[11];
    unsigned int tipo_recurso;
    unsigned int estado_atendimento;
    unsigned int municipio_atendimento;
    unsigned int quantidade;
    string descricao<64>;
    unsigned int crc32;
};

struct ReqRelatorio {
    unsigned int codigo_solicitante;
};

struct RespOperacao {
    int status;
    unsigned int estoque_vacinas_municipio;
    unsigned int vagas_consultas_municipio;
    unsigned int estoque_reserva_estado;
    unsigned int vagas_reserva_estado;
    int federacao_notificada;
    string mensagem<256>;
};

struct RespEstoque {
    int status;
    unsigned int codigo_municipio;
    unsigned int estoque_vacinas_municipio;
    unsigned int vagas_consultas_municipio;
    unsigned int estoque_reserva_estado;
    unsigned int vagas_reserva_estado;
    unsigned int total_vacinacoes_municipio;
    unsigned int total_consultas_municipio;
    string nome_municipio<64>;
    string mensagem<256>;
};

program VACINA_PROG {
    version VACINA_VERS {
        RespOperacao REGISTRAR_VACINACAO(ReqVacinacao)        = 1;
        RespOperacao NOTIFICAR_ESGOTAMENTO(ReqEsgotamento)     = 2;
        RespEstoque  CONSULTAR_ESTOQUE(ReqConsultaEstoque)     = 3;
        RespOperacao SOLICITAR_REPOSICAO(ReqReposicao)         = 4;
        RespOperacao ENVIAR_RELATORIO_FEDERACAO(ReqRelatorio)  = 5;
        RespOperacao REGISTRAR_CONSULTA(ReqConsultaMedica)     = 6;
    } = 1;
} = 0x20000099;
