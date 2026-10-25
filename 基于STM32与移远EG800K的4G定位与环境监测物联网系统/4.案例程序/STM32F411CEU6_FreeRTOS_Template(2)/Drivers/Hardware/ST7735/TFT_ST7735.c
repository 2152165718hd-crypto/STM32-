/**
 ******************************************************************************
 * @file    TFT_ST7735.c
 * @brief   ST7735 1.8寸 TFT LCD 驱动控制器核心驱动实现
 *          - 基于 SPI 硬件外设与 DMA 传输通道的硬件窗口式驱动引擎
 *          - 显存地址窗口定位算法 (CASET 列寻址、RASET 行寻址、RAMWR 连续像素写入)
 *          - 屏幕 4 向旋转控制与坐标/偏移量自适应映射 (0°/90°/180°/270°)
 *          - 几何图元与双缓冲块加速绘制 (单点、矩形填充、全屏清除)
 *          - ASCII 单色字模位图解码渲染 (支持等宽字体、行间距与自动折行)
 *          - 越界安全防护与几何坐标视口裁剪引擎 (ST7735_ClipDimension)
 ******************************************************************************
 */

#include "Hardware/ST7735/TFT_ST7735.h"
#include "BSP/LCD/bsp_lcd.h"

/* ====================================================================
 * ST7735 控制器标准指令集定义
 * ==================================================================== */
#define ST7735_SWRESET 0x01     /*!< 软件复位指令 (Software Reset) */
#define ST7735_SLPOUT  0x11     /*!< 退出休眠模式 (Sleep Out)，需延时等待振荡器起振 */
#define ST7735_FRMCTR1 0xB1     /*!< 正常模式帧率控制 (Frame Rate Control 1, In normal mode/Full colors) */
#define ST7735_FRMCTR2 0xB2     /*!< 空闲模式帧率控制 (Frame Rate Control 2, In Idle mode/8-colors) */
#define ST7735_FRMCTR3 0xB3     /*!< 局部模式帧率控制 (Frame Rate Control 3, In Partial mode/full colors) */
#define ST7735_INVCTR  0xB4     /*!< 显示反相控制 (Display Inversion Control) */
#define ST7735_PWCTR1  0xC0     /*!< 电源控制 1 (Power Control 1: GVDD, AVDD) */
#define ST7735_PWCTR2  0xC1     /*!< 电源控制 2 (Power Control 2: VGH, VGL) */
#define ST7735_PWCTR3  0xC2     /*!< 电源控制 3 (Power Control 3: Normal mode/Full colors) */
#define ST7735_PWCTR4  0xC3     /*!< 电源控制 4 (Power Control 4: Idle mode/8-colors) */
#define ST7735_PWCTR5  0xC4     /*!< 电源控制 5 (Power Control 5: Partial mode/full colors) */
#define ST7735_VMCTR1  0xC5     /*!< VCOM 电压控制 1 (VCOM Control 1) */
#define ST7735_COLMOD  0x3A     /*!< 接口像素色彩格式 (Interface Pixel Format, 如 16-bit RGB565) */
#define ST7735_GMCTRP1 0xE0     /*!< 正极性伽马校正设定 (Positive Gamma Correction Setting) */
#define ST7735_GMCTRN1 0xE1     /*!< 负极性伽马校正设定 (Negative Gamma Correction Setting) */
#define ST7735_NORON   0x13     /*!< 正常显示模式开启 (Normal Display Mode On) */
#define ST7735_DISPON  0x29     /*!< 开启显示输出 (Display On) */
#define ST7735_CASET   0x2A     /*!< 列地址寻址窗口设置 (Column Address Set) */
#define ST7735_RASET   0x2B     /*!< 行地址寻址窗口设置 (Row Address Set) */
#define ST7735_RAMWR   0x2C     /*!< 显存连续写入 (Memory Write) */
#define ST7735_INVOFF  0x20     /*!< 关闭色彩反相 (Display Inversion Off) */
#define ST7735_INVON   0x21     /*!< 开启色彩反相 (Display Inversion On) */

