package com.don1ng.environmentmonitor

import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.runtime.*
import com.don1ng.environmentmonitor.ui.*
import com.don1ng.environmentmonitor.domain.HistoryState
import com.don1ng.environmentmonitor.data.MonitorState
import kotlinx.coroutines.delay
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test

class InterfaceTest {
    @get:Rule val compose = createComposeRule()
    private fun show(scenario: String = "normal", tab: Int = 0, actions: UiActions = UiActions(), notifications: Boolean = true, trend: HistoryState = UiFixtures.history(), transform: (MonitorState) -> MonitorState = { it }) {
        compose.setContent {
            var fixture by remember { mutableStateOf(transform(UiFixtures.state(scenario))) }
            LaunchedEffect(scenario) { while (true) { delay(1_000); fixture = transform(UiFixtures.state(scenario)) } }
            EnvironmentTheme { MonitorScreen(fixture, trend, ConnectionFeedback(), actions, initialTab = tab, notificationsAllowed = notifications) }
        }
    }
    @Test fun normalOverviewShowsRealUnitsAndValues() {
        show()
        compose.onNodeWithText("环境正常").assertIsDisplayed()
        compose.onNodeWithText("23.68").assertExists()
        compose.onNodeWithText("%RH").assertExists()
        compose.onNodeWithTag("overview").performScrollToNode(hasTestTag("metric_gas_index"))
        compose.onNodeWithText("气体相对值").assertExists()
        compose.onNodeWithText("MQ-135 相对值").assertExists()
    }
    @Test fun alarmsShowLevelDirectionAndFanTakeover() {
        show("alarm")
        compose.onNodeWithText("二级环境报警").assertIsDisplayed()
        compose.onNodeWithText("温度偏低、颗粒物偏高").assertExists()
        compose.onNodeWithTag("overview").performScrollToNode(hasTestTag("fan_summary"))
        compose.onNodeWithText("报警接管 · 强制排风").assertExists()
    }
    @Test fun missingInvalidSensorIsShownAsFaultRatherThanZero() {
        show("fault")
        compose.onNodeWithText("部分传感器异常").assertExists()
        compose.onNodeWithTag("overview").performScrollToNode(hasTestTag("metric_gas_index"))
        compose.onAllNodesWithText("传感器故障").onLast().assertIsDisplayed()
    }
    @Test fun offlineControlsAreDisabled() {
        show("offline", 3)
        compose.onNodeWithText("设备离线或状态已过期，实时控制暂不可用").assertExists()
        compose.onNodeWithTag("fan_manual").assertIsNotEnabled()
        compose.onNodeWithTag("device_page").performScrollToNode(hasTestTag("edit_limits"))
        compose.onNodeWithTag("edit_limits").assertIsNotEnabled()
    }
    @Test fun onboardingOffersImportAndDoesNotEnableEmptyToken() {
        var imports = 0
        show("welcome", actions = UiActions(importConnection = { imports++ }))
        compose.onNodeWithTag("connect_device").performClick()
        compose.onNodeWithTag("save_connection").assertIsNotEnabled()
        compose.onNodeWithTag("import_connection").performClick()
        assertEquals(1, imports)
    }
    @Test fun invalidThresholdIsRejectedBeforeNetworkSubmission() {
        var submits = 0
        show(tab = 3, actions = UiActions(submit = { submits++ }))
        compose.onNodeWithTag("device_page").performScrollToNode(hasTestTag("edit_limits"))
        compose.onNodeWithTag("edit_limits").performClick()
        compose.onNodeWithTag("temperature_low").performTextClearance()
        compose.onNodeWithTag("temperature_low").performTextInput("35")
        compose.onNodeWithTag("save_parameters").performScrollTo().performClick()
        compose.onNodeWithText("温度下限必须小于上限").assertExists()
        assertEquals(0, submits)
    }
    @Test fun trendStatisticsAndChartArePresent() {
        show(tab = 1)
        compose.onNodeWithTag("history_chart").assertExists()
        compose.onNodeWithTag("trend_page").performScrollToNode(hasText("平均值"))
        compose.onNodeWithText("平均值").assertExists()
        compose.onNodeWithText("最小值").assertExists()
        compose.onNodeWithText("最大值").assertExists()
        compose.onNodeWithTag("history_24h").assertExists()
    }
    @Test fun thresholdEditorSubmitsTheWholeGroupAtomically() {
        var submitted: Map<String, String> = emptyMap()
        show(tab = 3, actions = UiActions(submit = { submitted = it }))
        compose.onNodeWithTag("device_page").performScrollToNode(hasTestTag("edit_limits"))
        compose.onNodeWithTag("edit_limits").performClick()
        compose.onNodeWithTag("temperature_low").performTextClearance()
        compose.onNodeWithTag("temperature_low").performTextInput("11.25")
        compose.onNodeWithTag("save_parameters").performScrollTo().performClick()
        assertEquals(10, submitted.size)
        assertEquals("11.25", submitted["temperature_low"])
        assertEquals("35", submitted["temperature_high"])
    }
    @Test fun partialAndCompleteRecoveriesAreVisible() {
        show(tab = 2)
        compose.onNodeWithTag("alarm_page").performScrollToNode(hasText("部分恢复"))
        compose.onNodeWithText("部分恢复").assertExists()
        compose.onNodeWithText("全部恢复").assertExists()
    }
    @Test fun missingThresholdCanBeFilledAndSubmittedAsACompleteGroup() {
        var submitted: Map<String, String> = emptyMap()
        show(tab = 3, actions = UiActions(submit = { submitted = it }), transform = { state ->
            state.copy(snapshot = state.snapshot.copy(properties = state.snapshot.properties - "temperature_low"))
        })
        compose.onNodeWithTag("device_page").performScrollToNode(hasTestTag("edit_limits"))
        compose.onNodeWithTag("edit_limits").performClick()
        compose.onNodeWithTag("temperature_low").performTextInput("10")
        compose.onNodeWithTag("save_parameters").performScrollTo().performClick()
        assertEquals(10, submitted.size)
        assertEquals("10", submitted["temperature_low"])
    }
    @Test fun notificationDenialHasActionableSettingsLink() {
        show(tab = 3, notifications = false)
        compose.onNodeWithTag("device_page").performScrollToNode(hasText("去设置"))
        compose.onNodeWithText("系统通知未开启，手机无法显示报警提醒").assertExists()
        compose.onNodeWithText("去设置").assertIsDisplayed()
    }
    @Test fun deviceDiagnosticsShowStorageRtcAndLocalRecordCount() {
        show(tab = 3)
        compose.onNodeWithTag("device_page").performScrollToNode(hasText("设备状态详情"))
        compose.onNodeWithText("设备状态详情").performClick()
        compose.onNodeWithTag("device_page").performScrollToNode(hasText("268 / 992 条"))
        compose.onNodeWithText("268 / 992 条").assertExists()
        compose.onNodeWithText("RTC 时间").assertExists()
    }
    @Test fun loadingStateDoesNotPresentZeroAsRealMeasurement() {
        show("loading")
        compose.onNodeWithText("等待设备数据").assertIsDisplayed()
        compose.onAllNodesWithText("—").onFirst().assertExists()
        compose.onNodeWithText("0.00").assertDoesNotExist()
    }
    @Test fun emptyHistoryExplainsHowToGetData() {
        show(tab = 1, trend = HistoryState(complete = true))
        compose.onNodeWithText("这段时间还没有记录").assertIsDisplayed()
        compose.onNodeWithTag("history_chart").assertDoesNotExist()
    }
}
