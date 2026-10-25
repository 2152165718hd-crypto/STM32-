#include "App/Menu.h"
#include "Core/project_config.h"
#include "App/app.h"
#include "App/app_logic.h"
#include "Common/config_model.h"
#include "Common/date_time.h"
#include "Common/sensor_format.h"
#include "Services/Storage/storage_service.h"
#include "Common/config_codec.h"
#include "Services/Cloud/cloud_service.h"
#include "Services/Menu/MenuFramework.h"
#include "Common/text_format.h"
#include "Services/Sensor/sensor_service.h"
#include "Services/Time/time_service.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static uint8_t dashboard=1,data_page,dirty=1;
static uint32_t last_flip,last_render;
static uint32_t last_operation;
static char line[48];
static const char *const units[SENSOR_COUNT]={"C","%RH","ug/m3","hPa","%"};
static void Show(uint8_t y,const char *text) { OLED_ShowString(0,y,(char *)text,OLED_8X16); }
static void Format(uint8_t y,const char *fmt,...)
{
    va_list args; va_start(args,fmt); (void)Text_VFormat(line,sizeof(line),fmt,args); va_end(args); Show(y,line);
}
static void ValueAt(uint8_t x,uint8_t y,const SensorSnapshot *s,SensorId id)
{
    char value[20];
    if(!(s->valid_mask & (1U<<id))) { OLED_ShowString(x,y,"故障",OLED_8X16); return; }
    Sensor_FormatValue(value,sizeof(value),id,s->value[id]);
    (void)Text_Format(line,sizeof(line),"%s%s",value,units[id]); OLED_ShowString(x,y,line,OLED_8X16);
}
static void Overview(void)
{
    const DateTime *d=Time_DateTime(); const AlarmState *a=App_Alarm();
    Show(0,"总览");
    if(App_Sample()->rtc_valid) { (void)Text_Format(line,sizeof(line),"%02u:%02u:%02u",d->hour,d->minute,d->second); OLED_ShowString(40,0,line,OLED_8X16); }
    else OLED_ShowString(48,0,"未校时",OLED_8X16);
    Format(16,"风扇%s %s",App_Fan()?"开":"关",a->fan_forced?"报警接管":(App_Config()->fan_manual?"手动":"自动"));
    Format(32,"W:%u M:%u A:%u",(unsigned)Cloud_Status()->wifi_connected,(unsigned)Cloud_Status()->mqtt_connected,(unsigned)a->max_level);
    if(a->mask) Show(48,a->muted?"报警已消音":"确认进入菜单");
    else Show(48,App_Sample()->valid_mask==31?"数据正常":"传感器故障");
}
static void Data(uint8_t page)
{
    const SensorSnapshot *s=App_Sample();
    if(!page) { Overview(); return; }
    if(page==1) {
        Show(0,"温湿度"); Show(16,"温度"); ValueAt(40,16,s,SENSOR_TEMP);
        Show(32,"湿度"); ValueAt(40,32,s,SENSOR_HUMIDITY);
        Format(48,"采集%us %s",(unsigned)App_Config()->sample_seconds,App_Config()->display_manual?"手动":"自动");
    } else if(page==2) {
        Show(0,"数字气压"); ValueAt(0,16,s,SENSOR_PRESSURE); Format(32,"更新%lus",(unsigned long)((HAL_GetTick()-s->updated_ms[3])/1000)); Show(48,"确认进入菜单");
    } else if(page==3) {
        Show(0,"空气颗粒物"); ValueAt(0,16,s,SENSOR_PARTICLE); Format(32,"更新%lus",(unsigned long)((HAL_GetTick()-s->updated_ms[2])/1000)); Show(48,"确认进入菜单");
    } else {
        Show(0,"气体相对值"); ValueAt(0,16,s,SENSOR_GAS); Format(32,"ADC:%u",(unsigned)s->adc_raw);
        Format(48,"AO:%u.%03uV",(unsigned)(s->gas_ao_mv/1000),(unsigned)(s->gas_ao_mv%1000));
    }
}
uint8_t User_MenuDashboard(void) { return dashboard; }

