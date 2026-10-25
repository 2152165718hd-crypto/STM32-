#include "Hardware/GPS/GPS.h"

#include <string.h>

#define GPS_RING_SIZE 1024U
#define GPS_RING_MASK (GPS_RING_SIZE - 1U)
#define GPS_SENTENCE_SIZE 96U
#define GPS_MAX_FIELDS 24U
#define GPS_LINK_TIMEOUT_MS 1500U
#define GPS_NAV_TIMEOUT_MS 2500U
#define GPS_SAT_TIMEOUT_MS 5000U
#define GPS_BEIJING_UTC_OFFSET_HOURS 8U

typedef struct
{
    uint8_t active;
    uint8_t total_messages;
    uint8_t next_message;
    uint8_t temp_view;
    uint8_t temp_max_cno;
    uint8_t temp_has_cno;
    uint8_t view;
    uint8_t max_cno;
    uint8_t has_cno;
    uint32_t update_ms;
} GPS_GsvState_t;

static UART_HandleTypeDef s_gps_uart;
static volatile uint8_t s_ring[GPS_RING_SIZE];
static volatile uint16_t s_head;
static volatile uint16_t s_tail;
static volatile uint8_t s_seen_rx;
static volatile uint32_t s_last_rx_ms;
static volatile uint32_t s_ring_overflow_count;
static volatile uint32_t s_uart_ore_count;
static volatile uint32_t s_uart_fe_count;
static volatile uint32_t s_uart_ne_count;
static volatile uint32_t s_uart_pe_count;

static char s_line[GPS_SENTENCE_SIZE];
static uint8_t s_line_len;
static uint8_t s_capture;
static uint32_t s_process_ms;
static GPS_Status_t s_status;

static uint8_t s_rmc_valid;
static uint8_t s_gga_valid;
static uint8_t s_gga_quality;
static uint8_t s_gga_sats;
static uint8_t s_gga_altitude_valid;
static uint32_t s_rmc_ms;
static uint32_t s_gga_ms;
static uint32_t s_beijing_time_ms;

static uint8_t s_gp_gsa_fix;
static uint8_t s_bd_gsa_fix;
static uint8_t s_gn_gsa_fix;
static uint8_t s_gp_gsa_used;
static uint8_t s_bd_gsa_used;
static uint32_t s_gp_gsa_ms;
static uint32_t s_bd_gsa_ms;
static uint32_t s_gn_gsa_ms;

static GPS_GsvState_t s_gp_gsv;
static GPS_GsvState_t s_bd_gsv;
static GPS_GsvState_t s_gn_gsv;

static uint8_t GPS_IsFresh(uint32_t now, uint32_t then, uint32_t timeout)
{
    return ((then != 0U) && ((now - then) <= timeout)) ? 1U : 0U;
}

static uint8_t GPS_IsDigit(char ch)
{
    return ((ch >= '0') && (ch <= '9')) ? 1U : 0U;
}

static uint8_t GPS_HexValue(char ch, uint8_t *value)
{
    if ((ch >= '0') && (ch <= '9'))
    {
        *value = (uint8_t)(ch - '0');
        return 1U;
    }
    if ((ch >= 'A') && (ch <= 'F'))
    {
        *value = (uint8_t)(ch - 'A' + 10);
        return 1U;
    }
    if ((ch >= 'a') && (ch <= 'f'))
    {
        *value = (uint8_t)(ch - 'a' + 10);
        return 1U;
    }
    return 0U;
}

static uint8_t GPS_ParseUint(const char *text, uint32_t *value)
{
    uint32_t result = 0U;
    uint8_t count = 0U;

    if ((text == 0) || (value == 0) || (*text == '\0'))
    {
        return 0U;
    }
    while (*text != '\0')
    {
        if (GPS_IsDigit(*text) == 0U)
        {
            return 0U;
        }
        result = result * 10U + (uint32_t)(*text - '0');
        text++;
        count++;
        if (count > 9U)
        {
            return 0U;
        }
    }
    *value = result;
    return 1U;
}

