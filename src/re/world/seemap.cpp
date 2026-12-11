#include "world/seemap.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/error.h"
#include "save/save.h"
#include "save/save_archive.h"

#include <vector>


namespace dk {
namespace {

constexpr std::uint32_t bytemap_tag = 0x2E;
constexpr std::size_t encoded_bytemap_bytes = 5 * 4 + 39 * 39;

struct BytemapDeleter {
    void operator()(BYTEMAP* map) const noexcept {
        void* allocation = map;
        dk_free(&allocation);
    }
};

std::uint32_t next_bytemap_id_storage{};
inline auto& next_bytemap_id() noexcept { return next_bytemap_id_storage; }
std::uint32_t bytemap_count_storage{};
inline auto& bytemap_count() noexcept { return bytemap_count_storage; }
BYTEMAP* bytemap_head_storage{};
inline auto& bytemap_head() noexcept { return bytemap_head_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


void assume(int line, const char* file, const char* condition) {
    ::dk::Debug_Assert(line, file, condition);
}

void unlink(BYTEMAP* map) {
    if (map->next) map->next->previous = map->previous;
    else bytemap_head() = map->previous;
    if (map->previous) map->previous->next = map->next;
}

void append(BYTEMAP* map) {
    if (auto* head = bytemap_head()) head->next = map;
    map->previous = bytemap_head();
    map->next = nullptr;
    bytemap_head() = map;
}

} // namespace

void BytemapListDeleter::operator()(BYTEMAP* head) const noexcept {
    while (head) {
        auto* previous = head->previous;
        BytemapDeleter{}(head);
        head = previous;
    }
}

bool Seemap_WriteArchive(SaveWriter& writer) {
    std::vector<std::pair<BYTEMAP*, std::uint32_t>> records;
    auto* next = static_cast<BYTEMAP*>(nullptr);
    for (auto* map = bytemap_head(); map; map = map->previous) {
        if (records.size() == bytemap_count() || map->next != next || !map->used || map->used > 255U)
            return false;
        const auto id = writer.register_object(bytemap_tag, map);
        if (!id) return false;
        records.emplace_back(map, id);
        next = map;
    }
    if (records.size() != bytemap_count()) return false;
    writer.write_u32(bytemap_count());
    writer.write_u32(next_bytemap_id());
    writer.write_ref(bytemap_head());
    for (const auto& [map, id] : records) {
        writer.write_u32(id);
        writer.write_u32(map->id);
        writer.write_u32(map->used);
        writer.write_ref(map->next);
        writer.write_ref(map->previous);
        writer.write_bytes(std::as_bytes(std::span{map->cells}));
    }
    return writer.good();
}

bool Seemap_ReadArchive(SaveReader& reader, BytemapSaveState& state) {
    const auto count = reader.read_u32();
    const auto next_id = reader.read_u32();
    BYTEMAP* head{};
    reader.read_ref(head, bytemap_tag);
    if (!reader.good() || count > reader.remaining_bytes() / encoded_bytemap_bytes) return false;

    std::vector<std::unique_ptr<BYTEMAP, BytemapDeleter>> records;
    records.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& map = records.emplace_back(static_cast<BYTEMAP*>(dk_calloc(1, sizeof(BYTEMAP))));
        const auto id = reader.read_u32();
        if (!map || !reader.register_object(bytemap_tag, id, map.get())) return false;
        map->id = reader.read_u32();
        map->used = reader.read_u32();
        if (!map->used || map->used > 255U) return false;
        reader.read_ref(map->next, bytemap_tag);
        reader.read_ref(map->previous, bytemap_tag);
        if (!reader.read_bytes(std::as_writable_bytes(std::span{map->cells}))) return false;
    }
    if (!reader.at_end() || !reader.resolve_refs()) return false;

    auto* next = static_cast<BYTEMAP*>(nullptr);
    std::uint32_t seen{};
    for (auto* map = head; map; map = map->previous) {
        if (++seen > count || map->next != next) return false;
        next = map;
    }
    if (seen != count) return false;
    for (auto& map : records) map.release();
    state.head.reset(head);
    state.count = count;
    state.next_id = next_id;
    return true;
}

void Seemap_SwapArchive(BytemapSaveState& state) {
    auto* old_head = bytemap_head();
    bytemap_head() = state.head.release();
    state.head.reset(old_head);
    std::swap(bytemap_count(), state.count);
    std::swap(next_bytemap_id(), state.next_id);
}

void Seemap_Init() {
    bytemap_head() = nullptr;
    bytemap_count() = 0;
    next_bytemap_id() = 0;
}

SEEMAP* Seemap_Get(SEEMAP* result) {
    for (auto& slot : result->slots) {
        if (!bytemap_head() || bytemap_head()->used == 255U) {
            auto* map = static_cast<BYTEMAP*>(dk_malloc(sizeof(BYTEMAP)));
            if (!map) assume(0x26, original_data::str_005DBAD4, original_data::str_005DBACC);
            *map = {};
            map->id = next_bytemap_id()++;
            append(map);
            ++bytemap_count();
        }
        auto* map = bytemap_head();
        std::uint32_t mask = 1;
        while (mask <= 128U && (map->used & mask)) mask <<= 1U;
        if (mask > 128U) {
            error_file() = original_data::str_005DBAF8;
            error_line() = 0x81;
            ::dk::_error(
                4, original_data::str_005DBB1C, &slot, slot.map, map->used);
            continue;
        }
        slot.map = map;
        slot.mask = static_cast<std::uint8_t>(mask);
        for (auto& cell : map->cells) cell &= static_cast<std::uint8_t>(~mask);
        map->used |= mask;
    }
    result->teams = 0;
    result->x = 0;
    result->y = 0;
    result->radius = 0;
    return result;
}

void Seemap_Unget(SEEMAP* value) {
    for (const auto& slot : value->slots) {
        auto* map = slot.map;
        if (!map) assume(0x88, original_data::str_005DBB64, original_data::str_005DBB5C);
        if (!(map->used & slot.mask)) assume(0x89, original_data::str_005DBBA0, original_data::str_005DBB88);
        map->used &= ~static_cast<std::uint32_t>(slot.mask);
        if (!map->used) {
            unlink(map);
            void* allocation = map;
            dk_free(&allocation);
            --bytemap_count();
        } else if (map->next) {
            unlink(map);
            append(map);
        }
    }
}

std::uint8_t* Seemap_Bytemap(BYTEMAP* map) {
    if (!map) assume(0xB7, original_data::str_005DBBCC, original_data::str_005DBBC4);
    return map->cells;
}

void Save_GetBytemaps() {
    // Unmigrated sweep owners still use legacy IDs to reference these records.
    for (auto* map = bytemap_head(); map; map = map->previous) {
        Save_Block_(3, map, bytemap_tag, sizeof(BYTEMAP));
    }
}

} // namespace dk
