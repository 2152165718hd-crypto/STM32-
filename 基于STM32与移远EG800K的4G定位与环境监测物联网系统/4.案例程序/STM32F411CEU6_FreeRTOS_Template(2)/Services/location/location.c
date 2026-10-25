/**
 * ******************************************************************************
 * @file    location.c
 * @brief   多源融合高可靠定位算法引擎实现文件
 *          - 实现快速等距投影大地线距离近似计算 (Equirectangular Approximation)
 *          - 实现基于品质代价打分的多源仲裁与自适应加权融合 (GNSS + WiFi + Cell)
 *          - 实现运动学门限粗差剔除 (Gating Filter) 与速度自适应低通平滑 (Alpha-Smoothing)
 *          - 实现 NMEA 0183 报文校验与 GGA/GSA/GSV 解析提取
 *          - 实现 EG800K 蜂窝基站与 Wi-Fi AP 探针报文安全解析
 *          - 实现 OneNET Studio LBS 响应报文 JSON 解析与时间跨日归一化
 * ******************************************************************************
 */

#include "location/location.h"
#include "iot_support/iot_util.h"
#include "onenet/onenet.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define JSMN_STATIC
#define JSMN_STRICT
#define JSMN_PARENT_LINKS
#include "jsmn.h"

/**
 * @brief   计算两点经纬度之间的地表球面投影近似物理距离 (米)
 * @param   a: 位置点 A
 * @param   b: 位置点 B
 * @retval  两点直线投影物理距离 (单位: 米 m)
 * @note    【等距圆柱投影算法 (Equirectangular Approximation)】：
 *          1. 经纬度原始存储单位为 10^(-7) 度 (e7)，1 度纬度物理跨度约等于 111.32 km (即 111320 米)。
 *             因此，放大比例为 10^(-7) * 111320 = 0.011132 米 / e7。
 *          2. 纬度差产生的南北距离：dy = (lat_a - lat_b) * 0.011132
 *          3. 经度差产生的东西距离随纬度余弦收缩：
 *             经度平均纬度弧度 = ((lat_a + lat_b) / 2) * 10^(-7) * (PI / 180)
 *                             = (lat_a + lat_b) * 0.000000000872664626
 *             dx = (lon_a - lon_b) * 0.011132 * cos(平均纬度弧度)
 *          4. 最终距离通过欧几里得范数求解：dist = sqrt(dx^2 + dy^2)。
 *             在城市或百公里局部尺度内，相较于复杂的 Haversine 算法，其计算速度提升 5~10 倍且误差 < 0.1%。
 */
static double distance(const location_fix_t *a, const location_fix_t *b)
{
    double dy = ((double)a->latitude_e7 - b->latitude_e7) * .011132;
    double dx = ((double)a->longitude_e7 - b->longitude_e7) * .011132 *
                cos(((double)a->latitude_e7 + b->latitude_e7) * .000000000872664626);
    return sqrt(dx * dx + dy * dy);
}

/**
 * @brief   获取定位对象的等效不确定度误差半径 (米)
 * @param   f: 定位对象指针
 * @retval  等效精度半径 (米)
 * @note    若已有明确精度，直接使用；否则根据定位源物理特性赋予保守先验误差：
 *          - Wi-Fi AP 探针定位：先验标称半径 200 米；
 *          - 4G LTE 蜂窝基站定位：先验标称半径 1000 米。
 */
static double radius(const location_fix_t *f)
{
    return f->accuracy_m > 0 ? f->accuracy_m : f->source == LOC_WIFI ? 200.0 : 1000.0;
}

/**
 * @brief   判断定位数据是否仍然处于生存期内 (Fresh / 未老化)
 * @param   f: 定位对象指针
 * @param   now: 当前系统时钟 Tick (ms)
 * @retval  1: 新鲜且有效; 0: 数据无效或已超出 TTL
 */
static int fresh(const location_fix_t *f, uint32_t now)
{
    return f->valid && now - f->tick <= f->ttl_ms;
}

/**
 * @brief   初始化多源定位服务上下文
 * @param   s: 定位服务结构体指针
 * @param   now: 当前系统 Tick (ms)
 */
void location_init(location_service_t *s, uint32_t now)
{
    memset(s, 0, sizeof(*s));
    s->started = s->last_good = now;
    s->result.accuracy_m = -1;
    s->status.used = s->status.visible = s->status.hdop_centi = s->status.cn0 = -1;
    location_diagnostics_reset(&s->status);
}

