#include "Common/sensor_format.h"
#include "Common/text_format.h"
void Sensor_FormatValue(char *out,uint16_t size,SensorId id,int32_t v)
{
    uint32_t n=v<0?0U-(uint32_t)v:(uint32_t)v;
    if(id==SENSOR_PARTICLE) (void)Text_Format(out,size,"%ld",(long)v);
    else (void)Text_Format(out,size,"%s%lu.%02lu",v<0?"-":"",(unsigned long)(n/100),(unsigned long)(n%100));
}
