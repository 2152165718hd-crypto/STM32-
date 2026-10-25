@file:OptIn(androidx.compose.material3.ExperimentalMaterial3Api::class)
package com.don1ng.environmentmonitor.ui

import com.don1ng.environmentmonitor.BuildConfig
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.*
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.*
import androidx.compose.material.icons.automirrored.outlined.ArrowForward
import androidx.compose.material.icons.automirrored.outlined.ShowChart
import androidx.compose.material.icons.automirrored.outlined.VolumeUp
import androidx.compose.material.icons.automirrored.outlined.VolumeOff
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.don1ng.environmentmonitor.data.MonitorState
import com.don1ng.environmentmonitor.domain.*
import kotlinx.coroutines.delay

data class UiActions(
    val refresh: () -> Unit = {},
    val submit: (Map<String, String>) -> Unit = {},
    val mute: (Boolean) -> Unit = {},
    val history: (Metric, Int) -> Unit = { _, _ -> },
    val cancelHistory: () -> Unit = {},
    val startBackground: () -> Unit = {},
    val stopBackground: () -> Unit = {},
    val phoneAlerts: (Boolean) -> Unit = {},
    val batterySettings: () -> Unit = {},
    val notificationSettings: () -> Unit = {},
    val testConnection: (ConnectionProfile) -> Unit = {},
    val saveConnection: (ConnectionProfile, () -> Unit) -> Unit = { _, _ -> },
    val importConnection: () -> Unit = {},
    val clearConnection: () -> Unit = {},
    val message: (String?) -> Unit = {}
)

@Composable
fun MonitorScreen(state: MonitorState, history: HistoryState, feedback: ConnectionFeedback, actions: UiActions, imported: ConnectionProfile? = null, notificationsAllowed: Boolean = true, batteryExempt: Boolean = false, initialTab: Int = 0, verification: Boolean = false) {
    var tab by rememberSaveable { mutableIntStateOf(initialTab) }
    var connectionOpen by rememberSaveable { mutableStateOf(false) }
    var parameterGroup by remember { mutableStateOf<String?>(null) }
    var clearDialog by remember { mutableStateOf(false) }
    var now by remember { mutableLongStateOf(System.currentTimeMillis()) }
    val snackbar = remember { SnackbarHostState() }
    LaunchedEffect(Unit) { while (true) { now = System.currentTimeMillis(); delay(1_000) } }
    LaunchedEffect(state.commandMessage) { state.commandMessage?.let { snackbar.showSnackbar(it) } }
    val labels = listOf("总览", "趋势", "报警", "设备")
    val icons = listOf(Icons.Outlined.GridView, Icons.AutoMirrored.Outlined.ShowChart, Icons.Outlined.NotificationsNone, Icons.Outlined.Tune)
    Scaffold(
        containerColor = Paper,
        snackbarHost = { SnackbarHost(snackbar) },
        bottomBar = {
            Column {
                HorizontalDivider(color = Hairline)
                NavigationBar(containerColor = Color.White, tonalElevation = 0.dp) {
                    labels.forEachIndexed { index, label ->
                        NavigationBarItem(selected = tab == index, onClick = { tab = index }, icon = { Icon(icons[index], label, Modifier.size(22.dp)) }, label = { Text(label, fontSize = 11.sp) }, colors = NavigationBarItemDefaults.colors(indicatorColor = SoftGreen, selectedIconColor = Accent, selectedTextColor = Accent, unselectedIconColor = MutedInk, unselectedTextColor = MutedInk), modifier = Modifier.testTag("nav_$index"))
                    }
                }
            }
        }
    ) { padding ->
        Column(Modifier.fillMaxSize().padding(padding)) {
            if (verification) Text("界面验证 · 模拟数据", color = Warning, fontSize = 11.sp, modifier = Modifier.fillMaxWidth().background(Color(0xFFF8EEDC)).padding(horizontal = 24.dp, vertical = 4.dp))
            when (tab) {
                0 -> Overview(state, now, actions.refresh, { connectionOpen = true }, { tab = 3 })
                1 -> TrendPage(state, history, actions)
                2 -> AlarmPage(state, now, actions)
                3 -> DevicePage(state, now, actions, notificationsAllowed, batteryExempt, { connectionOpen = true }, { parameterGroup = it }, { clearDialog = true })
            }
        }
    }
    if (connectionOpen) ConnectionSheet(state.profile, imported, feedback, actions) { connectionOpen = false }
    parameterGroup?.let { group -> ParameterSheet(group, state, actions) { parameterGroup = null } }
    if (clearDialog) AlertDialog(onDismissRequest = { clearDialog = false }, title = { Text("清除连接配置？") }, text = { Text("清除后停止后台监测。本机历史缓存保留，重新连接同一设备后可查看。") }, confirmButton = { TextButton(onClick = { actions.clearConnection(); clearDialog = false }) { Text("清除", color = Danger) } }, dismissButton = { TextButton(onClick = { clearDialog = false }) { Text("取消") } })
}

