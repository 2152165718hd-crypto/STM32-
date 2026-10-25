/**
 * ******************************************************************************
 * @file    location.h
 * @brief   多源融合高可靠定位算法引擎头文件
 *          - GNSS 卫星定位 (GPS / BeiDou 双模)
 *          - Wi-Fi AP 探针扫描定位 (OneNET LBS 融合服务)
 *          - 4G LTE 蜂窝基站定位 (Serving Cell LBS)
 *          - 动态品质代价评分仲裁算法 (Quality Score Cost Function)
 *          - 运动学门限粗差剔除 (Gating Filter) 与加权自适应低通滤波 (Alpha Smoothing)
 *          - NMEA 0183 协议帧解析 (GGA, GSA, GSV)
 * ******************************************************************************
 */

#ifndef LOCATION_H
#define LOCATION_H

#include <stdint.h>
#include <stddef.h>
#include "Hardware/EG800K/gnss.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   定位数据源标识枚举
 */
enum
{
    LOC_NONE    = 0,    /*!< 无有效定位数据 */
    LOC_GNSS    = 1,    /*!< 卫星直接定位 (GPS / 北斗) */
    LOC_WIFI    = 2,    /*!< Wi-Fi 热点 MAC 地址融合定位 (OneNET LBS) */
    LOC_CELL    = 3,    /*!< 4G LTE 基站小区定位 (OneNET LBS) */
    LOC_FUSED   = 4     /*!< 卫星与 Wi-Fi 加权融合定位 (弱卫星信号与热点综合解算) */
};

/**
 * @brief   定位子系统及服务就绪状态枚举
 */
enum
{
    LOC_UNKNOWN     = 0,    /*!< 状态未知，尚未完成自检或探测 */
    LOC_UNSUPPORTED = 1,    /*!< 硬件或固件不支持此功能 */
    LOC_READY       = 2,    /*!< 就绪可用，等待触发业务 */
    LOC_BUSY        = 3,    /*!< 正在执行扫描、搜星或网络请求中 */
    LOC_OK          = 4,    /*!< 正常运行且取得成功结果 */
    LOC_FAILED      = 5     /*!< 探测或执行报错失败 */
};

/**
 * @brief   单个定位解算结果对象结构体
 */
typedef struct
{
    int32_t latitude_e7;        /*!< 纬度 (单位: 10^(-7) 度, WGS-84 坐标系, 正数:北纬, 负数:南纬) */
    int32_t longitude_e7;       /*!< 经度 (单位: 10^(-7) 度, WGS-84 坐标系, 正数:东经, 负数:西经) */
    int32_t accuracy_m;         /*!< 水平定位精度估计半径 (米, -1 表示精度未知) */
    uint32_t tick;              /*!< 本次定位数据生成或采样时的系统时间戳 (ms) */
    uint32_t age_s;             /*!< 定位结果自生成至今已老化的时长 (秒) */
    uint32_t sequence;          /*!< 定位解算更新序号 (单调自增) */
    uint32_t ttl_ms;            /*!< 该定位数据的最大有效生存期 (TTL, ms: GNSS 5s, WiFi 120s, Cell 90s) */
    char sampled_at[21];        /*!< 对应采样时的 UTC 时间字符串 ("YYYY-MM-DDTHH:MM:SSZ") */
    uint8_t valid;              /*!< 本定位结果当前是否有效 (1: 有效且在 TTL 内, 0: 无效或已过期) */
    uint8_t source;             /*!< 定位来源 (LOC_GNSS, LOC_WIFI, LOC_CELL, LOC_FUSED) */
    uint8_t accuracy_estimated; /*!< 精度是否为自适应估算得出 (1: 模型估算, 0: 平台或模组直接提供) */
} location_fix_t;

/**
 * @brief   定位系统详细诊断与搜星状态结构体
 */
