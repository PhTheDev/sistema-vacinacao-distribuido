#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <arpa/inet.h>
#include <inttypes.h>
#include <netdb.h>
#include <netinet/in.h>
#include <rpc/rpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../comum/chave_usuario.h"
#include "../comum/config.h"
#include "../comum/crc32.h"
#include "../comum/estados_uf.h"
#include "../comum/fila_municipio.h"
#include "../comum/usuarios.h"
#include "../comum/validacao.h"
#include "../rpc/vacina.h"

typedef struct {
    const SistemaConfig   *cfg;
    const MunicipioConfig *mun;
    CadastroUsuarios       usuarios;
    ArmazenamentoMunicipio store;
} ContextoMunicipio;

static const char *status_para_texto(int st) {
    switch (st) {
    case STATUS_OK:                       return "STATUS_OK (Cenario 1)";
    case STATUS_OK_REPOSICAO_MUNICIPAL:   return "STATUS_OK_REPOSICAO_MUNICIPAL (Cenario 3)";
    case STATUS_OK_REMANEJAMENTO_FEDERAL: return "STATUS_OK_REMANEJAMENTO_FEDERAL (Cenario 4)";
    case STATUS_SEM_ESTOQUE:              return "STATUS_SEM_ESTOQUE (Cenario 2)";
    case STATUS_CRC_INVALIDO:             return "STATUS_CRC_INVALIDO";
    case STATUS_DADOS_INVALIDOS:          return "STATUS_DADOS_INVALIDOS";
    case STATUS_MUNICIPIO_DESCONHECIDO:   return "STATUS_MUNICIPIO_DESCONHECIDO";
    default:                              return "STATUS_ERRO_INTERNO";
    }
}

static int parse_tipo_recurso(const char *s, uint32_t *out) {
    if (!s || !out) return -1;
    if (strcmp(s, "vacina") == 0 || strcmp(s, "VACINA") == 0 || strcmp(s, "1") == 0) {
        *out = RECURSO_VACINA;
        return 0;
    }
    if (strcmp(s, "consulta") == 0 || strcmp(s, "CONSULTA") == 0 || strcmp(s, "2") == 0) {
        *out = RECURSO_CONSULTA_MEDICA;
        return 0;
    }
    return -1;
}

static CLIENT *conectar_rpc_estado(const SistemaConfig *cfg) {
    if (cfg->estado_porta_rpc == 0 || cfg->estado_usar_rpcbind) {
        CLIENT *c = clnt_create((char *)cfg->estado_ip, VACINA_PROG, VACINA_VERS, "tcp");
        if (!c) clnt_pcreateerror("[MUNICIPIO] Falha ao conectar via rpcbind no Estado");
        return c;
    }

    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(cfg->estado_ip, NULL, &hints, &res) != 0 || !res) {
        fprintf(stderr, "[MUNICIPIO] Nao foi possivel resolver estado_ip '%s'\n", cfg->estado_ip);
        return NULL;
    }

    struct sockaddr_in addr;
    memcpy(&addr, res->ai_addr, sizeof(addr));
    freeaddrinfo(res);
    addr.sin_port = htons(cfg->estado_porta_rpc);

    int sock = RPC_ANYSOCK;
    CLIENT *clnt = clnttcp_create(&addr, VACINA_PROG, VACINA_VERS, &sock, 0, 0);
    if (!clnt) {
        clnt_pcreateerror("[MUNICIPIO] Falha ao conectar via RPC TCP no Estado");
        return NULL;
    }
    return clnt;
}

/*
 * Resolve o ID unico digitado pelo usuario automaticamente para:
 *   - ChaveUsuarioEmpacotada (82 bits)
 *   - usuario_id (64b), estado_origem (5b), municipio_origem (13b)
 * Aceita chave hex de 22 chars (cadastrada ou direta) OU UID cadastrado no arquivo de usuarios.
 */
