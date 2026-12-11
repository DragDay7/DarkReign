#include "menus/mm_instant_entry.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#include "menus/mm_anet.h"

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "render/font.h"
#include "render/graph.h"
#include "core/mlstring.h"
#include "menus/mm_asvr.h"
#include "menus/mm_inet.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdarg>
#include <cstring>

namespace dk::mm_instant {
namespace {


InterfaceFont* font(unsigned index) {
    return ::dk::mm_instant::active_menu.fonts[index];
}

bool latin_font() {
    return reinterpret_cast<unsigned&>(::dk::g_latin_fonts) != 0;
}

int plus(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int minus(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

template<class Fn> std::uintptr_t address(Fn fn) {
    return reinterpret_cast<std::uintptr_t>(fn);
}

template<class Fn> Fn slot(void* object, unsigned offset) {
    const auto* table = *static_cast<const std::uintptr_t* const*>(object);
    return reinterpret_cast<Fn>(table[offset / 4]);
}

template<LayerEvent Va>
int network_event(mm_instant_ui::Object* object, int event, mm_instant_ui::Mouse* mouse) {
    // These callbacks are retained as distinct addresses but are outside solo
    // startup. Resolve only on dispatch, not while constructing the page.
    return Va(object, event, mouse);
}

void attach(Layer* parent, void* child) {
    mm_instant_ui::object_add(reinterpret_cast<mm_instant_ui::Object*>(parent), nullptr,
                             static_cast<mm_instant_ui::Object*>(child));
}

void disable(void* object) {
    slot<void (*)(void*, void*)>(object, 8)(object, nullptr);
}

void press_offset(int y) {
    const ButtonPoint point{MakeNativePoint(0, 0).vtable, 0, y};
    SetTIButtonPressOffset(&point, nullptr);
}

struct StringArgument {
    String value{};
    explicit StringArgument(const char* string) { ConstructString(&value, nullptr, string); }
    ~StringArgument() { DestroyString(&value); }
};

struct BitmapArgument {
    StringArgument file;
    Bitmap value{};
    BitmapArgument(const char* asset, LayerRect source) : file(asset) {
        const auto rect = MakeNativeRect(source);
        ConstructBitmap(&value, nullptr, &file.value, &rect, 0);
    }
    ~BitmapArgument() { DestroyBitmap(&value, nullptr); }
};

using Assets = std::array<const char*, 4>;
using Regions = std::array<LayerRect, 4>;

constexpr Regions sheet(int width, int height) {
    return {{{2 * width, 0, width, height}, {2 * width, 0, width, height},
             {width, 0, width, height}, {0, 0, width, height}}};
}

constexpr Regions repeated(LayerRect source) {
    return {source, source, source, source};
}

struct BitmapSet {
    BitmapArgument active_focus, active, focus, normal;
    BitmapSet(const Assets& assets, const Regions& regions)
        : active_focus(assets[0], regions[0]), active(assets[1], regions[1]),
          focus(assets[2], regions[2]), normal(assets[3], regions[3]) {}
};

Layer* page(Layer* root, Layer*& published, const char* name, const char* asset,
            LayerRect bounds = {}, LayerRect source = {0, 0, 640, 480}) {
    auto* object = ConstructBitmapLayer(AllocateObject(sizeof(BitmapLayer)), name, asset, source, bounds);
    published = object;
    attach(root, object);
    object->flags &= ~0x2000U;
    return object;
}

void label(Layer* parent, const char* name, const char* title, LayerRect bounds,
           unsigned font_index, int alignment, StaticLabel** publish = nullptr) {
    auto* storage = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    const auto rect = MakeNativeRect(bounds);
    auto* object = ConstructStaticLabel(storage, nullptr, name, nullptr, &rect, title,
                                        font(font_index), alignment);
    if (publish) *publish = object;
    attach(parent, object);
}

TIButton* button(const char* name, const char* title, LayerEvent event, LayerRect rect,
                 const Assets& assets, const Regions& regions) {
    auto* storage = static_cast<TIButton*>(AllocateObject(ti_button_size));
    const BitmapSet bitmaps(assets, regions);
    const auto bounds = MakeNativeRect(rect);
    return ConstructTIButton(storage, nullptr, name, event, &bounds, &bitmaps.normal.value,
                             &bitmaps.focus.value, &bitmaps.active.value, &bitmaps.active_focus.value,
                             title, title ? font(6) : nullptr, title ? font(7) : nullptr,
                             title ? font(8) : nullptr);
}

void menu_button(Layer* parent, const char* name, const char* title, LayerEvent event,
                 int x, int y, const Assets& asset) {
    attach(parent, button(name, title, event, {x, y, 110, 32}, asset, sheet(110, 32)));
}

void backdrop_button(Layer* parent, const char* name, const char* title, LayerEvent event,
                     LayerRect bounds, const Assets& asset) {
    attach(parent, button(name, title, event, bounds, asset, repeated(bounds)));
}

Layer* scroller(Layer* parent, Layer*& published, const char* name, const char* asset,
                LayerRect bounds, LayerRect source, int width, int height) {
    auto* storage = static_cast<Layer*>(AllocateObject(ti_scrollbox_size));
    auto* box = [&] {
        const BitmapArgument bitmap(asset, source);
        const auto rect = MakeNativeRect(bounds);
        const ButtonPoint cell{MakeNativePoint(0, 0).vtable, width, height};
        return ConstructTIScrollBox(storage, nullptr, name, nullptr, &bitmap.value, &rect, &cell, 1);
    }();
    attach(parent, box);
    published = box;
    return box;
}

Layer* slider(Layer* box, const char* name, LayerRect bounds) {
    auto* storage = static_cast<Layer*>(AllocateObject(slider_size));
    const auto rect = MakeNativeRect(bounds);
    auto* object = ConstructTISlider(storage, nullptr, name, nullptr, &rect, 1,
                                     nullptr, nullptr, nullptr, nullptr);
    ScrollBoxAddVerticalSlider(box, nullptr, object);
    return object;
}

void arrows(Layer* control, const char* up_name, const Assets& up_file,
            const char* down_name, const Assets& down_file) {
    SliderAddDecreaseButton(control, nullptr, button(up_name, 0, nullptr, {}, up_file, sheet(16, 16)));
    SliderAddIncreaseButton(control, nullptr, button(down_name, 0, nullptr, {}, down_file, sheet(16, 16)));
}

void assign(String& destination, const char* value) {
    String temporary;
    AssignString(&destination, nullptr, &temporary, value);
    DestroyString(&temporary);
}

void copy(String& destination, const String& value) {
    String temporary;
    AssignStringObject(&destination, nullptr, &temporary, &value);
    DestroyString(&temporary);
}

// 005A0620 with size argument 4, as used by the address book.
void format_placeholder(String& destination, const char* format, ...) {
    auto* buffer = static_cast<char*>(AllocateObject(5));
    std::va_list arguments;
    va_start(arguments, format);
    destination.length = static_cast<unsigned>(std::vsprintf(buffer, format, arguments));
    va_end(arguments);
    const auto quantum = ::dk::g_string_allocation_quantum;
    const auto capacity = ((destination.length + quantum + 1U) / quantum) * quantum;
    if (destination.capacity < capacity) {
        destination.capacity = capacity;
        if (destination.data) DeleteObject(destination.data);
        destination.data = static_cast<char*>(AllocateObject(capacity));
    }
    std::memcpy(destination.data, buffer, destination.length + 1U);
    DeleteObject(buffer);
}

void edit(Layer* parent, Edit*& published, const char* name, LayerEvent event, LayerRect bounds,
          int inset_y, String* value, int capacity, bool disabled) {
    auto* storage = static_cast<Edit*>(AllocateObject(edit_size));
    const auto rect = MakeNativeRect(bounds);
    const auto point = MakeNativePoint(5, inset_y);
    auto* object = ConstructEditString(storage, nullptr, name, event, &rect, &point, 0,
                                      value, 0x4FFFU, 0, capacity, 15, font(4));
    published = object;
    attach(parent, object);
    if (disabled) disable(object);
}

} // namespace

TILE_BITMAP* backbuffer() {
    return ::dk::Backbuf_GetBackbuffer();
}

void print(InterfaceFont* style, const char* value, int x, int y, const GRAPH_CLIP_RECT& clip) {
    auto* destination = backbuffer();
    ::dk::Font_XPrint(
        x, y, value, 0, style->index, style->remap + style->remap_offset, &clip, destination);
}

void internet_row_draw(InternetRow* row, void*, const NativePoint* point,
                                 const NativeRect* bounds, int state) {
    const auto& clip = bounds->coordinates;
    const auto& dimensions = row->base.rect.coordinates;
    const int x = row->x = plus(clip.x, point->x);
    const int y = row->y = plus(clip.y, point->y);
    if (state & 3) {
        const int left = std::max(x, clip.x);
        const int top = std::max(y, clip.y);
        const int right = plus(x, minus(std::min(dimensions.width, minus(clip.width, point->x)), 1));
        const int bottom = plus(y, minus(std::min(dimensions.height, minus(clip.height, point->y)), 1));
        const auto* colors = ::dk::interface_frame_palette;
        ::dk::Graph_BmpFilledBox(
            backbuffer(), nullptr, nullptr, left, top, plus(minus(right, left), 1), plus(minus(bottom, top), 1),
            colors[state & 2 ? 0 : 3]);
    }
    const GRAPH_CLIP_RECT graph_clip{clip.x, clip.y, clip.width, clip.height};
    print(row->font, row->name.data, plus(x, 2), plus(y, 1), graph_clip);
    print(row->font, row->ip.data, plus(x, 280), plus(y, 1), graph_clip);
}

InternetRow* internet_row_delete(InternetRow* row, void*, unsigned flags) {
    DestroyString(&row->ip);
    DestroyString(&row->name);
    if (flags & 1U) DeleteObject(row);
    return row;
}

void internet_row_init(InternetRow*, void*) {} // 0054E970
int internet_row_height(InternetRow*, void*) { return 16; }
int internet_row_width(InternetRow*, void*) { return 552; }
void internet_row_select(InternetRow*, void*, const NativePoint*, int) {} // 0054EAA0
const char* internet_row_tip(InternetRow*, void*) { return original_data::str_005FE548; }

int internet_row_less(const InternetRow* row, void*, const InternetRow* other) {
    const auto& a = other->name;
    const auto& b = row->name;
    if (!a.data) return b.data != nullptr;
    if (!b.data) return 0;
    const int prefix = ::_strnicmp(a.data, b.data, std::min(a.length, b.length));
    return prefix < 0 || (prefix == 0 && a.length < b.length);
}

InternetRow* ConstructInternetRow(InternetRow* row, void*, InterfaceFont* style,
                                             String name, String ip) {
    static const std::array table{
        address(LoadRect), address(SaveRect), address(internet_row_delete), address(internet_row_init),
        address(internet_row_draw), address(internet_row_height), address(internet_row_width),
        address(internet_row_select), address(internet_row_tip), address(internet_row_less),
    };
    row->base.vtable = table.data() + 2;
    row->base.next = row->base.previous = nullptr;
    row->base.rect.vtable = table.data();
    row->base.rect.coordinates.width = 552;
    row->base.rect.coordinates.height = 16;
    row->base.flags = (row->base.flags & ~3U) | 4U;
    row->font = style;
    row->name = row->ip = {};
    copy(row->name, name);
    copy(row->ip, ip);
    row->x = row->y = 0;
    DestroyString(&name);
    DestroyString(&ip);
    return row;
}

void PopulateInternetRoster() {
    auto* box = ::dk::mm_instant::transport_pages.internet_contacts;
    slot<decltype(&ScrollBoxClear)>(box, 0x60)(box, nullptr);
    for (auto* contact = internet_address_book; contact; contact = contact->next) {
        auto* row = static_cast<InternetRow*>(AllocateObject(sizeof(InternetRow)));
        if (row) {
            String name{}, ip{};
            ConstructString(&ip, nullptr, contact->address);
            ConstructString(&name, nullptr, contact->name);
            ConstructInternetRow(row, nullptr, font(4), name, ip);
        }
        slot<decltype(&ScrollBoxInsertItem)>(box, 0x50)(box, nullptr, row ? &row->base : nullptr);
    }
    internet_editing_contact = nullptr;
    slot<decltype(&ScrollBoxSetSelectedIndex)>(box, 0x44)(box, nullptr, -1);
    reinterpret_cast<ScrollBox*>(box)->state |= 1U;
    box->flags |= 0x200U;
    slot<decltype(&ScrollBoxRefresh)>(box, 0x5C)(box, nullptr);
}

namespace {

struct PublicToggle {
    TIButton base;
    int* value;
    int private_value;
    int public_value;
    String private_title;
    String public_title;
};

PublicToggle& toggle(TIButton* button_object) {
    return *reinterpret_cast<PublicToggle*>(button_object);
}

TIButton* delete_toggle(TIButton* button_object, void*, unsigned flags) {
    auto& object = toggle(button_object);
    DestroyString(&object.public_title);
    DestroyString(&object.private_title);
    return DeleteTIButton(button_object, nullptr, flags);
}

void toggle_event(TIButton* button_object, void*, int event, mm_instant_ui::Mouse* mouse) {
    if (event != 0x12) return;
    auto& object = toggle(button_object);
    *object.value = *object.value == object.public_value ? object.private_value : object.public_value;
    slot<decltype(&DrawTIButton)>(button_object, 0x20)(button_object, nullptr, nullptr);
    if (const auto callback = button_object->event)
        callback(reinterpret_cast<mm_instant_ui::Object*>(button_object), 0xC, mouse);
}

void draw_toggle(TIButton* button_object, void*, const NativeRect* clip) {
    const auto& object = toggle(button_object);
    copy(button_object->title,
         *object.value == object.private_value ? object.private_title : object.public_title);
    DrawTIButton(button_object, nullptr, clip);
}

void localize_toggle(TIButton* button_object, void*) {
    auto& object = toggle(button_object);
    const auto* name = button_object->name.data;
    const auto localize = [name](String& title, const char* suffix) {
        if (!title.length) return;
        char key[0x58];
        const auto length = std::strlen(name);
        const auto* ending = suffix;
        std::memcpy(key, name, length);
        std::memcpy(key + length, ending, std::strlen(ending) + 1U);
        assign(title, ::dk::MLString_KeyLookupPtrDef(key, 1, title.data));
    };
    localize(object.private_title, original_data::str_00612FE0);
    localize(object.public_title, original_data::str_00612FF0);
}

void add_public_toggle(Layer* parent) {
    auto* storage = static_cast<TIButton*>(AllocateObject(sizeof(PublicToggle)));
    auto* button_object = [&] {
        const StringArgument public_title(original_data::str_00609548);
        const StringArgument private_title(original_data::str_00609550);
        constexpr LayerRect bounds{249, 368, 57, 16};
        const BitmapSet bitmaps(Assets{original_data::str_00609558, original_data::str_00609564, original_data::str_00609570, original_data::str_0060957C}, repeated(bounds));
        const auto rect = MakeNativeRect(bounds);
        auto* result = ConstructTIButton(storage, nullptr, original_data::str_00609588, nullptr, &rect,
                                         &bitmaps.normal.value, &bitmaps.focus.value, &bitmaps.active.value,
                                         &bitmaps.active_focus.value, public_title.value.data,
                                         font(6), font(7), font(8));
        const auto* base = result->vtable;
        static const auto table = [base] {
            std::array<std::uintptr_t, 17> value;
            std::copy_n(base - 2, value.size(), value.data());
            value[2] = address(delete_toggle);
            value[3] = address(toggle_event);
            value[10] = address(draw_toggle);
            value[15] = address(localize_toggle);
            return value;
        }();
        result->vtable = table.data() + 2;
        result->rect.vtable = table.data();
        auto& object = toggle(result);
        object.private_title = object.public_title = {};
        copy(object.private_title, private_title.value);
        copy(object.public_title, public_title.value);
        object.value = &internet_private_message;
        object.private_value = 1;
        object.public_value = 0;
        *object.value = 0;
        return result;
    }();
    attach(parent, button_object);
}

} // namespace

// 0054EB49, after the entry path creates both edit strings.
void CompleteInternetPageInit(Layer* backdrop) {
    auto* parent = page(backdrop, ::dk::mm_instant::transport_pages.internet_contact_page, original_data::str_006086BC, original_data::str_006086B0);
    label(parent, original_data::str_006086EC, original_data::str_006086D0, {160, 0, 320, 20}, 0, 1);
    const int y = latin_font() ? 41 : 44;
    label(parent, original_data::str_00608700, original_data::str_006086F8, {35, y, 100, 20}, 1, 0);
    label(parent, original_data::str_00608718, original_data::str_0060870C, {313, y, 100, 20}, 1, 0);
    label(parent, original_data::str_00608730, original_data::str_00608720, {260, 275, 115, 16}, 4, 1);
    label(parent, original_data::str_00608754, original_data::str_0060873C, {232, 317, 177, 18}, 4, 1);
    label(parent, original_data::str_00608780, original_data::str_00608760, {157, 220, 326, 19}, 4, 1);
    constexpr LayerRect list{33, 62, 552, 154};
    auto* box = scroller(parent, ::dk::mm_instant::transport_pages.internet_contacts, original_data::str_0060879C, original_data::str_00608790, list, list, 552, 12);
    reinterpret_cast<ScrollBox*>(box)->state |= 0x100U;
    arrows(slider(box, original_data::str_006087AC, {586, 62, 15, 154}), original_data::str_006087DC, {original_data::str_006087BC, original_data::str_006087C4, original_data::str_006087CC, original_data::str_006087D4}, original_data::str_00608810, {original_data::str_006087E0, original_data::str_006087EC, original_data::str_006087F8, original_data::str_00608804});
    backdrop_button(parent, original_data::str_00608850, original_data::str_00608814, MM_internet_add, {152, 246, 101, 25}, {original_data::str_00608820, original_data::str_0060882C, original_data::str_00608838, original_data::str_00608844});
    backdrop_button(parent, original_data::str_0060889C, original_data::str_00608860, MM_internet_edit, {270, 246, 103, 25}, {original_data::str_0060886C, original_data::str_00608878, original_data::str_00608884, original_data::str_00608890});
    backdrop_button(parent, original_data::str_006088EC, original_data::str_006088AC, MM_internet_delete, {389, 246, 100, 25}, {original_data::str_006088BC, original_data::str_006088C8, original_data::str_006088D4, original_data::str_006088E0});
    backdrop_button(parent, original_data::str_00608938, original_data::str_00608900, MM_internet_accept, {202, 366, 114, 15}, {original_data::str_00608908, original_data::str_00608914, original_data::str_00608920, original_data::str_0060892C});
    backdrop_button(parent, original_data::str_0060897C, original_data::str_00608944, MM_internet_cancel, {321, 366, 114, 15}, {original_data::str_0060894C, original_data::str_00608958, original_data::str_00608964, original_data::str_00608970});
    format_placeholder(*::dk::mm_instant::internet_contact_name, original_data::str_00608988);
    edit(parent, ::dk::mm_instant::transport_pages.internet_contact_name, original_data::str_0060898C, nullptr, {178, 295, 283, 18}, 3, internet_contact_name, 20, true);
    format_placeholder(*::dk::mm_instant::internet_contact_address, original_data::str_0060899C);
    edit(parent, ::dk::mm_instant::transport_pages.internet_contact_address, original_data::str_006089A0, nullptr, {178, 339, 283, 18}, 3, internet_contact_address, 20, true);
    press_offset(1);
    menu_button(parent, original_data::str_006089F0, original_data::str_006089B0, MM_internet_back, 27, 414, {original_data::str_006089C0, original_data::str_006089CC, original_data::str_006089D8, original_data::str_006089E4});
    menu_button(parent, original_data::str_00608A38, original_data::str_006089FC, MM_internet_main, 140, 414, {original_data::str_00608A08, original_data::str_00608A14, original_data::str_00608A20, original_data::str_00608A2C});
    menu_button(parent, original_data::str_00608A80, original_data::str_00608A44, MM_internet_create, 393, 414, {original_data::str_00608A50, original_data::str_00608A5C, original_data::str_00608A68, original_data::str_00608A74});
    menu_button(parent, original_data::str_00608AC8, original_data::str_00608A8C, MM_internet_join, 506, 414, {original_data::str_00608A98, original_data::str_00608AA4, original_data::str_00608AB0, original_data::str_00608ABC});
    press_offset(0);
    PopulateInternetRoster();
}

// 00556389, after the entry path creates the lobby input string.
void CompleteActivNetPageInit(Layer* backdrop) {
    auto* parent = page(backdrop, ::dk::mm_instant::transport_pages.online_page, original_data::str_006090B0, original_data::str_006090A4);
    label(parent, original_data::str_006090D8, original_data::str_006090C4, {160, 0, 320, 20}, 0, 1);
    const int dy = latin_font() ? 0 : 6;
    label(parent, original_data::str_006090F8, original_data::str_006090E8, {32, 27 + dy, 100, 16}, 1, 0);
    label(parent, original_data::str_00609118, original_data::str_00609108, {256, 61 + dy, 100, 16}, 1, 0);
    label(parent, original_data::str_00609138, original_data::str_00609128, {473, 27 + dy, 100, 16}, 1, 0);
    label(parent, original_data::str_00609160, original_data::str_0060914C, {256, 223 + dy, 140, 16}, 1, 0, &::dk::mm_instant::transport_pages.online_room_label);
    menu_button(parent, original_data::str_006091B4, original_data::str_00609174, network_event<&::dk::mm_instant::anet_page::MM_anet_back>, 70, 447, {original_data::str_00609184, original_data::str_00609190, original_data::str_0060919C, original_data::str_006091A8});
    menu_button(parent, original_data::str_00609200, original_data::str_006091C4, network_event<&::dk::mm_instant::anet_page::MM_anet_main>, 183, 447, {original_data::str_006091D0, original_data::str_006091DC, original_data::str_006091E8, original_data::str_006091F4});
    menu_button(parent, original_data::str_0060924C, original_data::str_00609210, network_event<&::dk::mm_instant::anet_page::MM_anet_room_create>, 393, 414, {original_data::str_0060921C, original_data::str_00609228, original_data::str_00609234, original_data::str_00609240});
    menu_button(parent, original_data::str_0060929C, original_data::str_00609260, network_event<&::dk::mm_instant::anet_page::MM_anet_room_join>, 506, 414, {original_data::str_0060926C, original_data::str_00609278, original_data::str_00609284, original_data::str_00609290});
    menu_button(parent, original_data::str_006092EC, original_data::str_006092B0, network_event<&::dk::mm_instant::anet_page::MM_anet_game_create>, 27, 414, {original_data::str_006092BC, original_data::str_006092C8, original_data::str_006092D4, original_data::str_006092E0});
    menu_button(parent, original_data::str_0060933C, original_data::str_00609300, network_event<&::dk::mm_instant::anet_page::MM_anet_game_join>, 140, 414, {original_data::str_0060930C, original_data::str_00609318, original_data::str_00609324, original_data::str_00609330});
    menu_button(parent, original_data::str_00609390, original_data::str_00609350, network_event<&::dk::mm_instant::anet_page::MM_anet_change_server>, 440, 447, {original_data::str_00609360, original_data::str_0060936C, original_data::str_00609378, original_data::str_00609384});
    constexpr LayerRect games{28, 49, 184, 334};
    auto* game_list = scroller(parent, ::dk::mm_instant::transport_pages.online_games, original_data::str_006093AC, original_data::str_006093A0, games, games, 184, 16);
    reinterpret_cast<ScrollBox*>(game_list)->state |= 0x100U;
    arrows(slider(game_list, original_data::str_006093C0, {213, 49, 15, 334}), original_data::str_006093F4, {original_data::str_006093D4, original_data::str_006093DC, original_data::str_006093E4, original_data::str_006093EC}, original_data::str_00609428, {original_data::str_006093F8, original_data::str_00609404, original_data::str_00609410, original_data::str_0060941C});
    constexpr LayerRect rooms{252, 84, 178, 126};
    auto* room_list = scroller(parent, ::dk::mm_instant::transport_pages.online_rooms, original_data::str_00609438, original_data::str_0060942C, rooms, rooms, 178, 16);
    reinterpret_cast<ScrollBox*>(room_list)->state |= 0x100U;
    arrows(slider(room_list, original_data::str_0060944C, {431, 84, 15, 126}), original_data::str_00609480, {original_data::str_00609460, original_data::str_00609468, original_data::str_00609470, original_data::str_00609478}, original_data::str_006094B4, {original_data::str_00609484, original_data::str_00609490, original_data::str_0060949C, original_data::str_006094A8});
    // The player list samples the rooms rectangle in the backdrop bitmap.
    auto* player_list = scroller(parent, ::dk::mm_instant::transport_pages.online_players, original_data::str_006094C4, original_data::str_006094B8, {468, 51, 124, 158}, rooms, 124, 16);
    reinterpret_cast<ScrollBox*>(player_list)->state |= 0x100U;
    arrows(slider(player_list, original_data::str_006094D8, {593, 51, 15, 158}), original_data::str_00609510, {original_data::str_006094F0, original_data::str_006094F8, original_data::str_00609500, original_data::str_00609508}, original_data::str_00609544, {original_data::str_00609514, original_data::str_00609520, original_data::str_0060952C, original_data::str_00609538});
    add_public_toggle(parent);
    assign(*::dk::mm_instant::internet_message_text, original_data::str_0060959C);
    edit(parent, ::dk::mm_instant::transport_pages.online_message_entry, original_data::str_006095A0, network_event<&::dk::mm_instant::anet_page::MM_anet_send_message>, {313, 366, 295, 19}, 2, internet_message_text, 160, false);
    constexpr LayerRect messages{249, 247, 344, 112};
    auto* message_list = scroller(parent, ::dk::mm_instant::transport_pages.online_messages, original_data::str_006095C4, original_data::str_006095B8, messages, messages, 344, 16);
    auto* bar = slider(message_list, original_data::str_006095D8, {594, 247, 15, 112});
    auto& message_box = *reinterpret_cast<ScrollBox*>(message_list);
    message_box.limit = 50;
    message_box.state = (message_box.state & ~0x20U) | 0x110U;
    arrows(bar, original_data::str_00609610, {original_data::str_006095F0, original_data::str_006095F8, original_data::str_00609600, original_data::str_00609608}, original_data::str_00609644, {original_data::str_00609614, original_data::str_00609620, original_data::str_0060962C, original_data::str_00609638});
}

// 00575BF0.
void InitActivNetServerPage(Layer* backdrop) {
    auto* parent = page(backdrop, ::dk::mm_instant::transport_pages.server_page, original_data::str_0060BD6C, original_data::str_0060BD60);
    label(parent, original_data::str_0060BD94, original_data::str_0060BD80, {160, 0, 320, 20}, 0, 1);
    label(parent, original_data::str_0060BDB0, original_data::str_0060BDA0, {158, latin_font() ? 47 : 53, 130, 31}, 1, 0);
    label(parent, original_data::str_0060BDCC, original_data::str_0060BDC8, {276, 50, 200, 15}, 4, 0, &::dk::mm_instant::transport_pages.server_label);
    label(parent, original_data::str_0060BDF0, original_data::str_0060BDE0, {150, 81, 198, 20}, 1, 1);
    label(parent, original_data::str_0060BE04, original_data::str_0060BDFC, {348, 81, 80, 20}, 1, 1);
    label(parent, original_data::str_0060BE18, original_data::str_0060BE10, {428, 81, 80, 20}, 1, 1);
    constexpr LayerRect list{148, 102, 359, 261};
    auto* box = scroller(parent, ::dk::mm_instant::transport_pages.server_list, original_data::str_0060BE30, original_data::str_0060BE24, list, list, 360, 16);
    reinterpret_cast<ScrollBox*>(box)->state |= 0x100U;
    arrows(slider(box, original_data::str_0060BE40, {508, 102, 15, 261}), original_data::str_0060BE70, {original_data::str_0060BE50, original_data::str_0060BE58, original_data::str_0060BE60, original_data::str_0060BE68}, original_data::str_0060BEA4, {original_data::str_0060BE74, original_data::str_0060BE80, original_data::str_0060BE8C, original_data::str_0060BE98});
    press_offset(1);
    menu_button(parent, original_data::str_0060BEE8, original_data::str_0060BEA8, MM_anetsvr_back, 27, 414, {original_data::str_0060BEB8, original_data::str_0060BEC4, original_data::str_0060BED0, original_data::str_0060BEDC});
    menu_button(parent, original_data::str_0060BF30, original_data::str_0060BEF4, MM_anetsvr_main, 140, 414, {original_data::str_0060BF00, original_data::str_0060BF0C, original_data::str_0060BF18, original_data::str_0060BF24});
    menu_button(parent, original_data::str_0060BF74, original_data::str_0060BF3C, MM_anetsvr_connect, 266, 410, {original_data::str_0060BF44, original_data::str_0060BF50, original_data::str_0060BF5C, original_data::str_0060BF68});
    press_offset(0);
}

} // namespace dk::mm_instant
