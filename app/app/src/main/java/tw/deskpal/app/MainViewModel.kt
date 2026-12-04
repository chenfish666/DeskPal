package tw.deskpal.app

import android.annotation.SuppressLint
import android.app.Application
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.Context
import android.speech.tts.TextToSpeech
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.anthropic.errors.AnthropicIoException
import com.anthropic.errors.AnthropicServiceException
import com.anthropic.errors.PermissionDeniedException
import com.anthropic.errors.RateLimitException
import com.anthropic.errors.UnauthorizedException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeout
import org.json.JSONObject
import java.util.Locale
import java.util.concurrent.atomic.AtomicInteger

enum class Role { USER, ASSISTANT, TOOL, EVENT, ERROR }

data class ChatItem(val role: Role, val text: String, val ok: Boolean = true)

/** App 設定，存在手機裡（API key 只存在這支手機，不會上傳到其他地方）。 */
class Settings(context: Context) {
    private val sp = context.getSharedPreferences("deskpal", Context.MODE_PRIVATE)
    var apiKey: String
        get() = sp.getString("api_key", "") ?: ""
        set(v) = sp.edit().putString("api_key", v.trim()).apply()
    var model: String
        get() = sp.getString("model", ClaudeAgent.DEFAULT_MODEL) ?: ClaudeAgent.DEFAULT_MODEL
        set(v) = sp.edit().putString("model", v.trim().ifEmpty { ClaudeAgent.DEFAULT_MODEL }).apply()
    var effort: String
        get() = sp.getString("effort", "low") ?: "low"
        set(v) = sp.edit().putString("effort", v).apply()
    var speak: Boolean
        get() = sp.getBoolean("speak", true)
        set(v) = sp.edit().putBoolean("speak", v).apply()
    var greet: Boolean
        get() = sp.getBoolean("greet", false)
        set(v) = sp.edit().putBoolean("greet", v).apply()
    var lastDevice: String
        get() = sp.getString("last_device", "") ?: ""
        set(v) = sp.edit().putString("last_device", v).apply()
}

class MainViewModel(app: Application) : AndroidViewModel(app) {
    val settings = Settings(app)
    val items = mutableStateListOf<ChatItem>()
    var link by mutableStateOf(BtLink.State.DISCONNECTED)
        private set
    var device by mutableStateOf<DeviceInfo?>(null)
        private set
    var telemetry by mutableStateOf<JSONObject?>(null)
        private set
    var busy by mutableStateOf(false)
        private set

    private val agent = ClaudeAgent()
    private val pending = HashMap<String, CompletableDeferred<JSONObject>>()
    private val nextId = AtomicInteger(1)

    private val bt = BtLink(
        scope = viewModelScope,
        onLine = { line -> viewModelScope.launch(Dispatchers.Main) { handleLine(line) } },
        onState = { st -> viewModelScope.launch(Dispatchers.Main) { onLinkState(st) } },
    )

    private var tts: TextToSpeech? = null
    private var ttsReady = false

    init {
        tts = TextToSpeech(app) { status ->
            if (status == TextToSpeech.SUCCESS) {
                tts?.language = Locale.TAIWAN
                ttsReady = true
            }
        }
        items += ChatItem(Role.EVENT, "嗨！先按上方「連線」連到 DeskPal，再跟我說話。")
    }

    // ---------------- 藍牙 ----------------

    @SuppressLint("MissingPermission")
    fun pairedDevices(): List<BluetoothDevice> {
        val adapter = getApplication<Application>().getSystemService(BluetoothManager::class.java)?.adapter
            ?: return emptyList()
        if (!adapter.isEnabled) return emptyList()
        return adapter.bondedDevices
            .sortedWith(compareByDescending<BluetoothDevice> { it.name?.startsWith("DeskPal") == true }.thenBy { it.name ?: "" })
    }

    fun bluetoothEnabled(): Boolean =
        getApplication<Application>().getSystemService(BluetoothManager::class.java)?.adapter?.isEnabled == true

    @SuppressLint("MissingPermission")
    fun connect(dev: BluetoothDevice) {
        viewModelScope.launch {
            try {
                bt.connect(dev)
                settings.lastDevice = dev.address
                bt.send(JSONObject().put("type", "hello").toString())
            } catch (e: Exception) {
                items += ChatItem(Role.ERROR, e.message ?: "藍牙連線失敗")
            }
        }
    }

    /** App 開啟時，自動連上次用過的裝置。 */
    fun autoConnect() {
        if (link != BtLink.State.DISCONNECTED || settings.lastDevice.isEmpty()) return
        pairedDevices().firstOrNull { it.address == settings.lastDevice }?.let { connect(it) }
    }

    fun disconnect() = bt.disconnect()

    private fun onLinkState(st: BtLink.State) {
        val was = link
        link = st
        if (st == BtLink.State.DISCONNECTED) {
            if (was == BtLink.State.CONNECTED) items += ChatItem(Role.EVENT, "裝置已斷線")
            device = null
            telemetry = null
            pending.values.forEach { it.completeExceptionally(IllegalStateException("裝置已斷線")) }
            pending.clear()
        }
    }

    private fun sendToDevice(obj: JSONObject) {
        if (link != BtLink.State.CONNECTED) return
        viewModelScope.launch {
            try {
                bt.send(obj.toString())
            } catch (_: Exception) {
            }
        }
    }

    fun setAiState(state: String) = sendToDevice(JSONObject().put("type", "ai_state").put("state", state))