static int resolver_id_usuario(
    const ContextoMunicipio *ctx,
    const char *entrada_id,
    ChaveUsuarioEmpacotada *chave_out,
    ChaveUsuarioDados *dados_out,
    char *nome_out,
    size_t nome_len
) {
    const UsuarioCadastrado *u = usuarios_buscar_por_entrada(&ctx->usuarios, entrada_id);
    if (u) {
        *chave_out = u->chave;
        *dados_out = u->dados;
        snprintf(nome_out, nome_len, "%s (%s/%s)",
                 u->nome, u->cidade_origem, uf_sigla(u->dados.codigo_estado));
        return 0;
    }

    /* Tambem permite chave empacotada de 82 bits (22 hex) mesmo que nao esteja listada */
    if (chave_de_hex(entrada_id, chave_out) == 0 &&
        chave_desempacotar(chave_out, dados_out) == 0 &&
        validar_usuario_id(dados_out->usuario_id) &&
        validar_codigo_estado(dados_out->codigo_estado) &&
        validar_codigo_municipio(dados_out->codigo_municipio)) {
        snprintf(nome_out, nome_len, "Cidadao_%" PRIu64 " (MUN=%u/%s)",
                 dados_out->usuario_id,
                 (unsigned int)dados_out->codigo_municipio,
                 uf_sigla(dados_out->codigo_estado));
        return 0;
    }

    return -1;
}

/* ============================================================================
 * Registro LOCAL no Municipio (Vetor em Memoria + Arquivo com Nome da Cidade)
 * ============================================================================ */

