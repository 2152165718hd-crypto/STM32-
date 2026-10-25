import 'dart:async';
import 'dart:convert';
import 'dart:math';
import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:http/http.dart' as http;
import 'package:path/path.dart' as path;
import 'package:sqflite/sqflite.dart';
import 'models.dart';

class CloudException implements Exception {
  final String message;
  final Duration? retryAfter;
  const CloudException(this.message, {this.retryAfter});
  @override
  String toString() => message;
}

class _DeviceStatus {
  final String token;
  final dynamic data;
  final DateTime checkedAt;
  const _DeviceStatus(this.token, this.data, this.checkedAt);
}

class OneNetApi {
  final http.Client client;
  final DateTime Function() _clock;
  final _statuses = <String, _DeviceStatus>{};
  static const statusInterval = Duration(seconds: 10);
  OneNetApi({http.Client? client, DateTime Function()? clock})
    : client = client ?? http.Client(),
      _clock = clock ?? DateTime.now;
  Future<dynamic> get(
    String endpoint,
    ConnectionConfig config, [
    Map<String, String> extra = const {},
  ]) async {
    final validation = config.validate(now: _clock());
    if (validation != null) throw CloudException(validation);
    final uri = Uri.https('iot-api.heclouds.com', endpoint, {
      'product_id': config.productId,
      'device_name': config.deviceName,
      ...extra,
    });
    http.Response response;
    try {
      response = await client
          .get(uri, headers: {'authorization': config.token})
          .timeout(const Duration(seconds: 15));
    } on TimeoutException {
      throw const CloudException('连接超时，请检查网络后重试');
    } catch (_) {
      throw const CloudException('暂时无法连接 OneNET，请检查网络');
    }
    if (response.statusCode == 401 || response.statusCode == 403) {
      throw const CloudException('鉴权失败，请检查或更新 Token');
    }
    if (response.statusCode == 429) {
      final seconds =
          (int.tryParse(response.headers['retry-after'] ?? '') ?? 15).clamp(
            1,
            3600,
          );
      throw CloudException(
        '云端请求频繁，将在 $seconds 秒后重试',
        retryAfter: Duration(seconds: seconds),
      );
    }
    if (response.statusCode != 200) {
      throw CloudException('云平台暂时不可用（HTTP ${response.statusCode}）');
    }
    dynamic body;
    try {
      body = jsonDecode(utf8.decode(response.bodyBytes));
    } catch (_) {
      throw const CloudException('云端响应格式异常');
    }
    if (body is! Map || body['code'] != 0) {
      // Do not echo arbitrary cloud errors: they can contain authentication input.
      throw CloudException(
        '云端请求未成功（${body is Map ? body['code'] ?? '未知' : '格式异常'}），请核对设备参数和权限',
      );
    }
    return body['data'];
  }

  Future<Snapshot> snapshot(ConnectionConfig config) async {
    final data = await Future.wait([
      get('/thingmodel/query-device-property', config),
      _deviceStatus(config),
    ]);
    if (data[0] is! List) throw const CloudException('属性响应格式异常');
    return Snapshot.fromApi(data[0] as List, data[1]);
  }

  Future<dynamic> _deviceStatus(ConnectionConfig config) async {
    final cached = _statuses[config.cacheKey];
    final age = cached == null ? null : _clock().difference(cached.checkedAt);
    if (cached != null &&
        cached.token == config.token &&
        age! >= Duration.zero &&
        age < statusInterval) {
      return cached.data;
    }
    dynamic data;
    try {
      data = await get('/device/detail', config);
    } on CloudException {
      // A status lookup failure must not discard successfully fetched readings.
      // Unknown status is cached briefly so this endpoint is not retried each second.
      data = null;
    }
    if (_statuses.length >= 8) _statuses.clear();
    _statuses[config.cacheKey] = _DeviceStatus(config.token, data, _clock());
    return data;
  }