static uint8_t GPS_ParseTenths(const char *text, int32_t *value)
{
    uint32_t integer = 0U;
    uint8_t negative = 0U;
    uint8_t digits = 0U;
    uint8_t tenth = 0U;
    uint8_t round = 0U;

    if ((text == 0) || (value == 0) || (*text == '\0'))
    {
        return 0U;
    }
    if ((*text == '-') || (*text == '+'))
    {
        negative = (*text == '-') ? 1U : 0U;
        text++;
    }
    while (GPS_IsDigit(*text) != 0U)
    {
        integer = integer * 10U + (uint32_t)(*text - '0');
        text++;
        digits++;
        if (digits > 7U)
        {
            return 0U;
        }
    }
    if (digits == 0U)
    {
        return 0U;
    }
    if (*text == '.')
    {
        text++;
        if (GPS_IsDigit(*text) != 0U)
        {
            tenth = (uint8_t)(*text - '0');
            text++;
        }
        if (GPS_IsDigit(*text) != 0U)
        {
            round = (uint8_t)(*text - '0');
            text++;
        }
        while (GPS_IsDigit(*text) != 0U)
        {
            text++;
        }
    }
    if (*text != '\0')
    {
        return 0U;
    }
    if (round >= 5U)
    {
        tenth++;
        if (tenth >= 10U)
        {
            tenth = 0U;
            integer++;
        }
    }
    *value = (int32_t)(integer * 10U + tenth);
    if (negative != 0U)
    {
        *value = -*value;
    }
    return 1U;
}

static void GPS_FormatE4(int32_t value, char *out, uint8_t out_len)
{
    char reverse[10];
    uint32_t absolute;
    uint32_t integer;
    uint32_t fraction;
    uint8_t reverse_len = 0U;
    uint8_t pos = 0U;
    uint8_t i;

    if ((out == 0) || (out_len < 8U))
    {
        return;
    }
    if (value < 0)
    {
        out[pos++] = '-';
        absolute = (uint32_t)(-value);
    }
    else
    {
        absolute = (uint32_t)value;
    }
    integer = absolute / 10000U;
    fraction = absolute % 10000U;
    do
    {
        reverse[reverse_len++] = (char)('0' + (integer % 10U));
        integer /= 10U;
    } while ((integer != 0U) && (reverse_len < sizeof(reverse)));
    for (i = 0U; i < reverse_len; i++)
    {
        out[pos++] = reverse[reverse_len - 1U - i];
    }
    out[pos++] = '.';
    out[pos++] = (char)('0' + ((fraction / 1000U) % 10U));
    out[pos++] = (char)('0' + ((fraction / 100U) % 10U));
    out[pos++] = (char)('0' + ((fraction / 10U) % 10U));
    out[pos++] = (char)('0' + (fraction % 10U));
    if (pos >= out_len)
    {
        pos = (uint8_t)(out_len - 1U);
    }
    out[pos] = '\0';
}

static uint8_t GPS_ParseCoordinate(const char *text, char hemi, uint8_t degree_digits,
                                   int32_t max_degree, char *out, uint8_t out_len)
{
    uint32_t degree = 0U;
    uint32_t minute;
    uint32_t fraction = 0U;
    uint32_t minute_e5;
    uint32_t scaled;
    uint8_t i;
    uint8_t fraction_digits = 0U;
    uint8_t round_digit = 0U;

    if ((text == 0) || (out == 0))
    {
        return 0U;
    }
    for (i = 0U; i < degree_digits; i++)
    {
        if (GPS_IsDigit(text[i]) == 0U)
        {
            return 0U;
        }
        degree = degree * 10U + (uint32_t)(text[i] - '0');
    }
    if ((GPS_IsDigit(text[degree_digits]) == 0U) ||
        (GPS_IsDigit(text[degree_digits + 1U]) == 0U))
    {
        return 0U;
    }
    minute = (uint32_t)(text[degree_digits] - '0') * 10U +
             (uint32_t)(text[degree_digits + 1U] - '0');
    text += degree_digits + 2U;
    if (*text == '.')
    {
        text++;
        while ((GPS_IsDigit(*text) != 0U) && (fraction_digits < 5U))
        {
            fraction = fraction * 10U + (uint32_t)(*text - '0');
            fraction_digits++;
            text++;
        }
        if (GPS_IsDigit(*text) != 0U)
        {
            round_digit = (uint8_t)(*text - '0');
            text++;
        }
        while (GPS_IsDigit(*text) != 0U)
        {
            text++;
        }
    }
    if ((*text != '\0') || (minute >= 60U) || (degree > (uint32_t)max_degree))
    {
        return 0U;
    }
    while (fraction_digits < 5U)
    {
        fraction *= 10U;
        fraction_digits++;
    }
    if (round_digit >= 5U)
    {
        fraction++;
        if (fraction >= 100000U)
        {
            fraction = 0U;
            minute++;
        }
    }
    minute_e5 = minute * 100000U + fraction;
    scaled = degree * 10000U + (minute_e5 + 300U) / 600U;
    if ((scaled > (uint32_t)max_degree * 10000U) ||
        ((hemi != 'N') && (hemi != 'S') && (hemi != 'E') && (hemi != 'W')))
    {
        return 0U;
    }
    GPS_FormatE4(((hemi == 'S') || (hemi == 'W')) ? -(int32_t)scaled : (int32_t)scaled,
                 out, out_len);
    return 1U;
}