static int registrar_evento_local(
    ContextoMunicipio *ctx,
    uint32_t tipo_recurso,
    const char *entrada_id,
    uint32_t quantidade,
    const char *descricao,
    int simular_crc_invalido
) {
    int eh_consulta = (tipo_recurso == RECURSO_CONSULTA_MEDICA);
    const char *rotulo = eh_consulta ? "CONSULTA MEDICA" : "VACINACAO";

    if (!validar_quantidade(quantidade) || !validar_nome_vacina(descricao)) {
        fprintf(stderr, "[%s] ERRO VALIDACAO: quantidade ou descricao invalida\n", ctx->mun->nome);
        return STATUS_DADOS_INVALIDOS;
    }

    ChaveUsuarioEmpacotada chave_emp;
    ChaveUsuarioDados dados_u;
    char nome_cidadao[160];
    if (resolver_id_usuario(ctx, entrada_id, &chave_emp, &dados_u, nome_cidadao, sizeof(nome_cidadao)) != 0) {
        fprintf(stderr, "[%s] ERRO: ID/Chave '%s' nao encontrado ou invalido. "
                        "Use a opcao de listar usuarios cadastrados.\n",
                ctx->mun->nome, entrada_id ? entrada_id : "");
        return STATUS_DADOS_INVALIDOS;
    }

    char chave_legivel[160];
    chave_formatar_legivel(&chave_emp, chave_legivel, sizeof(chave_legivel));
    printf("[%s/%s] Identificado automaticamente: %s | %s\n",
           ctx->mun->nome, ctx->cfg->estado_sigla, nome_cidadao, chave_legivel);

    uint32_t *saldo_local = eh_consulta ? &ctx->store.vagas_consultas : &ctx->store.estoque_vacinas;
    TipoEventoMunicipio tipo_ev;
    const char *tipo_crc = NULL;
    int sem_saldo = (!simular_crc_invalido && *saldo_local < quantidade);

    if (sem_saldo) {
        tipo_ev = eh_consulta ? EV_MUN_ESGOTAMENTO_CONSULTA : EV_MUN_ESGOTAMENTO_VACINA;
        tipo_crc = eh_consulta ? "ESGOTAMENTO_CONSULTA" : "ESGOTAMENTO_VACINA";
    } else {
        tipo_ev = eh_consulta ? EV_MUN_CONSULTA_MEDICA : EV_MUN_VACINACAO;
        tipo_crc = eh_consulta ? "CONSULTA_MEDICA" : "VACINACAO";
        if (!simular_crc_invalido && *saldo_local >= quantidade) {
            *saldo_local -= quantidade;
        }
    }

    EventoPendenteMunicipio ev;
    memset(&ev, 0, sizeof(ev));
    ev.tipo = tipo_ev;
    ev.chave = chave_emp;
    ev.quantidade = quantidade;
    snprintf(ev.descricao, sizeof(ev.descricao), "%s", descricao);

    if (crc32_calcular_evento(
            &chave_emp,
            ctx->cfg->estado_codigo,
            ctx->mun->codigo,
            quantidade,
            descricao,
            tipo_crc,
            &ev.crc32) != 0) {
        return STATUS_ERRO_INTERNO;
    }

    if (simular_crc_invalido) {
        ev.crc32 ^= 0x12345678u;
        printf("[%s] [TESTE SEGURANCA] Gravando evento com CRC32 adulterado propositalmente\n", ctx->mun->nome);
    }

    if (mun_store_adicionar(&ctx->store, &ev) != 0) {
        fprintf(stderr, "[%s] ERRO ao gravar evento em %s\n", ctx->mun->nome, ctx->store.caminho_arquivo);
        return STATUS_ERRO_INTERNO;
    }

    if (sem_saldo) {
        printf("[%s] BLOQUEIO LOCAL (Cenario 2 - %s): paciente NAO atendido (saldo=%u < solicitado=%u).\n",
               ctx->mun->nome, rotulo, *saldo_local, quantidade);
        printf("             Alerta de ESGOTAMENTO salvo na fila (%s). Use op. 4 para avisar o Estado ou op. 7 para receber lote da Federacao.\n",
               ctx->store.caminho_arquivo);
        return STATUS_SEM_ESTOQUE;
    }

    /* Informa imediatamente qual regra de compensacao (-1) sera aplicada no fechamento */
    if (dados_u.codigo_estado != ctx->cfg->estado_codigo) {
        printf("[%s] [%s LOCAL -> CENARIO 4] Paciente de OUTRO ESTADO (%s/UF=%u): anotado -%u para %s (enviado ao Estado -> Federacao).\n",
               ctx->mun->nome, rotulo, uf_sigla(dados_u.codigo_estado),
               (unsigned int)dados_u.codigo_estado, quantidade, uf_sigla(dados_u.codigo_estado));
    } else if (dados_u.codigo_municipio != ctx->mun->codigo) {
        const MunicipioConfig *m_orig = config_buscar_municipio(ctx->cfg, dados_u.codigo_municipio);
        printf("[%s] [%s LOCAL -> CENARIO 3] Paciente de outra cidade (%s/%u): anotado -%u na cidade de origem para reposicao no fim do dia.\n",
               ctx->mun->nome, rotulo, m_orig ? m_orig->nome : "CIDADE",
               (unsigned int)dados_u.codigo_municipio, quantidade);
    } else {
        printf("[%s] [%s LOCAL -> CENARIO 1] Morador local atendido (%s).\n",
               ctx->mun->nome, rotulo, descricao);
    }

    printf("             Salvo em %s | CRC32=%08" PRIx32 " | Pendentes: %zu | Saldo local(V:%u, C:%u)\n",
           ctx->store.caminho_arquivo, ev.crc32, ctx->store.qtd,
           ctx->store.estoque_vacinas, ctx->store.vagas_consultas);
    return STATUS_OK;
}

/* ============================================================================
 * DISPARO EM LOTE (Fechamento do Dia sob Demanda via ONC RPC -> Estado)
 * ============================================================================ */

