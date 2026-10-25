package com.stm32.elderlycare.model

data class DeviceSnapshot(
    val heartRate: Int? = null,
    val spo2: Int? = null,
    val stepCount: Int? = null,
    val fallAlarm: Boolean = false,
    val gpsValid: Boolean? = null,
    val hrMax: Int? = null,
    val spo2Min: Int? = null,
    val reportSeq: Int? = null,
    val alarmSeq: Int? = null,
    val alarmFlags: Int? = null,
    val dataAgeMs: Long = 0L,
    val longitude: Double? = null,
    val latitude: Double? = null,
    val longitudeText: String = "--",
    val latitudeText: String = "--",
    val updatedAtRaw: String = "",
    val updatedAtMs: Long = 0L,
    val updatedAtText: String = "--",
    val deviceOnline: Boolean = false,
    val rawProperties: Map<String, Any?> = emptyMap()
) {
    companion object {
        fun empty(): DeviceSnapshot = DeviceSnapshot()
    }
}
