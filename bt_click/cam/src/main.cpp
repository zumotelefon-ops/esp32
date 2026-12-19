#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <esp_camera.h>
#include <WiFifix.h>
#include <esp_task_wdt.h>

// ====== Wi-Fi ======
const char* WIFI_SSID     = "trobots";
const char* WIFI_PASSWORD = "11571157";

// ====== Сервер ======
const char* SERVER_URL = "http://192.168.100.3/up2.php?t=camera&id=123&mac=";

// ====== Интервал опроса ======
const unsigned long POLL_INTERVAL = 1100;
unsigned long lastPoll = 0;

// ====== Пины камеры (AI Thinker ESP32-CAM) ======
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

// ====== Таймауты HTTP ======
const unsigned long HTTP_CONNECT_TIMEOUT = 3000;
const unsigned long HTTP_HEADER_TIMEOUT  = 3000;
const unsigned long HTTP_BODY_TIMEOUT    = 3000;

// ====== Watchdog ======
const uint32_t WDT_TIMEOUT_S = 15;

// ====== MAC-адрес ======
String getMacAddress() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char buf[18];
  sprintf(buf, "%02X%02X%02X%02X%02X%02X",
          mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(buf);
}

// ====== Разбор URL (только http) ======
struct ParsedUrl {
  String   host;
  String   path;
  uint16_t port;
};

ParsedUrl parseUrl(const String& url) {
  ParsedUrl result;
  String u = url;

  if (u.startsWith("http://")) {
    u = u.substring(7);
  }

  result.port = 80;

  int slash = u.indexOf('/');
  if (slash < 0) {
    result.host = u;
    result.path = "/";
  } else {
    result.host = u.substring(0, slash);
    result.path = u.substring(slash);
  }

  int colon = result.host.indexOf(':');
  if (colon > 0) {
    result.port = result.host.substring(colon + 1).toInt();
    result.host = result.host.substring(0, colon);
  }

  return result;
}

// ====== Инициализация камеры ======
bool initCamera() {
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

  if (psramFound()) {
    config.frame_size  = FRAMESIZE_SVGA;
    config.jpeg_quality = 20;
    config.fb_count    = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
    config.grab_mode   = CAMERA_GRAB_LATEST;
    Serial.println("Camera: SVGA (800x600) + PSRAM");
  } else {
    config.frame_size  = FRAMESIZE_VGA;
    config.jpeg_quality = 20;
    config.fb_count    = 1;
    config.fb_location = CAMERA_FB_IN_DRAM;
    config.grab_mode   = CAMERA_GRAB_WHEN_EMPTY;
    Serial.println("Camera: VGA + DRAM (no PSRAM)");
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed 0x%x\n", err);
    return false;
  }
  Serial.println("Camera init OK");
  return true;
}

// ====== Проверка: строка целиком является числом ======
bool isNumeric(const String& s) {
  if (s.length() == 0) return false;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s.charAt(i);
    if (i == 0 && (c == '-' || c == '+')) continue;
    if (!isdigit((unsigned char)c)) return false;
  }
  return true;
}

// ====== Выполнение команды ======
void executeCommand(const String& cmd) {
  String c = cmd;
  c.trim();
  if (c.length() == 0) return;
  Serial.printf("[CMD] '%s'\n", c.c_str());

  if (c.startsWith("delay=")) {
    String s = c.substring(6);
    s.trim();
    if (!isNumeric(s)) {
      Serial.println("  ERR: non-numeric delay");
      return;
    }
    unsigned long ms = s.toInt();
    Serial.printf("  -> delay %lu ms\n", ms);
    delay(ms);
    Serial.println("  OK");
  }
  else {
    Serial.println("  ERR: unknown command");
  }
}

