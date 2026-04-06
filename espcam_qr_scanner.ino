// =============================================================================
// EstoqueManager — ESP-CAM QR Scanner Firmware v1.0
// =============================================================================
// Captures JPEG frames from OV2640, sends via HTTP POST multipart to the
// EstoqueManager FastAPI backend for server-side QR Code decoding via pyzbar.
//
// Target: ESP32-CAM (AI-Thinker) — Arduino Core for ESP32 v2.x+  
// Dependencies: ArduinoJson v7, esp_camera (built-in), HTTPClient (built-in)
// =============================================================================

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "esp_camera.h"
#include "esp_task_wdt.h"
#include "esp_system.h"

// =============================================================================
// [Config] — WiFi, API, Pins, Timings
// =============================================================================

// WiFi credentials
#define WIFI_SSID          "brisa-3729860"
#define WIFI_PASSWORD      "qtexnykr"

// API configuration
#define API_BASE_URL       "http://192.168.0.1:8000"  // TODO: Set your server IP
#define API_SCAN_ENDPOINT  "/api/v1/scan"
#define API_KEY            "super_secret_key_123"

// Timing configuration (milliseconds)
#define SCAN_INTERVAL_MS       3000    // Time between captures while scanning
#define HTTP_CONNECT_TIMEOUT   10000   // HTTP connect timeout
#define HTTP_DATA_TIMEOUT      10000   // HTTP data/response timeout
#define WIFI_BACKOFF_INIT_MS   5000    // Initial WiFi reconnect delay
#define WIFI_BACKOFF_MAX_MS    60000   // Maximum WiFi reconnect delay
#define LED_BLINK_SLOW_MS      1000    // Slow blink period (connecting)
#define LED_BLINK_FAST_MS      150     // Fast blink period (error)
#define FLASH_DURATION_MS      100     // Flash LED on-time during capture
#define SUCCESS_FLASH_MS       120     // Flash LED on-time per success blink
#define SUCCESS_FLASH_GAP_MS   100     // Gap between success blinks
#define ERROR_BLINK_DURATION   2000    // Total duration of error blink pattern
#define ERROR_BLINK_PERIOD_MS  100     // Error blink half-period (5Hz)
#define DUP_SUPPRESS_MS        10000   // Suppress same QR code for this long

// Pin configuration
#define PIN_FLASH_LED   4    // Flash LED (GPIO 4)
#define PIN_STATUS_LED  33   // Red onboard LED (GPIO 33, active LOW on AI-Thinker)
#define PIN_LED_GREEN   2    // External green LED (GPIO 2)
#define PIN_LED_RED     14   // External red LED (GPIO 14)
#define PIN_BUTTON      13   // Capture button (GPIO 13, INPUT_PULLUP, active LOW)

// Button debounce
#define BUTTON_DEBOUNCE_MS  50

// Camera JPEG quality (lower = better quality, larger file; 10-12 is sweet spot)
#define CAM_JPEG_QUALITY   10
#define CAM_FRAME_SIZE     FRAMESIZE_VGA  // 640x480

// Watchdog timeout
#define WDT_TIMEOUT_SEC    30

// Multipart boundary string
#define MULTIPART_BOUNDARY "----ESPCamBoundary7d3b4a2f"

// =============================================================================
// [Pins] — AI-Thinker ESP32-CAM camera pin definitions
// =============================================================================

#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// =============================================================================
// [Globals] — State, buffers, timers
// =============================================================================

// --- State machine ---
typedef enum {
  STATE_BOOT,
  STATE_WIFI_CONNECTING,
  STATE_SCANNING,
  STATE_CAPTURING,
  STATE_SENDING,
  STATE_SCAN_SUCCESS,
  STATE_SCAN_EMPTY,
  STATE_SCAN_ERROR,
  STATE_ERROR
} SystemState;

static SystemState currentState = STATE_BOOT;

