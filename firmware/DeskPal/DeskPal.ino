// ==================================================
// DeskPal：桌邊 AI 夥伴（ESP32 韌體）
// 板子：Woody ESP32 開發輔助板 1.1 + 盛群 ESK-300 實驗板
// 開發板選 ESP32 Dev Module
// ==================================================
//
// 手機 App 透過傳統藍牙序列埠（SPP，和 Serial Bluetooth Terminal 同一種）連進來：
//   1. 手機送 {"type":"hello"}，ESP32 回 register（自我介紹 + 工具清單）
//   2. Claude 要用工具時，手機送 {"type":"call","id":...,"tool":...,"input":{...}}
//   3. ESP32 先檢查範圍、執行，再回 {"type":"result","id":...,"ok":true,"result":{...}}
//   4. 按鍵、遙控器、過熱等事件，ESP32 主動送 {"type":"event",...}
// 每則訊息一行 JSON，以 '\n' 結尾，協定見 docs/protocol.md。
// 不用 App 時，可以在 Serial Bluetooth Terminal 或 USB 序列埠（115200）輸入 help / hello / status / test。
//
// 需要的程式庫：LiquidCrystal、ArduinoJson (v7)、IRremote (v4)（DHT11 自己讀，不用 DHT 程式庫）
// HAS_IR 設成 0 時不需要 IRremote

#include <Arduino.h>
#include <BluetoothSerial.h>
#include <LiquidCrystal.h>
#include <ArduinoJson.h>
#include <Preferences.h>

// ---- 腳位宣告 ----
// 所有模組都要和 ESP32 共地；HC-SR04、LCD 接 5V，其他模組接 3.3V
#define BT_NAME   "DeskPal" // 藍牙名稱（手機配對時看到的名字）

// LCD1602（4-bit）：VSS→GND、VDD→5V、V0→可變電阻中間腳、RW→GND（一定要接地）
//                   D0~D3 不接、A（背光+）→5V、K（背光-）→GND
#define LCD_RS    4
#define LCD_E     16
#define LCD_D4    17
#define LCD_D5    5
#define LCD_D6    18
#define LCD_D7    19

#define DHT_DATA  32        // DHT11 溫濕度（藍色模組，VCC 接 3.3V）
#define Trig      12        // HC-SR04 Trig
#define Echo      13        // HC-SR04 Echo（模組是 5V，建議經 1kΩ/2kΩ 分壓再進 ESP32）
#define Light     33        // 光線（要用 ADC1：藍牙開著時 ADC2 不能用）
#define LED_R     25        // RGB LED（ESK-300 12 號區 JP17）
#define LED_G     26
#define LED_B     27
#define IN1       23        // 馬達控制信號輸入端（ESK-300 1 號區 H 橋）
#define IN2       22        // 馬達控制信號輸入端
#define Buzzer    15        // 蜂鳴器（ESK-300 5 號區）
#define IR_Data   21        // 紅外線接收（ESK-300 9 號區 JP14 Pulse Output）
#define SG90      14        // 伺服馬達（選配，沒接時空著）
#define KEY1      34        // Woody 板上內建按鍵，按下 = 0
#define KEY2      35        // GPIO34~39 只能輸入、沒有內建上拉（板子已有上拉電阻）
#define KEY3      36
#define KEY4      39

// ---- 硬體選項 ----
#define LIGHT_FROM_KNOB   1       // 1 = 用 11 號區 VR 的 JP16 代替光敏電阻；接真的光敏電阻改成 0（也是接 33）
#define LIGHT_INVERT      0       // 光敏電阻越亮讀值越小就設 1
#define RGB_COMMON_ANODE  0       // 板子標 High Active（給 HIGH 才亮）= 0；Low Active（共陽極）= 1
#ifndef HAS_SERVO
#define HAS_SERVO         0       // 有接 SG90 才改成 1，沒接的功能不會告訴 AI
#endif
#ifndef HAS_IR
#define HAS_IR            1       // 沒接紅外線接收器改成 0
#endif

// 遙控器按鍵碼（NEC 格式的 command），這是常見 21 鍵小遙控器的值
// 按鍵沒反應時，看手機或序列埠印出的 "IR 0x??"，把值填到這裡
#define IR_KEY_1          0x0C    // 同 K1
#define IR_KEY_2          0x18    // 同 K2
#define IR_KEY_3          0x5E    // 同 K3
#define IR_KEY_0          0x16    // 同 K4：本地停止

// ---- 安全規則 ----
#define OVERHEAT_DEFAULT  35.0    // 預設過熱門檻（°C），AI 可在 28~45 之間調整
#define OVERHEAT_MIN      28.0
#define OVERHEAT_MAX      45.0
#define OVERHEAT_HYST     2.0     // 降到門檻 - 2°C 才解除，避免一直開開關關
#define FAN_MAX_SECONDS   600     // AI 開風扇最多 10 分鐘就自動關
#define FAN_DEFAULT_SEC   180
#define FAN_PWM_HZ        5000    // 風扇 PWM 頻率（調速用）
#define TONE_MAX_MS       8000    // play_tones 一次最多播幾毫秒（播放時主迴圈會停住）
#define TONE_MAX_NOTES    64
#define SERVO_MIN_ANGLE   10      // 伺服角度限制，不轉到極限以保護齒輪
#define SERVO_MAX_ANGLE   170

// ---- 時間設定（毫秒）----
#define DHT_PERIOD_MS     2000    // DHT11 模組讀太快（1 秒）會整筆失敗，2 秒最穩
#define DIST_PERIOD_MS    500
#define TELEMETRY_MS      1000    // 多久回報一次感測值給手機
#define LCD_MSG_DEFAULT_S 15      // AI 寫到 LCD 的訊息預設顯示幾秒
#define APPROACH_CM       50      // 有人靠近的距離（cm）
#define APPROACH_COOLDOWN 60000   // 靠近事件最少間隔 60 秒，避免一直呼叫 AI
#define LCD_REINIT_MS     60000   // 每隔多久重新初始化 LCD 一次（雜訊讓畫面亂掉時能自己恢復）
#define WATCH_MIN_MS      15000   // 同一個監看最少隔 15 秒才再通知 AI

#if HAS_IR
#define DECODE_NEC                // 只解 NEC 格式（一般小遙控器），程式比較小
#include <IRremote.hpp>
#endif
#include "faces.h"
#include "device_info.h"

#if !defined(CONFIG_BT_ENABLED) || !defined(CONFIG_BLUEDROID_ENABLED)
#error "藍牙沒有開啟：開發板請選 ESP32 Dev Module"
#endif

// ---- 物件 ----
BluetoothSerial SerialBT;
LiquidCrystal lcd(LCD_RS, LCD_E, LCD_D4, LCD_D5, LCD_D6, LCD_D7);
Preferences prefs;

