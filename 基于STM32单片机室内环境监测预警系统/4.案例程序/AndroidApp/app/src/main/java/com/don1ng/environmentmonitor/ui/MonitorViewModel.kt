package com.don1ng.environmentmonitor.ui

import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import com.don1ng.environmentmonitor.data.MonitorRepository
import com.don1ng.environmentmonitor.domain.*
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow

data class ConnectionFeedback(val busy: Boolean = false, val message: String? = null, val success: Boolean = false)

class MonitorViewModel(val repository: MonitorRepository) : ViewModel() {
    val state = repository.state
    val history = repository.history
    private val feedbackMutable = MutableStateFlow(ConnectionFeedback())
    val feedback = feedbackMutable.asStateFlow()
    fun refresh() = launchAction { repository.refresh(true); repository.reloadEvents(); repository.resumeMonitoring() }
    fun submit(edited: Map<String, String>) = launchAction { repository.submit(edited) }
    fun mute(muted: Boolean) = launchAction { repository.setMute(muted) }
    fun message(text: String?) = repository.showMessage(text)
    fun testConnection(profile: ConnectionProfile) {
        if (feedbackMutable.value.busy) return
        viewModelScope.launch(Dispatchers.IO) {
            feedbackMutable.value = ConnectionFeedback(true)
            try { feedbackMutable.value = ConnectionFeedback(message = repository.testProfile(profile), success = true) }
            catch (cancelled: CancellationException) { throw cancelled }
            catch (error: Exception) { feedbackMutable.value = ConnectionFeedback(message = error.message ?: "连接测试失败") }
        }
    }
    fun saveConnection(profile: ConnectionProfile, onSaved: () -> Unit) {
        if (feedbackMutable.value.busy) return
        viewModelScope.launch(Dispatchers.IO) {
            feedbackMutable.value = ConnectionFeedback(true)
            try {
                repository.saveProfile(profile)
                feedbackMutable.value = ConnectionFeedback(message = "连接配置已加密保存", success = true)
                withContext(Dispatchers.Main) { onSaved() }
            } catch (cancelled: CancellationException) { throw cancelled }
            catch (error: Exception) { feedbackMutable.value = ConnectionFeedback(message = error.message ?: "连接保存失败") }
        }
    }
    fun resetFeedback() { if (!feedbackMutable.value.busy) feedbackMutable.value = ConnectionFeedback() }
    fun clearConnection() = launchAction { repository.clearProfile() }
    private fun launchAction(action: suspend () -> Unit) = viewModelScope.launch(Dispatchers.IO) {
        try { action() }
        catch (cancelled: CancellationException) { throw cancelled }
        catch (error: Exception) { repository.showMessage(error.message ?: "操作失败") }
    }
}