/**
 * @brief   注入 GNSS 卫星定位原始解算数据并评估数据品质
 * @param   s: 定位服务指针
 * @param   f: 模组解算的卫星定位结构体
 * @param   now: 当前系统时钟 Tick (ms)
 * @note    【卫星数据品质评估过滤思路】：
 *          1. 门限过滤：卫星参与解算数 >= 4 颗，且 HDOP 必须在有效范围 [0.01, 8.00] 之间，否则判定为不可信。
 *          2. 缓存重复抑制 (Anti-Repeat Filter)：EG800K 模组在信号丢失时可能在串口重复上报最近一次旧缓存。
 *             通过比对 UTC 秒级 Epoch，若时间戳未递增，绝不刷新定位生存期，防止误将静态旧数据当成实时数据。
 *          3. 精度自适应换算：水平精度估计半径 accuracy = HDOP * 8 / 100 (米)，并设置物理极限下限 10 米。
 *          4. 滞后回切计数 (Handover Count)：连续收到 HDOP <= 3.00 的高品质解算时 good_count 递增，
 *             作为从基站/Wi-Fi网络定位切换回 GNSS 的防抖确认条件。
 */
void location_gnss(location_service_t *s, const eg_gnss_fix_t *f, uint32_t now)
{
    location_fix_t *g = &s->candidates[LOC_GNSS];
    uint32_t epoch = location_utc_epoch(f->utc_time);

    s->status.used = f->satellites;
    s->status.hdop_centi = (int16_t)f->hdop_centi;
    s->gnss_hdop = f->hdop_centi;
    s->status.phase = f->gnss_valid ? 2 : 1;

    /* 门限检查：有效性、星数 >= 4、HDOP 必须在 0.01~8.00 之间 */
    if (!f->gnss_valid || f->satellites < 4 || f->hdop_centi < 1 || f->hdop_centi > 800)
    {
        g->valid = 0;
        s->good_count = 0;
        return;
    }

    /* 防重复缓存机制：模组未更新 UTC 时不更新定位时间戳 */
    if (!epoch || epoch <= s->last_gnss_epoch)
        return;
    s->last_gnss_epoch = epoch;

    /* 录入 GNSS 候选数据 */
    g->latitude_e7 = f->latitude_e7;
    g->longitude_e7 = f->longitude_e7;
    g->accuracy_m = f->hdop_centi * 8 / 100;
    if (g->accuracy_m < 10)
        g->accuracy_m = 10;
    g->accuracy_estimated = 1;
    g->source = LOC_GNSS;
    g->valid = 1;
    g->tick = now;
    g->ttl_ms = 5000;   /* 卫星定位生存期为 5 秒 */
    memcpy(g->sampled_at, f->utc_time, 21);
    s->speed_cms = f->speed_cms;

    /* 高品质解算 (HDOP <= 3.00) 连续性判断 */
    if (f->hdop_centi <= 300)
    {
        if (s->good_count < 3)
            s->good_count++;
        s->last_good = now;
    }
    else
    {
        s->good_count = 0;
    }
}

/**
 * @brief   注入网络侧 (Wi-Fi 探针或蜂窝基站) LBS 解算定位数据
 * @param   s: 定位服务指针
 * @param   src: 定位来源 (LOC_WIFI 或 LOC_CELL)
 * @param   lat: 纬度 (10^(-7) 度)
 * @param   lon: 经度 (10^(-7) 度)
 * @param   accuracy: 精度 (米)
 * @param   utc: 采样 UTC 时间
 * @param   tick: 采样时刻 Tick
 * @retval  1: 注入成功; 0: 参数超出地球地理边界非法
 */
int location_network_fix(location_service_t *s, unsigned src, int32_t lat, int32_t lon,
                         int32_t accuracy, const char *utc, uint32_t tick)
{
    location_fix_t *f;

    /* 全球地理经纬度范围检查：纬度 [-90°, +90°], 经度 [-180°, +180°] */
    if ((src != LOC_WIFI && src != LOC_CELL) || lat < -900000000 || lat > 900000000 ||
        lon < -1800000000 || lon > 1800000000 || accuracy < -1 || accuracy > 1000000)
        return 0;

    f = &s->candidates[src];
    memset(f, 0, sizeof(*f));
    f->source = (uint8_t)src;
    f->valid = 1;
    f->latitude_e7 = lat;
    f->longitude_e7 = lon;
    f->accuracy_m = accuracy > 0 ? accuracy : -1;
    f->tick = tick;
    /* 生存期：Wi-Fi 为 120 秒，蜂窝基站为 90 秒 */
    f->ttl_ms = src == LOC_WIFI ? 120000U : 90000U;
    memcpy(f->sampled_at, utc, 21);

    return 1;
}

