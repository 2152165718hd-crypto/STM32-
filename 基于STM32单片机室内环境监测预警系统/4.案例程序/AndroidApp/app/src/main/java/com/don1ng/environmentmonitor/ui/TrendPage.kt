package com.don1ng.environmentmonitor.ui

import androidx.compose.foundation.*
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.outlined.ShowChart
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.don1ng.environmentmonitor.data.MonitorState
import com.don1ng.environmentmonitor.domain.*
import java.math.BigDecimal
import java.math.RoundingMode
import kotlin.math.abs

@Composable
internal fun TrendPage(state: MonitorState, history: HistoryState, actions: UiActions) {
    var metricIndex by rememberSaveable { mutableIntStateOf(history.metric.ordinal) }
    var hours by rememberSaveable { mutableIntStateOf(history.hours) }
    val metric = Metric.entries[metricIndex]
    val singleColumn = LocalConfiguration.current.screenWidthDp < 380 || LocalDensity.current.fontScale > 1.15f
    LaunchedEffect(metricIndex, hours, state.profile?.identity) { if (state.profile != null) actions.history(metric, hours) }
    DisposableEffect(Unit) { onDispose { actions.cancelHistory() } }
    val points = if (history.metric == metric && history.hours == hours) history.points else emptyList()
    LazyColumn(Modifier.fillMaxSize().testTag("trend_page"), contentPadding = PaddingValues(horizontal = 22.dp), verticalArrangement = Arrangement.spacedBy(15.dp)) {
        item { PageHeader("环境趋势", "ENVIRONMENT TRENDS") }
        item { Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) { Metric.entries.forEach { m -> FilterChip(selected = m == metric, onClick = { metricIndex = m.ordinal }, label = { Text(m.title, fontSize = 11.sp) }, border = null, colors = FilterChipDefaults.filterChipColors(selectedContainerColor = Accent, selectedLabelColor = Color.White, containerColor = Color.White)) } } }
        item { Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) { Text("${metric.title} · ${metric.unit}", style = MaterialTheme.typography.titleMedium, modifier = Modifier.weight(1f)); Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) { listOf(1, 24).forEach { h -> TextButton(onClick = { hours = h }, colors = ButtonDefaults.textButtonColors(containerColor = if (hours == h) SoftGreen else Color.Transparent, contentColor = if (hours == h) Accent else MutedInk), shape = androidx.compose.foundation.shape.RoundedCornerShape(9.dp), contentPadding = PaddingValues(horizontal = 10.dp, vertical = 7.dp), modifier = Modifier.testTag("history_${h}h")) { Text(if (h == 1) "1 小时" else "24 小时", fontSize = 11.sp) } } } } }
        if (points.isEmpty()) item { EmptyPanel(if (history.loading) "正在获取监测记录" else "这段时间还没有记录", if (state.profile == null) "先连接监测设备" else if (hours == 1) "可切换最近 24 小时，或等待设备上报" else "设备上报后，可在这里查看变化", Icons.AutoMirrored.Outlined.ShowChart) }
        else {
            item { Panel(Modifier.fillMaxWidth()) {
                Text(if (hours == 1) "最近一小时" else "最近二十四小时", fontSize = 12.sp, color = MutedInk)
                Spacer(Modifier.height(20.dp)); TrendChart(points, metric, state.snapshot.freshnessMs)
                Spacer(Modifier.height(10.dp)); Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) { Text(TimeText.format(points.first().time, "MM-dd HH:mm"), fontSize = 9.sp, color = MutedInk); Text(TimeText.format(points.last().time, "MM-dd HH:mm"), fontSize = 9.sp, color = MutedInk) }
            } }
            item {
                val min = points.minOf { it.value }; val max = points.maxOf { it.value }
                val avg = points.fold(BigDecimal.ZERO) { acc, p -> acc + p.value }.divide(BigDecimal(points.size), 2, RoundingMode.HALF_UP)
                val statistics = listOf("最小值" to min, "平均值" to avg, "最大值" to max)
                if (singleColumn) Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(10.dp)) { statistics.forEach { (label, value) -> StatisticPanel(label, value, metric, Modifier.fillMaxWidth()) } }
                else Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) { statistics.forEach { (label, value) -> StatisticPanel(label, value, metric, Modifier.weight(1f)) } }
            }
        }
        item {
            Column {
                if (history.loading) { LinearProgressIndicator(modifier = Modifier.fillMaxWidth().height(2.dp), color = Accent, trackColor = SoftGreen); Spacer(Modifier.height(8.dp)) }
                Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) { Text("${points.size} 条记录 · ${when { history.loading -> "正在加载更多"; history.complete -> "已加载完整时段"; history.error != null -> "显示缓存与已加载记录"; else -> "加载已暂停" }}", fontSize = 10.sp, color = MutedInk, modifier = Modifier.weight(1f)); TextButton(onClick = { if (history.loading) actions.cancelHistory() else actions.history(metric, hours) }) { Text(if (history.loading) "暂停" else "刷新", fontSize = 11.sp) } }
                history.error?.let { InlineNotice(it) }
                Text("统计基于已加载的原始记录。断线或无效数据保留空缺；时间为北京时间。", color = MutedInk, fontSize = 10.sp, lineHeight = 18.sp, modifier = Modifier.padding(top = 8.dp, bottom = 20.dp))
            }
        }
    }
}

