package dev.darkland

internal object NativeBridge {
    init { System.loadLibrary("darkland") }
    external fun start(home: String, columns: Int): Int
    external fun reap()
}
