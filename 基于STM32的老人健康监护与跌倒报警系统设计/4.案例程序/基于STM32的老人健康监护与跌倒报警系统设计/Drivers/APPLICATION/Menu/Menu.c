#include "APPLICATION/Menu/Menu.h"
#include "APPLICATION/Menu/MenuFramework.h"
#include "APPLICATION/HealthApp/HealthApp.h"
#include "Hardware/Alarm/Alarm.h"
#include "Hardware/ESP_01S/ESP_01S.h"
#include "Hardware/GPS/GPS.h"
#include "onenet.h"

#include <stdio.h>
#include <string.h>

#define MENU_VITAL_HIST_LEN 64U
#define MENU_SAMPLE_MS 200U
#define MENU_STEP_GOAL 6000UL
#define MENU_BLINK_MS 400U

static uint8_t s_hr_hist[MENU_VITAL_HIST_LEN];
static uint8_t s_spo2_hist[MENU_VITAL_HIST_LEN];
static uint8_t s_hist_head = 0U;
static uint8_t s_hist_count = 0U;
static uint32_t s_last_sample_ms = 0U;

static void Menu_FillLine(char *dst, const char *src)
{
    uint8_t i;
    uint8_t n;

    if ((dst == 0) || (src == 0))
    {
        return;
    }
    n = (uint8_t)strlen(src);
    if (n > 16U)
    {
        n = 16U;
    }
    memcpy(dst, src, n);
    for (i = n; i < 16U; i++)
    {
        dst[i] = ' ';
    }
    dst[16] = '\0';
}

static void Menu_GpsValue2(char *out, uint8_t value)
{
    if (value == GPS_VALUE_UNKNOWN)
    {
        out[0] = '-';
        out[1] = '-';
    }
    else
    {
        if (value > 99U)
        {
            value = 99U;
        }
        out[0] = (char)('0' + (value / 10U));
        out[1] = (char)('0' + (value % 10U));
    }
    out[2] = '\0';
}

static const char *Menu_GpsFixText(const GPS_Status_t *gps)
{
    if ((gps == 0) || (gps->link_up == 0U))
    {
        return "NO LINK";
    }
    if (gps->fix_valid == 0U)
    {
        return "SEARCH";
    }
    if (gps->fix_type == GPS_FIX_3D)
    {
        return "3D FIX";
    }
    if (gps->fix_type == GPS_FIX_2D)
    {
        return "2D FIX";
    }
    return "FIX";
}

static uint8_t Menu_BlinkOn(void)
{
    return (((HAL_GetTick() / MENU_BLINK_MS) & 1U) != 0U) ? 1U : 0U;
}

static uint8_t Menu_ConsumeBack(KeyEvent_t key, uint8_t *exit_flag)
{
    if (exit_flag == 0)
    {
        return 0U;
    }
    if (key == KEY_BACK)
    {
        *exit_flag = 1U;
        return 0U;
    }
    return 1U;
}

static int16_t Menu_CenterX(const char *s, uint8_t font_w)
{
    uint8_t n = 0U;

    if (s == 0)
    {
        return 0;
    }
    while ((s[n] != '\0') && (n < 16U))
    {
        n++;
    }
    return (int16_t)((128 - ((int16_t)n * (int16_t)font_w)) / 2);
}

static int16_t Menu_MapY(uint8_t value, uint8_t vmin, uint8_t vmax, int16_t y, uint8_t h)
{
    uint8_t span;
    uint8_t clamped = value;

    if ((h == 0U) || (vmax <= vmin))
    {
        return y;
    }
    if (clamped < vmin)
    {
        clamped = vmin;
    }
    if (clamped > vmax)
    {
        clamped = vmax;
    }
    span = (uint8_t)(vmax - vmin);
    return (int16_t)(y + (int16_t)(((uint16_t)(h - 1U) * (uint16_t)(vmax - clamped)) / span));
}

