#include "core/dk_data.h"

#include "core/dk_pe32_loader.h"
#include "core/dk_structs.h"
#include "core/dk_globals.h"
#include "menus/mm_instant_chat_state.h"
#include "net/net_session.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace dk::original_data {

#include "dk_runtime_storage.inc"

// Independently addressed, zero-filled storage keeps string addresses stable
// for tables of pointers, without copying unrelated sections into the engine.
constexpr std::size_t runtime_string_capacity = 256;
#define STRING(name, va) char name[runtime_string_capacity]{};
#include "dk_runtime_strings.inc"
#undef STRING

namespace {

static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(int) == 4 && sizeof(unsigned) == 4);
static_assert(sizeof(float) == 4 && sizeof(double) == 8);
static_assert(offsetof(RadarConstants, reciprocal) == 48 && sizeof(RadarConstants) == 56);
static_assert(sizeof(PATH_POINT) == 8 && sizeof(PathDirection) == 2 && sizeof(VideoRect) == 16);

struct RuntimeString {
    std::uint32_t va;
    char* storage;
};

constexpr RuntimeString strings[]{
#define STRING(name, va) {va, name},
#include "dk_runtime_strings.inc"
#undef STRING
};

const char* ReadPointer(std::uint32_t va) {
    if (va == 0) return nullptr;
    const auto* entry = std::lower_bound(std::begin(strings), std::end(strings), va,
        [](const RuntimeString& row, std::uint32_t key) { return row.va < key; });
    if (entry == std::end(strings) || entry->va != va) {
        throw std::runtime_error("Pointer table references an undeclared PE string");
    }
    return entry->storage;
}

template<typename T>
void Read(const Pe32Image& image, std::uint32_t va, T& out) {
    static_assert(std::is_trivially_copyable_v<T>);
    if (!image.ReadBytes(va, &out, sizeof(T))) {
        throw std::runtime_error("PE data mapping is outside a decoded section");
    }
}

template<typename T>
T Read(const Pe32Image& image, std::uint32_t va) {
    T value{};
    Read(image, va, value);
    return value;
}

template<typename T, std::size_t N>
void ReadPointers(const Pe32Image& image, std::uint32_t va, std::array<T, N>& table) {
    for (auto& row : table) {
        const auto* name = ReadPointer(Read<std::uint32_t>(image, va));
        if constexpr (std::is_same_v<T, const char*>) {
            row = name;
            va += 4;
        } else if constexpr (std::is_same_v<T, LogCategory>) {
            row = {name, Read<std::uint32_t>(image, va + 4)};
            va += 8;
        } else if constexpr (std::is_same_v<T, IgiBitmapRecord>) {
            row = {name, Read<std::uint16_t>(image, va + 4),
                   Read<std::uint16_t>(image, va + 6), Read<std::int32_t>(image, va + 8)};
            va += 12;
        } else {
            static_assert(std::is_same_v<T, SaveType>);
            row = {name, Read<std::uint32_t>(image, va + 4),
                   Read<std::uint32_t>(image, va + 8), Read<std::uint32_t>(image, va + 12)};
            va += 16;
        }
    }
}

void ReadLayout(const Pe32Image& image) {
    constexpr std::array<std::uint32_t, 10> editor_art_addresses{
        0x006013D0, 0x00601410, 0x00601450, 0x00601494, 0x006014D8,
        0x0060151C, 0x0060155C, 0x00601598, 0x006015D4, 0x00601614,
    };
#define READ(name, va) Read(image, va, name)
#define READ_GRID(name, va, stride)                                            \
    for (std::uint32_t i = 0; i < name.size(); ++i) Read(image, va + i * stride, name[i])
#define READ_POINTERS(name, va, type) ReadPointers(image, va, name)
#define READ_INDIRECT(name, va) Read(image, Read<std::uint32_t>(image, va), name)
#define READ_STEPS(name, va)                                \
    for (std::size_t i = 2; i < std::size(name); ++i)         \
        Read(image, va + static_cast<std::uint32_t>((i - 2) * sizeof(name[0])), name[i])
#define READ_ART(name)                                                        \
    for (std::size_t i = 0; i < name.size(); ++i) Read(image, editor_art_addresses[i], name[i])
#include "dk_runtime_layout.inc"
#undef READ_ART
#undef READ_STEPS
#undef READ_INDIRECT
#undef READ_POINTERS
#undef READ_GRID
#undef READ
}

void RefreshSharedConsumers() {
    fog_shroud_enabled = shroud_enabled_initial;
    fog_visibility_enabled = fog_enabled_initial;
    terrain_shade_offsets = shade_offsets_initial;
    map_redraw_pending = view_redraw_initial;
    g_string_allocation_quantum = menu_string_quantum_initial;
    igi_viewport = std::bit_cast<GRAPH_CLIP_RECT>(igi_viewport_bounds);
    map_scratch_bitmap = {map_scratch_pixels, static_cast<std::uint32_t>(scratch_bitmap_dimensions[0]),
        scratch_bitmap_dimensions[1], scratch_bitmap_dimensions[2]};
    path_parent_steps = std::bit_cast<std::array<PATH_POINT, 8>>(path_neighbor_offsets_initial);
    path_min_cost = search_min_cost_initial;
    path_min_score = search_min_score_initial;
    phong_tables = std::bit_cast<PhongTables>(phong_shade_initial);
    g_retaliation_range = tactical_retaliation_range;
    g_rapid_defense_range = rapid_defense_range_initial;
    net_empty_slot = std::bit_cast<NET_SLOT_INFO>(net_empty_slot_initial);
    net_current_session = std::bit_cast<NET_SESSION_STATE>(net_initial_rules);
    mm_instant::lobby_player_colors = menu_player_colors;
}

} // namespace

bool LoadFromExecutable(const char* exe_path, std::string& error) {
    Pe32Image image;
    if (!image.Load(exe_path, error)) return false;
    try {
        for (const auto& entry : strings) {
            const auto text = image.ReadCString(entry.va);
            if (!text.data() || text.size() >= runtime_string_capacity) {
                throw std::runtime_error("Invalid string or string capacity in PE data mapping");
            }
            std::memcpy(entry.storage, text.data(), text.size() + 1);
        }
        ReadLayout(image);
        RefreshSharedConsumers();
    } catch (const std::runtime_error& failure) {
        error = failure.what();
        return false;
    }
    return true;
}

} // namespace dk::original_data
