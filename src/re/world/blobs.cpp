#include "world/blobs.h"
#include "core/dk_globals.h"

#include "core/nrutil.h"

#include <algorithm>

namespace dk {
namespace {

constexpr std::uint16_t uncolored = 2001;
BLOB_POINT* free_points_storage{};
inline auto& free_points() noexcept { return free_points_storage; }
int point_count_storage{};
inline auto& point_count() noexcept { return point_count_storage; }
int region_count_storage{};
inline auto& region_count() noexcept { return region_count_storage; }
inline auto& regions() noexcept { return blob_regions; }

void blank(BLOB_REGION& region) {
    region.count = 0;
    region.min_row = region.min_col = 1000;
    region.max_row = region.max_col = -1;
    region.sum_row = region.sum_col = 0;
}

void update(BLOB_REGION& region, int row, int col) {
    ++region.count;
    region.min_col = std::min(region.min_col, col);
    region.max_col = std::max(region.max_col, col);
    region.min_row = std::min(region.min_row, row);
    region.max_row = std::max(region.max_row, row);
    region.sum_row += row;
    region.sum_col += col;
}

bool keep(const BLOB_REGION& region) {
    return region.count >= 50 && region.count <= 150 &&
           region.aspect >= 0.55 && region.aspect <= 1.7 &&
           region.density >= 0.65 && region.density <= 1.001 &&
           region.max_row - region.min_row <= 20 && region.max_col - region.min_col <= 20;
}

BLOB_POINT* push_point(BLOB_POINT* top, int row, int col) {
    auto* node = free_points();
    if (node) free_points() = node->next;
    else {
        node = static_cast<BLOB_POINT*>(dk_malloc(sizeof(BLOB_POINT)));
        ++point_count();
    }
    *node = {static_cast<std::uint16_t>(row), static_cast<std::uint16_t>(col), top};
    return node;
}

void flood(std::uint16_t** band, int row, int col, std::uint16_t from, std::uint16_t to,
           int rows, int columns, BLOB_REGION* region) {
    band[row][col] = to;
    auto* pending = push_point(nullptr, row, col);
    while (pending) {
        auto* node = pending;
        pending = node->next;
        const int y = node->row;
        const int x = node->col;
        if (region) update(*region, y, x);
        const auto visit = [&](int ty, int tx) {
            if (band[ty][tx] == from) {
                band[ty][tx] = to;
                pending = push_point(pending, ty, tx);
            }
        };
        if (x > 0) visit(y, x - 1);
        if (y > 0) visit(y - 1, x);
        if (x < columns - 1) visit(y, x + 1);
        if (y < rows - 1) visit(y + 1, x);
        node->next = free_points();
        free_points() = node;
    }
}

void threshold(const std::uint16_t* const* input, std::uint16_t** output, int low, int high, int rows, int cols) {
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const int value = input[y][x];
            output[y][x] = value >= low && value <= high ? uncolored : 0;
        }
    }
}

} // namespace

void Blobs_Init() {
    free_points() = nullptr;
    point_count() = 0;
}

void Blobs_Shutdown() {
    while (auto* node = free_points()) {
        free_points() = node->next;
        void* allocation = node;
        dk_free(&allocation);
        --point_count();
    }
}

std::uint16_t** Blobs_New_Single_Band(int rows, int columns) {
    return reinterpret_cast<std::uint16_t**>(NR_Smatrix(0, rows - 1, 0, columns - 1));
}

void Blobs_Single_Band_Delete(std::uint16_t** band, int rows, int columns) {
    NR_Free_Smatrix(reinterpret_cast<std::int16_t**>(band), 0, rows - 1, 0, columns - 1);
}

void Blobs_Do_Threshholding(const std::uint16_t* const* input, std::uint16_t** output,
                                       int low, int high, int rows, int columns) {
    threshold(input, output, low, high, rows, columns);
}

void Blobs_Update_Region(int row, int col, int region) {
    update(regions()[region], row, col);
}

void Blobs_Compute_Blob_Data(int index) {
    auto& region = regions()[index];
    if (!region.count) return;
    const auto rows = region.max_row - region.min_row + 1;
    const auto cols = region.max_col - region.min_col + 1;
    region.aspect = static_cast<float>(static_cast<double>(rows) / cols);
    region.center_row = static_cast<float>(static_cast<double>(region.sum_row) / region.count);
    region.center_col = static_cast<float>(static_cast<double>(region.sum_col) / region.count);
    const auto area = rows * cols;
    if (area > 1) region.density = static_cast<float>(static_cast<double>(region.count) / static_cast<float>(area));
}

int Blobs_Keep_Blob(int index) {
    return keep(regions()[index]);
}

void Blobs_Color(std::uint16_t** band, int row, int col, std::uint16_t label, int rows, int columns) {
    flood(band, row, col, uncolored, label, rows, columns, &regions()[label - 1]);
}

void Blobs_Uncolor(std::uint16_t** band, int row, int col, std::uint16_t label, int rows, int columns) {
    flood(band, row, col, label, 0, rows, columns, nullptr);
}

void Blobs_Blank_Region(int index) {
    blank(regions()[index]);
}

void Blobs_Find_Connected_Regions(std::uint16_t** band, int filter, int rows, int columns) {
    region_count() = 0;
    std::uint16_t label = 1;
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            if (band[y][x] != uncolored) continue;
            blank(regions()[region_count()]);
            Blobs_Color(band, y, x, label, rows, columns);
            Blobs_Compute_Blob_Data(label - 1);
            if (filter && !keep(regions()[label - 1])) {
                Blobs_Uncolor(band, y, x, label, rows, columns);
                continue;
            }
            ++region_count();
            if (++label > 2000) label = 1;
        }
    }
}

std::uint16_t** Blobs_Find_Blobs(const std::uint16_t* const* input, int low, int high,
                                           int filter, int rows, int columns) {
    auto** copy = reinterpret_cast<std::uint16_t**>(NR_Smatrix(0, rows - 1, 0, columns - 1));
    auto** output = reinterpret_cast<std::uint16_t**>(NR_Smatrix(0, rows - 1, 0, columns - 1));
    for (int y = 0; y < rows; ++y) std::copy_n(input[y], std::max(0, columns), copy[y]);
    threshold(copy, output, low, high, rows, columns);
    Blobs_Find_Connected_Regions(output, filter, rows, columns);
    NR_Free_Smatrix(reinterpret_cast<std::int16_t**>(copy), 0, rows - 1, 0, columns - 1);
    return output;
}

} // namespace dk
