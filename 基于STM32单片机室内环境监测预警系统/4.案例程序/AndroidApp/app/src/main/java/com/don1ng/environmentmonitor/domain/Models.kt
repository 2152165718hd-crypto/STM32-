package com.don1ng.environmentmonitor.domain

import com.don1ng.environmentmonitor.BuildConfig
import org.json.JSONArray
import org.json.JSONObject
import java.math.BigDecimal
import java.security.MessageDigest
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import java.util.Locale

const val DEFAULT_PRODUCT = BuildConfig.DEFAULT_PRODUCT
const val DEFAULT_DEVICE = BuildConfig.DEFAULT_DEVICE
const val API_BASE = "https://iot-api.heclouds.com/"

data class ConnectionProfile(val productId: String = DEFAULT_PRODUCT, val deviceName: String = DEFAULT_DEVICE, val token: String = "") {
    val identity: String get() = "$productId/$deviceName"
    fun toJson(): String = JSONObject().put("version", 1).put("product_id", productId).put("device_name", deviceName).put("authorization", token).toString()
    companion object {
        fun fromJson(text: String): ConnectionProfile {
            val obj = JSONObject(text)
            require(obj.optInt("version", 1) == 1) { "连接配置版本不支持" }
            return ConnectionProfile(obj.getString("product_id"), obj.getString("device_name"), obj.getString("authorization"))
        }
    }
}

enum class ValueType { DECIMAL, INTEGER, BOOLEAN, ENUM }
data class PropertySpec(val id: String, val title: String, val type: ValueType, val writable: Boolean, val min: BigDecimal? = null, val max: BigDecimal? = null)

enum class Metric(val id: String, val title: String, val unit: String, val minimum: String, val maximum: String, val defaultLow: String, val defaultHigh: String, val decimals: Int) {
    TEMPERATURE("temperature", "温度", "℃", "-40", "85", "10", "35", 2),
    HUMIDITY("humidity", "相对湿度", "%RH", "0", "100", "20", "80", 2),
    PARTICLE("particle", "颗粒物", "μg/m³", "0", "16383", "0", "75", 0),
    PRESSURE("pressure", "气压", "hPa", "300", "1100", "900", "1100", 2),
    GAS("gas_index", "气体相对值", "%", "0", "100", "0", "60", 2);
    val bit: Int get() = 1 shl ordinal
    val lowId: String get() = "${id}_low"
    val highId: String get() = "${id}_high"
    fun format(value: BigDecimal): String = value.setScale(decimals, java.math.RoundingMode.HALF_UP).toPlainString()
}

object ThingModel {
    val properties: Map<String, PropertySpec> = buildMap {
        fun number(id: String, name: String, lo: String, hi: String, type: ValueType, writable: Boolean = false) {
            put(id, PropertySpec(id, name, type, writable, BigDecimal(lo), BigDecimal(hi)))
        }
        Metric.entries.forEach { m ->
            val type = if (m.decimals == 0) ValueType.INTEGER else ValueType.DECIMAL
            number(m.id, m.title, m.minimum, m.maximum, type)
            number(m.lowId, "${m.title}下限", m.minimum, m.maximum, type, true)
            number(m.highId, "${m.title}上限", m.minimum, m.maximum, type, true)
        }
        mapOf("fan_state" to "风扇实际状态", "buzzer_state" to "蜂鸣实际状态", "fan_forced" to "报警强制排风", "muted" to "报警消音", "rtc_valid" to "RTC 时间有效", "storage_fault" to "存储故障", "config_pending" to "配置待保存").forEach { (id, name) -> put(id, PropertySpec(id, name, ValueType.BOOLEAN, false)) }
        number("led_mask", "LED 位图", "0", "15", ValueType.INTEGER)
        listOf("alarm_mask", "alarm_high_mask", "fault_mask").forEach { number(it, it, "0", "31", ValueType.INTEGER) }
        number("alarm_level", "报警等级", "0", "2", ValueType.INTEGER)
        number("history_count", "板内历史条数", "0", "992", ValueType.INTEGER)
        number("sample_seconds", "采集周期", "2", "60", ValueType.INTEGER, true)
        number("record_seconds", "记录周期", "10", "3600", ValueType.INTEGER, true)
        number("report_seconds", "上报周期", "2", "3600", ValueType.INTEGER, true)
        number("display_mode", "OLED 显示模式", "0", "1", ValueType.ENUM, true)
        number("fan_mode", "风扇模式", "0", "1", ValueType.ENUM, true)
        listOf("fan_manual_on" to "手动风扇开关", "buzzer_manual_on" to "手动蜂鸣开关").forEach { (id, name) -> put(id, PropertySpec(id, name, ValueType.BOOLEAN, true)) }
    }
    val events = setOf("alarm_begin", "alarm_upgrade", "alarm_recover")
}

