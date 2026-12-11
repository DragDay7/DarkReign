#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_entry.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstring>

#include "render/backbuf.h"
#include "platform/dk_platform.h"
#include "render/font.h"
#include "render/graph.h"
#include "net/net_slot.h"
#include "core/tlog.h"

#include <algorithm>
#include <array>
#include <bit>

namespace dk::mm_instant {

namespace {


int add(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) + static_cast<unsigned>(b));
}

int subtract(int a, int b) {
    return std::bit_cast<int>(static_cast<unsigned>(a) - static_cast<unsigned>(b));
}

template<class Fn> std::uintptr_t address(Fn fn) {
    return reinterpret_cast<std::uintptr_t>(fn);
}

void bitmap_row_select(ScrollBitmapObject*, void*, const NativePoint*, int) {} // 004EC400
const char* bitmap_row_tip(ScrollBitmapObject*, void*) {
    return original_data::str_005FE548;
}
int bitmap_row_compare(const ScrollBitmapObject*, void*, const ScrollBitmapObject*) {
    return 0;
}
void bitmap_row_display(ScrollBitmapObject*, void*, const void*, const NativeRect*) {} // 005076D0
void bitmap_row_paint(ScrollBitmapObject*, void*, const void*) {} // 005076C0

const std::uintptr_t* bitmap_row_table() {
    // IRect secondary slots precede the TIScrollObject table at 005B3548.
    static const std::array table{
        address(LoadRect), address(SaveRect), address(DeleteScrollBitmapObject),
        address(InitializeScrollBitmapObject), address(DrawScrollBitmapObject),
        address(ScrollBitmapObjectHeight), address(ScrollBitmapObjectWidth), address(bitmap_row_select),
        address(bitmap_row_tip), address(bitmap_row_compare), address(bitmap_row_paint),
        address(bitmap_row_display),
    };
    return table.data() + 2;
}

int font_width(const InterfaceFont* font, const char* string) {
    return ::dk::Font_Width(string, font->index);
}

int font_height(const InterfaceFont* font) {
    return reinterpret_cast<unsigned&>(::dk::g_latin_fonts) ? ::dk::font_slot_height(font->index)
                                       : ::dk::japanese_font_height_word();
}

TILE_BITMAP* backbuffer() {
    return ::dk::Backbuf_GetBackbuffer();
}

struct RowBounds {
    int origin_x, origin_y;
    int left, top, right, bottom;
};

RowBounds row_bounds(const ScrollText& text, const NativePoint& offset, const NativeRect& clip) {
    const auto& clip_rect = clip.coordinates;
    const auto x = add(clip_rect.x, offset.x);
    const auto y = add(clip_rect.y, offset.y);
    return {x, y, std::max(x, clip_rect.x), std::max(y, clip_rect.y),
            add(x, subtract(clip_rect.width, offset.x)),
            add(y, std::min(text.rect.coordinates.height, subtract(clip_rect.height, offset.y)))};
}

void paint_row(const ScrollText& text, const RowBounds& row, unsigned flags, int highlight_colour) {
    if ((flags & 4) || row.left >= row.right || row.top >= row.bottom) return;
    const auto* colours = ::dk::interface_frame_palette;
    const int colour = (text.style & 1) ? colours[flags & 2 ? 0 : flags & 1 ? highlight_colour : 4] : colours[4];
    ::dk::Graph_BmpFilledBox(backbuffer(), nullptr, nullptr, row.left, row.top,
                                                        add(subtract(row.right, row.left), 1),
                                                        add(subtract(row.bottom, row.top), 1), colour);
}

void print_row(const ScrollText& text, const InterfaceFont* font, int x, int y, const NativeRect& clip) {
    const auto& rect = clip.coordinates;
    const GRAPH_CLIP_RECT bounds{rect.x, rect.y, rect.width, rect.height};
    const auto colours = reinterpret_cast<std::uintptr_t>(text.remap.table) + text.remap.offset;
    ::dk::Font_XPrint(x, y, text.text.data, 0, font->index,
                                               reinterpret_cast<const std::uint8_t*>(colours), &bounds, backbuffer());
}