/**
 * @brief   多源定位主仲裁、品质优选、融合与运动平滑滤波算法
 * @param   s: 定位服务指针
 * @param   now: 当前系统时钟 Tick (ms)
 * @retval  1: 定位状态发生重大跳变 (首次有效、失效、或数据源切换); 0: 状态平稳
 * @note    【算法全流程及核心公式】：
 *          ---------------------------------------------------------------------
 *          阶段 1: 优先直选强 GNSS 信号 (Primary GNSS Fast Path)
 *          当卫星定位新鲜，且 HDOP <= 3.00，满足连续 3 次良好确认 (good_count >= 3)
 *          或此前本来就在使用 GNSS 时，直接选定 GNSS，保证开阔环境下零延迟响应。
 *          ---------------------------------------------------------------------
 *          阶段 2: 多源品质代价函数最小化仲裁 (Quality Score Cost Minimization)
 *          若未满足直选条件，遍历所有新鲜候选源 (GNSS、WiFi、Cell)，计算品质不确定度代价 Q：
 *              Q = r^2 + (dt * v)^2
 *          其中 r 为定位先验精度半径 (米)，dt 为数据产生至今的时间衰减 (秒)，v 为地面移动速度 (米/秒)。
 *          - (dt * v) 代表由于载体运动导致的“位置漂移发散量”；
 *          - 代价函数 Q 取最小值者胜出作为最优候选源 candidate。
 *          - 【粗差互检剔除】：若弱卫星解算与基站位置相距超过 4*(r_gnss + r_cell)，判定卫星发生多径严重粗差，主动剔除。
 *          ---------------------------------------------------------------------
 *          阶段 3: 弱卫星与新鲜 Wi-Fi 自适应加权融合 (Weighted Sensor Fusion)
 *          当 GNSS 处于弱信号 (HDOP > 3.00) 但与基站大体一致，且同时具有 10 秒内的新鲜 Wi-Fi 探针数据，
 *          且两者相距不超过 2*sqrt(r_g^2 + r_w^2) 时，启动融合算法：
 *              weight = r_g^2 / (r_g^2 + r_w^2)，上限限幅为 0.2 (20% 牵引力)
 *              pos_fused = pos_gnss + (pos_wifi - pos_gnss) * weight
 *          输出标记为 LOC_FUSED，利用室内周边密集 Wi-Fi 热点将漂移的卫星轨迹拉回真实建筑周边。
 *          ---------------------------------------------------------------------
 *          阶段 4: 运动学粗差门限与跳变判定 (Kinematic Outlier Gate & Jump Filter)
 *          若同源连续更新，计算两帧之间允许的最大物理位移门限 Gate：
 *              Gate = 80 * dt + 3 * sqrt(r_prev^2 + r_cand^2) (80 m/s 约为 288 km/h 陆地速度极限)
 *          若实际位移超出门限，判定为坐标跳点 (Jump)，暂存至 s->jump 并挂起观察；
 *          若下一帧仍在跳点附近，才确认为真实大尺度机动，解除挂起。
 *          ---------------------------------------------------------------------
 *          阶段 5: 自适应一阶低通滤波 (Speed-Adaptive Alpha Smoothing)
 *          通过门限检验后，执行坐标指数平滑：
 *              alpha = 85% (若运动速度 >= 50 cm/s，高速下减少轨迹滞后)
 *              alpha = 35% (若处于静止或微动状态，深度滤波彻底消除静态经纬度漂移)
 *              pos_out = pos_prev + (pos_new - pos_prev) * (alpha / 100)
 */
