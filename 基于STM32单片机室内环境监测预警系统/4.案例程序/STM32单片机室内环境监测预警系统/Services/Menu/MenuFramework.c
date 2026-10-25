/*
 * 文件作用:
 *   OLED 菜单框架实现。适用于无 RTOS 的 MCU 主循环项目。
 *
 * 运行模型:
 *   Key_Scan() 产生离散按键事件，MF_Process() 修改菜单状态，
 *   MF_Render() 在 dirty 标志置位时刷新 OLED。
 */

#include "Services/Menu/MenuFramework.h"

#include <string.h>
#include <limits.h>

typedef enum
{
    NAV_MENU = 0,
    NAV_CUSTOM_PAGE,
    NAV_VALUE_EDIT
} NavMode_t;

typedef struct
{
    const MF_Menu_t *menu;
} NavFrame_t;

static const char MF_EMPTY_TEXT[] = "";


static NavFrame_t s_nav_stack[MF_NAV_STACK_DEPTH];
static int8_t s_nav_depth = -1;

static const MF_Menu_t *s_cur_menu = 0;
static NavMode_t s_nav_mode = NAV_MENU;
static MF_CursorStyle_t s_cursor_style = MF_CURSOR_REVERSE;
static uint8_t s_started = 0U;
static uint8_t s_dirty = 0U;

static MF_CustomPageCb s_custom_page_cb = 0;
#if !MF_CUSTOM_ONLY
static const MF_Item_t *s_editing_item = 0;
static int32_t s_edit_backup = 0;
#endif

static char s_line_buf[MF_LINE_BUF_SIZE];

static void MF_MarkDirty(void);
static const char *MF_SafeText(const char *text);
static void MF_NormalizeMenu(const MF_Menu_t *menu);
static const MF_Item_t *MF_GetSelectedItem(void);
static uint8_t MF_CopyLimited(char *dst, uint16_t dst_size, const char *src, uint8_t max_chars);
static uint8_t MF_AppendLimited(char *dst, uint16_t dst_size, uint16_t *pos, const char *src);
#if !MF_CUSTOM_ONLY
static void MF_FormatValue(int32_t value, const char *unit, uint8_t editing);
#endif
static int16_t MF_StrPixelWidth(const char *s);
static void MF_UpdateScroll(const MF_Menu_t *menu);
static void MF_PushMenu(const MF_Menu_t *menu);
static void MF_PopMenu(void);
static void MF_DrawCursor(int16_t y, uint8_t width, uint8_t height);
static void MF_DrawTitle(const char *title);
#if !MF_CUSTOM_ONLY
static void MF_DrawProgressBar(int16_t x, int16_t y, uint8_t w, uint8_t h, uint8_t ratio_percent);
#endif
static void MF_RenderMenuList(void);
#if !MF_CUSTOM_ONLY
static void MF_RenderValueEdit(void);
#endif
static void MF_RenderCustomPage(void);
static void MF_HandleMenuInput(KeyEvent_t key);
#if !MF_CUSTOM_ONLY
static void MF_HandleValueInput(KeyEvent_t key);
#endif
static void MF_HandleCustomInput(KeyEvent_t key);

static void MF_MarkDirty(void)
{
    s_dirty = 1U;
}

static const char *MF_SafeText(const char *text)
{
    return (text != 0) ? text : MF_EMPTY_TEXT;
}

static void MF_NormalizeMenu(const MF_Menu_t *menu)
{
    if ((menu == 0) || (menu->state == 0))
    {
        return;
    }

    if (menu->item_count == 0U)
    {
        menu->state->select_index = 0;
        menu->state->scroll_offset = 0;
        return;
    }

    if (menu->state->select_index >= menu->item_count)
    {
        menu->state->select_index = (uint8_t)(menu->item_count - 1U);
    }

    MF_UpdateScroll(menu);
}

static const MF_Item_t *MF_GetSelectedItem(void)
{
    if ((s_cur_menu == 0) || (s_cur_menu->item_count == 0U))
    {
        return 0;
    }

    MF_NormalizeMenu(s_cur_menu);
    return &s_cur_menu->items[s_cur_menu->state->select_index];
}

