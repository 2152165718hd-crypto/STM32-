package com.don1ng.environmentmonitor.data

import android.content.Context
import com.don1ng.environmentmonitor.domain.ConnectionProfile

object BundledConnection {
    fun read(context: Context): ConnectionProfile = context.assets.open("onenet-connection.json").bufferedReader(Charsets.UTF_8).use {
        ConnectionProfile.fromJson(it.readText())
    }
}
