#include <Arduino.h>
#include <AccelStepper.h>
#include <ESP32Servo.h>

// ---------------- Пины моторов ----------------
#define xIN1 19
#define xIN2 18
#define xIN3 5
#define xIN4 17

#define yIN1 26
#define yIN2 25
#define yIN3 33
#define yIN4 32

// ---------------- Пин сервопривода ----------------
#define SERVO_PIN 13

// ---------------- Моторы ----------------
AccelStepper stx(AccelStepper::HALF4WIRE, xIN1, xIN3, xIN2, xIN4);
AccelStepper sty(AccelStepper::HALF4WIRE, yIN1, yIN3, yIN2, yIN4);

// ---------------- Серво ----------------
Servo clickServo;

int SERVO_RELEASE = 90;
int SERVO_PRESS   = 30;
const int SERVO_HOLD_MS = 120;

// ---------------- Параметры ----------------
const long HOMING_X = 7500;
const long HOMING_Y = 10000;

const float MAX_SPEED = 1000.0;
const float ACCEL     = 3000.0;

const long RESET_OVERRUN = 500;

const long LIMIT_X = 4700;
const long LIMIT_Y = 9200;

// =========================================================
// КЛАВИАТУРА
// =========================================================
struct Key {
  const char* id;
  long x;
  long y;
};

/* черный
const Key KEYS[] = {
  //  id        x       y
  { "0",     1400,   5400 },
  { "1",        0,   3300 },
  { "2",     1400,   3300 },
  { "3",     2700,   3300 },
  { "esc",   4000,   3300 },
  { "4",        0,   4000 },
  { "5",     1400,   4000 },
  { "6",     2700,   4000 },
  { "back",  4000,   4000 },
  { "7",        0,   4650 },
  { "8",     1400,   4650 },
  { "9",     2700,   4650 },
  { "enter", 4000,   4650 }
};*/

// белый
const Key KEYS[] = {
  //  id        x       y
  { "0",     2100, 8100 },

  { "1",        650,   5100 },
  { "2",     2100,   5100 },
  { "3",     3400,   5100 },
  { "esc",   4700,   5100 },

  { "4",        650,   6300 },
  { "5",     2100,   6100   },
  { "6",     3400,   6100   },
  { "back",  4700,   6300 },

  { "7",       650,   7100 },
  { "8",     2100,   7100 },
  { "9",     3400,   7100 },
  { "enter", 4700,   7400 },

  { "vniz", 3200,   4200 }
};

const int KEY_COUNT = sizeof(KEYS) / sizeof(KEYS[0]);

// ---------------- Общие переменные ----------------
String rxBuffer = "";

volatile bool moving = false;
bool inverted = false;

volatile unsigned long moveStartMs = 0;

// Замеры последнего переезда/клика
volatile unsigned long lastMoveMs = 0;
volatile unsigned long lastClickMs = 0;

// ---------------- Статистика теста ----------------
const int SERIES_MIN = 5;
const int SERIES_MAX = 10;

struct SeriesStat {
  int count;
  unsigned long minMs;
  unsigned long maxMs;
  unsigned long sumMs;
};

struct TimeStat {
  int count;
  unsigned long minMs;
  unsigned long maxMs;
  unsigned long sumMs;
};

SeriesStat seriesStats[SERIES_MAX + 1];
TimeStat   moveStat;
TimeStat   clickStat;

int keyClicks[64];

// ---------------------------------------------------------
// Задача моторов (ядро 1)
// ---------------------------------------------------------
void motorTask(void *pv)
{
  for (;;) {
    stx.run();
    sty.run();

    if (moving && stx.distanceToGo() == 0 && sty.distanceToGo() == 0) {
      moving = false;

      lastMoveMs = millis() - moveStartMs;

      Serial.print("Done. Position: ");
      Serial.print(stx.currentPosition());
      Serial.print(", ");
      Serial.print(sty.currentPosition());
      Serial.print("  time: ");
      Serial.print(lastMoveMs);
      Serial.println(" ms");
    }

    vTaskDelay(1);
  }
}

