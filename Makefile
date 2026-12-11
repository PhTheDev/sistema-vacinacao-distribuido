# ==============================================================================
# Makefile - Sistema Distribuido de Saude (Acre + Roraima | CRC32)
# Municipios <-> Estado via ONC RPC (libtirpc) | Estado <-> Federacao via Socket TCP
# ==============================================================================

CC           := gcc
RPCGEN       := rpcgen

TIRPC_CFLAGS := $(shell pkg-config --cflags libtirpc 2>/dev/null || echo -I/usr/include/tirpc)
TIRPC_LIBS   := $(shell pkg-config --libs libtirpc 2>/dev/null || echo -ltirpc)

CFLAGS_BASE  := -std=c11 -O2 -D_DEFAULT_SOURCE -Isrc -Isrc/comum -Isrc/rpc
CFLAGS_STRICT:= $(CFLAGS_BASE) -Wall -Wextra -Wshadow
CFLAGS_RPC   := $(CFLAGS_BASE) $(TIRPC_CFLAGS) -Wall -Wextra
CFLAGS_GEN   := $(CFLAGS_BASE) $(TIRPC_CFLAGS) -Wno-unused-variable -Wno-unused-parameter

BUILD_DIR    := build
BIN_DIR      := bin
RPC_DIR      := src/rpc

COMUM_SRCS   := src/comum/chave_usuario.c \
                src/comum/crc32.c \
                src/comum/estados_uf.c \
                src/comum/validacao.c \
                src/comum/usuarios.c \
                src/comum/config.c

COMUM_OBJS   := $(patsubst src/comum/%.c,$(BUILD_DIR)/comum_%.o,$(COMUM_SRCS))
FILA_OBJ     := $(BUILD_DIR)/comum_fila_municipio.o
ESTDB_OBJ    := $(BUILD_DIR)/comum_estado_db.o
FED_TCP_OBJ  := $(BUILD_DIR)/comum_federacao_protocolo.o

# Arquivos gerados pelo rpcgen para Municipio <-> Estado (vacina.x)
VAC_HDR      := $(RPC_DIR)/vacina.h
VAC_XDR_C    := $(RPC_DIR)/vacina_xdr.c
VAC_CLNT_C   := $(RPC_DIR)/vacina_clnt.c
VAC_STAMP    := $(BUILD_DIR)/.rpc_vacina.stamp

VAC_XDR_OBJ  := $(BUILD_DIR)/rpc_vacina_xdr.o
VAC_CLNT_OBJ := $(BUILD_DIR)/rpc_vacina_clnt.o

BIN_ESTADO   := $(BIN_DIR)/estado_server
BIN_MUN      := $(BIN_DIR)/municipio_client
BIN_FED_MOCK := $(BIN_DIR)/federacao_mock
BIN_TEST     := $(BIN_DIR)/test_unitarios

.PHONY: all test simular clean clean-data help

all: $(BIN_ESTADO) $(BIN_MUN) $(BIN_FED_MOCK) $(BIN_TEST)
	@echo ""
	@echo "[OK] Compilacao concluida! Binarios gerados em ./$(BIN_DIR)/"

$(BUILD_DIR) $(BIN_DIR):
	@mkdir -p $@

$(VAC_HDR) $(VAC_XDR_C) $(VAC_CLNT_C): $(VAC_STAMP)
	@test -f $@ || rm -f $(VAC_STAMP)

$(VAC_STAMP): $(RPC_DIR)/vacina.x | $(BUILD_DIR)
	@echo "[RPCGEN] Gerando vacina.h, vacina_xdr.c e vacina_clnt.c..."
	@rm -f $(VAC_HDR) $(VAC_XDR_C) $(VAC_CLNT_C)
	cd $(RPC_DIR) && $(RPCGEN) -C -h vacina.x -o vacina.h
	cd $(RPC_DIR) && $(RPCGEN) -C -c vacina.x -o vacina_xdr.c
	cd $(RPC_DIR) && $(RPCGEN) -C -l vacina.x -o vacina_clnt.c
	@touch $(VAC_STAMP)

