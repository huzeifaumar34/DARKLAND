package dev.darkland

import android.app.AlertDialog
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import android.text.InputType
import android.view.GestureDetector
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputMethodManager

internal class TerminalView(context: Context, private val send: (String) -> Unit) : View(context) {
    private var session: Session? = null
    private var screen = Screen()
    private var anchor = -1
    private var head = -1
    var onModifiers: () -> Unit = {}
    var control = false
        set(value) { field = value; onModifiers() }
    var alt = false
        set(value) { field = value; onModifiers() }
    var onSize: (Int, Int) -> Unit = { _, _ -> }
    private var offset = 0
    private var dragged = 0f
    private val prefs = context.getSharedPreferences("terminal", Context.MODE_PRIVATE)
    private var fontSize = prefs.getFloat("size", 13f)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Typeface.MONOSPACE }
    private var cellWidth = 1f
    private var cellHeight = 1f

    private fun measure() {
        paint.textSize = fontSize * resources.displayMetrics.scaledDensity
        cellWidth = paint.measureText("M")
        cellHeight = paint.fontSpacing
    }

    private val scaler = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(d: ScaleGestureDetector): Boolean {
            fontSize = (fontSize * d.scaleFactor).coerceIn(8f, 32f)
            measure()
            fit()
            return true
        }
        override fun onScaleEnd(d: ScaleGestureDetector) { prefs.edit().putFloat("size", fontSize).apply() }
    })

    private val gestures = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(e: MotionEvent) = true
        override fun onSingleTapUp(e: MotionEvent): Boolean { showKeyboard(); return true }
        override fun onScroll(a: MotionEvent?, b: MotionEvent, dx: Float, dy: Float): Boolean {
            dragged -= dy
            val lines = (dragged / cellHeight).toInt()
            dragged -= lines * cellHeight
            offset = (offset + lines).coerceIn(0, screen.history.size)
            invalidate()
            return true
        }
        override fun onLongPress(e: MotionEvent) { // select
            anchor = cellAt(e)
            head = anchor
            invalidate()
        }
    })

    init { measure(); isFocusable = true; isFocusableInTouchMode = true }

    fun showKeyboard() {
        requestFocus()
        (context.getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager).showSoftInput(this, 0)
    }

    fun attach(value: Session) {
        if (session !== value) {
            session = value
            screen = value.screen
            offset = 0
            anchor = -1
            fit()
        }
        invalidate()
    }

    private fun fit() {
        if (width == 0 || height == 0) return
        val cols = (width / cellWidth).toInt().coerceAtLeast(10)
        val rows = (height / cellHeight).toInt().coerceAtLeast(5)
        screen.resize(rows, cols)
        session?.pty?.let { NativeBridge.resize(it.fd, rows, cols) }
        offset = offset.coerceAtMost(screen.history.size)
        anchor = -1
        invalidate()
    }

    private fun lineAt(index: Int): Array<Cell>? =
        if (index < screen.history.size) screen.history.getOrNull(index) else screen.grid.getOrNull(index - screen.history.size)

    private fun cellAt(e: MotionEvent): Int {
        val row = (e.y / cellHeight).toInt().coerceIn(0, screen.rows - 1)
        val column = (e.x / cellWidth).toInt().coerceIn(0, screen.cols - 1)
        return (screen.history.size - offset + row) * screen.cols + column
    }

    private fun selectionMenu() {
        val from = minOf(anchor, head)
        val to = maxOf(anchor, head)
        val text = (from / screen.cols..to / screen.cols).joinToString("\n") { index ->
            val line = lineAt(index) ?: return@joinToString ""
            val start = if (index == from / screen.cols) from % screen.cols else 0
            val end = if (index == to / screen.cols) to % screen.cols else screen.cols - 1
            (start..minOf(end, line.size - 1)).joinToString("") { String(Character.toChars(line[it].code)) }.trimEnd()
        }
        val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        AlertDialog.Builder(context).setItems(arrayOf("Copy", "Paste")) { _, which ->
            if (which == 0) clipboard.setPrimaryClip(ClipData.newPlainText("DARKLAND", text))
            else clipboard.primaryClip?.getItemAt(0)?.coerceToText(context)?.let { send(it.toString().replace('\n', '\r')) }
        }.setOnDismissListener { anchor = -1; invalidate() }.show()
    }

    fun type(text: String) {
        if (text.isEmpty()) return
        offset = 0
        var value = text.replace('\n', '\r')
        if (control) {
            control = false
            value = (value[0].code and 31).toChar().toString() + value.drop(1)
        }
        if (alt) {
            alt = false
            value = "\u001b" + value
        }
        send(value)
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        scaler.onTouchEvent(event)
        if (event.pointerCount > 1) {
            val cancel = MotionEvent.obtain(event).apply { action = MotionEvent.ACTION_CANCEL }
            gestures.onTouchEvent(cancel)
            cancel.recycle()
            anchor = -1
            return true
        }
        if (anchor >= 0) {
            when (event.actionMasked) {
                MotionEvent.ACTION_MOVE -> { head = cellAt(event); invalidate() }
                MotionEvent.ACTION_UP -> { gestures.onTouchEvent(event); selectionMenu() }
                MotionEvent.ACTION_CANCEL -> { anchor = -1; invalidate() }
            }
            return true
        }
        return gestures.onTouchEvent(event)
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = fit()

    override fun onDraw(canvas: Canvas) {
        canvas.drawColor(Color.BLACK)
        val past = screen.history.size
        val first = past - offset.coerceAtMost(past)
        for (row in 0 until screen.rows) {
            val index = first + row
            val line = if (index < past) screen.history[index] else screen.grid.getOrNull(index - past) ?: continue
            val top = row * cellHeight
            for (column in 0 until minOf(line.size, screen.cols)) {
                val cell = line[column]
                val cursor = offset == 0 && screen.cursorVisible && row == screen.y && column == screen.x
                val selected = anchor >= 0 && index * screen.cols + column in minOf(anchor, head)..maxOf(anchor, head)
                val inverted = (cell.inverse != cursor) != selected
                if (inverted) {
                    paint.color = cell.fg
                    canvas.drawRect(column * cellWidth, top, (column + 1) * cellWidth, top + cellHeight, paint)
                }
                if (cell.code == 32) continue
                paint.color = if (inverted) Color.BLACK else cell.fg
                canvas.drawText(String(Character.toChars(cell.code)), column * cellWidth, top - paint.ascent(), paint)
            }
        }
    }

    override fun onCheckIsTextEditor() = true

    override fun onCreateInputConnection(info: EditorInfo): InputConnection {
        info.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD or
            InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        info.imeOptions = EditorInfo.IME_FLAG_NO_FULLSCREEN or EditorInfo.IME_FLAG_NO_EXTRACT_UI
        return object : BaseInputConnection(this, false) {
            private var composing = ""
            override fun commitText(text: CharSequence, position: Int): Boolean {
                composing = ""
                type(text.toString())
                return true
            }
            override fun setComposingText(text: CharSequence, position: Int): Boolean {
                composing = text.toString()
                return true
            }
            override fun finishComposingText(): Boolean {
                type(composing)
                composing = ""
                return true
            }
            override fun deleteSurroundingText(before: Int, after: Int): Boolean {
                repeat(before) { send("\u007f") }
                return true
            }
        }
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        val sequence = when (keyCode) {
            KeyEvent.KEYCODE_ENTER -> "\r"
            KeyEvent.KEYCODE_DEL -> "\u007f"
            KeyEvent.KEYCODE_TAB -> "\t"
            KeyEvent.KEYCODE_ESCAPE -> "\u001b"
            KeyEvent.KEYCODE_DPAD_UP -> "\u001b[A"
            KeyEvent.KEYCODE_DPAD_DOWN -> "\u001b[B"
            KeyEvent.KEYCODE_DPAD_RIGHT -> "\u001b[C"
            KeyEvent.KEYCODE_DPAD_LEFT -> "\u001b[D"
            else -> null
        }
        if (sequence != null) { offset = 0; send(sequence); return true }
        if (event.isCtrlPressed) control = true
        val code = event.getUnicodeChar(event.metaState and KeyEvent.META_CTRL_MASK.inv())
        if (code == 0) return super.onKeyDown(keyCode, event)
        type(String(Character.toChars(code)))
        return true
    }
}
