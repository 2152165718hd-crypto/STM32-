# 第三方来源与复用说明

本文件说明随工程保留的代码和参考资料。原作者版权、文件头及许可证保留在对应目录；移植不改变上游许可。

| 来源 | 使用范围 / 修改 | 许可与位置 |
|---|---|---|
| [LibDriver AHT30](https://github.com/libdriver/aht30) | AHT30 状态、数据打包、CRC 思路，适配软件 I²C 和定点接口；`BSP/aht30.c` | MIT，`ThirdParty/AHT30-LICENSE.txt` |
| Bosch BMP280 数据手册 BST-BMP280-DS001，附录 8；[Bosch SensorAPI](https://github.com/boschsensortec/BMP280_SensorAPI) | 工厂校准数据和整数补偿公式，接口及运行状态机按本工程适配 | 随附 Bosch BSD-3-Clause 说明 `ThirdParty/Bosch-LICENSE.txt`；没有完整引入 SensorAPI |
| ST STM32F1 HAL 和 STM32F1 Device CMSIS | 原工程官方外设驱动、芯片寄存器定义、启动与系统文件 | 以文件头为准；本工程 ST 文件为 BSD-3-Clause，`ThirdParty/STM32-HAL-LICENSE.md` |
| ARM CMSIS Core | Cortex-M3 核心定义 | Apache-2.0，`ThirdParty/ARM-CMSIS-Apache-2.0.txt` |
| 用户原工程 OLED、KEY、ESP-01S、MQTT/OneNET 和菜单服务 | 显示、按键、联网及产品菜单；包含 UART/AT 错误恢复、产品回调和精简字模 | 保留源文件现有说明；原工程没有为所有模块提供独立许可证，不另行声明许可 |
| 用户参考目录 `D:/Desktop/项目模板/模块代码` 的 PCF8563、AT24C256 示例 | 参考寄存器访问、页边界和日期编码，适配共用软件 I²C、有界写入和事务格式 | 原参考代码未提供明确许可证，不虚构许可 |

以上均为最终固件运行所需的原有基础驱动、通信代码或传感器公式来源。工程不附带额外调试协议库或主机编译器。Keil/ARMCC、ST-Link CLI、Python/Pillow 和主机测试 C 编译器使用本机安装；主机测试通过 `Tools/test.ps1 -Compiler <编译器路径>` 指定 GCC、Clang 或 TinyCC。实现说明见工程 README 与验收报告。
