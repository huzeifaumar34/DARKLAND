package dev.darkland

import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.net.wifi.WifiManager
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import android.provider.Settings

/** Keeps the process, and so the shells, alive while the app is in the background. */
class SessionService : Service() {
    private var wakeLock: PowerManager.WakeLock? = null
    private var wifiLock: WifiManager.WifiLock? = null

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        Sessions.onCount = { if (Sessions.list.isEmpty()) stopSelf() else show() }
        when (intent?.action) {
            WAKE_LOCK -> if (wakeLock == null) acquire() else release()
            EXIT -> {
                show() // a service started in the foreground must show its notification first
                release()
                Sessions.list.toList().forEach { Sessions.close(it) }
                stopSelf()
                return START_NOT_STICKY
            }
        }
        show()
        return START_NOT_STICKY
    }

    private fun show() {
        val builder = if (Build.VERSION.SDK_INT >= 26) {
            getSystemService(NotificationManager::class.java).createNotificationChannel(
                NotificationChannel("sessions", "Sessions", NotificationManager.IMPORTANCE_LOW))
            Notification.Builder(this, "sessions")
        } else @Suppress("DEPRECATION") Notification.Builder(this)
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE)
        fun service(request: Int, action: String) = PendingIntent.getService(this, request,
            Intent(this, SessionService::class.java).setAction(action), PendingIntent.FLAG_IMMUTABLE)
        fun button(label: String, target: PendingIntent) = Notification.Action.Builder(null, label, target).build()
        val count = Sessions.list.size
        val held = wakeLock != null
        val text = "$count session" + (if (count == 1) "" else "s") + if (held) " (wake lock held)" else ""
        startForeground(1, builder.setSmallIcon(R.drawable.ic_foreground).setContentTitle("DARKLAND")
            .setContentText(text).setContentIntent(open)
            .addAction(button("Exit", service(1, EXIT)))
            .addAction(button(if (held) "Release wakelock" else "Acquire wakelock", service(2, WAKE_LOCK)))
            .build())
    }

    /** Keeps the CPU and Wi-Fi on with the screen off, until released. */
    @SuppressLint("WakelockTimeout")
    private fun acquire() {
        wakeLock = (getSystemService(Context.POWER_SERVICE) as PowerManager)
            .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "darkland:sessions").apply { acquire() }
        @Suppress("DEPRECATION")
        wifiLock = (applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager)
            .createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "darkland:sessions").apply { acquire() }
        askToIgnoreBatteryOptimizations()
    }

    /** Without this, many phones still kill or freeze the app in the background. */
    @SuppressLint("BatteryLife")
    private fun askToIgnoreBatteryOptimizations() {
        val power = getSystemService(Context.POWER_SERVICE) as PowerManager
        if (power.isIgnoringBatteryOptimizations(packageName)) return
        val request = Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse("package:$packageName"))
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        runCatching { startActivity(request) }
    }

    private fun release() {
        wakeLock?.let { if (it.isHeld) it.release() }
        wifiLock?.let { if (it.isHeld) it.release() }
        wakeLock = null
        wifiLock = null
    }

    override fun onDestroy() {
        Sessions.onCount = {}
        release()
        super.onDestroy()
    }

    private companion object {
        const val EXIT = "exit"
        const val WAKE_LOCK = "wakelock"
    }
}
