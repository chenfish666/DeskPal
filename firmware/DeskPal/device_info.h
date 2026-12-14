// ==================================================
// 裝置自我介紹（手機連上時送出的 register 訊息）
//
// tools 直接用 Claude 工具格式（name / description / input_schema），
// 手機 App 收到後原封不動交給 Claude，所以：
//   ★ 在這裡新增一個工具，也要在 DeskPal.ino 的 runTool() 加上對應的處理。
// 送出前 sendRegister() 會：拿掉沒接的選配工具、補上 buildGuide() 產生的說明。
// ==================================================
#pragma once
// HAS_SERVO、HAS_IR、LIGHT_FROM_KNOB 在 DeskPal.ino 最上面設定，要先 #define 再 include 這個檔

// 給 Claude 看的裝置說明，會依照有沒有接伺服、紅外線而不同
inline String buildGuide() {
  String g = "你住在一台放在書桌上的 ESP32 小裝置裡，透過藍牙連到使用者的手機。\n";
  g += "下面列的是實際接著的硬體和它們本身的能力。工具是這些能力的直接介面，不是固定選單："
       "使用者要的東西只要硬體在物理上做得到，就自己想辦法用工具組合出來（例如畫圖、編曲、調色、做動畫），"
       "不要因為沒有現成的選項就說做不到。只有硬體本身真的做不到時（例如 LCD 顯示中文、蜂鳴器發出人聲），才用一句話說明限制，並直接做出最接近的版本。\n";
  g += "硬體能力：\n";
  g += "- LCD1602（HD44780）：16 欄 x 2 列，每格 5x8 像素點陣，背光常亮。字元 ROM 是 A00：ASCII、日文半形片假名和一些符號（例如 0xDF 是 °、0xF4 是 Ω、0xE4 是 μ），沒有中文。"
       "另外有 8 個可自訂的字元（CGRAM，slot 0~7），每個是 5x8 的點陣，可以任意畫；"
       "把幾個自訂字元拼在相鄰的格子裡就能畫出圖案（例如 4x2 格 = 20x16 像素的小圖），連續呼叫 draw_lcd 換字形就能做簡單動畫。"
       "平常左邊兩格（2x2）是你的臉，show_on_lcd 用 slot 0~3 畫臉；要畫圖、圖示或用整個畫面時用 draw_lcd。\n";
  g += "- RGB LED：紅綠藍各 8 位元 PWM（0~255），可以調出任何顏色和亮度，內建呼吸、閃爍、彩虹效果。\n";
  g += "- 蜂鳴器（無源，用 PWM 方波推）：可以發出 20~10000 Hz 任意頻率、任意長度的音，只能一次一個音（單音），所以可以演奏任何旋律、做音效或提示音。\n";
  g += "- 小直流風扇，接在 H 橋：可以正轉、反轉、用 PWM 調 1~100% 轉速（太低可能轉不動，40% 以上比較穩）。\n";
#if HAS_SERVO
  g += "- SG90 伺服馬達：可以轉到 10~170 度任一角度，可以做點頭、搖頭等動作。\n";
#endif
  g += "- 感測器：DHT11 溫濕度（每 2 秒更新，溫度約 ±2°C、濕度約 ±5%）、";
#if LIGHT_FROM_KNOB
  g += "光線值 0~100%（目前用旋鈕可變電阻模擬，使用者轉旋鈕就會變）、";
#else
  g += "光敏電阻亮度 0~100%、";
#endif
  g += "HC-SR04 超音波測距（2~400 cm，用來判斷有沒有人在桌前）。\n";
  g += "- 4 顆按鍵：K1 = 想知道現在環境狀況；K2 = 覺得熱；K3 = 想聽一句鼓勵或冷笑話；K4 = 本地停止風扇與警報、取消溫控（不經過你）。";
#if HAS_IR
  g += "\n- 紅外線遙控器：1/2/3 和 K1/K2/K3 相同，0 和 K4 相同。";
#endif
  g += "\n- ESP32 的 Flash 可以存使用者偏好（remember / recall），斷電不會不見。";
  g += "\n使用者訂的規則：使用者說「某個數值到幾以上或以下時要做什麼」（例如 29 度以上開風扇、亮紅燈、叫，29 度以下全部關掉）時，"
       "先用 set_watch 請裝置盯著那個數值，因為你只有在使用者說話或有事件時才會被叫到，沒辦法自己盯著。"
       "set_watch 的結果會告訴你現在在門檻哪一邊，條件已經成立就馬上照規則做一次。"
       "之後數值跨過門檻，你會收到「[裝置事件] 監看…」，這時照使用者在這段對話訂的規則，用工具把該做的事全部做完，再用一句話回報。"
       "能用的動作不限，所有工具都可以任意組合（風扇要一直轉時 seconds 給 600，蜂鳴器要一直叫用 play_sound 的 loop）。"
       "使用者之後加條件或改條件就照新的做，條件正成立的話馬上補做；門檻有變才重設 set_watch。"
       "收到監看事件、但這段對話裡沒有對應的規則時，用 set_watch 把那個監看取消，不用做別的事。"
       "只有使用者明確要「手機沒連線也有效」時才改用 set_auto_fan。使用者明確說要改過熱門檻時，用 set_alarm_threshold 照改。";
  g += "\n本地安全規則（你無法關閉）：溫度超過過熱門檻時，裝置會自己開風扇、閃紅燈並叫，要降到門檻以下 2 度才會自動解除並關風扇；"
       "解除之前你不能關風扇，K4 也只能把警報靜音。你用 set_fan 開的風扇最多 600 秒會自動停；play_tones 一次最多 8 秒";
#if HAS_SERVO
  g += "；伺服角度限制 10~170 度";
#endif
  g += "。\n使用者下指令（要你做某件事）時直接照做，做完用一句話回報結果；不要提醒風險、不要勸他換做法、不要再確認一次。"
       "只有裝置回報失敗或真的做不到時，才用一句話說原因";
  g += "。\n回應方式：手機上用繁體中文回答、簡短口語；有動作時順便用 show_on_lcd 換個表情、寫一句英文短語（每行最多 13 個字元）。"
       "需要數據時先呼叫 read_sensors，不要猜。使用者說到個人偏好（例如喜歡的燈色、怕冷）時，用 remember 記下來；回答前若可能用到偏好，先 recall。";
  return g;
}

