/**
 ******************************************************************************
 * @file    task_cli.c
 * @brief   CLI 命令行交互终端任务驱动实现
 *          - 会话感知 (Session-Aware) 的命令接收与跨重连防串线安全防护
 *          - 常用系统调试命令集 (help, tasks, free, info, key, led, reboot, clear, usb)
 *          - FreeRTOS 任务全景快照 (CPU% 万分比折算、堆栈高水位、TCB 名称安全提取)
 *          - 优雅软重启机制 (带最长 250ms 日志排空时限的平滑复位)
 ******************************************************************************
 */

#include "tasks/task_cli.h"
#include "cli/cli_input.h"
#include "tasks/task_heartbeat.h"
#include "console/console.h"
#include "SYSTEM/delay/delay.h"
#include "SYSTEM/sys/sys.h"
#include "BSP/KEY/bsp_key.h"
#include "iot/iot_state.h"
#include "iot_support/iot_util.h"
#include "BSP/LCD/bsp_lcd.h"
#include "Hardware/EG800K/eg800k.h"
#include "location/location_modem.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

/* 控制台绑定特定会话代次的快捷打印宏 */
#define CLI_PRINT(...) console_printf_session(s_output_session, __VA_ARGS__)

/* 当前终端输出绑定的唯一会话代次 */
static uint32_t s_output_session;

/* 单行字符解析器上下文实例 */
static cli_input_t s_input;

/* 预分配的 32 项任务状态诊断快照数组 (规避运行时动态内存分配) */
static TaskStatus_t s_task_snapshot[CLI_TASK_SNAPSHOT_CAPACITY];

/* 任务名称深拷贝本地存储缓冲区 (防止恢复调度后 TCB 内存失效) */
static char s_task_names[CLI_TASK_SNAPSHOT_CAPACITY][configMAX_TASK_NAME_LEN];

/* CLI 命令处理函数原型定义 */
typedef void (*cli_handler_t)(int argc, char **argv);

/**
 * @brief 命令行表项描述结构体
 */
typedef struct
{
    const char *name;           /*!< 命令名称 (如 "tasks") */
    const char *usage;          /*!< 使用示例语法 */
    const char *description;    /*!< 命令功能简述 */
    uint8_t argc;               /*!< 该命令期望的参数总数量 (包含命令名本身) */
    cli_handler_t handler;      /*!< 命令具体执行回调函数指针 */
} cli_command_t;

/* 前向声明各内置命令回调函数 */
static void command_help(int argc, char **argv);
static void command_tasks(int argc, char **argv);
static void command_free(int argc, char **argv);
static void command_info(int argc, char **argv);
static void command_key(int argc, char **argv);
static void command_led(int argc, char **argv);
static void command_reboot(int argc, char **argv);
static void command_clear(int argc, char **argv);
static void command_usb(int argc, char **argv);
static void command_status(int argc,char **argv);
static void command_period(int argc,char **argv);
static void command_report(int argc,char **argv);
static void command_at(int argc,char **argv);
static void command_reconnect(int argc,char **argv);

/**
 * @brief 内置 CLI 命令注册表
 */
static const cli_command_t s_commands[] = {
    {"help",   "help",                          "显示系统支持的所有命令列表与语法说明", 1U, command_help},
    {"tasks",  "tasks",                         "输出任务快照、堆栈余量(字)与累计CPU占比 (最多32个)", 1U, command_tasks},
    {"free",   "free",                          "查询系统动态堆内存当前容量与历史最低水位", 1U, command_free},
    {"info",   "info",                          "查询 CPU 主频、96位芯片UID及内核版本", 1U, command_info},
    {"key",    "key",                           "读取SW1~SW4四按键原始状态", 1U, command_key},
    {"status", "status",                        "环境、GNSS、网络、配置及上报状态", 1U, command_status},
    {"period", "period <1..3600>",              "设置并保存上报周期（秒）", 2U, command_period},
    {"report", "report",                        "触发定位刷新和手动上传", 1U, command_report},
    {"at", "at <AT-command>",                  "通过通信任务发送AT诊断命令（无空格）", 2U, command_at},
    {"reconnect", "reconnect",                  "重新建立4G及MQTT连接", 1U, command_reconnect},
    {"led",    "led <on|off|toggle|auto>",      "手动控制板载指示灯或恢复自动心跳模式", 2U, command_led},
    {"reboot", "reboot",                        "排空发送日志并执行系统安全软复位", 1U, command_reboot},
    {"clear",  "clear",                         "发送 ANSI 控制序列清空终端屏幕", 1U, command_clear},
    {"usb",    "usb",                           "打印 USB 会话代次、丢包与收发全套统计指标", 1U, command_usb}
};

