/**
 ******************************************************************************
 * @file    key_input.h
 * @brief   UI 按键输入事件引擎与 UI 状态机驱动头文件
 *          - 4 路独立按键 (SW1~SW4) 软件滤波消抖状态机
 *          - 多级连发加速算法 (普通 1s 步进 -> 2s 快速 10s 步进 -> 5s 极速 60s 步进)
 *          - SW3 确认键 2000ms 长按判定与释放防抖去重
 *          - 双键齐按防鬼影互锁抑制 (Anti-Ghosting Interlock)
 *          - UI 页面路由 (4 页面循环轮转) 与上报周期调节模型
 ******************************************************************************
 */

#ifndef KEY_INPUT_H
#define KEY_INPUT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 单路按键通道软件消抖与时序跟踪结构体
 */
typedef struct
{
    uint32_t changed;       /*!< 电平最近一次发生翻转的时间戳 (ms)，用于 30ms 软件消抖判定 */
    uint32_t pressed;       /*!< 按键进入稳定按下态的起始时间戳 (ms)，用于长按/连发时长计算 */
    uint32_t repeat;        /*!< 下一次触发连发事件的到期时间戳 (ms) (首发延迟 500ms，后续间隔 100ms) */
    uint8_t raw;            /*!< 当前物理引脚瞬时采样电平 (1: 按下/有效; 0: 松开) */
    uint8_t stable;         /*!< 经 30ms 滤波确认后的稳定滤波电平 (1: 按下; 0: 松开) */
    uint8_t long_sent;      /*!< 长按事件是否已派发标记 (防止释放时误触发短按事件) */
} key_channel_t;

/**
 * @brief 4 路按键输入采集器聚合上下文
 */
typedef struct
{
    key_channel_t channels[4];  /*!< 通道数组: 0:SW1(UP), 1:SW2(DOWN), 2:SW3(OK), 3:SW4(BACK) */
} key_input_t;

/**
 * @brief 按键事件位掩码枚举
 */
enum
{
    KEY_EVENT_UP         = 1,       /*!< SW1 向上键单击或常规连发事件 (步进 +1) */
    KEY_EVENT_DOWN       = 2,       /*!< SW2 向下键单击或常规连发事件 (步进 -1) */
    KEY_EVENT_OK         = 4,       /*!< SW3 确认键释放单击事件 */
    KEY_EVENT_BACK       = 8,       /*!< SW4 返回键释放单击事件 */
    KEY_EVENT_LONG_OK    = 64,      /*!< SW3 确认键持续按住 >= 2000ms 长按事件 (触发即时数据上报) */
    KEY_EVENT_UP_FAST    = 256,     /*!< SW1 向上键按住 >= 2000ms 快速连发标志 (步进 +10) */
    KEY_EVENT_DOWN_FAST  = 512,     /*!< SW2 向下键按住 >= 2000ms 快速连发标志 (步进 -10) */
    KEY_EVENT_UP_TURBO   = 1024,    /*!< SW1 向上键按住 >= 5000ms 极速连发标志 (步进 +60) */
    KEY_EVENT_DOWN_TURBO = 2048     /*!< SW2 向下键按住 >= 5000ms 极速连发标志 (步进 -60) */
};

/**
 * @brief       采集按键物理原始掩码并运行消抖、连发与长按事件合成算法
 * @param[in,out] input: 按键解析器上下文指针
 * @param[in]   raw: 4 位按键当前物理瞬时掩码 (位 0:SW1, 位 1:SW2, 位 2:SW3, 位 3:SW4)
 * @param[in]   now: 当前系统时钟滴答时间戳 (ms)
 * @retval      uint16_t: 合成出的按键事件位掩码 (KEY_EVENT_xxx 的按位或组合)
 */
uint16_t key_input_sample(key_input_t *input, uint8_t raw, uint32_t now);

/**
 * @brief UI 界面视图模型结构体
 */
typedef struct
{
    uint8_t page;           /*!< 当前显示的页面索引 (0:环境监测, 1:定位信息, 2:网络通信, 3:系统设置) */
    uint8_t editing;        /*!< 是否处于参数编辑模式 (1: 编辑态; 0: 浏览态) */
    uint8_t details;        /*!< 定位页面子视图切换 (0: 经纬度/航速/高程; 1: 卫星信噪比/星数/DOP) */
    uint16_t interval;      /*!< 编辑中的临时上报周期数值 (单位: 秒, 范围: 1~3600) */
} ui_model_t;

/**
 * @brief UI 状态机触发的高层业务动作枚举
 */
enum
{
    UI_ACTION_NONE,         /*!< 无需触发外部动作 */
    UI_ACTION_SAVE,         /*!< 用户确认修改配置，触发配置持久化至 Flash 存储并同步云端 */
    UI_ACTION_REPORT        /*!< 用户长按 OK 键，触发传感器采样与 MQTT 即时上报 */
};

/**
 * @brief       UI 视图模型事件驱动与状态机推进函数
 * @param[in,out] model: UI 视图模型指针
 * @param[in]   events: key_input_sample() 合成的按键事件掩码
 * @param[in]   interval: 系统当前已生效的上报周期基准值 (秒)
 * @retval      unsigned: UI 状态机输出动作 (UI_ACTION_NONE / SAVE / REPORT)
 */
unsigned ui_model_handle(ui_model_t *model, uint16_t events, uint32_t interval);

#ifdef __cplusplus
}
#endif

#endif /* KEY_INPUT_H */