static int disparar_lote_para_estado(ContextoMunicipio *ctx) {
    if (ctx->store.qtd == 0) {
        printf("[%s] Nenhum evento pendente na fila local para disparar ao Estado.\n", ctx->mun->nome);
        return STATUS_OK;
    }

    CLIENT *clnt = conectar_rpc_estado(ctx->cfg);
    if (!clnt) {
        fprintf(stderr, "[%s] Estado offline: %zu evento(s) seguem salvos em %s\n",
                ctx->mun->nome, ctx->store.qtd, ctx->store.caminho_arquivo);
        return STATUS_ERRO_INTERNO;
    }

    size_t total_inicial = ctx->store.qtd;
    size_t enviados = 0;
    size_t rejeitados = 0;
    int ultimo_status = STATUS_OK;
    int erro_transporte = 0;

    printf("\n[%s/%s] === DISPARANDO LOTE DE %zu EVENTO(S) PARA O ESTADO VIA RPC ===\n",
           ctx->mun->nome, ctx->cfg->estado_sigla, total_inicial);

    while (ctx->store.qtd > 0) {
        EventoPendenteMunicipio ev = ctx->store.itens[0];
        RespOperacao *resp = NULL;

        if (ev.tipo == EV_MUN_VACINACAO) {
            ReqVacinacao req;
            memset(&req, 0, sizeof(req));
            memcpy(req.chave_empacotada, ev.chave.bytes, CHAVE_USUARIO_BYTES);
            req.estado_vacinacao = ctx->cfg->estado_codigo;
            req.municipio_vacinacao = ctx->mun->codigo;
            req.quantidade = ev.quantidade;
            req.nome_vacina = ev.descricao;
            req.crc32 = ev.crc32;
            resp = registrar_vacinacao_1(&req, clnt);
        } else if (ev.tipo == EV_MUN_CONSULTA_MEDICA) {
            ReqConsultaMedica req;
            memset(&req, 0, sizeof(req));
            memcpy(req.chave_empacotada, ev.chave.bytes, CHAVE_USUARIO_BYTES);
            req.estado_atendimento = ctx->cfg->estado_codigo;
            req.municipio_atendimento = ctx->mun->codigo;
            req.quantidade = ev.quantidade;
            req.especialidade = ev.descricao;
            req.crc32 = ev.crc32;
            resp = registrar_consulta_1(&req, clnt);
        } else {
            ReqEsgotamento req;
            memset(&req, 0, sizeof(req));
            memcpy(req.chave_empacotada, ev.chave.bytes, CHAVE_USUARIO_BYTES);
            req.tipo_recurso = (ev.tipo == EV_MUN_ESGOTAMENTO_CONSULTA)
                ? RECURSO_CONSULTA_MEDICA : RECURSO_VACINA;
            req.estado_atendimento = ctx->cfg->estado_codigo;
            req.municipio_atendimento = ctx->mun->codigo;
            req.quantidade_solicitada = ev.quantidade;
            req.descricao = ev.descricao;
            req.crc32 = ev.crc32;
            resp = notificar_esgotamento_1(&req, clnt);
        }

        if (!resp) {
            clnt_perror(clnt, "[MUNICIPIO] Falha RPC no disparo (restante preservado)");
            erro_transporte = 1;
            break;
        }

        int st = resp->status;
        ultimo_status = st;

        printf("  [LOTE #%u | %-20s] <- %s | V=%u C=%u | fed_tcp=%d\n",
               ev.id_local, mun_evento_tipo_str(ev.tipo), status_para_texto(st),
               resp->estoque_vacinas_municipio, resp->vagas_consultas_municipio,
               resp->federacao_notificada);
        printf("      Detalhe: %s\n", resp->mensagem ? resp->mensagem : "");

        if (st == STATUS_OK || st == STATUS_OK_REPOSICAO_MUNICIPAL ||
            st == STATUS_OK_REMANEJAMENTO_FEDERAL || st == STATUS_SEM_ESTOQUE) {
            ctx->store.estoque_vacinas = resp->estoque_vacinas_municipio;
            ctx->store.vagas_consultas = resp->vagas_consultas_municipio;
            enviados++;
        } else {
            rejeitados++;
        }

        xdr_free((xdrproc_t)xdr_RespOperacao, (char *)resp);
        mun_store_remover_primeiro(&ctx->store);
    }

    clnt_destroy(clnt);

    printf("[%s/%s] === FIM DO DISPARO: ok=%zu | rejeitados=%zu | pendentes=%zu | Saldo(V:%u,C:%u) ===\n",
           ctx->mun->nome, ctx->cfg->estado_sigla,
           enviados, rejeitados, ctx->store.qtd,
           ctx->store.estoque_vacinas, ctx->store.vagas_consultas);

    if (erro_transporte) return STATUS_ERRO_INTERNO;
    if (total_inicial == 1) return ultimo_status;
    return (rejeitados > 0) ? ultimo_status : STATUS_OK;
}