static uint8_t GPS_ParseBeijingTime(const char *text)
{
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint8_t i;

    if (text == 0)
    {
        return 0U;
    }
    for (i = 0U; i < 6U; i++)
    {
        if (GPS_IsDigit(text[i]) == 0U)
        {
            return 0U;
        }
    }
    hour = (uint8_t)(((text[0] - '0') * 10) + (text[1] - '0'));
    minute = (uint8_t)(((text[2] - '0') * 10) + (text[3] - '0'));
    second = (uint8_t)(((text[4] - '0') * 10) + (text[5] - '0'));
    if ((hour >= 24U) || (minute >= 60U) || (second >= 60U))
    {
        return 0U;
    }

    hour = (uint8_t)(hour + GPS_BEIJING_UTC_OFFSET_HOURS);
    if (hour >= 24U)
    {
        hour = (uint8_t)(hour - 24U);
    }

    s_status.beijing_time[0] = (char)('0' + (hour / 10U));
    s_status.beijing_time[1] = (char)('0' + (hour % 10U));
    s_status.beijing_time[2] = ':';
    s_status.beijing_time[3] = (char)('0' + (minute / 10U));
    s_status.beijing_time[4] = (char)('0' + (minute % 10U));
    s_status.beijing_time[5] = ':';
    s_status.beijing_time[6] = (char)('0' + (second / 10U));
    s_status.beijing_time[7] = (char)('0' + (second % 10U));
    s_status.beijing_time[8] = '\0';
    s_beijing_time_ms = s_process_ms;
    return 1U;
}

static uint8_t GPS_SplitFields(char *sentence, char **fields)
{
    uint8_t count = 0U;
    char *cursor = sentence;

    fields[count++] = cursor;
    while ((*cursor != '\0') && (count < GPS_MAX_FIELDS))
    {
        if (*cursor == ',')
        {
            *cursor = '\0';
            fields[count++] = cursor + 1;
        }
        cursor++;
    }
    return count;
}

static uint8_t GPS_TalkerIs(const char *header, char first, char second)
{
    return ((header[1] == first) && (header[2] == second)) ? 1U : 0U;
}

static void GPS_UpdatePosition(const char *latitude, const char *longitude)
{
    (void)strncpy(s_status.latitude, latitude, sizeof(s_status.latitude) - 1U);
    s_status.latitude[sizeof(s_status.latitude) - 1U] = '\0';
    (void)strncpy(s_status.longitude, longitude, sizeof(s_status.longitude) - 1U);
    s_status.longitude[sizeof(s_status.longitude) - 1U] = '\0';
    s_status.has_position = 1U;
}

