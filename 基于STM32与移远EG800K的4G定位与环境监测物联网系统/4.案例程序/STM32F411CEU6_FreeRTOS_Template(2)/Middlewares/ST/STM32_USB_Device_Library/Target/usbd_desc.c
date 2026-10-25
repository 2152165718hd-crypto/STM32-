/**
 ******************************************************************************
 * @file    usbd_desc.c
 * @brief   USB CDC 虚拟串口设备描述符实现
 *          - 标准设备描述符 (Device Descriptor)
 *          - 语言 ID、厂商、产品、序列号、配置与接口字符串描述符
 *          - 基于 STM32F411 96 位芯片硬件唯一 UID 动态生成 USB 设备序列号
 ******************************************************************************
 */

#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_conf.h"

/**
 * @brief USB 厂商与产品 ID 定义
 *        VID: 0x0483 (STMicroelectronics 意法半导体)
 *        PID: 0x5740 (Virtual COM Port 虚拟串口)
 */
#define USBD_VID                      0x0483
#define USBD_PID                      0x5740
#define USBD_LANGID_STRING            0x409                     /*!< 英语 (美式 0x0409) */
#define USBD_MANUFACTURER_STRING      "WeAct Studio"            /*!< 厂商描述字符串 */
#define USBD_PRODUCT_FS_STRING        "STM32F411 Virtual COM Port" /*!< 产品描述字符串 */
#define USBD_CONFIGURATION_FS_STRING  "VCP Config"              /*!< 配置描述字符串 */
#define USBD_INTERFACE_FS_STRING      "VCP Interface"           /*!< 接口描述字符串 */

/* 前向声明获取各描述符的内部函数 */
uint8_t *USBD_VCP_DeviceDescriptor(USBD_SpeedTypeDef speed, uint16_t *length);
uint8_t *USBD_VCP_LangIDStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length);
uint8_t *USBD_VCP_ManufacturerStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length);
uint8_t *USBD_VCP_ProductStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length);
uint8_t *USBD_VCP_SerialStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length);
uint8_t *USBD_VCP_ConfigStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length);
uint8_t *USBD_VCP_InterfaceStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length);

/**
 * @brief 虚拟串口描述符导出结构体
 */
USBD_DescriptorsTypeDef VCP_Desc = {
    USBD_VCP_DeviceDescriptor,
    USBD_VCP_LangIDStrDescriptor,
    USBD_VCP_ManufacturerStrDescriptor,
    USBD_VCP_ProductStrDescriptor,
    USBD_VCP_SerialStrDescriptor,
    USBD_VCP_ConfigStrDescriptor,
    USBD_VCP_InterfaceStrDescriptor,
};

/**
 * @brief USB 2.0 标准设备描述符 (18 字节)
 */
__ALIGN_BEGIN uint8_t USBD_DeviceDesc[USB_LEN_DEV_DESC] __ALIGN_END = {
    0x12,                       /* bLength: 描述符长度 18 字节 */
    USB_DESC_TYPE_DEVICE,       /* bDescriptorType: 设备描述符类型 (0x01) */
    0x00, 0x02,                 /* bcdUSB: USB 2.00 规范 */
    0x02,                       /* bDeviceClass: 通信设备类 (CDC: 0x02) */
    0x02,                       /* bDeviceSubClass: 子类 */
    0x00,                       /* bDeviceProtocol: 协议代码 */
    USB_MAX_EP0_SIZE,           /* bMaxPacketSize: 控制端点 EP0 最大包长 (64 字节) */
    LOBYTE(USBD_VID), HIBYTE(USBD_VID), /* idVendor: 厂商 ID (0x0483) */
    LOBYTE(USBD_PID), HIBYTE(USBD_PID), /* idProduct: 产品 ID (0x5740) */
    0x00, 0x02,                 /* bcdDevice: 设备版本号 2.00 */
    USBD_IDX_MFC_STR,           /* iManufacturer: 厂商字符串索引 (1) */
    USBD_IDX_PRODUCT_STR,       /* iProduct: 产品字符串索引 (2) */
    USBD_IDX_SERIAL_STR,        /* iSerialNumber: 序列号字符串索引 (3) */
    USBD_MAX_NUM_CONFIGURATION  /* bNumConfigurations: 支持的配置数量 (1) */
};

/**
 * @brief USB 语言标识符描述符
 */
__ALIGN_BEGIN uint8_t USBD_LangIDDesc[USB_LEN_LANGID_STR_DESC] __ALIGN_END = {
    USB_LEN_LANGID_STR_DESC,
    USB_DESC_TYPE_STRING,
    LOBYTE(USBD_LANGID_STRING),
    HIBYTE(USBD_LANGID_STRING),
};

/**
 * @brief 动态 USB 设备硬件唯一序列号字符串缓冲区 (Unicode 编码)
 */
