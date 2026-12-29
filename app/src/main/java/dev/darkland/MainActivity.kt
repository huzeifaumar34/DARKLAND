package dev.darkland

import android.app.Activity
import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.view.Gravity
import android.view.KeyEvent
import android.view.inputmethod.EditorInfo
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

class MainActivity : Activity() {
    private lateinit var outputView: TextView
    private lateinit var inputView: EditText
    private lateinit var scrollView: ScrollView
    private val commandExecutor: ExecutorService = Executors.newSingleThreadExecutor()
    @Volatile private var shuttingDown = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = Color.rgb(7, 10, 14)
        window.navigationBarColor = Color.rgb(7, 10, 14)
        window.setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.rgb(7, 10, 14))
            setPadding(dp(14), dp(14), dp(14), dp(10))
        }
        val header = TextView(this).apply {
            text = "DARKLAND / CLI 0.3.0"
            setTextColor(Color.rgb(0, 229, 160))
            textSize = 15f
            typeface = Typeface.create("monospace", Typeface.BOLD)
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, 0, 0, dp(10))
        }
        root.addView(header, LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT
        ))
        scrollView = ScrollView(this).apply {
            isFillViewport = true
            setBackgroundColor(Color.rgb(10, 14, 19))
        }
        outputView = TextView(this).apply {
            setTextColor(Color.rgb(220, 230, 238))
            textSize = 13f
            typeface = Typeface.MONOSPACE
            setTextIsSelectable(true)
            setPadding(dp(10), dp(10), dp(10), dp(10))
            text = "DARKLAND 0.3.0 — Android CLI\n" +
                "Independent C17 shell. No Termux dependency.\n" +
                "Type 'help' to list commands.\n\n"
        }
        scrollView.addView(outputView)
        root.addView(scrollView, LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f
        ))
        inputView = EditText(this).apply {
            setTextColor(Color.WHITE)
            setHintTextColor(Color.rgb(115, 130, 145))
            hint = "darkland command..."
            textSize = 14f
            typeface = Typeface.MONOSPACE
            setSingleLine(true)
            imeOptions = EditorInfo.IME_ACTION_SEND
            setBackgroundColor(Color.rgb(20, 28, 36))
            setPadding(dp(10), dp(8), dp(10), dp(8))
            setOnEditorActionListener { _, actionId, event ->
                val isEnter = event?.let {
                    it.keyCode == KeyEvent.KEYCODE_ENTER && it.action == KeyEvent.ACTION_DOWN
                } == true
                if (actionId == EditorInfo.IME_ACTION_SEND || isEnter) {
                    submitCommand()
                    true
                } else false
            }
        }
        root.addView(inputView, LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT
        ).apply { topMargin = dp(10) })
        setContentView(root)
        appendOutput(NativeBridge.nativeInitialize(filesDir.absolutePath))
        inputView.requestFocus()
    }

    private fun submitCommand() {
        val command = inputView.text.toString()
        if (command.isBlank() || shuttingDown) return
        inputView.text.clear()
        appendOutput("darkland> $command\n")
        commandExecutor.execute {
            val result = runCatching { NativeBridge.nativeExecute(command) }
                .getOrElse { "darkland: native execution failed: " + (it.message ?: "unknown error") + "\n" }
            runOnUiThread { if (!shuttingDown) appendOutput(result) }
        }
    }

    private fun appendOutput(value: String) {
        if (value.isEmpty()) return
        outputView.append(value)
        scrollView.post { scrollView.fullScroll(ScrollView.FOCUS_DOWN) }
    }

    private fun dp(value: Int): Int = (value * resources.displayMetrics.density).toInt()

    override fun onDestroy() {
        shuttingDown = true
        commandExecutor.shutdown()
        super.onDestroy()
    }
}
