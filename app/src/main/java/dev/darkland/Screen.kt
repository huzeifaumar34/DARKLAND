package dev.darkland

internal class Cell(var code: Int = 32, var fg: Int = DEFAULT, var inverse: Boolean = false) {
    companion object { const val DEFAULT = 0xFFE1E6EB.toInt() }
}

/** A row of cells; [wrapped] means the text goes on in the next row without a line break. */
internal class Line(val cells: Array<Cell>) { var wrapped = false }

/** A position in the text. [line] counts from the first line ever written, so it survives scrolling. */
internal data class Pos(val line: Long, val column: Int) : Comparable<Pos> {
    override fun compareTo(other: Pos) = compareValuesBy(this, other, Pos::line, Pos::column)
}

/** Small VT100 subset: enough for the shell and nanico. No Android classes, so it has unit tests. */
internal class Screen {
    var rows = 24
    var cols = 80
    var x = 0
    var y = 0
    var cursorVisible = true
    val history = ArrayDeque<Line>()
    /** Lines that already left [history]. */
    var dropped = 0L
        private set
    /** Position of the first row of the screen. */
    val top get() = dropped + history.size
    /** The program asked for pastes to be marked (ESC [?2004h). */
    var bracketedPaste = false
        private set
    var grid = blank()
    private var saved: Array<Line>? = null
    private var savedX = 0
    private var savedY = 0
    private var fg = Cell.DEFAULT
    private var inverse = false
    private var escape: StringBuilder? = null
    private val palette = intArrayOf(
        0xFF888888.toInt(), 0xFFFF5F5F.toInt(), 0xFF00E5A0.toInt(), 0xFFE6C85A.toInt(),
        0xFF64A0FF.toInt(), 0xFFC882FF.toInt(), 0xFF5AD2E6.toInt(), 0xFFFFFFFF.toInt()
    )

    private fun line() = Line(Array(cols) { Cell() })
    private fun blank() = Array(rows) { line() }

    fun resize(newRows: Int, newCols: Int) {
        val old = grid
        val drop = (y - newRows + 1).coerceAtLeast(0)
        if (saved == null) for (i in 0 until drop) history.addLast(old[i])
        rows = newRows
        cols = newCols
        grid = Array(rows) { r ->
            val source = old.getOrNull(r + drop)
            Line(Array(cols) { c -> source?.cells?.getOrNull(c) ?: Cell() }).also { it.wrapped = source?.wrapped == true }
        }
        y = (y - drop).coerceIn(0, rows - 1)
        x = x.coerceIn(0, cols - 1)
    }

    /** The line at an absolute position, or null if it is gone or does not exist yet. */
    fun lineAt(position: Long): Line? {
        val index = position - dropped
        if (index < 0) return null
        return if (index < history.size) history[index.toInt()] else grid.getOrNull((index - history.size).toInt())
    }

    /** The text from [from] to [to], both included. Wrapped rows are joined. */
    fun text(from: Pos, to: Pos): String {
        val out = StringBuilder()
        var position = maxOf(from.line, dropped)
        while (position <= to.line) {
            val line = lineAt(position) ?: break
            val first = if (position == from.line) from.column else 0
            val last = minOf(if (position == to.line) to.column else line.cells.size - 1, line.cells.size - 1)
            val part = StringBuilder()
            for (c in first..last) part.appendCodePoint(line.cells[c].code)
            if (line.wrapped && position < to.line) out.append(part)
            else {
                out.append(part.trimEnd())
                if (position < to.line) out.append('\n')
            }
            position++
        }
        return out.toString()
    }

    /** The run of non-blank cells around [at], or [at] alone on a blank. */
    fun wordAt(at: Pos): Pair<Pos, Pos> {
        val cells = lineAt(at.line)?.cells ?: return at to at
        if (at.column !in cells.indices || cells[at.column].code == 32) return at to at
        var first = at.column
        var last = at.column
        while (first > 0 && cells[first - 1].code != 32) first--
        while (last < cells.size - 1 && cells[last + 1].code != 32) last++
        return Pos(at.line, first) to Pos(at.line, last)
    }