static void GPS_ParseRmc(char *sentence)
{
    char *field[GPS_MAX_FIELDS];
    char latitude[16];
    char longitude[16];
    uint8_t count;

    count = GPS_SplitFields(sentence, field);
    s_status.rmc_count++;
    if (count < 7U)
    {
        s_status.frame_error_count++;
        return;
    }
    (void)GPS_ParseBeijingTime(field[1]);
    s_rmc_ms = s_process_ms;
    s_rmc_valid = (field[2][0] == 'A') ? 1U : 0U;
    if (s_rmc_valid == 0U)
    {
        return;
    }
    if ((GPS_ParseCoordinate(field[3], field[4][0], 2U, 90, latitude, sizeof(latitude)) == 0U) ||
        (GPS_ParseCoordinate(field[5], field[6][0], 3U, 180, longitude, sizeof(longitude)) == 0U))
    {
        s_status.frame_error_count++;
        s_rmc_valid = 0U;
        return;
    }
    GPS_UpdatePosition(latitude, longitude);
}

static void GPS_ParseGga(char *sentence)
{
    char *field[GPS_MAX_FIELDS];
    char latitude[16];
    char longitude[16];
    uint32_t quality;
    uint32_t sats;
    int32_t altitude;
    uint8_t count;

    count = GPS_SplitFields(sentence, field);
    if (count < 10U)
    {
        s_status.frame_error_count++;
        return;
    }
    (void)GPS_ParseBeijingTime(field[1]);
    if ((GPS_ParseUint(field[6], &quality) == 0U) || (quality > 9U) ||
        (GPS_ParseUint(field[7], &sats) == 0U))
    {
        s_status.frame_error_count++;
        return;
    }
    s_gga_ms = s_process_ms;
    s_gga_quality = (uint8_t)quality;
    s_gga_sats = (sats > 99U) ? 99U : (uint8_t)sats;
    s_gga_valid = (quality > 0U) ? 1U : 0U;
    s_gga_altitude_valid = 0U;
    if (s_gga_valid == 0U)
    {
        return;
    }
    if ((GPS_ParseCoordinate(field[2], field[3][0], 2U, 90, latitude, sizeof(latitude)) == 0U) ||
        (GPS_ParseCoordinate(field[4], field[5][0], 3U, 180, longitude, sizeof(longitude)) == 0U))
    {
        s_status.frame_error_count++;
        s_gga_valid = 0U;
        return;
    }
    GPS_UpdatePosition(latitude, longitude);
    if (GPS_ParseTenths(field[9], &altitude) != 0U)
    {
        s_status.altitude_dm = altitude;
        s_gga_altitude_valid = 1U;
    }
}

static void GPS_ParseGsa(char *sentence)
{
    char *field[GPS_MAX_FIELDS];
    uint32_t fix;
    uint8_t count;
    uint8_t used = 0U;
    uint8_t i;

    count = GPS_SplitFields(sentence, field);
    if ((count < 3U) || (GPS_ParseUint(field[2], &fix) == 0U) || (fix > 3U))
    {
        s_status.frame_error_count++;
        return;
    }
    for (i = 3U; (i < count) && (i <= 14U); i++)
    {
        if (field[i][0] != '\0')
        {
            used++;
        }
    }
    if (GPS_TalkerIs(field[0], 'G', 'P') != 0U)
    {
        s_gp_gsa_fix = (uint8_t)fix;
        s_gp_gsa_used = used;
        s_gp_gsa_ms = s_process_ms;
    }
    else if ((GPS_TalkerIs(field[0], 'B', 'D') != 0U) ||
             (GPS_TalkerIs(field[0], 'G', 'B') != 0U))
    {
        s_bd_gsa_fix = (uint8_t)fix;
        s_bd_gsa_used = used;
        s_bd_gsa_ms = s_process_ms;
    }
    else
    {
        s_gn_gsa_fix = (uint8_t)fix;
        s_gn_gsa_ms = s_process_ms;
    }
}

static GPS_GsvState_t *GPS_SelectGsv(const char *header)
{
    if (GPS_TalkerIs(header, 'G', 'P') != 0U)
    {
        return &s_gp_gsv;
    }
    if ((GPS_TalkerIs(header, 'B', 'D') != 0U) || (GPS_TalkerIs(header, 'G', 'B') != 0U))
    {
        return &s_bd_gsv;
    }
    return &s_gn_gsv;
}

