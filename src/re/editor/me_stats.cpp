#include "editor/me_stats.h"
#include <cstdlib>
#include "editor/me.h"

#include "core/debug.h"
#include "core/dk_globals.h"
#include "core/dk_imports.h"
#include "render/font.h"
#include "sim/iterate.h"
#include "editor/me_menu_file.h"
#include "editor/me_minimap.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"
#include "core/tlog.h"

#include <algorithm>
#include <array>

namespace dk {
namespace {

using namespace mm_instant;

using TeamStats = EditorTeamStats;

auto& team_stats() noexcept { return map_editor.teams; }
auto& overlay_count() noexcept { return map_editor.overlay_count; }
auto& water_count() noexcept { return map_editor.water_count; }
auto& crystal_count() noexcept { return map_editor.crystal_count; }
inline auto& selected_team() noexcept { return ::dk::g_editor_selected_team; }
inline auto& tech_level() noexcept { return ::dk::g_game_tech_level; }
auto& tech_text() noexcept { return map_editor.tech_text; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
auto& outstanding_font() noexcept { return map_editor.fonts[1]; }
inline int& latin_font_mode() noexcept { return ::dk::g_latin_fonts; }
inline auto& alternate_font_height() noexcept { return ::dk::japanese_font_height_word(); }
inline auto& frame_colors() noexcept { return ::dk::interface_frame_palette; }


int total(int TeamStats::*member) {
    int value = 0;
    for (const auto& stats : team_stats()) value += stats.*member;
    return value;
}

bool has_assets(const TeamStats& stats) {
    return stats.buildings != 0 || stats.units != 0;
}

int line_height(const InterfaceFont& font) {
    if (!latin_font_mode()) return alternate_font_height();
    return ::dk::font_slot_height(font.index);
}

void add_child(Layer* parent, void* child) {
    mm_instant_ui::object_add(reinterpret_cast<mm_instant_ui::Object*>(parent), nullptr,
                              static_cast<mm_instant_ui::Object*>(child));
}

struct BitmapSource {
    String filename;
    Bitmap bitmap{};

    BitmapSource(const char* name, LayerRect coordinates) {
        ConstructString(&filename, nullptr, name);
        const auto rect = MakeNativeRect(coordinates);
        ConstructBitmap(&bitmap, nullptr, &filename, &rect, 0);
    }

    ~BitmapSource() {
        DestroyBitmap(&bitmap, nullptr);
        DestroyString(&filename);
    }
};

Layer* bitmap_layer(const char* name, const char* asset, LayerRect layer, LayerRect bitmap) {
    auto* storage = static_cast<Layer*>(AllocateObject(sizeof(mm_instant::BitmapLayer)));
    if (!storage) return nullptr;
    const BitmapSource source(asset, bitmap);
    const auto rect = MakeNativeRect(layer);
    return ConstructTILayer(storage, nullptr, name, nullptr, &rect, &source.bitmap);
}

void add_label(Layer* layer, const char* name, const char* caption,
               LayerRect coordinates, InterfaceFont* font, int alignment) {
    auto* storage = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    const auto rect = MakeNativeRect(coordinates);
    add_child(layer, storage ? ConstructStaticLabel(storage, nullptr, name, nullptr, &rect,
                                                   caption, font, alignment) : nullptr);
}

void add_dynamic(Layer* layer, const char* name, DynamicLabelText refresh,
                 LayerRect coordinates, InterfaceFont* font) {
    auto* storage = static_cast<DynamicLabel*>(AllocateObject(dynamic_label_size));
    const auto rect = MakeNativeRect(coordinates);
    auto* label = storage ? ConstructDynamicLabel(storage, nullptr, name, nullptr, &rect, refresh, font, 2)
                          : nullptr;
    add_child(layer, label);
    label->style &= ~1U;
}

Layer* empty_ti_slider() {
    auto* slider = static_cast<Layer*>(AllocateObject(slider_size));
    if (!slider) return nullptr;
    ConstructEmptyIOSlider(slider, nullptr);
    const auto* base_table = slider->vtable - 2;
    static const auto table = [base_table] {
        std::array<std::uintptr_t, 18> slots{};
        std::copy_n(base_table, slots.size(), slots.begin());
        slots[2] = reinterpret_cast<std::uintptr_t>(DeleteTISlider);
        slots[10] = reinterpret_cast<std::uintptr_t>(DrawTISlider);
        return slots;
    }();
    slider->vtable = table.data() + 2;
    slider->rect.vtable = table.data();
    return slider;
}

template<class... Args>
void append_outstanding(Layer* list, String& line, const char* key, const char* fallback,
                        Args... args) {
    FormatChatPlayString(key, &line, fallback, args...);
    auto* storage = static_cast<ScrollText*>(AllocateObject(scroll_text_size));
    auto* row = storage ? ConstructScrollText(storage, nullptr, outstanding_font(), &line) : nullptr;
    const auto* vtable = list->vtable;
    reinterpret_cast<void (*)(Layer*, void*, ScrollItem*)>(vtable[0x50 / 4])(
        list, nullptr, reinterpret_cast<ScrollItem*>(row));
}

void list_action(Layer* list, unsigned offset) {
    const auto* vtable = list->vtable;
    reinterpret_cast<void (*)(Layer*, void*)>(vtable[offset / 4])(list, nullptr);
}

} // namespace

void Me_UpdateStats() {
    FormatString(tech_text(), 10, original_data::str_00600830, tech_level());
    for (auto& stats : team_stats()) stats.buildings = stats.units = stats.worth = 0;
    water_count() = 0;
    crystal_count() = 0;
    ITERATOR iterator;
    Iterate_BuildInit(&iterator, 0, 7);
    while (const auto* building = Iterate_BuildNext(&iterator)) {
        if (building->team < 0 || building->team >= 9) {
            Debug_Assert(0x1D, original_data::str_0060085C, original_data::str_00600834);
        }
        auto& stats = team_stats()[building->team];
        ++stats.buildings;
        stats.worth += Me_TotalBuildingValue(building->type);
        if (building->type->resources[0].generation > 0) ++water_count();
        if (building->type->resources[1].generation > 0) ++crystal_count();
    }
    Iterate_UnitInitAll(&iterator);
    while (const auto* unit = Iterate_UnitNext(&iterator)) {
        const int team = static_cast<std::int8_t>(unit->team);
        if (team < 0 || team >= 9) Debug_Assert(0x2B, original_data::str_006008B4, original_data::str_0060088C);
        auto& stats = team_stats()[team];
        ++stats.units;
        stats.worth += unit->type->material_cost;
    }
    overlay_count() = 0;
    for (const auto* overlay = overlay_head(); overlay; overlay = overlay->next) {
        if (overlay->type != -1) ++overlay_count();
    }
}

int Me_TotalBuildingValue(const BUILDING_TYPE* type) {
    int value = type->cost;
    while ((type = type->upgrade_base) != nullptr) {
        value += type->cost;
    }
    return value;
}

void Me_WaterCount(String* result) {
    FormatString(result, 32, original_data::str_006008E4, water_count());
}

void Me_CrystalCount(String* result) {
    FormatString(result, 32, original_data::str_006008E8, crystal_count());
}

void Me_OverlayCount(String* result) {
    FormatString(result, 32, original_data::str_006008EC, overlay_count());
}

void Me_TeamUnitCount(String* result) {
    FormatString(result, 32, original_data::str_006008F0, team_stats()[selected_team()].units);
}

void Me_TotalUnitCount(String* result) {
    FormatString(result, 32, original_data::str_006008F4, total(&TeamStats::units));
}

void Me_TeamBuildingCount(String* result) {
    FormatString(result, 32, original_data::str_006008F8, team_stats()[selected_team()].buildings);
}

void Me_TotalBuildingCount(String* result) {
    FormatString(result, 32, original_data::str_006008FC, total(&TeamStats::buildings));
}

void Me_TeamWorth(String* result) {
    const int value = team_stats()[selected_team()].worth;
    FormatString(result, 32, original_data::str_00600900, value / 1000, value % 1000 / 100);
}

void Me_TotalWorth(String* result) {
    const int value = total(&TeamStats::worth);
    FormatString(result, 32, original_data::str_00600908, value / 1000, value % 1000 / 100);
}

void Me_ScenarioChangedText(String* result) {
    const bool changed = me_menu_file::ScenarioChanged(&me_editor_prefix(), nullptr) != 0;
    FormatString(result, 32, original_data::str_00600918, changed ? original_data::str_00600910 : original_data::str_00600914);
}

void Me_SetTechLevel() {
    const auto parse = &std::atoi;
    const int value = parse(tech_text()->data);
    if (value >= 0 && value <= 100) {
        tech_level() = value;
    } else {
        trace_file() = original_data::str_0060091C;
        trace_line() = 0xA0;
        tlog(0x2000, original_data::str_0060094C, value);
    }
    FormatString(tech_text(), 10, original_data::str_0060096C, tech_level());
    ::dk::me::UpdateDesktopLists(&me_editor_prefix(), nullptr);
}

int Me_TechLevelUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x13) Me_SetTechLevel();
    return 0;
}

