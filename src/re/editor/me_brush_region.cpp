#include "editor/me_brush_region.h"

#include "render/backbuf.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "core/id.h"
#include "editor/me_brush_object.h"
#include "editor/me_endcond.h"
#include "editor/me_font.h"
#include "editor/me_menu_file.h"
#include "editor/me_terrain.h"
#include "editor/me_toggle_button.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_slider.h"
#include "world/region.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>

namespace dk::me_brush_region {

namespace {
using namespace mm_instant;
using mm_instant_ui::Object;

template<class T> T* allocate(std::size_t size) { return static_cast<T*>(AllocateObject(size)); }
template<class Fn> std::uintptr_t address(Fn fn) { return reinterpret_cast<std::uintptr_t>(fn); }
template<class... Args> void no_action(void*, void*, Args...) {}
template<class... Args> int no_hit(void*, void*, Args...) { return 0; }
int one(void*, void*) { return 1; }

const std::uintptr_t* row_table(bool concrete) {
    static const std::uintptr_t base[]{
        address(LoadRect), address(SaveRect), address(DeleteScrollObject), address(no_action<>),
        address(no_action<const NativePoint*, const NativeRect*, unsigned>), address(one), address(one),
        address(no_action<const NativePoint*, int>), address(ScrollTooltip), address(no_hit<void*>),
    };
    static const std::uintptr_t region[]{
        address(LoadRect), address(SaveRect), address(DeleteRow), address(no_action<>), address(DrawRow),
        address(RowHeight), address(RowWidth), address(no_action<const NativePoint*, int>),
        address(ScrollTooltip), address(no_hit<void*>),
    };
    return (concrete ? region : base) + 2;
}

const std::uintptr_t* node_table() {
    // Native table 005B2B38 also has a duplicate slot, whose override is a bare return.
    static const auto table = [] {
        auto result = me_brush::BaseNodeTable();
        me_brush::assign(result, 0x00, DeleteNode);
        me_brush::assign(result, 0x04, NodeType);
        me_brush::assign(result, 0x08, NodeData);
        me_brush::assign(result, 0x0C, EqualNode);
        me_brush::assign(result, 0x10, NodeBounds);
        me_brush::assign(result, 0x14, HighlightNode);
        me_brush::assign(result, 0x18, UnhighlightNode);
        me_brush::assign(result, 0x20, RemoveNode);
        me_brush::assign(result, 0x24, MoveNode);
        me_brush::assign(result, 0x28, ResetNode);
        me_brush::assign(result, 0x3C, NodeInRange);
        return result;
    }();
    return table.data();
}

int clip_min_first(int value, int low, int high) {
    return value < low ? low : (std::min)(value, high);
}

template<class Return = void, class... Args>
Return invoke(void* object, unsigned slot, Args... args) {
    return reinterpret_cast<Return (*)(void*, void*, Args...)>(
        (*static_cast<const std::uintptr_t* const*>(object))[slot / 4])(object, nullptr, args...);
}

void add(void* parent, void* child) {
    mm_instant_ui::object_add(static_cast<Object*>(parent), nullptr, static_cast<Object*>(child));
}

ME_BRUSH*& previous_brush(ME_BRUSH*) { return map_editor.previous_region_brush; }

class RegionArt {
public:
    RegionArt(const char* filename, int width) {
        String asset;
        ConstructString(&asset, nullptr, filename);
        constexpr int rows[]{0, 19, 38, 38};
        for (int i = 0; i < 4; ++i) {
            const auto rect = MakeNativeRect({0, rows[i], width, 19});
            ConstructBitmap(&states[i], nullptr, &asset, &rect, 1);
        }
        DestroyString(&asset);
    }
    ~RegionArt() {
        for (int i = 3; i >= 0; --i) DestroyBitmap(&states[i], nullptr);
    }
    RegionArt(const RegionArt&) = delete;
    RegionArt& operator=(const RegionArt&) = delete;

