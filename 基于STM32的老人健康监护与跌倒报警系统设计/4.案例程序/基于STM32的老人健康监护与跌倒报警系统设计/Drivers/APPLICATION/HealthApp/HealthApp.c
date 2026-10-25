#include "APPLICATION/HealthApp/HealthApp.h"

#include "APPLICATION/FallDetect/FallDetect.h"
#include "APPLICATION/Menu/MenuFramework.h"
#include "APPLICATION/StepCount/StepCount.h"
#include "Hardware/Alarm/Alarm.h"
#include "Hardware/ESP_01S/ESP_01S.h"
#include "Hardware/GPS/GPS.h"
#include "Hardware/MAX30102/MAX30102.h"
#include "Hardware/MPU6050/MPU6050.h"
#include "onenet.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEALTH_MPU_PERIOD_MS 20U
#define HEALTH_MAX_PERIOD_MS 10U
#define HEALTH_ALARM_PERIOD_MS 50U
#define HEALTH_UI_PERIOD_MS 200U
#define HEALTH_CLOUD_MIN_PERIOD_MS 1000U
#define HEALTH_CLOUD_HEARTBEAT_MS 5000U
#define HEALTH_REPORT_ACK_TIMEOUT_MS 1200U
#define HEALTH_REPORT_BUSY_RETRY_MS 50U
#define HEALTH_REPORT_MAX_ATTEMPTS 3U
#define HEALTH_HR_HYST 5
#define HEALTH_SPO2_HYST 2
#define HEALTH_JSON_SIZE 512U
#define HEALTH_HR_MAX_MIN 80
#define HEALTH_HR_MAX_MAX 180
#define HEALTH_SPO2_MIN_MIN 80
#define HEALTH_SPO2_MIN_MAX 99
#define HEALTH_ALARM_FALL 0x01U
#define HEALTH_ALARM_HR 0x02U
#define HEALTH_ALARM_SPO2 0x04U
#define HEALTH_SEQUENCE_MAX 2147483647UL

#ifndef HEALTH_LATENCY_TRACE
#define HEALTH_LATENCY_TRACE 0U
#endif

#if (HEALTH_LATENCY_TRACE != 0U)
#define HEALTH_TRACE(...) printf(__VA_ARGS__)
#else
#define HEALTH_TRACE(...) ((void)0)
#endif

static HealthSnapshot_t s_snap;
static uint32_t s_last_mpu_ms = 0U;
static uint32_t s_last_max_ms = 0U;
static uint32_t s_last_alarm_ms = 0U;
static uint32_t s_last_ui_ms = 0U;
static uint32_t s_last_report_ms = 0U;
static uint32_t s_report_send_ms = 0U;
#if (HEALTH_LATENCY_TRACE != 0U)
static uint32_t s_report_detect_ms = 0U;
#endif
static uint32_t s_report_seq = 0U;
static uint32_t s_alarm_seq = 0U;
static uint8_t s_alarm_flags = 0U;
static uint8_t s_hr_alarm = 0U;
static uint8_t s_spo2_alarm = 0U;
static uint8_t s_report_dirty = 1U;
static uint8_t s_report_critical = 1U;
static uint8_t s_report_inflight = 0U;
static uint8_t s_report_waiting_reply = 0U;
static uint8_t s_report_attempts = 0U;
static uint8_t s_inflight_critical = 0U;
static uint8_t s_was_connected = 0U;
static char s_report_json[HEALTH_JSON_SIZE];
static char s_report_id[ONENET_MAX_MESSAGE_ID_LEN + 1U];

static void HealthApp_MarkReport(uint8_t critical)
{
    if (s_report_dirty == 0U)
    {
#if (HEALTH_LATENCY_TRACE != 0U)
        s_report_detect_ms = HAL_GetTick();
#endif
    }
    s_report_dirty = 1U;
    if (critical != 0U)
    {
        s_report_critical = 1U;
    }
}