$(BUILD_DIR)/comum_%.o: src/comum/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) -c $< -o $@

$(VAC_XDR_OBJ): $(VAC_XDR_C) $(VAC_HDR) | $(BUILD_DIR)
	$(CC) $(CFLAGS_GEN) -c $(VAC_XDR_C) -o $@

$(VAC_CLNT_OBJ): $(VAC_CLNT_C) $(VAC_HDR) | $(BUILD_DIR)
	$(CC) $(CFLAGS_GEN) -c $(VAC_CLNT_C) -o $@

# Servidor do Estado (Servidor RPC + Cliente Socket TCP porta 80 + Arquivos)
$(BUILD_DIR)/estado_server.o: src/estado/estado_server.c $(VAC_HDR) | $(BUILD_DIR)
	$(CC) $(CFLAGS_RPC) -c src/estado/estado_server.c -o $@

$(BIN_ESTADO): $(BUILD_DIR)/estado_server.o $(COMUM_OBJS) $(ESTDB_OBJ) $(FED_TCP_OBJ) $(VAC_XDR_OBJ) | $(BIN_DIR)
	$(CC) $(CFLAGS_RPC) $^ -o $@ $(TIRPC_LIBS)

# Cliente do Municipio (Vetor em memoria + arquivo com nome da cidade + Cliente RPC)
$(BUILD_DIR)/municipio_client.o: src/municipio/municipio_client.c $(VAC_HDR) | $(BUILD_DIR)
	$(CC) $(CFLAGS_RPC) -c src/municipio/municipio_client.c -o $@

$(BIN_MUN): $(BUILD_DIR)/municipio_client.o $(COMUM_OBJS) $(FILA_OBJ) $(VAC_XDR_OBJ) $(VAC_CLNT_OBJ) | $(BIN_DIR)
	$(CC) $(CFLAGS_RPC) $^ -o $@ $(TIRPC_LIBS)

# Servidor Mock Socket TCP da Federacao (simula PC do Prof. Claudio)
$(BUILD_DIR)/federacao_mock.o: src/federacao_mock/federacao_mock.c | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) -c src/federacao_mock/federacao_mock.c -o $@

$(BIN_FED_MOCK): $(BUILD_DIR)/federacao_mock.o $(COMUM_OBJS) $(FED_TCP_OBJ) | $(BIN_DIR)
	$(CC) $(CFLAGS_STRICT) $^ -o $@

# Testes unitarios
$(BUILD_DIR)/test_unitarios.o: tests/test_unitarios.c | $(BUILD_DIR)
	$(CC) $(CFLAGS_STRICT) -c tests/test_unitarios.c -o $@

$(BIN_TEST): $(BUILD_DIR)/test_unitarios.o $(COMUM_OBJS) $(FILA_OBJ) $(ESTDB_OBJ) $(FED_TCP_OBJ) | $(BIN_DIR)
	$(CC) $(CFLAGS_STRICT) $^ -o $@

test: $(BIN_TEST)
	@./$(BIN_TEST)

simular: all
	@chmod +x scripts/simular_sistema.sh
	@./scripts/simular_sistema.sh

clean:
	rm -rf $(BUILD_DIR) $(BIN_DIR) logs $(VAC_HDR) $(VAC_XDR_C) $(VAC_CLNT_C)

clean-data:
	rm -rf data

help:
	@echo "Alvos disponiveis:"
	@echo "  make            - Compila estado_server, municipio_client, federacao_mock e testes"
	@echo "  make test       - Executa os testes unitarios (chave 82 bits, CRC32, struct [2][32], usuarios, arquivos)"
	@echo "  make simular    - Simula 2 Estados (Acre + Roraima) + Federacao Socket TCP + todos cenarios"
	@echo "  make clean      - Remove binarios, objetos, logs e arquivos gerados pelo rpcgen"
	@echo "  make clean-data - Limpa os arquivos de persistencia em data/"
