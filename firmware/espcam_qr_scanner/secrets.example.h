// Copie este arquivo para secrets.h (que não vai para o git) e preencha os valores.
#pragma once

#define WIFI_SSID      "sua_rede_wifi"
#define WIFI_PASSWORD  "sua_senha_wifi"

// IP do computador que roda o back-end, na mesma rede da ESP32-CAM
#define API_BASE_URL   "http://192.168.0.10:8000"

// Mesmo valor de API_KEY em backend/.env
#define API_KEY        "troque_por_uma_chave_forte"
