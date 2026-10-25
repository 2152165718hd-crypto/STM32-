# 原理图与网表引脚

依据 `2.硬件原理图/STM32与移远EG800K的4G定位与环境监测物联网系统原理图.pdf` 和同名 `.tel` 网表。U1 为 STM32F411 核心板连接器。软件不使用模板旧 PA0 单按键。

| 网名/功能 | U1 连接器引脚 | MCU 引脚 | 初始化及用途 |
|---|---:|---|---|
| SHT31_SCL | 1 | PB12 | 开漏软件 I²C，空闲释放 |
| SHT31_SDA | 2 | PB13 | 开漏软件 I²C，空闲释放 |
| SW1 | 3 | PB14 | 内部上拉，低有效，上翻/加 |
| SW3 | 4 | PB15 | 内部上拉，低有效，确认 |
| SW2 | 5 | PA8 | 内部上拉，低有效，下翻/减 |
| SW4 | 6 | PA9 | 内部上拉，低有效，返回 |
| EG800KCNGC_RX | 14 | PB6 | USART1 TX，AF7，连接模块 RX |
| EG800KCNGC_TX | 15 | PB7 | USART1 RX，AF7，连接模块 TX |
| EG800KCNGC_DTR | 16 | PB8 | 输出低，保持模块唤醒 |
| LCD_BL | 27 | PA1 | 高有效背光 |
| LCD_CS | 28 | PA2 | 低有效片选 |
| LCD_DC | 29 | PA3 | 命令/数据选择 |
| LCD_RES | 30 | PA4 | 低有效复位 |
| LCD_SCL | 31 | PA5 | SPI1 SCK，AF5 |
| LCD_SDA | 33 | PA7 | SPI1 MOSI，AF5 |
| 核心板 LED | 核心板内部 | PC13 | 模板心跳/系统诊断 |
| 核心板 USB | 核心板数据接口 | PA11/PA12 | USB FS DM/DP、CDC 控制台 |

USART1 为 115200、8N1、无硬件流控。RX：DMA2 Stream2 Channel4，循环/HT/TC/IDLE；TX：DMA2 Stream7 Channel4。SPI1 TX：DMA2 Stream3 Channel3；PCLK2 96MHz / 8，初始 SPI 12MHz。IRQ 优先级均为 6。

SHT31 默认尝试 7 位地址 0x44，未响应时尝试 0x45。软件 I²C 支持释放总线、9 个恢复时钟及有界时钟拉伸等待。

EG800K 的供电由开发板和原理图 SW6 处理，网表未提供 MCU 的 PWRKEY/RESET 控制线。固件通过 AT 等待模组就绪；重启 URC 会清除旧网络/GNSS 状态并重新初始化。

主板的充电 Type-C 与 STM32 核心板数据 USB 功能不同，调试线连接核心板数据接口。SPI 屏幕使用 RGB、160×128 横屏，默认旋转 90°；原始面板偏移 X=2、Y=1，横屏地址偏移交换为 X=1、Y=2。安装朝向相反可将 `ST7735_ROTATION` 改为 `ST7735_ROTATION_270`。实际面板朝向与颜色需烧录新版固件后目视确认。
