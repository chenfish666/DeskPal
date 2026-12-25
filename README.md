# DeskPal

DeskPal 是一個以 ESP32 為核心的桌上型 AI 裝置。裝置本身負責感測與輸出，對話與決策交給 Claude，兩者之間由一支 Android App 透過傳統藍牙序列埠串接。使用者用語音或文字和 App 對話，Claude 依需要呼叫裝置提供的工具，讀取溫濕度、光線、距離，或控制風扇、RGB 燈、蜂鳴器與 LCD 表情。

<p align="center">
  <img src="docs/images/device.jpg" width="480" alt="DeskPal 實際成品：ESP32 開發板接上 LCD、風扇、超音波與感測器，LCD 顯示 HELLO! DeskPal">
</p>

專案包含三個部分：

- **ESP32 韌體**（Arduino）：讀感測器、執行工具、檢查參數範圍，並在本地執行過熱保護等安全規則。
- **Android App**（Kotlin、Jetpack Compose）：語音輸入與朗讀、藍牙連線，以及和 Claude API 之間的工具呼叫迴圈。
- **裝置自我介紹協定**：App 連上後，ESP32 回傳自己的工具清單，App 原樣轉交 Claude，因此新增硬體功能時只需修改韌體。

## 功能

| 類型 | 內容 |
|---|---|
| 感測 | 溫度、濕度（DHT11），光線（類比輸入），桌前距離（HC-SR04 超音波） |
| 輸出 | LCD1602 表情、英文短語與自訂點陣圖案，RGB 燈（任意顏色；恆亮、呼吸、閃爍、彩虹），H 橋小風扇（正轉、反轉、1～100% 調速），蜂鳴器（內建音效與任意單音旋律），SG90 伺服動作（選配） |
| 輸入 | 板上按鍵 K1～K4、紅外線遙控器（選配），可不經打字直接觸發 AI 回應或本地停止 |
| 記憶 | 使用者偏好以鍵值存在 ESP32 Flash（最多 20 筆、1.5 KB），斷電保留 |
| 條件規則 | 對話中訂下的「數值到多少時做什麼」由裝置監看數值、跨過門檻時通知 Claude 執行；另有可離線運作的溫控風扇 |
| 本地保護 | 溫度超過門檻時，ESP32 不經手機或網路，自行開風扇、閃紅燈並發出警報 |
| 對話方式 | 指令直接執行並回報；問題或閒聊先回答，有相關時再提議一件裝置能做的事 |

範例互動：

- 「房間會不會太熱？」：Claude 呼叫 `read_sensors` 後回答，在 LCD 換上對應表情，偏熱時可能接著問要不要開風扇。
- 「我好熱」：Claude 開風扇，LCD 顯示 hot 表情。
- 「29 度以上開風扇、亮紅燈；29 度以下全部關掉」：Claude 以 `set_watch` 請裝置監看溫度，跨過門檻時再依這條規則執行。
- 「我喜歡藍色」：Claude 以 `remember` 記進 Flash，之後調燈時先 `recall`。
- 「在螢幕上畫一顆愛心」「放一段小星星」：沒有對應的固定選項，Claude 以 `draw_lcd` 自訂點陣、以 `play_tones` 排出音符。

工具對應的是硬體本身的能力，而不是固定的情境選單，裝置說明也要求 Claude 用現有工具組合出使用者要的效果。

## 示範

以下由左到右是使用者說的話、Claude 決定呼叫的工具，以及裝置的實際反應。

一句話裡有多個要求時，Claude 會拆成多個工具呼叫：

![一句話要求開燈和開風扇，Claude 呼叫 set_light、set_fan、show_on_lcd](docs/images/demo-actions.jpg)

用講的訂下條件，由裝置監看數值：

![說出 26 度以下關風扇，Claude 呼叫 set_watch 請裝置監看溫度](docs/images/demo-rule.jpg)

韌體裡沒有寫好的效果，由 Claude 用硬體能力組合出來：

![要求特別的 LCD 動畫，Claude 以 draw_lcd 設計愛心點陣](docs/images/demo-animation.jpg)