    Bitmap states[4]{};
};

Layer* bitmap_layer(const char* key, LayerRect bounds, const char* asset, LayerRect geometry) {
    const auto rect = MakeNativeRect(bounds);
    const auto source = MakeNativeRect(geometry);
    String filename;
    ConstructString(&filename, nullptr, asset);
    Bitmap bitmap{};
    ConstructBitmap(&bitmap, nullptr, &filename, &source, 0);
    auto* layer = ConstructTILayer(allocate<Layer>(sizeof(BitmapLayer)), nullptr, key, nullptr, &rect, &bitmap);
    DestroyBitmap(&bitmap, nullptr);
    DestroyString(&filename);
    return layer;
}

TIButton* button(const RegionArt& art, const char* key, const char* caption, LayerEvent callback, LayerRect bounds,
                 InterfaceFont* font, InterfaceFont* focus) {
    const auto rect = MakeNativeRect(bounds);
    const auto* bmp = art.states;
    return ConstructTIButton(allocate<TIButton>(ti_button_size), nullptr, key, callback, &rect, bmp, bmp + 1,
                             bmp + 2, bmp + 3, caption, font, focus, nullptr);
}

TIButton* toggle(const RegionArt& art, const char* key, const char* on, const char* off, int y, int* value,
                 InterfaceFont* font, InterfaceFont* focus) {
    const auto rect = MakeNativeRect({448, y, 57, 18});
    String on_title, off_title;
    ConstructString(&on_title, nullptr, on);
    ConstructString(&off_title, nullptr, off);
    const auto* bmp = art.states;
    auto* control = ConstructBitmapTIButtonToggle(allocate<TIButton>(ToggleButtonStorageSize()), nullptr, key, nullptr,
        &rect, bmp, bmp + 1, bmp + 2, bmp + 3, &on_title, &off_title, font, focus, focus, value, 1, 0);
    DestroyString(&off_title);
    DestroyString(&on_title);
    return control;
}

Layer* make_slider() {
    auto* slider = ConstructEmptyIOSlider(allocate<Layer>(slider_size), nullptr);
    // 005B2C78/005B2C80: the empty IOSlider uses the TISlider draw and delete.
    static const auto table = [slider] {
        std::array<std::uintptr_t, 18> entries;
        std::copy_n(slider->vtable - 2, entries.size(), entries.begin());
        entries[2] = reinterpret_cast<std::uintptr_t>(DeleteTISlider);
        entries[10] = reinterpret_cast<std::uintptr_t>(DrawTISlider);
        return entries;
    }();
    slider->vtable = table.data() + 2;
    slider->rect.vtable = table.data();
    return slider;
}

int delete_selected(Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x12) me_brush::dispatch(me_active_brush(), 0x70);
    return 0;
}

} // namespace