void draw_text(ScrollText* text, void*, const NativePoint* offset, const NativeRect* clip, unsigned flags) {
    const auto row = row_bounds(*text, *offset, *clip);
    paint_row(*text, row, flags, 3);
    print_row(*text, text->font, row.origin_x, row.origin_y, *clip);
}

void draw_drop_text(ScrollDropText* drop, void*, const NativePoint* offset, const NativeRect* clip,
                                unsigned flags) {
    const auto& text = drop->text;
    const auto row = row_bounds(text, *offset, *clip);
    paint_row(text, row, flags, 1);
    const auto* font = !(flags & 4) || ((flags & 3) == 1) ? drop->highlight :
                       flags & 2 ? drop->selected : text.font;
    int x;
    switch (drop->alignment) {
    case 0: x = row.left; break;
    case 1: x = add(row.left, subtract(row.right, row.left) / 2 - font_width(font, text.text.data) / 2); break;
    case 2: x = subtract(row.right, font_width(font, text.text.data)); break;
    default: return;
    }
    print_row(text, font, x, row.origin_y, *clip);
}

void base_init(ScrollText*, void*) {}
void base_event(ScrollText*, void*, const NativePoint*, int) {}
const char* empty_tooltip(ScrollText*, void*) {
    return original_data::str_005FE548;
}
int display_height(ScrollText* text, void*) {
    return add(font_height(text->font), reinterpret_cast<unsigned&>(::dk::g_latin_fonts) == 0);
}
int display_width(ScrollText* text, void*) {
    return font_width(text->font, text->text.data);
}
int compare_items(const ScrollText* text, void*, const ScrollText* other) {
    const auto& first = other->text;
    const auto& second = text->text;
    if (!first.data || !second.data) return !first.data && second.data;
    const auto compared = ::_strnicmp(first.data, second.data, std::min(first.length, second.length));
    return compared < 0 || (compared == 0 && first.length < second.length);
}
void set_font(ScrollText* text, void*, InterfaceFont* font) { text->font = font; }
void set_drop_fonts(ScrollDropText* drop, void*, InterfaceFont* font) {
    drop->text.font = drop->highlight = drop->selected = font;
}
void drop_event(ScrollDropText* drop, void*, const NativePoint*, int event) {
    if (event == 4 && drop->value) *drop->value = drop->selection;
}
ScrollText* delete_text(ScrollText* text, void*, unsigned flags) {
    DestroyString(&text->text);
    if (flags & 1) DeleteObject(text);
    return text;
}

const auto& scroll_text_table() {
    static const std::array table{
        address(LoadRect), address(SaveRect), address(delete_text), address(base_init), address(draw_text),
        address(display_height), address(display_width), address(base_event), address(empty_tooltip),
        address(compare_items), address(set_font),
    };
    return table;
}

const auto& scroll_drop_text_table() {
    static const std::array table{
        address(LoadRect), address(SaveRect), address(delete_text), address(base_init), address(draw_drop_text),
        address(display_height), address(display_width), address(drop_event), address(empty_tooltip),
        address(compare_items), address(set_drop_fonts),
    };
    return table;
}

int compare_rules(const ScrollText* text, void*, const ScrollText* other) {
    const auto priority = [](const ScrollText* row) {
        return reinterpret_cast<const ChatRuleRow*>(row)->priority;
    };
    return priority(other) < priority(text);
}

ChatPlayerRow* delete_chat_player(ChatPlayerRow* row, void*, unsigned flags) {
    for (unsigned i = 3; i != 0; --i) DestroyBitmap(&row->clearance[i - 1], nullptr);
    for (unsigned i = 4; i != 0; --i) DestroyBitmap(&row->ping[i - 1], nullptr);
    delete_text(&row->base.text, nullptr, 0);
    if (flags & 1U) DeleteObject(row);
    return row;
}

