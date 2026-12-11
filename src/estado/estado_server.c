#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <rpc/pmap_clnt.h>
#include <rpc/rpc.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "../comum/chave_usuario.h"
#include "../comum/config.h"
#include "../comum/crc32.h"
#include "../comum/estado_db.h"
#include "../comum/estados_uf.h"
#include "../comum/federacao_protocolo.h"
#include "../comum/validacao.h"
#include "../rpc/vacina.h"

#define ESTOQUE_MINIMO_ALERTA 5u

typedef struct {
    uint16_t codigo;
    char     nome[MAX_NOME_LEN];
    uint32_t estoque_vacinas;
    uint32_t vagas_consultas;
    uint32_t total_vacinacoes;
    uint32_t total_consultas;
    uint32_t total_bloqueios_vacina;
    uint32_t total_bloqueios_consulta;
    int32_t  ajuste_vacinas;   /* -1 na cidade de origem, +1 na cidade onde vacinou */
    int32_t  ajuste_consultas; /* -1 na cidade de origem, +1 na cidade onde consultou */
    uint32_t vacinas_pendentes_fed;
    uint32_t consultas_pendentes_fed;
} EstadoMunicipioRuntime;

static SistemaConfig           g_cfg;
static EstadoMunicipioRuntime  g_municipios[MAX_MUNICIPIOS];
static size_t                  g_num_municipios = 0;
static uint32_t                g_reserva_vacinas = 0;
static uint32_t                g_reserva_consultas = 0;
static uint32_t                g_seq_ocorrencia = 0;
static char                    g_db_dir[256] = "";

/*
 * Vetores de 32 posicoes (indices 1..27 representam os 27 estados):
 *   Linha 0 (FED_IDX_CONSULTAS): consultas medicas
 *   Linha 1 (FED_IDX_VACINAS)  : vacinas
 */
static uint32_t g_qtd_outros_estados[2][UF_VETOR_POSICOES];
static int32_t  g_saldo_outros_estados[2][UF_VETOR_POSICOES];

static volatile sig_atomic_t g_encerrar = 0;

static void tratar_sinal(int sig) {
    (void)sig;
    g_encerrar = 1;
    svc_exit();
}

static bool_t xdr_vazio(XDR *xdrs, void *obj) {
    (void)xdrs;
    (void)obj;
    return TRUE;
}

static void formatar_hora(time_t t, char *buf, size_t len) {
    struct tm tm_buf;
    localtime_r(&t, &tm_buf);
    strftime(buf, len, "%Y-%m-%d %H:%M:%S", &tm_buf);
}

static const char *nome_recurso(uint32_t tipo) {
    return (tipo == RECURSO_CONSULTA_MEDICA) ? "CONSULTA_MEDICA" : "VACINA";
}

static EstadoMunicipioRuntime *buscar_municipio_rt(uint16_t codigo) {
    for (size_t i = 0; i < g_num_municipios; ++i) {
        if (g_municipios[i].codigo == codigo) {
            return &g_municipios[i];
        }
    }
    return NULL;
}

static void persistir_arquivos_estado(void) {
    EstadoDbMunicipioRow rows[MAX_MUNICIPIOS];
    for (size_t i = 0; i < g_num_municipios; ++i) {
        memset(&rows[i], 0, sizeof(rows[i]));
        rows[i].codigo = g_municipios[i].codigo;
        snprintf(rows[i].nome, sizeof(rows[i].nome), "%s", g_municipios[i].nome);
        rows[i].estoque_vacinas = g_municipios[i].estoque_vacinas;
        rows[i].vagas_consultas = g_municipios[i].vagas_consultas;
        rows[i].total_vacinacoes = g_municipios[i].total_vacinacoes;
        rows[i].total_consultas = g_municipios[i].total_consultas;
        rows[i].total_bloqueios = g_municipios[i].total_bloqueios_vacina + g_municipios[i].total_bloqueios_consulta;
        rows[i].ajuste_intermunicipal_vacinas = g_municipios[i].ajuste_vacinas;
        rows[i].ajuste_intermunicipal_consultas = g_municipios[i].ajuste_consultas;
    }
    estado_db_salvar_municipios(g_db_dir, g_cfg.estado_sigla, rows, g_num_municipios);
    estado_db_salvar_outros_estados(g_db_dir, g_cfg.estado_sigla, g_qtd_outros_estados, g_saldo_outros_estados);
}

static void registrar_ocorrencia(
    const char *tipo,
    const char *recurso,
    uint16_t municipio_atendimento,
    uint8_t estado_origem,
    uint16_t municipio_origem,
    uint64_t usuario_id,
    const char *chave_hex,
    uint32_t quantidade,
    const char *descricao,
    uint32_t crc32,
    const char *detalhe
) {
    uint32_t seq = ++g_seq_ocorrencia;
    char ts[32];
    formatar_hora(time(NULL), ts, sizeof(ts));

    printf("[%s] [ESTADO-%s] #%u %-28s | %-15s | MUN=%u | UID=%" PRIu64 " (UF=%s/%u,MUN=%u) | QTD=%u | %s | CRC=%08" PRIx32 " | %s\n",
           ts, g_cfg.estado_sigla, seq,
           tipo ? tipo : "EVENTO",
           recurso ? recurso : "-",
           (unsigned int)municipio_atendimento,
           usuario_id,
           uf_sigla(estado_origem), (unsigned int)estado_origem,
           (unsigned int)municipio_origem,
           quantidade,
           descricao ? descricao : "-",
           crc32,
           detalhe ? detalhe : "");
    fflush(stdout);

    estado_db_registrar_ocorrencia(
        g_db_dir, g_cfg.estado_sigla, seq, ts, tipo, recurso,
        municipio_atendimento, usuario_id, estado_origem, municipio_origem,
        chave_hex, quantidade, descricao, crc32, detalhe
    );
    persistir_arquivos_estado();
}

