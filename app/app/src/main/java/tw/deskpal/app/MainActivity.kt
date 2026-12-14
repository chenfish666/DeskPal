package tw.deskpal.app

import android.Manifest
import android.annotation.SuppressLint
import android.content.ActivityNotFoundException
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.speech.RecognizerIntent
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExposedDropdownMenuBox
import androidx.compose.material3.ExposedDropdownMenuDefaults
import androidx.compose.material3.MenuAnchorType
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import org.json.JSONObject

class MainActivity : ComponentActivity() {
    private val vm: MainViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent { DeskPalTheme { MainScreen(vm) } }
    }
}

@Composable
fun DeskPalTheme(content: @Composable () -> Unit) {
    val dark = isSystemInDarkTheme()
    val ctx = LocalContext.current
    val colors = when {
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ->
            if (dark) dynamicDarkColorScheme(ctx) else dynamicLightColorScheme(ctx)
        dark -> darkColorScheme()
        else -> lightColorScheme()
    }
    MaterialTheme(colorScheme = colors, content = content)
}

private fun hasBtPermission(ctx: android.content.Context): Boolean =
    Build.VERSION.SDK_INT < Build.VERSION_CODES.S ||
        ContextCompat.checkSelfPermission(ctx, Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun MainScreen(vm: MainViewModel) {
    val ctx = LocalContext.current
    var input by remember { mutableStateOf("") }
    var showDevices by remember { mutableStateOf(false) }
    var showSettings by remember { mutableStateOf(vm.settings.apiKey.isEmpty()) }

    val permission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) showDevices = true
    }
    val speech = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { result ->
        val text = result.data?.getStringArrayListExtra(RecognizerIntent.EXTRA_RESULTS)?.firstOrNull()
        if (text.isNullOrBlank()) vm.setAiState("idle") else vm.ask(text)
    }

    LaunchedEffect(Unit) {
        if (hasBtPermission(ctx)) vm.autoConnect()
    }

    fun openDevices() {
        if (hasBtPermission(ctx)) showDevices = true
        else permission.launch(Manifest.permission.BLUETOOTH_CONNECT)
    }

    fun startVoice() {
        vm.stopSpeaking()
        val intent = Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
            .putExtra(RecognizerIntent.EXTRA_LANGUAGE, "zh-TW")
            .putExtra(RecognizerIntent.EXTRA_PROMPT, "跟 DeskPal 說話")
        try {
            vm.setAiState("listening")
            speech.launch(intent)
        } catch (_: ActivityNotFoundException) {
            vm.setAiState("idle")
        }
    }

    Scaffold(
        topBar = {
            TopAppBar(
                title = { Text("DeskPal", fontWeight = FontWeight.Bold) },
                actions = {
                    TextButton(onClick = {
                        if (vm.link == BtLink.State.DISCONNECTED) openDevices() else vm.disconnect()
                    }) {
                        Text(if (vm.link == BtLink.State.DISCONNECTED) "連線" else "斷線")
                    }
                    TextButton(onClick = { vm.newConversation() }) { Text("新對話") }
                    TextButton(onClick = { showSettings = true }) { Text("設定") }
                },
            )
        },
    ) { pad ->
        Column(
            Modifier
                .padding(pad)
                .fillMaxSize()
                .imePadding()
        ) {
            StatusBar(vm)
            HorizontalDivider()
            ChatList(vm.items, Modifier.weight(1f))
            if (vm.busy) {
                Row(Modifier.padding(horizontal = 16.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    CircularProgressIndicator(Modifier.size(16.dp), strokeWidth = 2.dp)
                    Spacer(Modifier.size(8.dp))
                    Text("DeskPal 思考中…", style = MaterialTheme.typography.bodySmall)
                }
            }
            Row(
                Modifier
                    .fillMaxWidth()
                    .padding(8.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                FilledTonalButton(onClick = { startVoice() }, enabled = !vm.busy) { Text("🎤") }
                Spacer(Modifier.size(8.dp))
                OutlinedTextField(
                    value = input,
                    onValueChange = { input = it },
                    modifier = Modifier.weight(1f),
                    placeholder = { Text("跟 DeskPal 說點什麼…") },
                    maxLines = 3,
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Send),
                    keyboardActions = KeyboardActions(onSend = {
                        vm.ask(input); input = ""
                    }),
                )
                Spacer(Modifier.size(8.dp))
                Button(onClick = { vm.ask(input); input = "" }, enabled = !vm.busy && input.isNotBlank()) {
                    Text("送出")
                }
            }
        }
    }

    if (showDevices) DeviceDialog(vm) { showDevices = false }
    if (showSettings) SettingsDialog(vm.settings) { showSettings = false }
}

