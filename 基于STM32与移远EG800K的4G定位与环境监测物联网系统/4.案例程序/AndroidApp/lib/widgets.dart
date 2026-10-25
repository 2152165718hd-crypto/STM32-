import 'dart:math';
import 'package:fl_chart/fl_chart.dart';
import 'package:flutter/material.dart';
import 'package:flutter_map/flutter_map.dart';
import 'package:intl/intl.dart';
import 'package:latlong2/latlong.dart';
import 'coordinate_transform.dart';
import 'models.dart';

const ink = Color(0xFF203932);
const forest = Color(0xFF194D3C);
const teal = Color(0xFF38876D);
const mint = Color(0xFFBCE7CD);
const muted = Color(0xFF7B8B83);
const canvas = Color(0xFFF5F6F2);
const line = Color(0xFFE8ECE6);
const amber = Color(0xFFB5804C);

TextStyle type(
  double size, {
  Color color = ink,
  FontWeight weight = FontWeight.w400,
  double? spacing,
}) => TextStyle(
  fontSize: size,
  color: color,
  fontWeight: weight,
  letterSpacing: spacing,
  fontFeatures: const [FontFeature.tabularFigures()],
);

String valueText(double? value, {int digits = 1}) =>
    value?.toStringAsFixed(digits) ?? '—';
String timeText(DateTime? time) =>
    time == null ? '暂无更新' : DateFormat('HH:mm:ss').format(time);

class Panel extends StatelessWidget {
  final Widget child;
  final EdgeInsets padding;
  final Color color;
  const Panel({
    super.key,
    required this.child,
    this.padding = const EdgeInsets.all(20),
    this.color = Colors.white,
  });
  @override
  Widget build(BuildContext context) => Container(
    padding: padding,
    decoration: BoxDecoration(
      color: color,
      borderRadius: BorderRadius.circular(24),
      border: Border.all(
        color: color == Colors.white ? line : Colors.transparent,
      ),
    ),
    child: child,
  );
}

class StatusPill extends StatelessWidget {
  final String label;
  final Color color;
  final bool dark;
  const StatusPill(
    this.label, {
    super.key,
    this.color = teal,
    this.dark = false,
  });
  @override
  Widget build(BuildContext context) => Container(
    padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
    decoration: BoxDecoration(
      color: dark
          ? Colors.white.withValues(alpha: .10)
          : color.withValues(alpha: .09),
      borderRadius: BorderRadius.circular(30),
    ),
    child: Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        Container(
          width: 5,
          height: 5,
          decoration: BoxDecoration(color: color, shape: BoxShape.circle),
        ),
        const SizedBox(width: 6),
        Text(
          label,
          style: type(11, color: color, weight: FontWeight.w600),
        ),
      ],
    ),
  );
}

class PageHeading extends StatelessWidget {
  final String title, eyebrow;
  final Widget? action;
  const PageHeading(
    this.title, {
    super.key,
    this.eyebrow = 'FIELDLINK',
    this.action,
  });
  @override
  Widget build(BuildContext context) => Padding(
    padding: const EdgeInsets.fromLTRB(4, 10, 4, 22),
    child: Row(
      children: [
        Expanded(
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(
                eyebrow,
                style: type(
                  10,
                  color: muted,
                  weight: FontWeight.w600,
                  spacing: 2,
                ),
              ),
              const SizedBox(height: 8),
              Text(title, style: type(28, weight: FontWeight.w600)),
            ],
          ),
        ),
        if (action != null) action!,
      ],
    ),
  );
}

class EmptyState extends StatelessWidget {
  final String title, subtitle;
  final IconData icon;
  final Widget? action;
  const EmptyState(
    this.title,
    this.subtitle, {
    super.key,
    this.icon = Icons.show_chart_rounded,
    this.action,
  });
  @override
  Widget build(BuildContext context) => Padding(
    padding: const EdgeInsets.symmetric(vertical: 25, horizontal: 12),
    child: Column(
      mainAxisAlignment: MainAxisAlignment.center,
      children: [
        Icon(icon, color: muted.withValues(alpha: .65), size: 34),
        const SizedBox(height: 13),
        Text(title, style: type(15, weight: FontWeight.w600)),
        const SizedBox(height: 7),
        Text(
          subtitle,
          textAlign: TextAlign.center,
          style: type(12, color: muted),
        ),
        if (action != null) ...[const SizedBox(height: 12), action!],
      ],
    ),
  );
}

