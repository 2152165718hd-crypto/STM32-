import 'dart:convert';
import 'device_defaults.dart';

DateTime? parseTime(dynamic value) {
  if (value == null || value == '') return null;
  final numeric = num.tryParse('$value');
  if (numeric != null && numeric.isFinite) {
    return DateTime.fromMillisecondsSinceEpoch(
      (numeric.abs() < 100000000000 ? numeric * 1000 : numeric).round(),
      isUtc: true,
    ).toLocal();
  }
  return DateTime.tryParse('$value')?.toLocal();
}

double? number(dynamic value) {
  final parsed = double.tryParse('$value');
  return parsed != null && parsed.isFinite ? parsed : null;
}

bool boolean(dynamic value) =>
    value == true || value == 1 || value == '1' || value == 'true';

Map<String, dynamic>? objectValue(dynamic value) {
  if (value is String) {
    try {
      value = jsonDecode(value);
    } catch (_) {
      return null;
    }
  }
  return value is Map
      ? value.map((key, value) => MapEntry('$key', value))
      : null;
}

enum LocationSource {
  unknown(0, '未知'),
  gnss(1, 'GPS / 北斗'),
  wifi(2, 'Wi-Fi'),
  cell(3, '基站'),
  fused(4, 'GNSS + Wi-Fi');

  final int code;
  final String label;
  const LocationSource(this.code, this.label);
  bool get coarse => this == wifi || this == cell;
  int get maxAgeSeconds => this == wifi
      ? 120
      : this == cell
      ? 90
      : 5;
  static LocationSource parse(dynamic value) => values.firstWhere(
    (source) => source.code == number(value)?.toInt(),
    orElse: () => unknown,
  );
}

class ConnectionConfig {
  final String productId, deviceName, token;
  final int refreshSeconds;
  const ConnectionConfig({
    this.productId = defaultProductId,
    this.deviceName = '',
    this.token = '',
    this.refreshSeconds = 1,
  });
  bool get configured =>
      productId.isNotEmpty && deviceName.isNotEmpty && token.isNotEmpty;
  String get cacheKey => '$productId/$deviceName';
  Map<String, dynamic> toJson() => {
    'product_id': productId,
    'device_name': deviceName,
    'token': token,
    'refresh_seconds': refreshSeconds,
  };
  factory ConnectionConfig.fromJson(Map<String, dynamic> json) =>
      ConnectionConfig(
        productId: '${json['product_id'] ?? defaultProductId}'.trim(),
        deviceName: '${json['device_name'] ?? ''}'.trim(),
        token: '${json['token'] ?? ''}'.trim(),
        refreshSeconds: (int.tryParse('${json['refresh_seconds']}') ?? 1).clamp(
          1,
          60,
        ),
      );
  factory ConnectionConfig.decode(String text) =>
      ConnectionConfig.fromJson(jsonDecode(text) as Map<String, dynamic>);
  String? validate({DateTime? now, bool checkExpiry = true}) {
    if (refreshSeconds < 1 || refreshSeconds > 60) {
      return 'App 刷新间隔应为 1～60 秒';
    }
    final idPattern = RegExp(r'^[A-Za-z0-9_-]{1,64}$');
    if (productId != defaultProductId) {
      return '此 App 仅支持产品 $defaultProductId 下的设备';
    }
    if (!idPattern.hasMatch(deviceName)) {
      return '设备名称应为 1～64 位字母、数字、下划线或短横线';
    }
    if (token.isEmpty || RegExp(r'\s|[\x00-\x1F\x7F]').hasMatch(token)) {
      return '请填写完整的 OneNET Token';
    }
    final parts = <String, String>{};
    try {
      for (final field in token.split('&')) {
        final separator = field.indexOf('=');
        if (separator <= 0 || separator == field.length - 1) {
          return 'Token 格式不完整';
        }
        final key = Uri.decodeQueryComponent(field.substring(0, separator));
        final value = Uri.decodeQueryComponent(field.substring(separator + 1));
        if (parts.containsKey(key)) return 'Token 包含重复参数';
        parts[key] = value;
      }
    } on FormatException {
      return 'Token 编码无效，请复制完整的设备 Token';
    }
    if (parts.length != 5 ||
        !parts.keys.toSet().containsAll({
          'version',
          'res',
          'et',
          'method',
          'sign',
        }) ||
        parts['version'] != '2018-10-31') {
      return 'Token 格式不完整或版本不受支持';
    }
    if (parts['res'] != 'products/$defaultProductId/devices/$deviceName') {
      return 'Token 与设备名称不匹配，请使用此设备专属的 Token';
    }
    final signatureLength = const {
      'md5': 16,
      'sha1': 20,
      'sha256': 32,
    }[parts['method']];
    if (signatureLength == null) return 'Token 签名方法不受支持';
    final signature = parts['sign']!;
    try {
      if (!RegExp(r'^[A-Za-z0-9+/]+={0,2}$').hasMatch(signature) ||
          signature.length % 4 != 0) {
        return 'Token 签名格式无效';
      }
      final bytes = base64Decode(signature);
      if (bytes.length != signatureLength || base64Encode(bytes) != signature) {
        return 'Token 签名格式无效';
      }
    } on FormatException {
      return 'Token 签名格式无效';
    }
    final expiry = int.tryParse(parts['et'] ?? '');
    if (expiry == null ||
        expiry <= 0 ||
        !RegExp(r'^\d+$').hasMatch(parts['et']!)) {
      return 'Token 有效期格式无效';
    }
    if (checkExpiry &&
        (now ?? DateTime.now()).millisecondsSinceEpoch ~/ 1000 >= expiry) {
      return 'Token 已过期，请在 OneNET 重新生成';
    }
    return null;
  }
}

