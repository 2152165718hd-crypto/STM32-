#include "Services/Cloud/cloud_service.h"
#include "Common/config_model.h"
#include "App/app_logic.h"
#include "Services/Storage/storage_service.h"
#include "onenet.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { checks++; if(!(x)) { printf("FAIL %d: %s\n",__LINE__,#x); exit(1); } } while(0)
static unsigned checks;
static AppConfig config;
static AlarmState alarm;
static SensorSnapshot sample;
static StorageStatus storage;
static uint32_t tick,revision,published,event_published;
static uint8_t link=1,busy,commit_allowed=1;
static uint16_t set_code,service_code;
static char report_id[14],last_event[32];
static OneNetError_t error;
static OneNet_PropertySetCallback_t set_callback;
static OneNet_ReportReplyCallback_t reply_callback;
static OneNet_ServiceHandler_t service_callback;
uint32_t HAL_GetTick(void) { return tick; }
uint8_t Fan(void) { return alarm.fan_forced || (config.fan_manual && config.fan_on); }
uint8_t Commit(const AppConfig *c) { if(!commit_allowed || !Config_Validate(c)) return 0; config=*c; revision++; return 1; }
void Mute(uint8_t m) { Alarm_Mute(&alarm,m); revision++; }
uint8_t OneNet_Init(void) { return 1; }
static const char *pending_set_id;
static OneNetJsonView_t pending_params;
static OneNetServiceRequest_t *pending_service;
void OneNet_Process(void)
{
    if(pending_set_id) { set_callback(pending_set_id,&pending_params); pending_set_id=0; }
    if(pending_service) {
        OneNetServiceReply_t reply={0};
        CHECK(service_callback(pending_service,&reply)==ONENET_SERVICE_HANDLE_ASYNC);
        pending_service=0;
    }
}
static void QueueSet(const char *id,const OneNetJsonView_t *params)
{ pending_set_id=id; pending_params=*params; }
uint8_t ESP_IsWifiConnected(void) { return link; }
uint32_t ESP_DiagnosticState(void) { return 0x1234; }
OneNetState_t OneNet_GetState(void) { return link?ONENET_STATE_READY:ONENET_STATE_NET_WAIT; }
uint8_t OneNet_IsConnected(void) { return link; }
OneNetError_t OneNet_GetLastError(void) { return error; }
void OneNet_RegisterPropertySetCallback(OneNet_PropertySetCallback_t c) { set_callback=c; }
void OneNet_RegisterReportReplyCallback(OneNet_ReportReplyCallback_t c) { reply_callback=c; }
uint8_t OneNet_RegisterServiceHandler(const char *id,OneNet_ServiceHandler_t c) { CHECK(!strcmp(id,"set_mute")); service_callback=c; return 1; }
static uint8_t CanSend(void) { error=busy?ONENET_ERR_SEND_BUSY:ONENET_ERR_NONE; return (uint8_t)!busy; }
uint8_t OneNet_PublishProperty(const char *json)
{
    const char *id; unsigned n=0;
    if(!CanSend()) return 0;
    CHECK(strlen(json)<512); id=strstr(json,"\"id\":\""); CHECK(id!=0); id+=6;
    while(*id && *id!='"' && n<13) report_id[n++]=*id++;
    report_id[n]=0; published++; return 1;
}
uint8_t OneNet_PublishEventWithId(const char *id,const char *name,const char *value,const char *time)
{
    if(!CanSend()) return 0;
    CHECK(value[0]=='{' && (!time || strlen(time)==13));
    strcpy(report_id,id); strcpy(last_event,name); event_published++; return 1;
}
uint8_t OneNet_PublishPropertySetReply(const char *id,int32_t code,const char *msg)
{ (void)id; (void)msg; if(!CanSend()) return 0; set_code=(uint16_t)code; return 1; }
uint8_t OneNet_PublishServiceReply(const char *name,const char *id,int32_t code,const char *msg,const char *data)
{ (void)name; (void)id; (void)msg; CHECK(data[0]=='{'); if(!CanSend()) return 0; service_code=(uint16_t)code; return 1; }
static void Step(void) {
    CloudInputs inputs={&sample,&config,&alarm,{storage.count,Fan(),0,0,(uint8_t)!storage.online,storage.config_pending},revision};
    tick+=100; Cloud_Process(tick,&inputs);
}
static void Ack(uint8_t event,int code)
{ OneNetReportReply_t r={0}; strcpy(r.id,report_id); r.type=event?ONENET_REPORT_REPLY_EVENT:ONENET_REPORT_REPLY_PROPERTY; r.code=code; reply_callback(&r); }
int main(void)
{
    unsigned i; uint32_t failures,saved_revision,old_published;
    OneNetJsonView_t params; OneNetServiceRequest_t request={0};
    Config_Default(&config); sample.valid_mask=31; sample.rtc_valid=1; sample.utc_seconds=1791510000;
    sample.value[0]=2550; sample.value[1]=7000; sample.value[2]=20; sample.value[3]=101300; sample.value[4]=100;
    storage.online=1; storage.ready=1;
    { static const CloudCommandHandlers handlers={Commit,Mute}; Cloud_Init(&handlers); } CHECK(Cloud_Status()->configured && Cloud_Status()->credentials_ready && set_callback && reply_callback && service_callback);
    for(i=0;i<5;i++) { Step(); Ack(0,200); }
    CHECK(published==5 && Cloud_Status()->accepted==5);
    saved_revision=revision; params.data="{\"temperature_high\":5}"; params.len=(uint16_t)strlen(params.data);
    QueueSet("100",&params); Step(); CHECK(revision==saved_revision && set_code==400);
    params.data="{\"fan_mode\":1,\"fan_manual_on\":true}"; params.len=(uint16_t)strlen(params.data);
    commit_allowed=0; QueueSet("denied",&params); Step();
    CHECK(revision==saved_revision && !config.fan_on && set_code==400);
    commit_allowed=1;
    QueueSet("101",&params); Step(); CHECK(config.fan_on && config.fan_manual && revision==saved_revision+1 && set_code==200 && Fan());
    strcpy(request.id,"102"); request.params.data="{\"muted\":true}"; request.params.len=14;
    alarm.mask=4; alarm.fan_forced=1;
    pending_service=&request; Step(); CHECK(alarm.muted && service_code==200 && Fan());
    request.params.data="{\"muted\":2}"; request.params.len=(uint16_t)strlen(request.params.data);
    pending_service=&request; Step(); CHECK(alarm.muted && service_code==400);
    saved_revision=revision;
    set_callback("outside-process",&params); Step();
    CHECK(revision==saved_revision && set_code==400); /* Inputs were released. */
    { OneNetReportReply_t unrelated={0}; uint32_t accepted=Cloud_Status()->accepted;
      strcpy(unrelated.id,"unrelated"); unrelated.type=ONENET_REPORT_REPLY_PROPERTY; unrelated.code=200;
      reply_callback(&unrelated); CHECK(Cloud_Status()->accepted==accepted); }
    /* Reply id matching, bounded retries, and congestion deadlines. */
    Step(); failures=Cloud_Status()->failed; busy=1;
    for(i=0;i<210;i++) Step();
    CHECK(Cloud_Status()->failed>failures); busy=0;
    link=0; Step(); link=1; old_published=published;
    for(i=0;i<5;i++) { Step(); Ack(0,200); }
    CHECK(published==old_published+5);
    alarm.event=1; alarm.high_mask=4; alarm.max_level=1; Cloud_OnAlarm(&alarm,&sample);
    Step(); CHECK(event_published==1 && !strcmp(last_event,"alarm_begin")); Ack(1,200);
    for(i=0;i<5;i++) Cloud_OnAlarm(&alarm,&sample);
    CHECK(Cloud_Status()->dropped==1);
    for(i=0;i<4;i++) { Step(); Ack(1,200); }
    CHECK(event_published==5);
    puts("PASS cloud callbacks, atomic config, mute, busy deadlines, reconnect, events");
    return 0;
}
