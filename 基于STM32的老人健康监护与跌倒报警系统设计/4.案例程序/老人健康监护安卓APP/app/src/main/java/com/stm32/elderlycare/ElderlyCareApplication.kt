package com.stm32.elderlycare

import android.app.Application
import com.stm32.elderlycare.data.ElderlyCareRepository

class ElderlyCareApplication : Application() {
    lateinit var repository: ElderlyCareRepository
        private set

    override fun onCreate() {
        super.onCreate()
        repository = ElderlyCareRepository()
    }
}