static uint32_t HealthApp_NextSequence(uint32_t value)
{
    return (value >= HEALTH_SEQUENCE_MAX) ? 1U : (value + 1U);
}

static int32_t HealthApp_Clamp(int32_t value, int32_t min_v, int32_t max_v)
{
    if (value < min_v)
    {
        return min_v;
    }
    if (value > max_v)
    {
        return max_v;
    }
    return value;
}

static uint8_t HealthApp_ParseSetInt(const OneNetJsonView_t *params, const char *ident, int32_t *out)
{
    char buf[192];
    char key[24];
    char *found;
    char *colon;
    uint16_t n;
    int32_t value;

    if ((params == 0) || (params->data == 0) || (ident == 0) || (out == 0) || (params->len == 0U))
    {
        return 0U;
    }

    n = params->len;
    if (n >= (uint16_t)sizeof(buf))
    {
        n = (uint16_t)(sizeof(buf) - 1U);
    }
    memcpy(buf, params->data, n);
    buf[n] = '\0';

    (void)snprintf(key, sizeof(key), "\"%s\"", ident);
    found = strstr(buf, key);
    if (found == 0)
    {
        return 0U;
    }
    colon = strchr(found + strlen(key), ':');
    if (colon == 0)
    {
        return 0U;
    }
    colon++;
    while ((*colon == ' ') || (*colon == '\t') || (*colon == '\n') || (*colon == '\r'))
    {
        colon++;
    }
    if (*colon == '{')
    {
        found = strstr(colon, "\"value\"");
        if (found == 0)
        {
            return 0U;
        }
        colon = strchr(found, ':');
        if (colon == 0)
        {
            return 0U;
        }
        colon++;
    }
    value = (int32_t)strtol(colon, 0, 10);
    *out = value;
    return 1U;
}

static void HealthApp_OnPropertySet(const char *id, const OneNetJsonView_t *params)
{
    int32_t hr_max = 0;
    int32_t spo2_min = 0;
    uint8_t has_hr = 0U;
    uint8_t has_spo2 = 0U;
    uint8_t changed = 0U;

    has_hr = HealthApp_ParseSetInt(params, "hr_max", &hr_max);
    has_spo2 = HealthApp_ParseSetInt(params, "spo2_min", &spo2_min);

    if ((has_hr == 0U) && (has_spo2 == 0U))
    {
        (void)OneNet_PublishPropertySetReply(id, 400, "no valid params");
        return;
    }

    if (has_hr != 0U)
    {
        hr_max = HealthApp_Clamp(hr_max, HEALTH_HR_MAX_MIN, HEALTH_HR_MAX_MAX);
        if (s_snap.hr_max != hr_max)
        {
            s_snap.hr_max = hr_max;
            changed = 1U;
        }
    }
    if (has_spo2 != 0U)
    {
        spo2_min = HealthApp_Clamp(spo2_min, HEALTH_SPO2_MIN_MIN, HEALTH_SPO2_MIN_MAX);
        if (s_snap.spo2_min != spo2_min)
        {
            s_snap.spo2_min = spo2_min;
            changed = 1U;
        }
    }

    if (changed != 0U)
    {
        HealthApp_MarkReport(0U);
        MF_Invalidate();
    }
    (void)OneNet_PublishPropertySetReply(id, 200, "success");
}

void HealthApp_OnLocalThreshold(int32_t value)
{
    (void)value;
    HealthApp_MarkReport(0U);
}

static void HealthApp_CopyStr(char *dst, uint8_t dst_len, const char *src)
{
    if ((dst == 0) || (dst_len == 0U))
    {
        return;
    }
    dst[0] = '\0';
    if (src != 0)
    {
        (void)strncpy(dst, src, (size_t)dst_len - 1U);
        dst[dst_len - 1U] = '\0';
    }
}