class MetricTile extends StatelessWidget {
  final String label, value, unit;
  final IconData icon;
  final Color color;
  final VoidCallback? onTap;
  const MetricTile({
    super.key,
    required this.label,
    required this.value,
    required this.unit,
    required this.icon,
    this.color = teal,
    this.onTap,
  });
  @override
  Widget build(BuildContext context) => Material(
    color: Colors.white,
    borderRadius: BorderRadius.circular(22),
    child: InkWell(
      borderRadius: BorderRadius.circular(22),
      onTap: onTap,
      child: Container(
        padding: const EdgeInsets.all(16),
        decoration: BoxDecoration(
          border: Border.all(color: line),
          borderRadius: BorderRadius.circular(22),
        ),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          mainAxisAlignment: MainAxisAlignment.spaceBetween,
          children: [
            Row(
              children: [
                Icon(icon, size: 17, color: color),
                const SizedBox(width: 7),
                Text(label, style: type(12, color: muted)),
              ],
            ),
            Row(
              crossAxisAlignment: CrossAxisAlignment.baseline,
              textBaseline: TextBaseline.alphabetic,
              children: [
                Flexible(
                  child: Text(
                    value,
                    style: type(27, weight: FontWeight.w500),
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                  ),
                ),
                const SizedBox(width: 6),
                Text(unit, style: type(11, color: muted)),
              ],
            ),
          ],
        ),
      ),
    ),
  );
}

class HistoryChart extends StatelessWidget {
  final List<DataPoint> points;
  final Metric metric;
  final DateTime start, end;
  final bool compact;
  final int interval;
  const HistoryChart({
    super.key,
    required this.points,
    required this.metric,
    required this.start,
    required this.end,
    this.compact = false,
    this.interval = 10,
  });
  @override
  Widget build(BuildContext context) {
    if (points.isEmpty) return const EmptyState('还没有历史记录', '设备上报后，曲线会在这里逐渐展开');
    final rendered = chartSamples(points, gapSeconds: max(30, interval * 3));
    final minValue = points.map((e) => e.value).reduce(min);
    final maxValue = points.map((e) => e.value).reduce(max);
    final spread = max(maxValue - minValue, 2.0);
    final duration = max(1.0, end.difference(start).inMilliseconds / 60000);
    final color = metric == Metric.humidity ? const Color(0xFF63939A) : teal;
    final spots = <FlSpot>[];
    for (final point in rendered) {
      if (point == null) {
        spots.add(FlSpot.nullSpot);
        continue;
      }
      spots.add(
        FlSpot(
          point.time.difference(start).inMilliseconds / 60000,
          point.value,
        ),
      );
    }
    return LineChart(
      LineChartData(
        minX: 0,
        maxX: duration,
        minY: minValue - spread * .25,
        maxY: maxValue + spread * .25,
        clipData: const FlClipData.all(),
        gridData: FlGridData(
          show: true,
          drawVerticalLine: false,
          horizontalInterval: spread / 3,
          getDrawingHorizontalLine: (_) =>
              const FlLine(color: line, strokeWidth: 1, dashArray: [3, 5]),
        ),
        borderData: FlBorderData(show: false),
        titlesData: FlTitlesData(
          topTitles: const AxisTitles(
            sideTitles: SideTitles(showTitles: false),
          ),
          rightTitles: const AxisTitles(
            sideTitles: SideTitles(showTitles: false),
          ),
          leftTitles: AxisTitles(
            sideTitles: SideTitles(
              showTitles: !compact,
              reservedSize: 34,
              interval: spread / 3,
              minIncluded: false,
              maxIncluded: false,
              getTitlesWidget: (value, meta) => Text(
                value.toStringAsFixed(spread < 8 ? 1 : 0),
                style: type(10, color: muted),
              ),
            ),
          ),
          bottomTitles: AxisTitles(
            sideTitles: SideTitles(
              showTitles: true,
              reservedSize: 26,
              interval: duration / 3,
              getTitlesWidget: (value, meta) {
                final date = start.add(
                  Duration(milliseconds: (value * 60000).round()),
                );
                return Padding(
                  padding: const EdgeInsets.only(top: 10),
                  child: Text(
                    DateFormat(
                      end.difference(start).inDays > 1 ? 'MM/dd' : 'HH:mm',
                    ).format(date),
                    style: type(10, color: muted),
                  ),
                );
              },
            ),
          ),
        ),
        lineTouchData: LineTouchData(
          touchTooltipData: LineTouchTooltipData(
            fitInsideHorizontally: true,
            fitInsideVertically: true,
            getTooltipColor: (_) => ink,
            getTooltipItems: (spots) => spots
                .map(
                  (spot) => LineTooltipItem(
                    '${spot.y.toStringAsFixed(2)} ${metric.unit}\n${DateFormat('MM/dd HH:mm:ss').format(start.add(Duration(milliseconds: (spot.x * 60000).round())))}',
                    type(11, color: Colors.white),
                  ),
                )
                .toList(),
          ),
        ),
        lineBarsData: [
          LineChartBarData(
            spots: spots,
            isCurved: false,
            color: color,
            barWidth: 2.5,
            isStrokeCapRound: true,
            dotData: FlDotData(show: points.length == 1),
            belowBarData: BarAreaData(
              show: true,
              gradient: LinearGradient(
                begin: Alignment.topCenter,
                end: Alignment.bottomCenter,
                colors: [
                  color.withValues(alpha: .15),
                  color.withValues(alpha: .005),
                ],
              ),
            ),
          ),
        ],
      ),
      duration: const Duration(milliseconds: 240),
    );
  }
}

