import 'dart:math' as math;
import 'package:latlong2/latlong.dart';

const _earthSemiMajorAxis = 6378245.0;
const _earthEccentricitySquared = 0.00669342162296594323;

/// Converts WGS-84 degrees to GCJ-02 for map display only.
///
/// Matches the reference Android CoordinateTransform.kt, including its bounds.
/// Coordinates outside those bounds are returned unchanged. Keep the original
/// WGS-84 values for storage, export, and subsequent calls to this function.
LatLng wgs84ToGcj02(double lat, double lon) {
  if (lon < 72.004 || lon > 137.8347 || lat < 0.8293 || lat > 55.8271) {
    return LatLng(lat, lon);
  }

  var latOffset = _transformLatitude(lon - 105.0, lat - 35.0);
  var lonOffset = _transformLongitude(lon - 105.0, lat - 35.0);
  final latRadians = lat / 180.0 * math.pi;
  final sinLat = math.sin(latRadians);
  final magic = 1 - _earthEccentricitySquared * sinLat * sinLat;
  final sqrtMagic = math.sqrt(magic);

  latOffset =
      latOffset *
      180.0 /
      ((_earthSemiMajorAxis * (1 - _earthEccentricitySquared)) /
          (magic * sqrtMagic) *
          math.pi);
  lonOffset =
      lonOffset *
      180.0 /
      (_earthSemiMajorAxis / sqrtMagic * math.cos(latRadians) * math.pi);

  return LatLng(lat + latOffset, lon + lonOffset);
}

double _transformLatitude(double x, double y) {
  var offset =
      -100.0 +
      2.0 * x +
      3.0 * y +
      0.2 * y * y +
      0.1 * x * y +
      0.2 * math.sqrt(x.abs());
  offset +=
      (20.0 * math.sin(6.0 * x * math.pi) +
          20.0 * math.sin(2.0 * x * math.pi)) *
      2.0 /
      3.0;
  offset +=
      (20.0 * math.sin(y * math.pi) + 40.0 * math.sin(y / 3.0 * math.pi)) *
      2.0 /
      3.0;
  offset +=
      (160.0 * math.sin(y / 12.0 * math.pi) +
          320.0 * math.sin(y * math.pi / 30.0)) *
      2.0 /
      3.0;
  return offset;
}

double _transformLongitude(double x, double y) {
  var offset =
      300.0 +
      x +
      2.0 * y +
      0.1 * x * x +
      0.1 * x * y +
      0.1 * math.sqrt(x.abs());
  offset +=
      (20.0 * math.sin(6.0 * x * math.pi) +
          20.0 * math.sin(2.0 * x * math.pi)) *
      2.0 /
      3.0;
  offset +=
      (20.0 * math.sin(x * math.pi) + 40.0 * math.sin(x / 3.0 * math.pi)) *
      2.0 /
      3.0;
  offset +=
      (150.0 * math.sin(x / 12.0 * math.pi) +
          300.0 * math.sin(x / 30.0 * math.pi)) *
      2.0 /
      3.0;
  return offset;
}
