package com.stm32.elderlycare.ui.screens

import android.widget.Toast
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.stm32.elderlycare.R
import com.stm32.elderlycare.data.ElderlyCareRepository
import com.stm32.elderlycare.model.HealthState
import com.stm32.elderlycare.ui.components.FrostedGlassCard
import com.stm32.elderlycare.ui.theme.AlertRed
import com.stm32.elderlycare.ui.theme.OnlineGreen
import com.stm32.elderlycare.ui.theme.TextPrimary
import com.stm32.elderlycare.ui.theme.TextSecondary
import kotlinx.coroutines.launch

@Composable
fun AlertScreen(
    state: HealthState,
    repository: ElderlyCareRepository,
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()

    Box(modifier = modifier.fillMaxSize()) {
        Image(
            painter = painterResource(id = R.drawable.bg_clouds),
            contentDescription = null,
            modifier = Modifier.fillMaxSize(),
            contentScale = ContentScale.Crop
        )

        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.verticalGradient(
                        colors = listOf(Color(0x380C0A08), Color(0xC7070809))
                    )
                )
        )

        Column(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .verticalScroll(rememberScrollState())
                .padding(bottom = 90.dp)
        ) {
            // Header
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 22.dp, vertical = 16.dp)
            ) {
                Text(
                    text = "安全状态",
                    color = Color.White.copy(alpha = 0.62f),
                    fontSize = 12.sp,
                    letterSpacing = 2.sp,
                    fontWeight = FontWeight.Medium
                )
                Spacer(modifier = Modifier.height(6.dp))
                Text(
                    text = "告警中心",
                    color = TextPrimary,
                    fontSize = 32.sp,
                    fontWeight = FontWeight.Bold
                )
            }

            Spacer(modifier = Modifier.height(10.dp))

            // Fall Alarm Card
            FrostedGlassCard(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp),
                isAlert = state.fall
            ) {
                Column(modifier = Modifier.padding(20.dp)) {
                    Text(
                        text = if (state.fall) "已锁定" else "待命中",
                        color = if (state.fall) AlertRed else Color(0xFF9A9A94),
                        fontSize = 11.sp,
                        letterSpacing = 2.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                    Spacer(modifier = Modifier.height(8.dp))
                    Text(
                        text = if (state.fall) "跌倒报警" else "暂无跌倒",
                        color = TextPrimary,
                        fontSize = 24.sp,
                        fontWeight = FontWeight.Bold
                    )
                    Spacer(modifier = Modifier.height(8.dp))
                    Text(
                        text = if (state.fall)
                            "设备蜂鸣器已自锁，必须现场按下 SW4 才能解除。"
                        else
                            "姿态监测正常。跌倒报警不会在小程序/APP里远程复位。",
                        color = if (state.fall) Color(0xFFFFD2CF) else TextSecondary,
                        fontSize = 13.sp,
                        lineHeight = 19.sp
                    )
                }
            }

            Spacer(modifier = Modifier.height(14.dp))

            // Sensor Status Checklist Card
            FrostedGlassCard(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp)
            ) {
                Column(modifier = Modifier.padding(18.dp)) {
                    StatusRow(
                        label = "心率",
                        value = if (state.hrAlarm) "偏高" else "正常",
                        isAlert = state.hrAlarm
                    )
                    Spacer(modifier = Modifier.height(12.dp))
                    StatusRow(
                        label = "血氧",
                        value = if (state.spo2Alarm) "偏低" else "正常",
                        isAlert = state.spo2Alarm
                    )
                    Spacer(modifier = Modifier.height(12.dp))
                    StatusRow(
                        label = "终端",
                        value = if (state.snapshot.deviceOnline) "在线" else "离线",
                        isAlert = !state.snapshot.deviceOnline
                    )
                }
            }

            Spacer(modifier = Modifier.height(14.dp))

            // Threshold Tuning Card
            FrostedGlassCard(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp)
            ) {
                Column(modifier = Modifier.padding(20.dp)) {
                    Text(
                        text = "远程报警阈值",
                        color = TextPrimary,
                        fontSize = 17.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                    Spacer(modifier = Modifier.height(6.dp))
                    Text(
                        text = if (state.controlLoading) "正在下发到监护终端..." else "将同步到设备 OLED 菜单，并用于现场声光报警",
                        color = if (state.controlLoading) Color(0xFF0A84FF) else TextSecondary,
                        fontSize = 12.sp
                    )
                    Spacer(modifier = Modifier.height(18.dp))

                    // HR Max Stepper
                    StepperRow(
                        title = "心率上限 (bpm)",
                        value = state.hrMax,
                        onDecrement = {
                            if (!state.controlLoading) {
                                scope.launch {
                                    try {
                                        repository.setHrMax(state.hrMax - 5)
                                        Toast.makeText(context, "心率上限已同步至设备", Toast.LENGTH_SHORT).show()
                                    } catch (_: Exception) {
                                        Toast.makeText(context, "下发失败", Toast.LENGTH_SHORT).show()
                                    }
                                }
                            }
                        },
                        onIncrement = {
                            if (!state.controlLoading) {
                                scope.launch {
                                    try {
                                        repository.setHrMax(state.hrMax + 5)
                                        Toast.makeText(context, "心率上限已同步至设备", Toast.LENGTH_SHORT).show()
                                    } catch (_: Exception) {
                                        Toast.makeText(context, "下发失败", Toast.LENGTH_SHORT).show()
                                    }
                                }
                            }
                        }
                    )

                    Spacer(modifier = Modifier.height(14.dp))

                    // SpO2 Min Stepper
                    StepperRow(
                        title = "血氧下限 (%)",
                        value = state.spo2Min,
                        onDecrement = {
                            if (!state.controlLoading) {
                                scope.launch {
                                    try {
                                        repository.setSpo2Min(state.spo2Min - 1)
                                        Toast.makeText(context, "血氧下限已同步至设备", Toast.LENGTH_SHORT).show()
                                    } catch (_: Exception) {
                                        Toast.makeText(context, "下发失败", Toast.LENGTH_SHORT).show()
                                    }
                                }
                            }
                        },
                        onIncrement = {
                            if (!state.controlLoading) {
                                scope.launch {
                                    try {
                                        repository.setSpo2Min(state.spo2Min + 1)
                                        Toast.makeText(context, "血氧下限已同步至设备", Toast.LENGTH_SHORT).show()
                                    } catch (_: Exception) {
                                        Toast.makeText(context, "下发失败", Toast.LENGTH_SHORT).show()
                                    }
                                }
                            }
                        }
                    )
                }
            }

            if (state.errorMessage.isNotBlank()) {
                Spacer(modifier = Modifier.height(14.dp))
                Box(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 16.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(Color(0x33FF453A))
                        .padding(12.dp)
                ) {
                    Text(
                        text = state.errorMessage,
                        color = Color(0xFFFF453A),
                        fontSize = 12.sp
                    )
                }
            }
        }
    }
}

