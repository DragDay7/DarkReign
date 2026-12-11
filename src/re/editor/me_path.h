#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_button.h"

namespace dk::me_path {

void InitLayer(ME_EDITOR_PREFIX*, void*);
void Init(void*, void*);
void OnSelect(void*, void*);
void OnDeselect(void*, void*);

using mm_instant_ui::Mouse;
using mm_instant_ui::Object;
int AddWaypoint(Object*, int, Mouse*);
int ClearWaypoints(Object*, int, Mouse*);
int DeleteWaypoints(Object*, int, Mouse*);
int AssignWaypoints(Object*, int, Mouse*);
int CopyWaypoints(Object*, int, Mouse*);
int DirectionChanged(Object*, int, Mouse*);

} // namespace dk::me_path

namespace dk::me_panel {

using namespace mm_instant;
using mm_instant_ui::Object;

template<class Result = void, class... Args>
Result dispatch(void* self, unsigned slot, Args... args) {
    const auto* table = *static_cast<const std::uintptr_t* const*>(self);
    return reinterpret_cast<Result (*)(void*, void*, Args...)>(table[slot / 4])(
        self, nullptr, args...);
}

struct BitmapResource {
    Bitmap value{};
    BitmapResource(const char* file, LayerRect source, bool use_editor_remap = false);
    ~BitmapResource();
    BitmapResource(const BitmapResource&) = delete;
    BitmapResource& operator=(const BitmapResource&) = delete;
};

void attach(void* parent, void* child);
Layer* panel(ME_EDITOR_PREFIX*, const char* name, const char* footer_name, int atlas_x);
void label(ME_EDITOR_PREFIX*, void* parent, const char* name, const char* title,
           LayerRect, int alignment = 1);
TIButton* button(ME_EDITOR_PREFIX*, void* parent, const char* name, const char* title,
                 LayerEvent, LayerRect, int atlas_width);
TIButton* menu_button(ME_EDITOR_PREFIX*, ME_MENU_BAR*, const char* name, const char* title,
                      LayerRect, int atlas_width, bool selected = false);
ME_MENU_BAR* menu(void* parent, const char* name, LayerEvent, int* position);
int decode_mask(int mask);

} // namespace dk::me_panel

// The index's 004F9260 is inside InitLayer; its entry is 004F7AC0.
