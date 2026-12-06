#include "estado_db.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR_OP(p) _mkdir(p)
#else
#define MKDIR_OP(p) mkdir((p), 0755)
#endif

static int garantir_diretorios(const char *dir) {
    char tmp[256];
    if (!dir || strlen(dir) >= sizeof(tmp)) return -1;
    strcpy(tmp, dir);

    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            char orig = *p;
            *p = '\0';
            if (MKDIR_OP(tmp) != 0 && errno != EEXIST) return -1;
            *p = orig;
        }
    }
    if (MKDIR_OP(tmp) != 0 && errno != EEXIST) return -1;
    return 0;
}

static void sanitizar(const char *in, char *out, size_t out_len) {
    if (!out || out_len == 0) return;
    if (!in) { out[0] = '\0'; return; }
    size_t j = 0;
    for (size_t i = 0; in[i] != '\0' && j + 1 < out_len; ++i) {
        char c = in[i];
        if (c == ';' || c == '\r' || c == '\n') c = ' ';
        out[j++] = c;
    }
    out[j] = '\0';
}

int estado_db_init(const char *dir_db, const char *sigla_uf, int reset) {
    if (!dir_db || !sigla_uf) return -1;
    if (garantir_diretorios(dir_db) != 0) return -1;

    char path_oc[300], path_mun[300], path_uf[300];
    snprintf(path_oc,  sizeof(path_oc),  "%s/ocorrencias_%s.dat", dir_db, sigla_uf);
    snprintf(path_mun, sizeof(path_mun), "%s/municipios_%s.dat", dir_db, sigla_uf);
    snprintf(path_uf,  sizeof(path_uf),  "%s/outros_estados_%s.dat", dir_db, sigla_uf);

    if (reset) {
        remove(path_mun);
        remove(path_oc);
        remove(path_uf);
    }

    FILE *check = fopen(path_oc, "r");
    if (!check) {
        FILE *fp = fopen(path_oc, "w");
        if (!fp) return -1;
        fprintf(fp, "seq;data_hora;tipo_ocorrencia;recurso;municipio_atendimento;usuario_id;uf_origem;municipio_origem;chave_82bits;quantidade;descricao;crc32;detalhe\n");
        fclose(fp);
    } else {
        fclose(check);
    }
    return 0;
}

int estado_db_carregar_municipios(
    const char *dir_db,
    const char *sigla_uf,
    EstadoDbMunicipioRow *rows,
    size_t num_rows
) {
    if (!dir_db || !sigla_uf || !rows || num_rows == 0) return -1;

    char path[300];
    snprintf(path, sizeof(path), "%s/municipios_%s.dat", dir_db, sigla_uf);
    FILE *fp = fopen(path, "r");
    if (!fp) return 1;

    char linha[512];
    int primeira = 1;
    while (fgets(linha, sizeof(linha), fp)) {
        if (primeira) { primeira = 0; continue; }
        unsigned int cod = 0, vac = 0, cons = 0, tv = 0, tc = 0, tb = 0;
        int av = 0, ac = 0;
        char nome[64];
        if (sscanf(linha, "%u;%63[^;];%u;%u;%u;%u;%u;%d;%d",
                   &cod, nome, &vac, &cons, &tv, &tc, &tb, &av, &ac) == 9) {
            for (size_t i = 0; i < num_rows; ++i) {
                if (rows[i].codigo == (uint16_t)cod) {
                    rows[i].estoque_vacinas = vac;
                    rows[i].vagas_consultas = cons;
                    rows[i].total_vacinacoes = tv;
                    rows[i].total_consultas = tc;
                    rows[i].total_bloqueios = tb;
                    rows[i].ajuste_intermunicipal_vacinas = av;
                    rows[i].ajuste_intermunicipal_consultas = ac;
                    break;
                }
            }
        }
    }

    fclose(fp);
    return 0;
}

