import 'dart:convert';
import 'dart:math';
import 'package:file_picker/file_picker.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_localizations/flutter_localizations.dart';
import 'package:intl/intl.dart';
import 'data.dart';
import 'device_defaults.dart';
import 'models.dart';
import 'widgets.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  SystemChrome.setSystemUIOverlayStyle(
    const SystemUiOverlayStyle(
      statusBarColor: Colors.transparent,
      statusBarIconBrightness: Brightness.dark,
      systemNavigationBarColor: Colors.white,
      systemNavigationBarIconBrightness: Brightness.dark,
    ),
  );
  runApp(const FieldLinkApp());
}

class FieldLinkApp extends StatefulWidget {
  final MonitorController? controller;
  const FieldLinkApp({super.key, this.controller});
  @override
  State<FieldLinkApp> createState() => _FieldLinkAppState();
}

class _FieldLinkAppState extends State<FieldLinkApp> {
  late final controller = widget.controller ?? MonitorController();
  @override
  void initState() {
    super.initState();
    controller.initialize();
  }

  @override
  void dispose() {
    if (widget.controller == null) controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => MaterialApp(
    debugShowCheckedModeBanner: false,
    title: '观测 · FieldLink',
    locale: const Locale('zh', 'CN'),
    supportedLocales: const [Locale('zh', 'CN'), Locale('en')],
    localizationsDelegates: GlobalMaterialLocalizations.delegates,
    theme: ThemeData(
      useMaterial3: true,
      scaffoldBackgroundColor: canvas,
      colorScheme: ColorScheme.fromSeed(
        seedColor: forest,
        primary: forest,
        surface: Colors.white,
        onSurface: ink,
      ),
      textTheme: ThemeData.light().textTheme.apply(
        bodyColor: ink,
        displayColor: ink,
      ),
      splashFactory: InkSparkle.splashFactory,
      filledButtonTheme: FilledButtonThemeData(
        style: FilledButton.styleFrom(
          minimumSize: const Size(0, 48),
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(16),
          ),
        ),
      ),
      outlinedButtonTheme: OutlinedButtonThemeData(
        style: OutlinedButton.styleFrom(
          minimumSize: const Size(0, 48),
          side: const BorderSide(color: line),
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(16),
          ),
        ),
      ),
      inputDecorationTheme: InputDecorationTheme(
        filled: true,
        fillColor: canvas,
        border: OutlineInputBorder(
          borderRadius: BorderRadius.circular(16),
          borderSide: BorderSide.none,
        ),
        contentPadding: const EdgeInsets.symmetric(
          horizontal: 16,
          vertical: 16,
        ),
      ),
      snackBarTheme: SnackBarThemeData(
        backgroundColor: ink,
        behavior: SnackBarBehavior.floating,
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(14)),
      ),
    ),
    home: MonitorShell(controller: controller),
  );
}

class MonitorShell extends StatefulWidget {
  final MonitorController controller;
  const MonitorShell({super.key, required this.controller});
  @override
  State<MonitorShell> createState() => _MonitorShellState();
}

class _MonitorShellState extends State<MonitorShell> {
  int page = 0;
  bool _initialSetupShown = false;
  MonitorController get c => widget.controller;
  @override
  void initState() {
    super.initState();
    c.addListener(_offerInitialSetup);
    _offerInitialSetup();
  }

  void _offerInitialSetup() {
    if (c.loading || _initialSetupShown) return;
    _initialSetupShown = true;
    if (!c.config.configured) {
      WidgetsBinding.instance.addPostFrameCallback((_) {
        if (mounted) settings();
      });
    }
  }

  @override
  void dispose() {
    c.removeListener(_offerInitialSetup);
    super.dispose();
  }

  void go(int value) {
    setState(() => page = value);
  }