static int ver_saldo_no_estado(ContextoMunicipio *ctx) {
    CLIENT *clnt = conectar_rpc_estado(ctx->cfg);
    if (!clnt) return STATUS_ERRO_INTERNO;

    ReqConsultaEstoque req;
    req.codigo_municipio = ctx->mun->codigo;

    RespEstoque *resp = consultar_estoque_1(&req, clnt);
    if (!resp) {
        clnt_perror(clnt, "[MUNICIPIO] Erro RPC ao verificar saldo");
        clnt_destroy(clnt);
        return STATUS_ERRO_INTERNO;
    }

    if (resp->status == STATUS_OK &&
        (ctx->store.qtd == 0 ||
         resp->estoque_vacinas_municipio > ctx->store.estoque_vacinas ||
         resp->vagas_consultas_municipio > ctx->store.vagas_consultas)) {
        ctx->store.estoque_vacinas = resp->estoque_vacinas_municipio;
        ctx->store.vagas_consultas = resp->vagas_consultas_municipio;
        mun_store_salvar(&ctx->store);
    }

    printf("[%s/%s] Saldos no Estado: vacinas=%u (aplic=%u) | vagas_consultas=%u (realiz=%u) | reservas_UF=(V:%u,C:%u)\n",
           ctx->mun->nome, ctx->cfg->estado_sigla,
           resp->estoque_vacinas_municipio, resp->total_vacinacoes_municipio,
           resp->vagas_consultas_municipio, resp->total_consultas_municipio,
           resp->estoque_reserva_estado, resp->vagas_reserva_estado);

    int st = resp->status;
    xdr_free((xdrproc_t)xdr_RespEstoque, (char *)resp);
    clnt_destroy(clnt);
    return st;
}

static int executar_solicitacao_reposicao(
    ContextoMunicipio *ctx,
    uint32_t tipo_recurso,
    uint32_t quantidade,
    const char *descricao
) {
    if (!validar_quantidade(quantidade) || !validar_nome_vacina(descricao)) {
        fprintf(stderr, "[%s] Parametros invalidos para reposicao\n", ctx->mun->nome);
        return STATUS_DADOS_INVALIDOS;
    }

    CLIENT *clnt = conectar_rpc_estado(ctx->cfg);
    if (!clnt) return STATUS_ERRO_INTERNO;

    int eh_consulta = (tipo_recurso == RECURSO_CONSULTA_MEDICA);
    const char *tipo_crc = eh_consulta ? "REPOSICAO_CONSULTA" : "REPOSICAO_VACINA";

    ChaveUsuarioDados dados_sys = { 1u, ctx->cfg->estado_codigo, ctx->mun->codigo };
    ChaveUsuarioEmpacotada chave_emp;
    chave_empacotar(&dados_sys, &chave_emp);

    uint32_t crc = 0;
    crc32_calcular_evento(&chave_emp, ctx->cfg->estado_codigo, ctx->mun->codigo,
                          quantidade, descricao, tipo_crc, &crc);

    ReqReposicao req;
    memset(&req, 0, sizeof(req));
    memcpy(req.chave_empacotada, chave_emp.bytes, CHAVE_USUARIO_BYTES);
    req.tipo_recurso = tipo_recurso;
    req.estado_atendimento = ctx->cfg->estado_codigo;
    req.municipio_atendimento = ctx->mun->codigo;
    req.quantidade = quantidade;
    req.descricao = (char *)descricao;
    req.crc32 = crc;

    RespOperacao *resp = solicitar_reposicao_1(&req, clnt);
    if (!resp) {
        clnt_perror(clnt, "[MUNICIPIO] Erro RPC em SOLICITAR_REPOSICAO");
        clnt_destroy(clnt);
        return STATUS_ERRO_INTERNO;
    }

    if (ctx->store.qtd == 0) {
        ctx->store.estoque_vacinas = resp->estoque_vacinas_municipio;
        ctx->store.vagas_consultas = resp->vagas_consultas_municipio;
        mun_store_salvar(&ctx->store);
    }

    printf("[%s] <- REPOSICAO | %s | V=%u C=%u | %s\n",
           ctx->mun->nome, status_para_texto(resp->status),
           resp->estoque_vacinas_municipio, resp->vagas_consultas_municipio,
           resp->mensagem ? resp->mensagem : "");

    int st = resp->status;
    xdr_free((xdrproc_t)xdr_RespOperacao, (char *)resp);
    clnt_destroy(clnt);
    return st;
}