App 畫面會列出每一次工具呼叫與結果：

| 一句話拆成三個工具呼叫 | 以 `draw_lcd` 製作動畫 |
|---|---|
| <img src="docs/images/app-tools.jpg" width="400" alt="App 對話畫面與三個工具呼叫"> | <img src="docs/images/app-animation.jpg" width="400" alt="App 畫面顯示多次 draw_lcd 呼叫"> |

## 系統架構

```mermaid
flowchart LR
    U((使用者)) -- 語音 / 文字 --> APP
    subgraph PHONE[Android 手機]
        APP[DeskPal App<br/>對話、語音、工具迴圈]
    end
    APP <-- HTTPS --> CLAUDE[Claude API<br/>Tool Use]
    APP <-- 藍牙序列埠<br/>一行一則 JSON --> ESP
    subgraph DEV[ESP32 + ESK-300]
        ESP[DeskPal 韌體<br/>自我介紹、執行工具、本地安全規則]
        ESP --- S[DHT11・光線・超音波]
        ESP --- O[LCD 表情・RGB・風扇・蜂鳴器]
        ESP --- I[按鍵 K1~K4・紅外線遙控]
        ESP -.- X[選配：伺服馬達]
    end
```

一次對話的流程如下。App 把使用者的話連同 ESP32 的工具清單送給 Claude；Claude 回傳工具呼叫時，App 經藍牙轉給 ESP32 執行，再把結果交回 Claude，直到 Claude 不再呼叫工具為止（一次對話最多 8 輪 API 請求）。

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
    A->>U: 顯示並朗讀
```

### 裝置自我介紹

App 連線後送出 `hello`，ESP32 回傳 `register` 訊息，內容包括：

- `tools`：Claude 工具格式（`name`、`description`、`input_schema`）的工具清單，定義在 `firmware/DeskPal/device_info.h`。沒接的選配硬體（例如伺服）不會列入，Claude 就不會呼叫不存在的功能。
- `guide`：給 Claude 的裝置說明，描述硬體、按鍵意義、規則處理方式與本地安全規則，同樣依實際接線產生。

App 不寫死任何硬體知識，只把這兩項交給 Claude，另外加上一個由手機提供的 `get_time` 工具。新增功能時，在 `device_info.h` 加上工具定義、在 `DeskPal.ino` 的 `runTool()` 加上實作即可，App 不需修改。

通訊協定的完整欄位見 [docs/protocol.md](docs/protocol.md)。

### 事件

除了回應工具呼叫，ESP32 也會主動送出事件：按鍵 K1～K3 與遙控器 1～3、溫度過熱、`set_watch` 監看的數值跨過門檻、有人走近（App 設定開啟時）。帶有 `text` 欄位的事件由 App 以「[裝置事件]」開頭轉給 Claude，其餘只顯示在 App 的紀錄中。

## 安全設計

Claude 下的每個指令都由 ESP32 先檢查再執行，部分規則完全不經過 AI：

- 參數超出範圍時拒絕或夾在範圍內，並把調整結果回報給 Claude。
- Claude 開的風扇最多 600 秒自動停止；`play_tones` 一次最多 8 秒。
- 溫度超過過熱門檻（預設 35°C，可調整範圍 28～45°C）時，ESP32 自行開風扇、閃紅燈、發出警報，不需要手機或網路；降到門檻 − 2°C 才解除，解除前 Claude 無法關閉風扇。
- 監看（`set_watch`）只負責通知，要執行哪些動作由 Claude 依對話中的規則決定，因此動作可任意組合；這需要手機保持連線，重開機後清除。
- 溫控風扇（`set_auto_fan`）由 ESP32 自行開關，手機離線也有效，設定存在 Flash。
- K4 與遙控器 0 是本地停止鍵，不經過 AI：停止風扇與蜂鳴器並取消溫控；過熱期間只能靜音。

## 硬體

開發與測試使用 Woody ESP32 開發輔助板 1.1 搭配盛群 ESK-300 實驗板。腳位與硬體選項以 `#define` 寫在 `firmware/DeskPal/DeskPal.ino` 最上方。

