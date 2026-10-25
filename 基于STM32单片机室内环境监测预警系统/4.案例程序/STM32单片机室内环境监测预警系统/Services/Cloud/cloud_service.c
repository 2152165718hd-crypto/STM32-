#include "Services/Cloud/cloud_service.h"
#include "Common/config_codec.h"
#include "Services/Cloud/cloud_codec.h"
#include "Common/text_format.h"
#include "BSP/esp_01s.h"
#include "onenet.h"
#include "stm32f1xx_hal.h"
#include <string.h>

static CloudStatus cloud_status;
const CloudStatus *Cloud_Status(void) { return &cloud_status; }
static void CredentialsStatus(void)
{
    cloud_status.credentials_ready=(uint8_t)(!ESP_CONFIG_HAS_PLACEHOLDER_CREDENTIALS && !ONENET_CONFIG_HAS_PLACEHOLDER_CREDENTIALS);
    cloud_status.configured=(uint8_t)(APP_CLOUD_ENABLE && cloud_status.credentials_ready);
}
#if APP_CLOUD_ENABLE
static const CloudCommandHandlers *command_handlers;
static const CloudInputs *active_inputs;
typedef struct { uint32_t utc; uint8_t event,mask,high,level,faults,time_valid; } QueuedEvent;
typedef struct { char id[14]; uint16_t code; uint8_t service,attempts; uint32_t expires; } QueuedReply;
static QueuedEvent events[4];
static QueuedReply replies[2];
static uint8_t event_head,event_count,reply_head,reply_count;
static uint8_t connected,dirty=1,groups,group,waiting,attempts,pending_event,prepared;
static uint32_t message_sequence,last_report,last_send,ack_at,deadline,seen_revision;
static char payload[512],pending_id[14];
static const char *const event_names[3]={"alarm_begin","alarm_upgrade","alarm_recover"};
/* Each reply is queued before applying a command; a saturated queue never silently
 * changes configuration. Busy sends retry on later loop calls for at most 10 s. */