// ---- 感測值 ----
float tempC = NAN, humidity = NAN;
int lightPct = 0;
int distanceCm = -1;
float overheatThreshold = OVERHEAT_DEFAULT;
bool overheat = false;
bool alarmMuted = false;

// ---- 風扇 ----
int fanMode = 0;                  // 0 停、1 正轉、-1 反轉
int fanSpeed = 100;               // 轉速 %（PWM 工作週期）
unsigned long fanUntil = 0;       // 0 = 不會自動停
bool fanByAuto = false;           // 是不是過熱保護開的

// ---- 溫控風扇（set_auto_fan）----
bool autoFan = false;             // 有沒有開溫控
float autoOnC = 0, autoOffC = 0;  // 溫度到 autoOnC 以上開風扇，低於 autoOffC 關
bool fanByThermo = false;         // 現在轉的風扇是不是溫控開的
bool autoAlarm = false;           // 溫控開風扇的期間要不要同時閃紅燈、叫

// ---- 監看（set_watch）----
// 數值跨過門檻時通知 AI，要做什麼由 AI 照使用者的規則決定
enum { W_TEMP, W_HUM, W_LIGHT, W_DIST, W_COUNT };
const char* const W_NAMES[W_COUNT] = { "temp_c", "humidity", "light_pct", "distance_cm" };
const char* const W_LABEL[W_COUNT] = { "溫度", "濕度", "亮度", "距離" };
const char* const W_UNIT[W_COUNT] = { "°C", "%", "%", "cm" };
struct Watch {
  bool on;
  float threshold;
  bool above;                     // 上次通知 AI 時，數值是不是在門檻以上
  unsigned long lastSent;         // 0 = 還沒通知過
};
Watch watches[W_COUNT];
bool aiBusy = false;              // AI 正在聽或正在回答，這時送事件會被 App 略過
unsigned long aiBusySince = 0;
bool buzzLoop = false;            // play_sound loop：持續每秒叫一聲
unsigned long dhtOk = 0, dhtFail = 0;   // DHT11 讀取成功／失敗次數（序列埠 status 會印）

// ---- RGB ----
enum LightEffect { FX_SOLID, FX_BREATHE, FX_BLINK, FX_RAINBOW };
uint8_t lightR = 0, lightG = 0, lightB = 0;
LightEffect lightFx = FX_SOLID;

// ---- LCD ----
int curFace = -1;
bool lcdMessage = false;          // true = 正在顯示 AI 的訊息，false = 待機畫面
bool thinkingShown = false;
unsigned long msgUntil = 0;
String msgLine1, msgLine2;
int scrollPos = 0;
int msgFace = 0;                  // 訊息畫面的表情（重新初始化後重畫用）
bool rawMode = false;             // true = 正在顯示 draw_lcd 的整個畫面
uint8_t rawRow0[16], rawRow1[16];
unsigned long lcdReinitAt = 0;    // 不是 0 = 到這個時間要重新初始化 LCD

// ---- 連線與事件 ----
bool btConnected = false;
bool personNear = false;
int nearCount = 0, farCount = 0;
unsigned long lastApproachEvent = 0;

// LEDC 通道：2.x 版核心要自己指定，3.x 版會自動分配（通道 0 留給 tone()）
enum { CH_RED = 2, CH_GREEN = 3, CH_BLUE = 4, CH_SERVO = 6, CH_IN1 = 8, CH_IN2 = 9 };

// ---- PWM：同時支援 Arduino-ESP32 2.x 和 3.x ----
void pwmAttach(uint8_t pin, uint8_t ch, uint32_t freq, uint8_t bits) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(pin, freq, bits);
#else
  ledcSetup(ch, freq, bits);
  ledcAttachPin(pin, ch);
#endif
}

void pwmWrite(uint8_t pin, uint8_t ch, uint32_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(pin, duty);
#else
  ledcWrite(ch, duty);
#endif
}

// ---- 輸出裝置 ----
void writeRGB(uint8_t r, uint8_t g, uint8_t b) {
#if RGB_COMMON_ANODE
  r = 255 - r; g = 255 - g; b = 255 - b;   // 共陽極：數值越小越亮
#endif
  pwmWrite(LED_R, CH_RED, r);
  pwmWrite(LED_G, CH_GREEN, g);
  pwmWrite(LED_B, CH_BLUE, b);
}

// mode：1 正轉、-1 反轉、0 停；pct 是轉速 %（本地規則開的風扇都用 100）
void applyFan(int mode, int pct = 100) {
  if (mode != fanMode) lcdReinitAt = (millis() + 300) | 1;   // 馬達啟動/停止的雜訊可能弄亂 LCD，稍後重新初始化
  fanMode = mode;
  fanSpeed = mode == 0 ? 0 : constrain(pct, 1, 100);
  uint32_t duty = (uint32_t)fanSpeed * 255 / 100;   // 255 = 全速
  pwmWrite(IN1, CH_IN1, mode == 1 ? duty : 0);
  pwmWrite(IN2, CH_IN2, mode == -1 ? duty : 0);
}

#if HAS_SERVO
void servoAngle(int angle) {
  angle = constrain(angle, SERVO_MIN_ANGLE, SERVO_MAX_ANGLE);
  uint32_t us = 500 + (uint32_t)angle * 2000 / 180;   // 0.5ms~2.5ms
  pwmWrite(SG90, CH_SERVO, us * 65535UL / 20000UL);
}
#endif

void note(unsigned int freq, unsigned long ms) {
  tone(Buzzer, freq);
  delay(ms);
  noTone(Buzzer);
}

// ---- LCD ----
void drawFace(int face) {
  if (face < 0 || face >= FACE_COUNT) face = FACE_NEUTRAL;
  if (face != curFace) {
    for (int i = 0; i < 4; i++) lcd.createChar(i, (uint8_t*)FACE_GLYPHS[face][i]);
    curFace = face;
  }
  lcd.setCursor(0, 0);              // 上半張臉
  lcd.write(byte(0));
  lcd.write(byte(1));
  lcd.setCursor(0, 1);              // 下半張臉
  lcd.write(byte(2));
  lcd.write(byte(3));
}

// 文字區在第 3~15 欄，共 13 格
void printArea(int row, const String& s) {
  char buf[14];
  for (int i = 0; i < 13; i++) buf[i] = i < (int)s.length() ? s[i] : ' ';
  buf[13] = 0;
  lcd.setCursor(3, row);
  lcd.print(buf);
}

// 只留下 LCD 顯示得出來的英數符號（中文會被拿掉）
String asciiOnly(const char* s, size_t maxLen) {
  String out;
  for (const char* p = s; *p && out.length() < maxLen; p++) {
    if (*p >= 0x20 && *p <= 0x7E) out += *p;
  }
  return out;
}

