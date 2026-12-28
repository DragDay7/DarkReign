#include "menus/mm_instant_map_popup.h"
#include "menus/mm_instant_chat_state.h"
#include "menus/mm_instant_entry.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "menus/mm_instant_io.h"
#include <cctype>
#include <cstdio>
#ifdef _WIN32
#include <io.h>
#endif

#include "ui/briefing.h"
#include "platform/dk_platform.h"
#include "platform/mouse_wheel_capture.h"
#include "core/error.h"
#include "menus/mm_chat.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_desktop.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_maps.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_rules.h"
#include "menus/mm_instant_scenario.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_slider.h"
#include "core/random.h"
#include "core/tactics.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace dk::mm_instant {
namespace {

inline auto& desktop() noexcept { return ::dk::mm_instant::active_menu.desktop; }
inline auto& backdrop() noexcept { return ::dk::mm_instant::active_menu.backdrop; }
inline auto& map_popup() noexcept { return ::dk::mm_instant::lobby_map_popup; }
Layer* random_popup_storage{};
inline auto& random_popup() noexcept { return random_popup_storage; }
int random_filters_storage[5]{};
inline auto& random_filters() noexcept { return random_filters_storage; }
inline auto& random_map() noexcept { return reinterpret_cast<int&>(::dk::g_lobby_random_map); }
inline auto& map_list() noexcept { return ::dk::mm_instant::lobby_map_list; }
inline auto& map_mode() noexcept { return ::dk::mm_instant::chat_lobby.map_mode; }
inline auto& current_map_type() noexcept { return reinterpret_cast<int&>(::dk::g_lobby_map_type); }
inline auto& browse_map_type() noexcept { return reinterpret_cast<int&>(::dk::g_lobby_browse_type); }
inline auto& tech_level() noexcept { return ::dk::mm_instant::chat_lobby.tech_level; }
std::int16_t& scenario_tech_level() noexcept { return selected_scenario.tech_level; }
inline auto& dimensions() noexcept { return ::dk::mm_instant::lobby_map_dimensions; }
inline auto& players() noexcept { return ::dk::mm_instant::lobby_map_players; }
inline auto& description() noexcept { return ::dk::mm_instant::chat_lobby.description; }
inline auto& refresh_description() noexcept { return ::dk::mm_instant::chat_lobby.refresh_description; }
inline int& latin_fonts() noexcept { return ::dk::g_latin_fonts; }
inline int& instant_action() noexcept { return ::dk::g_instant_action; }
inline auto& fonts() noexcept { return ::dk::mm_instant::active_menu.fonts; }

template<class Fn, class Object>
Fn method(Object* object, std::size_t offset) {
    return reinterpret_cast<Fn>((*reinterpret_cast<const std::uintptr_t* const*>(object))[offset / 4]);
}


void attach(Layer* parent, void* child) {
    using namespace mm_instant_ui;
    object_add(reinterpret_cast<Object*>(parent), nullptr, static_cast<Object*>(child));
}

struct Art {
    String name{};
    Bitmap bitmap{};

    Art(const char* filename, LayerRect extent) {
        ConstructString(&name, nullptr, filename);
        const auto rect = MakeNativeRect(extent);
        ConstructBitmap(&bitmap, nullptr, &name, &rect, 0);
    }
    ~Art() {
        DestroyBitmap(&bitmap, nullptr);
        DestroyString(&name);
    }
};

TIButton* make_button(const char* name, const char* caption, const std::array<const char*, 4>& art,
                      LayerRect source, LayerRect bounds, bool arrow) {
    Art active_focus(art[0], {source.x + (arrow ? source.width * 2 : 0), source.y, source.width, source.height});
    Art active(art[1], {source.x + (arrow ? source.width * 2 : 0), source.y, source.width, source.height});
    Art focus(art[2], {source.x + (arrow ? source.width : 0), source.y, source.width, source.height});
    Art normal(art[3], source);
    const auto rect = MakeNativeRect(bounds);
    return ConstructTIButton(static_cast<TIButton*>(AllocateObject(ti_button_size)), nullptr, name, nullptr,
                             &rect, &normal.bitmap, &focus.bitmap, &active.bitmap, &active_focus.bitmap,
                             caption ? caption : nullptr, arrow ? nullptr : fonts()[6],
                             arrow ? nullptr : fonts()[7], arrow ? nullptr : fonts()[8]);
}

StaticLabel* add_label(Layer* popup, const char* name, const char* caption,
                       LayerRect bounds, int font, int alignment) {
    const auto rect = MakeNativeRect(bounds);
    auto* label = ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)), nullptr,
                                       name, nullptr, &rect, caption, fonts()[font], alignment);
    attach(popup, label);
    return label;
}

} // namespace