static void redistribuir_lote_federacao(uint32_t vac_lote, uint32_t cons_lote) {
    if (vac_lote == 0 && cons_lote == 0) return;

    g_reserva_vacinas += vac_lote;
    g_reserva_consultas += cons_lote;

    uint32_t dist_vac = 0;
    uint32_t dist_cons = 0;

    for (size_t i = 0; i < g_num_municipios; ++i) {
        EstadoMunicipioRuntime *m = &g_municipios[i];

        uint32_t meta_vac = m->vacinas_pendentes_fed;
        if (m->estoque_vacinas < ESTOQUE_MINIMO_ALERTA) {
            meta_vac += (ESTOQUE_MINIMO_ALERTA - m->estoque_vacinas);
        }
        if (meta_vac > g_reserva_vacinas) meta_vac = g_reserva_vacinas;
        if (meta_vac > 0) {
            m->estoque_vacinas += meta_vac;
            g_reserva_vacinas -= meta_vac;
            m->vacinas_pendentes_fed = 0;
            dist_vac += meta_vac;
        }

        uint32_t meta_cons = m->consultas_pendentes_fed;
        if (m->vagas_consultas < ESTOQUE_MINIMO_ALERTA) {
            meta_cons += (ESTOQUE_MINIMO_ALERTA - m->vagas_consultas);
        }
        if (meta_cons > g_reserva_consultas) meta_cons = g_reserva_consultas;
        if (meta_cons > 0) {
            m->vagas_consultas += meta_cons;
            g_reserva_consultas -= meta_cons;
            m->consultas_pendentes_fed = 0;
            dist_cons += meta_cons;
        }
    }

    printf("[ESTADO-%s] Lote recebido da Federacao (+%u vacinas, +%u consultas) -> "
           "Redistribuido aos municipios (+%u vac, +%u cons) | Reserva UF=(V:%u, C:%u)\n",
           g_cfg.estado_sigla, vac_lote, cons_lote,
           dist_vac, dist_cons, g_reserva_vacinas, g_reserva_consultas);
    fflush(stdout);
    persistir_arquivos_estado();
}

static int enviar_struct_para_federacao(uint8_t tipo_pacote, uint16_t mun_alerta, char *resp_msg, size_t resp_len) {
    PacoteFederacao pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.tipo_pacote = tipo_pacote;
    pkt.estado_remetente = g_cfg.estado_codigo;
    pkt.municipio_alerta = mun_alerta;

    memcpy(pkt.qtd_usuarios_outros_estados, g_qtd_outros_estados, sizeof(pkt.qtd_usuarios_outros_estados));
    memcpy(pkt.saldo_compensacao_estados, g_saldo_outros_estados, sizeof(pkt.saldo_compensacao_estados));

    uint32_t tot_vac = g_reserva_vacinas;
    uint32_t tot_cons = g_reserva_consultas;
    uint32_t nec_vac = 0;
    uint32_t nec_cons = 0;

    for (size_t i = 0; i < g_num_municipios; ++i) {
        EstadoMunicipioRuntime *m = &g_municipios[i];
        tot_vac += m->estoque_vacinas;
        tot_cons += m->vagas_consultas;
        nec_vac += m->vacinas_pendentes_fed;
        nec_cons += m->consultas_pendentes_fed;
        if (m->estoque_vacinas < ESTOQUE_MINIMO_ALERTA) {
            nec_vac += (ESTOQUE_MINIMO_ALERTA - m->estoque_vacinas);
        }
        if (m->vagas_consultas < ESTOQUE_MINIMO_ALERTA) {
            nec_cons += (ESTOQUE_MINIMO_ALERTA - m->vagas_consultas);
        }
    }

    pkt.estoque_total_vacinas = tot_vac;
    pkt.vagas_total_consultas = tot_cons;
    pkt.necessidade_vacinas = nec_vac;
    pkt.necessidade_consultas = nec_cons;
    federacao_pacote_assinar_crc32(&pkt);

    RespostaFederacao resp;
    int rc = federacao_socket_enviar_pacote(&g_cfg, &pkt, &resp);
    if (rc == 0) {
        if (resp.vacinas_enviadas > 0 || resp.vagas_consultas_enviadas > 0) {
            redistribuir_lote_federacao(resp.vacinas_enviadas, resp.vagas_consultas_enviadas);
        }
        if (resp_msg && resp_len > 0) {
            snprintf(resp_msg, resp_len, "OK proto=%u (%s)", resp.protocolo, resp.mensagem);
        }
        return 1;
    }

    if (resp_msg && resp_len > 0) {
        snprintf(resp_msg, resp_len, "Federacao TCP %s:%u offline",
                 g_cfg.federacao_ip, (unsigned int)g_cfg.federacao_porta);
    }
    return 0;
}

/*
 * Logica unificada de atendimento (Vacinacao e Consulta Medica) para os 4 cenarios.
 */
