/**
 ******************************************************************************
 * @file    task_iot.h
 * @brief   IoT 业务层多任务生命周期管理与创建接口头文件
 *          - 温湿度传感器采集任务 (task_sensor_init)
 *          - GNSS/定位定时请求任务 (task_gnss_init)
 *          - 4G 模组与云端交互服务任务 (task_modem_init)
 *          - 4 路物理按键扫描与状态机任务 (task_keys_init)
 *          - TFT 仪表盘局部差分刷新任务 (task_display_init)
 ******************************************************************************
 */

#ifndef TASK_IOT_H
#define TASK_IOT_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       创建温湿度传感器采集任务 (Task: "sensor", Priority: 4, Stack: 768 words)
 * @note        采用静态任务分配 (xTaskCreateStatic)，周期性读取 SHT31 传感器温湿度。
 */
void task_sensor_init(void);

/**
 * @brief       创建 GNSS 定位定时请求任务 (Task: "gnss", Priority: 3, Stack: 384 words)
 * @note        以 1Hz 速率向状态机请求队列投递 IOT_REQ_GNSS 请求。
 */
void task_gnss_init(void);

/**
 * @brief       创建 4G Modem 与 OneNET MQTT 核心服务任务 (Task: "modem", Priority: 6, Stack: 2048 words)
 * @note        驱动 EG800K AT 命令状态机、URC 处理、MQTT 遥测数据上报及设备属性下发同步。
 */
void task_modem_init(void);

/**
 * @brief       创建 4 路按键扫描与 UI 模型驱动任务 (Task: "keys", Priority: 5, Stack: 512 words)
 * @note        以 10ms 严格节拍轮询按键、执行 30ms 滤波与多级连发加速，驱动 UI 页面切换。
 */
void task_keys_init(void);

/**
 * @brief       创建 TFT 仪表盘图形差分渲染任务 (Task: "display", Priority: 2, Stack: 1536 words)
 * @note        以 200ms (5Hz) 周期刷新屏幕，采用微缓存差分重绘技术消除闪烁。
 */
void task_display_init(void);

#ifdef __cplusplus
}
#endif

#endif /* TASK_IOT_H */