@Composable
fun StatusBar(vm: MainViewModel) {
    val t = vm.telemetry
    val linkText = when (vm.link) {
        BtLink.State.CONNECTED -> "🟢 ${vm.device?.name ?: "已連線"}"
        BtLink.State.CONNECTING -> "🟡 連線中…"
        BtLink.State.DISCONNECTED -> "⚪ 未連線"
    }
    Column(Modifier.padding(horizontal = 16.dp, vertical = 8.dp)) {
        Text(linkText, style = MaterialTheme.typography.labelLarge)
        if (t != null) {
            Spacer(Modifier.size(4.dp))
            Text(sensorLine(t), style = MaterialTheme.typography.bodyMedium)
            if (t.optBoolean("overheat")) {
                Text(
                    "⚠️ 過熱保護中：風扇自動運轉",
                    color = MaterialTheme.colorScheme.error,
                    style = MaterialTheme.typography.bodyMedium,
                )
            }
        }
    }
}

private fun sensorLine(t: JSONObject): String {
    val temp = if (t.isNull("temp_c")) "--" else "%.1f".format(t.optDouble("temp_c"))
    val hum = if (t.isNull("humidity")) "--" else t.optInt("humidity").toString()
    val dist = t.optInt("distance_cm", -1).let { if (it < 0) "--" else "$it" }
    val fan = when (t.optString("fan")) {
        "forward" -> "正轉"
        "reverse" -> "反轉"
        else -> "關"
    }
    return "🌡 $temp°C   💧 $hum%   ☀ ${t.optInt("light_pct")}%   📏 ${dist}cm   🌀 $fan"
}

@Composable
fun ChatList(items: List<ChatItem>, modifier: Modifier) {
    val state = rememberLazyListState()
    LaunchedEffect(items.size) {
        if (items.isNotEmpty()) state.animateScrollToItem(items.lastIndex)
    }
    LazyColumn(
        modifier.fillMaxWidth(),
        state = state,
        verticalArrangement = Arrangement.spacedBy(6.dp),
        contentPadding = androidx.compose.foundation.layout.PaddingValues(12.dp),
    ) {
        items(items) { ChatRow(it) }
    }
}

@Composable
fun ChatRow(item: ChatItem) {
    val c = MaterialTheme.colorScheme
    when (item.role) {
        Role.USER, Role.ASSISTANT -> {
            val mine = item.role == Role.USER
            Box(Modifier.fillMaxWidth(), contentAlignment = if (mine) Alignment.CenterEnd else Alignment.CenterStart) {
                Text(
                    item.text,
                    modifier = Modifier
                        .widthIn(max = 300.dp)
                        .background(
                            if (mine) c.primaryContainer else c.surfaceVariant,
                            RoundedCornerShape(16.dp),
                        )
                        .padding(horizontal = 14.dp, vertical = 10.dp),
                    color = if (mine) c.onPrimaryContainer else c.onSurfaceVariant,
                    fontSize = 16.sp,
                )
            }
        }
        Role.TOOL -> Text(
            (if (item.ok) "" else "✗ ") + item.text,
            style = MaterialTheme.typography.bodySmall,
            color = if (item.ok) c.outline else c.error,
        )
        Role.EVENT -> Text(
            item.text,
            modifier = Modifier.fillMaxWidth(),
            textAlign = TextAlign.Center,
            style = MaterialTheme.typography.bodySmall,
            color = c.secondary,
        )
        Role.ERROR -> Text(
            item.text,
            modifier = Modifier
                .fillMaxWidth()
                .background(c.errorContainer, RoundedCornerShape(8.dp))
                .padding(10.dp),
            color = c.onErrorContainer,
            style = MaterialTheme.typography.bodyMedium,
        )
    }
}