static uint8_t MF_CopyLimited(char *dst, uint16_t dst_size, const char *src, uint8_t max_chars)
{
    uint8_t copied = 0U, units=0U;

    if ((dst == 0) || (dst_size == 0U))
    {
        return 0U;
    }

    src = MF_SafeText(src);
    while(src[copied]) {
        uint8_t n=1U,u=1U,j;
        uint8_t lead=(uint8_t)src[copied];
        if(lead>=0x80U) { n=(uint8_t)((lead&0xF0U)==0xE0U?3U:((lead&0xE0U)==0xC0U?2U:4U)); u=2U; }
        if(units+u>max_chars || copied+n>=dst_size) break;
        for(j=1;j<n;j++) if(!src[copied+j] || ((uint8_t)src[copied+j]&0xC0U)!=0x80U) break;
        if(j!=n) break;
        for(j=0;j<n;j++) { dst[copied]=src[copied]; copied++; }
        units=(uint8_t)(units+u);
    }

    dst[copied] = '\0';
    return copied;
}

static uint8_t MF_AppendLimited(char *dst, uint16_t dst_size, uint16_t *pos, const char *src)
{
    if ((dst == 0) || (dst_size == 0U) || (pos == 0) || (*pos >= dst_size))
    {
        return 0U;
    }

    src = MF_SafeText(src);
    while ((*src != '\0') && (*pos < (uint16_t)(dst_size - 1U)))
    {
        dst[*pos] = *src;
        (*pos)++;
        src++;
    }
    dst[*pos] = '\0';

    return (*src == '\0') ? 1U : 0U;
}

#if !MF_CUSTOM_ONLY
static void MF_FormatValue(int32_t value, const char *unit, uint8_t editing)
{
    char digits[10];
    uint8_t count = 0U;
    uint16_t pos = 0U;
    uint32_t magnitude = (uint32_t)value;
    if (editing != 0U) { s_line_buf[pos++] = '<'; s_line_buf[pos++] = ' '; }
    if (value < 0) { s_line_buf[pos++] = '-'; magnitude = 0U - magnitude; }
    do { digits[count++] = (char)('0' + magnitude % 10U); magnitude /= 10U; } while (magnitude != 0U);
    while (count != 0U) s_line_buf[pos++] = digits[--count];
    s_line_buf[pos] = '\0';
    (void)MF_AppendLimited(s_line_buf, sizeof(s_line_buf), &pos, unit);
    if (editing != 0U) (void)MF_AppendLimited(s_line_buf, sizeof(s_line_buf), &pos, " >");
}

#endif
static int16_t MF_StrPixelWidth(const char *s)
{
    int16_t width=0;

    s = MF_SafeText(s);
    while(*s && width<1024) {
        uint8_t n=1,j;
        if((uint8_t)*s>=0x80) { n=(uint8_t)(((uint8_t)*s&0xF0)==0xE0?3:(((uint8_t)*s&0xE0)==0xC0?2:4)); width+=16; }
        else width+=8;
        for(j=0;j<n && *s;j++) s++;
    }

    return width;
}

static void MF_UpdateScroll(const MF_Menu_t *menu)
{
    uint8_t max_offset = 0U;

    if ((menu == 0) || (menu->state == 0))
    {
        return;
    }

    if (menu->item_count <= MF_DISPLAY_LINES)
    {
        menu->state->scroll_offset = 0;
        return;
    }

    if (menu->state->select_index >= (menu->state->scroll_offset + MF_DISPLAY_LINES))
    {
        menu->state->scroll_offset = (uint8_t)(menu->state->select_index - MF_DISPLAY_LINES + 1);
    }

    if (menu->state->select_index < menu->state->scroll_offset)
    {
        menu->state->scroll_offset = menu->state->select_index;
    }

    max_offset = (uint8_t)(menu->item_count - MF_DISPLAY_LINES);
    if (menu->state->scroll_offset > max_offset)
    {
        menu->state->scroll_offset = max_offset;
    }
}

static void MF_PushMenu(const MF_Menu_t *menu)
{
    if ((menu == 0) || (menu->state == 0) || ((menu->item_count != 0U) && (menu->items == 0)) || (s_cur_menu == 0) || (s_nav_depth < 0) ||
        (s_nav_depth >= (MF_NAV_STACK_DEPTH - 1)))
    {
        return;
    }

    s_nav_stack[s_nav_depth].menu = s_cur_menu;
    s_nav_depth++;
    s_cur_menu = menu;
    MF_NormalizeMenu(s_cur_menu);
    MF_MarkDirty();
}

