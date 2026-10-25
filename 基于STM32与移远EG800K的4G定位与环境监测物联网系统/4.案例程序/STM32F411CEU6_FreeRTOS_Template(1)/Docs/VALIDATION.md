# 当前版本验证摘要

当前甲方固件 **1.1.3**、安卓App **1.1.1+4**，最新文件及SHA256见 [发行清单](../../release-manifest.json)，集中交付见 [甲方交付说明](../../甲方交付-20261007/README.md)。本轮验证范围为参数迁移、固件编译、App自动连接和云端模型/读取接口；尚未烧录实板或安装手机。

| 检查 | 结果 | 当前记录 |
|---|---|---|
| 固件构建 | AC5 5.06 update 7 build 960，0 错误、0 警告；静态 RAM 103832/131072 字节 | [build.json](../Output/Validation/build.json) |
| 既有固件软件回归 | 1.1.2历史记录：13套生产C检查、324680条断言通过；本轮只更新云参数和版本，未重复执行该集成回归 | [firmware_tests.json](../Output/Validation/firmware_tests.json) |
| 源码与工程引用 | 131 项检查通过，74 个 C 文件、1 个启动汇编、27 个上游文件保留 | [sources_tests.json](../Output/Validation/sources_tests.json) |
| 物模型与配置 | 完整 17 项模型、当前云端导出、配置生成及边界检查通过 | [materials_tests.json](../Output/Validation/materials_tests.json) |
| 甲方物模型 | 产品j9W6LuP3qF，17项属性及嵌套定义与项目逐字段一致 | [物模型检查.json](../../云平台参数/甲方/物模型检查.json) |
| 安卓静态检查与测试 | 无静态检查问题，45项测试通过；5项新增自动连接/升级/Token过期测试，含既有真实GNSS报文回放 | [app-validation.json](../../AndroidApp/output/verification/1.1.1/app-validation.json) |
| APK版本与签名 | com.stm32.field_link，1.1.1+4，签名证书保持一致 | [apk-release.json](../../AndroidApp/output/verification/1.1.1/apk-release.json) |
| 产物参数 | 固件及3种Android架构包含甲方Token；无原始设备密钥或旧Token | [client-provisioning.json](../../AndroidApp/output/verification/1.1.1/client-provisioning.json) |
| 甲方云端读取 | 实时属性、状态、4项历史接口均成功；设备离线，无测量值 | [cloud_readonly.json](../../AndroidApp/output/verification/cloud_readonly.json) |

最新HEX/BIN从 `0x08000000` 开始，结束地址（不含）为 `0x0801f494`，处于256KiB程序区内。HEX数据与BIN的128148字节逐字节核对一致，SHA256见发行清单。甲方专属MQTT域名解析和TCP1883连接通过。

1.1.1 在 2026-10-04 完成实板配置、云端联动、1 秒周期 30 分钟及 2 秒周期 10 分钟检查；历史结果见 [实板摘要](HARDWARE_VALIDATION_1.1.1.md) 和 [hardware_release.json](../Output/Validation/hardware_release.json)。该记录保持原 1.1.1 身份，1.1.2 的验证独立保存。

1.1.2的实板烧录、云端周期下发、6次重启及603.56秒GNSS连续运行见 [1.1.2调试记录](HARDWARE_VALIDATION_1.1.2.md)，属于旧调试账户的历史验证。本轮未完成新账户实板上报、实体屏幕/按键、定位精度或手机覆盖安装/UI验证。

甲方本轮证据汇总至 `../../甲方交付-20261007/验证记录/`；2026-10-06的原始错误、失败轮、时钟诊断及USB/OneNET历史记录保存在 `Output/Validation/gnss-fix-20261006/`。迁移前摘要备份至 `../../历史备份/甲方迁移前-20261007/STM32F411CEU6_FreeRTOS_Template/Docs/VALIDATION.md`。