int ChangeChatMapPickerMode(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x16) return 0;
    Tactics_SetScenarioDir(browse_map_type() == 0 ? 2 : 3);
    CollectInstantMapRows();
    auto* popup = map_popup();
    method<void (*)(Layer*, void*, const NativeRect*)>(popup, 0x20)(popup, nullptr, nullptr);
    return 0;
}

namespace {

void popup_poll(Mouse* mouse) {
    if (!instant_action())
        ::dk::mm_instant::ChatPopupPoll(mouse);
}

MouseWheelCapture map_wheel;

void scroll_map_list(Mouse* mouse, std::int64_t delta) {
    if (!delta) return;
    const auto& pointer = desktop()->mouse;
    if (pointer.buttons & 1U) return;

    auto* list = map_list();
    const auto& box = *reinterpret_cast<const ScrollBox*>(list);
    const auto over = [&](const LayerRect& rect) {
        return pointer.x >= rect.x && pointer.x < rect.x + rect.width &&
               pointer.y >= rect.y && pointer.y < rect.y + rect.height;
    };
    const bool over_rows = over(box.rect.coordinates);
    if (!over_rows && !(box.vertical && over(box.vertical->rect.coordinates))) return;

    constexpr int rows_per_notch = 3;
    const int maximum = std::max(0, box.extent.y - box.rect.coordinates.height);
    const auto notches = std::clamp<std::int64_t>(delta, -box.items.count, box.items.count);
    const auto offset = notches * rows_per_notch * box.cell.y;
    const int y = static_cast<int>(std::clamp<std::int64_t>(box.position.y - offset, 0, maximum));
    if (y == box.position.y) return;

    const auto position = MakeNativePoint(box.position.x, y);
    ScrollBoxSetPosition(list, nullptr, &position);
    // Clicks use the cached hover index, even if the pointer hasn't moved.
    if (over_rows)
        mm_instant_ui::scrollbox_hover(reinterpret_cast<mm_instant_ui::Object*>(list), nullptr,
                                     reinterpret_cast<mm_instant_ui::Mouse*>(mouse));
}

void map_selection_poll(Mouse* mouse) {
    scroll_map_list(mouse, map_wheel.take_steps());
    popup_poll(mouse);
}

void populate_map_picker_mode(Layer* popup, int x, int y) {
    const auto closed = MakeNativeRect({x + 269, y + 166, 107, 25});
    const auto opened = MakeNativeRect({x + 274, y + 191, 97, 5});
    const ButtonPoint cell{MakeNativePoint(0, 0).vtable, 97, 5};
    auto* mode = [&] {
        Art open_focus(original_data::str_0060608C, {214, 0, 107, 25});
        Art open(original_data::str_00606098, {214, 0, 107, 25});
        Art closed_focus(original_data::str_006060A4, {107, 0, 107, 25});
        Art closed_art(original_data::str_006060B0, {0, 0, 107, 25});
        return ConstructTIScrollDropDown(static_cast<Layer*>(AllocateObject(ti_scroll_dropdown_size)),
            nullptr, original_data::str_006060BC, ChangeChatMapPickerMode, &closed_art.bitmap, &closed_focus.bitmap,
            &open.bitmap, &open_focus.bitmap, &closed, &opened, &cell, 1);
    }();
    attach(popup, mode);
    map_mode() = mode;
    const auto add_mode = [&](int value, const char* key, const char* fallback) {
        String caption{};
        FormatChatPlayString(key, &caption, fallback);
        auto* row = static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size));
        ConstructScrollDropText(row, nullptr, fonts()[6], fonts()[7], fonts()[8],
                                &caption, &browse_map_type(), value, 1);
        DestroyString(&caption);
        DropDownAddItem(mode, nullptr, reinterpret_cast<ScrollItem*>(row));
    };
    add_mode(0, original_data::str_006060D4, original_data::str_006060CC);
    add_mode(1, original_data::str_006060F0, original_data::str_006060E8);
    DropDownSetSelectedIndex(mode, nullptr, current_map_type());
    if (instant_action())
        method<void (*)(Layer*, void*)>(mode, 0x08)(mode, nullptr);
}