static void HealthApp_UpdateVitalAlarm(void)
{
    int32_t hr = (int32_t)s_snap.heart_rate;
    int32_t spo2 = (int32_t)s_snap.spo2;
    uint8_t hr_ok;
    uint8_t spo2_ok;

    hr_ok = ((s_snap.finger_on != 0U) && (s_snap.heart_rate != 0U)) ? 1U : 0U;
    spo2_ok = ((s_snap.finger_on != 0U) && (s_snap.spo2_valid != 0U)) ? 1U : 0U;

    if (hr_ok != 0U)
    {
        if (s_hr_alarm != 0U)
        {
            s_hr_alarm = ((hr + HEALTH_HR_HYST) > s_snap.hr_max) ? 1U : 0U;
        }
        else
        {
            s_hr_alarm = (hr > s_snap.hr_max) ? 1U : 0U;
        }
    }
    else
    {
        s_hr_alarm = 0U;
    }

    if (spo2_ok != 0U)
    {
        if (s_spo2_alarm != 0U)
        {
            s_spo2_alarm = (spo2 < (s_snap.spo2_min + HEALTH_SPO2_HYST)) ? 1U : 0U;
        }
        else
        {
            s_spo2_alarm = (spo2 < s_snap.spo2_min) ? 1U : 0U;
        }
    }
    else
    {
        s_spo2_alarm = 0U;
    }

    s_snap.vital_alarm = ((s_hr_alarm != 0U) || (s_spo2_alarm != 0U)) ? 1U : 0U;
}

static void HealthApp_UpdateAlarmFlags(uint32_t now)
{
    uint8_t flags = 0U;

    if (s_snap.fall_alarm != 0U)
    {
        flags |= HEALTH_ALARM_FALL;
    }
    if (s_hr_alarm != 0U)
    {
        flags |= HEALTH_ALARM_HR;
    }
    if (s_spo2_alarm != 0U)
    {
        flags |= HEALTH_ALARM_SPO2;
    }

    if (flags != s_alarm_flags)
    {
        s_alarm_flags = flags;
        s_alarm_seq = HealthApp_NextSequence(s_alarm_seq);
        HealthApp_MarkReport(1U);
        HEALTH_TRACE("LAT alarm seq=%lu flags=%u tick=%lu\r\n",
                     (unsigned long)s_alarm_seq,
                     (unsigned)flags,
                     (unsigned long)now);
    }

    s_snap.alarm_flags = s_alarm_flags;
    s_snap.alarm_seq = s_alarm_seq;
}

static uint8_t HealthApp_BuildReport(void)
{
    int n;

    s_report_seq = HealthApp_NextSequence(s_report_seq);
    (void)snprintf(s_report_id, sizeof(s_report_id), "%lu", (unsigned long)s_report_seq);

    n = snprintf(s_report_json, sizeof(s_report_json),
                 "{\"id\":\"%lu\",\"version\":\"1.0\",\"params\":{"
                 "\"heart_rate\":{\"value\":%u},"
                 "\"spo2\":{\"value\":%u},"
                 "\"step_count\":{\"value\":%lu},"
                 "\"fall_alarm\":{\"value\":%s},"
                 "\"longitude\":{\"value\":\"%s\"},"
                 "\"latitude\":{\"value\":\"%s\"},"
                 "\"gps_valid\":{\"value\":%s},"
                 "\"hr_max\":{\"value\":%ld},"
                 "\"spo2_min\":{\"value\":%ld},"
                 "\"report_seq\":{\"value\":%lu},"
                 "\"alarm_seq\":{\"value\":%lu},"
                 "\"alarm_flags\":{\"value\":%u}}}",
                 (unsigned long)s_report_seq,
                 (unsigned)s_snap.heart_rate,
                 (unsigned)s_snap.spo2,
                 (unsigned long)s_snap.step_count,
                 (s_snap.fall_alarm != 0U) ? "true" : "false",
                 s_snap.longitude,
                 s_snap.latitude,
                 (s_snap.gps_valid != 0U) ? "true" : "false",
                 (long)s_snap.hr_max,
                 (long)s_snap.spo2_min,
                 (unsigned long)s_report_seq,
                 (unsigned long)s_alarm_seq,
                 (unsigned)s_alarm_flags);
    if ((n <= 0) || (n >= (int)sizeof(s_report_json)))
    {
        return 0U;
    }

    s_snap.report_seq = s_report_seq;
    HEALTH_TRACE("LAT snapshot seq=%lu alarm=%lu flags=%u detect=%lu build=%lu\r\n",
                 (unsigned long)s_report_seq,
                 (unsigned long)s_alarm_seq,
                 (unsigned)s_alarm_flags,
                 (unsigned long)s_report_detect_ms,
                 (unsigned long)HAL_GetTick());
    return 1U;
}

