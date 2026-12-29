package dev.darkland

internal object NativeBridge {
    init { System.loadLibrary("darkland") }
    external fun start(home: String, columns: Int): Int
    external fun reap()
    external fun resize(fd: Int, rows: Int, columns: Int)
}
