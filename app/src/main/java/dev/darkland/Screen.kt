package dev.darkland

import android.graphics.Color

internal class Cell(var code: Int = 32, var fg: Int = DEFAULT, var inverse: Boolean = false) {
    companion object { val DEFAULT = Color.rgb(225, 230, 235) }
}

/** Small VT100 subset: enough for the shell and nanico. */
internal class Screen {
    var rows = 24
    var cols = 80
    var x = 0
    var y = 0
    var cursorVisible = true
    val history = ArrayList<Array<Cell>>()
    var grid = blank()
    private var saved: Array<Array<Cell>>? = null
    private var savedX = 0
    private var savedY = 0
    private var fg = Cell.DEFAULT
    private var inverse = false
    private var escape: StringBuilder? = null
    private val palette = intArrayOf(
        Color.GRAY, Color.rgb(255, 95, 95), Color.rgb(0, 229, 160), Color.rgb(230, 200, 90),
        Color.rgb(100, 160, 255), Color.rgb(200, 130, 255), Color.rgb(90, 210, 230), Color.WHITE
    )

    private fun line() = Array(cols) { Cell() }
    private fun blank() = Array(rows) { line() }

    fun resize(newRows: Int, newCols: Int) {
        val old = grid
        val drop = (y - newRows + 1).coerceAtLeast(0)
        if (saved == null) for (i in 0 until drop) history.add(old[i])
        rows = newRows
        cols = newCols
        grid = Array(rows) { r ->
            Array(cols) { c -> old.getOrNull(r + drop)?.getOrNull(c) ?: Cell() }
        }
        y = (y - drop).coerceIn(0, rows - 1)
        x = x.coerceIn(0, cols - 1)
    }

    fun write(text: String) {
        var i = 0
        while (i < text.length) {
            val code = text.codePointAt(i)
            i += Character.charCount(code)
            put(code)
        }
        while (history.size > 2000) history.removeAt(0)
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
                if (x >= cols) { x = 0; newLine() }
                grid[y][x] = Cell(code, fg, inverse)
                x++
            }
        }
    }

    private fun newLine() {
        if (y < rows - 1) { y++; return }
        if (saved == null) history.add(grid[0])
        for (r in 0 until rows - 1) grid[r] = grid[r + 1]
        grid[rows - 1] = line()
    }

    private fun clearRow(row: Int, from: Int, to: Int) {
        for (c in from until to) grid[row][c] = Cell()
    }

    private fun control(body: String, command: Char) {
        if (body.startsWith("?")) {
            val on = command == 'h'
            if (body == "?25") cursorVisible = on
            if (body == "?1049") {
                val main = saved
                if (on && main == null) { saved = grid; savedX = x; savedY = y; grid = blank() }
                else if (!on && main != null) {
                    grid = blank()
                    for (r in 0 until minOf(rows, main.size))
                        for (c in 0 until minOf(cols, main[r].size)) grid[r][c] = main[r][c]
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
            'J' -> if (values[0] >= 2) {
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
}