int location_update(location_service_t *s, uint32_t now)
{
    location_fix_t candidate = {0}, *g = &s->candidates[LOC_GNSS], *w = &s->candidates[LOC_WIFI];
    location_fix_t previous = s->result;
    double score = 1e30;

    s->status.search_s = (now - s->last_good) / 1000;
    if (!fresh(g, now) && s->status.phase == 2)
        s->status.phase = 1;

    /* 阶段 1: 高品质 GNSS 直选路径 (HDOP <= 3.00 且通过 3 次防抖) */
    if (fresh(g, now) && s->gnss_hdop <= 300 &&
        (s->good_count >= 3 || previous.source == LOC_NONE || !previous.valid || previous.source == LOC_GNSS))
    {
        candidate = *g;
    }
    else
    {
        /* 阶段 2: 综合代价评分仲裁 (GNSS / Wi-Fi / Cell) */
        for (unsigned i = LOC_GNSS; i <= LOC_CELL; i++)
        {
            location_fix_t *f = &s->candidates[i];
            double age, r, v, q;
            if (!fresh(f, now))
                continue;

            /* 卫星恢复中：在网络定位依然新鲜时，卫星必须累积满 3 次良好样本才切回，防止频繁颠簸 */
            if (i == LOC_GNSS && s->gnss_hdop <= 300 && s->good_count < 3 &&
                previous.source != LOC_GNSS && fresh(&previous, now))
                continue;

            /* 粗差抑制：若弱卫星信号与基站位置发生严重物理冲突，判定卫星失真并放弃 */
            if (i == LOC_GNSS && s->gnss_hdop > 300 && fresh(&s->candidates[LOC_CELL], now) &&
                distance(f, &s->candidates[LOC_CELL]) > 4 * (radius(f) + radius(&s->candidates[LOC_CELL])))
                continue;

            age = (now - f->tick) / 1000.0;
            r = radius(f);
            v = fresh(g, now) ? s->speed_cms / 100.0 : 5.0;
            if (v < .5)
                v = .5;
            if (v > 80)
                v = 80;

            /* 代价评估方程：误差半径平方 + 随时间扩散的运动不确定度平方 */
            q = r * r + age * age * v * v;
            if (q < score)
            {
                score = q;
                candidate = *f;
            }
        }

        /* 阶段 3: 弱卫星信号与新鲜 Wi-Fi 探针位置的方差倒数加权融合 */
        if (candidate.source != LOC_CELL && fresh(g, now) && s->gnss_hdop > 300 &&
            (!fresh(&s->candidates[LOC_CELL], now) ||
             distance(g, &s->candidates[LOC_CELL]) <= 4 * (radius(g) + radius(&s->candidates[LOC_CELL]))) &&
            fresh(w, now) && now - w->tick <= 10000U &&
            distance(g, w) <= 2 * sqrt(radius(g) * radius(g) + radius(w) * radius(w)))
        {
            double weight = radius(g) * radius(g) /
                            (radius(g) * radius(g) + radius(w) * radius(w));
            if (weight > .2)
                weight = .2;    /* 限制 Wi-Fi 最大权重不超过 20% */

            candidate = *g;
            candidate.latitude_e7 = (int32_t)(g->latitude_e7 + ((double)w->latitude_e7 - g->latitude_e7) * weight);
            candidate.longitude_e7 = (int32_t)(g->longitude_e7 + ((double)w->longitude_e7 - g->longitude_e7) * weight);
            candidate.source = LOC_FUSED;
            candidate.accuracy_estimated = 1;
        }
    }

    if (!candidate.valid)
    {
        s->result.valid = 0;
        s->good_count = fresh(g, now) ? s->good_count : 0;
    }
    else if (candidate.tick != previous.tick || candidate.source != previous.source || !previous.valid)
    {
        /* 阶段 4: 同源更新粗差门限滤波 (Outlier Kinematic Gate) */
        if (previous.valid && previous.source == candidate.source)
        {
            double dt = (candidate.tick - previous.tick) / 1000.0;
            double gate = 80 * dt + 3 * sqrt(radius(&previous) * radius(&previous) + radius(&candidate) * radius(&candidate));

            if (distance(&previous, &candidate) > gate)
            {
                /* 突发大跳点处理：首次跳点挂起观察，不直接采纳 */
                if (s->jump_pending && s->jump.tick == candidate.tick)
                {
                    candidate.valid = 0;
                }
                else if (!s->jump_pending || distance(&s->jump, &candidate) > 3 * radius(&candidate))
                {
                    s->jump = candidate;
                    s->jump_pending = 1;
                    candidate.valid = 0;
                }
                else
                {
                    s->jump_pending = 0;
                }
            }
            else
            {
                /* 阶段 5: 自适应 Alpha 一阶平滑低通滤波 */
                unsigned alpha = fresh(g, now) && s->speed_cms >= 50 ? 85 : 35;
                s->jump_pending = 0;
                candidate.latitude_e7 = (int32_t)(previous.latitude_e7 +
                    ((int64_t)candidate.latitude_e7 - previous.latitude_e7) * alpha / 100);
                candidate.longitude_e7 = (int32_t)(previous.longitude_e7 +
                    ((int64_t)candidate.longitude_e7 - previous.longitude_e7) * alpha / 100);
            }
        }
        else
        {
            s->jump_pending = 0;
        }

        if (candidate.valid)
        {
            candidate.sequence = previous.sequence + 1;
            s->result = candidate;
        }
    }

    if (s->result.source)
    {
        s->result.age_s = (now - s->result.tick) / 1000;
        if (!fresh(&s->result, now))
            s->result.valid = 0;
    }

    return previous.valid != s->result.valid || previous.source != s->result.source;
}

