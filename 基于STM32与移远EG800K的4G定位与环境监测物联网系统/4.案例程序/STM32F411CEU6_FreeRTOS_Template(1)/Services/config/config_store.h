/**
 * ******************************************************************************
 * @file    config_store.h
 * @brief   配置存储服务头文件 (基于 Flash 日志追加与磨损均衡)
 *          - 提供系统运行参数 (如物模型上报周期) 的掉电持久化保存
 *          - 基于双扇区乒乓轮转 (Ping-Pong Rotation) 与日志结构追加 (Journaling)
 *          - 两阶段提交 (Two-Phase Commit) 保证异常掉电时的数据原子完整性
 *          - 开机自动扫描检索有效版本号最高的记录
 * ******************************************************************************
 */

#ifndef CONFIG_STORE_H
#define CONFIG_STORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief   获取配置存储扇区执行完整擦除维护 (Compaction) 的累计次数
 * @retval  维护换区擦除计数
 */
uint32_t config_store_maintenance_epoch(void);

/**
 * @brief   开机加载配置参数 (从 Flash 检索最新有效记录)
 * @param[out] interval: 输出解析得到的有效上报周期 (秒，默认 2 秒，范围 1~3600 秒)
 * @param[out] sequence: 输出记录的版本序号 (单调递增，初始为 0)
 * @note    【开机恢复算法】：
 *          依次遍历 Bank 0 (Sector 6) 与 Bank 1 (Sector 7) 中的所有 32 字节记录槽位，
 *          严格校验魔数、版本号、提交标识、CRC32 校验码与参数数值合法性。
 *          通过有符号序号差值 `(int32_t)(r.sequence - s_sequence) > 0` 选出最新的有效配置；
 *          若未找到任何有效记录，则自动回退至工程默认值 (如 2 秒) 并初始化状态。
 */
void config_store_load(uint32_t *interval, uint32_t *sequence);

/**
 * @brief   保存新的上报周期参数至 Flash (带去重、追加与换区擦除)
 * @param   interval: 待持久化保存的目标上报周期 (秒，允许范围: 1~3600 秒)
 * @param[out] sequence: 保存成功后更新的递增版本序号
 * @retval  1: 保存成功 (或数值一致无需重复写入); 0: 参数超出范围或 Flash 硬件写入/校验失败
 * @note    【磨损均衡与掉电保护算法流程】：
 *          1. 【去重机制】：若待写入周期与当前已生效周期完全相同，直接返回成功，不产生任何 Flash 物理擦写。
 *          2. 【日志追加】：在当前激活扇区中查找首个全 0xFF 的未用空槽位进行追加写入。
 *          3. 【两阶段提交】：先写入记录主体 (含 CRC32)，校验写入成功后再写入 4 字节的提交标识 (CONFIG_COMMIT)。
 *             若写入期间发生意外断电，未写入 COMMIT 的记录将在下次开机时被识别为无效，自动丢弃。
 *          4. 【换区压缩】：当当前扇区 128KB 空间写满时 (共 4096 条记录)，切换并擦除备用扇区，将新记录写入备用扇区首槽位。
 */
int config_store_save(uint32_t interval, uint32_t *sequence);

#ifdef __cplusplus
}
#endif

#endif /* CONFIG_STORE_H */
