package dev.darkland

/** A colour scheme. Cells store palette numbers, so changing it also recolours old output. */
internal class Theme(val name: String, val background: Int, val foreground: Int, private val palette: IntArray) {
    /** The ARGB value of a colour stored in a [Cell] (not [Cell.NONE]). */
    fun resolve(color: Int): Int = when {
        color == Cell.DEFAULT -> foreground
        color ushr 24 == 0 && color >= Cell.INDEXED -> palette[(color - Cell.INDEXED) and 15]
        else -> color
    }

    /** Light background: the system bar icons must be dark. */
    val light get() = ((background shr 16 and 255) * 3 + (background shr 8 and 255) * 6 + (background and 255)) / 10 > 140

    companion object {
        private fun rgb(vararg values: Long) = IntArray(values.size) { (0xFF000000 or values[it]).toInt() }
        private fun theme(name: String, background: Long, foreground: Long, vararg palette: Long) =
            Theme(name, rgb(background)[0], rgb(foreground)[0], rgb(*palette))

        val all = listOf(
            theme("DARKLAND", 0x000000, 0xE1E6EB,
                0x5C6370, 0xE05561, 0x00C98D, 0xD6B64A, 0x4F8FF0, 0xB974F0, 0x3FC0D6, 0xD7DCE2,
                0x888888, 0xFF7B7B, 0x3DF5BB, 0xF5DD7A, 0x80B4FF, 0xD9A0FF, 0x7FE6F7, 0xFFFFFF),
            theme("Dracula", 0x282A36, 0xF8F8F2,
                0x21222C, 0xFF5555, 0x50FA7B, 0xF1FA8C, 0xBD93F9, 0xFF79C6, 0x8BE9FD, 0xF8F8F2,
                0x6272A4, 0xFF6E6E, 0x69FF94, 0xFFFFA5, 0xD6ACFF, 0xFF92DF, 0xA4FFFF, 0xFFFFFF),
            theme("Gruvbox", 0x282828, 0xEBDBB2,
                0x282828, 0xCC241D, 0x98971A, 0xD79921, 0x458588, 0xB16286, 0x689D6A, 0xA89984,
                0x928374, 0xFB4934, 0xB8BB26, 0xFABD2F, 0x83A598, 0xD3869B, 0x8EC07C, 0xEBDBB2),
            theme("Solarized dark", 0x002B36, 0x93A1A1,
                0x073642, 0xDC322F, 0x859900, 0xB58900, 0x268BD2, 0xD33682, 0x2AA198, 0xEEE8D5,
                0x657B83, 0xCB4B16, 0x859900, 0xB58900, 0x268BD2, 0x6C71C4, 0x2AA198, 0xFDF6E3),
            theme("Light", 0xFAFAFA, 0x202428,
                0x202428, 0xC62828, 0x1B7F3B, 0x8A6100, 0x1E5BC6, 0x8E24AA, 0x00707F, 0x6B7280,
                0x555B66, 0xD84343, 0x23924A, 0x9C6F00, 0x2D6FE0, 0xA23BC0, 0x00859A, 0x404650),
        )

        fun named(name: String?) = all.firstOrNull { it.name == name } ?: all[0]
    }
}