void showMessage(int face, const String& l1, const String& l2, unsigned long seconds) {
  lcdMessage = true;
  thinkingShown = false;
  rawMode = false;
  msgFace = face;
  msgLine1 = l1;
  msgLine2 = l2;
  scrollPos = 0;
  msgUntil = millis() + seconds * 1000UL;
  drawFace(face);
  printArea(0, msgLine1);
  printArea(1, msgLine2);
}

// 把一行文字轉成 LCD 字元碼（最多 16 格）：
//   {0}~{7} = 自訂字元（CGRAM）、{xHH} = 字元 ROM 裡的任一碼（例如 {xDF} 是 °）、其他照 ASCII
// 回傳 "" 代表成功，否則是錯誤訊息
String lcdCells(const char* s, uint8_t* cells) {
  int n = 0;
  for (int i = 0; i < 16; i++) cells[i] = ' ';
  for (const char* p = s; *p; ) {
    if (n >= 16) return "一行最多 16 格";
    if (p[0] == '{' && p[1] >= '0' && p[1] <= '7' && p[2] == '}') {
      cells[n++] = p[1] - '0';
      p += 3;
    } else if (p[0] == '{' && p[1] == 'x' && isxdigit(p[2]) && isxdigit(p[3]) && p[4] == '}') {
      char hex[3] = { p[2], p[3], 0 };
      uint8_t c = strtol(hex, nullptr, 16);
      if (c < 0x10) return "{xHH} 要 10~FF；自訂字元請用 {0}~{7}";
      cells[n++] = c;
      p += 5;
    } else if (*p >= 0x20 && *p <= 0x7E) {
      cells[n++] = *p++;
    } else {
      return "只能用 ASCII、{0}~{7}、{xHH}（不能直接放中文）";
    }
  }
  return "";
}

// 整個 16x2 畫面交給 AI 畫（表情的字形會被蓋掉，回待機畫面時再載入）
void showRaw(const uint8_t* row0, const uint8_t* row1, unsigned long seconds) {
  lcdMessage = true;
  thinkingShown = false;
  msgLine1 = "";
  msgLine2 = "";                    // 不捲動
  rawMode = true;
  memcpy(rawRow0, row0, 16);
  memcpy(rawRow1, row1, 16);
  msgUntil = millis() + seconds * 1000UL;
  lcd.setCursor(0, 0);
  for (int i = 0; i < 16; i++) lcd.write(row0[i]);
  lcd.setCursor(0, 1);
  for (int i = 0; i < 16; i++) lcd.write(row1[i]);
}

void drawIdle() {
  int face = !btConnected ? FACE_SLEEPY : overheat ? FACE_HOT : FACE_NEUTRAL;
  drawFace(face);
  char l1[20], l2[20];
  if (isnan(tempC)) snprintf(l1, sizeof l1, "--.-C  --%%");
  else snprintf(l1, sizeof l1, "%.1fC  %d%%", tempC, (int)humidity);
  if (overheat) snprintf(l2, sizeof l2, "HOT! Fan ON");
  else if (btConnected) snprintf(l2, sizeof l2, "Light %d%%", lightPct);
  else snprintf(l2, sizeof l2, "BT: %s", BT_NAME);
  printArea(0, l1);
  printArea(1, l2);
}

// 重新初始化 LCD 並重畫目前的畫面：雜訊讓 4-bit 介面錯位時，畫面會變亂碼，重新初始化就會恢復
void lcdReinit() {
  lcd.begin(16, 2);
  curFace = -1;                     // 表情字形重新載入
  if (!lcdMessage) {
    drawIdle();
  } else if (rawMode) {             // 自訂字元存在 CGRAM，初始化不會清掉
    lcd.setCursor(0, 0);
    for (int i = 0; i < 16; i++) lcd.write(rawRow0[i]);
    lcd.setCursor(0, 1);
    for (int i = 0; i < 16; i++) lcd.write(rawRow1[i]);
  } else {
    drawFace(msgFace);
    printArea(0, msgLine1);
    printArea(1, msgLine2);
  }
}

void updateLcd() {
  static unsigned long lastIdle = 0, lastScroll = 0, lastReinit = 0;
  unsigned long now = millis();
  if ((lcdReinitAt && (long)(now - lcdReinitAt) >= 0) || now - lastReinit >= LCD_REINIT_MS) {
    lcdReinitAt = 0;
    lastReinit = now;
    lcdReinit();
  }
  if (lcdMessage && (long)(now - msgUntil) >= 0) {
    lcdMessage = false;
    thinkingShown = false;
  }
  if (!lcdMessage) {
    if (now - lastIdle >= 1000) { lastIdle = now; drawIdle(); }
    return;
  }
  // 第二行超過 13 字就捲動
  if (msgLine2.length() > 13 && now - lastScroll >= 400) {
    lastScroll = now;
    String ring = msgLine2 + "   ";
    String view;
    for (int i = 0; i < 13; i++) view += ring[(scrollPos + i) % ring.length()];
    printArea(1, view);
    scrollPos = (scrollPos + 1) % ring.length();
  }
}

// ---- 送訊息給手機 ----
// 同時印到 USB 序列埠方便除錯
// 先組成一整個字串再一次寫出去：直接 serializeJson 到 SerialBT 會一個字元送一個封包，
// 幾 KB 的自我介紹要來回幾千次，手機要等很久才連上
void sendJson(JsonDocument& doc) {
  String out;                                    // 整包 JSON
  out.reserve(measureJson(doc) + 1);             // 一次配好記憶體
  serializeJson(doc, out);
  out += '\n';                                   // 一行一則訊息
  if (btConnected) {
    SerialBT.write((const uint8_t*)out.c_str(), out.length());  // 程式庫自己切塊送
  }
  Serial.print(out);
}

void sendRegister() {
  JsonDocument doc;
  deserializeJson(doc, REGISTER_JSON);
  doc["guide"] = buildGuide();
  // 拿掉沒接的選配硬體對應的工具，Claude 就不會去叫它
  JsonArray tools = doc["tools"];
  for (size_t i = 0; i < tools.size(); ) {
    String name = tools[i]["name"] | "";
    bool missing = false;
#if !HAS_SERVO
    if (name == "move_servo") missing = true;
#endif
    if (missing) tools.remove(i);
    else i++;
  }
  sendJson(doc);
}

// text 有寫的事件，App 會轉給 Claude；沒寫的只顯示在 App 的紀錄裡
void sendEvent(const char* name, const char* text, const char* detail = nullptr) {
  JsonDocument doc;
  doc["type"] = "event";
  doc["event"] = name;
  if (text) doc["text"] = text;
  if (detail) doc["detail"] = detail;
  sendJson(doc);
}

