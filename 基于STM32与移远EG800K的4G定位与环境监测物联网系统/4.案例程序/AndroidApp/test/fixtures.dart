import 'package:field_link/models.dart';

Snapshot snapshotFixture(DateTime time) => Snapshot(
  {
    for (final entry in <String, dynamic>{
      'temperature': 24.5,
      'humidity': 60.0,
      'latitude': 31.23,
      'longitude': 121.47,
      'altitude': 12.0,
      'speed': 0.0,
      'sensor_valid': true,
      'gnss_valid': true,
      'report_interval': 2,
      'network_registered': true,
      'mqtt_connected': true,
      'csq': 20,
    }.entries)
      entry.key: PropertyValue(entry.value, time),
  },
  2,
  time,
);
