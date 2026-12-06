#include "federacao_protocolo.h"
#include "crc32.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static int send_all_bytes(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = send(fd, p + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        sent += (size_t)n;
    }
    return 0;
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

void federacao_pacote_assinar_crc32(PacoteFederacao *pkt) {
    if (!pkt) return;
    pkt->magic = FED_MAGIC;
    pkt->crc32 = 0;
    pkt->crc32 = crc32_calcular((const uint8_t *)pkt, offsetof(PacoteFederacao, crc32));
}

int federacao_pacote_validar_crc32(const PacoteFederacao *pkt) {
    if (!pkt || pkt->magic != FED_MAGIC) {
        return 0;
    }
    uint32_t esperado = crc32_calcular((const uint8_t *)pkt, offsetof(PacoteFederacao, crc32));
    return (esperado == pkt->crc32) ? 1 : 0;
}

int federacao_socket_enviar_pacote(
    const SistemaConfig *cfg,
    const PacoteFederacao *pkt,
    RespostaFederacao *resp_out
) {
    if (!cfg || !pkt) return -1;

    struct addrinfo hints;
    struct addrinfo *res = NULL;
    char porta_str[16];
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    snprintf(porta_str, sizeof(porta_str), "%u", (unsigned int)cfg->federacao_porta);
    int gai = getaddrinfo(cfg->federacao_ip, porta_str, &hints, &res);
    if (gai != 0 || !res) {
        fprintf(stderr, "[SOCKET-FED] Erro ao resolver %s:%u (%s)\n",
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

    if (send_all_bytes(fd, pkt, sizeof(*pkt)) != 0) {
        fprintf(stderr, "[SOCKET-FED] Erro ao enviar struct PacoteFederacao\n");
        close(fd);
        return -1;
    }

    if (resp_out) {
        memset(resp_out, 0, sizeof(*resp_out));
        if (recv_all_bytes(fd, resp_out, sizeof(*resp_out)) != 0 || resp_out->magic != FED_MAGIC) {
            resp_out->status = 0;
            snprintf(resp_out->mensagem, sizeof(resp_out->mensagem),
                     "Struct enviada via TCP porta %u (sem ACK binario)",
                     (unsigned int)cfg->federacao_porta);
        }
    }

    close(fd);
    return 0;
}
