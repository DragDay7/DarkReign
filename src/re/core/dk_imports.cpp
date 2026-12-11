#ifdef _WIN32
#include <winsock2.h>
#endif

#include "core/dk_imports.h"
#include "net/net_server.h"
#include "net/net_session.h"
#include "net/net_trans.h"

#include <array>
#include <bit>
#include <climits>
#include <cstring>
#include <utility>

#ifdef _WIN32
#define ANET_STATIC
#endif
#define dp_ANET2
extern "C" {
#include "commapi.h"
#include "anet.h"
}

namespace dk::anet {
namespace {

static_assert(sizeof(NET_SESSION_DESC) == sizeof(dp_session_t));
static_assert(offsetof(NET_SESSION_DESC, type) == offsetof(dp_session_t, sessionType));
static_assert(offsetof(NET_SESSION_DESC, name) == offsetof(dp_session_t, sessionName));
static_assert(sizeof(PlayerCaps) == sizeof(dp_caps_t));
static_assert(offsetof(PlayerCaps, latency) == offsetof(dp_caps_t, dwLatency));
static_assert(sizeof(AnetAppParameters) == sizeof(dp_appParam_t));
static_assert(offsetof(AnetAppParameters, current) == offsetof(dp_appParam_t, current));
static_assert(sizeof(AnetServerInfo) == sizeof(dp_serverInfo_t));
static_assert(sizeof(Port) == sizeof(commPortName_t));
static_assert(dp_USER_PLAYERDATA_PACKET_ID == 0x3864);

bool set_transport(dp_transport_t& transport, const char* driver) {
    if (!driver) return false;
    const auto length = std::strlen(driver);
    if (length >= sizeof(transport.fname)) return false;
    std::memcpy(transport.fname, driver, length + 1);
    return true;
}

bool winsock_ready() {
#ifdef _WIN32
    static const int result = [] {
        WSADATA data{};
        return ::WSAStartup(MAKEWORD(2, 2), &data);
    }();
    return result == 0;
#else
    return true;
#endif
}

} // namespace

Result dpCreate(void** context, const char* driver, void* params, const char* freeze_file) {
    if (!context) return dp_RES_BAD;
    *context = nullptr;
    dp_transport_t transport{};
    if ((!driver && !freeze_file) || (driver && !set_transport(transport, driver))) return dp_RES_BAD;
    if (!winsock_ready()) return dp_RES_NETWORK_NOT_PRESENT;
    dp_t* native{};
    const auto result = ::dpCreate(&native, driver ? &transport : nullptr,
                                   static_cast<commInitReq_t*>(params), const_cast<char*>(freeze_file));
    if (result == dp_RES_OK) *context = native;
    return result;
}

Result dpDestroy(void* context, int flags) {
    return context ? ::dpDestroy(static_cast<dp_t*>(context), flags) : dp_RES_BAD;
}

Result dpGetAppVersion(void* context, AnetAppParameters* app) {
    if (app) app->latest = {};
    if (!context || !app) return dp_RES_BAD;
    auto params = std::bit_cast<dp_appParam_t>(*app);
    const auto result = ::dpGetAppVersion(static_cast<dp_t*>(context), &params);
    *app = std::bit_cast<AnetAppParameters>(params);
    return result;
}

Result dpOpen(void* context, NET_SESSION_DESC* desc, SessionCallback callback, void* data) {
    if (!context) return dp_RES_BAD;
    auto* const peer = static_cast<dp_t*>(context);
    if (!desc) {
        char server[64]{};
        dp_species_t type{};
        if (::dpGetGameServerEx(peer, server, sizeof(server), &type) != dp_RES_OK || !type)
            return dp_RES_BAD;
    }
    return ::dpOpen(peer, reinterpret_cast<dp_session_t*>(desc),
                    std::bit_cast<dpEnumSessionsCallback_t>(callback), data);
}

Result dpSetPlayerData(void* context, PlayerId id, int key, void* data, std::uint32_t size, int flags) {
    if (!context || (!data && size)) return dp_RES_BAD;
    return ::dpSetPlayerData(static_cast<dp_t*>(context), id, key, data, size, flags);
}

Result dpEnumPlayers(void* context, NET_SESSION_DESC* desc, PlayerCallback callback, void* data, unsigned timeout) {
    if (!context || !callback || !std::in_range<long>(timeout)) return dp_RES_BAD;
    return ::dpEnumPlayers(static_cast<dp_t*>(context), reinterpret_cast<dp_session_t*>(desc),
                           std::bit_cast<dpEnumPlayersCallback_t>(callback), data, static_cast<long>(timeout));
}

Result dpGetPlayerName(void* context, PlayerId id, char* name, int capacity) {
    if (name && capacity > 0) *name = '\0';
    if (!context || !name || capacity <= 0) return dp_RES_BAD;
    return ::dpGetPlayerName(static_cast<dp_t*>(context), id, name, static_cast<std::size_t>(capacity));
}

Result dpEnumSessions(void* context, NET_SESSION_DESC* desc, const char* host, unsigned timeout,
                      SessionCallback callback, void* data) {
    if (!context || !callback || !std::in_range<long>(timeout)) return dp_RES_BAD;
    return ::dpEnumSessions(static_cast<dp_t*>(context), reinterpret_cast<dp_session_t*>(desc),
                            const_cast<char*>(host), static_cast<long>(timeout),
                            std::bit_cast<dpEnumSessionsCallback_t>(callback), data);
}

Result dpDestroyPlayer(void* context, PlayerId id) {
    return context ? ::dpDestroyPlayer(static_cast<dp_t*>(context), id) : dp_RES_BAD;
}

Result dpResolveHostname(void* context, const char* host, void* address) {
    if (address) std::memset(address, 0, dp_MAX_ADR_LEN);
    if (!context || !host || !address) return dp_RES_BAD;
    return ::dpResolveHostname(static_cast<dp_t*>(context), const_cast<char*>(host), static_cast<char*>(address));
}

Result dpSetSessionDesc(void* context, NET_SESSION_DESC* desc, int size) {
    if (!context || !desc) return dp_RES_BAD;
    if (size != sizeof(*desc)) return dp_RES_BADSIZE;
    const auto session = std::bit_cast<dp_session_t>(*desc);
    return ::dpSetSessionDesc(static_cast<dp_t*>(context), &session, 0);
}

Result dpClose(void* context) {
    return context ? ::dpClose(static_cast<dp_t*>(context)) : dp_RES_BAD;
}

Result dpGetSessionDesc(void* context, NET_SESSION_DESC* desc, int* size) {
    if (!context || !desc || (size && *size < 0)) {
        if (desc && size && *size >= static_cast<int>(sizeof(*desc))) *desc = {};
        if (size) *size = 0;
        return dp_RES_BAD;
    }
    dp_session_t session{};
    auto length = size ? static_cast<std::size_t>(*size) : sizeof(session);
    const auto result = ::dpGetSessionDesc(static_cast<dp_t*>(context), &session, &length);
    if (size) *size = static_cast<int>(length);
    if (result == dp_RES_OK) *desc = std::bit_cast<NET_SESSION_DESC>(session);
    return result;
}

Result dpGetPlayerCaps(void* context, PlayerId id, PlayerCaps* caps, int flags) {
    if (caps) *caps = {};
    if (!context || !caps) return dp_RES_BAD;
    dp_caps_t info{};
    const auto result = ::dpGetPlayerCaps(static_cast<dp_t*>(context), id, &info, flags);
    if (result == dp_RES_OK) *caps = std::bit_cast<PlayerCaps>(info);
    return result;
}

Result dpReadyToFreeze(void* context) {
    return context ? ::dpReadyToFreeze(static_cast<dp_t*>(context)) : dp_RES_BAD;
}

Result dpSetGameServerEx(void* context, const char* host, int type) {
    if (!context || type < 0 || type > USHRT_MAX) return dp_RES_BAD;
    return ::dpSetGameServerEx(static_cast<dp_t*>(context), const_cast<char*>(host),
                               static_cast<dp_species_t>(type));
}

Result dpSend(void* context, PlayerId from, PlayerId to, int flags, const void* data, std::uint32_t size) {
    if (!context || !data || size < sizeof(dp_packetType_t)) return dp_RES_BAD;
    const std::uint32_t limit = (flags & dp_SEND_RELIABLE) ? dp_MAXLEN_RELIABLE : dp_MAXLEN_UNRELIABLE;
    if (size > limit) return dp_RES_BADSIZE;
    // ANet appends its envelope in place; callers only provide the immutable payload.
    std::array<std::byte, dpio_MAXLEN_UNRELIABLE> packet;
    std::memcpy(packet.data(), data, size);
    return ::dpSend(static_cast<dp_t*>(context), from, to, flags, packet.data(), size);
}

Result dpReceive(void* context, PlayerId* from, PlayerId* to, int flags, void* data, std::uint32_t* size) {
    if (from) *from = 0;
    if (to) *to = 0;
    if (!context || !from || !to || !data || !size) {
        if (size) *size = 0;
        return dp_RES_BAD;
    }
    const auto capacity = *size;
    constexpr auto header = sizeof(dp_packetType_t);
    constexpr auto native_size = header + sizeof(dp_user_playerData_packet_t);
    std::array<std::byte, 256> staging;
    const bool staged = capacity < native_size;
    auto* buffer = staged ? staging.data() : static_cast<std::byte*>(data);
    std::size_t length = staged ? staging.size() : capacity;
    const auto result = ::dpReceive(static_cast<dp_t*>(context), from, to, flags, buffer, &length);
    if (result == dp_RES_OK && length >= header) {
        dp_packetType_t type{};
        std::memcpy(&type, buffer, header);
        if (type == dp_USER_PLAYERDATA_PACKET_ID) {
            if (length < native_size) return dp_RES_BADSIZE;
            dp_user_playerData_packet_t packet{};
            std::memcpy(&packet, buffer + header, sizeof(packet));
            const auto translated_size = header + sizeof(AnetPlayerData);
            *size = static_cast<std::uint32_t>(translated_size);
            if (capacity < translated_size || packet.len > UINT32_MAX) return dp_RES_BADSIZE;
            const AnetPlayerData translated{static_cast<std::uint32_t>(packet.len), packet.id, packet.key, packet.data};
            std::memcpy(data, &type, header);
            std::memcpy(static_cast<std::byte*>(data) + header, &translated, sizeof(translated));
            return result;
        }
    }
    *size = static_cast<std::uint32_t>(length);
    if (result == dp_RES_OK && staged) {
        if (length > capacity) return dp_RES_BADSIZE;
        std::memcpy(data, buffer, length);
    }
    return result;
}

Result dpEnumPorts(const char* driver, Port* ports, int capacity, int* count) {
    dp_transport_t transport{};
    if (!set_transport(transport, driver)) {
        if (count) *count = 0;
        return dp_RES_BAD;
    }
    return ::dpEnumPorts(&transport, reinterpret_cast<commPortName_t*>(ports), capacity, count);
}

Result dpDownloadUpdate(void* context, const AnetAppParameters*) {
    return context ? dp_RES_UNIMPLEMENTED : dp_RES_BAD;
}

Result dpCreatePlayer(void* context, PlayerCallback callback, void* data, const char* name) {
    if (!context || !callback || !name) return dp_RES_BAD;
    return ::dpCreatePlayer(static_cast<dp_t*>(context), std::bit_cast<dpEnumPlayersCallback_t>(callback),
                            data, const_cast<char*>(name));
}

Result dpEnumServersEx(void* context, int timeout, std::uint16_t type, ServerCallback callback, void* data) {
    if (!context || timeout < 0) return dp_RES_BAD;
    return ::dpEnumServersEx(static_cast<dp_t*>(context), timeout, type,
                             std::bit_cast<dpEnumServersExCallback_t>(callback), data);
}

Result dpSendPlayerData(void* context, PlayerId from, int key, PlayerId to) {
    return context ? ::dpSendPlayerData(static_cast<dp_t*>(context), from, key, to) : dp_RES_BAD;
}

Result _daoot(void* context) {
    return context ? ::dpSetActiveThread(static_cast<dp_t*>(context)) : dp_RES_BAD;
}

Result _dax9(void* context) {
    return context ? ::dpReportScoreEnd(static_cast<dp_t*>(context)) : dp_RES_BAD;
}

Result _dax8(void* context, PlayerId id, int score, std::int32_t value) {
    return context ? ::dpReportScore2(static_cast<dp_t*>(context), id, score, value) : dp_RES_BAD;
}

Result _dax7(void* context, int flags) {
    return context ? ::dpReportScoreStart(static_cast<dp_t*>(context), flags) : dp_RES_BAD;
}

} // namespace dk::anet
