import 'dart:async';
import 'dart:convert';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:field_link/data.dart';
import 'package:field_link/device_defaults.dart';
import 'package:field_link/models.dart';

ConnectionConfig device(
  String name, {
  int refreshSeconds = 1,
  String? token,
}) => ConnectionConfig(
  deviceName: name,
  token:
      token ??
      'version=2018-10-31&res=products%2Fj9W6LuP3qF%2Fdevices%2F$name&et=4102444800&method=md5&sign=AAAAAAAAAAAAAAAAAAAAAA%3D%3D',
  refreshSeconds: refreshSeconds,
);

void main() {
  testWidgets(
    'a new installation is blank and never queries a built-in device',
    (tester) async {
      FlutterSecureStorage.setMockInitialValues({});
      final api = ProvisioningApi();
      final controller = MonitorController(
        api: api,
        store: ProvisioningStore(),
      );
      await controller.initialize();
      await tester.pump();
      expect(controller.loading, isFalse);
      expect(controller.config.configured, isFalse);
      expect(controller.config.productId, defaultProductId);
      expect(controller.config.deviceName, isEmpty);
      expect(controller.config.token, isEmpty);
      expect(controller.savedDevices, isEmpty);
      expect(api.queriedDevices, isEmpty);
      final saved = jsonDecode(
        (await const FlutterSecureStorage().read(
          key: DeviceProfileStore.storageKey,
        ))!,
      );
      expect(saved['active'], isNull);
      expect(saved['devices'], isEmpty);
      controller.dispose();
    },
  );

  testWidgets(
    'an upgrade migrates legacy credentials without connecting them',
    (tester) async {
      final old = device('old_device', refreshSeconds: 10);
      FlutterSecureStorage.setMockInitialValues({
        'connection': jsonEncode(old.toJson()),
        'connection_profile': 'old-compiled-profile',
      });
      final api = ProvisioningApi();
      final first = MonitorController(api: api, store: ProvisioningStore());
      await first.initialize();
      await tester.pump();
      expect(first.config.configured, isFalse);
      expect(first.savedDevices.single.cacheKey, old.cacheKey);
      expect(api.queriedDevices, isEmpty);

      final nextApi = ProvisioningApi();
      final second = MonitorController(
        api: nextApi,
        store: ProvisioningStore(),
      );
      await second.initialize();
      await tester.pump();
      expect(second.config.configured, isFalse);
      expect(second.savedDevices.single.token, old.token);
      expect(nextApi.queriedDevices, isEmpty);
      await second.switchDevice(old.cacheKey);
      await tester.pump();
      expect(second.config.refreshSeconds, 10);
      expect(nextApi.queriedDevices.toSet(), {old.cacheKey});
      first.dispose();
      second.dispose();
    },
  );

  testWidgets(
    'profiles survive restart, deduplicate updates and switch directly',
    (tester) async {
      final storage = MemoryProfiles();
      final first = MonitorController(
        api: ProvisioningApi(),
        store: ProvisioningStore(),
        profilesStore: storage,
      );
      await first.initialize();
      await first.configure(device('one'));
      await first.configure(device('two'));
      await first.configure(device('one', refreshSeconds: 5));
      expect(first.savedDevices.map((value) => value.deviceName), [
        'one',
        'two',
      ]);
      expect(first.savedDevices.first.refreshSeconds, 5);
      expect(() => first.savedDevices.clear(), throwsUnsupportedError);
      first.dispose();

      final api = ProvisioningApi();
      final second = MonitorController(
        api: api,
        store: ProvisioningStore(),
        profilesStore: storage,
      );
      await second.initialize();
      await tester.pump();
      expect(second.config.deviceName, 'one');
      expect(second.config.refreshSeconds, 5);
      expect(api.queriedDevices.toSet(), {device('one').cacheKey});
      await second.switchDevice(device('two').cacheKey);
      await tester.pump();
      expect(second.config.deviceName, 'two');
      expect(second.savedDevices.first.deviceName, 'two');
      expect(api.queriedDevices.last, device('two').cacheKey);
      second.dispose();
    },
  );

  testWidgets(
    'forgetting an active device disconnects and leaves no auto fallback',
    (tester) async {
      final storage = MemoryProfiles();
      final controller = MonitorController(
        api: ProvisioningApi(),
        store: ProvisioningStore(),
        profilesStore: storage,
      );
      await controller.initialize();
      await controller.configure(device('one'));
      await controller.configure(device('two'));
      await controller.forgetDevice(device('two').cacheKey);
      expect(controller.config.configured, isFalse);
      expect(controller.current, isNull);
      expect(controller.track, isEmpty);
      expect(controller.history, isEmpty);
      expect(controller.savedDevices.single.deviceName, 'one');
      controller.dispose();
      final nextApi = ProvisioningApi();
      final next = MonitorController(
        api: nextApi,
        store: ProvisioningStore(),
        profilesStore: storage,
      );
      await next.initialize();
      await tester.pump();
      expect(next.config.configured, isFalse);
      expect(nextApi.queriedDevices, isEmpty);
      next.dispose();
    },
  );

  testWidgets('forgetting an inactive device preserves the selected device', (
    tester,
  ) async {
    final storage = MemoryProfiles();
    final controller = MonitorController(
      api: ProvisioningApi(),
      store: ProvisioningStore(),
      profilesStore: storage,
    );
    await controller.initialize();
    await controller.configure(device('one'));
    await controller.configure(device('two'));
    await controller.forgetDevice(device('one').cacheKey);
    expect(controller.config.deviceName, 'two');
    final document = jsonDecode(storage.values[DeviceProfileStore.storageKey]!);
    expect(document['active'], device('two').cacheKey);
    expect((document['devices'] as List).length, 1);
    controller.dispose();
  });

  testWidgets(
    'failed profile writes leave memory and persisted bindings intact',
    (tester) async {
      final storage = MemoryProfiles();
      final controller = MonitorController(
        api: ProvisioningApi(),
        store: ProvisioningStore(),
        profilesStore: storage,
      );
      await controller.initialize();
      await controller.configure(device('one'));
      await controller.configure(device('two'));
      final before = storage.values[DeviceProfileStore.storageKey];
      storage.failWrite = true;
      for (final operation in <Future<void> Function()>[
        () => controller.configure(device('three')),
        () => controller.switchDevice(device('one').cacheKey),
        () => controller.forgetDevice(device('two').cacheKey),
      ]) {
        await expectLater(operation(), throwsA(isA<CloudException>()));
        expect(controller.config.deviceName, 'two');
        expect(controller.savedDevices.map((value) => value.deviceName), [
          'two',
          'one',
        ]);
        expect(storage.values[DeviceProfileStore.storageKey], before);
        expect(controller.profilesBusy, isFalse);
      }
      controller.dispose();
    },
  );

  testWidgets('corrupt or unreadable profile history is never overwritten', (
    tester,
  ) async {
    for (final unreadable in [false, true]) {
      final storage = MemoryProfiles()
        ..values[DeviceProfileStore.storageKey] = '{ damaged history'
        ..failRead = unreadable;
      final api = ProvisioningApi();
      final controller = MonitorController(
        api: api,
        store: ProvisioningStore(),
        profilesStore: storage,
      );
      await controller.initialize();
      expect(controller.error, contains('未被覆盖'));
      await expectLater(
        controller.configure(device('one')),
        throwsA(isA<CloudException>()),
      );
      expect(
        storage.values[DeviceProfileStore.storageKey],
        '{ damaged history',
      );
      expect(api.queriedDevices, isEmpty);
      controller.dispose();
    }
  });

  testWidgets(
    'expired saved credentials remain editable but never query the cloud',
    (tester) async {
      var now = DateTime(2026);
      final expiring = device(
        'one',
        token: device('one').token.replaceFirst(
          '4102444800',
          '${DateTime(2027).millisecondsSinceEpoch ~/ 1000}',
        ),
      );
      final storage = MemoryProfiles();
      final first = MonitorController(
        api: ProvisioningApi(),
        store: ProvisioningStore(),
        profilesStore: storage,
        clock: () => now,
      );
      await first.initialize();
      await first.configure(expiring);
      first.dispose();
      now = DateTime(2028);
      final api = ProvisioningApi();
      final second = MonitorController(
        api: api,
        store: ProvisioningStore(),
        profilesStore: storage,
        clock: () => now,
      );
      await second.initialize();
      expect(second.config.configured, isFalse);
      expect(second.savedDevices.single.deviceName, 'one');
      expect(second.error, contains('过期'));
      await expectLater(
        second.switchDevice(expiring.cacheKey),
        throwsA(isA<CloudException>()),
      );
      expect(api.queriedDevices, isEmpty);
      second.dispose();
    },
  );

  testWidgets(
    'binding returns before slow networking and blocks concurrent writes',
    (tester) async {
      final api = ProvisioningApi()..pending = Completer<Snapshot>();
      final storage = MemoryProfiles();
      final controller = MonitorController(
        api: api,
        store: ProvisioningStore(),
        profilesStore: storage,
      );
      await controller.initialize();
      storage.pendingWrite = Completer<void>();
      final binding = controller.configure(device('one'));
      expect(controller.profilesBusy, isTrue);
      await expectLater(
        controller.configure(device('two')),
        throwsA(isA<CloudException>()),
      );
      storage.pendingWrite!.complete();
      await binding;
      expect(controller.profilesBusy, isFalse);
      expect(controller.config.deviceName, 'one');
      await tester.pump();
      expect(controller.refreshing, isTrue);
      api.pending!.complete(Snapshot({}, 0, DateTime.now()));
      await tester.pump();
      controller.dispose();
    },
  );

  testWidgets(
    'a delayed cache fallback cannot replace another device history',
    (tester) async {
      final store = DelayedCacheStore();
      final controller = MonitorController(
        api: CacheRaceApi(),
        store: store,
        persist: false,
      );
      await controller.initialize();
      await controller.configure(device('one'));
      await tester.pump();
      expect(store.readingOldHistory, isTrue);
      await controller.configure(device('two'));
      await tester.pump();
      expect(controller.history.single.value, 22);
      store.oldHistory.complete([DataPoint(DateTime.now(), 99)]);
      await tester.pump();
      expect(controller.config.deviceName, 'two');
      expect(controller.history.single.value, 22);
      expect(controller.historyError, isNull);
      controller.dispose();
    },
  );

  testWidgets(
    'clearing an old device cache cannot clear the selected device UI',
    (tester) async {
      final store = DelayedCacheStore();
      final controller = MonitorController(
        api: CacheRaceApi(),
        store: store,
        persist: false,
      );
      await controller.initialize();
      await controller.configure(device('one'));
      await tester.pump();
      final clearing = controller.clearCache();
      await controller.configure(device('two'));
      await tester.pump();
      final selectedSnapshot = controller.current;
      expect(selectedSnapshot, isNotNull);
      expect(controller.history.single.value, 22);
      store.clearing.complete();
      await clearing;
      store.oldHistory.complete([]);
      await tester.pump();
      expect(controller.current, same(selectedSnapshot));
      expect(controller.history.single.value, 22);
      expect(controller.config.deviceName, 'two');
      controller.dispose();
    },
  );

  test(
    'device Tokens validate encoding, expiry, method, signature and binding',
    () {
      final valid = device('one');
      expect(valid.validate(), isNull);
      final invalid = <String>[
        '',
        valid.token.replaceFirst('4102444800', '1'),
        valid.token.replaceFirst('4102444800', '-1'),
        valid.token.replaceFirst('2018-10-31', 'bad-version'),
        valid.token.replaceFirst('md5', 'unknown'),
        valid.token.replaceFirst(
          'sign=AAAAAAAAAAAAAAAAAAAAAA%3D%3D',
          'sign=bad',
        ),
        valid.token.replaceFirst(
          'sign=AAAAAAAAAAAAAAAAAAAAAA%3D%3D',
          'sign=%FF',
        ),
        valid.token.replaceFirst('%2Fdevices%2Fone', ''),
        valid.token.replaceFirst('%2Fdevices%2Fone', '%2Fdevices%2Ftwo'),
        valid.token.replaceFirst('j9W6LuP3qF', 'another_product'),
        '${valid.token}&et=4102444800',
        '${valid.token}\r\n',
      ];
      for (final token in invalid) {
        expect(device('one', token: token).validate(), isNotNull);
      }
      expect(
        ConnectionConfig(
          productId: 'other',
          deviceName: 'one',
          token: valid.token,
        ).validate(),
        isNotNull,
      );
      expect(device('bad/name').validate(), isNotNull);
      expect(device('one', refreshSeconds: 0).validate(), isNotNull);
    },
  );
}

