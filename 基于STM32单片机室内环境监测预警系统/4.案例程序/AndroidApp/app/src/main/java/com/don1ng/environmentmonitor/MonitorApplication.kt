package com.don1ng.environmentmonitor

import android.app.Application
import com.don1ng.environmentmonitor.data.MonitorRepository

class MonitorApplication : Application() {
    val repository: MonitorRepository by lazy { MonitorRepository(this) }
    override fun onCreate() { super.onCreate(); repository }
}
