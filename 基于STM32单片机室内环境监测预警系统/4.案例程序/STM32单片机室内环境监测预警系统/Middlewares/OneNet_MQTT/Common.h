#ifndef __ONENET_MQTT_COMMON_H
#define __ONENET_MQTT_COMMON_H

/*
 * 文件作用:
 *   为 OneNet_MQTT 中间件保留社区源码中常用的基础类型别名。
 *
 * 移植说明:
 *   新代码优先使用 <stdint.h>/<stddef.h> 的标准类型。这里的别名只用于
 *   MQTT 编解码接口兼容，避免把历史类型定义扩散到业务代码中。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef bool     uint1;
typedef uint8_t  uint8;
typedef int8_t   int8;
typedef uint16_t uint16;
typedef int16_t  int16;
typedef uint32_t uint32;
typedef int32_t  int32;

#endif /* __ONENET_MQTT_COMMON_H */
