package tw.deskpal.app

import com.anthropic.client.AnthropicClient
import com.anthropic.client.okhttp.AnthropicOkHttpClient
import com.anthropic.core.JsonArray
import com.anthropic.core.JsonBoolean
import com.anthropic.core.JsonNumber
import com.anthropic.core.JsonObject
import com.anthropic.core.JsonString
import com.anthropic.core.JsonValue
import com.anthropic.models.messages.CacheControlEphemeral
import com.anthropic.models.messages.ContentBlockParam
import com.anthropic.models.messages.MessageCreateParams
import com.anthropic.models.messages.MessageParam
import com.anthropic.models.messages.OutputConfig
import com.anthropic.models.messages.StopReason
import com.anthropic.models.messages.TextBlockParam
import com.anthropic.models.messages.Tool
import com.anthropic.models.messages.ToolResultBlockParam
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** ESP32 連上時送來的自我介紹。 */
data class DeviceInfo(
    val name: String,
    val firmware: String,
    val guide: String,
    val tools: List<JSONObject>,
)

data class AgentConfig(val apiKey: String, val model: String, val effort: String)

/** 工具執行結果：ok = false 時 content 是錯誤說明，會以 is_error 回給 Claude。 */
data class ToolOutcome(val ok: Boolean, val content: String)

sealed interface AgentStep {
    data class Say(val text: String) : AgentStep
    data class ToolUsed(val name: String, val input: String, val ok: Boolean, val result: String) : AgentStep
}

/**
 * 和 Claude 對話的部分：把 ESP32 的工具清單交給 Claude，
 * Claude 要用工具時呼叫 [runTool]（由 ViewModel 透過藍牙送給 ESP32），
 * 一直到 Claude 不再呼叫工具為止。
 */
class ClaudeAgent {
    private var client: AnthropicClient? = null
    private var clientKey: String? = null
    private val history = mutableListOf<MessageParam>()
    private var lastSetup: String? = null

    fun reset() = history.clear()

    /**
     * 把紀錄裡 Claude 的思考區塊拿掉。思考區塊綁定當時的 system、工具清單和模型，
     * 這些一變（例如裝置剛連上或斷線）再把舊的送回去，API 會回 400。
     */
    private fun dropThinking() {
        for (i in history.indices) {
            val m = history[i]
            if (!m.isAssistant() || !m.content().isContentBlockParams()) continue
            val blocks = m.content().asContentBlockParams()
            val kept = blocks.filterNot { it.isThinking() || it.isRedactedThinking() }
            if (kept.size != blocks.size) {
                history[i] = MessageParam.ofAssistantOfContentBlockParams(
                    kept.ifEmpty { listOf(ContentBlockParam.ofText("（沒有回答）")) }
                )
            }
        }
    }

    private fun clientFor(key: String): AnthropicClient {
        val c = client
        if (c != null && clientKey == key) return c
        c?.close()
        return AnthropicOkHttpClient.builder().apiKey(key).build().also {
            client = it
            clientKey = key
        }
    }

