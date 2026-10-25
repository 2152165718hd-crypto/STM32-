package com.stm32.elderlycare.ui.screens

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.stm32.elderlycare.R
import com.stm32.elderlycare.model.HealthState
import com.stm32.elderlycare.ui.components.FrostedGlassCard
import com.stm32.elderlycare.ui.theme.TextPrimary
import com.stm32.elderlycare.ui.theme.TextSecondary

@Composable
fun VitalsScreen(
    state: HealthState,
    modifier: Modifier = Modifier
) {
    val hr = state.snapshot.heartRate
    val spo2 = state.snapshot.spo2
    val steps = state.snapshot.stepCount

    val hrText = if (hr != null && hr > 0) hr.toString() else "--"
    val spo2Text = if (spo2 != null && spo2 > 0) spo2.toString() else "--"
    val stepsText = if (steps != null) steps.toString() else "--"

    val hrHint = if (hr != null && hr > 0) "上限 ${state.hrMax} 次/分" else "传感器未检测到手指"
    val spo2Hint = if (spo2 != null && spo2 > 0) "下限 ${state.spo2Min}%" else "传感器未检测到手指"

    Box(modifier = modifier.fillMaxSize()) {
        Image(
            painter = painterResource(id = R.drawable.bg_field),
            contentDescription = null,
            modifier = Modifier.fillMaxSize(),
            contentScale = ContentScale.Crop
        )

        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(
                    Brush.verticalGradient(
                        colors = listOf(Color(0x2E080A0E), Color(0xC7070809))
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
                    text = "身体指标",
                    color = Color.White.copy(alpha = 0.62f),
                    fontSize = 12.sp,
                    letterSpacing = 2.sp,
                    fontWeight = FontWeight.Medium
                )
                Spacer(modifier = Modifier.height(6.dp))
                Text(
                    text = "生命体征",
                    color = TextPrimary,
                    fontSize = 32.sp,
                    fontWeight = FontWeight.Bold
                )
            }

            Spacer(modifier = Modifier.height(10.dp))

            // Main Focus Card: Heart Rate
            FrostedGlassCard(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp),
                isAlert = state.hrAlarm
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(24.dp)
                ) {
                    Text(
                        text = "心率",
                        color = TextSecondary,
                        fontSize = 14.sp,
                        fontWeight = FontWeight.Medium
                    )
                    Spacer(modifier = Modifier.height(12.dp))
                    Row(
                        verticalAlignment = Alignment.Bottom
                    ) {
                        Text(
                            text = hrText,
                            color = TextPrimary,
                            fontSize = 68.sp,
                            fontWeight = FontWeight.Bold,
                            lineHeight = 70.sp
                        )
                        Spacer(modifier = Modifier.padding(start = 8.dp, bottom = 12.dp))
                        Text(
                            text = "次/分",
                            color = TextSecondary,
                            fontSize = 18.sp,
                            modifier = Modifier.padding(bottom = 12.dp)
                        )
                    }
                    Spacer(modifier = Modifier.height(10.dp))
                    Text(
                        text = hrHint,
                        color = if (state.hrAlarm) Color(0xFFFF453A) else Color(0xFF9A9A94),
                        fontSize = 13.sp
                    )
                }
            }

            Spacer(modifier = Modifier.height(16.dp))

            // Stack Grid: SpO2 & Steps
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 16.dp),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                // SpO2
                FrostedGlassCard(
                    modifier = Modifier.weight(1f),
                    isAlert = state.spo2Alarm
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(20.dp)
                    ) {
                        Text(
                            text = "血氧",
                            color = TextSecondary,
                            fontSize = 13.sp,
                            fontWeight = FontWeight.Medium
                        )
                        Spacer(modifier = Modifier.height(8.dp))
                        Row(verticalAlignment = Alignment.Bottom) {
                            Text(
                                text = spo2Text,
                                color = TextPrimary,
                                fontSize = 38.sp,
                                fontWeight = FontWeight.Bold
                            )
                            Text(
                                text = " %",
                                color = TextSecondary,
                                fontSize = 16.sp,
                                modifier = Modifier.padding(bottom = 4.dp)
                            )
                        }
                        Spacer(modifier = Modifier.height(6.dp))
                        Text(
                            text = spo2Hint,
                            color = if (state.spo2Alarm) Color(0xFFFF453A) else Color(0xFF9A9A94),
                            fontSize = 11.sp
                        )
                    }
                }

                // Steps
                FrostedGlassCard(
                    modifier = Modifier.weight(1f)
                ) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(20.dp)
                    ) {
                        Text(
                            text = "步数",
                            color = TextSecondary,
                            fontSize = 13.sp,
                            fontWeight = FontWeight.Medium
                        )
                        Spacer(modifier = Modifier.height(8.dp))
                        Text(
                            text = stepsText,
                            color = TextPrimary,
                            fontSize = 38.sp,
                            fontWeight = FontWeight.Bold
                        )
                        Spacer(modifier = Modifier.height(6.dp))
                        Text(
                            text = "当日累计步数",
                            color = Color(0xFF9A9A94),
                            fontSize = 11.sp
                        )
                    }
                }
            }
        }
    }
}