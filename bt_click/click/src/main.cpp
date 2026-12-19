#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <BleAbsMouse.h>
#include <WiFifix.h>
#include <esp_task_wdt.h>

// ====== Wi-Fi ======
const char* WIFI_SSID     = "trobots";
const char* WIFI_PASSWORD = "11571157";

// ====== Сервер ======
const char* SERVER_URL = "http://192.168.100.3/up2.php?t=mouse&id=123&mac=";

// ====== BLE Absolute Mouse ======
BleAbsMouse bleAbsMouse("Click", "Espressif", 100);

// ====== Интервал опроса ======
const unsigned long POLL_INTERVAL = 1000;
unsigned long lastPoll = 0;

// ====== Разрешение экрана цели ======
const int SCREEN_W = 1080;
const int SCREEN_H = 1920;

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

  if (c.startsWith("click=")) {
    String args = c.substring(6);
    int comma = args.indexOf(',');
    if (comma <= 0) {
      Serial.println("  ERR: no comma in click=");
      return;
    }

    String sx = args.substring(0, comma);
    String sy = args.substring(comma + 1);
    sx.trim();
    sy.trim();

    if (!isNumeric(sx) || !isNumeric(sy)) {
      Serial.println("  ERR: non-numeric coords");
      return;
    }

    int px = sx.toInt();
    int py = sy.toInt();

    int hidX = constrain(map(px, 0, SCREEN_W, 0, 10000), 0, 10000);
    int hidY = constrain(map(py, 0, SCREEN_H, 0, 10000), 0, 10000);

    Serial.printf("  -> click %d,%d -> HID %d,%d\n", px, py, hidX, hidY);
    bleAbsMouse.click(hidX, hidY);
    Serial.println("  OK");
  }
  else if (c.startsWith("delay=")) {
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

// ====== HTTP GET ======
String httpGet() {
  ParsedUrl url = parseUrl(String(SERVER_URL));
  url.path += getMacAddress();

  Serial.printf("  -> HTTP GET %s:%u%s\n",
                url.host.c_str(), url.port, url.path.c_str());

  String body = "";

  WiFiClientFixed client;
  client.setTimeout(HTTP_CONNECT_TIMEOUT);

  if (!client.connect(url.host.c_str(), url.port)) {
    Serial.println("  ERR: HTTP connect failed");
    return "";
  }

  String request = "GET " + url.path + " HTTP/1.0\r\n" +
                   "Host: " + url.host + "\r\n" +
                   "User-Agent: ESP32\r\n" +
                   "Connection: close\r\n\r\n";
  client.print(request);
  Serial.printf("  -> sent %u bytes\n", (unsigned)request.length());

  // --- Ждём первый байт ---
  unsigned long t0 = millis();
  while (client.available() == 0) {
    if (!client.connected()) {
      Serial.println("  ERR: connection closed before response");
      client.stop();
      return "";
    }
    if (millis() - t0 > HTTP_HEADER_TIMEOUT) {
      Serial.println("  ERR: timeout waiting for response");
      client.stop();
      return "";
    }
    delay(10);
    esp_task_wdt_reset();
  }

  // --- Читаем заголовки ---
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

  // --- Читаем тело с общим дедлайном (неблокирующе) ---
  unsigned long tBody = millis();
  while (client.connected() || client.available()) {
    if (client.available()) {
      body += (char)client.read();
      tBody = millis();               // активность — сбрасываем таймер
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
  return body;
}

int pcount = 0;

// ====== Опрос сервера ======
void pollServer() {
  Serial.printf("\n===== POLL ===== %d\n", pcount++);
  Serial.printf("WiFi: %s | BLE: %s\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "NO",
                bleAbsMouse.isConnected() ? "connected" : "disconnected");

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi lost, restart...");
    delay(200);
    ESP.restart();
    return;
  }
  if (!bleAbsMouse.isConnected()) {
    Serial.println("BLE not connected, skip");
        bleAbsMouse.end();
    bleAbsMouse.begin();
    return;
  }

  String body = httpGet();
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
  Serial.println("  ESP32 BLE AbsMouse (HTTP only)");
  Serial.println("========================================");

  // --- Watchdog ---
  esp_task_wdt_init(WDT_TIMEOUT_S, true);  // true = перезагрузка при срабатывании
  esp_task_wdt_add(NULL);                  // следим за текущей задачей (loop)
  Serial.printf("WDT: %u s\n", (unsigned)WDT_TIMEOUT_S);

  Serial.println("[1/2] BLE Mouse...");
  bleAbsMouse.begin();
  Serial.println("      OK 'Click'");

  Serial.println("[2/2] Wi-Fi...");
  WiFi.mode(WIFI_STA);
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

  Serial.println("\n=== Waiting for BLE pairing ===");
  Serial.println("Find 'Click' in Bluetooth and connect.\n");

  lastPoll = millis() - POLL_INTERVAL;
}

// ====== Loop ======
void loop() {
  esp_task_wdt_reset();   // кормим watchdog

  if (millis() - lastPoll >= POLL_INTERVAL) {
    lastPoll = millis();
    pollServer();
  }
}