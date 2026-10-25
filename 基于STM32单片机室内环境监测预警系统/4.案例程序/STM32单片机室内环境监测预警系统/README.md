# STM32 室内环境监测预警系统最终固件

版本 2.2（云平台参数更新），日期 2026-10-10。适用 STM32F103C8T6，Flash 64 KiB、RAM 20 KiB，8 MHz HSE、72 MHz 系统时钟。工程只有一个 `Release` 构建目标，覆盖采集、报警、OLED 菜单、RTC、掉电存储和 OneNET 设备接口；配套安卓 App 位于相邻 `AndroidApp/`，本次同步更新为 1.0.1。

USB CDC、控制台、调试命令、USB 功能开关、USB 协议库及驱动实现已从工程移除。板载 USB 接口可用于供电。旧固件、备份工程、示例、功能组合产物和附带主机编译器已清理。

## 架构与构建

采用 App → Services → BSP，共享类型和工具位于 Common，系统与中断入口位于 Core。Keil 分组为 `App、Services、BSP、Common、Core、Middlewares、HAL、Startup`。BSP 为 14 对驱动 `.c/.h`，引脚、时钟和极性在各驱动头文件定义；接口和状态所有者见 [ARCHITECTURE.md](ARCHITECTURE.md)。

打开 `Projects/MDK_ARM/Project.uvprojx`，选择唯一的 `Release` 目标。使用 ARMCC 5、MicroLIB、Optim=4（-O3，偏向代码大小），保留 SWD 符号信息。Keil Define 只有 `USE_HAL_DRIVER,STM32F103xB`；`Core/project_config.h` 中 `APP_CLOUD_ENABLE=1`、`MF_CUSTOM_ONLY=1`。

```powershell
python -B Tools/setup_project.py
python -B Tools/verify_architecture.py --check-idempotence
./Tools/build.ps1
python -B Tools/verify_build.py
```

最终产物为 `Output/Release/Objects/Project.hex` 和 `Project.bin`。Flash 为 52876 B，RAM 为 15320 B，包含 2048 B 栈；Flash 剩余 12660 B，RAM 剩余 5160 B。启动文件声明的堆未链接，业务使用静态内存。资源及校验值见相邻交付文档的 `资源报告.md` 和 `Output/build-verification.json`。

```powershell
./Tools/flash.ps1
```

烧录使用 ST-Link SWD，BIN 起始地址为 `0x08000000`，HEX 自带地址。构建和烧录脚本支持覆盖本机工具路径；烧录后检查 `Verification...OK`。本次完成源码清理、构建和主机验证，最终固件尚未烧录到实板。

## 驱动初始化与移植

`App/app.c` 的 `App_Init()` 直接调用 OLED、按键、风扇、蜂鸣器、LED、PCF8563、AHT30、BMP280、DC01、MQ135、AT24C256 和 ESP-01S 的初始化函数。各驱动自行开启配置的时钟并初始化引脚；Services 负责初始化业务状态及推进运行。

传感器的 CRC、帧解码、补偿和换算实现都在对应驱动 `.c` 中。软件 I²C 提供通用传输，每个设备在自己的 `.c` 中保存总线实例，按自己的 `.h` 配置引脚；AHT30、BMP280、AT24C256 默认接到同一组 PB0/PB1，事务由主循环顺序执行。PCF8563 默认使用 PA2/PA3。

移植时复制需要的驱动 `.c/.h`，在其头文件修改 GPIO、时钟、串口/定时器及中断绑定，再由应用层调用初始化函数。软件 I²C 驱动还需要 `soft_i2c.c/.h` 和 `delay_us`，支持同一 GPIO 端口的 0～15 号引脚。Core 中的按键、DC01 和 ESP 中断入口使用对应驱动头文件中的绑定宏。

## 硬件与数据

| 外设 | 连接 |
|---|---|
| OLED | PB6 SCL / PB7 SDA |
| ESP-01S | USART1，PA9 TX / PA10 RX，115200 |
| AHT30、BMP280、AT24C256 | 软件 I²C，PB0 SCL / PB1 SDA，3.3 V |
| DC01 | USART3，PB10 TX / PB11 RX，9600 8N1 |
| MQ-135 | PA7，ADC1 通道 7 |
| PCF8563 | PA2 SCL / PA3 SDA；PA1 INT、PA0 CLKOUT |
| 风扇 / 蜂鸣器 | PB8 / PA6，实机确认低电平有效 |
| LED1～4 | PA5、PA4、PB5、PB9，低电平有效 |
| 上、下、确认、返回 | PB12～PB15 |

AHT30 检查状态和 CRC；BMP280 探测 0x76/0x77 并读取工厂校准参数；当前实板地址为 0x77。DC01 校验四字节帧并处理过期、重新同步及 UART 错误。无效数据在 OLED 显示“故障”，云端省略数值并通过 `fault_mask` 表示，报警判断不会把无效值当零。

MQ-135 使用上臂 1 kΩ、下臂 2 kΩ 分压：AO=PA7×1.5；AO 0～4.5 V 映射为气体相对值 0～100%。它不是 ppm 标定值。模拟输入悬空与某些真实电压无法仅靠 ADC 区分，需要保持正确接线。

