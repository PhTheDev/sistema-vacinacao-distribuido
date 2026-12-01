#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "chave_usuario.h"
#include "config.h"
#include "crc32.h"
#include "estado_db.h"
#include "estados_uf.h"
#include "federacao_protocolo.h"
#include "fila_municipio.h"
#include "usuarios.h"
#include "validacao.h"

static int g_passou = 0;

#define VERIFICAR(cond, desc)                                                    \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "[FALHOU] %s (linha %d)\n", (desc), __LINE__);       \
            return 1;                                                            \
        }                                                                        \
        g_passou++;                                                              \
    } while (0)

static int testar_chave_82_bits(void) {
    printf("--- Testando chave unica de 82 bits (64b ID + 5b Estado + 13b Municipio) ---\n");

    const ChaveUsuarioDados casos[] = {
        { 1001ULL,                 UF_AC, 101u  },
        { 2001ULL,                 UF_RR, 201u  },
        { 0x0123456789ABCDEFULL,   25u,   5570u },
        { UINT64_MAX,              27u,   8191u }
    };

    for (size_t i = 0; i < sizeof(casos) / sizeof(casos[0]); ++i) {
        ChaveUsuarioEmpacotada emp, de_hex;
        ChaveUsuarioDados out;
        char hex[CHAVE_USUARIO_HEX_BUF];
        char legivel[160];

        VERIFICAR(chave_empacotar(&casos[i], &emp) == 0, "chave_empacotar valido");
        VERIFICAR((emp.bytes[10] & 0x3Fu) == 0u, "6 bits de padding zerados");
        VERIFICAR(chave_desempacotar(&emp, &out) == 0, "chave_desempacotar valido");
        VERIFICAR(out.usuario_id == casos[i].usuario_id, "usuario_id 64b preservado");
        VERIFICAR(out.codigo_estado == casos[i].codigo_estado, "estado 5b preservado");
        VERIFICAR(out.codigo_municipio == casos[i].codigo_municipio, "municipio 13b preservado");
        VERIFICAR(chave_para_hex(&emp, hex, sizeof(hex)) == 0, "chave_para_hex");
        VERIFICAR(chave_de_hex(hex, &de_hex) == 0, "chave_de_hex");
        VERIFICAR(memcmp(emp.bytes, de_hex.bytes, CHAVE_USUARIO_BYTES) == 0, "round-trip hex identico");
        VERIFICAR(chave_formatar_legivel(&emp, legivel, sizeof(legivel)) == 0, "chave_formatar_legivel");
    }

    ChaveUsuarioDados inv_uf = { 42ULL, 32u, 100u };
    ChaveUsuarioEmpacotada emp;
    VERIFICAR(chave_empacotar(&inv_uf, &emp) != 0, "rejeita estado > 31");
    return 0;
}

static int testar_crc32_e_pacote_federacao(void) {
    printf("--- Testando CRC32 (IEEE 802.3) e struct PacoteFederacao [2][32] ---\n");

    /* Vetor padrao oficial IEEE 802.3: CRC32("123456789") == 0xCBF43926 */
    uint32_t check = crc32_calcular((const uint8_t *)"123456789", 9);
    VERIFICAR(check == 0xCBF43926u, "CRC32 vetor oficial '123456789' == 0xCBF43926");

    ChaveUsuarioDados du = { 1001ULL, UF_AC, 101u };
    ChaveUsuarioEmpacotada emp;
    chave_empacotar(&du, &emp);

    uint32_t crc = 0;
    VERIFICAR(crc32_calcular_evento(&emp, UF_AC, 101u, 1u, "COVID-19", "VACINACAO", &crc) == 0,
              "crc32_calcular_evento");
    VERIFICAR(crc32_validar_evento(&emp, UF_AC, 101u, 1u, "COVID-19", "VACINACAO", crc) == 1,
              "crc32_validar_evento valido");
    VERIFICAR(crc32_validar_evento(&emp, UF_AC, 102u, 1u, "COVID-19", "VACINACAO", crc) == 0,
              "crc32 detecta municipio alterado");
    VERIFICAR(crc32_validar_evento(&emp, UF_AC, 101u, 1u, "COVID-19", "CONSULTA_MEDICA", crc) == 0,
              "crc32 diferencia vacinacao de consulta medica");
    VERIFICAR(crc32_validar_evento(&emp, UF_AC, 101u, 1u, "COVID-19", "VACINACAO", crc ^ 1u) == 0,
              "crc32 detecta bit adulterado");

    /* Testa assinatura CRC32 da struct PacoteFederacao (matriz [2][32] / 27 estados) */
    PacoteFederacao pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.tipo_pacote = FED_TIPO_BALANCO_MENSAL;
    pkt.estado_remetente = UF_AC;
    pkt.qtd_usuarios_outros_estados[FED_IDX_CONSULTAS][UF_RR] = 2u;
    pkt.saldo_compensacao_estados[FED_IDX_CONSULTAS][UF_RR] = -2;
    pkt.qtd_usuarios_outros_estados[FED_IDX_VACINAS][UF_RR] = 3u;
    pkt.saldo_compensacao_estados[FED_IDX_VACINAS][UF_RR] = -3;
    federacao_pacote_assinar_crc32(&pkt);

    VERIFICAR(federacao_pacote_validar_crc32(&pkt) == 1, "PacoteFederacao CRC32 valido");
    pkt.saldo_compensacao_estados[FED_IDX_VACINAS][UF_RR] = -99;
    VERIFICAR(federacao_pacote_validar_crc32(&pkt) == 0, "PacoteFederacao detecta adulteracao");
    return 0;
}

