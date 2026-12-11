#include "render/pixmap.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/error.h"

#include "render/bmp.h"

namespace dk {
namespace {

inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }

struct BitmapError {
    int severity;
    int line;
    const char* file;
    const char* format;
};

constexpr BitmapError read_errors[]{
    {0, 0x2C, original_data::str_005C98AC, original_data::str_005C98D0},
    {4, 0x2F, original_data::str_005C98E4, original_data::str_005C9908},
    {4, 0x32, original_data::str_005C9924, original_data::str_005C9948},
    {4, 0x35, original_data::str_005C9974, original_data::str_005C9998},
};
constexpr BitmapError write_errors[]{
    {1, 0x57, original_data::str_005C9A10, original_data::str_005C9A34},
    {4, 0x5A, original_data::str_005C9A48, original_data::str_005C9A6C},
    {4, 0x5D, original_data::str_005C9A8C, original_data::str_005C9AB0},
    {4, 0x60, original_data::str_005C9AE0, original_data::str_005C9B04},
};

void error(const BitmapError& info, const char* filename) {
    error_file() = info.file;
    error_line() = info.line;
    ::dk::_error(
        info.severity, info.format, filename);
}

void report_status(unsigned status, const BitmapError (&errors)[4], const char* filename) {
    if (status == 0) return;
    error(errors[status <= 3 ? status - 1 : 3], filename);
}

} // namespace

void Pixmap_Init(PIXMAP* pixmap) {
    *pixmap = {};
}

int Pixmap_LoadBmp(PIXMAP* pixmap, const char* filename, int palette) {
    PIXMAP result{};
    int depth = 0;
    const auto status = BMP_Read(filename, &result.pixels,
                                                  palette ? &result.palette : nullptr,
                                                  &result.width, &result.height, &depth);
    report_status(status, read_errors, filename);
    if (depth != 8) error({4, 0x3B, original_data::str_005C99C4, original_data::str_005C99E8}, filename);
    *pixmap = result;
    return 1;
}

int Pixmap_SaveBmp(const PIXMAP* pixmap, const char* filename, int palette) {
    const auto status = BMP_Write(filename, pixmap->pixels,
        palette ? pixmap->palette : nullptr, pixmap->width, pixmap->height, 8);
    report_status(status, write_errors, filename);
    return 1;
}

void Pixmap_Free(PIXMAP* pixmap) {
    if (pixmap->pixels) dk_free(reinterpret_cast<void**>(&pixmap->pixels));
    pixmap->pixels = nullptr;
    if (pixmap->palette) dk_free(reinterpret_cast<void**>(&pixmap->palette));
    pixmap->palette = nullptr;
    pixmap->width = pixmap->height = 0;
}

} // namespace dk