/* 显存访问控制寄存器 (Memory Data Access Control) 及其位掩码 */
#define ST7735_MADCTL    0x36   /*!< 显存访问控制寄存器 */
#define ST7735_MADCTL_MX 0x40   /*!< 列地址顺序镜像 (Mirror X / Horizontal Flip) */
#define ST7735_MADCTL_MY 0x80   /*!< 行地址顺序镜像 (Mirror Y / Vertical Flip) */
#define ST7735_MADCTL_MV 0x20   /*!< 行列寻址互换 (Row/Column Exchange, 实现横竖屏切换) */
#define ST7735_MADCTL_ML 0x10   /*!< 垂直扫描方向从底至顶 (Scan Direction Bottom to Top) */

/* 当前活动逻辑分辨率与物理视口像素偏移量 */
static uint16_t st7735_width = ST7735_WIDTH;
static uint16_t st7735_height = ST7735_HEIGHT;
static uint16_t st7735_xstart = ST7735_XSTART;
static uint16_t st7735_ystart = ST7735_YSTART;

/* SPI 批量发送像素双字节缓冲区 (用于颜色流批处理，提升 SPI/DMA 吞吐率) */
static uint8_t st7735_tx_buffer[ST7735_TX_BUFFER_SIZE];

/**
 * @brief       底层 SPI 物理数据流发送包装
 * @param[in]   data: 待发送数据首地址
 * @param[in]   size: 待发送字节数
 */
static void ST7735_SPI_Transmit(const uint8_t *data, size_t size)
{
    (void)bsp_lcd_write(data, size);
}

/* ====================================================================
 * 底层硬件片选 (CS)、复位 (RST) 与数据/命令 (DC) 引脚控制
 * ==================================================================== */

/**
 * @brief 拉低片选信号 (CS=0)，使能 ST7735 SPI 通信
 */
static void ST7735_Select(void)
{
	bsp_lcd_cs(1);
}

/**
 * @brief 拉高片选信号 (CS=1)，释放 ST7735 SPI 通信
 */
static void ST7735_Unselect(void)
{
	bsp_lcd_cs(0);
}

/**
 * @brief 执行 ST7735 硬件引脚电平复位脉冲 (复位拉低 100ms -> 释放拉高 100ms)
 */
static void ST7735_Reset(void)
{
	bsp_lcd_reset(0);
	bsp_lcd_delay_ms(100);
	bsp_lcd_reset(1);
	bsp_lcd_delay_ms(100);
}

/**
 * @brief       在当前已选中的 CS 状态下拉低 DC 写入单个单字节指令
 * @param[in]   cmd: 8 位寄存器控制指令码
 */
static void ST7735_WriteCommandRaw(uint8_t cmd)
{
	bsp_lcd_dc(0);
	ST7735_SPI_Transmit(&cmd, 1U);
}

/**
 * @brief       完整事务方式写入单个指令 (CS 拉低 -> DC 拉低写指令 -> CS 释放)
 * @param[in]   cmd: 8 位寄存器控制指令码
 */
static void ST7735_WriteCommand(uint8_t cmd)
{
	ST7735_Select();
	ST7735_WriteCommandRaw(cmd);
	ST7735_Unselect();
}

/**
 * @brief       在当前已配置的 DC 状态下批量写入数据
 * @param[in]   data: 数据指针
 * @param[in]   data_size: 写入字节数
 */
static void ST7735_WriteDataRaw(const uint8_t *data, size_t data_size)
{
	ST7735_SPI_Transmit(data, data_size);
}

/**
 * @brief       向指定指令寄存器连续写入参数数据块
 * @param[in]   cmd: 8 位控制指令
 * @param[in]   data: 参数数据流首地址
 * @param[in]   data_size: 参数字节数
 */
static void ST7735_WriteCommandData(uint8_t cmd, const uint8_t *data, size_t data_size)
{
	ST7735_Select();
	ST7735_WriteCommandRaw(cmd);

	if ((data != NULL) && (data_size > 0U))
	{
		bsp_lcd_dc(1);
		ST7735_WriteDataRaw(data, data_size);
	}

	ST7735_Unselect();
}