  void snack(String text) {
    if (mounted) {
      ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(text)));
    }
  }

  Future<void> settings({ConnectionConfig? connection, bool add = false}) =>
      showModalBottomSheet<void>(
        context: context,
        isScrollControlled: true,
        backgroundColor: Colors.white,
        showDragHandle: true,
        builder: (_) => ConnectionSheet(
          controller: c,
          initialConfig: add
              ? const ConnectionConfig()
              : connection ?? c.config,
        ),
      );
  Future<void> devices() => showModalBottomSheet<void>(
    context: context,
    isScrollControlled: true,
    backgroundColor: Colors.white,
    showDragHandle: true,
    builder: (_) => DeviceSwitcherSheet(controller: c),
  );
  Future<void> export({bool positions = false}) async {
    if (positions ? c.track.isEmpty : c.history.isEmpty) return;
    final metric = c.metric;
    final csv = positions
        ? trackCsv(c.track)
        : historyCsv(metric, c.history, c.track);
    try {
      final saved = await FilePicker.platform.saveFile(
        dialogTitle: '保存历史数据',
        fileName:
            'FieldLink_${positions ? 'location' : metric.key}_${DateFormat('yyyyMMdd_HHmmss').format(DateTime.now())}.csv',
        type: FileType.custom,
        allowedExtensions: ['csv'],
        bytes: Uint8List.fromList(utf8.encode(csv)),
      );
      if (saved != null) snack('历史数据已导出');
    } catch (_) {
      snack('导出失败，请重新选择保存位置');
    }
  }

  bool get live =>
      c.current?.online == true &&
      c.current!.isFresh(DateTime.now()) &&
      !c.cached &&
      c.error == null;
  String get status => !c.config.configured
      ? '待连接'
      : c.cached
      ? '本机缓存'
      : c.current?.online == null
      ? '连接中'
      : c.current!.online!
      ? '设备在线'
      : '设备离线';
  Color get statusColor => live ? teal : muted;
  Widget get refreshButton => IconButton.filledTonal(
    tooltip: '刷新数据',
    onPressed: c.refreshing ? null : c.refresh,
    style: IconButton.styleFrom(
      backgroundColor: Colors.white,
      fixedSize: const Size(48, 48),
      side: const BorderSide(color: line),
    ),
    icon: c.refreshing
        ? const SizedBox(
            width: 18,
            height: 18,
            child: CircularProgressIndicator(strokeWidth: 2),
          )
        : const Icon(Icons.refresh_rounded, size: 22),
  );

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: c,
    builder: (context, _) => Scaffold(
      body: SafeArea(
        child: Center(
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxWidth: 680),
            child: c.loading
                ? const Center(child: CircularProgressIndicator())
                : switch (page) {
                    0 => overview(),
                    1 => historyPage(),
                    2 => mapPage(),
                    _ => devicePage(),
                  },
          ),
        ),
      ),
      bottomNavigationBar: Container(
        decoration: const BoxDecoration(
          color: Colors.white,
          border: Border(top: BorderSide(color: line)),
        ),
        child: SafeArea(
          top: false,
          child: Padding(
            padding: const EdgeInsets.fromLTRB(16, 8, 16, 10),
            child: Row(
              children: [
                nav(
                  0,
                  Icons.space_dashboard_outlined,
                  Icons.space_dashboard_rounded,
                  '概览',
                ),
                nav(
                  1,
                  Icons.show_chart_rounded,
                  Icons.show_chart_rounded,
                  '历史',
                ),
                nav(2, Icons.map_outlined, Icons.map_rounded, '地图'),
                nav(3, Icons.sensors_outlined, Icons.sensors_rounded, '设备'),
              ],
            ),
          ),
        ),
      ),
    ),
  );
  Widget nav(int value, IconData icon, IconData selected, String label) =>
      Expanded(
        child: Semantics(
          selected: page == value,
          button: true,
          label: label,
          child: InkWell(
            onTap: () => go(value),
            borderRadius: BorderRadius.circular(16),
            child: Padding(
              padding: const EdgeInsets.symmetric(vertical: 4),
              child: Column(
                mainAxisSize: MainAxisSize.min,
                children: [
                  AnimatedContainer(
                    duration: const Duration(milliseconds: 180),
                    width: 52,
                    height: 32,
                    decoration: BoxDecoration(
                      color: page == value
                          ? const Color(0xFFEAF2EA)
                          : Colors.transparent,
                      borderRadius: BorderRadius.circular(12),
                    ),
                    child: Icon(
                      page == value ? selected : icon,
                      size: 21,
                      color: page == value ? forest : muted,
                    ),
                  ),
                  const SizedBox(height: 4),
                  Text(
                    label,
                    style: type(
                      11,
                      color: page == value ? forest : muted,
                      weight: page == value ? FontWeight.w600 : FontWeight.w400,
                    ),
                  ),
                ],
              ),
            ),
          ),
        ),
      );
  Widget scroll(List<Widget> children) => RefreshIndicator(
    onRefresh: () async {
      await c.refresh();
      await c.loadHistory();
    },
    color: forest,
    child: ListView(
      padding: const EdgeInsets.fromLTRB(20, 12, 20, 24),
      physics: const AlwaysScrollableScrollPhysics(),
      children: children,
    ),
  );
  Widget? notice() {
    final text =
        c.error ??
        (!c.config.configured
            ? '连接设备后，温湿度和定位数据会显示在这里'
            : c.current?.sampleTime == null
            ? '设备尚无上报数据，请检查终端的网络连接'
            : !c.current!.isFresh(DateTime.now())
            ? '上报暂未更新，当前显示上次有效记录'
            : null);
    if (text == null) return null;
    return Padding(
      padding: const EdgeInsets.only(bottom: 14),
      child: GestureDetector(
        onTap: () => c.error == null ? go(3) : c.refresh(),
        child: Container(
          padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 10),
          decoration: BoxDecoration(
            color: const Color(0xFFEEEFE8),
            borderRadius: BorderRadius.circular(13),
          ),
          child: Row(
            children: [
              Icon(
                c.error == null
                    ? Icons.info_outline_rounded
                    : Icons.wifi_off_rounded,
                size: 16,
                color: muted,
              ),
              const SizedBox(width: 8),
              Expanded(
                child: Text(text, style: type(11, color: muted)),
              ),
              const Icon(Icons.chevron_right_rounded, color: muted, size: 16),
            ],
          ),
        ),
      ),
    );
  }

  Widget overview() {
    final s = c.current;
    final message = notice();
    return scroll([
      PageHeading('环境概览', action: refreshButton),
      if (!c.config.configured) ...[
        Panel(
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              const Icon(Icons.link_rounded, color: forest, size: 28),
              const SizedBox(height: 14),
              Text('连接你的设备', style: type(21, weight: FontWeight.w600)),
              const SizedBox(height: 8),
              Text(
                '填写设备名称和 Token，开始查看真实观测与定位记录。',
                style: type(12, color: muted),
              ),
              const SizedBox(height: 16),
              FilledButton.icon(
                onPressed: settings,
                icon: const Icon(Icons.add_link),
                label: const Text('连接设备'),
              ),
            ],
          ),
        ),
        const SizedBox(height: 18),
      ],
      Row(
        children: [
          Container(
            width: 38,
            height: 38,
            decoration: BoxDecoration(
              color: const Color(0xFFE7EDE3),
              borderRadius: BorderRadius.circular(12),
            ),
            child: const Icon(Icons.sensors_rounded, size: 21, color: forest),
          ),
          const SizedBox(width: 10),
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('便携监测终端', style: type(13, weight: FontWeight.w600)),
                const SizedBox(height: 3),
                Text(
                  c.config.configured ? c.config.deviceName : '尚未连接设备',
                  style: type(10, color: muted),
                ),
              ],
            ),
          ),
          StatusPill(status, color: statusColor),
        ],
      ),
      const SizedBox(height: 18),
      if (c.savedDevices.isNotEmpty) ...[
        Align(
          alignment: Alignment.centerRight,
          child: TextButton.icon(
            onPressed: devices,
            icon: const Icon(Icons.swap_horiz_rounded, size: 19),
            label: const Text('切换设备'),
          ),
        ),
      ],
      if (message != null) message,
      ClipRRect(
        borderRadius: BorderRadius.circular(28),
        child: Container(
          color: forest,
          child: CustomPaint(
            painter: ContourPainter(),
            child: Padding(
              padding: const EdgeInsets.all(24),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Row(
                    mainAxisAlignment: MainAxisAlignment.spaceBetween,
                    children: [
                      Text(
                        live ? '当前温度' : '最近一次温度',
                        style: type(13, color: mint),
                      ),
                      const Icon(
                        Icons.thermostat_outlined,
                        size: 22,
                        color: mint,
                      ),
                    ],
                  ),
                  const SizedBox(height: 14),
                  Row(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Flexible(
                        child: Text(
                          valueText(s?.temperature),
                          style: type(
                            62,
                            color: Colors.white,
                            weight: FontWeight.w400,
                            spacing: -2,
                          ),
                          maxLines: 1,
                        ),
                      ),
                      Padding(
                        padding: const EdgeInsets.only(top: 10, left: 6),
                        child: Text('°C', style: type(23, color: mint)),
                      ),
                    ],
                  ),
                  const SizedBox(height: 7),
                  Text(
                    s?.temperature != null ? '环境数据，尽在掌握' : '等待有效温湿度上报',
                    style: type(12, color: mint.withValues(alpha: .85)),
                  ),
                  const SizedBox(height: 21),
                  Container(
                    height: 1,
                    color: Colors.white.withValues(alpha: .12),
                  ),
                  const SizedBox(height: 14),
                  Row(
                    children: [
                      Icon(
                        Icons.schedule_rounded,
                        size: 13,
                        color: mint.withValues(alpha: .8),
                      ),
                      const SizedBox(width: 6),
                      Expanded(
                        child: Text(
                          '更新 ${timeText(s?.sampleTime)}',
                          style: type(10, color: mint),
                        ),
                      ),
                      Text(
                        s == null ? '默认 2 秒上报' : '${s.interval} 秒上报',
                        style: type(10, color: mint),
                      ),
                    ],
                  ),
                ],
              ),
            ),
          ),
        ),
      ),
      const SizedBox(height: 14),
      LayoutBuilder(
        builder: (context, constraints) => GridView.count(
          crossAxisCount: 2,
          shrinkWrap: true,
          physics: const NeverScrollableScrollPhysics(),
          crossAxisSpacing: 12,
          mainAxisSpacing: 12,
          childAspectRatio: constraints.maxWidth < 360 ? 1.48 : 1.66,
          children: [
            MetricTile(
              label: '相对湿度',
              value: valueText(s?.humidity),
              unit: '%RH',
              icon: Icons.water_drop_outlined,
              color: const Color(0xFF60909B),
              onTap: () {
                c.loadHistory(selectedMetric: Metric.humidity);
                go(1);
              },
            ),
            MetricTile(
              label: '海拔高度',
              value: valueText(s?.altitude),
              unit: 'm',
              icon: Icons.landscape_outlined,
              color: amber,
              onTap: () {
                c.loadHistory(selectedMetric: Metric.altitude);
                go(1);
              },
            ),
            MetricTile(
              label: '地面速度',
              value: valueText(s?.speed),
              unit: 'm/s',
              icon: Icons.speed_rounded,
              onTap: () {
                c.loadHistory(selectedMetric: Metric.speed);
                go(1);
              },
            ),
            MetricTile(
              label: '蜂窝信号',
              value: s?.csq == null ? '—' : '${s!.csq}',
              unit: '/ 31',
              icon: Icons.network_cell_rounded,
              color: const Color(0xFF899A65),
              onTap: () => go(3),
            ),
          ],
        ),
      ),
      const SizedBox(height: 18),
      Panel(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                Expanded(
                  child: Text(
                    '${c.metric.label}趋势',
                    style: type(16, weight: FontWeight.w600),
                  ),
                ),
                TextButton(
                  onPressed: () => go(1),
                  child: const Text('查看历史 →', style: TextStyle(fontSize: 11)),
                ),
              ],
            ),
            const SizedBox(height: 4),
            Text(
              '${rangeLabel(c.range)} · 观测记录',
              style: type(10, color: muted),
            ),
            const SizedBox(height: 20),
            SizedBox(
              height: 128,
              child: HistoryChart(
                points: c.history,
                metric: c.metric,
                start: c.historyEnd.subtract(c.range),
                end: c.historyEnd,
                compact: true,
                interval: s?.interval ?? 2,
              ),
            ),
          ],
        ),
      ),
      const SizedBox(height: 14),
      InkWell(
        onTap: () => go(2),
        borderRadius: BorderRadius.circular(24),
        child: Panel(
          child: Row(
            children: [
              Container(
                width: 42,
                height: 42,
                decoration: BoxDecoration(
                  color: const Color(0xFFEDF3EB),
                  borderRadius: BorderRadius.circular(14),
                ),
                child: const Icon(
                  Icons.near_me_outlined,
                  color: teal,
                  size: 20,
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      s?.positionValidAt(DateTime.now()) == true
                          ? '查看设备位置'
                          : '等待设备定位',
                      style: type(14, weight: FontWeight.w500),
                    ),
                    const SizedBox(height: 5),
                    Text(
                      s?.positionValidAt(DateTime.now()) == true
                          ? '${s!.latitude!.toStringAsFixed(5)}, ${s.longitude!.toStringAsFixed(5)}'
                          : '有效位置会显示在地图上',
                      style: type(10, color: muted),
                    ),
                  ],
                ),
              ),
              const Icon(Icons.chevron_right_rounded, size: 20, color: muted),
            ],
          ),
        ),
      ),
    ]);
  }

  static String rangeLabel(Duration value) => value.inDays == 7
      ? '最近 7 天'
      : value.inHours == 24
      ? '最近 24 小时'
      : '最近 1 小时';
  Widget historyPage() {
    final points = c.history;
    final minValue = points.isEmpty
        ? null
        : points.map((p) => p.value).reduce(min);
    final maxValue = points.isEmpty
        ? null
        : points.map((p) => p.value).reduce(max);
    final average = points.isEmpty
        ? null
        : points.fold<double>(0, (total, p) => total + p.value) / points.length;
    return scroll([
      PageHeading(
        '历史曲线',
        eyebrow: 'OBSERVATION / 观测记录',
        action: IconButton.filledTonal(
          tooltip: '导出 CSV',
          onPressed: points.isEmpty ? null : export,
          style: IconButton.styleFrom(
            backgroundColor: Colors.white,
            fixedSize: const Size(48, 48),
            side: const BorderSide(color: line),
          ),
          icon: const Icon(Icons.file_download_outlined, size: 21),
        ),
      ),
      Text('回看环境与位置的每一次变化', style: type(12, color: muted)),
      const SizedBox(height: 22),
      Row(
        children: Metric.values
            .map(
              (m) => Expanded(
                child: Padding(
                  padding: const EdgeInsets.only(right: 4),
                  child: TextButton(
                    onPressed: () => c.loadHistory(selectedMetric: m),
                    style: TextButton.styleFrom(
                      backgroundColor: c.metric == m ? forest : Colors.white,
                      foregroundColor: c.metric == m ? Colors.white : muted,
                      padding: const EdgeInsets.symmetric(vertical: 12),
                      shape: RoundedRectangleBorder(
                        borderRadius: BorderRadius.circular(14),
                      ),
                    ),
                    child: Text(m.label, style: const TextStyle(fontSize: 12)),
                  ),
                ),
              ),
            )
            .toList(),
      ),
      const SizedBox(height: 16),
      Container(
        padding: const EdgeInsets.all(4),
        decoration: BoxDecoration(
          color: const Color(0xFFE9EDE6),
          borderRadius: BorderRadius.circular(13),
        ),
        child: Row(
          children:
              [
                const Duration(hours: 1),
                const Duration(hours: 24),
                const Duration(days: 7),
              ].map((r) {
                return Expanded(
                  child: InkWell(
                    onTap: () => c.loadHistory(selectedRange: r),
                    borderRadius: BorderRadius.circular(10),
                    child: Container(
                      padding: const EdgeInsets.symmetric(vertical: 10),
                      decoration: BoxDecoration(
                        color: r == c.range ? Colors.white : Colors.transparent,
                        borderRadius: BorderRadius.circular(10),
                      ),
                      child: Text(
                        r.inDays == 7 ? '7 天' : '${r.inHours} 小时',
                        textAlign: TextAlign.center,
                        style: type(
                          12,
                          color: r == c.range ? ink : muted,
                          weight: r == c.range
                              ? FontWeight.w600
                              : FontWeight.w400,
                        ),
                      ),
                    ),
                  ),
                );
              }).toList(),
        ),
      ),
      const SizedBox(height: 18),
      Panel(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                Expanded(
                  child: Text(
                    '${c.metric.label}变化',
                    style: type(16, weight: FontWeight.w600),
                  ),
                ),
                StatusPill(
                  c.historyError != null ? '本机记录' : '云端记录',
                  color: teal,
                ),
              ],
            ),
            const SizedBox(height: 16),
            Row(
              crossAxisAlignment: CrossAxisAlignment.baseline,
              textBaseline: TextBaseline.alphabetic,
              children: [
                Text(
                  valueText(points.isEmpty ? null : points.last.value),
                  style: type(38, weight: FontWeight.w500, spacing: -1),
                ),
                const SizedBox(width: 8),
                Text(c.metric.unit, style: type(13, color: muted)),
                const Spacer(),
                Text('最新记录', style: type(10, color: muted)),
              ],
            ),
            const SizedBox(height: 26),
            SizedBox(
              height: 225,
              child: c.historyLoading
                  ? const Center(
                      child: CircularProgressIndicator(strokeWidth: 2),
                    )
                  : HistoryChart(
                      points: points,
                      metric: c.metric,
                      start: c.historyEnd.subtract(c.range),
                      end: c.historyEnd,
                      interval: c.current?.interval ?? 2,
                    ),
            ),
            const SizedBox(height: 14),
            Text('轻触曲线查看时间与数值', style: type(10, color: muted)),
          ],
        ),
      ),
      if (c.historyError != null)
        Padding(
          padding: const EdgeInsets.only(top: 10),
          child: TextButton.icon(
            onPressed: c.loadHistory,
            icon: const Icon(Icons.refresh_rounded, size: 16),
            label: Text(c.historyError!, style: const TextStyle(fontSize: 11)),
          ),
        ),
      const SizedBox(height: 16),
      Panel(
        padding: const EdgeInsets.symmetric(vertical: 20, horizontal: 12),
        child: Row(
          children: [
            stat('最低', minValue),
            stat('平均', average),
            stat('最高', maxValue),
          ],
        ),
      ),
      const SizedBox(height: 18),
      Row(
        children: [
          Text('共 ${points.length} 条记录', style: type(11, color: muted)),
          const Spacer(),
          Text(
            DateFormat('MM/dd HH:mm').format(c.historyEnd),
            style: type(11, color: muted),
          ),
        ],
      ),
      const SizedBox(height: 8),
      Text('时间以手机本地时区显示，导出保留全部原始记录。', style: type(10, color: muted)),
    ]);
  }

  Widget stat(String label, double? value) => Expanded(
    child: Column(
      children: [
        Text(label, style: type(11, color: muted)),
        const SizedBox(height: 8),
        Text(valueText(value), style: type(21, weight: FontWeight.w500)),
        const SizedBox(height: 4),
        Text(c.metric.unit, style: type(10, color: muted)),
      ],
    ),
  );
  Widget mapPage() {
    final s = c.current;
    final lat =
        (s?.usesLocation == true || s?.hasPosition == true) &&
            s?.lastLatitude != null &&
            s?.coordinateSystem == 'WGS84'
        ? s!.lastLatitude
        : c.track.isEmpty
        ? null
        : c.track.last.latitude;
    final lon =
        (s?.usesLocation == true || s?.hasPosition == true) &&
            s?.lastLongitude != null &&
            s?.coordinateSystem == 'WGS84'
        ? s!.lastLongitude
        : c.track.isEmpty
        ? null
        : c.track.last.longitude;
    return Padding(
      padding: const EdgeInsets.fromLTRB(20, 12, 20, 16),
      child: Column(
        children: [
          PageHeading(
            '设备地图',
            eyebrow: 'LOCATION / 实时位置',
            action: Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                IconButton(
                  tooltip: '导出定位 CSV',
                  onPressed: c.track.isEmpty
                      ? null
                      : () => export(positions: true),
                  icon: const Icon(Icons.file_download_outlined),
                ),
                refreshButton,
              ],
            ),
          ),
          Row(
            children: [
              StatusPill(
                live && s?.positionValidAt(DateTime.now()) == true
                    ? '有效定位'
                    : '等待有效定位',
                color: live && s?.positionValidAt(DateTime.now()) == true
                    ? teal
                    : muted,
              ),
              const SizedBox(width: 10),
              Expanded(
                child: Text(
                  '最近 24 小时 · ${c.track.length} 个轨迹点',
                  style: type(10, color: muted),
                  textAlign: TextAlign.right,
                ),
              ),
            ],
          ),
          const SizedBox(height: 16),
          Expanded(
            child: PositionMap(
              snapshot: s,
              track: c.track,
              live: live && s?.positionValidAt(DateTime.now()) == true,
            ),
          ),
          const SizedBox(height: 14),
          Panel(
            padding: const EdgeInsets.all(17),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Row(
                  children: [
                    const Icon(
                      Icons.location_on_outlined,
                      color: teal,
                      size: 18,
                    ),
                    const SizedBox(width: 6),
                    Expanded(
                      child: Text(
                        live && s?.positionValidAt(DateTime.now()) == true
                            ? '终端当前位置'
                            : lat == null
                            ? '暂无设备坐标'
                            : '上次有效位置',
                        style: type(13, weight: FontWeight.w600),
                      ),
                    ),
                    IconButton(
                      tooltip: '复制经纬度',
                      onPressed: lat == null
                          ? null
                          : () {
                              Clipboard.setData(
                                ClipboardData(
                                  text:
                                      '${lat.toStringAsFixed(7)},${lon!.toStringAsFixed(7)}',
                                ),
                              );
                              snack('经纬度已复制');
                            },
                      icon: const Icon(Icons.copy_rounded, size: 16),
                      visualDensity: VisualDensity.compact,
                    ),
                  ],
                ),
                Row(
                  children: [
                    Expanded(
                      child: Text(
                        '纬度  ${valueText(lat, digits: 6)}',
                        style: type(11, color: muted),
                      ),
                    ),
                    Expanded(
                      child: Text(
                        '经度  ${valueText(lon, digits: 6)}',
                        style: type(11, color: muted),
                        textAlign: TextAlign.right,
                      ),
                    ),
                  ],
                ),
                const SizedBox(height: 10),
                Text(
                  '${s?.locationSource.label ?? (c.track.isEmpty ? '定位来源未知' : c.track.last.source.label)} · '
                  '${s?.positionAccuracy == null ? '精度未知' : '${s!.accuracyEstimated ? '估计 ' : ''}${s.positionAccuracy!.round()} m'} · '
                  '${s?.positionAgeAt(DateTime.now())?.inSeconds ?? (c.track.isEmpty ? '--' : DateTime.now().difference(c.track.last.time).inSeconds)} 秒前',
                  style: type(10, color: muted),
                ),
                const SizedBox(height: 6),
                Row(
                  children: [
                    Expanded(
                      child: Text(
                        '海拔 ${valueText(s?.altitude)} m  ·  速度 ${valueText(s?.speed)} m/s',
                        style: type(10, color: muted),
                      ),
                    ),
                    Text(
                      timeText(
                        s?.positionTime ??
                            (c.track.isEmpty ? null : c.track.last.time),
                      ),
                      style: type(10, color: muted),
                    ),
                  ],
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }

  Widget devicePage() {
    final s = c.current;
    return scroll([
      PageHeading(
        '我的设备',
        eyebrow: 'DEVICE / 设备管理',
        action: IconButton.filledTonal(
          tooltip: '连接设置',
          onPressed: settings,
          style: IconButton.styleFrom(
            backgroundColor: Colors.white,
            fixedSize: const Size(48, 48),
            side: const BorderSide(color: line),
          ),
          icon: const Icon(Icons.tune_rounded, size: 21),
        ),
      ),
      Panel(
        color: const Color(0xFFE9EFE4),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                Container(
                  width: 50,
                  height: 50,
                  decoration: BoxDecoration(
                    color: Colors.white.withValues(alpha: .7),
                    borderRadius: BorderRadius.circular(16),
                  ),
                  child: const Icon(
                    Icons.sensors_rounded,
                    color: forest,
                    size: 28,
                  ),
                ),
                const Spacer(),
                StatusPill(status, color: statusColor),
              ],
            ),
            const SizedBox(height: 22),
            Text('便携监测终端', style: type(22, weight: FontWeight.w600)),
            const SizedBox(height: 8),
            Text('STM32F411 · EG800K · SHT31', style: type(11, color: muted)),
            const SizedBox(height: 22),
            Row(
              children: [
                Expanded(
                  child: Text(
                    c.config.configured ? c.config.deviceName : '尚未绑定真实设备',
                    style: type(12, color: forest),
                  ),
                ),
                Text('4G / GNSS', style: type(10, color: muted, spacing: 1)),
              ],
            ),
          ],
        ),
      ),
      const SizedBox(height: 18),
      Panel(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('多设备管理', style: type(16, weight: FontWeight.w600)),
            const SizedBox(height: 10),
            Text(
              '已保存 ${c.savedDevices.length} 台设备，可直接切换，无需重复填写参数。',
              style: type(11, color: muted),
            ),
            const SizedBox(height: 14),
            Wrap(
              spacing: 10,
              runSpacing: 8,
              children: [
                FilledButton.icon(
                  onPressed: devices,
                  icon: const Icon(Icons.swap_horiz_rounded, size: 19),
                  label: const Text('历史绑定设备'),
                ),
                OutlinedButton.icon(
                  onPressed: () => settings(add: true),
                  icon: const Icon(Icons.add_rounded, size: 19),
                  label: const Text('添加设备'),
                ),
              ],
            ),
          ],
        ),
      ),
      const SizedBox(height: 18),
      Panel(
        child: Column(
          children: [
            listRow(
              Icons.link_rounded,
              '连接设置',
              c.config.configured ? '修改当前设备参数' : '填写设备名称和 Token',
              onTap: settings,
            ),
            const SizedBox(height: 18),
            listRow(
              Icons.timer_outlined,
              'App 刷新间隔',
              '${c.config.refreshSeconds} 秒',
            ),
            const SizedBox(height: 18),
            listRow(
              Icons.cloud_upload_outlined,
              '终端上报周期',
              s?.properties['report_interval']?.value == null
                  ? '等待设备上报'
                  : '${s!.interval} 秒',
            ),
          ],
        ),
      ),
      const SizedBox(height: 18),
      Panel(
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('终端状态', style: type(16, weight: FontWeight.w600)),
            const SizedBox(height: 20),
            listRow(
              Icons.water_drop_outlined,
              '温湿度采集',
              s?.sampleTime == null
                  ? '等待上报'
                  : s?.temperature != null && s?.humidity != null
                  ? '有效'
                  : '无效',
            ),
            const SizedBox(height: 18),
            listRow(
              Icons.satellite_alt_outlined,
              '设备定位',
              s?.positionValidAt(DateTime.now()) == true
                  ? s!.locationSource.label
                  : '尚未定位',
            ),
            if (s?.gnssStatus != null) ...[
              const SizedBox(height: 18),
              listRow(
                Icons.satellite_alt_outlined,
                '已用 / 可见卫星',
                '${number(s!.gnssStatus!['satellites_used'])?.toInt() == -1 ? '--' : s.gnssStatus!['satellites_used'] ?? '--'} / '
                    '${number(s.gnssStatus!['satellites_visible'])?.toInt() == -1 ? '--' : s.gnssStatus!['satellites_visible'] ?? '--'}',
              ),
            ],
            const SizedBox(height: 18),
            listRow(
              Icons.network_cell_rounded,
              '蜂窝信号 CSQ',
              s?.csq == null ? '未知' : '${s!.csq} / 31',
            ),
            const SizedBox(height: 18),
            listRow(
              Icons.cell_tower_rounded,
              '蜂窝网络',
              s?.sampleTime == null
                  ? '等待上报'
                  : s!.flag('network_registered')
                  ? '已注册'
                  : '未注册',
            ),
            const SizedBox(height: 18),
            listRow(
              Icons.cloud_done_outlined,
              '云端连接',
              s?.online == null
                  ? '未知'
                  : s!.online!
                  ? '在线'
                  : '离线',
            ),
          ],
        ),
      ),
      const SizedBox(height: 18),
      Panel(
        child: Column(
          children: [
            listRow(
              Icons.delete_outline_rounded,
              '清除本机缓存',
              '保留云端记录',
              onTap: () async {
                await c.clearCache();
                snack('本机缓存已清除');
              },
            ),
            const SizedBox(height: 18),
            listRow(
              Icons.info_outline_rounded,
              '关于应用',
              'FieldLink 1.2.0',
              onTap: () => showDialog<void>(
                context: context,
                builder: (_) => AlertDialog(
                  title: const Text('观测 · FieldLink'),
                  content: const Text(
                    '基于 STM32 与移远 EG800K 的\n4G 定位与环境监测物联网系统\n\n通过 OneNET 接收终端数据。\n地图使用高德在线底图，显示坐标为 GCJ-02；原始监测数据保留 WGS-84。\nApp 在前台定时刷新，本机记录保存 30 天。',
                  ),
                  actions: [
                    TextButton(
                      onPressed: () => Navigator.pop(context),
                      child: const Text('知道了'),
                    ),
                  ],
                ),
              ),
            ),
          ],
        ),
      ),
      const SizedBox(height: 24),
      Center(
        child: Text(
          'FIELDLINK  /  让每一次观测都有迹可循',
          style: type(9, color: muted, spacing: 1),
        ),
      ),
    ]);
  }

  Widget listRow(
    IconData icon,
    String label,
    String value, {
    VoidCallback? onTap,
  }) => InkWell(
    onTap: onTap,
    borderRadius: BorderRadius.circular(10),
    child: Padding(
      padding: const EdgeInsets.symmetric(vertical: 3),
      child: Row(
        children: [
          Icon(icon, color: muted, size: 19),
          const SizedBox(width: 12),
          Expanded(child: Text(label, style: type(12))),
          Flexible(
            child: Text(
              value,
              style: type(11, color: muted),
              textAlign: TextAlign.right,
            ),
          ),
          if (onTap != null) ...[
            const SizedBox(width: 5),
            const Icon(Icons.chevron_right_rounded, size: 16, color: muted),
          ],
        ],
      ),
    ),
  );
}