默认采集 2 s、历史 60 s、云端上报 5 s。五项内部单位依次为 0.01℃、0.01%RH、μg/m³、Pa、0.01%；OLED 和云端使用实际单位，气压为 hPa。

## 本地业务与操作

七个根菜单：数据界面、阈值调控、执行器开关、WiFi 状态、存储信息、时间、警告。上/下选择或翻页，确认进入或保存，返回退一级或取消，长按返回回到总览。默认总览→温湿度→气压→颗粒物→气体，每 5 s 轮播；自动模式操作后 30 s 恢复轮播，手动模式保持当前页。

阈值编辑使用草稿，确认校验通过才提交，返回或报警打断取消草稿。下限必须小于上限；采集周期 2～60 s，记录周期 10～3600 s 且不得短于采集周期，上报周期 2～3600 s。

| 指标 | 默认下/上限 | 回差 | 二级额外偏离 |
|---|---|---|---|
| 温度 | 10 / 35℃ | 0.5℃ | 5℃ |
| 湿度 | 20 / 80%RH | 2%RH | 10%RH |
| 颗粒物 | 0 / 75 μg/m³ | 5 μg/m³ | 75 μg/m³ |
| 气压 | 900 / 1100 hPa | 2 hPa | 20 hPa |
| 气体相对值 | 0 / 60% | 3 个百分点 | 20 个百分点 |

恢复要求进入方向回差内连续三个有效采样；窄阈值区间会收紧回差。修改阈值后，已有报警也按恢复规则解除。一级慢间歇蜂鸣、LED 常亮，二级快间歇蜂鸣、LED 闪烁。LED1 对应温湿度、LED2 颗粒物、LED3 气压、LED4 气体。

首次、新增或升级报警弹出警告；返回可退出持续报警提示。警告页确认切换消音，其他页长按确认约 1 s 消音。新增/升级会重新提醒，全部恢复后清除消音。颗粒物或气体上限报警强制排风，优先于手动关；消音只影响蜂鸣。LED 顺序测试每灯 250 ms，报警优先。

## 时间和掉电存储

使用实板 PCF8563，显示北京时间，云端时间戳为 UTC 毫秒。RTC 低电压或日期无效时继续本地测控，历史标“未校时”。校时入口为“时间→手动校时”，逐项调整年、月、日、时、分、秒，最后确认写入，返回取消。

AT24C256 前 1 KiB 为配置/保留区；余下 992×32 B 为循环历史。配置双副本含版本、序号、CRC、提交标志；记录含有效标志、报警、执行器状态及 CRC。写满覆盖最旧项。历史上下换记录，确认切换三页；清空须二次确认。

## OneNET 与配套 APP

`Core/network_credentials.h` 为本机参数生成结果；`python Tools/configure_network.py` 从相邻 `云平台参数` 目录的 config.ini、Token.log、wifi.ini 重新生成。本次产品 ID 为 `e12w4fcPwE`、设备名为 `don1ng`，MQTT 地址为 `e12w4fcPwE.mqtts.acc.cmcconenet.cn:1883`。更换账号、网络或 Token 后重新生成、构建并烧录。安卓 App 1.0.1 已内置同一组新参数，首次安装及从旧版覆盖升级均自动配置，无需导入。

物模型、35 属性/3 事件/1 消音服务及示例在交付文档的 `OneNET/物模型字段清单.md`。云端配置整批校验后提交，非法批次返回 400；有效批次返回 200，EEPROM 异步完成后 `config_pending` 清零。远程风扇命令以 `fan_state`、`fan_forced` 判断实际动作。离线继续采集、报警和存储；重连同步当前状态与配置，事件队列有界，不批量补传全部本地历史。

## 验证与工具

`verify_build.py` 检查唯一 Release 目标、源文件清单、配置快照、零错误/零告警、容量、栈及实际链接，并导出 BIN。检查确认 USB 服务、控制台、USBD、PCD/HCD 和调试命令均未链接，OneNET/ESP 网络链路正常保留。芯片启动文件中的 USB/CAN 共用向量使用默认弱处理函数。

主机测试通过 283 项业务断言、云回调套件、88 项 EEPROM 断言、61 项服务断言、49 项 BSP 断言、8 项软件 I²C 断言及 4 项 SWD 解码测试，日志位于 `Output/Tests/results.txt`。主机测试使用本机安装的 GCC、Clang 或 TinyCC，工程不附带编译器：

```powershell
./Tools/test.ps1 -Compiler <本机C编译器路径>
python -B Tools/read_board_state.py --check-layout
```

`read_board_state.py --check-layout` 只校验 Release AXF 的 15 个服务/运行状态符号，不访问硬件。烧录匹配的固件后，可运行 `python -B Tools/read_board_state.py` 通过 SWD 读取业务状态；`python -B Tools/capture_oled.py 总览` 可读取 OLED 帧缓冲。工具不提供 USB 串口入口。

最终运行所需的 STM32 HAL/CMSIS、原 OneNET 通信代码及传感器公式来源见 `THIRD_PARTY.md`。`python -B Tools/package_delivery.py` 可按需生成仅包含 Release 固件的最终交付包；包内 `固件/SHA256SUMS.txt` 用于校验 HEX/BIN。
