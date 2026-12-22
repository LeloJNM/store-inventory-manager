![Painel de estoque depois de uma leitura, a lista de inventário e a montagem com a ESP32-CAM](imgs/capa.png)

# Store Inventory Manager

Controle de estoque por QR code. A câmera fotografa o produto, a API lê o código e o painel atualiza em tempo real. Projeto da disciplina de Sistemas Embarcados (UFPB).

**[Ver telas e detalhes](https://lelojnm.github.io/projetos/store-inventory-manager/)** · **[Project page in English](https://lelojnm.github.io/en/projects/store-inventory-manager/)**

## Destaques

- **Painel em tempo real:** cada leitura aparece na hora, via WebSocket, com o produto e o estoque atual.
- **Estoque completo:** cadastro, retiradas, histórico de movimentações e aviso de reposição.
- **API protegida:** os endpoints REST exigem chave, e a chave do painel fica no servidor do Next.js, fora do navegador.

## Como funciona

- **Painel (Next.js):** mostra as leituras em tempo real e permite cadastrar produtos.
- **API (FastAPI + PostgreSQL):** lê o QR code, consulta o produto no banco e transmite o resultado via WebSocket.
- **Firmware (ESP32-CAM, C++):** fotografa o QR code do produto e envia a imagem para a API.

```
┌────────────┐  POST /api/v1/scan   ┌──────────────┐   WebSocket /ws   ┌─────────────┐
│ ESP32-CAM  │ ───────────────────→ │   FastAPI    │ ────────────────→ │  Dashboard  │
│ (firmware) │   imagem JPEG +      │  + pyzbar    │                   │  (Next.js)  │
└────────────┘   X-API-Key          │  + Postgres  │ ←──────────────── └─────────────┘
                                    └──────────────┘  POST /api/products
                                                      (rota do Next.js adiciona a chave)
```

## 📁 Estrutura

| Pasta | Conteúdo |
|---|---|
| `backend/` | API FastAPI: produtos, leitura de QR Code, WebSocket e migrations (Alembic) |
| `frontend/` | Dashboard Next.js |
| `firmware/espcam_qr_scanner/` | Firmware da ESP32-CAM — detalhes de hardware e gravação no [README do firmware](firmware/espcam_qr_scanner/README.md) |

## 🔑 Configuração (segredos fora do git)

Nenhuma chave ou senha fica no código. Cada parte lê seus valores de um arquivo local, ignorado pelo git, criado a partir de um exemplo:

| Parte | Copie | Para | Variáveis |
|---|---|---|---|
| Back-end | `backend/.env.example` | `backend/.env` | `API_KEY`, `DATABASE_URL` |
| Front-end | `frontend/.env.example` | `frontend/.env.local` | `API_URL`, `API_KEY`, `NEXT_PUBLIC_WS_URL` |
| Firmware | `firmware/espcam_qr_scanner/secrets.example.h` | `secrets.h` (mesma pasta) | `WIFI_SSID`, `WIFI_PASSWORD`, `API_BASE_URL`, `API_KEY` |

O valor de `API_KEY` deve ser **o mesmo** nas três partes. Para gerar uma chave forte:

```bash
python -c "import secrets; print(secrets.token_urlsafe(32))"
```

> A chave do front-end é usada apenas pela rota de servidor `frontend/app/api/products/route.ts`; ela nunca é enviada ao navegador. Não a coloque numa variável `NEXT_PUBLIC_`.

## 🚀 Como rodar

### Pré-requisitos

- Python 3.10+
- Node.js 20+
- PostgreSQL
- Biblioteca de sistema **zbar** (usada pelo `pyzbar`): `sudo apt install libzbar0` (Linux) ou `brew install zbar` (macOS)

### 1. Clonar

```bash
git clone https://github.com/LeloJNM/store-inventory-manager.git
cd store-inventory-manager
```

### 2. Back-end (FastAPI)

```bash
cd backend
cp .env.example .env          # edite API_KEY e DATABASE_URL

python3 -m venv venv
source venv/bin/activate      # Windows: venv\Scripts\activate
pip install -r requirements.txt

# Cria as tabelas no banco
alembic upgrade head

# Sobe o servidor
uvicorn app.main:app --host 0.0.0.0 --port 8000 --reload
```

API em http://localhost:8000 — documentação interativa em http://localhost:8000/docs.

### 3. Front-end (Next.js)

Em outro terminal:

```bash
cd frontend
cp .env.example .env.local    # use a mesma API_KEY do back-end
npm install
npm run dev
```

Dashboard em http://localhost:3000.

### 4. Firmware (ESP32-CAM)

```bash
cd firmware/espcam_qr_scanner
cp secrets.example.h secrets.h   # Wi-Fi, IP do servidor e API_KEY
```

Depois compile e grave seguindo o [README do firmware](firmware/espcam_qr_scanner/README.md). O `API_BASE_URL` deve ser o IP do computador que roda o back-end na rede local.

## 🧪 Testando sem a ESP32-CAM

Com o back-end rodando, defina a chave no terminal e cadastre os produtos de teste:

```bash
export API_KEY="sua_chave"   # a mesma de backend/.env

curl -X POST "http://127.0.0.1:8000/api/v1/products" \
     -H "X-API-Key: $API_KEY" -H "Content-Type: application/json" \
     -d '{"name": "Estação de Solda Hikari", "qr_code": "PROD-001-SOLDA", "quantity": 10}'

curl -X POST "http://127.0.0.1:8000/api/v1/products" \
     -H "X-API-Key: $API_KEY" -H "Content-Type: application/json" \
     -d '{"name": "Multímetro Digital Minipa", "qr_code": "PROD-002-MULTIMETRO", "quantity": 15}'

curl -X POST "http://127.0.0.1:8000/api/v1/products" \
     -H "X-API-Key: $API_KEY" -H "Content-Type: application/json" \
     -d '{"name": "Osciloscópio Portátil Tektronix", "qr_code": "PROD-003-OSCILOSCOPIO", "quantity": 3}'
```

Simule uma leitura enviando uma das imagens de QR Code da pasta `backend/` — o resultado aparece no dashboard:

```bash
curl -X POST "http://127.0.0.1:8000/api/v1/scan" \
     -H "X-API-Key: $API_KEY" -F "file=@backend/qr_solda.png"
```

Imagens disponíveis: `qr_solda.png`, `qr_multimetro.png`, `qr_osciloscopio.png` e `qr_desconhecido.png` (produto não cadastrado). Para gerar outras, edite e rode `backend/gerar_qrs.py`.

## 🌐 Acesso fora da rede local (ngrok)

Se a ESP32-CAM não estiver na mesma rede do servidor, exponha o back-end com:

```bash
ngrok http 8000
```

e use a URL gerada como `API_BASE_URL` no `secrets.h`. URLs `https` exigem `WiFiClientSecure` (com `client.setInsecure()`) no firmware e o header `ngrok-skip-browser-warning: true`.

> ⚠️ O WebSocket `/ws` ainda não exige autenticação: com o servidor exposto, qualquer pessoa com a URL consegue acompanhar as leituras.

## 📡 Endpoints

Todos os endpoints REST exigem o header `X-API-Key`.

| Método | Rota | Descrição |
|---|---|---|
| `GET` | `/` | Health check |
| `POST` | `/api/v1/scan` | Recebe uma imagem (`multipart/form-data`, campo `file`), decodifica o QR Code e transmite o resultado |
| `POST` | `/api/v1/products` | Cadastra produto |
| `GET` | `/api/v1/products` | Lista produtos (`skip`, `limit`) |
| `GET` | `/api/v1/products/by-qr/{qr_code}` | Busca produto pelo QR Code |
| `PATCH` | `/api/v1/products/{id}/stock?quantity_change=N` | Ajusta o estoque |
| `WS` | `/ws` | Leituras em tempo real |