static void Menu_DrawBar(int16_t x, int16_t y, uint8_t w, uint8_t h, uint8_t percent)
{
    uint8_t fill_w;

    if (percent > 100U)
    {
        percent = 100U;
    }
    OLED_DrawRectangle(x, y, w, h, OLED_UNFILLED);
    if ((w > 2U) && (h > 2U) && (percent > 0U))
    {
        fill_w = (uint8_t)(((uint16_t)(w - 2U) * percent) / 100U);
        if (fill_w > 0U)
        {
            OLED_DrawRectangle((int16_t)(x + 1), (int16_t)(y + 1), fill_w, (uint8_t)(h - 2U), OLED_FILLED);
        }
    }
}

static void Menu_DrawSparkline(int16_t x, int16_t y, uint8_t w, uint8_t h,
                              const uint8_t *hist, uint8_t vmin, uint8_t vmax)
{
    uint8_t i;
    uint8_t start;
    uint8_t idx0;
    uint8_t idx1;
    int16_t x0;
    int16_t y0;
    int16_t x1;
    int16_t y1;
    int16_t inner_x;
    int16_t inner_y;
    uint8_t inner_w;
    uint8_t inner_h;

    OLED_DrawRectangle(x, y, w, h, OLED_UNFILLED);
    if ((hist == 0) || (s_hist_count < 2U) || (w < 4U) || (h < 4U) || (vmax <= vmin))
    {
        return;
    }

    inner_x = (int16_t)(x + 1);
    inner_y = (int16_t)(y + 1);
    inner_w = (uint8_t)(w - 2U);
    inner_h = (uint8_t)(h - 2U);
    start = (uint8_t)((s_hist_head + MENU_VITAL_HIST_LEN - s_hist_count) % MENU_VITAL_HIST_LEN);

    for (i = 1U; i < s_hist_count; i++)
    {
        idx0 = (uint8_t)((start + i - 1U) % MENU_VITAL_HIST_LEN);
        idx1 = (uint8_t)((start + i) % MENU_VITAL_HIST_LEN);
        x0 = (int16_t)(inner_x + (int16_t)(((uint16_t)(i - 1U) * (uint16_t)(inner_w - 1U)) / (uint16_t)(s_hist_count - 1U)));
        x1 = (int16_t)(inner_x + (int16_t)(((uint16_t)i * (uint16_t)(inner_w - 1U)) / (uint16_t)(s_hist_count - 1U)));
        y0 = Menu_MapY(hist[idx0], vmin, vmax, inner_y, inner_h);
        y1 = Menu_MapY(hist[idx1], vmin, vmax, inner_y, inner_h);
        OLED_DrawLine(x0, y0, x1, y1);
    }
}

static void Menu_SampleVitals(const HealthSnapshot_t *snap)
{
    if ((snap == 0) || (snap->finger_on == 0U) ||
        ((snap->heart_rate == 0U) && (snap->spo2_valid == 0U)))
    {
        return;
    }

    s_hr_hist[s_hist_head] = snap->heart_rate;
    s_spo2_hist[s_hist_head] = (snap->spo2_valid != 0U) ? snap->spo2 : 0U;
    s_hist_head = (uint8_t)((s_hist_head + 1U) % MENU_VITAL_HIST_LEN);
    if (s_hist_count < MENU_VITAL_HIST_LEN)
    {
        s_hist_count++;
    }
}