class PropertyValue {
  final dynamic value;
  final DateTime? time;
  const PropertyValue(this.value, this.time);
  Map<String, dynamic> toJson() => {
    'value': value,
    'time': time?.millisecondsSinceEpoch,
  };
}

class Snapshot {
  final Map<String, PropertyValue> properties;
  final int? platformStatus;
  final DateTime receivedAt;
  const Snapshot(this.properties, this.platformStatus, this.receivedAt);

  factory Snapshot.fromApi(
    List<dynamic> rows,
    dynamic device, {
    DateTime? now,
  }) {
    final values = <String, PropertyValue>{};
    for (final row in rows) {
      if (row is Map && row['identifier'] != null) {
        values['${row['identifier']}'] = PropertyValue(
          row['value'],
          parseTime(row['time']),
        );
      }
    }
    final rawStatus = int.tryParse(
      '${device is Map ? device['status'] : null}',
    );
    // /device/detail returns the raw device record (did/pid): 1 means online.
    // The older Studio SDK's typed device response instead uses 2 for online.
    final status = device is Map && device.containsKey('did')
        ? rawStatus == null
              ? null
              : rawStatus == 1
              ? 2
              : 3
        : rawStatus;
    return Snapshot(values, status, now ?? DateTime.now());
  }
  factory Snapshot.fromJson(Map<String, dynamic> json) {
    final properties = <String, PropertyValue>{};
    for (final entry in (json['properties'] as Map<String, dynamic>).entries) {
      properties[entry.key] = PropertyValue(
        entry.value['value'],
        parseTime(entry.value['time']),
      );
    }
    // A restored snapshot cannot prove that a device is currently online.
    return Snapshot(
      properties,
      null,
      parseTime(json['received_at']) ?? DateTime.now(),
    );
  }
  Map<String, dynamic> toJson() => {
    'properties': properties.map((key, value) => MapEntry(key, value.toJson())),
    'received_at': receivedAt.millisecondsSinceEpoch,
  };
  bool? get online => platformStatus == null ? null : platformStatus == 2;
  int get interval =>
      (number(properties['report_interval']?.value)?.round() ?? 2).clamp(
        1,
        3600,
      );
  DateTime? get sampleTime {
    final times =
        properties.values.map((e) => e.time).whereType<DateTime>().toList()
          ..sort();
    return times.isEmpty ? null : times.last;
  }

  bool isFresh(DateTime now) {
    final time = sampleTime;
    if (time == null) return false;
    final age = now.difference(time);
    return age >= const Duration(seconds: -10) &&
        age <= Duration(seconds: (interval * 3).clamp(10, 10800));
  }

  bool flag(String key) => boolean(properties[key]?.value);
  double? measurement(String key, String validKey) {
    final property = properties[key];
    final validity = properties[validKey];
    if (!boolean(validity?.value) ||
        property?.time == null ||
        validity?.time == null) {
      return null;
    }
    // OneNET retains old properties omitted by an invalid report.
    if (property!.time!.difference(validity!.time!).inMilliseconds.abs() >
        5000) {
      return null;
    }
    return number(property.value);
  }

  double? get temperature {
    final value = measurement('temperature', 'sensor_valid');
    return value != null && value >= -40 && value <= 125 ? value : null;
  }

  double? get humidity {
    final value = measurement('humidity', 'sensor_valid');
    return value != null && value >= 0 && value <= 100 ? value : null;
  }