struct RandomMapOption {
    const char* caption;
    const char* key;
};

void add_random_filter(Layer* popup, LayerRect bounds, const char* name, const std::array<const char*, 4>& art,
                       int& selection, std::span<const RandomMapOption> options) {
    const auto origin = popup->rect.coordinates;
    const auto closed = MakeNativeRect({origin.x + bounds.x, origin.y + bounds.y, bounds.width, 16});
    const auto opened = MakeNativeRect({origin.x + bounds.x + 5, origin.y + bounds.y + 16, 125, 5});
    const ButtonPoint cell{MakeNativePoint(0, 0).vtable, 125, 5};
    Art open_focus(art[0], {405, 0, 135, 16});
    Art open(art[1], {270, 0, 135, 16});
    Art closed_focus(art[2], {135, 0, 135, 16});
    Art closed_art(art[3], {0, 0, 135, 16});
    auto* drop = ConstructTIScrollDropDown(static_cast<Layer*>(AllocateObject(ti_scroll_dropdown_size)),
        nullptr, name, ChatRandomMapRedraw, &closed_art.bitmap, &closed_focus.bitmap,
        &open.bitmap, &open_focus.bitmap, &closed, &opened, &cell, 1);
    attach(popup, drop);
    int value = 0;
    for (const auto& option : options) {
        String caption{};
        FormatChatPlayString(option.key, &caption, option.caption);
        auto* row = static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size));
        ConstructScrollDropText(row, nullptr, fonts()[6], fonts()[7], fonts()[8], &caption, &selection, value++, 1);
        DestroyString(&caption);
        DropDownAddItem(drop, nullptr, reinterpret_cast<ScrollItem*>(row));
    }
    DropDownSetSelectedIndex(drop, nullptr, 0);
}