/**
 * @brief       配置 ST7735 显存写入矩形窗口并准备数据写入通道
 * @param[in]   x0: 矩形左上角逻辑列坐标
 * @param[in]   y0: 矩形左上角逻辑行坐标
 * @param[in]   x1: 矩形右下角逻辑列坐标
 * @param[in]   y1: 矩形右下角逻辑行坐标
 * @note        【显存窗口寻址与流式写入时序原理】：
 *              1. 坐标偏移量补正：ST7735 面板驱动芯片内建显存通常为 132x162，实际 LCD 面板物理裁切为
 *                 128x160；不同旋转角度下内部 GRAM 对应视口具有固有原点偏差 (xstart/ystart)，
 *                 此处将逻辑视口坐标统一累加硬件偏置量；
 *              2. 发送 CASET (0x2A)：写入 4 字节数据 [x0_H, x0_L, x1_H, x1_L]，约束后续像素列递增范围；
 *              3. 发送 RASET (0x2B)：写入 4 字节数据 [y0_H, y0_L, y1_H, y1_L]，约束后续像素行递增范围；
 *              4. 发送 RAMWR (0x2C)：触发芯片内部显存写指针归位至 (x0, y0)；
 *              5. 退出时保持 CS=0 (片选选中) 且 DC=1 (数据模式)，允许调用方立即通过 DMA 或 SPI 连续
 *                 推送后续 16-bit RGB565 像素流，达到最高图形传输带宽。
 */
static void ST7735_BeginAddressWindowWrite(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
	uint8_t data[4];

	x0 += st7735_xstart;
	y0 += st7735_ystart;
	x1 += st7735_xstart;
	y1 += st7735_ystart;

	ST7735_Select();

	data[0] = (uint8_t)(x0 >> 8);
	data[1] = (uint8_t)(x0 & 0xFFU);
	data[2] = (uint8_t)(x1 >> 8);
	data[3] = (uint8_t)(x1 & 0xFFU);
	ST7735_WriteCommandRaw(ST7735_CASET);
	bsp_lcd_dc(1);
	ST7735_WriteDataRaw(data, sizeof(data));

	data[0] = (uint8_t)(y0 >> 8);
	data[1] = (uint8_t)(y0 & 0xFFU);
	data[2] = (uint8_t)(y1 >> 8);
	data[3] = (uint8_t)(y1 & 0xFFU);
	ST7735_WriteCommandRaw(ST7735_RASET);
	bsp_lcd_dc(1);
	ST7735_WriteDataRaw(data, sizeof(data));

	ST7735_WriteCommandRaw(ST7735_RAMWR);
	bsp_lcd_dc(1);
}

/**
 * @brief       将指定单一 RGB565 颜色填充至发送缓冲区
 * @param[in]   color: 16 位 RGB565 颜色值
 * @param[in]   byte_count: 需填充的字节总数 (必须为偶数)
 */
static void ST7735_FillTxBuffer(uint16_t color, size_t byte_count)
{
	size_t i;
	uint8_t color_high = (uint8_t)(color >> 8);
	uint8_t color_low = (uint8_t)(color & 0xFFU);

	for (i = 0U; i < byte_count; i += 2U)
	{
		st7735_tx_buffer[i] = color_high;
		st7735_tx_buffer[i + 1U] = color_low;
	}
}

/**
 * @brief       以分块批处理方式向当前显存窗口写入连续同色像素流
 * @param[in]   color: 16 位 RGB565 颜色值
 * @param[in]   pixel_count: 连续像素数量
 * @note        采用 ST7735_TX_BUFFER_SIZE (64 字节) 循环分块传输，
 *              有效兼顾小容量 SRAM 内存开销与 SPI DMA 吞吐效率。
 */