// --- WiFi ---
static bool wifiConnected = false;
static unsigned long wifiBackoffMs = WIFI_BACKOFF_INIT_MS;
static unsigned long wifiLastAttemptMs = 0;

// --- Scan timing ---
static unsigned long lastCaptureMs = 0;

// --- Button (flash toggle) ---
static unsigned long buttonLastDebounceMs = 0;
static bool buttonLastState = HIGH;       // Raw last reading (for debounce timer)
static bool buttonDebouncedState = HIGH;  // Stable debounced state
static bool flashEnabled = false;         // Flash LED toggle state (off by default)



// --- LED ---
static unsigned long ledLastToggleMs = 0;
static bool ledState = false;
static unsigned long flashPatternStartMs = 0;
static int flashPatternStep = 0;
static bool flashPatternActive = false;

// --- Error LED blink ---
static unsigned long errorBlinkStartMs = 0;
static bool errorBlinkActive = false;

// --- External LEDs (green/red) ---
static unsigned long extLedLastToggleMs = 0;
static bool extLedState = false;

// --- Green success flash ---
static unsigned long greenFlashStartMs = 0;
static bool greenFlashActive = false;

// --- Red error flash ---
static unsigned long redFlashStartMs = 0;
static bool redFlashActive = false;

// --- Duplicate QR suppression ---
static char lastQrCode[128] = {0};
static unsigned long lastQrTimeMs = 0;

// --- HTTP response parsing ---
static char responseCode[128] = {0};
static char responseProductName[128] = {0};
static char responseMessage[256] = {0};
static bool responseFound = false;

// --- Watchdog crash counter (persists across resets) ---
RTC_DATA_ATTR static int wdtResetCount = 0;

// --- URL buffer ---
static char apiUrl[256] = {0};

// =============================================================================
// [Camera] — initCamera(), captureFrame()
// =============================================================================

static bool initCamera(void) {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode    = CAMERA_GRAB_LATEST;

  // Use PSRAM for frame buffers if available
  if (psramFound()) {
    config.frame_size   = CAM_FRAME_SIZE;
    config.jpeg_quality = CAM_JPEG_QUALITY;
    config.fb_count     = 2;  // double-buffer for smoother capture
    config.fb_location  = CAMERA_FB_IN_PSRAM;
    Serial.printf("[%lums] PSRAM found: %u bytes free\n", millis(), ESP.getFreePsram());
  } else {
    // Fallback without PSRAM — use smaller frame
    config.frame_size   = FRAMESIZE_QVGA;  // 320x240
    config.jpeg_quality = 12;
    config.fb_count     = 1;
    config.fb_location  = CAMERA_FB_IN_DRAM;
    Serial.printf("[%lums] WARNING: No PSRAM, using QVGA\n", millis());
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[%lums] ERROR: Camera init failed: 0x%x\n", millis(), err);
    return false;
  }

  // Adjust sensor settings for better QR readability
  sensor_t *s = esp_camera_sensor_get();
  if (s != NULL) {
    s->set_brightness(s, 1);    // Slightly brighter
    s->set_contrast(s, 1);      // Slightly more contrast
    s->set_saturation(s, -1);   // Less saturation (QR is B&W)
    s->set_whitebal(s, 1);      // Auto white balance on
    s->set_awb_gain(s, 1);      // AWB gain on
    s->set_wb_mode(s, 0);       // Auto WB mode
    s->set_aec2(s, 1);          // Auto exposure control (DSP)
    s->set_ae_level(s, 0);      // AE level default
    s->set_gainceiling(s, (gainceiling_t)6); // Max gain ceiling
  }

  Serial.printf("[%lums] Camera initialized OK\n", millis());
  return true;
}

// =============================================================================
// [WiFi] — connectWiFi(), handleWiFiEvent()
// =============================================================================

