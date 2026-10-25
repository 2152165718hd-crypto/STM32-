# 设备2验证摘要

2026-10-19 在 `STM32F411CEU6_FreeRTOS_Template(2)` 完成设备2接入。固件功能版本为 **1.1.3**；产品 **j9W6LuP3qF**，设备名 **2**。所有验证均未烧录硬件、未下发设备命令。

| 检查 | 结果 | 记录 |
|---|---|---|
| 固件全量构建 | AC5 5.06 update 7 build 960，0 错误、0 警告；静态 RAM 103832/131072 字节 | [build.json](../Output/Validation/build.json) |
| 固件软件回归 | 13 套生产 C 检查、324680 条断言通过 | [firmware_tests.json](../Output/Validation/firmware_tests.json) |
| 源码与工程引用 | 131 项检查通过，74 个 C 文件、27 个上游文件保留 | [sources_tests.json](../Output/Validation/sources_tests.json) |
| 物模型与参数工具 | 100 项检查通过，含 INI 导入、错误签名和 Token.log 不一致拒绝 | [materials_tests.json](../Output/Validation/materials_tests.json) |
| 设备隔离 | 设备1/2产品相同；私有头和 BIN 为设备2 Token，不含设备1 Token 或原始设备密钥 | [device2-provisioning.json](../Output/Validation/device2-provisioning.json) |
| HEX/BIN | 128156 字节逐字节一致；结束地址（不含）0x0801F49C，处于 256KiB 程序区 | [build.json](../Output/Validation/build.json) |
| MQTT 可达性 | 本产品域名解析、TCP 1883 连接通过；未以电脑 MQTT 客户端占用设备身份 | [device2-provisioning.json](../Output/Validation/device2-provisioning.json) |
| OneNET 只读查询 | 属性、设备详情、物模型均 HTTP 200/code=0；17 项模型匹配（忽略平台 fid 元数据） | [device2-provisioning.json](../Output/Validation/device2-provisioning.json) |

云端确认设备2存在、当前状态为离线（status=0），17 项属性尚无上报值。因此当前证据确认编译、认证参数和平台读取接口；设备2的真实 MQTT 建连、温湿度、定位、周期设置及重启恢复仍待烧录后实板验证。

## 产物

- [设备2 HEX](../Output/Objects/Project.hex)
- [设备2 BIN](../Output/Objects/Project.bin)
- [Keil 构建日志](../Output/Listings/build.log)
- [当前屏幕仿真预览](../Output/Validation/screens.png)

`Tools/build.py` 在每次构建前自动加载 `../云平台参数/设备2/config.ini` 并核对同目录 `Token.log`，重建 `Config/cloud_credentials.h`。设备2 Token 在北京时间 **2029-10-19 18:23:56** 失效；更新参数后需重新构建固件。

## 历史实板记录

复制工程中原有 `HARDWARE_VALIDATION_1.1.1.md`、`HARDWARE_VALIDATION_1.1.2.md` 及历史 USB/云端日志来自旧设备或旧账户，仅用于说明已有功能的历史验证，不代表设备2已完成实板验收。本次设备2证据以本页所列 JSON 为准。
