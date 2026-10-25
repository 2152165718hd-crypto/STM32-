# 架构与 Keil 分组

固件采用 App → Services → BSP。设备驱动、采集服务、时间服务、存储服务和执行器服务按职责组织。硬件接线、报警规则、数值单位、EEPROM 数据格式及 OneNET 物模型保持兼容。

```mermaid
flowchart TD
    App[App：业务、报警、菜单页面] --> Services[Services：采集、时间、存储、执行器、云]
    Services --> BSP[BSP：独立驱动与通用 I²C 传输]
    App --> Common[Common：类型、配置、日期、CRC、格式化]
    Services --> Common
    BSP --> Common
    App -. OLED 绘图与按键 .-> BSP
    Cloud[Cloud 服务] --> Protocol[OneNET 中间件：通用网络接口]
    Protocol --> Port[Cloud/onenet_port.c：ESP 适配]
    Port --> BSP
```

## 目录和分组

| 目录 / Keil 分组 | 职责 |
|---|---|
| App | `app.c` 编排服务；`app_logic.c` 判断报警；`Menu.c` 定义产品页面 |
| Services | Sensor、Time、Storage、Actuator、Cloud、Menu；保留按职责组织的子目录 |
| BSP | 一个平铺目录，共 14 对小写 `.c/.h`；解码和换算合入对应 `.c`，引脚和时钟配置位于对应 `.h` |
| Common | `monitor_types`、`config_model/codec`、`date_time`、`crc16`、`sensor_format`、`text_format` |
| Core | 系统时钟、延时、中断入口、运行统计、项目配置及生成的网络参数 |
| Middlewares | 原 OneNET MQTT 协议代码 |
| HAL / Startup | ST HAL 与 CMSIS 启动文件；CMSIS 系统初始化源文件列在 Core |

唯一 Release 目标的分组和文件顺序为：`App → Services → BSP → Common → Core → Middlewares → HAL → Startup`。自有模块的 `.c/.h` 成对列出，Services 按采集、时间、存储、执行器、云、菜单排列。分组的唯一清单是 `Tools/setup_project.py` 的 `MODULES`；工程文件及 `.uvoptx` 均由该清单生成。

## 驱动与板级配置

每个设备驱动头文件定义自身的 GPIO、有效电平、外设时钟及中断绑定。默认 AHT30、BMP280、AT24C256 共用 PB0/PB1 软件 I²C；PCF8563 使用 PA2/PA3。各驱动保留自身寄存器、协议、校验、补偿及错误计数，不包含 App 或 Services。

| 驱动 | 内容 |
|---|---|
| `aht30` | 有界初始化、测量触发、忙状态和 CRC；定点解码在 `aht30.c` |
| `bmp280` | 0x76/0x77 探测、校准数据与强制测量；整数补偿在 `bmp280.c` |
| `dc01` | USART3 接收、四字节帧同步、校验和 5 s 过期；帧解码在 `dc01.c` |
| `mq135` | ADC1 通道 7；分压与相对值换算在 `mq135.c` |
| `at24c256` | 地址校验、128 B 写入缓存、64 B 页边界、ACK 轮询、20 ms 写超时及结果消费 |
| `pcf8563` | 寄存器与 BCD 编解码、低电压/停止标志、读写时钟 |
| `fan` / `buzzer` / `led` | GPIO 初始化和输出；启动时先写关闭电平再启用输出 |
| `oled` / `oled_data` / `key` / `esp_01s` | 显示与字模、按键事件、ESP UART/AT 状态机 |
| `soft_i2c` | 通用软件 I²C 传输；支持 GPIO 0～15 号引脚，各设备维护自己的实例 |

`App_Init()` 直接调用各设备的初始化函数，然后初始化对应服务。风扇、蜂鸣器、LED 驱动自行开启时钟，在启用输出前写入关闭电平；OLED 和按键独立初始化；PCF8563、各传感器、AT24C256 和 ESP 均在 App 中初始化。Sensor、Time、Storage 和 Cloud 不重复初始化硬件，运行推进仍由对应服务负责。

AHT30、BMP280、AT24C256 和 PCF8563 在各自 `.c` 中保存私有 `SoftI2C` 描述符，按各自头文件的引脚配置初始化。前三者可接到同一组物理线，主循环中的完整 I²C 事务顺序执行。通用 `soft_i2c` 模块不保存板级总线实例；GPIO 时钟由设备驱动按自身配置开启。

## 服务接口与状态所有者

| 所有者 | 主要接口 | 状态与边界 |
|---|---|---|
| Sensor | `Sensor_Init/Process/TakeSample/Snapshot/Diagnostics` | 唯一 `SensorSnapshot`；采集周期、有效位、更新时间和序号。完成通知由 `TakeSample` 消费一次 |
| Time | `Time_Init/Process/DateTime/SetTime/Status/Diagnostics` | 北京时间、UTC 秒、时间有效性；低电压、停止、非法日期或读取失败时标无效 |
| Storage | 现有 `Storage_*` | 配置双副本、CRC、提交标志、992 条环形历史、异步队列及查询状态 |
| Actuator | `Actuator_Init/Process/StartLedTest/State` | 唯一实际输出状态；报警接管优先，消音仅影响蜂鸣器，报警中断 LED 顺序测试 |
| Cloud | `Cloud_Init/Process/OnAlarm/Status` | 上报、回执、事件队列、重试和重连；统一 WiFi/MQTT 状态及诊断 |
| App | `App_Config/CommitConfig/Alarm/SetMute/Revision` | 当前配置、报警判断、业务版本号；现有采集与执行器查询转发到所属服务 |