// ---------------------------------------------------------
// Пользовательское движение
// ---------------------------------------------------------
void moveTo(long x, long y)
{
  long ux = inverted ? -x : x;
  long uy = inverted ? -y : y;

  if (ux < 0 || uy < 0 || ux > LIMIT_X || uy > LIMIT_Y) {
    Serial.print("Out of range. Max: ");
    Serial.print(LIMIT_X);
    Serial.print(", ");
    Serial.println(LIMIT_Y);
    return;
  }

  stx.moveTo(x);
  sty.moveTo(y);
  moveStartMs = millis();
  moving = true;
}

// ---------------------------------------------------------
// Служебное движение
// ---------------------------------------------------------
void moveToRaw(long x, long y)
{
  stx.moveTo(x);
  sty.moveTo(y);
  moveStartMs = millis();
  moving = true;
}

// ---------------------------------------------------------
// Homing
// ---------------------------------------------------------
void homing()
{
  inverted = false;

  moveToRaw(HOMING_X, HOMING_Y);
  while (moving) vTaskDelay(10);

  stx.setCurrentPosition(0);
  sty.setCurrentPosition(0);

  inverted = true;

  Serial.println("Homing done. Position = 0,0 (inverted)");
}

// ---------------------------------------------------------
// Reset
// ---------------------------------------------------------
void resetPosition()
{
  Serial.println("Reset: move to 0...");
  moveToRaw(0, 0);
  while (moving) vTaskDelay(10);

  Serial.print("Reset: overrun by ");
  Serial.print(RESET_OVERRUN);
  Serial.println(" steps to stop (toward home stop)...");
  moveToRaw(RESET_OVERRUN, RESET_OVERRUN);
  while (moving) vTaskDelay(10);

  stx.setCurrentPosition(0);
  sty.setCurrentPosition(0);

  Serial.println("Reset done. Position = 0,0");
}

// ---------------------------------------------------------
// Клик сервоприводом
// ---------------------------------------------------------
void doClick()
{
  unsigned long t0 = millis();

  clickServo.write(SERVO_PRESS);
  vTaskDelay(SERVO_HOLD_MS);
  clickServo.write(SERVO_RELEASE);
  vTaskDelay(SERVO_HOLD_MS);

  lastClickMs = millis() - t0;

  Serial.print("Click time: ");
  Serial.print(lastClickMs);
  Serial.println(" ms");
}

// ---------------------------------------------------------
// Поиск кнопки по id
// ---------------------------------------------------------
int findKeyById(const String &id)
{
  for (int i = 0; i < KEY_COUNT; i++) {
    if (id.equalsIgnoreCase(KEYS[i].id)) return i;
  }
  return -1;
}

// ---------------------------------------------------------
// Навести на кнопку по id и кликнуть
// ---------------------------------------------------------
void clickKey(const String &id)
{
  int i = findKeyById(id);
  if (i < 0) {
    Serial.print("Unknown key id: ");
    Serial.println(id);
    return;
  }

  long tx = KEYS[i].x;
  long ty = KEYS[i].y;
  if (inverted) { tx = -tx; ty = -ty; }

  Serial.print("Click key '");
  Serial.print(KEYS[i].id);
  Serial.print("' (");
  Serial.print(KEYS[i].x);
  Serial.print(", ");
  Serial.print(KEYS[i].y);
  Serial.print(") -> motor ");
  Serial.print(tx);
  Serial.print(", ");
  Serial.println(ty);

  moveTo(tx, ty);

  if (!moving) {
    return;
  }

  while (moving) vTaskDelay(10);
  vTaskDelay(100);
  doClick();
}