static void ST7735_WriteColorPixels(uint16_t color, size_t pixel_count)
{
	size_t bytes_remaining = pixel_count * 2U;
	size_t buffer_bytes = (bytes_remaining > ST7735_TX_BUFFER_SIZE) ? ST7735_TX_BUFFER_SIZE : bytes_remaining;

	ST7735_FillTxBuffer(color, buffer_bytes);
	while (bytes_remaining > 0U)
	{
		size_t chunk = (bytes_remaining > buffer_bytes) ? buffer_bytes : bytes_remaining;
		ST7735_WriteDataRaw(st7735_tx_buffer, chunk);
		bytes_remaining -= chunk;
	}
}

/**
 * @brief       开启或关闭 LCD 屏幕背光
 * @param[in]   on: 1 开启背光; 0 关闭背光
 */
void ST7735_Backlight(uint8_t on)
{
    bsp_lcd_backlight(on);
}

/**
 * @brief       获取当前逻辑视口宽度 (像素)
 * @retval      uint16_t: 屏幕逻辑宽度 (如 160 或 128)
 */
uint16_t ST7735_GetWidth(void)
{
    return st7735_width;
}

/**
 * @brief       获取当前逻辑视口高度 (像素)
 * @retval      uint16_t: 屏幕逻辑高度 (如 128 或 160)
 */
uint16_t ST7735_GetHeight(void)
{
    return st7735_height;
}

/**
 * @brief       配置屏幕显示旋转方向并重构显存寻址映射与硬件偏置
 * @param[in]   rotation: 旋转方向 (ST7735_ROTATION_0 / 90 / 180 / 270)
 * @note        【MADCTL 寄存器位域与视口转换映射矩阵】：
 *              - 0° (竖屏):
 *                * MADCTL: 默认色彩顺序
 *                * 宽度: ST7735_WIDTH (128), 高度: ST7735_HEIGHT (160)
 *                * 偏置: xstart = ST7735_XSTART, ystart = ST7735_YSTART
 *              - 90° (横屏):
 *                * MADCTL: MX | MV | ML (列镜像 + 行列互换 + 垂直刷新)
 *                * 宽度: 160, 高度: 128 (宽高互换)
 *                * 偏置: xstart = ST7735_YSTART, ystart = ST7735_XSTART (偏置互换)
 *              - 180° (倒置竖屏):
 *                * MADCTL: MX | MY (行列全镜像)
 *                * 宽度: 128, 高度: 160
 *              - 270° (倒置横屏):
 *                * MADCTL: MY | MV (行镜像 + 行列互换)
 *                * 宽度: 160, 高度: 128
 *              - 最后叠加 ST7735_FLIP_X / ST7735_FLIP_Y 硬件翻转校正异形封装面板。
 */
void ST7735_SetRotation(uint8_t rotation)
{
	uint8_t madctl;

	rotation &= 0x03U;
	switch (rotation)
	{
	case ST7735_ROTATION_0:
		madctl = ST7735_MADCTL_MODE;
		st7735_width = ST7735_WIDTH;
		st7735_height = ST7735_HEIGHT;
		st7735_xstart = ST7735_XSTART;
		st7735_ystart = ST7735_YSTART;
		break;
	case ST7735_ROTATION_90:
		madctl = (uint8_t)(ST7735_MADCTL_MX | ST7735_MADCTL_MV | ST7735_MADCTL_ML | ST7735_MADCTL_MODE);
		st7735_width = ST7735_HEIGHT;
		st7735_height = ST7735_WIDTH;
		st7735_xstart = ST7735_YSTART;
		st7735_ystart = ST7735_XSTART;
		break;
	case ST7735_ROTATION_180:
		madctl = (uint8_t)(ST7735_MADCTL_MX | ST7735_MADCTL_MY | ST7735_MADCTL_MODE);
		st7735_width = ST7735_WIDTH;
		st7735_height = ST7735_HEIGHT;
		st7735_xstart = ST7735_XSTART;
		st7735_ystart = ST7735_YSTART;
		break;
	case ST7735_ROTATION_270:
	default:
		madctl = (uint8_t)(ST7735_MADCTL_MY | ST7735_MADCTL_MV | ST7735_MADCTL_MODE);
		st7735_width = ST7735_HEIGHT;
		st7735_height = ST7735_WIDTH;
		st7735_xstart = ST7735_YSTART;
		st7735_ystart = ST7735_XSTART;
		break;
	}

	if (ST7735_FLIP_X)
	{
		madctl ^= ST7735_MADCTL_MX;
	}
	if (ST7735_FLIP_Y)
	{
		madctl ^= ST7735_MADCTL_MY;
	}

	ST7735_WriteCommandData(ST7735_MADCTL, &madctl, sizeof(madctl));
}