static RespOperacao *processar_atendimento(
    uint32_t tipo_recurso,
    const char chave_bytes[11],
    uint32_t estado_atend,
    uint32_t municipio_atend,
    uint32_t quantidade,
    const char *descricao,
    uint32_t crc_recebido
) {
    static RespOperacao resp;
    static char msg_buf[VACINA_MSG_MAX];

    int eh_consulta = (tipo_recurso == RECURSO_CONSULTA_MEDICA);
    uint32_t idx_matriz = eh_consulta ? FED_IDX_CONSULTAS : FED_IDX_VACINAS;
    const char *tipo_evento_crc = eh_consulta ? "CONSULTA_MEDICA" : "VACINACAO";
    const char *rotulo = eh_consulta ? "Consulta medica" : "Vacinacao";
    const char *rec_str = nome_recurso(tipo_recurso);

    memset(&resp, 0, sizeof(resp));
    msg_buf[0] = '\0';
    resp.mensagem = msg_buf;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;

    if (!descricao) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Requisicao RPC nula ou incompleta");
        return &resp;
    }

    ChaveUsuarioEmpacotada chave_emp;
    ChaveUsuarioDados dados_u;
    memcpy(chave_emp.bytes, chave_bytes, CHAVE_USUARIO_BYTES);

    if (chave_desempacotar(&chave_emp, &dados_u) != 0) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Chave empacotada de 82 bits invalida");
        return &resp;
    }

    char chave_hex[CHAVE_USUARIO_HEX_BUF];
    chave_para_hex(&chave_emp, chave_hex, sizeof(chave_hex));

    if (!validar_usuario_id(dados_u.usuario_id) ||
        !validar_codigo_estado(dados_u.codigo_estado) ||
        !validar_codigo_municipio(dados_u.codigo_municipio) ||
        !validar_codigo_estado(estado_atend) ||
        !validar_codigo_municipio(municipio_atend) ||
        !validar_quantidade(quantidade) ||
        !validar_nome_vacina(descricao)) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Dados invalidos em %s", rotulo);
        registrar_ocorrencia("REJEITADO_DADOS_INVALIDOS", rec_str,
                             (uint16_t)municipio_atend,
                             dados_u.codigo_estado, dados_u.codigo_municipio,
                             dados_u.usuario_id, chave_hex, quantidade, descricao, crc_recebido, msg_buf);
        return &resp;
    }

    if (estado_atend != g_cfg.estado_codigo) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Estado (%u) difere deste servidor (%u)",
                 estado_atend, (unsigned int)g_cfg.estado_codigo);
        return &resp;
    }

    /* Validacao de integridade com CRC32 */
    if (!crc32_validar_evento(
            &chave_emp,
            (uint8_t)estado_atend,
            (uint16_t)municipio_atend,
            quantidade,
            descricao,
            tipo_evento_crc,
            crc_recebido)) {
        resp.status = STATUS_CRC_INVALIDO;
        snprintf(msg_buf, sizeof(msg_buf),
                 "CRC32 invalido (0x%08" PRIx32 ") para evento de %s", crc_recebido, rotulo);
        registrar_ocorrencia("REJEITADO_CRC32_INVALIDO", rec_str,
                             (uint16_t)municipio_atend,
                             dados_u.codigo_estado, dados_u.codigo_municipio,
                             dados_u.usuario_id, chave_hex, quantidade, descricao, crc_recebido,
                             "Falha de integridade CRC32");
        return &resp;
    }

    EstadoMunicipioRuntime *mun = buscar_municipio_rt((uint16_t)municipio_atend);
    if (!mun) {
        resp.status = STATUS_MUNICIPIO_DESCONHECIDO;
        snprintf(msg_buf, sizeof(msg_buf), "Municipio %u nao cadastrado em %s",
                 municipio_atend, g_cfg.estado_sigla);
        return &resp;
    }

    uint32_t *saldo_mun = eh_consulta ? &mun->vagas_consultas : &mun->estoque_vacinas;
    uint32_t *total_mun = eh_consulta ? &mun->total_consultas : &mun->total_vacinacoes;
    uint32_t *bloq_mun  = eh_consulta ? &mun->total_bloqueios_consulta : &mun->total_bloqueios_vacina;
    int32_t  *aj_mun    = eh_consulta ? &mun->ajuste_consultas : &mun->ajuste_vacinas;
    uint32_t *pend_fed  = eh_consulta ? &mun->consultas_pendentes_fed : &mun->vacinas_pendentes_fed;
    uint32_t *reserva   = eh_consulta ? &g_reserva_consultas : &g_reserva_vacinas;

    /* CENARIO 2: Sem estoque/vaga no municipio */
    if (*saldo_mun < quantidade) {
        (*bloq_mun)++;
        (*pend_fed) += quantidade;

        char resp_fed[192];
        int ok_fed = enviar_struct_para_federacao(FED_TIPO_ESGOTAMENTO, mun->codigo, resp_fed, sizeof(resp_fed));

        resp.status = STATUS_SEM_ESTOQUE;
        resp.estoque_vacinas_municipio = mun->estoque_vacinas;
        resp.vagas_consultas_municipio = mun->vagas_consultas;
        resp.estoque_reserva_estado = g_reserva_vacinas;
        resp.vagas_reserva_estado = g_reserva_consultas;
        resp.federacao_notificada = ok_fed;
        snprintf(msg_buf, sizeof(msg_buf),
                 "Cenario 2 (%s): Sem saldo em %s. Bloqueado; Federacao TCP: %.80s",
                 rec_str, mun->nome, resp_fed);

        registrar_ocorrencia(eh_consulta ? "CENARIO2_SEM_VAGA" : "CENARIO2_SEM_VACINA",
                             rec_str, mun->codigo,
                             dados_u.codigo_estado, dados_u.codigo_municipio,
                             dados_u.usuario_id, chave_hex, quantidade, descricao, crc_recebido, resp_fed);
        return &resp;
    }

    /* Consome saldo e contabiliza atendimento */
    *saldo_mun -= quantidade;
    *total_mun += quantidade;

    /* CENARIO 1: Usuario do proprio municipio */
    if (dados_u.codigo_estado == g_cfg.estado_codigo &&
        dados_u.codigo_municipio == mun->codigo) {
        resp.status = STATUS_OK;
        resp.estoque_vacinas_municipio = mun->estoque_vacinas;
        resp.vagas_consultas_municipio = mun->vagas_consultas;
        resp.estoque_reserva_estado = g_reserva_vacinas;
        resp.vagas_reserva_estado = g_reserva_consultas;
        resp.federacao_notificada = 0;
        snprintf(msg_buf, sizeof(msg_buf),
                 "Cenario 1: %s local confirmada em %s (CRC32 OK). Restante=%u",
                 rotulo, mun->nome, *saldo_mun);

        registrar_ocorrencia(eh_consulta ? "CENARIO1_CONSULTA_LOCAL" : "CENARIO1_VACINA_LOCAL",
                             rec_str, mun->codigo,
                             dados_u.codigo_estado, dados_u.codigo_municipio,
                             dados_u.usuario_id, chave_hex, quantidade, descricao, crc_recebido,
                             "CRC32 validado e persistido em arquivo");
        return &resp;
    }

    /* CENARIO 3: Outro municipio do MESMO estado -> anota -1 na cidade de origem e +1 reposicao */
    if (dados_u.codigo_estado == g_cfg.estado_codigo &&
        dados_u.codigo_municipio != mun->codigo) {
        EstadoMunicipioRuntime *mun_orig = buscar_municipio_rt(dados_u.codigo_municipio);
        const char *nome_orig = mun_orig ? mun_orig->nome : "CIDADE_ORIGEM";

        /* Anota -1 na cidade de origem e +1 na cidade onde vacinou/consultou */
        *aj_mun += (int32_t)quantidade;
        if (mun_orig) {
            int32_t *aj_orig = eh_consulta ? &mun_orig->ajuste_consultas : &mun_orig->ajuste_vacinas;
            uint32_t *saldo_orig = eh_consulta ? &mun_orig->vagas_consultas : &mun_orig->estoque_vacinas;
            *aj_orig -= (int32_t)quantidade;

            /* Transfere reposicao da cota da cidade de origem (ou reserva estadual) para a cidade atendida */
            if (*saldo_orig >= quantidade) {
                *saldo_orig -= quantidade;
                *saldo_mun += quantidade;
            } else if (*reserva >= quantidade) {
                *reserva -= quantidade;
                *saldo_mun += quantidade;
            }
        } else if (*reserva >= quantidade) {
            *reserva -= quantidade;
            *saldo_mun += quantidade;
        }

        char det[160];
        snprintf(det, sizeof(det),
                 "Anotado -%u em %s (%u) e reposto +%u em %s (%u)",
                 quantidade, nome_orig, (unsigned int)dados_u.codigo_municipio,
                 quantidade, mun->nome, (unsigned int)mun->codigo);

        resp.status = STATUS_OK_REPOSICAO_MUNICIPAL;
        resp.estoque_vacinas_municipio = mun->estoque_vacinas;
        resp.vagas_consultas_municipio = mun->vagas_consultas;
        resp.estoque_reserva_estado = g_reserva_vacinas;
        resp.vagas_reserva_estado = g_reserva_consultas;
        resp.federacao_notificada = 0;
        snprintf(msg_buf, sizeof(msg_buf), "Cenario 3 (%s): %.160s", rotulo, det);

        registrar_ocorrencia(eh_consulta ? "CENARIO3_CONSULTA_OUTRA_CID" : "CENARIO3_VACINA_OUTRA_CID",
                             rec_str, mun->codigo,
                             dados_u.codigo_estado, dados_u.codigo_municipio,
                             dados_u.usuario_id, chave_hex, quantidade, descricao, crc_recebido, det);
        return &resp;
    }

    /*
     * CENARIO 4: Usuario de OUTRO estado
     * Guarda quantos usuarios de outros estados vieram no vetor de 32 posicoes (27 estados),
     * anota -1 no estado de origem (e +1 no nosso estado) para envio a Federacao via Socket TCP!
     */
    uint8_t uf_orig = dados_u.codigo_estado;
    g_qtd_outros_estados[idx_matriz][uf_orig] += quantidade;
    g_saldo_outros_estados[idx_matriz][uf_orig] -= (int32_t)quantidade;
    g_saldo_outros_estados[idx_matriz][g_cfg.estado_codigo] += (int32_t)quantidade;

    if (*reserva >= quantidade) {
        *reserva -= quantidade;
        *saldo_mun += quantidade;
    }

    char det[160];
    snprintf(det, sizeof(det),
             "Anotado -%u no estado %s (UF=%u), total_de_%s=%u (enviado no balanco a Federacao)",
             quantidade, uf_sigla(uf_orig), (unsigned int)uf_orig,
             uf_sigla(uf_orig), g_qtd_outros_estados[idx_matriz][uf_orig]);

    resp.status = STATUS_OK_REMANEJAMENTO_FEDERAL;
    resp.estoque_vacinas_municipio = mun->estoque_vacinas;
    resp.vagas_consultas_municipio = mun->vagas_consultas;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;
    resp.federacao_notificada = 0; /* Acumulado no vetor [2][32] para envio mensal/sob demanda a Federacao */
    snprintf(msg_buf, sizeof(msg_buf), "Cenario 4 (%s): %.160s", rotulo, det);

    registrar_ocorrencia(eh_consulta ? "CENARIO4_CONSULTA_OUTRO_UF" : "CENARIO4_VACINA_OUTRO_UF",
                         rec_str, mun->codigo,
                         dados_u.codigo_estado, dados_u.codigo_municipio,
                         dados_u.usuario_id, chave_hex, quantidade, descricao, crc_recebido, det);
    return &resp;
}

