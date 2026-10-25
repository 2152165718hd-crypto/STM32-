# 项目分层与运行流程

沿用模板 Core、Application、Services、Middlewares、Drivers 五层结构。引脚、HAL 和寄存器操作集中于 BSP/SYSTEM；外挂器件驱动保持协议和数据解析；硬件驱动不依赖应用快照或 RTOS。

| 目录 | 内容 |
|---|---|
| Core | HAL/时钟启动、四键/串口 BSP 初始化、USB 启动、中断汇聚与 FreeRTOS 钩子 |
| Application/tasks | 采集、定位、通信、按键、显示；原有 CLI 与心跳任务 |
| Application/ui | 四键事件状态机、四页中文渲染与区域缓存 |
| Application/cli | 原有会话感知输入、分词、ANSI/超长行处理 |
| Services/iot | 互斥保护的快照、请求队列、网络/MQTT 事件组、诊断计数 |
| Services/location | GNSS/Wi-Fi/Cell 候选管理、位置有效期、模组定位流程与 OneNET CA |
| Services/modem | 唯一 AT 调用者；初始化、SIM/注册/PDP、MQTT、GNSS 请求与重连 |
| Services/onenet | 属性 JSON 编解码、周期下发校验与应答 |
| Services/config | CRC/提交标记、双区追加配置日志、恢复与保存 |
| Services/console、fault | 模板 USB 发送/接收服务、会话隔离、故障现场 |
| Middlewares | FreeRTOS、ST USB、jsmn，以及跨层共用的纯数值/CRC/UTC 工具 |
| Drivers/BSP | 软件 I²C、SPI/DMA、USART/DMA、四键、配置 Flash、LED、USB PHY |
| Drivers/Hardware | Sensirion SHT31、ST7735、EG800K AT/MQTT/GNSS 协议 |
| Drivers/SYSTEM | HSE/PLL、DWT、延时、芯片信息与运行统计 |
| Config | RTOS、HAL、缓冲区/时序/存储配置及独立私有云配置 |

```mermaid
flowchart TD
    Boot[Core 启动及 IRQ 转发] --> App[Application 任务]
    App --> State[Services 快照 / 队列 / 事件组]
    State --> Modem[Services 唯一通信任务]
    Modem --> AT[Hardware EG800K 协议]
    Modem --> Cloud[Services OneNET JSON]
    Modem --> Store[Services 配置日志]
    App --> Sensor[Hardware SHT31]
    App --> Display[Hardware ST7735]
    AT --> UART[BSP USART1 + DMA]
    Sensor --> I2C[BSP 软件 I2C]
    Display --> SPI[BSP SPI1 + DMA]
    Store --> Flash[BSP Sector6 / Sector7]
```

## Keil 工程分组

打开 `Projects/MDK_ARM/Project.uvprojx` 后，工程树按下面的顺序显示。Keil 工程组只有一层，名称中的数字表示架构层次，同一层使用相同前缀；新增文件应放入所属模块组。

| 工程组 | 内容 |
|---|---|
| `01_Core` | 启动汇编、CMSIS 系统初始化、main、中断入口 |
| `02_Config` | 应用、云参数、FreeRTOS 与 HAL 配置 |
| `03_App_Main` | 应用初始化与任务创建入口 |
| `03_App_Tasks` | 采集、定位、通信、按键、显示、CLI、心跳任务及共用声明 |
| `03_App_UI` | 按键交互状态机、屏幕渲染 |
| `03_App_CLI` | 控制台输入与命令解析 |
| `04_Service_IoT` | 共享数据类型、快照、请求队列与事件组 |
| `04_Service_Location` | 多来源定位、模组定位流程、CA 证书头 |
| `04_Service_Modem` | AT 调度、联网、MQTT 与重连 |
| `04_Service_OneNET` | 物模型 JSON、下发解析与应答 |
| `04_Service_Config` | 配置恢复与 Flash 持久保存 |
| `04_Service_Console` | USB CDC 会话与控制台收发接口 |
| `04_Service_Fault` | 故障快照与诊断 |
| `05_BSP` | I²C、KEY、LCD、LED、Modem、Storage、USB 板级接口 |
| `06_Device_EG800K` | 4G 模组协议与 GNSS 解析 |
| `06_Device_SHT31` | 温湿度驱动、Sensirion 协议与移植接口 |
| `06_Device_ST7735` | 显示驱动、中文字库与 ASCII 字库 |
| `07_System` | 时钟、芯片信息、运行统计与延时 |
| `08_Middleware_Common` | IoT 数值/CRC/UTC 工具、jsmn JSON 解析头 |
| `08_Middleware_FreeRTOS` | RTOS 内核、Cortex-M4F 移植与 heap_4 |
| `08_Middleware_USB` | ST USB Device 核心、CDC 类与板级适配 |
| `09_STM32_HAL` | 实际参与编译的 STM32 HAL/LL 源码 |
| `10_Docs` | 项目说明、架构、引脚、驱动来源、定位调度及 BSP/器件说明 |

