/**
 * ******************************************************************************
 * @file    config_store.c
 * @brief   配置存储服务实现文件 (日志式磨损均衡与掉电安全保障)
 *          - 实现日志记录结构体 (Record) 组织与 CRC32 完整性校验
 *          - 实现双扇区 (Sector 6 / Sector 7) 扫描恢复算法
 *          - 实现空闲槽位线性检索与换区擦除 (Compaction) 机制
 *          - 实现两阶段提交 (Two-Phase Commit) 原子写入保护
 * ******************************************************************************
 */

#include "config/config_store.h"
#include "BSP/Storage/bsp_storage.h"
#include "iot_support/iot_util.h"
#include "app_config.h"
#include <string.h>

/**
 * @brief   日志记录格式魔数 "IOTC" (0x494F5443)
 */
#define CONFIG_MAGIC 0x494F5443UL

/**
 * @brief   两阶段提交确认标识 "QACCAFE" (0x51ACCAFE)
 *          只有在主体数据与 CRC32 成功写入后，最后才写入此标识，用于标记事务成功。
 */
#define CONFIG_COMMIT 0x51ACCAFEUL

/**
 * @brief   配置持久化日志记录结构体 (总长度 32 字节，对齐 8 个 32 位字)
 */
typedef struct
{
    uint32_t magic;         /*!< 记录魔数，必须为 CONFIG_MAGIC */
    uint32_t version;       /*!< 记录协议版本号，当前固定为 1 */
    uint32_t sequence;      /*!< 单调递增的版本序号，用于仲裁新旧版本 */
    uint32_t interval;      /*!< 业务参数：环境及定位数据上报周期 (秒) */
    uint32_t crc;           /*!< 前 16 字节数据 (magic, version, sequence, interval) 的 CRC32 校验和 */
    uint32_t reserved[2];   /*!< 保留字段，填充 0xFFFFFFFF，方便未来平滑扩展 */
    uint32_t commit;        /*!< 提交标识，必须为 CONFIG_COMMIT */
} config_record_t;

/* 当前在运行内存中缓存的周期配置 (默认 2 秒) 与最新序号 */
static uint32_t s_interval = IOT_REPORT_DEFAULT_S;
static uint32_t s_sequence = 0;

/* 当前激活运行的扇区 Bank 编号 (-1: 未初始化, 0: Bank0/Sector6, 1: Bank1/Sector7) */
static int s_active = -1;

/* 扇区擦除轮转维护计数 (统计已触发的磨损换区次数) */
static uint32_t s_maintenance = 0;

/**
 * @brief   获取配置存储扇区执行完整擦除维护 (Compaction) 的累计次数
 * @retval  维护换区擦除计数
 */
uint32_t config_store_maintenance_epoch(void)
{
    return s_maintenance;
}

/**
 * @brief   获取指定 Bank 的 Flash 物理起始基准地址
 * @param   bank: 0: Bank 0 (Sector 6); 非 0: Bank 1 (Sector 7)
 * @retval  Flash 物理绝对地址 (0x08040000 或 0x08060000)
 */
static uint32_t base(unsigned bank)
{
    return bank ? IOT_CONFIG_BANK1 : IOT_CONFIG_BANK0;
}

/**
 * @brief   校验单条配置日志记录的完整性与数值合法性
 * @param   r: 指向待校验配置记录的指针
 * @retval  1: 记录合法且完整; 0: 损坏、未完成提交或参数超界
 * @note    【校验规则】：
 *          1. 魔数必须匹配 CONFIG_MAGIC；
 *          2. 版本号必须匹配 1；
 *          3. 提交标记必须匹配 CONFIG_COMMIT (说明写入过程未发生掉电中断)；
 *          4. 上报周期必须在允许范围 [IOT_REPORT_MIN_S, IOT_REPORT_MAX_S] (1~3600 秒) 之内；
 *          5. CRC32 校验码必须与前 16 字节计算出的校验值完全一致。
 */
static int valid(const config_record_t *r)
{
    return r->magic == CONFIG_MAGIC && r->version == 1 && r->commit == CONFIG_COMMIT &&
           r->interval >= IOT_REPORT_MIN_S && r->interval <= IOT_REPORT_MAX_S &&
           r->crc == iot_crc32(r, 16);
}

/**
 * @brief   开机加载配置参数 (双扇区全盘扫描检索最新记录)
 * @param[out] interval: 输出最新有效上报周期
 * @param[out] sequence: 输出最新记录的版本号
 * @note    【多扇区日志仲裁思路】：
 *          1. 依次扫描 Bank 0 (Sector 6, 128KB) 与 Bank 1 (Sector 7, 128KB) 的所有记录槽位 (每槽 32 字节)。
 *          2. 对每个槽位调用 valid() 进行有效性验证。
 *          3. 若找到有效记录，通过有符号序号差值 `(int32_t)(r.sequence - s_sequence) > 0` 比较：
 *             无论哪个扇区，序号更新的记录将覆盖旧记录，并锁定该扇区为当前激活扇区 (s_active)。
 *          4. 若整个 Flash 均为未格式化或全空状态，保持默认值 (s_interval=2s, s_sequence=0, s_active=-1)。
 */
