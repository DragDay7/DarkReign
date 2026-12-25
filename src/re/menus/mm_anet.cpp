#include "menus/mm_anet.h"
#include "core/dk_data.h"
#include "menus/mm_asvr.h"
#include "menus/mm_mouse.h"

#include "core/dk_globals.h"
#include "render/backbuf.h"
#include "render/font.h"
#include "render/graph.h"
#include "menus/mm_instant_edit.h"
#include "menus/mm_instant_entry.h"
#include "menus/mm_instant_poll.h"
#include "menus/mm_instant_scrolltext.h"
#include "menus/mm_instant_shared_pages.h"
#include "net/net.h"
#include "net/net_session.h"
#include "net/net_update.h"
#include "core/tactics.h"
#include "core/tlog.h"
#include "render/video.h"

#include <array>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace dk::mm_instant::anet_page {
namespace {

Layer *locked_game_icon{}, *unlocked_game_icon{};
using namespace transport;
using mm_instant_ui::Object;
using UiMouse = mm_instant_ui::Mouse;

auto& kPage = ::dk::mm_instant::transport_pages.online_page;
auto& kRooms = ::dk::mm_instant::transport_pages.online_rooms;
auto& kGames = ::dk::mm_instant::transport_pages.online_games;
auto& kPlayers = ::dk::mm_instant::transport_pages.online_players;
auto& kMessages = ::dk::mm_instant::transport_pages.online_messages;
auto& kServerPage = ::dk::mm_instant::transport_pages.server_page;
constexpr int kActivate = 0x12;
constexpr int kSubmit = 0x13;
constexpr int kEdit = 0x14;
constexpr int kAcceptPopup = 0x17;

constexpr char default_internet_server[] = "bz911.net";
bool lobby_entered{};
std::optional<std::array<char, sizeof(network_identity.server_name)>> discovery_previous_server;

bool equal_ascii_case_insensitive(std::string_view text, std::string_view lower_case) noexcept {
    return std::ranges::equal(text, lower_case, [](char a, char b) {
        return (a >= 'A' && a <= 'Z' ? a + ('a' - 'A') : a) == b;
    });
}

bool is_ipv4_literal(std::string_view host) noexcept {
    for (int i = 0; i < 4; ++i) {
        const auto dot = host.find('.');
        if ((dot == std::string_view::npos) != (i == 3)) return false;
        const auto octet = host.substr(0, dot);
        if (octet.empty() || octet.size() > 3) return false;
        unsigned value{};
        const auto* end = octet.data() + octet.size();
        const auto result = std::from_chars(octet.data(), end, value);
        if (result.ec != std::errc{} || result.ptr != end || value > 255) return false;
        if (i != 3) host.remove_prefix(dot + 1);
    }
    return true;
}

String create_name_storage{};
inline auto& create_name() noexcept { return create_name_storage; }
String create_password_storage{};
inline auto& create_password() noexcept { return create_password_storage; }
String join_password_storage{};
inline auto& join_password() noexcept { return join_password_storage; }
inline auto& message_edit() noexcept { return ::dk::mm_instant::internet_message_text; }
auto& private_message() noexcept { return internet_private_message; }
std::uint8_t server_lost_storage{};
inline auto& server_lost() noexcept { return server_lost_storage; }
std::uint8_t room_lost_storage{};
inline auto& room_lost() noexcept { return room_lost_storage; }

struct TextArgument {
    String value{};
    explicit TextArgument(const char* source) { ConstructString(&value, nullptr, source); }
    ~TextArgument() { DestroyString(&value); }
};

struct BitmapArgument {
    Bitmap value{};
    BitmapArgument(const char* asset, LayerRect bounds) {
        const TextArgument filename(asset);
        const auto rect = MakeNativeRect(bounds);
        ConstructBitmap(&value, nullptr, &filename.value, &rect, 0);
    }
    ~BitmapArgument() { DestroyBitmap(&value, nullptr); }
};


const char* string_data(const String& string) {
    return string.data ? string.data : "";
}

InterfaceFont* font(unsigned index) {
    return ::dk::mm_instant::active_menu.fonts[index];
}

void attach(Layer* parent, void* child) {
    mm_instant_ui::object_add(reinterpret_cast<Object*>(parent), nullptr, static_cast<Object*>(child));
}

void clear(Layer* box) { ScrollBoxClear(box, nullptr); }
void refresh_box(Layer* box) { ScrollBoxRefresh(box, nullptr); }

void set_key_handler(DesktopKeyHandler callback) {
    auto* active = desktop();
    method<decltype(&DesktopSetTacticsKeyHandler)>(active, 0x90)(active, nullptr, callback);
}

void set_mouse_wait(bool wait) {
    if (wait && !Video_HasSDLWindow()) return;
    (wait ? &::dk::mm_instant::MenuMouseStart : &::dk::mm_instant::MenuMouseEnd)();
}

void net_only_poll(Mouse*) { NET_poll(); }
void notify_server_lost() { server_lost() = 1; }
void notify_room_lost() { room_lost() = 1; }

void error_popup(const char* key, const char* fallback);
int confirm_update();

void show_server_page() {
    if (::dk::mm_instant::MM_anetsvr_start() && kPage) go_to(kPage, kServerPage);
}

void enter_chat() {
    set_key_handler(nullptr);
    go_to_chat(kPage);
}

Layer* popup(int height, const char* name, const char* asset) {
    const auto size = MakeNativePoint(390, height);
    const BitmapArgument bitmap(asset, {0, 0, 390, height});
    auto* control = ConstructPopup(static_cast<Layer*>(AllocateObject(popup_size)), nullptr,
                                   name, nullptr, &size, &bitmap.value);
    attach(active_menu.backdrop, control);
    return control;
}

void label(Layer* parent, LayerRect bounds, const char* name, const char* title,
           unsigned font_index, int alignment) {
    const auto rect = MakeNativeRect(bounds);
    auto* control = ConstructStaticLabel(static_cast<StaticLabel*>(AllocateObject(static_label_size)),
        nullptr, name, nullptr, &rect, title, font(font_index), alignment);
    attach(parent, control);
}

void open(Layer* control) {
    auto* active = desktop();
    method<decltype(&DesktopOpenLayer)>(active, 0x48)(active, nullptr, control);
}

void close(Layer* control, int modal) {
    using Close = void (*)(Desktop*, void*, Layer*, int);
    auto* active = desktop();
    method<Close>(active, 0x44)(active, nullptr, control, modal);
}

int run_modal(Layer* control) {
    open(control);
    auto* active = desktop();
    const int result = method<decltype(&DesktopRunProcess)>(active, 0x3C)(active, nullptr, control, 0);
    close(control, 1);
    return result;
}

Layer* progress_popup(const char* asset, const char* name, const char* label_name,
                      const char* title) {
    auto* control = popup(140, name, asset);
    label(control, {control->rect.coordinates.x + 37, control->rect.coordinates.y + 39, 316, 70},
          label_name, title, 4, 1);
    open(control);
    set_mouse_wait(true);
    return control;
}

void finish_progress(Layer* control) {
    set_mouse_wait(false);
    close(control, 1);
}

void add_notice(const String& message, unsigned remap_offset = 0) {
    auto* storage = static_cast<ScrollText*>(AllocateObject(scroll_text_size));
    const InterfaceRemap remap{::dk::palette_remaps, remap_offset};
    auto* row = remap_offset
        ? ConstructRemappedScrollText(storage, nullptr, font(4), &remap, &message)
        : ConstructScrollText(storage, nullptr, font(4), &message);
    ScrollBoxAddItem(kMessages, nullptr, reinterpret_cast<ScrollItem*>(row));
    refresh_box(kMessages);
}

void notice(const char* key, const char* fallback, unsigned remap_offset = 0) {
    String message{};
    FormatChatPlayString(key, &message, fallback);
    add_notice(message, remap_offset);
    DestroyString(&message);
}

template<class... Args>
void format_notice(const char* format, Args... args) {
    String message{};
    FormatChatPlayString("", &message, format, args...);
    add_notice(message);
    DestroyString(&message);
}

void append_chat_message(const char* line, int is_private);

void receive_message(std::uint32_t flags, const char* sender, const char* message) {
    if (menu_cursor_worker || !sender || !message) return;
    String line{};
    const int is_private = flags != 0;
    FormatChatPlayString("", &line, is_private ? original_data::str_00609CE4 : original_data::str_00609CEC, sender, message);
    append_chat_message(string_data(line), is_private);
    DestroyString(&line);
}

void player_search_complete();

void lobby_key(DesktopKey* key) {
    if (key->scan != 0x1C) return;
    auto* edit = ::dk::mm_instant::transport_pages.online_message_entry;
    if (!(edit->object_flags & 0x800U)) {
        method<void (*)(Edit*, void*, Layer**, DesktopKey*)>(edit, 0x30)(
            edit, nullptr, nullptr, key);
    }
}

void register_lobby_callbacks() {
    NET_register_message(receive_message);
    NET_register_session_lost(notify_server_lost);
    NET_register_transfer_complete(notify_room_lost);
    NET_SESSION_player_search_set_callback(player_search_complete);
}

void clear_room_content() {
    clear(kGames);
    clear(kPlayers);
    clear(kMessages);
}

template<class Row>
NET_SESSION_DESC* descriptor_at(ScrollItem* row) {
    return &reinterpret_cast<Row*>(row)->descriptor;
}

std::int16_t descriptor_id(const NET_SESSION_DESC* descriptor) {
    return descriptor->id;
}

NET_PLAYER* player_at(ScrollItem* row) {
    return &reinterpret_cast<PlayerRow*>(row)->player;
}

template<class F>
void restore_selection(Layer* box, int id, F get_id) {
    int index = 0;
    auto* control = box;
    for (auto* row = reinterpret_cast<ScrollBox*>(control)->items.first; row; row = row->next, ++index) {
        if (get_id(row) == id) {
            ScrollBoxSetSelectedIndex(control, nullptr, index);
            break;
        }
    }
    ScrollBoxRefresh(control, nullptr);
}

} // namespace

