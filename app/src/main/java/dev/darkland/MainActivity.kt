package dev.darkland

import android.app.Activity
import android.graphics.Color
import android.os.Bundle
import android.os.ParcelFileDescriptor
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout
import java.io.FileOutputStream
import java.io.InputStreamReader
import java.util.concurrent.Executors
import kotlin.concurrent.thread

class MainActivity : Activity() {
    private lateinit var view: TerminalView
    private val modifiers = mutableMapOf<String, Button>()
    private var terminal: ParcelFileDescriptor? = null
    private val writer = Executors.newSingleThreadExecutor()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = Color.BLACK
        window.navigationBarColor = Color.BLACK
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(Color.BLACK)
            fitsSystemWindows = true
        }
        view = TerminalView(this) { send(it) }
        root.addView(view, LinearLayout.LayoutParams(-1, 0, 1f))
        listOf("ESC / - HOME ▲ END PGUP", "TAB CTRL ALT ◀ ▼ ▶ PGDN").forEach { names ->
            val row = LinearLayout(this)
            names.split(" ").forEach { name ->
                val button = Button(this, null, android.R.attr.borderlessButtonStyle).apply {
                    text = name
                    textSize = 12f
                    setTextColor(Color.WHITE)
                    setPadding(0, 0, 0, 0)
                    minWidth = 0
                    minimumWidth = 0
                    isFocusable = false
                    setOnClickListener { key(name) }
                }
                if (name == "CTRL" || name == "ALT") modifiers[name] = button
                row.addView(button, LinearLayout.LayoutParams(0, -2, 1f))
            }
            root.addView(row)
        }
        view.onModifiers = {
            modifiers["CTRL"]?.let { highlight(it, view.control) }
            modifiers["ALT"]?.let { highlight(it, view.alt) }
        }
        setContentView(root)
        startShell()
        view.post { view.showKeyboard() }
    }

    private fun highlight(button: Button, active: Boolean) {
        button.setTextColor(if (active) Color.rgb(255, 80, 80) else Color.WHITE)
    }

    private fun startShell() {
        val fd = NativeBridge.start("${applicationInfo.nativeLibraryDir}/libdarklandsh.so", filesDir.absolutePath, 40)
        if (fd < 0) { view.post { view.output("darkland: could not start the shell") }; return }
        val pty = ParcelFileDescriptor.adoptFd(fd)
        terminal = pty
        view.onSize = { rows, cols -> NativeBridge.resize(pty.fd, rows, cols) }
        thread(isDaemon = true) {
            val buffer = CharArray(4096)
            runCatching {
                val reader = InputStreamReader(ParcelFileDescriptor.AutoCloseInputStream(pty.dup()), Charsets.UTF_8)
                while (true) {
                    val count = reader.read(buffer)
                    if (count < 0) break
                    val chunk = String(buffer, 0, count)
                    runOnUiThread { view.output(chunk) }
                    Thread.sleep(4)
                }
            }
            NativeBridge.reap()
            runOnUiThread { finish() }
        }
    }

    private fun send(value: String) {
        val fd = terminal?.fileDescriptor ?: return
        writer.execute { runCatching { FileOutputStream(fd).write(value.toByteArray()) } }
    }

    private fun key(name: String) {
        when (name) {
            "CTRL" -> view.control = !view.control
            "ALT" -> view.alt = !view.alt
            "ESC" -> send("\u001b")
            "TAB" -> send("\t")
            "▲" -> send("\u001b[A")
            "▼" -> send("\u001b[B")
            "▶" -> send("\u001b[C")
            "◀" -> send("\u001b[D")
            "HOME" -> send("\u001b[H")
            "END" -> send("\u001b[F")
            "PGUP" -> send("\u001b[5~")
            "PGDN" -> send("\u001b[6~")
            else -> view.type(name)
        }
    }

    override fun onDestroy() {
        runCatching { terminal?.close() }
        writer.shutdown()
        super.onDestroy()
    }
}
