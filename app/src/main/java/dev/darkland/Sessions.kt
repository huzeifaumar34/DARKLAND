package dev.darkland

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.os.ParcelFileDescriptor
import java.io.FileOutputStream
import java.io.InputStreamReader
import java.util.concurrent.Executors
import kotlin.concurrent.thread

internal class Session(val number: Int, val pty: ParcelFileDescriptor?) {
    val screen = Screen()
    var name: String? = null
    val label get() = name ?: "Session $number"
    val writer = Executors.newSingleThreadExecutor()

    fun send(value: String) {
        val fd = pty?.fileDescriptor ?: return
        if (writer.isShutdown) return
        writer.execute { runCatching { FileOutputStream(fd).write(value.toByteArray()) } }
    }
}

/** Shell sessions live here so they survive the activity. Main thread only. */
internal object Sessions {
    val list = ArrayList<Session>()
    var current: Session? = null
    var onChange: () -> Unit = {}
    /** A session was opened or closed. */
    var onCount: () -> Unit = {}
    private var next = 1
    private val main = Handler(Looper.getMainLooper())

    fun create(context: Context) {
        val app = context.applicationContext
        val fd = NativeBridge.start("${app.applicationInfo.nativeLibraryDir}/libdarklandsh.so", app.filesDir.absolutePath, 40)
        val session = Session(next++, if (fd < 0) null else ParcelFileDescriptor.adoptFd(fd))
        list.add(session)
        session.screen.reply = session::send
        current = session
        val pty = session.pty
        if (pty == null) session.screen.write("darkland: could not start the shell")
        else {
            val input = ParcelFileDescriptor.AutoCloseInputStream(pty.dup())
            thread(isDaemon = true) {
                val buffer = CharArray(4096)
                runCatching {
                    InputStreamReader(input, Charsets.UTF_8).use { reader ->
                        while (true) {
                            val count = reader.read(buffer)
                            if (count < 0) break
                            val chunk = String(buffer, 0, count)
                            main.post { session.screen.write(chunk); if (current === session) onChange() }
                            Thread.sleep(4)
                        }
                    }
                }
                NativeBridge.reap()
                main.post { remove(session) }
            }
        }
        onCount()
        onChange()
    }

    fun close(session: Session) {
        session.pty?.let { NativeBridge.hangup(it.fd) }
        remove(session)
    }

    private fun remove(session: Session) {
        val index = list.indexOf(session)
        if (index < 0) return
        list.removeAt(index)
        session.writer.shutdown()
        runCatching { session.pty?.close() }
        if (current === session) current = list.getOrNull(index.coerceAtMost(list.size - 1))
        onCount()
        onChange()
    }
}
