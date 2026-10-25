package com.stm32.elderlycare

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.repeatOnLifecycle
import com.stm32.elderlycare.ui.MainScreen
import com.stm32.elderlycare.ui.theme.ElderlyCareTheme
import kotlinx.coroutines.launch

class MainActivity : ComponentActivity() {
    private val repository by lazy {
        (application as ElderlyCareApplication).repository
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        lifecycleScope.launch {
            repeatOnLifecycle(Lifecycle.State.STARTED) {
                repository.pollWhileStarted(this@MainActivity)
            }
        }

        setContent {
            ElderlyCareTheme {
                MainScreen(repository = repository)
            }
        }
    }

}
