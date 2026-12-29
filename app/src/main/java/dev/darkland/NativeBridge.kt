package dev.darkland

internal object NativeBridge {
    init { System.loadLibrary("darkland") }
    external fun nativeInitialize(homeDirectory: String): String
    external fun nativeExecute(commandLine: String): String
    external fun nativeShutdown()
}
