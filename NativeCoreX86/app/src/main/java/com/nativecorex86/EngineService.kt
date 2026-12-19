package com.nativecorex86

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.Service
import android.content.Context
import android.content.Intent
import android.os.Binder
import android.os.Build
import android.os.IBinder

/**
 * ForegroundService, в котором живёт нативный движок (раздел 4.3 ТЗ).
 *
 * Сервис объявлен с android:process=":engine" — UI-процесс и процесс движка
 * разведены; движок получает приоритет через нативный слой (nice/SCHED,
 * CPU-pinning), а foreground-статус не даёт системе выгрузить его на 1 ГБ ОЗУ.
 */
class EngineService : Service() {

    inner class LocalBinder : Binder() {
        val service: EngineService get() = this@EngineService
    }

    private val binder = LocalBinder()

    override fun onBind(intent: Intent?): IBinder = binder

    override fun onCreate() {
        super.onCreate()
        instance = this
        try {
            NativeBridge.nativeInit(applicationInfo.dataDir)
        } catch (t: Throwable) {
            // библиотека ещё не загружена/нет — статус покажет MainActivity
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        startForeground(NOTIF_ID, buildNotification("NativeCoreX86: движок активен", "Инициализация…"))
        return START_STICKY
    }

    fun updateNotification(title: String, text: String) {
        try {
            val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            nm.notify(NOTIF_ID, buildNotification(title, text))
        } catch (e: Exception) { /* уведомления могут быть отключены пользователем */ }
    }

    private fun buildNotification(title: String, text: String): Notification {
        if (Build.VERSION.SDK_INT >= 26) {
            val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            val ch = NotificationChannel(CHANNEL_ID, "Движок", NotificationManager.IMPORTANCE_LOW)
            ch.description = "Фоновое выполнение движка NativeCoreX86"
            nm.createNotificationChannel(ch)
            return Notification.Builder(this, CHANNEL_ID)
                .setContentTitle(title)
                .setContentText(text)
                .setSmallIcon(android.R.drawable.sym_def_app_icon)
                .setOngoing(true)
                .build()
        }
        @Suppress("DEPRECATION")
        return Notification.Builder(this)
            .setContentTitle(title)
            .setContentText(text)
            .setSmallIcon(android.R.drawable.sym_def_app_icon)
            .setOngoing(true)
            .build()
    }

    override fun onDestroy() {
        try { NativeBridge.nativeStop() } catch (t: Throwable) {}
        instance = null
        super.onDestroy()
    }

    companion object {
        const val CHANNEL_ID = "ncx_engine"
        const val NOTIF_ID = 486

        @Volatile var instance: EngineService? = null
            private set

        fun start(ctx: Context) {
            val i = Intent(ctx, EngineService::class.java)
            if (Build.VERSION.SDK_INT >= 26) ctx.startForegroundService(i)
            else ctx.startService(i)
        }

        fun stop(ctx: Context) {
            ctx.stopService(Intent(ctx, EngineService::class.java))
        }
    }
}