static void HealthApp_OnReportReply(const OneNetReportReply_t *reply)
{
    if ((reply == 0) ||
        (reply->type != ONENET_REPORT_REPLY_PROPERTY) ||
        (s_report_inflight == 0U) ||
        (strcmp(reply->id, s_report_id) != 0))
    {
        return;
    }

    if (reply->code == 200)
    {
        HEALTH_TRACE("LAT cloud_ack seq=%lu alarm=%lu tick=%lu attempts=%u\r\n",
                     (unsigned long)s_report_seq,
                     (unsigned long)s_alarm_seq,
                     (unsigned long)HAL_GetTick(),
                     (unsigned)s_report_attempts);
        s_report_inflight = 0U;
        s_report_waiting_reply = 0U;
        s_report_attempts = 0U;
        s_inflight_critical = 0U;
        return;
    }

    s_report_waiting_reply = 0U;
    s_report_send_ms = HAL_GetTick() - HEALTH_REPORT_BUSY_RETRY_MS;
}

static void HealthApp_ProcessCloud(uint32_t now)
{
    uint8_t connected = OneNet_IsConnected();

    if ((connected != 0U) && (s_was_connected == 0U))
    {
        if (s_report_inflight != 0U)
        {
            s_report_waiting_reply = 0U;
            s_report_send_ms = now - HEALTH_REPORT_BUSY_RETRY_MS;
        }
        else
        {
            HealthApp_MarkReport(1U);
        }
    }
    else if ((connected == 0U) && (s_was_connected != 0U))
    {
        s_report_waiting_reply = 0U;
    }
    s_was_connected = connected;

    if ((s_report_inflight == 0U) &&
        (s_report_dirty == 0U) &&
        ((now - s_last_report_ms) >= HEALTH_CLOUD_HEARTBEAT_MS))
    {
        HealthApp_MarkReport(0U);
    }

    if (s_report_inflight != 0U)
    {
        if ((s_report_waiting_reply != 0U) &&
            ((now - s_report_send_ms) >= HEALTH_REPORT_ACK_TIMEOUT_MS))
        {
            s_report_waiting_reply = 0U;
            if (s_report_attempts >= HEALTH_REPORT_MAX_ATTEMPTS)
            {
                HEALTH_TRACE("LAT cloud_timeout seq=%lu alarm=%lu tick=%lu\r\n",
                             (unsigned long)s_report_seq,
                             (unsigned long)s_alarm_seq,
                             (unsigned long)now);
                s_report_inflight = 0U;
                s_report_attempts = 0U;
                HealthApp_MarkReport(s_inflight_critical);
                s_inflight_critical = 0U;
                OneNet_RequestReconnect();
                s_was_connected = 0U;
                return;
            }
        }

        if ((connected != 0U) &&
            (s_report_waiting_reply == 0U) &&
            ((now - s_report_send_ms) >= HEALTH_REPORT_BUSY_RETRY_MS))
        {
            s_report_send_ms = now;
            if (OneNet_PublishProperty(s_report_json) != 0U)
            {
                s_report_attempts++;
                s_report_waiting_reply = 1U;
                HEALTH_TRACE("LAT report_send seq=%lu alarm=%lu tick=%lu attempt=%u\r\n",
                             (unsigned long)s_report_seq,
                             (unsigned long)s_alarm_seq,
                             (unsigned long)now,
                             (unsigned)s_report_attempts);
            }
        }
        return;
    }

    if ((connected == 0U) || (s_report_dirty == 0U))
    {
        return;
    }

    if ((s_report_critical == 0U) &&
        ((now - s_last_report_ms) < HEALTH_CLOUD_MIN_PERIOD_MS))
    {
        return;
    }

    if (HealthApp_BuildReport() == 0U)
    {
        return;
    }

    s_inflight_critical = s_report_critical;
    s_report_dirty = 0U;
    s_report_critical = 0U;
    s_report_inflight = 1U;
    s_report_waiting_reply = 0U;
    s_report_attempts = 0U;
    s_report_send_ms = now - HEALTH_REPORT_BUSY_RETRY_MS;
    s_last_report_ms = now;
}

