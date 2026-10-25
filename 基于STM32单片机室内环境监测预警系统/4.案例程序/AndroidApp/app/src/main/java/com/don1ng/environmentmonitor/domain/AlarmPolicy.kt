package com.don1ng.environmentmonitor.domain

/** Stateful notification policy. The repository persists it across service/process restarts. */
class AlarmPolicy(
    var previous: AlarmState? = null,
    var wasFresh: Boolean = false,
    var lastSignature: String? = null,
    var lastReminderAt: Long = 0
) {
    fun snapshot(alarm: AlarmState?, fresh: Boolean, now: Long): Boolean {
        if (!fresh || alarm == null) { wasFresh = false; return false }
        val changed = alarm.needsReminder(previous) || (!wasFresh && alarm.mask != 0)
        previous = alarm
        wasFresh = true
        if (alarm.mask == 0) lastSignature = null
        if (!changed || recent(alarm, now)) return false
        remember(alarm, now)
        return true
    }
    fun event(event: AlarmEvent, now: Long): Boolean {
        if (event.identifier == "alarm_recover") {
            if (event.alarm.mask == 0 && event.time >= lastReminderAt && now - event.time in 0..30_000L) lastSignature = null
            return false
        }
        if (event.time < lastReminderAt || now - event.time !in -5_000L..30_000L || event.alarm.mask == 0 || recent(event.alarm, now)) return false
        remember(event.alarm, now)
        return true
    }
    private fun recent(alarm: AlarmState, now: Long) = lastSignature == alarm.signature && now - lastReminderAt in 0..15_000L
    private fun remember(alarm: AlarmState, now: Long) { lastSignature = alarm.signature; lastReminderAt = now }
}
