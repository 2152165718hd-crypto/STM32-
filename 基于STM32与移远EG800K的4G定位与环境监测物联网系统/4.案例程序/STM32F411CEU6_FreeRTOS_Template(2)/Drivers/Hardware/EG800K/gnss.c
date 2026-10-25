/**
 * ******************************************************************************
 * @file    gnss.c
 * @brief   EG800K 内部集成 GNSS 卫星解算报文解析实现文件
 *          - 实现 +QGPSLOC: 十进制十进制格式 11 个参数的安全拆分与边界校验
 *          - 实现零浮点误差的定点数大地经纬度与高程解析
 *          - 实现高精度地表速度单位换算 (0.01 km/h 转 cm/s，带四舍五入)
 *          - 实现 UTC 日期与时间字符串格式化及合法性检验
 * ******************************************************************************
 */

#include "Hardware/EG800K/gnss.h"
#include "iot_support/iot_util.h"
#include <stdio.h>
#include <string.h>

/**
 * @brief   将两个连续 ASCII 字符安全快速解析为 2 位无符号整数
 */
static unsigned two(const char *s)
{
    return (unsigned)(s[0] - '0') * 10U + (unsigned)(s[1] - '0');
}

/**
 * @brief   解析 EG800K 返回的 +QGPSLOC: 定位数据单行文本
 * @param   line: AT 响应字符串
 * @param[out] fix: 输出解算填充的定位结构体
 * @retval  1: 解析成功且校验通过; 0: 非法或无效
 * @note    【报文格式与字段映射 (+QGPSLOC=2)】：
 *          +QGPSLOC: <UTC>,<lat>,<lon>,<hdop>,<altitude>,<fix>,<cog>,<spkm>,<spkn>,<date>,<nsat>
 *          - field[0]: UTC 时间 (hhmmss.sss)
 *          - field[1]: 纬度 (度, 例如 31.1234567, 放大 10^7 倍存为 int32)
 *          - field[2]: 经度 (度, 例如 121.1234567, 放大 10^7 倍存为 int32)
 *          - field[3]: 水平精度衰减因子 HDOP
 *          - field[4]: 海拔高度 (米, 放大 100 倍存为厘米 cm)
 *          - field[5]: 定位模式 (2: 2D 定位, 3: 3D 定位)
 *          - field[6]: 地面航向角 COG (0.0 ~ 360.0 度，静止或低速时允许为空)
 *          - field[7]: 地面运动速度 (km/h, 放大 100 倍为 centi-km/h)
 *          - field[8]: 地面运动速度 (节 knots)
 *          - field[9]: UTC 日期 (ddmmyy)
 *          - field[10]: 参与解算卫星颗数 nsat (单颗数通常补零，例如 09)
 *          【速度单位精确换算推导】：
 *          1 km/h = 100000 cm / 3600 s = (1000 / 36) cm/s
 *          输入 speed 单位为 0.01 km/h (即 1/100 km/h)
 *          因此: speed_cms = speed * 0.01 * (1000 / 36) = speed * (10 / 36)
 *          加入四舍五入因子 (+18): `(speed * 10 + 18) / 36`，完全避免浮点运算。
 */
int gnss_parse_qgpsloc(const char *line, eg_gnss_fix_t *fix)
{
    const char *field[11], *p;
    size_t sizes[11];
    int32_t lat, lon, alt, speed;
    uint32_t kind, satellites;
    int32_t hdop;
    char utc[21], local[24];

    if (!line || !fix || strncmp(line, "+QGPSLOC:", 9))
        return 0;

    p = line + 9;
    while (*p == ' ')
        p++;

    /* 切分 11 个逗号分隔的字段 */
    for (unsigned i = 0; i < 11; i++)
    {
        field[i] = p;
        while (*p && *p != ',' && *p != '\r')
            p++;
        sizes[i] = (size_t)(p - field[i]);
        if ((!sizes[i] && i != 6) || (i < 10 && *p != ','))
            return 0;
        if (i < 10)
            p++;
    }

    while (*p == '\r' || *p == ' ')
        p++;
    if (*p)
        return 0;

    /* 物理边界范围检查：纬度 [-90°, 90°], 经度 [-180°, 180°], 海拔 [-1000m, 20000m], 速度 [0, 3600km/h] */
    if (!iot_parse_fixed(field[1], sizes[1], 7, &lat) || lat < -900000000 || lat > 900000000 ||
        !iot_parse_fixed(field[2], sizes[2], 7, &lon) || lon < -1800000000 || lon > 1800000000 ||
        !iot_parse_fixed(field[4], sizes[4], 2, &alt) || alt < -100000 || alt > 2000000 ||
        !iot_parse_uint(field[5], sizes[5], &kind) || (kind != 2 && kind != 3) ||
        !iot_parse_fixed(field[7], sizes[7], 2, &speed) || speed < 0 || speed > 360000)
        return 0;

    /* 检查时间与日期字段格式 */
    if (sizes[0] < 6 || sizes[9] != 6 || (sizes[0] > 6 && (field[0][6] != '.' || sizes[0] == 7)))
        return 0;

    for (size_t i = 7; i < sizes[0]; i++)
    {
        if (field[0][i] < '0' || field[0][i] > '9')
            return 0;
    }

    {
        int32_t heading, knots;
        if (!iot_parse_fixed(field[3], sizes[3], 2, &hdop) || hdop < 0 ||
            (sizes[6] && (!iot_parse_fixed(field[6], sizes[6], 2, &heading) || heading < 0 || heading > 36000)) ||
            !iot_parse_fixed(field[8], sizes[8], 2, &knots) || knots < 0 ||
            sizes[10] > 2)
            return 0;
    }

    /* nsat 属于模组十进制字段，允许 NMEA 的补零格式；配置/JSON 整数仍使用严格解析器。 */
    satellites = 0;
    for (size_t i = 0; i < sizes[10]; i++)
    {
        unsigned digit = (unsigned)(field[10][i] - '0');
        if (digit > 9)
            return 0;
        satellites = satellites * 10U + digit;
    }
    if (!satellites)
        return 0;

    for (unsigned i = 0; i < 6; i++)
    {
        if (field[0][i] < '0' || field[0][i] > '9' || field[9][i] < '0' || field[9][i] > '9')
            return 0;
    }

    /* 组装标准 ISO8601 UTC 时间字符串 ("20YY-MM-DDTHH:MM:SSZ") */
    (void)snprintf(utc, sizeof(utc), "20%02u-%02u-%02uT%02u:%02u:%02uZ", two(field[9] + 4),
                   two(field[9] + 2), two(field[9]), two(field[0]), two(field[0] + 2),
                   two(field[0] + 4));

    /* 通过历法转换函数检验日历合法性 (防出现 2月30日 等非法时间) */
    if (!iot_utc_to_beijing(utc, local, sizeof(local)))
        return 0;

    /* 填充输出结构体 */
    fix->latitude_e7 = lat;
    fix->longitude_e7 = lon;
    fix->altitude_cm = alt;
    /* 速度换算为厘米/秒 (cm/s) */
    fix->speed_cms = (int32_t)(((int64_t)speed * 10 + 18) / 36);
    memcpy(fix->utc_time, utc, sizeof(utc));
    fix->gnss_valid = 1;
    fix->satellites = (uint8_t)satellites;
    fix->hdop_centi = (uint16_t)(hdop > 32767 ? 32767 : hdop);
    fix->fix_type = (uint8_t)kind;

    return 1;
}
