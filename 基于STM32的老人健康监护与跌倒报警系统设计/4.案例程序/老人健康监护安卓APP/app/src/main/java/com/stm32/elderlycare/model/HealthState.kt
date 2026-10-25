package com.stm32.elderlycare.model

data class AlertMessage(
    val title: String,
    val message: String
)

data class HealthState(
    val snapshot: DeviceSnapshot = DeviceSnapshot.empty(),
    val hrMax: Int = 120,
    val spo2Min: Int = 90,
    val loading: Boolean = true,
    val controlLoading: Boolean = false,
    val errorMessage: String = "",
    val alert: AlertMessage? = null
) {
    val hrAlarm: Boolean
        get() {
            snapshot.alarmFlags?.let { return (it and 0x02) != 0 }
            val hr = snapshot.heartRate ?: return false
            return hr > 0 && hr > hrMax
        }

    val spo2Alarm: Boolean
        get() {
            snapshot.alarmFlags?.let { return (it and 0x04) != 0 }
            val s = snapshot.spo2 ?: return false
            return s > 0 && s < spo2Min
        }

    val fall: Boolean
        get() = snapshot.alarmFlags?.let { (it and 0x01) != 0 } ?: snapshot.fallAlarm

    val hasPosition: Boolean
        get() = snapshot.latitude != null && snapshot.longitude != null

    val gpsValid: Boolean
        get() = snapshot.deviceOnline && hasPosition && (snapshot.gpsValid == true || (snapshot.gpsValid == null && hasPosition))

    val positionLabel: String
        get() = when {
            gpsValid -> "当前位置"
            hasPosition -> "上次位置"
            else -> "暂无有效坐标"
        }

    val mood: Mood
        get() = when {
            fall -> Mood.FALL
            hrAlarm || spo2Alarm -> Mood.VITAL
            !snapshot.deviceOnline -> Mood.OFFLINE
            else -> Mood.CALM
        }
}
