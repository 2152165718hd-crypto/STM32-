# 板级接口

引脚和连接器对应见 [PINMAP](../../Docs/PINMAP.md)。BSP 包含 GPIO/HAL/DMA/中断转发；器件命令和业务逻辑在 Hardware 与 Services/Application。

| 目录 | 功能 |
|---|---|
| KEY | PB14、PA8、PB15、PA9 上拉低有效四键 |
| I2C | PB12/PB13 开漏软件 I²C、释放与恢复 |
| Modem | PB6/PB7 USART1、PB8 DTR、RX 环形 DMA/IDLE、TX DMA与恢复 |
| LCD | PA5/PA7 SPI1、PA4/PA3/PA2/PA1控制、DMA发送及错误计数 |
| Storage | Sector6/7读取、字编程、指定扇区擦除 |
| LED | PC13 心跳/故障指示基础操作 |
| USB | PA11/PA12 FS PHY、PCD、FIFO、USB中断及硬件故障路径 |

I²C/LCD 的毫秒延时通过模板 SYSTEM/delay，调度器运行时可让出 CPU。UART 回调只移动接收字节并记录丢字，不执行业务或格式化；modem_service 是唯一收发调用者。USB 服务接口与模板保持一致。