static int executar_envio_mensal_federacao(ContextoMunicipio *ctx) {
    CLIENT *clnt = conectar_rpc_estado(ctx->cfg);
    if (!clnt) return STATUS_ERRO_INTERNO;

    ReqRelatorio req;
    req.codigo_solicitante = ctx->mun->codigo;

    RespOperacao *resp = enviar_relatorio_federacao_1(&req, clnt);
    if (!resp) {
        clnt_perror(clnt, "[MUNICIPIO] Erro RPC em ENVIAR_RELATORIO_FEDERACAO");
        clnt_destroy(clnt);
        return STATUS_ERRO_INTERNO;
    }

    if (resp->status == STATUS_OK) {
        ctx->store.estoque_vacinas = resp->estoque_vacinas_municipio;
        ctx->store.vagas_consultas = resp->vagas_consultas_municipio;
        mun_store_salvar(&ctx->store);
    }

    printf("[%s/%s] <- LOTE/FECHAMENTO FEDERACAO | %s | V=%u C=%u | resUF=(V:%u,C:%u) | fed_tcp=%d\n",
           ctx->mun->nome, ctx->cfg->estado_sigla, status_para_texto(resp->status),
           resp->estoque_vacinas_municipio, resp->vagas_consultas_municipio,
           resp->estoque_reserva_estado, resp->vagas_reserva_estado,
           resp->federacao_notificada);
    printf("             Detalhe: %s\n", resp->mensagem ? resp->mensagem : "");

    int st = resp->status;
    xdr_free((xdrproc_t)xdr_RespOperacao, (char *)resp);
    clnt_destroy(clnt);
    return st;
}

static int ler_linha(const char *prompt, char *buf, size_t len) {
    printf("%s", prompt);
    fflush(stdout);
    if (!fgets(buf, (int)len, stdin)) return -1;
    buf[strcspn(buf, "\r\n")] = '\0';
    return 0;
}

