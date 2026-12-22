#include "world/cre.h"
#include "core/dk_data.h"
#include <cstdio>
#include "core/nrutil.h"
#include "core/tlog.h"

#include "world/blobs.h"
#include "core/dk_globals.h"
#include "core/line.h"
#include "world/map.h"

#include <algorithm>
#include <cstring>

namespace dk {
namespace {

CRE_MAP* regions_by_mobility_storage[16]{};
inline auto& regions_by_mobility() noexcept { return regions_by_mobility_storage; }
inline auto& mobility_count() noexcept { return ::dk::g_mobility_type_count; }


CRE_MAP* allocate_map(int height) {
    auto* map = static_cast<CRE_MAP*>(dk_malloc(sizeof(CRE_MAP)));
    map->row_count = height;
    map->rows = reinterpret_cast<CRE_ROW**>(::dk::NR_Ptr_Vector(0, height - 1));
    for (int y = 0; y < height; ++y) map->rows[y] = static_cast<CRE_ROW*>(dk_malloc(sizeof(CRE_ROW)));
    return map;
}

void delete_maps() {
    const auto free_words = &::dk::NR_Free_Svector;
    const auto free_rows = &::dk::NR_Free_Ptr_Vector;
    for (auto& map : regions_by_mobility()) {
        if (!map) continue;
        for (int y = 0; y < map->row_count; ++y) {
            auto& row = map->rows[y];
            if (!row) continue;
            free_words(reinterpret_cast<std::int16_t*>(row->words), 0, row->word_count - 1);
            dk_free(reinterpret_cast<void**>(&row));
        }
        free_rows(reinterpret_cast<void**>(map->rows), 0, map->row_count - 1);
        void* allocation = map;
        dk_free(&allocation);
        map = nullptr;
    }
}

} // namespace

CRE_MAP* CRE_Compress_Map(const std::uint16_t* const* rows, int height, int width) {
    auto* map = allocate_map(height);
    const auto make_words = &::dk::NR_Svector;
    auto* buffer = make_words(0, width * 2 - 1);
    for (int y = 0; y < height; ++y) {
        const auto* row = rows[y];
        int used = 0;
        std::uint16_t length = 0;
        std::uint16_t previous = 0;
        const auto write_run = [&] {
            buffer[used++] = length;
            buffer[used++] = previous;
        };
        for (int x = 0; x < width; ++x) {
            if (length && (row[x] != previous || length == 255)) {
                write_run();
                length = 0;
            }
            previous = row[x];
            ++length;
        }
        write_run();
        auto& compressed = *map->rows[y];
        compressed.word_count = used;
        compressed.words = reinterpret_cast<std::uint16_t*>(make_words(0, used - 1));
        std::memcpy(compressed.words, buffer, static_cast<unsigned>(used) * sizeof(*buffer));
    }
    ::dk::NR_Free_Svector(buffer, 0, width * 2 - 1);
    return map;
}

std::uint16_t CRE_Get_Value_For_X_Y(const CRE_MAP* map, int x, int y) {
    const auto& row = *map->rows[y];
    int last = -1;
    for (int i = 0; i < row.word_count - 1; i += 2) {
        last += row.words[i];
        if (last >= x) return row.words[i + 1];
    }
    return 0;
}

std::uint16_t CRE_Get_Region_For_X_Y(int mobility, int x, int y) {
    return CRE_Get_Value_For_X_Y(regions_by_mobility()[mobility], x, y);
}

void CRE_Generate_Effects_Connected_Regions() {
    Blobs_Init();
    std::fill_n(regions_by_mobility(), 16, nullptr);
    auto* input = Blobs_New_Single_Band(map_height(), map_width());
    std::uint16_t** output = nullptr;
    for (int mobility = 0; mobility < mobility_count(); ++mobility) {
        if (output) Blobs_Single_Band_Delete(output, map_height(), map_width());
        for (int y = 0; y < map_height(); ++y) {
            for (int x = 0; x < map_width(); ++x) {
                const auto& cell = *Line_GetElement(x, y, original_data::str_005C2040, 0x190);
                const auto effect = (cell.height_word >> 5U) & 31U;
                const auto type = effect == 31 ? cell.tile_variants & 15U : EFFECT_TYPE::first_overlay_row;
                const auto variant = effect == 31 ? (cell.tile_variants >> 6U) & 7U : effect;
                const auto row = type + variant / EFFECT_TYPE::variants_per_row;
                const auto column = variant % EFFECT_TYPE::variants_per_row;
                input[y][x] = movement_effects.types[mobility].passable[row][column];
            }
        }
        output = Blobs_Find_Blobs(input, 1, 300, 0, map_height(), map_width());
        regions_by_mobility()[mobility] = CRE_Compress_Map(output, map_height(), map_width());
    }
    if (output) Blobs_Single_Band_Delete(output, map_height(), map_width());
    Blobs_Single_Band_Delete(input, map_height(), map_width());
    Blobs_Shutdown();
}

int CRE_X_Y_Valid_For_Mobility(int mobility, int x, int y) {
    return CRE_Get_Value_For_X_Y(regions_by_mobility()[mobility], x, y) != 0;
}

void CRE_Delete_Effects_Connected_Regions() {
    delete_maps();
}

void CRE_Save(const char* filename) {
    auto* stream = std::fopen(filename, original_data::str_005C2064);
    if (!stream) return;
    const auto seek = &std::fseek;
    const auto tell = &std::ftell;
    const auto write = &std::fwrite;
    seek(stream, 0, 2);
    const auto start = tell(stream);
    int header[]{1, 0x100, 0};
    const int version = 2;
    write(header, 1, sizeof(header), stream);
    write(&version, 1, sizeof(version), stream);
    for (auto* map : regions_by_mobility()) {
        const int present = map != nullptr;
        write(&present, 1, sizeof(present), stream);
        if (!map) continue;
        write(&map->row_count, 1, sizeof(map->row_count), stream);
        for (int y = 0; y < map->row_count; ++y) {
            const auto& row = *map->rows[y];
            write(&row.word_count, 1, sizeof(row.word_count), stream);
            if (row.word_count > 0) write(row.words, row.word_count, sizeof(*row.words), stream);
        }
    }
    header[2] = tell(stream) - start - sizeof(header);
    seek(stream, start, 0);
    write(header, 1, sizeof(header), stream);
    std::fclose(stream);
}

void CRE_Init() {
    delete_maps();
    auto* stream = ::dk::FOPEN(
        ::dk::scenario_paths.map, original_data::str_005C2060);
    bool loaded = false;
    if (stream) {
        const auto read = &std::fread;
        const auto read_word = [&] {
            int word = 0;
            read(&word, 1, sizeof(word), stream);
            return word;
        };
        if (Map_FindBlock(stream, 1, 0x100) && read_word() == 2) {
            loaded = true;
            for (auto& map : regions_by_mobility()) {
                if (!read_word()) {
                    map = nullptr;
                    continue;
                }
                map = allocate_map(read_word());
                for (int y = 0; y < map->row_count; ++y) {
                    auto& row = *map->rows[y];
                    row.word_count = read_word();
                    row.words = nullptr;
                    if (row.word_count > 0) {
                        row.words = static_cast<std::uint16_t*>(dk_malloc(static_cast<unsigned>(row.word_count) * 2U));
                        read(row.words, row.word_count, sizeof(*row.words), stream);
                    }
                }
            }
        }
        std::fclose(stream);
    }
    if (!loaded) CRE_Generate_Effects_Connected_Regions();
}

void CRE_Shutdown() {
    delete_maps();
}

void CRE_Recalc() {
    delete_maps();
    CRE_Generate_Effects_Connected_Regions();
}

} // namespace dk