InternetServerFallback SelectInternetServerFallback(std::string_view configured) noexcept {
    constexpr std::string_view whitespace = " \t\r\n\f\v";
    const auto first = configured.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return InternetServerFallback::use_default;
    const auto endpoint = configured.substr(first, configured.find_last_not_of(whitespace) - first + 1);
    const auto host = endpoint.substr(0, endpoint.find(':'));
    if (equal_ascii_case_insensitive(host, default_internet_server) ||
        equal_ascii_case_insensitive(host, "localhost") || is_ipv4_literal(host))
        return InternetServerFallback::never;
    return InternetServerFallback::retry_default;
}

static int start_internet_lobby(int initialize_only, bool allow_fallback) {
    if (!desktop() || !active_menu.backdrop || !kPage || !kRooms || !kGames || !kPlayers || !kMessages) return 0;
    lobby_entered = false;
    auto* dialog = progress_popup(original_data::str_00609648, original_data::str_00609654, original_data::str_00609680, original_data::str_00609668);
    if (!NET_init(0)) {
        finish_progress(dialog);
        return 0;
    }
    register_lobby_callbacks();
    server_lost() = room_lost() = 0;
    clear(kRooms);
    clear_room_content();
    if (initialize_only) {
        finish_progress(dialog);
        return 2;
    }
    auto& server = network_identity.server_name;
    char original[sizeof(server)];
    std::memcpy(original, server, sizeof(original));
    const auto* end = static_cast<const char*>(std::memchr(original, '\0', sizeof(original)));
    const auto fallback = allow_fallback && end
        ? SelectInternetServerFallback(std::string_view(original, end))
        : InternetServerFallback::never;
    bool used_fallback = false;
    const auto use_default = [&] {
        g_trace_file = __FILE__;
        g_trace_line = __LINE__;
        tlog(1, "ActiveNet: falling back to %s", default_internet_server);
        std::strcpy(server, default_internet_server);
        used_fallback = true;
    };

    int connected = 0;
    if (!Tactics_WindowCloseRequested()) {
        if (fallback == InternetServerFallback::use_default) use_default();
        connected = NET_SESSION_join_serverlobby();
        if (!connected && fallback == InternetServerFallback::retry_default &&
            !Tactics_WindowCloseRequested()) {
            use_default();
            connected = NET_SESSION_join_serverlobby();
        }
    }
    finish_progress(dialog);
    const bool closing = Tactics_WindowCloseRequested();
    if (!connected || closing) {
        std::memcpy(server, original, sizeof(server));
        if (closing) {
            NET_done();
            return 0;
        }
        error_popup(original_data::str_00609778, original_data::str_0060975C);
        return 2;
    }
    server_lost() = room_lost() = 0;
    if (used_fallback) {
        // Keep the connection live for the server picker without replacing the user's preference.
        std::ranges::copy(original, discovery_previous_server.emplace().begin());
        return 2;
    }
    set_poll(MM_anet_poll);
    set_key_handler(lobby_key);
    NET_SESSION_reset();
    lobby_entered = true;
    return 1;
}

int MM_anet_start(int initialize_only) {
    return start_internet_lobby(initialize_only, true);
}

int MM_anet_start_selected_server() {
    return start_internet_lobby(0, false);
}

bool MM_anet_lobby_entered() noexcept {
    return lobby_entered;
}

int MM_anet_finish() {
    lobby_entered = false;
    NET_SESSION_leave();
    NET_done();
    if (discovery_previous_server) {
        std::ranges::copy(*discovery_previous_server, network_identity.server_name);
        discovery_previous_server.reset();
    }
    set_key_handler(nullptr);
    set_poll(nullptr);
    NET_SESSION_player_search_set_callback(nullptr);
    return 1;
}

