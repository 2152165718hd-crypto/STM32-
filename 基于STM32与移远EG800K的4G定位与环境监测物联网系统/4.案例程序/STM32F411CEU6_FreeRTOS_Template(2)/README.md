# STM32F411、EG800KCNGC 与 OneNET 终端

本工程为 **设备2固件**（功能版本 **1.1.3**），连接产品 `j9W6LuP3qF`、设备 `2`，MQTT域名为 `j9W6LuP3qF.mqtts.acc.cmcconenet.cn:1883`。最新 HEX/BIN 位于 `Output/Objects/`。设备2已完成编译、鉴权参数与云端只读验证，尚未烧录实板。设备1的工程保存在相邻的 `STM32F411CEU6_FreeRTOS_Template(1)`。

工程使用 FreeRTOS / Keil AC5，包含 SHT31 温湿度采集、GNSS/Wi-Fi/Cell 多来源定位、EG800K 4G/MQTT、四键交互、中文 ST7735 界面、上报周期持久保存、USB CDC 控制台和故障快照。OneNET 当前物模型为 17 项。

上报周期默认 **2 秒**，允许 **1～3600 秒**整数值；设备已有保存值优先于默认值。本地、USB 和云端修改共用配置接口。安卓默认每秒读取真实云端属性。

当前构建、软件检查与实板验收摘要见 [验证记录](Docs/VALIDATION.md)，定位流程见 [调度说明](Docs/LOCATION_SCHEDULING.md)。1.1.2 的实际故障、修复和实板证据见 [调试记录](Docs/HARDWARE_VALIDATION_1.1.2.md)，本轮原始日志及失败轮保留。

## 构建与产物

用 Keil 打开 `Projects/MDK_ARM/Project.uvprojx`，选择 `Template`，执行 Rebuild。编译器为 AC5 **5.06 update 7 build 960**，芯片为 STM32F411CEUx，HSE 25MHz，CPU 96MHz，USB 48MHz。