// ====== HTTP POST с картинкой ======
String httpPostImage() {
  // 1. Захват кадра
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("  ERR: camera capture failed");
    return "";
  }
  Serial.printf("  OK captured: %u bytes (%dx%d)\n",
                (unsigned)fb->len, fb->width, fb->height);

  // 2. Разбор URL
  ParsedUrl url = parseUrl(String(SERVER_URL));
  url.path += getMacAddress();

  Serial.printf("  -> HTTP POST %s:%u%s\n",
                url.host.c_str(), url.port, url.path.c_str());

  // 3. multipart/form-data
  String boundary = "----WebKitFormBoundaryESP32CAM";

  String head = "--" + boundary + "\r\n" +
                "Content-Disposition: form-data; name=\"image\"; filename=\"image.jpg\"\r\n" +
                "Content-Type: image/jpeg\r\n\r\n";

  String tail = "\r\n--" + boundary + "--\r\n";

  uint32_t totalLen = head.length() + fb->len + tail.length();

  // 4. Подключение
  WiFiClientFixed client;
  client.setTimeout(HTTP_CONNECT_TIMEOUT);

  if (!client.connect(url.host.c_str(), url.port)) {
    Serial.println("  ERR: HTTP connect failed");
    esp_camera_fb_return(fb);
    return "";
  }

  // 5. Тело запроса
  String request = "POST " + url.path + " HTTP/1.0\r\n" +
                   "Host: " + url.host + "\r\n" +
                   "User-Agent: ESP32-CAM\r\n" +
                   "Accept: */*\r\n" +
                   "Content-Type: multipart/form-data; boundary=" + boundary + "\r\n" +
                   "Content-Length: " + String(totalLen) + "\r\n" +
                   "Connection: close\r\n\r\n";

  client.print(request);
  client.print(head);
  client.write(fb->buf, fb->len);
  client.print(tail);
  Serial.printf("  -> sent %u bytes\n", (unsigned)totalLen);

  // 6. Ждём первый байт
  unsigned long t0 = millis();
  while (client.available() == 0) {
    if (!client.connected()) {
      Serial.println("  ERR: closed before response");
      client.stop();
      esp_camera_fb_return(fb);
      return "";
    }
    if (millis() - t0 > HTTP_HEADER_TIMEOUT) {
      Serial.println("  ERR: timeout waiting for response");
      client.stop();
      esp_camera_fb_return(fb);
      return "";
    }
    delay(10);
    esp_task_wdt_reset();
  }

  // 7. Заголовки
  bool headersDone = false;
  unsigned long tHdr = millis();
  while (client.available() && !headersDone) {
    String line = client.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) {
      headersDone = true;
    } else {
      Serial.printf("  HDR: %s\n", line.c_str());
    }
    if (millis() - tHdr > HTTP_HEADER_TIMEOUT) {
      Serial.println("  WARN: header read timeout");
      break;
    }
    esp_task_wdt_reset();
  }

  // 8. Тело (неблокирующе)
  String body = "";
  unsigned long tBody = millis();
  while (client.connected() || client.available()) {
    if (client.available()) {
      body += (char)client.read();
      tBody = millis();
    } else {
      delay(10);
    }
    if (millis() - tBody > HTTP_BODY_TIMEOUT) {
      Serial.println("  WARN: body read timeout");
      break;
    }
    esp_task_wdt_reset();
  }

  client.stop();
  esp_camera_fb_return(fb);
  return body;
}

int pcount = 0;

// ====== Опрос сервера ======
void pollServer() {
  Serial.printf("\n===== POLL ===== %d\n", pcount++);
  Serial.printf("WiFi: %s\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "NO");

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi lost, restart...");
    delay(200);
    ESP.restart();
    return;
  }

  String body = httpPostImage();
  if (body.length() == 0) {
    Serial.println("Empty response");
    return;
  }

  Serial.println("--- Response ---");
  Serial.println(body);
  Serial.println("----------------");

  int start = 0;
  while (start < (int)body.length()) {
    int nl = body.indexOf('\n', start);
    String line = (nl < 0) ? body.substring(start) : body.substring(start, nl);
    start = (nl < 0) ? body.length() : nl + 1;
    line.trim();
    if (line.length() > 0) executeCommand(line);
  }
}

// ====== Setup ======
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("========================================");
  Serial.println("  ESP32-CAM Poller (HTTP POST)");
  Serial.println("========================================");

  // --- Watchdog ---
  esp_task_wdt_init(WDT_TIMEOUT_S, true);
  esp_task_wdt_add(NULL);
  Serial.printf("WDT: %u s\n", (unsigned)WDT_TIMEOUT_S);

  // --- Wi-Fi сначала (как в эталоне) ---
  Serial.println("[1/2] Wi-Fi...");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long s = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - s < 20000) {
    delay(500); Serial.print(".");
    esp_task_wdt_reset();
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\n      OK WiFi (%.1f sec)\n", (millis() - s) / 1000.0);
    Serial.printf("      IP: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("\n      FAIL WiFi");
    ESP.restart();
  }

  Serial.print("MAC: ");
  Serial.println(getMacAddress());

  // --- Камера ---
  Serial.println("[2/2] Camera...");
  if (!initCamera()) {
    Serial.println("      FAIL Camera, halt");
    while (true) { delay(1000); esp_task_wdt_reset(); }
  }

  lastPoll = millis() - POLL_INTERVAL;
}

// ====== Loop ======
void loop() {
  esp_task_wdt_reset();

  if (millis() - lastPoll >= POLL_INTERVAL) {
    lastPoll = millis();
    pollServer();
  }
}