void MM_anet_poll(Mouse*) {
    NET_poll();
    if (NET_SESSION_search()) NET_SESSION_reset();
    if (server_lost()) {
        server_lost() = 0;
        error_popup(original_data::str_006097A8, original_data::str_00609788);
        clear(kMessages);
        show_server_page();
        return;
    }
    if (room_lost()) {
        room_lost() = 0;
        error_popup(original_data::str_006097E0, original_data::str_006097C0);
        clear(kMessages);
        MM_anet_lobby_bail();
        return;
    }

    String title{};
    FormatChatPlayString(original_data::str_00609810, &title, original_data::str_006097F8,
                         NET_SESSION_current_get_name(), network_identity.server_name);
    auto* label_control = ::dk::mm_instant::transport_pages.online_room_label;
    if (label_control) SetStaticLabelText(label_control, nullptr, string_data(title));
    DestroyString(&title);

    auto* room = selected_row(kRooms);
    auto* game = selected_row(kGames);
    auto* player = selected_row(kPlayers);
    const int room_id = room ? descriptor_id(descriptor_at<RoomRow>(room)) : 0;
    const int game_id = game ? descriptor_id(descriptor_at<GameRow>(game)) : 0;
    const int player_id = player ? NET_SESSION_player_ID(player_at(player)) : 0;
    const auto room_pos = *ScrollBoxPosition(kRooms, nullptr);
    const auto game_pos = *ScrollBoxPosition(kGames, nullptr);
    const auto player_pos = *ScrollBoxPosition(kPlayers, nullptr);
    clear(kRooms);
    clear(kGames);
    clear(kPlayers);
    NET_SESSION_enum(MM_anet_cb_sessions);
    NET_SESSION_player_enum(MM_anet_cb_players);
    ScrollBoxSetPosition(kRooms, nullptr, &room_pos);
    ScrollBoxSetPosition(kGames, nullptr, &game_pos);
    ScrollBoxSetPosition(kPlayers, nullptr, &player_pos);
    restore_selection(kRooms, room_id, [](ScrollItem* row) { return descriptor_id(descriptor_at<RoomRow>(row)); });
    restore_selection(kGames, game_id, [](ScrollItem* row) { return descriptor_id(descriptor_at<GameRow>(row)); });
    restore_selection(kPlayers, player_id, [](ScrollItem* row) { return NET_SESSION_player_ID(player_at(row)); });
    NET_SESSION_player_pingpong();
    refresh();
}

int MM_anet_change_server(Object*, int event, UiMouse*) {
    if (event == kActivate && kPage && ::dk::mm_instant::MM_anetsvr_start()) {
        go_to(kPage, kServerPage);
    }
    return 0;
}

int MM_anet_back(Object*, int event, UiMouse*) {
    if (event == kActivate) {
        MM_anet_finish();
        go_to(kPage, lobby_main_page);
    }
    return 0;
}

int MM_anet_main(Object*, int event, UiMouse*) {
    if (event == kActivate) {
        MM_anet_finish();
        go_to_main(kPage);
    }
    return 0;
}

int MM_anet_game_connect(NET_SESSION_DESC* descriptor, const char* password) {
    auto* dialog = progress_popup(original_data::str_00609CF4, original_data::str_00609D00, original_data::str_00609D30, original_data::str_00609D18);
    NET_SESSION_leave();
    const int joined = NET_SESSION_join(descriptor, password);
    finish_progress(dialog);
    if (joined) {
        server_lost() = room_lost() = 0;
        enter_chat();
        return 1;
    }
    error_popup(original_data::str_00609D58, original_data::str_00609D44);
    MM_anet_lobby_bail();
    return 0;
}

void MM_anet_lobby_bail() {
    auto* dialog = progress_popup(original_data::str_00609D70, original_data::str_00609D7C, original_data::str_00609DA4, original_data::str_00609D90);
    NET_SESSION_leave();
    const int connected = NET_SESSION_join_serverlobby();
    finish_progress(dialog);
    if (Tactics_WindowCloseRequested()) return;
    if (connected) {
        server_lost() = room_lost() = 0;
        clear_room_content();
        return;
    }
    error_popup(original_data::str_00609DD4, original_data::str_00609DB8);
    set_key_handler(nullptr);
    show_server_page();
}

int MM_anet_checkforupdate() {
    if (const int result = NET_UPDATE_check()) return result;
    if (confirm_update() == 0x1B) {
        NET_UPDATE_get();
        MM_anet_lobby_bail();
    }
    return 0;
}

namespace {

void edit_field(Layer* parent, LayerRect bounds, const char* name, String& value, int capacity,
                LayerEvent event = nullptr) {
    const auto rect = MakeNativeRect(bounds);
    const auto inset = MakeNativePoint(4, 1);
    auto* control = ConstructEditString(static_cast<Edit*>(AllocateObject(edit_size)), nullptr,
        name, event, &rect, &inset, 0, &value, 0x4FFF, 0, capacity, 15, font(4));
    attach(parent, control);
}

void modal_button(Layer* parent, LayerRect source, int button_slot, const char* name,
                  const char* title, const char* asset) {
    const BitmapArgument active_focus(asset, source);
    const BitmapArgument active(asset + 0x10U, source);
    const BitmapArgument focus(asset + 0x20U, source);
    const BitmapArgument normal(asset + 0x30U, source);
    source.x += parent->rect.coordinates.x;
    source.y += parent->rect.coordinates.y;
    const auto rect = MakeNativeRect(source);
    auto* button = ConstructTIButton(static_cast<TIButton*>(AllocateObject(ti_button_size)), nullptr,
        name, nullptr, &rect, &normal.value, &focus.value, &active.value, &active_focus.value,
        title, font(6), font(7), font(8));
    AddPopupButton(parent, nullptr, reinterpret_cast<Layer*>(button), button_slot);
}

LayerRect on_popup(Layer* parent, LayerRect bounds) {
    bounds.x += parent->rect.coordinates.x;
    bounds.y += parent->rect.coordinates.y;
    return bounds;
}

void error_popup(const char* key, const char* fallback) {
    MenuPopupErrorWithPoll(ActiveMenu(), net_only_poll, key, fallback);
}

int confirm_update() {
    auto* control = popup(202, original_data::str_00601E2C, original_data::str_00601E1C);
    String message{};
    FormatChatPlayString(original_data::str_00609E24, &message, original_data::str_00609DEC);
    label(control, on_popup(control, {28, 19, 334, 91}), original_data::str_00601DD8, string_data(message), 4, 1);
    DestroyString(&message);
    modal_button(control, {69, 131, 117, 37}, 2, original_data::str_00601E7C, original_data::str_00601E38,
                 original_data::update_accept_art_names.data());
    modal_button(control, {194, 131, 108, 37}, 3, original_data::str_00601EC8, original_data::str_00601E84,
                 original_data::update_cancel_art_names.data());
    return run_modal(control);
}

void set_visible_flag(Layer* control, bool visible) {
    auto& flags = control->flags;
    if (visible) flags |= 0x2000;
    else flags &= ~0x2000U;
}

void lock_indicators(Layer* parent, const char* asset, const char* name) {
    const auto bounds = on_popup(parent, {280, 49, 89, 63});
    auto make = [&](const char* bitmap, const char* object_name, int source_x) {
        auto* indicator = ConstructBitmapLayer(AllocateObject(sizeof(BitmapLayer)), object_name, bitmap,
                                               {source_x, 0, 89, 63}, bounds);
        attach(parent, indicator);
        return indicator;
    };
    unlocked_game_icon = make(asset, name, 0);
    locked_game_icon = make(asset + 0x24U, name + 0x24U, 89);
    set_visible_flag(locked_game_icon, false);
}

bool create_dialog(bool game) {
    const auto* base = (game ? original_data::create_game_popup_text : original_data::create_room_popup_text).data();
    auto* control = popup(202, base + 0x10, base);
    label(control, on_popup(control, {121, 3, 152, 20}), base + 0x30, base + 0x24, 0, 1);
    label(control, on_popup(control, {31, 27, 203, 15}), base + 0x50, base + 0x44, 1, 0);
    label(control, on_popup(control, {29, 74, 203, 15}), base + 0x6C, base + 0x60, 1, 0);
    assign_text(create_name(), base + 0x7C);
    assign_text(create_password(), base + 0x94);
    edit_field(control, on_popup(control, {31, 52, 238, 16}), base + 0x80, create_name(), 25);
    edit_field(control, on_popup(control, {31, 98, 238, 16}), base + 0x98, create_password(), 12,
               MM_anet_create_update);
    lock_indicators(control, base + 0xA8, base + 0xB8);
    const auto accept_assets = base + 0xF4;
    modal_button(control, {69, 131, 117, 37}, 0,
                 accept_assets + 0x40, accept_assets - 4, accept_assets);
    modal_button(control, {194, 131, 108, 37}, 1,
                 accept_assets + 0x98, accept_assets + 0x50, accept_assets + 0x58);
    const bool accepted = run_modal(control) == kAcceptPopup;
    locked_game_icon = nullptr;
    unlocked_game_icon = nullptr;
    if (!accepted) return false;
    if (string_data(create_name())[0] == ' ' || create_name().length < 2)
        assign_text(create_name(), game ? original_data::str_00609BE4 : original_data::str_006099CC);
    return true;
}

bool password_dialog(bool game) {
    const auto* base = (game ? original_data::game_password_popup_text : original_data::room_password_popup_text).data();
    auto* control = popup(202, base + 0x10, base);
    label(control, on_popup(control, {121, 3, 152, 20}), base + 0x30, base + 0x24, 0, 1);
    label(control, on_popup(control, {48, 48, 296, 32}), base + 0x54, base + 0x44, 1, 1);
    assign_text(join_password(), base + 0x64);
    edit_field(control, on_popup(control, {48, 94, 296, 17}), base + 0x68, join_password(), 12);
    modal_button(control, {69, 131, 117, 37}, 0, base + 0xBC, base + 0x78, base + 0x7C);
    modal_button(control, {194, 131, 108, 37}, 1, base + 0x114, base + 0xCC, base + 0xD4);
    return run_modal(control) == kAcceptPopup;
}

int join_room(NET_SESSION_DESC* descriptor, const char* password, bool prompted) {
    const auto* base = (prompted ? original_data::join_room_prompted_progress_text
                                : original_data::join_room_progress_text).data();
    auto* dialog = progress_popup(base, base + 0xC, base + 0x3C, base + 0x24);
    NET_SESSION_leave();
    const int result = NET_SESSION_join(descriptor, password);
    finish_progress(dialog);
    if (result) {
        clear_room_content();
        return 1;
    }
    error_popup(base + 0x68, base + 0x50);
    MM_anet_lobby_bail();
    return 0;
}

} // namespace

