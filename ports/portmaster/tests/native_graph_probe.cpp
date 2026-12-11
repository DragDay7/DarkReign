#include "render/backbuf.h"
#include "render/cursor.h"
#include "render/font.h"
#include "render/graph.h"
#include "platform/mouse.h"
#include "tactics_setup.h"
#include "io/tftact.h"
#include "user_profile.h"
#include "render/video.h"

#include <algorithm>
#include <cstdio>
#include <numeric>
#include <stdexcept>
#include <string_view>

namespace {
using namespace dk;

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

void check_stock_pcx() {
    constexpr auto path = "$GAME\\GrApHiCs\\perfpal.pcx";
    int width{}, height{};
    require(Graph_LoadPCXSize(path, &width, &height) && width == 354 && height == 428,
            "Stock indexed PCX dimensions");
    TILE_BITMAP bitmap{};
    require(Graph_BmpCreate(&bitmap, width, height, nullptr), "Allocate indexed bitmap");
    require(Graph_LoadPCXBitmap(path, &bitmap), "Decode stock indexed PCX");
    const auto* pixels = bitmap.pixels.get();
    require(std::accumulate(pixels, pixels + width * height, 0U) == 0x2ea916, "Stock PCX pixels");
    std::uint8_t palette[768]{};
    require(Graph_LoadPCXPalette(path, palette) &&
            std::accumulate(std::begin(palette), std::end(palette), 0U) == 0x2a1f,
            "Stock PCX palette");
    Graph_BmpDispose(&bitmap);
}

void check_stock_font() {
    portmaster::seed_tactics_paths();
    portmaster::seed_user_profile();
    require(Textfile_ParseINI(portmaster::user_profile_name), "Read engine font paths");
    Font_ModuleInit();
    Font_Init(0x3C00);
    constexpr auto path = "$GAME/shell/font12.pcx";
    require(Font_Open(path, 0) && Font_Width("Dark Reign", 0) == 53 && Font_Height(0) == 14,
            "Stock font sheet and glyph metrics");
    TILE_BITMAP frame{};
    require(Graph_BmpCreate(&frame, 60, 16, nullptr), "Allocate font draw target");
    auto* colors = reinterpret_cast<std::uint8_t*>(va_to_addr(0x0076A000U));
    for (unsigned i = 0; i < 256; ++i) colors[i] = static_cast<std::uint8_t>(i);
    const GRAPH_CLIP_RECT clip{0, 0, 60, 16};
    Font_XPrint(2, 1, "Dark Reign", 0, 0, colors, &clip, &frame);
    const auto* pixels = frame.pixels.get();
    require(std::any_of(pixels, pixels + 60 * 16, [](auto index) { return index != 0; }),
            "Draw stock Latin glyphs via checked palette page");
    Graph_BmpDispose(&frame);
    Font_Shutdown();
    Font_ModuleShutdown();
}

void check_backbuffer() {
    struct Cleanup {
        ~Cleanup() { Cursor_Done(); Mouse_Done(); Backbuf_Done(); Video_DestroyWindow(); }
    } cleanup;
    VideoWindowOptions options{};
    options.allocate_offscreen = +[](std::size_t size) {
        if (size > UINT32_MAX) throw std::bad_alloc();
        return static_cast<std::uint8_t*>(dk_malloc(static_cast<std::uint32_t>(size)));
    };
    options.release_offscreen = +[](std::uint8_t* ptr) noexcept {
        void* data = ptr;
        dk_free(&data);
    };
    auto* window = Video_CreateWindow("Dark Reign indexed graph probe", options);
    if (!window) throw std::runtime_error(Video_LastPresentationError());
    require(Video_Init(window, 640, 480, 8, 1) != 0, "Initialize indexed video");
    require(Graph_ScreenOpen(), "Initialize cursor background surface");
    Mouse_Init();
    Cursor_Init();
    require(Cursor_Load("$GAME/graphics/intface/mouse.crs") && Cursor_NrCursors() == 58 &&
            Cursor_SetCursor(55), "Load and select the original shell cursor");
    Mouse_SetPosition(20, 20);
    Mouse_Show();
    TILE_BITMAP* cursor{};
    int x{}, y{};
    Mouse_Cursor(&cursor, &x, &y);
    require(cursor && cursor->width == 32 && cursor->height == 32 && x == 18 && y == 18,
            "Original cursor hotspot and checked bitmap");
    Backbuf_Init();
    auto* back = Backbuf_GetBackbuffer();
    const auto& memory = portmaster::EnginePlatform::current().memory();
    const auto offscreen = memory.encode(Video_OffScreenPtr());
    require(memory.encode(back->pixels.get()) == offscreen && back->width == 640 && back->height == 480,
            "Graph and video must share the same arena surface");
    require(Video_Initialize(window, 640, 480, 8, 1) < 0 &&
            memory.encode(Backbuf_GetBackbuffer()->pixels.get()) == offscreen,
            "Reinitialization must not retire a borrowed offscreen surface");
    GRAPH_CLIP_RECT clip{2, 1, 3, 2};
    Graph_BmpFilledBox(back, &clip, nullptr, 0, 0, 9, 6, 7);
    require(back->pixels[1 * 640 + 2] == 7 && back->pixels[2 * 640 + 4] == 7 &&
            back->pixels[1 * 640 + 1] == 0 && back->pixels[3 * 640 + 2] == 0,
            "Indexed clipping against live backbuffer");
    Graph_PageUpdate();
    back = Backbuf_GetBackbuffer();
    require(std::all_of(back->pixels.get() + 18 * 640 + 18, back->pixels.get() + 18 * 640 + 50,
                        [](auto pixel) { return pixel == 0; }) &&
            Video_LastPresentationError().empty(), "Present cursor without altering saved indexed background");
    Backbuf_Done();
    Video_DestroyWindow();
    bool retired = false;
    try { memory.resolve(offscreen, 1); }
    catch (const std::out_of_range&) { retired = true; }
    require(retired, "Video did not release its arena surface");
}
}

int main(int argc, char** argv) {
    if (argc != 2 && (argc != 3 || std::string_view(argv[2]) != "--window")) {
        std::fputs("usage: native-graph-probe <gamedata> [--window]\n", stderr);
        return 2;
    }
    try {
        dk::portmaster::EnginePlatform engine(argv[1]);
        check_stock_pcx();
        check_stock_font();
        std::puts("PASS native Graph stock PCX pixels, palette and shell font blit");
        if (argc == 3) {
            check_backbuffer();
            std::puts("PASS translated Graph and video share an arena-backed surface");
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