const char* fanName() {
  return fanMode == 1 ? "forward" : fanMode == -1 ? "reverse" : "off";
}

void fillSensors(JsonObject out) {
  if (isnan(tempC)) out["temp_c"] = nullptr;
  else out["temp_c"] = roundf(tempC * 10) / 10.0;
  if (isnan(humidity)) out["humidity"] = nullptr;
  else out["humidity"] = (int)humidity;
  out["light_pct"] = lightPct;
  out["distance_cm"] = distanceCm;
  out["fan"] = fanName();
  if (fanMode != 0) out["fan_speed"] = fanSpeed;
  if (fanMode != 0 && fanUntil)
    out["fan_seconds_left"] = (long)(fanUntil - millis()) / 1000;
  out["overheat"] = overheat;
  out["threshold_c"] = overheatThreshold;
  if (autoFan) {
    out["auto_fan_on_c"] = autoOnC;
    out["auto_fan_off_c"] = autoOffC;
    out["auto_fan_alarm"] = autoAlarm;
  }
  for (int i = 0; i < W_COUNT; i++)
    if (watches[i].on) out["watches"][W_NAMES[i]] = watches[i].threshold;
}

void sendTelemetry() {
  JsonDocument doc;
  fillSensors(doc.to<JsonObject>());
  doc["type"] = "telemetry";
  sendJson(doc);
}

// ---- 記憶：存在 Flash，斷電不會不見 ----
void loadMemory(JsonDocument& mem) {
  String s = prefs.getString("mem", "{}");
  if (deserializeJson(mem, s) || !mem.is<JsonObject>()) mem.to<JsonObject>();
}

bool saveMemory(JsonDocument& mem) {
  String s;
  serializeJson(mem, s);
  if (s.length() > 1500) return false;
  prefs.putString("mem", s);
  return true;
}

