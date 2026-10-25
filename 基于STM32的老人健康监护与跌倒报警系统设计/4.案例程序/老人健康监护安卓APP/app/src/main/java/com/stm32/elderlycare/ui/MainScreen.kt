package com.stm32.elderlycare.ui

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
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.LocationOn
import androidx.compose.material.icons.filled.MonitorHeart
import androidx.compose.material.icons.filled.Security
import androidx.compose.material.icons.filled.WarningAmber
import androidx.compose.material3.Icon
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.stm32.elderlycare.data.ElderlyCareRepository
import com.stm32.elderlycare.ui.components.AlertSheet
import com.stm32.elderlycare.ui.screens.AlertScreen
import com.stm32.elderlycare.ui.screens.HomeScreen
import com.stm32.elderlycare.ui.screens.LocateScreen
import com.stm32.elderlycare.ui.screens.VitalsScreen
import com.stm32.elderlycare.ui.theme.BottomBarBg
import com.stm32.elderlycare.ui.theme.TabActive
import com.stm32.elderlycare.ui.theme.TabInactive

enum class NavTab(val label: String, val icon: ImageVector) {
    HOME("监护", Icons.Default.Security),
    VITALS("体征", Icons.Default.MonitorHeart),
    LOCATE("定位", Icons.Default.LocationOn),
    ALERT("告警", Icons.Default.WarningAmber)
}

@Composable
fun MainScreen(
    repository: ElderlyCareRepository,
    modifier: Modifier = Modifier
) {
    val state by repository.state.collectAsState()
    var selectedTabIndex by rememberSaveable { mutableIntStateOf(0) }

    Box(modifier = modifier.fillMaxSize()) {
        Scaffold(
            containerColor = Color.Transparent,
            bottomBar = {
                CustomTabBar(
                    selectedTabIndex = selectedTabIndex,
                    onTabSelected = { selectedTabIndex = it }
                )
            }
        ) { paddingValues ->
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(bottom = 0.dp)
            ) {
                when (selectedTabIndex) {
                    0 -> HomeScreen(
                        state = state,
                        onNavigateToVitals = { selectedTabIndex = 1 },
                        onNavigateToLocate = { selectedTabIndex = 2 }
                    )
                    1 -> VitalsScreen(state = state)
                    2 -> LocateScreen(state = state)
                    3 -> AlertScreen(state = state, repository = repository)
                }
            }
        }

        // Global Alert Modal (Matches WeChat Mini-Program AlertSheet)
        AlertSheet(
            alert = state.alert,
            onDismiss = { repository.dismissAlert() }
        )
    }
}

@Composable
private fun CustomTabBar(
    selectedTabIndex: Int,
    onTabSelected: (Int) -> Unit
) {
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .background(BottomBarBg)
            .border(width = 0.5.dp, color = Color(0x22FFFFFF))
            .navigationBarsPadding()
            .height(58.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxSize(),
            horizontalArrangement = Arrangement.SpaceAround,
            verticalAlignment = Alignment.CenterVertically
        ) {
            NavTab.values().forEachIndexed { index, tab ->
                val isSelected = selectedTabIndex == index
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .clickable { onTabSelected(index) }
                        .padding(vertical = 4.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.Center
                ) {
                    Icon(
                        imageVector = tab.icon,
                        contentDescription = tab.label,
                        modifier = Modifier.size(22.dp),
                        tint = if (isSelected) TabActive else TabInactive
                    )
                    Spacer(modifier = Modifier.height(3.dp))
                    Text(
                        text = tab.label,
                        fontSize = 11.sp,
                        fontWeight = if (isSelected) FontWeight.SemiBold else FontWeight.Normal,
                        color = if (isSelected) TabActive else TabInactive
                    )
                }
            }
        }
    }
}