void populate_random_picker(Layer* popup) {
    const auto origin = popup->rect.coordinates;
    const auto add_button = [&](int slot, const char* name, const char* caption,
                                const std::array<const char*, 4>& art, int x) {
        auto* button = make_button(name, caption, art, {x, 210, 90, 25},
                                   {origin.x + x, origin.y + 210, 90, 25}, false);
        AddPopupButton(popup, nullptr, reinterpret_cast<Layer*>(button), slot);
    };
    add_button(0, original_data::str_00606364, original_data::str_00606320, {original_data::str_00606354, original_data::str_00606344, original_data::str_00606334, original_data::str_00606324}, 69);
    add_button(1, original_data::str_006063BC, original_data::str_00606374, {original_data::str_006063AC, original_data::str_0060639C, original_data::str_0060638C, original_data::str_0060637C}, 239);
    add_label(popup, original_data::str_006063DC, original_data::str_006063D0, {origin.x + 100, origin.y, 200, 20}, 0, 1);
    constexpr RandomMapOption type_options[]{{original_data::str_006064EC, original_data::str_006064F4}, {original_data::str_00606508, original_data::str_00606510}};
    constexpr RandomMapOption size_options[]{
        {original_data::str_00606560, original_data::str_00606568}, {original_data::str_0060657C, original_data::str_00606584}, {original_data::str_00606598, original_data::str_006065A0}, {original_data::str_006065B4, original_data::str_006065BC}, {original_data::str_006065D0, original_data::str_006065D8}};
    constexpr RandomMapOption player_options[]{
        {original_data::str_00606624, original_data::str_0060662C}, {original_data::str_00606644, original_data::str_00606650}, {original_data::str_00606668, original_data::str_00606678}, {original_data::str_00606690, original_data::str_006066A0},
        {original_data::str_006066B8, original_data::str_006066C8}, {original_data::str_006066E0, original_data::str_006066EC}, {original_data::str_00606704, original_data::str_00606714}, {original_data::str_0060672C, original_data::str_0060673C}};
    constexpr RandomMapOption well_options[]{
        {original_data::str_00606790, original_data::str_00606798}, {original_data::str_006067B0, original_data::str_006067B8}, {original_data::str_006067D0, original_data::str_006067DC}, {original_data::str_006067F4, original_data::str_00606800}};
    constexpr RandomMapOption mine_options[]{
        {original_data::str_00606854, original_data::str_0060685C}, {original_data::str_00606874, original_data::str_0060687C}, {original_data::str_00606894, original_data::str_006068A0}, {original_data::str_006068B8, original_data::str_006068C4}};
    struct Filter {
        int x, y;
        const char* caption;
        const char* label;
        const char* name;
        std::array<const char*, 4> art;
        std::span<const RandomMapOption> options;
    };
    const Filter filters[]{
        {131, 37, original_data::str_006063F0, original_data::str_006063FC, original_data::str_006064DC,
         {original_data::str_006064AC, original_data::str_006064B8, original_data::str_006064C4, original_data::str_006064D0}, type_options},
        {36, 85, original_data::str_00606410, original_data::str_0060641C, original_data::str_00606554,
         {original_data::str_00606524, original_data::str_00606530, original_data::str_0060653C, original_data::str_00606548}, size_options},
        {36, 139, original_data::str_00606430, original_data::str_00606444, original_data::str_00606618,
         {original_data::str_006065E8, original_data::str_006065F4, original_data::str_00606600, original_data::str_0060660C}, player_options},
        {228, 85, original_data::str_0060645C, original_data::str_00606470, original_data::str_00606784,
         {original_data::str_00606754, original_data::str_00606760, original_data::str_0060676C, original_data::str_00606778}, well_options},
        {228, 139, original_data::str_00606484, original_data::str_00606498, original_data::str_00606848,
         {original_data::str_00606818, original_data::str_00606824, original_data::str_00606830, original_data::str_0060683C}, mine_options},
    };
    for (int index = 0; const auto& filter : filters) {
        add_label(popup, filter.label, filter.caption, {origin.x + filter.x, origin.y + filter.y, 135, 24}, 1, 1);
        add_random_filter(popup, {filter.x, filter.y + 24, 135, 16}, filter.name, filter.art,
                          random_filters()[index++], filter.options);
    }
}

bool matches_random_filters(const InstantScenarioHeader& header) {
    const auto& filters = random_filters();
    const auto area = static_cast<std::uint32_t>(header.width) * static_cast<std::uint32_t>(header.height);
    const int size = area < 0x15F9U ? 1 : area < 0x57E4U ? 2 : area < 0xBD10U ? 3 : 4;
    const auto matches_density = [&](int filter, int count) {
        return filter == 0 || (filter == 1 && count < header.players) ||
               (filter == 2 && count >= header.players && count <= 2 * header.players) ||
               (filter == 3 && count > 2 * header.players);
    };
    return (!filters[1] || filters[1] == size) &&
           (!filters[2] || filters[2] + 1 == header.players) &&
           matches_density(filters[3], header.marker_counts[0]) &&
           matches_density(filters[4], header.marker_counts[1]);
}

std::vector<std::string> collect_random_maps() {
    // Pinned CRT find-data layout, shared with the ordinary map picker.
    using FindData = _finddata_t;
    const auto first = FindMapDirectory;
    const auto next = NextMapDirectory;
    const auto close = CloseMapDirectory;
    const auto* directory = ::dk::tactics_save_state.scenarios_directory;
    const auto search = std::string(directory) + original_data::str_006068E0;
    FindData entry{};
    const auto handle = first(search.c_str(), &entry);
    if (handle == -1)
        Error_ReportAt(original_data::str_00606F2C, 0x1651, 0, original_data::str_00606F5C, directory);
    std::vector<std::string> candidates;
    do {
        if ((entry.attrib & 0x10U) == 0 || !std::strcmp(entry.name, ".") || !std::strcmp(entry.name, ".."))
            continue;
        LowercaseMapDirectory(entry.name);
        entry.name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(entry.name[0])));
        Tactics_SetScenarioName(entry.name);
        LoadInstantScenario(::dk::scenario_paths.preview);
        const auto& header = selected_scenario;
        if (header.available && matches_random_filters(header))
            candidates.emplace_back(entry.name);
    } while (next(handle, &entry) == 0);
    close(handle);
    return candidates;
}

