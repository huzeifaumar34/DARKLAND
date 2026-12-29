package dev.darkland

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.os.Build
import android.graphics.Color
import android.os.Bundle
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout

class MainActivity : Activity() {
    private lateinit var view: TerminalView
    private val modifiers = mutableMapOf<String, Button>()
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
        view = TerminalView(this) { Sessions.current?.send(it) }
        root.addView(view, LinearLayout.LayoutParams(-1, 0, 1f))
        listOf("☰ ESC / - HOME ▲ END PGUP", "TAB CTRL ALT ◀ ▼ ▶ PGDN").forEach { names ->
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
        Sessions.onChange = { refresh() }
        if (Build.VERSION.SDK_INT >= 33) requestPermissions(arrayOf("android.permission.POST_NOTIFICATIONS"), 1)
        val service = Intent(this, SessionService::class.java)
        if (Build.VERSION.SDK_INT >= 26) startForegroundService(service) else startService(service)
        if (Sessions.list.isEmpty()) Sessions.create(this) else refresh()
        view.post { view.showKeyboard() }
    }

    private fun refresh() {
        val session = Sessions.current
        if (session == null) {
            stopService(Intent(this, SessionService::class.java))
            finish()
        } else view.attach(session)
    }

    private fun menu() {
        val names = Sessions.list.map { "Session ${it.number}" + if (it === Sessions.current) "  ✓" else "" }
        val items = (names + "+ New session" + "Close current").toTypedArray()
        AlertDialog.Builder(this).setItems(items) { _, which ->
            when {
                which < names.size -> Sessions.list.getOrNull(which)?.let { Sessions.current = it; refresh() }
                which == names.size -> Sessions.create(this)
                else -> Sessions.current?.let { Sessions.close(it) }
            }
        }.show()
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

    private fun key(name: String) {
        when (name) {
            "☰" -> menu()
            "CTRL" -> view.control = !view.control
            "ALT" -> view.alt = !view.alt
            "ESC" -> Sessions.current?.send("\u001b")
            "TAB" -> Sessions.current?.send("\t")
            "▲" -> Sessions.current?.send("\u001b[A")
            "▼" -> Sessions.current?.send("\u001b[B")
            "▶" -> Sessions.current?.send("\u001b[C")
            "◀" -> Sessions.current?.send("\u001b[D")
            "HOME" -> Sessions.current?.send("\u001b[H")
            "END" -> Sessions.current?.send("\u001b[F")
            "PGUP" -> Sessions.current?.send("\u001b[5~")
            "PGDN" -> Sessions.current?.send("\u001b[6~")
            else -> view.type(name)
        }
    }

    override fun onDestroy() {
        Sessions.onChange = {}
        super.onDestroy()
    }
}
