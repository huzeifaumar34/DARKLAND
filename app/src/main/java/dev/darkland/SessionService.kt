package dev.darkland

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.os.Build
import android.os.IBinder

/** Keeps the process, and so the shells, alive while the app is in the background. */
class SessionService : Service() {
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val builder = if (Build.VERSION.SDK_INT >= 26) {
            getSystemService(NotificationManager::class.java).createNotificationChannel(
                NotificationChannel("sessions", "Sessions", NotificationManager.IMPORTANCE_LOW))
            Notification.Builder(this, "sessions")
        } else @Suppress("DEPRECATION") Notification.Builder(this)
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        val exit = PendingIntent.getService(this, 1,
            Intent(this, SessionService::class.java).setAction("exit"), PendingIntent.FLAG_IMMUTABLE)
        startForeground(1, builder.setSmallIcon(R.drawable.ic_foreground).setContentTitle("DARKLAND")
            .setContentText("Shell sessions are running").setContentIntent(open)
            .addAction(Notification.Action.Builder(null, "Exit", exit).build()).build())
        if (intent?.action == "exit") {
            Sessions.list.toList().forEach { Sessions.close(it) }
            stopSelf()
        }
        return START_NOT_STICKY
    }
}
