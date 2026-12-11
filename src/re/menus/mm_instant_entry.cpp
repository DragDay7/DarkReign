#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_chat_state.h"
#include "menus/mm_instant_scenario.h"
#include "net/net_session.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include <cstdio>
#include <cstdlib>
#include "menus/mm_chat.h"

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstring>

#include "ai/ai.h"
#include "core/crc32.h"
#include "render/cursor.h"
#include "core/debug.h"
#include "platform/dk_platform.h"
#include "core/error.h"
#include "render/font.h"
#include "render/graph.h"
#include "sim/iterate.h"
#include "core/mlstring.h"
#include "menus/mm_instant_button.h"
#include "menus/mm_instant_desktop_live.h"
#include "menus/mm_instant_dropdown.h"
#include "menus/mm_instant_layers.h"
#include "menus/mm_instant_main_page.h"
#include "menus/mm_instant_minimap.h"
#include "menus/mm_instant_rules.h"
#include "menus/mm_instant_ui.h"
#include "core/tactics.h"
#include "io/tftact.h"
#include "core/tlog.h"
#include "core/utils.h"

namespace dk {
namespace mm_instant {
namespace {

using Font = InterfaceFont;


inline std::uint32_t& object_allocations() noexcept { return ::dk::g_interface_allocations; }
inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }

auto& menu_root() noexcept { return active_menu.asset_root; }
auto& desktop() noexcept { return active_menu.desktop; }
auto& backdrop() noexcept { return active_menu.backdrop; }
auto& transient_objects() noexcept { return active_menu.map_markers; }

Layer* backdrop_alias_storage{};
inline auto& backdrop_alias() noexcept { return backdrop_alias_storage; }
inline auto& main_page() noexcept { return ::dk::mm_instant::lobby_main_page; }
inline auto& chat_page() noexcept { return ::dk::mm_instant::chat_lobby.page; }
inline auto& previous_page() noexcept { return ::dk::mm_instant::chat_lobby.return_page; }
inline auto& chat_background() noexcept { return ::dk::lobby_background_asset; }
inline auto& chat_slots() noexcept { return ::dk::mm_instant::lobby_chat_controls; }
inline auto& chat_ended() noexcept { return ::dk::g_chat_ended; }
inline auto& chat_initial_refresh() noexcept { return ::dk::mm_instant::chat_lobby.initial_refresh; }
std::int16_t& selected_map_slots() noexcept { return selected_scenario.players; }
inline auto& menu_buffer() noexcept { return ::dk::mm_instant::preview_pixels; }
inline auto& menu_palette_parameters() noexcept { return ::dk::interface_frame_palette; }
inline auto& desktop_asset_directory() noexcept { return ::dk::desktop_assets; }
inline std::uint32_t& desktop_shared_flags() noexcept { return ::dk::g_desktop_default_flags; }

inline int& use_latin_fonts() noexcept { return ::dk::g_latin_fonts; }
inline int& instant_action() noexcept { return ::dk::g_instant_action; }
inline auto& resume_network_session() noexcept { return ::dk::g_resume_network_session; }
inline int& menu_result() noexcept { return ::dk::g_video_state; }
auto& address_book() noexcept { return internet_address_book; }
inline auto& rule_flags() noexcept { return ::dk::net_current_session.rules.options; }
inline auto& rule_scenario() noexcept { return ::dk::net_current_session.rules.scenario; }
inline auto& rule_credits() noexcept { return ::dk::net_current_session.rules.credits; }
inline auto& rule_mission() noexcept { return reinterpret_cast<std::uint8_t&>(::dk::net_current_session.descriptor.flags); }
inline int& session_is_host() noexcept { return ::dk::g_session_is_host; }
inline std::uint16_t& local_player_id() noexcept { return ::dk::g_local_player_id; }
inline auto& session_start_pending() noexcept { return ::dk::g_session_launch_pending; }


template<class Fn>
Fn virtual_slot(void* object, std::size_t offset) {
    const auto* table = *static_cast<const std::uintptr_t* const*>(object);
    return reinterpret_cast<Fn>(table[offset / 4]);
}

void add_layer(Layer* parent, Layer* child) {
    mm_instant_ui::object_add(reinterpret_cast<mm_instant_ui::Object*>(parent), nullptr,
                             reinterpret_cast<mm_instant_ui::Object*>(child));
}

struct ModalBitmap {
    String filename{};
    Bitmap bitmap{};

    ModalBitmap(const char* path, const LayerRect& region) {
        ConstructString(&filename, nullptr, path);
        const auto rect = MakeNativeRect(region);
        ConstructBitmap(&bitmap, nullptr, &filename, &rect, 0);
    }