/**
 * @brief       ST7735 TFT 控制器硬件外设与内部寄存器全流程初始化
 * @note        【初始化时序与液晶参数标定链条】：
 *              1. 硬件复位与背光初态：调用 bsp_lcd_init() 初始化 SPI 引脚与 DMA，硬件拉低复位脉冲
 *                 100ms 并等待内部上电电路完全稳定；点亮背光；
 *              2. 退出休眠 (SLPOUT 0x11)：发送退出休眠指令，必须延迟等待至少 120ms，
 *                 让驱动 IC 内部的电荷泵 (Charge Pump) 和 RC 振荡器平稳建立基准偏压；
 *              3. 帧率控制 (FRMCTR1/2/3)：设定扫描行周期与分频比，通常标定为 60Hz~75Hz 防闪烁；
 *              4. 电源控制 (PWCTR1~5 & VMCTR1)：配置内部升压网络、VGH/VGL 驱动电平和 VCOM 偏压 (-0.525V)，
 *                 防止液晶分子受直流分量电离老化产生残影；
 *              5. 方向设定：调用 ST7735_SetRotation 建立项目标准的 160x128 横屏模式；
 *              6. 伽马修正：加载 16 级 GMCTRP1 正极性与 GMCTRN1 负极性伽马曲线，确保色彩渐变灰阶线性；
 *              7. 颜色位宽配置：COLMOD (0x3A) 写入 0x05，选定 16-bit RGB 5-6-5 格式；
 *              8. 打开显示 (DISPON 0x29)：唤醒屏幕驱动管脚，延时 120ms 后全屏清空为背景纯色。
 */