static void onWiFiEvent(WiFiEvent_t event) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      wifiConnected = true;
      wifiBackoffMs = WIFI_BACKOFF_INIT_MS;
      Serial.printf("[%lums] WiFi connected: %s\n", millis(),
                    WiFi.localIP().toString().c_str());
      break;

    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      wifiConnected = false;
      Serial.printf("[%lums] WiFi disconnected\n", millis());
      break;

    default:
      break;
  }
}

static void connectWiFi(void) {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // Keep WiFi active for low latency
  WiFi.onEvent(onWiFiEvent);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.printf("[%lums] WiFi connecting to %s...\n", millis(), WIFI_SSID);
}

static void handleWiFiReconnect(void) {
  unsigned long now = millis();
  if (!wifiConnected && (now - wifiLastAttemptMs >= wifiBackoffMs)) {
    wifiLastAttemptMs = now;
    Serial.printf("[%lums] WiFi retry in %lums (backoff)\n", millis(), wifiBackoffMs);
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    // Exponential backoff with cap
    if (wifiBackoffMs < WIFI_BACKOFF_MAX_MS) {
      wifiBackoffMs *= 2;
      if (wifiBackoffMs > WIFI_BACKOFF_MAX_MS) {
        wifiBackoffMs = WIFI_BACKOFF_MAX_MS;
      }
    }
  }
}

// =============================================================================
// [HTTP] — sendToAPI() — Manual multipart/form-data
// =============================================================================

