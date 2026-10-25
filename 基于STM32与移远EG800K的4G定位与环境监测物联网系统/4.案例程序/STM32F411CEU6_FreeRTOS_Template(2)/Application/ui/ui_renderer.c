/**
 ******************************************************************************
 * @file    ui_renderer.c
 * @brief   TFT LCD 仪表盘图形渲染引擎与多页面卡片视图实现
 *          - 基于微缓存 (Widget Differential Cache) 的局部差分重绘引擎
 *          - 智能脏矩形清除与字符串边界防穿透截断
 *          - 4 套专业卡片页面：
 *            * Page 0: 环境监测 (SHT31 温湿度大字号展示、定位/MQTT在线标签、4G信号柱、上报周期)
 *            * Page 1: 高精定位 (双视图: 经纬度/航速/高程主视图 vs 搜星/信噪比/星数/DOP诊断视图)
 *            * Page 2: 网络通信 (SIM卡状态、4G网络注册、MQTT连接态、通信成功/失败/重连统计)
 *            * Page 3: 系统设置 (上报周期大字号编辑、长按加速状态提示、Flash持久化保存提示)
 *          - 页脚智能多级状态提示条与 4 页面导航圆点 (Pagination Dots)
 *          - LCD 硬件传输错误自愈重构机制 (bsp_lcd_errors 联动整页重绘)
 ******************************************************************************
 */

#include "ui/ui_renderer.h"
#include "Hardware/ST7735/TFT_ST7735.h"
#include "Hardware/ST7735/TFT_Chinese.h"
#include "BSP/LCD/bsp_lcd.h"
#include "iot_support/iot_util.h"
#include <stdio.h>
#include <string.h>

#if ST7735_ROTATION != ST7735_ROTATION_90 && ST7735_ROTATION != ST7735_ROTATION_270
#error The dashboard requires a 160x128 landscape rotation
#endif

/* ====================================================================
 * 屏幕几何尺寸与沉浸式暗黑科技风格调色盘 (RGB565 16位颜色宏)
 * ==================================================================== */
#define UI_WIDTH      160U                              /*!< 仪表盘物理宽度 (像素) */
#define UI_FOOTER_Y   108U                              /*!< 页脚状态提示栏起始行坐标 (像素) */
#define UI_BG         ST7735_COLOR565(8, 16, 24)        /*!< 仪表盘深蓝黑底层背景色 */
#define UI_PANEL      ST7735_COLOR565(16, 28, 40)       /*!< 卡片仪表容器暗青灰背景色 */
#define UI_HEADER     ST7735_COLOR565(20, 36, 52)       /*!< 顶部标题栏与页脚栏基底背景色 */
#define UI_MUTED      ST7735_COLOR565(160, 180, 196)    /*!< 次级信息与标签弱化灰蓝文本色 */
#define UI_CYAN       ST7735_COLOR565(64, 216, 232)     /*!< 核心高亮青色强调色 (主特征、进度指示) */
#define UI_GREEN      ST7735_COLOR565(104, 224, 152)    /*!< 正常就绪与在线状态清新浅绿色 */
#define UI_GOLD       ST7735_COLOR565(255, 200, 88)     /*!< 告警、离线与参数编辑高饱和金色 */
#define UI_RED        ST7735_COLOR565(255, 112, 112)    /*!< 致命错误与保存失败警示红色 */

/* 文本横向对齐方式枚举 */
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

/**
 * @brief 单个局部刷新控件的渲染微缓存 (Widget Differential Cache) 结构体
 */
typedef struct
{
    char text[64];              /*!< 上次成功绘制到该区域的文本字符串内容 */
    const FontDef *font;        /*!< 上次绘制所使用的字体指针 (NULL 表示中文字模) */
    uint16_t color;             /*!< 上次绘制的前景色 */
    uint16_t background;        /*!< 上次绘制的背景色 */
    uint8_t valid;              /*!< 缓存条目当前是否有效 (发生错误或切页时置 0) */
} widget_cache_t;

/* 页面最多支持 10 个独立差分刷新槽位 (每个控件独占一个固定的槽位 ID) */
static widget_cache_t previous[10];

/* 页面与子视图布局跟踪变量 */
static unsigned last_page = 99;
static unsigned last_layout = 99;
static uint32_t last_errors;