    ~ModalBitmap() {
        DestroyBitmap(&bitmap, nullptr);
        DestroyString(&filename);
    }
};

struct ModalButtonStyle {
    const char* name;
    const char* title;
    const char* active_focus_art;
    const char* active_art;
    const char* focus_art;
    const char* normal_art;
    LayerRect region;
    int slot;
};

constexpr LayerRect ok_region{120, 132, 138, 44};
constexpr LayerRect yes_region{69, 131, 117, 37};
constexpr LayerRect no_region{194, 131, 108, 37};
constexpr ModalButtonStyle ok_button{
    original_data::str_00601CBC, original_data::str_00601C78, original_data::str_00601C7C, original_data::str_00601C8C, original_data::str_00601C9C, original_data::str_00601CAC, ok_region, 0};
constexpr ModalButtonStyle ok_poll_button{
    original_data::str_00601D68, original_data::str_00601D24, original_data::str_00601D28, original_data::str_00601D38, original_data::str_00601D48, original_data::str_00601D58, ok_region, 0};
constexpr ModalButtonStyle confirm_yes_button{
    original_data::str_00601E7C, original_data::str_00601E38, original_data::str_00601E3C, original_data::str_00601E4C, original_data::str_00601E5C, original_data::str_00601E6C, yes_region, 2};
constexpr ModalButtonStyle confirm_no_button{
    original_data::str_00601EC8, original_data::str_00601E84, original_data::str_00601E88, original_data::str_00601E98, original_data::str_00601EA8, original_data::str_00601EB8, no_region, 3};
constexpr ModalButtonStyle yes_button{
    original_data::str_00602028, original_data::str_00601FE4, original_data::str_00601FE8, original_data::str_00601FF8, original_data::str_00602008, original_data::str_00602018, yes_region, 2};
constexpr ModalButtonStyle no_button{
    original_data::str_00602074, original_data::str_00602030, original_data::str_00602034, original_data::str_00602044, original_data::str_00602054, original_data::str_00602064, no_region, 3};
constexpr ModalButtonStyle have_cd_button{
    original_data::str_00602124, original_data::str_006020DC, original_data::str_006020E4, original_data::str_006020F4, original_data::str_00602104, original_data::str_00602114, yes_region, 2};
constexpr ModalButtonStyle no_cd_button{
    original_data::str_00602178, original_data::str_00602130, original_data::str_00602138, original_data::str_00602148, original_data::str_00602158, original_data::str_00602168, no_region, 3};

struct ModalStyle {
    const char* name;
    const char* background;
    const ModalButtonStyle& first;
    const ModalButtonStyle* second;
    int description_height;
};
constexpr ModalStyle error_dialog{original_data::str_00601C6C, original_data::str_00601C5C, ok_button, nullptr, 70};
constexpr ModalStyle polling_error_dialog{original_data::str_00601D18, original_data::str_00601D08, ok_poll_button, nullptr, 70};
constexpr ModalStyle confirm_dialog{original_data::str_00601E2C, original_data::str_00601E1C, confirm_yes_button, &confirm_no_button, 46};
constexpr ModalStyle yes_no_dialog{original_data::str_00601FD8, original_data::str_00601FC8, yes_button, &no_button, 46};
constexpr ModalStyle have_cd_dialog{original_data::str_006020D0, original_data::str_006020C0, have_cd_button, &no_cd_button, 46};

struct ModalLocalization {
    const char* suffix;
    const char* source;
    int line;
    const char* warning;
};
constexpr ModalLocalization error_localization{original_data::str_00601C18, original_data::str_00601C20, 0x162, original_data::str_00601C4C};
constexpr ModalLocalization polling_error_localization{original_data::str_00601CC4, original_data::str_00601CCC, 0x198, original_data::str_00601CF8};
constexpr ModalLocalization confirm_localization{original_data::str_00601DD8, original_data::str_00601DE0, 0x1F6, original_data::str_00601E0C};
constexpr ModalLocalization have_cd_localization{original_data::str_0060207C, original_data::str_00602084, 0x2B5, original_data::str_006020B0};

void show_menu_popup(Mm* menu, Layer* popup) {
    auto* screen = menu->desktop;
    using Show = void (*)(Desktop*, void*, Layer*);
    virtual_slot<Show>(screen, 0x48)(screen, nullptr, popup);
}

void add_modal_button(Layer* popup, const LayerRect& origin, const ModalButtonStyle& style) {
    auto* button = static_cast<TIButton*>(AllocateObject(ti_button_size));
    if (button) {
        const auto& region = style.region;
        const auto rect = MakeNativeRect({origin.x + region.x, origin.y + region.y, region.width, region.height});
        ModalBitmap active_focus(style.active_focus_art, region);
        ModalBitmap active(style.active_art, region);
        ModalBitmap focus(style.focus_art, region);
        ModalBitmap normal(style.normal_art, region);
        auto& fonts = ActiveMenu()->fonts;
        button = ConstructTIButton(button, nullptr, style.name, nullptr, &rect,
                                   &normal.bitmap, &focus.bitmap, &active.bitmap, &active_focus.bitmap,
                                   style.title, fonts[6], fonts[7], fonts[8]);
    }
    AddPopupButton(popup, nullptr, reinterpret_cast<Layer*>(button), style.slot);
}

Layer* add_modal_label(Layer* popup, const char* name, const char* caption, const LayerRect& bounds) {
    auto* label = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (label) {
        const auto rect = MakeNativeRect(bounds);
        auto* font = ActiveMenu()->fonts[4];
        label = ConstructStaticLabel(label, nullptr, name, nullptr, &rect, caption, font, 1);
    }
    auto* layer = reinterpret_cast<Layer*>(label);
    add_layer(popup, layer);
    return layer;
}

Layer* make_modal(const ModalStyle& style, const char* title, const char* description_name,
                  const char* description) {
    auto* popup = static_cast<Layer*>(AllocateObject(popup_size));
    if (popup) {
        const auto size = MakeNativePoint(390, 202);
        ModalBitmap background(style.background, {0, 0, 390, 202});
        popup = ConstructPopup(popup, nullptr, style.name, nullptr, &size, &background.bitmap);
    }
    add_layer(backdrop(), popup);
    const auto& origin = popup->rect.coordinates;
    add_modal_label(popup, title, title, {origin.x + 37, origin.y + 4, 316, 16});
    auto* body = add_modal_label(popup, description_name, description,
                                 {origin.x + 37, origin.y + 39, 316, style.description_height});
    body->flags &= ~0x20000U;
    add_modal_button(popup, origin, style.first);
    if (style.second) add_modal_button(popup, origin, *style.second);
    return popup;
}

int run_modal(Mm* menu, Layer* popup, int modal) {
    show_menu_popup(menu, popup);
    auto* screen = menu->desktop;
    using Run = int (*)(Desktop*, void*, Layer*, int);
    const int result = virtual_slot<Run>(screen, 0x3C)(screen, nullptr, popup, modal);
    CloseMenuPopup(menu, nullptr, popup, 1);
    return result;
}

class ScopedMenuPoll {
public:
    explicit ScopedMenuPoll(MenuPoll poll) : previous_(desktop()->poll) {
        SetMenuPoll(poll);
    }
    ~ScopedMenuPoll() { SetMenuPoll(previous_); }

private:
    MenuPoll previous_;
};

Layer* make_localized_modal(const ModalStyle& style, const ModalLocalization& localization,
                            const char* title, const char* fallback, std::va_list arguments) {
    char key[0x100];
    char translation[0x100];
    char description[0x100];
    const std::size_t length = std::strlen(title);
    std::memcpy(key, title, length);
    std::memcpy(key + length, localization.suffix, 5);
    const char* format = translation;
    if (!MLString_KeyLookup(key, translation, 0xFF, 1)) {
        log_file() = localization.source;
        log_line() = localization.line;
        tlog(2, localization.warning, key, fallback);
        format = fallback;
    }
    (std::vsprintf)(description, format, arguments);
    return make_modal(style, title, key, description);
}

void refresh_desktop(const void* rectangle) {
    auto* ui_desktop = desktop();
    using Refresh = void (*)(Desktop*, void*, const void*);
    virtual_slot<Refresh>(ui_desktop, 0x78)(ui_desktop, nullptr, rectangle);
}

void create_empty_string(String*& slot) {
    auto* storage = static_cast<String*>(AllocateObject(sizeof(String)));
    slot = ConstructString(storage, nullptr, nullptr);
}

// 0056CF60–0056D0BB and the remaining ordered calls at 00520071–00520096.
void init_shared_pages(Layer* root) {
    MainPageInit(root);
    create_empty_string(internet_contact_name);
    create_empty_string(internet_contact_address);
    CompleteInternetPageInit(root);
    create_empty_string(internet_message_text);
    CompleteActivNetPageInit(root);
    InitActivNetServerPage(root);
    InitLanPage(root);
}

// MM_CHAT::init (0054E420) and the admitted prefix of MM_chat_init.
void init_chat_page(Layer* root) {
    create_empty_string(lobby_credit_text);
    create_empty_string(lobby_chat_input);
    create_empty_string(lobby_session_name);
    chat_background() = instant_action() ? original_data::str_0060261C : original_data::str_00602628;
    auto* page = ConstructBitmapLayer(AllocateObject(sizeof(BitmapLayer)), original_data::str_00602634, chat_background(),
                                     {0, 0, 640, 480}, {0, 0, 0, 0});
    chat_page() = page;
    add_layer(root, page);
    page->flags &= ~0x2000U;
    PopulateChatPageControls(page);
    InitializeChatTerrains();
}

// 00590FF0; these slot/list functions take no transport path in local play.
void start_local_session() {
    ::dk::net_host_id = 0;
    session_start_pending() = 0;
    session_is_host() = 1;
    reinterpret_cast<std::uint32_t&>(::dk::g_slot_update_lockout) = 0;
    std::memcpy(&net_current_session, original_data::net_initial_rules.data(), sizeof(net_current_session));

    for (auto& slot : net_slots) slot = net_empty_slot;
    const auto human = [](NET_SLOT_INFO& slot) {
        slot = net_empty_slot;
        slot.flags = static_cast<std::uint8_t>((slot.flags & 0xF9U) | 1U);
    };
    human(net_local_slot);
    net_local_slot_number = 0;
    auto& host = net_slots[0];
    human(host);
    host.id = 0;
    host.team_bits = static_cast<std::uint8_t>((host.team_bits & 0xE0U) | 1U);
    human(net_local_slot);
    net_local_slot.id = 0;
    net_local_slot.team_bits = static_cast<std::uint8_t>((net_local_slot.team_bits & 0xE0U) | 1U);

    local_player_id() = 0;
    auto* player = static_cast<NET_PLAYER*>(Debug_ReleaseMalloc(sizeof(NET_PLAYER)));
    player->id = local_player_id();
    std::strncpy(player->name, net_console_name, sizeof(player->name));
    auto* node = static_cast<AL_LIST_NODE*>(Debug_ReleaseMalloc(sizeof(AL_LIST_NODE)));
    auto& players = net_players;
    node->next = nullptr;
    node->previous = players.tail;
    node->data = player;
    if (players.tail) players.tail->next = node;
    else players.head = node;
    players.tail = node;
    ++players.count;
}

void reset_chat_requests() {
    for (auto& pending : transfer_state.player_responses) pending = 0;
    for (auto& status : transfer_state.slots) status = {-1, 1};
    transfer_state.receive_complete = transfer_state.transfer_completed = transfer_state.transfer_required = 0;
    transfer_state.transfer_abort = transfer_state.abort_response = transfer_state.receive_response = 0;
    transfer_state.phase = transfer_state.progress = transfer_state.total_progress = 0;
}

// 00533D33 onward: Instant Action rules, after the default map/UI is loaded.
void publish_chat_rules() {
    const auto set = [](unsigned shift, std::uint32_t mask, std::uint32_t value) {
        rule_flags() = (rule_flags() & ~mask) | ((value << shift) & mask);
    };
    set(0, 0x0001U, chat_lobby.giving);
    set(2, 0x0004U, chat_lobby.togran);
    set(3, 0x0008U, chat_lobby.handicaps);
    set(4, 0x0010U, chat_lobby.individual_play == 0);
    const auto fog_style = chat_lobby.fog;
    set(5, 0x0020U, fog_style == 0 || fog_style == 2);
    set(6, 0x0040U, fog_style == 0 || fog_style == 1);
    set(7, 0x0080U, chat_lobby.three_rigs);
    set(8, 0x0100U, g_manual_starts == 0);
    set(9, 0x0600U, chat_lobby.resource_visibility);
    auto* minimap = static_cast<const ChatMinimap*>(chat_lobby.preview);
    set(11, 0x0800U, minimap->show_bitmap);
    const auto campaign = g_lobby_map_type;
    set(12, 0x1000U, campaign);
    rule_mission() = static_cast<std::uint8_t>((rule_mission() & 0xFDU) | (campaign ? 2U : 0U));
    set(13, 0x2000U, g_lobby_random_map);
    std::strncpy(rule_scenario(), ::dk::scenario_paths.name, sizeof(rule_scenario()));
    rule_credits() = 0;
}

// 00532CF0–005341B9, non-resume Instant Action branch.
void deferred_chat_message(std::uint32_t from, const char* name, const char* message) {
    ::dk::mm_instant::ChatMessage(from, name, message);
}

template<void (*Event)()>
void deferred_chat_event() {
    Event();
}

void start_chat_page() {
    desktop()->poll = &ChatPoll;
    start_local_session();
    // Preserve registration without resolving excluded network callbacks
    // during local setup. Only incoming network events dispatch these.
    net_chat_message_handler = deferred_chat_message;
    net_kick_handler = deferred_chat_event<&::dk::mm_instant::ChatKicked>;
    net_host_change_handler = deferred_chat_event<&::dk::mm_instant::ChatHostChanged>;
    net_transfer_complete_handler = deferred_chat_event<&::dk::mm_instant::ChatDisconnected>;
    chat_ended() = 0;
    chat_initial_refresh() = 1;
    reset_chat_requests();

    for (auto* slot : chat_slots()) {
        slot->requested_type = 0;
        for (auto* control : {slot->right, slot->ready_icon, slot->missing_map_icon})
            control->flags &= ~0x2000U;
        refresh_desktop(slot->right ? &slot->right->rect : nullptr);

        auto* list = slot->type_menu;
        while (auto* item = reinterpret_cast<DropDown*>(list)->selected)
            DropDownRemoveItem(list, nullptr, item);
    }

    ChatStartupStrings strings{};
    PopulateChatStartupControls(strings);
    publish_chat_rules();
    int index = 1; // Local human occupies slot zero.
    for (; index < 8 && index < selected_map_slots(); ++index) chat_slots()[index]->requested_type = 3;
    for (; index < 8; ++index) chat_slots()[index]->requested_type = 0;
    ApplyInitialChatSlotTypes();
    refresh_desktop(nullptr);
    DestroyString(&strings.description);
    DestroyString(&strings.text);
}

// 0051FB01–00520065: allocate every TIFont before initializing any of them.
void init_fonts(Mm* menu) {
    auto& menu_fonts = menu->fonts;
    for (auto& font : menu_fonts) {
        font = static_cast<Font*>(AllocateObject(sizeof(Font)));
        font->remap = ::dk::palette_remaps;
        font->remap_offset = 0;
    }

    constexpr const char* font_files[]{
        original_data::str_00601B74, original_data::str_00601B80, original_data::str_00601B8C, original_data::str_00601B9C, original_data::str_00601BAC, original_data::str_00601BB8,
        original_data::str_00601BC4, original_data::str_00601BD4, original_data::str_00601BE4, original_data::str_00601BF4, original_data::str_00601C00, original_data::str_00601C0C,
    };
    if (use_latin_fonts()) {
        for (int i = 0; i < 12; ++i) {
            menu_fonts[i]->index = i;
            char filename[0x104];
            Utils_MakeFN(filename, ::dk::tactics_save_state.interface_directory, desktop_asset_directory(), font_files[i],
                         original_data::str_00612BC0, original_data::str_00612BBC);
            Font_Open(filename, i);
        }
    } else {
        for (int i = 0; i < 12; ++i) {
            const auto* fallback = original_data::menu_font_defaults[i].data();
            const auto* value = MLString_KeyLookupPtrDef(fallback + 4, 1, fallback);
            menu_fonts[i]->index = i;
            Font_SetColour(i, static_cast<std::uint8_t>(*value));
        }
    }
}

Layer* create_menu_desktop(Mm* menu) {
    menu_palette_parameters() = original_data::lobby_frame_colors.data();

    auto* screen = ConstructDesktop(AllocateObject(desktop_size), original_data::str_00601A38,
                                    original_data::str_00601A30, original_data::str_00601A24);
    menu->desktop = screen;
    screen->flags |= 0x10U;
    desktop_shared_flags() &= ~0x10000U;

    auto* layer = ConstructBackdrop(AllocateObject(sizeof(Layer)), original_data::str_00601A48);
    layer->parent = nullptr;
    layer->next = screen->first;
    screen->first = layer;
    ++screen->object_count;
    backdrop_alias() = layer;
    backdrop() = layer;
    return layer;
}

// 0051F920–005200FC.
void init_desktop(Mm* menu) {
    standalone_startup_stage("MultiMenu: address book");
    Textfile_ReadAddressBook();
    auto* layer = create_menu_desktop(menu);
    init_fonts(menu);
    standalone_startup_stage("MultiMenu: shared pages");
    init_shared_pages(layer);
    standalone_startup_stage("MultiMenu: chat page");
    init_chat_page(layer);
    if (instant_action()) {
        standalone_startup_stage("MultiMenu: chat startup");
        ShowMenuChatFrom(main_page());
    }
    Tactics_SetScenarioDir(2);
    Cursor_SetCursor(0x35);
}

// 0051F700–0051F917. The Mm/global pointers are cleared only at the
// locations explicitly reset by the original shutdown.
void shutdown(Mm* menu) {
    if (use_latin_fonts()) Font_Shutdown();
    auto*& screen = menu->desktop;
    if (screen) {
        DesktopDelete(screen);
        screen = nullptr;
    }
    auto** menu_fonts = menu->fonts;
    for (unsigned i = 0; i < 12; ++i) DeleteObject(menu_fonts[i]);
    auto*& buffer = menu_buffer();
    if (buffer) {
        DeleteObject(buffer);
        buffer = nullptr;
    }
    auto& objects = menu->map_markers;
    for (auto& object : objects) {
        if (!object) continue;
        DeleteObject(object);
        object = nullptr;
    }

    for (auto* string : {lobby_credit_text, lobby_chat_input, lobby_session_name,
                         internet_message_text, internet_contact_name, internet_contact_address}) {
        if (!string) continue;
        DestroyString(string);
        DeleteObject(string);
    }
    for (auto& slot : chat_slots()) {
        DeleteObject(slot);
        slot = nullptr;
    }
    Tactics_FreeAddressBook(&address_book());
}

} // namespace

void InitializeMenuDesktopPointer() {
    desktop() = nullptr;
}

Mm* ConstructMenu(Mm* menu) {
    menu->desktop = nullptr;
    return menu;
}

void InitializeMenuSystem(Mm* menu) {
    if (use_latin_fonts()) Font_Init(0x6400);
    for (auto& object : menu->map_markers) object = nullptr;
}

void ShutdownMenu(Mm* menu) {
    shutdown(menu);
}

void InitializeMenuDesktop(Mm* menu) {
    init_desktop(menu);
}

void RunMenu(Mm* menu) {
    InitializeMenuSystem(menu);
    InitializeMenuDesktop(menu);
    standalone_startup_stage("MultiMenu: load and run desktop");
    DesktopLoad(menu->desktop);
    if (!instant_action()) SetMenuPoll(MainPagePoll);
    DesktopRun(menu->desktop);
    if (Tactics_WindowCloseRequested() && menu->desktop->poll == ChatLifecyclePoll) {
        ChatStop();
    }
    DesktopSave(menu->desktop);
    DesktopShutdown(menu->desktop);
    ShutdownMenu(menu);
}

Layer* ConstructMenuTextPopup(Layer* storage, void*, const char* name, LayerEvent event,
                                         const NativePoint* size, InterfaceFont* font, const char* heading) {
    return ConstructTextPopup(storage, nullptr, name, event, size, font, heading);
}

Layer* OpenMenuPopup(Mm* menu, void*, const char* name, const char* heading, const char* caption, int show) {
    auto* font = menu->fonts[4];
    const int caption_width = Font_Width(caption, font->index);
    const int popup_width = caption_width + 48 < 180 ? 180 : caption_width + 48;
    const NativePoint size = MakeNativePoint(popup_width, 100);
    auto* popup = static_cast<Layer*>(AllocateObject(popup_size));
    if (popup) popup = ConstructMenuTextPopup(popup, nullptr, name, nullptr, &size, font, heading);
    add_layer(menu->backdrop, popup);
    auto* label = static_cast<StaticLabel*>(AllocateObject(static_label_size));
    if (label) {
        const auto& bounds = popup->rect.coordinates;
        const int height = use_latin_fonts()
            ? ::dk::font_slot_height(font->index)
            : ::dk::japanese_font_height_word();
        const auto rect = MakeNativeRect({bounds.x + bounds.width / 2 - caption_width / 2 + 2,
                                          bounds.y + 48, bounds.width - 16, height});
        label = ConstructStaticLabel(label, nullptr, name, nullptr, &rect, caption, font, 0);
    }
    add_layer(popup, reinterpret_cast<Layer*>(label));
    if (show) show_menu_popup(menu, popup);
    return popup;
}

void CloseMenuPopup(Mm* menu, void*, Layer* popup, int destroy) {
    auto* screen = menu->desktop;
    using Close = void (*)(Desktop*, void*, Layer*, int);
    virtual_slot<Close>(screen, 0x44)(screen, nullptr, popup, destroy);
}

void MenuPopupError(Mm* menu, const char* title, const char* fallback, ...) {
    std::va_list arguments;
    va_start(arguments, fallback);
    auto* popup = make_localized_modal(error_dialog, error_localization, title, fallback, arguments);
    va_end(arguments);
    run_modal(menu, popup, 1);
}

void MenuPopupErrorWithPoll(Mm* menu, MenuPoll poll, const char* title, const char* fallback, ...) {
    std::va_list arguments;
    va_start(arguments, fallback);
    auto* popup = make_localized_modal(polling_error_dialog, polling_error_localization,
                                       title, fallback, arguments);
    va_end(arguments);
    const ScopedMenuPoll polling(poll);
    run_modal(menu, popup, 0);
}

int MenuPopupConfirm(Mm* menu, const char* title, const char* fallback, ...) {
    std::va_list arguments;
    va_start(arguments, fallback);
    auto* popup = make_localized_modal(confirm_dialog, confirm_localization, title, fallback, arguments);
    va_end(arguments);
    return run_modal(menu, popup, 1);
}

int MenuPopupYesNo(Mm* menu, MenuPoll poll, const char* title, const char* caption, ...) {
    // The pinned cdecl entry accepts a variadic tail but passes the supplied
    // caption verbatim to the label.
    auto* popup = make_modal(yes_no_dialog, title, title, caption);
    const ScopedMenuPoll polling(poll);
    return run_modal(menu, popup, 0);
}

int MenuPopupHaveCd(Mm* menu, const char* title, const char* fallback, ...) {
    std::va_list arguments;
    va_start(arguments, fallback);
    auto* popup = make_localized_modal(have_cd_dialog, have_cd_localization, title, fallback, arguments);
    va_end(arguments);
    return run_modal(menu, popup, 1);
}

int EnforceMenuCd(Mm*) {
    if (Tactics_CDOk()) return 1;
    MenuPopupError(ActiveMenu(), original_data::str_00602184, original_data::str_00602180);
    return 0;
}

void SetMenuPoll(MenuPoll poll) {
    desktop()->poll = poll;
}

Mm* ActiveMenu() {
    return &active_menu;
}

void ExitMenuFrom(Layer* page) {
    DesktopSetInvisible(desktop(), page);
    menu_result() = 0;
    desktop()->result = 0;
    desktop()->flags &= ~1U;
}

void ShowMenuChatFrom(Layer* page) {
    if (instant_action() && !resume_network_session()) start_chat_page();
    else ::dk::mm_instant::ChatStart();
    previous_page() = page;
    DesktopSetInvisible(desktop(), page);
    DesktopSetVisible(desktop(), chat_page());
}

void BrowseMenuSave(void* header, const char* path) {
    auto* file = FOPEN(path, original_data::str_0060221C);
    if (!file) {
        ::dk::g_error_file = original_data::str_00602220;
        ::dk::g_error_line = 0x311;
        ::dk::_error(0, original_data::str_0060224C, path);
    }
    (std::fread)(header, 0x240, 1, file);
    (std::fclose)(file);
}

void LoadMenuSave(const char* path) {
    auto& header = selected_scenario;
    auto* file = FOPEN(path, original_data::str_00602260);
    if (!file) {
        header.available = 0;
        return;
    }
    const auto read = &std::fread;
    const auto close = &std::fclose;
    read(&header, sizeof(header), 1, file);
    int width, height;
    read(&width, 4, 1, file);
    read(&height, 4, 1, file);
    if (menu_buffer()) DeleteObject(menu_buffer());
    const auto count = static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height);
    auto* pixels = static_cast<std::uint8_t*>(AllocateObject(count));
    menu_buffer() = pixels;
    auto* picture = &active_menu.map_bitmap;
    Graph_BmpCreate(picture, width, height, pixels);
    read(picture->pixels, count, 1, file);
    for (auto& object : transient_objects()) {
        if (object) DeleteObject(object);
        object = nullptr;
    }
    if (header.has_markers) {
        for (unsigned i = 0; i < 5; ++i) {
            const auto rows = header.marker_counts[i];
            if (!rows) continue;
            auto* data = static_cast<MapResourceMarker*>(AllocateObject(sizeof(MapResourceMarker) * rows));
            transient_objects()[i] = data;
            for (unsigned j = 0; j < rows; ++j) {
                read(&data[j].x, sizeof(data[j].x), 1, file);
                read(&data[j].y, sizeof(data[j].y), 1, file);
            }
        }
    }
    close(file);
}

