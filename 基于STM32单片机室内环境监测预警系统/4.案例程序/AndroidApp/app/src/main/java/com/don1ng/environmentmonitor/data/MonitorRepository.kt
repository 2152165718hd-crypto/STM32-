package com.don1ng.environmentmonitor.data

import android.content.Context
import com.don1ng.environmentmonitor.domain.*
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import org.json.JSONObject
import java.util.concurrent.atomic.AtomicInteger

data class MonitorState(
    val profile: ConnectionProfile? = null,
    val snapshot: DeviceSnapshot = DeviceSnapshot(),
    val events: List<AlarmEvent> = emptyList(),
    val loading: Boolean = false,
    val error: String? = null,
    val authenticationRequired: Boolean = false,
    val backgroundActive: Boolean = false,
    val phoneAlerts: Boolean = true,
    val commandBusy: Boolean = false,
    val commandMessage: String? = null,
    val lastSuccessfulQuery: Long = 0
)

class MonitorRepository(context: Context, private val client: OneNetClient = OneNetClient()) {
    private val appContext = context.applicationContext
    val credentials = CredentialStore(appContext)
    private val store = LocalStore(appContext)
    private val prefs = appContext.getSharedPreferences("monitor_preferences", Context.MODE_PRIVATE)
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val refreshMutex = Mutex()
    private val commandMutex = Mutex()
    private val mutable = MutableStateFlow(MonitorState(phoneAlerts = prefs.getBoolean("phone_alerts", true)))
    val state: StateFlow<MonitorState> = mutable.asStateFlow()
    private val historyMutable = MutableStateFlow(HistoryState())
    val history: StateFlow<HistoryState> = historyMutable.asStateFlow()
    private var pollingJob: Job? = null
    private var historyJob: Job? = null
    @Volatile private var uiVisible = false
    private val historyGeneration = AtomicInteger()
    private var eventsDue = 0L
    private var eventCursor = 0L
    private var policy = AlarmPolicy()
    private data class PendingConfiguration(val profile: ConnectionProfile, val before: DeviceSnapshot, val params: Map<String, WireValue>)
    @Volatile private var pendingConfiguration: PendingConfiguration? = null
    private var initialized = CompletableDeferred<Unit>()
    var onReminder: ((AlarmEvent) -> Unit)? = null
    var remindersAllowed: () -> Boolean = { false }