static int testar_configs_usuarios_e_arquivos(void) {
    printf("--- Testando configs (Acre + Roraima), usuarios cadastrados e arquivos por cidade ---\n");

    SistemaConfig cfg_ac, cfg_rr;
    VERIFICAR(config_carregar("config/federacao.conf", &cfg_ac) == 0, "carrega config Acre");
    VERIFICAR(cfg_ac.estado_codigo == UF_AC && strcmp(cfg_ac.estado_sigla, "AC") == 0, "Estado principal = AC");
    VERIFICAR(cfg_ac.federacao_porta == 80u, "Federacao configurada na porta 80 TCP");
    VERIFICAR(cfg_ac.num_municipios >= 10, "Acre possui >= 10 municipios");

    VERIFICAR(config_carregar("config/estado_rr.conf", &cfg_rr) == 0, "carrega config Roraima (2o Estado)");
    VERIFICAR(cfg_rr.estado_codigo == UF_RR && strcmp(cfg_rr.estado_sigla, "RR") == 0, "2o Estado = RR");
    VERIFICAR(cfg_rr.num_municipios >= 10, "Roraima possui >= 10 municipios");

    CadastroUsuarios cad;
    VERIFICAR(usuarios_carregar("config/usuarios_cadastrados.dat", &cad) == 0, "carrega usuarios_cadastrados.dat");
    VERIFICAR(cad.qtd >= 15, "cadastro possui usuarios do Acre, Roraima e outros estados");

    const UsuarioCadastrado *u_ac = usuarios_buscar_por_entrada(&cad, "1001");
    VERIFICAR(u_ac != NULL && u_ac->dados.codigo_estado == UF_AC && u_ac->dados.codigo_municipio == 101u,
              "identifica usuario 1001 automaticamente (Rio_Branco/AC)");

    const UsuarioCadastrado *u_rr = usuarios_buscar_por_entrada(&cad, "2001");
    VERIFICAR(u_rr != NULL && u_rr->dados.codigo_estado == UF_RR && u_rr->dados.codigo_municipio == 201u,
              "identifica usuario 2001 automaticamente (Boa_Vista/RR)");

    const UsuarioCadastrado *u_hex = usuarios_buscar_por_entrada(&cad, u_rr->chave_hex);
    VERIFICAR(u_hex != NULL && u_hex->dados.usuario_id == 2001ULL,
              "identifica usuario pela chave empacotada de 82 bits em hex");

    /* Persistencia local com nome da cidade */
    const char *dir_mun = "data_test/mun_AC";
    const char *dir_est = "data_test/est_AC";
    remove("data_test/mun_AC/Rio_Branco_101.dat");

    ArmazenamentoMunicipio st;
    VERIFICAR(mun_store_init(&st, dir_mun, "AC", 101u, "Rio_Branco", 25u, 20u) == 0, "mun_store_init Rio_Branco");
    VERIFICAR(strstr(st.caminho_arquivo, "Rio_Branco_101.dat") != NULL, "arquivo identificado pelo nome da cidade");

    EventoPendenteMunicipio ev;
    memset(&ev, 0, sizeof(ev));
    ev.tipo = EV_MUN_CONSULTA_MEDICA;
    ev.chave = u_rr->chave;
    ev.quantidade = 1u;
    strcpy(ev.descricao, "Febre_Alta");
    crc32_calcular_evento(&ev.chave, UF_AC, 101u, 1u, ev.descricao, "CONSULTA_MEDICA", &ev.crc32);
    VERIFICAR(mun_store_adicionar(&st, &ev) == 0 && st.qtd == 1u, "persiste evento com CRC32");
    mun_store_liberar(&st);

    ArmazenamentoMunicipio st2;
    VERIFICAR(mun_store_init(&st2, dir_mun, "AC", 101u, "Rio_Branco", 99u, 99u) == 0, "recarrega Rio_Branco_101.dat");
    VERIFICAR(st2.qtd == 1u && st2.itens[0].crc32 == ev.crc32, "CRC32 restaurado do disco");
    mun_store_liberar(&st2);

    VERIFICAR(estado_db_init(dir_est, "AC", 1) == 0, "estado_db_init AC");
    EstadoDbMunicipioRow row = { 101u, "Rio_Branco", 24u, 19u, 1u, 1u, 0u, 1, -1 };
    VERIFICAR(estado_db_salvar_municipios(dir_est, "AC", &row, 1) == 0, "estado_db_salvar_municipios");
    EstadoDbMunicipioRow row2 = { 101u, "Rio_Branco", 0u, 0u, 0u, 0u, 0u, 0, 0 };
    VERIFICAR(estado_db_carregar_municipios(dir_est, "AC", &row2, 1) == 0, "estado_db_carregar_municipios");
    VERIFICAR(row2.ajuste_intermunicipal_vacinas == 1 && row2.ajuste_intermunicipal_consultas == -1,
              "ajustes (-1/+1) restaurados corretamente");

    remove("data_test/mun_AC/Rio_Branco_101.dat");
    remove("data_test/est_AC/municipios_AC.dat");
    remove("data_test/est_AC/ocorrencias_AC.dat");
    remove("data_test/est_AC/outros_estados_AC.dat");
    return 0;
}

int main(void) {
    if (testar_chave_82_bits() != 0) return 1;
    if (testar_crc32_e_pacote_federacao() != 0) return 1;
    if (testar_configs_usuarios_e_arquivos() != 0) return 1;

    printf("\n[SUCESSO] Todos os %d testes unitarios passaram!\n", g_passou);
    return 0;
}