// ---- 工具：Claude 透過手機呼叫的功能 ----
// 回傳 "" 代表成功，否則是錯誤訊息
String runTool(const String& tool, JsonObject in, JsonObject out) {
  if (tool == "read_sensors") {
    fillSensors(out);
    return "";
  }

  if (tool == "set_light") {
    if (!in["r"].is<int>() || !in["g"].is<int>() || !in["b"].is<int>())
      return "r, g, b 都要是 0~255 的整數";
    lightR = constrain(in["r"].as<int>(), 0, 255);
    lightG = constrain(in["g"].as<int>(), 0, 255);
    lightB = constrain(in["b"].as<int>(), 0, 255);
    String fx = in["effect"] | "solid";
    lightFx = fx == "breathe" ? FX_BREATHE : fx == "blink" ? FX_BLINK
            : fx == "rainbow" ? FX_RAINBOW : FX_SOLID;
    out["r"] = lightR; out["g"] = lightG; out["b"] = lightB;
    out["effect"] = fx;
    if (overheat) out["note"] = "過熱中，燈會先閃紅色，降溫後才顯示這個顏色";
    return "";
  }

  if (tool == "set_fan") {
    String mode = in["mode"] | "";
    int m = mode == "forward" ? 1 : mode == "reverse" ? -1 : mode == "off" ? 0 : 99;
    if (m == 99) return "mode 只能是 forward / reverse / off";
    if (overheat && m != 1) {
      out["temp_c"] = tempC;
      return "過熱保護中，溫度降到門檻以下前不能關風扇或反轉";
    }
    int sec = in["seconds"] | FAN_DEFAULT_SEC;
    if (sec < 1 || sec > FAN_MAX_SECONDS) {
      sec = constrain(sec, 1, FAN_MAX_SECONDS);
      out["note"] = "seconds 超出 1~600，已自動調整";
    }
    int pct = in["speed"] | 100;
    if (pct < 1 || pct > 100) return "speed 要在 1~100 之間";
    applyFan(m, pct);
    fanByAuto = false;
    fanByThermo = false;
    fanUntil = m == 0 ? 0 : millis() + (unsigned long)sec * 1000UL;
    out["fan"] = fanName();
    if (m != 0) out["speed"] = fanSpeed;
    if (m != 0) out["auto_off_in_s"] = sec;
    if (m == 0 && autoFan && tempC >= autoOnC)
      out["note"] = "溫控風扇開著而且溫度還在設定值以上，風扇馬上會再自動開；要停請先用 set_auto_fan 取消溫控";
    return "";
  }

  if (tool == "set_watch") {
    String sensor = in["sensor"] | "";
    if (!in["enabled"].is<bool>()) return "enabled 要是 true 或 false";
    bool en = in["enabled"];
    if (sensor == "all") {
      if (en) return "sensor 給 all 只能搭配 enabled=false（取消全部監看）";
      for (int k = 0; k < W_COUNT; k++) watches[k].on = false;
      out["cleared"] = "all";
      return "";
    }
    int i = -1;
    for (int k = 0; k < W_COUNT; k++) if (sensor == W_NAMES[k]) i = k;
    if (i < 0) return "sensor 只能是 temp_c / humidity / light_pct / distance_cm / all";
    if (!en) {
      watches[i].on = false;
      out["cleared"] = sensor;
      return "";
    }
    if (!in["threshold"].is<float>()) return "要監看請給 threshold（門檻數值）";
    float v = watchValue(i);
    Watch& w = watches[i];
    w.on = true;
    w.threshold = in["threshold"];
    w.above = !isnan(v) && v >= w.threshold;
    w.lastSent = 0;
    out["sensor"] = sensor;
    out["threshold"] = w.threshold;
    if (isnan(v)) out["now"] = nullptr;
    else out["now"] = roundf(v * 10) / 10.0;
    out["state"] = w.above ? "at_or_above" : "below";
    return "";
  }

  if (tool == "set_auto_fan") {
    if (!in["enabled"].is<bool>()) return "enabled 要是 true 或 false";
    if (!in["enabled"].as<bool>()) {
      autoFan = false;
      prefs.putBool("af", false);
      if (fanByThermo) { applyFan(0); fanByThermo = false; }
      out["auto_fan"] = false;
      out["fan"] = fanName();
      return "";
    }
    // 已經開著溫控時，沒給的欄位沿用原本的設定
    float on = in["on_c"] | (autoFan ? autoOnC : NAN);
    if (isnan(on)) return "要開溫控請給 on_c（幾度以上開風扇）";
    float off = in["off_c"] | (in["on_c"].is<float>() ? on : autoOffC);
    bool alarm = in["alarm"] | (autoFan ? autoAlarm : false);
    if (on < 15 || on > 45) return "on_c 只能在 15~45°C 之間";
    if (off > on || off < on - 10) return "off_c 不能比 on_c 高，也不能低超過 10 度";
    autoFan = true;
    autoOnC = on;
    autoOffC = off;
    autoAlarm = alarm;
    prefs.putBool("af", true);
    prefs.putBool("afAl", alarm);
    prefs.putFloat("afOn", on);
    prefs.putFloat("afOff", off);
    checkAutoFan();               // 馬上套用一次，不用等下一次量溫度
    out["auto_fan"] = true;
    out["on_c"] = on;
    out["off_c"] = off;
    out["alarm"] = alarm;
    out["fan"] = fanName();
    if (overheat) out["note"] = "過熱保護中，風扇先由過熱保護控制";
    else if (on >= overheatThreshold)
      out["note"] = "on_c 沒有低於過熱門檻，到這個溫度會先觸發過熱警報（會叫）；可以用 set_alarm_threshold 把門檻調高";
    return "";
  }

#if HAS_SERVO
  if (tool == "move_servo") {
    String g = in["gesture"] | "";
    if (g == "nod") {
      for (int i = 0; i < 2; i++) { servoAngle(60); delay(250); servoAngle(120); delay(250); }
      servoAngle(90);
    } else if (g == "shake") {
      for (int i = 0; i < 3; i++) { servoAngle(40); delay(200); servoAngle(140); delay(200); }
      servoAngle(90);
    } else if (g == "wave") {
      for (int i = 0; i < 2; i++) { servoAngle(SERVO_MIN_ANGLE); delay(400); servoAngle(SERVO_MAX_ANGLE); delay(400); }
      servoAngle(90);
    } else if (g == "center") {
      servoAngle(90);
    } else if (in["angle"].is<int>()) {
      int a = in["angle"];
      if (a < SERVO_MIN_ANGLE || a > SERVO_MAX_ANGLE) return "angle 要在 10~170 度之間";
      servoAngle(a);
      out["angle"] = a;
      return "";
    } else {
      return "請給 gesture（nod/shake/wave/center）或 angle";
    }
    out["gesture"] = g;
    return "";
  }
#endif

  if (tool == "play_sound") {
    String p = in["pattern"] | "";
    if (p == "beep") note(1000, 120);
    else if (p == "double") { note(1000, 100); delay(80); note(1000, 100); }
    else if (p == "success") { note(784, 100); note(988, 100); note(1319, 180); }
    else if (p == "error") { note(659, 150); note(440, 250); }
    else if (p == "alert") { for (int i = 0; i < 3; i++) { note(2000, 120); delay(100); } }
    else if (p == "melody") {
      const int mel[] = { 523, 587, 659, 523, 659, 784 };
      for (int f : mel) { note(f, 140); delay(30); }
    } else if (p == "loop") buzzLoop = true;
    else if (p == "stop") { buzzLoop = false; noTone(Buzzer); }
    else return "pattern 只能是 beep/double/success/error/alert/melody/loop/stop";
    out["pattern"] = p;
    return "";
  }

  if (tool == "show_on_lcd") {
    String faceName = in["face"] | "neutral";
    int face = -1;
    for (int i = 0; i < FACE_COUNT; i++) if (faceName == FACE_NAMES[i]) face = i;
    if (face < 0) return "沒有這個表情：" + faceName;
    const char* l1raw = in["line1"] | "";
    const char* l2raw = in["line2"] | "";
    String l1 = asciiOnly(l1raw, 13);
    String l2 = asciiOnly(l2raw, 40);
    int sec = constrain((int)(in["seconds"] | LCD_MSG_DEFAULT_S), 3, 120);
    showMessage(face, l1, l2, sec);
    out["line1"] = l1;
    out["line2"] = l2;
    if (l1.length() < strlen(l1raw) || l2.length() < strlen(l2raw))
      out["note"] = "有非英文字元或超過長度的部分被拿掉了";
    return "";
  }

  if (tool == "draw_lcd") {
    JsonArray glyphs = in["glyphs"];
    if (glyphs.size() > 8) return "自訂字元最多 8 個（slot 0~7）";
    for (JsonObject g : glyphs) {           // 先全部檢查，有錯就不動畫面
      int slot = g["slot"] | -1;
      JsonArray rows = g["rows"];
      if (slot < 0 || slot > 7) return "slot 要是 0~7";
      if (rows.size() != 8) return "每個自訂字元的 rows 要剛好 8 個數字（由上到下）";
      for (JsonVariant r : rows)
        if (!r.is<int>() || r.as<int>() < 0 || r.as<int>() > 31) return "rows 每個數字要是 0~31（5 個像素，最左邊是 16）";
    }
    uint8_t row0[16], row1[16];
    String err = lcdCells(in["line1"] | "", row0);
    if (err.length()) return "line1：" + err;
    err = lcdCells(in["line2"] | "", row1);
    if (err.length()) return "line2：" + err;
    for (JsonObject g : glyphs) {
      uint8_t bits[8];
      for (int i = 0; i < 8; i++) bits[i] = g["rows"][i].as<int>();
      lcd.createChar(g["slot"].as<int>(), bits);
    }
    curFace = -1;                           // 表情字形被蓋掉了，下次畫臉要重新載入
    int sec = constrain((int)(in["seconds"] | 30), 3, 120);
    showRaw(row0, row1, sec);
    out["glyphs"] = glyphs.size();
    out["seconds"] = sec;
    return "";
  }

  if (tool == "play_tones") {
    JsonArray notes = in["notes"];
    if (notes.size() == 0) return "notes 不能是空的";
    if (notes.size() > TONE_MAX_NOTES) return "notes 最多 64 個";
    long total = 0;
    for (JsonArray n : notes) {             // 先檢查，再播
      int f = n[0] | -1, ms = n[1] | -1;
      if (n.size() != 2 || f < 0 || f > 10000 || (f > 0 && f < 20)) return "每個音是 [頻率Hz, 毫秒]，頻率 0（休止）或 20~10000";
      if (ms < 10 || ms > 2000) return "每個音的毫秒要 10~2000";
      total += ms;
    }
    if (total > TONE_MAX_MS) return "總長最多 8000 毫秒，請分段播";
    buzzLoop = false;
    for (JsonArray n : notes) {
      int f = n[0], ms = n[1];
      if (f == 0) { noTone(Buzzer); delay(ms); }
      else note(f, ms);
    }
    out["notes"] = notes.size();
    out["ms"] = total;
    return "";
  }

  if (tool == "remember") {
    String key = in["key"] | "";
    String value = in["value"] | "";
    if (key.length() == 0 || key.length() > 24) return "key 長度要 1~24";
    if (value.length() == 0 || value.length() > 240) return "value 不能是空的，也不能太長";
    JsonDocument mem;
    loadMemory(mem);
    if (!mem[key].is<const char*>() && mem.as<JsonObject>().size() >= 20)
      return "記憶已經 20 筆滿了，請先 forget 一筆";
    mem[key] = value;
    if (!saveMemory(mem)) return "記憶空間不夠了，請先 forget 一些";
    out["saved"] = key;
    return "";
  }

  if (tool == "forget") {
    String key = in["key"] | "";
    JsonDocument mem;
    loadMemory(mem);
    if (!mem[key].is<const char*>()) return "沒有這筆記憶：" + key;
    mem.remove(key);
    saveMemory(mem);
    out["removed"] = key;
    return "";
  }

  if (tool == "recall") {
    JsonDocument mem;
    loadMemory(mem);
    out["memory"] = mem.as<JsonObject>();
    return "";
  }

  if (tool == "set_alarm_threshold") {
    if (!in["temp_c"].is<float>()) return "temp_c 要是數字";
    float t = in["temp_c"];
    if (t < OVERHEAT_MIN || t > OVERHEAT_MAX) return "門檻只能在 28~45°C 之間";
    overheatThreshold = t;
    prefs.putFloat("thr", t);
    out["threshold_c"] = t;
    return "";
  }

  return "沒有這個工具：" + tool;
}