@Composable
internal fun PageHeader(title: String, subtitle: String, trailing: @Composable (() -> Unit)? = null) {
    Row(Modifier.fillMaxWidth().padding(top = 20.dp, bottom = 22.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) { Text(subtitle, fontSize = 10.sp, letterSpacing = 1.5.sp, color = MutedInk); Spacer(Modifier.height(7.dp)); Text(title, style = MaterialTheme.typography.headlineMedium) }
        trailing?.invoke()
    }
}

@Composable
internal fun Panel(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    Surface(modifier, color = Color.White, shape = RoundedCornerShape(22.dp)) { Column(Modifier.padding(20.dp), content = content) }
}

@Composable
internal fun StatusPill(text: String, color: Color = Accent, background: Color = SoftGreen) {
    Row(Modifier.clip(RoundedCornerShape(20.dp)).background(background).padding(horizontal = 10.dp, vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(5.dp).background(color, CircleShape)); Spacer(Modifier.width(5.dp)); Text(text, color = color, fontSize = 10.sp, maxLines = 1)
    }
}

internal fun metricIcon(metric: Metric): ImageVector = when (metric) { Metric.TEMPERATURE -> Icons.Outlined.Thermostat; Metric.HUMIDITY -> Icons.Outlined.WaterDrop; Metric.PARTICLE -> Icons.Outlined.Grain; Metric.PRESSURE -> Icons.Outlined.Speed; Metric.GAS -> Icons.Outlined.Air }

@Composable
private fun Overview(state: MonitorState, now: Long, refresh: () -> Unit, connect: () -> Unit, control: () -> Unit) {
    val singleColumn = LocalConfiguration.current.screenWidthDp < 380 || LocalDensity.current.fontScale > 1.15f
    LazyColumn(Modifier.fillMaxSize().testTag("overview"), contentPadding = PaddingValues(horizontal = 22.dp, vertical = 4.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
        item { PageHeader("室内环境", "INDOOR ENVIRONMENT") {
            IconButton(onClick = if (state.profile == null) connect else refresh, modifier = Modifier.clip(CircleShape).background(Color.White).testTag("refresh")) { Icon(if (state.profile == null) Icons.Outlined.Add else Icons.Outlined.Refresh, if (state.profile == null) "连接设备" else "刷新数据", tint = Accent, modifier = Modifier.size(22.dp)) }
        } }
        if (state.profile == null) {
            item { WelcomeCard(connect) }
        } else {
            item { SummaryCard(state, now) }
            state.error?.let { item { InlineNotice(it, state.authenticationRequired, if (state.authenticationRequired) "连接设置" else "重试", if (state.authenticationRequired) connect else refresh) } }
            item { Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) { Text("环境读数", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f)); Text(if (state.loading) "正在更新…" else "5 秒自动刷新", color = MutedInk, fontSize = 10.sp) } }
            if (singleColumn) Metric.entries.take(4).forEach { metric -> item { MetricCard(state.snapshot, metric, now, Modifier.fillMaxWidth()) } }
            else for (metrics in Metric.entries.take(4).chunked(2)) {
                item { Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(12.dp)) { metrics.forEach { MetricCard(state.snapshot, it, now, Modifier.weight(1f)) } } }
            }
            item { MetricCard(state.snapshot, Metric.GAS, now, Modifier.fillMaxWidth(), wide = true) }
            item {
                Panel(Modifier.fillMaxWidth().clickable(onClick = control).testTag("fan_summary")) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(Icons.Outlined.Air, null, tint = Accent, modifier = Modifier.size(25.dp)); Spacer(Modifier.width(14.dp))
                        Column(Modifier.weight(1f)) { Text("室内排风", style = MaterialTheme.typography.titleMedium); Text(when { state.snapshot.bool("fan_forced") == true -> "报警接管 · 强制排风"; state.snapshot.int("fan_mode") == 1 -> "手动模式"; else -> "自动模式" }, fontSize = 11.sp, color = if (state.snapshot.bool("fan_forced") == true) Warning else MutedInk) }
                        Text(when (state.snapshot.bool("fan_state")) { true -> "运行中"; false -> "已停止"; null -> "待同步" }, color = if (state.snapshot.canControl(now)) Accent else MutedInk, fontSize = 13.sp)
                        Spacer(Modifier.width(5.dp)); Icon(Icons.Outlined.ChevronRight, null, tint = MutedInk, modifier = Modifier.size(18.dp))
                    }
                }
            }
            item { Text("${state.profile.deviceName}  ·  ${if (state.snapshot.bool("rtc_valid") == false) "设备未校时，时间以云端记录为准" else "北京时间"}", color = MutedInk, fontSize = 10.sp, modifier = Modifier.padding(bottom = 12.dp)) }
        }
    }
}