/**
 * @brief   按逗号分割单行逗号分隔字符串 (CSV 字段切分)
 * @param   p: 待修改的原文字符串 (会在逗号处写入 '\0')
 * @param[out] fields: 指针数组，用于存储各字段的首地址
 * @param   max: 最大切分字段数
 * @retval  实际切分出的字段个数
 */
static unsigned split(char *p, char **fields, unsigned max)
{
    unsigned n = 0;
    fields[n++] = p;
    while (*p && n < max)
    {
        if (*p == ',')
        {
            *p = 0;
            fields[n++] = p + 1;
        }
        p++;
    }
    return n;
}

/**
 * @brief   安全解析范围内的有符号 10 进制整数字符串
 * @param   s: 输入字符串
 * @param   lo: 允许的数值下限
 * @param   hi: 允许的数值上限
 * @param[out] out: 解析成功输出的整数
 * @retval  1: 解析成功; 0: 非法或超出界限
 */
static int integer(const char *s, int lo, int hi, int *out)
{
    char *end;
    long v;
    if (!*s)
        return 0;
    v = strtol(s, &end, 10);
    if (*end || v < lo || v > hi)
        return 0;
    *out = (int)v;
    return 1;
}

/**
 * @brief   解析单行 NMEA 0183 卫星报文 ($xxGGA, $xxGSA, $xxGSV)
 * @param[out] s: 定位状态输出指针
 * @param   line: 待解析的 ASCII 报文字符串
 * @retval  1: 校验和匹配且成功提取参数; 0: 校验和失败或非目标语句
 * @note    【NMEA 校验与解析流程】：
 *          1. 定位起始符 '$' 与校验分隔符 '*'；
 *          2. 计算 '$' 与 '*' 之间所有 ASCII 字符的异或和 (XOR Checksum)；
 *          3. 与 '*' 之后的 2 位十六进制期望值比对；
 *          4. 根据报文头辨识星座类别：GP (GPS), BD/GB (北斗)；
 *          5. 针对 GGA 报文提取解算星数与 HDOP；针对 GSA 提取 HDOP；
 *          6. 针对 GSV 报文提取各星座可见卫星总数与最大载噪比 (CN0)。
 */
int location_nmea(location_status_t *s, const char *line)
{
    const char *p = strchr(line, '$'), *star;
    char text[128], *f[24];
    unsigned n, crc = 0, expected;
    int value;

    if (!p)
        return 0;
    star = strchr(p, '*');
    if (!star || star - p >= (int)sizeof(text) || star - p < 6 || strlen(star + 1) != 2)
        return 0;

    /* 逐字符计算 NMEA 标准异或校验和 */
    for (const char *q = p + 1; q < star; q++)
        crc ^= (unsigned char)*q;

    if (sscanf(star + 1, "%2x", &expected) != 1 || crc != expected)
        return 0;

    memcpy(text, p + 1, (size_t)(star - p - 1));
    text[star - p - 1] = 0;

    n = split(text, f, 24);
    if (strlen(f[0]) != 5)
        return 0;
    if (strcmp(f[0] + 2, "GGA") && strcmp(f[0] + 2, "GSA") && strcmp(f[0] + 2, "GSV"))
        return 0;

    /* 星座来源标记：GP 为 GPS, BD/GB 为北斗 */
    if (!strncmp(f[0], "GP", 2))
        s->constellations |= 1;
    if (!strncmp(f[0], "BD", 2) || !strncmp(f[0], "GB", 2))
        s->constellations |= 2;

    s->nmea = LOC_OK;

    if (!strcmp(f[0] + 2, "GGA") && n >= 9)
    {
        /* GGA 语句: f[7] 为解算星数, f[8] 为 HDOP */
        if (integer(f[7], 0, 99, &value))
            s->used = (int16_t)value;
        {
            int32_t d;
            if (iot_parse_fixed(f[8], strlen(f[8]), 2, &d) && d >= 0 && d <= 32767)
                s->hdop_centi = (int16_t)d;
        }
    }
    else if (!strcmp(f[0] + 2, "GSA") && n >= 18)
    {
        /* GSA 语句: f[16] 为 HDOP */
        int32_t d;
        if (iot_parse_fixed(f[16], strlen(f[16]), 2, &d) && d >= 0 && d <= 32767)
            s->hdop_centi = (int16_t)d;
    }
    else if (!strcmp(f[0] + 2, "GSV") && n >= 4)
    {
        /* GSV 语句: 可见星数及各星信噪比载噪比 */
        unsigned group = !strncmp(f[0], "GP", 2) ? 0 :
                         (!strncmp(f[0], "GB", 2) || !strncmp(f[0], "BD", 2)) ? 1 : 2;

        if (integer(f[3], 0, 99, &value))
        {
            s->gsv_visible[group] = (int16_t)value;
            s->gsv_seen |= (uint8_t)(1U << group);
        }
        if (!strcmp(f[2], "1"))
            s->gsv_cn0[group] = -1;

        /* 每颗卫星占用 4 个字段: [PRN, 仰角, 方位角, 载噪比CN0] */
        for (unsigned i = 7; i < n; i += 4)
        {
            if (integer(f[i], 0, 99, &value) && value > s->gsv_cn0[group])
                s->gsv_cn0[group] = (int16_t)value;
        }

        s->visible = -1;
        s->cn0 = -1;
        for (unsigned i = 0; i < 3; i++)
        {
            if (s->gsv_seen & (1U << i))
            {
                if (s->visible < 0)
                    s->visible = 0;
                if (i < 2 || !(s->gsv_seen & 3U))
                    s->visible += s->gsv_visible[i];
                if (s->gsv_cn0[i] > s->cn0)
                    s->cn0 = s->gsv_cn0[i];
            }
        }
    }
    else
    {
        return 0;
    }

    return 1;
}