/* ============================================================================
 * Procedimentos RPC expostos aos Municipios
 * ============================================================================ */

RespOperacao *registrar_vacinacao_1_svc(ReqVacinacao *req, struct svc_req *rqstp) {
    (void)rqstp;
    if (!req) {
        static RespOperacao err = { STATUS_DADOS_INVALIDOS, 0, 0, 0, 0, 0, "Requisicao nula" };
        return &err;
    }
    return processar_atendimento(
        RECURSO_VACINA, req->chave_empacotada,
        req->estado_vacinacao, req->municipio_vacinacao,
        req->quantidade, req->nome_vacina, req->crc32
    );
}

RespOperacao *registrar_consulta_1_svc(ReqConsultaMedica *req, struct svc_req *rqstp) {
    (void)rqstp;
    if (!req) {
        static RespOperacao err = { STATUS_DADOS_INVALIDOS, 0, 0, 0, 0, 0, "Requisicao nula" };
        return &err;
    }
    return processar_atendimento(
        RECURSO_CONSULTA_MEDICA, req->chave_empacotada,
        req->estado_atendimento, req->municipio_atendimento,
        req->quantidade, req->especialidade, req->crc32
    );
}

RespOperacao *notificar_esgotamento_1_svc(ReqEsgotamento *req, struct svc_req *rqstp) {
    (void)rqstp;
    static RespOperacao resp;
    static char msg_buf[VACINA_MSG_MAX];

    memset(&resp, 0, sizeof(resp));
    msg_buf[0] = '\0';
    resp.mensagem = msg_buf;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;

    if (!req || !req->descricao ||
        (req->tipo_recurso != RECURSO_VACINA && req->tipo_recurso != RECURSO_CONSULTA_MEDICA)) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Requisicao de esgotamento invalida");
        return &resp;
    }

    int eh_consulta = (req->tipo_recurso == RECURSO_CONSULTA_MEDICA);
    const char *tipo_crc = eh_consulta ? "ESGOTAMENTO_CONSULTA" : "ESGOTAMENTO_VACINA";
    const char *rec_str = nome_recurso(req->tipo_recurso);

    ChaveUsuarioEmpacotada chave_emp;
    ChaveUsuarioDados dados_u;
    memcpy(chave_emp.bytes, req->chave_empacotada, CHAVE_USUARIO_BYTES);

    if (chave_desempacotar(&chave_emp, &dados_u) != 0 ||
        !validar_usuario_id(dados_u.usuario_id) ||
        !validar_codigo_estado(dados_u.codigo_estado) ||
        !validar_codigo_municipio(dados_u.codigo_municipio) ||
        !validar_codigo_estado(req->estado_atendimento) ||
        !validar_codigo_municipio(req->municipio_atendimento) ||
        !validar_quantidade(req->quantidade_solicitada) ||
        !validar_nome_vacina(req->descricao)) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Dados invalidos na notificacao de esgotamento");
        return &resp;
    }

    if (!crc32_validar_evento(
            &chave_emp,
            (uint8_t)req->estado_atendimento,
            (uint16_t)req->municipio_atendimento,
            req->quantidade_solicitada,
            req->descricao,
            tipo_crc,
            req->crc32)) {
        resp.status = STATUS_CRC_INVALIDO;
        snprintf(msg_buf, sizeof(msg_buf), "CRC32 invalido na notificacao de esgotamento");
        return &resp;
    }

    EstadoMunicipioRuntime *mun = buscar_municipio_rt((uint16_t)req->municipio_atendimento);
    if (!mun) {
        resp.status = STATUS_MUNICIPIO_DESCONHECIDO;
        snprintf(msg_buf, sizeof(msg_buf), "Municipio %u desconhecido", req->municipio_atendimento);
        return &resp;
    }

    if (eh_consulta) {
        mun->total_bloqueios_consulta++;
        mun->consultas_pendentes_fed += req->quantidade_solicitada;
    } else {
        mun->total_bloqueios_vacina++;
        mun->vacinas_pendentes_fed += req->quantidade_solicitada;
    }

    char chave_hex[CHAVE_USUARIO_HEX_BUF];
    chave_para_hex(&chave_emp, chave_hex, sizeof(chave_hex));

    char resp_fed[192];
    int ok_fed = enviar_struct_para_federacao(FED_TIPO_ESGOTAMENTO, mun->codigo, resp_fed, sizeof(resp_fed));

    resp.status = STATUS_SEM_ESTOQUE;
    resp.estoque_vacinas_municipio = mun->estoque_vacinas;
    resp.vagas_consultas_municipio = mun->vagas_consultas;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;
    resp.federacao_notificada = ok_fed;
    snprintf(msg_buf, sizeof(msg_buf),
             "Esgotamento (%s) em %s; Federacao TCP: %.90s", rec_str, mun->nome, resp_fed);

    registrar_ocorrencia(eh_consulta ? "CENARIO2_ESGOT_CONSULTA" : "CENARIO2_ESGOT_VACINA",
                         rec_str, mun->codigo,
                         dados_u.codigo_estado, dados_u.codigo_municipio,
                         dados_u.usuario_id, chave_hex, req->quantidade_solicitada,
                         req->descricao, req->crc32, resp_fed);
    return &resp;
}

