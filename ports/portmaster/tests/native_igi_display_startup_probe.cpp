#include "render/blend.h"
#include "render/bmp.h"
#include "sim/build.h"
#include "render/font_records.h"
#include "ui/igi_display_records.h"
#include "ui/igidisp.h"
#include "core/line.h"
#include "world/map.h"
#include "platform/mouse.h"
#include "io/packman.h"
#include "render/palstuff.h"
#include "world/terrain.h"
#include "world/tile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace dk;
using namespace dk::portmaster;
constexpr LegacyWord definitions = 0x005D076CU, graphics = 0x0073F4B0U, frames = 0x00747084U;
constexpr LegacyWord clocks = 0x0073F680U, terrain_bitmap = 0x00747104U, minimap = 0x00747114U;
constexpr const char* hud_root = "dark/graphics/INTFACE/IGI/";

auto& memory() { return EnginePlatform::current().memory(); }
template<class T> T& cell(LegacyWord va) { return *memory().get(LegacyRef<T>{va}); }
TILE_BITMAP& bitmap(LegacyWord base, int i = 0) { return cell<TILE_BITMAP>(base + i * sizeof(TILE_BITMAP)); }
IGI_BitmapDefinition& definition(int i) {
    return cell<IGI_BitmapDefinition>(definitions + i * sizeof(IGI_BitmapDefinition));
}
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void released(LegacyWord address) {
    try { (void)memory().allocation_size({address}); }
    catch (const std::out_of_range&) { return; }
    throw std::runtime_error("HUD left an owned pixel allocation live");
}

void check_info() {
    Build_Init();
    auto* a = Build_NewType();
    auto* b = Build_NewType();
    require(a && b, "Real building definition table not available");
    a->resources[1].initial = 121;
    a->resources[0].sale_price = 40;
    b->resources[1].initial = -5;
    b->resources[0].sale_price = 143;
    IGI_InitDisplayInfo();
    require(cell<int>(0x00746F94U) == 121 && cell<int>(0x00746F98U) == 143 &&
            cell<std::uint8_t>(0x00746F90U) == 1 && cell<std::uint8_t>(0x00746F91U) == 1 &&
            cell<std::uint8_t>(0x00746A20U) == 71 && cell<std::uint16_t>(0x00746A2AU) == 284 &&
            cell<std::uint16_t>(0x00746A32U) == 696, "Display defaults or building resource maxima differ");
    Build_Close();
    IGI_InitDisplayInfo();
    require(!cell<int>(0x00746F94U) && !cell<int>(0x00746F98U), "Empty building rules retained maxima");
}

void check_pixels(const TILE_BITMAP& loaded, const char* name, int width, int height) {
    const auto path = std::string(hud_root) + name;
    std::uint8_t* stock = nullptr;
    int actual_width{}, actual_height{}, depth{};
    require(!BMP_Read(path.c_str(), &stock, nullptr, &actual_width, &actual_height, &depth), "Cannot verify stock bitmap");
    const bool exact = actual_width == width && actual_height == height && depth == 8 && loaded.width == width &&
        loaded.height == height && loaded.pixels && loaded.flags == 1 &&
        !std::memcmp(stock, loaded.pixels.get(), static_cast<std::size_t>(width) * height);
    void* allocation = stock;
    dk_free(&allocation);
    require(exact, "HUD stored the wrong dimensions, ownership or authored pixel indices");
}

void check_graphics() {
    using Path = char[0x104];
    std::strcpy(cell<Path>(0x0074E404U), "dark\\graphics\\INTFACE");
    std::strcpy(cell<char[13]>(0x0074D7C1U), "IGI");
    const auto original = definition(28).width;
    definition(28).width = original + 1;
    bool rejected = false;
    try { IGI_LoadDefinedBitmaps(); }
    catch (const std::runtime_error& error) {
        rejected = std::string_view(error.what()).starts_with("Incorrect stock HUD bitmap dimensions or depth");
    }
    definition(28).width = original;
    require(rejected, "Incorrect authored size was accepted");
    for (int i = 0; i < 29; ++i) require(!bitmap(graphics, i).pixels, "Failed bitmap set published partial state");

    cell<int>(0x0072BFE0U) = 1;
    IGI_LoadGraphics();
    for (int i = 0; i < 29; ++i) {
        const auto& d = definition(i);
        check_pixels(bitmap(graphics, i), d.name.get(), d.width, d.height);
    }
    for (int i = 0; i < 8; ++i) {
        char name[13] = "static00.bmp";
        name[7] = static_cast<char>('0' + i);
        check_pixels(bitmap(frames, i), name, 130, 127);
    }
    require(cell<LegacyWord>(0x0061B860U) && cell<int>(0x0061B848U) == 0x9600, "Stock font buffer not initialized");
    for (int i = 0; i < 3; ++i) {
        const auto& font = cell<FONT>(0x0072C000U + i * sizeof(FONT));
        require(font.pixels && font.width > 0 && font.height > 0, "Stock HUD font did not load");
    }
    const auto image_address = load_word(&bitmap(graphics).pixels);
    const auto frame_address = load_word(&bitmap(frames, 7).pixels);
    IGI_FreeGraphics();
    released(image_address);
    released(frame_address);
    require(!bitmap(graphics).pixels && !bitmap(frames, 7).pixels && !cell<LegacyWord>(0x0061B860U),
            "HUD graphics retained references after close");

    IGI_InitClocks();
    const auto& sweep = bitmap(clocks);
    require(sweep.width == 64 && sweep.height == 50 && !sweep.flags && sweep.pixels[25 * 64 + 32] == 0xFE &&
            sweep.pixels[32] == 0 && sweep.pixels[25 * 64 + 63] != sweep.pixels[25 * 64],
            "Clock radar did not use the stock 64x50 sweep");
    const auto clock_address = load_word(&sweep.pixels);
    IGI_DoneClocks();
    released(clock_address);
    IGI_DoneClocks();
}

