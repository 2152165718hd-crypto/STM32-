/* Runs production C modules compiled by AC5. Only hardware and RTOS are mocked. */
#include "Hardware/EG800K/eg800k.h"
#include "Hardware/EG800K/gnss.h"
#include "Hardware/SHT31/sht31.h"
#include "sensirion_i2c.h"
#include "sensirion_i2c_hal.h"
#include "sensirion_common.h"
#include "config/config_store.h"
#include "iot/iot_state.h"
#include "iot_support/iot_util.h"
#include "onenet/onenet.h"
#include "modem/modem_service.h"
#include "location/location_modem.h"
#include "console/console.h"
#include "ui/key_input.h"
#include "ui/ui_renderer.h"
#include "Hardware/ST7735/TFT_ST7735.h"
#include "Hardware/ST7735/TFT_Chinese.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "queue.h"
#include "event_groups.h"
#include <stdio.h>
#include <string.h>

volatile uint32_t test_counts[13],test_failed,test_failures[128][2],test_suite;
static uint32_t tick;
void test_assert(int value,unsigned line) {test_counts[test_suite]++;if(!value) {if(test_failed<128) {test_failures[test_failed][0]=test_suite;test_failures[test_failed][1]=line;}test_failed++;}}
#define CHECK(x) test_assert(!!(x),__LINE__)
TickType_t xTaskGetTickCount(void) {return tick;}
static unsigned q_depth,q_size,q_head,q_tail,q_count;static uint8_t *q_data;static uint32_t event_bits;
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *m) {return m;}
int xSemaphoreTake(SemaphoreHandle_t m,TickType_t timeout) {(void)m;(void)timeout;return 1;}
int xSemaphoreGive(SemaphoreHandle_t m) {(void)m;return 1;}
QueueHandle_t xQueueCreateStatic(unsigned depth,unsigned size,uint8_t *data,StaticQueue_t *m) {q_depth=depth;q_size=size;q_data=data;q_head=q_tail=q_count=0;return m;}
int xQueueSend(QueueHandle_t q,const void *item,TickType_t timeout) {(void)q;(void)timeout;if(q_count==q_depth) return 0;memcpy(q_data+q_head*q_size,item,q_size);q_head=(q_head+1)%q_depth;q_count++;return 1;}
int xQueueReceive(QueueHandle_t q,void *item,TickType_t timeout) {(void)q;(void)timeout;if(!q_count) return 0;memcpy(item,q_data+q_tail*q_size,q_size);q_tail=(q_tail+1)%q_depth;q_count--;return 1;}
EventGroupHandle_t xEventGroupCreateStatic(StaticEventGroup_t *m) {event_bits=0;return m;}
uint32_t xEventGroupSetBits(EventGroupHandle_t g,uint32_t b) {(void)g;return event_bits|=b;}
uint32_t xEventGroupClearBits(EventGroupHandle_t g,uint32_t b) {uint32_t old=event_bits;(void)g;event_bits&=~b;return old;}
uint32_t xEventGroupGetBits(EventGroupHandle_t g) {(void)g;return event_bits;}
console_status_t console_printf(const char *fmt,...) {(void)fmt;return CONSOLE_ACCEPTED;}
console_status_t console_printf_session(uint32_t session,const char *fmt,...) {(void)session;(void)fmt;return CONSOLE_ACCEPTED;}

static uint8_t flash[2*IOT_CONFIG_BANK_SIZE];static int write_budget=-1,erase_failure;static unsigned writes,erases;
void bsp_storage_read(uint32_t address,void *data,size_t size) {memcpy(data,flash+address-IOT_CONFIG_BANK0,size);}
int bsp_storage_write(uint32_t address,const void *data,size_t size) {
    const uint32_t *p=data;uint32_t *out=(uint32_t *)(flash+address-IOT_CONFIG_BANK0);
    for(size_t i=0;i<size/4;i++) {if(p[i]==0xFFFFFFFFUL) continue;if(!write_budget) return 0;if(write_budget>0) write_budget--;
        if((out[i]&p[i])!=p[i]) return 0;out[i]&=p[i];writes++;}return 1;
}
int bsp_storage_erase(unsigned bank) {erases++;if(erase_failure) {memset(flash+bank*IOT_CONFIG_BANK_SIZE,0xFF,64);return 0;}memset(flash+bank*IOT_CONFIG_BANK_SIZE,0xFF,IOT_CONFIG_BANK_SIZE);return 1;}
static void clear_flash(void) {memset(flash,0xFF,sizeof(flash));write_budget=-1;erase_failure=0;writes=erases=0;}

