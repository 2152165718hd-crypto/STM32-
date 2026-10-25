#include "Services/Storage/storage_service.h"
#include "Common/config_model.h"
#include "BSP/at24c256.h"
#include <string.h>

static StorageStatus storage_status;
static AppConfig desired_config;
static HistoryRecord current_history;
static uint8_t config_bytes[128],write_bytes[32],record_queue[4][32];
static uint8_t state,config_slot,write_slot,job,queue_head,queue_count,overwriting;
static uint16_t scan_index,newest_index,next_index,history_index,history_skip,history_scanned;
static uint16_t oldest_index,oldest_probe;
static uint32_t epoch,desired_epoch,config_generation,write_generation,first_sequence,retry_at;
static uint8_t history_requested,oldest_pending;

static uint16_t Address(uint16_t index) { return (uint16_t)(1024+index*32); }
static uint8_t ReadRecord(uint16_t index,HistoryRecord *r)
{
    uint8_t bytes[32];
    if(!AT24C256_Read(Address(index),bytes,32)) return 0;
    return (uint8_t)(History_DecodeDisk(bytes,r) && r->epoch==epoch);
}
static void StartScan(void)
{
    scan_index=0; storage_status.ready=0; storage_status.count=0; storage_status.first_utc=0; storage_status.last_utc=0;
    storage_status.history_sequence=0; first_sequence=0; newest_index=0; next_index=0; state=10;
}
void Storage_Init(AppConfig *config)
{
    AppConfig candidate; uint32_t seq,ep; uint8_t slot,found=0;
    memset(&storage_status,0,sizeof(storage_status)); queue_count=0; queue_head=0; state=0;
    epoch=1; desired_epoch=1; config_slot=1; config_generation=0; history_requested=0; oldest_pending=0;
    Config_Default(config);
    for(slot=0;slot<2;slot++) {
        if(AT24C256_Read((uint16_t)(slot*128),config_bytes,128)) {
            storage_status.online=1;
            if(Config_DecodeDisk(config_bytes,&candidate,&seq,&ep) && (!found || (int32_t)(seq-storage_status.config_sequence)>0)) {
                *config=candidate; storage_status.config_sequence=seq; epoch=ep; config_slot=slot; found=1;
            }
        } else storage_status.errors++;
    }
    desired_config=*config; desired_epoch=epoch;
    if(!found) { storage_status.config_pending=1; config_generation=1; }
    retry_at=0; StartScan();
}
uint8_t Storage_RequestConfig(const AppConfig *config)
{
    if(!Config_Validate(config)) return 0;
    desired_config=*config; config_generation++; storage_status.config_pending=1; return 1;
}
uint8_t Storage_ClearHistory(void)
{
    if(!storage_status.ready || storage_status.clearing || storage_status.config_pending || state || AT24C256_Busy()) return 0;
    desired_epoch=epoch+1; if(!desired_epoch) desired_epoch=1;
    storage_status.clearing=1; storage_status.config_pending=1; config_generation++; return 1;
}
void Storage_Append(const SensorSnapshot *s,const AlarmState *alarm,uint8_t fan,uint8_t buzzer)
{
    HistoryRecord r;
    if(queue_count==4) { storage_status.dropped++; return; }
    memset(&r,0,sizeof(r)); r.sample=*s; r.alarm_mask=alarm->mask; r.high_mask=alarm->high_mask;
    r.level=alarm->max_level; r.muted=alarm->muted; r.fan=fan; r.buzzer=buzzer; r.forced=alarm->fan_forced;
    History_EncodeDisk(record_queue[(queue_head+queue_count)%4],&r); queue_count++;
}
uint8_t Storage_RequestHistory(uint16_t offset)
{
    if(!storage_status.ready || offset>=storage_status.count || storage_status.clearing) return 0;
    history_index=newest_index; history_skip=offset; history_scanned=0;
    storage_status.history_ready=0; history_requested=1; return 1;
}
const HistoryRecord *Storage_CurrentHistory(void) { return storage_status.history_ready?&current_history:0; }
const StorageStatus *Storage_Status(void) { return &storage_status; }

