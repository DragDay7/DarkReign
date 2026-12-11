#pragma once

#include "menus/mm_instant_layers.h"

namespace dk {
struct DK_KEY_EVENT;
struct DK_MOUSE_EVENT;
namespace mm_instant_ui { struct Rect; }
}

namespace dk::mm_instant {

struct Bitmap;


// Live source-side tables in the pinned slot order, not pointers into the
// executable. The owner must supply them before the stock desktop can run.
struct DesktopConstructionServices {
    const std::uintptr_t* desktop_base_table;     // 005B3850, constructor phase
    const std::uintptr_t* interface_table;        // 005B3A78, IDesktop
    const std::uintptr_t* tactics_table;          // 005B37B8, TIDesktop
    const std::uintptr_t* list_base_table;        // 005B26A8
    const std::uintptr_t* list_table;             // 005B28C0
    const std::uintptr_t* bitmap_base_table;      // 005B2780
    const std::uintptr_t* bitmap_table;           // 005B2788
    const char* (* lookup_text)(const char* key, int log_missing, const char* fallback);
};

// Constructor used by Mm::init. Storage is an aligned allocation of
// desktop_size bytes; bytes the original did not write are left alone.
// Standalone backing must contain the pinned IOEdit strings at 006127D0–006128C9.
Desktop* ConstructDesktop(void* storage, const char* name, const char* background,
                          const char* asset_directory, const DesktopConstructionServices& services);
Desktop* ConstructTacticsDesktop(Desktop*, const char* name, MenuPoll, const Bitmap*,
                                 const char* asset_directory, const DesktopConstructionServices&);
Desktop* ConstructInterfaceDesktop(Desktop*, const char* name, MenuPoll, const DesktopConstructionServices&);
Layer* DesktopFindObjectRecursive(Desktop*, void*, const NativePoint*, Layer*);
Layer* DesktopFindObject(Desktop*, void*, const NativePoint*);
void DesktopTabStop(Desktop*, void*);
int DesktopIsChild(Desktop*, void*, Layer*, Layer* parent);
void DesktopEraseAll(Desktop*, void*);

struct DesktopBitmapServices {
    void (* make_filename)(char*, const char*, const char*, const char*, const char*, const char*);
    unsigned (* read_bitmap)(const char*, std::uint8_t**, std::uint8_t**, int*, int*, int*);
    void (* release_pixels)(void**);
    void (* log)(std::uint32_t mask, const char* format, ...);
};

// TIDesktop::init (005ABDD0), including TI_BmpLoadPal (005A87B0) when
// layer is null and the IDesktop widget walk. UI vtables must be installed.
// The loader uses the stock game root and TiUtils strings at 00612D3C–00612D91.
void DesktopInitialize(Desktop* desktop, Layer* layer, const DesktopBitmapServices& services);
int LoadBitmapPaletteWith(std::uint8_t**, const char* filename, const char* directory,
                          const DesktopBitmapServices&);
int DesktopFreeTreeNode(Desktop*, void*, Layer*);

// Stock thiscall slots, adapted as fastcall with an unused EDX argument.
// The caller still owns the live tables, including each layer's event/update
// slots and any unrecovered TIDesktop hooks.
int DesktopRunInterface(Desktop*, void*);                       // 005B0B30, slot 38
int DesktopRunProcess(Desktop*, void*, Layer*, int modal);      // 005B05A0, slot 3C
void DesktopRunPreInterface(Desktop*, void*);                  // 005B04B0, slot 34
void DesktopInitChildren(Desktop*, void*, Layer*);             // 005AFF80, slot 20
void DesktopInitInterface(Desktop*, void*, Layer*);            // 005AFFC0, slot 1C
void DesktopOpenLayer(Desktop*, void*, Layer*);                // 005B04D0, slot 48
void DesktopDrawInterface(Desktop*, void*, Layer*, const mm_instant_ui::Rect*); // 005B0210, slot 18
void DesktopUpdateInterface(Desktop*, void*);                  // 005B0260, slot 30
void DesktopRefreshInterface(Desktop*, void*, const mm_instant_ui::Rect*); // 005B0E80, slot 78
void DesktopDragOnInterface(Desktop*, void*);                  // 005B00B0, slot 08
void DesktopDragOffInterface(Desktop*, void*);                 // 005B0100, slot 0C
void DesktopNewObject(Desktop*, void*, Layer*);                // 005B0280, slot 14
void DesktopSetKeyFocus(Desktop*, void*, Layer*, int enable);  // 005B02F0, slot 64
Layer* DesktopKeyFocus(Desktop*, void*);                       // 005AC7D0, slot 68
Layer* DesktopFindLayer(Desktop*, void*, const char* name);    // 005B0B70, slot 5C
void DesktopSetVisibleSlot(Desktop*, void*, Layer*);           // 005B0BD0, slot 6C
void DesktopSetInvisibleSlot(Desktop*, void*, Layer*);         // 005B0C40, slot 70
void DesktopClearFocus(Desktop*, void*, Layer*);               // 005B0C60, slot 74
void DesktopRemoveRoutes(Desktop*, void*, Layer*);             // 005B0D40, slot 7C
void DesktopRemoveLayer(Desktop*, void*, Layer*);              // 005B0E00, slot 80
void DesktopShutdownInterface(Desktop*, void*);               // 005B0030, slot 24
void DesktopAddLayer(Desktop*, void*, Layer* layer, Layer* parent); // 004E6260

struct DesktopCloseServices {
    const std::uintptr_t* rect_table; // 005B2780 (the temporary IRect)
    void (* assertion)(int line, const char* file, const char* expression); // 00428740
};
void DesktopCloseLayer(Desktop*, Layer*, int modal, const DesktopCloseServices&); // 005B0A90, slot 44

struct DesktopSettingsServices {
    void (* load)(void*, void*); // 005A49B0
    void (* save)(void*, void*); // 005A4E40
    void (* push)(void*, void*, const char*); // 005A4EA0
    void (* pop)(void*, void*); // 005A5060
    void (* read_int)(void*, void*, const char*, int*); // 005A50C0
    void (* write_int)(void*, void*, const char*, int*); // 005A5300
};
void DesktopLoadSettings(Desktop*, const DesktopSettingsServices&); // 005AFEE0, slot 28
void DesktopSaveSettings(Desktop*, const DesktopSettingsServices&); // 005AFF30, slot 2C

struct DesktopDestructionServices {
    const std::uintptr_t* desktop_base_table; // 005B3850
    void (* destroy_background)(void*, void*); // 004DCE00
    void (* destroy_bitmap_list)(void*, void*); // 005A6C50
};
Desktop* DesktopDeleteInterface(Desktop*, unsigned flags, const DesktopDestructionServices&); // 005B0EC0, slot 0
Desktop* DesktopDeleteTactics(Desktop*, unsigned flags, const DesktopDestructionServices&); // 005AC5A0, slot 0

struct DesktopKey {
    int character;
    std::uint32_t scan;
    int modifiers;
};
static_assert(sizeof(DesktopKey) == 0x0C);
using DesktopKeyHandler = void (*)(DesktopKey*);
using DesktopKeyFallback = void (*)(DesktopKey*, Mouse*);
using DesktopMousePoll = void (*)(Mouse*);

struct DesktopMouseState {
    const std::uintptr_t* table;
    int x, y, motion;
    unsigned buttons;
    int modifiers;
    std::uint32_t time;
    const std::uintptr_t* press_point_table;
    int press_x, press_y;
};

struct DesktopNode {
    const std::uintptr_t* table;
    DesktopNode* next;
    DesktopNode* previous;
};

struct DesktopList {
    DesktopNode* head;
    DesktopNode* tail;
    unsigned count;
};

struct DesktopBitmapList {
    void* first;
    void* last;
    std::uint32_t count;
    const char* directory;
};

struct Desktop {
    const std::uintptr_t* table;
    Layer* first;
    unsigned object_count;
    int repeat_delay, repeat_period;
    Layer* pointer_path[10];
    unsigned pointer_depth;
    Layer* keyboard_path[10];
    unsigned keyboard_depth;
    DesktopList first_list;
    const char* name;
    void* config;
    Layer** pointer_route;
    Layer* pointer_receiver;
    Layer* pointer_leaf;
    Layer* target;
    Layer** keyboard_route;
    Layer* keyboard_leaf;
    Layer* keyboard_receiver;
    DesktopList second_list;
    DesktopKey key;
    DesktopMouseState mouse, previous_mouse, drag_mouse;
    int mouse_event, key_event, result, modal_result;
    std::uint32_t repeat_deadline, flags;
    MenuPoll poll;
    DesktopKeyFallback fallback;
    DesktopBitmapList bitmaps;
    Bitmap background;
    std::uint8_t* palette;
    const char* directory;
    void* tooltip_style;
    Layer* tooltip;
    DesktopKeyHandler key_handler;
};

inline constexpr std::size_t desktop_size = sizeof(Desktop);

#ifdef DARKREIGN_PORTMASTER
void DesktopPadRestoreSlider(struct Slider& slider, int snapshot);
void DesktopPadRestoreDropDown(struct DropDown& dropdown, int snapshot);
#endif

void DesktopSetTacticsKeyHandler(Desktop*, void*, DesktopKeyHandler); // 005AC940, slot 90
DesktopKeyHandler DesktopGetTacticsKeyHandler(Desktop*, void*);        // 005AC960, slot 94

// Supply source-side implementations; the VAs identify operations only.
// Frame consumers of configured palette colour also need 00612D38 backed.
// The monochrome diagnostic at 005D183C uses 00613000–00613020 when enabled.
struct DesktopFrameServices {
    std::uint32_t (* timer_ms)();
    void (* mouse_double_click)(int); // 00485F50
    void (* mouse_show)();            // 00486D70
    void (* mouse_hide)();            // 00486D90
    void (* mouse_drag_on)();         // 00486BF0
    void (* mouse_drag_off)();        // 00486CD0
    void (* pump_messages)();         // 0040F720
    int (* peek_key)(DK_KEY_EVENT*);  // 004256B0
    int (* get_key)(DK_KEY_EVENT*);   // 00425650
    int (* peek_mouse)(DK_MOUSE_EVENT*); // 00486A80
    int (* get_mouse)(DK_MOUSE_EVENT*);  // 00486A10
    void (* mouse_current)(int*, int*, unsigned*); // 004860D0
    int (* key_state)();              // 00425260
    void (* mouse_position)(int, int); // 00485FE0
    int (* update_cursor)();          // 004672D0
    void (* present)();               // 0049CD80
    void (* set_palette)(const std::uint8_t*, int first, int count); // 0049CEB0
    void (*fill_backbuffer)(int x, int y, int width, int height, int colour); // 0049CBA0 + 0049D010
    void (*draw_background)(const void* bitmap, const mm_instant_ui::Rect* clip); // TIBitmap draw at (0,0)
    void (* release_palette)(void*);     // stock palette allocation domain (IAT 007DD6D4)
    void (* debug_character)(int colour, int background, int character); // 004D6C63
    int (* debug_format)(char*, const char*, ...); // IAT 007DD71C
    void (* debug_string)(int x, int y, const char*); // 004D6C90
};
std::uint32_t DesktopTacticsTimer(const DesktopFrameServices&);                 // 005ABF40, slot 10
void DesktopTacticsRunPre(Desktop*, const DesktopFrameServices&);               // 005ABF50, slot 34
void DesktopTacticsRunPost(const DesktopFrameServices&);                        // 005ABF70, slot 40
void DesktopTacticsUpdatePre(const DesktopFrameServices&);                     // 005ABF80, slot 4C
void DesktopTacticsUpdateKeyboard(Desktop*, const DesktopFrameServices&);       // 005ABF90, slot 50
void DesktopTacticsUpdateMouse(Desktop*, const DesktopFrameServices&);          // 005AC000, slot 54
void DesktopTacticsNewObject(Desktop*, void*, Layer*);               // 005AC190, slot 14
void DesktopTacticsUpdatePost(Desktop*, const DesktopFrameServices&);           // 005AC1E0, slot 58
void DesktopTacticsDragOn(Desktop*, const DesktopFrameServices&);               // 005ABCC0, slot 08
void DesktopTacticsDragOff(Desktop*, const DesktopFrameServices&);              // 005ABD40, slot 0C
void DesktopTacticsDraw(Desktop*, Layer*, const mm_instant_ui::Rect*, const DesktopFrameServices&); // 005ABC60, slot 18
void DesktopTacticsDrawPre(Desktop*, const DesktopFrameServices&);               // 005ABE10, slot 8C
void DesktopTacticsRefresh(Desktop*, const mm_instant_ui::Rect*, const DesktopFrameServices&); // 005ABE60, slot 78
void DesktopTacticsShutdown(Desktop*, const DesktopFrameServices&);             // 005ABEC0, slot 24
// Tooltip localization uses the pinned "Tip" key suffix and scratch buffer
// at 006130CC and 007177B0, plus each participating layer's language slot.
void DesktopLoadTooltips(Desktop*, void*, Layer*);                    // 005AC460, slot 84
void DesktopChangeTooltip(Desktop*, void*, const char*);              // 005AC580, slot 88
using DesktopTooltipDraw = void* (*)(void* result, int x, int y, const char*, void* font);
void* DesktopDrawTooltip(Desktop*, void* result, const char*, const Mouse*, DesktopTooltipDraw); // 005ABDA0, slot 60

} // namespace dk::mm_instant