static const char *fix_line="+QGPSLOC: 165959.000,31.2304167,121.4737010,0.9,12.34,3,90.00,36.00,19.44,021026,12";
static int snapshot_fix(iot_snapshot_t *s) {
    eg_gnss_fix_t fix={0};int ok=gnss_parse_qgpsloc(fix_line,&fix);s->latitude_e7=fix.latitude_e7;s->longitude_e7=fix.longitude_e7;
    s->altitude_cm=fix.altitude_cm;s->speed_cms=fix.speed_cms;memcpy(s->utc_time,fix.utc_time,sizeof(s->utc_time));s->gnss_valid=(uint8_t)ok;
    s->location.latitude_e7=fix.latitude_e7;s->location.longitude_e7=fix.longitude_e7;s->location.valid=1;s->location.source=LOC_GNSS;
    s->location.accuracy_m=10;s->location.accuracy_estimated=1;s->location.ttl_ms=5000;memcpy(s->location.sampled_at,fix.utc_time,21);
    s->gnss_status.used=12;s->gnss_status.visible=21;s->gnss_status.hdop_centi=90;s->gnss_status.cn0=42;s->gnss_status.phase=2;return ok;
}
static void utilities(void) {
    char out[32];uint32_t u;int32_t v;
    CHECK(iot_crc32("123456789",9)==0xCBF43926UL);
    CHECK(iot_parse_uint("4294967295",10,&u) && u==0xFFFFFFFFUL);CHECK(!iot_parse_uint("4294967296",10,&u));
    CHECK(!iot_parse_uint("05",2,&u));CHECK(!iot_parse_uint("-5",2,&u));CHECK(!iot_parse_uint("",0,&u));
    CHECK(iot_parse_fixed("-2147483648",11,0,&v) && v==(-2147483647-1));CHECK(!iot_parse_fixed("2147483648",10,0,&v));
    CHECK(iot_parse_fixed("-0.125",6,3,&v) && v==-125);CHECK(iot_format_fixed(out,sizeof(out),v,3) && !strcmp(out,"-0.125"));
    CHECK(!iot_parse_fixed("1.2.3",5,3,&v));CHECK(!iot_format_fixed(out,3,12345,2));
    CHECK(iot_due(5,0xFFFFFFF0UL));CHECK(!iot_due(0xFFFFFFF0UL,5));
    CHECK(iot_utc_to_beijing("2024-02-29T20:00:00Z",out,sizeof(out)) && !strcmp(out,"2024-03-01 04:00:00"));
    CHECK(iot_utc_to_beijing("2026-12-31T23:59:59Z",out,sizeof(out)) && !strcmp(out,"2027-01-01 07:59:59"));
    CHECK(!iot_utc_to_beijing("2025-02-29T00:00:00Z",out,sizeof(out)));CHECK(!iot_utc_to_beijing("2026-00-01T00:00:00Z",out,sizeof(out)));
    CHECK(!iot_utc_to_beijing("2026-10-02T+1:00:00Z",out,sizeof(out)));
}
static void gnss_tests(void) {
    eg_gnss_fix_t s={0};
    CHECK(gnss_parse_qgpsloc(fix_line,&s));CHECK(s.latitude_e7==312304167 && s.longitude_e7==1214737010);
    CHECK(s.altitude_cm==1234 && s.speed_cms==1000 && !strcmp(s.utc_time,"2026-10-02T16:59:59Z"));
    /* Actual EG800KCNGCR07A06M04 response: empty low-speed COG and padded nsat. */
    CHECK(gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,3.34,123.5,3,,0.325,0.178,061026,09",&s));
    CHECK(s.gnss_valid && s.fix_type==3 && s.satellites==9 && s.hdop_centi==334);
    CHECK(s.latitude_e7==281679700 && s.longitude_e7==1136147900 && s.altitude_cm==12350 && s.speed_cms==9);
    CHECK(!strcmp(s.utc_time,"2026-10-06T06:40:12Z"));
    CHECK(gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,,0.0,0.0,061026,26",&s));
    CHECK(s.satellites==26 && s.speed_cms==0);
    CHECK(gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,90,0.0,0.0,061026,08",&s));
    CHECK(s.satellites==8);
    CHECK(!gnss_parse_qgpsloc(NULL,&s));CHECK(!gnss_parse_qgpsloc(fix_line,NULL));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,,113.61479,0.55,123.5,3,,0,0,061026,26",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,,,0,061026,26",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,361,0,0,061026,26",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,bad,0,0,061026,26",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,,0,0,061026,00",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,,0,0,061026,+9",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,,0,0,061026,9x",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 064012.00,28.16797,113.61479,0.55,123.5,3,,0,0,061026,100",&s));
    CHECK(gnss_parse_qgpsloc("+QGPSLOC: 000000,-33.8688000,-151.2093000,1.0,-12.34,2,0.0,0.0,0.0,290224,7",&s));
    CHECK(s.latitude_e7==-338688000 && s.longitude_e7==-1512093000 && s.altitude_cm==-1234);
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 000000,91,181,1,0,3,0,0,0,021026,12",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 000000,31,121,1,0,1,0,0,0,021026,12",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 000000,31,121,1,0,3,0,-1,0,021026,12",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 256099,31,121,1,0,3,0,0,0,021026,12",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 000000xxx,31,121,1,0,3,0,0,0,021026,12",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 000000,31,121,1,0,3,0,0,0,290225,12",&s));
    CHECK(!gnss_parse_qgpsloc("+QGPSLOC: 000000,31,121,1,0,3,0,0,0,021026,12,extra",&s));
}
char serialized_post[IOT_PAYLOAD_SIZE];
static void json_tests(void) {
    char id[128],reply[256];uint32_t v=0,x=0,y=0;iot_snapshot_t s={0};
    const char *valid="{\"id\":\"quote\\\"slash\\\\\",\"version\":\"1.0\",\"params\":{\"report_interval\":5}}";
    CHECK(onenet_parse_set(valid,strlen(valid),id,sizeof(id),&v)==200 && v==5);
    CHECK(onenet_make_set_reply(reply,sizeof(reply),id,200));
    CHECK(onenet_parse_set("{\"id\":1,\"params\":{\"report_interval\":3600}}",42,id,sizeof(id),&v)==200 && v==3600);
    const char *fast="{\"id\":1,\"params\":{\"report_interval\":1}}";
    CHECK(onenet_parse_set(fast,strlen(fast),id,sizeof(id),&v)==200 && v==1);
    const char *bad[]={"{\"id\":1,\"params\":{\"report_interval\":0}}","{\"id\":1,\"params\":{\"report_interval\":3601}}",
        "{\"id\":1,\"params\":{\"report_interval\":\"10\"}}","{\"id\":1,\"params\":{\"report_interval\":10.0}}",
        "{\"id\":1,\"id\":2,\"params\":{\"report_interval\":10}}","{\"id\":1,\"params\":{\"report_interval\":10,\"report_interval\":20}}",
        "{\"id\":1,\"params\":{\"report_interval\":10,}}","{\"id\":1,\"params\":{\"report_interval\":10},}",
        "{\"id\":1 \"params\":{\"report_interval\":10}}","{\"id\":1,\"params\":{\"report_interval\":010}}",
        "{\"id\":1,\"params\":{\"report_interval\":10},\"x\":truefalse}","{\"id\":1,\"params\":{\"report_interval\":10}}{}",
        "{\"id\":\"raw\nline\",\"params\":{\"report_interval\":10}}","{\"params\":{\"report_interval\":10}}",
        "{\"id\":1,\"params\":{\"temperature\":10}}","{\"id\":1,\"params\":{\"report_interval\":10,\"humidity\":2}}"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++) CHECK(onenet_parse_set(bad[i],strlen(bad[i]),id,sizeof(id),&v)==400);
    const char *response="{\"id\":\"123\",\"code\":200,\"msg\":\"success\"}";
    CHECK(onenet_parse_reply(response,strlen(response),&x,&y) && x==123 && y==200);
    CHECK(!onenet_parse_reply("{\"id\":1,\"code\":200,\"code\":500}",30,&x,&y));
    s.report_interval=10;s.csq=99;CHECK(onenet_make_post(serialized_post,sizeof(serialized_post),7,&s));
    CHECK(strstr(serialized_post,"\"gnss_valid\":{\"value\":false}") && !strstr(serialized_post,"\"latitude\":{\"value\"") && !strstr(serialized_post,"\"temperature\""));
    CHECK(strstr(serialized_post,"\"location\":{\"value\"") && strstr(serialized_post,"\"valid\":false"));
    CHECK(strstr(serialized_post,"\"sensor_valid\":{\"value\":false}") && strstr(serialized_post,"\"mqtt_connected\":{\"value\":false}") && strstr(serialized_post,"\"network_registered\":{\"value\":false}"));
    CHECK(snapshot_fix(&s));s.sensor_valid=1;s.temperature_milli=-125;s.humidity_milli=50123;s.mqtt_connected=s.network_registered=1;
    CHECK(onenet_make_post(serialized_post,sizeof(serialized_post),8,&s));CHECK(strstr(serialized_post,"\"temperature\":{\"value\":-0.13}") && strstr(serialized_post,"\"humidity\":{\"value\":50.12}") && strstr(serialized_post,"121.4737010"));
    CHECK(strstr(serialized_post,"\"sensor_valid\":{\"value\":true}") && strstr(serialized_post,"\"gnss_valid\":{\"value\":true}") && strstr(serialized_post,"\"mqtt_connected\":{\"value\":true}") && strstr(serialized_post,"\"network_registered\":{\"value\":true}"));
    CHECK(!onenet_make_post(reply,10,8,&s));
    const int32_t readings[]={-5,-4,4,5,25344,25345};
    const char *rounded[]={"-0.01","0.00","0.00","0.01","25.34","25.35"};
    for(unsigned i=0;i<sizeof(readings)/sizeof(readings[0]);i++) {
        s.temperature_milli=readings[i];CHECK(onenet_make_post(serialized_post,sizeof(serialized_post),9,&s));
        snprintf(reply,sizeof(reply),"\"temperature\":{\"value\":%s}",rounded[i]);CHECK(strstr(serialized_post,reply));
    }
}
static unsigned lines,receives;static char last_line[2048];
static int send_accept(const void *p,size_t n) {(void)p;(void)n;return 1;}
static int send_reject(const void *p,size_t n) {(void)p;(void)n;return 0;}
static void record_line(const char *line,size_t n,void *u) {char topic[192];const char *json;size_t size;(void)u;lines++;memcpy(last_line,line,n+1);if(eg800k_recv(line,topic,sizeof(topic),&json,&size)) receives++;}
static void feed(eg800k_t *at,const char *text) {eg800k_feed(at,(const uint8_t *)text,strlen(text));}
static void at_tests(void) {
    eg800k_t m;char cmd[512],topic[192];const char *json;size_t n;
    const char *urc="\r\n+QMTRECV: 0,3,\"topic\",{\n\"id\":1,\"params\":{\"report_interval\":10},\"x\":\"}\\\"{\"}\r\n";
    for(size_t split=0;split<=strlen(urc);split++) {eg800k_init(&m,send_accept,record_line,NULL);lines=receives=0;
        eg800k_feed(&m,(const uint8_t *)urc,split);eg800k_feed(&m,(const uint8_t *)urc+split,strlen(urc)-split);CHECK(receives==1);}
    eg800k_init(&m,send_accept,record_line,NULL);CHECK(eg800k_begin(&m,"AT",EG_EXPECT_OK,0,0,100));feed(&m,"\r\n+CSQ: 15,99\r\nO");CHECK(m.result==EG_BUSY);feed(&m,"K\r\n");CHECK(m.result==EG_SUCCESS);
    CHECK(eg800k_begin(&m,"AT+QMTOPEN",EG_EXPECT_OPEN,0,10,100));feed(&m,"+QMTOPEN: 0,0\r\n");CHECK(m.result==EG_BUSY);
    feed(&m,"OK\r\n+QMTOPEN: 1,0\r\n");CHECK(m.result==EG_BUSY);feed(&m,"+QMTOPEN: 0,0\r\n");CHECK(m.result==EG_SUCCESS);
    CHECK(eg800k_begin(&m,"AT+QMTSUB",EG_EXPECT_SUB,123,10,100));feed(&m,"OK\r\n+QMTSUB: 0,122,0,1\r\n");CHECK(m.result==EG_BUSY);feed(&m,"+QMTSUB: 0,123,0,1\r\n");CHECK(m.result==EG_SUCCESS);
    CHECK(eg800k_begin(&m,"AT+QMTPUBEX",EG_EXPECT_PROMPT,0,10,100));feed(&m,"\r\n> ");CHECK(m.result==EG_PROMPT);
    eg800k_wait(&m,EG_EXPECT_PUBLISH,125,10,100);feed(&m,"\r\nOK\r\n+QMTPUBEX: 0,124,0\r\n");CHECK(m.result==EG_BUSY);feed(&m,"+QMTPUBEX: 0,125,0\r\n");CHECK(m.result==EG_SUCCESS);
    CHECK(eg800k_begin(&m,"AT",EG_EXPECT_OK,0,0xFFFFFFF0UL,30));eg800k_tick(&m,10);CHECK(m.result==EG_BUSY);eg800k_tick(&m,14);CHECK(m.result==EG_TIMEOUT);
    CHECK(eg800k_begin(&m,"AT",EG_EXPECT_OK,0,0,100));for(unsigned i=0;i<IOT_AT_LINE_SIZE+20;i++) feed(&m,"x");feed(&m,"\n");CHECK(m.result==EG_ERROR && m.malformed_lines==1);
    eg800k_cancel(&m);CHECK(eg800k_begin(&m,"AT",EG_EXPECT_OK,0,0,100));feed(&m,"OK\r\n");CHECK(m.result==EG_SUCCESS);
    CHECK(eg800k_recv("+QMTRECV: 0,1,\"topic\",8,{\"id\":1}",topic,sizeof(topic),&json,&n) && n==8);
    CHECK(!eg800k_recv("+QMTRECV: 0,1,\"topic\",9,{\"id\":1}",topic,sizeof(topic),&json,&n));
    CHECK(eg800k_mqtt_publish(cmd,sizeof(cmd),"topic",123,500,1) && strstr(cmd,"500"));CHECK(!eg800k_mqtt_connect(cmd,10,"a","b","c"));
    CHECK(eg800k_debug_allowed("AT+CSQ"));CHECK(!eg800k_debug_allowed("AT+QMTCONN?"));CHECK(!eg800k_debug_allowed("AT+QMTCONN=0,\"x\""));
    CHECK(eg800k_debug_allowed("AT+CFUN?"));CHECK(eg800k_debug_allowed("AT+COPS?"));CHECK(eg800k_debug_allowed("AT+CGATT?"));
    CHECK(!eg800k_debug_allowed("AT+CFUN=0"));CHECK(!eg800k_debug_allowed("AT+COPS=2"));
    eg800k_init(&m,send_reject,record_line,NULL);CHECK(eg800k_begin(&m,"AT",EG_EXPECT_OK,0,0,100) && m.result==EG_ERROR);
    eg800k_init(&m,send_accept,record_line,NULL);eg800k_wait(&m,EG_EXPECT_NTP,0,0,100);
    feed(&m,"OK\r\n+QHTTPGET: 0,200,100\r\n");CHECK(m.result==EG_BUSY);
    feed(&m,"+QNTP: 0,\"26/10/03,16:40:00+00\"\r\n");CHECK(m.result==EG_SUCCESS);
    eg800k_wait(&m,EG_EXPECT_NTP,0,0,100);feed(&m,"+QNTP: 563\r\n");CHECK(m.result==EG_ERROR);
}
static void configuration(void) {
    uint32_t interval,sequence;
    clear_flash();config_store_load(&interval,&sequence);CHECK(interval==2 && sequence==0);
    CHECK(!config_store_save(0,&sequence) && !config_store_save(3601,&sequence));CHECK(config_store_save(2,&sequence) && !writes);
    CHECK(config_store_save(1,&sequence) && sequence==1);unsigned before=writes;CHECK(config_store_save(1,&sequence) && writes==before);
    CHECK(config_store_save(3600,&sequence) && sequence==2);config_store_load(&interval,&sequence);CHECK(interval==3600 && sequence==2);
    for(int cut=0;cut<6;cut++) {clear_flash();config_store_load(&interval,&sequence);CHECK(config_store_save(30,&sequence));write_budget=cut;
        CHECK(!config_store_save(60,&sequence));write_budget=-1;config_store_load(&interval,&sequence);CHECK(interval==30 && sequence==1);
        CHECK(config_store_save(90,&sequence));config_store_load(&interval,&sequence);CHECK(interval==90 && sequence==2);}
    clear_flash();config_store_load(&interval,&sequence);CHECK(config_store_save(30,&sequence));flash[12]^=1;config_store_load(&interval,&sequence);CHECK(interval==2 && sequence==0);
    clear_flash();config_store_load(&interval,&sequence);CHECK(config_store_save(30,&sequence));
    memset(flash+32,0,IOT_CONFIG_BANK_SIZE-32);memset(flash+IOT_CONFIG_BANK_SIZE,0,IOT_CONFIG_BANK_SIZE);
    erase_failure=1;CHECK(!config_store_save(60,&sequence));config_store_load(&interval,&sequence);CHECK(interval==30);
    erase_failure=0;CHECK(config_store_save(60,&sequence));config_store_load(&interval,&sequence);CHECK(interval==60 && sequence==2 && erases==2);
    memset(flash+IOT_CONFIG_BANK_SIZE+32,0,IOT_CONFIG_BANK_SIZE-32);CHECK(config_store_save(90,&sequence));config_store_load(&interval,&sequence);CHECK(interval==90 && sequence==3);
    uint32_t *record=(uint32_t *)flash;record[2]=0xFFFFFFFFUL;record[4]=iot_crc32(record,16);memset(flash+32,0xFF,sizeof(flash)-32);
    config_store_load(&interval,&sequence);CHECK(sequence==0xFFFFFFFFUL);CHECK(config_store_save(100,&sequence) && sequence==0);config_store_load(&interval,&sequence);CHECK(interval==100 && sequence==0);
}
static void keys(void) {
    key_input_t k={0};ui_model_t m={0};
    CHECK(!key_input_sample(&k,1,0));CHECK(!key_input_sample(&k,0,10));CHECK(!key_input_sample(&k,1,20));CHECK(!key_input_sample(&k,1,49));
    CHECK(key_input_sample(&k,1,50)==KEY_EVENT_UP);CHECK(key_input_sample(&k,1,550)==KEY_EVENT_UP);CHECK(key_input_sample(&k,1,650)==KEY_EVENT_UP);
    memset(&k,0,sizeof(k));CHECK(!key_input_sample(&k,4,0));CHECK(!key_input_sample(&k,4,30));CHECK(!key_input_sample(&k,4,2029));
    CHECK(key_input_sample(&k,4,2030)==KEY_EVENT_LONG_OK);CHECK(!key_input_sample(&k,4,3000));CHECK(!key_input_sample(&k,0,3010));CHECK(!key_input_sample(&k,0,3040));
    memset(&k,0,sizeof(k));key_input_sample(&k,4,0);key_input_sample(&k,4,30);key_input_sample(&k,0,100);CHECK(key_input_sample(&k,0,130)==KEY_EVENT_OK);
    CHECK(ui_model_handle(&m,KEY_EVENT_UP,10)==UI_ACTION_NONE && m.page==3);ui_model_handle(&m,KEY_EVENT_OK,10);CHECK(m.editing);
    ui_model_handle(&m,KEY_EVENT_UP,10);CHECK(m.interval==11);ui_model_handle(&m,KEY_EVENT_BACK,10);CHECK(!m.editing && m.interval==10);
    ui_model_handle(&m,KEY_EVENT_OK,1);ui_model_handle(&m,KEY_EVENT_DOWN,1);CHECK(m.interval==1);m.interval=3600;ui_model_handle(&m,KEY_EVENT_UP,1);CHECK(m.interval==3600);
    CHECK(ui_model_handle(&m,KEY_EVENT_OK,5)==UI_ACTION_SAVE && m.editing);CHECK(ui_model_handle(&m,KEY_EVENT_LONG_OK,5)==UI_ACTION_NONE);
    m.editing=0;CHECK(ui_model_handle(&m,KEY_EVENT_LONG_OK,5)==UI_ACTION_REPORT);
    memset(&k,0,sizeof(k));key_input_sample(&k,1,0);key_input_sample(&k,1,30);
    CHECK(key_input_sample(&k,1,2030)==(KEY_EVENT_UP|KEY_EVENT_UP_FAST));
    CHECK(key_input_sample(&k,1,5030)==(KEY_EVENT_UP|KEY_EVENT_UP_TURBO));
    CHECK(!key_input_sample(&k,3,5050));key_input_sample(&k,2,5080);
    CHECK(!(key_input_sample(&k,2,5110)&(KEY_EVENT_DOWN_FAST|KEY_EVENT_DOWN_TURBO)));
    key_input_sample(&k,0,5150);key_input_sample(&k,0,5180);key_input_sample(&k,1,5200);
    CHECK(key_input_sample(&k,1,5230)==KEY_EVENT_UP);
    m.page=3;m.editing=1;m.interval=3595;ui_model_handle(&m,KEY_EVENT_UP|KEY_EVENT_UP_FAST,2);CHECK(m.interval==3600);
    m.interval=20;ui_model_handle(&m,KEY_EVENT_DOWN|KEY_EVENT_DOWN_TURBO,2);CHECK(m.interval==1);
    ui_model_handle(&m,KEY_EVENT_BACK,2);CHECK(!m.editing&&m.interval==2);
    m.page=1;ui_model_handle(&m,KEY_EVENT_OK,2);CHECK(m.details);ui_model_handle(&m,KEY_EVENT_OK,2);CHECK(!m.details);
}

