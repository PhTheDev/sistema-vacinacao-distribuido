#ifndef USUARIOS_H
#define USUARIOS_H

#include <stddef.h>
#include <stdint.h>

#include "chave_usuario.h"

#define USUARIOS_ARQ_PADRAO "config/usuarios_cadastrados.dat"
#define MAX_USUARIOS_CAD    128
#define MAX_NOME_USUARIO    64

/*
 * Cadastro previo de cidadaos: cada usuario ja possui sua chave unica
 * empacotada de 82 bits (64b usuario_id + 5b estado + 13b municipio).
 * Ao digitar apenas esse ID unico no posto/hospital, o sistema identifica
 * automaticamente usuario, estado e municipio de origem.
 */

typedef struct {
    ChaveUsuarioEmpacotada chave;
    ChaveUsuarioDados      dados;
    char                   chave_hex[CHAVE_USUARIO_HEX_BUF];
    char                   nome[MAX_NOME_USUARIO];
    char                   cidade_origem[MAX_NOME_USUARIO];
} UsuarioCadastrado;

typedef struct {
    UsuarioCadastrado itens[MAX_USUARIOS_CAD];
    size_t            qtd;
} CadastroUsuarios;

/* Carrega arquivo de usuarios cadastrados. Retorna 0 em sucesso, -1 em erro. */
int usuarios_carregar(const char *caminho, CadastroUsuarios *cad);

/* Busca usuario pela chave empacotada (22 chars hex) OU pelo usuario_id decimal. */
const UsuarioCadastrado *usuarios_buscar_por_entrada(
    const CadastroUsuarios *cad,
    const char *entrada
);

/* Exibe tabela de usuarios cadastrados com seus IDs unicos empacotados. */
void usuarios_imprimir_tabela(const CadastroUsuarios *cad);

#endif /* USUARIOS_H */
