package dev.darkland

import android.app.Activity
import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.text.InputType
import android.view.KeyEvent
import android.view.inputmethod.EditorInfo
import android.widget.Button
import android.widget.EditText
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import java.io.FileOutputStream
import java.io.InputStreamReader
import java.util.concurrent.Executors
import kotlin.concurrent.thread

class MainActivity : Activity() {
    private val screen = Screen()
    private lateinit var output: TextView
    private lateinit var input: EditText
    private lateinit var scroll: ScrollView
    private var terminal: ParcelFileDescriptor? = null
    private val writer = Executors.newSingleThreadExecutor()
    private val history = mutableListOf<String>()
    private var position = 0
    private var control = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = Color.BLACK
        window.navigationBarColor = Color.BLACK
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.BLACK)
            fitsSystemWindows = true
        }
        output = TextView(this).apply {
            setTextColor(Color.rgb(225, 230, 235))
            textSize = 13f
            typeface = Typeface.MONOSPACE
            setTextIsSelectable(true)
            setPadding(12, 12, 12, 12)
        }
        scroll = ScrollView(this).apply { addView(output) }
        root.addView(scroll, LinearLayout.LayoutParams(-1, 0, 1f))
        input = EditText(this).apply {
            setTextColor(Color.WHITE)
            setHintTextColor(Color.GRAY)
            hint = "command"
            textSize = 14f
            typeface = Typeface.MONOSPACE
            setSingleLine(true)
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS or
                InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
            imeOptions = EditorInfo.IME_ACTION_SEND or EditorInfo.IME_FLAG_NO_EXTRACT_UI
            setOnEditorActionListener { _, action, event ->
                if (action == EditorInfo.IME_ACTION_SEND || event?.action == KeyEvent.ACTION_DOWN) submit()
                true
            }
        }
        root.addView(input, LinearLayout.LayoutParams(-1, -2))
        val keys = LinearLayout(this)
        listOf("ESC", "TAB", "CTRL", "^C", "^D", "UP", "DOWN", "/", "-", "~", ".").forEach { label ->
            keys.addView(Button(this, null, android.R.attr.borderlessButtonStyle).apply {
                text = label
                setTextColor(Color.WHITE)
                isFocusable = false
                setOnClickListener { key(label) }
            })
        }
        root.addView(HorizontalScrollView(this).apply { addView(keys) })
        setContentView(root)
        input.requestFocus()
        startShell()
    }

    private fun startShell() {
        val columns = (resources.displayMetrics.widthPixels / (8 * resources.displayMetrics.scaledDensity)).toInt()
        val fd = NativeBridge.start(filesDir.absolutePath, columns)
        if (fd < 0) { output.text = "darkland: could not start the shell"; return }
        val pty = ParcelFileDescriptor.adoptFd(fd)
        terminal = pty
        thread(isDaemon = true) {
            // The reader decodes UTF-8 safely, so binary output cannot crash the app.
            val reader = InputStreamReader(ParcelFileDescriptor.AutoCloseInputStream(pty.dup()), Charsets.UTF_8)
            val buffer = CharArray(4096)
            runCatching {
                while (true) {
                    val count = reader.read(buffer)
                    if (count < 0) break
                    val chunk = buffer.copyOf(count)
                    runOnUiThread {
                        screen.write(chunk, chunk.size)
                        output.text = screen.text
                        scroll.post { scroll.scrollTo(0, output.height) }
                    }
                    Thread.sleep(8)
                }
            }
            runCatching { reader.close() }
            NativeBridge.reap()
            runOnUiThread { finish() } // "exit" or Ctrl+D closes the app
        }
    }

    private fun send(value: String) {
        val fd = terminal?.fileDescriptor ?: return
        writer.execute {
            runCatching { FileOutputStream(fd).write(value.toByteArray()) }
        }
    }

    private fun submit() {
        val line = input.text.toString()
        if (control && line.isNotEmpty()) {
            send((line[0].code and 31).toChar().toString())
            control = false
        } else {
            if (line.isNotBlank()) history.add(line)
            position = history.size
            send(line + "\n")
        }
        input.text.clear()
    }

    private fun key(label: String) {
        when (label) {
            "^C" -> { send("\u0003"); input.text.clear() }
            "^D" -> send("\u0004")
            "ESC" -> send("\u001b")
            "TAB" -> type("\t")
            "CTRL" -> { control = true; input.hint = "CTRL + letter, then Enter" }
            "UP", "DOWN" -> {
                position = (position + if (label == "UP") -1 else 1).coerceIn(0, history.size)
                input.setText(history.getOrElse(position) { "" })
                input.setSelection(input.length())
            }
            else -> type(label)
        }
    }

    private fun type(value: String) {
        input.text.insert(input.selectionStart.coerceAtLeast(0), value)
    }

    override fun onDestroy() {
        runCatching { terminal?.close() }
        writer.shutdown()
        super.onDestroy()
    }
}