int estado_db_salvar_municipios(
    const char *dir_db,
    const char *sigla_uf,
    const EstadoDbMunicipioRow *rows,
    size_t num_rows
) {
    if (!dir_db || !sigla_uf || !rows) return -1;

    char path[300];
    snprintf(path, sizeof(path), "%s/municipios_%s.dat", dir_db, sigla_uf);
    FILE *fp = fopen(path, "w");
    if (!fp) return -1;

    fprintf(fp, "codigo_municipio;cidade;estoque_vacinas;vagas_consultas;total_vacinacoes;total_consultas;total_bloqueios;ajuste_vacinas;ajuste_consultas\n");
    for (size_t i = 0; i < num_rows; ++i) {
        char nome_ok[64];
        sanitizar(rows[i].nome, nome_ok, sizeof(nome_ok));
        fprintf(fp, "%u;%s;%u;%u;%u;%u;%u;%d;%d\n",
                (unsigned int)rows[i].codigo,
                nome_ok,
                rows[i].estoque_vacinas,
                rows[i].vagas_consultas,
                rows[i].total_vacinacoes,
                rows[i].total_consultas,
                rows[i].total_bloqueios,
                rows[i].ajuste_intermunicipal_vacinas,
                rows[i].ajuste_intermunicipal_consultas);
    }

    fclose(fp);
    return 0;
}

int estado_db_registrar_ocorrencia(
    const char *dir_db,
    const char *sigla_uf,
    uint32_t seq,
    const char *data_hora,
    const char *tipo_ocorrencia,
    const char *recurso,
    uint16_t municipio_atendimento,
    uint64_t usuario_id,
    uint8_t uf_origem,
    uint16_t municipio_origem,
    const char *chave_hex,
    uint32_t quantidade,
    const char *descricao,
    uint32_t crc32,
    const char *detalhe
) {
    if (!dir_db || !sigla_uf) return -1;
    char path[300];
    snprintf(path, sizeof(path), "%s/ocorrencias_%s.dat", dir_db, sigla_uf);
    FILE *fp = fopen(path, "a");
    if (!fp) return -1;

    char desc_ok[64], det_ok[200];
    sanitizar(descricao, desc_ok, sizeof(desc_ok));
    sanitizar(detalhe, det_ok, sizeof(det_ok));

    fprintf(fp, "%u;%s;%s;%s;%u;%" PRIu64 ";%u;%u;%s;%u;%s;%08" PRIx32 ";%s\n",
            seq,
            data_hora ? data_hora : "",
            tipo_ocorrencia ? tipo_ocorrencia : "",
            recurso ? recurso : "",
            (unsigned int)municipio_atendimento,
            usuario_id,
            (unsigned int)uf_origem,
            (unsigned int)municipio_origem,
            chave_hex ? chave_hex : "",
            quantidade,
            desc_ok,
            crc32,
            det_ok);

    fclose(fp);
    return 0;
}

int estado_db_salvar_outros_estados(
    const char *dir_db,
    const char *sigla_uf,
    const uint32_t qtd_outros[2][UF_VETOR_POSICOES],
    const int32_t saldo_outros[2][UF_VETOR_POSICOES]
) {
    if (!dir_db || !sigla_uf) return -1;
    char path[300];
    snprintf(path, sizeof(path), "%s/outros_estados_%s.dat", dir_db, sigla_uf);
    FILE *fp = fopen(path, "w");
    if (!fp) return -1;

    fprintf(fp, "id_uf;sigla;estado;qtd_consultas_de_fora;saldo_consultas;qtd_vacinas_de_fora;saldo_vacinas\n");
    for (uint8_t uf = 1; uf <= UF_TOTAL_ESTADOS; ++uf) {
        fprintf(fp, "%u;%s;%s;%u;%d;%u;%d\n",
                (unsigned int)uf,
                uf_sigla(uf),
                uf_nome(uf),
                qtd_outros[0][uf],
                saldo_outros[0][uf],
                qtd_outros[1][uf],
                saldo_outros[1][uf]);
    }
    fclose(fp);
    return 0;
}
