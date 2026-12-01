#include "usuarios.h"
#include "estados_uf.h"
#include "validacao.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static char *trim_u(char *s) {
    while (*s && isspace((unsigned char)*s)) ++s;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

int usuarios_carregar(const char *caminho, CadastroUsuarios *cad) {
    if (!cad) return -1;
    memset(cad, 0, sizeof(*cad));

    const char *arq = (caminho && caminho[0] != '\0') ? caminho : USUARIOS_ARQ_PADRAO;
    FILE *fp = fopen(arq, "r");
    if (!fp) {
        fprintf(stderr, "[USUARIOS] Aviso: arquivo '%s' nao encontrado.\n", arq);
        return -1;
    }

    char linha[256];
    while (fgets(linha, sizeof(linha), fp)) {
        char *hash = strchr(linha, '#');
        if (hash) *hash = '\0';
        char *limpa = trim_u(linha);
        if (*limpa == '\0') continue;
        if (cad->qtd >= MAX_USUARIOS_CAD) break;

        /* Formato: usuario_id;uf;municipio;cidade_nome;nome_pessoa */
        char *campos[5];
        char *p = limpa;
        int ok = 1;
        for (int i = 0; i < 5; ++i) {
            campos[i] = p;
            if (i < 4) {
                char *sep = strchr(p, ';');
                if (!sep) { ok = 0; break; }
                *sep = '\0';
                p = sep + 1;
            }
        }
        if (!ok) continue;

        uint64_t uid = 0;
        uint32_t uf = 0, mun = 0;
        if (parse_uint64_estrito(trim_u(campos[0]), &uid) != 0 || !validar_usuario_id(uid) ||
            parse_uint32_estrito(trim_u(campos[1]), &uf) != 0 || !validar_codigo_estado(uf) ||
            parse_uint32_estrito(trim_u(campos[2]), &mun) != 0 || !validar_codigo_municipio(mun)) {
            continue;
        }

        UsuarioCadastrado *u = &cad->itens[cad->qtd];
        memset(u, 0, sizeof(*u));
        u->dados.usuario_id = uid;
        u->dados.codigo_estado = (uint8_t)uf;
        u->dados.codigo_municipio = (uint16_t)mun;

        if (chave_empacotar(&u->dados, &u->chave) != 0) continue;
        if (chave_para_hex(&u->chave, u->chave_hex, sizeof(u->chave_hex)) != 0) continue;

        snprintf(u->cidade_origem, sizeof(u->cidade_origem), "%s", trim_u(campos[3]));
        snprintf(u->nome, sizeof(u->nome), "%s", trim_u(campos[4]));
        cad->qtd++;
    }

    fclose(fp);
    return 0;
}

const UsuarioCadastrado *usuarios_buscar_por_entrada(
    const CadastroUsuarios *cad,
    const char *entrada
) {
    if (!cad || !entrada || entrada[0] == '\0') return NULL;

    /* 1. Tenta casar pela chave empacotada de 82 bits (22 hex chars, case-insensitive) */
    ChaveUsuarioEmpacotada emp;
    if (chave_de_hex(entrada, &emp) == 0) {
        for (size_t i = 0; i < cad->qtd; ++i) {
            if (memcmp(cad->itens[i].chave.bytes, emp.bytes, CHAVE_USUARIO_BYTES) == 0) {
                return &cad->itens[i];
            }
        }
        return NULL;
    }

    /* 2. Tambem aceita o usuario_id numerico (busca no cadastro e retorna a chave empacotada completa) */
    uint64_t uid = 0;
    if (parse_uint64_estrito(entrada, &uid) == 0) {
        for (size_t i = 0; i < cad->qtd; ++i) {
            if (cad->itens[i].dados.usuario_id == uid) {
                return &cad->itens[i];
            }
        }
    }

    return NULL;
}

void usuarios_imprimir_tabela(const CadastroUsuarios *cad) {
    if (!cad) return;
    printf("\n======================== USUARIOS CADASTRADOS (%zu) ========================\n", cad->qtd);
    printf("%-24s %-8s %-4s %-5s %-18s %s\n",
           "CHAVE_UNICA_82BITS", "UID", "UF", "MUN", "CIDADE_ORIGEM", "NOME");
    for (size_t i = 0; i < cad->qtd; ++i) {
        const UsuarioCadastrado *u = &cad->itens[i];
        printf("%-24s %-8" PRIu64 " %-4s %-5u %-18s %s\n",
               u->chave_hex,
               u->dados.usuario_id,
               uf_sigla(u->dados.codigo_estado),
               (unsigned int)u->dados.codigo_municipio,
               u->cidade_origem,
               u->nome);
    }
    printf("==========================================================================\n");
}