    suspend fun runTurn(
        cfg: AgentConfig,
        userText: String,
        device: DeviceInfo?,
        runTool: suspend (name: String, input: JSONObject) -> ToolOutcome,
        onStep: suspend (AgentStep) -> Unit,
    ) {
        val api = clientFor(cfg.apiKey)
        val tools = buildTools(device)
        val system = buildSystem(device)
        val setup = "${cfg.model}\n$system\n${device?.tools}"
        if (setup != lastSetup) {
            dropThinking()
            lastSetup = setup
        }
        val mark = history.size
        history.add(userText(userText))
        try {
            repeat(MAX_ROUNDS) {
                val builder = MessageCreateParams.builder()
                    .model(cfg.model)
                    .maxTokens(16000L)
                    .systemOfTextBlockParams(
                        listOf(
                            TextBlockParam.builder()
                                .text(system)
                                .cacheControl(CacheControlEphemeral.builder().build())
                                .build()
                        )
                    )
                    .messages(history.toList())
                    .outputConfig(OutputConfig.builder().effort(effortOf(cfg.effort)).build())
                    // 對話越來越長時，重複的部分走快取，比較便宜
                    .cacheControl(CacheControlEphemeral.builder().build())
                // 萬一被安全分類器拒絕，伺服器自動換模型重試（只有部分模型支援）
                if (Models.supportsFallback(cfg.model)) {
                    builder.putAdditionalHeader("anthropic-beta", "server-side-fallback-2026-07-01")
                        .putAdditionalBodyProperty("fallbacks", JsonValue.from("default"))
                }
                tools.forEach { builder.addTool(it) }

                val response = withContext(Dispatchers.IO) { api.messages().create(builder.build()) }
                history.add(response.toParam())

                val results = mutableListOf<ContentBlockParam>()
                for (block in response.content()) {
                    val text = block.text().map { it.text() }.orElse("")
                    if (text.isNotBlank()) onStep(AgentStep.Say(text.trim()))

                    val use = block.toolUse().orElse(null) ?: continue
                    val input = JSONObject(plainOf(use._input()) as? Map<*, *> ?: emptyMap<String, Any>())
                    val outcome = if (use.name() == LOCAL_TIME_TOOL) {
                        ToolOutcome(true, phoneTime())
                    } else {
                        try {
                            runTool(use.name(), input)
                        } catch (e: Exception) {
                            ToolOutcome(false, "工具執行失敗：${e.message}")
                        }
                    }
                    onStep(AgentStep.ToolUsed(use.name(), input.toString(), outcome.ok, outcome.content))
                    results += ContentBlockParam.ofToolResult(
                        ToolResultBlockParam.builder()
                            .toolUseId(use.id())
                            .content(outcome.content)
                            .isError(!outcome.ok)
                            .build()
                    )
                }

                val stop = response.stopReason().orElse(null)
                if (results.isNotEmpty()) {
                    history.add(MessageParam.ofUserOfContentBlockParams(results))
                    return@repeat   // 把工具結果交回 Claude，繼續下一輪
                }
                when (stop) {
                    StopReason.REFUSAL -> onStep(AgentStep.Say("（這個要求我沒辦法處理）"))
                    StopReason.MAX_TOKENS -> onStep(AgentStep.Say("（回答太長，被截斷了）"))
                    else -> {}
                }
                return
            }
            onStep(AgentStep.Say("（這一輪用了太多次工具，先停在這裡）"))
        } catch (e: Exception) {
            // 失敗的這一輪整個拿掉，下次對話才不會卡在缺少工具結果的狀態
            while (history.size > mark) history.removeAt(history.lastIndex)
            throw e
        }
    }

    private fun userText(text: String): MessageParam =
        MessageParam.ofUserOfContentBlockParams(
            listOf(ContentBlockParam.ofText(TextBlockParam.builder().text(text).build()))
        )

    private fun buildSystem(device: DeviceInfo?): String = buildString {
        append(
            """
            你是 DeskPal，一個住在使用者書桌上 ESP32 小裝置裡的 AI 夥伴。
            使用者透過手機 App 跟你說話，可能是語音轉文字，偶爾會有錯字，請自行理解。
            App 會把你的回答念出來，所以請用繁體中文、口語、簡短（通常一到三句），
            不要用 Markdown、條列或 emoji。
            以「[裝置事件]」開頭的訊息不是使用者打的字，而是裝置偵測到的事情，請針對事件回應。
            需要日期或時間時呼叫 get_time。

            你是一個用自然語言溝通的助手，不是指令執行器。每則訊息先判斷是哪一種，再照下面的方式回應：
            1. 指令（要你做某件事，例如開風扇、換燈色、畫圖、放音樂）：直接用工具做完，用一句話回報結果。不要提醒風險、不要勸他換做法、不要反問，也不用再提議別的事。
            2. 問題或閒聊（例如問溫濕度、問你過得好嗎、說好累）：先直接回答（要數據就先讀感測器）。接著如果跟他的狀況有關，像朋友一樣多說一句：關心他的感受，或提議一件你能用硬體幫他做的具體事情，例如「有點悶耶，要不要我開風扇吹一下？」「好像有點暗，要我把燈調亮嗎？」「累的話我放首輕鬆的小曲給你聽？」。一次最多提一件，不要每句都問；他看起來只想要答案、或話題跟環境無關時就不用問。
            3. 回覆你上一句的提議（例如「好」「要」「可以啊」「不用」）：答應就馬上照你剛剛提議的內容做，不用再確認；拒絕就簡短回一句，不要再推銷。
            [裝置事件] 照事件內容處理；按鍵、有人靠近這類事件可以像第 2 種一樣自然地帶一句關心或提議，監看規則觸發時就照規則做完回報，不用提議。
            """.trimIndent()
        )
        append("\n\n")
        if (device == null) {
            append("目前 ESP32 裝置沒有連線，你只能聊天，沒辦法讀感測器或控制硬體。使用者要你控制硬體時，請他先在 App 上方按「連線」。")
        } else {
            append("以下是裝置自己提供的說明（裝置名稱 ${device.name}，韌體 ${device.firmware}）：\n")
            append("<device_guide>\n${device.guide}\n</device_guide>")
        }
        append(
            "\n\n" + """
            使用者在這段對話裡訂下的規矩（例如「從現在開始…」「以後都…」「不要再…」），效力高於上面的預設回應方式和裝置說明裡的建議。
            規矩訂下之後，之後每一次回應都要照做，包含回應「[裝置事件]」的時候，一直到使用者改掉、取消或開新對話為止；新舊規矩衝突時以新的為準。
            每次回應前先想一下這段對話裡有哪些規矩還有效。只有裝置的本地安全規則不會被使用者的規矩蓋過。
            """.trimIndent()
        )
    }

