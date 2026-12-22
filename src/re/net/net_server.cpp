#include "net/net_server.h"
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include "platform/dk_platform_posix.h"
#endif
#include "net/net.h"
#include "net/loading_poll.h"

#include "core/activlink_list.h"
#include "core/debug.h"
#include "core/dk_globals.h"
#include "core/dk_imports.h"
#include "core/tlog.h"

#include <cstring>

namespace dk {

namespace {

inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline int& log_line() noexcept { return ::dk::g_trace_line; }
using Milliseconds = DWORD (WINAPI*)();


constexpr const char* source_file = original_data::str_00611C1C;
bool scanning{};
std::uintptr_t scan_next = 0, scan_ticket = 0;

int CALLBACK scan_callback(const char* hostname, long ping, AnetServerInfo* server,
                            long*, long, void* context) {
    const auto ticket = reinterpret_cast<std::uintptr_t>(context);
    if (!ticket || ticket != scan_ticket) return 0;
    const auto deliver = +[](const loading_poll::Event& event) {
        if (event.token != scan_ticket) return;
        if (!event.length) {
            scan_ticket = 0;
            NET_SERVER_cb_server_list(nullptr, 0, nullptr, nullptr, 0, nullptr);
        } else {
            AnetServerInfo copy{};
            std::memcpy(&copy, event.packet.data(), sizeof(copy));
            NET_SERVER_cb_server_list(copy.hostname, event.argument, &copy, nullptr, 0, nullptr);
        }
    };
    const bool present = hostname && server;
    const auto bytes = present ? std::as_bytes(std::span(server, 1)) : std::span<const std::byte>{};
    if (loading_poll::Defer(deliver, ticket, ping, bytes)) return present;
    if (!present) scan_ticket = 0;
    return NET_SERVER_cb_server_list(hostname, ping, server, nullptr, 0, nullptr);
}

template<class... Args>
void log(int line, std::uint32_t mask, const char* format, Args... args) {
    log_file() = source_file;
    log_line() = line;
    ::dk::tlog(mask, format, args...);
}

void update_fields(NET_SERVER_INFO* entry, const AnetServerInfo* server) {
    entry->value_0x104 = server->ping;
    entry->value_0x108 = server->packet_loss;
    entry->value_0x10c = server->session_type_users;
    entry->value_0x110 = server->max_users;
}

void check_server(const NET_SERVER_INFO* server, int line) {
    if (!server) {
        ::dk::Debug_Assert(line, source_file, original_data::str_00611C60);
    }
}

} // namespace

void NET_SERVER_init() {
    log(61, 0x8000, original_data::str_00611C0C);
    if (scanning) return;
    LIST_create(&net_server_list());
    scanning = true;
}

void NET_SERVER_done() {
    log(73, 0x8000, original_data::str_00611C50);
    scanning = false;
    scan_ticket = 0;
    LIST_destroy(&net_server_list());
}

char* NET_SERVER_name(NET_SERVER_INFO* server) {
    return reinterpret_cast<char*>(server);
}

int NET_SERVER_ping(const NET_SERVER_INFO* server) {
    check_server(server, 98);
    return server->value_0x104;
}

int NET_SERVER_packet_loss(const NET_SERVER_INFO* server) {
    check_server(server, 108);
    return server->value_0x108;
}

int NET_SERVER_session_users(const NET_SERVER_INFO* server) {
    check_server(server, 118);
    return server->value_0x10c;
}

void NET_SERVER_enum(NetServerVisitor visitor) {
    if (!scanning || !visitor) return;
    AL_LIST_ITERATOR iterator;
    LIST_iterate(&iterator, &net_server_list());
    for (void* data = LIST_head(&iterator); data; data = LIST_next(&iterator)) {
        visitor(static_cast<NET_SERVER_INFO*>(data));
    }
}

void NET_SERVER_reset() {
    scan_ticket = 0;
    net_server_last_search() = ::timeGetTime();
    net_server_search_delay() = 2000;
    LIST_destroy(&net_server_list());
    LIST_create(&net_server_list());
}

void NET_SERVER_search() {
    if (!scanning) return;
    if (!::dk::NET_multiplay()) {
        log(177, 2, original_data::str_0060FF08);
        return;
    }
    if (!net_anet_context()) {
        log(184, 1, original_data::str_0060FEE4);
        return;
    }
    const std::uint32_t now = ::timeGetTime();
    if (now - net_server_last_search() <= net_server_search_delay()) return;
    const loading_poll::MainAccess access;
    if (!access.Valid()) return;
    scan_ticket = ++scan_next;
    const int result = anet::dpEnumServersEx(net_anet_context(), 10000, 669, scan_callback,
                                           reinterpret_cast<void*>(scan_ticket));
    if (result != 0) {
        scan_ticket = 0;
        log(193, 1, "ActiveNet server scan failed (ANet result %d)", result);
    }
    const std::uint32_t delay = net_server_search_delay() * 2;
    net_server_search_delay() = delay > 60000 ? 60000 : delay;
    net_server_last_search() = now;
}

int CALLBACK NET_SERVER_cb_server_list(const char* hostname, long ping, AnetServerInfo* server,
                                       long*, long, void*) {
    log(217, 0x8000, original_data::str_00611C90, hostname ? original_data::str_00611378 : original_data::str_00611370);
    if (!hostname || !server) return 0;
    if (!scanning || !server->hostname[0]) return 0;
    constexpr auto name_length = sizeof(server->hostname) - 1;

    log(224, 0x8000, "ActiveNet server %.64s ping %ld", server->hostname, ping);
    AL_LIST_ITERATOR iterator;
    LIST_iterate(&iterator, &net_server_list());
    for (void* data = LIST_head(&iterator); data; data = LIST_next(&iterator)) {
        auto* entry = static_cast<NET_SERVER_INFO*>(data);
        if (std::strncmp(entry->name, server->hostname, name_length) == 0) {
            update_fields(entry, server);
            return 1;
        }
    }
    auto* entry = static_cast<NET_SERVER_INFO*>(
        ::dk::Debug_ReleaseMalloc(sizeof(NET_SERVER_INFO)));
    update_fields(entry, server);
    std::strncpy(entry->name, server->hostname, name_length);
    entry->name[name_length] = '\0';
    LIST_append(&net_server_list(), entry);
    return 1;
}

} // namespace dk
