import 'dart:convert';
import 'dart:io';
import 'package:field_link/data.dart';
import 'package:field_link/models.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:sqflite_common_ffi/sqflite_ffi.dart';
import 'fixtures.dart';

Snapshot locationSnapshot(
  DateTime time, {
  int source = 2,
  bool valid = true,
  int age = 0,
  double accuracy = -1,
  String coordinateSystem = 'WGS84',
  DateTime? reported,
}) => Snapshot(
  {
    ...snapshotFixture(time).properties,
    'location': PropertyValue(
      jsonEncode({
        'latitude': 31.23,
        'longitude': 121.47,
        'valid': valid,
        'source': source,
        'accuracy_m': accuracy,
        'accuracy_estimated': accuracy > 0,
        'sampled_at': time.toUtc().toIso8601String(),
        'age_s': age,
        'max_age_s': 3600,
        'sequence': 123,
        'coordinate_system': coordinateSystem,
      }),
      reported ?? time,
    ),
  },
  2,
  reported ?? time,
);

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  final now = DateTime.utc(2026, 10, 3);
  test('new invalid location never revives retained GNSS properties', () {
    final s = locationSnapshot(now, valid: false);
    expect(s.hasPosition, isFalse);
    expect(s.latitude, isNull);
    expect(s.lastLatitude, 31.23);
    expect(s.trackPoint, isNull);
    expect(s.altitude, isNull);
    final malformed = Snapshot(
      {
        ...snapshotFixture(now).properties,
        'location': PropertyValue('bad json', now),
      },
      2,
      now,
    );
    expect(malformed.hasPosition, isFalse);
  });
  test('TTL is source bounded and ages even when cloud valid stays true', () {
    expect(
      locationSnapshot(
        now,
        source: 1,
      ).positionValidAt(now.add(const Duration(seconds: 6))),
      isFalse,
    );
    expect(
      locationSnapshot(
        now,
        source: 2,
      ).positionValidAt(now.add(const Duration(seconds: 120))),
      isTrue,
    );
    expect(
      locationSnapshot(
        now,
        source: 2,
      ).positionValidAt(now.add(const Duration(seconds: 121))),
      isFalse,
    );
    expect(
      locationSnapshot(
        now,
        source: 3,
      ).positionValidAt(now.add(const Duration(seconds: 91))),
      isFalse,
    );
    expect(locationSnapshot(now, age: 121).hasPosition, isFalse);
    expect(
      locationSnapshot(now, coordinateSystem: 'GCJ02').hasPosition,
      isFalse,
    );
    expect(
      snapshotFixture(now).positionValidAt(now.add(const Duration(seconds: 6))),
      isFalse,
    );
    expect(locationSnapshot(now, source: 0).hasPosition, isFalse);
  });
  test(
    'coarse unknown accuracy is preserved; repeated uploads retain sample time',
    () {
      final s = locationSnapshot(
        now,
        reported: now.add(const Duration(seconds: 2)),
      );
      expect(s.hasPosition, isTrue);
      expect(s.positionAccuracy, isNull);
      expect(s.trackPoint!.time.toUtc(), now);
      expect(s.trackPoint!.source, LocationSource.wifi);
      expect(s.speed, isNull);
      expect(
        s.positionAgeAt(now.add(const Duration(seconds: 10)))!.inSeconds,
        10,
      );
      final known = locationSnapshot(now, source: 3, accuracy: 700);
      expect(known.positionAccuracy, 700);
      expect(known.accuracyEstimated, isTrue);
    },
  );
  test(
    'track switches and outages split paths; CSV includes measured metadata',
    () {
      final points = [
        TrackPoint(now, 31, 121),
        TrackPoint(now.add(const Duration(seconds: 1)), 31, 121),
        TrackPoint(
          now.add(const Duration(seconds: 2)),
          31,
          121,
          source: LocationSource.wifi,
        ),
        TrackPoint(
          now.add(const Duration(seconds: 130)),
          31,
          121,
          source: LocationSource.wifi,
        ),
      ];
      expect(trackSegments(points).map((s) => s.length), [2, 1, 1]);
      final csv = trackCsv(points);
      expect(csv, contains('坐标系,序号'));
      expect(csv, contains('Wi-Fi,,false,WGS84'));
      final joined = historyCsv(Metric.temperature, [
        DataPoint(now, 25),
      ], points);
      expect(joined, contains('GPS / 北斗'));
      expect(joined, contains('定位采样时间UTC'));
    },
  );
  test(
    'SQLite v1 migrates real history and deduplicates new location samples',
    () async {
      sqfliteFfiInit();
      final directory = await Directory.systemTemp.createTemp(
        'fieldlink-migration-',
      );
      final file = '${directory.path}/history.db';
      final old = await databaseFactoryFfi.openDatabase(
        file,
        options: OpenDatabaseOptions(
          version: 1,
          onCreate: (db, _) async {
            await db.execute(
              'CREATE TABLE track (device TEXT,t INTEGER,lat REAL,lon REAL,PRIMARY KEY(device,t))',
            );
            await db.execute(
              'CREATE TABLE points (device TEXT,metric TEXT,t INTEGER,value REAL,PRIMARY KEY(device,metric,t))',
            );
            await db.execute(
              'CREATE TABLE snapshots (device TEXT PRIMARY KEY,json TEXT)',
            );
          },
        ),
      );
      final time = DateTime.now().toUtc();
      await old.insert('track', {
        'device': 'test',
        't': time.millisecondsSinceEpoch,
        'lat': 31.0,
        'lon': 121.0,
      });
      await old.insert('points', {
        'device': 'test',
        'metric': 'temperature',
        't': time.millisecondsSinceEpoch,
        'value': 25.0,
      });
      await old.insert('snapshots', {
        'device': 'test',
        'json': jsonEncode(snapshotFixture(time).toJson()),
      });
      await old.close();
      final store = LocalStore(factory: databaseFactoryFfi, databasePath: file);
      try {
        expect(await (await store.database)!.getVersion(), 2);
        final migrated = (await store.loadTrack('test')).single;
        expect(migrated.source, LocationSource.gnss);
        expect(migrated.coordinateSystem, 'WGS84');
        expect(migrated.accuracy, isNull);
        expect((await store.loadSnapshot('test'))!.temperature, 24.5);
        expect(
          (await store.loadPoints(
            'test',
            Metric.temperature,
            time.subtract(const Duration(seconds: 1)),
            time.add(const Duration(seconds: 1)),
          )).single.value,
          25,
        );
        final sampled = time.add(const Duration(seconds: 1));
        await store.saveSnapshot(
          'test',
          locationSnapshot(sampled, accuracy: 200),
        );
        await store.saveSnapshot(
          'test',
          locationSnapshot(
            sampled,
            reported: sampled.add(const Duration(seconds: 2)),
            accuracy: 200,
          ),
        );
        final track = await store.loadTrack('test');
        expect(track.length, 2);
        expect(track.last.source, LocationSource.wifi);
        expect(track.last.accuracy, 200);
        expect(track.last.sequence, 123);
      } finally {
        await store.close();
        await directory.delete(recursive: true);
      }
    },
  );
}