/**
 * @brief       局部差分控件文本渲染核心算法
 * @param[in]   id: 控件唯一槽位编号 (0~9)
 * @param[in]   x: 控件所属矩形边界左上角列坐标
 * @param[in]   y: 控件所属矩形边界左上角行坐标
 * @param[in]   width: 控件矩形边界宽度 (像素)
 * @param[in]   height: 控件矩形边界高度 (像素)
 * @param[in]   text: 待绘制的最新文本字符串
 * @param[in]   color: 文本前景色 (RGB565)
 * @param[in]   background: 矩形背景色 (RGB565)
 * @param[in]   font: ASCII 字体指针 (Font_7x10 或 Font_11x18)；若为 NULL 则使用 UTF-8 中英混排引擎
 * @param[in]   align: 横向对齐方式 (ALIGN_LEFT / ALIGN_CENTER / ALIGN_RIGHT)
 * @retval      int: 1 触发了实际重绘更新; 0 内容与缓存完全一致，跳过重绘
 * @note        【局部微缓存差分重绘与防闪烁设计理念】：
 *              1. 缓存快照比对：对比该控件槽位的 text、font、color、background 和 valid 标志。
 *                 若完全相同，立即返回 0，彻底阻断对 SPI 总线与 LCD 控制器的任何写入；
 *              2. 脏矩形基底清洗：一旦发生变更，首先绘制 (width × height) 纯色背景矩形，
 *                 不仅擦除了旧文本像素，且即便新文本比旧文本短，也不会残留右侧陈旧杂乱像素；
 *              3. 动态字号自适应降级：若大字体 (Font_11x18) 文本长度超出限定宽度，自动降级为 Font_7x10；
 *              4. 视口几何对齐计算：根据对齐模式精准计算绘制起点 left 与 top，实现严格垂直水平居中；
 *              5. 严格边界防穿透渲染：在循环绘制 ASCII 字符时，硬性校验 `left + font->width <= x + width`，
 *                 杜绝字符串换行回车包裹到 x=0 破坏其它卡片区域；
 *              6. SPI 传输硬件容错追踪：通过读取 bsp_lcd_errors() 比较前后错误计数器。若绘制期间发生
 *                 SPI 总线撕裂或 DMA 超时，主动使缓存失效，促使下一帧重新完整重绘。
 */
static int text_region(unsigned id, uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                       const char *text, uint16_t color, uint16_t background,
                       const FontDef *font, unsigned align)
{
    widget_cache_t *cache = &previous[id];
    const FontDef *requested_font = font;
    uint32_t errors = bsp_lcd_errors();
    uint16_t text_width, text_height, left, top;

    /* 1. 微缓存碰撞检测：若完全无变化则跳过刷新 */
    if (cache->valid && cache->color == color && cache->background == background &&
        cache->font == font && !strcmp(cache->text, text))
    {
        return 0;
    }

    /* 2. 擦除控件所属矩形区域，填充背景基底 */
    ST7735_DrawRectangle(x, y, width, height, background);

    /* 3. 字体自适应回退 */
    if (font && strlen(text) * font->width > width)
    {
        font = &Font_7x10;
    }

    text_width = font ? (uint16_t)(strlen(text) * font->width) : ST7735_TextWidth(text);
    text_height = font ? font->height : 16U;
    left = x;

    /* 4. 水平对齐偏置计算 */
    if (text_width < width)
    {
        left += (align == ALIGN_CENTER) ? (width - text_width) / 2U :
                (align == ALIGN_RIGHT ? width - text_width : 0U);
    }
    top = (uint16_t)(y + (height > text_height ? (height - text_height) / 2U : 0U));

    /* 5. 字符渲染 (ASCII 或 UTF-8 中文) */
    if (font)
    {
        for (const char *p = text; *p && left + font->width <= x + width; p++)
        {
            ST7735_DrawChar(left, top, *p, color, background, font);
            left += font->width;
        }
    }
    else
    {
        ST7735_DrawTextWithin(left, top, (uint16_t)(x + width - left), text, color, background);
    }

    /* 6. 检查 SPI 总线传输是否发生异常 */
    if (errors != bsp_lcd_errors())
    {
        cache->valid = 0;
        return 1;
    }

    /* 7. 更新控件本地微缓存 */
    strncpy(cache->text, text, sizeof(cache->text) - 1U);
    cache->text[sizeof(cache->text) - 1U] = '\0';
    cache->color = color;
    cache->background = background;
    cache->font = requested_font;
    cache->valid = 1;
    return 1;
}

