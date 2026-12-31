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

    private fun Screen.row(r: Int) = text(Pos(top + r, 0), Pos(top + r, cols - 1))

    @Test fun reads256AndTrueColours() {
        val s = screen()
        s.write("\u001b[38;5;196;48;2;1;2;3mA\u001b[0mB")
        assertEquals(0xFFFF0000.toInt(), s.grid[0].cells[0].fg)
        assertEquals(0xFF010203.toInt(), s.grid[0].cells[0].bg)
        assertEquals(Cell.DEFAULT, s.grid[0].cells[1].fg)
    }

    @Test fun scrollsOnlyInsideTheRegion() {
        val s = screen()
        s.write("a\r\nb\r\nc\r\nstatus\u001b[1;3r\u001b[3;1H\n")
        assertEquals("b", s.row(0))
        assertEquals("c", s.row(1))
        assertEquals("", s.row(2))
        assertEquals("status", s.row(3))
    }

    @Test fun insertsAndDeletes() {
        val s = screen()
        s.write("abcdef\u001b[1;2H\u001b[2P")
        assertEquals("adef", s.row(0))
        s.write("\u001b[2@XY")
        assertEquals("aXYdef", s.row(0))
        s.write("\u001b[1;1H\u001b[L")
        assertEquals("aXYdef", s.row(1))
        s.write("\u001b[M")
        assertEquals("aXYdef", s.row(0))
    }

    @Test fun fullScreenProgramsLeaveNoTrace() {
        val s = screen()
        s.write("shell\r\n\u001b[?1049h\u001b[?1h")
        assertTrue(s.alternate)
        assertTrue(s.applicationCursorKeys)
        for (i in 1..30) s.write("x$i\r\n")
        s.write("\u001b[?1l\u001b[?1049l")
        assertTrue(s.history.isEmpty())
        assertEquals("shell", s.all())
    }

    @Test fun hidesTitlesAndAnswersQuestions() {
        val s = screen()
        var answer = ""
        s.reply = { answer += it }
        s.write("\u001b]0;title\u0007\u001b]2;more\u001b\\ab\u001b[6n")
        assertEquals("ab", s.all())
        assertEquals("\u001b[1;3R", answer)
    }

    @Test fun drawsBordersAndRepeats() {
        val s = screen()
        s.write("\u001b(0lqk\u001b(B-\u001b[3b")
        assertEquals("┌─┐----", s.row(0))
    }

    @Test fun keepsSplitSurrogatesTogether() {
        val s = screen()
        s.write("\uD83D")
        s.write("\uDE00")
        assertEquals("\uD83D\uDE00", s.all())
    }

    @Test fun eraseKeepsAJustFilledLastColumn() {
        val s = screen()
        s.write("0123456789\u001b[K")
        assertEquals("0123456789", s.row(0))
    }

    @Test fun themesRecolourPaletteCellsButNotTrueColour() {
        val s = screen()
        s.write("\u001b[31mA\u001b[38;2;1;2;3mB")
        val red = s.grid[0].cells[0].fg
        val light = Theme.named("Light")
        assertEquals(0xFFC62828.toInt(), light.resolve(red))
        assertEquals(0xFF010203.toInt(), light.resolve(s.grid[0].cells[1].fg))
        assertEquals(light.foreground, light.resolve(Cell.DEFAULT))
        assertTrue(light.light)
        assertTrue(!Theme.named("Dracula").light)
    }
}