class ContourPainter extends CustomPainter {
  @override
  void paint(Canvas canvas, Size size) {
    final paint = Paint()
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1
      ..color = const Color(0xFFBCE7CD).withValues(alpha: .13);
    final center = Offset(size.width * .98, size.height * .5);
    for (var radius = 30.0; radius < 240; radius += 24) {
      canvas.drawOval(
        Rect.fromCenter(
          center: center,
          width: radius * 2,
          height: radius * 1.5,
        ),
        paint,
      );
    }
  }

  @override
  bool shouldRepaint(covariant CustomPainter oldDelegate) => false;
}

class PositionMap extends StatefulWidget {
  final Snapshot? snapshot;
  final List<TrackPoint> track;
  final bool live;
  final TileProvider? tileProvider;
  const PositionMap({
    super.key,
    required this.snapshot,
    required this.track,
    required this.live,
    this.tileProvider,
  });
  @override
  State<PositionMap> createState() => _PositionMapState();
}

class _PositionMapState extends State<PositionMap> {
  final controller = MapController();
  bool ready = false, following = true, tileError = false;
  LatLng? point;
  List<LatLng> trackPoints = const [];
  List<List<TrackPoint>> segments = const [];
  Map<TrackPoint, LatLng> mappedTrack = const {};
  LocationSource source = LocationSource.unknown;
  double? accuracy;

  @override
  void initState() {
    super.initState();
    updateDisplayCoordinates();
  }

  LatLng mapPoint(double lat, double lon) {
    final corrected = wgs84ToGcj02(lat, lon);
    return LatLng(corrected.latitude.clamp(-85.0, 85.0), corrected.longitude);
  }