/**
 * @brief "help" 命令：列出所有支持的命令及其描述
 */
static void command_help(int argc, char **argv)
{
    (void)argc; (void)argv;
    (void)CLI_PRINT("\r\nAvailable commands:\r\n");
    for (size_t i = 0U; i < sizeof(s_commands) / sizeof(s_commands[0]); ++i)
    {
        (void)CLI_PRINT("  %-26s %s\r\n", s_commands[i].usage, s_commands[i].description);
    }
}

/**
 * @brief       "tasks" 命令：获取并打印系统所有任务的运行状态快照
 * @note        【算法思路与 TCB 名称安全深拷贝机制】：
 *              1. 调度器外层挂起：在调用 uxTaskGetSystemState 之前显式调用 vTaskSuspendAll()；
 *              2. 为什么需要复制任务名？
 *                 FreeRTOS 任务控制块中 `pcTaskName` 仅为一个裸指针，可能指向某个已被动态删除
 *                 的任务栈或局部数组中。若在恢复调度后再去读取该指针，极易发生野指针解引用！
 *                 因此在挂起调度期间，将所有任务名深拷贝至静态预留的 `s_task_names` 数组中，
 *                 并将快照中的指针重新重定向至本地安全副本；
 *              3. CPU 占用率定点运算：
 *                 调用 sys_runtime_percent_basis_points()，利用纯 64 位整型防溢出除法计算
 *                 各任务相对于系统总时基的万分比 (0~10000)，输出 `percent / 100` (整数部分)
 *                 与 `percent % 100` (两位小数部分)，彻底规避嵌入式浮点库开销；
 *              4. 状态字符映射：
 *                 'X' = Running (正在运行), 'R' = Ready (就绪), 'B' = Blocked (阻塞),
 *                 'S' = Suspended (挂起), 'D' = Deleted (已删除等待回收)。
 */
