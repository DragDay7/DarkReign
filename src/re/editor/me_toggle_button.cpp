#include "editor/me_toggle_button.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>

#include "render/backbuf.h"
#include "core/dk_imports.h"
#include "render/font.h"
#include "core/mlstring.h"

#include <algorithm>
#include <array>
#include <bit>
#include <string>

namespace dk::mm_instant {
namespace {

struct ValueBinding {
    int* value;
    int pressed, released;
};

struct TickFields {
    ValueBinding binding;
    String title;
    Bitmap normal_mark, focus_mark;
    NativePoint label_position;
};

struct ToggleFields {
    ValueBinding binding;
    String on_title, off_title;
};

struct TickButton {
    TIButton base;
    TickFields fields;
};

struct ToggleButton {
    TIButton base;
    ToggleFields fields;
};

inline int& latin_font_mode() noexcept { return ::dk::g_latin_fonts; }
inline auto& alternate_font_height() noexcept { return ::dk::japanese_font_height_word(); }
auto& tick_status() noexcept { return mm_instant::menu_button_scratch.tick_status; }

TickFields& tick_fields(TIButton* button) { return reinterpret_cast<TickButton*>(button)->fields; }
ToggleFields& toggle_fields(TIButton* button) { return reinterpret_cast<ToggleButton*>(button)->fields; }


int add(int first, int second) {
    return std::bit_cast<int>(static_cast<unsigned>(first) + static_cast<unsigned>(second));
}

using ButtonVtable = std::array<std::uintptr_t, 17>;

ButtonVtable inherited_table(const TIButton* button) {
    const auto* base = button->vtable;
    ButtonVtable table;
    std::copy_n(base - 2, table.size(), table.begin());
    return table;
}

void install_table(TIButton* button, const ButtonVtable& table) {
    button->vtable = table.data() + 2;
    button->rect.vtable = table.data();
}

const ButtonVtable& tick_table(TIButton* button) {
    // 005B3728 (IRect), 005B3730 (primary).
    static const auto table = [button] {
        auto result = inherited_table(button);
        result[2] = reinterpret_cast<std::uintptr_t>(DeleteTIButtonTick);
        result[3] = reinterpret_cast<std::uintptr_t>(UpdateTIButtonTick);
        result[10] = reinterpret_cast<std::uintptr_t>(DrawTIButtonTick);
        result[11] = reinterpret_cast<std::uintptr_t>(InitTIButtonTick);
        result[12] = reinterpret_cast<std::uintptr_t>(StatTIButtonTick);
        result[15] = reinterpret_cast<std::uintptr_t>(LoadTIButtonTickLanguage);
        return result;
    }();
    return table;
}

const ButtonVtable& toggle_table(TIButton* button) {
    // 005B3770 (IRect), 005B3778 (primary).
    static const auto table = [button] {
        auto result = inherited_table(button);
        result[2] = reinterpret_cast<std::uintptr_t>(DeleteTIButtonToggle);
        result[3] = reinterpret_cast<std::uintptr_t>(UpdateTIButtonToggle);
        result[10] = reinterpret_cast<std::uintptr_t>(DrawTIButtonToggle);
        result[15] = reinterpret_cast<std::uintptr_t>(LoadTIButtonToggleLanguage);
        return result;
    }();
    return table;
}

struct ButtonImage {
    Bitmap bitmap{};

    ButtonImage(const char* filename, int x) {
        String name;
        ConstructString(&name, nullptr, filename);
        const auto rect = MakeNativeRect({x, 0, 11, 18});
        ConstructBitmap(&bitmap, nullptr, &name, &rect, 0);
        DestroyString(&name);
    }

