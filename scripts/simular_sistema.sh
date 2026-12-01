#!/usr/bin/env bash
set -euo pipefail

LOG_DIR="logs"
TMP_CFG_DIR="build/sim_cfg"
mkdir -p "$LOG_DIR" "$TMP_CFG_DIR"
rm -rf data

# Para simular localmente sem precisar de sudo (porta 80 exige root no Linux),
# criamos copias temporarias apontando a Federacao para porta 8080 TCP.
# O config/federacao.conf original permanece na porta 80 TCP para o PC do Prof. Claudio.
CFG_AC="$TMP_CFG_DIR/sim_ac.conf"
CFG_RR="$TMP_CFG_DIR/sim_rr.conf"
sed 's/^federacao_porta = 80/federacao_porta = 8080/' config/federacao.conf > "$CFG_AC"
sed 's/^federacao_porta = 80/federacao_porta = 8080/' config/estado_rr.conf  > "$CFG_RR"

FED_LOG="$LOG_DIR/federacao_tcp.log"
AC_LOG="$LOG_DIR/estado_AC.log"
RR_LOG="$LOG_DIR/estado_RR.log"

FED_PID=""
AC_PID=""
RR_PID=""

cleanup() {
    echo ""
    echo "[SIMULADOR] Encerrando servidores de teste..."
    for pid in "$AC_PID" "$RR_PID" "$FED_PID"; do
        if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then
            kill -INT "$pid" 2>/dev/null || true
            wait "$pid" 2>/dev/null || true
        fi
    done
}
trap cleanup EXIT

esperar_estado() {
    local cfg="$1"
    local mun="$2"
    local log="$3"
    for _ in $(seq 1 30); do
        if ./bin/municipio_client -c "$cfg" -m "$mun" saldo >/dev/null 2>&1; then
            return 0
        fi
        sleep 0.2
    done
    echo "[ERRO] Estado ($cfg) nao respondeu. Veja $log"
    cat "$log" || true
    exit 1
}

executar_e_checar() {
    local esperado="$1"
    local descricao="$2"
    shift 2

    set +e
    "$@"
    local rc=$?
    set -e

    if [[ "$rc" -ne "$esperado" ]]; then
        echo "[FALHOU] $descricao (codigo obtido=$rc, esperado=$esperado)"
        exit 1
    fi
    echo "[OK] $descricao (status=$rc)"
}

echo "================================================================================"
echo " Simulacao Completa com 2 ESTADOS (ACRE + RORAIMA) e FEDERACAO (Socket TCP)"
echo " CRC32 | Chave 82b Automatica | Arquivos por Cidade | Matriz [2][32] / 27 UFs"
echo "================================================================================"

echo "[1/8] Subindo servidor Mock Socket TCP da Federacao (porta 8080 local; prod=80)..."
./bin/federacao_mock -c "$CFG_AC" >"$FED_LOG" 2>&1 &
FED_PID=$!
sleep 0.4

echo "[2/8] Subindo 2 servidores RPC de Estado: ACRE (UF=1, :9100) e RORAIMA (UF=23, :9200)..."
./bin/estado_server -c "$CFG_AC" --reset-db >"$AC_LOG" 2>&1 &
AC_PID=$!
./bin/estado_server -c "$CFG_RR" --reset-db >"$RR_LOG" 2>&1 &
RR_PID=$!
esperar_estado "$CFG_AC" 101 "$AC_LOG"
esperar_estado "$CFG_RR" 201 "$RR_LOG"

echo ""
echo "[3/8] CENARIO 1 (ACRE): 8 cidades (101..108) registram vacinas e consultas por ID unico..."
executar_e_checar 0 "Rio_Branco (101) - vacina moradora 1001"           ./bin/municipio_client -c "$CFG_AC" -m 101 vacinar  1001 2 COVID-19
executar_e_checar 0 "Rio_Branco (101) - consulta morador 1002"          ./bin/municipio_client -c "$CFG_AC" -m 101 consulta 1002 1 Febre_Alta
executar_e_checar 0 "Cruzeiro_do_Sul (102) - vacina moradora 1003"      ./bin/municipio_client -c "$CFG_AC" -m 102 vacinar  1003 1 Febre_Amarela
executar_e_checar 0 "Sena_Madureira (103) - consulta morador 1004"      ./bin/municipio_client -c "$CFG_AC" -m 103 consulta 1004 1 Dor_no_Peito
executar_e_checar 0 "Tarauaca (104) - vacina moradora 1005"             ./bin/municipio_client -c "$CFG_AC" -m 104 vacinar  1005 1 Influenza
executar_e_checar 0 "Feijo (105) - consulta morador 1006"               ./bin/municipio_client -c "$CFG_AC" -m 105 consulta 1006 1 Tosse_Forte
executar_e_checar 0 "Brasileia (106) - vacina moradora 1007"            ./bin/municipio_client -c "$CFG_AC" -m 106 vacinar  1007 1 Dengue
executar_e_checar 0 "Senador_Guiomard (107) - consulta morador 1008"    ./bin/municipio_client -c "$CFG_AC" -m 107 consulta 1008 1 Enxaqueca
executar_e_checar 0 "Placido_de_Castro (108) - vacina moradora 1009"    ./bin/municipio_client -c "$CFG_AC" -m 108 vacinar  1009 1 COVID-19

