package com.velorahook.ui

import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.os.Build
import androidx.core.app.NotificationCompat

object Notifier {
    private const val CHANNEL = "velora_hook"
    private const val ID = 4201

    fun post(ctx: Context, title: String, text: String) {
        val nm = ctx.getSystemService(NotificationManager::class.java) ?: return
        if (Build.VERSION.SDK_INT >= 26) {
            nm.createNotificationChannel(
                NotificationChannel(CHANNEL, "Velora Hook", NotificationManager.IMPORTANCE_DEFAULT)
            )
        }
        val pi = PendingIntent.getActivity(
            ctx, 0,
            Intent(ctx, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
            PendingIntent.FLAG_UPDATE_CURRENT or
                (if (Build.VERSION.SDK_INT >= 23) PendingIntent.FLAG_IMMUTABLE else 0),
        )
        val n = NotificationCompat.Builder(ctx, CHANNEL)
            .setSmallIcon(android.R.drawable.ic_menu_preferences)
            .setContentTitle(title)
            .setContentText(text)
            .setContentIntent(pi)
            .setAutoCancel(true)
            .build()
        try {
            nm.notify(ID, n)
        } catch (_: Throwable) {
        }
    }

    /** called after boot / after save */
    fun update(ctx: Context) {
        val cfg = HookConfig.load()
        when {
            !cfg.enabled -> post(ctx, "Velora Hook", "Module not enabled — tap to enable")
            HookConfig.hookActiveCount() > 0 -> post(ctx, "Velora Hook loaded", "Hook is active — tap to open")
            else -> post(ctx, "Velora Hook", "Waiting for soft reboot to load the hook")
        }
    }
}
