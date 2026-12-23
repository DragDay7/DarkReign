#include "re_test_original_data.h"

#include "render/backbuf.h"
#include "menus/mm_instant_chat_state.h"
#include "ui/briefing.h"
#include "platform/dk_platform.h"
#include "core/dk_globals.h"
#include "render/graph.h"
#include "core/mlstring.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_chat_start.h"
#include "menus/mm_instant_config.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_io.h"
#include "menus/mm_instant_layers.h"
#include "menus/mm_instant_map_popup.h"
#include "menus/mm_instant_maps.h"
#include "menus/mm_instant_match.h"
#include "menus/mm_instant_minimap.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_rules.h"
#include "menus/mm_instant_scenario.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_ui.h"
#include "net/net.h"
#include "net/net_round.h"
#include "net/net_session.h"
#include "net/net_slot.h"
#include "core/tlog.h"

#include <array>
#include <cstdarg>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

int allocations;
int draw_calls;
bool detached_before_clear;
int selection_events;
int row_draws;
int ai_team = -1;
int ai_variation = -1;
int team_colours[8]{};
int team_credits[8]{};
const std::array<unsigned, 5> start_draws{3, 1, 1, 4, 6};
std::size_t start_draw_count;
char popup_text[128];
int popup_count;
int scenario_directory;
int cd_ok;
bool expansion_edition_selected;
int media_checks, game_type_updates;
std::array<unsigned, 4> media_notice_remaps{};
unsigned media_notice_count;
std::uint32_t media_tick, media_tick_step;
char selected_scenario[13];
unsigned desktop_tick;
unsigned desktop_poll_count;
std::array<int, 3> desktop_events{};
unsigned desktop_event_count;
int label_x, label_y;
bool expect_clipped_print;
const char* label_text;
dk::TILE_BITMAP label_backbuffer{};
int bitmap_reads, bitmap_releases, bitmap_disposals;
int button_events[2]{};
unsigned button_event_count;
std::FILE* config_input;
std::FILE* config_output;
int config_closes;
unsigned directory_row, directory_closes;
int briefing_clears, briefing_loads, picker_lifecycle;
bool confirm_picker;
int refreshed_slots;
std::uint8_t bitmap_pixels[16];


template<class T>
T& desktop_member(dk::mm_instant::Desktop* desktop, std::size_t offset) {
    void* field{};
    switch (offset) {
    case 0x00: field = &desktop->table; break;
    case 0x08: field = &desktop->object_count; break;
    case 0x12C: field = &desktop->mouse_event; break;
    case 0x138: field = &desktop->modal_result; break;
    case 0x140: field = &desktop->flags; break;
    case 0x144: field = &desktop->poll; break;
    default: std::abort();
    }
    return *static_cast<T*>(field);
}

void desktop_idle(dk::mm_instant::Desktop*, void*) {}
void desktop_mouse_input(dk::mm_instant::Desktop* desktop, void*) {
    constexpr int events[]{9, 3, 4};
    desktop_member<int>(desktop, 0x12C) = events[desktop_tick];
}
void desktop_end_frame(dk::mm_instant::Desktop* desktop, void*) {
    if (++desktop_tick == desktop_events.size()) {
        desktop_member<unsigned>(desktop, 0x140) &= ~2U;
        desktop_member<int>(desktop, 0x138) = 0x17;
    }
}
void desktop_poll(dk::mm_instant::Mouse*) { ++desktop_poll_count; }
void original_desktop_keys(dk::mm_instant::DesktopKey*) {}

std::uint32_t media_clock() {
    const auto now = media_tick;
    media_tick += media_tick_step;
    return now;
}
int desktop_leaf_event(dk::mm_instant_ui::Object*, int event, dk::mm_instant_ui::Mouse*) {
    if (desktop_event_count >= desktop_events.size()) std::abort();
    desktop_events[desktop_event_count++] = event;
    return 0;
}
void refresh_scenario(const char* name) {
    strcpy_s(selected_scenario, name);
}
dk::TILE_BITMAP* label_buffer() { return &label_backbuffer; }
int label_width(const char*, int index) {
    if (index != 2) std::abort();
    return 7;
}
void label_print(int x, int y, const char* text, int width, int index,
                            const std::uint8_t*, const dk::GRAPH_CLIP_RECT* clip, dk::TILE_BITMAP* buffer) {
    if (width || index != 2 || (clip != nullptr) != expect_clipped_print || buffer != &label_backbuffer) std::abort();
    label_x = x;
    label_y = y;
    label_text = text;
}
void bitmap_path(char* output, const char*, const char* directory, const char* filename,
                            const char*, const char*) {
    if (std::strcmp(directory, "multmenu\\")) std::abort();
    strcpy_s(output, 0x104, filename);
}
unsigned read_bitmap(const char* filename, std::uint8_t** pixels, std::uint8_t** palette,
                               int* width, int* height, int* depth) {
    ++bitmap_reads;
    if (palette) std::abort();
    if (!_stricmp(filename, "missing.bmp")) return 1;
    if (_stricmp(filename, "stock.bmp")) std::abort();
    *pixels = bitmap_pixels;
    *width = *height = 4;
    *depth = 8;
    return 0;
}
int create_bitmap(dk::TILE_BITMAP* bitmap, int width, int height, std::uint8_t* pixels) {
    *bitmap = {pixels, 1, width, height};
    return 1;
}
void release_bitmap(void** pixels) {
    if (*pixels != bitmap_pixels) std::abort();
    ++bitmap_releases;
    *pixels = nullptr;
}
void dispose_bitmap(dk::TILE_BITMAP* bitmap) {
    if (bitmap->pixels) std::abort();
    ++bitmap_disposals;
}
struct ObjectPrefix {
    std::uintptr_t* table;
    ObjectPrefix* sibling;
    ObjectPrefix* child;
    ObjectPrefix* parent;
    dk::mm_instant::NativeRect rect;
    std::uint32_t flags;
};
static_assert(offsetof(ObjectPrefix, flags) == offsetof(dk::mm_instant::Layer, flags));

void open_picker(dk::mm_instant::Desktop* desktop, void*, dk::mm_instant::Layer* popup) {
    using namespace dk::mm_instant;
    auto* mode = reinterpret_cast<ObjectPrefix*>(::dk::mm_instant::chat_lobby.map_mode);
    const auto poll = desktop_member<DesktopMousePoll>(desktop, 0x144);
    if (picker_lifecycle++ || !poll || poll == &desktop_poll || ::dk::mm_instant::lobby_map_popup != popup ||
        DesktopGetTacticsKeyHandler(desktop, nullptr) || !(mode->flags & 1U)) std::abort();
}

int run_picker(dk::mm_instant::Desktop* desktop, void*, dk::mm_instant::Layer* popup, int modal) {
    using namespace dk::mm_instant;
    using PopupKeys = void (*)(Layer*, void*, Layer**, DesktopKey*);
    if (picker_lifecycle++ != 1 || modal) std::abort();
    auto* table = reinterpret_cast<const ObjectPrefix*>(popup)->table;
    Layer* route{};
    DesktopKey key{0, confirm_picker ? 28U : 1U, 0};
    if (confirm_picker) ScrollBoxSetSelectedIndex(::dk::mm_instant::lobby_map_list, nullptr, 2);
    desktop_member<unsigned>(desktop, 0x140) = 3;
    reinterpret_cast<PopupKeys>(table[0x30 / 4])(popup, nullptr, &route, &key);
    if (desktop_member<unsigned>(desktop, 0x140) != 1) std::abort();
    return desktop_member<int>(desktop, 0x138);
}

void close_picker(dk::mm_instant::Desktop* desktop, void*, dk::mm_instant::Layer* popup, int modal) {
    if (picker_lifecycle++ != 2 || modal || scenario_directory != 2) std::abort();
    dk::mm_instant::DesktopRemoveLayer(desktop, nullptr, popup);
}

void skip_picker_draw(dk::mm_instant::Desktop*, void*, const dk::mm_instant::NativeRect*) {}
void skip_picker_routes(dk::mm_instant::Desktop*, void*, dk::mm_instant::Layer*) {}

void draw(dk::mm_instant_ui::Object*, void*, const dk::mm_instant_ui::Rect* clip) {
    if (!clip) ++draw_calls;
}