  Future<List<DataPoint>> history(
    ConnectionConfig config,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async {
    final output = <DataPoint>[];
    var cursor = start.millisecondsSinceEpoch;
    final last = end.millisecondsSinceEpoch;
    // OneNET sort=1 is ascending; advance the start time through every page.
    while (cursor <= last) {
      final data =
          await get('/thingmodel/query-device-property-history', config, {
            'identifier': metric.key,
            'start_time': '$cursor',
            'end_time': '$last',
            'limit': '1000',
            'sort': '1',
          });
      if (data is! Map || data['list'] is! List) {
        throw const CloudException('历史响应格式异常');
      }
      final rows = data['list'] as List;
      var newest = cursor - 1;
      for (final row in rows) {
        final point = DataPoint.fromJson(row);
        final time = row is Map ? parseTime(row['time']) : null;
        if (time != null) newest = max(newest, time.millisecondsSinceEpoch);
        if (point != null) output.add(point);
      }
      if (rows.length < 1000) break;
      if (newest < cursor) throw const CloudException('历史分页未推进，请重试');
      cursor = newest + 1;
    }
    return normalizePoints(output, start, end);
  }

  void close() => client.close();
}

class LocalStore {
  Database? _db;
  final DatabaseFactory? factory;
  final String? databasePath;
  LocalStore({this.factory, this.databasePath});
  final _memory = <String, List<DataPoint>>{};
  Future<Database?> get database async {
    if (kIsWeb) return null;
    return _db ??= await (factory ?? databaseFactory).openDatabase(
      databasePath ?? path.join(await getDatabasesPath(), 'field_link.db'),
      options: OpenDatabaseOptions(
        version: 2,
        onCreate: (db, version) async {
          await db.execute(
            'CREATE TABLE points (device TEXT, metric TEXT, t INTEGER, value REAL, PRIMARY KEY(device, metric, t))',
          );
          await db.execute(
            "CREATE TABLE track (device TEXT, t INTEGER, lat REAL, lon REAL, source INTEGER NOT NULL DEFAULT 1, accuracy REAL, estimated INTEGER NOT NULL DEFAULT 0, coordinate_system TEXT NOT NULL DEFAULT 'WGS84', sequence INTEGER, PRIMARY KEY(device, t))",
          );
          await db.execute(
            'CREATE TABLE snapshots (device TEXT PRIMARY KEY, json TEXT)',
          );
        },
        onUpgrade: (db, oldVersion, newVersion) async {
          if (oldVersion < 2) {
            await db.execute(
              'ALTER TABLE track ADD COLUMN source INTEGER NOT NULL DEFAULT 1',
            );
            await db.execute('ALTER TABLE track ADD COLUMN accuracy REAL');
            await db.execute(
              'ALTER TABLE track ADD COLUMN estimated INTEGER NOT NULL DEFAULT 0',
            );
            await db.execute(
              "ALTER TABLE track ADD COLUMN coordinate_system TEXT NOT NULL DEFAULT 'WGS84'",
            );
            await db.execute('ALTER TABLE track ADD COLUMN sequence INTEGER');
          }
        },
      ),
    );
  }

  Future<void> savePoints(
    String device,
    Metric metric,
    List<DataPoint> points,
  ) async {
    final db = await database;
    if (db == null) {
      _memory['$device/${metric.key}'] = normalizePoints(
        [...?_memory['$device/${metric.key}'], ...points],
        DateTime(2000),
        DateTime.now(),
      );
      return;
    }
    final batch = db.batch();
    for (final point in points) {
      batch.insert('points', {
        'device': device,
        'metric': metric.key,
        't': point.time.millisecondsSinceEpoch,
        'value': point.value,
      }, conflictAlgorithm: ConflictAlgorithm.replace);
    }
    batch.delete(
      'points',
      where: 't < ?',
      whereArgs: [
        DateTime.now()
            .subtract(const Duration(days: 30))
            .millisecondsSinceEpoch,
      ],
    );
    await batch.commit(noResult: true);
  }