static void GPS_ParseGsv(char *sentence)
{
    char *field[GPS_MAX_FIELDS];
    GPS_GsvState_t *state;
    uint32_t total_messages;
    uint32_t message_number;
    uint32_t total_view;
    uint32_t cno;
    uint8_t count;
    uint8_t i;

    count = GPS_SplitFields(sentence, field);
    if ((count < 4U) ||
        (GPS_ParseUint(field[1], &total_messages) == 0U) ||
        (GPS_ParseUint(field[2], &message_number) == 0U) ||
        (GPS_ParseUint(field[3], &total_view) == 0U) ||
        (total_messages == 0U) || (total_messages > 9U) ||
        (message_number == 0U) || (message_number > total_messages))
    {
        s_status.frame_error_count++;
        return;
    }
    state = GPS_SelectGsv(field[0]);
    if (message_number == 1U)
    {
        state->active = 1U;
        state->total_messages = (uint8_t)total_messages;
        state->next_message = 1U;
        state->temp_view = (total_view > 99U) ? 99U : (uint8_t)total_view;
        state->temp_max_cno = 0U;
        state->temp_has_cno = 0U;
    }
    if ((state->active == 0U) ||
        (state->total_messages != (uint8_t)total_messages) ||
        (state->next_message != (uint8_t)message_number))
    {
        state->active = 0U;
        s_status.frame_error_count++;
        return;
    }
    for (i = 7U; i < count; i = (uint8_t)(i + 4U))
    {
        if ((field[i][0] != '\0') && (GPS_ParseUint(field[i], &cno) != 0U) && (cno <= 99U))
        {
            state->temp_has_cno = 1U;
            if (cno > state->temp_max_cno)
            {
                state->temp_max_cno = (uint8_t)cno;
            }
        }
    }
    if (message_number == total_messages)
    {
        state->view = state->temp_view;
        state->max_cno = state->temp_max_cno;
        state->has_cno = state->temp_has_cno;
        state->update_ms = s_process_ms;
        state->active = 0U;
    }
    else
    {
        state->next_message++;
    }
}

static void GPS_ParseTxt(char *sentence)
{
    char *field[GPS_MAX_FIELDS];
    uint8_t count;
    uint8_t i;

    count = GPS_SplitFields(sentence, field);
    for (i = 1U; i < count; i++)
    {
        if (strstr(field[i], "ANTENNA SHORT") != 0)
        {
            s_status.antenna = GPS_ANT_SHORT;
            return;
        }
        if (strstr(field[i], "ANTENNA OPEN") != 0)
        {
            s_status.antenna = GPS_ANT_OPEN;
            return;
        }
        if (strstr(field[i], "ANTENNA OK") != 0)
        {
            s_status.antenna = GPS_ANT_OK;
            return;
        }
    }
}

static uint8_t GPS_IsSupportedTalker(const char *sentence)
{
    return (GPS_TalkerIs(sentence, 'G', 'N') || GPS_TalkerIs(sentence, 'G', 'P') ||
            GPS_TalkerIs(sentence, 'B', 'D') || GPS_TalkerIs(sentence, 'G', 'B')) ? 1U : 0U;
}