/**
 * @brief       绘制 16x16 单色矢量功能微图标
 * @param[in]   kind: 图标类型 (0:温度计, 1:湿度水滴, 2:卫星天线, 3:基站网络)
 * @param[in]   x: 左上角列坐标
 * @param[in]   y: 左上角行坐标
 * @param[in]   color: 绘制颜色 (RGB565)
 */
static void icon(unsigned kind, uint16_t x, uint16_t y, uint16_t color)
{
    /* 16x16 1-bit 点阵图标数据表 */
    static const uint16_t rows[4][16] = {
      {0x0000,0x0180,0x0240,0x0240,0x0240,0x0240,0x0340,0x0340,0x0340,0x0340,0x0660,0x0C30,0x0DB0,0x0660,0x03C0,0x0000}, /* 温度计 */
      {0x0000,0x0180,0x0180,0x0240,0x0240,0x0420,0x0420,0x0810,0x1008,0x1008,0x1028,0x0848,0x0420,0x03C0,0x0000,0x0000}, /* 湿度水滴 */
      {0x0000,0x0C00,0x1200,0x2100,0x1200,0x0C60,0x0480,0x0300,0x01C0,0x0420,0x0810,0x0420,0x03C0,0x0000,0x0000,0x0000}, /* 卫星天线 */
      {0x0000,0x03C0,0x0420,0x0810,0x1008,0x1188,0x1188,0x1108,0x1108,0x1088,0x0840,0x0420,0x03C0,0x0000,0x0000,0x0000}  /* 4G基站 */
    };

    for (unsigned row = 0; row < 16; row++)
    {
        for (unsigned col = 0; col < 16; col++)
        {
            if (rows[kind % 4][row] & (0x8000U >> col))
            {
                ST7735_DrawPixel((uint16_t)(x + col), (uint16_t)(y + row), color);
            }
        }
    }
}

/**
 * @brief       绘制当前页面的全局静态基底外框 (标题栏、底栏、卡片静态背景与装饰线)
 * @param[in]   page: 当前活动页面索引 (0~3)
 * @note        仅在页面切换、子视图形态切换或底层 SPI 发生故障恢复时调用一次。
 */
static void frame(unsigned page)
{
    static const char *titles[] = {"环境", "定位", "网络", "设置"};
    char number[8];

    /* 全屏填充深底暗黑背景 */
    ST7735_FillScreen(UI_BG);

    /* 顶部导航标题栏 (高度 22 像素) 与青色强调竖条 */
    ST7735_DrawRectangle(0, 0, UI_WIDTH, 22, UI_HEADER);
    ST7735_DrawRectangle(0, 0, 3, 22, UI_CYAN);

    /* 底部通用状态栏 (高度 20 像素) */
    ST7735_DrawRectangle(0, UI_FOOTER_Y, UI_WIDTH, 20, UI_HEADER);
    icon(page==0?0:page==1?2:3,8,3,UI_CYAN);
    ST7735_DrawText(28, 3, titles[page], ST7735_WHITE, UI_HEADER);
    snprintf(number, sizeof(number), "%u/4", page + 1U);
    ST7735_DrawString(131, 6, number, UI_MUTED, UI_HEADER, &Font_7x10);
    if (page == 0)
    {
        /* Page 0: 环境监测卡片布局 (左右分立的温湿度大数字卡片面板) */
        ST7735_DrawRectangle(4, 26, 74, 46, UI_PANEL);
        ST7735_DrawRectangle(82, 26, 74, 46, UI_PANEL);
        ST7735_DrawRectangle(4, 26, 74, 2, UI_GOLD);
        ST7735_DrawRectangle(82, 26, 74, 2, UI_CYAN);
        icon(0, 8, 29, UI_GOLD);
        ST7735_DrawText(25, 29, "温度", UI_MUTED, UI_PANEL);
        icon(1, 85, 29, UI_CYAN);
        ST7735_DrawText(102, 29, "湿度", UI_MUTED, UI_PANEL);
        ST7735_DrawString(65, 32, "C", UI_MUTED, UI_PANEL, &Font_7x10);
        ST7735_DrawString(145, 32, "%", UI_MUTED, UI_PANEL, &Font_7x10);
    }
    else if (page == 2)
    {
        /* Page 2: 网络通信卡片布局 (底部通信统统计面板基底) */
        ST7735_DrawRectangle(4, 60, 152, 48, UI_PANEL);
        ST7735_DrawText(8, 60, "成功", UI_MUTED, UI_PANEL);
        ST7735_DrawText(8, 76, "失败", UI_MUTED, UI_PANEL);
        ST7735_DrawText(8, 92, "重连", UI_MUTED, UI_PANEL);
    }
    else if (page == 3)
    {
        /* Page 3: 参数设置卡片布局 (周期调节大数值背景框) */
        ST7735_DrawRectangle(4, 26, 152, 46, UI_PANEL);
        ST7735_DrawRectangle(4, 26, 3, 46, UI_CYAN);
        ST7735_DrawText(12, 29, "上报周期", UI_MUTED, UI_PANEL);
    }
}

