#pragma once

#include "core/dk_structs.h"
#include "menus/mm_instant_scrollbox.h"
#include "menus/mm_instant_ui.h"
#include "net/net_session.h"

#include <array>
#include <string_view>

namespace dk {
struct NET_PLAYER;
struct NET_SESSION_DESC;

namespace mm_instant {
struct InterfaceFont;
struct InterfaceRemap;
struct NativePoint;
struct NativeRect;
struct ScrollItem;
}

namespace mm_instant::anet_page {

struct RoomRow {
    ScrollItem base;
    InterfaceFont* font;
    Bitmap lock;
    NET_SESSION_DESC descriptor;
};
struct GameRow {
    ScrollItem base;
    InterfaceFont* font;
    Bitmap icons[4];
    NET_SESSION_DESC descriptor;
};
struct PlayerRow {
    ScrollItem base;
    InterfaceFont* font;
    NativePoint unused_point;
    Bitmap icons[6];
    NET_PLAYER player;
};

void InitializeCreateStrings();
void DestroyCreateStrings();
void InitializeJoinString();
void DestroyJoinString();
void DrawAnetScrollBox(Layer*, void*, const NativeRect*);
void* ConstructAnetMessage(void*, void*, InterfaceFont*, const String*, int);
void* ConstructAnetRemappedMessage(void*, void*, InterfaceFont*, const InterfaceRemap*, const String*, int);
void DrawAnetMessage(void*, void*, const NativePoint*, const NativeRect*, int);
void InitAnetMessage(void*, void*);
void* ConstructAnetRoom(void*, void*, InterfaceFont*, NET_SESSION_DESC*);
void InitAnetRoom(void*, void*);
void SelectAnetRoom(void*, void*, const NativePoint*, int);
void* ConstructAnetGame(void*, void*, InterfaceFont*, NET_SESSION_DESC*);
void InitAnetGame(void*, void*);
void DrawAnetGame(void*, void*, const NativePoint*, const NativeRect*, int);
void SelectAnetGame(void*, void*, const NativePoint*, int);
void* ConstructAnetPlayer(void*, void*, InterfaceFont*, NET_PLAYER*);
void InitAnetPlayer(void*, void*);
void SelectAnetPlayer(void*, void*, const NativePoint*, int);
void* DeleteAnetGame(void*, void*, unsigned);
void* DeleteAnetPlayer(void*, void*, unsigned);
enum class InternetServerFallback { never, use_default, retry_default };
InternetServerFallback SelectInternetServerFallback(std::string_view configured) noexcept;
int MM_anet_start(int initialize_only);
int MM_anet_start_selected_server();
bool MM_anet_lobby_entered() noexcept;
int MM_anet_finish();
void MM_anet_poll(Mouse*);
void MM_anet_cb_sessions(NET_SESSION_DESC*);
void MM_anet_cb_players(NET_PLAYER*);
int MM_anet_room_create(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_room_join(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_game_create(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_game_join(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_change_server(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_back(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_main(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_create_update(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_send_message(mm_instant_ui::Object*, int, mm_instant_ui::Mouse*);
int MM_anet_game_connect(NET_SESSION_DESC*, const char*);
void MM_anet_lobby_bail();
int MM_anet_checkforupdate();
int MM_anet_join_game(NET_SESSION_DESC*);
int MM_anet_join_room(NET_SESSION_DESC*);

} // namespace mm_instant::anet_page
} // namespace dk

#define DK_MM_ANET_BINDINGS(X) \
    X(0x005535F0U, mm_instant::anet_page::InitializeCreateStrings, "MultiMenu:mm_anet.obj") \
    X(0x00553670U, mm_instant::anet_page::DestroyCreateStrings, "MultiMenu:mm_anet.obj") \
    X(0x005536D0U, mm_instant::anet_page::InitializeJoinString, "MultiMenu:mm_anet.obj") \
    X(0x00553730U, mm_instant::anet_page::DestroyJoinString, "MultiMenu:mm_anet.obj") \
    X(0x00553780U, mm_instant::anet_page::DrawAnetScrollBox, "MultiMenu:mm_anet.obj") \
    X(0x005537C0U, mm_instant::anet_page::ConstructAnetMessage, "MultiMenu:mm_anet.obj") \
    X(0x005539C0U, mm_instant::anet_page::ConstructAnetRemappedMessage, "MultiMenu:mm_anet.obj") \
    X(0x00553BC0U, mm_instant::anet_page::DrawAnetMessage, "MultiMenu:mm_anet.obj") \
    X(0x00553CF0U, mm_instant::anet_page::InitAnetMessage, "MultiMenu:mm_anet.obj") \
    X(0x00553D00U, mm_instant::anet_page::ConstructAnetRoom, "MultiMenu:mm_anet.obj") \
    X(0x00554250U, mm_instant::anet_page::SelectAnetRoom, "MultiMenu:mm_anet.obj") \
    X(0x005544D0U, mm_instant::anet_page::ConstructAnetGame, "MultiMenu:mm_anet.obj") \
    X(0x00554AF0U, mm_instant::anet_page::InitAnetGame, "MultiMenu:mm_anet.obj") \
    X(0x00554B30U, mm_instant::anet_page::DrawAnetGame, "MultiMenu:mm_anet.obj") \
    X(0x00554E60U, mm_instant::anet_page::SelectAnetGame, "MultiMenu:mm_anet.obj") \
    X(0x005550E0U, mm_instant::anet_page::ConstructAnetPlayer, "MultiMenu:mm_anet.obj") \
    X(0x00555A30U, mm_instant::anet_page::InitAnetPlayer, "MultiMenu:mm_anet.obj") \
    X(0x00556010U, mm_instant::anet_page::SelectAnetPlayer, "MultiMenu:mm_anet.obj") \
    X(0x0055C190U, mm_instant::anet_page::MM_anet_start, "MultiMenu:mm_anet.obj") \
    X(0x0055C5C0U, mm_instant::anet_page::MM_anet_finish, "MultiMenu:mm_anet.obj") \
    X(0x0055C610U, mm_instant::anet_page::MM_anet_poll, "MultiMenu:mm_anet.obj") \
    X(0x0055C9A0U, mm_instant::anet_page::MM_anet_cb_sessions, "MultiMenu:mm_anet.obj") \
    X(0x0055CB20U, mm_instant::anet_page::MM_anet_cb_players, "MultiMenu:mm_anet.obj") \
    X(0x0055CC10U, mm_instant::anet_page::MM_anet_room_create, "MultiMenu:mm_anet.obj") \
    X(0x0055DF20U, mm_instant::anet_page::MM_anet_room_join, "MultiMenu:mm_anet.obj") \
    X(0x0055F3E0U, mm_instant::anet_page::MM_anet_game_join, "MultiMenu:mm_anet.obj") \
    X(0x0055F570U, mm_instant::anet_page::MM_anet_change_server, "MultiMenu:mm_anet.obj") \
    X(0x0055F5B0U, mm_instant::anet_page::MM_anet_back, "MultiMenu:mm_anet.obj") \
    X(0x0055F620U, mm_instant::anet_page::MM_anet_main, "MultiMenu:mm_anet.obj") \
    X(0x0055F690U, mm_instant::anet_page::MM_anet_create_update, "MultiMenu:mm_anet.obj") \
    X(0x0055F720U, mm_instant::anet_page::MM_anet_send_message, "MultiMenu:mm_anet.obj") \
    X(0x0055FC20U, mm_instant::anet_page::MM_anet_game_connect, "MultiMenu:mm_anet.obj") \
    X(0x0055FF40U, mm_instant::anet_page::MM_anet_lobby_bail, "MultiMenu:mm_anet.obj") \
    X(0x00560260U, mm_instant::anet_page::MM_anet_checkforupdate, "MultiMenu:mm_anet.obj") \
    X(0x00561440U, mm_instant::anet_page::MM_anet_join_game, "MultiMenu:mm_anet.obj") \
    X(0x00563C50U, mm_instant::anet_page::DeleteAnetGame, "MultiMenu:mm_anet.obj") \
    X(0x00563D20U, mm_instant::anet_page::DeleteAnetPlayer, "MultiMenu:mm_anet.obj")

// Already present in DK_MM_INSTANT_SCROLLBOX_BINDINGS. Count once.
#define DK_MM_ANET_EXISTING_BINDINGS(X) \
    X(0x00563E20U, mm_instant::ScrollBoxSetSelectedIndex, "MultiMenu:mm_anet.obj") \
    X(0x00563E40U, mm_instant::ScrollBoxSetDefault, "MultiMenu:mm_anet.obj") \
    X(0x00563E70U, mm_instant::DeleteIOScrollBox, "MultiMenu:mm_anet.obj") \
    X(0x00563EE0U, mm_instant::DestroyIOScrollBox, "MultiMenu:mm_anet.obj")

// Inspector matches 0055D7F0, 0055DF3F, 0055F3FF, 0055FD60 and 00561600
// are interior instruction addresses. The real entries are in DK_MM_ANET_BINDINGS.
#define DK_MM_ANET_HELPER_BINDINGS(X) \
    X(0x0055E070U, mm_instant::anet_page::MM_anet_game_create, "MultiMenu:mm_anet.obj") \
    X(0x005622A0U, mm_instant::anet_page::MM_anet_join_room, "MultiMenu:mm_anet.obj")
