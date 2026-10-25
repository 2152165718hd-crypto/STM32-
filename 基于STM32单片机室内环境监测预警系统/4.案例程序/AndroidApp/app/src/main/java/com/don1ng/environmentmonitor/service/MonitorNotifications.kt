package com.don1ng.environmentmonitor.service

import android.app.*
import android.content.Context
import android.content.Intent
import android.annotation.SuppressLint
import android.Manifest
import android.content.pm.PackageManager
import android.os.Build
import com.don1ng.environmentmonitor.MainActivity
import com.don1ng.environmentmonitor.R
import com.don1ng.environmentmonitor.data.MonitorState
import com.don1ng.environmentmonitor.domain.AlarmEvent
import com.don1ng.environmentmonitor.domain.Metric
import com.don1ng.environmentmonitor.domain.ReadingQuality
import com.don1ng.environmentmonitor.domain.TimeText

class MonitorNotifications(private val context: Context) {
    private val manager = context.getSystemService(NotificationManager::class.java)
    companion object { const val ONGOING_ID = 100; const val ALARM_ID = 101; const val STATUS = "monitor_status"; const val WARNING = "environment_warning"; const val CRITICAL = "environment_critical" }
    init {
        manager.createNotificationChannel(NotificationChannel(STATUS, "后台监测状态", NotificationManager.IMPORTANCE_LOW).apply { description = "持续监测运行状态"; setShowBadge(false) })
        manager.createNotificationChannel(NotificationChannel(WARNING, "一级环境预警", NotificationManager.IMPORTANCE_DEFAULT).apply { description = "指标超出设定上下限"; enableVibration(true) })
        manager.createNotificationChannel(NotificationChannel(CRITICAL, "二级环境报警", NotificationManager.IMPORTANCE_HIGH).apply { description = "指标严重异常或报警升级"; enableVibration(true); vibrationPattern = longArrayOf(0, 250, 150, 250, 150, 450) })
    }
    private fun open(): PendingIntent = PendingIntent.getActivity(context, 0, Intent(context, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP), PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
    fun ongoing(state: MonitorState): Notification {
        val now = System.currentTimeMillis()
        val snapshot = state.snapshot
        val description = when {
            state.authenticationRequired -> "连接凭据失效，请打开 App 更新"
            state.profile == null -> "请打开 App 完成连接设置"
            state.error != null -> "网络连接中断，正在尝试恢复"
            !snapshot.canControl(now) -> "设备离线或数据过期 · 等待设备更新"
            (snapshot.alarm?.mask ?: 0) != 0 -> "${if (snapshot.alarm!!.level == 2) "二级报警" else "一级预警"} · ${snapshot.alarm!!.description}"
            (snapshot.int("fault_mask") ?: 0) != 0 -> "部分传感器异常 · 请检查设备"
            Metric.entries.any { snapshot.reading(it, now).quality != ReadingQuality.LIVE } -> "部分数据待更新 · 等待读数同步"
            else -> "设备在线 · 环境正常 · ${TimeText.format(snapshot.newestReadingTime, "HH:mm:ss") }"
        }
        val stop = PendingIntent.getService(context, 1, Intent(context, MonitorService::class.java).setAction(MonitorService.ACTION_STOP), PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
        return Notification.Builder(context, STATUS).setSmallIcon(R.drawable.ic_notification).setContentTitle("室内环境持续监测").setContentText(description).setStyle(Notification.BigTextStyle().bigText(description)).setContentIntent(open()).setOngoing(true).setOnlyAlertOnce(true).setShowWhen(false).addAction(Notification.Action.Builder(null, "停止监测", stop).build()).build()
    }
    @SuppressLint("MissingPermission")
    fun update(state: MonitorState) {
        if (allowed()) manager.notify(ONGOING_ID, ongoing(state))
        if (state.snapshot.canControl(System.currentTimeMillis()) && state.snapshot.alarm?.mask == 0) manager.cancel(ALARM_ID)
    }
    fun allowed() = manager.areNotificationsEnabled() && (Build.VERSION.SDK_INT < 33 || context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED)
    @SuppressLint("MissingPermission")
    fun alarm(event: AlarmEvent) {
        if (!allowed()) return
        val title = if (event.alarm.level == 2) "二级环境报警" else "一级环境预警"
        val text = "${event.alarm.description} · ${TimeText.format(event.time, "HH:mm:ss")}"
        manager.notify(ALARM_ID, Notification.Builder(context, if (event.alarm.level == 2) CRITICAL else WARNING).setSmallIcon(R.drawable.ic_notification).setContentTitle(title).setContentText(text).setStyle(Notification.BigTextStyle().bigText(text)).setContentIntent(open()).setAutoCancel(true).setCategory(Notification.CATEGORY_ALARM).setWhen(event.time).build())
    }
}
