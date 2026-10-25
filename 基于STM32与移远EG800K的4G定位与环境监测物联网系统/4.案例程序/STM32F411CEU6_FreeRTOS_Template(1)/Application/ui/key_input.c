/**
 ******************************************************************************
 * @file    key_input.c
 * @brief   UI 按键输入事件引擎与 UI 状态机驱动实现
 *          - 4 路独立按键 (SW1~SW4) 30ms 软件消抖滤波状态机
 *          - 差异化触发机制：UP/DOWN 按下即发+连发；OK/BACK 释放触发+长按拦截
 *          - 多级连发加速算法：基础 1s 步进 -> 2s 快速 10s 步进 -> 5s 极速 60s 步进
 *          - SW3 确认键 2000ms 长按检测 (用于一键即时上报) 与短按去重
 *          - 双键齐按防鬼影互锁抑制 (Anti-Ghosting Interlock)
 *          - UI 页面导航路由 (4 页面环形轮转) 与上报周期编辑逻辑
 ******************************************************************************
 */

#include "ui/key_input.h"
#include "app_config.h"
#include "iot_support/iot_util.h"

/**
 * @brief       采集按键物理原始掩码并运行消抖、连发与长按事件合成算法
 * @param[in,out] input: 按键解析器上下文指针
 * @param[in]   raw: 4 位按键当前物理瞬时掩码 (位 0:SW1, 位 1:SW2, 位 2:SW3, 位 3:SW4)
 * @param[in]   now: 当前系统时钟滴答时间戳 (ms)
 * @retval      uint16_t: 合成出的按键事件位掩码
 * @note        【按键事件检测与多级加速算法架构】：
 *              1. 30ms 软件消抖滤波：
 *                 - 每次物理采样电平 bit 与上次采样 k->raw 不一致时，刷新翻转时间戳 k->changed；
 *                 - 仅当稳定电平保持不变持续 >= 30ms 时，才确认电平状态转变 (k->stable = k->raw)；
 *              2. 差异化按键触发策略：
 *                 - UP (SW1, i=0) / DOWN (SW2, i=1)：
 *                   * 采用“按下即触发 (Press-to-Fire)”，在电平由高变低确认瞬间立即置位单击事件；
 *                   * 启动连发计时器：首次连发延迟 500ms (`k->repeat = now + 500`)；
 *                 - OK (SW3, i=2) / BACK (SW4, i=3)：
 *                   * 采用“释放触发 (Release-to-Fire)”，在按键松开且未曾触发过长按 (`!k->long_sent`) 时，
 *                     才派发单击事件，从而完美避免长按松开瞬间误触发单击；
 *              3. 动态加速连发引擎 (针对 UP/DOWN 调节键)：
 *                 - 处于按下保持态时，若达到连发周期 (通过 iot_due() 安全检测)：
 *                   * 触发连发脉冲，后续重复周期重设为 100ms；
 *                   * 按住时间 >= 5000ms：叠加 KEY_EVENT_UP_TURBO 极速标志 (UI 步进 60s)；
 *                   * 按住时间 >= 2000ms：叠加 KEY_EVENT_UP_FAST 快速标志 (UI 步进 10s)；
 *                   * 否则：保持常规连发 (UI 步进 1s)；
 *              4. SW3 确认键长按判定：
 *                 - 持续按住 >= 2000ms：置位 KEY_EVENT_LONG_OK，并将 k->long_sent 置 1，
 *                   确保松开按键时不会再误触发短按确认；
 *              5. 双键齐按防鬼影互锁 (Anti-Ghosting)：
 *                 - 若检测到 UP 与 DOWN 同时被按下 (`(raw & 3U) == 3U`)，判定为误操作，
 *                   强制剥离所有 UP/DOWN 事件，并将连发计时器重新推迟 500ms。
 */