@Composable
private fun WelcomeCard(connect: () -> Unit) {
    Panel(Modifier.fillMaxWidth()) {
        Spacer(Modifier.height(25.dp))
        Box(Modifier.size(94.dp).align(Alignment.CenterHorizontally).background(SoftGreen, CircleShape), contentAlignment = Alignment.Center) { Icon(Icons.Outlined.House, null, tint = Accent, modifier = Modifier.size(45.dp)) }
        Spacer(Modifier.height(30.dp))
        Text("看见环境的每一次变化", style = MaterialTheme.typography.titleLarge, modifier = Modifier.align(Alignment.CenterHorizontally))
        Spacer(Modifier.height(12.dp))
        Text("连接室内监测设备，实时了解环境，\n在异常发生时及时收到提醒。", color = MutedInk, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.align(Alignment.CenterHorizontally))
        Spacer(Modifier.height(30.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceEvenly) { listOf(Metric.TEMPERATURE, Metric.PARTICLE, Metric.PRESSURE, Metric.GAS).forEach { m -> Column(horizontalAlignment = Alignment.CenterHorizontally) { Icon(metricIcon(m), null, tint = Accent, modifier = Modifier.size(20.dp)); Spacer(Modifier.height(8.dp)); Text(if (m == Metric.TEMPERATURE) "温湿度" else if (m == Metric.GAS) "气体" else m.title, fontSize = 10.sp, color = MutedInk) } } }
        Spacer(Modifier.height(34.dp))
        Button(onClick = connect, shape = RoundedCornerShape(14.dp), modifier = Modifier.fillMaxWidth().height(50.dp).testTag("connect_device")) { Text("连接监测设备") ; Spacer(Modifier.width(10.dp)); Icon(Icons.AutoMirrored.Outlined.ArrowForward, null, Modifier.size(18.dp)) }
        Spacer(Modifier.height(12.dp)); Text("支持导入连接配置", color = MutedInk, fontSize = 11.sp, modifier = Modifier.align(Alignment.CenterHorizontally))
        Spacer(Modifier.height(10.dp))
    }
}

@Composable
private fun SummaryCard(state: MonitorState, now: Long) {
    val snapshot = state.snapshot
    val fresh = snapshot.canControl(now) && !state.authenticationRequired
    val alarm = snapshot.alarm
    val faults = snapshot.int("fault_mask") ?: 0
    val incomplete = Metric.entries.any { snapshot.reading(it, now).quality !in setOf(ReadingQuality.LIVE, ReadingQuality.FAULT) }
    val title = when { state.authenticationRequired -> "连接需要更新"; !fresh -> if (snapshot.online == false && snapshot.onlineFresh(now)) "设备离线" else if (snapshot.fetchedAt == 0L) "等待设备数据" else "等待数据更新"; (alarm?.mask ?: 0) != 0 -> if (alarm!!.level == 2) "二级环境报警" else "一级环境预警"; faults != 0 -> "部分传感器异常"; incomplete -> "部分数据待更新"; else -> "环境正常" }
    val detail = when { !fresh -> "保留最后一次记录 · 实时状态尚未确认"; (alarm?.mask ?: 0) != 0 -> alarm!!.description; faults != 0 -> "请检查设备接线与传感器状态"; incomplete -> "等待读数更新后确认环境状态"; else -> "五项指标均在设定范围内" }
    val color = when { !fresh -> Ink; (alarm?.mask ?: 0) != 0 -> if (alarm!!.level == 2) Color(0xFF8B443F) else Color(0xFF896B3D); faults != 0 -> Color(0xFF896B3D); else -> Ink }
    Surface(shape = RoundedCornerShape(24.dp), color = color, modifier = Modifier.fillMaxWidth().testTag("environment_status")) {
        Column(Modifier.padding(23.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text("当前环境状态", color = Color.White.copy(alpha = .64f), fontSize = 11.sp, modifier = Modifier.weight(1f))
                StatusPill(if (fresh) "在线" else if (snapshot.online == false && snapshot.onlineFresh(now)) "离线" else "待更新", Color.White.copy(alpha = .85f), Color.White.copy(alpha = .09f))
            }
            Spacer(Modifier.height(18.dp))
            Row(verticalAlignment = Alignment.CenterVertically) { Text(title, color = Color.White, fontSize = 25.sp, fontWeight = FontWeight.SemiBold, modifier = Modifier.weight(1f)); Icon(if (!fresh) Icons.Outlined.CloudOff else if ((alarm?.mask ?: 0) != 0 || faults != 0) Icons.Outlined.ErrorOutline else Icons.Outlined.CheckCircle, null, tint = Color.White.copy(alpha = .7f), modifier = Modifier.size(28.dp)) }
            Spacer(Modifier.height(8.dp)); Text(detail, color = Color.White.copy(alpha = .7f), fontSize = 11.sp, lineHeight = 18.sp)
            Spacer(Modifier.height(18.dp)); HorizontalDivider(color = Color.White.copy(alpha = .10f)); Spacer(Modifier.height(12.dp))
            Text("最后更新  ${TimeText.format(snapshot.newestReadingTime)}", color = Color.White.copy(alpha = .54f), fontSize = 10.sp)
        }
    }
}

@Composable
private fun MetricCard(snapshot: DeviceSnapshot, metric: Metric, now: Long, modifier: Modifier, wide: Boolean = false) {
    val reading = snapshot.reading(metric, now)
    val alarm = snapshot.alarm
    val active = reading.quality == ReadingQuality.LIVE && alarm != null && alarm.mask and metric.bit != 0
    val valueColor = if (active) if (alarm!!.level == 2) Danger else Warning else if (reading.quality == ReadingQuality.LIVE) Ink else MutedInk
    Panel(modifier.testTag("metric_${metric.id}")) {
        Row(verticalAlignment = Alignment.CenterVertically) { Icon(metricIcon(metric), null, tint = if (active) valueColor else Accent, modifier = Modifier.size(18.dp)); Spacer(Modifier.width(7.dp)); Text(metric.title, fontSize = 12.sp, color = MutedInk, modifier = Modifier.weight(1f)); if (wide) Text(reading.quality.label, fontSize = 10.sp, color = MutedInk) }
        Spacer(Modifier.height(15.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(if (reading.quality == ReadingQuality.FAULT || reading.value == null) "—" else metric.format(reading.value), color = valueColor, fontSize = if (metric == Metric.PRESSURE) 25.sp else 29.sp, fontWeight = FontWeight.Medium, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Spacer(Modifier.height(4.dp)); Text(metric.unit, fontSize = 10.sp, color = MutedInk)
            }
            if (wide) Column(Modifier.weight(1f), horizontalAlignment = Alignment.End) { Text("MQ-135 相对值", fontSize = 11.sp, color = MutedInk); Spacer(Modifier.height(4.dp)); Text("反映气体变化趋势", fontSize = 10.sp, color = MutedInk) }
        }
        if (!wide) { Spacer(Modifier.height(13.dp)); Text(if (active) "${if (alarm!!.highMask and metric.bit != 0) "超过上限" else "低于下限"}" else reading.quality.label, color = if (active) valueColor else MutedInk.copy(alpha = .8f), fontSize = 10.sp) }
    }
}

@Composable
internal fun InlineNotice(text: String, danger: Boolean = false, action: String? = null, onClick: () -> Unit = {}) {
    val color = if (danger) Danger else Warning
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(color.copy(alpha = .07f)).padding(horizontal = 14.dp, vertical = 9.dp), verticalAlignment = Alignment.CenterVertically) { Text(text, color = color, fontSize = 11.sp, lineHeight = 18.sp, modifier = Modifier.weight(1f)); action?.let { TextButton(onClick = onClick, contentPadding = PaddingValues(start = 12.dp)) { Text(it, color = color, fontSize = 11.sp) } } }
}

@Composable
private fun AlarmPage(state: MonitorState, now: Long, actions: UiActions) {
    var filter by rememberSaveable { mutableIntStateOf(0) }
    val alarm = state.snapshot.alarm
    val fresh = state.snapshot.canControl(now) && !state.authenticationRequired
    LazyColumn(Modifier.fillMaxSize().testTag("alarm_page"), contentPadding = PaddingValues(horizontal = 22.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
        item { PageHeader("报警中心", "ALERTS & RECOVERY") { IconButton(onClick = actions.refresh, enabled = state.profile != null) { Icon(Icons.Outlined.Refresh, "刷新报警", tint = Accent) } } }
        item { Panel(Modifier.fillMaxWidth()) {
            val hasAlarm = (alarm?.mask ?: 0) != 0
            Row(verticalAlignment = Alignment.CenterVertically) { Icon(if (hasAlarm) Icons.Outlined.NotificationImportant else Icons.Outlined.CheckCircle, null, tint = if (hasAlarm && fresh) Danger else Accent, modifier = Modifier.size(26.dp)); Spacer(Modifier.width(12.dp)); Column(Modifier.weight(1f)) { Text(if (!fresh) "实时报警状态待确认" else if (hasAlarm) if (alarm!!.level == 2) "二级报警" else "一级预警" else "目前没有活动报警", style = MaterialTheme.typography.titleMedium); Text(if (!fresh && hasAlarm) "最后状态：${alarm!!.description}" else if (hasAlarm) alarm!!.description else if (fresh) "环境处于设定范围内" else "连接设备后查看实时状态", color = MutedInk, fontSize = 11.sp) } }
            if (hasAlarm) { Spacer(Modifier.height(18.dp)); OutlinedButton(onClick = { actions.mute(state.snapshot.bool("muted") != true) }, enabled = fresh && !state.commandBusy, modifier = Modifier.fillMaxWidth().testTag("mute_alarm"), shape = RoundedCornerShape(12.dp)) { Icon(if (state.snapshot.bool("muted") == true) Icons.AutoMirrored.Outlined.VolumeUp else Icons.AutoMirrored.Outlined.VolumeOff, null, Modifier.size(17.dp)); Spacer(Modifier.width(7.dp)); Text(if (state.snapshot.bool("muted") == true) "恢复板端蜂鸣" else "板端报警消音", fontSize = 12.sp) }; Text("消音不影响排风与手机通知", color = MutedInk, fontSize = 10.sp, modifier = Modifier.padding(top = 7.dp)) }
        } }
        item { Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) { Text("事件记录", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f)); Text("近 7 天缓存", color = MutedInk, fontSize = 10.sp) } }
        item { Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { listOf("全部", "异常", "恢复").forEachIndexed { index, title -> FilterChip(selected = filter == index, onClick = { filter = index }, label = { Text(title, fontSize = 11.sp) }, border = null, colors = FilterChipDefaults.filterChipColors(selectedContainerColor = SoftGreen, selectedLabelColor = Accent, containerColor = Color.White)) } } }
        val events = state.events.filter { filter == 0 || (filter == 1 && it.identifier != "alarm_recover") || (filter == 2 && it.identifier == "alarm_recover") }
        if (events.isEmpty()) item { EmptyPanel("暂无事件记录", if (state.profile == null) "先连接监测设备" else "新的报警与恢复会记录在这里", Icons.Outlined.NotificationsNone) }
        items(events, key = { it.fingerprint }) { event ->
            Panel(Modifier.fillMaxWidth()) {
                val recovered = event.identifier == "alarm_recover"
                val color = if (recovered) Accent else if (event.alarm.level == 2) Danger else Warning
                Row(verticalAlignment = Alignment.CenterVertically) { Box(Modifier.size(34.dp).background(color.copy(alpha = .08f), CircleShape), contentAlignment = Alignment.Center) { Icon(if (recovered) Icons.Outlined.Check else Icons.Outlined.PriorityHigh, null, Modifier.size(17.dp), tint = color) }; Spacer(Modifier.width(12.dp)); Column(Modifier.weight(1f)) { Text(event.title, color = color, fontSize = 13.sp, fontWeight = FontWeight.Medium); Text(TimeText.format(event.time), color = MutedInk, fontSize = 10.sp) }; if (!recovered) Text(if (event.alarm.level == 2) "二级" else "一级", color = color, fontSize = 10.sp) }
                Spacer(Modifier.height(11.dp)); Text(event.alarm.description, fontSize = 12.sp, lineHeight = 20.sp)
                if (!event.timeValid || event.source == "state") Text(if (!event.timeValid) "设备未校时 · 云端记录时间" else "活动状态同步", color = MutedInk, fontSize = 10.sp, modifier = Modifier.padding(top = 5.dp))
            }
        }
        item { Spacer(Modifier.height(8.dp)) }
    }
}