class MemoryProfiles extends DeviceProfileStore {
  final values = <String, String>{};
  bool failRead = false, failWrite = false;
  Completer<void>? pendingWrite;
  @override
  Future<String?> read(String key) async {
    if (failRead) throw StateError('unavailable');
    return values[key];
  }

  @override
  Future<void> write(String key, String value) async {
    if (failWrite) throw StateError('unavailable');
    if (pendingWrite != null) await pendingWrite!.future;
    values[key] = value;
  }
}

class ProvisioningApi extends OneNetApi {
  final queriedDevices = <String>[];
  Completer<Snapshot>? pending;
  @override
  Future<Snapshot> snapshot(ConnectionConfig config) async {
    queriedDevices.add(config.cacheKey);
    return pending == null
        ? Snapshot({}, 0, DateTime.now())
        : await pending!.future;
  }

  @override
  Future<List<DataPoint>> history(
    ConnectionConfig config,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async {
    queriedDevices.add(config.cacheKey);
    return [];
  }
}

class ProvisioningStore extends LocalStore {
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

class CacheRaceApi extends ProvisioningApi {
  @override
  Future<List<DataPoint>> history(
    ConnectionConfig config,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async {
    if (config.deviceName == 'one') throw const CloudException('offline');
    return [DataPoint(end.subtract(const Duration(seconds: 1)), 22)];
  }
}

class DelayedCacheStore extends ProvisioningStore {
  final oldHistory = Completer<List<DataPoint>>();
  final clearing = Completer<void>();
  bool readingOldHistory = false;
  @override
  Future<List<DataPoint>> loadPoints(
    String device,
    Metric metric,
    DateTime start,
    DateTime end,
  ) {
    if (device.endsWith('/one')) {
      readingOldHistory = true;
      return oldHistory.future;
    }
    return Future.value([]);
  }

  @override
  Future<void> clear(String device) => clearing.future;
}
