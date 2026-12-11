#include "sim/target.h"
#include "sim/buildid.h"
#include "core/debug.h"
#include "world/fog.h"
#include "core/line.h"
#include "core/tlog.h"
#include "sim/unitid.h"
#include "sim/unitmisc.h"

#include "core/dk_globals.h"

#include <bit>

namespace dk {
namespace {

inline const char*& target_log_file() noexcept { return ::dk::g_trace_file; }
inline int& target_log_line() noexcept { return ::dk::g_trace_line; }

void assert_native(bool condition, int line, const char* file, const char* expr) {
    if (!condition) ::dk::Debug_Assert(
        line, file, expr);
}
template<class... Args>
void log_native(int line, const char* file, const char* format, Args... args) {
    target_log_file() = file;
    target_log_line() = line;
    ::dk::tlog(1, format, args...);
}

int signed_word(std::uint32_t word) { return std::bit_cast<int>(word); }
int pixel_pos(int tile) { return signed_word(std::uint32_t(tile) * 24U); }
bool valid_tile(int x, int y) { return x >= 0 && x < map_width() && y >= 0 && y < map_height(); }
bool validate(TARGET* target) {
    bool valid;
    switch (target->kind) {
    case 1:
        valid = valid_tile(target->position.x, target->position.y);
        break;
    case 2:
        valid = ::dk::UnitId_Valid(&target->unit) && (target->unit.pointer->flags & 2U);
        break;
    case 3:
        valid = ::dk::BuildId_Valid(&target->building) != 0;
        break;
    default:
        return false;
    }
    if (!valid) target->kind = 0;
    return valid;
}

void get_position(TARGET* target, TARGET_POSITION* pos, bool pixel) {
    if (pixel) {
        assert_native(target != nullptr, 0x83, original_data::str_005FA4D4, original_data::str_005FA4CC);
        assert_native(pos != nullptr, 0x84, original_data::str_005FA504, original_data::str_005FA4F8);
        assert_native(validate(target), 0x85, original_data::str_005FA540, original_data::str_005FA528);
    } else {
        assert_native(target != nullptr, 0xA5, original_data::str_005FA56C, original_data::str_005FA564);
        assert_native(pos != nullptr, 0xA6, original_data::str_005FA598, original_data::str_005FA590);
        assert_native(validate(target), 0xA7, original_data::str_005FA5D4, original_data::str_005FA5BC);
    }
    switch (target->kind) {
    case 1:
        *pos = {target->position.x, target->position.y};
        break;
    case 2:
        *pos = pixel ? TARGET_POSITION{target->unit.pointer->pixel_x, target->unit.pointer->pixel_y}
                     : TARGET_POSITION{target->unit.pointer->tile_x, target->unit.pointer->tile_y};
        return;
    case 3:
        *pos = {target->tile_x, target->tile_y};
        break;
    default:
        return;
    }
    if (pixel) *pos = {pixel_pos(pos->x), pixel_pos(pos->y)};
}

} // namespace

void Target_Setup(TARGET* target, int kind, UNIT* unit, BUILDING* building, int x, int y) {
    if (kind < 1 || kind > 3) {
        log_native(0x20, original_data::str_005FA428, original_data::str_005FA44C, kind);
        return;
    }
    if ((kind == 1 || kind == 3) && !valid_tile(x, y)) {
        const auto* name = kind == 1 ? original_data::str_005FA494
                                    : building->type->description;
        log_native(0x2E, original_data::str_005FA470, original_data::str_005FA49C, name, x, y);
        ::dk::Debug_CallStackDump();
    }
    target->kind = kind;
    switch (kind) {
    case 1:
        target->position = {x, y};
        break;
    case 2:
        target->unit = {};
        ::dk::UnitId_Setup(&target->unit, unit);
        break;
    case 3:
        target->building = {};
        ::dk::BuildId_Setup(&target->building, building);
        target->tile_x = x;
        target->tile_y = y;
        break;
    }
}

void Target_Clear(TARGET* target) {
    target->kind = 0;
}

int Target_Valid(TARGET* target) {
    return validate(target);
}

void Target_GetPosition(TARGET* target, TARGET_POSITION* position) {
    get_position(target, position, true);
}

void Target_GetTilePosition(TARGET* target, TARGET_POSITION* position) {
    get_position(target, position, false);
}

int Target_GetAltitude(TARGET* target) {
    assert_native(target != nullptr, 0xBF, original_data::str_005FA600, original_data::str_005FA5F8);
    if (!validate(target)) return 0;
    const auto get_cell = &::dk::Line_GetElement;
    switch (target->kind) {
    case 1: return get_cell(target->position.x, target->position.y, original_data::str_005FA648, 0xCD)->height_word & 0x1F;
    case 2: return ::dk::Units_GetAltitude(target->unit.pointer);
    case 3: return get_cell(target->tile_x, target->tile_y, original_data::str_005FA624, 0xCA)->height_word & 0x1F;
    default: return 0;
    }
}

int Target_Visible(TARGET* target, int team) {
    if (!validate(target)) return 0;
    const auto fog_visible = &::dk::Fog_Visible;
    switch (target->kind) {
    case 1: return fog_visible(target->position.x, target->position.y, team);
    case 2: return target->unit.pointer->visibility[team];
    case 3: return fog_visible(target->tile_x, target->tile_y, team);
    default: return 0;
    }
}

} // namespace dk
