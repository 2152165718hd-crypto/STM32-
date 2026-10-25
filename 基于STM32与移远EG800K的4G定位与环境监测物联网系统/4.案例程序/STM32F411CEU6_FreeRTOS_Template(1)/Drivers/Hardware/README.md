# 外挂器件驱动

SHT31 复用 Sensirion 官方代码；EG800K 参考并移植 RIL 的 Quectel MQTT 指令/结果处理；ST7735 复用用户驱动。来源、版本、许可证和修改见 [移植记录](../../Docs/DRIVER_PORTS.md)。

本层通过 BSP 访问 I²C/SPI/UART，不直接配置 STM32 引脚，不创建任务，不依赖 Services 快照。EG800K GNSS 使用独立数据结构；共用纯算法位于 Middlewares/iot_support。业务调度由 Application/Services 组织。
