/*
 * 文件作用:
 *   OLED 菜单框架实现。适用于无 RTOS 的 MCU 主循环项目。
 *
 * 运行模型:
 *   Key_Scan() 产生离散按键事件，MF_Process() 修改菜单状态，
 *   MF_Render() 在 dirty 标志置位时刷新 OLED。
 */

#include "APPLICATION/Menu/MenuFramework.h"

#include <stdarg.h>
#include <stdio.h>

typedef enum
{
    NAV_MENU = 0,
    NAV_CUSTOM_PAGE,
    NAV_VALUE_EDIT,
    NAV_OVERLAY
} NavMode_t;

typedef struct
{
    MF_Menu_t *menu;
} NavFrame_t;

static const char MF_EMPTY_TEXT[] = "";

static MF_Menu_t s_menu_pool[MF_MAX_MENUS];
static uint8_t s_menu_pool_count = 0U;

static NavFrame_t s_nav_stack[MF_NAV_STACK_DEPTH];
static int8_t s_nav_depth = -1;

static MF_Menu_t *s_cur_menu = 0;
static NavMode_t s_nav_mode = NAV_MENU;
static MF_CursorStyle_t s_cursor_style = MF_CURSOR_REVERSE;
static uint8_t s_started = 0U;
static uint8_t s_dirty = 0U;

static MF_CustomPageCb s_custom_page_cb = 0;
static MF_CustomPageCb s_overlay_cb = 0;
static NavMode_t s_saved_nav_mode = NAV_MENU;
static MF_Item_t *s_editing_item = 0;
static int32_t s_edit_backup = 0;

static char s_line_buf[MF_LINE_BUF_SIZE];

static void MF_MarkDirty(void);
static const char *MF_SafeText(const char *text);
static uint8_t MF_AddItem(MF_Menu_t *parent, const char *text, MF_Item_t **out_item);
static void MF_NormalizeMenu(MF_Menu_t *menu);
static MF_Item_t *MF_GetSelectedItem(void);
static uint8_t MF_CopyLimited(char *dst, uint16_t dst_size, const char *src, uint8_t max_chars);
static uint8_t MF_AppendLimited(char *dst, uint16_t dst_size, uint16_t *pos, const char *src);
static uint8_t MF_FormatLine(const char *format, ...);
static int16_t MF_StrPixelWidth(const char *s);
static void MF_UpdateScroll(MF_Menu_t *menu);
static void MF_PushMenu(MF_Menu_t *menu);
static void MF_PopMenu(void);
static void MF_DrawCursor(int16_t y, uint8_t width, uint8_t height);
static void MF_DrawTitle(const char *title);
static void MF_DrawProgressBar(int16_t x, int16_t y, uint8_t w, uint8_t h, uint8_t ratio_percent);
static void MF_RenderMenuList(void);
static void MF_RenderValueEdit(void);
static void MF_RenderCustomPage(void);
static void MF_HandleMenuInput(KeyEvent_t key);
static void MF_HandleValueInput(KeyEvent_t key);
static void MF_HandleCustomInput(KeyEvent_t key);
static void MF_HandleOverlayInput(KeyEvent_t key);
static void MF_RenderOverlay(void);

static void MF_MarkDirty(void)
{
    s_dirty = 1U;
}

static const char *MF_SafeText(const char *text)
{
    return (text != 0) ? text : MF_EMPTY_TEXT;
}

static uint8_t MF_AddItem(MF_Menu_t *parent, const char *text, MF_Item_t **out_item)
{
    MF_Item_t *item = 0;

    if ((parent == 0) || (out_item == 0) || (parent->item_count >= MF_MAX_ITEMS_PER_MENU))
    {
        return 0U;
    }

    item = &parent->items[parent->item_count];
    memset(item, 0, sizeof(*item));
    item->text = MF_SafeText(text);
    parent->item_count++;
    *out_item = item;
    MF_NormalizeMenu(parent);
    MF_MarkDirty();
    return 1U;
}

static void MF_NormalizeMenu(MF_Menu_t *menu)
{
    if (menu == 0)
    {
        return;
    }

    if (menu->item_count == 0U)
    {
        menu->select_index = 0;
        menu->scroll_offset = 0;
        return;
    }

    if (menu->select_index < 0)
    {
        menu->select_index = 0;
    }

    if (menu->select_index >= (int8_t)menu->item_count)
    {
        menu->select_index = (int8_t)(menu->item_count - 1U);
    }

    MF_UpdateScroll(menu);
}

static MF_Item_t *MF_GetSelectedItem(void)
{
    if ((s_cur_menu == 0) || (s_cur_menu->item_count == 0U))
    {
        return 0;
    }

    MF_NormalizeMenu(s_cur_menu);
    return &s_cur_menu->items[s_cur_menu->select_index];
}