class ConnectionSheet extends StatefulWidget {
  final MonitorController controller;
  final ConnectionConfig initialConfig;
  const ConnectionSheet({
    super.key,
    required this.controller,
    this.initialConfig = const ConnectionConfig(),
  });
  @override
  State<ConnectionSheet> createState() => _ConnectionSheetState();
}

class _ConnectionSheetState extends State<ConnectionSheet> {
  late final device = TextEditingController(
    text: widget.initialConfig.deviceName,
  );
  late final token = TextEditingController(text: widget.initialConfig.token);
  late int refresh = widget.initialConfig.refreshSeconds;
  List<int> get refreshOptions =>
      ({1, 2, 5, 10, 15, 30, 60, refresh}.toList()..sort());
  bool hidden = true, saving = false;
  String? error;
  @override
  void dispose() {
    device.dispose();
    token.dispose();
    super.dispose();
  }

  Future<void> importFile() async {
    try {
      final selected = await FilePicker.platform.pickFiles(
        type: FileType.custom,
        allowedExtensions: ['json'],
        withData: true,
      );
      if (selected == null) return;
      final bytes = selected.files.single.bytes;
      if (bytes == null || bytes.length > 65536) throw const FormatException();
      final config = ConnectionConfig.decode(
        utf8.decode(bytes).replaceFirst('\uFEFF', ''),
      );
      if (!mounted) return;
      final validation = config.validate();
      if (validation != null) {
        setState(() => error = validation);
        return;
      }
      device.text = config.deviceName;
      token.text = config.token;
      setState(() {
        refresh = config.refreshSeconds;
        error = null;
      });
    } catch (_) {
      if (mounted) {
        setState(() => error = '导入失败，请选择包含 device_name 和 token 的 JSON 文件');
      }
    }
  }