void initialize_chat_player(ChatPlayerRow* row, void*) {
    for (auto& bitmap : row->ping) InitializeBitmap(&bitmap, nullptr);
    for (auto& bitmap : row->clearance) InitializeBitmap(&bitmap, nullptr);
}

void draw_chat_player(ChatPlayerRow* row, void*, const NativePoint* offset, const NativeRect* clip, int flags) {
    draw_drop_text(&row->base, nullptr, offset, clip, flags);
    if (::dk::g_instant_action)
        return;
    const auto bounds = row_bounds(row->base.text, *offset, *clip);
    if (row->latency && *row->latency) {
        DrawBitmapClipped(&row->ping[0], nullptr, bounds.left + 146, bounds.origin_y, clip);
        const auto latency = *row->latency;
        const int band = latency < 500 ? 1 : latency < 1000 ? 2 : 3;
        DrawBitmapClipped(&row->ping[band], nullptr, bounds.left + 162 - 5 * band, bounds.origin_y + 5, clip);
    }
    if (!::dk::NET_SLOT_valid(row->slot))
        return;
    const auto clearance = ::dk::NET_SLOT_get_clearance(row->slot);
    if (clearance < 3) {
        DrawBitmapClipped(&row->clearance[clearance], nullptr, bounds.left + 162, bounds.origin_y, clip);
    } else {
        ::dk::g_trace_file = original_data::str_00602564;
        ::dk::g_trace_line = 0x1FD;
        tlog(1, original_data::str_00602594);
    }
}

void make_row_art(Bitmap& bitmap, const char* name, LayerRect bounds) {
    String art{};
    ConstructString(&art, nullptr, name);
    const auto rect = MakeNativeRect(bounds);
    bitmap.flags = 0;
    ConstructBitmap(&bitmap, nullptr, &art, &rect, 0);
    DestroyString(&art);
}

ChatMessageRow* delete_message(ChatMessageRow* row, void*, unsigned flags) {
    for (unsigned i = 4; i != 0; --i) DestroyBitmap(&row->icons[i - 1], nullptr);
    delete_text(&row->base, nullptr, 0);
    if (flags & 1U) DeleteObject(row);
    return row;
}

void init_message(ChatMessageRow* row, void*) {
    for (auto& icon : row->icons) InitializeBitmap(&icon, nullptr);
}

void draw_message(ChatMessageRow* row, void*, const NativePoint* offset, const NativeRect* clip,
                            unsigned flags) {
    const auto bounds = row_bounds(row->base, *offset, *clip);
    paint_row(row->base, bounds, flags & 3U, 3);
    if (row->type < 0 || row->type > 4) return;
    auto left = bounds.left;
    if (row->type != 0) {
        constexpr std::array<unsigned, 4> bitmap_order{0, 3, 2, 1};
        DrawBitmapClipped(&row->icons[bitmap_order[row->type - 1]], nullptr, left, bounds.origin_y, clip);
        left = add(left, 16);
    }
    print_row(row->base, row->base.font, left, bounds.origin_y, *clip);
}

} // namespace

ScrollText* ConstructRemappedScrollText(ScrollText* text, void*, InterfaceFont* font,
                                                    const InterfaceRemap* remap, const String* value) {
    const auto& table = scroll_text_table();
    text->vtable = table.data() + 2;
    text->next = text->previous = nullptr;
    text->rect.vtable = table.data();
    text->item_flags = 4U;
    text->text = {};
    String assigned;
    AssignStringObject(&text->text, nullptr, &assigned, value);
    DestroyString(&assigned);
    text->font = font;
    text->remap = *remap;
    text->rect.coordinates.width = font_width(font, text->text.data);
    text->rect.coordinates.height = font_height(font);
    text->style = 1U;
    return text;
}