static void executar_menu_interativo(ContextoMunicipio *ctx) {
    char linha[128];

    for (;;) {
        printf("\n======================================================================\n");
        printf(" CIDADE: %s (Cod=%u) - Estado %s (%s, UF=%u)\n",
               ctx->mun->nome, (unsigned int)ctx->mun->codigo,
               ctx->cfg->estado_sigla, ctx->cfg->estado_nome, (unsigned int)ctx->cfg->estado_codigo);
        printf(" Arquivo local: %s\n", ctx->store.caminho_arquivo);
        printf(" Saldos locais -> Vacinas: %u | Vagas Consultas Medicas: %u | Fila: %zu\n",
               ctx->store.estoque_vacinas, ctx->store.vagas_consultas, ctx->store.qtd);
        printf("======================================================================\n");
        printf(" 1) Registrar VACINACAO (digite apenas o ID unico do usuario)\n");
        printf(" 2) Registrar CONSULTA MEDICA - hospital/sintomas (ID unico do usuario)\n");
        printf(" 3) Ver fila local pendente (memoria/arquivo da cidade)\n");
        printf(" 4) DISPARAR / ENVIAR lote pendente para o Estado agora (RPC)\n");
        printf(" 5) Ver saldos atualizados no servidor do Estado\n");
        printf(" 6) Solicitar reposicao ao Estado (vacinas ou vagas de consulta)\n");
        printf(" 7) Solicitar lote / fechamento com a Federacao (Socket TCP) e redistribuir\n");
        printf(" 8) Listar usuarios cadastrados (com seus IDs unicos de 82 bits)\n");
        printf(" 0) Sair\n");

        if (ler_linha("Opcao: ", linha, sizeof(linha)) != 0) break;

        if (strcmp(linha, "0") == 0) {
            break;
        } else if (strcmp(linha, "1") == 0 || strcmp(linha, "2") == 0) {
            uint32_t tipo = (strcmp(linha, "2") == 0) ? RECURSO_CONSULTA_MEDICA : RECURSO_VACINA;
            char id_str[64], desc[64];
            uint32_t qtd = 1u;

            if (ler_linha("ID unico (chave 82b hex ou UID cadastrado): ", id_str, sizeof(id_str)) != 0) continue;

            if (tipo == RECURSO_VACINA) {
                if (ler_linha("Quantidade de doses (>=1): ", linha, sizeof(linha)) != 0 ||
                    parse_uint32_estrito(linha, &qtd) != 0 || !validar_quantidade(qtd)) {
                    printf("Quantidade invalida.\n");
                    continue;
                }
                if (ler_linha("Nome da vacina (ex: COVID-19, Febre_Amarela): ", desc, sizeof(desc)) != 0 ||
                    !validar_nome_vacina(desc)) {
                    printf("Nome da vacina invalido.\n");
                    continue;
                }
            } else {
                if (ler_linha("Sintoma / motivo da consulta (ex: Febre_Alta, Dor_no_Peito): ", desc, sizeof(desc)) != 0 ||
                    !validar_nome_vacina(desc)) {
                    printf("Motivo invalido.\n");
                    continue;
                }
            }
            registrar_evento_local(ctx, tipo, id_str, qtd, desc, 0);
        } else if (strcmp(linha, "3") == 0) {
            mun_store_listar(&ctx->store);
        } else if (strcmp(linha, "4") == 0) {
            disparar_lote_para_estado(ctx);
        } else if (strcmp(linha, "5") == 0) {
            ver_saldo_no_estado(ctx);
        } else if (strcmp(linha, "6") == 0) {
            uint32_t tipo = 0, qtd = 0;
            char desc[64];
            if (ler_linha("Recurso (vacina/consulta): ", linha, sizeof(linha)) != 0 ||
                parse_tipo_recurso(linha, &tipo) != 0) {
                printf("Recurso invalido.\n");
                continue;
            }
            if (ler_linha("Quantidade: ", linha, sizeof(linha)) != 0 ||
                parse_uint32_estrito(linha, &qtd) != 0) {
                printf("Quantidade invalida.\n");
                continue;
            }
            if (ler_linha("Descricao: ", desc, sizeof(desc)) != 0) continue;
            executar_solicitacao_reposicao(ctx, tipo, qtd, desc);
        } else if (strcmp(linha, "7") == 0) {
            executar_envio_mensal_federacao(ctx);
        } else if (strcmp(linha, "8") == 0) {
            usuarios_imprimir_tabela(&ctx->usuarios);
        } else {
            printf("Opcao invalida.\n");
        }
    }
}

static void imprimir_ajuda(const char *prog) {
    printf("Uso:\n");
    printf("  %s -m <cod_mun> [-c config/federacao.conf]                                (menu interativo)\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] usuarios                                         (lista IDs cadastrados)\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] vacinar  <id_unico> <qtd> <vacina> [--crc-invalido]\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] consulta <id_unico> <qtd> <sintoma> [--crc-invalido]\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] pendentes\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] disparar\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] saldo\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] repor <vacina|consulta> <qtd> <descricao>\n", prog);
    printf("  %s -m <cod_mun> [-c cfg] enviar-federacao\n", prog);
}

