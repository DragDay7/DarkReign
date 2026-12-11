#include "world/region.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/error.h"

#include "core/dk_numeric.h"
#include "core/genllist.h"
#include "save/save_archive.h"

#include <cmath>
#include <limits>

namespace dk {
namespace {

auto& entries() noexcept { return region_entries; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


bool has_current() {
    return entries()->count != 0 && entries()->position <= entries()->count;
}

REGION* current() {
    return static_cast<REGION*>(GLL_Get(entries()));
}

bool contains(const REGION& region, int x, int y, int scale) {
    const auto left = region.x / scale;
    const auto top = region.y / scale;
    const auto right_or_radius = region.right_or_radius / scale;
    switch (region.type & 255U) {
    case 0:
        return left <= x && x <= right_or_radius && top <= y && y <= region.bottom / scale;
    case 1: {
        const auto dx = static_cast<unsigned>(left) - static_cast<unsigned>(x);
        const auto dy = static_cast<unsigned>(top) - static_cast<unsigned>(y);
        const auto square = std::bit_cast<int>(dx * dx + dy * dy);
        return ftol_low_word(std::sqrt(static_cast<double>(square))) <= right_or_radius;
    }
    default:
        return false;
    }
}

} // namespace

void RegionListDeleter::operator()(GLL* list) const noexcept {
    GLL_Destroy(list, [](void* data) { dk_free(&data); });
}

bool Region_WriteArchive(SaveWriter& writer, const GLL& list) {
    if (list.count < 0 || list.count == (std::numeric_limits<int>::max)() ||
        list.position < 0 || list.position > list.count + 1) return false;
    writer.write_i32(list.count);
    writer.write_i32(list.position);
    int count{};
    for (auto* node = list.head; node; node = node->next) {
        if (++count > list.count || !node->data) return false;
        const auto& region = *static_cast<const REGION*>(node->data);
        writer.write_u32(region.id);
        writer.write_u32(region.type);
        writer.write_i32(region.x);
        writer.write_i32(region.y);
        writer.write_i32(region.right_or_radius);
        writer.write_i32(region.bottom);
        for (const auto damage : region.damage_received) writer.write_i32(damage);
    }
    return writer.good() && count == list.count;
}

RegionList Region_ReadArchive(SaveReader& reader) {
    constexpr auto encoded_region_bytes = 15U * 4U;
    const auto count = reader.read_i32();
    const auto position = reader.read_i32();
    if (!reader.good() || count < 0 || count == (std::numeric_limits<int>::max)() ||
        position < 0 || position > count + 1 ||
        static_cast<std::size_t>(count) > reader.remaining_bytes() / encoded_region_bytes) return {};
    RegionList list{GLL_Create()};
    if (!list) return {};
    GLL_NODE* current{};
    for (int i = 1; i <= count; ++i) {
        REGION state{};
        state.id = reader.read_u32();
        state.type = reader.read_u32();
        state.x = reader.read_i32();
        state.y = reader.read_i32();
        state.right_or_radius = reader.read_i32();
        state.bottom = reader.read_i32();
        for (auto& damage : state.damage_received) damage = reader.read_i32();
        auto* item = static_cast<REGION*>(dk_malloc(sizeof(REGION)));
        if (!item) return {};
        *item = state;
        GLL_Last(list.get());
        if (GLL_Add(list.get(), item)) {
            void* allocation = item;
            dk_free(&allocation);
            return {};
        }
        if (i == position) current = list->tail;
    }
    if (!reader.good()) return {};
    list->position = position;
    list->current = current;
    return list;
}

void Region_Init() {
    entries() = GLL_Create();
}

REGION* Region_Add(const REGION* source) {
    if (!entries()) {
        ::dk::Debug_Assert(
            0x28, original_data::str_005DB4F4, original_data::str_005DB4EC);
    }
    auto* item = static_cast<REGION*>(dk_malloc(sizeof(REGION)));
    if (!item) {
        error_file() = original_data::str_005DB518;
        error_line() = 0x2B;
        ::dk::_error(3, original_data::str_005DB53C);
    }
    *item = *source;
    GLL_Last(entries());
    GLL_Add(entries(), item);
    return item;
}

void Region_Free() {
    GLL_First(entries());
    while (entries()->count) {
        auto* removed = GLL_Remove(entries());
        dk_free(&removed);
    }
}

void Region_Shutdown() {
    GLL_Destroy(entries(), reinterpret_cast<GLL_DestroyCallback>(UINTPTR_MAX));
    entries() = nullptr;
}

int Region_ApplyToAll(RegionVisit visit, void* context) {
    if (!entries()) return 0;
    GLL_First(entries());
    while (has_current()) {
        const auto result = visit(current(), context);
        GLL_Get(entries());
        GLL_Next(entries());
        if (result) return result;
    }
    return 0;
}

REGION* Region_FindRegionAt(int x, int y) {
    GLL_First(entries());
    while (has_current()) {
        auto* item = current();
        if (contains(*item, x, y, 1)) return item;
        GLL_Next(entries());
    }
    return nullptr;
}

int Region_IsTileXYInRegion(const REGION* region, int x, int y) {
    return contains(*region, x, y, 24);
}

REGION* Region_FindRegionID(std::uint32_t id) {
    GLL_First(entries());
    while (has_current()) {
        auto* item = current();
        if (item->id == id) return item;
        GLL_Next(entries());
    }
    return nullptr;
}

void Region_Delete(REGION* region) {
    GLL_First(entries());
    while (has_current()) {
        if (current() == region) {
            auto* removed = GLL_Remove(entries());
            dk_free(&removed);
            return;
        }
        GLL_Next(entries());
    }
}

REGION* Region_Iterate(int first) {
    if (first) GLL_First(entries());
    else GLL_Next(entries());
    return has_current() ? current() : nullptr;
}

} // namespace dk
