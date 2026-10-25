import 'package:field_link/coordinate_transform.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  // Fixed outputs from running the reference CoordinateTransform.kt on the JVM.
  const fixtures = [
    ('Beijing', 39.9042, 116.4074, 39.90560334316507, 116.41364225378803),
    ('Shanghai', 31.2304, 121.4737, 31.22845773757727, 121.47822305927693),
    ('west boundary', 35.0, 72.004, 34.99852623006779, 72.00803606570071),
    ('east boundary', 35.0, 137.8347, 34.99959422816395, 137.83969288076753),
    ('south boundary', 0.8293, 105.0, 0.8301174119407742, 105.0020812059143),
    ('north boundary', 55.8271, 105.0, 55.82851008999836, 105.00545145821641),
  ];

  for (final (name, lat, lon, expectedLat, expectedLon) in fixtures) {
    test('$name matches the Kotlin GCJ-02 result within 1e-9 degrees', () {
      final result = wgs84ToGcj02(lat, lon);
      expect(result.latitude, closeTo(expectedLat, 1e-9));
      expect(result.longitude, closeTo(expectedLon, 1e-9));
    });
  }

  test('coordinates outside the reference bounds are returned unchanged', () {
    const points = [
      (51.5074, -0.1278),
      (-33.8688, 151.2093),
      (0.0, 0.0),
      (35.0, 72.0039999),
      (35.0, 137.8347001),
      (0.8292999, 105.0),
      (55.8271001, 105.0),
    ];
    for (final (lat, lon) in points) {
      final result = wgs84ToGcj02(lat, lon);
      expect(result.latitude, lat);
      expect(result.longitude, lon);
    }
  });
}