@Composable
private fun StatisticPanel(label: String, value: BigDecimal, metric: Metric, modifier: Modifier) {
    Surface(color = Color.White, shape = androidx.compose.foundation.shape.RoundedCornerShape(18.dp), modifier = modifier) {
        Column(Modifier.padding(horizontal = 12.dp, vertical = 18.dp)) {
            Text(label, color = MutedInk, fontSize = 10.sp)
            Spacer(Modifier.height(10.dp))
            Text(metric.format(value), fontWeight = FontWeight.Medium, fontSize = if (metric == Metric.PRESSURE) 16.sp else 20.sp, maxLines = 1)
            Text(metric.unit, fontSize = 9.sp, color = MutedInk, modifier = Modifier.padding(top = 5.dp))
        }
    }
}

@Composable
private fun TrendChart(points: List<HistoryPoint>, metric: Metric, gap: Long) {
    val sampled = remember(points) { downsampleExtrema(points) }
    val rawLow = points.minOf { it.value }.toFloat()
    val rawHigh = points.maxOf { it.value }.toFloat()
    val padding = maxOf((rawHigh - rawLow) * .20f, if (metric.decimals == 0) 1f else .05f)
    val low = rawLow - padding; val high = rawHigh + padding
    val first = points.first().time; val last = points.last().time
    Row(Modifier.fillMaxWidth().height(205.dp)) {
        Column(Modifier.width(if (metric == Metric.PRESSURE || metric == Metric.PARTICLE) 49.dp else 38.dp).fillMaxHeight(), verticalArrangement = Arrangement.SpaceBetween) { listOf(high, (low + high) / 2, low).forEach { value -> Text(metric.format(BigDecimal(value.toDouble()).setScale(metric.decimals, RoundingMode.HALF_UP)), fontSize = 8.sp, color = MutedInk) } }
        Canvas(Modifier.weight(1f).fillMaxHeight().testTag("history_chart")) {
            val height = size.height - 8.dp.toPx()
            val top = 4.dp.toPx()
            repeat(3) { i -> val y = top + height * i / 2; drawLine(Hairline, Offset(0f, y), Offset(size.width, y), 1.dp.toPx()) }
            fun x(p: HistoryPoint): Float = if (first == last) size.width / 2 else (p.time - first).toFloat() / (last - first) * size.width
            fun y(p: HistoryPoint) = top + (1f - (p.value.toFloat() - low) / (high - low)) * height
            // Detect gaps using the complete data, before visual downsampling.
            val breaks = points.zipWithNext().filter { (a, b) -> b.time - a.time > gap }.map { it.first.time to it.second.time }
            val path = Path()
            var previous: HistoryPoint? = null
            sampled.forEach { point ->
                val crossedGap = previous?.let { p -> breaks.any { (from, to) -> from >= p.time && to <= point.time } } ?: false
                if (previous == null || crossedGap) path.moveTo(x(point), y(point)) else path.lineTo(x(point), y(point))
                previous = point
            }
            drawPath(path, Accent, style = Stroke(width = 2.dp.toPx(), cap = androidx.compose.ui.graphics.StrokeCap.Round, join = androidx.compose.ui.graphics.StrokeJoin.Round))
            if (sampled.size < 35) sampled.forEach { p -> drawCircle(Accent, 2.4.dp.toPx(), Offset(x(p), y(p))) }
            val final = sampled.last()
            drawCircle(SoftGreen, 5.dp.toPx(), Offset(x(final).coerceIn(5.dp.toPx(), size.width - 5.dp.toPx()), y(final)))
            drawCircle(Accent, 2.8.dp.toPx(), Offset(x(final).coerceIn(5.dp.toPx(), size.width - 5.dp.toPx()), y(final)))
        }
    }
}