    init {
        scope.launch {
            val profile = credentials.loadWithBundledProfile(BundledConnection.read(appContext))
            if (profile != null) {
                loadPolicy(profile)
                mutable.update { it.copy(profile = profile, snapshot = store.snapshot(profile.identity) ?: DeviceSnapshot(), events = store.events(profile.identity)) }
            }
            initialized.complete(Unit)
            if (uiVisible) ensurePolling()
        }
    }
    private fun loadPolicy(profile: ConnectionProfile) {
        policy = runCatching {
            val obj = JSONObject(prefs.getString("policy_${profile.identity}", "{}")!!)
            val previous = if (obj.has("mask")) AlarmState(obj.getInt("mask"), obj.getInt("high"), obj.getInt("level")) else null
            AlarmPolicy(previous, obj.optBoolean("fresh", false), obj.optString("signature").ifBlank { null }, obj.optLong("reminder", 0))
        }.getOrDefault(AlarmPolicy())
        eventCursor = prefs.getLong("cursor_${profile.identity}", 0)
    }
    private fun savePolicy(profile: ConnectionProfile) {
        val obj = JSONObject().put("fresh", policy.wasFresh).put("signature", policy.lastSignature ?: "").put("reminder", policy.lastReminderAt)
        policy.previous?.let { obj.put("mask", it.mask).put("high", it.highMask).put("level", it.level) }
        prefs.edit().putString("policy_${profile.identity}", obj.toString()).putLong("cursor_${profile.identity}", eventCursor).commit()
    }
    fun attachUi() { uiVisible = true; scope.launch { initialized.await(); ensurePolling() } }
    fun detachUi() { uiVisible = false; if (!state.value.backgroundActive) pollingJob?.cancel() }
    fun setBackground(active: Boolean) {
        mutable.update { it.copy(backgroundActive = active) }
        prefs.edit().putBoolean("background_desired", active).apply()
        if (active || uiVisible) scope.launch { initialized.await(); ensurePolling() } else pollingJob?.cancel()
    }
    fun setPhoneAlerts(enabled: Boolean) {
        prefs.edit().putBoolean("phone_alerts", enabled).apply()
        if (enabled) policy.wasFresh = false
        mutable.update { it.copy(phoneAlerts = enabled) }
    }
    suspend fun testProfile(profile: ConnectionProfile): String {
        ConnectionValidator.validate(profile)
        val properties = client.properties(profile)
        val online = client.online(profile)
        return "连接成功 · ${properties.size}/35 项属性 · ${if (online) "设备在线" else "设备离线"}"
    }
    suspend fun saveProfile(profile: ConnectionProfile) {
        ConnectionValidator.validate(profile)
        require(!state.value.commandBusy) { "设备操作进行中，请稍后修改连接" }
        pollingJob?.cancelAndJoin()
        historyJob?.cancelAndJoin()
        credentials.save(profile)
        pendingConfiguration = null
        loadPolicy(profile)
        eventsDue = 0
        mutable.value = MonitorState(profile, store.snapshot(profile.identity) ?: DeviceSnapshot(), store.events(profile.identity), phoneAlerts = state.value.phoneAlerts, backgroundActive = state.value.backgroundActive)
        historyMutable.value = HistoryState()
        ensurePolling()
    }
    suspend fun clearProfile() {
        pollingJob?.cancelAndJoin(); historyJob?.cancelAndJoin()
        credentials.clear()
        pendingConfiguration = null
        mutable.value = MonitorState(phoneAlerts = state.value.phoneAlerts)
        historyMutable.value = HistoryState()
    }
    @Synchronized private fun ensurePolling() {
        if (pollingJob?.isActive == true || state.value.profile == null || state.value.authenticationRequired || (!uiVisible && !state.value.backgroundActive)) return
        pollingJob = scope.launch {
            var retryMs = 5_000L
            while (isActive && !state.value.authenticationRequired) {
                try {
                    refresh()
                    fetchEventsIfDue()
                    retryMs = 5_000
                } catch (cancelled: CancellationException) { throw cancelled }
                catch (error: Exception) {
                    val auth = (error as? ApiFailure)?.authentication == true || error is IllegalArgumentException
                    mutable.update { it.copy(loading = false, error = error.message ?: "查询失败，请稍后重试", authenticationRequired = auth) }
                    policy.snapshot(null, false, System.currentTimeMillis())
                    state.value.profile?.let { savePolicy(it) }
                    if (auth) break
                    retryMs = (retryMs * 2).coerceAtMost(60_000)
                }
                delay(retryMs)
            }
        }
    }
    suspend fun refresh(forceOnline: Boolean = false) = refreshMutex.withLock {
        initialized.await()
        val profile = state.value.profile ?: return@withLock
        if (state.value.authenticationRequired) throw ApiFailure("连接凭据失效，请更新连接配置", authentication = true)
        ConnectionValidator.validate(profile)
        mutable.update { it.copy(loading = true) }
        try {
            val old = state.value.snapshot
            val values = client.properties(profile)
            val now = System.currentTimeMillis()
            val queryOnline = forceOnline || now - old.onlineCheckedAt >= 30_000
            val online = if (queryOnline) client.online(profile) else old.online
            if (state.value.profile != profile) return@withLock
            val snapshot = DeviceSnapshot(values, online, if (queryOnline) now else old.onlineCheckedAt, now)
            store.saveSnapshot(profile.identity, snapshot)
            mutable.update { it.copy(snapshot = snapshot, loading = false, error = null, authenticationRequired = false, lastSuccessfulQuery = now) }
            pendingConfiguration?.takeIf { it.profile == profile }?.let { pending ->
                val confirmation = confirmConfiguration(pending.before, snapshot, pending.params, now)
                if (confirmation != Confirmation.WAITING && pendingConfiguration === pending) {
                    pendingConfiguration = null
                    mutable.update { it.copy(commandMessage = if (confirmation == Confirmation.SAVED) "参数已回读一致，配置保存成功" else "参数已回读一致，但设备存储异常，请检查设备") }
                }
            }
            if (state.value.backgroundActive && state.value.phoneAlerts) {
                val previous = policy.previous
                if (policy.snapshot(snapshot.alarm, snapshot.canControl(now) && remindersAllowed(), now)) {
                    val alarm = snapshot.alarm!!
                    val event = AlarmEvent(if (previous != null && previous.mask != 0 && alarm.needsReminder(previous)) "alarm_upgrade" else "alarm_begin", snapshot.properties["alarm_mask"]!!.time, alarm, snapshot.bool("rtc_valid") == true, "state")
                    store.insertEvent(profile.identity, event)
                    if (store.markNotified(profile.identity, event.fingerprint)) onReminder?.invoke(event)
                }
            }
            savePolicy(profile)
        } catch (error: Exception) {
            val auth = (error as? ApiFailure)?.authentication == true
            mutable.update { it.copy(loading = false, authenticationRequired = it.authenticationRequired || auth, error = if (auth) error.message else it.error) }
            throw error
        }
    }
    private suspend fun fetchEventsIfDue() {
        val now = System.currentTimeMillis()
        if (now < eventsDue) return
        val profile = state.value.profile ?: return
        if (state.value.authenticationRequired) return
        val start = if (eventCursor == 0L) now - 86_400_000L else maxOf(now - 86_400_000L, eventCursor - 10_000L)
        val collected = mutableListOf<AlarmEvent>()
        var offset = 0
        // Keep a fixed time window while paginating so newly arriving events cannot shift offsets.
        while (currentCoroutineContext().isActive) {
            if (state.value.authenticationRequired) throw ApiFailure("连接凭据失效，请更新连接配置", authentication = true)
            val page = client.events(profile, start, now, offset)
            collected += page.items
            if (page.rawSize < 100) break
            offset += 100
            delay(250)
        }
        if (state.value.profile != profile) return
        for (event in collected.distinctBy { it.fingerprint }.sortedBy { it.time }) {
            store.insertEvent(profile.identity, event)
            if (state.value.backgroundActive && state.value.phoneAlerts && remindersAllowed() && state.value.snapshot.canControl(System.currentTimeMillis()) && !store.eventNotified(profile.identity, event.fingerprint)) {
                val remind = policy.event(event, System.currentTimeMillis())
                store.markNotified(profile.identity, event.fingerprint)
                if (remind) onReminder?.invoke(event)
            }
        }
        eventCursor = now
        eventsDue = now + 10_000
        savePolicy(profile)
        store.prune(now)
        mutable.update { it.copy(events = store.events(profile.identity)) }
    }
    suspend fun reloadEvents() { eventsDue = 0; fetchEventsIfDue() }
    fun loadHistory(metric: Metric, hours: Int) {
        val generation = historyGeneration.incrementAndGet()
        historyJob?.cancel()
        historyJob = scope.launch {
            initialized.await()
            val profile = state.value.profile ?: return@launch
            if (generation != historyGeneration.get()) return@launch
            val end = System.currentTimeMillis()
            val start = end - hours * 3_600_000L
            historyMutable.value = HistoryState(metric, hours, store.history(profile.identity, metric, start, end), true, start = start, end = end)
            try {
                if (state.value.authenticationRequired) throw ApiFailure("连接凭据失效，请更新连接配置", authentication = true)
                var offset = 0
                val points = historyMutable.value.points.associateBy { it.time }.toMutableMap()
                while (isActive) {
                    if (state.value.authenticationRequired) throw ApiFailure("连接凭据失效，请更新连接配置", authentication = true)
                    val page = client.history(profile, metric, start, end, offset)
                    if (state.value.profile != profile || generation != historyGeneration.get()) return@launch
                    store.saveHistory(profile.identity, page.items)
                    page.items.forEach { points[it.time] = it }
                    historyMutable.update { it.copy(points = points.values.sortedBy { p -> p.time }, complete = page.rawSize < 100) }
                    if (page.rawSize < 100) break
                    offset += 100
                    delay(350)
                }
                if (generation == historyGeneration.get() && state.value.profile == profile) historyMutable.update { it.copy(loading = false, complete = true) }
            } catch (cancelled: CancellationException) { throw cancelled }
            catch (error: Exception) {
                if ((error as? ApiFailure)?.authentication == true) mutable.update { it.copy(authenticationRequired = true, error = error.message) }
                if (generation == historyGeneration.get() && state.value.profile == profile) historyMutable.update { it.copy(loading = false, error = error.message ?: "历史查询失败，显示已缓存记录") }
            }
        }
    }
    fun cancelHistory() { historyGeneration.incrementAndGet(); historyJob?.cancel(); historyMutable.update { it.copy(loading = false) } }
    fun resumeMonitoring() { scope.launch { ensurePolling() } }
    suspend fun submit(edited: Map<String, String>) = commandMutex.withLock {
        val profile = state.value.profile ?: throw IllegalStateException("请先设置连接")
        require(!state.value.authenticationRequired) { "连接凭据失效，请更新连接配置" }
        val before = state.value.snapshot
        require(before.canControl(System.currentTimeMillis())) { "设备离线或状态已过期，请刷新后操作" }
        val params = ConfigValidator.validate(edited, DeviceConfig.from(before))
        mutable.update { it.copy(commandBusy = true, commandMessage = "正在等待设备确认…") }
        try {
            client.setProperties(profile, params)
            pendingConfiguration = PendingConfiguration(profile, before, params)
            mutable.update { it.copy(commandMessage = "设备已接受，正在回读并等待保存…") }
            val deadline = System.currentTimeMillis() + 30_000
            while (System.currentTimeMillis() < deadline) {
                delay(1_000)
                try {
                    refresh()
                    when (confirmConfiguration(before, state.value.snapshot, params, System.currentTimeMillis())) {
                        Confirmation.SAVED -> { mutable.update { it.copy(commandMessage = if (state.value.snapshot.bool("fan_forced") == true && "fan_manual_on" in params) "设定已保存 · 当前报警强制排风" else "设备已确认，配置保存成功") }; return@withLock }
                        Confirmation.STORAGE_FAULT -> { mutable.update { it.copy(commandMessage = "参数已应用，但设备存储异常，请检查设备") }; return@withLock }
                        Confirmation.WAITING -> Unit
                    }
                } catch (cancelled: CancellationException) { throw cancelled }
                catch (_: Exception) { /* A failed read must never cause a second POST. */ }
            }
            mutable.update { it.copy(commandMessage = "结果未确认，请刷新查看；请求不会自动重发") }
        } catch (cancelled: CancellationException) { mutable.update { it.copy(commandMessage = "结果未确认，请刷新设备状态") }; throw cancelled }
        catch (error: Exception) {
            if ((error as? ApiFailure)?.uncertain == true) pendingConfiguration = PendingConfiguration(profile, before, params)
            if ((error as? ApiFailure)?.authentication == true) mutable.update { it.copy(authenticationRequired = true, error = error.message) }
            mutable.update { it.copy(commandMessage = error.message ?: "操作失败，请刷新确认") }
        }
        finally { mutable.update { it.copy(commandBusy = false) } }
    }
    suspend fun setMute(muted: Boolean) = commandMutex.withLock {
        val profile = state.value.profile ?: throw IllegalStateException("请先设置连接")
        require(!state.value.authenticationRequired) { "连接凭据失效，请更新连接配置" }
        require(state.value.snapshot.canControl(System.currentTimeMillis())) { "设备离线或状态已过期，请刷新后操作" }
        mutable.update { it.copy(commandBusy = true, commandMessage = "正在等待消音服务确认…") }
        try {
            var receipt = client.mute(profile, muted)
            val deadline = System.currentTimeMillis() + 20_000
            while (receipt.deviceCode == null || receipt.deviceCode == 0) {
                if (receipt.traceId.isBlank() || System.currentTimeMillis() >= deadline) throw ApiFailure("消音结果未确认，请刷新查看", uncertain = true)
                delay(1_000)
                receipt = client.serviceResult(profile, receipt.traceId)
            }
            require(receipt.deviceCode == 200 && receipt.result == true) { "设备未成功执行消音服务（${receipt.deviceCode}）" }
            runCatching { refresh() }
            mutable.update { it.copy(commandMessage = if (muted) "设备已确认消音 · 新增或升级报警会重新提醒" else "设备已确认恢复蜂鸣提醒") }
        } catch (cancelled: CancellationException) { throw cancelled }
        catch (error: Exception) {
            if ((error as? ApiFailure)?.authentication == true) mutable.update { it.copy(authenticationRequired = true, error = error.message) }
            mutable.update { it.copy(commandMessage = error.message ?: "消音操作失败") }
        }
        finally { mutable.update { it.copy(commandBusy = false) } }
    }
    fun showMessage(message: String?) { mutable.update { it.copy(commandMessage = message) } }
}