/**
 * @brief       根据 4G CSQ 信号质量绘制 4 阶阶梯式蜂窝信号强度柱状指示条
 * @param[in]   x: 信号条起始列坐标
 * @param[in]   y: 信号条起始行坐标
 * @param[in]   csq: 原始 CSQ 信号值 (0~31 为有效; 99 为未知/无信号)
 * @note        信号格数折算公式：`bars = (csq + 7) / 8` (0~7: 1格, 8~15: 2格, 16~23: 3格, 24~31: 4格)；
 *              每柱宽 3 像素、间距 2 像素，激活柱呈现清新绿色 (UI_GREEN)，未激活柱呈现暗色 (UI_HEADER)。
 */
static void signal_bars(uint16_t x, uint16_t y, uint8_t csq)
{
    unsigned bars = (csq <= 31U) ? (csq + 7U) / 8U : 0U;
    for (unsigned i = 0; i < 4; i++)
    {
        ST7735_DrawRectangle((uint16_t)(x + i * 5U), (uint16_t)(y + 8U - i * 2U),
                             3, (uint16_t)(2U + i * 2U), (i < bars) ? UI_GREEN : UI_HEADER);
    }
}

/**
 * @brief       绘制包含 CSQ 数值与图形阶梯条的综合信号区域 (绑定微缓存槽位)
 * @param[in]   id: 控件微缓存槽位 ID
 * @param[in]   x: 左上角列坐标
 * @param[in]   y: 左上角行坐标
 * @param[in]   csq: 原始 CSQ 信号质量 (0~31 / 99)
 */
static void signal_region(unsigned id, uint16_t x, uint16_t y, uint8_t csq)
{
    char text[16];
    if (csq <= 31U)
    {
        snprintf(text, sizeof(text), "CSQ %u", csq);
    }
    else
    {
        strcpy(text, "CSQ --");
    }

    if (text_region(id, x, y, 72, 16, text, (csq <= 31U) ? UI_MUTED : UI_GOLD,
                    UI_BG, &Font_7x10, ALIGN_LEFT))
    {
        signal_bars((uint16_t)(x + 52U), (uint16_t)(y + 3U), csq);
    }
}

/**
 * @brief       绘制底部状态提示栏与 4 页面导航圆点 (Pagination Dots)
 * @param[in]   s: 系统状态只读快照指针
 * @param[in]   page: 当前活动页面索引 (0~3)
 * @note        【智能多级状态交互提示优先级】：
 *              1. config_pending: "正在保存..." (金色)；
 *              2. editing: "确认保存 返回取消" (金色)；
 *              3. Page 3 设置页: "确认进入编辑" (青色)；
 *              4. Page 2 网络页未配云: "未配置云参数" (金色)；
 *              5. Page 1 定位页: "确认看位置" 或 "确认看卫星" (青色)；
 *              6. 默认提示: "上/下翻页" (弱化白)；
 *              在浏览模式下于右侧绘制 4 颗 5x5 像素导航圆点，高亮当前所在页面。
 */
