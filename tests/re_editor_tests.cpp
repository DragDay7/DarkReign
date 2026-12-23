#include "re_test_original_data.h"

#include "core/dk_globals.h"
#include "editor/me_font.h"
#include "editor/me_main.h"

#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

enum class Stage { start, init, desktop, load, run, save, close, shutdown, finish };
std::array<Stage, 9> stages{};
std::size_t stage_count{};
unsigned outstanding{};
dk::TILE_BITMAP backbuffer{};
const std::uint8_t* printed_palette{};
dk::GRAPH_CLIP_RECT print_clip{};
bool was_clipped{};
char printed_text[32]{};
int font_index{};
int font_color{};

void record(Stage value) {
    if (stage_count == stages.size()) std::abort();
    stages[stage_count++] = value;
}

void load(void*, void*) { record(Stage::load); }
int run(void*, void*) {
    record(Stage::run);
    return 0;
}
void save(void*, void*) { record(Stage::save); }
void close(void*, void*) { record(Stage::close); }

struct Desktop {
    const std::uintptr_t* table;
};

const auto desktop_slots = [] {
    std::array<std::uintptr_t, 0x3C / 4> table{};
    table[0x24 / 4] = reinterpret_cast<std::uintptr_t>(&close);
    table[0x28 / 4] = reinterpret_cast<std::uintptr_t>(&load);
    table[0x2C / 4] = reinterpret_cast<std::uintptr_t>(&save);
    table[0x38 / 4] = reinterpret_cast<std::uintptr_t>(&run);
    return table;
}();
Desktop desktop{desktop_slots.data()};

void init(dk::ME_EDITOR_PREFIX* editor, void*) {
    if (editor != &dk::me_editor_prefix() ||
        editor->asset_root != dk::tactics_save_state.interface_directory ||
        dk::me_object_allocations() != 0) std::abort();
    record(Stage::init);
}
void create_desktop(dk::ME_EDITOR_PREFIX* editor, void*) {
    editor->desktop = &desktop;
    record(Stage::desktop);
}
void shutdown(dk::ME_EDITOR_PREFIX* editor, void*) {
    if (editor->desktop != &desktop) std::abort();
    editor->desktop = nullptr;
    dk::me_object_allocations() = 3;
    record(Stage::shutdown);
}

bool entry_lifecycle() {
    dk::me_object_allocations() = 97;
    dk::me_mono_active() = 0;
    dk::me_mono_reserved_bytes() = 5;
    dk::me_mono_column_bytes() = 6;
    dk::me_mono_row() = 7;
    constexpr std::array expected{
        Stage::start, Stage::init, Stage::desktop, Stage::load, Stage::run,
        Stage::save, Stage::close, Stage::shutdown, Stage::finish,
    };
    dk::Me_Main();
    if (stage_count != expected.size() || stages != expected || outstanding != 3 ||
        dk::me_editor_prefix().desktop || dk::me_mono_reserved_bytes() != 5 ||
        dk::me_mono_column_bytes() != 6 || dk::me_mono_row() != 7) return false;

    stage_count = 0;
    dk::me_mono_active() = 1;
    dk::Me_Main();
    return stage_count == expected.size() && stages == expected &&
           dk::me_mono_reserved_bytes() == 0x1E0 && dk::me_mono_column_bytes() == 0 &&
           dk::me_mono_row() == 3;
}