  Future<List<DataPoint>> loadPoints(
    String device,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async {
    final db = await database;
    if (db == null) {
      return normalizePoints(
        _memory['$device/${metric.key}'] ?? [],
        start,
        end,
      );
    }
    final rows = await db.query(
      'points',
      where: 'device = ? AND metric = ? AND t >= ? AND t <= ?',
      whereArgs: [
        device,
        metric.key,
        start.millisecondsSinceEpoch,
        end.millisecondsSinceEpoch,
      ],
      orderBy: 't ASC',
    );
    return rows
        .map(
          (r) => DataPoint(
            DateTime.fromMillisecondsSinceEpoch(r['t'] as int),
            (r['value'] as num).toDouble(),
          ),
        )
        .toList();
  }

  Future<void> saveSnapshot(String device, Snapshot snapshot) async {
    final db = await database;
    if (db == null) return;
    await db.insert('snapshots', {
      'device': device,
      'json': jsonEncode(snapshot.toJson()),
    }, conflictAlgorithm: ConflictAlgorithm.replace);
    final point = snapshot.trackPoint;
    if (point != null) {
      await db.insert('track', {
        'device': device,
        't': point.time.millisecondsSinceEpoch,
        'lat': point.latitude,
        'lon': point.longitude,
        'source': point.source.code,
        'accuracy': point.accuracy,
        'estimated': point.accuracyEstimated ? 1 : 0,
        'coordinate_system': point.coordinateSystem,
        'sequence': point.sequence,
      }, conflictAlgorithm: ConflictAlgorithm.replace);
      await db.delete(
        'track',
        where: 't < ?',
        whereArgs: [
          DateTime.now()
              .subtract(const Duration(days: 7))
              .millisecondsSinceEpoch,
        ],
      );
    }
  }

  Future<Snapshot?> loadSnapshot(String device) async {
    final db = await database;
    if (db == null) return null;
    final rows = await db.query(
      'snapshots',
      where: 'device = ?',
      whereArgs: [device],
      limit: 1,
    );
    return rows.isEmpty
        ? null
        : Snapshot.fromJson(jsonDecode(rows.first['json'] as String));
  }

  Future<List<TrackPoint>> loadTrack(String device) async {
    final db = await database;
    if (db == null) return [];
    final rows = await db.query(
      'track',
      where: 'device = ? AND t >= ?',
      whereArgs: [
        device,
        DateTime.now()
            .subtract(const Duration(hours: 24))
            .millisecondsSinceEpoch,
      ],
      orderBy: 't ASC',
    );
    return rows
        .map(
          (r) => TrackPoint(
            DateTime.fromMillisecondsSinceEpoch(r['t'] as int),
            (r['lat'] as num).toDouble(),
            (r['lon'] as num).toDouble(),
            source: LocationSource.parse(r['source']),
            accuracy: number(r['accuracy']),
            accuracyEstimated: boolean(r['estimated']),
            coordinateSystem: '${r['coordinate_system']}',
            sequence: number(r['sequence'])?.toInt(),
          ),
        )
        .toList();
  }

  Future<void> clear(String device) async {
    final db = await database;
    _memory.removeWhere((key, _) => key.startsWith('$device/'));
    if (db == null) return;
    await db.transaction((txn) async {
      for (final table in ['points', 'track', 'snapshots']) {
        await txn.delete(table, where: 'device = ?', whereArgs: [device]);
      }
    });
  }

  Future<void> close() async {
    await _db?.close();
    _db = null;
  }
}

/// A single encrypted document keeps profile edits and the active device
/// selection together, so failed writes cannot partially change a binding.
class DeviceProfileStore {
  static const storageKey = 'device_profiles_v1';
  final FlutterSecureStorage storage;
  const DeviceProfileStore({
    this.storage = const FlutterSecureStorage(
      aOptions: AndroidOptions(encryptedSharedPreferences: true),
    ),
  });
  Future<String?> read(String key) => storage.read(key: key);
  Future<void> write(String key, String value) =>
      storage.write(key: key, value: value);
}

class MonitorController extends ChangeNotifier with WidgetsBindingObserver {
  final OneNetApi api;
  final LocalStore store;
  final DateTime Function() _clock;
  final DeviceProfileStore profilesStore;
  final List<ConnectionConfig> _savedDevices = [];
  List<ConnectionConfig> get savedDevices => List.unmodifiable(_savedDevices);
  bool profilesBusy = false;
  bool _profilesReadable = true;
  Future<void>? _initialization;
  ConnectionConfig config = const ConnectionConfig();
  bool loading = true, refreshing = false, historyLoading = false;
  String? error, historyError;
  bool cached = false;
  Snapshot? current;
  List<DataPoint> history = [];
  List<TrackPoint> track = [];
  Metric metric = Metric.temperature;
  Duration range = const Duration(hours: 24);
  DateTime historyEnd = DateTime.now();
  Timer? _timer, _ageTimer;
  int _generation = 0, _historyGeneration = 0;
  bool _disposed = false;
  bool _foreground = true;
  int _readFailures = 0;
  DateTime? _retryNotBefore;
  String? _persistedProperties;
  final bool persist;
  MonitorController({
    OneNetApi? api,
    LocalStore? store,
    this.persist = true,
    DateTime Function()? clock,
    DeviceProfileStore? profilesStore,
  }) : api = api ?? OneNetApi(),
       store = store ?? LocalStore(),
       _clock = clock ?? DateTime.now,
       profilesStore = profilesStore ?? const DeviceProfileStore();

