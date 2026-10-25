/**
 * ******************************************************************************
 * @file    modem_service.h
 * @brief   4G 通信与云平台连接后台服务头文件
 *          - 管理 4G 模组 (EG800K) 完整生命周期有限状态机 (FSM)
 *          - 驱动 SIM 卡初始化、4G LTE 驻网与 PDP 场景激活
 *          - 维护 OneNET MQTT 链路长连接、主题订阅与断线指数退避重连
 *          - 调度执行周期性物模型数据打包上报、属性设置应答与手工快速上报
 * ******************************************************************************
 */

#ifndef MODEM_SERVICE_H
#define MODEM_SERVICE_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   初始化 4G 模组与通信服务状态机
 * @note    复位内部所有状态、时间戳及重试计数器，构建 MQTT 主题路径。
 */
void modem_service_init(void);

/**
 * @brief   4G 通信后台任务主轮询处理函数 (非阻塞状态机引擎)
 * @note    应在通信独立任务 (task_modem) 的主循环中被高频调用 (例如每 10ms 调度一次)。
 */
void modem_service_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* MODEM_SERVICE_H */