static void MF_PopMenu(void)
{
    if ((s_nav_depth <= 0) || (s_nav_depth > (MF_NAV_STACK_DEPTH - 1)))
    {
        return;
    }

    s_cur_menu = s_nav_stack[s_nav_depth - 1].menu;
    s_nav_stack[s_nav_depth - 1].menu = 0;
    s_nav_depth--;
    MF_NormalizeMenu(s_cur_menu);
    MF_MarkDirty();
}

static void MF_DrawCursor(int16_t y, uint8_t width, uint8_t height)
{
    if (s_cursor_style == MF_CURSOR_REVERSE)
    {
        OLED_ReverseArea(0, y, width, height);
    }
    else
    {
        OLED_DrawRectangle(MF_CURSOR_PADDING,
                           (int16_t)(y + MF_CURSOR_PADDING),
                           (uint8_t)(width - 2U * MF_CURSOR_PADDING),
                           (uint8_t)(height - 2U * MF_CURSOR_PADDING),
                           OLED_UNFILLED);
    }
}

static void MF_DrawTitle(const char *title)
{
    int16_t text_w = 0;
    int16_t x = 0;

    (void)MF_CopyLimited(s_line_buf, sizeof(s_line_buf), title, MF_MAX_LINE_CHARS);
    text_w = MF_StrPixelWidth(s_line_buf);
    x = (int16_t)((MF_SCREEN_WIDTH - text_w) / 2);
    if (x < 0)
    {
        x = 0;
    }

    OLED_ShowString(x, 0, s_line_buf, MF_FONT);
    OLED_DrawLine(0, MF_TITLE_HEIGHT, MF_SCREEN_WIDTH, MF_TITLE_HEIGHT);
}

#if !MF_CUSTOM_ONLY
static void MF_DrawProgressBar(int16_t x, int16_t y, uint8_t w, uint8_t h, uint8_t ratio_percent)
{
    uint8_t fill_w = 0U;

    if (ratio_percent > 100U)
    {
        ratio_percent = 100U;
    }

    OLED_DrawRectangle(x, y, w, h, OLED_UNFILLED);
    if ((w > 2U) && (h > 2U))
    {
        fill_w = (uint8_t)(((uint16_t)(w - 2U) * ratio_percent) / 100U);
        if (fill_w > 0U)
        {
            OLED_DrawRectangle((int16_t)(x + 1), (int16_t)(y + 1), fill_w, (uint8_t)(h - 2U), OLED_FILLED);
        }
    }
}

#endif
static void MF_RenderMenuList(void)
{
    const MF_Menu_t *menu = s_cur_menu;
    int8_t rel = 0;
    uint8_t i = 0U;

    if ((menu == 0) || (menu->state == 0))
    {
        MF_DrawTitle("No Menu");
        return;
    }

    MF_NormalizeMenu(menu);
    MF_DrawTitle(menu->title);

    for (i = 0U; i < MF_DISPLAY_LINES; i++)
    {
        uint16_t idx = (uint16_t)menu->state->scroll_offset + i;
        int16_t y = (int16_t)(MF_TITLE_HEIGHT + i * MF_LINE_HEIGHT);
        const MF_Item_t *item = 0;

        if (idx >= menu->item_count)
        {
            break;
        }

        item = &menu->items[idx];
        switch (item->type)
        {
        case MF_ITEM_SUBMENU:
        case MF_ITEM_CUSTOM_PAGE:
        {
            uint16_t pos = 0U;

            (void)MF_CopyLimited(s_line_buf, sizeof(s_line_buf), item->text, (uint8_t)(MF_MAX_LINE_CHARS - 2U));
            pos = (uint16_t)strlen(s_line_buf);
            (void)MF_AppendLimited(s_line_buf, sizeof(s_line_buf), &pos, " >");
            OLED_ShowString(4, y, s_line_buf, MF_FONT);
            break;
        }

        case MF_ITEM_ACTION:
            (void)MF_CopyLimited(s_line_buf, sizeof(s_line_buf), item->text, (uint8_t)(MF_MAX_LINE_CHARS - 1U));
            OLED_ShowString(4, y, s_line_buf, MF_FONT);
            break;

#if !MF_CUSTOM_ONLY
        case MF_ITEM_TOGGLE:
        {
            const char *state_str = ((item->toggle.bool_ptr != 0) && (*(item->toggle.bool_ptr) != 0U)) ? "ON" : "OFF";
            int16_t state_w = MF_StrPixelWidth(state_str);

            (void)MF_CopyLimited(s_line_buf, sizeof(s_line_buf), item->text, 10U);
            OLED_ShowString(4, y, s_line_buf, MF_FONT);
            OLED_ShowString((int16_t)(MF_SCREEN_WIDTH - state_w - 4), y, (char *)state_str, MF_FONT);
            break;
        }

        case MF_ITEM_VALUE:
        {
            int32_t val = (item->value.value_ptr != 0) ? *(item->value.value_ptr) : 0;
            const char *unit = MF_SafeText(item->value.unit);
            int16_t value_w = 0;

            (void)MF_CopyLimited(s_line_buf, sizeof(s_line_buf), item->text, 8U);
            OLED_ShowString(4, y, s_line_buf, MF_FONT);
            MF_FormatValue(val, unit, 0U);
            value_w = MF_StrPixelWidth(s_line_buf);
            if (value_w > (MF_SCREEN_WIDTH - 4))
            {
                value_w = MF_SCREEN_WIDTH - 4;
            }
            OLED_ShowString((int16_t)(MF_SCREEN_WIDTH - value_w - 4), y, s_line_buf, MF_FONT);
            break;
        }

#endif
        default:
            break;
        }
    }

    if (menu->item_count > MF_DISPLAY_LINES)
    {
        if (menu->state->scroll_offset > 0)
        {
            OLED_ShowChar(120, MF_TITLE_HEIGHT, '^', MF_FONT);
        }
        if (menu->state->scroll_offset < (uint8_t)(menu->item_count - MF_DISPLAY_LINES))
        {
            OLED_ShowChar(120, (int16_t)(MF_SCREEN_HEIGHT - MF_LINE_HEIGHT), 'v', MF_FONT);
        }
    }

    if (menu->item_count > 0U)
    {
        rel = (int8_t)(menu->state->select_index - menu->state->scroll_offset);
        if ((rel >= 0) && (rel < MF_DISPLAY_LINES))
        {
            MF_DrawCursor((int16_t)(MF_TITLE_HEIGHT + rel * MF_LINE_HEIGHT), MF_SCREEN_WIDTH, MF_LINE_HEIGHT);
        }
    }
}