  void _notify() {
    if (!_disposed) notifyListeners();
  }

  Future<void> initialize() => _initialization ??= _initialize();

  Future<void> _initialize() async {
    WidgetsBinding.instance.addObserver(this);
    String? startupError;
    var selected = const ConnectionConfig();
    if (persist) {
      try {
        final document = await profilesStore.read(
          DeviceProfileStore.storageKey,
        );
        if (document != null) {
          final decoded = jsonDecode(document);
          if (decoded is! Map ||
              decoded['version'] != 1 ||
              decoded['devices'] is! List ||
              (decoded['active'] != null && decoded['active'] is! String)) {
            throw const FormatException('Invalid device profiles');
          }
          final devices = <ConnectionConfig>[];
          for (final row in decoded['devices'] as List) {
            if (row is! Map) throw const FormatException('Invalid device');
            final device = ConnectionConfig.fromJson(
              Map<String, dynamic>.from(row),
            );
            if (device.validate(checkExpiry: false) != null ||
                devices.any((saved) => saved.cacheKey == device.cacheKey)) {
              throw const FormatException('Invalid device');
            }
            devices.add(device);
          }
          final active = decoded['active'];
          final matches = devices.where((device) => device.cacheKey == active);
          if (active != null && matches.isEmpty) {
            throw const FormatException('Missing active device');
          }
          _savedDevices.addAll(devices);
          if (matches.isNotEmpty) {
            final validation = matches.first.validate(now: _clock());
            if (validation == null) {
              selected = matches.first;
            } else {
              startupError = '${matches.first.deviceName}：$validation';
            }
          }
        } else {
          // Old APKs could contain an automatically applied connection. Keep it
          // available for an explicit selection without connecting on upgrade.
          final legacy = await profilesStore.read('connection');
          final devices = <ConnectionConfig>[];
          if (legacy != null) {
            try {
              final device = ConnectionConfig.decode(legacy);
              if (device.validate(checkExpiry: false) == null) {
                devices.add(device);
              } else {
                startupError = '旧设备参数无法使用，请重新填写设备名称和 Token';
              }
            } catch (_) {
              startupError = '旧设备参数无法读取，请重新填写设备名称和 Token';
            }
          }
          await _writeProfiles(devices, null);
          _savedDevices.addAll(devices);
        }
      } catch (_) {
        // Never replace unreadable history with an empty list on the next edit.
        _profilesReadable = false;
        _savedDevices.clear();
        selected = const ConnectionConfig();
        startupError = '本机设备记录读取或迁移失败，请重启重试；已存参数未被覆盖';
      }
    }
    if (_disposed) return;
    loading = false;
    _activate(selected);
    if (startupError != null) {
      error = startupError;
      _notify();
    }
  }

  Future<void> _writeProfiles(
    List<ConnectionConfig> devices,
    String? active,
  ) async {
    if (!persist) return;
    try {
      await profilesStore.write(
        DeviceProfileStore.storageKey,
        jsonEncode({
          'version': 1,
          'active': active,
          'devices': devices.map((device) => device.toJson()).toList(),
        }),
      );
    } catch (_) {
      throw const CloudException('设备参数保存失败，请重试；原有绑定仍然保留');
    }
  }

  void _checkProfileOperation() {
    if (_disposed || loading || profilesBusy) {
      throw const CloudException('设备操作正在进行，请稍后重试');
    }
    if (!_profilesReadable) {
      throw const CloudException('本机设备记录尚未成功读取，请重启后重试，避免覆盖已存参数');
    }
  }