  Future<void> save() async {
    setState(() {
      saving = true;
      error = null;
    });
    try {
      await widget.controller.configure(
        ConnectionConfig(
          productId: defaultProductId,
          deviceName: device.text.trim(),
          token: token.text.trim(),
          refreshSeconds: refresh,
        ),
      );
      if (mounted) Navigator.pop(context);
    } on CloudException catch (e) {
      if (mounted) setState(() => error = e.message);
    } catch (_) {
      if (mounted) setState(() => error = '连接参数保存失败，请重试');
    } finally {
      if (mounted) setState(() => saving = false);
    }
  }

  @override
  Widget build(BuildContext context) => ConstrainedBox(
    constraints: BoxConstraints(
      maxHeight: MediaQuery.sizeOf(context).height * .92,
    ),
    child: Padding(
      padding: EdgeInsets.only(bottom: MediaQuery.viewInsetsOf(context).bottom),
      child: SingleChildScrollView(
        padding: const EdgeInsets.fromLTRB(24, 4, 24, 28),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          mainAxisSize: MainAxisSize.min,
          children: [
            Text(
              widget.initialConfig.configured ? '修改设备参数' : '绑定你的设备',
              style: type(23, weight: FontWeight.w600),
            ),
            const SizedBox(height: 10),
            Text('填写该设备的专属参数。产品已固定，无需填写产品 ID。', style: type(12, color: muted)),
            const SizedBox(height: 8),
            Text('OneNET 产品：$defaultProductId', style: type(11, color: muted)),
            const SizedBox(height: 22),
            SizedBox(
              width: double.infinity,
              child: OutlinedButton.icon(
                onPressed: saving ? null : importFile,
                icon: const Icon(Icons.file_open_outlined, size: 19),
                label: const Text('导入 JSON 连接参数'),
              ),
            ),
            const SizedBox(height: 20),
            TextField(
              key: const Key('device-name'),
              controller: device,
              enabled: !saving,
              decoration: const InputDecoration(labelText: '设备名称'),
              autocorrect: false,
              enableSuggestions: false,
              textInputAction: TextInputAction.next,
            ),
            const SizedBox(height: 14),
            TextField(
              key: const Key('device-token'),
              controller: token,
              enabled: !saving,
              obscureText: hidden,
              autocorrect: false,
              enableSuggestions: false,
              decoration: InputDecoration(
                labelText: 'OneNET Token',
                suffixIcon: IconButton(
                  tooltip: hidden ? '显示 Token' : '隐藏 Token',
                  onPressed: () => setState(() => hidden = !hidden),
                  icon: Icon(
                    hidden
                        ? Icons.visibility_outlined
                        : Icons.visibility_off_outlined,
                    size: 20,
                  ),
                ),
              ),
            ),
            const SizedBox(height: 14),
            DropdownButtonFormField<int>(
              key: ValueKey(refresh),
              initialValue: refresh,
              decoration: const InputDecoration(labelText: 'App 刷新间隔'),
              items: refreshOptions
                  .map(
                    (s) => DropdownMenuItem(
                      value: s,
                      child: Text(s == 1 ? '1 秒（实时）' : '$s 秒'),
                    ),
                  )
                  .toList(),
              onChanged: saving ? null : (value) => refresh = value ?? 1,
            ),
            const SizedBox(height: 14),
            Text(
              'Token 使用该设备的设备级鉴权参数，可从 Token.log 复制完整一行。绑定记录加密保存在本机，后续可在“历史绑定设备”中快捷切换。',
              style: type(10, color: muted),
            ),
            if (error != null)
              Padding(
                padding: const EdgeInsets.only(top: 14),
                child: Text(
                  error!,
                  style: type(12, color: Colors.red.shade700),
                ),
              ),
            const SizedBox(height: 24),
            SizedBox(
              width: double.infinity,
              child: FilledButton(
                onPressed: saving ? null : save,
                child: saving
                    ? const SizedBox(
                        width: 20,
                        height: 20,
                        child: CircularProgressIndicator(
                          color: Colors.white,
                          strokeWidth: 2,
                        ),
                      )
                    : const Text('保存并连接'),
              ),
            ),
            if (!widget.initialConfig.configured)
              Center(
                child: TextButton(
                  onPressed: saving ? null : () => Navigator.pop(context),
                  child: const Text('稍后配置'),
                ),
              ),
          ],
        ),
      ),
    ),
  );
}