/**
 * @brief   重置卫星诊断状态 (清空可见星与载噪比统计)
 * @param   s: 定位状态指针
 */
void location_diagnostics_reset(location_status_t *s)
{
    s->visible = s->cn0 = -1;
    s->gsv_seen = 0;
    for (unsigned i = 0; i < 3; i++)
        s->gsv_visible[i] = s->gsv_cn0[i] = -1;
}

/**
 * @brief   解析 EG800K +QENG 蜂窝网络服务小区参数
 * @param   line: AT 响应行字符串
 * @param[out] c: 输出解析得到的小区信息
 * @retval  1: 解析成功; 0: 格式不匹配或未附着小区
 */
int location_cell_parse(const char *line, location_cell_t *c)
{
    unsigned mcc, mnc, cid, tac;
    int pci, earfcn, band, ul, dl, rsrp, rsrq, rssi;
    char state[16], duplex[8];

    if (sscanf(line, "+QENG: \"servingcell\",\"%15[^\"]\",\"LTE\",\"%7[^\"]\",%u,%u,%x,%d,%d,%d,%d,%d,%x,%d,%d,%d",
               state, duplex, &mcc, &mnc, &cid, &pci, &earfcn, &band, &ul, &dl, &tac, &rsrp, &rsrq, &rssi) != 14 ||
        mcc < 100 || mcc > 999 || mnc > 999 || !cid || cid > 0xFFFFFFFU || tac > 65535 ||
        !strcmp(state, "SEARCH") || !strcmp(state, "LIMSRV") || rssi < -140 || rssi > 0)
        return 0;

    c->mcc = mcc;
    c->mnc = mnc;
    c->cid = cid;
    c->tac = tac;
    c->rssi = (int16_t)rssi;
    c->valid = 1;
    return 1;
}

/**
 * @brief   解析 EG800K +QWIFISCAN 扫描到的单个 Wi-Fi 访问点信息
 * @param   line: AT 响应行
 * @param[out] ap: 输出解析得到的 MAC 与 RSSI
 * @retval  1: 成功提取单播有效热点; 0: 组播、全零虚假 MAC 或语法错误
 */