static void Monitor_OverviewPage(KeyEvent_t key, uint8_t *exit_flag)
{
    const HealthSnapshot_t *snap;
    char line[20];
    char show[17];
    uint32_t phase;

    if (Menu_ConsumeBack(key, exit_flag) == 0U)
    {
        return;
    }

    snap = HealthApp_GetSnapshot();
    if (snap == 0)
    {
        return;
    }

    if ((snap->finger_on != 0U) && (snap->heart_rate != 0U) && (snap->spo2_valid != 0U))
    {
        if (snap->heart_rate < 100U)
        {
            (void)snprintf(line, sizeof(line), "HR:%02u   SpO2:%02u%%",
                           (unsigned)snap->heart_rate, (unsigned)snap->spo2);
        }
        else
        {
            (void)snprintf(line, sizeof(line), "HR:%u  SpO2:%02u%%",
                           (unsigned)snap->heart_rate, (unsigned)snap->spo2);
        }
    }
    else if ((snap->finger_on != 0U) && (snap->heart_rate != 0U))
    {
        if (snap->heart_rate < 100U)
        {
            (void)snprintf(line, sizeof(line), "HR:%02u   SpO2:--%%",
                           (unsigned)snap->heart_rate);
        }
        else
        {
            (void)snprintf(line, sizeof(line), "HR:%u  SpO2:--%%",
                           (unsigned)snap->heart_rate);
        }
    }
    else if ((snap->finger_on != 0U) && (snap->spo2_valid != 0U))
    {
        (void)snprintf(line, sizeof(line), "HR:--   SpO2:%02u%%",
                       (unsigned)snap->spo2);
    }
    else
    {
        (void)snprintf(line, sizeof(line), "HR:--   SpO2:--%%");
    }
    Menu_FillLine(show, line);
    OLED_ShowString(0, 0, show, OLED_8X16);

    if (snap->step_count <= 9999UL)
    {
        (void)snprintf(line, sizeof(line), "Step:%04lu Fall:%c",
                       (unsigned long)snap->step_count,
                       (snap->fall_alarm != 0U) ? 'Y' : 'N');
    }
    else
    {
        (void)snprintf(line, sizeof(line), "Stp:%05lu Fall:%c",
                       (unsigned long)(snap->step_count % 100000UL),
                       (snap->fall_alarm != 0U) ? 'Y' : 'N');
    }
    Menu_FillLine(show, line);
    OLED_ShowString(0, 16, show, OLED_8X16);

    (void)snprintf(line, sizeof(line), "Lat:%s", snap->latitude);
    Menu_FillLine(show, line);
    OLED_ShowString(0, 32, show, OLED_8X16);

    phase = (HAL_GetTick() / 2000U) % 5U;
    if (phase == 0U)
    {
        (void)snprintf(line, sizeof(line), "Lon:%s", snap->longitude);
    }
    else if (phase == 1U)
    {
        (void)snprintf(line, sizeof(line), "BJT:%s", snap->beijing_time);
    }
    else if (phase == 2U)
    {
        (void)snprintf(line, sizeof(line), "WiFi:%s MQ:%s",
                       (snap->wifi_ok != 0U) ? "ON " : "OFF",
                       (snap->mqtt_ok != 0U) ? "ON" : "OFF");
    }
    else if (phase == 3U)
    {
        (void)snprintf(line, sizeof(line), "Buzz:%s",
                       (snap->buzzer_en != 0U) ? "ON " : "OFF");
    }
    else
    {
        (void)snprintf(line, sizeof(line), "LED:%s",
                       (snap->led_on != 0U) ? "ON " : "OFF");
    }
    Menu_FillLine(show, line);
    OLED_ShowString(0, 48, show, OLED_8X16);
}

static void Monitor_VitalsPage(KeyEvent_t key, uint8_t *exit_flag)
{
    const HealthSnapshot_t *snap;
    char line[20];
    uint8_t blink;
    uint8_t hr_alert;
    uint8_t spo2_alert;

    if (Menu_ConsumeBack(key, exit_flag) == 0U)
    {
        return;
    }

    snap = HealthApp_GetSnapshot();
    if (snap == 0)
    {
        return;
    }

    blink = Menu_BlinkOn();
    hr_alert = ((snap->finger_on != 0U) && (snap->heart_rate != 0U) &&
                ((int32_t)snap->heart_rate > snap->hr_max)) ? 1U : 0U;
    spo2_alert = ((snap->finger_on != 0U) && (snap->spo2_valid != 0U) &&
                  ((int32_t)snap->spo2 < snap->spo2_min)) ? 1U : 0U;

    if ((hr_alert != 0U) && (blink == 0U))
    {
        (void)snprintf(line, sizeof(line), "HR   --/%ld", (long)snap->hr_max);
    }
    else if ((snap->finger_on == 0U) || (snap->heart_rate == 0U))
    {
        (void)snprintf(line, sizeof(line), "HR   --/%ld", (long)snap->hr_max);
    }
    else
    {
        (void)snprintf(line, sizeof(line), "HR  %3u/%ld",
                       (unsigned)snap->heart_rate, (long)snap->hr_max);
    }
    OLED_ShowString(0, 0, line, OLED_8X16);
    OLED_DrawCircle(122, 7, 4, (snap->finger_on != 0U) ? OLED_FILLED : OLED_UNFILLED);

    if ((spo2_alert != 0U) && (blink == 0U))
    {
        (void)snprintf(line, sizeof(line), "SpO2 --/%ld%%", (long)snap->spo2_min);
    }
    else if ((snap->finger_on == 0U) || (snap->spo2_valid == 0U))
    {
        (void)snprintf(line, sizeof(line), "SpO2 --/%ld%%", (long)snap->spo2_min);
    }
    else
    {
        (void)snprintf(line, sizeof(line), "SpO2 %2u/%ld%%",
                       (unsigned)snap->spo2, (long)snap->spo2_min);
    }
    OLED_ShowString(0, 16, line, OLED_8X16);

    Menu_DrawSparkline(0, 32, 128, 15, s_hr_hist, 40U, 180U);
    Menu_DrawSparkline(0, 48, 128, 16, s_spo2_hist, 80U, 100U);
}