static void command_tasks(int argc, char **argv)
{
    UBaseType_t count;
    uint64_t total = 0U;
    (void)argc; (void)argv;

    /* 1. 挂起调度器，锁定任务状态列表 */
    vTaskSuspendAll();

    /* 2. 获取任务快照数据 */
    count = uxTaskGetSystemState(s_task_snapshot, CLI_TASK_SNAPSHOT_CAPACITY, &total);

    /* 3. 在调度器恢复前，将所有任务名称深拷贝至本地静态数组 */
    for (UBaseType_t i = 0U; i < count; ++i)
    {
        size_t j = 0U;
        const char *name = s_task_snapshot[i].pcTaskName;
        while (j < configMAX_TASK_NAME_LEN - 1U && name[j] != '\0')
        {
            s_task_names[i][j] = name[j];
            ++j;
        }
        s_task_names[i][j] = '\0';
        s_task_snapshot[i].pcTaskName = s_task_names[i];
    }

    /* 4. 恢复调度器 */
    (void)xTaskResumeAll();

    if (count == 0U)
    {
        (void)CLI_PRINT("[ERROR] More than %u tasks; snapshot refused.\r\n",
                        (unsigned int)CLI_TASK_SNAPSHOT_CAPACITY);
        return;
    }

    /* 5. 格式化打印表头与各任务指标 */
    (void)CLI_PRINT("\r\nName             State Prio Stack(words) ID   Runtime(256 cycles) CPU%%\r\n");
    for (UBaseType_t i = 0U; i < count; ++i)
    {
        static const char states[] = {'X', 'R', 'B', 'S', 'D', '?'};
        uint32_t percent = sys_runtime_percent_basis_points(s_task_snapshot[i].ulRunTimeCounter, total);
        unsigned int state = (unsigned int)s_task_snapshot[i].eCurrentState;

        (void)CLI_PRINT("%-16s %c     %2u   %5u        %3u  %llu %u.%02u\r\n",
            s_task_snapshot[i].pcTaskName, state < sizeof(states) ? states[state] : '?',
            (unsigned int)s_task_snapshot[i].uxCurrentPriority,
            (unsigned int)s_task_snapshot[i].usStackHighWaterMark,
            (unsigned int)s_task_snapshot[i].xTaskNumber,
            (unsigned long long)s_task_snapshot[i].ulRunTimeCounter,
            (unsigned int)(percent / 100U), (unsigned int)(percent % 100U));
    }
    (void)CLI_PRINT("Total: %llu ticks; 1 stack word = 4 bytes. CPU%% is cumulative.\r\n",
                    (unsigned long long)total);
}

/**
 * @brief "free" 命令：打印 FreeRTOS 动态堆内存配置与消耗情况
 */
static void command_free(int argc, char **argv)
{
    (void)argc; (void)argv;
    (void)CLI_PRINT("Heap: configured=%u free=%u minimum=%u bytes\r\n",
        (unsigned int)configTOTAL_HEAP_SIZE,
        (unsigned int)xPortGetFreeHeapSize(),
        (unsigned int)xPortGetMinimumEverFreeHeapSize());
}

/**
 * @brief "info" 命令：打印芯片型号、硬件主频、存储规格与系统运行状态
 */
static void command_info(int argc, char **argv)
{
    sys_device_info_t info;
    (void)argc; (void)argv;
    sys_get_device_info(&info);
    (void)CLI_PRINT("STM32F411CEU6; CPU=%lu MHz; Flash=%u KB; SRAM=%u KB\r\n",
        (unsigned long)(info.cpu_hz / 1000000U), (unsigned int)info.flash_kb, (unsigned int)info.sram_kb);
    (void)CLI_PRINT("UID: %08lX %08lX %08lX\r\n",
        (unsigned long)info.uid[0], (unsigned long)info.uid[1], (unsigned long)info.uid[2]);
    (void)CLI_PRINT("FreeRTOS kernel %s; tick=%u Hz; clock status=%u; boot error=%u\r\n",
        tskKERNEL_VERSION_NUMBER, (unsigned int)configTICK_RATE_HZ,
        (unsigned int)g_sys_clock_status, (unsigned int)g_sys_boot_error);
}

/**
 * @brief "key" 命令：读取四按键原始状态（1 为按下）
 */
static void command_key(int argc, char **argv)
{
    uint8_t mask = bsp_key_read_mask();
    (void)argc; (void)argv;
    (void)CLI_PRINT("SW1 PB14=%u SW2 PA8=%u SW3 PB15=%u SW4 PA9=%u (1=pressed)\r\n",
        mask&1U,(mask>>1)&1U,(mask>>2)&1U,(mask>>3)&1U);
}