// Builds and sends a multipart/form-data POST with the JPEG frame buffer.
// Returns: 1 = QR found, 0 = no QR, -1 = error
static int sendToAPI(const uint8_t *jpgBuf, size_t jpgLen) {
  WiFiClient client;
  HTTPClient http;

  // Build full URL
  snprintf(apiUrl, sizeof(apiUrl), "%s%s", API_BASE_URL, API_SCAN_ENDPOINT);

  http.begin(client, apiUrl);
  http.setTimeout(HTTP_DATA_TIMEOUT);
  http.setConnectTimeout(HTTP_CONNECT_TIMEOUT);
  http.addHeader("X-API-Key", API_KEY);

  // --- Build multipart body ---
  // Header part
  static const char bodyHeaderFmt[] =
    "--%s\r\n"
    "Content-Disposition: form-data; name=\"file\"; filename=\"capture.jpg\"\r\n"
    "Content-Type: image/jpeg\r\n"
    "\r\n";

  char bodyHeader[256];
  snprintf(bodyHeader, sizeof(bodyHeader), bodyHeaderFmt, MULTIPART_BOUNDARY);
  size_t bodyHeaderLen = strlen(bodyHeader);

  // Footer part
  char bodyFooter[64];
  snprintf(bodyFooter, sizeof(bodyFooter), "\r\n--%s--\r\n", MULTIPART_BOUNDARY);
  size_t bodyFooterLen = strlen(bodyFooter);

  // Total content length
  size_t totalLen = bodyHeaderLen + jpgLen + bodyFooterLen;

  // Content-Type header with boundary
  char contentType[128];
  snprintf(contentType, sizeof(contentType),
           "multipart/form-data; boundary=%s", MULTIPART_BOUNDARY);
  http.addHeader("Content-Type", contentType);
  http.addHeader("Content-Length", String(totalLen).c_str());

  // --- Stream the multipart body manually ---
  // We use sendRequest to write the body in parts for memory efficiency.
  // First, assemble the full body in a temporary buffer.
  // For memory safety, we allocate from PSRAM if available.
  uint8_t *body = NULL;
  if (psramFound()) {
    body = (uint8_t *)ps_malloc(totalLen);
  } else {
    body = (uint8_t *)malloc(totalLen);
  }

  if (body == NULL) {
    Serial.printf("[%lums] ERROR: Failed to allocate %u bytes for HTTP body\n",
                  millis(), totalLen);
    http.end();
    return -1;
  }

  // Copy header, image data, footer into body buffer
  memcpy(body, bodyHeader, bodyHeaderLen);
  memcpy(body + bodyHeaderLen, jpgBuf, jpgLen);
  memcpy(body + bodyHeaderLen + jpgLen, bodyFooter, bodyFooterLen);

  Serial.printf("[%lums] Sending %u bytes to %s\n", millis(), totalLen, apiUrl);

  int httpCode = http.POST(body, totalLen);

  // Free the body buffer immediately
  free(body);
  body = NULL;

  if (httpCode <= 0) {
    Serial.printf("[%lums] ERROR: HTTP POST failed: %s\n",
                  millis(), http.errorToString(httpCode).c_str());
    http.end();
    return -1;
  }

  Serial.printf("[%lums] HTTP response: %d\n", millis(), httpCode);

  if (httpCode != 200) {
    Serial.printf("[%lums] ERROR: Server returned HTTP %d\n", millis(), httpCode);
    http.end();
    return -1;
  }

  // --- Parse JSON response ---
  // Response shapes from the API:
  //   QR found + product:    {"code":"...", "found":true, "product_name":"...", "message":"..."}
  //   QR found, no product:  {"code":"...", "found":true, "product":null, "message":"..."}
  //   No QR:                 {"code":null,  "found":false, "message":"..."}

  String payload = http.getString();
  Serial.printf("[%lums] Response (%u bytes): %s\n", millis(), payload.length(), payload.c_str());

  JsonDocument doc;
  DeserializationError jsonErr = deserializeJson(doc, payload.c_str());

  if (jsonErr) {
    Serial.printf("[%lums] ERROR: JSON parse failed: %s\n", millis(), jsonErr.c_str());
    http.end();
    return -1;
  }

  // Extract fields safely
  responseFound = doc["found"] | false;

  const char *codeVal = doc["code"] | (const char *)NULL;
  if (codeVal != NULL) {
    strncpy(responseCode, codeVal, sizeof(responseCode) - 1);
    responseCode[sizeof(responseCode) - 1] = '\0';
  } else {
    responseCode[0] = '\0';
  }

  const char *prodName = doc["product_name"] | (const char *)NULL;
  if (prodName != NULL) {
    strncpy(responseProductName, prodName, sizeof(responseProductName) - 1);
    responseProductName[sizeof(responseProductName) - 1] = '\0';
  } else {
    responseProductName[0] = '\0';
  }

  const char *msgVal = doc["message"] | (const char *)NULL;
  if (msgVal != NULL) {
    strncpy(responseMessage, msgVal, sizeof(responseMessage) - 1);
    responseMessage[sizeof(responseMessage) - 1] = '\0';
  } else {
    responseMessage[0] = '\0';
  }

  http.end();

  if (responseFound && responseCode[0] != '\0') {
    Serial.printf("[%lums] QR Found: %s", millis(), responseCode);
    if (responseProductName[0] != '\0') {
      Serial.printf(" -> Product: %s", responseProductName);
    }
    Serial.println();
    return 1;
  }

  Serial.printf("[%lums] No QR detected\n", millis());
  return 0;
}

// =============================================================================
// [LED] — Non-blocking LED control via millis()
// =============================================================================

// Status LED is active LOW on AI-Thinker (GPIO 33)
static inline void statusLedOn(void) {
  digitalWrite(PIN_STATUS_LED, LOW);
}

static inline void statusLedOff(void) {
  digitalWrite(PIN_STATUS_LED, HIGH);
}

static inline void flashLedOn(void) {
  digitalWrite(PIN_FLASH_LED, HIGH);
}

static inline void flashLedOff(void) {
  digitalWrite(PIN_FLASH_LED, LOW);
}

// --- External LED control ---
static inline void greenLedOn(void) {
  digitalWrite(PIN_LED_GREEN, HIGH);
}

static inline void greenLedOff(void) {
  digitalWrite(PIN_LED_GREEN, LOW);
}

static inline void redLedOn(void) {
  digitalWrite(PIN_LED_RED, HIGH);
}

static inline void redLedOff(void) {
  digitalWrite(PIN_LED_RED, LOW);
}

