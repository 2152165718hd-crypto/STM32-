package com.stm32.elderlycare.ui.screens

import android.annotation.SuppressLint
import android.content.Intent
import android.net.Uri
import android.util.Log
import android.view.ViewGroup
import android.webkit.ConsoleMessage
import android.webkit.WebChromeClient
import android.webkit.WebSettings
import android.webkit.WebView
import android.webkit.WebViewClient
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
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Navigation
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import com.stm32.elderlycare.data.CoordinateTransform
import com.stm32.elderlycare.model.HealthState
import com.stm32.elderlycare.ui.components.FrostedGlassCard
import com.stm32.elderlycare.ui.theme.AccentBlue
import com.stm32.elderlycare.ui.theme.TextPrimary
import com.stm32.elderlycare.ui.theme.TextSecondary
import java.util.Locale

@SuppressLint("SetJavaScriptEnabled")
@Composable
fun LocateScreen(
    state: HealthState,
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val snap = state.snapshot
    val hasPosition = state.hasPosition
    val gpsValid = state.gpsValid

    val defaultLat = 39.9042
    val defaultLon = 116.4074

    val gcjPoint = if (hasPosition && snap.latitude != null && snap.longitude != null) {
        CoordinateTransform.wgs84ToGcj02(snap.latitude, snap.longitude)
    } else {
        com.stm32.elderlycare.data.LatLng(defaultLat, defaultLon)
    }

    val locationTitle = when {
        gpsValid -> "定位正常"
        !snap.deviceOnline -> "设备离线"
        hasPosition -> "正在搜星"
        else -> "暂无位置"
    }

    val locationHint = when {
        gpsValid -> "卫星定位数据有效"
        !snap.deviceOnline -> if (hasPosition) "地图显示上次有效位置" else "暂时无法获取设备位置"
        hasPosition -> "地图显示上次有效位置"
        else -> "设备在线，正在等待卫星定位"
    }

    var isPageReady by remember { mutableStateOf(false) }

    Box(modifier = modifier.fillMaxSize()) {
        // Map WebView
        AndroidView(
            factory = { ctx ->
                WebView(ctx).apply {
                    layoutParams = ViewGroup.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT
                    )
                    setBackgroundColor(0xFF070809.toInt())

                    settings.apply {
                        javaScriptEnabled = true
                        domStorageEnabled = true
                        databaseEnabled = true
                        allowFileAccess = true
                        allowContentAccess = true
                        allowFileAccessFromFileURLs = true
                        allowUniversalAccessFromFileURLs = true
                        mixedContentMode = WebSettings.MIXED_CONTENT_ALWAYS_ALLOW
                        cacheMode = WebSettings.LOAD_DEFAULT
                    }

                    webChromeClient = object : WebChromeClient() {
                        override fun onConsoleMessage(consoleMessage: ConsoleMessage?): Boolean {
                            Log.d(
                                "ElderlyCareMap",
                                "${consoleMessage?.message()} [line: ${consoleMessage?.lineNumber()}]"
                            )
                            return true
                        }
                    }

                    webViewClient = object : WebViewClient() {
                        override fun onPageFinished(view: WebView?, url: String?) {
                            super.onPageFinished(view, url)
                            isPageReady = true
                            val title = if (gpsValid) "当前位置" else "上次位置"
                            val js = String.format(
                                Locale.US,
                                "javascript:if(window.setDeviceLocation){window.setDeviceLocation(%.6f, %.6f, '%s', %b, %b);}",
                                gcjPoint.latitude,
                                gcjPoint.longitude,
                                title,
                                gpsValid,
                                state.fall
                            )
                            view?.evaluateJavascript(js, null)
                        }
                    }

                    loadUrl("file:///android_asset/map/index.html")
                }
            },
            update = { webView ->
                if (isPageReady) {
                    val title = if (gpsValid) "当前位置" else "上次位置"
                    val js = String.format(
                        Locale.US,
                        "javascript:if(window.setDeviceLocation){window.setDeviceLocation(%.6f, %.6f, '%s', %b, %b);}",
                        gcjPoint.latitude,
                        gcjPoint.longitude,
                        title,
                        gpsValid,
                        state.fall
                    )
                    webView.evaluateJavascript(js, null)
                }
            },
            modifier = Modifier.fillMaxSize()
        )

        // Top Gradient & Title Overlay
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .background(
                    Brush.verticalGradient(
                        colors = listOf(Color(0xE6070809), Color(0x88070809), Color.Transparent)
                    )
                )
                .statusBarsPadding()
                .padding(horizontal = 22.dp, vertical = 16.dp)
        ) {
            Column {
                Text(
                    text = "位置追踪",
                    color = Color.White.copy(alpha = 0.62f),
                    fontSize = 12.sp,
                    letterSpacing = 2.sp,
                    fontWeight = FontWeight.Medium
                )
                Spacer(modifier = Modifier.height(4.dp))
                Text(
                    text = locationTitle,
                    color = TextPrimary,
                    fontSize = 28.sp,
                    fontWeight = FontWeight.Bold
                )
                Spacer(modifier = Modifier.height(4.dp))
                Text(
                    text = locationHint,
                    color = TextSecondary,
                    fontSize = 13.sp
                )
            }
        }

        // Bottom Dock Card
        Column(
            modifier = Modifier
                .align(Alignment.BottomCenter)
                .padding(horizontal = 16.dp, vertical = 85.dp)
                .fillMaxWidth()
        ) {
            FrostedGlassCard(
                modifier = Modifier.fillMaxWidth(),
                backgroundColor = Color(0xD9101216)
            ) {
                Column(modifier = Modifier.padding(18.dp)) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            text = state.positionLabel,
                            color = if (gpsValid) Color(0xFF34C759) else Color(0xFFFF9500),
                            fontSize = 13.sp,
                            fontWeight = FontWeight.SemiBold
                        )

                        if (hasPosition) {
                            Button(
                                onClick = {
                                    val uri = Uri.parse("geo:${gcjPoint.latitude},${gcjPoint.longitude}?q=${gcjPoint.latitude},${gcjPoint.longitude}(老人监护位置)")
                                    val mapIntent = Intent(Intent.ACTION_VIEW, uri)
                                    context.startActivity(Intent.createChooser(mapIntent, "选择地图导航应用"))
                                },
                                colors = ButtonDefaults.buttonColors(
                                    containerColor = AccentBlue.copy(alpha = 0.25f),
                                    contentColor = AccentBlue
                                ),
                                shape = RoundedCornerShape(8.dp),
                                contentPadding = androidx.compose.foundation.layout.PaddingValues(horizontal = 10.dp, vertical = 4.dp)
                            ) {
                                Icon(
                                    imageVector = Icons.Default.Navigation,
                                    contentDescription = null,
                                    modifier = Modifier.padding(end = 4.dp),
                                    tint = AccentBlue
                                )
                                Text(text = "外部导航", fontSize = 12.sp)
                            }
                        }
                    }

                    Spacer(modifier = Modifier.height(12.dp))

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(text = "纬度", color = TextSecondary, fontSize = 11.sp)
                            Spacer(modifier = Modifier.height(4.dp))
                            Text(
                                text = if (hasPosition) snap.latitudeText else "--",
                                color = TextPrimary,
                                fontSize = 16.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                        }

                        Box(
                            modifier = Modifier
                                .padding(horizontal = 12.dp)
                                .height(36.dp)
                                .background(Color(0x22FFFFFF))
                        )

                        Column(modifier = Modifier.weight(1f)) {
                            Text(text = "经度", color = TextSecondary, fontSize = 11.sp)
                            Spacer(modifier = Modifier.height(4.dp))
                            Text(
                                text = if (hasPosition) snap.longitudeText else "--",
                                color = TextPrimary,
                                fontSize = 16.sp,
                                fontWeight = FontWeight.SemiBold
                            )
                        }
                    }
                }
            }
        }
    }
}