ScrollItem* add_briefing_row(const char* value, InterfaceFont* font, const InterfaceRemap* remap, int priority) {
    String caption{};
    ConstructString(&caption, nullptr, value);
    auto* row = static_cast<ScrollText*>(AllocateObject(chat_rule_row_size));
    ConstructChatRuleRow(row, font, remap, &caption, priority);
    DestroyString(&caption);
    auto* item = reinterpret_cast<ScrollItem*>(row);
    ScrollBoxInsertItem(description(), nullptr, item);
    return item;
}

void append_briefing_line(const char* line) {
    add_briefing_row(line, fonts()[4], nullptr, 0);
}

} // namespace

void ChatAddBriefingLine(const char* line) {
    append_briefing_line(line);
}

int ChatBriefingCharacterWidth(int character) {
    const auto index = static_cast<std::uint8_t>(character);
    if (latin_fonts()) return ::dk::font_width_bytes(fonts()[4]->index)[index];
    return ::dk::japanese_font_state.widths[index];
}

namespace {

void describe_tech_level(String& description) {
    // The two pinned switch tables use different copies of the localized keys.
    const auto scenario_default = tech_level() == 100;
    const int level = scenario_default ? scenario_tech_level() : tech_level();
    if (level < 40 || level > 90 || level % 10) {
        ConstructString(&description, nullptr, scenario_default ? original_data::str_00607FA4 : original_data::str_006080E0);
        return;
    }
    const auto& texts = scenario_default ? original_data::scenario_tech_descriptions
                                         : original_data::selected_tech_descriptions;
    const auto* fallback = texts[(90 - level) / 10].data();
    FormatChatPlayString(fallback + 0x20, &description, fallback);
}

} // namespace

void ChatUpdateTechDescription() {
    auto* const details = description();
    auto* tech = reinterpret_cast<ScrollBox*>(details)->items.first;
    while (tech && reinterpret_cast<const ChatRuleRow*>(tech)->priority != 99999) tech = tech->next;
    if (!tech) {
        const InterfaceRemap remap{::dk::palette_remaps, 0x500};
        tech = add_briefing_row(original_data::str_00607E68, fonts()[5], &remap, 99999);
    }
    String caption{};
    describe_tech_level(caption);
    String assigned{};
    AssignStringObject(&reinterpret_cast<ScrollText*>(tech)->text, nullptr, &assigned, &caption);
    DestroyString(&assigned);
    DestroyString(&caption);
    auto* active = desktop();
    method<void (*)(Desktop*, void*, const NativeRect*)>(active, 0x78)(
        active, nullptr, &details->rect);
}

void ChatLoadBriefing() {
    const auto* scenario = ::dk::scenario_paths.name;
    const auto format = &std::sprintf;
    char path[260]{};
    format(path, original_data::str_006078F4, ::dk::tactics_save_state.scenarios_directory, scenario, scenario);
    if (brf_loadbriefing(path, 1, 279, latin_fonts() ? ChatBriefingCharacterWidth : nullptr, ChatAddBriefingLine)
        && !::dk::g_instant_action) {
        append_briefing_line(original_data::str_00607904);
        String heading{};
        FormatChatPlayString(original_data::str_00607910, &heading, original_data::str_00607908);
        append_briefing_line(heading.data);
        DestroyString(&heading);
        append_briefing_line(original_data::str_00607928);
    }
    auto* const details = description();
    ScrollBoxRefresh(details, nullptr);
}

void ChatResetBriefingRules() {
    auto* details = description();
    ScrollBoxClear(details, nullptr);
    refresh_description() = 1;
    brf_clearcustomrules();
    ChatLoadBriefing();
    ChatUpdateTechDescription();
    ScrollBoxSetIndexPosition(details, nullptr, 0);
}

void UpdateMapPickerBriefing() {
    ChatLoadBriefing();
    ChatUpdateTechDescription();
}

