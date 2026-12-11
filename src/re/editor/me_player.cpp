#include "editor/me_player.h"
#include <cstdlib>

#include "core/dk_globals.h"
#include "core/dk_imports.h"
#include "editor/me.h"
#include "menus/mm_instant_entry.h"
#include "sim/team.h"

namespace dk {
namespace {

inline auto& editor_flags() noexcept { return reinterpret_cast<int&>(::dk::g_editor_mode_flags); }
inline auto& selected_team() noexcept { return ::dk::g_editor_selected_team; }
auto& selected_group() noexcept { return map_editor.selected_group; }
auto& credits_text() noexcept { return map_editor.credits_text; }

bool map_active() {
    return (editor_flags() & 2) != 0;
}

void select_start_tool(int event) {
    if (event != 0x12) return;
    auto& active_tool = active_editor_brush;
    auto* start_tool = &map_editor.start_brush;
    if (active_tool == start_tool || editor_big_map.zoom != 1) return;

    map_editor.previous_start_brush = active_tool;
    active_tool = start_tool;
    const auto* vtable = start_tool->table;
    reinterpret_cast<void (*)(void*, void*, int)>(vtable[0])(start_tool, nullptr, 1);
    vtable = active_tool->table;
    reinterpret_cast<void (*)(void*, void*)>(vtable[0x44 / 4])(active_tool, nullptr);
}

} // namespace

int Me_SetStartPosition(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    select_start_tool(event);
    return 0;
}

void Me_UpdateStartCredits() {
    if (!map_active()) return;
    const auto credits = teams()[selected_team()].credits;
    const auto* format = original_data::str_005FF7AC;
    mm_instant::FormatString(credits_text(), 20, format, credits);
}

int Me_StartCreditsUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x13) {
        const auto parse = &std::atoi;
        const int credits = parse(credits_text()->data);
        if (map_active()) {
            Team_SetCredits(selected_team(), credits);
            Me_UpdateStartCredits();
        }
    } else if (event == 0x0C) {
        Me_UpdateStartCredits();
    }
    return 0;
}

int Me_TeamSideUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x0C) {
        me::UpdateTeamSide(&me_editor_prefix(), nullptr);
    }
    return 0;
}

int Me_SetEditorStartPosition(ME_EDITOR_PREFIX*, void*, mm_instant_ui::Object*,
                                         int event, mm_instant_ui::Mouse*) {
    select_start_tool(event);
    return 0;
}

int Me_TeamRelationUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x0C) {
        ::dk::me::UpdateTeamRelations(&me_editor_prefix(), nullptr, 0);
    }
    return 0;
}

int Me_GroupUpdate(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event == 0x16) Team_SetGroup(selected_team(), selected_group());
    return 0;
}

} // namespace dk