static QueuedReply *ReserveReply(const char *id,uint8_t service)
{
    QueuedReply *r;
    if(reply_count==2) { cloud_status.dropped++; return 0; }
    r=&replies[(reply_head+reply_count)%2]; memset(r,0,sizeof(*r));
    (void)Text_Format(r->id,sizeof(r->id),"%s",id); r->service=service; r->expires=HAL_GetTick()+10000U;
    reply_count++; return r;
}
static void Set(const char *id,const OneNetJsonView_t *params)
{
    AppConfig draft; QueuedReply *r=ReserveReply(id,0);
    if(!r) return;
    r->code=(uint16_t)(active_inputs && command_handlers && command_handlers->commit_config && Config_ParseParams(params->data,params->len,active_inputs->config,&draft) && command_handlers->commit_config(&draft)?200:400);
    dirty=1;
}
static OneNetServiceHandleResult_t Mute(const OneNetServiceRequest_t *request,OneNetServiceReply_t *reply)
{
    uint8_t muted; QueuedReply *r=ReserveReply(request->id,1);
    (void)reply;
    if(!r) return ONENET_SERVICE_HANDLE_ASYNC;
    if(command_handlers && command_handlers->set_mute && Config_ParseMute(request->params.data,request->params.len,&muted)) { command_handlers->set_mute(muted); r->code=200; dirty=1; }
    else r->code=400;
    return ONENET_SERVICE_HANDLE_ASYNC;
}
static void Finish(uint8_t ok)
{
    if(ok<2) { if(ok) cloud_status.accepted++; else cloud_status.failed++; }
    waiting=0; attempts=0; prepared=0;
    if(pending_event) {
        if(event_count) { event_head=(uint8_t)((event_head+1)%4); event_count--; }
    } else if(groups) { group++; if(group==5) groups=0; }
    pending_event=0;
}
static void Reply(const OneNetReportReply_t *r)
{
    if(waiting && !strcmp(r->id,pending_id) &&
       r->type==(pending_event?ONENET_REPORT_REPLY_EVENT:ONENET_REPORT_REPLY_PROPERTY)) {
        cloud_status.reply_code=(uint32_t)r->code; Finish((uint8_t)(r->code==200));
    }
}
void Cloud_Init(const CloudCommandHandlers *handlers)
{
    command_handlers=handlers;
    CredentialsStatus();
    OneNet_RegisterPropertySetCallback(Set); OneNet_RegisterReportReplyCallback(Reply);
    (void)OneNet_RegisterServiceHandler("set_mute",Mute);
    if(cloud_status.configured) (void)OneNet_Init();
}
void Cloud_OnAlarm(const AlarmState *a,const SensorSnapshot *s)
{
    QueuedEvent *e;
    dirty=1;
    if(!a->event) return;
    if(event_count==4) { cloud_status.dropped++; return; }
    e=&events[(event_head+event_count)%4];
    e->event=a->event; e->mask=a->mask; e->high=a->high_mask; e->level=a->max_level;
    e->faults=(uint8_t)(SENSOR_ALL^s->valid_mask); e->time_valid=s->rtc_valid; e->utc=s->utc_seconds;
    event_count++;
}
static uint8_t SendReport(const CloudInputs *inputs)
{
    if(pending_event) {
        const QueuedEvent *e=&events[event_head]; AlarmState a={0}; char time[16];
        a.mask=e->mask; a.high_mask=e->high; a.max_level=e->level;
        (void)Cloud_BuildAlarm(payload,sizeof(payload),&a,e->faults,e->time_valid);
        (void)Text_Format(time,sizeof(time),"%lu000",(unsigned long)e->utc);
        return OneNet_PublishEventWithId(pending_id,event_names[e->event-1],payload,e->time_valid?time:0);
    } else {
        if(!Cloud_BuildProperties(payload,sizeof(payload),pending_id,group,inputs->sample,inputs->config,inputs->alarm,&inputs->values)) {
            /* All sensors invalid: omit the empty telemetry batch; status still reports faults. */
            Finish((uint8_t)(group==0 && !inputs->sample->valid_mask?2:0)); return 2;
        }
        return OneNet_PublishProperty(payload);
    }
}
static void Process(uint32_t now,const CloudInputs *inputs)
{
    uint8_t link,sent;
    if(!cloud_status.configured) return;
    OneNet_Process();
    cloud_status.wifi_connected=ESP_IsWifiConnected();
    cloud_status.mqtt_connected=OneNet_IsConnected();
    cloud_status.state=(uint8_t)OneNet_GetState();
    cloud_status.error=(uint8_t)OneNet_GetLastError();
    cloud_status.esp_diagnostic=ESP_DiagnosticState();
    link=cloud_status.mqtt_connected;
    if(!link) { connected=0; waiting=0; groups=0; attempts=0; prepared=0; dirty=1; return; }
    if(!connected) { connected=1; dirty=1; }
    if(seen_revision!=inputs->revision) { seen_revision=inputs->revision; dirty=1; }
    if(reply_count) {
        QueuedReply *r=&replies[reply_head];
        if((int32_t)(now-r->expires)>=0 || r->attempts>=3) {
            cloud_status.failed++; reply_head=(uint8_t)((reply_head+1)%2); reply_count--; return;
        }
        if(now-last_send<100) return;
        sent=r->service?OneNet_PublishServiceReply("set_mute",r->id,r->code,r->code==200?"success":"invalid",
            r->code==200?"{\"result\":true}":"{\"result\":false}"):OneNet_PublishPropertySetReply(r->id,r->code,r->code==200?"success":"invalid");
        last_send=now;
        if(sent) { reply_head=(uint8_t)((reply_head+1)%2); reply_count--; }
        else if(OneNet_GetLastError()!=ONENET_ERR_SEND_BUSY) r->attempts++;
        return;
    }
    if(waiting && now-ack_at<5000) return;
    if(waiting) {
        waiting=0;
        if(attempts>=3) { Finish(0); return; }
    }
    if(!prepared) {
        if(!groups && (dirty || now-last_report>=(uint32_t)inputs->config->report_seconds*1000U)) {
            groups=1; group=0; dirty=0; last_report=now;
        }
        if(!event_count && !groups) return;
        pending_event=(uint8_t)(event_count!=0);
        (void)Text_Format(pending_id,sizeof(pending_id),"%lu",(unsigned long)++message_sequence);
        deadline=now+20000U; prepared=1;
    }
    if((int32_t)(now-deadline)>=0) { Finish(0); return; }
    if(now-last_send<100) return;
    sent=SendReport(inputs); last_send=now;
    if(sent==1) { waiting=1; ack_at=now; attempts++; cloud_status.sent++; }
    else if(!sent && OneNet_GetLastError()!=ONENET_ERR_SEND_BUSY) { attempts++; if(attempts>=3) Finish(0); }
}
void Cloud_Process(uint32_t now,const CloudInputs *inputs)
{
    active_inputs=inputs;
    if(inputs) Process(now,inputs);
    active_inputs=0;
}
#else
void Cloud_Init(const CloudCommandHandlers *handlers) { (void)handlers; CredentialsStatus(); }
void Cloud_Process(uint32_t now,const CloudInputs *inputs) { (void)now; (void)inputs; }
void Cloud_OnAlarm(const AlarmState *a,const SensorSnapshot *s) { (void)a; (void)s; }
#endif