  void updateDisplayCoordinates() {
    // Derive GCJ-02 values once per update; all model coordinates stay WGS-84.
    final usableTrack = widget.track
        .where((p) => p.coordinateSystem == 'WGS84')
        .toList();
    mappedTrack = {
      for (final p in usableTrack) p: mapPoint(p.latitude, p.longitude),
    };
    trackPoints = mappedTrack.values.toList(growable: false);
    segments = trackSegments(
      usableTrack,
      gapSeconds: max(120, (widget.snapshot?.interval ?? 2) * 3),
    );
    final snapshot = widget.snapshot;
    final hasLast =
        (snapshot?.usesLocation == true || snapshot?.hasPosition == true) &&
        snapshot?.lastLatitude != null &&
        snapshot?.lastLongitude != null &&
        snapshot?.coordinateSystem == 'WGS84';
    point = hasLast
        ? mapPoint(snapshot!.lastLatitude!, snapshot.lastLongitude!)
        : trackPoints.isEmpty
        ? null
        : trackPoints.last;
    source = hasLast
        ? snapshot!.locationSource
        : usableTrack.isEmpty
        ? LocationSource.unknown
        : usableTrack.last.source;
    accuracy = hasLast
        ? snapshot!.positionAccuracy
        : usableTrack.isEmpty
        ? null
        : usableTrack.last.accuracy;
  }

