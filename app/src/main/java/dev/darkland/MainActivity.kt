package dev.darkland

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.os.Build
import android.graphics.Color
import android.os.Bundle
import android.view.MotionEvent
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout
import kotlin.concurrent.thread

class MainActivity : Activity() {
    private companion object {
        const val PICK_BOOTSTRAP = 2
        const val ASK_STORAGE = 3
        val REPEATING = setOf("▲", "▼", "◀", "▶", "PGUP", "PGDN")
    }
    private lateinit var view: TerminalView
    private val modifiers = mutableMapOf<String, Button>()
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Bootstrap.addRepository(this)
        Bootstrap.linkEditor(this)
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
                    if (name in REPEATING) repeatWhileHeld(this, name)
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

    /** Holding an arrow or page key sends it again and again. */
    @SuppressLint("ClickableViewAccessibility") // a plain tap still goes through the click listener
    private fun repeatWhileHeld(button: Button, name: String) {
        var repeated = false
        val repeat = object : Runnable {
            override fun run() {
                repeated = true
                key(name)
                button.postDelayed(this, 60)
            }
        }
        button.setOnTouchListener { _, event ->
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> { repeated = false; button.postDelayed(repeat, 400) }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    button.removeCallbacks(repeat)
                    // After repeating, the release must not send one more.
                    if (repeated) { button.isPressed = false; return@setOnTouchListener true }
                }
            }
            false
        }
    }

    private fun menu() {
        val names = Sessions.list.map { "Session ${it.number}" + if (it === Sessions.current) "  ✓" else "" }
        val actions = mutableListOf("+ New session", "Close current", "Access phone files")
        if (!Bootstrap.installed(this)) actions.add("Install packages…")
        val items = (names + actions).toTypedArray()
        AlertDialog.Builder(this).setItems(items) { _, which ->
            when {
                which < names.size -> Sessions.list.getOrNull(which)?.let { Sessions.current = it; refresh() }
                which == names.size -> Sessions.create(this)
                which == names.size + 1 -> Sessions.current?.let { Sessions.close(it) }
                which == names.size + 2 -> setUpStorage()
                else -> chooseBootstrap()
            }
        }.show()
    }

    private fun setUpStorage() {
        if (Storage.allowed(this)) linkStorage() else Storage.request(this, ASK_STORAGE)
    }

    private fun linkStorage() = message(
        if (Storage.link(this)) "Your phone's files are in ~/storage.\nTry:  ls ~/storage/downloads\n\nPrograms cannot run from there: copy them to ~ first."
        else "Could not create every link in ~/storage.")

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode != ASK_STORAGE) return
        if (Storage.allowed(this)) linkStorage()
        else message("Permission denied. You can allow it in Android Settings, under DARKLAND, Permissions.")
    }

    private fun message(text: String) {
        AlertDialog.Builder(this).setMessage(text).setPositiveButton(android.R.string.ok, null).show()
    }

    private fun chooseBootstrap() {
        val problem = Bootstrap.unsupported(this)
        if (problem != null) return message(problem)
        AlertDialog.Builder(this)
            .setMessage("Choose bootstrap-arm.zip (or the zip downloaded from GitHub Actions). Only use a file from your own build: its programs run inside DARKLAND.")
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton("Choose file") { _, _ ->
                val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                runCatching { startActivityForResult(intent, PICK_BOOTSTRAP) }
                    .onFailure { message("No file picker is available.") }
            }.show()
    }

    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        val source = data?.data
        if (requestCode != PICK_BOOTSTRAP || resultCode != RESULT_OK || source == null || Bootstrap.running) return
        val dialog = AlertDialog.Builder(this).setMessage("Preparing…").setCancelable(false).show()
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val app = applicationContext
        thread {
            val result = Bootstrap.install(app, source) { text -> runOnUiThread { dialog.setMessage(text) } }
            runOnUiThread {
                window.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                if (!isDestroyed) {
                    dialog.dismiss()
                    message(result)
                }
            }
        }
    }

    private fun highlight(button: Button, active: Boolean) {
        button.setTextColor(if (active) Color.rgb(255, 80, 80) else Color.WHITE)
    }

    private fun key(name: String) {
        when (name) {
            "☰" -> menu()
            "CTRL" -> view.control = !view.control
            "ALT" -> view.alt = !view.alt
            "ESC" -> Sessions.current?.send("\u001b")
            "TAB" -> Sessions.current?.send("\t")
            "▲" -> view.sendCursorKey('A')
            "▼" -> view.sendCursorKey('B')
            "▶" -> view.sendCursorKey('C')
            "◀" -> view.sendCursorKey('D')
            "HOME" -> view.sendCursorKey('H')
            "END" -> view.sendCursorKey('F')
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