    ~ButtonImage() { DestroyBitmap(&bitmap, nullptr); }
};

void initialize_mark(Bitmap& mark) {
    mark.rect = {BitmapVtable(), {}};
    mark.filename = {};
    mark.pixels = nullptr;
    mark.flags = 0;
    mark.remap = ::dk::palette_remaps;
    mark.remap_offset = 0;
}

void construct_tick_base(TIButton* button, const char* name, LayerEvent event, const NativeRect* bounds,
                         const char* title, InterfaceFont* normal, InterfaceFont* focus,
                          InterfaceFont* active, const std::array<const char*, 4>& sprite_names) {
    const ButtonImage checked_focus(sprite_names[0], 11);
    const ButtonImage checked(sprite_names[1], 0);
    const ButtonImage unchecked_focus(sprite_names[2], 33);
    const ButtonImage unchecked(sprite_names[3], 22);
    ConstructTIButton(button, nullptr, name, event, bounds, &unchecked.bitmap, &unchecked_focus.bitmap,
                      &checked.bitmap, &checked_focus.bitmap, title, normal, focus, active);
    auto& tick = tick_fields(button);
    tick.title = {};
    initialize_mark(tick.normal_mark);
    initialize_mark(tick.focus_mark);
    install_table(button, tick_table(button));
}

void initialize_tick_state(TIButton* button, const NativeRect& bounds, const NativeRect& inset,
                           bool checked) {
    auto& tick = tick_fields(button);
    tick.label_position = MakeNativePoint(add(bounds.coordinates.x, inset.coordinates.x),
                                         add(bounds.coordinates.y, inset.coordinates.y));
    button->state = checked;
    button->shown = checked;
    auto& flags = button->flags;
    flags = (flags & ~0x1000U) | (checked ? 0x1000U : 0U);
}

void copy_bitmap(Bitmap& destination, const Bitmap* source) {
    Bitmap result{};
    AssignBitmap(&destination, nullptr, &result, source);
    DestroyBitmap(&result, nullptr);
}

void copy_title(String& destination, const String* source) {
    String result;
    AssignStringObject(&destination, nullptr, &result, source);
    DestroyString(&result);
}

void assign_title(String& destination, const char* title) {
    String result;
    AssignString(&destination, nullptr, &result, title);
    DestroyString(&result);
}

TIButton* finish_toggle(TIButton* button, const String* on_title, const String* off_title,
                        int* value, int on, int off) {
    auto& toggle = toggle_fields(button);
    toggle.on_title = {};
    toggle.off_title = {};
    install_table(button, toggle_table(button));
    copy_title(toggle.on_title, on_title);
    copy_title(toggle.off_title, off_title);
    toggle.binding = {value, on, off};
    *value = off;
    return button;
}

void notify_change(TIButton* button, mm_instant_ui::Mouse* mouse) {
    if (const auto event = button->event) {
        event(reinterpret_cast<mm_instant_ui::Object*>(button), 0x0C, mouse);
    }
}

void localize_title(TIButton* button, String& title, const char* suffix) {
    if (!title.length) return;
    auto key = std::string(button->name.data);
    key += suffix;
    assign_title(title, MLString_KeyLookupPtrDef(key.c_str(), 1, title.data));
}

} // namespace

std::size_t TickButtonStorageSize() noexcept { return sizeof(TickButton); }
std::size_t ToggleButtonStorageSize() noexcept { return sizeof(ToggleButton); }

TIButton* ConstructTextTIButtonTick(TIButton* button, void*, const char* name,
                                              LayerEvent event, const NativeRect* bounds,
                                              const NativeRect* inset, const char* title,
                                              InterfaceFont* normal, InterfaceFont* focus,
                                              InterfaceFont* active, int* value, int pressed, int released) {
    construct_tick_base(button, name, event, bounds, original_data::str_00612F28, normal, focus, active,
        {original_data::str_00612F2C, original_data::str_00612F3C,
         original_data::str_00612F4C, original_data::str_00612F5C});
    auto& tick = tick_fields(button);
    initialize_tick_state(button, *bounds, *inset, *value != released);
    tick.binding = {value, pressed, released};
    assign_title(tick.title, title);
    return button;
}

TIButton* ConstructBitmapTIButtonTick(TIButton* button, void*, const char* name,
                                                LayerEvent event, const NativeRect* bounds,
                                                const NativeRect* inset, const Bitmap* normal_mark,
                                                const Bitmap* focus_mark, int* value, int pressed, int released) {
    construct_tick_base(button, name, event, bounds, nullptr, nullptr, nullptr, nullptr,
        {original_data::str_00612F6C, original_data::str_00612F7C,
         original_data::str_00612F8C, original_data::str_00612F9C});
    auto& tick = tick_fields(button);
    copy_bitmap(tick.normal_mark, normal_mark);
    copy_bitmap(tick.focus_mark, focus_mark);
    // The bitmap overload compares the old word at +0x140 before storing released.
    initialize_tick_state(button, *bounds, *inset, *value != tick.binding.released);
    tick.binding = {value, pressed, released};
    return button;
}

void DrawTIButtonTick(TIButton* button, void*, const NativeRect* clip) {
    DrawTIButton(button, nullptr, clip);
    const auto& tick = tick_fields(button);
    const bool focused = (button->flags & 0x400U) != 0;
    const auto& mark = focused ? tick.focus_mark : tick.normal_mark;
    // The native override calls the bitmap draw only for an empty descriptor.
    if (!mark.pixels && !(mark.flags & 2U)) DrawBitmapPoint(&mark, nullptr, &tick.label_position);
    if (!tick.title.length) return;

    const auto* font = focused ? button->focus_font : button->normal_font;
    Font_Width(tick.title.data, font->index); // The native draw discards the width.
    const int height = latin_font_mode() ? ::dk::font_slot_height(font->index) :
                                          alternate_font_height();
    const int y = add(tick.label_position.y, button->rect.coordinates.height / 2 - height / 2);
    const auto remap = reinterpret_cast<std::uintptr_t>(font->remap) + font->remap_offset;
    Font_XPrint(tick.label_position.x, y, tick.title.data, 0, font->index,
                reinterpret_cast<const std::uint8_t*>(remap), nullptr, Backbuf_GetBackbuffer());
}

void UpdateTIButtonTick(TIButton* button, void*, int event, mm_instant_ui::Mouse* mouse) {
    const auto& binding = tick_fields(button).binding;
    if (event == 0x11) *binding.value = binding.pressed;
    else if (event == 0x12) *binding.value = binding.released;
    notify_change(button, mouse);
}

void InitTIButtonTick(TIButton* button, void*) {
    auto& tick = tick_fields(button);
    using Init = void (*)(Bitmap*, void*);
    reinterpret_cast<Init>(tick.normal_mark.rect.vtable[2])(&tick.normal_mark, nullptr);
    reinterpret_cast<Init>(tick.focus_mark.rect.vtable[2])(&tick.focus_mark, nullptr);
    InitTIButton(button, nullptr);
}

const char* StatTIButtonTick(TIButton* button, void*) {
    const auto format = &std::sprintf;
    format(tick_status(), original_data::str_00612FBC,
           *tick_fields(button).binding.value ? original_data::str_00612FAC : original_data::str_00612FB4);
    return tick_status();
}

void LoadTIButtonTickLanguage(TIButton* button, void*) {
    localize_title(button, tick_fields(button).title, original_data::str_00612FC4);
    LoadTIButtonLanguage(button, nullptr);
}

TIButton* DeleteTIButtonTick(TIButton* button, void*, unsigned flags) {
    auto& tick = tick_fields(button);
    DestroyBitmap(&tick.focus_mark, nullptr);
    DestroyBitmap(&tick.normal_mark, nullptr);
    DestroyString(&tick.title);
    return DeleteTIButton(button, nullptr, flags);
}

TIButton* ConstructTextTIButtonToggle(TIButton* button, void*, const char* name,
                                                LayerEvent event, const NativeRect* rect,
                                                const String* on_title, const String* off_title,
                                                InterfaceFont* normal, InterfaceFont* focus,
                                                InterfaceFont* active, int* value, int on, int off) {
    ConstructTextTIButton(button, nullptr, name, event, rect, off_title->data, normal, focus, active);
    return finish_toggle(button, on_title, off_title, value, on, off);
}

TIButton* ConstructBitmapTIButtonToggle(TIButton* button, void*, const char* name,
                                                  LayerEvent event, const NativeRect* rect,
                                                  const Bitmap* normal, const Bitmap* normal_focus,
                                                  const Bitmap* active, const Bitmap* active_focus,
                                                  const String* on_title, const String* off_title,
                                                  InterfaceFont* normal_font, InterfaceFont* focus_font,
                                                  InterfaceFont* active_font, int* value, int on, int off) {
    ConstructTIButton(button, nullptr, name, event, rect, normal, normal_focus, active, active_focus,
                      off_title->data, normal_font, focus_font, active_font);
    return finish_toggle(button, on_title, off_title, value, on, off);
}

void UpdateTIButtonToggle(TIButton* button, void*, int event, mm_instant_ui::Mouse* mouse) {
    if (event != 0x12) return;
    const auto& binding = toggle_fields(button).binding;
    *binding.value = *binding.value == binding.released ? binding.pressed : binding.released;
    const auto* vtable = button->vtable;
    reinterpret_cast<decltype(&DrawTIButton)>(vtable[0x20 / 4])(button, nullptr, nullptr);
    notify_change(button, mouse);
}

void DrawTIButtonToggle(TIButton* button, void*, const NativeRect* clip) {
    const auto& toggle = toggle_fields(button);
    const bool on = *toggle.binding.value == toggle.binding.pressed;
    copy_title(button->title, on ? &toggle.on_title : &toggle.off_title);
    DrawTIButton(button, nullptr, clip);
}

void LoadTIButtonToggleLanguage(TIButton* button, void*) {
    auto& toggle = toggle_fields(button);
    localize_title(button, toggle.on_title, original_data::str_00612FE0);
    localize_title(button, toggle.off_title, original_data::str_00612FF0);
}

TIButton* DeleteTIButtonToggle(TIButton* button, void*, unsigned flags) {
    auto& toggle = toggle_fields(button);
    DestroyString(&toggle.off_title);
    DestroyString(&toggle.on_title);
    return DeleteTIButton(button, nullptr, flags);
}

} // namespace dk::mm_instant
