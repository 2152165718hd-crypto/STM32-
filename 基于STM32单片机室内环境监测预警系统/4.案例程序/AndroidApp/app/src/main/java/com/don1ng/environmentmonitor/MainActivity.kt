package com.don1ng.environmentmonitor

import android.Manifest
import android.app.NotificationManager
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.PowerManager
import android.provider.Settings
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.runtime.*
import androidx.lifecycle.ViewModel
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.don1ng.environmentmonitor.domain.ConnectionProfile
import com.don1ng.environmentmonitor.service.MonitorService
import com.don1ng.environmentmonitor.ui.*
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext

class MainActivity : ComponentActivity() {
    private val repository get() = (application as MonitorApplication).repository
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            EnvironmentTheme {
                val model: MonitorViewModel = viewModel(factory = object : ViewModelProvider.Factory {
                    @Suppress("UNCHECKED_CAST")
                    override fun <T : ViewModel> create(modelClass: Class<T>): T = MonitorViewModel(repository) as T
                })
                val state by model.state.collectAsStateWithLifecycle()
                val history by model.history.collectAsStateWithLifecycle()
                val feedback by model.feedback.collectAsStateWithLifecycle()
                var imported by remember { mutableStateOf<ConnectionProfile?>(null) }
                var systemNotifications by remember { mutableStateOf(notificationsAllowed()) }
                var battery by remember { mutableStateOf(getSystemService(PowerManager::class.java).isIgnoringBatteryOptimizations(packageName)) }
                val scope = rememberCoroutineScope()
                val notificationPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) {
                    systemNotifications = notificationsAllowed()
                    if (!it) Toast.makeText(this, "系统通知未开启，可在设置中开启报警提醒", Toast.LENGTH_LONG).show()
                    startMonitor()
                }
                val settingsResult = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {
                    systemNotifications = notificationsAllowed()
                    battery = getSystemService(PowerManager::class.java).isIgnoringBatteryOptimizations(packageName)
                }
                val filePicker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
                    if (uri != null) scope.launch {
                        try {
                            val profile = withContext(Dispatchers.IO) {
                                val text = contentResolver.openInputStream(uri)?.use { input ->
                                    val output = java.io.ByteArrayOutputStream()
                                    val buffer = ByteArray(4096)
                                    while (true) {
                                        val count = input.read(buffer)
                                        if (count < 0) break
                                        output.write(buffer, 0, count)
                                        require(output.size() <= 16_384) { "连接配置文件过大" }
                                    }
                                    String(output.toByteArray(), Charsets.UTF_8).removePrefix("\uFEFF")
                                } ?: error("无法读取配置文件")
                                ConnectionProfile.fromJson(text)
                            }
                            imported = profile
                            Toast.makeText(this@MainActivity, "配置已导入，请测试或保存连接", Toast.LENGTH_SHORT).show()
                        } catch (error: Exception) { Toast.makeText(this@MainActivity, error.message ?: "配置导入失败", Toast.LENGTH_LONG).show() }
                    }
                }
                val actions = UiActions(
                    refresh = { model.refresh() }, submit = { model.submit(it) }, mute = { model.mute(it) },
                    history = { metric, hours -> repository.loadHistory(metric, hours) }, cancelHistory = repository::cancelHistory,
                    startBackground = {
                        if (Build.VERSION.SDK_INT >= 33 && !notificationsAllowed()) notificationPermission.launch(Manifest.permission.POST_NOTIFICATIONS)
                        else startMonitor()
                    },
                    stopBackground = { startService(Intent(this, MonitorService::class.java).setAction(MonitorService.ACTION_STOP)) },
                    phoneAlerts = repository::setPhoneAlerts,
                    batterySettings = { settingsResult.launch(Intent(Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS)) },
                    notificationSettings = { settingsResult.launch(Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS).putExtra(Settings.EXTRA_APP_PACKAGE, packageName)) },
                    testConnection = model::testConnection, saveConnection = model::saveConnection,
                    importConnection = { filePicker.launch(arrayOf("application/json", "text/plain", "application/octet-stream")) },
                    clearConnection = { this@MainActivity.stopService(Intent(this@MainActivity, MonitorService::class.java)); model.clearConnection() },
                    message = model::message
                )
                val scenario = if (BuildConfig.DEBUG) intent.getStringExtra("test_scenario") else null
                if (scenario != null) {
                    var fixture by remember(scenario) { mutableStateOf(UiFixtures.state(scenario)) }
                    LaunchedEffect(scenario) { while (true) { delay(1_000); fixture = UiFixtures.state(scenario) } }
                    MonitorScreen(fixture, UiFixtures.history(), ConnectionFeedback(), UiActions(), initialTab = intent.getIntExtra("test_tab", 0), verification = true)
                } else MonitorScreen(state, history, feedback, actions, imported, systemNotifications, battery)
            }
        }
    }
    override fun onStart() { super.onStart(); if (!BuildConfig.DEBUG || intent.getStringExtra("test_scenario") == null) repository.attachUi() }
    override fun onStop() { repository.detachUi(); super.onStop() }
    private fun startMonitor() {
        try { startForegroundService(Intent(this, MonitorService::class.java)) }
        catch (_: Exception) { repository.showMessage("无法启动后台监测，请检查手机后台运行设置") }
    }
    private fun notificationsAllowed(): Boolean = getSystemService(NotificationManager::class.java).areNotificationsEnabled()
}
