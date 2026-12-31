package dev.darkland

internal class Cell(
    var code: Int = 32, var fg: Int = DEFAULT, var bg: Int = NONE,
    var inverse: Boolean = false, var bold: Boolean = false, var underline: Boolean = false
) {
    companion object {
        const val DEFAULT = 0xFFE1E6EB.toInt()
        /** No background colour of its own. */
        const val NONE = 0
    }
}

/** A row of cells; [wrapped] means the text goes on in the next row without a line break. */
internal class Line(val cells: Array<Cell>) { var wrapped = false }

/** A position in the text. [line] counts from the first line ever written, so it survives scrolling. */
internal data class Pos(val line: Long, val column: Int) : Comparable<Pos> {
    override fun compareTo(other: Pos) = compareValuesBy(this, other, Pos::line, Pos::column)
}

/** The part of xterm that shells and full-screen programs use. No Android classes, so it has unit tests. */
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
    /** Arrow keys must be sent as ESC O x instead of ESC [ x. */
    var applicationCursorKeys = false
        private set
    /** A full-screen program is running, on a screen without scrollback. */
    val alternate get() = saved != null
    /** Answers to the program's questions, such as where the cursor is. */
    var reply: (String) -> Unit = {}
    var grid = blank()
    private var saved: Array<Line>? = null
    private var cursorX = 0
    private var cursorY = 0
    private var mainX = 0
    private var mainY = 0
    private var fg = Cell.DEFAULT
    private var bg = Cell.NONE
    private var inverse = false
    private var bold = false
    private var underline = false
    /** First and last row that scroll. */
    private var marginTop = 0
    private var marginBottom = rows - 1
    private var lineDrawing = false
    private var last = 32
    private var highSurrogate = 0.toChar()
    private var state = State.TEXT
    private val sequence = StringBuilder()

    private enum class State { TEXT, ESCAPE, CSI, CHARSET, IGNORE_ONE, STRING, STRING_ESCAPE }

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
        marginTop = 0
        marginBottom = rows - 1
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
        for (char in text) {
            // Output arrives in chunks, which can split a surrogate pair.
            if (char.isHighSurrogate()) { highSurrogate = char; continue }
            val code = if (char.isLowSurrogate() && highSurrogate != 0.toChar())
                Character.toCodePoint(highSurrogate, char) else char.code
            highSurrogate = 0.toChar()
            put(code)
        }
        while (history.size > HISTORY) { history.removeFirst(); dropped++ }
    }

    private fun put(code: Int) {
        when (state) {
            State.TEXT -> text(code)
            State.ESCAPE -> escape(code)
            State.CSI -> when {
                code == 27 -> state = State.ESCAPE
                code < 32 -> text(code) // controls act even in the middle of a sequence
                code in 64..126 -> { state = State.TEXT; csi(sequence.toString(), code.toChar()) }
                sequence.length < 64 -> sequence.appendCodePoint(code)
                else -> state = State.TEXT
            }
            State.CHARSET -> { lineDrawing = code == '0'.code; state = State.TEXT }
            State.IGNORE_ONE -> state = State.TEXT
            // Titles and other strings end with BEL or ESC \ and are not shown.
            State.STRING -> if (code == 7) state = State.TEXT else if (code == 27) state = State.STRING_ESCAPE
            State.STRING_ESCAPE -> state = if (code == '\\'.code) State.TEXT else State.STRING
        }
    }

    private fun text(code: Int) {
        when {
            code == 27 -> state = State.ESCAPE
            code == 13 -> x = 0
            code in 10..12 -> index()
            code == 8 -> if (x > 0) x = minOf(x, cols - 1) - 1 else if (y > 0) { y--; x = cols - 1 }
            code == 9 -> x = ((x / 8 + 1) * 8).coerceAtMost(cols - 1)
            code >= 32 && code != 127 -> print(if (lineDrawing) DRAWING[code] ?: code else code)
        }
    }

    private fun print(code: Int) {
        if (x >= cols) { grid[y].wrapped = true; x = 0; index() }
        grid[y].cells[x] = Cell(code, fg, bg, inverse, bold, underline)
        last = code
        x++
    }

    private fun escape(code: Int) {
        state = State.TEXT
        when (code.toChar()) {
            '[' -> { sequence.setLength(0); state = State.CSI }
            ']', 'P', '_', '^' -> state = State.STRING
            '(' -> state = State.CHARSET
            ')', '*', '+', '#', '%' -> state = State.IGNORE_ONE
            '7' -> { cursorX = x; cursorY = y }
            '8' -> restoreCursor()
            'D' -> index()
            'E' -> { x = 0; index() }
            'M' -> if (y == marginTop) scrollDown(marginTop, 1) else if (y > 0) y--
            'c' -> reset()
        }
    }

    private fun restoreCursor() {
        x = cursorX.coerceIn(0, cols - 1)
        y = cursorY.coerceIn(0, rows - 1)
    }

    private fun reset() {
        if (alternate) alternateScreen(false)
        style(listOf(0))
        for (r in 0 until rows) clearRow(r, 0, cols)
        x = 0
        y = 0
        marginTop = 0
        marginBottom = rows - 1
        lineDrawing = false
        cursorVisible = true
        applicationCursorKeys = false
        bracketedPaste = false
    }

    /** Line feed: scrolls when the cursor is at the bottom of the scrolling region. */
    private fun index() {
        if (y == marginBottom) scrollUp(marginTop, 1) else if (y < rows - 1) y++
    }

    /** Moves the rows from [from] to the bottom margin up by [count]. */
    private fun scrollUp(from: Int, count: Int) {
        repeat(count.coerceAtMost(marginBottom - from + 1)) {
            if (from == 0 && !alternate) history.addLast(grid[0])
            for (r in from until marginBottom) grid[r] = grid[r + 1]
            grid[marginBottom] = emptyLine()
        }
    }

    private fun scrollDown(from: Int, count: Int) {
        repeat(count.coerceAtMost(marginBottom - from + 1)) {
            for (r in marginBottom downTo from + 1) grid[r] = grid[r - 1]
            grid[from] = emptyLine()
        }
    }

    private fun emptyCell() = Cell(bg = bg)
    private fun emptyLine() = Line(Array(cols) { emptyCell() })

    private fun clearRow(row: Int, from: Int, to: Int) {
        for (c in from until to) grid[row].cells[c] = emptyCell()
        if (to == cols) grid[row].wrapped = false
    }

    private fun alternateScreen(on: Boolean) {
        val main = saved
        if (on && main == null) { saved = grid; mainX = x; mainY = y; grid = blank() }
        else if (!on && main != null) {
            grid = blank()
            for (r in 0 until minOf(rows, main.size)) {
                for (c in 0 until minOf(cols, main[r].cells.size)) grid[r].cells[c] = main[r].cells[c]
                grid[r].wrapped = main[r].wrapped
            }
            saved = null
            x = mainX.coerceIn(0, cols - 1)
            y = mainY.coerceIn(0, rows - 1)
        }
    }

    private fun mode(body: String, on: Boolean) {
        for (value in body.split(';')) when (value) {
            "1" -> applicationCursorKeys = on
            "25" -> cursorVisible = on
            "47", "1047", "1049" -> alternateScreen(on)
            "2004" -> bracketedPaste = on
        }
    }

    private fun csi(body: String, command: Char) {
        if (body.startsWith("?")) {
            if (command == 'h' || command == 'l') mode(body.substring(1), command == 'h')
            return
        }
        // Other private or extended forms (ESC [> c, ESC [ q with a space) are not ours.
        if (body.any { it !in '0'..'9' && it != ';' && it != ':' }) return
        val values = body.split(';', ':').map { it.toIntOrNull() ?: 0 }
        val first = values[0]
        val n = first.coerceIn(1, 10000)
        val at = x.coerceIn(0, cols - 1)
        val cells = grid[y].cells
        when (command) {
            'H', 'f' -> {
                y = (n - 1).coerceIn(0, rows - 1)
                x = (values.getOrElse(1) { 1 } - 1).coerceIn(0, cols - 1)
            }
            'A' -> y = (y - n).coerceAtLeast(if (y >= marginTop) marginTop else 0)
            'B', 'e' -> y = (y + n).coerceAtMost(if (y <= marginBottom) marginBottom else rows - 1)
            'C', 'a' -> x = (at + n).coerceAtMost(cols - 1)
            'D' -> x = (at - n).coerceAtLeast(0)
            'E' -> { x = 0; y = (y + n).coerceAtMost(rows - 1) }
            'F' -> { x = 0; y = (y - n).coerceAtLeast(0) }
            'G', '`' -> x = (n - 1).coerceAtMost(cols - 1)
            'd' -> y = (n - 1).coerceAtMost(rows - 1)
            'J' -> when (first) {
                0 -> { clearRow(y, x.coerceAtMost(cols), cols); for (r in y + 1 until rows) clearRow(r, 0, cols) }
                1 -> { for (r in 0 until y) clearRow(r, 0, cols); clearRow(y, 0, at + 1) }
                2 -> for (r in 0 until rows) clearRow(r, 0, cols)
                // What `clear` sends to empty the scrollback too.
                3 -> { dropped += history.size; history.clear() }
            }
            'K' -> when (first) {
                // Just after the last column there is nothing left to erase.
                0 -> clearRow(y, x.coerceAtMost(cols), cols)
                1 -> clearRow(y, 0, at + 1)
                2 -> clearRow(y, 0, cols)
            }
            'L' -> if (y in marginTop..marginBottom) scrollDown(y, n)
            'M' -> if (y in marginTop..marginBottom) {
                for (i in 0 until n.coerceAtMost(marginBottom - y + 1)) {
                    for (r in y until marginBottom) grid[r] = grid[r + 1]
                    grid[marginBottom] = emptyLine()
                }
            }
            '@' -> {
                val count = n.coerceAtMost(cols - at)
                for (c in cols - 1 downTo at + count) cells[c] = cells[c - count]
                clearRow(y, at, at + count)
            }
            'P' -> {
                val count = n.coerceAtMost(cols - at)
                for (c in at until cols - count) cells[c] = cells[c + count]
                clearRow(y, cols - count, cols)
            }
            'X' -> clearRow(y, at, (at + n).coerceAtMost(cols))
            'S' -> scrollUp(marginTop, n)
            'T' -> scrollDown(marginTop, n)
            'b' -> repeat(n.coerceAtMost(cols * rows)) { print(last) }
            'r' -> {
                val from = (n - 1).coerceAtMost(rows - 1)
                val to = (values.getOrElse(1) { 0 }.let { if (it == 0) rows else it } - 1).coerceAtMost(rows - 1)
                if (from < to) { marginTop = from; marginBottom = to; x = 0; y = 0 }
            }
            's' -> { cursorX = x; cursorY = y }
            'u' -> restoreCursor()
            'm' -> style(values)
            'n' -> if (first == 6) reply("\u001b[${y + 1};${at + 1}R") else if (first == 5) reply("\u001b[0n")
            'c' -> if (first == 0) reply("\u001b[?1;2c")
        }
    }

    private fun style(values: List<Int>) {
        var i = 0
        while (i < values.size) {
            val v = values[i]
            when (v) {
                0 -> { fg = Cell.DEFAULT; bg = Cell.NONE; inverse = false; bold = false; underline = false }
                1 -> bold = true
                4 -> underline = true
                7 -> inverse = true
                22 -> bold = false
                24 -> underline = false
                27 -> inverse = false
                in 30..37 -> fg = color(v - 30)
                39 -> fg = Cell.DEFAULT
                in 40..47 -> bg = color(v - 40)
                49 -> bg = Cell.NONE
                in 90..97 -> fg = color(v - 90 + 8)
                in 100..107 -> bg = color(v - 100 + 8)
                38, 48 -> {
                    var chosen: Int? = null
                    when (values.getOrNull(i + 1)) {
                        5 -> { chosen = values.getOrNull(i + 2)?.let { color(it) }; i += 2 }
                        2 -> {
                            if (i + 4 < values.size) chosen = rgb(values[i + 2], values[i + 3], values[i + 4])
                            i += 4
                        }
                    }
                    if (chosen != null) { if (v == 38) fg = chosen else bg = chosen }
                }
            }
            i++
        }
    }

    private fun rgb(r: Int, g: Int, b: Int) =
        (0xFF shl 24) or (r.coerceIn(0, 255) shl 16) or (g.coerceIn(0, 255) shl 8) or b.coerceIn(0, 255)

    /** The xterm palette: 16 named colours, a 6x6x6 cube and 24 greys. */
    private fun color(index: Int): Int = when {
        index in 0..15 -> PALETTE[index]
        index in 16..231 -> {
            val i = index - 16
            fun level(v: Int) = if (v == 0) 0 else 55 + v * 40
            rgb(level(i / 36), level(i / 6 % 6), level(i % 6))
        }
        index in 232..255 -> (8 + (index - 232) * 10).let { rgb(it, it, it) }
        else -> Cell.DEFAULT
    }

    companion object {
        const val HISTORY = 5000
        private val PALETTE = longArrayOf(
            0xFF5C6370, 0xFFE05561, 0xFF00C98D, 0xFFD6B64A, 0xFF4F8FF0, 0xFFB974F0, 0xFF3FC0D6, 0xFFD7DCE2,
            0xFF888888, 0xFFFF7B7B, 0xFF3DF5BB, 0xFFF5DD7A, 0xFF80B4FF, 0xFFD9A0FF, 0xFF7FE6F7, 0xFFFFFFFF
        ).map { it.toInt() }.toIntArray()
        /** The DEC line-drawing set, used for borders. */
        private val DRAWING = "`◆a▒f°g±j┘k┐l┌m└n┼o⎺p⎻q─r⎼s⎽t├u┤v┴w┬x│y≤z≥{π|≠}£~·"
            .chunked(2).associate { it[0].code to it[1].code }
    }
}
