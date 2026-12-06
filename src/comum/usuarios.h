#ifndef USUARIOS_H
#define USUARIOS_H

#include <stddef.h>
#include <stdint.h>

#include "chave_usuario.h"

#define USUARIOS_ARQ_PADRAO "config/usuarios_cadastrados.dat"
#define MAX_USUARIOS_CAD    128
#define MAX_NOME_USUARIO    64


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

int usuarios_carregar(const char *caminho, CadastroUsuarios *cad);

const UsuarioCadastrado *usuarios_buscar_por_entrada(
    const CadastroUsuarios *cad,
    const char *entrada
);

void usuarios_imprimir_tabela(const CadastroUsuarios *cad);

#endif /* USUARIOS_H */
