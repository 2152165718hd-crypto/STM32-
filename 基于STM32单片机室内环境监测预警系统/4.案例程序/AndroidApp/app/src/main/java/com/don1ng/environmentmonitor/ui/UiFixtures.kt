package com.don1ng.environmentmonitor.ui

import com.don1ng.environmentmonitor.data.MonitorState
import com.don1ng.environmentmonitor.domain.*
import java.math.BigDecimal
import kotlin.math.sin

/** Deterministic data for instrumented UI checks. Activity entry is enabled only in DEBUG. */
object UiFixtures {
    fun state(scenario: String, now: Long = System.currentTimeMillis()): MonitorState {
        if (scenario == "welcome") return MonitorState()
        val values = mutableMapOf<String, String>()
        Metric.entries.forEach { m -> values[m.lowId] = m.defaultLow; values[m.highId] = m.defaultHigh }
        values += mapOf("temperature" to "23.68", "humidity" to "46.25", "particle" to "18", "pressure" to "1012.73", "gas_index" to "18.42", "fan_state" to "false", "buzzer_state" to "false", "fan_forced" to "false", "muted" to "false", "rtc_valid" to "true", "storage_fault" to "false", "config_pending" to "false", "led_mask" to "0", "alarm_mask" to "0", "alarm_high_mask" to "0", "alarm_level" to "0", "fault_mask" to "0", "history_count" to "268", "sample_seconds" to "2", "record_seconds" to "60", "report_seconds" to "5", "display_mode" to "0", "fan_mode" to "0", "fan_manual_on" to "false", "buzzer_manual_on" to "false")
        if (scenario == "alarm") values += mapOf("temperature" to "7.56", "particle" to "162", "alarm_mask" to "5", "alarm_high_mask" to "4", "alarm_level" to "2", "fan_state" to "true", "fan_forced" to "true", "buzzer_state" to "true", "fan_mode" to "1", "led_mask" to "3")
        if (scenario == "fault") { values["fault_mask"] = "20"; values.remove("gas_index") }
        val age = when (scenario) { "offline" -> 7_200_000L; "stale" -> 120_000L; else -> 4_000L }
        val properties = if (scenario == "loading") emptyMap() else values.mapValues { (id, value) -> PropertyValue(id, value, now - age) }
        val snapshot = DeviceSnapshot(properties, if (scenario == "loading") null else scenario != "offline", if (scenario == "loading") 0 else now, if (scenario == "loading") 0 else now)
        val events = listOf(
            AlarmEvent("alarm_begin", now - 480_000, AlarmState(4, 4, 1), true),
            AlarmEvent("alarm_upgrade", now - 360_000, AlarmState(5, 4, 2), true),
            AlarmEvent("alarm_recover", now - 240_000, AlarmState(4, 4, 2), true),
            AlarmEvent("alarm_recover", now - 120_000, AlarmState(0, 0, 0), true)
        ).sortedByDescending { it.time }
        return MonitorState(ConnectionProfile(token = "UI_TEST_ONLY"), snapshot, events, loading = scenario == "loading", backgroundActive = false, lastSuccessfulQuery = now)
    }
    fun history(now: Long = System.currentTimeMillis()): HistoryState {
        val end = now; val start = now - 3_600_000L
        val points = (0..720).filter { it !in 340..355 }.map { index -> HistoryPoint(Metric.TEMPERATURE, start + index * 5_000L, BigDecimal.valueOf(23.3 + sin(index.toDouble() / 73) * .8 + sin(index.toDouble() / 13) * .12).setScale(2, java.math.RoundingMode.HALF_UP)) }
        return HistoryState(points = points, complete = true, start = start, end = end)
    }
}