RespEstoque *consultar_estoque_1_svc(ReqConsultaEstoque *req, struct svc_req *rqstp) {
    (void)rqstp;
    static RespEstoque resp;
    static char nome_buf[VACINA_NOME_MAX];
    static char msg_buf[VACINA_MSG_MAX];

    memset(&resp, 0, sizeof(resp));
    nome_buf[0] = '\0';
    msg_buf[0] = '\0';
    resp.nome_municipio = nome_buf;
    resp.mensagem = msg_buf;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;

    if (!req || !validar_codigo_municipio(req->codigo_municipio)) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Codigo de municipio invalido");
        return &resp;
    }

    EstadoMunicipioRuntime *mun = buscar_municipio_rt((uint16_t)req->codigo_municipio);
    if (!mun) {
        resp.status = STATUS_MUNICIPIO_DESCONHECIDO;
        snprintf(msg_buf, sizeof(msg_buf), "Municipio %u nao pertence ao Estado %s",
                 req->codigo_municipio, g_cfg.estado_sigla);
        return &resp;
    }

    resp.status = STATUS_OK;
    resp.codigo_municipio = mun->codigo;
    resp.estoque_vacinas_municipio = mun->estoque_vacinas;
    resp.vagas_consultas_municipio = mun->vagas_consultas;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;
    resp.total_vacinacoes_municipio = mun->total_vacinacoes;
    resp.total_consultas_municipio = mun->total_consultas;
    snprintf(nome_buf, sizeof(nome_buf), "%s", mun->nome);
    snprintf(msg_buf, sizeof(msg_buf), "Saldos do Estado %s", g_cfg.estado_sigla);
    return &resp;
}

