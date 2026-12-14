package tw.deskpal.app

/** 設定裡可以選的 Claude 模型（2026-12 的模型清單）。 */
object Models {
    data class Choice(val id: String, val label: String)

    val choices = listOf(
        Choice("claude-opus-5-5", "Claude Opus 5.5（預設，聰明又不太貴）"),
        Choice("claude-fable-5-2", "Claude Fable 5.2（最強，最貴）"),
        Choice("claude-fable-5-1", "Claude Fable 5.1"),
        Choice("claude-sonnet-5-5", "Claude Sonnet 5.5（快、便宜）"),
        Choice("claude-haiku-5-5", "Claude Haiku 5.5（最快、最便宜）"),
        Choice("claude-opus-5", "Claude Opus 5"),
        Choice("claude-sonnet-5", "Claude Sonnet 5"),
        Choice("claude-opus-4-8", "Claude Opus 4.8"),
        Choice("claude-opus-4-7", "Claude Opus 4.7"),
        Choice("claude-sonnet-4-6", "Claude Sonnet 4.6"),
    )

    /** 伺服器端的拒絕後換模型重試（fallbacks）只有這些模型支援，其他模型送了會出錯。 */
    private val withFallback = setOf(
        "claude-fable-5-2", "claude-fable-5-1", "claude-opus-5-5", "claude-opus-5", "claude-sonnet-5-5",
    )

    fun supportsFallback(id: String) = id in withFallback

    fun labelOf(id: String) = choices.firstOrNull { it.id == id }?.label ?: id
}
