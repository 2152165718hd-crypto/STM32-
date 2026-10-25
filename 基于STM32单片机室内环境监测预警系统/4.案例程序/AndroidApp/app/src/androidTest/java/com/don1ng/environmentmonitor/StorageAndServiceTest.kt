package com.don1ng.environmentmonitor

import android.content.Context
import android.content.Intent
import androidx.test.core.app.ActivityScenario
import androidx.test.platform.app.InstrumentationRegistry
import androidx.lifecycle.Lifecycle
import com.don1ng.environmentmonitor.data.*
import com.don1ng.environmentmonitor.domain.*
import com.don1ng.environmentmonitor.service.MonitorService
import com.don1ng.environmentmonitor.ui.UiFixtures
import kotlinx.coroutines.*
import kotlinx.coroutines.flow.first
import org.junit.Assert.*
import org.junit.Test

class StorageAndServiceTest {
    private val context get() = InstrumentationRegistry.getInstrumentation().targetContext
    @Test fun snapshotHistoryAndEventDeduplicationPersist() {
        val name = "test_${System.nanoTime()}.db"
        val store = LocalStore(context, name)
        try {
            val state = UiFixtures.state("normal")
            store.saveSnapshot("test/device", state.snapshot)
            assertEquals(state.snapshot, store.snapshot("test/device"))
            assertEquals(1, store.history("test/device", Metric.TEMPERATURE, 0, Long.MAX_VALUE).size)
            val event = state.events.first()
            assertTrue(store.insertEvent("test/device", event))
            assertFalse(store.insertEvent("test/device", event))
            assertTrue(store.markNotified("test/device", event.fingerprint))
            assertFalse(store.markNotified("test/device", event.fingerprint))
            assertTrue(store.eventNotified("test/device", event.fingerprint))
            assertEquals(1, store.events("test/device").size)
            assertTrue(store.events("other/device").isEmpty())
        } finally { store.close(); context.deleteDatabase(name) }
    }
    @Test fun credentialsAreEncryptedAndSurviveReload() {
        val name = "secure_test_${System.nanoTime()}"
        val store = CredentialStore(context, name)
        val profile = ConnectionProfile(token = "private_token_for_encryption_test")
        try {
            store.save(profile)
            assertEquals(profile, CredentialStore(context, name).load())
            val raw = context.getSharedPreferences(name, Context.MODE_PRIVATE).all.toString()
            assertFalse(raw.contains(profile.token)); assertFalse(raw.contains(profile.deviceName))
            store.clear(); assertNull(store.load())
        } finally { context.deleteSharedPreferences(name) }
    }
    @Test fun bundledConnectionIsReadyOnFirstLaunchWithoutImport() = runBlocking<Unit> {
        val bundled = BundledConnection.read(context)
        assertEquals(DEFAULT_PRODUCT, bundled.productId)
        assertEquals(DEFAULT_DEVICE, bundled.deviceName)
        ConnectionValidator.validate(bundled)
        val app = context.applicationContext as MonitorApplication
        val ready = withTimeout(8_000) { app.repository.state.first { it.profile != null } }
        assertEquals(bundled.identity, ready.profile?.identity)
        assertTrue(bundled.token == ready.profile?.token)
    }
    @Test fun bundledConnectionReplacesImportedCredentialsOnUpgrade() {
        val name = "bundled_upgrade_${System.nanoTime()}"
        val store = CredentialStore(context, name)
        val previous = ConnectionProfile("previous_product", "previous_device", "old_token")
        val bundled = BundledConnection.read(context)
        try {
            store.save(previous)
            val upgraded = store.loadWithBundledProfile(bundled)
            assertEquals(bundled.identity, upgraded?.identity)
            assertTrue(bundled.token == upgraded?.token)
            val raw = context.getSharedPreferences(name, Context.MODE_PRIVATE).all.toString()
            assertFalse(raw.contains(bundled.token))
            assertFalse(raw.contains(bundled.deviceName))
            assertEquals(bundled.identity, CredentialStore(context, name).load()?.identity)
        } finally { context.deleteSharedPreferences(name) }
    }
    @Test fun changedBundledTokenIsAppliedForTheSameDevice() {
        val name = "bundled_token_${System.nanoTime()}"
        val store = CredentialStore(context, name)
        val first = ConnectionProfile(token = "first_bundle_token")
        val updated = first.copy(token = "updated_bundle_token")
        try {
            assertEquals(first, store.loadWithBundledProfile(first))
            assertEquals(updated, CredentialStore(context, name).loadWithBundledProfile(updated))
        } finally { context.deleteSharedPreferences(name) }
    }
    @Test fun sameBundlePreservesManualChangesAndExplicitDisconnect() {
        val name = "bundled_restart_${System.nanoTime()}"
        val store = CredentialStore(context, name)
        val bundled = ConnectionProfile(token = "bundled_token")
        val edited = bundled.copy(token = "manually_updated_token")
        try {
            assertEquals(bundled, store.loadWithBundledProfile(bundled))
            store.save(edited)
            assertEquals(edited, CredentialStore(context, name).loadWithBundledProfile(bundled))
            store.clear()
            assertNull(CredentialStore(context, name).loadWithBundledProfile(bundled))
            context.getSharedPreferences(name, Context.MODE_PRIVATE).edit().clear().commit()
            assertEquals(bundled, CredentialStore(context, name).loadWithBundledProfile(bundled))
        } finally { context.deleteSharedPreferences(name) }
    }
    @Test fun foregroundServiceContinuesWhenActivityIsBackgroundedAndStopsOnRequest() = runBlocking<Unit> {
        val app = context.applicationContext as MonitorApplication
        val scenario = ActivityScenario.launch<MainActivity>(Intent(context, MainActivity::class.java))
        try {
            scenario.onActivity { it.startForegroundService(Intent(it, MonitorService::class.java)) }
            withTimeout(8_000) { app.repository.state.first { it.backgroundActive } }
            scenario.moveToState(Lifecycle.State.CREATED)
            delay(2_000)
            assertTrue(app.repository.state.value.backgroundActive)
            context.startService(Intent(context, MonitorService::class.java).setAction(MonitorService.ACTION_STOP))
            withTimeout(8_000) { app.repository.state.first { !it.backgroundActive } }
        } finally { context.stopService(Intent(context, MonitorService::class.java)); scenario.close() }
    }
}