static uint8_t warning_page,warning_sensor;
static const char *const sensor_labels[SENSOR_COUNT]={"温度","湿度","颗粒物","气压","气体"};
static AppConfig edit_config;
static int32_t edit_value;
static uint8_t editing,edit_field,edit_error;
static uint32_t edit_revision;
static uint16_t history_offset;
static uint8_t history_page,history_entered,clear_stage,time_editing,time_field;
static DateTime time_draft;
uint8_t User_MenuState(void) { return (uint8_t)(data_page|(dashboard?8:0)|(warning_page?16:0)|(editing?32:0)|(history_entered?64:0)); }

static void Edit(KeyEvent_t key,uint8_t *exit_flag,uint8_t field,const char *title)
{
    int32_t lo=0,hi=1,step=1;
    if(!editing || edit_field!=field) { edit_config=*App_Config(); edit_field=field; edit_value=Config_GetField(&edit_config,field); editing=1; edit_error=0; edit_revision=App_Revision(); }
    if(field<10) { lo=Config_Minimum[field/2]; hi=Config_Maximum[field/2]; step=field/2==0?10:(field/2==2?1:100); }
    else if(field==10) { lo=2; hi=60; }
    else if(field==11) { lo=10; hi=3600; step=10; }
    else if(field==12) { lo=2; hi=3600; }
    if(key==KEY_BACK) { editing=0; *exit_flag=1; return; }
    if(key==KEY_UP && edit_value<=hi-step) edit_value+=step;
    if(key==KEY_DOWN && edit_value>=lo+step) edit_value-=step;
    if(key==KEY_ENTER) {
        Config_SetField(&edit_config,field,edit_value);
        if(edit_revision!=App_Revision()) edit_error=2;
        else if(App_CommitConfig(&edit_config)) { editing=0; *exit_flag=1; return; }
        else edit_error=1;
    }
    if(key!=KEY_NONE) return;
    Show(0,title);
    if(field<10) { char value[20]; Sensor_FormatValue(value,sizeof(value),(SensorId)(field/2),edit_value); Format(16,"%s%s",value,units[field/2]); }
    else if(field<13) Format(16,"%lds",(long)edit_value);
    else Show(16,field<15?(edit_value?"手动":"自动"):(edit_value?"打开":"关闭"));
    Show(32,edit_error==1?"参数不合法":(edit_error==2?"参数已更新":"上下调整")); Show(48,"确认保存");
}
#define EDITOR(name,id,caption) static void name(KeyEvent_t k,uint8_t *e) { Edit(k,e,id,caption); }
EDITOR(TempLow,0,"温度下限") EDITOR(TempHigh,1,"温度上限")
EDITOR(RhLow,2,"湿度下限") EDITOR(RhHigh,3,"湿度上限")
EDITOR(PmLow,4,"颗粒下限") EDITOR(PmHigh,5,"颗粒上限")
EDITOR(PressureLow,6,"气压下限") EDITOR(PressureHigh,7,"气压上限")
EDITOR(GasLow,8,"气体下限") EDITOR(GasHigh,9,"气体上限")
EDITOR(SamplePeriod,10,"采集周期") EDITOR(RecordPeriod,11,"记录周期") EDITOR(ReportPeriod,12,"上报周期")
EDITOR(DisplayMode,13,"显示模式") EDITOR(FanMode,14,"风扇模式") EDITOR(FanSwitch,15,"手动风扇") EDITOR(BuzzerSwitch,16,"手动蜂鸣")
static void DataPage(KeyEvent_t key,uint8_t *exit_flag,uint8_t page)
{ if(key==KEY_BACK) *exit_flag=1; else if(key==KEY_NONE) Data(page); }
#define DATA_PAGE(name,id) static void name(KeyEvent_t k,uint8_t *e) { DataPage(k,e,id); }
DATA_PAGE(OverviewPage,0) DATA_PAGE(TempPage,1) DATA_PAGE(PressurePage,2) DATA_PAGE(PmPage,3) DATA_PAGE(GasPage,4)
static void WarningDraw(void)
{
    AlarmState *a=App_Alarm(); uint8_t n;
    Show(0,a->muted?"警告已消音":"警告提醒");
    if(!a->mask) { Show(16,"当前无异常"); Show(48,"返回退出"); return; }
    for(n=0;n<5 && !(a->mask&(1U<<warning_sensor));n++) warning_sensor=(uint8_t)((warning_sensor+1)%5);
    Format(16,"%s%s %u级",sensor_labels[warning_sensor],a->direction[warning_sensor]>0?"高":"低",(unsigned)a->level[warning_sensor]);
    ValueAt(0,32,App_Sample(),(SensorId)warning_sensor);
    { char value[20]; Sensor_FormatValue(value,sizeof(value),(SensorId)warning_sensor,a->direction[warning_sensor]>0?App_Config()->limit[warning_sensor].high:App_Config()->limit[warning_sensor].low); Format(48,"限%s%s",value,units[warning_sensor]); }
}
static void WarningInput(KeyEvent_t key)
{
    if(key==KEY_ENTER) App_SetMute((uint8_t)!App_Alarm()->muted);
    if(key==KEY_UP || key==KEY_DOWN) { uint8_t n; for(n=0;n<5;n++) { warning_sensor=(uint8_t)((warning_sensor+(key==KEY_UP?4:1))%5); if(App_Alarm()->mask&(1U<<warning_sensor)) break; } }
}
static void WarningPage(KeyEvent_t key,uint8_t *exit_flag)
{ if(key==KEY_BACK) *exit_flag=1; else if(key==KEY_NONE) WarningDraw(); else WarningInput(key); }
static void ActuatorPage(KeyEvent_t key,uint8_t *exit_flag)
{
    if(key==KEY_BACK) *exit_flag=1; if(key!=KEY_NONE) return;
    Show(0,"执行器状态"); Format(16,"风扇:%s",App_Fan()?"开":"关");
    Show(32,App_Alarm()->fan_forced?"报警接管":(App_Config()->fan_manual?"手动模式":"自动模式")); Format(48,"蜂鸣:%s",App_Buzzer()?"开":"关");
}
static void WifiPage(KeyEvent_t key,uint8_t *exit_flag)
{
    if(key==KEY_BACK) *exit_flag=1; if(key!=KEY_NONE) return;
    Show(0,"WiFi状态"); Show(16,(!Cloud_Status()->credentials_ready)?"参数待配置":"参数已配置");
    Format(32,"W:%u M:%u S:%u",(unsigned)Cloud_Status()->wifi_connected,(unsigned)Cloud_Status()->mqtt_connected,(unsigned)Cloud_Status()->state); Format(48,"回执:%lu 错:%u",(unsigned long)Cloud_Status()->reply_code,(unsigned)Cloud_Status()->error);
}
static void StoragePage(KeyEvent_t key,uint8_t *exit_flag)
{
    static uint8_t page;
    const StorageStatus *st=Storage_Status(); DateTime date;
    if(key==KEY_BACK) *exit_flag=1; if(key==KEY_ENTER) page=(uint8_t)((page+1)%3); if(key!=KEY_NONE) return;
    Show(0,"存储信息");
    if(!page) { Format(16,"%u/992条",(unsigned)st->count); Show(32,!st->ready?"扫描中":(st->online?(st->config_pending?"保存中":"存储正常"):"存储故障")); Format(48,"错误:%lu",(unsigned long)st->errors); }
    else {
        uint32_t utc=page==1?st->first_utc:st->last_utc; Show(16,page==1?"最早记录":"最新记录");
        if(!utc) { Show(32,"未校时或无记录"); return; } Date_FromUtc(utc,&date);
        Format(32,"%04u-%02u-%02u",date.year,date.month,date.day); Format(48,"%02u:%02u:%02u",date.hour,date.minute,date.second);
    }
}
static void HistoryPage(KeyEvent_t key,uint8_t *exit_flag)
{
    const HistoryRecord *r;
    if(!history_entered) { history_offset=0; history_page=0; history_entered=1; }
    if(history_entered==1 && Storage_RequestHistory(0)) history_entered=2;
    if(key==KEY_BACK) { history_entered=0; *exit_flag=1; return; }
    if(key==KEY_DOWN && history_offset+1<Storage_Status()->count) { history_offset++; (void)Storage_RequestHistory(history_offset); }
    if(key==KEY_UP && history_offset) { history_offset--; (void)Storage_RequestHistory(history_offset); }
    if(key==KEY_ENTER) history_page=(uint8_t)((history_page+1)%3); if(key!=KEY_NONE) return;
    Show(0,"历史记录"); r=Storage_CurrentHistory();
    if(!r) { Show(16,Storage_Status()->count?"读取中":"暂无记录"); return; }
    if(!history_page) {
        DateTime d; Format(16,"第%u/%u条",(unsigned)(history_offset+1),(unsigned)Storage_Status()->count);
        if(r->sample.rtc_valid) { Date_FromUtc(r->sample.utc_seconds,&d); Format(32,"%04u-%02u-%02u",d.year,d.month,d.day); Format(48,"%02u:%02u:%02u",d.hour,d.minute,d.second); }
        else { Show(32,"未校时"); Format(48,"报警:%u 风:%u",(unsigned)r->level,(unsigned)r->fan); }
    } else if(history_page==1) {
        Show(16,"温"); ValueAt(24,16,&r->sample,SENSOR_TEMP); Show(32,"湿"); ValueAt(24,32,&r->sample,SENSOR_HUMIDITY); Show(48,"颗粒"); ValueAt(40,48,&r->sample,SENSOR_PARTICLE);
    } else {
        Show(16,"压"); ValueAt(24,16,&r->sample,SENSOR_PRESSURE); Show(32,"气"); ValueAt(24,32,&r->sample,SENSOR_GAS); Format(48,"报警%u 风%u 音%u",r->level,r->fan,r->muted);
    }
}
static void ClearPage(KeyEvent_t key,uint8_t *exit_flag)
{
    if(key==KEY_BACK) { clear_stage=0; *exit_flag=1; return; }
    if(key==KEY_ENTER) { if(!clear_stage) clear_stage=1; else if(clear_stage==1) clear_stage=Storage_ClearHistory()?2:3; }
    if(key!=KEY_NONE) return;
    Show(0,"清空历史"); Show(16,clear_stage==0?"确认申请清空":(clear_stage==1?"再次确认清空":(clear_stage==3?"存储忙请返回":(Storage_Status()->clearing?"正在保存":"清空完成")))); Show(48,"返回取消");
}
static void TimePage(KeyEvent_t key,uint8_t *exit_flag)
{
    const DateTime *d=Time_DateTime();
    if(key==KEY_BACK) *exit_flag=1; if(key!=KEY_NONE) return;
    Show(0,"北京时间"); Format(16,"%04u-%02u-%02u",d->year,d->month,d->day); Format(32,"%02u:%02u:%02u",d->hour,d->minute,d->second); Show(48,App_Sample()->rtc_valid?"RTC正常":"RTC未校时");
}
static void TimeEdit(KeyEvent_t key,uint8_t *exit_flag)
{
    static const char *const fields[6]={"年","月","日","时","分","秒"}; uint16_t value,lo,hi;
    if(!time_editing) { time_draft=*Time_DateTime(); if(!Date_Valid(&time_draft)) { memset(&time_draft,0,sizeof(time_draft)); time_draft.year=2026; time_draft.month=10; time_draft.day=9; } time_field=0; time_editing=1; edit_error=0; }
    switch(time_field) { case 0:value=time_draft.year; lo=2000; hi=2099; break; case 1:value=time_draft.month; lo=1; hi=12; break;
    case 2:value=time_draft.day; lo=1; hi=Date_DaysInMonth(time_draft.year,time_draft.month); break; case 3:value=time_draft.hour; lo=0; hi=23; break;
    case 4:value=time_draft.minute; lo=0; hi=59; break; default:value=time_draft.second; lo=0; hi=59; break; }
    if(key==KEY_BACK) { time_editing=0; *exit_flag=1; return; }
    if(key==KEY_UP) value=value<hi?(uint16_t)(value+1):lo; if(key==KEY_DOWN) value=value>lo?(uint16_t)(value-1):hi;
    switch(time_field) { case 0:time_draft.year=value; break; case 1:time_draft.month=(uint8_t)value; break; case 2:time_draft.day=(uint8_t)value; break;
    case 3:time_draft.hour=(uint8_t)value; break; case 4:time_draft.minute=(uint8_t)value; break; default:time_draft.second=(uint8_t)value; break; }
    if(time_draft.day>Date_DaysInMonth(time_draft.year,time_draft.month)) time_draft.day=Date_DaysInMonth(time_draft.year,time_draft.month);
    if(key==KEY_ENTER) { if(time_field<5) time_field++; else if(Time_SetTime(&time_draft)) { time_editing=0; *exit_flag=1; return; } else edit_error=1; }
    if(key!=KEY_NONE) return;
    Show(0,"手动校时"); Format(16,"%s:%u",fields[time_field],(unsigned)value); Show(32,edit_error?"校时失败":"上下调整"); Show(48,time_field<5?"确认下一项":"确认写入");
}
static const MF_Item_t temp_items[]={MF_CUSTOM_PAGE("下限",TempLow),MF_CUSTOM_PAGE("上限",TempHigh)}; MF_DEFINE_MENU(temp_menu,"温度阈值",temp_items);
static const MF_Item_t rh_items[]={MF_CUSTOM_PAGE("下限",RhLow),MF_CUSTOM_PAGE("上限",RhHigh)}; MF_DEFINE_MENU(rh_menu,"湿度阈值",rh_items);
static const MF_Item_t pm_items[]={MF_CUSTOM_PAGE("下限",PmLow),MF_CUSTOM_PAGE("上限",PmHigh)}; MF_DEFINE_MENU(pm_menu,"颗粒阈值",pm_items);
static const MF_Item_t pressure_items[]={MF_CUSTOM_PAGE("下限",PressureLow),MF_CUSTOM_PAGE("上限",PressureHigh)}; MF_DEFINE_MENU(pressure_menu,"气压阈值",pressure_items);
static const MF_Item_t gas_items[]={MF_CUSTOM_PAGE("下限",GasLow),MF_CUSTOM_PAGE("上限",GasHigh)}; MF_DEFINE_MENU(gas_menu,"气体阈值",gas_items);
static const MF_Item_t data_items[]={MF_CUSTOM_PAGE("总览",OverviewPage),MF_CUSTOM_PAGE("温湿度",TempPage),MF_CUSTOM_PAGE("空气颗粒物",PmPage),MF_CUSTOM_PAGE("数字气压",PressurePage),MF_CUSTOM_PAGE("气体相对值",GasPage),MF_CUSTOM_PAGE("采集周期",SamplePeriod),MF_CUSTOM_PAGE("显示模式",DisplayMode)}; MF_DEFINE_MENU(data_menu,"数据界面",data_items);
static const MF_Item_t threshold_items[]={MF_SUBMENU("温度",&temp_menu),MF_SUBMENU("湿度",&rh_menu),MF_SUBMENU("颗粒物",&pm_menu),MF_SUBMENU("气压",&pressure_menu),MF_SUBMENU("气体",&gas_menu)}; MF_DEFINE_MENU(threshold_menu,"阈值调控",threshold_items);
static const MF_Item_t actuator_items[]={MF_CUSTOM_PAGE("实际状态",ActuatorPage),MF_CUSTOM_PAGE("风扇模式",FanMode),MF_CUSTOM_PAGE("手动风扇",FanSwitch),MF_CUSTOM_PAGE("手动蜂鸣",BuzzerSwitch),MF_ACTION("LED顺序测试",App_StartLedTest)}; MF_DEFINE_MENU(actuator_menu,"执行器开关",actuator_items);
static const MF_Item_t wifi_items[]={MF_CUSTOM_PAGE("连接状态",WifiPage),MF_CUSTOM_PAGE("上报周期",ReportPeriod)}; MF_DEFINE_MENU(wifi_menu,"WiFi状态",wifi_items);
static const MF_Item_t storage_items[]={MF_CUSTOM_PAGE("存储状态",StoragePage),MF_CUSTOM_PAGE("历史浏览",HistoryPage),MF_CUSTOM_PAGE("记录周期",RecordPeriod),MF_CUSTOM_PAGE("清空历史",ClearPage)}; MF_DEFINE_MENU(storage_menu,"存储信息",storage_items);
static const MF_Item_t time_items[]={MF_CUSTOM_PAGE("当前时间",TimePage),MF_CUSTOM_PAGE("手动校时",TimeEdit)}; MF_DEFINE_MENU(time_menu,"时间",time_items);
static const MF_Item_t warning_items[]={MF_CUSTOM_PAGE("活动异常",WarningPage)}; MF_DEFINE_MENU(warning_menu,"警告",warning_items);
static const MF_Item_t root_items[]={MF_SUBMENU("数据界面",&data_menu),MF_SUBMENU("阈值调控",&threshold_menu),MF_SUBMENU("执行器开关",&actuator_menu),MF_SUBMENU("WiFi状态",&wifi_menu),MF_SUBMENU("存储信息",&storage_menu),MF_SUBMENU("时间",&time_menu),MF_SUBMENU("警告",&warning_menu)}; MF_DEFINE_MENU(root_menu,"主菜单",root_items);
static uint8_t carousel=1;
void User_MenuHome(void)
{
    dashboard=1; warning_page=0; editing=0; time_editing=0; history_entered=0; clear_stage=0; carousel=1;
    data_page=0; last_flip=HAL_GetTick(); MF_Start(&root_menu); dirty=1;
}
void User_MenuInit(void) { MF_SetCursorStyle(MF_CURSOR_REVERSE); User_MenuHome(); last_operation=HAL_GetTick(); }
void User_MenuProcess(KeyEvent_t key,uint32_t now)
{
    if(App_Alarm()->notify) {
        App_Alarm()->notify=0; editing=0; time_editing=0; history_entered=0; clear_stage=0;
        warning_page=1; MF_Start(&root_menu); last_operation=now; dirty=1;
    }
    if(key!=KEY_NONE) { last_operation=last_flip=now; dirty=1; carousel=0; }
    if(key==KEY_BACK_LONG) { User_MenuHome(); return; }
    if(key==KEY_ENTER_LONG) { App_SetMute(1); MF_Invalidate(); return; }
    if(warning_page) { if(key==KEY_BACK) { warning_page=0; dirty=1; MF_Invalidate(); } else WarningInput(key); }
    else if(dashboard) {
        if(key==KEY_UP) data_page=(uint8_t)((data_page+4)%5);
        if(key==KEY_DOWN) data_page=(uint8_t)((data_page+1)%5);
        if(key==KEY_ENTER) { dashboard=0; MF_Start(&root_menu); }
        if(key==KEY_BACK) data_page=0;
    } else {
        if(key==KEY_BACK && MF_GetNavDepth()==0 && MF_GetCurrentMenu()==&root_menu) User_MenuHome();
        else MF_Process(key);
    }
    if(!App_Config()->display_manual && now-last_operation>=30000) { carousel=1; if(!dashboard) User_MenuHome(); }
    if(!App_Config()->display_manual && carousel && dashboard && !warning_page && now-last_flip>=5000) { data_page=(uint8_t)((data_page+1)%5); last_flip=now; dirty=1; }
}
void User_MenuRender(uint32_t now)
{
    if(dirty || now-last_render>=1000) {
        if(warning_page || dashboard) { OLED_Clear(); if(warning_page) WarningDraw(); else Data(data_page); OLED_Update(); }
        else { MF_Invalidate(); MF_Render(); }
        dirty=0; last_render=now;
    }
}
