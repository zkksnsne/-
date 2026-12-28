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

    // 按键名称 -> Linux input-event-codes.h 标准键码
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

    private fun runShizukuCmd(cmd: String) {
        val method = Shizuku::class.java.getDeclaredMethod(
            "newProcess",
            Array<String>::class.java,
            Array<String>::class.java,
            String::class.java
        )
        method.isAccessible = true
        method.invoke(null, arrayOf("sh", "-c", cmd), null, null)
    }

    private fun startBridge() {
        if (!checkShizuku()) return
        val binSrc = File(applicationInfo.nativeLibraryDir, "libmacrobridge.so").absolutePath
        val eventPath = eventInput.text.toString().trim()
        val delay = delaySeek.progress.coerceAtLeast(10)

        val trigCode = keyOptions[triggerSpinner.selectedItemPosition].second
        val aimCode = keyOptions[aimSpinner.selectedItemPosition].second
        val atkCode = keyOptions[attackSpinner.selectedItemPosition].second

        val cmd = """
            pkill -f macro_bridge_bin;
            cp "$binSrc" /data/local/tmp/macro_bridge_bin &&
            chmod +x /data/local/tmp/macro_bridge_bin &&
            nohup /data/local/tmp/macro_bridge_bin "$eventPath" $delay $trigCode $aimCode $atkCode >/dev/null 2>&1 &
        """.trimIndent()

        runCatching {
            runShizukuCmd(cmd)
            statusText.text = "状态：已开启（文件已创建，延迟 ${delay}ms | 触发 ${keyOptions[triggerSpinner.selectedItemPosition].first}）"
        }.onFailure {
            statusText.text = "开启失败：${it.message}"
        }
    }

    private fun stopBridge() {
        if (!checkShizuku()) return
        val cmd = "pkill -f macro_bridge_bin; rm -f /data/local/tmp/macro_bridge_bin"

        runCatching {
            runShizukuCmd(cmd)
            statusText.text = "状态：已关闭（进程已停止，临时文件已删除）"
        }.onFailure {
            statusText.text = "关闭失败：${it.message}"
        }
    }
}
