package com.don1ng.environmentmonitor

import com.don1ng.environmentmonitor.data.*
import com.don1ng.environmentmonitor.domain.*
import kotlinx.coroutines.*
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.*
import org.junit.Before
import org.junit.Test
import java.math.BigDecimal
import java.util.concurrent.TimeUnit

class OneNetClientTest {
    private lateinit var server: MockWebServer
    private lateinit var client: OneNetClient
    private val profile = ConnectionProfile(token = "TEST_AUTHORIZATION")
    @Before fun setup() { server = MockWebServer(); server.start(); client = OneNetClient(server.url("/")) }
    @After fun teardown() { server.shutdown() }
    private fun respond(body: String) { server.enqueue(MockResponse().setHeader("Content-Type", "application/json").setBody(body)) }

    @Test fun propertyRequestUsesHttpsContractAndPreservesStringValue() = runBlocking {
        respond("""{"code":0,"data":[{"identifier":"temperature","value":"24.12","time":1791500000000}]}""")
        assertEquals(BigDecimal("24.12"), client.properties(profile).getValue("temperature").number)
        val request = server.takeRequest()
        assertEquals("/thingmodel/query-device-property", request.requestUrl!!.encodedPath)
        assertEquals(DEFAULT_PRODUCT, request.requestUrl!!.queryParameter("product_id"))
        assertEquals(DEFAULT_DEVICE, request.requestUrl!!.queryParameter("device_name"))
        assertEquals(profile.token, request.getHeader("Authorization"))
        assertEquals("GET", request.method)
    }
    @Test fun deviceOfflineIsNotInferredFromStoredSensorNumbers() = runBlocking {
        respond("""{"code":0,"data":{"status":0,"sec_key":"NOT_TO_EXPOSE"}}""")
        assertFalse(client.online(profile))
    }
    @Test fun directSettingsSendNumbersAndBooleansAndRequireDeviceAck() = runBlocking {
        respond("""{"code":0,"data":{"code":200,"id":"100","msg":"success"}}""")
        client.setProperties(profile, mapOf("temperature_low" to WireValue.NumberValue(BigDecimal("-12.25")), "fan_manual_on" to WireValue.BooleanValue(true)))
        val request = server.takeRequest()
        val params = JSONObject(request.body.readUtf8()).getJSONObject("params")
        assertTrue(params.get("temperature_low") is Number)
        assertTrue(params.get("fan_manual_on") is Boolean)
        assertFalse(params.get("temperature_low") is JSONObject)
        assertEquals("POST", request.method)
        assertEquals("/thingmodel/set-device-property", request.requestUrl!!.encodedPath)
    }
    @Test fun platformSuccessWithDeviceRejectionIsFailure() = runBlocking {
        respond("""{"code":0,"data":{"code":400,"msg":"invalid"}}""")
        try { client.setProperties(profile, mapOf("fan_mode" to WireValue.NumberValue(BigDecimal.ONE))); fail() }
        catch (error: ApiFailure) { assertTrue(error.message!!.contains("400")); assertFalse(error.uncertain) }
        assertEquals(1, server.requestCount)
    }
    @Test fun missingAckIsUnconfirmedAndNeverAutomaticallyRetried() = runBlocking {
        respond("""{"code":0,"msg":"succ"}""")
        try { client.setProperties(profile, mapOf("fan_mode" to WireValue.NumberValue(BigDecimal.ONE))); fail() }
        catch (error: ApiFailure) { assertTrue(error.uncertain) }
        assertEquals(1, server.requestCount)
    }
    @Test fun asynchronousMuteUsesTraceAndRequiresTrueResult() = runBlocking {
        respond("""{"code":0,"request_id":"trace-1","msg":"succ"}""")
        respond("""{"code":0,"data":{"code":0,"response_body":""}}""")
        respond("""{"code":0,"data":{"code":200,"response_body":"{\"id\":\"101\",\"code\":200,\"data\":{\"result\":true}}"}}""")
        val receipt = client.mute(profile, true)
        assertEquals("trace-1", receipt.traceId)
        assertNull(receipt.deviceCode)
        assertEquals(0, client.serviceResult(profile, receipt.traceId).deviceCode)
        val done = client.serviceResult(profile, receipt.traceId)
        assertEquals(200, done.deviceCode); assertEquals(true, done.result)
        val request = server.takeRequest()
        val body = JSONObject(request.body.readUtf8())
        assertEquals("set_mute", body.getString("identifier"))
        assertEquals(true, body.getJSONObject("params").getBoolean("muted"))
        assertEquals("trace-1", server.takeRequest().requestUrl!!.queryParameter("trace_id"))
    }
    @Test fun falseMuteResultRemainsFalse() = runBlocking {
        respond("""{"code":0,"data":{"code":200,"response_body":"{\"result\":false}"}}""")
        assertEquals(false, client.serviceResult(profile, "trace-2").result)
    }
    @Test fun paginationCountUsesRawRowsAndCorrectParameters() = runBlocking {
        respond("""{"code":0,"data":{"list":[{"time":1791500000000,"value":"23.1"},{"time":1791500001000,"value":"NaN"}]}}""")
        val page = client.history(profile, Metric.TEMPERATURE, 1791400000000, 1791500001000, 100)
        assertEquals(2, page.rawSize); assertEquals(1, page.items.size)
        val url = server.takeRequest().requestUrl!!
        assertEquals("100", url.queryParameter("offset")); assertEquals("100", url.queryParameter("limit")); assertEquals("2", url.queryParameter("sort"))
    }
    @Test fun authenticationErrorsAreClassifiedWithoutExposingAuthorization() = runBlocking {
        respond("""{"code":10403,"msg":"token expired"}""")
        try { client.properties(profile); fail() } catch (error: ApiFailure) { assertTrue(error.authentication); assertFalse(error.message!!.contains(profile.token)) }
    }
    @Test fun emptyCloudWindowsAndFinalPagesMayHaveNullLists() = runBlocking {
        respond("""{"code":0,"data":{"list":null,"total":0}}""")
        respond("""{"code":0,"data":{"list":null,"total":0}}""")
        val events = client.events(profile, 1791500000000, 1791500010000)
        val history = client.history(profile, Metric.TEMPERATURE, 1791500000000, 1791500010000, 100)
        assertEquals(0, events.rawSize); assertTrue(events.items.isEmpty())
        assertEquals(0, history.rawSize); assertTrue(history.items.isEmpty())
    }
    @Test fun cancellationStopsAnOutstandingRequest() = runBlocking {
        server.enqueue(MockResponse().setBody("""{"code":0,"data":[]}""").setBodyDelay(1, TimeUnit.SECONDS))
        try { withTimeout(100) { client.properties(profile) }; fail() } catch (_: TimeoutCancellationException) {}
        assertEquals(1, server.requestCount)
    }
}