static uint8_t MF_CopyLimited(char *dst, uint16_t dst_size, const char *src, uint8_t max_chars)
{
    uint8_t copied = 0U;

    if ((dst == 0) || (dst_size == 0U))
    {
        return 0U;
    }

    src = MF_SafeText(src);
    while ((src[copied] != '\0') &&
           (copied < max_chars) &&
           ((uint16_t)copied < (uint16_t)(dst_size - 1U)))
    {
        dst[copied] = src[copied];
        copied++;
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

static uint8_t MF_FormatLine(const char *format, ...)
{
    va_list args;
    int write_len = 0;

    if (format == 0)
    {
        s_line_buf[0] = '\0';
        return 0U;
    }

    va_start(args, format);
    write_len = vsnprintf(s_line_buf, sizeof(s_line_buf), format, args);
    va_end(args);

    s_line_buf[sizeof(s_line_buf) - 1U] = '\0';
    return ((write_len >= 0) && ((uint32_t)write_len < sizeof(s_line_buf))) ? 1U : 0U;
}

static int16_t MF_StrPixelWidth(const char *s)
{
    int16_t len = 0;

    s = MF_SafeText(s);
    while ((s[len] != '\0') && (len < 120))
    {
        len++;
    }

    return (int16_t)(len * MF_FONT_WIDTH);
}

static void MF_UpdateScroll(MF_Menu_t *menu)
{
    int8_t max_offset = 0;

    if (menu == 0)
    {
        return;
    }

    if (menu->item_count <= MF_DISPLAY_LINES)
    {
        menu->scroll_offset = 0;
        return;
    }

    if (menu->select_index >= (menu->scroll_offset + MF_DISPLAY_LINES))
    {
        menu->scroll_offset = (int8_t)(menu->select_index - MF_DISPLAY_LINES + 1);
    }

    if (menu->select_index < menu->scroll_offset)
    {
        menu->scroll_offset = menu->select_index;
    }

    max_offset = (int8_t)(menu->item_count - MF_DISPLAY_LINES);
    if (menu->scroll_offset < 0)
    {
        menu->scroll_offset = 0;
    }
    if (menu->scroll_offset > max_offset)
    {
        menu->scroll_offset = max_offset;
    }
}

static void MF_PushMenu(MF_Menu_t *menu)
{
    if ((menu == 0) || (s_cur_menu == 0) || (s_nav_depth < 0) ||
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

static void MF_RenderMenuList(void)
{
    MF_Menu_t *menu = s_cur_menu;
    int8_t rel = 0;
    uint8_t i = 0U;

    if (menu == 0)
    {
        MF_DrawTitle("No Menu");
        return;
    }

    MF_NormalizeMenu(menu);
    MF_DrawTitle(menu->title);

    for (i = 0U; i < MF_DISPLAY_LINES; i++)
    {
        int8_t idx = (int8_t)(menu->scroll_offset + (int8_t)i);
        int16_t y = (int16_t)(MF_TITLE_HEIGHT + i * MF_LINE_HEIGHT);
        MF_Item_t *item = 0;

        if ((idx < 0) || (idx >= (int8_t)menu->item_count))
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
            (void)MF_FormatLine("%ld%s", (long)val, unit);
            value_w = MF_StrPixelWidth(s_line_buf);
            if (value_w > (MF_SCREEN_WIDTH - 4))
            {
                value_w = MF_SCREEN_WIDTH - 4;
            }
            OLED_ShowString((int16_t)(MF_SCREEN_WIDTH - value_w - 4), y, s_line_buf, MF_FONT);
            break;
        }

        default:
            break;
        }
    }

    if (menu->item_count > MF_DISPLAY_LINES)
    {
        if (menu->scroll_offset > 0)
        {
            OLED_ShowChar(120, MF_TITLE_HEIGHT, '^', MF_FONT);
        }
        if (menu->scroll_offset < (int8_t)(menu->item_count - MF_DISPLAY_LINES))
        {
            OLED_ShowChar(120, (int16_t)(MF_SCREEN_HEIGHT - MF_LINE_HEIGHT), 'v', MF_FONT);
        }
    }

    if (menu->item_count > 0U)
    {
        rel = (int8_t)(menu->select_index - menu->scroll_offset);
        if ((rel >= 0) && (rel < MF_DISPLAY_LINES))
        {
            MF_DrawCursor((int16_t)(MF_TITLE_HEIGHT + rel * MF_LINE_HEIGHT), MF_SCREEN_WIDTH, MF_LINE_HEIGHT);
        }
    }
}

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

    (void)MF_FormatLine("< %ld%s >", (long)val, unit);
    value_w = MF_StrPixelWidth(s_line_buf);
    value_x = (int16_t)((MF_SCREEN_WIDTH - value_w) / 2);
    if (value_x < 0)
    {
        value_x = 0;
    }
    OLED_ShowString(value_x, (int16_t)(MF_TITLE_HEIGHT + 20), s_line_buf, MF_FONT);

    if (s_editing_item->value.max_val > s_editing_item->value.min_val)
    {
        int64_t wide_range = (int64_t)s_editing_item->value.max_val - (int64_t)s_editing_item->value.min_val;
        int64_t offset = (int64_t)val - (int64_t)s_editing_item->value.min_val;
        if (offset < 0)
        {
            offset = 0;
        }
        if (offset > wide_range)
        {
            offset = wide_range;
        }
        ratio = (uint8_t)((offset * 100LL) / wide_range);
    }
    MF_DrawProgressBar(4, (int16_t)(MF_TITLE_HEIGHT + 38), (uint8_t)(MF_SCREEN_WIDTH - 8U), 6U, ratio);
    OLED_ShowString(4, (int16_t)(MF_SCREEN_HEIGHT - 10), "OK Save B Cancel", OLED_6X8);
}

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
    MF_Menu_t *menu = s_cur_menu;
    MF_Item_t *item = 0;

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
        menu->select_index++;
        if (menu->select_index >= (int8_t)menu->item_count)
        {
            menu->select_index = 0;
        }
        MF_UpdateScroll(menu);
        MF_MarkDirty();
    }
    else if (key == KEY_UP)
    {
        if (menu->select_index <= 0)
        {
            menu->select_index = (int8_t)(menu->item_count - 1U);
        }
        else
        {
            menu->select_index--;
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
                s_editing_item = item;
                s_edit_backup = *(item->value.value_ptr);
                s_nav_mode = NAV_VALUE_EDIT;
                MF_MarkDirty();
            }
            break;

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

    if (key == KEY_UP)
    {
        int64_t wide_next = (int64_t)next_value + (int64_t)s_editing_item->value.step;

        if (wide_next > (int64_t)s_editing_item->value.max_val)
        {
            next_value = s_editing_item->value.max_val;
        }
        else
        {
            next_value = (int32_t)wide_next;
        }
    }
    else if (key == KEY_DOWN)
    {
        int64_t wide_next = (int64_t)next_value - (int64_t)s_editing_item->value.step;

        if (wide_next < (int64_t)s_editing_item->value.min_val)
        {
            next_value = s_editing_item->value.min_val;
        }
        else
        {
            next_value = (int32_t)wide_next;
        }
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

static void MF_HandleOverlayInput(KeyEvent_t key)
{
    uint8_t exit_flag = 0U;

    if (s_overlay_cb == 0)
    {
        MF_HideOverlay();
        return;
    }

    s_overlay_cb(key, &exit_flag);
    if (exit_flag != 0U)
    {
        MF_HideOverlay();
        return;
    }
    MF_MarkDirty();
}

static void MF_RenderOverlay(void)
{
    uint8_t exit_flag = 0U;

    if (s_overlay_cb == 0)
    {
        MF_HideOverlay();
        return;
    }

    s_overlay_cb(KEY_NONE, &exit_flag);
    if (exit_flag != 0U)
    {
        MF_HideOverlay();
    }
}

MF_Menu_t *MF_CreateMenu(const char *title)
{
    MF_Menu_t *menu = 0;

    if (s_menu_pool_count >= MF_MAX_MENUS)
    {
        return 0;
    }

    menu = &s_menu_pool[s_menu_pool_count];
    s_menu_pool_count++;
    memset(menu, 0, sizeof(*menu));
    menu->title = MF_SafeText(title);
    return menu;
}

void MF_AddSubmenu(MF_Menu_t *parent, const char *text, MF_Menu_t *child)
{
    MF_Item_t *item = 0;

    if ((child == 0) || (MF_AddItem(parent, text, &item) == 0U))
    {
        return;
    }

    item->type = MF_ITEM_SUBMENU;
    item->submenu.child_menu = child;
}

void MF_AddAction(MF_Menu_t *parent, const char *text, MF_ActionCb cb)
{
    MF_Item_t *item = 0;

    if ((cb == 0) || (MF_AddItem(parent, text, &item) == 0U))
    {
        return;
    }

    item->type = MF_ITEM_ACTION;
    item->action.callback = cb;
}

void MF_AddToggle(MF_Menu_t *parent, const char *text, uint8_t *bool_ptr, MF_ActionCb on_change)
{
    MF_Item_t *item = 0;

    if ((bool_ptr == 0) || (MF_AddItem(parent, text, &item) == 0U))
    {
        return;
    }

    item->type = MF_ITEM_TOGGLE;
    item->toggle.bool_ptr = bool_ptr;
    item->toggle.on_change = on_change;
}

void MF_AddValue(MF_Menu_t *parent,
                 const char *text,
                 int32_t *value_ptr,
                 int32_t min_v,
                 int32_t max_v,
                 int32_t step,
                 const char *unit,
                 MF_ValueChangeCb on_change)
{
    MF_Item_t *item = 0;

    if ((value_ptr == 0) || (min_v > max_v) || (step <= 0) || (MF_AddItem(parent, text, &item) == 0U))
    {
        return;
    }

    if (*value_ptr < min_v)
    {
        *value_ptr = min_v;
    }
    else if (*value_ptr > max_v)
    {
        *value_ptr = max_v;
    }

    item->type = MF_ITEM_VALUE;
    item->value.value_ptr = value_ptr;
    item->value.min_val = min_v;
    item->value.max_val = max_v;
    item->value.step = step;
    item->value.unit = MF_SafeText(unit);
    item->value.on_change = on_change;
}

void MF_AddCustomPage(MF_Menu_t *parent, const char *text, MF_CustomPageCb render_cb)
{
    MF_Item_t *item = 0;

    if ((render_cb == 0) || (MF_AddItem(parent, text, &item) == 0U))
    {
        return;
    }

    item->type = MF_ITEM_CUSTOM_PAGE;
    item->custom.render = render_cb;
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

void MF_Start(MF_Menu_t *root_menu)
{
    s_cur_menu = root_menu;
    s_nav_depth = (root_menu != 0) ? 0 : -1;
    s_nav_mode = NAV_MENU;
    s_custom_page_cb = 0;
    s_overlay_cb = 0;
    s_saved_nav_mode = NAV_MENU;
    s_editing_item = 0;
    s_edit_backup = 0;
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

    case NAV_VALUE_EDIT:
        MF_HandleValueInput(key);
        break;

    case NAV_OVERLAY:
        MF_HandleOverlayInput(key);
        break;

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

    case NAV_VALUE_EDIT:
        MF_RenderValueEdit();
        break;

    case NAV_OVERLAY:
        MF_RenderOverlay();
        if (s_nav_mode != NAV_OVERLAY)
        {
            OLED_Clear();
            if (s_nav_mode == NAV_CUSTOM_PAGE)
            {
                MF_RenderCustomPage();
            }
            else if (s_nav_mode == NAV_VALUE_EDIT)
            {
                MF_RenderValueEdit();
            }
            else
            {
                s_nav_mode = NAV_MENU;
                MF_RenderMenuList();
            }
        }
        break;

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

void MF_ShowOverlay(MF_CustomPageCb render_cb)
{
    if ((s_started == 0U) || (render_cb == 0))
    {
        return;
    }

    if (s_nav_mode != NAV_OVERLAY)
    {
        s_saved_nav_mode = s_nav_mode;
    }
    s_overlay_cb = render_cb;
    s_nav_mode = NAV_OVERLAY;
    MF_MarkDirty();
}

void MF_HideOverlay(void)
{
    if (s_nav_mode != NAV_OVERLAY)
    {
        s_overlay_cb = 0;
        return;
    }

    s_overlay_cb = 0;
    s_nav_mode = s_saved_nav_mode;
    if (s_nav_mode == NAV_OVERLAY)
    {
        s_nav_mode = NAV_MENU;
    }
    MF_MarkDirty();
}

uint8_t MF_IsOverlay(void)
{
    return ((s_started != 0U) && (s_nav_mode == NAV_OVERLAY)) ? 1U : 0U;
}

uint8_t MF_IsStarted(void)
{
    return s_started;
}

MF_Menu_t *MF_GetCurrentMenu(void)
{
    return s_cur_menu;
}

int8_t MF_GetNavDepth(void)
{
    return s_nav_depth;
}

void MF_Reset(void)
{
    s_menu_pool_count = 0U;
    memset(s_menu_pool, 0, sizeof(s_menu_pool));
    memset(s_nav_stack, 0, sizeof(s_nav_stack));

    s_nav_depth = -1;
    s_cur_menu = 0;
    s_nav_mode = NAV_MENU;
    s_cursor_style = MF_CURSOR_REVERSE;
    s_started = 0U;
    s_dirty = 0U;
    s_custom_page_cb = 0;
    s_overlay_cb = 0;
    s_saved_nav_mode = NAV_MENU;
    s_editing_item = 0;
    s_edit_backup = 0;
    memset(s_line_buf, 0, sizeof(s_line_buf));
}
