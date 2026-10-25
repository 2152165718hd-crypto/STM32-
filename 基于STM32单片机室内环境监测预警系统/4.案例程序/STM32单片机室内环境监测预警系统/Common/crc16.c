#include "Common/crc16.h"
uint16_t Crc16_Calculate(const uint8_t *data,uint16_t len)
{
    uint16_t crc=0xFFFFU; uint8_t bit;
    while(len--) { crc^=(uint16_t)(*data++)<<8; for(bit=0;bit<8;bit++) crc=(uint16_t)((crc&0x8000)?(crc<<1)^0x1021:crc<<1); }
    return crc;
}