  bool get usesLocation => properties.containsKey('location');
  Map<String, dynamic>? get location =>
      objectValue(properties['location']?.value);
  Map<String, dynamic>? get gnssStatus =>
      objectValue(properties['gnss_status']?.value);
  LocationSource get locationSource => usesLocation
      ? LocationSource.parse(location?['source'])
      : LocationSource.gnss;
  String get coordinateSystem =>
      usesLocation ? '${location?['coordinate_system'] ?? 'WGS84'}' : 'WGS84';
  DateTime? get positionTime => usesLocation
      ? parseTime(location?['sampled_at'])
      : properties['latitude']?.time;
  int get positionMaxAge => usesLocation
      ? (number(location?['max_age_s'])?.round() ??
                locationSource.maxAgeSeconds)
            .clamp(1, locationSource.maxAgeSeconds)
      : 5;
  double? get positionAccuracy {
    final value = number(location?['accuracy_m']);
    return value != null && value > 0 && value <= 1000000 ? value : null;
  }

  bool get accuracyEstimated => boolean(location?['accuracy_estimated']);
  int? get positionSequence => number(location?['sequence'])?.toInt();
  double? get lastLatitude {
    final value = usesLocation
        ? number(location?['latitude'])
        : number(properties['latitude']?.value);
    return value != null &&
            value.abs() <= 90 &&
            (!usesLocation || locationSource != LocationSource.unknown)
        ? value
        : null;
  }

  double? get lastLongitude {
    final value = usesLocation
        ? number(location?['longitude'])
        : number(properties['longitude']?.value);
    return value != null &&
            value.abs() <= 180 &&
            (!usesLocation || locationSource != LocationSource.unknown)
        ? value
        : null;
  }

  Duration? positionAgeAt(DateTime now) {
    final sampled = positionTime;
    if (sampled == null) return null;
    var age = now.difference(sampled);
    if (usesLocation) {
      final reported = properties['location']?.time;
      final base = number(location?['age_s']);
      if (reported != null && base != null && base >= 0) {
        final reportedAge =
            now.difference(reported) +
            Duration(milliseconds: (base * 1000).round());
        if (reportedAge > age) age = reportedAge;
      }
    }
    return age.isNegative ? Duration.zero : age;
  }

  bool positionValidAt(DateTime now) {
    if (lastLatitude == null ||
        lastLongitude == null ||
        coordinateSystem != 'WGS84' ||
        positionTime == null ||
        positionTime!.isAfter(now.add(const Duration(seconds: 5)))) {
      return false;
    }
    if (usesLocation) {
      if (!boolean(location?['valid'])) return false;
    } else if (measurement('latitude', 'gnss_valid') == null ||
        measurement('longitude', 'gnss_valid') == null) {
      return false;
    }
    final age = positionAgeAt(now);
    return age != null && age <= Duration(seconds: positionMaxAge);
  }

  bool get hasPosition => positionValidAt(receivedAt);
  double? get latitude => hasPosition ? lastLatitude : null;
  double? get longitude => hasPosition ? lastLongitude : null;
  double? get altitude =>
      locationSource.coarse ? null : measurement('altitude', 'gnss_valid');
  double? get speed =>
      locationSource.coarse ? null : measurement('speed', 'gnss_valid');
  TrackPoint? get trackPoint => hasPosition
      ? TrackPoint(
          positionTime!,
          lastLatitude!,
          lastLongitude!,
          source: locationSource,
          accuracy: positionAccuracy,
          accuracyEstimated: accuracyEstimated,
          coordinateSystem: coordinateSystem,
          sequence: positionSequence,
        )
      : null;
  int? get csq {
    final value = number(properties['csq']?.value)?.round();
    return value != null && value >= 0 && value <= 31 ? value : null;
  }
}

enum Metric {
  temperature('temperature', '温度', '°C'),
  humidity('humidity', '湿度', '%RH'),
  altitude('altitude', '海拔', 'm'),
  speed('speed', '速度', 'm/s');

  final String key, label, unit;
  const Metric(this.key, this.label, this.unit);
}

class DataPoint {
  final DateTime time;
  final double value;
  const DataPoint(this.time, this.value);
  static DataPoint? fromJson(dynamic json) {
    if (json is! Map) return null;
    final time = parseTime(json['time']);
    final value = number(json['value']);
    return time == null || value == null ? null : DataPoint(time, value);
  }
}

class TrackPoint {
  final DateTime time;
  final double latitude, longitude;
  final LocationSource source;
  final double? accuracy;
  final bool accuracyEstimated;
  final String coordinateSystem;
  final int? sequence;
  const TrackPoint(
    this.time,
    this.latitude,
    this.longitude, {
    this.source = LocationSource.gnss,
    this.accuracy,
    this.accuracyEstimated = false,
    this.coordinateSystem = 'WGS84',
    this.sequence,
  });
}