默认展开应用入口和任务组，其余组折叠。模块内的 `.c/.h` 按名称成对排列，SHT31 与 ST7735 的驱动入口排在各自组的最前面；共用声明和证书头放在所属模块内。工程与 `Project.uvoptx` 的组顺序、文件编号及展开状态同步维护。

当前编译项为 **74 个 C 文件和 1 个启动汇编**。`ThirdParty` 保存的上游参考代码、`Tools` 中的测试代码和底层库中的示例文件不加入固件编译。

## 调度与共享状态

| 新任务 | 优先级 | 静态栈（words） | 调度 |
|---|---:|---:|---|
| modem | 6 | 2048 | 每 5ms 推进状态机；单条 AT 等待有截止时间 |
| keys | 5 | 512 | 每 10ms 扫描；30ms 消抖 |
| sensor | 4 | 768 | 每 1000ms 单次测量，CRC 验证 |
| gnss | 3 | 384 | 每 1000ms 向队列提交一次定位请求 |
| display | 2 | 1536 | 每 200ms 检查快照，更新变化行 |

所有栈静态分配。CLI 栈为 1024 words；原有 USB 发送、心跳、Idle、Timer 任务保留。栈大小是配置值，实际高水位仍须通过实板 `tasks` 验证。

状态锁只保护字段更新/复制；Flash 写入、串口、屏幕和格式化不在状态锁内执行。请求队列深度为 12；GNSS/手动上报同类请求合并，配置与诊断请求保留顺序。网络/MQTT 事件组控制可发送状态；GNSS 在无 SIM/无网络时仍可请求。三个配置入口均由通信任务串行调用保存接口；最后成功提交的周期生效。

UART RX 环形 DMA 为 2048 字节，软件环形缓冲为 4096 字节。HT/TC/IDLE 回调读取实时 DMA 游标，防止回调乱序重放字节。串口溢出、错误或 TX 超时推进丢字代次并重新同步；SPI DMA、UART DMA/IDLE 和 USB 相关 IRQ 使用优先级 6。

## 上报与重连

AT 引擎增量拼接应答与 URC；MQTT 打开/连接/订阅等待命令 OK 和对应异步结果，订阅/发布结果匹配客户端与消息 ID。发送提示符、模块发布结果和 OneNET 属性应答分别处理。OneNET 应答等待 30 秒。初始化各步骤有界，PDP/MQTT 打开最多 60 秒；重连退避 1、2、4……60 秒。

无云参数仍采集、显示、定位和接受配置。断网只保留最新快照；连接恢复后安排一次最新状态上报。普通周期使用 Tick 截止时间；手动请求不修改该截止时间。无定位的手动请求保留首次无效定位上报，得到有效定位后补报；若已有上报在等待应答，先完成该事务。

读取快照时按采样 Tick 判断有效性：SHT31 3 秒、GNSS 5 秒。失败立即标为无效。云端不提交无效测量的数值字段，界面显示无效；不会用零值作为有效测量。GNSS UTC 转北京时间仅用于显示，云端保持 UTC。

## Flash 日志

两个 128KiB 扇区分别从 `0x08040000`、`0x08060000` 开始。每条记录 32 字节，包含 magic、版本、序号、周期、CRC、预留字段和最后写入的提交字。启动扫描两个区，按序号恢复最新有效记录。CRC 错误或提交字不完整的记录被跳过；无有效记录恢复 2 秒。允许周期为 1～3600 秒，已有有效配置优先于默认值。

数值未改变时不写 Flash、不重置上报计时。当前区满后擦除另一区、写入并验证新记录，再将它作为当前区。旧有效记录在新记录提交前保持。扇区擦除会暂停从 Flash 执行的代码，因此擦除后主动重建串口/网络同步；该维护操作也计入 RX 重同步统计。

## 显示与故障诊断

屏幕使用 160×128 横屏，顶部标题占 22 像素，底部操作提示占 20 像素。环境页为温湿度双卡片，定位页为完整坐标、海拔、速度与北京时间，网络页为连接状态和上报计数，设置页突出上报周期及保存反馈。中文 16×16，普通 ASCII 7×10，大数值 11×18。按独立区域缓存文字、字体及颜色，仅更新变化区域；文字缩短时先清除所属区域，避免残影。SPI 传输错误后，下个刷新周期重新绘制整页，避免错误命令影响其他区域。

ST7735 驱动提供旋转后的实际宽高；中文绘制支持限定区域宽度，完整字形超出区域时停止，避免换行覆盖相邻组件。字库生成先在足够大的画布绘制并提取完整笔画，再居中放入 16×16 单元；移除了旧版固定的 -2 像素偏移，并检查字形尺寸和笔画像素数。

保留模板的 USB 会话/DTR、发送槽、任务统计、DWT、故障专用栈和 `g_crash_dump`。LED 心跳与系统故障指示用于开发诊断。业务没有报警逻辑或阈值配置。