// ---- 收到一行指令 ----
void printHelp() {
  const char* msg =
    "DeskPal 指令：\n"
    "  hello  回傳自我介紹與工具清單（JSON）\n"
    "  status 回傳感測值\n"
    "  test   自我測試：燈、聲音、伺服、表情\n"
    "  也可以直接送 JSON，例如：\n"
    "  {\"type\":\"call\",\"id\":\"1\",\"tool\":\"set_light\",\"input\":{\"r\":0,\"g\":0,\"b\":255}}\n";
  if (btConnected) SerialBT.print(msg);
  Serial.print(msg);
}

void selfTest() {
  showMessage(FACE_HAPPY, "Self test", "RGB/buzzer/LCD", 10);
  writeRGB(255, 0, 0);              // 紅
  delay(300);
  writeRGB(0, 255, 0);              // 綠
  delay(300);
  writeRGB(0, 0, 255);              // 藍
  delay(300);
  writeRGB(0, 0, 0);
  note(1000, 100);
#if HAS_SERVO
  servoAngle(60);
  delay(300);
  servoAngle(120);
  delay(300);
  servoAngle(90);
#endif
  for (int f = 0; f < FACE_COUNT; f++) {
    showMessage(f, FACE_NAMES[f], "", 3);
    delay(500);
  }
  lcdMessage = false;
}

void handleLine(String line) {
  line.trim();
  if (line.length() == 0) return;

  if (line[0] != '{') {          // 給人打的簡單文字指令
    line.toLowerCase();
    if (line == "hello") sendRegister();
    else if (line == "status") {
      sendTelemetry();
      Serial.printf("DHT ok %lu / fail %lu\n", dhtOk, dhtFail);
    }
    else if (line == "test") selfTest();
    else printHelp();
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, line)) {
    JsonDocument err;
    err["type"] = "error";
    err["error"] = "JSON 格式錯誤";
    sendJson(err);
    return;
  }
  String type = doc["type"] | "";

  if (type == "hello") {
    sendRegister();
  } else if (type == "ping") {
    JsonDocument pong;
    pong["type"] = "pong";
    sendJson(pong);
  } else if (type == "ai_state") {
    String st = doc["state"] | "";
    aiBusy = st == "thinking" || st == "listening";
    aiBusySince = millis();
    if (st == "thinking") {
      showMessage(FACE_THINK, "Thinking...", "", 60);
      thinkingShown = true;
    } else if (st == "listening") {
      showMessage(FACE_SURPRISED, "Listening...", "", 30);
      thinkingShown = true;
    } else if (thinkingShown) {     // idle：只收掉思考中的畫面，不蓋掉 AI 寫的字
      lcdMessage = false;
      thinkingShown = false;
    }
  } else if (type == "call") {
    JsonDocument res;
    res["type"] = "result";
    res["id"] = doc["id"];
    JsonObject out = res["result"].to<JsonObject>();
    String tool = doc["tool"] | "";
    JsonObject in = doc["input"].as<JsonObject>();
    String err = runTool(tool, in, out);
    res["ok"] = err.length() == 0;
    if (err.length()) res["error"] = err;
    sendJson(res);
  }
}

void readLines(Stream& s, String& buf) {
  while (s.available()) {
    char c = s.read();
    if (c == '\n') { handleLine(buf); buf = ""; }
    else if (c != '\r' && buf.length() < 2048) buf += c;
  }
}

// ---- 感測與本地規則 ----
int readDistance() {
  digitalWrite(Trig, LOW);
  delayMicroseconds(2);
  digitalWrite(Trig, HIGH);         // 送 10 微秒的觸發脈衝
  delayMicroseconds(10);
  digitalWrite(Trig, LOW);
  unsigned long us = pulseIn(Echo, HIGH, 25000);  // 超過約 4 公尺就放棄
  return us == 0 ? -1 : (int)(us / 58);
}

void checkOverheat() {
  if (isnan(tempC)) return;
  if (!overheat && tempC >= overheatThreshold) {
    overheat = true;
    alarmMuted = false;
    applyFan(1);
    fanByAuto = true;
    fanByThermo = false;
    fanUntil = 0;
    char text[120];
    snprintf(text, sizeof text,
             "溫度 %.1f°C 超過過熱門檻 %.1f°C，裝置已自動開風扇並發出警報（按 K4 可靜音）",
             tempC, overheatThreshold);
    sendEvent("overheat", text);
  } else if (overheat && tempC <= overheatThreshold - OVERHEAT_HYST) {
    overheat = false;
    noTone(Buzzer);
    if (fanByAuto) { applyFan(0); fanByAuto = false; }
    sendEvent("overheat_clear", nullptr, "溫度恢復正常，自動關閉風扇");
  }
}

// 監看用的讀值；還沒有讀值時是 NAN。距離 -1（前面沒東西）當成很遠
float watchValue(int i) {
  switch (i) {
    case W_TEMP: return tempC;
    case W_HUM: return humidity;
    case W_LIGHT: return lightPct;
    default: return distanceCm < 0 ? 9999 : distanceCm;
  }
}

// 數值跨過門檻就送一則有 text 的事件，App 會轉給 Claude 處理
void checkWatches() {
  unsigned long now = millis();
  if (aiBusy && now - aiBusySince > 60000) aiBusy = false;   // App 一直沒回報忙完，不要永遠卡住
  if (!btConnected || aiBusy) return;                        // 等連上、等 AI 忙完再通知，事件才不會被丟掉
  for (int i = 0; i < W_COUNT; i++) {
    Watch& w = watches[i];
    float v = watchValue(i);
    if (!w.on || isnan(v)) continue;
    bool above = v >= w.threshold;
    if (above == w.above) continue;
    if (w.lastSent && now - w.lastSent < WATCH_MIN_MS) continue;
    w.above = above;
    w.lastSent = now ? now : 1;
    char text[120];
    if (i == W_DIST && distanceCm < 0)
      snprintf(text, sizeof text, "監看：距離偵測不到東西了，已經在 %g cm 以上", w.threshold);
    else
      snprintf(text, sizeof text, above ? "監看：%s現在 %.1f%s，已經到 %g%s 以上" : "監看：%s現在 %.1f%s，已經低於 %g%s",
               W_LABEL[i], v, W_UNIT[i], w.threshold, W_UNIT[i]);
    sendEvent("watch", text);
    aiBusy = true;                // 一次只送一則，等 AI 處理完再送下一則
    aiBusySince = now;
    return;
  }
}

