package com.don1ng.environmentmonitor.service

import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import com.don1ng.environmentmonitor.MonitorApplication
import kotlinx.coroutines.*

class MonitorService : Service() {
    companion object { const val ACTION_STOP = "com.don1ng.environmentmonitor.STOP" }
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val repository get() = (application as MonitorApplication).repository
    private lateinit var notifications: MonitorNotifications
    private var wakeLock: PowerManager.WakeLock? = null
    private var wakeAcquiredAt = 0L
    override fun onCreate() {
        super.onCreate()
        notifications = MonitorNotifications(this)
    }
    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) { stopForeground(STOP_FOREGROUND_REMOVE); repository.setBackground(false); stopSelf(); return START_NOT_STICKY }
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(MonitorNotifications.ONGOING_ID, notifications.ongoing(repository.state.value), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
            else startForeground(MonitorNotifications.ONGOING_ID, notifications.ongoing(repository.state.value))
            repository.onReminder = notifications::alarm
            repository.remindersAllowed = notifications::allowed
            repository.setBackground(true)
            renewWakeLock()
            if (scope.coroutineContext[Job]?.children?.any() != true) {
                scope.launch { repository.state.collect { notifications.update(it) } }
                scope.launch { while (isActive) { delay(15_000); notifications.update(repository.state.value); if (android.os.SystemClock.elapsedRealtime() - wakeAcquiredAt >= 480_000) renewWakeLock() } }
            }
        } catch (_: Exception) {
            repository.showMessage("后台监测未启动，请在 App 内重新开启并检查系统权限")
            repository.setBackground(false)
            stopSelf()
            return START_NOT_STICKY
        }
        return START_STICKY
    }
    override fun onTimeout(startId: Int, fgsType: Int) {
        repository.showMessage("系统已结束后台服务，请打开 App 重新开启监测")
        stopForeground(STOP_FOREGROUND_REMOVE)
        stopSelf()
    }
    override fun onDestroy() {
        wakeLock?.let { if (it.isHeld) it.release() }
        repository.onReminder = null
        repository.remindersAllowed = { false }
        repository.setBackground(false)
        scope.cancel()
        super.onDestroy()
    }
    override fun onBind(intent: Intent?): IBinder? = null
    private fun renewWakeLock() {
        val lock = wakeLock ?: getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "$packageName:environment-monitor").apply { setReferenceCounted(false) }.also { wakeLock = it }
        // Only the explicitly enabled, visible foreground monitor holds this bounded lock.
        lock.acquire(600_000)
        wakeAcquiredAt = android.os.SystemClock.elapsedRealtime()
    }
}
