package dev.darkland

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ScreenTest {
    private fun screen(rows: Int = 4, cols: Int = 10) = Screen().apply { resize(rows, cols) }
    private fun Screen.all() = text(Pos(dropped, 0), Pos(top + rows - 1, cols - 1)).trimEnd()

    @Test fun copiesLinesWithTheirBreaks() {
        val s = screen()
        s.write("one\r\ntwo\r\n")
        assertEquals("one\ntwo", s.all())
    }

    @Test fun joinsWrappedRows() {
        val s = screen()
        s.write("abcdefghijKLMNO\r\nz")
        assertEquals("abcdefghijKLMNO\nz", s.all())
    }

    @Test fun selectsAcrossTheScrollback() {
        val s = screen()
        for (i in 1..20) s.write("line$i\r\n")
        assertEquals("line2\nline3", s.text(Pos(1, 0), Pos(2, 9)))
    }

    @Test fun findsTheWordUnderTheFinger() {
        val s = screen(cols = 20)
        s.write("ls /data/x  y")
        val (first, last) = s.wordAt(Pos(0, 6))
        assertEquals("/data/x", s.text(first, last))
    }

    @Test fun clearEmptiesTheScrollbackToo() {
        val s = screen()
        for (i in 1..20) s.write("line$i\r\n")
        s.write("\u001b[H\u001b[2J\u001b[3J")
        assertTrue(s.history.isEmpty())
        assertEquals("", s.all())
    }

    @Test fun positionsSurviveTrimming() {
        val s = screen()
        for (i in 1..Screen.HISTORY + 100) s.write("l$i\r\n")
        assertEquals(Screen.HISTORY, s.history.size)
        assertEquals("l200", s.text(Pos(199, 0), Pos(199, 9)))
    }

    @Test fun tracksBracketedPaste() {
        val s = screen()
        s.write("\u001b[?2004h")
        assertTrue(s.bracketedPaste)
        s.write("\u001b[?2004l")
        assertTrue(!s.bracketedPaste)
    }
}
