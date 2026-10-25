@file:OptIn(androidx.compose.material3.ExperimentalMaterial3Api::class)
package com.don1ng.environmentmonitor.ui

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.outlined.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.don1ng.environmentmonitor.data.MonitorState
import com.don1ng.environmentmonitor.domain.*

@Composable
internal fun ConnectionSheet(profile: ConnectionProfile?, imported: ConnectionProfile?, feedback: ConnectionFeedback, actions: UiActions, dismiss: () -> Unit) {
    var product by remember { mutableStateOf(profile?.productId ?: DEFAULT_PRODUCT) }
    var device by remember { mutableStateOf(profile?.deviceName ?: DEFAULT_DEVICE) }
    var token by remember { mutableStateOf(profile?.token ?: "") }
    var visible by remember { mutableStateOf(false) }
    LaunchedEffect(imported) { imported?.let { product = it.productId; device = it.deviceName; token = it.token } }
    ModalBottomSheet(onDismissRequest = dismiss, containerColor = Paper, sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)) {
        Column(Modifier.fillMaxWidth().imePadding().verticalScroll(rememberScrollState()).padding(horizontal = 24.dp).padding(bottom = 26.dp), verticalArrangement = Arrangement.spacedBy(15.dp)) {
            Text("连接监测设备", style = MaterialTheme.typography.titleLarge)
            Text("导入已有配置，或填写设备连接信息。", fontSize = 12.sp, color = MutedInk)
            OutlinedButton(onClick = actions.importConnection, enabled = !feedback.busy, modifier = Modifier.fillMaxWidth().testTag("import_connection"), shape = androidx.compose.foundation.shape.RoundedCornerShape(13.dp)) { Icon(Icons.Outlined.FileOpen, null, Modifier.size(18.dp)); Spacer(Modifier.width(8.dp)); Text("导入连接配置", fontSize = 12.sp) }
            OutlinedTextField(value = product, onValueChange = { product = it }, label = { Text("产品 ID") }, singleLine = true, enabled = !feedback.busy, shape = androidx.compose.foundation.shape.RoundedCornerShape(13.dp), modifier = Modifier.fillMaxWidth().testTag("product_id"))
            OutlinedTextField(value = device, onValueChange = { device = it }, label = { Text("设备名称") }, singleLine = true, enabled = !feedback.busy, shape = androidx.compose.foundation.shape.RoundedCornerShape(13.dp), modifier = Modifier.fillMaxWidth().testTag("device_name"))
            OutlinedTextField(value = token, onValueChange = { token = it.trim() }, label = { Text("Authorization Token") }, minLines = 3, maxLines = 4, enabled = !feedback.busy, visualTransformation = if (visible) VisualTransformation.None else PasswordVisualTransformation(), trailingIcon = { IconButton(onClick = { visible = !visible }) { Icon(if (visible) Icons.Outlined.VisibilityOff else Icons.Outlined.Visibility, if (visible) "隐藏 Token" else "显示 Token") } }, shape = androidx.compose.foundation.shape.RoundedCornerShape(13.dp), modifier = Modifier.fillMaxWidth().testTag("authorization"))
            Text("凭据加密保存在手机中，仅用于连接 OneNET。", fontSize = 10.sp, color = MutedInk)
            feedback.message?.let { Text(it, color = if (feedback.success) Accent else Danger, fontSize = 12.sp, lineHeight = 20.sp) }
            if (feedback.busy) LinearProgressIndicator(Modifier.fillMaxWidth().height(2.dp), color = Accent)
            val current = ConnectionProfile(product.trim(), device.trim(), token.trim())
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                OutlinedButton(onClick = { actions.testConnection(current) }, enabled = !feedback.busy && token.isNotBlank(), shape = androidx.compose.foundation.shape.RoundedCornerShape(13.dp), modifier = Modifier.weight(1f).height(48.dp).testTag("test_connection")) { Text("测试连接", fontSize = 12.sp) }
                Button(onClick = { actions.saveConnection(current, dismiss) }, enabled = !feedback.busy && token.isNotBlank(), shape = androidx.compose.foundation.shape.RoundedCornerShape(13.dp), modifier = Modifier.weight(1f).height(48.dp).testTag("save_connection")) { Text("保存并连接", fontSize = 12.sp) }
            }
        }
    }
}