RespOperacao *solicitar_reposicao_1_svc(ReqReposicao *req, struct svc_req *rqstp) {
    (void)rqstp;
    static RespOperacao resp;
    static char msg_buf[VACINA_MSG_MAX];

    memset(&resp, 0, sizeof(resp));
    msg_buf[0] = '\0';
    resp.mensagem = msg_buf;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;

    if (!req || !req->descricao ||
        (req->tipo_recurso != RECURSO_VACINA && req->tipo_recurso != RECURSO_CONSULTA_MEDICA)) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Requisicao de reposicao invalida");
        return &resp;
    }

    int eh_consulta = (req->tipo_recurso == RECURSO_CONSULTA_MEDICA);
    const char *tipo_crc = eh_consulta ? "REPOSICAO_CONSULTA" : "REPOSICAO_VACINA";
    const char *rec_str = nome_recurso(req->tipo_recurso);

    ChaveUsuarioEmpacotada chave_emp;
    ChaveUsuarioDados dados;
    memcpy(chave_emp.bytes, req->chave_empacotada, CHAVE_USUARIO_BYTES);

    if (chave_desempacotar(&chave_emp, &dados) != 0 ||
        !validar_codigo_estado(req->estado_atendimento) ||
        !validar_codigo_municipio(req->municipio_atendimento) ||
        !validar_quantidade(req->quantidade) ||
        !validar_nome_vacina(req->descricao)) {
        resp.status = STATUS_DADOS_INVALIDOS;
        snprintf(msg_buf, sizeof(msg_buf), "Parametros invalidos na reposicao");
        return &resp;
    }

    if (!crc32_validar_evento(
            &chave_emp,
            (uint8_t)req->estado_atendimento,
            (uint16_t)req->municipio_atendimento,
            req->quantidade,
            req->descricao,
            tipo_crc,
            req->crc32)) {
        resp.status = STATUS_CRC_INVALIDO;
        snprintf(msg_buf, sizeof(msg_buf), "CRC32 invalido na solicitacao de reposicao");
        return &resp;
    }

    EstadoMunicipioRuntime *mun = buscar_municipio_rt((uint16_t)req->municipio_atendimento);
    if (!mun) {
        resp.status = STATUS_MUNICIPIO_DESCONHECIDO;
        snprintf(msg_buf, sizeof(msg_buf), "Municipio %u nao cadastrado", req->municipio_atendimento);
        return &resp;
    }

    uint32_t *saldo_mun = eh_consulta ? &mun->vagas_consultas : &mun->estoque_vacinas;
    uint32_t *pend_fed  = eh_consulta ? &mun->consultas_pendentes_fed : &mun->vacinas_pendentes_fed;
    uint32_t *reserva   = eh_consulta ? &g_reserva_consultas : &g_reserva_vacinas;

    char chave_hex[CHAVE_USUARIO_HEX_BUF];
    chave_para_hex(&chave_emp, chave_hex, sizeof(chave_hex));

    if (*reserva >= req->quantidade) {
        *reserva -= req->quantidade;
        *saldo_mun += req->quantidade;

        resp.status = STATUS_OK_REPOSICAO_MUNICIPAL;
        resp.estoque_vacinas_municipio = mun->estoque_vacinas;
        resp.vagas_consultas_municipio = mun->vagas_consultas;
        resp.estoque_reserva_estado = g_reserva_vacinas;
        resp.vagas_reserva_estado = g_reserva_consultas;
        resp.federacao_notificada = 0;
        snprintf(msg_buf, sizeof(msg_buf),
                 "Reposicao (%s) de %u liberada pela reserva de %s para %s",
                 rec_str, req->quantidade, g_cfg.estado_sigla, mun->nome);
        registrar_ocorrencia("REPOSICAO_ESTADUAL", rec_str,
                             mun->codigo, dados.codigo_estado, dados.codigo_municipio,
                             dados.usuario_id, chave_hex, req->quantidade, req->descricao,
                             req->crc32, msg_buf);
    } else {
        char resp_fed[192];
        *pend_fed += req->quantidade;
        int ok_fed = enviar_struct_para_federacao(FED_TIPO_ESGOTAMENTO, mun->codigo, resp_fed, sizeof(resp_fed));

        resp.status = STATUS_SEM_ESTOQUE;
        resp.estoque_vacinas_municipio = mun->estoque_vacinas;
        resp.vagas_consultas_municipio = mun->vagas_consultas;
        resp.estoque_reserva_estado = g_reserva_vacinas;
        resp.vagas_reserva_estado = g_reserva_consultas;
        resp.federacao_notificada = ok_fed;
        snprintf(msg_buf, sizeof(msg_buf),
                 "Reserva insuficiente (%u). Federacao TCP: %.90s", *reserva, resp_fed);
        registrar_ocorrencia("REPOSICAO_FEDERACAO", rec_str,
                             mun->codigo, dados.codigo_estado, dados.codigo_municipio,
                             dados.usuario_id, chave_hex, req->quantidade, req->descricao,
                             req->crc32, resp_fed);
    }
    return &resp;
}

RespOperacao *enviar_relatorio_federacao_1_svc(ReqRelatorio *req, struct svc_req *rqstp) {
    (void)rqstp;
    static RespOperacao resp;
    static char msg_buf[VACINA_MSG_MAX];
    char resp_fed[192];

    memset(&resp, 0, sizeof(resp));
    msg_buf[0] = '\0';
    resp.mensagem = msg_buf;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;

    int ok_fed = enviar_struct_para_federacao(FED_TIPO_BALANCO_MENSAL, 0u, resp_fed, sizeof(resp_fed));
    resp.status = ok_fed ? STATUS_OK : STATUS_ERRO_INTERNO;
    resp.federacao_notificada = ok_fed;
    resp.estoque_reserva_estado = g_reserva_vacinas;
    resp.vagas_reserva_estado = g_reserva_consultas;
    if (req) {
        EstadoMunicipioRuntime *mun = buscar_municipio_rt((uint16_t)req->codigo_solicitante);
        if (mun) {
            resp.estoque_vacinas_municipio = mun->estoque_vacinas;
            resp.vagas_consultas_municipio = mun->vagas_consultas;
        }
    }
    snprintf(msg_buf, sizeof(msg_buf),
             "Lote/fechamento (%s -> Federacao TCP porta %u): %.110s",
             g_cfg.estado_sigla, (unsigned int)g_cfg.federacao_porta, resp_fed);

    registrar_ocorrencia("ENVIO_MENSAL_FEDERACAO", "GERAL",
                         req ? (uint16_t)req->codigo_solicitante : 0u,
                         g_cfg.estado_codigo, 0u, 0u, "", 0u, "STRUCT_2x32", 0u, resp_fed);
    return &resp;
}