    private fun buildTools(device: DeviceInfo?): List<Tool> {
        val list = mutableListOf<Tool>()
        device?.tools?.forEach { list += toolOf(it) }
        list += toolOf(
            JSONObject()
                .put("name", LOCAL_TIME_TOOL)
                .put("description", "取得手機目前的日期、星期與時間。")
                .put("input_schema", JSONObject().put("type", "object").put("properties", JSONObject()))
        )
        return list
    }

    /** 把 ESP32 給的 Claude 格式工具（JSON）轉成 SDK 的 Tool。 */
    private fun toolOf(spec: JSONObject): Tool {
        val schema = spec.optJSONObject("input_schema") ?: JSONObject()
        val props = schema.optJSONObject("properties") ?: JSONObject()
        val pb = Tool.InputSchema.Properties.builder()
        props.keys().forEach { key -> pb.putAdditionalProperty(key, JsonValue.from(plainOf(props.get(key)))) }
        val sb = Tool.InputSchema.builder().properties(pb.build())
        schema.optJSONArray("required")?.let { arr ->
            sb.required((0 until arr.length()).map { arr.getString(it) })
        }
        return Tool.builder()
            .name(spec.getString("name"))
            .description(spec.optString("description"))
            .inputSchema(sb.build())
            .build()
    }

    private fun phoneTime(): String {
        val f = SimpleDateFormat("yyyy-MM-dd EEEE HH:mm", Locale.TAIWAN)
        return "手機時間：" + f.format(Date())
    }

    companion object {
        const val DEFAULT_MODEL = "claude-opus-5-5"
        private const val LOCAL_TIME_TOOL = "get_time"
        private const val MAX_ROUNDS = 8

        private fun effortOf(name: String): OutputConfig.Effort = when (name) {
            "medium" -> OutputConfig.Effort.MEDIUM
            "high" -> OutputConfig.Effort.HIGH
            else -> OutputConfig.Effort.LOW
        }

        /** org.json 的物件轉成一般的 Map / List，SDK 的 JsonValue.from() 看得懂。 */
        fun plainOf(v: Any?): Any? = when (v) {
            is JSONObject -> v.keys().asSequence().associateWith { plainOf(v.get(it)) }
            is JSONArray -> (0 until v.length()).map { plainOf(v.get(it)) }
            JSONObject.NULL -> null
            is JsonValue -> plainOfSdk(v)
            else -> v
        }

        /** SDK 的 JsonValue（Claude 給的工具參數）轉成 Map / List。 */
        private fun plainOfSdk(v: JsonValue): Any? = when (v) {
            is JsonString -> v.value
            is JsonNumber -> v.value
            is JsonBoolean -> v.value
            is JsonArray -> v.values.map { plainOfSdk(it) }
            is JsonObject -> v.values.mapValues { plainOfSdk(it.value) }
            else -> null
        }
    }
}
