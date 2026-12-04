package tw.deskpal.app

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothSocket
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.IOException
import java.io.OutputStream
import java.util.UUID

/**
 * 傳統藍牙序列埠（SPP）連線，和 Serial Bluetooth Terminal 用的是同一種。
 * ESP32 那邊是 BluetoothSerial，一行一則訊息。
 */
class BtLink(
    private val scope: CoroutineScope,
    private val onLine: (String) -> Unit,
    private val onState: (State) -> Unit,
) {
    enum class State { DISCONNECTED, CONNECTING, CONNECTED }

    private var socket: BluetoothSocket? = null
    private var output: OutputStream? = null
    private var reader: Job? = null

    /** 連到已配對的裝置。失敗會丟 IOException。 */
    @SuppressLint("MissingPermission")
    suspend fun connect(device: BluetoothDevice) {
        disconnect()
        onState(State.CONNECTING)
        val s = withContext(Dispatchers.IO) {
            try {
                device.createRfcommSocketToServiceRecord(SPP_UUID).also { it.connect() }
            } catch (e: IOException) {
                // 有些手機要用第 1 號通道直接連，Serial Bluetooth Terminal 也有這個備案
                try {
                    val m = device.javaClass.getMethod("createRfcommSocket", Int::class.javaPrimitiveType)
                    (m.invoke(device, 1) as BluetoothSocket).also { it.connect() }
                } catch (e2: Exception) {
                    onState(State.DISCONNECTED)
                    throw IOException("連不上 ${device.name ?: device.address}：${e.message}", e)
                }
            }
        }
        socket = s
        output = s.outputStream
        onState(State.CONNECTED)
        reader = scope.launch(Dispatchers.IO) {
            try {
                s.inputStream.bufferedReader(Charsets.UTF_8).forEachLine { line ->
                    if (line.isNotBlank()) onLine(line)
                }
            } catch (_: IOException) {
                // 對方斷線或我們主動關閉
            }
            if (socket === s) {
                socket = null
                output = null
                onState(State.DISCONNECTED)
            }
        }
    }

    /** 送出一行（會自動加上換行）。 */
    suspend fun send(line: String) = withContext(Dispatchers.IO) {
        val out = output ?: throw IOException("裝置沒有連線")
        synchronized(out) {
            out.write((line + "\n").toByteArray(Charsets.UTF_8))
            out.flush()
        }
    }

    fun disconnect() {
        val s = socket
        socket = null
        output = null
        reader?.cancel()
        reader = null
        try {
            s?.close()
        } catch (_: IOException) {
        }
        if (s != null) onState(State.DISCONNECTED)
    }

    companion object {
        /** 標準序列埠服務 UUID */
        val SPP_UUID: UUID = UUID.fromString("00001101-0000-1000-8000-00805F9B34FB")
    }
}