static void GPS_ParseSentence(char *sentence)
{
    char *star;
    uint8_t checksum = 0U;
    uint8_t high;
    uint8_t low;
    uint8_t expected;
    char *cursor;

    if ((sentence == 0) || (sentence[0] != '$'))
    {
        s_status.frame_error_count++;
        return;
    }
    star = strchr(sentence, '*');
    if ((star == 0) || (star[1] == '\0') || (star[2] == '\0') || (star[3] != '\0') ||
        (GPS_HexValue(star[1], &high) == 0U) || (GPS_HexValue(star[2], &low) == 0U))
    {
        s_status.frame_error_count++;
        return;
    }
    cursor = sentence + 1;
    while (cursor < star)
    {
        checksum ^= (uint8_t)*cursor;
        cursor++;
    }
    expected = (uint8_t)((high << 4U) | low);
    if (checksum != expected)
    {
        s_status.checksum_error_count++;
        return;
    }
    *star = '\0';
    if ((strlen(sentence) < 6U) || (GPS_IsSupportedTalker(sentence) == 0U))
    {
        s_status.frame_error_count++;
        return;
    }
    (void)memcpy(s_status.last_sentence, sentence, 6U);
    s_status.last_sentence[6] = '\0';
    s_status.nmea_count++;
    if ((sentence[3] == 'R') && (sentence[4] == 'M') && (sentence[5] == 'C'))
    {
        GPS_ParseRmc(sentence);
    }
    else if ((sentence[3] == 'G') && (sentence[4] == 'G') && (sentence[5] == 'A'))
    {
        GPS_ParseGga(sentence);
    }
    else if ((sentence[3] == 'G') && (sentence[4] == 'S') && (sentence[5] == 'A'))
    {
        GPS_ParseGsa(sentence);
    }
    else if ((sentence[3] == 'G') && (sentence[4] == 'S') && (sentence[5] == 'V'))
    {
        GPS_ParseGsv(sentence);
    }
    else if ((sentence[3] == 'T') && (sentence[4] == 'X') && (sentence[5] == 'T'))
    {
        GPS_ParseTxt(sentence);
    }
}

static void GPS_RingPush(uint8_t byte)
{
    uint16_t next = (uint16_t)((s_head + 1U) & GPS_RING_MASK);

    if (next == s_tail)
    {
        s_ring_overflow_count++;
        return;
    }
    s_ring[s_head] = byte;
    s_head = next;
}

static uint8_t GPS_RingPop(uint8_t *byte)
{
    if (s_head == s_tail)
    {
        return 0U;
    }
    *byte = s_ring[s_tail];
    s_tail = (uint16_t)((s_tail + 1U) & GPS_RING_MASK);
    return 1U;
}

