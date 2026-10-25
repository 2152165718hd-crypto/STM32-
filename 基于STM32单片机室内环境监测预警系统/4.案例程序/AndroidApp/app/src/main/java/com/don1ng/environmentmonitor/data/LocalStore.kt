package com.don1ng.environmentmonitor.data

import android.content.ContentValues
import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import com.don1ng.environmentmonitor.domain.*
import org.json.JSONArray
import org.json.JSONObject
import java.security.KeyStore
import java.security.MessageDigest
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

class CredentialStore(context: Context, preferenceName: String = "connection_secure") {
    private val prefs = context.getSharedPreferences(preferenceName, Context.MODE_PRIVATE)
    private val keyAlias = "environment_connection_v1"
    private fun key(): SecretKey {
        val store = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        (store.getKey(keyAlias, null) as? SecretKey)?.let { return it }
        return KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore").apply {
            init(KeyGenParameterSpec.Builder(keyAlias, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT).setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setRandomizedEncryptionRequired(true).build())
        }.generateKey()
    }
    fun save(profile: ConnectionProfile) = save(profile, null)
    private fun save(profile: ConnectionProfile, bundledRevision: String?) {
        val cipher = Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.ENCRYPT_MODE, key()) }
        val encrypted = cipher.doFinal(profile.toJson().toByteArray(Charsets.UTF_8))
        val editor = prefs.edit().putString("iv", Base64.encodeToString(cipher.iv, Base64.NO_WRAP)).putString("cipher", Base64.encodeToString(encrypted, Base64.NO_WRAP))
        if (bundledRevision != null) editor.putString("bundled_revision", bundledRevision)
        check(editor.commit()) { "连接配置保存失败" }
    }
    fun loadWithBundledProfile(profile: ConnectionProfile): ConnectionProfile? {
        val revision = Base64.encodeToString(MessageDigest.getInstance("SHA-256").digest(profile.toJson().toByteArray(Charsets.UTF_8)), Base64.NO_WRAP)
        // A changed APK profile replaces old credentials once, including an upgrade from the import-only app.
        if (prefs.getString("bundled_revision", null) != revision) save(profile, revision)
        return load()
    }
    fun load(): ConnectionProfile? {
        val encrypted = prefs.getString("cipher", null) ?: return null
        return runCatching {
            val cipher = Cipher.getInstance("AES/GCM/NoPadding").apply { init(Cipher.DECRYPT_MODE, key(), GCMParameterSpec(128, Base64.decode(prefs.getString("iv", ""), Base64.NO_WRAP))) }
            ConnectionProfile.fromJson(String(cipher.doFinal(Base64.decode(encrypted, Base64.NO_WRAP)), Charsets.UTF_8))
        }.getOrNull()
    }
    fun clear() { check(prefs.edit().remove("iv").remove("cipher").commit()) { "连接配置清除失败" } }
}