void ST7735_Init(void)
{
	const uint8_t frmctr1[] = {0x05U, 0x3CU, 0x3CU};
	const uint8_t frmctr3[] = {0x05U, 0x3CU, 0x3CU, 0x05U, 0x3CU, 0x3CU};
	const uint8_t invctr = 0x03U;
	const uint8_t pwctr1[] = {0x28U, 0x08U, 0x04U};
	const uint8_t pwctr2 = 0xC0U;
	const uint8_t pwctr3[] = {0x0DU, 0x00U};
	const uint8_t pwctr4[] = {0x8DU, 0x2AU};
	const uint8_t pwctr5[] = {0x8DU, 0xEEU};
	const uint8_t vmctr1 = 0x1AU;
	const uint8_t gmctrp1[] = {0x04U, 0x22U, 0x07U, 0x0AU, 0x2EU, 0x30U, 0x25U, 0x2AU,
							0x28U, 0x26U, 0x2EU, 0x3AU, 0x00U, 0x01U, 0x03U, 0x13U};
	const uint8_t gmctrn1[] = {0x04U, 0x16U, 0x06U, 0x0DU, 0x2DU, 0x26U, 0x23U, 0x27U,
							0x27U, 0x25U, 0x2DU, 0x3BU, 0x00U, 0x01U, 0x04U, 0x13U};
	const uint8_t colmod = 0x05U;

	(void)bsp_lcd_init();

	ST7735_Reset();
	ST7735_Backlight(1U);
	bsp_lcd_delay_ms(100);

	ST7735_WriteCommand(ST7735_SLPOUT);
	bsp_lcd_delay_ms(120);
	ST7735_WriteCommandData(ST7735_FRMCTR1, frmctr1, sizeof(frmctr1));
	ST7735_WriteCommandData(ST7735_FRMCTR2, frmctr1, sizeof(frmctr1));
	ST7735_WriteCommandData(ST7735_FRMCTR3, frmctr3, sizeof(frmctr3));
	ST7735_WriteCommandData(ST7735_INVCTR, &invctr, sizeof(invctr));
	ST7735_WriteCommandData(ST7735_PWCTR1, pwctr1, sizeof(pwctr1));
	ST7735_WriteCommandData(ST7735_PWCTR2, &pwctr2, sizeof(pwctr2));
	ST7735_WriteCommandData(ST7735_PWCTR3, pwctr3, sizeof(pwctr3));
	ST7735_WriteCommandData(ST7735_PWCTR4, pwctr4, sizeof(pwctr4));
	ST7735_WriteCommandData(ST7735_PWCTR5, pwctr5, sizeof(pwctr5));
	ST7735_WriteCommandData(ST7735_VMCTR1, &vmctr1, sizeof(vmctr1));
	ST7735_SetRotation(ST7735_ROTATION);

	ST7735_WriteCommandData(ST7735_GMCTRP1, gmctrp1, sizeof(gmctrp1));
	ST7735_WriteCommandData(ST7735_GMCTRN1, gmctrn1, sizeof(gmctrn1));
	ST7735_WriteCommandData(ST7735_COLMOD, &colmod, sizeof(colmod));

	if (ST7735_INVERSE)
	{
		ST7735_WriteCommand(ST7735_INVON);
	}
	else
	{
		ST7735_WriteCommand(ST7735_INVOFF);
	}

	ST7735_WriteCommand(ST7735_NORON);
	bsp_lcd_delay_ms(10);
	ST7735_WriteCommand(ST7735_DISPON);
	bsp_lcd_delay_ms(120);

	ST7735_FillScreen(ST7735_BLUE);
}

/**
 * @brief       一维几何视口边界安全裁剪算法
 * @param[in]   start: 起始像素坐标
 * @param[in]   length: 期望绘制的跨距长度
 * @param[in]   limit: 屏幕在该方向上的最大物理边界 (width 或 height)
 * @retval      uint16_t: 经视口裁剪后的安全跨距长度；若完全位于屏幕外则返回 0
 * @note        防止坐标下溢或跨界向 ST7735 显存写入越界数据导致图像撕裂或控制器死锁。
 */
static uint16_t ST7735_ClipDimension(uint16_t start, uint16_t length, uint16_t limit)
{
	uint32_t end;

	if ((start >= limit) || (length == 0U))
	{
		return 0U;
	}

	end = (uint32_t)start + (uint32_t)length;
	if (end > limit)
	{
		return (uint16_t)(limit - start);
	}

	return length;
}

/**
 * @brief       在指定坐标绘制单个 RGB565 像素点
 * @param[in]   x: 逻辑列坐标
 * @param[in]   y: 逻辑行坐标
 * @param[in]   color: 16 位 RGB565 颜色值
 */
void ST7735_DrawPixel(uint16_t x, uint16_t y, uint16_t color)
{
	uint8_t data[2];

	if ((x >= st7735_width) || (y >= st7735_height))
	{
		return;
	}

	ST7735_BeginAddressWindowWrite(x, y, x, y);

	data[0] = (uint8_t)(color >> 8);
	data[1] = (uint8_t)(color & 0xFFU);

	ST7735_WriteDataRaw(data, sizeof(data));
	ST7735_Unselect();
}

/**
 * @brief       在屏幕指定矩形区域内高速填充纯色色块
 * @param[in]   x: 矩形左上角逻辑列坐标
 * @param[in]   y: 矩形左上角逻辑行坐标
 * @param[in]   width: 矩形宽度 (像素)
 * @param[in]   height: 矩形高度 (像素)
 * @param[in]   color: 16 位 RGB565 填充颜色
 * @note        【硬件窗口加速填充原理】：
 *              1. 调用 ST7735_ClipDimension 对 x 与 y 两个方向分别执行视口裁剪；
 *              2. 配置 CASET 与 RASET 将显存写窗口限定在该矩形范围内；
 *              3. 调用 ST7735_WriteColorPixels 连续流式推送 (w × h) 个像素颜色，
 *                 驱动芯片内部列/行计数器自动递增换行，无需重复发送像素坐标，实现极高刷新率。
 */