@SuppressLint("MissingPermission")
@Composable
fun DeviceDialog(vm: MainViewModel, onDismiss: () -> Unit) {
    val devices = remember { vm.pairedDevices() }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("選擇已配對的裝置") },
        text = {
            Column {
                when {
                    !vm.bluetoothEnabled() -> Text("藍牙沒有開，請先到手機設定打開藍牙。")
                    devices.isEmpty() -> Text("沒有已配對的裝置。請先到手機的藍牙設定和「DeskPal」配對。")
                    else -> devices.forEach { d ->
                        Column(
                            Modifier
                                .fillMaxWidth()
                                .clickable { vm.connect(d); onDismiss() }
                                .padding(vertical = 10.dp)
                        ) {
                            Text(d.name ?: "(沒有名稱)", fontWeight = FontWeight.Medium)
                            Text(d.address, style = MaterialTheme.typography.bodySmall, color = Color.Gray)
                        }
                    }
                }
            }
        },
        confirmButton = { TextButton(onClick = onDismiss) { Text("關閉") } },
    )
}

/** 模型下拉選單；之前手動輸入、不在清單裡的模型也會列出來。 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ModelPicker(model: String, onPick: (String) -> Unit) {
    var open by remember { mutableStateOf(false) }
    val ids = Models.choices.map { it.id }.let { if (model in it) it else listOf(model) + it }
    ExposedDropdownMenuBox(expanded = open, onExpandedChange = { open = it }) {
        OutlinedTextField(
            value = Models.labelOf(model), onValueChange = {},
            readOnly = true, singleLine = true,
            label = { Text("模型") },
            trailingIcon = { ExposedDropdownMenuDefaults.TrailingIcon(expanded = open) },
            modifier = Modifier.menuAnchor(MenuAnchorType.PrimaryNotEditable).fillMaxWidth(),
        )
        ExposedDropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            ids.forEach { id ->
                DropdownMenuItem(
                    text = { Text(Models.labelOf(id)) },
                    onClick = { onPick(id); open = false },
                )
            }
        }
    }
}

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun SettingsDialog(settings: Settings, onDismiss: () -> Unit) {
    var key by remember { mutableStateOf(settings.apiKey) }
    var model by remember { mutableStateOf(settings.model) }
    var effort by remember { mutableStateOf(settings.effort) }
    var speak by remember { mutableStateOf(settings.speak) }
    var greet by remember { mutableStateOf(settings.greet) }
    val efforts = listOf("low" to "快", "medium" to "中", "high" to "深思")

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("設定") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                OutlinedTextField(
                    value = key, onValueChange = { key = it },
                    label = { Text("Claude API key") },
                    singleLine = true,
                    visualTransformation = PasswordVisualTransformation(),
                )
                ModelPicker(model) { model = it }
                Text("思考程度（越深越慢、越貴）", style = MaterialTheme.typography.labelMedium)
                SingleChoiceSegmentedButtonRow {
                    efforts.forEachIndexed { i, (value, label) ->
                        SegmentedButton(
                            selected = effort == value,
                            onClick = { effort = value },
                            shape = SegmentedButtonDefaults.itemShape(i, efforts.size),
                        ) { Text(label) }
                    }
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text("念出回答", Modifier.weight(1f))
                    Switch(checked = speak, onCheckedChange = { speak = it })
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text("有人靠近時主動打招呼\n（每次會呼叫一次 API）", Modifier.weight(1f))
                    Switch(checked = greet, onCheckedChange = { greet = it })
                }
            }
        },
        confirmButton = {
            TextButton(onClick = {
                settings.apiKey = key
                settings.model = model
                settings.effort = effort
                settings.speak = speak
                settings.greet = greet
                onDismiss()
            }) { Text("儲存") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("取消") } },
    )
}