void InitializeLayer(ME_EDITOR_PREFIX* editor, void*) {
    auto* font = map_editor.fonts[0];
    auto* focus = map_editor.fonts[1];
    auto* heading_font = map_editor.fonts[2];
    auto* panel = bitmap_layer("EndCondLayer", {448, 32, 192, 300}, "panels.bmp", {384, 0, 192, 300});
    add(map_editor.root, panel);
    panel->flags &= ~0x2000U;
    auto* footer = bitmap_layer("EndCondLayer2", {448, 396, 58, 72}, "terrain.bmp", {385, 279, 58, 72});
    add(panel, footer);
    auto* detail = ConstructILayer(allocate<Layer>(sizeof(Layer)), nullptr, "", nullptr);
    map_editor.condition_panel = detail;
    add(panel, detail);
    auto* new_region = ConstructILayer(allocate<Layer>(sizeof(Layer)), nullptr, "", nullptr);
    map_editor.condition_footer = new_region;
    add(footer, new_region);

    const RegionArt footer_art("but_58.bmp", 58);
    add(footer, button(footer_art, "Delete", "Delete", delete_selected, {448, 395, 57, 18}, font, focus));
    add(new_region, button(footer_art, "RegionNew", "NewReg", me_endcond::NewRegion, {448, 413, 57, 18}, font, focus));
    add(footer, toggle(footer_art, "ToggleIDs", "Hide IDs", "Show IDs", 431, &map_editor.show_object_ids, font, focus));
    add(footer, toggle(footer_art, "TogglePlayer", "Hide Plr", "Show Plr", 449, &map_editor.show_object_owners, font, focus));

    const RegionArt select_art("but_77.bmp", 77);
    const auto file_controls = [&](int y, const char* key, const char* caption, LayerEvent select,
                                   const char* name, const char* desc, me_endcond::DescriptionControls& controls) {
        const auto pane_rect = MakeNativeRect({448, y, 192, 150});
        auto* pane = ConstructPlainTILayer(allocate<Layer>(sizeof(BitmapLayer)), nullptr, "", nullptr, &pane_rect, 0);
        add(detail, pane);
        reinterpret_cast<BitmapLayer*>(pane)->flags &= ~1U;
        const auto title_rect = MakeNativeRect({450, y + 2, 188, 10});
        add(detail, ConstructStaticLabel(allocate<StaticLabel>(static_label_size), nullptr, key, nullptr,
                                        &title_rect, caption, heading_font, 1));
        add(detail, button(select_art, "EndCondSelect", "Select", select, {462, y + 20, 76, 18}, font, focus));
        const auto name_rect = MakeNativeRect({550, y + 20, 76, 18});
        const auto inset = MakeNativePoint(2, 1);
        const auto color = ::dk::interface_frame_palette[9];
        auto* edit = ConstructEditString(allocate<Edit>(edit_size), nullptr, name, nullptr, &name_rect, &inset,
            0, controls.text, 0x4003, 0, 13, color, focus);
        controls.name = edit;
        add(detail, edit);
        edit->caret_flags |= 1U;
        invoke(edit, 8);

        const auto list_rect = MakeNativeRect({468, y + 50, 140, 74});
        const int height = ::dk::g_latin_fonts ? ::dk::font_slot_height(focus->index) :
                                                   ::dk::japanese_font_height_word();
        const ButtonPoint cell{MakeNativePoint(0, 0).vtable, 200, height};
        auto* box = ConstructIOScrollBox(allocate<Layer>(io_scrollbox_size), nullptr, desc, nullptr,
                                         &list_rect, &cell, 1, nullptr, nullptr);
        controls.description = box;
        add(detail, box);
        reinterpret_cast<ScrollBox*>(box)->state |= 0x300U;
        auto* slider = make_slider();
        ScrollBoxAddVerticalSlider(box, nullptr, slider);
        me_menu_file::AddArrows(editor, nullptr, slider);
    };
    file_controls(32, "EndCond", "End Condition", me_endcond::SelectEndCondition, "EndCondName",
                  "EndCondDesc", map_editor.end_condition);
    file_controls(181, "FSM", "Ai FSM", me_endcond::SelectFsm, "FSMName", "FSMDesc", map_editor.fsm);
}

ME_BRUSH* Construct(ME_BRUSH* brush, void*) {
    // Native table 005B2A68.
    static const auto table = [] {
        auto result = me_brush::BaseTable();
        result[0x10 / 4] = address(PaintingCursor);
        result[0x20 / 4] = address(DrawBrush);
        result[0x24 / 4] = address(DisplayBrush);
        result[0x38 / 4] = address(ReleaseBrush);
        return result;
    }();
    me_brush::ConstructBase(*brush, table);
    return brush;
}

void SetPreviousBrush(ME_BRUSH* brush, void*, ME_BRUSH* previous) {
    previous_brush(brush) = previous;
    brush->current.x = brush->current.y = brush->anchor.x = brush->anchor.y = 0;
}

// Native 004EBB40 consists only of RET 4; the base brush tracks the drag.
void DrawBrush(ME_BRUSH*, void*, const MeMouse*) {}

void DisplayBrush(ME_BRUSH* brush, void*, const MeMouse*) {
    if (brush->state == 1) me_brush::DrawDragOutline(*brush, ::dk::interface_frame_palette[9]);
}

void ReleaseBrush(ME_BRUSH* brush, void*) {
    if (!previous_brush(brush)) return;
    const auto bounds = me_brush::DragBounds(*brush);
    REGION source{};
    source.id = static_cast<unsigned>(Id_New());
    source.x = bounds.x;
    source.y = bounds.y;
    source.right_or_radius = bounds.x + bounds.width;
    source.bottom = bounds.y + bounds.height;
    Region_Add(&source);
    me_active_brush() = previous_brush(brush);
    previous_brush(brush) = nullptr;
    MeMouse mouse{};
    mouse.position = MakeNativePoint(0, 0);
    me_brush::dispatch(brush, 0x34, &mouse);
    me_brush::dispatch(me_active_brush(), 0x30);
    me_brush::dispatch(me_active_brush(), 0, 0);
}

int PaintingCursor(ME_BRUSH*, void*) { return 0x22; }

