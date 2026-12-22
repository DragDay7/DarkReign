#pragma once

#include "core/dk_structs.h"

namespace dk {

void NET_ROUND_init();
void NET_ROUND_ingame();
void NET_ROUND_continue_solo();
int NET_ROUND_process(int* send_pending);
void NET_ROUND_calc();
std::uint32_t NET_ROUND_interval();
void NET_ROUND_set_interval(std::uint32_t interval);
NET_ROUND_PAYLOAD* NET_ROUND_get_outgoing();
std::uint32_t NET_ROUND_get_number();
int NET_ROUND_get_recv(int slot);
int NET_ROUND_get_future(int slot);
void NET_ROUND_trouble();
void NET_ROUND_laptime();
void NET_ROUND_recv(std::uint16_t id, std::uint32_t round, const NET_ROUND_PAYLOAD* payload);
int NET_ROUND_complete();
void NET_ROUND_progress();
int NET_ROUND_pack_orders();
int NET_ROUND_unpack_orders();
const std::uint8_t* NET_ROUND_pop_order(int expected_team, const std::uint8_t* packet);
int NET_ROUND_push_order(std::uint8_t* packet, int remaining);

// Unpinned entry points called by the core network and session modules.
void NET_ROUND_done();
int NET_ROUND_active();
void NET_ROUND_handle_disconnect();
void NET_ROUND_player_departed(int slot, std::uint16_t id, int start);

namespace net_round_testing {
struct RecoveryIO {
    std::uint32_t (*clock)();
    void (*poll)();
    void (*request)(std::uint16_t);
    void (*kick)(std::uint16_t);
    void (*leave)();
};
void SetRecoveryIO(const RecoveryIO* io) noexcept;
void MarkTroubled(int slot) noexcept;
}
void NET_ROUND_note_initial_round(int slot, std::uint32_t round);

// Address resolution only; these entries are outside the pinned detour list.
#define DK_NET_ROUND_STANDALONE_BINDINGS(X) \
    X(0x005941F0U, NET_ROUND_continue_solo, "ActivLink:Net_round.obj") \
    X(0x005938C0U, NET_ROUND_done, "Net_round.obj") \
    X(0x00593BD0U, NET_ROUND_active, "Net_round.obj") \
    X(0x00593EE0U, NET_ROUND_handle_disconnect, "Net_round.obj") \
    X(0x00594230U, NET_ROUND_note_initial_round, "Net_round.obj")

} // namespace dk
