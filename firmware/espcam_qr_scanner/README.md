# ESP-CAM QR Scanner Firmware

Firmware for the **ESP32-CAM (AI-Thinker)** that captures JPEG images and sends them to the EstoqueManager API for server-side QR Code decoding.

## Hardware

| Component | Pin | Function |
|---|---|---|
| OV2640 Camera | Internal GPIOs | JPEG capture (VGA 640×480) |
| Flash LED | GPIO 4 | Illumination during capture |
| Status LED | GPIO 33 | System state indicator (red, onboard) |
| Green LED | GPIO 2 | External indicator — operational state |
| Red LED | GPIO 14 | External indicator — error/connecting |
| Button | GPIO 13 | Manual capture trigger (INPUT_PULLUP) |

## Quick Start

1. Copy `secrets.example.h` to `secrets.h` (git-ignored) and fill in your values:

```c
#define WIFI_SSID      "your_wifi"
#define WIFI_PASSWORD  "your_password"
#define API_BASE_URL   "http://192.168.0.6:8000"  // Your server's LAN IP
#define API_KEY        "your_api_key"             // Same as API_KEY in backend/.env
```

2. **Wire the Arduino Uno to the ESP32-CAM** (Uno acts as USB-to-serial adapter):

> [!IMPORTANT]
> The Arduino Uno's RESET pin must be connected to GND to bypass its ATmega chip and use only the onboard USB-to-serial converter (CH340/FTDI).

| Arduino Uno | ESP32-CAM | Notes |
|---|---|---|
| **RESET** → **GND** | — | Bypasses ATmega, uses Uno as serial passthrough |
| **TX** (pin 1) | **U0R** (GPIO 3) | TX→RX (NOT crossed — Uno is in passthrough mode) |
| **RX** (pin 0) | **U0T** (GPIO 1) | RX→TX |
| **GND** | **GND** | Common ground |
| **5V** | **5V** | Powers the ESP32-CAM |

```
Arduino Uno                    ESP32-CAM
┌──────────┐                  ┌──────────────┐
│ RESET ───┤── GND            │              │
│ TX  (1) ─┤─────────────────→│ U0R (GPIO 3) │
│ RX  (0) ─┤←─────────────────│ U0T (GPIO 1) │
│ GND ─────┤─────────────────→│ GND          │
│ 5V  ─────┤─────────────────→│ 5V           │
└──────────┘                  │              │
                               │ GPIO 0  ──┐  │
                               │ GND ─────┘  │ ← jumper for flash mode
                               │              │
  External components:         │ GPIO 2  ────┤── R(180Ω) ── LED Verde ── GND
                               │ GPIO 14 ────┤── R(100Ω) ── LED Verm. ── GND
                               │ GPIO 13 ────┤── Button  ─────────── GND
                               └──────────────┘
```

3. **Enter flash mode:**
   - Connect **GPIO 0** to **GND** on the ESP32-CAM (use a jumper wire)
   - Press the ESP32-CAM **RST** button (or power-cycle by unplugging/replugging the Uno's USB)
   - The ESP is now in bootloader mode

4. **Compile and upload:**
```bash
# Find your serial port
ls /dev/ttyUSB* /dev/ttyACM*

# Compile (run from firmware/espcam_qr_scanner/)
arduino-cli compile --fqbn esp32:esp32:esp32cam .

# Upload (replace /dev/ttyUSB0 with your port)
arduino-cli upload --fqbn esp32:esp32:esp32cam -p /dev/ttyUSB0 .
```

5. **After upload completes:**
   - **Remove the GPIO 0 ↔ GND jumper**
   - Press **RST** on the ESP32-CAM (or power-cycle)
   - The firmware will boot normally

6. Open Serial Monitor at **115200 baud**:
```bash
arduino-cli monitor -p /dev/ttyUSB0 -c baudrate=115200
```

## How It Works

```
BOOT → WIFI_CONNECTING → SCANNING → CAPTURING → SENDING → SCANNING
```

### States

| State | What happens | Status LED (33) | Flash LED (4) | Green LED (2) | Red LED (14) |
|---|---|---|---|---|---|
| **BOOT** | Camera init, WDT setup | — | — | — | — |
| **WIFI_CONNECTING** | Connects with exponential backoff | Slow blink | — | Alternating ↔ | Alternating ↔ |
| **SCANNING** | Auto-scanning, waiting for interval | Off | — | Solid ON | Off |
| **CAPTURING** | Grabs JPEG frame | Solid on | Brief flash | Fast blink | Off |
| **SENDING** | POST multipart to `/api/v1/scan` | Solid on | — | Fast blink | Off |
| **SCAN_SUCCESS** | QR code decoded | Off | 3 quick flashes | 3 quick flashes | Off |
| **SCAN_ERROR** | HTTP or parse failure | Off | Rapid blink 2s | Off | 3 quick flashes |
| **ERROR** (fatal) | Camera init failed | Fast blink | — | Off | Fast blink |

### API Communication

- **Endpoint:** `POST /api/v1/scan`
- **Auth:** `X-API-Key` header
- **Body:** `multipart/form-data` with field `file` (JPEG)
- **Timeouts:** 10s connect, 10s response

### Robustness Features

- **Watchdog Timer (30s):** Auto-resets chip if firmware hangs
- **Crash counter:** Tracks consecutive WDT resets (persists via RTC memory)
- **WiFi auto-reconnect:** Event-driven with exponential backoff
- **Duplicate suppression:** Same QR code ignored for 10s to avoid spam
- **Heap monitoring:** Free memory logged every 30s to detect leaks
- **No `String` objects:** All strings use fixed `char[]` arrays to prevent heap fragmentation

## Dependencies

| Library | Version |
|---|---|
| Arduino Core for ESP32 | 2.x+ |
| ArduinoJson | 7.x |
| esp_camera.h | Built-in (ESP-IDF) |

## Memory Usage

```
Flash: 1,053,153 / 3,145,728 bytes (33%)
RAM:     60,816 /   327,680 bytes (18%)
```
