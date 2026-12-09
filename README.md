# DeskPal：桌邊 AI 夥伴

微處理機實驗小專題。DeskPal 是一台放在書桌上的 ESP32 小裝置。你對著手機說話，它能回答，也能自己讀環境、動手：

- 「房間會不會太熱？」：讀溫濕度後回答，LCD 換成對應的表情
- 「我好熱」：開風扇，LCD 換成熱到冒汗的表情
- 「幫我調成讀書的燈光」：RGB 改成暖白色
- 「我喜歡藍色」：記進 ESP32 的 Flash，斷電也不會忘
- 按 K1～K3（或遙控器 1～3）：不用打字，直接觸發 AI 回應
- 超過 35°C：就算手機沒連線，ESP32 也會自己開風扇並發出警報

## 系統架構

```mermaid
flowchart LR
    U((使用者)) -- 語音 / 文字 --> APP
    subgraph PHONE[Android 手機]
        APP[DeskPal App<br/>對話、語音、工具迴圈]
    end
    APP <-- HTTPS --> CLAUDE[Claude API<br/>Opus 5.5・Tool Use]
    APP <-- 藍牙序列埠<br/>一行一則 JSON --> ESP
    subgraph DEV[ESP32 + ESK-300]
        ESP[DeskPal 韌體<br/>自我介紹、執行工具、本地安全規則]
        ESP --- S[DHT11・光線・超音波]
        ESP --- O[LCD 表情・RGB・風扇・蜂鳴器]
        ESP --- I[按鍵 K1~K4・紅外線遙控]
        ESP -.- X[選配：伺服馬達]
    end
```

裝置會**自我介紹**：手機一連上，ESP32 就送出它有哪些功能（工具清單），App 再把這份清單原封不動交給 Claude。要加新功能時只改韌體，App 不用動。

```mermaid
sequenceDiagram
    participant U as 使用者
    participant A as 手機 App
    participant C as Claude
    participant E as ESP32
    U->>A: 「我好熱」
    A->>C: 對話 + ESP32 的工具清單
    C->>A: 呼叫 read_sensors
    A->>E: call read_sensors
    E-->>A: 30.5°C、濕度 70%
    A->>C: 工具結果
    C->>A: 呼叫 set_fan、show_on_lcd
    A->>E: 開風扇 3 分鐘、LCD 顯示 hot 表情
    E-->>A: ok
    A->>C: 工具結果
    C->>A: 「現在 30.5 度，幫你開風扇了」
    A->>U: 顯示並念出來
```

## 資料夾

| 路徑 | 內容 |
|---|---|
| `firmware/DeskPal/` | ESP32 Arduino 程式。`config.h` 設腳位，`device_info.h` 是工具清單，`faces.h` 是 LCD 表情 |
| `app/` | Android App（Kotlin、Jetpack Compose） |
| `docs/protocol.md` | 手機與 ESP32 之間的藍牙協定 |
| `tools/make_faces.py` | 畫 LCD 表情、產生 `faces.h` |
| `.github/workflows/build.yml` | 每次 push 自動編譯韌體與 App |

## 硬體接線

Woody ESP32 開發輔助板 1.1 + 盛群 ESK-300 實驗板。改腳位請改 `firmware/DeskPal/config.h`。

| 元件 | 實驗板上的位置 | 接到 ESP32 | 備註 |
|---|---|---|---|
| LCD1602 | LCD 模組 | RS→4、E→16、D4→17、D5→5、D6→18、D7→19 | 其他腳見下表 |
| DHT11 | 藍色溫濕度模組 | DATA→32，VCC→3.3V，GND→GND | |
| HC-SR04 超音波 | 外接模組 | Trig→12、Echo→13，VCC→5V，GND→GND | Echo 建議經 1kΩ/2kΩ 分壓 |
| RGB LED | 12 號區 JP17（B G R） | R→25、G→26、B→27 | 板子標 High Active，`RGB_COMMON_ANODE` = 0 |
| 風扇／直流馬達 | 1 號區 H 橋 | IN1→23、IN2→22 | 馬達接 H 橋輸出端 |
| 蜂鳴器 | 5 號區 | 訊號腳→15 | |
| 紅外線接收器 | 9 號區 JP14（Pulse Output） | →21 | `HAS_IR` = 1，要裝 IRremote 程式庫 |
| 光線（暫代） | 11 號區 VR，JP16（Analog Output） | →33 | 板上沒有光敏電阻，先用旋鈕代替；改用光敏電阻也接 33，並把 `LIGHT_FROM_KNOB` 改成 0 |
| 按鍵 K1～K4 | Woody 板上四顆按鍵 | 34、35、36、39 | 內建，不用接線 |
| SG90 伺服（選配） | 沒有用到 | 14 | 有接才把 `HAS_SERVO` 改成 1 |

LCD1602 16 隻腳：

| LCD 腳 | 接到 |
|---|---|
| VSS | GND |
| VDD | 5V |
| V0 | 可變電阻中間腳（調對比） |
| RS | GPIO 4 |
| RW | GND（不能空著：空著會切到讀取模式，畫面空白或亂碼，資料腳還可能送 5V 傷到 ESP32） |
| E | GPIO 16 |
| D0～D3 | 不接 |
| D4 / D5 / D6 / D7 | GPIO 17 / 5 / 18 / 19 |
| A（背光＋） | 5V（或經限流電阻） |
| K（背光－） | GND |

注意：