void Me_InitLayerStats(ME_EDITOR_PREFIX* editor, void*) {
    auto* root = map_editor.root;
    auto* layer = bitmap_layer(original_data::str_0060097C, original_data::str_00600970, {448, 32, 192, 300}, {1152, 0, 192, 300});
    add_child(root, layer);
    layer->flags &= ~0x2000U;
    add_child(layer, bitmap_layer(original_data::str_00600994, original_data::str_00600988, {448, 396, 58, 72}, {385, 279, 58, 72}));

    auto* font = map_editor.fonts[0];
    auto* edit_font = map_editor.fonts[1];
    auto* heading = map_editor.fonts[2];
    const int height = line_height(*font);
    add_label(layer, original_data::str_006009A8, original_data::str_006009A0, {448, 34, 192, 10}, heading, 1);
    add_label(layer, original_data::str_006009C0, original_data::str_006009B8, {534, 49, 46, height}, heading, 2);
    add_label(layer, original_data::str_006009D4, original_data::str_006009CC, {580, 49, 46, height}, heading, 2);

    struct Row {
        const char* name;
        const char* caption;
        const char* player_name;
        DynamicLabelText player;
        const char* total_name;
        DynamicLabelText total;
    };
    constexpr Row rows[] = {
        {original_data::str_006009E8, original_data::str_006009E0, original_data::str_006009F4, Me_TeamUnitCount, original_data::str_00600A00, Me_TotalUnitCount},
        {original_data::str_00600A18, original_data::str_00600A0C, original_data::str_00600A28, Me_TeamBuildingCount, original_data::str_00600A38, Me_TotalBuildingCount},
        {original_data::str_00600A58, original_data::str_00600A48, original_data::str_00600A64, Me_TeamWorth, original_data::str_00600A70, Me_TotalWorth},
        {original_data::str_00600A88, original_data::str_00600A7C, 0, nullptr, original_data::str_00600A94, Me_OverlayCount},
        {original_data::str_00600AA8, original_data::str_00600AA0, 0, nullptr, original_data::str_00600AB4, Me_WaterCount},
        {original_data::str_00600ACC, original_data::str_00600AC0, 0, nullptr, original_data::str_00600ADC, Me_CrystalCount},
    };
    int y = 49 + height;
    for (const auto& row : rows) {
        if (row.total == Me_OverlayCount) y += 6;
        add_label(layer, row.name, row.caption, {462, y, 78, height}, font, 0);
        if (row.player) add_dynamic(layer, row.player_name, row.player, {534, y, 46, height}, font);
        add_dynamic(layer, row.total_name, row.total, {580, y, 46, height}, font);
        y += height;
    }

    add_label(layer, original_data::str_00600AF8, original_data::str_00600AEC, {448, 185, 192, 10}, heading, 1);
    auto* edit = static_cast<Edit*>(AllocateObject(edit_size));
    const int edit_height = line_height(*edit_font);
    const auto edit_rect = MakeNativeRect({468, 199, Font_Width(original_data::str_00600B08, edit_font->index) + 2,
                                           edit_height + 2});
    const auto inset = MakeNativePoint(2, 1);
    if (edit) {
        ConstructEditString(edit, nullptr, original_data::str_00600B10, Me_TechLevelUpdate, &edit_rect, &inset, 0,
                            map_editor.tech_text, 0x4002, 0, 3, frame_colors()[9], edit_font);
    }
    add_child(layer, edit);
    edit->caret_flags |= 1;

    add_label(layer, original_data::str_00600B30, original_data::str_00600B1C, {448, 236, 192, 10}, heading, 1);
    auto* list = static_cast<Layer*>(AllocateObject(io_scrollbox_size));
    const auto list_rect = MakeNativeRect({476, 256, 136, 56});
    const ButtonPoint cell{inset.vtable, 200, line_height(*edit_font)};
    if (list) ConstructIOScrollBox(list, nullptr, original_data::str_00600B3C, nullptr, &list_rect, &cell, 1, nullptr, nullptr);
    editor_outstanding = {list, 0};
    add_child(layer, list);
    reinterpret_cast<ScrollBox*>(list)->state |= 0x302;
    auto* slider = empty_ti_slider();
    ScrollBoxAddVerticalSlider(list, nullptr, slider);
    me_menu_file::AddArrows(editor, nullptr, slider);
    list->flags |= 0x200;
}

