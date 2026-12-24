# DeskPal 藍牙協定

手機和 ESP32 之間用**傳統藍牙序列埠（SPP）**，跟 Serial Bluetooth Terminal 一樣。
每則訊息是**一行 JSON**，用換行字元 `\n` 結尾。韌體依這份文件回應，App 依這份文件解析。

## 連線流程

```mermaid
sequenceDiagram
    participant P as 手機 App
    participant E as ESP32
    P->>E: {"type":"hello"}
    E-->>P: {"type":"register", "guide":..., "tools":[...]}
    loop 每 1 秒
        E-->>P: {"type":"telemetry", ...}
    end
    P->>E: {"type":"ai_state","state":"thinking"}
    P->>E: {"type":"call","id":"7","tool":"set_fan","input":{"mode":"forward"}}
    E-->>P: {"type":"result","id":"7","ok":true,"result":{...}}
    P->>E: {"type":"ai_state","state":"idle"}
    E-->>P: {"type":"event","event":"button","text":"使用者按了 K2：覺得熱"}
```

## 手機 → ESP32

| type | 欄位 | 說明 |
|---|---|---|
| `hello` | | 請 ESP32 回傳 `register` |
| `call` | `id`、`tool`、`input` | 執行一個工具。`id` 由手機決定，ESP32 原樣放回 `result` |
| `ai_state` | `state`：`thinking` / `listening` / `idle` | 讓 LCD 顯示「思考中」「聆聽中」的表情 |
| `ping` | | ESP32 回 `{"type":"pong"}` |

## ESP32 → 手機

| type | 欄位 | 說明 |
|---|---|---|
| `register` | `device`、`firmware`、`guide`、`tools` | 自我介紹。`tools` 是 Claude 工具格式（`name`、`description`、`input_schema`），App 直接交給 Claude |
| `result` | `id`、`ok`、`result`、`error` | 工具結果。`ok` 為 `false` 時看 `error` |
| `telemetry` | 同 `read_sensors` 的結果：`temp_c`、`humidity`、`light_pct`、`distance_cm`、`fan`、`overheat`、`threshold_c`；視狀態另有 `fan_speed`、`fan_seconds_left`、`auto_fan_on_c`／`auto_fan_off_c`／`auto_fan_alarm`、`watches` | 連線時每 1 秒一次，App 上方狀態列用 |
| `event` | `event`、`text`、`detail` | 裝置主動通知。**有 `text` 的事件 App 會轉給 Claude**；只有 `detail` 的只顯示在畫面上 |
| `pong` | | 回應 `ping` |
| `error` | `error` | 收到的不是合法 JSON |

### 事件一覽

| event | 什麼時候 | 會轉給 Claude？ |
|---|---|---|
| `button` | 按下 K1～K3（或遙控器 1～3） | 會 |
| `button` | 按下 K4（或遙控器 0）：本地停止風扇／靜音 | 不會 |
| `approach` | 超音波偵測到有人走到 50 cm 內（最少間隔 60 秒） | App 設定打開才會 |
| `overheat` | 溫度超過門檻，裝置自己開風扇並叫 | 會 |
| `overheat_clear` | 溫度降回門檻 − 2°C | 不會 |
| `fan_auto_off` | AI 開的風扇時間到 | 不會 |
| `auto_fan` | 溫控風扇自己開或關了風扇 | 不會 |
| `watch` | `set_watch` 監看的數值跨過門檻（同一個監看最少間隔 15 秒；AI 忙的時候先等著） | 會 |
| `ir` | 遙控器的其他按鍵，`detail` 是按鍵碼（例如 `IR 0x45`），可用來設定 `DeskPal.ino` 最上方的 `IR_KEY_*` | 不會 |

## 工具

工具清單寫在 `firmware/DeskPal/device_info.h`，實作在 `DeskPal.ino` 的 `runTool()`。

| 工具 | 參數 | ESP32 端的檢查 |
|---|---|---|
| `read_sensors` | 無 | |
| `set_light` | `r` `g` `b`（0～255）、`effect` | 數值夾在 0～255；過熱時先閃紅燈 |
| `set_fan` | `mode`、`speed`（1～100%，PWM）、`seconds` | 秒數 1～600，時間到自動停；過熱時不能關或反轉 |
| `set_watch` | `sensor`、`enabled`、`threshold` | 每種感測值一個門檻；只存在記憶體，重開機就清掉 |
| `set_auto_fan` | `enabled`、`on_c`、`off_c`、`alarm`（開風扇時同時閃紅燈、叫） | `on_c` 15～45°C；`off_c` 不能比 `on_c` 高、最多低 10 度；設定存在 Flash；K4 會取消 |
| `move_servo`（選配，`HAS_SERVO` = 1 才有） | `gesture` 或 `angle` | 角度 10～170 |
| `play_sound` | `pattern` | 內建音效；`loop` 持續叫到 `stop` 或 K4 |
| `show_on_lcd` | `face`、`line1`、`line2`、`seconds` | 拿掉中文等 LCD 顯示不了的字；長度截斷 |
| `draw_lcd` | `glyphs`、`line1`、`line2`、`seconds` | 自訂字元最多 8 個（slot 0~7，每列 0~31）；每行最多 16 格，`{0}`~`{7}` 放自訂字元、`{xHH}` 放字元 ROM 碼 |
| `play_tones` | `notes` | 每個音 `[Hz, ms]`，0 或 20~10000 Hz、10~2000 ms；最多 64 個音、總長 8 秒 |
| `remember` / `forget` / `recall` | `key`、`value` | 最多 20 筆、1.5 KB，存在 Flash |
| `set_alarm_threshold` | `temp_c` | 只能 28～45°C |

## 用 Serial Bluetooth Terminal 手動測試

不用 App 也能測韌體：手機和 `DeskPal` 配對後，用 Serial Bluetooth Terminal 連線，輸入：

- `help`：列出指令
- `hello`：看 register 內容
- `status`：看感測值
- `test`：RGB、蜂鳴器、所有表情（有接的話還有伺服）跑一輪

也可以直接貼 JSON，例如：

```
{"type":"call","id":"1","tool":"set_light","input":{"r":0,"g":0,"b":255,"effect":"breathe"}}
{"type":"call","id":"2","tool":"show_on_lcd","input":{"face":"love","line1":"Hello","line2":"Nice to meet you"}}
{"type":"call","id":"3","tool":"set_fan","input":{"mode":"forward","seconds":10}}
```

USB 序列埠監控視窗（115200）也能輸入同樣的指令，ESP32 的所有輸出也會印在那裡。