static void Monitor_StepsPage(KeyEvent_t key, uint8_t *exit_flag)
{
    const HealthSnapshot_t *snap;
    char line[24];
    uint32_t steps;
    uint32_t dist_m;
    uint8_t percent;
    int16_t x;

    if (Menu_ConsumeBack(key, exit_flag) == 0U)
    {
        return;
    }

    snap = HealthApp_GetSnapshot();
    if (snap == 0)
    {
        return;
    }

    steps = snap->step_count;
    percent = (uint8_t)((steps >= MENU_STEP_GOAL) ? 100U : ((steps * 100UL) / MENU_STEP_GOAL));
    dist_m = (steps * 7UL) / 10UL;

    x = Menu_CenterX("STEPS", 8U);
    OLED_ShowString(x, 0, "STEPS", OLED_8X16);

    if (steps > 999999UL)
    {
        (void)snprintf(line, sizeof(line), "%lu", (unsigned long)steps);
    }
    else
    {
        (void)snprintf(line, sizeof(line), "%06lu", (unsigned long)steps);
    }
    x = Menu_CenterX(line, 8U);
    if (x < 0)
    {
        x = 0;
    }
    OLED_ShowString(x, 16, line, OLED_8X16);

    Menu_DrawBar(8, 36, 112, 8, percent);

    if (dist_m >= 1000UL)
    {
        (void)snprintf(line, sizeof(line), "%lu/%lu  %lu.%01lukm",
                       (unsigned long)steps,
                       (unsigned long)MENU_STEP_GOAL,
                       (unsigned long)(dist_m / 1000UL),
                       (unsigned long)((dist_m % 1000UL) / 100UL));
    }
    else
    {
        (void)snprintf(line, sizeof(line), "%lu/%lu  %lum",
                       (unsigned long)steps,
                       (unsigned long)MENU_STEP_GOAL,
                       (unsigned long)dist_m);
    }
    OLED_ShowString(0, 52, line, OLED_6X8);
}

static void Monitor_GpsPositionPage(KeyEvent_t key, uint8_t *exit_flag)
{
    const GPS_Status_t *gps;
    const char *latitude;
    const char *longitude;
    char line[24];
    char show[17];
    char ns = 'N';
    char ew = 'E';
    long altitude_m;

    if (Menu_ConsumeBack(key, exit_flag) == 0U)
    {
        return;
    }
    gps = GPS_GetStatus();
    if (gps == 0)
    {
        return;
    }

    if ((gps->fix_valid == 0U) && (gps->has_position != 0U) && (gps->link_up != 0U))
    {
        (void)strcpy(line, "GPS SEARCH LAST");
    }
    else
    {
        (void)snprintf(line, sizeof(line), "GPS %s", Menu_GpsFixText(gps));
    }
    Menu_FillLine(show, line);
    OLED_ShowString(0, 0, show, OLED_8X16);

    if (gps->has_position != 0U)
    {
        latitude = gps->latitude;
        longitude = gps->longitude;
        if (latitude[0] == '-')
        {
            latitude++;
            ns = 'S';
        }
        if (longitude[0] == '-')
        {
            longitude++;
            ew = 'W';
        }
        (void)snprintf(line, sizeof(line), "LAT %s %c", latitude, ns);
        Menu_FillLine(show, line);
        OLED_ShowString(0, 16, show, OLED_8X16);
        (void)snprintf(line, sizeof(line), "LON %s %c", longitude, ew);
        Menu_FillLine(show, line);
        OLED_ShowString(0, 32, show, OLED_8X16);
    }
    else
    {
        Menu_FillLine(show, "LAT --.---- --");
        OLED_ShowString(0, 16, show, OLED_8X16);
        Menu_FillLine(show, "LON ---.---- --");
        OLED_ShowString(0, 32, show, OLED_8X16);
    }

    if (gps->altitude_valid != 0U)
    {
        altitude_m = (gps->altitude_dm >= 0) ?
                     (long)((gps->altitude_dm + 5) / 10) :
                     (long)((gps->altitude_dm - 5) / 10);
        (void)snprintf(line, sizeof(line), "BJT%s %ldm",
                       (gps->beijing_time_valid != 0U) ? gps->beijing_time : "--:--:--", altitude_m);
    }
    else
    {
        (void)snprintf(line, sizeof(line), "BJT%s --m",
                       (gps->beijing_time_valid != 0U) ? gps->beijing_time : "--:--:--");
    }
    Menu_FillLine(show, line);
    OLED_ShowString(0, 48, show, OLED_8X16);
}