static void footer(const iot_snapshot_t *s, unsigned page)
{
    const char *hint = "上/下翻页";
    uint16_t color = UI_MUTED;

    if (s->config_pending)
    {
        hint = "正在保存...", color = UI_GOLD;
    }
    else if (s->editing)
    {
        hint = "确认保存 返回取消", color = UI_GOLD;
    }
    else if (page == 3)
    {
        hint = "确认进入编辑", color = UI_CYAN;
    }
    else if (page == 2 && !s->cloud_configured)
    {
        hint = "未配置云参数", color = UI_GOLD;
    }
    else if (page == 1)
    {
        hint = s->location_details ? "确认看位置" : "确认看卫星", color = UI_CYAN;
    }

    /* 渲染页脚提示文本并驱动导航圆点 */
    if (text_region(1, 4, UI_FOOTER_Y, 152, 20, hint, color, UI_HEADER, NULL, ALIGN_LEFT) &&
        !s->editing && !s->config_pending)
    {
        for (unsigned i = 0; i < 4; i++)
        {
            ST7735_DrawRectangle((uint16_t)(123U + i * 9U), 116, 5, 5,
                                 (i == page) ? UI_CYAN : UI_MUTED);
        }
    }
}

/**
 * @brief       Page 0: 环境监测卡片视图数据渲染
 * @param[in]   s: 系统状态快照指针
 * @note        - 左右分栏以 Font_11x18 大字号展示 SHT31 温度 (摄氏度) 与相对湿度 (%RH)
 *              - 下方展示定位就绪状态 ("定位有效" / "等待定位")
 *              - 展示云端链路状态 ("云端在线" / "云端离线")
 *              - 展示 4G CSQ 信号质量与当前设定的数据上报周期
 */
static void environment(const iot_snapshot_t *s)
{
    char temperature[24], humidity[24], period[24];

    if (s->sensor_valid)
    {
        iot_format_fixed(temperature, sizeof(temperature), s->temperature_milli / 10, 2);
        iot_format_fixed(humidity, sizeof(humidity), s->humidity_milli / 10, 2);
    }
    else
    {
        strcpy(temperature, "--.--");
        strcpy(humidity, "--.--");
    }

    /* 渲染温湿度大数字卡片 */
    text_region(2, 8, 48, 66, 20, temperature, s->sensor_valid ? UI_GOLD : UI_MUTED,
                UI_PANEL, &Font_11x18, ALIGN_CENTER);
    text_region(3, 86, 48, 66, 20, humidity, s->sensor_valid ? UI_CYAN : UI_MUTED,
                UI_PANEL, &Font_11x18, ALIGN_CENTER);

    /* 渲染状态标签 */
    text_region(4, 4, 74, 72, 16, s->location.valid ? "定位有效" : "等待定位",
                s->location.valid ? UI_GREEN : UI_GOLD, UI_BG, NULL, ALIGN_LEFT);
    text_region(5, 84, 74, 72, 16, s->mqtt_connected ? "云端在线" : "云端离线",
                s->mqtt_connected ? UI_GREEN : UI_GOLD, UI_BG, NULL, ALIGN_LEFT);

    /* 渲染信号强度与周期 */
    signal_region(6, 4, 92, s->csq);
    snprintf(period, sizeof(period), "周期%lus", (unsigned long)s->report_interval);
    text_region(7, 84, 92, 72, 16, period, UI_MUTED, UI_BG, NULL, ALIGN_LEFT);
}

/**
 * @brief       将多源定位子系统能力状态枚举转换为易读的文本缩写
 * @param[in]   state: 状态码 (0:未知, 1:不可用, 2:就绪, 3:繁忙, 4:开启, 5:重试)
 * @retval      const char*: 状态字符串 (如 "READY", "BUSY")
 */
static const char *cap_name(unsigned state)
{
    static const char *names[] = {"?", "N/A", "READY", "BUSY", "ON", "RETRY"};
    return (state < 6U) ? names[state] : "?";
}