List<List<TrackPoint>> trackSegments(
  List<TrackPoint> points, {
  int gapSeconds = 120,
}) {
  final segments = <List<TrackPoint>>[];
  for (final point in points) {
    if (point.coordinateSystem != 'WGS84') continue;
    if (segments.isEmpty ||
        segments.last.last.source != point.source ||
        point.time.difference(segments.last.last.time).inSeconds > gapSeconds ||
        point.time.isBefore(segments.last.last.time)) {
      segments.add([]);
    }
    segments.last.add(point);
  }
  return segments;
}

String trackCsv(List<TrackPoint> points) {
  final csv = StringBuffer('\uFEFF采样时间UTC,纬度,经度,来源,精度米,精度是否估计,坐标系,序号\r\n');
  for (final point in points) {
    csv.write(
      '${point.time.toUtc().toIso8601String()},${point.latitude.toStringAsFixed(7)},'
      '${point.longitude.toStringAsFixed(7)},${point.source.label},${point.accuracy ?? ''},'
      '${point.accuracyEstimated},${point.coordinateSystem},${point.sequence ?? ''}\r\n',
    );
  }
  return csv.toString();
}

String historyCsv(
  Metric metric,
  List<DataPoint> points,
  List<TrackPoint> track,
) {
  final sorted = [...track]..sort((a, b) => a.time.compareTo(b.time));
  final csv = StringBuffer(
    '\uFEFF时间UTC,指标,数值,单位,定位采样时间UTC,纬度,经度,定位来源,精度米,精度是否估计,坐标系,序号\r\n',
  );
  var cursor = -1;
  for (final point in points) {
    while (cursor + 1 < sorted.length &&
        !sorted[cursor + 1].time.isAfter(point.time)) {
      cursor++;
    }
    final location =
        cursor >= 0 &&
            point.time.difference(sorted[cursor].time).inSeconds <=
                sorted[cursor].source.maxAgeSeconds
        ? sorted[cursor]
        : null;
    csv.write(
      '${point.time.toUtc().toIso8601String()},${metric.label},${point.value},${metric.unit},'
      '${location?.time.toUtc().toIso8601String() ?? ''},${location?.latitude ?? ''},${location?.longitude ?? ''},'
      '${location?.source.label ?? ''},${location?.accuracy ?? ''},${location?.accuracyEstimated ?? ''},'
      '${location?.coordinateSystem ?? ''},${location?.sequence ?? ''}\r\n',
    );
  }
  return csv.toString();
}

List<DataPoint> normalizePoints(
  Iterable<DataPoint> input,
  DateTime start,
  DateTime end,
) {
  final points = <int, DataPoint>{};
  for (final point in input) {
    if (!point.time.isBefore(start) &&
        !point.time.isAfter(end) &&
        point.value.isFinite) {
      points[point.time.millisecondsSinceEpoch] = point;
    }
  }
  return points.values.toList()..sort((a, b) => a.time.compareTo(b.time));
}

// Retain extremes in each time bucket when rendering large histories.
List<DataPoint> chartPoints(List<DataPoint> input, {int target = 600}) {
  if (input.length <= target) return input;
  final output = <DataPoint>[input.first];
  final width = (input.length / (target / 2)).ceil();
  for (var i = 1; i < input.length - 1; i += width) {
    final bucket = input.sublist(i, (i + width).clamp(0, input.length - 1));
    if (bucket.isEmpty) continue;
    final min = bucket.reduce((a, b) => a.value < b.value ? a : b);
    final max = bucket.reduce((a, b) => a.value > b.value ? a : b);
    output.addAll(min.time.isBefore(max.time) ? [min, max] : [max, min]);
  }
  output.add(input.last);
  return output;
}

List<DataPoint?> chartSamples(
  List<DataPoint> input, {
  required num gapSeconds,
  int target = 600,
}) {
  if (input.isEmpty) return [];
  final segments = <List<DataPoint>>[[]];
  for (var i = 0; i < input.length; i++) {
    if (i > 0 &&
        input[i].time.difference(input[i - 1].time).inMilliseconds >
            gapSeconds * 1000) {
      segments.add([]);
    }
    segments.last.add(input[i]);
  }
  final output = <DataPoint?>[];
  for (final segment in segments) {
    if (output.isNotEmpty) output.add(null);
    output.addAll(
      chartPoints(
        segment,
        target: (target * segment.length / input.length).round().clamp(
          4,
          target,
        ),
      ),
    );
  }
  return output;
}