// ---------------------------------------------------------
// Смешанная последовательность
// ---------------------------------------------------------
bool clickMixed(const String &seq)
{
  Serial.print("Click sequence: ");
  Serial.println(seq);

  unsigned long seqStart = millis();
  int step = 0;
  int total = 0;

  for (size_t i = 0; i < seq.length(); ) {
    if (seq[i] == '{') {
      int close = seq.indexOf('}', i + 1);
      if (close < 0) {
        Serial.println("Bad sequence: unclosed '{'");
        return false;
      }
      total++;
      i = close + 1;
    } else {
      total++;
      i++;
    }
  }

  for (size_t i = 0; i < seq.length(); ) {
    if (seq[i] == '{') {
      int close = seq.indexOf('}', i + 1);
      String id = seq.substring(i + 1, close);
      id.trim();

      step++;
      Serial.print("  [");
      Serial.print(step);
      Serial.print("/");
      Serial.print(total);
      Serial.print("] ");
      clickKey(id);

      i = close + 1;
    } else {
      String id((char)seq[i]);

      step++;
      Serial.print("  [");
      Serial.print(step);
      Serial.print("/");
      Serial.print(total);
      Serial.print("] ");
      clickKey(id);

      i++;
    }
  }

  unsigned long seqElapsed = millis() - seqStart;

  Serial.print("Sequence done. Total time: ");
  Serial.print(seqElapsed);
  Serial.println(" ms");
  return true;
}

// ---------------------------------------------------------
// Случайный индекс кнопки, не равный prevIdx
// ---------------------------------------------------------
int randomKeyNoRepeat(int prevIdx)
{
  if (KEY_COUNT <= 1) return 0;

  int idx = random(0, KEY_COUNT);
  int guard = 0;

  while (idx == prevIdx && guard < 32) {
    idx = random(0, KEY_COUNT);
    guard++;
  }

  return idx;
}

// ---------------------------------------------------------
// Вспомогательные для статистики
// ---------------------------------------------------------
void timeStatAdd(TimeStat &st, unsigned long ms)
{
  st.count++;
  st.sumMs += ms;
  if (ms < st.minMs) st.minMs = ms;
  if (ms > st.maxMs) st.maxMs = ms;
}

void timeStatReset(TimeStat &st)
{
  st.count = 0;
  st.minMs = 0xFFFFFFFF;
  st.maxMs = 0;
  st.sumMs = 0;
}