static void GPS_UpdateDerived(uint32_t now)
{
    uint8_t rmc_fresh;
    uint8_t gga_fresh;
    uint8_t gp_gsa_fresh;
    uint8_t bd_gsa_fresh;
    uint8_t gn_gsa_fresh;
    uint8_t gp_gsv_fresh;
    uint8_t bd_gsv_fresh;
    uint8_t gn_gsv_fresh;
    uint8_t fix_dimension = 0U;
    uint8_t max_cno = 0U;
    uint8_t has_cno = 0U;

    s_status.link_up = ((s_seen_rx != 0U) && ((now - s_last_rx_ms) <= GPS_LINK_TIMEOUT_MS)) ? 1U : 0U;
    rmc_fresh = GPS_IsFresh(now, s_rmc_ms, GPS_NAV_TIMEOUT_MS);
    gga_fresh = GPS_IsFresh(now, s_gga_ms, GPS_NAV_TIMEOUT_MS);
    s_status.fix_valid = ((s_status.link_up != 0U) &&
                          (((rmc_fresh != 0U) && (s_rmc_valid != 0U)) ||
                           ((gga_fresh != 0U) && (s_gga_valid != 0U)))) ? 1U : 0U;
    s_status.fix_quality = (gga_fresh != 0U) ? s_gga_quality : 0U;
    s_status.sats_used = (gga_fresh != 0U) ? s_gga_sats : GPS_VALUE_UNKNOWN;
    s_status.beijing_time_valid = ((s_status.link_up != 0U) &&
                                   (GPS_IsFresh(now, s_beijing_time_ms, GPS_NAV_TIMEOUT_MS) != 0U)) ? 1U : 0U;
    s_status.altitude_valid = ((gga_fresh != 0U) && (s_gga_valid != 0U) &&
                               (s_gga_altitude_valid != 0U)) ? 1U : 0U;

    gp_gsa_fresh = GPS_IsFresh(now, s_gp_gsa_ms, GPS_SAT_TIMEOUT_MS);
    bd_gsa_fresh = GPS_IsFresh(now, s_bd_gsa_ms, GPS_SAT_TIMEOUT_MS);
    gn_gsa_fresh = GPS_IsFresh(now, s_gn_gsa_ms, GPS_SAT_TIMEOUT_MS);
    s_status.gps_used = (gp_gsa_fresh != 0U) ? s_gp_gsa_used : GPS_VALUE_UNKNOWN;
    s_status.bds_used = (bd_gsa_fresh != 0U) ? s_bd_gsa_used : GPS_VALUE_UNKNOWN;
    if ((gp_gsa_fresh != 0U) && (s_gp_gsa_fix > fix_dimension))
    {
        fix_dimension = s_gp_gsa_fix;
    }
    if ((bd_gsa_fresh != 0U) && (s_bd_gsa_fix > fix_dimension))
    {
        fix_dimension = s_bd_gsa_fix;
    }
    if ((gn_gsa_fresh != 0U) && (s_gn_gsa_fix > fix_dimension))
    {
        fix_dimension = s_gn_gsa_fix;
    }
    if (s_status.fix_valid == 0U)
    {
        s_status.fix_type = GPS_FIX_NONE;
    }
    else if (fix_dimension == 3U)
    {
        s_status.fix_type = GPS_FIX_3D;
    }
    else if (fix_dimension == 2U)
    {
        s_status.fix_type = GPS_FIX_2D;
    }
    else
    {
        s_status.fix_type = GPS_FIX_UNKNOWN;
    }

    gp_gsv_fresh = GPS_IsFresh(now, s_gp_gsv.update_ms, GPS_SAT_TIMEOUT_MS);
    bd_gsv_fresh = GPS_IsFresh(now, s_bd_gsv.update_ms, GPS_SAT_TIMEOUT_MS);
    gn_gsv_fresh = GPS_IsFresh(now, s_gn_gsv.update_ms, GPS_SAT_TIMEOUT_MS);
    s_status.gps_view = (gp_gsv_fresh != 0U) ? s_gp_gsv.view : GPS_VALUE_UNKNOWN;
    s_status.bds_view = (bd_gsv_fresh != 0U) ? s_bd_gsv.view : GPS_VALUE_UNKNOWN;
    if ((gp_gsv_fresh != 0U) || (bd_gsv_fresh != 0U))
    {
        s_status.sats_view = 0U;
        if (gp_gsv_fresh != 0U)
        {
            s_status.sats_view = (uint8_t)(s_status.sats_view + s_gp_gsv.view);
            if (s_gp_gsv.has_cno != 0U)
            {
                max_cno = s_gp_gsv.max_cno;
                has_cno = 1U;
            }
        }
        if (bd_gsv_fresh != 0U)
        {
            s_status.sats_view = (uint8_t)(s_status.sats_view + s_bd_gsv.view);
            if ((s_bd_gsv.has_cno != 0U) && ((has_cno == 0U) || (s_bd_gsv.max_cno > max_cno)))
            {
                max_cno = s_bd_gsv.max_cno;
                has_cno = 1U;
            }
        }
    }
    else if (gn_gsv_fresh != 0U)
    {
        s_status.sats_view = s_gn_gsv.view;
        if (s_gn_gsv.has_cno != 0U)
        {
            max_cno = s_gn_gsv.max_cno;
            has_cno = 1U;
        }
    }
    else
    {
        s_status.sats_view = GPS_VALUE_UNKNOWN;
    }
    s_status.max_cno = (has_cno != 0U) ? max_cno : GPS_VALUE_UNKNOWN;
    s_status.ring_overflow_count = s_ring_overflow_count;
    s_status.uart_ore_count = s_uart_ore_count;
    s_status.uart_fe_count = s_uart_fe_count;
    s_status.uart_ne_count = s_uart_ne_count;
    s_status.uart_pe_count = s_uart_pe_count;
}

void USART3_IRQHandler(void)
{
    uint32_t sr = USART3->SR;
    uint8_t data = 0U;
    uint8_t has_data = ((sr & USART_SR_RXNE) != 0U) ? 1U : 0U;

    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_FE | USART_SR_NE | USART_SR_PE)) != 0U)
    {
        data = (uint8_t)(USART3->DR & 0xFFU);
    }
    if ((sr & USART_SR_ORE) != 0U)
    {
        s_uart_ore_count++;
    }
    if ((sr & USART_SR_FE) != 0U)
    {
        s_uart_fe_count++;
    }
    if ((sr & USART_SR_NE) != 0U)
    {
        s_uart_ne_count++;
    }
    if ((sr & USART_SR_PE) != 0U)
    {
        s_uart_pe_count++;
    }
    if (has_data != 0U)
    {
        s_seen_rx = 1U;
        s_last_rx_ms = HAL_GetTick();
        if ((sr & (USART_SR_FE | USART_SR_NE | USART_SR_PE)) == 0U)
        {
            GPS_RingPush(data);
        }
    }
}