int MM_anet_room_create(Object*, int event, UiMouse*) {
    if (event != kActivate || !create_dialog(false)) return 0;
    NET_SESSION_leave();
    if (NET_SESSION_create(string_data(create_name()), 0, 0, string_data(create_password()))) {
        clear_room_content();
    } else {
        error_popup(original_data::str_006099EC, original_data::str_006099D4);
        MM_anet_lobby_bail();
    }
    return 0;
}

int MM_anet_game_create(Object*, int event, UiMouse*) {
    if (event != kActivate || !enforce_cd() || !MM_anet_checkforupdate() || !create_dialog(true)) return 0;
    set_mouse_wait(true);
    NET_SESSION_leave();
    const int created = NET_SESSION_create(string_data(create_name()), 1, 0, string_data(create_password()));
    set_mouse_wait(false);
    if (created) {
        enter_chat();
    } else {
        error_popup(original_data::str_00609C04, original_data::str_00609BEC);
        MM_anet_lobby_bail();
    }
    return 0;
}

int MM_anet_room_join(Object*, int event, UiMouse*) {
    if (event != kActivate) return 0;
    if (auto* row = selected_row(kRooms)) {
        auto* descriptor = descriptor_at<RoomRow>(row);
        if (NET_SESSION_current_get_ID() != descriptor_id(descriptor)) MM_anet_join_room(descriptor);
    } else {
        notice(original_data::str_00609A30, original_data::str_00609A0C, 0x100);
    }
    return 0;
}

int MM_anet_game_join(Object*, int event, UiMouse*) {
    if (event != kActivate) return 0;
    auto* row = selected_row(kGames);
    if (!enforce_cd() || !MM_anet_checkforupdate()) return 0;
    if (row) MM_anet_join_game(descriptor_at<GameRow>(row));
    else notice(original_data::str_00609C40, original_data::str_00609C1C, 0x100);
    return 0;
}

int MM_anet_create_update(Object*, int event, UiMouse*) {
    if (event != kEdit) return 0;
    const bool locked = desktop_edit_buffer[0] != '\0';
    auto* locked_icon = locked_game_icon;
    auto* unlocked_icon = unlocked_game_icon;
    if (locked_icon && unlocked_icon) {
        set_visible_flag(locked_icon, locked);
        set_visible_flag(unlocked_icon, !locked);
        auto* icon = locked ? locked_icon : unlocked_icon;
        method<void (*)(Layer*, void*, const NativeRect*)>(icon, 0x20)(icon, nullptr, nullptr);
    }
    return 0;
}

int MM_anet_join_game(NET_SESSION_DESC* descriptor) {
    if (NET_SESSION_session_inprogress(descriptor)) {
        ShowChatPlayMessage(original_data::str_0060A024, original_data::str_0060A010);
        return 0;
    }
    auto descriptor_copy = *descriptor;
    auto* selected = &descriptor_copy;
    if (!NET_SESSION_session_islocked(selected)) return MM_anet_game_connect(selected, "");
    if (!password_dialog(true)) return 0;
    return MM_anet_game_connect(selected, string_data(join_password()));
}

int MM_anet_join_room(NET_SESSION_DESC* descriptor) {
    auto descriptor_copy = *descriptor;
    auto* selected = &descriptor_copy;
    if (!NET_SESSION_session_islocked(selected)) return join_room(selected, "", false);
    if (!password_dialog(false)) return 0;
    return join_room(selected, string_data(join_password()), true);
}