echo ""
echo "[4/8] DISPARO EM LOTE das 8 cidades do Acre para o servidor do Estado AC..."
for cod in 101 102 103 104 105 106 107 108; do
    executar_e_checar 0 "Acre cidade $cod dispara lote via RPC" ./bin/municipio_client -c "$CFG_AC" -m "$cod" disparar
done

echo ""
echo "[5/8] CENARIO 2 (Sem estoque): Epitaciolandia (111) e Mancio_Lima (110)..."
executar_e_checar 3 "Epitaciolandia (111, vac=0) - bloqueio vacina"     ./bin/municipio_client -c "$CFG_AC" -m 111 vacinar  1013 1 COVID-19
executar_e_checar 3 "Epitaciolandia dispara -> Estado notifica Fed TCP" ./bin/municipio_client -c "$CFG_AC" -m 111 disparar
executar_e_checar 3 "Epitaciolandia (111, cons=0) - bloqueio consulta"  ./bin/municipio_client -c "$CFG_AC" -m 111 consulta 1014 1 Falta_de_Ar
executar_e_checar 3 "Epitaciolandia dispara esgotamento de consulta"    ./bin/municipio_client -c "$CFG_AC" -m 111 disparar
executar_e_checar 0 "Mancio_Lima (110, vac=1) - aplica ultima dose"     ./bin/municipio_client -c "$CFG_AC" -m 110 vacinar  1011 1 COVID-19
executar_e_checar 3 "Mancio_Lima (agora 0) - bloqueia 2a tentativa"     ./bin/municipio_client -c "$CFG_AC" -m 110 vacinar  1012 1 COVID-19
executar_e_checar 0 "Mancio_Lima dispara lote (1 vacina + 1 bloqueio)"  ./bin/municipio_client -c "$CFG_AC" -m 110 disparar

echo ""
echo "[6/8] CENARIO 3 (Outra cidade do MESMO estado AC): anota -1 na cidade de origem..."
executar_e_checar 0 "Xapuri (109) vacina moradora de Cruzeiro_do_Sul (1003)" ./bin/municipio_client -c "$CFG_AC" -m 109 vacinar  1003 1 COVID-19
executar_e_checar 1 "Xapuri dispara -> -1 Cruzeiro_do_Sul / +1 Xapuri"       ./bin/municipio_client -c "$CFG_AC" -m 109 disparar
executar_e_checar 0 "Xapuri (109) consulta morador de Sena_Madureira (1004)" ./bin/municipio_client -c "$CFG_AC" -m 109 consulta 1004 1 Dor_Abdominal
executar_e_checar 1 "Xapuri dispara -> -1 Sena_Madureira / +1 Xapuri"        ./bin/municipio_client -c "$CFG_AC" -m 109 disparar

echo ""
echo "[7/8] CENARIO 4 BILATERAL (2 ESTADOS: ACRE <-> RORAIMA + SP/GO)..."
# Moradores de Roraima (2001, 2002) e Goias (3002) atendidos no ACRE (Rodrigues_Alves 112 e Rio_Branco 101)
executar_e_checar 0 "AC/Rodrigues_Alves (112) vacina morador de RR (2001)"   ./bin/municipio_client -c "$CFG_AC" -m 112 vacinar  2001 1 COVID-19
executar_e_checar 2 "AC/Rodrigues_Alves dispara -> AC anota -1 em RR (vac)"  ./bin/municipio_client -c "$CFG_AC" -m 112 disparar
executar_e_checar 0 "AC/Rio_Branco (101) consulta moradora de RR (2002)"     ./bin/municipio_client -c "$CFG_AC" -m 101 consulta 2002 1 Pressao_Alta
executar_e_checar 2 "AC/Rio_Branco dispara -> AC anota -1 em RR (cons)"      ./bin/municipio_client -c "$CFG_AC" -m 101 disparar
executar_e_checar 0 "AC/Rio_Branco (101) vacina moradora de GO (3002)"       ./bin/municipio_client -c "$CFG_AC" -m 101 vacinar  3002 1 Febre_Amarela
executar_e_checar 2 "AC/Rio_Branco dispara -> AC anota -1 em GO (vac)"       ./bin/municipio_client -c "$CFG_AC" -m 101 disparar