data class PropertyValue(val id: String, val raw: String, val time: Long) {
    val number: BigDecimal? get() = raw.toBigDecimalOrNull()
    val boolean: Boolean? get() = when (raw) { "true" -> true; "false" -> false; else -> null }
    val integer: Int? get() = runCatching { number?.intValueExact() }.getOrNull()
    fun fresh(now: Long, age: Long): Boolean = time > 0 && now - time in -60_000L..age
}

enum class ReadingQuality(val label: String) { LIVE("实时"), FAULT("传感器故障"), STALE("数据过期"), OFFLINE("离线记录"), MISSING("等待数据"), UNKNOWN("有效性未知") }
data class MetricReading(val metric: Metric, val value: BigDecimal?, val time: Long, val quality: ReadingQuality)
data class DeviceSnapshot(val properties: Map<String, PropertyValue> = emptyMap(), val online: Boolean? = null, val onlineCheckedAt: Long = 0, val fetchedAt: Long = 0) {
    fun int(id: String): Int? = properties[id]?.integer
    fun bool(id: String): Boolean? = properties[id]?.boolean
    val reportSeconds: Int get() = int("report_seconds")?.coerceIn(2, 3600) ?: 5
    val freshnessMs: Long get() = maxOf(reportSeconds * 3_000L, 15_000L)
    fun onlineFresh(now: Long) = onlineCheckedAt > 0 && now - onlineCheckedAt in 0..45_000L
    fun statusFresh(now: Long) = listOf("alarm_mask", "alarm_high_mask", "alarm_level", "fault_mask").all { properties[it]?.fresh(now, freshnessMs) == true }
    fun canControl(now: Long) = online == true && onlineFresh(now) && statusFresh(now)
    fun reading(metric: Metric, now: Long): MetricReading {
        val p = properties[metric.id]
        val fault = properties["fault_mask"]
        val quality = when {
            fault?.integer?.let { it and metric.bit != 0 } == true && fault.time > 0 && (fault.fresh(now, freshnessMs) || (p?.time ?: 0) <= fault.time) -> ReadingQuality.FAULT
            p?.number == null -> ReadingQuality.MISSING
            online == false && onlineFresh(now) -> ReadingQuality.OFFLINE
            !statusFresh(now) -> if (properties["fault_mask"] == null) ReadingQuality.UNKNOWN else ReadingQuality.STALE
            !p.fresh(now, freshnessMs) || !onlineFresh(now) -> ReadingQuality.STALE
            online != true -> ReadingQuality.UNKNOWN
            else -> ReadingQuality.LIVE
        }
        return MetricReading(metric, p?.number, p?.time ?: 0, quality)
    }
    val alarm: AlarmState? get() {
        val mask = int("alarm_mask") ?: return null
        return AlarmState(mask, int("alarm_high_mask") ?: return null, int("alarm_level") ?: return null, int("fault_mask") ?: return null)
    }
    val newestReadingTime: Long get() = Metric.entries.mapNotNull { properties[it.id]?.time }.maxOrNull() ?: 0
}

data class AlarmState(val mask: Int, val highMask: Int, val level: Int, val faultMask: Int = 0) {
    val signature: String get() = "$mask:${highMask and mask}:$level"
    val description: String get() = Metric.entries.filter { mask and it.bit != 0 }.joinToString("、") { "${it.title}${if (highMask and it.bit != 0) "偏高" else "偏低"}" }.ifEmpty { "全部指标已恢复" }
    fun needsReminder(previous: AlarmState?): Boolean = mask != 0 && (previous == null || previous.mask == 0 || mask and previous.mask.inv() != 0 || ((highMask xor previous.highMask) and mask and previous.mask) != 0 || level > previous.level)
}