// Turn both external LEDs off
static inline void allExtLedsOff(void) {
  greenLedOff();
  redLedOff();
}

// Non-blocking blink for the status LED (onboard)
static void blinkStatusLed(unsigned long periodMs) {
  unsigned long now = millis();
  if (now - ledLastToggleMs >= periodMs / 2) {
    ledLastToggleMs = now;
    ledState = !ledState;
    if (ledState) {
      statusLedOn();
    } else {
      statusLedOff();
    }
  }
}

// Non-blocking alternating blink: green and red alternate (boot/connecting)
static void blinkAlternating(unsigned long periodMs) {
  unsigned long now = millis();
  if (now - extLedLastToggleMs >= periodMs / 2) {
    extLedLastToggleMs = now;
    extLedState = !extLedState;
    if (extLedState) {
      greenLedOn();
      redLedOff();
    } else {
      greenLedOff();
      redLedOn();
    }
  }
}

// Non-blocking blink for red LED only (connection lost)
static void blinkRedLed(unsigned long periodMs) {
  unsigned long now = millis();
  greenLedOff();
  if (now - extLedLastToggleMs >= periodMs / 2) {
    extLedLastToggleMs = now;
    extLedState = !extLedState;
    if (extLedState) {
      redLedOn();
    } else {
      redLedOff();
    }
  }
}

// Non-blocking blink for green LED only (processing)
static void blinkGreenLed(unsigned long periodMs) {
  unsigned long now = millis();
  redLedOff();
  if (now - extLedLastToggleMs >= periodMs / 2) {
    extLedLastToggleMs = now;
    extLedState = !extLedState;
    if (extLedState) {
      greenLedOn();
    } else {
      greenLedOff();
    }
  }
}

// Start green success flash (3 quick flashes)
static void startGreenFlash(void) {
  greenFlashActive = true;
  greenFlashStartMs = millis();
}

// Start red error flash (3 quick flashes)
static void startRedFlash(void) {
  redFlashActive = true;
  redFlashStartMs = millis();
}

// Start a success flash pattern (3 quick flashes on flash LED)
static void startSuccessFlash(void) {
  flashPatternActive = true;
  flashPatternStep = 0;
  flashPatternStartMs = millis();
  flashLedOn();
}

// Start an error blink pattern (rapid blink on flash LED for 2s)
static void startErrorBlink(void) {
  errorBlinkActive = true;
  errorBlinkStartMs = millis();
}

// Update all LED flash patterns (non-blocking)
static void updateFlashPatterns(void) {
  unsigned long now = millis();
  unsigned long cycleDuration = SUCCESS_FLASH_MS + SUCCESS_FLASH_GAP_MS;
  int totalCycles = 3;

  // --- Flash LED: Success pattern (3 quick flashes) ---
  if (flashPatternActive) {
    unsigned long elapsed = now - flashPatternStartMs;

    if (elapsed >= (unsigned long)(totalCycles * cycleDuration)) {
      flashLedOff();
      flashPatternActive = false;
    } else {
      unsigned long inCycle = elapsed % cycleDuration;
      if (inCycle < SUCCESS_FLASH_MS) {
        flashLedOn();
      } else {
        flashLedOff();
      }
    }
  }

  // --- Flash LED: Error pattern (rapid 5Hz blink for 2s) ---
  if (!flashPatternActive && errorBlinkActive) {
    unsigned long elapsed = now - errorBlinkStartMs;
    if (elapsed >= ERROR_BLINK_DURATION) {
      flashLedOff();
      errorBlinkActive = false;
    } else {
      if ((elapsed / ERROR_BLINK_PERIOD_MS) % 2 == 0) {
        flashLedOn();
      } else {
        flashLedOff();
      }
    }
  }

  // --- Green LED: Success flash (3 quick flashes) ---
  if (greenFlashActive) {
    unsigned long elapsed = now - greenFlashStartMs;
    if (elapsed >= (unsigned long)(totalCycles * cycleDuration)) {
      greenLedOff();
      greenFlashActive = false;
    } else {
      unsigned long inCycle = elapsed % cycleDuration;
      if (inCycle < SUCCESS_FLASH_MS) {
        greenLedOn();
      } else {
        greenLedOff();
      }
    }
  }

  // --- Red LED: Error flash (3 quick flashes) ---
  if (redFlashActive) {
    unsigned long elapsed = now - redFlashStartMs;
    if (elapsed >= (unsigned long)(totalCycles * cycleDuration)) {
      redLedOff();
      redFlashActive = false;
    } else {
      unsigned long inCycle = elapsed % cycleDuration;
      if (inCycle < SUCCESS_FLASH_MS) {
        redLedOn();
      } else {
        redLedOff();
      }
    }
  }
}



