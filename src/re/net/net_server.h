#pragma once

#include "core/dk_structs.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

struct AnetServerInfo {
    std::int16_t length;
    std::int16_t ping;
    std::int16_t packet_loss;
    std::int16_t current_users;
    std::int16_t max_users;
    char hostname[64];
    std::uint16_t session_type;
    std::int16_t session_type_users;
    std::int16_t current_games;
    std::int16_t session_type_games;
    char reserved[16];
};
using NetServerVisitor = void (*)(NET_SERVER_INFO*);

void NET_SERVER_init();
void NET_SERVER_done();
char* NET_SERVER_name(NET_SERVER_INFO* server);
int NET_SERVER_ping(const NET_SERVER_INFO* server);
int NET_SERVER_packet_loss(const NET_SERVER_INFO* server);
int NET_SERVER_session_users(const NET_SERVER_INFO* server);
void NET_SERVER_enum(NetServerVisitor visitor);
void NET_SERVER_reset();
void NET_SERVER_search();
int CALLBACK NET_SERVER_cb_server_list(const char* hostname, long ping, AnetServerInfo* server,
                                       long* timeout, long flags, void* context);

} // namespace dk