工程树按启动、配置、应用、服务、BSP、器件、系统、中间件、HAL 和文档排列；模块使用统一的层次编号。查找文件或新增模块时，参照 [Keil 工程分组](Docs/ARCHITECTURE.md#keil-工程分组)。

- 最新 HEX：`Output/Objects/Project.hex`
- 最新 BIN：`Output/Objects/Project.bin`
- 当前构建与检查摘要：`Output/Validation/`

Rebuild 会重新生成 AXF、map、对象文件及构建日志；发行清理后保留 HEX/BIN。

链接地址限制为 `0x08000000～0x0803FFFF`。Sector6、Sector7 专用于配置；程序更新使用下面的烧录工具保留这两个扇区。

具备 Python 时可在工程根目录运行：

```powershell
python Tools/check_sources.py
python Tools/build.py
python Tools/test_firmware.py
python Tools/validate_materials.py
python Tools/verify_device2.py
```

`build.py` 使用本机 Keil 路径，支持 `--uv4` 指定其他安装位置。每次构建前会从设备2参数重新生成私有头；参数缺失、设备身份不符或 Token 核对失败时停止构建。仿真与 USB 工具依赖见 `Tools/requirements.txt`，可用 `python -m pip install --target Tools/.deps -r Tools/requirements.txt` 安装；Keil 编译不依赖这些 Python 包。

## 屏幕与按键

四页依次为环境监控、定位详情、网络状态和参数设置。显示温湿度、定位有效性、WGS84 经纬度、海拔、速度、北京时间、CSQ、MQTT 状态和上报计数。

界面采用深色背景、页标题、底部操作提示和四页指示点。首页用双卡片显示两位小数的温湿度，数值字体为 11×18；定位页保留 7 位小数的完整坐标和北京时间，标题中的 `UTC+8` 表示北京时间；网络页集中显示 SIM、4G、MQTT、信号条及完整计数；设置页用大字号显示周期，并提示编辑、保存中和保存失败。中文为完整的 16×16 字形，ASCII 为 7×10。仅刷新变化区域，文字缩短时清除旧内容。

屏幕默认旋转 90°。如果横屏安装朝向相反，将 `Drivers/Hardware/ST7735/TFT_ST7735.h` 的 `ST7735_ROTATION` 改为 `ST7735_ROTATION_270` 后重新构建。中文绘制依据旋转后的宽高限界，横屏地址偏移为 X=1、Y=2。

界面预览可用 `python Tools/test_firmware.py` 从实际固件 C 驱动的 SPI 输出重新生成。字库生成工具为 `Tools/generate_font.py`，反向横屏验证为 `python Tools/test_firmware.py --rotation 270`。

| 按键 | 功能 |
|---|---|
| SW1，PB14 | 上翻；编辑周期时递增 1 秒 |
| SW2，PA8 | 下翻；编辑周期时递减 1 秒 |
| SW3，PB15 | 设置页进入编辑；再次确认提交保存 |
| SW4，PA9 | 返回首页；编辑时取消修改 |
| 非编辑时长按 SW3 2 秒 | 请求定位刷新并优先上报；无定位先上报无效状态，取得定位后补报 |

按键每 10ms 扫描、30ms 消抖；上下键支持保持后重复。保存完成前显示“正在保存”，成功后退出编辑，失败时保留待编辑值。手动上报不重置周期时钟。GNSS/Wi-Fi/Cell 的有效期分别为 5/120/90 秒；候选过期时选择其他新鲜来源，全部过期时标记无效。采集失败、断网和未配置云端都有明确状态。

## OneNET 接入

1. 导入 `../thingmodel-stm32-eg800k.json`，创建 MQTT 物模型产品与设备。
2. 使用 `../云平台参数/设备2/config.ini` 中的设备2参数，并与同目录 `Token.log` 核对，包含设备级 MD5 Token 及本产品接入域名。
3. 执行 `python Tools/configure_cloud.py`，生成 `Config/cloud_credentials.h`。工具核对 Token 资源、签名、有效期，以及默认设备身份 `j9W6LuP3qF/2`。
4. 执行 `python Tools/build.py`，再烧录。

支持设备级 Base64 密钥生成 HMAC-SHA256 Token，或直接使用平台生成的有效设备 Token。设备密钥不进入固件，Token 进入私有配置头。参数工具不打印密钥或 Token。具体属性、Topic 和设置应答见 [OneNET 说明](Docs/ONENET.md)。当前实现使用 TCP MQTT 1883；平台若要求 TLS，需要增加模块 SSL 适配。

设备2现有 Token 在北京时间 **2029-10-19 18:23:56** 失效。`verify_device2.py` 核对两个设备属于同一产品、HEX/BIN 一致、固件使用设备2 Token 且没有设备1 Token 或原始密钥，并通过 GET 查询云端属性、设备状态和物模型；该工具不发送设备命令。

## USB 控制台

连接 **STM32 核心板的数据 USB 接口**，打开 CDC 串口并置 DTR 为 1。设备 VID/PID 为 `0483:5740`，工具使用 115200 设置；CDC 本身不由 UART 波特率决定速率。EG800K 的 UART 由通信任务独占。

| 命令 | 功能 |
|---|---|
| `status` | 环境、定位、网络、周期、保存和上报统计 |
| `period 10` | 校验、提交并保存周期；允许 1～3600 |
| `report` | 手动定位刷新和上报 |
| `reconnect` | 请求重新连接 |
| `at AT+CSQ` | 发送允许的诊断查询 |
| `tasks` / `free` | 任务栈高水位、运行统计、堆空闲量 |
| `info` / `usb` / `key` | 芯片信息、USB 会话与统计、四键原始状态 |
| `led on/off/toggle/auto` | 板载 LED 诊断控制 |
| `reboot` / `help` / `clear` | 软复位、帮助、清屏 |

允许的 AT 查询包括 `AT`、`ATI`、`AT+CGMR`、`AT+CPIN?`、`AT+CEREG?`、`AT+CSQ`、`AT+QGPS?`、`AT+QGPSLOC=2`、`AT+QIACT?`、`AT+CFUN?`、`AT+COPS?`、`AT+CGATT?`，以及代码白名单中的只读定位/HTTP/SSL/URC 能力查询。命令经请求队列执行，避免总线竞争，并避免查询 MQTT 认证信息出现在日志中。`AT+CFUN=0`、`AT+COPS=2` 等修改指令仍被诊断接口拒绝。`status` 现在还显示位置来源、年龄、精度、卫星诊断、可选能力、失败步骤、UTC 和 hostname 选项支持状态。

## 自动烧录与诊断

```powershell
python Tools/hardware.py --detect-only
python Tools/hardware.py --program --seconds 60
python Tools/hardware.py --seconds 1800
python Tools/verify_board_config.py
python Tools/verify_board_cloud.py --seconds 1800
python Tools/verify_board_reboot.py --cycles 6 --output Output/Validation/reboot-check
python Tools/verify_board_gnss.py --seconds 600 --output Output/Validation/gnss-check
```

工具检测 ST-Link、J-Link 和 STM32 CDC，读取目标电压、芯片 ID 和 Flash 容量，确认 F411 / 512KiB 后烧录。只擦除程序区，烧录后验证，并逐字节比较配置区是否保留，再复位运行。日志写入 `Output/Validation`。如果同时有多个 CDC 端口，用 `--port COMx` 指定本项目端口。

`verify_board_config.py` 在实板测试 1/3600 秒边界、0/3601 非法值拒绝、相同值不追加 Flash、两次软件重启后的配置恢复与 USB 重连。测试最后恢复执行前的周期，日志与结果为 `usb-config-verification.log` 和 `board_config_tests.json`。

`verify_board_cloud.py` 使用当前设备的 HTTPS Token 读取实际平台物模型和属性，测试云端周期下发、保存、重启与主动重连，再连续监测指定时长。最后恢复测试前周期；不使用电脑 MQTT 连接占用设备身份，也不发布模拟测量值。结果、API 应答、USB 原始日志和稳定性样本保存在独立 `Output/Validation/cloud-board-*` 目录，可用 `--output` 指定证据目录；`--seconds 0` 只执行联动检查。

稳定性验收检查真实 `code=200`、上报间隔、传感器更新、网络/MQTT、新鲜位置、UTC、堆/任务栈及 USB/UART/LCD 错误增量；扫描时长另行记录。`verify_board_reboot.py` 在当前周期重复软复位，要求每次无 AT、异常重连、RX、LCD 或上报失败。`verify_board_gnss.py` 专门要求实板和云端持续使用新鲜 GNSS，具有海拔/速度及匹配时间戳；UTC 按 OneNET HTTP Date 校准测试机时间偏差。当前实板有效 GNSS 已验证，详情见 1.1.2 调试记录。实体屏幕、四键动作和手机 UI 仍需实际操作验证。

## 文件导航

- [分层架构](Docs/ARCHITECTURE.md)
- [硬件引脚](Docs/PINMAP.md)
- [驱动来源与移植修改](Docs/DRIVER_PORTS.md)
- [OneNET 接入](Docs/ONENET.md)
- [验证记录](Docs/VALIDATION.md)