static void Failed(uint32_t now)
{
    uint8_t failed_job=job;
    storage_status.errors++; storage_status.online=0; retry_at=now+5000; state=0;
    if(job==2) { queue_head=(uint8_t)((queue_head+1)%4); queue_count--; storage_status.dropped++; }
    job=0;
    if(failed_job==2) StartScan(); /* An interrupted overwrite may have invalidated the oldest slot. */
}
void Storage_Process(uint32_t now)
{
    uint8_t result=0,zero=0,commit=0xA5; HistoryRecord r;
    uint16_t base,mark,length;
    AT24C256_Process(now);
    if((int32_t)(now-retry_at)<0) return;
    if(state==10) {
        uint8_t bytes[32];
        if(!AT24C256_Read(Address(scan_index),bytes,32)) { storage_status.errors++; storage_status.online=0; retry_at=now+5000; scan_index=0; storage_status.count=0; return; }
        storage_status.online=1;
        if(History_DecodeDisk(bytes,&r) && r.epoch==epoch) {
            if(!storage_status.count || (int32_t)(r.sequence-storage_status.history_sequence)>0) { storage_status.history_sequence=r.sequence; newest_index=scan_index; storage_status.last_utc=r.sample.rtc_valid?r.sample.utc_seconds:0; }
            if(!storage_status.count || (int32_t)(r.sequence-first_sequence)<0) { first_sequence=r.sequence; oldest_index=scan_index; storage_status.first_utc=r.sample.rtc_valid?r.sample.utc_seconds:0; }
            storage_status.count++;
        }
        if(++scan_index==STORAGE_CAPACITY) { state=0; storage_status.ready=1; next_index=storage_status.count?(uint16_t)((newest_index+1)%STORAGE_CAPACITY):0; }
        return;
    }
    if(state) {
        if(AT24C256_Busy()) return;
        result=AT24C256_Result();
        if(result!=1) { Failed(now); return; }
        base=job==1?(uint16_t)(write_slot*128):Address(next_index);
        mark=(uint16_t)(base+(job==1?127:31)); length=job==1?127:31;
        if(state==1) {
            if(!AT24C256_BeginWrite(base,job==1?config_bytes:write_bytes,length)) { Failed(now); return; }
            state=2;
        } else if(state==2) {
            uint8_t verify[128];
            if(!AT24C256_Read(base,verify,length) || memcmp(verify,job==1?config_bytes:write_bytes,length) || !AT24C256_BeginWrite(mark,&commit,1)) { Failed(now); return; }
            state=3;
        } else if(state==3) {
            uint8_t value;
            if(!AT24C256_Read(mark,&value,1) || value!=0xA5) { Failed(now); return; }
            storage_status.online=1;
            if(job==1) {
                config_slot=write_slot; storage_status.config_sequence++;
                if(write_generation==config_generation) storage_status.config_pending=0;
                if(storage_status.clearing && desired_epoch!=epoch) {
                    epoch=desired_epoch; storage_status.clearing=0; storage_status.count=0; next_index=0;
                    storage_status.history_sequence=0; storage_status.first_utc=0; storage_status.last_utc=0; storage_status.history_ready=0;
                    history_requested=0; oldest_pending=0;
                }
            } else {
                History_DecodeDisk(write_bytes,&r); storage_status.history_sequence=r.sequence; newest_index=next_index;
                if(!storage_status.count) { first_sequence=r.sequence; oldest_index=next_index; storage_status.first_utc=r.sample.rtc_valid?r.sample.utc_seconds:0; }
                if(!overwriting && storage_status.count<STORAGE_CAPACITY) storage_status.count++;
                next_index=(uint16_t)((next_index+1)%STORAGE_CAPACITY);
                storage_status.last_utc=r.sample.rtc_valid?r.sample.utc_seconds:0;
                if(oldest_pending) { oldest_index=next_index; oldest_probe=0; }
                queue_head=(uint8_t)((queue_head+1)%4); queue_count--;
            }
            state=0; job=0;
        }
        return;
    }
    if(storage_status.config_pending) {
        write_slot=(uint8_t)(1-config_slot); write_generation=config_generation; job=1;
        Config_EncodeDisk(config_bytes,&desired_config,storage_status.config_sequence+1,desired_epoch);
        if(AT24C256_BeginWrite((uint16_t)(write_slot*128+127),&zero,1)) state=1;
        else Failed(now);
    } else if(queue_count) {
        uint8_t valid=ReadRecord(next_index,&r);
        overwriting=valid;
        if(valid && next_index==oldest_index) oldest_pending=1;
        History_DecodeDisk(record_queue[queue_head],&r); r.sequence=storage_status.history_sequence+1; r.epoch=epoch;
        History_EncodeDisk(write_bytes,&r); job=2;
        if(AT24C256_BeginWrite((uint16_t)(Address(next_index)+31),&zero,1)) state=1;
        else Failed(now);
    } else if(oldest_pending) {
        if(ReadRecord(oldest_index,&r)) { first_sequence=r.sequence; storage_status.first_utc=r.sample.rtc_valid?r.sample.utc_seconds:0; oldest_pending=0; }
        else { oldest_index=(uint16_t)((oldest_index+1)%STORAGE_CAPACITY); if(++oldest_probe==STORAGE_CAPACITY) oldest_pending=0; }
    } else if(history_requested) {
        if(ReadRecord(history_index,&r)) {
            if(!history_skip) { current_history=r; storage_status.history_ready=1; history_requested=0; return; }
            history_skip--;
        }
        history_index=(uint16_t)((history_index+STORAGE_CAPACITY-1)%STORAGE_CAPACITY);
        if(++history_scanned==STORAGE_CAPACITY) { history_requested=0; storage_status.history_ready=0; storage_status.errors++; }
    }
}

void Storage_Diagnostics(StorageDiagnostics *diagnostics)
{
    diagnostics->errors=at24c256_diag.errors; diagnostics->present=at24c256_diag.present;
}