void ST7735_DrawRectangle(uint16_t x, uint16_t y, uint16_t width, uint16_t height, uint16_t color)
{
	uint16_t clipped_width;
	uint16_t clipped_height;
	size_t pixel_count;

	clipped_width = ST7735_ClipDimension(x, width, st7735_width);
	clipped_height = ST7735_ClipDimension(y, height, st7735_height);
	if ((clipped_width == 0U) || (clipped_height == 0U))
	{
		return;
	}

	pixel_count = (size_t)clipped_width * (size_t)clipped_height;
	ST7735_BeginAddressWindowWrite(x, y, x + clipped_width - 1U, y + clipped_height - 1U);
	ST7735_WriteColorPixels(color, pixel_count);
	ST7735_Unselect();
}

/**
 * @brief       将 ASCII 字符映射到字模点阵库中的偏移索引
 * @param[in]   c: 待查找的字符
 * @param[in]   font: 字模库指针
 * @param[out]  index: 输出在字模数组中的字符索引
 * @retval      uint8_t: 1 查找成功; 0 字符超出该字体支持范围
 */
static uint8_t ST7735_GetCharIndex(char c, const FontDef *font, uint16_t *index)
{
	uint8_t code = (uint8_t)c;

	if (font == &Font_Custom)
	{
		if (code < 46U)
		{
			return 0U;
		}
		*index = (uint16_t)(code - 46U);
		return 1U;
	}

	if ((code < 32U) || (code > 126U))
	{
		return 0U;
	}

	*index = (uint16_t)(code - 32U);
	return 1U;
}

/**
 * @brief       在指定坐标绘制单个 ASCII 字符点阵
 * @param[in]   x: 字符左上角列坐标
 * @param[in]   y: 字符左上角行坐标
 * @param[in]   c: 待绘制的 ASCII 字符
 * @param[in]   color: 字符前景色 (RGB565)
 * @param[in]   bgColor: 字符背景色 (RGB565)
 * @param[in]   font: 字体点阵结构体指针 (如 Font_7x10, Font_11x18)
 * @note        【位图按位解包与发送批处理】：
 *              字模点阵中每行数据以 32-bit 整型高位对齐存储，函数逐行提取每一位，
 *              若对应位为 1 写入前景色，否则写入背景色，并暂存至 SPI 发送缓冲区，
 *              缓冲区满时批量刷入屏幕，极大降低多次零散调用 SPI 的指令开销。
 */
void ST7735_DrawChar(uint16_t x, uint16_t y, char c, uint16_t color, uint16_t bgColor, const FontDef *font)
{
	uint32_t i;
	uint32_t j;
	uint32_t b;
	uint16_t pixel_color;
	uint16_t char_index;
	uint32_t mask;
	size_t buffer_used = 0U;

	if ((font == NULL) || (font->data == NULL) || (font->width == 0U) || (font->height == 0U))
	{
		return;
	}

	if ((ST7735_ClipDimension(x, font->width, st7735_width) != font->width) ||
		(ST7735_ClipDimension(y, font->height, st7735_height) != font->height))
	{
		return;
	}

	if (!ST7735_GetCharIndex(c, font, &char_index))
	{
		if (font == &Font_Custom)
		{
			return;
		}
		char_index = (uint16_t)('?' - 32);
	}

	mask = (font->width > 16U) ? 0x80000000UL : 0x8000UL;
	ST7735_BeginAddressWindowWrite(x, y, x + font->width - 1U, y + font->height - 1U);

	for (i = 0U; i < font->height; i++)
	{
		b = font->data[char_index * font->height + i];
		for (j = 0U; j < font->width; j++)
		{
			if (buffer_used > (ST7735_TX_BUFFER_SIZE - 2U))
			{
				ST7735_WriteDataRaw(st7735_tx_buffer, buffer_used);
				buffer_used = 0U;
			}

			pixel_color = ((b << j) & mask) ? color : bgColor;
			st7735_tx_buffer[buffer_used] = (uint8_t)(pixel_color >> 8);
			st7735_tx_buffer[buffer_used + 1U] = (uint8_t)(pixel_color & 0xFFU);
			buffer_used += 2U;
		}
	}

	if (buffer_used > 0U)
	{
		ST7735_WriteDataRaw(st7735_tx_buffer, buffer_used);
	}
	ST7735_Unselect();
}

