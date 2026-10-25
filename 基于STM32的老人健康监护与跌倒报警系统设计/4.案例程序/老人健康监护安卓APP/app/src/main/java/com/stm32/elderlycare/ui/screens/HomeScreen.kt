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
import com.stm32.elderlycare.model.HealthState
import com.stm32.elderlycare.model.Mood
import com.stm32.elderlycare.ui.components.FrostedGlassCard
import com.stm32.elderlycare.ui.components.StatusPill
import com.stm32.elderlycare.ui.theme.TextMuted
import com.stm32.elderlycare.ui.theme.TextPrimary
import com.stm32.elderlycare.ui.theme.TextSecondary

@Composable
fun HomeScreen(
    state: HealthState,
    onNavigateToVitals: () -> Unit,
    onNavigateToLocate: () -> Unit,
    modifier: Modifier = Modifier
) {
    val mood = state.mood
    val veilGradient = when (mood) {
        Mood.FALL -> Brush.verticalGradient(
            colors = listOf(Color(0x4746120A), Color(0xC7070809))
        )
        Mood.VITAL -> Brush.verticalGradient(
            colors = listOf(Color(0x383C2008), Color(0xC2070809))
        )
        Mood.OFFLINE -> Brush.verticalGradient(
            colors = listOf(Color(0x380C0818), Color(0xC7070809))
        )
        Mood.CALM -> Brush.verticalGradient(
            colors = listOf(Color(0x2E080A0E), Color(0x14080A0E), Color(0xB8070809))
        )
    }

    Box(modifier = modifier.fillMaxSize()) {
        Image(
            painter = painterResource(id = mood.backgroundRes),
            contentDescription = null,
            modifier = Modifier.fillMaxSize(),
            contentScale = ContentScale.Crop
        )

        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(veilGradient)
        )

        Column(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                .verticalScroll(rememberScrollState())
                .padding(bottom = 90.dp)
        ) {
            // Mast (Top Header)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 20.dp, vertical = 12.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.Top
            ) {
                Column {
                    Text(
                        text = "欢迎回来",
                        color = Color.White.copy(alpha = 0.58f),
                        fontSize = 12.sp
                    )
                    Spacer(modifier = Modifier.height(3.dp))
                    Text(
                        text = "老人健康监护",
                        color = TextPrimary,
                        fontSize = 17.sp,
                        fontWeight = FontWeight.SemiBold
                    )
                }

                StatusPill(isOnline = state.snapshot.deviceOnline)
            }

            Spacer(modifier = Modifier.height(28.dp))

            // Hero Section
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 22.dp)
            ) {
                Text(
                    text = mood.kicker,
                    color = Color.White.copy(alpha = 0.62f),
                    fontSize = 12.sp,
                    letterSpacing = 2.sp,
                    fontWeight = FontWeight.Medium
                )
                Spacer(modifier = Modifier.height(10.dp))
                Text(
                    text = mood.title,
                    color = Color(0xFFF7F5F0),
                    fontSize = 42.sp,
                    fontWeight = FontWeight.Bold,
                    lineHeight = 44.sp,
                    letterSpacing = (-1).sp
                )
                Spacer(modifier = Modifier.height(12.dp))
                Text(
                    text = mood.subtitle,
                    color = Color(0xB8F4F4F2),
                    fontSize = 15.sp,
                    lineHeight = 22.sp
                )
            }

            Spacer(modifier = Modifier.height(44.dp))

            // Floating Glass Section
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 14.dp)
            ) {
                FrostedGlassCard(
                    modifier = Modifier.fillMaxWidth(),
                    isAlert = state.fall
                ) {
                    Column(modifier = Modifier.padding(20.dp)) {
                        Text(
                            text = "最近同步",
                            color = Color(0xFF8D8D88),
                            fontSize = 11.sp,
                            letterSpacing = 1.5.sp
                        )
                        Spacer(modifier = Modifier.height(6.dp))
                        Text(
                            text = state.snapshot.updatedAtText,
                            color = TextPrimary,
                            fontSize = 20.sp,
                            fontWeight = FontWeight.SemiBold
                        )
                        Spacer(modifier = Modifier.height(6.dp))
                        Text(
                            text = if (state.fall) "跌倒报警已在设备端锁定" else "当前无跌倒锁定",
                            color = if (state.fall) Color(0xFFFF453A) else Color(0xFF9A9A94),
                            fontSize = 13.sp
                        )
                    }
                }

                Spacer(modifier = Modifier.height(12.dp))

                // Entries Grid
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    FrostedGlassCard(
                        modifier = Modifier
                            .weight(1f)
                            .height(115.dp),
                        onClick = onNavigateToVitals
                    ) {
                        Column(
                            modifier = Modifier
                                .fillMaxSize()
                                .padding(16.dp),
                            verticalArrangement = Arrangement.SpaceBetween
                        ) {
                            Text(text = "01", color = TextMuted, fontSize = 11.sp, letterSpacing = 1.sp)
                            Text(text = "生命体征", color = TextPrimary, fontSize = 19.sp, fontWeight = FontWeight.SemiBold)
                            Text(text = "心率 · 血氧 · 步数", color = TextSecondary, fontSize = 12.sp)
                        }
                    }

                    FrostedGlassCard(
                        modifier = Modifier
                            .weight(1f)
                            .height(115.dp),
                        onClick = onNavigateToLocate
                    ) {
                        Column(
                            modifier = Modifier
                                .fillMaxSize()
                                .padding(16.dp),
                            verticalArrangement = Arrangement.SpaceBetween
                        ) {
                            Text(text = "02", color = TextMuted, fontSize = 11.sp, letterSpacing = 1.sp)
                            Text(text = "实时定位", color = TextPrimary, fontSize = 19.sp, fontWeight = FontWeight.SemiBold)
                            Text(text = "地图与经纬度", color = TextSecondary, fontSize = 12.sp)
                        }
                    }
                }
            }
        }
    }
}