/**
 * @brief       Page 1: 高精度定位与卫星星历诊断双视图渲染
 * @param[in]   s: 系统状态快照指针
 * @note        【双视图自适应呈现模式】：
 *              - 卫星诊断/搜星视图 (当 s->location_details 为 1 或尚未取得首次定位时)：
 *                * 搜星动态动画旋转指示符 ("|/-\\" 逐秒轮转) 与搜星持续时间；
 *                * 卫星解算状态：已用卫星数 / 视界可见卫星数；
 *                * 载噪比 CN0 (dB-Hz) 与水平精度因子 HDOP；
 *                * 4 级 CN0 信号质量微柱状图；
 *                * A-GNSS 辅助星历状态、GPS/北斗 (BDS) 双星座解算状态、Wi-Fi/基站扫描辅助状态；
 *              - 定位结果主视图 (当定位有效且处于主视图模式时)：
 *                * 经纬度高精度坐标 (保留 7 位小数，10^-7 度分辨率)；
 *                * 综合定位精度半径 (米) 及精度估算来源标识；
 *                * 航向高程 (H: 海拔高度) 与地面运动速度 (V: m/s)；
 *                * ISO8601 UTC 经农历平闰年算法换算出的北京时间 ("YYYY/MM/DD hh:mm:ss")。
 */
static void positioning(const iot_snapshot_t *s)
{
    const location_fix_t *f = &s->location;
    const location_status_t *g = &s->gnss_status;
    char text[64], a[24], b[24], local[24];
    uint16_t color = f->valid ? ST7735_WHITE : UI_MUTED;

    /* 1. 搜星态或用户主动按 OK 键展开的卫星诊断子视图 */
    if (s->location_details || !f->source)
    {
        snprintf(text, sizeof(text), "%s %lus %c",
                 s->location_details ? "卫星详情" : (g->phase == 0 ? "准备定位" : (g->phase == 2 ? "卫星就绪" : "正在搜星")),
                 (unsigned long)g->search_s, "|/-\\"[g->search_s % 4U]);
        text_region(2, 4, 26, 152, 16, text, UI_CYAN, UI_BG, NULL, ALIGN_LEFT);

        if (g->used < 0) strcpy(a, "?"); else snprintf(a, sizeof(a), "%d", g->used);
        if (g->visible < 0) strcpy(b, "?"); else snprintf(b, sizeof(b), "%d", g->visible);
        snprintf(text, sizeof(text), "卫星 用%s/可%s", a, b);
        text_region(3, 4, 44, 152, 16, text, ST7735_WHITE, UI_BG, NULL, ALIGN_LEFT);

        if (g->cn0 < 0) strcpy(a, "--"); else snprintf(a, sizeof(a), "%d", g->cn0);
        if (g->hdop_centi < 0) strcpy(b, "--"); else iot_format_fixed(b, sizeof(b), g->hdop_centi, 2);
        snprintf(text, sizeof(text), "CN0 %s  DOP %s", a, b);
        if (text_region(4, 4, 62, 152, 16, text, UI_MUTED, UI_BG, &Font_7x10, ALIGN_LEFT))
        {
            for (unsigned i = 0; i < 4; i++)
            {
                ST7735_DrawRectangle((uint16_t)(132 + i * 5), (uint16_t)(72 - i * 2),
                                     3, (uint16_t)(2 + i * 2),
                                     (g->cn0 >= 20 + (int)i * 10) ? UI_GREEN : UI_BG);
            }
        }

        snprintf(text, sizeof(text), "A-GNSS %s", cap_name(g->agnss));
        text_region(5, 4, 80, 152, 16, text, UI_GOLD, UI_BG, &Font_7x10, ALIGN_LEFT);

        if (s->location_details)
        {
            snprintf(text, sizeof(text), "GPS:%s BDS:%s",
                     (g->constellations & 1) ? "YES" : "?",
                     (g->constellations & 2) ? "YES" : "?");
        }
        else
        {
            snprintf(text, sizeof(text), "WiFi:%s Cell:%s", cap_name(g->wifi), cap_name(g->cell));
        }
        text_region(6, 4, 98, 152, 10, text, UI_MUTED, UI_BG, &Font_7x10, ALIGN_LEFT);
        return;
    }

    /* 2. 定位成功后的高精经纬度航向主视图 */
    iot_format_fixed(a, sizeof(a), f->latitude_e7, 7);
    snprintf(text, sizeof(text), "纬度 %s", a);
    text_region(2, 4, 26, 152, 16, text, color, UI_BG, NULL, ALIGN_LEFT);

    iot_format_fixed(a, sizeof(a), f->longitude_e7, 7);
    snprintf(text, sizeof(text), "经度 %s", a);
    text_region(3, 4, 44, 152, 16, text, color, UI_BG, NULL, ALIGN_LEFT);

    if (f->accuracy_m < 0)
    {
        snprintf(text, sizeof(text), "精度未知  %lus", (unsigned long)f->age_s);
    }
    else
    {
        snprintf(text, sizeof(text), "%s%ldm  %lus",
                 f->accuracy_estimated ? "估计 " : "精度 ", (long)f->accuracy_m, (unsigned long)f->age_s);
    }
    text_region(4, 4, 62, 152, 16, text, f->valid ? UI_CYAN : UI_MUTED, UI_BG, NULL, ALIGN_LEFT);

    if (f->valid && (f->source == LOC_GNSS || f->source == LOC_FUSED) && s->gnss_valid)
    {
        iot_format_fixed(a, sizeof(a), s->altitude_cm / 10, 1);
        iot_format_fixed(b, sizeof(b), s->speed_cms / 10, 1);
        if (s->altitude_cm <= -100000 || s->altitude_cm >= 100000)
            iot_format_fixed(a, sizeof(a), s->altitude_cm / 100, 0);
        if (s->speed_cms >= 100000)
            iot_format_fixed(b, sizeof(b), s->speed_cms / 100, 0);
        snprintf(text, sizeof(text), "H:%sm V:%sm/s", a, b);
    }
    else if (!f->valid)
    {
        strcpy(text, "上次位置 已失效");
    }
    else
    {
        snprintf(text, sizeof(text), "H:-- V:--  GNSS:%lus", (unsigned long)g->search_s);
    }
    text_region(5, 4, 80, 152, 16, text, color, UI_BG, NULL, ALIGN_LEFT);

    /* 渲染北京时间 */
    if (!iot_utc_to_beijing(f->sampled_at, local, sizeof(local)))
    {
        strcpy(local, "----/--/-- --:--:--");
    }
    text_region(6, 4, 98, 152, 10, local, UI_MUTED, UI_BG, &Font_7x10, ALIGN_CENTER);
}