void detach(dk::mm_instant::Desktop*, void*, dk::mm_instant::Layer* layer) {
    detached_before_clear = (reinterpret_cast<ObjectPrefix*>(layer)->flags & 0x2000U) != 0;
}

void row_draw(dk::mm_instant_ui::Object*, void*, int, int) { ++row_draws; }
void selection_event(dk::mm_instant_ui::Object*, void*, int event, dk::mm_instant_ui::Mouse*) {
    if (event == 0xC) ++selection_events;
}
void item_event(dk::mm_instant_ui::Object*, void*, const void*, int) {}
int button_event(dk::mm_instant_ui::Object*, int event, dk::mm_instant_ui::Mouse*) {
    if (button_event_count >= std::size(button_events)) std::abort();
    button_events[button_event_count++] = event;
    return 0;
}

const char* fallback_text(const char*, int, const char* fallback) { return fallback; }
void refresh_brush_label(dk::mm_instant::String* text) {
    using namespace dk::mm_instant;
    String assigned;
    AssignString(text, nullptr, &assigned, "Label");
    DestroyString(&assigned);
}

void* open_config(const char* path, const char* mode) {
    if (std::strcmp(path, "fixture.cfg")) std::abort();
    if (!std::strcmp(mode, "r")) return config_input;
    if (!std::strcmp(mode, "w")) return config_output;
    std::abort();
}

int close_config(void* stream) {
    ++config_closes;
    return std::fflush(static_cast<std::FILE*>(stream));
}

char* read_config_line(char* line, int count, void* stream) {
    if (count != 0x1FE) std::abort();
    return std::fgets(line, count, static_cast<std::FILE*>(stream));
}

void fill_find_row(_finddata_t* record, unsigned index) {
    struct Entry { const char* name; unsigned attributes; };
    constexpr Entry entries[]{{".", 0x10}, {"2BAH", 0x2010}, {"2amazon", 0x10}, {"2ALASKA", 0x10}};
    record->attrib = entries[index].attributes;
    strcpy_s(record->name, entries[index].name);
}

std::intptr_t find_first_map(const char* path, _finddata_t* record) {
    if (std::strcmp(path, "runtime/future-of-war/dark/scenario/MULTI\\*.*")) std::abort();
    directory_row = 0;
    fill_find_row(record, directory_row);
    return 5;
}

int find_next_map(std::intptr_t handle, _finddata_t* record) {
    if (handle != 5) std::abort();
    if (++directory_row >= 4) return -1;
    fill_find_row(record, directory_row);
    return 0;
}

int find_close_map(std::intptr_t handle) {
    if (handle != 5) std::abort();
    ++directory_closes;
    return 0;
}

struct PickerLabel {
    const std::uintptr_t* table;
    char name[26];
};
void set_picker_label(PickerLabel* label, void*, const char* value) {
    strcpy_s(label->name, value);
}

void check_map_bitmap(void*, void*, const dk::mm_instant::Bitmap* bitmap) {
    if (!bitmap->pixels || bitmap->rect.coordinates.width != 128 || bitmap->rect.coordinates.height != 128)
        std::abort();
}

} // namespace


// These routes are outside this isolated fixture. The previous address resolver
// also aborted if any of them were reached.
char const * dk::NET_CRC_message(int) { std::abort(); }
char const * dk::NET_SLOT_get_name(int) { std::abort(); }
int dk::MLString_KeyLookup(char const *,char *,unsigned int,int) { std::abort(); }
int dk::NET_CD_wait() { std::abort(); }
int dk::NET_CRC_diff() { std::abort(); }
int dk::NET_CRC_diff_default() { std::abort(); }
int dk::NET_CRC_diff_slot(int) { std::abort(); }
int dk::NET_CRC_generate() { std::abort(); }
int dk::NET_CRC_wait() { std::abort(); }
int dk::NET_SESSION_current_get_maxplayers() { std::abort(); }
int dk::NET_SESSION_launch() { std::abort(); }
int dk::NET_SLOT_get_launch(int) { std::abort(); }
int dk::NET_SLOT_send_update() { std::abort(); }
int dk::NET_SLOT_valid(int) { std::abort(); }
int dk::NET_send_message2all(unsigned int,char const *) { std::abort(); }
int dk::NET_send_message2slot(int,unsigned int,char const *) { std::abort(); }
int dk::mm_instant::RunChatTransferHost() { std::abort(); }
unsigned char dk::NET_SLOT_get_clearance(int) { std::abort(); }
unsigned int dk::NET_ROUND_interval() { std::abort(); }
void dk::Graph_BmpCopy(dk::TILE_BITMAP *,dk::GRAPH_CLIP_RECT const *,dk::GRAPH_DIRTY_GRID *,int,int,dk::TILE_BITMAP const *,int,int,int,int) { std::abort(); }
void dk::Graph_BmpOverlay(dk::TILE_BITMAP *,dk::GRAPH_CLIP_RECT const *,dk::GRAPH_DIRTY_GRID *,int,int,dk::TILE_BITMAP const *,int,int,int,int) { std::abort(); }
void dk::Graph_BmpRemap(dk::TILE_BITMAP *,dk::GRAPH_CLIP_RECT const *,dk::GRAPH_DIRTY_GRID *,int,int,int,int,unsigned char const *) { std::abort(); }
void dk::NET_CD_request() { std::abort(); }
void dk::NET_CRC_request() { std::abort(); }
void dk::NET_ROUND_calc() { std::abort(); }
void dk::NET_SESSION_current_set_campaign(int) { std::abort(); }
void dk::NET_SESSION_current_set_credits(int) { std::abort(); }
void dk::NET_SESSION_current_set_maxplayers(int) { std::abort(); }
void dk::NET_SESSION_current_set_minimap(int) { std::abort(); }
void dk::NET_SESSION_current_set_random(int) { std::abort(); }
void dk::NET_SESSION_current_set_random_map(int) { std::abort(); }
void dk::NET_SESSION_current_set_scenario(char const *) { std::abort(); }
void dk::NET_SESSION_current_set_teams(int) { std::abort(); }
void dk::NET_SESSION_current_set_techlevel(int) { std::abort(); }
void dk::NET_SESSION_current_set_threerigs(int) { std::abort(); }
void dk::NET_SESSION_current_set_togran(int) { std::abort(); }
void dk::NET_SESSION_current_set_visible(int) { std::abort(); }
void dk::NET_SESSION_send_update() { std::abort(); }
void dk::NET_SLOT_console_set_handicap(unsigned char) { std::abort(); }
void dk::NET_SLOT_console_set_havemap(unsigned char) { std::abort(); }
void dk::NET_SLOT_console_set_launch(unsigned char) { std::abort(); }
void dk::NET_SLOT_console_set_side(signed char) { std::abort(); }
void dk::NET_SLOT_console_set_team(signed char) { std::abort(); }
void dk::NET_SLOT_set_handicap(int,unsigned char) { std::abort(); }
void dk::NET_SLOT_set_side(int,signed char) { std::abort(); }
void dk::NET_SLOT_set_team(int,signed char) { std::abort(); }
void dk::mm_instant::ChatLifecyclePoll(dk::mm_instant::Mouse *) { std::abort(); }
void dk::mm_instant::ChatPlacementInterface(int) { std::abort(); }
void dk::mm_instant::ChatPopupPoll(dk::mm_instant::Mouse *) { std::abort(); }