static void command_status(int argc,char **argv) {
    iot_snapshot_t s;char a[24],b[24];(void)argc;(void)argv;iot_state_get(&s);
    (void)CLI_PRINT("Firmware: %s\r\n",IOT_FIRMWARE_VERSION);
    iot_format_fixed(a,sizeof(a),s.temperature_milli,3);iot_format_fixed(b,sizeof(b),s.humidity_milli,3);
    (void)CLI_PRINT("Sensor: valid=%u T=%s C RH=%s %% age=%lu ms\r\n",s.sensor_valid,a,b,(unsigned long)((uint32_t)xTaskGetTickCount()-s.sensor_tick));
    iot_format_fixed(a,sizeof(a),s.latitude_e7,7);iot_format_fixed(b,sizeof(b),s.longitude_e7,7);
    (void)CLI_PRINT("GNSS: valid=%u lat=%s lon=%s UTC=%s age=%lu ms\r\n",s.gnss_valid,a,b,s.utc_time,(unsigned long)((uint32_t)xTaskGetTickCount()-s.gnss_tick));
    iot_format_fixed(a,sizeof(a),s.altitude_cm,2);iot_format_fixed(b,sizeof(b),s.speed_cms,2);
    (void)CLI_PRINT("altitude=%s m speed=%s m/s\r\n",a,b);
    (void)CLI_PRINT("Modem=%s SIM=%u registered=%u CSQ=%u MQTT=%u cloud=%u\r\n",s.module_model,s.sim_ready,s.network_registered,s.csq,s.mqtt_connected,s.cloud_configured);
    (void)CLI_PRINT("interval=%lu s sequence=%lu saved=%u reports OK=%lu fail=%lu last=%lu ms\r\n",(unsigned long)s.report_interval,(unsigned long)s.config_sequence,s.config_save_ok,(unsigned long)s.reports_ok,(unsigned long)s.reports_failed,(unsigned long)s.last_report_tick);
    (void)CLI_PRINT("AT errors=%lu reconnects=%lu RX loss=%lu LCD errors=%lu page=%u editing=%u\r\n",(unsigned long)s.at_errors,(unsigned long)s.reconnects,(unsigned long)s.rx_losses,(unsigned long)bsp_lcd_errors(),s.page,s.editing);
    iot_format_fixed(a,sizeof(a),s.location.latitude_e7,7);iot_format_fixed(b,sizeof(b),s.location.longitude_e7,7);
    (void)CLI_PRINT("Location: valid=%u source=%u lat=%s lon=%s accuracy=%ld m estimated=%u age=%lu s sequence=%lu UTC=%s\r\n",s.location.valid,s.location.source,a,b,(long)s.location.accuracy_m,s.location.accuracy_estimated,(unsigned long)s.location.age_s,(unsigned long)s.location.sequence,s.location.sampled_at);
    (void)CLI_PRINT("GNSS diag: phase=%u used=%d visible=%d HDOP=%d/100 CN0=%d constellations=%u search=%lu s\r\n",s.gnss_status.phase,s.gnss_status.used,s.gnss_status.visible,s.gnss_status.hdop_centi,s.gnss_status.cn0,s.gnss_status.constellations,(unsigned long)s.gnss_status.search_s);
    (void)CLI_PRINT("Location capabilities: NMEA=%u AGNSS=%u WiFi=%u Cell=%u HTTPS=%u WiFi wait=%lu s\r\n",s.gnss_status.nmea,s.gnss_status.agnss,s.gnss_status.wifi,s.gnss_status.cell,s.gnss_status.https,(unsigned long)s.gnss_status.wifi_wait_s);
    (void)CLI_PRINT("Location diagnostics: last failure=%s clockUTC=%lu HostCheck=%u\r\n",location_modem_action_name(s.gnss_status.failed_action),(unsigned long)s.gnss_status.clock_utc,s.gnss_status.hostname_check);
}
static void submit_cli(iot_request_t *r) {r->session=s_output_session;(void)CLI_PRINT(iot_request_submit(r)?"[OK] request queued\r\n":"[BUSY] request queue full\r\n");}
static void command_period(int argc,char **argv) {
    iot_request_t r={IOT_REQ_GNSS,0,0,{0}};(void)argc;r.kind=IOT_REQ_CONFIG;
    if(!iot_parse_uint(argv[1],strlen(argv[1]),&r.value) || r.value<IOT_REPORT_MIN_S || r.value>IOT_REPORT_MAX_S) {(void)CLI_PRINT("Usage: period <1..3600>\r\n");return;}submit_cli(&r);
}
static void command_report(int argc,char **argv) {iot_request_t r={IOT_REQ_GNSS,0,0,{0}};(void)argc;(void)argv;r.kind=IOT_REQ_REPORT;submit_cli(&r);}
static void command_reconnect(int argc,char **argv) {iot_request_t r={IOT_REQ_GNSS,0,0,{0}};(void)argc;(void)argv;r.kind=IOT_REQ_RECONNECT;submit_cli(&r);}
static void command_at(int argc,char **argv) {iot_request_t r={IOT_REQ_GNSS,0,0,{0}};(void)argc;r.kind=IOT_REQ_AT;
    if(!eg800k_debug_allowed(argv[1])) {(void)CLI_PRINT("Queries: AT ATI AT+CGMR AT+CPIN? AT+CEREG? AT+CSQ AT+QGPS? AT+QGPSLOC=2 AT+QIACT? AT+CFUN? AT+COPS? AT+CGATT?\r\n");return;}
    strcpy(r.command,argv[1]);submit_cli(&r);
}

