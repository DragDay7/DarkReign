#pragma once

#include "core/dk_structs.h"
#include "core/dk_data.h"

#include <bit>
#include <type_traits>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

// Session descriptors are exchanged as byte records. Keep their unaligned
// integer fields byte-backed instead of packing the surrounding runtime state.
template<class T>
struct SessionWireInteger {
    std::uint8_t bytes[sizeof(T)];

    constexpr operator T() const noexcept {
        using U = std::make_unsigned_t<T>;
        U value{};
        for (std::size_t i = 0; i < sizeof(T); ++i)
            value = static_cast<U>(value | (static_cast<U>(bytes[i]) << (8 * i)));
        return std::bit_cast<T>(value);
    }

    constexpr SessionWireInteger& operator=(T value) noexcept {
        auto bits = std::bit_cast<std::make_unsigned_t<T>>(value);
        for (auto& byte : bytes) {
            byte = static_cast<std::uint8_t>(bits);
            bits = static_cast<decltype(bits)>(bits >> 8);
        }
        return *this;
    }
};

struct NET_SESSION_DESC {
    std::uint8_t prefix[0x0D];
    SessionWireInteger<std::uint16_t> type;
    SessionWireInteger<std::int16_t> id;
    SessionWireInteger<std::int16_t> max_players;
    SessionWireInteger<std::int16_t> players;
    SessionWireInteger<std::uint16_t> flags;
    char name[32];
    std::uint8_t password_field[10];
    SessionWireInteger<std::uint32_t> password_crc;
    std::uint8_t master_address[10];
    SessionWireInteger<std::uint32_t> user_flags;
    std::uint8_t user_data[12];
};
static_assert(sizeof(NET_SESSION_DESC) == 0x5F);
struct NET_SESSION_RULES {
    std::uint32_t options;
    char scenario[16];
    std::int32_t credits;
    std::int32_t tech_level;
};
struct NET_SESSION_STATE {
    NET_SESSION_RULES rules;
    NET_SESSION_DESC descriptor;
    std::uint8_t reserved;
};
struct NET_SESSION_PLAYER_PACKET {
    std::uint16_t id;
    std::uint8_t reserved[2];
    std::uint8_t address[10];
    char name[16];
};

inline auto net_current_session = std::bit_cast<NET_SESSION_STATE>(original_data::net_initial_rules);

using NetSessionVisitor = void (*)(NET_SESSION_DESC*);
using NetSessionPlayerVisitor = void (*)(NET_PLAYER*);
using NetSessionSearchComplete = void (*)();