static void Monitor_GpsSatellitePage(KeyEvent_t key, uint8_t *exit_flag)
{
    const GPS_Status_t *gps;
    const char *antenna;
    char line[24];
    char show[17];
    char used[3];
    char view[3];
    char gp_used[3];
    char gp_view[3];
    char bd_used[3];
    char bd_view[3];
    char cno[3];

    if (Menu_ConsumeBack(key, exit_flag) == 0U)
    {
        return;
    }
    gps = GPS_GetStatus();
    if (gps == 0)
    {
        return;
    }
    (void)snprintf(line, sizeof(line), "SAT %s", Menu_GpsFixText(gps));
    Menu_FillLine(show, line);
    OLED_ShowString(0, 0, show, OLED_8X16);

    Menu_GpsValue2(used, gps->sats_used);
    Menu_GpsValue2(view, gps->sats_view);
    (void)snprintf(line, sizeof(line), "USED%s VIEW%s", used, view);
    Menu_FillLine(show, line);
    OLED_ShowString(0, 16, show, OLED_8X16);

    Menu_GpsValue2(gp_used, gps->gps_used);
    Menu_GpsValue2(gp_view, gps->gps_view);
    Menu_GpsValue2(bd_used, gps->bds_used);
    Menu_GpsValue2(bd_view, gps->bds_view);
    (void)snprintf(line, sizeof(line), "GP%s/%s BD%s/%s", gp_used, gp_view, bd_used, bd_view);
    Menu_FillLine(show, line);
    OLED_ShowString(0, 32, show, OLED_8X16);

    if (gps->antenna == GPS_ANT_OK)
    {
        antenna = "OK";
    }
    else if (gps->antenna == GPS_ANT_OPEN)
    {
        antenna = "OPEN";
    }
    else if (gps->antenna == GPS_ANT_SHORT)
    {
        antenna = "SHORT";
    }
    else
    {
        antenna = "UNK";
    }
    Menu_GpsValue2(cno, gps->max_cno);
    (void)snprintf(line, sizeof(line), "ANT %s CNO%s", antenna, cno);
    Menu_FillLine(show, line);
    OLED_ShowString(0, 48, show, OLED_8X16);
}

