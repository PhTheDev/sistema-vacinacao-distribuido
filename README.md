# Sistema Distribuído de Saúde: Vacinação e Consultas Médicas (Acre + Roraima)

Projeto em linguagem **C** para **Linux / WSL2**, com:
- **Municípios ↔ Estado:** **ONC RPC** (`rpcgen` + `libtirpc`)
- **Estado ↔ Federação (PC do Professor Cláudio):** **Socket TCP/IP (`<sys/socket.h>`) na porta 80** enviando a `struct PacoteFederacao` com matriz **`[2][32]`** (linha `0` = Consultas Médicas, linha `1` = Vacinas; posições `1..27` = 27 estados)
- **Integridade:** **CRC32** (IEEE 802.3) em todos os eventos e structs
- **Chave única de 82 bits:** ID do usuário (64 bits) + Estado (5 bits) + Município (13 bits), carregada automaticamente a partir de `config/usuarios_cadastrados.dat`
- **Persistência 100% em arquivos** (sem banco de dados), com cada arquivo dos municípios identificado pelo **nome da cidade** (ex.: `Rio_Branco_101.dat`, `Cruzeiro_do_Sul_102.dat`, ...)

## 1. Arquitetura em 3 Níveis + 2 Estados de Simulação

```text
+-------------------------------------------------------------------+
|  Nível 1: FEDERAÇÃO (PC do Prof. Cláudio ou federacao_mock)       |
|  Socket TCP porta 80 | Recebe struct [2][32] (27 estados) + CRC32 |
+-------------------------------------------------------------------+
              ^                                      ^
              | Socket TCP (porta 80)                | Socket TCP (porta 80)
              v                                      v
+-------------------------------+      +-------------------------------+
|  Estado 1: ACRE (AC, UF=1)    |      |  Estado 2: RORAIMA (RR, UF=23)|
|  estado_server (:9100 RPC)    |      |  estado_server (:9200 RPC)    |
+-------------------------------+      +-------------------------------+
              ^                                      ^
              | ONC RPC (vacina.x)                   | ONC RPC (vacina.x)
              v                                      v
  12 Municípios do Acre (AC)             10 Municípios de Roraima (RR)
  (Rio_Branco_101.dat ...                (Boa_Vista_201.dat ...
   Rodrigues_Alves_112.dat)               Iracema_210.dat)
```

## 2. Regras de Negócio Implementadas

- **Identificação automática pelo ID único:** o operador digita **apenas um ID** (a chave empacotada de 82 bits em hex ou o UID cadastrado em `config/usuarios_cadastrados.dat`) e o sistema identifica automaticamente nome, estado e município de origem.
- **Armazenamento local em vetor + arquivo da cidade (disparo em lote sob demanda):** vacinações e consultas médicas ficam guardadas em `data/municipios_<UF>/<Nome_Cidade>_<cod>.dat` até você acionar o **disparo para o Estado** (opção `4` do menu ou `disparar`).
- **Cenário 1 (mesma cidade):** valida CRC32, dá baixa no estoque/vagas e registra no arquivo do Estado.
- **Cenário 2 (sem estoque/vaga):** bloqueia atendimento, registra esgotamento e o Estado notifica a Federação via Socket TCP.
- **Cenário 3 (outra cidade do mesmo estado):** anota **`-1` na cidade de origem** e repõe **`+1` na cidade onde ocorreu o atendimento** no fechamento do dia.
- **Cenário 4 (outro estado):** anota **`-1` no estado de origem** e soma a contagem no vetor **`[2][32]`** (linha `0` = consultas, linha `1` = vacinas; posições `1..27` = 27 estados) para envio mensal/sob demanda à Federação via Socket TCP porta 80.

## 3. Dependências no Linux / WSL2 (Ubuntu)

```bash
sudo apt update
sudo apt install -y build-essential pkg-config rpcsvc-proto libtirpc-dev rpcbind
```

## 4. Compilar, Testar e Simular (2 Estados: Acre + Roraima)

```bash
make clean && make
make test
make simular
```

> `make simular` testa localmente na porta `8080` (para rodar sem `sudo`), subindo **Federação + Estado Acre (12 cidades) + Estado Roraima (10 cidades)** e testando os 4 cenários bilaterais (`RR -> AC` e `AC -> RR`), CRC32 adulterado e fechamento mensal!

## 5. Como Conectar no PC do Professor Cláudio (Porta 80 TCP)

1. Edite `config/federacao.conf` (já vem configurado para **Acre** e **`federacao_porta = 80`**):
   ```ini
   federacao_ip = <IP_DO_PC_DO_PROF_CLAUDIO>
   federacao_porta = 80
   ```
2. Caso o professor divulgue o arquivo `.h` oficial da `struct` recebida na porta 80 ou outra numeração dos 27 estados:
   - Ajuste a struct em **`src/comum/federacao_protocolo.h`** (e `federacao_protocolo.c`);
   - Ajuste os códigos dos 27 estados em **`src/comum/estados_uf.c`**.

## 6. Execução Manual (Menu Interativo)

- **Aba 1 (Somente teste local — Federação na porta 80 exige `sudo`, ou use `-p 8080`):**
  ```bash
  sudo ./bin/federacao_mock -c config/federacao.conf
  ```
- **Aba 2 (Estado Acre):**
  ```bash
  ./bin/estado_server -c config/federacao.conf
  ```
- **Aba 3 (Opcional — 2º Estado Roraima):**
  ```bash
  ./bin/estado_server -c config/estado_rr.conf
  ```
- **Aba 4 (Município do Acre — ex.: Rio Branco):**
  ```bash
  ./bin/municipio_client -c config/federacao.conf -m 101
  ```
  *(Use a **opção `8`** no menu para listar os IDs únicos já cadastrados do Acre, Roraima, Goiás, Amazonas e São Paulo!)*