    private fun handleLine(line: String) {
        val msg = try {
            JSONObject(line)
        } catch (_: Exception) {
            return   // 不是 JSON（例如 help 的文字），忽略
        }
        when (msg.optString("type")) {
            "register" -> {
                val arr = msg.optJSONArray("tools")
                val tools = (0 until (arr?.length() ?: 0)).map { arr!!.getJSONObject(it) }
                val info = DeviceInfo(
                    name = msg.optString("device", "DeskPal"),
                    firmware = msg.optString("firmware", "?"),
                    guide = msg.optString("guide"),
                    tools = tools,
                )
                device = info
                items += ChatItem(Role.EVENT, "已連上 ${info.name}（韌體 ${info.firmware}，${tools.size} 個工具）")
            }
            "result" -> pending.remove(msg.optString("id"))?.complete(msg)
            "telemetry" -> telemetry = msg
            "event" -> onDeviceEvent(msg)
        }
    }

    private fun onDeviceEvent(msg: JSONObject) {
        val name = msg.optString("event")
        val text = msg.optString("text")
        val detail = msg.optString("detail")
        if (text.isEmpty()) {
            if (detail.isNotEmpty()) items += ChatItem(Role.EVENT, "📟 $detail")
            return
        }
        items += ChatItem(Role.EVENT, "📟 $text")
        if (name == "approach" && !settings.greet) return
        if (busy) {
            items += ChatItem(Role.EVENT, "（AI 正在回答上一題，這個事件先略過）")
            return
        }
        ask("[裝置事件] $text", showAsUser = false)
    }

    /** 給 Claude 用的工具執行器：透過藍牙請 ESP32 執行，等它回報結果。 */
    private suspend fun callDevice(tool: String, input: JSONObject): ToolOutcome {
        if (link != BtLink.State.CONNECTED || device == null) {
            return ToolOutcome(false, "裝置沒有連線，請使用者先在 App 按「連線」")
        }
        val id = nextId.getAndIncrement().toString()
        val wait = CompletableDeferred<JSONObject>()
        pending[id] = wait
        bt.send(JSONObject().put("type", "call").put("id", id).put("tool", tool).put("input", input).toString())
        val res = try {
            withTimeout(15_000) { wait.await() }
        } catch (e: TimeoutCancellationException) {
            pending.remove(id)
            return ToolOutcome(false, "裝置 15 秒內沒有回應")
        }
        val result = res.optJSONObject("result") ?: JSONObject()
        return if (res.optBoolean("ok")) {
            ToolOutcome(true, result.toString())
        } else {
            val extra = if (result.length() > 0) " $result" else ""
            ToolOutcome(false, res.optString("error", "失敗") + extra)
        }
    }

    // ---------------- 對話 ----------------

    fun ask(text: String, showAsUser: Boolean = true) {
        val question = text.trim()
        if (question.isEmpty() || busy) return
        if (settings.apiKey.isEmpty()) {
            items += ChatItem(Role.ERROR, "還沒有設定 Claude API key，請按右上角「設定」。")
            return
        }
        if (showAsUser) items += ChatItem(Role.USER, question)
        busy = true
        setAiState("thinking")
        viewModelScope.launch {
            try {
                agent.runTurn(
                    cfg = AgentConfig(settings.apiKey, settings.model, settings.effort),
                    userText = question,
                    device = device,
                    runTool = ::callDevice,
                    onStep = { step ->
                        when (step) {
                            is AgentStep.Say -> {
                                items += ChatItem(Role.ASSISTANT, step.text)
                                speak(step.text)
                            }
                            is AgentStep.ToolUsed -> items += ChatItem(
                                Role.TOOL,
                                "🔧 ${step.name} ${shorten(step.input)} → ${shorten(step.result)}",
                                ok = step.ok,
                            )
                        }
                    },
                )
            } catch (e: UnauthorizedException) {
                items += ChatItem(Role.ERROR, "API key 不正確（401），請到「設定」檢查。")
            } catch (e: PermissionDeniedException) {
                items += ChatItem(Role.ERROR, "這把 API key 沒有權限使用這個模型（403）。")
            } catch (e: RateLimitException) {
                items += ChatItem(Role.ERROR, "呼叫太頻繁或額度用完了（429），稍等一下再試。")
            } catch (e: AnthropicServiceException) {
                items += ChatItem(Role.ERROR, "Claude API 錯誤（${e.statusCode()}）：${e.message}")
            } catch (e: AnthropicIoException) {
                items += ChatItem(Role.ERROR, "網路連不上 Claude，請檢查手機網路。")
            } catch (e: Exception) {
                items += ChatItem(Role.ERROR, "發生錯誤：${e.message}")
            } finally {
                busy = false
                setAiState("idle")
            }
        }
    }

    fun newConversation() {
        if (busy) return
        agent.reset()
        items.clear()
        items += ChatItem(Role.EVENT, "開始新的對話")
    }

    private fun speak(text: String) {
        if (settings.speak && ttsReady) tts?.speak(text, TextToSpeech.QUEUE_ADD, null, text.hashCode().toString())
    }

    fun stopSpeaking() {
        tts?.stop()
    }

    private fun shorten(s: String, max: Int = 80) = if (s.length <= max) s else s.take(max) + "…"

    override fun onCleared() {
        bt.disconnect()
        tts?.shutdown()
        super.onCleared()
    }
}
