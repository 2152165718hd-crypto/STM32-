# LCD 图标许可

温度计、水滴、卫星、时钟为16×16单色像素资源，在 `Application/ui/ui_renderer.c` 的 `icon()` 中以16行 `uint16_t` 绘制，共128字节，无解码库或动态内存。位图按本项目像素网格重新绘制，设计参考 [Lucide](https://github.com/lucide-icons/lucide) 同名线条图标。

保留官方完整 ISC 与 Feather MIT 说明于 `LUCIDE_LICENSE.txt`，来源 `lucide-icons/lucide/main/LICENSE`，获取日期2026-10-03。许可文本随源码保留，界面预览可由固件验证工具重新生成。原有驱动/库许可继续保留。

QuecPython solution-tracker（Apache-2.0）仅作为模块组织参考，本项目 C 定位与 AT 状态机自行实现，未复制其联网定位代码。
