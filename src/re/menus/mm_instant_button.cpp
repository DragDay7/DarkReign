#include "menus/mm_instant_button.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "render/font.h"
#include "render/graph.h"
#include "core/mlstring.h"
#include "menus/mm_instant_config.h"
#include "menus/mm_instant_desktop.h"
#ifdef DARKREIGN_PORTMASTER
#include "menus/mm_instant_desktop_live.h"
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <iterator>

namespace dk::mm_instant {

namespace {

inline auto& button_colors() noexcept { return ::dk::interface_frame_palette; }
inline int& latin_font_mode() noexcept { return ::dk::g_latin_fonts; }
inline auto& japanese_font_height() noexcept { return ::dk::japanese_font_height_word(); }
inline auto& button_pressed_x() noexcept { return menu_button_scratch.press_offset.x; }
inline auto& button_pressed_y() noexcept { return menu_button_scratch.press_offset.y; }

template<class Fn>
std::uintptr_t address(Fn fn) {
    return reinterpret_cast<std::uintptr_t>(fn);
}

template<class Fn>
Fn slot(const TIButton* button, std::size_t byte_offset) {
    return reinterpret_cast<Fn>(button->vtable[byte_offset / 4]);
}


int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int subtract(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

TILE_BITMAP* backbuffer() {
    return ::dk::Backbuf_GetBackbuffer();
}

struct Frame { int left, top, right, bottom; };

Frame inset(const Frame& f, int amount) {
    return {add(f.left, amount), add(f.top, amount), subtract(f.right, amount), subtract(f.bottom, amount)};
}

void line(int x, int y, int right, int bottom, int color) {
    ::dk::Graph_BmpLine(backbuffer(), nullptr, nullptr, x, y, right, bottom, color);
}

// 005A89A0, modes 0/1 as supplied by TIButton.
void bevel(const Frame& f, bool active, bool fill) {
    const auto* colors = button_colors();
    const int upper = colors[active ? 2 : 0];
    const int lower = colors[active ? 0 : 2];
    const int center = colors[1];
    line(f.left, f.top, f.right, f.top, upper);
    line(f.left, f.top, f.left, f.bottom, upper);
    line(f.right, f.top, f.right, f.bottom, lower);
    line(f.left, f.bottom, f.right, f.bottom, lower);
    if (fill) {
        ::dk::Graph_BmpFilledBox(
            backbuffer(), nullptr, nullptr, add(f.left, 1), add(f.top, 1),
            subtract(subtract(f.right, f.left), 1), subtract(subtract(f.bottom, f.top), 1), center);
    }
}

// 005A8AF0. The right and bottom endpoints are inclusive in the box helper.
void draw_button_frame(const LayerRect& rect, bool active, bool focused) {
    const Frame frame{rect.x, rect.y, add(rect.x, rect.width), add(rect.y, rect.height)};
    ::dk::Graph_BmpHollowBox(
        backbuffer(), nullptr, nullptr, rect.x, rect.y, add(rect.width, 1), add(rect.height, 1),
        button_colors()[!focused ? 5 : active ? 7 : 6]);
    bevel(inset(frame, 1), active, false);
    bevel(inset(frame, 2), active, true);
}

void DestroyIOButton(TIButton* button, void*) {
    DestroyIObj(reinterpret_cast<Layer*>(button), nullptr);
}

TIButton* DeleteIOButton(TIButton* button, void*, unsigned flags) {
    DestroyIOButton(button, nullptr);
    if (flags & 1U) DeleteObject(button);
    return button;
}

using Vtable = std::array<std::uintptr_t, 17>;

const Vtable& io_button_vtable(const std::uintptr_t* base) {
    // 005B3608 / 005B3610.
    static const auto table = [base] {
        Vtable result;
        std::memcpy(result.data(), base - 2, sizeof(result));
        result[2] = address(DeleteIOButton);
        result[7] = address(mm_instant_ui::button_update);
        result[8] = address(IOButtonMessage);
        return result;
    }();
    return table;
}

const Vtable& ti_button_vtable(const Vtable& base) {
    // 005B3650 / 005B3658. The config slots take the secondary IRect this.
    static const auto table = [&base] {
        auto result = base;
        result[0] = address(LoadTIButton);
        result[1] = address(SaveTIButton);
        result[2] = address(DeleteTIButton);
        result[10] = address(DrawTIButton);
        result[11] = address(InitTIButton);
        result[15] = address(LoadTIButtonLanguage);
        return result;
    }();
    return table;
}

void init_empty_bitmap(Bitmap& bitmap) {
    bitmap.rect = {BitmapVtable(), {0, 0, 0, 0}};
    bitmap.filename = {};
    bitmap.pixels = nullptr;
    volatile auto& flags = bitmap.flags;
    flags = flags & ~2U;
    flags = flags & ~1U;
    bitmap.remap = ::dk::palette_remaps;
    bitmap.remap_offset = 0;
}

bool drawable(const Bitmap& bitmap) {
    return bitmap.pixels || (bitmap.flags & 2U);
}

void assign_title(String& title, const char* text) {
    String temporary;
    AssignString(&title, nullptr, &temporary, text);
    DestroyString(&temporary);
}

void construct_empty_button(TIButton* button, const char* name, LayerEvent event) {
    ConstructIObj(reinterpret_cast<Layer*>(button), nullptr, name, event);
    const auto& io_table = io_button_vtable(button->vtable);
    button->rect.vtable = io_table.data();
    button->vtable = io_table.data() + 2;
    button->mode = 0;
    button->state = 0;
    button->shown = 0;
    for (auto& bitmap : button->bitmaps) init_empty_bitmap(bitmap);
    button->title = {};
    const auto& table = ti_button_vtable(io_table);
    button->vtable = table.data() + 2;
    button->press_offset.vtable = MakeNativePoint(0, 0).vtable;
    button->rect.vtable = table.data();
    button->rect.coordinates = {};
    button->press_offset.x = button_pressed_x();
    button->press_offset.y = button_pressed_y();
}

TIButton* construct_button(TIButton* button, const char* name, LayerEvent event, const NativeRect* rect,
                           const std::array<const Bitmap*, 4>* sources, const char* title,
                           InterfaceFont* normal_font, InterfaceFont* focus_font, InterfaceFont* active_font) {
    construct_empty_button(button, name, event);
    button->rect.coordinates = rect->coordinates;
    if (sources) {
        for (std::size_t i = 0; i < sources->size(); ++i) {
            Bitmap temporary;
            temporary.flags = 0;
            AssignBitmap(&button->bitmaps[i], nullptr, &temporary, (*sources)[i]);
            DestroyBitmap(&temporary, nullptr);
        }
    }
    assign_title(button->title, title);
    button->focus_font = focus_font;
    button->normal_font = normal_font;
    button->active_font = active_font ? active_font : focus_font;
    return button;
}

template<auto Update, auto Stat>
const Vtable& value_button_table(const std::uintptr_t* original) {
    static const auto table = [original] {
        Vtable result;
        std::memcpy(result.data(), original - 2, sizeof(result));
        result[3] = address(Update);
        result[12] = address(Stat);
        return result;
    }();
    return table;
}

template<auto Update, auto Stat>
TIButton* construct_value_button(TIButton* button, const char* name, LayerEvent event, const NativeRect* rect,
                                 const std::array<const Bitmap*, 4>& sources, int* target, int first, int second) {
    construct_button(button, name, event, rect, &sources, nullptr, nullptr, nullptr, nullptr);
    const auto& table = value_button_table<Update, Stat>(button->vtable);
    button->rect.vtable = table.data();
    button->vtable = table.data() + 2;
    auto& derived = *reinterpret_cast<TI_VALUE_BUTTON*>(button);
    derived.value = target;
    derived.first = first;
    derived.second = second;
    return button;
}

const char* value_button_stat(TIButton* button, char* text, const char* format) {
    const auto print = &std::sprintf;
    print(text, format, *reinterpret_cast<TI_VALUE_BUTTON*>(button)->value);
    return text;
}

} // namespace

void SetTIButtonPressOffset(const ButtonPoint* point, void*) {
    button_pressed_x() = point->x;
    button_pressed_y() = point->y;
}

void InitializeTIButtonPressOffset() {
    menu_button_scratch.press_offset = MakeNativePoint(0, 0);
}

TIButton* ConstructEmptyTIButton(TIButton* button, void*, const char* name, LayerEvent event) {
    construct_empty_button(button, name, event);
    return button;
}

TIButton* ConstructTIButton(TIButton* button, void*, const char* name, LayerEvent event,
                                      const NativeRect* rect, const Bitmap* normal, const Bitmap* normal_focus,
                                      const Bitmap* active, const Bitmap* active_focus, const char* title,
                                      InterfaceFont* normal_font, InterfaceFont* focus_font,
                                      InterfaceFont* active_font) {
    const std::array sources{normal, normal_focus, active, active_focus};
    return construct_button(button, name, event, rect, &sources, title, normal_font, focus_font, active_font);
}

TIButton* ConstructTextTIButton(TIButton* button, void*, const char* name, LayerEvent event,
                                          const NativeRect* rect, const char* title, InterfaceFont* normal,
                                          InterfaceFont* focus, InterfaceFont* active) {
    return construct_button(button, name, event, rect, nullptr, title, normal, focus, active);
}

TIButton* ConstructTIButtonInc(TIButton* button, void*, const char* name, LayerEvent event,
                                         const NativeRect* rect, const Bitmap* normal, const Bitmap* normal_focus,
                                         const Bitmap* active, const Bitmap* active_focus,
                                         int* value, int step, int limit) {
    return construct_value_button<UpdateTIButtonInc, StatTIButtonInc>(
        button, name, event, rect, {normal, normal_focus, active, active_focus}, value, limit, step);
}

TIButton* ConstructTIButtonSet(TIButton* button, void*, const char* name, LayerEvent event,
                                         const NativeRect* rect, const Bitmap* normal, const Bitmap* normal_focus,
                                         const Bitmap* active, const Bitmap* active_focus,
                                         int* value, int pressed, int released) {
    return construct_value_button<UpdateTIButtonSet, StatTIButtonSet>(
        button, name, event, rect, {normal, normal_focus, active, active_focus}, value, pressed, released);
}

void UpdateTIButtonInc(TIButton* button, void*, int event, mm_instant_ui::Mouse* mouse) {
    if (event != 0x11) return;
    const auto& control = *reinterpret_cast<const TI_VALUE_BUTTON*>(button);
    const int next = add(*control.value, control.second);
    const int value = control.second > 0 ? (std::min)(next, control.first) : (std::max)(next, control.first);
    if (value == *control.value) return;
    *control.value = value;
    auto* object = reinterpret_cast<mm_instant_ui::Object*>(button);
    if (auto* listener = static_cast<mm_instant_ui::Object*>(button->listener)) {
        using Notify = void (*)(mm_instant_ui::Object*, void*, mm_instant_ui::Object*, int,
                                          mm_instant_ui::Mouse*);
        const auto* table = *reinterpret_cast<const std::uintptr_t* const*>(listener);
        reinterpret_cast<Notify>(table[0x1C / 4])(listener, nullptr, object, 0xC, mouse);
    }
    if (button->event) button->event(object, 0xC, mouse);
}

void UpdateTIButtonSet(TIButton* button, void*, int event, mm_instant_ui::Mouse* mouse) {
    const auto& position = *reinterpret_cast<const DesktopMouseState*>(mouse);
    const auto& rect = button->rect.coordinates;
    if (position.x >= rect.x && position.x < add(rect.x, rect.width) &&
        position.y >= rect.y && position.y < add(rect.y, rect.height)) {
        const auto& control = *reinterpret_cast<const TI_VALUE_BUTTON*>(button);
        if (event == 0x11) *control.value = control.first;
        else if (event == 0x12) *control.value = control.second;
    }
    if (button->event) button->event(reinterpret_cast<mm_instant_ui::Object*>(button), 0xC, mouse);
}

const char* StatTIButtonInc(TIButton* button, void*) {
    static char text[24]{};
    return value_button_stat(button, text, original_data::str_00612F18);
}

const char* StatTIButtonSet(TIButton* button, void*) {
    static char text[24]{};
    return value_button_stat(button, text, original_data::str_00612F20);
}

int LoadTIButton(NativeRect* rect, void*, ConfigTree* config, const char* key) {
    LoadObjectRect(rect, nullptr, config, key);
    auto* button = reinterpret_cast<TIButton*>(rect->owner);
    constexpr const char* names[]{original_data::str_00612E88, original_data::str_00612E98, original_data::str_00612EAC, original_data::str_00612EBC};
    using Load = int (*)(Bitmap*, void*, ConfigTree*, const char*);
    for (unsigned i = 0; i < 4; ++i) {
        auto& bitmap = button->bitmaps[i];
        reinterpret_cast<Load>(bitmap.rect.vtable[0])(&bitmap, nullptr, config, names[i]);
        ConfigPop(config, nullptr);
    }
    return 1;
}

int SaveTIButton(NativeRect* rect, void*, ConfigTree* config, const char* key) {
    SaveObjectRect(rect, nullptr, config, key);
    const auto* button = reinterpret_cast<const TIButton*>(rect->owner);
    constexpr const char* names[]{original_data::str_00612ED0, original_data::str_00612EE0, original_data::str_00612EF4, original_data::str_00612F04};
    using Save = int (*)(const Bitmap*, void*, ConfigTree*, const char*);
    for (unsigned i = 0; i < 4; ++i) {
        const auto& bitmap = button->bitmaps[i];
        reinterpret_cast<Save>(bitmap.rect.vtable[1])(&bitmap, nullptr, config, names[i]);
        ConfigPop(config, nullptr);
    }
    return 1;
}

void DrawTIButton(TIButton* button, void*, const NativeRect* clip) {
    auto* object = reinterpret_cast<mm_instant_ui::Object*>(button);
    if (button->flags & 0x2000U) {
        const auto& rect = button->rect.coordinates;
        bool focused = (button->flags & 0x400U) != 0;
#ifdef DARKREIGN_PORTMASTER
        if (const auto* pad_focus = DesktopPadFocusedLayer())
            focused = pad_focus == reinterpret_cast<const Layer*>(button);
#endif
        const auto index = button->shown == 1 ? 2U : 0U;
        const auto& bitmap = button->bitmaps[focused && drawable(button->bitmaps[index + 1]) ? index + 1 : index];
        if (rect.width != 0 && rect.height != 0) {
            if (drawable(bitmap)) DrawBitmap(&bitmap, nullptr, rect.x, rect.y);
            else draw_button_frame(rect, button->state == 1, focused);
        }
        if (button->title.length != 0) {
            const auto* font = (button->flags & 0x1000U) || button->shown == 1 ? button->active_font :
                               focused ? button->focus_font : button->normal_font;
            const auto* title = button->title.data;
            const int width = ::dk::Font_Width(title, font->index);
            int x = add(rect.x, subtract(add(rect.width, 1) / 2, width / 2));
            const int height = latin_font_mode() ? ::dk::font_slot_height(font->index) :
                                                  japanese_font_height();
            int y = add(rect.y, subtract(rect.height / 2, height / 2));
            if (button->state == 1) {
                x = add(x, button->press_offset.x);
                y = add(y, button->press_offset.y);
            }
            auto* target = backbuffer();
            const auto remap = reinterpret_cast<std::uintptr_t>(font->remap) + font->remap_offset;
            ::dk::Font_XPrint(
                x, y, title, 0, font->index, reinterpret_cast<const std::uint8_t*>(remap), nullptr, target);
        }
    }
    mm_instant_ui::object_draw(object, nullptr, reinterpret_cast<const mm_instant_ui::Rect*>(clip));
}

void InitTIButton(TIButton* button, void*) {
    using Init = void (*)(Bitmap*, void*);
    for (auto& bitmap : button->bitmaps) {
        reinterpret_cast<Init>(bitmap.rect.vtable[2])(&bitmap, nullptr);
    }
}

void LoadTIButtonLanguage(TIButton* button, void*) {
    if (!button->title.length) return;
    char key[0x4C];
    const auto length = std::strlen(button->name.data);
    std::memcpy(key, button->name.data, length);
    std::memcpy(key + length, original_data::str_00612FD4, 12);
    const auto* localized = ::dk::MLString_KeyLookupPtrDef(
        key, 1, button->title.data);
    assign_title(button->title, localized);
}

void IOButtonMessage(mm_instant_ui::Object* object, void*, int message,
                               mm_instant_ui::Mouse* mouse, void*) {
    auto* button = reinterpret_cast<TIButton*>(object);
    if (message == 1 && button->state == 1) {
        button->state = 0;
        button->shown = 0;
        button->flags &= ~0x1000U;
    } else if ((message == 2 || message == 4) && button->state == 0) {
        button->state = 1;
        button->shown = 1;
        button->flags |= 0x1000U;
    } else {
        return;
    }
    if (!mm_instant_ui::object_is_hidden(object, nullptr)) {
        auto* desktop = active_native_desktop;
        if (button->parent && desktop &&
            std::ranges::any_of(button->bitmaps, [](const Bitmap& bitmap) { return bitmap.flags & 1U; })) {
            // Transparent pixels in the replacement art must reveal the
            // parent, not pixels left by the previous button state.
            DesktopRefreshInterface(desktop, nullptr, reinterpret_cast<const mm_instant_ui::Rect*>(&button->rect));
        } else {
            slot<decltype(&DrawTIButton)>(button, 0x20)(button, nullptr, nullptr);
        }
    }
    if (message != 4) {
        slot<decltype(&mm_instant_ui::object_event)>(button, 4)(
            object, nullptr, message == 1 ? 0x12 : 0x11, mouse);
    }
}

void DestroyTIButton(TIButton* button, void*) {
    DestroyString(&button->title);
    for (std::size_t i = std::size(button->bitmaps); i != 0; --i) {
        DestroyBitmap(&button->bitmaps[i - 1], nullptr);
    }
    DestroyIOButton(button, nullptr);
}

TIButton* DeleteTIButton(TIButton* button, void*, unsigned flags) {
    DestroyTIButton(button, nullptr);
    if (flags & 1U) DeleteObject(button);
    return button;
}

} // namespace dk::mm_instant
