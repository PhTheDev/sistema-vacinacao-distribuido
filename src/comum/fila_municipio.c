#include "fila_municipio.h"
#include "estados_uf.h"
#include "validacao.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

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

const char *mun_evento_tipo_str(TipoEventoMunicipio tipo) {
    switch (tipo) {
    case EV_MUN_VACINACAO:            return "VACINACAO";
    case EV_MUN_CONSULTA_MEDICA:      return "CONSULTA_MEDICA";
    case EV_MUN_ESGOTAMENTO_VACINA:   return "ESGOTAMENTO_VACINA";
    case EV_MUN_ESGOTAMENTO_CONSULTA: return "ESGOTAMENTO_CONSULTA";
    default:                          return "DESCONHECIDO";
    }
}

static int garantir_capacidade(ArmazenamentoMunicipio *st, size_t nova_qtd) {
    if (nova_qtd <= st->capacidade) return 0;
    size_t nova_cap = (st->capacidade == 0) ? 16u : st->capacidade * 2u;
    while (nova_cap < nova_qtd) nova_cap *= 2u;
    EventoPendenteMunicipio *novo = (EventoPendenteMunicipio *)realloc(
        st->itens, nova_cap * sizeof(EventoPendenteMunicipio)
    );
    if (!novo) return -1;
    st->itens = novo;
    st->capacidade = nova_cap;
    return 0;
}

static int carregar_do_disco(ArmazenamentoMunicipio *st) {
    FILE *fp = fopen(st->caminho_arquivo, "r");
    if (!fp) return 1;

    char linha[512];
    while (fgets(linha, sizeof(linha), fp)) {
        linha[strcspn(linha, "\r\n")] = '\0';
        if (linha[0] == '\0' || linha[0] == '#') continue;

        if (strncmp(linha, "SALDO|", 6) == 0) {
            unsigned int vac = 0, cons = 0, next_id = 1;
            if (sscanf(linha + 6, "%u|%u|%u", &vac, &cons, &next_id) == 3) {
                st->estoque_vacinas = vac;
                st->vagas_consultas = cons;
                st->proximo_id_local = (next_id > 0) ? next_id : 1u;
            }
        } else if (strncmp(linha, "EVENTO|", 7) == 0) {
            /* EVENTO|id|tipo|timestamp|chave_hex|qtd|descricao|crc32_hex */
            char *campos[7];
            char *p = linha + 7;
            int ok = 1;
            for (int i = 0; i < 7; ++i) {
                campos[i] = p;
                if (i < 6) {
                    char *sep = strchr(p, '|');
                    if (!sep) { ok = 0; break; }
                    *sep = '\0';
                    p = sep + 1;
                }
            }
            if (!ok) continue;

            uint32_t id = 0, tipo = 0, qtd = 0;
            uint64_t ts = 0;
            unsigned long crc_val = 0;
            char *end_crc = NULL;
            ChaveUsuarioEmpacotada emp;

            if (parse_uint32_estrito(campos[0], &id) != 0 ||
                parse_uint32_estrito(campos[1], &tipo) != 0 ||
                parse_uint64_estrito(campos[2], &ts) != 0 ||
                chave_de_hex(campos[3], &emp) != 0 ||
                parse_uint32_estrito(campos[4], &qtd) != 0) {
                continue;
            }
            crc_val = strtoul(campos[6], &end_crc, 16);
            if (!end_crc || *end_crc != '\0') continue;

            if (garantir_capacidade(st, st->qtd + 1) != 0) {
                fclose(fp);
                return -1;
            }

            EventoPendenteMunicipio *ev = &st->itens[st->qtd++];
            memset(ev, 0, sizeof(*ev));
            ev->id_local = id;
            ev->tipo = (TipoEventoMunicipio)tipo;
            ev->timestamp = (int64_t)ts;
            ev->chave = emp;
            ev->quantidade = qtd;
            snprintf(ev->descricao, sizeof(ev->descricao), "%s", campos[5]);
            ev->crc32 = (uint32_t)crc_val;
            if (id >= st->proximo_id_local) {
                st->proximo_id_local = id + 1u;
            }
        }
    }

    fclose(fp);
    return 0;
}

