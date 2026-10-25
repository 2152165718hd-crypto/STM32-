/**
 * ******************************************************************************
 * @file    gnss.h
 * @brief   EG800K 内部集成 GNSS 卫星解算报文解析头文件
 *          - 解析 +QGPSLOC=2 十进制十进制格式卫星定位响应
 *          - 提取经度、纬度、海拔、地面航向与运动速度
 *          - 解析 UTC 时间戳并转换为北京时间进行有效性校验
 * ******************************************************************************
 */

#ifndef EG_GNSS_H
#define EG_GNSS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   EG800K 模组解算的卫星定位原始结果结构体
 */
typedef struct
{
    int32_t latitude_e7;    /*!< 纬度 (单位: 10^(-7) 度, WGS-84, 北纬为正, 南纬为负) */
    int32_t longitude_e7;   /*!< 经度 (单位: 10^(-7) 度, WGS-84, 东经为正, 西经为负) */
    int32_t altitude_cm;    /*!< 海拔高度 (单位: 厘米 cm) */
    int32_t speed_cms;      /*!< 移动地面速度 (单位: 厘米/秒 cm/s) */
    char utc_time[21];      /*!< 卫星授时的标准 UTC 时间字符串 ("YYYY-MM-DDTHH:MM:SSZ") */
    uint16_t hdop_centi;    /*!< 水平精度衰减因子 (HDOP * 100) */
    uint8_t gnss_valid;     /*!< 卫星解算是否有效 (1: 有效, 0: 未锁定) */
    uint8_t satellites;     /*!< 参与解算的卫星数量 */
    uint8_t fix_type;       /*!< 定位模式类型 (2: 2D 定位, 3: 3D 定位) */
} eg_gnss_fix_t;

/**
 * @brief   解析 EG800K 返回的 +QGPSLOC: 定位数据单行文本
 * @param   line: AT 响应字符串 (+QGPSLOC: <UTC>,<lat>,<lon>,<hdop>,<alt>,<fix>,<cog>,<spkm>,<spkn>,<date>,<nsat>)
 * @param[out] fix: 输出解算填充的定位结构体
 * @retval  1: 解析成功且数据全部处于合法有效物理范围内; 0: 解析失败或校验未通过
 * @note    【高精度定点数单位换算与无浮点运算】：
 *          1. 经纬度直接通过定点数字符串解析放大为 10^7 倍有符号整数，完全避开 double 浮点截断；
 *          2. 速度 km/h 转换为 cm/s 的精确整数乘除算法：
 *             speed_cms = (speed_centi_kmh * 10 + 18) / 36
 *             利用 +18 实现最精确的整数四舍五入。
 */
int gnss_parse_qgpsloc(const char *line, eg_gnss_fix_t *fix);

#ifdef __cplusplus
}
#endif

#endif /* EG_GNSS_H */