// ---------------------------------------------------------
// Случайный стресс-тест: серии из 5..10 кнопок N минут
// Кнопки не повторяются подряд (ни внутри серии, ни между)
// ---------------------------------------------------------
void testRandom(int minutes)
{
  if (minutes <= 0) {
    Serial.println("Test: minutes must be > 0");
    return;
  }

  unsigned long testStart = millis();
  unsigned long testDuration = (unsigned long)minutes * 60UL * 1000UL;
  unsigned long testEnd = testStart + testDuration;

  Serial.print("=== RANDOM SERIES TEST: ");
  Serial.print(minutes);
  Serial.print(" min (");
  Serial.print(testDuration / 1000);
  Serial.println(" sec) ===");
  Serial.print("Series length: ");
  Serial.print(SERIES_MIN);
  Serial.print("..");
  Serial.println(SERIES_MAX);
  Serial.println("No consecutive repeats (within and between series)");

  for (int i = 0; i <= SERIES_MAX; i++) {
    seriesStats[i].count = 0;
    seriesStats[i].minMs = 0xFFFFFFFF;
    seriesStats[i].maxMs = 0;
    seriesStats[i].sumMs = 0;
  }
  timeStatReset(moveStat);
  timeStatReset(clickStat);
  for (int i = 0; i < 64; i++) keyClicks[i] = 0;

  int totalClicks = 0;
  int totalSeries = 0;
  int skipped = 0;

  int prev = -1;   // запоминаем последнюю нажатую кнопку МЕЖДУ сериями

  while ((long)(testEnd - millis()) > 0) {
    int len = random(SERIES_MIN, SERIES_MAX + 1);

    int idxs[SERIES_MAX];
    for (int k = 0; k < len; k++) {
      idxs[k] = randomKeyNoRepeat(prev);
      prev = idxs[k];
    }

    Serial.print("[series ");
    Serial.print(totalSeries + 1);
    Serial.print("] len=");
    Serial.print(len);
    Serial.print(" : ");

    unsigned long seriesStart = millis();
    int done = 0;

    for (int k = 0; k < len; k++) {
      int idx = idxs[k];
      const char* id = KEYS[idx].id;

      Serial.print(id);
      if (k < len - 1) Serial.print(" ");

      long ux = KEYS[idx].x;
      long uy = KEYS[idx].y;
      if (ux > LIMIT_X || uy > LIMIT_Y) {
        skipped++;
        continue;
      }

      clickKey(id);

      if (lastMoveMs > 0) timeStatAdd(moveStat, lastMoveMs);
      if (lastClickMs > 0) timeStatAdd(clickStat, lastClickMs);

      if (idx < 64) keyClicks[idx]++;

      done++;
      totalClicks++;
    }

    if (done == 0) {
      Serial.println("  (all skipped)");
      continue;
    }

    unsigned long seriesMs = millis() - seriesStart;

    if (done == len) {
      SeriesStat &st = seriesStats[len];
      st.count++;
      st.sumMs += seriesMs;
      if (seriesMs < st.minMs) st.minMs = seriesMs;
      if (seriesMs > st.maxMs) st.maxMs = seriesMs;

      Serial.print("  -> ");
      Serial.print(seriesMs);
      Serial.println(" ms");
    } else {
      Serial.print("  -> ");
      Serial.print(seriesMs);
      Serial.print(" ms (");
      Serial.print(len - done);
      Serial.println(" skipped)");
    }

    totalSeries++;
    vTaskDelay(10);
  }

  unsigned long elapsed = millis() - testStart;
  unsigned long moveAvg = moveStat.count ? (moveStat.sumMs / moveStat.count) : 0;

  Serial.println("=== RANDOM SERIES TEST DONE ===");
  Serial.print("Series: ");
  Serial.print(totalSeries);
  Serial.print("  Clicks: ");
  Serial.print(totalClicks);
  Serial.print("  Skipped: ");
  Serial.println(skipped);
  Serial.print("Elapsed: ");
  Serial.print(elapsed / 1000);
  Serial.println(" sec");

  Serial.println("--- Per-length stats (ms) ---");
  Serial.println("len  cnt    min    avg    max");
  for (int L = SERIES_MIN; L <= SERIES_MAX; L++) {
    SeriesStat &st = seriesStats[L];
    if (st.count == 0) {
      Serial.print(L);
      Serial.println("    -      -      -      -");
      continue;
    }
    unsigned long avg = st.sumMs / st.count;

    Serial.print(L);
    Serial.print("    ");
    Serial.print(st.count);
    Serial.print("    ");
    Serial.print(st.minMs);
    Serial.print("    ");
    Serial.print(avg);
    Serial.print("    ");
    Serial.println(st.maxMs);
  }

  Serial.println("--- Move time (ms) ---");
  if (moveStat.count) {
    Serial.print("cnt=");
    Serial.print(moveStat.count);
    Serial.print("  min=");
    Serial.print(moveStat.minMs);
    Serial.print("  avg=");
    Serial.print(moveAvg);
    Serial.print("  max=");
    Serial.println(moveStat.maxMs);
  } else {
    Serial.println("no data");
  }

  Serial.println("--- Click time (ms) ---");
  if (clickStat.count) {
    unsigned long clickAvg = clickStat.sumMs / clickStat.count;
    Serial.print("cnt=");
    Serial.print(clickStat.count);
    Serial.print("  min=");
    Serial.print(clickStat.minMs);
    Serial.print("  avg=");
    Serial.print(clickAvg);
    Serial.print("  max=");
    Serial.println(clickStat.maxMs);
  } else {
    Serial.println("no data");
  }

  Serial.println("--- Clicks per key ---");
  for (int i = 0; i < KEY_COUNT; i++) {
    Serial.print(KEYS[i].id);
    Serial.print("=");
    Serial.print(keyClicks[i]);
    Serial.print("  ");
  }
  Serial.println();
  Serial.println("==============================");

  Serial.println("Test finished, resetting...");
  resetPosition();
}