class DeviceSwitcherSheet extends StatefulWidget {
  final MonitorController controller;
  const DeviceSwitcherSheet({super.key, required this.controller});
  @override
  State<DeviceSwitcherSheet> createState() => _DeviceSwitcherSheetState();
}

class _DeviceSwitcherSheetState extends State<DeviceSwitcherSheet> {
  String? error;
  bool busy = false;
  MonitorController get c => widget.controller;

  Future<void> selectDevice(ConnectionConfig connection) async {
    setState(() {
      busy = true;
      error = null;
    });
    try {
      await c.switchDevice(connection.cacheKey);
      if (mounted) Navigator.pop(context);
    } on CloudException catch (e) {
      if (mounted) setState(() => error = e.message);
    } catch (_) {
      if (mounted) setState(() => error = '设备切换失败，请重试');
    } finally {
      if (mounted) setState(() => busy = false);
    }
  }

  Future<void> edit(ConnectionConfig connection) => showModalBottomSheet<void>(
    context: context,
    isScrollControlled: true,
    backgroundColor: Colors.white,
    showDragHandle: true,
    builder: (_) => ConnectionSheet(controller: c, initialConfig: connection),
  );

  Future<void> forget(ConnectionConfig connection) async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: Text('移除设备 ${connection.deviceName}？'),
        content: const Text('移除本机保存的连接参数。该设备的云端数据和本机监测缓存会保留，重新填写参数可再次绑定。'),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context, false),
            child: const Text('取消'),
          ),
          TextButton(
            onPressed: () => Navigator.pop(context, true),
            child: const Text('移除'),
          ),
        ],
      ),
    );
    if (confirmed != true || !mounted) return;
    setState(() {
      busy = true;
      error = null;
    });
    try {
      await c.forgetDevice(connection.cacheKey);
    } on CloudException catch (e) {
      if (mounted) setState(() => error = e.message);
    } catch (_) {
      if (mounted) setState(() => error = '设备记录移除失败，请重试');
    } finally {
      if (mounted) setState(() => busy = false);
    }
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
    listenable: c,
    builder: (context, _) => SafeArea(
      top: false,
      child: ConstrainedBox(
        constraints: BoxConstraints(
          maxHeight: MediaQuery.sizeOf(context).height * .8,
        ),
        child: SingleChildScrollView(
          padding: const EdgeInsets.fromLTRB(24, 4, 24, 28),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            mainAxisSize: MainAxisSize.min,
            children: [
              Text('历史绑定设备', style: type(23, weight: FontWeight.w600)),
              const SizedBox(height: 10),
              Text('轻触设备即可切换；参数有变化时可编辑更新。', style: type(12, color: muted)),
              const SizedBox(height: 16),
              if (c.savedDevices.isEmpty)
                const Padding(
                  padding: EdgeInsets.symmetric(vertical: 24),
                  child: Text('还没有绑定记录，添加一台设备开始使用。'),
                ),
              for (final connection in c.savedDevices)
                ListTile(
                  contentPadding: EdgeInsets.zero,
                  leading: Icon(
                    connection.cacheKey == c.config.cacheKey
                        ? Icons.check_circle_rounded
                        : Icons.sensors_outlined,
                    color: forest,
                  ),
                  title: Text('设备 ${connection.deviceName}'),
                  subtitle: Text(
                    connection.validate() != null
                        ? '参数需更新，点击右侧菜单编辑'
                        : connection.cacheKey == c.config.cacheKey
                        ? '当前设备'
                        : '点击快捷切换',
                  ),
                  onTap: busy || c.profilesBusy
                      ? null
                      : () => selectDevice(connection),
                  trailing: PopupMenuButton<String>(
                    tooltip: '管理设备 ${connection.deviceName}',
                    enabled: !busy && !c.profilesBusy,
                    onSelected: (value) {
                      if (value == 'edit') {
                        edit(connection);
                      } else {
                        forget(connection);
                      }
                    },
                    itemBuilder: (_) => const [
                      PopupMenuItem(value: 'edit', child: Text('编辑参数')),
                      PopupMenuItem(value: 'forget', child: Text('移除记录')),
                    ],
                  ),
                ),
              if (error != null)
                Padding(
                  padding: const EdgeInsets.symmetric(vertical: 12),
                  child: Text(
                    error!,
                    style: type(12, color: Colors.red.shade700),
                  ),
                ),
              const SizedBox(height: 12),
              SizedBox(
                width: double.infinity,
                child: OutlinedButton.icon(
                  onPressed: busy || c.profilesBusy
                      ? null
                      : () => edit(const ConnectionConfig()),
                  icon: const Icon(Icons.add_rounded),
                  label: const Text('添加设备'),
                ),
              ),
            ],
          ),
        ),
      ),
    ),
  );
}
