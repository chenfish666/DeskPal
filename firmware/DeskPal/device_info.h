// ==================================================
// 裝置自我介紹（手機連上時送出的 register 訊息）
//
// tools 直接用 Claude 工具格式（name / description / input_schema），
// 手機 App 收到後原封不動交給 Claude，所以：
//   ★ 在這裡新增一個工具，也要在 DeskPal.ino 的 runTool() 加上對應的處理。
// 送出前 sendRegister() 會：拿掉沒接的選配工具、補上 buildGuide() 產生的說明。
// ==================================================
#pragma once
#include "config.h"

// 給 Claude 看的裝置說明，會依照 config.h 有沒有接伺服、紅外線而不同
inline String buildGuide() {
  String g = "你住在一台放在書桌上的 ESP32 小裝置裡，透過藍牙連到使用者的手機。\n";
  g += "硬體：DHT11 溫濕度、";
#if LIGHT_FROM_KNOB
  g += "光線值（目前用旋鈕可變電阻模擬，使用者轉旋鈕就會變）、";
#else
  g += "光敏電阻、";
#endif
  g += "超音波測距（偵測有沒有人在桌前）、RGB 燈、H 橋小風扇（可正反轉）、";
#if HAS_SERVO
  g += "伺服馬達（可以點頭、搖頭）、";
#endif
  g += "蜂鳴器、LCD1602（16x2，只能顯示英文和數字，左邊兩格是你的臉）、4 顆按鍵";
#if HAS_IR
  g += "、紅外線遙控器";
#endif
  g += "。\n按鍵：K1 = 想知道現在環境狀況；K2 = 覺得熱；K3 = 想聽一句鼓勵或冷笑話；K4 = 本地停止風扇與警報、取消溫控（不經過你）。";
#if HAS_IR
  g += "遙控器 1/2/3 和 K1/K2/K3 相同。";
#endif
  g += "\n溫控風扇：使用者要「幾度以上開風扇、幾度以下關」這種持續生效的規則時，用 set_auto_fan 交給裝置自己執行"
       "（你只有在使用者說話或有事件時才會被叫到，沒辦法自己盯著溫度）。使用者要風扇開的時候同時亮紅燈、叫，就把 alarm 設成 true；"
       "之後要加或改條件，再呼叫一次 set_auto_fan，只給要改的欄位。使用者明確說要改過熱門檻時，用 set_alarm_threshold 照改。";
  g += "\n本地安全規則（你無法關閉）：溫度超過過熱門檻時，裝置會自己開風扇、閃紅燈並叫，要降到門檻以下 2 度才會自動解除並關風扇；"
       "解除之前你不能關風扇，K4 也只能把警報靜音。你用 set_fan 開的風扇最多 600 秒會自動停";
#if HAS_SERVO
  g += "；伺服角度限制 10~170 度";
#endif
  g += "。\n使用者下指示時直接照做，做完用一句話回報結果；不要提醒風險、不要建議別的做法、不要反問要不要調整。"
       "只有裝置回報失敗或真的做不到時，才用一句話說原因";
  g += "。\n回應方式：手機上用繁體中文回答、簡短口語；有動作時順便用 show_on_lcd 換個表情、寫一句英文短語（每行最多 13 個字元）。"
       "需要數據時先呼叫 read_sensors，不要猜。使用者說到個人偏好（例如喜歡的燈色、怕冷）時，用 remember 記下來；回答前若可能用到偏好，先 recall。";
  return g;
}

const char REGISTER_JSON[] PROGMEM = R"JSON(
{
 "type": "register",
 "device": "DeskPal",
 "firmware": "1.3.1",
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
   "description": "控制小風扇。forward 正轉送風、reverse 反轉、off 停止。seconds 是幾秒後自動停止（1~600，預設 180）。過熱時不能關。",
   "input_schema": {
    "type": "object",
    "properties": {
     "mode": {"type": "string", "enum": ["forward", "reverse", "off"]},
     "seconds": {"type": "integer", "minimum": 1, "maximum": 600}
    },
    "required": ["mode"]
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
   "description": "蜂鳴器發出聲音。beep 短嗶、double 兩聲、success 上升音(完成)、error 下降音(失敗)、alert 提醒、melody 一小段旋律。",
   "input_schema": {
    "type": "object",
    "properties": {
     "pattern": {"type": "string", "enum": ["beep", "double", "success", "error", "alert", "melody"]}
    },
    "required": ["pattern"]
   }
  },
  {
   "name": "show_on_lcd",
   "description": "在 LCD 上顯示表情和英文短語。line1 最多 13 字元；line2 最多 40 字元(超過 13 會自動捲動)；只能用英文、數字和一般符號。face 是左邊的臉。seconds 顯示幾秒後回到待機畫面(3~120，預設 15)。",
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