![成品俯視照片，標出各模組與對應的 GPIO](docs/images/hardware.jpg)

| 元件 | 實驗板上的位置 | 接到 ESP32 | 備註 |
|---|---|---|---|
| LCD1602 | LCD 模組 | RS→4、E→16、D4→17、D5→5、D6→18、D7→19 | 其他腳見下表 |
| DHT11 | 藍色溫濕度模組 | DATA→32，VCC→3.3V | |
| HC-SR04 超音波 | 外接模組 | Trig→12、Echo→13，VCC→5V | Echo 建議經 1kΩ/2kΩ 分壓 |
| RGB LED | 12 號區 JP17（B G R） | R→25、G→26、B→27 | High Active，`RGB_COMMON_ANODE` = 0 |
| 風扇／直流馬達 | 1 號區 H 橋 | IN1→23、IN2→22 | 馬達接 H 橋輸出端 |
| 蜂鳴器 | 5 號區 | 訊號腳→15 | |
| 紅外線接收器 | 9 號區 JP14（Pulse Output） | →21 | `HAS_IR` = 1，需要 IRremote 程式庫 |
| 光線 | 11 號區 VR，JP16（Analog Output） | →33 | 板上沒有光敏電阻，以旋鈕代替（`LIGHT_FROM_KNOB` = 1）；改用光敏電阻時同樣接 33，並設為 0 |
| 按鍵 K1～K4 | Woody 板內建 | 34、35、36、39 | 不需接線 |
| SG90 伺服（選配） | 未使用 | 14 | 有接時把 `HAS_SERVO` 設為 1 |

LCD1602 接腳：

| LCD 腳 | 接到 |
|---|---|
| VSS | GND |
| VDD | 5V |
| V0 | 可變電阻中間腳（調對比） |
| RS | GPIO 4 |
| RW | GND（空接會切到讀取模式，畫面空白或亂碼，資料腳也可能送出 5V） |
| E | GPIO 16 |
| D0～D3 | 不接 |
| D4 / D5 / D6 / D7 | GPIO 17 / 5 / 18 / 19 |
| A（背光＋） | 5V（或經限流電阻） |
| K（背光－） | GND |

接線限制：

- 所有模組與 ESP32 共地。HC-SR04 和 LCD 接 5V，其他模組接 3.3V。
- 光線必須接 ADC1（GPIO 32～39），藍牙開啟時 ADC2 無法使用。
- GPIO 0、2 是開機腳，未使用。
- 遙控器按鍵碼因遙控器而異。未對應的按鍵會以 `IR 0x??` 顯示在 App 與序列埠，可據此修改 `IR_KEY_1`～`IR_KEY_0`。

## 程式結構

| 路徑 | 內容 |
|---|---|
| `firmware/DeskPal/DeskPal.ino` | ESP32 主程式：腳位與設定、工具實作 `runTool()`、感測（含 DHT11 限時讀取）與本地規則 |
| `firmware/DeskPal/device_info.h` | 自我介紹內容：工具清單與給 Claude 的裝置說明 |
| `firmware/DeskPal/faces.h` | LCD 表情字形，由 `tools/make_faces.py` 產生 |
| `app/` | Android App（Kotlin、Jetpack Compose、anthropic-java SDK） |
| `docs/protocol.md` | 手機與 ESP32 之間的藍牙協定 |
| `docs/images/` | 本頁使用的照片與示範圖 |
| `tools/make_faces.py` | 以文字點陣繪製表情並產生 `faces.h` |
| `.github/workflows/build.yml` | 每次 push 編譯韌體（多個 ESP32 核心版本與選配組合）和 App，APK 放在 Actions 的 Artifacts |
| `.github/workflows/release.yml` | 推 `v*` 標籤或手動執行時，編譯 APK 與韌體並建立 GitHub Release |

## 限制