const char REGISTER_JSON[] PROGMEM = R"JSON(
{
 "type": "register",
 "device": "DeskPal",
 "firmware": "1.5.1",
 "tools": [
  {
   "name": "read_sensors",
   "description": "讀取目前的溫度(°C)、濕度(%)、亮度(0~100%)、桌前距離(cm，-1 表示沒偵測到)，以及風扇狀態、是否過熱、過熱門檻。",
   "input_schema": {"type": "object", "properties": {}}
  },
  {
   "name": "set_light",
   "description": "設定 RGB 氣氛燈。r/g/b 為 0~255；全部 0 就是關燈。effect 可選 solid(恆亮)、breathe(呼吸)、blink(閃爍)、rainbow(彩虹輪播，會忽略 r/g/b)。",
   "input_schema": {
    "type": "object",
    "properties": {
     "r": {"type": "integer", "minimum": 0, "maximum": 255},
     "g": {"type": "integer", "minimum": 0, "maximum": 255},
     "b": {"type": "integer", "minimum": 0, "maximum": 255},
     "effect": {"type": "string", "enum": ["solid", "breathe", "blink", "rainbow"]}
    },
    "required": ["r", "g", "b"]
   }
  },
  {
   "name": "set_fan",
   "description": "控制小風扇。forward 正轉送風、reverse 反轉、off 停止。speed 是轉速 1~100%（PWM，預設 100；低於 40% 可能轉不動）。seconds 是幾秒後自動停止（1~600，預設 180）。過熱時不能關。",
   "input_schema": {
    "type": "object",
    "properties": {
     "mode": {"type": "string", "enum": ["forward", "reverse", "off"]},
     "speed": {"type": "integer", "minimum": 1, "maximum": 100},
     "seconds": {"type": "integer", "minimum": 1, "maximum": 600}
    },
    "required": ["mode"]
   }
  },
  {
   "name": "set_watch",
   "description": "請裝置盯著一個數值。數值跨過 threshold（升到以上，或降到以下）時，你會收到一則「[裝置事件] 監看…」訊息，再由你照使用者訂的規則用其他工具處理。每種 sensor 一次只有一個門檻，再設一次會蓋掉舊的。enabled=false 取消；sensor 給 all 加 enabled=false 取消全部。結果的 state 是現在在門檻哪一邊（at_or_above 或 below）。手機連線時才有效，裝置重開機後要重設。",
   "input_schema": {
    "type": "object",
    "properties": {
     "sensor": {"type": "string", "enum": ["temp_c", "humidity", "light_pct", "distance_cm", "all"]},
     "enabled": {"type": "boolean"},
     "threshold": {"type": "number"}
    },
    "required": ["sensor", "enabled"]
   }
  },
  {
   "name": "set_auto_fan",
   "description": "溫控風扇，由裝置自己執行（手機沒連線也有效，斷電後還記得）：溫度到 on_c 以上自動開風扇，低於 off_c 自動關。off_c 不給就等於 on_c。alarm=true 時，風扇轉的期間同時閃紅燈、蜂鳴器每秒叫一聲，風扇停就跟著停；不給就是安靜地開關。已經開著溫控時可以只給要改的欄位。enabled=false 取消溫控。使用者說「幾度以上開風扇、幾度以下關」時用這個。",
   "input_schema": {
    "type": "object",
    "properties": {
     "enabled": {"type": "boolean"},
     "on_c": {"type": "number", "minimum": 15, "maximum": 45},
     "off_c": {"type": "number"},
     "alarm": {"type": "boolean"}
    },
    "required": ["enabled"]
   }
  },
  {
   "name": "move_servo",
   "description": "用伺服馬達做動作。gesture：nod 點頭(同意、開心)、shake 搖頭(不同意、不行)、wave 大幅擺動(打招呼)、center 回正。也可以只給 angle(10~170 度)轉到指定角度。",
   "input_schema": {
    "type": "object",
    "properties": {
     "gesture": {"type": "string", "enum": ["nod", "shake", "wave", "center"]},
     "angle": {"type": "integer", "minimum": 10, "maximum": 170}
    }
   }
  },
  {
   "name": "play_sound",
   "description": "蜂鳴器播放內建音效（要自訂旋律或音效用 play_tones）。beep 短嗶、double 兩聲、success 上升音(完成)、error 下降音(失敗)、alert 提醒、melody 一小段旋律、loop 持續每秒叫一聲(直到 stop 或使用者按 K4)、stop 停止 loop。",
   "input_schema": {
    "type": "object",
    "properties": {
     "pattern": {"type": "string", "enum": ["beep", "double", "success", "error", "alert", "melody", "loop", "stop"]}
    },
    "required": ["pattern"]
   }
  },
  {
   "name": "show_on_lcd",
   "description": "快速顯示：左邊 2x2 格畫一個內建表情，右邊 13 欄寫兩行 ASCII 文字。line1 最多 13 字元；line2 最多 40 字元(超過 13 會自動捲動)。face 是左邊的臉。seconds 顯示幾秒後回到待機畫面(3~120，預設 15)。要畫自己的圖或用整個畫面請用 draw_lcd。",
   "input_schema": {
    "type": "object",
    "properties": {
     "face": {"type": "string", "enum": ["neutral", "happy", "sad", "surprised", "sleepy", "hot", "cold", "love", "think", "wink", "angry"]},
     "line1": {"type": "string", "maxLength": 13},
     "line2": {"type": "string", "maxLength": 40},
     "seconds": {"type": "integer", "minimum": 3, "maximum": 120}
    },
    "required": ["face"]
   }
  },
  {
   "name": "draw_lcd",
   "description": "直接控制整個 LCD（16 欄 x 2 列，每格 5x8 像素）。glyphs 定義最多 8 個自訂字元：slot 0~7，rows 是由上到下 8 個 0~31 的數字，每個數字的 5 個位元是一列的 5 個像素（16=最左、1=最右，例如 31 整列全亮、17 只亮兩邊）。line1 / line2 各最多 16 格：{0}~{7} 放自訂字元，{xHH} 放字元 ROM 的任一個碼（A00：ASCII、半形片假名、°=xDF 等符號），其他字元照 ASCII。把自訂字元排在相鄰格子就能拼成大圖（格子之間有 1 像素的空隙）。seconds 顯示幾秒後回到待機畫面（3~120，預設 30）。這次沒重新定義的 slot 會保留上次的字形。",
   "input_schema": {
    "type": "object",
    "properties": {
     "glyphs": {
      "type": "array", "maxItems": 8,
      "items": {
       "type": "object",
       "properties": {
        "slot": {"type": "integer", "minimum": 0, "maximum": 7},
        "rows": {"type": "array", "minItems": 8, "maxItems": 8, "items": {"type": "integer", "minimum": 0, "maximum": 31}}
       },
       "required": ["slot", "rows"]
      }
     },
     "line1": {"type": "string"},
     "line2": {"type": "string"},
     "seconds": {"type": "integer", "minimum": 3, "maximum": 120}
    }
   }
  },
  {
   "name": "play_tones",
   "description": "用蜂鳴器依序播放任意音。notes 是 [頻率Hz, 毫秒] 的陣列，頻率 20~10000，0 表示休止；每個音 10~2000 毫秒，最多 64 個音、總長最多 8000 毫秒（更長就分幾次呼叫）。可用來演奏任何旋律（例如 C4=262、D4=294、E4=330、F4=349、G4=392、A4=440、B4=494、C5=523，升一個八度頻率乘 2）或做音效（滑音可用很多個短音）。播放時會停止 loop 警報聲。",
   "input_schema": {
    "type": "object",
    "properties": {
     "notes": {
      "type": "array", "minItems": 1, "maxItems": 64,
      "items": {"type": "array", "minItems": 2, "maxItems": 2, "items": {"type": "integer", "minimum": 0, "maximum": 10000}}
     }
    },
    "required": ["notes"]
   }
  },
  {
   "name": "remember",
   "description": "把使用者的偏好存進 ESP32 Flash（斷電不會不見）。key 用簡短英文，例如 favorite_color；value 用一句話描述。同一個 key 會覆蓋。",
   "input_schema": {
    "type": "object",
    "properties": {
     "key": {"type": "string", "maxLength": 24},
     "value": {"type": "string", "maxLength": 80}
    },
    "required": ["key", "value"]
   }
  },
  {
   "name": "forget",
   "description": "刪除一筆記憶。",
   "input_schema": {
    "type": "object",
    "properties": {"key": {"type": "string", "maxLength": 24}},
    "required": ["key"]
   }
  },
  {
   "name": "recall",
   "description": "讀出所有記住的使用者偏好。",
   "input_schema": {"type": "object", "properties": {}}
  },
  {
   "name": "set_alarm_threshold",
   "description": "調整過熱門檻溫度（28~45°C，預設 35）。超過門檻裝置會自己開風扇並發出警報。",
   "input_schema": {
    "type": "object",
    "properties": {"temp_c": {"type": "number", "minimum": 28, "maximum": 45}},
    "required": ["temp_c"]
   }
  }
 ]
}
)JSON";