int ChatRandomMapRedraw(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (auto* control = random_popup(); event == 0x16 && control) {
        method<void (*)(Layer*, void*, const NativeRect*)>(control, 0x20)(control, nullptr, nullptr);
    }
    return 0;
}

int SelectChatRandomMap(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (event != 0x12)
        return 0;

    for (auto& filter : random_filters())
        filter = 0;
    const auto size = MakeNativePoint(400, 259);
    auto* popup = [&] {
        Art background(original_data::str_00606304, {0, 0, 400, 259});
        return ConstructPopup(static_cast<Layer*>(AllocateObject(popup_size)), nullptr,
                              original_data::str_00606314, nullptr, &size, &background.bitmap);
    }();
    attach(backdrop(), popup);
    random_popup() = popup;
    populate_random_picker(popup);

    auto* active = desktop();
    auto& poll = active->poll;
    const auto previous_poll = poll;
    poll = popup_poll;
    method<void (*)(Desktop*, void*, Layer*)>(active, 0x48)(active, nullptr, popup);
    const int result = method<int (*)(Desktop*, void*, Layer*, int)>(active, 0x3C)(active, nullptr, popup, 0);
    method<void (*)(Desktop*, void*, Layer*, int)>(active, 0x44)(active, nullptr, popup, 0);
    poll = previous_poll;
    random_popup() = nullptr;
    if (result != select_map_confirm)
        return 0;

    const std::string previous_scenario(::dk::scenario_paths.name);
    Tactics_SetScenarioDir(random_filters()[0] == 0 ? 2 : 3);
    const auto candidates = collect_random_maps();
    if (candidates.empty()) {
        ShowChatPlayMessage(original_data::str_00606EA8, original_data::str_00606E8C);
        Tactics_SetScenarioDir(current_map_type() == 0 ? 2 : 3);
        Tactics_SetScenarioName(previous_scenario.c_str());
        LoadInstantScenario(::dk::scenario_paths.preview);
        return 0;
    }
    const auto index = Random_NonSync(static_cast<std::uint32_t>(candidates.size()));
    current_map_type() = random_filters()[0];
    random_map() = 1;
    RefreshInstantScenarioSelection(candidates[index].c_str());
    ChatResetBriefingRules();
    method<void (*)(Desktop*, void*, const NativeRect*)>(active, 0x78)(active, nullptr, nullptr);
    return 0;
}

