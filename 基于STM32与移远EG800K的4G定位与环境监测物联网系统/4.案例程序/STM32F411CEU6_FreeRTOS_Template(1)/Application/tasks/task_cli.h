/**
 ******************************************************************************
 * @file    task_cli.h
 * @brief   CLI 命令行终端交互任务头文件
 *          声明任务创建入口 task_cli_init()
 ******************************************************************************
 */

#ifndef TASK_CLI_H
#define TASK_CLI_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief       初始化并创建 CLI 命令行终端交互任务
 * @retval      无
 * @note        【任务属性与系统依赖】：
 *              - 任务优先级：3 (低于后台 USB 发送任务 4，高于心跳任务 2)；
 *              - 堆栈容量：512 个字 (2048 字节)，满足任务快照与字符串格式化栈深度需求；
 *              - 前置条件：必须在 usb_cdc_init() 成功之后调用；仅在正常启动模式下激活。
 */
void task_cli_init(void);

#ifdef __cplusplus
}
#endif

#endif /* TASK_CLI_H */