namespace {

template<class Function>
std::uintptr_t address(Function function) { return reinterpret_cast<std::uintptr_t>(function); }

struct MessageRow {
    ScrollItem base;
    String text;
    InterfaceFont* font;
    InterfaceRemap remap;
    unsigned style;
    Bitmap icon;
    int private_message;
};

template<class Row>
Row* delete_row(Row* row, unsigned flags) {
    if (flags & 1U) DeleteObject(row);
    return row;
}

struct IconSource {
    const char* filename;
    LayerRect rect;
};

void init_icon(Bitmap& bitmap, IconSource source) {
    const TextArgument asset(source.filename);
    const auto bounds = MakeNativeRect(source.rect);
    ConstructBitmap(&bitmap, nullptr, &asset.value, &bounds, 0);
}

template<class Row>
Row* construct_row(Row* row, InterfaceFont* selected_font, const std::uintptr_t* table, int width) {
    *row = {};
    row->base.vtable = table;
    row->base.rect = MakeNativeRect({0, 0, width, 16});
    row->font = selected_font;
    return row;
}

int row_width(ScrollItem* row, void*) { return row->rect.coordinates.width; }
int row_height(ScrollItem* row, void*) { return row->rect.coordinates.height; }
const char* row_tooltip(ScrollItem*, void*) { return original_data::str_005FE548; }

void paint(int left, int top, int right, int bottom, unsigned flags) {
    if (right <= left || bottom <= top) return;
    const auto* colours = ::dk::interface_frame_palette;
    const auto colour = colours[(flags & 2) ? 0 : (flags & 1) ? 3 : 4];
    Graph_BmpFilledBox(Backbuf_GetBackbuffer(), nullptr, nullptr, left, top,
                       right - left + 1, bottom - top + 1, colour);
}

void print(InterfaceFont* row_font, const InterfaceRemap& remap, int x, int y,
           const NativeRect* clip, const char* string) {
    const auto& rect = clip->coordinates;
    const GRAPH_CLIP_RECT clip_rect{rect.x, rect.y, rect.width, rect.height};
    const auto* colours = reinterpret_cast<const std::uint8_t*>(
        reinterpret_cast<std::uintptr_t>(remap.table) + remap.offset);
    Font_XPrint(x, y, string, 0, row_font->index, colours, &clip_rect, Backbuf_GetBackbuffer());
}

void print(InterfaceFont* row_font, int x, int y, const NativeRect* clip, const char* string) {
    print(row_font, {row_font->remap, row_font->remap_offset}, x, y, clip, string);
}

NativePoint draw_row_background(ScrollItem& row, const NativePoint& point, const NativeRect& clip,
                                unsigned flags) {
    auto& bounds = row.rect.coordinates;
    const auto& clipped = clip.coordinates;
    bounds.x = clipped.x + point.x;
    bounds.y = clipped.y + point.y;
    const int x = (std::max)(bounds.x, clipped.x);
    const int y = (std::max)(bounds.y, clipped.y);
    const int width = (std::min)(bounds.width, clipped.width - point.x);
    const int height = (std::min)(bounds.height, clipped.height - point.y);
    paint(x, y, bounds.x + width - 1, bounds.y + height - 1, flags);
    return MakeNativePoint(bounds.x, bounds.y);
}

void draw_anet_box(Layer* control, void*, const NativeRect* clip) {
    const auto& bounds = control->rect.coordinates;
    const int left = bounds.x - 2;
    const int top = bounds.y - 2;
    const int right = bounds.x + bounds.width + 2;
    const int bottom = bounds.y + bounds.height + 2;
    const auto* colours = ::dk::interface_frame_palette;
    auto* buffer = Backbuf_GetBackbuffer();
    Graph_BmpLine(buffer, nullptr, nullptr, left, top, right, top, colours[2]);
    Graph_BmpLine(buffer, nullptr, nullptr, left, top, left, bottom, colours[2]);
    Graph_BmpLine(buffer, nullptr, nullptr, right, top, right, bottom, colours[0]);
    Graph_BmpLine(buffer, nullptr, nullptr, left, bottom, right, bottom, colours[0]);
    Graph_BmpFilledBox(buffer, nullptr, nullptr, left + 1, top + 1, right - left - 1, bottom - top - 1, colours[4]);
    ScrollBoxDraw(control, nullptr, clip);
}

void init_message(MessageRow* row, void*) { InitializeBitmap(&row->icon, nullptr); }

void draw_message(MessageRow* row, void*, const NativePoint* point, const NativeRect* clip,
                             int flags) {
    const auto& bounds = clip->coordinates;
    const int x = (std::max)(bounds.x + point->x, bounds.x);
    const int y = bounds.y + point->y;
    paint(x, (std::max)(y, bounds.y), bounds.x + bounds.width,
          y + (std::min)(bounds.height - point->y, row->base.rect.coordinates.height), flags);
    if (row->private_message) DrawBitmapClipped(&row->icon, nullptr, x, y, clip);
    print(row->font, row->remap, x + (row->private_message ? 16 : 0), y, clip, string_data(row->text));
}

MessageRow* delete_message(MessageRow* row, void*, unsigned flags) {
    DestroyBitmap(&row->icon, nullptr);
    DestroyString(&row->text);
    return delete_row(row, flags);
}

void select_message(MessageRow*, void*, const NativePoint*, int) {
    // Pinned shared TiScrollText::select at 0054E340 returns directly.
}

int compare_message(MessageRow* row, void*, const MessageRow* other) {
    return std::strcmp(string_data(row->text), string_data(other->text)) < 0;
}

MessageRow* construct_message(MessageRow* row, InterfaceFont* selected_font, const InterfaceRemap* remap,
                              const String* value, int private_flag, const char* asset) {
    using Construction = ScrollText* (*)(ScrollText*, void*, InterfaceFont*, const String*);
    using RemappedConstruction = ScrollText* (*)(ScrollText*, void*, InterfaceFont*, const InterfaceRemap*,
                                                            const String*);
    if (remap) {
        const RemappedConstruction construct = ConstructRemappedScrollText;
        construct(reinterpret_cast<ScrollText*>(row), nullptr, selected_font, remap, value);
    } else {
        const Construction construct = ConstructScrollText;
        construct(reinterpret_cast<ScrollText*>(row), nullptr, selected_font, value);
    }
    static const std::uintptr_t vtable[]{
        address(delete_message), address(init_message), address(draw_message), address(row_height),
        address(row_width), address(select_message), address(row_tooltip), address(compare_message),
    };
    row->base.vtable = vtable;
    row->private_message = private_flag;
    init_icon(row->icon, {asset, {0, 0, 16, 16}});
    return row;
}

MessageRow* construct_message_plain(MessageRow* row, void*, InterfaceFont* selected_font,
                                              const String* value, int private_flag) {
    return construct_message(row, selected_font, nullptr, value, private_flag, original_data::str_00608BD0);
}

MessageRow* construct_message_remap(MessageRow* row, void*, InterfaceFont* selected_font,
                                               const InterfaceRemap* remap, const String* value, int private_flag) {
    return construct_message(row, selected_font, remap, value, private_flag, original_data::str_00608BDC);
}

void init_game(GameRow* row, void*) {
    for (const int i : {0, 1, 3, 2}) InitializeBitmap(&row->icons[i], nullptr);
}

void init_player(PlayerRow* row, void*) {
    for (auto& icon : row->icons) InitializeBitmap(&icon, nullptr);
}

RoomRow* delete_room(RoomRow* row, void*, unsigned flags) {
    DestroyBitmap(&row->lock, nullptr);
    return delete_row(row, flags);
}

GameRow* delete_game(GameRow* row, void*, unsigned flags) {
    for (int i = 3; i >= 0; --i) DestroyBitmap(&row->icons[i], nullptr);
    return delete_row(row, flags);
}

PlayerRow* delete_player(PlayerRow* row, void*, unsigned flags) {
    for (int i = 5; i >= 0; --i) DestroyBitmap(&row->icons[i], nullptr);
    return delete_row(row, flags);
}

void draw_room(RoomRow* row, void*, const NativePoint* point, const NativeRect* clip, int flags) {
    const auto origin = draw_row_background(row->base, *point, *clip, flags);
    auto* descriptor = &row->descriptor;
    const char* name = NET_SESSION_session_name(descriptor);
    print(row->font, origin.x + 79 - Font_Width(name, row->font->index) / 2, origin.y + 2, clip, name);
    char players[24]{};
    std::snprintf(players, sizeof(players), original_data::str_00608BF4, NET_SESSION_session_players(descriptor));
    print(row->font, origin.x + 160, origin.y + 2, clip, players);
    if (NET_SESSION_session_islocked(descriptor)) DrawBitmapClipped(&row->lock, nullptr, origin.x, origin.y, clip);
}

void draw_game(GameRow* row, void*, const NativePoint* point, const NativeRect* clip, int flags) {
    const auto origin = draw_row_background(row->base, *point, *clip, flags);
    auto* descriptor = &row->descriptor;
    const char* name = NET_SESSION_session_name(descriptor);
    print(row->font, origin.x + 83 - Font_Width(name, row->font->index) / 2, origin.y + 2, clip, name);
    char players[24]{};
    std::snprintf(players, sizeof(players), original_data::str_00608D64, NET_SESSION_session_players(descriptor),
                  static_cast<std::int16_t>(descriptor->max_players));
    print(row->font, origin.x + 166, origin.y + 2, clip, players);
    int x = origin.x;
    if (NET_SESSION_session_inprogress(descriptor)) {
        x += 16;
        DrawBitmapClipped(&row->icons[1], nullptr, x, origin.y, clip);
    } else if (NET_SESSION_session_islocked(descriptor)) {
        x += 16;
        DrawBitmapClipped(&row->icons[0], nullptr, x, origin.y, clip);
    }
    if (NET_SESSION_session_isaddon(descriptor)) {
        x += 16;
        DrawBitmapClipped(&row->icons[3], nullptr, x, origin.y, clip);
    }
    if (NET_SESSION_session_ismission(descriptor)) DrawBitmapClipped(&row->icons[2], nullptr, x, origin.y, clip);
}

void draw_player(PlayerRow* row, void*, const NativePoint* point, const NativeRect* clip, int flags) {
    const auto origin = draw_row_background(row->base, *point, *clip, flags);
    auto& player = row->player;
    print(row->font, origin.x + 2, origin.y + 2, clip, player.name);
    const auto id = NET_SESSION_player_ID(&player);
    int x = origin.x + 2;
    if (NET_SESSION_current_isserver() && NET_SESSION_current_ishost(id)) {
        DrawBitmapClipped(&row->icons[0], nullptr, origin.x, origin.y, clip);
        x = origin.x + 16;
    }
    if (NET_ignore_test(player.address)) DrawBitmapClipped(&row->icons[1], nullptr, x, origin.y, clip);
    if (!NET_SESSION_current_isconsole(id)) {
        DrawBitmapClipped(&row->icons[2], nullptr, origin.x + 108, origin.y, clip);
        const int ping = NET_SESSION_player_ping(&player);
        if (ping) {
            const int status = ping < 500 ? 0 : ping < 1000 ? 1 : 2;
            DrawBitmapClipped(&row->icons[3 + status], nullptr, origin.x + 119 - 5 * status, origin.y + 5, clip);
        }
    }
}

void select_room(RoomRow* row, void*, const NativePoint* point, int event);
void select_game(GameRow* row, void*, const NativePoint* point, int event);
void select_player(PlayerRow* row, void*, const NativePoint* point, int event);

int compare_room(RoomRow* row, void*, RoomRow* other) {
    return std::strcmp(NET_SESSION_session_name(&other->descriptor),
                       NET_SESSION_session_name(&row->descriptor)) < 0;
}

int compare_game(GameRow* row, void*, GameRow* other) {
    auto* first = &row->descriptor;
    auto* second = &other->descriptor;
    const auto started = NET_SESSION_session_inprogress(first);
    const auto other_started = NET_SESSION_session_inprogress(second);
    if (started != other_started) return started > other_started;
    return std::strcmp(NET_SESSION_session_name(second), NET_SESSION_session_name(first)) < 0;
}

int compare_player(PlayerRow* row, void*, PlayerRow* other) {
    return std::strcmp(other->player.name, row->player.name) < 0;
}

RoomRow* construct_room(RoomRow* row, void*, InterfaceFont* selected_font, NET_SESSION_DESC* descriptor) {
    static const std::uintptr_t vtable[]{
        address(delete_room), address(InitAnetRoom), address(draw_room), address(row_height),
        address(row_width), address(select_room), address(row_tooltip), address(compare_room),
    };
    construct_row(row, selected_font, vtable, 178);
    row->descriptor = *descriptor;
    init_icon(row->lock, {original_data::str_00608BE8, {0, 0, 16, 16}});
    return row;
}

GameRow* construct_game(GameRow* row, void*, InterfaceFont* selected_font, NET_SESSION_DESC* descriptor) {
    static const std::uintptr_t vtable[]{
        address(delete_game), address(init_game), address(draw_game), address(row_height),
        address(row_width), address(select_game), address(row_tooltip), address(compare_game),
    };
    construct_row(row, selected_font, vtable, 184);
    row->descriptor = *descriptor;
    constexpr IconSource assets[]{
        {original_data::str_00608D30, {0, 0, 16, 16}},
        {original_data::str_00608D3C, {0, 0, 14, 14}},
        {original_data::str_00608D4C, {0, 0, 14, 14}},
        {original_data::str_00608D58, {0, 0, 14, 14}},
    };
    for (std::size_t i = 0; i < std::size(assets); ++i) init_icon(row->icons[i], assets[i]);
    return row;
}

PlayerRow* construct_player(PlayerRow* row, void*, InterfaceFont* selected_font, NET_PLAYER* player) {
    static const std::uintptr_t vtable[]{
        address(delete_player), address(init_player), address(draw_player), address(row_height),
        address(row_width), address(select_player), address(row_tooltip), address(compare_player),
    };
    construct_row(row, selected_font, vtable, 124);
    row->player = *player;
    // PING.BMP has a 16x16 glyph followed by three 5x5 rating glyphs.
    constexpr IconSource assets[]{
        {original_data::str_00608EA4, {0, 0, 16, 16}},
        {original_data::str_00608EB0, {0, 0, 14, 14}},
        {original_data::str_00608EC0, {0, 0, 16, 16}},
        {original_data::str_00608ECC, {17, 5, 5, 5}},
        {original_data::str_00608ED8, {22, 5, 5, 5}},
        {original_data::str_00608EE4, {27, 5, 5, 5}},
    };
    for (std::size_t i = 0; i < std::size(assets); ++i) init_icon(row->icons[i], assets[i]);
    return row;
}

} // namespace

