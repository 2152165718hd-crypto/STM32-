package com.don1ng.environmentmonitor

import com.don1ng.environmentmonitor.domain.*
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Test
import java.math.BigDecimal
import java.net.URLEncoder

class DomainTest {
    private val now = 1_791_500_000_000L
    private fun snapshot(fault: Int = 0, online: Boolean? = true, age: Long = 0): DeviceSnapshot {
        val props = mutableMapOf("temperature" to "23.45", "humidity" to "46.25", "particle" to "18", "pressure" to "1011.94", "gas_index" to "18.42", "alarm_mask" to "0", "alarm_high_mask" to "0", "alarm_level" to "0", "fault_mask" to fault.toString(), "sample_seconds" to "2", "record_seconds" to "60", "report_seconds" to "5", "config_pending" to "false", "storage_fault" to "false")
        Metric.entries.forEach { props[it.lowId] = it.defaultLow; props[it.highId] = it.defaultHigh }
        return DeviceSnapshot(props.mapValues { (id, value) -> PropertyValue(id, value, now - age) }, online, now, now)
    }
    private fun rejected(action: () -> Unit) { try { action(); fail("Expected validation rejection") } catch (_: IllegalArgumentException) {} }

    @Test fun modelMatchesDeliveredSchemaExactly() {
        val text = javaClass.classLoader!!.getResourceAsStream("thingmodel-environment.json")!!.bufferedReader().readText()
        val model = JSONObject(text)
        val props = model.getJSONArray("properties")
        assertEquals(35, ThingModel.properties.size)
        assertEquals(17, ThingModel.properties.values.count { it.writable })
        assertEquals(props.length(), ThingModel.properties.size)
        for (i in 0 until props.length()) {
            val p = props.getJSONObject(i); val id = p.getString("identifier")
            val spec = ThingModel.properties.getValue(id)
            assertEquals(id, p.getString("accessMode") == "rw", spec.writable)
            val type = p.getJSONObject("dataType").getString("type")
            assertEquals(id, when(type) { "float" -> ValueType.DECIMAL; "int32" -> ValueType.INTEGER; "bool" -> ValueType.BOOLEAN; else -> ValueType.ENUM }, spec.type)
            if (spec.type == ValueType.DECIMAL || spec.type == ValueType.INTEGER) {
                val limits = p.getJSONObject("dataType").getJSONObject("specs")
                assertEquals(id, 0, spec.min!!.compareTo(limits.getString("min").toBigDecimal()))
                assertEquals(id, 0, spec.max!!.compareTo(limits.getString("max").toBigDecimal()))
            }
        }
        assertEquals(3, model.getJSONArray("events").length())
        assertEquals("set_mute", model.getJSONArray("services").getJSONObject(0).getString("identifier"))
    }
    @Test fun cloudStringAndNativeValuesDecodeWithUnitsPreserved() {
        val rows = JSONArray("""[{"identifier":"temperature","value":"23.45","time":$now},{"identifier":"pressure","value":1011.94,"time":$now},{"identifier":"fan_state","value":"true","time":$now},{"identifier":"muted","value":false,"time":$now},{"identifier":"particle","value":"18","time":$now}]""")
        val data = Protocol.properties(rows)
        assertEquals(BigDecimal("1011.94"), data.getValue("pressure").number)
        assertEquals(true, data["fan_state"]?.boolean)
        assertEquals(false, data["muted"]?.boolean)
        assertEquals(18, data["particle"]?.integer)
        assertEquals("%", Metric.GAS.unit)
        assertEquals("μg/m³", Metric.PARTICLE.unit)
    }
    @Test fun malformedUnknownOutOfRangeAndMissingFieldsAreNotInvented() {
        val rows = JSONArray("""[{"identifier":"temperature","value":"NaN","time":$now},{"identifier":"particle","value":"1.5","time":$now},{"identifier":"fan_state","value":"1","time":$now},{"identifier":"humidity","value":"101","time":$now},{"identifier":"other","value":"1","time":$now}]""")
        assertTrue(Protocol.properties(rows).isEmpty())
        assertNull(DeviceSnapshot().alarm)
        assertFalse(DeviceSnapshot().canControl(now))
    }
    @Test fun faultMasksCoverAllFiveSensorsIncludingMissingReadings() {
        Metric.entries.forEach { metric ->
            val s = snapshot(metric.bit)
            assertEquals(ReadingQuality.FAULT, s.reading(metric, now).quality)
            val staggered = s.copy(properties = s.properties + ("fault_mask" to PropertyValue("fault_mask", metric.bit.toString(), now - 1_000)))
            assertEquals(ReadingQuality.FAULT, staggered.reading(metric, now).quality)
            assertEquals(ReadingQuality.FAULT, s.copy(properties = s.properties - metric.id).reading(metric, now).quality)
            assertEquals(ReadingQuality.FAULT, snapshot(metric.bit, online = false, age = 80_000).reading(metric, now).quality)
            Metric.entries.filter { it != metric }.forEach { assertEquals(ReadingQuality.LIVE, s.reading(it, now).quality) }
        }
    }
    @Test fun staleOfflineUnknownAndFutureTimesAreDistinct() {
        assertEquals(ReadingQuality.LIVE, snapshot().reading(Metric.TEMPERATURE, now).quality)
        assertEquals(ReadingQuality.STALE, snapshot(age = 15_001).reading(Metric.TEMPERATURE, now).quality)
        assertEquals(ReadingQuality.OFFLINE, snapshot(online = false, age = 80_000).reading(Metric.TEMPERATURE, now).quality)
        val noFaults = snapshot().copy(properties = snapshot().properties - "fault_mask")
        assertEquals(ReadingQuality.UNKNOWN, noFaults.reading(Metric.TEMPERATURE, now).quality)
        assertFalse(PropertyValue("temperature", "23", now + 60_001).fresh(now, 15_000))
        val slow = snapshot().copy(properties = snapshot().properties + ("report_seconds" to PropertyValue("report_seconds", "60", now)))
        assertEquals(180_000L, slow.freshnessMs)
        assertFalse(snapshot().copy(onlineCheckedAt = now - 45_001).canControl(now))
    }
    @Test fun thresholdsPeriodsBooleansAndEnumsEnforceBoardRules() {
        val config = DeviceConfig.from(snapshot())
        val valid = ConfigValidator.validate(mapOf("temperature_low" to "-15.25", "temperature_high" to "35", "fan_manual_on" to "true", "fan_mode" to "1"), config)
        val json = ConfigValidator.toJson(valid)
        assertTrue(json.get("temperature_low") is Number)
        assertEquals(true, json.getBoolean("fan_manual_on"))
        rejected { ConfigValidator.validate(mapOf("temperature_low" to "35", "temperature_high" to "35"), config) }
        rejected { ConfigValidator.validate(mapOf("temperature_low" to "-40.01"), config) }
        rejected { ConfigValidator.validate(mapOf("humidity_high" to "100.01"), config) }
        rejected { ConfigValidator.validate(mapOf("gas_index_high" to "60.001"), config) }
        rejected { ConfigValidator.validate(mapOf("particle_high" to "75.5"), config) }
        rejected { ConfigValidator.validate(mapOf("sample_seconds" to "2.5"), config) }
        rejected { ConfigValidator.validate(mapOf("sample_seconds" to "61"), config) }
        rejected { ConfigValidator.validate(mapOf("record_seconds" to "9"), config) }
        rejected { ConfigValidator.validate(mapOf("report_seconds" to "3601"), config) }
        rejected { ConfigValidator.validate(mapOf("sample_seconds" to "60", "record_seconds" to "10"), config) }
        rejected { ConfigValidator.validate(mapOf("fan_mode" to "2"), config) }
        rejected { ConfigValidator.validate(mapOf("fan_manual_on" to "1"), config) }
        rejected { ConfigValidator.validate(mapOf("fan_state" to "true"), config) }
        rejected { ConfigValidator.validate(mapOf("temperature_high" to "NaN"), config) }
        rejected { ConfigValidator.validate(emptyMap(), config) }
        rejected { ConfigValidator.validate(mapOf("temperature_low" to "12"), DeviceConfig(emptyMap())) }
        ConfigValidator.validate(mapOf("sample_seconds" to "60", "record_seconds" to "3600", "report_seconds" to "2"), config)
    }
    @Test fun configurationRequiresNewReadbackAndPersistenceStatus() {
        val before = snapshot()
        val params = mapOf("report_seconds" to WireValue.NumberValue(BigDecimal("6")))
        assertEquals(Confirmation.WAITING, confirmConfiguration(before, before, params, now))
        val properties = before.properties.toMutableMap().apply { put("report_seconds", PropertyValue("report_seconds", "6", now + 1)); put("config_pending", PropertyValue("config_pending", "true", now + 1)); put("storage_fault", PropertyValue("storage_fault", "false", now + 1)) }
        assertEquals(Confirmation.WAITING, confirmConfiguration(before, before.copy(properties = properties), params, now + 1))
        properties["config_pending"] = PropertyValue("config_pending", "false", now + 1)
        assertEquals(Confirmation.SAVED, confirmConfiguration(before, before.copy(properties = properties), params, now + 1))
        properties["storage_fault"] = PropertyValue("storage_fault", "true", now + 1)
        assertEquals(Confirmation.STORAGE_FAULT, confirmConfiguration(before, before.copy(properties = properties), params, now + 1))
        assertEquals(Confirmation.WAITING, confirmConfiguration(before, before.copy(properties = properties - "storage_fault"), params, now + 1))
    }
    @Test fun eventPayloadsDecodeIndependentlyOfJsonKeyOrder() {
        val first = JSONObject().put("identifier", "alarm_upgrade").put("time", now).put("value", """{"alarm_mask":5,"high_mask":4,"level":2,"fault_mask":0,"time_valid":false}""")
        val second = JSONObject().put("identifier", "alarm_upgrade").put("time", now).put("value", """{"time_valid":false,"level":2,"high_mask":4,"alarm_mask":5,"fault_mask":0}""")
        val events = Protocol.events(JSONArray().put(first).put(second))
        assertEquals(1, events.size)
        assertEquals("温度偏低、颗粒物偏高", events[0].alarm.description)
        assertEquals(64, events[0].fingerprint.length)
        assertFalse(events[0].timeValid)
        assertEquals("部分恢复", AlarmEvent("alarm_recover", now, AlarmState(4, 4, 2), true).title)
        assertEquals("全部恢复", AlarmEvent("alarm_recover", now, AlarmState(0, 0, 0), true).title)
    }
    @Test fun eventAndSnapshotRemindersDoNotDuplicateAndOldEventsStayQuiet() {
        val policy = AlarmPolicy()
        val active = AlarmState(4, 4, 1)
        assertTrue(policy.snapshot(active, true, now))
        assertFalse(policy.snapshot(active, true, now + 5_000))
        assertFalse(policy.event(AlarmEvent("alarm_begin", now, active, true), now + 1_000))
        val upgrade = AlarmState(5, 4, 2)
        assertTrue(policy.event(AlarmEvent("alarm_upgrade", now + 2_000, upgrade, true), now + 2_000))
        assertFalse(policy.snapshot(upgrade, true, now + 3_000))
        assertFalse(policy.event(AlarmEvent("alarm_begin", now - 100_000, active, true), now))
        assertFalse(policy.event(AlarmEvent("alarm_recover", now + 4_000, AlarmState(0,0,0), true), now + 4_000))
        assertTrue(policy.event(AlarmEvent("alarm_begin", now + 5_000, active, true), now + 5_000))
        val restarted = AlarmPolicy(active, true, active.signature, now + 5_000)
        assertFalse(restarted.snapshot(active, true, now + 6_000))
        restarted.snapshot(null, false, now + 30_000)
        assertTrue(restarted.snapshot(active, true, now + 50_000))
        assertTrue(AlarmState(4,0,1).needsReminder(active))
    }
    @Test fun extremaSamplingPreservesPeaksEndpointsAndNeverFillsMissingValues() {
        val points = (0..999).map { HistoryPoint(Metric.TEMPERATURE, now + it * 1000, BigDecimal(if (it == 377) "80" else if (it == 650) "-39" else "20")) }
        val sampled = downsampleExtrema(points, 120)
        assertTrue(sampled.size <= 120)
        assertEquals(points.first(), sampled.first()); assertEquals(points.last(), sampled.last())
        assertTrue(sampled.any { it.value == BigDecimal("80") }); assertTrue(sampled.any { it.value == BigDecimal("-39") })
        val rows = JSONArray("""[{"time":$now,"value":"24.25"},{"time":${now+10000},"value":null},{"time":${now+20000},"value":"NaN"}]""")
        assertEquals(1, Protocol.history(Metric.TEMPERATURE, rows).size)
    }
    @Test fun olderRecoveryCannotClearReminderForCurrentAlarm() {
        val policy = AlarmPolicy()
        val alarm = AlarmState(4, 4, 1)
        assertTrue(policy.snapshot(alarm, true, now))
        assertFalse(policy.event(AlarmEvent("alarm_recover", now - 10_000, AlarmState(0,0,0), true), now))
        assertFalse(policy.event(AlarmEvent("alarm_begin", now - 1_000, alarm, true), now + 1_000))
        assertEquals(alarm.signature, policy.lastSignature)
    }
    @Test fun startupBackfillCannotReplayEarlierStagesOfCurrentAlarm() {
        val policy = AlarmPolicy()
        assertTrue(policy.snapshot(AlarmState(5, 4, 2), true, now))
        assertFalse(policy.event(AlarmEvent("alarm_begin", now - 20_000, AlarmState(4,4,1), true), now))
        assertFalse(policy.event(AlarmEvent("alarm_upgrade", now - 10_000, AlarmState(5,4,2), true), now))
    }
    @Test fun tokenValidationAndBeijingTimeAreExplicit() {
        val res = URLEncoder.encode("products/$DEFAULT_PRODUCT/devices/$DEFAULT_DEVICE", "UTF-8")
        val token = "version=2018-10-31&res=$res&et=${now/1000+60}&method=md5&sign=test"
        ConnectionValidator.validate(ConnectionProfile(token = token), now)
        rejected { ConnectionValidator.validate(ConnectionProfile(token = token.replace("test", "")), now) }
        rejected { ConnectionValidator.validate(ConnectionProfile(deviceName = "other", token = token), now) }
        rejected { ConnectionValidator.validate(ConnectionProfile(token = token), now + 61_000) }
        assertEquals("1970-01-01 08:00:01", TimeText.format(1000, "yyyy-MM-dd HH:mm:ss"))
        assertEquals(ConnectionProfile(token = token), ConnectionProfile.fromJson(ConnectionProfile(token = token).toJson()))
    }
}