- App 只支援 Android：iOS 不支援傳統藍牙序列埠（SPP）。
- 對話需要手機有網路並使用使用者自己的 Claude API key；key 只存在手機本機。
- 每次對話依工具呼叫次數產生數次 API 請求，費用依所選模型計價（見 [Claude 定價](https://www.anthropic.com/pricing)）。App 預設模型為 `claude-opus-5-5`（設定裡可從下拉選單換其他模型）、思考程度「快」，並啟用提示快取。「有人靠近時主動打招呼」每觸發一次就呼叫一次 API，預設關閉。
- 監看規則只存在記憶體，重開機後需重新設定。
- LCD 沒有中文字型，只能顯示英數、符號、半形片假名與自訂點陣；蜂鳴器一次只能發一個音，播放旋律期間韌體暫停處理其他工作。
- 發佈的 APK 是 debug 版。簽章金鑰不放在 repo，所以自行編譯的版本和 Releases 的版本簽章不同，互換時要先移除手機上的舊版（API key 需重新填入）。

## 快速啟動

[Releases](https://github.com/chenfish666/DeskPal/releases/latest) 提供編好的 APK 與韌體。預編韌體使用上表的接線與預設選項（紅外線開、伺服關）；接線或選配不同時，請照下面的步驟自行編譯。

### 1. 燒錄 ESP32

使用預編韌體：解壓 `DeskPal-<版本>-esp32-merged.zip` 後執行 `esptool.py --chip esp32 write_flash 0x0 DeskPal.ino.merged.bin`。

自行編譯：

1. Arduino IDE 安裝 ESP32 開發板（esp32 by Espressif），開發板選 **ESP32 Dev Module**。
2. 從程式庫管理員安裝 **LiquidCrystal**、**ArduinoJson**（7.x）、**IRremote**（4.x）。
3. 依實際接線調整 `firmware/DeskPal/DeskPal.ino` 最上方的 `#define`，然後上傳。若出現 `Sketch too big`，在「工具 → Partition Scheme」選 **Huge APP**。
4. 不用 App 也能先測試：手機與 `DeskPal` 藍牙配對，用 Serial Bluetooth Terminal 連線後輸入 `test`，RGB、蜂鳴器與所有表情會輪流跑一次。其他指令見 [docs/protocol.md](docs/protocol.md)。

### 2. 安裝 App

從 [Releases](https://github.com/chenfish666/DeskPal/releases/latest) 下載 `DeskPal-<版本>-debug.apk` 安裝到手機（Android 8.0 以上，需允許安裝未知應用程式）。也可以用 Android Studio 開啟 `app/` 資料夾直接執行。

### 3. 設定並連線

1. 在 [Claude Console](https://console.anthropic.com/) 建立 API key，App 第一次開啟時貼上。不要把 key 寫進程式碼或 commit。
2. 手機藍牙先與 `DeskPal` 配對，App 按「連線」選擇 DeskPal，出現「已連上 DeskPal（韌體 1.5.1，13 個工具）」即完成（有接伺服時為 14 個）。
3. 按 🎤 說話或直接輸入文字。

## 授權

本專案以 [MIT License](LICENSE) 授權。使用的第三方程式庫依各自的授權條款。

## 參考資料

- Meta [Muse Gadget SDK](https://github.com/facebookincubator/muse-gadget-sdk)（Apache 2.0）：「裝置自行上報功能清單給 AI」的概念參考其 `link.register` 協定；本專案的程式與協定為獨立設計，未使用其程式碼。
- Anthropic [Tool use 文件](https://docs.claude.com/en/docs/agents-and-tools/tool-use/overview)、[anthropic-java SDK](https://github.com/anthropics/anthropic-sdk-java)
- Espressif [Arduino-ESP32](https://github.com/espressif/arduino-esp32)：BluetoothSerial、LEDC、Preferences
- Kai Morich，[Serial Bluetooth Terminal](https://play.google.com/store/apps/details?id=de.kai_morich.serial_bluetooth_terminal)：藍牙序列埠測試工具
- 程式庫：[ArduinoJson](https://arduinojson.org/)、[IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote)、LiquidCrystal