ScrollText* ConstructScrollText(ScrollText* text, void*, InterfaceFont* font, const String* value) {
    const InterfaceRemap remap{::dk::palette_remaps, 0};
    return ConstructRemappedScrollText(text, nullptr, font, &remap, value);
}

ScrollText* ConstructChatRuleRow(ScrollText* row, InterfaceFont* font, const InterfaceRemap* remap,
                                const String* value, int priority) {
    // MMChatRule (005B2F60) changes only the comparison and extends the row by a priority word.
    static const auto table = [] {
        auto result = scroll_text_table();
        result[9] = address(compare_rules);
        return result;
    }();
    if (remap) ConstructRemappedScrollText(row, nullptr, font, remap, value);
    else ConstructScrollText(row, nullptr, font, value);
    row->rect.vtable = table.data();
    row->vtable = table.data() + 2;
    reinterpret_cast<ChatRuleRow*>(row)->priority = priority;
    return row;
}

ScrollDropText* ConstructScrollDropText(ScrollDropText* drop, void*, InterfaceFont* font,
                                                   InterfaceFont* highlight, InterfaceFont* selected,
                                                   const String* value, int* result, int selection, int alignment) {
    const InterfaceRemap remap{::dk::palette_remaps, 0};
    return ConstructRemappedScrollDropText(drop, nullptr, font, highlight, selected, &remap,
                                           value, result, selection, alignment);
}

ScrollDropText* ConstructRemappedScrollDropText(ScrollDropText* drop, void*, InterfaceFont* font,
                                                           InterfaceFont* highlight, InterfaceFont* selected,
                                                           const InterfaceRemap* remap, const String* value,
                                                           int* result, int selection, int alignment) {
    ConstructRemappedScrollText(&drop->text, nullptr, font, remap, value);
    const auto& table = scroll_drop_text_table();
    drop->text.vtable = table.data() + 2;
    drop->text.rect.vtable = table.data();
    drop->highlight = highlight;
    drop->selected = selected;
    drop->value = result;
    drop->selection = selection;
    drop->alignment = alignment;
    return drop;
}

void DrawScrollText(ScrollText* row, void*, const NativePoint* point, const NativeRect* clip,
                               unsigned flags) {
    draw_text(row, nullptr, point, clip, flags);
}

void DrawScrollDropText(ScrollDropText* row, void*, const NativePoint* point, const NativeRect* clip,
                                   unsigned flags) {
    draw_drop_text(row, nullptr, point, clip, flags);
}

void SelectScrollDropText(ScrollDropText* row, void*, const NativePoint* point, int event) {
    drop_event(row, nullptr, point, event);
}

ScrollText* DeleteScrollText(ScrollText* row, void*, unsigned flags) {
    return delete_text(row, nullptr, flags);
}

ScrollDropText* DeleteScrollDropText(ScrollDropText* row, void*, unsigned flags) {
    return reinterpret_cast<ScrollDropText*>(delete_text(&row->text, nullptr, flags));
}

ScrollItem* ConstructChatPlayerRow(void* storage, const String* name, int* value, int* latency, int selection, int slot) {
    auto* row = static_cast<ChatPlayerRow*>(storage);
    auto* font = ::dk::mm_instant::active_menu.fonts[4];
    ConstructScrollDropText(&row->base, nullptr, font, font, font, name, value, selection, 0);
    static const auto table = [] {
        auto result = scroll_drop_text_table();
        result[2] = address(delete_chat_player);
        result[3] = address(initialize_chat_player);
        result[4] = address(draw_chat_player);
        return result;
    }();
    row->base.text.vtable = table.data() + 2;
    row->base.text.rect.vtable = table.data();
    row->latency = latency;
    row->slot = slot;
    constexpr LayerRect ping_rects[]{{0, 0, 16, 16}, {17, 5, 5, 5}, {22, 5, 5, 5}, {27, 5, 5, 5}};
    constexpr const char* ping_art[]{
        original_data::str_00602510, original_data::str_0060251C,
        original_data::str_00602528, original_data::str_00602534,
    };
    constexpr const char* clearance_art[]{
        original_data::str_00602540, original_data::str_0060254C, original_data::str_00602558,
    };
    for (unsigned i = 0; i < 4; ++i) make_row_art(row->ping[i], ping_art[i], ping_rects[i]);
    for (unsigned i = 0; i < 3; ++i) make_row_art(row->clearance[i], clearance_art[i], {0, 0, 14, 14});
    return reinterpret_cast<ScrollItem*>(row);
}

