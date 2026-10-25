/**
 ******************************************************************************
 * @file    app_main.h
 * @brief   应用层业务总调度中枢头文件
 *          - 声明应用层入口函数 app_main()
 *          - 规范工程分层架构 (Core 硬件底座 -> Application 业务逻辑)
 ******************************************************************************
 */

#ifndef __APP_MAIN_H
#define __APP_MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       应用层业务总入口
 * @note        在 main() 完成芯片底层硬件与时钟初始化后被调用。
 *              负责创建各业务任务、同步对象 (队列/信号量/互斥锁)，并启动 FreeRTOS 调度器。
 */
void app_main(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_MAIN_H */