#if !MF_CUSTOM_ONLY
static void MF_RenderValueEdit(void)
{
    int32_t val = 0;
    uint8_t ratio = 0U;
    int16_t value_w = 0;
    int16_t value_x = 0;
    const char *unit = MF_EMPTY_TEXT;

    if ((s_editing_item == 0) || (s_editing_item->value.value_ptr == 0))
    {
        s_nav_mode = NAV_MENU;
        s_editing_item = 0;
        MF_RenderMenuList();
        return;
    }

    val = *(s_editing_item->value.value_ptr);
    unit = MF_SafeText(s_editing_item->value.unit);
    MF_DrawTitle("Edit Value");
    OLED_ShowString(4, (int16_t)(MF_TITLE_HEIGHT + 2), (char *)MF_SafeText(s_editing_item->text), MF_FONT);

    MF_FormatValue(val, unit, 1U);
    value_w = MF_StrPixelWidth(s_line_buf);
    value_x = (int16_t)((MF_SCREEN_WIDTH - value_w) / 2);
    if (value_x < 0)
    {
        value_x = 0;
    }
    OLED_ShowString(value_x, (int16_t)(MF_TITLE_HEIGHT + 20), s_line_buf, MF_FONT);

    if (s_editing_item->value.max_val > s_editing_item->value.min_val)
    {
        uint32_t range = (uint32_t)s_editing_item->value.max_val - (uint32_t)s_editing_item->value.min_val;
        uint32_t offset;
        if (val <= s_editing_item->value.min_val) offset = 0U;
        else if (val >= s_editing_item->value.max_val) offset = range;
        else offset = (uint32_t)val - (uint32_t)s_editing_item->value.min_val;
        /* Scale before multiplication: bounded error below one percent, no 64-bit division library. */
        while (range > (UINT32_MAX / 100U)) { range >>= 1; offset >>= 1; }
        ratio = (uint8_t)((offset * 100U) / range);
    }
    MF_DrawProgressBar(4, (int16_t)(MF_TITLE_HEIGHT + 38), (uint8_t)(MF_SCREEN_WIDTH - 8U), 6U, ratio);
    OLED_ShowString(4, (int16_t)(MF_SCREEN_HEIGHT - 10), "OK Save B Cancel", OLED_6X8);
}