ScrollItem* ConstructChatMessage(void* storage, void*, InterfaceFont* font, const InterfaceRemap* remap,
                                           const String* value, int type) {
    auto* row = static_cast<ChatMessageRow*>(storage);
    ConstructRemappedScrollText(&row->base, nullptr, font, remap, value);
    static const auto table = [] {
        auto result = scroll_text_table();
        result[2] = address(delete_message);
        result[3] = address(init_message);
        result[4] = address(draw_message);
        return result;
    }();
    row->base.vtable = table.data() + 2;
    row->base.rect.vtable = table.data();
    row->type = type;
    constexpr const char* icon_art[]{
        original_data::str_006024D4, original_data::str_006024E0,
        original_data::str_006024F0, original_data::str_00602500,
    };
    make_row_art(row->icons[0], icon_art[0], {0, 0, 16, 16});
    for (unsigned i = 1; i < 4; ++i) make_row_art(row->icons[i], icon_art[i], {0, 1, 16, 16});
    return reinterpret_cast<ScrollItem*>(row);
}

ScrollText* ConstructPlainChatRule(ScrollText* row, void*, InterfaceFont* font,
    const String* text, int priority) {
    return ConstructChatRuleRow(row, font, nullptr, text, priority);
}

ScrollText* ConstructRemappedChatRule(ScrollText* row, void*, InterfaceFont* font,
    const InterfaceRemap* remap, const String* text, int priority) {
    return ConstructChatRuleRow(row, font, remap, text, priority);
}

ScrollItem* ConstructPlainChatMessage(void* row, void*, InterfaceFont* font,
    const String* text, int type) {
    const InterfaceRemap remap{::dk::palette_remaps, 0};
    return ConstructChatMessage(row, nullptr, font, &remap, text, type);
}

ScrollItem* ConstructChatPlayer(void* row, void*, const String* name, int* value,
    int* latency, int selection, int slot) {
    return ConstructChatPlayerRow(row, name, value, latency, selection, slot);
}

void InitBoundChatMessage(ScrollItem* row, void*) {
    init_message(reinterpret_cast<ChatMessageRow*>(row), nullptr);
}

void DrawBoundChatMessage(ScrollItem* row, void*, const NativePoint* offset,
    const NativeRect* clip, unsigned flags) {
    draw_message(reinterpret_cast<ChatMessageRow*>(row), nullptr, offset, clip, flags);
}

ScrollItem* DeleteBoundChatMessage(ScrollItem* row, void*, unsigned flags) {
    return reinterpret_cast<ScrollItem*>(delete_message(reinterpret_cast<ChatMessageRow*>(row), nullptr, flags));
}

void InitBoundChatPlayer(ScrollItem* row, void*) {
    initialize_chat_player(reinterpret_cast<ChatPlayerRow*>(row), nullptr);
}

void DrawBoundChatPlayer(ScrollItem* row, void*, const NativePoint* offset,
    const NativeRect* clip, int flags) {
    draw_chat_player(reinterpret_cast<ChatPlayerRow*>(row), nullptr, offset, clip, flags);
}

