package dev.darkland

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
import android.view.View
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputMethodManager

internal class TerminalView(context: Context, private val send: (String) -> Unit) : View(context) {
    val screen = Screen()
    var onModifiers: () -> Unit = {}
    var control = false
        set(value) { field = value; onModifiers() }
    var alt = false
        set(value) { field = value; onModifiers() }
    var onSize: (Int, Int) -> Unit = { _, _ -> }
    private var offset = 0
    private var dragged = 0f
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        typeface = Typeface.MONOSPACE
        textSize = 13f * resources.displayMetrics.scaledDensity
    }
    private val cellWidth = paint.measureText("M")
    private val cellHeight = paint.fontSpacing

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
        override fun onLongPress(e: MotionEvent) { // paste
            val clipboard = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
            val clip = clipboard.primaryClip?.getItemAt(0)?.coerceToText(context) ?: return
            send(clip.toString().replace('\n', '\r'))
        }
    })

    init { isFocusable = true; isFocusableInTouchMode = true }

    fun showKeyboard() {
        requestFocus()
        (context.getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager).showSoftInput(this, 0)
    }

    fun output(text: String) { screen.write(text); invalidate() }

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

    override fun onTouchEvent(event: MotionEvent) = gestures.onTouchEvent(event)

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        val cols = (w / cellWidth).toInt().coerceAtLeast(10)
        val rows = (h / cellHeight).toInt().coerceAtLeast(5)
        screen.resize(rows, cols)
        onSize(rows, cols)
    }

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
                val inverted = cell.inverse != cursor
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
