# 当前交付：设备2接入与多设备安卓 App

## 工程与安装包

| 项目 | 目录/文件 | 用途 |
|---|---|---|
| 设备1固件 | `STM32F411CEU6_FreeRTOS_Template(1)` | 原设备1工程 |
| 设备2固件 | `STM32F411CEU6_FreeRTOS_Template(2)` | 已配置设备2，烧录文件为 `Output/Objects/Project.hex` 或 `Project.bin` |
| 通用安卓App | `AndroidApp/交付/FieldLink-1.2.0-release.apk` | 固定产品下多设备绑定和切换 |
| 云平台参数 | `云平台参数/设备1`、`云平台参数/设备2` | 对应设备专属参数，不进入通用APK |

产品 ID 固定为 `j9W6LuP3qF`。App首次启动没有绑定，填写设备名称和完整设备级Token即可使用；绑定记录加密保存，可在“设备 → 历史绑定设备”快捷切换、编辑或移除。Token从对应设备目录的 `Token.log` 复制，设备原始密钥无需填写。App说明见 `AndroidApp/README.md`。

设备2固件构建前自动读取设备2目录的 `config.ini` 并核对 `Token.log`，避免复制工程沿用设备1身份。更新云参数后应重新构建并烧录设备2固件。

## 验证记录

- 设备2：`STM32F411CEU6_FreeRTOS_Template(2)/Docs/VALIDATION.md` 和 `Output/Validation/device2-provisioning.json`。
- 安卓：`AndroidApp/output/verification/1.2.0`；静态分析、53项测试、签名及已知设备凭据扫描。
- 两设备的只读OneNET鉴权：`AndroidApp/output/verification/cloud_readonly.json`。
- 产物校验值：`SHA256SUMS.txt`；完整当前清单：`release-manifest.json`。

当前设备2云端离线、尚未上报。设备2固件尚未烧录到实板；本轮没有手机连接，未进行手机覆盖安装。这里的构建、协议和云读取验证不代表真实设备已在线。

旧版1.1.1 APK删除被工具自动审批拒绝（blocked by policy），暂仍保留于交付目录；当前安装入口仅为1.2.0。旧生成的私有连接导出和编译输入也未删除，新版构建不会使用它们。