// ---------------------------------------------------------
// Парсеры
// ---------------------------------------------------------
bool parseXY(const String &cmd, long &x, long &y)
{
  int comma = cmd.indexOf(',');
  if (comma < 0) return false;

  String sx = cmd.substring(0, comma);
  String sy = cmd.substring(comma + 1);
  sx.trim();
  sy.trim();

  if (sx.length() == 0 || sy.length() == 0) return false;

  for (size_t i = 0; i < sx.length(); i++)
    if (!isdigit(sx[i])) return false;
  for (size_t i = 0; i < sy.length(); i++)
    if (!isdigit(sy[i])) return false;

  long ux = sx.toInt();
  long uy = sy.toInt();

  if (ux > LIMIT_X || uy > LIMIT_Y) {
    Serial.print("Out of range. Max: ");
    Serial.print(LIMIT_X);
    Serial.print(", ");
    Serial.println(LIMIT_Y);
    return false;
  }

  x = ux;
  y = uy;
  if (inverted) { x = -x; y = -y; }
  return true;
}

bool parseClick(const String &cmd, String &id)
{
  int comma = cmd.indexOf(',');
  if (comma < 0) return false;

  String head = cmd.substring(0, comma);
  head.trim();
  head.toLowerCase();
  if (head != "click") return false;

  id = cmd.substring(comma + 1);
  id.trim();

  return (id.length() > 0);
}

bool parseClickHere(const String &cmd)
{
  String s = cmd;
  s.trim();
  s.toLowerCase();
  return (s == "click");
}

bool parseReset(const String &cmd)
{
  String s = cmd;
  s.trim();
  s.toLowerCase();
  return (s == "reset");
}

bool parseHome(const String &cmd)
{
  String s = cmd;
  s.trim();
  s.toLowerCase();
  return (s == "home");
}

bool parseTest(const String &cmd, int &minutes)
{
  int comma = cmd.indexOf(',');
  if (comma < 0) return false;

  String head = cmd.substring(0, comma);
  head.trim();
  head.toLowerCase();
  if (head != "test") return false;

  String sm = cmd.substring(comma + 1);
  sm.trim();
  if (sm.length() == 0) return false;
  for (size_t i = 0; i < sm.length(); i++)
    if (!isdigit(sm[i])) return false;

  minutes = sm.toInt();
  return (minutes > 0);
}

int parseServo(const String &cmd, int &outAngle)
{
  String s = cmd;
  s.trim();

  int c1 = s.indexOf(',');
  if (c1 < 0) return 0;

  String head = s.substring(0, c1);
  head.trim();
  head.toLowerCase();
  if (head != "servo") return 0;

  String rest = s.substring(c1 + 1);
  rest.trim();

  int c2 = rest.indexOf(',');

  if (c2 < 0) {
    for (size_t i = 0; i < rest.length(); i++)
      if (!isdigit(rest[i])) return 0;
    outAngle = rest.toInt();
    if (outAngle < 0 || outAngle > 180) return 0;
    return 1;
  }

  String sub = rest.substring(0, c2);
  sub.trim();
  sub.toLowerCase();

  String sa = rest.substring(c2 + 1);
  sa.trim();

  for (size_t i = 0; i < sa.length(); i++)
    if (!isdigit(sa[i])) return 0;

  int angle = sa.toInt();
  if (angle < 0 || angle > 180) return 0;

  outAngle = angle;

  if (sub == "press")   return 2;
  if (sub == "release") return 3;

  return 0;
}