void Me_InitLayerStatics(ME_EDITOR_PREFIX*, void*) {
    auto* root = map_editor.root;
    auto* info = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (info) {
        const auto rect = MakeNativeRect({0, 0, 142, 32});
        const BitmapSource source(original_data::str_00600B54, {0, 367, 172, 32});
        ConstructStaticLabel(info, nullptr, original_data::str_00600B60, nullptr, &rect, original_data::str_00600B4C,
                             map_editor.fonts[1], 1);
        Bitmap assigned{};
        AssignBitmap(&info->bitmap, nullptr, &assigned, &source.bitmap);
        DestroyBitmap(&assigned, nullptr);
    }
    map_editor.status_label = &info->base;
    add_child(root, info);

    auto* minimap = static_cast<MeMiniMap*>(AllocateObject(MeMiniMapStorageSize()));
    if (minimap) {
        const auto rect = MakeNativeRect({506, 332, 134, 136});
        MeMiniMap_Construct(minimap, nullptr, original_data::str_00600B68, nullptr, &rect,
                            &editor_big_map);
    }
    map_editor.minimap = minimap;
    add_child(root, minimap);
}

void MeOutstanding_UpdateTeams(MeOutstanding* outstanding, void*) {
    outstanding->team_count = 0;
    for (int team = 0; team < 8; ++team) {
        if (has_assets(team_stats()[team])) ++outstanding->team_count;
    }
}

void MeOutstanding_Update(MeOutstanding* outstanding, void*) {
    String line{};
    auto* list = outstanding->list;
    if (mm_instant_ui::object_is_hidden(reinterpret_cast<mm_instant_ui::Object*>(list), nullptr)) return;
    list_action(list, 0x60);
    if (!water_count()) append_outstanding(list, line, original_data::str_00600B84, original_data::str_00600B70);
    if (!crystal_count()) append_outstanding(list, line, original_data::str_00600BAC, original_data::str_00600B94);

    outstanding->team_count = 0;
    for (int team = 0; team < 8; ++team) {
        if (!has_assets(team_stats()[team])) continue;
        ++outstanding->team_count;
        if (teams()[team].start.x <= 0 || teams()[team].start.y <= 0) {
            append_outstanding(list, line, original_data::str_00600BE0, original_data::str_00600BC0, team + 1);
        }
    }
    if (!outstanding->team_count) append_outstanding(list, line, original_data::str_00600C08, original_data::str_00600BF4);
    else if (outstanding->team_count == 1) append_outstanding(list, line, original_data::str_00600C30, original_data::str_00600C18);
    list->flags |= 0x200;
    list_action(list, 0x5C);
    DestroyString(&line);
}

} // namespace dk