/* ============================================================================
 * Dispatcher RPC (Skeleton)
 * ============================================================================ */

static void vacina_prog_1(struct svc_req *rqstp, SVCXPRT *transp) {
    union {
        ReqVacinacao       registrar_vacinacao_1_arg;
        ReqEsgotamento     notificar_esgotamento_1_arg;
        ReqConsultaEstoque consultar_estoque_1_arg;
        ReqReposicao       solicitar_reposicao_1_arg;
        ReqRelatorio       enviar_relatorio_federacao_1_arg;
        ReqConsultaMedica  registrar_consulta_1_arg;
    } argument;

    char *result = NULL;
    xdrproc_t _xdr_argument = NULL;
    xdrproc_t _xdr_result = NULL;
    char *(*local)(char *, struct svc_req *) = NULL;

    switch (rqstp->rq_proc) {
    case NULLPROC:
        (void)svc_sendreply(transp, (xdrproc_t)xdr_vazio, (char *)NULL);
        return;

    case REGISTRAR_VACINACAO:
        _xdr_argument = (xdrproc_t)xdr_ReqVacinacao;
        _xdr_result   = (xdrproc_t)xdr_RespOperacao;
        local = (char *(*)(char *, struct svc_req *))registrar_vacinacao_1_svc;
        break;

    case NOTIFICAR_ESGOTAMENTO:
        _xdr_argument = (xdrproc_t)xdr_ReqEsgotamento;
        _xdr_result   = (xdrproc_t)xdr_RespOperacao;
        local = (char *(*)(char *, struct svc_req *))notificar_esgotamento_1_svc;
        break;

    case CONSULTAR_ESTOQUE:
        _xdr_argument = (xdrproc_t)xdr_ReqConsultaEstoque;
        _xdr_result   = (xdrproc_t)xdr_RespEstoque;
        local = (char *(*)(char *, struct svc_req *))consultar_estoque_1_svc;
        break;

    case SOLICITAR_REPOSICAO:
        _xdr_argument = (xdrproc_t)xdr_ReqReposicao;
        _xdr_result   = (xdrproc_t)xdr_RespOperacao;
        local = (char *(*)(char *, struct svc_req *))solicitar_reposicao_1_svc;
        break;

    case ENVIAR_RELATORIO_FEDERACAO:
        _xdr_argument = (xdrproc_t)xdr_ReqRelatorio;
        _xdr_result   = (xdrproc_t)xdr_RespOperacao;
        local = (char *(*)(char *, struct svc_req *))enviar_relatorio_federacao_1_svc;
        break;

    case REGISTRAR_CONSULTA:
        _xdr_argument = (xdrproc_t)xdr_ReqConsultaMedica;
        _xdr_result   = (xdrproc_t)xdr_RespOperacao;
        local = (char *(*)(char *, struct svc_req *))registrar_consulta_1_svc;
        break;

    default:
        svcerr_noproc(transp);
        return;
    }

    memset(&argument, 0, sizeof(argument));
    if (!svc_getargs(transp, _xdr_argument, (caddr_t)&argument)) {
        svcerr_decode(transp);
        return;
    }

    result = (*local)((char *)&argument, rqstp);
    if (result != NULL && !svc_sendreply(transp, _xdr_result, result)) {
        svcerr_systemerr(transp);
    }

    if (!svc_freeargs(transp, _xdr_argument, (caddr_t)&argument)) {
        fprintf(stderr, "[ESTADO] Erro ao liberar argumentos RPC\n");
    }
}

static int criar_socket_rpc_bind(const char *ip, uint16_t porta) {
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        perror("[ESTADO] socket");
        return -1;
    }

    int opt = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(porta);

    if (strcmp(ip, "0.0.0.0") == 0 || strcmp(ip, "*") == 0) {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) {
        fprintf(stderr, "[ESTADO] IP invalido: %s\n", ip);
        close(sock);
        return -1;
    }

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("[ESTADO] bind RPC");
        close(sock);
        return -1;
    }

    if (listen(sock, 64) < 0) {
        perror("[ESTADO] listen RPC");
        close(sock);
        return -1;
    }
    return sock;
}

static void imprimir_resumo_final(void) {
    printf("\n======================= RESUMO FINAL DO ESTADO %s (%s) =======================\n",
           g_cfg.estado_sigla, g_cfg.estado_nome);
    printf("Arquivos salvos em: %s/\n", g_db_dir);
    printf("Reservas estaduais: vacinas=%u | vagas_consultas=%u\n",
           g_reserva_vacinas, g_reserva_consultas);
    printf("%-6s %-22s %5s %5s %6s %6s %7s %7s\n",
           "COD", "CIDADE", "VAC", "CONS", "AT_V", "AT_C", "AJ_VAC", "AJ_CON");
    for (size_t i = 0; i < g_num_municipios; ++i) {
        EstadoMunicipioRuntime *m = &g_municipios[i];
        printf("%-6u %-22s %5u %5u %6u %6u %+7d %+7d\n",
               (unsigned int)m->codigo, m->nome,
               m->estoque_vacinas, m->vagas_consultas,
               m->total_vacinacoes, m->total_consultas,
               m->ajuste_vacinas, m->ajuste_consultas);
    }

    printf("\n--- Vetor de Usuarios de Outros Estados (32 posicoes / 27 UFs) ---\n");
    for (uint8_t uf = 1; uf <= UF_TOTAL_ESTADOS; ++uf) {
        if (g_qtd_outros_estados[FED_IDX_CONSULTAS][uf] > 0 ||
            g_qtd_outros_estados[FED_IDX_VACINAS][uf] > 0 ||
            g_saldo_outros_estados[FED_IDX_CONSULTAS][uf] != 0 ||
            g_saldo_outros_estados[FED_IDX_VACINAS][uf] != 0) {
            printf("  UF=%02u (%s - %-18s) | Consultas: qtd=%u saldo=%+d | Vacinas: qtd=%u saldo=%+d\n",
                   (unsigned int)uf, uf_sigla(uf), uf_nome(uf),
                   g_qtd_outros_estados[FED_IDX_CONSULTAS][uf],
                   g_saldo_outros_estados[FED_IDX_CONSULTAS][uf],
                   g_qtd_outros_estados[FED_IDX_VACINAS][uf],
                   g_saldo_outros_estados[FED_IDX_VACINAS][uf]);
        }
    }
    printf("==============================================================================\n");
    fflush(stdout);
}

