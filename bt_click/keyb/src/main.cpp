#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <BleKeyboard.h>
#include <WiFifix.h>

// ====== Wi-Fi ======
const char* WIFI_SSID     = "trobots";
const char* WIFI_PASSWORD = "11571157";

// ====== Сервер ======
const char* SERVER_URL = "http://192.168.100.3/up2.php?t=keyboard&id=123&mac=";

// ====== BLE Keyboard ======
BleKeyboard bleKeyboard("Keyboard", "Espressif", 100);

// ====== Интервал опроса ======
const unsigned long POLL_INTERVAL = 600;
unsigned long lastPoll = 0;

// ====== Wi-Fi reconnect throttle ======
unsigned long lastWifiRetry = 0;
const unsigned long WIFI_RETRY_MS = 15000;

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

  if (u.startsWith("http://")) u = u.substring(7);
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

// ====== Выполнение команды ======
void executeCommand(const String& cmd) {
  String c = cmd;
  c.trim();
  if (c.length() == 0) return;
  Serial.printf("[CMD] '%s'\n", c.c_str());

  if (!bleKeyboard.isConnected()) {
    Serial.println("  ERR: BLE keyboard not connected");
    return;
  }

  if (c.startsWith("text=")) {
    String t = c.substring(5);

    if      (t == "enter") { bleKeyboard.write(KEY_RETURN);      Serial.println("  OK Enter"); }
    else if (t == "esc")   { bleKeyboard.write(KEY_ESC);         Serial.println("  OK Esc"); }
    else if (t == "tab")   { bleKeyboard.write(KEY_TAB);         Serial.println("  OK Tab"); }
    else if (t == "space") { bleKeyboard.write(' ');             Serial.println("  OK Space"); }
    else if (t == "back")  { bleKeyboard.write(KEY_BACKSPACE);   Serial.println("  OK Backspace"); }
    else if (t == "del")   { bleKeyboard.write(KEY_DELETE);      Serial.println("  OK Delete"); }
    else if (t == "up")    { bleKeyboard.write(KEY_UP_ARROW);    Serial.println("  OK Up"); }
    else if (t == "down")  { bleKeyboard.write(KEY_DOWN_ARROW);  Serial.println("  OK Down"); }
    else if (t == "left")  { bleKeyboard.write(KEY_LEFT_ARROW);  Serial.println("  OK Left"); }
    else if (t == "right") { bleKeyboard.write(KEY_RIGHT_ARROW); Serial.println("  OK Right"); }
    else {
      // Посимвольно с задержкой — надёжнее для BLE
      for (size_t i = 0; i < t.length(); i++) {
        bleKeyboard.write(t[i]);
        delay(5);
      }
      Serial.printf("  OK typed: '%s'\n", t.c_str());
    }
  }
  else if (c.startsWith("delay=")) {
    unsigned long ms = c.substring(6).toInt();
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
  client.setTimeout(2000);  // 2 сек

  if (!client.connect(url.host.c_str(), url.port)) {
    Serial.println("  ERR: HTTP connect failed");
    return "";
  }

  String request = "GET " + url.path + " HTTP/1.1\r\n" +
                   "Host: " + url.host + "\r\n" +
                   "User-Agent: Mozilla/5.0 (ESP32)\r\n" +
                   "Accept: */*\r\n" +
                   "Connection: close\r\n\r\n";
  client.print(request);

  // Ждём первый байт — 3 сек
  unsigned long t0 = millis();
  while (client.available() == 0 && (millis() - t0 < 3000)) delay(1);
  if (client.available() == 0) {
    Serial.println("  ERR: no response");
    client.stop();
    return "";
  }

  // Читаем заголовки — отдельный таймаут
  unsigned long tHdr = millis();
  int contentLength = -1;
  bool headersDone = false;
  while (client.available() && !headersDone && (millis() - tHdr < 3000)) {
    String line = client.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) headersDone = true;
    else if (line.startsWith("Content-Length:")) contentLength = line.substring(15).toInt();
  }

  // Читаем тело — отдельный таймаут
  unsigned long tBody = millis();
  if (contentLength > 0) {
    while (body.length() < (unsigned)contentLength && (millis() - tBody < 3000)) {
      if (client.available()) body += (char)client.read();
      else delay(1);
    }
  } else {
    while ((client.connected() || client.available()) && (millis() - tBody < 3000)) {
      if (client.available()) body += (char)client.read();
      else delay(10);
    }
  }
  client.stop();

  return body;
}
int pcount=0;
// ====== Опрос сервера ======
void pollServer() {
  Serial.printf("\n===== POLL ===== %d\n",pcount);
  pcount++;
  Serial.printf("WiFi: %s | BLE KB: %s\n",
                WiFi.status() == WL_CONNECTED ? "OK" : "NO",
                bleKeyboard.isConnected() ? "connected" : "disconnected");

  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - lastWifiRetry > WIFI_RETRY_MS) {
      lastWifiRetry = millis();
      Serial.println("WiFi lost, reconnect...");
      WiFi.reconnect();
      ESP.restart();
    }
    return;
  }
  if (!bleKeyboard.isConnected()) {
    Serial.println("BLE keyboard not connected, skip");
    bleKeyboard.end();
    bleKeyboard.begin();
    
    return;
  }
  Serial.printf("Free heap: %d\n", ESP.getFreeHeap());
  String body = httpGet();
  Serial.printf("Free heap: %d\n", ESP.getFreeHeap());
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
  Serial.println("  ESP32 BLE Keyboard Poller (HTTP)");
  Serial.println("========================================");

  // 1. BLE Keyboard
  Serial.println("[1/2] BLE Keyboard...");
  bleKeyboard.begin();
  Serial.println("      OK 'Keyboard'");

  // 2. Wi-Fi
  Serial.println("[2/2] Wi-Fi...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long s = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - s < 20000) {
    delay(500); Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\n      OK WiFi (%.1f sec)\n", (millis() - s) / 1000.0);
    Serial.printf("      IP: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("\n      FAIL WiFi (continuing)");
  }

  Serial.print("MAC: ");
  Serial.println(getMacAddress());

  Serial.println("\n=== Waiting for BLE pairing ===");
  Serial.println("Find 'Keyboard' in Bluetooth and connect.\n");

  lastPoll = millis() - POLL_INTERVAL;
}

// ====== Loop ======
void loop() {
  if (millis() - lastPoll >= POLL_INTERVAL) {
    lastPoll = millis();
    pollServer();
  }
}