/**
 * @brief       Page 2: 4G 蜂窝网络与 OneNET MQTT 链路状态卡片视图渲染
 * @param[in]   s: 系统状态快照指针
 * @note        展示 SIM 卡状态、4G 注册网络状态、MQTT 在线态、通信成功/失败/重连计数器。
 */
static void network(const iot_snapshot_t *s)
{
    char text[32];

    snprintf(text, sizeof(text), "SIM %s", s->sim_ready ? "就绪" : "未就绪");
    text_region(2, 4, 25, 78, 16, text, s->sim_ready ? UI_GREEN : UI_GOLD, UI_BG, NULL, ALIGN_LEFT);

    snprintf(text, sizeof(text), "4G %s", s->network_registered ? "注册" : "未注册");
    text_region(3, 84, 25, 72, 16, text, s->network_registered ? UI_GREEN : UI_GOLD, UI_BG, NULL, ALIGN_LEFT);

    snprintf(text, sizeof(text), "MQTT %s", !s->cloud_configured ? "--" : (s->mqtt_connected ? "在线" : "离线"));
    text_region(4, 4, 43, 78, 16, text, s->mqtt_connected ? UI_GREEN : UI_GOLD, UI_BG, NULL, ALIGN_LEFT);

    signal_region(5, 84, 43, s->csq);

    /* 通信统计数字看板 (成功绿色、失败红色高亮、重连白色) */
    for (unsigned i = 0; i < 3; i++)
    {
        uint32_t counts[] = {s->reports_ok, s->reports_failed, s->reconnects};
        snprintf(text, sizeof(text), "%lu", (unsigned long)counts[i]);
        text_region(i + 6U, 46, (uint16_t)(60U + i * 16U), 106, 16, text,
                    (i == 0) ? UI_GREEN : ((i == 1 && counts[i]) ? UI_RED : ST7735_WHITE),
                    UI_PANEL, &Font_7x10, ALIGN_RIGHT);
    }
}

/**
 * @brief       Page 3: 系统参数设置与 Flash 双 Bank 磨损均衡持久化视图渲染
 * @param[in]   s: 系统状态快照指针
 * @note        展示当前已生效上报周期或正在编辑中的临时周期数值，提示长按加速调节与断电保留特性。
 */