int location_wifi_parse(const char *line, location_ap_t *ap)
{
    const char *p = strchr(line, '"');
    unsigned b[6];
    int rssi;
    char mac[18];
    const char *a = strstr(line, "+QWIFISCAN:");

    if (!a || !p || p - a < 3 || sscanf(p + 1, "%17[^\"]", mac) != 1 ||
        strlen(mac) != 17 || sscanf(mac, "%2x:%2x:%2x:%2x:%2x:%2x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6 ||
        (b[0] & 1) || !(b[0] | b[1] | b[2] | b[3] | b[4] | b[5]))
        return 0;

    /* 提取 MAC 之前紧邻的最后一个数值字段作为 RSSI */
    {
        const char *end = p - 1, *start = end;
        char scalar[12];
        size_t len;
        if (*end != ',')
            return 0;
        while (start > a && start[-1] != ',')
            start--;
        len = (size_t)(end - start);
        if (!len || len >= sizeof(scalar))
            return 0;
        memcpy(scalar, start, len);
        scalar[len] = 0;
        if (!integer(scalar, -127, -1, &rssi))
            return 0;
    }

    for (unsigned i = 0; i < 6; i++)
        if (b[i] > 255)
            return 0;

    snprintf(ap->mac, sizeof(ap->mac), "%02X:%02X:%02X:%02X:%02X:%02X", b[0], b[1], b[2], b[3], b[4], b[5]);
    ap->rssi = (int16_t)rssi;
    return 1;
}

/**
 * @brief   将 UTC ISO8601 标准时间字符串转换为自 1970 年公历纪元开始的累计秒数 (Unix Epoch)
 * @param   utc: ISO8601 UTC 时间字符串 ("YYYY-MM-DDTHH:MM:SSZ")
 * @retval  32 位 Unix 时间戳 (秒); 格式非法或年份不在 [2000, 2099] 返回 0
 */
uint32_t location_utc_epoch(const char *utc)
{
    unsigned y, m, d, h, min, sec;
    char local[24];
    uint32_t days = 0;
    static const unsigned lengths[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if (!iot_utc_to_beijing(utc, local, sizeof(local)) ||
        sscanf(utc, "%u-%u-%uT%u:%u:%uZ", &y, &m, &d, &h, &min, &sec) != 6 || y < 2000 || y > 2099)
        return 0;

    /* 累加 1970 年至目标年份之前整年的天数 (含闰年 366 天计算) */
    for (unsigned n = 1970; n < y; n++)
        days += n % 4 == 0 ? 366 : 365;

    /* 累加当年目标月份之前各月份天数 (2月考虑闰年加 1 天) */
    for (unsigned n = 1; n < m; n++)
        days += lengths[n - 1] + (n == 2 && y % 4 == 0);

    return ((days + d - 1) * 24 + h) * 3600 + min * 60 + sec;
}

/**
 * @brief   比对 jsmn 解析出的 Token 键名是否与目标字符串匹配
 */
static int eq(const char *s, const jsmntok_t *t, const char *key)
{
    return t->type == JSMN_STRING && t->end - t->start == (int)strlen(key) && !memcmp(s + t->start, key, strlen(key));
}

/**
 * @brief   解析 OneNET Studio LBS 云平台返回的 JSON 定位响应
 * @param   json: 云端 HTTP 返回的 JSON 报文
 * @param   source: 查询请求源类型 (LOC_WIFI 或 LOC_CELL)
 * @param   minimum: 本次请求发起的最小时间戳 (防平台重放历史旧定位)
 * @param   now: 当前系统已知的时间戳
 * @param[out] lat: 输出经度 (10^(-7) 度)
 * @param[out] lon: 输出纬度 (10^(-7) 度)
 * @param[out] accuracy: 输出定位精度 (米)
 * @param[out] utc: 输出转换后的标准 UTC 时间字符串
 * @param[out] epoch: 输出采样时间戳 (秒)
 * @retval  1: 解析成功且定位新鲜有效; 0: code 非 0、时序异常或坐标超出范围
 * @note    【OneNET LBS 报文结构与时间归一化逻辑】：
 *          1. 报文示例: {"code":0,"data":{"at":"2026-10-06 13:00:00.123","lat":30.1234567,"lon":120.1234567,"accuracy":55.0}}
 *          2. OneNET 平台返回的 "at" 字段不带时区后缀，实际为北京时间 (UTC+8)；
 *             为与整机系统内部统一，算法将其解析后减去 28800 秒 (8小时)，归一化为 UTC Unix Epoch。
 *          3. 支持生产环境返回的带小数秒 (.xxx) 的时间格式。
 *          4. 时序新鲜度防御：定位时间戳必须满足 stamp >= minimum - 2s，且与当前系统时间差值在 30 秒以内，
 *             防止云端将几天前的基站缓存或错误定位重放给终端。
 */
int location_lbs_parse(const char *json, unsigned source, uint32_t minimum, uint32_t now,
                       int32_t *lat, int32_t *lon, int32_t *accuracy, char utc[21], uint32_t *epoch)
{
    jsmn_parser parser;
    jsmntok_t t[64];
    int n, data = -1, code = -1, at = -1, la = -1, lo = -1, ac = -1;
    char time[32];
    unsigned y, m, d, h, mi, se;
    uint32_t stamp, v;

    if ((source != LOC_WIFI && source != LOC_CELL) || !onenet_json_valid(json, strlen(json)))
        return 0;

    jsmn_init(&parser);
    n = jsmn_parse(&parser, json, strlen(json), t, 64);
    if (n < 1 || t[0].type != JSMN_OBJECT || t[0].end != (int)strlen(json))
        return 0;

    /* 检索根对象一级键名 "code" 与 "data" */
    for (int i = 1; i + 1 < n; i++)
    {
        if (t[i].parent == 0)
        {
            if (eq(json, &t[i], "code"))
            {
                if (code >= 0) return 0;
                code = i + 1;
            }
            if (eq(json, &t[i], "data"))
            {
                if (data >= 0) return 0;
                data = i + 1;
            }
        }
    }

    if (code < 0 || data < 0 || t[data].type != JSMN_OBJECT ||
        !iot_parse_uint(json + t[code].start, (size_t)(t[code].end - t[code].start), &v) || v != 0)
        return 0;

    /* 检索 "data" 子对象中的属性: "at", "lat", "lon", "accuracy" */
    for (int i = data + 1; i + 1 < n; i++)
    {
        if (t[i].parent == data)
        {
            if (eq(json, &t[i], "at"))
            {
                if (at >= 0) return 0;
                at = i + 1;
            }
            if (eq(json, &t[i], "lat"))
            {
                if (la >= 0) return 0;
                la = i + 1;
            }
            if (eq(json, &t[i], "lon"))
            {
                if (lo >= 0) return 0;
                lo = i + 1;
            }
            if (eq(json, &t[i], "accuracy"))
            {
                if (ac >= 0) return 0;
                ac = i + 1;
            }
        }
    }

    /* 经纬度定点数解析 (按 7 位小数解析至 10^(-7) 度) */
    if (at < 0 || la < 0 || lo < 0 || t[at].type != JSMN_STRING || t[at].end - t[at].start < 19 || t[at].end - t[at].start > 26 ||
        t[la].type != JSMN_PRIMITIVE || t[lo].type != JSMN_PRIMITIVE ||
        !iot_parse_fixed(json + t[la].start, (size_t)(t[la].end - t[la].start), 7, lat) ||
        !iot_parse_fixed(json + t[lo].start, (size_t)(t[lo].end - t[lo].start), 7, lon) ||
        *lat < -900000000 || *lat > 900000000 || *lon < -1800000000 || *lon > 1800000000)
        return 0;

    memcpy(time, json + t[at].start, (size_t)(t[at].end - t[at].start));
    time[t[at].end - t[at].start] = 0;

    /* 过滤生产环境中附带的毫秒小数，如 .968 */
    if (strlen(time) > 19)
    {
        if (time[19] != '.' || !time[20])
            return 0;
        for (unsigned i = 20; time[i]; i++)
            if (time[i] < '0' || time[i] > '9')
                return 0;
    }

    if (sscanf(time, "%u-%u-%u %u:%u:%u", &y, &m, &d, &h, &mi, &se) != 6)
        return 0;

    /* 平台原始时间为北京时间，转换为 UTC ISO8601 格式 */
    snprintf(utc, 21, "%04u-%02u-%02uT%02u:%02u:%02uZ", y, m, d, h, mi, se);
    stamp = location_utc_epoch(utc);
    if (stamp < 28800)
        return 0;
    stamp -= 28800; /* 减去 8 小时对应 UTC */

    *epoch = stamp;

    /* 时间窗口新鲜度校验：必须在允许的时间边界内 */
    if (!minimum || !now || (stamp < minimum && minimum - stamp > 2) ||
        stamp > now + 5 || (now >= stamp && now - stamp > 30))
        return 0;

    /* 针对北京时间跨越 UTC 午夜边界的日期逆推重新归一化 */
    {
        uint32_t day = stamp / 86400, rest = stamp % 86400;
        y = 1970;
        while (day >= (y % 4 == 0 ? 366U : 365U))
        {
            day -= y % 4 == 0 ? 366U : 365U;
            y++;
        }
        m = 1;
        for (;;)
        {
            static const unsigned ml[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
            unsigned count = ml[m - 1] + (m == 2 && y % 4 == 0);
            if (day < count)
                break;
            day -= count;
            m++;
        }
        snprintf(utc, 21, "%04u-%02u-%02uT%02u:%02u:%02uZ", y, m, day + 1, rest / 3600, (rest / 60) % 60, rest % 60);
    }

    /* 提取精度值 (以米为单位，若原值含小数则向上取整) */
    *accuracy = -1;
    if (ac >= 0 && t[ac].type == JSMN_PRIMITIVE)
    {
        int32_t milli;
        if (iot_parse_fixed(json + t[ac].start, (size_t)(t[ac].end - t[ac].start), 3, &milli) && milli > 0 && milli <= 1000000000)
            *accuracy = (milli + 999) / 1000;
    }

    *epoch = stamp;
    return 1;
}