void MM_anet_cb_sessions(NET_SESSION_DESC* descriptor) {
    const bool game = NET_SESSION_session_isgame(descriptor) != 0;
    auto* box = game ? kGames : kRooms;
    bool found = false;
    for (auto* row = reinterpret_cast<ScrollBox*>(box)->items.first; row; row = row->next) {
        auto* existing = game ? descriptor_at<GameRow>(row) : descriptor_at<RoomRow>(row);
        if (descriptor_id(descriptor) == descriptor_id(existing)) {
            *existing = *descriptor;
            found = true;
        }
    }
    if (!found) {
        auto* row = game
            ? &construct_game(static_cast<GameRow*>(AllocateObject(sizeof(GameRow))), nullptr, font(4), descriptor)->base
            : &construct_room(static_cast<RoomRow*>(AllocateObject(sizeof(RoomRow))), nullptr, font(4), descriptor)->base;
        ScrollBoxInsertItem(box, nullptr, row);
    }
}

void MM_anet_cb_players(NET_PLAYER* player) {
    auto* box = kPlayers;
    bool found = false;
    for (auto* row = reinterpret_cast<ScrollBox*>(box)->items.first; row; row = row->next) {
        auto* existing = player_at(row);
        if (NET_SESSION_player_ID(player) == NET_SESSION_player_ID(existing)) {
            *existing = *player;
            found = true;
        }
    }
    if (!found) {
        auto* row = construct_player(static_cast<PlayerRow*>(AllocateObject(sizeof(PlayerRow))), nullptr, font(4), player);
        ScrollBoxInsertItem(box, nullptr, &row->base);
    }
}

