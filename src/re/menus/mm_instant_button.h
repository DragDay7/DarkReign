#pragma once

#include "platform/dk_platform.h"

#include "menus/mm_instant_layers.h"

namespace dk::mm_instant {

// Shared pages are constructed for solo play but their transport routes are not installed.
template<LayerEvent Va>
int DeferredPageEvent(mm_instant_ui::Object* object, int event, mm_instant_ui::Mouse* mouse) {
    if (event != 0x12) return 0;
    return Va(object, event, mouse);
}

struct ButtonPoint {
    const std::uintptr_t* vtable;
    int x, y;
};

struct TIButton {
    const std::uintptr_t* vtable;
    Layer* next;
    Layer* child;
    Layer* parent;
    NativeRect rect;
    std::uint32_t flags;
    LayerEvent event;
    String name;
    String secondary_name;
    void* listener;
    int state;
    int shown;
    std::uint32_t mode;
    Bitmap bitmaps[4];
    String title;
    InterfaceFont* normal_font;
    InterfaceFont* focus_font;
    InterfaceFont* active_font;
    ButtonPoint press_offset;
};
inline constexpr std::size_t ti_button_size = sizeof(TIButton);

void SetTIButtonPressOffset(const ButtonPoint*, void*);
void InitializeTIButtonPressOffset();
TIButton* ConstructEmptyTIButton(TIButton*, void*, const char*, LayerEvent);
TIButton* ConstructTIButton(TIButton*, void*, const char* name, LayerEvent,
                                      const NativeRect*, const Bitmap* normal, const Bitmap* normal_focus,
                                      const Bitmap* active, const Bitmap* active_focus, const char* title,
                                      InterfaceFont* normal_font, InterfaceFont* focus_font,
                                      InterfaceFont* active_font);
TIButton* ConstructTextTIButton(TIButton*, void*, const char* name, LayerEvent,
                                          const NativeRect*, const char* title, InterfaceFont* normal,
                                          InterfaceFont* focus, InterfaceFont* active);
TIButton* ConstructTIButtonInc(TIButton*, void*, const char*, LayerEvent, const NativeRect*,
                                         const Bitmap*, const Bitmap*, const Bitmap*, const Bitmap*,
                                         int* value, int step, int limit);
TIButton* ConstructTIButtonSet(TIButton*, void*, const char*, LayerEvent, const NativeRect*,
                                         const Bitmap*, const Bitmap*, const Bitmap*, const Bitmap*,
                                         int* value, int pressed, int released);
void UpdateTIButtonInc(TIButton*, void*, int event, mm_instant_ui::Mouse*);
void UpdateTIButtonSet(TIButton*, void*, int event, mm_instant_ui::Mouse*);
const char* StatTIButtonInc(TIButton*, void*);
const char* StatTIButtonSet(TIButton*, void*);
int LoadTIButton(NativeRect*, void*, ConfigTree*, const char*);
int SaveTIButton(NativeRect*, void*, ConfigTree*, const char*);
void DrawTIButton(TIButton*, void*, const NativeRect*);
void InitTIButton(TIButton*, void*);
void LoadTIButtonLanguage(TIButton*, void*);
void DestroyTIButton(TIButton*, void*);
TIButton* DeleteTIButton(TIButton*, void*, unsigned);
void IOButtonMessage(mm_instant_ui::Object*, void*, int message, mm_instant_ui::Mouse*, void*);

} // namespace dk::mm_instant

namespace dk {
struct TI_VALUE_BUTTON {
    mm_instant::TIButton button;
    std::int32_t* value;
    std::int32_t first;
    std::int32_t second;
};
}
