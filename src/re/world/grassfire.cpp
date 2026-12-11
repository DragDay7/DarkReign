#include "world/grassfire.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/debug.h"
#include "core/error.h"
#include "core/nrutil.h"
#include "core/tlog.h"


#include <algorithm>
#include <utility>

namespace dk {
namespace {

inline auto& initialized() noexcept { return grassfire_initialized; }
inline auto& scratch_rows() noexcept { return grassfire_rows; }
inline auto& scratch_columns() noexcept { return grassfire_columns; }
inline auto& scratch() noexcept { return grassfire_scratch; }
inline auto& copy_allocation() noexcept { return grassfire_copy; }
inline auto& front_allocation() noexcept { return grassfire_front; }
inline auto& back_allocation() noexcept { return grassfire_back; }
inline const char*& trace_file() noexcept { return ::dk::g_trace_file; }
inline int& trace_line() noexcept { return ::dk::g_trace_line; }
inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


void assume(int line, const char* file, const char* condition) {
    ::dk::Debug_Assert(line, file, condition);
}

} // namespace

void Grassfire_Init(int rows, int columns) {
    if (initialized()) assume(0x4E, original_data::str_005E1A58, original_data::str_005E1A40);
    scratch_rows() = rows;
    initialized() = 1;
    scratch_columns() = columns;
    scratch() = ::dk::NR_Imatrix(0, rows - 1, 0, columns - 1);
    copy_allocation() = dk_malloc(static_cast<unsigned>(columns) * sizeof(int));
    front_allocation() = dk_malloc((static_cast<unsigned>(columns) + 2U) * sizeof(int));
    back_allocation() = dk_malloc((static_cast<unsigned>(columns) + 2U) * sizeof(int));
}

int Grassfire_Xform(const int* const* input, int** output, int value, int invert,
                              unsigned border, int connectivity, int rows, int columns) {
    if (!initialized()) assume(0x74, original_data::str_005E1A98, original_data::str_005E1A80);
    const auto cap = columns - 1;
    const auto boundary = ((border != 0) == (invert != 0)) ? cap : 0;
    if (rows != scratch_rows() || columns != scratch_columns()) {
        error_file() = original_data::str_005E1AC0;
        error_line() = 0x85;
        ::dk::_error(4, original_data::str_005E1AE8);
        return 0;
    }
    auto* front = static_cast<int*>(front_allocation());
    auto* back = static_cast<int*>(back_allocation());
    auto* copy = static_cast<int*>(copy_allocation());
    if (!front) assume(0x91, original_data::str_005E1B10, original_data::str_005E1B04);
    if (!back) assume(0x92, original_data::str_005E1B40, original_data::str_005E1B38);
    if (columns >= -1) std::fill_n(front, columns + 2, boundary);
    back[0] = back[columns + 1] = boundary;
    for (int row = 0; row < rows; ++row) {
        std::swap(front, back);
        front[0] = boundary;
        for (int col = 0; col < columns; ++col) {
            copy[col] = input[row][col];
            int distance = 0;
            if (static_cast<int>(copy[col] != value) != invert) {
                distance = std::min(back[col + 1] + 1, front[col] + 1);
                if (connectivity == 8) distance = std::min({distance, back[col] + 1, back[col + 2] + 1});
                distance = std::min(distance, cap);
            }
            front[col + 1] = distance;
            scratch()[row][col] = distance;
        }
    }
    if (columns >= 0) std::fill_n(front, columns + 1, boundary);
    for (int row = rows - 1; row >= 0; --row) {
        std::swap(front, back);
        for (int col = columns - 1; col >= 0; --col) {
            copy[col] = scratch()[row][col];
            auto distance = copy[col];
            if (distance) {
                distance = std::min({distance, front[col + 2] + 1, back[col + 1] + 1});
                if (connectivity == 8) distance = std::min({distance, back[col + 2] + 1, back[col] + 1});
                distance = std::min(distance, cap);
            }
            front[col + 1] = distance;
            output[row][col] = distance;
        }
    }
    return 0;
}

void Grassfire_Trash() {
    if (!initialized()) {
        trace_file() = original_data::str_005E1B98;
        trace_line() = 0x102;
        ::dk::tlog(1, original_data::str_005E1BC0);
        return;
    }
    initialized() = 0;
    dk_free(&copy_allocation());
    dk_free(&front_allocation());
    dk_free(&back_allocation());
    ::dk::NR_Free_Imatrix(
        scratch(), 0, scratch_rows() - 1, 0, scratch_columns() - 1);
}

} // namespace dk
