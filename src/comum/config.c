#include "config.h"
#include "estados_uf.h"
#include "usuarios.h"
#include "validacao.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *trim(char *s) {
    while (*s && isspace((unsigned char)*s)) {
        ++s;
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static int parse_municipio_linha(const char *valor, MunicipioConfig *m) {
    char copia[256];
    if (strlen(valor) >= sizeof(copia)) {
        return -1;
    }
    strcpy(copia, valor);

    char *p1 = strchr(copia, ',');
    if (!p1) return -1;
    *p1 = '\0';

    char *p2 = strchr(p1 + 1, ',');
    if (!p2) return -1;
    *p2 = '\0';

    char *p3 = strchr(p2 + 1, ',');
    char *s_vagas = NULL;
    if (p3) {
        *p3 = '\0';
        s_vagas = trim(p3 + 1);
    }

    char *s_cod = trim(copia);
    char *s_nome = trim(p1 + 1);
    char *s_est = trim(p2 + 1);

    uint32_t cod = 0, est = 0, vagas = 0;
    if (parse_uint32_estrito(s_cod, &cod) != 0 || !validar_codigo_municipio(cod)) {
        return -1;
    }
    if (parse_uint32_estrito(s_est, &est) != 0) {
        return -1;
    }
    if (s_vagas) {
        if (parse_uint32_estrito(s_vagas, &vagas) != 0) return -1;
    } else {
        vagas = est;
    }
    if (*s_nome == '\0' || strlen(s_nome) >= MAX_NOME_LEN) {
        return -1;
    }

    m->codigo = (uint16_t)cod;
    strcpy(m->nome, s_nome);
    m->estoque_inicial = est;
    m->vagas_consultas_inicial = vagas;
    return 0;
}

int config_carregar(const char *caminho, SistemaConfig *cfg) {
    if (!caminho || !cfg) {
        return -1;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->federacao_timeout_seg = 5;
    snprintf(cfg->usuarios_arquivo, sizeof(cfg->usuarios_arquivo), "%s", USUARIOS_ARQ_PADRAO);

    FILE *fp = fopen(caminho, "r");
    if (!fp) {
        fprintf(stderr, "[CONFIG] Erro ao abrir arquivo de configuracao '%s'\n", caminho);
        return -1;
    }

    char linha[512];
    int num_linha = 0;
    while (fgets(linha, sizeof(linha), fp)) {
        ++num_linha;

        char *hash = strchr(linha, '#');
        if (hash) *hash = '\0';

        char *limpa = trim(linha);
        if (*limpa == '\0') continue;

        char *eq = strchr(limpa, '=');
        if (!eq) {
            fprintf(stderr, "[CONFIG] Linha %d invalida: %s\n", num_linha, limpa);
            fclose(fp);
            return -1;
        }
        *eq = '\0';
        char *chave = trim(limpa);
        char *valor = trim(eq + 1);

        if (strcmp(chave, "federacao_ip") == 0) {
            if (strlen(valor) >= MAX_IP_LEN) { fclose(fp); return -1; }
            strcpy(cfg->federacao_ip, valor);
        } else if (strcmp(chave, "federacao_porta") == 0) {
            uint32_t porta = 0;
            if (parse_uint32_estrito(valor, &porta) != 0 || porta < 1 || porta > 65535) {
                fprintf(stderr, "[CONFIG] federacao_porta invalida na linha %d\n", num_linha);
                fclose(fp);
                return -1;
            }
            cfg->federacao_porta = (uint16_t)porta;
        } else if (strcmp(chave, "federacao_timeout_seg") == 0) {
            uint32_t t = 0;
            if (parse_uint32_estrito(valor, &t) != 0 || t < 1 || t > 120) { fclose(fp); return -1; }
            cfg->federacao_timeout_seg = (int)t;
        } else if (strcmp(chave, "estado_codigo") == 0) {
            uint32_t cod = 0;
            if (parse_uint32_estrito(valor, &cod) != 0 || !validar_codigo_estado(cod)) {
                fprintf(stderr, "[CONFIG] estado_codigo invalido (1..27) na linha %d\n", num_linha);
                fclose(fp);
                return -1;
            }
            cfg->estado_codigo = (uint8_t)cod;
        } else if (strcmp(chave, "estado_sigla") == 0) {
            if (strlen(valor) >= MAX_SIGLA_LEN || *valor == '\0') { fclose(fp); return -1; }
            strcpy(cfg->estado_sigla, valor);
        } else if (strcmp(chave, "estado_nome") == 0) {
            if (strlen(valor) >= MAX_NOME_LEN || *valor == '\0') { fclose(fp); return -1; }
            strcpy(cfg->estado_nome, valor);
        } else if (strcmp(chave, "estado_ip") == 0) {
            if (strlen(valor) >= MAX_IP_LEN || *valor == '\0') { fclose(fp); return -1; }
            strcpy(cfg->estado_ip, valor);
        } else if (strcmp(chave, "estado_porta_rpc") == 0) {
            uint32_t porta = 0;
            if (parse_uint32_estrito(valor, &porta) != 0 || porta > 65535) { fclose(fp); return -1; }
            cfg->estado_porta_rpc = (uint16_t)porta;
        } else if (strcmp(chave, "estado_usar_rpcbind") == 0) {
            uint32_t flag = 0;
            if (parse_uint32_estrito(valor, &flag) != 0 || flag > 1) { fclose(fp); return -1; }
            cfg->estado_usar_rpcbind = (int)flag;
        } else if (strcmp(chave, "estado_estoque_reserva") == 0) {
            uint32_t est = 0;
            if (parse_uint32_estrito(valor, &est) != 0) { fclose(fp); return -1; }
            cfg->estado_estoque_reserva = est;
        } else if (strcmp(chave, "estado_vagas_reserva") == 0) {
            uint32_t vagas = 0;
            if (parse_uint32_estrito(valor, &vagas) != 0) { fclose(fp); return -1; }
            cfg->estado_vagas_reserva = vagas;
        } else if (strcmp(chave, "usuarios_arquivo") == 0) {
            if (strlen(valor) >= MAX_PATH_LEN || *valor == '\0') { fclose(fp); return -1; }
            strcpy(cfg->usuarios_arquivo, valor);
        } else if (strcmp(chave, "municipio") == 0) {
            if (cfg->num_municipios >= MAX_MUNICIPIOS) {
                fclose(fp);
                return -1;
            }
            MunicipioConfig m;
            memset(&m, 0, sizeof(m));
            if (parse_municipio_linha(valor, &m) != 0) {
                fprintf(stderr, "[CONFIG] Municipio invalido na linha %d: %s\n", num_linha, valor);
                fclose(fp);
                return -1;
            }
            if (config_buscar_municipio(cfg, m.codigo) != NULL) {
                fprintf(stderr, "[CONFIG] Codigo de municipio duplicado (%u) na linha %d\n",
                        (unsigned int)m.codigo, num_linha);
                fclose(fp);
                return -1;
            }
            cfg->municipios[cfg->num_municipios++] = m;
        } else {
            fprintf(stderr, "[CONFIG] Aviso: chave desconhecida '%s' na linha %d ignorada\n", chave, num_linha);
        }
    }

    fclose(fp);

    if (cfg->federacao_ip[0] == '\0' || cfg->federacao_porta == 0) {
        fprintf(stderr, "[CONFIG] federacao_ip e federacao_porta sao obrigatorios\n");
        return -1;
    }
    if (cfg->estado_ip[0] == '\0' || !validar_codigo_estado(cfg->estado_codigo)) {
        fprintf(stderr, "[CONFIG] estado_ip e estado_codigo (1..27) sao obrigatorios\n");
        return -1;
    }
    if (cfg->estado_porta_rpc == 0 && !cfg->estado_usar_rpcbind) {
        fprintf(stderr, "[CONFIG] Defina estado_porta_rpc > 0 ou estado_usar_rpcbind = 1\n");
        return -1;
    }
    if (cfg->num_municipios < 10) {
        fprintf(stderr, "[CONFIG] Regra do projeto exige pelo menos 10 municipios (encontrados: %zu)\n",
                cfg->num_municipios);
        return -1;
    }
    if (cfg->estado_sigla[0] == '\0') {
        snprintf(cfg->estado_sigla, sizeof(cfg->estado_sigla), "%s", uf_sigla(cfg->estado_codigo));
    }
    if (cfg->estado_nome[0] == '\0') {
        snprintf(cfg->estado_nome, sizeof(cfg->estado_nome), "%s", uf_nome(cfg->estado_codigo));
    }

    return 0;
}

const MunicipioConfig *config_buscar_municipio(const SistemaConfig *cfg, uint16_t codigo) {
    if (!cfg) return NULL;
    for (size_t i = 0; i < cfg->num_municipios; ++i) {
        if (cfg->municipios[i].codigo == codigo) {
            return &cfg->municipios[i];
        }
    }
    return NULL;
}

void config_imprimir_resumo(const SistemaConfig *cfg) {
    if (!cfg) return;
    printf("==================================================================\n");
    printf(" Configuracao Carregada (Vacinacao + Consultas Medicas | CRC32)\n");
    printf("  Federacao Socket TCP (PC Claudio): %s:%u (timeout=%ds)\n",
           cfg->federacao_ip, (unsigned int)cfg->federacao_porta, cfg->federacao_timeout_seg);
    printf("  Estado RPC                       : %s (%s, UF=%u) em %s:%u (rpcbind=%s)\n",
           cfg->estado_nome, cfg->estado_sigla, (unsigned int)cfg->estado_codigo,
           cfg->estado_ip, (unsigned int)cfg->estado_porta_rpc,
           cfg->estado_usar_rpcbind ? "sim" : "nao");
    printf("  Reservas do Estado               : vacinas=%u | vagas_consultas=%u\n",
           cfg->estado_estoque_reserva, cfg->estado_vagas_reserva);
    printf("  Municipios cadastrados           : %zu\n", cfg->num_municipios);
    printf("==================================================================\n");
}
