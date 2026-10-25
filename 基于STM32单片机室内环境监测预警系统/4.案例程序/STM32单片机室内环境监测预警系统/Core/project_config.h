#ifndef PROJECT_CONFIG_H
#define PROJECT_CONFIG_H

/* 最终 Release 固件配置；修改后重新构建并烧录。
 * Keil Define 中仅保留 USE_HAL_DRIVER,STM32F103xB。
 */
#define APP_CLOUD_ENABLE     1 /* 1: OneNET 云功能，0: 仅本地监测预警 */
#define MF_CUSTOM_ONLY       1 /* 1: 裁剪未使用的通用菜单/小字体，0: 完整菜单框架 */

#if (APP_CLOUD_ENABLE != 0) && (APP_CLOUD_ENABLE != 1)
#error APP_CLOUD_ENABLE must be 0 or 1
#endif
#if (MF_CUSTOM_ONLY != 0) && (MF_CUSTOM_ONLY != 1)
#error MF_CUSTOM_ONLY must be 0 or 1
#endif

#define PROJECT_NAME "STM32 Indoor Monitor"
#define PROJECT_VERSION "2.2"

#endif
