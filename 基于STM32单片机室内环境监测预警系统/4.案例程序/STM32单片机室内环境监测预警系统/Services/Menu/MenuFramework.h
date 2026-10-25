#ifndef MENU_FRAMEWORK_H
#define MENU_FRAMEWORK_H

#include "Core/project_config.h"
#include <stdint.h>
#include "BSP/oled.h"
#include "BSP/key.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MF_NAV_STACK_DEPTH
#define MF_NAV_STACK_DEPTH 4
#endif
#if (MF_NAV_STACK_DEPTH < 1) || (MF_NAV_STACK_DEPTH > 127)
#error MF_NAV_STACK_DEPTH must be between 1 and 127
#endif
#define MF_DISPLAY_LINES 3
#define MF_LINE_HEIGHT 16
#define MF_TITLE_HEIGHT 16
#define MF_SCREEN_WIDTH 128
#define MF_SCREEN_HEIGHT 64
#define MF_FONT OLED_8X16
#define MF_FONT_WIDTH 8
#define MF_CURSOR_PADDING 1
#define MF_LINE_BUF_SIZE 48
#define MF_MAX_LINE_CHARS (MF_SCREEN_WIDTH / MF_FONT_WIDTH)

typedef enum { MF_CURSOR_REVERSE = 0, MF_CURSOR_BOX } MF_CursorStyle_t;
typedef enum
{
    MF_ITEM_SUBMENU = 0, MF_ITEM_ACTION, MF_ITEM_TOGGLE,
    MF_ITEM_VALUE, MF_ITEM_CUSTOM_PAGE
} MF_ItemType_t;

typedef struct MF_Menu_s MF_Menu_t;
typedef void (*MF_ActionCb)(void);
/* KEY_NONE = draw; other keys = input. Set *exit_flag to leave the custom page.
 * The framework clears/updates OLED, so custom pages must not call OLED_Update.
 * External changes request redraw with MF_Invalidate(). */
typedef void (*MF_CustomPageCb)(KeyEvent_t key, uint8_t *exit_flag);
typedef void (*MF_ValueChangeCb)(int32_t new_value);

typedef struct
{
    uint8_t select_index;
    uint8_t scroll_offset;
} MF_MenuState_t;

typedef struct
{
    const char *text;
    uint8_t type;
    union
    {
        struct { const MF_Menu_t *child_menu; } submenu;
        struct { MF_ActionCb callback; } action;
        struct { uint8_t *bool_ptr; MF_ActionCb on_change; } toggle;
        struct
        {
            int32_t *value_ptr;
            int32_t min_val, max_val, step;
            const char *unit;
            MF_ValueChangeCb on_change;
        } value;
        struct { MF_CustomPageCb render; } custom;
    };
} MF_Item_t;

/* Descriptor/items/strings live in Flash; only state and business values live in RAM. */
struct MF_Menu_s
{
    const char *title;
    const MF_Item_t *items;
    MF_MenuState_t *state;
    uint8_t item_count;
};

#define MF_SUBMENU(label, child) \
    { .text = (label), .type = MF_ITEM_SUBMENU, .submenu = { (child) } }
#define MF_ACTION(label, cb) \
    { .text = (label), .type = MF_ITEM_ACTION, .action = { (cb) } }
#define MF_TOGGLE(label, ptr, cb) \
    { .text = (label), .type = MF_ITEM_TOGGLE, .toggle = { (ptr), (cb) } }
#define MF_VALUE(label, ptr, minimum, maximum, increment, suffix, cb) \
    { .text = (label), .type = MF_ITEM_VALUE, .value = { (ptr), (minimum), (maximum), (increment), (suffix), (cb) } }
#define MF_CUSTOM_PAGE(label, cb) \
    { .text = (label), .type = MF_ITEM_CUSTOM_PAGE, .custom = { (cb) } }
#define MF_DEFINE_MENU(name, caption, entries) \
    typedef char name##_item_count_check[(sizeof(entries) / sizeof((entries)[0]) <= 255U) ? 1 : -1]; \
    static MF_MenuState_t name##_state; \
    static const MF_Menu_t name = { (caption), (entries), &name##_state, (uint8_t)(sizeof(entries) / sizeof((entries)[0])) }

/* Example: static const MF_Item_t items[] = { MF_CUSTOM_PAGE("Status", Status) };
 *          MF_DEFINE_MENU(root, "Main", items); MF_Start(&root);
 * Tables/states must have static lifetime. 'CreateMenu/Add*' are replaced by these definitions. */
void MF_Start(const MF_Menu_t *root_menu);
void MF_Process(KeyEvent_t key);
void MF_Render(void);
void MF_Loop(void);
void MF_Invalidate(void);
void MF_SetCursorStyle(MF_CursorStyle_t style);
MF_CursorStyle_t MF_GetCursorStyle(void);
uint8_t MF_IsStarted(void);
const MF_Menu_t *MF_GetCurrentMenu(void);
int8_t MF_GetNavDepth(void);
/* Stops navigation/editing and resets framework context, not tables or business values.
 * Each page keeps its selection/scroll state; callers may explicitly zero their page state. */
void MF_Reset(void);

#ifdef __cplusplus
}
#endif
#endif
