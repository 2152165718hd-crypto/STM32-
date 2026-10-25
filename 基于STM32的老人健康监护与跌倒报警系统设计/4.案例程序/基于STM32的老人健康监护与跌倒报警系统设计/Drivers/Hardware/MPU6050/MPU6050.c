#include "Hardware/MPU6050/MPU6050.h"
#include "Hardware/SoftI2C/SoftI2C.h"

#include <math.h>

#define MPU6050_ADDR 0xD0U
#define MPU6050_REG_SMPLRT_DIV 0x19U
#define MPU6050_REG_CONFIG 0x1AU
#define MPU6050_REG_GYRO_CONFIG 0x1BU
#define MPU6050_REG_ACCEL_CONFIG 0x1CU
#define MPU6050_REG_INT_PIN_CFG 0x37U
#define MPU6050_REG_INT_ENABLE 0x38U
#define MPU6050_REG_ACCEL_XOUT_H 0x3BU
#define MPU6050_REG_PWR_MGMT_1 0x6BU
#define MPU6050_REG_WHO_AM_I 0x75U

static SoftI2C_Bus_t s_bus;
static uint8_t s_ready = 0U;

static int16_t MPU6050_Be16(const uint8_t *p)
{
    return (int16_t)(((uint16_t)p[0] << 8) | p[1]);
}

uint8_t MPU6050_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    uint8_t id = 0U;

    s_bus.scl_port = MPU6050_SCL_PORT;
    s_bus.scl_pin = MPU6050_SCL_PIN;
    s_bus.sda_port = MPU6050_SDA_PORT;
    s_bus.sda_pin = MPU6050_SDA_PIN;
    SoftI2C_Init(&s_bus);

    __HAL_RCC_GPIOA_CLK_ENABLE();
    gpio.Pin = MPU6050_INT_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(MPU6050_INT_PORT, &gpio);

    s_ready = 0U;
    if (SoftI2C_WriteReg(&s_bus, MPU6050_ADDR, MPU6050_REG_PWR_MGMT_1, 0x00U) == 0U)
    {
        return 0U;
    }
    if (SoftI2C_ReadReg(&s_bus, MPU6050_ADDR, MPU6050_REG_WHO_AM_I, &id) == 0U)
    {
        return 0U;
    }
    if ((id != 0x68U) && (id != 0x69U) && (id != 0x70U) && (id != 0x71U) && (id != 0x98U))
    {
        return 0U;
    }

    /* 100Hz sample, 44Hz DLPF, gyro +/-2000dps, accel +/-8g for fall impact. */
    (void)SoftI2C_WriteReg(&s_bus, MPU6050_ADDR, MPU6050_REG_SMPLRT_DIV, 0x09U);
    (void)SoftI2C_WriteReg(&s_bus, MPU6050_ADDR, MPU6050_REG_CONFIG, 0x03U);
    (void)SoftI2C_WriteReg(&s_bus, MPU6050_ADDR, MPU6050_REG_GYRO_CONFIG, 0x18U);
    (void)SoftI2C_WriteReg(&s_bus, MPU6050_ADDR, MPU6050_REG_ACCEL_CONFIG, 0x10U);
    (void)SoftI2C_WriteReg(&s_bus, MPU6050_ADDR, MPU6050_REG_INT_PIN_CFG, 0x30U);
    (void)SoftI2C_WriteReg(&s_bus, MPU6050_ADDR, MPU6050_REG_INT_ENABLE, 0x01U);

    s_ready = 1U;
    return 1U;
}

uint8_t MPU6050_IsReady(void)
{
    return s_ready;
}

uint8_t MPU6050_Read(MPU6050_Data_t *data)
{
    uint8_t raw[14];

    if ((data == 0) || (s_ready == 0U))
    {
        return 0U;
    }

    if (SoftI2C_ReadRegs(&s_bus, MPU6050_ADDR, MPU6050_REG_ACCEL_XOUT_H, raw, 14U) == 0U)
    {
        return 0U;
    }

    data->ax = MPU6050_Be16(&raw[0]);
    data->ay = MPU6050_Be16(&raw[2]);
    data->az = MPU6050_Be16(&raw[4]);
    data->gx = MPU6050_Be16(&raw[8]);
    data->gy = MPU6050_Be16(&raw[10]);
    data->gz = MPU6050_Be16(&raw[12]);
    data->ax_g = (float)data->ax / MPU6050_ACCEL_LSB_PER_G;
    data->ay_g = (float)data->ay / MPU6050_ACCEL_LSB_PER_G;
    data->az_g = (float)data->az / MPU6050_ACCEL_LSB_PER_G;
    data->svm_g = sqrtf((data->ax_g * data->ax_g) + (data->ay_g * data->ay_g) + (data->az_g * data->az_g));
    return 1U;
}