void SaveMenuPreview(const char* path, const void* bitmap) {
    auto* source = static_cast<const TILE_BITMAP*>(bitmap);
    char pcx_path[0x104];
    std::memcpy(pcx_path, path, std::strlen(path) + 1);
    if (auto* extension = std::strrchr(pcx_path, '.')) {
        std::memcpy(extension + 1, "PCX", 4);
        std::uint8_t palette[0x300];
        Graph_PaletteGet(palette, 0, 255);
        Graph_SavePCX(pcx_path, source, palette);
    }

    const double scale = std::min(128.0 / source->width, 128.0 / source->height);
    const int width = static_cast<int>(source->width * scale);
    const int height = static_cast<int>(source->height * scale);
    TILE_BITMAP thumbnail;
    Graph_BmpCreate(&thumbnail, width, height, nullptr);
    Graph_BmpScaledCopy(&thumbnail, nullptr, nullptr, 0, 0, width, height, source,
                        0, 0, source->width, source->height);
    Graph_BmpRemap(&thumbnail, nullptr, nullptr, 0, 0, width, height,
                   (::dk::palette_remaps + 0x900));

    auto& header = selected_scenario;
    header.starting_credits = 999999999;
    std::uint16_t human_teams = 0;
    for (int team = 0; team < 8; ++team) {
        auto& row = header.places[team];
        const auto& data = teams()[team];
        ITERATOR iterator;
        int units = 0;
        int buildings = 0;
        Iterate_BuildInit(&iterator, team, 0);
        while (const auto* building = Iterate_BuildNext(&iterator)) {
            if (building->team < 0 || building->team >= 9) {
                Debug_Assert(0x3BB, original_data::str_0060228C, original_data::str_00602264);
            }
            ++buildings;
        }
        Iterate_UnitInit(&iterator, team, 0, 6);
        while (const auto* unit = Iterate_UnitNext(&iterator)) {
            if (unit->team >= 9) {
                Debug_Assert(0x3C2, original_data::str_006022E0, original_data::str_006022B8);
            }
            ++units;
        }
        const bool ai = map_editor.selected_mode == 3 &&
                        AI_FSMGetName(team, 0) != nullptr;
        row.occupied = ai;
        const int credits = data.credits;
        if (!ai && (units || buildings)) {
            ++human_teams;
            header.starting_credits = std::min(credits, header.starting_credits);
        }
        constexpr double tile_conversion = 1.0 / 24.0;
        row.x = units;
        row.y = buildings;
        row.marker_x = static_cast<int>((data.start.x * scale + 12.0) * tile_conversion);
        row.marker_y = static_cast<int>((data.start.y * scale + 12.0) * tile_conversion);
        row.credits = credits;
        row.group = static_cast<std::uint16_t>(data.group);
        row.side = static_cast<std::int8_t>(data.side);
        std::copy(std::begin(data.relations), std::end(data.relations), std::begin(row.relations));
    }

    header.available = 1;
    header.has_markers = 2;
    header.width = ::dk::g_map_width;
    header.height = ::dk::g_map_height;
    header.players = static_cast<std::int16_t>(human_teams);
    const int speed = ::dk::g_game_tech_level;
    const auto rounded_speed = static_cast<std::int16_t>(speed - speed % 10);
    const auto default_speed = std::clamp<std::int16_t>(rounded_speed, 40, 90);
    header.tech_level = default_speed;
    log_file() = original_data::str_0060230C;
    log_line() = 0x3EB;
    tlog(0x1000, original_data::str_00602338, default_speed);

    char map_name[0x104];
    const auto* map_path = ::dk::scenario_paths.terrain_name;
    std::memcpy(map_name, map_path, std::strlen(map_path) + 1);
    (::_strupr)(map_name);
    const auto crc = CRC32_buff(map_name, static_cast<std::uint32_t>(std::strlen(map_name) + 1));
    header.tileset_crc = crc;
    log_file() = original_data::str_00602348;
    log_line() = 0x3F0;
    tlog(0x1000, original_data::str_00602374, map_name, crc);

    const auto draws_marker = [](const BUILDING* building, unsigned category) {
        return building->type->resources[category].generation != 0;
    };
    for (unsigned category = 0; category < 5; ++category) {
        auto& count = header.marker_counts[category];
        count = 0;
        ITERATOR iterator;
        Iterate_BuildInit(&iterator, 0, 7);
        while (const auto* building = Iterate_BuildNext(&iterator)) {
            if (draws_marker(building, category)) ++count;
        }
        log_file() = original_data::str_0060238C;
        log_line() = 0x409;
        tlog(0x1000, original_data::str_006023B8, count, category);
    }

    auto* file = FOPEN(path, original_data::str_006023D0);
    if (!file) {
        ::dk::g_error_file = original_data::str_006023D4;
        ::dk::g_error_line = 0x411;
        ::dk::_error(0, original_data::str_00602400, path);
    }
    const auto write = &std::fwrite;
    write(&header, sizeof(header), 1, file);
    write(&width, 4, 1, file);
    write(&height, 4, 1, file);
    write(thumbnail.pixels, static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 1, file);
    for (unsigned category = 0; category < 5; ++category) {
        ITERATOR iterator;
        Iterate_BuildInit(&iterator, 0, 7);
        while (const auto* building = Iterate_BuildNext(&iterator)) {
            if (!draws_marker(building, category)) continue;
            const int x = static_cast<int>(building->tile_x * scale);
            const int y = static_cast<int>(building->tile_y * scale);
            write(&x, 4, 1, file);
            write(&y, 4, 1, file);
        }
    }
    (std::fclose)(file);
    Graph_BmpDispose(&thumbnail);
}

