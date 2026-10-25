package com.don1ng.environmentmonitor.domain

import org.json.JSONObject
import java.math.BigDecimal
import java.net.URLDecoder

sealed interface WireValue {
    fun jsonValue(): Any
    fun matches(value: PropertyValue?): Boolean
    data class NumberValue(val value: BigDecimal) : WireValue {
        override fun jsonValue(): Any = value
        override fun matches(value: PropertyValue?): Boolean = value?.number?.compareTo(this.value) == 0
    }
    data class BooleanValue(val value: Boolean) : WireValue {
        override fun jsonValue(): Any = value
        override fun matches(value: PropertyValue?): Boolean = value?.boolean == this.value
    }
}

data class DeviceConfig(val values: Map<String, PropertyValue>) {
    companion object { fun from(snapshot: DeviceSnapshot) = DeviceConfig(snapshot.properties.filterKeys { ThingModel.properties[it]?.writable == true }) }
}

object ConfigValidator {
    fun validate(edited: Map<String, String>, base: DeviceConfig): Map<String, WireValue> {
        require(edited.isNotEmpty()) { "请先修改一项参数" }
        val result = edited.mapValues { (id, text) ->
            val spec = ThingModel.properties[id]
            require(spec?.writable == true) { "不能修改此属性：$id" }
            val trimmed = text.trim()
            if (spec!!.type == ValueType.BOOLEAN) {
                require(trimmed == "true" || trimmed == "false") { "${spec.title}必须为开或关" }
                WireValue.BooleanValue(trimmed == "true")
            } else {
                val value = trimmed.toBigDecimalOrNull() ?: throw IllegalArgumentException("${spec.title}请输入有效数值")
                val scale = value.stripTrailingZeros().scale()
                require(scale <= if (spec.type == ValueType.DECIMAL) 2 else 0) { "${spec.title}${if (spec.type == ValueType.DECIMAL) "最多保留两位小数" else "必须为整数"}" }
                require(value >= spec.min!! && value <= spec.max!!) { "${spec.title}范围 ${spec.min}～${spec.max}" }
                WireValue.NumberValue(value.stripTrailingZeros().let { if (it.scale() < 0) it.setScale(0) else it })
            }
        }
        fun number(id: String) = (result[id] as? WireValue.NumberValue)?.value ?: base.values[id]?.number ?: throw IllegalArgumentException("尚未获取完整设备参数，请先刷新")
        Metric.entries.filter { it.lowId in edited || it.highId in edited }.forEach { m -> require(number(m.lowId) < number(m.highId)) { "${m.title}下限必须小于上限" } }
        if ("sample_seconds" in edited || "record_seconds" in edited) require(number("record_seconds") >= number("sample_seconds")) { "记录周期不得短于采集周期" }
        require(toJson(result).toString().toByteArray().size <= 480) { "本批参数过长，请分组保存" }
        return result
    }
    fun toJson(params: Map<String, WireValue>): JSONObject = JSONObject().apply { params.forEach { (id, value) -> put(id, value.jsonValue()) } }
}

enum class Confirmation { WAITING, SAVED, STORAGE_FAULT }
fun confirmConfiguration(before: DeviceSnapshot, after: DeviceSnapshot, params: Map<String, WireValue>, now: Long): Confirmation {
    val matching = params.all { (id, desired) -> desired.matches(after.properties[id]) && (after.properties[id]?.time ?: 0) > (before.properties[id]?.time ?: 0) }
    val statusNew = listOf("config_pending", "storage_fault").all { id -> after.properties[id]?.fresh(now, after.freshnessMs) == true && (after.properties[id]?.time ?: 0) > (before.properties[id]?.time ?: 0) }
    if (!matching || !statusNew) return Confirmation.WAITING
    if (after.bool("storage_fault") == true) return Confirmation.STORAGE_FAULT
    return if (after.bool("config_pending") == false) Confirmation.SAVED else Confirmation.WAITING
}

object ConnectionValidator {
    fun validate(profile: ConnectionProfile, now: Long = System.currentTimeMillis()) {
        require(profile.productId.matches(Regex("[A-Za-z0-9_-]{1,64}"))) { "产品 ID 格式不正确" }
        require(profile.deviceName.isNotBlank() && profile.deviceName.length <= 64 && profile.deviceName.none { it == '/' || it.isISOControl() }) { "设备名称格式不正确" }
        require(profile.token.isNotBlank() && profile.token.length <= 4096 && profile.token.none { it.isISOControl() }) { "请输入单行 Authorization Token" }
        val parts = profile.token.split('&').associate { part ->
            val pair = part.split('=', limit = 2)
            require(pair.size == 2) { "Token 格式不正确" }
            pair[0] to URLDecoder.decode(pair[1], "UTF-8")
        }
        require(parts["version"] in setOf("2018-10-31", "2022-05-01")) { "Token 版本不支持" }
        val expiry = parts["et"]?.toLongOrNull() ?: throw IllegalArgumentException("Token 缺少有效期限")
        require(expiry > now / 1000) { "Token 已过期，请重新生成" }
        require(parts["method"] in setOf("md5", "sha1", "sha256") && !parts["sign"].isNullOrBlank()) { "Token 签名信息不完整" }
        val resource = parts["res"] ?: ""
        require(resource == "products/${profile.productId}/devices/${profile.deviceName}" || resource == "products/${profile.productId}" || resource.matches(Regex("userid/\\d+"))) { "Token 与产品或设备不匹配" }
    }
}