  @override
  void didUpdateWidget(PositionMap oldWidget) {
    super.didUpdateWidget(oldWidget);
    updateDisplayCoordinates();
    if (ready && following && point != null) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        final destination = point;
        if (mounted && ready && following && destination != null) {
          controller.move(destination, controller.camera.zoom);
        }
      });
    }
  }

  @override
  void dispose() {
    controller.dispose();
    super.dispose();
  }

  void fit() {
    if (!ready || trackPoints.isEmpty) return;
    setState(() => following = false);
    if (trackPoints.length == 1) {
      controller.move(trackPoints.single, 16);
      return;
    }
    controller.fitCamera(
      CameraFit.bounds(
        bounds: LatLngBounds.fromPoints(trackPoints),
        padding: const EdgeInsets.all(55),
        maxZoom: 17,
      ),
    );
  }

  @override
  Widget build(BuildContext context) => ClipRRect(
    borderRadius: BorderRadius.circular(26),
    child: Stack(
      children: [
        FlutterMap(
          mapController: controller,
          options: MapOptions(
            initialCenter: point ?? const LatLng(32, 105),
            initialZoom: point == null ? 4 : 16,
            minZoom: 2,
            maxZoom: 18,
            backgroundColor: const Color(0xFFE7EDE6),
            onMapReady: () => ready = true,
            onPositionChanged: (_, gesture) {
              if (gesture && following) setState(() => following = false);
            },
          ),
          children: [
            TileLayer(
              urlTemplate:
                  'https://webrd0{s}.is.autonavi.com/appmaptile?lang=zh_cn&size=1&scale=1&style=7&x={x}&y={y}&z={z}',
              subdomains: const ['1', '2', '3', '4'],
              userAgentPackageName: 'com.stm32.field_link',
              tileProvider: widget.tileProvider,
              maxZoom: 18,
              maxNativeZoom: 18,
              errorTileCallback: (_, error, stackTrace) {
                if (!tileError) {
                  WidgetsBinding.instance.addPostFrameCallback((_) {
                    if (mounted) setState(() => tileError = true);
                  });
                }
              },
            ),
            if (segments.any((segment) => segment.length > 1))
              PolylineLayer(
                polylines: [
                  for (final segment in segments.where(
                    (segment) => segment.length > 1,
                  ))
                    Polyline(
                      points: segment.map((p) => mappedTrack[p]!).toList(),
                      color: segment.first.source.coarse
                          ? amber
                          : widget.live
                          ? teal
                          : muted,
                      strokeWidth: segment.first.source.coarse ? 2 : 4,
                    ),
                ],
              ),
            if (point != null && accuracy != null)
              CircleLayer(
                circles: [
                  CircleMarker(
                    point: point!,
                    radius: accuracy!,
                    useRadiusInMeter: true,
                    color:
                        (!widget.live
                                ? muted
                                : source.coarse
                                ? amber
                                : teal)
                            .withValues(alpha: .12),
                    borderColor:
                        (!widget.live
                                ? muted
                                : source.coarse
                                ? amber
                                : teal)
                            .withValues(alpha: .5),
                    borderStrokeWidth: 1,
                  ),
                ],
              ),
            if (point != null)
              MarkerLayer(
                markers: [
                  Marker(
                    point: point!,
                    width: 68,
                    height: 68,
                    child: Container(
                      decoration: BoxDecoration(
                        color: teal.withValues(alpha: .14),
                        shape: BoxShape.circle,
                      ),
                      padding: const EdgeInsets.all(13),
                      child: Container(
                        decoration: BoxDecoration(
                          color: !widget.live
                              ? muted
                              : source.coarse
                              ? amber
                              : forest,
                          shape: BoxShape.circle,
                          border: Border.all(color: Colors.white, width: 3),
                          boxShadow: const [
                            BoxShadow(color: Color(0x24000000), blurRadius: 10),
                          ],
                        ),
                        child: Icon(
                          source == LocationSource.cell
                              ? Icons.cell_tower_rounded
                              : source == LocationSource.wifi
                              ? Icons.wifi_rounded
                              : Icons.satellite_alt_rounded,
                          color: Colors.white,
                          size: 21,
                        ),
                      ),
                    ),
                  ),
                ],
              ),
          ],
        ),
        Positioned(
          top: 15,
          left: 15,
          child: StatusPill(
            widget.live
                ? '${source.label} · ${source.coarse ? '粗定位' : '实时'}'
                : point == null
                ? '等待设备定位'
                : '上次有效位置',
            color: widget.live && !source.coarse ? teal : amber,
          ),
        ),
        if (tileError)
          Positioned(
            top: 52,
            left: 15,
            right: 15,
            child: Material(
              color: Colors.white.withValues(alpha: .95),
              borderRadius: BorderRadius.circular(12),
              child: Padding(
                padding: const EdgeInsets.all(10),
                child: Text(
                  '底图加载失败，请检查网络后重新打开地图',
                  style: type(11, color: amber),
                ),
              ),
            ),
          ),
        Positioned(
          right: 12,
          top: 15,
          child: Column(
            children: [
              _mapButton(Icons.add_rounded, '放大地图', () {
                if (ready) {
                  controller.move(
                    controller.camera.center,
                    (controller.camera.zoom + 1).clamp(2, 18),
                  );
                }
              }),
              const SizedBox(height: 5),
              _mapButton(Icons.remove_rounded, '缩小地图', () {
                if (ready) {
                  controller.move(
                    controller.camera.center,
                    (controller.camera.zoom - 1).clamp(2, 18),
                  );
                }
              }),
            ],
          ),
        ),
        Positioned(
          right: 12,
          bottom: 38,
          child: Column(
            children: [
              _mapButton(
                Icons.route_rounded,
                '查看全部轨迹',
                widget.track.isEmpty ? null : fit,
              ),
              const SizedBox(height: 8),
              _mapButton(
                following
                    ? Icons.my_location_rounded
                    : Icons.location_searching_rounded,
                '跟随设备位置',
                point == null
                    ? null
                    : () {
                        setState(() => following = true);
                        if (ready) controller.move(point!, 16);
                      },
                selected: following,
              ),
            ],
          ),
        ),
        if (point == null)
          const Center(
            child: Panel(
              padding: EdgeInsets.all(18),
              child: Text(
                '收到有效坐标后显示设备位置',
                style: TextStyle(color: muted, fontSize: 12),
              ),
            ),
          ),
        Positioned(
          bottom: 8,
          left: 12,
          child: Container(
            padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 3),
            color: Colors.white.withValues(alpha: .9),
            child: Text('© 高德地图', style: type(9, color: muted)),
          ),
        ),
      ],
    ),
  );
  Widget _mapButton(
    IconData icon,
    String tooltip,
    VoidCallback? action, {
    bool selected = false,
  }) => Material(
    color: selected ? forest : Colors.white,
    borderRadius: BorderRadius.circular(14),
    elevation: 1,
    shadowColor: Colors.black12,
    child: IconButton(
      tooltip: tooltip,
      onPressed: action,
      icon: Icon(icon, color: selected ? Colors.white : ink, size: 20),
      constraints: const BoxConstraints(minWidth: 44, minHeight: 44),
    ),
  );
}