@Composable
internal fun EmptyPanel(title: String, description: String, icon: ImageVector) {
    Panel(Modifier.fillMaxWidth()) { Spacer(Modifier.height(20.dp)); Icon(icon, null, tint = MutedInk.copy(alpha = .55f), modifier = Modifier.size(34.dp).align(Alignment.CenterHorizontally)); Spacer(Modifier.height(15.dp)); Text(title, fontSize = 14.sp, modifier = Modifier.align(Alignment.CenterHorizontally)); Spacer(Modifier.height(7.dp)); Text(description, color = MutedInk, fontSize = 11.sp, modifier = Modifier.align(Alignment.CenterHorizontally)); Spacer(Modifier.height(20.dp)) }
}

@Composable
private fun DevicePage(state: MonitorState, now: Long, actions: UiActions, notificationsAllowed: Boolean, batteryExempt: Boolean, connect: () -> Unit, edit: (String) -> Unit, clear: () -> Unit) {
    val snapshot = state.snapshot
    val enabled = snapshot.canControl(now) && !state.commandBusy && !state.authenticationRequired
    var expanded by rememberSaveable { mutableStateOf(false) }
    LazyColumn(Modifier.fillMaxSize().testTag("device_page"), contentPadding = PaddingValues(horizontal = 22.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
        item { PageHeader("设备与设置", "DEVICE & PREFERENCES") }
        item { Panel(Modifier.fillMaxWidth()) { Row(verticalAlignment = Alignment.CenterVertically) {
            Box(Modifier.size(46.dp).background(SoftGreen, RoundedCornerShape(14.dp)), contentAlignment = Alignment.Center) { Icon(Icons.Outlined.Router, null, tint = Accent) }; Spacer(Modifier.width(14.dp))
            Column(Modifier.weight(1f)) { Text(state.profile?.deviceName ?: "尚未连接设备", style = MaterialTheme.typography.titleMedium); Text(state.profile?.productId?.let { "产品 $it" } ?: "导入配置，开启环境监测", color = MutedInk, fontSize = 10.sp) }; TextButton(onClick = connect, enabled = !state.commandBusy, modifier = Modifier.testTag("connection_settings")) { Text("连接设置", fontSize = 11.sp) }
        } } }
        if (state.profile != null && !snapshot.canControl(now)) item { InlineNotice("设备离线或状态已过期，实时控制暂不可用", action = "刷新", onClick = actions.refresh) }
        state.commandMessage?.let { item { InlineNotice(it, it.contains("失败") || it.contains("拒绝") || it.contains("异常")) } }
        item { SectionTitle("设备控制") }
        item { Panel(Modifier.fillMaxWidth()) {
            Row(verticalAlignment = Alignment.CenterVertically) { Icon(Icons.Outlined.Air, null, tint = Accent, modifier = Modifier.size(23.dp)); Spacer(Modifier.width(10.dp)); Text("排风扇", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f)); Text(when(snapshot.bool("fan_state")) { true -> "实际运行中"; false -> "实际已停止"; null -> "待同步" }, fontSize = 11.sp, color = MutedInk) }
            Spacer(Modifier.height(15.dp)); ModeSelector(snapshot.int("fan_mode"), enabled, "自动", "手动") { actions.submit(mapOf("fan_mode" to it.toString())) }
            Spacer(Modifier.height(12.dp)); SettingSwitch("手动风扇开关", "保存手动设定", snapshot.bool("fan_manual_on") == true, enabled && snapshot.int("fan_mode") == 1, { actions.submit(mapOf("fan_mode" to "1", "fan_manual_on" to it.toString())) }, "fan_manual")
            if (snapshot.bool("fan_forced") == true) { Spacer(Modifier.height(10.dp)); InlineNotice("报警强制排风：关闭手动设定后，风扇仍由报警控制。") }
            HorizontalDivider(Modifier.padding(vertical = 15.dp), color = Hairline)
            SettingSwitch("手动蜂鸣", "实际${if (snapshot.bool("buzzer_state") == true) "正在蜂鸣" else if (snapshot.bool("buzzer_state") == false) "已停止" else "状态待同步"}", snapshot.bool("buzzer_manual_on") == true, enabled, { actions.submit(mapOf("buzzer_manual_on" to it.toString())) }, "buzzer_manual")
        } }
        item { SectionTitle("监测参数") }
        item { Panel(Modifier.fillMaxWidth()) {
            SettingLink(Icons.Outlined.Tune, "报警上下限", "五项指标分别设置", { edit("limits") }, enabled, "edit_limits")
            HorizontalDivider(Modifier.padding(vertical = 13.dp), color = Hairline)
            SettingLink(Icons.Outlined.Timer, "采集与记录周期", "采集 ${snapshot.int("sample_seconds") ?: "—"}s · 记录 ${snapshot.int("record_seconds") ?: "—"}s · 上报 ${snapshot.int("report_seconds") ?: "—"}s", { edit("periods") }, enabled, "edit_periods")
            HorizontalDivider(Modifier.padding(vertical = 16.dp), color = Hairline)
            Text("OLED 显示模式", fontSize = 13.sp); Spacer(Modifier.height(12.dp)); ModeSelector(snapshot.int("display_mode"), enabled, "自动轮播", "手动翻页") { actions.submit(mapOf("display_mode" to it.toString())) }
        } }
        item { SectionTitle("提醒与后台运行") }
        item { Panel(Modifier.fillMaxWidth()) {
            SettingSwitch("持续后台监测", if (state.backgroundActive) "已运行 · 状态栏显示常驻通知" else "退到后台后仍检测环境异常", state.backgroundActive, state.profile != null, { if (it) actions.startBackground() else actions.stopBackground() }, "background_monitor")
            HorizontalDivider(Modifier.padding(vertical = 14.dp), color = Hairline)
            SettingSwitch("手机异常提醒", "声音与振动由系统通知设置控制", state.phoneAlerts, true, actions.phoneAlerts, "phone_alerts")
            if (!notificationsAllowed) { Spacer(Modifier.height(12.dp)); InlineNotice("系统通知未开启，手机无法显示报警提醒", action = "去设置", onClick = actions.notificationSettings) }
            Spacer(Modifier.height(16.dp)); SettingLink(Icons.Outlined.BatteryChargingFull, "后台运行设置", if (batteryExempt) "已允许不受电池优化限制" else "允许后台运行，改善锁屏后的监测", actions.batterySettings)
            Spacer(Modifier.height(12.dp)); Text("强制停止或系统终止后，需要重新开启监测。", color = MutedInk, fontSize = 10.sp, lineHeight = 17.sp)
        } }
        item { Panel(Modifier.fillMaxWidth()) {
            SettingLink(Icons.Outlined.Info, "设备状态详情", "时间、存储与指示灯", { expanded = !expanded })
            AnimatedVisibility(expanded) { Column(Modifier.padding(top = 14.dp)) {
                DetailRow("RTC 时间", when(snapshot.bool("rtc_valid")) { true -> "有效"; false -> "未校时"; null -> "待同步" })
                DetailRow("存储状态", when(snapshot.bool("storage_fault")) { true -> "存储异常"; false -> "正常"; null -> "待同步" })
                DetailRow("配置保存", when(snapshot.bool("config_pending")) { true -> "保存中"; false -> "无待保存配置"; null -> "待同步" })
                DetailRow("板内历史", "${snapshot.int("history_count") ?: "—"} / 992 条")
                DetailRow("报警消音", when(snapshot.bool("muted")) { true -> "已消音"; false -> "未消音"; null -> "待同步" })
                DetailRow("传感器故障", snapshot.int("fault_mask")?.let { mask -> if (mask == 0) "无" else Metric.entries.filter { mask and it.bit != 0 }.joinToString("、") { it.title } } ?: "待同步")
                Row(Modifier.fillMaxWidth().padding(top = 9.dp), verticalAlignment = Alignment.CenterVertically) { Text("LED 指示灯", color = MutedInk, fontSize = 11.sp, modifier = Modifier.weight(1f)); (0..3).forEach { i -> Column(horizontalAlignment = Alignment.CenterHorizontally, modifier = Modifier.padding(start = 13.dp)) { Box(Modifier.size(8.dp).background(if (snapshot.int("led_mask")?.let { it and (1 shl i) != 0 } == true) Warning else Hairline, CircleShape)); Spacer(Modifier.height(4.dp)); Text("${i+1}", fontSize = 9.sp, color = MutedInk) } } }
                Text("板内历史可通过设备菜单查看；趋势页面展示云端与手机缓存记录。", color = MutedInk, fontSize = 10.sp, lineHeight = 17.sp, modifier = Modifier.padding(top = 15.dp))
            } }
        } }
        if (state.profile != null) item { TextButton(onClick = clear, enabled = !state.commandBusy, modifier = Modifier.fillMaxWidth()) { Text("清除连接配置", fontSize = 11.sp, color = MutedInk) } }
        item { Text("室内环境监测  ${BuildConfig.VERSION_NAME}", fontSize = 10.sp, color = MutedInk.copy(alpha = .7f), modifier = Modifier.fillMaxWidth().padding(vertical = 16.dp), textAlign = androidx.compose.ui.text.style.TextAlign.Center) }
    }
}

