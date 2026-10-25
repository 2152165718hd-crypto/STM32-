package com.stm32.elderlycare.data

import com.stm32.elderlycare.BuildConfig
import com.stm32.elderlycare.model.DeviceSnapshot
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONArray
import org.json.JSONObject
import java.net.URLEncoder
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.TimeUnit
import kotlin.math.abs

class OneNetApi(
    private val baseUrl: String = BuildConfig.ONENET_BASE_URL,
    private val productId: String = BuildConfig.ONENET_PRODUCT_ID,
    private val deviceName: String = BuildConfig.ONENET_DEVICE_NAME,
    private val authorization: String = BuildConfig.ONENET_AUTHORIZATION,
    private val deviceTimeoutMs: Long = BuildConfig.ONENET_DEVICE_TIMEOUT_MS
) {
    private val client = OkHttpClient.Builder()
        .connectTimeout(2, TimeUnit.SECONDS)
        .readTimeout(3, TimeUnit.SECONDS)
        .callTimeout(4, TimeUnit.SECONDS)
        .retryOnConnectionFailure(true)
        .build()

    private val jsonMediaType = "application/json; charset=utf-8".toMediaType()

    suspend fun queryDeviceProperty(): DeviceSnapshot = withContext(Dispatchers.IO) {
        val encodedProductId = URLEncoder.encode(productId, "UTF-8")
        val encodedDeviceName = URLEncoder.encode(deviceName, "UTF-8")
        val url = "$baseUrl/thingmodel/query-device-property?product_id=$encodedProductId&device_name=$encodedDeviceName"

        val request = Request.Builder()
            .url(url)
            .get()
            .addHeader("authorization", authorization)
            .addHeader("content-type", "application/json")
            .addHeader("cache-control", "no-cache")
            .build()

        client.newCall(request).execute().use { response ->
            val bodyString = response.body?.string() ?: ""
            if (!response.isSuccessful) {
                throw OneNetHttpException(response.code, "HTTP ${response.code}: $bodyString")
            }

            val json = JSONObject(bodyString)
            val code = json.optInt("code", -1)
            if (code != 0 && code != 200) {
                val msg = json.optString("msg").ifBlank { json.optString("message", "OneNET error $code") }
                throw IllegalStateException(msg)
            }

            val propertyMap = mutableMapOf<String, Any?>()
            var latestTimeMs = 0L
            var latestTimeStr = ""

            fun processItem(identifier: String, value: Any?, time: Any?) {
                if (identifier.isBlank()) return
                propertyMap[identifier] = value
                val itemTimeMs = parseTimeMs(time)
                if (itemTimeMs > latestTimeMs) {
                    latestTimeMs = itemTimeMs
                    latestTimeStr = time?.toString().orEmpty()
                }
            }

            val dataObj = json.opt("data")
            when (dataObj) {
                is JSONArray -> {
                    for (i in 0 until dataObj.length()) {
                        val item = dataObj.optJSONObject(i) ?: continue
                        val id = item.optString("identifier").ifBlank {
                            item.optString("id").ifBlank { item.optString("name") }
                        }
                        val value = item.opt("value") ?: item.opt("current_value") ?: item.opt("last_value")
                        val time = item.opt("time") ?: item.opt("update_time")
                        processItem(id, value, time)
                    }
                }
                is JSONObject -> {
                    val list = dataObj.optJSONArray("list") ?: dataObj.optJSONArray("data")
                    if (list != null) {
                        for (i in 0 until list.length()) {
                            val item = list.optJSONObject(i) ?: continue
                            val id = item.optString("identifier").ifBlank { item.optString("id") }
                            val value = item.opt("value") ?: item.opt("current_value")
                            val time = item.opt("time")
                            processItem(id, value, time)
                        }
                    } else {
                        val params = dataObj.optJSONObject("params") ?: dataObj
                        val keys = params.keys()
                        while (keys.hasNext()) {
                            val k = keys.next()
                            val item = params.opt(k)
                            if (item is JSONObject) {
                                val value = item.opt("value") ?: item.opt("current_value")
                                val time = item.opt("time")
                                processItem(k, value, time)
                            } else {
                                processItem(k, item, null)
                            }
                        }
                    }
                }
            }

            val hr = normalizeInt(propertyMap["heart_rate"])
            val spo2 = normalizeInt(propertyMap["spo2"])
            val stepCount = normalizeInt(propertyMap["step_count"])
            val fallAlarm = normalizeBoolean(propertyMap["fall_alarm"])
            val gpsValid = normalizeOptionalBoolean(propertyMap["gps_valid"])
            val hrMax = normalizeInt(propertyMap["hr_max"])
            val spo2Min = normalizeInt(propertyMap["spo2_min"])
            val reportSeq = normalizeInt(propertyMap["report_seq"])
            val alarmSeq = normalizeInt(propertyMap["alarm_seq"])
            val alarmFlags = normalizeInt(propertyMap["alarm_flags"])
            val lon = normalizeCoordinate(propertyMap["longitude"])
            val lat = normalizeCoordinate(propertyMap["latitude"])

            val lonText = propertyMap["longitude"]?.toString() ?: "--"
            val latText = propertyMap["latitude"]?.toString() ?: "--"
            val isOnline = latestTimeMs > 0L && (System.currentTimeMillis() - latestTimeMs <= deviceTimeoutMs)
            val dataAgeMs = if (latestTimeMs > 0L) (System.currentTimeMillis() - latestTimeMs).coerceAtLeast(0L) else 0L
            val updatedText = formatTime(latestTimeMs)

            DeviceSnapshot(
                heartRate = hr,
                spo2 = spo2,
                stepCount = stepCount,
                fallAlarm = fallAlarm,
                gpsValid = gpsValid,
                hrMax = hrMax,
                spo2Min = spo2Min,
                reportSeq = reportSeq,
                alarmSeq = alarmSeq,
                alarmFlags = alarmFlags,
                dataAgeMs = dataAgeMs,
                longitude = lon,
                latitude = lat,
                longitudeText = if (lon != null) String.format(Locale.US, "%.6f", lon) else lonText,
                latitudeText = if (lat != null) String.format(Locale.US, "%.6f", lat) else latText,
                updatedAtRaw = latestTimeStr,
                updatedAtMs = latestTimeMs,
                updatedAtText = updatedText,
                deviceOnline = isOnline,
                rawProperties = propertyMap
            )
        }
    }

    suspend fun setDeviceProperty(params: Map<String, Any>): Unit = withContext(Dispatchers.IO) {
        val url = "$baseUrl/thingmodel/set-device-property"
        val root = JSONObject().apply {
            put("product_id", productId)
            put("device_name", deviceName)
            val pObj = JSONObject()
            params.forEach { (k, v) -> pObj.put(k, v) }
            put("params", pObj)
        }

        val request = Request.Builder()
            .url(url)
            .post(root.toString().toRequestBody(jsonMediaType))
            .addHeader("authorization", authorization)
            .addHeader("content-type", "application/json")
            .build()

        client.newCall(request).execute().use { response ->
            val bodyString = response.body?.string() ?: ""
            if (!response.isSuccessful) {
                throw OneNetHttpException(response.code, "HTTP ${response.code}: $bodyString")
            }
            val json = JSONObject(bodyString)
            val code = json.optInt("code", -1)
            if (code != 0 && code != 200) {
                val msg = json.optString("msg").ifBlank { json.optString("message", "设置失败: $code") }
                throw IllegalStateException(msg)
            }
        }
    }

    private fun normalizeInt(value: Any?): Int? {
        if (value == null) return null
        return when (value) {
            is Number -> value.toInt()
            is String -> value.toDoubleOrNull()?.toInt()
            else -> null
        }
    }

    private fun normalizeCoordinate(value: Any?): Double? {
        if (value == null) return null
        val s = value.toString().trim()
        if (s.isEmpty() || s.contains("--")) return null
        val d = s.toDoubleOrNull() ?: return null
        if (abs(d) < 0.0001 || d < -180.0 || d > 180.0) return null
        return d
    }

    private fun normalizeOptionalBoolean(value: Any?): Boolean? {
        if (value == null) return null
        return when (value) {
            is Boolean -> value
            is Number -> value.toInt() != 0
            is String -> {
                val lower = value.trim().lowercase()
                when (lower) {
                    "1", "true", "on", "报警", "当前定位有效" -> true
                    "0", "false", "off", "正常", "无当前定位" -> false
                    else -> null
                }
            }
            else -> null
        }
    }

    private fun normalizeBoolean(value: Any?): Boolean {
        return normalizeOptionalBoolean(value) == true
    }

    private fun parseTimeMs(input: Any?): Long {
        if (input == null) return 0L
        if (input is Number) {
            val v = input.toLong()
            return if (v > 9999999999L) v else v * 1000L
        }
        val s = input.toString().trim()
        val num = s.toLongOrNull()
        if (num != null) {
            return if (num > 9999999999L) num else num * 1000L
        }
        return try {
            val df = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.getDefault())
            df.parse(s)?.time ?: 0L
        } catch (_: Exception) {
            0L
        }
    }

    private fun formatTime(timeMs: Long): String {
        if (timeMs <= 0L) return "--"
        val df = SimpleDateFormat("MM-dd HH:mm:ss", Locale.getDefault())
        return df.format(Date(timeMs))
    }
}

class OneNetHttpException(
    val statusCode: Int,
    message: String
) : IllegalStateException(message)
