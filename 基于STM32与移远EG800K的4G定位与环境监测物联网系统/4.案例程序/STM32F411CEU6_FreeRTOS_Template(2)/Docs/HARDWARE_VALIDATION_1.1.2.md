# 1.1.2 GNSS 故障修复与实板验证

日期：2026-10-06。目标为 STM32F411CEU6 / EG800KCNGCR07A06M04，ST-Link 和 STM32 USB CDC COM14。当前固件 1.1.2 已烧录并校验，Sector6/7 配置逐字节保留。原保存上报周期为 1 秒；功能测试完成后恢复 1 秒。

## 原故障与修复

1.1.1 实板搜到很多卫星，但 GNSS 有效标志始终为假。控制台实际收到：

```text
+QGPSLOC: 064012.00,28.16797,113.61479,3.34,123.5,3,,0.325,0.178,061026,09
```

该报文包含 3D 解、9 颗参与定位卫星、坐标、海拔和速度。旧解析器先拒绝空航向 COG；单独放行空航向后，严格整数解析又拒绝补零卫星数 `09`。因此有效 GNSS 未进入快照，系统继续选 Wi-Fi/基站，APP 按无 GNSS 状态隐藏海拔和速度。1.1.2 仅允许航向字段为空，给卫星数采用独立十进制解析；其他必需字段和范围校验继续执行。

同时修复原始 GNSS 快照的缓存时间：重复或倒退 UTC 不更新海拔/速度与采样 Tick，超过 5 秒失效，新 UTC 到达后恢复；定位选择器原有的不重复刷新规则继续生效。

重启测试还复现了另一处故障：在 1 秒上报与 HTTPS 维护期间复位 MCU，模组保持供电，随后 AT 同步连续超时，最严重的一轮 75 秒内仍未恢复。启动加入独立 ESC/换行及 500ms 回应排空后，重复重启恢复正常；并在 MQTT 建连前设置 5 秒数据输入超时。故障日志只记阶段、结果和 Tick。BSP 的 PB8 注释已纠正为 DTR，符合原理图；实际引脚操作保持拉低唤醒。

## 当前验证

| 项目 | 结果 |
|---|---|
| Keil AC5 Rebuild | 0 错误、0 警告，静态 RAM 103832/131072 字节 |
| 生产 C 回归 | 13 套，324680 条断言通过；包括实际空 COG/补零卫星报文、缓存老化、残留输入和取消回应 |
| 工程/材料 | 131 项源码检查、94 项物模型/配置检查通过 |
| ST-Link | 烧录与读取校验成功；两个配置扇区逐字节一致 |
| OneNET 实际功能 | 12 项通过；1/2/15/3600、重复不写、0/3601 拒绝、保存/重启、主动重连及恢复原周期 |
| 最终固件重复重启 | 6 次通过，每次约 4.4 秒完成 USB/MQTT 和成功上报，无 AT/异常重连/RX/LCD/上报错误 |
| GNSS 最终长测 | 603.56 秒连续 GNSS，261 个实板样本、21 次真实云端采样、593 次成功上报；8 项条件全部通过 |
| Android | 静态检查无问题，40 项测试通过；真实 GNSS 云端报文回放正确取得海拔 129.7m、速度 0.06m/s |

测试机系统时间比 GNSS 与 OneNET 服务器约快 7 秒。最初按 PC 时间检查产生了错误的“GNSS 过期”失败；已用两个独立服务器的 HTTP Date 确认偏差，验收工具按 OneNET Date 校准参考时间，未改固件 UTC、定位有效期或电脑时钟。时钟诊断和失败轮均保留。

本轮实际 GNSS 与云端数据已有有效坐标、海拔/速度和持续递增 UTC；手机未连接，Android 验证范围为生产协议代码处理真实云端包。未使用参考点/运动基准测定定位或速度精度，未验证辅助星历实际下载、本轮实体屏幕与四键动作或物理断网恢复。

## 证据与复现

- [原 1.1.1 基线](../Output/Validation/gnss-fix-20261006/baseline.json)及[原始响应](../Output/Validation/gnss-fix-20261006/usb-cloud-and-stability.log)。
- [缓存回归修复前失败](../Output/Validation/gnss-fix-20261006/cache-regression-before-fix.json)。
- [重启失败诊断日志](../Output/Validation/gnss-fix-20261006/boot-diagnosis/usb-cloud-and-stability.log)；`phase=0 result=4` 为 AT 同步超时。
- [最终构建](../Output/Validation/build.json)、[最终烧录](../Output/Validation/hardware_validation.json)、[生产 C 回归](../Output/Validation/firmware_tests.json)。
- [云端功能](../Output/Validation/gnss-fix-20261006/cloud-functional-final/cloud-board-tests.json)、[6 次重启](../Output/Validation/gnss-fix-20261006/reboot-final/reboot-board-tests.json)、[GNSS 长测](../Output/Validation/gnss-fix-20261006/gnss-stability-final/gnss-board-tests.json)。各目录保留 USB 原始日志与 JSON 样本，云端请求保留 API 应答且不含 Token。
- [App GNSS 回放测试](../../AndroidApp/test/gnss_delivery_test.dart)和[真实报文样本](../../AndroidApp/test/fixtures/gnss_eg800k_1_1_2.json)。

在固件工程目录运行：

```powershell
python Tools/check_sources.py
python Tools/build.py
python Tools/test_firmware.py
python Tools/validate_materials.py
python Tools/hardware.py --program --seconds 20 --port COM14
python Tools/verify_board_cloud.py --seconds 0 --output Output/Validation/new-cloud-run
python Tools/verify_board_reboot.py --cycles 6 --output Output/Validation/new-reboot-run
python Tools/verify_board_gnss.py --seconds 600 --output Output/Validation/new-gnss-run
```

输入超时配置依据 [Quectel EG800K MQTT Application Note V1.4](https://quectel.com/content/uploads/2024/02/Quectel_EC200xEG800KEG810MEG91xNEG912YEG950A_Series_MQTT_Application_Note_V1.4.pdf) 的 `edit/timeout`。原 1.1.1 验收保留在独立历史记录，不用于代替本轮验证。