@Composable
private fun SectionTitle(title: String) { Text(title, style = MaterialTheme.typography.titleMedium, modifier = Modifier.padding(top = 5.dp)) }

@Composable
private fun SettingSwitch(title: String, description: String, checked: Boolean, enabled: Boolean, onChange: (Boolean) -> Unit, tag: String) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) { Column(Modifier.weight(1f)) { Text(title, fontSize = 13.sp); Text(description, fontSize = 10.sp, color = MutedInk, lineHeight = 17.sp, modifier = Modifier.padding(top = 3.dp)) }; Spacer(Modifier.width(8.dp)); Switch(checked = checked, onCheckedChange = onChange, enabled = enabled, modifier = Modifier.testTag(tag), colors = SwitchDefaults.colors(checkedTrackColor = Accent, uncheckedTrackColor = Hairline, uncheckedBorderColor = Color.Transparent, uncheckedThumbColor = Color.White)) }
}

@Composable
private fun SettingLink(icon: ImageVector, title: String, description: String, click: () -> Unit, enabled: Boolean = true, tag: String = "") {
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).clickable(enabled = enabled, onClick = click).testTag(tag).padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) { Icon(icon, null, tint = if (enabled) Accent else MutedInk, modifier = Modifier.size(21.dp)); Spacer(Modifier.width(12.dp)); Column(Modifier.weight(1f)) { Text(title, fontSize = 13.sp); Text(description, color = MutedInk, fontSize = 10.sp, lineHeight = 17.sp, modifier = Modifier.padding(top = 4.dp)) }; Icon(Icons.Outlined.ChevronRight, null, tint = MutedInk, modifier = Modifier.size(18.dp)) }
}

@Composable
internal fun ModeSelector(selected: Int?, enabled: Boolean, first: String, second: String, onSelect: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(12.dp)).background(Paper).padding(4.dp), horizontalArrangement = Arrangement.spacedBy(4.dp)) { listOf(first, second).forEachIndexed { index, label -> Surface(onClick = { onSelect(index) }, enabled = enabled && selected != index, shape = RoundedCornerShape(9.dp), color = if (selected == index) Color.White else Color.Transparent, modifier = Modifier.weight(1f)) { Text(label, fontSize = 12.sp, color = if (selected == index) Accent else MutedInk, modifier = Modifier.padding(vertical = 10.dp), textAlign = androidx.compose.ui.text.style.TextAlign.Center) } } }
}

@Composable
private fun DetailRow(title: String, value: String) { Row(Modifier.fillMaxWidth().padding(vertical = 8.dp), verticalAlignment = Alignment.Top) { Text(title, color = MutedInk, fontSize = 11.sp, modifier = Modifier.weight(.42f)); Text(value, fontSize = 11.sp, modifier = Modifier.weight(.58f), textAlign = androidx.compose.ui.text.style.TextAlign.End) } }