@Composable
internal fun ParameterSheet(group: String, state: MonitorState, actions: UiActions, dismiss: () -> Unit) {
    val ids = if (group == "limits") Metric.entries.flatMap { listOf(it.lowId, it.highId) } else listOf("sample_seconds", "record_seconds", "report_seconds")
    val original = remember { ids.associateWith { state.snapshot.properties[it]?.raw ?: "" } }
    val draft = remember { mutableStateMapOf<String, String>().apply { putAll(original) } }
    var error by remember { mutableStateOf<String?>(null) }
    ModalBottomSheet(onDismissRequest = dismiss, containerColor = Paper, sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)) {
        Column(Modifier.fillMaxWidth().heightIn(max = 650.dp).imePadding().verticalScroll(rememberScrollState()).padding(horizontal = 24.dp).padding(bottom = 28.dp), verticalArrangement = Arrangement.spacedBy(15.dp)) {
            Text(if (group == "limits") "报警上下限" else "采集与记录周期", style = MaterialTheme.typography.titleLarge)
            Text(if (group == "limits") "每项下限必须小于上限，浮点值最多两位小数。" else "周期以秒为单位，记录周期不得短于采集周期。", color = MutedInk, fontSize = 11.sp, lineHeight = 18.sp)
            if (group == "limits") Metric.entries.forEach { metric ->
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) { Text("${metric.title} · ${metric.unit}", fontSize = 13.sp, modifier = Modifier.weight(1f)); Text("${metric.minimum}～${metric.maximum}", fontSize = 10.sp, color = MutedInk) }
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        NumberField(draft[metric.lowId] ?: "", { draft[metric.lowId] = it }, "下限", Modifier.weight(1f).testTag(metric.lowId))
                        NumberField(draft[metric.highId] ?: "", { draft[metric.highId] = it }, "上限", Modifier.weight(1f).testTag(metric.highId))
                    }
                }
            } else ids.forEach { id ->
                val spec = ThingModel.properties.getValue(id)
                NumberField(draft[id] ?: "", { draft[id] = it }, "${spec.title}（${spec.min}～${spec.max}s）", Modifier.fillMaxWidth().testTag(id))
            }
            error?.let { InlineNotice(it, danger = true) }
            Button(onClick = {
                try {
                    val edited = draft.filter { (id, value) ->
                        val proposed = value.trim().toBigDecimalOrNull()
                        val previous = original[id]?.toBigDecimalOrNull()
                        proposed == null || previous == null || proposed.compareTo(previous) != 0
                    }
                    require(edited.isNotEmpty()) { "请先修改一项参数" }
                    val groupValues = draft.toMap()
                    ConfigValidator.validate(groupValues, DeviceConfig.from(state.snapshot))
                    actions.submit(groupValues); dismiss()
                } catch (exception: Exception) { error = exception.message ?: "参数无效" }
            }, enabled = state.snapshot.canControl(System.currentTimeMillis()) && !state.commandBusy && !state.authenticationRequired, shape = androidx.compose.foundation.shape.RoundedCornerShape(13.dp), modifier = Modifier.fillMaxWidth().height(48.dp).testTag("save_parameters")) { Text("提交并等待设备确认", fontSize = 12.sp) }
            Text("配置保存结果会显示在设备页面。", color = MutedInk, fontSize = 10.sp)
        }
    }
}

@Composable
private fun NumberField(value: String, change: (String) -> Unit, title: String, modifier: Modifier) {
    OutlinedTextField(value = value, onValueChange = { if (it.length <= 15) change(it) }, label = { Text(title, fontSize = 11.sp) }, singleLine = true, keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal), shape = androidx.compose.foundation.shape.RoundedCornerShape(12.dp), modifier = modifier)
}