// ---------------------------------------------------------
// setup
// ---------------------------------------------------------
void setup()
{
  Serial.begin(115200);
  Serial.setTxBufferSize(2048);

  randomSeed(esp_random());

  stx.setMaxSpeed(MAX_SPEED);
  stx.setAcceleration(ACCEL);
  sty.setMaxSpeed(MAX_SPEED);
  sty.setAcceleration(ACCEL);

  stx.setCurrentPosition(0);
  sty.setCurrentPosition(0);

  clickServo.setPeriodHertz(50);
  clickServo.attach(SERVO_PIN, 500, 2400);
  clickServo.write(SERVO_RELEASE);

  delay(500);

  xTaskCreatePinnedToCore(
      motorTask, "motors", 4096, NULL, 2, NULL, 1);

  Serial.println("Homing...");
  homing();

  Serial.println("Ready.");
  Serial.println("Commands: x,y | click | click,<id> | click,<seq> | reset | home | test,<min>");
  Serial.println("          servo,<angle> | servo,press,<angle> | servo,release,<angle>");
  Serial.println("  <seq> = digits and {text} e.g. 12{enter}3");

  Serial.print("Limits: X<=0..");
  Serial.print(LIMIT_X);
  Serial.print("  Y<=0..");
  Serial.println(LIMIT_Y);

  Serial.print("Servo: RELEASE=");
  Serial.print(SERVO_RELEASE);
  Serial.print("  PRESS=");
  Serial.println(SERVO_PRESS);

  Serial.print("Keys: ");
  for (int i = 0; i < KEY_COUNT; i++) {
    Serial.print(KEYS[i].id);
    if (i < KEY_COUNT - 1) Serial.print(", ");
  }
  Serial.println();
}

// ---------------------------------------------------------
// loop
// ---------------------------------------------------------
void loop()
{
  while (Serial.available()) {
    char c = Serial.read();

    if (c == '\n' || c == '\r') {
      if (rxBuffer.length() > 0) {
        if (moving) {
          Serial.println("Busy, command ignored");
        } else {
          int servoAngle;
          int servoMode = parseServo(rxBuffer, servoAngle);
          int testMinutes;

          if (servoMode == 1) {
            clickServo.write(servoAngle);
            Serial.print("Servo angle -> ");
            Serial.println(servoAngle);
          } else if (servoMode == 2) {
            SERVO_PRESS = servoAngle;
            Serial.print("SERVO_PRESS -> ");
            Serial.println(SERVO_PRESS);
          } else if (servoMode == 3) {
            SERVO_RELEASE = servoAngle;
            Serial.print("SERVO_RELEASE -> ");
            Serial.println(SERVO_RELEASE);
          } else if (parseTest(rxBuffer, testMinutes)) {
            testRandom(testMinutes);
          } else if (parseReset(rxBuffer)) {
            resetPosition();
          } else if (parseHome(rxBuffer)) {
            homing();
          } else if (parseClickHere(rxBuffer)) {
            Serial.println("Click here");
            vTaskDelay(100);
            doClick();
          } else {
            String keyId;
            if (parseClick(rxBuffer, keyId)) {
              bool hasBrace = keyId.indexOf('{') >= 0;
              bool allDigits = true;
              for (size_t i = 0; i < keyId.length(); i++) {
                if (!isdigit(keyId[i])) { allDigits = false; break; }
              }

              if (hasBrace || (allDigits && keyId.length() > 1)) {
                clickMixed(keyId);
              } else {
                clickKey(keyId);
              }
            } else {
              long tx, ty;
              if (parseXY(rxBuffer, tx, ty)) {
                Serial.print("Move to: ");
                Serial.print(tx);
                Serial.print(", ");
                Serial.println(ty);
                moveTo(tx, ty);
              } else {
                Serial.print("Bad command: ");
                Serial.println(rxBuffer);
              }
            }
          }
        }
        rxBuffer = "";
      }
    } else {
      rxBuffer += c;
      if (rxBuffer.length() > 64) rxBuffer = "";
    }
  }

  vTaskDelay(10);
}