#endif
static void MF_RenderCustomPage(void)
{
    uint8_t exit_flag = 0U;

    if (s_custom_page_cb == 0)
    {
        s_nav_mode = NAV_MENU;
        MF_RenderMenuList();
        return;
    }

    s_custom_page_cb(KEY_NONE, &exit_flag);
    if (exit_flag != 0U)
    {
        s_custom_page_cb = 0;
        s_nav_mode = NAV_MENU;
        MF_MarkDirty();
    }
}

static void MF_HandleMenuInput(KeyEvent_t key)
{
    const MF_Menu_t *menu = s_cur_menu;
    const MF_Item_t *item = 0;

    if ((menu == 0) || (menu->item_count == 0U))
    {
        if (key == KEY_BACK)
        {
            MF_PopMenu();
        }
        return;
    }

    MF_NormalizeMenu(menu);

    if (key == KEY_DOWN)
    {
        menu->state->select_index++;
        if (menu->state->select_index >= menu->item_count)
        {
            menu->state->select_index = 0;
        }
        MF_UpdateScroll(menu);
        MF_MarkDirty();
    }
    else if (key == KEY_UP)
    {
        if (menu->state->select_index <= 0)
        {
            menu->state->select_index = (uint8_t)(menu->item_count - 1U);
        }
        else
        {
            menu->state->select_index--;
        }
        MF_UpdateScroll(menu);
        MF_MarkDirty();
    }
    else if (key == KEY_ENTER)
    {
        item = MF_GetSelectedItem();
        if (item == 0)
        {
            return;
        }

        switch (item->type)
        {
        case MF_ITEM_SUBMENU:
            MF_PushMenu(item->submenu.child_menu);
            break;

        case MF_ITEM_ACTION:
            if (item->action.callback != 0)
            {
                item->action.callback();
                MF_MarkDirty();
            }
            break;

#if !MF_CUSTOM_ONLY
        case MF_ITEM_TOGGLE:
            if (item->toggle.bool_ptr != 0)
            {
                *(item->toggle.bool_ptr) = (*(item->toggle.bool_ptr) == 0U) ? 1U : 0U;
                if (item->toggle.on_change != 0)
                {
                    item->toggle.on_change();
                }
                MF_MarkDirty();
            }
            break;

        case MF_ITEM_VALUE:
            if ((item->value.value_ptr != 0) && (item->value.step > 0) &&
                (item->value.min_val <= item->value.max_val))
            {
                if (*item->value.value_ptr < item->value.min_val) *item->value.value_ptr = item->value.min_val;
                if (*item->value.value_ptr > item->value.max_val) *item->value.value_ptr = item->value.max_val;
                s_editing_item = item;
                s_edit_backup = *(item->value.value_ptr);
                s_nav_mode = NAV_VALUE_EDIT;
                MF_MarkDirty();
            }
            break;

#endif
        case MF_ITEM_CUSTOM_PAGE:
            if (item->custom.render != 0)
            {
                s_custom_page_cb = item->custom.render;
                s_nav_mode = NAV_CUSTOM_PAGE;
                MF_MarkDirty();
            }
            break;

        default:
            break;
        }
    }
    else if (key == KEY_BACK)
    {
        MF_PopMenu();
    }
}

#if !MF_CUSTOM_ONLY
static void MF_HandleValueInput(KeyEvent_t key)
{
    int32_t *value = 0;
    int32_t next_value = 0;

    if ((s_editing_item == 0) || (s_editing_item->value.value_ptr == 0))
    {
        s_editing_item = 0;
        s_nav_mode = NAV_MENU;
        MF_MarkDirty();
        return;
    }

    value = s_editing_item->value.value_ptr;
    next_value = *value;

    if (*value < s_editing_item->value.min_val) *value = s_editing_item->value.min_val;
    if (*value > s_editing_item->value.max_val) *value = s_editing_item->value.max_val;
    next_value = *value;
    if (key == KEY_UP)
    {
        uint32_t distance = (uint32_t)s_editing_item->value.max_val - (uint32_t)next_value;
        next_value = ((uint32_t)s_editing_item->value.step >= distance) ?
            s_editing_item->value.max_val : next_value + s_editing_item->value.step;
    }
    else if (key == KEY_DOWN)
    {
        uint32_t distance = (uint32_t)next_value - (uint32_t)s_editing_item->value.min_val;
        next_value = ((uint32_t)s_editing_item->value.step >= distance) ?
            s_editing_item->value.min_val : next_value - s_editing_item->value.step;
    }
    else if (key == KEY_ENTER)
    {
        s_editing_item = 0;
        s_nav_mode = NAV_MENU;
        MF_MarkDirty();
        return;
    }
    else if (key == KEY_BACK)
    {
        *value = s_edit_backup;
        if (s_editing_item->value.on_change != 0)
        {
            s_editing_item->value.on_change(*value);
        }
        s_editing_item = 0;
        s_nav_mode = NAV_MENU;
        MF_MarkDirty();
        return;
    }

    if (next_value != *value)
    {
        *value = next_value;
        if (s_editing_item->value.on_change != 0)
        {
            s_editing_item->value.on_change(*value);
        }
        MF_MarkDirty();
    }
}