static void sentence(char *out,const char *text) {
    unsigned sum=0;for(const char *p=text;*p;p++)sum^=(unsigned char)*p;
    snprintf(out,160,"$%s*%02X",text,sum);
}
static void sample_gnss(location_service_t *s,eg_gnss_fix_t *f,uint32_t now) {
    snprintf(f->utc_time,21,"2026-10-02T17:00:%02uZ",(unsigned)((now/1000)%60));
    location_gnss(s,f,now);
}
static void location_tests(void) {
    location_service_t s;eg_gnss_fix_t f={0};location_cell_t cell={0};location_ap_t ap;char line[160],utc[21];
    int32_t lat,lon,accuracy;uint32_t stamp;
    location_init(&s,1000);CHECK(s.status.used==-1&&s.status.visible==-1&&s.result.accuracy_m==-1);
    sentence(line,"GPGSV,1,1,04,01,40,083,42,02,20,100,30,03,10,200,,04,05,300,20");
    CHECK(location_nmea(&s.status,line)&&s.status.visible==4&&s.status.cn0==42);
    sentence(line,"BDGSV,1,1,02,01,40,083,36,02,20,100,39");
    CHECK(location_nmea(&s.status,line)&&s.status.visible==6&&s.status.cn0==42&&s.status.constellations==3);
    line[strlen(line)-1]^=1;CHECK(!location_nmea(&s.status,line));
    sentence(line,"GNGGA,123519,,,,,0,00,99.99,,,,,,");CHECK(location_nmea(&s.status,line)&&s.status.used==0);
    location_diagnostics_reset(&s.status);CHECK(s.status.visible==-1&&s.status.cn0==-1);
    CHECK(location_cell_parse("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",460,1,0123ABCD,3,1650,3,5,5,1A2B,-96,-12,-70",&cell));
    CHECK(cell.cid==0x123ABCDU&&cell.tac==0x1A2BU&&cell.mnc==1&&cell.rssi==-70);
    CHECK(!location_cell_parse("+QENG: \"servingcell\",\"SEARCH\"",&cell));
    CHECK(location_wifi_parse("+QWIFISCAN: 1,-,-,-65,\"02:11:22:33:44:55\"",&ap)&&ap.rssi==-65);
    CHECK(location_wifi_parse("+QWIFISCAN: (-,-,-73,\"06:F9:F8:6F:A2:35\",1)",&ap)&&ap.rssi==-73&&!strcmp(ap.mac,"06:F9:F8:6F:A2:35"));
    CHECK(!location_wifi_parse("+QWIFISCAN: 1,-,-,-65,\"FF:11:22:33:44:55\"",&ap));
    CHECK(!location_wifi_parse("+QWIFISCAN: 1,-,-,0,\"02:11:22:33:44:55\"",&ap));
    uint32_t base=location_utc_epoch("2026-10-02T16:59:59Z");CHECK(base!=0);
    const char *json="{\"code\":0,\"data\":{\"at\":\"2026-10-03 00:59:59\",\"lat\":31.23,\"lon\":121.47,\"accuracy\":500}}";
    CHECK(location_lbs_parse(json,LOC_CELL,base,base+2,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(lat==312300000&&lon==1214700000&&accuracy==500&&stamp==base&&!strcmp(utc,"2026-10-02T16:59:59Z"));
    CHECK(location_lbs_parse(json,LOC_WIFI,base,base-2,&lat,&lon,&accuracy,utc,&stamp));
    const char *real_reply="{\"code\":0,\"data\":{\"at\":\"2026-10-03 00:59:59.968\",\"lat\":28.168767,\"lon\":113.614675,\"accuracy\":601.0}}";
    CHECK(location_lbs_parse(real_reply,LOC_CELL,base,base+2,&lat,&lon,&accuracy,utc,&stamp) && accuracy==601 && stamp==base && !strcmp(utc,"2026-10-02T16:59:59Z"));
    CHECK(location_lbs_parse("{\"code\":0,\"data\":{\"at\":\"2026-10-03 00:59:59.1\",\"lat\":28,\"lon\":113,\"accuracy\":601.01}}",LOC_CELL,base,base+2,&lat,&lon,&accuracy,utc,&stamp) && accuracy==602);
    CHECK(!location_lbs_parse("{\"code\":0,\"data\":{\"at\":\"2026-10-03 00:59:59.abc\",\"lat\":28,\"lon\":113}}",LOC_CELL,base,base+2,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(location_lbs_parse(real_reply,LOC_CELL,base+1,base+2,&lat,&lon,&accuracy,utc,&stamp) && stamp==base);
    CHECK(location_lbs_parse(real_reply,LOC_CELL,base+2,base+2,&lat,&lon,&accuracy,utc,&stamp) && stamp==base);
    CHECK(!location_lbs_parse(real_reply,LOC_CELL,base+3,base+3,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(!location_lbs_parse(real_reply,LOC_CELL,base,base+31,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(location_lbs_parse(json,LOC_CELL,base+1,base+2,&lat,&lon,&accuracy,utc,&stamp) && stamp==base);
    CHECK(!location_lbs_parse(json,LOC_CELL,base,base-6,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(!location_lbs_parse(json,LOC_CELL,base,base+31,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(!location_lbs_parse("{\"code\":0,\"data\":{\"lat\":null,\"lon\":null}}",LOC_WIFI,base,base,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(!location_lbs_parse("{\"code\":0,\"data\":{\"at\":\"2026-10-03 00:59:59\",\"lat\":31.23 \"lon\":121.47}}",LOC_WIFI,base,base,&lat,&lon,&accuracy,utc,&stamp));
    CHECK(!location_utc_epoch("2026-02-30T00:00:00Z"));
    location_init(&s,1000);CHECK(location_network_fix(&s,LOC_CELL,310000000,1210000000,-1,"2026-10-02T16:59:59Z",1000));
    CHECK(location_update(&s,1000)&&s.result.source==LOC_CELL&&s.result.accuracy_m==-1);
    CHECK(gnss_parse_qgpsloc(fix_line,&f));f.latitude_e7=310000000;f.longitude_e7=1210000000;
    for(unsigned i=1;i<=3;i++){sample_gnss(&s,&f,1000+i*1000);location_update(&s,1000+i*1000);CHECK(s.result.source==(i==3?LOC_GNSS:LOC_CELL));}
    f.hdop_centi=801;sample_gnss(&s,&f,5000);location_update(&s,5000);CHECK(s.result.source==LOC_CELL);
    location_init(&s,1000);f.hdop_centi=400;f.speed_cms=0;sample_gnss(&s,&f,1000);
    location_network_fix(&s,LOC_WIFI,f.latitude_e7+1000,f.longitude_e7,20,"2026-10-02T16:59:59Z",1000);
    location_update(&s,1000);CHECK(s.result.source==LOC_FUSED);
    CHECK(s.result.latitude_e7>=f.latitude_e7 && s.result.latitude_e7<=f.latitude_e7+200); /* Wi-Fi share is capped at 20%. */
    s.candidates[LOC_WIFI].accuracy_m=200;location_update(&s,1001);CHECK(s.result.source==LOC_FUSED);
    CHECK(s.result.latitude_e7>=f.latitude_e7&&s.result.latitude_e7<=f.latitude_e7+200);
    location_update(&s,7000);CHECK(s.result.source==LOC_WIFI);location_update(&s,121001);CHECK(!s.result.valid);
    location_init(&s,1000);f.hdop_centi=90;sample_gnss(&s,&f,1000);location_update(&s,1000);
    int32_t original=s.result.latitude_e7;f.latitude_e7+=10000000;sample_gnss(&s,&f,2000);location_update(&s,2000);CHECK(s.result.latitude_e7==original);
    location_update(&s,2010);CHECK(s.result.latitude_e7==original); /* Same sample cannot confirm itself. */
    sample_gnss(&s,&f,3000);location_update(&s,3000);CHECK(s.result.latitude_e7==f.latitude_e7);
    location_update(&s,8001);CHECK(!s.result.valid);f.latitude_e7-=50000000;sample_gnss(&s,&f,9000);location_update(&s,9000);CHECK(s.result.valid&&s.result.latitude_e7==f.latitude_e7);
    location_init(&s,1000);sample_gnss(&s,&f,1000);location_update(&s,1000);
    location_gnss(&s,&f,2000);location_update(&s,2000);
    CHECK(s.good_count==1 && s.result.tick==1000 && s.last_good==1000);
    location_gnss(&s,&f,6001);location_update(&s,6001);CHECK(!s.result.valid && s.result.age_s==5);
    location_init(&s,1000);
    location_network_fix(&s,LOC_WIFI,280000000,1130000000,-1,"2026-10-02T16:59:59Z",1000);
    location_network_fix(&s,LOC_CELL,280000100,1130000100,601,"2026-10-02T17:01:28Z",90000);
    location_update(&s,121001);CHECK(s.result.valid && s.result.source==LOC_CELL && s.result.age_s==31);
    location_update(&s,180001);CHECK(!s.result.valid); /* Never extend a cached source's TTL. */
}

static unsigned adapter_pin_uploaded;
static int adapter_step(uint32_t now,const char *json,int supported) {
    char cmd[512];eg_expect_t expect;uint32_t timeout;size_t length;const char *raw;
    if(!location_modem_command(now,1,1,cmd,sizeof(cmd),&expect,&timeout))return 0;
    if(strstr(cmd,"=?")){location_modem_complete(supported,now);return 1;}
    if(strstr(cmd,"AT+CCLK?"))location_modem_line(supported==-1?"+CCLK: \"26/10/02,16:59:59+32\"":"+CCLK: \"26/10/03,00:59:59+32\"",now);
    if(strstr(cmd,"AT+QNTP="))location_modem_line("+QNTP: 0,\"2026/10/02,16:59:59+32\"",now);
    if(strstr(cmd,"AT+QENG"))location_modem_line("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",460,1,0123ABCD,3,1650,3,5,5,1A2B,-96,-12,-70",now);
    if(strstr(cmd,"AT+QHTTPREAD")&&json)location_modem_line(json,now);
    location_modem_complete(!(supported==-1&&strstr(cmd,"checkhost")),now);raw=location_modem_data(&length,&expect);
    if(raw){CHECK(length>0&&length<=2048);if(length>2000&&!strncmp(raw,"-----BEGIN",10))adapter_pin_uploaded++;location_modem_complete(1,now);}
    return 1;
}
static void adapter_tests(void) {
    uint32_t now=10000;char payload[2048],cmd[512];eg_expect_t expect;uint32_t timeout;iot_snapshot_t snapshot;
    iot_state_init();location_modem_init(now);location_modem_update(now,1,1);
    for(unsigned i=0;i<32;i++)adapter_step(now,NULL,0);
    location_modem_update(now+60000,1,1);iot_state_get(&snapshot);CHECK(snapshot.gnss_status.wifi==LOC_UNSUPPORTED);
    CHECK(!location_modem_scanning());
    location_modem_init(now);location_modem_update(now,1,1);
    for(unsigned i=0;i<32&&!location_modem_observation_pending();i++)adapter_step(now,NULL,1);
    CHECK(location_modem_observation_pending());strcpy(payload,"{\"params\":{}}");CHECK(location_modem_append(payload,sizeof(payload))&&strstr(payload,"$OneNET_LBS"));
    location_modem_posted(1,now);location_modem_ack(2,1,now);CHECK(location_modem_observation_pending());
    location_modem_ack(1,1,now);CHECK(!location_modem_observation_pending());
    const char *json="{\"code\":0,\"data\":{\"at\":\"2026-10-03 00:59:59\",\"lat\":31.23,\"lon\":121.47,\"accuracy\":700}}";
    for(unsigned i=0;i<6;i++)adapter_step(now+1000,json,1);
    tick=now+1000;location_modem_update(tick,1,1);iot_state_get(&snapshot);CHECK(snapshot.location.valid&&snapshot.location.source==LOC_CELL);
    now+=45000;tick=now;CHECK(location_modem_update(now,1,1));
    location_modem_posted(3,now);location_modem_ack(3,1,now);
    CHECK(location_modem_command(now,1,1,cmd,sizeof(cmd),&expect,&timeout)&&strstr(cmd,"QWIFISCAN")&&timeout==15000);
    location_modem_line("+QWIFISCAN: 1,-,-,-75,\"02:11:22:33:44:55\"",now);
    location_modem_line("+QWIFISCAN: 1,-,-,-65,\"02:11:22:33:44:55\"",now);
    location_modem_line("+QWIFISCAN: 1,-,-,-60,\"02:AA:BB:CC:DD:EE\"",now);location_modem_complete(1,now);
    CHECK(!location_modem_scanning()&&location_modem_observation_pending());
    location_modem_cancel(now);strcpy(payload,"{\"params\":{}}");CHECK(location_modem_append(payload,sizeof(payload))&&strstr(payload,"$OneNET_LBS_WIFI")&&strstr(payload,"44:55,-65"));
    location_modem_posted(4,now);location_modem_ack(4,1,now);
    for(unsigned i=0;i<6;i++)adapter_step(now+3000,json,1); /* Old result must be rejected. */
    tick=now+21000;location_modem_update(tick,1,1);iot_state_get(&snapshot);CHECK(snapshot.location.source!=LOC_WIFI);
    for(unsigned i=0;i<8;i++)adapter_step(tick,NULL,1); /* Deadline frees the adapter. */
    CHECK(!location_modem_scanning());location_modem_cancel(tick);
    CHECK(!location_modem_expired(tick+100000));
    eg800k_t at;eg800k_init(&at,send_accept,record_line,NULL);
    CHECK(eg800k_begin(&at,"AT+QWIFISCAN",EG_EXPECT_SCAN,0,0,15000));feed(&at,"OK\r\n");CHECK(at.result==EG_BUSY);
    feed(&at,"+QWIFISCAN: 1,-,-,-65,\"02:11:22:33:44:55\"\r\nOK\r\n");CHECK(at.result==EG_SUCCESS);
    eg800k_wait(&at,EG_EXPECT_HTTP_GET,0,0,100);feed(&at,"+QHTTPREAD: 0\r\n");CHECK(at.result==EG_BUSY);feed(&at,"+QHTTPGET: 0,200,100\r\n");CHECK(at.result==EG_SUCCESS);
    eg800k_wait(&at,EG_EXPECT_HTTP_READ,0,0,100);feed(&at,"+QHTTPGET: 0,200,100\r\nOK\r\n");CHECK(at.result==EG_BUSY);eg800k_tick(&at,100);CHECK(at.result==EG_TIMEOUT);
    now=10000;tick=now;location_modem_init(now);location_modem_update(now,1,1);
    for(unsigned i=0;i<32&&!location_modem_observation_pending();i++)adapter_step(now,NULL,1);
    location_modem_posted(10,now);location_modem_ack(10,1,now);
    for(unsigned i=0;i<6;i++)adapter_step(now+1000,json,1);
    location_modem_update(now+1000,1,1);iot_state_get(&snapshot);
    uint32_t duplicate_sequence=snapshot.location.sequence;CHECK(snapshot.location.valid);
    location_modem_registration("+CEREG: 1,\"1A2B\",\"0123ABCD\",7",now+1000);
    location_modem_registration("+CEREG: 1,\"1A2C\",\"0123ABCE\",7",now+2000);
    tick=now+2000;location_modem_update(tick,1,1);iot_state_get(&snapshot);CHECK(!snapshot.location.valid);
    CHECK(location_modem_command(tick,1,1,cmd,sizeof(cmd),&expect,&timeout) && strstr(cmd,"QENG"));
    location_modem_line("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",460,1,0123ABCE,3,1650,3,5,5,1A2C,-96,-12,-70",tick);
    location_modem_complete(1,tick);location_modem_posted(11,tick);location_modem_ack(11,1,tick);
    for(unsigned i=0;i<6;i++)adapter_step(now+3000,json,1);
    tick=now+3000;location_modem_update(tick,1,1);iot_state_get(&snapshot);
    CHECK(!snapshot.location.valid && snapshot.location.sequence==duplicate_sequence);
    location_modem_cancel(tick); /* Same result cannot revive an invalidated candidate, even within clock tolerance. */
    now=10000;tick=now;location_modem_init(now);adapter_pin_uploaded=0;
    for(unsigned i=0;i<48&&!location_modem_observation_pending();i++)adapter_step(now,NULL,-1);
    location_modem_update(now,1,1);iot_state_get(&snapshot);
    CHECK(adapter_pin_uploaded==0 && snapshot.gnss_status.https==LOC_OK && location_modem_observation_pending());
    CHECK(snapshot.gnss_status.clock_utc==location_utc_epoch("2026-10-02T16:59:59Z"));
    CHECK(snapshot.gnss_status.failed_action==0 && !snapshot.location.valid);
}

static uint8_t sensor_address=0x44,sensor_bad_crc;static uint16_t sensor_command;
void sensirion_i2c_hal_init(void) {}
void sensirion_i2c_hal_free(void) {}
void sensirion_i2c_hal_sleep_usec(uint32_t us) {(void)us;}
int bsp_i2c_recover(void) {return 1;}
int8_t sensirion_i2c_hal_write(uint8_t address,const uint8_t *data,uint8_t count) {if(address!=sensor_address || count<2) return -1;sensor_command=((uint16_t)data[0]<<8)|data[1];return 0;}
int8_t sensirion_i2c_hal_read(uint8_t address,uint8_t *data,uint8_t count) {
    if(address!=sensor_address) return -1;const uint8_t measured[]={0x66,0x66,0x93,0x80,0x00,0xA2};
    if(sensor_command==0xF32D && count==3) {data[0]=data[1]=0;data[2]=0x81;}
    else if(count==6) memcpy(data,measured,6);else return -1;if(sensor_bad_crc) data[count-1]^=1;return 0;
}
static void sensors_and_state(void) {
    int32_t temperature,humidity;uint32_t interval,seq;iot_snapshot_t s;iot_request_t r={IOT_REQ_GNSS,0,0,{0}},taken;
    CHECK(sensirion_i2c_generate_crc((const uint8_t *)"\xBE\xEF",2)==0x92);
    CHECK(sht31_init() && sht31_address()==0x44);CHECK(sht31_read(&temperature,&humidity) && temperature>=24998 && temperature<=25000 && humidity==50000);
    sensor_bad_crc=1;CHECK(!sht31_read(&temperature,&humidity));sensor_bad_crc=0;sensor_address=0x45;CHECK(sht31_init() && sht31_address()==0x45);
    clear_flash();config_store_load(&interval,&seq);iot_state_init();tick=1000;iot_state_sensor(25000,50000,1);eg_gnss_fix_t fix;CHECK(gnss_parse_qgpsloc(fix_line,&fix));iot_state_fix(&fix,1);iot_state_network(1,1,1,20);
    iot_state_get(&s);CHECK(s.sensor_valid && s.gnss_valid && s.csq==20 && (iot_state_events()&IOT_EVENT_MQTT));
    /* Re-reading a cached modem fix must not make its altitude/speed fresh again. */
    tick=5000;iot_state_fix(&fix,1);iot_state_get(&s);CHECK(s.gnss_tick==1000 && s.gnss_valid);
    tick=6001;iot_state_get(&s);CHECK(!s.sensor_valid && !s.gnss_valid);
    tick=7000;iot_state_fix(&fix,1);iot_state_get(&s);CHECK(!s.gnss_valid && s.gnss_tick==1000);
    CHECK(!(iot_state_events()&IOT_EVENT_GNSS));
    strcpy(fix.utc_time,"2026-10-02T16:59:58Z");iot_state_fix(&fix,1);iot_state_get(&s);CHECK(s.gnss_tick==1000 && !s.gnss_valid);
    strcpy(fix.utc_time,"2026-10-02T17:00:00Z");iot_state_fix(&fix,1);iot_state_get(&s);CHECK(s.gnss_valid && s.gnss_tick==7000);
    CHECK(iot_state_events()&IOT_EVENT_GNSS);
    iot_state_fix(NULL,1);iot_state_get(&s);CHECK(!s.gnss_valid && !(iot_state_events()&IOT_EVENT_GNSS));
    iot_state_sensor(0,0,0);iot_state_fix(NULL,0);CHECK(!(iot_state_events()&(IOT_EVENT_SENSOR|IOT_EVENT_GNSS)));
    CHECK(iot_request_submit(&r));CHECK(iot_request_submit(&r));CHECK(iot_request_take(&taken) && taken.kind==IOT_REQ_GNSS);CHECK(!iot_request_take(&taken));
    r.kind=IOT_REQ_CONFIG;for(unsigned i=0;i<IOT_REQUEST_DEPTH;i++) CHECK(iot_request_submit(&r));CHECK(!iot_request_submit(&r));while(iot_request_take(&taken)) {}
    CHECK(!iot_state_configure(0));CHECK(iot_state_configure(1));iot_state_get(&s);CHECK(s.report_interval==1);
    iot_state_local_save(0,0);CHECK(iot_state_configure(10));iot_state_get(&s);CHECK(s.config_save_ok && !s.local_save_ok);
}

static char modem_rx[8192],last_payload[IOT_PAYLOAD_SIZE];static size_t rx_head,rx_tail;static uint32_t modem_loss;
static uint16_t mock_publish_id;static unsigned mock_report_count,mock_no_fix_count,mock_set_count,mock_sync_count,mock_fix_valid,mock_sim=1,mock_online=1;
static uint32_t mock_report_ticks[128];static int mock_no_post_reply;static unsigned mock_gnss_error;
static uint32_t mock_last_publish;static unsigned mock_publish_violation,mock_publish_total;
static unsigned mock_location,mock_http_wifi,mock_scan_count,mock_wifi_posts,mock_http_reads,mock_agps_writes,mock_agps_reads;
static unsigned mock_debug_queries;
static unsigned mock_input_pending, mock_cancel_count, mock_commands_while_input;
static uint32_t mock_scan_start,mock_scan_end,mock_scan_due,mock_wifi_post_tick,mock_clock_origin;
static void mock_time(char *out,int utc) {
    unsigned elapsed=(tick-mock_clock_origin)/1000U;
    snprintf(out,32,utc?"2026-10-03T00:%02u:%02uZ":"2026-10-03 08:%02u:%02u",elapsed/60U,elapsed%60U);
}
volatile uint32_t integration_observations[8];
static void push_rx(const char *s) {size_t n=strlen(s);if(rx_head+n<sizeof(modem_rx)) {memcpy(modem_rx+rx_head,s,n);rx_head+=n;}}
size_t bsp_modem_read(void *out,size_t capacity) {size_t n=rx_head-rx_tail;if(n>capacity) n=capacity;memcpy(out,modem_rx+rx_tail,n);rx_tail+=n;if(rx_tail==rx_head) rx_head=rx_tail=0;return n;}
void bsp_modem_discard(void) {rx_head=rx_tail=0;}
uint32_t bsp_modem_loss_epoch(void) {return modem_loss;}
void bsp_modem_poll_recover(void) {}
int bsp_modem_tx_idle(void) {return 1;}
int bsp_modem_write(const void *data,size_t size) {
    char wire[2048],response[2048];unsigned id;memcpy(wire,data,size);wire[size]=0;
    if(wire[0]==0x1B) {mock_input_pending=0;mock_cancel_count++;push_rx("ERROR\r\n");return 1;}
    if(mock_input_pending) {mock_commands_while_input++;return 1;}
    if(wire[0]=='{') {
        if(mock_publish_total && tick>=mock_last_publish && tick-mock_last_publish<1000U)mock_publish_violation++;
        mock_last_publish=tick;mock_publish_total++;
        if(wire[size-1]==0x1A) wire[size-1]=0;snprintf(response,sizeof(response),"\r\nOK\r\n+QMTPUBEX: 0,%u,0\r\n",mock_publish_id);push_rx(response);
        if(strstr(wire,"\"params\"")) {unsigned report=0;sscanf(wire,"{\"id\":\"%u\"",&report);strcpy(last_payload,wire);
            if(strstr(wire,"$OneNET_LBS_WIFI")){mock_wifi_posts++;mock_wifi_post_tick=tick;}
            if(mock_report_count<128) mock_report_ticks[mock_report_count]=tick;mock_report_count++;
            if(strstr(wire,"\"gnss_valid\":{\"value\":false}")) mock_no_fix_count++;
            if(!mock_no_post_reply) {snprintf(response,sizeof(response),"+QMTRECV: 0,1,\"$sys/testproduct/testdevice/thing/property/post/reply\",{\"id\":\"%u\",\"code\":200}\r\n",report);push_rx(response);}
        } else {mock_set_count++;strcpy(last_payload,wire);}return 1;
    }
    if(mock_location && !strncmp(wire,"-----BEGIN",10))push_rx("+QFUPL: 1234,ABCD\r\nOK\r\n");
    else if(mock_location && !strncmp(wire,"https://",8)){mock_http_wifi=strstr(wire,"latest-wifi-location")!=NULL;push_rx("OK\r\n");}
    else if(mock_location && !strncmp(wire,"GET /fuse-lbs/",14))push_rx("OK\r\n+QHTTPGET: 0,200,128\r\n");
    else if(mock_location && strstr(wire,"AT+QFUPL="))push_rx("CONNECT\r\n");
    else if(mock_location && strstr(wire,"AT+QHTTPURL="))push_rx("CONNECT\r\n");
    else if(mock_location && strstr(wire,"AT+QHTTPGET=5"))push_rx("CONNECT\r\n");
    else if(mock_location && strstr(wire,"AT+QHTTPREAD=")) {
        char time[32];mock_time(time,0);mock_http_reads++;
        snprintf(response,sizeof(response),"CONNECT\r\n{\"code\":0,\"data\":{\"at\":\"%s\",\"lat\":31.23,\"lon\":121.47,\"accuracy\":%u}}\r\nOK\r\n+QHTTPREAD: 0\r\n",time,mock_http_wifi?200:1000);push_rx(response);
    }
    else if(mock_location && strstr(wire,"AT+QWIFISCAN=12000")) {
        mock_scan_count++;mock_scan_start=tick;mock_scan_due=tick+12000U;
        push_rx("OK\r\n+QMTSTAT: 0,1\r\n");
    }
    else if(mock_location && strstr(wire,"AT+CCLK?")) {
        unsigned elapsed=(tick-mock_clock_origin)/1000U;
        snprintf(response,sizeof(response),"+CCLK: \"26/10/03,08:%02u:%02u+32\"\r\nOK\r\n",elapsed/60U,elapsed%60U);push_rx(response);
    }
    else if(mock_location && strstr(wire,"AT+QNTP=")) {
        unsigned elapsed=(tick-mock_clock_origin)/1000U;
        snprintf(response,sizeof(response),"OK\r\n+QNTP: 0,\"2026/10/03,00:%02u:%02u+32\"\r\n",elapsed/60U,elapsed%60U);push_rx(response);
    }
    else if(mock_location && strstr(wire,"AT+QENG="))push_rx("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",460,1,0123ABCD,3,1650,3,5,5,1A2B,-96,-12,-70\r\nOK\r\n");
    else if(mock_location && strstr(wire,"AT+QAGPS=1")){mock_agps_writes++;push_rx("OK\r\n");}
    else if(mock_location && strstr(wire,"AT+QAGPS?")){mock_agps_reads++;push_rx("+QAGPS: 1\r\nOK\r\n");}
    else if(mock_location && (strstr(wire,"AT+QGPSCFG") || strstr(wire,"AT+QGPSGNMEA") || strstr(wire,"AT+QAGPS") || strstr(wire,"AT+QWIFISCAN") || strstr(wire,"AT+QHTTPGET")))push_rx("OK\r\n");
    else if(!strcmp(wire,"AT+CGMR\r\n")) {mock_debug_queries++;push_rx("EG800KCNGCR07A06M04\r\nOK\r\n");}
    else if(!strcmp(wire,"AT\r\n")) {mock_sync_count++;push_rx("OK\r\n");}
    else if(!strcmp(wire,"ATI\r\n")) push_rx("Quectel\r\nEG800KCNGC\r\nOK\r\n");
    else if(strstr(wire,"AT+CPIN?")) push_rx(mock_sim?"+CPIN: READY\r\nOK\r\n":"+CME ERROR: 10\r\n");
    else if(strstr(wire,"AT+CEREG?")) push_rx(mock_online?"+CEREG: 0,1\r\nOK\r\n":"+CEREG: 0,2\r\nOK\r\n");
    else if(strstr(wire,"AT+CSQ")) push_rx("+CSQ: 20,99\r\nOK\r\n");
    else if(strstr(wire,"AT+QGPS?")) push_rx("+QGPS: 1\r\nOK\r\n");
    else if(strstr(wire,"AT+QGPSLOC=2")) {
        if(mock_fix_valid) {
            unsigned seconds=(61199U+tick/1000U)%86400U;
            snprintf(response,sizeof(response),"+QGPSLOC: %02u%02u%02u.000,31.2304167,121.4737010,0.9,12.34,3,90.00,36.00,19.44,021026,12\r\nOK\r\n",
                     seconds/3600U,(seconds/60U)%60U,seconds%60U);push_rx(response);
        }else push_rx(mock_gnss_error==2?"+CME ERROR: 507\r\n":(mock_gnss_error==1?"+CME ERROR: DSAT_CME_GNSS_NOT_FIXED_NOW\r\n":"+CME ERROR: 516\r\n"));
    }
    else if(strstr(wire,"AT+QIACT?")) push_rx("+QIACT: 1,1,1,\"10.0.0.1\"\r\nOK\r\n");
    else if(strstr(wire,"AT+QMTOPEN=")) push_rx("OK\r\n+QMTOPEN: 0,0\r\n");
    else if(strstr(wire,"AT+QMTCONN=")) push_rx("OK\r\n+QMTCONN: 0,0,0\r\n");
    else if(sscanf(wire,"AT+QMTSUB=0,%u",&id)==1) {snprintf(response,sizeof(response),"OK\r\n+QMTSUB: 0,%u,0,1\r\n",id);push_rx(response);}
    else if(sscanf(wire,"AT+QMTPUBEX=0,%u",&id)==1 || sscanf(wire,"AT+QMTPUB=0,%u",&id)==1) {mock_publish_id=(uint16_t)id;push_rx("\r\n> ");}
    else if(strstr(wire,"AT+QGPSCFG") || strstr(wire,"AT+QAGPS") || strstr(wire,"AT+QWIFISCAN") || strstr(wire,"AT+QHTTPGET") || strstr(wire,"AT+QENG") || strstr(wire,"AT+QNTP="))push_rx("ERROR\r\n");
    else push_rx("OK\r\n");return 1;
}
static void polls(unsigned count) {for(unsigned i=0;i<count;i++) {
    if(mock_scan_due && tick>=mock_scan_due) {
        mock_scan_due=0;mock_scan_end=tick;
        push_rx("+QWIFISCAN: 1,-,-,-65,\"02:11:22:33:44:55\"\r\n+QWIFISCAN: 1,-,-,-60,\"02:AA:BB:CC:DD:EE\"\r\nOK\r\n");
    }
    modem_service_poll();tick+=10;
}}
static void request(iot_request_kind_t kind,uint32_t value) {iot_request_t r={IOT_REQ_GNSS,0,0,{0}};r.kind=kind;r.value=value;CHECK(iot_request_submit(&r));}
static void remote_set(unsigned id,unsigned value) {char frame[256];snprintf(frame,sizeof(frame),"+QMTRECV: 0,1,\"$sys/testproduct/testdevice/thing/property/set\",{\"id\":\"%u\",\"params\":{\"report_interval\":%u}}\r\n",id,value);push_rx(frame);}
static void integration(void) {
    iot_snapshot_t s;uint32_t i,seq;clear_flash();config_store_load(&i,&seq);tick=10000;iot_state_init();bsp_modem_discard();modem_service_init();polls(200);
    iot_state_get(&s);CHECK(s.mqtt_connected && s.network_registered && s.sim_ready && s.reports_ok==1);
    uint32_t at_before=s.at_errors;request(IOT_REQ_GNSS,0);polls(20);iot_state_get(&s);CHECK(!s.gnss_valid && s.mqtt_connected && s.at_errors==at_before);
    mock_gnss_error=1;request(IOT_REQ_GNSS,0);polls(20);iot_state_get(&s);CHECK(!s.gnss_valid && s.mqtt_connected && s.at_errors==at_before);
    mock_gnss_error=2;request(IOT_REQ_GNSS,0);polls(20);iot_state_get(&s);CHECK(s.at_errors==at_before+1);mock_gnss_error=0;
    unsigned baseline=mock_report_count;tick=20000;polls(20);CHECK(mock_report_count==baseline+1);
    tick=22000;request(IOT_REQ_REPORT,0);polls(20);CHECK(strstr(last_payload,"\"gnss_valid\":{\"value\":false}"));
    mock_fix_valid=1;request(IOT_REQ_GNSS,0);polls(120);CHECK(strstr(last_payload,"\"gnss_valid\":{\"value\":true}") && strstr(last_payload,"latitude"));
    baseline=mock_report_count;tick=30000;polls(20);CHECK(mock_report_count==baseline+1);
    remote_set(100,5);polls(120);iot_state_get(&s);CHECK(s.report_interval==5 && s.config_sequence==1 && strstr(last_payload,"\"code\":200"));
    remote_set(101,0);polls(120);iot_state_get(&s);CHECK(s.report_interval==5 && strstr(last_payload,"\"code\":400"));
    for(unsigned j=0;j<270;j++) {remote_set(1000+j,5);polls(110);}polls(1000);integration_observations[0]=mock_set_count;CHECK(mock_set_count==272);iot_state_get(&s);CHECK(s.config_sequence==1);
    CHECK(mock_publish_violation==0);
    mock_no_post_reply=1;request(IOT_REQ_REPORT,0);polls(120);iot_state_get(&s);uint32_t failed=s.reports_failed;tick+=31000;polls(30);iot_state_get(&s);integration_observations[1]=s.reports_failed;CHECK(s.reports_failed>failed);
    mock_no_post_reply=0;push_rx("+QMTSTAT: 0,1\r\n");polls(400);iot_state_get(&s);CHECK(s.mqtt_connected && s.reconnects && s.reports_ok>1);
    unsigned sync=mock_sync_count;push_rx("RDY\r\n");polls(400);CHECK(mock_sync_count>sync);iot_state_get(&s);CHECK(s.mqtt_connected);
    modem_loss++;polls(400);iot_state_get(&s);CHECK(s.rx_losses==1 && s.mqtt_connected);
    mock_sim=0;push_rx("RDY\r\n");polls(400);request(IOT_REQ_GNSS,0);polls(220);iot_state_get(&s);CHECK(!s.sim_ready && !s.mqtt_connected && s.gnss_valid);
    mock_sim=1;request(IOT_REQ_RECONNECT,0);polls(350);iot_state_get(&s);CHECK(s.mqtt_connected);
    iot_state_local_save(1,1);write_budget=0;request(IOT_REQ_CONFIG,8);polls(20);iot_state_get(&s);CHECK(!s.config_pending && !s.config_save_ok && s.report_interval==5);write_budget=-1;
    request(IOT_REQ_CONFIG,8);polls(20);iot_state_get(&s);CHECK(s.report_interval==8 && s.config_save_ok);
    /* A manual no-fix request must survive an earlier post waiting for cloud ACK. */
    mock_no_post_reply=1;request(IOT_REQ_GNSS,0);polls(20);request(IOT_REQ_REPORT,0);polls(120);
    unsigned report_id=0;sscanf(last_payload,"{\"id\":\"%u\"",&report_id);
    iot_state_fix(NULL,0);request(IOT_REQ_REPORT,0);polls(20);unsigned no_fix=mock_no_fix_count;baseline=mock_report_count;
    char response[256];snprintf(response,sizeof(response),"+QMTRECV: 0,1,\"$sys/testproduct/testdevice/thing/property/post/reply\",{\"id\":\"%u\",\"code\":200}\r\n",report_id);
    mock_no_post_reply=0;push_rx(response);polls(220);CHECK(mock_no_fix_count==no_fix+1 && mock_report_count==baseline+2);

    /* Exercise five simulated minutes at 1 Hz with sensor/GNSS work and QoS 1 replies. */
    clear_flash();config_store_load(&i,&seq);tick=1000;mock_publish_total=0;iot_state_init();modem_service_init();polls(200);
    CHECK(iot_state_configure(1));polls(10);baseline=mock_report_count;
    for(unsigned second=0;second<300;second++) {
        iot_state_sensor(25000+(int32_t)second,50000,1);request(IOT_REQ_GNSS,0);polls(100);
    }
    iot_state_get(&s);
    integration_observations[2]=mock_report_count-baseline;
    CHECK(mock_report_count-baseline>=296 && mock_report_count-baseline<=300);
    CHECK(s.mqtt_connected && s.network_registered && s.sensor_valid);
    CHECK(s.reports_failed==0 && s.at_errors==0 && s.rx_losses==0);
    /* Slow acknowledgments coalesce pending reports instead of growing a queue. */
    mock_no_post_reply=1;baseline=mock_report_count;polls(1200);
    CHECK(mock_report_count==baseline+1);
    sscanf(last_payload,"{\"id\":\"%u\"",&report_id);
    snprintf(response,sizeof(response),"+QMTRECV: 0,1,\"$sys/testproduct/testdevice/thing/property/post/reply\",{\"id\":\"%u\",\"code\":200}\r\n",report_id);
    mock_no_post_reply=0;push_rx(response);polls(30);iot_state_get(&s);
    CHECK(mock_report_count<=baseline+2 && s.reports_failed==0 && s.mqtt_connected);
    CHECK(mock_publish_violation==0);
    /* Queued diagnostic queries during reconnect quiet time run exactly once. */
    mock_debug_queries=0;baseline=mock_report_count;request(IOT_REQ_RECONNECT,0);polls(1);
    for(unsigned j=0;j<3;j++) {iot_request_t r={IOT_REQ_AT,0,1,"AT+CGMR"};CHECK(iot_request_submit(&r));}
    polls(650);iot_state_get(&s);
    CHECK(mock_debug_queries==3 && s.mqtt_connected && mock_report_count>baseline);

    /* The MCU can restart while the independently powered modem awaits payload.
       AT must run only after cancellation responses have drained. */
    clear_flash();config_store_load(&i,&seq);tick=1000;mock_publish_total=0;
    mock_input_pending=1;mock_commands_while_input=0;unsigned cancelled=mock_cancel_count;
    iot_state_init();bsp_modem_discard();modem_service_init();polls(250);iot_state_get(&s);
    CHECK(mock_cancel_count==cancelled+1 && !mock_input_pending);
    CHECK(mock_commands_while_input==0);
    CHECK(s.mqtt_connected && s.sim_ready && s.network_registered && s.reports_ok>0);
    CHECK(s.at_errors==0 && s.reconnects==0 && s.reports_failed==0);
}

static void scan_integration(void) {
    iot_snapshot_t s;uint32_t interval,sequence;unsigned scan_requests=0;
    clear_flash();config_store_load(&interval,&sequence);tick=1000;mock_clock_origin=tick;
    mock_location=1;mock_fix_valid=0;mock_publish_total=mock_publish_violation=0;
    mock_scan_count=mock_wifi_posts=mock_http_reads=mock_agps_writes=mock_agps_reads=0;
    mock_scan_due=mock_scan_end=0;iot_state_init();bsp_modem_discard();modem_service_init();
    CHECK(iot_state_configure(1));
    for(unsigned second=0;second<135;second++) {
        iot_state_sensor(25000+(int32_t)second,50000,1);request(IOT_REQ_GNSS,0);
        if(mock_scan_due && !scan_requests){request(IOT_REQ_REPORT,0);remote_set(9000,1);scan_requests=1;}
        polls(100);
    }
    iot_state_get(&s);
    integration_observations[3]=mock_scan_count;integration_observations[4]=mock_wifi_posts;
    integration_observations[5]=mock_http_reads;integration_observations[6]=mock_agps_reads;
    CHECK(scan_requests && mock_scan_count==1 && mock_scan_end-mock_scan_start==12000U);
    CHECK(mock_wifi_posts==1 && mock_wifi_post_tick>=mock_scan_end+2000U && mock_wifi_post_tick<mock_scan_end+20000U);
    CHECK(mock_http_reads>=2 && s.location.valid && s.location.source==LOC_WIFI);
    CHECK(s.mqtt_connected && s.network_registered && s.reconnects>=1 && s.reports_failed==0);
    CHECK(mock_publish_violation==0 && mock_agps_writes==1 && mock_agps_reads==1);
    CHECK(s.report_interval==1 && s.gnss_status.wifi_wait_s>0);
    mock_location=0;
}

uint16_t framebuffers[16][160*128];static uint16_t lcd[160*128],window[4];static uint8_t lcd_command,lcd_data,lcd_selected,lcd_madctl;
static unsigned lcd_width=128,lcd_height=160,lcd_xstart=2,lcd_ystart=1;
static unsigned argument_count,pixel_high,pixel_half,lcd_x,lcd_y;static uint8_t arguments[4];static unsigned lcd_writes,lcd_outside,lcd_errors,lcd_inject_error;
int bsp_lcd_init(void) {return 1;}
void bsp_lcd_cs(int active) {lcd_selected=(uint8_t)active;}
void bsp_lcd_dc(int data) {lcd_data=(uint8_t)data;}
void bsp_lcd_reset(int released) {(void)released;}
void bsp_lcd_backlight(int on) {(void)on;}
void bsp_lcd_delay_ms(uint32_t ms) {(void)ms;}
uint32_t bsp_lcd_errors(void) {return lcd_errors;}
int bsp_lcd_write(const uint8_t *data,size_t size) {
    lcd_writes++;if(lcd_inject_error) {lcd_inject_error=0;lcd_errors++;return 0;}if(!lcd_selected) return 0;
    while(size--) {unsigned byte=*data++;
        if(!lcd_data) {lcd_command=(uint8_t)byte;argument_count=0;if(byte==0x2C) {lcd_x=window[0];lcd_y=window[2];pixel_half=0;}}
        else if(lcd_command==0x2A || lcd_command==0x2B) {if(argument_count<4) arguments[argument_count++]=(uint8_t)byte;if(argument_count==4) {unsigned start=(arguments[0]<<8)|arguments[1],end=(arguments[2]<<8)|arguments[3];unsigned index=lcd_command==0x2A?0:2;window[index]=(uint16_t)start;window[index+1]=(uint16_t)end;}}
        else if(lcd_command==0x36) {lcd_madctl=(uint8_t)byte;lcd_width=(byte&0x20U)?160U:128U;lcd_height=(byte&0x20U)?128U:160U;lcd_xstart=(byte&0x20U)?1U:2U;lcd_ystart=(byte&0x20U)?2U:1U;}
        else if(lcd_command==0x2C) {if(!pixel_half) {pixel_high=byte;pixel_half=1;}else {if(lcd_x>=lcd_xstart && lcd_x<lcd_xstart+lcd_width && lcd_y>=lcd_ystart && lcd_y<lcd_ystart+lcd_height) lcd[(lcd_y-lcd_ystart)*lcd_width+lcd_x-lcd_xstart]=(uint16_t)((pixel_high<<8)|byte);else lcd_outside++;
            pixel_half=0;if(++lcd_x>window[1]) {lcd_x=window[0];lcd_y++;}}}
    }return 1;
}
static unsigned colored_pixels(unsigned x,unsigned y,unsigned width,unsigned height,uint16_t color) {
    unsigned count=0;for(unsigned row=y;row<y+height;row++) for(unsigned col=x;col<x+width;col++) if(lcd[row*lcd_width+col]==color) count++;return count;
}
static void display(void) {
    iot_snapshot_t s={0};s.config_save_ok=1;s.report_interval=10;s.sensor_valid=1;s.temperature_milli=25345;s.humidity_milli=56123;s.mqtt_connected=s.network_registered=s.sim_ready=1;s.csq=20;s.cloud_configured=1;
    CHECK(snapshot_fix(&s));ui_renderer_init();
    CHECK(ST7735_GetWidth()==160 && ST7735_GetHeight()==128 && (lcd_madctl&0x20U));
    CHECK(ST7735_TextWidth("纬度 -90.0000000")==116 && ST7735_TextWidth("经度 -180.0000000")==123);
    ST7735_FillScreen(ST7735_BLACK);ST7735_DrawText(128,112,"上下",ST7735_WHITE,ST7735_BLACK);
    CHECK(colored_pixels(128,112,32,16,ST7735_WHITE)>20);
    /* The top horizontal stroke of 下 was missing in the old generated font. */
    CHECK(colored_pixels(144,112,16,2,ST7735_WHITE)>=12);
    ST7735_DrawTextWithin(140,112,16,"上下",ST7735_RED,ST7735_BLACK);
    CHECK(colored_pixels(140,112,16,16,ST7735_RED)>0 && !colored_pixels(156,112,4,16,ST7735_RED));
    unsigned before=lcd_writes;ST7735_DrawText(144,113,"下",ST7735_WHITE,ST7735_BLACK);CHECK(before==lcd_writes);
    ST7735_SetRotation(ST7735_ROTATION_270);CHECK(ST7735_GetWidth()==160 && ST7735_GetHeight()==128);
    ST7735_DrawText(144,112,"下",ST7735_WHITE,ST7735_BLACK);CHECK(colored_pixels(144,112,16,2,ST7735_WHITE)>=12);
    ui_renderer_init();
    for(unsigned page=0;page<4;page++) {s.page=(uint8_t)page;ui_renderer_draw(&s);memcpy(framebuffers[page],lcd,sizeof(lcd));unsigned before=lcd_writes;ui_renderer_draw(&s);CHECK(before==lcd_writes);}
    s.page=3;s.editing=1;s.edit_interval=3600;s.config_pending=1;ui_renderer_draw(&s);memcpy(framebuffers[4],lcd,sizeof(lcd));
    s.page=0;s.editing=0;s.config_pending=0;s.sensor_valid=s.gnss_valid=s.mqtt_connected=0;s.csq=99;ui_renderer_draw(&s);memcpy(framebuffers[5],lcd,sizeof(lcd));
    s.page=1;s.gnss_valid=1;s.location.latitude_e7=-900000000;s.location.longitude_e7=-1800000000;s.altitude_cm=-100000;s.speed_cms=100000;ui_renderer_draw(&s);memcpy(framebuffers[6],lcd,sizeof(lcd));
    s.page=3;s.editing=1;s.edit_interval=5;s.config_pending=0;s.config_save_ok=0;ui_renderer_draw(&s);memcpy(framebuffers[7],lcd,sizeof(lcd));
    CHECK(!lcd_outside);s.edit_interval=8;lcd_inject_error=1;ui_renderer_draw(&s);before=lcd_writes;ui_renderer_draw(&s);CHECK(lcd_writes>before && lcd_errors==1);
    memcpy(framebuffers[0],lcd,sizeof(lcd));s.page=0;ui_renderer_draw(&s);s.page=3;ui_renderer_draw(&s);CHECK(!memcmp(framebuffers[0],lcd,sizeof(lcd)));
    /* A deliberately lost address command corrupts the window until recovery. */
    lcd_outside=0;
    s.page=0;s.editing=0;s.sensor_valid=1;s.temperature_milli=25345;s.humidity_milli=56123;s.mqtt_connected=1;ui_renderer_draw(&s);memcpy(framebuffers[0],lcd,sizeof(lcd));
    s.page=1;s.gnss_valid=0;s.location.source=s.location.valid=0;s.gnss_status.used=s.gnss_status.visible=s.gnss_status.cn0=s.gnss_status.hdop_centi=-1;
    s.gnss_status.phase=1;s.gnss_status.search_s=47;s.gnss_status.wifi=LOC_BUSY;s.gnss_status.cell=LOC_READY;s.config_save_ok=1;ui_renderer_draw(&s);memcpy(framebuffers[8],lcd,sizeof(lcd));
    s.page=2;s.sim_ready=s.network_registered=s.mqtt_connected=s.cloud_configured=0;s.csq=99;s.reports_ok=s.reports_failed=s.reconnects=0xFFFFFFFFU;
    ui_renderer_draw(&s);memcpy(framebuffers[9],lcd,sizeof(lcd));
    s.page=0;s.temperature_milli=-45000;s.humidity_milli=100000;s.report_interval=3600;
    ui_renderer_draw(&s);memcpy(framebuffers[10],lcd,sizeof(lcd));
    s.temperature_milli=130000;s.humidity_milli=0;s.report_interval=5;ui_renderer_draw(&s);memcpy(framebuffers[11],lcd,sizeof(lcd));
    s.page=2;ui_renderer_draw(&s);s.page=0;ui_renderer_draw(&s);CHECK(!memcmp(framebuffers[11],lcd,sizeof(lcd)));
    s.page=3;s.editing=0;s.report_interval=10;ui_renderer_draw(&s);memcpy(framebuffers[11],lcd,sizeof(lcd));
    s.editing=1;s.edit_interval=10;before=lcd_writes;ui_renderer_draw(&s);
    CHECK(lcd_writes>before && memcmp(framebuffers[11],lcd,sizeof(lcd)));memcpy(framebuffers[11],lcd,sizeof(lcd));
    before=lcd_writes;ui_renderer_draw(&s);CHECK(before==lcd_writes);
    /* Incremental status/value transitions must match a clean render exactly. */
    for(unsigned page=0;page<4;page++) {
        s.page=(uint8_t)page;s.editing=page==3;s.config_pending=0;s.config_save_ok=0;ui_renderer_draw(&s);
        s.sensor_valid=0;s.gnss_valid=0;s.mqtt_connected=0;s.sim_ready=0;s.csq=99;s.edit_interval=3600;ui_renderer_draw(&s);
        s.sensor_valid=1;s.gnss_valid=1;s.mqtt_connected=1;s.sim_ready=1;s.csq=31;s.edit_interval=5;s.config_save_ok=1;ui_renderer_draw(&s);
        memcpy(framebuffers[0],lcd,sizeof(lcd));s.page=(uint8_t)((page+1)%4);ui_renderer_draw(&s);s.page=(uint8_t)page;ui_renderer_draw(&s);
        CHECK(!memcmp(framebuffers[0],lcd,sizeof(lcd)));before=lcd_writes;ui_renderer_draw(&s);CHECK(before==lcd_writes);
    }
    CHECK(!lcd_outside);
    snapshot_fix(&s);s.page=1;s.editing=s.config_pending=0;s.location.source=LOC_WIFI;s.location.accuracy_m=-1;s.location.age_s=4;s.gnss_status.search_s=52;
    ui_renderer_draw(&s);memcpy(framebuffers[12],lcd,sizeof(lcd));s.location.valid=0;s.location.age_s=130;
    ui_renderer_draw(&s);memcpy(framebuffers[13],lcd,sizeof(lcd));s.location_details=1;s.gnss_status.agnss=LOC_READY;s.gnss_status.constellations=3;
    ui_renderer_draw(&s);memcpy(framebuffers[14],lcd,sizeof(lcd));s.location_details=0;s.location.valid=1;s.location.age_s=4;s.location.source=LOC_CELL;s.location.accuracy_m=700;s.location.accuracy_estimated=0;
    ui_renderer_draw(&s);memcpy(framebuffers[15],lcd,sizeof(lcd));
    /* Restore the normal home page used in the preview sheet. */
    s.page=0;s.editing=0;s.config_save_ok=1;s.report_interval=10;s.temperature_milli=25345;s.humidity_milli=56123;s.csq=20;
    ui_renderer_draw(&s);memcpy(framebuffers[0],lcd,sizeof(lcd));
}
void test_done(void) {for(;;) {}}
void test_uart_bsp(void);
void test_entry(void) {
    test_suite=0;utilities();test_suite=1;gnss_tests();test_suite=2;json_tests();test_suite=3;at_tests();test_suite=4;configuration();
    test_suite=5;keys();test_suite=6;sensors_and_state();test_suite=7;integration();test_suite=8;display();test_suite=9;test_uart_bsp();
    test_suite=10;location_tests();test_suite=11;adapter_tests();test_suite=12;scan_integration();test_done();
}
