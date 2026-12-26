#include "render/palstuff.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#ifdef _WIN32
#include <io.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "core/debug.h"
#include "core/error.h"
#include "core/tlog.h"

#include "core/dk_numeric.h"
#include "io/packman.h"
#include "render/enhanced_visuals.h"

#include <algorithm>
#include <cstring>

namespace dk {
namespace {

const std::int32_t* pack_class_storage{};
inline auto& pack_class() noexcept { return pack_class_storage; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }
inline auto& shade_palette() noexcept { return ::dk::active_shade_palette; }


void error(int severity, const char* file, int line, const char* format, const char* filename) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(severity, format, filename);
}

template<class Transfer>
void palette_blocks(const Transfer& transfer) {
    for (auto* component : {palette_components.red, palette_components.green, palette_components.blue,
                            radar_components.red, radar_components.green, radar_components.blue})
        transfer(component, 0x100);
    transfer(rgb555_palette_indices, sizeof(rgb555_palette_indices));
    transfer(reinterpret_cast<std::uint8_t*>(palette_blend_weights), sizeof(palette_blend_weights));
    transfer(shade_palette(), shade_palette_bytes);
    transfer(terrain_blend_low, terrain_blend_bytes);
    transfer(terrain_blend_high, terrain_blend_bytes);
}

void setup_phong_shade() {
    auto* divisions = phong_tables.divisions;
    for (int i = -4096; i < 4096; ++i) divisions[i + 4096] = i / 24;
    auto* shades = phong_tables.shades;
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            const auto value = ftol_low_word((x + y - 128) * 70.4 * -0.0078125 + 32.0);
            shades[y * 256 + x] = static_cast<std::uint8_t>(std::clamp(value, 0, 63));
        }
    }
}

} // namespace

void PalStuff_SetPackClass(const std::int32_t* class_id) {
    if (!class_id) {
        ::dk::Debug_Assert(
            0x20, original_data::str_005C2E88, original_data::str_005C2E80);
    }
    pack_class() = class_id;
}

void Palstuff_SetupPhongShade() {
    setup_phong_shade();
}

void Palstuff_ComputeGrey() {
    const auto* lookup = rgb555_palette_indices;
    for (int i = 0; i < 256; ++i) {
        const auto r = palette_components.red[i];
        const auto g = palette_components.green[i];
        const auto b = palette_components.blue[i];
        (::dk::palette_remaps + 0x800)[i] = static_cast<std::uint8_t>(i);
        (::dk::palette_remaps + 0x900)[i] = static_cast<std::uint8_t>(ftol_low_word((r * 0.4 + g * 0.4 + b * 0.2) * 0.25));
        const auto intensity = (r + g + b) / 6;
        const auto rr = intensity << 10;
        const auto gg = intensity << 5;
        (::dk::palette_remaps + 0xA00)[i] = lookup[rr];
        (::dk::palette_remaps + 0xB00)[i] = lookup[intensity];
        (::dk::palette_remaps + 0xC00)[i] = lookup[gg];
        (::dk::palette_remaps + 0xD00)[i] = lookup[intensity | gg];
        (::dk::palette_remaps + 0xE00)[i] = lookup[intensity | rr];
        (::dk::palette_remaps + 0xF00)[i] = lookup[rr | gg];
        const auto component = [](int c) { return ftol_low_word((c * 0.5 + 32.0) * 0.5); };
        (::dk::palette_remaps + 0x1000)[i] = lookup[(component(r) << 10) | (component(b) << 5) | component(g)];
    }
}

void Palstuff_SetupRadarTbl() {
    auto* table = radar_sweep_colors;
    std::fill_n(table, 256, std::uint8_t{17});
    std::fill_n(table + 256, 264, std::uint8_t{19});
    for (int i = 0; i < 8; ++i) table[256 + i] = static_cast<std::uint8_t>(17 + i);
    table[264] = 21;
    table[265] = 19;
    for (int i = 0; i < 256; ++i) {
        (::dk::palette_remaps + 0x1100)[i] = static_cast<std::uint8_t>(i);
        const auto base = std::clamp(((radar_components.red[i] + radar_components.green[i]) * 4 +
                                      radar_components.blue[i] * 2) / 10, 0, 31);
        for (int j = 1; j <= 7; ++j) {
            const auto shade = base + (31 - base) * j / 7;
            (::dk::palette_remaps + 0x1200)[(j - 1) * 256 + i] = rgb555_palette_indices[shade * 1057];
        }
    }
}

int Palstuff_IsValid(const char* filename) {
    const auto fd = ::dk::OPEN(filename, 0x8000);
    if (fd == -1) return 0;
    const auto read = &::_read;
    char signature[4];
    int version = 0;
    if (read(fd, signature, 4) == 4 && !std::memcmp(signature, original_data::str_005C2EB0, 4)) read(fd, &version, 4);
    ::_close(fd);
    return version == 0x102;
}

int Palstuff_Init(const char* filename) {
    auto* file = PackMan_OpenFile(filename, pack_class());
    if (!file) error(0, original_data::str_005C2EB8, 0xF3, original_data::str_005C2EE0, filename);
    char signature[4];
    if (PackMan_ReadFile(signature, 4, file) != 4 || std::memcmp(signature, original_data::str_005C2EF8, 4)) {
        error(4, original_data::str_005C2F00, 0xF9, original_data::str_005C2F28, filename);
    }
    int version = 0;
    PackMan_ReadFile(&version, 4, file);
    if (version != 0x102) error(4, original_data::str_005C2F4C, 0x11A, original_data::str_005C2F74, filename);
    else {
        palette_blocks([file](void* buffer, unsigned size) { PackMan_ReadFile(buffer, size, file); });
        foliage::invalidate_poses();
    }
    PackMan_CloseFile(file);
    setup_phong_shade();
    Palstuff_ComputeGrey();
    Palstuff_SetupRadarTbl();
    return 1;
}

void Palstuff_Save(const char* filename) {
    const auto fd = ::dk::OPEN(filename, 0x8301, 0x180);
    if (fd == -1) error(1, original_data::str_005C2FA0, 0x144, original_data::str_005C2FC8, filename);
    const auto write = &::_write;
    constexpr int version = 0x102;
    write(fd, original_data::str_005C2FE0, 4);
    write(fd, &version, 4);
    palette_blocks([fd, write](const void* buffer, unsigned size) { write(fd, buffer, size); });
    ::_close(fd);
}

} // namespace dk
