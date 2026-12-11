#pragma once

#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_ui.h"

#include <cstddef>
#include <cstdint>

namespace dk { struct TILE_BITMAP; }

namespace dk::mm_instant {

struct DesktopKey;

// The native IRect starts with a secondary virtual-table pointer,
// unlike the coordinate-only LayerRect accepted by the startup wrappers.
struct NativeRect {
    const std::uintptr_t* vtable;
    LayerRect coordinates;
    Layer* owner{};
};

struct NativePoint {
    const std::uintptr_t* vtable;
    int x;
    int y;
};
struct MenuButtonScratch {
    char tick_status[24];
    NativePoint press_offset;
};
inline MenuButtonScratch menu_button_scratch{};

struct Bitmap {
    NativeRect rect;
    String filename;
    TILE_BITMAP* pixels; // Borrowed descriptor owned by the desktop bitmap list.
    std::uint32_t flags;
    const void* remap;
    std::uint32_t remap_offset;
};

using LayerEvent = mm_instant_ui::EventHandler;
struct Layer {
    const std::uintptr_t* vtable;
    Layer* next;
    Layer* child;
    Layer* parent;
    NativeRect rect;
    std::uint32_t flags;
    LayerEvent event;
    String name;
    String secondary_name;
    void* field_44;
};

struct BitmapLayer {
    Layer base;
    std::uint32_t flags;
    Bitmap bitmap;
};

struct BitmapList;
inline BitmapList* active_desktop_bitmaps{};
struct ConfigTree;
struct StaticLabel;
struct DynamicLabel;
using DynamicLabelText = void (*)(String*);
struct InterfaceFont {
    const std::uint8_t* remap;
    std::uint32_t remap_offset;
    int index;
};
struct StaticLabel {
    Layer base;
    String text;
    InterfaceFont* font;
    Bitmap bitmap;
    std::uint32_t style;
    int alignment;
};
struct DynamicLabel {
    Layer base;
    InterfaceFont* font;
    String text;
    DynamicLabelText refresh_text;
    Bitmap bitmap;
    std::uint32_t style;
    int alignment;
};
inline constexpr std::size_t static_label_size = sizeof(StaticLabel);
inline constexpr std::size_t dynamic_label_size = sizeof(DynamicLabel);

NativeRect MakeNativeRect(LayerRect coordinates);
NativePoint MakeNativePoint(int x, int y);
int LoadNativePoint(NativePoint*, void*, ConfigTree*, const char*);
int SaveNativePoint(const NativePoint*, void*, ConfigTree*, const char*);
void RouteObjectKey(Layer*, void*, Layer**, DesktopKey*);
Layer* FindObjectAt(Layer*, void*, const NativePoint*);
const std::uintptr_t* BitmapVtable();
int LoadRect(NativeRect*, void*, ConfigTree*, const char* key);
int SaveRect(const NativeRect*, void*, ConfigTree*, const char* key);
int LoadObjectRect(NativeRect*, void*, ConfigTree*, const char* key);
int SaveObjectRect(const NativeRect*, void*, ConfigTree*, const char* key);
int LoadBitmapConfig(Bitmap*, void*, ConfigTree*, const char* key);
int SaveBitmapConfig(const Bitmap*, void*, ConfigTree*, const char* key);

// 004E5C70 and 004E5D40. The latter returns a distinct, owned temporary.
Bitmap* ConstructBitmap(Bitmap*, void*, const String*, const NativeRect*, int flags);
Bitmap* AssignBitmap(Bitmap*, void*, Bitmap* result, const Bitmap* source);
void DestroyBitmap(Bitmap*, void*); // 004DCE00
void InitializeBitmap(Bitmap*, void*);
void DrawBitmap(const Bitmap*, void*, int x, int y);
void DrawBitmapClipped(const Bitmap*, void*, int x, int y, const NativeRect*);
void DrawBitmapAtPoint(const Bitmap*, void*, const NativePoint*, const NativeRect*);
void DrawBitmapPoint(const Bitmap*, void*, const NativePoint*);
void DrawBitmapExtent(const Bitmap*, void*, const NativePoint*, const NativePoint*);
void DrawBitmapSubrect(const Bitmap*, void*, const NativePoint*, const NativePoint*, const NativePoint*);
void DestroyBitmapList(BitmapList*, void*);
TILE_BITMAP* LoadBitmapListEntry(BitmapList*, void*, const char* filename);
int LoadBitmapPixels(TILE_BITMAP*, const char* filename, const char* directory);

Layer* ConstructIObj(Layer*, void*, const char* name, LayerEvent);
Layer* ConstructEmptyIObj(Layer*, void*);
Layer* ConstructILayer(Layer*, void*, const char* name, LayerEvent);
Layer* ConstructTILayer(Layer*, void*, const char* name, LayerEvent,
                                  const NativeRect*, const Bitmap*);
Layer* ConstructPlainTILayer(Layer*, void*, const char* name, LayerEvent,
                                       const NativeRect*, int);
void DrawTILayer(Layer*, void*, const NativeRect*);
void InitializeTILayer(Layer*, void*);
struct Popup {
    BitmapLayer layer;
    InterfaceFont* font;
    String heading;
    NativePoint unused_position;
    NativePoint button_anchor;
    Layer* buttons[5];
    void (*previous_keys)(DesktopKey*);
};
inline constexpr std::size_t popup_size = sizeof(Popup);
Layer* ConstructPopup(Layer*, void*, const char* name, LayerEvent,
                                const NativePoint* size, const Bitmap*);
void AddPopupButton(Layer*, void*, Layer* button, int slot);
Layer* DeletePopup(Layer*, void*, unsigned);
StaticLabel* ConstructStaticLabel(StaticLabel*, void*, const char* name, LayerEvent,
                                             const NativeRect*, const char* title, InterfaceFont*, int alignment);
StaticLabel* ConstructStaticBitmap(StaticLabel*, void*, const char*, LayerEvent,
                                               const NativeRect*, const Bitmap*);
StaticLabel* ConstructStaticBitmapLabel(StaticLabel*, void*, const char*, LayerEvent,
                                                    const NativeRect*, const Bitmap*, const char* title,
                                                    InterfaceFont*, int alignment);
void SetStaticLabelBitmap(StaticLabel*, void*, const Bitmap*);
void MoveStaticLabel(StaticLabel*, void*, const NativeRect*);
void LocalizeStaticLabel(StaticLabel*, void*);
DynamicLabel* ConstructDynamicLabel(DynamicLabel*, void*, const char*, LayerEvent, const NativeRect*,
                                                DynamicLabelText, InterfaceFont*, int alignment);
DynamicLabel* ConstructBitmapDynamicLabel(DynamicLabel*, void*, const char*, LayerEvent, const NativeRect*,
                                                      const Bitmap*, DynamicLabelText, InterfaceFont*, int alignment);
void DrawDynamicLabel(DynamicLabel*, void*, const NativeRect*);
void InitializeDynamicLabel(DynamicLabel*, void*);
void DynamicLabelObjectEvent(DynamicLabel*, void*, Layer*, int, mm_instant_ui::Mouse*);
DynamicLabel* DeleteDynamicLabel(DynamicLabel*, void*, unsigned);
void DrawStaticLabel(StaticLabel*, void*, const NativeRect*);
void InitStaticLabel(StaticLabel*, void*);
void SetStaticLabelText(StaticLabel*, void*, const char*);
void DestroyStaticLabel(StaticLabel*, void*);
StaticLabel* DeleteStaticLabel(StaticLabel*, void*, unsigned);

void DestroyIObj(Layer*, void*);
void DestroyILayer(Layer*, void*);
void DestroyTILayer(Layer*, void*);
void DestroyPopup(Layer*, void*);
void DrawPopup(Layer*, void*, const NativeRect*);
void UpdatePopupKey(Layer*, void*, Layer**, DesktopKey*);
void LocalizePopup(Layer*, void*);
void FreeBitmapPixels(TILE_BITMAP*);
void* DeleteBitmapListEntry(void*, void*, unsigned flags);
void DrawBevelBox(int x, int y, int right, int bottom, int mode, int fill);
void DrawButtonFrame(int x, int y, int right, int bottom, int mode, int focus);
void DrawBlackFrame(int x, int y, int right, int bottom, int fill, int border);
void DrawVerticalSlider(int x, int y, int length, int, int, int, int);
void DrawHorizontalSlider(int x, int y, int length, int, int, int, int);
Layer* ConstructStaticLabelBox(Layer*, void*, const char*, LayerEvent,
                                          const NativeRect*, const char*, InterfaceFont*, int alignment);
void LocalizeStaticLabelBox(Layer*, void*);
void DrawStaticLabelBox(Layer*, void*, const NativeRect*);
Layer* DeleteStaticLabelBox(Layer*, void*, unsigned);
Layer* ConstructTextPopup(Layer*, void*, const char*, LayerEvent, const NativePoint*,
                                     InterfaceFont*, const char* heading);
Layer* DeleteIObj(Layer*, void*, unsigned);
Layer* DeleteILayer(Layer*, void*, unsigned);
Layer* DeleteTILayer(Layer*, void*, unsigned);

} // namespace dk::mm_instant