/**
 * @brief "led" 命令：切换板载指示灯模式 (on / off / toggle / auto)
 */
static void command_led(int argc, char **argv)
{
    heartbeat_led_mode_t mode;
    (void)argc;
    if (strcmp(argv[1], "on") == 0) mode = HEARTBEAT_LED_ON;
    else if (strcmp(argv[1], "off") == 0) mode = HEARTBEAT_LED_OFF;
    else if (strcmp(argv[1], "toggle") == 0) mode = HEARTBEAT_LED_TOGGLE;
    else if (strcmp(argv[1], "auto") == 0) mode = HEARTBEAT_LED_AUTO;
    else { (void)CLI_PRINT("Usage: led <on|off|toggle|auto>\r\n"); return; }

    heartbeat_led_control(mode);
    (void)CLI_PRINT("[OK] LED %s (%s mode)\r\n", argv[1], mode == HEARTBEAT_LED_AUTO ? "auto" : "manual");
}

/**
 * @brief       "reboot" 命令：平滑排空发送日志并触发硬件复位
 * @note        通过 usb_cdc_drain(250U) 给予发送队列最多 250ms 的完成时限，
 *              确保复位前打印的响应信息能完整传输给电脑，然后再调用 NVIC_SystemReset()。
 */
static void command_reboot(int argc, char **argv)
{
    (void)argc; (void)argv;
    (void)CLI_PRINT("[SYSTEM] Resetting; waiting up to 250 ms for USB TX.\r\n");
    (void)usb_cdc_drain(250U);
    sys_soft_reset();
}

/**
 * @brief "clear" 命令：发送 ANSI 终端清屏序列 ("\033[2J\033[H")
 */
static void command_clear(int argc, char **argv)
{
    (void)argc; (void)argv;
    (void)CLI_PRINT("\033[2J\033[H");
}

/**
 * @brief "usb" 命令：输出全套 USB 通信诊断指标
 */