namespace dk {

void Debug_Assert(int, const char*, const char*) { std::abort(); }
void AI_FSMVariationSet(int team, int variation) {
    ai_team = team;
    ai_variation = variation;
}
void Team_SetColour(int team, int colour) { team_colours[team] = colour; }
void Team_SetCredits(int team, int credits) { team_credits[team] = credits; }
const char* Team_GetPlayerNameString(int team) { return team ? "Computer" : "Player"; }
void tlog(std::uint32_t, const char*, ...) {}
TILE_BITMAP* Backbuf_GetBackbuffer() { return label_buffer(); }
void Graph_BmpFilledBox(TILE_BITMAP*, const GRAPH_CLIP_RECT*, GRAPH_DIRTY_GRID*,
                                   int, int, int, int, int) { std::abort(); }
void Graph_BmpHollowBox(TILE_BITMAP*, const GRAPH_CLIP_RECT*, GRAPH_DIRTY_GRID*,
                                   int, int, int, int, int) { std::abort(); }
void Graph_BmpLine(TILE_BITMAP*, const GRAPH_CLIP_RECT*, GRAPH_DIRTY_GRID*,
                              int, int, int, int, int) { std::abort(); }
void brf_clearcustomrules() { ++briefing_clears; }
int brf_loadbriefing(const char* path, int section, int width, BriefingWidth measure, BriefingLine emit) {
    ++briefing_loads;
    if (std::strcmp(path, "runtime/future-of-war/dark/scenario/MULTI\\2bah\\2bah.brf") ||
        section != 1 || width != 279 || !measure || measure('A') != 6) std::abort();
    emit("Briefing line");
    return 1;
}
int Font_Width(const char* text, int index) { return label_width(text, index); }
void Font_XPrint(int x, int y, const char* text, int width, int index,
                            const std::uint8_t* remap, const GRAPH_CLIP_RECT* clip, TILE_BITMAP* buffer) {
    label_print(x, y, text, width, index, remap, clip, buffer);
}
void Utils_MakeFN(char* output, const char* root, const char* directory,
                            const char* filename, const char* part3, const char* part4) {
    bitmap_path(output, root, directory, filename, part3, part4);
}
unsigned BMP_Read(const char* filename, std::uint8_t** pixels, std::uint8_t** palette,
                             int* width, int* height, int* depth) {
    return read_bitmap(filename, pixels, palette, width, height, depth);
}
void Debug_ReleaseFree(void** pixels) { release_bitmap(pixels); }
void Graph_BmpDispose(TILE_BITMAP* bitmap) { dispose_bitmap(bitmap); }
const char* MLString_KeyLookupPtrDef(const char*, int, const char* fallback) { return fallback; }
std::uint32_t Random_NonSync(std::uint32_t bound) {
    if (bound != 8 || start_draw_count >= start_draws.size()) std::abort();
    return start_draws[start_draw_count++];
}
void Tactics_SetScenarioDir(int directory) { scenario_directory = directory; }
void Tactics_SetScenarioName(const char* name) { refresh_scenario(name); }
int Tactics_CDOk() { return cd_ok; }
bool Tactics_ExpansionEditionSelected() { return expansion_edition_selected; }
void Tactics_SetGameType() {
    ++game_type_updates;
    ::dk::g_active_expansion_rules = expansion_edition_selected;
}
[[noreturn]] void Error_ReportAt(const char*, int, int, const char*, ...) { std::abort(); }
TlogFile* FOPEN(const char* path, const char* mode) {
    std::FILE* file{};
    return fopen_s(&file, path, mode) ? nullptr : reinterpret_cast<TlogFile*>(file);
}
int Graph_BmpCreate(TILE_BITMAP* bitmap, int width, int height, std::uint8_t* pixels) {
    return create_bitmap(bitmap, width, height, pixels);
}

} // namespace dk

namespace dk::mm_instant {

std::FILE* OpenDesktopConfig(const char* path, const char* mode) {
    return static_cast<std::FILE*>(open_config(path, mode));
}
void CloseDesktopConfig(std::FILE* file) { close_config(file); }
char* ReadDesktopConfigLine(char* line, int count, std::FILE* file) {
    return read_config_line(line, count, file);
}
int FormatDesktopText(char* buffer, const char* format, std::va_list arguments) {
    char formatted[0x200];
    const int length = vsprintf_s(formatted, sizeof(formatted), format, arguments);
    if (length < 0) std::abort();
    std::memcpy(buffer, formatted, static_cast<std::size_t>(length) + 1U);
    return length;
}
std::intptr_t FindMapDirectory(const char* pattern, _finddata_t* entry) {
    return find_first_map(pattern, entry);
}
int NextMapDirectory(std::intptr_t search, _finddata_t* entry) { return find_next_map(search, entry); }
void CloseMapDirectory(std::intptr_t search) { find_close_map(search); }
void LowercaseMapDirectory(char* name) {
    if (_strlwr_s(name, 260)) std::abort();
}
void CopyScenarioName(char* output, const char* name, std::size_t count) {
    const auto length = std::strlen(name);
    if (length >= count) std::abort();
    std::memset(output, 0, count);
    std::memcpy(output, name, length);
}
std::uint32_t ChatMediaTicks() { return media_clock(); }

void* AllocateObject(std::size_t bytes) {
    ++allocations;
    auto* result = std::malloc(bytes);
    if (!result) std::abort();
    return result;
}

void DeleteObject(void* pointer) {
    --allocations;
    std::free(pointer);
}

void RefreshLocalChatSlots() { std::abort(); }
void CheckChatPlayMedia() {
    ++media_checks;
    RequestLocalChatMedia();
    if (!WaitForLocalChatMedia()) std::abort();
}
void AppendChatNotice(const char* caption, unsigned remap) {
    if (!caption || !*caption || media_notice_count == media_notice_remaps.size()) std::abort();
    media_notice_remaps[media_notice_count++] = remap;
}
void ApplyInitialChatSlotTypes() {
    if (!confirm_picker) std::abort();
    ++refreshed_slots;
}
void ShowChatPlayMessage(const char*, const char* format, ...) {
    ++popup_count;
    std::va_list arguments;
    va_start(arguments, format);
    vsprintf_s(popup_text, sizeof(popup_text), format, arguments);
    va_end(arguments);
}

void ShowChatPlayMessageText(const char* title, const char* description) {
    if (std::strcmp(title, "No Team")) std::abort();
    ShowChatPlayMessage(nullptr, "%s", description);
}

} // namespace dk::mm_instant

