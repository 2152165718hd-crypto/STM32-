package com.stm32.elderlycare.model

import com.stm32.elderlycare.R

enum class Mood(
    val kicker: String,
    val title: String,
    val subtitle: String,
    val backgroundRes: Int
) {
    CALM(
        kicker = "远程守护",
        title = "监护正常",
        subtitle = "体征平稳，持续关注中",
        backgroundRes = R.drawable.bg_dusk
    ),
    FALL(
        kicker = "紧急情况",
        title = "检测到跌倒",
        subtitle = "终端已自锁，请立刻查看定位",
        backgroundRes = R.drawable.bg_lightning
    ),
    VITAL(
        kicker = "指标异常",
        title = "体征异常",
        subtitle = "心率或血氧越过安全阈值",
        backgroundRes = R.drawable.bg_storm
    ),
    OFFLINE(
        kicker = "连接中断",
        title = "设备离线",
        subtitle = "监护终端暂未连接到云端",
        backgroundRes = R.drawable.bg_night
    )
}