/**
 * @brief       在指定坐标绘制 ASCII 字符串 (支持换行符与屏幕边界自动折行)
 * @param[in]   x: 起始列坐标
 * @param[in]   y: 起始行坐标
 * @param[in]   str: 以 '\0' 结尾的字符串指针
 * @param[in]   color: 文本前景色 (RGB565)
 * @param[in]   bgColor: 文本背景色 (RGB565)
 * @param[in]   font: 字体点阵结构体指针
 */
void ST7735_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t color, uint16_t bgColor, const FontDef *font)
{
	if ((str == NULL) || (font == NULL))
	{
		return;
	}

	while (*str != '\0')
	{
		if (*str == '\n')
		{
			x = 0U;
			y += font->height;
			str++;
			continue;
		}

		if (*str == '\r')
		{
			str++;
			continue;
		}

		if (x + font->width > st7735_width)
		{
			x = 0U;
			y += font->height;
		}

		if (y + font->height > st7735_height)
		{
			break;
		}

		ST7735_DrawChar(x, y, *str, color, bgColor, font);
		x += font->width;
		str++;
	}
}

/**
 * @brief       以指定单一颜色全屏清除/填充屏幕
 * @param[in]   color: 16 位 RGB565 颜色值
 */
void ST7735_FillScreen(uint16_t color)
{
	ST7735_DrawRectangle(0U, 0U, st7735_width, st7735_height, color);
}

/**
 * @brief       在指定坐标绘制 RGB565 位图图像 (支持局部边界裁剪)
 * @param[in]   x: 图像左上角逻辑列坐标
 * @param[in]   y: 图像左上角逻辑行坐标
 * @param[in]   width: 位图原始宽度 (像素)
 * @param[in]   height: 位图原始高度 (像素)
 * @param[in]   image: RGB565 格式像素数据流首地址 (按大端字节序存储)
 * @note        【视口跨界扫描线步进裁剪机制】：
 *              若图像整体完整落在屏幕内，直接调用 DMA 一次性全量写入；
 *              若图像右侧或底部超出屏幕视口，则对每一行扫描线按原图像步长 (pitch = width × 2)
 *              切片寻址，仅向显存窗口推送当前有效可见的 clipped_width 像素，杜绝显存写错位。
 */
void ST7735_DrawImage(uint16_t x, uint16_t y, uint16_t width, uint16_t height, const uint8_t *image)
{
	uint16_t row;
	uint16_t clipped_width;
	uint16_t clipped_height;
	const uint8_t *row_data;

	if (image == NULL)
	{
		return;
	}

	clipped_width = ST7735_ClipDimension(x, width, st7735_width);
	clipped_height = ST7735_ClipDimension(y, height, st7735_height);
	if ((clipped_width == 0U) || (clipped_height == 0U))
	{
		return;
	}

	ST7735_BeginAddressWindowWrite(x, y, x + clipped_width - 1U, y + clipped_height - 1U);

	if (clipped_width == width)
	{
		ST7735_WriteDataRaw(image, (size_t)clipped_width * clipped_height * 2U);
	}
	else
	{
		for (row = 0U; row < clipped_height; row++)
		{
			row_data = image + ((size_t)row * width * 2U);
			ST7735_WriteDataRaw(row_data, (size_t)clipped_width * 2U);
		}
	}
	ST7735_Unselect();
}
