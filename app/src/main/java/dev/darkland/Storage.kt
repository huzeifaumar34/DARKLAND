package dev.darkland

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.os.Environment
import android.system.Os
import android.system.OsConstants
import java.io.File

/** Links ~/storage to the phone's shared storage, like termux-setup-storage. */
internal object Storage {
    fun allowed(context: Context) =
        context.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED

    fun request(activity: Activity, code: Int) = activity.requestPermissions(
        arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE), code)

    /** Creates or refreshes the links. Returns false if one could not be made. */
    @Suppress("DEPRECATION") // the paths are what a shell needs; the app targets API 28
    fun link(context: Context): Boolean {
        val folder = File(context.filesDir.canonicalFile, "storage")
        if (!folder.isDirectory && !folder.mkdirs()) return false
        val shared = Environment.getExternalStorageDirectory()
        val targets = mapOf(
            "shared" to shared,
            "downloads" to Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS),
            "documents" to Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS),
            "dcim" to Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DCIM),
            "pictures" to Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_PICTURES),
            "music" to Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_MUSIC),
            "movies" to Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_MOVIES),
        )
        var complete = true
        for ((name, target) in targets) {
            val link = File(folder, name)
            runCatching {
                val mode = runCatching { Os.lstat(link.path).st_mode }.getOrNull()
                // Only links are replaced: a real file or folder with this name stays.
                if (mode != null && OsConstants.S_ISLNK(mode)) link.delete()
                Os.symlink(target.absolutePath, link.path)
            }.onFailure { complete = false }
        }
        return complete
    }
}