// =============================================================================
// [Util] — Logging, boot reason
// =============================================================================

static void printBootInfo(void) {
  esp_reset_reason_t reason = esp_reset_reason();
  const char *reasonStr = "UNKNOWN";

  switch (reason) {
    case ESP_RST_POWERON:  reasonStr = "POWER_ON";  break;
    case ESP_RST_EXT:      reasonStr = "EXTERNAL";   break;
    case ESP_RST_SW:       reasonStr = "SOFTWARE";    break;
    case ESP_RST_PANIC:    reasonStr = "PANIC";       break;
    case ESP_RST_INT_WDT:  reasonStr = "INT_WDT";    break;
    case ESP_RST_TASK_WDT: reasonStr = "TASK_WDT";   break;
    case ESP_RST_WDT:      reasonStr = "WDT";         break;
    case ESP_RST_DEEPSLEEP:reasonStr = "DEEP_SLEEP";  break;
    case ESP_RST_BROWNOUT: reasonStr = "BROWNOUT";    break;
    case ESP_RST_SDIO:     reasonStr = "SDIO";        break;
    default: break;
  }

  // Track consecutive WDT resets
  if (reason == ESP_RST_TASK_WDT || reason == ESP_RST_INT_WDT || reason == ESP_RST_WDT) {
    wdtResetCount++;
  } else {
    wdtResetCount = 0;
  }

  Serial.println();
  Serial.println("============================================");
  Serial.println("  EstoqueManager — ESP-CAM QR Scanner v1.0");
  Serial.println("============================================");
  Serial.printf("[%lums] Boot reason: %s\n", millis(), reasonStr);
  Serial.printf("[%lums] WDT reset count: %d\n", millis(), wdtResetCount);
  Serial.printf("[%lums] Free heap: %u bytes\n", millis(), ESP.getFreeHeap());

  if (psramFound()) {
    Serial.printf("[%lums] PSRAM: %u bytes total, %u free\n",
                  millis(), ESP.getPsramSize(), ESP.getFreePsram());
  }
}

// =============================================================================
// [Duplicate QR Suppression]
// =============================================================================

// Returns true if we should suppress (ignore) this QR code
static bool shouldSuppressQr(const char *code) {
  if (code == NULL || code[0] == '\0') return false;

  unsigned long now = millis();
  if (strncmp(lastQrCode, code, sizeof(lastQrCode)) == 0) {
    if (now - lastQrTimeMs < DUP_SUPPRESS_MS) {
      Serial.printf("[%lums] Duplicate QR suppressed: %s (cooldown %lums)\n",
                    millis(), code, DUP_SUPPRESS_MS - (now - lastQrTimeMs));
      return true;
    }
  }

  // Update last seen
  strncpy(lastQrCode, code, sizeof(lastQrCode) - 1);
  lastQrCode[sizeof(lastQrCode) - 1] = '\0';
  lastQrTimeMs = now;
  return false;
}

// =============================================================================
// [Setup]
// =============================================================================