int main() {
    if (!LoadTestOriginalData(DARKREIGN_TEST_ORIGINAL_EXE)) return 1;
    using namespace dk::mm_instant;
    String value{}, copy{};
    if (ConstructString(&value, nullptr, "123456789012345") != &value ||
        value.capacity != 32 || value.length != 15 || !value.data) return 1;
    if (AssignString(&value, nullptr, &copy, value.data + 1) != &copy ||
        value.capacity != 16 || value.length != 14 || copy.data == value.data ||
        copy.capacity != value.capacity || copy.length != value.length ||
        std::strcmp(copy.data, "23456789012345") || allocations != 2) return 2;
    DestroyString(&copy);
    if (copy.data || copy.capacity != 16 || copy.length != 14 || allocations != 1) return 3;
    AssignString(&value, nullptr, &copy, nullptr);
    if (value.data || value.capacity || value.length || copy.data || copy.capacity ||
        copy.length || allocations != 0) return 4;

    std::array<std::uintptr_t, 30> desktop_slots{};
    desktop_slots[0x74 / 4] = reinterpret_cast<std::uintptr_t>(&detach);
    auto* desktop_table = desktop_slots.data();
    auto* desktop = reinterpret_cast<Desktop*>(&desktop_table);
    std::array<std::uintptr_t, 9> layer_slots{};
    layer_slots[0x20 / 4] = reinterpret_cast<std::uintptr_t>(&draw);
    ObjectPrefix prefix{layer_slots.data(), nullptr, nullptr, nullptr, {}, 0x4000U};
    auto* layer = reinterpret_cast<Layer*>(&prefix);

    DesktopSetVisible(desktop, layer);
    if (prefix.flags != 0x6200U || draw_calls != 1) return 5;
    DesktopSetInvisible(desktop, layer);
    if (prefix.flags != 0x4200U || !detached_before_clear) return 6;
    ObjectPrefix hidden_parent{};
    prefix.parent = &hidden_parent;
    DesktopSetVisible(desktop, layer);
    if (prefix.flags != 0x6200U || draw_calls != 1) return 7;

    auto& host_slot = dk::net_slots[0];
    auto& computer_slot = dk::net_slots[1];
    ::dk::g_session_is_host = 1;
    host_slot.flags = 0x41;
    computer_slot.flags = 0x43;
    if (!IsLocalHost() || LocalSlot() != 0 || !HumanSlot(0) || HumanSlot(-1) ||
        SlotType(1) != 3 || !EmptySlot(2) || EmptySlot(1)) return 8;
    ::dk::g_instant_action = 1;
    SetSlotReady(0, 1);
    if (host_slot.flags != 0x49) return 9;
    SetSlotReady(0, 0);
    if (host_slot.flags != 0x41) return 10;
    ::dk::g_session_changed = -1;
    RequestLocalLaunch();
    if (::dk::g_session_launch_pending != 1 || ::dk::g_session_changed != 0) return 11;

    host_slot.color_bits = 8; // Assign next free colour.
    computer_slot.color_bits = 0;
    host_slot.side_start_bits = 0;
    computer_slot.side_start_bits = 0x11;
    host_slot.team_bits = 1;
    computer_slot.team_bits = 2;
    reinterpret_cast<int&>(::dk::net_current_session.rules.options) = 0x10;
    ::dk::net_current_session.rules.credits = 15000;
    ::dk::net_current_session.rules.tech_level = 100;
    dk::Mm_InstantPrepareMatch();
    if (dk::teams()[0].type != 1 || dk::teams()[1].type != 2 || dk::teams()[2].type != 0 ||
        dk::teams()[0].relations[1] != 1 || dk::teams()[1].relations[0] != 1 ||
        dk::teams()[1].relations[2] != 2 || ai_team != 1 || ai_variation != 1 ||
        team_colours[0] != 1 || team_colours[1] != 0 ||
        team_credits[0] != 15000 || team_credits[1] != 15000) return 12;
    using namespace dk::mm_instant_ui;
    std::array<std::uintptr_t, 0x18> box_slots{};
    box_slots[4 / 4] = reinterpret_cast<std::uintptr_t>(&selection_event);
    box_slots[0x20 / 4] = reinterpret_cast<std::uintptr_t>(&draw);
    box_slots[0x3C / 4] = reinterpret_cast<std::uintptr_t>(&row_draw);
    ScrollBox box_data{};
    auto* box = reinterpret_cast<Object*>(&box_data);
    box_data.vtable = box_slots.data();
    box_data.rect.coordinates.width = box_data.rect.coordinates.height = 20;
    box_data.flags = 0x2000;
    box_data.state = 0x27;
    box_data.selected = box_data.hovered = -1;
    box_data.columns = 1;
    box_data.extent.x = box_data.extent.y = 60;
    box_data.cell.x = box_data.cell.y = 20;
    std::array<std::uintptr_t, 6> item_slots{};
    item_slots[0x14 / 4] = reinterpret_cast<std::uintptr_t>(&item_event);
    ScrollItem item{};
    item.vtable = item_slots.data();
    box_data.items.first = &item;
    DesktopMouseState mouse_data{};
    auto* mouse = reinterpret_cast<dk::mm_instant_ui::Mouse*>(&mouse_data);
    scrollbox_hover(box, nullptr, mouse);
    if (box_data.hovered != 0 || row_draws != 1) return 13;
    scrollbox_select(box, nullptr, 0, mouse, 3);
    if (box_data.selected != 0 || !(item.flags & 1) || selection_events != 1 ||
        row_draws != 2) return 14;
    scrollbox_scroll(box, nullptr, -4, 40);
    if (box_data.position.x != 0 || box_data.position.y != 40 ||
        (box_data.state & 0x30U) || draw_calls != 2) return 15;

    SetSlotReady(0, 1);
    SetSlotReady(1, 1);
    dk::mm_instant_rules::AnnounceRules();
    if (host_slot.flags != 0x41 || computer_slot.flags != 0x43) return 16;
    dk::net_local_slot.flags = 0x41;
    dk::mm_instant_rules::SetLocalColour(3);
    dk::mm_instant_rules::SetLocalHandicap(5);
    dk::mm_instant_rules::SetLocalSide(-1);
    dk::mm_instant_rules::PublishLocalSlot();
    if (host_slot.color_bits != 3 || host_slot.handicap_bits != 5 ||
        host_slot.side_start_bits != 0x0F) return 17;

    BitmapLayer layer_data{};
    auto* bitmap_layer = ConstructBitmapLayer(&layer_data, "test layer", "mm_ia.bmp",
                                               {1, 2, 640, 480}, {3, 4, 30, 40});
    const auto* bitmap = &layer_data.bitmap;
    const auto* layer_name = &layer_data.base.name;
    if (bitmap_layer != &layer_data.base ||
        bitmap->rect.coordinates.width != 640 || bitmap->rect.coordinates.y != 2 ||
        bitmap->pixels || std::strcmp(bitmap->filename.data, "mm_ia.bmp") ||
        std::strcmp(layer_name->data, "test layer") || allocations != 2) return 18;
    DestroyTILayer(bitmap_layer, nullptr);
    if (allocations) return 19;
    layer_data = {};
    const auto plain_bounds = MakeNativeRect({30, 40, 80, 90});
    auto* plain_layer = ConstructPlainTILayer(bitmap_layer, nullptr, "plain", nullptr, &plain_bounds, 0);
    if (plain_layer != bitmap_layer || layer_data.flags != 1U ||
        bitmap->pixels || bitmap->filename.data || (bitmap->flags & 3U) || allocations != 1) return 101;
    DestroyTILayer(plain_layer, nullptr);
    if (allocations) return 102;

    alignas(Desktop) std::array<std::byte, desktop_size> desktop_data{};
    const DesktopConstructionServices construction{
        desktop_slots.data(), desktop_slots.data(), desktop_slots.data(),
        desktop_slots.data(), desktop_slots.data(), desktop_slots.data(),
        desktop_slots.data(), fallback_text,
    };
    constexpr char assets[] = "multmenu\\";
    auto* constructed = ConstructDesktop(desktop_data.data(), "MultiMenuBase", "mm.bmp", assets, construction);
    const auto* descriptor = &constructed->background;
    if (constructed != reinterpret_cast<Desktop*>(desktop_data.data()) ||
        ::dk::mm_instant::active_native_desktop != constructed || ::dk::desktop_assets != assets ||
        descriptor->rect.coordinates.width != 1 || descriptor->pixels || (descriptor->flags & 3U) != 3U ||
        std::strcmp(descriptor->filename.data, "mm.bmp") || allocations != 1) return 20;
    DestroyString(const_cast<String*>(&descriptor->filename));
    if (allocations) return 21;

    String terrain{};
    ConstructString(&terrain, nullptr, "terrain.bmp");
    const Bitmap editor_background{MakeNativeRect({0, 0, 640, 480}), terrain, nullptr, 0,
                                   ::dk::palette_remaps, 0};
    constexpr char editor_assets[] = "mapedit\\";
    alignas(Desktop) std::array<std::byte, desktop_size> editor_data{};
    auto* editor = reinterpret_cast<Desktop*>(editor_data.data());
    auto* editor_descriptor = &editor->background;
    ConstructTacticsDesktop(editor, "MapEdit", desktop_poll, &editor_background, editor_assets, construction);
    if (::dk::mm_instant::active_native_desktop != editor || ::dk::desktop_assets != editor_assets ||
        editor->poll != desktop_poll ||
        editor_descriptor->rect.coordinates.width != 640 || editor_descriptor->rect.coordinates.height != 480 ||
        editor_descriptor->pixels || (editor_descriptor->flags & 3U) ||
        editor_descriptor->filename.data == terrain.data ||
        std::strcmp(editor_descriptor->filename.data, "terrain.bmp") || allocations != 2) return 96;
    DestroyString(&editor_descriptor->filename);
    DestroyString(&terrain);
    if (allocations) return 97;
    ::dk::mm_instant::active_native_desktop = constructed;
    ::dk::desktop_assets = assets;
    active_desktop_bitmaps = reinterpret_cast<BitmapList*>(&constructed->bitmaps);

    String filled{}, copied{}, empty{};
    FillString(&filled, nullptr, 3, ' ');
    CopyString(&copied, nullptr, &filled);
    if (filled.length != 3 || copied.data == filled.data || allocations != 2 ||
        CompareStrings(&filled, nullptr, &copied) != 1 ||
        CompareStrings(&empty, nullptr, &filled) != 0 ||
        CompareStrings(&filled, nullptr, &empty) != 2 || !StringHasSpaces(&filled, nullptr)) return 98;
    ReplaceStringSpaces(&filled, nullptr);
    FormatString(&copied, 12, "%s %d", "Map", 3);
    if (StringHasSpaces(&filled, nullptr) || CompareStringText(&filled, nullptr, "___") != 1 ||
        CompareStringText(&copied, nullptr, "map 3") != 1 ||
        CompareStringText(&copied, nullptr, "map") != 2 ||
        CompareStringText(&copied, nullptr, "map 30") != 0 || allocations != 2) return 99;
    DestroyStringEntry(&filled, nullptr);
    DestroyStringEntry(&copied, nullptr);
    if (allocations) return 100;
    FormatChatPlayString("fixture", &value, "%s: %d", "players", 2);
    if (!value.data || std::strcmp(value.data, "players: 2") || value.length != 10 ||
        value.capacity != 16 || allocations != 1) return 22;
    DestroyString(&value);
    if (allocations) return 23;
    dk::mm_instant::selected_scenario.places[1].x = 12;
    dk::mm_instant::selected_scenario.places[6].y = 74;
    host_slot.side_start_bits = 0xFE;
    computer_slot.side_start_bits = 0xF1;
    dk::net_local_slot.side_start_bits = 0xFE;
    AssignRandomChatStarts();
    if (start_draw_count != 5 || host_slot.side_start_bits != 0x1E ||
        computer_slot.side_start_bits != 0x61 ||
        dk::net_local_slot.side_start_bits != 0x1E) return 24;

    auto& map_slots = dk::mm_instant::selected_scenario.players;
    auto& launch_attempt = ::dk::g_slot_update_lockout;
    auto& host_side_start = host_slot.side_start_bits;
    auto& computer_side_start = computer_slot.side_start_bits;
    auto& host_team = host_slot.team_bits;
    auto& computer_team = computer_slot.team_bits;
    const auto rejected = [&](const char* expected, int count = 1) {
        launch_attempt = 1;
        popup_count = 0;
        return !ValidateChatPlayRoster() && !launch_attempt && popup_count == count &&
               !std::strcmp(popup_text, expected) && !allocations;
    };
    map_slots = 2;
    computer_side_start = 0x64;
    if (!rejected("Addon Sides not avaible due to art requirements")) return 25;
    computer_side_start = 0x61;
    map_slots = 1;
    if (!rejected("This is a 1plr map and there are 2plrs")) return 26;
    map_slots = 2;
    host_team = computer_team = 0;
    if (!rejected(" has not selected a team", 2)) return 27;
    host_team = computer_team = 1;
    if (!rejected("There is only one team")) return 28;
    computer_team = 2;
    ::dk::g_manual_starts = 1;
    host_side_start = 0xFE;
    if (!rejected("Some start locations have not been selected")) return 29;
    host_side_start = 0x1E;
    launch_attempt = 1;
    popup_count = 0;
    if (!ValidateChatPlayRoster() || launch_attempt != 1 || popup_count) return 30;

    ::dk::g_instant_action = 1;
    ::dk::g_original_authorized = cd_ok = 1;
    auto& launch_pending = ::dk::g_session_launch_pending;
    launch_pending = 0;
    launch_attempt = 0;
    PlayInstantAction(nullptr, 0, nullptr);
    if (media_checks || game_type_updates || launch_pending || launch_attempt) return 80;
    map_slots = 1;
    PlayInstantAction(nullptr, select_map_release, nullptr);
    if (media_checks != 1 || game_type_updates != 1 || launch_pending || launch_attempt ||
        popup_count != 1 || std::strcmp(popup_text, "This is a 1plr map and there are 2plrs")) return 81;
    map_slots = 2;
    PlayInstantAction(nullptr, select_map_release, nullptr);
    if (media_checks != 2 || game_type_updates != 2 || launch_pending != 1 || launch_attempt != 1 ||
        popup_count != 1) return 82;
    launch_pending = 0;
    ClearChatLaunchAttempt();
    ::dk::g_original_authorized = 0;
    PlayInstantAction(nullptr, select_map_release, nullptr);
    if (media_checks != 3 || game_type_updates != 2 || launch_attempt || launch_pending ||
        media_notice_count != 4 || media_notice_remaps != std::array{0x600U, 0x100U, 0x100U, 0x100U}) return 83;
    media_notice_count = 0;
    ::dk::g_original_authorized = 1;
    ::dk::g_expansion_authorized = 1; // Installed data does not make Original eligible for Expansion sides.
    host_side_start = 0x14;
    PlayInstantAction(nullptr, select_map_release, nullptr);
    if (media_checks != 4 || game_type_updates != 2 || launch_attempt || launch_pending ||
        media_notice_count != 2 || media_notice_remaps[0] != 0x600U || media_notice_remaps[1] != 0x100U) return 84;
    media_notice_count = 0;
    expansion_edition_selected = true;
    PlayInstantAction(nullptr, select_map_release, nullptr);
    if (media_checks != 5 || game_type_updates != 3 || !launch_attempt || !launch_pending ||
        media_notice_count || dk::player_media_status[0].expansion != 1) return 85;
    launch_pending = 0;
    ClearChatLaunchAttempt();
    expansion_edition_selected = false;
    ::dk::g_expansion_authorized = ::dk::g_active_expansion_rules = 0;
    host_side_start = 0x1E;
    ::dk::g_instant_action = 0;

    ConfigTree config{};
    ConfigPush(&config, nullptr, "Desktop");
    Bitmap saved{};
    saved.rect = MakeNativeRect({2, 3, 320, 240});
    ConstructString(&saved.filename, nullptr, "stock.bmp");
    if (SaveBitmapConfig(&saved, nullptr, &config, nullptr) != 1 || config.count != 8) return 31;
    ConfigPop(&config, nullptr);
    Bitmap loaded{};
    if (!LoadBitmapConfig(&loaded, nullptr, &config, nullptr) ||
        loaded.rect.coordinates.x != 2 || loaded.rect.coordinates.y != 3 ||
        loaded.rect.coordinates.width != 320 || loaded.rect.coordinates.height != 240 ||
        !loaded.filename.data || std::strcmp(loaded.filename.data, "stock.bmp")) return 32;
    int fallback = 47;
    ConfigReadInt(&config, nullptr, "missing", &fallback);
    auto* node = ConfigFind(&config, nullptr, "MISSING");
    if (!node || fallback != 47 || std::strcmp(node->value.data, "47") ||
        std::strcmp(node->default_value.data, "47") || ConfigFind(&config, nullptr, "miss")) return 33;
    DestroyString(&loaded.filename);
    DestroyString(&saved.filename);
    DestroyConfigTreeNodes(&config);
    if (allocations) return 34;

    std::array<std::uintptr_t, 38> loop_table{};
    loop_table[0x14 / 4] = reinterpret_cast<std::uintptr_t>(&DesktopNewObject);
    loop_table[0x4C / 4] = loop_table[0x50 / 4] = reinterpret_cast<std::uintptr_t>(&desktop_idle);
    loop_table[0x54 / 4] = reinterpret_cast<std::uintptr_t>(&desktop_mouse_input);
    loop_table[0x58 / 4] = reinterpret_cast<std::uintptr_t>(&desktop_end_frame);
    desktop_member<const std::uintptr_t*>(constructed, 0) = loop_table.data();
    desktop_member<unsigned>(constructed, 0x140) = 1;
    desktop_member<DesktopMousePoll>(constructed, 0x144) = &desktop_poll;
    auto* root = ConstructIObj(static_cast<Layer*>(AllocateObject(sizeof(Layer))), nullptr, "root", nullptr);
    auto* child = ConstructIObj(static_cast<Layer*>(AllocateObject(sizeof(Layer))), nullptr, "child", desktop_leaf_event);
    auto* hit_rect = &child->rect;
    hit_rect->coordinates = {0, 0, 10, 10};
    DesktopAddLayer(constructed, nullptr, root, nullptr);
    DesktopAddLayer(constructed, nullptr, child, root);
    if (DesktopRunProcess(constructed, nullptr, nullptr, 0) != 0x17 ||
        desktop_poll_count != 3 || desktop_event_count != 3 ||
        desktop_events != std::array<int, 3>{1, 3, 4}) return 35;
    DesktopShutdownInterface(constructed, nullptr);
    if (allocations || desktop_member<unsigned>(constructed, 0x08)) return 36;

    auto& map_type = ::dk::g_lobby_map_type;
    auto& browse_type = ::dk::g_lobby_browse_type;
    auto& random_map = ::dk::g_lobby_random_map;
    auto& rule_flags = ::dk::net_current_session.rules.options;
    map_type = browse_type = random_map = 1;
    rule_flags = 0x2000;
    if (BeginInstantMapSelection(0) || scenario_directory ||
        !BeginInstantMapSelection(select_map_release) || scenario_directory != 2 || browse_type) return 37;
    ApplyInstantMapSelection(select_map_cancel, nullptr, refresh_scenario);
    if (scenario_directory != 3 || map_type != 1 || !random_map || !(rule_flags & 0x2000U)) return 38;
    ApplyInstantMapSelection(select_map_confirm, "fixture", refresh_scenario);
    if (map_type || random_map || (rule_flags & 0x2000U) || std::strcmp(::selected_scenario, "fixture")) return 39;
    Popup popup{};
    popup.buttons[1] = reinterpret_cast<Layer*>(box);
    desktop_member<unsigned>(constructed, 0x140) = 3;
    InstantMapPopupListen(reinterpret_cast<Object*>(&popup), nullptr, box, select_map_release, nullptr);
    if (desktop_member<unsigned>(constructed, 0x140) != 1 ||
        desktop_member<int>(constructed, 0x138) != select_map_cancel) return 40;

    alignas(4) std::array<std::byte, static_label_size> label_data{};
    auto* label = reinterpret_cast<StaticLabel*>(label_data.data());
    std::uint8_t colors[256]{};
    InterfaceFont font{colors, 0, 2};
    const auto label_rect = MakeNativeRect({12, 16, 21, 31});
    ::dk::japanese_font_height_word() = 9;
    if (ConstructStaticLabel(label, nullptr, "Title", nullptr, &label_rect, "Label", &font, 1) != label ||
        allocations != 2) return 41;
    DrawStaticLabel(label, nullptr, nullptr);
    if (label_x != 19 || label_y != 27 || !label_text || std::strcmp(label_text, "Label")) return 42;
    SetStaticLabelText(label, nullptr, "Updated");
    if (!label_text || std::strcmp(label_text, "Updated") || allocations != 2) return 43;
    DestroyStaticLabel(label, nullptr);
    if (allocations) return 44;

    auto* list = reinterpret_cast<BitmapList*>(&constructed->bitmaps);
    Bitmap cached{};
    cached.rect = MakeNativeRect({0, 0, 4, 4});
    cached.rect.vtable = BitmapVtable();
    ConstructString(&cached.filename, nullptr, "stock.bmp");
    InitializeBitmap(&cached, nullptr);
    if (!cached.pixels || cached.pixels->width != 4 || cached.pixels->pixels != bitmap_pixels ||
        LoadBitmapListEntry(list, nullptr, "STOCK.BMP") != cached.pixels ||
        LoadBitmapListEntry(list, nullptr, "missing.bmp") ||
        LoadBitmapListEntry(list, nullptr, "MISSING.BMP") || bitmap_reads != 2) return 45;
    DestroyBitmap(&cached, nullptr);
    if (bitmap_releases) return 46;
    DestroyBitmapList(list, nullptr);
    if (bitmap_releases != 1 || bitmap_disposals != 2 || allocations) return 47;

    if (tmpfile_s(&config_input) || tmpfile_s(&config_output)) return 48;
    std::fputs("Desktop (\n    Rate = 75\n    Other = stock\n)\n", config_input);
    std::rewind(config_input);
    ConfigFile file{};
    ConstructString(&file.path, nullptr, "fixture.cfg");
    ConfigLoadFile(&file.tree, nullptr);
    if (file.tree.current || config_closes != 1 || file.tree.count != 3) return 49;
    ConfigPush(&file.tree, nullptr, "Desktop");
    int rate = 50;
    ConfigReadInt(&file.tree, nullptr, "Rate", &rate);
    String other{};
    ConstructString(&other, nullptr, "stock");
    ConfigReadString(&file.tree, nullptr, "Other", &other);
    if (rate != 75 || !other.data || std::strcmp(other.data, "stock")) return 50;
    DestroyString(&other);
    ConfigPop(&file.tree, nullptr);
    ConfigSaveFile(&file.tree, nullptr);
    std::rewind(config_output);
    char output[128]{};
    const auto output_size = std::fread(output, 1, sizeof(output) - 1, config_output);
    constexpr char expected[] = "\nDesktop(\n  Rate                 = 75\n)\n";
    if (config_closes != 2 || output_size != sizeof(expected) - 1 || std::strcmp(output, expected)) return 51;
    std::fclose(config_output);
    std::fclose(config_input);
    DestroyString(&file.path);
    DestroyConfigTreeNodes(&file.tree);
    if (allocations) return 52;

    loop_table[0x90 / 4] = reinterpret_cast<std::uintptr_t>(&DesktopSetTacticsKeyHandler);
    loop_table[0x94 / 4] = reinterpret_cast<std::uintptr_t>(&DesktopGetTacticsKeyHandler);
    DesktopSetTacticsKeyHandler(constructed, nullptr, original_desktop_keys);
    auto* popup_layer = static_cast<Layer*>(AllocateObject(popup_size));
    const auto popup_dimensions = MakeNativePoint(260, 110);
    Bitmap background{};
    background.rect = MakeNativeRect({});
    ConstructPopup(popup_layer, nullptr, "PopupFixture", nullptr, &popup_dimensions, &background);
    if (DesktopGetTacticsKeyHandler(constructed, nullptr) != nullptr) return 53;
    auto* popup_button = ConstructIObj(static_cast<Layer*>(AllocateObject(sizeof(Layer))), nullptr, "Confirm", nullptr);
    auto* button_bounds = &popup_button->rect;
    button_bounds->coordinates = {0, 0, 45, 14};
    AddPopupButton(popup_layer, nullptr, popup_button, 0);
    if (button_bounds->coordinates.x != 393 || button_bounds->coordinates.y != 249) return 54;
    using PopupKeys = void (*)(Layer*, void*, Layer**, DesktopKey*);
    const auto* popup_table = *reinterpret_cast<const std::uintptr_t* const*>(popup_layer);
    auto dispatch_keys = reinterpret_cast<PopupKeys>(popup_table[0x30 / 4]);
    Layer* empty_route = nullptr;
    DesktopKey enter{0, 28, 0};
    desktop_member<unsigned>(constructed, 0x140) = 3;
    dispatch_keys(popup_layer, nullptr, &empty_route, &enter);
    if (desktop_member<unsigned>(constructed, 0x140) != 1 ||
        desktop_member<int>(constructed, 0x138) != select_map_confirm) return 55;
    DeleteIObj(popup_button, nullptr, 1);
    DeletePopup(popup_layer, nullptr, 1);
    if (allocations || DesktopGetTacticsKeyHandler(constructed, nullptr) != original_desktop_keys) return 56;

    std::array<ChatSlot, 8> chat_controls{};
    for (unsigned i = 0; i < chat_controls.size(); ++i) {
        ::dk::mm_instant::lobby_chat_controls[i] = &chat_controls[i];
        dk::mm_instant_rules::SetSlotType(static_cast<int>(i), 0);
    }
    ::dk::g_instant_action = 1;
    reinterpret_cast<int&>(::dk::g_lobby_map_type) = 0;
    dk::mm_instant_rules::SetSlotType(0, 1);
    SetSlotReady(0, 1);
    dk::mm_instant_rules::SetSlotType(2, 3);
    dk::mm_instant_rules::SetSlotRelation(2, 0, 0);
    chat_controls[0].requested_type = 1;
    chat_controls[1].requested_type = 3;
    dk::mm_instant_rules::UpdateChatSlotType(nullptr, 0x16, nullptr);
    if (SlotType(0) != 1 || SlotType(1) != 3 || SlotType(2) != 0 || chat_controls[1].requested_type != 3 ||
        chat_controls[2].requested_type != 0 || (host_slot.flags & 8U) ||
        (computer_slot.team_bits & 31U) != 2 ||
        computer_slot.side_start_bits != 0xFFU ||
        dk::net_slots[2].relations[0] != 2) return 57;

    ::dk::g_original_authorized = 1;
    ::dk::g_expansion_authorized = 0;
    dk::player_media_receipts[1] = 1;
    cd_ok = 1;
    RequestLocalChatMedia();
    if (dk::player_media_receipts[0] != 1 || dk::player_media_receipts[1] ||
        dk::player_media_status[0].changed != 0 || dk::player_media_status[0].original != 1 ||
        dk::player_media_status[0].expansion != 0 || WaitForLocalChatMedia() != 1) return 58;
    cd_ok = 0;
    RequestLocalChatMedia();
    dk::player_media_receipts[0] = 0;
    media_tick_step = 15000;
    if (dk::player_media_status[0].changed != 1 || WaitForLocalChatMedia() != 0) return 59;

    const ButtonPoint press_offset{MakeNativePoint(0, 0).vtable, 3, 4};
    SetTIButtonPressOffset(&press_offset, nullptr);
    const auto button_rect = MakeNativeRect({12, 16, 0, 0});
    auto* button = static_cast<TIButton*>(AllocateObject(ti_button_size));
    ConstructTIButton(button, nullptr, "Fixture", button_event, &button_rect,
                      &background, &background, &background, &background, "Test", &font, &font, nullptr);
    DrawTIButton(button, nullptr, nullptr);
    if (label_x != 9 || label_y != 12 || std::strcmp(label_text, "Test")) return 60;
    auto* button_object = reinterpret_cast<Object*>(button);
    IOButtonMessage(button_object, nullptr, 2, mouse, nullptr);
    if (label_x != 12 || label_y != 16 || button_event_count != 1 || button_events[0] != 0x11) return 61;
    IOButtonMessage(button_object, nullptr, 1, mouse, nullptr);
    if (label_x != 9 || label_y != 12 || button_event_count != 2 || button_events[1] != 0x12) return 62;
    DeleteTIButton(button, nullptr, 1);
    if (allocations) return 63;

    button_event_count = 0;
    const auto value_rect = MakeNativeRect({2, 4, 10, 12});
    alignas(4) dk::TI_VALUE_BUTTON value_storage{};
    auto* value_button = reinterpret_cast<TIButton*>(&value_storage);
    int brush_value = 4;
    ConstructTIButtonInc(value_button, nullptr, "increment", button_event, &value_rect,
                         &background, &background, &background, &background, &brush_value, 3, 6);
    UpdateTIButtonInc(value_button, nullptr, 0x12, mouse);
    if (brush_value != 4 || button_event_count) return 103;
    UpdateTIButtonInc(value_button, nullptr, 0x11, mouse);
    UpdateTIButtonInc(value_button, nullptr, 0x11, mouse);
    if (brush_value != 6 || button_event_count != 1 || button_events[0] != 0xC) return 104;
    DeleteTIButton(value_button, nullptr, 0);
    button_event_count = 0;
    ConstructTIButtonSet(value_button, nullptr, "set", button_event, &value_rect,
                         &background, &background, &background, &background, &brush_value, 10, 4);
    mouse_data.x = 3;
    mouse_data.y = 5;
    UpdateTIButtonSet(value_button, nullptr, 0x11, mouse);
    if (brush_value != 10 || button_event_count != 1 || button_events[0] != 0xC) return 105;
    UpdateTIButtonSet(value_button, nullptr, 0x12, mouse);
    if (brush_value != 4 || button_event_count != 2 || button_events[1] != 0xC) return 106;
    DeleteTIButton(value_button, nullptr, 0);
    if (allocations) return 107;
    mouse_data.x = mouse_data.y = 0;

    alignas(4) std::array<std::byte, scroll_bitmap_object_size> bitmap_row_storage{};
    auto* bitmap_row = reinterpret_cast<ScrollBitmapObject*>(bitmap_row_storage.data());
    const auto brush_dimensions = MakeNativePoint(31, 29);
    ConstructScrollBitmapObject(bitmap_row, nullptr, &background, &background, &background, &background,
                                &brush_dimensions);
    const auto* brush_row_rect = &bitmap_row->rect;
    const auto* bitmap_row_flags = &bitmap_row->flags;
    if (brush_row_rect->coordinates.width != 31 || brush_row_rect->coordinates.height != 29 ||
        *bitmap_row_flags != 4 || allocations != (background.filename.data ? 4 : 0)) return 108;
    DeleteScrollBitmapObject(bitmap_row, nullptr, 0);
    if (allocations) return 109;

    alignas(4) std::array<std::byte, dynamic_label_size> dynamic_label_storage{};
    auto* dynamic_label = reinterpret_cast<DynamicLabel*>(dynamic_label_storage.data());
    ConstructBitmapDynamicLabel(dynamic_label, nullptr, "BrushLabel", nullptr, &label_rect, &background,
                                refresh_brush_label, &font, 1);
    label_text = nullptr;
    DynamicLabelObjectEvent(dynamic_label, nullptr, nullptr, 0x11, mouse);
    if (label_text) return 110;
    DynamicLabelObjectEvent(dynamic_label, nullptr, nullptr, 0xC, mouse);
    if (!label_text || std::strcmp(label_text, "Label") || label_x != 20 || label_y != 16) return 111;
    DeleteDynamicLabel(dynamic_label, nullptr, 0);
    if (allocations) return 112;

    ScrollBox brush_list_storage{};
    auto* brush_list = reinterpret_cast<Layer*>(&brush_list_storage);
    ScrollItem brushes[3]{};
    brushes[0].next = &brushes[1];
    brushes[1].next = &brushes[2];
    brushes[1].flags = 1;
    brush_list_storage.items.first = brushes;
    brush_list_storage.selected = 2;
    brush_list_storage.items.count = 3;
    std::srand(1);
    if (ScrollBoxRandomSelected(brush_list, nullptr) != &brushes[2] ||
        ScrollBoxRandomSelectedIndex(brush_list, nullptr) != 2 || allocations) return 113;

    String row_text{};
    ConstructString(&row_text, nullptr, "Option");
    auto* row = static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size));
    int selected_option = -1;
    ConstructScrollDropText(row, nullptr, &font, &font, &font, &row_text, &selected_option, 2, 1);
    DestroyString(&row_text);
    const auto* row_slots = *reinterpret_cast<const std::uintptr_t* const*>(row);
    using RowDraw = void (*)(ScrollDropText*, void*, const NativePoint*, const NativeRect*, unsigned);
    using RowEvent = void (*)(ScrollDropText*, void*, const NativePoint*, int);
    const auto offset = MakeNativePoint(4, 3);
    const auto clip = MakeNativeRect({100, 150, 20, 20});
    expect_clipped_print = true;
    reinterpret_cast<RowDraw>(row_slots[0x08 / 4])(row, nullptr, &offset, &clip, 4);
    expect_clipped_print = false;
    if (label_x != 109 || label_y != 153 || !label_text || std::strcmp(label_text, "Option")) return 64;
    auto deliver_row_event = reinterpret_cast<RowEvent>(row_slots[0x14 / 4]);
    deliver_row_event(row, nullptr, &offset, 3);
    if (selected_option != -1) return 65;
    deliver_row_event(row, nullptr, &offset, 4);
    if (selected_option != 2) return 66;
    using DeleteRow = ScrollText* (*)(ScrollText*, void*, unsigned);
    reinterpret_cast<DeleteRow>(row_slots[0])(reinterpret_cast<ScrollText*>(row), nullptr, 1);
    if (allocations) return 67;

    constexpr char preview_path[] = "runtime/future-of-war/dark/scenario/MULTI/2bah/tactics.mm";
    InstantScenarioHeader preview_header{};
    BrowseInstantScenario(&preview_header, preview_path);
    if (!preview_header.available || preview_header.width != 100 || preview_header.height != 100 ||
        preview_header.players != 2 || preview_header.starting_credits != 15000) return 68;
    LoadInstantScenario(preview_path);
    auto& native_header = dk::mm_instant::selected_scenario;
    auto& preview_bitmap = ::dk::mm_instant::active_menu.map_bitmap;
    auto& marker_groups = active_menu.map_markers;
    if (std::memcmp(&preview_header, &native_header, sizeof(preview_header)) ||
        preview_bitmap.width != 128 || preview_bitmap.height != 128 || allocations != 3 ||
        !preview_bitmap.pixels || preview_bitmap.pixels[0] != 3 || preview_bitmap.pixels[16383] != 2 ||
        !marker_groups[0] || !marker_groups[1] || marker_groups[0][0].x != 7 || marker_groups[0][0].y != 117) return 69;
    LoadInstantScenario(preview_path);
    if (allocations != 3) return 70;
    LoadInstantScenario("runtime/future-of-war/dark/scenario/MULTI/2bah/missing.tactics.mm");
    if (native_header.available || native_header.players != 2 || allocations != 3) return 71;
    dk::mm_instant::DeleteObject(preview_bitmap.pixels);
    dk::mm_instant::DeleteObject(marker_groups[0]);
    dk::mm_instant::DeleteObject(marker_groups[1]);
    if (allocations) return 72;

    strcpy_s(dk::tactics_save_state.scenarios_directory, "runtime/future-of-war/dark/scenario/MULTI");
    ::dk::mm_instant::active_menu.fonts[4] = &font;
    auto* map_list = static_cast<Layer*>(AllocateObject(ti_scrollbox_size));
    const auto list_rect = MakeNativeRect({0, 0, 100, 100});
    const ButtonPoint cell{MakeNativePoint(0, 0).vtable, 100, 12};
    ConstructTIScrollBox(map_list, nullptr, "MapList", nullptr, &background, &list_rect, &cell, 1);
    ::dk::mm_instant::lobby_map_list = map_list;
    CollectInstantMapRows();
    const auto* first_map = reinterpret_cast<ScrollBox*>(map_list)->items.first;
    const auto row_name = [](const ScrollItem* item) {
        return reinterpret_cast<const ScrollText*>(item)->text.data;
    };
    if (directory_closes != 1 || !first_map || !first_map->next || !first_map->next->next ||
        first_map->next->next->next || std::strcmp(row_name(first_map), "2alaska") ||
        std::strcmp(row_name(first_map->next), "2amazon") ||
        std::strcmp(row_name(first_map->next->next), "2bah")) return 73;
    std::array<std::uintptr_t, 17> label_table{};
    label_table[0x40 / 4] = reinterpret_cast<std::uintptr_t>(&set_picker_label);
    PickerLabel dimensions{label_table.data(), {}};
    PickerLabel players{label_table.data(), {}};
    lobby_map_dimensions = reinterpret_cast<StaticLabel*>(&dimensions);
    lobby_map_players = reinterpret_cast<StaticLabel*>(&players);
    lobby_map_popup = reinterpret_cast<Layer*>(box);
    reinterpret_cast<ScrollBox*>(map_list)->selected = 2;
    const auto before_draws = draw_calls;
    HighlightInstantMapRow(nullptr, select_map_highlight, nullptr);
    if (std::strcmp(dimensions.name, "100 x 100") || std::strcmp(players.name, "2") ||
        draw_calls != before_draws + 1) return 75;
    DeleteTIScrollBox(map_list, nullptr, 1);
    if (allocations) return 74;

    loop_table[0x3C / 4] = reinterpret_cast<std::uintptr_t>(&run_picker);
    loop_table[0x44 / 4] = reinterpret_cast<std::uintptr_t>(&close_picker);
    loop_table[0x48 / 4] = reinterpret_cast<std::uintptr_t>(&open_picker);
    loop_table[0x78 / 4] = reinterpret_cast<std::uintptr_t>(&skip_picker_draw);
    loop_table[0x7C / 4] = reinterpret_cast<std::uintptr_t>(&skip_picker_routes);
    auto* picker_root = ConstructIObj(static_cast<Layer*>(AllocateObject(sizeof(Layer))), nullptr, "PickerRoot", nullptr);
    dk::mm_instant_ui::object_set_invisible(reinterpret_cast<Object*>(picker_root), nullptr);
    DesktopAddLayer(constructed, nullptr, picker_root, nullptr);
    ::dk::mm_instant::active_menu.backdrop = picker_root;
    ::dk::mm_instant::active_menu.desktop = constructed;
    desktop_member<DesktopMousePoll>(constructed, 0x144) = &desktop_poll;
    auto* details = ConstructIOScrollBox(static_cast<Layer*>(AllocateObject(io_scrollbox_size)), nullptr,
        "Description", nullptr, &list_rect, &cell, 1, nullptr, nullptr);
    dk::mm_instant_ui::object_set_invisible(reinterpret_cast<Object*>(details), nullptr);
    DesktopAddLayer(constructed, nullptr, details, picker_root);
    ::dk::mm_instant::chat_lobby.description = details;
    for (auto*& entry : ::dk::mm_instant::active_menu.fonts) entry = &font;
    reinterpret_cast<unsigned&>(::dk::g_latin_fonts) = 1;
    ::dk::font_width_bytes(2)['A'] = 6;
    ::dk::g_instant_action = 1;
    reinterpret_cast<int&>(::dk::g_lobby_map_type) = 0;
    ::dk::mm_instant::chat_lobby.tech_level = 90;
    strcpy_s(dk::scenario_paths.name, 13, "2bah");
    const auto prior_allocations = allocations;
    SelectInstantMap(nullptr, 0, nullptr);
    if (allocations != prior_allocations || picker_lifecycle) return 76;
    SelectInstantMap(nullptr, select_map_release, nullptr);
    const auto* first_detail = reinterpret_cast<ScrollBox*>(details)->items.first;
    if (picker_lifecycle != 3 || briefing_clears != 1 || briefing_loads != 1 || directory_closes != 2 ||
        !first_detail || !first_detail->next || first_detail->next->next ||
        std::strcmp(row_name(first_detail), "Briefing line") ||
        std::strcmp(row_name(first_detail->next), "TechLevel Description for 90") ||
        desktop_member<DesktopMousePoll>(constructed, 0x144) != &desktop_poll ||
        DesktopGetTacticsKeyHandler(constructed, nullptr) != original_desktop_keys) return 77;

    ChatMinimap preview_control{};
    std::array<std::uintptr_t, 16> preview_table{};
    preview_table[0x3C / 4] = reinterpret_cast<std::uintptr_t>(&check_map_bitmap);
    preview_control.base.vtable = preview_table.data();
    ::dk::mm_instant::chat_lobby.preview = &preview_control;
    chat_lobby.map_details = &dimensions;
    chat_lobby.map_type = &players;
    String map_credits{};
    ::dk::mm_instant::lobby_credit_text = &map_credits;
    std::array<ChatSlot, 8> fake_slots{};
    for (unsigned i = 0; i < fake_slots.size(); ++i) {
        ::dk::mm_instant::lobby_chat_controls[i] = &fake_slots[i];
        dk::mm_instant_rules::SetSlotType(static_cast<int>(i), 0);
    }
    strcpy_s(dk::scenario_paths.preview, preview_path);
    ::dk::mm_instant::preview_pixels = nullptr;
    for (auto*& group : marker_groups) group = nullptr;
    reinterpret_cast<int&>(::dk::g_lobby_random_map) = 1;
    picker_lifecycle = 0;
    confirm_picker = true;
    SelectInstantMap(nullptr, select_map_release, nullptr);
    if (picker_lifecycle != 3 || briefing_clears != 2 || briefing_loads != 2 || directory_closes != 3 ||
        refreshed_slots != 1 || std::strcmp(::selected_scenario, "2bah") || !native_header.available ||
        std::strcmp(dimensions.name, "2bah 100x100 2plr") || std::strcmp(players.name, "Normal") ||
        std::strcmp(map_credits.data, "15000") || reinterpret_cast<int&>(::dk::g_lobby_random_map) ||
        fake_slots[1].requested_type != 3) return 79;
    DestroyString(&map_credits);
    dk::mm_instant::DeleteObject(preview_bitmap.pixels);
    dk::mm_instant::DeleteObject(marker_groups[0]);
    dk::mm_instant::DeleteObject(marker_groups[1]);
    DesktopRemoveLayer(constructed, nullptr, picker_root);
    if (allocations) return 78;

    std::puts("PASS Instant Action desktop, map picker, and solo Play rejection/retry fixtures");
}