void DisplayRegions(ME_EDITOR_PREFIX*, void*) {
    auto* viewport = map_editor.map_object;
    const auto* rect = viewport ? &viewport->rect : nullptr;
    GRAPH_CLIP_RECT clip;
    if (rect) {
        const auto& bounds = rect->coordinates;
        clip = {bounds.x, bounds.y, bounds.width, bounds.height};
    }
    const auto* colors = ::dk::interface_frame_palette;
    const int view_x = ::dk::view_pixel_origin.x;
    const int view_y = ::dk::view_pixel_origin.y;
    for (auto* region = Region_Iterate(1); region; region = Region_Iterate(0)) {
        const int x = region->x - view_x;
        const int y = region->y - view_y + 32;
        const int w = region->right_or_radius - region->x;
        const int h = region->bottom - region->y;
        const bool selected = (region->type & 0x100U) != 0;
        auto* backbuffer = Backbuf_GetBackbuffer();
        const auto* clipping = rect ? &clip : nullptr;
        if (w > 4 || h > 4) {
            Graph_BmpHollowBox(backbuffer, clipping, nullptr, x + 1, y + 1, w, h, colors[selected ? 2 : 4]);
            Graph_BmpHollowBox(backbuffer, clipping, nullptr, x, y, w, h, colors[selected ? 9 : 0]);
        }
        if (selected) {
            Graph_BmpFilledBox(backbuffer, clipping, nullptr, x - 3, y - 3, 7, 7, colors[9]);
            Graph_BmpFilledBox(backbuffer, clipping, nullptr, x + w - 3, y - 3, 7, 7, colors[9]);
            Graph_BmpFilledBox(backbuffer, clipping, nullptr, x - 3, y + h - 3, 7, 7, colors[9]);
            Graph_BmpFilledBox(backbuffer, clipping, nullptr, x + w - 3, y + h - 3, 7, 7, colors[9]);
        }
        me_font::PrintFormat(map_editor.fonts[0], x + 4, y + 3, rect, "Region %d",
                             static_cast<int>(region->id));
        me_font::PrintFormat(map_editor.fonts[1], x + 3, y + 2, rect, "Region %d",
                             static_cast<int>(region->id));
    }
}

RegionRow* ConstructRow(RegionRow* row, void*, InterfaceFont* font, REGION* region) {
    row->item.vtable = row_table(true);
    row->item.next = row->item.previous = nullptr;
    row->item.rect.vtable = row->item.vtable - 2;
    row->item.flags = (row->item.flags & ~3U) | 4U;
    row->region = region;
    row->font = font;
    row->remap = ::dk::palette_remaps;
    row->remap_offset = 0;
    return row;
}

void DrawRow(RegionRow* row, void*, const NativePoint* point, const NativeRect* clipping, unsigned state) {
    const auto& clip = clipping->coordinates;
    const auto& bounds = row->item.rect.coordinates;
    const int x = clip.x + point->x;
    const int y = clip.y + point->y;
    if (state & 3U) {
        const int left = (std::max)(clip.x, x);
        const int top = (std::max)(clip.y, y);
        const int right = x + (std::min)(bounds.width, clip.width - point->x);
        const int bottom = y + (std::min)(bounds.height, clip.height - point->y);
        const int color = (state & 2U) ? ((state & 1U) ? 78 : 75) : 72;
        Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, left, top, right - left + 1,
                           bottom - top + 1, color);
    }
    const auto& region = *row->region;
    char description[112];
    if ((region.type & 255U) == 1) {
        std::snprintf(description, sizeof(description), "Circle %5d %3d,%3d (%3d)", static_cast<int>(region.id),
                      region.x, region.y, region.right_or_radius);
    } else {
        std::snprintf(description, sizeof(description), "Rect %5d %3d,%3d->%3d,%3d", static_cast<int>(region.id),
                      region.x, region.y, region.right_or_radius, region.bottom);
    }
    me_font::Print(row->font, nullptr, x, y, clipping, description);
}

int RowHeight(RegionRow* row, void*) {
    return ::dk::g_latin_fonts ? ::dk::font_slot_height(row->font->index) :
                                   ::dk::japanese_font_height_word();
}

int RowWidth(RegionRow*, void*) { return 100; }

void DestroyScrollObject(void* object, void*) {
    me_terrain::DestroyListNode(object, nullptr);
}

void* DeleteScrollObject(void* object, void*, unsigned flags) {
    DestroyScrollObject(object, nullptr);
    if (flags & 1U) DeleteObject(object);
    return object;
}

