/* Shared integer formatter with zero padding and bounded string output.
 * Unsupported specifiers stop without reading args. */
#include "Common/text_format.h"
typedef struct { char *text; uint16_t size,length; } TextBuffer;
static void Put(TextBuffer *b,char c) { if(b->length+1<b->size) b->text[b->length]=c; b->length++; }
static void Unsigned(TextBuffer *b,uint32_t value,uint8_t base,uint8_t width,uint8_t upper)
{
    char digits[10]; uint8_t n=0;
    const char *hex=upper?"0123456789ABCDEF":"0123456789abcdef";
    do { digits[n++]=hex[value%base]; value/=base; } while(value);
    while(width>n) { Put(b,'0'); width--; }
    while(n) Put(b,digits[--n]);
}
uint16_t Text_VFormat(char *out,uint16_t size,const char *fmt,va_list args)
{
    TextBuffer b={out,size,0};
    if(!out || !size || !fmt) return 0;
    while(*fmt) {
        uint8_t width=0,long_value=0; char spec;
        if(*fmt!='%') { Put(&b,*fmt++); continue; } fmt++;
        if(*fmt=='0') { fmt++; while(*fmt>='0' && *fmt<='9') { width=(uint8_t)(width*10+*fmt++-'0'); if(width>10) width=10; } }
        if(*fmt=='l') { long_value=1; fmt++; }
        spec=*fmt; if(!spec) break; fmt++;
        if(spec=='s') { const char *s=va_arg(args,const char *); if(!s) s=""; while(*s) Put(&b,*s++); }
        else if(spec=='d' || spec=='i') {
            int32_t v=long_value?(int32_t)va_arg(args,long):(int32_t)va_arg(args,int); uint32_t n=(uint32_t)v;
            if(v<0) { Put(&b,'-'); n=0U-n; if(width) width--; } Unsigned(&b,n,10,width,0);
        } else if(spec=='u' || spec=='x' || spec=='X') {
            uint32_t n=long_value?(uint32_t)va_arg(args,unsigned long):(uint32_t)va_arg(args,unsigned int);
            Unsigned(&b,n,(uint8_t)(spec=='u'?10:16),width,(uint8_t)(spec=='X'));
        } else if(spec=='c') Put(&b,(char)va_arg(args,int));
        else if(spec=='%') Put(&b,'%');
        else { Put(&b,'?'); break; }
    }
    out[b.length<size?b.length:size-1]=0; return b.length;
}
uint16_t Text_Format(char *out,uint16_t size,const char *fmt,...)
{ uint16_t n; va_list args; va_start(args,fmt); n=Text_VFormat(out,size,fmt,args); va_end(args); return n; }
