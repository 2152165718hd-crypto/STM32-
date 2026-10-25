#include "Hardware/SoftI2C/SoftI2C.h"
#include "SYSTEM/delay/delay.h"

#define SOFTI2C_DELAY_US 4U

static void SoftI2C_EnablePortClock(GPIO_TypeDef *port)
{
    if (port == GPIOA)
    {
        __HAL_RCC_GPIOA_CLK_ENABLE();
    }
#if defined(GPIOB)
    else if (port == GPIOB)
    {
        __HAL_RCC_GPIOB_CLK_ENABLE();
    }
#endif
}

static void SoftI2C_Scl(const SoftI2C_Bus_t *bus, GPIO_PinState level)
{
    HAL_GPIO_WritePin(bus->scl_port, bus->scl_pin, level);
}

static void SoftI2C_Sda(const SoftI2C_Bus_t *bus, GPIO_PinState level)
{
    HAL_GPIO_WritePin(bus->sda_port, bus->sda_pin, level);
}

static uint8_t SoftI2C_SdaRead(const SoftI2C_Bus_t *bus)
{
    return (HAL_GPIO_ReadPin(bus->sda_port, bus->sda_pin) == GPIO_PIN_SET) ? 1U : 0U;
}

static void SoftI2C_Start(const SoftI2C_Bus_t *bus)
{
    SoftI2C_Sda(bus, GPIO_PIN_SET);
    SoftI2C_Scl(bus, GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
    SoftI2C_Sda(bus, GPIO_PIN_RESET);
    delay_us(SOFTI2C_DELAY_US);
    SoftI2C_Scl(bus, GPIO_PIN_RESET);
    delay_us(SOFTI2C_DELAY_US);
}

static void SoftI2C_Stop(const SoftI2C_Bus_t *bus)
{
    SoftI2C_Sda(bus, GPIO_PIN_RESET);
    delay_us(SOFTI2C_DELAY_US);
    SoftI2C_Scl(bus, GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
    SoftI2C_Sda(bus, GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
}

static uint8_t SoftI2C_WriteByte(const SoftI2C_Bus_t *bus, uint8_t dat)
{
    uint8_t i;
    uint8_t ack;

    for (i = 0U; i < 8U; i++)
    {
        SoftI2C_Sda(bus, (dat & 0x80U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
        delay_us(SOFTI2C_DELAY_US);
        SoftI2C_Scl(bus, GPIO_PIN_SET);
        delay_us(SOFTI2C_DELAY_US);
        SoftI2C_Scl(bus, GPIO_PIN_RESET);
        dat <<= 1;
    }

    SoftI2C_Sda(bus, GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
    SoftI2C_Scl(bus, GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
    ack = SoftI2C_SdaRead(bus);
    SoftI2C_Scl(bus, GPIO_PIN_RESET);
    delay_us(SOFTI2C_DELAY_US);
    return (ack == 0U) ? 1U : 0U;
}

static uint8_t SoftI2C_ReadByte(const SoftI2C_Bus_t *bus, uint8_t ack)
{
    uint8_t i;
    uint8_t dat = 0U;

    SoftI2C_Sda(bus, GPIO_PIN_SET);
    for (i = 0U; i < 8U; i++)
    {
        dat <<= 1;
        SoftI2C_Scl(bus, GPIO_PIN_SET);
        delay_us(SOFTI2C_DELAY_US);
        if (SoftI2C_SdaRead(bus) != 0U)
        {
            dat |= 0x01U;
        }
        SoftI2C_Scl(bus, GPIO_PIN_RESET);
        delay_us(SOFTI2C_DELAY_US);
    }

    SoftI2C_Sda(bus, (ack != 0U) ? GPIO_PIN_RESET : GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
    SoftI2C_Scl(bus, GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
    SoftI2C_Scl(bus, GPIO_PIN_RESET);
    SoftI2C_Sda(bus, GPIO_PIN_SET);
    delay_us(SOFTI2C_DELAY_US);
    return dat;
}

static void SoftI2C_BusClear(const SoftI2C_Bus_t *bus)
{
    uint8_t i;

    SoftI2C_Sda(bus, GPIO_PIN_SET);
    for (i = 0U; i < 9U; i++)
    {
        SoftI2C_Scl(bus, GPIO_PIN_RESET);
        delay_us(SOFTI2C_DELAY_US);
        SoftI2C_Scl(bus, GPIO_PIN_SET);
        delay_us(SOFTI2C_DELAY_US);
        if (SoftI2C_SdaRead(bus) != 0U)
        {
            break;
        }
    }
    SoftI2C_Stop(bus);
}

void SoftI2C_Init(SoftI2C_Bus_t *bus)
{
    GPIO_InitTypeDef gpio = {0};

    if (bus == 0)
    {
        return;
    }

    SoftI2C_EnablePortClock(bus->scl_port);
    SoftI2C_EnablePortClock(bus->sda_port);

    gpio.Mode = GPIO_MODE_OUTPUT_OD;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;

    gpio.Pin = bus->scl_pin;
    HAL_GPIO_Init(bus->scl_port, &gpio);
    gpio.Pin = bus->sda_pin;
    HAL_GPIO_Init(bus->sda_port, &gpio);

    SoftI2C_Scl(bus, GPIO_PIN_SET);
    SoftI2C_Sda(bus, GPIO_PIN_SET);
    SoftI2C_BusClear(bus);
}

uint8_t SoftI2C_WriteReg(SoftI2C_Bus_t *bus, uint8_t dev_addr, uint8_t reg, uint8_t data)
{
    uint8_t ok;

    if (bus == 0)
    {
        return 0U;
    }

    SoftI2C_Start(bus);
    ok = SoftI2C_WriteByte(bus, dev_addr);
    ok = (uint8_t)(ok & SoftI2C_WriteByte(bus, reg));
    ok = (uint8_t)(ok & SoftI2C_WriteByte(bus, data));
    SoftI2C_Stop(bus);
    return ok;
}

uint8_t SoftI2C_ReadReg(SoftI2C_Bus_t *bus, uint8_t dev_addr, uint8_t reg, uint8_t *data)
{
    if ((bus == 0) || (data == 0))
    {
        return 0U;
    }

    return SoftI2C_ReadRegs(bus, dev_addr, reg, data, 1U);
}

uint8_t SoftI2C_ReadRegs(SoftI2C_Bus_t *bus, uint8_t dev_addr, uint8_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t ok;
    uint8_t i;

    if ((bus == 0) || (buf == 0) || (len == 0U))
    {
        return 0U;
    }

    SoftI2C_Start(bus);
    ok = SoftI2C_WriteByte(bus, dev_addr);
    ok = (uint8_t)(ok & SoftI2C_WriteByte(bus, reg));
    SoftI2C_Start(bus);
    ok = (uint8_t)(ok & SoftI2C_WriteByte(bus, (uint8_t)(dev_addr | 0x01U)));
    if (ok == 0U)
    {
        SoftI2C_Stop(bus);
        return 0U;
    }

    for (i = 0U; i < len; i++)
    {
        buf[i] = SoftI2C_ReadByte(bus, (i + 1U) < len);
    }
    SoftI2C_Stop(bus);
    return 1U;
}