static void Monitor_GpsLinkPage(KeyEvent_t key, uint8_t *exit_flag)
{
    const GPS_Status_t *gps;
    uint32_t uart_errors;
    char line[24];

    if (Menu_ConsumeBack(key, exit_flag) == 0U)
    {
        return;
    }
    gps = GPS_GetStatus();
    if (gps == 0)
    {
        return;
    }
    uart_errors = gps->uart_ore_count + gps->uart_fe_count +
                  gps->uart_ne_count + gps->uart_pe_count;

    OLED_ShowString(8, 0, "UART/LINK DIAG", OLED_8X16);
    OLED_ShowString(0, 16, (gps->link_up != 0U) ? "STATE CONNECTED" : "STATE DISCONNECTED", OLED_6X8);
    (void)snprintf(line, sizeof(line), "RMC %05lu NMEA%05lu",
                   (unsigned long)(gps->rmc_count % 100000UL),
                   (unsigned long)(gps->nmea_count % 100000UL));
    OLED_ShowString(0, 24, line, OLED_6X8);
    (void)snprintf(line, sizeof(line), "9600 ERR %05lu",
                   (unsigned long)(uart_errors % 100000UL));
    OLED_ShowString(0, 32, line, OLED_6X8);
    (void)snprintf(line, sizeof(line), "ORE%02lu FE%02lu NE%02lu PE%02lu",
                   (unsigned long)(gps->uart_ore_count % 100UL),
                   (unsigned long)(gps->uart_fe_count % 100UL),
                   (unsigned long)(gps->uart_ne_count % 100UL),
                   (unsigned long)(gps->uart_pe_count % 100UL));
    OLED_ShowString(0, 40, line, OLED_6X8);
    (void)snprintf(line, sizeof(line), "CS%03lu FR%03lu OV%03lu",
                   (unsigned long)(gps->checksum_error_count % 1000UL),
                   (unsigned long)(gps->frame_error_count % 1000UL),
                   (unsigned long)(gps->ring_overflow_count % 1000UL));
    OLED_ShowString(0, 48, line, OLED_6X8);
    (void)snprintf(line, sizeof(line), "LAST %s",
                   (gps->last_sentence[0] != '\0') ? gps->last_sentence : "------");
    OLED_ShowString(0, 56, line, OLED_6X8);
}

static void FallAlarm_Page(KeyEvent_t key, uint8_t *exit_flag)
{
    const HealthSnapshot_t *snap;
    char line[24];
    uint8_t blink;

    if (exit_flag == 0)
    {
        return;
    }

    if (key == KEY_BACK)
    {
        HealthApp_ClearFallAlarm();
        *exit_flag = 1U;
        return;
    }

    snap = HealthApp_GetSnapshot();
    blink = Menu_BlinkOn();

    OLED_DrawRectangle(0, 0, 128, 64, OLED_UNFILLED);
    OLED_DrawRectangle(2, 2, 124, 60, OLED_UNFILLED);

    OLED_ShowString(24, 4, "FALL ALARM", OLED_8X16);
    if (blink != 0U)
    {
        OLED_ReverseArea(16, 4, 96, 16);
    }

    OLED_DrawTriangle(64, 22, 44, 46, 84, 46, OLED_UNFILLED);
    OLED_ShowChar(60, 28, '!', OLED_8X16);

    if (snap != 0)
    {
        (void)snprintf(line, sizeof(line), "%s %s", snap->latitude, snap->longitude);
        OLED_ShowString(4, 48, line, OLED_6X8);
    }
    OLED_ShowString(4, 56, "BACK: Cancel", OLED_6X8);
}

static void Light_Page(KeyEvent_t key, uint8_t *exit_flag)
{
    const HealthSnapshot_t *snap;
    uint8_t led_on;
    uint8_t alarm_hold;
    uint8_t fill;
    int16_t x;
    const char *status;

    if (exit_flag == 0)
    {
        return;
    }

    if (key == KEY_BACK)
    {
        *exit_flag = 1U;
        return;
    }

    if (key == KEY_ENTER)
    {
        Alarm_SetLedOn((Alarm_GetLedOn() != 0U) ? 0U : 1U);
    }

    snap = HealthApp_GetSnapshot();
    led_on = Alarm_GetLedOn();
    alarm_hold = 0U;
    if ((snap != 0) && ((snap->fall_alarm != 0U) || (snap->vital_alarm != 0U)))
    {
        alarm_hold = 1U;
    }

    x = Menu_CenterX("LIGHT", 8U);
    OLED_ShowString(x, 0, "LIGHT", OLED_8X16);

    fill = (led_on != 0U) ? OLED_FILLED : OLED_UNFILLED;
    if ((alarm_hold != 0U) && (Menu_BlinkOn() != 0U))
    {
        fill = OLED_FILLED;
    }
    OLED_DrawCircle(64, 26, 9, fill);
    OLED_DrawRectangle(58, 35, 12, 4, fill);

    if (alarm_hold != 0U)
    {
        status = "ALARM";
    }
    else
    {
        status = (led_on != 0U) ? "ON" : "OFF";
    }
    x = Menu_CenterX(status, 8U);
    OLED_ShowString(x, 40, (char *)status, OLED_8X16);
    OLED_ShowString(4, 56, "ENTER Toggle BACK", OLED_6X8);
}