ScrollItem* DeleteBoundChatPlayer(ScrollItem* row, void*, unsigned flags) {
    return reinterpret_cast<ScrollItem*>(delete_chat_player(reinterpret_cast<ChatPlayerRow*>(row), nullptr, flags));
}

ScrollText* DeleteChatText(ScrollText* row, void*, unsigned flags) {
    return delete_text(row, nullptr, flags);
}

void DestroyChatText(ScrollText* row, void*) {
    delete_text(row, nullptr, 0);
}

int ChatTextHeight(ScrollText* row, void*) { return display_height(row, nullptr); }
int ChatTextWidth(ScrollText* row, void*) { return display_width(row, nullptr); }
int CompareChatText(const ScrollText* row, void*, const ScrollText* other) {
    return compare_items(row, nullptr, other);
}
int CompareChatRules(const ScrollText* row, void*, const ScrollText* other) {
    return compare_rules(row, nullptr, other);
}
void SetChatTextFont(ScrollText* row, void*, InterfaceFont* font) { set_font(row, nullptr, font); }
void SetChatDropTextFonts(ScrollDropText* row, void*, InterfaceFont* font) {
    set_drop_fonts(row, nullptr, font);
}

ScrollBitmapObject* ConstructScrollBitmapObject(ScrollBitmapObject* row, void*,
                                                            const Bitmap* normal, const Bitmap* highlight,
                                                            const Bitmap* active, const Bitmap* highlighted_active,
                                                            const NativePoint* dimensions) {
    row->previous = row->next = nullptr;
    row->vtable = bitmap_row_table();
    row->rect = {row->vtable - 2, {0, 0, dimensions->x, dimensions->y}};
    row->flags = (row->flags & ~3U) | 4U;
    const Bitmap* sources[]{normal, highlight, active, highlighted_active};
    for (unsigned i = 0; i < 4; ++i) {
        auto& bitmap = row->bitmaps[i];
        bitmap.rect = {BitmapVtable(), {}};
        bitmap.filename = {};
        bitmap.pixels = nullptr;
        bitmap.flags &= ~3U;
        bitmap.remap = ::dk::palette_remaps;
        bitmap.remap_offset = 0;
        Bitmap assigned;
        assigned.flags = 0;
        AssignBitmap(&bitmap, nullptr, &assigned, sources[i]);
        DestroyBitmap(&assigned, nullptr);
    }
    return row;
}

void InitializeScrollBitmapObject(ScrollBitmapObject* row, void*) {
    using Init = void (*)(Bitmap*, void*);
    for (auto& bitmap : row->bitmaps) {
        reinterpret_cast<Init>(bitmap.rect.vtable[2])(&bitmap, nullptr);
    }
}

void DrawScrollBitmapObject(ScrollBitmapObject* row, void*, const NativePoint* offset,
                                       const NativeRect* clip, unsigned flags) {
    const unsigned cell = ((row->flags & 1U) || (flags & 2U) ? 2U : 0U) | (flags & 1U);
    const Bitmap& bitmap = row->bitmaps[cell];
    if (bitmap.pixels || (bitmap.flags & 2U)) {
        const auto destination = MakeNativePoint(add(clip->coordinates.x, offset->x),
                                                 add(clip->coordinates.y, offset->y));
        DrawBitmapAtPoint(&bitmap, nullptr, &destination, clip);
    }
}

ScrollBitmapObject* DeleteScrollBitmapObject(ScrollBitmapObject* row, void*, unsigned flags) {
    for (unsigned i = 4; i != 0; --i) DestroyBitmap(&row->bitmaps[i - 1], nullptr);
    if (flags & 1U) DeleteObject(row);
    return row;
}

int ScrollBitmapObjectHeight(const ScrollBitmapObject* row, void*) {
    return row->rect.coordinates.height;
}

int ScrollBitmapObjectWidth(const ScrollBitmapObject* row, void*) {
    return row->rect.coordinates.width;
}

} // namespace dk::mm_instant