int SelectInstantMap(mm_instant_ui::Object*, int event, mm_instant_ui::Mouse*) {
    if (!BeginInstantMapSelection(event)) return 0;
    if (!instant_action()) {
        browse_map_type() = current_map_type();
        Tactics_SetScenarioDir(browse_map_type() == 0 ? 2 : 3);
    }
    auto* storage = static_cast<Layer*>(AllocateObject(popup_size));
    const auto size = MakeNativePoint(400, 259);
    auto* popup = [&] {
        Art background(original_data::str_00605EDC, {0, 0, 400, 259});
        return ConstructPopup(storage, nullptr, original_data::str_00605EE8, nullptr, &size, &background.bitmap);
    }();
    attach(backdrop(), popup);
    map_popup() = popup;
    const auto origin = popup->rect.coordinates;
    const auto x = origin.x;
    const auto y = origin.y;

    auto* confirm = make_button(original_data::str_00605F30, original_data::str_00605EF4, {original_data::str_00605F00, original_data::str_00605F0C, original_data::str_00605F18, original_data::str_00605F24},
                                {110, 210, 90, 25}, {x + 110, y + 210, 90, 25}, false);
    AddPopupButton(popup, nullptr, reinterpret_cast<Layer*>(confirm), 0);
    auto* cancel = make_button(original_data::str_00605F78, original_data::str_00605F40, {original_data::str_00605F48, original_data::str_00605F54, original_data::str_00605F60, original_data::str_00605F6C},
                               {278, 210, 90, 25}, {x + 278, y + 210, 90, 25}, false);
    AddPopupButton(popup, nullptr, reinterpret_cast<Layer*>(cancel), 1);

    add_label(popup, original_data::str_00605F98, original_data::str_00605F8C, {x + 100, y + (latin_fonts() ? 0 : 7), 200, 20}, 0, 1);
    add_label(popup, original_data::str_00605FC0, original_data::str_00605FB0, {x + 35, y + 19, 114, 24}, 1, 0);
    add_label(popup, original_data::str_00605FE4, original_data::str_00605FD8, {x + 266, y + 39, 114, 24}, 1, 1);
    add_label(popup, original_data::str_00606010, original_data::str_00605FFC, {x + 266, y + 91, 114, 24}, 1, 1);
    add_label(popup, original_data::str_00606034, original_data::str_00606028, {x + 266, y + 143, 114, 24}, 1, 1);
    dimensions() = add_label(popup, original_data::str_00606050, original_data::str_0060604C, {x + 266, y + 64, 114, 24}, 4, 1);
    players() = add_label(popup, original_data::str_00606070, original_data::str_0060606C, {x + 266, y + 118, 114, 24}, 4, 1);

    populate_map_picker_mode(popup, x, y);
    const auto list_bounds = MakeNativeRect({x + 28, y + 45, 220, 162});
    const ButtonPoint list_cell{MakeNativePoint(0, 0).vtable, 220, 13};
    auto* list = [&] {
        Art background(original_data::str_00606104, {28, 45, 220, 162});
        return ConstructTIScrollBox(static_cast<Layer*>(AllocateObject(ti_scrollbox_size)), nullptr,
                                    original_data::str_00606110, HighlightInstantMapRow, &background.bitmap,
                                    &list_bounds, &list_cell, 1);
    }();
    attach(popup, list);
    const auto slider_bounds = MakeNativeRect({x + 249, y + 41, 15, 166});
    auto* slider = ConstructTISlider(static_cast<Layer*>(AllocateObject(slider_size)), nullptr, original_data::str_00606124,
                                     nullptr, &slider_bounds, 1, nullptr, nullptr, nullptr, nullptr);
    ScrollBoxAddVerticalSlider(list, nullptr, slider);
    map_list() = list;

    auto* up = make_button(original_data::str_00606158, 0, {original_data::str_00606138, original_data::str_00606140, original_data::str_00606148, original_data::str_00606150},
                           {0, 0, 16, 16}, {}, true);
    SliderAddDecreaseButton(slider, nullptr, up);
    auto* down = make_button(original_data::str_0060618C, 0, {original_data::str_0060615C, original_data::str_00606168, original_data::str_00606174, original_data::str_00606180},
                             {0, 0, 16, 16}, {}, true);
    SliderAddIncreaseButton(slider, nullptr, down);
    CollectInstantMapRows();

    auto* active = desktop();
    auto& poll = active->poll;
    const auto previous_poll = poll;
    poll = popup_poll;
    method<void (*)(Desktop*, void*, Layer*)>(active, 0x48)(active, nullptr, popup);
    poll = map_selection_poll;
    map_wheel.start();
    const int result = method<int (*)(Desktop*, void*, Layer*, int)>(active, 0x3C)(active, nullptr, popup, 0);
    map_wheel.stop();
    poll = popup_poll;
    const auto& box = *reinterpret_cast<const ScrollBox*>(list);
    auto* row = result == select_map_confirm ? box.items.first : nullptr;
    for (int i = box.selected; row && i > 0; --i) row = row->next;
    ApplyInstantMapSelection(result, row ? reinterpret_cast<const ScrollText*>(row)->text.data : nullptr,
                             RefreshInstantScenarioSelection);
    method<void (*)(Desktop*, void*, Layer*, int)>(active, 0x44)(active, nullptr, popup, 0);
    poll = previous_poll;
    mm_instant_rules::AnnounceRules();
    auto* details = description();
    method<void (*)(Layer*, void*)>(details, 0x60)(details, nullptr);
    refresh_description() = 1;
    brf_clearcustomrules();
    UpdateMapPickerBriefing();
    method<void (*)(Layer*, void*, int)>(details, 0x64)(details, nullptr, 0);
    method<void (*)(Desktop*, void*, const NativeRect*)>(active, 0x78)(active, nullptr, nullptr);
    return 0;
}

} // namespace dk::mm_instant