namespace {

Layer *kPulldownPlayer{}, *kPulldownRoom{}, *kPulldownGame{};
NET_SESSION_DESC inspected_session{};
NET_PLAYER inspected_player{};

struct MenuLabel {
    const char* key;
    const char* fallback;
};

template<std::size_t Count>
void show_context_menu(Layer*& global, const char* name, LayerEvent callback,
                       const ScrollItem& row, const NativePoint& click, const MenuLabel (&options)[Count]) {
    const auto& bounds = row.rect.coordinates;
    int x = bounds.x + click.x - 5;
    if constexpr (Count == 3) {
        if (x > 530) x = 540;
    }
    const auto rect = MakeNativeRect({x, bounds.y + click.y - 5, 100, static_cast<int>(Count) * 16});
    const auto point = MakeNativePoint(100, 16);
    const ButtonPoint cell{point.vtable, point.x, point.y};
    auto* menu = ConstructIOScrollBox(static_cast<Layer*>(AllocateObject(io_scrollbox_size)), nullptr,
                                     name, callback, &rect, &cell, 1, nullptr, nullptr);
    static const auto vtable = [menu] {
        std::array<std::uintptr_t, 31> slots{};
        std::copy_n(menu->vtable - 2, slots.size(), slots.begin());
        slots[2 + 0x20 / 4] = address(draw_anet_box);
        return slots;
    }();
    menu->vtable = vtable.data() + 2;
    menu->rect.vtable = vtable.data();
    global = menu;
    attach(kPage, menu);
    menu->flags |= 0x40000U;
    DesktopClearFocus(desktop(), nullptr, menu);
    for (std::size_t index = 0; index < Count; ++index) {
        String title{};
        FormatChatPlayString(options[index].key, &title, options[index].fallback);
        auto* item = ConstructScrollDropText(static_cast<ScrollDropText*>(AllocateObject(scroll_drop_text_size)),
            nullptr, font(6), font(7), font(8), &title, nullptr, static_cast<int>(index), 1);
        ScrollBoxAddItem(menu, nullptr, reinterpret_cast<ScrollItem*>(item));
        DestroyString(&title);
    }
}

int close_context_menu(Layer*& global) {
    auto* menu = global;
    if (!menu) return -1;
    const auto* row = selected_row(menu);
    const int result = row ? reinterpret_cast<const ScrollDropText*>(row)->selection : -1;
    global = nullptr;
    desktop()->flags &= ~2U;
    desktop()->modal_result = 0x0C;
    close(menu, 1);
    return result;
}

char inspected_player_names_storage[0x200]{};
inline auto& inspected_player_names() noexcept { return inspected_player_names_storage; }

void collect_player_name(NET_PLAYER* player) {
    if (!player) return;
    auto& names = inspected_player_names();
    const auto length = std::strlen(names);
    const auto count = (std::min)(std::strlen(player->name), sizeof(names) - length - 1);
    std::memcpy(names + length, player->name, count);
    names[length + count] = '\0';
    if (sizeof(names) - length - count > 2) std::strcat(names, ", ");
}

void player_search_complete() {
    auto& names = inspected_player_names();
    names[0] = '\0';
    NET_SESSION_player_search_enum(collect_player_name);
    const auto length = std::strlen(names);
    if (length >= 2) names[length - 2] = '\0';
    if (length == 0) notice(original_data::str_0060A500, original_data::str_0060A500, 0x100);
    else format_notice(original_data::str_0060A538, inspected_session.name, names);
}

void inspect_session() {
    auto* descriptor = &inspected_session;
    inspected_player_names()[0] = '\0';
    format_notice(original_data::str_0060A414, NET_SESSION_session_name(descriptor));
    NET_SESSION_player_reset(descriptor, 5000);
    NET_poll();
    if (NET_SESSION_player_search() && !inspected_player_names()[0]) NET_SESSION_player_reset(descriptor, 5000);
}

int room_context(Object*, int event, UiMouse*) {
    if (event != 0x0C) return 0;
    const int choice = close_context_menu(kPulldownRoom);
    auto* descriptor = &inspected_session;
    if (choice == 0) inspect_session();
    if (choice == 1 && NET_SESSION_current_get_ID() != descriptor_id(descriptor)) MM_anet_join_room(descriptor);
    return 1;
}

int game_context(Object*, int event, UiMouse*) {
    if (event != 0x0C) return 0;
    const int choice = close_context_menu(kPulldownGame);
    if (choice == 0) inspect_session();
    if (choice == 1) MM_anet_join_game(&inspected_session);
    return 1;
}

void print_ping(NET_PLAYER* player) {
    const int ping = NET_SESSION_player_ping(player);
    const auto* name = NET_SESSION_player_name(player);
    if (ping) format_notice(original_data::str_00609EB4, name, ping);
    else format_notice(original_data::str_00609EC4, name);
}

int player_context(Object*, int event, UiMouse*) {
    if (event != 0x0C) return 0;
    const int choice = close_context_menu(kPulldownPlayer);
    auto& player = inspected_player;
    if (choice == 0) {
        NET_ignore_add(player.address);
        format_notice(original_data::str_00608F28, player.name);
    } else if (choice == 1) {
        NET_ignore_del(player.address);
        format_notice(original_data::str_00608F70, player.name);
    } else if (choice == 2) {
        print_ping(&player);
    }
    return 1;
}

void select_room(RoomRow* row, void*, const NativePoint* point, int event) {
    if (event != 7) return;
    inspected_session = std::bit_cast<NET_SESSION_DESC>(row->descriptor);
    constexpr MenuLabel options[]{{original_data::str_00608CE8, original_data::str_00608CD8}, {original_data::str_00608D14, original_data::str_00608D08}};
    show_context_menu(kPulldownRoom, original_data::str_00608CC0, room_context, row->base, *point, options);
}

void select_game(GameRow* row, void*, const NativePoint* point, int event) {
    if (event != 7) return;
    inspected_session = std::bit_cast<NET_SESSION_DESC>(row->descriptor);
    constexpr MenuLabel options[]{{original_data::str_00608E5C, original_data::str_00608E4C}, {original_data::str_00608E88, original_data::str_00608E7C}};
    show_context_menu(kPulldownGame, original_data::str_00608E34, game_context, row->base, *point, options);
}

void select_player(PlayerRow* row, void*, const NativePoint* point, int event) {
    if (event != 7) return;
    inspected_player = row->player;
    constexpr MenuLabel options[]{
        {original_data::str_00609034, original_data::str_0060902C}, {original_data::str_00609060, original_data::str_00609054}, {original_data::str_00609088, original_data::str_00609080},
    };
    show_context_menu(kPulldownPlayer, original_data::str_00609014, player_context, row->base, *point, options);
}

void append_chat_message(const char* line, int is_private) {
    bool first = true;
    std::string_view remaining(line);
    while (!remaining.empty()) {
        const int width = first ? 328 : 344;
        auto fragment = std::string(remaining);
        while (fragment.size() > 1 && Font_Width(fragment.c_str(), font(4)->index) > width) fragment.pop_back();
        if (fragment.size() < remaining.size()) {
            const auto delimiter = fragment.find_last_of(original_data::str_00609CC0);
            if (delimiter != std::string::npos && delimiter > 0) fragment.resize(delimiter + 1);
        }
        const TextArgument value(fragment.c_str());
        auto* row = construct_message_plain(static_cast<MessageRow*>(AllocateObject(sizeof(MessageRow))),
                                             nullptr, font(4), &value.value, first ? is_private : 0);
        ScrollBoxAddItem(kMessages, nullptr, &row->base);
        remaining.remove_prefix(fragment.size());
        first = false;
    }
    refresh_box(kMessages);
}

std::string_view next_token(std::string_view& rest) {
    const auto first = rest.find_first_not_of(' ');
    if (first == std::string_view::npos) {
        rest = {};
        return {};
    }
    rest.remove_prefix(first);
    const bool quoted = rest.front() == '"';
    if (quoted) rest.remove_prefix(1);
    const auto end = rest.find(quoted ? '"' : ' ');
    const auto token = rest.substr(0, end);
    if (end == std::string_view::npos) rest = {};
    else {
        rest.remove_prefix(end + 1);
        rest.remove_prefix((std::min)(rest.find_first_not_of(' '), rest.size()));
    }
    return token;
}

bool is_command(std::string_view command, const char* expected) {
    for (const char ch : command) {
        if (!*expected || (ch >= 'A' && ch <= 'Z' ? ch + 'a' - 'A' : ch) != *expected++) return false;
    }
    return *expected == '\0';
}

void command_message(std::string_view line) {
    const auto command = next_token(line);
    const auto argument = next_token(line);
    const auto target = std::string(argument);
    if (is_command(command, original_data::str_00609E3C)) {
        if (argument.empty() || line.empty()) {
            format_notice("%s", original_data::str_00609E44);
        } else if (auto* player = NET_SESSION_player_find_byname(target.c_str())) {
            const auto message = std::string(line);
            NET_send_message2id(NET_SESSION_player_ID(player), 1, message.c_str());
            format_notice(original_data::str_00609E80, NET_SESSION_player_name(player), message.c_str());
        } else {
            format_notice(original_data::str_00609E88, target.c_str());
        }
    } else if (is_command(command, original_data::str_00609E9C)) {
        if (argument.empty()) format_notice("%s", original_data::str_00609EA4);
        else if (auto* player = NET_SESSION_player_find_byname(target.c_str())) print_ping(player);
        else format_notice(original_data::str_00609ED8, target.c_str());
    } else if (is_command(command, original_data::str_00609EEC)) {
        const auto* version = original_data::str_00609F00;
        format_notice(original_data::str_00609F10, version);
        if (is_command(argument, original_data::str_00609F20)) NET_send_message2all(0, version);
    } else if (is_command(command, original_data::str_00609F28)) {
        for (const char* notice_line : {original_data::str_00609F30, original_data::str_00609F3C,
                                        original_data::str_00609F54, original_data::str_00609F64}) {
            format_notice("%s", notice_line);
        }
    } else {
        format_notice("%s", original_data::str_00609F70);
    }
}

} // namespace