static void command_usb(int argc, char **argv)
{
    usb_cdc_stats_t stats;
    usb_cdc_rx_state_t state;
    (void)argc; (void)argv;

    usb_cdc_get_stats(&stats);
    usb_cdc_get_rx_state(&state);

    (void)CLI_PRINT("USB: configured=%u ready=%u DTR=%u session=%lu resets=%lu reconnects=%lu\r\n",
        (unsigned int)state.connected, (unsigned int)state.terminal_ready, (unsigned int)state.dtr,
        (unsigned long)state.session, (unsigned long)stats.resets, (unsigned long)stats.reconnects);
    (void)CLI_PRINT("TX: accepted=%lu completed=%lu dropped=%lu bytes=%lu timeout=%lu cancelled=%lu IO=%lu ISRdrop=%lu\r\n",
        (unsigned long)stats.tx_accepted, (unsigned long)stats.tx_completed,
        (unsigned long)stats.tx_dropped, (unsigned long)stats.tx_dropped_bytes,
        (unsigned long)stats.tx_timeouts, (unsigned long)stats.tx_cancelled,
        (unsigned long)stats.tx_io_errors, (unsigned long)stats.isr_events_dropped);
    (void)CLI_PRINT("RX: stream overflow=%lu bytes=%lu loss epoch=%lu; ring overflow=%lu bytes=%lu\r\n",
        (unsigned long)stats.rx_stream_overflows, (unsigned long)stats.rx_stream_dropped_bytes,
        (unsigned long)state.rx_loss_epoch, (unsigned long)stats.rx_ring_overflows,
        (unsigned long)stats.rx_ring_dropped_bytes);
}

/**
 * @brief 检查当前会话与丢字代次是否依然有效
 */
static uint8_t session_current(uint32_t session, uint32_t loss)
{
    usb_cdc_rx_state_t state;
    usb_cdc_get_rx_state(&state);
    return (uint8_t)(state.terminal_ready && state.session == session && state.rx_loss_epoch == loss);
}

/**
 * @brief       分词并执行单行命令
 * @param[in,out] line: 命令文本
 * @param[in]   session: 当前接收会话代次
 * @param[in]   loss: 接收丢字代次
 * @note        在分词成功后、执行命令回调前再次调用 session_current 验证会话。
 *              确保在输入期间若发生过拔插，绝对不执行残存的旧命令。
 */
static void execute_line(char *line, uint32_t session, uint32_t loss)
{
    char *argv[CLI_MAX_ARGS];
    int argc = cli_tokenize(line, argv, CLI_MAX_ARGS);

    if (argc < 0)
    {
        (void)CLI_PRINT("[ERROR] At most %u arguments, including command; line rejected.\r\n", CLI_MAX_ARGS);
        return;
    }
    if (argc == 0) return;

    for (size_t i = 0U; i < sizeof(s_commands) / sizeof(s_commands[0]); ++i)
    {
        if (strcmp(argv[0], s_commands[i].name) != 0) continue;
        if (argc != s_commands[i].argc)
        {
            (void)CLI_PRINT("Usage: %s\r\n", s_commands[i].usage);
            return;
        }

        /* 命令准入检查：若会话已失效则拒绝执行 */
        if (session_current(session, loss))
        {
            s_commands[i].handler(argc, argv);
        }
        return;
    }
    (void)CLI_PRINT("Unknown command: '%s'. Type 'help'.\r\n", argv[0]);
}

/**
 * @brief 打印欢迎横幅与命令提示符
 */
static void welcome(void)
{
    (void)CLI_PRINT("\r\nSTM32F411CEU6 FreeRTOS + USB CDC ready\r\nCPU %lu MHz; kernel %s\r\nType 'help' for commands.\r\nSTM32F411> ",
                    (unsigned long)(sys_get_clock_hz() / 1000000U), tskKERNEL_VERSION_NUMBER);
}

/**
 * @brief 批量刷新回显字符至 USB 发送队列
 */
static void echo_flush(char *echo, size_t *length)
{
    if (*length != 0U)
    {
        (void)usb_cdc_submit_session(s_output_session, echo, *length, CLI_ECHO_TIMEOUT_MS);
    }
    *length = 0U;
}

/**
 * @brief       CLI 命令行交互主任务函数
 * @note        【主循环状态机与事件驱动流程】：
 *              1. 终端连接检测：若 DTR 未就绪，任务阻塞 20ms 休眠等待；
 *              2. 会话激活与欢迎词：当上位机打开串口拉高 DTR 时，清空旧输入缓冲，绑定新会话并打印欢迎词；
 *              3. 丢字感知与提示：若检测到 rx_loss_epoch 变化，向终端输出报警提示，引导用户敲击回车重置；
 *              4. 批量字节接收：调用 usb_cdc_receive_session 每次读取最多 32 字节；
 *              5. 输入字符驱动状态机：逐字节传入 cli_input_feed()，处理回显、退格擦除、行终结或行拒绝。
 */
