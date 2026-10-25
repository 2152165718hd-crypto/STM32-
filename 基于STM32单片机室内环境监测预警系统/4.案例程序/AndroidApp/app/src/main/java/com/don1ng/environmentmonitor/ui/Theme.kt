package com.don1ng.environmentmonitor.ui

import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

val Paper = Color(0xFFF5F6F2)
val Ink = Color(0xFF20332B)
val MutedInk = Color(0xFF7B8780)
val Accent = Color(0xFF287866)
val SoftGreen = Color(0xFFE6EFE9)
val Hairline = Color(0xFFE8ECE6)
val Warning = Color(0xFFAA7621)
val Danger = Color(0xFFBD5148)

@Composable
fun EnvironmentTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = lightColorScheme(primary = Accent, onPrimary = Color.White, primaryContainer = SoftGreen, onPrimaryContainer = Ink, background = Paper, onBackground = Ink, surface = Color.White, onSurface = Ink, surfaceVariant = Paper, onSurfaceVariant = MutedInk, outline = Hairline, error = Danger),
        typography = Typography(
            headlineLarge = TextStyle(fontFamily = FontFamily.SansSerif, fontWeight = FontWeight.Bold, fontSize = 30.sp, lineHeight = 38.sp),
            headlineMedium = TextStyle(fontWeight = FontWeight.SemiBold, fontSize = 25.sp, lineHeight = 34.sp),
            titleLarge = TextStyle(fontWeight = FontWeight.SemiBold, fontSize = 21.sp, lineHeight = 29.sp),
            titleMedium = TextStyle(fontWeight = FontWeight.Medium, fontSize = 16.sp, lineHeight = 24.sp),
            bodyLarge = TextStyle(fontSize = 15.sp, lineHeight = 24.sp),
            bodyMedium = TextStyle(fontSize = 13.sp, lineHeight = 21.sp),
            labelLarge = TextStyle(fontWeight = FontWeight.Medium, fontSize = 13.sp, lineHeight = 20.sp),
            labelSmall = TextStyle(fontSize = 10.sp, lineHeight = 15.sp, letterSpacing = 0.2.sp)
        ), content = content
    )
}
