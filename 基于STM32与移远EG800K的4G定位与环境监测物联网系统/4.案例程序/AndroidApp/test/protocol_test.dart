import 'fixtures.dart';
import 'dart:async';
import 'dart:convert';
import 'package:flutter_test/flutter_test.dart';
import 'package:http/http.dart' as http;
import 'package:http/testing.dart';
import 'package:field_link/models.dart';
import 'package:field_link/data.dart';

const connection = ConnectionConfig(
  productId: 'j9W6LuP3qF',
  deviceName: 'test_device',
  token:
      'version=2018-10-31&res=products%2Fj9W6LuP3qF%2Fdevices%2Ftest_device&et=4102444800&method=md5&sign=AAAAAAAAAAAAAAAAAAAAAA%3D%3D',
);

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  final now = DateTime(2026, 10, 3, 15);
  Map<String, dynamic> row(String key, dynamic value, [DateTime? time]) => {
    'identifier': key,
    'value': value,
    'time': (time ?? now).millisecondsSinceEpoch,
  };

  test('invalid flags suppress properties retained by OneNET', () {
    final snapshot = Snapshot.fromApi(
      [
        row('temperature', '24.5'),
        row('humidity', '60.1'),
        row('latitude', '30.2'),
        row('longitude', '120.1'),
        row('sensor_valid', 0),
        row('gnss_valid', 0),
        row('csq', 99),
      ],
      {'status': 1},
      now: now,
    );
    expect(snapshot.temperature, isNull);
    expect(snapshot.humidity, isNull);
    expect(snapshot.hasPosition, isFalse);
    expect(snapshot.csq, isNull);
    expect(snapshot.online, isFalse);
  });
  test('valid flags cannot revive measurements from an older report', () {
    final snapshot = Snapshot.fromApi(
      [
        row('temperature', 24.5, now.subtract(const Duration(seconds: 20))),
        row('sensor_valid', '1'),
        row('gnss_valid', true),
        row('latitude', 0),
        row('longitude', 0),
        row('report_interval', 10),
      ],
      {'status': 2},
      now: now,
    );
    expect(snapshot.temperature, isNull);
    expect(
      snapshot.hasPosition,
      isTrue,
    ); // 0,0 is a valid coordinate, not an invalid sentinel.
    expect(snapshot.online, isTrue);
    expect(snapshot.isFresh(now.add(const Duration(seconds: 31))), isFalse);
  });
  test(
    'missing validity, null cloud properties, and bad ranges stay unavailable',
    () {
      final missing = Snapshot.fromApi(
        [row('temperature', 21), row('sensor_valid', null)],
        {'status': 0},
      );
      expect(missing.temperature, isNull);
      final bad = Snapshot.fromApi(
        [
          row('temperature', 'NaN'),
          row('humidity', 101),
          row('sensor_valid', 1),
          row('latitude', 91),
          row('longitude', 180),
          row('gnss_valid', 1),
        ],
        {'status': 2},
      );
      expect(bad.temperature, isNull);
      expect(bad.humidity, isNull);
      expect(bad.hasPosition, isFalse);
    },
  );
  test(
    'timestamps retain absolute time for seconds, milliseconds, and ISO offsets',
    () {
      final expected = DateTime.utc(2026, 10, 3, 7);
      expect(parseTime(expected.millisecondsSinceEpoch)?.toUtc(), expected);
      expect(
        parseTime('${expected.millisecondsSinceEpoch ~/ 1000}')?.toUtc(),
        expected,
      );
      expect(parseTime('2026-10-03T15:00:00+08:00')?.toUtc(), expected);
    },
  );
  test('restoring a snapshot cannot report a cached device as online', () {
    final cached = Snapshot.fromJson(snapshotFixture(now).toJson());
    expect(cached.online, isNull);
    expect(cached.temperature, isNotNull);
  });
  test('the actual REST device record normalizes its online status', () {
    final raw = Snapshot.fromApi([], {
      'did': 'device-id',
      'pid': 'product-id',
      'status': 1,
    });
    expect(raw.online, isTrue);
    expect(
      Snapshot.fromApi([], {'did': 'device-id', 'status': 0}).online,
      isFalse,
    );
  });
  test(
    'large histories retain extrema and only break across actual acquisition gaps',
    () {
      final continuous = List.generate(
        8000,
        (i) => DataPoint(
          now.add(Duration(seconds: i * 10)),
          i == 3456 ? 120.0 : 20.0,
        ),
      );
      final chart = chartSamples(continuous, gapSeconds: 30);
      expect(chart.length, lessThan(700));
      expect(chart.whereType<DataPoint>().any((p) => p.value == 120), isTrue);
      expect(chart.contains(null), isFalse);
      final broken = [
        continuous.first,
        continuous[1],
        DataPoint(now.add(const Duration(hours: 1)), 22),
      ];
      expect(chartSamples(broken, gapSeconds: 30).contains(null), isTrue);
    },
  );
  test(
    'cloud history paginates without truncation or repeating boundary points',
    () async {
      var requests = 0;
      final api = OneNetApi(
        client: MockClient((request) async {
          expect(request.url.path, '/thingmodel/query-device-property-history');
          expect(request.url.queryParameters['sort'], '1');
          expect(request.url.queryParameters['identifier'], 'temperature');
          expect(request.headers['authorization'], connection.token);
          final start = now.millisecondsSinceEpoch;
          final rows = requests++ == 0
              ? List.generate(
                  1000,
                  (i) => {'time': start + i * 10000, 'value': '$i'},
                )
              : [
                  {'time': start + 1000 * 10000, 'value': '1000'},
                ];
          if (requests == 2) {
            expect(
              int.parse(request.url.queryParameters['start_time']!),
              start + 999 * 10000 + 1,
            );
          }
          return http.Response(
            jsonEncode({
              'code': 0,
              'data': {'list': rows},
            }),
            200,
          );
        }),
      );
      final points = await api.history(
        connection,
        Metric.temperature,
        now,
        now.add(const Duration(hours: 4)),
      );
      expect(requests, 2);
      expect(points.length, 1001);
      expect(points.last.value, 1000);
      api.close();
    },
  );
  test(
    'credential rejection exposes a useful error without reflecting server secrets',
    () async {
      final api = OneNetApi(
        client: MockClient(
          (_) async => http.Response(
            jsonEncode({'code': 10403, 'msg': 'private token content'}),
            200,
          ),
        ),
      );
      try {
        await api.snapshot(connection);
        fail('must reject cloud error');
      } on CloudException catch (e) {
        expect(e.message, contains('10403'));
        expect(e.message, isNot(contains('private token')));
      } finally {
        api.close();
      }
    },
  );
  test(
    'changing device discards an older in-flight refresh and history',
    () async {
      final api = DelayedApi();
      final controller = MonitorController(
        api: api,
        store: MemoryStore(),
        persist: false,
      );
      await controller.initialize();
      final first = controller.configure(connection);
      await Future<void>.delayed(Duration.zero);
      final secondConfig = ConnectionConfig(
        productId: connection.productId,
        deviceName: 'new_device',
        token: connection.token.replaceFirst(
          'devices%2Ftest_device',
          'devices%2Fnew_device',
        ),
      );
      await controller.configure(secondConfig);
      await Future<void>.delayed(Duration.zero);
      final expected = controller.current;
      api.delayed.complete(Snapshot.fromApi([], {'status': 1}));
      await first;
      await Future<void>.delayed(Duration.zero);
      expect(controller.config.deviceName, 'new_device');
      expect(controller.current, same(expected));
      expect(controller.current!.temperature, isNotNull);
      expect(api.historyDevices, ['new_device']);
      controller.dispose();
    },
  );
}

class DelayedApi extends OneNetApi {
  final delayed = Completer<Snapshot>();
  final historyDevices = <String>[];
  @override
  Future<Snapshot> snapshot(ConnectionConfig config) =>
      config.deviceName == 'test_device'
      ? delayed.future
      : Future.value(snapshotFixture(DateTime.now()));
  @override
  Future<List<DataPoint>> history(
    ConnectionConfig config,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async {
    historyDevices.add(config.deviceName);
    return [];
  }
}

class MemoryStore extends LocalStore {
  @override
  Future<Snapshot?> loadSnapshot(String device) async => null;
  @override
  Future<List<TrackPoint>> loadTrack(String device) async => [];
  @override
  Future<void> saveSnapshot(String device, Snapshot snapshot) async {}
  @override
  Future<void> savePoints(
    String device,
    Metric metric,
    List<DataPoint> points,
  ) async {}
}