RegionRow* DeleteRow(RegionRow* row, void*, unsigned flags) {
    return static_cast<RegionRow*>(DeleteScrollObject(row, nullptr, flags));
}

const char* ScrollTooltip(void*, void*) {
    return original_data::str_005FE548;
}

RegionNode* ConstructNode(RegionNode* node, void*, REGION* region) {
    node->table = node_table();
    node->next = node->previous = nullptr;
    node->flags &= ~1U;
    node->region = region;
    ResetNode(node, nullptr);
    return node;
}

void RemoveNode(RegionNode* node, void*) { Region_Delete(node->region); }

void MoveNode(RegionNode* node, void*, const NativePoint* delta, const NativePoint* cursor) {
    auto& region = *node->region;
    if (!node->drag) {
        const bool left = std::abs(region.x - cursor->x) < 6;
        const bool right = std::abs(region.right_or_radius - cursor->x) < 6;
        if (left || right) {
            if (std::abs(region.y - cursor->y) < 6) node->drag = left ? 2 : 3;
            else if (std::abs(region.bottom - cursor->y) < 6) node->drag = left ? 4 : 5;
        }
        if (!node->drag) node->drag = 1;
    }
    const int max_x = map_width() * 24 - 1;
    const int max_y = map_height() * 24 - 1;
    if (node->drag == 1) {
        node->x += delta->x;
        node->y += delta->y;
        node->right += delta->x;
        node->bottom += delta->y;
        const int width = region.right_or_radius - region.x;
        const int height = region.bottom - region.y;
        region.x = clip_min_first(node->x, 1, max_x - width);
        region.y = clip_min_first(node->y, 1, max_y - height);
        region.right_or_radius = node->right;
        region.bottom = node->bottom;
        return;
    }
    if (node->drag < 2 || node->drag > 5) return;
    if (node->drag == 2 || node->drag == 4) {
        node->x += delta->x;
        region.x = clip_min_first(node->x, 1, region.right_or_radius - 8);
    } else {
        node->right += delta->x;
        region.right_or_radius = clip_min_first(node->right, region.x + 8, max_x);
    }
    if (node->drag == 2 || node->drag == 3) {
        node->y += delta->y;
        region.y = clip_min_first(node->y, 1, region.bottom - 8);
    } else {
        node->bottom += delta->y;
        region.bottom = clip_min_first(node->bottom, region.y + 8, max_y);
    }
}

NativeRect* NodeBounds(RegionNode* node, void*, NativeRect* output) {
    const auto& r = *node->region;
    *output = MakeNativeRect({r.x, r.y, r.right_or_radius - r.x, r.bottom - r.y});
    return output;
}

void ResetNode(RegionNode* node, void*) {
    if (!node->region) return;
    node->x = node->region->x;
    node->y = node->region->y;
    node->right = node->region->right_or_radius;
    node->bottom = node->region->bottom;
    node->drag = 0;
}

void HighlightNode(RegionNode* node, void*) { node->region->type |= 0x100U; }
void UnhighlightNode(RegionNode* node, void*) { node->region->type &= ~0x100U; }

int NodeInRange(RegionNode* node, void*, const NativeRect* selection) {
    NativeRect bounds;
    invoke<NativeRect*>(node, 0x10, &bounds);
    const auto& a = bounds.coordinates;
    const auto& b = selection->coordinates;
    if (a.x > b.x && a.y > b.y && b.x + b.width > a.x + a.width && b.y + b.height > a.y + a.height) return 1;
    if (b.width >= 4 || b.height >= 4) return 0;
    const int dx = a.x - b.x;
    const int dy = a.y - b.y;
    if ((std::abs(dx) < 6 || std::abs(dx + a.width) < 6) && a.y - 6 < b.y && a.y + a.height + 6 > b.y) return 1;
    return (std::abs(dy) < 6 || std::abs(dy + a.height) < 6) && a.x - 6 < b.x && a.x + a.width + 6 > b.x;
}

RegionNode* DeleteNode(RegionNode* node, void*, unsigned flags) {
    return static_cast<RegionNode*>(me_terrain::DeleteListNode(node, nullptr, flags));
}

int EqualNode(RegionNode* node, void*, void* other) { return invoke<void*>(other, 8) == node->region; }
void* NodeData(RegionNode* node, void*) { return node->region; }
int NodeType(RegionNode*, void*) { return 4; }

} // namespace dk::me_brush_region