  Future<void> configure(ConnectionConfig value) async {
    _checkProfileOperation();
    final validation = value.validate(now: _clock());
    if (validation != null) throw CloudException(validation);
    final devices = [
      value,
      ..._savedDevices.where((device) => device.cacheKey != value.cacheKey),
    ];
    profilesBusy = true;
    _notify();
    try {
      await _writeProfiles(devices, value.cacheKey);
      if (_disposed) return;
      _savedDevices
        ..clear()
        ..addAll(devices);
      _activate(value);
    } finally {
      profilesBusy = false;
      _notify();
    }
  }

  Future<void> switchDevice(String cacheKey) async {
    _checkProfileOperation();
    final matches = _savedDevices.where(
      (device) => device.cacheKey == cacheKey,
    );
    if (matches.isEmpty) throw const CloudException('设备记录不存在，请重新添加');
    await configure(matches.first);
  }

  Future<void> forgetDevice(String cacheKey) async {
    _checkProfileOperation();
    if (!_savedDevices.any((device) => device.cacheKey == cacheKey)) return;
    final devices = _savedDevices
        .where((device) => device.cacheKey != cacheKey)
        .toList();
    final removingActive = config.configured && config.cacheKey == cacheKey;
    profilesBusy = true;
    _notify();
    try {
      await _writeProfiles(
        devices,
        removingActive || !config.configured ? null : config.cacheKey,
      );
      if (_disposed) return;
      _savedDevices
        ..clear()
        ..addAll(devices);
      if (removingActive) _activate(const ConnectionConfig());
    } finally {
      profilesBusy = false;
      _notify();
    }
  }

  void _activate(ConnectionConfig value) {
    config = value;
    _generation++;
    final generation = _generation;
    _historyGeneration++;
    _timer?.cancel();
    _ageTimer?.cancel();
    _readFailures = 0;
    _retryNotBefore = null;
    _persistedProperties = null;
    current = null;
    history = [];
    track = [];
    error = historyError = null;
    cached = refreshing = historyLoading = false;
    _notify();
    if (value.configured) unawaited(_restoreAndPoll(value, generation));
  }

  Future<void> _restoreAndPoll(
    ConnectionConfig connection,
    int generation,
  ) async {
    try {
      final restored = await store.loadSnapshot(connection.cacheKey);
      if (generation != _generation || _disposed) return;
      final restoredTrack = await store.loadTrack(connection.cacheKey);
      if (generation != _generation || _disposed) return;
      current = restored;
      track = restoredTrack;
      cached = current != null;
    } catch (_) {
      if (generation != _generation || _disposed) return;
      error = '本机缓存读取失败，正在从云端获取数据';
    }
    if (generation != _generation || _disposed) return;
    _notify();
    _startTimer();
    await refresh();
    if (generation != _generation || _disposed) return;
    await loadHistory();
  }

  void _startTimer() {
    _timer?.cancel();
    _ageTimer?.cancel();
    if (_disposed || !_foreground || !config.configured) return;
    _timer = Timer.periodic(
      Duration(seconds: config.refreshSeconds),
      (_) => refresh(),
    );
    _ageTimer = Timer.periodic(const Duration(seconds: 1), (_) => _notify());
  }

