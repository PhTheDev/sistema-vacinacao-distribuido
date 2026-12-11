#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../comum/config.h"
#include "../comum/estados_uf.h"
#include "../comum/federacao_protocolo.h"

/*
 * Servidor Mock da Federacao (simula o PC do Prof. Claudio em Socket TCP porta 80 / configuravel).
 * Recebe a struct PacoteFederacao (matriz [2][32] com os 27 estados, consultas e vacinas + CRC32)
 * de multiplos estados (ex: Acre e Roraima) e consolida o balanco nacional em arquivo.
 */

static volatile sig_atomic_t g_rodando = 1;
static int g_server_fd = -1;

static uint32_t g_protocolos = 0;
static uint32_t g_estados_recebidos[UF_VETOR_POSICOES];
static int32_t  g_balanco_nacional[2][UF_VETOR_POSICOES]; /* [0]=consultas, [1]=vacinas */
static uint32_t g_total_atend_fora[2][UF_VETOR_POSICOES];

static void tratar_sinal(int sig) {
    (void)sig;
    g_rodando = 0;
    if (g_server_fd >= 0) {
        close(g_server_fd);
        g_server_fd = -1;
    }
}

static void hora_atual(char *buf, size_t len) {
    time_t now = time(NULL);
    struct tm tm_buf;
    localtime_r(&now, &tm_buf);
    strftime(buf, len, "%Y-%m-%d %H:%M:%S", &tm_buf);
}