int main(int argc, char *argv[]) {
    const char *caminho_cfg = CONFIG_PATH_PADRAO;
    const char *dir_dados = "";
    uint32_t cod_municipio = 0;
    int pos_cmd = 0;

    int i = 1;
    while (i < argc) {
        if ((strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--config") == 0) && i + 1 < argc) {
            caminho_cfg = argv[i + 1];
            i += 2;
        } else if ((strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--data-dir") == 0) && i + 1 < argc) {
            dir_dados = argv[i + 1];
            i += 2;
        } else if ((strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "--municipio") == 0) && i + 1 < argc) {
            if (parse_uint32_estrito(argv[i + 1], &cod_municipio) != 0) {
                fprintf(stderr, "Codigo de municipio invalido: %s\n", argv[i + 1]);
                return 1;
            }
            i += 2;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            imprimir_ajuda(argv[0]);
            return 0;
        } else {
            pos_cmd = i;
            break;
        }
    }

    if (!validar_codigo_municipio(cod_municipio)) {
        fprintf(stderr, "Informe o codigo do municipio com -m <codigo>.\n");
        imprimir_ajuda(argv[0]);
        return 1;
    }

    SistemaConfig cfg;
    if (config_carregar(caminho_cfg, &cfg) != 0) return 1;

    const MunicipioConfig *mun = config_buscar_municipio(&cfg, (uint16_t)cod_municipio);
    if (!mun) {
        fprintf(stderr, "Municipio %u nao encontrado em '%s'.\n", cod_municipio, caminho_cfg);
        return 1;
    }

    ContextoMunicipio ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.cfg = &cfg;
    ctx.mun = mun;

    usuarios_carregar(cfg.usuarios_arquivo, &ctx.usuarios);

    if (mun_store_init(&ctx.store, dir_dados, cfg.estado_sigla, mun->codigo, mun->nome,
                       mun->estoque_inicial, mun->vagas_consultas_inicial) != 0) {
        fprintf(stderr, "Erro ao inicializar arquivo local de %s\n", mun->nome);
        return 1;
    }

    int exit_code = 0;

    if (pos_cmd == 0) {
        executar_menu_interativo(&ctx);
    } else {
        const char *cmd = argv[pos_cmd];
        if (strcmp(cmd, "vacinar") == 0 || strcmp(cmd, "consulta") == 0) {
            uint32_t tipo = (strcmp(cmd, "consulta") == 0) ? RECURSO_CONSULTA_MEDICA : RECURSO_VACINA;
            if (pos_cmd + 3 >= argc) {
                fprintf(stderr, "Uso: %s <id_unico> <qtd> <descricao> [--crc-invalido]\n", cmd);
                exit_code = 1;
            } else {
                const char *id_str = argv[pos_cmd + 1];
                uint32_t qtd = 0;
                const char *desc = argv[pos_cmd + 3];
                int crc_inv = (pos_cmd + 4 < argc && strcmp(argv[pos_cmd + 4], "--crc-invalido") == 0);
                if (parse_uint32_estrito(argv[pos_cmd + 2], &qtd) != 0) {
                    fprintf(stderr, "[%s] Quantidade invalida\n", mun->nome);
                    exit_code = STATUS_DADOS_INVALIDOS;
                } else {
                    exit_code = registrar_evento_local(&ctx, tipo, id_str, qtd, desc, crc_inv);
                }
            }
        } else if (strcmp(cmd, "usuarios") == 0) {
            usuarios_imprimir_tabela(&ctx.usuarios);
        } else if (strcmp(cmd, "pendentes") == 0) {
            mun_store_listar(&ctx.store);
        } else if (strcmp(cmd, "disparar") == 0 || strcmp(cmd, "enviar") == 0) {
            exit_code = disparar_lote_para_estado(&ctx);
        } else if (strcmp(cmd, "saldo") == 0 || strcmp(cmd, "estoque") == 0) {
            exit_code = ver_saldo_no_estado(&ctx);
        } else if (strcmp(cmd, "repor") == 0) {
            if (pos_cmd + 3 >= argc) {
                fprintf(stderr, "Uso: repor <vacina|consulta> <qtd> <descricao>\n");
                exit_code = 1;
            } else {
                uint32_t tipo = 0, qtd = 0;
                if (parse_tipo_recurso(argv[pos_cmd + 1], &tipo) != 0 ||
                    parse_uint32_estrito(argv[pos_cmd + 2], &qtd) != 0) {
                    exit_code = STATUS_DADOS_INVALIDOS;
                } else {
                    exit_code = executar_solicitacao_reposicao(&ctx, tipo, qtd, argv[pos_cmd + 3]);
                }
            }
        } else if (strcmp(cmd, "enviar-federacao") == 0 || strcmp(cmd, "relatorio") == 0) {
            exit_code = executar_envio_mensal_federacao(&ctx);
        } else {
            fprintf(stderr, "Comando desconhecido: %s\n", cmd);
            imprimir_ajuda(argv[0]);
            exit_code = 1;
        }
    }

    mun_store_liberar(&ctx.store);
    return exit_code;
}