void check_minimap(EnginePlatform& engine) {
    install_pack_io(engine);
    install_packman_io(engine);
    install_blend_bindings(engine);
    seed_packman_probe_paths();
    require(PackMan_Init(), "Cannot initialize stock terrain assets");
    auto* sprites = &cell<std::int32_t>(0x0074D6A8U);
    require(PackMan_RegisterClass("sprites", sprites), "Cannot register stock terrain archive class");
    PalStuff_SetPackClass(sprites);
    Tile_SetPackClass(sprites);
    char root[260]{};
    require(PackMan_GetTerrainDir("dark", "PACKMAN.CFG", "Snow", root, sizeof(root)), "Cannot resolve stock Snow terrain");
    const auto input = std::string(root) + "\\Snow";
    require(Palstuff_Init((input + ".pal").c_str()) && Tile_Init((input + ".til").c_str()),
            "Cannot initialize stock Snow palette and tile table");
    Map_LoadTerrainLayer("dark/scenario/FIXED/M01F/M01F.map");
    bool rejected = false;
    try { IGI_InitMiniMap(); }
    catch (const std::logic_error& error) {
        rejected = std::string_view(error.what()) == "HUD minimap requires the native Map_SeenTileId binding";
    }
    require(rejected && !bitmap(terrain_bitmap).pixels && !bitmap(minimap).pixels, "Unbound seen tile service mutated HUD");
    engine.bind(0x0043CD80U, &Map_SeenTileId);
    IGI_InitMiniMap();
    const auto width = map_width(), height = map_height();
    const auto& raw = bitmap(terrain_bitmap);
    const auto& overlay = bitmap(minimap);
    const auto& clip = cell<GRAPH_CLIP_RECT>(0x00747124U);
    const auto clipped_width = std::min(width, 130), clipped_height = std::min(height, 127);
    require(raw.width == width && raw.height == height && overlay.width == width && overlay.height == height &&
            clip.width == clipped_width && clip.height == clipped_height &&
            clip.x == 453 + (130 - clipped_width) / 2 && clip.y == 348 + (127 - clipped_height) / 2 &&
            cell<std::uint16_t>(0x00747140U) == clipped_width && cell<std::uint16_t>(0x00747142U) == clipped_height &&
            !cell<int>(0x00747134U) && !cell<int>(0x00747138U), "Map-size minimap buffers or authored clip differ");
    bool any_terrain = false;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const auto i = y * width + x;
            require(raw.pixels[i] == Terrain_ShadedAverageSeenTileColor(x, y) && !overlay.pixels[i],
                    "Stock shade or blank overlay pixel differs");
            any_terrain |= raw.pixels[i] != 0;
        }
    require(any_terrain, "Minimap did not sample real stock terrain colors");
    const auto raw_address = load_word(&raw.pixels), overlay_address = load_word(&overlay.pixels);
    IGI_FreeMiniMap();
    released(raw_address);
    released(overlay_address);
    Mouse_Init();
    IGI_InitDisp();
    int x{}, y{};
    unsigned buttons{};
    Mouse_Current(&x, &y, &buttons);
    require(x == 224 && y == 256 && !buttons && bitmap(minimap).pixels && bitmap(0x0073F680U).pixels,
            "Combined HUD startup did not center the pointer and publish the display buffers");
    bool duplicate = false;
    try { IGI_InitDisp(); } catch (const std::logic_error&) { duplicate = true; }
    require(duplicate && bitmap(minimap).pixels, "Second HUD init disturbed active display buffers");
    IGI_CloseDisp();
    require(!bitmap(minimap).pixels && !bitmap(0x0073F680U).pixels, "Combined HUD close retained display buffers");
    Mouse_Done();
    Line_Closedown();
    Tile_Done();
    PackMan_Done();
    std::printf("M01F: %dx%d terrain, %dx%d visible minimap\n", width, height, clipped_width, clipped_height);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) return 2;
    EnginePlatform engine(argv[1]);
    check_info();
    check_graphics();
    check_minimap(engine);
    std::puts("PASS stock HUD display defaults, 29 bitmaps, 8 frames, 3 fonts, clocks, minimap and teardown");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
