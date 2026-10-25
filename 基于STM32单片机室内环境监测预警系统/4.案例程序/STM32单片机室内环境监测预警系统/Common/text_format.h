#ifndef TEXT_FORMAT_H
#define TEXT_FORMAT_H
#include <stdint.h>
#include <stdarg.h>
uint16_t Text_VFormat(char *out,uint16_t capacity,const char *format,va_list args);
uint16_t Text_Format(char *out,uint16_t capacity,const char *format,...);
#endif
