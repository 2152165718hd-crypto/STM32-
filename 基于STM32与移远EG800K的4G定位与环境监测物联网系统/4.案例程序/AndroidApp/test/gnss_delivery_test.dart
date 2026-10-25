import 'dart:convert';
import 'dart:io';

import 'package:field_link/models.dart';
import 'package:flutter_test/flutter_test.dart';

void main() {
  final fixture = jsonDecode(
    File('test/fixtures/gnss_eg800k_1_1_2.json').readAsStringSync(),
  ) as Map<String, dynamic>;
  final rows = fixture['rows'] as List<dynamic>;
  final received = DateTime.fromMillisecondsSinceEpoch(
    fixture['received_at_ms'] as int,
    isUtc: true,
  );

  test('real repaired EG800K report exposes GNSS altitude and speed', () {
    final snapshot = Snapshot.fromApi(rows, {'status': 2}, now: received);
    expect(snapshot.locationSource, LocationSource.gnss);
    expect(snapshot.hasPosition, isTrue);
    expect(snapshot.coordinateSystem, 'WGS84');
    expect(snapshot.altitude, closeTo(129.7, 0.001));
    expect(snapshot.speed, closeTo(0.06, 0.001));
    expect(snapshot.trackPoint?.source, LocationSource.gnss);
    expect(
      snapshot.positionValidAt(received.add(const Duration(seconds: 6))),
      isFalse,
    );
  });

  test('cached cloud motion becomes unavailable after a no-fix report', () {
    final invalid = rows.map((row) => <String, dynamic>{
      ...row as Map<String, dynamic>,
      if (row['identifier'] == 'gnss_valid') 'value': 'false',
    }).toList();
    final snapshot = Snapshot.fromApi(invalid, {'status': 2}, now: received);
    expect(snapshot.altitude, isNull);
    expect(snapshot.speed, isNull);
  });
}