__ALIGN_BEGIN uint8_t USBD_StringSerial[USB_SIZ_STRING_SERIAL] __ALIGN_END = {
    USB_SIZ_STRING_SERIAL,
    USB_DESC_TYPE_STRING,
};

/**
 * @brief 通用字符串描述符输出缓冲区
 */
__ALIGN_BEGIN uint8_t USBD_StrDesc[USBD_MAX_STR_DESC_SIZ] __ALIGN_END;

/**
 * @brief       将 32 位整型数值转换为 16 进制 Unicode 宽字符字符串
 * @param[in]   value: 待转换的 32 位整型数值
 * @param[out]  pbuf: 存放转换结果的字符缓冲区首地址
 * @param[in]   len: 待转换的 16 进制半字节 (Nibble) 数量
 * @note        【Unicode 转换算法】：
 *              每次提取 value 的高 4 位 (>> 28)，根据其数值是否大于等于 10 分别转换为
 *              ASCII 字符 '0'~'9' 或 'A'~'F'。随后将其存入低字节，高字节置 0，
 *              生成标准的 UTF-16LE 双字节 Unicode 字符格式。
 */
static void IntToUnicode(uint32_t value, uint8_t *pbuf, uint8_t len)
{
    uint8_t idx = 0;
    for (idx = 0; idx < len; idx++)
    {
        if (((value >> 28)) < 0xA)
        {
            pbuf[2 * idx] = (value >> 28) + '0';
        }
        else
        {
            pbuf[2 * idx] = (value >> 28) + 'A' - 10;
        }
        value = value << 4;
        pbuf[2 * idx + 1] = 0; /* UTF-16LE 高位填充 0 */
    }
}

/**
 * @brief       读取 STM32F411 芯片 96 位硬件唯一 UID 并生成 USB 唯一序列号
 * @retval      无
 * @note        【算法思路与设备序列号唯一性保障】：
 *              1. 在同一台 PC 电脑上同时插入多块单片机核心板时，若所有板子的 USB 序列号相同，
 *                 Windows 操作系统会出现驱动冲突或无法分配独立的 COM 端口号；
 *              2. 算法从 STM32F411 芯片只读系统存储区 (UID_BASE: 0x1FFF7A10) 读取出厂时
 *                 硬件烧录的 96 位 (12 字节) 唯一晶圆物理序列号 (UID0, UID1, UID2)；
 *              3. 将 UID 字段进行哈希叠加，并通过 IntToUnicode() 转换为 12 字符的 Unicode 字符串，
 *                 确保每块核心板在电脑上都有唯一且永久不变的硬件身份标识，自动绑定专属 COM 口。
 */
static void Get_SerialNum(void)
{
    uint32_t deviceserial0, deviceserial1, deviceserial2;

    /* 读取 STM32F411 内部 96 位硬件唯一设备 UID */
    deviceserial0 = *(uint32_t *)(UID_BASE);
    deviceserial1 = *(uint32_t *)(UID_BASE + 4);
    deviceserial2 = *(uint32_t *)(UID_BASE + 8);

    deviceserial0 += deviceserial2;

    if (deviceserial0 != 0)
    {
        IntToUnicode(deviceserial0, &USBD_StringSerial[2], 8);
        IntToUnicode(deviceserial1, &USBD_StringSerial[18], 4);
    }
}

/**
 * @brief  获取设备描述符
 */
uint8_t *USBD_VCP_DeviceDescriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    *length = sizeof(USBD_DeviceDesc);
    return USBD_DeviceDesc;
}

/**
 * @brief  获取语言 ID 描述符
 */
uint8_t *USBD_VCP_LangIDStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    *length = sizeof(USBD_LangIDDesc);
    return USBD_LangIDDesc;
}

/**
 * @brief  获取产品名称字符串描述符
 */
uint8_t *USBD_VCP_ProductStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)USBD_PRODUCT_FS_STRING, USBD_StrDesc, length);
    return USBD_StrDesc;
}

/**
 * @brief  获取厂商名称字符串描述符
 */
uint8_t *USBD_VCP_ManufacturerStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)USBD_MANUFACTURER_STRING, USBD_StrDesc, length);
    return USBD_StrDesc;
}

/**
 * @brief  获取基于硬件 UID 生成的设备唯一序列号字符串描述符
 */
uint8_t *USBD_VCP_SerialStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    *length = USB_SIZ_STRING_SERIAL;
    Get_SerialNum();
    return USBD_StringSerial;
}

/**
 * @brief  获取配置字符串描述符
 */
uint8_t *USBD_VCP_ConfigStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)USBD_CONFIGURATION_FS_STRING, USBD_StrDesc, length);
    return USBD_StrDesc;
}

/**
 * @brief  获取接口字符串描述符
 */
uint8_t *USBD_VCP_InterfaceStrDescriptor(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)USBD_INTERFACE_FS_STRING, USBD_StrDesc, length);
    return USBD_StrDesc;
}
