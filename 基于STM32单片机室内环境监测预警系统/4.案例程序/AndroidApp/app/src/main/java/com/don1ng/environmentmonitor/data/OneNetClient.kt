package com.don1ng.environmentmonitor.data

import com.don1ng.environmentmonitor.domain.*
import kotlinx.coroutines.suspendCancellableCoroutine
import okhttp3.Call
import okhttp3.Callback
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import okhttp3.Response
import org.json.JSONObject
import org.json.JSONArray
import java.io.IOException
import java.util.concurrent.TimeUnit
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException

class ApiFailure(message: String, val authentication: Boolean = false, val uncertain: Boolean = false) : Exception(message)
data class ServiceReceipt(val traceId: String, val deviceCode: Int? = null, val result: Boolean? = null)
data class DataPage<T>(val items: List<T>, val rawSize: Int)

class OneNetClient(
    private val base: HttpUrl = API_BASE.toHttpUrl(),
    private val http: OkHttpClient = OkHttpClient.Builder().connectTimeout(10, TimeUnit.SECONDS).readTimeout(15, TimeUnit.SECONDS).callTimeout(20, TimeUnit.SECONDS).retryOnConnectionFailure(false).build()
) {
    private fun url(path: String, params: Map<String, String>) = base.newBuilder().addPathSegments(path.trimStart('/')).apply { params.forEach { (k, v) -> addQueryParameter(k, v) } }.build()
    private fun device(profile: ConnectionProfile) = mapOf("product_id" to profile.productId, "device_name" to profile.deviceName)

    private suspend fun request(profile: ConnectionProfile, path: String, query: Map<String, String> = emptyMap(), body: JSONObject? = null): JSONObject {
        val request = Request.Builder().url(url(path, query)).header("Authorization", profile.token).apply {
            if (body != null) post(body.toString().toRequestBody("application/json; charset=utf-8".toMediaType()))
        }.build()
        return suspendCancellableCoroutine { continuation ->
            val call = http.newCall(request)
            continuation.invokeOnCancellation { call.cancel() }
            call.enqueue(object : Callback {
                override fun onFailure(call: Call, e: IOException) {
                    if (continuation.isActive) continuation.resumeWithException(ApiFailure(if (body != null) "结果未确认，请刷新设备状态；请求不会自动重发" else "网络连接失败，请检查网络后重试", uncertain = body != null))
                }
                override fun onResponse(call: Call, response: Response) {
                    response.use {
                        try {
                            if (!response.isSuccessful) throw ApiFailure("云端请求失败（HTTP ${response.code}）", response.code in setOf(401, 403), body != null && response.code >= 500)
                            val obj = JSONObject(response.body?.string() ?: throw ApiFailure("云端返回为空", uncertain = body != null))
                            val code = obj.optInt("code", -1)
                            if (code != 0) {
                                val message = obj.optString("msg", "云端请求失败").replace(profile.token, "[凭据]").take(160)
                                val auth = code in setOf(401, 403, 10401, 10403) || listOf("token", "auth", "鉴权", "签名", "权限", "access denied").any { message.contains(it, true) }
                                throw ApiFailure("$message（$code）", auth, body != null && (message.contains("timeout", true) || message.contains("超时")))
                            }
                            if (continuation.isActive) continuation.resume(obj)
                        } catch (e: Exception) {
                            if (continuation.isActive) continuation.resumeWithException(if (e is ApiFailure) e else ApiFailure("云端数据格式异常", uncertain = body != null))
                        }
                    }
                }
            })
        }
    }
    private fun rows(response: JSONObject): JSONArray {
        val data = response.optJSONObject("data") ?: throw ApiFailure("云端记录格式异常，请稍后刷新")
        // OneNET returns list:null for empty windows and the page after the last record.
        if (data.isNull("list")) return JSONArray()
        return data.optJSONArray("list") ?: throw ApiFailure("云端记录格式异常，请稍后刷新")
    }
    suspend fun properties(profile: ConnectionProfile): Map<String, PropertyValue> {
        val response = request(profile, "thingmodel/query-device-property", device(profile))
        val values = response.optJSONArray("data") ?: if (response.isNull("data")) JSONArray() else throw ApiFailure("云端属性格式异常，请稍后刷新")
        return Protocol.properties(values)
    }
    suspend fun online(profile: ConnectionProfile): Boolean {
        return when (request(profile, "device/detail", device(profile)).optJSONObject("data")?.optInt("status", -1)) {
            1 -> true
            0 -> false
            else -> throw ApiFailure("云端尚未提供设备在线状态，请稍后刷新")
        }
    }
    suspend fun events(profile: ConnectionProfile, start: Long, end: Long, offset: Int = 0, limit: Int = 100): DataPage<AlarmEvent> {
        val rows = rows(request(profile, "device/event-log", device(profile) + mapOf("start_time" to start.toString(), "end_time" to end.toString(), "offset" to offset.toString(), "limit" to limit.toString())))
        return DataPage(Protocol.events(rows), rows.length())
    }
    suspend fun history(profile: ConnectionProfile, metric: Metric, start: Long, end: Long, offset: Int): DataPage<HistoryPoint> {
        val rows = rows(request(profile, "thingmodel/query-device-property-history", device(profile) + mapOf("identifier" to metric.id, "start_time" to start.toString(), "end_time" to end.toString(), "offset" to offset.toString(), "limit" to "100", "sort" to "2")))
        return DataPage(Protocol.history(metric, rows), rows.length())
    }

    suspend fun setProperties(profile: ConnectionProfile, params: Map<String, WireValue>) {
        val body = JSONObject().put("product_id", profile.productId).put("device_name", profile.deviceName).put("params", ConfigValidator.toJson(params))
        val response = request(profile, "thingmodel/set-device-property", body = body)
        val result = response.optJSONObject("data") ?: throw ApiFailure("结果未确认：尚未收到设备回复", uncertain = true)
        if (result.optInt("code", -1) != 200) throw ApiFailure("设备拒绝本批参数（${result.optInt("code", -1)}）：${result.optString("msg", "参数无效").take(100)}")
    }
    suspend fun mute(profile: ConnectionProfile, muted: Boolean): ServiceReceipt {
        val body = JSONObject().put("product_id", profile.productId).put("device_name", profile.deviceName).put("identifier", "set_mute").put("params", JSONObject().put("muted", muted))
        val response = request(profile, "thingmodel/call-service", body = body)
        val data = response.optJSONObject("data")
        return ServiceReceipt(response.optString("request_id"), data?.takeIf { it.has("code") }?.optInt("code"), data?.optJSONObject("data")?.nullableBoolean("result") ?: data?.nullableBoolean("result"))
    }
    suspend fun serviceResult(profile: ConnectionProfile, trace: String): ServiceReceipt {
        require(trace.isNotBlank())
        val data = request(profile, "device/service-log", mapOf("trace_id" to trace)).getJSONObject("data")
        val output = runCatching { JSONObject(data.optString("response_body", "{}")) }.getOrNull()
        return ServiceReceipt(trace, data.optInt("code", 0), output?.optJSONObject("data")?.nullableBoolean("result") ?: output?.nullableBoolean("result"))
    }
}

private fun JSONObject.nullableBoolean(id: String): Boolean? = if (has(id) && !isNull(id)) when (opt(id)?.toString()) { "true" -> true; "false" -> false; else -> null } else null
