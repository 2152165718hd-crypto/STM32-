import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:field_link/data.dart';
import 'package:field_link/main.dart';
import 'package:field_link/models.dart';

void main() {
  for (final width in [360.0, 390.0]) {
    testWidgets('dashboard and history actions fit a $width px Android phone', (
      tester,
    ) async {
      tester.view.physicalSize = Size(width, 844);
      tester.view.devicePixelRatio = 1;
      final controller = MonitorController(persist: false);
      var disposed = false;
      addTearDown(() {
        if (!disposed) controller.dispose();
        tester.view.resetPhysicalSize();
        tester.view.resetDevicePixelRatio();
      });
      await tester.pumpWidget(FieldLinkApp(controller: controller));
      await tester.pumpAndSettle();
      expect(find.text('绑定你的设备'), findsOneWidget);
      expect(
        tester
            .widget<TextField>(find.byKey(const Key('device-name')))
            .controller!
            .text,
        isEmpty,
      );
      expect(
        tester
            .widget<TextField>(find.byKey(const Key('device-token')))
            .controller!
            .text,
        isEmpty,
      );
      expect(find.widgetWithText(TextField, 'OneNET 产品 ID'), findsNothing);
      await tester.ensureVisible(find.text('稍后配置'));
      await tester.tap(find.text('稍后配置'));
      await tester.pumpAndSettle();
      expect(find.text('环境概览'), findsOneWidget);
      expect(find.text('连接你的设备'), findsOneWidget);
      expect(find.text('默认 2 秒上报'), findsOneWidget);
      expect(find.text('演示数据'), findsNothing);
      expect(controller.current, isNull);
      expect(tester.takeException(), isNull);
      await tester.tap(find.text('历史'));
      await tester.pumpAndSettle();
      expect(find.text('历史曲线'), findsOneWidget);
      await tester.tap(find.text('湿度'));
      await tester.pumpAndSettle();
      expect(controller.metric, Metric.humidity);
      expect(find.text('湿度变化'), findsOneWidget);
      await tester.tap(find.text('7 天'));
      await tester.pumpAndSettle();
      expect(controller.range, const Duration(days: 7));
      expect(tester.takeException(), isNull);
      await tester.tap(find.text('设备'));
      await tester.pumpAndSettle();
      expect(find.text('我的设备'), findsOneWidget);
      await tester.tap(find.byTooltip('连接设置'));
      await tester.pumpAndSettle();
      expect(find.text('保存并连接'), findsOneWidget);
      expect(tester.takeException(), isNull);
      await tester.pumpWidget(const SizedBox.shrink());
      controller.dispose();
      disposed = true;
    });
  }

  testWidgets('bind two devices, switch history and edit saved credentials', (
    tester,
  ) async {
    tester.view.physicalSize = const Size(390, 844);
    tester.view.devicePixelRatio = 1;
    final controller = MonitorController(
      persist: false,
      api: UiApi(),
      store: UiStore(),
    );
    var disposed = false;
    addTearDown(() {
      if (!disposed) controller.dispose();
      tester.view.resetPhysicalSize();
      tester.view.resetDevicePixelRatio();
    });
    Future<void> fill(
      String device, {
      String sign = 'AAAAAAAAAAAAAAAAAAAAAA%3D%3D',
    }) async {
      await tester.enterText(find.byKey(const Key('device-name')), device);
      await tester.enterText(
        find.byKey(const Key('device-token')),
        'version=2018-10-31&res=products%2Fj9W6LuP3qF%2Fdevices%2F$device&et=4102444800&method=md5&sign=$sign',
      );
      await tester.ensureVisible(find.text('保存并连接'));
      await tester.tap(find.text('保存并连接'));
      await tester.pumpAndSettle();
    }

    await tester.pumpWidget(FieldLinkApp(controller: controller));
    await tester.pumpAndSettle();
    await fill('1');
    expect(controller.config.deviceName, '1');
    await tester.tap(find.text('设备'));
    await tester.pumpAndSettle();
    await tester.ensureVisible(find.text('添加设备'));
    await tester.tap(find.text('添加设备'));
    await tester.pumpAndSettle();
    expect(
      tester
          .widget<TextField>(find.byKey(const Key('device-name')))
          .controller!
          .text,
      isEmpty,
    );
    expect(
      tester
          .widget<TextField>(find.byKey(const Key('device-token')))
          .controller!
          .text,
      isEmpty,
    );
    await fill('2');
    expect(controller.config.deviceName, '2');
    expect(controller.savedDevices.length, 2);
    await tester.tap(find.text('历史绑定设备'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('设备 1'));
    await tester.pumpAndSettle();
    expect(controller.config.deviceName, '1');
    await tester.tap(find.text('历史绑定设备'));
    await tester.pumpAndSettle();
    await tester.tap(find.byTooltip('管理设备 2'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('编辑参数'));
    await tester.pumpAndSettle();
    expect(
      tester
          .widget<TextField>(find.byKey(const Key('device-name')))
          .controller!
          .text,
      '2',
    );
    await fill('2', sign: 'AQEBAQEBAQEBAQEBAQEBAQ%3D%3D');
    expect(controller.config.deviceName, '2');
    expect(controller.savedDevices.length, 2);
    expect(controller.config.token, contains('AQEBAQ'));
    expect(tester.takeException(), isNull);
    await tester.pumpWidget(const SizedBox.shrink());
    controller.dispose();
    disposed = true;
  });
}

class UiApi extends OneNetApi {
  @override
  Future<Snapshot> snapshot(ConnectionConfig config) async =>
      Snapshot({}, 3, DateTime.now());
  @override
  Future<List<DataPoint>> history(
    ConnectionConfig config,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async => [];
}

class UiStore extends LocalStore {
  @override
  Future<Snapshot?> loadSnapshot(String device) async => null;
  @override
  Future<List<TrackPoint>> loadTrack(String device) async => [];
  @override
  Future<List<DataPoint>> loadPoints(
    String device,
    Metric metric,
    DateTime start,
    DateTime end,
  ) async => [];
  @override
  Future<void> saveSnapshot(String device, Snapshot snapshot) async {}
}