  Future<void> refresh() async {
    if (refreshing || _disposed || !config.configured) return;
    if (_retryNotBefore?.isAfter(_clock()) ?? false) return;
    final generation = _generation;
    final connection = config;
    refreshing = true;
    _notify();
    try {
      final result = await api.snapshot(connection);
      if (generation != _generation || _disposed) return;
      current = result;
      error = null;
      cached = false;
      _readFailures = 0;
      _retryNotBefore = null;
      {
        final properties = jsonEncode(
          result.properties.map((key, value) => MapEntry(key, value.toJson())),
        );
        if (properties != _persistedProperties) {
          await store.saveSnapshot(connection.cacheKey, result);
          if (generation != _generation || _disposed) return;
          for (final metric in Metric.values) {
            final value = switch (metric) {
              Metric.temperature => result.temperature,
              Metric.humidity => result.humidity,
              Metric.altitude => result.altitude,
              Metric.speed => result.speed,
            };
            final time = result.properties[metric.key]?.time;
            if (value != null && time != null) {
              await store.savePoints(connection.cacheKey, metric, [
                DataPoint(time, value),
              ]);
              if (generation != _generation || _disposed) return;
            }
          }
          if (generation != _generation || _disposed) return;
          _persistedProperties = properties;
          final cutoff = DateTime.now().subtract(const Duration(hours: 24));
          track = track.where((point) => !point.time.isBefore(cutoff)).toList();
          final point = result.trackPoint;
          if (point != null) {
            if (track.isEmpty || point.time.isAfter(track.last.time)) {
              track.add(point);
            } else if (point.time == track.last.time) {
              track[track.length - 1] = point;
            }
          }
        }
        if (generation != _generation || _disposed) return;
        final value = switch (metric) {
          Metric.temperature => result.temperature,
          Metric.humidity => result.humidity,
          Metric.altitude => result.altitude,
          Metric.speed => result.speed,
        };
        final time = result.properties[metric.key]?.time;
        if (value != null &&
            time != null &&
            (history.isEmpty ||
                time != history.last.time ||
                value != history.last.value)) {
          historyEnd = DateTime.now();
          history = normalizePoints(
            [...history, DataPoint(time, value)],
            historyEnd.subtract(range),
            historyEnd,
          );
        }
      }
    } catch (failure) {
      if (generation == _generation && !_disposed) {
        cached = current != null;
        error = failure is CloudException ? failure.message : '读取数据失败，请稍后重试';
        _readFailures++;
        final delay = failure is CloudException && failure.retryAfter != null
            ? failure.retryAfter!
            : Duration(
                seconds: min(
                  30,
                  config.refreshSeconds * (1 << min(_readFailures, 5)),
                ),
              );
        _retryNotBefore = _clock().add(delay);
      }
    } finally {
      if (generation == _generation && !_disposed) {
        refreshing = false;
        _notify();
      }
    }
  }

  Future<void> loadHistory({
    Metric? selectedMetric,
    Duration? selectedRange,
  }) async {
    if (selectedMetric != null) metric = selectedMetric;
    if (selectedRange != null) range = selectedRange;
    if (!config.configured) {
      history = [];
      historyLoading = false;
      _notify();
      return;
    }
    final generation = ++_historyGeneration;
    final session = _generation;
    final selected = metric;
    final connection = config;
    historyEnd = DateTime.now();
    final end = historyEnd;
    final start = end.subtract(range);
    historyLoading = true;
    historyError = null;
    history = [];
    _notify();
    try {
      final points = await api.history(connection, selected, start, end);
      if (generation != _historyGeneration ||
          session != _generation ||
          _disposed) {
        return;
      }
      history = points;
      await store.savePoints(connection.cacheKey, selected, points);
    } catch (failure) {
      if (generation != _historyGeneration ||
          session != _generation ||
          _disposed) {
        return;
      }
      List<DataPoint> restored;
      try {
        restored = await store.loadPoints(
          connection.cacheKey,
          selected,
          start,
          end,
        );
      } catch (_) {
        restored = [];
      }
      if (generation != _historyGeneration ||
          session != _generation ||
          _disposed) {
        return;
      }
      history = restored;
      historyError = history.isEmpty ? '历史数据读取失败，点击重试' : '云端暂不可用，显示本机已保存的记录';
    } finally {
      if (generation == _historyGeneration &&
          session == _generation &&
          !_disposed) {
        historyLoading = false;
        _notify();
      }
    }
  }

  Future<void> clearCache() async {
    final generation = _generation;
    final connection = config;
    await store.clear(connection.cacheKey);
    if (generation != _generation || _disposed) return;
    _persistedProperties = null;
    track = [];
    history = [];
    current = null;
    cached = false;
    _notify();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.resumed) {
      _foreground = true;
      refresh();
      _startTimer();
    } else if (state == AppLifecycleState.paused ||
        state == AppLifecycleState.detached) {
      _foreground = false;
      _timer?.cancel();
      _ageTimer?.cancel();
    }
  }

  @override
  void dispose() {
    _disposed = true;
    _generation++;
    _historyGeneration++;
    _timer?.cancel();
    _ageTimer?.cancel();
    api.close();
    unawaited(store.close());
    WidgetsBinding.instance.removeObserver(this);
    super.dispose();
  }
}