#endif
static void MF_HandleCustomInput(KeyEvent_t key)
{
    uint8_t exit_flag = 0U;

    if (s_custom_page_cb == 0)
    {
        s_nav_mode = NAV_MENU;
        MF_MarkDirty();
        return;
    }

    s_custom_page_cb(key, &exit_flag);
    if (exit_flag != 0U)
    {
        s_custom_page_cb = 0;
        s_nav_mode = NAV_MENU;
    }
    MF_MarkDirty();
}

void MF_SetCursorStyle(MF_CursorStyle_t style)
{
    if ((style == MF_CURSOR_REVERSE) || (style == MF_CURSOR_BOX))
    {
        s_cursor_style = style;
        MF_MarkDirty();
    }
}

MF_CursorStyle_t MF_GetCursorStyle(void)
{
    return s_cursor_style;
}

void MF_Start(const MF_Menu_t *root_menu)
{
    if ((root_menu != 0) && ((root_menu->state == 0) || ((root_menu->item_count != 0U) && (root_menu->items == 0)))) root_menu = 0;
    s_cur_menu = root_menu;
    s_nav_depth = (root_menu != 0) ? 0 : -1;
    s_nav_mode = NAV_MENU;
    s_custom_page_cb = 0;
#if !MF_CUSTOM_ONLY
    s_editing_item = 0;
    s_edit_backup = 0;
#endif
    s_started = (root_menu != 0) ? 1U : 0U;
    MF_NormalizeMenu(s_cur_menu);
    MF_MarkDirty();
}

void MF_Process(KeyEvent_t key)
{
    if ((s_started == 0U) || (key == KEY_NONE))
    {
        return;
    }

    switch (s_nav_mode)
    {
    case NAV_MENU:
        MF_HandleMenuInput(key);
        break;

    case NAV_CUSTOM_PAGE:
        MF_HandleCustomInput(key);
        break;

#if !MF_CUSTOM_ONLY
    case NAV_VALUE_EDIT:
        MF_HandleValueInput(key);
        break;
#endif

    default:
        s_nav_mode = NAV_MENU;
        MF_MarkDirty();
        break;
    }
}

void MF_Render(void)
{
    if ((s_started == 0U) || (s_dirty == 0U))
    {
        return;
    }

    s_dirty = 0U;
    OLED_Clear();

    switch (s_nav_mode)
    {
    case NAV_MENU:
        MF_RenderMenuList();
        break;

    case NAV_CUSTOM_PAGE:
        MF_RenderCustomPage();
        break;

#if !MF_CUSTOM_ONLY
    case NAV_VALUE_EDIT:
        MF_RenderValueEdit();
        break;
#endif

    default:
        s_nav_mode = NAV_MENU;
        MF_RenderMenuList();
        break;
    }

    OLED_Update();
}

void MF_Loop(void)
{
    MF_Process(Key_Scan());
    MF_Render();
}

void MF_Invalidate(void)
{
    MF_MarkDirty();
}

uint8_t MF_IsStarted(void)
{
    return s_started;
}

const MF_Menu_t *MF_GetCurrentMenu(void)
{
    return s_cur_menu;
}

int8_t MF_GetNavDepth(void)
{
    return s_nav_depth;
}

void MF_Reset(void)
{
    memset(s_nav_stack, 0, sizeof(s_nav_stack));

    s_nav_depth = -1;
    s_cur_menu = 0;
    s_nav_mode = NAV_MENU;
    s_cursor_style = MF_CURSOR_REVERSE;
    s_started = 0U;
    s_dirty = 0U;
    s_custom_page_cb = 0;
#if !MF_CUSTOM_ONLY
    s_editing_item = 0;
    s_edit_backup = 0;
#endif
    memset(s_line_buf, 0, sizeof(s_line_buf));
}