void HealthApp_Init(void)
{
    uint32_t now;

    memset(&s_snap, 0, sizeof(s_snap));
    s_snap.hr_max = 120;
    s_snap.spo2_min = 90;
    s_snap.buzzer_en = 0U;
    s_snap.led_on = 0U;
    HealthApp_CopyStr(s_snap.latitude, sizeof(s_snap.latitude), "--.----");
    HealthApp_CopyStr(s_snap.longitude, sizeof(s_snap.longitude), "---.----");
    HealthApp_CopyStr(s_snap.beijing_time, sizeof(s_snap.beijing_time), "--:--:--");

    s_snap.sensor_mpu = MPU6050_Init();
    s_snap.sensor_max = MAX30102_Init();
    GPS_Init();
    FallDetect_Init();
    StepCount_Init();
    Alarm_Init();

    now = HAL_GetTick();
    s_last_mpu_ms = now;
    s_last_max_ms = now;
    s_last_alarm_ms = now;
    s_last_ui_ms = now;
    s_last_report_ms = now - HEALTH_CLOUD_HEARTBEAT_MS;
    s_report_send_ms = now;
#if (HEALTH_LATENCY_TRACE != 0U)
    s_report_detect_ms = now;
#endif
    s_report_seq = 0U;
    s_alarm_seq = 0U;
    s_alarm_flags = 0U;
    s_hr_alarm = 0U;
    s_spo2_alarm = 0U;
    s_report_dirty = 1U;
    s_report_critical = 1U;
    s_report_inflight = 0U;
    s_report_waiting_reply = 0U;
    s_report_attempts = 0U;
    s_inflight_critical = 0U;
    s_was_connected = 0U;
    s_report_json[0] = '\0';
    s_report_id[0] = '\0';
}