// 溫控風扇：裝置自己開關，不會呼叫 AI（autoAlarm 開著時，閃燈和叫在 updateLight / updateAlarm）
void checkAutoFan() {
  if (!autoFan || overheat || isnan(tempC)) return;
  if (fanMode == 0 && tempC >= autoOnC) {
    applyFan(1);
    fanUntil = 0;
    fanByThermo = true;
    sendEvent("auto_fan", nullptr, "溫控：溫度到了，開風扇");
  } else if (fanByThermo && tempC < autoOffC) {
    applyFan(0);
    fanByThermo = false;
    sendEvent("auto_fan", nullptr, "溫控：溫度降下來了，關風扇");
  }
}

// ---- DHT11：自己讀，每一段都用 micros() 限時 ----
// 程式庫用「迴圈次數」當逾時，線路卡住或 CPU 被藍牙寫 Flash 卡住時，
// 關中斷的時間會拉長到觸發 Interrupt WDT 而重開機；這裡整次最多約 8 毫秒
static portMUX_TYPE dhtMux = portMUX_INITIALIZER_UNLOCKED;

// 等資料線變成 level，最多等 us 微秒；回傳等了多久，逾時回傳 -1
static inline int dhtWait(int level, uint32_t us) {
  uint32_t start = micros();
  while (digitalRead(DHT_DATA) != level)
    if (micros() - start > us) return -1;
  return micros() - start;
}

bool readDHT11(float& t, float& h) {
  uint8_t d[5] = { 0, 0, 0, 0, 0 };
  pinMode(DHT_DATA, OUTPUT);              // 起始信號：拉低至少 18 毫秒
  digitalWrite(DHT_DATA, LOW);
  delay(20);
  pinMode(DHT_DATA, INPUT_PULLUP);        // 放開，等 DHT11 回應
  bool ok = true;
  portENTER_CRITICAL(&dhtMux);
  if (dhtWait(LOW, 100) < 0 || dhtWait(HIGH, 120) < 0 || dhtWait(LOW, 120) < 0) ok = false;   // 回應：低 80us、高 80us
  for (int i = 0; ok && i < 40; i++) {
    if (dhtWait(HIGH, 100) < 0) { ok = false; break; }   // 每個位元先低 50us
    int high = dhtWait(LOW, 120);                         // 再高 26~28us（0）或 70us（1）
    if (high < 0) { ok = false; break; }
    if (high > 45) d[i / 8] |= 0x80 >> (i % 8);
  }
  portEXIT_CRITICAL(&dhtMux);
  pinMode(DHT_DATA, INPUT_PULLUP);
  if (!ok) return false;
  if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4]) return false;   // 檢查碼
  h = d[0] + d[1] * 0.1;
  t = d[2] + (d[3] & 0x0F) * 0.1;
  if (d[3] & 0x80) t = -t;
  return true;
}

void updateSensors() {
  static unsigned long lastDht = 0, lastDist = 0;
  unsigned long now = millis();

  if (now - lastDht >= DHT_PERIOD_MS) {
    lastDht = now;
    float t = NAN, h = NAN;
    readDHT11(t, h);
    // DHT11 偶爾會回一筆全是 0 的資料，檢查碼剛好也是 0，光看檢查碼擋不掉。
    // DHT11 量不到 0% 濕度，所以濕度不合理的讀值整筆丟掉，沿用上一次的值
    bool good = !isnan(t) && !isnan(h) && h >= 1 && h <= 100;
    if (good) { tempC = t; humidity = h; dhtOk++; }
    else {
      dhtFail++;                                  // 讀失敗：沿用上一次的值，下個週期再讀
      Serial.printf("DHT fail t=%.1f h=%.1f fan=%s speed=%d (ok %lu / fail %lu)\n",
                    t, h, fanName(), fanSpeed, dhtOk, dhtFail);
    }
    int raw = analogRead(Light);
    lightPct = map(raw, 0, 4095, 0, 100);
#if LIGHT_INVERT
    lightPct = 100 - lightPct;
#endif
    checkOverheat();
    checkAutoFan();
  }

  if (now - lastDist >= DIST_PERIOD_MS) {
    lastDist = now;
    distanceCm = readDistance();
    bool near = distanceCm > 0 && distanceCm < APPROACH_CM;
    bool far = distanceCm < 0 || distanceCm > APPROACH_CM + 30;
    nearCount = near ? nearCount + 1 : 0;
    farCount = far ? farCount + 1 : 0;
    if (!personNear && nearCount >= 3) {
      personNear = true;
      if (now - lastApproachEvent > APPROACH_COOLDOWN) {
        lastApproachEvent = now;
        sendEvent("approach", "有人走到桌前了（超音波偵測）", nullptr);
      }
    } else if (personNear && farCount >= 6) {
      personNear = false;
    }
  }
}

void updateFanTimer() {
  if (fanMode != 0 && fanUntil && (long)(millis() - fanUntil) >= 0) {
    applyFan(0);
    fanUntil = 0;
    sendEvent("fan_auto_off", nullptr, "風扇時間到，自動停止");
  }
}

void updateAlarm() {
  static unsigned long last = 0;
  bool on = (overheat && !alarmMuted) || (autoAlarm && fanByThermo) || buzzLoop;
  if (!on) return;
  if (millis() - last >= 1000) {
    last = millis();
    tone(Buzzer, 2000, 200);        // 每秒叫一聲，不會卡住主迴圈
  }
}

// HSV 的 H（0~359）轉成 RGB，飽和度與亮度都最大
void hueToRGB(int h, uint8_t& r, uint8_t& g, uint8_t& b) {
  int x = 255 * (60 - abs(h % 120 - 60)) / 60;
  if (h < 60)       { r = 255; g = x;   b = 0; }
  else if (h < 120) { r = x;   g = 255; b = 0; }
  else if (h < 180) { r = 0;   g = 255; b = x; }
  else if (h < 240) { r = 0;   g = x;   b = 255; }
  else if (h < 300) { r = x;   g = 0;   b = 255; }
  else              { r = 255; g = 0;   b = x; }
}