int main(int argc, char *argv[]) {
    const char *caminho_cfg = CONFIG_PATH_PADRAO;
    int reset_db = 0;

    for (int i = 1; i < argc; ++i) {
        if ((strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--config") == 0) && i + 1 < argc) {
            caminho_cfg = argv[++i];
        } else if ((strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--data-dir") == 0) && i + 1 < argc) {
            snprintf(g_db_dir, sizeof(g_db_dir), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--reset-db") == 0) {
            reset_db = 1;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Uso: %s [-c config/federacao.conf] [-d data/estado_AC] [--reset-db]\n", argv[0]);
            return 0;
        }
    }

    if (config_carregar(caminho_cfg, &g_cfg) != 0) {
        return 1;
    }

    if (g_db_dir[0] == '\0') {
        snprintf(g_db_dir, sizeof(g_db_dir), "data/estado_%s", g_cfg.estado_sigla);
    }

    if (estado_db_init(g_db_dir, g_cfg.estado_sigla, reset_db) != 0) {
        fprintf(stderr, "[ESTADO] Erro ao inicializar arquivos em '%s'\n", g_db_dir);
        return 1;
    }

    memset(g_qtd_outros_estados, 0, sizeof(g_qtd_outros_estados));
    memset(g_saldo_outros_estados, 0, sizeof(g_saldo_outros_estados));

    g_num_municipios = g_cfg.num_municipios;
    g_reserva_vacinas = g_cfg.estado_estoque_reserva;
    g_reserva_consultas = g_cfg.estado_vagas_reserva;

    EstadoDbMunicipioRow db_rows[MAX_MUNICIPIOS];
    for (size_t i = 0; i < g_num_municipios; ++i) {
        memset(&g_municipios[i], 0, sizeof(g_municipios[i]));
        g_municipios[i].codigo = g_cfg.municipios[i].codigo;
        snprintf(g_municipios[i].nome, sizeof(g_municipios[i].nome), "%s", g_cfg.municipios[i].nome);
        g_municipios[i].estoque_vacinas = g_cfg.municipios[i].estoque_inicial;
        g_municipios[i].vagas_consultas = g_cfg.municipios[i].vagas_consultas_inicial;

        memset(&db_rows[i], 0, sizeof(db_rows[i]));
        db_rows[i].codigo = g_municipios[i].codigo;
        snprintf(db_rows[i].nome, sizeof(db_rows[i].nome), "%s", g_municipios[i].nome);
        db_rows[i].estoque_vacinas = g_municipios[i].estoque_vacinas;
        db_rows[i].vagas_consultas = g_municipios[i].vagas_consultas;
    }

    if (!reset_db && estado_db_carregar_municipios(g_db_dir, g_cfg.estado_sigla, db_rows, g_num_municipios) == 0) {
        for (size_t i = 0; i < g_num_municipios; ++i) {
            g_municipios[i].estoque_vacinas = db_rows[i].estoque_vacinas;
            g_municipios[i].vagas_consultas = db_rows[i].vagas_consultas;
            g_municipios[i].total_vacinacoes = db_rows[i].total_vacinacoes;
            g_municipios[i].total_consultas = db_rows[i].total_consultas;
            g_municipios[i].ajuste_vacinas = db_rows[i].ajuste_intermunicipal_vacinas;
            g_municipios[i].ajuste_consultas = db_rows[i].ajuste_intermunicipal_consultas;
        }
    }
    persistir_arquivos_estado();

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = tratar_sinal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    config_imprimir_resumo(&g_cfg);

    int rpc_sock = RPC_ANYSOCK;
    if (g_cfg.estado_porta_rpc > 0) {
        rpc_sock = criar_socket_rpc_bind(g_cfg.estado_ip, g_cfg.estado_porta_rpc);
        if (rpc_sock < 0) return 1;
    }

    SVCXPRT *transp = svctcp_create(rpc_sock, 0, 0);
    if (!transp) {
        fprintf(stderr, "[ESTADO] Falha ao criar servidor RPC TCP\n");
        if (rpc_sock != RPC_ANYSOCK) close(rpc_sock);
        return 1;
    }

    int proto_registro = 0;
    if (g_cfg.estado_usar_rpcbind) {
        pmap_unset(VACINA_PROG, VACINA_VERS);
        proto_registro = IPPROTO_TCP;
    }

    if (!svc_register(transp, VACINA_PROG, VACINA_VERS, vacina_prog_1, proto_registro)) {
        fprintf(stderr, "[ESTADO] Falha ao registrar servico RPC\n");
        svc_destroy(transp);
        return 1;
    }

    printf("[ESTADO-%s] Servidor RPC pronto em %s:%u | Federacao Socket TCP: %s:%u | Arquivos: %s/\n",
           g_cfg.estado_sigla, g_cfg.estado_ip, (unsigned int)transp->xp_port,
           g_cfg.federacao_ip, (unsigned int)g_cfg.federacao_porta, g_db_dir);
    fflush(stdout);

    svc_run();

    persistir_arquivos_estado();
    imprimir_resumo_final();
    if (g_cfg.estado_usar_rpcbind) {
        pmap_unset(VACINA_PROG, VACINA_VERS);
    }
    svc_destroy(transp);
    return 0;
}