bool font_controls() {
    using namespace dk;
    using namespace dk::mm_instant;
    const std::uint8_t palette[8]{};
    InterfaceFont font{palette, 2, 0};
    me_font::InitColour(&font, nullptr, 3, 11);
    if (font.index != 3 || font_index != 3 || font_color != 11) return false;

    const NativeRect bounds{nullptr, {1, 2, 30, 40}};
    const TI_REMAP remap{palette, 5};
    me_font::PrintFormat(&font, 4, 7, &bounds, "Level %d", 2);
    if (printed_palette != palette + 2 || !was_clipped || print_clip.x != 1 ||
        print_clip.y != 2 || print_clip.width != 30 || print_clip.height != 40 ||
        std::strcmp(printed_text, "Level 2") != 0) return false;
    me_font::PrintRemapFormatUnclipped(&font, 4, 7, &remap, "%s", "Brush");
    if (printed_palette != palette + 5 || was_clipped || std::strcmp(printed_text, "Brush") != 0)
        return false;

    ::dk::g_latin_fonts = 1;
    auto* widths = ::dk::font_width_bytes(3);
    std::memset(widths + 1, 2, 255);
    String line{}, delimiters{}, remainder{};
    ConstructString(&line, nullptr, "ab cd");
    ConstructString(&delimiters, nullptr, " ");
    me_font::Wrap(&font, nullptr, &remainder, &line, 8, &delimiters);
    const bool wrapped = std::strcmp(line.data, "ab") == 0 && std::strcmp(remainder.data, "cd") == 0;
    DestroyString(&remainder);
    DestroyString(&line);
    DestroyString(&delimiters);
    return wrapped;
}

} // namespace

namespace dk {

namespace me {
void InitializeSystem(ME_EDITOR_PREFIX* editor, void* unused) { init(editor, unused); }
void ConstructDesktop(ME_EDITOR_PREFIX* editor, void* unused) { create_desktop(editor, unused); }
void Shutdown(ME_EDITOR_PREFIX* editor, void* unused) { shutdown(editor, unused); }
}

void tlog(std::uint32_t mask, const char* format, ...) {
    if (mask != 0x80 || std::strstr(me_log_source(), "MapEditor\\Me.cpp") == nullptr)
        std::abort();
    if (me_log_line() == 0x31F && std::strcmp(format, "MapEditor is starting.") == 0) {
        record(Stage::start);
    } else if (me_log_line() == 0x323 &&
               std::strcmp(format, "MapEditor has shutdown. %d allocations outstanding.") == 0) {
        std::va_list arguments;
        va_start(arguments, format);
        outstanding = static_cast<unsigned>(va_arg(arguments, int));
        va_end(arguments);
        record(Stage::finish);
    } else {
        std::abort();
    }
}

void Font_SetColour(int index, std::uint8_t color) {
    font_index = index;
    font_color = color;
}
int Font_Open(const char*, int) { std::abort(); }
void Utils_MakeFN(char*, const char*, const char*, const char*, const char*, const char*) {
    std::abort();
}
TILE_BITMAP* Backbuf_GetBackbuffer() { return &backbuffer; }
void Font_XPrint(int x, int y, const char* text, int limit, int index,
                            const std::uint8_t* palette, const GRAPH_CLIP_RECT* clip,
                            TILE_BITMAP* destination) {
    if (x != 4 || y != 7 || limit != 0 || index != 3 || destination != &backbuffer) std::abort();
    printed_palette = palette;
    was_clipped = clip != nullptr;
    if (clip) print_clip = *clip;
    if (strcpy_s(printed_text, text) != 0) std::abort();
}

namespace mm_instant {

String* ConstructString(String* string, void*, const char* text) {
    const auto length = static_cast<std::uint32_t>(std::strlen(text));
    auto* data = dk_strdup(text);
    if (!data) std::abort();
    *string = {data, length + 1, length};
    return string;
}
void DestroyString(String* string) {
    std::free(string->data);
    *string = {};
}
String* AssignString(String* string, void*, String* result, const char* text) {
    DestroyString(string);
    ConstructString(string, nullptr, text);
    return ConstructString(result, nullptr, text);
}
String* AssignStringObject(String* string, void*, String* result, const String* source) {
    return AssignString(string, nullptr, result, source->data);
}

} // namespace mm_instant
} // namespace dk

int main() {
    if (!LoadTestOriginalData(DARKREIGN_TEST_ORIGINAL_EXE)) return 1;
    if (!entry_lifecycle()) {
        std::fputs("Construction Kit entry lifecycle mismatch.\n", stderr);
        return 1;
    }
    if (!font_controls()) {
        std::fputs("Construction Kit font controls mismatch.\n", stderr);
        return 1;
    }
    std::puts("PASS Construction Kit entry lifecycle and font controls");
    return 0;
}