static void cli_task_entry(void *argument)
{
    uint32_t session = 0U, loss = 0U;
    uint8_t active = 0U;
    uint8_t bytes[32];
    char echo[96];
    (void)argument;

    cli_input_reset(&s_input);

    for (;;)
    {
        usb_cdc_rx_state_t state;
        usb_cdc_get_rx_state(&state);

        /* 1. 检测会话更迭或终端断开连接 */
        if (state.session != session || !state.terminal_ready)
        {
            session = state.session;
            loss = state.rx_loss_epoch;
            active = 0U;
            cli_input_reset(&s_input);
            if (!state.terminal_ready)
            {
                vTaskDelay(pdMS_TO_TICKS(20U));
                continue;
            }
        }

        /* 2. 终端初次上线激活：清空旧数据并打印欢迎界面 */
        if (!active)
        {
            if (!usb_cdc_discard_input(session)) continue;
            usb_cdc_get_rx_state(&state);
            if (state.session != session || !state.terminal_ready) continue;
            loss = state.rx_loss_epoch;
            s_output_session = session;
            active = 1U;
            welcome();
        }

        /* 3. 接收端发生溢出丢字时的警示处理 */
        if (state.rx_loss_epoch != loss)
        {
            loss = state.rx_loss_epoch;
            (void)usb_cdc_discard_input(session);
            cli_input_mark_loss(&s_input);
            (void)CLI_PRINT("\r\n[ERROR] RX bytes lost; finish the discarded line with Enter.\r\n");
        }

        /* 4. 从 StreamBuffer 阻塞接收数据块 */
        size_t count = 0U;
        if (usb_cdc_receive_session(session, loss, bytes, sizeof(bytes), 20U, &count) != USB_CDC_RX_DATA)
        {
            continue;
        }

        /* 5. 驱动输入状态机 */
        size_t echoed = 0U;
        for (size_t i = 0U; i < count; ++i)
        {
            cli_input_event_t event;
            if (!session_current(session, loss)) { echoed = 0U; break; }

            event = cli_input_feed(&s_input, bytes[i]);
            if (event == CLI_INPUT_ECHO)
            {
                echo[echoed++] = (char)bytes[i];
            }
            else if (event == CLI_INPUT_ERASE)
            {
                /* 终端物理擦除序列：退格 -> 空格覆盖 -> 退格 */
                echo[echoed++] = '\b';
                echo[echoed++] = ' ';
                echo[echoed++] = '\b';
            }
            else if (event == CLI_INPUT_LINE || event == CLI_INPUT_REJECT)
            {
                echo_flush(echo, &echoed);
                (void)CLI_PRINT("\r\n");
                if (event == CLI_INPUT_LINE)
                {
                    execute_line(s_input.line, session, loss);
                }
                else
                {
                    (void)CLI_PRINT("[ERROR] Line rejected: %s.\r\n",
                        s_input.reject == CLI_REJECT_LENGTH ? "more than 127 characters" :
                        s_input.reject == CLI_REJECT_RX_LOSS ? "RX data missing" : "invalid/incomplete control sequence");
                }
                cli_input_finish(&s_input);
                (void)CLI_PRINT("STM32F411> ");
            }

            if (echoed >= sizeof(echo) - 3U) echo_flush(echo, &echoed);
        }
        echo_flush(echo, &echoed);
    }
}

/**
 * @brief       创建 CLI 交互任务
 */
void task_cli_init(void)
{
    configASSERT(usb_cdc_is_initialized());
    configASSERT(xTaskCreate(cli_task_entry, "cli_shell", 1024U, NULL, 3U, NULL) == pdPASS);
}