void ApplyInitialChatSlotTypes() {
    Layer object_storage{};
    auto* object = ConstructEmptyIObj(&object_storage, nullptr);
    DesktopMouseState mouse{};
    const auto& construction = LiveDesktopConstructionServices();
    mouse.table = construction.list_table;
    mouse.press_point_table = construction.list_base_table;
    mm_instant_rules::UpdateChatSlotType(reinterpret_cast<mm_instant_ui::Object*>(object), 0x16,
                                       reinterpret_cast<mm_instant_ui::Mouse*>(&mouse));
    DestroyIObj(object, nullptr);
}

const char* SlotName(int slot) {
    const auto id = net_slots[slot].id;
    for (auto* node = net_players.head; node && node->data; node = node->next) {
        const auto* player = static_cast<const NET_PLAYER*>(node->data);
        if (player->id == id) return player->name;
    }
    return original_data::str_00610ABC;
}

void* AllocateObject(std::size_t size) {
    ++object_allocations();
    auto* object = std::malloc(size);
    if (!object) Error_ReportAt(original_data::str_005FD624, 0x300, 3, original_data::str_005FD650);
    return object;
}

void DeleteObject(void* object) {
    --object_allocations();
    std::free(object);
}

} // namespace mm_instant

void Mm_InstantAction_Main() {
    using namespace mm_instant;
    log_file() = original_data::str_00602190;
    log_line() = 0x305;
    tlog(0x1000, original_data::str_006021BC);
    menu_root() = ::dk::tactics_save_state.interface_directory;
    RunMenu(ActiveMenu());

    log_file() = original_data::str_006021D4;
    log_line() = 0x308;
    tlog(0x1000, original_data::str_00602200);
}

#ifdef DARKREIGN_PORTMASTER
void Mm_HandheldOptions_Main() {
    using namespace mm_instant;
    menu_root() = tactics_save_state.interface_directory;
    auto* menu = ActiveMenu();
    InitializeMenuSystem(menu);
    auto* root = create_menu_desktop(menu);
    init_fonts(menu);
    HandheldOptionsPageInit(root);
    Cursor_SetCursor(0x35);
    auto* screen = menu->desktop;
    DesktopLoad(screen);
    DesktopSetTacticsKeyHandler(screen, nullptr, [](DesktopKey* key) {
        if (key->scan == 1) desktop()->flags &= ~1U;
    });
    standalone_startup_stage("Handheld Options");
    DesktopRun(screen);
    DesktopShutdown(screen);
    DesktopDelete(screen);
    menu->desktop = nullptr;
    backdrop_alias() = backdrop() = nullptr;
    if (use_latin_fonts()) Font_Shutdown();
    for (auto& font : menu->fonts) {
        DeleteObject(font);
        font = nullptr;
    }
}
#endif

} // namespace dk
