#include "render/pcx.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "core/error.h"

#include "render/backbuf.h"
#include "render/graph.h"
#include "core/utils.h"

namespace dk {
namespace {

inline const char*& error_file() noexcept { return ::dk::g_error_file; }
inline int& error_line() noexcept { return ::dk::g_error_line; }


template<class... Args>
void error(int severity, const char* file, int line, const char* message, Args... args) {
    error_file() = file;
    error_line() = line;
    ::dk::_error(severity, message, args...);
}

bool read_size(const char* path, int& width, int& height) {
    return Graph_LoadPCXSize(path, &width, &height) != 0;
}

bool allocate(TILE_BITMAP* bitmap, int width, int height) {
    return Graph_BmpCreate(bitmap, width, height, nullptr) != 0;
}

void read_bitmap(const char* path, TILE_BITMAP* bitmap) {
    Graph_LoadPCXBitmap(path, bitmap);
}

} // namespace

int Pcx_LoadToBitmap(const char* root, const char* name, TILE_BITMAP* bitmap, int width, int height) {
    char path[260];
    Utils_MakeFN(path, root, name, original_data::str_005E6D38, original_data::str_005E6D34, original_data::str_005E6D30);
    int actual_width = 0;
    int actual_height = 0;
    if (!read_size(path, actual_width, actual_height)) error(0, original_data::str_005E6D3C, 0x2A, original_data::str_005E6D5C, path);
    if (width && height && (width != actual_width || height != actual_height)) {
        error(4, original_data::str_005E6D6C, 0x33, original_data::str_005E6D8C, width, height, actual_width, actual_height);
    }
    if (!allocate(bitmap, actual_width, actual_height)) error(3, original_data::str_005E6DC4, 0x3A, original_data::str_005E6DE4, path);
    read_bitmap(path, bitmap);
    return 1;
}

int Pcx_LoadToScreen(const char* root, const char* name) {
    char path[260];
    Utils_MakeFN(path, root, name, original_data::str_005E6DF8, original_data::str_005E6DF4, original_data::str_005E6DF0);
    int width = 0;
    int height = 0;
    if (!read_size(path, width, height)) error(0, original_data::str_005E6DFC, 0x57, original_data::str_005E6E1C, path);
    if (width != 640 || height != 480) error(4, original_data::str_005E6E2C, 0x5D, original_data::str_005E6E4C, width, height);
    std::uint8_t palette[256 * 3]{};
    Graph_PaletteSet(palette, 0, 256);
    Graph_LoadPCXPalette(path, palette);
    read_bitmap(path, Backbuf_GetBackbuffer());
    Graph_PageUpdate();
    Graph_PaletteSet(palette, 0, 256);
    return 1;
}

int Pcx_LoadToNewBitmap(const char* root, const char* name, TILE_BITMAP* bitmap) {
    char path[260];
    Utils_MakeFN(path, root, name, original_data::str_005E6E8C, original_data::str_005E6E88, original_data::str_005E6E84);
    int width = 0;
    int height = 0;
    if (!read_size(path, width, height)) error(0, original_data::str_005E6E90, 0x78, original_data::str_005E6EB0, path);
    allocate(bitmap, width, height);
    read_bitmap(path, bitmap);
    return 1;
}

} // namespace dk