int mun_store_init(
    ArmazenamentoMunicipio *st,
    const char *dir_dados,
    const char *sigla_uf,
    uint16_t codigo_municipio,
    const char *nome_cidade,
    uint32_t estoque_vacinas_ini,
    uint32_t vagas_consultas_ini
) {
    if (!st || !nome_cidade || !sigla_uf) return -1;
    memset(st, 0, sizeof(*st));

    char dir_efetivo[192];
    if (dir_dados && dir_dados[0] != '\0') {
        snprintf(dir_efetivo, sizeof(dir_efetivo), "%s", dir_dados);
    } else {
        snprintf(dir_efetivo, sizeof(dir_efetivo), "data/municipios_%s", sigla_uf);
    }

    if (garantir_diretorios(dir_efetivo) != 0) {
        return -1;
    }

    st->codigo_municipio = codigo_municipio;
    snprintf(st->nome_cidade, sizeof(st->nome_cidade), "%s", nome_cidade);
    snprintf(st->sigla_uf, sizeof(st->sigla_uf), "%s", sigla_uf);
    st->estoque_vacinas = estoque_vacinas_ini;
    st->vagas_consultas = vagas_consultas_ini;
    st->proximo_id_local = 1u;

    /* Cada arquivo dos 10+ municipios leva o NOME DA CIDADE como identificacao */
    snprintf(st->caminho_arquivo, sizeof(st->caminho_arquivo),
             "%s/%s_%u.dat", dir_efetivo, nome_cidade, (unsigned int)codigo_municipio);

    int rc = carregar_do_disco(st);
    if (rc < 0) return -1;
    if (rc == 1) return mun_store_salvar(st);
    return 0;
}

int mun_store_salvar(const ArmazenamentoMunicipio *st) {
    if (!st || st->caminho_arquivo[0] == '\0') return -1;

    FILE *fp = fopen(st->caminho_arquivo, "w");
    if (!fp) {
        fprintf(stderr, "[MUN-STORE] Erro ao gravar '%s'\n", st->caminho_arquivo);
        return -1;
    }

    fprintf(fp, "# Persistencia local da cidade %s (%u) - Estado %s\n",
            st->nome_cidade, (unsigned int)st->codigo_municipio, st->sigla_uf);
    fprintf(fp, "CIDADE|%u|%s|%s\n",
            (unsigned int)st->codigo_municipio, st->nome_cidade, st->sigla_uf);
    fprintf(fp, "SALDO|%u|%u|%u\n",
            st->estoque_vacinas, st->vagas_consultas, st->proximo_id_local);

    for (size_t i = 0; i < st->qtd; ++i) {
        const EventoPendenteMunicipio *ev = &st->itens[i];
        char chave_hex[CHAVE_USUARIO_HEX_BUF];
        chave_para_hex(&ev->chave, chave_hex, sizeof(chave_hex));
        fprintf(fp, "EVENTO|%u|%u|%" PRId64 "|%s|%u|%s|%08" PRIx32 "\n",
                ev->id_local,
                (unsigned int)ev->tipo,
                ev->timestamp,
                chave_hex,
                ev->quantidade,
                ev->descricao,
                ev->crc32);
    }

    fclose(fp);
    return 0;
}

int mun_store_adicionar(ArmazenamentoMunicipio *st, const EventoPendenteMunicipio *ev) {
    if (!st || !ev) return -1;
    if (garantir_capacidade(st, st->qtd + 1) != 0) return -1;

    EventoPendenteMunicipio novo = *ev;
    novo.id_local = st->proximo_id_local++;
    if (novo.timestamp == 0) novo.timestamp = (int64_t)time(NULL);

    st->itens[st->qtd++] = novo;
    return mun_store_salvar(st);
}

int mun_store_remover_primeiro(ArmazenamentoMunicipio *st) {
    if (!st || st->qtd == 0) return -1;
    for (size_t i = 0; i + 1 < st->qtd; ++i) {
        st->itens[i] = st->itens[i + 1];
    }
    st->qtd--;
    return mun_store_salvar(st);
}

void mun_store_listar(const ArmazenamentoMunicipio *st) {
    if (!st) return;
    printf("\n--- Fila Local de %s (%u/%s) - %zu evento(s) aguardando disparo ao Estado ---\n",
           st->nome_cidade, (unsigned int)st->codigo_municipio, st->sigla_uf, st->qtd);
    printf("Arquivo: %s | Vacinas locais: %u | Vagas consultas: %u\n",
           st->caminho_arquivo, st->estoque_vacinas, st->vagas_consultas);

    if (st->qtd == 0) {
        printf("  (Nenhum evento pendente de envio ao Estado.)\n");
        return;
    }

    for (size_t i = 0; i < st->qtd; ++i) {
        const EventoPendenteMunicipio *ev = &st->itens[i];
        ChaveUsuarioDados d;
        chave_desempacotar(&ev->chave, &d);
        printf("  #%u | %-20s | UID=%" PRIu64 " (UF=%s/%u, MUN=%u) | QTD=%u | %s | CRC32=%08" PRIx32 "\n",
               ev->id_local,
               mun_evento_tipo_str(ev->tipo),
               d.usuario_id,
               uf_sigla(d.codigo_estado),
               (unsigned int)d.codigo_estado,
               (unsigned int)d.codigo_municipio,
               ev->quantidade,
               ev->descricao,
               ev->crc32);
    }
}

void mun_store_liberar(ArmazenamentoMunicipio *st) {
    if (!st) return;
    free(st->itens);
    st->itens = NULL;
    st->qtd = 0;
    st->capacidade = 0;
}
