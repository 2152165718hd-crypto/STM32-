import 'fixtures.dart';
import 'dart:async';
import 'dart:convert';
import 'package:flutter_test/flutter_test.dart';
import 'package:http/http.dart' as http;
import 'package:http/testing.dart';
import 'package:field_link/data.dart';
import 'package:field_link/models.dart';

const connection = ConnectionConfig(
  productId: 'j9W6LuP3qF',
  deviceName: 'test_device',
  token:
      'version=2018-10-31&res=products%2Fj9W6LuP3qF%2Fdevices%2Ftest_device&et=4102444800&method=md5&sign=AAAAAAAAAAAAAAAAAAAAAA%3D%3D',
);

void main() {
  test(
    'one-second settings survive import and old explicit settings remain usable',
    () {
      expect(ConnectionConfig.fromJson({}).refreshSeconds, 1);
      expect(
        ConnectionConfig.fromJson({'refresh_seconds': 1}).refreshSeconds,
        1,
      );
      expect(
        ConnectionConfig.fromJson({'refresh_seconds': 2}).refreshSeconds,
        2,
      );
      expect(
        ConnectionConfig.fromJson({'refresh_seconds': 10}).refreshSeconds,
        10,
      );
      final snapshot = snapshotFixture(DateTime.now());
      final properties = {
        ...snapshot.properties,
        'report_interval': PropertyValue(1, DateTime.now()),
      };
      final fast = Snapshot(properties, 2, snapshot.receivedAt);
      expect(fast.interval, 1);
      expect(
        fast.isFresh(snapshot.receivedAt.add(const Duration(seconds: 11))),
        isFalse,
      );
    },
  );

  test(
    'live properties are fetched every call while status is checked every ten seconds',
    () async {
      var now = DateTime(2026, 10, 3);
      var properties = 0, statuses = 0;
      final api = OneNetApi(
        clock: () => now,
        client: MockClient((request) async {
          if (request.url.path == '/device/detail') {
            statuses++;
            return http.Response(
              jsonEncode({
                'code': 0,
                'data': {'did': 'test', 'status': 1},
              }),
              200,
            );
          }
          properties++;
          return http.Response(jsonEncode({'code': 0, 'data': []}), 200);
        }),
      );
      for (var second = 0; second < 30; second++) {
        expect((await api.snapshot(connection)).online, isTrue);
        now = now.add(const Duration(seconds: 1));
      }
      expect(properties, 30);
      expect(statuses, 3);
      api.close();
    },
  );

  test(
    'a status service failure does not discard successfully read measurements',
    () async {
      final now = DateTime.now().millisecondsSinceEpoch;
      final api = OneNetApi(
        client: MockClient((request) async {
          if (request.url.path == '/device/detail') {
            return http.Response('', 503);
          }
          return http.Response(
            jsonEncode({
              'code': 0,
              'data': [
                {'identifier': 'sensor_valid', 'value': true, 'time': now},
                {'identifier': 'temperature', 'value': 24.5, 'time': now},
              ],
            }),
            200,
          );
        }),
      );
      final result = await api.snapshot(connection);
      expect(result.temperature, 24.5);
      expect(result.online, isNull);
      api.close();
    },
  );

  testWidgets(
    'slow requests never overlap and unchanged reports do not rewrite the cache',
    (tester) async {
      final api = LiveApi();
      final store = CountingStore();
      final controller = MonitorController(
        api: api,
        store: store,
        persist: false,
      );
      await controller.initialize();
      await controller.configure(connection);
      await tester.pump();
      expect(store.snapshots, 1);
      expect(controller.track.length, 1);
      await controller.refresh();
      expect(store.snapshots, 1);
      expect(controller.track.length, 1);
      expect(store.trackReads, 1);
      final pending = Completer<Snapshot>();
      api.next = pending.future;
      final before = api.reads;
      await tester.pump(const Duration(seconds: 1));
      await tester.pump(const Duration(seconds: 3));
      expect(api.reads, before + 1);
      expect(controller.refreshing, isTrue);
      pending.complete(api.sample);
      await tester.pump();
      expect(controller.refreshing, isFalse);
      controller.dispose();
    },
  );

  testWidgets('a slow history download does not prevent live updates', (
    tester,
  ) async {
    final api = LiveApi();
    final controller = MonitorController(
      api: api,
      store: CountingStore(),
      persist: false,
    );
    await controller.initialize();
    final history = Completer<List<DataPoint>>();
    api.historyResult = history.future;
    final configured = controller.configure(connection);
    await tester.pump();
    expect(controller.historyLoading, isTrue);
    final before = api.reads;
    await tester.pump(const Duration(seconds: 1));
    expect(api.reads, before + 1);
    history.complete([]);
    await configured;
    controller.dispose();
  });

  testWidgets(
    'rate limiting honors the retry delay and normal polling resumes',
    (tester) async {
      var now = DateTime.now();
      final api = LiveApi()
        ..failure = const CloudException(
          'retry later',
          retryAfter: Duration(seconds: 6),
        );
      final controller = MonitorController(
        api: api,
        store: CountingStore(),
        persist: false,
        clock: () => now,
      );
      await controller.initialize();
      await controller.configure(connection);
      await tester.pump();
      expect(api.reads, 1);
      api.failure = null;
      now = now.add(const Duration(seconds: 5));
      await tester.pump(const Duration(seconds: 5));
      expect(api.reads, 1);
      now = now.add(const Duration(seconds: 1));
      await tester.pump(const Duration(seconds: 1));
      expect(api.reads, 2);
      expect(controller.error, isNull);
      controller.dispose();
    },
  );
}

class LiveApi extends OneNetApi {
  final sample = snapshotFixture(DateTime.now());
  int reads = 0;
  Future<Snapshot>? next;
  Future<List<DataPoint>>? historyResult;
  CloudException? failure;
  @override
  Future<Snapshot> snapshot(ConnectionConfig config) async {
    reads++;
    if (failure != null) throw failure!;
    final result = next;
    next = null;
    return result == null ? sample : await result;
  }

  @override
  Future<List<DataPoint>> history(
    ConnectionConfig config,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async => historyResult == null ? [] : await historyResult!;
}

class CountingStore extends LocalStore {
  int snapshots = 0, trackReads = 0;
  @override
  Future<Snapshot?> loadSnapshot(String device) async => null;
  @override
  Future<List<TrackPoint>> loadTrack(String device) async {
    trackReads++;
    return [];
  }

  @override
  Future<void> saveSnapshot(String device, Snapshot snapshot) async {
    snapshots++;
  }

  @override
  Future<void> savePoints(
    String device,
    Metric metric,
    List<DataPoint> points,
  ) async {}
}