typedef struct
{
    int16_t used;               /*!< 当前参与定位解算的卫星颗数 (-1 表示未知) */
    int16_t visible;            /*!< 当前视野中搜索到的可见卫星总数 (-1 表示未知) */
    int16_t hdop_centi;         /*!< 水平精度衰减因子 (HDOP * 100, 例如 125 代表 HDOP=1.25) */
    int16_t cn0;                /*!< 最佳卫星载噪比 / 信号强度 (dB-Hz) */
    uint32_t search_s;          /*!< 自最近一次获得良好定位后持续搜星搜索的时间 (秒) */
    uint32_t wifi_wait_s;       /*!< Wi-Fi 扫描冷却倒计时剩余秒数 (防止频繁扫描被封禁) */
    uint8_t phase;              /*!< GNSS 阶段 (0: 未启动, 1: 搜索中, 2: 已成功锁定定位) */
    uint8_t nmea;               /*!< NMEA 协议输出状态 (LOC_OK / LOC_FAILED) */
    uint8_t constellations;     /*!< 支持的卫星星座掩码 (BIT0: GPS, BIT1: 北斗 BDS) */
    uint8_t agnss;              /*!< AGNSS 辅助定位功能状态 */
    uint8_t wifi;               /*!< Wi-Fi 扫描定位功能状态 */
    uint8_t cell;               /*!< 基站定位功能状态 */
    uint8_t https;              /*!< OneNET HTTPS 接口访问功能状态 */

    /* 内部卫星星座分组诊断: 0: GPS, 1: 北斗 BDS, 2: 综合/其它 */
    int16_t gsv_visible[3];     /*!< 各星座可见卫星数 */
    int16_t gsv_cn0[3];         /*!< 各星座最大载噪比 */
    uint8_t gsv_seen;           /*!< 已接收到 GSV 报文的星座掩码 */
    uint8_t failed_action;      /*!< 最近一次执行失败的定位子动作编号 */
    uint8_t hostname_check;     /*!< SSL 证书是否支持域名校验 (SNI / checkhost) */
    uint32_t clock_utc;         /*!< 当前定位系统维护的 UTC Epoch 秒级时间戳 */
} location_status_t;

/**
 * @brief   4G LTE 蜂窝基站小区信息结构体
 */
typedef struct
{
    uint32_t mcc;               /*!< 移动国家代码 (Mobile Country Code, 如中国为 460) */
    uint32_t mnc;               /*!< 移动网络代码 (Mobile Network Code, 如联通 01, 移动 00/02/07) */
    uint32_t tac;               /*!< 跟踪区编码 (Tracking Area Code) */
    uint32_t cid;               /*!< 小区标识 (Cell ID) */
    int16_t rssi;               /*!< 接收信号强度指示 (dBm, 如 -75) */
    uint8_t valid;              /*!< 基站信息是否完整有效 */
} location_cell_t;

/**
 * @brief   Wi-Fi 访问点热点探针信息结构体
 */
typedef struct
{
    char mac[18];               /*!< 热点 MAC 地址 (格式: "XX:XX:XX:XX:XX:XX") */
    int16_t rssi;               /*!< 热点信号强度 (dBm, 如 -65) */
} location_ap_t;

/**
 * @brief   定位服务上下文核心控制结构体
 */
typedef struct
{
    location_fix_t candidates[4];   /*!< 各源候选位置对象 (0: 保留, 1: GNSS, 2: WiFi, 3: Cell) */
    location_fix_t result;          /*!< 当前经仲裁滤波后的最终定位输出 */
    location_fix_t jump;            /*!< 暂存的潜在跳跃突变点 (用于两阶段突变验证) */
    location_status_t status;       /*!< 综合诊断与状态监控 */
    uint32_t started;               /*!< 定位服务启动时刻 (ms) */
    uint32_t last_good;             /*!< 最近一次取得高品质有效定位的时刻 (ms) */
    uint32_t last_gnss_epoch;       /*!< 最近一次采样的 GNSS UTC 时间戳 (防模组缓存重复) */
    uint8_t good_count;             /*!< GNSS 连续良好采样计数器 (滞后防抖判决) */
    uint8_t jump_pending;           /*!< 存在待验证的坐标跳变标志 */
    uint16_t gnss_hdop;             /*!< 当前 GNSS HDOP (centi 精度) */
    int32_t speed_cms;              /*!< 移动地面速度 (cm/s) */
} location_service_t;

/**
 * @brief   初始化多源定位服务上下文
 * @param   s: 指向定位服务结构体的指针
 * @param   now: 当前系统时钟 Tick (ms)
 */
void location_init(location_service_t *s, uint32_t now);

/**
 * @brief   注入 GNSS 卫星定位原始解算数据
 * @param   s: 定位服务指针
 * @param   fix: 卫星直接输出的原始定位数据
 * @param   now: 当前系统时间戳 (ms)
 */
void location_gnss(location_service_t *s, const eg_gnss_fix_t *fix, uint32_t now);

/**
 * @brief   注入网络侧 (Wi-Fi 或 Cell) 的 LBS 解算定位数据
 * @param   s: 定位服务指针
 * @param   source: 定位源类型 (LOC_WIFI 或 LOC_CELL)
 * @param   lat: 纬度 (10^(-7) 度)
 * @param   lon: 经度 (10^(-7) 度)
 * @param   accuracy: 精度半径 (米)
 * @param   utc: 采样 UTC 时间字符串
 * @param   sampled_tick: 采样时刻的系统 Tick
 * @retval  1: 数据合法已收录; 0: 数据超出地球经纬度边界或参数非法
 */