void config_store_load(uint32_t *interval, uint32_t *sequence)
{
    config_record_t r;
    s_active = -1;
    s_sequence = 0;
    s_interval = IOT_REPORT_DEFAULT_S;

    for (unsigned bank = 0; bank < 2; bank++)
    {
        for (uint32_t off = 0; off < IOT_CONFIG_BANK_SIZE; off += sizeof(r))
        {
            bsp_storage_read(base(bank) + off, &r, sizeof(r));
            if (valid(&r) && (s_active < 0 || (int32_t)(r.sequence - s_sequence) > 0))
            {
                s_active = (int)bank;
                s_sequence = r.sequence;
                s_interval = r.interval;
            }
        }
    }

    *interval = s_interval;
    *sequence = s_sequence;
}

/**
 * @brief   在指定 Bank 中检索首个可供追加写入的空闲记录槽位
 * @param   bank: 目标 Bank 编号 (0 或 1)
 * @retval  空闲槽位的物理绝对地址; 若当前扇区已写满则返回 0
 * @note    通过按 32 字节 (8 个 32 位字) 分组读取，判断该区域是否全部为 0xFFFFFFFF (未编程状态)。
 */
static uint32_t free_record(unsigned bank)
{
    uint32_t words[8];
    for (uint32_t off = 0; off < IOT_CONFIG_BANK_SIZE; off += sizeof(words))
    {
        bsp_storage_read(base(bank) + off, words, sizeof(words));
        unsigned i = 0;
        while (i < 8 && words[i] == 0xFFFFFFFFUL)
            i++;
        if (i == 8)
            return base(bank) + off;
    }
    return 0;
}

/**
 * @brief   保存新的上报周期参数至 Flash (带去重、追加与换区擦除)
 * @param   interval: 待持久化保存的目标上报周期 (秒，允许范围: 1~3600 秒)
 * @param[out] sequence: 保存成功后更新的递增版本序号
 * @retval  1: 保存成功 (或数值一致无需重复写入); 0: 参数超出范围或 Flash 硬件写入/校验失败
 * @note    【核心写入算法逻辑】：
 *          Step 1: 参数范围合法性检验。
 *          Step 2: 数值去重。若待保存值等于当前运行缓存值，直接复用当前 sequence 并成功返回，
 *                  有效避免重复配置引发无谓的 Flash 损耗。
 *          Step 3: 寻找写入位置。在当前 Bank 中线性扫描第一个全 0xFF 的可用槽位。
 *          Step 4: 扇区满轮转换区 (Compaction)。若当前 Bank 已无空闲槽位，将 Bank 切换为对侧备用扇区，
 *                  对备用扇区执行全扇区物理擦除，并在其起始偏移 0 处写入新记录。
 *          Step 5: 两阶段原子提交 (Two-Phase Commit)：
 *                  - 先写入除最后 4 字节之外的前 28 字节 (包含 magic、version、递增序号、参数值、CRC32)；
 *                  - 第一段写入成功后，再写入最后的 CONFIG_COMMIT (0x51ACCAFE)；
 *                  - 读回写入的数据执行完整性核对 (Read-back Verify)，确认物理电荷编程绝对可靠。
 *          Step 6: 更新运行内存中的 s_interval、s_sequence 及 s_active 状态。
 */
int config_store_save(uint32_t interval, uint32_t *sequence)
{
    config_record_t r, check;
    unsigned bank = s_active < 0 ? 0U : (unsigned)s_active;
    uint32_t address;

    if (interval < IOT_REPORT_MIN_S || interval > IOT_REPORT_MAX_S)
        return 0;

    /* 数值去重，避免重复保存浪费 Flash 寿命 */
    if (interval == s_interval)
    {
        *sequence = s_sequence;
        return 1;
    }

    /* 在当前扇区寻找空闲槽位 */
    address = free_record(bank);
    if (!address)
    {
        /* 当前扇区写满，切换至另一个扇区进行压缩轮转 */
        bank = s_active < 0 ? 1U : 1U - bank;
        s_maintenance++;
        if (!bsp_storage_erase(bank))
            return 0;
        address = base(bank);
    }

    /* 组装日志记录内容 */
    memset(&r, 0xFF, sizeof(r));
    r.magic = CONFIG_MAGIC;
    r.version = 1;
    r.sequence = s_sequence + 1U;
    r.interval = interval;
    r.crc = iot_crc32(&r, 16);
    r.commit = CONFIG_COMMIT;

    /* 两阶段提交第一阶段：写入主体前 28 字节 (不包含 commit 标识) */
    if (!bsp_storage_write(address, &r, sizeof(r) - 4))
        return 0;

    /* 两阶段提交第二阶段：写入最后的 commit 标识 */
    if (!bsp_storage_write(address + sizeof(r) - 4, &r.commit, 4))
        return 0;

    /* 回读并重新校验记录，防止物理坏块或电压不稳导致的写入错误 */
    bsp_storage_read(address, &check, sizeof(check));
    if (!valid(&check))
        return 0;

    /* 更新内存运行时状态 */
    s_active = (int)bank;
    s_sequence = r.sequence;
    s_interval = interval;
    *sequence = s_sequence;
    return 1;
}