void NET_SESSION_init();                                             // 00590900
void NET_SESSION_done();                                             // 00590960
int NET_SESSION_create(const char*, int, int, const char*);           // 005909C0
int NET_SESSION_join(NET_SESSION_DESC*, const char*);                 // 00590B50
int NET_SESSION_join_serverlobby();                                   // 00590D10
int NET_SESSION_leave();                                              // 00590D60
int NET_SESSION_launch();                                             // 00590E40
void NET_SESSION_client_launch();                                     // 00590EF0
void NET_SESSION_kick(std::uint16_t);                                  // 00590F10
void NET_SESSION_resolve_name(const char*, void*);                    // 00590F50
void NET_SESSION_instant_action();                                    // 00590FF0
void NET_SESSION_instant_action_done();                               // 005910B0
int NET_SESSION_thaw();                                               // 005910C0
void NET_SESSION_reset();                                              // 005914C0
void NET_SESSION_short_reset();                                        // 005915A0
int NET_SESSION_search();                                              // 00591680
void NET_SESSION_enum(NetSessionVisitor);                             // 005916B0
void NET_SESSION_player_reset(NET_SESSION_DESC*, unsigned);            // 005916F0
int NET_SESSION_player_search();                                      // 00591790
void NET_SESSION_player_search_enum(NetSessionPlayerVisitor);          // 005917A0
void NET_SESSION_player_search_set_callback(NetSessionSearchComplete); // 005917E0
void NET_SESSION_player_enum(NetSessionPlayerVisitor);                 // 005917F0
void NET_SESSION_player_add(const NET_SESSION_PLAYER_PACKET*);         // 00591830
void NET_SESSION_player_del(const NET_SESSION_PLAYER_PACKET*);         // 00591AD0
void NET_SESSION_player_pingpong();                                   // 00591C40
int NET_SESSION_connected();                                          // 00591CB0
void NET_SESSION_send_update();                                       // 00591CC0
int NET_SESSION_send_client_slot_update();
int NET_SESSION_console_ishost();                                     // 00591D00
std::uint16_t NET_SESSION_console_get_ID();                            // 00591D10
void NET_SESSION_console_set_name(const char*);                       // 00591D20
char* NET_SESSION_console_get_name();                                 // 00591D40
std::uint16_t NET_SESSION_player_ID(const NET_PLAYER*);                // 00591D50
int NET_SESSION_player_ping(const NET_PLAYER*);                        // 00591D70
char* NET_SESSION_player_name(NET_PLAYER*);                           // 00591DE0
std::uint8_t* NET_SESSION_player_address(NET_PLAYER*);                 // 00591E00
NET_PLAYER* NET_SESSION_player_find_byname(const char*);               // 00591E20
NET_PLAYER* NET_SESSION_player_find_byID(std::uint16_t);                // 00591F90
char* NET_SESSION_session_name(NET_SESSION_DESC*);                     // 00591FD0
int NET_SESSION_session_players(const NET_SESSION_DESC*);              // 00591FF0
int NET_SESSION_session_islocked(const NET_SESSION_DESC*);             // 00592020
int NET_SESSION_session_isgame(const NET_SESSION_DESC*);               // 00592050
int NET_SESSION_session_inprogress(const NET_SESSION_DESC*);           // 00592080
int NET_SESSION_session_isaddon(const NET_SESSION_DESC*);              // 005920B0
int NET_SESSION_session_ismission(const NET_SESSION_DESC*);            // 005920E0
int NET_SESSION_current_isserver();                                    // 00592110
int NET_SESSION_current_isgame();                                      // 005921A0
int NET_SESSION_current_isconsole(std::uint16_t);                      // 00592220
int NET_SESSION_current_ishost(std::uint16_t);                         // 00592230
NET_SESSION_STATE* NET_SESSION_current_get();                          // 00592240
void NET_SESSION_current_set(const NET_SESSION_RULES*);                // 00592250
int NET_SESSION_current_player_set(std::uint16_t, const NET_SLOT_INFO*); // 00592270
int NET_SESSION_current_launched();                                    // 005926F0
int NET_SESSION_current_isaddon();                                     // 00592700
int NET_SESSION_current_check_crc();                                   // 00592780
int NET_SESSION_current_change();                                      // 005927A0
void NET_SESSION_current_set_check_crc();                              // 005927C0
void NET_SESSION_current_set_change();                                 // 005927D0
void NET_SESSION_current_set_name(const char*);                        // 005927E0
void NET_SESSION_current_set_maxplayers(int);                          // 005928D0
void NET_SESSION_current_set_addon(int);                               // 00592990
void NET_SESSION_current_set_mission(int);                             // 00592A80
void NET_SESSION_current_set_giving(int);                              // 00592B70
void NET_SESSION_current_set_togran(int);                              // 00592BB0
void NET_SESSION_current_set_handicaps(int);                           // 00592BF0
void NET_SESSION_current_set_teams(int);                               // 00592C30
void NET_SESSION_current_set_fog(int);                                 // 00592C70
void NET_SESSION_current_set_black(int);                               // 00592CB0
void NET_SESSION_current_set_threerigs(int);                           // 00592CF0
void NET_SESSION_current_set_random(int);                              // 00592D30
void NET_SESSION_current_set_visible(int);                             // 00592D70
void NET_SESSION_current_set_minimap(int);                             // 00592DB0
void NET_SESSION_current_set_campaign(int);                            // 00592DF0
void NET_SESSION_current_set_random_map(int);                          // 00592E40
void NET_SESSION_current_set_scenario(const char*);                    // 00592E80
void NET_SESSION_current_set_credits(int);                             // 00592EC0
void NET_SESSION_current_set_techlevel(int);                           // 00592EF0
int NET_SESSION_current_get_ID();                                       // 00592F20
char* NET_SESSION_current_get_name();                                   // 00592F80
int NET_SESSION_current_get_players();                                 // 00593020
std::uint16_t NET_SESSION_current_get_host_ID();                        // 00593080
int NET_SESSION_current_get_maxplayers();                              // 00593090
int NET_SESSION_current_get_giving();                                  // 005930F0
int NET_SESSION_current_get_togran();                                  // 00593100
int NET_SESSION_current_get_handicaps();                               // 00593110
int NET_SESSION_current_get_teams();                                   // 00593120
int NET_SESSION_current_get_fog();                                     // 00593130
int NET_SESSION_current_get_black();                                   // 00593140
int NET_SESSION_current_get_threerigs();                               // 00593150
int NET_SESSION_current_get_random();                                  // 00593160
int NET_SESSION_current_get_visible();                                 // 00593170
int NET_SESSION_current_get_minimap();                                 // 00593180
int NET_SESSION_current_get_campaign();                                // 00593190
int NET_SESSION_current_get_random_map();                              // 005931A0
char* NET_SESSION_current_get_scenario();                              // 005931B0
int NET_SESSION_current_get_credits();                                 // 005931C0
int NET_SESSION_current_get_techlevel();                               // 005931D0
void NET_SESSION_lock_players();                                       // 005931E0
void NET_SESSION_unlock_players();                                     // 005931F0
int NET_SESSION_connect(NET_SESSION_DESC*);                            // 00593200
int NET_SESSION_player_create();                                       // 00593390
void CALLBACK NET_SESSION_cb_player_create(std::uint16_t, const char*, long, void*); // 005934B0
void CALLBACK NET_SESSION_cb_player_list(std::uint16_t, const char*, long, void*);   // 00593550
int CALLBACK NET_SESSION_cb_session_join(const NET_SESSION_DESC*, long*, long, void*); // 00593600
int CALLBACK NET_SESSION_cb_session_list(const NET_SESSION_DESC*, long*, long, void*); // 00593680
void CALLBACK NET_SESSION_cb_thaw(std::uint16_t, const char*, long, void*);        // 00593750

} // namespace dk
