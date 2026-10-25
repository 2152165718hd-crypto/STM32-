# 驱动来源、版本与移植记录

原始源码快照和 SHA-256 见 `ThirdParty/manifest.json`。下列原始快照均不加入 Keil 编译，实际移植文件位于 Drivers/Hardware；许可证随实际代码保存。

| 组件 | 来源与版本 | 许可 | 本项目使用 |
|---|---|---|---|
| SHT31 | [Sensirion/embedded-i2c-sht3x](https://github.com/Sensirion/embedded-i2c-sht3x)，`4026a907aa9045ffc2a2813302e8ee5e69c96846` | BSD-3-Clause，官方头部与 LICENSE 保留 | 直接复用单次测量、命令、CRC、温湿度换算和官方软件 I²C HAL |
| Quectel AT/MQTT | [hamsadev/ril](https://github.com/hamsadev/ril)，`378ccf4d0cfaeb0e1dad48ce78d155493bc63c71` | MIT，EG800K/LICENSE | 复用 Quectel MQTT 指令格式和异步结果判定模式，移植到本模板的通信服务 |
| EG800K 参考流程 | [Shynspin/EG800K_MQTT](https://github.com/Shynspin/EG800K_MQTT)，`34bd0c79995c22bb75a138cf82693e934c10f04f` | 原仓库未单独提供 LICENSE；仅作流程参考 | 对照 GNSS、MQTT 命令使用和初始化流程；不将 Arduino/C++ 源码编入固件 |
| ST7735 | 用户提供 `D:/Desktop/项目模板/模块代码/TFT_ST7735`，四个文件原始 SHA-256 记录在 manifest | 用户提供，未另附 LICENSE | 保留屏幕初始化/旋转/颜色/ASCII 字库与绘图，移植 STM32F1 总线到本项目 BSP |
| JSON | [zserge/jsmn](https://github.com/zserge/jsmn)，`25647e692c7906b96ffd2b05ca54c097948e879c`，已核对头文件 | MIT，Middlewares/jsmn/LICENSE | 静态 token、父关系、严格模式，并加有界 JSON 语法验证 |

## SHT31 修改

平台回调由 `sensirion_gpio_port.c` 转到 PB12/PB13 开漏 BSP。保留官方时钟拉伸超时和 CRC。包装层探测 0x44 / 0x45，通信/CRC/范围失败时立即返回无效，下一周期重新探测。官方头文件/实现中无参数函数声明补充 `(void)` 以通过 AC5 严格警告检查；测量命令与换算算法保留。

## EG800K 修改

RIL 的原始协议实现用于其他移远模块，本项目没有把其整套 RTOS、HAL 或业务结构带入模板。移植复用点为 `QMTOPEN/QMTCONN/QMTSUB/QMTPUB` 指令构造及结果解析；重新适配模板的 UART DMA、AT 事务回调、增量拼帧和任务请求队列。GNSS 接口以独立 `eg_gnss_fix_t` 返回固定小数数据。

增加命令 OK/异步 URC 分离、客户端与消息 ID 匹配、提示符与发布结果区分、有限缓冲区、JSON 分包/转义处理、超时和重同步。`QMTPUBEX` 通过测试命令探测，不支持时使用 `QMTPUB` 与 Ctrl-Z。网络、PDP、SIM 与 GNSS 的流程由本项目 modem_service 串行组织。

2026-10-03 实板核对模块版本为 `EG800KCNGCR07A06M04`；已收到 ATI、CPIN、CEREG、CSQ、CFUN、COPS、CGATT、QGPS 查询响应，GNSS 已启用。诊断查询增加只读的 `AT+CFUN?`、`AT+COPS?`、`AT+CGATT?`，用于检查注册被拒绝的原因。实际定位返回 `DSAT_CME_GNSS_NOT_FIXED_NOW`；实际 MQTT 指令/URC 行为等待蜂窝注册成功后验证。

## ST7735 修改

原 STM32F1 HAL/SPI/引脚依赖替换为 `BSP/LCD`，以 SPI1 12MHz、DMA 分块发送。保留原绘图接口、ASCII 字库、RGB565、屏幕偏移和初始化序列。默认方向为 90° 横屏，也支持 270°；新增实际宽高查询接口，旋转时交换原始面板偏移，横屏为 X=1、Y=2。

项目中文 16×16 字形由 `Tools/generate_font.py` 使用本机 SimSun 生成。2026-10-03 修复旧版绘制原点 `(0,-2)` 截掉顶部笔画的问题：在较大画布提取完整笔画、居中装入字形单元，并拒绝超出单元的字形。中文绘制改用旋转后的屏幕宽高，增加混排文字宽度测量和区域限宽接口。业务区域缓存、横屏布局与错误重绘位于 Application/ui；BSP 保存传输错误统计。

## JSON 与数值工具

jsmn 按原许可证保存。OneNET 层在 token 解析之前验证标点、对象/数组结构、数字、转义与控制字符，拒绝重复必需字段和不支持的配置属性。固定小数、CRC32 和 UTC 换算放入 `Middlewares/iot_support`，用于多个层，避免硬件驱动依赖上层服务。
