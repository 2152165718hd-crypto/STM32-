#ifndef __MENU_FRAMEWORK_H
#define __MENU_FRAMEWORK_H

/*
 * 文件作用:
 *   裸机 OLED 菜单框架模板。
 *
 * 模块职责:
 *   - 使用静态菜单池管理菜单页和菜单项，不使用动态内存。
 *   - 处理按键事件、菜单层级、返回逻辑、数值编辑和自定义页面。
 *   - 通过 dirty 标志减少无意义刷新，降低 OLED/I2C 刷新开销。
 *
 * 最小使用示例:
 *   static uint8_t led_on;
 *   static int32_t speed = 50;
 *
 *   void User_MenuInit(void)
 *   {
 *       MF_Menu_t *root = MF_CreateMenu("Main");
 *       MF_AddToggle(root, "LED", &led_on, 0);
 *       MF_AddValue(root, "Speed", &speed, 0, 100, 5, "%", 0);
 *       MF_Start(root);
 *   }
 *
 *   while (1)
 *   {
 *       MF_Process(Key_Scan());
 *       MF_Render();
 *   }
 *
 * 自定义页面规则:
 *   - 自定义页面回调负责绘制页面内容，但不需要调用 OLED_Clear/OLED_Update。
 *   - 进入页面或有按键时框架会自动请求刷新。
 *   - 如果页面内容由外部数据驱动，请在数据变化后调用 MF_Invalidate()。
 */

#include <stdint.h>
#include <string.h>

#include "Hardware/OLED/OLED.h"
#include "Hardware/KEY/KEY.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ==================== 可配置参数 ==================== */

#ifndef MF_MAX_MENUS
#define MF_MAX_MENUS          8
#endif

#ifndef MF_MAX_ITEMS_PER_MENU
#define MF_MAX_ITEMS_PER_MENU 4
#endif

#ifndef MF_NAV_STACK_DEPTH
#define MF_NAV_STACK_DEPTH    3
#endif

#define MF_DISPLAY_LINES      3
#define MF_LINE_HEIGHT        16
#define MF_TITLE_HEIGHT       16
#define MF_SCREEN_WIDTH       128
#define MF_SCREEN_HEIGHT      64
#define MF_FONT               OLED_8X16
#define MF_FONT_WIDTH         8
#define MF_CURSOR_PADDING     1
#define MF_LINE_BUF_SIZE      48

/* OLED 8x16 字体下一行最多约 16 个 ASCII 字符。 */
#define MF_MAX_LINE_CHARS     (MF_SCREEN_WIDTH / MF_FONT_WIDTH)

typedef enum
{
    MF_CURSOR_REVERSE = 0,
    MF_CURSOR_BOX
} MF_CursorStyle_t;

typedef enum
{
    MF_ITEM_SUBMENU = 0,
    MF_ITEM_ACTION,
    MF_ITEM_TOGGLE,
    MF_ITEM_VALUE,
    MF_ITEM_CUSTOM_PAGE
} MF_ItemType_t;

typedef struct MF_Menu_s MF_Menu_t;

typedef void (*MF_ActionCb)(void);
typedef void (*MF_CustomPageCb)(KeyEvent_t key, uint8_t *exit_flag);
typedef void (*MF_ValueChangeCb)(int32_t new_value);

typedef struct
{
    const char *text;
    MF_ItemType_t type;

    union
    {
        struct
        {
            MF_Menu_t *child_menu;
        } submenu;

        struct
        {
            MF_ActionCb callback;
        } action;

        struct
        {
            uint8_t *bool_ptr;
            MF_ActionCb on_change;
        } toggle;

        struct
        {
            int32_t *value_ptr;
            int32_t min_val;
            int32_t max_val;
            int32_t step;
            const char *unit;
            MF_ValueChangeCb on_change;
        } value;

        struct
        {
            MF_CustomPageCb render;
        } custom;
    };
} MF_Item_t;

struct MF_Menu_s
{
    const char *title;
    MF_Item_t items[MF_MAX_ITEMS_PER_MENU];
    uint8_t item_count;
    int8_t select_index;
    int8_t scroll_offset;
};

MF_Menu_t *MF_CreateMenu(const char *title);
void MF_AddSubmenu(MF_Menu_t *parent, const char *text, MF_Menu_t *child);
void MF_AddAction(MF_Menu_t *parent, const char *text, MF_ActionCb cb);
void MF_AddToggle(MF_Menu_t *parent, const char *text, uint8_t *bool_ptr, MF_ActionCb on_change);
void MF_AddValue(MF_Menu_t *parent,
                 const char *text,
                 int32_t *value_ptr,
                 int32_t min_v,
                 int32_t max_v,
                 int32_t step,
                 const char *unit,
                 MF_ValueChangeCb on_change);
void MF_AddCustomPage(MF_Menu_t *parent, const char *text, MF_CustomPageCb render_cb);

void MF_SetCursorStyle(MF_CursorStyle_t style);
MF_CursorStyle_t MF_GetCursorStyle(void);

void MF_Start(MF_Menu_t *root_menu);
void MF_Loop(void);
void MF_Process(KeyEvent_t key);
void MF_Render(void);

/*
 * 请求下一次 MF_Render() 执行实际 OLED 刷新。
 * 外部传感器数据、云端状态或业务变量变化时，如果当前页面需要显示新值，
 * 应调用本函数。
 */
void MF_Invalidate(void);

/*
 * 最高优先级覆盖层：打断当前菜单/自定义页/数值编辑，独占按键与绘制。
 * 退出后恢复进入前的导航模式。自定义页回调规则与 MF_AddCustomPage 相同。
 */
void MF_ShowOverlay(MF_CustomPageCb render_cb);
void MF_HideOverlay(void);
uint8_t MF_IsOverlay(void);

uint8_t MF_IsStarted(void);
MF_Menu_t *MF_GetCurrentMenu(void);
int8_t MF_GetNavDepth(void);
void MF_Reset(void);

#ifdef __cplusplus
}
#endif

#endif /* __MENU_FRAMEWORK_H */