int MM_anet_send_message(Object* control, int event, UiMouse*) {
    if (event != kSubmit) return 0;
    auto& value = *message_edit();
    if (value.length) {
        if (*value.data == '/') {
            command_message(value.data);
        } else if (!private_message()) {
            NET_send_message2all(0, value.data);
            receive_message(0, NET_SESSION_console_get_name(), value.data);
        } else if (auto* row = selected_row(kPlayers)) {
            auto* player = player_at(row);
            NET_send_message2id(NET_SESSION_player_ID(player), 1, value.data);
            format_notice(original_data::str_00609E80, NET_SESSION_player_name(player), value.data);
        } else {
            notice(original_data::str_00609FC8, original_data::str_00609F94);
        }
    }
    assign_text(value, original_data::str_00609C54);
    auto* active = desktop();
    method<decltype(&DesktopSetKeyFocus)>(active, 0x64)(active, nullptr, reinterpret_cast<Layer*>(control), 1);
    return 0;
}

namespace {

void destroy_create_strings() {
    DestroyString(&create_password());
    DestroyString(&create_name());
}

void initialize_create_strings() {
    create_name() = {};
    create_password() = {};
    std::atexit(destroy_create_strings);
}

void destroy_join_string() { DestroyString(&join_password()); }

void initialize_join_string() {
    join_password() = {};
    std::atexit(destroy_join_string);
}

} // namespace

void InitializeCreateStrings() { initialize_create_strings(); }
void DestroyCreateStrings() { destroy_create_strings(); }
void InitializeJoinString() { initialize_join_string(); }
void DestroyJoinString() { destroy_join_string(); }

void DrawAnetScrollBox(Layer* control, void*, const NativeRect* clip) {
    draw_anet_box(control, nullptr, clip);
}

void* ConstructAnetMessage(void* row, void*, InterfaceFont* font, const String* value, int private_flag) {
    return construct_message_plain(static_cast<MessageRow*>(row), nullptr, font, value, private_flag);
}

void* ConstructAnetRemappedMessage(void* row, void*, InterfaceFont* font, const InterfaceRemap* remap,
                                             const String* value, int private_flag) {
    return construct_message_remap(static_cast<MessageRow*>(row), nullptr, font, remap, value, private_flag);
}

void DrawAnetMessage(void* row, void*, const NativePoint* point, const NativeRect* clip, int flags) {
    draw_message(static_cast<MessageRow*>(row), nullptr, point, clip, flags);
}

void InitAnetMessage(void* row, void*) { init_message(static_cast<MessageRow*>(row), nullptr); }

void* ConstructAnetRoom(void* row, void*, InterfaceFont* font, NET_SESSION_DESC* descriptor) {
    return construct_room(static_cast<RoomRow*>(row), nullptr, font, descriptor);
}

void InitAnetRoom(void* row, void*) {
    InitializeBitmap(&static_cast<RoomRow*>(row)->lock, nullptr);
}

void SelectAnetRoom(void* row, void*, const NativePoint* point, int event) {
    select_room(static_cast<RoomRow*>(row), nullptr, point, event);
}

void* ConstructAnetGame(void* row, void*, InterfaceFont* font, NET_SESSION_DESC* descriptor) {
    return construct_game(static_cast<GameRow*>(row), nullptr, font, descriptor);
}

void InitAnetGame(void* row, void*) { init_game(static_cast<GameRow*>(row), nullptr); }

void DrawAnetGame(void* row, void*, const NativePoint* point, const NativeRect* clip, int flags) {
    draw_game(static_cast<GameRow*>(row), nullptr, point, clip, flags);
}

void SelectAnetGame(void* row, void*, const NativePoint* point, int event) {
    select_game(static_cast<GameRow*>(row), nullptr, point, event);
}

void* ConstructAnetPlayer(void* row, void*, InterfaceFont* font, NET_PLAYER* player) {
    return construct_player(static_cast<PlayerRow*>(row), nullptr, font, player);
}

void InitAnetPlayer(void* row, void*) { init_player(static_cast<PlayerRow*>(row), nullptr); }

void SelectAnetPlayer(void* row, void*, const NativePoint* point, int event) {
    select_player(static_cast<PlayerRow*>(row), nullptr, point, event);
}

void* DeleteAnetGame(void* row, void*, unsigned flags) {
    return delete_game(static_cast<GameRow*>(row), nullptr, flags);
}

void* DeleteAnetPlayer(void* row, void*, unsigned flags) {
    return delete_player(static_cast<PlayerRow*>(row), nullptr, flags);
}

} // namespace dk::mm_instant::anet_page