void setup() {
  // --- Serial ---
  Serial.begin(115200);
  delay(500);  // Allow serial to settle

  printBootInfo();

  // --- GPIO init ---
  pinMode(PIN_FLASH_LED, OUTPUT);
  pinMode(PIN_STATUS_LED, OUTPUT);
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);

  flashLedOff();
  statusLedOff();
  allExtLedsOff();

  // --- Camera init ---
  Serial.printf("[%lums] Initializing camera...\n", millis());
  if (!initCamera()) {
    Serial.printf("[%lums] FATAL: Camera init failed. Entering ERROR state.\n", millis());
    currentState = STATE_ERROR;
    // Blink status LED rapidly to indicate fatal error
    // WDT will eventually reset us
  } else {
    currentState = STATE_WIFI_CONNECTING;
  }

  // --- WiFi ---
  if (currentState != STATE_ERROR) {
    connectWiFi();
    wifiLastAttemptMs = millis();
  }

  // --- Watchdog ---
  // Initialize Task WDT for the main loop task
  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = WDT_TIMEOUT_SEC * 1000,
    .idle_core_mask = 0,         // Don't watch idle tasks
    .trigger_panic = true        // Reset on timeout
  };
  esp_task_wdt_init(&wdt_config);
  esp_task_wdt_add(NULL);  // Add current task (loopTask) to WDT

  Serial.printf("[%lums] Watchdog initialized: %ds timeout\n", millis(), WDT_TIMEOUT_SEC);
  Serial.printf("[%lums] Setup complete. Waiting for WiFi...\n", millis());
}

// =============================================================================
// [Loop] — Main state machine
// =============================================================================

