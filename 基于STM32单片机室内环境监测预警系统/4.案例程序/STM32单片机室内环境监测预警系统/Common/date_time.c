#include "Common/date_time.h"
uint8_t Date_DaysInMonth(uint16_t y,uint8_t m)
{
    static const uint8_t days[12]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(m<1 || m>12) return 0;
    return (uint8_t)(days[m-1]+(m==2 && (y%4==0) && (y%100!=0 || y%400==0)));
}
uint8_t Date_Valid(const DateTime *d)
{
    return (uint8_t)(d && d->year>=2000 && d->year<=2099 && d->month>=1 && d->month<=12 &&
        d->day>=1 && d->day<=Date_DaysInMonth(d->year,d->month) && d->hour<24 &&
        d->minute<60 && d->second<60 && d->weekday<7);
}
uint32_t Date_ToUtc(const DateTime *d)
{
    uint32_t days=10957; uint16_t y; uint8_t m;
    if(!Date_Valid(d)) return 0;
    for(y=2000;y<d->year;y++) days+=(uint32_t)(365+(y%4==0));
    for(m=1;m<d->month;m++) days+=Date_DaysInMonth(d->year,m);
    return (days+d->day-1)*86400UL+d->hour*3600UL+d->minute*60UL+d->second-28800UL;
}
void Date_FromUtc(uint32_t utc,DateTime *d)
{
    uint32_t local=utc+28800UL, days=local/86400UL;
    uint16_t y=1970; uint8_t m=1; uint32_t span;
    d->weekday=(uint8_t)((days+4)%7); local%=86400UL;
    d->hour=(uint8_t)(local/3600); d->minute=(uint8_t)(local/60%60); d->second=(uint8_t)(local%60);
    while(days >= (span=(uint32_t)(365+(y%4==0 && (y%100!=0 || y%400==0))))) { days-=span; y++; }
    while(days>=Date_DaysInMonth(y,m)) { days-=Date_DaysInMonth(y,m); m++; }
    d->year=y; d->month=m; d->day=(uint8_t)(days+1);
}