# Agora no 2o ESTADO (RORAIMA): morador do ACRE (1001, 1002) atendido em Boa_Vista (201)
executar_e_checar 0 "RR/Boa_Vista (201) vacina moradora do ACRE (1001)"      ./bin/municipio_client -c "$CFG_RR" -m 201 vacinar  1001 1 COVID-19
executar_e_checar 2 "RR/Boa_Vista dispara -> RR anota -1 em AC (vac)"        ./bin/municipio_client -c "$CFG_RR" -m 201 disparar
executar_e_checar 0 "RR/Boa_Vista (201) consulta morador do ACRE (1002)"     ./bin/municipio_client -c "$CFG_RR" -m 201 consulta 1002 1 Febre_Alta
executar_e_checar 2 "RR/Boa_Vista dispara -> RR anota -1 em AC (cons)"       ./bin/municipio_client -c "$CFG_RR" -m 201 disparar

echo ""
echo "[8/8] Seguranca CRC32 + Fechamento Mensal dos 2 Estados (AC e RR) -> Federacao TCP..."
executar_e_checar 0 "AC/Rio_Branco enfileira evento com CRC32 adulterado"    ./bin/municipio_client -c "$CFG_AC" -m 101 vacinar  1001 1 COVID-19 --crc-invalido
executar_e_checar 4 "Estado AC rejeita CRC32 invalido (status=4)"            ./bin/municipio_client -c "$CFG_AC" -m 101 disparar

executar_e_checar 0 "Estado ACRE envia struct [2][32] para Federacao TCP"    ./bin/municipio_client -c "$CFG_AC" -m 101 enviar-federacao
executar_e_checar 0 "Estado RORAIMA envia struct [2][32] para Federacao TCP" ./bin/municipio_client -c "$CFG_RR" -m 201 enviar-federacao

echo ""
echo "--- Verificando arquivos por cidade, estados e consolidacao da Federacao ---"
test -f data/municipios_AC/Rio_Branco_101.dat      || { echo "[FALHOU] Faltou Rio_Branco_101.dat"; exit 1; }
test -f data/municipios_AC/Cruzeiro_do_Sul_102.dat || { echo "[FALHOU] Faltou Cruzeiro_do_Sul_102.dat"; exit 1; }
test -f data/municipios_AC/Epitaciolandia_111.dat  || { echo "[FALHOU] Faltou Epitaciolandia_111.dat"; exit 1; }
test -f data/municipios_RR/Boa_Vista_201.dat       || { echo "[FALHOU] Faltou Boa_Vista_201.dat"; exit 1; }
test -s data/estado_AC/outros_estados_AC.dat       || { echo "[FALHOU] Faltou outros_estados_AC.dat"; exit 1; }
test -s data/estado_RR/outros_estados_RR.dat       || { echo "[FALHOU] Faltou outros_estados_RR.dat"; exit 1; }
test -s data/federacao/balanco_nacional.dat        || { echo "[FALHOU] Faltou balanco_nacional.dat"; exit 1; }

grep -q "Remetente: UF=1 (AC)"  "$FED_LOG" || { echo "[FALHOU] Federacao nao recebeu pacote do AC"; exit 1; }
grep -q "Remetente: UF=23 (RR)" "$FED_LOG" || { echo "[FALHOU] Federacao nao recebeu pacote de RR"; exit 1; }

echo "[OK] Todos os arquivos por nome de cidade e o balanco nacional da Federacao foram validados!"
echo ""
echo "Arquivos gerados para conferencia:"
echo "  - Cidades do Acre  : data/municipios_AC/<Nome_Cidade>_<cod>.dat (12 cidades)"
echo "  - Cidades Roraima  : data/municipios_RR/Boa_Vista_201.dat"
echo "  - Estado Acre      : data/estado_AC/{municipios_AC,ocorrencias_AC,outros_estados_AC}.dat"
echo "  - Estado Roraima   : data/estado_RR/{municipios_RR,ocorrencias_RR,outros_estados_RR}.dat"
echo "  - Federacao (TCP)  : data/federacao/balanco_nacional.dat"
echo "================================================================================"
echo " SIMULACAO CONCLUIDA COM SUCESSO (2 Estados: AC + RR + Federacao Socket TCP)!"
echo "================================================================================"