static void settings(const iot_snapshot_t *s)
{
    char value[24];
    const char *status = "范围 1-3600 秒", *detail = "断电保留配置";
    uint16_t color = UI_MUTED;

    snprintf(value, sizeof(value), "%lu s", (unsigned long)(s->editing ? s->edit_interval : s->report_interval));
    text_region(2, 12, 48, 136, 22, value, s->editing ? UI_GOLD : UI_CYAN,
                UI_PANEL, &Font_11x18, ALIGN_CENTER);

    text_region(3, 116, 29, 36, 16, s->editing ? "编辑" : "秒", UI_MUTED, UI_PANEL, NULL, ALIGN_RIGHT);

    if (s->config_pending)
    {
        status = "正在保存", detail = "", color = UI_GOLD;
    }
    else if (!s->config_save_ok)
    {
        status = "保存失败 请重试", detail = "待保存值已保留", color = UI_RED;
    }
    else if (s->editing)
    {
        status = "上/下 调整", detail = "长按加速 1-3600s", color = UI_GOLD;
    }

    text_region(4, 4, 75, 152, 16, status, color, UI_BG, NULL, ALIGN_CENTER);
    text_region(5, 4, 92, 152, 16, detail, UI_MUTED, UI_BG, NULL, ALIGN_CENTER);
}

/**
 * @brief       初始化 UI 渲染引擎及 LCD 显示硬件
 */
void ui_renderer_init(void)
{
    ST7735_Init();
    ST7735_FillScreen(UI_BG);
    memset(previous, 0, sizeof(previous));
    last_page = 99;
    last_errors = bsp_lcd_errors();
}

/**
 * @brief       依据最新系统快照渲染当前活动卡片页面
 * @param[in]   s: 包含所有传感器、网络与系统状态的只读快照指针
 * @note        【差分状态重构与硬件自愈调度流程】：
 *              1. 检测页面切页、子视图切页或 SPI 总线硬件丢步错误；
 *              2. 一旦发生上述跳变，清空上期微缓存 previous[]，并调用 frame(page)
 *                 重构全屏背景、标题栏与卡片面板基底；
 *              3. 顶部标题栏实时绘制动态模块标签 tag (SHT31 / GNSS / WiFi / CELL / FUSED / EG800K)；
 *              4. 路由分发渲染对应页面卡片内容 (environment / positioning / network / settings)；
 *              5. 统一渲染页脚交互提示与当前页导航圆点。
 */
void ui_renderer_draw(const iot_snapshot_t *s)
{
    unsigned page = s->page % 4U;
    unsigned layout = (page == 1) ? (s->location_details || !s->location.source) : 0;
    uint32_t begin_errors = bsp_lcd_errors();
    const char *tag = (page == 0) ? "SHT31" :
                      ((page == 1) ? ((s->location.source == LOC_GNSS) ? "GNSS" :
                                      ((s->location.source == LOC_WIFI) ? "WiFi" :
                                       ((s->location.source == LOC_CELL) ? "CELL" :
                                        ((s->location.source == LOC_FUSED) ? "FUSED" : "SEARCH")))) :
                       ((page == 2) ? "EG800K" : "SEC"));

    /* 若页面、布局或底层 SPI 发生故障，触发基底全屏重构 */
    if (last_page != page || last_layout != layout || last_errors != begin_errors)
    {
        memset(previous, 0, sizeof(previous));
        frame(page);
        last_page = page;
        last_layout = layout;
    }

    /* 顶部标题栏动态模块状态标签 */
    text_region(0, 80, 3, 44, 16, tag, (page == 1 && !s->location.valid) ? UI_GOLD : UI_CYAN,
                UI_HEADER, &Font_7x10, ALIGN_CENTER);

    /* 页面分发 */
    if (page == 0)
    {
        environment(s);
    }
    else if (page == 1)
    {
        positioning(s);
    }
    else if (page == 2)
    {
        network(s);
    }
    else
    {
        settings(s);
    }

    /* 页脚栏与分页指示 */
    footer(s, page);

    /* 记录当前错误代次，若产生新错误促使下一周期全量修复 */
    last_errors = begin_errors;
}