- 所有模組的 GND 都要和 ESP32 共地，不然訊號會亂跳。
- HC-SR04 和 LCD 接 5V，其他模組接 3.3V。
- 光線一定要接 ADC1（32～39）：藍牙開著時 ADC2 不能用。
- GPIO 0、2 是開機腳，不要接。
- 遙控器按鍵沒反應時，按一下看手機或序列埠印出的 `IR 0x??`，把值填進 `config.h` 的 `IR_KEY_1`～`IR_KEY_0`。

伺服沒打開時，韌體不會把那項功能告訴 Claude，AI 就不會去叫一個不存在的馬達；14 腳保持空著。

## 快速開始

### 1. 燒錄 ESP32

1. Arduino IDE 安裝 ESP32 開發板（esp32 by Espressif），開發板選 **ESP32 Dev Module**。
2. 程式庫管理員安裝：**LiquidCrystal**、**DHT sensor library**（Adafruit）、**ArduinoJson**（7.x）、**IRremote**（4.x）。
3. 打開 `firmware/DeskPal/DeskPal.ino` 上傳。
4. 先不用 App 測試：手機藍牙和 `DeskPal` 配對，用 **Serial Bluetooth Terminal** 連線，輸入 `test`，燈、聲音、表情（有接的話還有伺服）會跑一輪。其他指令見 [docs/protocol.md](docs/protocol.md)。

> 如果顯示 `Sketch too big`，到「工具 → Partition Scheme」選 **Huge APP**。

### 2. 安裝 App

最簡單：到 GitHub 的 **Actions** 頁面，點最新一次成功的 **Build**，下載 `DeskPal-debug-apk`，解壓後把 APK 傳到手機安裝（要允許「安裝未知應用程式」）。

或用 Android Studio 打開 `app/` 資料夾，接上手機按 Run。

App 只支援 Android：iPhone 不支援傳統藍牙序列埠，Serial Bluetooth Terminal 也只有 Android 版。

### 3. 設定 Claude API key

1. 到 [Claude Console](https://console.anthropic.com/) 建立 API key。
2. App 第一次打開會跳出設定，貼上 key。key 只存在這支手機，**不要把 key 寫進程式或 commit 到 GitHub**。
3. 模型預設 `claude-opus-5-5`；思考程度預設「快」，回應最快也最省。

### 4. 開始

1. 手機藍牙先和 `DeskPal` 配對（第一次）。
2. App 按「連線」選 DeskPal，出現「已連上 DeskPal（11 個工具）」；有接伺服是 12 個。
3. 按 🎤 說話，或直接打字。

## 加一個新功能

例如要加「讀取 TC77 溫度」：

1. 在 `device_info.h` 的 `tools` 加一個工具，寫好 `name`、`description`、`input_schema`。
2. 在 `DeskPal.ino` 的 `runTool()` 加上 `if (tool == "...") { ... }`，回傳 `""` 代表成功，否則回傳錯誤訊息。
3. 重新燒錄。App 連上後會自動拿到新工具，不用改 App。

## 安全設計

AI 下的每個指令，ESP32 都會先檢查再執行：

- 數值超出範圍就拒絕或夾住，並回報給 Claude
- AI 開的風扇最多 10 分鐘自動停
- 臨場訂的規則（「29 度以上開風扇、亮紅燈、叫」）用監看（`set_watch`）：ESP32 只負責盯數值，跨過門檻時通知 AI，要做什麼由 AI 照對話裡的規則用工具執行，所以動作可以任意組合；需要手機連線
- 要手機沒連線也有效，用溫控風扇（`set_auto_fan`）：AI 只負責設定，之後由 ESP32 自己開關
- 溫度超過門檻（預設 35°C），ESP32 自己開風扇、亮紅燈、發警報，**不需要手機或網路**；降到門檻 − 2°C 才解除，解除前 AI 關不掉
- K4 和遙控器 0 是實體停止鍵，不經過 AI

## 分工

| 組員 | 負責 |
|---|---|
| 組員 A | Android App：Claude 工具迴圈、藍牙連線、語音輸入與朗讀、介面 |
| 組員 B | ESP32 韌體：模組接線測試、LCD 表情、工具執行、本地安全規則 |
| 兩人共同 | 藍牙協定（`docs/protocol.md`）、整合測試與 Demo、報告與簡報 |

兩邊可以同時開工：韌體端用 Serial Bluetooth Terminal 照 `docs/protocol.md` 手動送 JSON 測試；App 端可以先不接硬體，Claude 會收到「裝置沒有連線」的工具結果。

## 費用

預設用 Claude Opus 5.5（輸入 US$4、輸出 US$20／百萬 token），並開啟提示快取。一次問答（含 2～3 次工具呼叫）大約 US$0.02～0.06，US$100 額度足夠開發與 Demo。「有人靠近時主動打招呼」每觸發一次就呼叫一次 API，預設關閉。

## 參考資料

- Meta [Muse Gadget SDK](https://github.com/facebookincubator/muse-gadget-sdk)（Apache 2.0）：「裝置自己上報功能清單給 AI」的想法參考它的 `link.register` 協定；本專題的程式與協定為自行設計，未使用其程式碼。
- Anthropic [Tool use 文件](https://docs.claude.com/en/docs/agents-and-tools/tool-use/overview) 與 [anthropic-java SDK](https://github.com/anthropics/anthropic-sdk-java)
- Espressif [Arduino-ESP32](https://github.com/espressif/arduino-esp32)：BluetoothSerial、LEDC、Preferences
- Kai Morich，[Serial Bluetooth Terminal](https://play.google.com/store/apps/details?id=de.kai_morich.serial_bluetooth_terminal)：課堂使用的藍牙序列埠測試 App
- 程式庫：[ArduinoJson](https://arduinojson.org/)、[IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote)、[DHT sensor library](https://github.com/adafruit/DHT-sensor-library)、LiquidCrystal
