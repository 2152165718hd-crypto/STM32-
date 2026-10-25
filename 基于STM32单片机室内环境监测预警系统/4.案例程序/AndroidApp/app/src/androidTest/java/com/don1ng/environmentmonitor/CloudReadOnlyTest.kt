package com.don1ng.environmentmonitor

import androidx.test.platform.app.InstrumentationRegistry
import com.don1ng.environmentmonitor.data.OneNetClient
import com.don1ng.environmentmonitor.data.BundledConnection
import com.don1ng.environmentmonitor.domain.*
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import kotlinx.coroutines.flow.first
import org.junit.Assert.*
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.File
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONObject

/** Opt-in test: consumes an internal private profile and performs GET requests only. */
class CloudReadOnlyTest {
    @Test fun existingOneNetProductCanBeReadFromAndroid() = runBlocking {
        val instrumentation = InstrumentationRegistry.getInstrumentation()
        val relative = InstrumentationRegistry.getArguments().getString("cloudProfile", "")
        assumeTrue("Private profile not supplied", relative == "qa/profile.json")
        val file = File(instrumentation.targetContext.filesDir, relative)
        val profile = ConnectionProfile.fromJson(file.readText())
        try {
            ConnectionValidator.validate(profile)
            val client = OneNetClient()
            // A newly provisioned device exposes the full model with null values until its first report.
            val metadataRequest = Request.Builder().url("${API_BASE}thingmodel/query-device-property?product_id=${profile.productId}&device_name=${profile.deviceName}").header("Authorization", profile.token).build()
            val metadata = OkHttpClient().newCall(metadataRequest).execute().use { response ->
                assertTrue(response.isSuccessful)
                JSONObject(response.body!!.string()).also { assertEquals(0, it.getInt("code")) }.getJSONArray("data")
            }
            val identifiers = (0 until metadata.length()).map { metadata.getJSONObject(it).getString("identifier") }.toSet()
            assertEquals(ThingModel.properties.keys, identifiers)
            val properties = client.properties(profile)
            assertTrue(identifiers.containsAll(properties.keys))
            val online = client.online(profile)
            if (properties.isEmpty()) assertFalse("Online device has not reported valid values", online)
            println("Cloud model: ${identifiers.size}/35 properties; reported valid values: ${properties.size}; online: $online")
            val now = System.currentTimeMillis()
            client.events(profile, now - 86_400_000, now)
            client.history(profile, Metric.TEMPERATURE, now - 86_400_000, now, 0)
            client.events(profile, now - 10_000, now)
            client.history(profile, Metric.TEMPERATURE, now - 3_600_000, now, 0)
            val app = instrumentation.targetContext.applicationContext as MonitorApplication
            val ready = withTimeout(8_000) { app.repository.state.first { it.profile != null } }
            val bundled = BundledConnection.read(instrumentation.targetContext)
            assertEquals(profile.identity, bundled.identity)
            assertTrue(profile.token == bundled.token)
            assertEquals(profile.identity, ready.profile?.identity)
            assertTrue(profile.token == ready.profile?.token)
        } finally { file.delete() }
    }
}