class LocalStore(context: Context, databaseName: String = "environment.db") : SQLiteOpenHelper(context, databaseName, null, 1) {
    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL("CREATE TABLE snapshots(device TEXT PRIMARY KEY, json TEXT NOT NULL)")
        db.execSQL("CREATE TABLE history(device TEXT NOT NULL, metric TEXT NOT NULL, time INTEGER NOT NULL, value TEXT NOT NULL, PRIMARY KEY(device,metric,time))")
        db.execSQL("CREATE TABLE events(device TEXT NOT NULL, fingerprint TEXT NOT NULL, identifier TEXT NOT NULL, time INTEGER NOT NULL, mask INTEGER NOT NULL, high_mask INTEGER NOT NULL, level INTEGER NOT NULL, fault INTEGER NOT NULL, time_valid INTEGER NOT NULL, source TEXT NOT NULL, notified INTEGER NOT NULL DEFAULT 0, PRIMARY KEY(device,fingerprint))")
        db.execSQL("CREATE INDEX events_time ON events(device,time DESC)")
    }
    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) = Unit
    fun saveSnapshot(device: String, snapshot: DeviceSnapshot) {
        val properties = JSONArray().apply { snapshot.properties.values.forEach { put(JSONObject().put("identifier", it.id).put("value", it.raw).put("time", it.time)) } }
        val json = JSONObject().put("properties", properties).put("online", snapshot.online ?: JSONObject.NULL).put("online_at", snapshot.onlineCheckedAt).put("fetched_at", snapshot.fetchedAt)
        writableDatabase.insertWithOnConflict("snapshots", null, ContentValues().apply { put("device", device); put("json", json.toString()) }, SQLiteDatabase.CONFLICT_REPLACE)
        val points = Metric.entries.mapNotNull { m -> snapshot.properties[m.id]?.let { p -> p.number?.takeIf { snapshot.reading(m, snapshot.fetchedAt).quality == ReadingQuality.LIVE }?.let { HistoryPoint(m, p.time, it) } } }
        saveHistory(device, points)
    }
    fun snapshot(device: String): DeviceSnapshot? = readableDatabase.rawQuery("SELECT json FROM snapshots WHERE device=?", arrayOf(device)).use { c ->
        if (!c.moveToFirst()) return@use null
        runCatching {
            val obj = JSONObject(c.getString(0))
            DeviceSnapshot(Protocol.properties(obj.getJSONArray("properties")), if (obj.isNull("online")) null else obj.getBoolean("online"), obj.getLong("online_at"), obj.getLong("fetched_at"))
        }.getOrNull()
    }
    fun saveHistory(device: String, points: List<HistoryPoint>) {
        if (points.isEmpty()) return
        val db = writableDatabase
        db.beginTransaction()
        try {
            points.forEach { p -> db.insertWithOnConflict("history", null, ContentValues().apply { put("device", device); put("metric", p.metric.id); put("time", p.time); put("value", p.value.toPlainString()) }, SQLiteDatabase.CONFLICT_REPLACE) }
            db.setTransactionSuccessful()
        } finally { db.endTransaction() }
    }
    fun history(device: String, metric: Metric, start: Long, end: Long): List<HistoryPoint> = readableDatabase.rawQuery("SELECT time,value FROM history WHERE device=? AND metric=? AND time>=? AND time<=? ORDER BY time", arrayOf(device, metric.id, start.toString(), end.toString())).use { c ->
        buildList { while (c.moveToNext()) c.getString(1).toBigDecimalOrNull()?.let { add(HistoryPoint(metric, c.getLong(0), it)) } }
    }
    fun insertEvent(device: String, event: AlarmEvent): Boolean {
        if (event.source == "cloud") writableDatabase.delete("events", "device=? AND source='state' AND mask=? AND high_mask=? AND level=? AND time BETWEEN ? AND ?", arrayOf(device, event.alarm.mask.toString(), event.alarm.highMask.toString(), event.alarm.level.toString(), (event.time - 15_000).toString(), (event.time + 15_000).toString()))
        return writableDatabase.insertWithOnConflict("events", null, ContentValues().apply {
        put("device", device); put("fingerprint", event.fingerprint); put("identifier", event.identifier); put("time", event.time); put("mask", event.alarm.mask); put("high_mask", event.alarm.highMask); put("level", event.alarm.level); put("fault", event.alarm.faultMask); put("time_valid", if (event.timeValid) 1 else 0); put("source", event.source)
        }, SQLiteDatabase.CONFLICT_IGNORE) != -1L
    }
    fun eventNotified(device: String, fingerprint: String): Boolean = readableDatabase.rawQuery("SELECT notified FROM events WHERE device=? AND fingerprint=?", arrayOf(device, fingerprint)).use { it.moveToFirst() && it.getInt(0) != 0 }
    fun markNotified(device: String, fingerprint: String): Boolean {
        return writableDatabase.update("events", ContentValues().apply { put("notified", 1) }, "device=? AND fingerprint=? AND notified=0", arrayOf(device, fingerprint)) == 1
    }
    fun events(device: String, start: Long = 0, end: Long = Long.MAX_VALUE): List<AlarmEvent> = readableDatabase.rawQuery("SELECT identifier,time,mask,high_mask,level,fault,time_valid,source FROM events WHERE device=? AND time>=? AND time<=? ORDER BY time DESC LIMIT 500", arrayOf(device, start.toString(), end.toString())).use { c ->
        buildList { while (c.moveToNext()) add(AlarmEvent(c.getString(0), c.getLong(1), AlarmState(c.getInt(2), c.getInt(3), c.getInt(4), c.getInt(5)), c.getInt(6) != 0, c.getString(7))) }
    }
    fun prune(now: Long) {
        val cutoff = (now - 7 * 86_400_000L).toString()
        writableDatabase.delete("history", "time<?", arrayOf(cutoff))
        writableDatabase.delete("events", "time<?", arrayOf(cutoff))
    }
}