@Composable
private fun StatusRow(
    label: String,
    value: String,
    isAlert: Boolean
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(text = label, color = TextSecondary, fontSize = 14.sp)
        Text(
            text = value,
            color = if (isAlert) AlertRed else OnlineGreen,
            fontSize = 14.sp,
            fontWeight = FontWeight.SemiBold
        )
    }
}

@Composable
private fun StepperRow(
    title: String,
    value: Int,
    onDecrement: () -> Unit,
    onIncrement: () -> Unit
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(text = title, color = TextPrimary, fontSize = 14.sp)
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier
                .clip(RoundedCornerShape(10.dp))
                .background(Color(0x33FFFFFF))
                .border(1.dp, Color(0x22FFFFFF), RoundedCornerShape(10.dp))
                .padding(4.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(32.dp)
                    .clip(RoundedCornerShape(8.dp))
                    .background(Color(0x44FFFFFF))
                    .clickable(onClick = onDecrement),
                contentAlignment = Alignment.Center
            ) {
                Text(text = "-", color = TextPrimary, fontSize = 18.sp, fontWeight = FontWeight.Bold)
            }

            Text(
                text = value.toString(),
                color = TextPrimary,
                fontSize = 16.sp,
                fontWeight = FontWeight.SemiBold,
                modifier = Modifier.padding(horizontal = 16.dp)
            )

            Box(
                modifier = Modifier
                    .size(32.dp)
                    .clip(RoundedCornerShape(8.dp))
                    .background(Color(0x44FFFFFF))
                    .clickable(onClick = onIncrement),
                contentAlignment = Alignment.Center
            ) {
                Text(text = "+", color = TextPrimary, fontSize = 18.sp, fontWeight = FontWeight.Bold)
            }
        }
    }
}