服务状态查询返回只读指针。驱动错误计数由服务按需汇总，无需在 App 保存第二套状态。菜单通过服务读取采集、时间、存储、网络和执行器，OLED 绘图和按键仍使用直接驱动 API。

Storage 是唯一调用 `AT24C256_Process` 的上层模块；其他模块不得消费写结果或启动 EEPROM 写入。驱动的 `BeginWrite → Process → Busy/Result` 仅处理物理传输，`Result` 为 0 未完成、1 成功、2 失败且读取后清零。Storage 负责先取消提交标志、写数据、回读核对、最后写提交标志的事务。

Cloud 的配置与消音命令经 `CloudCommandHandlers` 回调交给 App。回调结构需具有静态生命周期。`CloudInputs` 的配置、样本、报警指针只在当次 `Cloud_Process` 中借用，调用结束立即清除；服务仅复制需要排队的事件摘要。配置整批校验和回调提交成功返回 200，非法配置或回调拒绝返回 400，队列已满时不执行命令。

应用先调用 `ESP_Init()`；网络适配的 `OneNetPort_Init()` 只注册回调并检查 ESP 是否已初始化。OneNET 的通用网络接口声明留在 `Middlewares/OneNet_MQTT/onenet_port.h`，ESP 实现位于 `Services/Cloud/onenet_port.c`。OneNET 和 ESP 的文本格式化均使用 Common。Cloud 不包含 App 头文件。`CloudStatus.credentials_ready` 表示参数就绪，`configured` 表示云功能启用且参数就绪；关闭云功能时菜单仍可正确显示参数状态。

## 初始化与主循环

`main()` 执行运行统计初始化、HAL/时钟/延时，然后调用 `App_Init` 与菜单初始化。`App_Init` 先初始化风扇、蜂鸣器、LED、OLED 和按键，再依次初始化 PCF8563/Time、传感器/Sensor、AT24C256/Storage、Actuator、ESP/Cloud。所有设备初始化调用均在 `App/app.c` 中。

每次 `App_Process` 先推进 Cloud 并处理远程命令，再推进 Time/Sensor、消费采集通知并判断报警，然后推进 Actuator、提交需要的历史记录并推进 Storage。主循环随后处理按键和绘制菜单。全部状态机使用静态内存；EEPROM 写入等待和测量等待不使用阻塞延时。

USART1、USART3 和 TIM2 向量入口由 `Core/stm32f1xx_it.c` 集中转发到 ESP、DC01 和按键驱动。外设状态仍由驱动或服务管理。

## 添加模块

1. 在 BSP 添加小写设备 `.c/.h`，在该驱动 `.h` 定义引脚、极性、时钟和中断绑定；协议、解码和换算均放在对应 `.c`，由 `App_Init()` 直接调用初始化函数。
2. 需要调度、事务、重试或聚合时，在 Services 添加服务。执行器加入 Actuator 即可；产品报警规则在 App 判断。
3. 共享类型和纯工具放入 Common；通过输入参数或注入回调连接业务，服务不反向包含 App。
4. 更新 `setup_project.py` 的明确清单，运行生成脚本及架构检查，再执行相关主机测试和 Release 构建。

```powershell
python Tools/setup_project.py
python Tools/verify_architecture.py --check-idempotence
./Tools/test.ps1 -Compiler <本机C编译器路径>
./Tools/build.ps1
python Tools/verify_build.py
python -B Tools/read_board_state.py --check-layout
```

## 最终配置与验证

版本 2.2 仅有 Release 目标；`APP_CLOUD_ENABLE=1`、`MF_CUSTOM_ONLY=1`。USB CDC、调试控制台、产品命令、USB 配置宏、中间件及 PCD/HCD/LL USB 驱动实现均已移除。STM32 启动文件保留芯片规定的中断向量，USB/CAN 共用入口使用默认弱处理函数。

工程附带的主机编译器、示例、旧目标配置、旧固件和架构备份已清理。HAL 仅保留最终目标清单中的 13 个源文件；原 OneNET 通信代码和传感器公式用于最终业务。

主机测试通过 283 项业务断言、云回调套件、88 项 EEPROM 断言、61 项服务断言、49 项 BSP 断言、8 项软件 I²C 断言及 4 项 SWD 解码测试。架构检查覆盖所有自有文件、头文件依赖、BSP 驱动成对布局、App 独占设备初始化、EEPROM 唯一推进者及中断入口；连续生成工程和选项文件的结果一致。

Release 重构建为零错误、零告警。`verify_build.py` 检查最终资源、2 KiB 栈、配置快照及 USB 移除和云链路实际链接，并导出 BIN；`read_board_state.py --check-layout` 已校验 15 个服务/运行状态符号。日志与校验值位于 `Output/Release`、`Output/Tests/results.txt`、`Output/build-verification.json`。

最终固件尚未烧录到实板。通过 SWD 读取状态前须先烧录对应固件，确保 AXF 一致。
