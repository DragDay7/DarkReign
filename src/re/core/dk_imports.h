#pragma once

#include "platform/dk_platform.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

namespace dk {

struct NET_SESSION_DESC;
struct AnetServerInfo;
namespace anet {

using PlayerId = std::uint16_t;
using Result = std::int32_t;
inline constexpr Result unavailable = -1;
using PlayerCallback = void (CALLBACK*)(PlayerId, const char*, long, void*);
using SessionCallback = int (CALLBACK*)(const NET_SESSION_DESC*, long*, long, void*);
using ServerCallback = int (CALLBACK*)(const char*, long, AnetServerInfo*, long*, long, void*);

struct Port {
    std::uint32_t id;
    char name[64];
};

struct PlayerCaps {
    std::uint32_t fields_before_latency[4];
    std::int32_t latency;
    std::uint32_t fields_after_latency[5];
};

#pragma pack(push, 1)
struct AnetAppParameters {
    char* name;
    char* path;
    char* arguments;
    char* directory;
    char* shell_options;
    std::uint16_t session_type;
    std::uint16_t platform;
    std::uint8_t language;
    struct Version {
        std::uint16_t major;
        std::uint16_t minor;
    } current, latest;
};
#pragma pack(pop)

Result dpCreate(void**, const char*, void*, const char*);
Result dpDestroy(void*, int);
Result dpGetAppVersion(void*, AnetAppParameters*);
Result dpOpen(void*, NET_SESSION_DESC*, SessionCallback, void*);
Result dpSetPlayerData(void*, PlayerId, int, void*, std::uint32_t, int);
Result dpEnumPlayers(void*, NET_SESSION_DESC*, PlayerCallback, void*, unsigned);
Result dpGetPlayerName(void*, PlayerId, char*, int);
Result dpEnumSessions(void*, NET_SESSION_DESC*, const char*, unsigned, SessionCallback, void*);
Result dpDestroyPlayer(void*, PlayerId);
Result dpResolveHostname(void*, const char*, void*);
Result dpSetSessionDesc(void*, NET_SESSION_DESC*, int);
Result dpClose(void*);
Result dpGetSessionDesc(void*, NET_SESSION_DESC*, int*);
Result dpGetPlayerCaps(void*, PlayerId, PlayerCaps*, int);
Result dpReadyToFreeze(void*);
Result dpSetGameServerEx(void*, const char*, int);
Result dpSend(void*, PlayerId, PlayerId, int, const void*, std::uint32_t);
Result dpReceive(void*, PlayerId*, PlayerId*, int, void*, std::uint32_t*);
Result dpEnumPorts(const char*, Port*, int, int*);
Result dpDownloadUpdate(void*, const AnetAppParameters*);
Result dpCreatePlayer(void*, PlayerCallback, void*, const char*);
Result dpEnumServersEx(void*, int, std::uint16_t, ServerCallback, void*);
Result dpSendPlayerData(void*, PlayerId, int, PlayerId);
Result _daoot(void*);
Result _dax9(void*);
Result _dax8(void*, PlayerId, int, std::int32_t);
Result _dax7(void*, int);

} // namespace anet
} // namespace dk