data class AlarmEvent(val identifier: String, val time: Long, val alarm: AlarmState, val timeValid: Boolean, val source: String = "cloud") {
    val title: String get() = when (identifier) { "alarm_begin" -> "报警发生"; "alarm_upgrade" -> "新增异常或升级"; else -> if (alarm.mask == 0) "全部恢复" else "部分恢复" }
    val fingerprint: String get() = MessageDigest.getInstance("SHA-256").digest("$identifier|$time|${alarm.signature}|${alarm.faultMask}|$timeValid|$source".toByteArray()).joinToString("") { "%02x".format(it) }
}

data class HistoryPoint(val metric: Metric, val time: Long, val value: BigDecimal)
data class HistoryState(val metric: Metric = Metric.TEMPERATURE, val hours: Int = 1, val points: List<HistoryPoint> = emptyList(), val loading: Boolean = false, val complete: Boolean = false, val error: String? = null, val start: Long = 0, val end: Long = 0)

object TimeText {
    private val zone = ZoneId.of("Asia/Shanghai")
    fun format(time: Long, pattern: String = "MM-dd HH:mm:ss"): String = if (time <= 0) "尚无记录" else DateTimeFormatter.ofPattern(pattern, Locale.CHINA).withZone(zone).format(Instant.ofEpochMilli(time))
}

object Protocol {
    fun properties(array: JSONArray): Map<String, PropertyValue> = buildMap {
        for (i in 0 until array.length()) {
            val obj = array.optJSONObject(i) ?: continue
            val id = obj.optString("identifier")
            val spec = ThingModel.properties[id] ?: continue
            if (obj.isNull("value")) continue
            val raw = obj.opt("value").toString()
            val value = PropertyValue(id, raw, obj.optLong("time", 0))
            val valid = when (spec.type) { ValueType.BOOLEAN -> value.boolean != null; ValueType.DECIMAL -> value.number != null; else -> value.integer != null }
            if (valid && (value.number == null || (value.number!! >= spec.min!! && value.number!! <= spec.max!!))) put(id, value)
        }
    }
    fun events(array: JSONArray): List<AlarmEvent> = buildList {
        for (i in 0 until array.length()) {
            val row = array.optJSONObject(i) ?: continue
            val id = row.optString("identifier")
            if (id !in ThingModel.events) continue
            runCatching {
                val value = row.get("value").let { if (it is JSONObject) it else JSONObject(it?.toString() ?: "{}") }
                val mask = value.getInt("alarm_mask")
                val high = value.getInt("high_mask")
                val level = value.getInt("level")
                val faults = value.getInt("fault_mask")
                require(mask in 0..31 && high in 0..31 && level in 0..2 && faults in 0..31)
                val time = row.getLong("time")
                require(time > 0)
                add(AlarmEvent(id, time, AlarmState(mask, high, level, faults), value.getBoolean("time_valid")))
            }
        }
    }.distinctBy { it.fingerprint }.sortedBy { it.time }
    fun history(metric: Metric, array: JSONArray): List<HistoryPoint> = buildList {
        for (i in 0 until array.length()) {
            val row = array.optJSONObject(i) ?: continue
            val time = row.optLong("time", 0)
            val number = row.opt("value")?.toString()?.toBigDecimalOrNull() ?: continue
            if (time > 0 && number >= BigDecimal(metric.minimum) && number <= BigDecimal(metric.maximum)) add(HistoryPoint(metric, time, number))
        }
    }.distinctBy { it.time }.sortedBy { it.time }
}

fun downsampleExtrema(points: List<HistoryPoint>, maximum: Int = 240): List<HistoryPoint> {
    require(maximum >= 4)
    if (points.size <= maximum) return points
    val bucketSize = kotlin.math.ceil((points.size - 2).toDouble() / ((maximum - 2) / 2)).toInt()
    return (listOf(points.first()) + points.subList(1, points.lastIndex).chunked(bucketSize).flatMap { bucket -> listOf(bucket.minBy { it.value }, bucket.maxBy { it.value }).distinctBy { it.time }.sortedBy { it.time } } + points.last()).distinctBy { it.time }.sortedBy { it.time }
}
