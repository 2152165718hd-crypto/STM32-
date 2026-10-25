#ifndef __GPS_H
#define __GPS_H

#include "stm32f1xx_hal.h"
#include <stdint.h>

#define GPS_UART USART3
#define GPS_UART_IRQn USART3_IRQn
#define GPS_BAUD 9600U
#define GPS_TX_PIN GPIO_PIN_10
#define GPS_TX_PORT GPIOB
#define GPS_RX_PIN GPIO_PIN_11
#define GPS_RX_PORT GPIOB

#define GPS_VALUE_UNKNOWN 0xFFU

typedef enum
{
    GPS_FIX_NONE = 0,
    GPS_FIX_UNKNOWN,
    GPS_FIX_2D,
    GPS_FIX_3D
} GPS_FixType_t;

typedef enum
{
    GPS_ANT_UNKNOWN = 0,
    GPS_ANT_OK,
    GPS_ANT_OPEN,
    GPS_ANT_SHORT
} GPS_AntennaStatus_t;

typedef struct
{
    uint8_t link_up;
    uint8_t fix_valid;
    uint8_t has_position;
    GPS_FixType_t fix_type;
    uint8_t fix_quality;
    uint8_t beijing_time_valid;
    char beijing_time[9];
    char latitude[16];
    char longitude[16];
    uint8_t altitude_valid;
    int32_t altitude_dm;
    uint8_t sats_used;
    uint8_t sats_view;
    uint8_t gps_used;
    uint8_t gps_view;
    uint8_t bds_used;
    uint8_t bds_view;
    uint8_t max_cno;
    GPS_AntennaStatus_t antenna;
    char last_sentence[7];
    uint32_t rmc_count;
    uint32_t nmea_count;
    uint32_t checksum_error_count;
    uint32_t frame_error_count;
    uint32_t ring_overflow_count;
    uint32_t uart_ore_count;
    uint32_t uart_fe_count;
    uint32_t uart_ne_count;
    uint32_t uart_pe_count;
} GPS_Status_t;

void GPS_Init(void);
void GPS_Process(void);
const GPS_Status_t *GPS_GetStatus(void);

#endif
