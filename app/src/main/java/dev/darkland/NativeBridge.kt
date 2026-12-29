package dev.darkland

internal object NativeBridge {
    init { System.loadLibrary("darkland") }
    external fun start(shell: String, home: String, columns: Int): Int
    external fun reap()
    external fun hangup(fd: Int)
    external fun resize(fd: Int, rows: Int, columns: Int)
}