void updateLight() {
  static unsigned long last = 0;
  unsigned long now = millis();
  if (now - last < 20) return;
  last = now;
  if (overheat || (autoAlarm && fanByThermo)) {   // 過熱或溫控警示：紅燈閃爍，蓋過 AI 設的燈
    writeRGB((now / 500) % 2 ? 255 : 0, 0, 0);
    return;
  }
  switch (lightFx) {
    case FX_SOLID:
      writeRGB(lightR, lightG, lightB);
      break;
    case FX_BREATHE: {
      float k = (sinf(now * 2 * PI / 3000.0f) + 1) / 2;
      writeRGB(lightR * k, lightG * k, lightB * k);
      break;
    }
    case FX_BLINK:
      if ((now / 500) % 2) writeRGB(lightR, lightG, lightB);
      else writeRGB(0, 0, 0);
      break;
    case FX_RAINBOW: {
      uint8_t r, g, b;
      hueToRGB((now / 17) % 360, r, g, b);   // 約 6 秒轉一圈
      writeRGB(r, g, b);
      break;
    }
  }
}

// ---- 按鍵與遙控器 ----
const char* const KEY_TEXT[3] = {
  "使用者按了 K1：想知道現在環境狀況",
  "使用者按了 K2：覺得熱",
  "使用者按了 K3：想聽一句鼓勵或冷笑話",
};

void localStop() {                 // K4 / 遙控器 0：本地停止，不經過 AI
  buzzLoop = false;
  if (overheat) {
    alarmMuted = true;
    noTone(Buzzer);
    sendEvent("button", nullptr, "K4：警報靜音（過熱中風扇繼續轉）");
  } else {
    applyFan(0);
    fanUntil = 0;
    fanByThermo = false;
    if (autoFan) {                 // 不取消的話，溫度還高時風扇馬上又會自己開
      autoFan = false;
      prefs.putBool("af", false);
      sendEvent("button", nullptr, "K4：停止風扇，溫控已取消");
    } else {
      sendEvent("button", nullptr, "K4：停止風扇");
    }
  }
  note(600, 80);
}

void pressKey(int k) {             // k = 0~2 對應 K1~K3
  note(1200, 40);
  showMessage(FACE_SURPRISED, "Got it!", "", 5);
  sendEvent("button", KEY_TEXT[k], nullptr);
}

void updateButtons() {
  static const uint8_t KEY[4] = { KEY1, KEY2, KEY3, KEY4 };
  static bool flag[4] = { false, false, false, false };          // 記住按鍵是不是已經按著
  static unsigned long lastChange[4] = { 0, 0, 0, 0 };
  for (int i = 0; i < 4; i++) {
    bool pressed = digitalRead(KEY[i])==0;                       // 按下 = 0
    if (pressed != flag[i] && millis() - lastChange[i] > 30) {   // 30ms 去彈跳
      flag[i] = pressed;
      lastChange[i] = millis();
      if (pressed) {
        if (i == 3) localStop();
        else pressKey(i);
      }
    }
  }
}

#if HAS_IR
void updateIR() {
  if (!IrReceiver.decode()) return;
  if (IrReceiver.decodedIRData.protocol == UNKNOWN) {   // 雜訊或不是 NEC 格式的訊號，不理它
    IrReceiver.resume();
    return;
  }
  bool repeat = IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT;
  uint16_t cmd = IrReceiver.decodedIRData.command;
  IrReceiver.resume();
  if (repeat) return;
  switch (cmd) {                   // 按鍵碼在程式最上面的 IR_KEY_* 設定
    case IR_KEY_1: pressKey(0); break;
    case IR_KEY_2: pressKey(1); break;
    case IR_KEY_3: pressKey(2); break;
    case IR_KEY_0: localStop(); break;
    default: {
      char detail[24];
      snprintf(detail, sizeof detail, "IR 0x%02X", cmd);
      sendEvent("ir", nullptr, detail);
    }
  }
}
#endif

// ---- 初始化 ----
void setup() {
  Serial.begin(115200);

  pwmAttach(IN1, CH_IN1, FAN_PWM_HZ, 8);   // H 橋用 PWM 控制轉速
  pwmAttach(IN2, CH_IN2, FAN_PWM_HZ, 8);
  applyFan(0);                      // 風扇先停
  pinMode(Trig, OUTPUT);
  pinMode(Echo, INPUT);
  pinMode(KEY1, INPUT);             // 板子已有上拉電阻，沒按 = 1，按下 = 0
  pinMode(KEY2, INPUT);
  pinMode(KEY3, INPUT);
  pinMode(KEY4, INPUT);
  analogReadResolution(12);

  pwmAttach(LED_R, CH_RED, 5000, 8);
  pwmAttach(LED_G, CH_GREEN, 5000, 8);
  pwmAttach(LED_B, CH_BLUE, 5000, 8);
  writeRGB(0, 0, 0);                // RGB 先關
#if HAS_SERVO
  pwmAttach(SG90, CH_SERVO, 50, 16);
  servoAngle(90);
#endif

  lcd.begin(16, 2);
  lcd.clear();
  showMessage(FACE_HAPPY, "DeskPal", "Hello!", 3);

  pinMode(DHT_DATA, INPUT_PULLUP);   // DHT11 資料線平常放開（高電位）
#if HAS_IR
  IrReceiver.begin(IR_Data, DISABLE_LED_FEEDBACK);
#endif

  prefs.begin("deskpal", false);
  overheatThreshold = prefs.getFloat("thr", OVERHEAT_DEFAULT);
  autoFan = prefs.getBool("af", false);
  autoOnC = prefs.getFloat("afOn", 0);
  autoOffC = prefs.getFloat("afOff", 0);
  autoAlarm = prefs.getBool("afAl", false);

  SerialBT.begin(BT_NAME);
  note(988, 80);                    // 開機提示音
  note(1319, 120);
  Serial.println("DeskPal ready. 輸入 help 看指令");
}

void loop() {
  static String btBuf, usbBuf;
  static unsigned long lastTelemetry = 0;

  bool now = SerialBT.hasClient();
  if (now != btConnected) {
    btConnected = now;
    if (btConnected) {
      showMessage(FACE_HAPPY, "Connected!", "Hi there", 3);
      note(1319, 80);
    } else {
      showMessage(FACE_SLEEPY, "Bye~", "", 3);
      aiBusy = false;
    }
  }

  if (btConnected) readLines(SerialBT, btBuf);
  readLines(Serial, usbBuf);

  updateSensors();
  updateFanTimer();
  checkWatches();
  updateAlarm();
  updateLight();
  updateButtons();
#if HAS_IR
  updateIR();
#endif
  updateLcd();

  if (btConnected && millis() - lastTelemetry >= TELEMETRY_MS) {
    lastTelemetry = millis();
    sendTelemetry();
  }
  delay(5);
}
