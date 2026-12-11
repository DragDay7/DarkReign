#include "ui/edit.h"

#include "render/font.h"
#include "render/graph.h"
#include "core/mlstring.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace {

using namespace dk;

template<class T>
T& cell(std::uintptr_t address) { return *reinterpret_cast<T*>(va_to_addr(address)); }

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

void check_editing() {
    void* allocation = dk_malloc(16);
    require(allocation != nullptr, "allocate edit text");
    auto* text = static_cast<char*>(allocation);
    EDIT_ZONE zone{};
    std::strcpy(text, "Save: ");
    const int width = Font_Width("Save: W", 0);
    EDIT_ZONE_init(&zone, 10, 2, width, 2, text, 0x1001, 6, 6, 15, 0);
    require(EDIT_ZONE_key(&zone, 0, 'w', 0) == 0 && std::string_view(text) == "Save: W" && zone.text_x == 10,
            "localized lowercase class, uppercase flag, and right alignment");
    require(EDIT_ZONE_key(&zone, 0, 'w', 0) == 4 && std::string_view(text) == "Save: W" && zone.edit.cursor == 7,
            "pixel width rejection rolls back byte and cursor");
    require(EDIT_ZONE_key(&zone, 0, '7', 0) == 8 && EDIT_ZONE_key(&zone, 0x1c, 0, 0) == 1 &&
            EDIT_ZONE_key(&zone, 1, 0, 0) == 2, "rejected input and original confirm/cancel results");
    require(EDIT_ZONE_key(&zone, 0xe, 0, 4) == 0 && std::string_view(text) == "Save: " && zone.edit.cursor == 6,
            "Ctrl-backspace preserves protected prefix");

    std::strcpy(text, "AA BB");
    EDIT_init(&zone.edit, text, 3, 5, 5, 0);
    require(EDIT_key(&zone.edit, 0, '2', 0) == 4 && EDIT_key(&zone.edit, 0x4b, 0, 4) == 0 &&
            zone.edit.cursor == 3 && EDIT_key(&zone.edit, 0x4b, 0, 4) == 0 && zone.edit.cursor == 0,
            "full buffer and Ctrl-left at allocation start");
    require(EDIT_key(&zone.edit, 0x53, 0, 0) == 0 && EDIT_key(&zone.edit, 0, '2', 0) == 0 &&
            std::string_view(text) == "2A BB", "Delete and localized digit insertion");
    require(EDIT_key(&zone.edit, 0x53, 0, 4) == 0 && std::string_view(text) == "2",
            "Ctrl-delete removes suffix");
    bool rejected = false;
    try { EDIT_init(&zone.edit, text, 1, 16, 0, 0); }
    catch (const std::out_of_range&) { rejected = true; }
    require(rejected, "reject span beyond edit allocation");
    dk_free(&allocation);
}

void check_draw() {
    void* bitmap = dk_calloc(1, sizeof(TILE_BITMAP));
    require(bitmap != nullptr, "allocate backbuffer record");
    auto* frame = std::construct_at(static_cast<TILE_BITMAP*>(bitmap));
    require(Graph_BmpCreate(frame, 128, 32, nullptr), "allocate real Graph target");
    std::fill_n(frame->pixels.get(), 128 * 32, 0);
    cell<StoredData<TILE_BITMAP>>(0x005F4420U) = frame;
    cell<int>(0x005F4424U) = 1; // Model an already locked indexed target, without a display.

    auto* colors = &cell<std::uint8_t>(0x0076A000U);
    for (unsigned i = 0; i < 256; ++i) colors[i] = static_cast<std::uint8_t>(i ? 33 : 0);
    Font_SetClip(0, 0, 128, 32);
    void* allocation = dk_malloc(16);
    require(allocation != nullptr, "allocate draw text");
    auto* text = static_cast<char*>(allocation);
    std::strcpy(text, "Dark Reign");
    EDIT_ZONE zone{};
    EDIT_ZONE_init(&zone, 5, 3, 110, 4, text, 1, 4, 0, 15, 0);
    require(zone.text_x == 5 + (110 >> 1) - (Font_Width(text, 0) >> 1), "center alignment");

    EDIT_ZONE_draw(&zone);
    const int x = zone.text_x + Font_Width("Dark", 0) - 1;
    for (int y = zone.y; y <= zone.y + Font_Height(0) - 2; ++y)
        require(frame->pixels[y * 128 + x] == 15, "stock indexed caret at measured cursor position");
    require(std::find(frame->pixels.get(), frame->pixels.get() + 128 * 32, 33) !=
                frame->pixels.get() + 128 * 32 && std::string_view(text) == "Dark Reign",
            "actual Font blit and unmodified source text");

    cell<int>(0x005F4424U) = 0;
    cell<StoredData<TILE_BITMAP>>(0x005F4420U) = nullptr;
    Graph_BmpDispose(frame);
    dk_free(&bitmap);
    dk_free(&allocation);
}

} // namespace

int main() try {
    portmaster::EnginePlatform engine(".");
    MLString_Init();
    require(MLString_Open("MLSTRING.CFG", 0, 1) != nullptr, "open stock localization");
    EDIT_multilang();
    require(cell<StoredData<const char>>(0x007275D8U).get() == MLString_KeyLookupPtr("EditDigit", 1),
            "character class points to localized arena string, not the executable fallback");
    cell<int>(0x0072BFE0U) = 1; // English stock font.
    Font_Init(0x3C00);
    require(Font_Open("FONT12.PCX", 0) != 0 && Font_Height(0) == 14, "open stock PCX font");
    check_editing();
    check_draw();
    Font_Shutdown();
    MLString_Shutdown();
    std::puts("PASS native EDIT: localized key classes, checked buffers, zone layout and indexed caret");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "Native EDIT: %s\n", error.what());
    return 1;
}
