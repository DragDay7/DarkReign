#pragma once

#include "menus/mm_instant_scrollbox.h"

namespace dk::mm_instant {

struct DropDown {
    ScrollBox scrollbox;
    Bitmap bitmaps[4];
    std::uint32_t state;
    NativeRect closed_rect;
    NativeRect open_rect;
    ScrollItem* selected;
};
inline constexpr std::size_t ti_scroll_dropdown_size = sizeof(DropDown);

// 005AEE30, ECX=this, RET 0x28. The open rect's height is replaced by 5
// during construction, then by the IOScrollBox content height on mutation.
Layer* ConstructTIScrollDropDown(Layer*, void*, const char* name, LayerEvent,
                                            const Bitmap* closed, const Bitmap* closed_focus,
                                            const Bitmap* open, const Bitmap* open_focus,
                                            const NativeRect* closed_rect, const NativeRect* open_rect,
                                            const ButtonPoint* cell, int columns);
void InitTIScrollDropDown(Layer*, void*);
Layer* ConstructPlainTIScrollDropDown(Layer*, void*, const char*, LayerEvent,
                                                 const NativeRect*, const NativeRect*, const ButtonPoint*, int);
void DrawTIScrollDropDown(Layer*, void*, const NativeRect*);
void DestroyTIScrollDropDown(Layer*, void*);
Layer* DeleteTIScrollDropDown(Layer*, void*, unsigned);
void DropDownAddItem(Layer*, void*, ScrollItem*);
void DropDownInsertItem(Layer*, void*, ScrollItem*);
void DropDownRemoveItem(Layer*, void*, ScrollItem*);
void DropDownSetSelectedIndex(Layer*, void*, int);
void DropDownSetSelectionValue(Layer*, void*, int);

} // namespace dk::mm_instant
