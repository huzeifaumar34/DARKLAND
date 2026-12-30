package dev.darkland

import android.content.Context
import android.net.Uri
import android.os.Build
import android.system.Os
import android.system.OsConstants
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.util.zip.ZipInputStream

/** Installs bootstrap-arm.zip (apt, bash, coreutils) into files/usr. */
internal object Bootstrap {
    /** The packages are compiled for this package name, so the paths only match it. */
    private const val PACKAGE = "dev.darkland"
    private const val ARCHIVE = "bootstrap-arm.zip"
    private const val NEEDED_BYTES = 700L * 1024 * 1024

    @Volatile var running = false
        private set

    private fun prefix(context: Context) = File(context.filesDir.canonicalFile, "usr")

    fun installed(context: Context) = File(prefix(context), "bin/bash").exists()

    /** Why this phone or build cannot use the bootstrap, or null. */
    fun unsupported(context: Context): String? = when {
        context.packageName != PACKAGE -> "Install the release APK: this build uses another package name."
        "armeabi-v7a" !in Build.SUPPORTED_32_BIT_ABIS -> "This phone cannot run 32-bit ARM programs."
        context.filesDir.usableSpace < NEEDED_BYTES -> "Free at least 700 MB of storage first."
        else -> null
    }

    /** Blocking: call it from a background thread. Returns the message to show. */
    fun install(context: Context, source: Uri, progress: (String) -> Unit): String {
        synchronized(this) {
            if (running) return "An installation is already running."
            running = true
        }
        val staging = File(context.filesDir.canonicalFile, "usr-staging")
        try {
            val target = prefix(context)
            if (installed(context)) return "Packages are already installed."
            delete(staging)
            if (!staging.mkdirs()) throw IOException("cannot create $staging")
            progress("Extracting…")
            val input = context.contentResolver.openInputStream(source) ?: throw IOException("cannot open the file")
            input.use { extract(it, staging, progress) }
            if (!File(staging, "bin/bash").exists() || !File(staging, "bin/apt").exists())
                throw IOException("this is not $ARCHIVE")
            disableForeignRepositories(staging)
            delete(target) // only an incomplete installation can be here
            if (!staging.renameTo(target)) throw IOException("cannot move the files into place")
            progress("Configuring packages…")
            val status = configure(context, target)
            return if (status == 0) "Packages installed. Open a new session (☰)."
            else "Files installed, but configuration ended with status $status. Open a new session (☰)."
        } catch (error: Exception) {
            runCatching { delete(staging) }
            return "Installation failed: ${error.message}"
        } finally {
            running = false
        }
    }

    /** Accepts bootstrap-arm.zip itself, or the GitHub artifact zip that contains it. */
    private fun extract(input: InputStream, staging: File, progress: (String) -> Unit) {
        var zip = ZipInputStream(input.buffered())
        var entry = zip.nextEntry ?: throw IOException("not a zip file")
        if (entry.name == ARCHIVE) {
            zip = ZipInputStream(zip)
            entry = zip.nextEntry ?: throw IOException("$ARCHIVE is empty")
        }
        val links = ArrayList<Pair<String, String>>()
        var count = 0
        while (true) {
            val name = entry.name
            if (name == "SYMLINKS.txt") {
                zip.readBytes().toString(Charsets.UTF_8).lineSequence().filter { it.isNotEmpty() }.forEach { line ->
                    val parts = line.split("←")
                    if (parts.size != 2) throw IOException("bad symlink line")
                    links.add(parts[0] to parts[1])
                }
            } else {
                val file = inside(staging, name)
                if (entry.isDirectory) file.mkdirs()
                else {
                    file.parentFile?.mkdirs()
                    file.outputStream().use { zip.copyTo(it) }
                    Os.chmod(file.path, 448) // 0700, private to the app
                    if (++count % 500 == 0) progress("Extracting… $count files")
                }
            }
            entry = zip.nextEntry ?: break
        }
        if (links.isEmpty()) throw IOException("the archive has no SYMLINKS.txt")
        // Links come last, so that no file is ever written through one.
        for ((destination, name) in links) {
            val link = inside(staging, name)
            link.parentFile?.mkdirs()
            Os.symlink(destination, link.path)
        }
    }

    private fun inside(root: File, name: String): File {
        val clean = name.removePrefix("./")
        if (clean.startsWith("/") || clean.split('/').any { it == ".." }) throw IOException("unsafe path: $name")
        return File(root, clean)
    }

    /** Deletes a tree without following symbolic links. */
    private fun delete(file: File) {
        val mode = runCatching { Os.lstat(file.path).st_mode }.getOrNull() ?: return
        if (OsConstants.S_ISDIR(mode)) file.listFiles()?.forEach { delete(it) }
        if (!file.delete()) throw IOException("cannot delete $file")
    }

    /** Termux's repositories hold packages built for /data/data/com.termux; they would not work here. */
    private fun disableForeignRepositories(staging: File) {
        val apt = File(staging, "etc/apt")
        File(apt, "sources.list").writeText("# No DARKLAND package repository yet.\n")
        File(apt, "sources.list.d").listFiles()?.forEach { delete(it) }
    }

    /** Runs the postinst scripts of the extracted packages. */
    private fun configure(context: Context, prefix: File): Int {
        val script = File(prefix, "etc").walkTopDown()
            .firstOrNull { it.name == "termux-bootstrap-second-stage.sh" } ?: return 0
        val log = File(context.filesDir, "bootstrap.log")
        // Through sh so the output goes to a log file on every Android version.
        val builder = ProcessBuilder("/system/bin/sh", "-c", "exec \"\$0\" \"\$1\" >\"\$2\" 2>&1",
            File(prefix, "bin/bash").path, script.path, log.path)
        builder.environment().apply {
            put("PREFIX", prefix.path)
            put("HOME", context.filesDir.canonicalPath)
            put("TMPDIR", File(prefix, "tmp").apply { mkdirs() }.path)
            put("PATH", "${prefix.path}/bin:/system/bin")
            val exec = File(prefix, "lib/libtermux-exec.so")
            // 32-bit library: preloading it would break the 64-bit /system/bin/sh.
            if (Build.SUPPORTED_64_BIT_ABIS.isEmpty() && exec.exists()) put("LD_PRELOAD", exec.path)
        }
        return builder.start().waitFor()
    }
}
