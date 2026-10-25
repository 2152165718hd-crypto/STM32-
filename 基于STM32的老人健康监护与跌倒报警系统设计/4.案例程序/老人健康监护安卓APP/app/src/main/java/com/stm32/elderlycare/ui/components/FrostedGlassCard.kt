package com.stm32.elderlycare.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import com.stm32.elderlycare.ui.theme.GlassBorder
import com.stm32.elderlycare.ui.theme.GlassBorderAlert
import com.stm32.elderlycare.ui.theme.GlassSurface

@Composable
fun FrostedGlassCard(
    modifier: Modifier = Modifier,
    cornerRadius: Dp = 20.dp,
    backgroundColor: Color = GlassSurface,
    isAlert: Boolean = false,
    onClick: (() -> Unit)? = null,
    content: @Composable BoxScope.() -> Unit
) {
    val shape = RoundedCornerShape(cornerRadius)
    val borderColor = if (isAlert) GlassBorderAlert else GlassBorder

    val baseModifier = modifier
        .clip(shape)
        .background(if (isAlert) Color(0x33FF3B30) else backgroundColor)
        .border(1.dp, borderColor, shape)

    val finalModifier = if (onClick != null) {
        baseModifier.clickable(onClick = onClick)
    } else {
        baseModifier
    }

    Box(
        modifier = finalModifier,
        content = content
    )
}
