// ==================================================
// DeskPal 設定檔：腳位、門檻、硬體差異都集中在這裡改
// 板子：Woody ESP32 開發輔助板 1.1 + 盛群 ESK-300 實驗板
// 所有模組都要和 ESP32 共地；HC-SR04、LCD 接 5V，其他模組接 3.3V
// ==================================================
#pragma once

// ---- 藍牙名稱（手機配對時看到的名字）----
#define BT_NAME           "DeskPal"

// ---- LCD1602（4-bit 並列）----
// VSS→GND、VDD→5V、V0→可變電阻中間腳（調對比）、RW→GND（一定要接地，不能空著）
// D0~D3 不接、A（背光+）→5V、K（背光-）→GND
#define PIN_LCD_RS        4
#define PIN_LCD_E         16
#define PIN_LCD_D4        17
#define PIN_LCD_D5        5
#define PIN_LCD_D6        18
#define PIN_LCD_D7        19

// ---- 感測器 ----
#define PIN_DHT           32      // DHT11 溫濕度（藍色模組，VCC 接 3.3V）
#define PIN_TRIG          12      // HC-SR04 Trig
#define PIN_ECHO          13      // HC-SR04 Echo（模組是 5V，建議經 1kΩ/2kΩ 分壓再進 ESP32）
#define PIN_CDS           33      // 光線（ADC1，開藍牙/WiFi 時 ADC2 不能用）
// 板上沒有光敏電阻時，先用 11 號區 VR 的 JP16（Analog Output）接 33 代替
// 改用真的光敏電阻把這裡改成 0，也是接 33 腳
#define LIGHT_FROM_KNOB   1

// ---- RGB LED（ESK-300 12 號區 JP17，B G R 三支腳）----
#define PIN_RED           25
#define PIN_GREEN         26
#define PIN_BLUE          27
#define RGB_COMMON_ANODE  0       // 板子標 High Active（給 HIGH 才亮）= 0；Low Active（共陽極）改成 1

// ---- H 橋風扇（ESK-300 1 號區，馬達接 H 橋輸出端）----
#define PIN_FAN_IN1       23
#define PIN_FAN_IN2       22

// ---- 其他輸出 ----
#define PIN_BUZZER        15      // ESK-300 5 號區

// ---- 選配：有接才把 0 改成 1，沒接的功能不會告訴 AI ----
#ifndef HAS_SERVO
#define HAS_SERVO         0       // SG90 伺服馬達（點頭、搖頭）
#endif
#ifndef HAS_IR
#define HAS_IR            1       // 紅外線接收 + 遙控器（要另外裝 IRremote 程式庫）；沒接改成 0
#endif
#define PIN_SERVO         14      // 沒接伺服時，14 腳空著
#define PIN_IR            21      // ESK-300 9 號區 JP14（Pulse Output），跟紅外線作業同一條線

// 遙控器按鍵碼（NEC 格式的 command）。這是常見 21 鍵小遙控器的值；
// 按鍵沒反應時，看手機或序列埠印出的 "IR 0x??"，把對應的值填到這裡
#define IR_KEY_1          0x0C    // 同 K1
#define IR_KEY_2          0x18    // 同 K2
#define IR_KEY_3          0x5E    // 同 K3
#define IR_KEY_0          0x16    // 同 K4：本地停止

// ---- 輸入：Woody 板上內建的四顆按鍵，不用接線 ----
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
#define WATCH_MIN_MS      15000   // 同一個監看最少隔 15 秒才再通知 AI（數值在門檻上下晃時不會一直呼叫）
