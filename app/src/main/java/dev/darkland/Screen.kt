package dev.darkland

import android.graphics.Color
import android.text.SpannableStringBuilder
import android.text.Spanned
import android.text.style.ForegroundColorSpan

/** Minimal line-oriented terminal: colors, CR, BS, clear. No full-screen programs. */
internal class Screen {
    val text = SpannableStringBuilder()
    private var color = 0
    private var escape: StringBuilder? = null
    private var carriage = false
    private val palette = intArrayOf(
        Color.GRAY, Color.rgb(255, 95, 95), Color.rgb(0, 229, 160), Color.rgb(230, 200, 90),
        Color.rgb(100, 160, 255), Color.rgb(200, 130, 255), Color.rgb(90, 210, 230), Color.WHITE
    )

    fun write(chunk: CharArray, count: Int) {
        for (i in 0 until count) put(chunk[i])
        if (text.length > 60000) text.delete(0, text.length - 50000)
    }

    private fun put(c: Char) {
        val sequence = escape
        if (sequence != null) {
            sequence.append(c)
            if (sequence.length == 1 && c != '[') escape = null
            else if (sequence.length > 1 && c in '@'..'~') { control(sequence.substring(1)); escape = null }
            else if (sequence.length > 32) escape = null
            return
        }
        if (carriage) {
            carriage = false
            if (c != '\n') text.delete(text.lastIndexOf("\n") + 1, text.length)
        }
        when {
            c == '\u001b' -> escape = StringBuilder()
            c == '\r' -> carriage = true
            c == '\b' -> if (text.isNotEmpty() && text.last() != '\n') text.delete(text.length - 1, text.length)
            c == '\n' || c == '\t' || c >= ' ' -> {
                val start = text.length
                text.append(c)
                if (color != 0) text.setSpan(ForegroundColorSpan(color), start, start + 1, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
            }
        }
    }

    private fun control(body: String) {
        if (body.endsWith("J") && body.startsWith("2")) text.clear()
        if (!body.endsWith("m")) return
        for (code in body.dropLast(1).split(';').map { it.toIntOrNull() ?: 0 }) {
            if (code == 0 || code == 39) color = 0
            else if (code in 30..37) color = palette[code - 30]
            else if (code in 90..97) color = palette[code - 90]
        }
    }
}
