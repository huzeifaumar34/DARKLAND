package dev.darkland

import android.annotation.SuppressLint
import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.os.Build
import android.graphics.Color
import android.graphics.Typeface
import android.net.Uri
import android.os.Bundle
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import java.io.ByteArrayOutputStream
import java.io.File
import kotlin.concurrent.thread

class MainActivity : Activity() {
    private companion object {
        const val PICK_BOOTSTRAP = 2
        const val ASK_STORAGE = 3
        const val PICK_FONT = 4
        const val MAX_FONT = 15 * 1024 * 1024
        val REPEATING = setOf("▲", "▼", "◀", "▶", "PGUP", "PGDN")
    }
    private lateinit var view: TerminalView
    private lateinit var drawer: Drawer
    private lateinit var root: LinearLayout
    private val keys = ArrayList<Button>()
    private val prefs by lazy { getSharedPreferences("terminal", MODE_PRIVATE) }
    private val fontFile by lazy { File(filesDir, "font.ttf") }
    private val modifiers = mutableMapOf<String, Button>()
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        Bootstrap.addRepository(this)
        Bootstrap.linkEditor(this)
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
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
                    setPadding(0, 0, 0, 0)
                    minWidth = 0
                    minimumWidth = 0
                    isFocusable = false
                    setOnClickListener { key(name) }
                    if (name in REPEATING) repeatWhileHeld(this, name)
                }
                if (name == "CTRL" || name == "ALT") modifiers[name] = button
                keys.add(button)
                row.addView(button, LinearLayout.LayoutParams(0, -2, 1f))
            }
            root.addView(row)
        }
        view.onModifiers = {
            modifiers["CTRL"]?.let { highlight(it, view.control) }
            modifiers["ALT"]?.let { highlight(it, view.alt) }
        }
        drawer = Drawer(this, root) { fillDrawer() }
        setContentView(drawer)
        applyTheme()
        applyFont()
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
        } else {
            view.attach(session)
            // Output calls this too, so the drawer is only rebuilt when it can be seen.
            if (drawer.isOpen && drawer.sessionCount != Sessions.list.size) drawer.refresh()
        }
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

    private fun Drawer.fillDrawer() {
        sessionCount = Sessions.list.size
        heading("SESSIONS  (hold to rename or close)")
        Sessions.list.forEach { session ->
            row(session.label, selected = session === Sessions.current, onLongClick = { editSession(session) }) {
                Sessions.current = session
                close()
                refreshTerminal()
            }
        }
        row("+ New session") { close(); Sessions.create(this@MainActivity) }
        heading("DARKLAND ${BuildConfig.VERSION_NAME}")
        row("Appearance…") { close(); appearance() }
        row("Access phone files") { close(); setUpStorage() }
        if (!Bootstrap.installed(this@MainActivity)) row("Install packages…") { close(); chooseBootstrap() }
    }

    private fun refreshTerminal() = refresh()

    private fun editSession(session: Session) {
        val input = EditText(this).apply { setText(session.label); setSingleLine(); selectAll() }
        AlertDialog.Builder(this).setTitle("Session name").setView(input)
            .setPositiveButton("Rename") { _, _ ->
                session.name = input.text.toString().trim().ifEmpty { null }
                drawer.refresh()
            }
            .setNeutralButton("Close session") { _, _ -> Sessions.close(session) }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun appearance() {
        val font = if (fontFile.exists()) "my file" else "system"
        val choices = arrayOf("Theme: ${view.theme.name}", "Font: $font", "Text size: pinch with two fingers")
        AlertDialog.Builder(this).setTitle("Appearance").setItems(choices) { _, which ->
            if (which == 0) chooseTheme() else if (which == 1) chooseFont()
        }.show()
    }

    private fun chooseTheme() {
        val names = Theme.all.map { it.name }.toTypedArray()
        AlertDialog.Builder(this).setSingleChoiceItems(names, Theme.all.indexOf(view.theme)) { dialog, which ->
            prefs.edit().putString("theme", names[which]).apply()
            applyTheme()
            dialog.dismiss()
        }.show()
    }

    private fun applyTheme() {
        val theme = Theme.named(prefs.getString("theme", null))
        view.theme = theme
        root.setBackgroundColor(theme.background)
        window.statusBarColor = theme.background
        window.navigationBarColor = if (theme.light && Build.VERSION.SDK_INT < 26) Color.BLACK else theme.background
        var flags = 0
        if (theme.light) {
            flags = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
            if (Build.VERSION.SDK_INT >= 26) flags = flags or View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR
        }
        window.decorView.systemUiVisibility = flags
        keys.forEach { it.setTextColor(theme.foreground) }
        view.onModifiers()
    }

    private fun chooseFont() {
        AlertDialog.Builder(this).setTitle("Font")
            .setItems(arrayOf("System monospace", "Choose a .ttf or .otf file…")) { _, which ->
                if (which == 0) { fontFile.delete(); applyFont() }
                else {
                    val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                    runCatching { startActivityForResult(intent, PICK_FONT) }
                        .onFailure { message("No file picker is available.") }
                }
            }.show()
    }

    private fun applyFont() {
        val custom = if (fontFile.exists()) runCatching { Typeface.createFromFile(fontFile) }.getOrNull() else null
        view.setFont(custom ?: Typeface.MONOSPACE)
    }

    /** Copies the chosen font into the app, if it looks like one. */
    private fun useFont(source: Uri) {
        val problem = runCatching {
            val bytes = contentResolver.openInputStream(source)!!.use { input ->
                val out = ByteArrayOutputStream()
                val buffer = ByteArray(65536)
                while (out.size() <= MAX_FONT) {
                    val count = input.read(buffer)
                    if (count < 0) break
                    out.write(buffer, 0, count)
                }
                out.toByteArray()
            }
            val magic = bytes.take(4).joinToString("") { "%02x".format(it) }
            // TrueType, OpenType (OTTO), Apple TrueType (true)
            require(bytes.size <= MAX_FONT && magic in setOf("00010000", "4f54544f", "74727565"))
            fontFile.writeBytes(bytes)
        }.exceptionOrNull()
        if (problem != null) message("That is not a usable .ttf or .otf file.") else applyFont()
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        if (drawer.isOpen) drawer.close() else @Suppress("DEPRECATION") super.onBackPressed()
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
        if (requestCode == PICK_FONT && resultCode == RESULT_OK && source != null) useFont(source)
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
        button.setTextColor(if (active) Color.rgb(255, 80, 80) else view.theme.foreground)
    }

    private fun key(name: String) {
        when (name) {
            "☰" -> if (drawer.isOpen) drawer.close() else drawer.open()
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
