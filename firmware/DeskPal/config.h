// ==================================================
// DeskPal 設定檔：腳位、門檻、硬體差異都集中在這裡改
// 板子：Woody ESP32 開發輔助板 1.1 + 盛群 ESK-300 實驗板
// ==================================================
#pragma once

// ---- 藍牙名稱（手機配對時看到的名字）----
#define BT_NAME           "DeskPal"

// ---- LCD1602（4-bit 並列，RW 接 GND）----
#define PIN_LCD_RS        4
#define PIN_LCD_E         16
#define PIN_LCD_D4        17
#define PIN_LCD_D5        5
#define PIN_LCD_D6        18
#define PIN_LCD_D7        19

// ---- 感測器 ----
#define PIN_DHT           32      // DHT11 溫濕度
#define PIN_TRIG          12      // HC-SR04 Trig
#define PIN_ECHO          13      // HC-SR04 Echo
#define PIN_CDS           33      // 光敏電阻（ADC1，開藍牙/WiFi 時 ADC2 不能用）

// ---- RGB LED（ESK-300 是共陽極：給 LOW 才亮）----
#define PIN_RED           25
#define PIN_GREEN         26
#define PIN_BLUE          27
#define RGB_COMMON_ANODE  1       // 共陰極的 LED 改成 0

// ---- H 橋風扇（IN3 接 GND）----
#define PIN_FAN_IN1       23
#define PIN_FAN_IN2       22

// ---- 其他輸出 ----
#define PIN_BUZZER        15

// ---- 選配：有接才把 0 改成 1，沒接的功能不會告訴 AI ----
#ifndef HAS_SERVO
#define HAS_SERVO         0       // SG90 伺服馬達（點頭、搖頭）
#endif
#ifndef HAS_IR
#define HAS_IR            0       // FM-9038 紅外線接收 + 遙控器（要另外裝 IRremote 程式庫）
#endif
#define PIN_SERVO         14      // 沒接伺服時，14 腳空著
#define PIN_IR            21      // 沒接紅外線時，21 腳空著

// ---- 輸入 ----
#define PIN_K1            34      // GPIO34~39 只能輸入、沒有內建上拉
#define PIN_K2            35      // 按下 = LOW（實驗板已有上拉電阻）
#define PIN_K3            36
#define PIN_K4            39

// ---- 光敏電阻方向：越亮讀值越小就設 1 ----
#define LIGHT_INVERT      0

// ---- 安全規則 ----
#define OVERHEAT_DEFAULT  35.0    // 預設過熱門檻（°C），AI 可在 28~45 之間調整
#define OVERHEAT_MIN      28.0
#define OVERHEAT_MAX      45.0
#define OVERHEAT_HYST     2.0     // 降到門檻 - 2°C 才解除，避免一直開開關關
#define FAN_MAX_SECONDS   600     // AI 開風扇最多 10 分鐘就自動關
#define FAN_DEFAULT_SEC   180
#define SERVO_MIN_ANGLE   10      // 伺服角度限制（HAS_SERVO = 1 才用到），不要轉到極限保護齒輪
#define SERVO_MAX_ANGLE   170

// ---- 時間設定（毫秒）----
#define DHT_PERIOD_MS     2000    // DHT11 最快約 1 秒讀一次
#define DIST_PERIOD_MS    500
#define TELEMETRY_MS      3000    // 多久回報一次感測值給手機
#define LCD_MSG_DEFAULT_S 15      // AI 寫到 LCD 的訊息預設顯示幾秒
#define APPROACH_CM       50      // 有人靠近的距離
#define APPROACH_COOLDOWN 60000   // 靠近事件最少間隔 60 秒，避免一直呼叫 AI