static void Cloud_StatusPage(KeyEvent_t key, uint8_t *exit_flag)
{
    if (Menu_ConsumeBack(key, exit_flag) == 0U)
    {
        return;
    }

    OLED_ShowString(0, 16, OneNet_IsConnected() ? "MQTT: ON " : "MQTT: OFF", OLED_8X16);
    OLED_ShowString(0, 32, ESP_IsWifiConnected() ? "WiFi: ON " : "WiFi: OFF", OLED_8X16);
}

void Menu_Process(void)
{
    const HealthSnapshot_t *snap;
    uint32_t now = HAL_GetTick();

    snap = HealthApp_GetSnapshot();
    if (snap == 0)
    {
        return;
    }

    if ((now - s_last_sample_ms) >= MENU_SAMPLE_MS)
    {
        s_last_sample_ms = now;
        Menu_SampleVitals(snap);
    }

    if (snap->fall_alarm != 0U)
    {
        if (MF_IsOverlay() == 0U)
        {
            MF_ShowOverlay(FallAlarm_Page);
        }
    }
    else if (MF_IsOverlay() != 0U)
    {
        MF_HideOverlay();
    }
}

void User_MenuInit(void)
{
    MF_Menu_t *root;
    MF_Menu_t *monitor;
    MF_Menu_t *set;
    MF_Menu_t *thresh;
    MF_Menu_t *alarm;
    MF_Menu_t *cloud;
    MF_Menu_t *gps;

    root = MF_CreateMenu("Care");
    monitor = MF_CreateMenu("Monitor");
    set = MF_CreateMenu("Set");
    thresh = MF_CreateMenu("Thresh");
    alarm = MF_CreateMenu("Alarm");
    cloud = MF_CreateMenu("Cloud");
    gps = MF_CreateMenu("GPS Menu");
    if ((root == 0) || (monitor == 0) || (set == 0) ||
        (thresh == 0) || (alarm == 0) || (cloud == 0) || (gps == 0))
    {
        return;
    }

    MF_AddSubmenu(root, "Monitor", monitor);
    MF_AddSubmenu(root, "Set", set);
    MF_AddSubmenu(root, "Cloud", cloud);

    MF_AddCustomPage(monitor, "Overview", Monitor_OverviewPage);
    MF_AddCustomPage(monitor, "HR/SpO2", Monitor_VitalsPage);
    MF_AddCustomPage(monitor, "Steps", Monitor_StepsPage);
    MF_AddSubmenu(monitor, "GPS Menu", gps);

    MF_AddCustomPage(gps, "Position", Monitor_GpsPositionPage);
    MF_AddCustomPage(gps, "Satellite", Monitor_GpsSatellitePage);
    MF_AddCustomPage(gps, "Link/UART", Monitor_GpsLinkPage);

    MF_AddSubmenu(set, "Thresh", thresh);
    MF_AddSubmenu(set, "Alarm", alarm);
    MF_AddCustomPage(set, "Light", Light_Page);

    MF_AddValue(thresh, "HR Max", HealthApp_HrMaxPtr(), 80, 180, 5, "bpm", HealthApp_OnLocalThreshold);
    MF_AddValue(thresh, "SpO2Min", HealthApp_Spo2MinPtr(), 80, 99, 1, "%", HealthApp_OnLocalThreshold);
    MF_AddAction(thresh, "Reset", HealthApp_ResetThreshold);

    MF_AddToggle(alarm, "Buzzer", Alarm_BuzzerEnablePtr(), Alarm_OnBuzzerToggle);
    MF_AddAction(alarm, "Beep", HealthApp_BuzzerTest);

    MF_AddCustomPage(cloud, "Status", Cloud_StatusPage);

    MF_Start(root);
    MF_Process(KEY_ENTER);
    MF_Process(KEY_ENTER);
}