void loop() {
  unsigned long now = millis();

  // Feed the watchdog every iteration
  esp_task_wdt_reset();



  // Always update LED flash patterns
  updateFlashPatterns();

  // --- Button debounce read ---
  bool buttonReading = digitalRead(PIN_BUTTON);
  if (buttonReading != buttonLastState) {
    buttonLastDebounceMs = now;  // Reset debounce timer on any change
  }
  buttonLastState = buttonReading;

  if ((now - buttonLastDebounceMs) >= BUTTON_DEBOUNCE_MS) {
    // Reading has been stable for BUTTON_DEBOUNCE_MS
    if (buttonReading != buttonDebouncedState) {
      buttonDebouncedState = buttonReading;
      // Falling edge (HIGH → LOW) = button pressed → toggle flash
      if (buttonDebouncedState == LOW) {
        flashEnabled = !flashEnabled;
        Serial.printf("[%lums] Flash LED %s\n", millis(), flashEnabled ? "ON" : "OFF");
      }
    }
  }

  // --- State machine ---
  switch (currentState) {

    // ----- WIFI_CONNECTING -----
    case STATE_WIFI_CONNECTING:
      blinkStatusLed(LED_BLINK_SLOW_MS);
      blinkAlternating(LED_BLINK_SLOW_MS);  // Green↔Red alternating

      if (wifiConnected) {
        currentState = STATE_SCANNING;
        lastCaptureMs = millis();
        statusLedOff();
        allExtLedsOff();
        Serial.printf("[%lums] WiFi ready — auto-scanning started.\n", millis());
      } else {
        handleWiFiReconnect();
      }
      break;



    // ----- SCANNING (waiting for next capture interval) -----
    case STATE_SCANNING:
      statusLedOff();
      // Green solid = system operational
      if (!greenFlashActive) greenLedOn();
      if (!redFlashActive) redLedOff();

      // Check if WiFi dropped
      if (!wifiConnected) {
        currentState = STATE_WIFI_CONNECTING;
        allExtLedsOff();
        Serial.printf("[%lums] WiFi lost during scan. Pausing.\n", millis());
        break;
      }

      // Time to capture (auto-scan only)
      if (now - lastCaptureMs >= SCAN_INTERVAL_MS) {
        lastCaptureMs = now;
        currentState = STATE_CAPTURING;
      }
      break;

    // ----- CAPTURING -----
    case STATE_CAPTURING: {
      statusLedOn();
      blinkGreenLed(LED_BLINK_FAST_MS);  // Green fast blink = processing

      // Flash LED on briefly for illumination (only if enabled via button)
      if (flashEnabled) flashLedOn();

      // Capture frame
      camera_fb_t *fb = esp_camera_fb_get();

      // Flash LED off
      if (flashEnabled) flashLedOff();

      if (fb == NULL) {
        Serial.printf("[%lums] ERROR: Camera capture failed\n", millis());
        currentState = STATE_SCAN_ERROR;
        break;
      }

      Serial.printf("[%lums] Captured: %u bytes (%ux%u)\n",
                    millis(), fb->len, fb->width, fb->height);

      // Validate frame
      if (fb->len == 0 || fb->buf == NULL) {
        Serial.printf("[%lums] ERROR: Empty frame buffer\n", millis());
        esp_camera_fb_return(fb);
        currentState = STATE_SCAN_ERROR;
        break;
      }

      // Move to SENDING — pass frame buffer to HTTP function
      currentState = STATE_SENDING;

      int result = sendToAPI(fb->buf, fb->len);

      // Return frame buffer immediately after send
      esp_camera_fb_return(fb);
      fb = NULL;

      // Transition based on result
      if (result == 1) {
        // Check duplicate suppression
        if (shouldSuppressQr(responseCode)) {
          currentState = STATE_SCANNING;
        } else {
          currentState = STATE_SCAN_SUCCESS;
        }
      } else if (result == 0) {
        currentState = STATE_SCAN_EMPTY;
      } else {
        currentState = STATE_SCAN_ERROR;
      }
      break;
    }

    // ----- SENDING (handled inline in CAPTURING) -----
    case STATE_SENDING:
      // This state is transient — handled within CAPTURING
      currentState = STATE_SCANNING;
      break;

    // ----- SCAN_SUCCESS -----
    case STATE_SCAN_SUCCESS:
      Serial.printf("[%lums] === QR SUCCESS: %s ===\n", millis(), responseCode);
      if (responseProductName[0] != '\0') {
        Serial.printf("[%lums]   Product: %s\n", millis(), responseProductName);
      }
      if (responseMessage[0] != '\0') {
        Serial.printf("[%lums]   Message: %s\n", millis(), responseMessage);
      }
      startSuccessFlash();
      startGreenFlash();  // Green 3x flash = QR decoded
      statusLedOff();
      currentState = STATE_SCANNING;
      break;

    // ----- SCAN_EMPTY -----
    case STATE_SCAN_EMPTY:
      statusLedOff();
      currentState = STATE_SCANNING;
      break;

    // ----- SCAN_ERROR -----
    case STATE_SCAN_ERROR:
      Serial.printf("[%lums] Scan error — continuing\n", millis());
      startErrorBlink();
      startRedFlash();  // Red 3x flash = scan error
      statusLedOff();
      currentState = STATE_SCANNING;
      break;

    // ----- ERROR (fatal — waiting for WDT reset) -----
    case STATE_ERROR:
      blinkStatusLed(LED_BLINK_FAST_MS);
      blinkRedLed(LED_BLINK_FAST_MS);  // Red fast blink = fatal error
      // WDT will reset us if we can't recover
      break;

    // ----- BOOT (should not stay here) -----
    case STATE_BOOT:
      currentState = STATE_ERROR;
      break;
  }

  // Log heap periodically (every 30s) for leak detection
  static unsigned long lastHeapLogMs = 0;
  if (now - lastHeapLogMs >= 30000) {
    lastHeapLogMs = now;
    Serial.printf("[%lums] Heap: %u free, %u min-ever\n",
                  millis(), ESP.getFreeHeap(), ESP.getMinFreeHeap());
    if (psramFound()) {
      Serial.printf("[%lums] PSRAM: %u free\n", millis(), ESP.getFreePsram());
    }
  }

  // Small yield to prevent WDT starvation on tight loops
  delay(10);
}
