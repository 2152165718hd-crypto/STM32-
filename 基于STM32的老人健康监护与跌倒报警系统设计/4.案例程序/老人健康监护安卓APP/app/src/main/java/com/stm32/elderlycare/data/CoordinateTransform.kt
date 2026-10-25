package com.stm32.elderlycare.data

import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.sin
import kotlin.math.sqrt

data class LatLng(val latitude: Double, val longitude: Double)

object CoordinateTransform {
    private const val PI = Math.PI
    private const val EARTH_SEMI_MAJOR_AXIS = 6378245.0
    private const val EARTH_ECCENTRICITY_SQUARED = 0.00669342162296594323

    fun isOutsideChina(latitude: Double, longitude: Double): Boolean {
        return longitude < 72.004 || longitude > 137.8347 ||
                latitude < 0.8293 || latitude > 55.8271
    }

    private fun transformLatitude(x: Double, y: Double): Double {
        var offset = -100.0 + 2.0 * x + 3.0 * y + 0.2 * y * y +
                0.1 * x * y + 0.2 * sqrt(abs(x))
        offset += (20.0 * sin(6.0 * x * PI) +
                20.0 * sin(2.0 * x * PI)) * 2.0 / 3.0
        offset += (20.0 * sin(y * PI) +
                40.0 * sin(y / 3.0 * PI)) * 2.0 / 3.0
        offset += (160.0 * sin(y / 12.0 * PI) +
                320.0 * sin(y * PI / 30.0)) * 2.0 / 3.0
        return offset
    }

    private fun transformLongitude(x: Double, y: Double): Double {
        var offset = 300.0 + x + 2.0 * y + 0.1 * x * x +
                0.1 * x * y + 0.1 * sqrt(abs(x))
        offset += (20.0 * sin(6.0 * x * PI) +
                20.0 * sin(2.0 * x * PI)) * 2.0 / 3.0
        offset += (20.0 * sin(x * PI) +
                40.0 * sin(x / 3.0 * PI)) * 2.0 / 3.0
        offset += (150.0 * sin(x / 12.0 * PI) +
                300.0 * sin(x / 30.0 * PI)) * 2.0 / 3.0
        return offset
    }

    fun wgs84ToGcj02(latitude: Double, longitude: Double): LatLng {
        if (isOutsideChina(latitude, longitude)) {
            return LatLng(latitude, longitude)
        }

        var latOffset = transformLatitude(longitude - 105.0, latitude - 35.0)
        var lonOffset = transformLongitude(longitude - 105.0, latitude - 35.0)
        val latRadians = latitude / 180.0 * PI
        val sinLat = sin(latRadians)
        val magic = 1 - EARTH_ECCENTRICITY_SQUARED * sinLat * sinLat
        val sqrtMagic = sqrt(magic)

        latOffset = latOffset * 180.0 /
                ((EARTH_SEMI_MAJOR_AXIS * (1 - EARTH_ECCENTRICITY_SQUARED)) /
                        (magic * sqrtMagic) * PI)
        lonOffset = lonOffset * 180.0 /
                (EARTH_SEMI_MAJOR_AXIS / sqrtMagic * cos(latRadians) * PI)

        return LatLng(latitude + latOffset, longitude + lonOffset)
    }
}
