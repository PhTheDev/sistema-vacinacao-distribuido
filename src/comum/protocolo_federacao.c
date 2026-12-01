#define _DEFAULT_SOURCE

#include "protocolo_federacao.h"

#include <arpa/inet.h>
#include <errno.h>
#include <inttypes.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static int send_all(int fd, const char *buf, size_t len) {
    size_t total = 0;
    while (total < len) {
        ssize_t n = send(fd, buf + total, len - total, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        total += (size_t)n;
    }
    return 0;
}

static int recv_line(int fd, char *buf, size_t buf_len) {
    if (!buf || buf_len < 2) {
        return -1;
    }
    size_t pos = 0;
    while (pos < buf_len - 1) {
        char c = 0;
        ssize_t n = recv(fd, &c, 1, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) {
            break;
        }
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            break;
        }
        buf[pos++] = c;
    }
    buf[pos] = '\0';
    return (pos > 0) ? 0 : -1;
}

static int conectar_federacao_tcp(const SistemaConfig *cfg) {
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    char porta_str[16];

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    snprintf(porta_str, sizeof(porta_str), "%u", (unsigned int)cfg->federacao_porta);
    int gai = getaddrinfo(cfg->federacao_ip, porta_str, &hints, &res);
    if (gai != 0 || !res) {
        fprintf(stderr, "[SOCKET-FED] Erro ao resolver endereco %s:%u (%s)\n",
                cfg->federacao_ip, (unsigned int)cfg->federacao_porta, gai_strerror(gai));
        return -1;
    }

    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        perror("[SOCKET-FED] socket");
        freeaddrinfo(res);
        return -1;
    }

    struct timeval tv;
    tv.tv_sec = (cfg->federacao_timeout_seg > 0) ? cfg->federacao_timeout_seg : 5;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (connect(fd, res->ai_addr, res->ai_addrlen) < 0) {
        fprintf(stderr, "[SOCKET-FED] Falha ao conectar na Federacao (%s:%u): %s\n",
                cfg->federacao_ip, (unsigned int)cfg->federacao_porta, strerror(errno));
        close(fd);
        freeaddrinfo(res);
        return -1;
    }

    freeaddrinfo(res);
    return fd;
}

int federacao_enviar_mensagem(
    const SistemaConfig *cfg,
    const char *mensagem,
    char *resp_buf,
    size_t resp_len
) {
    if (!cfg || !mensagem) {
        return -1;
    }
    if (resp_buf && resp_len > 0) {
        resp_buf[0] = '\0';
    }

    int fd = conectar_federacao_tcp(cfg);
    if (fd < 0) {
        if (resp_buf && resp_len > 0) {
            snprintf(resp_buf, resp_len, "ERRO|Federacao indisponivel em %s:%u",
                     cfg->federacao_ip, (unsigned int)cfg->federacao_porta);
        }
        return -1;
    }

    size_t len = strlen(mensagem);
    int rc = send_all(fd, mensagem, len);
    if (rc == 0 && (len == 0 || mensagem[len - 1] != '\n')) {
        rc = send_all(fd, "\n", 1);
    }
    if (rc != 0) {
        fprintf(stderr, "[SOCKET-FED] Falha ao enviar dados para a Federacao\n");
        close(fd);
        return -1;
    }

    if (resp_buf && resp_len > 0) {
        if (recv_line(fd, resp_buf, resp_len) != 0) {
            snprintf(resp_buf, resp_len, "OK|Mensagem enviada (sem resposta textual da Federacao)");
        }
    }

    close(fd);
    return 0;
}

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
) {
    char msg[1024];
    int n = snprintf(
        msg, sizeof(msg),
        "ESGOTAMENTO_MUNICIPIO|estado=%u|sigla=%s|municipio=%u|nome=%s|usuario_chave=%s|doses_solicitadas=%" PRIu32 "|vacina=%s|hash=%s\n",
        (unsigned int)cfg->estado_codigo,
        cfg->estado_sigla,
        (unsigned int)codigo_municipio,
        nome_municipio ? nome_municipio : "DESCONHECIDO",
        chave_usuario_hex ? chave_usuario_hex : "N/A",
        doses_solicitadas,
        nome_vacina ? nome_vacina : "N/A",
        hash_sha256 ? hash_sha256 : "N/A"
    );
    if (n <= 0 || (size_t)n >= sizeof(msg)) {
        return -1;
    }
    return federacao_enviar_mensagem(cfg, msg, resp_buf, resp_len);
}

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
) {
    char msg[1024];
    int n = snprintf(
        msg, sizeof(msg),
        "REMANEJAMENTO_INTERESTADUAL|estado_origem=%u|estado_destino=%u|sigla_destino=%s|municipio_vacinacao=%u|usuario_chave=%s|doses=%" PRIu32 "|vacina=%s|hash=%s\n",
        (unsigned int)estado_origem,
        (unsigned int)estado_destino,
        cfg->estado_sigla,
        (unsigned int)municipio_vacinacao,
        chave_usuario_hex ? chave_usuario_hex : "N/A",
        doses,
        nome_vacina ? nome_vacina : "N/A",
        hash_sha256 ? hash_sha256 : "N/A"
    );
    if (n <= 0 || (size_t)n >= sizeof(msg)) {
        return -1;
    }
    return federacao_enviar_mensagem(cfg, msg, resp_buf, resp_len);
}

int federacao_enviar_distribuicao(
    const SistemaConfig *cfg,
    uint32_t estoque_reserva_atual,
    uint32_t estoque_total_municipios,
    uint32_t necessidade_total,
    const char *detalhes_municipios,
    char *resp_buf,
    size_t resp_len
) {
    char msg[2048];
    int n = snprintf(
        msg, sizeof(msg),
        "DISTRIBUICAO_ESTADO|estado=%u|sigla=%s|reserva=%" PRIu32 "|total_municipios=%zu|estoque_total=%" PRIu32 "|necessidade_total=%" PRIu32 "|detalhes=%s\n",
        (unsigned int)cfg->estado_codigo,
        cfg->estado_sigla,
        estoque_reserva_atual,
        cfg->num_municipios,
        estoque_total_municipios,
        necessidade_total,
        detalhes_municipios ? detalhes_municipios : ""
    );
    if (n <= 0 || (size_t)n >= sizeof(msg)) {
        return -1;
    }
    return federacao_enviar_mensagem(cfg, msg, resp_buf, resp_len);
}
