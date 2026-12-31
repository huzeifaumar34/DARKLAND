package dev.darkland

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.Typeface
import android.text.InputType
import android.view.ActionMode
import android.view.GestureDetector
import android.view.HapticFeedbackConstants
import android.view.KeyEvent
import android.view.Menu
import android.view.MenuItem
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import android.view.ViewConfiguration
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputMethodManager
import kotlin.math.abs
import kotlin.math.hypot

internal class TerminalView(context: Context, private val send: (String) -> Unit) : View(context) {
    private enum class Drag { NONE, WORD, START, END }
    private companion object {
        const val COPY = 1
        const val PASTE = 2
        const val SELECT_ALL = 3
        const val SHARE = 4
    }
    private var session: Session? = null
    private var screen = Screen()
    private var selectionStart: Pos? = null
    private var selectionEnd: Pos? = null
    private var actions: ActionMode? = null
    /** Which end of the selection the finger is moving. */
    private var drag = Drag.NONE
    private var grabX = 0f
    private var grabY = 0f
    private var touchX = 0f
    private var touchY = 0f
    private var downX = 0f
    private var downY = 0f
    /** The finger has really moved, so resting at an edge may scroll. */
    private var moved = false
    private var word: Pair<Pos, Pos>? = null
    private var seenTop = 0L
    private val handleRadius = 11 * resources.displayMetrics.density
    private val handlePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = 0xFF2196F3.toInt() }
    var onModifiers: () -> Unit = {}
    var theme = Theme.all[0]
        set(value) { field = value; invalidate() }
    var control = false
        set(value) { field = value; onModifiers() }
    var alt = false
        set(value) { field = value; onModifiers() }
    var onSize: (Int, Int) -> Unit = { _, _ -> }
    private var offset = 0
    /** The volume-down key is being held: it works as CTRL. */
    private var volumeControl = false
    private var dragged = 0f
    private val prefs = context.getSharedPreferences("terminal", Context.MODE_PRIVATE)
    private var fontSize = prefs.getFloat("size", 13f)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG).apply { typeface = Typeface.MONOSPACE }
    private var cellWidth = 1f
    private var cellHeight = 1f

    fun setFont(typeface: Typeface) {
        paint.typeface = typeface
        measure()
        fit()
        invalidate()
    }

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
        override fun onSingleTapUp(e: MotionEvent): Boolean {
            if (selectionStart != null) clearSelection() else showKeyboard()
            return true
        }
        override fun onScroll(a: MotionEvent?, b: MotionEvent, dx: Float, dy: Float): Boolean {
            dragged -= dy
            val lines = (dragged / cellHeight).toInt()
            dragged -= lines * cellHeight
            if (screen.alternate && selectionStart == null) {
                // Full-screen programs have no scrollback: a swipe moves with the arrow keys.
                repeat(minOf(abs(lines), screen.rows)) { sendCursorKey(if (lines > 0) 'A' else 'B') }
                return true
            }
            offset = (offset + lines).coerceIn(0, screen.history.size)
            actions?.invalidateContentRect()
            invalidate()
            return true
        }
        override fun onLongPress(e: MotionEvent) { // select a word; moving the finger extends it
            val range = screen.wordAt(positionAt(e.x, e.y))
            word = range
            selectionStart = range.first
            selectionEnd = range.second
            drag = Drag.WORD
            touchX = e.x
            touchY = e.y
            performHapticFeedback(HapticFeedbackConstants.LONG_PRESS)
            startActions()
            beginDrag()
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
            clearSelection()
            session = value
            screen = value.screen
            offset = 0
            seenTop = screen.top
            fit()
        } else {
            // Keep what is on the display still while output arrives below it.
            if (offset > 0 || selectionStart != null) offset += (screen.top - seenTop).toInt()
            offset = offset.coerceIn(0, screen.history.size)
            seenTop = screen.top
            val start = selectionStart
            if (start != null && start.line < screen.dropped) clearSelection()
        }
        invalidate()
    }

    private fun fit() {
        if (width == 0 || height == 0) return
        val cols = (width / cellWidth).toInt().coerceAtLeast(10)
        val rows = (height / cellHeight).toInt().coerceAtLeast(5)
        if (cols != screen.cols) clearSelection()
        screen.resize(rows, cols)
        seenTop = screen.top
        session?.pty?.let { NativeBridge.resize(it.fd, rows, cols) }
        offset = offset.coerceAtMost(screen.history.size)
        actions?.invalidateContentRect()
        invalidate()
    }

    /** Position of the first row on the display. */
    private fun firstLine() = screen.top - offset

    private fun positionAt(px: Float, py: Float): Pos {
        val row = (py / cellHeight).toInt().coerceIn(0, screen.rows - 1)
        val column = (px / cellWidth).toInt().coerceIn(0, screen.cols - 1)
        return Pos(firstLine() + row, column)
    }

    /** Screen coordinates of a handle, or null when its line is scrolled out of view. */
    private fun handle(position: Pos, atEnd: Boolean): Pair<Float, Float>? {
        val row = position.line - firstLine()
        if (row < 0 || row >= screen.rows) return null
        val x = ((position.column + if (atEnd) 1 else 0) * cellWidth).coerceIn(handleRadius, maxOf(handleRadius, width - handleRadius))
        val y = minOf((row + 1) * cellHeight + handleRadius, height - handleRadius)
        return x to y
    }

    private fun startActions() {
        if (actions != null) { actions?.invalidateContentRect(); return }
        actions = startActionMode(object : ActionMode.Callback2() {
            override fun onCreateActionMode(mode: ActionMode, menu: Menu): Boolean {
                menu.add(0, COPY, 0, android.R.string.copy).setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS)
                menu.add(0, PASTE, 1, android.R.string.paste).setShowAsAction(MenuItem.SHOW_AS_ACTION_ALWAYS)
                menu.add(0, SELECT_ALL, 2, android.R.string.selectAll).setShowAsAction(MenuItem.SHOW_AS_ACTION_NEVER)
                menu.add(0, SHARE, 3, "Share").setShowAsAction(MenuItem.SHOW_AS_ACTION_NEVER)
                return true
            }
            override fun onPrepareActionMode(mode: ActionMode, menu: Menu) = false
            override fun onActionItemClicked(mode: ActionMode, item: MenuItem): Boolean {
                when (item.itemId) {
                    COPY -> { copy(); clearSelection() }
                    PASTE -> { clearSelection(); paste() }
                    SELECT_ALL -> {
                        selectionStart = Pos(screen.dropped, 0)
                        selectionEnd = Pos(screen.top + screen.rows - 1, screen.cols - 1)
                        mode.invalidateContentRect()
                        invalidate()
                    }
                    SHARE -> { share(); clearSelection() }
                }
                return true
            }
            override fun onDestroyActionMode(mode: ActionMode) {
                actions = null
                selectionStart = null
                selectionEnd = null
                stopDrag()
                invalidate()
            }
            override fun onGetContentRect(mode: ActionMode, view: View, out: Rect) {
                val start = selectionStart ?: return
                val end = selectionEnd ?: return
                val top = ((start.line - firstLine()) * cellHeight).toInt().coerceIn(0, height)
                val bottom = ((end.line - firstLine() + 1) * cellHeight + 2 * handleRadius).toInt().coerceIn(0, height)
                out.set(0, top, width, maxOf(bottom, top + 1))
            }
        }, ActionMode.TYPE_FLOATING)
    }

    private fun clearSelection() {
        selectionStart = null
        selectionEnd = null
        stopDrag()
        actions?.finish()
        invalidate()
    }

    private fun selectedText(): String {
        val start = selectionStart ?: return ""
        val end = selectionEnd ?: return ""
        return screen.text(start, end)
    }

    private fun clipboard() = context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager

    private fun copy() {
        val text = selectedText()
        if (text.isEmpty()) return
        // Very large texts can exceed what Android moves between processes.
        runCatching { clipboard().setPrimaryClip(ClipData.newPlainText("DARKLAND", text)) }
    }

    private fun paste() {
        var text = clipboard().primaryClip?.getItemAt(0)?.coerceToText(context)?.toString() ?: return
        text = text.replace("\u001b", "").replace("\r\n", "\n").replace('\n', '\r')
        if (text.isEmpty()) return
        clearSelection()
        offset = 0
        send(if (screen.bracketedPaste) "\u001b[200~$text\u001b[201~" else text)
    }

    private fun share() {
        val text = selectedText()
        if (text.isEmpty()) return
        val intent = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, text)
        runCatching { context.startActivity(Intent.createChooser(intent, null)) }
    }

    /** Moves the dragged end of the selection to the finger. */
    private fun dragTo() {
        val start = selectionStart ?: return
        val end = selectionEnd ?: return
        val at = positionAt(touchX - grabX, touchY - grabY)
        when (drag) {
            Drag.WORD -> {
                val first = word ?: return
                selectionStart = minOf(first.first, at)
                selectionEnd = maxOf(first.second, at)
            }
            Drag.START -> if (at <= end) selectionStart = at
                else { selectionStart = end; selectionEnd = at; drag = Drag.END }
            Drag.END -> if (at >= start) selectionEnd = at
                else { selectionEnd = start; selectionStart = at; drag = Drag.START }
            Drag.NONE -> return
        }
        invalidate()
    }

    /** While the finger rests at the top or bottom edge, scroll and keep selecting. */
    private val autoScroll = object : Runnable {
        override fun run() {
            if (drag == Drag.NONE) return
            val y = touchY - grabY
            val step = if (!moved) 0 else if (y < cellHeight) 1 else if (y > height - cellHeight) -1 else 0
            if (step != 0) {
                offset = (offset + step).coerceIn(0, screen.history.size)
                dragTo()
                invalidate()
            }
            postDelayed(this, 60)
        }
    }

    private fun beginDrag() {
        moved = false
        downX = touchX
        downY = touchY
        removeCallbacks(autoScroll)
        postDelayed(autoScroll, 300)
    }

    private fun stopDrag() {
        drag = Drag.NONE
        grabX = 0f
        grabY = 0f
        removeCallbacks(autoScroll)
    }

    /** Takes the gesture if it touches a selection handle. */
    private fun grabHandle(event: MotionEvent): Boolean {
        val start = selectionStart ?: return false
        val end = selectionEnd ?: return false
        fun distance(point: Pair<Float, Float>?) =
            if (point == null) Float.MAX_VALUE else hypot(event.x - point.first, event.y - point.second)
        val toStart = distance(handle(start, false))
        val toEnd = distance(handle(end, true))
        if (minOf(toStart, toEnd) > 2.5f * handleRadius) return false
        drag = if (toStart < toEnd) Drag.START else Drag.END
        val position = if (drag == Drag.START) start else end
        // The finger is on the handle, below the text: aim at the middle of the cell it belongs to.
        grabX = event.x - (position.column + 0.5f) * cellWidth
        grabY = event.y - (position.line - firstLine() + 0.5f) * cellHeight
        touchX = event.x
        touchY = event.y
        beginDrag()
        return true
    }

    /** Arrows, HOME (H) and END (F), in the form the running program asked for. */
    fun sendCursorKey(key: Char) {
        offset = 0
        send((if (screen.applicationCursorKeys) "\u001bO" else "\u001b[") + key)
        invalidate()
    }

    fun type(text: String) {
        if (text.isEmpty()) return
        offset = 0
        var value = text.replace('\n', '\r')
        if (control || volumeControl) {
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
            stopDrag()
            return true
        }
        if (event.actionMasked == MotionEvent.ACTION_DOWN && grabHandle(event)) return true
        if (drag != Drag.NONE) {
            when (event.actionMasked) {
                MotionEvent.ACTION_MOVE -> {
                    touchX = event.x
                    touchY = event.y
                    if (hypot(event.x - downX, event.y - downY) > ViewConfiguration.get(context).scaledTouchSlop) moved = true
                    if (!moved) return true
                    actions?.hide(500)
                    dragTo()
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    val wasWord = drag == Drag.WORD
                    stopDrag()
                    actions?.hide(0)
                    actions?.invalidateContentRect()
                    // Ends the long press that started the selection.
                    if (wasWord) {
                        val cancel = MotionEvent.obtain(event).apply { action = MotionEvent.ACTION_CANCEL }
                        gestures.onTouchEvent(cancel)
                        cancel.recycle()
                    }
                }
            }
            return true
        }
        val handled = gestures.onTouchEvent(event)
        return handled
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = fit()

    override fun onDraw(canvas: Canvas) {
        canvas.drawColor(theme.background)
        val first = firstLine()
        val start = selectionStart
        val end = selectionEnd
        for (row in 0 until screen.rows) {
            val position = first + row
            val cells = screen.lineAt(position)?.cells ?: continue
            val top = row * cellHeight
            for (column in 0 until minOf(cells.size, screen.cols)) {
                val cell = cells[column]
                val cursor = offset == 0 && screen.cursorVisible && row == screen.y && column == screen.x
                val selected = start != null && end != null && Pos(position, column) in start..end
                val inverted = (cell.inverse != cursor) != selected
                val background = if (inverted) theme.resolve(cell.fg)
                    else if (cell.bg != Cell.NONE) theme.resolve(cell.bg) else Cell.NONE
                if (background != Cell.NONE) {
                    paint.color = background
                    canvas.drawRect(column * cellWidth, top, (column + 1) * cellWidth, top + cellHeight, paint)
                }
                if (cell.code == 32 && !cell.underline) continue
                paint.color = if (!inverted) theme.resolve(cell.fg)
                    else if (cell.bg != Cell.NONE) theme.resolve(cell.bg) else theme.background
                paint.isFakeBoldText = cell.bold
                paint.isUnderlineText = cell.underline
                canvas.drawText(String(Character.toChars(cell.code)), column * cellWidth, top - paint.ascent(), paint)
            }
        }
        paint.isFakeBoldText = false
        paint.isUnderlineText = false
        if (start != null && end != null) {
            handle(start, false)?.let { drawHandle(canvas, it, 1) }
            handle(end, true)?.let { drawHandle(canvas, it, -1) }
        }
    }

    /** A drop whose tip points at the end of the selection; [side] is 1 for the left handle. */
    private fun drawHandle(canvas: Canvas, centre: Pair<Float, Float>, side: Int) {
        val (x, y) = centre
        canvas.drawCircle(x, y, handleRadius, handlePaint)
        val edge = x + side * handleRadius
        canvas.drawRect(minOf(x, edge), y - handleRadius, maxOf(x, edge), y, handlePaint)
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
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) { volumeControl = true; return true }
        val cursorKey = when (keyCode) {
            KeyEvent.KEYCODE_DPAD_UP -> 'A'
            KeyEvent.KEYCODE_DPAD_DOWN -> 'B'
            KeyEvent.KEYCODE_DPAD_RIGHT -> 'C'
            KeyEvent.KEYCODE_DPAD_LEFT -> 'D'
            else -> null
        }
        if (cursorKey != null) { sendCursorKey(cursorKey); return true }
        val sequence = when (keyCode) {
            KeyEvent.KEYCODE_ENTER -> "\r"
            KeyEvent.KEYCODE_DEL -> "\u007f"
            KeyEvent.KEYCODE_TAB -> "\t"
            KeyEvent.KEYCODE_ESCAPE -> "\u001b"
            else -> null
        }
        if (sequence != null) { offset = 0; send(sequence); return true }
        if (event.isCtrlPressed) control = true
        val code = event.getUnicodeChar(event.metaState and KeyEvent.META_CTRL_MASK.inv())
        if (code == 0) return super.onKeyDown(keyCode, event)
        type(String(Character.toChars(code)))
        return true
    }

    override fun onKeyUp(keyCode: Int, event: KeyEvent): Boolean {
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) { volumeControl = false; return true }
        return super.onKeyUp(keyCode, event)
    }

    override fun onWindowFocusChanged(hasWindowFocus: Boolean) {
        super.onWindowFocusChanged(hasWindowFocus)
        if (!hasWindowFocus) volumeControl = false // the key may be released elsewhere
    }
}