uint16_t key_input_sample(key_input_t *input, uint8_t raw, uint32_t now)
{
    uint16_t events = 0;
    for (unsigned i = 0; i < 4; i++)
    {
        key_channel_t *k = &input->channels[i];
        uint8_t bit = (raw >> i) & 1U;

        /* 检测物理电平边沿跳变，记录翻转时刻 */
        if (bit != k->raw)
        {
            k->raw = bit;
            k->changed = now;
        }

        /* 30ms 连续稳定后确认状态跃迁 */
        if (k->stable != k->raw && now - k->changed >= 30U)
        {
            k->stable = k->raw;
            if (k->stable)
            {
                /* 按键按下：记录按下起点，设定 500ms 首次连发延迟，清零长按标记 */
                k->pressed = now;
                k->repeat = now + 500;
                k->long_sent = 0;
                /* UP/DOWN 键按下即触发 */
                if (i < 2)
                    events |= (uint16_t)(1U << i);
            }
            else if (i >= 2 && !k->long_sent)
            {
                /* OK/BACK 键释放且未长按时触发短按单击 */
                events |= (uint16_t)(1U << i);
            }
        }

        /* 按键处于稳定按下保持状态 */
        if (k->stable && k->raw)
        {
            /* UP/DOWN 连发与多级加速检测 */
            if (i < 2 && iot_due(now, k->repeat))
            {
                events |= (uint16_t)(1U << i);
                if (now - k->pressed >= 5000U)
                    events |= (uint16_t)(KEY_EVENT_UP_TURBO << i);
                else if (now - k->pressed >= 2000U)
                    events |= (uint16_t)(KEY_EVENT_UP_FAST << i);
                k->repeat = now + 100U;
            }

            /* SW3 OK 键 2000ms 长按检测 */
            if (i == 2 && !k->long_sent && now - k->pressed >= 2000U)
            {
                events |= KEY_EVENT_LONG_OK;
                k->long_sent = 1;
            }
        }
    }

    /* 双键齐按互锁抑制：若 UP 与 DOWN 同时按下，清除事件并推迟连发 */
    if ((raw & 3U) == 3U)
    {
        events &= (uint16_t)~(KEY_EVENT_UP | KEY_EVENT_DOWN | KEY_EVENT_UP_FAST | KEY_EVENT_DOWN_FAST | KEY_EVENT_UP_TURBO | KEY_EVENT_DOWN_TURBO);
        for (unsigned i = 0; i < 2; i++)
        {
            input->channels[i].pressed = now;
            input->channels[i].repeat = now + 500U;
        }
    }

    return events;
}

/**
 * @brief       UI 视图模型事件驱动与状态机推进函数
 * @param[in,out] m: UI 视图模型指针
 * @param[in]   events: key_input_sample() 合成的按键事件掩码
 * @param[in]   interval: 系统当前已生效的上报周期基准值 (秒)
 * @retval      unsigned: UI 状态机输出动作 (UI_ACTION_NONE / SAVE / REPORT)
 * @note        【UI 模式分支处理逻辑】：
 *              1. 编辑模式 (m->editing == 1)：
 *                 - 步长判定：TURBO 对应 60s，FAST 对应 10s，单击对应 1s；
 *                 - UP 键：周期累加，上限钳位至 IOT_REPORT_MAX_S (3600s)；
 *                 - DOWN 键：周期递减，下限钳位至 IOT_REPORT_MIN_S (1s)；
 *                 - BACK 键：退出编辑，丢弃修改并还原为基准 interval；
 *                 - OK 键：返回 UI_ACTION_SAVE，触发后台 Flash 写操作；
 *              2. 浏览模式 (m->editing == 0)：
 *                 - 始终同步当前基准 interval；
 *                 - UP 键：向上环形翻页 (`(page + 3) % 4`)；
 *                 - DOWN 键：向下环形翻页 (`(page + 1) % 4`)；
 *                 - BACK 键：快速跳回第 0 页 (环境监测主页)；
 *                 - OK 键 (Page 1 定位页)：翻转 details 状态，切换主定位/卫星诊断子视图；
 *                 - OK 键 (Page 3 设置页)：激活编辑模式 (m->editing = 1)；
 *                 - LONG_OK (长按 OK 键)：返回 UI_ACTION_REPORT，触发即时云端上报。
 */
unsigned ui_model_handle(ui_model_t *m, uint16_t events, uint32_t interval)
{
    if (m->editing)
    {
        /* 根据连发加速度标志匹配调节步长 (60s / 10s / 1s) */
        unsigned step = (events & (KEY_EVENT_UP_TURBO | KEY_EVENT_DOWN_TURBO)) ? 60U :
                        (events & (KEY_EVENT_UP_FAST | KEY_EVENT_DOWN_FAST)) ? 10U : 1U;

        if ((events & 3U) == KEY_EVENT_UP)
            m->interval = (uint16_t)(m->interval + step > IOT_REPORT_MAX_S ? IOT_REPORT_MAX_S : m->interval + step);

        if ((events & 3U) == KEY_EVENT_DOWN)
            m->interval = (uint16_t)(m->interval < IOT_REPORT_MIN_S + step ? IOT_REPORT_MIN_S : m->interval - step);

        if (events & KEY_EVENT_BACK)
        {
            m->editing = 0;
            m->interval = (uint16_t)interval;
        }
        else if (events & KEY_EVENT_OK)
        {
            return UI_ACTION_SAVE;
        }
    }
    else
    {
        m->interval = (uint16_t)interval;

        /* 环形翻页 */
        if (events & KEY_EVENT_UP)
            m->page = (uint8_t)((m->page + 3U) % 4U);
        if (events & KEY_EVENT_DOWN)
            m->page = (uint8_t)((m->page + 1U) % 4U);

        /* 一键回首页 */
        if (events & KEY_EVENT_BACK)
            m->page = 0;

        /* 定位页切换卫星详情子视图 */
        if ((events & KEY_EVENT_OK) && m->page == 1)
            m->details = (uint8_t)(!m->details);

        /* 设置页进入周期编辑 */
        if ((events & KEY_EVENT_OK) && m->page == 3)
            m->editing = 1;

        /* 长按 OK 触发立即上报 */
        if (events & KEY_EVENT_LONG_OK)
            return UI_ACTION_REPORT;
    }

    return UI_ACTION_NONE;
}