void GPS_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_USART3_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpio.Pin = GPS_TX_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPS_TX_PORT, &gpio);

    gpio.Pin = GPS_RX_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPS_RX_PORT, &gpio);

    s_gps_uart.Instance = GPS_UART;
    s_gps_uart.Init.BaudRate = GPS_BAUD;
    s_gps_uart.Init.WordLength = UART_WORDLENGTH_8B;
    s_gps_uart.Init.StopBits = UART_STOPBITS_1;
    s_gps_uart.Init.Parity = UART_PARITY_NONE;
    s_gps_uart.Init.Mode = UART_MODE_TX_RX;
    s_gps_uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    s_gps_uart.Init.OverSampling = UART_OVERSAMPLING_16;
    (void)HAL_UART_Init(&s_gps_uart);

    HAL_NVIC_SetPriority(GPS_UART_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(GPS_UART_IRQn);
    __HAL_UART_ENABLE_IT(&s_gps_uart, UART_IT_RXNE);
    __HAL_UART_ENABLE_IT(&s_gps_uart, UART_IT_PE);
    __HAL_UART_ENABLE_IT(&s_gps_uart, UART_IT_ERR);

    memset(&s_status, 0, sizeof(s_status));
    memset(&s_gp_gsv, 0, sizeof(s_gp_gsv));
    memset(&s_bd_gsv, 0, sizeof(s_bd_gsv));
    memset(&s_gn_gsv, 0, sizeof(s_gn_gsv));
    (void)strncpy(s_status.latitude, "--.----", sizeof(s_status.latitude) - 1U);
    (void)strncpy(s_status.longitude, "---.----", sizeof(s_status.longitude) - 1U);
    (void)strncpy(s_status.beijing_time, "--:--:--", sizeof(s_status.beijing_time) - 1U);
    s_status.sats_used = GPS_VALUE_UNKNOWN;
    s_status.sats_view = GPS_VALUE_UNKNOWN;
    s_status.gps_used = GPS_VALUE_UNKNOWN;
    s_status.gps_view = GPS_VALUE_UNKNOWN;
    s_status.bds_used = GPS_VALUE_UNKNOWN;
    s_status.bds_view = GPS_VALUE_UNKNOWN;
    s_status.max_cno = GPS_VALUE_UNKNOWN;
}

void GPS_Process(void)
{
    uint8_t ch;

    s_process_ms = HAL_GetTick();
    while (GPS_RingPop(&ch) != 0U)
    {
        if (ch == (uint8_t)'$')
        {
            if ((s_capture != 0U) && (s_line_len != 0U))
            {
                s_status.frame_error_count++;
            }
            s_line_len = 0U;
            s_line[s_line_len++] = '$';
            s_capture = 1U;
            continue;
        }
        if (s_capture == 0U)
        {
            continue;
        }
        if (ch == (uint8_t)'\r')
        {
            continue;
        }
        if (ch == (uint8_t)'\n')
        {
            if (s_line_len > 6U)
            {
                s_line[s_line_len] = '\0';
                GPS_ParseSentence(s_line);
            }
            else
            {
                s_status.frame_error_count++;
            }
            s_capture = 0U;
            s_line_len = 0U;
            continue;
        }
        if (s_line_len >= (GPS_SENTENCE_SIZE - 1U))
        {
            s_status.frame_error_count++;
            s_capture = 0U;
            s_line_len = 0U;
            continue;
        }
        s_line[s_line_len++] = (char)ch;
    }
    GPS_UpdateDerived(s_process_ms);
}

const GPS_Status_t *GPS_GetStatus(void)
{
    return &s_status;
}