void HealthApp_Process(void)
{
    uint32_t now = HAL_GetTick();
    MPU6050_Data_t imu;
    const MAX30102_Data_t *ppg;
    const GPS_Status_t *fix;

    GPS_Process();

    if ((now - s_last_mpu_ms) >= HEALTH_MPU_PERIOD_MS)
    {
        uint8_t next_fall;
        uint32_t next_steps;

        s_last_mpu_ms = now;
        if (MPU6050_Read(&imu) != 0U)
        {
            s_snap.sensor_mpu = 1U;
            FallDetect_Update(imu.ax_g, imu.ay_g, imu.az_g, imu.svm_g, now);
            StepCount_Update(imu.svm_g, now);
            next_fall = FallDetect_IsAlarm();
            next_steps = StepCount_Get();
            if ((next_fall != s_snap.fall_alarm) || (next_steps != s_snap.step_count))
            {
                HealthApp_MarkReport(next_fall != s_snap.fall_alarm);
            }
            s_snap.fall_alarm = next_fall;
            s_snap.step_count = next_steps;
        }
    }

    if ((now - s_last_max_ms) >= HEALTH_MAX_PERIOD_MS)
    {
        s_last_max_ms = now;
        MAX30102_Process();
        ppg = MAX30102_GetData();
        if (ppg != 0)
        {
            if ((s_snap.heart_rate != ppg->heart_rate) ||
                (s_snap.spo2 != ppg->spo2) ||
                (s_snap.finger_on != ppg->finger_on) ||
                (s_snap.spo2_valid != ppg->spo2_valid))
            {
                HealthApp_MarkReport(0U);
            }
            s_snap.sensor_max = ppg->ready;
            s_snap.heart_rate = ppg->heart_rate;
            s_snap.spo2 = ppg->spo2;
            s_snap.finger_on = ppg->finger_on;
            s_snap.spo2_valid = ppg->spo2_valid;
        }
        HealthApp_UpdateVitalAlarm();
    }

    fix = GPS_GetStatus();
    if (fix != 0)
    {
        if ((s_snap.gps_valid != fix->fix_valid) ||
            (strcmp(s_snap.latitude, fix->latitude) != 0) ||
            (strcmp(s_snap.longitude, fix->longitude) != 0))
        {
            HealthApp_MarkReport(0U);
        }
        s_snap.gps_valid = fix->fix_valid;
        HealthApp_CopyStr(s_snap.latitude, sizeof(s_snap.latitude), fix->latitude);
        HealthApp_CopyStr(s_snap.longitude, sizeof(s_snap.longitude), fix->longitude);
        HealthApp_CopyStr(s_snap.beijing_time, sizeof(s_snap.beijing_time), fix->beijing_time);
    }

    HealthApp_UpdateAlarmFlags(now);

    s_snap.wifi_ok = ESP_IsWifiConnected();
    s_snap.mqtt_ok = OneNet_IsConnected();
    s_snap.buzzer_en = Alarm_GetBuzzerEnable();
    s_snap.led_on = Alarm_GetLedOn();

    if ((now - s_last_alarm_ms) >= HEALTH_ALARM_PERIOD_MS)
    {
        s_last_alarm_ms = now;
        if (s_snap.fall_alarm != 0U)
        {
            Alarm_SetMode(ALARM_MODE_FALL);
        }
        else if (s_snap.vital_alarm != 0U)
        {
            Alarm_SetMode(ALARM_MODE_VITAL);
        }
        else
        {
            Alarm_SetMode(ALARM_MODE_OFF);
        }
        Alarm_Process();
    }

    if ((now - s_last_ui_ms) >= HEALTH_UI_PERIOD_MS)
    {
        s_last_ui_ms = now;
        MF_Invalidate();
    }

    HealthApp_ProcessCloud(now);
}

void HealthApp_ClearFallAlarm(void)
{
    FallDetect_Clear();
    s_snap.fall_alarm = 0U;
    HealthApp_UpdateAlarmFlags(HAL_GetTick());
}

const HealthSnapshot_t *HealthApp_GetSnapshot(void)
{
    return &s_snap;
}

int32_t *HealthApp_HrMaxPtr(void)
{
    return &s_snap.hr_max;
}

int32_t *HealthApp_Spo2MinPtr(void)
{
    return &s_snap.spo2_min;
}

void HealthApp_ResetThreshold(void)
{
    s_snap.hr_max = 120;
    s_snap.spo2_min = 90;
    HealthApp_UpdateVitalAlarm();
    HealthApp_UpdateAlarmFlags(HAL_GetTick());
    HealthApp_MarkReport(0U);
    MF_Invalidate();
}

void HealthApp_BuzzerTest(void)
{
    Alarm_Beep(800U);
}

void HealthApp_BindCloud(void)
{
    OneNet_RegisterPropertySetCallback(HealthApp_OnPropertySet);
    OneNet_RegisterReportReplyCallback(HealthApp_OnReportReply);
}