static int recv_all_bytes(int fd, void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = recv(fd, p + got, len - got, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

static void salvar_balanco_nacional(void) {
    mkdir("data", 0755);
    mkdir("data/federacao", 0755);

    FILE *fp = fopen("data/federacao/balanco_nacional.dat", "w");
    if (!fp) return;

    fprintf(fp, "id_uf;sigla;estado;pacotes_enviados;consultas_de_fora;saldo_consultas;vacinas_de_fora;saldo_vacinas\n");
    for (uint8_t uf = 1; uf <= UF_TOTAL_ESTADOS; ++uf) {
        fprintf(fp, "%u;%s;%s;%u;%u;%d;%u;%d\n",
                (unsigned int)uf, uf_sigla(uf), uf_nome(uf),
                g_estados_recebidos[uf],
                g_total_atend_fora[FED_IDX_CONSULTAS][uf],
                g_balanco_nacional[FED_IDX_CONSULTAS][uf],
                g_total_atend_fora[FED_IDX_VACINAS][uf],
                g_balanco_nacional[FED_IDX_VACINAS][uf]);
    }
    fclose(fp);
}

static void atender_estado(int cli_fd, const char *ip_cli) {
    PacoteFederacao pkt;
    RespostaFederacao resp;
    memset(&pkt, 0, sizeof(pkt));
    memset(&resp, 0, sizeof(resp));
    resp.magic = FED_MAGIC;

    if (recv_all_bytes(cli_fd, &pkt, sizeof(pkt)) != 0) {
        return;
    }

    char ts[32];
    hora_atual(ts, sizeof(ts));

    if (!federacao_pacote_validar_crc32(&pkt)) {
        printf("[%s] [FEDERACAO-TCP] (%s) REJEITADO: CRC32 invalido (0x%08" PRIx32 ")\n",
               ts, ip_cli, pkt.crc32);
        fflush(stdout);
        resp.status = 4;
        snprintf(resp.mensagem, sizeof(resp.mensagem), "CRC32 invalido no PacoteFederacao");
        ssize_t ignored = send(cli_fd, &resp, sizeof(resp), 0);
        (void)ignored;
        return;
    }

    uint8_t uf_rem = pkt.estado_remetente;
    uint32_t proto = ++g_protocolos;
    if (uf_rem >= 1 && uf_rem <= UF_TOTAL_ESTADOS) {
        g_estados_recebidos[uf_rem]++;
    }

    const char *tipo_str = (pkt.tipo_pacote == FED_TIPO_ESGOTAMENTO)
        ? "ESGOTAMENTO_MUNICIPIO" : "BALANCO_MENSAL_ESTADO";

    printf("[%s] [FEDERACAO-TCP] (%s) #%u %s | Remetente: UF=%u (%s) | CRC32=%08" PRIx32 " OK\n",
           ts, ip_cli, proto, tipo_str, (unsigned int)uf_rem, uf_sigla(uf_rem), pkt.crc32);
    printf("    Estoque=%u (nec=%u) | VagasConsultas=%u (nec=%u) | MunAlerta=%u\n",
           pkt.estoque_total_vacinas, pkt.necessidade_vacinas,
           pkt.vagas_total_consultas, pkt.necessidade_consultas,
           (unsigned int)pkt.municipio_alerta);

    /* Consolida vetor de 32 posicoes (27 estados) para consultas [0] e vacinas [1] */
    for (uint8_t uf = 1; uf <= UF_TOTAL_ESTADOS; ++uf) {
        uint32_t qc = pkt.qtd_usuarios_outros_estados[FED_IDX_CONSULTAS][uf];
        uint32_t qv = pkt.qtd_usuarios_outros_estados[FED_IDX_VACINAS][uf];
        int32_t  sc = pkt.saldo_compensacao_estados[FED_IDX_CONSULTAS][uf];
        int32_t  sv = pkt.saldo_compensacao_estados[FED_IDX_VACINAS][uf];

        if (pkt.tipo_pacote == FED_TIPO_BALANCO_MENSAL) {
            g_total_atend_fora[FED_IDX_CONSULTAS][uf] += qc;
            g_total_atend_fora[FED_IDX_VACINAS][uf] += qv;
            g_balanco_nacional[FED_IDX_CONSULTAS][uf] += sc;
            g_balanco_nacional[FED_IDX_VACINAS][uf] += sv;
        }

        if (qc > 0 || qv > 0 || sc != 0 || sv != 0) {
            printf("    -> UF=%02u (%s): Consultas(qtd=%u, saldo=%+d) | Vacinas(qtd=%u, saldo=%+d)\n",
                   (unsigned int)uf, uf_sigla(uf), qc, sc, qv, sv);
        }
    }
    fflush(stdout);
    salvar_balanco_nacional();

    resp.status = 0;
    resp.protocolo = proto;
    resp.vacinas_enviadas = 0;
    resp.vagas_consultas_enviadas = 0;

    if (pkt.tipo_pacote == FED_TIPO_BALANCO_MENSAL) {
        if (pkt.necessidade_vacinas > 0) {
            resp.vacinas_enviadas = pkt.necessidade_vacinas + 60u;
        }
        if (pkt.necessidade_consultas > 0) {
            resp.vagas_consultas_enviadas = pkt.necessidade_consultas + 40u;
        }
        if (resp.vacinas_enviadas > 0 || resp.vagas_consultas_enviadas > 0) {
            printf("    -> LOTE APROVADO PARA %s: +%u vacinas | +%u vagas de consulta\n",
                   uf_sigla(uf_rem), resp.vacinas_enviadas, resp.vagas_consultas_enviadas);
            fflush(stdout);
        }
    }

    snprintf(resp.mensagem, sizeof(resp.mensagem),
             "%s recebido de %s (lote +%u vac, +%u cons | CRC32 OK)",
             tipo_str, uf_sigla(uf_rem), resp.vacinas_enviadas, resp.vagas_consultas_enviadas);
    ssize_t ignored = send(cli_fd, &resp, sizeof(resp), 0);
    (void)ignored;
}

int main(int argc, char *argv[]) {
    const char *caminho_cfg = CONFIG_PATH_PADRAO;
    uint16_t porta_override = 0;

    for (int i = 1; i < argc; ++i) {
        if ((strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--config") == 0) && i + 1 < argc) {
            caminho_cfg = argv[++i];
        } else if ((strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "--porta") == 0) && i + 1 < argc) {
            porta_override = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Uso: %s [-c config/federacao.conf] [-p porta_tcp]\n", argv[0]);
            return 0;
        }
    }

    SistemaConfig cfg;
    if (config_carregar(caminho_cfg, &cfg) != 0) return 1;

    uint16_t porta = (porta_override > 0) ? porta_override : cfg.federacao_porta;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = tratar_sinal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("[FEDERACAO-TCP] socket");
        return 1;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(porta);
    if (strcmp(cfg.federacao_ip, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else if (inet_pton(AF_INET, cfg.federacao_ip, &addr.sin_addr) != 1) {
        fprintf(stderr, "[FEDERACAO-TCP] IP invalido: %s\n", cfg.federacao_ip);
        close(fd);
        return 1;
    }

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("[FEDERACAO-TCP] bind (dica: porta 80 exige sudo; para teste local use porta 8080)");
        close(fd);
        return 1;
    }

    if (listen(fd, 32) < 0) {
        perror("[FEDERACAO-TCP] listen");
        close(fd);
        return 1;
    }

    g_server_fd = fd;
    printf("[FEDERACAO-TCP] Servidor Mock (PC do Prof. Claudio) escutando em %s:%u (struct=%zu bytes)...\n",
           cfg.federacao_ip, (unsigned int)porta, sizeof(PacoteFederacao));
    fflush(stdout);

    while (g_rodando) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int cli_fd = accept(fd, (struct sockaddr *)&cli_addr, &cli_len);
        if (cli_fd < 0) {
            if (!g_rodando || errno == EINTR || errno == EBADF) break;
            perror("[FEDERACAO-TCP] accept");
            continue;
        }
        char ip_str[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &cli_addr.sin_addr, ip_str, sizeof(ip_str));
        atender_estado(cli_fd, ip_str);
        close(cli_fd);
    }

    printf("\n==================== BALANCO NACIONAL CONSOLIDADO (FEDERACAO) ====================\n");
    printf("Pacotes recebidos: %u | Arquivo: data/federacao/balanco_nacional.dat\n", g_protocolos);
    for (uint8_t uf = 1; uf <= UF_TOTAL_ESTADOS; ++uf) {
        if (g_estados_recebidos[uf] > 0 ||
            g_balanco_nacional[FED_IDX_CONSULTAS][uf] != 0 ||
            g_balanco_nacional[FED_IDX_VACINAS][uf] != 0) {
            printf("  UF=%02u (%s - %-18s) | envios=%u | Consultas_saldo=%+d | Vacinas_saldo=%+d\n",
                   (unsigned int)uf, uf_sigla(uf), uf_nome(uf),
                   g_estados_recebidos[uf],
                   g_balanco_nacional[FED_IDX_CONSULTAS][uf],
                   g_balanco_nacional[FED_IDX_VACINAS][uf]);
        }
    }
    printf("==================================================================================\n");
    fflush(stdout);

    if (g_server_fd >= 0) close(g_server_fd);
    return 0;
}
