package com.stm32.elderlycare.data

import android.content.Context
import android.os.Build
import android.os.SystemClock
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.util.Log
import com.stm32.elderlycare.BuildConfig
import com.stm32.elderlycare.model.AlertMessage
import com.stm32.elderlycare.model.DeviceSnapshot
import com.stm32.elderlycare.model.HealthState
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlin.random.Random

class ElderlyCareRepository(
    private val api: OneNetApi = OneNetApi(),
    private val pollIntervalMs: Long = BuildConfig.ONENET_POLL_INTERVAL_MS
) {
    private val _state = MutableStateFlow(
        HealthState(
            hrMax = BuildConfig.DEFAULT_HR_MAX,
            spo2Min = BuildConfig.DEFAULT_SPO2_MIN
        )
    )
    val state: StateFlow<HealthState> = _state.asStateFlow()

    private val queryMutex = Mutex()
    private val retryBackoffMs = longArrayOf(1_000L, 2_000L, 4_000L, 8_000L, 15_000L)

    private var lastFallAlarm = false
    private var lastHrAlarm = false
    private var lastSpo2Alarm = false
    private var lastHandledAlarmSeq: Int? = null
    suspend fun pollWhileStarted(context: Context) {
        var failures = 0
        while (currentCoroutineContext().isActive) {
            val success = refresh(context)
            val nextDelay = if (success) {
                failures = 0
                pollIntervalMs
            } else {
                val value = retryBackoffMs[failures.coerceAtMost(retryBackoffMs.lastIndex)]
                failures += 1
                jitterDelay(value)
            }
            delay(nextDelay)
        }
    }

    suspend fun refresh(context: Context? = null): Boolean {
        return try {
            val snapshot = querySnapshot()
            applySnapshot(snapshot, context)
            true
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            _state.update { current ->
                current.copy(
                    loading = false,
                    errorMessage = e.message ?: "连接云端失败"
                )
            }
            false
        }
    }

    private suspend fun querySnapshot(): DeviceSnapshot = queryMutex.withLock {
        api.queryDeviceProperty()
    }

    private fun applySnapshot(snapshot: DeviceSnapshot, context: Context?) {
        _state.update { current ->
            val acceptedSnapshot = if (isSnapshotAcceptable(current.snapshot, snapshot)) {
                snapshot
            } else {
                current.snapshot
            }
            current.copy(
                snapshot = acceptedSnapshot,
                hrMax = acceptedSnapshot.hrMax?.coerceIn(80, 180) ?: current.hrMax,
                spo2Min = acceptedSnapshot.spo2Min?.coerceIn(80, 99) ?: current.spo2Min,
                loading = false,
                errorMessage = ""
            )
        }
        inspectAlerts(context)

        if (BuildConfig.LATENCY_TRACE) {
            val snap = _state.value.snapshot
            Log.i(
                "HealthLatency",
                "report=${snap.reportSeq} alarm=${snap.alarmSeq} age=${snap.dataAgeMs} received=${System.currentTimeMillis()}"
            )
        }
    }

    private fun isSnapshotAcceptable(current: DeviceSnapshot, incoming: DeviceSnapshot): Boolean {
        val currentSeq = current.reportSeq
        val incomingSeq = incoming.reportSeq
        if (currentSeq == null || incomingSeq == null) return true
        if (incomingSeq >= currentSeq) return true
        return incoming.updatedAtMs > current.updatedAtMs
    }

    private fun inspectAlerts(context: Context?) {
        val current = _state.value
        val alarmSeq = current.snapshot.alarmSeq
        val alarmFlags = current.snapshot.alarmFlags

        if (alarmSeq != null && alarmFlags != null) {
            val isNewAlarmState = lastHandledAlarmSeq == null || alarmSeq != lastHandledAlarmSeq
            lastHandledAlarmSeq = alarmSeq
            if (isNewAlarmState && alarmFlags != 0) {
                when {
                    current.fall -> raiseAlert(
                        title = "检测到跌倒",
                        message = "老人可能已经跌倒，终端已声光自锁。请查看定位，并到现场按下 SW4 消警。",
                        context = context
                    )
                    current.hrAlarm && current.spo2Alarm -> raiseAlert(
                        title = "生命体征异常",
                        message = "当前心率 ${current.snapshot.heartRate ?: 0} 次/分，血氧 ${current.snapshot.spo2 ?: 0}%，请立即确认老人状态。",
                        context = context
                    )
                    current.hrAlarm -> raiseAlert(
                        title = "心率异常",
                        message = "当前心率 ${current.snapshot.heartRate ?: 0} 次/分，已超过上限 ${current.hrMax}。",
                        context = context
                    )
                    current.spo2Alarm -> raiseAlert(
                        title = "血氧异常",
                        message = "当前血氧 ${current.snapshot.spo2 ?: 0}%，已低于下限 ${current.spo2Min}。",
                        context = context
                    )
                }
            }
            lastFallAlarm = current.fall
            lastHrAlarm = current.hrAlarm
            lastSpo2Alarm = current.spo2Alarm
            return
        }

        val fall = current.fall
        val hrAlarm = current.hrAlarm
        val spo2Alarm = current.spo2Alarm

        if (fall && !lastFallAlarm) {
            raiseAlert(
                title = "检测到跌倒",
                message = "老人可能已经跌倒，终端已声光自锁。请查看定位，并到现场按下 SW4 消警。",
                context = context
            )
        } else if (hrAlarm && !lastHrAlarm) {
            raiseAlert(
                title = "心率异常",
                message = "当前心率 ${current.snapshot.heartRate ?: 0} 次/分，已超过上限 ${current.hrMax}。",
                context = context
            )
        } else if (spo2Alarm && !lastSpo2Alarm) {
            raiseAlert(
                title = "血氧异常",
                message = "当前血氧 ${current.snapshot.spo2 ?: 0}%，已低于下限 ${current.spo2Min}。",
                context = context
            )
        }

        lastFallAlarm = fall
        lastHrAlarm = hrAlarm
        lastSpo2Alarm = spo2Alarm
    }

    private fun raiseAlert(title: String, message: String, context: Context?) {
        _state.update { it.copy(alert = AlertMessage(title, message)) }
        context?.let(::vibratePhone)
    }

    fun dismissAlert() {
        _state.update { it.copy(alert = null) }
    }

    suspend fun setHrMax(newLimit: Int) {
        val clamped = newLimit.coerceIn(80, 180)
        val old = _state.value.hrMax
        _state.update { it.copy(hrMax = clamped, controlLoading = true) }

        try {
            api.setDeviceProperty(mapOf("hr_max" to clamped))
            confirmProperty { it.hrMax == clamped }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            _state.update { it.copy(hrMax = old, errorMessage = e.message ?: "心率上限下发失败") }
            throw e
        } finally {
            _state.update { it.copy(controlLoading = false) }
        }
    }

    suspend fun setSpo2Min(newLimit: Int) {
        val clamped = newLimit.coerceIn(80, 99)
        val old = _state.value.spo2Min
        _state.update { it.copy(spo2Min = clamped, controlLoading = true) }

        try {
            api.setDeviceProperty(mapOf("spo2_min" to clamped))
            confirmProperty { it.spo2Min == clamped }
        } catch (e: CancellationException) {
            throw e
        } catch (e: Exception) {
            _state.update { it.copy(spo2Min = old, errorMessage = e.message ?: "血氧下限下发失败") }
            throw e
        } finally {
            _state.update { it.copy(controlLoading = false) }
        }
    }

    private suspend fun confirmProperty(matches: (DeviceSnapshot) -> Boolean) {
        val offsets = longArrayOf(0L, 300L, 800L, 1_500L)
        val startedAt = SystemClock.elapsedRealtime()
        var lastError: Exception? = null

        for (offsetMs in offsets) {
            val waitMs = offsetMs - (SystemClock.elapsedRealtime() - startedAt)
            if (waitMs > 0L) delay(waitMs)
            try {
                val snapshot = querySnapshot()
                applySnapshot(snapshot, null)
                if (matches(snapshot)) return
            } catch (e: CancellationException) {
                throw e
            } catch (e: Exception) {
                lastError = e
            }
        }

        throw lastError ?: IllegalStateException("设备未在限定时间内确认设置")
    }

    private fun jitterDelay(baseMs: Long): Long {
        val spread = (baseMs / 10L).coerceAtLeast(1L)
        return (baseMs - spread + Random.nextLong(spread * 2L + 1L)).coerceAtLeast(0L)
    }

    private fun vibratePhone(context: Context) {
        try {
            val vibrator = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                val manager = context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
                manager?.defaultVibrator
            } else {
                @Suppress("DEPRECATION")
                context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            }

            if (vibrator != null && vibrator.hasVibrator()) {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    val timings = longArrayOf(0, 500, 200, 500)
                    val amplitudes = intArrayOf(0, 255, 0, 255)
                    vibrator.vibrate(VibrationEffect.createWaveform(timings, amplitudes, -1))
                } else {
                    @Suppress("DEPRECATION")
                    vibrator.vibrate(800)
                }
            }
        } catch (_: Exception) {
        }
    }
}
