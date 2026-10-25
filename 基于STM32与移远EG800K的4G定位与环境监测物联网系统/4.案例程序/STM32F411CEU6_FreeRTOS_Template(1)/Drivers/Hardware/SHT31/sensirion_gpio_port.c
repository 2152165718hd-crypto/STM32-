/* Platform adapter for Sensirion's BSD-3-Clause GPIO bit-banging HAL. */
#include "sensirion_i2c_gpio.h"
#include "BSP/I2C/bsp_i2c.h"
void sensirion_i2c_gpio_init_pins(void)
{
    bsp_i2c_init();
}
void sensirion_i2c_gpio_release_pins(void)
{
    bsp_i2c_scl(1);
    bsp_i2c_sda(1);
}
void sensirion_i2c_gpio_SDA_in(void)
{
    bsp_i2c_sda(1);
}
void sensirion_i2c_gpio_SDA_out(void)
{
    bsp_i2c_sda(0);
}
uint8_t sensirion_i2c_gpio_SDA_read(void)
{
    return bsp_i2c_read_sda();
}
void sensirion_i2c_gpio_SCL_in(void)
{
    bsp_i2c_scl(1);
}
void sensirion_i2c_gpio_SCL_out(void)
{
    bsp_i2c_scl(0);
}
uint8_t sensirion_i2c_gpio_SCL_read(void)
{
    return bsp_i2c_read_scl();
}
void sensirion_i2c_gpio_sleep_usec(uint32_t us)
{
    bsp_i2c_delay_us(us);
}