    fun write(text: String) {
        var i = 0
        while (i < text.length) {
            val code = text.codePointAt(i)
            i += Character.charCount(code)
            put(code)
        }
        while (history.size > HISTORY) { history.removeFirst(); dropped++ }
    }

    private fun put(code: Int) {
        val sequence = escape
        if (sequence != null) {
            sequence.appendCodePoint(code)
            if (sequence.length == 1 && code != '['.code) escape = null
            else if (sequence.length > 1 && code in 64..126) {
                control(sequence.substring(1, sequence.length - 1), code.toChar())
                escape = null
            } else if (sequence.length > 32) escape = null
            return
        }
        when {
            code == 27 -> escape = StringBuilder()
            code == 13 -> x = 0
            code == 10 -> newLine()
            code == 8 -> if (x > 0) x-- else if (y > 0) { y--; x = cols - 1 }
            code == 9 -> x = ((x / 8 + 1) * 8).coerceAtMost(cols - 1)
            code >= 32 -> {
                if (x >= cols) { grid[y].wrapped = true; x = 0; newLine() }
                grid[y].cells[x] = Cell(code, fg, inverse)
                x++
            }
        }
    }

    private fun newLine() {
        if (y < rows - 1) { y++; return }
        if (saved == null) history.addLast(grid[0])
        for (r in 0 until rows - 1) grid[r] = grid[r + 1]
        grid[rows - 1] = line()
    }

    private fun clearRow(row: Int, from: Int, to: Int) {
        for (c in from until to) grid[row].cells[c] = Cell()
        if (to == cols) grid[row].wrapped = false
    }

    private fun control(body: String, command: Char) {
        if (body.startsWith("?")) {
            val on = command == 'h'
            if (body == "?25") cursorVisible = on
            if (body == "?2004") bracketedPaste = on
            if (body == "?1049") {
                val main = saved
                if (on && main == null) { saved = grid; savedX = x; savedY = y; grid = blank() }
                else if (!on && main != null) {
                    grid = blank()
                    for (r in 0 until minOf(rows, main.size)) {
                        for (c in 0 until minOf(cols, main[r].cells.size)) grid[r].cells[c] = main[r].cells[c]
                        grid[r].wrapped = main[r].wrapped
                    }
                    saved = null
                    x = savedX.coerceIn(0, cols - 1)
                    y = savedY.coerceIn(0, rows - 1)
                }
            }
            return
        }
        val values = body.split(';').map { it.toIntOrNull() ?: 0 }
        val n = values[0].coerceAtLeast(1)
        val at = x.coerceIn(0, cols - 1)
        when (command) {
            'H', 'f' -> {
                y = (n - 1).coerceIn(0, rows - 1)
                x = (values.getOrElse(1) { 1 } - 1).coerceIn(0, cols - 1)
            }
            'A' -> y = (y - n).coerceAtLeast(0)
            'B' -> y = (y + n).coerceAtMost(rows - 1)
            'C' -> x = (at + n).coerceAtMost(cols - 1)
            'D' -> x = (at - n).coerceAtLeast(0)
            'K' -> if (values[0] == 2) clearRow(y, 0, cols) else clearRow(y, at, cols)
            'J' -> if (values[0] == 3) { // what `clear` sends to empty the scrollback too
                dropped += history.size
                history.clear()
            } else if (values[0] == 2) {
                for (r in 0 until rows) clearRow(r, 0, cols)
            } else {
                clearRow(y, at, cols)
                for (r in y + 1 until rows) clearRow(r, 0, cols)
            }
            'm' -> for (v in values) when {
                v == 0 -> { fg = Cell.DEFAULT; inverse = false }
                v == 7 -> inverse = true
                v == 27 -> inverse = false
                v == 39 -> fg = Cell.DEFAULT
                v in 30..37 -> fg = palette[v - 30]
                v in 90..97 -> fg = palette[v - 90]
            }
        }
    }

    companion object { const val HISTORY = 5000 }
}
