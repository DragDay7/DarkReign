#include "core/dk_imports.h"
#include "net/net_session.h"
#include <commapi.h>
#include <anet.h>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>
const std::array<std::uint8_t, 124> dk::original_data::net_initial_rules{};

namespace {
namespace anet = dk::anet;
using anet::PlayerId;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto session_name = "Dark Reign ANet probe";
constexpr std::uint16_t session_type = 0x029D;
constexpr std::uint16_t lan_default_port = 0x52A1 + commapi_NET_PORTOFFSET + 1;
constexpr std::array<unsigned char, 5> payload(unsigned char marker) {
    return {0x43, 0x48, 'D', 'R', marker};
}

int CALLBACK opened(const dk::NET_SESSION_DESC* session, long*, long, void* data) {
    *static_cast<bool*>(data) = session != nullptr;
    return 0;
}

struct Discovery {
    dk::NET_SESSION_DESC session{};
    bool found{};
};
int CALLBACK discover(const dk::NET_SESSION_DESC* session, long*, long, void* data) {
    if (session && std::strncmp(session->name, session_name, sizeof(session->name)) == 0) {
        auto& discovery = *static_cast<Discovery*>(data);
        discovery = {*session, true};
    }
    return 1;
}

void CALLBACK player_created(PlayerId id, const char*, long, void* data) {
    *static_cast<PlayerId*>(data) = id;
}

void CALLBACK find_host(PlayerId id, const char* name, long, void* data) {
    if (name && std::strcmp(name, "Host") == 0)
        *static_cast<PlayerId*>(data) = id;
}

bool check(anet::Result result, const char* operation) {
    if (result == dp_RES_OK) return true;
    std::fprintf(stderr, "%s returned %d\n", operation, result);
    return false;
}
struct Probe {
    void* dp{};
    PlayerId from{}, to{};
    std::array<unsigned char, 1024> bytes{};
    std::uint32_t size{};
    bool received{};

    ~Probe() { if (dp) anet::dpDestroy(dp, 0); }

    bool wait(const char* stage, auto done, Clock::duration timeout = 35s) {
        const auto limit = Clock::now() + timeout;
        do {
            size = static_cast<std::uint32_t>(bytes.size());
            const auto result = anet::dpReceive(dp, &from, &to, 0, bytes.data(), &size);
            received = result == dp_RES_OK;
            if (!received && result != dp_RES_EMPTY && !check(result, stage)) return false;
            if (done()) return true;
            std::this_thread::sleep_for(2ms);
        } while (Clock::now() < limit);
        std::fprintf(stderr, "%s timed out\n", stage);
        return false;
    }

    bool expect(PlayerId local, PlayerId remote, unsigned char marker) {
        const auto expected = payload(marker);
        return wait("reliable receive", [&] {
            return received && to == local && (remote == dp_ID_NONE || from == remote) &&
                size == expected.size() && std::memcmp(bytes.data(), expected.data(), size) == 0;
        });
    }

    bool send(PlayerId local, PlayerId remote, unsigned char marker) const {
        const auto packet = payload(marker);
        return check(anet::dpSend(dp, local, remote, dp_SEND_RELIABLE, packet.data(),
                                 static_cast<std::uint32_t>(packet.size())), "dpSend");
    }
};
} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc > 1 ? argv[1] : "";
    const bool host = mode == "host-lan" || mode == "host-ip";
    const bool lan = mode == "host-lan" || mode == "join-lan";
    if ((!host && !lan && mode != "join-ip") || argc != (mode == "join-ip" ? 4 : 3)) {
        std::fputs("Usage: anet_lan_probe {host-lan|join-lan|host-ip} <port> | join-ip <host-ip> <port>\n", stderr);
        return 2;
    }
    const std::string_view port_arg = argv[argc - 1];
    std::uint16_t port{};
    const auto parsed = std::from_chars(port_arg.data(), port_arg.data() + port_arg.size(), port);
    if (parsed.ec != std::errc{} || parsed.ptr != port_arg.data() + port_arg.size() || port == 0) {
        std::fputs("Expected a UDP port from 1 to 65535\n", stderr);
        return 2;
    }
    dk::NET_SESSION_DESC session{};
    Discovery discovery;
    bool open{};
    PlayerId local = dp_ID_NONE, remote = dp_ID_NONE;
    Probe probe;
    commInitReq_t parameters{};
    parameters.reqLen = sizeof(parameters);
    parameters.portnum = host || lan ? port : 0;
    if (!check(anet::dpCreate(&probe.dp, lan ? "WUDPLAN.DLL" : "WINETS2.DLL",
                             lan && port == lan_default_port ? nullptr : &parameters, nullptr), "dpCreate")) return 1;
    session.type = session_type;
    if (host) {
        session.flags = dp_SESSION_FLAGS_CREATESESSION | dp_SESSION_FLAGS_ENABLE_NEWPLAYERS;
        session.max_players = 8;
        std::memcpy(session.name, session_name, std::strlen(session_name) + 1);
    } else if (lan) {
        if (!check(anet::dpEnumSessions(probe.dp, &session, nullptr, 35000, discover, &discovery), "dpEnumSessions") ||
            !probe.wait("LAN discovery", [&] { return discovery.found; })) return 1;
        session = discovery.session;
        session.flags = static_cast<std::uint16_t>(session.flags & ~dp_SESSION_FLAGS_CREATESESSION);
    } else {
        const auto endpoint = std::string(argv[2]) + ':' + std::to_string(port);
        if (!check(anet::dpResolveHostname(probe.dp, endpoint.c_str(), session.prefix + 1), "dpResolveHostname"))
            return 1;
    }
    if (!check(anet::dpOpen(probe.dp, &session, opened, &open), "dpOpen") ||
        !probe.wait("session open", [&] { return open; }) ||
        !check(anet::dpCreatePlayer(probe.dp, player_created, &local, host ? "Host" : "Client"), "dpCreatePlayer") ||
        !probe.wait("local player", [&] { return local != dp_ID_NONE; })) return 1;
    if (host) {
        std::puts("READY");
        std::fflush(stdout);
        if (!probe.expect(local, dp_ID_NONE, 1)) return 1;
        remote = probe.from;
        if (!probe.send(local, remote, 2) || !probe.expect(local, remote, 3)) return 1;
        const auto flush_until = Clock::now() + 250ms;
        if (!probe.wait("flush final acknowledgement", [&] { return Clock::now() >= flush_until; }, 1s)) return 1;
    } else {
        if (!probe.wait("host player", [&] {
                anet::dpEnumPlayers(probe.dp, nullptr, find_host, &remote, 0);
                return remote != dp_ID_NONE;
            }) || !probe.send(local, remote, 1) || !probe.expect(local, remote, 2) ||
            !probe.send(local, remote, 3) ||
            !probe.wait("reliable acknowledgement", [&] { return anet::dpReadyToFreeze(probe.dp) == dp_RES_OK; }))
            return 1;
    }
    std::puts(lan ? "PASS LAN" : "PASS IP");
    return 0;
}