int location_network_fix(location_service_t *s, unsigned source, int32_t lat, int32_t lon,
                         int32_t accuracy, const char *utc, uint32_t sampled_tick);

/**
 * @brief   多源定位主仲裁、品质优选、融合与运动平滑滤波算法
 * @param   s: 定位服务指针
 * @param   now: 当前系统时钟 Tick (ms)
 * @retval  1: 定位状态发生重大跳变 (如首次定位、数据失效或数据源发生切换); 0: 无源切换普通平滑
 * @note    【核心算法详解】：
 *          1. 候选源筛选与新鲜度校验 (TTL Aging Check)；
 *          2. GNSS 优先级与滞后回切防抖 (Hysteresis Handover)：从基站/Wi-Fi切回GNSS时，
 *             强制要求 GNSS 连续 3 次满足 HDOP <= 3.00，杜绝在室内边缘反复震荡；
 *          3. 品质代价打分算法：Cost = R^2 + (dt * v)^2，综合考虑定位精度半径 R、时间漂移 dt 与运动速度 v；
 *          4. 粗差与野值剔除门限 (Gating Filter)：
 *             Gate = 80 * dt + 3 * sqrt(R_old^2 + R_new^2)，超过门限的点视为异常跳点并暂存观察；
 *          5. 自适应低通滤波 (Alpha-Smoothing)：
 *             静止或慢速时 alpha=35% 重度滤波抑制漂移；快速运动时 alpha=85% 敏捷响应真实轨迹。
 */
int location_update(location_service_t *s, uint32_t now);

/**
 * @brief   解析单行 NMEA 0183 卫星报文 ($xxGGA, $xxGSA, $xxGSV)
 * @param[out] status: 定位状态输出指针
 * @param   line: 待解析的 ASCII 报文字符串
 * @retval  1: 校验和匹配且成功提取参数; 0: 校验和失败或非目标语句
 */
int location_nmea(location_status_t *status, const char *line);

/**
 * @brief   重置卫星诊断状态 (清空可见星与载噪比统计)
 * @param   status: 定位状态指针
 */
void location_diagnostics_reset(location_status_t *status);

/**
 * @brief   解析 EG800K +QENG 蜂窝网络服务小区参数
 * @param   line: AT 响应行字符串 (+QENG: "servingcell",...)
 * @param[out] cell: 输出解析得到的小区信息
 * @retval  1: 解析成功; 0: 格式不匹配或处于搜网/受限服务状态
 */
int location_cell_parse(const char *line, location_cell_t *cell);

/**
 * @brief   解析 EG800K +QWIFISCAN 扫描到的单个 Wi-Fi 访问点信息
 * @param   line: AT 响应行 (+QWIFISCAN: ...)
 * @param[out] ap: 输出解析得到的 MAC 与 RSSI
 * @retval  1: 成功提取单播热点; 0: 格式错误或为广播/全零虚假 MAC
 */
int location_wifi_parse(const char *line, location_ap_t *ap);

/**
 * @brief   解析 OneNET Studio LBS 云平台返回的 JSON 定位响应
 * @param   json: 云端 HTTP 返回的 JSON 报文
 * @param   source: 查询请求源类型 (LOC_WIFI 或 LOC_CELL)
 * @param   minimum_epoch: 本次请求发起的最小时间戳 (防平台重放历史旧定位)
 * @param   now_epoch: 当前系统已知的时间戳
 * @param[out] lat: 输出经度 (10^(-7) 度)
 * @param[out] lon: 输出纬度 (10^(-7) 度)
 * @param[out] accuracy: 输出定位精度 (米)
 * @param[out] utc: 输出转换后的标准 UTC 时间字符串
 * @param[out] sample_epoch: 输出采样时间戳 (秒)
 * @retval  1: 解析成功且定位新鲜有效; 0: code 非 0、时序异常或坐标超出范围
 */
int location_lbs_parse(const char *json, unsigned source, uint32_t minimum_epoch,
                       uint32_t now_epoch, int32_t *lat, int32_t *lon,
                       int32_t *accuracy, char utc[21], uint32_t *sample_epoch);

/**
 * @brief   将 UTC 时间字符串转换为自 1970 年公历纪元开始的累计秒数 (Unix Epoch)
 * @param   utc: ISO8601 UTC 时间字符串 ("YYYY-MM-DDTHH:MM:SSZ")
 * @retval  32 位 Unix 时间戳 (秒); 格式非法或超出范围返回 0
 */
uint32_t location_utc_epoch(const char *utc);

#ifdef __cplusplus
}
#endif

#endif /* LOCATION_H */
