package com.demo.macrobridge

import android.content.pm.PackageManager
import android.os.Bundle
import android.widget.*
import androidx.appcompat.app.AppCompatActivity
import rikka.shizuku.Shizuku
import java.io.File

class MainActivity : AppCompatActivity() {

    private lateinit var statusText: TextView
    private lateinit var eventInput: EditText
    private lateinit var delaySeek: SeekBar
    private lateinit var delayLabel: TextView
    private lateinit var triggerSpinner: Spinner
    private lateinit var aimSpinner: Spinner
    private lateinit var attackSpinner: Spinner

    private val reqCode = 1001

    private val keyOptions = listOf(
        "L1 (肩键左)" to 310,      // BTN_TL
        "R1 (肩键右)" to 311,      // BTN_TR
        "L2 (扳机左)" to 312,      // BTN_TL2
        "R2 (扳机右)" to 313,      // BTN_TR2
        "B 键" to 305,             // BTN_B
        "A 键" to 304,             // BTN_A
        "X 键" to 307,             // BTN_X
        "Y 键" to 308,             // BTN_Y
        "左摇杆按下 (L3)" to 317,   // BTN_THUMBL
        "右摇杆按下 (R3)" to 318,   // BTN_THUMBR
        "视图键 (Select)" to 314,   // BTN_SELECT
        "菜单键 (Start)" to 315     // BTN_START
    )

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(64, 64, 64, 64)
        }

        statusText = TextView(this).apply {
            text = "状态：未开启（请先确保 Shizuku 正在运行）"
            textSize = 16f
        }
        eventInput = EditText(this).apply {
            hint = "输入手柄节点，如 /dev/input/event7"
            setText("/dev/input/event7")
        }

        val names = keyOptions.map { it.first }
        val adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, names)

        triggerSpinner = Spinner(this).apply {
            this.adapter = adapter
            setSelection(0) // 默认 L1 触发
        }
        aimSpinner = Spinner(this).apply {
            this.adapter = adapter
            setSelection(2) // 默认 L2 瞄准
        }
        attackSpinner = Spinner(this).apply {
            this.adapter = adapter
            setSelection(4) // 默认 B 普攻
        }

        delayLabel = TextView(this).apply { text = "五郎速射间隔：25 ms" }
        delaySeek = SeekBar(this).apply {
            max = 80
            progress = 25
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(s: SeekBar?, p: Int, f: Boolean) {
                    delayLabel.text = "五郎速射间隔：${p.coerceAtLeast(10)} ms"
                }
                override fun onStartTrackingTouch(s: SeekBar?) {}
                override fun onStopTrackingTouch(s: SeekBar?) {}
            })
        }

        val btnStart = Button(this).apply {
            text = "开启（创建并启动）"
            setOnClickListener { startBridge() }
        }
        val btnStop = Button(this).apply {
            text = "关闭（停止并删除）"
            setOnClickListener { stopBridge() }
        }

        layout.addView(statusText)
        layout.addView(TextView(this).apply { text = "\n手柄节点路径：" })
        layout.addView(eventInput)
        layout.addView(TextView(this).apply { text = "\n触发键（按住开始速射）：" })
        layout.addView(triggerSpinner)
        layout.addView(TextView(this).apply { text = "\n游戏中瞄准键（R）：" })
        layout.addView(aimSpinner)
        layout.addView(TextView(this).apply { text = "\n游戏中普攻键（A）：" })
        layout.addView(attackSpinner)
        layout.addView(TextView(this).apply { text = "" })
        layout.addView(delayLabel)
        layout.addView(delaySeek)
        layout.addView(btnStart)
        layout.addView(btnStop)

        setContentView(ScrollView(this).apply { addView(layout) })
    }

    private fun checkShizuku(): Boolean {
        if (!Shizuku.pingBinder()) {
            statusText.text = "状态：Shizuku 未运行"
            return false
        }
        if (Shizuku.checkSelfPermission() != PackageManager.PERMISSION_GRANTED) {
            Shizuku.requestPermission(reqCode)
            statusText.text = "状态：请授予 Shizuku 权限后重试"
            return false
        }
        return true
    }

    private fun runShizukuCmdWithOutput(cmd: String, inputBytes: ByteArray? = null): Pair<Int, String> {
        val method = Shizuku::class.java.getDeclaredMethod(
            "newProcess",
            Array<String>::class.java,
            Array<String>::class.java,
            String::class.java
        )
        method.isAccessible = true
        val process = method.invoke(null, arrayOf("sh", "-c", cmd), null, null) as Process

        if (inputBytes != null) {
            process.outputStream.use { os ->
                os.write(inputBytes)
                os.flush()
            }
        } else {
            process.outputStream.close()
        }

        val out = process.inputStream.bufferedReader().readText()
        val err = process.errorStream.bufferedReader().readText()
        val code = process.waitFor()
        return code to (out + err).trim()
    }

    private fun startBridge() {
        if (!checkShizuku()) return
        val binFile = File(applicationInfo.nativeLibraryDir, "libmacrobridge.so")
        if (!binFile.exists()) {
            statusText.text = "错误：本地找不到 ${binFile.absolutePath}"
            return
        }

        val eventPath = eventInput.text.toString().trim()
        val delay = delaySeek.progress.coerceAtLeast(10)
        val trigCode = keyOptions[triggerSpinner.selectedItemPosition].second
        val aimCode = keyOptions[aimSpinner.selectedItemPosition].second
        val atkCode = keyOptions[attackSpinner.selectedItemPosition].second

        statusText.text = "状态：正在写入并启动..."
        Thread {
            runCatching {
                // 第 1 步：先单独杀掉旧进程（不跟写入混在一起，失败也忽略）
                runShizukuCmdWithOutput("killall -9 macro_bridge_bin 2>/dev/null || true")

                // 第 2 步：单独写入文件并授权（绝对不含 pkill/killall）
                val bytes = binFile.readBytes()
                val (copyCode, copyLog) = runShizukuCmdWithOutput(
                    "cat > /data/local/tmp/macro_bridge_bin && chmod 755 /data/local/tmp/macro_bridge_bin",
                    inputBytes = bytes
                )
                if (copyCode != 0) {
                    runOnUiThread { statusText.text = "写入失败 (code=$copyCode)：$copyLog" }
                    return@runCatching
                }

                // 第 3 步：启动进程并检查状态
                val startCmd = "nohup /data/local/tmp/macro_bridge_bin \"$eventPath\" $delay $trigCode $aimCode $atkCode >/data/local/tmp/macro.log 2>&1 & sleep 0.5; ps -ef | grep '[m]acro_bridge_bin'"
                val (_, runLog) = runShizukuCmdWithOutput(startCmd)

                runOnUiThread {
                    if (runLog.contains("macro_bridge_bin")) {
                        statusText.text = "状态：已开启并运行中（延迟 ${delay}ms | 触发 ${keyOptions[triggerSpinner.selectedItemPosition].first}）"
                    } else {
                        statusText.text = "启动后立即退出了，请检查节点路径或查看 /data/local/tmp/macro.log"
                    }
                }
            }.onFailure {
                runOnUiThread { statusText.text = "异常：${it.message}" }
            }
        }.start()
    }

    private fun stopBridge() {
        if (!checkShizuku()) return
        Thread {
            runCatching {
                runShizukuCmdWithOutput("killall -9 macro_bridge_bin 2>/dev/null || true")
                val (code, log) = runShizukuCmdWithOutput("rm -f /data/local/tmp/macro_bridge_bin /data/local/tmp/macro.log")
                runOnUiThread {
                    statusText.text = if (code == 0) "状态：已关闭（进程已停止，临时文件已删除）" else "关闭返回 ($code)：$log"
                }
            }.onFailure {
                runOnUiThread { statusText.text = "关闭失败：${it.message}" }
            }
        }.start()
    }
}
