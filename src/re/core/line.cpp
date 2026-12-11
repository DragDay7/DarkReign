#include "core/line.h"
#include "core/debug.h"
#include "core/error.h"
#include "core/tlog.h"

#include "core/dk_globals.h"

#include <algorithm>
#include <bit>
#include <cmath>

#pragma intrinsic(sqrt, floor)

namespace dk {
namespace {



void allocation_error(const char* file, int line, const char* message) {
    ::dk::g_error_file = file;
    ::dk::g_error_line = line;
    ::dk::_error(3, message);
}

void log_location(const char* file, int line) {
    ::dk::g_trace_file = file;
    ::dk::g_trace_line = line;
}

bool on_map(int x, int y) {
    return x >= 0 && x < map_width() && y >= 0 && y < map_height();
}

MAPCELL* element(int x, int y, const char* file, int line) {
    if (on_map(x, y)) return &map_rows()[y][x];
    if (line_element_warning() == 0) {
        ::dk::Debug_CallStackDump();
        log_location(original_data::str_005E5C50, 0xE4);
        ::dk::tlog(1, original_data::str_005E5C74, x, y, file, line);
        line_element_warning() = 1;
    }
    return map_rows()[0];
}

int hyp(int x, int y, const char* file, int line) {
    if (on_map(x, y)) return line_hyp_rows()[y][x];
    if (line_hyp_warning() == 0) {
        log_location(original_data::str_005E5CAC, 0xFA);
        ::dk::tlog(1, original_data::str_005E5CD0, x, y, file, line);
        line_hyp_warning() = 1;
    }
    return line_hyp_rows()[0][0];
}

int wrap(std::uint32_t value) {
    return std::bit_cast<int>(value);
}

int subtract(int a, int b) {
    return wrap(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

int add(int a, int b) {
    return wrap(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

int abs_native(int value) {
    return value < 0 ? subtract(0, value) : value;
}

int rounded_hyp(int square_sum) {
    // The original stores the scaled distance as binary64 before flooring.
    const volatile double scaled = std::sqrt(static_cast<double>(square_sum)) * 100.0;
    return static_cast<int>(std::floor(scaled));
}

} // namespace

// 0x0046C1D0
void Line_Init() {
    if (line_initialized() != 0) {
        log_location(original_data::str_005E5B58, 0x4D);
        ::dk::tlog(1, original_data::str_005E5B7C);
        return;
    }
    map_rows() = static_cast<MAPCELL**>(dk_calloc(static_cast<std::size_t>(map_height()), sizeof(MAPCELL*)));
    if (!map_rows()) allocation_error(original_data::str_005E5A90, 0x23, original_data::str_005E5AB4);
    for (int y = 0; y < map_height(); ++y) {
        map_rows()[y] = static_cast<MAPCELL*>(dk_calloc(static_cast<std::uint32_t>(map_width()), sizeof(MAPCELL)));
        if (!map_rows()[y]) allocation_error(original_data::str_005E5AC4, 0x2B, original_data::str_005E5AE8);
    }
    line_hyp_rows() = static_cast<int**>(dk_calloc(static_cast<std::size_t>(map_height()), sizeof(int*)));
    if (!line_hyp_rows()) allocation_error(original_data::str_005E5AF8, 0x33, original_data::str_005E5B1C);
    for (int y = 0; y < map_height(); ++y) {
        line_hyp_rows()[y] = static_cast<int*>(dk_calloc(static_cast<std::uint32_t>(map_width()), 4));
        if (!line_hyp_rows()[y]) allocation_error(original_data::str_005E5B28, 0x3B, original_data::str_005E5B4C);
    }
    for (std::uint32_t y = 0; y < static_cast<std::uint32_t>(std::max(map_height(), 0)); ++y) {
        for (std::uint32_t x = 0; x < static_cast<std::uint32_t>(std::max(map_width(), 0)); ++x) {
            line_hyp_rows()[y][x] = rounded_hyp(wrap(x * x + y * y));
        }
    }
    line_initialized() = 1;
}

// 0x0046C3D0
void Line_Closedown() {
    if (line_initialized() != 1) return;
    for (int y = 0; y < map_height(); ++y) {
        dk_free(reinterpret_cast<void**>(&map_rows()[y]));
        dk_free(reinterpret_cast<void**>(&line_hyp_rows()[y]));
    }
    dk_free(reinterpret_cast<void**>(&map_rows()));
    dk_free(reinterpret_cast<void**>(&line_hyp_rows()));
    line_initialized() = 0;
}

// 0x0046C430; the two major axes use different accumulator thresholds.
int Line_Seen(int x, int y, int z, int target_x, int target_y, int target_z) {
    const auto dx = subtract(target_x, x);
    const auto dy = subtract(target_y, y);
    const auto width = abs_native(dx);
    const auto height = abs_native(dy);
    const auto distance = hyp(width, height, original_data::str_005E5B9C, 0x82);
    if (width <= 1 && height <= 1) return 1;
    const int slope = wrap(static_cast<std::uint32_t>(subtract(target_z, z)) * 10000U) / distance;
    const bool x_major = width > height;
    const int major = x_major ? width : height;
    const int minor = x_major ? height : width;
    const int step_x = dx < 0 ? -1 : 1;
    const int step_y = dy < 0 ? -1 : 1;
    int traveled_x = 0;
    int traveled_y = 0;
    int error = 0;
    for (int i = 0; i <= major; ++i) {
        const auto terrain = element(x, y, x_major ? original_data::str_005E5BC0 : original_data::str_005E5C08, x_major ? 0xA0 : 0xB6);
        const auto traveled = hyp(abs_native(traveled_x), abs_native(traveled_y),
                                  x_major ? original_data::str_005E5BE4 : original_data::str_005E5C2C, x_major ? 0xA2 : 0xB8);
        const int view_height = wrap(static_cast<std::uint32_t>(z) * 100U +
            static_cast<std::uint32_t>(wrap(static_cast<std::uint32_t>(traveled) * static_cast<std::uint32_t>(slope)) / 100));
        if (view_height < static_cast<int>(terrain->height_word & 31U) * 100) return 0;

        error = wrap(static_cast<std::uint32_t>(error) + static_cast<std::uint32_t>(minor));
        if (x_major) {
            if (error > major) {
                error = subtract(error, major);
                y = add(y, step_y);
                traveled_y = add(traveled_y, step_y);
            }
            x = add(x, step_x);
            traveled_x = add(traveled_x, step_x);
        } else {
            if (error > 0) {
                error = subtract(error, major);
                x = add(x, step_x);
                traveled_x = add(traveled_x, step_x);
            }
            y = add(y, step_y);
            traveled_y = add(traveled_y, step_y);
        }
    }
    return 1;
}

// 0x0046C980
void Line_OnMap(int* x, int* y) {
    *x = std::max(*x, 0);
    *y = std::max(*y, 0);
    *x = std::min(*x, subtract(map_width(), 1));
    *y = std::min(*y, subtract(map_height(), 1));
}

// 0x0046C9C0
MAPCELL* Line_GetElement(int x, int y, const char* file, int line) {
    return element(x, y, file, line);
}

// 0x0046CA60
int Line_GetHyps(int x, int y, const char* file, int line) {
    return hyp(x, y, file, line);
}

} // namespace dk
